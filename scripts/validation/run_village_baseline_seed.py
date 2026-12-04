#!/usr/bin/env python3
"""Run and assess one independent shard of the frozen baseline matrix."""

import argparse
import importlib.util
import json
from pathlib import Path
import re
import subprocess
import sys
from types import SimpleNamespace

from assess_village_economy import sha256


def verify_assessment(plan_path, plan):
    repository = Path(__file__).resolve().parents[2]
    profile = json.loads((repository / "validation/village-v1/economy-assessment-profile.json").read_text(
        encoding="utf-8"))
    if (profile["schema"] != "maes.village-economy-assessment-profile.v1"
            or profile["plan_sha256"] != sha256(plan_path)
            or profile["assessor_sha256"] != sha256(repository / "scripts/validation/assess_village_economy.py")):
        raise ValueError("economic assessment does not match its frozen plan and verifier")
    for name, digest in plan["formal_verifier"]["paths_sha256"].items():
        path = (repository / name).resolve()
        if not path.is_relative_to(repository) or sha256(path) != digest:
            raise ValueError(f"independent verifier differs from the frozen plan: {name}")


def load_runner(path, expected_hash):
    if sha256(path) != expected_hash:
        raise ValueError("experiment runner differs from the frozen plan")
    spec = importlib.util.spec_from_file_location("_frozen_village_suite", path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("plan", "runner", "binary", "out"):
        parser.add_argument(f"--{name}", type=Path, required=True)
    parser.add_argument("--seed", required=True)
    args = parser.parse_args()

    try:
        if args.out.is_symlink() or args.out.exists():
            raise ValueError("the output directory must be new")
        args.out = args.out.resolve()
        for name in ("plan", "runner", "binary"):
            setattr(args, name, getattr(args, name).resolve(strict=True))
        header = json.loads(args.plan.read_text(encoding="utf-8"))
        verify_assessment(args.plan, header)
        runner = load_runner(args.runner, header["formal_verifier"]["experiment_runner_sha256"])
        plan, baseline = runner.verify_plan(args.plan)
        runs = [run for run in runner.matrix("baseline") if run.seed == args.seed]
        if len(runs) != 1:
            raise ValueError("seed is not unique in the frozen baseline matrix")
        if runner.digest(args.binary) != plan["binary_sha256"]:
            raise ValueError("executable hash differs from the frozen experiment build")
        help_text = subprocess.run([args.binary, "--help"], check=True, capture_output=True, text=True).stdout
        if re.findall(r"^build_revision=([0-9a-f]{40})$", help_text, re.MULTILINE) != [plan["build_revision"]]:
            raise ValueError("the simulator revision does not match the frozen build")
        options = SimpleNamespace(plan=args.plan, binary=args.binary, out=args.out, suite="baseline")
        print(f"Running frozen baseline shard: {runs[0].identifier}", flush=True)
        status = runner.run_suite(options, plan, baseline, runs)
        if status:
            return status

        # Retain independent audit tables and the registered economic verdict separately.
        run_id = runs[0].identifier
        parent = args.out / run_id
        payload = parent / run_id
        directory = Path(__file__).resolve().parent
        with (parent / "audit-stdout.json").open("x", encoding="utf-8") as output:
            subprocess.run([sys.executable, "-B", directory / "audit_village_run.py",
                            "--run", payload, "--out", parent / "audit"], check=True, stdout=output)
        subprocess.run([sys.executable, "-B", directory / "assess_village_economy.py",
                        "--plan", args.plan, "--run", payload, "--out", parent / "economy.json"], check=True)
        result = json.loads((parent / "economy.json").read_text(encoding="utf-8"))
        print(f'{run_id}: {result["economic_status"]}', flush=True)
        return 0 if result["economic_status"] in {"passed", "failed"} else 3
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        parser.exit(2, f"baseline shard: {error}\n")


if __name__ == "__main__":
    sys.exit(main())
