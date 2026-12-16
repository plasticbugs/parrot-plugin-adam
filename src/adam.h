// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// adam.h -- the Coleco ADAM as its Z80 sees it: the memory and its banks
// (the MIOC at port $7F), the ports, the video chip, the sound chip, the
// game controllers, a ColecoVision cartridge (a MegaCart too), the 64K
// memory expander and the Super Game Module's AY. It follows MAME 0.288's
// adam driver (src/mame/coleco/adam.cpp, BSD-3-Clause, by Curt Coder); no
// code was taken from it. ADAMnet (keyboard, drives, printer) is
// adamnet.h's: the Z80 meets it only in RAM and at port $20.
//
// One machine, in globals, as lib/z80 runs one CPU here.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "ay2sn/ay2sn.h"
#include "tms9918/tms.h"

#define ADAM_CLOCK    3579545       // the Z80: 7,159,090 Hz / 2
#define ADAM_FRAME_T  59736         // a frame: 262 lines of 228 cycles
#define ADAM_SN_WAIT_T 32           // the SN76489's READY wait (the 4 MB Hitchhiker's Guide's README)
#define ADAM_FIRST_F  57252         // the first vertical blank (F), from power on (MAME's)

// MIOC (port $7F): bits 0-1 the lower 32K, bits 2-3 the upper 32K
enum { LO_SMARTWRITER = 0, LO_INTERNAL_RAM, LO_RAM_EXPANSION, LO_OS7_RAM };
enum { HI_INTERNAL_RAM = 0, HI_ROM_EXPANSION, HI_RAM_EXPANSION, HI_CARTRIDGE };

typedef struct {
    // memory
    uint8_t *ram;                   // the 64K inside
    uint8_t *xram;                  // the 64K expander (NULL: none)
    const uint8_t *os7;             // the ColecoVision's BIOS, 8K
    const uint8_t *wp;              // SmartWriter, 32K (the boot ROM)
    const uint8_t *eos;             // EOS, 8K (over SmartWriter's top 8K while port $20 bit 1 is set)
    const uint8_t *cart;            // the cartridge, or NULL
    uint32_t cart_size;
    uint16_t cart_banks;            // 16K banks (a MegaCart has more than 2)
    uint16_t cart_bank;             // the bank at $C000
    uint16_t cart_hot;              // a MegaCart: reads from here to $FFFF pick the bank
    // the MIOC and port $20
    uint8_t mioc, an;
    bool game;                      // started by the cartridge reset (game mode)
    // video and sound
    tms_t vdp;
    ay2sn_sn_t sn;                  // the SN76489A as the program has written it
    bool sgm;                       // a Super Game Module's AY on ports $50-$52
    uint8_t ay[16], ay_latch;
    bool ay_on;
    uint32_t ay_env_restarts;
    // the controllers: COMMON0 (stick, left fire) and COMMON1 (keypad, right fire), as MAME's hand controller
    uint8_t joy[2];                 // bits 0-3 up right down left, 6 left fire: low = pressed
    uint8_t kpad[2];                // bits 0-3 the keypad's code (0xF none), 6 right fire: low = pressed
    bool ctrl[2];                   // a controller is plugged in (MAME's adam: only port 1)
    uint8_t common0, common1;       // the mode: port $80 keypad, $C0 joystick
    // the real ADAM's wait states, which MAME's adam leaves out: a cycle in
    // each opcode fetch (M1) and ADAM_SN_WAIT_T in each write to the SN76489
    // (its READY). Off: MAME's timing.
    uint8_t m1_wait;                // 0 or 1
    // time
    uint64_t t0;                    // cycles before the last reset (z80_total() counts from it)
    uint64_t next_f;                // the cycle of this frame's F
    uint64_t frame_end;             // the cycle of this frame's end (MAME's frame_done)
    uint32_t frames;
    uint64_t speech_t;              // (speech.c's)
} adam_t;

extern adam_t adam;

// the machine's own hooks, set by the plugin
extern void (*adam_net_reset)(bool game);       // the ADAM's reset (game: the cartridge's)
extern void (*adam_net_nodes_reset)(void);      // port $20 bit 0 from 1 to 0: the devices' reset
extern void (*adam_net_service)(uint64_t now);   // a few times a frame: the master 6801's turn
extern uint8_t (*adam_port_in)(uint8_t port, bool *taken);   // ports the board doesn't know (speech card)
extern void (*adam_port_out)(uint8_t port, uint8_t v);

void adam_init(void);                           // after setting the memory pointers
void adam_reset(bool game);                     // the computer reset (false) or the cartridge reset (true)
void adam_frame(void);                          // one frame: to frame_end
void adam_frame_held(void);                     // one frame with the Z80 held in reset
uint64_t adam_now(void);                        // cycles since power on
void adam_cart_set(const uint8_t *rom, uint32_t size);  // before adam_reset
void adam_remap(void);                          // the page tables from mioc, an, game and the banks
// the frame's sound bytes for the console (the SN76489 and, with sgm, the AY)
int adam_sound(ay2sn_t *snd, uint8_t out[AY2SN_OUT_MAX]);
#ifdef ADAM_HOST
#include <stdio.h>
extern FILE *adam_log;              // the Mac's: MIOC writes, MegaCart banks (NULL: none)
#endif
// for the tests: run to an absolute cycle, with the services on the way
void adam_run_to(uint64_t t);
