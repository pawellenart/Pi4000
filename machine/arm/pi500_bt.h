/* pi500_bt.h - the Pi 500's side of Bluetooth (docs/PI500.md, "Stage 5").
 * Included by pi500.c in the Pi 500 kernel only, after pi500_wlan.h: both
 * use the same pin and GPIO registers. The driver is the Pi 4's, bm_bt.c;
 * here are the pins of its UART, the radio's power switch and its address.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef PI500_BT_H
#define PI500_BT_H

#define PIN_BT_ON   29

static void pi500_bt_map(void)
{
#ifndef PI500_QEMU                                       /* there: empty memory, reads as 0 */
    mmu_map(0x107d50c000ul, PI500_BT_UART, 0x1000,
            MMU_ACCESS | MMU_ALLOW_EL0 | MMU_ATTR_DEVICE, 0);
#endif
}

/* This machine's own Bluetooth address, from the firmware through the device
   tree, lowest byte first as HCI wants it. Without it the radio has the one
   in its patch, the same on every Pi 500. */
static uint8_t bt_addr[6];

static void pi500_bt_tree(void)
{
    static const char *const path[] = { "/soc", "/serial@7d50c000", "/bluetooth" };
    of_node_t *n = dt_find_node("/");
    for (unsigned i = 0; n && i < sizeof path / sizeof path[0]; i++) {
        n = n->on_children;
        while (n && !begins(n->on_name, path[i] + 1)) n = n->on_next;
    }
    of_property_t *p = n ? dt_find_property(n, "local-bd-address") : NULL;
    if (p && p->op_length == 6) for (int i = 0; i < 6; i++) bt_addr[i] = ((const uint8_t *)p->op_value)[i];
}

/* 0: none */
const uint8_t *pi500_bt_addr(void)
{
    uint8_t any = 0;
    for (int i = 0; i < 6; i++) any |= bt_addr[i];
    return any ? bt_addr : 0;
}

void pi500_bt_power(int on)
{
    field(WLAN_GPIO + 4, PIN_BT_ON, 1, !!on);            /* the level first, then output */
    field(WLAN_GPIO + 8, PIN_BT_ON, 1, 0);
    field(WLAN_PINS + 0x08, 20, 0xf, 0);                 /* a plain pin */
}

/* Pins 24 (RTS), 25 (CTS), 26 (TXD), 27 (RXD) to the UART, pull-ups on the
   two inputs. Places and function as in stepping D0, see pi500_wlan_pins. */
void pi500_bt_pins(void)
{
    field(WLAN_PINS + 0x14, 12, 0xff, 0x88);             /* 24 none, 25 up, 26 none, 27 up */
    field(WLAN_PINS + 0x08, 0, 0xffff, 0x4444);          /* function 4, "uart0" */
    kprintf("[BT] Pi 500: pins %08x, pulls %08x, GPIO %08x, direction %08x\n",
            rd(WLAN_PINS + 0x08), rd(WLAN_PINS + 0x14), rd(WLAN_GPIO + 4), rd(WLAN_GPIO + 8));
}
#endif
