#!/usr/bin/env python3
"""Run the frozen standard village experiment matrix via the simulator CLI."""

import argparse
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import time


SEEDS = ("1", "7", "17", "42", "101", "2027", "65537", "104729", "1000003", "4294967291")
SUPPORTED_CONDITIONS = {
    "B0": {"comparison": None},
    "S50": {"comparison": "B0", "wheat_capacity_ratio": [1, 2]},
    "D150": {"comparison": "B0", "household_food_need": 3},
    "O150": {"comparison": "B0", "wheat_capacity_ratio": [3, 2]},
    "SD": {"comparison": "B0", "supplementary_comparisons": ["S50", "D150"],
           "wheat_capacity_ratio": [1, 2], "household_food_need": 3},
    "L20": {"comparison": "B0", "opening_business_cash_ratio": [1, 5], "opening_remainder_recipient": "lender"},
    "PMIN": {"comparison": "S50", "supplementary_comparisons": ["B0"],
             "wheat_capacity_ratio": [1, 2], "retail_minimum_opening_reference_ratio": [6, 5]},
    "PFIX": {"comparison": "S50", "supplementary_comparisons": ["B0"],
             "wheat_capacity_ratio": [1, 2], "fixed_retail_opening_quote": True},
}
CONDITIONS = tuple(SUPPORTED_CONDITIONS)
SUITES = ("smoke", "baseline", "shocks", "policy", "repro", "endurance", "performance", "acceptance", "faults")


@dataclass(frozen=True)
class Run:
    condition: str
    seed: str
    days: int
    label: str = ""

    @property
    def identifier(self):
        return f"{self.condition}-{self.seed}-{self.days}{self.label}"


def matrix(suite):
    def selected(conditions, seeds=SEEDS, days=365):
        return [Run(condition, seed, days) for condition in conditions for seed in seeds]

    if suite == "smoke":
        return selected(("B0", "S50", "D150"), ("42",), 30)
    if suite == "baseline":
        return selected(("B0",))
    if suite == "shocks":
        return selected(("S50", "D150", "O150", "SD", "L20"))
    if suite == "policy":
        return selected(("PMIN", "PFIX"))
    if suite == "repro":
        return selected(("B0",)) + selected(("S50", "D150"), ("42",))
    if suite == "endurance":
        return selected(("B0",), ("42",), 3650)
    if suite == "performance":
        return [Run("B0", "42", 365, "-warmup")] + [
            Run("B0", "42", 365, f"-measurement-{i}") for i in range(1, 6)
        ] + selected(("B0",), ("42",), 3650)
    if suite == "acceptance":
        return selected(CONDITIONS)
    raise ValueError(f"unknown suite: {suite}")


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def read_json(path):
    with path.open(encoding="utf-8") as stream:
        return json.load(stream)


def write_index(root, value):
    temporary = root / ".run-index.next"
    with temporary.open("x", encoding="utf-8") as stream:
        json.dump(value, stream, indent=2, ensure_ascii=False)
        stream.write("\n")
    temporary.replace(root / "run-index.json")


def repository_file(base, value):
    path = Path(value)
    if path.is_absolute() or ".." in path.parts:
        raise ValueError(f"plan file has a nonlocal reference: {value}")
    resolved = (base / path).resolve(strict=True)
    if not resolved.is_relative_to(base):
        raise ValueError(f"plan file escapes its directory: {value}")
    return resolved


def verify_plan(path):
    plan = read_json(path)
    if plan["schema"] != "maes.village-plan.v1" or plan["status"] != "frozen":
        raise ValueError("a frozen standard village plan is required")
    if (not re.fullmatch(r"[0-9a-f]{40}", plan.get("build_revision", "")) or
            not re.fullmatch(r"[0-9a-f]{64}", plan.get("binary_sha256", ""))):
        raise ValueError("frozen build revision or binary hash is missing or invalid")
    if plan["scenario"] != "village-standard" or tuple(plan["formal_seeds"]) != SEEDS:
        raise ValueError("plan changed the formal scenario or seed set")
    supported = [{"id": condition, **parameters} for condition, parameters in SUPPORTED_CONDITIONS.items()]
    # Compare canonical JSON so false, zero and 0.0 cannot match another type.
    canonical = lambda data: json.dumps(data, sort_keys=True, separators=(",", ":"))
    if canonical(plan["conditions"]) != canonical(supported):
        raise ValueError("plan does not match the supported conditions and intervention parameters")
    if plan["formal_days"] != 365 or plan["endurance_days"] != 3650:
        raise ValueError("plan changed the required durations")
    if plan["intervention"] != {"first_day": 31, "last_day": 60, "restore_day": 61}:
        raise ValueError("plan changed the intervention boundaries")
    if plan["baseline_success_seed"] != "42":
        raise ValueError("standard success must be tested with seed 42")
    baseline = repository_file(path.parent, plan["baseline"])
    if plan["files_sha256"].get(plan["baseline"]) != digest(baseline):
        raise ValueError("baseline hash is missing or changed")
    for name, sha in plan["files_sha256"].items():
        if not re.fullmatch(r"[0-9a-f]{64}", sha) or digest(repository_file(path.parent, name)) != sha:
            raise ValueError(f"frozen file hash mismatch: {name}")
    return plan, baseline


def day_number(value):
    if not isinstance(value, str) or re.fullmatch(r"0|[1-9][0-9]*", value) is None:
        raise ValueError("manifest day is not a canonical decimal string")
    return int(value)


def verify_run(run_path, run, source_hash, expected_revision):
    manifest_path = run_path / "manifest.json"
    manifest = read_json(manifest_path)
    configuration = read_json(run_path / "config.json")
    if manifest["schema"] != "maes.run.v1" or configuration["schema"] != "maes.config.v1":
        raise ValueError("unexpected simulator export schema")
    if (manifest["run_id"], configuration["run_id"]) != (run.identifier, run.identifier):
        raise ValueError("run identifier disagrees with the requested experiment")
    if configuration["seed"] != run.seed or configuration["source_config_sha256"] != source_hash:
        raise ValueError("exported seed or baseline hash changed")
    if configuration["code_revision"] != expected_revision or configuration["scenario"] != "village-standard":
        raise ValueError("exported build revision or scenario changed")
    if configuration["condition"] != run.condition or day_number(configuration["planned_days"]) != run.days:
        raise ValueError("the effective condition or duration differs from the plan")
    committed = day_number(manifest["last_committed_day"])
    exported = day_number(manifest["last_exported_day"])
    if not 0 <= exported <= committed <= run.days:
        raise ValueError("invalid manifest boundary")
    listed = {}
    for item in manifest["files"]:
        name = item["path"]
        path = repository_file(run_path, name)
        if name in listed or digest(path) != item["sha256"]:
            raise ValueError(f"duplicate or changed run file: {name}")
        listed[name] = item["sha256"]
    for day in range(1, exported + 1):
        for filename in ("actors.csv", "day.json", "inventory.csv", "sectors.csv"):
            if f"day-{day}/{filename}" not in listed:
                raise ValueError(f"missing day {day} export: {filename}")
    required = {"config.json", "journal.bin"}
    if not required <= listed.keys():
        raise ValueError("the run is missing its opening configuration or journal")
    if any(part.is_dir() and re.fullmatch(r"day-[0-9]+", part.name) and
           int(part.name[4:]) > exported for part in run_path.iterdir()):
        raise ValueError("an unexported day has an output directory")
    complete = (committed == exported == run.days and manifest["incomplete_day"] is None
                and manifest["simulation_status"] == manifest["output_status"] == "complete"
                and manifest["exit_reason"] == "finished")
    return {
        "manifest_sha256": digest(manifest_path),
        "journal_sha256": listed["journal.bin"],
        "last_committed_day": committed,
        "last_exported_day": exported,
        "incomplete_day": manifest["incomplete_day"],
        "exit_reason": manifest["exit_reason"],
    }, complete


def prepare_run(root, run, args, baseline):
    record = {"id": run.identifier, "condition": run.condition, "seed": run.seed, "days": run.days,
              "state": "planned", "acceptance": "unassessed"}
    work = root / run.identifier
    payload = work / run.identifier
    command = [str(args.binary), "--scenario", "village-standard", "--village-config", str(baseline),
               "--village-condition", run.condition, "--seed", run.seed, "--days", str(run.days),
               "--run-dir", str(payload)]
    record["argv"] = command
    return record, work, payload


def run_suite(args, plan, baseline, runs):
    root = args.out
    root.mkdir()
    source_hash = digest(baseline)
    entries = [prepare_run(root, run, args, baseline) for run in runs]
    index = {"schema": "maes.village-run-index.v1", "suite": args.suite, "plan_sha256": digest(args.plan),
             "binary_sha256": digest(args.binary), "baseline_sha256": source_hash,
             "code_revision": plan["build_revision"], "runs": [row for row, _, _ in entries]}
    if args.suite == "performance" and getattr(args, "performance_host", None) is not None:
        index["performance_host"] = args.performance_host
    write_index(root, index)
    for run, (row, work, payload) in zip(runs, entries, strict=True):
        work.mkdir()
        row["state"] = "running"
        write_index(root, index)
        started = time.monotonic()
        measurement = None
        try:
            if args.suite == "performance":
                from measure_village_runtime import RuntimeMeasurement
                formal = (getattr(args, "performance_host", None) is not None and run.condition == "B0"
                          and run.seed == plan["baseline_success_seed"] and run.label != "-warmup")
                measurement = RuntimeMeasurement(payload, work, run.days, formal)
            with (work / "stdout.txt").open("x") as stdout, (work / "stderr.txt").open("x") as stderr:
                if measurement:
                    process = measurement.spawn("simulation_and_durable_output", row["argv"], stdout, stderr, True)
                else:
                    process = subprocess.run(row["argv"], stdout=stdout, stderr=stderr, check=False)
            row["exit_status"] = process.returncode
            row["simulation_seconds"] = time.monotonic() - started
            verified, complete = verify_run(payload, run, source_hash, plan["build_revision"])
            row.update(verified)
            row["state"] = "abnormal"
            if process.returncode == 0 and complete:
                started_render = time.monotonic()
                report = work / "report.html"
                argv = [args.binary, "--regenerate-report", payload, "--report-out", report]
                with (work / "report-stdout.txt").open("x") as stdout, (work / "report-stderr.txt").open("x") as stderr:
                    if measurement:
                        rendered = measurement.spawn("html_generation", argv, stdout, stderr)
                    else:
                        rendered = subprocess.run(argv, stdout=stdout, stderr=stderr, check=False)
                row["html_seconds"] = time.monotonic() - started_render
                row["report_exit_status"] = rendered.returncode
                if rendered.returncode == 0:
                    row["report_sha256"] = digest(report)
                    row["state"] = "complete"
        except (OSError, ValueError, KeyError, TypeError) as error:
            row["state"] = "abnormal"
            row["error"] = str(error)
        finally:
            row["elapsed_seconds"] = time.monotonic() - started
            if measurement:
                try:
                    path = work / "resources.json"
                    resources = measurement.result(plan["performance"], row["state"] == "complete")
                    with path.open("x", encoding="utf-8") as stream:
                        json.dump(resources, stream, indent=2)
                        stream.write("\n")
                    row["resource_observations_sha256"] = digest(path)
                except (OSError, ValueError, KeyError, TypeError) as error:
                    row["state"] = "abnormal"
                    row["measurement_error"] = str(error)
            write_index(root, index)
    return 0 if all(row["state"] == "complete" for row in index["runs"]) else 3


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--suite", choices=SUITES, required=True)
    parser.add_argument("--plan", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--binary", type=Path, default=Path("build/MiddleAgeEconomySim"))
    parser.add_argument("--ctest", default="ctest", help="CTest for the faults suite")
    args = parser.parse_args()
    try:
        args.plan = args.plan.resolve(strict=True)
        args.binary = args.binary.resolve(strict=True)
        if args.out.is_symlink():
            raise ValueError("the output directory must be new")
        args.out = args.out.resolve()
        if args.out.exists():
            raise ValueError("the output directory must be new")
        plan, baseline = verify_plan(args.plan)
        if digest(args.binary) != plan["binary_sha256"]:
            raise ValueError("executable hash differs from the frozen experiment build")
        probe = subprocess.run([args.binary, "--help"], capture_output=True, text=True, check=False)
        if probe.returncode or "--village-condition" not in probe.stdout:
            raise ValueError("the simulator lacks the standard experiment entry point")
        found = re.search(r"^build_revision=([0-9a-f]{40})$", probe.stdout, re.MULTILINE)
        if not found or found.group(1) != plan["build_revision"]:
            raise ValueError("the simulator revision does not match the frozen build")
        if args.suite == "faults":
            from run_village_faults import run_faults
            return run_faults(args, plan, baseline)
        if args.suite == "performance":
            from measure_village_runtime import host_record
            host_path = repository_file(args.plan.parent, plan["performance"]["host_record"])
            args.performance_host = host_record(args.out.parent, read_json(host_path))
        runs = matrix(args.suite)
        if len(runs) != len({run.identifier for run in runs}):
            raise ValueError("the suite contains repeated run IDs")
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.exit(2, f"village suite: {error}\n")
    try:
        return run_suite(args, plan, baseline, runs)
    except OSError as error:
        parser.exit(3, f"village suite: {error}\n")


if __name__ == "__main__":
    sys.exit(main())
