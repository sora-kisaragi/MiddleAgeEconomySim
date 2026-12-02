# 100人村の介入校正（2026年12月2日）

校正シード1001、基準設定v1、61日で実行した。介入の適用は31〜60日目、解除は61日目。
正式な365日条件比較と、61日目以降の連続14日を要する回復判定は未判定。

| 条件 | 31〜60日の食料充足 | 31〜60日の小麦実バッチ／設備上限 | 機能不全の初日 | 61日目の食料充足 |
| --- | ---: | ---: | ---: | ---: |
| B0 | 6,000／6,000（100%） | 1,500／1,560 | 観測期間内なし | 200／200 |
| S50 | 2,880／6,000（48%） | 720／720 | 44 | 96／200 |
| D150 | 4,514／9,000（50.16%） | 1,500／1,560 | 観測期間内なし | 200／200 |
| O150 | 6,000／6,000（100%） | 1,500／2,280 | 観測期間内なし | 200／200 |
| SD | 2,160／9,000（24%） | 720／720 | 44 | 96／200 |
| L20 | 6,000／6,000（100%） | 1,500／1,560 | 観測期間内なし | 200／200 |
| PMIN | 2,880／6,000（48%） | 720／720 | 44 | 96／200 |
| PFIX | 2,880／6,000（48%） | 720／720 | 44 | 96／200 |

S50とSDは、食料充足が50%未満の状態が31日目から14日続いた44日目に機能不全へ移行した。
D150の31日目と44日目の充足はともに150／300で、50%未満の条件には該当しなかった。
O150は31〜60日の設備上限が720バッチ増えたが、実バッチ数と充足はB0と一致した。

L20は開始時に各事業の現金をB0の5分の1にし、差額48,000を金貸に移した。
村の総現金は150,000を維持し、61日間に新規貸付は発生しなかった。

PMINの期間中の全60件の店舗提示は14。解除した61日目は店舗ごとに13と12だった。
PFIXの期間中の全60件の提示は店舗ごとの初日価格11と一致した。
PMINとPFIXの期間中の充足はS50と同じだった。
60日目の政府残高はPMINが41,323、S50とPFIXが38,299。家計残高はPMINが44,021、S50とPFIXが47,045だった。

## 実行と照合

- 凍結コード `642179102440cce7bc92cc82355875de763ecefd`
- 実行ファイルSHA-256 `616330d5bcc4f2a969a3cf1f2324ce8bfd67f5b35c3561c9b37f86806e9e2427`
- 基準設定SHA-256 `bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237`
- 計画SHA-256 `96f1b5bfbfeaf6bf92eed81ec53cdc223c4653a30880b3ed3a10b467deedabc4`

8条件すべてで61日を確定し、原本ジャーナルを個別に監査した。全488日で村の総現金は150,000だった。
原本、監査表、期間差CSVを収録した `village-intervention-calibration-2026-12-02.zip` は2,071ファイル。
SHA-256は `6b3d4368ba98f97df76764c013ec9bd22820ff8864e70ea2b5263bfd79c164e7`。

```sh
FROZEN_BINARY --scenario village-standard --village-config validation/village-v1/baseline-v1.json \
  --village-condition SD --seed 1001 --days 61 --run-dir NEW_SD_RUN
python3 scripts/validation/audit_village_run.py --run NEW_SD_RUN --out NEW_AUDIT
python3 scripts/validation/compare_village_interventions.py --plan validation/village-v1/plan.json \
  --baseline B0_RUN --trial NEW_SD_RUN --reference S50_RUN --reference D150_RUN \
  --out NEW_COMPARISON.json --csv NEW_DIFFERENCES.csv
```
