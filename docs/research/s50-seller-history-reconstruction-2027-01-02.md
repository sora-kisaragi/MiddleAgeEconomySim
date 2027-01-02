# #184 S50の売手別7日履歴と翌日生産目標の原本照合（2027-01-02 JST）

## 1. 基点・資料
main 0f8190fcebc1b072f45add56bffac7671183a093、#184/#78/#206 open、#183 merged、過去研究 #186/#188 merged、#192 open/draft（開始head 323e171f1fb471e95419bbfd5aeec03b1df84672、35ファイル）。直近12/31、1/1の研究資料を確認し、H08-Rの原本照合を優先。旧正式B0は #183 と12/18の既存全10本照合（14620 manifest、6732940 journal frames）を参照。旧build 642179102440cce7bc92cc82355875de763ecefd、V10/10・S0/10・M未確定。Libraryで旧3分割ZIPも再発見したが今回再取得なし。旧版と今回の探索版の差を一因子に帰属しない。

Libraryの3 ZIPを読み取り専用取得：
- MAES-0f8190f-B0-42-365.zip SHA256 5fb5606228961a99c565ec3273d8377133216b46d5a7ea886c2c1d8a28166adf
- MAES-0f8190f-S50-wave-005.zip SHA256 5726efeacfd2839a6b72abc5342e46f7836c68662f3b3f0e40860304c8825758
- MAES-0f8190f-recovery-006-to-007.zip SHA256 4ae6636b7ef386ca1c30abb9373dea7b2cd19ea76cb4050aef031b4a389a8305
復旧ZIP内の実バイナリSHA256 4ad950ab33cede1877e59772c5bb2da2e44475f36a0799fa35c787a48eae40c4、実plan SHA256 dc1211fae6e13ae4949f7291f3206600ddcc494dd67cd60614822dc0a5d5d406、baseline-v4 SHA256 48874a39a600987a72a30ae9a202dbab7a3b0ae3c58d3c55c96ba7fbc0c304e7 を再計算し既報と一致。バイナリ実行なし。planではS50は31–60日能力1/2、61日復元。B0/42・S50/42アーカイブSHAは8283804f68960db634e3d479f8fe6f6e8d7273693de9b51365e514fbd6fa26c2、052f18f29f5017db2a9e6c2ce33842c5aadd8c4de87335f771dafaf0adc436f5。各manifest記載1462ファイルを全照合、365日連続コミット・finishedを確認。journal全フレーム長・header CRC・body CRC・連番を検査：B0 642340、S50 585866、合計1228206。これはフレームの整合性検査と選択的復号であり完全な独立監査器再生ではない。

## 2. 新規観測：売手別予測を実注文で再構成
[現行purchaseHistory](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/0f8190fcebc1b072f45add56bffac7671183a093/src/circulation_configured_village.cpp#L19-L58) と [forecastDemand](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/0f8190fcebc1b072f45add56bffac7671183a093/include/circulation/production_plan.h#L27-L62) を再照合。前回の条件付き算術を、実注文記録の観測で検証した。

日54–67の期末計画（翌日55–68）、農場103–106の4者×14日×2条件=112農場日。各期末から直近7日間の小麦売手別取引を、journalのquoteと注文結果で突合。対象売手への注文の要求数量=成立数量、reason=0、tag=11（PurchaseOrder）以外は0件。従ってこの対象範囲では不成立・部分成立に起因する追加残量は観測されない。完全なintent/current_plan再生は未実施。期末販売可能在庫は小麦inventory.csvの数量を代理とし全112行0。販売合計をS、期末在庫Iとすると翌日targetの再構成は min(cap, ceil(max(0, ceil(S/7)-I)/2))。

|条件/農場|各7日販売S|各期末I|再構成target|記録target/planned|翌日実生産個|
|---|---:|---:|---:|---:|---:|
|B0 103,104,105|182|0|13|13/13|26|
|B0 106|154|0|11|11/11|22|
|S50 103–106|84|0|6|6/6|12|

全14日で各行の値は同一。再構成target=記録target 112/112、target=planned 112/112、翌日activity=2×planned 112/112。特にS50の能力復元後（翌日61–68）の32農場日で能力13に対して各6バッチの目標・実行が一致。総能力52、実24（46.15%）。需要観測で生産目標の低さを再構成でき、対象日の「目標は高いが実行できない」説明は弱まった。原因は供給ショックそのものだけではない。ただし上流で注文されなかった需要、買手の意図・資金、パン工房・商店への波及、価格の代替経路まではこの結果から決められない。情報を増やせば回復する因果効果も未判定。計画・実行一致は潜在的な材料・労働・道具制約が全てないことを証明しない。

## 3. 再現手順（読み取り専用、実施した選択復号の要約）
ZIPから対象tar.zstのみ抽出、新規ディレクトリでtar --zstd -xf。manifestの各相対パスをSHA256照合。journalの13-byte magic MAES-JOURNAL + 0x01、各16-byte header <QII>（size,CRC,headerCRC）、payload先頭<QB>（seq,kind）を検証し、kind5の確定日が1..365と一致。既存 b0_seller_priority.py の復号を再利用（新規実行では旧版の固定前提を外した）。
- kind4: offset9から<7Q>でquote_id,seller,product,price,day,version,channel。
- kind3: offset9から<2Q>でtag,cid。tag8/11のみ、offset25から文字列長8+文字列+expected_state_version8をスキップ。<4Q> day,phase,sequence,buyer、optional controllerの存在フラグ8と値8、<5Q> quote_id,quote_version,requested_qty,max_payment,partial、tag11はintent_id,versionの16byteを読む。続く<6Q> result cid,status,reason,before,after,amount、optional flagと値、filled quantity。cid一致、成立時quote day/versionと amount=filled×priceを検査。
- day47..67, product3, seller103..106の注文を(day,seller)別に保存。各day54..67で直近7日を集計し、requested!=filled または reason!=0 または tag!=11 の件数、sold和、期末inventory、翌日target/plannedを出力。能力は翌日がS50期間内なら6、それ以外13。計算式は整数で min(cap,(max(0,(sold+6)//7-stock)+1)//2)。翌日day.jsonのeconomy.operations.activityと planned×2 を照合。
- 観測上の不成立0と予測式一致を別々に確認。完全なledger状態・重複intent・order eventの全再構築ではない。人日・農場日を独立seedとみなさない。

## 4. 五領域の追加探索・重複
#192差分文字列のDOI/作品名を照合。既出4項目は件数加算なし、Huh/Rusmevichientong DOIは差分では未検出（main全台帳未精査のため新規確定としない）。
- 生存農業：Cliff T. Bekar (2019), JEH 79(4),954–988, DOI https://doi.org/10.1017/S0022050719000524 。出版社抄録p954相当、年・荘園・作物別balanced panelで凶作後の再凶作確率20–30%増と報告。種子・補完投入不足は仮説、価格連続性に直接結び付けないと著者も注意。年次の歴史資料と日次の需要観測機序を区別。既出。
- 貨幣所得：Egger, Haushofer, Miguel, Niehaus, Walker (2022), Econometrica 90(6),2603–2643, DOI https://doi.org/10.3982/ECTA17945 。抄録と3.6節/4.5節（価格効果p2626付近）確認。ケニア653村・10500超世帯・約1000USD給付、局所GDP比15%超、乗数2.5、物価影響小。現金給付が常に物価上昇を招くとの反例。外部市場・供給反応が可能で閉鎖村に効果量を移植不可。既出、全文精読なし。
- 市場価格：Huh & Rusmevichientong (2009), Mathematics of Operations Research 34(1),103–123, DOI https://doi.org/10.1287/moor.1080.0355 。書誌/著者公開稿の抄録、販売のみ観測、需要分布未知、即時補充のlost-sales在庫問題。適応政策の平均期待費用の最適既知分布との差 O(T^(-1/2))。未確認の定量実験表・全文は採用せず、一般均衡、資金、供給網の内生性を扱わない理論条件に注意。欠品時の販売量を無条件に需要とする方針との比較候補。
- ゲーム：Songs of Syx V71公式告知 https://store.steampowered.com/news/app/1162750/view/529882384083977658 。関税双方向、資源別物流費、AI勢力の余剰貿易制限、穀物輸入・製パンの費用構造に変更。公式の設計変更記録でありNPC個人の価格・欠食の実測や公開コードは未確認。外部交易・物流を持たない村への直接適用不可。既出作品。
- ABM：Grimm et al. (2005), Science 310,987–991, DOI https://doi.org/10.1126/science.1116681 。抄録p987相当、pattern-oriented modelingの方法論、レビュー論文であり新規一次実験に数えない。複数の観測パターンを併用して内部構造を評価する根拠。効果量は未確認、既出。

## 5. 次回と判定
H08-Rの局所計画機序は原本の選択復号で支持が強まった。村全体のMは未確定。#206への提案：同じ外生系列で情報介入の有無を比較、在庫不足と現金不足、再試行のintent帰属、売手別残量、パン工房・商店の予測・補充・資金を結合。余剰在庫・赤字・価格変動・個人欠食の副作用を観測。独立条件の使用歴を確認してから登録、既使用seedを独立評価に数えない。今回の回復ZIPの既報ではD150/1,7が一度回復後に再不足したが、今回はその原本未取得・未再集計。次回の優先はD150の回復/再不足とS50の非回復の区別、あるいは工房/商店の上流への発注意図を同じ方法で再構成すること。旧B0の全10原本の当日再取得、完全監査器再生、凍結旧コード再確認、全台帳照合、独立エージェント、文献全文精読、作業時間の実測なし。分野別探索と自己点検のみ。#184受入未達。研究専用文書のみ、モデル/設定/閾値/正式実行/探索の再投入/マージ/クローズ/タスク変更なし。
