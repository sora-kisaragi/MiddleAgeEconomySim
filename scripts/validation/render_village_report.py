#!/usr/bin/env python3
"""Render standalone Japanese validation reports from audited village metrics."""

import argparse
import csv
from fractions import Fraction
from html import escape
import json
from pathlib import Path
import statistics
import sys


CONDITIONS = ("B0", "S50", "D150", "O150", "SD", "L20", "PMIN", "PFIX")
SEEDS = ("1", "7", "17", "42", "101", "2027", "65537", "104729", "1000003", "4294967291")
WINDOWS = (("介入前", 1, 30), ("介入中", 31, 60), ("回復初期", 61, 90), ("後期", 91, 365))
CHANNELS = {"retail": "小売", "wholesale": "卸売", "producer": "生産者間"}
COMPARISONS = {
    "S50": ("B0",), "D150": ("B0",), "O150": ("B0",), "SD": ("B0", "S50", "D150"),
    "L20": ("B0",), "PMIN": ("S50", "B0"), "PFIX": ("S50", "B0"),
}
CSS = """
:root{color-scheme:light;--ink:#17292a;--muted:#4b6062;--accent:#1d735e;--paper:#f6f8f4;--line:#c8d7d2}
*{box-sizing:border-box}body{margin:0;background:var(--paper);color:var(--ink);font:16px/1.6 system-ui,"Noto Sans CJK JP",sans-serif}
main{max-width:1220px;margin:auto;padding:30px min(4vw,48px)}
header{border-bottom:3px solid var(--accent);margin-bottom:28px;padding-bottom:22px}
h1{font-size:clamp(1.7rem,4vw,2.8rem);margin:.25em 0}
h2{font-size:1.25rem;margin:0 0 .65rem}
p{margin:.4rem 0 .75rem}section{padding:18px 22px;margin:18px 0;background:white;border:1px solid var(--line);border-radius:10px}
.series{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,360px),1fr));gap:16px}
figure{margin:0;padding:12px;border:1px solid var(--line);border-radius:6px;min-width:0}
figcaption{font-size:.92rem;color:var(--muted)}
svg{display:block;width:100%;height:auto;color:var(--accent)}
svg text{font:12px system-ui,sans-serif;fill:var(--muted)}
polyline{fill:none;stroke:currentColor;stroke-width:2.6;vector-effect:non-scaling-stroke}
.table-scroll{max-width:100%;overflow:auto}
table{width:100%;border-collapse:collapse;font-variant-numeric:tabular-nums}
th,td{padding:8px 10px;border-bottom:1px solid var(--line);text-align:left;overflow-wrap:anywhere}
thead{background:#e7efeb}tbody tr:nth-child(even){background:#f8faf9}td.num{text-align:right}
.note{color:var(--muted)}.problem{color:#913820}.complete{color:#1c684b}a{color:#18584a}
@media(max-width:768px){main{padding:20px 15px}section{padding:13px 10px}h1{line-height:1.3}th,td{padding:7px 6px}}
@media print{body{background:white}main{max-width:none;padding:0}section,figure{break-inside:avoid}
section.long-table{break-inside:auto}tr{break-inside:avoid}thead{display:table-header-group}h1{font-size:22pt}}
"""


def read(path):
    with path.open(encoding="utf-8") as source:
        return json.load(source)


def number(value):
    return "—" if value is None else f"{int(value):,}"


def percent(value, digits=2):
    if value is None:
        return "—"
    return f"{float(value * 100):.{digits}f}%"


def share(rows):
    fulfilled, need = food_totals(rows)
    return Fraction(fulfilled, need) if need else None


def food_totals(rows):
    return sum(int(row["fulfilled"]) for row in rows), sum(int(row["need"]) for row in rows)


def window_totals(audit, start, end):
    rows = [row for row in audit["days"] if start <= row["day"] <= end]
    if [row["day"] for row in rows] != list(range(start, end + 1)):
        return None
    return food_totals(rows)


def ratio(totals):
    return Fraction(*totals) if totals and totals[1] else None


def text(value):
    return escape(str(value), quote=True)


def table(headers, rows):
    columns = "".join(f"<th scope='col'>{text(head)}</th>" for head in headers)
    records = "".join("<tr>" + "".join(f"<td>{text(field)}</td>" for field in row) + "</tr>" for row in rows)
    return f"<div class='table-scroll'><table><thead><tr>{columns}</tr></thead><tbody>{records}</tbody></table></div>"


def page(title, entries, payload):
    raw = json.dumps(payload, ensure_ascii=False, separators=(",", ":")).replace("<", "\\u003c")
    return ("<!doctype html><html lang='ja'><meta charset='utf-8'>"
            "<meta name='viewport' content='width=device-width, initial-scale=1'>"
            f"<title>{text(title)}</title><style>{CSS}</style><main>{entries}</main>"
            f"<script type='application/json' id='verified-data'>{raw}</script></html>\n")


def sampling(points, limit=960):
    if len(points) <= limit:
        return points
    step = (len(points) + limit // 2 - 1) // (limit // 2)
    picked = {points[0][0]: points[0], points[-1][0]: points[-1]}
    for offset in range(0, len(points), step):
        group = points[offset:offset + step]
        for point in (min(group, key=lambda p: p[1]), max(group, key=lambda p: p[1])):
            picked[point[0]] = point
    return list(sorted(picked.values()))


def chart(name, unit, points):
    values = [point for point in points if point[1] is not None]
    if not values:
        return f"<figure><figcaption>{text(name)}　未判定</figcaption></figure>"
    first, last = points[0][0], points[-1][0]
    lo, hi = min(p[1] for p in values), max(p[1] for p in values)
    width, height = 500, 160
    descriptors = f"{name}　{first}〜{last}日　単位 {unit}"
    groups = []
    current = []
    for point in points:
        if point[1] is None:
            if current:
                groups.append(current)
                current = []
        else:
            current.append(point)
    if current:
        groups.append(current)
    polylines = []
    for group in groups:
        projected = []
        for day, value in sampling(group):
            x = 55 + (day - first) * (width - 65) / max(1, last - first)
            y = 22 + (hi - value) * (height - 46) / ((hi - lo) or 1)
            projected.append(f"{float(x):.3f},{float(y):.3f}")
        polylines.append("<polyline points='" + " ".join(projected) + "'/>")
    upper = number(hi) if isinstance(hi, int) else f"{float(hi):.2f}"
    lower = number(lo) if isinstance(lo, int) else f"{float(lo):.2f}"
    return (f"<figure><figcaption>{text(descriptors)}</figcaption><svg viewBox='0 0 {width} {height}' "
            f"role='img' aria-label='{text(descriptors)}'>"
            "<path d='M54 18 V136 H490' fill='none' stroke='#b1c5c0'/>"
            f"<text x='4' y='26'>{text(upper)}</text><text x='4' y='134'>{text(lower)}</text>"
            f"<text x='56' y='154'>{first}</text><text x='476' y='154'>{last}</text>"
            + "".join(polylines) + "</svg></figure>")


def summary_section(audit):
    rows = audit["days"]
    identity = audit["run_id"]
    assessed = assessment_label(audit)
    status = "complete" if assessed == "全日を監査済み" else "problem"
    header = (f"<header><p>村の経済検証</p><h1>{text(identity)}</h1><p class='{status}'>"
              f"{text(assessed)} · 条件 {text(audit['condition'])} · シード {text(audit['seed'])}</p></header>")
    fulfilled, need = food_totals(rows)
    facts = [
        ("観測した確定日", f"1〜{audit['last_committed_day']}" if rows else "未実行"),
        ("食料充足率", percent(share(rows))),
        ("充足単位", number(fulfilled) if rows else "—"),
        ("必要食料単位", number(need) if rows else "—"),
        ("終了理由", audit["exit_reason"]),
        ("合計現金", number(rows[-1]["cash"]) if rows else "—"),
        ("回復日", audit["recovery_day"] or "未到達"),
        ("最後の不確定日", audit["incomplete_day"] or "—"),
        ("実装版", audit["code_revision"]),
        ("設定 SHA-256", audit.get("source_config_sha256") or "—"),
        ("ジャーナル SHA-256", audit["journal_sha256"]),
    ]
    return header + f"<section><h2>実行結果</h2>{table(('指標','値'),facts)}</section>"


def assessment_label(audit):
    partial = audit["evidence_status"] != "complete"
    if audit.get("fixture_kind") == "display-only":
        return "表示試験用データ · 部分結果" if partial else "表示試験用データ"
    return "部分結果" if partial else "全日を監査済み"


def product_series(rows):
    if not rows:
        return ""
    products = [value["product_id"] for value in rows[0]["products"]["rows"]]
    labels = {(value["product_id"], row["day"]): value for row in rows for value in row["products"]["rows"]}
    result = []
    for product in products:
        references = []
        next_references = []
        executions = {channel: [] for channel in CHANNELS}
        for row in rows:
            day = row["day"]
            item = labels[product, day]
            reference = item["today_reference"]
            references.append((day, Fraction(int(reference["numerator"]), int(reference["denominator"])) if reference else None))
            next_quote = item["next_reference_from_simulator"]
            next_references.append((day, int(next_quote) if next_quote is not None else None))
            for channel, sales in executions.items():
                trade = item["trades"][channel]
                units = int(trade["quantity"])
                sales.append((day, Fraction(int(trade["amount"]), units) if units else None))
        result.append(chart(f"商品{product}の当日参考価格", "coin / 個", references))
        result.append(chart(f"商品{product}の翌日参考価格", "coin / 個", next_references))
        for channel, sales in executions.items():
            result.append(chart(f"商品{product}の{CHANNELS[channel]}加重約定単価", "coin / 個", sales))
    return "".join(result)


def single_report(audit):
    if audit["schema"] != "maes.village-audit.v1":
        raise ValueError("unsupported metric schema")
    rows = audit["days"]
    share_points = [(row["day"], None if (value := share([row])) is None else value * 100) for row in rows]
    cash_points = [(row["day"], int(row["cash"])) for row in rows]
    series = chart("村の食料充足", "%", share_points) + chart("全口座の現金", "coin", cash_points)
    rendered = summary_section(audit) + f"<section><h2>日次推移</h2><div class='series'>{series}</div></section>"
    rendered += f"<section><h2>商品価格の日次推移</h2><div class='series'>{product_series(rows)}</div></section>"
    windows = []
    for name, first, last in WINDOWS:
        totals = window_totals(audit, first, last)
        fulfilled, needed = totals if totals else (None, None)
        windows.append((name, f"{first}〜{last}", percent(ratio(totals)), number(fulfilled), number(needed)))
    rendered += f"<section><h2>期間集計</h2>{table(('区間','日','食料充足率','充足単位','必要食料単位'),windows)}</section>"
    household_rows = []
    for actor, row in audit["households"].items():
        required, fulfilled = int(row["need"]), int(row["fulfilled"])
        observed = Fraction(fulfilled, required) if required else None
        household_rows.append((observed, int(actor), row))
    household_rows.sort(key=lambda row: (row[0] is None, row[0], row[1]))
    pay = [(actor, number(row["fulfilled"]), number(row["need"]), percent(observed), number(row["longest_fasting"]))
           for observed, actor, row in household_rows]
    rendered += ("<section class='long-table'><h2>住民別の充足</h2>"
                 + table(("住民ID", "充足単位", "必要単位", "充足率", "最長完全欠食日数"),pay) + "</section>")
    if rows:
        prices = []
        for item in rows[-1]["products"]["rows"]:
            def trade_fields(channel):
                sale = item["trades"][channel]
                return (CHANNELS[channel], number(sale["quantity"]),
                        sale["price"]["display"] if sale["price"] is not None else "無約定")
            for channel in CHANNELS:
                reference = item["today_reference"]
                prices.append((item["product_id"], *trade_fields(channel),
                               reference["display"] if reference else "—", number(item["next_reference_from_simulator"])))
        rendered += ("<section><h2>最終確定日の価格</h2>"
                     "<p class='note'>約定単価は金額÷約定数量。参考価格は当日の対象提示価格の単純平均。</p>"
                     + table(("商品ID","商流","約定数量","加重約定単価","当日の参考価格","翌日の参考価格"),prices)
                     + "</section>")
    return page(f"{audit['run_id']} — 村の経済検証", rendered, audit)


def comparison(index_path, summary_path=None):
    index = read(index_path)
    by_case = {}
    for row in index["runs"]:
        key = row["condition"], row["seed"]
        if key[0] not in CONDITIONS or key[1] not in SEEDS:
            raise ValueError(f"unknown comparison run: {key}")
        if key in by_case:
            raise ValueError(f"duplicate comparison run: {key}")
        if not row["id"].replace("-", "").isalnum():
            raise ValueError("invalid result directory name")
        source = index_path.parent / row["id"] / "audit" / "audit.json"
        audit = read(source) if source.is_file() else None
        if audit and (audit["schema"] != "maes.village-audit.v1" or
                      (audit["condition"], audit["seed"]) != key):
            raise ValueError(f"audited run identity did not match {key}")
        by_case[key] = row, audit
    rows = []
    pairs = {(condition, reference, name): [] for condition, refs in COMPARISONS.items()
             for reference in refs for name, _, _ in WINDOWS}
    paired_rows = []
    observations = {
        key: [window_totals(audit, lo, hi) for _, lo, hi in WINDOWS]
        for key, (_, audit) in by_case.items() if audit is not None
    }
    for condition in CONDITIONS:
        for seed in SEEDS:
            row, audit = by_case.get((condition, seed), ({}, None))
            if not row:
                status = "未実行"
            elif not audit:
                status = "監査結果なし"
            else:
                status = assessment_label(audit)
            amounts = observations.get((condition, seed), [None] * len(WINDOWS))
            rows.append((condition, seed, status, audit["last_committed_day"] if audit else "—",
                         *("—" if not totals else f"{percent(ratio(totals))} ({number(totals[0])}/{number(totals[1])})"
                           for totals in amounts),
                         "—" if audit is None else audit["recovery_day"] or "未到達"))
            for reference in COMPARISONS.get(condition, ()):
                other = observations.get((reference, seed), [None] * len(WINDOWS))
                differences = []
                for (name, _, _), result, reference_totals in zip(WINDOWS, amounts, other):
                    amount, base = ratio(result), ratio(reference_totals)
                    if amount is None or base is None:
                        differences.append("—")
                    else:
                        delta = (amount - base) * 100
                        pairs[condition, reference, name].append(delta)
                        differences.append(f"{float(delta):+.2f}")
                paired_rows.append((condition, reference, seed, *differences))
    aggregate = [(condition, reference, window, len(deltas),
                  "—" if not deltas else f"{float(statistics.median(deltas)):+.2f}",
                  "—" if not deltas else f"{float(min(deltas)):+.2f}",
                  "—" if not deltas else f"{float(max(deltas)):+.2f}")
                 for (condition, reference, window), deltas in pairs.items()]
    outcome_headers = ("条件", "シード", "状態", "確定日", "介入前", "介入中", "回復初期", "後期", "回復日")
    if summary_path:
        with summary_path.open("x", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(outcome_headers)
            writer.writerows(rows)
    fixture_notice = ("<p class='problem'>表示試験用データ</p>" if index.get("fixture_kind") == "display-only" else "")
    rendered = ("<header><p>村の経済検証</p><h1>条件とシードの比較</h1>" + fixture_notice + "</header>"
                "<section class='long-table'><h2>期間ごとの対応差</h2>"
                "<p>食料充足率の差をポイントで表示。両条件で期間の全日がそろうシードを集計。</p>"
                + table(("条件","比較対象","期間","有効ペア数","中央値","最小","最大"),aggregate)
                + "</section><section class='long-table'><h2>80条件・シードの観測状況</h2>"
                + "<p>食料充足率の括弧内は、期間の充足単位 / 必要食料単位。</p>"
                + table(outcome_headers,rows)
                + "</section><section class='long-table'><h2>シード別の食料充足率の差</h2>"
                + table(("条件","比較対象","シード","介入前","介入中","回復初期","後期"), paired_rows)
                + "</section>")
    return page("条件とシードの比較 — 村の経済検証", rendered,
                {"rows": rows, "aggregate": aggregate, "paired_rows": paired_rows})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--audit", type=Path)
    source.add_argument("--index", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--summary", type=Path, help="new comparison CSV")
    options = parser.parse_args()
    if options.summary and not options.index:
        parser.error("--summary requires --index")
    try:
        if options.out.exists() or (options.summary and options.out.resolve() == options.summary.resolve()):
            raise ValueError("report output paths must be distinct and new")
        rendered = single_report(read(options.audit)) if options.audit else comparison(options.index, options.summary)
        with options.out.open("x", encoding="utf-8") as destination:
            destination.write(rendered)
    except (OSError, KeyError, ValueError, TypeError) as error:
        parser.exit(1, f"village report: {error}\n")


if __name__ == "__main__":
    sys.exit(main())
