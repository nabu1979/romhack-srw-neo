# SPDX-License-Identifier: MIT
"""Private original-base differential tests; no runtime visual claim."""
import copy,struct,unittest
from pathlib import Path
import window_frame_target_original as w
import window_frame_target as wstock
import bgm_target_contract as bgm
import resident_loader as l
ROOT=Path(__file__).resolve().parents[1]
BOOT=ROOT/'private/inputs/main/identity/BOOT.bin'
@unittest.skipUnless(BOOT.is_file(),'verified private original BOOT required')
class Tests(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
  original=BOOT.read_bytes();mem8=bytearray(original);mem8[0x22f0]=8;cls.mem8=bytes(mem8)
  assert l.sha(cls.mem8)==l.MEM8_SHA
  patches=[]
  for address in bgm.TABLES:
   off=address-0x80030000+2048;hexv=cls.mem8[off:off+bgm.SIZE].hex()
   patches.append({'address':address,'old_hex':hexv,'new_hex':hexv})
  cls.mp=bgm.build(cls.mem8,cls.mem8,patches)
  cls.target,cls.p=w.build(cls.mem8,cls.mp)
 def test_only_four_words_and_stp_preserved(self):
  changed=[i for i,(a,b) in enumerate(zip(self.mem8,self.target)) if a!=b]
  self.assertTrue(changed);self.assertTrue(all(w.OFFSET<=i<w.OFFSET+8 for i in changed))
  self.assertEqual(self.mem8[:w.OFFSET],self.target[:w.OFFSET]);self.assertEqual(self.mem8[w.OFFSET+8:],self.target[w.OFFSET+8:])
  self.assertTrue(all(a&0x8000==b&0x8000 for a,b in zip(w.OLD,w.NEW)))
  start=w.OFFSET-12
  self.assertEqual(self.mem8[start:w.OFFSET],self.target[start:w.OFFSET]);self.assertEqual(self.mem8[w.OFFSET+8:start+512],self.target[w.OFFSET+8:start+512])
 def test_base_is_mem8_not_v011(self):
  self.assertEqual(self.p['base_target_sha256'],l.MEM8_SHA)
  self.assertNotEqual(self.p['base_target_sha256'],wstock.BASE_TARGET_SHA)
  self.assertEqual(self.p['schema'],w.SCHEMA)
 def test_reject_non_mem8_base(self):
  original=BOOT.read_bytes()
  with self.assertRaises((ValueError,AssertionError)):w.build(original,self.mp)
 def test_reject_arbitrary_or_stale_palette_and_data(self):
  for at in [w.OFFSET-2,w.OFFSET,w.OFFSET+8,0x22f0,0x800863ec-0x80030000+2048]:
   bad=bytearray(self.target);bad[at]^=1;p=copy.deepcopy(self.p);p['target_sha256']=l.sha(bad)
   with self.assertRaises((ValueError,AssertionError)):w.validate(bytes(bad),p)
  for key,value in [('address',w.ADDRESS+2),('new_words',list(w.NEW[:-1])+[0x8000]),('schema','unknown'),('base_target_sha256',wstock.BASE_TARGET_SHA)]:
   p=copy.deepcopy(self.p);p[key]=value
   with self.assertRaises((ValueError,AssertionError)):w.validate(self.target,p)
 def test_cross_contract_rejection(self):
  # The v011 contract must not admit the original-base profile and vice versa.
  with self.assertRaises((ValueError,AssertionError)):wstock.validate(self.target,self.p)
  pstock=copy.deepcopy(self.p);pstock['schema']=wstock.SCHEMA;pstock['base_target_sha256']=wstock.BASE_TARGET_SHA
  with self.assertRaises((ValueError,AssertionError)):w.validate(self.target,pstock)
if __name__=='__main__':unittest.main()
