# 追加文献・適応行動の反例（2026-12-10 JST）

既存12/5〜9の5台帳を著者名・DOI・ゲーム名で確認。Gode & Sunder (1993) は既存L05なので新規件数に算入しない。以下は分野別探索。一次論文の抄録/公開本文の該当節と公式ゲーム資料を区別し、独立エージェントは利用できない。全文未精読、コード未実行。

|ID/分野|書誌・確認範囲|条件・結果・限界|モデルへの示唆（推論）|
|---|---|---|---|
|L36 生存・農業|Kalthof, M.W.M.L., de Bruijn, J., de Moel, H., Kreibich, H., Aerts, J.C.J.H. (2025), Adaptive behavior of farmers under consecutive droughts results in more vulnerable farmers. NHESS 25,1013–1035. [DOI/本文](https://doi.org/10.5194/nhess-25-1013-2025) Abstract, §3末・§4冒頭|インドBhima流域約140万農家のGEBモデルで適応あり/なしを比較。作物切替・井戸投資で最初の干ばつの被害を抑える一方、2011–15年の作物所得低下は適応あり25–35%、なしより10–15%大きいと報告。水資源の内生変化と価格も関与する。中世閉鎖村への係数移植不可。|適応を増やすだけで持続可能になるとは限らない。道具・在庫・土地等の資源制約を長期で追跡し、回復と非回復の双方を評価する。|
|L37 生存・所得|Berger, T., Troost, C., Wossen, T., Latynskiy, E., Tesfaye, K., Gbegbelegbe, S. (2017), Can smallholder farmers adapt to climate variability, and how effective are policy interventions? Agricultural Economics 48,693–706. [DOI](https://doi.org/10.1111/agec.12367) 出版社抄録|エチオピアの異質農家にMPMAS、家計の生産・消費の非分離、家畜等売却で消費平準化、品種・信用・補助金を評価。平均効果と貧困層の効果が異なる。定量値・個別ページ未確認。|平均充足と個人分布、反復所得と資産取り崩しを分ける。|
|L38 貨幣・所得|Choquette-Levy, N., Wildemeersch, M., Oppenheimer, M., Levin, S.A. (2021), Risk transfer policies and climate-induced immobility among smallholder farmers. Nature Climate Change 11,1046–1054. [DOI](https://doi.org/10.1038/s41558-021-01205-4) 抄録・公開コードの案内|南アジア農村のABM、2050年+1.5°Cで定常気候比平均所得−28%、移住・換金作物投資が減る。小額現金とリスク移転の併用で適応改善。現代の外部リスク移転であり閉鎖村と制度が異なる。|資金不足は適応行動の選択肢を狭める。投資を許可しても採用できるとは限らない。|
|L39 市場・貨幣|Caiani, A., Godin, A., Caverzasi, E., Gallegati, M., Kinsella, S., Stiglitz, J.E. (2016), Agent based-stock flow consistent macroeconomics: Towards a benchmark model. JEDC 69,375–408. [DOI](https://doi.org/10.1016/j.jedc.2016.06.001), [著者所属機関書誌・抄録](https://iris.univpm.it/handle/11566/358236)|分散AB-SFCモデルと複数パラメータの実証的規則性の照合。今回は機関抄録のみ確認、具体的な感度数値・本文未確認。現代の内生貨幣・銀行を含むため固定現金村への直接適用不可。|既存会計基盤を活かしつつ、フローと意思決定を分けて評価する。部門別収支だけで個人の持続可能性を判定しない。|
|L40 市場・価格|Lengnick, M. (2013), Agent-based macroeconomics: A baseline model. JEBO 86,102–120. [DOI](https://doi.org/10.1016/j.jebo.2012.12.021), [抄録](https://ideas.repec.org/a/eee/jeborg/v86y2013icp102-120.html)|均衡仮定や架空の競売人を使わず、局所的相互作用からマクロ現象を表現する基準モデル。均衡近傍も内生的に形成し得ると著者は報告。全文・失敗率・定量値未確認。|成立と調整失敗の両方を許容。単一結果を定義で強制しない。|
|L41 ABM検証・方法論|Grimm, V. et al. (2005), Pattern-oriented modeling of agent-based complex systems: Lessons from ecology. Science 310,987–991. [DOI](https://doi.org/10.1126/science.1116681), [USGS抄録](https://pubs.usgs.gov/publication/70161783)|観測パターンを使うモデル化戦略の方法論レビュー。今回抄録のみ、個別原著実験として計上しない。|生活充足、価格・雇用、所得分布、回復、在庫を複数尺度のパターンとして評価。単一seed収支合わせを避ける。|

## G10 ゲーム候補：Capitalism Lab
Enlight Software [公式Version 10.0のAI改善](https://www.capitalismlab.com/version100/) に製造投入量に応じた調達先選択の改善、[Version 12.0](https://www.capitalismlab.com/version120/) に成長中のAI企業の戦略変更可否を設定する機能、[公式説明](https://www.capitalismlab.com/press-kit/) に製造・価格・小売・競合AIの連動が記載されている。具体的な旧失敗率、供給選択アルゴリズム、NPC家計単位の購入規則、各版の公開日は未確認。企業単位の適応例であり個人NPCの生活モデルの完全な参考とはしない。公式の変更記録であって実測・公開コードではない。固定制度と適応戦略を同一条件で切替可能にする発想を参考にする。

## 追加の失敗・限界論点
1. 適応が長期の共有資源を消耗させ危機を増幅する（L36）。
2. 平均的家計の政策効果が貧困層に当てはまらない（L37）。
3. 資金制約による適応不能（L38）。
4. 現代の内生貨幣モデルを固定貨幣村に移植できない（L39）。
5. 均衡を仮定して失敗を排除すると危機を観測できない（L40）。
6. 単一パターン適合では機序を十分に識別できない（L41、方法論）。
7. ゲームの調達AI・戦略変更の改善記録だけでは旧挙動の失敗率や内部実装は確定しない（G10）。

累計候補41、ゲーム候補10、失敗・限界論点47（独立した失敗試行数ではない）。L05の二重オークションは簡単な判断器でも制度設計次第で効率を得られる反例として再参照する。研究の重点を新規文献の数から精読・コード機序の検証へ移す。独立レビューと全文精読は未完了。
