# Issue #78 旧設定版・正式10シード検証結果

> 2026-12-04（JST）の正式検証・成果物回収時点の記録。2026-12-17にリポジトリへ転記。
> 以下のマージ不可・再実行の判断は当時の方針に基づく。2026-12-10の方針改訂後は、実験証拠の確定・基準経済の成功・モデル妥当性を別管理する。旧B0の経済不合格は変更しない。
> 現行の方針は [Issue #78](https://github.com/sora-kisaragi/MiddleAgeEconomySim/issues/78) と [モデル評価方針](../../../wiki/Model_Validity_Policy.md) を参照。

関連: [正式Actions実行](https://github.com/sora-kisaragi/MiddleAgeEconomySim/actions/runs/47246949138)、[PR #183](https://github.com/sora-kisaragi/MiddleAgeEconomySim/pull/183)、[初回記録](issue-78.md)、[継続実行](issue-78-continuation.md)。

## 結論

- 対象: `sora-kisaragi/MiddleAgeEconomySim` Issue #78 / PR #183
- Actions run: `47246949138`
- PR head: `da36804b8e1151f55f3375af8ec3f88d85b5c330`
- CI・計算健全性: 10/10成功
- 経済合格: 0/10
- 必須ゲート seed 42: 不合格
- 判定: PRのマージ、Issue #78のクローズは不可
- 次の正式操作: 旧結果を保存したまま設定版を更新・再凍結し、固定10シードの全正式条件を新版で再実行する

## 凍結条件

| 項目 | SHA-256 / revision |
| --- | --- |
| build revision | `642179102440cce7bc92cc82355875de763ecefd` |
| binary | `616330d5bcc4f2a969a3cf1f2324ce8bfd67f5b35c3561c9b37f86806e9e2427` |
| plan | `96f1b5bfbfeaf6bf92eed81ec53cdc223c4653a30880b3ed3a10b467deedabc4` |
| baseline config | `bd760b1d0a19253b4d3c97a7881df950d0d836a0b7a2ddfc69c54e8c62ec5237` |
| assessment profile | `3e3a6c75f901359d68e13285b272f6bc7f51b3736798ca2962da4057f9455a5e` |

全runで365日確定、終了理由 `finished`、`audit/audit.json` の証拠状態 `complete`、manifest記載の全ファイルSHA-256一致を確認した。

## 10シード集計

| seed | CI | 経済 | 村充足率 | 個人最小 | 最長完全欠食 | 循環 | 不合格個人数 |
| ---: | --- | --- | ---: | ---: | ---: | --- | ---: |
| 1 | success | failed | 92.0% | 73.33% | 8日 | failed | 74 |
| 7 | success | failed | 92.0% | 73.33% | 8日 | failed | 75 |
| 17 | success | failed | 92.0% | 73.33% | 8日 | failed | 74 |
| 42 | success | failed | 92.0% | 73.33% | 8日 | failed | 73 |
| 101 | success | failed | 92.0% | 73.33% | 8日 | failed | 74 |
| 2027 | success | failed | 92.0% | 73.33% | 8日 | failed | 74 |
| 65537 | success | failed | 92.0% | 73.33% | 8日 | failed | 74 |
| 104729 | success | failed | 92.0% | 73.33% | 8日 | failed | 75 |
| 1000003 | success | failed | 92.0% | 73.33% | 8日 | failed | 75 |
| 4294967291 | success | failed | 92.0% | 73.33% | 8日 | failed | 75 |

## 共通する失敗理由

- 最終30日の村全体充足率は全seedで92.0%となり、95%基準を満たさない。
- 個人最小充足率は全seedで73.33%となり、各人90%基準を満たさない。
- 最長完全欠食は全seedで8日となり、7日連続完全欠食なしの基準を満たさない。
- 最終90日の循環は全seedで不合格。家計の反復現金、計画支援支払、工程営業現金、全工程稼働、延滞債務なしは合格したが、政府反復現金と部門現金損失条件は全seedで不合格。
- 資金調達イベント、残存借入、延滞借入は全seedで空。借入・出資等の非反復資金を反復所得へ混入した形跡はない。
- 道具耐久は全seedで合格。生成1,800に対し消耗は1,787〜1,794で、期首40〜47、期末53。
- 初期備蓄依存はseedによって品目が異なる。seed 104729のみ実物補充・蓄積チェックが合格したが、生活・政府現金・部門現金損失の各条件が未達のため循環全体は不合格。

## 成果物識別情報

| seed | artifact ID | artifact digest | 期限（UTC） | 同梱archive SHA-256 | manifest SHA-256 | journal SHA-256 |
| ---: | ---: | --- | --- | --- | --- | --- |
| 1 | `15812575340` | `aeb2c8e75acea59d3683eec6b0660be2d0d73073fc7d3f0c5c5dc11a7280cf28` | 2026-12-18 05:18:24 | `c942ffb46007f26511d9d447db7754c1c6d97efd388ac607fb8472af1d6cc9c1` | `f8d719755b3a768c1f98daa1461d3d8da9accbdef085cd04a00457cf032fd344` | `2c8741a679dcaa3b5ca7db055595a4f05477c3383f071454ef8a249612b8521a` |
| 7 | `15813477840` | `12e94c383e8ec6c6c13314c0eefd3bf0c52dc8ca22e4526336e82644e312cc31` | 2026-12-18 05:47:18 | `9abbf4aba798892ae95fc9a3677c1d92367196409969be5523be98234278fc6f` | `8b82beacc2a2b6d090734739dfad08284eff5925c8bbf3399d7142bf33a739cd` | `8b02b6e97b72d5abe1cb400155bee69a354a86a09b92342358005000ea00aba3` |
| 17 | `15815010667` | `d40c580c8f160aae399655da9d717337fbb141cd88012b2a7cdf995eb101601c` | 2026-12-18 06:05:28 | `54cb1cb0a668664f70ddd725c32e9c7f03b0ca0a319374f65153b7b73d2ea032` | `f498354ebf303f203e1188b8096ebed16729ec6e515095cbb0bfe31f7c7f2511` | `3ad68bb88c6eae66e38ca4b555384444695a24f9d4f4a7e81440009bb0f329a4` |
| 42 | `15814342900` | `96da379e22638e21c9ea369228e45b58be8d817cb8f053e7706d217bafb3bcad` | 2026-12-18 06:05:58 | `6156a62c16d790f72fbfedeaf1a9850d747c509514ba2d56db464da41e029fe7` | `8023f69eecba374cdcbd5fce5904141be691be339f382366cf15000cf423497d` | `bab04aab21e39ee455d87c28d0e932a6c344d20dae069aa934005db03d9818df` |
| 101 | `15816935806` | `abf00b8fbc953b1ef0447e7d10793ba931f7c74082c1776ee09a8304cdf1e05e` | 2026-12-18 06:42:46 | `e2712c57cc3a0e1d50947008bf7f57cd2ab0359cb4b3a951315da403d5b63dc3` | `33da942a406e61369c1e2c7a2f92317ccfb7e4a38544686413640a23209c8b61` | `8c93db941e5021975e7d22b64389ee38d6eaacd63f8b2135f3638e1b44f0f2d8` |
| 2027 | `15821175648` | `6b77ce91464c26c35c55bfd62dd5e5f10617aec13f0f465f6cf504097d0b3a5a` | 2026-12-18 07:56:08 | `4bf6077496d082f5c63e30428c1df96f2b39afd7a08d72fc3afb3e253271dd1f` | `26662efc748b4808b54af9abef0590cbcf455ef7a12b3a50ac31d0eb4162490f` | `700dafc14ea422ce060173a3d286e3061806823fb7fa91912eb6f1a29cdb6b4a` |
| 65537 | `15822304117` | `8fad1a275f659301637308b69a726d39beaa8f2b332b1abc922b9f9f93514d33` | 2026-12-18 08:45:31 | `0bddff159ed58d355fbe887dfd7832567276bc34a00185e77e953607c6ee9ffa` | `df7dcfa38cb827bd9c4ca7107b53efd0a0da4ba1d4ce41e685d0ab695719cf75` | `9c98a0d28150ef063b421df2b27438c182bc626013ceaa1daff55634ef3af665` |
| 104729 | `15826138797` | `586d188bd907452d9b0a1b99ef4f80c7cc5acd9c10e5bece67f1a43fa9f51f39` | 2026-12-18 09:34:45 | `4cb69812be8fbc80064995cba5ed44f779c5f77ed781e8a49eeb17707e8eb9b1` | `1a6df8216ef663f74444bf1232618de7b61edd613da8e91221a5f4d5ea6d1791` | `a0f87862e89fac9e2e9c4dd74b3fb9d96843cc8eb310f9fe4b2e020344c97d20` |
| 1000003 | `15827434843` | `c6bb2defb9da53994e4fa07542237bffe3f6975800f36dc92132f5c41a7239ba` | 2026-12-18 10:01:43 | `dc0e23cc0a733ea0d999b7a61b6884e9f70b4fbaeb8ab7744a20431e2410353b` | `7b6d9d1c444258b9fc5fbea97e1233b5cfa7859934c77feabdae628405051679` | `377f50e1c3bd6fdf407fb5f2c49d12b5fec3d6aa52995a60caa6c7e154ad1597` |
| 4294967291 | `15828000023` | `29d897a89b7618d0094f6143b8905c89ab5fd4629ad155929e1b9731081eb8c9` | 2026-12-18 09:33:20 | `99ac71cadc787811e6f2ea40f69ff0ad8db383e08bd0faee9845f12d35aaeaea` | `3ef6c507b93fdf004997e515858d7aa6b6eb2cf653da1b6d624a16f736eb05a6` | `548aa33c6a24b4bfb5a93ecbf9e7d21a200dfef68c2050b96c939c8494cddbdb` |

全10本のZIP原本、同梱SHA、manifest、監査、経済判定、元の日次出力、個人分布、収支・在庫・耐久表を保存した。
