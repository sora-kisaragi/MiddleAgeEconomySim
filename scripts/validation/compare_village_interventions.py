#!/usr/bin/env python3
"""Reconcile dated village interventions and corresponding-seed differences."""

import argparse
from collections import Counter
from contextlib import closing
from copy import deepcopy
import csv
from fractions import Fraction
import json
from math import ceil
from pathlib import Path

from audit_village_run import audit, decimal, rational
from run_village_suite import digest, verify_plan
from village_journal import Kind, Wire, command, committed_day, frames, opening


SHORTFALLS = ("consumption_choice", "cash_shortage", "no_seller", "search_limit",
              "policy_choice", "idle_seller", "handling_limit", "stock_shortage")
FISCAL_FIELDS = ("owner_capital", *(f"loan_{field}_{kind}" for kind in (0, 2, 3, 4)
                                    for field in ("event", "principal", "interest")),
                 "loan_interest_accrued", "loan_accrual_events", "loan_entered_due", "loan_entered_overdue",
                 "loan_entered_repaid", "loan_entered_written_off")
LOAN_TRANSITIONS = {1: "loan_entered_due", 2: "loan_entered_overdue",
                    3: "loan_entered_repaid", 4: "loan_entered_written_off"}
CSV_METRICS = ("food_need", "food_fulfilled", "wheat_batch_cap", "wheat_batched", "retail_units_sold")


def date_ratio(day, first, last, normal, during):
    return during if first <= day <= last else normal


def producer_wheat(archive):
    return {actor: row for actor, row in archive["extensions"]["primary-production.v1"].items()
            if row[0] == "grain"}


def checked_opening(base, observed, condition, window):
    expected = deepcopy(base)
    actual = deepcopy(observed)
    base_farms = producer_wheat(base)
    extensions = expected["extensions"]
    for info in (extensions, actual["extensions"]):
        del info["configuration-fingerprint.v1"]
    first, last = window["first_day"], window["last_day"]
    changes = {}
    if "wheat_capacity_ratio" in condition:
        numerator, denominator = condition["wheat_capacity_ratio"]
        production_window = {}
        for actor, fields in base_farms.items():
            regular = fields[3]
            applied = regular * numerator // denominator
            production_window[actor] = (first, last, regular, applied)
            envelope = max(regular, applied)
            extensions["primary-production.v1"][actor] = (*fields[:3], envelope, *fields[4:])
        extensions["production-windows.v1"] = production_window
        changes["wheat_capacity_windows"] = production_window
    if "household_food_need" in condition:
        extensions["food-need-window.v1"] = (first, last, 2, condition["household_food_need"])
        changes["food_need_window"] = extensions["food-need-window.v1"]
    if "opening_business_cash_ratio" in condition:
        numerator, denominator = condition["opening_business_cash_ratio"]
        lender = next(row["account"] for row in expected["actors"].values() if row["kind"] == 2)
        difference = 0
        for item in expected["actors"].values():
            if item["kind"] != 1:
                continue
            account = item["account"]
            before = expected["cash"][account]
            after = before * numerator // denominator
            expected["cash"][account] = after
            difference += before - after
        expected["cash"][lender] += difference
        changes["lender_opening_receipt"] = str(difference)
    if actual != expected:
        raise ValueError(f"day zero diverges from the allowed changes for {condition['id']}")
    if sum(actual["cash"].values()) != sum(base["cash"].values()):
        raise ValueError("opening monetary total changed")
    return changes


def opening_data(path):
    with closing(frames(path)) as records:
        raw = next(records)
    if raw.kind != Kind.OPENING:
        raise ValueError("the first event is not an opening")
    return opening(Wire(raw.payload))


def verified_observations(path, baseline=None):
    result = audit(path, baseline_path=baseline)
    source = path / "journal.bin"
    started = opening_data(source)
    included = {row["day"]: row for row in result["days"]}
    records = {}
    command_days = initialized_day = None
    handle = "merchant-handling.v1" in started["extensions"]
    farms = producer_wheat(started)
    schedules = started["extensions"].get("production-windows.v1", {})
    cash = started["cash"].copy()
    sectors = {
        actor["account"]: ("households" if actor["kind"] == 0 else
                           actor["key"].removeprefix("b-").rsplit("-", 1)[0] if actor["kind"] == 1 else
                           "lender" if actor["kind"] == 2 else "government")
        for actor in started["actors"].values()
    }
    for record in frames(source):
        wire = Wire(record.payload)
        if record.kind == Kind.START:
            initialized_day = wire.unsigned()
            command_days = Counter()
            actual = Counter()
        elif record.kind == Kind.COMMAND:
            order = command(wire, handle)
            for account, amounts in order["cash"].items():
                if amounts is None:
                    cash.pop(account, None)
                else:
                    cash[account] = amounts
            if order["tag"] == 20 and order["actor"] in farms and order["result"][1] != 2:
                actual[order["actor"]] += order["details"][1]
            for _, _, _, _, _, kind, principal, interest, _before, after in order["loan_entries"]:
                if kind in (0, 2, 3, 4):
                    command_days[f"loan_event_{kind}"] += 1
                    command_days[f"loan_principal_{kind}"] += principal
                    command_days[f"loan_interest_{kind}"] += interest
                elif kind == 1:
                    command_days["loan_accrual_events"] += 1
                    command_days["loan_interest_accrued"] += interest
                elif kind == 5 and after in LOAN_TRANSITIONS:
                    command_days[LOAN_TRANSITIONS[after]] += 1
            command_days["owner_capital"] += sum(entry[6] for entry in order["capital_history"])
        elif record.kind == Kind.COMMIT:
            detail = committed_day(wire)
            day = detail["day"]
            if day != initialized_day or day not in included:
                raise ValueError(f"the auditor and committed journals disagree on day {day}")
            current_limit = {actor: date_ratio(day, *schedules[actor]) if actor in schedules else row[3]
                             for actor, row in farms.items()}
            if any(actual[actor] > maximum for actor, maximum in current_limit.items()):
                raise ValueError(f"day {day}: actual farm batches exceed the dated maximum")
            economics = detail["extensions"]["economy-day.v1"]
            shortfalls = Counter()
            for household in economics[0].values():
                for reason, amount in household.items():
                    shortfalls[SHORTFALLS[reason]] += amount
            current = included[day]
            wanted = decimal(current["need"])
            fulfilled = decimal(current["fulfilled"])
            if sum(shortfalls.values()) != wanted - fulfilled:
                raise ValueError(f"day {day}: shortage causes do not sum to the unfilled demand")
            retail = {(row["product_id"], quote["seller"]): decimal(quote["price"])
                      for row in current["products"]["rows"] for quote in row["today_quotes"] if quote["channel"] == "0"}
            by_sector = Counter()
            for account, label in sectors.items():
                by_sector[label] += cash.get(account, 0)
            if sum(by_sector.values()) != decimal(current["cash"]):
                raise ValueError(f"day {day}: sector cash differs from the audited total")
            records[day] = {
                "daily": current,
                "cash": decimal(current["cash"]),
                "food_need": wanted,
                "food_fulfilled": fulfilled,
                "wheat_batched": sum(actual.values()),
                "wheat_batch_cap": sum(current_limit.values()),
                "farm_at_capacity": sum(actual[actor] == maximum for actor, maximum in current_limit.items()),
                "shortfalls": dict(sorted(shortfalls.items())),
                "retail": retail,
                "cash_by_sector": dict(sorted(by_sector.items())),
                "retail_units_sold": sum(decimal(row["trades"]["retail"]["quantity"])
                                         for row in current["products"]["rows"]),
                "fiscal_events": dict(sorted(command_days.items())),
            }
    return result, started, records


def validate_retail(records, base, rule, window):
    minimum = rule.get("retail_minimum_opening_reference_ratio")
    fixed = rule.get("fixed_retail_opening_quote")
    if not minimum and not fixed:
        return None
    if 1 not in records or 1 not in base:
        return {"status": "unassessed", "reason": "missing day 1 quote"}
    base_quotes = base[1]["retail"]
    if not base_quotes or records[1]["retail"] != base_quotes:
        raise ValueError("policy and B0 do not share the Day 1 retail quotes")
    group = {}
    for (product, _), quote in base_quotes.items():
        group.setdefault(product, []).append(quote)
    checks = {}
    missing = []
    missing_observations = {}
    days = range(window["first_day"], window["last_day"] + 1)
    for day in days:
        if day not in records:
            missing.append(day)
            continue
        quotes = records[day]["retail"]
        if not quotes.keys() <= base_quotes.keys():
            raise ValueError(f"day {day}: a regulated quote has no Day 1 price reference")
        if absent := base_quotes.keys() - quotes.keys():
            missing_observations[day] = [{"product_id": product, "seller": seller}
                                         for product, seller in sorted(absent)]
        for key, actual in quotes.items():
            product, seller = key
            if fixed:
                expected = base_quotes[key]
                valid = actual == expected
            else:
                average = Fraction(sum(group[product]), len(group[product]))
                expected = ceil(average * Fraction(*minimum))
                valid = actual >= expected
            if not valid:
                raise ValueError(f"day {day}: ProductId {product}, ShopActor {seller} price {actual}, expected {expected}")
        checks[day] = len(quotes)
    return {"status": "unassessed" if missing or missing_observations else "verified",
            "verified_days": list(checks), "missing_days": missing,
            "missing_retail_quotes": missing_observations,
            "comparison_reference": "b0_day_1_per_shop" if fixed else "b0_day_1_product_average_ceiling",
            "quotes_checked": sum(checks.values())}


def window_stat(data, bounds):
    if not set(range(bounds[0], bounds[1] + 1)) <= data.keys():
        return None
    rows = [data[day] for day in range(bounds[0], bounds[1] + 1)]
    totals = {field: sum(row[field] for row in rows)
              for field in ("food_need", "food_fulfilled", "wheat_batched", "wheat_batch_cap", "farm_at_capacity",
                            "retail_units_sold")}
    shortage, fiscal = Counter(), Counter()
    for row in rows:
        shortage.update(row["shortfalls"])
        fiscal.update(row["fiscal_events"])
    return dict(**{field: str(value) for field, value in totals.items()},
                fulfillment=rational(totals["food_fulfilled"], totals["food_need"]),
                cash_by_sector={name: {"first_day_end": str(opening),
                                       "last_day_end": str(rows[-1]["cash_by_sector"][name]),
                                       "minimum_day_end": str(min(row["cash_by_sector"][name] for row in rows))}
                                for name, opening in rows[0]["cash_by_sector"].items()},
                shortfall_by_reason={name: str(shortage[name]) for name in SHORTFALLS},
                fiscal_events={name: str(fiscal[name]) for name in FISCAL_FIELDS})


def percent_point_change(a, b):
    if not a or not b or not a["fulfillment"] or not b["fulfillment"]:
        return None
    x, y = a["fulfillment"], b["fulfillment"]
    value = 100 * (Fraction(int(x["numerator"]), int(x["denominator"]))
                   - Fraction(int(y["numerator"]), int(y["denominator"])))
    return rational(value.numerator, value.denominator)


def complete_duration(result, days):
    return (result["evidence_status"] == result["simulation_status"] == result["output_status"] == "complete"
            and result["exit_reason"] == "finished" and result["incomplete_day"] is None
            and decimal(result["last_committed_day"]) == decimal(result["last_exported_day"]) == days)


def write_window_csv(result, output):
    writer = csv.writer(output)
    writer.writerow(("condition", "seed", "trial_run_id", "reference_condition", "reference_run_id",
                     "period", "first_day", "last_day", "trial_observed", "reference_observed",
                     *(f"{side}_{field}" for side in ("trial", "reference") for field in CSV_METRICS),
                     "fulfillment_delta_pp", "actual_wheat_batches_delta"))
    for period, window in result["windows"].items():
        trial = window["observed"]
        for reference_condition, difference in window["comparisons"].items():
            reference = difference["reference"]
            fulfillment_delta = difference["fulfillment_delta_pp"]
            writer.writerow((result["condition"], result["seed"], result["run_id"], reference_condition,
                             result["reference_run_ids"].get(reference_condition), period, *window["days"],
                             int(trial is not None), int(reference is not None),
                             *((metrics or {}).get(field) for metrics in (trial, reference) for field in CSV_METRICS),
                             fulfillment_delta["display"] if fulfillment_delta is not None else None,
                             difference["actual_wheat_batches_delta"]))


def compare(plan, baseline, trial, extra):
    baseline_result, initial, baseline_days = verified_observations(baseline)
    trial_result, altered, changed_days = verified_observations(trial, baseline)
    identity_fields = ("seed", "scenario", "source_config_sha256", "code_revision")
    if baseline_result["condition"] != "B0" or any(baseline_result[field] != trial_result[field] for field in identity_fields):
        raise ValueError("comparisons require the same seed, profile and engine with B0 as a common reference")
    if (trial_result["source_config_sha256"], trial_result["code_revision"], trial_result["scenario"]) != (
            plan["files_sha256"][plan["baseline"]], plan["build_revision"], plan["scenario"]):
        raise ValueError("the archived observation does not match the frozen plan")
    if trial_result["seed"] not in plan["formal_seeds"] + plan["calibration_seeds"]:
        raise ValueError("seed was not specified in the frozen plan")
    rule = next(row for row in plan["conditions"] if row["id"] == trial_result["condition"])
    if rule["id"] == "B0":
        raise ValueError("specify an intervention run")
    start = checked_opening(initial, altered, rule, plan["intervention"])
    regulation = validate_retail(changed_days, baseline_days, rule, plan["intervention"])
    available = {"B0": (baseline_result, baseline_days)}
    requested = [rule["comparison"], *rule.get("supplementary_comparisons", ())]
    for path in extra:
        info, other_opening, rows = verified_observations(path, baseline)
        name = info["condition"]
        if name not in requested or name in available or any(info[f] != trial_result[f] for f in identity_fields):
            raise ValueError("an additional reference has an unexpected condition or run identity")
        checked_opening(initial, other_opening, next(row for row in plan["conditions"] if row["id"] == name),
                        plan["intervention"])
        available[name] = info, rows
    all_windows = {}
    for name in ("before", "intervention", "early_recovery", "late"):
        bounds = plan["windows"][name]
        current = window_stat(changed_days, bounds)
        pairs = {}
        for ref in requested:
            compared = window_stat(available[ref][1], bounds) if ref in available else None
            pairs[ref] = {"reference": compared, "fulfillment_delta_pp": percent_point_change(current, compared),
                          "actual_wheat_batches_delta": str(int(current["wheat_batched"]) - int(compared["wheat_batched"]))
                          if current is not None and compared is not None else None}
        all_windows[name] = {"days": bounds, "observed": current, "comparisons": pairs}
    inspected = {}
    window = plan["intervention"]
    for day in (window["first_day"] - 1, window["first_day"], window["last_day"], window["restore_day"]):
        if day in changed_days:
            visited = changed_days[day]
            inspected[str(day)] = {field: str(visited[field]) for field in (
                "cash", "food_need", "food_fulfilled", "wheat_batched", "wheat_batch_cap", "farm_at_capacity")}
            inspected[str(day)]["retail_quotes"] = [
                {"product_id": product, "seller": seller, "price": str(price)}
                for (product, seller), price in sorted(visited["retail"].items())
            ]
    return {"schema": "maes.village-intervention-evidence.v1",
            "run_id": trial_result["run_id"], "condition": rule["id"], "seed": trial_result["seed"],
            "code_revision": trial_result["code_revision"],
            "source_config_sha256": trial_result["source_config_sha256"], "opening_changes": start,
            "regulation": regulation, "intervention_boundary": inspected, "windows": all_windows,
            "trial_journal_sha256": trial_result["journal_sha256"], "exit_reason": trial_result["exit_reason"],
            "last_committed_day": trial_result["last_committed_day"],
            "reference_journals": {name: evidence["journal_sha256"] for name, (evidence, _) in available.items()},
            "reference_run_ids": {name: evidence["run_id"] for name, (evidence, _) in available.items()},
            "reference_recovery_days": {name: evidence["recovery_day"] for name, (evidence, _) in available.items()},
            "recovery_day": trial_result["recovery_day"],
            "formal_scope": trial_result["seed"] in plan["formal_seeds"],
            "reached_formal_duration": all(complete_duration(result, plan["formal_days"])
                                           for result in [trial_result, *(value[0] for value in available.values())])
                                       and set(requested) <= available.keys()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plan", type=Path, required=True)
    parser.add_argument("--baseline", type=Path, required=True)
    parser.add_argument("--trial", type=Path, required=True)
    parser.add_argument("--reference", type=Path, action="append", default=[])
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--csv", type=Path, help="also export the matched period comparisons")
    args = parser.parse_args()
    try:
        if args.csv is not None:
            destinations = (args.out, args.csv)
            if args.csv.resolve() == args.out.resolve():
                raise ValueError("the CSV must have its own new output path")
            for path in destinations:
                if path.exists() or path.is_symlink() or not path.parent.is_dir():
                    raise ValueError(f"expected a new output in an existing directory: {path}")
        plan_path = args.plan.resolve(strict=True)
        plan, _ = verify_plan(plan_path)
        result = compare(plan, args.baseline.resolve(strict=True), args.trial.resolve(strict=True),
                         [path.resolve(strict=True) for path in args.reference])
        result["plan_sha256"] = digest(plan_path)
        with args.out.open("x", encoding="utf-8") as output:
            json.dump(result, output, indent=2)
            output.write("\n")
        if args.csv is not None:
            with args.csv.open("x", encoding="utf-8", newline="") as output:
                write_window_csv(result, output)
    except (KeyError, OSError, StopIteration, TypeError, ValueError) as error:
        parser.exit(1, f"village intervention: {error}\n")


if __name__ == "__main__":
    main()
