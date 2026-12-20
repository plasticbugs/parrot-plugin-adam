// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// test/bench.c -- the ADAM's lists for tools/armcount (from the kit's
// tools/armcount/bench.c): each list runs the ADAM a frame and makes the
// list, as main.c's loop does, with the plugin's own files. The ROMs and
// the game come in the PSRAM where main.c reads them (src/layout.h), the
// speech chip's ROM and the keys typed in globals:
//
//   tools/armcount/build.sh OUT.elf test/bench.c src/roms.c src/adamnet.c src/keys.c src/lists.c \
//       src/speech.c src/pcm.c lib/arcade/arclist.c lib/arcade/arcdac.c sdk/firmware/revc/sdk/swzip.c \
//       --hot src/adam.c src/sp0256.c lib/tms9918/tms.c lib/tms9918/mirror.c lib/ay2sn/ay2sn.c \
//       -- -Isrc [-DBENCH_CART]
//   armcount.py OUT.elf --load 0x11700000=adam.zip --load 0x11400000=GAME.dsk \
//       [--load 0x11000000=GAME.col] [--load al2=sp0256-al2.bin] [--load bench_keys=KEYS.txt] \
//       --lists 3600 --from 2
//
// (each one command). -DBENCH_CART: the game is a cartridge (at 0x11000000,
// its size in BENCH_CART_SIZE, 4 MB by default), started with the
// cartridge's reset. -DBENCH_WAITS: the menu's Timing at a real ADAM's
// (adam.m1_wait). KEYS.txt: lines "LIST TEXT", the text typed from that
// list, a key every 4 lists (\r a RETURN, \xNN an ADAM code).
#include <stdint.h>
#include <string.h>

#include "adam.h"
#include "adamnet.h"
#include "benchclock.h"
#include "cvframes.h"
#include "layout.h"
#include "lists.h"
#include "pcm.h"
#include "roms.h"
#include "speech.h"

uint8_t bench_data[4];
uint8_t al2[0x800];                 // --load al2=sp0256-al2.bin: the speech card
char bench_keys[4096];              // --load bench_keys=FILE

#ifndef BENCH_CART_SIZE
#define BENCH_CART_SIZE 0x400000u
#endif

static uint8_t ram[0x10000];
static uint8_t os7[0x2000], wp[0x8000], eos[0x2000];
static uint8_t list[CVF_LIST_MAX];
static uint32_t lists, bytes;

// the end of the zip in the PSRAM: its end-of-directory record
static uint32_t zip_size(const uint8_t *z, uint32_t max) {
    for (uint32_t i = max - 22; i > 0; i--)
        if (z[i] == 'P' && z[i + 1] == 'K' && z[i + 2] == 5 && z[i + 3] == 6) return i + 22 + (z[i + 20] | z[i + 21] << 8);
    return 0;
}

// the keys typed this list
static const char *kp = bench_keys;
static uint32_t key_list, key_next;
static const char *typing;
static void keys_now(uint32_t n) {
    if (!typing && *kp) {
        uint32_t at = 0;
        const char *p = kp;
        while (*p >= '0' && *p <= '9') at = at * 10 + (uint32_t)(*p++ - '0');
        if (n >= at && *p == ' ') {
            typing = p + 1;
            key_next = n;
        }
    }
    if (!typing || n < key_next) return;
    char c = *typing;
    if (c == '\n' || !c) {
        kp = c ? typing + 1 : typing;
        typing = NULL;
        return;
    }
    typing++;
    if (c == '\\' && *typing == 'r') {
        c = '\r';
        typing++;
    } else if (c == '\\' && *typing == 'x') {
        unsigned v = 0;
        for (int i = 1; i <= 2; i++) {
            const char h = typing[i];
            v = v * 16 + (unsigned)(h <= '9' ? h - '0' : (h | 32) - 'a' + 10);
        }
        typing += 3;
        adamnet_key((uint8_t)v);
        key_next = n + 4;
        return;
    }
    adamnet_key_ascii(c);
    key_next = n + 4;
}

static void bench_list(void) {
    keys_now(++lists);
    adam_frame();
    speech_run(adam_now());
    pcm_frame(adam_now());
    bytes += (uint32_t)lists_make(list, true);
}

#ifdef BENCH_HOST
#include <stdio.h>
#include <stdlib.h>
void bench_mark(void) {
    static uint32_t limit, t0;
    if (!limit) {
        const char *n = getenv("BENCH_LISTS");
        limit = n && atoi(n) > 0 ? (uint32_t)atoi(n) : 600;
        t0 = bench_us();
    }
    if (lists >= limit) {
        printf("%u lists in %u ms on this computer\n", (unsigned)lists, (unsigned)((bench_us() - t0) / 1000));
        exit(0);
    }
}
#else
void __attribute__((noinline)) bench_mark(void) { __asm volatile("" ::: "memory"); }
#endif

int main(void) {
    bench_load(bench_data, sizeof bench_data);
    uint8_t *zip = PS(PS_ZIP);
    adam_roms_from_zip(zip, zip_size(zip, ZIP_MAX), os7, wp, eos, PS(PS_SCRATCH));
    bool speech = false;
    for (unsigned i = 0; i < sizeof al2; i++) speech |= al2[i] != 0;
    speech_init(speech ? al2 : NULL);
    lists_init();
    adam.ram = ram;
    adam.xram = PS(PS_XRAM);
    adam.os7 = os7;
    adam.wp = wp;
    adam.eos = eos;
    adam.sgm = true;
    adam.ctrl[0] = adam.ctrl[1] = true;
#ifdef BENCH_WAITS
    adam.m1_wait = 1;
#endif
    adamnet_init();
#ifdef BENCH_CART
    adam_cart_set(PS(PS_CART), BENCH_CART_SIZE);
    adam_init();
    adam_reset(true);
#else
    adamnet_disk_insert(0, PS(PS_DISK0), 160 * 1024, true);
    adam_init();
#endif
    bench_mark();                   // list 1: the start
    for (;;) {
        bench_list();
        bench_mark();
    }
}

#ifndef BENCH_HOST
extern uint32_t __stack_top;
void __attribute__((naked, noreturn)) _start(void) {
    __asm volatile("ldr sp, =__stack_top\n bl main\n b .");
}
void *_sbrk(int n) {
    (void)n;
    return (void *)-1;
}
#endif
