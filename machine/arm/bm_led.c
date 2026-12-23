/* bm_led.c — Pi4000 v1.54: LEDs on the Pi's GPIO pins, for a case with its
 * own lights (issue #30). Three, each set in amiga/dat/bm-amiga.ini by its
 * GPIO number, power defaults to auto on Pi 400:
 *
 *   led_power=23   on while the Amiga runs; dimmed when the audio filter is
 *                  off (CIA-A PRA bit 1, /LED) as on the real machine;
 *                  led_power_dim=off keeps it bright
 *   led_disk=24    the Amiga's drives: hard disks (HDF and folder), CD - like
 *                  the drive LED on the front of an A3000 / A4000
 *   led_wlan=25    on while the Pi's WLAN is connected, out for a moment at
 *                  traffic (like Linux's netdev trigger with link, rx, tx)
 *   led_active_low=on   for LEDs wired from 3.3 V to the pin
 *
 * Pi 400 power or disk on GPIO 42. Header pins 2-27, not 14/15 (the serial port). Pi 3, 4, 400; on the
 * Pi 500 the pins are behind the RP1 chip - not yet there. Core 2, every
 * round of its loop (start.c).
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdint.h>

extern void kprintf(const char *fmt, ...);

volatile int bm_led_pin[3] = { -1, -1, -1 };    /* power, disk, WLAN (bm_cfg.c) */
volatile int bm_led_active_low;
volatile int bm_led_power_dim = 1;

/* what the lights show, from the rest of Pi4000 */
extern void frf_vcia_peek(uint32_t out[9]);      /* vectors.c: CIA-A's PRA in out[8] - bit 1 /LED, low = lit */
extern volatile uint64_t bm_hd_last_req;         /* bm_hd.c: the Amiga's last drive request */
extern int bm_osd_off_state(void);               /* bm_cfg.c: 2 = safe to switch off */
extern int bm_wlan_state(void);
extern void bm_wlan_stats(uint32_t *rx, uint32_t *tx, uint32_t *errs);

int bm_led_pin_ok(int p) { return p >= 2 && p <= 27 && p != 14 && p != 15; }

/* -2 selects automatic power, -1 disables a channel. */
void bm_led_configure(uint32_t rev, int power, int disk, int wlan)
{
    int pi400 = (rev & (1u << 23)) && ((rev >> 4) & 0xffu) == 0x13u;
    if (power == -2) power = pi400 && disk != 42 ? 42 : -1;
    int pins[] = { power, disk, wlan };
    static const char *const names[] = { "power", "drives", "WLAN" };
    for (int i = 0; i < 3; i++) {
        int p = pins[i];
        if (p >= 0 && !bm_led_pin_ok(p) && !(pi400 && i < 2 && p == 42)) {
            kprintf("[LED] %s: GPIO %d unavailable - left off\n", names[i], p);
            p = -1;
        }
        for (int j = 0; j < i; j++) {
            if (p >= 0 && bm_led_pin[j] == p) {
                kprintf("[LED] %s: GPIO %d already used - left off\n", names[i], p);
                p = -1;
            }
        }
        bm_led_pin[i] = p;
    }
}

#ifndef AGA_PI5
#ifdef BM_LED_HOST_TEST
extern void gw(uint32_t off, uint32_t v);
#else
#define GPIO_BASE 0xf2200000ul                   /* Emu68's mapping of 0x7e200000 */
static inline uint32_t sw32(uint32_t v)
{
#ifdef __AARCH64EB__
    v = __builtin_bswap32(v);
#endif
    return v;
}
static inline uint32_t gr(uint32_t off) { return sw32(*(volatile uint32_t *)(GPIO_BASE + off)); }
static inline void gw(uint32_t off, uint32_t v) { *(volatile uint32_t *)(GPIO_BASE + off) = sw32(v); __asm__ volatile("dsb sy" ::: "memory"); }

static void pin_out(int p)                       /* function select: output */
{
    uint32_t off = (uint32_t)(p / 10) * 4, s = (uint32_t)(p % 10) * 3;
    uint32_t f = gr(off);
    f &= ~(7u << s);
    f |= 1u << s;
    gw(off, f);
}
#endif
static int active_low(int p) { return p != 42 && bm_led_active_low; }

static void pin_set(int p, int on)
{
    if (active_low(p)) on = !on;
    gw((on ? 0x1c : 0x28) + 4u * (p / 32), 1u << (p % 32));
}
#ifdef BM_LED_HOST_TEST
void test_pin_set(int p, int on) { pin_set(p, on); }
#endif
#endif

#ifndef BM_LED_HOST_TEST
static inline uint64_t now_ticks(void) { uint64_t t; __asm__ volatile("mrs %0, cntvct_el0" : "=r"(t)); return t; }
static inline uint64_t freq(void) { uint64_t f; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(f)); return f; }
#endif

/* the decisions, without hardware - also for tools/tests/led_test.c */
int bm_led_power_level(int running, int filter_lit, int dim, uint64_t t, uint64_t f)
{
    if (!running) return 0;
    if (filter_lit || !dim) return 1;
    return (t % (f / 250)) < (f / 250) / 4;      /* dimmed: a quarter of every 4 ms */
}
int bm_led_disk_level(uint64_t last_req, uint64_t t, uint64_t f)
{
    return last_req && t - last_req < f / 16;   /* 60 ms after each request */
}
/* WLAN: on with the link; out for 40 ms when frames moved in the last 80 */
int bm_led_wlan_level(int connected, uint32_t frames, uint64_t t, uint64_t f)
{
    static uint32_t seen; static uint64_t at, dark_until;
    if (!connected) { seen = frames; return 0; }
    if (t - at >= f / 12) {
        at = t;
        if (frames != seen) { seen = frames; dark_until = t + f / 25; }
    }
    return t >= dark_until;
}

#ifndef BM_LED_HOST_TEST
void bm_led_service(void)
{
#ifdef AGA_PI5
    static int said;
    if (!said && (bm_led_pin[0] >= 0 || bm_led_pin[1] >= 0 || bm_led_pin[2] >= 0)) {
        said = 1;
        kprintf("[LED] the GPIO LEDs are not there on the Pi 500 yet\n");
    }
#else
    static int ready, last[3] = { -1, -1, -1 };
    static uint64_t next;
    uint64_t t = now_ticks(), f = freq();
    if (t < next) return;
    next = t + f / 4000;                         /* a look every 250 us */
    if (!ready) {
        ready = 1;
        static const char *const nm[3] = { "power", "drives", "WLAN" };
        for (int i = 0; i < 3; i++) {
            int p = bm_led_pin[i];
            if (p < 0) continue;
            pin_out(p);
            kprintf("[LED] %s on GPIO %d%s\n", nm[i], p, active_low(p) ? " (active low)" : "");
        }
    }
    static uint64_t cia_at; static int lit = 1;
    if (bm_led_pin[0] >= 0 && t - cia_at > f / 50) {   /* the filter: a look every 20 ms */
        uint32_t ci[9] = { 0 };
        cia_at = t;
        frf_vcia_peek(ci);
        lit = !(ci[8] & 2u);
    }
    int lv[3];
    lv[0] = bm_led_power_level(bm_osd_off_state() != 2, lit, bm_led_power_dim, t, f);
    lv[1] = bm_led_disk_level(bm_hd_last_req, t, f);
    uint32_t rx = 0, tx = 0;
    int con = bm_wlan_state() == 4;              /* BM_WLAN_CONNECTED */
    if (con && bm_led_pin[2] >= 0) bm_wlan_stats(&rx, &tx, 0);
    lv[2] = bm_led_wlan_level(con, rx + tx, t, f);
    for (int i = 0; i < 3; i++) {
        int p = bm_led_pin[i];
        if (p < 0 || lv[i] == last[i]) continue;
        last[i] = lv[i];
        pin_set(p, lv[i]);
    }
#endif
}
#endif
