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

static int bad;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok " : "!! ", what); bad += !ok; }

int main(void)
{
    const uint64_t f = 54000000;                 /* the Pi 4's timer */
    check(bm_led_pin_ok(23) && bm_led_pin_ok(2) && bm_led_pin_ok(27), "Pins 2, 23, 27 erlaubt");
    check(!bm_led_pin_ok(0) && !bm_led_pin_ok(1) && !bm_led_pin_ok(14) && !bm_led_pin_ok(15) && !bm_led_pin_ok(28) && !bm_led_pin_ok(34) && !bm_led_pin_ok(-1),
          "Pins 0, 1, 14, 15, 28, 34 gesperrt");
    int on = 0, n = 0;
    for (uint64_t t = 0; t < f; t += f / 10000, n++) on += bm_led_power_level(1, 0, 1, t, f);
    check(on * 100 / n >= 20 && on * 100 / n <= 30, "Power gedimmt (Filter aus): etwa ein Viertel der Zeit an");
    check(bm_led_power_level(1, 1, 1, 12345, f) && bm_led_power_level(1, 0, 0, 12345, f), "Power hell: Filter an, oder Dimmen aus");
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
