#!/usr/bin/env python3
"""Run one registered v2 baseline shard with the unchanged v1 verifier."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

from assess_village_economy import sha256


_PROFILE = Path("validation/village-v1/economy-assessment-profile.json")
_SHARD = Path("scripts/validation/run_village_baseline_seed.py")
_ASSESSOR = Path("scripts/validation/assess_village_economy.py")
_VERIFIER_FILES = (
    Path("scripts/validation/audit_village_run.py"),
    Path("scripts/validation/village_journal.py"),
    Path("validation/village-v1/metrics.schema.json"),
)


def stage_verifier(repository, plan, workspace):
    # The frozen assessor resolves its profile relative to its own source.
    # Isolate the revised profile rather than rewriting the registered v1 file.
    profile = plan.parent / _PROFILE.name
    paths = {path: repository / path for path in (_SHARD, _ASSESSOR, *_VERIFIER_FILES)}
    paths[_PROFILE] = profile
    for target, source in paths.items():
        destination = workspace / target
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, destination)
    return workspace / _SHARD


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("plan", "runner", "binary", "out"):
        parser.add_argument(f"--{name}", type=Path, required=True)
    parser.add_argument("--seed", required=True)
    args = parser.parse_args()
    repository = Path(__file__).resolve().parents[2]
    try:
        plan = args.plan.resolve(strict=True)
        if plan != repository / "validation/village-v2/plan.json":
            raise ValueError("expected the registered v2 baseline plan")
        profile = json.loads((plan.parent / _PROFILE.name).read_text(encoding="utf-8"))
        if (profile["schema"] != "maes.village-economy-assessment-profile.v1"
                or profile["plan_sha256"] != sha256(plan)
                or profile["assessor_sha256"] != sha256(repository / _ASSESSOR)):
            raise ValueError("v2 plan and frozen assessor differ from their registered profile")
        if args.seed not in json.loads(plan.read_text(encoding="utf-8"))["formal_seeds"]:
            raise ValueError("seed is not registered for the formal v2 baseline")
        with TemporaryDirectory(prefix="maes-v2-verifier-") as directory:
            shard = stage_verifier(repository, plan, Path(directory))
            return subprocess.run([
                sys.executable, "-B", shard, "--plan", plan, "--runner", args.runner,
                "--binary", args.binary, "--out", args.out, "--seed", args.seed,
            ], check=False).returncode
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.exit(2, f"baseline v2 shard: {error}\n")


if __name__ == "__main__":
    sys.exit(main())
