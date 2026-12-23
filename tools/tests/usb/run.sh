#!/bin/sh
# Pi4000 v1.57: USB sticks on the PC - the Bulk-Only Transport against a
# simulated stick, and the drive USB0: against FAT32 / exFAT stick images.
# Needs: gcc, mkfs.vfat, mkfs.exfat, mtools, parted.
set -e
here=$(cd "$(dirname "$0")" && pwd)
top=$here/../../..
A=$top/machine/arm
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
gcc -O1 -Wall -Wextra -o "$T/msc" "$here/msc_test.c" "$A/bm_msc.c"
"$T/msc"
sed 's/__asm__ volatile(/ASMSTUB(/' "$A/bm_hd.c" > "$T/bm_hd_host.c"
sed 's/__asm__ volatile(/ASMSTUB(/' "$A/bm_cd.c" > "$T/bm_cd_host.c"
gcc -O1 -g -w -DBM_FAT_HOST_TEST -DASMSTUB\(...\)='((void)0)' -I"$top/tools/tests/stub" -I"$A" -o "$T/u" \
    "$here/usbd_test.c" "$top/tools/tests/sd_file.c" "$A/bm_fat.c" "$A/bm_fat_usb.c" "$T/bm_hd_host.c" "$T/bm_cd_host.c"
# the card (not used, but bm_hd.c wants one) and three sticks
truncate -s 8M "$T/sd.img"
dd if=/dev/zero of="$T/fat32.img" bs=1M count=64 status=none
mkfs.vfat -F 32 -n MYSTICK "$T/fat32.img" >/dev/null           # no partition table
printf 'Hello from the stick\n' > "$T/readme.txt"
head -c 300000 /dev/urandom > "$T/game.lha"
mmd -i "$T/fat32.img" ::Games
mcopy -i "$T/fat32.img" "$T/readme.txt" ::readme.txt
mcopy -i "$T/fat32.img" "$T/game.lha" ::Games/game.lha
truncate -s 128M "$T/exfat.img"
parted -s "$T/exfat.img" mklabel msdos mkpart primary 1MiB 100%
printf '\007' | dd of="$T/exfat.img" bs=1 seek=450 conv=notrunc status=none
dd if=/dev/zero of="$T/p.img" bs=1M count=127 status=none
mkfs.exfat -q -L EXSTICK "$T/p.img" >/dev/null
dd if="$T/p.img" of="$T/exfat.img" bs=1M seek=1 conv=notrunc status=none
truncate -s 16M "$T/empty.img"
"$T/u" "$T/sd.img" "$T/fat32.img" "$T/exfat.img" "$T/empty.img" "$T/game.lha"
