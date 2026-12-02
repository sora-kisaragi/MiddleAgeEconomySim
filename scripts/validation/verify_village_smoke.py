#!/usr/bin/env python3
"""Verify an E02 30-day smoke archive against the frozen plan and its raw opening."""

import argparse
from contextlib import closing
from copy import deepcopy
import json
from pathlib import Path

from run_village_suite import digest, matrix, read_json, verify_plan, verify_run
from village_journal import Kind, Wire, frames, opening


def read_opening(journal):
    with closing(frames(journal)) as records:
        frame = next(records)
    if frame.kind != Kind.OPENING:
        raise ValueError(f"missing opening record: {journal}")
    return opening(Wire(frame.payload))


def check_openings(archives):
    base = archives["B0"]
    actors = base["actors"]
    if len(actors) != 114 or sum(row["personality"] is not None for row in actors.values()) != 100:
        raise ValueError("smoke archive does not have 100 generated personalities")
    opened = deepcopy(base)
    del opened["extensions"]["configuration-fingerprint.v1"]
    expected = {
        "B0": {},
        "S50": {"production-windows.v1": {actor: (31, 60, 13, 6) for actor, row in actors.items()
                                         if row["key"].startswith("b-farm-")}},
        "D150": {"food-need-window.v1": (31, 60, 2, 3)},
    }
    for condition, values in archives.items():
        trial = deepcopy(values)
        del trial["extensions"]["configuration-fingerprint.v1"]
        approved = deepcopy(opened)
        approved["extensions"].update(expected[condition])
        if approved != trial or sum(trial["cash"].values()) != 150000:
            raise ValueError(f"opening state or personalities differ beyond the dated input for {condition}")


def verify_smoke(root, plan_path):
    plan, baseline = verify_plan(plan_path)
    baseline_hash = digest(baseline)
    index_path = root / "run-index.json"
    index = read_json(index_path)
    expected = matrix("smoke")
    if (index["schema"], index["suite"], index["plan_sha256"], index["baseline_sha256"],
        index["binary_sha256"], index["code_revision"]) != (
            "maes.village-run-index.v1", "smoke", digest(plan_path), baseline_hash,
            plan["binary_sha256"], plan["build_revision"]):
        raise ValueError("run index does not bind the frozen experiment")
    evidence = []
    archives = {}
    for run, row in zip(expected, index["runs"], strict=True):
        if (row["id"], row["condition"], row["seed"], row["days"]) != (
                run.identifier, run.condition, run.seed, run.days):
            raise ValueError("the run index does not cover the ordered smoke matrix")
        work = root / run.identifier
        payload = work / run.identifier
        archived, complete = verify_run(payload, run, baseline_hash, plan["build_revision"])
        if (not complete or row["state"] != "complete" or row["exit_status"] or row["report_exit_status"]
                or any(row[key] != value for key, value in archived.items())):
            raise ValueError(f"incomplete or inconsistent smoke evidence: {run.identifier}")
        report = work / "report.html"
        if digest(report) != row["report_sha256"]:
            raise ValueError(f"HTML SHA-256 differs for the run: {run.identifier}")
        archives[run.condition] = read_opening(payload / "journal.bin")
        evidence.append({"id": run.identifier, "condition": run.condition, "seed": run.seed,
                         "last_committed_day": run.days, "exit_reason": archived["exit_reason"],
                         "manifest_sha256": archived["manifest_sha256"], "journal_sha256": archived["journal_sha256"],
                         "report_sha256": row["report_sha256"]})
    check_openings(archives)
    return {"schema": "maes.village-smoke.v1", "run_index_sha256": digest(index_path),
            "code_revision": plan["build_revision"], "plan_sha256": digest(plan_path),
            "baseline_sha256": baseline_hash, "runs": evidence}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--suite-output", required=True, type=Path)
    parser.add_argument("--plan", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    try:
        result = verify_smoke(args.suite_output.resolve(strict=True), args.plan.resolve(strict=True))
        with args.out.open("x", encoding="utf-8") as output:
            json.dump(result, output, indent=2)
            output.write("\n")
    except (OSError, ValueError, KeyError, TypeError, StopIteration) as error:
        parser.exit(1, f"village smoke verification: {error}\n")


if __name__ == "__main__":
    main()
