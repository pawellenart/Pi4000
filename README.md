# Pi4000

> **Coming from an earlier test image?** If there is a file `log.txt` in the
> folder `amiga/sys` on the SD card, Pi4000 keeps a diagnostic log. It is only
> meant for tests and slows the Amiga down a little. Delete it unless you are
> asked for a log. Since v1.30 Pi4000 no longer makes this file by itself.

> **Do games stutter while scrolling?** Out of the box Pi4000 uses the
> resolution your monitor likes best – often at 60 Hz. For silky-smooth
> scrolling like on a real Amiga (PAL, 50 Hz): set **F11 → Display → HDMI output**
> to **720p** or **1080p**, then **Save** – the Pi restarts and runs at 50 Hz
> from then on.

> **AROS starts although your Kickstart is on the card?** Copying the ROM is not
> enough: choose it in **F11 → System → Kickstart**, then **Save**.

> **The SD card is prepared the first time it goes into the Pi.** The image
> holds only the small boot partition. On the first start Pi4000 makes the data
> partition **PI4000** (exFAT) on the rest of the card, as large as the card
> allows, and copies the starter files into it. That takes a few seconds.
> Then a welcome window shows where Kickstart ROMs, HDFs, hard disk folders and
> ADFs go. This keeps the release downloads only a few MB in size.

<p align="center"><a href="https://ko-fi.com/benticker"><img src="https://ko-fi.com/img/githubbutton_sm.svg" alt="Support Pi4000 on Ko-fi" height="32"></a></p>

![Pi4000 boot screen](docs/images/boot-screen.png)

<p align="center"><img src="docs/images/sysinfo.png" alt="SysInfo on Pi4000: 68040 with FPU, AGA (Alice/Lisa), PAL"></p>

**A standalone Amiga on the Raspberry Pi – no Linux, no real Amiga, no PiStorm.**

Pi4000 starts directly ("bare metal") on the Raspberry Pi and at its core is
an **Amiga 4000**: a 68040 JIT (Emu68) runs the Amiga code, a virtual AGA
chipset (from AGA-Storm) makes picture and sound. The Pi provides HDMI for
picture and sound, USB for keyboard, mouse and controllers, and the SD card as
storage. Handling and folders follow
[BMCA](https://github.com/simplemusic-repo/bmca).

Pi4000 is a further development of *EMU68AGA Bare Metal* (Future Retro
Fusion). The actual emulator comes from **Emu68** and **AGA-Storm** – see
[Origins, thanks and licences](#origins-thanks-and-licences).

## What it does

- Runs on **Raspberry Pi 3A+, 3B, 3B+, Zero 2 W, 4 and 400** (the image picks
  the right kernel by itself)
- **Raspberry Pi 500: in development.** Picture, sound, keyboard, mouse and SD card
  work, network and Bluetooth do not yet: [what works](#raspberry-pi-500)
- Settings in `amiga/config/A4000.uae` in WinUAE/Amiberry format
- Kickstart from `amiga/rom` (`kick13.rom`, `kick20.rom`, `kick31.rom` …),
  also recognised by its contents
- Up to 4 floppy drives, floppies from `amiga/adf` with subfolders, inserted
  with **F12** or **Ctrl + Tab**; whatever the Amiga writes to a floppy (saved
  games …) ends up in the `.adf` file
- Up to 4 hard disks DH0–DH3: `.hdf` images from `amiga/hdf` (also with RDB,
  PFS3/SFS from the image, also over 4 GB) and subfolders of `amiga/hdd`
  (read and write); DH0 boots
- Data partition **exFAT** (drive PI4000, readable on a PC with Windows, macOS
  and Linux) – Pi4000 makes it by itself on the first start, across the whole card
- Sound over the headphone jack (default, Pi 3), HDMI or – on Pi 4/400 – a USB
  sound card (appears in the menu under Sound → Sound output once one is found),
  keyboard joystick (arrows + left Ctrl and others)
- Settings menu **F11** (Pi 400: **Ctrl + Esc**) like BMCA: areas on the left
  (System, Memory, Display, Drives, Controller, Bluetooth, WLAN, Sound, Menu),
  settings on the right; floppy menu **F12** (Pi 400: **Ctrl + Tab**)
- Menus in **English** (default) or **German** (F11 → Menu → Language)
- Chip RAM 512 KB / 1 MB / 2 MB, about 1 GB Fast RAM (128 MB Zorro III plus the
  Pi's RAM that Emu68 adds), AGA or ECS
- PAL at 50 Hz (default), NTSC at 60 Hz – the HDMI rate follows the setting;
  with 720p and 1080p the video standard can be switched while running
- A picture on every monitor, also through HDMI-DVI adapters; HDMI output
  automatic (at most 720p) or fixed 720p, 1080p or the monitor's resolution
- Correct aspect ratio also on 4:3 and 5:4 monitors (from the monitor's EDID);
  scanlines, CRT mask, flicker fixer, brightness, gamma
- USB keyboard and mouse with wheel (Pi 3, Pi 4/400), USB controllers (Pi 3)
- Pair Bluetooth controllers (F11 → Bluetooth); paired ones connect by
  themselves on the next start
- **WLAN** (F11 → WLAN): pick a network from the list, enter the password
  (WPA2), done. Then files can be uploaded from a PC, Mac, tablet or phone in the
  browser to `amiga/rom`, `adf`, `hdf`, `hdd` and `config` (`http://pi4000.local`,
  on Windows also `http://pi4000`, or the IP address from the menu). The Pi also
  appears as **PI4000** under "Network" in Windows Explorer and the Mac Finder:
  share `\\PI4000\amiga` (Mac: `smb://pi4000.local/amiga`), any user name,
  password `amiga`. The A4000's battery clock is set from the internet time
- RTG (Picasso96) with the built-in graphics card **uaegfx** (like WinUAE):
  install Picasso96, choose "uaegfx", done – modes up to 1920x1080 in 8, 16 and
  32 bit, with a hardware mouse pointer (Pi 4/400). Picasso96 does not start next to
  CyberGraphX: remove that first
- Floppy turbo and Pi clock (100–60 %) in the menu; make a new empty hard disk
  (`.hdf`) right from the menu
- Screenshot with **Print** into `amiga/scr`, your own start picture from
  `amiga/splash`
- While a menu is open the Amiga stands still; with **Shift + F11**
  (**Ctrl + Shift + Esc**) it can also be paused and resumed without a menu
- Amiga reset with **Ctrl + both Amiga keys** (Windows keys), **Ctrl + left Alt + F11**
  or in the menu under System; restart the Pi with **Ctrl + left Shift + F11** or
  **Ctrl + left Shift + Backspace**
- The A4000's clock (Prefs/Time) keeps running and is remembered in `amiga/dat/uhr.txt`
- F11 → **Power off**, **Fn + F10** (Pi 400) or **Ctrl + F10**: locks all
  input, lets the Amiga finish writing to its drives, saves floppies and clock,
  then a window tells you when the power may go off
- On the very first start a welcome window with the folders for your own files

## Documentation

| Guide | For |
|---|---|
| [Setting up and running](docs/SETUP.md) | Writing the card, Kickstart, floppies, hard disks, Workbench, troubleshooting |
| [Building](docs/BUILDING.md) | Making the image yourself, on Windows (WSL) or Linux |
| [Raspberry Pi 500](docs/PI500.md) | What works, how to build and test it, technical notes; **in development** |
| [Known issues](KNOWN_ISSUES.md) | What does not work, or only partly |

## Quick start

The short version of [docs/SETUP.md](docs/SETUP.md):

1. Write the image (`Pi4000v….img.xz`) to an SD card with the Raspberry Pi
   Imager or balenaEtcher.
2. Card into the Pi, power on. **On the first start** Pi4000 sets up the data
   partition **PI4000** (exFAT) on the rest of the card and copies the starter
   files into it – depending on the card's size this takes a few seconds.
   Then the Amiga starts with the free AROS Kickstart and shows a welcome
   window: how large the data partition is now and which files go into which
   folder. It only appears on this very first start. **Continue** closes it,
   **Power off** shuts down.

   ![Welcome window](docs/images/welcome.png)
3. Switch the Pi off, card into the PC. Open the drive **PI4000** and put your
   own files there:
   - Kickstart ROMs into `amiga/rom` (e.g. `kick31.rom`)
   - floppies into `amiga/adf`, hard disk images into `amiga/hdf`

   With WLAN this also works without taking the card out: over the network
   share or the file page in the browser.
4. Card back into the Pi. **Choose your Kickstart: F11 → System → Kickstart,
   then Save.** Until then the free AROS keeps starting. The Pi restarts with it.
5. Insert a floppy with **F12**, or choose a hard disk in **F11 → Drives → DH0**
   and **Save**.
6. To switch off: **F11 → Power off**, then wait for the message.

No Kickstart ROMs, no AmigaOS and no games are included.

## Folders on the SD card (drive "PI4000")

| Folder | Contents |
|---|---|
| `amiga/rom` | Kickstart ROMs, best named `kick13.rom`, `kick20.rom`, `kick30.rom`, `kick31.rom`; AROS as `aros.rom` |
| `amiga/adf` | Floppy images (`.adf`), subfolders welcome |
| `amiga/config` | `A4000.uae` – the Amiga's settings (your own WinUAE/Amiberry config can go in under this name) |
| `amiga/hdf` | Hard disk images (`.hdf`), also one folder deeper |
| `amiga/hdd` | Subfolders the Amiga sees as hard disks (read and write) |
| `amiga/splash` | Your own start picture: `start.png` or `start.jpg` replaces the built-in picture at the start (scaled to fit, without distortion). Older cards: `amiga/startbild` still works |
| `amiga/scr` | Screenshots: the **Print** key saves the HDMI picture here as `ShotNNN.png` (without menu and messages) |
| `amiga/dat` | Pi4000's own files (`amiga/` holds only folders): |
| `amiga/dat/bm-amiga.ini` | Menu language, floppy turbo, Pi clock, mouse speed, sound (output, stereo, filter), Bluetooth on/off, welcome window |
| `amiga/dat/uhr.txt` | The Amiga's clock at the last power-off – Pi4000 makes it by itself |
| `amiga/sys/log.txt` | The only file in `amiga/sys`, which is also on the network share. For troubleshooting: only while this file exists, Pi4000 collects a log and writes it into it. Make an empty file with this name to switch the log on, delete it to switch it off |
| `amiga/dat/monitor.txt`, `bluetooth.txt` | Screen size and paired controllers – Pi4000 makes them by itself |
| `amiga/dat/wlan.txt` | WLAN on/off, the last chosen network with its password and the password of the network share (`smb_password=`, default `amiga`), all in plain text – Pi4000 makes it by itself |
| `amiga/bt`, `amiga/wlan` | Firmware for the Pi's radio chip (Bluetooth and WLAN), with licence |

The SD card belongs to Pi4000 alone. The Amiga itself has no direct access to
it; it is only handed floppies and hard disks.

## Keys

| Key | Function |
|---|---|
| **F11** or **Ctrl + Esc** | Settings |
| **Shift + F11** or **Ctrl + Shift + Esc** | Pause / resume the Amiga |
| **F12** or **Ctrl + Tab** | Floppy menu (keys 1–4 = DF0–DF3) |
| **Esc** | One step back in the menu |
| **Ctrl + both Amiga keys** (Windows keys) | Amiga reset |
| **Ctrl + left Alt + F11** | Amiga reset |
| **Ctrl + left Shift + F11** or **Ctrl + left Shift + Backspace** | Restart the whole Pi |
| **Fn + F10** (Pi 400) or **Ctrl + F10** | Power off the Pi: input locked, the Amiga finishes writing, a window in the middle tells you when the power may go off |
| **Print** | Screenshot (PNG) into `amiga/scr` |

Keyboards without F11/F12 (e.g. the **Raspberry Pi 400**) use the shortcuts with **left Ctrl** + **Esc** or **Tab**.
Without a right Windows key (Pi 400) the Amiga reset is in the F11 menu under **System**.
All keys are also listed in the F11 menu under **Help > Keys**.

![F11 > Help > Keys](docs/images/help-keys.png)

In the menus: **Up/Down** choose, **Left/Right** change, **Enter** (or Space)
open/do it, **Backspace** or **Esc** one step back (at the top Esc closes the
menu), **F11**/**F12** close at once. Held arrow keys repeat.

### Settings (F11)

![F11 menu](docs/images/menu-f11.png)

| Area | Contents |
|---|---|
| System | Kickstart, CPU (always 68040 JIT), CPU speed (full or like a real 68000 to 68060), Pi clock, measured clock and temperature, chipset AGA/ECS, video standard PAL/NTSC, Amiga reset |
| Memory | Chip RAM, Fast RAM (Zorro III card, 128 MB), Emu68 RAM (the Pi's RAM, about 880 MB) – each free / total |
| Display | Scanlines, shape, CRT mask, look, size, scale, brightness, gamma, flicker fixer, softening (Soft H/V), HDMI output |
| Drives | Number of floppy drives, floppy turbo, hard disks DH0–DH3, make a new hard disk |
| Controller | Amiga port, button mapping (fire, fire 2, jump), autofire, keyboard joystick, mouse speed |
| Bluetooth | Search for controllers, pair, show paired ones |
| WLAN | On/off, network (Enter: list of networks, then password), status, address of the file page, network share and its password |
| Sound | Sound output (HDMI, jack, USB sound card), volume, stereo, audio filter, sound channels |
| Menu | Language English / Deutsch |

![F11 > WLAN](docs/images/menu-wlan.png)

Below them, the actions:

- **Save** – writes everything into `A4000.uae`. After changes to Kickstart,
  chipset, video standard or RAM the Pi restarts afterwards (the menu then
  shows "+ restart").
- **Defaults** – resets the settings to the shipped state
- **Restart** – restarts without saving
- **Close**

### Floppies (F12)

![F12 floppy menu](docs/images/menu-f12.png)

Left/Right chooses **DF0** to **DF3** or **RESET**, Up/Down the image, Enter
inserts it or opens a folder, Backspace goes one folder up. When saving (F11)
Pi4000 remembers what is in the drives.

## The configuration (A4000.uae)

The settings live in `amiga/config/A4000.uae`, in the same format as WinUAE and
Amiberry. You can put your own config there under this name. Pi4000 reads
these entries:

| Entry | Meaning |
|---|---|
| `kickstart_rom_file` | File in `amiga/rom` (`kick31`, `kick13` … or the full name; also WinUAE paths like `C:\…\kick40068.A1200`). `:AROS` = AROS (as shipped), empty = the first Kickstart 3.1 in the folder, `:BUILTIN` = the built-in ROM. Not found = AROS. Details: [docs/SETUP.md](docs/SETUP.md#3-kickstart) |
| `chipset` | `aga` or `ecs` (`ocs`, `ecs_agnus`, `ecs_denise` run as ECS) |
| `ntsc` | `false` = PAL (50 Hz), `true` = NTSC (60 Hz) |
| `chipmem_size` | `1` = 512 KB, `2` = 1 MB, `4` = 2 MB |
| `bogomem_size` | Slow RAM is added to the Chip RAM |
| `z3mem_size`, `fastmem_size` | Not used: Fast RAM is always the maximum |
| `nr_floppies` | Number of floppy drives, 1 to 4 (default 4) |
| `floppy0` … `floppy3` | Floppy inserted at the start |
| `hardfile2` | Hard disk image, for example `rw,DH0:amiga/hdf/Work.hdf,0,0,0,512,0,,uae0`. Set it in F11 → Drives |
| `filesystem2` | Folder as a hard disk, for example `rw,DH0:Work:amiga/hdd/Work,0`. The last number is the boot priority |
| `bm_*` | Display settings (written when saving) |

The CPU is always Emu68's 68040 JIT; `cpu_*` entries are ignored. All other
lines stay unchanged when saving. Older games that expect a slow 68000 are best
started through WHDLoad.

## Display

The HDMI output adapts to the monitor by itself. The first start takes what the
monitor itself reports as its default, just like the Pi without a card: every
monitor shows a picture, also through an HDMI-DVI adapter. After that Pi4000
picks 720p at 50 Hz (60 Hz with NTSC) if the monitor offers it, otherwise 576p
(480p). If it offers none, like many older PC monitors, its own default stays,
at most in 720p size. In the F11 menu under Display → HDMI output, 720p, 1080p
or the monitor's resolution can also be fixed (restart). PAL is always 50 Hz,
NTSC always 60 Hz (PAL has exactly 49.92 frames/s: about every 12 seconds one
frame is shown twice, in return the HDMI timing never changes). The video
standard can be switched at once in the F11 menu (System) with 720p and 1080p:
the HDMI picture changes to 50 or 60 Hz without a restart, the monitor
resyncs briefly, and the Amiga restarts in the new standard (reset). With
**Save** the choice stays after the next power-on as well. With 576p/480p,
"monitor resolution" and "automatic (monitor)" the change needs a restart.
Monitors that squeeze the 16:9 signal to 4:3 or 5:4 are recognised by their EDID
and the picture is drawn correspondingly wider. If a monitor stays dark, put
`pi4000_hdmi=auto`, `hdmi_group=0` into `config.txt`: then the monitor's
default applies.

## Hardware

- **Raspberry Pi 3A+, 3B, 3B+, Zero 2 W** – full support, sound also over the
  headphone jack
- **Raspberry Pi 4 / 400** – their own kernel (chosen automatically): SD card,
  USB keyboard and mouse, Bluetooth controllers, WLAN, HDMI sound and USB sound
  cards; USB gamepads and USB sticks are not tested there yet
- **Raspberry Pi 500** – in development, with a kernel and a card image of its own,
  see below

### Raspberry Pi 500

Developed and tested on a Raspberry Pi 500 with 8 GB. The aim is to match the Pi 4 and
400; there are no extra features. Its version number ends in `-500` (F11 shows
`v1.38-500`).

| | State on the Pi 500 |
|---|---|
| Start, all four cores, SD card, settings, Kickstart ROMs, floppies | Works |
| HDMI picture, 1080p | Works |
| PAL at 50 Hz, smooth scrolling | Works, also switching PAL/NTSC in the menu |
| HDMI sound | Works (48 kHz stereo); longest logged run so far: 32 minutes |
| Hard disks (`.hdf`) | Making a new one in the menu works; using one is not tested yet |
| Built-in keyboard, USB mouse, menus | Works |
| USB hubs, USB sound cards | Built in, not tested yet |
| RTG (Picasso96) | Not tested yet; 8-bit modes are still missing |
| HDMI output (720p, 1080p …) in the menu | No effect: the Pi 500's firmware chooses the resolution |
| WLAN, Bluetooth, CRT effects | Not yet |
| Headphone jack | The Pi 500 has none: sound goes to HDMI |

Tried so far: AROS, Kickstart 3.1 (A4000), SysInfo and Pinball Dreams.

The normal image and the releases **do not start on a Pi 500**. Its card is built
separately, from PowerShell in the source folder:

```powershell
wsl -d Ubuntu -- bash scripts/wsl-build.sh pi500-amiga
```

Write the result, `work/out/Pi500-amiga-test.img`, to an SD card. As with
the other Pis, the first start makes the data partition **PI4000**, as large as the card
allows, and then shows the welcome window. Connect the monitor to the HDMI port next to the power socket.
Progress, open points and technical notes: [docs/PI500.md](docs/PI500.md).

## Status

What changed in each version: [docs/CHANGELOG.md](docs/CHANGELOG.md)

Pi4000 is in development. Known limitations are listed in
[KNOWN_ISSUES.md](KNOWN_ISSUES.md).

## Building it yourself

On Windows with WSL (Ubuntu), from PowerShell in the source folder:

```powershell
wsl -d Ubuntu -- bash scripts/wsl-build.sh setup
```
```powershell
wsl -d Ubuntu -- bash scripts/wsl-build.sh image
```

The first command installs the tools, once. The second one builds both kernels
and the SD image into `work/out/`. Linux, single steps, options, tests and
troubleshooting: [docs/BUILDING.md](docs/BUILDING.md).

The default configuration is in `image/config/A4000.uae`; when building it is
also embedded into the kernel (`scripts/gen-default-cfg.py`), the version number
comes from `VERSION`. The menu pictures on this page come from
`tools/tests/osd/run_osd_preview.sh`, the boot picture from `tools/mklogo_boing.py`.

## Origins, thanks and licences

Pi4000 stands on the shoulders of these projects:

- **Emu68** – Michal Schulz and contributors (68k JIT, MPL-2.0)
- **AGA-Storm** (formerly AGA-PiStorm) – Astair86 and contributors
  (virtual AGA chipset, GPL-2.0-only)
- **PiStorm** – Claude Schwarz and contributors
- **UAE / WinUAE** – Bernd Schmidt, Toni Wilen and the UAE authors
- **TinyUSB** – Ha Thach and contributors (USB, MIT)
- **EMU68AGA Bare Metal** – Future Retro Fusion (bare-metal integration)

Please support the original projects directly:
[AGA-Storm](https://astair86.itch.io/aga-storm) ·
[Emu68](https://github.com/michalsc/Emu68) ·
[Emu68-tools](https://github.com/michalsc/Emu68-tools)

Special thanks to **Gennaro gtv3000** for kernel and joypad tests during the
EMU68AGA development.

All licences and notices of the original projects are kept: see
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md), [LICENSE-FRF.md](LICENSE-FRF.md),
`machine/COPYING`, `machine/MPL-2.0.txt` and the headers of the source files.
Even a hobby project has to meet these licence duties when passing it on.
