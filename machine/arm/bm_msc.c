/* bm_msc.c - Pi4000 v1.57: USB sticks, Bulk-Only Transport (see bm_msc.h).
 *
 * Written from "Universal Serial Bus Mass Storage Class - Bulk-Only
 * Transport" 1.0 (CBW/CSW, the reset recovery of section 5.3.4, the thirteen
 * cases of section 6.7) and SCSI SPC/SBC (INQUIRY, TEST UNIT READY, REQUEST
 * SENSE, READ CAPACITY, READ/WRITE(10), SYNCHRONIZE CACHE).
 *
 * SPDX-License-Identifier: MIT
 */
#include "bm_msc.h"
#include <string.h>

#define CBW_SIG 0x43425355u          /* "USBC" */
#define CSW_SIG 0x53425355u          /* "USBS" */

static void put32le(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint32_t get32le(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t get32be(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | (uint32_t)p[3]; }

/* section 5.3.4: class reset, then both endpoints cleared */
static void recover(struct bm_msc_io *io)
{
    io->reset(io->ctx);
    io->clear_halt(io->ctx, 1);
    io->clear_halt(io->ctx, 0);
}

/* the status wrapper; a stall is cleared and it is tried once more */
static int read_csw(struct bm_msc_io *io)
{
    uint32_t got = 0;
    int r = io->bulk_in(io->ctx, io->csw, 13, &got);
    if (r == BM_MSC_STALL) {
        io->clear_halt(io->ctx, 1);
        got = 0;
        r = io->bulk_in(io->ctx, io->csw, 13, &got);
    }
    if (r != BM_MSC_OK || got != 13) return -1;
    return 0;
}

int bm_msc_command(struct bm_msc_io *io, const uint8_t *cb, int cblen,
                   void *data, uint32_t len, int in, uint32_t *resid)
{
    if (resid) *resid = len;
    if (cblen < 1 || cblen > 16) return -1;
    uint32_t tag = ++io->tag;
    uint8_t *w = io->cbw;
    memset(w, 0, 31);
    put32le(w, CBW_SIG);
    put32le(w + 4, tag);
    put32le(w + 8, len);
    w[12] = (uint8_t)(len && in ? 0x80 : 0x00);
    w[13] = 0;                                         /* LUN 0 */
    w[14] = (uint8_t)cblen;
    memcpy(w + 15, cb, (uint32_t)cblen);
    int r = io->bulk_out(io->ctx, w, 31);
    if (r != BM_MSC_OK) { recover(io); return -1; }   /* a stick that refuses the CBW is out of step */
    uint32_t moved = 0;
    if (len) {
        if (in) r = io->bulk_in(io->ctx, data, len, &moved);
        else { r = io->bulk_out(io->ctx, data, len); moved = r == BM_MSC_OK ? len : 0; }
        if (r == BM_MSC_STALL) io->clear_halt(io->ctx, in);   /* the status still follows */
        else if (r != BM_MSC_OK) { recover(io); return -1; }
    }
    if (read_csw(io)) { recover(io); return -1; }
    const uint8_t *s = io->csw;
    if (get32le(s) != CSW_SIG || get32le(s + 4) != tag) { recover(io); return -1; }
    uint32_t res = get32le(s + 8);
    uint8_t st = s[12];
    if (resid) { uint32_t a = len - moved, b = res > len ? len : res; *resid = a > b ? a : b; }
    if (st == 0) return 0;
    if (st == 1) return 1;
    recover(io);                                       /* 2: phase error */
    return -1;
}

/* REQUEST SENSE: the reason of the last "check condition" */
static int sense(struct bm_msc_io *io, uint8_t *buf)
{
    uint8_t cb[6] = { 0x03, 0, 0, 0, 18, 0 };
    memset(buf, 0, 18);
    uint32_t resid;
    int r = bm_msc_command(io, cb, 6, buf, 18, 1, &resid);
    if (r) { io->sense_key = 0xff; return -1; }
    io->sense_key = buf[2] & 0x0f; io->asc = buf[12]; io->ascq = buf[13];
    return 0;
}

static void trim(char *d, const uint8_t *s, int n)
{
    int k = 0;
    for (int i = 0; i < n; i++) d[k++] = (s[i] >= 0x20 && s[i] < 0x7f) ? (char)s[i] : ' ';
    while (k && d[k - 1] == ' ') k--;
    d[k] = 0;
    int b = 0;
    while (d[b] == ' ') b++;
    if (b) memmove(d, d + b, (uint32_t)(k - b + 1));
}

int bm_msc_start(struct bm_msc_io *io, uint32_t *blocks, uint32_t *bsize, char *vendor, char *product)
{
    /* small answers (INQUIRY, sense, capacity) land in csw + 16 .. 95: memory
       the controller reaches, see bm_msc.h */
    uint8_t buf[64];
    uint8_t *dbuf = io->csw + 16;
    uint32_t resid;
    uint8_t inq[6] = { 0x12, 0, 0, 0, 36, 0 };
    vendor[0] = product[0] = 0;
    int r = bm_msc_command(io, inq, 6, dbuf, 36, 1, &resid);
    if (r < 0) return -4;
    if (r == 0) {
        memcpy(buf, dbuf, 36);
        trim(vendor, buf + 8, 8);
        trim(product, buf + 16, 16);
    }
    /* ready? Many sticks answer "unit attention" (power on, medium changed)
       first, some need a few seconds after plugging in */
    int ready = 0;
    for (int t = 0; t < 50 && !ready; t++) {
        uint8_t tur[6] = { 0, 0, 0, 0, 0, 0 };
        r = bm_msc_command(io, tur, 6, 0, 0, 0, &resid);
        if (r < 0) return -4;
        if (r == 0) { ready = 1; break; }
        if (sense(io, dbuf) < 0) return -4;
        if (io->sense_key == 0x02 && io->asc == 0x3a) return -2;   /* medium not present (a card reader) */
        io->sleep_ms(io->ctx, 200);
    }
    if (!ready) return -2;
    for (int t = 0; t < 3; t++) {
        uint8_t rc[10] = { 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        r = bm_msc_command(io, rc, 10, dbuf, 8, 1, &resid);
        if (r < 0) return -4;
        if (r == 0 && resid == 0) {
            uint32_t last = get32be(dbuf), bs = get32be(dbuf + 4);
            if (last == 0xffffffffu) return -3;        /* above 2 TB: not for us */
            *blocks = last + 1;
            *bsize = bs;
            return bs && *blocks > 1 ? 0 : -3;
        }
        if (r == 1) sense(io, dbuf);
        io->sleep_ms(io->ctx, 100);
    }
    return -3;
}

static int rw10(struct bm_msc_io *io, uint8_t op, uint32_t lba, uint32_t n, uint32_t bsize, void *buf, int in)
{
    if (!n) return 0;
    if (n > 0xffff) return -1;
    for (int t = 0; t < 3; t++) {
        uint8_t cb[10] = { op, 0, (uint8_t)(lba >> 24), (uint8_t)(lba >> 16), (uint8_t)(lba >> 8), (uint8_t)lba,
                           0, (uint8_t)(n >> 8), (uint8_t)n, 0 };
        uint32_t resid;
        int r = bm_msc_command(io, cb, 10, buf, n * bsize, in, &resid);
        if (r == 0 && resid == 0) return 0;
        if (r < 0) continue;                           /* reset recovery done: once more */
        if (r == 1 && sense(io, io->csw + 16) == 0 && io->sense_key != 0x06 && io->sense_key != 0x02 &&
            io->sense_key != 0x0b && io->sense_key != 0x00) return -1;   /* a real medium / address error */
        io->sleep_ms(io->ctx, 20);
    }
    return -1;
}

int bm_msc_read(struct bm_msc_io *io, uint32_t lba, uint32_t n, uint32_t bsize, void *buf)
{
    return rw10(io, 0x28, lba, n, bsize, buf, 1);
}
int bm_msc_write(struct bm_msc_io *io, uint32_t lba, uint32_t n, uint32_t bsize, const void *buf)
{
    return rw10(io, 0x2a, lba, n, bsize, (void *)buf, 0);
}

int bm_msc_sync(struct bm_msc_io *io)
{
    uint8_t cb[10] = { 0x35, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    uint32_t resid;
    int r = bm_msc_command(io, cb, 10, 0, 0, 0, &resid);
    return r < 0 ? -1 : 0;                             /* "check condition": a stick without a cache */
}
