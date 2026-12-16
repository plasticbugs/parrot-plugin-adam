// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// keys.h -- a USB keyboard as the ADAM's: each key as the code the ADAM's
// keyboard sends for it, held back, joined and repeated as its keyboard
// does (keys.c has the table and the PC keys chosen). The codes go to
// adamnet.c's keyboard.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "cvusb_keys.h"

#define KEYS_MENU 0x100             // the plugin's own key: its menu

// A key went down or up: its codes sent. Returns KEYS_MENU for the
// plugin's menu key, or -1.
int keys_event(const cvkey_t *k);
// Once a TV frame while the ADAM runs: the codes of keys held long
// enough (an arrow waiting for a second, a key repeating).
void keys_frame(void);
void keys_reset(void);              // nothing held
