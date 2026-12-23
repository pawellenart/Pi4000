#!/bin/sh
# Pi4000 v1.56: aga_keep_render_page (issue #27) on the PC.
set -e
cd "$(dirname "$0")"
R=../../../machine/core
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
gcc -O2 -w -o "$T/kp" keeppage_test.c $R/src/*.c -I$R/include -I$R/src
"$T/kp"
