#!/usr/bin/env python3
"""Audit a saved village run by independently replaying committed journal facts."""

import argparse
from collections import Counter, deque
from contextlib import ExitStack
import csv
from decimal import Decimal, localcontext
from fractions import Fraction
import hashlib
import json
from pathlib import Path
import shutil
import tempfile
import re
import sys

from village_journal import Kind, JournalError, MAX_INT, Wire, frames, opening, command, committed_day, decision, quote


def decimal(text, *, signed=False):
    pattern = r"0|-?[1-9][0-9]*" if signed else r"0|[1-9][0-9]*"
    if not isinstance(text, str) or re.fullmatch(pattern, text) is None:
        raise JournalError(f"invalid 64-bit decimal field: {text!r}")
    value = int(text)
    if not -MAX_INT - 1 <= value <= MAX_INT:
        raise JournalError(f"decimal field outside 64-bit range: {text}")
    return value


def read_json(path):
    with path.open(encoding="utf-8") as source:
        return json.load(source)


def sha256(path):
    with path.open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def apply_delta(target, delta):
    for key, after in delta.items():
        if after is None:
            if key not in target:
                raise JournalError(f"delta removes missing key: {key}")
            del target[key]
        else:
            target[key] = after


def check_changes(table, delta, movements, label):
    changes = set(delta) | {key for key, amount in movements.items() if amount}
    for key in sorted(changes):
        previous = table.get(key, 0)
        after = delta.get(key, previous)
        after = 0 if after is None else after
        expected = previous + movements.get(key, 0)
        if after != expected or not 0 <= after <= MAX_INT:
            raise JournalError(f"{label} ID {key}, expected {expected}, found {after}, residual {after - expected}")
    apply_delta(table, delta)


class Audit:
    def __init__(self, setup, config, baseline_prices=None):
        self.config = config
        self.baseline_prices = baseline_prices
        self.scenario = setup["scenario"]
        self.actors = setup["actors"]
        self.accounts = {actor: row["account"] for actor, row in self.actors.items()}
        if len(set(self.accounts.values())) != len(self.accounts):
            raise JournalError("duplicate opening account")
        self.government = next(actor for actor, row in self.actors.items() if row["kind"] == 3)
        self.food_units = setup["food"]
        self.product_ids = setup["products"]
        self.recipes = setup["recipes"]
        self.tools_by_product = setup["tools_by_product"]
        balances = setup["cash"]
        if not balances.keys() <= set(self.accounts.values()):
            raise JournalError("cash is assigned to an unregistered opening account")
        self.cash = {account: balances.get(account, 0) for account in self.accounts.values()}
        self.total = sum(self.cash.values())
        if self.total > MAX_INT:
            raise JournalError("opening cash total exceeds its 64-bit range")
        self.goods = setup["balances"].copy()
        self.tools = setup["tools"].copy()
        self.costs = setup["costs"].copy()
        self.loans = {}
        self.labor = {}
        self.capacities = {(1, actor): amount for actor, amount in setup["capacities"].items()}
        self.opening_labor = Counter()
        for employer, units in setup["labor"].items():
            self.opening_labor[self.actors[employer]["owner"]] += units
        self.intents = {}
        self.orders = {}
        self.handling = {}
        self.tax = {}
        self.tax_rate = setup["tax_rate"]
        if self.tax_rate != decimal(config["tax_bps"]) or self.tax_rate > 10000:
            raise JournalError("opening income tax rate differs from configuration")
        self.check_opening()
        self.quotes = {}
        self.quote_keys = set()
        self.daily_quotes = {}
        self.commands = set()
        self.open_day = None
        self.day = 0
        self.version = 0
        self.latest_price_book = {}
        self.extensions = setup["extensions"]
        if self.scenario == "village-standard":
            self.check_configuration_fingerprint()
        self.metrics = []
        self.households = {}
        self.life_total = Counter()
        self.life_need = Counter()
        self.longest_fasting = Counter()
        self.final_life_total = Counter()
        self.final_life_need = Counter()
        self.recovery_history = deque(maxlen=14)
        self.recovery_day = None
        self.impairment_streak = 0
        self.impaired = False
        self.intent_trades = {}
        self.labor_tracked = {}
        self.product_rules = {product: 0 if product in self.food_units else 2 for product in self.product_ids}
        labels = {}
        for row in config["products"]:
            product = decimal(row["product_id"])
            if product in labels or decimal(row["food_units"]) != self.food_units.get(product, 0):
                raise JournalError(f"opening product metadata differs for ProductId {product}")
            labels[product] = row["label"]
        if labels.keys() != self.product_ids:
            raise JournalError("opening export does not cover the registered products")
        village_labels = {1: "パン", 2: "道具", 3: "小麦", 4: "木材"}
        if "village-checkpoints.v1" in self.extensions and labels != village_labels:
            raise JournalError("configured opening product labels differ from the fixed catalog")
        self.start_day()

    def check_configuration_fingerprint(self):
        source = self.config.get("source_config_sha256", "")
        seed = self.config["seed"]
        condition = self.config.get("condition", "B0")
        if (not re.fullmatch(r"[0-9a-f]{64}", source) or not re.fullmatch(r"0|[1-9][0-9]{0,19}", seed)
                or int(seed) >= (1 << 64) or condition not in ("B0", "S50", "D150", "O150", "SD", "L20", "PMIN", "PFIX")):
            raise JournalError("invalid standard configuration fingerprint inputs")
        evidence = f"{source}\nseed {seed}"
        if condition != "B0":
            evidence += f"\ncondition {condition}"
        expected = hashlib.sha256(evidence.encode("utf-8")).hexdigest()
        if self.extensions.get("configuration-fingerprint.v1") != expected:
            raise JournalError("standard seed, condition or source SHA-256 differs from the opening journal")

    def check_opening(self):
        labels = ("person", "business", "lender", "government")
        seen = set()
        for row in self.config["actors"]:
            actor = decimal(row["actor_id"])
            expected = self.actors[actor]
            account = decimal(row["account_id"])
            owner = None if row["owner"] is None else decimal(row["owner"])
            if (actor in seen or (account, row["key"], row["kind"], owner) !=
                    (expected["account"], expected["key"], labels[expected["kind"]], expected["owner"])
                    or decimal(row["cash"]) != self.cash[account]):
                raise JournalError(f"opening actor or account differs for actor {actor}, account {account}")
            seen.add(actor)
        if seen != self.actors.keys():
            raise JournalError("opening export is missing registered actors")
        inventory = []
        for row in self.config["initial_inventory"]:
            key = decimal(row["actor_id"]), decimal(row["product_id"])
            inventory.append((key, (decimal(row["quantity"]), decimal(row["book_value"]))))
        expected_inventory = {key: (amount, self.costs.get(key, 0)) for key, amount in self.goods.items()}
        if len(inventory) != len(expected_inventory) or dict(inventory) != expected_inventory:
            raise JournalError("opening inventory quantity or book value differs from the journal")
        exported_tools = {}
        for row in self.config["initial_tools"]:
            values = tuple(decimal(row[key]) for key in ("tool_id", "owner", "product_id", "initial_durability",
                                                           "remaining_durability", "book_value", "state"))
            if values[0] in exported_tools:
                raise JournalError(f"opening ToolId repeated: {values[0]}")
            exported_tools[values[0]] = values
        if exported_tools != self.tools:
            raise JournalError("opening ToolId, ownership or book values differ from the journal")

    def start_day(self):
        self.meals = Counter()
        self.trade_totals = {}
        self.wages = Counter()
        self.distributions = Counter()
        self.withheld = Counter()
        self.government_spending = Counter()
        self.profit = Counter()
        self.operations = Counter()
        self.daily_quotes.clear()
        self.goods_flows = Counter()
        self.food_expenditure = 0
        self.daily_intents = set()
        self.pending_decisions = {}
        self.last_decision_time = None
        self.command_results = {}
        self.daily_granted = Counter()

    def open(self, wire):
        day, version = wire.integers(2)
        wire.finished()
        if self.open_day is not None or day != self.day + 1 or version != self.version:
            raise JournalError("invalid day start or version")
        self.open_day = day
        self.start_day()
        if day == 1:
            self.daily_granted.update(self.opening_labor)

    def record_quote(self, row):
        quote_id, seller, product, unit_price, day, _version, channel, store = row
        key = seller, product, channel
        if (day != self.open_day or quote_id in self.quotes or (day, key) in self.quote_keys
                or not unit_price or seller not in self.accounts or product not in self.product_ids):
            raise JournalError(f"invalid or repeated quote {quote_id}")
        if self.latest_price_book and self.latest_price_book.get(key) != unit_price:
            raise JournalError(f"quote {quote_id} diverges from the previous committed price")
        if store is not None and store != self.actors[seller]["store"]:
            raise JournalError(f"quote {quote_id} belongs to a different store")
        self.quotes[quote_id] = row
        self.daily_quotes[quote_id] = row
        self.quote_keys.add((day, key))

    def record_decision(self, record):
        kind, clock, actor, run, identifier, input_hash, candidate, reason, outcome, command_id = record
        if (clock[0] != self.open_day or not 2 <= clock[1] <= 12 or clock[1] == 10 or not clock[2]
                or actor not in self.actors or self.actors[actor]["kind"] not in (0, 1)):
            raise JournalError(f"decision {identifier} is outside an eligible open day or actor")
        valid_id = r"[A-Za-z0-9_.-]{1,96}"
        if not re.fullmatch(valid_id, identifier) or not re.fullmatch(valid_id, run):
            raise JournalError("invalid decision identifier")
        identity = clock, actor, run, input_hash, candidate, reason
        previous = self.last_decision_time
        if kind != 1 and (self.pending_decisions or (previous and (clock[1] < previous[1] or clock[2] <= previous[2]))):
            raise JournalError(f"unordered decision {identifier}")
        if kind == 0:
            if command_id is not None or outcome != "SELECTED" or not re.fullmatch(r"[0-9a-f]{64}", input_hash):
                raise JournalError(f"invalid decision choice {identifier}")
            self.pending_decisions[identifier] = identity
        elif kind == 1:
            if self.pending_decisions.get(identifier) != identity:
                raise JournalError(f"decision result differs from its choice: {identifier}")
            if command_id is None:
                if outcome not in ("PASSED", "PREPARED", "STALE"):
                    raise JournalError(f"decision {identifier} lacks its settlement command")
            else:
                actual_clock, actual_actor, actual_hash, actual_status = self.command_results[command_id]
                if (actual_clock, actual_actor, actual_hash, ("APPLIED", "PARTIAL", "REJECTED")[actual_status]) != (
                        clock, actor, input_hash, outcome):
                    raise JournalError(f"decision {identifier} differs from its settlement command")
            del self.pending_decisions[identifier]
        elif kind == 2:
            if (command_id is not None or input_hash or candidate or outcome != reason or outcome not in (
                    "SEARCH_LIMIT", "FILLED", "BUDGET_EXHAUSTED", "OFFERS_EXHAUSTED",
                    "POLICY_PASS", "STALE_STATE", "UNIT_LIMIT")):
                raise JournalError(f"invalid search end: {identifier}")
        else:
            raise JournalError(f"unknown decision record kind: {kind}")
        self.last_decision_time = clock

    def movement(self, deltas, source, recipient, amount):
        deltas[self.accounts[source]] -= amount
        deltas[self.accounts[recipient]] += amount

    def tally_cash(self, row):
        changes = Counter()
        tag = row["tag"]
        details = row["details"]
        if tag == 1 and row["result"][1] != 2:
            source, payments, _paid_goods = details
            for recipient, amount in payments:
                changes[source] -= amount
                changes[recipient] += amount
        for trade in row["trades"]:
            trade_id, cmd, day, phase, sequence, quote_id, buyer, seller, product, units, price, amount, *_ = trade
            if cmd != row["id"] or (day, phase, sequence) != row["clock"] or units * price != amount:
                raise JournalError(f"trade {trade_id} has an inconsistent command or consideration")
            published = self.quotes[quote_id]
            if (seller, product, price, day) != published[1:5]:
                raise JournalError(f"trade {trade_id} differs from its quote")
            self.movement(changes, buyer, seller, amount)
            key = product, published[6]
            units_before, value_before = self.trade_totals.get(key, (0, 0))
            self.trade_totals[key] = (units_before + units, value_before + amount)
            if published[6] == 0 and product in self.food_units and self.actors[buyer]["kind"] == 0:
                self.food_expenditure += amount
            intent_id = trade[-2]
            if intent_id is not None:
                purchased, spent = self.intent_trades.setdefault(intent_id, (Counter(), 0))
                purchased[product] += units
                self.intent_trades[intent_id] = purchased, spent + amount
        for entry in row["income"]:
            _, _, _, _, kind, payer, recipient, gross, net, tax, cum_gross, cum_tax = entry
            prior_gross, prior_tax = self.tax.get(recipient, (0, 0))
            expected_gross = prior_gross + gross
            expected_tax = expected_gross * self.tax_rate // 10000
            if (cum_gross, cum_tax, tax, net) != (
                    expected_gross, expected_tax, expected_tax - prior_tax, gross - tax):
                raise JournalError(f"tax calculation mismatch for actor {recipient}")
            self.tax[recipient] = cum_gross, cum_tax
            self.movement(changes, payer, recipient, net)
            self.movement(changes, payer, self.government, tax)
            (self.wages if kind == 0 else self.distributions)[recipient] += gross
            self.withheld[recipient] += tax
        for entry in row["spending"]:
            _, _, _, _, recipient, kind, requested, paid, unmet = entry
            if paid + unmet != requested or kind not in (0, 1, 2):
                raise JournalError(f"unreconciled government spending for actor {recipient}")
            if kind != 1:
                self.movement(changes, self.government, recipient, paid)
            self.government_spending[kind] += paid
        for entry in row["capital_history"]:
            _, _, _, _, owner, business, amount, _paid_in = entry
            self.movement(changes, owner, business, amount)
        for entry in row["loan_entries"]:
            _, _, _, _, loan_id, kind, principal, interest, *_ = entry
            contract = row["loans"].get(loan_id) or self.loans[loan_id]
            _, lender, borrower, *_ = contract
            if kind == 0:
                self.movement(changes, lender, borrower, principal)
            elif kind == 2:
                self.movement(changes, borrower, lender, interest)
            elif kind == 3:
                self.movement(changes, borrower, lender, principal)
        check_changes(self.cash, row["cash"], changes, "cash account")

    def check_tool_events(self, row):
        changed = {}
        for cmd, day, phase, sequence, identifier, kind, owner_before, owner_after, before, after in row["tool_entries"]:
            if cmd != row["id"] or (day, phase, sequence) != row["clock"]:
                raise JournalError(f"ToolId {identifier} belongs to another command")
            original = self.tools.get(identifier)
            if kind == 0:
                target = row["tools"].get(identifier)
                if original or identifier in changed or before or owner_before != owner_after or target is None:
                    raise JournalError(f"ToolId {identifier} has inconsistent creation")
                expected = self.tools_by_product[target[2]]
                if after != expected:
                    raise JournalError(f"ToolId {identifier} initial durability differs from its definition")
                changed[identifier] = owner_after, after, 0
                continue
            if identifier not in changed:
                if original is None:
                    raise JournalError(f"ToolId {identifier} is missing before its movement")
                changed[identifier] = original[1], original[4], original[6]
            owner, durability, state = changed[identifier]
            if owner_before != owner or before != durability or state == 2:
                raise JournalError(f"ToolId {identifier} owner or durability differs before its movement")
            if kind in (1, 2) and owner_before == owner_after and after == before:
                state = int(kind == 1)
            elif kind == 3 and owner_before != owner_after and after == before and state == 0:
                state = 0
            elif kind == 4 and owner_before == owner_after and after < before:
                pass
            elif kind == 5 and owner_before == owner_after and not before and not after:
                state = 2
            else:
                raise JournalError(f"ToolId {identifier} has an invalid tool transition")
            changed[identifier] = owner_after, after, state
        for identifier, target in row["tools"].items():
            initial = self.tools.get(identifier)
            expected = changed.get(identifier)
            if expected is None and initial:
                expected = initial[1], initial[4], initial[6]
            if target is None or (target[1], target[4], target[6]) != expected:
                raise JournalError(f"ToolId {identifier} journal postings do not match the asset delta")
        if not changed.keys() <= row["tools"].keys():
            raise JournalError("tool movement is missing its asset delta")

    def check_production(self, row):
        if row["result"][1] == 2 or row["tag"] not in (2, 20):
            return
        recipe, batches = row["details"][:2]
        actor = row["actor"]
        if row["tag"] == 20 and actor in self.extensions.get("primary-production.v1", {}):
            production = self.extensions["primary-production.v1"][actor]
            if production[0] != recipe:
                raise JournalError(f"production recipe differs for actor {actor}")
            inputs, outputs = {}, {production[1]: production[4]}
        else:
            inputs, outputs, _labor = self.recipes[recipe]
        used, produced = Counter(), Counter()
        for _cmd, _day, _phase, _sequence, owner, product, kind, quantity in row["goods_entries"]:
            if owner != actor:
                raise JournalError(f"production assets went to another actor: {actor}")
            if kind == 0:
                produced[product] += quantity
            elif kind == 3:
                used[product] += quantity
            elif kind != 5 or product not in self.tools_by_product:
                raise JournalError(f"unexpected movement in production for actor {actor}: {kind}")
        if dict(used) != {product: amount * batches for product, amount in inputs.items()} or dict(produced) != {
                product: amount * batches for product, amount in outputs.items()}:
            raise JournalError(f"production input or output does not match its recipe for actor {actor}: {recipe}")

    def tally_goods(self, row):
        goods = Counter()
        tool_counts = Counter()
        losses = {2, 3, 4, 5}
        self.check_production(row)
        for entry in row["goods_entries"]:
            cmd, day, phase, sequence, actor, product, kind, quantity = entry
            if cmd != row["id"] or (day, phase, sequence) != row["clock"] or kind not in range(6):
                raise JournalError(f"invalid goods posting for actor {actor}, product {product}")
            change = -quantity if kind in losses else quantity
            self.goods_flows[product, kind] += quantity
            if product in self.tools_by_product:
                tool_counts[actor, product] += change
            else:
                goods[actor, product] += change
            if kind == 4 and product in self.food_units and self.actors[actor]["kind"] == 0:
                self.meals[actor] += quantity * self.food_units[product]
        check_changes(self.goods, row["goods"], goods, "inventory")
        self.check_tool_events(row)
        expected_count = Counter()
        for identifier, after in row["tools"].items():
            before = self.tools.get(identifier)
            if before is not None and before[-1] != 2:
                expected_count[before[1], before[2]] -= 1
            if after is None or after[0] != identifier or after[-1] not in (0, 1, 2) or after[4] > after[3]:
                raise JournalError(f"invalid new tool state for ToolId {identifier}")
            if after[-1] != 2:
                expected_count[after[1], after[2]] += 1
        if any(tool_counts[key] != expected_count[key] for key in tool_counts.keys() | expected_count.keys()):
            raise JournalError("tool ownership movement differs from the corresponding goods entries")
        apply_delta(self.tools, row["tools"])
        apply_delta(self.costs, row["costs"])

    def tally_loans(self, row):
        events = {}
        for cmd, day, phase, sequence, identifier, *details in row["loan_entries"]:
            if cmd != row["id"] or (day, phase, sequence) != row["clock"]:
                raise JournalError(f"loan {identifier} event belongs to another command")
            events.setdefault(identifier, []).append(details)
        if not events.keys() <= row["loans"].keys():
            raise JournalError("loan event is missing its contract update")
        for identifier, contract in row["loans"].items():
            if contract is None:
                raise JournalError(f"loan {identifier} removed from permanent history")
            (record_id, lender, borrower, original, principal, interest, rate, start, due, last_accrual,
             state, grace, total_interest, repaid, paid_interest, waived, waived_interest) = contract
            if identifier != record_id or due != start + 30 or lender == borrower or last_accrual < start:
                raise JournalError(f"loan {identifier} has inconsistent identities or dates")
            if principal + repaid + waived != original:
                raise JournalError(f"loan {identifier} principal residual {principal + repaid + waived - original}")
            if interest + paid_interest + waived_interest != total_interest:
                raise JournalError(f"loan {identifier} interest residual {interest + paid_interest + waived_interest - total_interest}")
            if total_interest != original * rate * min(last_accrual - start, 30) // 300000:
                raise JournalError(f"loan {identifier} accrued interest does not match its dated contract")
            expected = self.loan_from_events(row, identifier, contract, events.get(identifier, []))
            if expected != (principal, interest, state, total_interest, repaid, paid_interest, waived, waived_interest):
                raise JournalError(f"loan {identifier} repayments, accrual or write-off differ from its journal events")
        apply_delta(self.loans, row["loans"])

    def loan_from_events(self, row, identifier, contract, events):
        previous = self.loans.get(identifier)
        if previous is None:
            if (row["tag"] != 5 or row["actor"] != contract[1] or
                    row["details"] != (contract[2], contract[3], contract[6], contract[11]) or
                    row["clock"][0] != contract[7] or not events or events[0][0] != 0):
                raise JournalError(f"loan {identifier} has no matching origination")
            balance = interest = state = accrued = repaid = paid = waived = forgiven = 0
        else:
            immutable = (0, 1, 2, 3, 6, 7, 8, 11)
            if any(contract[i] != previous[i] for i in immutable) or contract[9] < previous[9]:
                raise JournalError(f"loan {identifier} changed the original contract or accrual day")
            balance, interest, state, accrued, repaid, paid, waived, forgiven = (previous[i] for i in (4, 5, 10, 12, 13, 14, 15, 16))
        for index, (kind, principal, interest_delta, before, after) in enumerate(events):
            if kind == 0 and previous is None and index == 0 and principal == contract[3] and not interest_delta:
                balance = principal
            elif kind == 1 and principal == balance and interest_delta:
                interest += interest_delta
                accrued += interest_delta
            elif kind == 2 and not principal and 0 < interest_delta <= interest:
                interest -= interest_delta
                paid += interest_delta
            elif kind == 3 and not interest_delta and 0 < principal <= balance:
                balance -= principal
                repaid += principal
            elif kind == 4 and principal == balance and interest_delta == interest:
                balance -= principal
                interest -= interest_delta
                waived += principal
                forgiven += interest_delta
            elif kind == 5 and before == state and after in (0, 1, 2, 3, 4) and principal == balance and not interest_delta:
                state = after
            else:
                raise JournalError(f"loan {identifier} has an invalid financial event {kind}")
        return balance, interest, state, accrued, repaid, paid, waived, forgiven

    def settle(self, row):
        day, _phase, _sequence = row["clock"]
        result_id, result_status, _cause, before, after, _amount, *_ = row["result"]
        if (day != self.open_day or row["id"] in self.commands or result_id != row["id"]
                or before != self.version or result_status not in (0, 1, 2)
                or after != before + (result_status != 2)):
            raise JournalError(f"invalid command identity, day or version: {row['id']}")
        self.commands.add(row["id"])
        decision_actor = row["details"][0] if row["tag"] in (5, 14) else row["actor"]
        self.command_results[row["id"]] = row["clock"], decision_actor, row["request_hash"], result_status
        self.tally_cash(row)
        self.tally_goods(row)
        self.tally_loans(row)
        for entry in row["accounting_history"]:
            _, _, _, _, actor, _kind, _amount, profit, operating_cash = entry
            self.profit[actor] += profit
            self.operations[actor] += operating_cash
        apply_delta(self.capacities, row["worker_capacities"])
        self.check_labor(row)
        self.check_intents(row)
        self.daily_intents.update(row["intents"])
        for name in ("labor", "intents", "orders", "handling"):
            apply_delta(getattr(self, name), row[name])
        self.version = after

    def check_labor(self, row):
        for _, day, _phase, _sequence, kind, worker, employer, units, wage in row["labor_entries"]:
            key = day, worker, employer
            granted, used, expired, paid = self.labor_tracked.get(key, (0, 0, 0, 0))
            if kind == 0:
                granted += units
                self.daily_granted[worker] += units
                paid += wage
            elif kind == 1:
                used += units
            elif kind == 2:
                expired += units
            else:
                raise JournalError(f"unknown labor movement for worker {worker}, employer {employer}")
            self.labor_tracked[key] = granted, used, expired, paid
        for key, slot in row["labor"].items():
            if slot is None:
                continue
            worker, employer, day, granted, remaining, consumed, expired, paid = slot
            if key != (day, worker, employer) or min(granted, remaining, consumed, expired, paid) < 0:
                raise JournalError(f"invalid labor slot for worker {worker}, employer {employer}")
            if granted != remaining + consumed + expired or (
                    key in self.labor_tracked and self.labor_tracked[key] != (granted, consumed, expired, paid)):
                raise JournalError(f"labor slots do not reconcile for worker {worker}, employer {employer}")

        for worker, granted in self.daily_granted.items():
            maximum = self.capacities.get((self.open_day, worker), 0)
            if granted > maximum:
                raise JournalError(f"labor allocated {granted} exceeds capacity {maximum} for worker {worker}")

    def check_intents(self, row):
        for intent_id, record in row["intents"].items():
            if record is None:
                raise JournalError(f"purchase intent {intent_id} was removed")
            (identifier, actor, day, target, held, required, budget, max_units, fulfilled,
             units, spent, _revision, purchases, _plan, targeted_product) = record
            tracked, paid = self.intent_trades.get(intent_id, (Counter(), 0))
            converted = sum(quantity * (self.food_units.get(product, 0) if targeted_product is None else int(product == targeted_product))
                            for product, quantity in tracked.items())
            if (identifier != intent_id or target - held != required or spent != paid or spent > budget
                    or units != sum(tracked.values()) or units > max_units or purchases != dict(tracked)
                    or fulfilled != min(required, converted)):
                raise JournalError(f"purchase intent {intent_id}, actor {actor}, day {day} does not reconcile")

    def inventory(self):
        quantities = self.goods.copy()
        values = self.costs.copy()
        for _tool, actor, product, _initial, _remaining, value, state in self.tools.values():
            if state == 2:
                continue
            key = actor, product
            quantities[key] = quantities.get(key, 0) + 1
            values[key] = values.get(key, 0) + value
        return quantities, values

    def debts(self):
        outstanding = {actor: [0, 0, 0, 0] for actor in self.actors}
        for _, lender, borrower, _, principal, interest, *_ in self.loans.values():
            outstanding[borrower][0] += principal
            outstanding[borrower][1] += interest
            outstanding[lender][2] += principal
            outstanding[lender][3] += interest
        return outstanding

    def close(self, ending):
        day = ending["day"]
        if self.open_day != day or ending["version"] != self.version or self.pending_decisions:
            raise JournalError("day commit diverges from the last command version")
        if sum(self.cash.values()) != self.total or ending["cash"] != self.total:
            raise JournalError(f"cash conservation differs from opening total {self.total}")
        life = ending["extensions"].get("life-day.v1", {})
        economic = ending["extensions"].get("economy-day.v1")
        qualified = {actor for actor, identity in self.actors.items() if identity["kind"] == 0}
        if (life or "village-checkpoints.v1" in self.extensions) and life.keys() != qualified:
            raise JournalError("committed life report does not cover the opening population")
        self.check_life(life, economic, ending["next_labor"])
        if economic:
            total_need = sum(entries[1] for entries in life.values())
            total_fulfilled = sum(entries[3] for entries in life.values())
            self.impairment_streak = self.impairment_streak + 1 if total_fulfilled * 2 < total_need else 0
            impaired = self.impairment_streak >= 14
            transition = impaired if self.impaired != impaired else None
            if economic[2:] != (self.impairment_streak, impaired, transition):
                raise JournalError("village impairment does not follow the independently aggregated food need")
            self.impaired = impaired
        next_village = ending["extensions"].get("village-day.v1")
        if "village-checkpoints.v1" in self.extensions and next_village is None:
            raise JournalError("configured village is missing its next-day checkpoint")
        if next_village is not None:
            self.check_checkpoint(day, next_village)
        self.day = day
        self.open_day = None
        fulfilled = sum(row[3] for row in life.values())
        need = sum(row[1] for row in life.values())
        impaired = bool(economic and economic[3])
        self.keep_recovery_window(day, life, fulfilled, need, impaired)
        self.metrics.append(dict(day=day, need=str(need), fulfilled=str(fulfilled), cash=str(self.total),
                                 impaired=impaired, food_purchase_per_fulfilled=rational(self.food_expenditure, fulfilled),
                                 products=self.day_prices(ending)))

    def check_checkpoint(self, day, next_village):
        effective, quotes, plans, shops = next_village
        if effective != day + 1:
            raise JournalError("next-day quote book has the wrong date")
        book = {(actor, product, channel): price for actor, product, channel, price in quotes}
        listed = {(record[1], record[2], record[6]) for record in self.daily_quotes.values()}
        if len(book) != len(quotes) or book.keys() != listed or any(not value for value in book.values()):
            raise JournalError("next-day quote book differs from the registered listing set")
        rules = {**self.extensions.get("primary-production.v1", {}), **self.extensions.get("processing-production.v1", {})}
        if plans.keys() != rules.keys() or shops.keys() != self.extensions.get("merchant-handling.v1", {}).keys():
            raise JournalError("next-day checkpoint lacks scheduled producers or retailers")
        for actor, plan in plans.items():
            recipe, version, target, planned, *budgets = plan
            if (recipe != rules[actor][0] or version != effective or planned > target or
                    sum(budgets) > self.cash[self.accounts[actor]]):
                raise JournalError(f"next-day production plan differs for actor {actor}")
            schedule = self.extensions.get("production-windows.v1", {}).get(actor)
            capacity = rules[actor][3]
            if schedule is not None:
                first, last, before, during = schedule
                capacity = during if first <= effective <= last else before
            if target > capacity:
                raise JournalError(f"next-day production exceeds scheduled capacity for actor {actor}")
        self.latest_price_book = book

    def keep_recovery_window(self, day, life, fulfilled, need, impaired):
        if day < 61 or self.recovery_day or not life:
            return
        if not need or fulfilled * 100 < need * 95 or impaired:
            self.recovery_history.clear()
            return
        self.recovery_history.append({actor: (row[3], row[1]) for actor, row in life.items()})
        if len(self.recovery_history) == 14 and all(
                sum(window[actor][0] for window in self.recovery_history) * 100 >=
                sum(window[actor][1] for window in self.recovery_history) * 90 for actor in life):
            self.recovery_day = day

    def day_prices(self, ending):
        rows = []
        references = {}
        for product, channel in sorted(self.product_rules.items()):
            active = [row for row in self.daily_quotes.values() if row[2] == product]
            relevant = [row[3] for row in active if row[6] == channel]
            reference = Fraction(sum(relevant), len(relevant)) if relevant else None
            references[product] = reference
            trades = {}
            for market in (0, 1, 2):
                units, amount = self.trade_totals.get((product, market), (0, 0))
                trades[("retail", "wholesale", "producer")[market]] = {
                    "quantity": str(units), "amount": str(amount), "price": rational(amount, units)}
            rows.append({"product_id": str(product), "today_quotes": [
                             {"seller": str(q[1]), "channel": str(q[6]), "price": str(q[3])} for q in active],
                         "today_reference": rational(reference.numerator, reference.denominator) if reference is not None else None,
                         "next_reference_from_simulator": str(ending["prices"][product]),
                         "production": str(self.goods_flows[product, 0]), "consumption": str(self.goods_flows[product, 4]),
                         "trades": trades})
        if self.day == 1 and self.config.get("condition", "B0") == "B0":
            self.baseline_prices = references
        basket = None
        if self.baseline_prices and all(ref is not None for ref in references.values()) and all(
                ref is not None for ref in self.baseline_prices.values()):
            index = sum(references.values()) * 100 / sum(self.baseline_prices.values())
            basket = rational(index.numerator, index.denominator)
        return {"rows": rows, "basket": basket}

    def life_summary(self):
        return {str(actor): {"fulfilled": str(self.life_total[actor]), "need": str(self.life_need[actor]),
                             "longest_fasting": str(self.longest_fasting[actor]),
                             "final_30_fulfilled": str(self.final_life_total[actor]),
                             "final_30_need": str(self.final_life_need[actor])}
                for actor in sorted(self.life_need)}

    def check_life(self, life, economic, next_labor):
        for actor, fields in life.items():
            capacity, need, actual, fulfilled, shortage, shortage_streak, fasting_streak, next_capacity, base, low = fields
            if capacity != self.capacities.get((self.open_day, actor)):
                raise JournalError(f"committed life capacity differs from worker capacity for actor {actor}")
            if self.meals[actor] != actual or min(need, actual) != fulfilled or need - fulfilled != shortage:
                raise JournalError(f"food shortage residual for actor {actor}")
            previous = self.households.get(actor)
            window = self.extensions.get("food-need-window.v1")
            if window:
                first, last, before, during = window
                expected_need = during if first <= self.open_day <= last else before
                if need != expected_need:
                    raise JournalError(f"food need differs from its schedule for actor {actor}")
            elif previous and need != previous[1]:
                raise JournalError(f"food need changed without a schedule for actor {actor}")
            if previous and (capacity != previous[7] or shortage_streak != (previous[5] + 1 if shortage else 0)
                             or fasting_streak != (previous[6] + 1 if not fulfilled else 0)):
                raise JournalError(f"household history does not continue for actor {actor}")
            if not need or next_capacity != low + (base - low) * fulfilled // need or next_labor[actor] != next_capacity:
                raise JournalError(f"incorrect next-day capacity for actor {actor}")
            self.life_total[actor] += fulfilled
            self.life_need[actor] += need
            self.longest_fasting[actor] = max(self.longest_fasting[actor], fasting_streak)
            if 336 <= self.open_day <= 365:
                self.final_life_total[actor] += fulfilled
                self.final_life_need[actor] += need
            if economic and sum(economic[0][actor].values()) != shortage:
                raise JournalError(f"shortage reasons do not reconcile for actor {actor}")
        self.households = life

    def check_output(self, run, identity, ending):
        path = run / f"day-{self.day}"
        self.check_actors(path / "actors.csv", identity, ending)
        self.check_inventory(path / "inventory.csv", identity)
        self.check_sectors(path / "sectors.csv", identity)
        exported = read_json(path / "day.json")
        if decimal(exported["day"]) != self.day or exported["run_id"] != identity:
            raise JournalError("day summary belongs to another run or day")
        for label in ("cash_residual", "inventory_residual", "debt_residual"):
            if decimal(exported[label], signed=True):
                raise JournalError(f"day export has nonzero {label}")
        if decimal(exported["cash"]) != self.total:
            raise JournalError("day cash export differs from independent total")
        observed_products = [decimal(product["product_id"]) for product in exported["products"]]
        if len(observed_products) != len(self.product_ids) or set(observed_products) != self.product_ids:
            raise JournalError("product table has missing, repeated or unregistered products")
        self.check_economy_export(exported, ending)
        self.check_checkpoint_export(exported.get("next_day"), ending["extensions"].get("village-day.v1"))
        for product in exported["products"]:
            item = decimal(product["product_id"])
            if decimal(product["next_reference_price"]) != ending["prices"][item]:
                raise JournalError(f"next reference price mismatch for product {item}")
            amount = sum(a for (p, _), (_, a) in self.trade_totals.items() if p == item)
            units = sum(q for (p, _), (q, _) in self.trade_totals.items() if p == item)
            report_price = product["executed_price"]
            if not units and report_price is not None:
                raise JournalError(f"non-null price for product {item} with no trade")
            if units and (report_price is None or (decimal(report_price["units"]), decimal(report_price["amount"])) != (units, amount)):
                raise JournalError(f"executed price mismatch for product {item}")

    def check_checkpoint_export(self, projection, committed):
        if committed is None:
            if projection is not None:
                raise JournalError("export includes a next-day checkpoint that was not committed")
            return
        effective, prices, plans, shops = committed
        if projection is None or decimal(projection["effective_day"]) != effective:
            raise JournalError("export is missing the committed next-day checkpoint")
        fields = ("seller", "product_id", "channel", "price")
        exported_prices = [tuple(decimal(row[field]) for field in fields) for row in projection["prices"]]
        if exported_prices != prices:
            raise JournalError("exported next-day prices differ from the committed book")
        fields = ("version", "target_batches", "planned_batches", "wages", "materials", "tools", "purchases", "reserve")
        exported_plans = [(decimal(row["actor_id"]), (row["recipe"], *[decimal(row[field]) for field in fields]))
                          for row in projection["plans"]]
        if len(exported_plans) != len(plans) or dict(exported_plans) != plans:
            raise JournalError("exported next-day producer plans differ from committed plans")
        fields = ("product_id", "target_stock", "labor_slots", "wages", "stock_budget", "reserve")
        exported_shops = [(decimal(row["actor_id"]), tuple(decimal(row[field]) for field in fields))
                          for row in projection["shops"]]
        if len(exported_shops) != len(shops) or dict(exported_shops) != shops:
            raise JournalError("exported next-day shop plans differ from committed plans")

    def check_economy_export(self, exported, ending):
        economy = ending["extensions"].get("economy-day.v1")
        projection = exported.get("economy")
        if economy is None:
            if projection is not None:
                raise JournalError("unrecorded economic day summary")
            return
        if (projection is None or decimal(projection["below_half_streak"]) != self.impairment_streak
                or projection["impaired"] is not self.impaired):
            raise JournalError("economic export has different impairment or streak")
        reason = ("CONSUMPTION_CHOICE", "CASH_SHORTAGE", "NO_SELLER", "SEARCH_LIMIT", "POLICY_CHOICE",
                  "IDLE_SELLER", "HANDLING_LIMIT", "STOCK_SHORTAGE")
        expected_shortages = {(actor, reason[code]): units for actor, portions in economy[0].items() for code, units in portions.items()}
        seen = set()
        for row in projection["shortfalls"]:
            key = decimal(row["actor_id"]), row["reason"]
            if key in seen or expected_shortages.get(key) != decimal(row["food"]):
                raise JournalError(f"food shortfall export differs for actor {key[0]}, reason {key[1]}")
            seen.add(key)
        if seen != expected_shortages.keys():
            missing = sorted(expected_shortages.keys() - seen)
            raise JournalError(f"food shortfall export omits entries: {missing}")
        expected_ops = economy[1]
        seen = set()
        names = ("PLAN", "DEMAND", "CASH", "MATERIALS", "LABOR", "CAPACITY", "STOCK")
        for row in projection["operations"]:
            identifier = decimal(row["actor_id"])
            active, code, activity, below_target, days_in_state, _days_for_reason, changed = expected_ops[identifier]
            expected_transition = None if changed is None else ("RESUMED" if changed else "WENT_IDLE")
            if (identifier in seen or row["active"] is not active or row["reason"] != names[code] or
                    decimal(row["activity"]) != activity or decimal(row["below_target"]) != below_target or
                    decimal(row["days_in_state"]) != days_in_state or row["transition"] != expected_transition):
                raise JournalError(f"business operation export differs for actor {identifier}")
            seen.add(identifier)
        if seen != expected_ops.keys():
            raise JournalError("business operation export omits registered actors")

    def check_sectors(self, path, identity):
        counts = {}
        debts = self.debts()
        names = ("person", "business", "lender", "government")
        for actor, source in self.actors.items():
            sector = counts.setdefault(names[source["kind"]], Counter())
            sector.update(cash=self.cash[self.accounts[actor]], wage_gross=self.wages[actor],
                          distribution_gross=self.distributions[actor], income_tax=self.withheld[actor],
                          profit=self.profit[actor], operating_cash=self.operations[actor],
                          debt_principal=debts[actor][0], debt_interest=debts[actor][1])
        seen = set()
        with path.open(encoding="utf-8", newline="") as source:
            for row in csv.DictReader(source):
                sector = row["kind"]
                if sector in seen or sector not in counts or row["run_id"] != identity or decimal(row["day"]) != self.day:
                    raise JournalError(f"foreign or duplicated sector export: {sector}")
                seen.add(sector)
                for field, expected in counts[sector].items():
                    residual = decimal(row[field], signed=field in ("profit", "operating_cash")) - expected
                    if residual:
                        raise JournalError(f"sector {sector}, {field} residual {residual}")
        if seen != counts.keys():
            raise JournalError("sector export has missing or unknown sectors")

    def check_actors(self, path, identity, ending):
        debts = self.debts()
        seen = set()
        with path.open(encoding="utf-8", newline="") as source:
            for row in csv.DictReader(source):
                actor, account = decimal(row["actor_id"]), decimal(row["account_id"])
                if actor in seen or row["run_id"] != identity or decimal(row["day"]) != self.day or self.accounts[actor] != account:
                    raise JournalError(f"foreign or repeated actor row for ID {actor}")
                seen.add(actor)
                principal, interest, claim_principal, claim_interest = debts[actor]
                expected = {"cash": self.cash[account], "wage_gross": self.wages[actor],
                            "distribution_gross": self.distributions[actor], "income_tax": self.withheld[actor],
                            "profit": self.profit[actor], "operating_cash": self.operations[actor],
                            "debt_principal": principal, "debt_interest": interest,
                            "claim_principal": claim_principal, "claim_interest": claim_interest}
                if actor in self.households:
                    _capacity, need, actual, fulfilled, shortage, *_ = self.households[actor]
                    expected.update(food_consumed=actual, food_need=need, food_fulfilled=fulfilled,
                                    food_shortage=shortage, next_labor=ending["next_labor"][actor])
                for field, value in expected.items():
                    actual = decimal(row[field], signed=field in ("profit", "operating_cash"))
                    if actual != value:
                        raise JournalError(f"actor {actor}, account {account}, {field} residual {actual - value}")
        if seen != self.actors.keys():
            raise JournalError("actor export has missing or unexpected IDs")

    def check_inventory(self, path, identity):
        quantities, costs = self.inventory()
        seen = set()
        with path.open(encoding="utf-8", newline="") as source:
            for row in csv.DictReader(source):
                key = decimal(row["actor_id"]), decimal(row["product_id"])
                if key in seen or row["run_id"] != identity or decimal(row["day"]) != self.day:
                    raise JournalError(f"foreign or repeated inventory row: {key}")
                seen.add(key)
                for field, truth in (("quantity", quantities), ("book_value", costs)):
                    residual = decimal(row[field]) - truth.get(key, 0)
                    if residual:
                        raise JournalError(f"inventory actor {key[0]}, product {key[1]}, {field} residual {residual}")
        expected = {(actor, product) for actor in self.actors for product in self.product_ids}
        if seen != expected:
            raise JournalError("inventory export has missing or unknown actor-product rows")


def rational(numerator, denominator):
    if not denominator:
        return None
    with localcontext() as context:
        context.prec = 48
        display = f"{Decimal(numerator) / Decimal(denominator):.12f}"
    return {"numerator": str(numerator), "denominator": str(denominator), "display": display}


def baseline_from(path, config):
    origin = audit(path.resolve(strict=True))
    if (origin["scenario"] != config["scenario"] or origin["seed"] != config["seed"] or
            origin["condition"] != "B0" or not origin["days"]
            or origin["days"][0]["day"] != 1 or decimal(origin["last_exported_day"]) < 1
            or origin.get("source_config_sha256") != config.get("source_config_sha256")):
        raise JournalError("the price denominator needs verified Day 1 of the same seed's B0 run")
    prices = {decimal(row["product_id"]): None if row["today_reference"] is None else Fraction(
                  decimal(row["today_reference"]["numerator"]), decimal(row["today_reference"]["denominator"]))
              for row in origin["days"][0]["products"]["rows"]}
    provenance = {"run_id": origin["run_id"], "seed": origin["seed"], "day": "1",
                  "journal_sha256": origin["journal_sha256"],
                  "source_config_sha256": origin.get("source_config_sha256")}
    return prices, provenance


def audit(run, baseline_path=None, tables=None):
    for name in ("config.json", "manifest.json"):
        if not (run / name).resolve().is_relative_to(run):
            raise JournalError(f"opening path is outside the run directory: {name}")
    config = read_json(run / "config.json")
    manifest = read_json(run / "manifest.json")
    identity = config["run_id"]
    baseline_prices, baseline_provenance = baseline_from(baseline_path, config) if baseline_path else (None, None)
    if manifest["run_id"] != identity:
        raise JournalError("configuration and manifest identify different runs")
    exported = decimal(manifest["last_exported_day"])
    committed = decimal(manifest["last_committed_day"])
    planned = decimal(config["planned_days"])
    if not 0 <= exported <= committed <= planned:
        raise JournalError("invalid planned, committed and exported day bounds")
    claimed_incomplete = None if manifest["incomplete_day"] is None else decimal(manifest["incomplete_day"])
    manifest_paths = {}
    for entry in manifest["files"]:
        name = Path(entry["path"])
        target = (run / name).resolve()
        if name.is_absolute() or ".." in name.parts or not target.is_relative_to(run) or name in manifest_paths:
            raise JournalError(f"invalid or duplicate manifest path: {name}")
        manifest_paths[name] = entry["sha256"]
    required_paths = {Path("config.json"), Path("journal.bin")}
    required_paths.update(Path(f"day-{day}/{file}") for day in range(1, exported + 1)
                          for file in ("actors.csv", "inventory.csv", "sectors.csv", "day.json"))
    missing_paths = required_paths - manifest_paths.keys()
    if missing_paths:
        raise JournalError("manifest omits required evidence: " + ", ".join(str(name) for name in sorted(missing_paths)))
    state = None
    for frame in frames(run / "journal.bin"):
        wire = Wire(frame.payload)
        try:
            if frame.kind == Kind.OPENING:
                if state is not None or frame.number != 1:
                    raise JournalError("opening must occur exactly once and first")
                state = Audit(opening(wire), config, baseline_prices)
                if state.scenario != config["scenario"]:
                    raise JournalError("opening scenario differs from the exported configuration")
            elif state is None:
                raise JournalError("journal record precedes opening")
            elif frame.kind == Kind.START:
                state.open(wire)
            elif frame.kind == Kind.COMMAND:
                state.settle(command(wire, "merchant-handling.v1" in state.extensions))
            elif frame.kind == Kind.QUOTE:
                state.record_quote(quote(wire))
            elif frame.kind == Kind.DECISION:
                state.record_decision(decision(wire))
            elif frame.kind == Kind.COMMIT:
                ending = committed_day(wire)
                state.close(ending)
                if state.day <= exported:
                    state.check_output(run, identity, ending)
                if tables is not None:
                    write_table_rows(state, tables)
        except (KeyError, ValueError, TypeError, OverflowError) as error:
            current_day = (state.open_day or state.day) if state else 0
            raise JournalError(f"record {frame.number}, day {current_day}: {error}") from error
    if state is None or state.day != committed or state.open_day != claimed_incomplete:
        raise JournalError("manifest last committed or incomplete day differs from the journal")
    for path in run.iterdir():
        if path.is_dir() and (match := re.fullmatch(r"day-(\d+)", path.name)) and int(match[1]) > exported:
            raise JournalError(f"uncommitted or unexported day present: {match[1]}")
    for name, checksum in manifest_paths.items():
        if sha256(run / name) != checksum:
            raise JournalError(f"manifest checksum differs for {name}")
    if not baseline_path and config.get("condition", "B0") == "B0" and exported:
        baseline_provenance = {"run_id": identity, "seed": config["seed"], "day": "1",
                               "journal_sha256": manifest_paths[Path("journal.bin")],
                               "source_config_sha256": config.get("source_config_sha256")}
    return dict(schema="maes.village-audit.v1", run_id=identity, scenario=state.scenario, seed=config["seed"],
                code_revision=config["code_revision"], condition=config.get("condition", "B0"),
                source_config_sha256=config.get("source_config_sha256"), baseline_denominator=baseline_provenance,
                output_status=manifest["output_status"], simulation_status=manifest["simulation_status"],
                evidence_status="complete" if exported == committed == planned and not claimed_incomplete else "partial",
                exit_reason=manifest["exit_reason"], last_committed_day=str(committed),
                last_exported_day=str(exported), incomplete_day=manifest["incomplete_day"],
                journal_sha256=manifest_paths[Path("journal.bin")], days=state.metrics,
                households=state.life_summary(), recovery_day=None if state.recovery_day is None else str(state.recovery_day))


TABLE_COLUMNS = {
    "daily": ("day", "food_need", "food_fulfilled", "cash", "impaired", "income_tax", "government_spending"),
    "actors": ("day", "actor_id", "account_id", "cash", "gross_wages", "gross_distributions", "income_tax",
               "profit", "operating_cash", "loan_principal", "loan_interest", "claim_principal", "claim_interest",
               "food_need", "food_fulfilled"),
    "products": ("day", "product_id", "production", "consumption", "retail_units", "retail_amount",
                 "wholesale_units", "wholesale_amount", "producer_units", "producer_amount",
                 "today_reference", "next_reference"),
    "intents": ("day", "intent_id", "actor_id", "target", "opening_credit", "required", "fulfilled", "remaining",
                "purchased_units", "budget", "spent", "revision", "active_order", "product_id"),
    "loans": ("day", "loan_id", "lender_id", "borrower_id", "original_principal", "principal", "interest",
              "rate_bps", "start_day", "due_day", "last_accrual_day", "state", "grace_days", "total_accrued_interest",
              "repaid_principal", "repaid_interest", "written_off_principal", "written_off_interest"),
}


def write_table_rows(state, tables):
    day = state.day
    metric = state.metrics[-1]
    tables["daily"].writerow((day, metric["need"], metric["fulfilled"], metric["cash"], int(metric["impaired"]),
                               sum(state.withheld.values()), sum(state.government_spending.values())))
    debts = state.debts()
    for actor, account in sorted(state.accounts.items()):
        household = state.households.get(actor)
        tables["actors"].writerow((day, actor, account, state.cash[account], state.wages[actor],
                                   state.distributions[actor], state.withheld[actor], state.profit[actor],
                                   state.operations[actor], *debts[actor],
                                   household[1] if household else None, household[3] if household else None))
    for item in metric["products"]["rows"]:
        channels = (item["trades"][name] for name in ("retail", "wholesale", "producer"))
        traded = [value for row in channels for value in (row["quantity"], row["amount"])]
        tables["products"].writerow((
            day, item["product_id"], item["production"], item["consumption"], *traded,
            item["today_reference"]["display"] if item["today_reference"] else None,
            item["next_reference_from_simulator"]))
    for identifier in sorted(state.daily_intents):
        record = state.intents[identifier]
        (intent, actor, intent_day, target, held, required, budget, _maximum, fulfilled, units, spent,
         revision, _goods, plan, product) = record
        tables["intents"].writerow((intent_day, intent, actor, target, held, required, fulfilled, required - fulfilled,
                                    units, budget, spent, revision, plan, product))
    for identifier in sorted(state.loans):
        tables["loans"].writerow((day, *state.loans[identifier]))


def export_audit(run, baseline_path, out):
    if out.exists() or out.is_symlink():
        raise JournalError("audit destination must be new")
    with tempfile.TemporaryDirectory(prefix=".audit-", dir=out.parent) as source:
        temporary = Path(source)
        with ExitStack() as resources:
            tables = {}
            for name, columns in TABLE_COLUMNS.items():
                stream = resources.enter_context((temporary / f"{name}.csv").open("x", encoding="utf-8", newline=""))
                tables[name] = csv.writer(stream)
                tables[name].writerow(columns)
            result = audit(run, baseline_path, tables)
        result["table_sha256"] = {path.name: sha256(path) for path in sorted(temporary.iterdir())}
        (temporary / "audit.json").write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        out.mkdir()
        for path in sorted(temporary.glob("*.csv")):
            shutil.move(path, out / path.name)
        shutil.move(temporary / "audit.json", out / "audit.json")
    return result



def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run", type=Path, required=True)
    parser.add_argument("--baseline-run", type=Path)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    try:
        run = args.run.resolve(strict=True)
        result = export_audit(run, args.baseline_run, args.out) if args.out else audit(run, args.baseline_run)
        print(json.dumps(result, indent=2, ensure_ascii=False))
    except (JournalError, KeyError, TypeError, OSError, IndexError, StopIteration) as error:
        parser.exit(1, f"village audit: {error}\n")


if __name__ == "__main__":
    sys.exit(main())
