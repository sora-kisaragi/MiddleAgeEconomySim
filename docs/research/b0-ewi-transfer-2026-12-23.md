# EWI1の制度間移送・局所反証仕様（2026-12-23 JST）

関連 #184 / #78 / #183 / #192。確認時main be3078f9554270533b16dc528ab61e4bf5a025d2、研究開始head 617808224f070c87b97937394dc7f35b9cddc157。#183/#186/#188/#193 merged、#78/#184 open、#192 open、#191別文書PR。12/05–22の18文献台帳、12/21財政、12/22 EWI/N1、既存開発35条件を参照。新規の経済実行ではなく原本の読み取り専用解析。

## 1. 原本・方法
Libraryの既存3分割歴史ZIPから旧B0全10件、既存Z10校正1001/1002/1004およびT10校正1002の4件を取得。全14件の内tar.zst SHA、各manifest 1462ファイル（計20468）、journal SHA、365日終了を照合。旧B0は originals-verified.json の外ZIP、内tar、manifest、journal、経済判定hashも照合。T10/Z10は同梱diagnosticのmanifest/journalと一致。校正ZIPは今回計算したSHAであり外部API digestを独立確認したものではない。
旧B0: build 642179102440cce7bc92cc82355875de763ecefd、source config bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237。校正build 4b979ae0e8357e9ae73210d35e6ac03d8fca7455、Z10 config 48874a39a600987a72a30ae9a202dbab7a3b0ae3c58d3c55c96ba7fbc0c304e7、T10 config 7d6eb0375f8d1474876de69aa797ccbb5100f9e109f0873ae584ed114ea93f6a。
解析 [b0_ewi_transfer.py](b0_ewi_transfer.py) は過去のaudit actor表でなく確定日次actor CSVから観測時点の現金を読む。翌日パン価格は両店同値をassert。初回CASH_SHORTAGEをday.jsonから取得。前日まででなく観測日末までの既発生者を除外。予測期間は(d,d+h]、警戒はC<k*p、等号は陰性。閾値を今回変更しない。各標本100人で依存を残す。
Python 3.13.5、tar/zstd。実行: python docs/research/b0_ewi_transfer.py <旧B0 ZIP10件とoriginals-verified.jsonのディレクトリ> <Z10校正ZIP3件> <T10校正ZIP1件> 。初回の逐次実行は8件で時間上限、残り2件+Z10を関数単位で再開し成功、T10を別途追加（校正設定の許可リスト拡張のみ）。全14件のassert通過。最終コードSHA256 39ea38305af38112addbbfc3d0a7790e8374be9a8336f92622893ff94efc2d78。旧・Z10は許可リスト拡張前の同一ロジックで実行。全journal frame CRC再監査、設定本文の独立SHA算出、完全独立監査器、モデル再実行はしていない。

## 2. 新規結果：観測期間の固定と制度間移送の失敗
各セル TP/FP/TN/FN。
|条件 d/h/k|旧B0 10件|Z10 3件|T10 1件|
|---|---|---|---|
|180/185/14|218/0/780/0|0/0/300/0|0/0/97/3|
|180/30/14|0/218/780/0|0/0/300/0|0/0/100/0|
|240/30/7|134/0/801/62|0/0/300/0|0/0/100/0|
|240/30/14|196/214/587/0|0/0/300/0|0/27/73/0|

旧B0は前回の4条件を独立の入力表から再現。180日・年末までの真陽性218人の警告先行は60–96日。240日7日分は1–22日。旧B0価格11、T10/Z10は観測180/240日のパン価格100。金額でなく価格比の基準を移送しても、T10で180日には誰も警戒せず、年末までに初回不足3人を全員見逃した。T10の240日14日分基準は30日先の誤警報27人。Z10は実際に現金不足がない300人に警報なし（特異度100%、再現率・適合率は定義不能）。T10は再現率0/3、適合率未定義。基準全陰性がT10で97% accuracyでも検出0なのでaccuracyを採否基準としない。旧10seedでの完全識別が一般化するという仮説の反例。旧B0と校正はコード・設定・seedが異なるため何が原因かは未確定。全て過去に研究した原本であり厳密なholdoutではない。V10/10、旧S0/10を維持し、校正を正式件数に加えない。

校正原本の照合識別子（外ZIP SHA / manifest SHA）:
- Z10 1001: 58a4101ec0729f69537e78788f08dfd7d8bf45414ef8de4b8b0c188ac1ba23ad / fb0279a24c3648b0d9f786cc83c11a5314ccfc27a77bd6c12d3205de49698791
- Z10 1002: 9f142732cfff62a44f219e532fe61bfee33d6559aecd8014b1e2f4cb77fa54a6 / 3a75b8dd5cf05b6e3e110a1a8a7df41a3f47ad2aadb4800a35c8da43b264ad8c
- Z10 1004: c6e91e0ae76556f585cf775ee8bdfc0bd91bf035fd0e34692d31d2edbaaf7e5e / db6d32da6f7d748cf90839bb65c7c4e5767ae7813547b6c7a254abda267ebec5
- T10 1002: fb583d610d4af362e9f90c256f3a38b9874625b9c32fe06a8531b5696be714bd / 22d5b1acd5a259d788af9672d8c49f0f7a73839fb18ff6ee304a527b4ab7a2e7

## 3. 統合検証仕様（未承認、未実装）
コード照合: src/decision_driver.cpp は凍結・現main同blob bf9548252aea592737524dbb7c49ded58d81617b、L83–84 sort/rotate。src/circulation_households.cpp 同blob f3514be7f94f09dd0f924eca58bacd6bc60c6a60、L262,419でlife capacity。src/circulation_configured_village.cpp は旧bb2aa8fcbef912c7c85c5967208d98f92429c2d4 / main49fb0b868ca4aeefff50602b5d745269fb32624b、L19 purchaseHistory、L270/L313予測、L424/L465 capacity参照。現mainと旧版を同一経済モデルとみなさない。
局所fixtureの期待値（算術上の仕様候補で実C++結果ではない）:
|ID|固定入力|期待値・反証|
|---|---|---|
|P0|同一build/config/seed、診断OFF/ON|確定経済イベント列・state hash・日次経済値一致。ログの追加だけで経済が変われば反証|
|N1a|必要労働8、同一求人1件8枠、資金十分、同一主体、容量4/8|成立枠は容量上限以下。労働枠4と8を使い切る契約を許すfixtureなら4/8。賃金が枠比例か定額かは既存契約を確認して別期待値にする。求人なしなら両方0|
|N1b|前日不足/充足、翌日同一現金・求人・価格、同一順序|容量応答だけを切り離す。同順位でも不足継続が変わらなければ容量だけの説明を支持しない|
|F8|有効欠品残1→旧revisionの新command ID拒否|active plan、現金、在庫、成立量は不変。履歴予測で適格残1が消える場合はF8候補の再現。取消や置換を別試験|
|R1|seed42/id261007/bread_preference|draw0=4294961697棄却、draw1=3557688143受理、2410。全7000値は12/21 Pythonオラクルと旧新C++を比較。既存SHA境界テストは再起票しない|
|EWI2|C=1400、p=100、k=14；C=1399も追加|等号陰性・1399陽性。d=180時点既発生者は除外、d+30は正例、d+31は30日予測では陰性、打切り後は未知。正例ゼロなら再現率null、警報ゼロなら適合率null|

E1/B1/A1-R: E=雇用順、B=購入順、A=同価売手順。各0は現行、1はIDを変更しない事前定義の独立順序。000/001/010/011/100/101/110/111の8条件。全条件で同一現金・役割・性格・給付・価格・初期在庫・外生事象キーを維持。1は制度の候補であり経済成功を強制しない。P0/R1を先行し、単日局所fixtureで順位の反転と能力/在庫/予算制約を確認した後、予備比較の8セルを同一seedで対照、さらに未使用seedと条件で再検証。N1はE/Bの独立化×容量応答を別2×2にし、混同しない。独立評価seedは実行前に既存履歴との照合を行って決定（今回は番号を凍結しない）。
計測schema案: run_key/build/config/seed/condition, day/phase/actor_id/role, event_key, order_rank, offer_id, price, need_before, cash_before, budget_remaining, inventory_available, candidate_reject_reason, intent_id/revision, quantity_requested/filled, labor_capacity/requested/allocated/paid, tax/transfer/wage/distribution, next_plan/actual_production, committed_state_hash。各phaseの時点を固定。監査情報は主体に与えない。価格なしはnull、未発注と拒否を別分類、再試行/重複をintentで統合。
EWI2: 30/90/180日と年末までを別目的にし、将来の純所得・必要支出の推計は観測窓までの情報のみを利用する。ベースライン（警報なし、残高比、30日純収支併用）と比較。制度・seed単位で分割、正例/陰性双方を含む独立条件を評価前に確定。指標はFP/FN、precision/recall、先行日数、欠測/打切り、seed別分布。全陰性は高accuracyでも採用しない。T10の見逃しを保存しB0の閾値を再調整して隠さない。警報は観測専用。

## 4. 優先順位付き引継ぎ索引（案）
|課題|既存証拠|支持/未確定・次段階|
|---|---|---|
|P0/P1/F8|b0-demand-trace-completion-2026-12-12.md, b0-farm-forecast-f8-2026-12-17.md|未発注と売上予測の機序支持、介入効果未確定。予約・二重計上・供給上限を試験|
|U0/U1/U2|b0-production-constraints-2026-12-15.md, upstream-allocation-2026-12-16.md|45件の小麦不足支持。公平配分で整数端数による効率低下も検査|
|A1-R/B1/E1|b0-seller-priority-2026-12-18.md, b0-buyer-order-2026-12-19.md, b0-employment-rank-2026-12-20.md|固定順位・共通巡回支持。実C++8セルで交互作用を識別|
|FISC1/D1|b0-fiscal-tiers-2026-12-21.md, household-cash-bridge-2026-12-08.md|固定給付群不足・現金集中支持。因果未確定、同予算比較と必要生活費|
|EWI1/2,N1,R1|b0-liquidity-warning-2026-12-22.md, 本報告|移送失敗確認。局所境界、実C++比較、独立評価|
|M1/H1|literature-2026-12-17.md, literature-2026-12-23.md|歴史指標は地域・時期・現物/現金・季節性を区別。係数直接移植不可|

研究段階の優先順はP0/R1→F8/N1局所→8セル/2×2→FISC1/U1・価格/所得応答→独立評価→承認後凍結・正式10seed。既存の#78/#84の閾値・検証計画は変更しない。研究で不成立を観測すること自体を不合格としない。文献精読・独立レビュー・実C++予備試験・歴史実証・正式引継ぎは未完了。独立エージェント利用不可、分野別探索と自己点検のみ。#184の受入チェックは変更しない。
