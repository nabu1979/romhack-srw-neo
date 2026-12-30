# SPDX-License-Identifier: MIT
"""Exact original-tables UI palette recolor contract; no image/geometry rewrite.

Issued for the arrange base (plan B, gate BGM_ARRANGE_GATE section 8 item 1):
the same four outer-window colors as window_frame_target, but the pinned base
is the reviewed MEM8 BOOT carrying the original (identity) music tables,
instead of the accepted v011 target which embeds the replaced music tables.
Only native shared UI CLUT bank0 indices6..9 may differ from that base.
Retain STP bit15 and every other target byte, including both music tables.
Source admission is separate from visual/shared-consumer verification.
"""
import copy,struct
from resident_loader import need,sha,MEM8_SHA
SCHEMA='new-original-outer-window-four-color-target-v1'
BASE_TARGET_SHA=MEM8_SHA
ADDRESS=0x800B1E04
OFFSET=ADDRESS-0x80030000+2048
OLD=(0x9F39,0x8252,0x814A,0x8085)
NEW=(0xB58C,0xA0E6,0x9484,0x9062)

def build(base_target,music_profile):
 from bgm_target_contract import validate as music_validate
 need(sha(base_target)==BASE_TARGET_SHA,'exact original MEM8 target')
 music_validate(base_target,music_profile)
 need(struct.unpack_from('<4H',base_target,OFFSET)==OLD,'native outer-frame four-color preimage')
 out=bytearray(base_target);struct.pack_into('<4H',out,OFFSET,*NEW)
 p=dict(schema=SCHEMA,target_sha256=sha(out),base_target_sha256=BASE_TARGET_SHA,
        address=ADDRESS,old_words=list(OLD),new_words=list(NEW),music_profile=copy.deepcopy(music_profile))
 validate(bytes(out),p);return bytes(out),p

def validate(target,p):
 from bgm_target_contract import validate as music_validate
 need(p.get('schema')==SCHEMA and p.get('target_sha256')==sha(target),'exact original window target identity')
 need(p.get('base_target_sha256')==BASE_TARGET_SHA,'original baseline identity')
 need(p.get('address')==ADDRESS and p.get('old_words')==list(OLD) and p.get('new_words')==list(NEW),'only exact four outer colors')
 need(struct.unpack_from('<4H',target,OFFSET)==NEW,'actual palette bytes')
 before=bytearray(target);struct.pack_into('<4H',before,OFFSET,*OLD)
 need(sha(before)==BASE_TARGET_SHA,'all other target bytes unchanged')
 music_validate(bytes(before),p['music_profile'])
 return True
