# 需要信号の盲点と意思決定機構の棚卸し（2026-12-10 JST）

## 対象と証拠
#184/#78/#84の12/10方針改訂、main 978957d6a57ee45a111cdbf4861c6dfa24c7d355、#183/#187/#186マージ済み、研究PR #188（作業開始時5355ffa8efb346047319cf228ab82e4972b48dbb）、方針PR #189 openを確認。旧B0の10原本とT/Zは既存12/7〜9の集計・ハッシュ・再現コードを参照し、今回は再ダウンロードや正式再実行を行わない。旧B0凍結コード642179102440cce7bc92cc82355875de763ecefdとmainを静的比較。V（実装健全性）、S（経済結果）、M（モデル妥当性）を区別する。下記は観測とコード上の機序であり、因果実験の結果ではない。

## 1. 需要予測は売上だけではないが、注文前に切り落とされた需要は届かない
- [旧B0 purchaseHistory L19–58](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/642179102440cce7bc92cc82355875de763ecefd/src/circulation_configured_village.cpp#L19-L58) と [main L19–58](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/978957d6a57ee45a111cdbf4861c6dfa24c7d355/src/circulation_configured_village.cpp#L19-L58) の取得APIは全履歴→recentへ変更されているが、観測信号の選別は同じ。各売手・商品・IntentIdの成立数量と、最終履歴が在庫不足拒否またはreason Noneの部分成立である場合のplanned_quantityを集計する。現金不足、取扱制約、注文なしの不足はこの抽出では加算しない。planned_quantityのライフサイクルと複数売手への再試行の帰属は追加検証が必要（過大/過小計上を断定しない）。
- [forecastDemand L27–65](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/978957d6a57ee45a111cdbf4861c6dfa24c7d355/include/circulation/production_plan.h#L27-L65) は直近最大7確定日、最新revisionごとにsold+affordable_unfilledを合計し、ゼロ観測日も平均の分母に含める。初期需要は履歴が空の時だけ。旧B0とmainの同ヘッダblobは111aafbd7c8c3cd3355f836c1a6975cb828770f9で一致。
- [PriceCurve L19–48](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/978957d6a57ee45a111cdbf4861c6dfa24c7d355/src/household_food.cpp#L19-L48) は在庫ゼロのquoteを除外し、各購入量を在庫、上限、現金で切る。[L125–205](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/978957d6a57ee45a111cdbf4861c6dfa24c7d355/src/household_food.cpp#L125-L205) で小麦・パンの組合せを栄養充足優先、費用・嗜好・準備金で選ぶ。[L209–226](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/978957d6a57ee45a111cdbf4861c6dfa24c7d355/src/household_food.cpp#L209-L226) は意図登録後も計画注文が空ならPassしか返さない。旧B0とmainのhousehold_food.cpp blob d1b561d884a7ae8bd83827ea3d0a2c7d91e73e34 は一致。
- したがって、買いたいが現金がない人だけでなく、現金があるが在庫ゼロで注文を発行できない人も、注文履歴ベースの需要信号には現れない可能性がある。診断用のFoodShortfallEvidenceは別経路に存在（[households L372–406](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/978957d6a57ee45a111cdbf4861c6dfa24c7d355/src/circulation_households.cpp#L372-L406)）。旧B0とmainの同ファイルblob f3514be7f94f09dd0f924eca58bacd6bc60c6a60は一致。診断情報を売手が全て知るべきという意味ではない。既存の不足診断と市場が観測できる情報を区別する。
- [生産計画 L291–332](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/978957d6a57ee45a111cdbf4861c6dfa24c7d355/include/circulation/production_plan.h#L291-L332) と[小売計画 L71–108](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/978957d6a57ee45a111cdbf4861c6dfa24c7d355/src/merchant_policy.cpp#L71-L108) はこの需要から在庫目標、予算、仕入を決定する。上流の生産も発注が減ると縮小し得る。

### 反例による静的検算（架空の単一商品、100人各1個、在庫目標1日、初期在庫・費用・供給上限は別途固定）
| 7日すべて同条件 | 実需 | 支払能力のある需要 | 成立 | 記録された在庫不足注文残 | forecastDemandの日平均 |
|---|---:|---:|---:|---:|---:|
| 全員購入 |100|100|100|0|100|
| 8人資金不足・発注なし |100|92|92|0|92|
| 8人は資金あり・在庫ゼロで発注なし |100|100|92|0|92|
| 8人は資金あり・在庫不足拒否を履歴に記録（残数量8） |100|100|92|8|100|

2,3行は観測信号だけでは識別不能。7日窓を使うため、6日100・1日92なら合計692/7≒98.86、7日すべて92なら92。これはコード式の説明であって、旧B0の実測日次目標を再計算した結果ではない。旧B0の10seedの全期不足17762、在庫12756、現金5006、最終30日の在庫4640/4800、最終日生産92個という既存集計と整合するが、因果関係は未確定。

## 2. 適応能力の実装棚卸し（対象は100人村の通常のCLI経路、全リポジトリの機能有無は断定しない）

| 主体 | 実装確認 | 現行経路での制約・検証候補 |
|---|---|---|
| 家計 | 小麦/パン代替、現金・準備金・嗜好、日次就労応募、出資、生活履歴 | 代替が限定的で購入候補が在庫・現金で切られる。失業・購買力低下に対する職業技能形成や自給行動は今回確認範囲にない。 |
| 雇用 | [L123–151](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/978957d6a57ee45a111cdbf4861c6dfa24c7d355/src/circulation_employment.cpp#L123-L151) 日次の求人から選択、順序ローテーション等。標準村では初日opening_jobs、以降は一般求人経路（configured_village L362–368）。 | 雇用先の切替は既に可能。producer/merchantのwage_per_slotをEmploymentTargetへ渡す（employment L7–14, configured_village L372–377）。賃金交渉・内生賃金更新はこの経路で確認できず、職業変更と混同しない。 |
| 生産者 | forecast・予算・労働・材料・道具から生産計画、留保・分配、休止/再開の診断 | [configured_village L545–565](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/978957d6a57ee45a111cdbf4861c6dfa24c7d355/src/circulation_configured_village.cpp#L545-L565) はRetail以外の提示価格を当日価格のまま固定し、Retailのみ更新。卸売9の張付きは少なくともこの経路の設計と整合。数量適応と価格適応を別に試験。参入退出・レシピ切替は今回確認範囲外。 |
| 店舗 | 7日需要、在庫日数、費用・粗利・価格変更幅、予算に基づく仕入・翌日価格調整 | 在庫切れ・価格下限・整数刻み・薄利固定費を分離。売上低下を需要消滅と同一視しない。 |
| 政府 | 税率・日次給付予算・受給範囲を設定、確定税/給付記録 | [configured_village L219–228](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/978957d6a57ee45a111cdbf4861c6dfa24c7d355/src/circulation_configured_village.cpp#L219-L228) は設定・ID範囲の給付リストを構成。景気・所得・財政に応じた政策更新はこの経路で未確認。外生政策自体は有効な比較条件。 |
| 共通判断器 | 候補・観測・決済の分離と外部判断器の接続点。 | 候補が単一の計画やPassだけなら判断器を高度化しても選択肢は増えない。LLM導入を先行しない。 |

## 3. V/S/M分類と対照実験（未実行）
|優先|仮説と分類|比較条件・測定|反証と副作用|
|---|---|---|---|
|P0|H-signal: 注文前の欠品による需要の検閲（Mの構造上の限界候補）|同一原本から日/phase/actor/intent/quote/order/revisionで必要量、在庫、現金、栄養換算、判断候補、Pass理由、未成立注文、成約、翌日目標を連結。単位は商品と栄養を混ぜない。seller未割当需要を各店舗へ重複加算しない。|欠品で発注なしが存在しない、または補正しても予測と目標が変わらない場合は弱まる。|
|P1|H-adapt: 数量調整と固定卸売価格・賃金が所得/供給縮小を増幅（M未確定）|現行を対照。市場可視の欠品問い合わせのみ追加→価格更新のみ→賃金更新のみを別因子。固定総貨幣、容量、労働制約維持。同じ校正seed・初期条件で比較し後に独立seed評価。|価格・賃金変更で不足や失業が増える、利益・所得が偏る、在庫/価格振動増大。固定価格制も正当な比較対象。|
|P2|H-distribution: 所有者への資金集中と給付配分（S観測済み、M未確定）|T/Zの既存比較を参照。財源同一でID非依存の制度を候補化し、所得・資産分位、生活費、供給、税・企業利益の変化を測定。|低所得所有者が排除される、他seedで効果消失、政府資金が尽きる。|
|P3|H-order/seed: 順序・性格の差と集計収束（S観測済み、乱数完全無効は支持されない）|順序・性格seedを別要因として記録。固定順・輪番・許容された代替配分と同一総供給で比較。|公平性が改善しても生産/投資誘因が悪化、乱数変更が差を生まない原因は別の固定制約。|
|P4|備蓄・生産・回復（M未確定）|通常条件とS50/D150/SD、復元後の回復時間と非回復、初期資産・在庫依存、道具耐久、購買力・労働を比較。|適応が長期資源消耗を増やす場合も記録。|

P0のデータを先に回収し、現行診断の不足と経済主体が知ることのできる情報を峻別する。観測用の全知情報を実行時の売手に与えることは別制度である。支払不能な生存需要は自動的に有効需要として発注しない。V違反（保存則/設計容量等）は別判定、合理的破綻もSの有効な結果。新しいMの採否に単一seedの365日合格や全主体黒字を要求しない。研究の支持/反証/未判定はそのまま開発へ引き継ぎ、閾値変更をしない。

## 残件
journal全10本のintent→注文→翌日目標の再構成、planned_quantityの残量・取消・再試行の意味確認、#189マージ後の計画/検査器版管理の整合確認、史料・文献の精読、独立レビュー。今回は静的ソース調査と既存実測の参照のみであり、新規モデル実行・実装変更・正式再検証・マージ・クローズは行わない。
