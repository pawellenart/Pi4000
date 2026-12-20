#!/bin/sh
# Replay chip RAM dumps (ChipNNN.bin, Print key) with two replay builds and
# compare every frame byte for byte.
#   check_dumps.sh ./replay_old ./replay_new frames dump1.bin [dump2.bin ...]
OLD=$1; NEW=$2; N=$3; shift 3
fail=0; n=0
for f in "$@"; do
  rm -f /tmp/co_* /tmp/cn_*
  $OLD "$f" /tmp/co $N >/dev/null 2>&1; $NEW "$f" /tmp/cn $N >/dev/null 2>&1
  for i in $(seq -f %02g 0 $((N-1))); do
    if ! cmp -s /tmp/co_$i.ppm /tmp/cn_$i.ppm; then echo "DIFF $f frame $i"; fail=1; fi
  done
  n=$((n+1))
done
echo "$n dumps, fail=$fail"
