# 追加文献・失敗事例台帳（2026-12-06 JST）
初回台帳 literature-2026-12-05.md の続編。分野別探索（独立エージェントの利用手段なし）。今回の中心は旧B0の原本分析。抄録、本文の該当節、公式資料を区別し、本文未確認の数値は空欄とする。書誌ページ範囲は実際の精読範囲とは別。以下の研究値はB0に直接校正しない。

| ID | 書誌・出典 | 閲覧範囲・条件・観測結果 | 限界・B0への適用 |
|---|---|---|---|
| L09 | Jolexa, A. & Felizardob, M.A. (2026), Does home food production insure against food price shocks? Evidence from matched subsistence and market households in the Philippines, Cogent Economics & Finance, article 2690752, [DOI/本文](https://doi.org/10.1080/23322039.2026.2690752) | 抄録・§1.2,2.7,4.3–4.4を確認。2018–2023家計調査を傾向スコアでマッチング。食料支出の価格弾力性は市場依存世帯−0.36、自給世帯+0.05（後者有意でない）。20%価格ショックの支出変化−6.4%/+0.9%と報告 | 回転横断調査で同一世帯の追跡ではない。支出の弾力性は摂取量や栄養量でない。B0の市場依存と自家消費を分ける将来比較。自給を無条件に導入しない |
| L10 | Pichler, A. & Farmer, J.D. (2022, online 2021), Simultaneous supply and demand constraints in input–output networks: the case of Covid-19 in Germany, Italy, and Spain, Economic Systems Research 34(3), 273–293, [DOI](https://doi.org/10.1080/09535314.2021.1926934), [再現コード/データ](https://doi.org/10.5281/zenodo.4326815) | 出版社・著者機関抄録。供給と需要に同時制約を置いたモデル、配分規則によりボトルネックと経済損失が異なる。最善の配分でも波及で損失を増幅。定量効果/本文図表は未確認 | 静的な産業集約モデル。B0では工房/小売/家計の供給制約を個別に観測し、有限在庫の配分規則と総量を別因子にする |
| L11 | Pichler, Pangallo, del Rio-Chanona, Lafond & Farmer (2022), Forecasting the propagation of pandemic shocks with a dynamic input-output model, JEDC, article 104527, [DOI](https://doi.org/10.1016/j.jedc.2022.104527) | 出版社抄録。2020年英国の供給・需要ショックを動的産業モデルで予測。投入の必須度と在庫仮定がショック伝播に重要。予測誤差の数値は未確認 | 日次の個人欠食は扱わない。パン、小麦、道具を同じ在庫調整係数で扱わず、実際の必須投入不足と売上減を分離する。L10とは別研究 |
| L12 | Dosi, Fagiolo, Napoletano & Roventini (2013), Income distribution, credit and fiscal policies in an agent-based Keynesian model, JEDC 37(8), 1598–1625, [DOI](https://doi.org/10.1016/j.jedc.2012.11.008), [書誌](https://ideas.repec.org/a/eee/dyncon/v37y2013i8p1598-1625.html) | 抄録。信用を持つ異質企業・家計のABM、所得配分の不均衡が大きい場合は失業・危機確率・変動が大きいと報告。係数別数値は未確認 | 現代の銀行信用・賃金と利益の機能的配分。B0の個人分布と同一ではない。事業所有者/非所有者を区別して現金・反復所得を測る |
| L13 | Dosi, Fagiolo, Napoletano, Roventini & Treibich (2015), Fiscal and monetary policies in complex evolving economies, JEDC 52, 166–189, [DOI](https://doi.org/10.1016/j.jedc.2014.11.014), [査読区分/抄録](https://cris.maastrichtuniversity.nl/en/publications/fiscal-and-monetary-policies-in-complex-evolving-economies-2/) | 抄録。銀行危機・景気後退の下で財政ルールを比較。規律重視ルールが景気を縮小させ財政改善にも失敗する場合、所得格差との交互作用を報告。定量効果は未確認 | 通貨・中央銀行を含む現代モデル。固定現金の村で赤字を正当化しない。税率変更による課税標準と労働需要の縮小を検証する |
| L14 | Hommes, C.H. (1994), Dynamics of the cobweb model with adaptive expectations and non-linear supply and demand, JEBO 24(3),315–335, [DOI](https://doi.org/10.1016/0167-2681(94)90039-6), [著者機関抄録](https://dare.uva.nl/id/af381b7e-55e2-48e6-ad2e-66381b2fee05) | 抄録。単調な非線形需給曲線でも適応期待を導入すると価格振幅が小さくなりながら周期軌道が不安定・カオス化し得る。臨界値未確認 | 理論モデルでB0の価格を予測するものではない。価格の静穏だけを安定性とみなさず、発注/生産/在庫の数量を時系列比較 |
| L15 | Sonnemans, Hommes, Tuinstra & van de Velden (2004), The instability of a heterogeneous cobweb economy: a strategy experiment on expectation formation, JEBO 54(4),453–481, [書誌/抄録](https://ideas.repec.org/a/eee/jeborg/v54y2004i4p453-481.html) | 抄録。4ラウンド、各市場20期間の予測戦略実験、被験者が過去結果から戦略を修正。安定/不安定な組合せを分析する設計を確認。具体的な失敗頻度・DOI未確認 | 人間被験者の価格予測で物理在庫は別。B0の予測戦略を比較する実験設計候補。失敗数の台帳には未算入 |
| L16 | Axtell, R.L. (2000), Effects of Interaction Topology and Activation Regime in Several Multi-Agent Systems, [Brookings working paper No.12 抄録](https://www.brookings.edu/articles/effects-of-interaction-topology-and-activation-regime-in-several-multi-agent-systems/), [会議録DOI候補](https://doi.org/10.1007/3-540-44561-7_3) | 抄録。退職・企業形成等、全員1回/期と平均1回の確率的起動を比較。一部で集計差が有意。効果量未確認 | B0では毎日全員の生活を計算する契約を維持。起動回数そのものを変えるのでなく購入順のみを比較する。会議録査読区分未確認のため別枠 |

追加8資料（査読誌掲載7件、会議/working paper 1件）。初回8資料と合わせ16文献候補。初回会議録1件と今回会議/working paper 1件を除く査読誌候補14件。初回の査読区分およびDOI確認の残件あり。文献台帳の15件査読条件を完了扱いしない。

## ゲーム公式資料
| ID | 作品・一次資料 | 確認した仕組み・改善 | B0への適用限界 |
|---|---|---|---|
| G04補足 | X4: Foundations, Egosoft公式 [9.00 Empire Update (2026-06-10)](https://www.youtube.com/watch?v=3kP3Bv9Dl4w) の説明文 | 供給不足を緩和する代替投入材Allographyneの生産・NPC派閥の専用設備。Nividiumという原料を要する。前回コミュニティ資料の在庫依存価格・自動交易と区別 | 公式資料は代替投入の説明であり価格アルゴリズム未公開。魔法的な代替材をB0に移植しない。代替可能性と保存則を明示 |
| G06 | Distant Worlds 2, Slitherine公式 [Dev Diary #6 (2021-11-04)](https://www6.slitherine.com/news/distant-worlds-2-dev-diary-6), [Mercantile Update (2025-12-09)](https://www6.slitherine.com/news/mercantile-update-is-out-now) | 国家と自律民間経済を分け、民間が採掘・輸送・費用・収益を持つ。資源供給→人口/発展→税収、資金不足→研究・人口成長の縮小。開発日誌は資金喪失時に研究出力が概ね半減と説明。更新は資源・交易経済の改修を含む | 集約惑星モデルで住民別価格反応は未確認。公式資料で価格決定詳細が不明なので完全一致事例と数えない |
| G07 | Songs of Syx, 開発者公式 [V71 release](https://store.steampowered.com/news/app/1162750/view/529882384083977658) | 関税を商品価格の割合で双方向に適用し単位物流費を導入。貿易上限廃止とAI余剰品の販売抑制、地域価格の利益への反映。穀物輸入と製パンの採算を改める | 都市集約・AI派閥交易。住民個別の賃金・小売購入との連動は未確認。関税/物流コストと価格制約を切り分ける参考 |

ゲーム候補は前回4＋新規2（X4は一次資料補足）。直接一致性の評価は継続し、公式資料があることと個人レベル価格・NPC相互連動の確認を区別する。

## 失敗・限界の追加（F12–F20）
- F12 L09 市場依存世帯の食料支出減少。観測と推定ショックであり栄養不足の直接実測ではない。
- F13 L10 配分規則と投入ボトルネックで損失増幅。ABM個人実験ではない。
- F14 L11 必須投入・在庫仮定への感応性。抄録段階で特定の失敗条件の数値未確認。
- F15 L12 不均等な所得配分で危機確率と失業上昇（モデル結果）。
- F16 L13 財政規律ルールで景気縮小と財政改善失敗（モデル結果）。
- F17 L14 価格振幅減少と周期の不安定化の併存（理論）。
- F18 L16 起動レジーム変更で結果が変化する事例（抄録）。
- F19 G06 財源喪失で研究・人口成長縮小（設計上の挙動、比較実測なし）。
- F20 G07 貿易制度改訂（開発者説明、旧版の定量的失敗頻度なし）。

F番号は調査論点の識別であり全てが失敗した試行ではない。失敗実験10件の受入判定は、原研究の個別条件と結果を全文/該当箇所で確認した後に行う。次はL10–L16の本文と図表の精読、より近い前近代の穀物市場・生存・税・備蓄資料の探索を進める。今日のB0の原本分析を優先し、未確認定量値は記載しなかった。
