#!/bin/sh
# Build and verify a local internal-flash image. Never mounts or writes a player.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BASE=${1:-"$ROOT/artifacts/sonix-zero-r1/firmware-input/r1_original.upt"}
[ "$#" -le 1 ] || { echo "Usage: $0 [original-HiBy-R1.upt]" >&2; exit 2; }
[ -f "$BASE" ] || { echo "Original HiBy R1 firmware not found: $BASE" >&2; exit 1; }
BASE=$(python3 -c 'from pathlib import Path; import sys; print(Path(sys.argv[1]).resolve())' "$BASE")
python3 - "$BASE" <<'PYBASE'
from pathlib import Path
import hashlib,sys
p=Path(sys.argv[1]);sha=hashlib.sha256(p.read_bytes()).hexdigest()
expected='9aada81995d8d2b2ed80d6cf292c62bc5f0f705e51e4f69c7e766ee67536ba60'
if sha!=expected:raise SystemExit('Refusing an unreviewed base image. Expected official HiBy R1 1.6 SHA256 '+expected+', received '+sha)
print('Verified original HiBy R1 1.6:',sha)
PYBASE
if ! docker info >/dev/null 2>&1; then
 echo 'Cannot access Docker from this session. Run this same script in the Mac Terminal with Docker Desktop running.' >&2
 exit 1
fi
# Save the current dev binary before the usual target build replaces it.
python3 - "$ROOT" <<'PY'
from pathlib import Path
import hashlib,shutil,sys,json
r=Path(sys.argv[1]);out=r/'artifacts/sonix-zero-r1';p=out/'sonix_player'
if p.is_file():
 sha=hashlib.sha256(p.read_bytes()).hexdigest();b=out/'backups'/('before-internal-firmware-'+sha[:12]);b.mkdir(parents=True,exist_ok=True)
 for name in ('sonix_player','SHA256SUMS','elf-report.txt','dynamic-symbols.txt'):
  if (out/name).exists() and not (b/name).exists():shutil.copy2(out/name,b/name)
 if not (b/'backup.json').exists():(b/'backup.json').write_text(json.dumps({'binary_sha256':sha,'binary_size':p.stat().st_size},indent=2)+'\n')
 print('Preserved current binary:',b)
PY
"$ROOT/scripts/build-zero-r1.sh"
docker build -t sonix-zero-r1-firmware-builder:local "$ROOT/scripts/firmware-r1"
docker run --rm \
 -e OUTPUT_UID="$(id -u)" -e OUTPUT_GID="$(id -g)" \
 --mount "type=volume,source=sonix-zero-r1-work-v1,target=/work" \
 --mount "type=bind,source=$ROOT,target=/source,readonly" \
 --mount "type=bind,source=$BASE,target=/input/r1_original.upt,readonly" \
 --mount "type=bind,source=$ROOT/artifacts/sonix-zero-r1,target=/output" \
 sonix-zero-r1-firmware-builder:local bash /source/scripts/firmware-r1/pack.sh
