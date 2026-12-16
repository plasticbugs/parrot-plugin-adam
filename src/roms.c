// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// roms.c -- the ADAM's system ROMs out of MAME's adam.zip, found by their
// CRCs from MAME 0.288's adam.cpp, whatever the zip names them.
#include "roms.h"

#include <string.h>

#include "swzip.h"

#define CRC_OS7  0x3aa93ef3u        // os7.u2: the ColecoVision BIOS, 8K
#define CRC_WP   0x58d86a2au        // wp_r80.rom: SmartWriter, 32K
#define CRC_EOS  0xef6403c5u        // eos 6 rev 57 08dd.u22: 16K, EOS in its first 8K
#define CRC_EOS8 0x05a37a34u        // the same 8K alone (the eos.rom some sets have)

unsigned adam_roms_from_zip(const uint8_t *zip, uint32_t n, uint8_t *os7, uint8_t *wp, uint8_t *eos,
                            uint8_t *scratch16k) {
    unsigned got = 0;
    swzip_entry_t e;
    for (int i = 0; swzip_entry(zip, n, i, &e); i++) {
        if (e.crc == CRC_OS7 && e.usize == 0x2000 && swzip_read(&e, os7)) got |= ADAM_ROM_OS7;
        else if (e.crc == CRC_WP && e.usize == 0x8000 && swzip_read(&e, wp)) got |= ADAM_ROM_WP;
        else if (e.crc == CRC_EOS8 && e.usize == 0x2000 && swzip_read(&e, eos)) got |= ADAM_ROM_EOS;
        else if (e.crc == CRC_EOS && e.usize == 0x4000 && !(got & ADAM_ROM_EOS) && swzip_read(&e, scratch16k)) {
            memcpy(eos, scratch16k, 0x2000);
            got |= ADAM_ROM_EOS;
        }
    }
    return got;
}

static uint32_t crc32(const uint8_t *p, uint32_t n) {
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xEDB88320u & -(c & 1));
    }
    return ~c;
}

bool adam_al2_ok(const uint8_t rom[0x800]) { return crc32(rom, 0x800) == 0xb504ac15u; }

const char *adam_roms_missing(unsigned got) {
    if (!(got & ADAM_ROM_WP)) return "wp_r80.rom";
    if (!(got & ADAM_ROM_EOS)) return "eos 6 rev 57";
    if (!(got & ADAM_ROM_OS7)) return "os7.u2";
    return NULL;
}
