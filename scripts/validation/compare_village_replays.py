#!/usr/bin/env python3
"""Compare two complete runs without discarding economic identifiers or event order."""

import argparse
import csv
import hashlib
from html.parser import HTMLParser
from itertools import zip_longest
import json
from pathlib import Path
import subprocess

from run_village_suite import digest, read_json, verify_plan
from village_journal import Kind, Wire, command, committed_day, decision, frames, opening, quote


# A configuration, a daily export, and a decision frame each name their run.
# Other generated metadata is outside the game records being compared.
EXCLUDED = {
    "config.json": ["run_id"],
    "day-N/day.json": ["run_id"],
    "day-N/*.csv": ["run_id"],
    "journal.decision": ["run_id"],
}
TABLES = ("actors.csv", "inventory.csv", "sectors.csv")


class Difference(ValueError):
    pass


def stable_json(data):
    return (json.dumps(data, ensure_ascii=False, sort_keys=True, separators=(",", ":")) + "\n").encode()


def first_path(left, right, path="$"):
    if type(left) is not type(right):
        return path
    if isinstance(left, dict):
        for key in sorted(left.keys() | right.keys(), key=str):
            current = f"{path}.{key}"
            if key not in left or key not in right:
                return current
            if (difference := first_path(left[key], right[key], current)) is not None:
                return difference
    elif isinstance(left, (list, tuple)):
        for index, (a, b) in enumerate(zip_longest(left, right, fillvalue=object())):
            if (difference := first_path(a, b, f"{path}[{index}]")) is not None:
                return difference
    elif left != right:
        return path
    return None


def assert_equal(left, right, scope):
    if (path := first_path(left, right)) is not None:
        raise Difference(f"{scope} differs at {path}")


def normalized_json(path, identity):
    data = read_json(path)
    if data.pop("run_id") != identity:
        raise ValueError(f"foreign run ID in {path}")
    return data


def compare_daily(left, right, left_id, right_id, days):
    checksum = hashlib.sha256()
    for day in range(1, days + 1):
        paths = left / f"day-{day}", right / f"day-{day}"
        opening = normalized_json(paths[0] / "day.json", left_id)
        assert_equal(opening, normalized_json(paths[1] / "day.json", right_id), f"day {day} summary")
        checksum.update(stable_json(opening))
        for name in TABLES:
            with (paths[0] / name).open(encoding="utf-8", newline="") as a, (
                    paths[1] / name).open(encoding="utf-8", newline="") as b:
                lhs, rhs = csv.DictReader(a), csv.DictReader(b)
                assert_equal(lhs.fieldnames, rhs.fieldnames, f"day {day} {name} header")
                if (not lhs.fieldnames or len(set(lhs.fieldnames)) != len(lhs.fieldnames)
                        or "run_id" not in lhs.fieldnames):
                    raise ValueError(f"day {day} {name} has an invalid CSV header")
                checksum.update(stable_json(lhs.fieldnames))
                for number, (first, second) in enumerate(zip_longest(lhs, rhs), start=1):
                    location = f"day {day} {name} row {number}"
                    if first is None or second is None:
                        raise Difference(f"{location} missing from one run")
                    if any(None in row or None in row.values() for row in (first, second)):
                        raise ValueError(f"{location} does not match its CSV header")
                    if first.pop("run_id") != left_id or second.pop("run_id") != right_id:
                        raise ValueError(f"{location} has a foreign run ID")
                    assert_equal(first, second, location)
                    checksum.update(stable_json(first))
    return checksum.hexdigest()


def decode_difference(frame, includes_handling):
    wire = Wire(frame.payload)
    decoders = {Kind.OPENING: opening, Kind.START: lambda data: data.integers(2),
                Kind.COMMAND: lambda data: command(data, includes_handling),
                Kind.QUOTE: quote, Kind.COMMIT: committed_day, Kind.DECISION: decision}
    return decoders[frame.kind](wire)


def journal_comparison(left, right, left_id, right_id, expected_days):
    checksums = {name: hashlib.sha256() for name in ("events", "state", "decisions")}
    day = 0
    in_day = False
    committed = 0
    includes_handling = False
    count = 0
    for a, b in zip_longest(frames(left), frames(right)):
        if a is None or b is None:
            raise Difference(f"day {day} journal length differs at event {count + 1}")
        count = a.number
        event = f"day {day} event {a.number} {a.kind.name}"
        assert_equal((a.number, a.kind), (b.number, b.kind), event)
        if (a.kind == Kind.OPENING) != (a.number == 1):
            raise ValueError(f"{event} is missing the unique archive opening")
        if a.kind == Kind.START:
            wire = Wire(a.payload)
            day, _version = wire.integers(2)
            wire.finished()
            event = f"day {day} event {a.number} START"
            if in_day or day != committed + 1:
                raise ValueError(f"{event} does not open the next uncommitted day")
            in_day = True
        elif a.kind != Kind.OPENING and not in_day:
            raise ValueError(f"{event} occurs outside an open day")
        if a.kind == Kind.COMMIT:
            if Wire(a.payload).unsigned() != day:
                raise ValueError(f"{event} does not close the current day")
            committed = day
            in_day = False
        if a.kind == Kind.OPENING:
            includes_handling = "merchant-handling.v1" in opening(Wire(a.payload))["extensions"]
        target = "state" if a.kind == Kind.COMMIT else "events"
        if a.kind == Kind.DECISION:
            first, second = decision(Wire(a.payload)), decision(Wire(b.payload))
            first_label = None if first[3] == left_id else first[3]
            second_label = None if second[3] == right_id else second[3]
            assert_equal(first_label, second_label, f"{event} normalized run ID")
            # Always keep decision sequence, actor, request hash, result reason and CommandId.
            fields = [0, 1, 2, 4, 5, 6, 7, 8, 9]
            assert_equal(tuple(first[i] for i in fields), tuple(second[i] for i in fields), event)
            payload = stable_json([first_label, *(first[i] for i in fields)])
            target = "decisions"
        else:
            if a.payload != b.payload:
                assert_equal(decode_difference(a, includes_handling), decode_difference(b, includes_handling), event)
                raise Difference(f"{event} differs in the stored payload encoding")
            payload = a.payload
        checksums[target].update(a.number.to_bytes(8, "little"))
        checksums[target].update(bytes((a.kind,)))
        checksums[target].update(len(payload).to_bytes(8, "little"))
        checksums[target].update(payload)
    if in_day or committed != expected_days:
        raise ValueError(f"journal closed {committed} days, expected {expected_days}")
    return count, {name: value.hexdigest() for name, value in checksums.items()}


def complete_archive(path):
    manifest = read_json(path / "manifest.json")
    identity = manifest["run_id"]
    config = normalized_json(path / "config.json", identity)
    days = int(config["planned_days"])
    if (manifest["last_exported_day"] != str(days) or manifest["last_committed_day"] != str(days)
            or manifest["incomplete_day"] is not None or manifest["exit_reason"] != "finished"
            or manifest["simulation_status"] != "complete" or manifest["output_status"] != "complete"):
        raise ValueError(f"run did not finish all expected days: {identity}")
    required = {"config.json", "journal.bin"}
    required.update(f"day-{day}/{part}" for day in range(1, days + 1) for part in (*TABLES, "day.json"))
    hashes = set()
    for row in manifest["files"]:
        relative = Path(row["path"])
        file = (path / relative).resolve()
        if (not relative.is_absolute() and ".." not in relative.parts and file.is_relative_to(path)
                and row["path"] not in hashes and digest(file) == row["sha256"]):
            hashes.add(row["path"])
        else:
            raise ValueError(f"alien, duplicate or changed proof file: {row['path']}")
    if required != hashes:
        raise ValueError(f"required or unexpected archive files: {identity}")
    if {folder.name for folder in path.glob("day-*") if folder.is_dir()} != {
            f"day-{day}" for day in range(1, days + 1)}:
        raise ValueError(f"unexpected daily output boundaries: {identity}")
    return identity, config, days


def compare(left, right, plan, source_hash):
    first, config, days = complete_archive(left)
    other, second, second_days = complete_archive(right)
    if left == right:
        raise ValueError("two independent run directories are required")
    for field in ("scenario", "seed", "condition", "source_config_sha256", "code_revision"):
        if config[field] != second[field]:
            raise ValueError(f"run precondition differs: {field}")
    if (config["code_revision"], config["source_config_sha256"], config["scenario"]) != (
            plan["build_revision"], source_hash, plan["scenario"]):
        raise ValueError("runs do not match the frozen build, configuration and scenario")
    if days != second_days:
        raise ValueError("run duration differs")
    assert_equal(config, second, "opening configuration")
    daily = compare_daily(left, right, first, other, days)
    count, journals = journal_comparison(left / "journal.bin", right / "journal.bin", first, other, days)
    return {"schema": "maes.village-reproduction.v1", "status": "same", "run_ids": [first, other],
            "code_revision": config["code_revision"], "profile_sha256": config["source_config_sha256"],
            "seed": config["seed"], "condition": config["condition"], "last_committed_day": days,
            "exit_reason": "finished", "event_count": count, "daily_sha256": daily,
            "journal_sha256": journals, "excluded_game_fields": EXCLUDED}


def reconstruct(binary, reference, baseline, metadata):
    if metadata["seed"] == "0":
        raise ValueError("recovery requires the specific standard-village seed")
    recovery = subprocess.run([binary, "--scenario", "village-standard", "--village-config", baseline,
                               "--village-condition", metadata["condition"], "--seed", metadata["seed"],
                               "--recover-journal", reference / "journal.bin"],
                              capture_output=True, text=True, check=False)
    fields = dict(line.split("=", 1) for line in recovery.stdout.splitlines() if "=" in line)
    if (recovery.returncode or fields.get("last_committed_day") != str(metadata["last_committed_day"])
            or fields.get("incomplete_day") != "none" or fields.get("partial_tail") != "no"
            or fields.get("records") != str(metadata["event_count"])):
        raise ValueError(f"journal recovery did not replay the same commits: {recovery.stderr}")
    return {"exit_code": recovery.returncode, **fields}


class NativeReport(HTMLParser):
    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.rows = []
        self.raw_cell = None
        self.in_body = False
        self.status = None

    def handle_starttag(self, tag, attrs):
        values = dict(attrs)
        if "data-simulation-status" in values:
            self.status = values["data-simulation-status"], values["data-export-status"]
        if tag == "tbody":
            self.in_body = True
        if self.in_body and tag == "tr":
            self.rows.append([])
        if self.in_body and tag in ("th", "td"):
            self.raw_cell = []

    def handle_data(self, value):
        if self.raw_cell is not None:
            self.raw_cell.append(value)

    def handle_endtag(self, tag):
        if tag == "tbody":
            self.in_body = False
        if self.in_body and tag in ("th", "td"):
            self.rows[-1].append("".join(self.raw_cell))
            self.raw_cell = None


def archived_report_rows(run, days):
    rows = []
    economy = []
    for day in range(1, days + 1):
        with (run / f"day-{day}/actors.csv").open(encoding="utf-8", newline="") as data:
            people = [row for row in csv.DictReader(data) if row["kind"] == "person"]
        fulfilled = sum(int(row["food_fulfilled"]) for row in people)
        need = sum(int(row["food_need"]) for row in people)
        shortage = sum(int(row["food_shortage"]) > 0 for row in people)
        summary = read_json(run / f"day-{day}/day.json")
        rows.append([str(day), str(summary["cash"]), f"{fulfilled} / {need}", str(shortage)])
        if "economy" in summary:
            economy.append([str(day), "発生" if summary["economy"]["impaired"] else "なし",
                            str(need - fulfilled), str(len(summary.get("decisions", ())))])
    return rows + economy


def regenerate(binary, reports, runs, days):
    reports.mkdir()
    result = []
    for label, run in zip(("reference", "repeat"), runs, strict=True):
        path = reports / f"{label}.html"
        # This build target always fails if its daily simulation is invoked.
        # A successful regeneration therefore also verifies the report-only path.
        process = subprocess.run([binary.parent / "simulation_failure_cli", "--regenerate-report", run,
                                  "--report-out", path], capture_output=True, text=True, check=False)
        (reports / f"{label}.stdout.txt").write_text(process.stdout, encoding="utf-8")
        (reports / f"{label}.stderr.txt").write_text(process.stderr, encoding="utf-8")
        if process.returncode:
            raise ValueError(f"native regeneration failed for {label}: {process.stderr}")
        report = NativeReport()
        report.feed(path.read_text(encoding="utf-8"))
        assert_equal(report.status, ("complete", "complete"), f"{label} HTML status")
        assert_equal(report.rows, archived_report_rows(run, days), f"{label} HTML rows")
        result.append({"run": label, "html_sha256": digest(path),
                       "daily_rows_sha256": hashlib.sha256(stable_json(report.rows)).hexdigest(),
                       "reported_days": days, "visible_rows": len(report.rows), "exit_code": process.returncode})
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--repeat", type=Path, required=True)
    parser.add_argument("--plan", type=Path, required=True)
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--reports", type=Path, help="regenerate both reports into this new folder")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    status = 0
    try:
        left, right = args.reference.resolve(strict=True), args.repeat.resolve(strict=True)
        plan_path = args.plan.resolve(strict=True)
        plan, baseline = verify_plan(plan_path)
        result = compare(left, right, plan, digest(baseline))
        result["plan_sha256"] = digest(plan_path)
        if digest(args.binary) != plan["binary_sha256"]:
            raise ValueError("recovery binary differs from the frozen build")
        binary = args.binary.resolve(strict=True)
        result["recovery"] = {
            "reference": reconstruct(binary, left, baseline, result),
            "repeat": reconstruct(binary, right, baseline, result),
        }
        if args.reports:
            result["regenerated"] = regenerate(binary, args.reports.resolve(), (left, right), result["last_committed_day"])
    except Difference as error:
        result = {"schema": "maes.village-reproduction.v1", "status": "different", "reason": str(error)}
        status = 1
    except (OSError, KeyError, ValueError, TypeError) as error:
        result = {"schema": "maes.village-reproduction.v1", "status": "unassessed", "reason": str(error)}
        status = 2
    with args.out.open("x", encoding="utf-8") as out:
        json.dump(result, out, indent=2, ensure_ascii=False)
        out.write("\n")
    return status


if __name__ == "__main__":
    raise SystemExit(main())
