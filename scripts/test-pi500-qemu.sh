#!/usr/bin/env bash
# Pi4000: the Pi 500 start-up test in QEMU, without a Pi.
# QEMU has no Pi 500. Its "virt" machine shares the CPU (Cortex-A76) and the
# way the cores are started, not the Pi's addresses, mailbox, HDMI or USB.
#
#   scripts/test-pi500-qemu.sh [picture.ppm]     also saves the test picture
#
# Needs qemu-system-arm (sudo apt install qemu-system-arm).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
bash "$ROOT/scripts/build-pi500.sh" qemu
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
(sleep "${RUN_SECONDS:-8}"; echo "pmemsave 0x50000000 3686400 \"$T/fb\""; sleep 1; echo quit) |
    timeout 60 qemu-system-aarch64 -M virt,virtualization=on,gic-version=2 -cpu cortex-a76 -smp 4 -m 1024 \
        -kernel "$ROOT/work/build/kernel-pi500-qemu.img" -display none \
        -serial "file:$T/serial" -monitor stdio > "$T/monitor" 2>&1 || { cat "$T/monitor"; exit 1; }
cat "$T/serial"
if [[ -n "${1:-}" ]]; then
    python3 - "$T/fb" "$1" <<'PY'
import sys
b = open(sys.argv[1], 'rb').read()
o = bytearray(len(b) // 4 * 3)
o[0::3], o[1::3], o[2::3] = b[2::4], b[1::4], b[0::4]
open(sys.argv[2], 'wb').write(b'P6 1280 720 255\n' + o)
PY
fi
grep -q "everything OK" "$T/serial"
