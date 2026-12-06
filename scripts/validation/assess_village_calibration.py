#!/usr/bin/env python3
"""Compare a complete calibration B0 with frozen thresholds, without formal status."""

import argparse
import json
from pathlib import Path

import assess_village_economy as economy
from audit_village_run import audit, decimal
from run_village_suite import digest, read_json, verify_plan


def assess(plan_path, config_path, run_path):
    plan, _ = verify_plan(plan_path)
    root = Path(__file__).resolve().parents[2]
    workspace_profile = root / "validation/village-v1/economy-assessment-profile.json"
    profile = read_json(workspace_profile)
    if (profile["schema"] != "maes.village-economy-assessment-profile.v1"
            or profile["plan_sha256"] != digest(plan_path)
            or profile["assessor_sha256"] != digest(Path(economy.__file__))):
        raise ValueError("calibration requires the original frozen plan and assessment formulas")
    for name, expected in plan["formal_verifier"]["paths_sha256"].items():
        if digest(root / name) != expected:
            raise ValueError(f"independent verifier differs from the frozen plan: {name}")

    config = read_json(config_path)
    source_hash = digest(config_path)
    opening = read_json(run_path / "config.json")
    if (opening["seed"] in plan["formal_seeds"] or opening["seed"] not in plan["calibration_seeds"]
            or opening["scenario"] != plan["scenario"] or opening["condition"] != "B0"
            or opening["code_revision"] != plan["build_revision"]
            or opening["source_config_sha256"] != source_hash
            or decimal(opening["planned_days"]) != plan["formal_days"]):
        raise ValueError("run is not a matching 365-day B0 from the calibration seed set")

    evidence = audit(run_path)
    if (not economy.finished_baseline(evidence, plan)
            or len(evidence["households"]) != decimal(config["population"])
            or [row["day"] for row in evidence["days"]] != list(range(1, plan["formal_days"] + 1))):
        raise ValueError("calibration requires all 365 audited and exported days and the complete household roster")
    first, last = plan["windows"]["final_circulation"]
    state = economy.journal_economy(run_path / "journal.bin", first, last,
                                    plan["thresholds"]["circulation_activity_windows"])
    return {
        "schema": "maes.village-calibration-diagnostic.v1",
        "purpose": "calibration-only",
        "seed": evidence["seed"],
        "build_revision": evidence["code_revision"],
        "plan_sha256": profile["plan_sha256"],
        "source_config_sha256": source_hash,
        "journal_sha256": evidence["journal_sha256"],
        "manifest_sha256": digest(run_path / "manifest.json"),
        "last_committed_day": evidence["last_committed_day"],
        "last_exported_day": evidence["last_exported_day"],
        "exit_reason": evidence["exit_reason"],
        "life": economy.food_assessment(evidence, plan),
        "circulation": economy.circulation(state, plan, config),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("plan", "config", "run", "out"):
        parser.add_argument(f"--{name}", type=Path, required=True)
    args = parser.parse_args()
    try:
        result = assess(args.plan.resolve(strict=True), args.config.resolve(strict=True),
                        args.run.resolve(strict=True))
        with args.out.open("x", encoding="utf-8") as stream:
            json.dump(result, stream, indent=2)
            stream.write("\n")
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.exit(1, f"village calibration: {error}\n")


if __name__ == "__main__":
    main()
