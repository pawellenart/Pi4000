/* pi500_hdmi.h - the Pi 500's HDMI output (docs/PI500.md, "Stage 4").
 * Included by pi500.c in the Pi 500 kernel only. The registers' places:
 * pi500.h; the change between 50 and 60 Hz itself: aga_hdmi_retime().
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef PI500_HDMI_H
#define PI500_HDMI_H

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

/* The firmware always starts with 60 Hz, whatever config.txt says; on a Pi 4
   config.txt does this part. */
static void pi500_hdmi_start(void)
{
    extern int aga_hdmi_retime(int ntsc);
    extern int bm_boot_ntsc;
    if (!bm_boot_ntsc) aga_hdmi_retime(0);
}
#endif
