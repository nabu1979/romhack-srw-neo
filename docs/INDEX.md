# 文書索引

この repo の文書全体の案内。初めて見る場合は次の順で読むこと。

## 読み順

1. [README](../README.md) — プロジェクト概要と現行状態（第3段の現行候補・モード仕様・未達の要件）。
2. [第3段の記録](BGM_ARRANGE_STAGE3.md) — 第3段 BGMアレンジの実施記録の正本。最新は末尾の節（§19 が実施記録の最新、§20 は恒常ルール）。次の一手は §19.3 にある。
3. [BGM対応表](BGM_ARRANGE_MAPPING.md) — 全42曲の対応付けの正本。
4. [現行要件](../requirements/CURRENT_SCOPE.md) — v015 受入までの統合改修の要件正本（冒頭の現行化注記を先に読むこと）。
5. 履歴文書は、下記の分類で必要なものだけを参照する。本文書群の大部分は履歴であり、現在の状態を示すものではない。

## 現行の文書（正本・参照）

| 文書 | 役割 |
| --- | --- |
| [README](../README.md) | 入口。現行状態の要約と本索引への案内 |
| [BGM_ARRANGE_STAGE3](BGM_ARRANGE_STAGE3.md) | 第3段の実施記録の正本（§1〜§20） |
| [BGM_ARRANGE_MAPPING](BGM_ARRANGE_MAPPING.md) | BGM対応表の正本 |
| [CURRENT_SCOPE](../requirements/CURRENT_SCOPE.md) | v015までの統合改修の要件正本 |
| [ORIGINAL_BASELINE](ORIGINAL_BASELINE.md) | 参照：原版（本編／Special Disc）の識別・比較 |
| [BOOT_IDENTITY](BOOT_IDENTITY.md) | 参照：固有boot名／emulator serial の根拠 |
| [NATIVE_PATHS](NATIVE_PATHS.md) | 参照：原版コードから確認した経路 |
| [BGM_REPLACEMENT_PLAN](BGM_REPLACEMENT_PLAN.md) | 確定済み参照：2曲置換（25→Evil Machine、35→Intermission）の対応と配置。v009以降に統合され v015 の土台に継承 |

## 履歴：第3段 BGMアレンジの過程記録

いずれも STAGE3 へ至る過程の記録で、現在の状態は STAGE3 と README が正本。

| 文書 | 役割 |
| --- | --- |
| [BGM_ARRANGE_PLAN](BGM_ARRANGE_PLAN.md) | 第1段階の作業設計と実物調査結果 |
| [BGM_ARRANGE_PHASE_A](BGM_ARRANGE_PHASE_A.md) | Phase A：設定とテキストの実体特定 |
| [BGM_ARRANGE_PHASE_B](BGM_ARRANGE_PHASE_B.md) | Phase B：サウンドテスト外5組の同定の試み |
| [BGM_ARRANGE_PHASE_C_PREP](BGM_ARRANGE_PHASE_C_PREP.md) | Phase C準備：実尺確定とループ点候補 |
| [BGM_ARRANGE_NEON_REVIEW](BGM_ARRANGE_NEON_REVIEW.md) | Neon（Gemini API）への計画・設計監査の記録（2026-12-30） |
| [BGM_ARRANGE_STAGE1](BGM_ARRANGE_STAGE1.md) | 第1段（静的作業）4件の結果 |
| [BGM_ARRANGE_GATE](BGM_ARRANGE_GATE.md) | 先行ゲート実測（案B：非音楽改修の分離・再適用の可否） |
| [BGM_ARRANGE_POC](BGM_ARRANGE_POC.md) | 第2段 技術PoC（PoC-1〜PoC-4）の結果 |

## 履歴：統合改修（v001〜v015）の過程・受入記録

すべて当時の記録であり、統合改修の現行状態は v015 受入（[INTEGRATED_V015_TRIAL](INTEGRATED_V015_TRIAL.md)、受入記録は `V015_USER_ACCEPTANCE_20261103.json`）。

### 版ごとの試用・受入

| 文書 | 役割 |
| --- | --- |
| [MAP_SKIP_V003_TRIAL](MAP_SKIP_V003_TRIAL.md) ／ [V004](MAP_SKIP_V004_TRIAL.md) ／ [V005](MAP_SKIP_V005_TRIAL.md) ／ [V006](MAP_SKIP_V006_TRIAL.md) ／ [V007](MAP_SKIP_V007_TRIAL.md) | MAP表示込みskip候補 v003〜v007 の試用記録（v006・v007は当時の試用範囲で本人確認済み） |
| [MUSIC_CACHE_V009_TRIAL](MUSIC_CACHE_V009_TRIAL.md) | v009音楽試用と統合の記録（全機能統合の受入は冒頭の訂正どおり撤回済み） |
| [INTEGRATED_V010_TRIAL](INTEGRATED_V010_TRIAL.md) ／ [V011](INTEGRATED_V011_TRIAL.md) ／ [V012](INTEGRATED_V012_TRIAL.md) | 統合基準 v010〜v012 の試用記録（いずれも後継版に supersede） |
| [INTEGRATED_V013_TRIAL](INTEGRATED_V013_TRIAL.md) | v013 完成版の記録（当時の完成基準。後に v014／v015 の追加作業あり） |
| [INTEGRATED_V014_TRIAL](INTEGRATED_V014_TRIAL.md) ／ [F_STYLE_UNIFICATION_V014](F_STYLE_UNIFICATION_V014.md) | v014 F方式統一の試用記録／作業記録（表示不具合により未受入。訂正は [V014_USER_DISPLAY_FAILURE](V014_USER_DISPLAY_FAILURE.md)） |
| [INTEGRATED_V015_TRIAL](INTEGRATED_V015_TRIAL.md) | v015 表示修正版の記録（本人受入完了。統合改修の現行の到達点） |
| [V009_INTEGRATION_FAILURE](V009_INTEGRATION_FAILURE.md) | v009統合不足（起動時CD読込み単位）の原因と訂正 |
| [V014_USER_DISPLAY_FAILURE](V014_USER_DISPLAY_FAILURE.md) | v014表示不具合と v015 修正の記録 |

### 要件・設計・部品の記録

| 文書 | 役割 |
| --- | --- |
| [SKIP_REQUIREMENTS_REVIEW](SKIP_REQUIREMENTS_REVIEW.md) | 戦闘skipの前例・要求・v002不足の再点検 |
| [FULL_SKIP_PROGRESS](FULL_SKIP_PROGRESS.md) | 全要件版skipの checkpoint（v003時点まで。以後の正本は CURRENT_SCOPE） |
| [SKIP_IO_REVIEW](SKIP_IO_REVIEW.md) | 戦闘skipの読込み・展開境界の監査 |
| [SKIP_PRESENTATION_MASTER](SKIP_PRESENTATION_MASTER.md) ／ [SKIP_PRESENTATION_CONTROLLER](SKIP_PRESENTATION_CONTROLLER.md) ／ [SKIP_DISPLAY_GATE_COMPONENT](SKIP_DISPLAY_GATE_COMPONENT.md) ／ [SKIP_RESULT_PLAN](SKIP_RESULT_PLAN.md) | skip表示系の部品記録（単体段階の説明を含む） |
| [MAP_PRESENTATION_LEASE_PLAN](MAP_PRESENTATION_LEASE_PLAN.md) ／ [MAP_PRESENTATION_LIFETIME](MAP_PRESENTATION_LIFETIME.md) ／ [MAP_GPU_FENCE](MAP_GPU_FENCE.md) ／ [MAP_DISPLAY_LEASE_COMPONENT](MAP_DISPLAY_LEASE_COMPONENT.md) ／ [MAP_DISPLAY_SCRIPT_COMPONENT](MAP_DISPLAY_SCRIPT_COMPONENT.md) ／ [MAP_ASSET_PREFLIGHT](MAP_ASSET_PREFLIGHT.md) | MAP表示 lease／寿命／GPU境界の設計・解析記録 |
| [POSTCOMMIT_OWNED_JOIN_DESIGN](POSTCOMMIT_OWNED_JOIN_DESIGN.md) ／ [POSTCOMMIT_JOIN_PROGRESS](POSTCOMMIT_JOIN_PROGRESS.md) ／ [POSTCOMMIT_ACCEPTANCE](POSTCOMMIT_ACCEPTANCE.md) | 所有付き postcommit join の設計・統合状況・受入表 |
| [LETHAL_HANDOFF_REFERENCE_COMPARISON](LETHAL_HANDOFF_REFERENCE_COMPARISON.md) | HP0→撃破の SRW3完成版との比較（調査のみ） |
| [PLAYER_PROMPT_RETIREMENT](PLAYER_PROMPT_RETIREMENT.md) ／ [PLAYER_SQUARE_ACCEPTANCE_TIMING](PLAYER_SQUARE_ACCEPTANCE_TIMING.md) | 確認UI退役の修正記録／□受付開始の調査 |
| [EARLY_CONFIRMATION_BUFFER_PLAN](EARLY_CONFIRMATION_BUFFER_PLAN.md) | 曲準備中の決定入力保持の設計（v011に統合） |
| [PREFENCE_ACCEPTANCE](PREFENCE_ACCEPTANCE.md) | Prefence修正候補の判断表（未配布） |
| [V004_RUNTIME_INVESTIGATION](V004_RUNTIME_INVESTIGATION.md) ／ [V005_DARK_PHASE_STATE_REVIEW](V005_DARK_PHASE_STATE_REVIEW.md) | v004失敗後の原因調査／v005暗転stateの照合 |
| [DIAGNOSTIC_V001](DIAGNOSTIC_V001.md) | 8MiB有効化・受け渡し診断 v001 |
| [RUNTIME_CHECKPOINT](RUNTIME_CHECKPOINT.md) | runtime制約と版ごとの検証経過（冒頭の現行主張は v013 時点のもの。注記参照） |

### cache・外枠・演出の記録

| 文書 | 役割 |
| --- | --- |
| [CACHE_STAGE1_PLAN](CACHE_STAGE1_PLAN.md) ／ [CACHE_STAGE1_ACCEPTANCE](CACHE_STAGE1_ACCEPTANCE.md) ／ [CACHE_VOLTES_CANDIDATE_ACCEPTANCE](CACHE_VOLTES_CANDIDATE_ACCEPTANCE.md) | 高速化第1段（表示素材cache）の計画・判断表・統合候補判断表（v007の範囲で完了） |
| [CACHE_STAGE2_PLAN](CACHE_STAGE2_PLAN.md) ／ [CACHE_STAGE2_ACCEPTANCE](CACHE_STAGE2_ACCEPTANCE.md) | 拡張RAM第2段 BOM候補の保存記録・受入境界（配布保留のまま） |
| [MUSIC_RAW_CACHE_ADAPTATION](MUSIC_RAW_CACHE_ADAPTATION.md) ／ [MUSIC_RAW_CACHE_ACCEPTANCE](MUSIC_RAW_CACHE_ACCEPTANCE.md) | SRW3音楽raw cacheのNEW適応と受入境界（第3段では raw cache を残さない方針に変更済み） |
| [SRW3_MEMORY_REFERENCE_MATRIX](SRW3_MEMORY_REFERENCE_MATRIX.md) | SRW3完成版を基準にしたNEW拡張RAM対応表 |
| [WINDOW_FRAME_RECOLOR](WINDOW_FRAME_RECOLOR.md) | 外枠ダークグレー化の要件・調査（v012／v013に統合。冒頭の現行主張は v013 時点のもの。注記参照） |
| [VOLTES_EPISODE1_SCENE2_CUT](VOLTES_EPISODE1_SCENE2_CUT.md) | ボルテスV合体の中間場面カットの要件・検証（v007に統合） |

### その他の記録物

- `docs/*.json` は各文書に紐づく検証・配布・受入の証跡データ。文書側から参照される。
- [analysis/research/battle/README](../analysis/research/battle/README.md) は native scheduler 監査スクリプトのアーカイブ（英語）。現行作業の入口ではない。

## 作業前提とその所在

引き継ぎ先がこの環境の前提を知らない場合に、どこを見れば分かるかの一覧。

| 前提 | 所在 |
| --- | --- |
| 候補CHDの置き場と運用（`private/candidates/`、git管理外。supersede時は SHA-256 を STAGE3 に記録してから旧CHDを削除） | README「第3段」節、STAGE3 §19.4 等の各候補の節 |
| 作業音源の置き場（`agent-work/bgm_sources/`、git管理外） | STAGE3、[BGM_ARRANGE_PHASE_C_PREP](BGM_ARRANGE_PHASE_C_PREP.md) |
| F完結編のCHD（F側23曲のペイロードの供給元。参照元 repo `nabu1979/romhack-srwf-rebuild` の完成版 TRIAL69 相当の媒体。git管理外で、引き継ぎ素材として別途受け渡される。2027-01-02 本人発言） | 本索引で明示（具体的な抽出手順の記録は repo 内に無い） |
| DuckStation観測環境の置き場（`agent-work/duckstation/`、git管理外）と注意事項（Automatic Updaterダイアログ、再起動時のパッケージ喪失等） | STAGE3 §18.5・§19.5 ほか各節。導入時の記録は `docs/DUCKSTATION_SETUP.json`（2026-10-26、旧作業時のもの） |
| 動作前提の設定値（RAM 16MB、VRAM 2MB、CD読み込み高速化） | README「第3段」節 |
| Drive側の置き場（原本・作業成果のフォルダ） | README「原版・作業場所」 |
| git操作のラッパー（`~/workspace/repos/git-gh.sh` 経由で git/gh を実行する） | 本索引で明示（従来 repo 内に記載は無かった） |
| README現行状態の維持ルール | STAGE3 §20 |

## 用語（この repo 独自の使い方）

| 用語 | 意味 |
| --- | --- |
| pair | 原作の音楽データの組（SEQとVABの組）。内部indexで数え、元pair表は47組。サウンドテスト42曲と対応する |
| payload | アレンジ側の再生データ。対応表の曲ごとに登録し、未登録の pair はアレンジ選択時も原曲が流れる（例外8曲の実現方法） |
| native | 原作側の音楽再生系（原曲の再生機構）。対義でアレンジ側の再生系を指す |
| resident | 拡張RAM等に常駐させたアレンジ再生系のコード |
| キュー経路／直接経路 | BGM発行の2経路。キュー経路は発行入口 `0x80034170` を通るもの、直接経路はそれを通らず最終段（`0x80034DFC`）で完了するもの（プロローグ等） |
| 振り向け | 発行された pair をアレンジ側の payload 再生へ差し替えること |
| セトル（settle）遅延 | 直接経路の開始前に置く待機（tick数）。描画読み込みとの競合回避のため。v36では60 tick |
| ラッチ（opt_latch） | オプションで設定したモードを保持し、再入場時のカード側リロードへ書き戻す仕組み（v29〜） |
| 影レコード方式 | native側にレコードを影として残し、アレンジ再生と併存させる未実装の方式。停止ボタンと敵フェイズフリーズへの対処方向（STAGE3 §19.3） |
| 案B | 第3段の土台の作り方。原版を土台に v015 の非音楽改修だけを分離・再適用し、音楽層は原曲状態から設計する方式（[GATE](BGM_ARRANGE_GATE.md)） |
| evlog | resident側のイベントログ（再生・停止等の記録。観測用） |
