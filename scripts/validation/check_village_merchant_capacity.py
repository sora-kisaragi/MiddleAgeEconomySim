#!/usr/bin/env python3
"""Check committed trade and labor in addition to the independent village audit."""

import argparse
from collections import Counter
import json
from pathlib import Path
import sys

from audit_village_run import read_json, sha256
from village_journal import Kind, Wire, command, committed_day, frames, opening


DESIGN_UNITS_PER_SLOT = 4


def check(run):
    manifest = read_json(run / "manifest.json")
    config_file = run / "config.json"
    config = read_json(config_file)
    days = int(config["planned_days"])
    if (days < 1 or manifest["schema"] != "maes.run.v1" or config["schema"] != "maes.config.v1"
            or manifest["run_id"] != config["run_id"]
            or manifest["last_committed_day"] != str(days)
            or manifest["last_exported_day"] != str(days)
            or manifest["simulation_status"] != "complete" or manifest["output_status"] != "complete"
            or manifest["incomplete_day"] is not None or manifest["exit_reason"] != "finished"):
        raise ValueError("merchant capacity assessment requires a complete run")
    journal = run / "journal.bin"
    digest = sha256(journal)
    if [row["sha256"] for row in manifest["files"] if row["path"] == "config.json"] != [sha256(config_file)]:
        raise ValueError("merchant capacity configuration does not match the manifest")
    if [row["sha256"] for row in manifest["files"] if row["path"] == "journal.bin"] != [digest]:
        raise ValueError("merchant capacity journal does not match the manifest")

    merchants, day, committed = None, None, 0
    violating_days, violation_examples = [], []
    actor_days = violations = 0
    for frame in frames(journal):
        wire = Wire(frame.payload)
        if frame.kind == Kind.OPENING:
            if merchants is not None:
                raise ValueError("unexpected repeated journal opening")
            state = opening(wire)
            merchants = state["extensions"].get("merchant-handling.v1", {})
            if len(merchants) != 2 or any(slots <= 0 for slots in merchants.values()) or state["labor"]:
                raise ValueError("standard village requires two merchants with daily labor allocation")
        elif frame.kind == Kind.START:
            if merchants is None or day is not None:
                raise ValueError("unexpected journal day start")
            day = wire.unsigned()
            if day != committed + 1 or day > days:
                raise ValueError("journal days must be contiguous within the manifest")
            moved, granted, used, handling = Counter(), Counter(), Counter(), {}
        elif frame.kind == Kind.COMMAND:
            if day is None:
                raise ValueError("command outside a journal day")
            transaction = command(wire, True)
            for trade in transaction["trades"]:
                _, _, trade_day, _, _, _, buyer, seller, _, units, *_ = trade
                if trade_day != day:
                    raise ValueError("trade belongs to another journal day")
                for actor in (buyer, seller):
                    if actor in merchants:
                        moved[actor] += units
            for _, entry_day, _, _, kind, _, merchant, units, _ in transaction["labor_entries"]:
                if entry_day != day:
                    raise ValueError("labor event belongs to another journal day")
                if merchant in merchants:
                    if kind == 0:
                        granted[merchant] += units
                    elif kind == 1:
                        used[merchant] += units
            for (entry_day, merchant), units in transaction["handling"].items():
                if entry_day == day:
                    if units is None:
                        handling.pop(merchant, None)
                    else:
                        handling[merchant] = units
        elif frame.kind == Kind.COMMIT:
            if day is None or committed_day(wire)["day"] != day or handling.keys() - merchants.keys():
                raise ValueError("merchant records do not belong to the committed day")
            day_violates = False
            for actor, capacity in sorted(merchants.items()):
                actor_days += 1
                units, slots = moved[actor], granted[actor]
                if (units != handling.get(actor, 0) or used[actor] != (units + capacity - 1) // capacity
                        or used[actor] > slots):
                    raise ValueError(f"merchant {actor} on day {day} does not reconcile with the configured capacity")
                limit = slots * DESIGN_UNITS_PER_SLOT
                if units > limit:
                    violations += 1
                    day_violates = True
                    if len(violation_examples) < 10:
                        violation_examples.append({"day": day, "actor": actor, "units": units,
                                                   "allocated": slots, "design_limit": limit})
            if day_violates:
                violating_days.append(day)
            committed, day = day, None
    if committed != days or day is not None or merchants is None:
        raise ValueError("journal does not cover the complete committed run")
    config_matches = all(value == DESIGN_UNITS_PER_SLOT for value in merchants.values())
    return {"schema": "maes.village-merchant-capacity.v1", "run_id": config["run_id"], "seed": config["seed"],
            "journal_sha256": digest, "committed_days": committed, "merchant_days": actor_days,
            "configured_units_per_slot": merchants, "design_units_per_slot": DESIGN_UNITS_PER_SLOT,
            "configuration_matches_design": config_matches, "design_violation_merchant_days": violations,
            "design_violation_days": violating_days, "examples": violation_examples,
            "passed": config_matches and not violations}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    try:
        result = check(args.run)
        with args.out.open("x", encoding="utf-8") as output:
            json.dump(result, output, indent=2)
            output.write("\n")
        return 0 if result["passed"] else 3
    except (ValueError, TypeError, KeyError, OSError) as error:
        parser.exit(2, f"merchant capacity: {error}\n")


if __name__ == "__main__":
    sys.exit(main())
