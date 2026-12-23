/* Amiga port 1, shared by the USB mouse (core 1) and BMC64 stick 2 (core 2). */
#ifndef BM_PORT1_H
#define BM_PORT1_H
#include <stdint.h>

/* Zero-initialized = mouse, no buttons. One atomic word holds JOY0DAT,
   three buttons, owner and a generation to reject delayed mouse reports. */
enum {
    BM_P1_FIRE = 1u << 16,
    BM_P1_STICK = 1u << 19,
    BM_P1_GENERATION = 1u << 20
};
struct bm_port1 {
    uint32_t state;
    /* Only the USB producer accesses these fields. */
    unsigned raw_buttons;
    int rx, ry;
};

static inline uint32_t bm_p1_read(const struct bm_port1 *p)
{
    return __atomic_load_n(&p->state, __ATOMIC_ACQUIRE);
}

static inline unsigned bm_p1_buttons(uint32_t state)
{
    return (state >> 16) & 7u;
}

/* Encode the two direction bits near the last mouse count. Use offsets
   0,+1,+2,-1 about a fixed multiple of four, even across byte wrap. */
static inline uint8_t bm_p1_axis(unsigned old, unsigned direction)
{
    unsigned base = (old + 1u) & 0xfcu;
    unsigned bits = direction & 3u;
    return (uint8_t)(base + (bits == 3u ? -1 : (int)bits));
}

static inline void bm_p1_joystick(struct bm_port1 *p, uint16_t joy, int fire)
{
    uint32_t old = bm_p1_read(p);
    if (!joy && !fire && !(old & BM_P1_STICK)) return;
    uint32_t next = (old & ~(BM_P1_GENERATION - 1u)) + BM_P1_GENERATION;
    next |= BM_P1_STICK | (fire ? BM_P1_FIRE : 0u);
    next |= bm_p1_axis(old, joy);
    next |= (uint32_t)bm_p1_axis(old >> 8, joy >> 8) << 8;
    /* GPIO has priority. Drop any concurrent mouse change, including
       its buttons. A neutral release leaves the stick in possession. */
    __atomic_store_n(&p->state, next, __ATOMIC_RELEASE);
}

static inline int bm_p1_scale(int delta, int pct, int *remainder)
{
    int total = *remainder + delta * pct;
    *remainder = total % 100;
    return total / 100;
}

static inline void bm_p1_mouse(struct bm_port1 *p, int dx, int dy,
                               unsigned buttons, int pct)
{
    uint32_t old = bm_p1_read(p);
    buttons &= 7u;
    unsigned pressed = buttons & ~p->raw_buttons;
    p->raw_buttons = buttons;
    if (old & BM_P1_STICK) {
        p->rx = p->ry = 0;
        if (old & (0x0303u | BM_P1_FIRE)) return;
        if (!dx && !dy && !pressed) return;
    }
    /* Ignore buttons held across takeover until released and pressed again. */
    unsigned visible = (bm_p1_buttons(old) | pressed) & buttons;
    if (pct <= 0) pct = 100;
    uint8_t x = (uint8_t)((int)(old & 255u) + bm_p1_scale(dx, pct, &p->rx));
    uint8_t y = (uint8_t)((int)((old >> 8) & 255u) + bm_p1_scale(dy, pct, &p->ry));
    uint32_t next = (old & ~(BM_P1_GENERATION - 1u)) |
                    (visible << 16) | ((uint32_t)y << 8) | x;
    /* Never retry a report against a newer GPIO sample. */
    if (old != next)
        __atomic_compare_exchange_n(&p->state, &old, next, 0,
                                    __ATOMIC_RELEASE, __ATOMIC_RELAXED);
}
#endif
