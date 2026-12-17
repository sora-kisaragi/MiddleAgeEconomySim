# 追加文献・失敗事例台帳（2026-12-09）
既存4文献台帳の著者/DOIを検索し、以下を重複候補から除外。分野別探索、独立エージェントなし。公開HTMLの確認範囲を明示。ページ範囲は書誌、具体的な該当ページ不明の場合は節/抄録を記載。数値未確認は捏造しない。

|ID/領域|書誌・確認範囲|条件・観測/限界|村モデルへの示唆（推論）|
|---|---|---|---|
|L30 生存・農業|Hidrobo, M., Hoddinott, J., Peterman, A., Margolies, A., Moreira, V. (2014), Cash, food, or vouchers? Evidence from a randomized experiment in northern Ecuador. Journal of Development Economics 107, 144–156. [DOI](https://doi.org/10.1016/j.jdeveco.2013.11.009)、出版社のHighlightsのみ確認、本文取得失敗|北エクアドルの無作為化比較。各手段で食料の量/質が改善、現物はカロリー、バウチャーは多様性で有利、現物は費用効率が最低。定量差・該当ページ未確認|給付の額だけでなく購買・現物アクセスの制約を分離。現代の制度であり中世の直接根拠ではない。|
|L31 貨幣・所得|Egger, D., Haushofer, J., Miguel, E., Niehaus, P., Walker, M. (2022), General Equilibrium Effects of Cash Transfers: Experimental Evidence From Kenya. Econometrica 90(6), 2603–2643. [DOI](https://doi.org/10.3982/ECTA17945)、Abstract, §§4.1,4.5,5.1/Table V の公開HTML|653村・1万500超世帯に約1000 USDの一回給付、現地GDP15%超。受給世帯支出の直接推定+11.6%、所得/支出乗数平均2.52、物価効果小。外部からの一回注入で固定総貨幣・内生反復給付ではない。全節未精読|受給者以外への波及、企業利益・賃金への帰着も測る。一回注入の乗数をT/Zの税財源給付へ直接当てはめない。|
|L32 貨幣・所得|Asano, Y.M., Kolb, J.J., Heitzig, J., Farmer, J.D. (2021), Emergent inequality and business cycles in a simple behavioral macroeconomic model. PNAS 118(27), e2025721118. [DOI](https://doi.org/10.1073/pnas.2025721118)、Abstract/Results Fig.1、[公開コード](https://github.com/yukimasano/rck_abm)|異質家計が高消費の隣人の貯蓄率を模倣、ネットワークと更新間隔を変化。短い更新間隔では貧困の罠、長くすると産出が最適へ近づき不規則周期も発生。Fig.1では他パラメータ固定・delta=0.1、臨界値の数値は未確認、コード未実行|行動の適応速度を速めれば必ず安定するという仮説の反例。村は同じ貯蓄・模倣機構を持たないため、直接の原因証拠ではない。|
|L33 市場・価格|Lee, H.L., Padmanabhan, V., Whang, S. (1997), Information Distortion in a Supply Chain: The Bullwhip Effect. Management Science 43(4),546–558. [DOI](https://doi.org/10.1287/mnsc.43.4.546)、抄録確認のみ|下流の注文を上流の在庫・生産判断に利用する系列モデル。注文情報が歪む4原因（需要信号処理、配給時の戦略、発注バッチ、価格変動）。個別実験/数値未確認。|B0の需要認識を検証する根拠。ブルウィップは注文分散増幅であり、B0の持続的な需要過小評価と同一現象とは言わない。|
|L34 ABM検証|McCulloch, J., Ge, J., Ward, J.A., Heppenstall, A., Polhill, J.G., Malleson, N. (2022), Calibrating Agent-Based Models Using Uncertainty Quantification Methods. JASSS 25(2),1. [DOI](https://doi.org/10.18564/jasss.4791)、[本文](https://www.jasss.org/25/2/1.html) Introduction・Background、[code](https://github.com/Urban-Analytics/uncertainty)|History MatchingとABCをSugarscape、鳥、農家の3例で比較。鳥モデルでHM先行により校正run数を約半減（Introduction）。複数パラメータが同じ出力を生むequifinalityとモデル乖離を指摘。全結果未精読・コード未実行。|U/V/W/T/Zの探索を失敗領域の除外に用い、1点の厳格合格だけを目的に過適合しない。正式seedは別管理。|
|L35 ABM検証・方法論|Collins, A.J., Koehler, M., Lynch, C.J. (2024), Methods That Support the Validation of Agent-Based Models: An Overview and Discussion. JASSS 27(1),11. [DOI](https://doi.org/10.18564/jasss.5258)、[本文](https://www.jasss.org/27/1/11.html) Abstract/Introduction/Background|9種の妥当性検証法を概説。実装検証と目的に対する妥当性を区別。原著試行ではなく方法論のため原著実験数に算入しない。|正式受入の合否と歴史的・実証的妥当性を独立評価。公開モデルとのdocking、分布・因果比較の方針。|

## G09 ゲームの実装失敗
The Guild 3, developer Scandal (2020-04-29), [EA 0.9.8公式投稿](https://steamcommunity.com/app/311260/discussions/0/2266943550297867173/) build 601665。旧単一市場の近隣需要・価格を地域市場単位へ変更、需要指標と価格時系列を公開。重要な商品が品切れになると旧制度でデッドロックが生じ、従前は欠品時に外生的補給していたが、外国商人の実物輸送に変更したと説明。実際の需要/価格更新式・NPCの判断コード・失敗率は未公開/未確認。旧B0との関連は不足の連鎖・在庫回復手段。閉鎖村で外部補給を無償発生させると保存則・検証目的が変わるため、導入するなら別制度・別条件にする。以前調査のThe Guild - Europa 1410とは別作品。Ecoは今回もプレイヤー経済として除外（初回台帳G05を維持）。

## 失敗・限界論点の追加
- 給付手段の費用効率と成果のトレードオフ（L30）
- 外生一回注入から閉鎖村の持続的再分配を推定できない（L31）
- 高頻度の模倣で貧困の罠（L32）
- 注文信号の歪みで上流生産計画を誤る（L33）
- 同じ出力でも異なる原因・校正パラメータがあり識別困難（L34）
- 一種類の検証法で全目的を保証できない（L35）
- 旧市場で必需品不足によるデッドロック（G09）

累計は文献候補35、ゲーム候補9（Eco除外）、失敗・限界論点40。これは独立の失敗試行数でも、精読済み一次論文数でもない。未入手・未精読部分を補うこと、既存台帳の査読/原著/方法論区別を統合することが残る。今回の主要成果はT/Zの確定取引照合であり、新文献を無理に実装の正当化に使用しない。
