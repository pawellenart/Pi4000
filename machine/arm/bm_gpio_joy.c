/* bm_gpio_joy.c - Pi4000 v1.57: one or two Atari/Commodore DB9 joysticks on
 * the GPIO pins of a Pi 4 / Pi 400, wired like BMC64's GPIO Config 1
 * (contributed by mcgurk, PR #33, docs/GPIO_ATARI.md).
 *
 * Off unless bm-amiga.ini says gpiojoy=1 (one stick: Amiga port 2) or
 * gpiojoy=2 (two sticks: port 2 and port 1, port 1 shared with the USB mouse,
 * bm_port1.h). Off, no pin is touched and nothing else changes. All state
 * belongs to core 2: one GPLEV0 read a millisecond, only changes published.
 */
#include "bm_gpio_joy.h"
#ifndef BM_GPIO_JOY_HOST_TEST
#include <support.h>
#include "aga_glue.h"

static uint64_t ticks(void)
{
    uint64_t t;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(t));
    return t;
}

static uint64_t timer_hz(void)
{
    uint64_t f;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(f));
    return f;
}

static void gpio_write(uintptr_t reg, uint32_t value)
{
    wr32le(reg, value);
    __asm__ volatile("dsb sy" ::: "memory");
}
#endif

/* Emu68 /soc device mapping, same GPIO base as bm_bt.c. */
#define GPIO_BASE_VA 0xf2200000ul
#define GPFSEL(n) (GPIO_BASE_VA + 4u * (n))
#define GPLEV0    (GPIO_BASE_VA + 0x34)
#define PULL(n)   (GPIO_BASE_VA + 0xe4 + 4u * (n))

/* BMC64 connector order. Amiga port index is 1 - connector index. */
static const struct bm_joy_pins sticks[2] = {
    {17, 18, 27, 22, 23},
    {5, 6, 12, 13, 19},
};

volatile int bm_gpio_joy_req;          /* bm-amiga.ini gpiojoy= (bm_cfg.c): 0, 1, 2 */
extern volatile int bm_gpio_joy_mode;  /* aga_glue.c: what is running, set here once */
extern volatile int bm_led_pin[3];     /* bm_led.c */

static int nsticks = -1;               /* -1: not looked at yet */
static uint64_t period, deadline;
static struct bm_joy_state last[2];

static void configure(uintptr_t reg, uint32_t mask, uint32_t bits)
{
    if (!mask) return;
    uint32_t old = rd32le(reg);
    uint32_t value = (old & ~mask) | bits;
    if (value != old) gpio_write(reg, value);
}

static int stick_pin(int n, int pin)
{
    for (int i = 0; i < n; ++i) {
        const struct bm_joy_pins p = sticks[i];
        if (pin == p.up || pin == p.down || pin == p.left || pin == p.right || pin == p.fire)
            return 1;
    }
    return 0;
}

void bm_gpio_joy_init(void)
{
    int n = bm_gpio_joy_req;
    if (n < 0 || n > 2) n = 0;
    nsticks = n;
    if (!n) return;
    /* An LED on a joystick pin would drive the line the switch pulls to
       ground: that LED stays off. Runs before bm_led_service sets its pins. */
    static const char *const nm[3] = { "power", "drives", "WLAN" };
    for (int i = 0; i < 3; ++i)
        if (bm_led_pin[i] >= 0 && stick_pin(n, bm_led_pin[i])) {
#ifndef BM_GPIO_JOY_HOST_TEST
            kprintf("[JOY] LED %s on GPIO %d is a joystick pin - LED left off\n", nm[i], bm_led_pin[i]);
#else
            (void)nm;
#endif
            bm_led_pin[i] = -1;
        }
    uint32_t funcs[3] = {0}, pulls[2] = {0};
    for (int i = 0; i < n; ++i) {
        struct bm_joy_pins p = sticks[i];
        const uint8_t pins[] = {p.up, p.down, p.left, p.right, p.fire};
        for (unsigned j = 0; j < sizeof pins; ++j) {
            unsigned pin = pins[j];
            funcs[pin / 10] |= 7u << (3 * (pin % 10));
            pulls[pin / 16] |= 1u << (2 * (pin % 16));
        }
        last[i].joydat = 0;
        last[i].fire = -1;  /* publish even if the first sample is neutral */
    }
    for (unsigned i = 0; i < 3; ++i) configure(GPFSEL(i), funcs[i], 0);
    /* BCM2711: 01 selects pull-up in each two-bit field. */
    for (unsigned i = 0; i < 2; ++i)
        configure(PULL(i), pulls[i] | (pulls[i] << 1), pulls[i]);
    period = timer_hz() / 1000;
    deadline = ticks() + period;
    __atomic_store_n(&bm_gpio_joy_mode, n, __ATOMIC_RELEASE);
#ifndef BM_GPIO_JOY_HOST_TEST
    kprintf("[JOY] %d GPIO joystick%s (BMC64 pins): stick 1 -> port 2%s\n",
            n, n == 2 ? "s" : "", n == 2 ? ", stick 2 -> port 1 with the mouse" : "");
#endif
}

void bm_gpio_joy_service(void)
{
    if (nsticks < 0) bm_gpio_joy_init();
    if (!nsticks) return;
    uint64_t now = ticks();
    if (now < deadline) return;
    deadline += period;
    if (now >= deadline) deadline = now + period;  /* skip missed polls after I/O */

    const uint32_t levels = rd32le(GPLEV0);
    for (int i = 0; i < nsticks; ++i) {
        struct bm_joy_state s = bm_gpio_decode(levels, sticks[i]);
        if (s.joydat == last[i].joydat && s.fire == last[i].fire) continue;
        aga_virtual_joy_set(1 - i, s.joydat, s.fire);
        last[i] = s;
    }
}
