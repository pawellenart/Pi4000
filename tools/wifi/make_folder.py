#!/usr/bin/env python3
"""Pi4000: the folder amiga/hdd/tools/wifi of the image - the network for
the Amiga over the Pi's WLAN, with an installer to double-click.

    make_folder.py AMITCP_NG_LHA AMITCP_NG_SRC OUT_DIR      (OUT_DIR: image/hdd/tools)

AMITCP_NG_LHA is the release archive AmiTCP_NG-v4.1.8.lha and
AMITCP_NG_SRC the matching source archive (git archive of tag v4.1.8) from
https://github.com/MW0MWZ/AmiTCP_NG (GPL-2, Andy Taylor, based on AmiTCP/IP
3.0b2). Both are copied unchanged. Also writes the drawer icons
tools/cd-rom.info and tools/wifi.info. Amiga text files: LF only.
"""
import os, shutil, struct, sys

import lhafile   # pip install lhafile

lha, srcarc, tools = sys.argv[1], sys.argv[2], sys.argv[3]
VERSION = "4.1.8"
out = os.path.join(tools, "wifi")
shutil.rmtree(out, ignore_errors=True)
os.makedirs(out)


def text(path, s):
    p = os.path.join(out, path)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, "w", newline="\n") as f:
        f.write(s.lstrip("\n"))


# ---- Workbench icons (.info), 2 bitplanes -----------------------------------
def icon(path, pixels, default_tool=None, tooltypes=(), stack=8192, drawer=False):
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
    d += struct.pack(">IhhhhHHHIIIIIHI", 0, 0, 0, w, h, 0x0004, 0x0003, 0x0001,
                     1, 0, 0, 0, 0, 0, 1)
    d += struct.pack(">BB", 2 if drawer else 4, 0)        # WBDRAWER / WBPROJECT
    d += struct.pack(">II", 1 if default_tool else 0, 1 if tooltypes else 0)
    d += struct.pack(">ii", -0x80000000, -0x80000000)     # no position
    d += struct.pack(">IIi", 1 if drawer else 0, 0, stack)
    assert len(d) == 78
    if drawer:   # struct DrawerData: a NewWindow, then dd_CurrentX/Y
        d += struct.pack(">hhhhBBIIIIIIIhhHHH", 60, 40, 420, 160, 255, 255,
                         0, 0, 0, 0, 0, 0, 0, 90, 40, 0xFFFF, 0xFFFF, 1)
        d += struct.pack(">ii", 0, 0)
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
    if drawer:   # OS 2 drawer data: dd_Flags, dd_ViewModes (as Workbench likes)
        d += struct.pack(">IH", 0, 0)
    with open(path, "wb") as f:
        f.write(d)


WAVES = [
    "                                ",
    "         ##############         ",
    "      ###..............###      ",
    "    ##....oooooooooooo....##    ",
    "   #...oooo############oooo..#  ",
    "  #..ooo##..............##ooo.# ",
    "   ##o##....oooooooooo....##o#  ",
    "     #....oo##########oo....#   ",
    "      #..oo#..........#oo..#    ",
    "       ##o#...oooooo...#o##     ",
    "         #...o######o...#       ",
    "          #..o#....#o..#        ",
    "           ##o#.oo.#o##         ",
    "             #.oooo.#           ",
    "              #oooo#            ",
    "               #oo#             ",
    "                ##              ",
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
DRAWER = [
    "  ########                      ",
    " #oooooooo#                     ",
    " #oooooooooo################### ",
    " #ooooooooooooooooooooooooooooo# ",
    " ############################### ",
    " #.............................# ",
    " #.............................# ",
    " #..........###########........# ",
    " #..........#ooooooooo#........# ",
    " #..........###########........# ",
    " #.............................# ",
    " #.............................# ",
    " #.............................# ",
    " ############################### ",
]

# ---- AmiTCP_NG: the release, unchanged ----------------------------------------
arc = lhafile.Lhafile(lha)
for info in arc.infolist():
    name = info.filename.replace("\\", "/")
    assert (name.startswith("AmiTCP_NG/") or name == "AmiTCP_NG.info") and ".." not in name.split("/"), name
    dst = os.path.join(out, name)
    if name.endswith("/"):
        os.makedirs(dst, exist_ok=True)
        continue
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    with open(dst, "wb") as f:
        f.write(arc.read(info.filename))
need = ["Libs/bsdsocket.library", "Libs/usergroup.library", "C/AddNetInterface",
        "C/ShowNetStatus", "C/ping", "db/AmiTCP.config", "db/netdb",
        "Devs/Internet/hosts", "S/Network-Startup"]
for n in need:
    assert os.path.isfile(os.path.join(out, "AmiTCP_NG/data", n)), n
os.makedirs(os.path.join(out, "AmiTCP_NG/Source"))
shutil.copy(srcarc, os.path.join(out, "AmiTCP_NG/Source", "AmiTCP_NG-%s-src.tar.gz" % VERSION))
text("AmiTCP_NG/Source/_info.txt", """
The complete source of AmiTCP_NG %s (GNU GPL version 2, see ../COPYING),
exactly as tagged v%s at https://github.com/MW0MWZ/AmiTCP_NG .
Pi4000 ships the program unchanged.
""" % (VERSION, VERSION))

# ---- our own small files ------------------------------------------------------
text("NetInterfaces/uaenet", """
# Pi4000: the network over the Pi's WLAN - uaenet.device unit 0.
# The address comes from Pi4000's own router (DHCP): the Amiga is 10.0.2.15,
# gateway 10.0.2.2, name server 10.0.2.3 - as in WinUAE.
device=uaenet.device
unit=0
configure=dhcp
requiresinitdelay=no
""")
text("Startup/Pi4000-WiFi", """

;BEGIN Pi4000-WiFi
; the network over the Pi's WLAN (uaenet.device) - from amiga/hdd/tools/wifi
If EXISTS SYS:AmiTCP/db
  Assign >NIL: AmiTCP: SYS:AmiTCP
EndIf
If EXISTS DEVS:NetInterfaces/uaenet
  If EXISTS C:AddNetInterface
    Run >NIL: <NIL: C:AddNetInterface DEVS:NetInterfaces/uaenet
  EndIf
EndIf
;END Pi4000-WiFi
""")
text("Startup/AmiTCP_NG.version", "$VER: AmiTCP_NG %s\n" % VERSION)

# ---- the installer -----------------------------------------------------------
text("WiFi-Install", r"""
; Pi4000: the network for the Amiga over the Pi's WLAN - double-click (IconX).
; The network card is uaenet.device unit 0 (in Pi4000, as in WinUAE).
; 1. a TCP/IP stack: Roadshow (OS 3.2) or AmiTCP_NG already there - kept;
;    none there - AmiTCP_NG (free, GPL-2) from the drawer AmiTCP_NG
; 2. DEVS:NetInterfaces/uaenet (DHCP)
; 3. S:User-Startup: starts the network at every start (block Pi4000-WiFi)
; 4. starts the network now
FailAt 21
Echo "*NPi4000 WLAN / WiFi (uaenet.device)*N"
If NOT EXISTS NetInterfaces/uaenet
  Echo "Bitte per Doppelklick auf das Symbol starten."
  Echo "Please start it with a double-click on its icon."
  Skip ende
EndIf
If EXISTS LIBS:AmiTCP_NG.version
  Echo "AmiTCP_NG ist schon da / is there already."
  Skip iface
EndIf
If EXISTS LIBS:bsdsocket.library
  If EXISTS C:AddNetInterface
    Echo "Roadshow ist da (OS 3.2) / Roadshow is there (OS 3.2)."
    Skip iface
  EndIf
  Echo "Ein anderer TCP/IP-Stack ist installiert (z.B. Genesis, Miami)."
  Echo "Another TCP/IP stack is installed (e.g. Genesis, Miami)."
  Echo "Den kann man selbst einrichten: uaenet.device, Einheit 0, DHCP."
  Echo "It can be set up by hand: uaenet.device, unit 0, DHCP."
  Echo "Oder hier AmiTCP_NG dazu installieren (der alte bleibt gesichert)."
  Echo "Or install AmiTCP_NG here alongside (the old one is kept)."
  Ask "AmiTCP_NG installieren / install AmiTCP_NG? (y/n)"
  If NOT WARN
    Skip ende
  EndIf
  If EXISTS SYS:Libs/bsdsocket.library
    If NOT EXISTS SYS:Libs/bsdsocket.library.vor-Pi4000
      Copy SYS:Libs/bsdsocket.library SYS:Libs/bsdsocket.library.vor-Pi4000 QUIET
      Echo "Alte / old bsdsocket.library: SYS:Libs/bsdsocket.library.vor-Pi4000"
    EndIf
  EndIf
EndIf

Echo "AmiTCP_NG wird installiert / installing AmiTCP_NG ..."
Copy AmiTCP_NG/data/Libs/bsdsocket.library LIBS: QUIET
If WARN
  Echo "FEHLER: LIBS:bsdsocket.library konnte nicht kopiert werden."
  Echo "ERROR: could not copy LIBS:bsdsocket.library."
  Skip ende
EndIf
Copy AmiTCP_NG/data/Libs/usergroup.library LIBS: QUIET
Copy AmiTCP_NG/data/C/#? C: QUIET
If WARN
  Echo "FEHLER: die Befehle konnten nicht nach C: kopiert werden."
  Echo "ERROR: could not copy the commands to C:."
  Skip ende
EndIf
If NOT EXISTS SYS:AmiTCP
  MakeDir SYS:AmiTCP
EndIf
If NOT EXISTS SYS:AmiTCP/db
  MakeDir SYS:AmiTCP/db
EndIf
If NOT EXISTS SYS:AmiTCP/db/AmiTCP.config
  Copy AmiTCP_NG/data/db/AmiTCP.config SYS:AmiTCP/db/ QUIET
EndIf
If NOT EXISTS SYS:AmiTCP/db/netdb
  Copy AmiTCP_NG/data/db/netdb SYS:AmiTCP/db/ QUIET
EndIf
Assign >NIL: AmiTCP: SYS:AmiTCP
If NOT EXISTS DEVS:Internet
  MakeDir DEVS:Internet
EndIf
If NOT EXISTS DEVS:Internet/hosts
  Copy AmiTCP_NG/data/Devs/Internet/hosts DEVS:Internet/ QUIET
EndIf
If NOT EXISTS S:Network-Startup
  Copy AmiTCP_NG/data/S/Network-Startup S: QUIET
EndIf
Copy Startup/AmiTCP_NG.version LIBS:AmiTCP_NG.version QUIET
Echo "AmiTCP_NG ok (SYS:AmiTCP, LIBS:, C:)"

Lab iface
If NOT EXISTS DEVS:NetInterfaces
  MakeDir DEVS:NetInterfaces
EndIf
Copy NetInterfaces/uaenet DEVS:NetInterfaces/uaenet QUIET
If WARN
  Echo "FEHLER: DEVS:NetInterfaces/uaenet konnte nicht geschrieben werden."
  Echo "ERROR: could not write DEVS:NetInterfaces/uaenet."
  Skip ende
EndIf
Echo "DEVS:NetInterfaces/uaenet ok"

Search >NIL: S:User-Startup "BEGIN Pi4000-WiFi" QUIET
If WARN
  If EXISTS S:User-Startup
    Join S:User-Startup Startup/Pi4000-WiFi AS T:Pi4000-WiFi-us
    Copy T:Pi4000-WiFi-us S:User-Startup QUIET
    Delete >NIL: T:Pi4000-WiFi-us QUIET
  Else
    Copy Startup/Pi4000-WiFi S:User-Startup QUIET
  EndIf
  Echo "S:User-Startup ok (Netz bei jedem Start / network at every start)"
EndIf

Echo "*NNetzwerk startet / starting the network ..."
If EXISTS SYS:AmiTCP/db
  Assign >NIL: AmiTCP: SYS:AmiTCP
EndIf
C:AddNetInterface DEVS:NetInterfaces/uaenet
If WARN
  Echo "(laeuft schon? Nach einem Neustart startet es von selbst.)"
  Echo "(running already? After a restart it starts by itself.)"
EndIf
If EXISTS C:ShowNetStatus
  C:ShowNetStatus
EndIf
Echo "*NFertig. Die Verbindung ins Netz geht ueber das WLAN des Pi:"
Echo "F11 -> WLAN muss 'verbunden' zeigen. Test in der Shell: ping aminet.net"
Echo "Done. The way out goes through the Pi's WLAN:"
Echo "F11 -> WLAN must say 'connected'. Test in a Shell: ping aminet.net"
Lab ende
Echo ""
Ask "Return druecken / press Return"
""")
icon(os.path.join(out, "WiFi-Install.info"), WAVES, "C:IconX",
     ("WINDOW=CON:40/30/600/240/Pi4000 WLAN/CLOSE",), stack=16384)

# ---- read me (de, en) ---------------------------------------------------------
manual_de = """
NETZWERK FUER DEN AMIGA UEBER DAS WLAN DES PI (Pi4000)
======================================================

Pi4000 hat eine Netzwerkkarte fuer den Amiga: uaenet.device, Einheit 0 -
derselbe Name wie in WinUAE. Sie geht ueber das WLAN des Pi ins Netz.
Pi4000 ist dabei ein kleiner Router wie das "slirp" von WinUAE:

  Amiga        10.0.2.15        (bekommt er per DHCP)
  Gateway      10.0.2.2
  Nameserver   10.0.2.3         (fragt den Nameserver des WLANs)
  Netzmaske    255.255.255.0

Der Amiga kommt damit ins Internet und ins Heimnetz (Web, FTP, Mail,
IRC, ping ...). Von aussen ist er nicht erreichbar - wie hinter einem
Router ohne Portfreigaben.

VORAUSSETZUNG
-------------
WLAN im Menue einrichten: F11 -> WLAN -> Netzwerk waehlen, Passwort.
Der Status muss "verbunden" zeigen.

SO GEHT'S
---------
1. Den Ordner "tools" als Laufwerk einbinden: F11 -> Laufwerke -> DH1
   (oder ein freies DH) -> [tools], dann Speichern (Neustart).
2. Auf der Workbench das Laufwerk "tools" oeffnen, darin "wifi".
3. Doppelklick auf "WiFi-Install". Fertig.
Danach kann das DH-Laufwerk wieder auf "Aus".

Was das Skript macht:
- OS 3.2 (Roadshow ist dabei): nur die Schnittstelle einrichten.
- Kein TCP/IP-Stack da (OS 3.1, OS 3.9 ohne eingerichtetes Genesis):
  AmiTCP_NG installieren - frei, ohne Zeitlimit, GPL (Ordner AmiTCP_NG,
  mit Quelltext). Es kommt nach SYS:AmiTCP, LIBS: und C:.
- Ein anderer Stack (Genesis, Miami ...): er fragt, ob AmiTCP_NG dazu
  soll; sonst den eigenen Stack von Hand einrichten (siehe unten).
- DEVS:NetInterfaces/uaenet schreiben (DHCP).
- Einen Block "Pi4000-WiFi" an S:User-Startup anhaengen: das Netz
  startet dann bei jedem Start von selbst.
- Das Netz gleich starten. Test in der Shell: ping aminet.net

FUER BASTLER: VON HAND
----------------------
Roadshow (OS 3.2) oder AmiTCP_NG:
  copy NetInterfaces/uaenet DEVS:NetInterfaces/
  AddNetInterface DEVS:NetInterfaces/uaenet
  (in S:User-Startup dieselbe Zeile, damit es bei jedem Start kommt)
AmiTCP_NG selbst: der Ordner AmiTCP_NG enthaelt das unveraenderte
Archiv mit dessen eigenem Installer (Install-AmiTCP_NG, braucht das
Programm "Installer"). Danach wie oben.
Genesis (OS 3.9): im Genesis-Assistenten als Treiber "uaenet.device",
Einheit 0, und DHCP waehlen.
Jeder andere Stack: SANA-II-Geraet uaenet.device, Einheit 0, Ethernet,
DHCP - oder fest: Adresse 10.0.2.15, Maske 255.255.255.0,
Gateway 10.0.2.2, Nameserver 10.0.2.3.
Rueckgaengig: den Block ";BEGIN Pi4000-WiFi" ... ";END Pi4000-WiFi" aus
S:User-Startup loeschen; DEVS:NetInterfaces/uaenet loeschen.

INHALT
------
WiFi-Install              das Installationsskript (AmigaDOS, per IconX)
NetInterfaces/uaenet      die Schnittstelle (Roadshow/AmiTCP_NG-Format)
Startup/                  der Block fuer S:User-Startup, die Kennung
                          LIBS:AmiTCP_NG.version
AmiTCP_NG/                AmiTCP_NG %(v)s von Andy Taylor (MW0MWZ), auf
                          Grundlage von AmiTCP/IP 3.0b2 - GNU GPL Version 2,
                          siehe AmiTCP_NG/COPYING; unveraendert, Quelltext
                          in AmiTCP_NG/Source.
                          https://github.com/MW0MWZ/AmiTCP_NG

Mehr: https://github.com/simplemusic-repo/Pi4000/blob/main/docs/NETWORK.md
""" % {"v": VERSION}
manual_en = """
NETWORK FOR THE AMIGA OVER THE PI'S WLAN (Pi4000)
=================================================

Pi4000 has a network card for the Amiga: uaenet.device, unit 0 - the
same name as in WinUAE. It goes out through the Pi's WLAN. Pi4000 acts
as a small router, like WinUAE's "slirp":

  Amiga        10.0.2.15        (it gets this by DHCP)
  Gateway      10.0.2.2
  Name server  10.0.2.3         (asks the WLAN's name server)
  Netmask      255.255.255.0

That gets the Amiga onto the internet and the home network (web, FTP,
mail, IRC, ping ...). It cannot be reached from outside - as behind a
router without port forwarding.

FIRST
-----
Set up WLAN in the menu: F11 -> WLAN -> pick the network, password.
The status must say "connected".

HOW TO
------
1. Make the folder "tools" a drive: F11 -> Drives -> DH1 (or a free DH)
   -> [tools], then Save (restarts).
2. On the Workbench, open the drive "tools", in it "wifi".
3. Double-click "WiFi-Install". Done.
Afterwards the DH drive can go back to "Off".

What the script does:
- OS 3.2 (has Roadshow): only sets up the interface.
- No TCP/IP stack yet (OS 3.1, OS 3.9 without Genesis set up): installs
  AmiTCP_NG - free, no time limit, GPL (drawer AmiTCP_NG, with source).
  It goes to SYS:AmiTCP, LIBS: and C:.
- Another stack (Genesis, Miami ...): it asks whether to add AmiTCP_NG;
  otherwise set up your own stack by hand (see below).
- Writes DEVS:NetInterfaces/uaenet (DHCP).
- Appends a block "Pi4000-WiFi" to S:User-Startup: the network then
  starts by itself at every start.
- Starts the network now. Test in a Shell: ping aminet.net

FOR NERDS: BY HAND
------------------
Roadshow (OS 3.2) or AmiTCP_NG:
  copy NetInterfaces/uaenet DEVS:NetInterfaces/
  AddNetInterface DEVS:NetInterfaces/uaenet
  (the same line in S:User-Startup to have it at every start)
AmiTCP_NG itself: the drawer AmiTCP_NG holds the unchanged archive with
its own installer (Install-AmiTCP_NG, needs the "Installer" program).
Then as above.
Genesis (OS 3.9): in the Genesis wizard pick the driver "uaenet.device",
unit 0, and DHCP.
Any other stack: SANA-II device uaenet.device, unit 0, Ethernet, DHCP -
or fixed: address 10.0.2.15, mask 255.255.255.0, gateway 10.0.2.2,
name server 10.0.2.3.
To undo: delete the block ";BEGIN Pi4000-WiFi" ... ";END Pi4000-WiFi"
from S:User-Startup; delete DEVS:NetInterfaces/uaenet.

CONTENTS
--------
WiFi-Install              the installer (AmigaDOS, through IconX)
NetInterfaces/uaenet      the interface (Roadshow/AmiTCP_NG format)
Startup/                  the block for S:User-Startup, the marker
                          LIBS:AmiTCP_NG.version
AmiTCP_NG/                AmiTCP_NG %(v)s by Andy Taylor (MW0MWZ), based on
                          AmiTCP/IP 3.0b2 - GNU GPL version 2, see
                          AmiTCP_NG/COPYING; unchanged, source in
                          AmiTCP_NG/Source.
                          https://github.com/MW0MWZ/AmiTCP_NG

More: https://github.com/simplemusic-repo/Pi4000/blob/main/docs/NETWORK.md
""" % {"v": VERSION}
text("LIESMICH.txt", manual_de)
text("README.txt", manual_en)
icon(os.path.join(out, "LIESMICH.txt.info"), PAGE, "SYS:Utilities/MultiView")
icon(os.path.join(out, "README.txt.info"), PAGE, "SYS:Utilities/MultiView")

# ---- the drawers in tools ------------------------------------------------------
for d in ("cd-rom", "wifi"):
    icon(os.path.join(tools, d + ".info"), DRAWER, drawer=True)
print("ok", out)
