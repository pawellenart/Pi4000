/* pi500_hdmi.h - the Pi 500's HDMI output (docs/PI500.md, "Stage 4").
 * Included by pi500.c in the Pi 500 kernel only. The registers' places:
 * pi500.h; the change between 50 and 60 Hz itself: aga_hdmi_retime().
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef PI500_HDMI_H
#define PI500_HDMI_H

#define PI500_HDMI_LOOK   1       /* timing before and after in the log; out again when stage 4 is done */

static void pi500_hdmi_map(void)
{
#ifndef PI500_QEMU                                       /* there: empty memory, reads as 0 */
    static const struct { uint32_t bus, len; uint64_t phys; } dev[] = {
        { PI500_B_PV,   0x02000, 0x107c410000ul },
        { PI500_B_HDMI, 0x0a000, 0x107c700000ul },
        { PI500_B_HD,   0x01000, 0x107c720000ul },
        { PI500_B_DMA,  0x01000, 0x1000010000ul },
    };
    for (unsigned i = 0; i < sizeof dev / sizeof dev[0]; i++)
        mmu_map(dev[i].phys, PI500_IO + (dev[i].bus - 0x7e000000u), dev[i].len,
                MMU_ACCESS | MMU_ALLOW_EL0 | MMU_ATTR_DEVICE, 0);
#endif
}

#if PI500_HDMI_LOOK
static uint32_t bus_rd(uint32_t bus) { return rd(PI500_IO + (bus - 0x7e000000u)); }

/* Only reads. An HDMI register read without its clock can stop the core for
   good: first the picture must be seen running. */
static void pi500_hdmi_look(void)
{
    uint64_t f, t, t0 = 0, t1 = 0;
    uint32_t last = bus_rd(PI500_B_LINE) & 0x1fffu, n = 0;
    __asm__ volatile("mrs %0, CNTFRQ_EL0; mrs %1, CNTPCT_EL0" : "=r"(f), "=r"(t));
    for (uint64_t end = t + f / 2; t < end && n < 11; ) {      /* each time the lines start again */
        uint32_t l = bus_rd(PI500_B_LINE) & 0x1fffu;
        __asm__ volatile("isb; mrs %0, CNTPCT_EL0" : "=r"(t));
        if (l < last) { if (!n++) t0 = t; t1 = t; }
        last = l;
    }
    kprintf("[HDMI] port %d: %d pictures in %d us\n", pi500_screen.channel, n ? n - 1 : 0,
            (uint32_t)((t1 - t0) * 1000000u / f));
    if (n < 2) return;
    uint32_t avi = PI500_B_PACKETS + 2 * 0x24;
    kprintf("[HDMI] pixel valve %08x, HORZA %08x, HORZB %08x, infoframe %08x %08x %08x, slots %08x %08x\n",
            bus_rd(PI500_B_PV_PORT + 0x10), bus_rd(PI500_B_CORE + 0xec), bus_rd(PI500_B_CORE + 0xf0),
            bus_rd(avi), bus_rd(avi + 4), bus_rd(avi + 8), bus_rd(PI500_B_CORE + 0xc4), bus_rd(PI500_B_CORE + 0xcc));
}
#else
static void pi500_hdmi_look(void) {}
#endif

/* The firmware always starts with 60 Hz, whatever config.txt says; on a Pi 4
   config.txt does this part. */
static void pi500_hdmi_start(void)
{
    extern int aga_hdmi_retime(int ntsc);
    extern int bm_boot_ntsc;
    pi500_hdmi_look();
    if (!bm_boot_ntsc && aga_hdmi_retime(0) == 0) pi500_hdmi_look();
}
#endif
