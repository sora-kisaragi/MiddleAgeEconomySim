# Issue #81 同一ビルドの再実行を照合

元の実行と、共通実行器の `--suite repro` で後から得た実行を、同じ実装版・設定・条件・シードで照合する。
初期設定、順序付きジャーナル、日次確定状態とCSVを比較し、最初の差の日・イベント・項目を表示する。

ゲームデータから除く項目は設定、日次JSON、日次CSV、判断フレームの外部run ID。
実行時刻、保存先、資源計測、HTMLの表示メタデータは比較対象とは別の保存情報。
判断ID、コマンドID、理由、適用済みイベント、整数表現、日次の行順は比較する。

校正シード1001の実CLIを異なる実行IDで2回起動し、各3日の5,697イベント、日次と状態が一致した。
両方のジャーナルを凍結版の実CLIで再構築できた。最終日の確定フレームを欠いたコピーは拒否する。
日次処理が常に失敗するテスト実行ファイルで
両方のHTMLを再生成し、食料と資金、機能不全と判断件数の表示を元データおよび相互に照合した。
2日目の現金を1だけ変更し、マニフェストのハッシュを更新したコピーを不一致として検出した。

```sh
python3 scripts/validation/compare_village_replays.py \
  --reference ORIGINAL_RUN --repeat REPLAY_RUN --plan validation/village-v1/plan.json \
  --binary build/MiddleAgeEconomySim --reports NEW_REPORT_DIRECTORY --out NEW_PROOF.json
```

正式12組の365日比較は未実行。
