# Issue #84 村版の検証証拠を集約

V01〜V16に必要な証拠を `assemble_village_acceptance.py` で照合する。
各項目に結果、入力の場所とSHA-256、凍結した実装・計画・基準設定、関連Issueを記録する。
証拠が欠ける項目、版が異なる項目、完走していない実行は未判定。
標準シード42の正式な経済不合格は、別シードの結果で置き換えない。

## 証拠の配置

| ディレクトリ | 入力 |
| --- | --- |
| `readiness` | `readiness.json`、JUnit、CTestログ、固定村と独立監査の元データ |
| `matrix` | 80本の `run-index.json`、各runのmanifest・journal・`audit/` |
| `economy` | B0各runの判定JSON |
| `interventions` | 各危機・政策runの比較JSON |
| `reproduction` | 指定12組の比較JSON |
| `performance` | 計測suiteの `run-index.json` と各runの `resources.json` |
| `faults` | `faults-index.json`、JUnit、原本、障害コピー、HTML、各ケースのログ |
| `reports` | `report-verification.json` と照合・実ブラウザ・印刷の根拠ファイル |

単独の判定、比較、再現JSONは実行IDに `.json` を付ける。
表示の証拠は実行ID、ビューポート768/1280、時刻・バージョン、印刷、通信数、ブラウザエラー、
初期表示時間と根拠ファイルのSHA-256を含む。
表示試験用データを正式80本・3650日の代わりには使わない。

```sh
python3 scripts/validation/assemble_village_acceptance.py \
  --plan validation/village-v1/plan.json --evidence EVIDENCE_DIRECTORY --out NEW_ACCEPTANCE.json
```

初期の結合確認では、同一凍結版の受入前提と障害試験を読み、V11は合格となった。
結果JSONだけを残し、JUnit、原本とログを欠いたコピーではV11も未判定となった。
途中停止のHTMLを空にした試験用コピーと、再生成・復元の終了値を失敗にしたコピーを拒否した。
その他の証拠を省いた検証では、残る15項目と村版全体を未判定として記録した。
正式な最終総合判定は未実施。
