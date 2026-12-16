// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// adamnet.h -- ADAMnet at the device-command level: what the ADAM's master
// 6801 does for the Z80, in C. The Z80 talks to it only through RAM: a
// processor control block (PCB, at $FEC0 after a net reset) and a device
// control block (DCB) for each device, which the master looks at and
// answers. Here the keyboard, two disk drives, a data pack drive and the
// printer answer as their 6801s would, from the plugin's buffers: the
// disk images in PSRAM, the keys from the USB keyboard.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define ADAMNET_DRIVES 2

void adamnet_init(void);                        // the hooks into adam.c; drives empty
// an ADAM key code (keys.h), as the keyboard sends it (it keeps 21)
void adamnet_key(uint8_t code);
void adamnet_key_ascii(char c);                 // for the tests: a character typed
int adamnet_keys_waiting(void);
// a disk image in drive d (0 or 1): a .dsk, its sectors in the drive's
// interleave (adamnet.c). writable false: the drive answers write protected.
void adamnet_disk_insert(int d, uint8_t *img, uint32_t size, bool writable);
void adamnet_disk_eject(int d);
// a data pack (.ddp, 256K, its 1K blocks in order) in the tape drive
void adamnet_tape_insert(uint8_t *img, uint32_t size, bool writable);
void adamnet_tape_eject(void);
// the image's 512-byte sectors written since: the next one at or after
// *from, its mark cleared (-1: none). d 0, 1 the drives, 2 the tape.
int adamnet_dirty_next(int d, uint32_t *from);
int adamnet_dirty_count(int d);
// true: the cartridge's reset resets the master too, as MAME has it (for
// the compares with MAME; adamnet.c's reset() says why it doesn't here)
extern bool adamnet_mame_reset;
// what the printer was given (its last characters, for the tests)
extern char adamnet_printed[256];
extern uint32_t adamnet_printed_n;

// counts for the note and the tests
typedef struct {
    uint32_t pcb_cmds, dcb_cmds, reads, writes, keys, errors;
} adamnet_stats_t;
extern adamnet_stats_t adamnet_stats;

// the Mac's: a line for each command (NULL: none)
#ifdef ADAM_HOST
extern FILE *adamnet_log;
void adamnet_report(FILE *f);
void adamnet_input(const char *name, unsigned v);
#endif
