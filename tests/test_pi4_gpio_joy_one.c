#include <assert.h>
#include <stdint.h>

/* v1.57: gpiojoy=1 - only stick 1 (port 2): stick 2's pins and port 1 stay
   untouched, an LED on a stick-2 pin stays on. */
#define BM_GPIO_JOY_HOST_TEST
static uint64_t clock_ticks;
static uint64_t ticks(void) { return clock_ticks; }
static uint64_t timer_hz(void) { return 54000000; }
static uint32_t regs[64], levels = UINT32_MAX;
static uint32_t rd32le(uintptr_t addr)
{
    if (addr == 0xf2200034u) return levels;
    return regs[(addr - 0xf2200000u) / 4];
}
static void gpio_write(uintptr_t addr, uint32_t value) { regs[(addr - 0xf2200000u) / 4] = value; }
static unsigned calls[2];
static uint16_t joy[2];
static void aga_virtual_joy_set(int port, uint16_t data, int fire)
{
    (void)fire; ++calls[port]; joy[port] = data;
}
volatile int bm_gpio_joy_mode;
volatile int bm_led_pin[3] = { 5, -1, 17 };
#include "bm_gpio_joy.c"

int main(void)
{
    for (unsigned i = 0; i < 64; ++i) regs[i] = UINT32_MAX;
    bm_gpio_joy_req = 1;
    bm_gpio_joy_service();
    assert(bm_gpio_joy_mode == 1);
    assert(bm_led_pin[0] == 5 && bm_led_pin[2] == -1);   /* 5 is stick 2's: free */
    const unsigned two[] = {5, 6, 12, 13, 19};
    for (unsigned i = 0; i < 5; ++i)                     /* stick 2's pins untouched */
        assert(((regs[two[i] / 10] >> (3 * (two[i] % 10))) & 7) == 7);
    levels = ~((1u << 5) | (1u << 17));                  /* stick 2 up, stick 1 up */
    clock_ticks += 54000;
    bm_gpio_joy_service();
    assert(calls[1] == 1 && joy[1] == 0x100 && calls[0] == 0);
    return 0;
}
