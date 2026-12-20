# Pi4000 chipset core: faster sprites moved along the line (Risky Woods, Jim Power title screen)

> Contributed by **nobody** from the [English Amiga Board](https://eab.abime.net/): notes taken into Pi4000 v1.44 with the two patches they describe (patch 2 adjusted to one line the tree had changed since: `-(1 << 30)`). The tests are in `tools/tests/chipset-speed`.

This package has two patches, applied in this order:

1. `2W_Amiga-attached-sprites-speed.patch`: attached sprite pairs (Risky Woods). Applies to v1.38, with or without the earlier chipset speed patch. Sections 1-5 below.
2. `2W_Amiga-sprite-render-speed.patch`: sprite drawing and the sprite-over-playfield pixel loop (Jim Power's title screen). Applies on top of v1.38 + the earlier chipset speed patch + patch 1. Section 6 below.

Notes for the Pi4000 author. Patch 1 is one small change to `machine/core/src/sprites.c`. It applies to **Pi4000 v1.38** (commit `8a2b5e7`). It does not touch any file from the earlier chipset speed patch, so it also applies on top of that patch. All added code is marked `2W_Amiga:`.

**Result:** on a Pi Zero 2 W at 1380 MHz, Risky Woods now runs at a solid 50 fps. Before, it regularly dropped frames. No picture changes: every test below gives byte-identical output.

## 1. The problem

Risky Woods draws its far background with sprites, not bitplanes (see [codetapper's write-up](https://codetapper.com/amiga/sprite-tricks/risky-woods/)):

- It uses all 8 sprites as 4 **attached pairs** (16 colours each).
- Its copper list repositions them along every line: one WAIT plus 36 `SPRxPOS` writes a line, for 176 lines. That is about 6,500 copper writes a frame.

In the core, a line whose sprites were written mid-line goes through `spr_replay_line()`. For an unattached sprite, that function already draws the copies straight into `sprline` (`spr_draw_copy`). An **attached** pair always took the slow buffer path instead:

1. Every copy of the odd sprite is written into `spv[odd]`, pixel by pixel, at shres resolution.
2. Every copy of the even sprite is written into `spv[even]` the same way.
3. A combining pass goes over the even sprite's copy ranges and then again over the odd sprite's ranges, building the 4-bit colour from both buffers.
4. Both buffers are cleared again with `memset`.

With four pairs repeated across the full width, that comes to several thousand byte operations per line, on 176 lines.

Profiled on a chip RAM dump of the real game, replayed on a PC: `spr_replay_line` + `spr_copy_to_buffer` + `memset` were **about 40% of the chipset core's time** in Risky Woods.

## 2. The change

There is a new helper, `spr_draw_attached()`. It works like the existing `spr_draw_copy()`, but for a pair: for each sprite pixel it computes the four colour bits once, from the even and odd sprite's data words, and writes them as a run of `1 << sh` output pixels. A transparent pixel (value 0) leaves what is already in the line.

At the start of each pair in `spr_replay_line()`, when the pair is attached:

1. Get the copy lists of both sprites (`spr_line_copies`).
2. Use the direct path only when:
   - both sprites have the same number of copies;
   - every copy starts at the same position in both;
   - no copy overlaps another copy.

   The end of each copy is computed exactly as the buffer path computes it, so equal starts give equal ends.
3. If so, draw each copy with `spr_draw_attached()`, update `lo`/`hi` as the buffer path would, and go to the next pair.
4. If not, fall through to the old buffer path, unchanged.

This is the common case for games that move an attached pair with the copper, because they write both `SPRxPOS` registers of the pair with the same value. That is what Risky Woods does.

### Why the bytes are the same

The buffer path's result for a pair, in a line where copies of one sprite do not overlap, is: for every pixel covered by a copy, if `e | o` (the even and odd sprite's 2-bit values) is nonzero, write `e | (o << 2) | 0x30 | (pair << 6)`; otherwise leave the pixel alone.

When the even and odd copies have identical ranges, every pixel lies in exactly one copy of each sprite, and `e` and `o` come from that copy's data words. That is exactly what `spr_draw_attached()` writes. Pair order (3 down to 0) is unchanged, so priority between pairs is unchanged.

The direct path never applies in these cases, which all keep the old path:
- overlapping copies, where in the buffer a later copy's transparent pixels erase an earlier copy's pixels;
- different copy positions for the two sprites of a pair;
- a copy that exists for one sprite only (for example zero data in one of them);
- collisions (`clx`) and resolution changes along the line, which `spr_replay_line()` already sends to `spr_replay_buffers()` before this point.

The `spv[]` buffers are not used by the direct path, so they stay clear.

## 3. Measurements

**Real game:** five chip RAM dumps taken in Risky Woods level 1, each replayed in the core on a PC (x86-64, gcc 13 -O3, no 68k, same picture every frame), averaged over 200 frames:

| Dump | Before | After | Change |
|---|---|---|---|
| Risky Woods 1 | 2306 µs/frame | 1714 µs/frame | −26% |
| Risky Woods 3 | 2452 µs/frame | 1720 µs/frame | −30% |
| Risky Woods 5 | 2700 µs/frame | 1841 µs/frame | −32% |

"Before" already includes the earlier chipset speed patch. Copper writes were 6,507 a frame in every dump. Lionheart dumps (no attached pairs moved mid-line) stay at 0.9–1.1 ms, unchanged.

**On the Pi Zero 2 W at 1380 MHz:** before the change, Risky Woods skipped frames. After it, the game holds 50 fps.

## 4. How it was checked

1. **Real dumps, byte compare:** 13 chip RAM dumps (5 Risky Woods, 8 Lionheart) replayed for 2 frames each with the old and the new core. The output framebuffers are byte-identical.
2. **Built-in cross-check:** the core's own `AGA_SPR_REPLAY_CHECK` (it draws each replayed line both directly and through `spr_replay_buffers()`, then compares). With the change in, it found 0 mismatches and 0 dirty buffers on 1,107 replayed lines from the real dumps.
3. **Differential fuzz test against unmodified v1.38:** `tests/fuzz.c` now also generates copper `SPRxPOS` writes along the line: whole pairs moved together (as in Risky Woods), and single sprites moved alone. The random sprite setup already makes about one in three odd sprites attached. 15,000 random screens (resolutions, plane counts, DDF/DIW, collisions, copper load). Each screen's framebuffer hash matched v1.38 for all 15,000. All 15,000 hashes are distinct, so the screens really differ.

## 5. Files in this package

- `2W_Amiga-attached-sprites-speed.patch`: patch 1, against v1.38 `8a2b5e7` (`git apply --ignore-whitespace`, since the tree uses CRLF line endings). It touches `machine/core/src/sprites.c` only, +56 lines, no lines removed.
- `2W_Amiga-sprite-render-speed.patch`: patch 2 (section 6). Same `git apply --ignore-whitespace`, after the earlier speed patch and patch 1. It touches `sprites.c` and `playfield.c`.
- `tests/bench.c`: the PC benchmark from the earlier package, with a new **scene 4**. Scene 4 is a Risky-Woods-like copper list: WAIT plus 36 `SPRxPOS` writes on 176 lines over 4 lores planes. Its sprites are not attached, so it does not show this cost; the real dumps did.
- `tests/fuzz.c`: the differential fuzz test with the new sprite moves. Build it once against the original core and once against the patched core, run both with the same seed range, and diff the output:
  ```
  gcc -O2 -o fuzz_ref fuzz.c <v1.38 core>/src/*.c -I<core>/include -I<v1.38 core>/src -w
  gcc -O2 -o fuzz_new fuzz.c <patched core>/src/*.c -I<core>/include -I<patched core>/src -w
  ./fuzz_ref 1 15000 > ref.txt; ./fuzz_new 1 15000 > new.txt; diff ref.txt new.txt
  ```
- `tests/replay.c`: the tool used for the real-game numbers. It loads a chip RAM dump into the core and runs it on a PC:
  ```
  replay ChipNNN.bin out [frames] [timed frames]
  ```
  The dumps come from a small diagnostic addition in our build, not included here, which writes one alongside each screenshot. Dump format, big-endian:
  - `"2WCHIP01"`;
  - u32 header size, u32 chip size;
  - 21 u32: frame, vpos, hpos, copper pc, `aga_peek_copdbg` 0–16;
  - 256 u16 registers (as `aga_glue_snapshot_regs`);
  - 256 u32 colours;
  - the chip RAM.

## 6. Patch 2: Jim Power's title screen

**Result:** the Jim Power title screen dropped about 17 of 50 frames a second on the Pi Zero 2 W at 1380 MHz. It now holds a solid 50 fps.

**What the screen does:**
- 6-plane dual playfield.
- Sprites 6 and 7 (not attached) are moved 10 times each along every line by the copper: 20 `SPRxPOS` writes, plus their DATA/DATB and colour changes, on about 259 lines. That is 7,090 copper writes a frame.
- The text and the monster are drawn by the 68k, with no blits, so the chipset core's load is the rendering.
- About 95% of the drawn lines have sprite pixels.

**Three changes, all marked `2W_Amiga:`**

1. `sprites.c`, `spr_draw_copy()`: a lores sprite pixel (4 bytes of `sprline`) is written with one 32-bit store. gcc had turned the small run loop into a `memset` call, which ran 1.6 million times in 20 frames.
2. `playfield.c`, the lores/hires sprite-part loop in `render_segment()` (added by the earlier speed patch): it now keeps the last sprite-over-playfield result, keyed by the playfield index and the two sprite bytes. Solid sprite bars over plain playfield then work out their colour once a run.
3. `playfield.c`, same loop, lores only: when the four sprite bytes under one playfield pixel are equal (no sprite, or one solid lores sprite pixel), both output pixels are written in one step. A tight inner loop then continues over the following playfield pixels while they also qualify: inside the decoded range, both output pixels in the segment, four equal sprite bytes. It looks the colour up again only when the playfield index changes. Every pixel outside that case takes the existing per-pixel path.

The patch is 66 changed lines in `sprites.c` and `playfield.c`.

**Why the bytes are the same:**
- For a lores playfield pixel `n` covering output pixels `hx` and `hx+1`, the existing loop reads sprite bytes `2*hires` and `2*hires+1` for the first output pixel, and `2*hires+2` and `2*hires+3` for the second.
- When all four bytes are equal, each output pixel gets `spr_thr(col, sv)` with no `mix2`, or `col` when the byte is 0. That is what the fast step writes.
- The colour cache is keyed by every input of that result that changes inside one call: the playfield index `v & 255` (which selects `pfx`, `line_color` / `line_ehb` and `thr`) and the two sprite bytes. The palette, `pfx` and the sprite colour bases are fixed for the length of one segment.

**Measurements:** callgrind on a chip RAM dump of the title screen, instructions per frame:

| Build | Instructions per frame |
|---|---|
| v1.38 + earlier speed patch + patch 1 | 26.2 M |
| + changes 1 and 2 | 23.9 M |
| + change 3 | 20.5 M (−22%) |

**Checks:**
- 9 chip RAM dumps (Jim Power title, Risky Woods, Lionheart) give byte-identical frames before and after.
- `tests/fuzz.c`, with copper sprite moves: 15,000 random screens, all hashes equal to unmodified v1.38.
- `tests/bench.c` scenes 0-4: framebuffer hashes equal to v1.38.
- On the Pi Zero 2 W at 1380 MHz: a solid 50 fps on the title screen.
