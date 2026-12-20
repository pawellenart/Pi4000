/* pi500_sound.h - what HDMI sound needs on the Pi 500 (docs/PI500.md, "Stage 4").
 * Included by aga_hdmi.c in the Pi 500 kernel only, after its register names.
 * The MAI is the Pi 4's in another place, with other threshold fields. The DMA
 * is the 40 bit kind: other registers, another control block, and addresses of
 * control blocks shifted right by 5. Values as Linux uses them (vc4_hdmi.c,
 * bcm2835-dma.c, bcm2712*.dtsi).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef PI500_SOUND_H
#define PI500_SOUND_H

#undef  DMA_BASE
#undef  DMA_SRC
#undef  DMA_DEBUG
#undef  DMA_ENABLE
#undef  CS_ERROR
#undef  DBG_ERRORS
#define DMA_BASE     PI500_B_DMA
#define DMA_DEBUG(c) (DMA_BASE + (c) * 0x100u + 0x0c)
#define DMA_SRC(c)   (DMA_BASE + (c) * 0x100u + 0x14)
#define DMA_ENABLE   DMA_DEBUG(7)                /* there is none; only read, and not used */
#define CS_ERROR     (1u << 10)
#define DBG_ERRORS   15u                         /* write, FIFO, read, control block */

#define P5_CS_PROT   (3u << 8)
#define P5_CS_BUSY   (1u << 25)                  /* transfers still on their way */
#define P5_CS_QOS    ((10u << 16) | (15u << 20)) /* the second one while the MAI runs low */
#define P5_DBG_RESET (1u << 23)
#define P5_BURST_4   (3u << 8)
#define P5_INC       (1u << 12)
#define P5_WIDE      (2u << 13)                  /* 128 bits */
#define P5_IO_TOP    0x10u                       /* devices: 0x10_7cxxxxxx */

/* Channels 0 to 5 are the old kind, the firmware uses 6 and 11. */
static const struct hdmi_hw *pi500_hdmi_hw(void)
{
    static struct hdmi_hw h;
    uint32_t core = PI500_B_CORE, one = pi500_screen.channel ? 1u : 0u, mai = PI500_B_HD + 0x10u + one * 0x20u;
    h = (struct hdmi_hw){ one ? "HDMI1 (Pi 500)" : "HDMI0 (Pi 500)",
        mai, mai + 0x04, mai + 0x08, mai + 0x0c, mai + 0x10,
        core + 0xa4, core + 0xa8, core + 0xc0, core + 0xc4, core + 0xcc, core + 0xd0, core + 0xd4, core + 0xd8, core + 0xe8,
        PI500_B_PACKETS,
        core + 0xa4, 0,                          /* no such bit in the PHY: a register written back as it is */
        one ? 13u : 12u,                         /* this chip's stepping (bcm2712d0.dtbo); 10 and 17 on the first Pi 5 */
        (0x10u << 23) | (0x10u << 15) | (0x1cu << 7) | 0x1cu, 0x10, 0x0780 };
    return &h;
}

static void pi500_dma_reset(int c)
{
    uint64_t end = cntvct() + cntfrq() / 20000;  /* 50 us at most */
    wr(DMA_CS(c), rd(DMA_CS(c)) & ~CS_ACTIVE);
    while ((rd(DMA_CS(c)) & P5_CS_BUSY) && cntvct() < end) ;
    wr(DMA_CS(c), P5_CS_PROT);
    wr(DMA_DEBUG(c), rd(DMA_DEBUG(c)) | P5_DBG_RESET);
}

/* one block: the ring, then itself again */
static void pi500_dma_start(int c, volatile uint32_t *cb, uint32_t from, uint32_t bytes)
{
    cb[0] = LE32((1u << 2) | (hw->dreq << 9) | (1u << 15));     /* wait for the answer, the MAI sets the pace */
    cb[1] = LE32(from);
    cb[2] = LE32(P5_INC | P5_WIDE | P5_BURST_4);
    cb[3] = LE32(0x7c000000u | (hw->mai_data & 0xffffffu));
    cb[4] = LE32(P5_IO_TOP | P5_BURST_4);
    cb[5] = LE32(bytes);
    cb[6] = LE32(cb_bus);
    cb[7] = 0;
    __asm__ volatile("dsb sy" ::: "memory");
    pi500_dma_reset(c);
    wr(DMA_DEBUG(c), rd(DMA_DEBUG(c)) & DBG_ERRORS);            /* only those set: a 1 for another one sets it */
    wr(DMA_CB(c), cb_bus);
    wr(DMA_CS(c), CS_ACTIVE | P5_CS_PROT | P5_CS_QOS);
}
#endif
