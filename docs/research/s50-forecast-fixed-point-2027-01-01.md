# #184 S50の低生産定常点と観測不能需要（2027-01-01 JST）

## 1. 基点と証拠の区分
main 0f8190fcebc1b072f45add56bffac7671183a093、#184/#78 open、#183 merged (head 5172966e2c63a28cefc4b99b647012c973af2cb4)、#192 open (開始head fccceb076cd80f0f3428d04135133fe71ea7f211)。#186/#188の研究PR検索結果、main上の12/10,11,17研究、#192の12/31報告・差分、#206を参照。旧正式B0のV10/10・S0/10・M未確定を維持。旧10原本の照合は既存12/17報告（365000人日、14600農家翌日計画、6732940 journal frame）を参照し、本日は再取得・独立再監査なし。Library検索で当該ZIPを特定できず、消失とは判断しない。探索planの候補パスはGitHubで404。探索のバイナリ・plan実バイト・全seed原本は未確認。main上の正式v4 planは別のbuild/binaryを指定しているため探索のplanとして扱わない。

12/31の保存済み分析ではS50/42の61日以降の能力52、実生産24 batch/day、食料充足96/200、農場翌日target=planned=24、末在庫0（観測日）、305日間非回復。6seedの比較資料で充足推移が一致、原本分析は42のみ。これは今回の新測定ではない。旧B0の価格/初期条件と異なるため、同じ機序の可能性はあっても単一因子の効果とはしない。

## 2. 現行コードの再照合
固定revision:
- [purchaseHistory](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/0f8190fcebc1b072f45add56bffac7671183a093/src/circulation_configured_village.cpp#L19-L58), blob afc9e18defbdc79ee1e3980c08b1bc6aaa6164c6: seller/product/intentごとに成立数量、InsufficientGoods又はNone+PartiallyFilledで現行current_planと一致するorderのplanned_quantityを加算。以前のF8 stale事象を扱う選別と、売手への発注自体が存在しない需要は別問題。
- [forecastDemand](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/0f8190fcebc1b072f45add56bffac7671183a093/include/circulation/production_plan.h#L27-L62), blob 2dd1864f1e2e317b8273331eec421013a8dcfbce: 最新revisionを採用し確定7日分、ゼロ観測日を含む。初期予測は履歴空の場合のみ。stockTargetはceil(日平均×stock_days)、planProductionは在庫を引き、能力上限と単位バッチでwantedを決め、資金/材料制約でplannedを絞る。
- [ConfiguredVillage](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/0f8190fcebc1b072f45add56bffac7671183a093/src/circulation_configured_village.cpp#L252-L321): wheatCapacityは日別上限、planへ最大能力として渡るが予測の履歴をリセットする規則ではない。merchantFactsにも同じ売手別purchaseHistory。
- [household_food](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/0f8190fcebc1b072f45add56bffac7671183a093/src/household_food.cpp#L19-L48): 在庫0の小売提示を除外、在庫・数量・現金で候補上限。L125–210の食品混合最適化は栄養価・代替・現金・数量を区別。不足理由は売手別発注残ではない。
- [merchant_policy](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/0f8190fcebc1b072f45add56bffac7671183a093/src/merchant_policy.cpp#L65-L114), blob 9839e9ceb7b9991f58d83fd8e2352704b91e0279: 確定target優先、shortage、留保と返済控除後予算、卸売在庫・採算を区別。
- [main上baseline-v4](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/0f8190fcebc1b072f45add56bffac7671183a093/validation/village-v4/baseline-v4.json), blob 54ec9a2272334a0ff43e56676347f06987c722d2: 農場4、各13 batch、stock_days=1、forecast=26、パン栄養2、小麦栄養1。探索の実configとは今回SHA再照合していない。1batch=2小麦は前回記録と12/17報告に基づく。

## 3. 算術反例：容量復元だけでは定常点から抜け出せない
新規シミュレーションではなくコードの予測式を抽出した条件付き算術。農場1者、在庫0、stock_days=1、直近7日すべて販売12、適格残0、1batch=2、復元能力13。wanted = min(cap, ceil(max(0,ceil((S+U)/7)-I)/2))。Sは成立数量7日合計、Uは適格な売手別残量合計、Iは売却可能期末在庫。計画が実行可能で翌日生産分を全量販売する場合に限り、S=84, U=0, I=0 → wanted=6 → 翌日販売12 → 7日履歴不変。4者で24 batch/day。能力52が復元してもこの局所写像の定常点は存在する。需要が回復しない現象の機序候補で、実際の4者の履歴や因果の証明ではない。低い本来需要でも同一履歴となるため、定常点そのものをバグと判定しない。

JSで以下7条件を算術評価（C++未実行）。
| S | U | I | cap | wanted |
|---:|---:|---:|---:|---:|
|84|0|0|13|6|
|84|1|0|13|7|
|84|1|1|13|6|
|84|14|0|13|7|
|84|15|0|13|8|
|84|98|0|13|13|
|84|0|0|6|6|

再現: const wanted=(S,U,I,cap)=>Math.min(cap,Math.ceil(Math.max(0,Math.ceil((S+U)/7)-I)/2)); 上表の4引数を順に渡す。整数範囲内のみ。追加の適格残1単位は7日累積量であり日需要1単位ではない。売手ごとの丸めと期末在庫が効果を変える。村全体の欠食栄養単位をUへ代入しない。上流の小麦購入意図と下流の栄養不足は別単位・別主体。

## 4. 次の反証計画（提案のみ）
既存H08/F8/12月31日の対照案の精緻化としてH08-Rを追補。新規Issueなし。P0: S50/42のday54–67の農場4、パン工房2、商店2を actor/product/dayで結合。確定journalのtrade・order・intent履歴を復号しS/U/I、target/wanted/planned、実行、材料、道具残耐久、労働枠、資金・留保、翌日plan versionを再構成。phase12の日末計画とphase4の翌日実行を1日ずらして突合。売手別Uの実測0を前提としない。将来のcurrent_planが過去の観測に影響していないかも検査し、終日履歴のスナップショット時点を固定。
- H08-R支持: 能力回復後のwanted縮小を売手別7日観測と在庫で再現でき、wanted=planned=実行、能力余剰。反証: 予測・在庫式でwantedが再現できない、又はwanted回復後に別制約で実行が止まる。後者は生産予測説を単独原因としては反証し、材料/道具/労働/資金を分離。
- 局所対照候補: 履歴固定でcap6/13、次いでcap13固定で観測可能なU=0/1/14/15と在庫0/1を直交。全知需要は使用しない。承認後のC++ fixtureで式・V保存則・診断非干渉を確かめる。売手未特定の不足を記録する診断は、予測に渡す機能から分離。
- 全村対照候補: 同一seed・外生イベント、価格と初期資金固定で情報伝達有無。購入不能（資金不足）と在庫不足、代替購入と再試行、食事・個人所得・購入順、財政、材料/道具、過剰在庫/赤字を計測。乱数イベント対応を記録。既存PFIX/PMIN/D150は保存された成果物のみ比較し、交互作用を未計測なら断定しない。Mは支持/反証/未確定、Sは既存判定、Vは保存則。#206独立評価の未使用条件を汚染しない。

## 5. 五領域の追加確認（書誌・抄録中心）
- 農業・生存：Campbellほか (2007), Three centuries of English crop yields, 1211–1491, [QUBデータセット](https://pure.qub.ac.uk/en/datasets/three-centuries-of-english-crop-yields-1211-1491/) と [BAHSデータ解説](https://www.bahs.org.uk/crop-yields-database/the-data/)、[Claridgeの公開案内](https://jordanclaridge.com/datasets)。約3万収量観測、1211–1491、1270–1430が比較的密。荘園帳簿の年次種子・収穫比。原表未取得、DOI/個別年分布未確認。日次生産能力半減へ直接換算しない。既出資料の補足。
- 貨幣・所得：Cunha, De Giorgi, Jayachandran (2019), Review of Economic Studies 86(1), 240–281, DOI [10.1093/restud/rdy018](https://doi.org/10.1093/restud/rdy018)。出版社抄録p240相当、メキシコの村を現金・現物・無給付に無作為割付。現物群価格は対照比4%低下、現金群の上昇は僅少、外部との結び付きが弱い村では効果が大きい。原表・標本数・推定詳細は未確認。現金のみでは供給を増やさない場合があるが、中世閉鎖村へ効果量を移植不可。既出。
- 市場・価格：Anupindi, Dada, Gupta (1998), Marketing Science 17(4), 406–423, DOI [10.1287/mksc.17.4.406](https://doi.org/10.1287/mksc.17.4.406)。[書誌・抄録](https://ideas.repec.org/a/inm/ormksc/v17y1998i4p406-423.html) p406相当。自販機で欠品による販売の打切りと代替財販売の増加を区別。定量表・全文未確認、既出12/11。Croson & Donohue (2006), Management Science 52(3), 323–336 DOI [10.1287/mnsc.1050.0436](https://doi.org/10.1287/mnsc.1050.0436)、機関抄録p323相当、直列サプライチェーン・確率需要・情報遅延、2実験。通常要因除去や在庫情報共有後も発注変動増幅が残る。定量効果未確認。既出。増幅とS50の低水準固定化は別現象、情報を増やせば回復するとは限らない。
- ゲーム：Egosoft [X4 9.00公式動画説明](https://www.youtube.com/watch?v=3kP3Bv9Dl4w) (2026-06-10) は代替生産資源Allographyne、必要原料Nividium、NPCリサイクル施設の実装を説明。供給不足への代替経路の公式説明であり、NPC食料・価格の動的実測や破綻率はなし。従来のX4事例の追補。代替財にも原料制約があり、無条件救済とは異なる。
- ABM：Choi, Crooks, Wan, Brewer, Cova, Hohl (2024), International Journal of Geographical Information Science 38(6), 1007–1034, DOI [10.1080/13658816.2024.2331536](https://doi.org/10.1080/13658816.2024.2331536)。出版社抄録p1007相当。歩行ABMのセル通過数、細粒度・粗粒度の時系列人数の3種類を用いた逐次校正、テスト精度を用いる選択。公開データ/コード DOI 10.5281/zenodo.10815211, 10.5281/zenodo.10815195。本文の実験数値、テストと完全独立評価の具体的分離、コード未確認。粗い集計から内部機序を一意に決められない反例候補。経済係数の根拠にしない。

重複照合：mainコード検索と#192差分文字列で4件の既出DOIを確認（Anupindi, Croson, Cunha、関連Cunha 2014等も検索）。Choi DOIは今回の検索範囲で一致なし、全研究本文の完全重複監査ではない。確定件数を加算しない。全文精読・独立エージェントレビューなし、分野別探索と自己点検。

## 6. 判定・次工程
H08-Rの局所定常点は算術的に成立。実出力との因果照合は未完了。旧正式結果・候補探索の状態を変更しない。#184受入未達、次回は原本の取得経路確認とP0の売手別S/U/I再構成を優先、#206と#78の引継ぎへ追加する。今回新規C++実験、正式再実行、モデル・設定・閾値変更、マージ、クローズ、タスク変更なし。時間の実測なし。
