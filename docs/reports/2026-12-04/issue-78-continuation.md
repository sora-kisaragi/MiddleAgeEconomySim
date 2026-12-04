# Issue #78 正式ベースラインの継続実行

対象: [Issue #78](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/78)、
[ドラフトPR #183](https://github.com/sora-kisaragi/MiddleAgeEconomySim/pull/183)。

正式10シードを同時に1台で走らせると前回は各実行が遅くなった。
凍結済みの実行器の実行一覧から1シードずつ取り出し、別々のホストで実行できるようにした。
凍結版のシミュレーター、実行器、設定、閾値、監査器および経済判定器は変更していない。
出力先は毎回新規とし、元の中断記録は上書きしない。

`.github/workflows/issue-78-baseline.yml` は同一リポジトリ内のPR #183の作業ブランチに限定する。
文書だけの更新では正式実行を再起動しない。
ビルドで凍結済みバイナリと同一のSHA-256を再現できない場合、シード実行へ進まない。
各シードは独立したジョブで実行し、一つの失敗で他のジョブを打ち切らない。
各成果物はそのシードのrun index、元の日次出力と確定ジャーナル、manifest、レポート、
独立監査表、判定JSON、実行ログを保持する。中断時は存在する出力だけを保持する。
成果物の保存期間は14日であり、完了後に正式証拠を別途保管する。

同じ凍結バイナリを連続稼働できるLinux x86-64のホストでは、
PRブランチをチェックアウトし、凍結版ソースを別worktreeに準備して、
次のコマンドで同一の実行・監査・判定経路を使える。

```sh
git worktree add --detach ../maes-frozen 642179102440cce7bc92cc82355875de763ecefd
python3 -B scripts/validation/run_village_baseline_seed.py \
  --plan validation/village-v1/plan.json \
  --runner ../maes-frozen/scripts/validation/run_village_suite.py \
  --binary /absolute/path/to/frozen/MiddleAgeEconomySim \
  --seed 42 --out /absolute/path/to/new/B0-42
```

各シードのrun indexは基準実行一覧の1行分であり、10シード分の集計結果ではない。
CLIと監査が正常でも経済判定は不合格になり得る。計算異常、経済不合格と未判定を分け、
全10本の完走・監査を照合して成功数と失敗理由を集計する。
seed 42の経済不合格が確定した場合は、旧結果を保存して設定を新版として凍結し、
全正式条件を再実行する。実行方法の追加だけでIssueを完了とは扱わない。
