#!/bin/sh
# Repack the verified image only; no toolchain build, card writes, or flashing.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
if ! docker info >/dev/null 2>&1; then
 echo 'Run this script in Mac Terminal with Docker Desktop running.' >&2
 exit 1
fi
docker run --rm \
 --mount "type=bind,source=$ROOT,target=/source,readonly" \
 --mount "type=bind,source=$ROOT/artifacts/sonix-zero-r1,target=/output" \
 sonix-zero-r1-firmware-builder:local python3 /source/scripts/firmware-r1/repack-compat.py
