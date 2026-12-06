# Issue #78 設定v2の凍結と正式再実行

[Issue #78](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/78) /
[ドラフトPR #183](https://github.com/sora-kisaragi/MiddleAgeEconomySim/pull/183) /
[v2正式Actions](https://github.com/sora-kisaragi/MiddleAgeEconomySim/actions/runs/47715286810)

## 365日校正の照合と選定

[候補P・Q](https://github.com/sora-kisaragi/MiddleAgeEconomySim/actions/runs/47586343911) と
[候補R](https://github.com/sora-kisaragi/MiddleAgeEconomySim/actions/runs/47586991772) の原本ZIPを回収し、
配信時と同梱のSHA-256を照合した。P・Qは独立監査と診断を再実行し、原本の監査JSON・5表・診断JSONと一致した。
原本ZIPは期限に依存しない保存先にも保存し、設定・マニフェスト・ジャーナル・判定のハッシュを
[`calibration-evidence.json`](../../../validation/village-v2/calibration-evidence.json) に固定した。

| 設定 (校正seed 1002) | 実行・生活 | 最終90日の循環 |
| --- | --- | --- |
| P | 365日完走、最終30日6,000/6,000、個人最小60/60、全期間の完全欠食最長0日 | 反復家計所得89,998が生活支出90,000を下回り不合格。他の循環チェックは合格 |
| Q | 365日完走、最終30日6,000/6,000、個人最小60/60、全期間の完全欠食最長1日 | 反復家計所得89,996、生活支出89,990。税収・給付はいずれも63,000、未払い0。全工程稼働、道具耐久の生成・摩耗は各1,800。全8チェック合格 |
| R | 300分の実行上限で強制停止（終了137）、連続361日分を保存。完走マニフェストなし | 判定未実施。校正用の短期検証は別の実行 |

両判定を満たしたQを正式設定v2に採用した。v1と比べて基礎労働枠を8から4、取扱能力を労働枠あたり4から8、
小売の初値・下限を11から10、商人マージン上限を14%から11%へ変更し、全員に7の均等給付（予算700）とした。
税率70%、期首現金150,000、100人、技術構成、正式10シード、生活・循環条件は同じである。
Qの反復家計余剰は6、政府は収支均衡のため、他seedでも成立するとは判断しない。

## 正式実行と照合方法

v1を保存し、候補Qの設定と全入力を `validation/village-v2/plan.json` に先に凍結した。実行器は
`642179102440cce7bc92cc82355875de763ecefd` のRelease
（SHA-256 `616330d5bcc4f2a969a3cf1f2324ce8bfd67f5b35c3561c9b37f86806e9e2427`）である。
評価器の実装は共通で、計画を認証するv2のプロファイルのみ一時領域へ配置する。
[凍結コミット `6a1ca510`](https://github.com/sora-kisaragi/MiddleAgeEconomySim/commit/6a1ca5105d77ccb69e9a7b870969202d758191c0) の
公開後に正式10シードのActionsと同一入力のローカル実行を開始した。
Actionsのジョブ成功は実行・検証を実施できた意味であり、経済合否は `economy.json` から読む。

Actionsの `issue-78-v2-B0-<seed>.zip` はファイル名を保って集約し、参照した実行ID・head・
配信時SHA-256を記録したうえで、次で原本を再照合する。原本ZIPは合否にかかわらず保持する。

```bash
git worktree add --detach /tmp/maes-frozen-v2 642179102440cce7bc92cc82355875de763ecefd
python3 -B scripts/validation/collect_village_baseline_revision.py \
  --runner /tmp/maes-frozen-v2/scripts/validation/run_village_suite.py \
  --evidence /path/to/v2-action-zips --out /path/to/new-summary.json
```

集約は圧縮SHA、v2計画/設定/バイナリ/seed、365日マニフェスト・ジャーナル・HTMLを突合し、
監査JSON・5表および生活・循環判定を再計算する。健全で経済不合格のrunは記録し、検証不能のrunと分ける。
seed 42以外に経済不合格があっても原因を保存する。必須seedの経済不合格、またはどれか一件でも
技術検証・経済判定が不足していれば、Issueを完了扱いしない。

## 検証

- GCC 14.2.0、CMake 3.31.6、Release構成のビルド成功。凍結バイナリは登録SHA-256と一致。
- 最新mainと本差分のC++ソースは同一。CTest 519/519、Python検証39/39。
- 独立レビューでv2計画スキーマがv1のファイル名を要求する点を修正し、v1/v2の計画・設定を再検証。
- 配信された旧版seed 42を新版名で入力すると集約は終了3、新版実績0件。旧版の登録値と照合する
  検証では365日監査と既存判定を再現（村5,520/6,000、最低44/60、完全欠食8日、経済不合格）。
- 実行中の新版seed 42から確定済み日次出力の先頭3日と実行索引を別領域へ複製して試験し、
  集約は終了3で「中断/未判定」と記録し、技術検証件数・経済合格数には算入しなかった。
- 新版ランチャーは校正seed・旧版計画・不一致バイナリ・不一致実行器・既存出力先を終了2で拒否。

新版の完走、全原本の集約、必須seed 42の生活・循環判定、失敗原因の報告は実測確認後に追記する。
