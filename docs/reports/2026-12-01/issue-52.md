# Issue #52 貸付と30日単利計上

作業日: 2026-12-01 JST。基点main: `3ed74586e47f9737577ff4f971cdc7468fe2319e`。
関連: https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/52
コード対象: `6354837`。最初の時刻記録は前Issueの整理と調査を含む17:34:24 JST。

貸付の現金移転・LoanId採番・単一契約・履歴を共通決済で同時確定する。
利率は30日契約全体の整数basis pointとし、開始翌日から累積利息の差額を日初に計上する。
実simulateDayのLoanProvider.provideLoanとRuntimeGoods.beginDayへ接続済み。
旧floatの送金だけの借入、変更可能な契約vector、未実装の借手探索による回収は撤去した。

## 受入条件

| 条件 | 根拠 |
|---|---|
| 現金総額不変、貸手不足で契約だけ作られない | LoanOriginationCommandが同じ候補に現金・契約・履歴・結果を構築しswap公開。不足・参照不正・政府/自己貸付を拒否。AfterDebit/AfterCredit/BeforePublishのbad_alloc試験で全状態不変を確認 |
| 当日利息0、翌日から30回の合計が一致 | start=s、due=s+30、初期利息0。日数kのI(k)=floor(P0*r*min(k,30)/300000)と前回額の差を計上。31日実日次と契約単体30回、再送/同日再計上、期限後不増を確認 |
| 小額利息が消失せず、上限検証 | P=101/r=500の30日総額5。商/余りによる二進乗算で積を直接64bitに作らず、P=INT64_MAX/r=500でも正確にP/20。利息結果上限超過、負率、期日上限を拒否 |
| 貸手/借手ID解決、債権/債務一致 | LoanIdを正本とするLoanRecordに両ActorIdと元本/利息を保持。人物/事業の借入に対応。同一レコードから両側の表示を生成。値コピーの変更で正本が変わらない |

返済・延滞・免責は#53、12段階の正式な貸付位置は#55/#71、永続化は#56の範囲。
既存日次では資金不足時の貸付位置を維持し、phase6の共通コマンドを使う。
利息はbeginDay直後のphase1で計上し、現金を回収したものとは扱わない。

## APIの変更

- `LoanRecord`に貸手/借手、元本、累積利息、bps、開始/期日/最終計上日、Active/Dueを保持。
- `LoanProvider.contract_rate_basis_points`は既定500。`activeLoans()`は正本からのコピー。
- `Agent.requestLoan(float)`は拒否のみ。整数の`requestLoanBasisPoints`または`provideLoan`へ移行。
- 旧Loanの可変フィールドをなぞる試験は整数の利息境界試験へ移行。既存貸付APIのテストも正本の契約を確認するよう更新。
- `SettlementResult.loan_id`で新規契約IDと再送結果を返す。共通CommandId空間で競合を検査。
- HLD/LLD/CONTRIBUTINGへ正本・算術・日次接続・移行手順を追記。

## 作業側検証

Linux/GCC14.2.0/C++17/CMake3.31.6/GoogleTest1.14.0。
CMake/CTestは `/workspace/scratch/e3a57066464d/cmake-runtime/cmake/data/bin/` を使用。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug \
  -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=/workspace/scratch/43766858b273/googletest
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
git diff --check
```

終了0。既存/移行後291件成功の後、新規契約試験9件を追加し **300/300件成功**。

```text
100% tests passed, 0 tests failed out of 300
Total Test time (real) = 1.63 sec
```

4シナリオ各3日をCSV/timeline付きで実行し、全終了0。日数・価格指数を相対誤差1e-12、
現金を整数で照合。balanced100/100/100、shortage約110/120/130、oversupply90/80/70、
demo約93.3333/86.6667/80。現金は7000、demo8000で全日一致。不正days0は終了1。
さらに標準balancedの実CLIを365日実行し、完了365行・全日現金7000を確認した。
これは正式な100人村の完成判定や凍結実験を代替するものではない。

ログ: `/tmp/1201-loan-{config,config2,build,build2,ctest-initial,ctest2}.log`、
`/tmp/1201-loan-cli-results.json`、`/tmp/1201-loan-cli-summary.log`、
`/tmp/1201-loan-balanced365.{csv,stdout,stderr}`。

## 独立レビュー

新規担当が6354837を別archiveへ展開し、新規バイナリで貸付/整数利息14/14成功。
作業側buildの全CTestも独立再実行し300/300成功（別ソースの全体buildとは区別）。
Python任意精度との20,470ケース（満期結果が表現可能な契約の各経過日と満期上限超過）で不一致0。
実operator new故障注入で貸付7箇所・利息計上10箇所の割当失敗に対し、
現金・契約・履歴・版・Command結果が全て未公開で保全されることを確認。
別ビルドCLIの4シナリオ各3日も指数・CSV・現金が期待どおり、不正日数は終了1。
重大指摘なし、全4受入条件達成・マージ後クローズ可能と判定。
ログ/再現ソース: `/tmp/loans52-review/` のtests.log、full-ctest.log、math-results.json、allocation.log、cli-results.json。

全条件達成・残条件なし。ユーザーの本日24時までの承認範囲で公開し、
公開tree一致・CI成功確認後にマージしIssueをcompletedでクローズする。
公開先端・マージ結果・終了時刻はPRに記録する。
別OS/コンパイラ・ASan・カバレッジは未検証。
