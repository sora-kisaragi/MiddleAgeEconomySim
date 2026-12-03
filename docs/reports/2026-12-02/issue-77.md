# Issue #77 オフラインHTMLと比較表

監査JSONから日次チャート、最終日の商品価格、期間充足率、住民別充足を生成する。
提示価格は当日と翌日を分け、各商流の約定単価にはその商流の取引金額と数量を用いる。
比較表には8条件・10シードの80行を残し、未実行・監査欠落・部分結果を表示する。
各期間について同一シードで条件差を算出し、政策条件にはS50とB0の双方を表示する。
SDはB0・S50・D150と比較する。

照合器は監査JSONとの完全一致、全グラフ系列の座標、欠損区間をまたぐ線の混入を検査する。
比較では元監査から期間と対応差を再集計し、画面表、埋め込みデータ、summary.csvを照合する。
長期表示は描画点のみ縮約し、全日の日次元データをHTML内に保持する。

## 再実行

```sh
python3 tests/validation/make_village_report_fixture.py --audit AUDIT.json --out NEW_FIXTURES
python3 scripts/validation/render_village_report.py --audit AUDIT.json --out report.html
python3 scripts/validation/check_village_report.py --audit AUDIT.json --report report.html
python3 scripts/validation/render_village_report.py \
  --audit NEW_FIXTURES/long-display.json --out report-long.html
python3 scripts/validation/check_village_report.py \
  --audit NEW_FIXTURES/long-display.json --report report-long.html
python3 scripts/validation/render_village_report.py --index NEW_FIXTURES/run-index.json \
  --out comparison.html --summary summary.csv
python3 scripts/validation/check_village_report.py --comparison --index NEW_FIXTURES/run-index.json \
  --report comparison.html --summary summary.csv
```

4人の確定試験65日と、3650日・部分実行・未実行・無約定を含む表示試験用データで静的に照合する。
HTMLの外部参照、埋め込み実行コードは静的検査対象。画面幅1280/768pxの描画、ブラウザのエラーと
初期表示時間、印刷・PDFは2026-12-03に追加検証した。結果と再現条件は
`docs/reports/2026-12-03/issue-77.md` に記録する。
