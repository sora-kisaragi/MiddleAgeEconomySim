# 需要観測・農業リスク・労働制度・感度分析の追加台帳（2026-12-12）

関連 #184 / #188。独立エージェントなし、分野別探索。12/05〜12/11の文献台帳を対象DOI・作品名で照合し、今回の追加候補5論文とゲーム候補1作品を区別する。抄録・HTML本文の該当節を確認した範囲のみ記載。全文精読、PDFページ同定、各論文の再現計算は行っていない。数を満たすため未確認値を補わない。

|分野・書誌|確認範囲・実験条件・観測結果|B0への適用限界|
|---|---|---|
|生存・農業: Angourakis et al. (2022), Weather, Land and Crops in the Indus Village Model, Quaternary 5(2), article 25, [DOI](https://doi.org/10.3390/quat5020025)|[出版社HTML](https://www.mdpi.com/2571-550X/5/2/25) §§2.1,3（実験4/5, Figs.10–11）,4.1–4.3。25 km²、2500 ha単位、日次、6実験・6穀物。実験3/4では耕作面積50%、各作物1/6。実験4では河川流入増が高生産地を増やす一方、冠水で耕作可能面積も減少。実験5では雑穀比率と総収量の相関が全土地で正、渇水に弱い作物は好条件地でのみ有利。個別相関係数・図の数値とPDF頁未確認。|作物・土壌・季節のリスクを単一の生産倍率で表し切れない。論文は農業環境モジュールまでで、人間・消費・取引・労働の循環は未統合と明記。インダス文明の近似を中世の史実に転用しない。[著者公開データ・コード](https://github.com/Andros-Spica/Quaternary_Angourakis-et-al-2022_Rproject) は今回未実行。|
|貨幣・所得: Dosi, Pereira, Roventini & Virgillito (2018; online 2017), The effects of labour market reforms upon unemployment and income inequalities, Socio-Economic Review 16(4),687–720, [DOI](https://doi.org/10.1093/ser/mwx054)|[出版社抄録・§2.4](https://academic.oup.com/ser/article/16/4/687/4739737)、[著者機関書誌](https://hdl.handle.net/10807/114562)。労働市場拡張K+S ABMに制度変更、労働者の交渉力・賃金圧縮で失業と所得格差が増える結果、グローバル感度分析でも支持。具体的係数・試行数・表・結果頁は未精読。|動的賃金が万能な改善とは限らない。固定/交渉・雇用の対照で所得分位、企業利益、需要と失業を同時評価。近現代の資本財・消費財・銀行を備えたモデルで閉鎖村とは異なる。|
|市場: Steeneck, Eng-Larsson & Jauffred (2022; online 2021), Estimating Lost Sales for Substitutable Products with Uncertain On-Shelf Availability, Manufacturing & Service Operations Management 24(3),1578–1594, [DOI](https://doi.org/10.1287/msom.2021.1015)|出版社抄録（1578頁相当）。部分隠れMarkovモデルと多項logit、入手可能性推定のシミュレーションと米国小売データ。対象カテゴリの逸失販売推定が約3.0%、帳簿在庫を可用性の指標とした場合0.2%。具体的品目・標本数・本文表未確認。|帳簿在庫と判断時点の販売可能在庫を区別する。推定比率を村の失注率に適用しない。購買力制約や栄養換算は別途必要。|
|市場: Pritchard, Sweeney, Çelebi & Evers (2023), The impact of stockout-based switching on fill rates, Journal of Business Logistics 44,741–763, [DOI](https://doi.org/10.1111/jbl.12359)|出版社抄録（741頁相当）。欠品時代替とサービス水準を決定木で評価。品目充足率は代替意欲が高いと過大推定しがちで、カテゴリ充足率にも非対称代替の例外。定量誤差・試行条件の詳細未精読。|パンから小麦への代替、同一intent再試行、品目と栄養の充足率は別。カテゴリ全体の需要へ単純に失注を加えない。|
|ABM検証: ten Broeke, van Voorn & Ligtenberg (2016), Which Sensitivity Analysis Method Should I Use for My Agent-Based Model?, JASSS 19(1), article 5, [DOI](https://doi.org/10.18564/jasss.2857)|[HTML本文](https://jasss.soc.surrey.ac.uk/19/1/5.html) §§3.3–3.5,5.7–5.11,6（Table 4）。更新資源を採取・移動・繁殖するABM。15パラメータ中11に個体数0への転換点。初期個体数の広い範囲ではほぼ90%が絶滅し、感度指数推定には範囲を狭めた。縮小範囲1000設定×5反復、線形回帰R²43.9±4.1%。OFATは機序を理解するが交互作用を見ない、Sobolは全域平均化で転換点を捉えにくい。PDF頁は未照合。|失敗runを除去して平均だけで評価しない。探索範囲を変えた場合は別集団として報告。局所単因子比較の後に交互作用と独立条件を評価。10seedだけで感度分析が十分とは断定しない。|

既存文献補足（新規件数に数えない）: Axtell et al. (2002) [DOI](https://doi.org/10.1073/pnas.092080799)、[PMC本文](https://pmc.ncbi.nlm.nih.gov/articles/PMC128597/) Discussion/Conclusions。環境・人口モデルが長期の人口動態を概ね再現しても、1300年頃の完全放棄を説明し切れず、一部が残存し得る。著者は疾病・社会制度維持等を追加仮説として提示。12/05台帳の補足であり歴史的な因果確定ではない。基準シナリオの数値一致と機序妥当性の区別の例。

## ゲーム経済（補助事例）
Manor Lords [公式Version 0.8.117更新](https://store.steampowered.com/news/app/1363080/view/683017363938871567?l=russian)（2026年11月頃、ページ検索抜粋。正確な日付は未確認）。開発者は生産上限が負になって生産停止した不具合、輸入した必要財を再輸出するAI不具合、狩猟上限到達時に雇用/解雇を繰り返す問題を修正。家族の食料消費は市場供給の品目要求を優先する変更。公式発表であり自前実測ではない。家計貨幣・価格と市場分配の具体的な内部結合は未確認なので、NPC価格形成を確認済みと数えない。補助事例として候補に留める。

## 結論
特にSteeneck et al.の可用性情報の問題とten Broeke et al.の失敗領域・転換点の扱いを優先。旧B0の不足原因、予算、成立取引、上流計画の照合結果は [12/12研究記録](./b0-demand-trace-completion-2026-12-12.md) を参照。全知の予測、全世帯への一律補助、任意の強制生産は基準案にしない。現行シナリオの経済不合格と実装不良を区別する。文献の候補数・確認節数を正式受入数にしない。独立レビュー未実施。
