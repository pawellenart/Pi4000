# Pi4000 chipset core: speed-ups for the Pi 3 / Zero 2 W

> Contributed by **nobody** from the [English Amiga Board](https://eab.abime.net/): notes taken into Pi4000 v1.41 with the patch they describe.
> Checked again before: the differential test (now in
> `tools/tests/chipset-speed/`, run by `run.sh`) gave no difference in 20,000
> random screens (16,478 distinct pictures), old core against new.

Notes for the Pi4000 author. These changes go on top of **Pi4000 v1.38** (commit `8a2b5e7`). They make the chipset core (core 3) do less work per frame without changing a single pixel. They also make frame skip leave out only the frames it has to.

The patch is `2W_Amiga-chipset-speed.patch`, next to this file:
- It touches three files: `machine/core/src/custom.c`, `machine/core/src/playfield.c` and `machine/arm/aga_glue.c`.
- It applies cleanly to a plain `8a2b5e7` tree, and is also part of the combined `2W_Amiga-composite-usbaudio-joystick.patch`.
- Every change is marked with a `2W_Amiga:` comment.

The PC benchmark and the differential test used to check the changes are in `tools/tests/chipset-speed/`.

## Result on hardware

The machine is a Raspberry Pi Zero 2 W running the Pi 3 kernel with composite out, PAL. The figures are "Kern 3 je Bild: Arbeit" (core 3 work per frame) and frame counts from `amiga/sys/log.txt`. The frame budget is 20 ms.

| | v1.38 at 1000 MHz | v1.38 at 1300 MHz | these changes |
|---|---|---|---|
| Workbench 3.1, idle (hires, 16 colours) | ~18 ms | 16.3-17.0 ms | **11.9-13.9 ms** (1300-1350 MHz) |
| Turrican 2 | 16.4-18.7 ms, every other frame skipped | 16.4 ms, 50 fps | **12.3-13.1 ms**, 50 fps |
| Jim Power: frames shown per second | 38-43, game in slow motion | 25 (every other frame skipped) | **37-38 at 1350 MHz; "almost always 50" at 1380 MHz** |
| Jim Power: work per drawn frame | 33-38 ms | ~24 ms | 20.2-20.5 ms (1350 MHz) |

How the measurements were taken:
- The rows were measured one after another while the changes were made.
- The overclock is a separate `config.txt` setting (`arm_freq`, `over_voltage=6`, in the `[pi02]` section); it is not part of this patch.
- The Jim Power figure at 1380 MHz is the tester's report.
- The other rows come from the log.
- Temperatures stayed at 70-75 °C, with heatsinks and no throttling.

Instruction counts measured with callgrind on a PC (x86-64, gcc 13 -O3). Each figure is a run of 20 frames minus a run of 0 frames, so it counts chipset work only, in millions of instructions per frame:

| Scene (`bench.c`) | v1.38 | patched | change |
|---|---|---|---|
| 0: Workbench-like, hires 4 planes | 16.9 M | 10.7 M | **-37%** |
| 1: lores 5 planes, 8 sprites, light copper (Turrican-like) | 16.8 M | 11.3 M | **-33%** |
| 2: as 1, WAIT + 16 COLOR moves on every line (Jim-Power-like) | 19.5 M | 14.2 M | **-27%** |
| 3: as 1, WAIT + 32 COLOR moves on every line | 22.8 M | 18.0 M | **-21%** |

## The changes

### 1. `custom.c` `aga_run_cycles`: publish the beam once per step, not once per colour clock

`beam_publish()` ran after every colour clock: about 71,000 store-release operations a frame. Callgrind put it at **11% of the core's instructions** on a plain Workbench screen. That is on x86, where the release store is free; on AArch64 it is an `stlr` each time.

Nothing can see the intermediate values:
- The lock-free reader (`aga_trap_read` -> `aga_beam_word` + `aga_beam_value`) interpolates forward from `beam_tick`.
- `aga_chipset_main` sets `beam_tick` after `aga_run_cycles(aga, CHUNK_CCK)` returns, behind a `dmb ish`.
- A word published in the middle of a step was therefore already ahead of its tick.

The word is now published once, at the end of `aga_run_cycles`. The other `beam_publish()` calls (VPOSW, reset, snapshot) are unchanged.

### 2. `playfield.c` `render_segment`: fast loops for lores and hires

The existing fast path handled every resolution, with two bounds tests on every output pixel. It also recomputed the source pixel from `res` each time. There are two new loops, and both produce exactly the same pixels.

**Window part with no sprites** (`part != 1`, data present, `res <= RES_HIRES`):
- Output pixel `hx` shows playfield pixel `n = (L2 + hx) >> (1 - res)`.
- Where both `n + b1` and `n + b2` lie in `[0, nbits)`, the bounds tests are dropped.
- A lores pixel is decoded once and written to its two output pixels.
- The edges keep the tested path.

**Sprite part** (`part == 1`, sprites present, same conditions):
- The playfield pixel is decoded once per `n`, with the same bounds-free middle.
- A pair of sprite pixels that is empty (`sv | sv2 == 0`) costs one test, where it used to go through `spr_thr` twice.
- This matters for Jim Power: about 95% of its lines carry sprites, so the first loop alone missed most of its pixels.

Super-hires and HAM still use the original loops, and so do lines without data.

### 3. `playfield.c` `build_bits`: clear only the fetched planes

`memset(p->bits, 0, sizeof p->bits)` cleared all eight planes, 2.5 KB, on every drawn line. `put_bits` writes only planes below `line_planes`, and `planar_to_chunky` reads only those, so only they are cleared now. The gain is small on x86 and a little bigger on the in-order A53.

### 4. `playfield.c` `pf_sync`: skip clocks where nothing can happen

When no fetch is running, the loop body can act only at the fetch start, `plfstrt + DDF_OFFSET`. The loop now jumps to that clock, or stops if the clock is outside this call's range or the line's fetch is done. Before, it walked every clock. The gain is small (-1.5% in the copper-heavy scene).

### 5. `playfield.c`: `fetch_plane`, `complete_block` and `fetch_step` are always inlined

These run for every bitplane fetch slot, about 160 times a line. GCC kept `fetch_step` as a real call; with `__attribute__((always_inline))` the Jim-Power-like scenes come out **-5 to -6%**.

### 6. `custom.c` `cck_step`: call `spr_dma_slot` on even sprite slots only

`spr_dma_slot` returns at once when `(hpos - SPR0_HPOS) & 1`, so the caller now skips those 16 calls a line.

### 7. `aga_glue.c`: adaptive frame skip (Pi 3 kernel)

Before, the on/off decision had hysteresis (on above 1/4 frame late, off after 10 frames below 1/8), and once on, the core skipped **every other** frame (`SKIP_RUN_MAX 1`). That happened however little time was missing. Jim Power at 1300 MHz drew 22 ms frames, 2 ms over budget, and showed 25 of 50.

The on/off hysteresis is unchanged. While skipping is on, the next frame is now skipped only if this one ended more than 1/8 frame (2.5 ms) late:

```c
if (skip_want) aga_set_frame_skip(aga, behind_t > ticks_per_frame / 8);
```

The core still never skips two frames in a row. Jim Power went from 25 to 37-38 frames shown at 1350 MHz, before changes 5 and 6.

## How it was checked

1. **Byte-identical output: differential test** `chipset-speed-tests/fuzz.c`. Each seed builds a random screen and runs it for 4 frames; the program prints one hash of all their pixels plus CLXDAT. A random screen covers:
   - lores, hires or super-hires, with 1-8 planes;
   - DPF, HAM, EHB and ECSENA;
   - random BPLCON1/2/3/4, window, DDF, FMODE and modulos;
   - 8 random sprites, some attached;
   - collisions on or off;
   - a copper list that writes colours, BPLCON1 (scroll), BPLCON2 and BPLCON0 at random places on quiet, busy or Jim-Power-like lines.

   It is built twice, once against the v1.38 core and once against the patched core. **15,000 seeds, 0 differences**, with over 8,000 distinct pictures among the first 10,000. To run it:
   ```sh
   # in chipset-speed-tests/, with ref/ holding machine/core/src of 8a2b5e7
   # and new/ the patched machine/core/src
   gcc -O2 -o fuzz_ref fuzz.c ref/*.c -I<core>/include -Iref -w
   gcc -O2 -o fuzz_new fuzz.c new/*.c -I<core>/include -Inew -w
   ./fuzz_ref 1 10000 > ref.txt; ./fuzz_new 1 10000 > new.txt; diff ref.txt new.txt
   ```
2. **Speed:** `chipset-speed-tests/bench.c`, scenes 0 to 3: Workbench-like, Turrican-like, and Jim-Power-like with 16 or 32 colour moves a line. It prints µs per frame and a framebuffer hash, and was run under `valgrind --tool=callgrind` for instruction counts.
3. **Hardware:** the Pi Zero 2 W figures above.

Changes 1 and 7 are in code the host test cannot reach: the glue's lock-free reader and the frame-skip loop. Their correctness rests on the reasoning above and on the hardware runs. No beam-timing or sound problem was noticed in Turrican 2, Jim Power, Lionheart, Project-X SE or Workbench.

## Not done, and why

- **Batching copper slots** in `aga_run_cycles` (for h > 0x39, past the sprite and audio slots). Every copper MOVE records its change at `a->hpos`, and `cop_sync` checks COPEN only on entry. A batch would have to move `hpos` per slot and re-check DMA after each MOVE. That is about 4% for real risk in carefully calibrated code.
- **Arm GNU Toolchain 15.3.** `build-kernel.sh` uses Ubuntu's gcc-13, so the Pi 3 kernel is built with `-fno-tree-vectorize`, which is right given the big-endian vectoriser bug noted in `CMakeLists.txt`. The 15.3 toolchain might gain more; it was not tried.
- **Lionheart's sky** shows colour glitches on this machine at a full 50 fps, with no frame skip. It is not a speed problem and these changes do not touch it. It is reported separately once there is a photo, and once it is known whether WinUAE shows the same.
