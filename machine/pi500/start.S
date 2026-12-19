/* start.S - Pi4000 on the Raspberry Pi 500: the first instructions, the way
 * down to EL1 in big endian, the MMU switch and the exception vectors.
 *
 * Position independent: runs at any 4K aligned address. No "ldr x, =value":
 * until a core is big endian it would read the constant the wrong way round.
 *
 * SPDX-License-Identifier: MIT
 */
#include "board.h"

.macro le64 v
        .byte   (\v) & 255, ((\v) >> 8) & 255, ((\v) >> 16) & 255, ((\v) >> 24) & 255
        .byte   ((\v) >> 32) & 255, ((\v) >> 40) & 255, ((\v) >> 48) & 255, ((\v) >> 56) & 255
.endm

.macro movq reg, v                      /* any constant, without reading memory */
        movz    \reg, #((\v) & 0xffff)
        movk    \reg, #(((\v) >> 16) & 0xffff), lsl #16
        movk    \reg, #(((\v) >> 32) & 0xffff), lsl #32
.endm

.macro lea reg, sym
        adrp    \reg, \sym
        add     \reg, \reg, :lo12:\sym
.endm

/* EL2, little endian -> EL1, big endian, MMU off. Uses x9. */
.macro to_el1_be
        mrs     x9, CurrentEL
        cmp     x9, #8
        b.ne    8f
        mov     x9, #0x80000000         /* EL1 is AArch64, nothing trapped */
        msr     HCR_EL2, x9
        mrs     x9, CNTHCTL_EL2         /* timers usable from EL1 */
        orr     x9, x9, #3
        msr     CNTHCTL_EL2, x9
        msr     CNTVOFF_EL2, xzr
        mrs     x9, MIDR_EL1            /* what EL1 reads as its ID */
        msr     VPIDR_EL2, x9
        mrs     x9, MPIDR_EL1
        msr     VMPIDR_EL2, x9
        mov     x9, #0x33ff             /* no traps for FP/SIMD */
        msr     CPTR_EL2, x9
        msr     HSTR_EL2, xzr
        msr     VTTBR_EL2, xzr
        movq    x9, 0x33d00800          /* reserved ones, EE and E0E: big endian */
        msr     SCTLR_EL1, x9
        mov     x9, #0x3c5              /* EL1h, everything masked */
        msr     SPSR_EL2, x9
        adr     x9, 9f
        msr     ELR_EL2, x9
        eret
8:      movq    x9, 0x33d00800          /* entered at EL1 */
        msr     SCTLR_EL1, x9
9:      isb
.endm

        .section .startup, "ax"
        .globl  _start
_start: b       entry                   /* the arm64 Linux kernel header */
        .byte   0, 0, 0, 0
        le64    TEXT_OFFSET
        le64    IMAGE_SIZE
        le64    0xb                     /* big endian, 4K pages, anywhere */
        le64    0
        le64    0
        le64    0
        .ascii  "ARM\x64"
        .byte   0, 0, 0, 0

entry:  msr     DAIFSet, #15
        mov     x20, x0                 /* device tree */
        mrs     x21, CurrentEL
#ifndef PI500_QEMU
        movq    x1, GPIO_AON_BASE       /* LED on: the kernel has been reached */
        ldr     w2, [x1, #8]
        bic     w2, w2, #(1 << LED_BIT)
        str     w2, [x1, #8]
        ldr     w2, [x1, #4]
        orr     w2, w2, #(1 << LED_BIT)
        str     w2, [x1, #4]
#endif
        mrs     x9, ID_AA64MMFR0_EL1    /* BigEnd: can EL1 run big endian? */
        ubfx    x9, x9, #8, #4
        cbz     x9, no_big_endian
        cmp     x21, #12                /* EL3 is not expected */
        b.eq    no_big_endian

        lea     x1, _start              /* what the firmware left in the caches */
        lea     x2, _end
1:      dc      civac, x1
        add     x1, x1, #64
        cmp     x1, x2
        b.lo    1b
        dsb     sy
        lea     x1, __bss_start
1:      str     xzr, [x1], #8
        cmp     x1, x2
        b.lo    1b

        to_el1_be
        lea     x1, vectors
        msr     VBAR_EL1, x1
        lea     x1, stacks + STACK_SIZE
        mov     sp, x1
        isb
        mov     x0, x20
        lsr     x1, x21, #2
        mov     x29, #0
        bl      kmain
1:      wfe
        b       1b

/* Not usable for Pi4000: the LED blinks fast, five times a second */
no_big_endian:
#ifndef PI500_QEMU
        movq    x1, GPIO_AON_BASE
        mrs     x3, CNTFRQ_EL0
        mov     x4, #10
        udiv    x3, x3, x4
1:      ldr     w2, [x1, #4]
        eor     w2, w2, #(1 << LED_BIT)
        str     w2, [x1, #4]
        mrs     x5, CNTPCT_EL0
2:      mrs     x6, CNTPCT_EL0
        sub     x6, x6, x5
        cmp     x6, x3
        b.lo    2b
        b       1b
#else
1:      wfe
        b       1b
#endif

/* Cores 1-3, from the firmware's PSCI call: x0 = core number */
        .globl  secondary_start
secondary_start:
        msr     DAIFSet, #15
        mov     x20, x0
        to_el1_be
        lea     x1, vectors
        msr     VBAR_EL1, x1
        bl      mmu_enable
        lea     x1, stacks + STACK_SIZE /* each its own stack */
        mov     x2, #STACK_SIZE
        madd    x1, x20, x2, x1
        mov     sp, x1
        mov     x0, x20
        mov     x29, #0
        bl      secondary_main
1:      wfe
        b       1b

/* void mmu_enable(void): both halves use mmu_l1, caches on. No stack. */
        .globl  mmu_enable
mmu_enable:
        movq    x9, MAIR_VALUE
        msr     MAIR_EL1, x9
        movq    x9, TCR_VALUE
        msr     TCR_EL1, x9
        lea     x9, mmu_l1
        msr     TTBR0_EL1, x9
        msr     TTBR1_EL1, x9
        dsb     sy
        isb
        tlbi    vmalle1
        ic      iallu
        dsb     nsh
        isb
        mrs     x9, SCTLR_EL1
        mov     x10, #0x1005            /* M, C, I */
        orr     x9, x9, x10
        msr     SCTLR_EL1, x9
        isb
        ret

/* int64_t psci_call(fn, a1, a2, a3): asks the firmware in EL3 */
        .globl  psci_call
psci_call:
        smc     #0
        ret

        .section .text
        .align  11
vectors:
        .irp    n, 0, 1, 2, 3
        .align  7
        mov     x0, #\n
        b       fatal
        .endr
        .align  7                       /* EL1h, synchronous */
        sub     sp, sp, #16
        stp     x0, x1, [sp]
        adrp    x0, probe_active
        ldr     w1, [x0, :lo12:probe_active]
        cbnz    w1, probe_fault
        mov     x0, #4
        b       fatal
        .irp    n, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15
        .align  7
        mov     x0, #\n
        b       fatal
        .endr

/* a register that does not answer: go on behind the instruction */
probe_fault:
        adrp    x0, probe_failed
        str     w1, [x0, :lo12:probe_failed]
        mrs     x0, ELR_EL1
        add     x0, x0, #4
        msr     ELR_EL1, x0
        ldp     x0, x1, [sp]
        add     sp, sp, #16
        eret

fatal:  mrs     x1, ESR_EL1
        mrs     x2, ELR_EL1
        mrs     x3, FAR_EL1
        bl      panic
1:      wfe
        b       1b

        .section .bss
        .align  12
stacks: .space  STACK_SIZE * CORES
