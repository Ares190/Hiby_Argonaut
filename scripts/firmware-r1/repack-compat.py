#!/usr/bin/env python3
"""Add the release R1 compatibility metadata without changing any flash payload."""
from pathlib import Path
import datetime, importlib.util, json, os, shutil, subprocess, tempfile

source=Path('/source');out=Path('/output/firmware');image=out/'r1.upt'
spec=importlib.util.spec_from_file_location('verify',source/'scripts/verify-r1-upt.py')
v=importlib.util.module_from_spec(spec);spec.loader.exec_module(v)
old=json.loads((out/'firmware-report.json').read_text())
v.require(v.digest(image)==old['sha256'],'Candidate differs from the previous full rootfs verification')
v.require(old['rootfs_checked'],'Original full rootfs verification is required')
with tempfile.TemporaryDirectory(prefix='r1-compat-') as tmp:
 root=Path(tmp);tree=root/'iso';tree.mkdir();v.extract_iso(image,tree)
 for p in tree.rglob('*'):p.chmod(0o755 if p.is_dir() else 0o644)
 before={str(p.relative_to(tree)):v.digest(p) for p in tree.rglob('*') if p.is_file()}
 v.ota_images(tree)
 # ota_images reconstructs these outside ota_v0; never package these copies.
 (tree/'xImage').unlink();(tree/'rootfs.squashfs').unlink()
 (tree/'ota_v0/ota_compatibility.in').write_bytes(v.COMPATIBILITY)
 new=root/'r1.upt'
 subprocess.run(['genisoimage','-quiet','-o',str(new),'-J','-r',str(tree)],check=True)
 check=root/'check';check.mkdir();v.extract_iso(new,check)
 after={str(p.relative_to(check)):v.digest(p) for p in check.rglob('*') if p.is_file()}
 expected=dict(before);expected['ota_v0/ota_compatibility.in']=v.digest(tree/'ota_v0/ota_compatibility.in')
 v.require(after==expected,'Repack changed files other than compatibility metadata')
 images=v.ota_images(check)
 v.require(images==old['ota_images'],'Flash payloads changed')
 stamp=datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%dT%H%M%SZ')
 build=out/('compat-'+stamp);build.mkdir()
 shutil.copy2(image,build/'before-compat.upt')
 shutil.copy2(out/'firmware-report.json',build/'before-compat-report.json')
 report=dict(old);report.update(sha256=v.digest(new),size=new.stat().st_size,r1_compatibility_metadata=True,device_tested=False,compatibility_repack={'previous_image_sha256':old['sha256'],'payloads_identical':True,'rootfs_verification':'Inherited from the full verified build; every original ISO file and flash payload is byte-identical.'})
 shutil.copy2(new,build/'r1.upt')
 (build/'firmware-report.json').write_text(json.dumps(report,indent=2)+'\n')
 (build/'SHA256SUMS').write_text(report['sha256']+'  r1.upt\n')
 shutil.copy2(new,out/'r1.upt.pending');os.replace(out/'r1.upt.pending',image)
 for n in ('firmware-report.json','SHA256SUMS'):shutil.copy2(build/n,out/n)
 (out/'STATUS.json').write_text(json.dumps({'status':'compatibility-repacked-and-statically-verified','candidate_sha256':report['sha256'],'build_directory':build.name,'device_tested':False,'device_flashed':False},indent=2)+'\n')
 print('Verified compatibility repack:',image,'\nSHA256:',report['sha256'],'\nAll original ISO files and flash payloads are unchanged. No device was accessed.')
