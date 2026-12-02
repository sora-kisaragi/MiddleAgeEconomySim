### `High_Level_Design.md`（基本設計書）

# High-Level Design (HLD)

## 1. システム概要
本システムは、中世近代を舞台にしたファンタジー世界の貨幣経済シミュレーションを実装する。  
フェーズ1では、基礎的な経済活動（生産・消費・取引）をシミュレーションし、エージェントが行動する仕組みを構築する。

---

## 2. システムアーキテクチャ
本システムは、C++ を用いたシミュレーションエンジンを中心に構成される。

```mermaid
graph TD;
    UI[ユーザーインターフェース] -->|データ入力/表示| Engine[シミュレーションエンジン]
    Engine -->|エージェントの行動| Economy[経済モデル]
    Engine -->|取引と価格変動| Market[市場システム]
    Engine -->|財の生産・消費| Resources[資源管理]
    Engine -->|イベント発生| Events[経済イベント]
    Market -->|取引データ提供| DB[データ管理]
    Resources -->|資源データ提供| DB
    Events -->|イベント影響| Economy
```

- **シミュレーションエンジン**: エージェントの行動を管理し、経済モデルを実行する
- **経済モデル**: 需要と供給を元に市場の動きを決定
- **市場システム**: 価格変動や取引処理を担当
- **資源管理**: 財の生産・消費を管理
- **経済イベント**: 飢饉、戦争などのランダムイベントを管理
- **データ管理**: 取引ログやエージェントデータを管理（フェーズ1ではローカルメモリ）

---

## 3. エージェントの構造

②会計設計の共通確定入口は `SettlementService` とする。登録簿に属する
口座の現金移転を候補状態へ適用し、保存則の検証後に残高・状態版・
CommandIdの結果を一括公開する。初期実装はメモリ内の複数先送金までで、
既存Agent／市場／日次CLIへの移行、商品・契約の複合決済、永続化は後続である。
この入口の残高を既存 `Agent.money` と同期する二重正本は作らない。

商品加工も同じ入口の候補状態へ接続し、登録Recipeに従う原料・完成品・
設定済み労働枠を一括確定する。現金と商品でCommandIdと状態版を共有する。
生産・移転・消費・廃棄も同じ商品台帳へ確定し、加工を含む商品別の
増減理由と数量を資産状態と一括公開する。期首と確定履歴から主体別収支を再計算できる。
旧日次の在庫は共通商品台帳へ移行し、未接続の実行は拒否する。
有給労働・能力・道具の正式規則との結合は後続とする。

各エージェントは、職業や経済行動に基づいた属性を持つ。

```mermaid
classDiagram
    class Agent {
        +int id
        +int money
        +vector~Transaction~ history
        +void updateState()
        +void interact(Agent* other)
    }
    class Person {
        +string job
        +int daily_income
        +int daily_expense
        +vector~string~ inventory
        +int satisfaction
        +int risk_tolerance
        +void work()
        +void consume()
    }
    class Business {
        +string product
        +int stock
        +int price
        +int workers
        +int daily_production
        +float profit_margin
        +int market_share
        +void produce()
        +void sell()
    }
    class LoanProvider {
        +vector~LoanRecord~ activeLoans()
        +int64 contract_rate_basis_points
        +void provideLoan(Agent* borrower)
        +int64 grace_days
    }
    class Government {
        +int tax_rate
        +vector~string~ policies
        +int treasury
        +float approval_rating
        +map~string, float~ sector_subsidies
        +void collectTax()
        +void implementPolicy()
    }
    Agent <|-- Person
    Agent <|-- Business
    Agent <|-- LoanProvider
    Agent <|-- Government
```

- **Person（個人）**: 労働、消費、貯蓄、交易を行う
- **Business（企業）**: 生産、雇用、販売、価格設定を行う
- **LoanProvider（金貸）**: 融資、利息徴収を行う
- **Government（政府）**: 税の徴収、価格制御、政策実施を行う

---

## 4. システムフロー

シミュレーションのメインループとエージェントの行動サイクルを示す。

```mermaid
flowchart TD
    A[シミュレーション開始] --> B[データ読み込み]
    B --> C[エージェント初期化]
    C --> D[シミュレーションループ開始]
    D --> E[エージェントの行動]
    E --> F[取引処理]
    F --> G[経済イベント発生判定]
    G --> H[価格更新]
    H --> I[税制・政策適用]
    I --> J[1日の終了]
    J --> K{終了条件?}
    K -->|はい| L[結果評価]
    K -->|いいえ| E
    L --> M[シミュレーション終了]
```

---

## 5. データの流れ

エージェント間の相互作用と基本的な取引プロセスを示す。

```mermaid
sequenceDiagram
    participant P as 個人 (Person)
    participant B as 企業 (Business)
    participant M as 市場 (Market)
    participant G as 政府 (Government)
    participant L as 金貸し (LoanProvider)
    
    P->>M: 価格情報を確認
    M-->>P: 価格情報提供
    P->>B: 商品を購入
    B->>P: 商品を提供
    P->>P: 商品を消費
    B->>M: 販売情報の更新
    M-->>B: 在庫・価格調整
    P->>G: 税金を払う
    B->>G: 法人税を払う
    G-->>M: 経済政策の適用
    P->>L: 融資を依頼
    L-->>P: 融資を提供
    L->>P: 返済を要求
    P-->>L: 返済または延滞
```

### 5.1 データ構造

各エージェントや市場、交易システムのデータ構造を示す。

```cpp
struct Person {
    int id;
    int money;
    std::string job;
    int daily_income;
    int daily_expense;
    std::vector<std::string> inventory;
    int satisfaction;
    int risk_tolerance;
};

struct Business {
    int id;
    int money;
    std::string product;
    int stock;
    int price;
    int workers;
    int daily_production;
    float profit_margin;
    int market_share;
};

struct Market {
    std::map<std::string, int> stock;
    std::map<std::string, int> price;
    std::map<std::string, int> demand_history;
    std::map<std::string, int> supply_history;
    float price_volatility;
};

struct LoanRecord {
    LoanId id;
    ActorId lender, borrower;
    Money original_principal, principal, accrued_interest;
    int64_t rate_basis_points;
    uint64_t start_day, due_day, last_accrual_day;
    LoanState state;
    int64_t grace_days;
    Money total_interest_accrued, principal_repaid, interest_repaid;
    Money principal_written_off, interest_written_off;
};

struct Government {
    int id;
    int money;
    int tax_rate;
    std::vector<std::string> policies;
    int treasury;
    float approval_rating;
    std::map<std::string, float> sector_subsidies;
};
```

### 5.2 経済イベント

シミュレーション内では以下の経済イベントが発生します。

- **飢饉**: 食料価格の高騰と個人満足度の低下
- **戦争**: 武器需要の増加と労働力の減少
- **疫病**: 労働者数の減少と市場取引量の縮小
- **技術革新**: 特定産業の生産効率向上と価格下落

これらのイベントは一定確率で発生し、経済全体に影響を与えます。

### 5.3 価格メカニズム

市場では需要と供給のバランスにより価格が決定されます。

- 需要が供給を上回る場合、価格は上昇
- 供給が需要を上回る場合、価格は下落
- 価格変動は商品ごとの価格弾力性に影響される

フェーズ1では日中の約定価格を固定し、商品別の日次需給から日末に翌日の価格を決定する。
供給には持越在庫を含め、需要には在庫不足で成立しなかった有効な購入希望も含める。
価格感応度は市場の設定値を使用する。詳細な集計・丸め・日次更新規則はLLD §6.1に従う。

基本的な価格調整は以下の考え方で行われます
```cpp
new_price = base_price * (1 + price_sensitivity * (demand - supply) / max(1, supply))
```

### 5.4 シミュレーション評価指数

CLIの任意引数 `--timeline PATH` は、同条件の主体IDと日境界時刻を比較する
診断CSVを出力する。登録簿の主体IDを昇順で記録し、実日次呼出しの前後に
GameTimeSequencerによる日初・完了時刻を付ける。取引全履歴や永続ジャーナルの
代替ではなく、未完了日は開始だけを記録する。

フェーズ1では、小麦・パンの固定バスケットを基準100とする物価指数と前日比を日次CLIで観測する。数量と基準価格を固定し、価格の上昇・下落を同じ基準で比較する。

経済シミュレーションの成果は以下の指標で評価します。

- **総生産量**: すべての企業の生産量合計
- **平均物価**: 基本生活必需品の価格平均
- **貧富差**: 最富裕層と最貧困層の資産格差
- **失業率**: 労働できない/しない個人の比率
- **市場活性度**: 日々の取引量の変化率

---

## 6. 開発フェーズと拡張計画

### 6.1 フェーズ1（基本経済活動）

- エージェント（個人・企業・金貸・政府）の基本機能実装
- 市場での取引システムの構築
- 基本的な価格変動メカニズムの実装
- テキストベースでのシミュレーション結果の出力

### 6.2 フェーズ2（地理的拡張）

- 物流と交易（村・都市間の経済移動）
- 人流の影響（人口移動による経済変動）
- 経済イベント（飢饉・戦争・疫病・技術革新）の実装
- 新たな職業・エージェントの追加

### 6.3 フェーズ3（システム高度化）

- より複雑な金融システムの実装
- 国際貿易システムの導入
- 人口動態変化のシミュレーション
- データの可視化と分析機能

### 6.4 フェーズ間の実装戦略

フェーズ1ではデータ中心のアプローチとしてstruct構造を採用し、  
フェーズ2以降で段階的にクラスベースの実装に移行します。  

これにより、初期段階での開発速度を確保しつつ、  
後続フェーズでのより柔軟な拡張を可能にします。

---

## 7. 参考資料

本設計の詳細については、以下を参照してください。

- 詳細設計書（LLD）
- 要件定義書
- テスト方針


## 2026-11-27 商品台帳の実CLI接続（#45、移行中）

CLI初期化で登録済みActorIdと安定キー順ProductIdへ期首在庫を一度だけ移し、
RuntimeGoodsを家計・事業・市場に共有する。bound経路ではBusiness.stockと
Person.inventoryは初期化用の旧フィールドとなり、残高として参照・同期しない。
生産はProduction、購入はTransfer、消費はConsumptionとして共通確定入口を通す。
加工はprocessで固定Recipeへ接続し、廃棄もmoveのDisposalを使用する。
市場出品は商品別ActorId集合で、同一主体のコピーや再出品で重複しない。
表示在庫は都度正本台帳から集計し、参照先オブジェクトの寿命には依存しない。

購入は現金の範囲・相手・出品を事前検証し、商品確定後に例外を投げない整数代入で
代金を移す。旧匿名sell/buyや相手在庫を動かさないdirectTradeはbound経路で拒否する。
#47のQuote/部分成立は下記の2026-12-01追記で接続済み。永続的なジャーナルは#56で扱う。
日末に期首と商品履歴から在庫を再計算し、不一致ではCLIを停止する。

### 商品所有の移行完了と旧APIの廃止

実行時の商品残高の正本はSettlementServiceのみとする。Business.stockと
Person.inventoryは台帳接続前の期首設定入力としてだけ使い、接続後の照会は
Business.goodsStock/RuntimeGoods.balance、更新は共通コマンドへ限定する。
公開simulateDayは全主体と市場が同じ台帳に接続済みであることを事前検証し、
未接続の旧処理へフォールバックしない。未接続・別台帳は資産更新前に拒否する。

Marketから匿名在庫マップと売主ポインタ別在庫マップを削除した。
listOwnerは登録主体の所有在庫を参照し、再出品・コピー・価格再登録で所有数量を
変更しない。市場sell/buy、Business.sell、Agent.directTradeは相手不在の更新を
行う旧APIだったため、拒否だけを返す互換シグネチャとした。Business.produceも
台帳接続が必須である。生産・購入・消費・加工・廃棄は共通台帳へ接続する。

市場の保有在庫と需給統計は別物である。日初captureGoodsSupplyは所有在庫を
集計する。日中の追加生産は確定済みの生産量だけnoteAdditionalSupplyへ記録できるが、
この統計操作は保有在庫を変更しない。価格規則・需要集計の回帰試験も実台帳を使う。

旧テストの匿名sell/buy呼出しは、tests/owned_market_fixture.hの設定用補助へ
移行した。この補助は登録済みの生産事業・購入家計を明示的に作り、実Production/
Transferと実現金移転を呼ぶ。製品Marketが匿名在庫を復活させるものではない。
日次テストも明示的な期首設定・登録簿を持つ台帳接続へ移行した。

#45受入条件は主体/商品別の期首と全増減履歴の一致、出品・価格再登録の非増殖、
加工・移転の不足/上限/例外時原子性を製品APIと実CLIで検証する。
#43の共通入口の実装済み部分を利用し、Issue #43全体の完了は前提としない。
正式な労働/能力係数、道具ライフサイクル、Quote/部分成立、日次12段階、永続化は
それぞれ#50/#62/#64/#67・#46・#47・#55/#71・#56の範囲であり、#45完了と混同しない。


## 2026-11-28 主体登録と実日次入口の整合（#42）

ActorRegistryは人物・事業・政府・貸手を別ActorIdと1主体1口座で登録する。
事業主は人物参照、店舗は運営事業参照だけを持ち、店舗に現金・商品残高や人口を
追加しない。口座と店舗は登録簿が生成し、任意の所有者・運営主体を注入する更新APIは
公開しない。不在IDの照会は例外、重複キー・不在/人物以外の事業主は登録拒否となる。

実simulateDayは更新開始前に、家計/事業が市場と同じ商品台帳を使うこと、
全実行主体のIDが登録済みで種別が一致し稼働中であること、対応口座の所有者が
同じ主体であること、人物・事業・政府・貸手間に重複IDがないことを検証する。
制度主体のID省略も拒否する。初期化済み主体をコピーして同じ日次入力へ追加しても
二重生産・二重課税・二重消費へ進まずfalseを返す。

家計と事業の現金は別Agent.money、商品はSettlementServiceのActorId/ProductId別残高を
使う。P17所有のB4を店舗で表示し、実日次の購入・消費後も家計95/事業205、
小麦は家計2/事業4を独立して保持する統合試験を追加した。廃業後も過去のActorId・
口座・店舗・商品履歴の参照を保持し、追加事業で人口は増えない。
現金の全経路を共通確定台帳へ移す#44、現金と商品の複合決済#47、100人の生産循環は
本Issueと区別する。本変更はそれらの全受入条件達成を宣言するものではない。

Market::transactも日次入口とは独立に買手Person・売手Businessの登録参照・種別・
稼働状態・口座所有者を検証する。不正参照は需要集計や現金・商品移転より前にfalseで
拒否する。制度IDをPersonへ設定した直接購入も成立しない。


## 2026-11-29 現金正本と実日次の一本化（#44）

RuntimeGoodsは互換名を維持する実行アダプターで、商品と現金の唯一の実行時残高を
同じSettlementServiceに保持する。CLIはDay 0に登録口座へのInitialAllocationを一度だけ
構築し、重複口座・不在口座・負値・合計INT64_MAX超過を初期化時に拒否する。
M0はその初期合計として固定し、以後の出資・給与・税・補助・借入は相手口座への
CashTransferCommandだけで移す。複数受取先はtransferManyで同時確定する。
事業へ出資してもM0を再計算せず、債権額や在庫数量・簿価を現金に加算しない。
動的に追加した事業口座の残高は0から始まり、既存主体からの移転で資金を受け取る。

Agent.moneyは台帳接続前の初期設定用入力とし、接続後は読み取りにも同期にも使わない。
実処理・CLI・観測はAgent.cash()を参照する。初期入力を書き換えても実行時残高は変わらない。
addMoney、相手不在のPerson.updateDaily/Business.payWorkersは接続の有無にかかわらず
実行を拒否し、未接続transferMoneyToも拒否する。給与は日次のprovideServiceから実送金へ
接続する。税・補助金・融資も同じ移転入口を使う。政策/融資履歴を準備した後の
送金が例外となった場合は、その準備履歴を取り消して例外を伝播する。

市場売買は下記#47のTradeCommandと公開済みQuoteへ移行した。旧PaidGoods付きの
CashTransferCommandは拒否し、任意代金で価格/商流を迂回する経路を残さない。
代金・商品・道具・約定履歴は同じ候補状態に構築し、資金不足・不正参照・数量/金額上限・
例外で一括破棄する。原価/利益計算は#49で同じ候補へ接続済み（後述）。

全成功コマンドの確定前にΣcash=M0を整数検査し、日次終了とCLIの商品収支監査でも
同じM0との一致を検査する。Day 0初期値を一度固定した400現金fixture、出資、複数先移転、
税・賃金・補助・借入、実日次10日、旧API拒否、初期負値/合計overflowを受入試験に含める。
#43全体の経済コマンド統合、#47の正式取引契約、#52の融資条件/利息・返済、#56の永続化は
本変更の完了範囲と区別する。


## 2026-12-01 道具の所有・耐久台帳（#46）

GoodsSetup.tool_productsにProductId別の正の初期耐久を指定し、期首道具は
GoodsSetup.toolsのToolRecordで指定する。ToolRecordはToolId・所有ActorId・ProductId・
初期/残耐久・簿価・Stored/Equipped/Disposedを持つ。同じ商品のGoodsSetup.balances行は
ゼロ行も含め拒否し、goodsBalanceの道具数量は未廃棄ToolId件数、toolBookValueは
その簿価合計から算出する。表示・装備用に第二の数量台帳を持たない。

SettlementServiceの同じ候補状態・CommandId名前空間へToolCommandを追加した。
Equip/Storeは所有者とcontrollerを検査し数量を変えない。Wearは装備品に正の摩耗量を
指定し、残耐久超過は補正せず拒否する。残耐久0ではDisposedへ移し、Brokenと商品廃棄を
一度だけ記録する。廃棄後もToolIdと履歴を保持し、再送は保存済み結果を返す。
消費/任意廃棄の汎用商品コマンドとレシピ原料に道具を使うことは拒否する。

商品生産と加工レシピの道具出力は、候補状態内でToolIdを単調採番して作成する。
採番は期首最大IDの次から固定実行順で進み、廃棄IDは再利用しない。ID上限・原料不足・
例外では生産・原料・労働・履歴を公開しない。生産品の初期簿価は0で、材料原価の配賦と
摩耗費の期間集計は#49で同じ候補へ接続済み。期首簿価は設定値を保持し、破損時は残簿価を0にする。

GoodsFlow.TransferとTradeCommandは未使用Stored品をToolId昇順に選び、同じ候補状態で
所有者を移す。装備中/摩耗済みの道具は移転対象にせず、所要数がなければUsedToolで拒否する。
耐久値は売買でも変わらない。売買は既存の相手口座付き現金移転と同時確定し、取得代金を
ToolId順に商と余りで配賦して買手簿価とする。無償移転では簿価も保存する。
ToolEntryはCommandId・GameTime・ToolId・操作・所有者/耐久の前後を記録し、商品収支と
照合できる。候補の破棄では現金・道具・商品履歴・結果を全て未公開とする。

RuntimeGoodsはtools/toolHistoryの値コピーとoperateToolを公開し、期首道具件数も
商品収支監査に含める。既存Business.produceGoods、加工process、Market.transactから
同じ台帳を使う。実simulateDayを使った設定付きfixtureで、生産・市場売買・装備・破損・
日末商品監査まで確認する。現在の標準CLIサンプルは道具を生産せず、架空の耐久係数や
自動装備は追加しない。正式な生産能力/道具使用係数と日次使用スケジュールは#67/#71、
正式Quote/卸売・小売は下記#47で接続済み。簿価の累積摩耗費計算は#49で結合済み。


## 2026-12-01 貸付・30日単利の正本（#52）

LoanRecordはLoanId・貸手/借手ActorId・当初/残元本・累積未払利息・整数basis point・
開始日・期日・最終計上日・Active/Dueを持つ。貸手の債権と借手の債務は同じレコードを
参照して表示し、AgentやLoanProviderに独立の残高/契約vectorを保持しない。
貸手はLender、借手は稼働中Person/Businessに限定し、政府貸付・自己貸付を拒否する。

LoanOriginationCommandは貸手現金減・借手現金増・LoanId採番と契約・履歴を同じ候補状態で
確定する。資金不足・不正参照・負利率・開始日+30上限・満期利息上限・候補生成/公開例外で
一部だけ成立しない。貸付当日の利息は0、期日は開始日+30。再送は同じLoanIdと保存結果を返し、
別内容の同CommandIdはIdConflict。

利率rは30日契約全体のbasis point。日数kの累積利息は
floor(P0*r*min(k,30)/300000)。整数の二進乗算を商と余りに分けて計算し、
P0*rの積を64bitに直接作らない。正しい結果がINT64_MAX以内なら大きな元本でも扱え、
結果上限を超える契約は貸付前に拒否する。毎日累積額の前回差だけを計上し、小額の端数を
毎日独立切捨てしない。30日後は追加利息なし。利息計上で現金は移動しない。

LoanAccrualCommandは貸手の契約全体を一つの候補で更新する。RuntimeGoods.beginDayが
ゲーム日を進めた直後のphase1で実行し、実simulateDayと同じ日次入口へ接続する。
同日再計上・再送では利息や履歴を重複しない。飛び日も累積式との差で計算する。
現行の貸付呼出位置は旧日次のphase6で、正式な資金準備phase2への移動は#55/#71で扱う。

LoanProviderはcontract_rate_basis_points（既定500）でprovideLoanを実行し、activeLoans()は
正本から返す値コピー。変更可能なactive_loansとint64 contract_rate_basis_points、未実装の借手探索を
使う旧collectInterestを撤去した。Agent.requestLoan(float)は拒否のみとし、整数の
requestLoanBasisPointsは同じ共通貸付入口へ接続する。送金だけで借入を装う旧経路はない。

実31日日次fixtureで貸付当日0・31日目満期・小額利息の総額5・現金総額不変を確認する。
元利返済・延滞・免責・借入停止は#53、永続化は#56、利益/税の結合は後続Issueの範囲。


## 2026-12-01 元利返済・延滞・免責（#53）

LoanRecordはActive/Due/Overdue/Repaid/WrittenOffを持つ。開始s=1なら期日31、延滞32、
標準grace_days=7の最終回収38。grace_daysは契約作成時に固定し、負値や期日+猶予の
時刻上限超過を拒否する。猶予0では期日当日の回収後に判定する。実行期間終了だけでは
免責せず、期日前の回収も拒否する。全状態遷移をLoanEntryのStateChangedに前後状態付きで残す。

LoanRepaymentCommandのactorは契約上の借手で、その口座だけから支払う。事業主が
controllerでも家計口座を自動利用しない。廃業した事業も登録簿・口座は保持し、その借手の
返済は許可して、廃業による債務の消滅を防ぐ。同一借手の対象契約を期日・LoanId順で並べ、
期日以後の手元現金を未払利息→元本の順に回収する。貸手への送金、残債、累計回収、履歴と
結果を一つの候補で公開する。候補/公開例外・再送で重複回収や片側成立は起こさない。

総発生利息total_interest_accruedと未払accrued_interestを分離する。累積式の新規発生額は
前回総発生額との差で求め、回収済み利息を翌日再計上しない。満期後に追加利息や複利はない。
返済入口も当日までの利息/状態を確定するため、日初の呼出しが抜けた場合でも元利を過少回収しない。

最終回収後に残元本/未払利息があればWrittenOffへ移し、元利別の免責額を記録して両側の
残債を0にする。この免責は現金を移動しない。貸手損失と借手免除は同じLoanRecordの
principal_written_off/interest_written_offから導出する。元本は
P0=累計元本回収+累計元本免責+残元本、利息は総発生=累計利息回収+累計利息免責+未払利息を
毎成功コマンドで整数一致検査する。元利を合算してから処理せず、それぞれ64bit上限を守る。

延滞残債がある間と免責後の当該run中は新規借入を拒否する。免責による借入停止は永久で、
返済済み契約があるだけでは停止しない。判定は保存された契約とゲーム日から導出し、別の
可変な借入資格コピーを持たない。

RuntimeGoods.repayDueLoansを実simulateDayの生活/生産/政府支出後・日末監査前へ接続する。
借手ActorId順にphase10で実行する。同じ借手内では期日/LoanId順。activeLoans()は未完済/未免責の
契約コピーを返し、RuntimeGoods.loans()は完済/免責も含む履歴参照用の全レコードを返す。
正式な12段階の全面結合は#55/#71、永続化は#56の範囲。実39日日次fixtureで31/32/38境界と
延滞後の新規借入拒否を確認する。


## 2026-12-01 Quote・約定・部分成立（#47）

QuoteIdをcore/economy_typesへ集約し、既存判断器のQuoteIdも同じ型を使う。Quoteは
seller・ProductId・日・単価・価格版・商流・StoreId任意を持つ値オブジェクト。
trusted driverのpublishQuoteが稼働Businessと登録店舗を検証して公開する。
同一日/売手/商品/商流の提示単価と価格版は不変で、同一公開は同じID、変更は拒否する。
翌日は新しいQuoteとして公開できる。参考価格・Quoteの提示単価・約定単価を混同しない。

公開は資産を書き換えないメタデータ操作であり、資産stateVersionと経済CommandIdを消費しない。
単一writer/再入防止と候補Stateのswapで、割当失敗時も公開を半端にしない。
過去日のQuoteは保持し、TradeCommandで日違いをExpiredQuote、価格版違いをStaleQuoteとして拒否する。
Quote版は明示的な非0整数であり、資産の期待状態版とは別に照合する。

登録店舗のあるBusinessを小売商業主体、店舗のないBusinessを生産主体として商流を検査する。
Retailは店舗付き売手→Person、Wholesaleは生産主体→店舗付きBusiness、ProducerInputは
生産主体/商業主体→店舗なしBusinessの原材料調達（商人からの補充も含む）。政府/貸手の
購入、自己売買、家計から生産主体への直接購入は拒否し、理由を保存する。
買手のcontrollerと稼働状態、売手/店舗の稼働と口座/商品参照を確定時に再検査する。

TradeCommandはQuoteId・期待価格版・数量・支出上限・部分成立可否を指定し、
買手の現金と支出上限、実在庫/売買可能な未使用道具を検証する。全量指定では全部支払え、
全部引渡せる場合だけ成立。部分可では希望量・予算内可買量・実売買可能在庫の最小量を実物で
移転し、0個は拒否する。希望数量×単価の上限も切詰め前に検査する。
Succeeded/PartiallySucceeded/Rejected、filled_quantity、実代金と理由を型付き結果へ保存する。
同CommandId再送は同じ結果で、異内容/異コマンド種はIdConflict。

現金・商品/道具の所有権と簿価・商品/道具履歴・TradeRecord・結果を同じ候補で公開する。
TradeRecordはEventId・CommandId・GameTime・QuoteId・当事者・商品・成立数量・単価・代金・
移転ToolIdを保持。拒否はprocessedの保存結果から取得し、成立Tradeへ混ぜない。
道具の売買は未使用Stored品だけをID順で選ぶ。途中例外でTrade/EventIdだけ進むこともない。

Market.transactOrderはPerson/Businessの同じ決済を使い、従来のPerson向けtransactも接続する。
明示のMarket.publishQuoteにより店舗別単価を設定できる。既存Phase1の自動公開だけは
参考価格を日中提示の初期値に用い、公開後は参考価格が変わっても同日の提示を変えない。
従来CLIの農場/パン工房は直売店を登録して旧家計販売を正規のRetailに移行した。
商人の正式仕入/日次商流の全面結合は#68/#71の範囲であり、このサンプルを正式100人村とはしない。

Agent.directTradeは公開済みQuoteがある場合だけ同じ決済へ入り、呼出し側の価格は単価の
支出上限として扱う。売手単価を呼出側が改変できず、Quoteなし/不正商流では資産を動かさない。
旧CashTransferCommand.goods(PaidGoods)は互換シグネチャだけ残して拒否する。
Marketの通常需要は予算内可買量まで計上し、Intent/Orderの再探索需要は下記#48で一意化する。

検証は基準100/20/パン5→3個売買70/50/残2、現金20で全量3拒否/部分2成立、資金/在庫/数量上限、
失効/価格版/自己売買/商流拒否、別店舗単価、故障/再送に加え、既存APIによる
原料購入→process→卸売→小売の同一台帳接続を含む。永続化と正式Intentは#56/#48の範囲。


## 2026-12-01 購入意思・再探索・取消（#48）

PurchaseIntentは主体・対象日・用途（食料換算、または特定ProductId）と、必要量・手持ち控除・
残購入必要量・初期予算・実支出・物理購入上限・充足量・購入数量・版を正本に持つ。
食料用途はPersonだけがFoodIntentCommandで作り、GoodsSetup.food_unitsの正の整数換算量を使う。
ProductIntentCommandはPerson/Businessの商品別必要量を扱い、商品用途の換算は1。
Personの食料商品を別の商品用途で開いて食料必要量を迂回することは拒否する。
同一日/主体/用途は1件だけで、同内容の再作成は同じIDを返し、異なる必要量/予算/上限で
作り直すことは拒否する。政策応答には必要量を追加するコマンドを公開しない。

手持ち現物を必要量まで控除し、予算は作成時の実現金以下に固定する。店舗探索では同じIntentIdを
使い、実約定だけが支出・物理購入数量・充足を増やす。残必要量N、商品1個の換算uに対して
購入上限はceil(N/u)と残物理上限の小さい方。最後の1個は全量所有権移転し、充足だけをNで打ち切る。
数量換算の積が64bit上限を越える場合も、必要量との比較を先に行って安全に上限充足を判定する。

PurchaseOrderCommandはQuote・数量・支出上限・部分可否・IntentId・観測Intent版を持つ。
資産の期待状態版とIntent版を別々に照合し、残予算と実現金を共に強制する。
価格版と商流は#47の同じ決済で検査する。現金・商品・Trade/Order履歴・Intentの実支出/充足・
結果を同一候補で公開し、途中失敗でも一部だけ成立しない。TradeRecordもIntentId/OrderIdへ結ぶ。
再送は保存済みOrderId/結果を返し、必要量や履歴を重複加算しない。

未成立部分の計画はIntentにつき1件だけ保持する。新しい店舗/商品への再探索は古い未成立計画の
置換であり、成立済み分は保持する。OrderイベントにRejected/Replaced/Filled/PartiallyFilled/
Cancelledと理由・Intent版を残す。未成立計画数量は、残必要量・残予算・当該Orderの未消費支出上限・
残物理上限から算出し、在庫不足でも予算内で欲しかった量を有効需要にできる。
商品別需要は確定購入数量+現在の未成立計画だけから導出する。共通食料需要は必要量以内で、
小麦とパンの候補をそれぞれ全量需要として足さない。

拒否も、正当なIntentの注文試行ならOrderと理由を保存する。経済的不成立の未成立計画だけを
更新し、古い版/不正引用/権限違いで予算や必要量を変更しない。拒否候補は元の確定状態から作り直し、
取引候補で一度変更した現金/商品を拒否履歴へ混ぜない。観測需要の上限も公開前に検査する。

CancelPurchaseOrderCommandは未成立残量だけを取り消す。約定済み所有権・支出・充足を戻さず、
全部成立済み/取消済みはOrderClosed。古い置換済み計画の取消は現在の別計画に影響しない。
廃業事業も自分の注文取消は可能だが、新しい購入を可能にする一般的な稼働停止解除はしない。

RuntimeGoods/Marketの旧購入入口も、該当する購入意思があれば同じOrderへ接続する。
生のTradeCommandで既存Intentを迂回する購入はIntentRequired。Marketは価格観測時にも正本の
需要投影を読み直すため、Agent.directTrade経由の成立や取消でも古い代替需要を残さない。
日末後の投影は次日へ再加算しない。供給/需要0で再計算する場合も当日の参考始値へ戻し、
取消前に一時的に計算した参考価格を残さない。実日次は1食の同じIntentで小麦→パンの探索を行う。

CommandGateway.submitOrderは準備済み候補と、trusted callerが観測したIntent版/Quote価格版を
PurchaseOrderCommandへ写し、既存の共通決済へ渡す。方針応答が数量や必要量を改変する経路はない。
判断器全体の観測生成・canonical hash/transport結合は#89/#93、正式生活係数/栄養は#62/#69、
永続化は#56の範囲。今回の実装をそれら全体の完了とはしない。

#### 前払賃金と労働の確定（#50）

雇用は前払賃金と人物別労働枠を共通確定入口で同時に成立させる。
人物の当日能力を全雇用主・事業主就労で共有し、生産で消費した能力は当日再利用しない。
原料不足等でも支払済み賃金を返還せず、未使用枠は日末または翌日開始時に失効する。
前日食料状態からの能力算出は#62、源泉徴収は#51、商品別生産係数は#67で扱う。

#### 所得課税と政府還流（#51）

家計の賃金・利益分配を累積所得税で源泉徴収し、残高への課税を廃止する。
税率は実行内固定の整数bps、端数は取引・日を越えて保持する。税・手取・労働枠は同時確定する。
政府は日初現金と設定日額で予算を固定し、生活補助、公的給与、事業補助の順に支出する。
補助は部分支給と未支給額を記録し、公的給与は1枠分全額を支払える場合だけ雇用する。
当日税収を同日予算へ再充当せず、自動増額・現金補充を行わない。
分配額の利益・留保・債務検査は#54で接続済み。その日次判断結合は#55で行う。

#### 在庫評価と実現利益（#49）

商品は所有数量に加えて取得総原価を持ち、移動平均による払出原価と売上原価を記録する。
内部加工は材料原価だけを完成品へ振り替え、前払給与と道具摩耗は当日費用にする。
道具の簿価は個別ToolIdから導出し、累積摩耗の差額を費用にして破損で残額を落とす。
事業・金貸の損益と営業資金収支を別集計にし、借入・元本返済・出資・分配を利益へ混ぜない。
免除益は分配可能利益へ加えず、原価・簿価を村の現金保存量として扱わない。

#### 出資・資産持出し・分配制限（#54）

家計→所有事業の資金追加は明示的出資として払込資本を増やし、所得や利益にしない。
家計資金の自動立替・保証、実行中の出資返還、事業からの一般送金・家計への無償現物持出しを禁止する。
利益分配は登録所有者へ1日1回、未分配利益・実現金−運転資金留保を上限にし、期限到来債務残存時は拒否する。
未計上の当日利息も差し引き、給与と同じ累積所得税を徴収する。休業・閉鎖でも資産を家計へ返さない。

#### 実日次の12段階（#55）

実CLIの `simulateDay` は、日初、資金準備、雇用、一次生産、原材料調達、加工、商人仕入、
家計購入、食事、返済、分配、日末の順を固定する。主体はActorId順で巡回し、各段階を
`GameTime.phase=1..12` として共通決済へ渡す。日次診断timelineにも全段階を記録する。

家計購入はphase 8、食事はphase 9、返済はphase 10、利益分配はphase 11である。
したがって生活・操業支出後の残高だけが返済へ進み、分配金は当日の購入へ戻らない。
価格はphase 12の一度だけ更新して翌日に渡す。phase 9の食事成否は翌日の労働能力入力へ
保存し、当日の雇用・生産を遡って変えない。正式な栄養・能力係数は#62で拡張する。


## 2026-12-02 共通決済の受入照合（#43）

実日次の経済コマンドは、登録・権限・時刻・状態版を照合し、資産差分と確定結果を
同じ候補状態で検査して公開する。現金送金・有償売買・給与・公的支出・融資・出資・
分配・現物処理は同じCommandId索引を共有する。同内容の再送は元の型付き結果を返し、
別内容・別種別の同IDは衝突になる。途中例外で資産や成功結果を公開しない。
購入注文の判断器Gatewayもこの入口を使う。ジャーナル保存と復元は#56で扱う。

## 2026-12-02 ゲーム内識別子と順序の受入照合（#41）

初期主体・口座・店舗はActorSpecの安定キー、CLIの商品は表示名とは別の商品キーから
採番する。決済で生まれる道具・契約・購入意思・注文・約定は型付きIDを付け、
確定コマンドのGameTimeは日・段階・日内連番で表す。実日次はActorId順に処理する。
診断タイムラインの行IDは確定取引のEventIdと型を分ける。
