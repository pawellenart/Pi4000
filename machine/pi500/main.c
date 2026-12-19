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

#define VERSION "stage 1, test 6"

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

#ifndef PI500_QEMU
static uint64_t rp1_base = RP1_LINUX_BASE;
#endif

/* ---- text: kept in memory, shown on whatever works already ------------------- */

static char     log_text[12000];
static uint32_t log_len, log_serial, log_screen;
static int      serial_ok, screen_ok, mmu_on;
static uint32_t code_serial = 2;          /* for the LED, 1 = works */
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
static uint32_t fb_w, fb_h, fb_pitch, fb_bytes, scale, text_rows, cur_x, cur_y;
/* why there is no picture, for the LED: one number for each way to get one */
static uint32_t code_mbox = 1, code_tree = 1, code_hvs = 1;

static void px(uint32_t x, uint32_t y, uint32_t argb)
{
    if (x >= fb_w || y >= fb_h) return;
    uint64_t a = fb + (uint64_t)y * fb_pitch + x * fb_bytes;
    if (fb_bytes == 4) *(volatile uint32_t *)a = LE32(argb);
    else *(volatile uint16_t *)a = __builtin_bswap16((uint16_t)((argb >> 8 & 0xf800u) | (argb >> 5 & 0x07e0u) | (argb >> 3 & 0x001fu)));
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
    wr32(GPIO_AON_BASE + 4, on ? v | (1u << LED_BIT) : v & ~(1u << LED_BIT));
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
        if (*e && how == MAP_FB && !(*e & 2)) {       /* shares 2 MB with the device tree */
            *e = 0;
            dsb(); __asm__ volatile("tlbi vmalle1is"); dsb(); isb();
        }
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

/* The picture the firmware has set up for the system it starts, a node
   "framebuffer" (simple-framebuffer) below /chosen */
static struct { uint64_t base, size; uint32_t seen, w, h, pitch; char format[12]; } tree_fb;

static void device_tree(uint64_t dtb)
{
    if (!dtb || dtb & 3) { say("%s No device tree (%lx)\n", verdict(0), dtb); return; }
    map(dtb, 4096, MAP_RO);
    const uint32_t *h = (const uint32_t *)dtb;
    if (h[0] != 0xd00dfeedu || h[1] > 2 * MB2) { say("%s Device tree at %lx: %08x\n", verdict(0), dtb, h[0]); return; }
    map(dtb, h[1], MAP_RO);
    const uint32_t *p = (const uint32_t *)(dtb + h[2]), *end = (const uint32_t *)(dtb + h[1]);
    const char *names = (const char *)(dtb + h[3]), *model = "?";
    int depth = 0, in_mem = 0, in_chosen = 0, in_fb = 0;
    uint64_t total = 0, top = 0;
    while (p < end && *p != 9) {
        uint32_t t = *p++;
        if (t == 1) {
            const char *n = (const char *)p;
            unsigned l = 0;
            while (n[l]) l++;
            p += l / 4 + 1;
            depth++;
            if (depth == 2) { in_mem = same(n, "memory", 6); in_chosen = same(n, "chosen", 7); in_fb = 0; }
            if (depth == 3) in_fb = in_chosen && same(n, "framebuffer", 11);
            if (in_fb) tree_fb.seen = 1;
        } else if (t == 2) { if (depth == 3) in_fb = 0; depth--; }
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
            if (in_fb && depth == 3) {
                if (same(n, "reg", 4)) {               /* address and size, one or two cells each */
                    if (len == 8)       { tree_fb.base = p[0]; tree_fb.size = p[1]; }
                    else if (len >= 12) { tree_fb.base = (uint64_t)p[0] << 32 | p[1]; tree_fb.size = len == 12 ? p[2] : (uint64_t)p[2] << 32 | p[3]; }
                }
                if (len == 4 && same(n, "width", 6))  tree_fb.w = *p;
                if (len == 4 && same(n, "height", 7)) tree_fb.h = *p;
                if (len == 4 && same(n, "stride", 7)) tree_fb.pitch = *p;
                if (same(n, "format", 7))
                    for (uint32_t i = 0; i < len && i < sizeof tree_fb.format - 1; i++) tree_fb.format[i] = ((const char *)p)[i];
            }
            p += (len + 3) / 4;
        }
    }
    say("     Board: %s\n", model);
    say("%s Memory for the ARM: %lu MB, up to %lx, device tree at %lx\n", verdict(total >= 256ull << 20), total >> 20, top, dtb);
}

/* ---- the picture's memory ----------------------------------------------------- */

static int screen_use(uint64_t base, uint32_t w, uint32_t h, uint32_t pitch, uint32_t bytes)
{
    if (!base || base & 1 || w < 320 || h < 200 || w > 8192 || h > 4320 || pitch < w * bytes || pitch > 65536) return 0;
    if (base + (uint64_t)pitch * h > 64ull << 30) return 0;
#ifdef FIRMWARE_END
    if (base < FIRMWARE_END || (base < (uint64_t)_end && base + (uint64_t)pitch * h > (uint64_t)_start)) return 0;
#endif
    fb = base; fb_w = w; fb_h = h; fb_pitch = pitch; fb_bytes = bytes;
    map(fb, (uint64_t)pitch * h, MAP_FB);
    return 1;
}

/* First way: the device tree names it */
static int screen_from_tree(void)
{
    if (!tree_fb.seen) { say("     No frame buffer in the device tree\n"); return 0; }
    uint32_t bytes = same(tree_fb.format, "r5g6b5", 7) ? 2 : same(tree_fb.format + 1, "8r8g8b8", 8) ? 4 : 0;
    say("     Device tree: frame buffer at %lx, %lu KB, %ux%u, %u bytes a line, %s\n", tree_fb.base, tree_fb.size >> 10,
        tree_fb.w, tree_fb.h, tree_fb.pitch, tree_fb.format);
    if (bytes && screen_use(tree_fb.base, tree_fb.w, tree_fb.h, tree_fb.pitch, bytes)) return 1;
    code_tree = 2;
    return 0;
}

/* ---- firmware mailbox ---------------------------------------------------------- */

#ifndef PI500_QEMU
static uint32_t mbuf[64] __attribute__((aligned(64)));
static uint32_t bus_alias, mbox_code;      /* mbox_code: the answer as it came */

static void cache_op(int invalidate)
{
    for (uint64_t a = (uint64_t)mbuf; a < (uint64_t)mbuf + sizeof mbuf; a += 64)
        if (invalidate) __asm__ volatile("dc ivac, %0" :: "r"(a)); else __asm__ volatile("dc civac, %0" :: "r"(a));
    dsb();
}
static int mbox_once(void)
{
    uint32_t msg = (uint32_t)(uint64_t)mbuf | bus_alias | 8;
    uint64_t t = ticks(), n = usec(3000000);
    cache_op(0);
    while (!(rd32(MBOX_BASE + 0x18) & 0x40000000u)) {  /* a late answer to an earlier request */
        (void)rd32(MBOX_BASE);
        if (ticks() - t > n) return -1;
    }
    while (rd32(MBOX_BASE + 0x38) & 0x80000000u) if (ticks() - t > n) return -1;
    wr32(MBOX_BASE + 0x20, msg);
    for (;;) {
        while (rd32(MBOX_BASE + 0x18) & 0x40000000u) if (ticks() - t > n) return -2;
        if (rd32(MBOX_BASE) == msg) break;
        if (ticks() - t > n) return -2;
    }
    cache_op(1);
    /* 0x80000001, "partly failed", is usual on the Pi 5 family although the
       tags are answered: 1, and the caller looks at the values */
    uint32_t code = mbox_code = LE32(mbuf[1]);
    return code == 0x80000000u ? 0 : code == 0x80000001u ? 1 : -3;
}
/* one property: the answer's words come back in v[] */
static int prop(uint32_t tag, uint32_t *v, unsigned words)
{
    mbuf[0] = LE32((6 + words) * 4); mbuf[1] = 0; mbuf[2] = LE32(tag); mbuf[3] = LE32(words * 4); mbuf[4] = 0;
    for (unsigned i = 0; i < words; i++) mbuf[5 + i] = LE32(v[i]);
    mbuf[5 + words] = 0;
    int rc = mbox_once();
    if (rc >= 0 && !(LE32(mbuf[4]) & 0x80000000u)) rc = -4;
    if (rc >= 0) for (unsigned i = 0; i < words; i++) v[i] = LE32(mbuf[5 + i]);
    return rc;
}

static void firmware(void)
{
    uint32_t fw[1] = { 0 }, rev[1] = { 0 }, arm[2] = { 3, 0 }, temp[2] = { 0, 0 };
    int rc = prop(1, fw, 1);
    if (rc < 0) { bus_alias = 0xc0000000u; rc = prop(1, fw, 1); }     /* as on older models */
    say("%s Mailbox: answer %d, firmware %08x, bus address +%x\n", verdict(rc >= 0), rc, fw[0], bus_alias);
    if (rc < 0) return;
    code_mbox = 2;
    prop(0x10002, rev, 1);
    prop(0x30047, arm, 2);
    prop(0x30006, temp, 2);
    say("     Board revision %08x, ARM %u MHz, %u C\n", rev[0], arm[1] / 1000000u, temp[1] / 1000u);
}

/* One request for a frame buffer, the tags in the order Circle uses. The
   depth in the answer is not reliable (32 claimed, 16 given): the length of a
   line tells. */
static int screen_try(uint32_t w, uint32_t h, uint32_t depth)
{
    const uint32_t req[] = {
        0x48003, 8, w, h,   0x48004, 8, w, h,   0x48005, 4, depth,   0x48009, 8, 0, 0,
        0x40001, 8, 4096, 0,   0x40008, 4, 0,
    };
    enum { AT_VIRT = 10, AT_DEPTH = 15, AT_BUF = 24, AT_PITCH = 29 };   /* words in mbuf */
    unsigned n = 2;
    for (unsigned i = 0; i < sizeof req / 4; ) {
        uint32_t tag = req[i++], len = req[i++];
        mbuf[n++] = LE32(tag); mbuf[n++] = LE32(len); mbuf[n++] = 0;
        for (unsigned k = 0; k < len / 4; k++) mbuf[n++] = LE32(req[i++]);
    }
    mbuf[n++] = 0;
    mbuf[0] = LE32(n * 4); mbuf[1] = 0;
    mbox_code = 0;
    int rc = mbox_once();
    uint32_t vw = LE32(mbuf[AT_VIRT]), vh = LE32(mbuf[AT_VIRT + 1]), pitch = LE32(mbuf[AT_PITCH]);
    uint32_t addr = LE32(mbuf[AT_BUF]), size = LE32(mbuf[AT_BUF + 1]);
    say("     Asked %ux%u, %u bit: answer %d (%08x), %ux%u, %u bit, %u bytes a line, at %x, %u KB\n", w, h, depth, rc, mbox_code,
        vw, vh, LE32(mbuf[AT_DEPTH]), pitch, addr, size / 1024u);
    if (rc == -1 || rc == -2)        { code_mbox = 2; return 0; }     /* no answer in time */
    if (rc < 0)                      { code_mbox = 3; return 0; }     /* refused */
    if (addr == 0 || addr == 4096)   { code_mbox = 4; return 0; }     /* no address */
    if (addr >= 0xc0000000u) addr &= 0x3fffffffu;                     /* older models' bus address */
    if (screen_use(addr, vw, vh, pitch, vw && pitch >= vw * 4u ? 4 : 2)) return 1;
    code_mbox = 5;                                                    /* numbers that make no sense */
    return 0;
}

/* Third way: the display chip itself. Its list for the running picture tells
   where the memory is. Read only. Layout as vc4_plane.c (vc6_plane_mode_set)
   writes it, registers of stepping D0. */
static int screen_from_hvs(void)
{
    uint32_t v = 0;
    if (probe32(HVS_BASE, &v) || (v & 0xff) != 0x54) { say("     HVS: version %08x\n", v); return 0; }
    code_hvs = 2;                                     /* it answers */
    for (unsigned ch = 0; ch < 3; ch++) {
        uint64_t reg = HVS_BASE + 0x100 + ch * 0x40;
        uint32_t ctrl = rd32(reg), head = rd32(reg + 0x1c) & 0xfff, d[10];
        if (!(ctrl & 0x80000000u)) continue;
        code_hvs = 3;                                 /* an output runs, but no usable list */
        say("     HVS channel %u: control %08x, list at %u, next %u\n", ch, ctrl, head, rd32(reg + 0x10) & 0xfff);
        for (unsigned tries = 0; tries < 8 && head + 10 < 0x1000; tries++) {
            for (unsigned i = 0; i < 10; i++) d[i] = rd32(HVS_BASE + 0x4000 + (head + i) * 4ull);
            if (d[0] & 0x80000000u || !(d[0] & 0x40000000u)) break;   /* end, or not valid */
            say("     List: %08x %08x %08x %08x %08x %08x %08x %08x %08x\n", d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7], d[8]);
            unsigned k = d[0] & 1u << 15 ? 3 : 4;     /* scaled: one word more */
            uint32_t w = (d[k] & 0x1fff) + 1, h = (d[k] >> 16 & 0x1fff) + 1, f = d[0] & 31;
            uint64_t base = (uint64_t)(d[k + 2] & 0xff) << 32 | d[k + 3];
            if (!(d[0] >> 20 & 7) && (f == 4 || f == 7) && screen_use(base, w, h, d[k + 4] & 0x1ffff, f == 4 ? 2 : 4)) return 1;
            unsigned next = d[0] >> 24 & 63;
            if (!next) break;
            head += next;
        }
    }
    return 0;
}

static void screen_start(void)
{
    const char *screen_source = "none";
    if (screen_from_tree()) { screen_ok = 1; screen_source = "device tree"; }
    if (!screen_ok && code_mbox > 1) {
        uint32_t dim[2] = { 0, 0 };
        int rc = prop(0x40003, dim, 2);
        say("     Display size from the firmware: %ux%u (%d)\n", dim[0], dim[1], rc);
        static const uint16_t size[][2] = { { 1920, 1080 }, { 1280, 720 }, { 640, 480 } };   /* all it knows */
        for (unsigned i = 0; i < 3 && !screen_ok; i++) screen_ok = screen_try(size[i][0], size[i][1], 16);
        if (screen_ok) screen_source = "mailbox";
    }
    if (!screen_ok && screen_from_hvs()) { screen_ok = 1; screen_source = "display list"; }
    say("%s Frame buffer from: %s, at %lx, %ux%u, %u bit\n", verdict(screen_ok), screen_source, fb, fb_w, fb_h, fb_bytes * 8u);
}
#else
static void firmware(void) { say("     Mailbox: not in QEMU\n"); }
static void screen_start(void)
{
    if (screen_from_tree()) { screen_ok = 1; return; }
    fb = QEMU_FB; fb_w = 1280; fb_h = 720; fb_pitch = fb_w * 4; fb_bytes = 4;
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
    cur_x = cur_y = log_screen = 0;                   /* all lines from the first one */
    box(0, 0, fb_w, fb_h, 0xff000000u);
    for (uint32_t i = 0; i < 8; i++) box(i * fb_w / 8, y, fb_w / 8 + 1, h, bar[i]);
    for (uint32_t i = 0; i < 32; i++) box(i * fb_w / 32, y + h, fb_w / 32 + 1, fb_h - y - h, 0xff000000u | (i * 255 / 31) * 0x010101u);
    box(0, 0, fb_w, 1, 0xffffffffu); box(0, fb_h - 1, fb_w, 1, 0xffffffffu);
    box(0, 0, 1, fb_h, 0xffffffffu); box(fb_w - 1, 0, 1, fb_h, 0xffffffffu);
    dsb();
}

/* ---- the RP1 behind its PCIe port: why does it not answer? ----------------------- */

#ifndef PI500_QEMU
/* Where the CPU sees the RP1 depends on the bootloader: 0x1f00000000 in older
   ones and in Linux, 0x1c00000000 in newer ones (found on a Pi 500, bootloader
   of 2026-12-02). The windows of its PCIe port tell. Only reads. */
static int rp1_find(void)
{
    uint32_t v = 0;
    if (probe32(RP1_PCIE + 0x4068, &v) || (v & 0x30) != 0x30) return 0;      /* no link */
    for (unsigned w = 0; w < 4; w++) {
        uint32_t bl = rd32(RP1_PCIE + 0x4070 + w * 4);
        uint64_t cpu = (uint64_t)(rd32(RP1_PCIE + 0x4080 + w * 8) & 0xff) << 32 | (uint64_t)(bl & 0xfff0) << 16;
        uint64_t end = (uint64_t)(rd32(RP1_PCIE + 0x4084 + w * 8) & 0xff) << 32 | (bl & 0xfff00000u) | 0xfffffu;
        if (cpu < 1ull << 30 || end <= cpu || cpu >> 30 > 511) continue;     /* not in use */
        say("     PCIe window %u: %lx-%lx, to PCIe %08x%08x\n", w, cpu, end,
            rd32(RP1_PCIE + 0x4010 + w * 8), rd32(RP1_PCIE + 0x400c + w * 8));
        if (!mmu_l1[cpu >> 30]) { mmu_l1[cpu >> 30] = cpu >> 30 << 30 | attr(MAP_IO) | 1; dsb(); isb(); }
        for (uint64_t a = cpu; a < end && a < cpu + (64ull << 20); a += 4ull << 20)
            if (!probe32(a, &v) && v == RP1_ID) { rp1_base = a; return 1; }
    }
    return 0;
}

static void rp1_details(void)
{
    uint32_t v = 0, id = 0, plat = 0, bar[3] = { 0, 0, 0 };
    int a = probe32(RP1_ID_REG, &id), b = probe32(RP1_ID_REG + 4, &plat);
    say("     RP1 window: %08x (%d) %08x (%d)\n", id, a, plat, b);
    if (probe32(RP1_PCIE + 0x4068, &v)) { say("     RP1's PCIe port does not answer\n"); return; }
    say("     PCIe port: status %08x, link %s, control %08x\n", v, (v & 0x30) == 0x30 ? "up" : "DOWN", rd32(RP1_PCIE + 0x4064));
    say("     Window: to PCIe %08x%08x, base/limit %08x, high %02x/%02x\n", rd32(RP1_PCIE + 0x4010), rd32(RP1_PCIE + 0x400c),
        rd32(RP1_PCIE + 0x4070), rd32(RP1_PCIE + 0x4080), rd32(RP1_PCIE + 0x4084));
    if ((v & 0x30) != 0x30) return;                   /* no link: do not ask behind it */
    say("     Bus numbers %08x, memory behind it %08x\n", rd32(RP1_PCIE + 0x18), rd32(RP1_PCIE + 0x20));
    wr32(RP1_PCIE + 0x9000, 1u << 20);                /* settings of bus 1, device 0 */
    a = probe32(RP1_PCIE + 0x8000, &id);
    b = probe32(RP1_PCIE + 0x8004, &v);
    for (unsigned i = 0; i < 3; i++) (void)probe32(RP1_PCIE + 0x8010 + i * 4, &bar[i]);
    say("     Behind it: ID %08x (%d), command %08x (%d), BARs %08x %08x %08x\n", id, a, v, b, bar[0], bar[1], bar[2]);
}
#endif

/* ---- serial line -------------------------------------------------------------- */

static void serial_start(void)
{
    uint32_t v = 0;
#ifndef PI500_QEMU
    rp1_find();
    int rc = probe32(RP1_ID_REG, &v);
    say("%s RP1 chip at %lx: %08x%s\n", verdict(!rc && v == RP1_ID), RP1(0), v, rc ? " (no answer)" : "");
    if (!rc) code_serial = 3;                         /* something answers, not the RP1 */
    if (rc || v != RP1_ID) { say("     No serial line and no USB without the RP1\n"); rp1_details(); return; }
#endif
    if (probe32(UART_BASE + 0x18, &v) || v == 0xffffffffu) { say("%s Serial line does not answer\n", verdict(0)); return; }
    uint32_t cr = rd32(UART_BASE + 0x30);
    code_serial = 4;                                  /* the RP1 is there, its UART switched off */
#ifdef PI500_QEMU
    wr32(UART_BASE + 0x30, cr = 0x301);
#endif
    serial_ok = (cr & 0x101u) == 0x101u;              /* switched on and may send */
    if (serial_ok) code_serial = 1;
    say("%s Serial line: control %x, baud divisor %u+%u/64\n", verdict(serial_ok), cr, rd32(UART_BASE + 0x24), rd32(UART_BASE + 0x28));
}

/* ---- cores ---------------------------------------------------------------------- */

static uint32_t started[CORES], finished[CORES], go, counter, cores_up = 1;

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
    cores_up = up;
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
    device_tree(dtb);
    firmware();
    screen_start();
    test_picture();
    say("%s", "");                                    /* the lines so far onto the screen */
    serial_start();
    cores_start();
    chips();

    if (failures) say("\nFINISHED with %u FAIL\n", failures);
    else          say("\nFINISHED - everything OK\n");
    say("You can switch off now.\n");
    if (screen_ok) for (;;) { led(1); delay_us(500000); led(0); delay_us(500000); }

    /* No picture: the LED is on for three seconds, "here it starts", then five
       numbers as flashes with a pause behind each (docs/PI500.md) */
    const uint32_t report[5] = { code_tree, code_mbox, code_hvs, cores_up, code_serial == 1 && !serial_ok ? 5u : code_serial };
    for (;;) {
        led(1); delay_us(3000000); led(0); delay_us(2000000);
        for (unsigned i = 0; i < 5; i++) {
            for (uint32_t k = 0; k < report[i]; k++) { led(1); delay_us(300000); led(0); delay_us(300000); }
            delay_us(2000000);
        }
    }
}
