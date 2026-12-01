# Issue #53 元利返済・延滞・免責

2026-12-01 JST。基点main `bcd0489e797eed9f4bed82f33c090cf15edd221e`。
コード/独立レビュー対象 `949774116602599ec6fa44176df1cec1d577b2dc`。
開始記録17:55:37 JST。関連 https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/53

借手自身の口座から期日・LoanId順で利息→元本を回収し、最終回収後の残債は現金を動かさず免責する。
LoanRecordを両側共通の正本とし、元利の発生・回収・免責・残高の整数保存式を毎成功時に検査する。
実simulateDayへ返済段階を接続し、延滞/免責後の新規借入も拒否する。

## 全受入条件

| 条件 | 達成根拠 |
|---|---|
| 開始1→期日31/延滞32/最終回収38、猶予0 | 契約にgrace_days（既定7）固定。日初の状態計上と返済時の当日照合で境界を判定。StateChangedに前後状態を記録。猶予0は31日目の回収後に免責。実39日日次も全境界を照合 |
| 利息→元本の部分返済、負残高/肩代わりなし | LoanRepaymentCommandのactorは契約上の借手。借手口座の現金以内で利息、残りを元本へ。複数契約を期日/LoanId順で処理。owner家計2000を維持する廃業事業fixtureも成功 |
| 免責で現金不変、債権債務同額消去 | 最終回収の送金と別に、WrittenOff記録で元利別免責累計へ移し残債を0にする。両側は同じLoanRecordを参照。免責自体は送金なし。実メモリ確保失敗と再送で二重回収/二重免責なし |
| 元利それぞれ発生/回収/免責/残高の式一致 | P0=元本回収+元本免責+元本残、総発生利息=利息回収+利息免責+未払を毎成功コマンドで完全一致。総発生と未払を分離し、回収済利息を翌日再計上しない。元利合計がINT64_MAX超でも分離処理 |

全条件達成・残条件なし。実行期間終了だけで免責する処理はない。
延滞残債中・免責後は新規借入を拒否し、完済済み契約だけを理由には拒否しない。
正式な日次12段階の全面結合は#55/#71、永続化は#56。

## 実装・接続

- LoanRecordのActive/Due/Overdue/Repaid/WrittenOff、grace_days、元利回収/免責累計、総発生利息を追加。
- LoanRepaymentCommandを同じCommandId名前空間・候補状態・保存結果へ接続。全対象契約の回収/免責/現金/履歴を一括公開。
- 廃業事業も正本と口座を保持し、その債務返済は許可。他の稼働停止判定を迂回する一般送金は許可しない。
- RuntimeGoods.repayDueLoansを実simulateDayの生活/生産/政府支出後、日末監査前に接続し、借手ActorId順のphase10で実行。
- activeLoans()は未完済/未免責のコピー、loans()/loanHistory()は完済/免責を含む履歴参照。
- HLD/LLDの旧Loan/LoanProvider図を現行項目へ更新し、返済・元利保存式・移行手順を追記。

## 検証

Linux/GCC14.2.0/C++17/CMake3.31.6/GoogleTest1.14.0。
CMake/CTest実体は `/workspace/scratch/e3a57066464d/cmake-runtime/cmake/data/bin/`。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug \
  -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=/workspace/scratch/43766858b273/googletest
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
git diff --check
```

configure/build/CTest終了0、差分検査成功。**309/309成功**（基点300＋新規9）。

```text
100% tests passed, 0 tests failed out of 309
Total Test time (real) = 1.63 sec
```

新規試験は境界日、猶予0、部分元利、期日/ID順、廃業事業/家計分離、完済後再借入、
期日前/不正controller拒否、最終回収/免責の故障と冪等性、実39日日次。
#52の実31日試験は、満期日に回収済み利息と未払利息を区別するよう移行した。
新規試験のdangling-else警告はブレースを付けて解消した。

CLI4シナリオ各3日をCSV/timeline付きで実行し全終了0。
日数・指数（相対誤差1e-12）・整数現金を照合。
balanced100/100/100、shortage約110/120/130、oversupply90/80/70、demo約93.3333/86.6667/80。
現金7000/demo8000は全日維持。不正days0は終了1。
標準balancedの実365日も完了365行・全日現金7000。正式100人村の完成判定とは区別する。
ログ `/tmp/1201-repay-{config,config2,build,build2,build3,ctest3}.log`、
`/tmp/1201-repay-cli-results.json`、`/tmp/1201-repay-balanced365.{csv,stdout,stderr}`。

## 独立レビュー

新規担当が9497741を別archiveから新規ビルドし、貸付/返済/算術23/23成功。
作業側buildの全CTestも独立再実行309/309（別ソースの全体再ビルドとは区別）。
別CLI4シナリオ各3日で指数・CSV・現金を確認、不正daysは終了1。
独自probeで最大元本と非ゼロ利息（元利合計がINT64_MAX超）、部分利息回収後の再計上防止、
廃業事業の自己口座返済とowner家計不使用を確認。
複数契約の最終回収＋免責で実operator new故障を21箇所へ注入し、現金・契約・履歴・版・結果の
保全と再送冪等性を確認。重大指摘なし、全4条件達成と判定。
ログ/再現ソース `/tmp/repayment53-review/` のbuild.log、tests.log、full-ctest.log、probe.cpp、probe.log、cli-build.log、cli-results.json。
別OS/コンパイラ・ASan・カバレッジ・永続化障害は未検証。GUI変更なし。

公開tree一致と公開CI成功を確認した後にマージ・Issueクローズし、結果と終了時刻をPRへ記録する。
