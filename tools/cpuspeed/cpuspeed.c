/* CPUSpeed - Pi4000's CPU speed from the Shell (v1.52, issue #26).
 *
 *   CPUSpeed              the speed in use
 *   CPUSpeed A1200        set one (LIST shows them all)
 *   CPUSpeed RESTORE      back to the speed before the first change
 *
 * The same speeds as F11 -> System -> CPU speed, in the same order: the
 * table below must match cpu_speeds[] in machine/arm/bm_cfg.c (build.sh
 * checks it). The speed holds until power-off or a change in the menu; it
 * is saved on the card only with the menu's "Save".
 * Talks to the kernel through bmhd.device, unit BMHD_CTL_UNIT.
 *
 * Made for WHDLoad:  ExecuteStartup="CPUSpeed A1200"  ExecuteCleanup="CPUSpeed RESTORE"
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include "../../machine/arm/bm_hd.h"

typedef uint32_t ULONG;
typedef int32_t LONG;
typedef void *APTR;

ULONG lib_call(APTR base, LONG lvo, ULONG d0, ULONG d1, ULONG d2, ULONG d3, APTR a0, APTR a1);

static const struct { const char *key, *alias, *name; } speeds[] = {
    { "full",   "JIT",   "Full (JIT)" },
    { "060-75", "",      "68060 75 MHz" },
    { "060-50", "",      "68060 50 MHz" },
    { "040-40", "",      "68040 40 MHz" },
    { "040-25", "A4000", "68040 25 MHz A4000" },
    { "030-50", "",      "68030 50 MHz" },
    { "030-25", "A3000", "68030 25 MHz A3000" },
    { "020-14", "A1200", "68020 14 MHz A1200" },
    { "000-14", "",      "68000 14 MHz" },
    { "000-7",  "A500",  "68000 7 MHz A500" },
};
#define NSPEED ((int)(sizeof speeds / sizeof speeds[0]))

static const char version[] __attribute__((used)) = "$VER: CPUSpeed 1.52 (22.12.2026) Pi4000";

static APTR sysb, dosb;
static ULONG out;

static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void put(const char *s) { if (dosb && out) lib_call(dosb, -48, 0, out, (ULONG)s, (ULONG)slen(s), 0, 0); }
static char up(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }
static int ieq(const char *a, const char *b)
{
    if (!*b) return 0;
    while (*a && *b) if (up(*a++) != up(*b++)) return 0;
    return !*a && !*b;
}

static void usage(void)
{
    put("Usage: CPUSpeed [<speed>|RESTORE|LIST]\n"
        "  no argument: show the CPU speed in use\n"
        "  <speed>:     set it, e.g. A1200, A500, 030-50, FULL (see LIST)\n"
        "  RESTORE:     back to the speed before the first change\n"
        "Until power-off; F11 -> System -> CPU speed shows it as well.\n");
}

static void show(ULONG cur)
{
    int i = (int)(cur & 0xffffu);
    put("CPU speed: ");
    put(i < NSPEED ? speeds[i].name : "?");
    if (cur & BMHD_CPU_SAVED) put("  (RESTORE goes back)");
    put("\n");
}

LONG cmain(const char *arg, ULONG len)
{
    __asm__ volatile("move.l 4.w,%0" : "=a"(sysb));                      /* SysBase */
    dosb = (APTR)lib_call(sysb, -552, 36, 0, 0, 0, 0, (APTR)"dos.library");   /* OpenLibrary */
    if (!dosb) return 20;
    out = lib_call(dosb, -60, 0, 0, 0, 0, 0, 0);                              /* Output */

    char w[24]; int n = 0;                                    /* the first word */
    ULONG i = 0;
    while (i < len && (arg[i] == ' ' || arg[i] == '\t')) i++;
    if (i < len && arg[i] == '"') i++;
    while (i < len && arg[i] != ' ' && arg[i] != '\t' && arg[i] != '\n' && arg[i] != '"' && n < 23) w[n++] = arg[i++];
    w[n] = 0;

    LONG rc = 0;
    ULONG req = 0;
    if (!n) req = 0;
    else if (ieq(w, "?") || ieq(w, "HELP")) { usage(); goto done; }
    else if (ieq(w, "LIST")) {
        put("Speeds (name, or the short one):\n");
        for (int k = 0; k < NSPEED; k++) {
            put("  "); put(speeds[k].key);
            if (*speeds[k].alias) { put(" / "); put(speeds[k].alias); }
            put("  - "); put(speeds[k].name); put("\n");
        }
        goto done;
    }
    else if (ieq(w, "RESTORE")) req = BMHD_CPU_RESTORE;
    else {
        int k = 0;
        for (; k < NSPEED; k++) if (ieq(w, speeds[k].key) || ieq(w, speeds[k].alias)) break;
        if (k == NSPEED && (ieq(w, "MAX") || ieq(w, "FULLSPEED"))) k = 0;
        if (k == NSPEED) { put("CPUSpeed: unknown speed \""); put(w); put("\"\n"); usage(); rc = 10; goto done; }
        req = (ULONG)k + 1;
    }

    APTR port = (APTR)lib_call(sysb, -666, 0, 0, 0, 0, 0, 0);                    /* CreateMsgPort */
    APTR io = port ? (APTR)lib_call(sysb, -654, 48, 0, 0, 0, port, 0) : 0;      /* CreateIORequest */
    if (!io) { put("CPUSpeed: no memory\n"); rc = 20; goto free; }
    if (lib_call(sysb, -444, BMHD_CTL_UNIT, 0, 0, 0, (APTR)"bmhd.device", io)) {   /* OpenDevice */
        put("CPUSpeed: this is not Pi4000 (v1.52 or newer)\n");
        rc = 20;
        goto free;
    }
    {
        volatile uint8_t *r = io;
        *(volatile uint16_t *)(r + 28) = BMHD_CMD_CPUSPEED;     /* io_Command */
        r[30] = 0;                                              /* io_Flags */
        *(volatile ULONG *)(r + 36) = req;                      /* io_Length */
        LONG e = (int8_t)lib_call(sysb, -456, 0, 0, 0, 0, 0, io);   /* DoIO */
        ULONG cur = *(volatile ULONG *)(r + 32);                /* io_Actual */
        if (e) { put("CPUSpeed: Pi4000 did not answer\n"); rc = 20; }
        else {
            if (req == BMHD_CPU_RESTORE && !(cur & BMHD_CPU_SAVED)) { /* nothing kept: fine */ }
            show(cur);
        }
        lib_call(sysb, -450, 0, 0, 0, 0, 0, io);                /* CloseDevice */
    }
free:
    if (io) lib_call(sysb, -660, 0, 0, 0, 0, io, 0);            /* DeleteIORequest */
    if (port) lib_call(sysb, -672, 0, 0, 0, 0, port, 0);        /* DeleteMsgPort */
done:
    lib_call(sysb, -414, 0, 0, 0, 0, 0, dosb);                  /* CloseLibrary */
    return rc;
}
