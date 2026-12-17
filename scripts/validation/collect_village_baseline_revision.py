#!/usr/bin/env python3
"""Verify a registered baseline revision's B0 artifacts across all ten seeds."""

import argparse
from concurrent.futures import ThreadPoolExecutor
from fractions import Fraction
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
from tempfile import TemporaryDirectory
from zipfile import BadZipFile, ZipFile

from assess_village_economy import sha256
from check_village_merchant_capacity import DESIGN_UNITS_PER_SLOT, check as check_merchant_capacity
from run_village_baseline_revision_seed import stage_verifier
from run_village_baseline_seed import load_runner
from run_village_baseline_v4_seed import registered_control, require_control


_REPOSITORY = Path(__file__).resolve().parents[2]


def read(path):
    return json.loads(path.read_text(encoding="utf-8"))


def verify_v4_capacity(original, replayed):
    # Actor IDs are integers during replay and strings in the saved JSON object.
    normalized = json.loads(json.dumps(replayed))
    if json.dumps(read(original), sort_keys=True) != json.dumps(normalized, sort_keys=True):
        raise ValueError("original v4 merchant capacity verdict differs from independent replay")


def regular_tar_member(member, destination):
    parts = member.name.split("/")
    if (parts[0] == "issue-78" and all(part and part not in (".", "..") for part in parts)
            and (member.isfile() or member.isdir())):
        return tarfile.data_filter(member, destination)
    raise ValueError(f"unexpected archive member: {member.name}")


def extract(archive, run_id, workspace):
    name = f"{run_id}.tar.zst"
    compressed = workspace / name
    with ZipFile(archive) as outer:
        if sorted(outer.namelist()) != [f"{run_id}.sha256", name]:
            raise ValueError("archive does not contain the two registered shard files")
        checksum = outer.read(f"{run_id}.sha256").decode("ascii").split()
        if len(checksum) != 2 or checksum[1] != name:
            raise ValueError("archive checksum names another shard")
        with outer.open(name) as source, compressed.open("xb") as destination:
            shutil.copyfileobj(source, destination)
    if sha256(compressed) != checksum[0]:
        raise ValueError("compressed shard SHA-256 differs")
    with subprocess.Popen(["zstd", "-dc", "--", compressed], stdout=subprocess.PIPE) as process:
        seen = set()
        with tarfile.open(fileobj=process.stdout, mode="r|") as contents:
            for member in contents:
                checked = regular_tar_member(member, workspace)
                if checked.name in seen:
                    raise ValueError(f"duplicate archive member: {checked.name}")
                seen.add(checked.name)
                contents.extract(checked, workspace, filter="data")
        # Consume tar's allowed trailing padding before waiting for zstd.
        while process.stdout.read(65536):
            pass
        if process.wait():
            raise ValueError("zstd rejected the compressed shard")
    return workspace / "issue-78" / "baseline"


def verify_technical(root, runner, plan, plan_path, run, result):
    index_path = root / "run-index.json"
    if not index_path.is_file():
        result.update(technical_status="incomplete", reason="run index is absent")
        return None
    index = read(index_path)
    config_hash = plan["files_sha256"][plan["baseline"]]
    expected_index = {
        "schema": "maes.village-run-index.v1", "suite": "baseline",
        "plan_sha256": sha256(plan_path), "binary_sha256": plan["binary_sha256"],
        "baseline_sha256": config_hash, "code_revision": plan["build_revision"],
    }
    if not isinstance(index, dict) or any(index.get(key) != value for key, value in expected_index.items()):
        raise ValueError("run index does not match the registered plan, binary and one-shard layout")
    rows = index.get("runs")
    if not isinstance(rows, list) or len(rows) != 1 or not isinstance(rows[0], dict):
        raise ValueError("run index must contain one object for the registered seed")
    row = rows[0]
    if ((row["id"], row["seed"], row["condition"], row["days"]) != (run.identifier, run.seed, "B0", run.days)
            or type(row["days"]) is not int or row["state"] not in ("planned", "running", "complete", "abnormal")):
        raise ValueError("run index identifies a different seed, condition, or duration")
    output = root / run.identifier
    payload = output / run.identifier
    result["run_index_state"] = row["state"]
    if row["state"] != "complete":
        result.update(technical_status="incomplete",
                      reason=row.get("error") or row.get("exit_reason") or "runner did not complete")
        if (payload / "manifest.json").is_file():
            checked, _ = runner.verify_run(payload, run, config_hash, plan["build_revision"])
            result.update(checked)
        elif payload.is_dir():
            required = ("day.json", "actors.csv", "sectors.csv", "inventory.csv")
            days = 0
            while all((payload / f"day-{days + 1}" / name).is_file() for name in required):
                days += 1
            result["observed_contiguous_exports"] = days
        return None
    checked, complete = runner.verify_run(payload, run, config_hash, plan["build_revision"])
    result.update(checked)
    if (not complete or row.get("exit_status") != 0 or row.get("report_exit_status") != 0
            or any(row.get(key) != value for key, value in checked.items())
            or row.get("report_sha256") != sha256(output / "report.html")):
        raise ValueError("completed run differs from its manifest or offline report")
    return output, payload


def replay_audit(output, payload, shard, workspace):
    scripts = shard.parent
    audit = workspace / "audit"
    subprocess.run([sys.executable, "-B", scripts / "audit_village_run.py",
                    "--run", payload, "--out", audit],
                   stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True, check=True)
    audited = read(audit / "audit.json")
    if audited["evidence_status"] != "complete":
        raise ValueError("independent audit did not verify the complete run")
    tables = audited["table_sha256"]
    if any(sha256(audit / name) != sha256(output / "audit" / name) for name in (*tables, "audit.json")):
        raise ValueError("the original audit differs from the independent replay")
    return {"audit_sha256": sha256(audit / "audit.json"), "audit_table_sha256": tables}


def replay_economy(output, payload, shard, plan_path, workspace):
    economy = workspace / "economy.json"
    subprocess.run([sys.executable, "-B", shard.with_name("assess_village_economy.py"),
                    "--plan", plan_path, "--run", payload, "--out", economy],
                   stderr=subprocess.PIPE, text=True, check=True)
    economy_hash = sha256(economy)
    if sha256(output / economy.name) != economy_hash:
        raise ValueError("the original economic verdict differs from the independent replay")
    verdict = read(economy)
    if verdict["economic_status"] not in ("passed", "failed"):
        raise ValueError("the economic verdict is unassessed")
    circulation = verdict["circulation"]
    failed_checks = [key for key, passed in circulation["checks"].items() if not passed]
    life = verdict["life"]
    households = life["households"]
    affected = [key for key, row in households.items() if not row["passed"]]
    poorest = min(households.values(), key=lambda row: Fraction(int(row["fulfilled"]), int(row["need"])))
    return {
        "economic_status": verdict["economic_status"], "economy_sha256": economy_hash,
        "population_food": [life["population_fulfilled"], life["population_need"]],
        "population_food_passed": life["population_passed"],
        "failing_households": affected, "failed_circulation_checks": failed_checks,
        "minimum_individual_food": [poorest["fulfilled"], poorest["need"]],
        "longest_complete_fasting": max(int(row["longest_fasting"]) for row in households.values()),
        "household_disposable": circulation["household_disposable"],
        "recurring_flows": circulation["recurring_flows"],
        "stocks": circulation["stocks"],
    }


def summarize_status(results, mandatory_seed, merchant_config_matches, labor_config_matches):
    technical = sum(row["technical_status"] == "passed" for row in results)
    economic = sum(row["economic_status"] == "passed" for row in results)
    mandatory = next(row["economic_status"] for row in results if row["seed"] == mandatory_seed)
    assessed = sum(row["economic_status"] in ("passed", "failed") for row in results)
    capacity_passes = sum(row["merchant_capacity_status"] == "passed" for row in results)
    capacity_failed = any(row["merchant_capacity_status"] == "failed" for row in results)
    gate = "failed" if mandatory == "failed" or capacity_failed or not (merchant_config_matches and labor_config_matches) else (
        "passed" if assessed == technical == capacity_passes == len(results) and mandatory == "passed"
        else "unassessed")
    return {"technical_passes": technical, "economic_passes": economic, "economic_assessments": assessed,
            "merchant_capacity_passes": capacity_passes,
            "merchant_capacity_configuration_matches_design": merchant_config_matches,
            "household_labor_configuration_matches_design": labor_config_matches,
            "mandatory_economic_status": mandatory, "issue_78_gate": gate}


def collect_seed(directory, revision, runner, plan, plan_path, shard, workspace, run, control=None):
    shard_name = f"B0-{run.seed}"
    archive = directory / f"issue-78-{revision}-{shard_name}.zip"
    result = {"seed": run.seed, "archive": archive.name,
              "technical_status": "missing", "economic_status": "unassessed",
              "merchant_capacity_status": "unassessed"}
    if not archive.is_file():
        return result
    try:
        result["archive_sha256"] = sha256(archive)
        with TemporaryDirectory(prefix=f"{run.identifier}-", dir=workspace) as seed_dir:
            stage = Path(seed_dir)
            root = extract(archive, shard_name, stage)
            if control is not None:
                require_control(root.parent / "control-receipt.json", control)
            validated = verify_technical(root, runner, plan, plan_path, run, result)
            if validated:
                result.update(replay_audit(*validated, shard, stage), technical_status="passed")
                result.update(replay_economy(*validated, shard, plan_path, stage))
                result["merchant_capacity_status"] = "invalid"
                capacity = check_merchant_capacity(validated[1])
                if control is not None:
                    verify_v4_capacity(validated[0] / "merchant-capacity.json", capacity)
                result["merchant_capacity"] = capacity
                result["merchant_capacity_status"] = "passed" if capacity["passed"] else "failed"
    except subprocess.CalledProcessError as error:
        result["reason"] = (error.stderr or "").strip() or str(error)
        if result["technical_status"] != "passed":
            result["technical_status"] = "invalid"
    except (OSError, ValueError, KeyError, TypeError, ArithmeticError, BadZipFile, tarfile.TarError) as error:
        result["reason"] = str(error)
        if result["technical_status"] != "passed":
            result["technical_status"] = "invalid"
    return result


def collect(directory, plan_path, runner_path, repository, *, jobs=1):
    if not 1 <= jobs <= 4:
        raise ValueError("collection jobs must be between 1 and 4")
    revision = plan_path.parent.name.removeprefix("village-")
    if revision not in ("v2", "v3", "v4"):
        raise ValueError("unknown baseline artifact revision")
    header = read(plan_path)
    runner = load_runner(runner_path, header["formal_verifier"]["experiment_runner_sha256"])
    plan, baseline = runner.verify_plan(plan_path)
    control = registered_control(plan_path, plan) if revision == "v4" else None
    settings = read(baseline)
    configured_capacity = settings["market"]["merchant_units_per_labor"]
    life = settings["life"]
    with TemporaryDirectory(prefix=f"maes-{revision}-assessment-") as directory_name:
        workspace = Path(directory_name)
        shard = stage_verifier(repository, plan_path, workspace / "verifier")
        profile = read(plan_path.parent / "economy-assessment-profile.json")
        if (profile["schema"] != "maes.village-economy-assessment-profile.v1"
                or profile["plan_sha256"] != sha256(plan_path)
                or profile["assessor_sha256"] != sha256(shard.with_name("assess_village_economy.py"))):
            raise ValueError("plan and assessor do not match the registered profile")
        def verify(run):
            return collect_seed(directory, revision, runner, plan, plan_path, shard, workspace, run, control)

        runs = runner.matrix("baseline")
        if jobs == 1:
            results = list(map(verify, runs))
        else:
            # Each worker extracts into its own directory. map preserves the frozen seed order.
            with ThreadPoolExecutor(max_workers=jobs) as workers:
                results = list(workers.map(verify, runs))
    return {"schema": f"maes.village-baseline-collection.{revision}", "plan_sha256": sha256(plan_path),
            "profile_sha256": sha256(plan_path.parent / "economy-assessment-profile.json"),
            "source_config_sha256": sha256(baseline), "code_revision": plan["build_revision"],
            "expected_runs": len(results), "mandatory_seed": plan["baseline_success_seed"],
            **summarize_status(results, plan["baseline_success_seed"], configured_capacity == str(DESIGN_UNITS_PER_SLOT),
                               (life["labor_min"], life["labor_base"]) == ("4", "8")),
            "runs": results}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("evidence", "runner", "out"):
        parser.add_argument(f"--{name}", required=True, type=Path)
    parser.add_argument("--revision", choices=("v2", "v3", "v4"), default="v2")
    parser.add_argument("--jobs", type=int, choices=range(1, 5), default=1,
                        help="maximum archives to unpack and verify at once")
    args = parser.parse_args()
    try:
        directory = args.evidence.resolve(strict=True)
        if not directory.is_dir():
            raise ValueError("evidence must be a directory of the original Actions ZIP files")
        if args.out.is_symlink() or args.out.exists():
            raise ValueError("the collection output must be new")
        plan = _REPOSITORY / f"validation/village-{args.revision}/plan.json"
        result = collect(directory, plan, args.runner.resolve(strict=True), _REPOSITORY, jobs=args.jobs)
        with args.out.open("x", encoding="utf-8") as output:
            output.write(json.dumps(result, ensure_ascii=False, indent=2) + "\n")
        return 0 if result["issue_78_gate"] == "passed" else 3
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.exit(2, f"baseline {args.revision} collection: {error}\n")


if __name__ == "__main__":
    sys.exit(main())
