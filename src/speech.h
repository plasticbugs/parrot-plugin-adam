// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// speech.h -- the ADAM Speech Synthesizer card (R.E. Pearson, 2023): a
// General Instrument SP0256A-AL2 on ports $43 (write: an allophone, 0-63),
// $44 (read: bit 0 set while the chip can't take one) and $45 (write:
// reset). The chip is sp0256.c, MAME's; its samples go to the console as
// samples (main.c's lists back to back), so they're heard only while it
// talks. Without the chip's ROM (sp0256-al2.bin, 2K) there is no card:
// the ports read 0, as MAME's empty ADAM has them, and programs go on.
#pragma once
#include <stdbool.h>
#include <stdint.h>

void speech_init(const uint8_t *al2_rom);   // NULL: no card. Its ports hooked into adam.c
void speech_reset(void);
bool speech_card(void);
// The ports, at the ADAM's cycle now: true when the card answers
bool speech_in(uint8_t port, uint64_t now, uint8_t *v);
bool speech_out(uint8_t port, uint64_t now, uint8_t v);
// The chip run to the ADAM's cycle now (its samples kept for the lists)
void speech_run(uint64_t now);
// True while the chip talks, or has samples the console hasn't played
bool speech_busy(void);
// n samples at the console's rate (rate_q8: samples a second << 8), the
// chip's taken off as they go; silence past what it has made
void speech_take(int16_t *s, int n, uint32_t rate_q8);
