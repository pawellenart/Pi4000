#!/usr/bin/env python3
"""Pi4000: the folder amiga/hdd/tools/cd-rom of the image - everything the Amiga
needs for the CD drive CD0, with an installer to double-click.

    make_folder.py ODFS_DIR OUT_DIR          (OUT_DIR: image/hdd/tools)

ODFS_DIR holds ODFileSystem, ODFileSystem020, README.md (from
ODFileSystem.lha, BSD-2-Clause, Stefan Reinauer) and LICENSE (from its
GitHub repository). Writes OUT_DIR/cd-rom/...  Amiga text files: LF only.
"""
import os, shutil, struct, sys

src, out = sys.argv[1], os.path.join(sys.argv[2], "cd-rom")
shutil.rmtree(out, ignore_errors=True)
os.makedirs(out + "/L")
os.makedirs(out + "/DOSDrivers")


def text(path, s):
    with open(os.path.join(out, path), "w", newline="\n") as f:
        f.write(s.lstrip("\n"))


# ---- Workbench icons (.info): a project icon, 2 bitplanes ------------------
def icon(path, pixels, default_tool, tooltypes=(), stack=8192):
    h = len(pixels)
    w = max(len(r) for r in pixels)
    rowb = (w + 15) // 16 * 2
    planes = [bytearray(rowb * h), bytearray(rowb * h)]
    for y, row in enumerate(pixels):
        for x, ch in enumerate(row):
            c = " #.o".index(ch)          # 0 grey, 1 black, 2 white, 3 blue
            for p in range(2):
                if c >> p & 1:
                    planes[p][y * rowb + x // 8] |= 0x80 >> (x % 8)
    d = struct.pack(">HH", 0xE310, 1)
    # struct Gadget: next, left, top, w, h, flags, activation, type,
    # render, select, text, mutex, special, id, userdata (1 = OS 2 icon)
    d += struct.pack(">IhhhhHHHIIIIIHI", 0, 0, 0, w, h, 0x0004, 0x0003, 0x0001,
                     1, 0, 0, 0, 0, 0, 1)
    d += struct.pack(">BB", 4, 0)                       # WBPROJECT
    d += struct.pack(">II", 1 if default_tool else 0, 1 if tooltypes else 0)
    d += struct.pack(">ii", -0x80000000, -0x80000000)   # no position
    d += struct.pack(">IIi", 0, 0, stack)
    assert len(d) == 78
    d += struct.pack(">hhhhhIBBI", 0, 0, w, h, 2, 1, 3, 0, 0)
    d += bytes(planes[0]) + bytes(planes[1])

    def s(t):
        b = t.encode("latin-1") + b"\0"
        return struct.pack(">I", len(b)) + b
    if default_tool:
        d += s(default_tool)
    if tooltypes:
        d += struct.pack(">I", (len(tooltypes) + 1) * 4)
        for t in tooltypes:
            d += s(t)
    with open(os.path.join(out, path), "wb") as f:
        f.write(d)


CD = [
    "                                ",
    "            ########            ",
    "        ####........####        ",
    "      ##....oooooooo....##      ",
    "    ##...oooooooooooooo...##    ",
    "   #...oooooooooooooooooo...#   ",
    "  #..oooooooooooooooooooooo..#  ",
    "  #..ooooooooo####ooooooooo..#  ",
    " #..oooooooo##    ##oooooooo..# ",
    " #..ooooooo#        #ooooooo..# ",
    " #..ooooooo#        #ooooooo..# ",
    " #..oooooooo##    ##oooooooo..# ",
    "  #..ooooooooo####ooooooooo..#  ",
    "  #..oooooooooooooooooooooo..#  ",
    "   #...oooooooooooooooooo...#   ",
    "    ##...oooooooooooooo...##    ",
    "      ##....oooooooo....##      ",
    "        ####........####        ",
    "            ########            ",
    "                                ",
]
PAGE = [
    " ################    ",
    " #..............##   ",
    " #..............#.#  ",
    " #..################",
    " #.................#",
    " #..############...#",
    " #.................#",
    " #..##########.....#",
    " #.................#",
    " #..############...#",
    " #.................#",
    " #..#########......#",
    " #.................#",
    " ###################",
]

# ---- the file system --------------------------------------------------------
# ODFileSystem 1.0.0-rc1 calls an ExAll() eac_MatchFunc hook with the
# ExAllData in a2 and the type in a1; dos.library's autodoc wants a1 = the
# ExAllData, a2 = the type. Workbench 3.1 lists drawers with such a hook
# and saw nothing (dir and list, without a hook, were fine). The fix: its
# small wrapper (a0 hook, a1 entry, d0 &type) pushes the two arguments the
# other way round - two instructions swapped, nothing else changed.
EXALL_HOOK = (bytes.fromhex("2f002f092f084eb9"), bytes.fromhex("2f092f00"))


def odfs(name):
    d = bytearray(open(os.path.join(src, name), "rb").read())
    pat, fix = EXALL_HOOK
    assert d.count(pat) == 1, name + ": the ExAll hook wrapper is not where expected"
    i = d.find(pat)
    d[i:i + 4] = fix
    with open(os.path.join(out, "L", name), "wb") as f:
        f.write(d)


odfs("ODFileSystem")
odfs("ODFileSystem020")
shutil.copy(os.path.join(src, "LICENSE"), out + "/L/ODFileSystem-LICENSE.txt")
shutil.copy(os.path.join(src, "README.md"), out + "/L/ODFileSystem-README.txt")

# ---- the mount entry (ODFileSystem's own sample, for bmhd.device unit 4) ----
text("DOSDrivers/CD0", """
/* Pi4000: the CD drive CD0 (bmhd.device unit 4) with ODFileSystem */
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
""")
icon("DOSDrivers/CD0.info", CD, "C:Mount")

# ---- the installer ---------------------------------------------------------
text("CD-ROM-Install", """
; Pi4000: installs the CD drive CD0 - double-click the icon (IconX).
; 1. L:ODFileSystem (the 68020 build on a 68020 or better)
; 2. DEVS:DOSDrivers/CD0 + CD0.info (an old CD0 is kept in S:)
; 3. Mount CD0: - or, when an old CD0 is mounted already, a restart
FailAt 21
Echo "*NPi4000 CD-ROM (CD0)*N"
If NOT EXISTS DOSDrivers/CD0
  Echo "Bitte per Doppelklick auf das Symbol starten."
  Echo "Please start it with a double-click on its icon."
  Skip ende
EndIf
CPU CHECK 68020 >NIL:
If WARN
  Copy L/ODFileSystem L:ODFileSystem QUIET
Else
  Copy L/ODFileSystem020 L:ODFileSystem QUIET
EndIf
If WARN
  Echo "FEHLER: L:ODFileSystem konnte nicht kopiert werden."
  Echo "ERROR: could not copy L:ODFileSystem."
  Skip ende
EndIf
Echo "L:ODFileSystem ok"
If EXISTS DEVS:DOSDrivers/CD0
  If NOT EXISTS S:CD0.vor-Pi4000
    Copy DEVS:DOSDrivers/CD0 S:CD0.vor-Pi4000 QUIET
    If EXISTS DEVS:DOSDrivers/CD0.info
      Copy DEVS:DOSDrivers/CD0.info S:CD0.vor-Pi4000.info QUIET
    EndIf
    Echo "Altes CD0 gesichert / old CD0 kept: S:CD0.vor-Pi4000"
  EndIf
EndIf
Copy DOSDrivers/CD0 DEVS:DOSDrivers/CD0 QUIET
If WARN
  Echo "FEHLER: DEVS:DOSDrivers/CD0 konnte nicht geschrieben werden."
  Echo "ERROR: could not write DEVS:DOSDrivers/CD0."
  Skip ende
EndIf
Copy DOSDrivers/CD0.info DEVS:DOSDrivers/CD0.info QUIET
Echo "DEVS:DOSDrivers/CD0 ok"
Mount DEVS:DOSDrivers/CD0 >NIL:
If WARN
  Echo "*NFertig. Ein altes CD0 ist noch aktiv: bitte den Amiga neu starten."
  Echo "Done. An old CD0 is still active: please restart the Amiga."
Else
  Echo "*NFertig - CD0 ist da. / Done - CD0 is there."
EndIf
Echo "*NDisc einlegen: F11 -> Laufwerke -> CD0"
Echo "Insert a disc: F11 -> Drives -> CD0"
Lab ende
Echo ""
Ask "Return druecken / press Return"
""")
icon("CD-ROM-Install.info", CD, "C:IconX",
     ("WINDOW=CON:40/30/600/220/Pi4000 CD-ROM/CLOSE",), stack=8192)

# ---- read me (de, en) -------------------------------------------------------
manual_de = """
CD-LAUFWERK CD0 FUER DEN AMIGA (Pi4000)
=======================================

Pi4000 hat ein CD-ROM-Laufwerk: Einheit 4 von bmhd.device. Die Discs
sind Abbilder (.iso, .cue/.bin) im Ordner amiga/iso der SD-Karte und werden
im Menue eingelegt: F11 -> Laufwerke -> CD0.

Damit der Amiga die CD lesen kann, braucht er einmalig ein CD-Dateisystem
und einen Eintrag CD0. Beides ist in diesem Ordner.

SO GEHT'S
---------
1. Den Ordner "tools" als Laufwerk einbinden: F11 -> Laufwerke -> DH1
   (oder ein freies DH) -> [tools], dann Speichern (Neustart).
2. Auf der Workbench das Laufwerk "tools" oeffnen, darin "cd-rom".
3. Doppelklick auf "CD-ROM-Install". Fertig.
4. Disc einlegen: F11 -> Laufwerke -> CD0. Die CD erscheint mit ihrem
   eigenen Namen auf der Workbench.
Danach kann das DH-Laufwerk wieder auf "Aus".

FUER BASTLER: VON HAND
----------------------
In der Shell, in diesem Ordner (cd tools:cd-rom):
  copy L/ODFileSystem020 L:ODFileSystem      (68000: L/ODFileSystem)
  copy DOSDrivers/CD0 DEVS:DOSDrivers/
  copy DOSDrivers/CD0.info DEVS:DOSDrivers/
  mount CD0:
Ein vorhandenes CD0 in DEVS:DOSDrivers vorher sichern oder loeschen
(OS 3.9 hat eins fuer scsi.device Einheit 2) - dann neu starten statt
"mount". Wichtig im Eintrag: Device = bmhd.device, Unit = 4.
Mit dem eigenen CDFileSystem von OS 3.9 geht es auch: in dessen CD0 nur
Device und Unit aendern.

INHALT
------
CD-ROM-Install            das Installationsskript (AmigaDOS, per IconX)
DOSDrivers/CD0(.info)     der Eintrag fuer CD0
L/ODFileSystem(020)       CD-Dateisystem ODFileSystem 1.0.0-rc1 von
                          Stefan Reinauer (BSD-Lizenz, siehe L/ODFileSystem-LICENSE.txt),
                          mit einer kleinen Korrektur von Pi4000: unter
                          Workbench 3.1 blieben CD-Fenster sonst leer

Mehr: https://github.com/simplemusic-repo/Pi4000/blob/main/docs/CDROM.md
"""
manual_en = """
CD DRIVE CD0 FOR THE AMIGA (Pi4000)
===================================

Pi4000 has a CD-ROM drive: unit 4 of bmhd.device. The discs are images
(.iso, .cue/.bin) in the folder amiga/iso on the SD card and are put in
from the menu: F11 -> Drives -> CD0.

To read the CD the Amiga needs, once, a CD file system and an entry CD0.
Both are in this folder.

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

CONTENTS
--------
CD-ROM-Install            the installer (AmigaDOS, through IconX)
DOSDrivers/CD0(.info)     the entry for CD0
L/ODFileSystem(020)       CD file system ODFileSystem 1.0.0-rc1 by
                          Stefan Reinauer (BSD licence, see L/ODFileSystem-LICENSE.txt),
                          with a small fix by Pi4000: under Workbench 3.1
                          CD windows stayed empty without it

More: https://github.com/simplemusic-repo/Pi4000/blob/main/docs/CDROM.md
"""
text("LIESMICH.txt", manual_de)
text("README.txt", manual_en)
icon("LIESMICH.txt.info", PAGE, "SYS:Utilities/MultiView")
icon("README.txt.info", PAGE, "SYS:Utilities/MultiView")
print("ok", out)
