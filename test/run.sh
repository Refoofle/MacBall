#!/bin/bash
# For developers: runs the tests. Not part of building or installing.
set -euo pipefail
cd "$(dirname "$0")/.."
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
clang -std=gnu11 -O1 src/ball.c test/test_ball.c -lm -o "$T/a"
"$T/a"
clang -std=gnu11 -O1 src/settings.c src/click.c src/learn.c test/test_settings.c -lm -o "$T/b"
"$T/b"
clang -std=gnu11 -O1 src/motion.c test/test_motion.c -lm -o "$T/d"
"$T/d"
clang -std=gnu11 -O1 -D_GNU_SOURCE src/guard.c test/test_guard.c -lpthread -o "$T/c"
"$T/c"
