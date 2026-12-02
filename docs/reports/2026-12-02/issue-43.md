# Issue #43 共通決済入口の受入照合

2026-12-02 JST。検証対象 main `4e6de6a1a475458c55c8661bb1a48deff9f53119`。
本変更は既にマージ済みの実装と受入試験の証拠を整理する。製品コードは変更していない。

| 受入条件 | main上の証拠 |
|---|---|
| 候補生成・検証失敗で資産が変わらない | SettlementServiceは共通executeCommandで候補を生成し、保存則・候補履歴の検査後に状態をswapする。SettlementServiceTest、GoodsProcessingTest、QuotedTradeTestが後段の参照不正・故障注入・資金と在庫の不変を確認する。 |
| 同IDの再送で成功・拒否が重複しない | 同一種別、全要求内容一致なら状態版照合より前に保存結果を返す。SettlementServiceTestで拒否と成立の再送、PurchaseIntentTestで注文履歴、QuotedTradeTestで部分成立の再送を確認する。 |
| 異内容・異種別の同IDを拒否し、結果を型で区別 | SettlementServiceTestが同じhashで異なる要求を拒否。GoodsProcessingTestが異なるコマンド種別のID衝突を確認。QuotedTradeTestでSucceeded、PartiallySucceeded、Rejectedを確認する。 |

主な接続は #44–#54 の共通決済と #55 の実日次処理に含まれる。
購入注文は判断器Gatewayからも同じ入口へ達し、未接続の他の判断候補は③で扱う。
本IssueのCommandId照合は同一プロセス内の保証。耐久化後の再構築と応答不明時の再送は #56 の受入範囲。

Linux / GCC 14 / C++17 / CMake / GoogleTest 1.14。
configure・build・CTest 407/407成功。対象グループも同じビルドで再実行し成功。
日次のCLI再現性を含む既存試験と、#55の独立レビュー・成功CI #139を照合した。
