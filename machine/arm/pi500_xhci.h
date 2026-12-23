/* pi500_xhci.h - Pi4000 on the Raspberry Pi 500: USB (docs/PI500.md).
 *
 * A part of bm_xhci.c, the Pi 4's xHCI driver, which includes this file twice:
 * first in place of the BCM2711's PCIe and the VL805, then in place of
 * bm_xhci_main(). Everything between is shared with the Pi 4.
 *
 * The Pi 500 has two USB controllers (Synopsys DWC3, xHCI when a host) in its
 * RP1 chip, which sits behind a PCIe port the firmware has set up already
 * (pciex4_reset=0 in config.txt). Nothing here resets that port.
 *
 * Facts from the device tree bcm2712-rpi-500 and the register layouts in
 * Linux (pcie-brcmstb, pinctrl-rp1, dwc3).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef PI500_XHCI_FIRST
#define PI500_XHCI_FIRST
#include "mmu.h"
#include "A64.h"

/* ---- the RP1 ------------------------------------------------------------- */

#ifndef PI500_XHCI_BOARD                                 /* the test brings its own */
#define KERNEL_VIEW(p)  (0xffffff9000000000ul + (p))     /* out of the 68k's reach */
#define RP1_ID          0x20001927u
#define RP1_SIZE        0x400000u
#define USB_AT(n)       (0x200000u + (n) * 0x100000u)

static uintptr_t rp1;                                    /* 0: not found */

/* Where the RP1 is depends on the bootloader (stage 1): the port's windows
   tell. Core 0, before the other cores run: mmu_map has no lock. */
void pi500_usb_map(void)
{
#ifndef PI500_QEMU
    rc = KERNEL_VIEW(PI500_P_PCIE);
    mmu_map(PI500_P_PCIE, rc, 0xa000, MMU_ACCESS | MMU_ATTR_DEVICE, 0);
    if ((rd(rc + MISC_PCIE_STATUS) & 0x30u) == 0x30u)
        for (unsigned w = 0; w < 4 && !rp1; w++) {
            uint32_t bl = rd(rc + MISC_CPU2PCIE_WIN0_BASE_LIMIT + 4 * w);
            uint64_t a = (uint64_t)(rd(rc + MISC_CPU2PCIE_WIN0_BASE_HI + 8 * w) & 0xff) << 32 | (bl & 0xfff0u) << 16;
            uint64_t e = (uint64_t)(rd(rc + MISC_CPU2PCIE_WIN0_LIMIT_HI + 8 * w) & 0xff) << 32 | (bl & 0xfff00000u) | 0xfffffu;
            if (a < 0x1400000000ull || a >= 0x4000000000ull || e < a + RP1_SIZE - 1) continue;   /* not in use */
            mmu_map(a, KERNEL_VIEW(a), RP1_SIZE, MMU_ACCESS | MMU_ATTR_DEVICE, 0);
            if (rd(KERNEL_VIEW(a)) == RP1_ID) rp1 = KERNEL_VIEW(a);
            kprintf("[PI500] PCIe window %u at %p: %s\n", w, (void *)(uintptr_t)a, rp1 ? "the RP1" : "something else");
        }
    if (!rp1) kprintf("[PI500] the RP1 does not answer, PCIe status %08x - no USB\n", rd(rc + MISC_PCIE_STATUS));
#endif
}

/* The way from the RP1 to the memory: PCIe address DMA_BUS + x is x. The
   firmware has set up a way for itself; if that is another one, window 2
   becomes what Linux uses. */
static void way_to_memory(void)
{
    static const uint16_t at[] = { MISC_RC_BAR1_LO, MISC_RC_BAR2_LO, MISC_RC_BAR3_LO, 0x40d4, 0x40dc, 0x40e4, 0x40ec };
    static const uint16_t to[] = { 0x40ac, 0x40b4, 0x40bc, 0x410c, 0x4114, 0x411c, 0x4124 };
    uint64_t want = DMA_BUS + dma_next;
    int ok = 0;
    for (unsigned i = 0; i < sizeof at / sizeof at[0]; i++) {
        uint32_t lo = rd(rc + at[i]), map = rd(rc + to[i]), s = lo & 0x1fu;
        if (!s) continue;
        uint64_t size = 1ull << (s >= 0x1c ? s - 0x1c + 12 : s + 15);
        uint64_t pci = (uint64_t)rd(rc + at[i] + 4) << 32 | (lo & ~0x1fu);
        uint64_t cpu = (uint64_t)rd(rc + to[i] + 4) << 32 | (map & ~0xfffu);
        int mine = (map & 1u) && want >= pci && want + BM_XHCI_DMA_SIZE <= pci + size && want - pci + cpu == dma_next;
        LOG("[PI500] PCIe in %u: %p + %p -> %p%s%s\n", i + 1, (void *)pci, (void *)size, (void *)cpu,
            map & 1u ? "" : " off", mine ? " - used" : "");
        ok |= mine;
    }
    uint32_t mc = rd(rc + MISC_MISC_CTRL);
    LOG("[PI500] PCIe control %08x, RP1 command %08x\n", mc, cfg_rd(1, 0x04));
    if (!ok) {
        LOG("[PI500] PCIe: no way to the memory yet, window 2 set\n");
        wr(rc + MISC_RC_BAR2_LO, 21u);                   /* 64 GB */
        wr(rc + MISC_RC_BAR2_HI, (uint32_t)(DMA_BUS >> 32));
        wr(rc + 0x40b4, 1u);
        wr(rc + 0x40b8, 0);
    }
    if (!(mc & 1u << 12)) wr(rc + MISC_MISC_CTRL, mc | 1u << 12);      /* memory access on */
    cfg_wr(1, 0x04, cfg_rd(1, 0x04) | 0x6u);             /* the RP1: memory, master */
}

/* GPIO 42 and 43 of the RP1: USB power on, too much current */
static void port_power(void)
{
    for (unsigned p = 42; p <= 43; p++) {
        uintptr_t pad = rp1 + 0xf8004u + (p - 34) * 4u, ctl = rp1 + 0xd8004u + (p - 34) * 8u;
        wr(pad, (rd(pad) | 1u << 6) & ~(1u << 7));       /* input on, output not off */
        wr(ctl, (rd(ctl) & ~0xf01fu) | 2u);              /* function "vbus1" */
        LOG("[PI500] GPIO %u: pad %08x, control %08x, status %08x\n", p, rd(pad), rd(ctl), rd(ctl - 4));
    }
}

static int board_up(void)
{
    if (!rp1) return -1;
    way_to_memory();
    port_power();
    return 0;
}
static uintptr_t controller_at(unsigned n) { return rp1 + USB_AT(n); }

/* The DWC3 around the xHCI: a host, with the settings the device tree asks for */
static int controller_up(uintptr_t b)
{
    uint32_t id = rd(b + 0xc120), n = rd(b + 4) >> 24;
    LOG("[PI500] USB core %08x, %u ports, control %08x\n", id, n, rd(b + 0xc110));
    if (id >> 16 != 0x5533u || n < 2 || n > 16) return -1;
    wr(b + 0xc2c0, (rd(b + 0xc2c0) & ~(1u << 27 | 1u << 17)) | 1u << 28);             /* USB 3 PHY: no suspend, dis_rxdet_inp3 */
    for (uint32_t i = 0; i < n - 1; i++)
        wr(b + 0xc200 + 4 * i, (rd(b + 0xc200 + 4 * i) & ~(1u << 6)) | 1u << 8);      /* USB 2 PHYs: no suspend */
    uint32_t ctl = rd(b + 0xc110) & ~(3u << 4 | 1u << 3);
    if ((rd(b + 0xc144) >> 24 & 3u) == 1u) ctl &= ~1u;                                /* clock gating as intended */
    wr(b + 0xc110, ctl);
    wr(b + 0xc104, (rd(b + 0xc104) & ~(15u << 8)) | 7u << 8);                         /* axi-pipe-limit 8 */
    if ((id & 0xffffu) >= 0x310au) wr(b + 0xc19c, rd(b + 0xc19c) | 1u << 14);
    wr(b + 0xc11c, (rd(b + 0xc11c) & ~(1u << 26)) | 1u << 31 | 1u << 24 |
                   1u << 19 | 1u << 17 | 1u << 15);                                   /* enhanced-nak-fs, no park mode SS and FS/LS */
    wr(b + 0xc108, (rd(b + 0xc108) & ~(0xfu << 24 | 0xffu << 16)) | 1u << 29 | 2u << 24 | 8u << 16);   /* tx-thr-num-pkt, tx-max-burst */
    wr(b + 0xc110, (rd(b + 0xc110) & ~(3u << 12)) | 1u << 12);                        /* a host */
    return 0;
}
#endif

#else /* second time: in place of bm_xhci_main() */

/* ---- two controllers ------------------------------------------------------ */

/* The driver keeps one controller's state in its own variables. They are
   swapped here; all USB runs on one core at a time. */
#define STATE(X) X(xhci) X(op) X(rt) X(db) X(ports) X(maxslots) X(csz) X(dcbaa) X(cmd) X(evt) X(erst) \
                 X(eps) X(neps) X(ua) X(ports_done) \
                 X(devs) X(hubs) X(slot_out) X(slot_in) X(slot_ep0) X(msc)   /* v1.57 */
#define CONTROLLERS 2
static struct {
    int ready;
#define X(v) __typeof__(v) v;
    STATE(X)
#undef X
} ctls[CONTROLLERS];
static unsigned now_ctl;
static void use_controller(unsigned n)
{
    if (n == now_ctl) return;
#define X(v) memcpy((void *)&ctls[now_ctl].v, (const void *)&v, sizeof v); memcpy((void *)&v, (const void *)&ctls[n].v, sizeof v);
    STATE(X)
#undef X
    now_ctl = n;
}

static void power_ports(void)
{
    for (uint32_t p = 1; p <= ports; p++) {
        uintptr_t ps = op + 0x400 + 0x10u * (p - 1);
        uint32_t v = rd(ps);
        if (!(v & (1u << 9))) wr(ps, (v & 0x0e00c3e0u & ~(1u << 1)) | (1u << 9));
    }
}

static int usb_started;
void pi500_usb_start(void)
{
    if (usb_started) return;
    usb_started = 1;
    if (!aga_chip_base) return;
    dma_next = aga_chip_base + aga_chip_size + AGA_FB_RESERVE;
    dma_end = dma_next + BM_XHCI_DMA_SIZE;
    if (board_up()) { kprintf("[XHCI] no USB\n"); return; }
    scratch = dma_alloc(1024, 64);
    for (unsigned n = 0; n < CONTROLLERS; n++) {
        use_controller(n);
        xhci = controller_at(n);
        if (controller_up(xhci) || xhci_start()) { kprintf("[XHCI] controller %u did not start\n", n); continue; }
        power_ports();
        ctls[n].ready = 1;
    }
    mdelay(500);
    for (unsigned n = 0; n < CONTROLLERS; n++) {
        if (!ctls[n].ready) continue;
        use_controller(n);
        LOG("[XHCI] controller %u:\n", n);
        scan_ports();
        for (int i = 0; i < neps; i++) { if (eps[i].kind == 1) bm_xhci_keyboards++; else bm_xhci_mice++; }
    }
    kprintf("[XHCI] ready: %u keyboard(s), %u mouse/mice\n", bm_xhci_keyboards, bm_xhci_mice);
}

#if PI500_BOOT_TEXT
/* Before the Amiga runs: what keyboard and mouse send, as text */
void pi500_usb_show(void)
{
    static int lines;
    for (unsigned n = 0; n < CONTROLLERS; n++) {
        if (!ctls[n].ready) continue;
        use_controller(n);
        volatile uint32_t *e;
        while ((e = evt_next())) {
            uint32_t d2 = get(&e[2]), d3 = get(&e[3]);
            struct hidep *h = 0;
            for (int i = 0; i < neps; i++)
                if (((d3 >> 10) & 0x3f) == TRB_EV_TRANSFER && eps[i].slot == (int)(d3 >> 24) && eps[i].dci == (int)(d3 >> 16 & 0x1f)) h = &eps[i];
            if (h) {
                const uint8_t *b = h->buf;
                if (lines++ < 24)
                    kprintf("[PI500] %s (%u): %02x %02x %02x %02x %02x %02x %02x %02x\n", h->kind == 1 ? "key" : "mouse",
                            d2 >> 24, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]);
                hid_queue(h);
            } else evt_other(e);
            evt_done();
        }
    }
}
#endif

void bm_xhci_main(void)
{
    __asm__ volatile("msr daifset, #4" ::: "memory");                /* as on the Pi 4 */
    extern volatile uint64_t bm_m68k_start_tick;
    while (!__atomic_load_n(&bm_m68k_start_tick, __ATOMIC_ACQUIRE)) mdelay(10);
    pi500_usb_start();
    extern void bm_pi_reboot(void);
    uint64_t rescan = now() + hz() * 2;
    for (;;) {
        int again = now() > rescan;
        if (again) rescan = now() + hz() * 2;
        for (unsigned n = 0; n < CONTROLLERS; n++) {
            if (!ctls[n].ready) continue;
            use_controller(n);
            for (int i = 0; i < 16; i++) {
                volatile uint32_t *e = evt_next();
                if (!e) break;
                evt_other(e); evt_done();
            }
            ua_service();
            msc_service();                                           /* v1.57: the stick's sectors for core 2 */
            if (again) { scan_ports(); scan_hubs(); }                /* a device plugged in or out */
        }
        if (bm_xhci_take_reboot()) bm_pi_reboot();
        udelay(200);
    }
}
#endif
