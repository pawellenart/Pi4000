CD DRIVE CD0 FOR THE AMIGA (Pi4000)
===================================

Pi4000 has a CD-ROM drive: unit 4 of bmhd.device. The discs are images
(.iso, .cue/.bin) in the folder amiga/iso on the SD card and are put in
from the menu: F11 -> Drives -> CD0.

To read the CD the Amiga needs, once, a CD file system and an entry CD0.
Both are in this folder.

EASIEST (Pi4000 v1.48 and newer): F11 -> Drives -> CD0 automatic -> On,
then Save. Pi4000 then mounts CD0 by itself at every start - nothing to
install, also from any boot or Install floppy.

HOW TO
------
1. Make the folder "tools" a drive: F11 -> Drives -> DH1 (or a free DH)
   -> [tools], then Save (restarts).
2. On the Workbench, open the drive "tools", in it "cd-rom".
3. Double-click "CD-ROM-Install". Done.
4. Insert a disc: F11 -> Drives -> CD0. The CD shows up on the Workbench
   under its own name.
Afterwards the DH drive can go back to "Off".

FOR NERDS: BY HAND
------------------
In a Shell, in this folder (cd tools:cd-rom):
  copy L/ODFileSystem020 L:ODFileSystem      (68000: L/ODFileSystem)
  copy DOSDrivers/CD0 DEVS:DOSDrivers/
  copy DOSDrivers/CD0.info DEVS:DOSDrivers/
  mount CD0:
Back up or delete an existing CD0 in DEVS:DOSDrivers first (OS 3.9 has
one for scsi.device unit 2) - then restart instead of "mount". What
matters in the entry: Device = bmhd.device, Unit = 4.
OS 3.9's own CDFileSystem works too: change only Device and Unit in its CD0.

NEW INSTALLATION FROM CD (from the Install floppy)
---------------------------------------------------
Easiest: switch on "CD0 automatic" (above). Otherwise:
On a fresh system, don't run CD-ROM-Install: it would write onto the
Install floppy. Mount CD0 just for this session instead - nothing is
written anywhere:
1. F11 -> Drives -> DH1 (or a free DH) -> [tools], then Save.
2. Boot the Install floppy and open a Shell.
3. Type:
     Assign L: tools:cd-rom/L ADD
     Mount tools:cd-rom/DOSDrivers/CD0
4. Insert the CD image: F11 -> Drives -> CD0. Then install as usual.
After the installation, run CD-ROM-Install once on the new system.

CONTENTS
--------
CD-ROM-Install            the installer (AmigaDOS, through IconX)
DOSDrivers/CD0(.info)     the entry for CD0
L/ODFileSystem(020)       CD file system ODFileSystem 1.0.0-rc1 by
                          Stefan Reinauer (BSD licence, see L/ODFileSystem-LICENSE.txt),
                          with a small fix by Pi4000: under Workbench 3.1
                          CD windows stayed empty without it

More: https://github.com/simplemusic-repo/Pi4000/blob/main/docs/CDROM.md
