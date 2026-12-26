# #84 単独B0原本を正式80本に対応付ける検証契約案

2026-12-27 JST、[調査基点 10cb6ab](https://github.com/sora-kisaragi/MiddleAgeEconomySim/tree/10cb6aba871b57506701c35d28631edf7db8e78b)。[証拠対応表の次工程2](issue-84-evidence-matrix.md) を具体化したレビュー案。**取込は未実装、同版80本は未確認、正式受入は未判定。** この文書では取込用データも acceptance.json も生成していない。

提案するのは、原本を参照する版付きの対応表を読み、検証済みの80枠を集約器に渡す別の入力経路。単独実行を一括実行として記録すると、実行時の suite、開始順、どの試行を採用したかが失われる。元の索引は残し、既存の一括入力経路は変更しない。旧結果の内訳は [#223](https://github.com/sora-kisaragi/MiddleAgeEconomySim/pull/223)、保存先の識別子とZIPのSHA-256は[既使用索引](issue-206-history.csv)を引く。

## 1. 現行の入出力と拒否条件

| 入口 | 実装で確認できる条件 | 取込設計への制約 |
|---|---|---|
| [共通実行器](../../../scripts/validation/run_village_suite.py) の verify_plan、main、run_suite | 凍結計画、条件・期間・seed・設定ファイル、実行バイナリのhashと版、新規出力先、ID重複を検査。索引を planned → running → complete または abnormal と更新。計算終了0、verify_runで完走、HTML再生成終了0がcompleteの条件 | --suite acceptance は80本を起動する。既存原本の読取りには使用しない。通常のbaselineは10本だが、[単独実行器](../../../scripts/validation/run_village_baseline_seed.py)は1本に絞ってrun_suiteへ渡す |
| [改訂版の回収器](../../../scripts/validation/collect_village_baseline_revision.py) の extract、verify_technical、replay_audit、replay_economy、collect | v2〜v4限定。圧縮物・同梱SHA、baselineの単一行、凍結実行器、manifest・HTML、独立監査と経済判定の再生成一致を検査。未完走はincomplete。商業容量・労働設定・必須42を含む旧ゲートは別に集計 | 検査を再利用する。v1は対象外。v1専用の凍結検査経路をレビューするまで取込保留。[v4固有の承認済み計画SHA・登録対照の受領記録](../../../scripts/validation/run_village_baseline_v4_seed.py)と容量照合も省かない。集計の終了値だけで原本を選ばない |
| [集約器](../../../scripts/validation/assemble_village_acceptance.py) の document、formal_runs、has_expected_layout | matrix/run-index.json に maes.village-run-index.v1、suite=acceptance、計画SHA・実装版・バイナリSHA・基準設定SHA、固定80行の順序を要求。各行の状態、manifestとjournalのhash、監査の同一性、監査表5件、完走状態を確認 | 単独baseline索引を置くと配置不一致。欠落は未判定。形式・hash等の例外はset_resultで該当検査を未判定としevidence_errorを記録。abnormal行は失敗、その他の非完走行は未判定として集計する |
| 同集約器の economy、comparisons、collapse | 監査済みjournalが登録されているときに経済・介入の対象journalを比較。全B0経済は判定済み件数を扱い、V01は42の実際の成否を使う。collapseはfailed優先、全passedのみ合格 | formal_runsだけではmanifest掲載全ファイルの再検査、全対照journalの対応は保証されない。途中まで登録されたjournalや単独の判定JSONで取込成功を認めない |

旧集約器の --plan、--evidence、--out と[配置](../2026-12-02/issue-84.md)はそのまま維持する。新経路は明示指定時だけ有効とし、一括索引と取込指定の併用、エラー時の別経路への自動切替を拒否する。入力方式と検査器自体の版を結果に残す方法は、新版スキーマと併せてレビューする。

## 2. 取込単位と照合順序（提案）

### 対象を先に固定する

1. 承認した計画の原バイトSHA-256を起点に、build_revision、binary_sha256、baselineの実体と files_sha256 全件、formal_verifier の git_revision・paths_sha256・experiment_runner_sha256、経済判定プロファイルと判定器、対応する検査器の版を固定。完全長・完全一致で判定する。計画内の自己申告だけに依存せず、レビューしたコミットの原本・ビルド証跡と照合する。実行workflowのheadとビルド元commitは別項目。未確認は保留、矛盾は拒否。
2. 版ごとに正式用途の出所を宣言する。B0は単独baseline 10件、残りは同版の正規shocks一式50件とpolicy一式20件を最初の対象とする。後二者の単独分割は仕様外。校正・smoke・repro・performance・表示fixture・独立評価候補は対象外。同じIDを持つ再現実行も除外する。v1/v2のバイナリ一致、v2/v3の設定一致、v3/v4のバイナリ一致はいずれも版の一致を意味しない。
3. 各原本に配信元、実行ID・試行番号、実行日時と時差、成果物ID、保管物の識別子、信頼する配信記録または保存記録のSHA-256、原索引の相対パス・SHA-256・元の行番号を結ぶ。配信記録と保管記録のどちらを確認したか明示する。ZIPなら外側、内側tar.zstと同梱チェックサム、ディレクトリなら事前に保全したファイル一覧と各hashを検証する。後付けの自己計算値だけでは出所未確認。URLの期限切れと原本の欠損を区別する。
4. 同一枠の再試行や重複があれば全候補を記録し、取込を止める。事前の採用規則と承認済みの出所指定が揃うまで一意としない。経済結果、ファイルの並び、更新時刻で採用しない。先行停止や不採用分も消さない。

### 枠と原本を一対一に結ぶ

正規順は凍結実行器の matrix("acceptance") と下表を照合して確定する。各条件内のseed順は文字列で **1、7、17、42、101、2027、65537、104729、1000003、4294967291**。実行日数は整数365。IDは条件・seed・日数をハイフンで結び、接尾辞なし。例として B0-42-365 は4番目。文字列の数値化、ゼロ埋め、空白除去による一致は認めない。

| 位置（1始まり） | 元suiteと条件 | 同じseedで必要な対照 |
|---|---|---|
| 1〜10 | baseline各1行、B0 | なし |
| 11〜40 | shocks、S50・D150・O150の順に各10 | B0 |
| 41〜50 | shocks、SD | B0・S50・D150 |
| 51〜60 | shocks、L20（#80） | B0 |
| 61〜80 | policy、PMIN・PFIX各10 | S50・B0 |

[単独ジョブの起動順](../../../.github/workflows/issue-78-baseline-v3.yml)は42が先頭。単独原本の到着順を保存し、対応表だけを正規順に並べる。複数行の原索引は元suiteの期待順と先に比較し、乱れを並べ替えて救済しない。IDと（条件、seed、日数）の両方で重複・欠番・余分・別名を検出。元の索引SHAと行番号の再使用も拒否する。件数だけで判定しない。

### 行ごとの検査と保全

- 原本を読取り専用にし、展開・再監査は原本外の新規作業先で行う。絶対パス、親参照、リンク、特殊ファイル、正規化後の衝突、重複メンバー・重複JSONキーを拒否。原索引のargvは記録として読み、実行しない。入力と出力が重なる場合や既存出力への上書きは開始前に止める。
- 原索引はスキーマ、suite、件数、型、版、行の順序とIDを確認。config.json、manifest.json、監査、経済・介入証拠の対応する項目と突合する。scenario は village-standard。configのsource_config_sha256は基準設定、config本体のhashはその実行のmanifestと照合する。索引の確定・出力日は整数365、manifest・監査では正規の十進文字列「365」。incomplete_day はmanifestでnull、終了理由finished、計算・出力ともcomplete。索引の計算・HTML終了値はともに0、report.html のSHAも一致が必要。
- 対象版の verify_run でmanifest掲載全件の一意性とhashを再検査。config.json、journal.bin、Day 1〜365の各 actors.csv・day.json・inventory.csv・sectors.csv を必須とし、範囲外の日次も拒否。索引のmanifest・journal hash、監査のjournal hash、監査JSONと actors・daily・intents・loans・products の各CSVを読み直す。独立再監査と原監査の一致を求める。監査に計画SHAがない場合は、その版・設定・ID・journalと対応する原索引を通して計画に結ぶ。
- B0全10件で登録済み判定器による原本からの再集計一致を確認。economy.json は build_revision、計画、設定、ID、seed、journal、終了条件と判定を結ぶ。[介入比較](../../../scripts/validation/compare_village_interventions.py) は対象70件の trial_journal_sha256 に加え reference_run_ids・reference_journals のキー集合と値を上表の全対照に突合する。formal_scope と reached_formal_duration が真、PMIN・PFIXでは regulation.status が verified であることを確認する。比較証拠不足と実行原本不足を別に報告する。
- 各枠に元の相対位置、期待値と実測値、判定理由、検査済みファイルと完全SHA、検査器の版を残す。原本を再読する際は同一バイトであることを検証し、検査中に変化した入力は拒否。全枠の検査後にのみ対応を確定し、途中例外で一部のjournalだけを下流へ公開しない。原索引のstateやacceptance欄を更新しない。

## 3. 判定と引き渡し

| 状況 | 提案する処理 |
|---|---|
| 原本が79本以下、未入手、planned・running、途中停止 | 80枠の充足は未判定。欠番と最後の確認日を残し、集約に渡さない。日次の連続出力を確定日と同一視しない |
| 出所・版・型・順序・hash・監査の不一致、余分な行、重複 | 入力拒否。対象枠と全候補、違反理由を保存。欠測の穴埋めや他版への切替は禁止。正式一式は未判定 |
| abnormal、保存則違反、容量や設計の不適合 | 既知の失敗と適用範囲を保持。異常実行・保存則違反の比較を止める。原本が読めても設計準拠と扱わない。旧 #78 ゲートの結果も別記 |
| 監査済みの完走B0でeconomic_statusがfailed | 有効な経済判定として保持し、同版比較に残す。必須42の失敗を別seedで置換しない。旧v1の計算健全性10/10、S成功0/10を維持 |
| 80枠全件が一意かつ原本検証済み | ここで初めて検証済みの対応を下流に渡せる。判定・比較資料が欠けた項目は未判定。比較前に全対照を照合する。再現・性能・実3650日・表示・故障・readinessなど[残る証拠](issue-84-evidence-matrix.md)も別途必要 |

「80枠未充足」と「確認済みの失敗」は同時に記録できる。旧collapseのfailedを未判定に書き換えない。新経路の取込診断は受入結果と分離し、欠損時に仮の合格行や仮の総合判定を出さない。新版のV（実装）、S（シナリオ）、M（妥当性）の判定定義は別レビュー。取込成功からMを推定しない。

## 4. 実装担当への引き継ぎと受入テスト案

1. 先に版別の出所一覧・利用可能な凍結検査器・再試行の採用規則をレビューする。[保存コミットの実行器](https://github.com/sora-kisaragi/MiddleAgeEconomySim/blob/642179102440cce7bc92cc82355875de763ecefd/scripts/validation/run_village_suite.py) のSHA-256は `0d5ef474d1ca80b5c48db1f16cefa6544f2279f71eff01aa9ce184e492e93025` で v1〜v4 の登録値と一致。これだけでは各版の独立監査器・判定器の検証を代替できない。
2. 次に検証専用の読取り処理と診断形式を分離して実装する。旧CLIの挙動は回帰試験で固定。集約器への接続は、原本の参照方法、出所記録、失敗の伝播を独立レビュー後に進める。実行器の起動や原本の書換えは不要。
3. 以下は将来の試験仕様。既存の[実行器](../../../tests/validation/test_village_suite.py)・[回収器](../../../tests/validation/test_collect_village_baseline_revision.py)・[集約器](../../../tests/validation/test_assemble_village_acceptance.py)の試験を再利用する。試験用データは正式証拠から隔離する。

| 試験入力・操作 | 期待結果 |
|---|---|
| 同版の単独10件を逆順で受領、正規50件と20件を追加 | 80枠の写像が到着順によらず同一。42は4番目、L20は一度だけ。各枠から原索引の行とhashへ戻れる |
| 1件除去、同じIDで80件に戻す、余分な81件目、shocksの2行交換、再現用B0を代入 | 欠落のみなら未判定。重複・余分・順序違反・用途違いは拒否。いずれも下流へ渡さない |
| v2に同設定のv3を混入、別検査器、seedの数値化、別条件、日数違い、ID接尾辞、単独索引のsuiteだけ変更 | 各変種を個別に拒否し、相違項目を特定 |
| 途中353日、abnormal、終了値非0、365日目CSV欠落、監査表・HTML・journal差替え、出所SHA違い | 完走扱いなし。途中・異常・不一致を区別。最後の正常枠まで検査済みでも部分公開なし |
| 全80本の原本あり、SDのD150参照欠落、PFIXのS50を他seedに交換 | 原本の充足と比較証拠の欠損・不一致を分け、該当比較を合格させない |
| 42の経済失敗と別枠の欠測を同時に入力、次に欠測だけ解消 | 前者は充足未判定かつ既知のS失敗。後者でも旧V01の失敗を保持。全B0判定済みと経済成功数を分離 |
| パス逸脱・重複メンバー、検査中の別プロセスによる入力差替え、既存出力、途中例外、旧一括入力との併用 | 停止、取込処理による原本・既存出力の変更なし（前後hashを記録）、作業先外への書込なし。この表の取込試験でシミュレーション呼出0 |

実装着手前に #84 で対象版と入力仕様の承認を確認する。#206の登録保留、旧ゲート、受入閾値、正式実行の判断は本提案で変更しない。
