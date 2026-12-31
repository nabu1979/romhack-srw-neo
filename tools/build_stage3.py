# SPDX-License-Identifier: MIT
"""Stage-3 candidate driver: plan-B base composition with the
raw-cache layer removed and the arrange streaming layer integrated.

Mirrors build_original_candidate.py; the BGM_VAB.BIN artifact is
the original VAB bytes with the stage-3 payload container appended
(the media builder relocates the file to the Track 1 extension and
grows its directory record; the native loader only ever reads the
original VAB extent inside it).
"""
import argparse, json
from pathlib import Path
from build_mem8_diagnostic import destination
from resident_loader import need, sha, generate as wrapper_generate, \
    MEM8_SHA, ORIGINAL_SHA
import bgm_replacement
import bgm_target_contract as bgm
import window_frame_target_original as window
import music_media_profile as music
import f_style_assets
import build_stage3_candidate

ORIGINAL_EXTENTS = {'BGM_SEQ.BIN': 1046, 'BGM_VAB.BIN': 1421}


def build(original_path, map_path, f_effect_path, seq_path, vab_path,
          container_path, output, zig, audio_dir, arrange_work,
          tick=None, arrange_diag=False):
    original = Path(original_path).read_bytes()
    map_bytes = Path(map_path).read_bytes()
    seq = Path(seq_path).read_bytes()
    vab = Path(vab_path).read_bytes()
    container = Path(container_path).read_bytes()
    effect = Path(f_effect_path).read_bytes()
    need(sha(original) == ORIGINAL_SHA, 'original boot identity')
    need(sha(seq) == bgm_replacement.EXPECTED['seq'] and
         sha(vab) == bgm_replacement.EXPECTED['bank'],
         'original archive identity')
    mem8 = bytearray(original)
    mem8[0x22f0] = 8
    mem8 = bytes(mem8)
    need(sha(mem8) == MEM8_SHA, 'MEM8 base identity')
    patches = []
    for address in bgm.TABLES:
        off = address - 0x80030000 + 2048
        hexv = mem8[off:off + bgm.SIZE].hex()
        patches.append({'address': address, 'old_hex': hexv,
                        'new_hex': hexv})
    bgm_profile = bgm.build(mem8, mem8, patches)
    target, window_profile = window.build(mem8, bgm_profile)
    mp = music.build(target, seq, vab,
                     {'BGM_SEQ.BIN': (ORIGINAL_EXTENTS['BGM_SEQ.BIN'],
                                      len(seq)),
                      'BGM_VAB.BIN': (ORIGINAL_EXTENTS['BGM_VAB.BIN'],
                                      len(vab))})
    assets = f_style_assets.extract(effect)
    image, contract, layout = build_stage3_candidate.generate_stage3(
        original, target, map_bytes, mp, window_profile, assets,
        zig=zig, audio_dir=audio_dir, arrange_work=arrange_work,
        tick=tick, arrange_diag=arrange_diag)
    generated = wrapper_generate(contract)
    need(set(generated) >= {'exe'}, 'wrapper generated')
    # Pad the VAB to a 2048-byte boundary before appending the
    # payload container: the native CD prepare lands reads at
    # buf + (file_offset & 0x7FF), so the container base must be
    # sector-aligned (see build_stage3_candidate.generate_stage3,
    # which derives the same boundary for ARRANGE_CONTAINER_BASE).
    vab_padding = (-len(vab)) % 2048
    combined_vab = vab + bytes(vab_padding) + container
    blobs = {'NEWBOOT.EXE': generated['exe'], 'NEWCORE.BIN': image,
             'SLPS_005.50': target, 'BGM_SEQ.BIN': seq,
             'BGM_VAB.BIN': combined_vab}
    source = {p.name: sha(p.read_bytes())
              for p in sorted(Path(__file__).parent.glob('*.py'))}
    report = dict(
        schema='new-stage3-arrange-private-build-v1',
        status='UNVERIFIED_LIVE_TRIAL_CANDIDATE',
        runtime_verified=False, media_created=False,
        inputs=dict(original_boot=sha(original),
                    original_map=sha(map_bytes), f_effect=sha(effect),
                    original_seq=sha(seq), original_bank=sha(vab),
                    container=sha(container)),
        source_sha256=source, music_profile=mp,
        window_profile=window_profile, loader_contract=contract,
        layout=layout,
        vab_split=dict(original_vab_bytes=len(vab),
                       padding_bytes=vab_padding,
                       container_bytes=len(container),
                       container_base_in_file=len(vab) + vab_padding),
        artifacts={name: dict(bytes=len(data), sha256=sha(data))
                   for name, data in blobs.items()},
        limits=['Expanded RAM base composed from original media; '
                'cold boot, no old savestate substitute.',
                'Source/native-instruction checks are not a real '
                'GPU, audio or campaign test.'])
    out = destination(output)
    out.mkdir(parents=True, mode=0o700)
    for name, data in blobs.items():
        (out / name).write_bytes(data)
        need((out / name).read_bytes() == data, 'artifact readback')
    encoded = json.dumps(report, indent=2) + '\n'
    (out / 'BUILD.json').write_text(encoded)
    (out / 'contract.json').write_text(
        json.dumps(contract, indent=2) + '\n')
    need((out / 'BUILD.json').read_text() == encoded,
         'build report readback')
    return report


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    for n in ('original', 'map', 'f-effect', 'seq', 'vab', 'container',
              'output', 'zig', 'audio-dir', 'arrange-work'):
        p.add_argument('--' + n, required=True)
    p.add_argument('--arrange-diag', action='store_true')
    p.add_argument('--tick-hook')
    p.add_argument('--tick-before')
    p.add_argument('--tick-asm')
    p.add_argument('--tick-return')
    a = p.parse_args()
    tick = None
    if a.tick_hook:
        need(a.tick_before and a.tick_asm and a.tick_return,
             'complete tick specification')
        tick = (int(a.tick_hook, 0), int(a.tick_before, 0), a.tick_asm,
                int(a.tick_return, 0))
    r = build(a.original, a.map, a.f_effect, a.seq, a.vab, a.container,
              a.output, a.zig, a.audio_dir, a.arrange_work, tick=tick,
              arrange_diag=a.arrange_diag)
    print(json.dumps(dict(status=r['status'], artifacts=r['artifacts']),
                     indent=2))
