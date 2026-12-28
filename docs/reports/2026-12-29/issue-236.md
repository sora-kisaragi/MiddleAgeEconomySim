# #236：通常村の前日計画と当日仕入の到達範囲（2026-12-29 JST）

[事前登録 #236](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/236)。
[#234 の局所回帰](../2026-12-27/issue-234.md)は段階7に二つの商品と確定目標を入力した。
ここでは通常の設定を使い、目標・価格・在庫・資金・処理順を上書きせず、複数商品での予算遮断の
前提があるかを確認した。[研究 H-MB-D](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/5064da41055be6d0b781f860986765f9473d225f/docs/research/b0-budget-target-and-validation-resolution-2026-12-27.md) は仮説として参照した。

## 通常経路での境界

- 初期の小売提示は `fourPersonFixture` と標準設定読込の店分岐のいずれも店ごとにパン一つを登録する。
- `ConfiguredVillage::retailListing`／`merchantFacts` は店から一つの小売提示とその商品の購入履歴を得る。
  日末の `ConfiguredVillage::close` はその1商品の事実を `planMerchantRestocking` に渡し、
  店をキーに一件の `NextShopData` を正本に保存する。各日末の確定計画が翌日用であることを
  `day.json` の `effective_day` と監査器で確認した。
- 翌朝の `prepare` は、同じ商品一つを段階7の候補とし、前日の目標と店全体の確定予算を
  実台帳に接続する。日1にはまだ前日計画がない。段階7は #234 と同じ決済経路を通るが、
  通常の村から同じ店の二商品目は来ない。

## 実測

実C++の4人村（既定seed 0）と標準100人村（v1 B0、seed42）。診断ONとOFFを各3日、合計12村日。
規模や初期条件の異なる二つの構成で到達範囲を照合した。以下は各構成のON側で、OFFと全ファイルの内容が一致した。

| 構成・店 | 計画の商品／日末目標・予算 | 日2・3の確定仕入（各日） | 店頭在庫 |
| --- | --- | --- | --- |
| 4人・6 | パン（商品1）／4・20 | 各1件、4個、20 | 期首・日末とも0 |
| 100人・109 | パン（商品1）／50・450 | 日2は2件、日3は1件。各50個、450 | 期首・日末とも0 |
| 100人・110 | パン（商品1）／50・450 | 日2は1件、日3は2件。各50個、450 | 期首・日末とも0 |

全9店日を [CSV](issue-236-shops.csv) に保存した。Day3の出力はDay4の計画までで、Day4は実行していない。
在庫は期首と日末のスナップショットで、仕入直前の可用在庫や当日販売量を代替しない。
決定の件数には取引を伴わない意図選択が含まれる。実仕入は正本ジャーナルで段階7・買手・商品を確かめた
成立取引だけを集計した。当日支出は日2・3のどの店でも前日の確定予算内だった。

**V**：4回とも3日確定・出力。既存の独立監査器で期首から現金・現物・債権債務をリプレイし、日次出力と照合。
2ペア各15ファイルがバイト一致。復元はいずれも確定日3、未確定日・部分末尾なし（462／5,697レコード）。
**S**：両村の対象店では全日パンを実際に仕入れた。この窓では同一店の他商品への予算遮断を観測できない。
**M**：複数商品が通常経路に入らないため H-MB-D の支持・反証は未判定。次の検討には、商品別目標・価格と
店全体の予算を表せる通常の入力、保存と復元、商品間制約の仕様が先に必要。今回の検証は既存の複数商品
局所fixtureや旧B0 V10/10・S0/10を書き換えず、正式評価・閾値にも触れない。

## 再現

CLIの埋込revision `0f8190fcebc1b072f45add56bffac7671183a093`。GCC 14.2.0 / C++17 Debug、
CMake 3.31.6、GoogleTest 1.14.0。標準v1設定のSHA-256は `bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237`。
ビルドはクリーンな基点から実施し、下記は同じリポジトリのルートで実行する。
ローカルの実行記録は `/tmp/maes-1229/` の `configure.log`、`build.log`、`pilot.log` と各条件の `cli.log`、`recovery.log`。

```bash
set -euo pipefail
# BUILD は上記基点のビルド先、GTEST は取得済み v1.14.0 のソース。
cmake -S . -B "$BUILD" -DCMAKE_BUILD_TYPE=Debug -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST="$GTEST"
cmake --build "$BUILD" --parallel 4
out=$(mktemp -d)
export PYTHONPATH="$PWD/scripts/validation"
for scenario in village-fixture village-standard; do
  args=(--scenario "$scenario")
  if [[ "$scenario" == village-standard ]]; then
    args+=(--village-config validation/village-v1/baseline-v1.json --seed 42 --village-condition B0)
  fi
  mkdir -p "$out/$scenario/off" "$out/$scenario/on"
  "$BUILD/MiddleAgeEconomySim" "${args[@]}" --days 3 --run-dir "$out/$scenario/off/run"
  "$BUILD/MiddleAgeEconomySim" "${args[@]}" --days 3 --run-dir "$out/$scenario/on/run" \
    --timeline "$out/$scenario/timeline.csv"
  python3 -B docs/reports/2026-12-29/issue-236-inspect.py \
    "$out/$scenario/off/run" "$out/$scenario/on/run" "$scenario" >"$out/$scenario/shops.csv"
  "$BUILD/MiddleAgeEconomySim" "${args[@]}" --recover-journal "$out/$scenario/on/run/journal.bin"
done
```

ジャーナルSHA-256は4人が `e2fe4a035f7bbc8ccb93e94e148467a73dc6ab4447cce0d8531d7aef21832c5a`、
100人が `38049cae5953ab2bb5cfe89e653ab308241e15a62b75fe7f9b1f6df24ce08302`。
検査器は別シナリオの対照の取り違えと、同じ入力先を両モードに指定した場合を終了1で拒否した。
