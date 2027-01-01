> **履歴資料**：本書は作業過程の記録であり、現在の状態を示すものではない。現行状態は [README](../README.md) と [文書索引](INDEX.md) を参照。

# 先行ゲート実測（案B：非音楽改修の分離・再適用）

2026-12-30 実施。[計画書](BGM_ARRANGE_PLAN.md) 第2段 項目0（先行ゲート）への回答である。問い：現行の統合ビルドは入力として v013 raw track1 を要求しているが、**原本 Track 1 を起点に、音楽層を原曲状態のまま、v015 の非音楽改修だけを分離・再適用したビルドを生成できるか**。生成物（候補 blob・媒体・CHD）はすべて private（git 管理外）に置き、本書にはハッシュと内訳のみを記録する。配布はしない。

## 1. パイプライン構造の実測（分離点の特定）

tools 群と契約文書を実物で読み、生成経路を以下のとおり確認した。推測で補った部分はない。

- **v013 の生成経路**（[CURRENT_INTEGRATED_BUILD](CURRENT_INTEGRATED_BUILD.json) の reproduction_order）：原 BOOT に対し `bgm_replacement.build(compact_equal_seq=True)`（置換2曲：record 24←SRW3 record 60、record 34←SRW3 record 49）→ `bgm_target_contract`（2表の差し替えを型付きで許可）→ `music_media_profile` → `music_cache_extension` → `resident_loader` → `early_input_extension` → 共有 window パレット（v012）→ `battle_panel_palette` → `new_window_media`（boot 名 SRWNEW.EXE）。統合機能は v007 戦闘スキップ群、音楽 raw cache、置換2曲、early confirmation buffer、パレット2種、boot identity である。
- **v015 の追加層**：`build_f_style_candidate.py` は v013 raw track1 から採用 artifact を抽出・認証（`f_style_inputs.read`、各 SHA 照合）し、その上に f-style 層（prepared confirmation、F 由来の表示素材、tasks、scatter）を載せる。媒体生成は別工程（`f_style_media`）。
- **分離点**：音楽への依存は次の4か所に局在する。
  1. BGM アーカイブ2件と BOOT 内2表（`bgm_target_contract` の対象範囲）。
  2. 音楽 media profile（catalog／directory words／revision）。core 内では音楽拡張の request 部品だけがこれを埋め込む。
  3. `window_frame_target` の **base ピン**：受理済み v011 target の SHA `71c9794b…` を固定しており、その target は置換済み BGM 表を含む。パレットパッチ自体（アドレス `0x800B1E04`、OLD 4語→NEW 4語）は音楽と無関係だが、契約の検証は base の同一性まで要求するため、原曲テーブル基底ではそのまま通らない。
  4. `new_bgm_media` の **置換音楽ピン**：置換後アーカイブの SHA・配置（LAYOUT）・表 SHA を固定しており、原曲配置の媒体プランは受け付けない。
  - 3・4 はいずれも「パッチ内容の音楽依存」ではなく「契約・プランのピン留め」であり、変更範囲は特定できる（§8）。

## 2. 私有入力の復旧（5件全件、ハッシュ照合済み）

第1段で不在と記録された私有入力を全件復旧した（[STAGE1](BGM_ARRANGE_STAGE1.md) §3 の欠落は解消）。

| 入力 | 取得元 | 照合結果 |
|---|---|---|
| 原 BOOT `SLPS_005.50` | 本環境に既存（agent-work/private） | SHA-256 `72062905…ac05a50` 一致 |
| 展開済み MAP | 原本抽出の `MAP.LZB`（packed SHA `775c29bd…` 一致）を `tools/lzb.py` でデコード（122,135 B 全消費） | 266,448 B、SHA-256 `32efe625…` 一致 |
| v013 raw track1 | Drive 納品フォルダ `SRW_NEW_INTEGRATED_v013_TEST_20261027T2300` の4分割 ZIP（各 part の SHA を manifest と照合）→ ZIP SHA `e5c5fb05…` → CHD SHA `ce2360a9…` → track1 抽出 | 650,139,840 B、SHA-256 `912e434b…` 一致 |
| F `EFFECT.BIN` | Drive の F repo game-images にある PS版『スーパーロボット大戦F』(JP)（SLPS_01727）CHD から ISO 抽出 | 2,250,125 B、SHA-256 `251e15bc…` 一致 |
| SRW3 `F_BGM.BIN` | Drive の srw3 repo game-images にある PS版『第3次スーパーロボット大戦』(SLPS_02530) 分割 ZIP → CHD から ISO 抽出 | 15,893,336 B、SHA-256 `e4f9f089…` 一致（`bgm_replacement.EXPECTED['source']`） |

復旧できなかったもの：v010 候補の `music_profile.json`（`private/candidates/integrated-v010-20261027/`）。未出荷候補の生成物で、Drive 納品フォルダにも存在しない。影響は `test_early_input_integration` の skip 解消のみで、本ゲートのビルド経路は使わない（early input 部品は f-style 統合の中で生成・検証される）。

## 3. 対照ビルド（現行パイプラインの再現性）

復旧入力で stock の `build_f_style_candidate.py` をそのまま実行し、v015 納品記録（Drive の VALIDATION.json）と突き合わせた。

- 5 artifact 全て byte 一致：NEWBOOT.EXE `11ca6561…`、NEWCORE.BIN `df96fbf7…`、SLPS_005.50 `3b032167…`、BGM_SEQ.BIN `912efb57…`、BGM_VAB.BIN `ad64b107…`。
- さらに stock の媒体工程（`f_style_media`）→ CHD 化すると、CHD の SHA-256 が v015 納品 CHD と一致した（`cc3db1fb…`）。**入力復旧とパイプライン再現性は媒体・CHD まで end-to-end で証明された。**
- v013 側の生成チェーンも原点から確認した：`bgm_replacement.build(原BOOT, 原SEQ, 原VAB, F_BGM, compact_equal_seq=True)` が置換後アーカイブを byte 一致で再生成する（SEQ `912efb57…`、VAB `ad64b107…`）。

## 4. ゲートビルド（原曲音楽＋非音楽改修のみ）

構成（repo tools は無改造。組成スクリプトは作業領域のみ）：

- target BOOT ＝ MEM8 BOOT（原 BOOT＋byte `0x22F0`＝8）＋ **identity の2表プロファイル**（old＝new＝原曲テーブル）＋ window パレットパッチ（v012 と同一のアドレス・値）。
  - window 契約の base ピンは、本実測のプロセス内でのみ `71c9794b…`（v011 target）から MEM8 BOOT の SHA へ張り替えて再発行した。パッチ内容は不変（§8 の正式化項目1）。
- 音楽 media profile ＝ 原曲アーカイブを **元の extent のまま**（SEQ：LBA 1046／767,507 B、VAB：LBA 1421／7,950,576 B）で構築。catalog 94行／94 unique、revision `429492354`（第1段の原曲 profile と一致）。
- 統合生成は stock の `f_style_integration.generate` をそのまま使用（legacy core の hook パッチ照合、scatter 検証、loader 契約生成はすべて内部で通過）。

生成 artifact（SHA-256）：NEWBOOT.EXE 38,912 B `934e40df…`、NEWCORE.BIN 104,448 B `7f0ea3f0…`、SLPS_005.50 946,176 B `7048cc7e…`、BGM_SEQ.BIN／BGM_VAB.BIN は原曲 byte そのもの。

### 対照（v015）との差分内訳

- **SLPS_005.50**：差分は2つの BGM テーブル範囲内（ファイルオフセット `0x56BEC`–`0x56EE0`）**のみ**。MEM8 バイト、window パレット、全コードは一致。
- **NEWCORE.BIN**：サイズ同一（104,448 B）。scatter 構造（extent／chunk／metadata／payload の配置）は完全一致。
  - legacy core extent（先頭 64 KiB）：**差分 0 バイト**。
  - 音楽拡張 extent（10,240 B）：差分 2,526 バイト、全て catalog データ範囲（ファイル `0x10AA8`–`0x122A4`）内。コード部分は一致。
  - f-style 拡張 extent（28,672 B）：差分 **1 バイトのみ**。init 部の `jal` 1命令の飛び先（`0x8023F240`→`0x8023F250`）で、音楽拡張側エントリの配置が catalog 行数差（unique 93→94）で 16 B ずれたことの反映。音楽由来の派生差分であり、独立したコード差ではない。
- **NEWBOOT.EXE**：サイズ同一。内容差は契約・target SHA・CRC の埋め込みによる（構造上必然）。

すなわち、非音楽改修は原曲音楽の土台の上に **差分が音楽由来データへ限定される形** で再適用できた。

## 5. 媒体生成

- stock の `f_style_media.plan` はゲートビルドに対して `ValueError: exact reviewed music SHA` で停止した（§1 のピン4 を実測で確認。代替で埋めず、停止地点として記録する）。
- 変種構成（再配置なしプラン）：`new_media.prepare`（named-wrapper プラン。音楽ファイルには触れない）＋ `new_window_media` の battle panel セクタパッチ、の組成で plan を構築し、stock の書込み器（逆ハッシュ検証＋全量読戻し内蔵）で書いた。
  - 変更セクタ数 77（うち panel 3：LBA 24083／24517／24632）。plan hash `40a0830d…`。
  - 出力 track1 SHA-256 `02214705…`、track2 は原本と同一 `2fbf5a94…`（無変更）。
  - 読戻し（独立に ISO を走査）：BGM_SEQ.BIN は LBA 1046 に原曲 SHA `d232161c…`、BGM_VAB.BIN は LBA 1421 に原曲 SHA `0ec3b340…`、NEWCORE.BIN／SRWNEW.EXE はゲート blob と byte 一致、SYSTEM.CNF は `BOOT=cdrom:\SRWNEW.EXE;1`。
  - CHD 化（createcd）＋ verify 合格。extractcd 往復で両 track とも byte 一致。ゲート CHD の SHA-256 は `64313b4d…`。

## 6. 検証ゲート（repo テスト）

関連スイート（bgm_target_contract／music_media_profile／music_cache_extension／early_input_integration／f_style_scatter／f_style_tasks／f_style_assets／resident_scatter_contract／battle_panel_palette／music_loader_integration／player_decision_boundary）を復旧した私有入力で実行：**40 tests OK（22 skipped）**。

- skip の内訳は既存の私有 fixture 欠落のみ：`test_early_input_integration`（'private original/profile required'、§2 の v010 profile 欠落）、`test_music_loader_integration`（'sector-fixed candidate absent'）。どちらもゲートビルドの生成経路とは別系統で、第1段時点から同じ状態。
- ビルド生成そのものが内部契約検証（hook preimage、scatter、loader 契約、媒体の逆ハッシュ・読戻し）を全て通過していることが主たるゲート証拠であり、テストはその補完である。全テストファイルの discovery 一括実行は本実測では完走させていない（長時間化したため中断し、上記の関連範囲で代替した）。

## 7. 実行時確認（DuckStation、タイトル画面チェックポイント）

環境：DuckStation 0.1-13381、RAM 16MB／VRAM 2MB、高速読み込み設定は §9。ゲート CHD と対照 CHD（v015 再現）を、それぞれ単独インスタンスで起動した。

- 両者とも WinkySoft ロゴを経てタイトル画面（スタート／ロード／コンティニュー／オプション）へ到達。ゲート 57 FPS、対照 60 FPS（ソフトウェアレンダラ、本 VM 負荷下の参考値）。
- タイトル画面でセーブステートを取得し RAM（16,777,216 B）を比較：**ゲートと対照で全域 byte 一致（差分 0）**。
  - core のファイル同一バイト範囲（101,921 B）についても RAM 上の差は 0。RAM とファイル像の差分量は両者でほぼ同一（legacy extent 41,200 B＝41,200 B、f-style extent 9,704 B＝9,704 B、音楽拡張 4,564 B 対 4,559 B）。
  - BOOT の BGM テーブル領域は、両者とも RAM 上では原曲テーブルの値を保持していた（ファイル側の表は構成どおり異なる。タイトル時点の RAM 状態が一致する範囲の観測として記録し、機構の断定はしない）。
  - window パレットの RAM 上の位置（`0x800B1E04`）は両者とも旧値を保持していた（ファイル側は両者とも新値で一致）。
- 範囲の限定：これはタイトル画面到達時点のチェックポイントである。戦闘スキップ・地図表示・音楽 raw cache の実再生などゲーム内挙動は本ゲートでは行使していない（第2段 PoC の範囲。v015 自体も納品時点で runtime_verified=false）。

## 8. ゲート判定材料

**Go と言える条件は満たされた**（本書の実測範囲）：

- 原本 Track 1 起点で、音楽層を原曲状態に保ったまま非音楽改修を再適用したビルド・媒体・CHD を実際に生成できた。
- 非音楽部分の v015 との一致は byte 単位で内訳まで確認済み（§4）。差分は音楽由来データ（テーブル、catalog、派生アドレス、契約埋め込み）に限定される。
- 実行時も、タイトル画面チェックポイントでは v015 相当と全 RAM 一致（§7）。

production 化（第3段の土台としての正式なビルダー化）へ進む前に残る正式化は2点で、いずれも変更範囲は特定済み、パッチ内容そのものは不変である：

1. **window 契約の base 再発行**：`window_frame_target` の base ピンを、原曲テーブル基底（MEM8 BOOT）にした版を正式な契約として発行する。本実測ではプロセス内の張り替えで代替した。
2. **再配置なし媒体プランの正式化**：`new_bgm_media` の置換音楽ピンを外し、原曲 extent のままの媒体プラン（本実測の変種構成）を正式な工程として置く。

## 9. 付随作業：DuckStation 高速読み込み設定

本件前提（F の前提と同等）を `agent-work/duckstation/` の settings.ini へ反映し、設定値として記録する：

```ini
[CDROM]
ReadSpeedup = 0
SeekSpeedup = 0
LoadImageToRAM = true
```

- 値の解釈は F repo（`romhack-srwf-rebuild`）の記録（`docs/STREAMING_PLAYBACK.md` §47）に従う：Read/Seek の内部値 0＝Maximum、Preload は `LoadImageToRAM`。本実測の起動確認（§7）はこの設定下で実施した。読み込み速度への実効の切り分け検証は PoC の範囲とする。
- RAM 16MB（`[CPU] RAMSize = 16MB`）／VRAM 2MB（`[Console] VRAMSize = 2MB`）は Phase A で設定・実効確認済みのものを継続使用。

## 確認できたこと／できていないこと

確認できたこと：

- パイプラインの分離点の特定（§1）と、私有入力5件全件の復旧・照合（§2）。
- 現行パイプラインの v015 完全再現（CHD まで byte 一致、§3）。
- ゲートビルドの生成と、差分が音楽由来へ限定されることの内訳確認（§4）。
- ゲート媒体・CHD の生成、読戻し、往復一致（§5）。
- タイトル画面チェックポイントでの v015 相当との全 RAM 一致（§7）。

できていないこと（不足物と所在）：

- window 契約・媒体プランの正式化2点（§8）。実測では代替手段（プロセス内張り替え／変種構成）で生成しており、repo tools の正式な工程としては未整備。
- ゲーム内挙動の確認（戦闘スキップ、表示、音楽再生）は未実施。第2段 PoC の範囲。
- v010 候補 profile の復旧（§2）。所在の見当は Drive 納品フォルダ群までで、それ以前の未出荷候補は残っていない。
- 2択ポップアップの項目テキスト描画経路（従来からの申し送り、第3段で扱う。本ゲートの範囲外）。
