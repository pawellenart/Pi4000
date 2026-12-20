/* bm_shot.c — Pi4000: screenshots. The Print key (Druck) takes the picture
 * that is on HDMI - the Amiga's (AGA, each line twice, so it keeps its
 * shape) or Picasso96's - and core 2 writes it as a PNG to
 * amiga/scr/ShotNNN.png. The menu and messages are not in it.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdint.h>
#include <string.h>
#include "bm_fat.h"
#include <support.h>
#include <tlsf.h>
#include "libdeflate.h"

extern void *tlsf;
extern int aga_shot_grab(uint8_t **rgb, int *w, int *h);    /* aga_hvs.c, core 2 */
extern void aga_osd_toast(const char *a, const char *b);
extern int bm_osd_lang_en(void);

static volatile int shot_req;
void bm_shot_request(void) { __atomic_store_n(&shot_req, 1, __ATOMIC_RELEASE); }

static void put32be(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

/* one PNG chunk: length, type, data, CRC (of type and data) */
extern void aga_shot_prepare(void);
extern int aga_shot_ready(void);
extern void aga_shot_release(void);
extern int aga_shot_rtg_line(int y, uint8_t *q);

/* v1.45 (issue #16): the PNG goes to the card in pieces of OUT_N bytes - before,
   the whole file was built in memory first, next to the whole picture: at
   1920x1080 that was 12 MB, more than the kernel had free ("Screenshot:
   error" / "no picture"). */
#define OUT_N (256u * 1024u)
struct pngw {
    bm_file_t f;
    uint8_t *buf;
    uint32_t n, crc, a, b;
    uint64_t off;
    int idat, err;
    uint32_t blk_left, raw_left;          /* stored deflate blocks of at most 65535 bytes */
};
static void w_flush(struct pngw *w)
{
    if (w->n && !w->err) {
        if (bm_fat_write_at(&w->f, w->off, w->buf, w->n)) w->err = 1;
        w->off += w->n;
    }
    w->n = 0;
}
static void w_bytes(struct pngw *w, const uint8_t *p, uint32_t n)
{
    while (n) {
        uint32_t k = OUT_N - w->n;
        if (k > n) k = n;
        memcpy(w->buf + w->n, p, k);
        if (w->idat) w->crc = libdeflate_crc32(w->crc, p, k);
        w->n += k; p += k; n -= k;
        if (w->n == OUT_N) w_flush(w);
    }
}
static void w_be32(struct pngw *w, uint32_t v) { uint8_t b[4]; put32be(b, v); w_bytes(w, b, 4); }
/* picture bytes into the zlib stream: a stored block's header every 65535 */
static void w_raw(struct pngw *w, const uint8_t *p, uint32_t n)
{
    while (n) {
        if (!w->blk_left) {
            uint32_t k = w->raw_left > 65535u ? 65535u : w->raw_left;
            uint8_t h[5] = { (uint8_t)(w->raw_left == k), (uint8_t)k, (uint8_t)(k >> 8), (uint8_t)~k, (uint8_t)(~k >> 8) };
            w_bytes(w, h, 5);
            w->blk_left = k;
        }
        uint32_t k = n < w->blk_left ? n : w->blk_left;
        for (uint32_t i = 0; i < k; i++) {             /* adler32 over the raw lines */
            w->a += p[i]; if (w->a >= 65521u) w->a -= 65521u;
            w->b += w->a; if (w->b >= 65521u) w->b -= 65521u;
        }
        w_bytes(w, p, k);
        w->blk_left -= k; w->raw_left -= k; p += k; n -= k;
    }
}

void bm_shot_service(void)                 /* core 2 */
{
    /* v1.39: first a frame without the menu and messages (the message of
       the last screenshot was in the next one), then the picture */
    static int waiting;
    if (!waiting) {
        if (!__atomic_exchange_n(&shot_req, 0, __ATOMIC_ACQ_REL)) return;
        aga_shot_prepare();
        waiting = 1;
        return;
    }
    if (!aga_shot_ready()) return;
    waiting = 0;
    __atomic_store_n(&shot_req, 0, __ATOMIC_RELEASE);   /* Print held down: one picture */
    uint8_t *rgb = 0;
    int w = 0, h = 0;
    int gr = aga_shot_grab(&rgb, &w, &h);              /* 1: RTG line by line, while writing */
    if (gr != 1) aga_shot_release();
    if (gr < 0 || (gr == 0 && !rgb) || w <= 0 || h <= 0) {
        if (gr == 1) aga_shot_release();
        kprintf("[SHOT] kein Bild (%d)\n", gr);
        aga_osd_toast(bm_osd_lang_en() ? "Screenshot: no picture" : "Bildschirmfoto: kein Bild", 0);
        return;
    }
    /* zlib stream of stored (uncompressed) deflate blocks, filter byte 0
       before each line: no compressor in the kernel, and the card has the room */
    uint32_t line = 1u + (uint32_t)w * 3u, raw_n = (uint32_t)h * line;
    uint32_t nblk = (raw_n + 65534u) / 65535u;
    uint32_t idat_n = 2u + raw_n + nblk * 5u + 4u;
    struct pngw pw;
    memset(&pw, 0, sizeof pw);
    pw.buf = tlsf_malloc(tlsf, OUT_N);
    uint8_t *row = tlsf_malloc(tlsf, line);
    int ok = 0, made = 0;
    char name[24] = "Shot000.png";
    if (pw.buf && row) {
        bm_file_t d;
        if (bm_fat_find("amiga/scr", &d)) bm_fat_create("amiga", "scr", 1, &d);
        for (int n = 1; n < 1000; n++) {
            name[4] = (char)('0' + n / 100); name[5] = (char)('0' + n / 10 % 10); name[6] = (char)('0' + n % 10);
            char p[48] = "amiga/scr/";
            memcpy(p + 10, name, 12);
            if (!bm_fat_find(p, &pw.f)) continue;
            made = !bm_fat_create("amiga/scr", name, 0, &pw.f);
            break;
        }
    }
    if (made) {
        static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
        w_bytes(&pw, sig, 8);
        uint8_t ihdr[13];
        put32be(ihdr, (uint32_t)w); put32be(ihdr + 4, (uint32_t)h);
        ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;   /* 8 bit RGB */
        w_be32(&pw, 13);
        pw.idat = 1; pw.crc = 0;
        w_bytes(&pw, (const uint8_t *)"IHDR", 4); w_bytes(&pw, ihdr, 13);
        pw.idat = 0; w_be32(&pw, pw.crc);
        w_be32(&pw, idat_n);
        pw.idat = 1; pw.crc = 0;
        w_bytes(&pw, (const uint8_t *)"IDAT", 4);
        static const uint8_t zh[2] = { 0x78, 0x01 };      /* zlib header, no compression */
        w_bytes(&pw, zh, 2);
        pw.a = 1; pw.b = 0; pw.raw_left = raw_n; pw.blk_left = 0;
        for (int y = 0; y < h && !pw.err; y++) {
            row[0] = 0;                                    /* filter 0 */
            if (rgb) memcpy(row + 1, rgb + (size_t)y * (uint32_t)w * 3u, (uint32_t)w * 3u);
            else if (!aga_shot_rtg_line(y, row + 1)) memset(row + 1, 0, (uint32_t)w * 3u);   /* RTG gone meanwhile */
            w_raw(&pw, row, line);
        }
        w_be32(&pw, (pw.b << 16) | pw.a);
        pw.idat = 0; w_be32(&pw, pw.crc);
        w_be32(&pw, 0);
        pw.idat = 1; pw.crc = 0;
        w_bytes(&pw, (const uint8_t *)"IEND", 4);
        pw.idat = 0; w_be32(&pw, pw.crc);
        w_flush(&pw);
        ok = !pw.err;
        if (!ok) {                                         /* no half picture left behind */
            char p[48] = "amiga/scr/";
            memcpy(p + 10, name, 12);
            bm_fat_delete(p);
        }
    }
    if (gr == 1) aga_shot_release();
    if (row) tlsf_free(tlsf, row);
    if (pw.buf) tlsf_free(tlsf, pw.buf);
    if (rgb) tlsf_free(tlsf, rgb);
    kprintf("[SHOT] %dx%d %s %s%s\n", w, h, name, ok ? "gespeichert" : "FEHLER", gr == 1 ? " (zeilenweise)" : "");
    aga_osd_toast(bm_osd_lang_en() ? (ok ? "Screenshot: " : "Screenshot: error") : (ok ? "Bildschirmfoto: " : "Bildschirmfoto: Fehler"), ok ? name : 0);
}
