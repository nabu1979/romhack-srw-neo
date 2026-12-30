# SPDX-License-Identifier: MIT
"""Stage-3 music layer: the raw-cache extension removed by design.

Drop-in replacement for music_cache_extension.generate with the
same return shape.  The legacy core is byte-identical; the music
extension extent keeps its geometry (base 0x8023D000, one stored
sector) but its only component is an init stub that authenticates
the inherited setup (old_init must return 1) and zeroes the owned
metadata range.  There is no pool, request, idle or reader
component, no reader entry, and no MUSIC_SITES read hook: native
BGM reads go back to the disc, as in the original game.

The metadata range [META, END) stays owned and zero-initialised;
the arrange resident keeps its state in its tail
(0x80250800..0x80250C60).
"""
import skip_full_resident as legacy
import music_scatter_contract as scatter
from resident_loader import Asm, need, sha

BASE = scatter.EXT_BASE
CAPACITY = 0x4000
META = scatter.METADATA_BASE
END = 0x80250C60  # == music_cache_extension.END / scatter.MUSIC_METADATA_END


def _stub_init(base, old_init):
    a = Asm(base)
    a.label('init')
    a.add('sp', 'sp', -24)
    a.sw('ra', 16, 'sp')
    a.call(old_init)
    a.ck('v0', 1, 'done')
    a.li('t0', META)
    a.li('t1', END)
    a.label('zero')
    a.sw('zero', 0, 't0')
    a.add('t0', 't0', 4)
    a.b(5, 't0', 't1', 'zero')
    a.label('done')
    a.load('ra', 16, 'sp')
    a.add('sp', 'sp', 24)
    a.jr('ra')
    return a.finish(), a


def generate(catalog, dirs, revision):
    """Same signature/return shape as music_cache_extension.generate.

    catalog/dirs/revision are accepted for drop-in compatibility;
    the stub has no catalog-driven content (the original-music
    profile is baked into the target BOOT by the caller's profile,
    not by this module).
    """
    core, old = legacy.generate()
    need(sha(core) == scatter.LEGACY_SHA, 'immutable accepted v007')
    blob, a = _stub_init(BASE, old['init_entry'])
    stored = (len(blob) + 2047) & ~2047
    need(stored <= CAPACITY, 'stub fits one stored sector')
    ext = bytes(blob).ljust(stored, b'\0')
    image = core + ext
    sm = scatter.build(core, ext, metadata_bytes=END - META)
    parts = {'init': dict(base=BASE, bytes=len(blob), sha256=sha(blob),
                          labels=dict(a.labels))}
    spans = list(old['spans']) + [
        dict(name='music:init', start=BASE, end=BASE + len(blob)),
        dict(name='music_metadata', start=META, end=END),
        dict(name='music_payload', start=scatter.PAYLOAD[0],
             end=scatter.PAYLOAD[1])]
    spans.sort(key=lambda x: x['start'])
    return image, dict(
        status='STAGE3_NO_CACHE_STUB', legacy_core_sha256=sha(core),
        legacy_layout=old, extension_components=parts,
        scatter_manifest=sm, init_entry=parts['init']['labels']['init'],
        reader_entry=None, extension_used_bytes=len(blob),
        extension_stored_bytes=len(ext),
        extension_padding_bytes=len(ext) - len(blob),
        image_sha256=sha(image), spans=spans,
        catalog=[list(x) for x in catalog],
        directory_words={str(k): list(v) for k, v in dirs.items()},
        revision=revision)
