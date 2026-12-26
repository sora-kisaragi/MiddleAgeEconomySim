# P0: CLI診断タイムラインの非干渉（2026-12-26 JST）

関連: [#194](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/194)、[#184](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/184) のP0。作業開始は08:50:25 JST。基点は main の `be3078f9554270533b16dc528ab61e4bf5a025d2`。研究PR #192 は資料として参照し、実装の依存には含めていません。

## 事前に固定した予備対照

[#194 の計画](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/194) に従い、同じC++実行ファイルで、100人村 `village-standard`、`validation/village-v4/baseline-v4.json`、B0、seed 42、3日を実行します。比較する2実行の違いは外部診断タイムライン出力の有無です。実行先は別々の親ディレクトリに置き、末尾名 `run` を揃えます。診断ありの実行で住民登録・段階開始・各日完了を予測し、正本に差が出る、診断内容が欠ける、または保存則に違反する場合を反証とします。

```bash
sim=./build/MiddleAgeEconomySim
mkdir -p /tmp/p0-demo/{off,on}
args=(--scenario village-standard --village-config validation/village-v4/baseline-v4.json
      --village-condition B0 --seed 42 --days 3)
"$sim" "${args[@]}" --run-dir /tmp/p0-demo/off/run
"$sim" "${args[@]}" --run-dir /tmp/p0-demo/on/run --timeline /tmp/p0-demo/trace.csv
```

この例は未使用の出力先で実行してください。併用時は診断の親ディレクトリを事前に作成し、既存ファイルと実行ディレクトリの内外が重なるパスを指定できません。診断パスのファイルシステムには、正本の排他的な公開処理と同様にハードリンクが必要です。単独の `--timeline`、回復とレポート再生成のCLI、正本形式、経済ルールは変更していません。

## 評価範囲

実装健全性（V）は、正本のジャーナル・日次出力・manifest、保存則、外部診断に限ります。状態ハッシュは日次確定レコードが保存した状態の比較であり、内部状態全体のハッシュではありません。旧B0の正式結果 V10/10、S0/10 はこの比較では更新しません。シナリオ経済結果（S）、モデル妥当性（M）、#78/#84の完了、正式10シードの再検証として数えません。次の優先課題R1は別Issueとして扱い、この診断実装のマージ前コードには依存させません。

## 実CLIでの測定結果

GCC 14.2、CMake 3.31.10、Ninja 1.13.0、GoogleTest 1.14.0、C++17 Debug。実行・独立レビュー対象のコードは `d4679f7fb33c137ae596f2cbedb365bf3b4fb0ab`。GitHubへ登録したコードコミット `8136a09818b95237add9626d70d686c506789f4d` は同じツリー `84d2a52375b06a24994b5f73f46d726fa4e3dd9c` です。

- 終了コードは双方0、標準エラー出力なし。正本15ファイルはバイト単位で一致しました。ONはヘッダーを除いて156行（登録114行、日次の開始・段階・完了42行）を出力しました。
- 既存の `compare_village_replays.py` の比較処理で、5,417ジャーナルフレームを比較しました。 `audit_village_run.py` の監査処理は両側で完了し、資金・在庫・債務の残差は全3日で各0でした。

| 対象 | 共通SHA-256 |
|---|---|
| 確定イベント | `46d7ad3cc648c54802e41e84c165b8b59d7a77ef75b7af59ab49f35a7e6d42a8` |
| 日次確定状態 | `fa0ff99e41705603060a386ccb2eccbf5ccced26fad1b10676c1325804cc40d6` |
| 意思決定レコード | `5ef14ebbba8b1c607ba241eb412242c947bc8a616ad5c582ec4998c36ce8e547` |
| 日次JSON/CSVの比較値 | `cf543db59397d57631d5a6d96fb907f5261880014e717e993752f97c1170fcdb` |
| manifest | `3e22b1ec66416300b839a2b311928cda4c4acb6c815c67a82e287fde5bba54d9` |
| journal.bin | `ba7aa0cbbda18842fd3c6d62711e8236ba037103605327f86fcb7a26f88b03ea` |

ONのみの診断CSVのSHA-256は `b1ee2f44c6399333f3bd35e05b8f5c30625b195fa06097f5d7ebc8856473ce4a` です。

## 独立レビュー

初回の独立レビューは、診断パスの空き確認と出力を開く間に別の実行が同じパスを取得すると、そのCSVを上書きできる点を指摘しました。既存の排他的なファイル公開処理で診断先を先に確保し、成功時だけ追記するよう修正しました。

別のレビュー担当が上記の修正版を読み、独立した作業先で実CLIを実行しました。上記の対照に加え、短時間の `--scenario balanced --days 1|2 --run-dir <別々のディレクトリ> --timeline <共有CSV>` を2過程同時に30組実行し、毎回一方だけが成功しました。終了コードの内訳は (0,2) が6組、(0,1) が5組、(2,0) が19組です。失敗側は正本を作成せず、成功側のCSVとmanifestは対応し、一時ディレクトリの残留はありませんでした。既存正本・診断、リンク経由の親子パスとぶら下がりリンクを含む6ケースはいずれも事前拒否（終了コード2）され、既存データは維持されました。

独立レビューのCLIログ（作業ディレクトリを省略）:

```text
off: exit=0, stderr=''
on:  exit=0, stderr=''
off/on: 15 archive files SHA-256 equal; trace rows=156
Runtime timeline must be separate from the run directory (exit 2)
Archive runtime timeline output already exists (exit 2)
Run directory already exists (exit 2)
30 paired same-trace launches, winner-only archive and complete consistent trace, all verified
```

単独で同じ `--timeline` を使った2回の起動はともに終了コード0で、従来どおりファイルが更新されました。診断ONの正本に対する `--recover-journal` は終了コード0（確定3日、未確定日なし、5,417フレーム）、`--regenerate-report` は終了コード0（完了、3日）でした。修正版には追加の指摘はありません。

## 回帰テスト

`MAES_SIMULATOR=<実ビルド> python3 -B -m unittest discover -s tests/validation -v` は44/44件成功しました。

追加した `CliScenario.ArchiveTimeline` は成功（183.35秒）し、独立レビューで得たmanifest、journal、診断CSVのハッシュを再現しました。実行ファイルだけ先にビルドした段階では、既存の `Timeline` と `RunReport` は異常系テスト用の実行ファイル `simulation_failure_cli` がまだなく失敗しました。この2件の判定には全ターゲットのビルド後の結果を使用します。
全ターゲットのビルド（終了コード0）後、 `ctest --output-on-failure -E '^CliScenario\.ArchiveTimeline$' -j 4` は520/520件成功しました。先行実行で判定できなかった2件も成功し、対照テストと合わせたCTest結果は521/521件です。差分の空白チェックも成功しました。

検証記録の確定: 09:06:19 JST。
