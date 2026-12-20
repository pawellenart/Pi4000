/* Pi4000 v1.39: Kickstart ROMs from Amiga Forever (Cloanto).
 * Such a file starts with "AMIROMTYPE1"; the ROM follows, each byte XORed
 * with the bytes of rom.key in turn (the key file Amiga Forever puts next to
 * its ROMs). WinUAE reads them the same way. Pi4000 decodes them only in
 * memory; the file on the card stays as it is. Tested by
 * tests/test_v139_romkey.c.  SPDX-License-Identifier: MIT
 */
#ifndef FRF_ROMKEY_H
#define FRF_ROMKEY_H
#include <stdint.h>

#define ROMKEY_MAGIC     "AMIROMTYPE1"
#define ROMKEY_MAGIC_LEN 11u

static inline int romkey_is_encrypted(const uint8_t *d, uint32_t n)
{
    if (n < ROMKEY_MAGIC_LEN) return 0;
    for (uint32_t i = 0; i < ROMKEY_MAGIC_LEN; i++) if (d[i] != (uint8_t)ROMKEY_MAGIC[i]) return 0;
    return 1;
}

/* the ROM's own size for an encrypted file of n bytes, 0 if it is none of the usual */
static inline uint32_t romkey_rom_size(uint32_t n)
{
    uint32_t r = n - ROMKEY_MAGIC_LEN;
    return n > ROMKEY_MAGIC_LEN && (r == 262144u || r == 524288u || r == 1048576u) ? r : 0;
}

/* decodes in place: d = the bytes after the magic, off = where d starts in the ROM */
static inline void romkey_decode(uint8_t *d, uint32_t n, uint32_t off, const uint8_t *key, uint32_t klen)
{
    if (!klen) return;
    uint32_t k = off % klen;
    for (uint32_t i = 0; i < n; i++) {
        d[i] ^= key[k];
        if (++k == klen) k = 0;
    }
}

/* does it look like a Kickstart? (after decoding) */
static inline int romkey_looks_like_kick(const uint8_t *d)
{
    return (d[0] == 0x11 && (d[1] == 0x11 || d[1] == 0x14) && d[2] == 0x4e && d[3] == 0xf9);
}
#endif
