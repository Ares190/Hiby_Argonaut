#!/usr/bin/env python3
"""Read-only validation of a HiBy R1 OTA ISO and, optionally, its root filesystem."""
import argparse
import hashlib
import json
import math
from pathlib import Path, PurePosixPath
import re
import shutil
import struct
import subprocess
import tempfile
import zlib

CHUNK=524288
LIMITS={'kernel':0x500000,'rootfs':0x2d00000}
COMPATIBILITY=b'compatibility=hiby_r1_x1600_auto_rf_auto\n'

def digest(path,kind='sha256'):
    h=hashlib.new(kind)
    with open(path,'rb') as f:
        for b in iter(lambda:f.read(1024*1024),b''):h.update(b)
    return h.hexdigest()

def require(ok,message):
    if not ok:raise ValueError(message)

def run(args):return subprocess.check_output([str(x) for x in args],stderr=subprocess.STDOUT,text=True)

def extract_iso(image,dest):
    if shutil.which('bsdtar'):
        listing=run(['bsdtar','-tf',image]).splitlines()
        for name in listing:
            p=PurePosixPath(name)
            require(not p.is_absolute() and '..' not in p.parts,'Unsafe ISO path: '+name)
            require(str(p) in ('.','ota_v0','ota_config.in') or (len(p.parts)==2 and p.parts[0]=='ota_v0'),'Unexpected ISO path: '+name)
        run(['bsdtar','-xf',image,'-C',dest])
    else:
        tool=shutil.which('7z') or shutil.which('7zz')
        require(tool,'Install 7z or bsdtar to inspect the ISO')
        listing=run([tool,'l','-slt',image]).split('----------',1)[-1]
        for name in re.findall(r'^Path = (.+)$',listing,re.M):
            p=PurePosixPath(name)
            require(not p.is_absolute() and '..' not in p.parts,'Unsafe ISO path: '+name)
            require(str(p) in ('.','ota_v0','ota_config.in') or (len(p.parts)==2 and p.parts[0]=='ota_v0'),'Unexpected ISO path: '+name)
        run([tool,'x','-y','-o'+str(dest),image])
    require((dest/'ota_v0/ota_v0.ok').is_file(),'Missing ota_v0.ok')
    for p in dest.rglob('*'):require(not p.is_symlink(),'Symlink in OTA ISO: '+str(p))

def uimage_report(path):
    data=path.read_bytes();require(len(data)>=64,'Truncated uImage')
    magic,hcrc,stamp,size,load,entry,dcrc,os_,arch,type_,compression,name=struct.unpack('>7I4B32s',data[:64])
    require(magic==0x27051956,'Kernel is not a legacy uImage')
    header=bytearray(data[:64]);header[4:8]=bytes(4)
    require(zlib.crc32(header)&0xffffffff==hcrc,'uImage header CRC mismatch')
    require(size==len(data)-64 and zlib.crc32(data[64:])&0xffffffff==dcrc,'uImage payload CRC/size mismatch')
    require((os_,arch,type_)==(5,5,2),'Kernel must be Linux/MIPS/kernel')
    return {'name':name.split(bytes(1))[0].decode('ascii','replace'),'size':size,'load':hex(load),'entry':hex(entry),'compression':compression,'header_crc_valid':True,'data_crc_valid':True}

def ota_images(tree):
    entries=[];entry={}
    for line in (tree/'ota_v0/ota_update.in').read_text().splitlines()+['']:
        line=line.strip()
        if not line:
            if 'ota_version' in entry:require(entry=={'ota_version':'0'},'Unsupported OTA version')
            if 'img_name' in entry:entries.append(entry)
            entry={};continue
        require('=' in line,'Malformed OTA manifest')
        key,value=line.split('=',1)
        require(key not in entry,'Duplicate manifest key: '+key)
        entry[key]=value
    require(len(entries)==2,'Expected exactly kernel and rootfs, no bootloader/partition writes')
    require({(e.get('img_type'),e.get('img_name')) for e in entries}=={('kernel','xImage'),('rootfs','rootfs.squashfs')},'Unexpected OTA targets')
    reports=[];allowed={'ota_update.in','ota_v0.ok'}
    compatibility=tree/'ota_v0/ota_compatibility.in'
    if compatibility.exists():
        require(compatibility.read_bytes()==COMPATIBILITY,'Invalid R1 compatibility metadata')
        allowed.add('ota_compatibility.in')
    for e in entries:
        require(set(e)=={'img_type','img_name','img_size','img_md5'},'Unexpected manifest fields')
        name=e['img_name'];size=int(e['img_size']);whole=e['img_md5']
        require(re.fullmatch('[a-f0-9]{32}',whole),'Invalid whole-image MD5')
        require(0<size<=LIMITS[e['img_type']],'Image exceeds partition: '+name)
        folder=tree/'ota_v0';chunks=sorted(folder.glob(name+'.[0-9][0-9][0-9][0-9].*'))
        require(len(chunks)==math.ceil(size/CHUNK),'Missing or extra chunks: '+name)
        lists=list(folder.glob('ota_md5_'+name+'.*'));require(len(lists)==1,'Ambiguous MD5 list: '+name)
        require(lists[0].name=='ota_md5_'+name+'.'+whole,'MD5-list filename mismatch')
        hashes=lists[0].read_text().splitlines();require(len(hashes)==len(chunks),'MD5-list length mismatch')
        allowed.update(c.name for c in chunks);allowed.add(lists[0].name)
        previous=whole;joined=tree/name
        with joined.open('wb') as out:
            for i,c in enumerate(chunks):
                require(c.name==f'{name}.{i:04d}.{previous}','Broken chunk chain: '+c.name)
                data=c.read_bytes();require(len(data)==min(CHUNK,size-i*CHUNK),'Bad chunk size: '+c.name)
                previous=hashlib.md5(data).hexdigest();require(previous==hashes[i].strip(),'Chunk checksum mismatch: '+c.name);out.write(data)
        require(joined.stat().st_size==size and digest(joined,'md5')==whole,'Joined image mismatch: '+name)
        reports.append({'name':name,'type':e['img_type'],'size':size,'md5':whole,'sha256':digest(joined),'chunks':len(chunks)})
    require({p.name for p in (tree/'ota_v0').iterdir()}==allowed,'Unexpected payload or leftover in OTA directory')
    root=(tree/'rootfs.squashfs').read_bytes()[:96]
    require(root[:4]==b'hsqs' and struct.unpack_from('<H',root,28)[0]==4,'Not SquashFS v4')
    require(struct.unpack_from('<H',root,20)[0]==3,'Rootfs must use LZO for this kernel')
    require(struct.unpack_from('<Q',root,40)[0]<=(tree/'rootfs.squashfs').stat().st_size,'Invalid SquashFS size')
    return reports

def rooted(root,absolute):
    parts=list(PurePosixPath(absolute).parts);parts=[p for p in parts if p!='/'];done=[];hops=0
    while parts:
        p=parts.pop(0)
        if p in ('','.'):continue
        if p=='..':
            require(bool(done),'Symlink escapes rootfs');done.pop();continue
        candidate=root.joinpath(*done,p)
        if candidate.is_symlink():
            hops+=1;require(hops<40,'Symlink loop')
            target=candidate.readlink();t=PurePosixPath(str(target))
            if t.is_absolute():done=[]
            parts=[q for q in t.parts if q!='/']+parts
        else:done.append(p)
    return root.joinpath(*done)

def elf_info(path):
    data=path.read_bytes()[:52]
    require(data[:6]==b'\x7fELF\x01\x01' and len(data)==52,'Not ELF32 little endian: '+str(path))
    require(struct.unpack_from('<H',data,18)[0]==8,'Not MIPS: '+str(path))
    require(struct.unpack_from('<H',data,16)[0]==2,'Not an executable ELF: '+str(path))

def rootfs_report(tree,args):
    require(shutil.which('unsquashfs'),'unsquashfs is required for rootfs verification')
    root=tree/'root';run(['unsquashfs','-no-progress','-d',root,tree/'rootfs.squashfs'])
    player=root/'usr/bin/sonix_player';elf_info(player)
    require(args.expected_player and digest(player)==digest(args.expected_player),'Embedded player differs from the checked build')
    script=root/'usr/bin/sonix_player.sh';init=root/'etc/init.d/S92_03_start_music_player'
    require(script.is_file() and script.stat().st_mode&0o111,'Launcher is not executable')
    require(init.is_file() and init.stat().st_mode&0o111,'Init is not executable')
    require('/usr/bin/sonix_player.sh' in init.read_text(),'Init does not start Sonix')
    require(args.expected_launcher and script.read_bytes()==args.expected_launcher.read_bytes(),'Unexpected launcher')
    for forbidden in ('/mnt/sd_0','/dev/mmcblk','/tmp/sonix_player','copy-from-sd0'):
        require(forbidden not in script.read_text(),'SD-dependent launcher: '+forbidden)
    require('/usr/bin/sonix_player' in script.read_text(),'Missing internal launch target')
    launch=root/'usr/bin/sonix_launch';elf_info(launch)
    if args.expected_launch:require(digest(launch)==digest(args.expected_launch),'Supervisor mismatch')
    require(launch.stat().st_mode&0o111,'Supervisor is not executable')
    resources=root/'usr/resource/sonix';info=json.loads((resources/'components/system-info.json').read_text())
    require(info.get('device-name')=='HiBy R1','Wrong device-name in image')
    checked=0
    require(args.expected_assets,'Expected asset tree required')
    for source in (args.expected_assets/'usr/resource/sonix').rglob('*'):
        if not source.is_file() or source.name in ('.DS_Store','system-info.json','streaming-keys.ini') or source.name.startswith('._'):continue
        target=root/source.relative_to(args.expected_assets)
        require(target.is_file() and digest(target)==digest(source),'Missing/changed resource: '+str(source.relative_to(args.expected_assets)))
        checked+=1
    for name in ('default.otf','bold.otf'):
        require((resources/'fonts'/name).is_file(),'Missing font '+name)
    for name in ('etc/logo.jpeg','etc/boot-logo/just-listen.jpeg'):
        p=root/name;require(p.is_file() and args.expected_logo and digest(p)==digest(args.expected_logo),'Boot logo mismatch: '+name)
    boot=(root/'etc/init.d/S11jpeg_display_shell').read_text()
    require('/etc/boot-logo' in boot and 'just-listen.jpeg' in boot,'Boot init does not select embedded logo')
    require('copy-from-sd0' not in boot,'Boot logo depends on dev flag')
    readelf=args.readelf or shutil.which('readelf')
    require(readelf,'readelf is required')
    program=run([readelf,'-l',player]);require('Requesting program interpreter: /lib/ld.so.1' in program,'Unexpected ELF interpreter')
    deps=re.findall(r'\(NEEDED\).*\[(.*?)\]',run([readelf,'-d',player]));providers={}
    for dep in deps+['ld.so.1']:
        lib=next((rooted(root,d+'/'+dep) for d in ('/lib','/usr/lib') if rooted(root,d+'/'+dep).is_file()),None)
        require(lib is not None,'Missing runtime library '+dep);providers[dep]=lib
    needs=run([readelf,'--version-info',player]);current=None;required={}
    for line in needs.splitlines():
        m=re.search(r'File: (\S+)',line)
        if m:current=m.group(1)
        m=re.search(r'Name: (GLIBC_[0-9.]+)',line)
        if m and current:required.setdefault(current,set()).add(m.group(1))
    for dep,versions in required.items():
        require(dep in providers,'Missing version provider '+dep)
        definitions=run([readelf,'--version-info',providers[dep]]).split('Version needs section',1)[0]
        available=set(re.findall(r'Name: (GLIBC_[0-9.]+)',definitions))
        require(versions<=available,'Unavailable ABI versions in '+dep+': '+str(versions-available))
    if args.expected_kernel:require(digest(tree/'xImage')==digest(args.expected_kernel),'Kernel mismatch')
    return {'device':info,'player_sha256':digest(player),'supervisor_sha256':digest(launch),'resources_verified':checked,'dependencies':deps,'glibc_versions':{k:sorted(v) for k,v in required.items()},'startup':'internal /usr/bin/sonix_player; no microSD or Developer Mode condition','rootfs_compression':'lzo','boot_logo':'embedded JUST LISTEN; existing user custom-logo preference still takes precedence'}

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('image',type=Path);p.add_argument('--ota-only',action='store_true');p.add_argument('--report',type=Path)
    for option in ('player','launch','launcher','assets','logo','kernel'):p.add_argument('--expected-'+option,type=Path)
    p.add_argument('--readelf');p.add_argument('--require-compatibility',action='store_true');a=p.parse_args()
    try:
        require(a.image.is_file(),'Firmware input missing: '+str(a.image))
        with tempfile.TemporaryDirectory(prefix='sonix-r1-verify-') as tmp:
            tree=Path(tmp);extract_iso(a.image.resolve(),tree);images=ota_images(tree)
            compatibility=(tree/'ota_v0/ota_compatibility.in').is_file()
            if a.require_compatibility:require(compatibility,'Missing R1 compatibility metadata')
            report={'image':a.image.name,'size':a.image.stat().st_size,'sha256':digest(a.image),'ota_images':images,'kernel_uimage':uimage_report(tree/'xImage'),'ota_config_sha256':digest(tree/'ota_config.in'),'bootloader_or_partition_payloads':False,'rootfs_checked':not a.ota_only,'device_tested':False,'r1_compatibility_metadata':compatibility}
            if not a.ota_only:report.update(rootfs_report(tree,a))
        if a.report:a.report.parent.mkdir(parents=True,exist_ok=True);a.report.write_text(json.dumps(report,indent=2)+'\n')
        print(json.dumps(report,indent=2))
    except (ValueError,OSError,subprocess.CalledProcessError) as e:
        raise SystemExit('Firmware verification FAILED: '+str(e))
if __name__=='__main__':main()
