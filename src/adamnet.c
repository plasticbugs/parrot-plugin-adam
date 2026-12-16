// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// adamnet.c -- adamnet.h: the ADAM's master 6801 and its devices, as the
// Z80 sees them through memory.
//
// The PCB (processor control block) is 4 bytes, at $FEC0 after the
// master's reset: its command and answer, its own address, and how many
// DCBs follow it (0-255, the addresses wrapping at $FFFF). A DCB (device
// control block) is 21 bytes:
//
//   +0      a command in the low 4 bits (bit 7 clear): 1 status, 2 reset,
//           3 write, 4 read; the master's answer in its place
//   +1, +2  the buffer's address        +3, +4  its length
//   +5..+8  the block number (the drives use the low 16 bits)
//   +14,+15 tries left before an error is written (0: at once; $FFFF:
//           never, the command is tried again on each pass)
//   +16     the device (its low 4 bits)
//   +17..+20  a status command's answer: the device's longest message,
//           its kind (bit 0: blocks) and its status
//
// The answers: $80 done; $8C no data (the keyboard: no key yet); $9B no
// answer (no such device, or busy); $E0 a block's length isn't the
// device's; $E1 too long for a character device; $E2 no such command.
//
// The master reads and writes the ADAM's own 64K while the Z80 runs (DMA),
// whatever the Z80's memory map has in place of it then (MAME's
// m_ram->pointer()[m_ba]). Here it looks at the PCB and every DCB 16 times
// a frame (adam.c's adam_net_service) and does each new command at once:
// EOS waits only for the answer, so a disk block comes in a millisecond
// where the ADAM's drive takes from 0.2 to 1.3 seconds. The devices are
// the ones MAME 0.288's ADAM has: the keyboard (1), the printer (2), two
// disk drives (4 and 5) and the data pack drive (8). What each command
// answers is the master's ROM's and MAME's devices', each one measured in
// MAME with the ADAM's own ROMs.
#include "adamnet.h"

#include <string.h>

#include "adam.h"

#define PCB_RESET_AT 0xFEC0
#define DCB_SIZE     21
#define KEYS_MAX     21             // the keyboard's buffer: more are lost
// the master starts answering 0.39 s after its reset
#define START_T      ((uint64_t)ADAM_CLOCK * 39 / 100)

#define ST_DONE     0x80
#define ST_NACK     0x86            // a write the device won't take
#define ST_NODATA   0x8C            // a read with nothing to read
#define ST_TIMEOUT  0x9B            // no answer
#define ST_BLOCKLEN 0xE0
#define ST_CHARLEN  0xE1
#define ST_BADCMD   0xE2

enum { CMD_STATUS = 1, CMD_RESET = 2, CMD_WRITE = 3, CMD_READ = 4 };
enum { NODE_KB = 1, NODE_PRN = 2, NODE_DISK1 = 4, NODE_DISK2 = 5, NODE_TAPE = 8 };
// a drive's status (the low 4 bits of a status command's +20)
enum { MS_OK = 0, MS_NOT_FOUND = 2, MS_NO_MEDIA = 3, MS_PROTECTED = 5 };

adamnet_stats_t adamnet_stats;
char adamnet_printed[256];
uint32_t adamnet_printed_n;
#ifdef ADAM_HOST
FILE *adamnet_log;
#define LOG(...) do { if (adamnet_log) fprintf(adamnet_log, __VA_ARGS__); } while (0)
#else
#define LOG(...) ((void)0)
#endif

typedef struct {
    uint8_t *img;
    uint32_t size;                  // bytes
    bool in, writable;
    bool stuck;                     // read with no disk: no answer until one goes in
    uint8_t st;                     // MS_*: the last command's
    uint32_t dirty[(0x200000 / 512) / 32];  // 512-byte sectors written since: up to 2 MB
    uint32_t ndirty;
} medium_t;

static medium_t media[3];           // the two drives, the data pack

static uint16_t pcb;
static enum { WAIT1, WAIT2, RUN, PAUSED } state;
static uint64_t start_at;           // the ADAM's cycle the master starts answering
static uint8_t keys[32];
static uint8_t key_head, key_tail;

// ---- the Z80's memory ------------------------------------------------------------------------
static inline uint8_t rd(uint16_t a) { return adam.ram[a]; }
static inline void wr(uint16_t a, uint8_t v) { adam.ram[a] = v; }
static inline uint16_t rd16(uint16_t a) { return (uint16_t)(rd(a) | rd((uint16_t)(a + 1)) << 8); }
static inline void wr16(uint16_t a, uint16_t v) {
    wr(a, (uint8_t)v);
    wr((uint16_t)(a + 1), (uint8_t)(v >> 8));
}

// ---- the media -------------------------------------------------------------------------------
// A disk image keeps the 8-sector interleave of the ADAM's drives
// (MAME's formats/adam_dsk.cpp): the drive's sector k is the image's
// k ^ ((k & 1) << 2), so block b is the image's sectors 8(b/4) + {0,2,4,6}
// and {5,7,1,3}[b%4]. A data pack's blocks are in order.
static uint32_t sector_of(int m, uint32_t k) { return m < 2 ? k ^ ((k & 1) << 2) : k; }

static void mark(medium_t *md, uint32_t s) {
    if (s / 32 >= sizeof md->dirty / 4) return;
    const uint32_t bit = 1u << (s & 31);
    if (!(md->dirty[s / 32] & bit)) {
        md->dirty[s / 32] |= bit;
        md->ndirty++;
    }
}

static bool block_in(const medium_t *md, int m, uint32_t b) {
    for (uint32_t half = 0; half < 2; half++)
        if ((sector_of(m, b * 2 + half) + 1) * 512 > md->size) return false;
    return true;
}

// block b of medium m to/from the ADAM's RAM at buf (1K)
static void block_io(int m, uint32_t b, uint16_t buf, bool write) {
    medium_t *md = &media[m];
    for (uint32_t half = 0; half < 2; half++) {
        uint8_t *p = md->img + sector_of(m, b * 2 + half) * 512;
        const uint16_t a = (uint16_t)(buf + half * 512);
        for (uint32_t i = 0; i < 512; i++) {
            if (write) p[i] = rd((uint16_t)(a + i));
            else wr((uint16_t)(a + i), p[i]);
        }
        if (write) mark(md, sector_of(m, b * 2 + half));
    }
}

// ---- the devices -----------------------------------------------------------------------------
static int medium_of(uint8_t node, uint8_t unit) {
    if (node == NODE_DISK1) return 0;
    if (node == NODE_DISK2) return 1;
    if (node == NODE_TAPE && unit == 0) return 2;
    return -1;
}

static bool present(uint8_t node) {
    return node == NODE_KB || node == NODE_PRN || node == NODE_DISK1 || node == NODE_DISK2 || node == NODE_TAPE;
}

static uint8_t medium_status(int m) {
    const medium_t *md = &media[m];
    const uint8_t s = md->in ? md->st : MS_NO_MEDIA;
    // the data pack drive: drive 1 in the low 4 bits, drive 2 (none here) in the high
    return m < 2 ? (uint8_t)(0x40 | s) : (uint8_t)(MS_NO_MEDIA << 4 | s);
}

// the 4 bytes a status command answers with (+17..+20)
static void status_of(uint8_t node, uint8_t out[4]) {
    memset(out, 0, 4);
    switch (node) {
    case NODE_KB: out[0] = 1; break;
    case NODE_PRN: out[0] = 16; break;
    case NODE_DISK1:
    case NODE_DISK2:
    case NODE_TAPE:
        out[1] = 4;                 // 1024
        out[2] = 1;                 // blocks
        out[3] = medium_status(node == NODE_TAPE ? 2 : node - NODE_DISK1);
        break;
    default: break;
    }
}

static void keys_clear(void) { key_head = key_tail = 0; }

// a block device's read or write: the answer
static uint8_t block_cmd(uint8_t node, uint8_t unit, uint8_t cmd, uint16_t buf, uint32_t block) {
    const int m = medium_of(node, unit);
    if (m < 0) return ST_TIMEOUT;                   // the data pack's second drive: empty
    medium_t *md = &media[m];
    if (md->stuck && !md->in) return ST_TIMEOUT;
    if (!md->in) {
        if (m < 2) md->stuck = true;                // the drive waits for a disk
        return ST_TIMEOUT;
    }
    const bool found = block_in(md, m, block);
    if (cmd == CMD_READ) {
        if (!found) {
            md->st = MS_NOT_FOUND;
            adamnet_stats.errors++;
            return ST_TIMEOUT;
        }
        block_io(m, block, buf, false);
        md->st = MS_OK;
        adamnet_stats.reads++;
        LOG("net: read block %u node %u to %04X\n", block, node, buf);
        return ST_DONE;
    }
    // a write is taken whatever happens to it; the status says
    if (!found) md->st = MS_NOT_FOUND;
    else if (!md->writable) md->st = MS_PROTECTED;
    else {
        block_io(m, block, buf, true);
        md->st = MS_OK;
        adamnet_stats.writes++;
        LOG("net: write block %u node %u from %04X\n", block, node, buf);
    }
    if (md->st) adamnet_stats.errors++;
    return ST_DONE;
}

// a character device's read or write: the answer
static uint8_t char_cmd(uint16_t dcb, uint8_t node, uint8_t cmd, uint16_t buf, uint16_t len) {
    if (node == NODE_KB && cmd == CMD_READ) {
        if (key_head == key_tail) return ST_NODATA;
        const uint8_t k = keys[key_tail++ % sizeof keys];
        wr(buf, k);
        wr16((uint16_t)(dcb + 3), 1);
        adamnet_stats.keys++;
        LOG("net: key %02X\n", k);
        return ST_DONE;
    }
    if (node == NODE_PRN && cmd == CMD_WRITE) {
        for (uint16_t k = 0; k < len; k++)
            adamnet_printed[adamnet_printed_n++ % sizeof adamnet_printed] = (char)rd((uint16_t)(buf + k));
        return ST_DONE;
    }
    if (cmd == CMD_READ) return ST_NODATA;
    return node == NODE_KB ? ST_NACK : ST_TIMEOUT;
}

// DCB at dcb: its command, the answer (0: none yet, try again next pass)
static uint8_t command(uint16_t dcb, uint8_t cmd) {
    const uint8_t id = rd((uint16_t)(dcb + 16));
    const uint8_t node = id & 15, unit = id >> 4;
    adamnet_stats.dcb_cmds++;
    if (cmd == CMD_STATUS) {
        if (!present(node)) return ST_TIMEOUT;
        uint8_t st[4];
        status_of(node, st);
        const int m = medium_of(node, unit);
        if (m >= 0 && media[m].stuck && !media[m].in) return ST_TIMEOUT;
        for (int k = 0; k < 4; k++) wr((uint16_t)(dcb + 17 + k), st[k]);
        return ST_DONE;
    }
    if (cmd == CMD_RESET) {
        if (node == NODE_KB) keys_clear();
        return ST_DONE;
    }
    if (cmd != CMD_WRITE && cmd != CMD_READ) return ST_BADCMD;
    if (node == NODE_KB && cmd == CMD_READ && rd16((uint16_t)(dcb + 3)))
        // a key, whatever the DCB's +17..+19 hold: a cartridge that drives
        // the net itself (the 4 MB Hitchhiker's Guide) never asks the
        // keyboard's status, which the master's checks below need
        return char_cmd(dcb, node, cmd, rd16((uint16_t)(dcb + 1)), 1);
    const uint16_t buf = rd16((uint16_t)(dcb + 1)), len = rd16((uint16_t)(dcb + 3)),
                   most = rd16((uint16_t)(dcb + 17));
    if (rd((uint16_t)(dcb + 19)) & 1) {             // blocks: the DCB's kind, as status left it
        if (len != most) return ST_BLOCKLEN;
        if (!present(node)) return ST_TIMEOUT;
        if (node == NODE_KB || node == NODE_PRN) return ST_TIMEOUT;
        return block_cmd(node, unit, cmd, buf, rd16((uint16_t)(dcb + 5)));
    }
    if (len > most) return ST_CHARLEN;
    if (!present(node)) return ST_TIMEOUT;
    if (node != NODE_KB && node != NODE_PRN) return ST_TIMEOUT;
    return char_cmd(dcb, node, cmd, buf, len);
}

// the answer written, as the master's retry count (+14, +15) has it
static void finish(uint16_t dcb, uint8_t st) {
    if (st != ST_DONE && st != ST_BADCMD) {
        uint16_t n = rd16((uint16_t)(dcb + 14));
        if (n == 0xFFFF) return;                    // try again on the next pass
        if (n) {
            wr16((uint16_t)(dcb + 14), --n);
            if (n) return;
        }
        if (st != ST_NODATA) LOG("net: DCB %04X answers %02X\n", dcb, st);
    }
    wr(dcb, st);
}

// the PCB's command: true when the DCBs are looked at this pass
static bool pcb_command(uint8_t p) {
    if (p & 0x80) return state == RUN;
    switch (state) {
    case WAIT1:
        if (p == 1) {
            wr(pcb, 0x81);
            state = WAIT2;
            adamnet_stats.pcb_cmds++;
        }
        return false;
    case WAIT2:
        if (p == 2) {
            wr(pcb, 0x82);
            state = RUN;
            adamnet_stats.pcb_cmds++;
            LOG("net: in step\n");
            return true;
        }
        if (p == 1) wr(pcb, 0x81);
        else state = WAIT1;
        return false;
    case PAUSED:
        if (p == 5) return false;
        state = RUN;
        break;
    case RUN: break;
    }
    adamnet_stats.pcb_cmds++;
    switch (p) {
    case 1:
        wr(pcb, 0x81);
        state = WAIT2;
        return false;
    case 3: {                                       // the PCB moves
        const uint16_t to = rd16((uint16_t)(pcb + 1));
        wr(pcb, 0x83);
        LOG("net: PCB %04X to %04X\n", pcb, to);
        pcb = to;
        return true;
    }
    case 4:                                         // every device reset
        keys_clear();
        wr(pcb, 0x84);
        return true;
    case 5:
        wr(pcb, 0x85);
        state = PAUSED;
        return false;
    default: return true;
    }
}

static void service(uint64_t now) {
    if (now < start_at) return;
    if (!pcb_command(rd(pcb))) return;
    const unsigned n = rd((uint16_t)(pcb + 3));
    for (unsigned i = 0; i < n; i++) {
        const uint16_t dcb = (uint16_t)(pcb + 4 + DCB_SIZE * i);
        const uint8_t c = rd(dcb);
        if (!(c & 0x80) && (c & 15)) finish(dcb, command(dcb, c & 15));
    }
}

// The ADAM's reset. The computer's resets the master: it starts again at
// $FEC0 and waits for EOS. The cartridge's leaves it in step, at $FEC0,
// as EOS left it when the ADAM started: a cartridge that uses the net
// without EOS (the 4 MB Hitchhiker's Guide) finds it ready. (MAME resets
// the master here too, and then such a cartridge gets no keys.)
bool adamnet_mame_reset;

static void reset(bool game) {
    if (adamnet_mame_reset) game = false;
    pcb = PCB_RESET_AT;
    state = game ? RUN : WAIT1;
    start_at = adam_now() + (game ? 0 : START_T);
    keys_clear();
    LOG("net: reset%s\n", game ? " (cartridge)" : "");
}

// port $20's bit 0 from 1 to 0: the devices' reset (not the master's)
static void nodes_reset(void) {
    keys_clear();
    for (int m = 0; m < 3; m++) media[m].stuck = false;
}

// ---- the API ---------------------------------------------------------------------------------
void adamnet_init(void) {
    adam_net_reset = reset;
    adam_net_nodes_reset = nodes_reset;
    adam_net_service = service;
    memset(&adamnet_stats, 0, sizeof adamnet_stats);
    reset(false);
}

void adamnet_key(uint8_t code) {
    if ((uint8_t)(key_head - key_tail) >= KEYS_MAX) return;
    keys[key_head++ % sizeof keys] = code;
}

void adamnet_key_ascii(char c) {
    if (c == '\n') c = '\r';
    adamnet_key((uint8_t)c);
}

int adamnet_keys_waiting(void) { return (uint8_t)(key_head - key_tail); }

void adamnet_disk_insert(int d, uint8_t *img, uint32_t size, bool writable) {
    medium_t *md = &media[d];
    memset(md, 0, sizeof *md);
    md->img = img;
    md->size = size;
    md->in = true;
    md->writable = writable;
}

void adamnet_disk_eject(int d) { media[d].in = false; }

void adamnet_tape_insert(uint8_t *img, uint32_t size, bool writable) { adamnet_disk_insert(2, img, size, writable); }

void adamnet_tape_eject(void) { media[2].in = false; }

int adamnet_dirty_next(int d, uint32_t *from) {
    medium_t *md = &media[d];
    if (!md->ndirty) return -1;
    const uint32_t n = md->size / 512;
    for (uint32_t k = 0; k < n; k++) {
        const uint32_t s = (*from + k) % n;
        if (s / 32 < sizeof md->dirty / 4 && md->dirty[s / 32] >> (s & 31) & 1) {
            md->dirty[s / 32] &= ~(1u << (s & 31));
            md->ndirty--;
            *from = s + 1;
            return (int)s;
        }
    }
    md->ndirty = 0;
    return -1;
}

int adamnet_dirty_count(int d) { return (int)media[d].ndirty; }

#ifdef ADAM_HOST
void adamnet_report(FILE *f) {
    fprintf(f, "net: %u PCB, %u DCB commands, %u reads, %u writes, %u keys, %u errors\n", adamnet_stats.pcb_cmds,
            adamnet_stats.dcb_cmds, adamnet_stats.reads, adamnet_stats.writes, adamnet_stats.keys, adamnet_stats.errors);
}

void adamnet_input(const char *name, unsigned v) {
    if (!strcmp(name, "key")) adamnet_key((uint8_t)v);
}
#endif
