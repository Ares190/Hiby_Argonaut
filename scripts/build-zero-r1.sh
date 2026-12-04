#!/bin/sh
# Local build in Docker's Linux VM on macOS/Apple Silicon; no remote CI/repository.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
if ! command -v docker >/dev/null 2>&1; then
 echo 'Cannot build: Docker is not installed. Start Docker Desktop, then rerun this script.' >&2
 exit 1
fi
if ! docker info >/dev/null 2>&1; then
 echo 'Cannot access Docker. It may be stopped, or this session may lack socket permissions.' >&2
 docker info >&2 || true
 exit 1
fi
if [ "${1:-}" = "--check" ]; then
 echo 'Docker is available. The first build also requires internet for dependencies.'
 exit 0
fi
if [ "$#" -gt 0 ]; then
 echo "Usage: $0 [--check]" >&2
 exit 2
fi
docker build -t sonix-zero-r1-builder:local "$ROOT/scripts/r1-builder"
# The Mac source mount is read-only. All compilation uses Linux storage so
# glibc's .os and .oS files stay distinct on default case-insensitive macOS.
mkdir -p "$ROOT/artifacts/sonix-zero-r1"
docker volume create sonix-zero-r1-work-v1 >/dev/null
docker run --rm \
 -e JOBS="${JOBS:-2}" -e OUTPUT_UID="$(id -u)" -e OUTPUT_GID="$(id -g)" \
 --mount "type=volume,source=sonix-zero-r1-work-v1,target=/work" \
 --mount "type=bind,source=$ROOT,target=/source,readonly" \
 --mount "type=bind,source=$ROOT/artifacts/sonix-zero-r1,target=/output" \
 sonix-zero-r1-builder:local sh /source/scripts/r1-builder/prepare.sh
