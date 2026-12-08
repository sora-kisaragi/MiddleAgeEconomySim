# 追加文献・失敗事例台帳（2026-12-08 JST）
L01–22/G01–08の既存台帳との重複を除外。研究の重点は個人の反復所得と生活費・配分制度・設計適合性。独立エージェントは利用できず分野別探索。該当節を読んだものと抄録のみを区別し、未読本文の数値を推測しない。定量値は先行モデル固有であり100人村の閾値に転用しない。

|ID・分野|書誌・閲覧範囲|条件・結果|限界・B0/Tへの適用|
|---|---|---|---|
|L23 生存・農業|Fonteijn, H.M.J., van Oort, P.A.J., Hengeveld, G.M. (2024), DARTS: Evolving Resilience of the Global Food System to Production and Trade Shocks, JASSS 27(2),1. [DOI](https://doi.org/10.18564/jasss.5307) [本文](https://jasss.soc.surrey.ac.uk/27/2/1.html) の抄録、Results: Baseline 3-months average food satisfaction、Sensitivity analyses results、図6/7/12の本文説明（図画像未精読）|交易統合度と生産構成の異なる4世界、平常と輸出禁止、感度分析。生産/必要量85→105→125%で全体食料充足0.771→0.953→1.0。価格±50%の影響は小さく、著者は富裕層が先に取引する順序の影響を指摘。都市国家の貧困層で0.464の例|月次、多地域、価格・現金・優先順序の仮定に依存。B0は日次・順序ローテーション。生産総量、在庫、順序、所得を分離し非線形性・個人分布を確認|
|L24 生存・市場・歴史|Allen, R.C. (2001), The Great Divergence in European Wages and Prices from the Middle Ages to the First World War, Explorations in Economic History 38(4),411–447. [DOI](https://doi.org/10.1006/exeh.2001.0775) [著者所属機関書誌・抄録](https://ora.ox.ac.uk/bookmarks/uuid%3A5c956d0b-35c5-4876-927c-52c46f86fd69)|14世紀以降の欧州都市の物価・賃金。1500–1750年に多くの都市の実質所得が低下し先進都市は維持。個別比率・本文未確認|都市史料で村の直接校正不可。現金額・税率を直接比較せず、実質賃金/必要消費バスケット、就業日数、地域時代差を評価|
|L25 貨幣・所得|Seppecher, P. (2012), Flexibility of Wages and Macroeconomic Instability in an Agent-Based Computational Model with Endogenous Money, Macroeconomic Dynamics 16(S2),284–297. [DOI](https://doi.org/10.1017/S1365100511000447) [出版社抄録](https://www.cambridge.org/core/journals/macroeconomic-dynamics/article/abs/flexibility-of-wages-and-macroeconomic-instability-in-an-agentbased-computational-model-with-endogenous-money/890FC15C5058C2C03459231FD6213010)|基準で賃金・利益分配が安定するモデルの賃金柔軟性を高めるとデフレ・失業・活動縮小、危機へ。最低賃金の対照では需要を支え危機を回避。定量係数未確認|内生貨幣・現代雇用経済で閉鎖固定貨幣B0と異なる。賃金引下げが企業利益・家計需要・税収へ及ぼす交互作用を測る。最低賃金の実装を直接推奨しない|
|L26 市場・配分|Grimm, V., Kovarik, J., Ponti, G. (2008), Fixed Price plus Rationing: An Experiment, Experimental Economics 11(4),402–422. [DOI](https://doi.org/10.1007/s10683-007-9184-y) [出版社抄録](https://www.cambridge.org/core/journals/experimental-economics/article/abs/fixed-price-plus-rationing-an-experiment/E3C5361167ABB54C0C926E2EFAFCE0A4)|固定価格・需要超過時の比例配分、需要不確実性下で真の需要以上に申告する均衡インセンティブ。実験では高価格で均衡を上回り低価格で下回る傾向。個別試行数・効果量未確認|人間実験でB0のルールNPCとは異なる。順番制の代替として按分を試すとき過大申告・重複intent・端数・予算を検査|
|L27 市場・労働|Fenig, G., Petersen, L. (2017), Distributing scarce jobs and output: experimental evidence on the dynamic effects of rationing, Experimental Economics 20(3),707–735. [DOI](https://doi.org/10.1007/s10683-016-9507-y) [出版社抄録](https://www.cambridge.org/core/journals/experimental-economics/article/abs/distributing-scarce-jobs-and-output-experimental-evidence-on-the-dynamic-effects-of-rationing/56585155A2CBFD573A8F5F797FDDCB32)|人間の労働・消費市場実験、毎期労働または財が配分制約。優先配分は生産変動が低く定常状態に収束、ランダム順・均等配分は生産が低水準へ乖離し得る。財を得られないと次期労働が減る傾向。効果量未確認|公平な配分を採用すれば必ず安定するわけではない。B0の欠食→労働能力→生産の経路を固定供給の対照から分離|
|L28 ABM検証|Belfrage, M., Johansson, E., Lorig, F., Davidsson, P. (2024), [In]Credible Models – Verification, Validation & Accreditation of Agent-Based Models to Support Policy-Making, JASSS 27(4),4. [DOI](https://doi.org/10.18564/jasss.5505) [本文](https://jasss.soc.surrey.ac.uk/27/4/4.html) 抄録、Introduction、V&V Plan節|既存研究・適用例をもとに継続的なV&V計画を提案。引用された漁業モデルでは過大な繁殖予測が過剰漁獲につながったと紹介（原論文未確認、独立した失敗試行には計上しない）。定量実験ではない|計算検証と目的に適合するモデル検証を分離。v2/v3の設計不適合は明示的に記録し、食料合格だけで全体を認定しない|
|L29 生存・市場・歴史|López Losa, E., Piquero Zarauz, S. (2021), Spanish subsistence wages and the Little Divergence in Europe, 1500–1800, European Review of Economic History 25(1),59–84. [DOI](https://doi.org/10.1093/ereh/heaa005) 出版社抄録取得、本文の再取得不可|スペインの価格・賃金データで穀物価格を褐色パン価格に置換して最低生活費を再推定。格差発生時期・規模が変わり、ロンドン・アムステルダムの非熟練賃金は従来推定より低い。効果量未確認|パンの価格と原料穀物価格は代替指標として同じではない。B0の食料・生活費バスケットの定義を明示し、モデル内整数貨幣と史料通貨を混同しない|

## ゲーム事例
G09 Ostriv — 開発元配信 [2025-05-10 Alpha 5 patch 9 hotfix 27](https://store.steampowered.com/news/posts/?appids=773790&enddate=1751267983&feed=steam_community_announcements)。Alpha 5は食料種類の選好が単純で、食品間の地域市場価格差がないと説明。Alpha 6開発時、栄養だけで選ぶ試作では高カロリー食品に購入が偏り野菜が無視されたため、嗜好・食品別消費量・価格・階層別賃金の考慮を検討。これは開発者が記述した失敗試行と開発中構想であり、完成版実装や自律価格アルゴリズムの確認ではない。[2020-04-07 Alpha 3 patch 1](https://store.steampowered.com/news/posts/?appids=773790&enddate=1595931084&feed=steam_community_announcements) ではゲーム速度による賃金・家賃の不整合を日次支払へ改めた。B0には栄養充足だけを唯一の生活判断にする限界、日次確定と給与の関係、実質購買力の評価が参考。今回の対象条件（価格変動とNPC生産/消費の相互連動）は部分一致であり、公式実装確認5件の達成には自動算入しない。

## 新しい失敗・限界論点（候補）
- L23: 総供給改善でも貧困層の不足が残る場合、交易構造・購入順による差。
- L25: 賃金柔軟化で需要不足・危機。
- L26: 比例配分の戦略的申告。
- L27: 無作為順または均等配分で生産が定常状態未満へ乖離。
- L29: バスケット価格の定義によって実質賃金の歴史解釈が変わる。
- G09: 栄養のみで選ぶ食品購入ロジックの偏り、速度依存の給与・家賃（別の失敗）。
以上7論点（論文の独立失敗試行数ではない）。累計文献候補29、ゲーム候補8（Eco除外）、失敗・限界論点33。L28は方法論で実験原著として算入しない。本文精読・個別試行の数値・ゲームの実装適合性は未完了。研究受入条件を件数だけで達成としない。
