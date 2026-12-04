#!/bin/sh
# Build on Docker's case-sensitive Linux filesystem, never the macOS bind mount.
set -eu
SOURCE=/source/sonix-player
WORK=/work/sonix-player
mkdir -p "$WORK"
# Export the failing toolchain log so it can be inspected on the Mac.
on_exit() {
 code=$1
 if [ "$code" -ne 0 ]; then
  newest=$(ls -t "$WORK"/build_toolchain/*.log 2>/dev/null | head -n 1) || newest=
  if [ -n "$newest" ]; then
   cp "$newest" /output/toolchain-error.log || true
   if [ -n "${OUTPUT_UID:-}" ] && [ -n "${OUTPUT_GID:-}" ]; then
    chown "$OUTPUT_UID:$OUTPUT_GID" /output/toolchain-error.log || true
   fi
   echo 'Toolchain log: artifacts/sonix-zero-r1/toolchain-error.log' >&2
  fi
 fi
}
trap 'on_exit "$?"' 0
# Synchronize editable inputs only. Keep toolchain/build caches in the volume.
for item in src assets Makefile lv_conf.h rockboxdev launcher tools generate_compile_commands.py; do
 cp -a "$SOURCE/$item" "$WORK/"
done
for item in streaming-keys.key streaming-keys.ini; do
 if [ -f "$SOURCE/$item" ]; then cp -a "$SOURCE/$item" "$WORK/"; fi
done
# Reuse downloaded tarballs. Do not copy extracted sources from the Mac:
# case-sensitive names may already have been collapsed during extraction.
mkdir -p "$WORK/build_downloads"
if [ -d "$SOURCE/build_downloads" ]; then
 cp -an "$SOURCE/build_downloads/." "$WORK/build_downloads/"
fi
# LVGL is a dependency checkout, not a second copy of the Sonix repository.
if [ ! -d "$WORK/lvgl" ] && [ -d "$SOURCE/lvgl" ]; then
 cp -a "$SOURCE/lvgl" "$WORK/"
fi
cd "$WORK"
export RBDEV_DOWNLOAD="$WORK/build_downloads"
export RBDEV_BUILD="$WORK/build_toolchain"
export RBDEV_PLAYER_ONLY=1
# A previous full bootstrap may have failed at optional GLib after installing
# everything the player needs. Verify the actual compiler, C++ runtime, sysroot
# and ALSA by linking a MIPS program; do not run it on the build host.
player_toolchain_works() {
 cxx="$WORK/rockbox-toolchain/bin/mipsel-rockbox-linux-gnu-g++"
 [ -x "$cxx" ] || return 1
 "$cxx" -march=mips32r2 -mno-madd4 -mplt -x c++ - \
  -static-libstdc++ -static-libgcc -lasound -o /tmp/sonix-toolchain-probe <<'CPP'
#include <alsa/asoundlib.h>
#include <vector>
int main() {
    std::vector<int> values(1);
    snd_pcm_t *pcm = 0;
    return snd_pcm_open(&pcm, "null", SND_PCM_STREAM_PLAYBACK, 0) + values[0];
}
CPP
}
if [ ! -f rockbox-toolchain/.sonix-complete ] && player_toolchain_works; then
 echo 'GCC/C++/ALSA link check passed; optional GLib is not required by the player.'
 touch rockbox-toolchain/.sonix-complete
fi
if [ ! -f rockbox-toolchain/.sonix-complete ]; then
 # The observed failure happened after GCC stage1 and Linux headers succeeded.
 # Seed just those installed tools and headers; rebuild glibc from its archive.
 if [ ! -d rockbox-toolchain ] && \
    [ -f "$SOURCE/rockbox-toolchain/bin/mipsel-rockbox-linux-gnu-gcc" ] && \
    [ -f "$SOURCE/rockbox-toolchain/mipsel-rockbox-linux-gnu/sysroot/usr/include/linux/version.h" ] && \
    [ ! -e "$SOURCE/rockbox-toolchain/mipsel-rockbox-linux-gnu/sysroot/usr/lib/libc.so" ]; then
  echo 'Reusing GCC stage1 and Linux headers; restarting at glibc on Linux storage.'
  cp -a "$SOURCE/rockbox-toolchain" .
  touch rockbox-toolchain/.sonix-resume-glibc
 fi
 if [ -f rockbox-toolchain/.sonix-resume-glibc ]; then
  RBDEV_RESTART=glibc ./rockboxdev/rockboxdev.sh
 else
  ./rockboxdev/rockboxdev.sh
 fi
 player_toolchain_works || {
  echo 'Player toolchain link check failed.' >&2
  exit 1
 }
 touch rockbox-toolchain/.sonix-complete
 rm -f rockbox-toolchain/.sonix-resume-glibc
fi
sh /source/scripts/r1-builder/build.sh
