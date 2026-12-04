#!/bin/bash
# Runs only in the local builder. Uses an isolated packer tree, never source assets.
set -euo pipefail
export LC_ALL=C
SOURCE=/source
PLAYER=/work/sonix-player
STAGE=$(mktemp -d /work/sonix-zero-firmware.XXXXXX)
cleanup() {
 code=$?
 if [ "$code" -ne 0 ]; then
  mkdir -p /output/firmware
  { printf 'Firmware build failed, exit %s. No new candidate was published.\n' "$code";
    for log in "$STAGE/original-verify.log" "$STAGE/packer.log" "$STAGE/verify.log"; do
     if [ -f "$log" ]; then printf '\n%s\n' "$(basename "$log")"; cat "$log"; fi
    done;
  } > /output/firmware/last-failure.log
  if [ -n "${OUTPUT_UID:-}" ] && [ -n "${OUTPUT_GID:-}" ]; then chown "$OUTPUT_UID:$OUTPUT_GID" /output/firmware/last-failure.log; fi
 fi
 rm -rf "$STAGE"
}
trap cleanup EXIT
PACKER=$STAGE/packer
mkdir -p "$PACKER/assets" "$PACKER/kernel"
# Refuse to package a previous dev artifact instead of the just-built player.
[ -x "$PLAYER/sonix_player" ] && [ -x "$PLAYER/sonix_launch" ]
cmp "$PLAYER/sonix_player" /output/sonix_player
READELF=$PLAYER/rockbox-toolchain/bin/mipsel-rockbox-linux-gnu-readelf
cd "$PLAYER"
make check-abi
python3 "$SOURCE/scripts/verify-r1-upt.py" /input/r1_original.upt --ota-only --report "$STAGE/original-ota-report.json" > "$STAGE/original-verify.log"
python3 - "$STAGE/original-ota-report.json" <<'PYBASE'
import json,sys
r=json.load(open(sys.argv[1]))
assert r['sha256']=='9aada81995d8d2b2ed80d6cf292c62bc5f0f705e51e4f69c7e766ee67536ba60','Unreviewed firmware base'
PYBASE
cp "$SOURCE/sonix-packer/sonix_firmware_packer.sh" "$PACKER/"
cp -a "$SOURCE/sonix-packer/assets/R1" "$PACKER/assets/"
cp "$SOURCE/sonix-packer/kernel/xImage-R1" "$PACKER/kernel/"
if [ -f "$SOURCE/sonix-packer/kernel/modules.builtin-R1" ]; then cp "$SOURCE/sonix-packer/kernel/modules.builtin-R1" "$PACKER/kernel/"; fi
cp /input/r1_original.upt "$PACKER/r1_original.upt"
cp "$PLAYER/sonix_player" "$PACKER/sonix_player"
cp "$PLAYER/sonix_launch" "$PACKER/sonix_launch"
cp "$SOURCE/scripts/firmware-r1/sonix_player.sh" "$PACKER/assets/R1/usr/bin/sonix_player.sh"
chmod 755 "$PACKER/assets/R1/usr/bin/sonix_player.sh"
cp "$SOURCE/scripts/firmware-r1/just-listen.jpeg" "$PACKER/assets/R1/etc/logo.jpeg"
cp "$SOURCE/scripts/firmware-r1/just-listen.jpeg" "$PACKER/assets/R1/etc/boot-logo/just-listen.jpeg"
python3 - "$PACKER" <<'PY'
from pathlib import Path
import sys
r=Path(sys.argv[1]);p=r/'assets/R1/etc/init.d/S11jpeg_display_shell';s=p.read_text()
old='logo=$LOGO_DIR/$theme-theme-$accent.jpeg'
assert s.count(old)==1,'Boot script format changed; refusing an unreviewed patch'
s=s.replace(old,'logo=$LOGO_DIR/just-listen.jpeg');p.write_text(s)
PY
# The existing model-specific packer supplies rootfs permissions, R1 modules,
# the original OTA envelope, and the same LZO/512-KiB/MD5 format as HiBy.
bash "$PACKER/sonix_firmware_packer.sh" > "$STAGE/packer.log" 2>&1 || { cat "$STAGE/packer.log" >&2; exit 1; }
python3 "$SOURCE/scripts/verify-r1-upt.py" "$PACKER/r1.upt" --require-compatibility \
 --expected-player "$PLAYER/sonix_player" --expected-launch "$PLAYER/sonix_launch" \
 --expected-launcher "$SOURCE/scripts/firmware-r1/sonix_player.sh" \
 --expected-assets "$PACKER/assets/R1" --expected-logo "$SOURCE/scripts/firmware-r1/just-listen.jpeg" \
 --expected-kernel "$SOURCE/sonix-packer/kernel/xImage-R1" --readelf "$READELF" \
 --report "$STAGE/firmware-report.json" > "$STAGE/verify.log" || { cat "$STAGE/verify.log" >&2; exit 1; }
python3 - "$STAGE" "$SOURCE" <<'PY'
from pathlib import Path
import hashlib,json,sys
r=Path(sys.argv[1]);source=Path(sys.argv[2])
a=json.loads((r/'original-ota-report.json').read_text());b=json.loads((r/'firmware-report.json').read_text())
assert a['ota_config_sha256']==b['ota_config_sha256'],'OTA config changed'
assert not b['bootloader_or_partition_payloads'] and b['rootfs_checked']
b['base_firmware_sha256']=a['sha256'];b['bootloader_compatibility']='Static uImage/OTA checks only; physical loader revision not read or tested.'
b['source_revision']='local nothing-design with uncommitted changes'
b['build_inputs']={str(p.relative_to(source)):hashlib.sha256(p.read_bytes()).hexdigest() for p in (source/'sonix-player/src').rglob('*') if p.is_file()}
(r/'firmware-report.json').write_text(json.dumps(b,indent=2)+'\n')
PY
# Publish only after all image checks pass. Previous builds remain available.
OUT=/output/firmware
BUILD=$OUT/build-$(date -u +%Y%m%dT%H%M%SZ)
mkdir -p "$BUILD" "$OUT/recovery/hiby-r1-1.6"
cp "$PACKER/r1.upt" "$BUILD/r1.upt"
cp "$STAGE/firmware-report.json" "$STAGE/original-ota-report.json" "$STAGE/packer.log" "$STAGE/verify.log" "$BUILD/"
cp /input/r1_original.upt "$OUT/recovery/hiby-r1-1.6/r1.upt"
(cd "$BUILD" && sha256sum r1.upt > SHA256SUMS)
(cd "$OUT/recovery/hiby-r1-1.6" && sha256sum r1.upt > SHA256SUMS)
cp "$BUILD/r1.upt" "$OUT/r1.upt.pending"
mv "$OUT/r1.upt.pending" "$OUT/r1.upt"
cp "$BUILD/firmware-report.json" "$BUILD/SHA256SUMS" "$OUT/"
python3 - "$OUT" "$BUILD" <<'PYSTATUS'
from pathlib import Path
import json,sys
out=Path(sys.argv[1]);build=Path(sys.argv[2]);report=json.loads((build/'firmware-report.json').read_text())
status={'status':'built-and-statically-verified','candidate_image_created':True,'candidate_sha256':report['sha256'],'build_directory':build.name,'rootfs_checked':True,'device_tested':False,'device_flashed':False}
(out/'STATUS.json').write_text(json.dumps(status,indent=2)+'\n')
PYSTATUS
if [ -n "${OUTPUT_UID:-}" ] && [ -n "${OUTPUT_GID:-}" ]; then chown -R "$OUTPUT_UID:$OUTPUT_GID" "$OUT"; fi
printf '\nVerified candidate: artifacts/sonix-zero-r1/firmware/r1.upt\n'
printf 'No device was accessed or flashed. Hardware testing is still required.\n'
