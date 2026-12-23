#!/bin/sh
# Render the OLED and pads from the real UI code to a PNG.
# Usage: test/preview.sh [out.png]
set -e
root=$(cd "$(dirname "$0")/.." && pwd)
sdk=${OXI_ONE_SDK:-$root/../oxi-one-sdk}
out=${1:-${TMPDIR:-/tmp}/oxi-life-preview.png}
tmp=${TMPDIR:-/tmp}/oxi-life-preview
mkdir -p "$tmp"

cc -std=c11 -O1 -Wall -Wextra -Werror \
    -I"$root/src" -I"$root/src/mirror" -I"$root/external/plinky-life/src" \
    -I"$sdk/bsp/include" -I"$sdk/examples/common" \
    "$root/test/preview.c" "$root/src/engine.c" "$root/src/swing.c" \
    "$root/src/transport.c" "$root/src/params.c" "$root/src/gfx.c" \
    "$root/src/ui_input.c" "$root/src/ui_grid.c" "$root/src/ui_screen.c" \
    -DPK_HOST "$root/src/synth/pk.c" \
    -o "$tmp/preview"
"$tmp/preview" "$tmp/preview.ppm"
sips -s format png "$tmp/preview.ppm" --out "$out" >/dev/null
echo "$out"
