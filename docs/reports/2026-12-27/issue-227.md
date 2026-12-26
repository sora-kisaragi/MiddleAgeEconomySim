# #227：先行商品の採算判定と後続商品の仕入予算（2026-12-27 JST）

[事前登録 #227](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/227) と
[研究H-MB](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/a7c13c76b6cb4674eca72608cbdb57b60452eca6/docs/research/b0-markup-recovery-validity-2026-12-27.md) の予備比較。
[単一商品の価格条件 #220](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/220) や
[店主の取扱条件 #225](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/225) とは別に、
二つの商品が同じ留保後予算を使う場合を調べた。

既存4人村の主体・seed 0、実日次3条件の各1日と基準の診断OFFを用いる。
A=小麦は店頭0／目標1、B=パンは店頭1／目標2。卸はいずれも7、卸の現物は各3。
Bの小売8と先行するAの不足率1（Bは1/2）、店現金17、翌日留保10、目標マークアップ1000 bpを共通にした。
入力ベクトルにはBを先に置き、不足率の順序を使う経路で比較する。家計には期首パン1ずつ・現金0、
この日は有給・給付・貸付を操作として入れず、店の売上への介入は観測しない。

予備動作確認では、当日の提示が翌日価格簿と一致せず最初の確定が拒否された。
提示は局所fixtureの初期提示に登録し、運用と同じ翌日価格簿の完全性検査を維持した。
次に労働1・取扱4で先行商品の実入庫後に後続の候補数量が0となり、予算要因だけを比較できなかった。
本測定の前にIssueへ追記し、全条件を労働2・期初取扱8に揃え、他の設定・仮説・判定を維持した。

算術上の予測は、基準で卸7のAへ仮予算7を配り、Bを0にすること。Aの利幅は0なので買えない。
実C++でAが `pass` した後にBが再配分を受ければ、この予測から導いた遮断仮説の反証となる。
Aの現物を維持し卸提示だけを外す対照と、Aの小売だけ8にする陽性対照を別に実行する。
観測された購入結果と、保存則・観測の非干渉・処置成立の検証を分離する。

## 実C++の結果

| 操作 | A/Bの候補数量 | A/Bの取扱残枠 | A/Bの仮予算 | A/Bの確定した意図 | A/Bの実仕入数 | 店末現金 | 店末A/B在庫 |
|---|---|---|---|---|---|---:|---|
| 基準：Aは卸7・小売7 | 1／1 | 8／8 | 7／0 | あり／なし | 0／0 | 17 | 0／1 |
| Aの卸提示だけなし | 1／1 | 8／8 | 0／7 | なし／あり | 0／1 | 10 | 0／2 |
| Aのみ小売8に変更 | 1／1 | 8／7 | 7／0 | あり／なし | 1／0 | 10 | 1／1 |

基準の段階7の確定Choiceは Aの意図を作る `restock-intent / RESTOCK` と続く `pass / NO_ACTION`。
Aの提示、現物、予算と候補数量は揃うが、原価に対するマークアップ0は目標10%未満。
Bはマークアップ約14.3%、卸在庫3・候補数量1・取扱残枠8があっても仮予算0で、意図も実約定もなかった。
Aの卸提示だけを取り除くとAの現物を消費せずBに予算7が回り、パン1・支払7が確定した。
Aの小売だけ変更する条件ではAの小麦1・支払7が確定し、Bの候補数量は1のままだった。
台帳の `NO_ACTION` 自体は理由を区分しないため、採算判定は確定価格と目標率、候補選択の実装との照合による。

V：全4日を確定し、処置前正本、労働配分2・決済と在庫保存、消費による商品減、基準の診断ON/OFFの
ジャーナル全バイト一致を確認した。S：この条件では、使われなかった先行商品の仮予算が後続商品に再配分されず、
仕入れを妨げた。仮説はこの局所対照で支持された。M：この1日は商人の一次予算経路だけを識別し、
翌日の複数商品計画、需要の異なる村、欠食や長期安定性への帰属、制度変更の採否を判断しない。
旧B0 V10/10・S0/10と正式評価、既存ルールは維持した。改善を試す場合は、採算を予算配分時に確認する案と
失注後に残予算を再配分する案がどこで同じ／異なるかを区別し、通常の適格商品の優先順と留保を保つ。

## 再現と独立レビュー

基点 `10cb6aba871b57506701c35d28631edf7db8e78b`、試験ソース `29eedf13882a5acaf0b66bf75a2859d1a3b9f537`、
試験ファイルblob `f402fee4ddda6cb50d30fa3779755f878dacd119`。GCC 14.2.0／C++17 Debug／CMake 3.31.10／
Ninja 1.13／GoogleTest 1.14.0。再利用したローカル設定の埋め込みrevisionは `eac61f57`。対象TUを上記blobで再コンパイル・再リンク。製品実装の差分はない。

| 実行 | 結果 |
|---|---|
| `cmake --build BUILD -j6` | 終了0 |
| `BUILD/tests/unit_tests --gtest_filter='MerchantHandlingTest.ObservesBudgetRoutingBetweenTwoProductsInACommittedDay'` | 1/1（4条件）、終了0 |
| `ctest --test-dir BUILD -j5 --output-on-failure` | 542/542、42.88秒、終了0 |
| `MAES_SIMULATOR=BUILD/MiddleAgeEconomySim python3 -B -m unittest discover -s tests/validation -v` | 実CLI検証46/46、18.503秒、終了0 |
| `BUILD/tests/unit_tests --gtest_filter='MerchantHandlingTest.*:MerchantPolicyTest.*:EwiRecoveryTest.*:PlannedEmploymentTest.*:ConfiguredVillageTest.*:HouseholdCirculationTest.*:CirculationLifeTest.*:F8DemandHistoryTest.*' --gtest_color=no` | 独立36/36、8スイート、7.733秒、終了0 |

独立差分・GCCの厳格構文検査（`-Wall -Wextra -Wpedantic -Werror -fsyntax-only`）は終了0。
提示表の完全性、資産保全、労働と予算の切り分け、V/Sの区分、観測非干渉を照合した。
反映事項は確定境界を保つ処置登録、全セルでの取扱余裕、未確定Choiceと確定約定の区別、警告解消。
重大な残指摘なし。ログ：`issue227-{first,target,complete,build-complete,ctest,python}.log`、
`issue227-review-29eedf1-{strict,target}.log`。GUI変更なし。
