# Issue #76 同一ビルドでの基盤検証

V03〜V11の基盤試験を `scripts/validation/verify_village_readiness.py` に対応付けた。
CTestから必須試験の存在を確認し、一つでも欠けている場合は未判定を記録する。
同じRelease実行ファイルで固定村を3日間実行し、保存ジャーナルの決済と判断記録を照合する。
CTestのJUnit実行結果で必須試験の完了を確認する。無効化・スキップされた必須試験は未判定。
CLIの `runDay` は `ConfiguredVillage::prepare` を経て `simulateDay` を呼ぶ。
段階7の `MerchantRestockPolicy` と段階8の `HouseholdFoodPolicy` は
`RuntimeGoods::choose` から `DecisionDriver` を呼ぶ。
`DecisionInvocation` は `SettlementService` で決済し、小売・卸売の注文は
`CommandGateway::submitOrder` を通る。
[CLI](../../../src/main.cpp)、[仕入](../../../src/circulation_merchant_handling.cpp)、
[世帯](../../../src/circulation_households.cpp)、[決済](../../../src/decision_execution.cpp)

シード42・人物17の性格値は、基盤単体試験が
`8922, 5419, 1163, 6782, 3688, 7545, 8481` を確認した。
商人の在庫選好を変える固定入力試験で目標在庫の変更を確認した。
同じ購買意思を使う再探索、価格方向と上下限、利息・延滞・免責、故障時の原子性には別の試験を対応させた。

凍結したエンジン `642179102440cce7bc92cc82355875de763ecefd` のReleaseで512件に合格した。
固定村の実CLIはシード0で3日を確定し、独立監査も成功した。
判断と決済の対応は段階03が23件、04が6件、05が12件、06が3件、07が6件、08が24件、09が12件。
異なる版を指定した検査は終了コード2で、シミュレーションの開始前に未判定となった。
詳細は `validation/village-v1/readiness-evidence.json` に保存した。

```sh
python3 scripts/validation/verify_village_readiness.py \
  --build build --binary build/MiddleAgeEconomySim \
  --revision 642179102440cce7bc92cc82355875de763ecefd --out NEW_OUT
```
