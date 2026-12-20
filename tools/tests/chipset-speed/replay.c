/* 2W_Amiga: replay a ChipNNN.bin dump (bm_shot.c) in the chipset core on a PC.
 * Loads the chip RAM, the registers (aga_load_registers: frame-start state,
 * beam at line 0) and the palette, runs N frames with nothing writing chip RAM
 * (no 68k), and writes every frame as a PPM: <out>_NN.ppm.
 *   replay ChipNNN.bin out [frames] [timed frames]
 * What it shows is the copper list as it stood at dump time, drawn without
 * the CPU - a frame that differs from the screenshot points at the CPU's
 * timing, one that matches points at the chipset.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "aga/chipset.h"

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "replay ChipNNN.bin out [frames]\n"); return 1; }
    int frames = argc > 3 ? atoi(argv[3]) : 4;
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)n);
    if (fread(b, 1, (size_t)n, f) != (size_t)n) { perror("read"); return 1; }
    fclose(f);
    if (memcmp(b, "2WCHIP01", 8)) { fprintf(stderr, "not a 2W chip dump\n"); return 1; }
    uint32_t hsize = be32(b + 8), chip_n = be32(b + 12);
    uint16_t regs[256]; uint32_t colors[256];
    for (int i = 0; i < 256; i++) regs[i] = (uint16_t)(b[100 + 2 * i] << 8 | b[101 + 2 * i]);
    for (int i = 0; i < 256; i++) colors[i] = be32(b + 612 + 4 * i);
    uint32_t size = 2u << 20;
    uint8_t *chip = calloc(1, size);
    memcpy(chip, b + hsize, chip_n < size ? chip_n : size);

    aga_config_t cfg; memset(&cfg, 0, sizeof cfg);
    cfg.render = 1; cfg.blit_immediate = 1;
    aga_t *a = aga_create(chip, size, &cfg);
    aga_reset(a);
    aga_load_registers(a, regs);
    for (int i = 0; i < 256; i++) aga_set_color(a, i, colors[i]);
    for (int fr = 0; fr < frames; fr++) {
        aga_run_frame(a);
        char name[512];
        snprintf(name, sizeof name, "%s_%02d.ppm", argv[2], fr);
        FILE *o = fopen(name, "wb");
        fprintf(o, "P6\n%d %d\n255\n", AGA_OUT_W, AGA_OUT_H);
        const uint32_t *fb = aga_framebuffer(a);
        for (int i = 0; i < AGA_OUT_W * AGA_OUT_H; i++) {
            uint8_t px[3] = { (uint8_t)(fb[i] >> 16), (uint8_t)(fb[i] >> 8), (uint8_t)fb[i] };
            fwrite(px, 1, 3, o);
        }
        fclose(o);
    }
    /* then the time per frame of the same picture, as bench.c measures it
       (the chip RAM does not change: no CPU) */
    int tf = argc > 4 ? atoi(argv[4]) : 200;
    uint32_t pc[8]; aga_perf_counts(a, pc); uint32_t cw0 = pc[4];
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int i = 0; i < tf; i++) aga_run_frame(a);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    aga_perf_counts(a, pc);
    double us = tf > 0 ? ((t1.tv_sec - t0.tv_sec) * 1e9 + (t1.tv_nsec - t0.tv_nsec)) / 1e3 / tf : 0;
    printf("%d frames from %s (chip %u bytes); %.1f us/frame over %d, copper writes/frame %u\n",
           frames, argv[1], chip_n, us, tf, tf > 0 ? (pc[4] - cw0) / (unsigned)tf : 0);
    return 0;
}
