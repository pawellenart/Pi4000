#!/usr/bin/env python3
"""Pi4000: what the Pi 500's LED says after a crash (docs/PI500.md).

    tools/pi500_led.py Emu68.elf 4 5 6 1 5 1 1 3 7 2 2 5 1

The 13 numbers are the flashes of each group behind the long light. The ELF
file must belong to the kernel that crashed.
"""
import subprocess, sys

PHASE = {1: 'reading the device tree', 2: 'looking for the picture', 3: 'text screen', 4: 'memory blocks',
         5: 'MMU set-up, before the device addresses', 6: 'choosing the HDMI port',
         7: 'SD card, kernel move, all before USB', 8: 'starting USB', 9: 'showing keys, starting the cores or later'}
KIND = {0x00: 'unknown instruction', 0x07: 'FP/SIMD switched off', 0x0e: 'illegal state', 0x18: 'system register refused',
        0x21: 'instruction address not mapped', 0x22: 'PC not aligned', 0x25: 'memory access', 0x26: 'stack not aligned',
        0x2f: 'SError'}
DETAIL = {0x10: 'external abort: the bus refused it', 0x21: 'address not aligned', 0x35: 'LDXR/STXR not possible on this memory'}
DETAIL.update({a + n: f'{t}, level {n}' for a, t in ((0, 'address size'), (4, 'not mapped'), (8, 'access flag'),
               (12, 'no permission')) for n in range(4)})
AT = ['below 1 MB', 'below 4 GB', 'other low address', 'invalid address', 'the kernel', 'memory below 1 GB (map of all memory)',
      'above that']

elf, g = sys.argv[1], [int(x) - 1 for x in sys.argv[2:]]
if len(g) != 13 or not 0 <= g[0] <= 9 or not all(0 <= x <= 7 for x in g[1:]):
    sys.exit(__doc__)
ec, sc, pc = g[1] * 8 + g[2], g[3] * 8 + g[4], 0
for d in g[5:12]:
    pc = pc * 8 + d
pc = 0xffffff8000000000 + pc * 4
print(f'phase {g[0]}: {PHASE.get(g[0], "before the device tree")}')
print(f'fault {ec:#x}: {KIND.get(ec, "see ESR_EL1.EC")}')
if ec in (0x21, 0x25):
    print(f'details {sc:#x}: {DETAIL.get(sc, "see ESR_EL1.DFSC")}')
print(f'accessed: {AT[g[12]] if g[12] < len(AT) else "?"}')
print(f'at {pc:#x}:', subprocess.check_output(['aarch64-linux-gnu-addr2line', '-f', '-e', elf, hex(pc)], text=True).split()[0])
subprocess.run(['aarch64-linux-gnu-objdump', '-d', elf, f'--start-address={pc - 32:#x}', f'--stop-address={pc + 12:#x}'])
