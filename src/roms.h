// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// roms.h -- the ADAM's system ROMs from MAME's adam.zip (roms.c).
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { ADAM_ROM_OS7 = 1, ADAM_ROM_WP = 2, ADAM_ROM_EOS = 4, ADAM_ROM_ALL = 7 };

// Each ROM found in the zip, by its CRC, into os7 (8K), wp (32K) and eos
// (8K); scratch16k is room for EOS's 16K chip while its first 8K is taken.
// Returns the ADAM_ROM_* bits of those found.
unsigned adam_roms_from_zip(const uint8_t *zip, uint32_t n, uint8_t *os7, uint8_t *wp, uint8_t *eos,
                            uint8_t *scratch16k);
// the first one missing, by MAME's name, or NULL
const char *adam_roms_missing(unsigned got);
// the SP0256A-AL2's own 2K ROM (sp0256-al2.bin, MAME's), by its CRC
bool adam_al2_ok(const uint8_t rom[0x800]);
