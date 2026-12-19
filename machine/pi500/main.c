/* main.c - Pi4000 on the Raspberry Pi 500, stage 1: the start-up test.
 *
 * Not an Amiga yet. It proves on the real machine what Pi4000 will stand on:
 * big endian at EL1, the memory map with 40 bit addresses, all four cores,
 * the firmware's mailbox and frame buffer, the serial line. Then it asks the
 * chips the next stages need for their IDs. Nothing is written to the SD card.
 *
 * The result is on the screen and, the same text, on the serial line.
 * docs/PI500.md tells how to read it.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdarg.h>
#include <stdint.h>
#include "board.h"

#define VERSION "stage 1, test 1"

#define LE32(x) __builtin_bswap32(x)      /* this code is big endian, the chips are little */
#define dsb()   __asm__ volatile("dsb sy" ::: "memory")
#define isb()   __asm__ volatile("isb" ::: "memory")
#define sysreg(name) ({ uint64_t _v; __asm__ volatile("mrs %0, " #name : "=r"(_v)); _v; })

extern char _start[], _end[], secondary_start[];
extern void mmu_enable(void);
extern int64_t psci_call(uint64_t fn, uint64_t a, uint64_t b, uint64_t c);
extern const uint8_t topaz8_chardata[];
extern const uint32_t topaz8_charloc[];

/* GCC may call these by itself */
void *memset(void *d, int c, __SIZE_TYPE__ n) { volatile uint8_t *p = d; while (n--) *p++ = (uint8_t)c; return d; }
void *memcpy(void *d, const void *s, __SIZE_TYPE__ n) { volatile uint8_t *p = d; const uint8_t *q = s; while (n--) *p++ = *q++; return d; }

/* ---- time and registers ----------------------------------------------------- */

static uint64_t ticks(void) { isb(); return sysreg(CNTPCT_EL0); }
static uint64_t usec(uint64_t us) { return sysreg(CNTFRQ_EL0) * us / 1000000u; }
static void delay_us(uint64_t us) { uint64_t t = ticks(), n = usec(us); while (ticks() - t < n) ; }

static uint32_t rd32(uint64_t a) { uint32_t v = *(volatile uint32_t *)a; __asm__ volatile("dsb ld" ::: "memory"); return LE32(v); }
static void wr32(uint64_t a, uint32_t v) { __asm__ volatile("dsb st" ::: "memory"); *(volatile uint32_t *)a = LE32(v); }

/* Reads a register that may not answer: 0 = it did. start.S catches the abort. */
volatile uint32_t probe_active, probe_failed;
static int probe32(uint64_t a, uint32_t *v)
{
    uint32_t r = 0;
    probe_failed = 0; probe_active = 1;
    dsb(); isb();
    __asm__ volatile("ldr %w0, [%1]" : "+r"(r) : "r"(a) : "memory");
    dsb(); isb();
    probe_active = 0;
    *v = LE32(r);
    return probe_failed ? -1 : 0;
}

/* ---- text: kept in memory, shown on whatever works already ------------------- */

static char     log_text[12000];
static uint32_t log_len, log_serial, log_screen;
static int      serial_ok, screen_ok, mmu_on;
static uint32_t lock_word;

static void lock(void)   { while (mmu_on && __atomic_exchange_n(&lock_word, 1, __ATOMIC_ACQUIRE)) __asm__ volatile("yield"); }
static void unlock(void) { if (mmu_on) __atomic_store_n(&lock_word, 0, __ATOMIC_RELEASE); }

static void serial_putc(char c)
{
    uint64_t t = ticks(), n = usec(20000);
    while (rd32(UART_BASE + 0x18) & (1u << 5))        /* FR: sender full */
        if (ticks() - t > n) { serial_ok = 0; return; }
    wr32(UART_BASE, (uint8_t)c);
}

static uint64_t fb;
static uint32_t fb_w, fb_h, fb_pitch, scale, text_rows, cur_x, cur_y;

static void px(uint32_t x, uint32_t y, uint32_t argb)
{
    if (x < fb_w && y < fb_h) *(volatile uint32_t *)(fb + (uint64_t)y * fb_pitch + x * 4u) = LE32(argb);
}
static void box(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t argb)
{
    for (uint32_t j = y; j < y + h; j++) for (uint32_t i = x; i < x + w; i++) px(i, j, argb);
}
static void glyph(uint32_t col, uint32_t row, char c)
{
    uint8_t u = (uint8_t)c;
    if (u < 32 || u > 126) u = '?';
    const uint8_t *d = &topaz8_chardata[(topaz8_charloc[u - 32] >> 16) >> 3];
    uint32_t x0 = (2 + col) * 8 * scale, y0 = 10 * scale + row * 9 * scale;
    for (uint32_t y = 0; y < 8; y++)
        for (uint32_t x = 0; x < 8; x++)
            box(x0 + x * scale, y0 + y * scale, scale, scale, d[y * 192] & (0x80u >> x) ? 0xffffffffu : 0xff000000u);
}
static void screen_putc(char c)
{
    if (c == '\n') { cur_x = 0; cur_y++; return; }
    if (cur_y < text_rows) glyph(cur_x++, cur_y, c);
}

static void show(void)                                /* lock held */
{
    if (serial_ok) for (; log_serial < log_len && serial_ok; log_serial++) {
        if (log_text[log_serial] == '\n') serial_putc('\r');
        serial_putc(log_text[log_serial]);
    }
    if (screen_ok) for (; log_screen < log_len; log_screen++) screen_putc(log_text[log_screen]);
    dsb();
}

static void putch(char c) { if (log_len < sizeof log_text) log_text[log_len++] = c; }
static void putnum(uint64_t v, unsigned base, int width, char pad)
{
    char b[24]; int n = 0;
    do { unsigned d = (unsigned)(v % base); b[n++] = (char)(d < 10 ? '0' + d : 'a' + d - 10); v /= base; } while (v);
    for (int i = n; i < width; i++) putch(pad);
    while (n) putch(b[--n]);
}
/* %s %c %d %u %x, l = 64 bit, width with or without leading 0 */
static void say(const char *f, ...)
{
    va_list ap;
    va_start(ap, f);
    lock();
    for (; *f; f++) {
        if (*f != '%') { putch(*f); continue; }
        int width = 0, lng = 0; char pad = ' ';
        f++;
        if (*f == '0') { pad = '0'; f++; }
        while (*f >= '0' && *f <= '9') width = width * 10 + *f++ - '0';
        if (*f == 'l') { lng = 1; f++; }
        if (*f == 's') { const char *s = va_arg(ap, const char *); while (*s) putch(*s++); }
        else if (*f == 'c') putch((char)va_arg(ap, int));
        else if (*f == 'd') { int64_t v = lng ? va_arg(ap, int64_t) : va_arg(ap, int); if (v < 0) { putch('-'); v = -v; } putnum((uint64_t)v, 10, width, pad); }
        else putnum(lng ? va_arg(ap, uint64_t) : va_arg(ap, uint32_t), *f == 'x' ? 16 : 10, width, pad);
    }
    show();
    unlock();
    va_end(ap);
}

/* OK / FAIL in front of each result: easy to find on a photo */
static unsigned failures;
static const char *verdict(int ok) { if (!ok) __atomic_fetch_add(&failures, 1, __ATOMIC_RELAXED); return ok ? "OK  " : "FAIL"; }

/* ---- the LED: on = started, slow blinking = test finished -------------------- */

static void led(int on)
{
#ifndef PI500_QEMU
    uint32_t v = rd32(GPIO_AON_BASE + 4);
    wr32(GPIO_AON_BASE + 4, on ? v & ~(1u << LED_BIT) : v | (1u << LED_BIT));
#else
    (void)on;
#endif
}

void panic(uint64_t vec, uint64_t esr, uint64_t elr, uint64_t far)
{
    lock_word = 0;
    say("FAIL exception %d: ESR %lx at +%lx, address %lx\n", (int)vec, esr, elr - (uint64_t)_start, far);
    for (;;) {                                        /* two short flashes, pause */
        led(1); delay_us(120000); led(0); delay_us(120000);
        led(1); delay_us(120000); led(0); delay_us(900000);
    }
}

/* ---- memory map -------------------------------------------------------------- */

#define MB2         0x200000ull
#define MAP_RAM     0u                    /* cached, may hold code */
#define MAP_RO      1u                    /* cached, read only */
#define MAP_FB      2u                    /* not cached */
#define MAP_IO      3u

uint64_t mmu_l1[512] __attribute__((aligned(4096)));
static uint64_t mmu_tab[12][512] __attribute__((aligned(4096)));
static unsigned mmu_ntab;

static uint64_t attr(unsigned how)
{
    uint64_t a = 1ull << 10 | 3ull << 8;              /* accessed, shared between the cores */
    if (how != MAP_RAM) a |= 3ull << 53;              /* no code here */
    if (how == MAP_RO)  a |= 2ull << 6;
    if (how == MAP_FB)  a |= 2ull << 2;
    if (how == MAP_IO)  a |= 1ull << 2;
    return a;
}

static uint64_t *new_table(uint64_t *slot)
{
    if (!(*slot & 1)) {
        if (mmu_ntab == sizeof mmu_tab / sizeof mmu_tab[0]) panic(99, 0, 0, 0);
        *slot = (uint64_t)mmu_tab[mmu_ntab++] | 3;
    }
    return (uint64_t *)(*slot & 0xfffffff000ull);
}

/* Only what is used gets mapped: the CPU may read a mapped page at any time,
   and the firmware's own memory must not be. */
static void map(uint64_t pa, uint64_t size, unsigned how)
{
    for (uint64_t a = pa & ~(MB2 - 1); a < pa + size; a += MB2) {
        uint64_t *l2 = new_table(&mmu_l1[a >> 30]);
        uint64_t *e = &l2[(a >> 21) & 511];
        if (*e) continue;
#ifdef FIRMWARE_END
        if (a < FIRMWARE_END) {                       /* the first 2 MB in 4K pages */
            uint64_t *l3 = new_table(e);
            for (uint64_t p = a; p < a + MB2; p += 4096)
                if (p >= FIRMWARE_END) l3[(p >> 12) & 511] = p | attr(how) | 3;
            continue;
        }
#endif
        *e = a | attr(how) | 1;
    }
    dsb(); isb();
}

static void __attribute__((noinline)) high_half_code(volatile uint32_t *flag) { *flag = 0x600dc0deu; }

static void memory_start(void)
{
    static const uint8_t io[] = IO_GB_LIST;
    for (unsigned i = 0; i < sizeof io; i++)
        mmu_l1[io[i]] = (uint64_t)io[i] << 30 | attr(MAP_IO) | 1;
    map((uint64_t)_start, (uint64_t)(_end - _start), MAP_RAM);
    mmu_enable();
    mmu_on = 1;

    /* the Emu68 kernels run in the upper half: the same memory, 0xffffff80... */
    static volatile uint32_t flag;
    const uint64_t up = 0xffffff8000000000ull;
    void (*code)(volatile uint32_t *) = (void (*)(volatile uint32_t *))(up | (uint64_t)high_half_code);
    code((volatile uint32_t *)(up | (uint64_t)&flag));
    say("%s MMU and caches on, upper half usable, SCTLR %lx\n", verdict(flag == 0x600dc0deu), sysreg(SCTLR_EL1));
}

/* ---- device tree (big endian, as we are) ------------------------------------- */

static int same(const char *a, const char *b, int n) { while (n && *a == *b) { if (!*a) return 1; a++; b++; n--; } return n == 0; }

static void device_tree(uint64_t dtb)
{
    if (!dtb || dtb & 3) { say("%s No device tree (%lx)\n", verdict(0), dtb); return; }
    map(dtb, 4096, MAP_RO);
    const uint32_t *h = (const uint32_t *)dtb;
    if (h[0] != 0xd00dfeedu || h[1] > 2 * MB2) { say("%s Device tree at %lx: %08x\n", verdict(0), dtb, h[0]); return; }
    map(dtb, h[1], MAP_RO);
    const uint32_t *p = (const uint32_t *)(dtb + h[2]), *end = (const uint32_t *)(dtb + h[1]);
    const char *names = (const char *)(dtb + h[3]), *model = "?";
    int depth = 0, in_mem = 0;
    uint64_t total = 0, top = 0;
    while (p < end && *p != 9) {
        uint32_t t = *p++;
        if (t == 1) {
            const char *n = (const char *)p;
            unsigned l = 0;
            while (n[l]) l++;
            p += l / 4 + 1;
            depth++;
            if (depth == 2) in_mem = same(n, "memory", 6);
        } else if (t == 2) { depth--; }
        else if (t == 3) {
            uint32_t len = *p++;
            const char *n = names + *p++;
            if (depth == 1 && same(n, "model", 6)) model = (const char *)p;
            if (depth == 2 && in_mem && same(n, "reg", 4))   /* two cells each on both boards */
                for (uint32_t i = 0; i + 3 < len / 4; i += 4) {
                    uint64_t a = (uint64_t)p[i] << 32 | p[i + 1], s = (uint64_t)p[i + 2] << 32 | p[i + 3];
                    total += s;
                    if (a + s > top) top = a + s;
                }
            p += (len + 3) / 4;
        }
    }
    say("     Board: %s\n", model);
    say("%s Memory for the ARM: %lu MB, up to %lx, device tree at %lx\n", verdict(total >= 256ull << 20), total >> 20, top, dtb);
}

/* ---- firmware mailbox, frame buffer ------------------------------------------ */

#ifndef PI500_QEMU
static uint32_t mbuf[64] __attribute__((aligned(64)));
static uint32_t bus_alias;

static void cache_op(int invalidate)
{
    for (uint64_t a = (uint64_t)mbuf; a < (uint64_t)mbuf + sizeof mbuf; a += 64)
        if (invalidate) __asm__ volatile("dc ivac, %0" :: "r"(a)); else __asm__ volatile("dc civac, %0" :: "r"(a));
    dsb();
}
static int mbox_once(void)
{
    uint32_t msg = (uint32_t)(uint64_t)mbuf | bus_alias | 8;
    uint64_t t = ticks(), n = usec(1000000);
    cache_op(0);
    while (rd32(MBOX_BASE + 0x38) & 0x80000000u) if (ticks() - t > n) return -1;
    wr32(MBOX_BASE + 0x20, msg);
    for (;;) {
        while (rd32(MBOX_BASE + 0x18) & 0x40000000u) if (ticks() - t > n) return -2;
        if (rd32(MBOX_BASE) == msg) break;
    }
    cache_op(1);
    return LE32(mbuf[1]) == 0x80000000u ? 0 : -3;
}
/* one property: the answer's words come back in v[] */
static int prop(uint32_t tag, uint32_t *v, unsigned words)
{
    mbuf[0] = LE32((6 + words) * 4); mbuf[1] = 0; mbuf[2] = LE32(tag); mbuf[3] = LE32(words * 4); mbuf[4] = 0;
    for (unsigned i = 0; i < words; i++) mbuf[5 + i] = LE32(v[i]);
    mbuf[5 + words] = 0;
    int rc = mbox_once();
    if (!rc && !(LE32(mbuf[4]) & 0x80000000u)) rc = -4;
    if (!rc) for (unsigned i = 0; i < words; i++) v[i] = LE32(mbuf[5 + i]);
    return rc;
}

static void firmware(void)
{
    uint32_t fw[1] = { 0 }, rev[1] = { 0 }, arm[2] = { 3, 0 }, temp[2] = { 0, 0 };
    int rc = prop(1, fw, 1);
    if (rc) { bus_alias = 0xc0000000u; rc = prop(1, fw, 1); }     /* as on older models */
    say("%s Mailbox: answer %d, firmware %08x, bus address +%x\n", verdict(rc == 0), rc, fw[0], bus_alias);
    if (rc) return;
    prop(0x10002, rev, 1);
    prop(0x30047, arm, 2);
    prop(0x30006, temp, 2);
    say("     Board revision %08x, ARM %u MHz, %u C\n", rev[0], arm[1] / 1000000u, temp[1] / 1000u);
}

static void screen_start(void)
{
    uint32_t dim[2] = { 0, 0 };
    int rc = prop(0x40003, dim, 2);
    uint32_t w = dim[0], h = dim[1];
    say("     Display size from the firmware: %ux%u (%d)\n", w, h, rc);
    if (w < 640 || w > 4096 || h < 400 || h > 2304) { w = 1280; h = 720; }
    static const uint32_t req[] = {
        0x48003, 8, 0, 0,   0x48004, 8, 0, 0,   0x48005, 4, 32,   0x48006, 4, 0,
        0x40001, 8, 4096, 0,   0x40008, 4, 0,
    };
    unsigned n = 2, at_phys = 0, at_virt = 0, at_depth = 0, at_buf = 0, at_pitch = 0;
    for (unsigned i = 0; i < sizeof req / 4; ) {
        uint32_t tag = req[i++], len = req[i++];
        mbuf[n++] = LE32(tag); mbuf[n++] = LE32(len); mbuf[n++] = 0;
        if (tag == 0x48003) at_phys = n;
        if (tag == 0x48004) at_virt = n;
        if (tag == 0x48005) at_depth = n;
        if (tag == 0x40001) at_buf = n;
        if (tag == 0x40008) at_pitch = n;
        for (unsigned k = 0; k < len / 4; k++) mbuf[n++] = LE32(req[i++]);
    }
    mbuf[at_phys] = mbuf[at_virt] = LE32(w); mbuf[at_phys + 1] = mbuf[at_virt + 1] = LE32(h);
    mbuf[n++] = 0;
    mbuf[0] = LE32(n * 4); mbuf[1] = 0;
    rc = mbox_once();
    fb_w = LE32(mbuf[at_virt]); fb_h = LE32(mbuf[at_virt + 1]);
    uint32_t depth = LE32(mbuf[at_depth]), size = LE32(mbuf[at_buf + 1]);
    fb = LE32(mbuf[at_buf]) & 0x3fffffffu;
    fb_pitch = LE32(mbuf[at_pitch]);
    int ok = !rc && fb && depth == 32 && fb_pitch >= fb_w * 4u && size >= fb_pitch * fb_h;
    say("%s Frame buffer %ux%u, %u bit, %u bytes a line, at %lx, %u KB (%d)\n", verdict(ok), fb_w, fb_h, depth, fb_pitch, fb, size / 1024u, rc);
    if (!ok) return;
    map(fb, size, MAP_FB);
    screen_ok = 1;
}
#else
static void firmware(void) { say("     Mailbox: not in QEMU\n"); }
static void screen_start(void)
{
    fb = QEMU_FB; fb_w = 1280; fb_h = 720; fb_pitch = fb_w * 4;
    map(fb, fb_pitch * fb_h, MAP_FB);
    screen_ok = 1;
}
#endif

/* Text on top; below it bars (white yellow cyan green magenta red blue black)
   and steps from black to white; a white line right at the picture's edge. */
static void test_picture(void)
{
    static const uint32_t bar[8] = { 0xffffffffu, 0xffffff00u, 0xff00ffffu, 0xff00ff00u, 0xffff00ffu, 0xffff0000u, 0xff0000ffu, 0xff000000u };
    if (!screen_ok) return;
    scale = fb_h / 540u ? fb_h / 540u : 1;
    uint32_t y = fb_h - fb_h / 6, h = fb_h / 10;
    text_rows = (y - 12 * scale) / (9 * scale);
    box(0, 0, fb_w, fb_h, 0xff000000u);
    for (uint32_t i = 0; i < 8; i++) box(i * fb_w / 8, y, fb_w / 8 + 1, h, bar[i]);
    for (uint32_t i = 0; i < 32; i++) box(i * fb_w / 32, y + h, fb_w / 32 + 1, fb_h - y - h, 0xff000000u | (i * 255 / 31) * 0x010101u);
    box(0, 0, fb_w, 1, 0xffffffffu); box(0, fb_h - 1, fb_w, 1, 0xffffffffu);
    box(0, 0, 1, fb_h, 0xffffffffu); box(fb_w - 1, 0, 1, fb_h, 0xffffffffu);
    dsb();
}

/* ---- serial line -------------------------------------------------------------- */

static void serial_start(void)
{
    uint32_t v = 0;
#ifndef PI500_QEMU
    int rc = probe32(RP1_ID_REG, &v);
    say("%s RP1 chip: %08x%s\n", verdict(!rc && v == RP1_ID), v, rc ? " (no answer)" : "");
    if (rc || v != RP1_ID) { say("     No serial line and no USB without the RP1\n"); return; }
#endif
    if (probe32(UART_BASE + 0x18, &v) || v == 0xffffffffu) { say("%s Serial line does not answer\n", verdict(0)); return; }
    uint32_t cr = rd32(UART_BASE + 0x30);
#ifdef PI500_QEMU
    wr32(UART_BASE + 0x30, cr = 0x301);
#endif
    serial_ok = (cr & 0x101u) == 0x101u;              /* switched on and may send */
    say("%s Serial line: control %x, baud divisor %u+%u/64\n", verdict(serial_ok), cr, rd32(UART_BASE + 0x24), rd32(UART_BASE + 0x28));
}

/* ---- cores ---------------------------------------------------------------------- */

static uint32_t started[CORES], finished[CORES], go, counter;

static void count_up(void) { for (unsigned i = 0; i < 100000; i++) __atomic_fetch_add(&counter, 1, __ATOMIC_RELAXED); }

void secondary_main(uint64_t n)
{
    uint64_t id = sysreg(MPIDR_EL1);
    unsigned core = (unsigned)(id >> MPIDR_CORE_SHIFT) & 3u;
    say("%s Core %u runs: MPIDR %lx, EL%u\n", verdict(core == n), core, id, (unsigned)(sysreg(CurrentEL) >> 2));
    __atomic_store_n(&started[n], 1, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&go, __ATOMIC_ACQUIRE)) __asm__ volatile("yield");
    count_up();
    __atomic_store_n(&finished[n], 1, __ATOMIC_RELEASE);
}

static int wait_for(uint32_t *flag)
{
    uint64_t t = ticks(), n = usec(2000000);
    while (!__atomic_load_n(flag, __ATOMIC_ACQUIRE)) if (ticks() - t > n) return 0;
    return 1;
}

static void cores_start(void)
{
    unsigned up = 1;
    uint32_t psci = (uint32_t)psci_call(0x84000000u, 0, 0, 0);
    say("     Core 0: MPIDR %lx, PSCI %u.%u\n", sysreg(MPIDR_EL1), psci >> 16, psci & 0xffffu);
    for (uint64_t n = 1; n < CORES; n++) {
        int64_t rc = psci_call(0xc4000003u, n << MPIDR_CORE_SHIFT, (uint64_t)secondary_start, n);
        if (rc || !wait_for(&started[n])) say("%s Core %u does not start (%ld)\n", verdict(0), (unsigned)n, rc);
        else up++;
    }
    __atomic_store_n(&go, 1, __ATOMIC_RELEASE);
    count_up();
    for (unsigned n = 1; n < CORES; n++) if (started[n]) wait_for(&finished[n]);
    uint32_t c = __atomic_load_n(&counter, __ATOMIC_ACQUIRE);
    say("%s %u cores counted together to %u\n", verdict(up == CORES && c == 100000u * CORES), up, c);
}

/* ---- what the next stages need ---------------------------------------------------- */

static void ask(const char *name, uint64_t a, uint32_t mask, uint32_t want)
{
    uint32_t v = 0;
    say("     %s at %lx: ", name, a);                  /* first: should it hang, we know where */
    int rc = probe32(a, &v);
    if (rc) say("no answer %s\n", verdict(0));
    else if (!mask) say("%08x\n", v);
    else say("%08x %s\n", v, verdict((v & mask) == want));
}

static void chips(void)
{
    ask("GIC interrupts ", GICD_BASE + 4, 0, 0);
#ifndef PI500_QEMU
    ask("Chip stepping  ", STEPPING_REG, 0, 0);
    uint32_t a = rd32(SYSTIMER_BASE + 4);
    delay_us(10000);
    a = rd32(SYSTIMER_BASE + 4) - a;
    say("%s System timer: 10 ms are %u us\n", verdict(a > 9900 && a < 10300), a);
    ask("HVS version    ", HVS_BASE, 0xff, 0x54);
    ask("SD card, capab.", SDHCI_BASE + 0x40, 0, 0);
    if (serial_ok) {                                  /* the RP1 answers */
        ask("USB 0, xHCI    ", XHCI0_BASE, 0, 0);
        ask("USB 0, ports   ", XHCI0_BASE + 4, 0, 0);
        ask("USB 0, DWC3    ", XHCI0_BASE + 0xc120, 0, 0);
        ask("USB 1, xHCI    ", XHCI1_BASE, 0, 0);
        ask("USB 1, ports   ", XHCI1_BASE + 4, 0, 0);
        ask("USB 1, DWC3    ", XHCI1_BASE + 0xc120, 0, 0);
    }

    /* pictures a second, from the HVS's frame counters (6 bit, stepping D0) */
    uint32_t last[3], sum[3] = { 0, 0, 0 }, st[3];
    for (unsigned i = 0; i < 3; i++) last[i] = st[i] = rd32(HVS_BASE + 0x118 + i * 0x40);
    uint64_t t = ticks(), n = usec(4000000);
    while (ticks() - t < n) {
        for (unsigned i = 0; i < 3; i++) {
            uint32_t v = rd32(HVS_BASE + 0x118 + i * 0x40);
            sum[i] += ((v >> 16) - (last[i] >> 16)) & 63u;
            last[i] = v;
        }
        delay_us(1000);
    }
    for (unsigned i = 0; i < 3; i++)
        if (sum[i]) say("     HVS channel %u: %u.%02u pictures a second, status %08x\n", i, sum[i] / 4u, sum[i] % 4u * 25u, st[i]);
    if (!(sum[0] | sum[1] | sum[2])) say("     HVS: no frame counter runs, status %08x %08x %08x\n", st[0], st[1], st[2]);
#endif
    uint64_t isr = sysreg(ISR_EL1);
    say("%s No late bus error (ISR %lx)\n", verdict(!(isr & 0x100)), isr);
}

/* ---- start -------------------------------------------------------------------------- */

void kmain(uint64_t dtb, uint64_t el)
{
    say("Pi4000 for the Raspberry Pi 500 - %s\n\n", VERSION);

    static const volatile uint32_t word = 0x11223344u;
    const volatile uint8_t *b = (const volatile uint8_t *)&word;
    uint64_t mm = sysreg(ID_AA64MMFR0_EL1);
    say("%s Big endian at EL%u, BigEnd field %u, started at EL%u\n", verdict(b[0] == 0x11 && b[3] == 0x44 && word == 0x11223344u),
        (unsigned)(sysreg(CurrentEL) >> 2), (unsigned)(mm >> 8) & 15u, (unsigned)el);
    say("     Loaded at %lx, CPU %lx, MMFR0 %lx, timer %u kHz\n", (uint64_t)_start, sysreg(MIDR_EL1), mm, (unsigned)(sysreg(CNTFRQ_EL0) / 1000u));

    memory_start();
    firmware();
    screen_start();
    test_picture();
    say("%s", "");                                    /* the lines so far onto the screen */
    device_tree(dtb);
    serial_start();
    cores_start();
    chips();

    if (failures) say("\nFINISHED with %u FAIL\n", failures);
    else          say("\nFINISHED - everything OK\n");
    say("You can switch off now.\n");
    for (;;) { led(1); delay_us(500000); led(0); delay_us(500000); }
}
