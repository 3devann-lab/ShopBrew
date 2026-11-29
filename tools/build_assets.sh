#!/usr/bin/env bash
# Regenerates every derived asset from source: model, banner, icon, sprites, audio.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
T="${TOOLS_DIR:-$ROOT/build/tools}"
PY="${PYTHON:-python3}"
B="$ROOT/build/assets"
mkdir -p "$B"

"$ROOT/tools/fetch_tools.sh"
"$PY" "$ROOT/tools/model/gen_bag.py" --build "$B"
"$PY" "$ROOT/tools/gfx/gen_images.py"
"$PY" "$ROOT/tools/audio/gen_audio.py"

PYCGFX_DIR="$T/pycgfx" "$PY" "$ROOT/tools/banner/run_pycgfx.py" "$B/banner.gltf" "$B/banner.cgfx"
size=$(stat -c %s "$B/banner.cgfx")
BT="$T/bannertool/linux-x86_64/bannertool"
# The 3D CGFX banner froze the HOME Menu on real hardware, so it is opt-in until it is
# verified on a console: BANNER_3D=1 ./tools/build_assets.sh
if [ "${BANNER_3D:-0}" = 1 ] && [ "$size" -le 524288 ]; then
    "$BT" makebanner -ci "$B/banner.cgfx" -a "$B/jingle.wav" -o "$B/banner.bnr"
    echo "EXPERIMENTAL 3D CGFX banner: $size bytes"
else
    echo "flat banner (3D CGFX banner is experimental, set BANNER_3D=1 to use it)"
    "$BT" makebanner -i "$ROOT/assets/images/banner_flat.png" -a "$B/jingle.wav" -o "$B/banner.bnr"
fi
"$BT" makesmdh -s "ShopBrew" -l "Homebrew app store & title manager" -p "ShopBrew" \
    -i "$ROOT/assets/images/icon.png" -o "$B/icon.smdh"
