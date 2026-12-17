# B0農家別需要予測の原本再構成とF8境界（2026-12-17 JST）

関連 #184 / #78 / #183 / #188 / #189 / #190。main 978957d6a57ee45a111cdbf4861c6dfa24c7d355、#183/#186 merged、#188/#189/#190 open。研究開始head e83d9dce18c8b750c1fcb9c5d2c89cfe7c90ec9e。#190は本日08:07時点で正式v4 0/10、42未判定、計画承認・main反映待ち。研究は独立し、v4を起動しない。12/05–16の研究台帳、12/14のF1–7、12/15の45件、12/16のU0–3を参照し重複しない。

## 1. 原本・再現方法
Actions run [47246949138](https://github.com/sora-kisaragi/MiddleAgeEconomySim/actions/runs/47246949138) の旧10ZIPを期限前に実取得。12/15台帳と外ZIP SHA-256が全件一致、内部tar.zst SHA、14620 manifestファイル、journal SHA、全6732940 frame CRC/連番、各seed確定日1〜365を確認。凍結build 642179102440cce7bc92cc82355875de763ecefd、source_config_sha256 bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237 を原本configから再確認。前回取得に失敗したbaseline-v1.jsonはmainおよび#183 head 5172966から取得（同blob b93afd1a3afc35b9089d0ca16b382114b7ee18b8）。凍結計画記載のファイルSHAは上記source_configと一致。設定ファイル本文の独立SHA-256再計算は未実施。農家4、最大13batch/日、stock_days=1、1batch=2小麦、ProducerInput価格4を確認。
解析コード [b0_farm_forecast.py](b0_farm_forecast.py)、実行版と登録版blob bc77aefabe3ccdf825df0b360d58db7de4d25c38 一致。Python3.11+、tar、zstd。実行例: python docs/research/b0_farm_forecast.py B0-seed42-20261217.zip 。各seedのJSONに農家日行、集計、理由別件数を出力。ジャーナルのquote、Trade/PurchaseOrder commandと結果の先頭のみを復号。全台帳の独立再生ではない。凍結 [journal_wire.h L203–222](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/642179102440cce7bc92cc82355875de763ecefd/src/journal_wire.h#L203-L222) の形状と SettlementReason を使用。実売数量・価格・金額を照合し、農家別期首在庫＋実生産−販売＝期末在庫、日別全農家生産と販売を既存audit/products.csvのwheat production/producer_unitsに照合。raw Tradeによる農家小麦販売0。

## 2. 新規実測：農家の計画は販売履歴で再現できる
凍結 [ConfiguredVillage::plan L249–291](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/642179102440cce7bc92cc82355875de763ecefd/src/circulation_configured_village.cpp#L249-L291)、[purchaseHistory L19–58](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/642179102440cce7bc92cc82355875de763ecefd/src/circulation_configured_village.cpp#L19-L58)、[forecastDemand/stockTarget/planProduction](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/642179102440cce7bc92cc82355875de763ecefd/include/circulation/production_plan.h#L284-L332) に対応。終日dで n=min(d,7), T=ceil(直近n日の成立注文販売数の合計/n), W=min(13,ceil(max(0,T−期末在庫)/2)) とする。B0では全注文理由None、raw小麦販売なし。全10seed×365終日×4農家=14600翌日計画（Day366の未実行計画も含む）で、再構成W=記録target_batches=planned_batches。wanted→plannedの追加制約0件。期末在庫・実生産・販売恒等式も全14600件一致。監査と合ったのは記録された計画・取引であり、規則の因果的十分性や一般的なモデル妥当性ではない。

|seed|frame|計画照合|購入注文command結果（全財、reason None）|
|---:|---:|---:|---:|
|1|672613|1460/1460|40088|
|7|673638|1460/1460|40097|
|17|672289|1460/1460|40091|
|42|674388|1460/1460|40075|
|101|674419|1460/1460|40102|
|2027|673985|1460/1460|40095|
|65537|672929|1460/1460|40105|
|104729|672240|1460/1460|40090|
|1000003|673542|1460/1460|40103|
|4294967291|672897|1460/1460|40093|
|合計|6732940|14600/14600|400939|

農家小麦のPurchaseOrder command結果は15110件、全reason None。全期間全seedで農家103/104/105の実生産・販売は各26/日、翌日予定13batch。農家106のみ翌日予定13batch未満3640件（全3650件中）、期末在庫>0の218件すべて106、実生産範囲6〜26。最終30日の各農家の平均販売/翌日生産予定は103/104/105=26/26、106=14/14。村計92=26×3+14。Day240は全seed100、Day300/365は全seed92。農家106の全期縮小は他の3農家に生じなかった。固定価格4のもと、同価の原料offerは価格→quote ID順に選ぶ [eligibleOffers L275–279](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/642179102440cce7bc92cc82355875de763ecefd/include/circulation/production_plan.h#L275-L279) と整合する。quote公開順と各買手の全候補順を個別に再生していないため、ID順を単独原因と断定しない。

seed42 Day249 農家106: 7日販売140、目標20、期末4、翌日計画8batch=16小麦、他3農家78→Day250の農家実生産94、在庫4と合わせ98。製パン予定100との差2は12/15の実測と一致。生産能力を落としたのではなく、成立した販売と在庫に応じた計画が縮小した。初期需要縮小を発生させた購買力の因果的要因は別問題。

## 3. F8: 注文状態と需要履歴の不整合を独立に扱う
全400939 PurchaseOrder command結果のreason=0（None）、reason=22（StaleIntent）0、農家15110件も同様。再送でjournal記録が増えないケースを数えたわけではない。旧B0の記録上、F8のstale拒否が縮小を生んだ仮説は支持されない。#183のB0原因とは切り離し、将来の外部クライアント/LLMの境界検証とする。
一方、凍結とmainの purchaseHistory は最新適格stateを seen に入れた後に理由・seller・plannedを評価する点が同じ。SettlementService::recordOrder L257–309はstaleを注文履歴へ記録するが、現行planの置換はしない。履歴event.revisionは拒否された入力revisionではなく現在intent.revisionを書き込む。revision最大値を選ぶだけの修正案では区別不能。既存 [StaleIntentAndGenericTradeCannotBypassAnExistingFoodNeed L121–138](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/978957d6a57ee45a111cdbf4861c6dfa24c7d355/tests/system_tests/purchase_intent_test.cpp#L121-L138) はproductDemand=3を確認するが翌日purchaseHistoryを直接検査しない。

合成単日オラクル [f8_history_projection_oracle.js](f8_history_projection_oracle.js) を実行、手書き期待値10/10一致。旧履歴相当と現在有効planからの適格残量投影を比較（後者は仕様候補であり直接置換案ではない）。
|条件|旧履歴|適格active投影|
|---|---:|---:|
|欠品拒否のみ|1|1|
|同じ売手へのstale|0|1|
|別売手へのstale|0|1|
|部分成立1＋残量1＋stale|1|2|
|取消|0|0|
|別店への置換（旧/新）|0/1|0/1|
|同一再送（追加eventなし）|1|1|
|InsufficientFunds（履歴ポリシーで除外）|0|0|
|InvalidRequest記録が後にある仮想例|0|1|

4反例で適格残量1が見えなくなる。合成fixtureはledgerを実行しておらず、eventの到達可能性、複数日履歴、失効、実C++との接続は未確認。資金不足のactive planをすべて有効需要と数える変更はしない。実C++ F8提案: 既存fixtureのshopB/wheat0/予算15/必要3を使用し、合法時刻・stateVersionの新commandに旧intent_versionのみ設定。拒否前後でactive plan ID、planned、revision、productDemand、cash、在庫、確定取引を比較。次日予測の実経路では小麦3が維持されるか検査（最初の有効な欠品拒否のみ/同じID再送/別ID stale/別店/部分成立/取消/置換を分離）。6日以上後の読み出しで後日イベントが過去の確定集計を変えないかも別検査。現行観測ポリシーと局所販売機会は区別。P0観測・F8はモデル変更せずレビュー後に開発側で実施。

## 4. 対照実験の追加（H06/H08/U0–U3を補完）
A1: 同価格4・同一売手在庫・買手発注・資金でquote ID/売手ラベルのみ置換、固定順・逆順・輪番・独立した乱数で比較。事前予測: 不足/余剰・販売減少が末尾売手に偏るなら分布が移動。村総量は変わるとは限らない。価格、在庫、農家収支、分位、欠食、道具/労働、7日予測の全経路を計測。ID置換で乱数や役割まで変わらない局所fixtureから先に検証。
A2: 売手別7日履歴に対して、実際に伝達された調達予定・問い合わせ・予約を別因子とする。能力/予定/引当を混同しない。需要情報の追加は過大申告、同時欠品、代替購入による二重計上を生む可能性も検査。食料充足改善は期待仮説であり合格を強制しない。
A3: 価格・賃金・給付/所得分配・備蓄と需要認識を別因子にし、同じ設定下で順序のみの対照と交互作用を測る。先行研究の値をそのまま校正係数にしない。未使用評価seed・条件を事前登録。Vは厳密保存則、Sは旧0/10を維持、Mは機序を支持/反証/未確定で報告。既存正式検証の結果を変更しない。

## 5. 原本保全・残件
旧10artifactは取得時点で全て非expired、2026-12-18 14:18:24〜19:01:43 JST失効予定。全10ZIPを今回の作業領域へ再取得し、外SHA一覧付き2分割ZIPを作成し、格納ZIPを再読み出して照合。276120436/275949034 bytes。大容量原本をGitに追加せず、ユーザーの永続ストレージへ保存したことは確認できない。
独立エージェント利用不可、分野別探索。原本10件の既存データ解析を実施したが新規モデル実行、独立監査器の再実行、実C++ F8 fixture、介入試験、文献精読、独立レビュー、#78最終引継ぎは未完了。#184の受入条件は未達、モデル/設定/閾値/正式検証/PRマージ/Issueクローズ/日次タスクの変更なし。
