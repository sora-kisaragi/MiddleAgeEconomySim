"""Produce labeled presentation fixtures from an existing small-village audit."""

import argparse
from copy import deepcopy
import json
from pathlib import Path


def save(path, data):
    with path.open("x", encoding="utf-8") as stream:
        json.dump(data, stream, ensure_ascii=False, separators=(",", ":"))
        stream.write("\n")


def display_fixture(source, days, condition, *, partial=False):
    sample = deepcopy(source)
    sample["fixture_kind"] = "display-only"
    sample["run_id"] = "表示試験のための長い村名・木工と製パンと市場の比較"
    sample["condition"] = condition
    sample["seed"] = "42"
    sample["last_committed_day"] = sample["last_exported_day"] = str(days)
    sample["evidence_status"] = "partial" if partial else "complete"
    sample["simulation_status"] = "partial" if partial else "complete"
    sample["output_status"] = "partial" if partial else "complete"
    sample["exit_reason"] = "interrupted" if partial else "finished"
    sample["incomplete_day"] = str(days + 1) if partial else None
    sample["recovery_day"] = None
    sample["days"] = []
    for day in range(1, days + 1):
        row = deepcopy(source["days"][(day - 1) % len(source["days"])])
        row["day"] = day
        if condition == "S50" and day >= 31:
            row["fulfilled"] = str(max(0, int(row["fulfilled"]) - 2))
        if day in (7, 19):
            for item in row["products"]["rows"]:
                for trade in item["trades"].values():
                    trade["quantity"] = trade["amount"] = "0"
                    trade["price"] = None
        sample["days"].append(row)
    return sample


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--audit", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    with args.audit.open(encoding="utf-8") as stream:
        source = json.load(stream)
    if not source["days"]:
        parser.error("the source needs committed days")
    args.out.mkdir()
    save(args.out / "long-display.json", display_fixture(source, 3650, "B0"))
    test_runs = (("B0", 365, False), ("S50", 65, True), ("PMIN", 365, False))
    index = {
        "schema": "maes.village-run-index.v1", "fixture_kind": "display-only",
        "runs": [{"id": f"{condition}-42-365", "condition": condition, "seed": "42"}
                 for condition, _, _ in test_runs]
                + [{"id": "L20-42-365", "condition": "L20", "seed": "42"}],
    }
    for condition, days, partial in test_runs:
        folder = args.out / f"{condition}-42-365" / "audit"
        folder.mkdir(parents=True)
        save(folder / "audit.json", display_fixture(source, days, condition, partial=partial))
    save(args.out / "run-index.json", index)


if __name__ == "__main__":
    main()
