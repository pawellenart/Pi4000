# USB sticks (v1.57)

Pi4000 shows a USB stick on the Amiga as a drive of its own, **USB0:**. Its
volume carries the stick's name (its label), and the Workbench shows an icon
for it as soon as it is mounted – like a disk put into a drive.

Pi 4, Pi 400 and Pi 500. Not on the Pi 3 and the Zero 2 W yet.

## Mounting and ejecting

**F11 → Drives → USB stick**

| The row shows | Enter (or ← →) |
|---|---|
| `no stick` | – |
| `7.4 GB: mount` | mounts the stick: USB0: appears on the Workbench |
| `MYSTICK: eject` | ejects it: the volume goes, the stick can be pulled |
| `no FAT32/exFAT` | – the stick has another file system |

**F11 → Drives → USB automatic: On** mounts a stick by itself as soon as it
is plugged in. It is saved with *Save* (`usbauto=on` in `bm-amiga.ini`).

> **Always eject the stick in the menu before pulling it out.** Pulled while
> the Amiga reads from it, a copy breaks off. (Pi4000 notices a pulled stick
> and lets go of USB0: by itself – nothing hangs.)

## What works

- FAT32 and exFAT – as sticks come from the shop or a PC; with a partition
  table or without (formatted as a whole)
- read-only for now: copying *from* the stick to the Amiga's drives works,
  writing to the stick answers "disk is write-protected"
- one stick at a time; on the Pi 4 in any of its USB sockets, also behind a hub

Not supported: FAT16 (sticks up to 2 GB formatted that way – reformat as
FAT32), sticks with an Amiga file system (FFS, PFS3), card readers with
several slots (the first card only), sector sizes other than 512 bytes.

## Something is wrong?

Make an empty `log.txt` in `amiga/sys` and plug the stick in: the log shows
lines beginning with `[USB]` – what the stick is, its size, and why it could
not be mounted.
