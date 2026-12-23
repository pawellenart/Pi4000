#ifndef BM_GPIO_JOY_H
#define BM_GPIO_JOY_H
#include <stdint.h>

void bm_gpio_joy_init(void);
void bm_gpio_joy_service(void);

/* BCM numbers in Up, Down, Left, Right, Fire order. */
struct bm_joy_pins {
    uint8_t up, down, left, right, fire;
};

struct bm_joy_state {
    uint16_t joydat;
    int fire;
};

static inline struct bm_joy_state bm_gpio_decode(uint32_t levels, struct bm_joy_pins pins)
{
    uint32_t pressed = ~levels;
    unsigned u = (pressed >> pins.up) & 1u, d = (pressed >> pins.down) & 1u;
    unsigned l = (pressed >> pins.left) & 1u, r = (pressed >> pins.right) & 1u;
    /* Inverse of joy1_with_keys() in aga_glue.c. */
    return (struct bm_joy_state){
        (uint16_t)((l << 9) | ((l ^ u) << 8) | (r << 1) | (r ^ d)),
        (int)((pressed >> pins.fire) & 1u)
    };
}
#endif
