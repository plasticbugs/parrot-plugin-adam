// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// speech.c -- speech.h: the ADAM Speech Synthesizer card. Its SP0256A-AL2
// (sp0256.c) runs in step with the ADAM's Z80: before each access to its
// ports it's brought up to the Z80's cycle, so LRQ, which programs wait
// on, comes when it would. Its samples (9,286 a second, at the card's
// 3.12 MHz) wait in a ring until a list takes them, at the console's rate.
//
// The card (github.com/epearsoe/ADAM-Speech-Synthesizer, GPL-3.0: its
// manual and parts list were read, no code taken): $43 write an
// allophone, $44 read bit 0 (1 busy: the chip's LRQ, MAME's !lrq_r()),
// $45 write resets the chip. MAME 0.288 doesn't have the card.
#include "speech.h"

#include <string.h>

#include "adam.h"
#include "sp0256.h"

#define CHIP_HZ 3120000u
#define RING    4096u               // samples: about 0.44 s
#define GAIN    24                  // to a cartridge's loudness (porting.md, "How loud"); the DAC's knee rounds the peaks

static sp0256_t chip;
static bool card;
static const uint8_t *rom;
static uint64_t made;               // the chip's samples so far
static uint64_t t0;                 // the ADAM's cycle when the chip started
static int16_t ring[RING];
static uint32_t head, tail;         // made and taken, wrapping
static uint32_t frac;               // where the console's rate is between two of the chip's, << 16
static uint32_t quiet;              // lists since the chip last made a sound

// adam.c's port hooks
static uint8_t port_in(uint8_t port, bool *taken) {
    uint8_t v = 0;
    *taken = speech_in(port, adam_now(), &v);
    return v;
}

static void port_out(uint8_t port, uint8_t v) { speech_out(port, adam_now(), v); }

void speech_init(const uint8_t *al2_rom) {
    rom = al2_rom;
    card = rom != NULL;
    adam_port_in = port_in;
    adam_port_out = port_out;
    speech_reset();
}

void speech_reset(void) {
    sp0256_reset(&chip, rom);
    made = 0;
    t0 = adam_now();
    head = tail = frac = 0;
    quiet = 1000;
}

bool speech_card(void) { return card; }

void speech_run(uint64_t now) {
    if (!card || now < t0) return;
    const uint64_t due = (now - t0) * CHIP_HZ / SP0256_DIVIDER / ADAM_CLOCK;
    while (made < due) {
        static int16_t s[256];
        const int n = due - made > 256 ? 256 : (int)(due - made);
        sp0256_render(&chip, s, n);
        made += (uint64_t)n;
        for (int k = 0; k < n; k++) {
            if (head - tail >= RING) tail++;            // nobody takes them: the oldest go
            ring[head++ & (RING - 1)] = s[k];
            if (s[k]) quiet = 0;
        }
    }
    if (!speech_busy()) tail = head;                    // nothing to hear: not kept
}

bool speech_in(uint8_t port, uint64_t now, uint8_t *v) {
    if (!card || port != 0x44) return false;
    speech_run(now);
    *v = sp0256_lrq(&chip) ? 0 : 1;
    return true;
}

#ifdef SPEECH_LOG
#include <stdio.h>
#endif

bool speech_out(uint8_t port, uint64_t now, uint8_t v) {
#ifdef SPEECH_LOG
    fprintf(stderr, "speech: %.3f s port %02X %02X\n", (double)now / ADAM_CLOCK, port, v);
#endif
    if (!card || (port != 0x43 && port != 0x45)) return false;
    speech_run(now);
    if (port == 0x43) {
        sp0256_ald(&chip, v & 63);
        quiet = 0;
    } else {
        sp0256_reset(&chip, rom);
    }
    return true;
}

// talking, or not quiet for long: a gap between words keeps the samples going
bool speech_busy(void) { return card && (!chip.halted || quiet < 30); }

void speech_take(int16_t *s, int n, uint32_t rate_q8) {
    // the chip's samples for each of the console's: step of them, << 16
    const uint32_t step = (uint32_t)(((uint64_t)CHIP_HZ * 256u * 65536u) / ((uint64_t)SP0256_DIVIDER * rate_q8));
    bool any = false;
    for (int k = 0; k < n; k++) {
        // the mean of the chip's samples this one covers
        frac += step;
        const uint32_t m = frac >> 16;
        frac &= 0xFFFF;
        int32_t sum = 0, got = 0;
        for (uint32_t i = 0; i < m && tail != head; i++, got++) sum += ring[tail++ & (RING - 1)];
        int32_t v = got ? sum / got * GAIN : 0;
        s[k] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        any |= s[k] != 0;
    }
    if (!any && quiet < 1000) quiet++;
}
