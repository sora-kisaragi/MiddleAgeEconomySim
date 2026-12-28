# #234：確定補充目標を段階7の仮予算に反映する（2026-12-27 JST）

[事前登録 #234](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/234)。
[#232の修正前証拠](issue-232.md)は当日の仕入を通した局所診断で、採算が合っていても確定目標0の小麦が
仮予算を押さえ、パンを仕入れられなかった。本修正は採算判定を含む既存の仮予算配分より前に、確定目標を
当日の販売可能在庫と照合する。同じ不足を不足率順、商品別の予算と候補数量に使う。確定目標が未指定なら
予測目標を使い、販売用の取扱枠と日末の予測は従来どおり。留保、確定予算上限、卸在庫、決済も既存処理を用いる。

基点は `328e0b47eacde8bb4cc278947e017fd50064ac88`。seed 0・4人村の同じ実日次を用い、
確定目標0／小麦卸非提示／目標1／診断OFF、および別の期首資金で高い目標2／未指定／上限7の計7日を比較する。
採算対照 #229 と同じ実環境の確定・監査を繰り返す。期首条件は同一資金の群内でジャーナルを比較する。
食事や長期の経済改善を合否には含めない。

## 修正前の再現

回帰テストのみのコミット `55adab283640f972b5b59d218623be6514c12dd8`。GCC 14.2.0／C++17、
CMake 3.31.6、GoogleTest 1.14.0。CMakeのDebug構成と同じ版のローカルGTestで `unit_tests` をビルドした。
`unit_tests --gtest_filter='MerchantHandlingTest.ObservesBudgetRouting*:MerchantHandlingTest.FundsIncreasedRestockTargetWithoutExceedingConfirmedBudget'`
は終了1（1成功・2失敗）。目標0では小麦仮予算7・パン0で両方とも未約定。目標2では小麦とパンに各7が残り、
各1個を仕入れた。既存の採算回帰は成功した。[#232の固定版の報告](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/328e0b47eacde8bb4cc278947e017fd50064ac88/docs/reports/2026-12-27/issue-232.md)はそのまま保存している。

## 修正後の確定結果

| 小麦の確定目標・条件 | 小麦／パンの有効予算 | 小麦／パンの実仕入 | 店の支払／末現金 |
|---|---|---|---|
| 0・卸提示あり | 0／7 | 0／1 | 7／10 |
| 0・小麦の卸提示なし | 0／7 | 0／1 | 7／10 |
| 1・卸提示あり | 7／0 | 1／0 | 7／10 |
| 0・診断OFF | 記録なし | 0／1 | 7／10 |
| 2・留保後資金14 | 14／0 | 2／0 | 14／10 |
| 未指定・留保後資金14 | 7／7 | 1／1 | 14／10 |
| 2・確定予算上限7 | 7／0 | 1／0 | 7／17 |

V：段階7の提示、労働、仕入意図、決済、現金・現物の収支を確定台帳で照合。診断ON/OFFの確定ジャーナルは
全バイト一致。確定目標0では不足率順でパンが先になり、パンの入庫後に小麦を見た時点の残り取扱枠は7となる。
診断で計算する予測目標は引き続き小麦1・パン2。これは計画の照合値で、実際の取引は上の確定台帳から取得した。

S：事前登録したすべての局所比較で、確定目標が示す不足と実仕入が揃った。EWIの修正前後の出力を照合し、
回復窓集計5行・実日次40行・取扱と利幅4行・卸価比較6行はすべて同じだった。
M：この結果から長期の資金・資産分布や、前日の複数商品目標の生成は判定しない。
旧B0 V10/10・S0/10、正式評価・判定閾値は維持した。採算も確定目標も満たした商品が他の制約で約定しない場合の
残予算再配分は今回の対象外。

## コマンドとレビュー

修正と試験のコミットは `31745f2e684645c9d6f4b5e0595be58c8f3f2ad0`。GCC 14.2.0／C++17 Debug、
CMake 3.31.6／GoogleTest 1.14.0。赤・緑を別作業ツリー・別ビルド先で構成し、緑のCLIの埋込revisionを照合した。

| 実行 | 結果 |
|---|---|
| `cmake -S . -B BUILD -DCMAKE_BUILD_TYPE=Debug -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=...`、`cmake --build BUILD --parallel 4` | 構成、ビルドとも終了0 |
| `BUILD/tests/unit_tests --gtest_filter='MerchantHandlingTest.ObservesBudgetRouting*:MerchantHandlingTest.FundsIncreasedRestockTargetWithoutExceedingConfirmedBudget:EwiRecoveryTest.*'` | 10/10、4.499秒、終了0 |
| `ctest --test-dir BUILD -j5 --output-on-failure` | 546/546、16.89秒、終了0 |
| `MAES_SIMULATOR=BUILD/MiddleAgeEconomySim python3 -B -m unittest discover -s tests/validation -v` | 46/46、8.277秒、終了0 |
| `BUILD/tests/unit_tests --gtest_filter='MerchantHandlingTest.*:MerchantPolicyTest.*:EwiRecoveryTest.*:F8DemandHistoryTest.*:HouseholdCirculationTest.*:ConfiguredVillageTest.*:PlannedEmploymentTest.*:CirculationLifeTest.*' --gtest_color=no` | 独立40/40、5.172秒、終了0 |

独立レビューは対象の差分・変更3翻訳単位の厳格構文検査と、4日間の実CLI走行・ジャーナル復元も確認した。
`--scenario village-control --days 4 --csv … --journal …` と同一シナリオでの `--recover-journal …` は両方終了0。
CSVはヘッダと4行、最後の確定日4、未確定日・部分末尾なし（629レコード）。独立した修正前後の比較では
上記55行に加え、食料・現金等を含む `EWI_RECOVERY` 136行も一致した。重大な残指摘なし、GUI変更なし。
赤から緑のテスト上の変更は、目標0でパンが先に評価されることを反映した途中の取扱残量の照合のみ。
仕入・予算の期待値は維持した。ログ：`234-{red,green-configure,green-build,green-target,ctest,python}.log`、
`234-review-31745f2-{strict,target}.log` と独立CLIの走行・復元ログ。
