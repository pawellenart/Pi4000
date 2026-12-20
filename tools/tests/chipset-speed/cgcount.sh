#!/bin/sh
# 2W_Amiga: chipset instructions per frame of a dump (callgrind, 20 frames minus 0 frames)
#   cgcount.sh ./replay ChipNNN.bin
R=$1; F=$2
a=$(valgrind --tool=callgrind --callgrind-out-file=/dev/null $R $F /tmp/cgc 0 20 2>&1 | sed -n 's/.*refs: *//p' | tr -d ,)
b=$(valgrind --tool=callgrind --callgrind-out-file=/dev/null $R $F /tmp/cgc 0 0 2>&1 | sed -n 's/.*refs: *//p' | tr -d ,)
echo "$F $(( (a-b)/20 ))"
