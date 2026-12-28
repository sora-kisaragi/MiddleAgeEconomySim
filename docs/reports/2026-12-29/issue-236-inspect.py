"""Audit a paired run and export the ordinary shop plan/settlement chain for #236."""
import csv
import json
import sys
from collections import defaultdict
from pathlib import Path

from audit_village_run import audit
from village_journal import Kind, Wire, command, decision, frames, opening, quote


def inspect(off, on, expected):
    if off.samefile(on):
        raise ValueError("diagnostic modes must have separate run directories")
    for root in (off, on):
        evidence = audit(root)
        observed = tuple(evidence[key] for key in (
            "scenario", "evidence_status", "last_committed_day", "last_exported_day"))
        if observed != (expected, "complete", "3", "3"):
            raise ValueError(f"{root}: unexpected audit result {observed}")
    off_files = {path.relative_to(off) for path in off.rglob("*") if path.is_file()}
    on_files = {path.relative_to(on) for path in on.rglob("*") if path.is_file()}
    if off_files != on_files or any((off / path).read_bytes() != (on / path).read_bytes() for path in off_files):
        raise ValueError("diagnostics changed the committed archive")

    trades, choices, retail = defaultdict(list), defaultdict(list), defaultdict(set)
    for frame in frames(on / "journal.bin"):
        wire = Wire(frame.payload)
        if frame.kind == Kind.OPENING:
            setup = opening(wire)
        elif frame.kind == Kind.COMMAND:
            change = command(wire, "merchant-handling.v1" in setup["extensions"])
            for row in change["trades"]:
                _, _, day, phase, _, _, buyer, _, product, units, _, amount, *_ = row
                if phase == 7:
                    trades[day, buyer].append((product, units, amount))
        elif frame.kind == Kind.DECISION:
            kind, (day, phase, _), actor, _, key, _, option, _, outcome, _ = decision(wire)
            if phase == 7 and ".stock.s" in key and kind == 0:
                choices[day, actor].append(f"{option}:{outcome}")
        elif frame.kind == Kind.QUOTE:
            _, seller, product, _, day, _, channel, _ = quote(wire)
            if channel == 0:
                retail[day, seller].add(product)

    previous = {}
    prior_inventory = setup["balances"]
    for day in range(1, 4):
        folder = on / f"day-{day}"
        stamp = json.loads((folder / "day.json").read_text(encoding="utf-8"))
        if (int(stamp["day"]), int(stamp["next_day"]["effective_day"])) != (day, day + 1):
            raise ValueError(f"unexpected plan date on day {day}")
        if any(int(stamp[key]) != 0 for key in ("cash_residual", "inventory_residual", "debt_residual")):
            raise ValueError(f"nonzero residual on day {day}")
        with (folder / "inventory.csv").open(encoding="utf-8", newline="") as stream:
            inventory = {(int(row["actor_id"]), int(row["product_id"])): int(row["quantity"])
                         for row in csv.DictReader(stream)}
        shops = stamp["next_day"]["shops"]
        expected_actors = set(setup["extensions"]["merchant-handling.v1"])
        if (len(shops) != len(expected_actors)
                or {int(row["actor_id"]) for row in shops} != expected_actors
                or any(d == day and buyer not in expected_actors for d, buyer in trades)):
            raise ValueError(f"duplicate or missing merchant plan on day {day}")
        for row in shops:
            actor, product = int(row["actor_id"]), int(row["product_id"])
            buys = trades[day, actor]
            announced = retail[day, actor]
            last = previous.get(actor)
            if not announced:
                raise ValueError(f"missing retail quote: day {day}, merchant {actor}")
            if (announced != {product} or any(item[0] != product for item in buys)
                    or (last is not None and last["product_id"] != row["product_id"])):
                raise ValueError(f"single-product prediction refuted: day {day}, merchant {actor}")
            paid = sum(item[2] for item in buys)
            if last is not None and paid > int(last["stock_budget"]):
                raise ValueError(f"committed budget exceeded: day {day}, merchant {actor}")
            yield (expected, day, actor, product, "/".join(map(str, sorted(announced))),
                   last["target_stock"] if last else "", last["stock_budget"] if last else "",
                   prior_inventory.get((actor, product), 0), len(choices[day, actor]), len(buys),
                   sum(item[1] for item in buys), paid, inventory[actor, product],
                   row["target_stock"], row["stock_budget"])
        previous = {int(row["actor_id"]): row for row in shops}
        prior_inventory = inventory


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit("usage: issue-236-inspect.py OFF_ARCHIVE ON_ARCHIVE SCENARIO")
    out = csv.writer(sys.stdout, lineterminator="\n")
    out.writerow(("scenario", "day", "merchant", "product", "retail_products", "prior_target", "prior_budget",
                  "opening_stock", "stage7_choices", "wholesale_trades", "wholesale_units", "wholesale_cash",
                  "closing_stock", "next_target", "next_budget"))
    out.writerows(inspect(Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3]))
