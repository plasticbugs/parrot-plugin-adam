// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// page.c -- page.h: text mode, names at $0800, patterns at $0000. The font
// is the SDK's cvfont (6x8, its 6 columns in bits 7-2, as text mode
// draws them); characters 128 and up are the same glyphs inverted, for the
// bar on the line picked.
#include "page.h"

#include <string.h>

#include "cvfont.h"

#define NAMES 0x0800

void page_init(tms_t *t) {
    tms_reset(t);
    for (int c = 32; c < 127; c++)
        for (int r = 0; r < 8; r++) {
            const uint8_t g = cvfont[c - 32][r];
            t->vram[c * 8 + r] = g;
            t->vram[(c + 128) * 8 + r] = (uint8_t)(~g & 0xFC);
        }
    const uint8_t regs[8] = {0x00, 0xD0, NAMES >> 10, 0x00, 0x00, 0x00, 0x00, 0xF4};
    for (int r = 0; r < 8; r++) {
        tms_write_ctrl(t, regs[r]);
        tms_write_ctrl(t, (uint8_t)(0x80 | r));
    }
    page_clear(t);
    // everything marked: tms_reset did, and the font went in by hand
    memset(t->dirty, 0xFF, sizeof t->dirty);
}

void page_clear(tms_t *t) {
    for (int i = 0; i < PAGE_COLS * PAGE_ROWS; i++)
        if (t->vram[NAMES + i] != ' ') {
            t->vram[NAMES + i] = ' ';
            t->dirty[(NAMES + i) >> 11] |= 1u << ((NAMES + i) >> 6 & 31);
        }
}

void page_text(tms_t *t, int row, int col, const char *s, int hi) {
    if (row < 0 || row >= PAGE_ROWS) return;
    for (int c = col; c < PAGE_COLS; c++) {
        int ch = *s ? (unsigned char)*s++ : ' ';
        if (ch < 32 || ch > 126) ch = '?';
        if (hi) ch += 128;
        const int a = NAMES + row * PAGE_COLS + c;
        if (t->vram[a] != ch) {
            t->vram[a] = (uint8_t)ch;
            t->dirty[a >> 11] |= 1u << (a >> 6 & 31);
        }
    }
}
