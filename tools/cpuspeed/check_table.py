#!/usr/bin/env python3
"""The speeds of CPUSpeed must be those of F11 -> System -> CPU speed, in order."""
import re, sys, os
top = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
cfg = open(os.path.join(top, 'machine/arm/bm_cfg.c')).read()
tool = open(os.path.join(top, 'tools/cpuspeed/cpuspeed.c')).read()
k1 = re.findall(r'\{\s*"([0-9a-z-]+)",\s*(?:NULL|"[^"]*"),\s*\d+u\s*\}', cfg[cfg.index('cpu_speeds[] = {'):])
k1 = k1[:k1.index('000-7') + 1]
k2 = re.findall(r'\{\s*"([0-9a-z-]+)",\s*"[^"]*",\s*"[^"]*"\s*\}', tool)
if k1 != k2:
    print('CPUSpeed table differs from bm_cfg.c:', k1, k2); sys.exit(1)
print('CPUSpeed table: %d speeds, same as the menu' % len(k1))
