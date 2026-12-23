/* bm_msc.h - Pi4000 v1.57: USB sticks (mass storage, Bulk-Only Transport).
 *
 * The SCSI commands a stick understands, sent the way the USB Mass Storage
 * Class "Bulk-Only Transport" spec says: a 31-byte command block wrapper
 * (CBW) out, the data in or out, a 13-byte status wrapper (CSW) in. A stall
 * on the way is cleared and the status read again; anything that leaves
 * stick and host out of step ends in a reset recovery (class reset, both
 * endpoints cleared) before the command is reported as failed.
 *
 * The bulk transfers themselves come from the caller (bm_xhci.c on the Pi,
 * a simulated stick in tools/tests/usb), so all of this runs in host tests.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef BM_MSC_H
#define BM_MSC_H

#include <stdint.h>

/* what a transfer function returns */
#define BM_MSC_OK      0
#define BM_MSC_STALL   1       /* the endpoint answered with a stall */
#define BM_MSC_ERR    (-1)     /* no answer, the stick is gone, ... */

struct bm_msc_io {
    void *ctx;
    int  (*bulk_out)(void *ctx, const void *buf, uint32_t len);
    int  (*bulk_in)(void *ctx, void *buf, uint32_t len, uint32_t *got);
    int  (*clear_halt)(void *ctx, int in);          /* CLEAR_FEATURE(ENDPOINT_HALT), and the host side */
    int  (*reset)(void *ctx);                       /* Bulk-Only Mass Storage Reset (class request 0xFF) */
    void (*sleep_ms)(void *ctx, uint32_t ms);
    uint8_t *cbw, *csw;                             /* 31 and 96 bytes the controller can reach: the
                                                       CSW at csw, small answers at csw + 16 */
    uint32_t tag;
    uint8_t sense_key, asc, ascq;                   /* of the last REQUEST SENSE */
};

/* one SCSI command: cb (6..16 bytes), data in (in = 1) or out, len bytes.
   0 = good, 1 = the stick says "check condition" (sense in io), <0 = the
   transport failed (after a reset recovery). *resid: bytes not moved. */
int bm_msc_command(struct bm_msc_io *io, const uint8_t *cb, int cblen,
                   void *data, uint32_t len, int in, uint32_t *resid);

/* INQUIRY, waiting until the medium is ready (TEST UNIT READY, up to about
   ten seconds), READ CAPACITY. vendor: 9 bytes, product: 17 bytes, trimmed.
   0 = ready; <0: -2 never ready, -3 no capacity, -4 transport error */
int bm_msc_start(struct bm_msc_io *io, uint32_t *blocks, uint32_t *bsize, char *vendor, char *product);

/* READ(10) / WRITE(10): n blocks of bsize bytes at lba (n * bsize at most the
   caller's transfer buffer). 0 = ok, <0 = failed */
int bm_msc_read(struct bm_msc_io *io, uint32_t lba, uint32_t n, uint32_t bsize, void *buf);
int bm_msc_write(struct bm_msc_io *io, uint32_t lba, uint32_t n, uint32_t bsize, const void *buf);

/* SYNCHRONIZE CACHE(10): what the stick holds back goes to its flash.
   0 = ok (also when the stick does not know the command) */
int bm_msc_sync(struct bm_msc_io *io);

#endif
