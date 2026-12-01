# Issue #50 前払賃金と労働枠

2026-12-01 JST。開始19:02:03。
基点main `69b319ce0d23a9929c59d2f15868fe8a61465230`。
初回コード/レビュー対象 `9a18556a0dc70f272568b34469113b14912310e1`。
最終コード/独立レビュー対象 `5bfc1f0293fe34d8b7a1703f206656cec1a04bf0`。
関連 https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/50

## 受入条件と実装

| 条件 | 根拠 |
|---|---|
| 資金不足なら現金・枠とも不変、未払賃金なし | EmploymentCommandが賃金引落/受取と人物別枠を同じ候補状態で確定。資金不足、能力不足、故障時に双方を破棄 |
| 複数雇用・生産で能力を重複使用できない | 当日人物別入力能力から全雇用主への累積grantedを控除。事業主無給就労にも同上限。Recipe/一次生産は残枠を消費し、使用後に人物能力を復元しない |
| 原料不足でも賃金を返還・減額しない | 加工不成立は加工候補だけ破棄。前払賃金と未使用割当は確定済のまま。日末失効も賃金を返さない |
| 翌日の未使用枠失効、無料繰越なし | phase12 Closeと翌日Advanceの両方で旧残枠をExpiredとして記録。翌日の能力は新規割当なしでは生産に使えない |

全条件を検証。人物能力は算出済み入力Person.labor_capacity（既定1）を使う。
前日の食料状態からの正式能力算出は#64、源泉徴収は#51、正式商品別生産係数は#67、
12段階全体の結合は#55に残す。現行daily_productionは1生産batchとして1枠を使用。
GoodsSetup.laborは明示的なworker_capacityを持つDay1事業主就労だけを許可し、匿名枠を廃止。
CLI日次も雇用→生産→日末失効を同じ決済へ接続。

## 作業側検証

Linux/GCC14.2.0/C++17/CMake3.31.6/GoogleTest1.14.0。
CMake/CTest実体 `/workspace/scratch/e3a57066464d/cmake-runtime/cmake/data/bin/`。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug \
  -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=/workspace/scratch/43766858b273/googletest
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
git diff --check
```

最終全コマンド成功、350/350（既存337＋新規13）。CTest2.08秒。
新規試験は前払・再送、資金不足、複数雇用と事業主、原料不足、消費と能力非復元、
日末/Close省略時の翌日失効、同日能力再設定禁止、給与・消費・失効の故障、
bootstrap制限、実simulateDayの能力0/1を含む。
既存MaximumAggregateStockの期待は、1人が2事業で同時生産できない仕様に合わせて更新。
既存加工fixtureには明示的所有者能力を設定。日末後のAPIは翌日へ進めるか時刻拒否を検証。

CLI4シナリオ×3日すべて終了0、各3行、全日の価格指数・総現金一致。
balanced:100/100/100, shortage:110/120/130, oversupply:90/80/70,
demo:93.3333333333333/86.6666666666667/80。
総現金は前3種7000、demo8000。--days0は非0。
初回コード9a18556でbalanced365日も終了0、365行、全日7000。
最終コードでは全350件と4シナリオ×3日を再実行した。
長期実行は回帰試験であり、村版完成や正式100人実験の証拠とはしない。
ログ: `/tmp/1201-labor-{config,build,tests}.log`,
`/tmp/1201-labor-cli-*`, `/tmp/1201-labor-365.{csv,stdout,stderr}`。
GUI変更なし。カバレッジ率未計測。他OS/コンパイラ、永続化未検証。

## 独立レビュー

新規review_labor50が初回/最終SHAを独立確認。最終350/350と4シナリオ×3日を再実行。
P2を1件検出: RuntimeGoods.moveが不正なProduction入力でも事業主枠を先に割当していた。
ゼロ数量・負数・未知商品・未割当の正常数量について枠/能力/履歴不変の回帰試験を追加し、
暗黙割当を削除。実ドライバーは従来からphase3で明示的に割当済み。
最終5bfc1f0で再レビューし、未解消指摘なし。

独立probeは実operator-new故障を給与15/生産20/失効18箇所に順次注入し、
資産・枠・履歴・状態版・CommandId結果の非公開と再試行を確認。
個人能力INT64_MAX、雇用主合計overflow拒否、INT64_MAX枠の正確な消費、
Government雇用も検証。記録 `/tmp/labor50-review/`。

## 公開・マージ

ユーザーの2026-12-01 24時JSTまでのpush/PR作成/検証・レビュー後マージ許可を適用。
本報告追加後の同一treeをGitHubへ公開し、PRのCI成功を確認してからマージする。
公開SHA・CI実行・マージSHA・完了時刻はPR/Issueに確定値で記録する。

訂正（2026-12-01、#54作業時）: 上記「食料状態からの正式能力算出は#64」は#62の誤記です。#64は求人と前払雇用の生産計画への接続です。実装・検証対象のSHAおよび結果は変更していません。
