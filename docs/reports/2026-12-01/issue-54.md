# Issue #54 明示的出資と利益分配の承認

2026-12-01 JST。開始19:56:40。
基点main `34b1a3fcb50654f37d4d37f5b3d9c42a7ee130ab`。
初回コード/独立レビュー `0d55daadaa2bd0926934b6a537335103e79b4910`。
最終コード/独立レビュー `dfee8e194435efb7fff9dce4ea6cda949769635e`。
関連 https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/54

## 受入条件

| 条件 | 実装と根拠 |
|---|---|
| 所有者という理由だけで家計を流用しない | owner.contributeCapitalの明示依頼でのみ家計→登録所有事業の資金と払込資本を同時増減。資金不足の給与を家計が立替えない。一般送金の事業向け入金も拒否 |
| 利益/現金/留保上限、無関係所有者、期限到来債務で拒否 | 分配はphase11、gross<=min(max(0,R),max(0,cash-reserve))。元本/利息残の期日到来で拒否、部分返済後も拒否、全額返済後は成立。未計上当日利息も差引/同時計上 |
| 出資は所得/売上でなく、分配は家計所得 | 期首資本+追加払込を独立管理。出資/借入は損益/営業資金収支/家計課税標準へ入れない。承認済分配は既存累積所得税・利益/分配累積と同時確定 |
| 返還・汎用持出しを拒否、閉鎖でも返却しない | CapitalAction.Returnを拒否、事業/制度主体の一般送金を無効化。家計/事業間および制度主体を端点にする無償現物移転も拒否。閉鎖後も現金/在庫/原価/払込資本/債務を保持 |

分配は1事業1日1成功。同ID再送は保存結果、新IDの当日2回目は拒否。
留保額は日初に固定し、同日別額へ変更不可。省略は直前設定を継承し明示0と区別。
RuntimeGoods/Agent/Businessの明示APIと実simulateDayの日初留保設定へ接続。
正式な12段階資金準備・返済→分配判断の統合は#55、永続化は#56の残範囲。
事業間の原価付き物流と家計間移転は保持し、制度主体経由の持出しは許可しない。

## 作業側検証

Linux/GCC14.2.0/C++17/CMake3.31.6/GoogleTest1.14.0。
CMake/CTest実体 `/workspace/scratch/e3a57066464d/cmake-runtime/cmake/data/bin/`。

```sh
set -e
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug \
  -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=/workspace/scratch/43766858b273/googletest
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
git diff --check
```

最終全コマンド成功。403/403（基点384＋新規19）、CTest2.46秒。
新規試験は明示出資/再送/所有者・資金・上限・返還拒否、現金/利益/留保の独立上限、
当日1回と翌日成功権、部分/全額返済、未計上利息、損失持越、閉鎖時資産保持、
給与立替なし、資本/分配のDebit/Credit/AfterAccounting/BeforePublish故障と再試行、
制度主体の現物中継拒否、実日次の留保省略継承を含む。

従来の一般送金/無償家計持出しを正当な成功条件としていた32件を検出し、
明示的出資・Quote付き原料購入・家計間送金・事業間物流へ移行して境界検証を維持。
不足資金の再送試験は家計提供者を用い、原価/利息の最大整数試験は正式な借入・購入で資金を動かす。
源泉税の給与+分配持越試験は分配原資を売上−給与の実利益で用意した。
一般事業送金や旧PaidGoodsの拒否理由は新しい権限境界に合わせた。

CLI4シナリオ×3日すべて終了0、各3行、全12行の価格/総現金が期待値一致。
balanced100/100/100、shortage110/120/130、oversupply90/80/70、
demo93.3333333333333/86.6666666666667/80。現金前3種7000/demo8000。days0非0。
ログ `/tmp/1201-capital-{config,build,tests}.log`, `/tmp/1201-capital-build.stderr`,
`/tmp/1201-capital-cli-*`。
GUI変更なし。他OS/コンパイラ、カバレッジ率、永続化は未検証。

能力算出の後続Issue参照を#64から#62へ訂正し、#50報告へ訂正注記を追加した。
#64は求人/前払雇用と生産計画の接続であり、今回の能力公式実装は含まない。

## 独立レビュー

新規review_capital54が初回0d55daaと最終dfee8e1を独立レビュー。
P2を1件検出: Business→制度主体→家計の無償現物中継で持出し制限を迂回できた。
Generic Transferを同種の事業間/家計間だけに制限し、政府/金貸双方への入力・出力拒否を試験。
再現経路が両段階とも拒否され、所有者在庫が増えないことを最終版で確認した。
作業側で見つけた日次留保の省略/明示0の区別もレビューし、実日次2日回帰を確認。
最終403/403とCLI4シナリオ×3日の全価格/現金を独立再実行し、未解消指摘なし。
実operator-new故障は出資16・分配50・留保設定15、計81箇所で部分公開なし・再試行成功。
最大額の出資/分配/100%源泉徴収も成功。
記録 `/tmp/capital54-review/`、`final-ctest.log`, `final-probe.log`, `final-relay.log`, `final-cli.json`。

## 公開・マージ

ユーザーの本日24時JSTまでのpush・PR・検証とレビュー後マージ許可を適用。
報告追記後の同一treeを公開し、最終headのCI成功を確認してからマージする。
公開head/CI実行/マージSHA/完了時刻はPRとIssueに確定値で記録する。
