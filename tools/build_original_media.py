# SPDX-License-Identifier: MIT
"""CLI runner for the formal plan-B media path (f_style_media_original).

Plans the relocation-free media for a build_original_candidate output,
prints the reviewed plan hash, then writes tracks through the stock
streaming writer (inverse-hash and full-reread verification built in).
"""
import argparse,json
from pathlib import Path
import new_media as media
import f_style_media_original as original_media

def main():
 p=argparse.ArgumentParser(description=__doc__)
 for n in ('track1','track2','artifacts','output'):p.add_argument('--'+n,required=True)
 a=p.parse_args()
 build=json.loads((Path(a.artifacts)/'BUILD.json').read_text())
 report,pairs=original_media.plan(a.track1,a.track2,a.artifacts,build)
 plan_hash=media.plan_hash(report)
 print(json.dumps(dict(plan_hash=plan_hash,changed_sector_count=report['changed_sector_count'],
                       panel_sectors=report['panel_sectors']),indent=2))
 result=original_media.write(a.track1,a.track2,a.artifacts,build,plan_hash,a.output)
 print(json.dumps(dict(output_track1_sha256=result['output_track1_sha256'],
                       output_track2_sha256=result['output_track2_sha256']),indent=2))

if __name__=='__main__':main()
