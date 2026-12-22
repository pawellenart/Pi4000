#!/bin/sh
# Builds CPUSpeed (Amiga Shell command, 68020+) into image/hdd/tools/cpuspeed.
# Needs: m68k-linux-gnu-gcc, python3.
set -e
cd "$(dirname "$0")"
python3 check_table.py
CC=m68k-linux-gnu-gcc
FLAGS="-m68020 -Os -fno-pic -fno-pie -ffreestanding -fno-builtin -nostdlib -fomit-frame-pointer -Wall -Wextra -fno-asynchronous-unwind-tables"
mkdir -p build
$CC $FLAGS -c start.S -o build/start.o
$CC $FLAGS -c cpuspeed.c -o build/cpuspeed.o
m68k-linux-gnu-ld -q -T cpuspeed.ld -o build/cpuspeed.elf build/start.o build/cpuspeed.o
mkdir -p ../../image/hdd/tools/cpuspeed
python3 ../bmhd/elf2hunk.py build/cpuspeed.elf ../../image/hdd/tools/cpuspeed/CPUSpeed
ls -l ../../image/hdd/tools/cpuspeed/CPUSpeed
