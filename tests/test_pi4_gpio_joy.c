#include <assert.h>
#include <stdint.h>

/* Exercise the production init, deadline, sampling and publication paths. */
#define BM_GPIO_JOY_HOST_TEST
static uint64_t clock_ticks;
static uint64_t ticks(void) { return clock_ticks; }
static uint64_t timer_hz(void) { return 54000000; }
static uint32_t regs[64], levels, reads, writes;
static uint32_t rd32le(uintptr_t addr)
{
    if (addr == 0xf2200034u) { ++reads; return levels; }
    assert(addr >= 0xf2200000u && addr < 0xf2200100u && !(addr & 3));
    return regs[(addr - 0xf2200000u) / 4];
}
static void gpio_write(uintptr_t addr, uint32_t value)
{
    assert(addr >= 0xf2200000u && addr < 0xf2200100u && !(addr & 3));
    regs[(addr - 0xf2200000u) / 4] = value;
    ++writes;
}
static unsigned calls[2], fire_state[2];
static uint16_t joy[2];
static void aga_virtual_joy_set(int port, uint16_t data, int fire)
{
    assert(port == 0 || port == 1);
    ++calls[port];
    joy[port] = data;
    fire_state[port] = fire;
}
volatile int bm_gpio_joy_mode;
volatile int bm_led_pin[3] = { -1, -1, -1 };
#include "bm_gpio_joy.c"

/* v1.57: off (the default) touches no pin and publishes nothing */
static void off_test(void)
{
    bm_gpio_joy_req = 0;
    for (unsigned i = 0; i < 64; ++i) regs[i] = UINT32_MAX;
    clock_ticks = 0;
    for (int k = 0; k < 5; ++k) { clock_ticks += 54000; bm_gpio_joy_service(); }
    assert(!writes && !reads && !calls[0] && !calls[1] && !bm_gpio_joy_mode);
    nsticks = -1;                                  /* back to "not looked at" */
    clock_ticks = 0;
}

int main(void)
{
    /* Independent BCM numbering and truth table, index bits U,D,L,R. */
    const unsigned pins[] = {17,18,27,22,23, 5,6,12,13,19};
    const uint16_t expected[] = {
        0x000, 0x100, 0x001, 0x101, 0x300, 0x200, 0x301, 0x201,
        0x003, 0x103, 0x002, 0x102, 0x303, 0x203, 0x302, 0x202
    };
    uint32_t mask = 0;
    for (unsigned i = 0; i < 10; ++i) mask |= 1u << pins[i];
    off_test();
    /* an LED on a joystick pin is left off, others stay */
    bm_led_pin[0] = 23; bm_led_pin[1] = 9; bm_led_pin[2] = 5;
    bm_gpio_joy_req = 2;
    for (unsigned i = 0; i < 64; ++i) regs[i] = UINT32_MAX;
    bm_gpio_joy_init();
    assert(writes == 5 && reads == 0 && bm_gpio_joy_mode == 2);
    assert(bm_led_pin[0] == -1 && bm_led_pin[1] == 9 && bm_led_pin[2] == -1);
    for (unsigned pin = 0; pin < 32; ++pin) {
        int selected = !!(mask & (1u << pin));
        if (pin < 30)
            assert(((regs[pin/10] >> (3*(pin%10))) & 7) == (selected ? 0u : 7u));
        assert(((regs[0xe4/4 + pin/16] >> (2*(pin%16))) & 3) == (selected ? 1u : 3u));
    }
    bm_gpio_joy_init();
    assert(writes == 5);
    clock_ticks = 53999;
    bm_gpio_joy_service();
    assert(!reads && !calls[0] && !calls[1]);

    unsigned previous[2] = {32,32}, samples = 0;
    clock_ticks = 0;
    for (unsigned state = 0; state < 1024; ++state) {
        for (int other = 0; other < 2; ++other) {
            levels = other ? UINT32_MAX : mask;
            for (unsigned i = 0; i < 10; ++i)
                if (state & (1u << i)) levels &= ~(1u << pins[i]);
            unsigned before[] = {calls[0], calls[1]};
            clock_ticks += 54000;
            bm_gpio_joy_service();
            bm_gpio_joy_service(); /* same deadline must not sample twice */
            ++samples;
            assert(reads == samples && writes == 5);
            for (int port = 0; port < 2; ++port) {
                unsigned value = port == 1 ? state & 31u : state >> 5;
                assert(joy[port] == expected[value & 15]);
                assert(fire_state[port] == (value >> 4));
                assert(calls[port] == before[port] + (previous[port] != value));
                previous[port] = value;
            }
        }
    }
    /* Release only stick 2 after a stall. Stick 1 must remain held. */
    levels |= (1u<<5) | (1u<<6) | (1u<<12) | (1u<<13) | (1u<<19);
    unsigned held = calls[1];
    clock_ticks += 10 * 54000;
    bm_gpio_joy_service();
    bm_gpio_joy_service();
    assert(reads == samples + 1 && calls[1] == held);
    assert(!joy[0] && !fire_state[0] && joy[1] == 0x202 && fire_state[1]);
    return 0;
}
