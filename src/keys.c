// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// keys.c -- keys.h. The ADAM's keyboard sends a code for each key that
// goes down (its own 6801 works it out): ASCII for the characters, the
// control codes with CONTROL, and codes of its own from $80 for the keys
// a PC hasn't got. The codes, when they're sent and how they repeat are
// the ADAM keyboard's, measured in MAME 0.288 with its ROM (and the same as
// Coleco's table); the PC keys for the ADAM's own are MAME's
// (src/devices/bus/adamnet/kb.cpp).
//
// A character key sends the character the PC keyboard types (Shift as the
// PC has it), so every key's label means what it says. Caps Lock is LOCK
// for the letters only: the ADAM's LOCK shifts every key, which on a PC
// keyboard would turn 1 into !.
//
// An arrow (or HOME) waits 100 ms for a second: two arrows together send
// a diagonal, HOME and an arrow the arrow's HOME code.
#include "keys.h"

#include <string.h>

#include "adamnet.h"

// HID usages (USB HID Usage Tables, Keyboard page)
enum {
    U_ENTER = 0x28, U_ESC = 0x29, U_BKSP = 0x2A, U_TAB = 0x2B, U_SPACE = 0x2C, U_CAPS = 0x39,
    U_F1 = 0x3A, U_F6 = 0x3F, U_F7 = 0x40, U_F8 = 0x41, U_F9 = 0x42, U_F10 = 0x43,
    U_INSERT = 0x49, U_HOME = 0x4A, U_PGUP = 0x4B, U_DELETE = 0x4C, U_END = 0x4D, U_PGDN = 0x4E,
    U_RIGHT = 0x4F, U_LEFT = 0x50, U_DOWN = 0x51, U_UP = 0x52,
    U_KP_ENTER = 0x58,
};

// The ADAM's codes for its own keys, unshifted (shifted: + 8)
enum {
    A_HOME = 0x80, A_SMART1 = 0x81,     // I-VI: 0x81-0x86
    A_WILDCARD = 0x90, A_UNDO = 0x91, A_MOVE = 0x92, A_STORE = 0x93,
    A_INSERT = 0x94, A_PRINT = 0x95, A_CLEAR = 0x96, A_DELETE = 0x97,
    A_UP = 0xA0,                        // RIGHT, DOWN, LEFT: 0xA1-0xA3; with CONTROL 0xA4-0xA7
    A_DIAG = 0xA8,                      // UP+RIGHT, RIGHT+DOWN, DOWN+LEFT, LEFT+UP: 0xA8-0xAB
    A_HOME_ARROW = 0xAC,                // HOME with UP, RIGHT, DOWN, LEFT: 0xAC-0xAF
    A_BS = 0x08, A_TAB = 0x09, A_SHIFT_TAB = 0xB9, A_RETURN = 0x0D, A_ESC = 0x1B, A_CTRL_DELETE = 0x7F,
};

// times in microseconds, a TV frame each keys_frame()
#define FRAME_US     16683
#define HOLD_US      100000         // an arrow or HOME waits this long for a second key
#define REPEAT_US    560000         // a key held this long repeats...
#define REPEAT_N_US  45000          // ...this often
#define ARROW_US     520000         // an arrow: two codes this often
#define ARROW_N_US   91000

static bool lock;                   // the ADAM's LOCK: capitals

// the arrow or HOME waiting for a second key (0-3 an arrow, 4 HOME; -1 none)
static int wait_dir = -1;
static uint32_t wait_us;
// the key that repeats
static uint8_t rep_usage;
static int rep_code = -1;
static bool rep_arrow;
static uint32_t rep_us, rep_next;

static int arrow_of(uint8_t u) {
    switch (u) {
    case U_UP: return 0;
    case U_RIGHT: return 1;
    case U_DOWN: return 2;
    case U_LEFT: return 3;
    default: return -1;
    }
}

static void send(int code) {
    if (code >= 0) adamnet_key((uint8_t)code);
}

static void repeat_from(uint8_t usage, int code, bool arrow) {
    rep_usage = usage;
    rep_code = code;
    rep_arrow = arrow;
    rep_us = 0;
    rep_next = arrow ? ARROW_US : REPEAT_US;
}

// the arrow or HOME that waited, sent alone
static void wait_flush(void) {
    if (wait_dir < 0) return;
    send(wait_dir == 4 ? A_HOME : A_UP + wait_dir);
    wait_dir = -1;
}

// a character key's code (-1: none)
static int char_code(const cvkey_t *k, bool shift, bool ctrl) {
    char c = k->ascii;
    if (!c) return -1;
    if (ctrl) {
        if (c >= 'a' && c <= 'z') return c - 'a' + 1;
        if (c >= 'A' && c <= 'Z') return c - 'A' + 1;
        switch (c) {
        case '2': case '@': return 0x00;
        case '6': return 0x1F;
        case '^': return 0x1E;
        case '[': case '{': return 0x1B;
        case ']': case '}': return 0x1D;
        case '\\': case '|': return 0x1C;
        default: return (unsigned char)c;
        }
    }
    if (lock && !shift && c >= 'a' && c <= 'z') c = (char)(c - 32);
    return (unsigned char)c;
}

int keys_event(const cvkey_t *k) {
    const uint8_t u = k->usage;
    if (!k->down) {
        if (u == rep_usage) {
            rep_usage = 0;
            rep_code = -1;
        }
        return -1;
    }
    if (u == U_F10) return KEYS_MENU;
    if (u == U_CAPS) {
        lock = !lock;
        return -1;
    }
    const bool shift = k->mods & CVKEY_SHIFT, ctrl = k->mods & CVKEY_CTRL;
    const int dir = arrow_of(u);
    if (dir >= 0) {
        if (ctrl) {                                 // never held back, never joined
            wait_flush();
            send(A_UP + 4 + dir);
            repeat_from(u, A_UP + 4 + dir, true);
            return -1;
        }
        if (wait_dir == 4) {                        // HOME and an arrow
            wait_dir = -1;
            send(A_HOME_ARROW + dir);
            rep_code = -1;
            return -1;
        }
        if (wait_dir >= 0 && ((wait_dir + 1) & 3) == dir) {         // clockwise pair: UP+RIGHT...
            wait_dir = -1;
            send(A_DIAG + (dir + 3) % 4);
            repeat_from(u, A_UP + dir, true);       // a diagonal repeats as its second arrow
            return -1;
        }
        if (wait_dir >= 0 && ((dir + 1) & 3) == wait_dir) {         // the other way round
            wait_dir = -1;
            send(A_DIAG + dir);
            repeat_from(u, A_UP + dir, true);
            return -1;
        }
        wait_flush();
        wait_dir = dir;
        wait_us = 0;
        repeat_from(u, A_UP + dir, true);
        return -1;
    }
    wait_flush();
    int code = -1;
    bool repeats = true;
    const int sh = shift ? 8 : 0;
    if (u >= U_F1 && u <= U_F6) {
        code = A_SMART1 + (u - U_F1) + (ctrl ? 0 : sh);
        repeats = false;
    } else {
        switch (u) {
        case U_F9:                                  // HOME: waits for an arrow
            wait_dir = 4;
            wait_us = 0;
            rep_code = -1;
            return -1;
        case U_F7: code = A_WILDCARD; break;
        case U_F8: code = A_UNDO; break;
        case U_INSERT: code = A_MOVE; break;
        case U_HOME: code = A_STORE; break;
        case U_DELETE: code = A_INSERT; break;
        case U_END: code = A_PRINT; break;
        case U_PGUP: code = A_CLEAR; break;
        case U_PGDN: code = A_DELETE; break;
        case U_ESC: code = A_ESC; break;
        case U_ENTER:
        case U_KP_ENTER: code = A_RETURN; break;
        case U_BKSP: code = A_BS; break;
        case U_SPACE: code = ' '; break;
        case U_TAB: code = shift && !ctrl ? A_SHIFT_TAB : A_TAB; break;
        default: code = char_code(k, shift, ctrl); break;
        }
        if (code >= A_WILDCARD && code <= A_DELETE) {   // the word processor's keys
            repeats = false;
            if (ctrl) code = code == A_DELETE ? A_CTRL_DELETE : code;
            else code += sh;
        }
    }
    if (code < 0) return -1;
    send(code);
    if (repeats) repeat_from(u, code, false);
    else rep_code = -1;
    return -1;
}

void keys_frame(void) {
    if (wait_dir >= 0 && (wait_us += FRAME_US) >= HOLD_US) wait_flush();
    if (rep_code < 0) return;
    rep_us += FRAME_US;
    if (rep_us < rep_next) return;
    rep_next += rep_arrow ? ARROW_N_US : REPEAT_N_US;
    send(rep_code);
    if (rep_arrow) send(rep_code);                  // an arrow: two codes 8 ms apart
}

void keys_reset(void) {
    wait_dir = -1;
    rep_usage = 0;
    rep_code = -1;
}
