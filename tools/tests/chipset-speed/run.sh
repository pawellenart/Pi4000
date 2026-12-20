#!/usr/bin/env bash
# Chipset core: the same pixels as a reference core, and how fast.
#   run.sh [REF_COMMIT] [SEEDS]   (defaults: 8a2b5e7 = v1.38, before the speed-ups; 5000)
# replay.c: a chip RAM dump of a real game run on the core (dump format in
# docs/SPRITE-SPEED-NOTES.md).
# check_dumps.sh: replays chip RAM dumps with two builds and compares the
# frames; cgcount.sh: callgrind instructions per frame for one dump
# (docs/SPRITE-COPY-SPEED-NOTES.md).
# fuzz.c: random screens (resolutions, HAM, DPF, EHB, sprites, copper), one
# hash per seed over 4 frames + CLXDAT - the two cores must agree on every one.
# bench.c: five scenes, microseconds a frame and a picture hash.
set -eu
cd "$(dirname "$0")"
ROOT=$(git rev-parse --show-toplevel)
REF=${1:-8a2b5e7}; N=${2:-5000}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p "$T/ref"
git -C "$ROOT" archive "$REF" machine/core/src | tar x -C "$T/ref" --strip-components=3
INC="$ROOT/machine/core/include"
gcc -O2 -o "$T/fuzz_ref"  fuzz.c  "$T"/ref/*.c -I"$INC" -I"$T/ref" -w
gcc -O2 -o "$T/fuzz_new"  fuzz.c  "$ROOT"/machine/core/src/*.c -I"$INC" -I"$ROOT/machine/core/src" -w
gcc -O2 -o "$T/bench_ref" bench.c "$T"/ref/*.c -I"$INC" -I"$T/ref" -w
gcc -O2 -o "$T/bench_new" bench.c "$ROOT"/machine/core/src/*.c -I"$INC" -I"$ROOT/machine/core/src" -w
"$T/fuzz_ref" 1 "$N" > "$T/ref.txt" & "$T/fuzz_new" 1 "$N" > "$T/new.txt"; wait
if diff -q "$T/ref.txt" "$T/new.txt" >/dev/null; then echo "fuzz: $N seeds, the same pixels"; else echo "fuzz: DIFFERENT"; diff "$T/ref.txt" "$T/new.txt" | head; exit 1; fi
for s in 0 1 2 3 4; do echo "ref: $("$T/bench_ref" $s 200 | tail -1)"; echo "new: $("$T/bench_new" $s 200 | tail -1)"; done
