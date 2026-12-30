# SPDX-License-Identifier: MIT
"""Formal plan-B base builder: original music tables + non-music v015 layers.

Composes the target BOOT from the original BOOT (MEM8 byte, identity two-table
BGM profile, original-base window palette contract), the original music
archives at their original extents, and the stock F-style integration. This is
the issued builder path for the gate composition in BGM_ARRANGE_GATE; it uses
no process-local pin rebinding. Never claims live acceptance.
"""
import argparse,json
from pathlib import Path
from build_mem8_diagnostic import destination
from resident_loader import need,sha,generate as wrapper_generate,MEM8_SHA,ORIGINAL_SHA
import bgm_replacement
import bgm_target_contract as bgm
import window_frame_target_original as window
import music_media_profile as music
import f_style_assets
import f_style_integration

ORIGINAL_EXTENTS={'BGM_SEQ.BIN':1046,'BGM_VAB.BIN':1421}

def build(original_path,map_path,f_effect_path,seq_path,vab_path,output):
 original=Path(original_path).read_bytes();map_bytes=Path(map_path).read_bytes()
 seq=Path(seq_path).read_bytes();vab=Path(vab_path).read_bytes();effect=Path(f_effect_path).read_bytes()
 need(sha(original)==ORIGINAL_SHA,'original boot identity')
 need(sha(seq)==bgm_replacement.EXPECTED['seq'] and sha(vab)==bgm_replacement.EXPECTED['bank'],'original archive identity')
 mem8=bytearray(original);mem8[0x22f0]=8;mem8=bytes(mem8)
 need(sha(mem8)==MEM8_SHA,'MEM8 base identity')
 patches=[]
 for address in bgm.TABLES:
  off=address-0x80030000+2048;hexv=mem8[off:off+bgm.SIZE].hex()
  patches.append({'address':address,'old_hex':hexv,'new_hex':hexv})
 bgm_profile=bgm.build(mem8,mem8,patches)
 target,window_profile=window.build(mem8,bgm_profile)
 mp=music.build(target,seq,vab,{'BGM_SEQ.BIN':(ORIGINAL_EXTENTS['BGM_SEQ.BIN'],len(seq)),
                                'BGM_VAB.BIN':(ORIGINAL_EXTENTS['BGM_VAB.BIN'],len(vab))})
 assets=f_style_assets.extract(effect)
 image,contract,layout=f_style_integration.generate(original,target,map_bytes,mp,window_profile,assets)
 generated=wrapper_generate(contract)
 need(set(generated)>={'exe'},'wrapper generated')
 blobs={'NEWBOOT.EXE':generated['exe'],'NEWCORE.BIN':image,'SLPS_005.50':target,
        'BGM_SEQ.BIN':seq,'BGM_VAB.BIN':vab}
 source={p.name:sha(p.read_bytes())for p in sorted(Path(__file__).parent.glob('*.py'))}
 report=dict(schema='new-original-base-private-build-v1',status='UNVERIFIED_LIVE_TRIAL_CANDIDATE',
   runtime_verified=False,media_created=False,
   inputs=dict(original_boot=sha(original),original_map=sha(map_bytes),f_effect=sha(effect),
               original_seq=sha(seq),original_bank=sha(vab)),
   source_sha256=source,music_profile=mp,window_profile=window_profile,loader_contract=contract,layout=layout,
   artifacts={name:dict(bytes=len(data),sha256=sha(data))for name,data in blobs.items()},
   limits=['Expanded RAM base composed from original media; cold boot, no old savestate substitute.',
           'Source/native-instruction checks are not a real GPU, audio or campaign test.'])
 out=destination(output);out.mkdir(parents=True,mode=0o700)
 for name,data in blobs.items():(out/name).write_bytes(data);need((out/name).read_bytes()==data,'artifact readback')
 encoded=json.dumps(report,indent=2)+'\n';(out/'BUILD.json').write_text(encoded)
 (out/'contract.json').write_text(json.dumps(contract,indent=2)+'\n')
 need((out/'BUILD.json').read_text()==encoded,'build report readback')
 return report

if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__)
 for n in ('original','map','f-effect','seq','vab','output'):p.add_argument('--'+n,required=True)
 a=p.parse_args();r=build(a.original,a.map,a.f_effect,a.seq,a.vab,a.output)
 print(json.dumps(dict(status=r['status'],artifacts=r['artifacts']),indent=2))
