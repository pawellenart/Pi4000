#include <assert.h>
#include <pthread.h>
#include "bm_port1.h"
#include "frf_potgor_model.h"

static void check_buttons(struct bm_port1 *p, unsigned expected)
{
    unsigned b = bm_p1_buttons(bm_p1_read(p));
    assert(b == expected);
    uint16_t pot = frf_potgor_model(0, b, 0);
    assert(!!(pot & 0x400) == !(expected & 2));
    assert(!!(pot & 0x100) == !(expected & 4));
}

static void transitions(void)
{
    struct bm_port1 p = {0};
    bm_p1_mouse(&p, 60, -8, 7, 100);
    uint32_t first = bm_p1_read(&p);
    assert((uint16_t)first == 0xf83c && !(first & BM_P1_STICK));
    check_buttons(&p, 7);
    bm_p1_joystick(&p, 0, 0); /* late neutral GPIO init */
    assert(bm_p1_read(&p) == first);
    bm_p1_joystick(&p, 0x301, 0);
    check_buttons(&p, 0);
    uint32_t held = bm_p1_read(&p);
    assert((held & 0x303) == 0x301 && (held & BM_P1_STICK));
    bm_p1_mouse(&p, 100, -90, 0, 100);
    bm_p1_mouse(&p, 1, 1, 7, 100);
    assert(bm_p1_read(&p) == held);
    bm_p1_joystick(&p, 0, 1); /* Fire alone retains priority */
    bm_p1_mouse(&p, -7, 8, 0, 100);
    check_buttons(&p, 1);
    bm_p1_mouse(&p, 0, 0, 7, 100);
    bm_p1_joystick(&p, 0, 0);
    uint32_t idle = bm_p1_read(&p);
    assert((idle & BM_P1_STICK) && (uint16_t)idle == 0xf83c);
    check_buttons(&p, 0);
    bm_p1_mouse(&p, 0, 0, 7, 100); /* held */
    bm_p1_mouse(&p, 0, 0, 6, 100); /* release only */
    assert(bm_p1_read(&p) == idle);
    bm_p1_mouse(&p, 1, 0, 6, 100);
    assert((uint16_t)bm_p1_read(&p) == 0xf83d);
    check_buttons(&p, 0); /* no resurrection on motion */
    bm_p1_mouse(&p, 0, 0, 0, 100);
    for (unsigned b = 1; b <= 4; b <<= 1) {
        bm_p1_joystick(&p, 0, 1);
        bm_p1_joystick(&p, 0, 0);
        bm_p1_mouse(&p, 0, 0, 0, 100);
        assert(bm_p1_read(&p) & BM_P1_STICK);
        bm_p1_mouse(&p, 0, 0, b, 100);
        assert(!(bm_p1_read(&p) & BM_P1_STICK));
        check_buttons(&p, b);
        bm_p1_mouse(&p, 0, 0, 0, 100);
        check_buttons(&p, 0);
    }
    bm_p1_mouse(&p, 1, 0, 0, 50);
    bm_p1_joystick(&p, 1, 0);
    bm_p1_joystick(&p, 0, 0);
    uint16_t base = bm_p1_read(&p);
    bm_p1_mouse(&p, 1, 0, 0, 50); /* raw activity even below one count */
    assert(!(bm_p1_read(&p) & BM_P1_STICK) && (uint16_t)bm_p1_read(&p) == base);
    bm_p1_mouse(&p, 1, 0, 0, 50);
    assert((uint16_t)bm_p1_read(&p) == base + 1);
}

static void counters(void)
{
    for (unsigned x = 0; x < 256; ++x) {
        struct bm_port1 p = {0};
        bm_p1_mouse(&p, x, 255-x, 0, 100);
        for (unsigned bits = 0; bits < 16; ++bits) {
            unsigned joy = (bits & 3) | ((bits >> 2) << 8);
            bm_p1_joystick(&p, joy, 1);
            assert((bm_p1_read(&p) & 0x303) == joy);
        }
        bm_p1_joystick(&p, 0, 0);
        uint16_t neutral = bm_p1_read(&p);
        assert(!(neutral & 0x303));
        assert(((neutral - x + 2u) & 255) <= 4);
        assert((((neutral >> 8) - (255-x) + 2u) & 255) <= 4);
        bm_p1_mouse(&p, -1, 1, 0, 100);
        assert((uint8_t)bm_p1_read(&p) == (uint8_t)(neutral - 1));
        assert((uint8_t)(bm_p1_read(&p) >> 8) == (uint8_t)((neutral >> 8) + 1));
    }
}

static struct bm_port1 shared;
static pthread_barrier_t start;
static void *mouse_thread(void *arg)
{
    (void)arg;
    pthread_barrier_wait(&start);
    for (unsigned n = 0; n < 200000; ++n)
        bm_p1_mouse(&shared, 5, -3, n & 7, 100);
    return 0;
}
int main(void)
{
    transitions();
    counters();
    pthread_t thread;
    assert(!pthread_barrier_init(&start, 0, 2));
    assert(!pthread_create(&thread, 0, mouse_thread, 0));
    pthread_barrier_wait(&start);
    for (unsigned n = 0; n < 100000; ++n) {
        bm_p1_joystick(&shared, 0x201, n & 1);
        uint32_t state = bm_p1_read(&shared);
        assert((state & (BM_P1_STICK | 0x303)) == (BM_P1_STICK | 0x201));
        assert(bm_p1_buttons(state) == (n & 1));
        bm_p1_joystick(&shared, 0, 0);
    }
    assert(!pthread_join(thread, 0));
    pthread_barrier_destroy(&start);
    return 0;
}
