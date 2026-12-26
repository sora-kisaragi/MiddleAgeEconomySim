# #225：卸・小売の利幅と店の実取扱枠（2026-12-27 JST）

[事前登録 #225](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/225)。
[#220](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/220) の正利幅の対照と、
[#222](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/222) の観測終了時の不足を受けた局所比較。
[研究の追加整理](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/a7c13c76b6cb4674eca72608cbdb57b60452eca6/docs/research/b0-markup-recovery-validity-2026-12-27.md)
は、利幅に適合しても別の制約で仕入れが止まる可能性を挙げている。本試験では既存試験との接続を優先して卸5を再利用し、
研究提案の限界値（小売8／卸7）と複数商品間の予算配分は未測定のままとする。

固定小売8、4人村・seed 0、同じ4日間の実日次を4条件で確定する。卸価格5／8はDay3日末から、
店主の提供労働1／0はDay4の雇用処理から適用する。補充計画は外さない。共通の賃金・税・
給付2・貸付3、期首現金と現物、補充目標1・固定予算上限20と、処置前の確定記録を照合する。
同じ卸値なら、店主の処置前となるDay3確定後もジャーナルがバイト一致することを確かめる。

予測は、店の労働枠があれば正利幅時は仕入れが成立し、利幅ゼロでは止まること、
労働枠がなければ正利幅でも仕入れ・販売が止まること。前者2点は経済結果として扱い、
予測が外れても、実処理と確定記録が整合する限り実装違反にしない。後者は取扱能力の契約で、
ゼロ枠で成立した取引、保存則違反、処置前の差は調査・修正対象とする。

## Day4の実測

| 卸／小売 | 店主労働：配分／消費 | 取扱残枠／補充候補数 | 有効仕入予算 | 卸在庫：期首→末 | 店の仕入数／支払 | 家計の購入数／食料充足 | 家計買う前→末現金／残債 |
|---|---|---|---:|---|---|---|---|
| 5／8 | 1／1 | 4／1 | 5 | 5→4 | 1／5 | 1／2 | 14→6／3 |
| 5／8 | 0／0 | 0／0 | 5 | 5→5 | 0／0 | 0／0 | 14→14／3 |
| 8／8 | 1／0 | 4／1 | 8 | 5→5 | 0／0 | 0／0 | 14→14／3 |
| 8／8 | 0／0 | 0／0 | 8 | 5→5 | 0／0 | 0／0 | 14→14／3 |

店の補充目標は全条件で1、期首／末店頭在庫は0／0。卸・店の期首現金は55・109。
価格差のある労働あり条件だけ、卸末現金60、店末現金112、店の売上8・売上原価5・粗利3。
他の3条件は卸55・店109で売上・原価・粗利は0。パン1を購入して食料2を満たすのは既存の栄養換算による。
4条件のDay3卸値指定前までの正本と、同じ卸値内のDay3確定後の正本は一致した。

V：全16日を確定。卸の現物・留保控除後の予算はどの群でも1個を買う条件を満たし、労働・仕入・販売・
食事・残債と現金および在庫の保存を実台帳で照合した。目標マークアップ856 bpに対し、卸5／小売8は
原価に対して60%（6000 bp）、卸8／小売8は0%。労働ありで卸8の群は候補数が1残り、労働なしで
卸5の群は取扱上限で候補数が0となる。S：仕入と食料の実測は事前予測と一致し、正利幅だけで補充は保証されない。
同じゼロ結果でも制約は異なる。両制約ありの群で、どちらの寄与が大きいかは分からない。
M：期首店頭在庫0・家計1人の局所比較であり、既存在庫の販売への独立効果や、所得分布・長期均衡・
固定小売の採否は判断しない。旧B0 V10/10・S0/10、通常CLIとモデル規則、正式評価と閾値を維持した。

## 再現と独立レビュー

基点 `10cb6aba871b57506701c35d28631edf7db8e78b`、検証した試験ソース `ef885797ff96c0f6d21991072d4e410b269cd7b6`
（試験blob `268ecca5b7dbab08f46b3b792e0c780cc6963772`）。GCC 14.2.0、C++17 Debug、CMake 3.31.10、
Ninja 1.13、GTest 1.14.0。ローカル依存は `-DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=...` で同版を指定。
設定時に埋め込まれたビルドrevisionは `eac61f57`。追加した予算・利幅4照合を含むTUからリンクした。
モデルの実行コードに変更はない。GitHub CIは公開コミットから構成する。

| 実行 | 結果 |
|---|---|
| `cmake --build BUILD -j6` | 全対象をビルド、終了0 |
| `BUILD/tests/unit_tests --gtest_filter='EwiRecoveryTest.SeparatesPositiveMarginFromCommittedHandlingCapacity'` | 対象1/1、終了0（4条件） |
| `ctest --test-dir BUILD -j5 --output-on-failure` | 542/542、49.02秒、終了0 |
| `MAES_SIMULATOR=BUILD/MiddleAgeEconomySim python3 -B -m unittest discover -s tests/validation -v` | 実CLIを使った検証46/46、16.240秒、終了0 |
| `BUILD/tests/unit_tests --gtest_filter='EwiRecoveryTest.*:MerchantHandlingTest.*:MerchantPolicyTest.*:PlannedEmploymentTest.*:ConfiguredVillageTest.*:HouseholdCirculationTest.*:CirculationLifeTest.*' --gtest_color=no` | 独立33/33、7スイート、8.158秒、終了0 |

ログは `issue225-{configure,build,first,ctest,python}.log` と `issue225-review-ef885797-target.log`（作業環境のビルド記録）。
独立差分・厳格構文検査に成功し、基点にもある2種の警告だけを厳格判定から除外。レビューで有効予算と
原価基準のマークアップを明示照合した。残る重大指摘はない。GUI変更なし。次の予備比較候補は、
複数商品の仮配分が採算不適格な卸提示に予算を残すかを、実日次で切り分けること。
