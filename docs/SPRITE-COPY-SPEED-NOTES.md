# Pi4000 chipset core: faster sprite copies (Jim Power intro at 50 fps on ~1300 MHz)

> Contributed by **nobody** from the [English Amiga Board](https://eab.abime.net/), taken into Pi4000 v1.44 unchanged. The tests are in `tools/tests/chipset-speed`.

Notes for the Pi4000 author. This package has one patch:

- `2W_Amiga-sprite-copy-speed.patch`: changes `machine/core/src/sprites.c` and `machine/core/src/playfield.c`.

**What it applies to:** Pi4000 v1.38 (commit `8a2b5e7`) with the earlier patches applied, in this order:

1. `2W_Amiga-chipset-speed.patch`;
2. `2W_Amiga-attached-sprites-speed.patch`;
3. `2W_Amiga-sprite-render-speed.patch`.

That whole chain was test-applied to a clean 8a2b5e7 tree, followed by this patch. The result is identical to our tree, line endings aside. All added code is marked `2W_Amiga:`.

**Result:** on a Pi Zero 2 W at about 1306 MHz (`arm_freq=1375`, Pi clock 95 %, `over_voltage=5`), the Jim Power title and intro now run at 50 fps (tested by the user). Before this patch they needed the full 1375 MHz, and that clock made the board throttle at about 80 C with passive cooling. The patch does not change the picture: every test below gives byte-identical output.

## 1. The problem

The Jim Power title draws its background with sprites 6 and 7. They are not attached, and each has 4 colours. The copper repositions them about ten times each along every line, so one line holds about 20 copies (see [codetapper's write-up](https://codetapper.com/amiga/sprite-tricks/jim-power/)). Lines with sprite writes in the middle go through `spr_replay_line()`, and every copy is drawn by `spr_draw_copy()`.

`spr_draw_copy()` walked the copy one sprite pixel at a time, transparent pixels included. For each pixel it did the following:

- worked out the pixel index and the end of the pixel;
- extracted the two data bits with variable shifts (`da >> (63 - i)`);
- stored the pixel.

A chip RAM dump of the real title screen was replayed on a PC and profiled with callgrind. This loop was **about 14 % of the chipset core's instructions**, and the variable-shift bit extraction alone was the largest single line.

The second cost was the sprite-over-playfield run loop in `render_segment()`, added by the earlier sprite-render patch. For each lores playfield pixel it tested four bounds:

- `hx + 1 >= p1`;
- `n < nlo`;
- `n >= nhi`;
- `(hires << 1) + 3 >= sprlen`.

On the title screen this loop handles about 260 pixels per line.

## 2. The change

### 2a. `spr_draw_copy_lores()` (sprites.c)

`spr_draw_copy()` now first tries a new helper for the common case: lores sprites (`sh == 2`, 4 output bytes per sprite pixel), with the copy wholly right of x = 0 and at most 64 pixels wide. Any other case returns 0 and goes through the old loop, which is unchanged.

The helper works in three steps:

1. **Whole groups of 8 opaque pixels.** Take the OR of both data words, limited to the pixels before `end`. For each group of 8 pixels in which all 8 are opaque:
   - spread both data bytes to one byte per pixel with a 256-entry table. Byte k is pixel k in memory, built through a byte array, so it is right on big-endian and little-endian builds alike;
   - OR in the flags byte;
   - write 8 four-byte stores.

   This is the same table idea `planar_to_chunky()` already uses.
2. **The remaining opaque pixels.** These are visited with `__builtin_clzll` on the mask, one four-byte store each. Transparent pixels are skipped without any work.
3. **The clipped last pixel.** When `end` falls inside a pixel, that pixel is written byte by byte, as before.

Each pixel gets the same byte the old loop gave it, and transparent pixels still leave the line untouched.

### 2b. Run loop bounds (playfield.c, `render_segment`)

In the lores sprite-part run loop, `hx`, `hires` and `n` advance together: `hx += 2`, `hires += 2`, `n += 1`. All four break conditions are therefore linear in the step count k. They are folded into one count, `kmax`, computed once before the loop:

- `k <= (p1 - hx - 2) / 2`;
- `k <= nhi - n - 1`;
- `n + 1 >= nlo`, otherwise `kmax = 0`;
- `k <= (sprlen - 4 - 2 * hires) / 4`.

Each step then tests only `++k > kmax`. The other two breaks are unchanged: when the four sprite bytes stop being equal, and the colour lookup when the playfield index changes.

## 3. Measurements

The measurement is callgrind instructions per frame, chipset core only: replay of 20 frames minus replay of 0 frames, using `tests/cgcount.sh`. Each dump is a real chip RAM dump taken with the Print key on the Pi.

| Dump | Before | After | Change |
|---|---|---|---|
| Jim Power title (3 dumps) | 20.46 M | 17.87 M | **-12.7 %** |
| Risky Woods (attached pairs) | 18.69 M | 18.29 M | -2.1 % |
| Lionheart (few sprites) | 9.32 M | 9.28 M | -0.5 % |

Going from 1375 MHz to 1306 MHz needed about 5 % less work. On the Pi, the title and intro now show 50 of 50 frames.

## 4. Verification

- **Real dumps:** `tests/check_dumps.sh` replays 20 chip RAM dumps (Jim Power, Risky Woods, Lionheart and others) for 4 frames each, with the core before and after the patch. Every frame is byte-identical.
- **Differential fuzz:** `tests/fuzz.c` generates random screens, including sprites moved along the line by the copper, both singly and as attached pairs. It compares the original core against the patched one. Seeds 1-15000 give the same hashes as the reference. Note that the arguments are `fuzz first count`.
- The patched core was built for the Pi (big-endian core build) and tested live on the user's Pi Zero 2 W.

## 5. Files

| File | What it is |
|---|---|
| `2W_Amiga-sprite-copy-speed.patch` | The patch |
| `tests/replay.c` | Replays a `ChipNNN.bin` dump in the core without a CPU and writes PPM frames. The optional 4th argument is the number of timed frames |
| `tests/check_dumps.sh` | Replays every dump with two builds and compares the frames: `check_dumps.sh ./replay_old ./replay_new 4 Chip*.bin` |
| `tests/cgcount.sh` | Callgrind instructions per frame for one dump |
| `tests/fuzz.c` | The differential test |
| `tests/bench.c` | Synthetic scenes |

Build the tests like this, from the `tests/` directory of a Pi4000 tree:

```
gcc -O3 -o replay replay.c ../machine/core/src/*.c -I../machine/core/include -I../machine/core/src -w
```
