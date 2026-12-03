# Issue #77 ブラウザー表示・印刷検証

## 結論

Issue #77のオフラインHTMLを、実行した65日監査と表示試験専用データの双方で検証した。
表の代表値と全グラフ系列は監査JSONに一致し、1280px・768pxの画面で横方向にはみ出さない。
日本語、長い村名、部分結果、監査欠落、未実行、3650日、無約定、低充足、未回復を画面で確認した。
初期表示は全ケースで5秒以内、レポート起因のブラウザーエラーは0件だった。生成HTMLの
外部参照は0件で、`srcdoc`復元後に生成HTMLが開始した追加接続も0件だった。
A4 PDFでは小規模・長期・比較表を保存し、先頭と末尾の画像、ページ数、抽出本文を確認した。

表示試験専用データは正式な比較実験ではない。正式な80実行を実施した結果としては扱わない。
以上により、Issue #77は全条件達成・マージ後クローズ可能である。

## 入力と生成物

| 項目 | 結果 |
| --- | --- |
| 実装 | `f4316ca91ae1a6ed49acd30c396ed74c1020a8ec` |
| 小規模監査 | `--scenario village-fixture --days 65`、条件B0、seed 0、終了0、8.258819秒 |
| 実行設定 | `config.json` SHA-256 `f00656582aaf8d6e22d31910b43c53a6e437061b032a8bbaa298f5f671661922` |
| 小規模監査JSON | 65日、SHA-256 `ff3a0fde8a8956e079fada94de05503808910e7d88d6874df1dfe17d58907144` |
| 小規模HTML | 128205 byte、SHA-256 `3606f6314c58bb54408f2c2264a73ad34aa45c8fb1f83adfde8a2536f62ac2c6` |
| 長期表示HTML | 3650日、6095389 byte、SHA-256 `d6144453c2f02edb2e9b3ba8d7d130e8f2649b9f1139f2287ea67c18c4c8074c` |
| 比較HTML | 8条件×10 seed、40679 byte、SHA-256 `82793e80945bd77991902b60c4aee6373d132cd15f44cbf84062a9627c463a2f` |
| 比較CSV | SHA-256 `ba9fe6741df482933b61e30012468d4a0f9b1ded85adad33158043c003e3785f` |

`check_village_report.py` の結果は、小規模が65日・12グラフ・外部参照0、長期が3650日・
12グラフ・外部参照0、比較が80行・外部参照0だった。照合器は代表値、期間・単位・分母、
当日と翌日の参考価格、無約定のnull、埋め込み日次系列、全SVG座標、欠損区間、比較集計、
対応差、CSVを元データから再計算して照合した。`config.json`のhashは実行manifestで検証した
実行設定のhashである。画面の「設定 SHA-256」は外部設定を示す`source_config_sha256`が未指定の
ため`—`であり、両者を区別する。

## ブラウザー表示

クラウドCDPのChromeで、生成HTMLをgzip圧縮して同一内容を`iframe srcdoc`へ復元する
検証専用ラッパーを使用した。ラッパーは表示幅を固定するためだけのもので、検査した表・SVG・
埋め込みJSON・CSSは上表の生成HTMLそのものである。Chromeの製品名は取得できたが、接続APIから
バージョン文字列は取得できなかった。

| 対象 | 幅 | 初期表示 | client/scroll幅 | 高さ | 目視結果 |
| --- | ---: | ---: | --- | ---: | --- |
| 小規模 | 1280px | 1.048秒 | 1280/1280px | 4378px | 日本語、4.62%、未到達、無約定、当日・翌日価格を確認 |
| 小規模 | 768px | 0.474秒 | 753/753px | 6239px | 縦スクロールバーを除く幅で横あふれなし |
| 長期表示 | 1280px | 1.028秒 | 1280/1280px | 4378px | 長い村名、表示試験用、1〜3650日を確認 |
| 長期表示 | 768px | 0.737秒 | 753/753px | 6278px | 長い見出しの折返しと表を確認 |
| 比較 | 1280px | 0.540秒 | 1280/1280px | 11254px | 80行、未実行、監査欠落、部分結果を確認 |
| 比較 | 768px | 0.420秒 | 768/768px | 11489px | 比較表全体の縦方向表示を確認 |

全ケースで画面画像を取得して上端と主要表を目視した。生成HTML由来のページエラーは0件、
外部要素は0件で、`srcdoc`復元後に生成HTMLが開始した追加接続は0件だった。検証用ラッパーを
`htmlpreview.github.io`とGitHub Rawから配信した接続は、この判定から除外している。ホスト環境の
`chrome-extension://`メタデータエラーは生成HTMLと無関係なため除外した。比較1280pxの初回タブ作成時間14.573秒は巨大なアクセシビリティスナップショット取得を
含むため採用せず、同じタブを再読込して本文表示までを測った0.540秒を記録した。

## 印刷・PDF

ブラウザーの印刷ダイアログは接続APIから操作できなかったため、同じHTMLと`@media print`を
WeasyPrint 70.0でA4 PDFへ保存した。各PDFの先頭ページと末尾ページを画像化して、文字切れ、
表の横切れ、空白のみの末尾ページがないことを目視した。`pdfinfo`と`pdftotext`でもページ数と
主要本文を確認した。

| 対象 | ページ | SHA-256 | 目視結果 |
| --- | ---: | --- | --- |
| 小規模 | 8 | `f8dc2ead8d381f163fe1e992cafdf39164103ff31f0cba879394b0eff3d4950b` | 代表値、グラフ、最終価格表を確認 |
| 長期表示 | 8 | `8a1a83371f5435cacd81441278faf915d700aed3ed6d2d3ca0a34b7800071044` | 長い村名の折返し、3650日、最終価格表を確認 |
| 比較 | 15 | `c4ad8cb130619aae15e479531404ebb7c963ce2a07ddf2ab156fc9fc62b5ddb7` | 比較表先頭からPFIX最終seedまで確認 |

ローカルのGoogle Chrome for Testing 151.0.7922.34も取得して直接PDF保存を試したが、実行環境が
Chrome起動時のUNIXソケット作成を拒否し、`process_singleton_posix.cc:297 socket() failed:
Operation not permitted`で起動できなかった。これは未実行項目として区別し、ChromeでPDFを
保存したとは扱わない。

## 受入条件との照合

- [x] 代表値、全グラフ系列、期間、単位、分母、当日・翌日価格、無約定nullを監査JSONと照合した。
- [x] 小規模と表示試験専用データを1280px・768pxで目視し、日本語、長名、部分・欠落・未実行、
  無約定、3650日を確認した。
- [x] 表示試験専用データを正式実験と明確に区別した。
- [x] A4 PDFを保存し、先頭・末尾と主要本文を確認した。
- [x] 生成HTMLの外部参照0、復元後の追加接続0、ブラウザーエラー0、初期表示5秒以内を実測した。
- [x] 低充足、未回復、未実行が画面で判別できることを確認した。

## 再実行したコマンド

```sh
MiddleAgeEconomySim --scenario village-fixture --days 65 --run-dir RUN
python3 scripts/validation/audit_village_run.py --run RUN --out AUDIT
python3 tests/validation/make_village_report_fixture.py --audit AUDIT/audit.json --out FIXTURES
python3 scripts/validation/render_village_report.py --audit AUDIT/audit.json --out report-small.html
python3 scripts/validation/check_village_report.py --audit AUDIT/audit.json --report report-small.html
python3 scripts/validation/render_village_report.py --audit FIXTURES/long-display.json --out report-long.html
python3 scripts/validation/check_village_report.py --audit FIXTURES/long-display.json --report report-long.html
python3 scripts/validation/render_village_report.py --index FIXTURES/run-index.json \
  --out comparison.html --summary summary.csv
python3 scripts/validation/check_village_report.py --comparison --index FIXTURES/run-index.json \
  --report comparison.html --summary summary.csv
ctest --test-dir build --output-on-failure
```

全CTestは519件中519件成功した。ブラウザーとPDFの機械可読な実測値は
`issue-77-browser-verification.json`に保存した。
