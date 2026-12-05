# 文献台帳 2026-12-05 — B0の破綻メカニズム
対象 #184 / #78 / PR #183。初回の分野別探索。独立エージェント実行手段なし、相互レビュー未実施。本文の指定箇所または抄録を確認したものを区別する。DOI未確認は推測で補完しない。数値は原研究の条件に固有であり、村版の設定値として直接移植しない。

| ID | 領域・書誌・一次資料 | 閲覧範囲・条件・観測された結果 | 限界・B0への適用 |
|---|---|---|---|
| L01 | 生存: Sen, A. (1981), Ingredients of Famine Analysis: Availability and Entitlements, QJE 96(3), 433–464, [DOI](https://doi.org/10.2307/1882681) | 出版社抄録。ベンガル1943、Wollo 1973、バングラデシュ1974を食料取得権で分析。総供給の減少がなくても飢饉が生じうる。事例別数値は本文未確認 | B0の供給不足と買えない問題を分離する。歴史事例はB0の因果を証明しない |
| L02 | 生存: Axtell et al. (2002), Population growth and collapse in a multiagent model of the Kayenta Anasazi in Long House Valley, PNAS 99 suppl.3, 7275–7279, [DOI](https://doi.org/10.1073/pnas.092080799), [本文](https://pmc.ncbi.nlm.nih.gov/articles/PMC128597/) | 抄録・表1/2確認。5人世帯、年160kg/人のトウモロコシ、最大1600kg貯蔵、潜在収量の64%使用。人口の増減と衰退を再現し、異質性が重要。 | 自給農業・年単位・特定地域。村の毎日2栄養単位や市場価格には転用不可。備蓄/純生産/需要の別計測を参考にする |
| L03 | 生存: Barceló & Del Castillo (CAA2017), When All Agents Die: Analyzing the “Failures” in an Agent-Based Model of Human Foraging, [DOI](https://doi.org/10.15496/publication-43216), [コード](https://www.comses.net/codebases/f16c9d1c-8c90-42dd-9ef4-d2f5980ac8a8/releases/1.0.0/) | 会議録の索引化された抄録のみ。11000超のパラメータ組合せで、初期人口と資源量の不均衡による消滅等を報告。個別条件・刊行年・頁・査読区分は未確定 | 狩猟採集と協力モデル。失敗ケースを捨てず条件空間で分類する方法を採る。査読論文数に未算入 |
| L04 | 貨幣・所得: Gualdi, Tarzia, Zamponi, Bouchaud (2015), Tipping points in macroeconomic agent-based models, JEDC 50, 29–61, [DOI](https://doi.org/10.1016/j.jedc.2014.08.003), [著者稿抄録](https://arxiv.org/abs/1307.5319) | 抄録。採用と解雇速度の非対称性で低失業から高失業への相転移。信用制約追加で内生危機と回復も観測。閾値数値は未確認 | 企業の雇用反応が異なるモデル。B0の労働枠・雇用機会・生産の相互作用に着目するが、同じ相転移とは断定しない |
| L05 | 市場: Gode & Sunder (1993), Allocative Efficiency of Markets with Zero-Intelligence Traders, JPE 101(1), 119–137, [DOI](https://doi.org/10.1086/261868) | 出版社抄録。ランダム注文の二重オークションで、原価未満の売り・評価額超の買いを禁止すると配分効率が100%近くになった | 二重オークションの余剰効率と生活充足は別。LLM導入前に予算・取引制度・配給順序を検証する |
| L06 | ゲーム経済: Doran & Parberry (2012), Emergent Economies for Role Playing Games, IJIGS 7(3), 35–48, [著者公開版](https://ianparberry.com/pubs/econ.pdf) | pp.35,37–41,46 の該当箇所（画像確認 pp.35,41,46）。5年の取引、価格信念更新・需給・職業置換。ランダムルール約15億件のうち約270万件（著者記載0.19%）が価格等のフィルタに合格。通貨10^-9の微小追加で破産の有無が変わり、500ラウンド後の一部価格が約20%変動 | フィルタは著者が選んだゲーム向け基準で、B0成功率と比較不可。破産者を新主体で置換するため個人生活を保証しない。整数会計を維持し、在庫/注文拒否を価格判断に使う方法のみ検討。DOI未確認 |
| L07 | ABM: Borgonovo, Pangallo, Rivkin, Rizzo, Siggelkow (2022), Sensitivity analysis of agent-based models: a new protocol, CMOT 28, 52–94, [DOI/本文](https://doi.org/10.1007/s10588-021-09358-5) | 抄録・§4.4・§6.1.4–5。数値パラメータとカテゴリ的な手続・仮定の交互作用を要因計画で評価。Garbage Can Modelで例示。効果量の詳細未確認 | 価格・労働枠だけでなく順序などを独立因子として扱う。正式seedを探索に使わず校正seedで比較 |
| L08 | 貨幣: Drăgulescu & Yakovenko (2000), Statistical mechanics of money, EPJB 17, 723–729, [著者稿抄録](https://arxiv.org/abs/cond-mat/0001432) | 抄録のみ。保存される貨幣の単純交換で指数分布、時間反転対称性を破るモデルでは成立しない。負債も検討 | 保存則成立と均等な購買力は別。B0の所得/現金分布を測定するが指数分布を目標にしない。DOI・本文定量値未確認 |

## ゲーム事例（公式/公開資料と推測を分ける）
| ID | 作品・資料 | 確認した設計・過去の問題 | 適用・限界 |
|---|---|---|---|
| G01 | Bannerlord, TaleWorlds 2019-04-25 [開発ブログ](https://www.taleworlds.com/en/Games/Bannerlord/Blog/107) | 旧方式は在庫の一定割合を消費し、希少性に不自然に反応。新方式は都市予算を商品カテゴリに配分し、市場で購入、食料・道具を備蓄・生産力に反映。供給量と需要が価格へ作用 | 物理在庫・予算・欲求を分離する点を参考。都市集約モデルであり個々のNPC生活の検証ではない |
| G02 | Victoria 3, Paradox [Dev Diary #59 AI](https://www.paradoxinteractive.com/games/victoria-3/news/victoria-3-dev-diary-59-ai), [#131 飢饉](https://store.steampowered.com/news/posts/?enddate=1728568922&feed=steam_community_announcements), [#78 1.2 changelog](https://www.paradoxinteractive.com/games/victoria-3/news/dev-diary-78-update-1-2-changelog) | AIは生産拡張の価格/利益への影響を推定。旧1.8以前は食料が実際に欠品せず+75%価格上限で止まる、生活水準による飢餓判定という問題を開発者が説明。1.2では貿易利益計算の市場価格基準化 | 価格だけで欠食を代理しない。実際の必要量/購入/摂取を使う。Pop集約と物理在庫の仕様差があり同一実装ではない。最新仕様の調査ではない |
| G03 | SAELIG, [開発元Wiki Market](https://www.saeliggame.com/wiki/market), [開発ログ](https://www.saeliggame.com/development/log) | 市場に出る品物はキャラクターが生産、供給に応じた価格とAIの商機探索を説明。開発ログは未成立需要を市場の基準在庫へ反映、代替食を購入、保存後の価格遷移を維持する変更を記載（当該変更日未確認） | 欠品時の潜在需要記録を優先調査。アルゴリズム・効果の定量値・実機未確認 |
| G04 | X4 Foundations, [Egosoftホストのコミュニティマニュアル](https://wiki.egosoft.com/X4%20Foundations%20Wiki/Manual%20and%20Guides/X4%3A%20Foundations%20Manual/Trading%20And%20Mining/) | ステーション在庫依存の価格、NPC商人、買/売注文と自動交易。開発者一次資料ではなくコミュニティ記述 | 物流不足・出品不足・取引利益を分離する候補。公式一次資料の件数には未算入 |
| G05（除外） | Eco [公式ホストWiki Economy](https://wiki.play.eco/en/Economy) | プレイヤー主体の経済 | NPC自律性の要件を満たさないため参考外（会計UIの別目的なら候補） |

## 失敗事例台帳（観測結果・理論・設計欠陥を区別）
F01 L01 供給量が十分でも取得権喪失で飢餓（実証研究の主張、個別数値未確認）。
F02 L02 生産環境・世帯属性のもとで人口衰退（モデルと観測の比較）。
F03 L03 資源に対し初期人口過小/過大で全滅（抄録）。
F04 L04 雇用反応非対称の失業急増（ABM）。
F05 L04 信用制約と内生危機（別拡張、ABM）。
F06 L06 ランダム生産ルールの大多数が価格フィルタ不通過（ゲームモデル）。
F07 L06 浮動小数点の微小差から破産・価格差（ゲームモデル）。
F08 G01 在庫割合消費の非現実性（開発者の設計反省）。
F09 G02 価格上限で食料不足を表現できない（開発者の設計反省）。
F10 G02 生活水準のみの飢餓代理指標（設計反省、詳細本文の精読は次回）。
F11 G03 未成立需要を捉えない基準在庫・保存後の価格遷移（開発ログ、詳細次回）。
上記11項目は独立した論文11本ではない。実測試行の失敗はF02–F07のうち条件詳細確認済みのものに限る。初期目標15査読論文・5公式ゲーム事例・10失敗事例は未完了。次回は追加一次資料（生産ネットワーク、財政・税、食料危機、順序・乱数）と未読本文を優先する。
