// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// adam.c -- the Coleco ADAM's Z80 side (adam.h). The memory map, the ports
// and the reset follow MAME 0.288's src/mame/coleco/adam.cpp (BSD-3-Clause,
// Curt Coder); the cartridge follows src/devices/bus/coleco/cartridge.
//
// The Z80 is lib/z80, MAME's, with the ADAM's memory as page tables: each
// 256-byte page points into the RAM, the ROMs or the cartridge, and the
// MIOC's writes repoint them. Only a MegaCart's last page (the bank switch)
// goes through a handler. MAME's ADAM has no wait states (adam.cpp leaves
// the SN76489's READY unconnected and sets no M1 wait), and by default
// neither has this one, so its cycles are MAME's. With adam.m1_wait, it
// has the real ADAM's: a cycle each M1 and ADAM_SN_WAIT_T each SN76489
// write. Programs timed on a real ADAM, like the 4 MB Hitchhiker's Guide's
// films (500 cycles a sample there, 364 in MAME), need them.
#include "adam.h"

#include <stdio.h>
#include <string.h>

#include "pcm.h"
#include "z80/z80.h"

adam_t adam;
void (*adam_net_reset)(bool game);
void (*adam_net_nodes_reset)(void);
void (*adam_net_service)(uint64_t now);
uint8_t (*adam_port_in)(uint8_t port, bool *taken);
void (*adam_port_out)(uint8_t port, uint8_t v);

// the master 6801 looks at its blocks this often (adamnet.c)
#ifndef ADAM_SERVICE_T
#define ADAM_SERVICE_T (ADAM_FRAME_T / 16)
#endif
static uint64_t next_service;

static const uint8_t ff_page[256] = {
#define F8 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF
#define F64 F8, F8, F8, F8, F8, F8, F8, F8
    F64, F64, F64, F64};
static uint8_t sink[256];           // writes to ROM go here

static uint8_t mem_rd(uint16_t a);
static void mem_wr(uint16_t a, uint8_t v);
static uint8_t io_in(uint16_t port);
static void io_out(uint16_t port, uint8_t v);

#define Z80_CPUS 1
#define Z80_RD(cpu, a) mem_rd(a)
#define Z80_WR(cpu, a, d) mem_wr(a, d)
#define Z80_IN(cpu, port) io_in(port)
#define Z80_OUT(cpu, port, d) io_out(port, d)
#define Z80_M1_WAIT(cpu, a) adam.m1_wait
#include "z80/z80.c"

uint64_t adam_now(void) { return adam.t0 + z80_total(0); }

static int beam(void *ctx) {
    (void)ctx;
    return tms_lines_by(adam_now(), adam.next_f);
}

// ---- memory ---------------------------------------------------------------------------------
static inline void map(int p, const uint8_t *rd, uint8_t *wr) {
    z80_rd_page[0][p] = rd;
    z80_wr_page[0][p] = wr;
}

static bool megacart(void) { return adam.cart && adam.cart_banks > 2; }

// a cartridge page at $8000-$FFFF (MAME's std.cpp and megacart.cpp)
static void map_cart(int p) {
    if (!adam.cart) {
        map(p, ff_page, sink);
        return;
    }
    if (!megacart()) {
        const uint32_t off = (uint32_t)(p - 0x80) << 8;
        map(p, off < adam.cart_size ? adam.cart + off : ff_page, sink);
        return;
    }
    if (p == 0xFF) {
        map(p, NULL, NULL);         // the bank switch: mem_rd and mem_wr
        return;
    }
    const uint32_t bank = p < 0xC0 ? adam.cart_banks - 1u : adam.cart_bank;
    map(p, adam.cart + (bank << 14) + ((uint32_t)(p & 0x3F) << 8), sink);
}

static bool hi_is_cart(void) {
    const int hi = (adam.mioc >> 2) & 3;
    return hi == HI_CARTRIDGE || (hi == HI_RAM_EXPANSION && adam.game);
}

void adam_remap(void) {
    uint8_t *xb = adam.xram;
    for (int p = 0; p < 0x80; p++) {
        switch (adam.mioc & 3) {
        case LO_SMARTWRITER:
            if (p >= 0x60 && (adam.an & 2)) map(p, adam.eos + ((p - 0x60) << 8), sink);
            else map(p, adam.wp + (p << 8), sink);
            break;
        case LO_INTERNAL_RAM: map(p, adam.ram + (p << 8), adam.ram + (p << 8)); break;
        case LO_RAM_EXPANSION:
            if (xb) map(p, xb + (p << 8), xb + (p << 8));
            else map(p, ff_page, sink);
            break;
        default:
            if (p < 0x20) map(p, adam.os7 + (p << 8), sink);
            else map(p, adam.ram + (p << 8), adam.ram + (p << 8));
            break;
        }
    }
    for (int p = 0x80; p < 0x100; p++) {
        switch ((adam.mioc >> 2) & 3) {
        case HI_INTERNAL_RAM: map(p, adam.ram + (p << 8), adam.ram + (p << 8)); break;
        case HI_ROM_EXPANSION: map(p, ff_page, sink); break;
        case HI_RAM_EXPANSION:
            if (adam.game) map_cart(p);
            else if (xb) map(p, xb + (p << 8), xb + (p << 8));
            else map(p, ff_page, sink);
            break;
        default: map_cart(p); break;
        }
    }
}

#ifdef ADAM_HOST
FILE *adam_log;
#define ALOG(...) do { if (adam_log) fprintf(adam_log, __VA_ARGS__); } while (0)
#else
#define ALOG(...) ((void)0)
#endif

// a MegaCart's bank: an access in its hot zone, at the top of $FF00-$FFFF
static void bank_at(uint16_t a, bool write) {
    if (a < adam.cart_hot) return;
    const uint16_t b = (uint16_t)(a & (adam.cart_banks - 1u));
    (void)write;
    ALOG("%llu bank %u by %s %04X\n", (unsigned long long)adam_now(), b, write ? "write" : "read", a);
    if (b == adam.cart_bank) return;
    adam.cart_bank = b;
    for (int p = 0xC0; p < 0xFF; p++) map_cart(p);
}

// only a MegaCart's last page comes here
static uint8_t mem_rd(uint16_t a) {
    if (hi_is_cart() && megacart() && a >= 0xC000) {
        bank_at(a, false);
        return adam.cart[((uint32_t)adam.cart_bank << 14) + (a - 0xC000u)];
    }
    return 0xFF;
}

// A write there banks too. MAME's MegaCart banks on reads only; a real
// MegaCart sees the address either way, and some programs bank with a
// write (the 4 MB Hitchhiker's Guide's README says "reading/writing").
static void mem_wr(uint16_t a, uint8_t v) {
    (void)v;
    if (hi_is_cart() && megacart() && a >= 0xC000) bank_at(a, true);
}

void adam_cart_set(const uint8_t *rom, uint32_t size) {
    adam.cart = rom;
    adam.cart_size = size;
    adam.cart_banks = (uint16_t)((size + 0x3FFF) >> 14);
    adam.cart_bank = 0;
    // MAME's MegaCart picks a bank with a read of $FFC0-$FFFF. A cart with
    // more than 64 banks picks with the top `banks` bytes ($FF00 for 256),
    // which gives the same banks as MAME's for the addresses MAME knows.
    const uint32_t hot = adam.cart_banks > 64 ? adam.cart_banks : 64;
    adam.cart_hot = (uint16_t)(0x10000u - hot);
}

// ---- the ports ------------------------------------------------------------------------------
static uint8_t ctrl_read(int n) {
    if (!adam.ctrl[n]) return 0xFF;
    uint8_t d = 0x7F;
    if (!adam.common0) d &= adam.joy[n];
    if (!adam.common1) d &= adam.kpad[n];
    return d;
}

static void adamnet_w(uint8_t v) {
    const uint8_t was = adam.an;
    adam.an = v;
    if ((was & 1) && !(v & 1) && adam_net_nodes_reset) adam_net_nodes_reset();
    if (((was ^ v) & 2) && (adam.mioc & 3) == LO_SMARTWRITER) adam_remap();
}

static uint8_t io_in(uint16_t port16) {
    const uint8_t port = (uint8_t)port16;
    switch (port >> 5) {
    case 1: return adam.an & 0x0F;
    case 3: return adam.mioc & 0x0F;
    case 5:
        if (port & 1) {
            const uint8_t s = tms_read_status(&adam.vdp);
            z80_set_nmi(0, tms_irq(&adam.vdp));
            return s;
        }
        return tms_read_data(&adam.vdp);
    case 7: return ctrl_read((port >> 1) & 1);
    default: break;
    }
    if (adam.sgm && port == 0x52) {
        static const uint8_t mask[16] = {0xff, 0x0f, 0xff, 0x0f, 0xff, 0x0f, 0x1f, 0xff,
                                         0x1f, 0x1f, 0x1f, 0xff, 0xff, 0x0f, 0xff, 0xff};
        return adam.ay_on ? (uint8_t)(adam.ay[adam.ay_latch] & mask[adam.ay_latch]) : 0xFF;
    }
    if (adam_port_in) {
        bool taken = false;
        const uint8_t v = adam_port_in(port, &taken);
        if (taken) return v;
    }
    return 0;                       // MAME's iorq_r: nothing there reads 0
}

static void io_out(uint16_t port16, uint8_t v) {
    const uint8_t port = (uint8_t)port16;
    switch (port >> 5) {
    case 1: adamnet_w(v); return;
    case 3:
        ALOG("%llu mioc %02X\n", (unsigned long long)adam_now(), v);
        adam.mioc = v;
        adam_remap();
        return;
    case 4: adam.common0 = 1; adam.common1 = 0; return;    // the keypads
    case 5:
        if (port & 1) {
            tms_write_ctrl(&adam.vdp, v);
            z80_set_nmi(0, tms_irq(&adam.vdp));
        } else {
            tms_write_data(&adam.vdp, v);
        }
        return;
    case 6: adam.common0 = 0; adam.common1 = 1; return;    // the sticks
    case 7:
        if (adam.m1_wait) z80_adjust_icount(0, -ADAM_SN_WAIT_T);
        ay2sn_sn_write(&adam.sn, v);
        pcm_sn(adam_now(), &adam.sn);
        return;
    default: break;
    }
    if (adam.sgm && port == 0x50) {
        adam.ay_on = (v >> 4) == 0;
        if (adam.ay_on) adam.ay_latch = v & 15;
        return;
    }
    if (adam.sgm && port == 0x51) {
        if (adam.ay_on) {
            adam.ay[adam.ay_latch] = v;
            if (adam.ay_latch == 13) adam.ay_env_restarts++;
            if (adam.ay_latch >= 7 && adam.ay_latch <= 10) pcm_ay(adam_now(), adam.ay);
        }
        return;
    }
    if (adam_port_out) adam_port_out(port, v);
}

// ---- reset and time -------------------------------------------------------------------------
void adam_init(void) {
    memset(sink, 0, sizeof sink);
    z80_start(0);
    z80_reset(0);
    adam.t0 = 0;
    tms_reset(&adam.vdp);
    adam.vdp.beam = beam;
    ay2sn_sn_reset(&adam.sn);
    memset(adam.ay, 0, sizeof adam.ay);
    adam.ay_latch = 0;
    adam.ay_on = false;
    adam.ay_env_restarts = 0;
    for (int n = 0; n < 2; n++) {
        adam.joy[n] = 0xFF;
        adam.kpad[n] = 0xFF;
    }
    adam.common0 = adam.common1 = 1;
    adam.next_f = ADAM_FIRST_F;
    adam.frame_end = ADAM_FRAME_T;
    adam.frames = 0;
    next_service = ADAM_SERVICE_T;
    // the RAM as MAME's ADAM has it at power on
    memset(adam.ram, 0xFF, 0x10000);
    if (adam.xram) memset(adam.xram, 0xFF, 0x10000);
    adam_reset(false);
}

// MAME's mioc_reset: the computer reset leaves SmartWriter and the RAM's
// top half in; the cartridge reset OS7, the RAM and the cartridge.
void adam_reset(bool game) {
    adam.t0 += z80_total(0);
    adam.game = game;
    adam.mioc = game ? (uint8_t)(HI_CARTRIDGE << 2 | LO_OS7_RAM) : 0;
    adam.an = 0;
    adam.cart_bank = 0;
    adam_remap();
    z80_reset(0);
    z80_set_nmi(0, 0);
    z80_set_nmi(0, tms_irq(&adam.vdp));
    if (adam_net_reset) adam_net_reset(game);
    pcm_reset();
}

void adam_run_to(uint64_t t) {
    for (;;) {
        const uint64_t now = adam_now();
        if (now >= t) return;
        const uint64_t stop = t < next_service ? t : next_service;
        z80_run(0, (int)(stop - now));
        if (adam_now() >= next_service) {
            if (adam_net_service) adam_net_service(adam_now());
            next_service += ADAM_SERVICE_T;
        }
    }
}

// one frame with the Z80 and the master held in reset (MAME's reset
// switches while pressed): only the video chip goes on
void adam_frame_held(void) {
    adam.t0 = adam.next_f - z80_total(0);
    tms_vblank(&adam.vdp);
    adam.next_f += ADAM_FRAME_T;
    adam.t0 = adam.frame_end - z80_total(0);
    adam.frame_end += ADAM_FRAME_T;
    next_service = adam_now() + ADAM_SERVICE_T;
}

void adam_frame(void) {
    adam_run_to(adam.next_f);
    tms_vblank(&adam.vdp);
    adam.next_f += ADAM_FRAME_T;
    z80_set_nmi(0, tms_irq(&adam.vdp));
    adam_run_to(adam.frame_end);
    adam.frame_end += ADAM_FRAME_T;
    adam.frames++;
}

int adam_sound(ay2sn_t *snd, uint8_t out[AY2SN_OUT_MAX]) {
    ay2sn_voice_t v[3];
    ay2sn_noise_t noise;
    ay2sn_sn_in(&adam.sn, v, &noise);
    const ay2sn_in_t in = {adam.sgm ? adam.ay : NULL, adam.ay_env_restarts, v, 3, &noise};
    return ay2sn_frame(snd, &in, out);
}
