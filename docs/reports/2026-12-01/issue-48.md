# Issue #48 購入意思・再探索・取消

2026-12-01 JST。開始記録18:28:44。
基点main `0345524521a1c7c17d53d577adea9869b1f1917a`。
コード/独立レビュー対象 `e0019a39c1f77d84b341f5159564092682208548`。
関連 https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/48

主体・日・用途ごとに必要量/初期予算/購入上限を固定し、店舗別Orderが同じIntentの残必要量と予算を使う。
未成立計画の再探索は置換であり、成立済み分を保持して需要を重複加算しない。
現金・現物・Intentの支出/充足・Order/Trade履歴と結果を同じ決済候補から公開する。

## 全受入条件

| 条件 | 達成根拠 |
|---|---|
| 2店舗以上の探索/再送で必要量・有効需要を二重加算しない | 同じ日/主体/用途は1Intent。再作成同内容は同ID、異内容は拒否。1件だけの未成立計画を置換し、確定購入+最新計画から需要を導出。再送は同OrderId/保存結果 |
| 小麦/パンの代替を両方の全量需要にしない | food_unitsの共通換算で残必要量を制限。パン要求から小麦要求へ替えると古い未成立需要を除き、充足済み分は保持。実日次も同Intentで小麦→パンの探索へ接続 |
| 最後の不可分単位は全量移転、充足だけ上限 | 買手現物は整数単位で全量受領。充足はmin(残必要量,移転数×換算量)。必要量1にパン1個でも現物1/充足1。換算乗算を上限比較で回避しoverflowさせない |
| 支出は予算以内、取消で成立済取引を戻さない | 残Intent予算・当該Order支出上限・実現金を全て強制。取消は未成立残量だけをCancelledにし、支出/現物/充足は保持。部分成立後・全部成立済・再送・公開例外を検証 |

全条件達成・残条件なし。正式な栄養/連続欠食/能力係数は#62/#69、
判断器全体の観測/canonical hash/transportは#89/#93、永続化は#56の範囲。

## 実装・接続

- FoodIntent（Person・食料換算）とProductIntent（Person/Business・商品数量）を同じ枠組みで保持。
- 手持ち現物を控除し、日/主体/用途の再作成で必要量を拡張できない。Personの食料を商品用途で開く迂回も拒否。
- PurchaseOrderCommandはQuote版・観測Intent版・数量/上限/部分可否を指定。資産版とIntent版を別に照合。
- 拒否履歴の候補は元の確定状態から作り直し、取引候補の一部変更を拒否側へ混ぜない。
- Rejected/Replaced/Filled/PartiallyFilled/Cancelledと理由・版を履歴に残す。TradeもIntentId/OrderIdに結合。
- 有効な未成立数量は残必要量/物理上限/残予算/Order未消費支出上限で制限し、代替計画は加算しない。
- Market/Agentの旧経路も該当Intentを使用。生のTradeで既存Intentを迂回する注文はIntentRequired。
- Marketは価格観測でも最新需要を投影し、別入口での成立や取消後に古い代替需要を残さない。日末後は再加算しない。
- CommandGateway.submitOrderで準備済み候補とtrusted callerの観測Intent版/Quote版を同じ決済へ接続。
- 実simulateDayは必要食料1を手持ち控除し、同Intentで小麦優先/パン代替を探索。食事も小麦優先/パン1個へ接続。
- 事業の仕入れ用ProductIntentでは事業口座/owner controllerを使い、家計予算を肩代わりにしない。
- HLD/LLD/CONTRIBUTINGとfood_unitsの設定/移行例を更新。

## 作業側検証

Linux/GCC14.2.0/C++17/CMake3.31.6/GTest1.14.0。
CMake/CTestは `/workspace/scratch/e3a57066464d/cmake-runtime/cmake/data/bin/`。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug \
  -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=/workspace/scratch/43766858b273/googletest
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
git diff --check
```

最終configure/build/CTest/差分検査は成功。**337/337成功**（基点321＋新規16）。

```text
100% tests passed, 0 tests failed out of 337
Total Test time (real) = 1.81 sec
```

新規試験は必要量3/予算15でパン1+小麦1、代替需要置換、不可分パン、手持ち/重複開設、
部分約定取消、物理上限、古い版/生Trade迂回拒否、成立/拒否計画/取消の故障、Gateway、
別入口成立後の需要更新、Order自身の残支出上限、外部Actor/日/未知Quote、事業仕入れと廃業後取消、
実日次の手持ちパン/小麦不足時のパン代替を含む。

途中の321件試験では、従来の「手持ちがあっても購入する」「充足後にも追加購入する」前提の2件が失敗。
今回の必要量控除/同Intent上限に合わせて、残高・現物・未購入を検査するよう移行した。
その後332/332、追加の境界/実食料/事業用途を含め337/337成功。途中結果を成功扱いしない。
新規aggregate初期化/dangling-else警告は解消。既存の未使用変数/古いGoodsSetup初期化警告は残る。

CLI4条件各3日はCSV/timeline付きで全終了0、日数・指数（相対誤差1e-12）・整数現金が一致。
balanced100/100/100、shortage約110/120/130、oversupply90/80/70、demo約93.3333/86.6667/80。
現金7000/demo8000維持、不正days0は終了1。balanced365日も完了365行・全日現金7000。
正式100人村の凍結実験/完成判定とは区別する。
ログ `/tmp/1201-intent-{config,config2,build,build2,build3,build4,build5,build6,build7,build8,build-final,ctest-initial,ctest3,ctest4,ctest5,ctest6,ctest8,ctest-final}.log`、
`/tmp/1201-intent-cli-results.json`、`/tmp/1201-intent-balanced365.{csv,stdout,stderr}`。

## 独立レビュー

新規担当がe0019a3を別archiveから新規ビルドし、Intent/事業購入/実食料20/20成功。
作業側全CTestを独立再実行337/337（別ソースの全体buildとは区別）。
別CLI4条件各3日の指数・CSV・現金が一致、不正日数は終了1。
実operator new故障で成立21箇所・拒否計画25箇所・取消22箇所の現金/現物/Intent支出・充足・版/
需要/履歴/結果を保全。ランダムな注文/取消/再送15,000ステップで必要量・予算・物理上限、
Tradeとの照合、単一計画の需要投影が一致。重大指摘なし、全4条件達成と判定。
ログ/再現ソース `/tmp/intents48-review/` のbuild.log、tests.log、full-ctest.log、probe.cpp、probe.log、cli-build.log、cli-results.json。
別OS/コンパイラ・ASan・カバレッジ・永続化障害は未検証。GUI変更なし。

公開tree一致と公開CI成功を確認してマージ/Issueクローズし、結果と終了時刻をPRに記録する。
