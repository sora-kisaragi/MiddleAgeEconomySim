# Issue #55 実日次12段階への接続

作業日: 2026-12-02 JST。開始08:51:44。
基点main: `fdb4a48c61eb0c3e02522f9909fb3e292e5abad4`。
関連: https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/55

## 受入条件

| 条件 | 実装・検証根拠 |
|---|---|
| 実CLIと同じ入口で12段階の順序とGameTimeを検証 | `main` が実際に呼ぶ `simulateDay` に `DailyPhase` 1〜12を接続。`RuntimeTimeline` は日ごとに12件の `PHASE_ENTERED` と完了時刻を記録し、順序違反・欠落を拒否。4シナリオ各3日で全段階と `DAY_COMPLETED phase=12/sequence=14` を確認 |
| 生活・操業支出後に返済、その後に分配し、当日購入へ逆流させない | 資金準備2、給与3、生産4、購入8、食事9、返済10、利益分配11を実決済入口へ接続。履歴時刻と購入時点の予算、返済後の分配上限を実日次テストで照合 |
| 日中価格固定、前日食料状態を翌日労働へ反映 | 価格更新はphase 12で一度だけ。phase 9の食事結果を翌日のphase 1で凍結する `labor_capacity` に保存し、当日phase 3/4へ遡及しないことを2日実日次で確認 |
| 同設定・seed・ビルドで履歴と日次値一致、実時計・unordered走査に非依存 | 人物・事業をActorId昇順、契約を既存の期日・LoanId順で処理。実時計を読まずGameTimeを日付・phase・決定的連番から生成。同じCLIを2回実行し、timelineと日次CSVをbyte単位で比較 |

## 実装

- 実日次を日初、資金準備、雇用、一次生産、原材料、加工、商人仕入、家計購入、食事、返済、分配、日末の順に固定した。
- 生産、購入意思、注文、消費、融資の共通決済APIへdriverのphaseを渡し、既存の資金・商品・契約履歴に実時刻を残した。
- phase 11で各事業の利益・現金・留保・期限到来債務から既存 `distributionLimit` を再評価して分配する。
- timelineを実CLIの同じ入口へ渡し、全12段階を欠落なく診断CSVへ出力する。
- HLD、LLD、Requirement、CONTRIBUTINGへ順序、翌日参照、再現性、後続Issueとの境界を反映した。

## 作業側検証

Linux/GCC14.2.0/C++17/CMake3.31.6/GoogleTest1.14.0。
CMake/CTestは `/workspace/scratch/e3a57066464d/cmake-runtime/cmake/data/bin/`、
GoogleTestは `/workspace/scratch/43766858b273/googletest` を使用した。

```sh
cmake --build build -j2
ctest --test-dir build --output-on-failure
git diff --check
```

最終407件成功、失敗0、CTest実測2.31秒。新規実日次テストはphase 2/3/4/8/9/10/11の
確定履歴、現金総額、商品移動、分配後税、翌日労働能力を検証した。同一設定を独立に
3日ずつ構築し、商品・取引・注文・所得・貸付・労働の全確定履歴と日別残高・価格が一致した。

実CLIはbalanced、shortage、oversupply、demoを各3日・各2回実行し、全て終了0。
同一シナリオ2回の日次CSVとtimelineはbyte単位で一致した。全シナリオの全日で
phase 1〜12の昇順と日次完了を確認した。価格指数はbalanced 100/100/100、
shortage 110/120/130、oversupply 90/80/70、demo 93.333333333333329/
86.666666666666671/80。総現金は前3種7000、demo 8000で全日保存された。

ログ: `/tmp/1202-build-final.log`、`/tmp/1202-targeted-final.log`、
`/tmp/1202-ctest-determinism.log`、`/tmp/issue55-cli-final/`。
GUI変更なし。他OS/コンパイラ、ASan、カバレッジ、永続化と途中再開は未検証。
永続化と再開は#56、正式な加工・原材料・生産計画の拡張は#61/#64/#67/#71で扱う。

## 独立レビュー

新規review_daily55_finalが最終コード `3c6f551e74a630b1817911fe6a76abead9ee6809`
（tree `7858e7c430815bb6fff4e595e571b87308f33e81`）を独立レビューした。
別buildをGCC14.2/CMake3.31.6/GoogleTest1.14.0で構築し、407/407件成功、
対象6/6件成功。4シナリオ各3日を各2回実行し、全8実行の終了0、stderr空、
日次CSV/timelineのbyte一致、全日phase 1〜12、完了時刻12/14、現金・商品監査を確認した。

実装上もmainの実入口、各確定履歴のphase、返済後の分配上限、購入への非逆流、
食事結果の翌日能力、ActorId/期日/LoanId順、実時計・unordered非依存を照合した。
重大・軽微とも未解消指摘なし。全4受入条件達成と判定した。
ログは `/tmp/review55-final/` の `configure.log`、`build.log`、`ctest.log`、
`targeted.log`、`gtest-targeted.log`、`cli-summary.json` と `cli/`。
既存MarketTestの未使用変数警告だけがあり、今回差分由来ではない。

## 状態

**全条件達成・マージ後クローズ可能**。残条件・阻害依存なし。
後続は#56の永続ジャーナルと、#61/#64/#67/#71の正式な生産・加工規則である。
ドラフトPRのレビュー待ちとし、マージは行わない。Issueはマージ後の整理条件を満たすまで
openのままとする。
