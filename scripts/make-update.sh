#!/usr/bin/env bash
# Pi4000: the update package next to the full image.
#
#   scripts/make-update.sh [new image] [image of the release before]
#     -> work/out/Pi4000vX.XX-update.7z
#
# Default: the new image is work/out/Pi4000v<VERSION>.img, the one before is
# the newest other Pi4000v*.img(.xz) in work/out.
#
# The package holds what a card of the release before needs to become the new
# version: the kernels, the initramfs and the Pi 500's device tree always,
# and every other file of the boot partition (firmware, device trees,
# overlays, cmdline.txt) that differs from the release before. Copied over
# the drive PI4000-BOOT, it updates the card without flashing; the data
# partition (PI4000, the user's files) is not touched.
#
# If config.txt or floppy.txt changed, the package is not made: those files
# hold the user's settings (the F11 menu writes the HDMI and TV ones), so
# the release needs the full image. UPDATE_ANYWAY=1 makes it anyway - then
# the release text must say what to change by hand.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/work/out"
VERSION="$(tr -d ' \r\n' < "$ROOT/VERSION")"
NEW="${1:-$OUT/Pi4000v${VERSION}.img}"
PKG="${NEW%.img}-update.7z"
die() { echo "make-update: $*" >&2; exit 1; }
[[ -f "$NEW" ]] || die "$NEW missing (scripts/make-image.sh first)"
command -v mcopy >/dev/null || die "mcopy missing (mtools)"
command -v 7z >/dev/null || die "7z missing (apt install 7zip)"

PREV="${2:-}"
if [[ -z "$PREV" ]]; then
    PREV=$(ls "$OUT"/Pi4000v*.img "$OUT"/Pi4000v*.img.xz 2>/dev/null | grep -v "Pi4000v${VERSION}\.img" \
           | sed 's/.*Pi4000v\([0-9.]*\)\.img.*/\1 &/' | sort -t. -k1,1n -k2,2n | tail -1 | cut -d' ' -f2- || true)
fi
[[ -n "$PREV" && -f "$PREV" ]] || die "no image of the release before in $OUT (give it as the second argument)"
PREV_V=$(basename "$PREV" | sed 's/Pi4000v\([0-9.]*\)\.img.*/\1/')

W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
boot() {   # image -> directory with its boot partition's files
    local img="$1" dir="$2"
    if [[ "$img" == *.xz ]]; then xz -dc "$img" > "$W/prev.img"; img="$W/prev.img"; fi
    mkdir -p "$dir"
    mcopy -s -n -i "$img@@$((1024 * 1024))" '::*' "$dir/"
}
boot "$NEW" "$W/new"
boot "$PREV" "$W/old"
rm -f "$W/prev.img"

if ! cmp -s "$W/new/config.txt" "$W/old/config.txt" || ! cmp -s "$W/new/floppy.txt" "$W/old/floppy.txt"; then
    echo "make-update: config.txt or floppy.txt differs from v$PREV_V:"
    diff -u "$W/old/config.txt" "$W/new/config.txt" | sed 's/^/    /' || true
    if [[ -z "${UPDATE_ANYWAY:-}" ]]; then
        echo "make-update: no update package - this release needs the full image (UPDATE_ANYWAY=1: make it anyway)"
        rm -f "$PKG"; exit 0
    fi
    echo "make-update: UPDATE_ANYWAY - the release text must say what to change in config.txt"
fi

P="$W/pkg/PI4000-BOOT"; mkdir -p "$P"
always="kernel-pi3.img kernel-pi4.img kernel-pi500.img initramfs bcm2712-rpi-500.dtb"
for f in $always; do [[ -f "$W/new/$f" ]] && cp "$W/new/$f" "$P/"; done
for f in kernel-pi3.img kernel-pi4.img initramfs; do [[ -f "$P/$f" ]] || die "$f not in the image"; done
changed=""
while IFS= read -r -d '' f; do
    r="${f#$W/new/}"
    case "$r" in config.txt|floppy.txt|pi4000/*) continue ;; esac   # settings; first-start files
    case " $always " in *" $r "*) continue ;; esac
    if ! cmp -s "$f" "$W/old/$r"; then
        mkdir -p "$P/$(dirname "$r")"; cp "$f" "$P/$r"; changed="$changed $r"
    fi
done < <(find "$W/new" -type f -print0)
# v1.52: the tools for the Amiga (amiga/hdd/tools on the drive PI4000, e.g.
# CPUSpeed, WaitNet) - the first start copied the old ones, so they come
# along in their own folder PI4000. Only the tools: the other starter files
# hold the user's settings.
# v1.57: ALL of them, every time, not only the new or changed ones. A card
# that skipped a version (v1.53 updated with the v1.55 package) never got
# WaitNet, which came with v1.54 (issue #21). The ones that changed since
# the previous version are still named in UPDATE.txt.
tools=""; newtools=""
T="$W/new/pi4000/daten/amiga/hdd/tools"
if [[ -d "$T" ]]; then
    while IFS= read -r -d '' f; do
        r="${f#$W/new/pi4000/daten/}"
        mkdir -p "$W/pkg/PI4000/$(dirname "$r")"; cp "$f" "$W/pkg/PI4000/$r"; tools="$tools $r"
        if ! cmp -s "$f" "$W/old/pi4000/daten/$r"; then newtools="$newtools $r"; fi
    done < <(find "$T" -type f -print0 | sort -z)
fi
{
cat <<TEXT
Pi4000 v${VERSION} - update package for a card with Pi4000 v${PREV_V}
=====================================================================

Your Amiga files and settings stay as they are.

1. Switch the Pi off and put the SD card into the PC.
2. Open the drive PI4000-BOOT (the small one, about 256 MB -
   not the drive PI4000 with your Amiga files).
3. Copy everything from the folder PI4000-BOOT of this package onto that
   drive and let it replace the files that are there.
TEXT
step=4
if [[ -n "$tools" ]]; then
cat <<TEXT
4. The Amiga tools: copy the folder "amiga" from the folder PI4000 of this
   package onto the drive PI4000 (the big one with your Amiga files) and let
   it replace the files there. Only the tools in amiga/hdd/tools are in it -
   all of them, so a card that skipped a version gets every tool too.
TEXT
if [[ -n "$newtools" ]]; then
echo "   New or changed since v${PREV_V}:"
for t in $newtools; do echo "     $t"; done
else
echo "   None of them changed since v${PREV_V}."
fi
step=5
fi
cat <<TEXT
${step}. Card back into the Pi, power on. The F11 menu shows v${VERSION}.

Coming from a version older than v${PREV_V}? Apply the update packages one
after the other, or write the full image Pi4000v${VERSION}.img.xz.
Other new starter files for the drive PI4000 come only with the full image.
TEXT
} | sed 's/$/\r/' > "$W/pkg/UPDATE.txt"

rm -f "$PKG"
(cd "$W/pkg" && 7z a -t7z -mx=9 -bd -bso0 "$PKG" UPDATE.txt PI4000-BOOT $([[ -d PI4000 ]] && echo PI4000))
echo "Update package: $PKG ($(du -k "$PKG" | cut -f1) KB) for v$PREV_V -> v$VERSION"
echo "  always:  $always"
echo "  changed:${changed:- none}"
echo "  tools:   $(echo $tools | wc -w) file(s), all of amiga/hdd/tools"
echo "  new:    ${newtools:- none}"
