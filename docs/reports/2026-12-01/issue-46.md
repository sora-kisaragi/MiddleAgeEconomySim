# Issue #46 道具の所有・摩耗・破損廃棄

作業日: 2026-12-01 JST。関連: https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/46

ToolIdごとの所有者・保管/装備/廃棄状態・初期/残耐久・簿価を共通決済へ追加しました。
道具数量は未廃棄ToolId件数から導出します。生産・加工出力・市場売買を同じ台帳へ接続し、
装備・摩耗・破損・再送・失敗時の資産保全を検証しました。

## 基点・確認範囲

- 最新main: `ebed41c00053a15aa52518bfab52bacca1726e17`（PR #120のマージを確認）。
- 着手時の進行中PR: 0件。未解決Issue一覧、関連#44/#45/#46とコード、AGENTS/CONTRIBUTING/開発手順、同じmainの要件・HLD/LLDを確認。
- 採用された②の設計ページ（page_0fac670354188191a6886aa9c85998c6）のTool・道具耐久・A06規則を読み、実装範囲を照合。
- Wiki本体との同期一致は今回未検証。リポジトリ内wiki/を参照・更新。
- 実装コミット: `7715e2eed1f784d028ead497d867a940c3e57b15`。
- 最終コード/テストコミット: `abe1a888838b5ecaf107ebb2e87381b1c5397c63`。

## 全受入条件の照合

| Issue #46の条件 | 実装・検証根拠 |
|---|---|
| 所有者別数量=未廃棄ToolId件数 | goodsBalanceはToolRecordから導出。独立balances行は0でも初期化拒否。生産・レシピ出力でID作成、移転でowner変更、破損で数量減少。期首道具をRuntimeGoodsの商品収支監査にも含める |
| 装備で数量不変、移転で耐久不変 | Equip/Storeを同じSettlementServiceへ実装。PaidGoods/Transferは未使用Stored品をID昇順で移す。売買時の双方現金・所有者・耐久・数量を固定fixtureと実日次/市場呼出しで確認 |
| 耐久0の破損廃棄は一度、IDと履歴を保持 | Wearで残耐久0へ到達した候補にBroken/商品Disposalを記録。Disposedレコードは削除しない。再送は保存結果を返し、新Commandでの再摩耗は拒否。故障注入で破損前状態と履歴を保全 |
| 使用済み道具の売買拒否 | 摩耗済み品/装備品を候補から除外し、所要数がなければUsedTool。現金・所有権・商品/道具履歴は不変。独立probeで使用済み/未使用混在時の選別も確認 |

全条件達成・マージ後クローズ可能。#46の残受入条件・阻害依存はありません。
Issueをクローズする操作・マージは行っていません。

## 実装上の契約

- GoodsSetup.tool_productsに初期耐久、toolsに期首レコードを指定。商品名による特別扱い・架空の耐久係数は追加しない。
- ToolCommandは既存CommandId名前空間、権限・状態版・時刻検査、候補状態のswap公開を使用。所有者の不一致、無効ID、不正遷移、摩耗0/超過を拒否。
- ToolEntryは生成/装備/保管/移転/摩耗/破損と、所有者/耐久の前後を記録。生成の耐久は0→初期耐久。
- 道具を汎用商品消費・任意廃棄やレシピ原料で消せない。数量の独立更新経路を閉じる。
- 生産/加工はToolIdを期首最大値の次から固定順で採番。廃棄IDを再利用しない。ID上限時は原料・労働・商品・履歴を全て保全。
- 売買は相手口座への現金移転と同じ候補内で所有権移転。取得代金をID順に商と余りで配賦し、簿価合計を代金に一致させる。無償移転では簿価も保存。
- 期首簿価を保持し破損で残簿価を0にする。摩耗費計算・材料原価配賦は#49、正式Quote/卸売・小売は#47、正式使用係数・日次使用スケジュールは#67/#71。
- HLD/LLDとCONTRIBUTINGに設定方法と移行手順を追記。GUI変更なし。

## 作業側の検証

Linux/GCC14.2.0/C++17/CMake3.31.6/GoogleTest1.14.0。
CMake/CTest実体は `/workspace/scratch/e3a57066464d/cmake-runtime/cmake/data/bin/`。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug \
  -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=/workspace/scratch/43766858b273/googletest
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
git diff --check
```

最終コードabe1a88でconfigure/build/CTestと差分検査は成功。

```text
100% tests passed, 0 tests failed out of 291
Total Test time (real) = 1.23 sec
```

基点282件＋新規9件。初回追加7件の289/289成功後、ID上限/資金不足と破損時例外の2件を追加し291/291成功。
最終履歴改善後も291/291成功。新規試験は独立商品残高・不正な初期状態の拒否、
道具IDの再送/競合、売買のAfterInput/AfterDebit/AfterCredit/BeforePublish故障注入、
装備/移転/摩耗/破損、加工出力、実simulateDay→Market.transact→装備/破損/監査を含みます。

CLIをCSV/timeline付きで各3日実行し、日番号・指数（相対誤差1e-12）・整数現金を照合しました。

| シナリオ | 終了コード | 指数（日1/2/3） | 毎日現金 |
|---|---:|---|---:|
| balanced | 0 | 100/100/100 | 7000 |
| shortage | 0 | 約110/120/130 | 7000 |
| oversupply | 0 | 90/80/70 | 7000 |
| demo | 0 | 約93.3333/86.6667/80 | 8000 |
| days 0 | 1 | 不正日数拒否 | — |

同じコードの標準CLI試験は全CTestにも含まれます。CLIのdemoを含む手動照合は7715e2e時点、
最終差分は生成履歴の耐久前値だけで標準CLIは道具を生産しません。
ログ: `/tmp/1201-{config,build,build2,build-final,ctest,ctest2,ctest-final}.log`、
`/tmp/1201-cli-results.json`、`/tmp/1201-cli-*`。
別OS/コンパイラ、ASan、カバレッジ、永続化障害は未検証です。

## 独立レビュー

### 初回: 7715e2e

新規の独立レビュー担当がgit archiveした別ソースから別バイナリをビルド。
道具9/9成功、既存buildの全CTestを独立再実行し291/291成功。
独自probeで使用済み/未使用混在選別、取得代金11の2個配賦6+5、廃棄済み除外、
廃業後拒否/既存結果再送、snapshot値コピーを確認。
別CLIの4シナリオ各3日で終了0、指数・現金を照合し、不正daysは終了1。
重大指摘なし、4受入条件達成と判定。
軽微な指摘「Createdのdurability_beforeを0にして差分再計算を明確化」をabe1a88で対応し、専用assertを追加。
ログ: `/tmp/tools46-review/{build,tests,probe-build,probe,cli-build}.log`、
同ディレクトリのcli.json、シナリオ別stdout/stderr、`/tmp/tools46-review-ctest.log`。

### 最終: abe1a88

別の新規レビュー担当が最終abe1a88をgit archiveした別ソースから別バイナリを作り、道具9/9成功。
全CTestを独立再実行し291/291成功。別CLIの4シナリオ各3日で指数・現金・CSVを照合し、
不正days=0は終了1。重大指摘なし、#46の全4受入条件達成と判定。
ログ: `/tmp/tools46-final-review/{tests.log,full-ctest.log,cli-results.json}`。

## 公開状態

GitHubへのpushは自動承認審査で「外部へのコード公開に明示的な許可がない」として拒否されました。
その後ユーザーから本日24時（12月2日0時JST）までのpush・PR作成・検証レビュー後のマージの明示承認を取得。
通常git pushは資格情報なしで失敗したため、接続済みGitHub APIで同じtreeを公開する。
公開tree一致とCI成功を確認してからマージし、Issueの全条件を照合してクローズする。

最初に取得できた時刻は17:15:12 JSTで、これ以前の調査時間は測定区間に含めない。
終了・公開・マージ時刻と結果はPRへ記録する。
