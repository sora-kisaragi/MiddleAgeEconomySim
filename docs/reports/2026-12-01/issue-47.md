# Issue #47 Quote・部分約定・共通売買決済

2026-12-01 JST。開始記録18:09:48。
基点main `2a64f0baa88bd351a163172fa18bbf087193d256`。
コード/独立レビュー対象 `24713be1175ac57f83fcec406bec657d24bacb5e`。
関連 https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/47

日中固定のQuoteからTradeCommandを実行し、現金・商品/道具・約定履歴・結果を同時確定する。
家計・事業の購入、全量指定と部分成立、商流と価格版を共通決済で検証する。
既存Market.transact、事業向けtransactOrder、Agent.directTradeも同じ経路を使う。

## 全受入条件

| 条件 | 根拠 |
|---|---|
| 家計100/商人20/パン5、単価10で3個→70/50/家計+3/商人在庫2 | CanonicalRetailExample試験で現金・双方数量・QuoteId/単価/数量/代金のTradeRecordと再送を照合 |
| 不足・無効ID・数量/金額上限で片側成立なし | 候補内の現金・商品/ToolId所有権・履歴・EventId/結果を一括公開。受入試験と実allocation故障で保全。旧PaidGoodsの任意代金経路は拒否 |
| 現金20で3個全量指定は拒否、部分可なら2個 | 同じQuoteでInsufficientFundsとPartiallySucceeded/filled_quantity=2/amount=20を照合。予算上限・在庫不足でも実成立量だけ移転 |
| 失効Quote・自己売買・家計の生産者直接購入を拒否し理由保存 | ExpiredQuote/StaleQuote/SelfTrade/TradeFlowNotAllowed等をprocessed保存結果から取得。Retail/Wholesale/ProducerInputを登録店舗・ActorKindで検査 |

全条件達成・残条件なし。Intentと再探索の一意化は#48、原価/利益は#49、
正式100人村の商人日次商流は#68/#71、永続化は#56の範囲。

## 実装の契約

- QuoteIdを基礎型へ集約し、判断器も同じ型を使う。公開済み同日/売手/商品/商流の単価・価格版は不変。
- 公開はtrusted driverのメタデータ操作で、資産stateVersion/経済CommandIdを消費しない。コピー候補とswap、再入防止で割当失敗時も半端な公開を防ぐ。
- Retailは店舗付きBusiness→Person。Wholesaleは生産Business→店舗付きBusiness。ProducerInputは生産/商業Business→店舗なしBusiness（商人からの原材料補充を含む）。
- 実在庫・支払可能額・支出上限・希望数量を照合。希望数量×提示単価の上限を部分量切詰め前に検査し、不可分の実数量を移す。
- 買手/売手口座は登録Actorから導出。自己売買・稼働停止・失効・価格版不一致を拒否。拒否はTradeRecordへ入れず保存結果から参照。
- TradeRecordはEventId/CommandId/GameTime/QuoteId/双方Actor/商品/実数量/単価/代金/移転ToolIdを保持。
- 道具は未使用Stored品だけを選別。部分道具売買も同じ数量・代金・簿価の候補に含める。
- Agent.directTradeは公開済みQuoteがある場合だけ実行。callerの価格は単価支出上限で、売手提示を改変しない。
- Market.publishQuoteで店舗別単価、transactOrderでBusiness購入・部分約定を扱う。従来Person向けtransactは全量成立時だけtrue。
- Phase1CLIの農場/パン工房は直売店舗を登録し、旧家計販売を正規Retailに移行。既存サンプルの参考価格による自動公開と正式商流全面結合は区別。
- HLD/LLD/CONTRIBUTINGを現行Quoteと移行経路へ更新。

## 作業側の検証

Linux/GCC14.2.0/C++17/CMake3.31.6/GTest1.14.0。
CMake/CTestは `/workspace/scratch/e3a57066464d/cmake-runtime/cmake/data/bin/` を使用。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug \
  -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=/workspace/scratch/43766858b273/googletest
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
git diff --check
```

最終configure/build/CTestと差分検査は成功。**321/321成功**（基点309＋新規12）。

```text
100% tests passed, 0 tests failed out of 321
Total Test time (real) = 1.73 sec
```

新規試験は基準売買、現金20で全量/部分、在庫/予算上限、失効/価格版/自己/未知Quote、
卸売/生産者間/補充の商流、公開不変性、数量/金額上限、廃業/旧経路拒否、故障/再送、
2店舗別単価と旧directTradeの価格上書き防止、Business卸売、既存APIの
原材料購入→process→卸売→小売の同一台帳接続を含む。
既存PaidGoods/Tool試験は正式Trade経路へ移行し、元の故障・所有・耐久の検証を維持した。

途中の失敗：最初のbuildは既存decision側QuoteTagとの二重定義で失敗し、基礎型へ集約して修正。
次のCTestは309件中1件で、旧家計販売fixtureの店舗登録漏れにより失敗。登録を明示して修正し、
新規試験追加後320/320、その後の通し試験追加で321/321成功。未通過結果を成功扱いしない。

CLI4シナリオ各3日はCSV/timeline付きで全終了0。日数・指数（相対誤差1e-12）・整数現金を照合。
balanced100/100/100、shortage約110/120/130、oversupply90/80/70、demo約93.3333/86.6667/80。
現金7000/demo8000は全日維持。不正days0は終了1。balanced365日も完了365行・全日現金7000。
この追加runは正式100人村の凍結実験/完成判定を代替しない。
ログ `/tmp/1201-trade-{config,config2,build,build2,build3,build4,ctest-initial,ctest3,ctest4}.log`、
`/tmp/1201-trade-cli-results.json`、`/tmp/1201-trade-balanced365.{csv,stdout,stderr}`。

## 独立レビュー

新規担当が24713beを別archiveから新規ビルドし、売買/旧経路移行/道具23/23成功。
作業側buildの全CTestも独立再実行321/321（別ソースの全体buildとは区別）。
別ビルドCLI4シナリオ各3日の指数・CSV・現金が一致、不正日数は終了1。
実operator new故障でTrade13箇所・Quote公開5箇所の現金/在庫/履歴/結果/採番を保全。
追加probeで部分道具売買の未使用保管品選別、移転ToolId・簿価・再送を確認。
重大指摘なし、全4条件達成と判定。
ログ/再現ソース `/tmp/trades47-review/` のtests.log、probe.log、cli-results.json、probe.cpp、
および `/tmp/trades47-review-full-ctest.log`。
別OS/コンパイラ・ASan・カバレッジ・永続化障害は未検証。GUI変更なし。

公開tree一致・公開CI成功確認後にマージ/Issueクローズし、結果と終了時刻をPRに記録する。
