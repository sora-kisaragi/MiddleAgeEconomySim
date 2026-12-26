# N1：食事と翌日の労働・所得・再購入を同じ実日次で照合

2026-12-27 JST。[Issue #201](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/201) と
[研究計画のN1](../../../wiki/Village_Research_Plan.md)。着手 00:52 JST。基点は
`c9f9e641ff627edc2306dd59eaab1ef1d0b0684a`。未マージF8実装には依存しません。
最終の局所テスト・独立レビューのローカル差分は `16c42c0b2ccd0cf9120f75a086f514795504ad2a`。

事前にIssueに4セルと反証条件を記録しました。固定した4人村（seed 0）の対象者に
Day1だけパン1個（栄養2）を持たせるか、食料なしにしました。別因子のDay2求人は0／8枠。
対象者ID、性格、雇用主、順序、両群の現金、Day2の食料在庫は共通です。
資金・価格による違いを混ぜないため、Day2開始時に対象者の現金0・雇用主の現金100・店のパン1を照合しました。
Day2の店主には全セルで同じ無給労働1枠を置き、店の取扱は確保します。

最初のテストではDay2提示を13に上書きしていたため、独立レビューが前日確定価格の尊重を指摘しました。
初回実行（終了1）でも、日2の `intraday quote differs from the committed previous-day book` を確認しました。
これは製品の保護機能です。修正版の実行前に、全セル同じ店の期首簿価9と1枠賃金2に計画を修正しました。
Day1の通常の閉店処理で決めた価格9をDay2に受け継ぎ、上書きはしません。
薪・小麦・パンの新規生産、競合雇用、公費支援・ローン・分配をこの局所比較から外しています。

| Day1食事 | Day2求人 | 容量 | 有給割当 | 総賃金／所得税／手取 | 食料購入支出 | Day2食事 |
|---|---:|---:|---:|---|---:|---:|
| 欠食 | 0 | 4 | 0 | 0／0／0 | 0 | 0 |
| 充足 | 0 | 8 | 0 | 0／0／0 | 0 | 0 |
| 欠食 | 8 | 4 | 4 | 8／0／8 | 0 | 0 |
| 充足 | 8 | 8 | 8 | 16／1／15 | 9 | 2 |

Day1のいずれの条件でも当日容量は8でした。通常の `simulateDay` と `ConfiguredVillage::close`、
日確定を実行し、Phase 3の労働・賃金、Phase 8の価格9での実約定、Phase 9の消費、
日確定の生活記録と資金・在庫保存を照合しました。融資残高の発生はありません。
設定で決めた因果を先に結論にせず、求人ゼロの陰性対照でも両群に賃金・購入が生じないことを確認しました。

```bash
build/tests/unit_tests --gtest_filter='HouseholdCirculationTest.PreviousMealConstrainsNextDayPaidWorkAndFoodOnlyWhenJobsExist'
build/tests/unit_tests --gtest_filter='HouseholdCirculationTest.*:PlannedEmploymentTest.*:CirculationLifeTest.*'
```

最終テストはGCC 14.2.0／CMake 3.31.10／Ninja 1.13.0／GoogleTest 1.14.0、C++17 Debugで1/1成功。
最終差分を別担当が独立実行し、関連15/15成功（0.366秒、N1は0.275秒）、差分の空白検査は終了0、追加指摘なし。
全回帰・最新head CIの結果はPR本文へ記録します。GUI・製品コード変更なし。

今回の結果は、入力・固定条件が成立する場合のVの接続の確認です。経済全体の因果効果・外部モデル妥当性、
長期の窮乏・回復、既存B0 V10/10・S0/10、#78/#84/#184の状態は更新しません。
