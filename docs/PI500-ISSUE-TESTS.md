# Raspberry Pi 500: tests from the original project's closed issues

The 16 closed issues of [simplemusic-repo/Pi4000](https://github.com/simplemusic-repo/Pi4000/issues?q=is%3Aissue+state%3Aclosed),
read on 2026-12-21, each turned into a check for the Pi 500. The fixes were made and confirmed on other models. Evidence
comes from the [development log](PI500.md#development-log) and the logs of the Pi 500.

- **PROVEN**: the issue's case passed on the real Pi 500.
- **PARTLY**: a related or smaller case passed; the test column says what is missing.
- **OPEN**: never tried on the Pi 500.
- **BLOCKED**: needs WLAN, which the Pi 500 kernel does not have yet (stage 5).

Result: 3 proven, 4 partly, 6 open, 3 blocked (2026-12-21).

| Issue | Subject | Status | Evidence on the Pi 500 | Test still needed | Pass when |
|---|---|---|---|---|---|
| [1](https://github.com/simplemusic-repo/Pi4000/issues/1) | Wrong colours in 32-bit RTG | **OPEN** | None with Picasso96 | T6 | Red, blue and icon colours right, also after changing between 16 and 32 bit |
| [2](https://github.com/simplemusic-repo/Pi4000/issues/2) | WLAN for the Amiga | **BLOCKED** | – | T12 | The Amiga reaches the internet |
| [3](https://github.com/simplemusic-repo/Pi4000/issues/3) | Making an HDF takes hours | **PARTLY** | 1000, 500 and 500 MB made, full size (2026-12-20). Time not noted | T2: 2 GB, with a stopwatch | Ready in seconds, full size |
| [4](https://github.com/simplemusic-repo/Pi4000/issues/4) | System does not start from a folder | **OPEN** | No hard disk of any kind used yet | T4 | Workbench 3.1 starts from the folder, no "C:Version not found"; OS 3.9 too if you have it |
| [5](https://github.com/simplemusic-repo/Pi4000/issues/5) | `log.txt` over the network share | **PARTLY** | `log.txt` is written to the card; share blocked | T12 | The log can be fetched from the PC |
| [6](https://github.com/simplemusic-repo/Pi4000/issues/6) | State of the Art: wrong polygons | **PROVEN** (from ADF) | Watched to its end with v1.45 at full CPU speed on 2026-12-21, no fault seen, [log read](#results) | None. The report used the WHDLoad version, not tried | No streaks, bars or double dancers at CPU speed "full" |
| [7](https://github.com/simplemusic-repo/Pi4000/issues/7) | Jim Power intro too fast | **OPEN** | The setting survives a restart (2026-12-21); effect on a program not tested | T8 | Slower at once, normal speed at 7 MHz, setting kept after a restart |
| [8](https://github.com/simplemusic-repo/Pi4000/issues/8) | Volume below 100 % | **OPEN** | HDMI sound works; volume result not recorded | T9 | Clearly quieter at 50 % and 10 %, clean sound, setting kept |
| [9](https://github.com/simplemusic-repo/Pi4000/issues/9) | Big files hang on the network share | **BLOCKED** | – | T12: 2 MB, 100 MB and 700 MB both ways | No stall, files identical |
| [10](https://github.com/simplemusic-repo/Pi4000/issues/10) | Network support (`bsdsocket.library`) | **BLOCKED** | – | T12 | An Amiga program loads a web page |
| [11](https://github.com/simplemusic-repo/Pi4000/issues/11) | CD images (iso/cue/bin) | **OPEN** | None | T5 | CD icon appears, files readable, disc change seen |
| [12](https://github.com/simplemusic-repo/Pi4000/issues/12) | A4000 Kickstarts 3.1, 3.2, 3.2.3 hang | **PROVEN**, 3.2.3 itself not tried | 3.1 (40.68), 3.2 (47.96) and 3.2.2 (47.111) passed with v1.45 on 2026-12-21, [logs read](#results) | 3.2.3 (47.115) when the ROM is available | Each starts, and the log names the A4000 ROM |
| [13](https://github.com/simplemusic-repo/Pi4000/issues/13) | Amiga Forever ROMs do not start | **OPEN** | Decoding only tested on the PC | T1, with `rom.key` | Log: `decoded with rom.key`; the ROM starts |
| [14](https://github.com/simplemusic-repo/Pi4000/issues/14) | No picture on a Pi 400 | **PARTLY** | Picture works on one monitor at 1080p, on the socket next to the power socket | T10 | Picture on other monitors; a wrong socket or monitor is documented |
| [15](https://github.com/simplemusic-repo/Pi4000/issues/15) | Pi 500 support, first start from a new card | **PROVEN** | v1.44 and v1.45 on 2026-12-20: data partition made, 50 Hz, sound | None; repeat for each release | As before |
| [16](https://github.com/simplemusic-repo/Pi4000/issues/16) | Print key saves no picture | **PARTLY** | v1.45: three correct 800x572 pictures of the native screen. The fault was on large RTG screens | T6 | Correct 1920x1080 PNG; the log says `(zeilenweise)` |

## The Kickstart name mix-up

The saved Pi 500 logs (v1.38-500, 2026-12-20) ask for one ROM and load another:

```
[BM-CFG] kickstart_rom_file="kick40068.A4000" -> choice 5, used 5
[BM-CFG] A4000.uae: Kickstart kick40068.A1200, AGA, PAL, ...
```

Cause: `kick_resolve()` in `machine/arm/bm_cfg.c` compares names without their ending. `kick40068.A1200` and
`kick40068.A4000` are then both `kick40068`, and the first one wins. The code is shared by all models and still in v1.45.
**Fixed** on 2026-12-21 on the branch `fix-kickstart-name`: the full name decides first (`machine/arm/frf_kickname.h`, PC test
`test_v146_kickname`). **Passed on the Pi 500** the same day, see [Results](#results).
The A1200 ROM never had the fault of issues 12 and 13, so these runs do not prove the fix. On 2026-12-21 it happened the other way
round: the setting said `kick40068.A1200` and the A4000 ROM was loaded, because it came first on the card.

**For tests with v1.45 and older:** rename the file, for example to `kick40068-A4000.rom`, and check the ROM named in the log.

## Results

### 2026-12-21: T1, Kickstart 3.1 of the A4000, v1.45

Kernel MD5 `d689add1...` (the merged v1.45 image). ROM `kick40068-A4000.rom`, CRC32 `d6bae334`, contains the module "A4000 bonus".

- **Passed:** the log names this ROM. The Amiga was ready after 2.9 s, got past the Zorro III Fast RAM and all 7 Emu68 modules, and did so
  again after an Amiga reset. xSysInfo 0.12.0 then ran from floppy for about two minutes, to the end of the log (229 s). 50 pictures a second, none skipped.
- **The first disk stood still.** From the measurement at 13 s to the one at 103 s the program from DF0 stood still: all interrupts off
  (`INTENA 0`), no access to Chip RAM or registers, no menu open until 66 s. Probably Pinball Dreams 1 (disk 2 was in DF1; the log
  does not name DF0). The tester puts it down to resetting too early;
  later runs were fine. See the note on the pause under 3.2.2.
- The start from the newly saved setting followed in the next run.

### 2026-12-21: Pinball Dreams with the A4000 Kickstart 3.1, v1.45

- **Passed:** started from the saved setting (`kick40068-A4000.rom` asked for and loaded). Both Pinball Dreams disks put in through the menu, Amiga
  reset; the game loads and runs with sound to the end of the log (about 160 s). 50 pictures a second, none skipped. The tester saw no fault.
- **Not the same conditions as the run that stopped:** CPU speed was limited to `68040 40 MHz` here, saved in the run before; that run
  started at full speed. So the stop is not reproduced, but not explained either. To do: the same disks at CPU speed "full".
- For issue 7: the CPU speed setting survived a restart. Its effect on a program is not tested yet.

### 2026-12-21: T1, Kickstart 3.2 (47.96) of the A4000, v1.45

ROM `kick32-A4000.rom`, CRC32 `9bb8fc93`, the same as the 3.2 ROM that stopped in issue 12. CPU speed "full".

- **Passed:** the saved setting loaded this ROM. Past the Zorro III Fast RAM, all 7 Emu68 modules, Amiga ready after 5.0 s, again after an Amiga reset.
- xSysInfo 0.12.0 put in through the menu, then after a reset both Pinball Dreams disks: the program from them runs with sound activity to the end of the log
  (about 130 s). 50 pictures a second, none skipped; 43 to 46 in single seconds. One `HDMI-Ton-Aussetzer`.
- So full CPU speed alone does not stop Pinball Dreams. About the first run see the next entry.

### 2026-12-21: T1, Kickstart 3.2.2 (47.111) of the A4000, v1.45

ROM `kick322-A4000.rom`, CRC32 `4bea9798`. CPU speed "full".

- **Passed:** loaded from the saved setting, past the Zorro III Fast RAM, all 7 Emu68 modules, Amiga ready after 5.0 s, again after an Amiga reset.
- xSysInfo put in, then both Pinball Dreams disks and a reset: the game runs with sound activity to the end of the log (about 150 s). 50 pictures a second,
  none skipped, 43 to 46 in five single seconds; no `HDMI-Ton-Aussetzer`.
- **The pause in Pinball Dreams:** here too everything stood still (`INTENA 0`, no accesses) at the same point of loading, for up to 9 s, then it went
  on without a key. In the other runs it was about 1 s, in the first run at least 90 s, until the reset. The game may wait for a mouse click there: not checked, and
  the log cannot tell, as `Maus-Meldungen` stays 0 on the Pi 500 (the USB driver for the Pi 4 and Pi 500 does not count them).

**Tester's report for all three Kickstarts (3.1, 3.2, 3.2.2):** Pinball Dreams ran and played very well.

### 2026-12-21: T7, State of the Art, v1.45

`Stateart.adf` (CRC32 `06a38a1a`, a Skid Row version), Kickstart 3.1 of the A4000, CPU speed "full".

- **Passed:** the tester watched it to its end and saw nothing wrong. Four screenshots (`Shot004` to `Shot007`) show clean shapes, without streaks or bars.
- The handling of code that rewrites itself was in use: 198 seconds with it in the log, about 410,000 instructions translated on their own.
- 50 pictures a second (49 now and then) for the whole demo, none skipped; no `HDMI-Ton-Aussetzer`.
- The demo ended about 234 s after the disk went in (tester). From then on the log counts 0 pictures a second and no CPU access until it was switched off a
  minute later: the chipset loop stood still too, unlike in the Pinball Dreams pause. No message in the log; cause not examined.

### 2026-12-21: the Kickstart name fix on the Pi 500

Kernel from the branch `fix-kickstart-name` (MD5 `2666fe54...`, the same on the card; build of 2026-12-21 09:35:56 in both logs, version still 1.45).
On the card: `kick40068.A1200` first (choice 4), `kick40068.A4000` second (choice 5).

- **Passed:** `kickstart_rom_file="kick40068.A4000"` gives choice 5 and loads `kick40068.A4000`. The old kernel would have taken the first of the two, the A1200.
  Kickstart starts normally, 50 pictures a second.
- The other log is from the start before the choice was saved: the setting still had the old name `kick40068-A4000.rom`, no longer on the card, so the first 3.1
  was taken (`kick40068.A1200`), as intended. A start with `kick40068.A1200` in the settings is not in a log; the PC test covers it.

## Tests, in this order

Before starting: v1.45 or later, monitor on its own power supply, an empty `amiga/sys/log.txt` on the card. Each start
overwrites the log, so **copy it after every test**. Use copies of hard disk files, not your only ones.

| Test | Covers | Needs | Steps |
|---|---|---|---|
| **T1** Kickstarts | 12, 13 | A4000 ROMs 3.1, 3.2.x; Amiga Forever ROM and `rom.key` | Names as above. Choose each in the menu, Save, switch off and on |
| **T2** New HDF | 3 | 2 GB free | F11, Drives, new hard disk, 2 GB (or the largest offered). Time it |
| **T3** Use an HDF | base for the others | Workbench 3.1 | Choose it as DH0, Save. Partition, format, install, restart from it. Copy a large file and compare it |
| **T4** Folder drive | 4 | T3's system as files | Copy it to `amiga/hdd/Workbench`, choose as DH0, start. Create, rename and delete a file |
| **T5** CD | 11, 12 (last comments) | An `.iso` and a `.cue`/`.bin` | Choose the folder `cd-rom` as a drive, run CD-ROM-Install. Insert a disc in F11, Drives, CD0; read files; change it |
| **T6** RTG | 1, 16 | T3 with Picasso96, card `uaegfx` | 16 bit, then 32 bit, then 16 again; look at the colours and the pointer. Press Print at 1920x1080 in 32 bit. 8 bit is known to be missing |
| **T7** State of the Art | 6 | Demo as ADF, or WHDLoad | CPU speed "full". Watch it all, screenshots of any fault |
| **T8** CPU speed | 7 | Jim Power, or SysInfo | F11, System, CPU speed: full, 68020 14 MHz, 68000 7 MHz while running. Save, restart |
| **T9** Volume | 8 | Anything with music | F11, Sound: 100, 50, 10 %, mute, 100. Save, restart |
| **T10** Monitors | 14 | A second monitor or TV, if possible one that is not 1080p | Start with each; note the resolution and 50 Hz. Then the second HDMI socket (only the first is supported) |
| **T11** USB sound | 8 (reported with one) | USB sound card, 16 bit 48 kHz | Plug in before the start, choose it in F11, Sound, repeat T9 |
| **T12** Network | 2, 5, 9, 10 | **Stage 5 first** | WLAN, share, log, big files both ways, then `uaenet.device` on the Amiga |

T1, T2, T7, T8 and T9 need no installed system and can be done first. T4, T5 and T6 need T3.
