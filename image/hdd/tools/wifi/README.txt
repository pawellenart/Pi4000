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
AmiTCP_NG/                AmiTCP_NG 4.1.8 by Andy Taylor (MW0MWZ), based on
                          AmiTCP/IP 3.0b2 - GNU GPL version 2, see
                          AmiTCP_NG/COPYING; unchanged, source in
                          AmiTCP_NG/Source.
                          https://github.com/MW0MWZ/AmiTCP_NG

More: https://github.com/simplemusic-repo/Pi4000/blob/main/docs/NETWORK.md
