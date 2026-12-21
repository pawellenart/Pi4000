#!/bin/sh
# Pi4000: the A4000 clock against the Kickstart's battclock.resource (rtc_bench.c).
#   tools/tests/rtc/run.sh <A4000 Kickstart 3.1 40.68, 512 KB>
# The addresses are those of 3.1 (40.68, A4000); other ROMs need their own.
set -e
here=$(cd "$(dirname "$0")" && pwd)
top=$here/../../..
rom=${1:?A4000 Kickstart ROM}
w=${TMPDIR:-/tmp}/pi4000-rtc; m=${TMPDIR:-/tmp}/pi4000-m68k
rm -rf "$w"; mkdir -p "$w" "$m"
[ -d "$m/musashi" ] || git clone -q --depth 1 https://github.com/kstenerud/Musashi "$m/musashi"
if [ ! -f "$m/musashi/m68kops.c" ]; then (cd "$m/musashi" && gcc -o m68kmake m68kmake.c && ./m68kmake . m68k_in.c >/dev/null); fi
printf '#include <stdio.h>\n#define kprintf printf\n' > "$w/support.h"
cat > "$w/stubs.c" <<'C'
#include <stdint.h>
#include <time.h>
#include "bm_fat.h"
int bm_sys_dir(void) { return 0; } int bm_dat_dir(void) { return 0; } int bm_osd_sd_ok(void) { return 0; }
int bm_fat_find(const char *p, bm_file_t *o) { (void)p; (void)o; return -1; }
int bm_fat_read(const bm_file_t *f, void *b, uint32_t m) { (void)f; (void)b; (void)m; return -1; }
int bm_fat_create(const char *d, const char *n, int i, bm_file_t *o) { (void)d; (void)n; (void)i; (void)o; return -1; }
int bm_fat_rewrite(bm_file_t *f, const void *d, uint32_t l) { (void)f; (void)d; (void)l; return -1; }
uint64_t host_tick(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000u + t.tv_nsec / 1000; }
C
sed -e 's/static uint64_t tick(void) {.*/uint64_t host_tick(void); static uint64_t tick(void) { return host_tick(); }/' \
    -e 's/static uint64_t hz(void) .*/static uint64_t hz(void) { return 1000000u; }/' "$top/machine/arm/bm_rtc.c" > "$w/bm_rtc_host.c"
M=$m/musashi
gcc -O1 -w -DM68K_ILLG_HAS_CALLBACK=M68K_OPT_ON -I"$M" -I"$w" -I"$top/machine/arm" -o "$w/rtc_bench" \
    "$here/rtc_bench.c" "$w/bm_rtc_host.c" "$w/stubs.c" "$M/m68kcpu.c" "$M/m68kops.c" "$M/m68kdasm.c" "$M/softfloat/softfloat.c" -lm
"$w/rtc_bench" "$rom" fc5110 fc5592 fc52a0 fc52fc
