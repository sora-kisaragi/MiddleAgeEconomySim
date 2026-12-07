#!/usr/bin/env python3
"""Run the registered v3 control or one formal shard with the frozen verifier."""

import argparse
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace

from assess_village_economy import read_json, sha256
from run_village_baseline_revision_seed import stage_verifier
from run_village_baseline_seed import load_runner


_REPOSITORY = Path(__file__).resolve().parents[2]
_PLAN = _REPOSITORY / "validation/village-v3/plan.json"


def control(runner, plan, baseline, binary, out, verifier):
    reference = read_json(_PLAN.parent / "engine-transition.json")["reference_calibration"]
    seed, days = reference["seed"], reference["exported_days"]
    if (seed not in plan["calibration_seeds"] or seed in plan["formal_seeds"]
            or days != plan["formal_days"] or reference["source_config_sha256"] != sha256(baseline)):
        raise ValueError("reference is not the registered calibration for this baseline")
    out.mkdir()
    run = out / "run"
    subprocess.run([binary, "--scenario", plan["scenario"], "--village-condition", "B0",
                    "--village-config", baseline, "--seed", seed, "--days", str(days), "--run-dir", run],
                   check=True)
    verify_control(runner, plan, baseline, run, out / "audit", verifier, reference)


def verify_control(runner, plan, baseline, run, audit, verifier, reference):
    # The frozen runner verifies effective config, revision, every daily file,
    # and the full manifest; the control has the same run ID as its reference.
    seed, days = reference["seed"], reference["exported_days"]
    identity = SimpleNamespace(identifier=run.name, condition="B0", seed=seed, days=days)
    evidence, complete = runner.verify_run(run, identity, sha256(baseline), plan["build_revision"])
    if not complete or evidence["journal_sha256"] != reference["journal_sha256"]:
        raise ValueError("calibration is incomplete or its journal differs from the frozen reference")
    subprocess.run([sys.executable, "-B", verifier.with_name("audit_village_run.py"),
                    "--run", run, "--out", audit],
                   stdout=subprocess.DEVNULL, check=True)
    print(f"Calibration {seed}, {days} days, full journal matches {evidence['journal_sha256']}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--control", action="store_true")
    mode.add_argument("--seed")
    for name in ("runner", "binary", "out"):
        parser.add_argument(f"--{name}", type=Path, required=True)
    args = parser.parse_args()
    try:
        if args.out.is_symlink() or args.out.exists():
            raise ValueError("the output directory must be new")
        header = read_json(_PLAN)
        profile = read_json(_PLAN.parent / "economy-assessment-profile.json")
        if (profile["schema"] != "maes.village-economy-assessment-profile.v1"
                or profile["plan_sha256"] != sha256(_PLAN)
                or profile["assessor_sha256"] != sha256(_REPOSITORY / "scripts/validation/assess_village_economy.py")):
            raise ValueError("v3 plan and assessor differ from their registered profile")
        runner_path = args.runner.resolve(strict=True)
        runner = load_runner(runner_path, header["formal_verifier"]["experiment_runner_sha256"])
        plan, baseline = runner.verify_plan(_PLAN)
        binary = args.binary.resolve(strict=True)
        if sha256(binary) != plan["binary_sha256"]:
            raise ValueError("executable hash differs from the v3 plan")
        help_text = subprocess.run([binary, "--help"], check=True, capture_output=True, text=True).stdout
        if re.findall(r"^build_revision=([0-9a-f]{40})$", help_text, re.MULTILINE) != [plan["build_revision"]]:
            raise ValueError("executable revision differs from the v3 plan")
        if args.seed is not None and args.seed not in plan["formal_seeds"]:
            raise ValueError("seed is not registered for the formal v3 baseline")
        with TemporaryDirectory(prefix="maes-v3-verifier-") as directory:
            workspace = Path(directory)
            shard = stage_verifier(_REPOSITORY, _PLAN, workspace)
            for name, digest in plan["formal_verifier"]["paths_sha256"].items():
                path = (workspace / name).resolve()
                if not path.is_relative_to(workspace) or sha256(path) != digest:
                    raise ValueError(f"independent verifier differs from the frozen plan: {name}")
            if args.control:
                control(runner, plan, baseline, binary, args.out.resolve(), shard)
                return 0
            return subprocess.run([
                sys.executable, "-B", shard, "--plan", _PLAN, "--runner", runner_path,
                "--binary", binary, "--out", args.out.resolve(), "--seed", args.seed,
            ], check=False).returncode
    except (OSError, ValueError, KeyError, TypeError, subprocess.CalledProcessError) as error:
        parser.exit(2, f"baseline v3 shard: {error}\n")


if __name__ == "__main__":
    sys.exit(main())
