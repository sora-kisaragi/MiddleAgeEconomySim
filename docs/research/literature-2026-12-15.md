# 5分野の研究資料・反例追補（2026-12-15）
#184 / #188。12/5～14の10台帳でDOI・作品重複を照合。新規論文候補4件、既存論文追補1件、既存プレプリント追補1件、ゲーム資料追補・補助事例各1件。既存作品を新作として重複計上しない。独立エージェントなし、分野別探索。以下の確認範囲を超えて全文精読・実装検証済みとはしない。

## 生存・農業
- R. Kyle Bocinsky, Timothy A. Kohler (2014), A 2,000-year reconstruction of the rain-fed maize agricultural niche in the US Southwest, Nature Communications 5:5618. DOI https://doi.org/10.1038/ncomms6618 。出版社HTML Abstract、Niche reconstruction、Supplementary Movie 1説明を確認。紙面の該当ページ未確認。
- 条件: 樹木年輪による米国南西部2地域、AD1–2000の降水・積算温度復元。天水トウモロコシ栽培可能域の境界は水年降水30cm、成長期1800華氏GDD。結果: 栽培可能域の大きさ・安定性の時空間変動を報告、移住との関係を解釈。変動幅の定量再集計は未実施。
- 限界: 栽培適地の推定であり個別品種の実収量・欠食・所得ではない。中世欧州小麦への数値転用不可。B0の日次生産不足を気候・季節・能力・計画のどれかと混同しない。農業能力ショックと需要縮小の独立実験候補。

## 貨幣・所得
- 既存12/5: Stanislao Gualdi, Marco Tarzia, Francesco Zamponi, Jean-Philippe Bouchaud (2015), Tipping points in macroeconomic agent-based models, JEDC 50, pp.29–61, DOI https://doi.org/10.1016/j.jedc.2014.08.003 。大学リポジトリ https://iris.uniroma1.it/handle/11573/1693849 のAbstractを再確認。Mark Iと簡略モデル、企業採用・解雇率の非対称性が低失業/高失業の相転移を生む。個別パラメータ・境界数値・本文該当ページ未確認。
- 反例の意味: 賃金・所得悪化を単一の固定係数の失敗とみなさず、採用解雇と消費・利益・価格の連鎖を検証する。現代マクロの雇用制度を閉鎖村にそのまま転用できない。既出文献のため新規数に含めない。

## 市場・価格・供給網
- Hiroyasu Inoue, Yasuyuki Todo (2019), Propagation of negative shocks across nation-wide firm networks, PLOS ONE 14(3):e0213648, DOI https://doi.org/10.1371/journal.pone.0213648 。HTML Data、Single-firm damages、Fig 7、Conclusionを確認。紙面ページ未確認。2011年TSR、1,109,549企業・5,106,081取引関係、単一企業完全停止・回復なしで7,332企業抽出。86.6%は年間付加価値損失率10^-5未満、9.7%は10%超。全企業を実験したわけではない。同一初期損害総量でも伝播が異なる。供給先代替制限の悪化を報告。限界: 取引額推定・在庫係数未検証・価格均衡なし・固定ネットワーク・回復なし。B0の後順製パン減産に直接外挿せず、上流制約・配分・代替を独立観測する。
- 関連候補（別論文だが独立証拠として加算しない）同著者 (2019), Firm-level propagation of shocks through supply-chain networks, Nature Sustainability 2,841–847, DOI https://doi.org/10.1038/s41893-019-0351-x 。抄録確認のみ、東日本大震災の実取引網で直接・間接影響を扱う。詳細数値と該当ページ未精読。
- J. Doyne Farmer, Paolo Patelli, Ilija I. Zovko (2005), The predictive power of zero intelligence in financial markets, PNAS 102(6),2254–2259, DOI https://doi.org/10.1073/pnas.0409157102 。論文抄録（p.2254に対応、CiNii https://cir.nii.ac.jp/crid/1364233270791598080 と https://pubmed.ncbi.nlm.nih.gov/15687505/ の書誌）と著者プレプリント抄録 https://arxiv.org/abs/cond-mat/0309233 を確認。ロンドン証券取引所11銘柄、連続ダブルオークションでランダム注文、自由パラメータ1。スプレッドの銘柄間分散96%、価格拡散率の分散76%を説明。反例: 複雑な主体知能が常に必須とは限らず制度の制約が支配的な場合がある。限界: 金融板市場の統計量であって食料市場・効用・購買力・生産・福祉は検証しない。全文アクセス制約あり、本文精読未了。B0は情報観測と注文・配分制度を切り分け、主体規則だけ複雑化しない。

## ゲーム経済
- Victoria 3、既出作品。Paradox公式 Dev Diary #59 AI (2022) https://www.paradoxinteractive.com/games/victoria-3/news/victoria-3-dev-diary-59-ai の経済AI/Spending Variables節を確認。建設中・雇用中建物が将来発生させる買い/売り注文を予測。工具不足への投資を重複計画しない例、タバコ供給増の価格低下と酒類からの需要代替例。公式開発説明であり公開実装や実測ではない。国単位AI・集計POPでB0の個人NPCとは粒度が異なる。定量的な改善率なし。B0では未来の計画と確定注文・在庫を区別する仮説に利用。
- Widelands（補助事例、主要な貨幣経済ゲーム件数に含めない）。公開コード https://github.com/widelands/widelands/blob/master/src/economy/economy.cc の find_best_supply, RequestSupplyPair, process_requests, balance_requestsupply。経路探索不能・供給消失・優先度ゼロの扱いと、同優先度のpairid明示tie-breakerで環境依存同期ずれを防ぐ説明を確認。master参照のためcommit固定未実施、動作実測なし。物流割当・処理順序の補助比較で、個人貨幣消費・価格形成を実証した事例ではない。

## ABM検証
- Benjamin Antunes, Hanae Havion, Étienne Delay, Clément Foucher, David R. C. Hill, Claude Mazel, Paul-Antoine Bisgambiglia, Arthur Scriban, Oleksandr Zaitsev, Raphaël Duboz (2026-10-09), Replicability of agent-based simulations: a case study with a SEIRS epidemiological model, Complex & Intelligent Systems, DOI https://doi.org/10.1007/s40747-026-02546-3 。出版社HTMLの査読受理早期版Abstract、ページ未確定。共通ODD仕様・7プラットフォーム/言語（C++, Julia, Python, NetLogo, GAMA, Cormas, PythonPDEVS）、各30反復。実装間変動は実装内乱数変動の約7.6倍。日数丸めと厳密不等号の2箇所の仕様不足をablationで特定。実装者と環境の寄与は交絡、疫学モデルの結果でB0の効果量には転用不可。全文・付属コードは未精読。B0の整数バッチ丸め・調達順・比較時点・取消/拒否を明文化して独立実装比較を設計する。
- 既出12/13プレプリント: Vince Buffalo, Carl A. B. Pearson, Daniel Klein (2026), Realizing Common Random Numbers: Event-Keyed Hashing for Causally Valid Stochastic Models, https://arxiv.org/abs/2603.11084 。抄録確認。未査読、DOI確認なし。処理経路変更で同じseedでも同じ乱数が別事象へ割り当てられる。数値効果量未確認。順序対照の乱数分離・イベント識別子を先に定義する。新規件数に含めない。

## 今回の判断
45件の上流計画不整合は実測、経済制度変更で改善するという仮説は未実測。資料の量を優先せず、適用可能な機序、反例、歴史・規模・計測の差を記録。引用は資料の内容を要約したもので、論文の全文精読やゲームプレイ検証を主張しない。既存台帳を残す。
