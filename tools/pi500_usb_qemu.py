#!/usr/bin/env python3
"""Pi4000: runs the Pi 500's USB driver in QEMU, presses keys and moves the mouse.
Called by scripts/test-pi500-usb-qemu.sh."""
import json, re, socket, subprocess, sys, tempfile, time, os

image, log = sys.argv[1:3]
tmp = tempfile.mkdtemp()
q = subprocess.Popen(['qemu-system-aarch64', '-M', 'virt,highmem=off', '-cpu', 'cortex-a72', '-m', '256', '-display', 'none',
                      '-kernel', image, '-serial', f'file:{log}', '-qmp', f'unix:{tmp}/qmp,server=on,wait=off',
                      '-device', 'qemu-xhci,id=a', '-device', 'qemu-xhci,id=b',
                      '-device', 'usb-kbd,bus=a.0', '-device', 'usb-hub,id=h,bus=b.0,port=1', '-device', 'usb-mouse,bus=b.0,port=1.2'])
def text(): return open(log, errors='replace').read() if os.path.exists(log) else ''
def wait(pattern, seconds=20):
    end = time.time() + seconds
    while time.time() < end:
        if re.search(pattern, text()): return True
        time.sleep(.1)
    return False
bad = 0
def check(what, ok):
    global bad
    print('  ok    ' if ok else '  FAILED', what); bad += not ok
try:
    while not os.path.exists(f'{tmp}/qmp'): time.sleep(.1)
    s = socket.socket(socket.AF_UNIX); s.connect(f'{tmp}/qmp'); f = s.makefile('rw')
    f.readline()
    def qmp(cmd, **a):
        f.write(json.dumps({'execute': cmd, 'arguments': a}) + '\n'); f.flush()
        while True:
            r = json.loads(f.readline())
            if 'return' in r or 'error' in r: return r
    qmp('qmp_capabilities')
    key = lambda c, down: qmp('input-send-event', events=[{'type': 'key', 'data': {'down': down, 'key': {'type': 'qcode', 'data': c}}}])
    move = lambda x, y: qmp('input-send-event', events=[{'type': 'rel', 'data': {'axis': 'x', 'value': x}}, {'type': 'rel', 'data': {'axis': 'y', 'value': y}}])
    check('both controllers run', wait('SHOW') and text().count('running: USBSTS 0') == 2)
    check('keyboard and mouse found, the mouse behind a hub', wait(r'ready: 1 keyboard\(s\), 1 mouse'))
    key('a', True); time.sleep(.2); key('a', False); time.sleep(.2); move(7, -3)
    check('before the Amiga: keys and mouse shown as text', wait(r'key \(\d+\): 00 00 04') and wait(r'mouse \(\d+\): 00 07 fd'))
    check('Amiga part started', wait('RUN'))
    time.sleep(.5)
    for i in range(40): key('a', True); time.sleep(.04); key('a', False); time.sleep(.04); move(5, 2); time.sleep(.02)
    time.sleep(1)
    t = text().split('RUN')[-1]
    check('40 times the A key, pressed and released', t.count('RAW 20') == 40 and t.count('RAW a0') == 40)
    check('40 mouse movements', t.count('MOUSE 5 2 0') == 40)
    qmp('device_add', driver='usb-mouse', bus='a.0', id='late')
    check('a mouse plugged in later, other controller', wait(r'RUN[\s\S]*mouse on slot', 10))
    time.sleep(.5); move(9, 9)
    check('... and it moves', wait('MOUSE 9 9 0', 5))
finally:
    q.kill(); q.wait()
print('FAILED' if bad else 'PASSED')
sys.exit(bad != 0)
