#!/bin/sh
# Desktop tests: this firmware's pure code, then plinky-life's own harness for
# the shared headers. Run from anywhere.
set -e
root=$(cd "$(dirname "$0")/.." && pwd)
out=${TMPDIR:-/tmp}/oxi-life-test
mkdir -p "$out"

cc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I"$root/src" -I"$root/external/plinky-life/src" \
    "$root/test/test_main.c" "$root/src/engine.c" "$root/src/swing.c" \
    "$root/src/transport.c" "$root/src/record.c" "$root/src/params.c" \
    -DPK_HOST "$root/src/synth/pk.c" \
    -o "$out/test_main"

cc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -I"$root/src/mirror" \
    "$root/test/mirror_test.c" "$root/src/mirror/mirror_core.c" -o "$out/mirror_test"
"$out/mirror_test"
"$out/test_main"

cc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -I"$root/src/mirror" \
    "$root/test/mirror_test.c" "$root/src/mirror/mirror_core.c" -o "$out/mirror_test"
"$out/mirror_test"

if [ -f "$root/external/plinky-life/harness/build.sh" ]; then
    echo "plinky-life harness:"
    (cd "$root/external/plinky-life" && sh harness/build.sh)
fi
