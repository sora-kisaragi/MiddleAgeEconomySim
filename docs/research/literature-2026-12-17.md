# 一次資料・反例の追補（2026-12-17）

#184 / #188。12/5〜16の12台帳を取得しDOI・資料名を照合。新規査読誌掲載候補6件、会議論文2件、再現研究資料1件、既出ゲームSAELIG追補。既出Lee et al. (1997)は新規数に含めない。独立エージェントなし、分野別探索。以下は発行元HTMLの抄録、著者データページ、公式報告の記載範囲を確認したものであり、本文の全頁精読は未実施。該当紙面未照合の箇所は抄録と明記する。

|分野・資料|書誌・確認箇所|対象条件・確認結果|反例・限界・B0への適用|
|---|---|---|---|
|農業・備蓄 A|Jordan Claridge, John Langdon (2011), Storage in medieval England: the evidence from purveyance accounts, 1295–1349, Economic History Review 64(4), pp.1242–1265, [DOI](https://doi.org/10.1111/j.1468-0289.2010.00564.x), 発行元抄録|97共同体、315件の主に都市部の農産物備蓄記録。大規模荘園倉庫とは違い、小規模かつ家庭備蓄との区別が困難な設備が見られた。商業化と食料危機への脆弱性の関連は著者の可能性の指摘。|備蓄=大規模中央倉庫という前提は不適切。都市部、徴発・調達史料の選択性に注意。村全体の備蓄量・減耗率・因果効果は抄録から得られない。季節性、家庭/企業/政府在庫を別に評価する。|
|農業・飢饉 B|Bruce M. S. Campbell, Cormac Ó Gráda (2011), Harvest Shortfalls, Grain Prices, and Famines in Preindustrial England, Journal of Economic History 71(4), pp.859–886, [DOI](https://doi.org/10.1017/S0022050711002178), 発行元抄録|1268–1480年、1750–1850年の穀物収量と価格系列。大規模凶作は多くの食料危機に伴い、特に深刻な飢饉では連続凶作が重要。1800年頃までに収量変動・価格感応度低下。係数は未確認。|日次生産能力を一回半減するだけでは複数年の作柄、備蓄、回復の歴史的表現は不十分。連続ショックは研究候補。イングランドの特定年代の観測であり現行閉鎖村への直接校正不可。|
|貨幣・所得 C|Gregory Clark (2007、online 2006), The long march of history: Farm wages, population, and economic growth, England 1209–1869, Economic History Review 60(1), pp.97–135, [DOI](https://doi.org/10.1111/j.1468-0289.2006.00358.x), [学会抄録](https://ehs.org.uk/article/the-long-march-of-history-farm-wages-population-and-economic-growth-england-1209-18691/), [著者データ](https://faculty.econ.ucdavis.edu/faculty/gclark/data.html)|1209–1869年の名目日給、実質日給、農業労働限界生産性の推定系列。著者は1300年頃人口約600万の推計と整合し、1250–1600年の効率は停滞と解釈。|史料は年/数年単位の系列、名目賃金と生活費の対応を評価できるが、日給は年間就労時間・扶養・現物所得とは異なる。B0の貨幣単位/日給を史実通貨へ換算する係数ではない。データファイルの再集計未実施。|
|貨幣・所得 D|Gregory Clark, Joseph Cummins, Brock Smith (2012), Malthus, Wages, and Preindustrial Growth, Journal of Economic History 72(2), pp.364–392, [DOI](https://doi.org/10.1017/S002205071200006X), 発行元抄録|遺産検認の職業記録から1560–1579年および1653–1660年の農業就労比率を約60%と推定。日給が生活水準を反映するという著者の主張。対立説（早期の日給は生活水準を過大評価する）も明示。|歴史指標の選択で結論が変わる。就労比率を現行村の職業分布へ強制しない。前記Cと同じ著者を含み、独立レビューに数えない。本文の識別戦略・推定誤差未確認。|
|市場・価格 E|Robert L. Bray, Yuliang Yao, Yongrui Duan, Jiazhen Huo (2019), Ration Gaming and the Bullwhip Effect, Operations Research 67(2), pp.453–467, [DOI](https://doi.org/10.1287/opre.2018.1774), 発行元抄録|単一供給者、73店舗、3251商品、1370日を対象とする動学的離散選択モデルの構造推定。希少化を見越した店舗の在庫確保行動が発注変動の指標を6〜19%増幅したと報告。|情報共有や予約を追加しても過大発注、買占め、供給者別偏りが発生し得る。現代店舗の構造推定でありB0の閉鎖村や同比率に一般化しない。U3で過大申告・取消・局所在庫を測る。|
|市場・価格 F|Rachel Croson, Karen Donohue (2006), Behavioral Causes of the Bullwhip Effect and the Observed Value of Inventory Information, Management Science 52(3), pp.323–336, [DOI](https://doi.org/10.1287/mnsc.1050.0436), 発行元抄録・[大学書誌](https://experts.umn.edu/en/publications/behavioral-causes-of-the-bullwhip-effect-and-the-observed-value-o/)|情報遅延・確率需要の直列供給網を用いた2つの人間参加者実験。通常の変動要因を除いても上流増幅が残り、在庫情報の共有でも消失しなかった。供給途中の数量を過小評価する判断が一因。効果量は本文未確認。|情報改善は必要条件でも十分条件とは限らない。NPCの認知ルールと情報境界を別因子にする。人間の実験をC++ルールの正しさの証明にしない。|

## 再現研究の失敗・限界（Fの補足）
[Management Science Replication Project: Croson & Donohue (2006)](https://msreplication.utdallas.edu/croson-donohue-2006/) は動的在庫情報共有が発注振動を減らすという仮説3を対象とし、結果をPartial Replicationと公表。目標標本数は1サイト254人、大学生。報告PDFは本日の接続では取得できず、実参加者数・効果量・個別統計検定は未確認。完全な失敗・完全な再現のいずれとも断定しない。一次実験と再現性の証拠を別記録する。

## ABM検証・会議論文（査読誌件数には含めない）
- Sarah Wolf, Steffen Fürst, Sophie Knell, Wiebke Lass, Daniel Lincke, Antoine Mandel, Jonas Teitge, Carlo Jaeger (2012), Two Modes of Scheduling in a Simple Economic Agent-Based Model, SIMULTECH, pp.303–308, [DOI](https://doi.org/10.5220/0004032203030308), [発行元抄録](https://www.scitepress.org/PublishedPapers/2012/40322/)。取引・生産企業の簡略モデルで全主体が工程ごとに進む方式と主体ごとに複数工程を進める方式を比較する研究。定量表未確認、work in progress。順序そのものをモデルの制度変数として扱うA1に関連。乱数を単に入れれば公平と断定しない。
- Wen Jun Tan, Philipp Andelfinger, David Eckhoff, Wentong Cai, Alois Knoll (2021), Causality and Consistency of State Update Schemes in Synchronous Agent-based Simulations, ACM SIGSIM-PADS, 12 pp., [DOI](https://doi.org/10.1145/3437959.3459262), [大学書誌・抄録](https://portal.fis.tum.de/en/publications/causality-and-consistency-of-state-update-schemes-in-synchronous-/) の検索表示。2事例で実行方式と整合性・計算性能を比較、直列の依存関係順が有効な一方、並列では時間/メモリのトレードオフがある。実測量と紙面位置未確認。同期モデルを対象とするため逐次市場の適否は別問題。取引の確定時刻と予測の観測時刻を明示し、A1/F8で検査。同期化を推奨する根拠としない。

## ゲーム経済（既存SAELIGの追補）
[開発元Wiki Market](https://www.saeliggame.com/wiki/market) と [開発ログ](https://www.saeliggame.com/development/log) を再確認。公式の説明では市場の商品はキャラクターによる生産、供給量に応じた価格、AIの商機探索を結び付ける。2026-12-04テスト版向けの既出需要履歴（成立と欠品、代替食品）に加え、同日Wider Price Swingsオプションは基準価格の0.5〜3倍を許すが既定OFFで通常設定を前提にバランスされている。2026-12-11テスト更新では病気の人物の生産取消を可能にした。12/12更新は牧畜労働者の経路確認修正。開発ログ冒頭の説明ではテストブランチへの更新であり、安定版・実プレイ・公開コード検証と区別。価格幅を広げるだけで欠食や生産停止が改善するという証拠ではない。疾病・経路の外生制約と計画・実績差、価格感応度を独立因子として設計する。個別のNPC家計帳簿や失敗率は非公開・未検証。

## 統合
既出Lee/Padmanabhan/Whang (1997, [DOI](https://doi.org/10.1287/mnsc.43.4.546)) は過去12/9台帳にあるため重複加算しない。新資料は原本で確認した農家106の販売集中と計画縮小に関連するが、順序介入・制度の因果効果を実証したものではない。論文の主張、観測データ、研究上の仮説、未確定値を区別した。全文精読・論文間比較・独立レビューは残る。ゲームは既存事例の補足で新作品件数を増やさない。
