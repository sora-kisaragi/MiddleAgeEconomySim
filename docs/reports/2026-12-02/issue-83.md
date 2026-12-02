# Issue #83 障害の検知と保存データの保全

`run_village_suite.py --suite faults` は凍結バイナリで4人固定村を実行し、
新規作業ディレクトリ内で入力・出力・ジャーナル障害を検証する。
各過程の標準出力と標準エラー、判定、実装と設定のSHA-256、原本の全ファイルのSHA-256を保存する。
試験で期待した障害は、正常対照の計算障害と区別して `expected_faults_detected` として記録する。

| ケース | 観測 |
| --- | --- |
| 不正日数 | 終了2。指定した実行先は作成されなかった |
| CSVの親ディレクトリが存在しない | 終了1。CSVとその親ディレクトリは作成されなかった |
| 既存成果物を実行先に指定 | 終了1。元の設定・manifest・確定履歴は同じSHA-256 |
| HTML出力先の衝突 | 計算完了、HTML失敗、終了4。保存データから3日分のHTMLを別の新規パスへ生成 |
| 異なるrun IDを持つ設定に差し替え | 設定のSHA-256を更新したコピーもHTML生成と独立監査が拒否 |
| コピーのDay 3確定フレームを部分書込にする | 最終確定Day 2、未完了Day 3、部分末尾あり。回復はコピーを変更しなかった |
| 実CLIへSIGTERM | 終了143、手動停止。最後の確定日まで日次出力を保存し、HTMLは同じ確定日だけを表示 |
| 既存故障注入 | 六つの同期・公開境界、未完了日内の成立済み決済の回復、同じCommandIdの再試行を検証 |

HTMLの再生成は日次処理が失敗する既存のテスト実行ファイルを使って成功した。
確定境界とCLIの既存7件は、実行済みであることをCTestのJUnit記録で照合した。

```sh
python3 scripts/validation/run_village_suite.py --suite faults \
  --plan validation/village-v1/plan.json --binary build/MiddleAgeEconomySim \
  --ctest ctest --out NEW_OUT
```
