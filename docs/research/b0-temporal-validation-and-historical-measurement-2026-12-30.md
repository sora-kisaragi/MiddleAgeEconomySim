# #184 時系列の識別・歴史観測の単位・独立評価案（2026-12-30 JST）

## 1. 基点・既存研究との境界
main [0f8190fcebc1b072f45add56bffac7671183a093](https://github.com/sora-kisaragi/MiddleAgeEconomySim/commit/0f8190fcebc1b072f45add56bffac7671183a093)。#184/#78 open、#183/#186/#188/#189/#190 merged、#191 open、研究PR [#192](https://github.com/sora-kisaragi/MiddleAgeEconomySim/pull/192) open（開始時 head 9307b0779b9e607c2ffd7efd3ae7162632a2c7c6）。#206 open、#214 merged、#236 open（4人村・100人村の3日×診断ON/OFF事前登録、結果未確認）。#236の試験を研究側で重複実行しない。#192既存31ファイルと旧研究PR索引、12/29研究記録、#206使用履歴CSV、旧B0再集計・旧結果・原本識別子を参照。21文献台帳の対象著者/DOI等を照合。Conlon/Mortimer 2013（12/7）、2010 WP（12/21）、Claridgeら2024（12/21）、Campbellデータ・X4（複数回）は既出。本日の候補と追補を区別。後期の全研究本文や異表記まで網羅した重複排除ではなく、確定件数は更新しない。独立エージェント実行手段がないため分野別探索・自己点検。

## 2. 5分野の資料と反例
- 生存・農業：Bruce Campbellほか (2007), [Three centuries of English crop yields, 1211–1491](https://pure.qub.ac.uk/en/datasets/three-centuries-of-english-crop-yields-1211-1491/)、既出データ。今回[BAHS原表ダウンロード](https://www.bahs.org.uk/crop-yields-database/download-data/)の公開経路を確認（[All Crops 1270–1450](https://www.bahs.org.uk/wp-content/uploads/2025/01/All-Crops-1270-1450.xls)、[Wheat](https://www.bahs.org.uk/wp-content/uploads/2025/01/Wheat.xls)、24地域別リンク）。[集計定義](https://www.bahs.org.uk/crop-yields-database/chronologies/)は播種に対する収量、播種分控除・十分の一税控除前、1270–1429平均基準。価格は逆数化し収穫翌年の価格を当該年へ対応。両XLSの取得はwebで非対応、コンテナも名前解決不能。原表未読で係数を採用しない。
- 生存・農業（候補）：Ben Dodds (2004), Estimating arable output using Durham Priory tithe receipts, 1341–1450, Economic History Review 57(2), 245–285, [DOI](https://doi.org/10.1111/j.1468-0289.2004.00278.x)、[著者所属機関書誌・抄録](https://durham-repository.worktribe.com/output/1623422/estimating-arable-output-using-durham-priory-tithe-receipts-1341-1450)。荘園の種当たり収量とは別に十分の一税受取から地域産出の長短期変化を推計。抄録p245相当のみ、原表・推計値・調整法の精読未完。収量と総産出を混同しない。
- 史料観測限界（候補）：Philip Slavin (2025), Releasing the genie: English manorial records and their (huge) potential for interdisciplinary studies, Rural History 36(2),231–253, [DOI/HTML](https://doi.org/10.1017/S0956793325100071)。Where Next in Rural History? の方法論的論考で、新規の査読実証試行としては算入しない。HTMLの史料と年輪の比較・収量記録に関する節：Winchester司教領の極端気象への言及と同地域の年輪記録が一致するのは半数未満と述べる（脚注30、基礎資料の再計算なし）。悪年に過少報告する管理者の可能性や、施肥・労働・記帳誤差を指摘。観測値を真の生産量とみなす推定は誤り得る。該当印刷ページは未特定。
- 貨幣・所得（既出論文への補足）：Claridge, Delabastita & Gibbs (2024), Explorations in Economic History 94,101626, [DOI](https://doi.org/10.1016/j.eeh.2024.101626) は14世紀後半までの現物給と1370年代以降の貨幣給への移行。論文要旨のみ。Claridge本人の[2023-03-23 LSE解説](https://www.lse.ac.uk/research/research-for-the-world/economics/its-not-just-about-the-money-a-reappraisal-of-medieval-english-agricultural-wages)の1296年Peasenhallの荷車運転者1名：年の現物給は穀物4.31 quartersと現金3シリング。CPIによる賃金推定19.73s、実際の穀物評価を加える方法37.51s（約90%大）。個別事例、全労働者の平均ではない。現物給の物理量・評価額・現金所得を別に持つ必要性。体積の換算値はこの記事の記載を採用せず原史料確認まで保留。現物給の有無でB0の原因を断定しない。
- 市場・価格（既出）：Conlon & Mortimer (2013), AEJ Microeconomics 5(4),1–30, [DOI/要旨](https://doi.org/10.1257/mic.5.4.1) と [WP 14315](https://www.nber.org/papers/w14315)。WPは自販機54台、4時間ごとの在庫観測、欠品を無視すると需要推定が変わり欠品による利益損失を過小評価し得る。著者らの外生除去実験 [WP 16506](https://www.nber.org/papers/w16506) は代替と上下流の利益の不一致も報告。抄録のみ、定量係数未取得。旧B0の欠食・購買力・非発注と在庫不足を区分する既存H08の根拠補強であって新しい因果発見ではない。
- ゲーム（既出X4の一次資料追補）：Egosoft公式 [2020-04-24 Trade説明、2020-06-04 v3.20リリース](https://store.steampowered.com/news/posts/?appids=392160&enddate=1592307179&feed=steam_community_announcements)。NPC船とステーション間の交易、供給需要に応じる価格と多段製造。v3.20は商品別・店舗別の取引ルールを導入。取引可能な相手と物理供給を別制約として観測する候補。公式説明のみ、価格アルゴリズム、NPC家計消費、ルールによる破綻率、独自プレイ実測は未確認。ゲーム数は増やさない。
- ABM検証（候補、今回の主軸）：Andrea Borghesi & Michela Milano (2019), Merging Observed and Self-Reported Behaviour in Agent-Based Simulation: A Case Study on Photovoltaic Adoption, Applied Sciences 9(10),2098, [DOI/HTML](https://doi.org/10.3390/app9102098)、§7 Table 1・Fig 3（印刷ページ未特定）。イタリアEmilia–Romagna、2000エージェント、2007–2013で調整・2014–2017で予測評価、30反復。年別導入量のMAPEは調整4.52%、評価16.36%、2015年32.95%。一方、累積導入量の評価MAPEは0.92%。著者は制度変更の影響不足を可能性として提示するが因果は確定していない。HTML本文の該当節確認、全文精読・原データ再解析なし。累積のよい一致が過程の一致を保証しないという具体的な反例。村に誤差率を移植しない。
- ABM検証（候補）：Simon Johanning, Daniel Abitz, Emily Schulte, Fabian Scheller, Thomas Bruckner (2022), PVactVal, 18th EEM,1–6, [DOI](https://doi.org/10.1109/EEM54602.2022.9921039)、[大学書誌・抄録](https://orbit.dtu.dk/en/publications/pvactval-a-validation-approach-for-agent-based-modeling-of-reside/)。査読会議論文。Dresden/Leipzigで確率変動がパラメータ変更による差を超える領域を報告、単純な最小誤差校正が失敗。抄録のみ、反復数・数値表未取得。独立seedにおける効果のばらつきを明記する根拠であり、村の必要試行数を決める資料ではない。

## 3. 旧B0凍結証拠の読み取り照合
[旧正式集計 #191](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/9e814ca95d53c55a550f721e26e349cb162fe086/docs/reports/2026-12-04/issue-78-formal-results.md) と [旧全10seed原本再集計](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/0f8190fcebc1b072f45add56bffac7671183a093/docs/research/b0-cross-seed-2026-12-07.md) の一致を確認。旧V10/10、S0/10、M未確定。全365000人日、全期不足17762（現金5006、在庫12756）。末30日各seed 5520/6000、個人最低44/60、最長完全欠食8日。初回現金不足175～242日、翌日目標初縮小245～246日、初回在庫不足246～273日。時間順序は旧原本の既存再集計であり原因の寄与率ではない。旧10seedのアーカイブ識別子は既存索引を参照。原ZIP/バイナリの今回再取得・再監査なし。

凍結build 642179102440cce7bc92cc82355875de763ecefd の [purchaseHistory L19–58](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/642179102440cce7bc92cc82355875de763ecefd/src/circulation_configured_village.cpp#L19-L58) と [翌日計画 L545–600](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/642179102440cce7bc92cc82355875de763ecefd/src/circulation_configured_village.cpp#L545-L600) を直接取得（同blob bb2aa8fcbef912c7c85c5967208d98f92429c2d4）。7日窓・成立取引＋特定の注文未成立残を集計し、予測→計画枠・賃金・補充目標につなぐ。非発注需要の欠測と時間順序に注意。コード版内の設定ファイル取得は404のため、旧正式PR head da36804b8e1151f55f3375af8ec3f88d85b5c330 の [baseline-v1](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/da36804b8e1151f55f3375af8ec3f88d85b5c330/validation/village-v1/baseline-v1.json)（blob b93afd1a3afc35b9089d0ca16b382114b7ee18b8、mainも同blob）と [plan](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/da36804b8e1151f55f3375af8ec3f88d85b5c330/validation/village-v1/plan.json)（blob 04723b1c692b481e8314f8d404f3159b90def2bc）を読む。100人、食料需要2/人日、パン栄養2、小麦1、農家4、パン工房2、店2、7日予測、介入31～60日、解除61日、早期61～90、後期91～365、生活336～365、循環276～365。正式SHA-256は既存#191の記録（baseline bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237、plan 96f1b5bfbfeaf6bf92eed81ec53cdc223c4653a30880b3ed3a10b467deedabc4）。今回SHA-256のバイト再計算なし。固定10seedの再実行なし。

## 4. H-TEMP：累積・分布一致と時系列不一致（算術反例）
仮説：集計量・個人の期間充足が一致しても連続欠食や危機・回復順序は一致しない。集計一致で経済機序を妥当とする推論を反証する。旧B0と同じ100人・1日2栄養・30日窓で、任意の30人のみ8日ずつ完全欠食。他70人は全日充足。Aは1～8日連続、Bは1,5,9,13,17,21,25,29日に欠食。それ以前の335日は全員充足と仮定。実際の旧B0個人分布を再現したものではない。

|指標|A 集中|B 分散|
|---|---:|---:|
|期間不足|480|480|
|期間充足|5520/6000|5520/6000|
|村充足率|92%|92%|
|個人最低|44/60|44/60|
|最長完全欠食|8日|1日|
|Aを参照した日別不足MAE|0|24栄養単位/日|

両ケースとも旧生活率ゲートは不合格であり、連続欠食項目のみA不合格・B合格。循環はモデル外で未判定。乱数・資金・生産・取引を実装していない算術オラクル。JavaScriptで各列とassertを実行済み。再現（同ロジック）：

```js
const A = Array.from({length:30},(_,i)=>i<8?60:0);
const B = Array.from({length:30},(_,i)=>i%4===0?60:0);
function summary(x) {
  let run=0,max=0;
  for(const d of x){run=d?run+1:0;max=Math.max(max,run);}
  const shortage=x.reduce((s,d)=>s+d,0);
  return {shortage, fulfilled:6000-shortage,
    village:(6000-shortage)/6000,
    minimum:(60-x.filter(Boolean).length*2)/60, longest:max,
    mae:x.reduce((s,d,i)=>s+Math.abs(d-A[i]),0)/30};
}
const a=summary(A), b=summary(B);
if(a.shortage!==480||b.shortage!==480||a.minimum!==b.minimum||
   a.longest!==8||b.longest!==1) throw Error("unexpected");
```

既存判定器は既に最長完全欠食を測っており、欠陥認定ではない。独立評価#206で日別軌跡・遅れ・群別結果を併記する理由。分散欠食が健康に有利とはこのオラクルからは言えない。

## 5. #206 / #78への追加研究仕様（登録前・承認前）
- 既存80本は探索。旧固定10seed・同じ8制度・校正1001～1005・既使用の局所試験を独立予測と呼ばない。#206の114行使用履歴に#236等の実測履歴を接続するまでは新seedの採否を保留。観測不能は未使用としない。
- 対応seed・同じ外生入力の対照を単位とし、日別の必要食料、摂取、現金不足・在庫不足・非発注、予測入力、実生産、賃金/配当/税/給付、在庫、価格、道具耐久、期首備蓄純取崩し、注文順と乱数系列を連結。名目金額と物理栄養量、現物給と現金給を別計上。順序/乱数の既存局所証拠（#196/#203）をその範囲以上に一般化しない。
- 時間窓は既存planの1–30/31–60/61–90/91–365と末30/90を保持。累積・窓別・最大連続欠食・初回充足と再不足・持続回復の有無を分離。供給停止・購買力不足の各対照に対して生産→雇用/所得→再購入の時差を事前予測し、逆順・信号なしでも縮小・固定供給での同じ縮小ならH08の因果解釈を弱める。日別MAE等の観測対照は同日・同単位・同じ外生系列のみ。史料が年次なら年次同士だけを比較し、日次欠食の適合は未判定にする。時間窓終了で回復しない場合は右打切り、恒久的非回復と断定しない。
- 歴史データは収量と総産出、地域と荘園、価格と逆価格、日給と実年収、現物給を分離。原表取得後、欠測・標本数・地域差を記録してから、尺度の変換と許容差を事前レビュー。現在の閉鎖村に存在しない年次農業・外部交易・現物給を暗黙に補完しない。
- Vは保存則・再現・診断非干渉、Sは凍結済み既存判定、Mは仮説別支持/反証/未判定。追加時系列指標を新たな必須ゲートにしない。予備検証→新版凍結→別承認後正式10seed。既存#78と#84に最終研究レビュー後引継ぎ。旧V10/10 S0/10 M未確定の保持。

## 6. 受入・次回
5分野台帳、旧10seed照合、識別対照、原因支持/反証、#78引継ぎの5項目及び12/10追加4項目について12/29証拠表を維持。今回の追加は歴史観測の定義と時間軌跡オラクル、独立評価のレビュー案。未完：BAHS原表・歴史的尺度の定量照合、本文精読と全候補名寄せ、独立レビュー、#206未使用群・制度・反復数と事前登録、通常村閉ループ長期因果、最終引継ぎ。次回は#236実測の有無、80本の凍結証拠が研究に利用可能か（実行や復旧には干渉しない）、既存の回復・個人分布評価の対応付け、歴史データ取得経路を優先。現時点で研究受入を宣言しない。実作業時間30～60分を実測した記録なし。独立エージェントなし、C++/原本の再実行なし。モデル・設定・閾値・正式実行・マージ・クローズ・既存日次タスク変更なし。
