#!/bin/sh
# Pi4000 v1.52: C:CPUSpeed as it ships (image/hdd/tools/cpuspeed/CPUSpeed) on Musashi.
# Needs: gcc, m68k-linux-gnu-*, python3, git.
set -e
here=$(cd "$(dirname "$0")" && pwd)
top=$here/../../..
w=${TMPDIR:-/tmp}/pi4000-cpuspeed
rm -rf "$w"; mkdir -p "$w"
m=${TMPDIR:-/tmp}/pi4000-m68k
mkdir -p "$m"
[ -d "$m/musashi" ] || git clone -q --depth 1 https://github.com/kstenerud/Musashi "$m/musashi"
if [ ! -f "$m/musashi/m68kops.c" ]; then (cd "$m/musashi" && gcc -o m68kmake m68kmake.c && ./m68kmake . m68k_in.c >/dev/null); fi
(cd "$top/tools/cpuspeed" && ./build.sh >/dev/null 2>&1)
M=$m/musashi
gcc -O1 -g -w -DM68K_ILLG_HAS_CALLBACK=M68K_OPT_ON -I"$M" -I"$top/machine/arm" -o "$w/bench" \
    "$here/bench.c" "$M/m68kcpu.c" "$M/m68kops.c" "$M/m68kdasm.c" "$M/softfloat/softfloat.c" -lm
"$w/bench" "$top/image/hdd/tools/cpuspeed/CPUSpeed"
