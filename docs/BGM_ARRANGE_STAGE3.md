# 第3段：本実装・統合の実施記録

計画は [BGM_ARRANGE_PLAN.md](BGM_ARRANGE_PLAN.md) 第3段。合格条件は
「オリジナル側の native 再生が v015 と無変更で動作すること。アレンジ側で
対象枠すべてが再生・ループし、曲切替とフェードが仕様（短いフェードアウト
のみ）通りであること。v015 の既存機能（戦闘スキップ、表示素材 cache 等）に
回帰がないこと」。受入判定は本人が行う。本書は項目ごとに
「確認できたこと／できていないこと」を分けて記録する。

## 1. 全フック統合候補の生成と検証

### 確認できたこと

- 統合候補ビルダー `tools/build_stage3.py`（組成は
  `tools/build_stage3_candidate.py`）で、原曲基底（案B正式ビルダー、
  音楽 raw cache なし）へ arrange 再生系 resident・ラベル置換・
  ステレオ固定・全ライフサイクルフック（issue `0x80034170`／stop
  `0x800342D4`／driver-init `0x80033F4C`／tick `0x80041788`）を統合した
  候補を生成できる。全パッチは BOOT 側の before 語をビルド時に検証する。
- issue フック単独変種（hiss5）はロゴ表示→オープニング再生まで正常進行。
- tick フック統合の初期候補（v2／v3）が起動直後にハングした件は、
  原因を単一セッショントレースで確定した：tick トランポリンの
  displaced 命令を 10 進 `-48` でアセンブルしており、元の
  `addiu $sp,$sp,-0x48`（-72）と異なる語（0x27BDFFD0 ≠ 0x27BDFFB8）に
  なっていた。復帰後の $sp が 24 バイトずれて呼出側スタックを破壊した。
  v2 では jal による $ra 破壊も重なっていた（j 方式化で解消済み、
  commit df0f5e7）。
- 修正として、ビルダーに「トランポリンの displaced 語が tick 入口の
  before 語と一致しなければビルドを止める」検証を追加した
  （commit 8be9fdd）。
- 修正後の全フック統合候補 v5／v6／v7 はいずれも起動→タイトル画面到達を
  実走確認（60 FPS）。hiss5 で確認した範囲は壊れていない。
- 候補の系譜：
  - v5：全フック統合の初回成功。resident blob SHA-256
    `b962cb3a…f896`。媒体 track1 SHA-256 `28adefe3…ad8`、
    CHD SHA-256 `d102bcb9…484`（394,212,220 B、chdman verify 合格）。
  - v6：ラベル文字コード訂正とポップアップ文字列パッチを反映（§4）。
    track1 SHA-256 `7a08b349…641`、CHD SHA-256
    `5797874c23640c475962e29714d66f82aec463d828e9e20c1e6147ed508ebc19`
    （394,212,241 B、chdman verify 合格）。
  - v7：モード判定（read_mode）の意味づけ変更を反映（§5）。
    resident blob SHA-256 `d4cd4e9f…0c6`（7,464 B）。
  - v8：コンテナ基底の 2048 境界整列（§6）。開始成功 1 回を確認。
  - v9：開始処理の非同期化（tick 駆動の状態機械）。候補のみ。
  - v10：FS idle ゲート追加（§6）。現行の検証対象。

### できていないこと

- アレンジ再生中の曲切替・停止・フェードアウト（43 tick≒0.72 秒）の
  実走確認は §6 のブロッカーにより未達。
- XA 戦闘ボイスとの共存は未確認（戦闘到達を要する）。

## 2. raw cache なし土台での実走比較と戦闘スキップ

### 確認できたこと

- 正式土台 nocache2（`private/candidates/original-base-nocache2`）を生成し、
  マップ・戦闘までの実走比較を実施（`agent-work/stage3/nocache_report.md`）。
  legacy core は base と byte 一致、差分は音楽由来範囲に限定される。
- 戦闘スキップの切り分け（`agent-work/stage3/skip_findings.md`）：
  - □入力はパッド状態（HELD `0x800FDE14` の bit 0x80）まで届く。
  - 判定経路（postcommit_dispatch→bridge→old dispatch）は決定画面で
    常時動作している。
  - receipt 生成機構は生きており、1.2 秒長押しでは COUNTER receipt が
    生成され封印まで進んだ痕跡を確認した。
  - ビルド側の組成除去（raw cache 除外）が原因ではない、と言える材料は
    揃った（判定経路・core は base と同一で、除去範囲は音楽 reader のみ）。

### できていないこと

- 封印後に最終段のプレゼンテーション・バイパスが発動しなかった点の
  分離：branch 判定点へのブレークポイント観測と CONDITION
  （`0x8010174C`）・IP／OPCODE の同時記録が不足しており、
  「branch 判定点が呼ばれていない」のか「呼ばれたが条件で clear
  された」のかは未分離のまま残る。
- 本環境の合成入力（Xvfb キー）と実コントローラの生エッジの等価性は、
  パッド状態に現れる点では等価、poll がエッジとして捕捉する点では
  未分離。実コントローラでの最終確認は本人の試用に残る。
- v7 候補での戦闘到達・戦闘スキップ再確認は未実施。

## 3. 外部9曲のループ確定・変換と全32 payloadのコンテナ

### 確認できたこと

- コンテナ `agent-work/stage3/audio/container.bin`：
  104,923,136 B（51,232 sector）、SHA-256
  `0d5ccf22648236e8b736d1a21d7bee79e143f4391952625f54b5a251def42fd7`。
  F 側23曲 70,629,376 B＋外部9曲 34,293,760 B。全32スライスを個別
  ファイルと SHA-256 で照合し一致（`agent-work/stage3/audio/report.md`）。
- F 側23曲は RASALL.BIN（Drive の `ROUTE_A_ALL62_TRIAL69.chd` から抽出、
  197,668,864 B、SHA-256 が repo 記録と完全一致）から RAS2 のまま
  バイト切り出し（再エンコードなし）。
- 外部9曲は ffmpeg（libsoxr）で 44.1kHz ステレオへデコード
  （GC 2曲は 32kHz からリサンプル）。ループ点は PHASE_C_PREP の候補を
  起点に NCC（候補±0.5 秒のサンプル単位探索）で精密化し、採用基準は
  「最良 NCC ≥ 0.5 の場合のみ終端を更新」。終端精密化が入ったのは
  No.8（0.525）、No.15（0.536）、No.16（0.556）、No.21（0.595）の4曲で、
  他5曲は候補のまま。開始点は全曲候補を採用。最終値は28フレーム境界へ
  整列。エンコードは F repo の `route_a_encode.c`（warm-up 方式）で
  RAS1 化し、RAS2 化（slot_blocks=512）。全9曲で往復検証 OK。
- `tracks.json`（32件）と `pair_map.json`（pair 0〜46、null は
  pair 35／36／38／41／42／43／44／45／46）を生成済み。

### できていないこと

- 外部9曲のループ点の試聴確認は本環境では実施していない（候補＋波形
  解析の精密化止まり）。受入段階での本人の試聴確認が残る。
- クロスフェード等の波形編集は行っていない。

## 4. 切替・ラベル・ステレオ固定の統合

### 確認できたこと

- 値ラベル（レコード ID 0x2501／0x2502）の文字コードを実測で訂正した。
  当初の導出（JIS X 0208 カタカナ順の連番）は末尾で誤りだった：
  - ン は `0xE2` ではなく **`0xDF`**（名称テーブル内の実単語
    —オンドラ／ジュンコ／アンドレ等—と、ポップアップ上での
    DF 版／E2 版の並置表示で確定。E2 は繰返し記号様のグリフ）。
  - ー は **`0x11`**（名称・武器テーブルの実単語 —ビーム＝
    `C2 11 CF`、マジンガー＝`CD A7 DF 9B 11 2F`—から特定し、
    ポップアップ表示で横棒グリフを確認）。候補だった E6 は中点（・）、
    E7 は ± 様グリフ、E3 は ＝、E4 は 。、E5 は ：、E8／E9 は 『／』、
    EA は ○、EB は ×、EC〜EF は囲み文字アイコン、F0 以降は2バイト
    漢字コードの先行バイトであることも実測で判明した。
  - 確定コード：アレンジ＝`91 DB DF A7`、ノーマル＝`BD 11 CD DA`。
- 2択ポップアップの項目テキスト描画経路（Phase A 申し送り）を特定した：
  レコードとは別経路で、0xFF 終端の平文文字列テーブルから描かれる。
  実体は BOOT 内 `0x80074D37`（モノラル）／`0x80074D3C`（ステレオ）と、
  同内容の複製 `0x800A1C23`／`0x800A1C28`。実行中 RAM への書込みで
  ポップアップ表示が変わることを実証した。
- ビルダーへ反映（commit 8be9fdd）：レコード2件の置換コード訂正と、
  ポップアップ両テーブルへのパッチ追加。モノラル項目は語境界を跨ぐ
  ため、隣接バイトを保持する重なりワード2語で置換する。
- v6 実走確認：オプション画面の値ラベルに「ノーマル」、ポップアップに
  「アレンジ／ノーマル」が正しく表示される（スクリーンショット
  `agent-work/stage3/runs/v6/options_zoom.png`／`popup_zoom.png`）。
  アレンジ選択時は値ラベルが「アレンジ」になることも確認。
- ステレオ固定パッチ（`0x800432CC` の書込み値0化）は統合済みで、
  パッチ前像はビルド時に検証される。

### できていないこと

- 複製テーブル `0x800A1C23` 側がどの画面で使われるかは未確認
  （マップ内システム設定画面が候補）。使われる場合に備えて同じ
  パッチを入れてあるが、その画面での表示確認はしていない。
- マップ内システム設定画面での切替操作と表示の確認は未実施。

## 5. モード判定（read_mode）の実測と変更

### 確認できたこと（実測）

- タイトル・オプション画面での設定変更は **タイトル word
  （`0x800FDBC4`）だけ**を書き、SYS word（`0x800FECA0`）とドライバ側
  モノラルフラグ（`0x80081420`）は変更しない（v6 実走で実測）。
  オプションを抜けてタイトルへ戻っても、電源を入れ直しても SYS 側は
  変わらない（カード上の SYS はステレオのまま）。
- ゲーム開始後もタイトル word は変更値（0）を保持し、SYS word は
  カード由来（4）のままであることも実測した。
- つまり原作自体も、タイトル・オプションでの変更は SYS の保存／再読込
  を経るまで音声ドライバへ反映されない。当初の read_mode
  （両 word がモノラルのときだけアレンジ）はこの仕様に沿う反面、
  タイトル・オプションでアレンジを選んでもサウンドテストや通常プレイ
  （保存前）では一切アレンジにならず、利用者からは「選んでも切り替わら
  ない」状態になる。

### 変更

- read_mode を「SYS 構造体がロード済み（sys_loaded）であることを前提に、
  **どちらか一方の word がモノラル値ならアレンジ**」へ変更した
  （`driver/arrange/arrange.c`）。根拠は上記の実測：最後に利用者が
  設定した値を有効にする。起動直後（両 word が 0 で SYS 未展開）の
  誤判定は sys_loaded ガードで防ぎ、その区間で発行される pair
  （ロゴ 42／タイトル 46）はいずれも payload を持たない。
- 既知の残留リスク：マップ内システム設定画面でステレオへ戻した際、
  タイトル word がモノラル値のまま残っているとアレンジのままになる
  可能性がある。同画面がタイトル word を書くかは未確認（§4）。

## 6. 統合媒体と実走確認

### v7（read_mode 修正版）

- resident blob SHA-256 `d4cd4e9f…c6`、CHD SHA-256
  `1fe0d1b4…3d9c`（394,212,238 B、chdman verify 合格）。
- オプションでアレンジを選ぶと arrange state の mode=1 になることを確認
  （§5 の read_mode 変更が有効）。サウンドテストで再生操作をすると
  cd_errors が増加し starts は 0 のままだった。
- 原因はコンテナ基底の不整列と確定した：`ARRANGE_CONTAINER_BASE` が元の
  VAB サイズ 7,950,576 のままで、2048 で割り切れない（余り 240）。
  native CD prepare の着地計算（buf ＋ (file_offset & 0x7FF)）により
  全 payload 読込が宛先バッファ内で +240 バイトずれて着地し、RAS2
  ヘッダ検証が常時失敗していた。

### v8（コンテナ基底整列の修正）

- combined VAB 末尾へ 1,808 バイトのゼロパディングを入れ、コンテナ
  基底を 7,952,384（2048 境界）へ整列した（commit 6caa768、6e91b4c）。
- resident blob SHA-256 `374f930f…a90`、track1 SHA-256
  `da62983a…651`、CHD SHA-256
  `90e1647c79483e9abf7991661ab627a82d7fa730ff8cea23ab195b35b0ee2b76`
  （394,465,235 B、chdman verify 合格）。所在は
  `private/candidates/stage3-v8-media/v8.chd`。
- 第1セッションで **start_track の完走を 1 回確認**：サウンドテストで
  pair 33／payload 18 が playing=1、starts=1、cd_errors=0、
  total_blocks=77,142（tracks.json の payload 18 と一致）、タグが逐次
  記録され、ヘッダ読込と先行フィルが機能した。データ経路（コンテナ
   addressing・RAS2 検証・ウィンドウフィル・SPU セットアップ）は
  この 1 回で正しいことが示された。
- しかし同じセッションの2回目の開始試行以降、開始のたびにゲームが
  停止するようになった。停止時の状態は一貫している：当方の CD
  リクエストが in flight のまま、フレームカウンタ `0x8005B85C` が
  凍結し、CPU は BIOS 例外ハンドラ域（0xBFC0D8E0 周辺）にいる。
  つまり例外が発生して BIOS の例外ループに入っている。

### 停止の切り分け（v8〜v10 で実施）

確認できたこと：

- フレームカウンタ `0x8005B85C` はタイトル／オプション／サウンド
  テストのいずれでも 60/s で進む（実測）。ディスパッチャ
  `0x8004B198` はサウンドテストでも tick 対象 `0x80041788` を
  呼ぶ（BP 計数 66 回／12 秒）。「tick が呼ばれない」説は否定された。
- native CD pump の状態4ハンドラが待つ poll `0x8004E5FC` は、この
  フレームカウンタを含む複合時刻を期限に使う。issue フック文脈で
  cd_service(1) を回し続ける v8 のブロッキング設計は、その時刻源を
  自分で止める構造的欠陥があった（64 セクタフィルが状態4から
  永遠に進まない実測あり）。
- 要求構造体へのアクセス範囲は prepare／pump／全ハンドラとも
  オフセット 36 以内で、当方の 48 バイト確保は不足していない。

### v9（開始の非同期化）

- start_track のブロッキングを廃し、開始を tick 駆動の状態機械
  （CD idle 待ち→ヘッダ読込→ヘッドフィル→キーオン）へ変更した。
- resident blob 7,416 B、CHD は未作成（候補のみで検証し、停止の
  再現を受けて媒体化を v10 へ進めた）。

### v10（FS idle ゲート追加）

- 開始前に native FS の idle が 20 tick 連続するまで CD キューへ
  触らないゲートと、driver-init 時の in-flight リクエスト放棄を
  追加した。
- CHD SHA-256
  `d5cd3f48fd54816a0a6c674204ee26f7822c12c1b92e76986c84643ac9980506`
  （394,465,274 B、chdman verify 合格）。所在は
  `private/candidates/stage3-v10-media/v10.chd`。
- それでもサウンドテストでの開始は同一の形で停止した（stage 1、
  ヘッダ読込 in flight、カウンタ凍結、CPU は BIOS 例外域）。
  v8 でも選択後 30 秒 idle を置く手順で同じ停止を再現したため、
  「native 側ロードとの競合が idle で解ける」説も否定された。
- ゲーム本編側の確認：NEW GAME のプロローグをアレンジモードで
  進行させた範囲では停止は起きず、ゲームは通常進行した。ただし
  観測範囲内で発行されたのは native／例外側の pair のみで、
  payload を持つ pair の開始には到達していない（第1マップ未到達）。

### できていないこと（ブロッカー）

- **当方の CD リクエストが in flight の間に例外が発生し、BIOS の
  例外ループへ入る**現象が、ブロッキング／非同期・idle ゲートの
  有無によらずサウンドテスト文脈で再現する。例外の発生箇所
  （当方リクエストに対する pump 内か、native 側が自前リクエストを
  pump する際か）は分離できていない。GDB スタブは cop0 の EPC を
  公開せず、RAM 内の BIOS 例外フレームには BIOS シェルの割り込み
  文脈しか残っておらず、発生箇所の特定には至らなかった。
- 帰結として、アレンジ側の再生継続・ループ・曲切替・フェードの
  実走確認は、v8 第1セッションの 1 回の開始成功を除き実施できて
  いない。

## 7. 合格条件への対応状況

- オリジナル側の native 再生が v015 と無変更で動作すること：
  タイトル／オプション／サウンドテストでの native 再生と、
  プロローグの通常進行は確認。マップ・戦闘までの実走比較は
  未実施（第1マップ未到達）。
- アレンジ側で対象枠すべてが再生・ループし、曲切替とフェードが
  仕様通りであること：**未達**。開始成功は pair 33 の 1 回のみ。
  §6 のブロッカーにより、再生継続・ループ wrap・曲切替・
  フェードアウト（43 tick）の実走確認ができていない。
- v015 の既存機能に回帰がないこと：戦闘スキップは §2 の未分離点
  （封印後の branch 判定）が残ったまま（arrange ビルドの組成が
  原因ではない材料は揃っている）。戦闘到達自体が未実施。
- 第3段は未完了。残る作業は §6 ブロッカーの分離（例外発生箇所の
  特定）が先行し、その後にアレンジ側の本格実走確認、マップ・
  戦闘での回帰確認が続く。
- **その後の実施結果は §8**：ブロッカーは分離・解消済み
  （真因は tick の小スタック上での prepare 実行）。フィラー
  修正、モード切替デッドロックの修正を経て、本番候補は v22。
  サウンドテスト停止ボタンの制限、戦闘到達後の確認等が残る。

## 8. ブロッカーの分離・解消と追加修正（2026-12-31）

### 8.1 例外発生箇所の分離

GDB スタブが cop0 EPC を公開しないため、RAM 例外ベクタ
`0x80000080` に記録用スタブを差し込み、例外の Cause／EPC／
BadVAddr／レジスタを固定領域（0x80250C20）へ残す方式で採取した。
なお初版のスタブ自体に R3000A のロード遅延スロット違反
（`lw`／`mfc0` の直後に NOP なしで結果を使用）があり、記録値の
異常（EPC=0x10000400 等）はまずこのバグで説明できた。`.set
noreorder`＋明示 NOP へ書き換えた v12diag でレコーダは正常化し、
タイトル画面で通常の Syscall 例外のみを記録することを確認した。

再現手順（タイトル→オプション→アレンジ→サウンドテスト→
NO.1 再生）で捕捉したクラッシュは単発で、カスケードは無い：
Cause=0x10（AdEL）、EPC=0xFFFFFFFF、BadVAddr=0xFFFFFFFF、
ra=0xFFFFFFFF、sp=0xFFFFFFBA。アドレス -1 へのジャンプの
フェッチで落ちており、突入時点でレジスタは既に破壊されていた。

パンくず記録（CRUMB リング）で、当方の初回 cd_prepare が正常
復帰し、その同一 tick 内・arrange_tick 復帰後のゲーム側処理で
落ちることまで絞り込んだ。さらに cd_prepare 入口のブレーク
ポイントで SP を採取すると、native 側の呼出はすべてメイン
スタック（0x801FFxxx）だったのに対し、**当方の呼出は
sp=0x8005B710** だった。native tick（SEQ 更新 0x80041788）は
0x8005Bxxx の BSS 内の小さな専用スタック上で走っており、
prepare の 296 バイトフレーム＋pump／CD_WAIT チェーンがこの
スタックを溢れさせ、直下の実働中データ（ディスパッチャの
保存 SP 等）を上書きしていた。次のディスパッチャ周期で
tick へ sp≈2 で入り、プロローグのストアで AdES
（EPC=0x80041798、BadVAddr=0xFFFFFFFE）となるか、壊れた
ポインタ経由で -1 へ跳んで AdEL となった。v8〜v10 の全変種が
同一形で停止した理由（いずれも prepare を tick 文脈から呼んで
いた）とも整合する。

付随して確定した環境事実：本 DuckStation 個体では CPU 書込みが
0x80800000 以降に残らない（記録用 magic が RAM 全域に存在せず、
GDB の 'm' でも 0x80800000 は読めない）。PoC-2 の上位 8MiB
DMA 不発の機構はこれで説明が付く。arrange 本体は同領域へ
書かないため本番への影響はない。

### 8.2 修正1：tick トランポリンのスタック切替

tick トランポリンが入口で呼出側 SP を callee-saved レジスタへ
退避し、専用スタック（8 KiB、BSS）へ切り替えてから
arrange_tick を呼ぶ形へ変更した（`tools/build_arrange_resident.py`
の生成コード。恒久修正）。あわせて、トランポリンの displaced
語検証を固定オフセットから構造方式（範囲内の単一の `j resume`
の直前語と entry word を照合）へ変更した。v16diag で
starts=1／playing=1／cd_errors=0／例外なしを確認し、
**ブロッカーは解消した**。

### 8.3 修正2：フィラーのループ境界ピンポン

v16diag で再生継続が劣化した（underruns 増加、複製位置が
source slot 152 で停滞）。真因は filler の先行走査（96
スロット）がループ境界を跨ぎ、window タグが単一世代しか
表せないため、ラップした先行読込（source slot 23/24 世代）と
現在世代（slot 152 = window 24）が同じスロットを取り合って
交互に追い出し、フロンティアが飢餓していたこと。走査が
source index のラップを検出したらその tick の走査を打ち切る
よう変更した。v17diag で旧停滞点の通過、ループ境界の通過
（total_blocks 超え）、曲切替（フェード→次曲開始）、モード
切替時の再要求を確認した。

### 8.4 停止経路の調査結果

停止には2つの経路があることが実測で分かった。

- ゲーム／モジュール側の BGM 停止は stop 入口 `0x800342D4` を
  (a0=0x30, a1=0x80190000) の形で呼ぶ（起動〜ナビゲーションで
  数十回、NEW GAME 遷移でも発生し、再生中のアレンジを実際に
  止めた）。arrange 側はこの形を停止として扱う（v19 以降）。
- **サウンドテストの停止ボタンはこの入口を通らない**。フック
  呼出カウンタ（v21diag）が押下前後で不変だったこと、last
  issue も不変だったことで確定した。停止ボタンは native
  シーケンサを直接止める経路とみられ、アレンジ再生は止まら
  ない。**既知の制限として残す**（サウンドテスト内で止める
  には別曲の再生かモード切替で代替できる）。

なお調査中の診断事故として、v20diag で設けた呼出リング
（0x80250A80）が状態構造体（728 バイト、終端 0x80250AD8）の
内側に重なっており、実働中の状態を上書きしていた。リングは
廃止し、構造体終端の直後（0x80250AD8）のカウンタへ置き換えた。

### 8.5 追加で見つかったモード切替デッドロックと修正3

v19／v21diag の実走で、再生中にオプションで「ノーマル」へ
切り替えるとゲームが凍結する事象を確認した。真因は切替時の
再要求で、フェード完了後に arrange_tick から native の issue
関数を直接呼んでいたこと。同関数はドライバのコマンドキューが
空くまで待ちに入るが、キューを進めるのは当該 tick 自身の後段
処理であり、待ちが解けない（CPU がモジュールの待ちループを
当方スタック上で回り続ける状態を実測）。キューに空きがある
場合は偶然完了するため、常時再現ではなかった。

修正3：tick から native issue／stop を直接呼ばない形へ変更した。
- ノーマルへ切替：フェードで止めるところまでを tick で行い、
  native 再発行は deferred_issue_pair へ積む。
- アレンジへ切替：native 停止＋payload 開始を
  deferred_takeover_pair へ積む。
- 実際の native 呼出は次のフック（issue／stop）呼出の文脈で
  service_deferred() が先行処理する。フックが来ない間は保留に
  なり、原作の設定反映（次曲から）と同じ意味づけになる。
  切替が戻された場合は deferred を破棄する。

### 8.6 最終候補 v22 と実走確認の範囲

本番候補（診断除去、修正1〜3を含む）：
`private/candidates/stage3-v22-media/v22.chd`
SHA-256 `16297a4a2a1c5fd40b6cbe8aea6a3a23020ea9d30a7908dcdbf0f790c0fb040c`
（394,465,519 B、chdman verify 合格、track1 SHA-256
`15296d00deb419ccdc6e0a9bcebf7d2db012e2b79050a68960f9b3002b9e913c`、
resident blob 8,184 B）。v19 はモード切替デッドロックを含む
ため候補から外す。

確認できたこと（v22、DuckStation 実走）：
- 起動→タイトル→オプション表示（値ラベル「アレンジ／
  ノーマル」、ポップアップ）→サウンドテストで NO.1 の
  アレンジ再生開始（starts=1、playing=1、cd_errors=0）。
- 再生中のノーマル切替で凍結しないこと。フェード停止後に
  deferred が積まれ、次の BGM 指示で native 再発行されること
  （native_pair=0）。
- アレンジへ戻す切替で deferred takeover が積まれ、次の
  フックでアレンジ再生が再開すること（starts=2）。
- 持続再生 30 秒で copied／played が同量進行、underruns +0。

確認できたこと（v17diag／v21diag、同一コード経路）：
- 開始・継続・ループ境界通過・曲切替（フェード→次曲）。
- 本編：NEW GAME プロローグ進行、第1マップ到達、イベント中
  の pair 12（payload 27）開始、本編文脈で 30 秒安定再生。
- NEW GAME 遷移時の (0x30) 停止でアレンジが止まること。
- SE タブの SE 再生とアレンジ BGM の共存（状態異常なし）。
- ノーマル側の native 再生（モード切替後の再発行）。

できていないこと：
- サウンドテストの停止ボタンでアレンジが止まらない（§8.4、
  既知の制限）。
- 戦闘到達後の確認（戦闘 BGM／XA ボイスとの共存、戦闘
  スキップの未分離点）は未実施。敵フェイズへの BGM 切替の
  直接確認も未実施（経路は確認済みの issue 経路と同一）。
- マップ内システム設定画面での切替操作・表示の確認。
- 外部9曲のループ点の試聴確認（本人の受入段階）。
- 対象枠すべての再生確認（実施したのは pair 0／12／33 系と
  曲切替先の payload 23 等の一部）。

## 9. v22 のアレンジ再生異常の切り分けと修正（2026-12-31）

本人の実機報告：サウンドテストで「アレンジ」へ切り替えると
切り替わりはするが正常に再生されない。内訳は「ノイズ・
音割れ・すぐ止まる。ノイズというか異常音」で、最初の
2〜3 秒は正常に流れ、そこから崩れる。F 側 payload 曲でも
外部9曲側でも出る。§8.6 の当方確認はカウンタ基準
（underruns +0、cd_errors 0）までで、音・データそのものは
未検証だった。本節はデータそのものを対象にした切り分け。

### 9.1 payload 自体は正常（オフライン検証）

- RAS2 実レイアウトを F repo の `ras2_deinterleave` で確定：
  ヘッダセクタ（2048 B）の後にスロット対
  [L スロット 8192 B][R スロット 8192 B]。再生側
  （cd_start／fill_ring_slot）の前提と一致。
- payload 0（バーニング・ラヴ）を PS-ADPCM デコード：
  pitch=0x1000、RMS≈4410、クリップ 0 で音楽として成立。
  外部曲 e24／e23 も音楽波形（e24 はピーククリップ少量のみ）。

### 9.2 再生中データの突合（v22、セーブステート解析）

- カウンタは正常（mode=1、playing=1、starts=1、under=0、
  errs=0、pitch=0x1000、abs_copied／abs_played 前進）。
  ボイス 22/23 の実レジスタも設計どおり（開始 0xC000／
  0xD000＝リング 0x60000／0x68000、音量 0x2448）。
- リング L（0x60000）は正常：payload のソースブロックと
  連続一致し、flag 4 は position 0 のみ。
- **リング R（0x68000）が破損**：約 300 ブロックが payload
  と一致しない滑らかな s16 PCM 様データで、位置は連続した
  span をなし、2 つのステート間で span の大きさが変化した
  （589→110 ブロック）。RAM 0x70000–0x80000 は全面 PCM 様
  （0xFFFE 反復の近無音パターン）。ネイティブ再生中の
  ステートでは 0x50000–0x80000 は全域ゼロだった。
  → リング R だけが、掃引する別の書き手に継続的に
  上書きされていた。破損データ内のフラグバイトがボイスの
  終了／ループ挙動も乱すため、本人の「最初の 2〜3 秒は
  正常、そこから崩れてすぐ止まる」と整合する（先行読込分
  が尽きた後の補充区間から壊れる）。

### 9.3 真因：SPUCNT bit6 の誤用（リバーブ・マスター有効）

- SPUCNT の差分（決定的証拠）：アレンジ再生中 0xC0C5、
  ネイティブ再生中 0xC085。差は bit6（0x0040）だけ。
- `driver/arrange/arrange_spu.c` の `asp_irq_arm` が、IRQ 用
  と称して SPUCNT bit6 を立てていた（旧定義
  `SPUCNT_IRQ9 0x0040`）。bit6 は SPU の**リバーブ・
  マスター有効**ビットであり、IRQ 有効は bit7（0x0080）、
  IRQ フラグは SPUSTAT の bit6。ネイティブドライバが bit7
  を常時立てていたため IRQ リフィル自体は動作し、
  カウンタは正常に見えていた。
- bit6 を立てると、ネイティブドライバ設定済みのリバーブ
  （ディレイ作業領域は SPU RAM **0x68000 起点**、
  [0x68000, 0x80000)）が動き出し、リバーブ PCM がリング R
  と 0x70000 以降を継続的に上書きする。リング L
  （0x60000）はリバーブ領域の外なので無事だった。

### 9.4 修正（v23）

1. `driver/arrange/arrange_spu.c`：
   - `SPUCNT_IRQ9 0x0040` を廃し、経緯コメント付きで
     `SPUCNT_IRQ_ENABLE 0x0080`（bit7）を定義。
   - `asp_irq_arm`：IRQA 設定＋bit7 を立てる（bit6 には
     触れない）。
   - `asp_irq_ack`：bit7 を落として即戻すトグル（SPUCNT の
     ネット状態は不変、SPUSTAT の IRQ フラグはクリア）。
2. `tools/build_arrange_resident.py`：リング既定値を
   **L=0x50000、R=0x58000** へ変更（関数既定値と CLI 既定値
   の両方）。配置根拠：リバーブ領域は 0x68000 起点、VAB
   占有は全観測ステートで 0x48000 未満、空きは
   [0x48000, 0x68000)。万一リバーブが有効化されても
   リングが巻き込まれない配置にした。

修正候補 v23：`private/candidates/stage3-v23-media/v23.chd`
SHA-256 `8a0d149a7736e74ae348712e929254b9a1be20efe16c3695ce922ea03c9c52a0`
（394,465,527 B、chdman verify 合格、track1 SHA-256
`ba0be6dd67b5aa05694feeac05e713d161be1e5337dd2f8136eb5a062013d177`、
SLPS_005.50 は v22 と同一ハッシュ）。

### 9.5 v23 の実走確認（DuckStation、サウンドテスト No.1）

確認できたこと：
- アレンジ再生中の SPUCNT がネイティブ再生中と同値
  （bit6 クリア）。旧 v22 の 0xC0C5 にはならない。
- 新リング（0x50000／0x58000）は両チャンネルとも
  payload のソースブロックのみで連続一致：+12 秒時点で
  src 10241..10751 の連続 run、+37 秒時点でリング全域が
  src 28673..30718 の単一連続 run（len 2046）。非 payload
  ブロックは 2048 中 1〜2（フラグ／ゼロブロック）。
- 数分間の持続再生で starts=1、errs=0。under は 1
  （セーブステート取得を 3 回挟んだ走行での累積。
  原因の切り分けはしていない）。

できていないこと：
- 音そのものの採取・試聴は未達。ALSA file プラグイン
  経由の採取ファイルは全域無音だった（この環境では
  DuckStation の音声バックエンドが ALSA 既定デバイスを
  通っていないと見られる）。本人の実機での試聴確認が残る。
- [0x68000, 0x80000) には v23 でも 0xFFFE 反復の近無音
  パターンの緩やかな変化が残る。同セッションでネイティブ
  再生中にも同程度の変化を実測したため、アレンジ側の
  書き込みではない。v23 ではこの領域にライブバッファは
  なく、書き手の特定はしていない。
- 本人の DuckStation 設定（RAM 16MB 等）が前提どおりかは
  未回答のまま。ただし今回の真因は設定差では説明できない
  コード側の誤りであり、v22 は設定によらず壊れる。
- §8.6 の「できていないこと」（戦闘到達後の確認、
  敵フェイズ切替、マップ内システム設定での切替、全枠
  再生、外部9曲ループ点の試聴）は引き続き未実施。

## 10. v23 のアレンジ再生異常（同じ箇所の繰り返し）の切り分けと修正（2026-12-31）

### 10.1 症状と実測による切り分け

本人の実機報告（2026-12-31）：v23 は出始めは良い（v22 の
ノイズ崩壊は解消）が、数秒程度の区間を何度も繰り返し、
少し進んではまた繰り返して先へ進まない。

こちら側の DuckStation で v23 を再現し、GDB で状態構造体
（abs_played／abs_copied／irq_missed／フレームカウンタ
0x8005B85C）を 0.35 秒間隔で採取した（504 サンプル、
4334 フレーム、サウンドテスト No.1）：

- 補充イベントは 105 回、その全てが 40 tick ウォッチドッグ
  経由（irq_missed +105）。IRQ フラグ経由の補充は 0 回。
- abs_played の進行は 12.40 blocks/frame。公称消費は
  26.25 blocks/frame（44.1kHz、28 blocks/frame 相当の
  消費を tick 換算）で、供給は消費の約 47%。
- abs_copied − abs_played は全区間 2048（1 リング分）で
  一定、underruns は 0 のまま。既存カウンタでは異常が
  見えない形だった。

周期の読み：消費は 1 スロット（512 blocks、約 0.325 秒）
あたり約 19.5 tick、ウォッチドッグ補充は 1 スロット
あたり約 41 tick。リング内の各スロットは差し替えまでに
平均約 2.1 回再生され、リング全体が少しずつ入れ替わる。
聴感上は「数秒の区間を繰り返し、少し進んでまた繰り返す」
となり、本人の報告と一致する。§9.5 の v23 確認で
「+37 秒時点でリング全域が src 28673..30718」と記録した
のも、47% 供給なら 37 秒時点のフロンティアは約 30k で
あって不整合はなかった。フレームカウンタとの突合を
していなかったため見落とした。

候補機構の分離結果：
- IRQ リフィルが同じ区間を再供給：否定。補充自体が
  ウォッチドッグのみで、供給先は単調に前進していた。
- フィラーのフロンティア停滞／ウィンドウ再利用：否定。
  abs_copied は単調増加し、CD エラー 0、タグのフロンティア
  は前進し続けた。
- ループ点の誤認：否定。異常はイントロ区間（ループ到達前）
  から一様に発生。
- §8.3 のフィラーのループ境界ピンポン修正の影響：否定。
  同修正はウィンドウ走査の打ち切りであり、補充イベントの
  駆動源（IRQ／ウォッチドッグ）とは無関係だった。

### 10.2 真因

§9 の SPUCNT ビット割当が逆だった。SPUCNT bit6（0x0040）
が IRQ9 の有効化／アクノリッジであり、bit7（0x0080）は
リバーブマスター有効である。根拠は PSX-SPX のレジスタ
定義と、F repo の出荷実装（route_a_spu.c の
SPUCNT_IRQ9 0x0040、ack は bit6 のクリアのみ）の両方。
v23 は §9 の誤読に基づいて arm／ack を bit7 へ移したため、
IRQ9 は再生中ずっと無効のままで、フラグが立つことが
なく、全補充が半分の速度しかないウォッチドッグに落ちた。

なお §9.2 の「リバーブ作業領域がリング R を上書きした」
観測自体は残る：v24 の実走でも [0x68000, 0x80000) は
活動中（非ゼロ 3490/6144 ブロック）だった。ただし書き手が
bit6 に連動していたのではなく、ネイティブドライバが
bit7 を立てたまま使う領域であり、v22 の障害はリングを
その範囲内（0x68000）に置いた配置の問題だった、が
実測と整合する読みである。

### 10.3 修正内容

- driver/arrange/arrange_spu.c：SPUCNT_IRQ_ENABLE を
  0x0080 から 0x0040 へ戻し、誤読の経緯をコメントに記録。
  asp_irq_ack は F の ra_spu_irq_ack と同形（bit を落とす
  のみ。立て直しは次の arm が行う）に変更。bit7 には
  一切触れない。
- driver/arrange/arrange.c：補充イベント内の順序を F の
  実装に合わせた。ack → 次の次の境界へ arm → 補充転送。
  CPU 転送自体が IRQ アドレスを踏むため、書込み中
  スロット内に arm を置かない。
- driver/arrange/arrange.h：状態構造体の末尾に
  irq_hits（IRQ 経由の補充回数）を追加。既存フィールドの
  オフセットは不変。irq_missed との対で IRQ 経路の健全性
  を直接読めるようにした。
- リング配置（0x50000／0x58000、リバーブ作業領域の外）は
  v23 のまま維持。

### 10.4 実走確認（v24diag → v24 本番）

確認できたこと：
- v24diag（診断ビルド）：サウンドテスト No.1 を GDB で
  429 サンプル／3691 フレーム採取。補充 190 回の全てが
  IRQ 経由（irq_hits +190）、ウォッチドッグ 0 回。
  abs_played は 26.36 blocks/frame（公称 26.25）。
  ticks_since_irq の最大観測値は 19（1 スロット周期
  約 19.5 tick 以内）。lead は 2048 で一定、underruns 0、
  CD エラー 0。ウィンドウスライド開始（65536 blocks）
  通過を含む。
- v24diag のセーブステートでリング検査：両リングとも
  payload のソースブロックのみで連続（src 97792..99839
  のウィンドウ、異常ブロックは 4096 中 3 で補充
  フロンティア上のもの）。リバーブ領域は活動中だが
  リングは巻き込まれていない。
- v24（本番ビルド、診断なし）：無干渉で 200 秒再生後に
  カウンタを読んだ。累積 irq_hits=634、irq_missed=0、
  CD エラー 0。abs_played=324608（total 103577 を
  3 回 wrap 済み）。バースト区間の進行も
  26.20 blocks/frame。リング検査も同様に payload のみ
  連続（src 50169..52216 のウィンドウ）。
- 曲切替：サウンドテストで No.2 を ▶ 再生し starts=2、
  別 payload（total 110452）へ切替、進行 26.09
  blocks/frame、irq_missed 0 のまま。
- モード復帰：オプションでノーマルへ戻すと mode=0、
  playing=0 でアレンジが停止した。

できていないこと：
- 音そのものの採取・試聴はこちら側の環境では未達のまま
  （§9.5 と同じ制約）。最終的な聴感の受入は本人の実機
  確認が残る。
- ループ wrap ごとに underruns が 1 回ずつ増える
  （実測：wrap 回数と 1:1 対応、4 wrap で +4。lead が
  wrap ごとに約 350 blocks ずつ減る）。total_blocks
  （103577 = 202×512 + 153）がスロット境界に無く、
  fill_ring_slot の可用性判定がスロット開始位置の
  src スロットしか見ていないため、wrap を跨ぐ
  スロットとその直後で無音／遅延が出る、というのが
  コード読みでの機構である。フレーム単位の可用性判定と
  ループ先頭の先行読みが修正方針だが、本節の修正には
  含めていない（今回の症状とは別の欠陥として分離）。
- §8.6／§9.5 の残件（戦闘到達後の確認、敵フェイズ切替、
  マップ内システム設定での切替、全枠再生、外部9曲
  ループ点の試聴）は引き続き未実施。

修正候補 v24：`private/candidates/stage3-v24-media/v24.chd`
SHA-256 `e617ceacd5bd0633f833728912481761b3e944f8f9a2c2a528f2ce11908b672a`
（394,465,523 B、chdman verify 合格、track1 SHA-256
`922bef3b26e61cdfc306c6698dd3760908c0f9e8ba9cb9319826b31dd27cbf6b`、
SLPS_005.50 は v23 と同一ハッシュ）。
診断候補 v24diag：`private/candidates/stage3-v24diag-media/v24diag.chd`
SHA-256 `853cc7a7555972228b42138b24031f9e575cf14241583e11d533d28b154f73c4`
（394,466,115 B、chdman verify 合格）。

## 11. 旧候補 CHD の整理（2026-12-31）

本人の指示により、現行候補 v24 に supersede された旧候補・
診断用・ゲート／PoC 用の媒体 CHD を削除した。削除前に
全件の SHA-256 を実測し、docs 内に記録が無かったものは
本節に記録してから削除した。残したもの：現行候補 v24 の
CHD、作業中の v25set／v25wide（検証用に使用中）、原本の
ゲームイメージ（game-images/、『新』本編）、F 側素材
（agent-work/stage3/audio/ROUTE_A_ALL62_TRIAL69.chd）、
参照用ゲームイメージ（agent-work/gate/work/fjp、srw3）。
各媒体フォルダの track1.bin／track2.bin／MEDIA.json 等、
CHD 以外の成果物は残している。

削除した CHD（41 件、合計 18845649740 B）：

| ファイル | サイズ (B) | SHA-256 |
|---|---:|---|
| `agent-work/gate/work/SRW_NEW_INTEGRATED_v013_TEST.chd` | 297814031 | `ce2360a998c4ed0ed0cee278b6b7498bf68411d4371da741864180163a535591` |
| `agent-work/poc/base.chd` | 297789900 | `64313b4d9f86ad9f42c6ca45ad64104dd070197172f61649eefd63e0e5644436` |
| `agent-work/poc/ext.chd` | 297807710 | `6673299d299096dd2f71956fb226805bfc6f3d152aa92db344523db1544ca1e5` |
| `agent-work/poc/nocache.chd` | 297789886 | `6bc20d0e8b493a4355e3fcd586ff2e8a21dcc4c230762eb89cf766ff4953e4d3` |
| `agent-work/poc/nocache2.chd` | 676842624 | `3f7008e742eb1b3086b75a21fce50388f7dcfbde8c1dfafc12fba0666f9b3d43` |
| `agent-work/poc/upper8.chd` | 297789901 | `cb46d385cc429eeffefda87e9b4ae449755433534d499b11f6ca3523fddd8c28` |
| `private/candidates/gate-b-nomusic-media/gate.chd` | 297789900 | `64313b4d9f86ad9f42c6ca45ad64104dd070197172f61649eefd63e0e5644436` |
| `private/candidates/gate-control-media/control.chd` | 297816300 | `cc3db1fbe426e88a22484d2ba57400cc039999abd1a884ba00f6e5ab2784799f` |
| `private/candidates/original-base-nocache2-media/nocache2.chd` | 676842624 | `3f7008e742eb1b3086b75a21fce50388f7dcfbde8c1dfafc12fba0666f9b3d43` |
| `private/candidates/stage3-hiss2-media/hiss2.chd` | 811776384 | `df8a0644f4e398a268204940f60fc54eb28387f6fc71aad6a6c445a3dde07108` |
| `private/candidates/stage3-hiss4-media/hiss4.chd` | 811776384 | `b8f1fa0b76a78be02bff0758772222084baac2eb9a60b4df6e6075147f92a354` |
| `private/candidates/stage3-hiss5-media/hiss5.chd` | 811776384 | `01c94d9693e6ec7216a5c025c9eb86f94967f765177847a0ca9cb813893c89df` |
| `private/candidates/stage3-hissue-media/hissue.chd` | 811776384 | `789a8d2a8de79151d7b03b7cf39869c6eaf0e5e2fd8291e72d072d69316156e2` |
| `private/candidates/stage3-hpass-media/hpass.chd` | 811776384 | `81440d958a92b1c38946e311ada13bceeddbe80add9c2f1596bf774c6bdceceb` |
| `private/candidates/stage3-n1-media/n1.chd` | 676842624 | `0539c9b49dcdd12e91f708a8e629a76f46fd081ce234b6c2b346ad43ce6e97d5` |
| `private/candidates/stage3-n2-media/n2.chd` | 811776384 | `0ac7401f7338488fcba3b4ddcd991f19cf2025ae313784f6a4cf49e4979c877e` |
| `private/candidates/stage3-v1-media/SRW_NEW_ARRANGE_v001_TEST.chd` | 394212155 | `b5078d30b69876652962ee8fdb5d750001175bfd18fc0895c197ab34efc00326` |
| `private/candidates/stage3-v2-media/v2.chd` | 394212217 | `6258c3cf0cb8286ec7ce29fb12752aba2f69e013a5f13ed2cf40190b8c2516a6` |
| `private/candidates/stage3-v3-media/v3.chd` | 394212218 | `cd7476d551e9cf16e68af9a420b4a8ad7d82eb0edf65302014ce57954def28b3` |
| `private/candidates/stage3-v4-media/v4.chd` | 394212186 | `f80a8b3dee3e6adfc6b020665d8c7eff329944ee1dd2691db3f9dbfe42544ae2` |
| `private/candidates/stage3-v5-media/v5.chd` | 394212220 | `d102bcb93821a99578301b542bb80cd60eed9d73117d0327b57b0e0d981fe484` |
| `private/candidates/stage3-v6-media/v6.chd` | 394212241 | `5797874c23640c475962e29714d66f82aec463d828e9e20c1e6147ed508ebc19` |
| `private/candidates/stage3-v7-media/v7.chd` | 394212238 | `1fe0d1b44adae410a6180b94cbd5774941cd1ce1b510d3cd96b2c69fe5f3d9c2` |
| `private/candidates/stage3-v8-media/v8.chd` | 394465235 | `90e1647c79483e9abf7991661ab627a82d7fa730ff8cea23ab195b35b0ee2b76` |
| `private/candidates/stage3-v9-media/v9.chd` | 394465221 | `d0d0c860679011048d853c3d64cc3b463203f4517e5e8b14a15ff6c005f4a976` |
| `private/candidates/stage3-v10-media/v10.chd` | 394465274 | `d5cd3f48fd54816a0a6c674204ee26f7822c12c1b92e76986c84643ac9980506` |
| `private/candidates/stage3-v11diag-media/v11diag.chd` | 394465399 | `e635635368d608cd43af05132861e9879974305f0cc33d9914f8400a766c56db` |
| `private/candidates/stage3-v11diag-media.prev/v11diag.chd` | 394465406 | `9f313c0d43960a844ef647adc08b262e11a586c09a3efc853841f11c2b7a0ee3` |
| `private/candidates/stage3-v12diag-media/v12diag.chd` | 394465402 | `aa0af99633c4571c4ad673e6f79e1da23c25ec8882a27655547a50ff2684ab3e` |
| `private/candidates/stage3-v13diag-media/v13diag.chd` | 394465453 | `8591f978cc662fcd55cb2fa0a61efd5e0381ed75a7f2aaac36fabb18a7182a4b` |
| `private/candidates/stage3-v14diag-media/v14diag.chd` | 394465657 | `b48f2c5013782c74b708e9864dde66f75408116832b9baf24195a9a78df7700a` |
| `private/candidates/stage3-v15diag-media/v15diag.chd` | 394465713 | `4401bd330cbccfa1290af9b5e075774277e2166d1a5272dd8c62681acc397944` |
| `private/candidates/stage3-v16diag-media/v16diag.chd` | 394465766 | `8726f81c1bc27245b511a66bad4a075d49cce3388b4018a563061bcb2bc99247` |
| `private/candidates/stage3-v17diag-media/v17diag.chd` | 394465780 | `1d7dcdd01a9efc12bbe0e893555530a248972189a85f1520b7de1de2fb0adf05` |
| `private/candidates/stage3-v18diag-media/v18diag.chd` | 394465833 | `7970f9010398a50f31c8886a5107acd2c7e9fa8718665d3ef3361b6318bf92d2` |
| `private/candidates/stage3-v19-media/v19.chd` | 394465359 | `ded8e7aa2b7eb10135ec128a86331109ade60fefb0b2ba9068b1ac29ff601ad9` |
| `private/candidates/stage3-v20diag-media/v20diag.chd` | 394465912 | `349f7b947e4d3ad40efd986b5705e806041a51c811eaadcf56eef667d056b73b` |
| `private/candidates/stage3-v21diag-media/v21diag.chd` | 394465890 | `774881553d98839327948ea3b730ae49764efebdf91e5a397062a354707650b0` |
| `private/candidates/stage3-v22-media/v22.chd` | 394465519 | `16297a4a2a1c5fd40b6cbe8aea6a3a23020ea9d30a7908dcdbf0f790c0fb040c` |
| `private/candidates/stage3-v23-media/v23.chd` | 394465527 | `8a0d149a7736e74ae348712e929254b9a1be20efe16c3695ce922ea03c9c52a0` |
| `private/candidates/stage3-v24diag-media/v24diag.chd` | 394466115 | `853cc7a7555972228b42138b24031f9e575cf14241583e11d533d28b154f73c4` |
