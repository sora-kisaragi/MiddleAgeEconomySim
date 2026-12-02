#!/usr/bin/env python3
"""Summarize the exported days of one 100-person calibration run."""

import argparse
from collections import Counter
import csv
import hashlib
import json
from pathlib import Path
import re


INT64_MAX = (1 << 63) - 1


def integer(text, *, signed=False):
    pattern = r"(?:0|-?[1-9][0-9]*)" if signed else r"(?:0|[1-9][0-9]*)"
    if not isinstance(text, str) or re.fullmatch(pattern, text) is None:
        raise ValueError(f"expected a canonical decimal integer, got {text!r}")
    value = int(text)
    if not -(1 << 63) <= value <= INT64_MAX:
        raise ValueError(f"integer outside signed 64-bit range: {text}")
    return value


def sha256(path):
    with path.open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def read_json(path):
    with path.open(encoding="utf-8") as source:
        return json.load(source)


def company_role(row):
    if row["kind"] != "business":
        return row["kind"]
    return row["key"].removeprefix("b-").rsplit("-", 1)[0]


def collect(run, source_config):
    config = read_json(run / "config.json")
    manifest = read_json(run / "manifest.json")
    seed = integer(config["seed"])
    if not 1001 <= seed <= 1005 or config["scenario"] != "village-standard":
        raise ValueError("expected a dedicated standard village calibration run")
    source_hash = sha256(source_config)
    runtime_hash = hashlib.sha256(f"{source_hash}\nseed {seed}".encode()).hexdigest()
    if config["source_config_sha256"] != source_hash:
        raise ValueError("calibration run does not match the supplied configuration")
    run_id = config["run_id"]
    if manifest["run_id"] != run_id:
        raise ValueError("manifest and configuration have different run IDs")
    committed = integer(manifest["last_committed_day"])
    exported = integer(manifest["last_exported_day"])
    if not 1 <= exported <= committed <= integer(config["planned_days"]):
        raise ValueError("invalid exported or committed day")
    files = {}
    for entry in manifest["files"]:
        name = Path(entry["path"])
        if name.is_absolute() or ".." in name.parts or name in files:
            raise ValueError(f"unsafe or duplicate manifest entry: {name}")
        if not (run / name).resolve().is_relative_to(run.resolve()):
            raise ValueError(f"manifest entry leaves the run directory: {name}")
        if sha256(run / name) != entry["sha256"]:
            raise ValueError(f"manifest SHA-256 mismatch: {name}")
        files[name] = entry["sha256"]

    actor_roles = {row["actor_id"]: company_role(row) for row in config["actors"]}
    people = {actor for actor, role in actor_roles.items() if role == "person"}
    if len(people) != 100 or len(actor_roles) != len(config["actors"]):
        raise ValueError("invalid actor inventory")
    total_opening_cash = sum(integer(row["cash"]) for row in config["actors"])
    day_metrics = []
    actor_food = {actor: {"fulfilled": 0, "needed": 0, "longest_fasting": 0} for actor in people}
    fasting = Counter()
    cashflow = Counter()
    for day in range(1, exported + 1):
        daily_path = Path(f"day-{day}")
        actors_path = daily_path / "actors.csv"
        summary_path = daily_path / "day.json"
        if actors_path not in files or summary_path not in files:
            raise ValueError(f"day {day}: manifest is missing its daily export")
        seen = set()
        daily_cash = 0
        daily_food = 0
        daily_need = 0
        with (run / actors_path).open(encoding="utf-8", newline="") as source:
            for row in csv.DictReader(source):
                actor = row["actor_id"]
                if row["run_id"] != run_id or integer(row["day"]) != day or actor in seen or actor not in actor_roles:
                    raise ValueError(f"day {day}: foreign or duplicate actor row {actor}")
                seen.add(actor)
                daily_cash += integer(row["cash"])
                cashflow[actor_roles[actor]] += integer(row["operating_cash"], signed=True)
                if actor in people:
                    amount, need = integer(row["food_fulfilled"]), integer(row["food_need"])
                    if amount > need or amount + integer(row["food_shortage"]) != need:
                        raise ValueError(f"day {day}, actor {actor}: inconsistent food quantities")
                    daily_food += amount
                    daily_need += need
                    fasting[actor] = 0 if amount else fasting[actor] + 1
                    aggregate = actor_food[actor]
                    aggregate["fulfilled"] += amount
                    aggregate["needed"] += need
                    aggregate["longest_fasting"] = max(aggregate["longest_fasting"], fasting[actor])
        summary = read_json(run / summary_path)
        if seen != set(actor_roles) or total_opening_cash != daily_cash:
            raise ValueError(f"day {day}: missing actors or cash does not reconcile")
        if integer(summary["day"]) != day or summary["run_id"] != run_id:
            raise ValueError(f"day {day}: foreign daily summary")
        for name in ("cash_residual", "debt_residual", "inventory_residual"):
            if integer(summary[name], signed=True):
                raise ValueError(f"day {day}: nonzero {name}")
        day_metrics.append({"day": day, "fulfilled": daily_food, "needed": daily_need,
                            "impaired": summary["economy"]["impaired"]})

    return {
        "schema": "maes.calibration-summary.v1",
        "seed": seed,
        "source_config_sha256": source_hash,
        "effective_config_sha256": runtime_hash,
        "code_revision": config["code_revision"],
        "opening_cash": total_opening_cash,
        "opening_tools": len(config["initial_tools"]),
        "last_committed_day": committed,
        "last_exported_day": exported,
        "exit_reason": manifest["exit_reason"],
        "journal_sha256": files[Path("journal.bin")],
        "manifest_sha256": sha256(run / "manifest.json"),
        "days": day_metrics,
        "actors": {key: actor_food[key] for key in sorted(people, key=int)},
        "operating_cash": dict(sorted(cashflow.items())),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run", required=True, type=Path)
    parser.add_argument("--config", required=True, type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(collect(args.run, args.config), indent=2))
    except (OSError, KeyError, TypeError, ValueError) as error:
        parser.exit(1, f"calibration: {error}\n")


if __name__ == "__main__":
    main()
