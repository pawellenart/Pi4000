/* Pi4000 v1.57: bm_msc.c (USB sticks, Bulk-Only Transport) against a
   simulated stick that makes the mistakes real ones make. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../../machine/arm/bm_msc.h"

static int fails, checks;
static void ok(int c, const char *w) { checks++; if (!c) { fails++; printf("FAIL: %s\n", w); } else printf("ok   %s\n", w); }

/* ---- the stick ---------------------------------------------------------- */
#define BS 512
static uint8_t *disk; static uint32_t nblk = 20000;
enum { S_CBW, S_DATA_IN, S_DATA_OUT, S_CSW };
static struct {
    int st, halted_in, halted_out;
    uint8_t cbw[31]; uint32_t tag, len, done; uint8_t status;
    uint8_t reply[64]; uint32_t replen;
    uint8_t sk, asc;
    /* faults */
    int ua_left, notready_left, stall_data_once, stall_csw_once, phase_once, badtag_once, gone, nomedium;
    int resets, clears;
    uint32_t lba, cnt;
} s;
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void csw_ready(uint8_t st) { s.status = st; s.st = S_CSW; }
static void exec(void)
{
    const uint8_t *cb = s.cbw + 15;
    s.replen = 0; s.done = 0;
    if (s.phase_once && cb[0] == 0x28) { s.phase_once = 0; s.len = 0; csw_ready(2); return; }
    switch (cb[0]) {
    case 0x12: memset(s.reply, 0, 36); s.reply[0] = 0; memcpy(s.reply + 8, "SanDisk ", 8); memcpy(s.reply + 16, "Cruzer Blade    ", 16); s.replen = 36; break;
    case 0x00:
        if (s.nomedium) { s.sk = 2; s.asc = 0x3a; csw_ready(1); return; }
        if (s.ua_left) { s.ua_left--; s.sk = 6; s.asc = 0x28; csw_ready(1); return; }
        if (s.notready_left) { s.notready_left--; s.sk = 2; s.asc = 0x04; csw_ready(1); return; }
        csw_ready(0); return;
    case 0x03: memset(s.reply, 0, 18); s.reply[0] = 0x70; s.reply[2] = s.sk; s.reply[12] = s.asc; s.replen = 18; s.sk = 0; s.asc = 0; break;
    case 0x25: { uint32_t l = nblk - 1; s.reply[0] = l >> 24; s.reply[1] = l >> 16; s.reply[2] = l >> 8; s.reply[3] = l; s.reply[4] = 0; s.reply[5] = 0; s.reply[6] = 2; s.reply[7] = 0; s.replen = 8; break; }
    case 0x28: s.lba = be32(cb + 2); s.cnt = cb[7] << 8 | cb[8];
        if (s.lba + s.cnt > nblk) { s.sk = 5; s.asc = 0x21; s.len ? (s.st = S_DATA_IN, s.halted_in = 1) : 0; csw_ready(1); s.halted_in = 1; return; }
        s.st = S_DATA_IN; return;
    case 0x2a: s.lba = be32(cb + 2); s.cnt = cb[7] << 8 | cb[8]; s.st = S_DATA_OUT; return;
    case 0x35: s.sk = 5; s.asc = 0x20; csw_ready(1); return;        /* no cache: invalid command */
    default: s.sk = 5; s.asc = 0x20; csw_ready(1); return;
    }
    s.st = s.len ? S_DATA_IN : S_CSW; s.status = 0;
}
static int bo(void *c, const void *buf, uint32_t len)
{
    (void)c;
    if (s.gone) return BM_MSC_ERR;
    if (s.halted_out) return BM_MSC_STALL;
    if (s.st == S_CBW) {
        if (len != 31 || le32(buf) != 0x43425355u) { s.halted_in = s.halted_out = 1; return BM_MSC_STALL; }
        memcpy(s.cbw, buf, 31); s.tag = le32(s.cbw + 4); s.len = le32(s.cbw + 8);
        exec(); return BM_MSC_OK;
    }
    if (s.st == S_DATA_OUT) { memcpy(disk + (uint64_t)s.lba * BS, buf, len); s.done = len; s.st = S_CSW; s.status = 0; return BM_MSC_OK; }
    s.halted_out = 1; return BM_MSC_STALL;
}
static int bi(void *c, void *buf, uint32_t len, uint32_t *got)
{
    (void)c; *got = 0;
    if (s.gone) return BM_MSC_ERR;
    if (s.halted_in) return BM_MSC_STALL;
    if (s.st == S_DATA_IN) {
        if (s.stall_data_once && s.cbw[15] == 0x28) { s.stall_data_once = 0; s.halted_in = 1; s.st = S_CSW; s.status = 1; s.sk = 6; s.asc = 0x29; return BM_MSC_STALL; }
        if (s.cbw[15] == 0x28) { uint32_t n = s.cnt * BS; if (n > len) n = len; memcpy(buf, disk + (uint64_t)s.lba * BS, n); *got = n; }
        else { uint32_t n = s.replen < len ? s.replen : len; memcpy(buf, s.reply, n); *got = n; }
        s.done = *got; s.st = S_CSW; s.status = 0; return BM_MSC_OK;
    }
    if (s.st == S_CSW) {
        if (s.stall_csw_once) { s.stall_csw_once = 0; s.halted_in = 1; return BM_MSC_STALL; }
        uint8_t *w = buf;
        w[0] = 'U'; w[1] = 'S'; w[2] = 'B'; w[3] = 'S';
        uint32_t t = s.tag; if (s.badtag_once) { s.badtag_once = 0; t ^= 0x55; }
        w[4] = t; w[5] = t >> 8; w[6] = t >> 16; w[7] = t >> 24;
        uint32_t res = s.len - s.done; w[8] = res; w[9] = res >> 8; w[10] = res >> 16; w[11] = res >> 24;
        w[12] = s.status; *got = 13; s.st = S_CBW; return BM_MSC_OK;
    }
    s.halted_in = 1; return BM_MSC_STALL;                         /* host asked for data in the wrong phase */
}
static int ch(void *c, int in) { (void)c; s.clears++; if (in) s.halted_in = 0; else s.halted_out = 0; return 0; }
static int rs(void *c) { (void)c; s.resets++; s.st = S_CBW; return 0; }
static void sl(void *c, uint32_t ms) { (void)c; (void)ms; }

int main(void)
{
    disk = malloc((size_t)nblk * BS);
    for (uint32_t i = 0; i < nblk * BS; i++) disk[i] = (uint8_t)(i * 7 + (i >> 9));
    static uint8_t cbw[64], csw[96], buf[128 * 512];
    struct bm_msc_io io = { 0, bo, bi, ch, rs, sl, cbw, csw, 0, 0, 0, 0 };
    uint32_t blocks = 0, bsize = 0; char v[9], p[17];
    memset(&s, 0, sizeof s); s.ua_left = 1; s.notready_left = 3;
    int r = bm_msc_start(&io, &blocks, &bsize, v, p);
    ok(r == 0 && blocks == nblk && bsize == 512, "start: unit attention + not ready, then capacity");
    ok(!strcmp(v, "SanDisk") && !strcmp(p, "Cruzer Blade"), "inquiry: vendor and product, trimmed");
    r = bm_msc_read(&io, 100, 128, 512, buf);
    ok(r == 0 && !memcmp(buf, disk + 100 * 512, 128 * 512), "read 64 KB");
    s.stall_data_once = 1;
    r = bm_msc_read(&io, 5000, 8, 512, buf);
    ok(r == 0 && !memcmp(buf, disk + 5000 * 512, 8 * 512) && s.clears > 0, "stall on data: cleared, read again");
    s.stall_csw_once = 1;
    r = bm_msc_read(&io, 7, 1, 512, buf);
    ok(r == 0 && !memcmp(buf, disk + 7 * 512, 512), "stall on the status: read once more");
    int rs0 = s.resets; s.phase_once = 1;
    r = bm_msc_read(&io, 9, 2, 512, buf);
    ok(r == 0 && s.resets == rs0 + 1 && !memcmp(buf, disk + 9 * 512, 1024), "phase error: reset recovery, then ok");
    rs0 = s.resets; s.badtag_once = 1;
    r = bm_msc_read(&io, 11, 1, 512, buf);
    ok(r == 0 && s.resets == rs0 + 1, "wrong tag: reset recovery, then ok");
    r = bm_msc_read(&io, nblk - 1, 2, 512, buf);
    ok(r < 0, "beyond the end: refused");
    r = bm_msc_read(&io, 3, 1, 512, buf);
    ok(r == 0 && !memcmp(buf, disk + 3 * 512, 512), "after an error the next read works");
    ok(bm_msc_sync(&io) == 0, "synchronize cache: a stick without cache is fine");
    memset(buf, 0xA5, 4096);
    ok(bm_msc_write(&io, 300, 8, 512, buf) == 0 && disk[300 * 512] == 0xA5 && disk[308 * 512 - 1] == 0xA5, "write(10)");
    s.gone = 1;
    ok(bm_msc_read(&io, 1, 1, 512, buf) < 0, "stick pulled: read fails, no hang");
    s.gone = 0;
    memset(&s, 0, sizeof s); s.nomedium = 1;
    ok(bm_msc_start(&io, &blocks, &bsize, v, p) == -2, "card reader without a card: not ready");
    memset(&s, 0, sizeof s); s.notready_left = 1000;
    ok(bm_msc_start(&io, &blocks, &bsize, v, p) == -2, "never ready: gives up");
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
