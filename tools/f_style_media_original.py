# SPDX-License-Identifier: MIT
"""Formal plan-B media writer: relocation-free plan over original extents.

Mirrors f_style_media, but the base plan is new_media.prepare (the named-
wrapper plan; the original music archives stay at their original extents and
are never rewritten) plus the exact battle-panel sector patches. The
replaced-music pin in new_bgm_media is not part of this path (gate
BGM_ARRANGE_GATE section 8 item 2).
"""
import json,os
from pathlib import Path
import new_media as media
import new_window_media as window
from resident_loader import need

def plan(track1,track2,artifacts,build):
 root=Path(artifacts);contract=build['loader_contract']
 need(contract['scatter_manifest']['schema']=='new-f-style-scatter-v1','typed F-style resident')
 base,pairs=media.prepare(track1,track2,root/'NEWBOOT.EXE',root/'NEWCORE.BIN',root/'SLPS_005.50',
   {name:row['sha256'] for name,row in build['artifacts'].items()},
   scatter_manifest=contract['scatter_manifest'],target_profile=contract['target_profile'],boot_filename='SRWNEW.EXE')
 proof,changed,pairs=window.add_panel_patches(track1,pairs)
 report=dict(schema='srw-new-original-base-media-plan-v1',base_plan=base,
   panel=proof,panel_sectors=changed,changed_sector_count=len(pairs),
   changed_sectors=[dict(lba=l,before_sha256=media.sha(a),after_sha256=media.sha(b))for l,(a,b)in sorted(pairs.items())],
   runtime_verified=False,media_written=False)
 return report,pairs

def write(track1,track2,artifacts,build,expected_plan_hash,output):
 report,pairs=plan(track1,track2,artifacts,build)
 need(media.plan_hash(report)==expected_plan_hash,'reviewed complete media plan')
 out=Path(output).absolute()
 need(out.resolve()==out and 'private' in out.parts and not os.path.lexists(out),'fresh private media directory')
 out.mkdir(parents=True,mode=0o700)
 with media.regular(track1)as f:
  h1=media.write_track(f,out/'track1.bin',pairs,media.SECTORS,media.TRACK1_SHA)
 with media.regular(track2)as f:
  h2=media.write_track(f,out/'track2.bin',{},media.AUDIO_SECTORS,media.TRACK2_SHA)
 (out/'candidate.cue').write_text('FILE "track1.bin" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\nFILE "track2.bin" BINARY\n  TRACK 02 AUDIO\n    INDEX 00 00:00:00\n    INDEX 01 00:02:00\n')
 result=dict(schema='new-original-base-private-media-v1',plan=report,reviewed_plan_sha256=expected_plan_hash,
             output_track1_sha256=h1,output_track2_sha256=h2,whole_output_reread=True,runtime_verified=False)
 encoded=json.dumps(result,indent=2)+'\n';(out/'MEDIA.json').write_text(encoded)
 need((out/'MEDIA.json').read_text()==encoded,'media report readback')
 return result
