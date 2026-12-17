# 5分野の文献・反例追補（2026-12-16）
#184 / #188。12/5〜15の11台帳を取得しDOI・作品名照合。以下の4論文DOIは既存台帳に一致なし（表記揺れの完全排除は未確認）。X4は既出、補足のみ。独立エージェントなし。分野別探索、全文精読を主張しない。

## 生存・農業
Aminou Arouna, Jeffrey D. Michler, Jourdain C. Lokossou (2021), Contract farming and rural transformation: Evidence from a field experiment in Benin, Journal of Development Economics 151:102626, DOI https://doi.org/10.1016/j.jdeveco.2021.102626 。著者本文 https://pmc.ncbi.nlm.nih.gov/articles/PMC8214072/ のIntroduction、§2.3–2.4、§5.1 Table 5、§7と頑健性検討を確認（紙面ページ番号未確認）。ベナン米農家の無作為割付、契約なし/固定価格契約/指導追加/投入財信用追加。全契約群の対照比で作付面積+23%、収量+29%（473kg/ha）、所得+52%（一人140ドル）。反例: 高機能な契約の追加効果は収量・所得で有意差なし、HFIASの改善は多重検定等に頑健でない。統計的非有意は同等性の証明ではない。全契約に価格以外の共通条項、自報値・現代農業の制約、B0固定卸売価格との違い。契約の複雑化や価格固定だけで改善を保証しない。U3で数量・期限・価格・履行制約を分離。

## 貨幣・所得
Domenico Delli Gatti, Elisa Grugni (2022; online 2021-08-17), Breaking bad: supply chain disruptions in a streamlined agent-based model, European Journal of Finance 28(13–15):1446–1473. DOI https://doi.org/10.1080/1351847X.2021.1963300 。出版社書誌・著者所属大学の抄録 https://publicatt.unicatt.it/handle/10807/206196 およびCESifo WP9029 (2021) 抄録確認。生産網と銀行信用網、全上流停止と一部地域停止を比較。一部停止では供給先変更が可能となり相対的に不況が緩和し回復が早い。全上流停止では金融経路の増幅を報告。数値効果量、本文の該当ページ、校正条件未確認。B0は銀行ネットワーク・地域が異なり効果量転用不可。代替供給先が同時制約を受ける反例と調達予算を観測する。

## 市場・価格
Gérard P. Cachon, Martin A. Lariviere (1999), Capacity Choice and Allocation: Strategic Behavior and Supply Chain Performance, Management Science 45(8):1091–1108, DOI https://doi.org/10.1287/mnsc.45.8.1091 。出版社抄録・書誌確認。単一能力制約供給者、複数小売、私的な最適在庫情報、公開配分規則の理論モデル。一部の配分規則では過大注文が最適反応となる。正直な申告を誘導する制度でも小売全体利潤を最大化できず、切替で供給網利益が下がり得る。定理の詳細条件・数値例・該当本文ページ未確認。B0への直接効果量なし。比例配分や予約制度で申告数量をそのまま潜在需要と見なさず、過大申告・取消・未履行を対照化。

## ゲーム経済（既存X4追補）
Egosoft公式ドメインのX Community Wiki、Station Building And Management（更新日/対象版未確認）https://wiki.egosoft.com/X4%20Foundations%20Wiki/Manual%20and%20Guides/X4%3A%20Foundations%20Manual/Station%20Building%20And%20Management/ 。Automatic amount / Automatic pricing、Production Module Boxes、Workforce節。既定の自動売買価格では在庫が少ないと価格が高くなる。Energy Cells例10～22Cr、原料不足で製造停止、労働者は食料を消費する。公式ドメイン掲載のコミュニティマニュアル記載であり、開発者本人の説明と区別する。NPC個人所得・内部実装・実測挙動未確認。U1の供給見込み、在庫と価格の比較候補。手動価格と自動価格を選択できることは制度比較の参考だが、B0の価格上限下限や資金分布の適合は未確定。

## ABM検証
Volker Grimm et al. (2006), A standard protocol for describing individual-based and agent-based models, Ecological Modelling 198(1–2):115–126, DOI https://doi.org/10.1016/j.ecolmodel.2006.04.023 。著者所属USGSの抄録・書誌 https://pubs.usgs.gov/publication/70161470 。28名のモデル研究者がODD記述法を提案・検討、7要素（プロセス概要・スケジューリングを含む）、オンライン付録19例。失敗率を測った研究ではない。本文該当ページ・個々の実験条件未確認。U0〜U3で処理時刻、参照状態、決定順、同順位処理、乱数と入力を明文化。仕様記述は再現性の必要条件の一つであり妥当性証明ではない。

## 判断
追加文献4件候補の確認範囲と限界を記録。上流計画の参照情報・整数バッチ配分の反例は別の研究成果物を参照。予約・比例配分を万能策としない。原本の再実行、独立レビュー、全文精読、歴史上の契約制度の直接検証は未了。
