# #229：既定の仕入方針と商品間の予算配分を揃える（2026-12-27 JST）

[事前登録 #229](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/229)。
[修正前の局所対照 #227](issue-227.md) では、採算不適格な小麦が仮予算7を占め、実支出をしないのに
適格なパンへ配分が回らなかった。これは既定方針での候補適格性と、実行前の予算計画の不一致だった。

基点 `cdf97e539d626d5ed9f0989b9264d90dd03bd9bc`。段階7の既定方針専用モードだけで、
現在の提示を注文候補と同じマークアップ比較にかけてから、予算を配分する。実提示の時刻と卸現物、
既存の不足率順、留保、確定上限、出入庫の取扱、共通決済は引き続き既存経路で判定する。
日末の予測も、共通契約を用いた別の方針の注文候補も、従来の予算モードに留める。
仮配分後の棄却全般を動的に再計画したり、価格・閾値を調整したりする変更ではない。

修正前のテスト専用コミット `0f4746e0a8bb7fac613267e67a9f3f849ad00904` では、
実日次の基準で小麦予算7・パン予算0・パンの仕入0、確定Choiceは小麦の意図と `pass`。
パンが予算7を得て仕入1になることを照合する回帰試験は 0/1（終了1）だった。
卸非提示と小麦が採算を満たす比較を読み替えず、同じ試験を修正後に実行する。

## 修正後の確定記録

| 条件 | 小麦／パンの予算 | 小麦／パンの実仕入 | 店支払／末現金 | 店末小麦／パン |
|---|---|---|---|---|
| 小麦は卸7・小売7 | 0／7 | 0／1 | 7／10 | 0／2 |
| 小麦の卸提示のみなし | 0／7 | 0／1 | 7／10 | 0／2 |
| 小麦だけ小売8で採算適格 | 7／0 | 1／0 | 7／10 | 1／1 |

基準の小麦意図は作られず、パンの意図と約定だけが確定した。診断ON/OFFで正本がバイト一致し、
日次を4回確定して労働2・取扱上限と現金・各商品の在庫を実台帳で照合した。
採算率とちょうど一致する候補への配分と翌日予測用の従来モードを境界テストで確認し、
共通注文における別方針の採算不適格注文が有効である既存テストも維持した。

回復窓の集計5行と40日分の食料・現金・在庫・補充等の記録値は修正前と一致した。
#225の4セル、#220の6セルは、採算不適格なセルで有効仕入予算が0になった点以外の記録値が一致した。
留保控除後の資金と物理的な取扱の照合は継続した。取引をしない意図だけではF8の成立取引・在庫不足の
有効注文残は変わらない。ただし、今回のように適格商品の取引が成立すればその観測需要は変わり得る。

V：実装の予算と既定方針の適格性が一致し、現金・現物・決済の保存、観測の非干渉を確認した。
S：変更はこの局所条件でパンの補充を回復した。食事や分布の改善を受入条件にはしない。
M：翌日以降の複数商品計画、長期の容量変化・家計格差、旧B0への原因帰属、正式評価は未実施。
旧B0 V10/10・S0/10と閾値を維持した。別条件の残作業は、採算適格でも取扱や注文上限で約定しなかった場合に、
余った予算が他商品にどう作用するかの切り分けである。

## 再現と独立レビュー

実装・試験コミットおよび埋め込まれたCLI revisionは `839747f7f4046779b0a1ce4c1a34832976961027`。
GCC 14.2.0／C++17 Debug／CMake 3.31.10／Ninja 1.13／GoogleTest 1.14.0。

| 実行 | 結果 |
|---|---|
| `cmake --build BUILD -j6` | 150ステップ、終了0 |
| `BUILD/tests/unit_tests --gtest_filter='MerchantHandlingTest.ObservesBudgetRoutingBetweenTwoProductsInACommittedDay:MerchantPolicyTest.EligibleBudgetSkipsBelowThresholdAndIncludesExactBoundary:EwiRecoveryTest.*'` | 9/9、7.229秒、終了0 |
| `ctest --test-dir BUILD -j5 --output-on-failure` | 544/544、40.15秒、終了0 |
| `MAES_SIMULATOR=BUILD/MiddleAgeEconomySim python3 -B -m unittest discover -s tests/validation -v` | 実CLI検証46/46、14.793秒、終了0 |
| `BUILD/tests/unit_tests --gtest_filter='MerchantPolicyTest.*:MerchantHandlingTest.*:EwiRecoveryTest.*:F8DemandHistoryTest.*:ConfiguredVillageTest.*:HouseholdCirculationTest.*:PlannedEmploymentTest.*:CirculationLifeTest.*:LocalInputAllocationTest.*:UpstreamSupplyObservationTest.*'` | 独立43/43、10スイート、11.007秒、終了0 |

独立レビューで差分・GCC厳格構文も検証した（既存EWIの `dangling-else` と `dangling-reference` のみ
基点にも同じ警告があることを確認し、エラー扱いから除外。候補に新しい警告なし）。重大な残指摘なし。
独立CLIの `--scenario village-control --days 4 --csv … --journal …` は終了0でCSVはヘッダ＋4行。
`--scenario village-control --recover-journal …` は終了0、確定日4・未確定日なし・部分末尾なし（629レコード）。
回復側でシナリオ指定を省いた最初の試行は、別シナリオのジャーナルを拒否して終了1だった。
ログは `issue229-{red,green-configure,green-build,target,ctest,python}.log` と
`issue229-review-839747f-{strict,target,ewi-warnings}.log`、独立CLIログ一式。GUI変更なし。
