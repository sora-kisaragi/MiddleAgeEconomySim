# 旧B0全10seedの需要信号照合完了と購買予算・上流計画の補足（2026-12-12 JST）

関連 #184 / #78 / #183 / #186 / #188 / #189 / #190。
main確認時 978957d6a57ee45a111cdbf4861c6dfa24c7d355。#183/#186マージ済み、#188/#189/#190 open。#190は開発側Z10準備、干渉しない。凍結B0 642179102440cce7bc92cc82355875de763ecefd、設定SHA-256 bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237、旧正式run 47246949138。旧版の正式結果・閾値は維持。

## 1. 前回未完了の3原本を実際に再集計

12/11の研究コード [b0_demand_trace.py](./b0_demand_trace.py) を同一Git blob bf66eb7b932804352ee923e22194a9c7ba299b82 と確認して実行。GitHub Actionsから残3ZIPを取得し、API digest、同梱tar.zstのSHA、manifestの全4386ファイル、journal SHA、全フレームCRC・連番、365確定日を検査。既存独立監査intents.csvの主要10項目照合がすべて成立した。3実行ともPython終了0。シミュレーション・完全独立監査器の再実行ではない。

|seed|artifact ID|frame|intent照合行|在庫不足栄養単位|現金不足栄養単位|現金不足初日|閉店後の目標低下初日|在庫不足初日|365日閉店後目標|
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
|65537|15822304117|672929|39471|1256|496|241|246|273|93|
|1000003|15827434843|673542|39472|1262|498|241|245|269|93|
|4294967291|15828000023|672897|39472|1282|498|241|245|251|93|
|今回合計|—|2019368|118415|3800|1492|—|—|—|—|
|全10（前回7を合算）|—|6732940|394712|12756|5006|—|—|—|92または93|

|seed|外部ZIP SHA-256|journal SHA-256|
|---|---|---|
|65537|8fad1a275f659301637308b69a726d39beaa8f2b332b1abc922b9f9f93514d33|9c98a0d28150ef063b421df2b27438c182bc626013ceaa1daff55634ef3af665|
|1000003|c6bb2defb9da53994e4fa07542237bffe3f6975800f36dc92132f5c41a7239ba|377f50e1c3bd6fdf407fb5f2c49d12b5fec3d6aa52995a60caa6c7e154ad1597|
|4294967291|29d897a89b7618d0094f6143b8905c89ab5fd4629ad155929e1b9731081eb8c9|548aa33c6a24b4bfb5a93ecbf9e7d21a200dfef68c2050b96c939c8494cddbdb|

3seedで新たに2190店舗日、累計7300店舗日。全10seedで売上の7日平均（店舗別切上げ、開始時は経過日数、在庫日数係数候補1のみ整合）と目標が一致。パンの対象店舗109/110への条件付き未成立残は0。全不足17762栄養単位の該当食料intentは注文イベント0。現金不足→目標縮小→在庫不足の時間順序は10/10。意図は存在するが注文にならない。10seedは過去の正式評価条件であり、将来の新機序の完全な独立評価標本とは言えない。

## 2. 3seedの購入予算を追加照合

既存audit/intents.csvの actor/day と day.json economy.shortfalls を結合。全該当行は必要残2、開始食料credit0、支出0。両店舗の翌日提示価格は全365日11、欠食日は全て2日目以降なので前日のnext_day.pricesを参照可能。下記はintentの budget-spent と公表予定価格の比較で、購入判断瞬間の現金・現物在庫・提示quoteの完全復元ではない。

|seed|現金不足の人日・予算範囲|在庫不足の人日・予算範囲|在庫不足で予算>=11|
|---|---|---|---:|
|65537|248、7–10|628、101–3137|628/628|
|1000003|249、7–10|631、100–3182|631/631|
|4294967291|249、7–10|641、102–3181|641/641|
|合計|746、7–10|1900、100–3182|1900/1900|

例: 65537/Day241/actor13 は予算9、支出0。Day273/actor72 は予算321、支出0、いずれも必要残2、発注なし。前者は11のパンを1個買う予算に満たない。後者は予算上は十分でも注文なし。診断の在庫不足と購買力不足を区別する新しい実測根拠。生活需要をそのまま売上に加えるのは誤り。1900件の予算証拠は今回3seedの範囲であり、前回7seedについて同じ予算照合は未実施。市場観測に使える問い合わせ・支払い可能量と監査専用の潜在需要は別情報。

## 3. 上流の生産計画と実生産の区別

3seedともDay240閉店後の翌日計画はパン製造50batch、店舗労働枠50、在庫目標100。Day365閉店後は46batch、47枠、目標93。Day365当日のパン実生産・小売成立数量は92/92。初日の生産104→2日目96は備蓄や初期計画も含む通常の過渡であり、単純に不調開始とは扱わない。前日計画batch×2と翌日のパン生産をDay2–365で照合したところ、不一致が65537で11日、1000003で3日、4294967291で4日（例 65537 Day278 94計画相当→92生産）。この違いの原因は未同定、実制約の評価対象であって計算バグとは断定しない。

凍結コード [purchaseHistory](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/642179102440cce7bc92cc82355875de763ecefd/src/circulation_configured_village.cpp#L19-L58)、[予測と翌日計画](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/642179102440cce7bc92cc82355875de763ecefd/src/circulation_configured_village.cpp#L570-L632) を再確認。生産者も自らの販売履歴を参照し、閉店後は生産計画を先に決め、予想卸売供給を組み立ててから店舗計画を作成する。単純に店舗目標93が即座に生産93を強制する構造ではない。二段階の販売履歴と在庫・原料・労働・道具・資金の制約を分離する。

[journal_wire.h L254–255](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/642179102440cce7bc92cc82355875de763ecefd/src/journal_wire.h#L254-L255) のDecisionTraceはinput_hash等を持つが完全な観測payloadを保持しない。時点別の可用在庫/予算は正本の状態差分等から別途再構成が必要。日末CSVを判断時点の現金や在庫と誤認しない。

## 4. 対照設計の追補（実験未実施）

P0 観測のみ: 同一入力・seed・順序で、actor/intent/revision、観測時刻、quote、商品、提示価格、可用在庫、残予算、残栄養、候補削除理由を監査に追加する案。確定経済イベント・状態hashに差がないことを検証（診断メタデータ差は明示）。売手に観測されない内部情報を渡さない。
P1 需要信号: 価格・賃金・供給能力・順序を固定し、現行と支払可能な欠品問い合わせの制度を比較。A=10の予算/パン11、B=100の予算/在庫0の対照で、どちらも売上0だがBのみ問い合わせ候補。両者を同一の追加注文にしない。小麦への代替、同じintentの再試行、部分成立、取消、別店舗への再注文を合成fixtureで検証。例: 1個購入希望→A欠品問い合わせ→Bで成立1個なら、村全体のユニーク成立需要は1、Aの失注観測は別系列、2個分の村需要ではない。予約は決済/在庫引当と区別。全体需要を販売数量・失注数量の単純和にしない。必要残栄養単位とパン/小麦の換算を厳密に分ける。
P2 上流制約: 予測のみ変更し卸売の予測・翌日計画・予定batch・実batch・原料/道具/賃金予算・不足理由を接続。事前予測は認識された未成立需要が増える場合の目標増加であり、実供給増・飢饉解消までは保証しない。供給制約で出力が増えないなら別機序として記録。過剰在庫や労働不足も評価。
P3 購買力: 支払不能746件の観測を参照し、既存T/Zの所得分配と関連付ける。価格・所得・給付の単独効果は未確定。現行固定卸売価格、賃金と給付、労働順序を各1因子で比較し、所得分位と需要の変化を観測。初期備蓄・道具補充・乱数・危機/回復を従来案と統合する。
V/S/M: Vの厳密な保存・設計制約は維持。Sの旧B0不合格は維持。MはH08の注文欠落と売上→目標式の機序を全10seedで支持するが、介入効果・歴史的妥当性・最初の購買力低下は未確定。経済の成否自体はモデル実装の合否としない。

## 5. 再現手順

Actions run 47246949138 の上記artifactを取得しZIP SHA照合、同梱sha256sum -c、tar --zstd -xf。取得済みの研究コードは同一blobを用いて `python b0_demand_trace.py <extracted>/issue-78/baseline/B0-SEED-365/B0-SEED-365`。出力daysのtargetを合計し最初に100未満となる日を抽出。補足の予算・上流集計は以下のロジックで再現できる（各行は既存のmanifest照合済み原本を入力とする）。

```python
import csv, json
from pathlib import Path
from collections import Counter
p = Path("issue-78/baseline/B0-65537-365") # seedを変更
run = p / p.name
intents = {(int(r["day"]), int(r["actor_id"])):r
           for r in csv.DictReader((p/"audit/intents.csv").open())
           if int(r["actor_id"]) <= 100}
prod = {int(r["day"]):int(r["production"])
        for r in csv.DictReader((p/"audit/products.csv").open()) if r["product_id"] == "1"}
counts = Counter()
budgets = {}
plans = {}
prices = {}
for day in range(1,366):
    d = json.loads((run/f"day-{day}"/"day.json").read_text())
    n = d["next_day"]
    prices[day] = {int(x["price"]) for x in n["prices"]
                   if x["seller"] in ("109","110") and x["product_id"]=="1"}
    plans[day] = sum(int(x["planned_batches"]) for x in n["plans"] if x["recipe"]=="bread")
    for sf in d["economy"]["shortfalls"]:
        r = intents[day,int(sf["actor_id"])]
        reason = sf["reason"]
        assert day>1 and prices[day-1]=={11}
        assert (r["opening_credit"],r["remaining"],r["spent"])==("0","2","0")
        b = int(r["budget"])-int(r["spent"])
        counts[reason,b>=11]+=1
        budgets.setdefault(reason,[]).append(b)
print(counts, {k:(min(v),max(v)) for k,v in budgets.items()})
print(sum(prod[d]!=2*plans[d-1] for d in range(2,366)))
```

残件: 前回7seedの予算・上流追加照合、観測時点の状態復元、取消/部分成立/代替の実fixture・独立レビュー、文献精読と対照案統合。今回は独立エージェントを利用できないため分野別探索。旧10seedのjournal需要照合は完了したが、Issue全条件は未完了。既存モデル・設定・正式実行・閾値・日次タスク・PRマージ・Issueクローズ変更なし。
