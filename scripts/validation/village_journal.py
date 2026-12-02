"""Independent decoder for the simulator's version-one settlement journal."""

from dataclasses import dataclass
from enum import IntEnum
import struct
import zlib


MAGIC = b"MAES-JOURNAL\x01"
FRAME_HEADER = struct.Struct("<QII")
EVENT = struct.Struct("<QB")
MAX_BODY = 16 * 1024 * 1024
MAX_INT = (1 << 63) - 1


class JournalError(ValueError):
    pass


class Kind(IntEnum):
    OPENING = 1
    START = 2
    COMMAND = 3
    QUOTE = 4
    COMMIT = 5
    DECISION = 6


@dataclass(frozen=True)
class Frame:
    number: int
    kind: Kind
    payload: bytes


def frames(path):
    with path.open("rb") as source:
        if source.read(len(MAGIC)) != MAGIC:
            raise JournalError("invalid settlement journal header")
        number = 0
        while header := source.read(FRAME_HEADER.size):
            number += 1
            if len(header) != FRAME_HEADER.size:
                raise JournalError(f"record {number}: incomplete frame header")
            size, checksum, header_checksum = FRAME_HEADER.unpack(header)
            if zlib.crc32(header[:12]) != header_checksum or not EVENT.size <= size <= MAX_BODY:
                raise JournalError(f"record {number}: invalid frame size or header checksum")
            body = source.read(size)
            if len(body) != size or zlib.crc32(body) != checksum:
                raise JournalError(f"record {number}: incomplete or corrupt frame body")
            stored, kind = EVENT.unpack_from(body)
            if stored != number or kind not in Kind._value2member_map_:
                raise JournalError(f"record {number}: invalid journal sequence or record kind")
            yield Frame(number, Kind(kind), body[EVENT.size:])


class Wire:
    def __init__(self, payload):
        self.payload = memoryview(payload)
        self.cursor = 0

    @property
    def remaining(self):
        return len(self.payload) - self.cursor

    def take(self, count):
        if not 0 <= count <= self.remaining:
            raise JournalError("truncated journal payload")
        current = self.cursor
        self.cursor += count
        return self.payload[current:self.cursor]

    def unsigned(self):
        value = int.from_bytes(self.take(8), byteorder="little")
        if value > MAX_INT:
            raise JournalError("nonnegative journal integer exceeds its signed 64-bit storage range")
        return value

    def signed(self):
        return int.from_bytes(self.take(8), byteorder="little", signed=True)

    def boolean(self):
        raw = self.unsigned()
        if raw not in (0, 1):
            raise JournalError("invalid encoded boolean")
        return bool(raw)

    def data(self):
        return self.take(self.unsigned())

    def text(self):
        return self.data().tobytes().decode("utf-8")

    def rows(self, documentation, decode):
        count = self.unsigned()
        if count > self.remaining // 8:
            raise JournalError(f"{documentation} entries exceed frame")
        return [decode() for _ in range(count)]

    def pairs(self, key, value):
        dictionary = {}
        for index, item in self.rows("map", lambda: (key(), value())):
            if index in dictionary:
                raise JournalError(f"duplicate journal map key: {index}")
            dictionary[index] = item
        return dictionary

    def optional(self, decode):
        return decode() if self.boolean() else None

    def integers(self, count):
        return tuple(self.unsigned() for _ in range(count))

    def integer_map(self):
        return self.pairs(self.unsigned, self.unsigned)

    def numeric_key_map(self, width, value):
        return self.pairs(lambda: self.integers(width), value)

    def delta(self, key, value):
        return self.pairs(key, lambda: self.optional(value))

    def finished(self):
        if self.remaining:
            raise JournalError("unrecognized trailing journal payload")


def opening(wire):
    scenario = wire.text()
    cash = wire.integer_map()
    products = frozenset(wire.rows("product", wire.unsigned))
    recipes = wire.pairs(wire.text, lambda: (wire.integer_map(), wire.integer_map(), wire.unsigned()))
    balances = wire.numeric_key_map(2, wire.unsigned)
    labor = wire.integer_map()
    tools_by_product = wire.integer_map()
    tools = {row[0]: row for row in wire.rows("opening tools", lambda: wire.integers(7))}
    food = wire.integer_map()
    capacities = wire.integer_map()
    costs = wire.numeric_key_map(2, wire.unsigned)
    tool_wear = wire.pairs(wire.unsigned, lambda: wire.integers(2))
    reserves = wire.integer_map()
    tax_rate = wire.unsigned()
    registry = Wire(wire.data())

    def actor():
        actor_id, account_id = registry.integers(2)
        key = registry.text()
        name = registry.text()
        kind = registry.unsigned()
        owner = registry.optional(registry.unsigned)
        active = registry.boolean()
        personality = registry.optional(lambda: registry.integers(7))
        store = registry.optional(registry.unsigned)
        store_active = registry.boolean() if store is not None else None
        return actor_id, {"account": account_id, "key": key, "name": name, "kind": kind,
                          "owner": owner, "active": active, "personality": personality,
                          "store": store, "store_active": store_active}

    actors = dict(registry.rows("actors", actor))
    registry.finished()
    extensions = {}
    while wire.remaining:
        tag = wire.text()
        if tag in extensions:
            raise JournalError(f"duplicate opening extension: {tag}")
        if tag in ("primary-production.v1", "processing-production.v1"):
            value = wire.pairs(wire.unsigned, lambda: (wire.text(), *wire.integers(9)))
        elif tag == "merchant-handling.v1":
            value = wire.integer_map()
        elif tag == "village-checkpoints.v1":
            value = True
        elif tag == "configuration-fingerprint.v1":
            value = wire.text()
        elif tag == "food-need-window.v1":
            value = wire.integers(4)
        elif tag == "production-windows.v1":
            value = wire.pairs(wire.unsigned, lambda: wire.integers(4))
        else:
            raise JournalError(f"unknown opening extension: {tag}")
        extensions[tag] = value
    return {"scenario": scenario, "cash": cash, "products": products, "recipes": recipes,
            "balances": balances, "labor": labor, "tools_by_product": tools_by_product, "tools": tools,
            "food": food, "capacities": capacities, "costs": costs, "tool_wear": tool_wear,
            "reserves": reserves, "tax_rate": tax_rate, "actors": actors, "extensions": extensions}


def command(wire, includes_handling):
    tag = wire.unsigned()
    command_id = wire.unsigned()
    request_hash = wire.text()
    expected_version = wire.unsigned()
    clock = wire.integers(3)
    actor = wire.unsigned()
    controller = wire.optional(wire.unsigned)
    numeric_fields = {4: 3, 5: 4, 6: 0, 7: 0, 9: 3, 10: 4, 12: 1, 14: 3,
                      15: 2, 17: 0, 18: 3, 19: 1}
    if tag in numeric_fields:
        details = wire.integers(numeric_fields[tag])
    elif tag == 1:
        details = (wire.unsigned(), wire.rows("payments", lambda: wire.integers(2)),
                   wire.optional(lambda: wire.integers(3)))
    elif tag == 2:
        details = (wire.text(), wire.unsigned())
    elif tag == 3:
        details = (*wire.integers(3), wire.optional(wire.unsigned), wire.unsigned())
    elif tag in (8, 11):
        details = (*wire.integers(4), wire.boolean(), *(wire.integers(2) if tag == 11 else ()))
    elif tag == 13:
        details = (wire.unsigned(), wire.integer_map())
    elif tag == 16:
        details = (wire.unsigned(), wire.rows("spending requests", lambda: wire.integers(4)))
    elif tag == 20:
        details = (wire.text(), *wire.integers(2), wire.rows("production tools", wire.unsigned))
    elif tag == 21:
        details = (wire.integer_map(),)
    else:
        raise JournalError(f"unknown settlement command kind: {tag}")

    result = (*wire.integers(6), wire.optional(wire.unsigned), wire.unsigned(),
              wire.optional(wire.unsigned), wire.optional(wire.unsigned), wire.unsigned())
    cash = wire.delta(wire.unsigned, wire.unsigned)
    goods = wire.delta(lambda: wire.integers(2), wire.unsigned)
    tools = wire.delta(wire.unsigned, lambda: wire.integers(7))
    loans = wire.delta(wire.unsigned, lambda: wire.integers(17))
    labor = wire.delta(lambda: wire.integers(3), lambda: wire.integers(8))
    worker_capacities = wire.delta(lambda: wire.integers(2), wire.unsigned)
    costs = wire.delta(lambda: wire.integers(2), wire.unsigned)
    tool_basis = wire.delta(wire.unsigned, lambda: wire.integers(2))
    accounting = wire.delta(wire.unsigned, lambda: (*wire.integers(14), wire.signed(), wire.signed()))
    tax = wire.delta(wire.unsigned, lambda: wire.integers(2))
    budgets = wire.delta(wire.unsigned, lambda: (*wire.integers(5),
                        wire.rows("public requests", lambda: wire.integers(4)), wire.boolean()))
    government_cash = wire.delta(wire.unsigned, wire.unsigned)
    capital = wire.delta(wire.unsigned, wire.unsigned)
    reserves = wire.delta(wire.unsigned, wire.unsigned)
    finance = wire.delta(lambda: wire.integers(2), wire.unsigned)
    intents = wire.delta(wire.unsigned, lambda: (*wire.integers(12), wire.integer_map(),
                        wire.optional(wire.unsigned), wire.optional(wire.unsigned)))
    orders = wire.delta(wire.unsigned, lambda: wire.integers(10))
    distributions = wire.rows("distributions", lambda: wire.integers(2))
    last_time = wire.optional(lambda: wire.integers(3))
    counters = (wire.unsigned(), wire.boolean(), wire.boolean(), *wire.integers(6))
    trades = wire.rows("trades", lambda: (*wire.integers(12), wire.rows("traded tools", wire.unsigned),
                       wire.optional(wire.unsigned), wire.optional(wire.unsigned)))
    goods_entries = wire.rows("goods history", lambda: wire.integers(8))
    tool_entries = wire.rows("tool history", lambda: wire.integers(10))
    loan_entries = wire.rows("loan history", lambda: (*wire.integers(8), wire.optional(wire.unsigned),
                                                     wire.optional(wire.unsigned)))
    labor_entries = wire.rows("labor history", lambda: wire.integers(9))
    income = wire.rows("income history", lambda: wire.integers(12))
    spending = wire.rows("spending history", lambda: wire.integers(9))
    order_history = wire.rows("order history", lambda: wire.integers(11))
    accounting_history = wire.rows("accounting entries", lambda: (*wire.integers(7), wire.signed(), wire.signed()))
    cost_history = wire.rows("cost history", lambda: (*wire.integers(9), wire.optional(wire.unsigned)))
    capital_history = wire.rows("capital entries", lambda: wire.integers(8))
    handling = wire.delta(lambda: wire.integers(2), wire.unsigned) if includes_handling else {}
    wire.finished()
    return dict(tag=tag, id=command_id, request_hash=request_hash, expected_version=expected_version, clock=clock,
                actor=actor, controller=controller, details=details, result=result, cash=cash, goods=goods, tools=tools,
                loans=loans, labor=labor, worker_capacities=worker_capacities, costs=costs, tool_basis=tool_basis,
                accounting=accounting, tax=tax, budgets=budgets, government_cash=government_cash, capital=capital,
                reserves=reserves, finance=finance, intents=intents, orders=orders, distributions=distributions,
                last_time=last_time, counters=counters, trades=trades, goods_entries=goods_entries,
                tool_entries=tool_entries, loan_entries=loan_entries, labor_entries=labor_entries, income=income,
                spending=spending, order_history=order_history, accounting_history=accounting_history,
                cost_history=cost_history, capital_history=capital_history, handling=handling)


def committed_day(wire):
    day, version, cash = wire.integers(3)
    reference_prices = wire.integer_map()
    next_labor = wire.integer_map()
    satisfaction = wire.integer_map()
    extensions = {}
    while wire.remaining:
        tag = wire.text()
        if tag in extensions:
            raise JournalError(f"duplicate committed data extension: {tag}")
        if tag == "life-day.v1":
            value = wire.pairs(wire.unsigned, lambda: wire.integers(10))
        elif tag == "economy-day.v1":
            value = (wire.pairs(wire.unsigned, wire.integer_map),
                     wire.pairs(wire.unsigned, lambda: (wire.boolean(), *wire.integers(5), wire.optional(wire.boolean))),
                     wire.unsigned(), wire.boolean(), wire.optional(wire.boolean))
        elif tag == "village-day.v1":
            value = (wire.unsigned(), wire.rows("next quotes", lambda: wire.integers(4)),
                     wire.pairs(wire.unsigned, lambda: (wire.text(), *wire.integers(8))),
                     wire.pairs(wire.unsigned, lambda: wire.integers(6)))
        else:
            raise JournalError(f"unknown committed data extension: {tag}")
        extensions[tag] = value
    return dict(day=day, version=version, cash=cash, prices=reference_prices, next_labor=next_labor,
                satisfaction=satisfaction, extensions=extensions)


def quote(wire):
    result = (*wire.integers(7), wire.optional(wire.unsigned))
    wire.finished()
    return result


def decision(wire):
    kind, day, phase, sequence, actor = wire.integers(5)
    run, identifier, input_hash, candidate, reason, outcome = (wire.text() for _ in range(6))
    command_id = wire.optional(wire.unsigned)
    wire.finished()
    return kind, (day, phase, sequence), actor, run, identifier, input_hash, candidate, reason, outcome, command_id
