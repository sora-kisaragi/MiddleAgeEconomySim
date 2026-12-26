# R1：既存性格生成の互換性と乱数試行の対応

2026-12-26 JST。作業開始 23:30:26。関連 [#196](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/196)、[#184](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/184)、[#78](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/78)、[#84](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/84)。基点は main `be3078f9554270533b16dc528ab61e4bf5a025d2`。研究PR #192 の12月21日R1案と後続記録を参照し、未マージの実装には依存していません。

## 事前計画と判定

[#196](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/196)に記載してから実行しました。性格関数の同一入力のみを比較するため、旧凍結版 `642179102440cce7bc92cc82355875de763ecefd`、改修版、独立Pythonオラクルで、10 seed × 100 ID × 7 traitを突き合わせます。seed群は 1, 7, 17, 42, 101, 2027, 65537, 104729, 1000003, 4294967291。既知の棄却例はseed 42、ID 261007、`bread_preference`。順序の変更と別IDの挿入で既存イベントを変えず、CLIが不要な書き込みをしないことを見ます。性格値や試行の差異、キーの重複・欠落、診断時の日次処理・正本保存が反証条件です。

旧B0の入力ファイル `validation/village-v1/baseline-v1.json` は、回収記録のSHA-256 `bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237` と一致しました。旧凍結版は性格関数のみをコンパイルして呼び、旧経済の正式実行は行っていません。

## 結果と再現

ローカルの製品ビルドは `4a62f3388b6057251cdc0b7e8f18f67372b965f1`。最終テストソースと文書は `48547729d211f3f5fed4db48b1884bae5d552c49`。GitHub登録版は `0678da85182827de85ae4434c9a95c450a4e4fc0` と `bf458df2092d8133230c25a7119fb738ab7dc60a` で、それぞれのツリーはローカルと一致します。製品ソースは両ローカルコミットで同一です。

| 照合対象 | 実測 |
|---|---|
| 旧C++・改修C++・独立Pythonオラクル | 7,000値すべて一致。棄却例の7 traitも一致。1,001行の旧C++／改修C++のCSVのSHA-256は共通で `dd4b3d15fd8c3a29f1af18a40dff71c2866539debb99a531c8e7177d4269ff6e` |
| 実CLIの標準村の初期化 | 10 seedの7,000の試行キーと登録値が独立オラクルと一致。棄却0、重複0・欠落0。seed 42の診断は700行（ヘッダーを除く）、SHA-256 `f39336f496e16f75e226d67e63091065a6750f89fb17565209088163c6fff45b` |
| 局所棄却（seed 42 / ID 261007 / bread） | ordinal 0 / 4294961697 は棄却、ordinal 1 / 3557688143 は受理、値2410。次のtraitはordinal 0から開始 |
| 順序反転・別ID 18の挿入 | 既存共通キー22件で raw・受理否一致。挿入したIDの7件だけ増加 |
| 診断CLIの失敗境界 | 通常出力・日数・保存・再生成等の併用は終了2、標準出力と作業先ファイルは空。独立レビューで不正予算設定も終了2、標準出力の書込失敗では終了1を確認 |
| 通常の実CLI（互換性の補助確認） | 同じ設定とseed 42でB0を1日だけ実行。監査は保存・出力・計算complete、確定1日、資金・在庫・債務残差は各0 |

実CLIと独立オラクルの照合は、リポジトリ内のPythonテストを使用します。

```bash
sim=./build/MiddleAgeEconomySim
config=validation/village-v1/baseline-v1.json
"$sim" --inspect-personality --scenario village-standard --village-config "$config" --seed 42
MAES_SIMULATOR="$(realpath "$sim")" python3 -B -m unittest discover -s tests/validation -p test_personality_inspection.py -v
"$sim" --scenario village-standard --village-config "$config" --seed 42 --village-condition B0 --days 1 --run-dir /tmp/r1-audit-run
python3 -B scripts/validation/audit_village_run.py --run /tmp/r1-audit-run
```

凍結版との比較では、各版の `include/` と `src/personality.cpp` を使い、2回
`g++-14 -std=c++17 -Wall -Wextra -I<版>/include probe.cpp <版>/src/personality.cpp -o <probe>`
を実行しました。プローブは上記seed・IDの順で `generatePersonality(seed, ActorId(id)).values()` を呼び、
`seed,id,7個の値` を1行で出力し、最後に `(42, 261007)` を付加します。2つの実行結果を
`cmp`（終了0）で照合し、Python側では各 `oracle(seed, actor, trait)` の最後の受理値と比較しました。

## 独立レビュー

初回は別々に展開した凍結ソースと改修ソースのGCCビルド、7,000件の実CLI対凍結C++出力、禁止組合せと不正設定、標準出力の書込失敗を再現しました。詳細設計の説明位置について1件の指摘があり、HTML再生成の説明の後にR1節を移動しました。テストの条件分岐には括弧を足し、追加のコンパイラ警告も除きました。

最終差分を別の担当が独立に確認しました。GCC 14 C++17 `-Wall -Wextra -Werror` の独立プローブで局所棄却と共通22試行不変、実CLIでseed 42/65537/4294967291/UINT64_MAXの2,800件（重複・欠落なし）、同一条件のバイト一致、異常11件の失敗を再現しました。追加指摘はありません。

## 適用範囲

対象は期首の性格乱数と実装健全性（V）です。今回の試験は旧B0の正式結果 V10/10・S0/10、#78/#84/#184、シナリオ経済結果（S）・モデル妥当性（M）を更新しません。乱数方式と正本schemaを変更せず、日次の外生イベントや外部判断の再生仕様を追加していません。将来の順序比較でもActorIdを付け替えず、日次の外生イベントを導入する場合はキー規約と対応を別途検証します。

## 回帰テスト

GCC 14.2.0、CMake 3.31.10、Ninja 1.13.0、GoogleTest 1.14.0、C++17 Debug。
最終テストソースでの全ターゲットの再ビルド後、`ctest --output-on-failure -j 4` は
522/522件成功（20.88秒）。対象の実CLIを使う `python3 -B -m unittest discover -s tests/validation -v`
は46/46件成功（16.805秒）。`git diff --check` は終了0。GUI変更はありません。

前回のP0 [PR #195](https://github.com/sora-kisaragi/MiddleAgeEconomySim/pull/195) は
[CI成功](https://github.com/sora-kisaragi/MiddleAgeEconomySim/actions/runs/51868539781)・未マージのため、
Issue #194を閉じていません。Issue #45はcompleted済みです。PR #117/#118のブランチは
先端一致を確認したものの、先端照合付き削除の試行（dry-run）はGitHub認証がなく失敗したため保留しました。

ローカル検証記録の確定: 23:39:50 JST。
