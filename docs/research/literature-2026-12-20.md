# 先行研究台帳 2026-12-20（#184）

12/05–19 の15台帳を再取得し DOI・著者・タイトルを照合。新規候補は査読誌5論文、ゲーム1作品の公式開発記事2件（件数は精読済み件数ではない）。既出 Doran & Parberry (2012) は再発見したが加算しない。今回は分野別探索、独立エージェントは利用不可。確認できた範囲と未確認を区別する。論文ページは掲載範囲と確認箇所を分離。全文精読は行っていない。

|分野・書誌|確認箇所、条件、結果|反例・限界と本モデルへの示唆|
|---|---|---|
|生存・農業：Élodie Maître d'Hôtel, Tristan Le Cotty (2018; online 2017), Why does on-farm storage fail to mitigate price volatility?, Agricultural Economics 49(1), 71–82. [DOI](https://doi.org/10.1111/agec.12396)|出版社抄録。ブルキナファソの2005–2012年のトウモロコシ価格と家計備蓄を結合した動的パネル。資金制約・価格期待の異質性があると備蓄が価格変動を抑えない場合。端境期の予期せぬ価格下落と繰越、繰越と次の収穫後の予期せぬ下落頻度の関連。係数・本文該当ページ未確認。|備蓄を増やせば安定するという単調仮説の反例。B0の家計/生産者/商人資金、季節別在庫、売買可否を区別。現代の実証結果であり中世の直接的校正値ではない。|
|生存・農業／市場：Stef Espeel (2024; online 2023), Driven by crises: Price integration on the grain market in late medieval Flanders, Economic History Review 77(3), 849–872. [DOI](https://doi.org/10.1111/ehr.13301)|出版社抄録。14世紀初頭以降のフランドル諸都市穀物価格系列、14世紀中葉の連続ショック。危機で市場統合が進むが、長期危機では統合された市場全体の価格上昇が持続。定量係数・本文該当ページ・付録未確認。|取引範囲拡張が常に価格安定・欠食減少をもたらすとは限らない。B0は単一閉鎖村であり地域間物流・価格連動を直接再現しない。将来の独立シナリオ候補。|
|貨幣・所得：Giovanni Dosi, Marcelo C. Pereira, Andrea Roventini, Maria Enrica Virgillito (2017), When more flexibility yields more fragility: The microfoundations of Keynesian aggregate unemployment, Journal of Economic Dynamics and Control 81, 162–186. [DOI](https://doi.org/10.1016/j.jedc.2017.02.005)|[著者所属機関の抄録](https://publicatt.unicatt.it/handle/10807/114471) と [著者WP 2016/06](https://www.lem.sssup.it/WPLem/files/2016-06.pdf) の抽出テキスト §5 pp.17–18（WP独自ページ、刊行版とは別）。労働制度を変更するKeynes+Schumpeter系ABM。WPでは最低賃金・失業給付の制度条件を変える一部ケースにおいて失業率約50%と記載。PDF画像取得は失敗、刊行版表の数値・ページは未確認。|柔軟な賃金・雇用の導入が必ず改善するという仮説を退ける。賃金低下→購買力→売上→求人のフィードバックと財政制約を測る。WPの値をB0閾値や刊行版結果として転用しない。|
|市場・価格：Douglas D. Davis, Oleg Korenok (2009), Posted Offer Markets in Near-Continuous Time: An Experimental Investigation, Economic Inquiry 47(3), 449–466. [DOI](https://doi.org/10.1111/j.1465-7295.2007.00109.x)|出版社抄録。提示価格市場の期間を短くし、取引セッション内反復数を増やす実験。一部条件で均衡予測に近づくが有意な乖離が残る。時間幅・標本数・効果量・本文該当ページ未確認。|日次市場をより短時間・多回数にしても均衡を保証しない。価格改定周期、決済周期、処理順を独立因子にする。人間市場実験とNPCの行動を同一視しない。|
|ABM検証：Paul Glasserman, David D. Yao (1992), Some Guidelines and Guarantees for Common Random Numbers, Management Science 38(6), 884–908. [DOI](https://doi.org/10.1287/mnsc.38.6.884)|出版社抄録、[所属機関の公開版](https://business.columbia.edu/sites/default/files-efs/pubfiles/4261/glasserman_yao_guidelines.pdf#page=1) p.884 抽出テキスト（全頁未精読）。離散イベント比較のイベント時刻に単調・連続性条件。分散差の式がp.884にある。実験の効果量・全定理の適用範囲未確認。|同じseedで分散が必ず減るわけではない。意味的に同じ外生イベントの対応をR1で検査し、paired差の分散と共分散、介入で消滅したイベントを記録。|
|ゲーム経済：Luki, Rise of the Settlement, [公式Steam開発日誌](https://steamcommunity.com/app/3792200/allnews/) #19（2026-02-22、v0.0.9）、#22（2026-04-19）|#19: 住民の労働収入と食料・飲料・燃料・工具購入、建物の建設費債務、集落による生産品自動買上げ、在庫増と財政赤字を開発者が報告。季節的な需要、キャラバンは当時将来対応。#22: 個人保有資産への月次課税、事業保有資産への年次課税を追加し、黒字化可能と報告。税の直接効果は当時主に資産減少で、貧困による階級移行や投資の遅れを指摘。|NPC生産・消費・取引・貨幣が接続する開発事例。価格形成アルゴリズム、閉鎖資金保存、個人欠食・所得分布、実プレイ値は未確認。開発者報告のみで公開コード実行はなし。自動買上げで在庫が増えても財政が破綻しうる反例として扱い、B0に無条件買上げや貨幣創出を導入しない。|

## 検証設計への統合
- P0 E1/B1: 労働応募順と消費購入順を直交させる。所得・欠食の結合を測定、総欠食や税収の改善は事前に保証しない。
- R1: 共通イベントの乱数対応と出力分散を測定。旧B0の性格生成と外部判断再生を別扱い。
- P1: 賃金・価格・給付・備蓄・注文情報の各因子を個別に対照。副作用（価格振動、購買力悪化、政府/事業赤字、個人格差）を含める。
- P2: 季節と地域間取引は歴史的制約を別途定義。中世の史実係数を今回推定していない。
- 研究段階の条件付き算術と外部研究の反例から導いた仮説であり、モデル改修の確証・正式合格ではない。実C++介入、独立レビュー、刊行版精読と定量確認は残る。
