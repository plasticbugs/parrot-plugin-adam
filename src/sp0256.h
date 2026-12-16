// license:BSD-3-Clause
// copyright-holders:Joseph Zbiciak,Tim Lindner
//
// sp0256.h -- the GI SP0256 speech chip, MAME 0.288's (sp0256.c). Its
// samples come at the chip's clock / 336 (3.12 MHz: 9,286 a second).
#pragma once
#include <stdint.h>

typedef struct {
    int rpt, cnt;                   // Repeat counter, Period down-counter.
    uint32_t per, rng;              // Period, Amplitude, Random Number Generator
    int amp;
    int16_t f_coef[6];              // F0 through F5.
    int16_t b_coef[6];              // B0 through B5.
    int16_t z_data[6][2];           // Time-delay data for the filter stages.
    uint8_t r[16];                  // The encoded register set.
    int interp;
} lpc12_t;

typedef struct {
    const uint8_t *rom;             // the chip's 2K (MAME's region at $1000)
    int sby;                        // Standby line state
    int silent;                     // Flag: SP0256 is silent.
    lpc12_t filt;                   // 12-pole filter
    int lrq;                        // Load ReQuest. 1: a load is taken (MAME's m_lrq)
    int ald;                        // Address LoaD.
    int pc;                         // Microcontroller's PC value.
    int stack;                      // Microcontroller's PC stack.
    int fifo_sel;                   // True when executing from FIFO.
    int halted;                     // True when CPU is halted.
    uint32_t mode;                  // Mode register.
    uint32_t page;                  // Page set by SETPAGE
    uint32_t fifo_head, fifo_tail, fifo_bitp;
    uint16_t fifo[64];
} sp0256_t;

#define SP0256_DIVIDER 336

void sp0256_reset(sp0256_t *s, const uint8_t *rom);
void sp0256_ald(sp0256_t *s, uint8_t data);       // an allophone (MAME's ald_w)
int sp0256_lrq(const sp0256_t *s);                // 1: it takes one now
void sp0256_render(sp0256_t *s, int16_t *out, int n);
