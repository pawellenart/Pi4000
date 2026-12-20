#!/bin/sh
# Pi4000: a demo or game on the PC - Musashi + Pi4000's chipset core
# (machine/core) + CIAs + floppy, frames as PPM/PNG. Needs gcc, git, python3-PIL.
#   run.sh disk.adf [frames] [every] [first]
set -e
here=$(cd "$(dirname "$0")" && pwd)
top=$here/../../..
m=${TMPDIR:-/tmp}/pi4000-m68k
w=${TMPDIR:-/tmp}/pi4000-demo
mkdir -p "$m" "$w"
[ -d "$m/musashi" ] || git clone -q --depth 1 https://github.com/kstenerud/Musashi "$m/musashi"
if [ ! -f "$m/musashi/m68kops.c" ]; then (cd "$m/musashi" && gcc -o m68kmake m68kmake.c && ./m68kmake . m68k_in.c >/dev/null); fi
M=$m/musashi
gcc -O2 -w -DFRF_VIRTUAL_AGA=1 -DM68K_INSTRUCTION_HOOK=M68K_OPT_SPECIFY_HANDLER -DM68K_INSTRUCTION_CALLBACK\(pc\)=demo_instr_hook\(pc\) -I"$M" -I"$top/machine/core/include" -I"$top/machine/core/src" \
    -o "$w/demo_bench" "$here/demo_bench.c" "$top"/machine/core/src/*.c \
    "$M/m68kcpu.c" "$M/m68kops.c" "$M/m68kdasm.c" "$M/softfloat/softfloat.c" -lm
rm -rf "$w/out"; mkdir -p "$w/out"
"$w/demo_bench" "$1" "$w/out" ${2:-1500} ${3:-50} ${4:-0}
python3 - "$w/out" <<'PY'
import sys, glob
from PIL import Image
for p in sorted(glob.glob(sys.argv[1] + "/*.ppm")):
    Image.open(p).save(p[:-4] + ".png")
PY
echo "$w/out"
