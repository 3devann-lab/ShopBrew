#!/usr/bin/env bash
# Full release build, run inside the devkitpro/devkitarm container (CI and local).
# Usage: tools/ci_build.sh [version]   e.g. tools/ci_build.sh 1.2.3
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
VERSION="${1:-1.0.0}"
IFS=. read -r MAJ MIN MIC <<< "${VERSION%%-*}"
MAJ=${MAJ:-1}; MIN=${MIN:-0}; MIC=${MIC:-0}

if ! command -v oggenc >/dev/null || ! python3 -c "import venv" 2>/dev/null; then
    apt-get update -qq
    apt-get install -y -qq --no-install-recommends python3-venv vorbis-tools unzip >/dev/null
fi
VENV="${VENV_DIR:-$ROOT/build/venv}"
[ -x "$VENV/bin/python" ] || python3 -m venv "$VENV"
"$VENV/bin/pip" install -q --disable-pip-version-check -r tools/requirements.txt

PYTHON="$VENV/bin/python" ./tools/build_assets.sh
make -j"$(nproc)" VERSION="$VERSION" VERSION_MAJOR="$MAJ" VERSION_MINOR="$MIN" VERSION_MICRO="$MIC" cia
mkdir -p dist
cp ShopBrew.cia ShopBrew.3dsx dist/
ls -la dist
