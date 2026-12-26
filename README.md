# 中世近代貨幣経済シミュレーション

本プロジェクトは、100人村を最初の参照モデルとして、経済学・経済史の知見と照合できる経済シミュレーションを研究開発します。長期的には、古代から現代・架空世界までの制度を組み合わせられる、ゲームエンジン非依存の経済ライブラリを目指します。

## 目次
- [中世近代貨幣経済シミュレーション](#中世近代貨幣経済シミュレーション)
  - [目次](#目次)
  - [プロジェクト概要](#プロジェクト概要)
  - [開発環境](#開発環境)
  - [インストール手順](#インストール手順)
  - [フェーズ1の目標](#フェーズ1の目標)
  - [テスト駆動開発（TDD）](#テスト駆動開発tdd)
  - [プロジェクト構成](#プロジェクト構成)
  - [コンパイル手順](#コンパイル手順)
  - [テスト実行とコードカバレッジの確認](#テスト実行とコードカバレッジの確認)
  - [使用ライブラリ](#使用ライブラリ)
  - [実行方法](#実行方法)
  - [性能と拡張性](#性能と拡張性)
  - [ドキュメント](#ドキュメント)
  - [ライセンス](#ライセンス)

---

## プロジェクト概要

このシミュレーションの目的は、中世近代における貨幣流通とその影響を観察することです。  
ゲームや物語の世界で使用できる経済システムとして応用できるように設計されています。

シミュレーション内でのエージェント（NPC）は、  
労働・消費・貯蓄を行い、市場で商品を売買したり,政府から税金を徴収されたりします。  
現行の CLI では日次の生産・取引・価格変動を観測できます。戦争や飢饉などの経済イベントは設計上の拡張項目です。

---

## 開発環境

C++17、GCC 14、CMake、GoogleTest 1.14.0 を使います。CI は Ubuntu で動作します。検証済みのツールの組合せと環境ごとの扱いは [貢献ガイド](CONTRIBUTING.md#ビルドと検証) を参照してください。

---

## インストール手順

```bash
git clone https://github.com/sora-kisaragi/MiddleAgeEconomySim.git
cd MiddleAgeEconomySim
```

---

## フェーズ1の目標

- 100人村を参照モデルとして会計・決済・保存則・再現性・監査の実装健全性を検証する（既存①〜⑤、Issue #84）。経済の成立・破綻・回復は別のシナリオ評価とする。
- 先行研究・経済理論・歴史資料との比較を並行し、主体の意思決定と制度の適応能力、感度、乖離の説明を優先する（Issue #184）。
- 検証済みモデルを基準に、資金・硬貨・複数通貨・銀行・信用等を独立利用できるライブラリへ発展させる。
- 将来はUnity・Unreal Engine等への組込み、プレイヤーとLLMエージェントの自律生活、天候・作物・物理・物流・人流・情報伝達との連携、Steam向け社会シミュレーターを検討する。

実装健全性・シナリオの経済結果・モデル妥当性は別々に評価します。基準シナリオの既存成功閾値と旧版結果は保持し、今後の統合判定は版管理した計画のレビューを経て変更します。詳細は[モデル評価方針](wiki/Model_Validity_Policy.md)を参照してください。詳細は[長期目標と研究開発ロードマップ](wiki/Project_Vision.md)を参照してください。

> 現行コードでは `Person` などの構造体と `Agent` などのクラスを併用しています。
>
> **開発手法**: このプロジェクトはテスト駆動開発（TDD）を採用し、機能実装の前に
> テストを作成することで品質と設計の整合性を確保します。

---

## テスト駆動開発（TDD）

このプロジェクトでは、テスト駆動開発（Test-Driven Development）の原則に従って開発を進めます：

1. 最初にテストを書く（機能実装前に失敗するテストを作成）
2. テストが失敗することを確認する（Red）
3. テストが成功するための最小限の実装を行う（Green）
4. コードをリファクタリングする（Refactor）
5. この流れを繰り返す

TDDを採用することで、以下のメリットを得られます：
- 設計の明確化
- バグの早期発見
- リファクタリングの安全性向上
- ドキュメントとしてのテスト

詳細は[テストの実施方法](wiki/Testing%E2%80%90Guidelines.md)をご参照ください。

---

## プロジェクト構成


    MiddleAgeEconomySim/
    ├── .github/               # GitHub関連ファイル
    │   ├── ISSUE_TEMPLATE/    # Issueテンプレート
    │   └── workflows/         # GitHub Actions設定
    ├── src/                   # ソースコード
    │   └── main.cpp           # メインファイル
    ├── include/               # ヘッダーファイル
    │   ├── agent/             # エージェント関連ヘッダ
    │   ├── market/            # 市場関連ヘッダ
    │   └── system/            # システム関連ヘッダ
    ├── tests/                 # テストコード
    │   ├── agent_tests/       # エージェントのテスト
    │   └── market_tests/      # 市場のテスト
    ├── data/                  # 設定・データファイル
    ├── docs/                  # ドキュメント
    ├── wiki/                  # Wiki関連ファイル（既存）
    ├── .gitignore             # Git無視設定
    ├── CMakeLists.txt         # CMake設定ファイル
    ├── README.md              # プロジェクト説明
    └── LICENSE                # ライセンス情報

> 注: 空のディレクトリはGitで追跡されないため、各ディレクトリには`.gitkeep`ファイルを
> 配置しています。これによりディレクトリ構造がリポジトリで維持されます。

**`/wiki/`** フォルダには要件定義書や設計書をGitHub Wikiとして格納します。  
これにより、システムの進行に伴って適宜内容を更新・補足できます。

Github Copilotにシステム要件を認識させるためにこちらのプロジェクト内に保管します。

---

## コンパイル手順

リポジトリのルートで実行します。

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
```

GoogleTest の取得に失敗した場合は [貢献ガイド](CONTRIBUTING.md#ビルドと検証) のローカル依存指定を参照してください。

---

## テスト実行とコードカバレッジの確認

```bash
ctest --test-dir build --output-on-failure
```

フェーズ1の構成ではコードカバレッジ収集は無効です。CTest は登録済みテストの合否を確認します。

---

## 使用ライブラリ

CLI は C++ 標準ライブラリを使用します。テストの構成時に CMake が GoogleTest 1.14.0 を取得します。

---

## 実行方法

コンパイル後、以下のコマンドでシミュレーションを実行できます。

```bash
./build/MiddleAgeEconomySim
```

同じ初期条件で価格の推移を比較できます。日末には物価指数と前日比、終了時には総資金を表示します。

```bash
./build/MiddleAgeEconomySim --scenario balanced --days 3
./build/MiddleAgeEconomySim --scenario shortage --days 3
./build/MiddleAgeEconomySim --scenario oversupply --days 3
```

比較シナリオは小麦を基準100とする固定バスケットです。3日間の指数は、均衡で100・100・100、品不足で110・120・130、供給過剰で90・80・70となります。
`--csv PATH` で日次観測を保存できます（指定したファイルは上書きします）。

```bash
./build/MiddleAgeEconomySim --scenario shortage --days 30 --csv shortage.csv
```

CSVの列は `day,price_index,change_percent,total_money` です。ヘッダに続いて完了した日を1行ずつ保存します。前日比の単位は%、初日の基準指数は100です。ファイルを開けない場合や書込失敗は非0で終了し、中断した日の行は出力しません。
`--help` で指定可能な引数を確認できます。引数なしでは小麦とパンの5日間デモを実行します。


---

[2026-11-11 開発・検証レポート](docs/reports/2026-11-11/README.md) に、確認時点の実装状況・100日観測・テスト結果・既知の制約を記録しています。

## 性能と拡張性

100人村の意思決定では、売買・所得は最大7日の観測期間、雇用主は前日の割当に絞って集計します。旧設定Q・seed 42の91日実行（日次・時系列CSV）では、履歴取得の変更により所要時間が143.259秒から88.461秒に短縮しました。[第3ラウンドの実測と出力の照合](docs/reports/2026-12-20/README.md) に測定条件と制約を記録しています。

商品ごとの価格更新には価格の上下限と整数丸めがあります。地域間物流、イベント、大規模な NPC 処理は拡張項目です。現行のシナリオと検証規模は [開発・検証レポート](docs/reports/2026-11-11/README.md) を参照してください。

---

## ドキュメント

設計書と規約はリポジトリ内の `wiki/` を参照してください。公開 GitHub Wiki への同期状況は [Issue #27](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/27) と実行結果で確認できます。

- [長期目標と研究開発ロードマップ](wiki/Project_Vision.md)
- [モデル評価方針](wiki/Model_Validity_Policy.md)
- [要件定義書](wiki/Requirement.md)
- [基本設計書](wiki/High_Level_Design.md)
- [詳細設計書](wiki/Low_Level_Design.md)
- [ブランチ戦略](wiki/Branch%E2%80%90Strategy.md)
- [コーディング規約](wiki/Coding%E2%80%90Standards.md)
- [テスト規約](wiki/Testing%E2%80%90Guidelines.md)
- [貢献ガイド](CONTRIBUTING.md)

---

## ライセンス

このプロジェクトは、[Apache License](./LICENSE)の下で公開されています。

---

## 決済ジャーナルの保存と復元（#56）

```sh
./build/MiddleAgeEconomySim --scenario balanced --days 3 --journal balanced.journal
./build/MiddleAgeEconomySim --scenario balanced --recover-journal balanced.journal
```

同じビルドと開始シナリオで、確定済みコマンドと残高を読み直します。
復元は `last_committed_day`、`incomplete_day`、`partial_tail` を表示します。
途中の完全な決済は診断・再送照合の対象に含め、未完了日は通常の日次CSVに載せません。
先頭や途中の完全レコードが破損した場合は異常終了し、ファイルは保全します。
ジャーナルは新規パスにだけ作成でき、CSVおよびタイムラインと保存先を分けます。
個別ファイルの実行管理と主体別出力は#57で追加します。

## 確定日の実行データを保存（#57）

```sh
./build/MiddleAgeEconomySim --scenario balanced --days 3 --run-dir balanced-run
```

新しい実行フォルダには初期設定 `config.json`、正本 `journal.bin`、各確定日の
主体別・在庫別・部門別CSVと `day.json`、各ファイルのSHA-256と実行状態を持つ
`manifest.json` を保存します。フォルダ名をrun_idとして使い、既存フォルダは再利用しません。
計算と書き出しが異なる結果になった場合、確定日と出力済み日を別に表示します。
manifestが欠けていても、`--scenario balanced --recover-journal balanced-run/journal.bin` で日確定を確認できます。

日次処理の段階も調べる場合は、`--run-dir balanced-run --timeline balanced-trace.csv` のように
保存フォルダと別の新規ファイルを指定できます。タイムラインは診断用で、正本やmanifestには含めません。

## 保存済みの実行からHTMLを再生成（#58）

```sh
./build/MiddleAgeEconomySim --regenerate-report balanced-run
./build/MiddleAgeEconomySim --regenerate-report balanced-run --report-out balanced-summary.html
```

保存済みの設定、確定日、実行ID、ファイルのSHA-256を照合して、単独で開けるHTMLを生成します。
初回の出力先は実行フォルダの `report.html` です。再試行は未使用の出力先を指定できます。
計算状態、レポート状態、参照した確定日と収録日、保存先がCLIに表示されます。
途中終了の実行からは公開済みの確定日だけをHTMLに載せます。

### 期首の性格生成を調べる

標準村の性格生成を確認するには、同じ設定とseedで次を実行します。日次処理は開始せず、日0の乱数試行をCSVで標準出力へ出します。

```bash
./build/MiddleAgeEconomySim --inspect-personality --scenario village-standard \
  --village-config validation/village-v1/baseline-v1.json --seed 42
```

`actor_id` を固定して `(seed, actor_id, day, phase, trait, ordinal)` で比較します。
`accepted=0` の試行は `trait_value` が空です。日次実行・保存・回復・レポート再生成のオプションとは併用できません。

## 生活と生産の設定 v1（#61）

`circulation::validateSettings` で、ゲームを開始する前に食料換算・必要量・Day 0充足、
生産レシピ・設備・賃金・道具・商人の取扱量・原料の調達経路を検証できます。
検証後はコピーを固定し、初日労働能力はDay 0充足から計算します。

`fixtures/circulation/v1/four-person.manifest` は、4人・4事業の会計テストの入力と期待値です。
各事業の初期現金は100、村全体で400。賃金は各人12、合計48、所得税は1000bpsです。
小麦4・木材2を製パンへ納品し、パン4を商人が仕入れて家計に1個ずつ販売します。
日末現金は農場96、林業90、製パン98、商人100、家計各3、政府4、金貸0です。
固定判断列は共通決済を使用するテストで照合します。日次CLIへの新しい規則の接続は
#62〜#71、100人村の基準設定は#73で行います。

| 設定フォーマット | 係数版 | 内容 |
|---|---|---|
| 1 | `proposal-20261111-v1` | ④の初版係数、小麦1・パン2の食料換算、必要2、初日能力4〜8、4商品と4レシピ、道具耐久20、商人取扱4単位/労働 |
