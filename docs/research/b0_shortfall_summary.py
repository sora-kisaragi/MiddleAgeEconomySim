"""Read-only research helper for a fully extracted B0 run, not an acceptance judge.
Usage: python b0_shortfall_summary.py <directory containing manifest.json>
"""
import collections
import csv
import hashlib
import json
from pathlib import Path
import sys

p = Path(sys.argv[1])
m = json.loads((p / "manifest.json").read_text())
assert m["last_committed_day"] == m["last_exported_day"] == "365"
for f in m["files"]:
    assert hashlib.sha256((p / f["path"]).read_bytes()).hexdigest() == f["sha256"], f["path"]
cfg = json.loads((p / "config.json").read_text())
assert cfg["code_revision"] == "642179102440cce7bc92cc82355875de763ecefd"
assert cfg["source_config_sha256"] == "bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237"
owners = {int(a["owner"]) for a in cfg["actors"] if a["kind"] == "business" and a["owner"] is not None}
total, last30 = collections.Counter(), collections.Counter()
rank_units = collections.defaultdict(collections.Counter)
days = collections.defaultdict(list)
price_counts = collections.Counter()
cash = {}
for day in range(1, 366):
    q = p / f"day-{day}"
    d = json.loads((q / "day.json").read_text())
    with (q / "actors.csv").open() as f:
        a = {int(x["actor_id"]): x for x in csv.DictReader(f) if x["kind"] == "person"}
    assert len(a) == 100
    seq = list(dict.fromkeys(int(x["actor_id"]) for x in d["decisions"]
                             if x["phase"] == "8" and int(x["actor_id"]) in a))
    ranks = {x: i + 1 for i, x in enumerate(seq)}
    by_actor = collections.Counter()
    for s in d["economy"]["shortfalls"]:
        i, n, reason = int(s["actor_id"]), int(s["food"]), s["reason"]
        total[reason] += n
        by_actor[i] += n
        days[reason].append(day)
        if day >= 336:
            last30[reason] += n
        rank_units[reason][(ranks[i] - 1) // 10 + 1 if i in ranks else "missing"] += n
    assert all(by_actor[i] == int(x["food_shortage"]) ==
               int(x["food_need"]) - int(x["food_fulfilled"]) for i, x in a.items())
    if day in (275, 365):
        cash[day] = {i: int(x["cash"]) for i, x in a.items()}
    for v in d["next_day"]["prices"]:
        if v["product_id"] == "1":
            price_counts[f'{v["seller"]}:{v["price"]}'] += 1
groups = {}
for name, group in (("owners", owners), ("nonowners", set(cash[365]) - owners)):
    groups[name] = dict(count=len(group), cash275=sum(cash[275][i] for i in group),
                        cash365=sum(cash[365][i] for i in group),
                        lost_cash=sum(cash[365][i] < cash[275][i] for i in group))
print(json.dumps(dict(seed=cfg["seed"], manifest_files=len(m["files"]),
                      total=total, last30=last30,
                      first_day={k: min(v) for k, v in days.items()},
                      rank_decile_units=rank_units, bread_quotes=price_counts,
                      groups=groups), indent=2))
