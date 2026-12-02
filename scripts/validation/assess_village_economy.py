#!/usr/bin/env python3
"""Apply the frozen B0 life and circulation thresholds to an audited archive."""

import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path

from audit_village_run import audit, decimal, read_json, sha256
from village_journal import Kind, Wire, command, frames, opening


STAGES = ("farm", "forest", "bakery", "tools", "shop")
LOAN_ACTIONS = {0: "principal_received", 2: "interest_paid", 3: "principal_repaid", 4: "principal_written_off"}


def sector(actor):
    if actor["kind"] == 0:
        return "households"
    if actor["kind"] == 1:
        return actor["key"].removeprefix("b-").rsplit("-", 1)[0]
    return "lender" if actor["kind"] == 2 else "government"


def add_updates(records, delta):
    for identifier, value in delta.items():
        if value is None:
            records.pop(identifier)
        else:
            records[identifier] = value


def opening_assets(data):
    cash = {row["account"]: data["cash"].get(row["account"], 0)
            for row in data["actors"].values()}
    return cash, data["balances"].copy(), data["tools"].copy()


def cash_by_sector(cash, actors):
    result = Counter()
    for actor in actors.values():
        result[sector(actor)] += cash[actor["account"]]
    return result


def stocks(goods):
    result = Counter()
    for (_actor, product), units in goods.items():
        result[product] += units
    return result


def journal_economy(path, first, last, activity_windows):
    stats = Counter()
    operations = Counter()
    business_profit = Counter()
    activity = [Counter() for _ in activity_windows]
    produced, consumed = Counter(), Counter()
    support_requested = Counter()
    funding = defaultdict(Counter)
    funding_events = []
    liabilities = {}
    quotes = {}
    snapshots = {}
    minimum_sector_cash = {}
    minimum_account_cash = {}
    for frame in frames(path):
        wire = Wire(frame.payload)
        if frame.kind == Kind.OPENING:
            start = opening(wire)
            actors, edible = start["actors"], start["food"]
            cash, goods, tools = opening_assets(start)
            includes_handling = "merchant-handling.v1" in start["extensions"]
        elif frame.kind == Kind.START:
            day = wire.unsigned()
            quotes.clear()
        elif frame.kind == Kind.QUOTE and first <= day <= last:
            identifier, _, _, _, _, _, channel = wire.integers(7)
            quotes[identifier] = channel
        elif frame.kind == Kind.COMMAND:
            event = command(wire, includes_handling)
            for state, changes in ((cash, "cash"), (goods, "goods"),
                                   (tools, "tools"), (liabilities, "loans")):
                add_updates(state, event[changes])
            if not first <= day <= last:
                continue
            for _, _, _, _, actor, _, _, profit, _ in event["accounting_history"]:
                if sector(actors[actor]) in STAGES:
                    business_profit[actor] += profit
            for trade in event["trades"]:
                _, _, _, _, _, quote, buyer, seller, product, units, _, amount, *_ = trade
                buy_sector, sell_sector = sector(actors[buyer]), sector(actors[seller])
                if buy_sector == "households" and quotes[quote] == 0 and product in edible:
                    stats["household_living_spend"] += amount
                if buy_sector in STAGES:
                    operations[buyer] -= amount
                if sell_sector in STAGES:
                    operations[seller] += amount
                if sell_sector == "shop" and quotes[quote] == 0:
                    for totals, (lo, hi) in zip(activity, activity_windows):
                        if lo <= day <= hi:
                            totals[sell_sector] += units
            for _, _, _, _, kind, payer, recipient, gross, _, tax, *_ in event["income"]:
                stats["government_tax"] += tax
                if sector(actors[recipient]) == "households":
                    stats["household_wages" if kind == 0 else "household_distributions"] += gross
                    stats["household_tax"] += tax
                if kind == 0 and sector(actors[payer]) in STAGES:
                    operations[payer] -= gross
            for _, _, _, _, recipient, kind, requested, paid, unpaid in event["spending"]:
                stats["government_planned_spending"] += requested
                stats["government_spending"] += paid
                if kind == 0 and sector(actors[recipient]) == "households":
                    stats["household_support"] += paid
                    stats["unpaid_living_support"] += unpaid
                    support_requested[day, recipient] += requested
                if kind == 2 and sector(actors[recipient]) in STAGES:
                    operations[recipient] += paid
            for command_id, _, _, _, sender, business, amount, _ in event["capital_history"]:
                stats["capital_to_business"] += amount
                funding[sender]["capital_sent"] += amount
                funding[business]["capital_received"] += amount
                funding_events.append({"day": day, "command_id": str(command_id), "kind": "capital_contribution",
                                       "sender": str(sender), "recipient": str(business), "amount": str(amount)})
            for command_id, _, _, _, identifier, action, principal, interest, *_ in event["loan_entries"]:
                lender, borrower = liabilities[identifier][1:3]
                if action == 2 and sector(actors[borrower]) in STAGES:
                    operations[borrower] -= interest
                if action in (0, 3, 4):
                    stats[{0: "loan_originated", 3: "loan_repaid", 4: "loan_written_off"}[action]] += principal
                if action in LOAN_ACTIONS:
                    amount = interest if action == 2 else principal
                    funding[borrower][LOAN_ACTIONS[action]] += amount
                    lender_field = {0: "principal_lent", 2: "interest_received",
                                    3: "principal_received_on_repayment", 4: "principal_written_off"}[action]
                    funding[lender][lender_field] += amount
                    if action == 4:
                        funding[borrower]["interest_written_off"] += interest
                        funding[lender]["interest_written_off"] += interest
                    funding_events.append({"day": day, "command_id": str(command_id), "kind": LOAN_ACTIONS[action],
                                           "loan_id": str(identifier), "lender": str(lender), "borrower": str(borrower),
                                           "principal": str(principal), "interest": str(interest)})
            for _, _, _, _, actor, product, kind, units in event["goods_entries"]:
                if kind == 0:
                    produced[product] += units
                    role = sector(actors[actor])
                    if role != "shop":
                        for totals, (lo, hi) in zip(activity, activity_windows):
                            if lo <= day <= hi:
                                totals[role] += units
                elif kind in (3, 4, 5):
                    consumed[product] += units
            for _, _, _, _, _, kind, _, _, before, after in event["tool_entries"]:
                if kind == 0:
                    stats["tool_durability_created"] += after
                elif kind == 4:
                    stats["tool_durability_worn"] += before - after
        elif frame.kind == Kind.COMMIT:
            sector_cash = cash_by_sector(cash, actors) if first - 1 <= day <= last else None
            if sector_cash is not None:
                for name, amount in sector_cash.items():
                    minimum_sector_cash[name] = min(amount, minimum_sector_cash.get(name, amount))
                for identifier, amount in cash.items():
                    minimum_account_cash[identifier] = min(amount, minimum_account_cash.get(identifier, amount))
            if day in (first - 1, last):
                snapshots[day] = (sector_cash, stocks(goods), sum(tool[4] for tool in tools.values()), cash.copy())
            if day == last:
                break
    if len(snapshots) != 2:
        raise ValueError("the final circulation window is missing one or both committed boundaries")
    open_loans = [{"loan_id": str(identifier), "lender": str(loan[1]), "borrower": str(loan[2]),
                   "principal": str(loan[4]), "unpaid_interest": str(loan[5]), "due_day": loan[8],
                   "payment_due": loan[8] <= last}
                  for identifier, loan in sorted(liabilities.items()) if loan[10] not in (3, 4) and (loan[4] or loan[5])]
    past_due = [loan["loan_id"] for loan in open_loans if loan["payment_due"]]
    return {"stats": stats, "operations": operations, "activity": activity, "produced": produced,
            "consumed": consumed, "support_requested": support_requested, "actors": actors,
            "snapshots": snapshots, "past_due": past_due, "product_ids": set(start["products"]),
            "tool_products": set(start["tools_by_product"]), "minimum_sector_cash": minimum_sector_cash,
            "minimum_account_cash": minimum_account_cash, "open_loans": open_loans,
            "funding": funding, "funding_events": funding_events, "business_profit": business_profit}


def days_covered(result, first, last):
    return [row for row in result["days"] if first <= row["day"] <= last]


def food_assessment(result, plan):
    low, high = plan["windows"]["final_life"]
    rows = days_covered(result, low, high)
    limits = plan["thresholds"]
    total = sum(decimal(row["fulfilled"]) for row in rows)
    need = sum(decimal(row["need"]) for row in rows)
    households = {}
    failed = []
    for identifier, row in result["households"].items():
        individual = decimal(row["final_30_fulfilled"])
        required = decimal(row["final_30_need"])
        fasting = decimal(row["longest_fasting"])
        households[identifier] = {
            "fulfilled": str(individual), "need": str(required), "longest_fasting": str(fasting),
            "passed": required > 0 and individual * 10000 >= required * limits["late_minimum_individual_fulfillment_bps"]
                      and fasting <= limits["max_consecutive_complete_fasting"],
        }
        if not households[identifier]["passed"]:
            failed.append(identifier)
    total_pass = need > 0 and total * 10000 >= need * limits["late_population_fulfillment_bps"]
    return {"passed": total_pass and not failed, "population_fulfilled": str(total), "population_need": str(need),
            "population_passed": total_pass, "households": households, "failed_households": failed}


def depletion(opening, closing, bps):
    return closing * 10000 >= opening * (10000 - bps)


def stock_assessment(opening, closing, produced, consumed, limits, days):
    numerator, denominator = limits["maximum_accumulation_opening_ratio"]
    cap = max((opening * numerator + denominator - 1) // denominator,
              (consumed * limits["maximum_accumulation_average_use_days"] + days - 1) // days)
    numerator, denominator = limits["replenishment_minimum_ratio"]
    passed = produced * denominator >= consumed * numerator and 0 <= closing - opening <= cap
    return dict(opening=str(opening), closing=str(closing), produced=str(produced), consumed=str(consumed),
                accumulation_limit=str(cap), passed=passed)


def circulation(result, plan, settings):
    first, last = plan["windows"]["final_circulation"]
    limits = plan["thresholds"]
    stats = result["stats"]
    opening_cash, opening_stocks, opening_durability, initial_accounts = result["snapshots"][first - 1]
    closing_cash, closing_stocks, closing_durability, final_accounts = result["snapshots"][last]
    funding = result["funding"]
    sector_funding = defaultdict(Counter)
    for actor, balances in funding.items():
        sector_funding[sector(result["actors"][actor])].update(balances)
    fiscal = settings["fiscal"]
    adult_ids = sorted(actor for actor, row in result["actors"].items() if sector(row) == "households")
    eligible_ids = [identifier for identifier in adult_ids if identifier >= decimal(fiscal["first_support_recipient"])]
    per_person = decimal(fiscal["daily_support_per_person"])
    topup_count = decimal(fiscal["daily_support_topup_count"])
    topup_ids = set(adult_ids[-topup_count:]) if topup_count else set()
    missing_support = []
    scheduled_support = 0
    for day in range(first, last + 1):
        for identifier in adult_ids:
            planned = per_person + (identifier in topup_ids) if identifier in eligible_ids else 0
            scheduled_support += planned
            requested = result["support_requested"][day, identifier]
            if planned != requested:
                missing_support.append({"day": day, "actor_id": str(identifier),
                                        "planned": str(planned), "recorded": str(requested)})
    disposable = (stats["household_wages"] + stats["household_distributions"] +
                  stats["household_support"] - stats["household_tax"])
    values = {}
    by_stage = Counter()
    for identifier, actor in result["actors"].items():
        role = sector(actor)
        if role in STAGES:
            balance = result["operations"][identifier]
            by_stage[role] += balance
            values[str(identifier)] = {"stage": role, "operating_cash": str(balance),
                                       "accounting_profit": str(result["business_profit"][identifier]),
                                       "opening_cash": str(initial_accounts[actor["account"]]),
                                       "closing_cash": str(final_accounts[actor["account"]]),
                                       "minimum_day_end_cash": str(result["minimum_account_cash"][actor["account"]]),
                                       "funding": {name: str(amount) for name, amount in funding.get(identifier, {}).items()}}
    stock = {
        str(product): stock_assessment(opening_stocks[product], closing_stocks[product],
                                       result["produced"][product], result["consumed"][product], limits, last - first + 1)
        for product in sorted(result["product_ids"] - result["tool_products"])
    }
    stock["tool_durability"] = stock_assessment(opening_durability, closing_durability, stats["tool_durability_created"],
                                                stats["tool_durability_worn"], limits, last - first + 1)
    sectors = {
        name: {"opening_cash": str(opening_cash[name]), "closing_cash": str(closing_cash[name]),
               "minimum_day_end_cash": str(result["minimum_sector_cash"][name]),
               "funding": {key: str(amount) for key, amount in sector_funding[name].items()},
               "within_cash_loss_limit": depletion(opening_cash[name], closing_cash[name],
                                                    limits["maximum_sector_cash_loss_bps"]) if name != "lender" else None}
        for name in (*STAGES, "households", "government", "lender")
    }
    stage_activity = [{name: str(active[name]) for name in STAGES} for active in result["activity"]]
    lender = sector_funding["lender"]
    lender_cash_change = closing_cash["lender"] - opening_cash["lender"]
    lender_loan_cash = lender["interest_received"] + lender["principal_received_on_repayment"] - lender["principal_lent"]
    checks = {
        "household_recurring_cash": disposable >= stats["household_living_spend"],
        "government_recurring_cash": stats["government_tax"] >= stats["government_spending"],
        "planned_support_paid": len(missing_support) == 0 and stats["unpaid_living_support"] <= limits["maximum_unpaid_planned_support"],
        "stage_operating_cash": all(by_stage[name] >= limits["required_stage_operating_balance_minimum"] for name in STAGES),
        "all_stages_active": all(active[name] >= limits["minimum_activity_per_stage_per_window"]
                                 for name in STAGES for active in result["activity"]),
        "replenishment_and_accumulation": all(entry["passed"] for entry in stock.values()),
        "sector_cash_loss": all(entry["within_cash_loss_limit"] for name, entry in sectors.items() if name != "lender"),
        "past_due_obligations": len(result["past_due"]) <= limits["maximum_past_due_unfulfilled_obligations"],
    }
    return {"passed": all(checks.values()), "checks": checks,
            "recurring_flows": {key: str(value) for key, value in sorted(stats.items())},
            "household_disposable": str(disposable), "sector_cash": sectors, "businesses": values,
            "scheduled_living_support": str(scheduled_support),
            "lender_cash_reconciliation": {"observed_change": str(lender_cash_change), "loan_cash": str(lender_loan_cash),
                                           "residual": str(lender_cash_change - lender_loan_cash)},
            "stage_operating_cash": {name: str(by_stage[name]) for name in STAGES}, "activity_windows": stage_activity,
            "stocks": stock, "past_due_loans": result["past_due"], "outstanding_loans": result["open_loans"],
            "funding_events": result["funding_events"], "missing_support": missing_support}


def finished_baseline(evidence, plan):
    return (evidence["evidence_status"] == evidence["simulation_status"] == evidence["output_status"] == "complete"
            and evidence["exit_reason"] == "finished" and evidence["incomplete_day"] is None
            and decimal(evidence["last_committed_day"]) == decimal(evidence["last_exported_day"]) == plan["formal_days"])


def evaluate(path, plan_path):
    plan = read_json(plan_path)
    if plan["status"] != "frozen" or plan["schema"] != "maes.village-plan.v1":
        raise ValueError("assessment requires the frozen standard plan")
    for name, expected in plan["files_sha256"].items():
        location = (plan_path.parent / name).resolve()
        if not location.is_relative_to(plan_path.parent) or sha256(location) != expected:
            raise ValueError(f"frozen input differs: {name}")
    workspace = Path(__file__).resolve().parents[2]
    profile_path = workspace / "validation/village-v1/economy-assessment-profile.json"
    assessment_profile = read_json(profile_path)
    if (assessment_profile["schema"] != "maes.village-economy-assessment-profile.v1"
            or assessment_profile["plan_sha256"] != sha256(plan_path)
            or assessment_profile["assessor_sha256"] != sha256(Path(__file__))):
        raise ValueError("economic assessment does not match its frozen plan and verifier")
    for name in ("scripts/validation/audit_village_run.py", "scripts/validation/village_journal.py",
                 "validation/village-v1/metrics.schema.json"):
        if sha256(workspace / name) != plan["formal_verifier"]["paths_sha256"][name]:
            raise ValueError(f"independent verifier differs from the frozen plan: {name}")
    settings = read_json(plan_path.parent / plan["baseline"])
    evidence = audit(path)
    output = {"schema": "maes.village-economy.v1", "seed": evidence["seed"], "run_id": evidence["run_id"],
              "build_revision": evidence["code_revision"], "plan_sha256": sha256(plan_path),
              "assessment_profile_sha256": sha256(profile_path),
              "source_config_sha256": evidence["source_config_sha256"],
              "journal_sha256": evidence["journal_sha256"], "exit_reason": evidence["exit_reason"],
              "last_committed_day": evidence["last_committed_day"], "economic_status": "unassessed"}
    if (evidence["scenario"] != plan["scenario"] or evidence["condition"] != "B0"
            or evidence["seed"] not in plan["formal_seeds"]
            or evidence["code_revision"] != plan["build_revision"]
            or evidence["source_config_sha256"] != plan["files_sha256"][plan["baseline"]]):
        raise ValueError("the run does not identify a B0 observation under this frozen plan")
    if not finished_baseline(evidence, plan):
        return output
    if len(evidence["households"]) != decimal(settings["population"]):
        raise ValueError("the committed run does not contain the frozen household roster")
    output["mandatory_seed"] = evidence["seed"] == plan["baseline_success_seed"]
    output["life"] = food_assessment(evidence, plan)
    first, last = plan["windows"]["final_circulation"]
    output["circulation"] = circulation(journal_economy(path / "journal.bin", first, last,
                                        plan["thresholds"]["circulation_activity_windows"]), plan, settings)
    output["economic_status"] = "passed" if output["life"]["passed"] and output["circulation"]["passed"] else "failed"
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plan", type=Path, required=True)
    parser.add_argument("--run", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    try:
        result = evaluate(args.run.resolve(strict=True), args.plan.resolve(strict=True))
        with args.out.open("x", encoding="utf-8") as stream:
            json.dump(result, stream, indent=2)
            stream.write("\n")
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.exit(1, f"village economy: {error}\n")


if __name__ == "__main__":
    main()
