#!/usr/bin/env bash
# Pi4000: build from a Windows checkout, inside Ubuntu on WSL.
#
#   scripts/wsl-build.sh setup        install the packages (sudo apt), once
#   scripts/wsl-build.sh [3|4|500]    build all three kernels, or only one
#                                     (500: the Pi 500 kernel)
#   scripts/wsl-build.sh image        kernels, Pi firmware and the SD image
#   scripts/wsl-build.sh pi500        the Pi 500 test cards (docs/PI500.md):
#                                     stage 1, or with pi500-amiga stage 2
#   scripts/wsl-build.sh pi500-qemu   ... stage 1 in QEMU
#   scripts/wsl-build.sh pi500-amiga-qemu   ... stage 2 in QEMU
#   scripts/wsl-build.sh pi500-usb-qemu     ... stage 3, the USB driver alone
#   scripts/wsl-build.sh test         the tests that run on the PC
# The whole guide: docs/BUILDING.md. It works on plain Ubuntu as well.
#
# Windows checkouts have CRLF line ends and /mnt/c is slow, so the build runs
# in a copy on the Linux side: BUILD_TREE, default ~/pi4000-build. The copy is
# made new from the checkout each time, uncommitted changes included: never
# edit in it. Only its work/ stays, for quick rebuilds. The results come back
# to work/ in the checkout. The checkout's own files are not changed.
#
# tools/bmhd (the Amiga driver) is not rebuilt: another m68k compiler version
# gives another binary than the one checked in.

set -euo pipefail

SRC="$(cd "$(dirname "$0")/.." && pwd)"
DST="${BUILD_TREE:-$HOME/pi4000-build}"
MARK=.pi4000-build-tree

PACKAGES=(
    git rsync make cmake python3 curl
    gcc-13-aarch64-linux-gnu g++-13-aarch64-linux-gnu   # pinned by scripts/build-kernel.sh
    gcc-aarch64-linux-gnu                               # ... which also checks for this name
    libc6-dev-arm64-cross device-tree-compiler
    parted mtools dosfstools exfatprogs build-essential # image and host tests
    gcc-m68k-linux-gnu                                  # tools/bmhd
    qemu-system-arm                                     # pi500-qemu
    7zip                                                # scripts/make-update.sh
)

setup() {
    sudo apt-get update
    sudo apt-get install -y "${PACKAGES[@]}"
}

# the checkout as git would commit it (LF), without touching its index or
# its object store
sync_tree() {
    local tmp tree
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' RETURN
    if [[ -e "$DST" && ! -e "$DST/$MARK" ]]; then
        echo "ERROR: $DST exists and is not a build copy - set BUILD_TREE to another folder" >&2
        return 1
    fi
    cp "$(git -C "$SRC" rev-parse --path-format=absolute --git-path index)" "$tmp/index"
    mkdir "$tmp/objects" "$tmp/tree"
    export GIT_INDEX_FILE="$tmp/index" GIT_OBJECT_DIRECTORY="$tmp/objects"
    GIT_ALTERNATE_OBJECT_DIRECTORIES="$(git -C "$SRC" rev-parse --path-format=absolute --git-common-dir)/objects"
    export GIT_ALTERNATE_OBJECT_DIRECTORIES
    git -C "$SRC" -c core.autocrlf=true -c core.safecrlf=false -c core.filemode=false add -A
    tree=$(git -C "$SRC" write-tree)
    git -C "$SRC" -c core.autocrlf=false archive "$tree" | tar -x -C "$tmp/tree"
    unset GIT_INDEX_FILE GIT_OBJECT_DIRECTORY GIT_ALTERNATE_OBJECT_DIRECTORIES
    mkdir -p "$DST"
    touch "$DST/$MARK"
    # by content: unchanged files keep their time, make rebuilds only the rest
    rsync -rlpc --delete --exclude="/$MARK" --exclude=/work "$tmp/tree/" "$DST/"
}

kernels() {
    local pi
    for pi in "$@"; do PI=$pi bash "$DST/scripts/build-kernel.sh"; done
    mkdir -p "$SRC/work/build"
    for pi in "$@"; do cp "$DST/work/build/Emu68-pi$pi.img" "$SRC/work/build/"; done
}

case "${1:-all}" in
    setup) setup ;;
    all)   sync_tree; kernels 3 4 500 ;;
    3|4|500) sync_tree; kernels "$1" ;;
    test)  sync_tree; bash "$DST/scripts/run-host-tests.sh" ;;
    image)
        sync_tree; kernels 3 4 500
        bash "$DST/scripts/setup.sh"
        bash "$DST/scripts/make-image.sh"
        cp -n "$SRC"/work/out/Pi4000v*.img.xz "$DST/work/out/" 2>/dev/null || true   # the release before, for make-update
        bash "$DST/scripts/make-update.sh" || echo "No update package (see above) - the image is ready."
        mkdir -p "$SRC/work/out"
        cp --sparse=always "$DST"/work/out/*.img "$SRC/work/out/"
        cp "$DST"/work/out/*-update.7z "$SRC/work/out/" 2>/dev/null || true
        echo "In the Windows checkout: work/out/"
        ;;
    pi500)
        sync_tree
        bash "$DST/scripts/setup.sh"
        bash "$DST/scripts/build-pi500.sh"
        mkdir -p "$SRC/work/out" "$SRC/work/build"
        cp --sparse=always "$DST/work/out/Pi500-test.img" "$SRC/work/out/"
        cp "$DST/work/build/kernel-pi500.img" "$DST/work/build/bcm2712-rpi-500.dtb" "$SRC/work/build/"
        echo "In the Windows checkout: work/out/Pi500-test.img"
        ;;
    pi500-usb-qemu)
        sync_tree; bash "$DST/scripts/test-pi500-usb-qemu.sh" "$SRC/work/out"
        ;;
    pi500-amiga)
        sync_tree; kernels 500
        bash "$DST/scripts/setup.sh"
        bash "$DST/scripts/build-pi500-amiga.sh"
        mkdir -p "$SRC/work/out"
        cp --sparse=always "$DST/work/out/Pi500-amiga-test.img" "$SRC/work/out/"
        cp "$DST/work/build/cmake-build-pi500/Emu68.elf" "$SRC/work/out/Pi500-amiga-test.elf"   # for tools/pi500_led.py
        echo "In the Windows checkout: work/out/Pi500-amiga-test.img"
        ;;
    pi500-amiga-qemu)
        sync_tree; kernels 500 > /dev/null
        bash "$DST/scripts/setup.sh" > /dev/null
        bash "$DST/scripts/build-pi500-amiga.sh" > /dev/null
        mkdir -p "$SRC/work/out"
        bash "$DST/scripts/test-pi500-amiga-qemu.sh" "$SRC/work/out" ;;
    pi500-qemu)
        sync_tree; mkdir -p "$SRC/work/out"
        bash "$DST/scripts/test-pi500-qemu.sh" "$SRC/work/out/pi500-qemu.ppm" ;;
    *) sed -n '3,13p' "$0"; exit 1 ;;
esac
