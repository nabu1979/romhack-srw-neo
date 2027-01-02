# SPDX-License-Identifier: MIT
"""Stage-3 integrated candidate: original-music base with the
raw-cache layer removed (arrange_music_stub) plus the arrange
streaming resident, the Normal/Arrange label swap and the
stereo-fixed patch, integrated into the F-style extension.

This is f_style_integration.generate with four deltas:
  1. the music module is arrange_music_stub (no cache, no reader
     hooks on MUSIC_SITES);
  2. the arrange resident blob is built (build_arrange_resident)
     and appended after the tasks components, and its init is
     passed as the initializer's display_init slot;
  3. BOOT patches are added: issue/stop/driver-init hooks for
     the arrange resident, the two sound-option label words, and
     the two native sound setters' first words, redirected to
     resident veneers that latch the applied setting (when the
     caller is a sound-setting apply path) and perform the
     setter body with the mono write value fixed to 0 (the
     stereo-fixed output).  Every patch's before-word is
     verified against the target BOOT bytes at build time;
  4. the report records the arrange placement and the tick-hook
     status (the periodic tick site is a separate runtime
     determination; without it the resident is built with the
     no-op tick stub and cannot sustain playback).
"""
import struct
from pathlib import Path
from resident_loader import Asm, need
import f_style_integration as base_integration

# BOOT patch sites (addresses in the target BOOT image).
ISSUE_ADDR = 0x80034170
STOP_ADDR = 0x800342D4
DRIVER_INIT_ADDR = 0x80033F4C
STEREO_SETTER_ADDR = 0x800432CC
# v33 hook sites: the sound manager's two apply functions (the
# event interpreter's direct BGM path applies through them) and
# the command-queue drain (every queued stop, the sound test's
# stop button included, is retired there).  Before-words are
# the functions' first instructions, verified at build time.
APPLY_B_ADDR = 0x80034B80
APPLY_B_BEFORE = 0x27BDFFE8  # addiu $sp, $sp, -0x18
APPLY_A_ADDR = 0x80034C2C
APPLY_A_BEFORE = 0x27BDFFE0  # addiu $sp, $sp, -0x20
DRAIN_ADDR = 0x800345F0
DRAIN_BEFORE = 0x8F835B68    # lw $v1, 0x5b68($gp)
# v34 hook site: the sound manager's by-id finalise snd_dfc
# (the direct path's diversion point; see arrange_on_dfc in
# driver/arrange/arrange.c).  Its before-word is the function's
# first instruction, verified at build time.
DFC_ADDR = 0x80034DFC
DFC_BEFORE = 0x27BDFFE8      # addiu $sp, $sp, -0x18
# v37 hook sites: rec_stop (0x8003552C) and set_vol (0x80035854).
# 2-word patches: entry+0 = j hook, entry+4 = addiu $sp, $sp, -0x18.
REC_STOP_ADDR = 0x8003552C
REC_STOP_BEFORE = 0x27BDFFE8      # addiu $sp, $sp, -0x18
REC_STOP_NEXT_ADDR = 0x80035530
REC_STOP_NEXT_BEFORE = 0xAFB00010 # sw $s0, 0x10($sp)
SEQ_KEYON_ADDR = 0x80048028
SEQ_KEYON_BEFORE = 0x27BDFEC0      # addiu $sp, $sp, -320
SEQ_KEYON_NEXT_ADDR = 0x8004802C
SEQ_KEYON_NEXT_BEFORE = 0x00801821 # move $v1, $a0
# v39 hook sites: XA voice playback entry points (2-way CD mutex).
XA_A_ADDR = 0x80033524
XA_A_BEFORE = 0x27BDFFE0          # addiu $sp, $sp, -0x20
XA_B_ADDR = 0x8003359C
XA_B_BEFORE = 0x27BDFFE0          # addiu $sp, $sp, -0x20
# v39g hook site: native cd_prepare (0x80032C0C) 2-way CD mutex (1-word patch;
# 0x80032C10 addiu $sp, $sp, -296 runs in the delay slot).
CD_PREPARE_ADDR = 0x80032C0C
CD_PREPARE_BEFORE = 0x8C42E2D0    # lw $v0, -7472($v0)
# The event interpreter's subcommand table entry for sub 0x0D
# (the "wait for the driver" command): redirected to a resident
# stub that reports completion while a diverted direct-path
# pair's arrange start is in flight (the native status it polls
# can never become non-zero for a suppressed pair, which
# deadlocked the script against the tick-driven start machine).
SUB0D_TABLE_ADDR = 0x800F7D60
SUB0D_TABLE_BEFORE = 0x800C0BD0
# Same table, entry 0x08 (the direct BGM play handler): v33
# redirected it to a resident stub that faked the phase
# machine's completion code, because the diverted applies
# never created the block-table entries the handler keys on.
# v34 diverts at the finalise instead and the applies run
# natively, so the entry stays at its native handler and is
# no longer patched.
SUB08_TABLE_ADDR = 0x800F7D4C
SUB08_TABLE_BEFORE = 0x800C068C
# The two native sound setters themselves.  Their first words
# are replaced with jumps to resident veneers that latch the
# applied value when the caller is one of the game's
# sound-setting apply paths (identified by $ra: the
# title/options apply function and the two map overlays) and
# otherwise perform the setter body -- the mono setter with its
# write value fixed to 0, which is also the stereo-fixed patch
# (it used to be a one-word edit of STEREO_SETTER_ADDR; the
# veneer subsumes it).  See driver/arrange/arrange_entry.S.
MONO_SETTER_ADDR = 0x800432CC
MONO_SETTER_BEFORE = 0x34020001  # ori $v0, $zero, 1
STEREO_SETTER_ENTRY = 0x800432E0
STEREO_SETTER_ENTRY_BEFORE = 0x3C018008  # lui $at, 0x8008
LABEL_MONO_ADDR = 0x800B6504 + 40    # record ID 0x2501 (mono slot)
LABEL_STEREO_ADDR = 0x800B655C + 40  # record ID 0x2502 (stereo slot)
DISPLACED_LW = 0x8F825B68            # lw $v0, 0x5b68($gp)
JAL_DRIVER_INIT_OLD = 0x0C000000 | ((0x800432E0 >> 2) & 0x3FFFFFF)
LABEL_MONO_BEFORE = 0xDAD8BDD1
LABEL_STEREO_BEFORE = 0x99DBB5A8
# Glyph codes verified live on the v5 candidate (popup probes):
# 0xDF is ン (the earlier JIS-order derivation put ン at 0xE2, but
# 0xE2 renders the iteration mark), and 0x11 is the long-vowel mark
# ー (found in the name/weapon tables, e.g. ビーム = C2 11 CF, and
# confirmed rendering as a horizontal bar in the popup).
LABEL_ARRANGE_AFTER = 0xA7DFDB91     # bytes 91 DB DF A7 (アレンジ)
LABEL_NORMAL_AFTER = 0xDACD11BD      # bytes BD 11 CD DA (ノーマル)
# The two-choice popup reads its item texts from plain 0xFF-
# terminated string tables, not from the label records: one table
# at 0x80074D37 (title options) and an identical duplicate at
# 0x800A1C23.  Each entry is 4 glyph bytes + 0xFF.  The mono entry
# starts mid-word, so it is patched as two overlapping aligned
# words that preserve the neighbouring bytes; the stereo entry is
# word-aligned.  (addr, before, after) per word:
POPUP_PATCHES = [
    (0x80074D34, 0xD1FFFF00, 0x91FFFF00),
    (0x80074D38, 0xFFDAD8BD, 0xFFA7DFDB),
    (0x80074D3C, LABEL_STEREO_BEFORE, LABEL_NORMAL_AFTER),
    (0x800A1C20, 0xD1FFCFF3, 0x91FFCFF3),
    (0x800A1C24, 0xFFDAD8BD, 0xFFA7DFDB),
    (0x800A1C28, LABEL_STEREO_BEFORE, LABEL_NORMAL_AFTER),
]


def _jal(target):
    return 0x0C000000 | ((target >> 2) & 0x3FFFFFF)


def _j(target):
    # Entry hooks are patched with a plain jump, not jal: a jal
    # would overwrite the caller's $ra with entry+4, and its delay
    # slot executes the original entry+4 word (for issue/stop the
    # prologue's stack adjustment).  The veneers in
    # driver/arrange/arrange_entry.S are written for this scheme.
    return 0x08000000 | ((target >> 2) & 0x3FFFFFF)


def _boot_word(target_bytes, address):
    off = address - 0x80030000 + 2048
    need(0 <= off <= len(target_bytes) - 4, 'BOOT patch site in range')
    return struct.unpack_from('<I', target_bytes, off)[0]


def generate_stage3(original, target, map_bytes, music_profile,
                    target_profile, f_assets, *, zig, audio_dir,
                    arrange_work, tick=None, arrange_diag=False):
    import arrange_music_stub as music
    import music_cache_extension as music_full  # old_patches only
    import f_style_scatter as scatter
    import f_style_asset_init as assets_init
    import f_style_tasks as tasks
    import skip_component_layout as layout
    import skip_full_resident as legacy_module
    import map_asset_preflight as assets
    import mapped_final_prompt_adapter as adapter
    import map_postdecode_hook as post
    import resident_loader as loader
    import build_arrange_resident as arrange_build
    need(loader.sha(original) == loader.ORIGINAL_SHA and
         loader.sha(map_bytes) == legacy_module.MAP_SHA,
         'authenticated original inputs')
    need(music.END == scatter.MUSIC_METADATA_END,
         'fixed adopted music metadata ownership')
    baseline, meta = music.generate(
        music_profile['catalog'],
        {int(k): v for k, v in music_profile['directory_words'].items()},
        music_profile['revision'])
    need(meta['reader_entry'] is None, 'stub has no reader entry')
    core = baseline[:65536]
    legacy = meta['legacy_layout']
    c = legacy['components']
    prepared, pm = base_integration.prepared_components(core, legacy,
                                                        scatter.BASE)
    need(len(prepared) <= 0x4000, 'input code reservation')
    extension = bytearray(prepared.ljust(0x4000, b'\0'))
    groups = {}
    cursor = layout.ADDR['decoded']
    for index, offset, packed, size, crc in assets.GROUPS:
        groups[index] = cursor
        cursor += size
    code, aa = assets_init.generate(scatter.BASE + len(extension),
                                    groups, f_assets)
    extension.extend(code)
    extension.extend(bytes((-len(extension)) % 16))
    code, tm = tasks.integrated_components(
        scatter.BASE + len(extension), core, legacy,
        palette_show=aa.labels['palette_show'],
        palette_hide=aa.labels['digit_hide'])
    extension.extend(code)
    extension.extend(bytes((-len(extension)) % 16))

    # --- arrange resident, linked at the next free address ---
    arrange_base = scatter.BASE + len(extension)
    audio_dir = Path(audio_dir)
    build_tick = None
    if tick:
        # tick: (hook_addr, before_word, displaced_asm, resume_addr)
        build_tick = (tick[0], tick[2], tick[3])
    # The payload container must start at a 2048-byte boundary
    # inside BGM_VAB.BIN: the native CD prepare (0x80032C08) lands
    # a read at buf + (file_offset & 0x7FF), so an unaligned base
    # (the original VAB is 7,950,576 bytes, offset 240 into its
    # last sector) shifts every payload read by that many bytes in
    # the destination buffer and the RAS2 header check fails.
    # build_stage3.py pads the combined VAB to this same boundary.
    vab_len = music_profile['files']['BGM_VAB.BIN']['bytes']
    container_base = (vab_len + 2047) & ~2047
    blob, arep = arrange_build.build(
        Path(zig), Path(arrange_work), arrange_base,
        audio_dir / 'tracks.json', audio_dir / 'pair_map.json',
        container_base=container_base, tick=build_tick,
        diag=arrange_diag)
    if tick:
        # The trampoline's displaced instruction (the word right
        # before the final jump back to the resume address) must
        # reproduce the hooked entry word exactly.  A decimal / hex
        # mixup in the caller's asm string (e.g. -48 for -0x48)
        # silently shifts $sp and corrupts the caller's stack, so
        # verify the assembled word against the entry word here.
        # (The trampoline body changed length when the stack switch
        # was added, so locate the word structurally instead of by
        # a fixed template offset.)
        tick_off = int(arep['symbols']['arrange_hook_tick'], 16) \
            - arrange_base
        later = [int(v, 16) - arrange_base
                 for k, v in arep['symbols'].items()
                 if int(v, 16) - arrange_base > tick_off]
        tick_end = min(later) if later else len(blob)
        j_word = (0x02 << 26) | ((tick[3] & 0x0FFFFFFF) >> 2)
        words = struct.unpack_from(
            '<%dI' % ((tick_end - tick_off) // 4), blob, tick_off)
        js = [i for i, w in enumerate(words) if w == j_word]
        need(len(js) == 1,
             'tick trampoline: expected exactly one j to the resume '
             'address, found %d' % len(js))
        displaced = words[js[0] - 1]
        need(displaced == tick[1],
             'tick trampoline displaced word 0x%08x != entry word '
             '0x%08x' % (displaced, tick[1]))
    extension.extend(blob)
    # Reserve the resident's BSS: it is not part of the blob, and the
    # initializer appended below would otherwise be placed on top of
    # it (the linker puts .bss immediately after the blob image).
    extension.extend(bytes(arep['bss_bytes']))
    extension.extend(bytes((-len(extension)) % 16))
    arrange_init = int(arep['symbols']['arrange_init'], 16)

    # --- GPU_type (0x800612A0) guard extension: accept 0 (1MB) or 3 (2MB) ---
    # SLPS_005.50 libgpu takes identical 10/11-bit retail paths for GPU_type 0
    # and 3 (only pre-retail types 1 and 2 use 12-bit encoding); VRAM geometry
    # (1024x512 at 0x800612A4/A6) is unchanged. Accept 0 or 3, reject all else.
    ng = c['normal_guard']
    ng_off = ng['base'] - layout.CODE
    ng_raw = core[ng_off:ng_off + ng['bytes']]
    ng_words = struct.unpack('<%dI' % (len(ng_raw) // 4), ng_raw)
    gtype_sig = (0x3c0f8006, 0x35ef12a0, 0x91e80000, 0x00000000, 0x240f0000)
    gtype_hits = [i for i in range(len(ng_words) - 6)
                  if ng_words[i:i + 5] == gtype_sig]
    need(len(gtype_hits) == 1, 'unique GPU_type check in normal_guard')
    gi = gtype_hits[0]
    gtype_patch_addr = ng['base'] + (gi + 4) * 4
    gtype_bne_word = ng_words[gi + 5]
    need((gtype_bne_word >> 16) == 0x150f, 'GPU_type bne $t0, $t7, reject')
    gtype_reject_addr = ng['labels']['reject']
    gtype_resume_addr = ng['base'] + (gi + 7) * 4
    gtype_stub_base = scatter.BASE + len(extension)
    ga = loader.Asm(gtype_stub_base)
    ga.b(4, 't0', 'zero', 'ok')
    ga.i(9, 't7', 'zero', 3, 'addiu')
    ga.b(4, 't0', 't7', 'ok')
    ga.emit(_j(gtype_reject_addr), 'j normal_guard reject')
    ga.nop()
    ga.label('ok')
    ga.emit(_j(gtype_resume_addr), 'j normal_guard resume')
    ga.nop()
    extension.extend(ga.finish())
    extension.extend(bytes((-len(extension)) % 16))

    init, ia = base_integration.initializer(
        scatter.BASE + len(extension), meta['init_entry'],
        pm['adapter_entries']['init'], arrange_init)
    extension.extend(init)
    extension.extend(bytes((-len(extension)) % 2048))
    extension = bytes(extension)
    edits = list(pm['core_edits']) + list(tm['core_edits'])
    master = c['presentation_master']
    off = master['base'] - layout.CODE
    part = core[off:off + master['bytes']]
    old_call = 0x0c000000 | ((c['miss_addon']['base'] >> 2) & 0x3ffffff)
    new_call = 0x0c000000 | ((aa.labels['entry'] >> 2) & 0x3ffffff)
    locations = [i for i in range(0, len(part), 4)
                 if struct.unpack_from('<I', part, i)[0] == old_call]
    need(len(locations) == 1, 'unique prior asset-addon callback')
    edits.append((master['base'] + locations[0], old_call, new_call))
    edits.append((gtype_patch_addr, 0x240f0000, _j(gtype_stub_base)))
    edits.append((gtype_patch_addr + 4, gtype_bne_word, 0x00000000))
    sm = scatter.build(core, baseline[65536:], extension, edits)
    image = base_integration.replace_core_words(core, edits) + \
        baseline[65536:] + extension
    patches = list(music_full.old_patches(legacy))
    patches = [(address, before,
                (0x08000000 | ((pm['adapter_entries']['counter'] >> 2)
                               & 0x3ffffff))
                if address == adapter.HOOKS['counter'][0] else
                (0x0c000000 | ((pm['postdecode_entries']['entry'] >> 2)
                               & 0x3ffffff))
                if address == post.CALLSITE else after)
               for address, before, after in patches]
    patches += pm['boot_hooks'] + tm['boot_hooks']

    # --- stage-3 BOOT patches, before-words verified here ---
    sym = arep['symbols']
    stage3_patches = [
        (ISSUE_ADDR, DISPLACED_LW, _j(int(sym['arrange_hook_issue'], 16))),
        (STOP_ADDR, DISPLACED_LW, _j(int(sym['arrange_hook_stop'], 16))),
        (DFC_ADDR, DFC_BEFORE,
         _j(int(sym['arrange_hook_dfc'], 16))),
        (REC_STOP_ADDR, REC_STOP_BEFORE,
         _j(int(sym['arrange_hook_rec_stop'], 16))),
        (REC_STOP_NEXT_ADDR, REC_STOP_NEXT_BEFORE,
         REC_STOP_BEFORE),
        (SEQ_KEYON_ADDR, SEQ_KEYON_BEFORE,
         _j(int(sym['arrange_hook_seq_keyon'], 16))),
        (SEQ_KEYON_NEXT_ADDR, SEQ_KEYON_NEXT_BEFORE,
         SEQ_KEYON_BEFORE),
        (XA_A_ADDR, XA_A_BEFORE,
         _j(int(sym['arrange_hook_xa_a'], 16))),
        (XA_B_ADDR, XA_B_BEFORE,
         _j(int(sym['arrange_hook_xa_b'], 16))),
        (CD_PREPARE_ADDR, CD_PREPARE_BEFORE,
         _j(int(sym['arrange_hook_cd_prepare'], 16))),
        (DRIVER_INIT_ADDR, JAL_DRIVER_INIT_OLD,
         _j(int(sym['arrange_hook_driver_init'], 16))),
        (LABEL_MONO_ADDR, LABEL_MONO_BEFORE, LABEL_ARRANGE_AFTER),
        (LABEL_STEREO_ADDR, LABEL_STEREO_BEFORE, LABEL_NORMAL_AFTER),
        (MONO_SETTER_ADDR, MONO_SETTER_BEFORE,
         _j(int(sym['arrange_setter_mono'], 16))),
        (STEREO_SETTER_ENTRY, STEREO_SETTER_ENTRY_BEFORE,
         _j(int(sym['arrange_setter_stereo'], 16))),
    ]
    stage3_patches += POPUP_PATCHES
    for address, before, _after in stage3_patches:
        need(_boot_word(target, address) == before,
             'stage-3 patch preimage at 0x%08x' % address)
    patches += stage3_patches
    if tick:
        tick_addr, tick_before, _asm, _resume = tick
        need(_boot_word(target, tick_addr) == tick_before,
             'tick patch preimage')
        patches.append((tick_addr, tick_before,
                        _j(int(sym['arrange_hook_tick'], 16))))

    contract = loader.make_contract(
        target, loader.sha(target), image, patches, layout.CODE,
        layout.CODE_END, init_entry=ia.labels['init'],
        metadata_ranges=[(0x80210000, 0x80220000)],
        data_ranges=[(0x80220000, layout.END), tuple(sm['metadata']),
                     scatter.STATE, scatter.old.PAYLOAD],
        scatter_manifest=sm, target_profile=target_profile)
    report = dict(
        schema='new-stage3-arrange-candidate-v1',
        status='UNVERIFIED_LIVE_TRIAL_CANDIDATE',
        prepared=pm, display=tm, asset_callbacks=dict(aa.labels),
        asset_patch_count=len(aa.patch_plan),
        init_entry=ia.labels['init'], core_edits=edits,
        extension_bytes=len(extension),
        music_stub=dict(status=meta['status'],
                        extension_used_bytes=meta['extension_used_bytes']),
        arrange=dict(base=hex(arrange_base), blob_bytes=len(blob),
                     blob_sha256=arep['blob_sha256'],
                     container_base=container_base,
                     symbols=arep['symbols'],
                     tick_hook=(hex(tick[0]) if tick else None),
                     tick_stubbed=tick is None),
        runtime_verified=False, visual_equality_verified=False)
    return image, contract, report
