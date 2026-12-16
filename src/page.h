// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// page.h -- the plugin's own screen: 40 columns of the SDK's 6x8 font in
// the video chip's text mode, kept in a tms_t of its own, so the mirror
// sends it to the console as it sends the ADAM's (main.c switches which).
#pragma once
#include <stdint.h>

#include "tms9918/tms.h"

#define PAGE_COLS 40
#define PAGE_ROWS 24

void page_init(tms_t *t);                       // text mode, the font, white on dark blue
void page_clear(tms_t *t);
// row's text from column col (to the row's end), inverted with hi (the bar)
void page_text(tms_t *t, int row, int col, const char *s, int hi);
