/* bm_usb.h - Pi4000 v1.57: the USB stick, between the USB driver (core 1),
 * the Amiga's drive USB0: (bm_hd.c, core 2) and the F11 menu.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef BM_USB_H
#define BM_USB_H

#include <stdint.h>

enum { BM_USB_NONE = 0,       /* no stick */
       BM_USB_PROBING,        /* plugged in, being asked what it is */
       BM_USB_READY,          /* sectors can be read */
       BM_USB_BADSECTOR,      /* not 512-byte sectors */
       BM_USB_FAILED };       /* did not answer / never ready */

struct bm_usb_stick {
    uint32_t state;           /* BM_USB_* */
    uint32_t gen;             /* counts every change: plugged in, ready, pulled */
    uint32_t blocks;          /* 512-byte sectors */
    char     name[40];        /* vendor and product, as the stick says */
};
extern volatile struct bm_usb_stick bm_usb;

/* n sectors at lba, from any core but core 1. 0 = ok. Writing: refused (-1)
   for now - v1.57 reads only. */
int bm_usb_io(uint32_t lba, uint32_t n, void *buf, int wr);

/* ---- the drive USB0: (bm_hd.c) -------------------------------------------- */

/* what the menu shows and does */
enum { BM_USBD_NONE = 0,      /* no stick */
       BM_USBD_IN,            /* a stick, not mounted */
       BM_USBD_MOUNTED,       /* mounted: USB0: on the Amiga */
       BM_USBD_NOFS };        /* a stick without FAT32 / exFAT */
int  bm_usbd_state(void);
const char *bm_usbd_label(void);          /* the volume's name once mounted, else the stick's */
uint32_t bm_usbd_mb(void);                /* its size in MB */
void bm_usbd_mount(void);                 /* the menu: mount (done on core 2) */
void bm_usbd_eject(void);                 /* the menu: eject */
extern volatile int bm_usb_auto;          /* bm-amiga.ini usbauto=on: mount when plugged in */

#endif
