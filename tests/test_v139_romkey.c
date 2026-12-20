/* Pi4000 v1.39: Amiga Forever ROMs (machine/arm/frf_romkey.h).
 * A fake Kickstart is encrypted the way Cloanto does (magic, then XOR with a
 * key of odd length) and must come back byte for byte; decoding in pieces at
 * any offset gives the same; wrong key and plain ROMs are told apart.
 * cc -std=c11 -Wall -Wextra -Werror tests/test_v139_romkey.c -o /tmp/t && /tmp/t
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../machine/arm/frf_romkey.h"

static uint8_t rom[524288], file[524288 + 11], key[1061];

int main(void)
{
    int fails = 0;
    srand(7);
    for (unsigned i = 0; i < sizeof rom; i++) rom[i] = (uint8_t)rand();
    rom[0] = 0x11; rom[1] = 0x14; rom[2] = 0x4e; rom[3] = 0xf9;            /* a 512 KB Kickstart */
    for (unsigned i = 0; i < sizeof key; i++) key[i] = (uint8_t)(rand() | 1);
    memcpy(file, ROMKEY_MAGIC, 11);
    for (unsigned i = 0; i < sizeof rom; i++) file[11 + i] = rom[i] ^ key[i % sizeof key];

    if (!romkey_is_encrypted(file, sizeof file)) { puts("FAIL magic"); fails++; }
    if (romkey_is_encrypted(rom, sizeof rom)) { puts("FAIL plain ROM taken as encrypted"); fails++; }
    if (romkey_rom_size(sizeof file) != 524288u || romkey_rom_size(262144u + 11u) != 262144u
        || romkey_rom_size(524288u) != 0 || romkey_rom_size(5) != 0) { puts("FAIL sizes"); fails++; }

    uint8_t *d = malloc(sizeof rom);
    memcpy(d, file + 11, sizeof rom);
    romkey_decode(d, sizeof rom, 0, key, sizeof key);
    if (memcmp(d, rom, sizeof rom)) { puts("FAIL whole decode"); fails++; }
    if (!romkey_looks_like_kick(d)) { puts("FAIL looks like kick"); fails++; }

    /* in pieces, as the header is read first and the rest later */
    memcpy(d, file + 11, sizeof rom);
    for (uint32_t off = 0; off < sizeof rom; ) {
        uint32_t n = 1 + (uint32_t)(rand() % 5000);
        if (off + n > sizeof rom) n = sizeof rom - off;
        romkey_decode(d + off, n, off, key, sizeof key);
        off += n;
    }
    if (memcmp(d, rom, sizeof rom)) { puts("FAIL decode in pieces"); fails++; }

    /* a wrong key gives no Kickstart */
    memcpy(d, file + 11, 512);
    key[0] ^= 0x40;
    romkey_decode(d, 512, 0, key, sizeof key);
    if (romkey_looks_like_kick(d)) { puts("FAIL wrong key accepted"); fails++; }
    free(d);
    puts(fails ? "FAIL" : "PASS: Amiga Forever ROMs");
    return fails != 0;
}
