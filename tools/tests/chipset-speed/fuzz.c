/* 2W_Amiga: differential test of the chipset core. One random screen per
 * seed - resolution, planes, EHB/HAM/DPF, scroll (BPLCON1), BPLCON2-4,
 * window, fetch, FMODE, modulos, sprites, palette, and a copper list that
 * writes colours, BPLCON0-2 and scroll at random places on random lines -
 * run for a few frames; prints one hash of every frame's pixels. Built once
 * against the original core and once against the changed one: the hashes
 * must be the same for every seed.
 *   fuzz <first seed> <count>
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "aga/chipset.h"

#define CHIP (2u << 20)
static uint8_t *chip;
static uint32_t cl;
static uint32_t rs;
static uint32_t rnd(void) { rs = rs * 1103515245u + 12345u; return rs >> 8; }
static int rr(int n) { return (int)(rnd() % (uint32_t)n); }

static void w16(uint32_t a, uint16_t v) { chip[a] = v >> 8; chip[a + 1] = (uint8_t)v; }
static void cmove(uint16_t reg, uint16_t v) { w16(cl, reg); w16(cl + 2, v); cl += 4; }
static void cwait(int v, int h) { w16(cl, (uint16_t)(((v & 255) << 8) | (h & 0xFE) | 1)); w16(cl + 2, 0xFFFE); cl += 4; }
static void cend(void) { w16(cl, 0xFFFF); w16(cl + 2, 0xFFFE); cl += 4; }

static uint32_t run_seed(uint32_t seed)
{
    rs = seed * 2654435761u + 7;
    memset(chip, 0, CHIP);
    for (uint32_t i = 0x10000; i < 0x100000; i++) chip[i] = (uint8_t)rnd();
    aga_config_t cfg; memset(&cfg, 0, sizeof cfg);
    cfg.render = 1; cfg.blit_immediate = 1; cfg.collisions = rr(4) == 0;
    aga_t *a = aga_create(chip, CHIP, &cfg);
    aga_reset(a);

    int res = rr(10) < 5 ? 0 : rr(10) < 8 ? 1 : 2;
    int planes = 1 + rr(res == 2 ? 2 : res == 1 ? 4 : 6);
    if (rr(8) == 0) planes = 8;
    uint16_t con0 = (uint16_t)(((planes & 7) << 12) | ((planes & 8) ? 0x10 : 0) | 0x200
                    | (res == 1 ? 0x8000 : 0) | (res == 2 ? 0x40 : 0));
    if (rr(6) == 0) con0 |= 0x0400;           /* DPF */
    if (rr(8) == 0) con0 |= 0x0800;           /* HAM */
    if (rr(5) == 0) con0 |= 0x0001;           /* ECSENA */
    uint32_t cop = cl = 0x1000;
    cmove(0x1FC, (uint16_t)(rr(4) == 0 ? rr(16) : 0));           /* FMODE */
    cmove(0x100, con0);
    cmove(0x102, (uint16_t)(rr(3) ? rnd() : 0));                  /* BPLCON1 scroll */
    cmove(0x104, (uint16_t)rnd() & 0x7F);                        /* BPLCON2 */
    cmove(0x106, (uint16_t)(rr(4) == 0 ? (rnd() & 0xFC3F) : 0x0C00));
    cmove(0x10C, (uint16_t)(rr(4) == 0 ? rnd() : 0x0011));        /* BPLCON4 */
    cmove(0x108, (uint16_t)(rr(5) - 2) * 8); cmove(0x10A, (uint16_t)(rr(5) - 2) * 8);
    int vs = 0x20 + rr(32), hs = 0x60 + rr(0x40);
    int ve = 0x100 + rr(0x30), he = 0x1A0 + rr(0x40);
    cmove(0x08E, (uint16_t)(((vs & 255) << 8) | (hs & 255)));
    cmove(0x090, (uint16_t)(((ve & 255) << 8) | (he & 255)));
    int ds = 0x20 + 2 * rr(16), de = 0xB0 + 2 * rr(20);
    cmove(0x092, (uint16_t)ds); cmove(0x094, (uint16_t)de);
    for (int p = 0; p < 8; p++) {
        uint32_t ad = 0x10000 + (uint32_t)p * 0x14000 + 2 * (uint32_t)rr(64);
        cmove((uint16_t)(0xE0 + p * 4), (uint16_t)(ad >> 16));
        cmove((uint16_t)(0xE2 + p * 4), (uint16_t)ad);
    }
    int sprites = rr(2);
    for (int s = 0; s < 8; s++) {
        uint32_t p = 0xC0000 + (uint32_t)s * 0x1000;
        int svs = 0x30 + rr(100), sve = svs + 1 + rr(150), shs = 0x40 + rr(0x120);
        w16(p, (uint16_t)(((svs & 255) << 8) | ((shs >> 1) & 255)));
        w16(p + 2, (uint16_t)(((sve & 255) << 8) | (((svs >> 8) & 1) << 2) | (((sve >> 8) & 1) << 1) | (shs & 1) | (rr(3) == 0 ? 0x80 : 0)));
        for (int l = 0; l < sve - svs; l++) { w16(p + 4 + l * 4, (uint16_t)rnd()); w16(p + 6 + l * 4, (uint16_t)rnd()); }
        w16(p + 4 + (sve - svs) * 4, 0); w16(p + 6 + (sve - svs) * 4, 0);
        cmove((uint16_t)(0x120 + s * 4), (uint16_t)(p >> 16));
        cmove((uint16_t)(0x122 + s * 4), (uint16_t)p);
    }
    for (int c = 0; c < 32; c++) cmove((uint16_t)(0x180 + c * 2), (uint16_t)rnd() & 0xFFF);
    int busy = rr(3);                         /* 0 quiet, 1 some, 2 Jim Power */
    for (int l = 0x1C; l < 0x138 && cl < 0xF000; l++) {
        if (busy == 0 && rr(16)) continue;
        if (busy == 1 && rr(3)) continue;
        if (l == 0x100) cwait(0xFF, 0xDF);
        cwait(l, 0x07 + 2 * rr(8));
        int n = busy == 2 ? 8 + rr(32) : rr(6);
        for (int k = 0; k < n; k++) {
            int what = rr(24);
            if (what < 15) cmove((uint16_t)(0x180 + rr(32) * 2), (uint16_t)rnd() & 0xFFF);
            else if (what < 17) cmove(0x102, (uint16_t)rnd());
            else if (what < 18) cmove(0x104, (uint16_t)rnd() & 0x7F);
            else if (what < 19) cmove(0x100, (uint16_t)(con0 ^ (rr(2) ? 0x0400 : 0)));
            else if (what < 20) cwait(l, 0x20 + 2 * rr(0x60));
            else if (what < 23) {             /* a sprite pair moved along the line together (Risky Woods) */
                int pr = rr(4); uint16_t pos = (uint16_t)((l << 8) | (0x40 + rr(0x80)));
                cmove((uint16_t)(0x140 + pr * 16), pos); cmove((uint16_t)(0x148 + pr * 16), pos);
            } else cmove((uint16_t)(0x140 + rr(8) * 8), (uint16_t)((l << 8) | (0x40 + rr(0x80))));
        }
    }
    cend();
    aga_custom_wput(a, 0x080, (uint16_t)(cop >> 16));
    aga_custom_wput(a, 0x082, (uint16_t)cop);
    aga_custom_wput(a, 0x088, 0);
    aga_custom_wput(a, 0x096, (uint16_t)(0x8000 | 0x0200 | 0x0100 | 0x0080 | (sprites ? 0x0020 : 0)));
    if (cfg.collisions) aga_custom_wput(a, 0x098, (uint16_t)rnd());
    uint32_t h = 2166136261u;
    for (int f = 0; f < 4; f++) {
        aga_run_frame(a);
        const uint32_t *fb = aga_framebuffer(a);
        for (int i = 0; i < AGA_OUT_W * AGA_OUT_H; i++) h = (h ^ fb[i]) * 16777619u;
        h = (h ^ aga_read(a, 0xDFF00E, 2)) * 16777619u;   /* CLXDAT */
    }
    aga_destroy(a);
    return h;
}

int main(int argc, char **argv)
{
    uint32_t first = argc > 1 ? (uint32_t)atoi(argv[1]) : 1;
    int count = argc > 2 ? atoi(argv[2]) : 100;
    chip = malloc(CHIP);
    for (int i = 0; i < count; i++) printf("%u %08x\n", first + i, run_seed(first + i));
    return 0;
}
