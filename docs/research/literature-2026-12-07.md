# 追加文献台帳（2026-12-07）
L01–L16、G01–G07、F01–F20を確認し重複を排除した。今日の主作業は原本再集計。独立エージェントを利用できる環境がないため分野別探索。文献を発見したことと全文精読・個別試行検証を区別する。

|ID|書誌・確認範囲|実験条件と知見|限界とB0/Qへの適用|
|---|---|---|---|
|L17 生存|Thorn, A.M. (2026), Households under pressure: a systems framework for modeling the “watch” famine archetype, Journal of Public Health Policy 47(Suppl 1),120–134, [DOI](https://doi.org/10.1057/s41271-026-00646-5), [本文](https://pmc.ncbi.nlm.nih.gov/articles/PMC13503275/)。抄録・Introduction・Results（Fig.5説明）|閉鎖的農耕/園芸世帯、平常2年後に0.5〜2.5年の不作。1年の全収穫失敗・適応なしで翌年1/4時点までに75%死亡、配給のみではシミュレーション終了時50%生存。採集の追加で改善するが、配給と採集の併用が採集単独より悪い場合もあった|部分的なシステムダイナミクスモデル、死亡・栄養エネルギー、採集に時間/労働コストを含めない。B0では個人の累積食料・反復所得と備蓄を分け、配給策の副作用も計測。生存数を直接校正しない|
|L18 貨幣|Chakraborti, A. (2002), Distributions of money in model markets of economy, IJMPC 13(10),1315–1321, [DOI](https://doi.org/10.1142/S0129183102003905), [著者稿抄録](https://arxiv.org/abs/cond-mat/0205221)。抄録のみ|閉鎖系・貨幣保存、各主体が取引で同額を投じる交換モデル。短期は指数約1のべき分布と指数尾、長期は一部に貨幣が集中して分布が崩壊|生産・賃金・税を省いた交換モデル。Qの所有者偏在と同じ機構とは断定不可。保存則と個人の流動性は別指標。条件別人数・試行長は未確認|
|L19 市場|Jain, A., Rudi, N., Wang, T. (2015; online 2014), Demand Estimation and Ordering Under Censoring: Stock-Out Timing Is (Almost) All You Need, Operations Research 63(1),134–150, [DOI/出版社抄録](https://doi.org/10.1287/opre.2014.1326)。本文図表未確認|多期間newsvendor、Poisson/normal需要で売上時刻から学習。品切れの有無だけの観測による利益損失の平均76.1%を品切れ時刻の利用で解消（完全需要観測との比較）。不確実性が高く利幅が小さい場合の例外も報告|現代小売の期待利益最大化。B0は注文不能・購買力不足もあるので、必要量と支払可能需要の区別を維持。時刻情報だけで経済を救えるとは言わない|
|L20 市場|Mersereau, A.J. (2015), Demand Estimation from Censored Observations with Inventory Record Inaccuracy, MSOM 17(3),335–349, [DOI/出版社抄録](https://doi.org/10.1287/msom.2015.0520)|真の在庫が不確実な小売店で、在庫誤差を無視した需要推定に系統的な下方偏りを示し、誤差統計量を使うヒューリスティックで低減|B0の台帳在庫自体に誤差があるという証拠はない。観測可能な出品量と実物在庫を区別する対照案の補助。効果量/本文未確認|
|L21 市場|Conlon, C.T. & Mortimer, J.H. (2013), Demand Estimation under Incomplete Product Availability, AEJ: Microeconomics 5(4),1–30, [DOI/出版社抄録](https://doi.org/10.1257/mic.5.4.1)|自動販売機の4時間ごとの在庫観測を使った推定。品切れによる利用可能性を補正すると需要推定が異なり、欠品による利益への影響も大きくなると報告|実証対象は複数製品の販売と代替。村の食料需要に直接転用しない。B0では成立売上/候補なし/未成立/必要栄養を分離。定量効果・本文未確認|
|L22 ABM検証|Lee, J.-S., Filatova, T., Ligmann-Zielinska, A., Hassani-Mahmooei, B., Stonedahl, F., Lorscheid, I., Voinov, A., Polhill, J.G., Sun, Z., Parker, D.C. (2015), The Complexities of Agent-Based Modeling Output Analysis, JASSS 18(4),4, [DOI](https://doi.org/10.18564/jasss.2897), [本文 §1.3,2.1–2.4](https://jasss.org/18/4/4.html), [査読誌目次](https://www.jasss.org/18/4/contents.html)|方法論。出力の分布・分散安定性・検定目的で必要run数が異なる。単一設定の複数乱数試行、時系列と分布を併用する。固有の失敗試行数は未確認|10固定seedは受入契約であって統計的な十分性を意味しない。QとB0を異なるseedで比較した観測を因果としない。365000人日を独立標本数と扱わない|

## ゲーム経済（新規候補 G08）
The Guild - Europa 1410、開発者の第7回開発日誌「Economy and Events」（2026-07-31、[Steam公式配信](https://steamcommunity.com/app/311260/announcements/)）。市場原材料の欠品時には別製品へ生産転換するか採取場所から直接入手する選択肢がある。税・労働力・季節・イベントも費用・市場状況に関わる。開発者自身がデモ段階の経済が設計意図を十分反映していないと説明。これは設計方針と未完成の自己評価であって、NPC自律取引の内部アルゴリズムや失敗頻度を確認したわけではない。旧B0の固定レシピ・原材料制約と比較候補。直接適合するゲームの確定数にはまだ加算しない。

## 追加論点
- F21 L17 不作時の適応なし、配給のみ、採集併用の反例。条件・割合を確認。現実の死亡率の推定ではない。
- F22 L18 保存される貨幣でも特定の交換則で集中崩壊（抄録、個別試行詳細未確認）。
- F23 L19 品切れ有無だけで学習した場合の利益損失。時刻追加が常に最適注文を下げるわけではない反例。
- F24 L20 在庫誤差を無視することによる下方推定（B0の台帳誤差と同一視不可）。
- F25 L21 商品の利用可能性を無視した需要・利益影響推定の偏り。
- F26 G08 開発途上の経済の限界、原材料不足への対応（定量的失敗試行ではない）。

累計文献候補22（査読誌掲載候補20）、ゲーム候補7、失敗・限界論点26。査読区分、該当ページ、全文、独立した失敗試行の詳細を確認してから正式受入判定。L22は掲載号でrefereed article確認。L17は刊行・受理記録と該当Resultsを確認。L18–L21は抄録中心で数値未確認部分は明記。既存ゲームについて公開実装/実測がない場合は推測に留める。
