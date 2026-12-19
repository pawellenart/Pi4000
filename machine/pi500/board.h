/* board.h - Pi4000 on the Raspberry Pi 500: addresses and constants.
 *
 * Read from the device tree bcm2712-rpi-500 (SoC BCM2712, stepping D0); what
 * a test on the real machine has confirmed is in docs/PI500.md.
 * Used by start.S as well: only plain #defines here.
 *
 * PI500_QEMU: the same program on QEMU's "virt" machine, which has a
 * Cortex-A76 too, but none of the Pi's devices (scripts/test-pi500-qemu.sh).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef PI500_BOARD_H
#define PI500_BOARD_H

#define CORES           4
#define STACK_SIZE      0x8000
#define IMAGE_SIZE      0x400000          /* in the kernel header: code, data, bss */
#define TEXT_OFFSET     0x80000           /* as the Emu68 kernels ask for */

/* Upper and lower half, 39 bit each, 4K pages, write-back walks. As Emu68's
   value, but 40 bit physical addresses instead of 36. */
#define TCR_VALUE       0x2b5193519
#define MAIR_VALUE      0x4404ff          /* 0 write-back, 1 device nGnRE, 2 non-cacheable */

#ifdef PI500_QEMU

#define UART_BASE       0x09000000
#define GICD_BASE       0x08000000
#define QEMU_FB         0x50000000        /* plain memory, saved as a picture */
#define MPIDR_CORE_SHIFT 0
#define IO_GB_LIST      { 0 }

#else

#define SOC(x)          (0x1000000000 + (x))
#define RP1(x)          (rp1_base + (x))  /* main.c finds it: the firmware decides */
#define RP1_LINUX_BASE  0x1f00000000      /* where Linux puts it, and older firmware */
#define MBOX_BASE       SOC(0x7c013880)
#define SYSTIMER_BASE   SOC(0x7c003000)
#define HVS_BASE        SOC(0x7c580000)
#define GICD_BASE       SOC(0x7fff9000)
#define STEPPING_REG    SOC(0x01504004)
#define SDHCI_BASE      SOC(0x00fff000)
#define GPIO_AON_BASE   SOC(0x7d517c00)   /* +4 data, +8 direction (1 = input) */
#define LED_BIT         9                 /* the LED, lit when high: the device tree says low,
                                             the real Pi 500 shows the opposite */
#define RP1_PCIE        SOC(0x00120000)   /* the PCIe port the RP1 is on */
#define RP1_ID_REG      RP1(0)
#define RP1_ID          0x20001927
#define UART_BASE       RP1(0x30000)      /* GPIO 14/15, pins 8 and 10 */
#define XHCI0_BASE      RP1(0x200000)
#define XHCI1_BASE      RP1(0x300000)
#define FIRMWARE_END    0x80000           /* below: the firmware's (TF-A), never touch */
#define MPIDR_CORE_SHIFT 8                /* Cortex-A76: the core is in Aff1 */
#define IO_GB_LIST      { 64, 65, 124 }   /* 0x10_0..., 0x10_4..., 0x1f_0... */

#endif
#endif
