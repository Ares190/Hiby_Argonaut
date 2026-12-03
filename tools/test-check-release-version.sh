#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
CHECK="$ROOT/tools/check-release-version.sh"
TMP=${TMPDIR:-/tmp}/test-check-release-version.$$
mkdir -p "$TMP"
trap 'rm -rf "$TMP"' EXIT

fail() { echo "test-check-release-version: $*" >&2; exit 1; }

write_json() {
    cat > "$TMP/system-info.json"
}

expect_ok() {
    name=$1
    shift
    if ! env "$@" sh "$CHECK" "$TMP/system-info.json"; then
        fail "$name: expected success"
    fi
}

expect_fail() {
    name=$1
    shift
    if env "$@" sh "$CHECK" "$TMP/system-info.json" >/dev/null 2>&1; then
        fail "$name: expected failure"
    fi
}

write_json <<'EOF'
{
  "device-name": "HiBy R1",
  "OS_version": "1.3.1",
  "build_version": "030920262043"
}
EOF

expect_ok "clean release"
expect_ok "matching tag" RELEASE_TAG=v1.3.1
expect_fail "wrong tag" RELEASE_TAG=v1.3.2

write_json <<'EOF'
{"device-name":"HiBy R1","OS_version":"1.3.1-dev","build_version":"dev-abc"}
EOF
expect_fail "development version"

write_json <<'EOF'
{"device-name":"HiBy R1","OS_version":"1.3","build_version":"x"}
EOF
expect_fail "non strict semver"

write_json <<'EOF'
{"device-name":"HiBy R1","OS_version":"1.3.1","build_version":""}
EOF
expect_fail "empty build"

write_json <<'EOF'
{"device-name":"HiBy R1","OS_version":"1.3.1","build_version":"unknown"}
EOF
expect_fail "unknown build"

write_json <<'EOF'
{"device-name":"","OS_version":"1.3.1","build_version":"x"}
EOF
expect_fail "empty device"

echo "test-check-release-version: ok"
