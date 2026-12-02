#!/usr/bin/env python3
"""Check standalone HTML data and plotted coordinates against an independent audit."""

import argparse
import csv
from fractions import Fraction
from html.parser import HTMLParser
import json
import math
from pathlib import Path
import re
from statistics import median


class Report(HTMLParser):
    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.data_parts = []
        self.data_active = False
        self.figure = None
        self.figures = {}
        self.external = []
        self.inline_code = []
        self.tables = []
        self.row = None
        self.cell = None

    def handle_starttag(self, tag, attributes):
        attrs = dict(attributes)
        for name in ("src", "href", "srcset", "data", "action"):
            if attrs.get(name) and not attrs[name].startswith("#"):
                self.external.append((tag, name, attrs[name]))
        if tag == "script":
            self.data_active = attrs.get("id") == "verified-data" and attrs.get("type") == "application/json"
            if not self.data_active:
                self.inline_code.append(tag)
        if tag in ("iframe", "object", "embed"):
            self.inline_code.append(tag)
        if tag == "svg":
            self.figure = attrs["aria-label"]
            if self.figure in self.figures:
                raise ValueError(f"repeated chart label: {self.figure}")
            self.figures[self.figure] = []
        if tag == "polyline":
            if self.figure is None:
                raise ValueError("polyline is outside its chart")
            self.figures[self.figure].append([tuple(map(float, pair.split(","))) for pair in attrs["points"].split()])
        if tag == "table":
            self.tables.append([])
        if tag == "tr":
            self.row = []
        if tag in ("td", "th"):
            self.cell = []

    def handle_endtag(self, tag):
        if tag == "script":
            self.data_active = False
        if tag == "svg":
            self.figure = None
        if tag in ("td", "th"):
            self.row.append("".join(self.cell))
            self.cell = None
        if tag == "tr":
            self.tables[-1].append(self.row)
            self.row = None

    def handle_data(self, data):
        if self.data_active:
            self.data_parts.append(data)
        if self.cell is not None:
            self.cell.append(data)


def get_report(path):
    body = path.read_text(encoding="utf-8")
    parsed = Report()
    parsed.feed(body)
    if parsed.external or parsed.inline_code or re.search(r"@import\s|url\(\s*['\"]?https?:", body):
        raise ValueError("report contains an external resource or executable content")
    return parsed, json.loads("".join(parsed.data_parts))


def product_quantity(product, field):
    if field == "reference":
        value = product["today_reference"]
        return Fraction(int(value["numerator"]), int(value["denominator"])) if value is not None else None
    if field == "next":
        value = product["next_reference_from_simulator"]
        return None if value is None else int(value)
    amount = int(product["trades"][field]["amount"])
    sold = int(product["trades"][field]["quantity"])
    return Fraction(amount, sold) if sold else None


def expected_series(audit):
    days = audit["days"]
    if not days:
        return {}
    names = {(name, unit): [(day["day"], read(day)) for day in days] for name, unit, read in (
        ("村の食料充足", "%", lambda d: Fraction(int(d["fulfilled"]) * 100, int(d["need"])) if int(d["need"]) else None),
        ("全口座の現金", "coin", lambda d: int(d["cash"])),
    )}
    for index, product in enumerate(days[0]["products"]["rows"]):
        identifier = product["product_id"]
        for field, name in (("reference", "当日参考価格"), ("next", "翌日参考価格"),
                            ("retail", "小売加重約定単価"), ("wholesale", "卸売加重約定単価"),
                            ("producer", "生産者間加重約定単価")):
            names[(f"商品{identifier}の{name}", "coin / 個")] = [
                (day["day"], product_quantity(day["products"]["rows"][index], field)) for day in days
            ]
    return names


def verify_coordinates(charts, series):
    expected_labels = set()
    for (name, unit), points in series.items():
        values = [value for _, value in points if value is not None]
        if not values:
            continue
        first, last = points[0][0], points[-1][0]
        low, high = min(values), max(values)
        label = f"{name}　{first}〜{last}日　単位 {unit}"
        expected_labels.add(label)
        plotted = charts[label]
        lookup = dict(points)
        observed_segments = []
        seen = set()
        for line in plotted:
            if not line:
                raise ValueError(f"empty chart line: {label}")
            previous = None
            observed = []
            for x, y in line:
                day = first + round((x - 55) * max(1, last - first) / 435)
                if day not in lookup or lookup[day] is None or day in seen:
                    raise ValueError(f"invalid plotted day {day}: {label}")
                expected_x = 55 + (day - first) * 435 / max(1, last - first)
                expected_y = 22 + float((high - lookup[day]) * 114 / ((high - low) or 1))
                if not math.isclose(x, expected_x, abs_tol=.00051) or not math.isclose(y, expected_y, abs_tol=.00051):
                    raise ValueError(f"plot does not match day {day}: {label}")
                if previous is not None and any(lookup.get(middle) is None for middle in range(previous, day + 1)):
                    raise ValueError(f"plot joins missing values: {label}")
                if previous is not None and day <= previous:
                    raise ValueError(f"plot day order differs: {label}")
                seen.add(day)
                observed.append(day)
                previous = day
            observed_segments.append(observed)
        required_segments = []
        segment = []
        for day, value in [*points, (None, None)]:
            if value is not None:
                segment.append(day)
            elif segment:
                required = set(segment)
                if len(segment) > 960:
                    required = {segment[0], segment[-1]}
                    size = math.ceil(len(segment) / 480)
                    for first in range(0, len(segment), size):
                        bucket = segment[first:first + size]
                        required |= {min(bucket, key=lookup.get), max(bucket, key=lookup.get)}
                required_segments.append(sorted(required))
                segment = []
        if observed_segments != required_segments:
            raise ValueError(f"plot points or segments are missing or duplicated: {label}")
    if charts.keys() != expected_labels:
        raise ValueError("chart set differs from the audit data")


def check_comparison(report, data, index_path, summary_path):
    conditions = ["B0", "S50", "D150", "O150", "SD", "L20", "PMIN", "PFIX"]
    seeds = ["1", "7", "17", "42", "101", "2027", "65537", "104729", "1000003", "4294967291"]
    outcomes, pairs, aggregate = data["rows"], data["paired_rows"], data["aggregate"]
    if [(row[0], row[1]) for row in outcomes] != [(cond, seed) for cond in conditions for seed in seeds]:
        raise ValueError("comparison must cover the fixed set of 80 condition/seed pairs")
    for table, rows in zip(report.tables, (aggregate, outcomes, pairs), strict=True):
        if table[1:] != [[str(value) for value in row] for row in rows]:
            raise ValueError("the visible comparison differs from its embedded data")
    if summary_path:
        with summary_path.open(encoding="utf-8", newline="") as stream:
            if list(csv.reader(stream)) != report.tables[1]:
                raise ValueError("comparison CSV differs from the visible report")
    if not index_path:
        if any(row[2] in ("未実行", "監査結果なし") and any(value != "—" for value in row[3:])
               for row in outcomes):
            raise ValueError("comparison shows figures for runs without audit evidence")
        return

    index = json.loads(index_path.read_text(encoding="utf-8"))
    runs = {(row["condition"], row["seed"]): row["id"] for row in index["runs"]}
    windows = [("介入前", 1, 30), ("介入中", 31, 60), ("回復初期", 61, 90), ("後期", 91, 365)]
    amounts = {}
    for condition, seed, status, day, *values in outcomes:
        run_id = runs.get((condition, seed))
        source = index_path.parent / run_id / "audit/audit.json" if run_id else None
        if source is None or not source.is_file():
            if status != ("未実行" if source is None else "監査結果なし") or [day, *values] != ["—"] * 6:
                raise ValueError(f"missing observation was not indicated for {condition}/{seed}")
            continue
        audit = json.loads(source.read_text(encoding="utf-8"))
        if (audit["condition"], audit["seed"]) != (condition, seed):
            raise ValueError(f"audit belongs to another condition or seed: {condition}/{seed}")
        records = {record["day"]: record for record in audit["days"]}
        if len(records) != len(audit["days"]):
            raise ValueError(f"repeated committed day for {condition}/{seed}")
        levels, visible = [], []
        for _, first, last in windows:
            wanted = set(range(first, last + 1))
            if not wanted <= records.keys():
                levels.append(None)
                visible.append("—")
                continue
            needed = sum(int(records[d]["need"]) for d in wanted)
            fulfilled = sum(int(records[d]["fulfilled"]) for d in wanted)
            level = Fraction(100 * fulfilled, needed) if needed else None
            levels.append(level)
            visible.append(f"{display_percent(level)} ({fulfilled:,}/{needed:,})")
        amounts[condition, seed] = levels
        partial = audit["evidence_status"] != "complete"
        expected_status = "部分結果" if partial else "全日を監査済み"
        if audit.get("fixture_kind") == "display-only":
            expected_status = "表示試験用データ" + (" · 部分結果" if partial else "")
        if status != expected_status or day != audit["last_committed_day"] or values != [
                *visible, audit["recovery_day"] or "未到達"]:
            raise ValueError(f"window totals differ for {condition}/{seed}")

    links = [(cond, base) for cond in conditions[1:]
             for base in ({"SD": ["B0", "S50", "D150"], "PMIN": ["S50", "B0"],
                            "PFIX": ["S50", "B0"]}.get(cond, ["B0"]))]
    if {(cond, base, seed) for cond, base, seed, *_ in pairs} != {
            (cond, base, seed) for cond, base in links for seed in seeds} or len(pairs) != len(links) * len(seeds):
        raise ValueError("paired comparisons are missing or duplicated")
    deltas = {(cond, base, window): [] for cond, base in links for window, _, _ in windows}
    for cond, base, seed, *reported in pairs:
        left = amounts.get((cond, seed), [None] * 4)
        right = amounts.get((base, seed), [None] * 4)
        for (window, _, _), a, b, shown in zip(windows, left, right, reported, strict=True):
            difference = None if a is None or b is None else a - b
            if shown != ("—" if difference is None else f"{float(difference):+.2f}"):
                raise ValueError(f"paired difference does not reconcile for {cond}/{base}/{seed}/{window}")
            if difference is not None:
                deltas[cond, base, window].append(difference)
    if len(aggregate) != len(deltas) or {tuple(row[:3]) for row in aggregate} != deltas.keys():
        raise ValueError("paired summaries are missing or duplicated")
    for cond, base, window, count, *reported in aggregate:
        values = deltas[cond, base, window]
        expected = [f"{float(value):+.2f}" for value in (median(values), min(values), max(values))] if values else ["—"] * 3
        if count != len(values) or expected != reported:
            raise ValueError(f"paired summary does not reconcile for {cond}/{base}/{window}")


def display_percent(value):
    return "—" if value is None else f"{float(value):.2f}%"


def table_total(rows):
    need = sum(int(row["need"]) for row in rows)
    fulfilled = sum(int(row["fulfilled"]) for row in rows)
    return display_percent(Fraction(100 * fulfilled, need) if need else None), f"{fulfilled:,}", f"{need:,}"


def check_single_tables(tables, audit):
    days = audit["days"]
    total, fulfilled, required = table_total(days)
    summary = [
        ["観測した確定日", f"1〜{audit['last_committed_day']}" if days else "未実行"],
        ["食料充足率", total], ["充足単位", fulfilled if days else "—"],
        ["必要食料単位", required if days else "—"],
        ["終了理由", audit["exit_reason"]],
        ["合計現金", f"{int(days[-1]['cash']):,}" if days else "—"],
        ["回復日", audit["recovery_day"] or "未到達"],
        ["最後の不確定日", audit["incomplete_day"] or "—"],
        ["実装版", audit["code_revision"]],
        ["設定 SHA-256", audit.get("source_config_sha256") or "—"],
        ["ジャーナル SHA-256", audit["journal_sha256"]],
    ]
    periods = []
    for label, first, last in (("介入前", 1, 30), ("介入中", 31, 60), ("回復初期", 61, 90), ("後期", 91, 365)):
        segment = [row for row in days if first <= row["day"] <= last]
        values = table_total(segment) if {row["day"] for row in segment} == set(range(first, last + 1)) else ("—",) * 3
        periods.append([label, f"{first}〜{last}", *values])
    def ordering(item):
        actor, row = item
        needed = int(row["need"])
        return (needed == 0, Fraction(int(row["fulfilled"]), needed) if needed else 0, int(actor))
    households = []
    for actor, row in sorted(audit["households"].items(), key=ordering):
        rate, fulfilled, needed = table_total([row])
        households.append([actor, fulfilled, needed, rate, f"{int(row['longest_fasting']):,}"])
    expected = [summary, periods, households]
    if days:
        prices = []
        for product in days[-1]["products"]["rows"]:
            next_quote = product["next_reference_from_simulator"]
            current = product["today_reference"]
            for channel, label in (("retail", "小売"), ("wholesale", "卸売"), ("producer", "生産者間")):
                sale = product["trades"][channel]
                prices.append([product["product_id"], label, f"{int(sale['quantity']):,}",
                               sale["price"]["display"] if sale["price"] else "無約定",
                               current["display"] if current else "—",
                               f"{int(next_quote):,}" if next_quote is not None else "—"])
        expected.append(prices)
    if [table[1:] for table in tables] != expected:
        raise ValueError("visible report values differ from the audit")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--report", required=True, type=Path)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--audit", type=Path)
    group.add_argument("--comparison", action="store_true")
    parser.add_argument("--index", type=Path)
    parser.add_argument("--summary", type=Path)
    options = parser.parse_args()
    if not options.comparison and (options.index or options.summary):
        parser.error("--index and --summary require --comparison")
    try:
        report, data = get_report(options.report)
        if options.audit:
            expected = json.loads(options.audit.read_text(encoding="utf-8"))
            if data != expected:
                raise ValueError("embedded figures are different from the audit")
            verify_coordinates(report.figures, expected_series(expected))
            check_single_tables(report.tables, expected)
            print(json.dumps({"audited_days": len(expected["days"]), "charts": len(report.figures),
                              "external_references": len(report.external)}))
        else:
            check_comparison(report, data, options.index, options.summary)
            print(json.dumps({"comparison_rows": len(data["rows"]), "external_references": len(report.external)}))
    except (OSError, ValueError, KeyError, TypeError, IndexError) as error:
        parser.exit(1, f"village report check: {error}\n")


if __name__ == "__main__":
    main()
