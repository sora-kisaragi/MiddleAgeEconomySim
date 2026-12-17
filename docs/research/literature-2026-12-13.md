# 追加文献と制度比較の反例（2026-12-13 JST）

5領域の分野別探索。独立エージェント不可。12/05–12/12の既存8台帳のDOIと資料名を照合して重複を除外。今回の採録は新規査読誌候補5件、既存論文の補足1件、既存ゲームの新規公式資料2件。本文の全ページ精読・独立レビューは未実施。数値は著者の実験結果でありB0への移植係数ではない。

## 生存・農業
- Dobbie, S.; Schreckenberg, K.; Dyke, J. G.; Schaafsma, M.; Balbi, S. (2018), Agent-Based Modelling to Assess Community Food Security and Sustainable Livelihoods, JASSS 21(1), article 9. DOI https://doi.org/10.18564/jasss.3639 。[HTML本文](https://jasss.soc.surrey.ac.uk/21/1/9.html) Results, Figs 7–9（ページ番号なし）。マラウイ農村の家計モデル、2010–2050の人口・降雨変動・市場予測、200反復。水需要充足は92→44%、農家の平均穀物生産は2011年232.1kgから2050年300kg超、農業労働者は2012年以降38.3–69.4kg。農業労働者は生計の上方移行が少ない。供給・アクセス・利用・安定の4軸を区別。モデルの推計であり将来の実測ではない。現行B0の食料栄養単位は食料安全保障の全4軸を表さない。所得別・職業別の経路と資源の追加制約を将来のM評価候補にする。HTMLの結果・序論の該当箇所確認、全文精読ではない。

## 貨幣・所得
- Delli Gatti, D.; Di Guilmi, C.; Gallegati, M.; Giulioni, G. (2007), Financial Fragility, Industrial Dynamics, and Business Fluctuations in an Agent-Based Model, Macroeconomic Dynamics 11(S1), 62–79. DOI https://doi.org/10.1017/S136510050706018X 。出版社抄録のみ確認。異質な企業と銀行の相互作用を含む金融加速モデル。企業規模、成長、利益、不良債権の分布と動態に関する定型化事実を再現したと報告。個々の実験条件、破綻閾値、定量効果、該当ページは未取得。B0への直接適用不可。負債を所得と混同せず、金融制度の有無による増幅を検証する候補。失敗試行としては未カウント。

## 市場・価格
- Li, S.; Lu, L. X.; Lu, S. F.; Huang, S. (2023; online 2022), Estimating the Stockout-Based Demand Spillover Effect in a Fashion Retail Setting, Manufacturing & Service Operations Management 25(2), 468–488. DOI https://doi.org/10.1287/msom.2022.1135 。出版社抄録・書誌。実店舗スポーツ衣料のサイズ間代替・店舗間移送シミュレーション。著者の推定では欠品SKUの満たされなかった需要の約28.1%が逸失販売となる。広範囲の欠品では他SKUへの需要移転が弱まる。該当本文ページ、標本数と詳細実験条件は未確認。衣料サイズの代替率をパン・小麦へ転用不可。F3/F5で店舗別失注・品目代替・村全体の残需要を別系列にする根拠。
- Mani, V.; Thomas, D. J.; Bansal, S. (2022; online 2021), Estimating Substitution and Basket Effects in Retail Stores: Implications for Assortment Planning, Management Science 68(7), 5002–5024. DOI https://doi.org/10.1287/mnsc.2021.4128 。出版社抄録・書誌。大規模から小規模に転換した事務用品12店舗の取引・可用在庫データ。代替のみのモデルの外部予測MAPE22%に対し買物かご効果を加えたモデル7%。品揃え選択で利益改善最大16%と報告。本文該当ページと推定の詳細未確認。複数財の補完関係を含まないモデルでは逸失需要推定が歪む反例。現行B0は単純な食料換算であり、将来の複数財拡張時の評価候補。これらの誤差率はB0の閾値にしない。

## ゲーム経済（既存Capitalism Lab事例の追補）
- 公式 [Enhanced Management Policies](https://www.capitalismlab.com/improvements/management-policies/) ：AIの赤字販売禁止、低供給への許容度、調達先変更、販売品目変更を別の方針として設定できると説明。調達先探索だけでは品目を変えない一方、小売商品選定では変更可能。自律行動は万能な解ではなく、制度により探索候補が制限される。
- 公式 [Setting the Default Internal Sale Status](https://www.capitalismlab.com/resources/gameplay-faq/set-default-internal-sale-status/) ：既存の購入リンクは売手が簡単に解除できない仕様で、供給途絶から買手を保護する。一方、売手の自社供給が不足する反例が公式FAQにあり、販売ユニット除去は在庫消失を伴う。B0の予約・契約の比較では拘束と取消のトレードオフに注目する。公式仕様であり、実測プレイ・内部コード確認なし。B0に在庫消失を導入する提案ではない。既存のゲーム数には加算しない。
- StarsectorのコミュニティWikiも検索したが、開発者一次資料と内部の個人NPC経済が確認できなかったため、新規公式ゲーム事例に算入しない。

## ABM検証
- Troost, C. et al. (2023), How to keep it adequate: A protocol for ensuring validity in agent-based simulation, Environmental Modelling & Software 159, 105559. DOI https://doi.org/10.1016/j.envsoft.2022.105559 。[著者所属機関の掲載ページ](https://doi.org/10.3929/ethz-b-000581858) 抄録・書誌。妥当性を単一工程でなく、構築から推定・不確実性分析まで一貫した前提の裏付けとして扱う12ステップを提案。数値比較の一次実験ではない。本文精読・ページ特定未実施、全条件達成の根拠にしない。V/S/Mを分けたうえで、Mの指標ごとに適用文脈・前提・反証可能性を記録。
- 既存文献の補足: Borgonovo, E.; Pangallo, M.; Rivkin, J.; Rizzo, L.; Siggelkow, N. (2022), Sensitivity analysis of agent-based models: a new protocol, Computational and Mathematical Organization Theory 28, 52–94. DOI https://doi.org/10.1007/s10588-021-09358-5 。[本文](https://link.springer.com/article/10.1007/s10588-021-09358-5) §6.2.1、§6.2.3、§7。Garbage Can Modelで3つの手続きと7パラメータを変化させ、非数値的な問題構造が最重要因子。機会数との相互作用は98.8%で正、平均+2.8%（基準となる平均解決決定割合10.4%）。手続きとパラメータの相互作用は一因子ずつの探索では見逃される。B0では発注前フィルタ、需要信号規則、取引順序と価格/賃金の交互作用を事前定義。数値の一般化不可。既存DOIのため件数は追加しない。
- 追加探索のみ（査読済み論文数には入れない）：Buffalo, V.; Pearson, C. A. B.; Klein, D. (2026), Realizing Common Random Numbers: Event-Keyed Hashing for Causally Valid Stochastic Models, arXiv:2603.11084 https://arxiv.org/abs/2603.11084 。抄録のみ。逐次PRNGでは分岐変更後に同seedのdraw対応がずれる問題を指摘、イベントキー付き乱数を提案。B0にそのまま当てはまるかは凍結RNGの呼出とキーの棚卸しが必要。未確認の査読状態、実験条件・効果は保留。

## 次回
追加数を優先せず、既存台帳の本文ページ・条件・定量結果を整理し、H08と所得・上流・順序の対照設計をV/S/Mの評価表に統合。今回の市場反例と家計分布の根拠は同日分析を参照。独立レビュー未実施、歴史的適合性・介入効果未確定。
