> **履歴資料**：本書は作業過程の記録であり、現在の状態を示すものではない。現行状態は [README](../README.md) と [文書索引](INDEX.md) を参照。

# BGMアレンジ切替：第1段（静的作業）4件の結果

2026-12-30。改訂後計画（[BGM_ARRANGE_PLAN](BGM_ARRANGE_PLAN.md)）の第1段（静的作業）のうち、Track 2の確認、v015全体RAMマップ作成、2曲原曲戻しのビルド可否、F側9曲の個別実尺の再検算を実施した結果。各件とも「確認できたこと／できていないこと」を分けて書く。推測で埋めた項目はない。

## 1. Track 2の確認

### 確認できたこと

- **内容は全域ゼロの無音ダミーである。** 『新』原本CHDの Track 2（AUDIO 13,650 frame、32,104,800 B）は pregap 150 frame を含め全バイト 0x00（SHA-256 `2fbf5a94ffc8b475741529c4a95d580c937ca37db31db227e0d6c7a917a1e95f`）。構成は pregap 150 frame＋実音声 13,500 frame（180秒）。cue 上は INDEX 00＝61:25:45（frame 276,420）、INDEX 01＝61:27:45（frame 276,570）。
- **ISO登録は NULL.DA である。** `NULL.DA;1` が LBA 276,570（＝Track 2 の INDEX 01 位置）、長さ 27,648,000 B（＝13,500×2048）で root directory に登録されている。
- **ゲーム側の参照形跡は静的範囲で見つからなかった。** BOOT 内のファイル名表（CdSearchFile 対象の一覧）に NULL.DA は含まれない。BOOT 内に "NULL.DA" 文字列はなく、LBA 276570（0x438BA）の定数も、MSF（61:27:45）の BCD／バイナリ定数もない。Track 1 全域の raw 走査でも "NULL.DA" の出現は root directory の sector 22 のみである。
- 既存記録との整合：Track 2 は本編と Special Disc で全バイト一致（[ORIGINAL_BASELINE](ORIGINAL_BASELINE.md)）。v015 配布媒体でも Track 2 はバイト一致で保持されている（`INTEGRATED_V015_DELIVERY.json` の track2.bin SHA-256 が上記のゼロダミーのハッシュと一致）。
- **F方式の媒体組立への含意**：内容が全ゼロであるため、挿入分だけ後退させても内容の保持は自明である。残る前提は「固定位置参照が無いこと」で、BOOT 内にその形跡は見つかっていない。なお現行の `tools/new_bgm_media.py` の root 書換対象は音楽3ファイルのみで、Track 1 拡張時に必要になる NULL.DA の LBA 更新は未対応である（第3段の媒体計画で扱う事項）。

### できていないこと

- TOC のトラック番号指定による CD-DA 再生呼出しの完全な不存在は、文字列・定数検索だけでは証明できない。確定には CD 制御呼出箇所の逆アセンブルか、DuckStation 観測（CD コマンドログ）が要る。ただし内容が無音のため、仮に再生されていたとしても可聴の機能はない。

## 2. v015全体RAMマップ

repo 内の契約・tools・受入文書から集約した配置（KSEG0 アドレス）。

| 範囲 | 用途 |
|---|---|
| 0x80000000..0x80200000 | PS1 主 RAM 2MiB。BOOT load 0x80030000、stack 0x801FFFF0、loader staging 0x801E0000／0x801E8000（過渡） |
| 0x80200000..0x80210000 | resident core（v007 legacy core＋パッチ、64KiB、resident loader が配置） |
| 0x80210000..0x80220000 | legacy metadata／state（skip component の state 群：adapter 0x80211000、controller 0x80211100、gpu 0x80211200、lease 0x80211400、asset 0x80211800、task 0x80211900、postdecode 0x80211A00、master 0x80211B00、seal 0x80211C00、sequence 0x80211D00、transaction 0x80211E00、snapshot 0x80212000、refresh 0x80212080、plan 0x80212100、scripts 0x80212200、actors 0x80212400、join_token 0x80212700、join_resources 0x80212800） |
| 0x80213000..0x80218000 | packed 素材領域 |
| 0x80218000..0x80222878 | decoded 素材 cache（43,136 B） |
| 0x80223000.. | 表示 lease pool（ADDR pool） |
| 0x80229000.. | backup |
| 0x80231000／0x80232000..0x8023D000 | asset cache state／pristine copy。legacy layout END＝0x8023D000 |
| 0x8023D000..0x80241000 | 音楽拡張コード（music_cache_extension、容量 0x4000） |
| 0x80241000..0x80250000 | **v015 契約上は未割当て**（BOM raw cache のテストが 0x80241000／0x80242000 を使用したが不採用。skip_result_plan の 0x80240000 はテスト／リンク位置で「公開された RAM 所有ではない」と明記） |
| 0x80250000..0x80250C60 | 音楽 raw cache metadata（scatter metadata 範囲） |
| 0x80250C60..0x80251000 | 未割当て |
| 0x80251000..0x80251230 | early input extension state（STATE 0x80251000／OWNER 0x80251100／INSTALLED 0x80251220／END 0x80251230） |
| 0x80251230..0x80260000 | 未割当て |
| 0x80260000..0x80280000 | f-style 拡張（prepared confirmation＋asset init＋tasks＋initializer、MAX_SIZE 0x20000） |
| 0x80280000..0x80290000 | STATE（初期化時にゼロクリアされる可変 state、f_style_scatter.STATE） |
| 0x80290000..0x80300000 | 未割当て |
| 0x80300000..0x80800000 | 音楽 raw cache payload pool（5MiB、64 スロット×48B レコード、META_BYTES 3,104） |
| 0x80800000..0x81000000 | v015 では未使用（16MB 前提での候補領域。F に実績なし、DMA 未確認） |

参考値：v013 の NEWCORE.BIN は 81,920 B。v015 delivery の aux_length は 104,448 B（内訳の確定は未実施）。

### アレンジ側の置き場候補（このマップの上での検討）

改訂計画の前提（F 配置は pool 0x80300000..0x80800000 と metadata 0x80250000 起点に衝突するため流用不可）は、このマップで裏付けられた。そのうえで候補は次の3つである。

1. **上位 8MiB（0x80800000..0x81000000）への分離**：v015 の所有と一切重ならない。コード＋1曲全量キャッシュ（最大 payload は FLYING IN THE SKY の 5,007,360 B）が収まる。ただし F に使用実績がなく、DuckStation 16MB 前提での DMA 動作は未確認であり、採用時は第2段 PoC での DMA 確認が前提になる（Neon の第一案と同じ結論）。
2. **8MiB 内の未割当て帯（コード・表の置き場として）**：0x80241000..0x80250000（61,440 B）、0x80251230..0x80260000（約 61,000 B）、0x80290000..0x80300000（458,752 B）の合計約 570KiB。F の resident 規模（数十 KiB 級）なら収まるが、1曲全量キャッシュ（最大約 5.0MB）は入らないため、キャッシュ置き場は候補1か候補3と組み合わせる必要がある。
3. **音楽 raw cache pool の転用（0x80300000..0x80800000、5MiB）**：最大 payload 5,007,360 B ≤ 5,242,880 B で収まる（余り 235,520 B）。ただし pool は native raw cache の契約（no-zero 範囲、scatter manifest）に属し、転用には契約変更とモード切替時の無効化管理が要る（Neon 2-(3) の複雑さの指摘どおり）。native BGM とアレンジ再生はモード上排他だが、metadata（0x80250000）の整合は別途保つ必要がある。

### できていないこと

- v015 delivery の aux_length 104,448 B の内部内訳（core／音楽拡張／f-style 拡張の配分）は、delivery 記録だけでは確定できていない。
- 「未割当て」とした帯について、ゲーム本体や v015 ランタイムが実行時に書かないことの動的確認はしていない（契約上の所有が無いことの確認まで）。上位 8MiB の DMA 可否も同様に第2段 PoC の範囲である。
- SPU RAM 側の割当て（F の 64KiB リングと『新』native VAB の SPU 使用との関係）はこのマップの範囲外で、未確認のまま残る。

## 3. 2曲原曲戻しのビルド可否

### 前提として確認できたこと（制約）

- **v015 統合ビルドの私有入力が本環境に無い。** repo 内に `private/` ディレクトリ自体が存在せず、v013 raw track1（TRACK1_SHA `912e434b…`、650MB 級ファイルはファイルシステム全体に存在しない）、展開済み MAP（SHA `32efe625…`）、F EFFECT.BIN（EFFECT_SHA `251e15bc…`）のいずれも未発見である。SRW3 のソースアーカイブ（F_BGM.BIN）も無いため `bgm_replacement.build()` の全実行も不可（PrivateIntegration テストは SkipTest になる）。

### 確認できたこと（音楽層の戻しチェーンは実測で通過）

作業スクリプト `agent-work/stage1/revert_build_test.py`、BOOT 抽出物 `agent-work/stage1/boot.bin`（原本 BOOT とハッシュ一致）で実施した。

- MEM8 ベース boot（byte 0x22F0＝8）の SHA が `MEM8_SHA`（`8dc72f4c…`）と一致。
- identity な2表パッチ（old_hex＝new_hex＝原曲テーブル）で `bgm_target_contract.build/validate` を通過。
- 原曲アーカイブ：SEQ 767,507 B（compact 別形は 751,948 B）、VAB 7,950,576 B。
- `music_media_profile.build`（原曲 extents LBA 1046／1421）で catalog 94 行／94 unique（原曲は非 compact のため offset が異なり unique が 94 になる。v013 の 93 は alias 由来）、revision 429492354、identity `19998882…`。
- `music_cache_extension.generate` が成功（extension 使用 8,880 B、格納 10,240 B、image SHA `4ba98806…`、scatter schema `new-music-scatter-proposal-v1`、span 非重複は generate 内で強制）。
- native getter 検証：原作 BOOT の getter コードで全 94 タプル（47×2）が正確な (file_id, offset, length) を返し、load hazard なし。**94/94 通過**。
- repo 単体テスト：音楽関係 11 モジュールで **42 tests OK（16 skipped＝私有入力不在）**、追加で test_music_loader_integration／test_f_style_scatter／test_resident_scatter_contract が **11 tests OK（2 skipped）**。
- **構造上の発見**：`tools/new_bgm_media.py` は置換後の音楽に固定されている（LAYOUT＝731,523／8,008,768 B、OUTPUT_SHA、TABLE_SHA をピン留め）。原曲戻しはそのままではこのモジュールを通せない。ただし原曲レイアウト復元（形A：原曲 SEQ/VAB を原位置・原テーブルに戻す）では、配置変更プラン自体が不要になる。

### できていないこと

- `music_cache_extension.contract()` の全検証（展開済み MAP が必要）、統合ビルド全体（`build_f_style_candidate`：v013 track1＋MAP＋EFFECT が必要）、実媒体生成と検証ゲート全体の通過確認は、私有入力が本環境に揃うまで実施できない。
- したがって本件の結論は「音楽層の生成・検証は実測で通過、統合ビルドは入力不在のため本環境では実施不可」である。試用媒体の生成・配布・受入判定は本件の対象外。

## 4. F側9曲の個別実尺の再検算

対象は [PHASE_C_PREP](BGM_ARRANGE_PHASE_C_PREP.md) で「合算値として確定、個別値は未取得」とした9曲。方法は Phase C 準備と同じ引き方（タイトル→完結編 ST 番号→ps_archive→route-a 実尺）で、今回は各曲の ST 番号の典拠を取り直した。

### 同定の典拠

- 完結編 ST 番号はスパロボ Wiki「オプション/F完結編」の全曲一覧による。同 Wiki の番号付けは、Phase C で個別値が確定済みの14曲すべてのアンカー（ST1 時を越えて、ST2 作戦立てる？、ST26 バーニング・ラヴ、ST43 出撃準備する？、ST44〜52 のマップ曲群、ST55 サブタイトル、ST57 死んだ？）で manifest 側と一致することを確認した。
- 各曲の ps_archive は `final-soundtest-titles-20261103.json`（完結編）と `soundtest-title-correspondence-20261101.json`（無印）の両方から引き、**9曲すべてで archive 番号とタイトル文字コード列 SHA-256 が両 manifest 間で一致**した。
- 実尺・格納 byte は `route-a-song-durations-20261212.json`（完結編 routes_62）と `route-a-f-song-durations-20261220.json`（F routes_56）の両方に存在し、**9曲すべてで両者の値が一致**した。
- 方法自体の検証として、Phase C の14曲表を同じ引き方で再計算すると合計 **38,721,536 B** となり、Phase C の表の合計と完全一致した。

### 9曲の個別値

| 曲 | 完結編ST | ps_archive | ss_record | ループ | イントロ（秒） | ループ（秒） | 合計（秒） | 格納（B、44.1kHz） |
|---|---|---|---|---|---|---|---|---|
| ゲッターロボ！ | 17 | 17 | 17 | あり | 10.8667 | 55.1381 | 66.0048 | 3,328,000 |
| JUST COMMUNICATION | 13 | 9 | 9 | あり | 3.5731 | 78.6078 | 82.1809 | 4,143,104 |
| FLYING IN THE SKY | 8 | 6 | 6 | あり | 19.9236 | 79.3928 | 99.3164 | 5,007,360 |
| 燃え上がれ闘志 | 16 | 7 | 7 | あり | 15.7085 | 52.9214 | 68.6299 | 3,459,072 |
| 明鏡止水 | 15 | 8 | 8 | あり | 0.5354 | 59.9567 | 60.4920 | 3,049,472 |
| マジンガーZ | 18 | 14 | 14 | あり | 0.6436 | 49.1531 | 49.7967 | 2,510,848 |
| νガンダム | 12 | 3 | 3 | あり | 10.1192 | 64.1057 | 74.2249 | 3,741,696 |
| 時を越えて | 1 | 45 | 49 | あり | 0.6574 | 94.6593 | 95.3167 | 4,804,608 |
| コンティニュー？ | 4 | 53 | 57 | あり | 5.7075 | 21.5267 | 27.2342 | 1,374,208 |
| **合計** | | | | | | | **623.1965** | **31,418,368** |

注記：

- νガンダムは final manifest で title_equal=False（PS 版タイトル「νガンダム」に対し SS 版レコード名は「メインテーマ」）。route は archive 3＝SS record 3 の実出力であり、対応表の指定（音源は SS 版実出力）と一致する。
- 「コンティニュー？」が F 側の実際のタイトルである（完結編 ST4、archive 53）。本人の指定表記は「コンティニュー」。

### 結論：合算値とは一致しない

- 9曲の個別値の合計は **31,418,368 B** であり、Phase C 準備の間接算出 **21,114,880 B とは一致しない（差分 +10,303,488 B）**。
- したがって F 完結編側23曲の合計は **70,139,904 B** が正しく、従来の 59,836,416 B は誤りである。
- 第1段階の合算（21曲で実尺 1,147.8 秒／57,870,336 B）自体が、同じ manifests の個別値による合算（21曲で 1,352.2466 秒／68,173,824 B）と食い違う。第1段階の曲別ワークシートは repo に残っておらず（残っているのは合計値のみ）、**旧合算の誤りの内訳は復元できない**。単純な仮説は除外済みである：サンプリングレート列の取り違え（22050 列では 15,716,352 B、32000 列では 22,802,432 B でいずれも 21,114,880 B にならない）、ループ部分のみの合算（約 28.0MB）、9曲の部分集合の脱落（差分に一致する部分集合は存在しない）。
- 容量見通しへの影響：F 側が +10,303,488 B 増えるため、全体見通しは約 94〜135MB から **約 104〜143MB（＋未同定5組分 0〜約18MB）** へ移る。計画書の容量節と未確認一覧はこの結果で更新した。
