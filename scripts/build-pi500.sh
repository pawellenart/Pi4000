#!/usr/bin/env bash
# Pi4000: the kernel for the Raspberry Pi 500 and its test card image.
# Stage 1 of docs/PI500.md: a start-up test, not an Amiga yet.
#
#   scripts/build-pi500.sh kernel     work/build/kernel-pi500.img
#   scripts/build-pi500.sh            ... and work/out/Pi500-test.img
#   scripts/build-pi500.sh qemu       the variant for scripts/test-pi500-qemu.sh
#
# Needs the packages of docs/BUILDING.md; the image also the firmware files
# that scripts/setup.sh downloads.

set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$ROOT/machine/pi500"; OUT="$ROOT/work/build"; FW="$ROOT/work/firmware"
CC=aarch64-linux-gnu-gcc-13
MODE="${1:-image}"
DEF=(); NAME=kernel-pi500
[[ "$MODE" == qemu ]] && { DEF=(-DPI500_QEMU); NAME=kernel-pi500-qemu; }

W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
mkdir -p "$OUT"

# general-regs-only and strict-align: part of it runs before the MMU is on
FLAGS=(-mbig-endian -mcpu=cortex-a76 -mgeneral-regs-only -mstrict-align -mno-outline-atomics
       -ffreestanding -fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables
       -O2 -Wall -Wextra -Werror "${DEF[@]}")
"$CC" "${FLAGS[@]}" -c "$SRC/start.S" -o "$W/start.o"
"$CC" "${FLAGS[@]}" -std=gnu11 -c "$SRC/main.c" -o "$W/main.o"
"$CC" "${FLAGS[@]}" -std=gnu11 -c "$ROOT/machine/Emu68/src/raspi/topaz.c" -o "$W/topaz.o"

link() {   # address, name
    "$CC" -mbig-endian -nostdlib -static -no-pie -Wl,--build-id=none -Wl,--no-warn-rwx-segments \
        -Wl,--defsym=LINK_BASE="$1" -T "$SRC/kernel.lds" "$W/start.o" "$W/main.o" "$W/topaz.o" -o "$W/$2.elf"
    aarch64-linux-gnu-objcopy -O binary "$W/$2.elf" "$W/$2.img"
}
link 0x80000 a
link 0x12345000 b
# the firmware chooses the address: the file must not depend on it
cmp "$W/a.img" "$W/b.img" || { echo "ERROR: the kernel depends on its address" >&2; exit 1; }
cp "$W/a.img" "$OUT/$NAME.img"
cp "$W/a.elf" "$OUT/$NAME.elf"
echo "Done: $OUT/$NAME.img ($(stat -c %s "$OUT/$NAME.img") bytes)"
[[ "$MODE" == image ]] || exit 0

# --- test card: one FAT32 partition ---
for f in bcm2712-rpi-500.dtb overlays/bcm2712d0.dtbo; do
    [[ -f "$FW/$f" ]] || { echo "ERROR: $FW/$f is missing - run scripts/setup.sh first" >&2; exit 1; }
done

# The firmware sets up a picture for the kernel only if the device tree has no
# active "fb" node. Raspberry Pi OS switches it off with the vc4-kms-v3d
# overlay; here it is done in the file itself.
DTB="$OUT/bcm2712-rpi-500.dtb"
cp "$FW/bcm2712-rpi-500.dtb" "$DTB"
FB=$(fdtget -t s "$DTB" /__symbols__ fb)
fdtput -t s "$DTB" "$FB" status disabled

mkdir -p "$ROOT/work/out"
IMG="$ROOT/work/out/Pi500-test.img"
rm -f "$IMG"; truncate -s 65M "$IMG"
parted -s "$IMG" mklabel msdos mkpart primary fat32 1MiB 100% set 1 boot on
P="$IMG@@1M"
mformat -i "$P" -F -T 131072 -c 1 -v PI500-TEST -h 255 -s 63 ::
mcopy -i "$P" "$ROOT/image/pi500/config.txt" ::config.txt
mcopy -i "$P" "$OUT/kernel-pi500.img" ::kernel-pi500.img
mcopy -i "$P" "$DTB" ::
mmd -i "$P" ::overlays
mcopy -i "$P" "$FW/overlays/bcm2712d0.dtbo" ::overlays/
echo "Done: $IMG"
