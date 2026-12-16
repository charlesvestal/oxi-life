#!/bin/sh
# Play the default scene through the synth on the desktop and write a WAV.
# Usage: test/render.sh [out.wav]
set -e
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-${TMPDIR:-/tmp}/oxi-life-render.wav}
tmp=${TMPDIR:-/tmp}/oxi-life-render
mkdir -p "$tmp"
cc -std=c11 -O2 -Wall -Wextra -Werror -DPK_HOST \
    -I"$root/src" -I"$root/external/plinky-life/src" \
    "$root/test/render.c" "$root/src/engine.c" "$root/src/swing.c" "$root/src/synth/pk.c" \
    -lm -o "$tmp/render"
"$tmp/render" "$out"
