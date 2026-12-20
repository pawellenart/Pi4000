# The CD-ROM drive (CD0)

Since v1.42 Pi4000's Amiga has a CD-ROM drive, as an A4000 with a CD drive on
its SCSI bus would. The disc is an image file on the SD card; you change it
in the F11 menu at any time, as on a real drive.

## Discs

Put the images into **`amiga/iso`** on the card (drive PI4000, network share
or file page), also one folder deeper:

| File | What it is |
|---|---|
| `.iso` | 2048-byte sectors (the usual CD image) |
| `.cue` + `.bin` | a cue sheet with its `.bin` file(s): data and audio tracks, one or several files (Redump style). Keep them in one folder |
| `.bin` alone | 2352-byte raw sectors (MODE1 or MODE2/XA) or 2048-byte sectors |

**F11 → Drives → CD0**, Enter: a list of the images, Enter puts one in,
"Empty" takes the disc out. A `.bin` that has its own `.cue` next to it is only
listed as the `.cue`. The choice is kept in the `.uae` (`cdimage0=`, as in
WinUAE), so the disc is still in after a restart.

Audio tracks are listed in the disc's table of contents but are not played
(no CD audio yet).

## On the Amiga

The drive is **unit 4 of `bmhd.device`** (DH0–DH3 are units 0–3). The Amiga
needs a CD file system and a mount entry `CD0` for it, as for any CD drive.
Pi4000 does not write onto your Amiga disks by itself, so this is done once
by you – with a double-click.

### The easy way: the installer

A new card has the folder **`amiga/hdd/tools/cd-rom`** with everything needed
(it is in this repository under [`image/hdd/tools`](../image/hdd/tools) too –
copy the folder `tools` into `amiga/hdd` on older cards; v1.42 had it as
`amiga/hdd/cd-rom`):

1. F11 → Drives → a free DH (e.g. DH1) → `[tools]`, then Save (restarts).
2. On the Workbench open the drive `tools`, in it `cd-rom`, and double-click
   **CD-ROM-Install**.
3. Insert a disc: F11 → Drives → CD0. The CD shows up on the Workbench
   under its own name.

The installer copies the CD file system **ODFileSystem** (by Stefan Reinauer,
BSD licence; the 68020 build on a 68020 or better; with one fix by Pi4000 –
without it, CD windows stay empty under Workbench 3.1) to `L:`, the entry `CD0`
with its icon to `DEVS:DOSDrivers` (an existing `CD0` is kept as
`S:CD0.vor-Pi4000`) and mounts it. If an old `CD0` was mounted already –
OS 3.9 has one for `scsi.device` unit 2 – it asks for a restart. Afterwards
the DH drive can go back to "Off". Works with Workbench 3.0, 3.1, 3.2, 3.5
and 3.9.

### By hand

In a Shell, in that folder (`cd tools:cd-rom`):

```
copy L/ODFileSystem020 L:ODFileSystem      ; on a 68000: L/ODFileSystem
copy DOSDrivers/CD0 DEVS:DOSDrivers/
copy DOSDrivers/CD0.info DEVS:DOSDrivers/
mount DEVS:DOSDrivers/CD0
```

Move an existing `DEVS:DOSDrivers/CD0` (and `CD0.info`, whose tool types may
name another device) out of the way first, then restart instead of mounting.
The entry, as ODFileSystem's own sample with Pi4000's device:

```
FileSystem     = L:ODFileSystem
Device         = bmhd.device
Unit           = 4
Flags          = 0
Surfaces       = 1
BlocksPerTrack = 1
BlockSize      = 2048
Reserved       = 0
LowCyl         = 0
HighCyl        = 0
Buffers        = 20
BufMemType     = 0
StackSize      = 16384
Priority       = 5
GlobVec        = -1
DosType        = 0x43443031
ForceLoad      = 1
Activate       = 1
```

OS 3.9's own `L:CDFileSystem` works as well: in its `CD0` entry change only
`Device = bmhd.device` and `Unit = 4` (and the `DEVICE`/`UNIT` tool types of
`CD0.info`, if it has them). AmiCDFS and other CD file systems take the same
two lines.

## What the drive does

- SCSI commands (`HD_SCSICMD`): INQUIRY (a removable CD-ROM drive "PI4000
  CD-ROM"), TEST UNIT READY, REQUEST SENSE, READ CAPACITY, READ (6), (10),
  (12), READ CD (user data), READ TOC (tracks, MSF, sessions), READ
  SUB-CHANNEL, MODE SENSE / SELECT, START STOP, PREVENT ALLOW. A disc
  change is reported once as UNIT ATTENTION, as a real drive does; an empty
  drive answers NOT READY / MEDIUM NOT PRESENT.
- Trackdisk commands: `CMD_READ`, `TD_READ64`, `NSCMD_TD_READ64` at any byte
  offset, `TD_CHANGENUM`, `TD_CHANGESTATE`, `TD_PROTSTATUS` (always
  write-protected), `TD_GETGEOMETRY` (2048-byte sectors, CD-ROM, removable),
  `TD_ADDCHANGEINT` / `TD_REMCHANGEINT` (the file system hears of a disc
  change at once).
- Not there: playing audio tracks, writing, CD32/CDTV (`cd.device`).

While a disc is in, its files cannot be deleted or overwritten over the
network (as with mounted hard disks and inserted floppies).
