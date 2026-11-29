#!/usr/bin/env bash
# Downloads the pinned packaging tools into build/tools (idempotent, cache friendly).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
source "$ROOT/tools/versions.env"
T="${TOOLS_DIR:-$ROOT/build/tools}"
mkdir -p "$T"

fetch_zip() { # name url sha256
    local zip="$T/$1.zip"
    if [ ! -f "$zip" ] || ! echo "$3  $zip" | sha256sum -c - >/dev/null 2>&1; then
        curl -fsSL --retry 4 -o "$zip" "$2"
        echo "$3  $zip" | sha256sum -c -
    fi
    rm -rf "$T/$1" && mkdir -p "$T/$1" && unzip -q -o "$zip" -d "$T/$1"
}

[ -x "$T/makerom/makerom" ] || fetch_zip makerom "$MAKEROM_URL" "$MAKEROM_SHA256"
[ -x "$T/bannertool/linux-x86_64/bannertool" ] || fetch_zip bannertool "$BANNERTOOL_URL" "$BANNERTOOL_SHA256"
chmod +x "$T/makerom/makerom" "$T/bannertool/linux-x86_64/bannertool"

if [ "$(git -C "$T/pycgfx" rev-parse HEAD 2>/dev/null || true)" != "$PYCGFX_COMMIT" ]; then
    rm -rf "$T/pycgfx"
    git init -q "$T/pycgfx"
    git -C "$T/pycgfx" fetch -q --depth 1 "$PYCGFX_REPO" "$PYCGFX_COMMIT"
    git -C "$T/pycgfx" checkout -q FETCH_HEAD
fi
CA="$ROOT/romfs/cacert.pem"
if [ ! -f "$CA" ] || ! echo "$CACERT_SHA256  $CA" | sha256sum -c - >/dev/null 2>&1; then
    curl -fsSL --retry 4 -o "$CA" "$CACERT_URL"
    echo "$CACERT_SHA256  $CA" | sha256sum -c -
fi
echo "tools ready in $T"
