#!/bin/bash
# Compile and launch the host with empty guest tables. No game data needed.
set -euo pipefail
cd "$(dirname "$0")/../.."
[[ $(uname -sm) == "Darwin arm64" ]] || { echo "Requires Apple Silicon" >&2; exit 1; }
export ATIV_MAC_TOOLCHAIN=${ATIV_MAC_TOOLCHAIN:-$HOME/toolchains/ativ-mac}
bash runtime/platform/macos/check-toolchain.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/probe.c" <<'C'
#include "rt.h"
GuestFn recomp_lookup(uint32_t addr) { return 0; }
const char *recomp_import_name(uint32_t addr) { return 0; }
C
.venv/bin/python runtime/build.py "$tmp/probe" "$tmp/host"
lipo -verify_arch arm64 "$tmp/host"
cd "$tmp"
status=0
"$tmp/host" > "$tmp/output" 2>&1 || status=$?
cat "$tmp/output"
[[ $status == 1 ]] && grep -q '^usage: .*<image.img>' "$tmp/output" || exit 1
echo "Native host reached argument validation"
