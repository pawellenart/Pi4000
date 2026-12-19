/* pi500_start.h - the Pi 500's part of the first instructions in start.c,
 * as assembler text. Proven by the start-up test (machine/pi500/start.S).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef PI500_START_H
#define PI500_START_H
#include "pi500.h"

/* as a Pi 4, with 40 bit physical addresses */
#define TCR_INIT "0x2b5193519"

#ifdef PI500_QEMU
#define PI500_CORE_AT "0"
#else
#define PI500_CORE_AT "8"
#endif

/* The kernel has been reached: the LED blinks slowly, three times. Half a
   second each; changes x10-x14. Before it the LED shows what the bootloader
   left. */
#if PI500_BOOT_TEXT && !defined(PI500_QEMU)
#define PI500_SIGN \
"       movz    x11, #0x7c00        \n" /* GPIO of the LED: PI500_P_GPIO + 0xc00 */ \
"       movk    x11, #0x7d51, lsl #16 \n" \
"       movk    x11, #0x10, lsl #32 \n" \
"       ldr     w12, [x11, #8]      \n" \
"       bic     w12, w12, #(1 << 9) \n" \
"       str     w12, [x11, #8]      \n" \
"       mrs     x13, CNTFRQ_EL0     \n" \
"       lsr     x13, x13, #1        \n" \
"       mov     x14, #7             \n" \
"5:     ldr     w12, [x11, #4]      \n" \
"       orr     w12, w12, #(1 << 9) \n" \
"       tbz     x14, #0, 6f         \n" \
"       bic     w12, w12, #(1 << 9) \n" /* odd: off, the last one too */ \
"6:     str     w12, [x11, #4]      \n" \
"       isb                         \n" \
"       mrs     x10, CNTPCT_EL0     \n" \
"7:     isb                         \n" \
"       mrs     x12, CNTPCT_EL0     \n" \
"       sub     x12, x12, x10       \n" \
"       cmp     x12, x13            \n" \
"       b.lo    7b                  \n" \
"       subs    x14, x14, #1        \n" \
"       b.ne    5b                  \n"
#else
#define PI500_SIGN
#endif

/* The kernel works in the 2 MB pages around its own start, with the stack in
   front of it. The firmware may load it at 0x80000, where the page belongs to
   the firmware in part: always move it to 64 MB + 0x80000 first. Code that
   runs in little endian at EL2, MMU and caches off: x0 is the device tree. */
#define PI500_RELOCATE \
"2:     mov     x1, #0x04000000     \n" \
"       add     x1, x1, #0x80, lsl #12 \n" \
"       adr     x2, _boot           \n" \
"       cmp     x1, x2              \n" \
"       b.eq    4f                  \n" \
PI500_SIGN \
"       mov     x4, x0              \n" /* the device tree, 2 MB: boot() reads it past the caches */ \
"       add     x5, x4, #0x200, lsl #12 \n" \
"1:     dc      civac, x4           \n" \
"       add     x4, x4, #64         \n" \
"       cmp     x4, x5              \n" \
"       b.lo    1b                  \n" \
/* The device tree may lie where the kernel goes: take it out of the way */ \
"       mov     x4, #" xstr(PI500_TREE) "\n" \
"       add     x5, x4, #0x101, lsl #12 \n" \
"1:     dc      civac, x4           \n" \
"       add     x4, x4, #64         \n" \
"       cmp     x4, x5              \n" \
"       b.lo    1b                  \n" \
"       dsb     sy                  \n" \
"       mov     x4, x0              \n" \
"       mov     x5, #" xstr(PI500_TREE) "\n" \
"       add     x8, x5, #0x100, lsl #12 \n" \
"1:     ldp     x6, x7, [x4], #16   \n" \
"       stp     x6, x7, [x5], #16   \n" \
"       cmp     x5, x8              \n" \
"       b.lo    1b                  \n" \
"       str     x0, [x8]            \n" \
"       mov     x0, #" xstr(PI500_TREE) "\n" \
"       mov     x4, #0x00100000     \n" /* the second MB: PI500_TABLES, PI500_MBOX_PHYS */ \
"       mov     x5, #0x00200000     \n" \
"1:     dc      civac, x4           \n" \
"       add     x4, x4, #64         \n" \
"       cmp     x4, x5              \n" \
"       b.lo    1b                  \n" \
"       adrp    x3, __mmu_start     \n" /* end of what is in the file */ \
"       mov     x4, x2              \n" /* what the firmware left in the caches */ \
"1:     dc      civac, x4           \n" \
"       add     x4, x4, #64         \n" \
"       cmp     x4, x3              \n" \
"       b.lo    1b                  \n" \
"       and     x4, x1, #~0x1fffff  \n" /* and at the new place */ \
"       mov     x5, #" xstr(KERNEL_SYS_PAGES << 21) "\n" \
"       add     x5, x4, x5          \n" \
"1:     dc      civac, x4           \n" \
"       add     x4, x4, #64         \n" \
"       cmp     x4, x5              \n" \
"       b.lo    1b                  \n" \
"       dsb     sy                  \n" \
"       mov     x4, x2              \n" \
"       mov     x5, x1              \n" \
"1:     ldp     x6, x7, [x4], #16   \n" \
"       stp     x6, x7, [x5], #16   \n" \
"       cmp     x4, x3              \n" \
"       b.lo    1b                  \n" \
"       dsb     sy                  \n" \
"       ic      iallu               \n" \
"       dsb     sy                  \n" \
"       isb                         \n" \
"       br      x1                  \n" \
"4:                                 \n"

/* The rest of EL2, which a Pi 4's firmware leaves usable. Cores 1 to 3 get the
   number a Pi 4 gives them (VMPIDR_EL2 is what EL1 reads as MPIDR_EL1): the
   Cortex-A76 has it one field higher, and the kernel looks at the lowest. */
#define PI500_EL2 \
"       isb                         \n" /* big endian must be on before the next constant is read */ \
"       adrp    x10, pi500_el2_vectors \n" \
"       add     x10, x10, :lo12:pi500_el2_vectors \n" \
"       msr     VBAR_EL2, x10       \n" \
"       mrs     x10, MDCR_EL2       \n" /* event counters: all for EL1, no traps */ \
"       and     x10, x10, #0x1f     \n" \
"       orr     x10, x10, #0x80     \n" \
"       msr     MDCR_EL2, x10       \n" \
"       msr     CNTVOFF_EL2, xzr    \n" \
"       mrs     x10, MIDR_EL1       \n" \
"       msr     VPIDR_EL2, x10      \n" \
"       mrs     x10, MPIDR_EL1      \n" \
"       ubfx    x10, x10, #" PI500_CORE_AT ", #2 \n" \
"       orr     x10, x10, #0x80000000 \n" \
"       msr     VMPIDR_EL2, x10     \n" \
"       mov     x10, #0x33ff        \n" /* no traps for FP/SIMD */ \
"       msr     CPTR_EL2, x10       \n" \
"       msr     HSTR_EL2, xzr       \n" \
"       msr     VTTBR_EL2, xzr      \n" \
/* Caches on (C and I) as well: they work from the moment the MMU does. boot()
   sets them without an ISB, so they may still be off at its first lock, and
   the Cortex-A76 cannot do LDAXR/STXR on memory that is not cached. */ \
"       mov     x10, #0x1804        \n" /* C, I, reserved ones; EE and E0E: big endian */ \
"       movk    x10, #0x33d0, lsl #16 \n" \
"       msr     SCTLR_EL1, x10      \n" \
"       isb                         \n" \
"       tlbi    vmalle1             \n" /* nothing left from before */ \
"       ic      iallu               \n" \
"       dsb     nsh                 \n" \
"       isb                         \n"

/* 0x10_40000000-0x10_7fffffff, where the devices are, at its place in the map
   of all memory (0xffffff9000000000 + address): pi500_fail() needs the LED
   before there is any other map. x16 is mmu_kernel_L1. */
#define PI500_MAP_IO \
"       mov     x18, #" xstr(MMU_ISHARE|MMU_ACCESS|MMU_ATTR_DEVICE|MMU_PAGE) "\n" \
"       movk    x18, #0x4000, lsl #16 \n" \
"       movk    x18, #0x10, lsl #32 \n" \
"       str     x18, [x16, #(64 + 65) * 8] \n"

/* The first gigabyte in that map, without 0-0x80000: the firmware's memory. The
   processor may read ahead from everything that is mapped. Made here, before
   the MMU is on: splitting a block in use is not allowed. The two tables are
   not in the kernel, because the kernel moves. x16 is mmu_kernel_L1. */
#define PI500_PROTECT \
"       mov     x11, #" xstr(PI500_TABLES) "\n" \
"       add     x12, x11, #0x1000   \n" \
"       mov     x13, #" xstr(MMU_ISHARE|MMU_ACCESS|MMU_ATTR_CACHED|MMU_PAGE) "\n" \
"       mov     x14, x13            \n" \
"       mov     x15, #512           \n" \
"1:     str     x14, [x11], #8      \n" /* 2 MB blocks */ \
"       add     x14, x14, #0x200, lsl #12 \n" \
"       subs    x15, x15, #1        \n" \
"       b.ne    1b                  \n" \
"       mov     x11, #" xstr(PI500_TABLES) "\n" \
"       orr     x14, x12, #3        \n" \
"       str     x14, [x11]          \n" \
"       orr     x14, x11, #3        \n" \
"       str     x14, [x16, #64 * 8] \n" \
"       mov     x15, #128           \n" \
"1:     str     xzr, [x12], #8      \n" \
"       subs    x15, x15, #1        \n" \
"       b.ne    1b                  \n" \
"       orr     x13, x13, #3        \n" /* 4 KB pages */ \
"       add     x13, x13, #0x80, lsl #12 \n" \
"       mov     x15, #512 - 128     \n" \
"1:     str     x13, [x12], #8      \n" \
"       add     x13, x13, #1, lsl #12 \n" \
"       subs    x15, x15, #1        \n" \
"       b.ne    1b                  \n"

/* Right before the MMU goes on: the tables are written, and faults are shown */
#define PI500_MMU_READY \
"       dsb     sy                  \n" \
"       ldr     x10, =pi500_vectors \n" \
"       msr     VBAR_EL1, x10       \n"
#endif
