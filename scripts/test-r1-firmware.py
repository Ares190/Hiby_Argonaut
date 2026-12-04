#!/usr/bin/env python3
"""Checks the real official OTA and rejects corruption, wrong targets, and bad kernels."""
import importlib.util
from pathlib import Path
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('verify',ROOT/'scripts/verify-r1-upt.py')
v=importlib.util.module_from_spec(spec);spec.loader.exec_module(v)
BASE=ROOT/'artifacts/sonix-zero-r1/firmware-input/r1_original.upt'

class FirmwareChecks(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
  cls.temp=tempfile.TemporaryDirectory();cls.tree=Path(cls.temp.name)
  v.extract_iso(BASE,cls.tree)
  for p in cls.tree.rglob('*'):p.chmod(0o700 if p.is_dir() else 0o600)
 @classmethod
 def tearDownClass(cls):cls.temp.cleanup()
 def test_official_package(self):
  self.assertEqual(v.digest(BASE),'9aada81995d8d2b2ed80d6cf292c62bc5f0f705e51e4f69c7e766ee67536ba60')
  images=v.ota_images(self.tree);self.assertEqual([x['chunks'] for x in images],[8,72])
 def test_release_compatibility_is_accepted(self):
  p=self.tree/'ota_v0/ota_compatibility.in';p.write_bytes(v.COMPATIBILITY)
  try:self.assertEqual(len(v.ota_images(self.tree)),2)
  finally:p.unlink()
 def test_wrong_compatibility_is_refused(self):
  p=self.tree/'ota_v0/ota_compatibility.in';p.write_bytes(b'compatibility=wrong-device\n')
  try:
   with self.assertRaisesRegex(ValueError,'compatibility'):v.ota_images(self.tree)
  finally:p.unlink()
 def test_corrupted_chunk_is_refused(self):
  chunk=next((self.tree/'ota_v0').glob('xImage.0000.*'));original=chunk.read_bytes()
  try:
   data=bytearray(original);data[100]^=1;chunk.write_bytes(data)
   with self.assertRaisesRegex(ValueError,'checksum'):v.ota_images(self.tree)
  finally:chunk.write_bytes(original)
 def test_wrong_flash_target_is_refused(self):
  p=self.tree/'ota_v0/ota_update.in';original=p.read_bytes()
  try:
   p.write_text(original.decode().replace('img_type=kernel','img_type=bootloader'))
   with self.assertRaisesRegex(ValueError,'targets'):v.ota_images(self.tree)
  finally:p.write_bytes(original)
 def test_unsupported_ota_version_is_refused(self):
  p=self.tree/'ota_v0/ota_update.in';original=p.read_bytes()
  try:
   p.write_text(original.decode().replace('ota_version=0','ota_version=1'))
   with self.assertRaisesRegex(ValueError,'OTA version'):v.ota_images(self.tree)
  finally:p.write_bytes(original)
 def test_unreferenced_bootloader_is_refused(self):
  p=self.tree/'ota_v0/u-boot.bin';p.write_bytes(b'unknown')
  try:
   with self.assertRaisesRegex(ValueError,'Unexpected payload'):v.ota_images(self.tree)
  finally:p.unlink()
 def test_kernel_crc_is_checked(self):
  p=self.tree/'bad-kernel';data=bytearray((ROOT/'sonix-packer/kernel/xImage-R1').read_bytes());data[-1]^=1;p.write_bytes(data)
  with self.assertRaisesRegex(ValueError,'CRC'):v.uimage_report(p)
 def test_sonix_kernel_matches_loader_format(self):
  r=v.uimage_report(ROOT/'sonix-packer/kernel/xImage-R1')
  self.assertEqual((r['load'],r['entry']),('0x80f00000','0x80f00000'))
 def test_root_relative_symlinks(self):
  r=self.tree/'fake-root';(r/'lib').mkdir(parents=True,exist_ok=True);(r/'usr/lib').mkdir(parents=True,exist_ok=True)
  (r/'usr/lib/provider.so').write_bytes(b'provider')
  link=r/'lib/test.so'
  if not link.is_symlink():link.symlink_to('/usr/lib/provider.so')
  self.assertEqual(v.rooted(r,'/lib/test.so'),r/'usr/lib/provider.so')

if __name__=='__main__':unittest.main(verbosity=2)
