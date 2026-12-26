# 100人村の研究から正式評価までの開発計画

2026-12-26 JST 時点。[ロードマップ](./Project_Vision.md)の段階1・2を並行して進める。[方針改訂 #189](https://github.com/sora-kisaragi/MiddleAgeEconomySim/pull/189)に従い、機序を検証するための計測と対照を優先する。100人村の正式受入は未完了。以下の工程は完了記録でも正式実行の承認でもない。

## 何が分かっているか

- [旧B0 #183](https://github.com/sora-kisaragi/MiddleAgeEconomySim/pull/183) は計算健全性 V 10/10、シナリオ成功 S 0/10。seed 42 は村充足92%、個人最低73.33%、完全欠食8日、循環不合格。M は未確定。全失敗原本、未完走、版ごとの設定差、校正結果を分けて残す。[証拠保全案 #191](https://github.com/sora-kisaragi/MiddleAgeEconomySim/pull/191) は再実行ではない。
- [12/26 所得分析](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/d574d2b2275436bf87ffedb4828c7c6dceaae593/docs/research/b0-ewi3-income-2026-12-26.md) は既知B0の探索結果。70のseed×窓で現金傾向 trend30 と実現所得 income30 の判定が一致した。Day240から30日間の初回現金不足は両者とも97件検出、99件見逃し。Day300では必要費と支出が違っても初回不足の正例がない。所得分解だけで予測が改善するとの説明はこの比較で支持されない。閾値の再調整より、欠品による支出減と購買力不足を区別できる対照を先に作る。
- [研究 #184](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/184)・[研究PR #192](https://github.com/sora-kisaragi/MiddleAgeEconomySim/pull/192) の仮説は候補。現象ごとに創発、仮定の限界、実装不具合、未確定を区別し、対立説明、観測可能な差、反証と適用範囲を残す。

## 開発マイルストーンと引き渡し

| 順序 | 開始条件と作業 | 次へ渡す証拠 |
|---|---|---|
| 1 計測の信頼性 | [P0 #194](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/194) と [R1 #196](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/196) のレビュー結果と統合先を確認 | [#195](https://github.com/sora-kisaragi/MiddleAgeEconomySim/pull/195) の3日間の正本比較と [#197](https://github.com/sora-kisaragi/MiddleAgeEconomySim/pull/197) の性格7,000値の照合は各PR報告の範囲。新しい計測でも同一build・設定・seedで診断有無の確定イベント、状態hash、日次値を照合。差が出れば比較中止 |
| 2 局所試験 | 既存テストと最新mainを再確認し、F8・N1の未検証の接続だけを試す | 下記の陽性・陰性対照と再現記録。仕様と違えば修正と回帰試験を分け、結果のない仮説を本番の制度に採用しない |
| 3 予備比較 | 1・2の境界確認後、順序と容量を分ける。続いて財政配分、価格・所得応答を一要因ずつ比較 | 対応seedごとの効果、逆効果、差なし、欠測と保存則。家計の欠食改善と同時に事業赤字・在庫枯渇・税収不足も点検 |
| 4 独立評価 | 校正履歴と照合した未使用seed・制度、指標、方向、許容差、窓、除外条件と反証条件を事前登録 | 理論・史料の地域、年代、単位、出典と比較し、感度・反例・限界を指標ごとにレビュー。既知の正式10seedは盲検群にしない |
| 5 新版の正式評価 | 採否を記録し、変更する場合は計画・スキーマ・実装・設定・検査器・閾値・証拠形式をレビューして凍結。別途承認後に実行 | 全10seedと下記の統合証拠。同一版の既存原本を先に照合し、校正や予備試験の数字は正式結果へ移さない |

## 実装担当への対照案

[12/23 の予測と反証条件](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/d574d2b2275436bf87ffedb4828c7c6dceaae593/docs/research/b0-ewi-transfer-2026-12-23.md) と [12/25 の既存テスト調査](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/d574d2b2275436bf87ffedb4828c7c6dceaae593/docs/research/b0-ewi2-cash-trend-2026-12-25.md) に基づく案。進行中Issueの条件は各本文を維持する。

- **F8**　有効な欠品残1の後に旧revisionを新コマンドで拒否する場合と、拒否なしを比較。残量・現金・在庫・成立量が同じでも閉店履歴から翌日の予測だけが欠落するか調べる。取消・置換は別対照。差がなければこの経路の欠落説は支持されない。旧B0の StaleIntent は0件であり、旧不合格の原因には数えない。
- **N1**　前日の食料不足と充足から翌日の能力4/8、求人、割当、賃金、再購入を追う。現金・価格・順位を揃え、求人ゼロなら両群とも有給労働ゼロ。資金と求人が十分でも容量差が不足継続に伝わらなければ容量だけの説明を退ける。賃金方式を確認し比例を仮定しない。
- **順序**　雇用・購入・同価売手の各順序を現行と事前指定の別順で交差させる（2³）。ID、性格、役割、給付、期首残高・在庫、価格と外生事象を固定する。局所で順位反転を確認してから、順序依存なら割当・欠品の偏りも順位に追随するか調べる。追随しなければ順位だけで説明しない。雇用・購入順の独立化の有無×容量応答の有無は別の2×2とする。
- **所得・需要**　平常、供給のみ減少、購買力のみ減少、複合、市場停止、価格欠測を分ける。介入解除後も回復・非回復を追跡。欠品で支出が減るときに必要費を用いた警告が現金傾向より見逃しを減らすか調べる。誤警報の許容幅を先に固定し、改善なし・超過なら採用を見送る。正例なしなら感度は未判定。新たな予備条件を正式80runに加算しない。

## 既存の正式証拠を並行して整理する

[基準 #78](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/78) の有効な同一版の原本を起点にする。上の研究完了やS成功を既存証拠の照合の前提にしない。保存則違反・版混在なら当該比較を止め、原因と対象runを保全する。

| 工程 | 必要な入力と出力（各Issue本文の全条件を維持） |
|---|---|
| [E06 #79](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/79) | B0に対してS50・D150・O150・SD各10seed。介入前・中・解除後の実制約、生活と回復を比較。必要量増は購買力減と区別 |
| [E07 #80](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/80) | L20はB0、PMIN・PFIXはE06のS50と対応比較。各10seed。事業資金再配分と家計所得を区別 |
| [E08 #81](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/81)・[E09 #82](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/82) | B0全10とS50・D150の42を再現し、再構築・再生成を照合。耐久は固定ホストのReleaseでB0/42を365日予熱1回・測定5回、3650日測定1回。全出力・メモリも記録 |
| [E12 #84](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/84) | 中核10＋40＋30＝80runと別枠の再現・耐久・性能・故障・正式HTMLを同一版で照合。E01〜E11、#59・#60、V01〜V16の証拠・hash・欠損・再実行手順を索引化 |

[評価方針](./Model_Validity_Policy.md) と [詳細設計](./Low_Level_Design.md) を参照。旧集計器の合否をそのまま残し、三軸の記録と併記する。未実行・欠損・未判定は合格に含めない。
