#!/bin/sh
# Runs inside the local Linux builder. Never accesses a device or firmware packer.
set -eu
cd /work/sonix-player
JOBS=${JOBS:-2}
case "$JOBS" in ''|*[!0-9]*|0) echo 'JOBS must be a positive integer' >&2; exit 2;; esac
# Keep download caches when bootstrapping succeeds (upstream deletes ./tmp).
export RBDEV_DOWNLOAD="$PWD/build_downloads"
export RBDEV_BUILD="$PWD/build_toolchain"
make target -j"$JOBS"
READELF="$PWD/rockbox-toolchain/bin/mipsel-rockbox-linux-gnu-readelf"
[ -x "$READELF" ] || { echo 'Missing readelf; refusing to package an unchecked file.' >&2; exit 1; }
HEADER=$("$READELF" -h sonix_player)
printf '%s\n' "$HEADER" | grep -Eq 'Class:.*ELF32'
printf '%s\n' "$HEADER" | grep -Eq 'Data:.*little endian'
printf '%s\n' "$HEADER" | grep -Eq 'Machine:.*MIPS'
make check-abi
DEST=/output
mkdir -p "$DEST"
# Only publish after successful link and ABI/architecture checks.
cp sonix_player "$DEST/sonix_player"
chmod 755 "$DEST/sonix_player"
"$READELF" -h -l -d sonix_player > "$DEST/elf-report.txt"
"$READELF" --dyn-syms -W sonix_player > "$DEST/dynamic-symbols.txt"
cd "$DEST"
sha256sum sonix_player > SHA256SUMS
printf '%s\n' 'Build and ABI checks passed. Device testing is still required.'
if [ -n "${OUTPUT_UID:-}" ] && [ -n "${OUTPUT_GID:-}" ]; then
 chown "$OUTPUT_UID:$OUTPUT_GID" sonix_player elf-report.txt dynamic-symbols.txt SHA256SUMS
fi
printf '%s\n' 'artifacts/sonix-zero-r1/sonix_player'
