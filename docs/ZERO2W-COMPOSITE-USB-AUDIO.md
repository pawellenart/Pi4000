# Pi4000 on a Pi Zero 2 W: composite CRT, USB audio, gameport joystick

> Contributed by **nobody** from the [English Amiga Board](https://eab.abime.net/): notes taken into Pi4000 v1.40 with the patch they describe.
> One change on the way in: `hdmi_force_hotplug=1` stays under `[pi3]` too, so
> a Pi 3 keeps its forced HDMI and only the Zero 2 W (`[pi02]`) falls back to
> composite. The composite detection is off in the Pi 4 kernel.

Notes for the Pi4000 author. They cover changes made on top of **Pi4000 v1.38** (commit `8a2b5e7`) so it runs on a **Raspberry Pi Zero 2 W** (Pi 3 kernel) connected to a **CRT over composite**, with **sound from a USB sound card** and a **USB gameport adapter** for the joystick.

The full diff against `8a2b5e7` is in `2W_Amiga-composite-usbaudio-joystick.patch`, next to this file. It touches 14 files and adds one new file, `frf_tinyusb_audio.c`. Every change is marked with a `2W_Amiga:` comment.

## Test setup

| | |
|---|---|
| Board | Raspberry Pi Zero 2 W, Pi 3 kernel (`kernel-pi3.img`) |
| Video | Composite from the TV pad to a 4:3 CRT TV, PAL |
| Sound | "3D Sound" USB dongle, TI PCM2902 (`08bb:2902`), UAC1, full-speed |
| Joystick | Rockfire RM-203U PC gameport to USB adapter (`0583:2030`/`2031`) with an analog PC stick |
| USB | Everything behind one high-speed hub on the Zero's single port: keyboard, mouse, stick, sound card, USB stick |

Confirmed working on hardware:
- **Picture:** composite at 288p with correct geometry.
- **Sound:** USB sound card behind the hub.
- **Joystick:** works in all directions.

What is still open is listed at the end.

---

## 1. Composite (TV out) at the Amiga's own resolution

### How it works
- Pi4000 already inserts its AGA plane into HVS display list channel 1. On VideoCore IV that channel feeds PixelValve 2, which drives **either HDMI or the VEC**. So composite needs **no PV or VEC programming**. The firmware only has to bring up the TV output instead of HDMI.
- The firmware does that when it finds no HDMI sink and `hdmi_force_hotplug` is not set. `image/config.txt`:
  - `hdmi_force_hotplug=1` moved under `[pi4]`. Globally it would always force HDMI.
  - Added `sdtv_mode=18` (PAL progressive 288p, 50 Hz) and `sdtv_aspect=1` (4:3).
  - `sdtv_mode=16` is NTSC 240p. 2 and 0 are the interlaced 576i and 480i.
- **The firmware reports the canvas as 720×576 for `sdtv_mode=18`**, not 720×288. Progressive output takes every other canvas row, so an Amiga line is 2 canvas rows. 1:1 Amiga line to TV line therefore means `dst_h = 2 × crop_h`.

### Detection: `aga_hvs.c` `aga_composite()`
- Composite means **no EDID, and mailbox tag 0x40003 reports a width of 720 and a height of 240, 288, 480 or 576**. The result is cached and logged as `[AGA] display 720x576, EDID none: composite (TV out)`.
- It can be forced with `aga.composite` or `aga.nocomposite` on cmdline.txt (`start.c`, `aga_composite_force`).
- When composite is detected, `aga_video_init_at` sets `phys_w/phys_h = 4/3`, so `fit()` treats the raster as a 4:3 tube.

### Things that must not touch HDMI when on composite
- **`aga_hdmi.c` `aga_hdmi_retime()`** returns early (-3) on composite. Reading HDMI registers while the HSM clock is stopped hangs the core.
- **`bm_cfg.c` `sync_hdmi()`:** on composite, PAL/NTSC switching rewrites **`sdtv_mode`** in config.txt instead of the HDMI mode, so 18 ↔ 16 (2 ↔ 0 when interlaced), and then restarts. The HDMI lines stay untouched for when HDMI is plugged in again. The file is now read once (`got`) instead of twice.

### "Real TV" geometry: the default on composite
The plain Pi4000 Size modes did not look like a real Amiga on a TV. 720×272 filled the whole line and lost its edges to overscan, and 640×256 cut away game overscan. A new geometry, `faithful_rect()` in `aga_hvs.c`, places the frame the way an Amiga's signal lands on a TV:
- **Pixel clock.**
  - PAL hires pixel = 1 / 14.18758 MHz = 70.48 ns. At the VEC's 13.5 MHz that is **0.9515 TV pixels per hires pixel**, so 640 hires pixels take 609 TV pixels.
  - NTSC: 69.84 ns, **0.9429**.
- **Lines:** one Amiga line is one TV line (`dst_h = crop_h × disp_h/288`).
- **Vertical position:**
  - Frame row 0 is VPOS 26 (the standard screen is at row 18 = VPOS $2C). The first visible TV line is taken as 23 for PAL and 21 for NTSC.
  - PAL: the plane starts 3 TV lines down and shows 285 of the 286 rows.
- **Horizontal position:**
  - The standard screen's centre (frame column 434) is put on the TV's centre.
  - It is then **shifted 11 TV pixels right** (~0.8 µs). That was measured on the test set in two rounds: centred, the picture sat about 11 px left of where a real Amiga's sits.
  - The part of the frame that runs past the end of the line is dropped.
- **Width:** as much of the 800-wide frame as reaches the TV is shown, 744 hires px for PAL. The TV's own overscan then hides what it would hide on a real machine.

Resulting PAL plane: about 708×570 at (11, 6) of 720×576. The standard 640×256 screen covers TV pixels ~66–675.

`osd_disp_apply_once()`, on composite:
- **Uses "Real TV" by default.** Saved Full/720/640 sizes are ignored at start, because they usually come from an HDMI session.
- **A saved Size Custom wins.**
- **Choosing any Size in F11 leaves "Real TV" until the next start.** F11 → Size shows "Real TV" while it is active.

Logged as `[AGA] composite: real Amiga geometry, frame x,y wxh -> plane ...`.

Not done: interlaced screens keep Pi4000's 286-row frame, so a laced mode on 288p loses half its lines. True 576i would need a 572-row frame.

---

## 2. USB audio (UAC1/UAC2) on the Pi 3 kernel, behind a hub

### New glue: `machine/Emu68/src/frf_usb/tinyusb/frf_tinyusb_audio.c`
- **Driver:** uses TinyUSB's own `class/audio/audio_host.c` (vendored, endian-safe). It is enabled in `tusb_config.h` with `CFG_TUH_AUDIO 1`, `CFG_TUH_AUDIO_PROTOCOLS 3` (UAC1 + UAC2) and `CFG_TUH_AUDIO_STREAM_BUFSIZE 2048`. Added to `CMakeLists.txt`.
- **Polling:** `frf_tinyusb_audio_task()` is called from the TinyUSB host loop (`frf_tinyusb_host.c`).
- **Mounting:**
  - `tuh_audio_mount_cb` picks the first playback stream that is S16_LE, 2 channels, 44100 or 48000 Hz, **preferring 44.1 kHz**. See the 188-byte limit below.
  - It then sets `aga_usb_audio_present`.
- **Feeding:**
  - On/off follows the existing `bm_osd_audio_usb()` and `aga_usb_audio_run()`.
  - Data comes from the existing USB ring (`aga_usb_audio_take/fill/rate`). The `usb_only` feed path from v1.26 already fills it without HDMI audio.
  - The ring is primed to 12 ms. The stream is linearly resampled from the mix rate to the card rate with a 16.16 step, nudged ±0.2 % when the ring drifts more than 4 ms from target. The interpolation is done in 64-bit: the same expression in `bm_xhci.c` can overflow int32.
- **Start retries:** a failed start is retried every 500 ms, up to 20 times.
- **Unmute:** on start, unmute and 0 dB are sent if the card has those controls.
- **Log:** every 5 s, then every minute: `[USB-AUDIO] written …, card took N packets (B bytes), …, peak P of 32767`.
- **Default output** (`bm_cfg.c`, only when bm-amiga.ini has no `audio=`): USB on composite. On a Zero 2 W otherwise HDMI, since it has no jack (board revision type 0x12).

### Three bugs that kept it silent. Two are in upstream TinyUSB.
The stream "ran" and the card "took" every packet, yet nothing played. In order of discovery:

1. **`audio_host.c`: SET_CUR sampling frequency had a raw `wLength`.**
   - `request.wLength = 3;` (UAC1) and `= 4;` (UAC2) were not wrapped in `tu_htole16()`, unlike every other request in the file.
   - On a big-endian CPU the card received wLength 768 and **stalled the request**, so the start failed.
   - Fix: `tu_htole16(3)` / `tu_htole16(4)`. This is a genuine upstream TinyUSB bug and is worth reporting there.
   - Also, a UAC1 card that stalls SET_CUR now continues at its own rate instead of failing the start. Many cheap dongles do that.

2. **`hcd_dwc2.c`: isochronous OUT through a split must not get a complete-split.**
   - USB 2.0 §11.18.6: an iso OUT split transaction is a start-split only.
   - Linux dwc2 finishes it on the SSPLIT ACK ("Don't need complete for isochronous out transfers").
   - TinyUSB issued a CSPLIT, which failed for every packet.
   - Fix: in the DMA OUT handler, on ACK of an iso start-split, complete the transfer.

3. **`hcd_dwc2.c`: `HCSPLT.XactPos` was 0 = MID. This was the cause of the silence.**
   - XactPos tells the hub's Transaction Translator where in a full-speed packet a start-split's data belongs: 00 MID, 01 END, 10 BEGIN, 11 ALL.
   - It is **only read for isochronous OUT**. That is why keyboard, mouse, pad and mass storage all worked through the same hub.
   - With MID the TT discards every packet as a fragment with no beginning, **while the host still sees the SSPLIT ACKed**. So every counter looks perfect and the card receives nothing.
   - Fix: `xact_pos = 3` (ALL) for iso OUT endpoints in `hcd_edpt_open`, as Linux does (`DWC2_HCSPLT_XACTPOS_ALL`).
   - ALL carries at most **188 bytes per microframe**, so 44.1 kHz/16/2 (176–180 B/ms) fits and 48 kHz (192 B) does not. 48 kHz behind a hub would need multi-microframe BEGIN/MID/END splitting. A card directly on the root port (no split) has no such limit.

Also raised: `CFG_TUH_DWC2_ENDPOINT_MAX` from 16 to 32 (`tusb_config.h`). Hub + keyboard + mouse + stick + sound card (with its own HID interface) + mass storage came close to 16.

Bugs 2 and 3 are guarded by `#ifdef FRF_USB_TINYUSB`, but both are generic DWC2 host bugs.

---

## 3. Analog PC gameport stick through a USB adapter

### Symptom
Up and left worked. Right and down did nothing, or dropped in and out.

### Cause
The generic HID path (`frf_r19_hid_descriptor.c`, `scale_direction`) treats the middle of the logical range as the centre, with a ±20 % dead zone. A gameport stick is **uncalibrated**: this one rests at ~77 of 0..255, not 127, and full right never reached 178. The adapter also reports the second stick and throttle axes (Z/Rx). With nothing connected those sit at one end, which read as a held left+up. That cancelled right and down (`left && right → 0`).

### Fix: `axis_direction()` for X, Y, Z and Rx
- Applies to analog axes with a range of 16 or more.
- **The centre is learned from the first report**, with the stick at rest when plugged in. Logged as `[PAD] axis X: rest 78, range 0..255`.
- **The travel is learned from what the stick really reaches.** The ends only count when two reports in a row agree, because gameport readings jitter.
- **Threshold:** a direction turns on at 1/3 of the learned travel (at least 1/12 of the range).
- **Hysteresis:** it turns off below half that, so noise near the threshold no longer breaks a held direction.
- **Axes that never move never give a direction**, which fixes the floating Z/Rx.
- `frf_hid_gamepad_forget()` clears the calibration when a new device is put into a pad slot (`frf_tinyusb_pad.c`).

Digital pads (range < 16) and hats are unchanged.

---

## Still open / untested
- NTSC (240p) geometry and NTSC sound were not tried on hardware.
- The 11 px horizontal shift was measured on one TV only.
- 48 kHz-only USB sound cards behind a hub: see the 188-byte limit above.
- The Pi 4 kernel was built but not tested with these changes. On the Pi 4, `hdmi_force_hotplug=1` stays under `[pi4]`.
- Interlaced Amiga screens on 288p: see section 1.

## Files
```
image/config.txt                                              composite defaults
machine/Emu68/CMakeLists.txt                                  audio sources
machine/Emu68/src/aarch64/start.c                             aga.composite / aga.nocomposite
machine/Emu68/src/frf_usb/tinyusb/frf_tinyusb_audio.c   (new) USB audio glue
machine/Emu68/src/frf_usb/tinyusb/frf_tinyusb_host.c          calls the audio task
machine/Emu68/src/frf_usb/tinyusb/tusb_config.h               audio host, 32 endpoints
machine/Emu68/src/frf_usb/tinyusb/frf_r19_hid_descriptor.c/.h axis calibration
machine/Emu68/src/frf_usb/tinyusb/frf_tinyusb_pad.c           calibration reset
machine/Emu68/third_party/tinyusb/src/class/audio/audio_host.c    wLength, SET_CUR fallback, log
machine/Emu68/third_party/tinyusb/src/portable/synopsys/dwc2/hcd_dwc2.c  iso OUT split, XactPos ALL
machine/arm/aga_hvs.c                                         composite detection, Real TV geometry
machine/arm/aga_glue.h                                        declarations
machine/arm/aga_hdmi.c                                        no HDMI retime on composite
machine/arm/bm_cfg.c                                          sdtv_mode on PAL/NTSC, default sound output
machine/arm/aga_glue.c                                        adaptive frame skip (see CHIPSET-SPEED-NOTES.md)
machine/core/src/custom.c, playfield.c                        chipset speed-ups (see CHIPSET-SPEED-NOTES.md)
```

## 4. Chipset speed-ups

Described separately in [CHIPSET-SPEED-NOTES.md](CHIPSET-SPEED-NOTES.md), with their own patch `2W_Amiga-chipset-speed.patch` (also part of the combined patch). In short: 21-37% less chipset work per frame and pixel-identical output. Frame skip now leaves out only the frames it must. On a Zero 2 W, Jim Power went from every other frame skipped to almost always 50 fps.
