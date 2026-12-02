# 貢献ガイド

## 参照する文書

- [長期目標と研究開発ロードマップ](wiki/Project_Vision.md) は研究品質と開発の優先順位を定義します。現行の受入試験とモデル妥当性検証を区別し、将来構想を現行仕様として扱わないでください。

- [要件定義書](wiki/Requirement.md)・[基本設計書（HLD）](wiki/High_Level_Design.md)・[詳細設計書（LLD）](wiki/Low_Level_Design.md) で設計意図と予定を確認します。参照する `wiki/` は対象コミットに含まれる文書です。GitHub Wiki 本体への反映状況は [#27](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/27) と同期結果で確認してください。
- [コーディング規約](wiki/Coding%E2%80%90Standards.md)・[テスト規約](wiki/Testing%E2%80%90Guidelines.md)・[ブランチ戦略](wiki/Branch%E2%80%90Strategy.md) を参照してください。現在のビルド、テスト、PR の実務手順は本ガイドに従います。Wiki 規約の旧記述と対応案は [棚卸し](docs/development-audit-2026-11-11.md#wiki-規約と設計書の更新案) に記録しています。
- 実装済みの挙動は、対象 SHA のコード・テストと取得できた実行結果で確認してください。設計と実装に差があれば Issue／PR に根拠と判断を残します。[Checklist](Checklist.md) と過去の検証レポートは、当時の計画や確認結果を参照するために使います。
- [AGENTS.md](AGENTS.md) はエージェント向けの共通入口です。[開発用 Skill](.agents/skills/middle-age-economy-development/SKILL.md) は小規模開発の手順を案内します。日次・週末実行の通知や報告期間は各自動化の実行指示に従います。

## 作業の流れ

1. 最新 main の SHA、[未解決 Issue](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues?q=is%3Aissue+is%3Aopen)、[進行中の PR](https://github.com/sora-kisaragi/MiddleAgeEconomySim/pulls)（ドラフトを含む）、過去の関連 PR と検証ログを確認します。
2. 依頼された Issue を進めます。作業を選ぶ場合は、既存 Issue から独立して検証できるものを優先します。候補がなければ既存の提案をコード・テストと照合し、必要に応じて達成条件を絞った Issue を作ります。変更範囲や未マージの依存が重なる場合は先行作業と調整します。
3. 最新 main を起点に、用途に応じて `feature/`、`bugfix/`、`refactor/`、`chore/` 等のブランチを作成します。例は文書整備の場合です。

   ```bash
   git fetch origin main
   git switch -c chore/update-development-guide origin/main
   git rev-parse HEAD
   ```

4. 実装変更では再現テストを用意し、失敗、最小限の修正、既存テストの再実行の順に確認します。テストの実例は [エージェント間送金のテスト](tests/agent_tests/agent_transfer_test.cpp) と [日次統合テスト](tests/system_tests/daily_cash_cycle_test.cpp) を参照してください。
5. レビュー用 PR を `main` 宛てに作成し、関連 Issue と検証結果を記録します。日次開発の終了点はドラフト PR または検証結果の記録です。マージ等の一時的な許可は、指定された作業・期間にのみ適用します。

## ビルドと検証

[CI](.github/workflows/ci.yml) の標準環境は Ubuntu です。現行の [CMakeLists.txt](CMakeLists.txt) は `gcc-14`／`g++-14` の名前を指定し、C++17 を使います。[検証ログ](docs/reports/2026-11-11/verification.log) で確認済みの組合せは GCC 14.2.0、CMake 3.31.6、GoogleTest 1.14.0 です。手順はこの組合せを基準にします。別 OS、Clang、MSVC、CMake 宣言上の最低版での動作は個別の実行結果で確認してください。

チェックアウト済みのリポジトリのルートで実行します。異なるコミットや構成を比較する場合は、作業ツリーとビルドディレクトリを分けてください。

```bash
git rev-parse HEAD
g++-14 --version
cmake --version
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
```

GoogleTest 1.14.0 は [tests/CMakeLists.txt](tests/CMakeLists.txt) の `FetchContent` で取得します。取得に失敗した場合は、別途入手した同じ v1.14.0 のソースルートを絶対パスで渡します。CMake の取得用キャッシュとは独立したビルドディレクトリを使います。

```bash
cmake -S . -B build-local-gtest -DCMAKE_BUILD_TYPE=Debug \
  -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=/absolute/path/to/googletest-v1.14.0
cmake --build build-local-gtest --parallel 2
ctest --test-dir build-local-gtest --output-on-failure
```

GoogleTest を用意できず、`g++-14` が使える場合は、既存の CLI ソースを直接ビルドして動作を確認できます。

```bash
mkdir -p build-cli-only
g++-14 -std=c++17 -Iinclude src/main.cpp src/agent.cpp src/simulation.cpp \
  src/simulation_options.cpp src/personality.cpp src/settlement_service.cpp src/settlement_journal.cpp src/run_output.cpp src/run_report.cpp \
  -o build-cli-only/MiddleAgeEconomySim
```

以下は標準ビルドの CLI 確認例です。ローカル GoogleTest を使った場合は `build_dir=build-local-gtest`、直接ビルドの場合は `build_dir=build-cli-only` に変更します。実行ファイルと CSV の出力先に同じディレクトリを使います。

```bash
build_dir=build
"$build_dir/MiddleAgeEconomySim" --help
"$build_dir/MiddleAgeEconomySim" --scenario balanced --days 3
"$build_dir/MiddleAgeEconomySim" --scenario shortage --days 3 --csv "$build_dir/shortage.csv"
"$build_dir/MiddleAgeEconomySim" --scenario oversupply --days 3
"$build_dir/MiddleAgeEconomySim" --days 0
```

3日間の指数の期待値は順に `100, 100, 100`、`110, 120, 130`、`90, 80, 70` です。正常系は終了コード0、CSVはヘッダと完了した3日分、`--days 0` は非0を確認します。CLI のみ確認した場合は CTest 未実行と記録します。フェーズ1の CMake 設定ではコードカバレッジ収集が無効です。テストの合否・件数、レビュー結果、カバレッジ計測は別々に記録します。

## コードレビューの観点

- **資金と在庫** — 給与・購入・徴税・補助金・融資では支払側と受領側を確認し、日次の総資金を比較します。在庫は生産・出品・購入・消費を追い、売り手付き取引で資金と商品が対応することを確認します。失敗時の双方の残高・在庫・履歴を、対象 API の契約に沿って検証します。
- **入力と数値境界** — 不正商品名、0以下の注文数量、負の価格や在庫、満足度の範囲、資金不足、加算・乗算・型変換の上限を確認します。失敗が明示的に検出できることと、事前検証の失敗で状態が変わらないことを確認します。
- **日次価格と観測** — 同じ日の約定価格を固定し、商品別に供給・有効な需要を集計します。在庫不足の有効な購入希望、持越在庫、重複出品、整数丸め、翌日価格を確認します。固定バスケットの基準と前日比、CSVに記録された完了日を照合します。
- **失敗の伝播** — 通常の不成立と日次処理中断を区別し、日次入口の戻り値、CLIの終了コード・標準エラー、中断日の観測行の有無を確認します。状態変更後に起きた例外の扱いは既存 API の契約を確認します。

## PR と作業記録

- PR には、作業日（JST）、関連 Issue、達成条件、変更内容、対象 SHA、検証環境・コマンド・終了コード・テスト件数と結果、ログの場所、未検証項目、残作業を記録します。実行できなかった場合は理由と実行できた確認を記録してください。
- 日次のコード変更では新規サブエージェントに対象 SHA を渡し、独立レビューを行います。対象の一致、テストまたは CLI の再実行、指摘と対応を記録します。GUI を変更した場合はスクリーンショットを含めます。重大な不具合や検証失敗は解消までレビュー待ちとします。
- レビュー待ちとマージ済みは GitHub の状態で確認します。検証だけ完了した場合は対象 SHA と実行結果を残し、取得できなかった実行履歴は未確認として扱います。

## コミュニケーション

### 質問や議論
- 技術的な質問や議論は[Issues](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues)で行ってください
- より詳細な議論が必要な場合は[Discussions](https://github.com/sora-kisaragi/MiddleAgeEconomySim/discussions)を利用してください

### コードレビューのエチケット
- 建設的なフィードバックを心がける
- 具体的な改善案を提示する
- レビュー依頼から3営業日以内に返信する


## 商品所有APIの移行（#45）

日次処理の呼出元は、登録簿・商品カタログ・期首在庫からRuntimeGoodsを作成し、
同じ台帳を人物・事業・市場へ接続してください。main.cppとRuntimeGoodsTestに実例が
あります。公開simulateDayは未接続の旧処理へフォールバックしません。
Business.stockとPerson.inventoryは初期設定専用であり、接続後の残高は
Business.goodsStock/RuntimeGoods.balanceで照会します。生産・加工・移転・消費・廃棄は
共通コマンドを使います。市場出品はlistOwner、売買は登録済み両主体のtransactです。
匿名Market.sell/buyとBusiness.sellは拒否のみを返します。Agent.directTradeは下記#47の公開済みQuoteへ接続します。
旧成功テストの補助はtests/owned_market_fixture.h、実日次試験はowned_day_fixture.hで
登録主体と実台帳を作ります。製品の境界検証はテスト補助を通さず製品APIを直接呼び、
資金・双方の在庫・履歴の不変を確認してください。


## 現金APIの移行（#44）

期首のAgent.moneyは、RuntimeGoodsを構築するときに登録AccountId別Moneyへ一度だけ
配分してください。接続後はAgent.cash()で照会します。moneyの再代入は実行時残高を
変更しません。現金移転は両主体を同じ台帳へ接続したtransferMoneyTo、複数受取先は
RuntimeGoods.transferManyを使います。addMoney、相手不在payWorkers/updateDaily、
未接続transferMoneyToでは経済処理を実行できません。日次給与・税・補助・融資・
市場売買は共通台帳を使用します。テストではcash_fixture.h/owned_day_fixture.hの
固定初期配分を使い、資金を後付けで追加せず必要な相手から移転してください。


## 道具APIの移行（#46）

道具商品はGoodsSetup.tool_productsへ初期耐久を登録し、期首保有はToolRecordで渡します。
同じ商品のbalancesは使えません。通常商品と同じgoodsBalance/RuntimeGoods.balanceで
未廃棄ID件数を照会できます。商品生産・加工出力・TradeCommand売買は個別IDへ接続済みです。
装備/保管/摩耗はToolCommandまたはRuntimeGoods.operateToolを使い、ToolIdとownerを指定します。
使用済み/装備中の品を売る、汎用商品消費で道具を消す、独立数量を設定する操作は拒否されます。
道具台帳/履歴の読出しはコピーです。試験例はtool_lifecycle_test.cppを参照してください。


## 貸付APIの移行（#52）

LoanProvider.contract_rate_basis_pointsは30日契約全体の整数利率です（500=5%）。
provideLoanは正本のLoanRecord作成と送金を同時に行います。activeLoans()と
RuntimeGoods.loans()/loanHistory()は値コピーで、変更しても確定済み契約は変わりません。
Agent.requestLoan(float)は拒否するため、整数利率のrequestLoanBasisPointsまたは
LoanProvider.provideLoanへ移行してください。浮動小数点を暗黙にbpsへ変換しません。
RuntimeGoods.beginDayが利息を日初計上します。利息計上は回収送金ではありません。
旧collectInterestの未実装探索や、別vectorを直接更新する経路はありません。
検証例: loan_ledger_test.cpp（実31日経路を含む）、loan_test.cpp（整数利息境界）。


## 返済APIの接続（#53）

実simulateDayは日次の生活支出等の後でRuntimeGoods.repayDueLoans()を呼びます。
独自driverも同じ入口または借手をactorとするLoanRepaymentCommandを使ってください。
返済は借手口座限定で、owner家計からの自動肩代わりを行いません。LoanProvider.grace_daysは
契約作成時の猶予（既定7）です。LoanRecordの総発生利息と未払利息は別項目です。
activeLoans()は未完済/未免責だけを返し、過去契約はRuntimeGoods.loans()/loanHistory()で参照します。
LoanEntryのStateChangedは前後状態、WrittenOffは元利別免責額を保持します。
例外/再送時の原子性、期日31/延滞32/最終回収38、猶予0、元利の保存式はloan_repayment_test.cppを参照してください。


## 売買APIの移行（#47）

売手はQuoteを公開し、買手はQuoteId・数量・支出上限・部分約定可否でTradeCommandを実行します。
Market.publishQuoteで店舗別提示価格、transactOrderでBusiness購入と部分約定を指定できます。
従来のPerson向けtransactも同じ決済へ入り、全量成立時だけtrueです。部分成立を扱う呼出元は
型付き結果のstatus/filled_quantity/amountを確認してください。

家計販売は登録店舗を持つBusinessだけです。既存fixture/CLIの直売店も店舗を登録しました。
生産主体のQuoteはWholesaleまたはProducerInputを使います。原材料の商人からの補充は
ProducerInputへ含め、家計から生産者への直接購入は許可しません。

参考価格はQuote/約定価格と別です。公開済み提示は日中に改変できません。
Agent.directTradeは既存Quoteと単価上限だけを使い、独自の売手価格を作りません。
旧PaidGoods付きCashTransferCommandは拒否します。新規経路の例はquoted_trade_test.cpp、
旧APIからの移行例はpaid_goods_test.cpp/tool_lifecycle_test.cppを参照してください。


## 購入意思と注文API（#48）

FoodIntentCommand（Person・共通食料換算）またはProductIntentCommand（Person/Business・商品数量）で
当日の必要量/予算/物理上限を一度だけ固定してください。食料はGoodsSetup.food_unitsに正の整数換算を設定します。
同じ日/主体/用途の必要量を店舗ごとに作り直すことは拒否されます。食料商品をPersonの商品用途にして迂回できません。
PurchaseOrderCommandは観測Intent版とQuote版を指定し、再探索時は最新の残必要量/予算/版を読み直します。
API例はpurchase_intent_test.cpp。GatewayのsubmitOrderも同じ入口を使います。

RuntimeGoods.openFoodIntent/openProductIntent、Market.placeOrder/transactOrder/cancelOrderが実処理へ接続済みです。
既存のtransact/Agent.directTradeも、該当Intentがある場合は同じ制限を使います。現物は不可分単位を丸ごと移し、
充足だけを残必要量で上限処理します。取消は未成立残量だけで、成立済み代金は返しません。
新しい独自driverではfood_unitsを指定し、初期値のPerson.inventoryを実行時残高として使わないでください。
実simulateDayは手持ち食料を控除して同じ食料Intentで小麦/パンを探索し、1食の現物消費へ接続します。

## 出資・利益分配APIの移行（#54）

一般のtransferMoneyTo/transferManyは家計側の送金に限定し、事業向けの出資や
事業・金貸・政府からの一般支払には使いません。所有者から登録事業への追加資金は
`owner.contributeCapital(&business, amount)` を使い、払込資本と現金を同時更新します。
事業の日初留保額は任意の `working_capital_reserve` に設定します。省略は前の留保の継承で、
明示的な0と区別します。分配は
`business.distributeProfit(gross)` で利益・現金・留保・期限到来債務・同日成功済みを照合します。
給与、売買、融資/返済、政府予算はそれぞれの専用入口を使ってください。
出資返還・汎用持出し・家計の自動立替は無効です。家計/事業間や制度主体を経由する
無償のGoodsFlow Transferも拒否します。原価付きの事業間物流と家計間移転だけを残します。

## 日次12段階への接続（#55）

日次driverは `DailyPhase` の1〜12を順に通し、人物・事業をActorId昇順で処理してください。
RuntimeGoodsの生産・購入意思/注文・消費・融資には該当phaseを渡します。家計購入は8、
食事は9、返済は10、分配は11、翌日価格と労働枠失効は12です。phase 9の食事結果は
次の日のphase 1へ渡し、当日の能力を書き換えません。

`--timeline` はDAY_STARTED、12件のPHASE_ENTERED、DAY_COMPLETEDを日ごとに出力します。
同じ設定の再実行ではtimelineと日次CSVを両方比較してください。これは診断出力であり、
永続ジャーナル、DayCommitted、途中再開は#56の入口を使います。
