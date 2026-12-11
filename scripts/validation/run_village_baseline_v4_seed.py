#!/usr/bin/env python3
"""Reproduce the registered Z10 control or run one explicitly authorized v4 B0 shard."""

import argparse
import json
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace

from assess_village_economy import read_json, sha256
from check_village_merchant_capacity import check as merchant_capacity
from run_village_baseline_revision_seed import stage_verifier
from run_village_baseline_seed import load_runner

_REPOSITORY = Path(__file__).resolve().parents[2]
_PLAN = _REPOSITORY / "validation/village-v4/plan.json"
_PREVIOUS = _REPOSITORY / "validation/village-v3/plan.json"


def registered_control(plan_path, plan):
    transition = read_json(plan_path.parent / "engine-transition.json")
    reference = transition["reference_calibration"]
    previous = read_json(_PREVIOUS)
    changes_allowed = {"baseline", "files_sha256"}
    def unchanged(data):
        return json.dumps({k: v for k, v in data.items() if k not in changes_allowed}, sort_keys=True)

    if (transition["previous_plan_sha256"] != sha256(_PREVIOUS) or
            unchanged(plan) != unchanged(previous)):
        raise ValueError("v4 changed the frozen v3 acceptance or build contract")
    if transition["merchant_capacity_checker_sha256"] != sha256(Path(__file__).with_name(
            "check_village_merchant_capacity.py")):
        raise ValueError("v4 merchant capacity checker differs from its frozen hash")
    if (reference["seed"] not in plan["calibration_seeds"] or reference["seed"] in plan["formal_seeds"]
            or reference["exported_days"] != plan["formal_days"]
            or reference["source_config_sha256"] != plan["files_sha256"][plan["baseline"]]
            or not all(reference[name] is True for name in ("life_passed", "circulation_passed", "capacity_passed"))
            or any(not re.fullmatch(r"[0-9a-f]{64}", reference[key])
                   for key in ("manifest_sha256", "journal_sha256"))):
        raise ValueError("v4 does not identify a passing, matching calibration reference")
    return {"schema": "maes.village-baseline-control.v4",
            "plan_sha256": sha256(plan_path), "binary_sha256": plan["binary_sha256"],
            "baseline_sha256": reference["source_config_sha256"], "seed": reference["seed"],
            "days": reference["exported_days"], "journal_sha256": reference["journal_sha256"],
            "manifest_sha256": reference["manifest_sha256"]}


def require_control(path, expected):
    if json.dumps(read_json(path), sort_keys=True) != json.dumps(expected, sort_keys=True):
        raise ValueError("control receipt does not match the registered v4 replay")


def write_json(path, value):
    with path.open("x", encoding="utf-8") as stream:
        stream.write(json.dumps(value, indent=2, ensure_ascii=False) + "\n")


def verify_control(runner, plan, receipt, run, out, verifier):
    identity = SimpleNamespace(identifier="run", condition="B0", seed=receipt["seed"], days=receipt["days"])
    measured, complete = runner.verify_run(run, identity, receipt["baseline_sha256"], plan["build_revision"])
    if (not complete or any(measured[key] != receipt[key] for key in ("manifest_sha256", "journal_sha256"))):
        raise ValueError("complete control does not match the registered manifest and journal")
    subprocess.run([sys.executable, "-B", verifier.with_name("audit_village_run.py"),
                    "--run", run, "--out", out / "audit"],
                   stdout=subprocess.DEVNULL, check=True)
    result = merchant_capacity(run)
    if not result["passed"]:
        raise ValueError("control violates the registered merchant capacity")
    write_json(out / "merchant-capacity.json", result)
    write_json(out / "control-receipt.json", receipt)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--control", action="store_true")
    mode.add_argument("--verify-control", type=Path,
                      help="audit an existing calibration control; never counts as a formal seed")
    mode.add_argument("--seed")
    for name in ("runner", "binary", "out"):
        parser.add_argument(f"--{name}", type=Path, required=True)
    parser.add_argument("--approved-plan-sha256", help="plan hash from the separately approved formal dispatch")
    parser.add_argument("--control-receipt", type=Path)
    args = parser.parse_args()
    try:
        if args.out.exists() or args.out.is_symlink():
            raise ValueError("the output directory must be new")
        if args.seed is not None:
            if args.approved_plan_sha256 != sha256(_PLAN) or args.control_receipt is None:
                raise ValueError("formal v4 shards require the approved plan hash and matching control receipt")
        elif args.approved_plan_sha256 is not None or args.control_receipt is not None:
            raise ValueError("formal dispatch arguments must not be used for calibration")
        header = read_json(_PLAN)
        runner_path = args.runner.resolve(strict=True)
        runner = load_runner(runner_path, header["formal_verifier"]["experiment_runner_sha256"])
        plan, baseline = runner.verify_plan(_PLAN)
        expected = registered_control(_PLAN, plan)
        if args.seed is not None:
            if args.seed not in plan["formal_seeds"]:
                raise ValueError("seed is not registered for the formal v4 baseline")
            require_control(args.control_receipt, expected)
        binary = args.binary.resolve(strict=True)
        if sha256(binary) != plan["binary_sha256"]:
            raise ValueError("executable hash differs from the v4 plan")
        probe = subprocess.run([binary, "--help"], check=True, capture_output=True, text=True).stdout
        if re.findall(r"^build_revision=([0-9a-f]{40})$", probe, re.MULTILINE) != [plan["build_revision"]]:
            raise ValueError("executable revision differs from the v4 plan")
        with TemporaryDirectory(prefix="maes-v4-verifier-") as tmp:
            workspace = Path(tmp)
            shard = stage_verifier(_REPOSITORY, _PLAN, workspace)
            # The child rechecks the staged assessor, profile and verifier hashes before running
            # a formal seed. Calibration checks the verifier too, without running a formal seed.
            if args.seed is not None:
                result = subprocess.run([sys.executable, "-B", shard, "--plan", _PLAN,
                                         "--runner", runner_path, "--binary", binary,
                                         "--out", args.out.resolve(), "--seed", args.seed], check=False)
                if result.returncode:
                    return result.returncode
                run_id = next(row.identifier for row in runner.matrix("baseline") if row.seed == args.seed)
                parent = args.out / run_id
                write_json(parent / "merchant-capacity.json", merchant_capacity(parent / run_id))
                return 0
            for name, digest in plan["formal_verifier"]["paths_sha256"].items():
                path = (workspace / name).resolve()
                if not path.is_relative_to(workspace) or sha256(path) != digest:
                    raise ValueError(f"independent verifier differs from the frozen plan: {name}")
            args.out.mkdir()
            run = args.verify_control.resolve(strict=True) if args.verify_control else args.out / "run"
            if args.control:
                subprocess.run([binary, "--scenario", plan["scenario"], "--village-condition", "B0",
                                "--village-config", baseline, "--seed", expected["seed"],
                                "--days", str(expected["days"]), "--run-dir", run], check=True)
            verify_control(runner, plan, expected, run, args.out, shard)
        return 0
    except (OSError, ValueError, KeyError, TypeError, subprocess.CalledProcessError) as error:
        parser.exit(2, f"baseline v4: {error}\n")


if __name__ == "__main__":
    sys.exit(main())
