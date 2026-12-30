# SPDX-License-Identifier: MIT
"""Stage-3 media writer: plan-B base media plus the Track 1
extension that carries the relocated BGM_VAB.BIN (original VAB
bytes followed by the arrange payload container).

Layout of the output Track 1:
  * sectors [0, 276420): the original track with the base plan's
    changed sectors applied (SYSTEM.CNF, root directory,
    SRWNEW.EXE/NEWCORE.BIN placement, battle-panel patches);
  * the root-directory records for BGM_VAB.BIN and NULL.DA are
    then updated in place: BGM_VAB.BIN moves to LBA 276420 with
    its size grown to len(vab)+len(container); NULL.DA moves to
    total_sectors + 150 (the +150 tail rule used by PoC-3);
  * sectors [276420, total): the combined VAB file as MODE2
    form-1 sectors (template-framed, EDC/ECC regenerated).
Track 2 is copied verbatim.  The writer rereads the whole output
and verifies the whitelist, the relocated file bytes and the
directory records before reporting success.
"""
import argparse, hashlib, json, os, struct
from pathlib import Path
import new_media as media
import f_style_media_original as base_media
import xa_sector
from resident_loader import need

RAW = 2352
ORIG_SECTORS = media.SECTORS
ROOT_LBA = 22
VAB_NAME = b'BGM_VAB.BIN'
NULL_NAME = b'NULL.DA'


def sha(b):
    return hashlib.sha256(b).hexdigest()


def _find_record(dir_bytes, name):
    i = dir_bytes.find(name)
    need(i >= 33, 'directory record present')
    rec = i - 33
    need(dir_bytes[rec] != 0, 'record length nonzero')
    return rec


def _set_extent(dir_bytes, rec, extent):
    struct.pack_into('<I', dir_bytes, rec + 2, extent)
    struct.pack_into('>I', dir_bytes, rec + 6, extent)


def _set_size(dir_bytes, rec, size):
    struct.pack_into('<I', dir_bytes, rec + 10, size)
    struct.pack_into('>I', dir_bytes, rec + 14, size)


def build(track1, track2, artifacts, output):
    root = Path(artifacts)
    build_doc = json.loads((root / 'BUILD.json').read_text())
    combined = (root / 'BGM_VAB.BIN').read_bytes()
    need(sha(combined) == build_doc['artifacts']['BGM_VAB.BIN']['sha256'],
         'combined VAB artifact identity')
    split = build_doc['vab_split']
    need(len(combined) == split['original_vab_bytes'] +
         split.get('padding_bytes', 0) + split['container_bytes'],
         'combined VAB length')
    report, pairs = base_media.plan(track1, track2, artifacts, build_doc)

    src = Path(track1).read_bytes()
    need(len(src) == ORIG_SECTORS * RAW, 'original track1 size')
    need(media.sha(src) == media.TRACK1_SHA, 'original track1 identity')
    img = bytearray(src)
    for lba, (pre, new) in pairs.items():
        need(bytes(img[lba * RAW:(lba + 1) * RAW]) == pre,
             'changed sector preimage')
        img[lba * RAW:(lba + 1) * RAW] = new

    append_sectors = (len(combined) + 2047) // 2048
    total_sectors = ORIG_SECTORS + append_sectors
    null_extent = total_sectors + 150

    # Directory updates inside the (already plan-patched) root sector.
    sec = bytearray(img[ROOT_LBA * RAW:(ROOT_LBA + 1) * RAW])
    data = bytearray(sec[24:24 + 2048])
    rec = _find_record(data, VAB_NAME)
    old_extent = struct.unpack_from('<I', data, rec + 2)[0]
    old_size = struct.unpack_from('<I', data, rec + 10)[0]
    need(old_extent == 1421 and old_size == split['original_vab_bytes'],
         'original VAB record')
    _set_extent(data, rec, ORIG_SECTORS)
    _set_size(data, rec, len(combined))
    rec = _find_record(data, NULL_NAME)
    old_null = struct.unpack_from('<I', data, rec + 2)[0]
    need(old_null == ORIG_SECTORS + 150, 'original NULL.DA extent')
    _set_extent(data, rec, null_extent)
    sec[24:24 + 2048] = data
    fixed = xa_sector.regenerated(bytes(sec))
    xa_sector.validate_sector(fixed, ROOT_LBA)
    img[ROOT_LBA * RAW:(ROOT_LBA + 1) * RAW] = fixed

    # Appended sectors carrying the combined VAB file.
    template = bytes(img[ROOT_LBA * RAW:(ROOT_LBA + 1) * RAW])
    padded = combined + bytes(append_sectors * 2048 - len(combined))
    for n in range(append_sectors):
        lba = ORIG_SECTORS + n
        s = bytearray(template)
        s[12:15] = xa_sector.address(lba)
        s[15] = 2
        s[24:24 + 2048] = padded[n * 2048:(n + 1) * 2048]
        s = bytearray(xa_sector.regenerated(bytes(s)))
        xa_sector.validate_sector(bytes(s), lba)
        img += s
    need(len(img) == total_sectors * RAW, 'extended track size')

    out = Path(output).absolute()
    need(out.resolve() == out and 'private' in out.parts and
         not os.path.lexists(out), 'fresh private media directory')
    out.mkdir(parents=True, mode=0o700)
    (out / 'track1.bin').write_bytes(bytes(img))
    t2 = Path(track2).read_bytes()
    need(media.sha(t2) == media.TRACK2_SHA, 'original track2 identity')
    (out / 'track2.bin').write_bytes(t2)
    (out / 'candidate.cue').write_text(
        'FILE "track1.bin" BINARY\n  TRACK 01 MODE2/2352\n'
        '    INDEX 01 00:00:00\nFILE "track2.bin" BINARY\n'
        '  TRACK 02 AUDIO\n    INDEX 00 00:00:00\n'
        '    INDEX 01 00:02:00\n')

    # ---- full reread verification ----
    got = (out / 'track1.bin').read_bytes()
    need(len(got) == total_sectors * RAW, 'reread size')
    for l in range(ORIG_SECTORS):
        raw = got[l * RAW:(l + 1) * RAW]
        if l == ROOT_LBA:
            continue
        expect = pairs[l][1] if l in pairs else src[l * RAW:(l + 1) * RAW]
        need(raw == expect, 'reread sector %d' % l)
    root_data = got[ROOT_LBA * RAW + 24:ROOT_LBA * RAW + 24 + 2048]
    need(root_data == bytes(data), 'reread root sector bytes')
    rec = _find_record(root_data, VAB_NAME)
    need(struct.unpack_from('<I', root_data, rec + 2)[0] == ORIG_SECTORS and
         struct.unpack_from('<I', root_data, rec + 10)[0] == len(combined),
         'reread VAB record')
    rec = _find_record(root_data, NULL_NAME)
    need(struct.unpack_from('<I', root_data, rec + 2)[0] == null_extent,
         'reread NULL.DA record')
    back = b''.join(got[(ORIG_SECTORS + n) * RAW + 24:
                        (ORIG_SECTORS + n) * RAW + 24 + 2048]
                    for n in range(append_sectors))
    need(back[:len(combined)] == combined, 'reread combined VAB bytes')
    need(back[len(combined):] == bytes(len(back) - len(combined)),
         'append padding is zero')
    result = dict(
        schema='new-stage3-arrange-media-v1', base_plan=report,
        track1_sectors=total_sectors, appended_sectors=append_sectors,
        vab_record=dict(lba=ORIG_SECTORS, size=len(combined),
                        split=split),
        null_da_extent=null_extent,
        output_track1_sha256=sha(got), output_track2_sha256=sha(t2),
        whole_output_reread=True, runtime_verified=False)
    encoded = json.dumps(result, indent=2) + '\n'
    (out / 'MEDIA.json').write_text(encoded)
    need((out / 'MEDIA.json').read_text() == encoded,
         'media report readback')
    return result


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    for n in ('track1', 'track2', 'artifacts', 'output'):
        p.add_argument('--' + n, required=True)
    a = p.parse_args()
    r = build(a.track1, a.track2, a.artifacts, a.output)
    print(json.dumps({k: r[k] for k in
                      ('track1_sectors', 'appended_sectors',
                       'null_da_extent', 'output_track1_sha256',
                       'output_track2_sha256')}, indent=2))
