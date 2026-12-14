# 5領域の根拠精査・反例追補（2026-12-14）

既存12/05–13の9台帳を取得しDOIを比較。新規査読誌候補2件、既存論文の追補4件、既存ゲームの公式資料追補1件。件数のために重複加算しない。分野別探索（独立エージェント不可）。下記はHTML本文の特定節・表・図または抄録確認であり全文精読ではない。記事番号形式のため節・図表を位置指定し、紙面ページ未照合と明記。

## 生存・農業
- 新規: George Van Voorn, Geerten Hengeveld, Jan Verhagen (2020), An agent based model representation to assess resilience and efficiency of food supply chains, PLOS ONE 15(11), e0242323. DOI https://doi.org/10.1371/journal.pone.0242323 ; [本文](https://pmc.ncbi.nlm.nih.gov/articles/PMC7676680/) Table 3, Model analysis, Results Fig 2–3. 3種の取引選択×7ネットワーク×3ショック×100反復=6300 run、各300期（初期化100、平常100、ショック100）。既定生産100に対し需要120、保存率0.95、ショック対象割合0.5。効用を重視する取引方式は効率が高い一方ショック影響が大きく、消費者の嗜好ショックは生産・交易ショックより強い。図から正確な効果量の転記は未実施。供給不足を前提とするモデルで明示的貨幣・価格・現実データ校正・参入退出なし。B0へ数値移植不可。需給の効率だけでなく余剰備蓄・代替調達・回復を測る。公開実装 https://www.comses.net/codebases/05f6bc80-f79e-4850-9066-ffd914395aa4/releases/1.0.0/ は論文の記載を確認したがコード未取得。
- 既存追補: Hubert M.J. Fonteijn, Pepijn A.J. van Oort, Geerten M. Hengeveld (2024), DARTS, JASSS 27(2) 1, DOI https://doi.org/10.18564/jasss.5307 [HTML](https://jasss.soc.surrey.ac.uk/27/2/1.html) Discussion, Appendix A Submodels. 輸出禁止は90か月目、102か月目まで観測。国際取引依存世界ではショック後に一度平常へ戻っても再度充足が低下。価格は事前固定、買手は現金降順（同額は乱順）。B0の輪番とは違い、貧富と順序が交絡する。数値の再転記は行わず、回復後再悪化を観測する根拠に利用。

## 貨幣・所得
- 新規: Chao Wang, Xitong Ma, Xing Jin, Honghai Zeng, Zhen Wang (2024), HMAE: a high-fidelity multi-agent simulator for economic phenomenon emergence, Frontiers in Physics 12, 1451423. DOI https://doi.org/10.3389/fphy.2024.1451423 [本文](https://www.frontiersin.org/journals/physics/articles/10.3389/fphy.2024.1451423/full) §§3.1–3.2.2, Table 1–2, Figs 3–8. 15000労働者、10企業、1000ステップ、10実験平均、学習確率0.1/率0.05、企業税率25%、12労働者類型。実験で労働時間・所得・消費が全般に低下し、賃金は低水準へ収束。具体的低下率は本文図から今回抽出していない。政府政策は固定、現代中国の設定、商品同質、模倣学習という仮定。適応的賃金でも購買力が改善するとは限らない反例。B0の賃金・価格・労働を別因子で比較し、所得・消費の分布も観測する。史実として扱わない。

## 市場・価格
- 既存追補: Aditya Jain, Nils Rudi, Tong Wang (2015; online 2014), Demand Estimation and Ordering Under Censoring: Stock-Out Timing Is (Almost) All You Need, Operations Research 63(1), 134–150. DOI https://doi.org/10.1287/opre.2014.1326 [出版社抄録](https://pubsonline.informs.org/doi/abs/10.1287/opre.2014.1326?journalCode=opre)。複数期間newsvendor、Poisson/正規需要の未知平均。欠品時刻の利用は欠品有無のみの観測に対する期待利益損失を平均76.1%軽減するが、高需要不確実性・薄利では時刻利用でも過剰発注がより大きくなる例。完全需要観測との対照。個別パラメータ/該当本文ページ未取得。B0の予測改善が過剰在庫を起こし得るため、利益・廃棄も測る。
- 既存追補: Daniel Steeneck, Fredrik Eng-Larsson, Francisco Jauffred (2022; online 2021), Estimating Lost Sales for Substitutable Products with Uncertain On-Shelf Availability, MSOM 24(3), 1578–1594. DOI https://doi.org/10.1287/msom.2021.1015 [出版社抄録](https://pubsonline.informs.org/doi/10.1287/msom.2021.1015)。米国小売1商品カテゴリで推定逸失率3.0% vs 帳簿在庫を可用性の代理とした0.2%。隠れMarkovモデルと多項logit、合成実験と実データ。サンプル規模・本文該当ページ未確認。F7はこの問題を単純な状態で表現するが、推定係数は移植しない。

## ゲーム経済
- 既存GearCity [公式マニュアル Supply And Demand](https://wiki.gearcity.info/doku.php?id=gamemanual:howto_supplyanddemand)（2022-01-10更新表示）本文 Too Much Supply / Demand, Excess Capacity During Recessions。需要は売上と逸失販売の合計と説明。生産能力不足時には増産だけでなく価格調整を選択し、不況下の遊休工場・販売拠点は維持すると現金を失う。これはプレイヤーへの経営指南と公式仕様であり、NPCの内部推定や個人消費の実装、プレイ実測は未確認。食料価格引上げは生活悪化を伴い得るためB0への無条件適用は不可。

## ABM検証
- 既存追補: Guus ten Broeke, George van Voorn, Arend Ligtenberg (2016), Which Sensitivity Analysis Method Should I Use for My Agent-Based Model?, JASSS 19(1) 5, DOI https://doi.org/10.18564/jasss.2857 [本文](https://jasss.soc.surrey.ac.uk/19/1/5.html) §§5.8–5.11。再生資源と移動・繁殖個体、広い初期個体数範囲では約90%絶滅。回帰分析のため範囲を狭め、1000点×5反復を実行。一次多項式のR²43.9±4.1%、反復内分散比0.88%と報告。狭い範囲の分析では破綻領域が薄まるため、B0でも失敗ケースを別集計し、校正域と外部評価域を分ける。これらは対象モデル固有でB0の必要反復数を規定しない。

## 評価
今回の資料は経済成否を強制するためでなく、代替可能性、効率と頑健性、動的賃金の副作用、観測精度と過剰発注、サンプル範囲の選択バイアスを検査するために使用。独立レビュー・史料との定量比較・本文未取得箇所は残る。新しい実装や設定採用は提案しない。
