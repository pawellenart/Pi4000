/* Pi4000: the A4000 clock (machine/arm/bm_rtc.c) against the Kickstart's own
   battclock.resource, run in Musashi: the chip test that tells an RP5C01
   from an MSM6242, reset, write, read. Needs an A4000 Kickstart (not in the
   repository): run.sh <rom> <detect> <reset> <read> <write> (addresses). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include "m68k.h"

#define MEMSZ  (16u << 20)
#define EXEC   0x10000u
#define UTIL   0x20000u
#define RES    0x30000u
#define STOPPC 0x40000u
static uint8_t *mem;
static uint16_t intena;
static int done, fails;
uint32_t bm_rtc_read(uint32_t addr, int size);
void bm_rtc_write(uint32_t addr, int size, uint32_t value);

static uint32_t rdm(uint32_t a, int n)
{
    a &= 0xffffff;
    if (a >= 0xdc0000 && a < 0xdd0000) { uint32_t v = bm_rtc_read(a, n); return n == 1 ? (v & 15) | 0xf0 : v; }
    if (a == 0xdff01c && n == 2) return intena;
    uint32_t v = 0;
    for (int i = 0; i < n; i++) v = v << 8 | mem[(a + i) & (MEMSZ - 1)];
    return v;
}
static void wrm(uint32_t a, uint32_t v, int n)
{
    a &= 0xffffff;
    if (a >= 0xdc0000 && a < 0xdd0000) { bm_rtc_write(a, n, v); return; }
    if (a == 0xdff09a && n == 2) { if (v & 0x8000) intena |= v & 0x7fff; else intena &= ~v; return; }
    if (a >= 0xf80000) return;
    for (int i = n - 1; i >= 0; i--, v >>= 8) mem[(a + i) & (MEMSZ - 1)] = (uint8_t)v;
}
unsigned m68k_read_memory_8(unsigned a) { return rdm(a, 1); }
unsigned m68k_read_memory_16(unsigned a) { return rdm(a, 2); }
unsigned m68k_read_memory_32(unsigned a) { return rdm(a, 4); }
unsigned m68k_read_disassembler_8(unsigned a) { return rdm(a, 1); }
unsigned m68k_read_disassembler_16(unsigned a) { return rdm(a, 2); }
unsigned m68k_read_disassembler_32(unsigned a) { return rdm(a, 4); }
void m68k_write_memory_8(unsigned a, unsigned v) { wrm(a, v, 1); }
void m68k_write_memory_16(unsigned a, unsigned v) { wrm(a, v, 2); }
void m68k_write_memory_32(unsigned a, unsigned v) { wrm(a, v, 4); }

/* utility.library: Amiga2Date, Date2Amiga, CheckDate */
static int leap(int y) { return (y % 4 == 0 && y % 100) || y % 400 == 0; }
static int mdays(int y, int m) { static const int d[12] = {31,28,31,30,31,30,31,31,30,31,30,31}; return m == 2 && leap(y) ? 29 : d[m - 1]; }
static uint32_t d2a(uint32_t a)
{
    int sec = rdm(a, 2), min = rdm(a + 2, 2), hour = rdm(a + 4, 2), mday = rdm(a + 6, 2), mon = rdm(a + 8, 2), year = rdm(a + 10, 2);
    uint32_t days = 0;
    for (int y = 1978; y < year; y++) days += leap(y) ? 366 : 365;
    for (int m = 1; m < mon; m++) days += mdays(year, m);
    days += mday - 1;
    return days * 86400u + hour * 3600u + min * 60u + sec;
}
static void a2d(uint32_t s, uint32_t a)
{
    uint32_t days = s / 86400, r = s % 86400;
    int y = 1978, m = 1;
    wrm(a + 12, days % 7, 2);
    while (days >= (uint32_t)(leap(y) ? 366 : 365)) { days -= leap(y) ? 366 : 365; y++; }
    while (days >= (uint32_t)mdays(y, m)) { days -= mdays(y, m); m++; }
    wrm(a, r % 60, 2); wrm(a + 2, r / 60 % 60, 2); wrm(a + 4, r / 3600, 2);
    wrm(a + 6, days + 1, 2); wrm(a + 8, m, 2); wrm(a + 10, y, 2);
}
static int check_date(uint32_t a)
{
    int sec = rdm(a, 2), min = rdm(a + 2, 2), hour = rdm(a + 4, 2), mday = rdm(a + 6, 2), mon = rdm(a + 8, 2), year = rdm(a + 10, 2);
    return sec < 60 && min < 60 && hour < 24 && mon >= 1 && mon <= 12 && year >= 1978 && mday >= 1 && mday <= mdays(year, mon);
}
static int illg(int op)
{
    (void)op;
    uint32_t pc = m68k_get_reg(0, M68K_REG_PC) - 2;   /* Musashi: already past the opcode */
    if (pc == STOPPC) { done = 1; m68k_end_timeslice(); return 1; }
    uint32_t a0 = m68k_get_reg(0, M68K_REG_A0), d0 = m68k_get_reg(0, M68K_REG_D0);
    if (pc == UTIL - 120) a2d(d0, a0);
    else if (pc == UTIL - 126) m68k_set_reg(M68K_REG_D0, d2a(a0));
    else if (pc == UTIL - 132) m68k_set_reg(M68K_REG_D0, check_date(a0) ? d2a(a0) : 0);
    return 1;
}
static uint32_t call(uint32_t pc, uint32_t a0, uint32_t a6, uint32_t d0)
{
    uint32_t sp = 0x8000;
    sp -= 4; wrm(sp, STOPPC, 4);
    m68k_set_reg(M68K_REG_A7, sp); m68k_set_reg(M68K_REG_SP, sp); m68k_set_reg(M68K_REG_PC, pc);
    m68k_set_reg(M68K_REG_A0, a0); m68k_set_reg(M68K_REG_A6, a6); m68k_set_reg(M68K_REG_D0, d0);
    done = 0;
    for (int k = 0; k < 200 && !done; k++) m68k_execute(100000);
    if (!done) { printf("!!  stuck at %06x\n", m68k_get_reg(0, M68K_REG_PC)); fails++; }
    return m68k_get_reg(0, M68K_REG_D0);
}
static void check(int ok, const char *w) { printf("%s %s\n", ok ? "ok " : "!! ", w); if (!ok) fails++; }

int main(int argc, char **argv)
{
    if (argc < 6) { fprintf(stderr, "rtc_bench rom detect reset read write\n"); return 2; }
    mem = calloc(1, MEMSZ);
    FILE *f = fopen(argv[1], "rb");
    if (!f || fread(mem + 0xf80000, 1, 0x80000, f) != 0x80000) { fprintf(stderr, "no 512 KB ROM\n"); return 2; }
    fclose(f);
    uint32_t detect = strtoul(argv[2], 0, 16), reset = strtoul(argv[3], 0, 16), rd = strtoul(argv[4], 0, 16), wr = strtoul(argv[5], 0, 16);
    wrm(4, EXEC, 4);
    for (uint32_t l = 6; l < 0x400; l += 6) { wrm(EXEC - l, 0x4afc, 2); wrm(EXEC - l + 2, 0x4e75, 2); wrm(UTIL - l, 0x4afc, 2); wrm(UTIL - l + 2, 0x4e75, 2); }
    wrm(STOPPC, 0x4afc, 2);
    wrm(RES + 0x24, EXEC, 4); wrm(RES + 0x28, UTIL, 4); wrm(RES + 0x2c, 0xdc0000, 4);
    intena = 0x602c;
    m68k_init(); m68k_set_cpu_type(M68K_CPU_TYPE_68040); m68k_set_illg_instr_callback(illg); m68k_pulse_reset();

    uint32_t t = call(detect, 0xdc0000, EXEC, 0);
    printf("    chip test: %u (2/4 = RP5C01, 1/3 = MSM6242, 0 = none)\n", t);
    check(t == 2 || t == 4, "Kickstart erkennt den RP5C01");
    call(reset, 0xdc0000, RES, 0);
    check(call(rd, 0, RES, 0) < 5, "ResetBattClock: 1.1.1978");
    uint32_t want = 1543000000u - 252460800u;              /* an Amiga time in 2018 */
    call(wr, 0, RES, want);
    uint32_t got = call(rd, 0, RES, 0);
    printf("    written %u, read %u\n", want, got);
    check(got >= want && got <= want + 2, "WriteBattClock, dann ReadBattClock: dieselbe Zeit");
    want = 1798000000u - 252460800u;                       /* 2026 */
    call(wr, 0, RES, want);
    got = call(rd, 0, RES, 0);
    check(got >= want && got <= want + 2, "... auch 2026 (Jahr 2000+)");
    t = call(detect, 0xdc0000, EXEC, 0);
    check(t == 2, "zweiter Start: RP5C01 im 24-Stunden-Modus, ohne Reset");
    printf("%s: %d Fehler\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
