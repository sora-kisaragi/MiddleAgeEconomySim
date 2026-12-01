# Issue #51 累積所得税と政府予算

2026-12-01 JST。開始19:18:43。
基点main `6ae436a8ff46532895b3ac07ae4e01829544b70d`。
コード/独立レビュー対象 `f8b4e27b823757eccb141108f6cbf7759cefa9ee`。
関連 https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/51

## 受入条件

| 条件 | 実装・試験根拠 |
|---|---|
| 分割払いでも累積税一致、税額0でも標準更新 | 人物別の実行累積所得Y、累積税floor(Y×bps/10000)の差額。3+3+3と9を3333bpsで一致。税0の履歴と給与6+分配3+翌日給与1を1000bpsで累積税1 |
| 非所得を混ぜない | 給与と信頼済分配送金だけ共通課税。借入元本/出資/免責の非算入、実日次の事業売上と生活補助非算入を検証 |
| 現金・予算超過なし、同日税収の先取りなし | LaborDay Advanceの一度だけの日初現金から予算固定。税流入後の遅延freezeでも上限不変。公的給与grossを予算消費にして戻る税も再利用しない |
| 未支給記録・現金保存 | 生活補助→公的給与→事業補助、必要度・同順位日次巡回順。補助部分支給、公的給与1枠全額のみ。要求/支給/未支給を同時履歴化し、税/労働/予算とΣcash=M0を検査 |

Government一般送金と直接Employmentを拒否し、日初計画・phase2支出へ限定。
旧残高collectTaxと随時implementPolicy("subsidy")は拒否専用に移行。
LLDの旧累進/法人/取引税案・残高閾値・税率随時変更の記述も採用規則へ更新。
実simulateDayから旧自動補助・残高課税を除き、事前設定計画と源泉徴収へ接続。
税率はFiscalSetupで実行内固定し、Government.tax_rateはDay0入力に限定。

分配送金部品IncomePaymentCommandはphase11でBusiness→登録所有者のみを扱う。
分配可能利益・留保・期限到来債務の承認#54、実日次の分配・全12段階結合#55は後続。
本部品単独を正式な分配判断APIとはしない。永続化#56も本Issue範囲外。

## 検証

Linux/GCC14.2.0/C++17/CMake3.31.6/GoogleTest1.14.0。
使用CMake/CTest実体 `/workspace/scratch/e3a57066464d/cmake-runtime/cmake/data/bin/`。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug \
  -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=/workspace/scratch/43766858b273/googletest
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
git diff --check
```

全コマンド成功。366/366（基点350＋新規16）、CTest1.87秒。
既存の残高課税・予算外補助の期待を新仕様へ移行。
貸付/売買試験で一般送金を試す資金提供元は政府から家計/金貸へ変更し、政府予算の迂回を許さない。
新規試験は累積端数・再送、翌日持越、100%/0%/最大整数、課税標準overflow、
融資/出資/免責の除外、優先順位/必要度/巡回、部分補助/全額公的給与、後入税収、
予算再設定/直接送金迂回の拒否、給与・計画故障、所有者以外分配の拒否、廃業後未支給、
実simulateDay2日と生活補助非課税を含む。

CLI4シナリオ×3日すべて終了0、各3行、全日の価格指数・総現金が期待値一致。
balanced100/100/100、shortage110/120/130、oversupply90/80/70、
demo93.3333333333333/86.6666666666667/80。現金前3種7000/demo8000。days0非0。
純粋税分割関数はINT64_MAXを含む固定125＋seed51乱数20000、計20125例をPython任意精度整数の
floor式と比較し、net/tax/cumulative-taxが全一致。
ログ `/tmp/1201-tax-{config,build,tests}.log`, `/tmp/1201-tax-cli-*`,
`/tmp/1201-tax-math.json`、検査器 `/tmp/tax51-math.cpp`。
GUI変更なし、他OS/コンパイラ、カバレッジ率、永続化は未検証。

## 独立レビュー

新規review_fiscal51が対象f8b4e27を独立レビューし、未解消指摘なし。
全366件・4シナリオ×3日の価格/現金・days0拒否を再実行した。
実operator-new故障は給与19・予算凍結26・政府支出28・分配17、計90箇所で
現金・税・枠・予算・履歴・状態版・CommandId結果の部分公開なしと再試行成功を確認。
累積税10万組を独立128-bit整数計算と照合し全一致。
INT64_MAXの政府予算・公的給与・100%税でも同日予算の再利用不可を確認。
記録 `/tmp/fiscal51-review/`、独立検証ソース `probe.cpp`。

## 公開・マージ

ユーザーの本日24時JSTまでのpush・PR・検証とレビュー後マージ許可を適用。
報告追記後の同一treeを公開し、PR CI成功を確認してからマージする。
公開head・CI実行・マージSHA・完了時刻はPR/Issueに確定値で記録する。
