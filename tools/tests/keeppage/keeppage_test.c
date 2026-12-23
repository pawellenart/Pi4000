/* Pi4000 v1.56: aga_keep_render_page - a frame left out of the HDMI picture
   is drawn over in the same page, never in the page after it (issue #27).
   Also: the chipset runs NTSC frames (59832 colour clocks) on a PAL machine. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "aga/chipset.h"
#define CHIP (2u << 20)
static int fails, checks;
static void ok(int c, const char *what) { checks++; if (!c) { fails++; printf("FAIL: %s\n", what); } else printf("ok   %s\n", what); }
static uint32_t page[3][AGA_OUT_W * AGA_OUT_H];
static int which(const uint32_t *p) { for (int i = 0; i < 3; i++) if (p == page[i]) return i; return -1; }
int main(void)
{
    uint8_t *chip = calloc(1, CHIP);
    aga_config_t cfg; memset(&cfg, 0, sizeof cfg); cfg.render = 1; cfg.blit_immediate = 1;
    aga_t *a = aga_create(chip, CHIP, &cfg);
    aga_reset(a);
    aga_set_framebuffers3(a, page[0], page[1], page[2]);
    /* a lores screen so lines are drawn */
    uint32_t cl = 0x1000;
    #define W(x,v) do { chip[x] = (uint8_t)((v) >> 8); chip[(x) + 1] = (uint8_t)(v); } while (0)
    W(cl, 0x100); W(cl + 2, 0x1200); W(cl + 4, 0x180); W(cl + 6, 0x0F00); W(cl + 8, 0xFFFF); W(cl + 10, 0xFFFE);
    aga_custom_wput(a, 0x08E, 0x2C81); aga_custom_wput(a, 0x090, 0x2CC1);
    aga_custom_wput(a, 0x092, 0x38); aga_custom_wput(a, 0x094, 0xD0);
    aga_custom_wput(a, 0x080, 0); aga_custom_wput(a, 0x082, (uint16_t)cl);
    aga_custom_wput(a, 0x096, 0x8000 | 0x0200 | 0x0100 | 0x0080);
    aga_run_frame(a); aga_run_frame(a);
    /* normal rotation: 3 different pages in a row */
    int p0 = which(aga_framebuffer(a)); aga_run_frame(a);
    int p1 = which(aga_framebuffer(a)); aga_run_frame(a);
    int p2 = which(aga_framebuffer(a));
    ok(p0 >= 0 && p1 >= 0 && p2 >= 0 && p0 != p1 && p1 != p2 && p0 != p2, "without a drop the three pages rotate");
    /* a drop right after the frame ended: the next frame goes into the same page */
    int done = which(aga_framebuffer(a));
    ok(aga_keep_render_page(a) == 1, "kept at the top of the frame");
    ok(which(aga_framebuffer_live(a)) == done, "the page being drawn is the one just left out");
    aga_run_frame(a);
    ok(which(aga_framebuffer(a)) == done, "the next finished frame is in that page");
    /* the page the display scans (the one before) is never touched: it is neither */
    ok(which(aga_framebuffer_live(a)) != done, "after it the rotation goes on");
    /* not once lines of the new frame are being drawn */
    aga_run_cycles(a, 227 * 60);
    int live = which(aga_framebuffer_live(a));
    ok(aga_keep_render_page(a) == 0 && which(aga_framebuffer_live(a)) == live, "refused in the middle of a frame");
    /* NTSC on a PAL machine (BEAMCON0 PAL bit clear) */
    aga_custom_wput(a, 0x1DC, 0x0000);
    aga_run_frame(a); aga_run_frame(a); aga_run_frame(a);
    ok(aga_is_ntsc(a) && aga_last_frame_cck(a) >= 59700 && aga_last_frame_cck(a) <= 59900, "BEAMCON0 NTSC: 263-line frames (59.3 a second)");
    done = which(aga_framebuffer(a));
    ok(aga_keep_render_page(a) == 1, "kept on NTSC too");
    aga_run_frame(a);
    ok(which(aga_framebuffer(a)) == done, "NTSC: same page again");
    /* own frames (no external pages): untouched */
    aga_t *b = aga_create(chip, CHIP, &cfg); aga_reset(b); aga_run_frame(b);
    ok(aga_keep_render_page(b) == 0, "the core's own frames: nothing to keep");
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
