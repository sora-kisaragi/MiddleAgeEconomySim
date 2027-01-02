# 一次資料・破綻条件の追加台帳（2026-12-19 JST）

#184。既存14台帳（12/05〜18）からDOI・題名を確認し、重複する既存研究は新規に数えない。分野別探索、独立エージェントなし。今回の新規候補は査読誌5件・会議論文1件・ゲーム関連公開試作2件。全文精読は行っていない。抄録しか取得できなかった場合は定量結果・該当本文頁を未確認とする。候補件数と受入済み件数は別。参照日はいずれも2026-12-19。

| 分野・資料 | 書誌/確認箇所・実験条件 | 結果・反例と適用限界 |
|---|---|---|
| 生存・農業 | Donald N. McCloskey, John Nash (1984), Corn at Interest: The Extent and Cost of Grain Storage in Medieval England, AER 74(1), 174–187. [JSTOR 1803317](https://www.jstor.org/stable/1803317), [著者サイトPDF](https://deirdremccloskey.org/docs/graham/nash.pdf)。DOI未確認。pp.176–177, Table 1 の紙面画像を確認。平均年間消費100、生産標準偏差35の正規分布、飢饉線50の仮定。 | 翌年繰越が5/10/20/50%なら期待飢饉間隔は22/32/44/476年という計算。史実の飢饉頻度そのものではない。著者は大規模繰越が当時の頻繁な飢饉・価格変動と合わないと論じる。種籾と季節在庫を翌年繰越と混同する推計への反例。史料が乏しく、閉鎖村の日次生産に比率を直接移植しない。 |
| 貨幣・所得 | Bruce M. Boghosian (2014), Kinetics of wealth and the Pareto law, Phys. Rev. E 89, 042804, [DOI](https://doi.org/10.1103/PhysRevE.89.042804), [著者抄録](https://pubmed.ncbi.nlm.nih.gov/24827290/)。Yard-Sale Model、閉鎖経済、小額取引極限、解析・数値解、税を含む拡張。 | 著者は税ありのモデルが富の低端の切断と高端の近似的べき乗を示すと報告。係数・数値表・本文該当頁未確認。B0は生産・賃金・所有・消費があり、単なる資産交換モデルではない。現金分布の形と過程を別に検証するための比較対象。 |
| 貨幣・所得 | Bruce M. Boghosian, Adrian Devitt-Lee, Merek Johnson, Jie Li, Jeremy A. Marcq, Hongyan Wang (2017), Oligarchy as a phase transition: The effect of wealth-attained advantage in a Fokker–Planck description of asset exchange, Physica A 476, 15–37, [DOI](https://doi.org/10.1016/j.physa.2017.01.071), [著者抄録のRePEc転載](https://ideas.repec.org/a/eee/phsmap/v476y2017icp15-37.html)。資産交換モデルに再分配と富による取引上の優位を導入した解析・数値研究。 | 著者は優位の強さが臨界値を超えると富の集中が生じると報告。臨界値・具体的設定・該当本文頁未確認。現金保存則から分布の健全性は導けない。B0の企業所有・配当による集中と同じ機序とは限らず、Giniのみの校正も避ける。 |
| 市場・価格 | Jacob D. Leshno (2022), Dynamic Matching in Overloaded Waiting Lists, AER 112(12), 3876–3910, [DOI](https://doi.org/10.1257/aer.20201111)。出版社抄録。異質な財を待ち時間で選択、待ち時間の内生的・確率的変動。 | 変動する待ち時間が配分の非効率を生み、無作為配分が改善し得るとの結果。定量効果・本文該当頁未確認。貨幣取引や毎日の生存財の連続欠食とは別モデル。B1では無作為化を無条件の改善策とせず、最低充足・連続欠食・総量を別評価。 |
| ABM検証 | Jakob Grazzini, Matteo Richiardi (2015), Estimation of ergodic agent-based models by simulated minimum distance, JEDC 51, 148–165, [DOI](https://doi.org/10.1016/j.jedc.2014.10.006), [著者抄録転載](https://ideas.repec.org/a/eee/dyncon/v51y2015icp148-165.html), [所属機関書誌](https://iris.unito.it/handle/2318/1507475)。 | エルゴード性等の条件下で、長期均衡・調整局面の推定の一致性を検討。本文該当頁・数値実験未確認。B0で10seedが同じ92%に収束してもエルゴード性は保証されず、初期条件や固定順序・価格の影響を分離する必要。 |
| ABM検証・乱数 | John K. Salmon, Mark A. Moraes, Ron O. Dror, David E. Shaw (2011), Parallel Random Numbers: As Easy as 1, 2, 3, SC11（会議論文、査読誌件数外）, [DOI](https://doi.org/10.1145/2063384.2063405), [著者PDF](https://thesalmons.org/john/random123/papers/random123sc11.pdf)。p.2、式(2)(3)および本文、画像確認。 | カウンタとキーで乱数に直接アクセス、記述された3族は周期2^128以上、2^64以上の別ストリーム、TestU01の検査群を通過と著者報告。API/ソフトウェアが逐次依存を再導入しない設計も必要。統計的乱数品質だけではイベント対応・ABM妥当性は保証されない。R1の設計根拠。新方式採用やB0の全乱数品質検証は未実施。 |

## ゲーム経済・公開試作（公式製品と区別）

| 資料・確認範囲 | 開発者の記述 / 限界 |
|---|---|
| omikun / [EconSim](https://github.com/omikun/EconSim), README Features。Unity3DのABM実験、公開ソースあり、版・コミット時刻未固定。 | 投入財原価＋利幅による価格、最安値から売買、破産後に高収益職へ再生成、利益税。木材不足→食料価格上昇→非農家の破産を説明。破産時再生成は開発者の設計であり、住民が生存したという証拠ではない。ソースの実行・コード経路検証・定量値未確認。B0では破産・職業移動・人口変動を別々に検証し、再生成による指標改善を避ける。 |
| EmmanuelMess / [RimworldCommerceSimulator](https://github.com/EmmanuelMess/RimworldCommerceSimulator), README Results / Known issues。単一財、村間交易、ランダム金採掘・輸送費、500ステップ、供給村1/8、消費村3/4。 | 作者は商人が売れない在庫を抱え、資金枯渇する問題、価格更新・需要の非現実性を報告。RimWorld本体や個人NPCの実装ではない第三者の試作。図の数値再計算・コード実行未確認。B0の在庫量、購入可能な需要、商人現金と取扱容量を同時測定する参考。 |

ゲームの追加候補2件は正式な個人NPC生産消費取引ゲーム5件の達成数に自動加算しない。EconSimについてWikiの直接取得に失敗したため、READMEで確認できる範囲のみ記録。RimWorld本体の挙動への外挿は行わない。

## 適用・反証案

- 備蓄の大きさが危機頻度を変える反例：H1では種籾、季節内在庫、翌年繰越、輸送を別因子。
- 保存則を満たす富集中：D1では個人・所有者別の現金/資産/所得を区別し、総現金や家計合計だけで判定しない。
- ランダム配分が常に有益とは限らない：B1の旧実測固定対照で一部標本の最少充足率が悪化。実市場の取引制度・総量・最低充足を対照。
- 乱数の統計的性質と比較実験の識別は別。R1では意味的なキーと外生条件を固定し、内生的な判断・状態の相違を許容。
- モデル間/史料との比較は機序・尺度・時代の一致を確認し、単一校正値を合格条件にしない。

本文未確認部分の精読、ゲームのコード実測、独立レビュー、既存全台帳の受入判定は未完了。#184はopenのまま、モデル実装/正式評価/閾値を変更しない。
