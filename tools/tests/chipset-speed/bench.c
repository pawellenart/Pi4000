/* 2W_Amiga: PC benchmark of the AGA-Storm chipset core (Pi4000 machine/core).
 * Runs N frames of a synthetic screen and prints the time per frame, so the
 * chipset core's hot spots can be profiled with callgrind/perf on a PC.
 *
 *   bench <scene> [frames]
 *   scene 0: Workbench-like  - hires 4 planes, copper only sets pointers
 *   scene 1: Turrican-like   - lores 5 planes, 8 sprites, ~64 copper moves/frame
 *   scene 2: Jim-Power-like  - lores 5 planes, 8 sprites, WAIT + 16 COLOR moves
 *                              on every line (~4400 copper writes a frame)
 *   scene 3: like 2, 32 COLOR moves a line (~8800 a frame: Jim Power's worst)
 *   scene 4: Risky-Woods-like - lores 4 planes, the background made of 8
 *                              sprites the copper moves along each line:
 *                              WAIT + 36 SPRxPOS on 176 lines (~6300 a frame)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "aga/chipset.h"

#define CHIP (2u << 20)
static uint8_t *chip;
static uint32_t cl;                       /* copper list write pointer */

static void w16(uint32_t a, uint16_t v) { chip[a] = v >> 8; chip[a + 1] = (uint8_t)v; }
static void cmove(uint16_t reg, uint16_t v) { w16(cl, reg); w16(cl + 2, v); cl += 4; }
static void cwait(int v, int h) { w16(cl, (uint16_t)(((v & 255) << 8) | (h & 0xFE) | 1)); w16(cl + 2, 0xFFFE); cl += 4; }
static void cend(void) { w16(cl, 0xFFFF); w16(cl + 2, 0xFFFE); cl += 4; }

int main(int argc, char **argv)
{
    int scene = argc > 1 ? atoi(argv[1]) : 0;
    int frames = argc > 2 ? atoi(argv[2]) : 500;
    if (frames < 1) frames = 1;
    chip = calloc(1, CHIP);
    srand(1);
    for (uint32_t i = 0x10000; i < 0x100000; i++) chip[i] = (uint8_t)rand();   /* bitplanes, sprite data */
    aga_config_t cfg; memset(&cfg, 0, sizeof cfg);
    cfg.render = 1; cfg.blit_immediate = 1;
    aga_t *a = aga_create(chip, CHIP, &cfg);
    aga_reset(a);

    int hires = scene == 0;
    int planes = hires || scene == 4 ? 4 : 5;
    uint32_t bpl = 0x10000, rowb = hires ? 80 : 40;
    /* sprites: 8 sprites, 200 lines tall, data in chip */
    uint32_t spr = 0x80000;
    for (int s = 0; s < 8; s++) {
        uint32_t p = spr + (uint32_t)s * 0x1000;
        int vs = 0x40, ve = 0x40 + 200, hs = 0x60 + s * 20;
        w16(p, (uint16_t)(((vs & 255) << 8) | ((hs >> 1) & 255)));
        w16(p + 2, (uint16_t)(((ve & 255) << 8) | ((vs >> 8) & 1) << 2 | ((ve >> 8) & 1) << 1 | (hs & 1)));
        /* data already random; terminate after 200 lines */
        w16(p + 4 + 200 * 4, 0); w16(p + 6 + 200 * 4, 0);
    }

    cl = 0x1000;
    uint32_t cop = cl;
    cmove(0x100, (uint16_t)((planes << 12) | (hires ? 0x8000 : 0) | 0x200));   /* BPLCON0 */
    cmove(0x102, 0); cmove(0x104, 0x24);
    cmove(0x108, 0); cmove(0x10A, 0);
    cmove(0x08E, 0x2C81); cmove(0x090, 0x2CC1);
    cmove(0x092, hires ? 0x3C : 0x38); cmove(0x094, hires ? 0xD4 : 0xD0);
    for (int p = 0; p < planes; p++) {
        uint32_t ad = bpl + (uint32_t)p * rowb * 256;
        cmove((uint16_t)(0xE0 + p * 4), (uint16_t)(ad >> 16));
        cmove((uint16_t)(0xE2 + p * 4), (uint16_t)ad);
    }
    if (!hires)
        for (int s = 0; s < 8; s++) {
            uint32_t p = spr + (uint32_t)s * 0x1000;
            cmove((uint16_t)(0x120 + s * 4), (uint16_t)(p >> 16));
            cmove((uint16_t)(0x122 + s * 4), (uint16_t)p);
        }
    for (int c = 0; c < 32; c++) cmove((uint16_t)(0x180 + c * 2), (uint16_t)(c * 0x111));
    if (scene == 1)
        for (int l = 0; l < 64; l++) { cwait(0x2C + l * 4, 0x07); cmove(0x180, (uint16_t)(l * 0x21)); }
    if (scene >= 2) {
        int per = scene == 3 ? 32 : 16;
        for (int l = 0x2C; l < 0x2C + 256; l++) {
            if (l == 0x100) cwait(0xFF, 0xDF);
            cwait(l, 0x07);
            for (int k = 0; k < per; k++) cmove((uint16_t)(0x180 + (k & 31) * 2), (uint16_t)(l * 7 + k));
        }
    }
    if (scene == 4)
        /* codetapper's Risky Woods listing: WAIT line,$30 then SPR0-3 five
           positions and SPR4-7 four, $20 apart, pairs 8 apart */
        for (int l = 0x38; l < 0xE8; l++) {
            cwait(l, 0x30);
            for (int k = 0; k < 5; k++)
                for (int s = 0; s < 8; s++) {
                    if (k == 4 && s >= 4) continue;
                    cmove((uint16_t)(0x140 + s * 8), (uint16_t)((l << 8) | (0x48 + (s >> 1) * 8 + k * 0x20)));
                }
        }
    cend();
    aga_custom_wput(a, 0x080, (uint16_t)(cop >> 16));
    aga_custom_wput(a, 0x082, (uint16_t)cop);
    aga_custom_wput(a, 0x088, 0);
    aga_custom_wput(a, 0x096, 0x8000 | 0x0200 | 0x0100 | 0x0080 | (hires ? 0 : 0x0020));  /* DMAEN BPLEN COPEN (SPREN) */

    for (int i = 0; i < 5; i++) aga_run_frame(a);
    uint32_t pc[8]; aga_perf_counts(a, pc); uint32_t cw0 = pc[4];
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int i = 0; i < frames; i++) aga_run_frame(a);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    aga_perf_counts(a, pc);
    double us = ((t1.tv_sec - t0.tv_sec) * 1e9 + (t1.tv_nsec - t0.tv_nsec)) / 1e3 / frames;
    uint32_t h = 0; const uint32_t *fb = aga_framebuffer(a);
    for (int i = 0; i < AGA_OUT_W * AGA_OUT_H; i++) h = h * 31 + fb[i];
    printf("scene %d: %.1f us/frame, copper writes/frame %u, lines drawn %u, fbhash %08x\n",
           scene, us, (pc[4] - cw0) / (unsigned)frames, pc[5], h);
    return 0;
}
