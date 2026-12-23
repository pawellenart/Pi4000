/* led_test.c — Pi4000 v1.54: what the GPIO LEDs show (bm_led.c), without
 * hardware. Run: ./run_led_test.sh
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <stdint.h>
int bm_led_pin_ok(int p);
int bm_led_power_level(int running, int filter_lit, int dim, uint64_t t, uint64_t f);
int bm_led_disk_level(uint64_t last_req, uint64_t t, uint64_t f);
int bm_led_wlan_level(int connected, uint32_t frames, uint64_t t, uint64_t f);
void kprintf(const char *fmt, ...) { (void)fmt; }
volatile uint64_t bm_hd_last_req;
int bm_osd_off_state(void) { return 0; }
int bm_wlan_state(void) { return 0; }
void bm_wlan_stats(uint32_t *a, uint32_t *b, uint32_t *c) { (void)a; (void)b; (void)c; }
void frf_vcia_peek(uint32_t o[9]) { (void)o; }

extern volatile int bm_led_pin[3], bm_led_active_low;
void bm_led_configure(uint32_t rev, int power, int disk, int wlan);
void test_pin_set(int p, int on);
static uint32_t reg, mask;
void gw(uint32_t off, uint32_t v) { reg = off; mask = v; }

static int bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok " : "!! ", what); bad += !ok; }

int main(void)
{
    const uint64_t f = 54000000;                 /* the Pi 4's timer */
    check(bm_led_pin_ok(23) && bm_led_pin_ok(2) && bm_led_pin_ok(27), "Pins 2, 23, 27 erlaubt");
    check(!bm_led_pin_ok(0) && !bm_led_pin_ok(1) && !bm_led_pin_ok(14) && !bm_led_pin_ok(15) && !bm_led_pin_ok(28) && !bm_led_pin_ok(34) && !bm_led_pin_ok(-1),
          "Pins 0, 1, 14, 15, 28, 34 gesperrt");
    const uint32_t pi400 = 0xc03130;
    bm_led_configure(pi400, -2, -1, -1);
    check(bm_led_pin[0] == 42, "Pi 400 auto");
    bm_led_configure(0x1c03131, 42, 42, 42);
    check(bm_led_pin[0] == 42 && bm_led_pin[1] == -1 && bm_led_pin[2] == -1,
          "Pi 400 revision flags, explicit power wins");
    bm_led_configure(pi400, -2, 42, 42);
    check(bm_led_pin[0] == -1 && bm_led_pin[1] == 42, "disk overrides auto");
    bm_led_configure(pi400, -1, 41, 42);
    check(bm_led_pin[0] == -1 && bm_led_pin[1] == -1 && bm_led_pin[2] == -1,
          "off, reserved GPIO, no native WLAN");
    bm_led_configure(pi400, 10, 10, 11);
    check(bm_led_pin[0] == 10 && bm_led_pin[1] == -1 && bm_led_pin[2] == 11,
          "external overrides auto, duplicate disabled");
    uint32_t others[] = { 0, 0x130, 0xa02082, 0xc03111, 0x902120, 0xd04190 };
    for (unsigned i = 0; i < sizeof others / sizeof others[0]; i++) {
        bm_led_configure(others[i], -2, 9, 11);
        check(bm_led_pin[0] == -1 && bm_led_pin[1] == 9 && bm_led_pin[2] == 11,
              "other board, no automatic power");
        bm_led_configure(others[i], 42, 42, -1);
        check(bm_led_pin[0] == -1 && bm_led_pin[1] == -1, "GPIO 42 blocked");
    }
    for (int low = 0; low <= 1; low++) {
        bm_led_active_low = low;
        for (int lit = 0; lit <= 1; lit++) {
            test_pin_set(42, lit);
            check(reg == (lit ? 0x20 : 0x2c) && mask == 1024, "native active high, bank 1");
            test_pin_set(10, lit);
            check(reg == ((lit ^ low) ? 0x1c : 0x28) && mask == 1024, "external polarity, bank 0");
        }
    }
    int on = 0, rises = 0, prev = 0;
    for (uint64_t t = 0; t < f; t += f / 4000) {
        int level = bm_led_power_level(1, 0, 1, t, f);
        on += level;
        rises += level && !prev;
        prev = level;
    }
    check(on == 1000 && rises == 250, "250 Hz, 25% duty at 4 kHz");
    check(bm_led_power_level(1, 1, 1, 123456, f) && bm_led_power_level(1, 0, 0, 123456, f), "Power hell: Filter an, oder Dimmen aus");
    check(!bm_led_power_level(0, 1, 1, 12345, f), "Power aus nach dem Ausschalten");
    uint64_t t0 = 1000 * f;
    check(!bm_led_disk_level(0, t0, f), "Laufwerk: ohne Zugriff aus");
    check(bm_led_disk_level(t0, t0 + f / 100, f) && !bm_led_disk_level(t0, t0 + f / 10, f), "Laufwerk: 10 ms nach Zugriff an, 100 ms danach aus");
    check(!bm_led_wlan_level(0, 0, t0, f), "WLAN: nicht verbunden = aus");
    check(bm_led_wlan_level(1, 0, t0, f), "WLAN: verbunden = an");
    int dark = 0, lit = 0;
    uint32_t fr = 0;
    for (uint64_t t = t0 + f / 10; t < t0 + f; t += f / 1000) {   /* a second with traffic */
        fr += 3;
        if (bm_led_wlan_level(1, fr, t, f)) lit++; else dark++;
    }
    check(dark > 100 && lit > 100, "WLAN: blinkt bei Verkehr");
    dark = 0;
    for (uint64_t t = t0 + 2 * f; t < t0 + 3 * f; t += f / 1000) if (!bm_led_wlan_level(1, fr, t, f)) dark++;
    check(dark < 50, "WLAN: ohne Verkehr ruhig an");
    printf("%s\n", bad ? "FAILED" : "PASS");
    return bad;
}
