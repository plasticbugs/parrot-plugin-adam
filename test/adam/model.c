// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// test/adam/model.c -- the plugin's ADAM (src/adam.c, src/adamnet.c) on the
// Mac, alone: no cart, no console. For seeing pictures quickly and for the
// compares with MAME (README.md, "Testing").
//
//   model -roms DIR [-disk FILE] [-disk2 FILE] [-tape FILE.ddp] [-cart FILE] [-frames N]
//         [-pix FILE -pixevery N] [-dump FILE] [-shot N:FILE.ppm ...]
//         [-type FRAME:TEXT ...] [-script FILE] [-sgm] [-noxram] [-ctrl2] [-mamereset] [-waits]
//         [-al2 sp0256-al2.bin [-speech FILE.wav]] [-pcm FILE.wav] [-log] [-blog]
//
// DIR holds adam.zip (MAME's set). -type types TEXT on the ADAM keyboard
// from frame FRAME, a key every 4 frames (\r is RETURN, \n too, \xNN an
// ADAM key code: \x86 SmartKey VI). -al2: the speech card, its samples
// to -speech's WAV (23,820 a second: 397 a frame). -pcm: the samples a
// program plays through the volumes (src/pcm.c), 100 a frame (5,992 a
// second), silence while there are none; how many frames had them to stderr.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/adam.h"
#include "../../src/adamnet.h"
#include "../../src/roms.h"
#include "../../src/pcm.h"
#include "../../src/speech.h"
#include "../../tools/mame-compare/mame_compare.h"
#include "tms9918_rgb.h"
#include "z80/z80.h"

uint8_t tms_picture(const uint8_t vram[0x4000], const uint8_t reg[8], uint8_t pic[192][256]);

static uint8_t ram[0x10000], xram[0x10000], os7[0x2000], wp[0x8000], eos[0x2000];

static uint8_t *load(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    const long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc((size_t)len + 1);
    if (fread(p, 1, (size_t)len, f) != (size_t)len) { free(p); fclose(f); return NULL; }
    fclose(f);
    *n = (size_t)len;
    return p;
}

static void picture_rgb(uint32_t *rgb) {
    static uint8_t pic[192][256];
    tms_picture(adam.vdp.vram, adam.vdp.reg, pic);
    for (int y = 0; y < 192; y++)
        for (int x = 0; x < 256; x++) {
            const uint8_t *c = tms9918_rgb[pic[y][x] & 15];
            rgb[y * 256 + x] = (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2];
        }
}

static void write_ppm(const char *path) {
    static uint32_t rgb[256 * 192];
    picture_rgb(rgb);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    fprintf(f, "P6\n256 192\n255\n");
    for (int i = 0; i < 256 * 192; i++) {
        fputc((int)(rgb[i] >> 16), f);
        fputc((int)(rgb[i] >> 8) & 255, f);
        fputc((int)rgb[i] & 255, f);
    }
    fclose(f);
}

// typing: "FRAME:TEXT"
typedef struct { unsigned frame; char text[512]; size_t at; } typing_t;
static typing_t typing[16];
static int ntyping;

static void type_step(unsigned frame) {
    for (int i = 0; i < ntyping; i++) {
        typing_t *t = &typing[i];
        if (frame < t->frame || !t->text[t->at] || (frame - t->frame) % 4) continue;
        char c = t->text[t->at++];
        if (c == '\\' && t->text[t->at] == 'r') { c = '\r'; t->at++; }
        if (c == '\\' && t->text[t->at] == 'x') {     // \xNN: an ADAM key code
            unsigned v = 0;
            sscanf(t->text + t->at + 1, "%2x", &v);
            t->at += 3;
            adamnet_key((uint8_t)v);
            continue;
        }
        adamnet_key_ascii(c == '\n' ? '\r' : c);
    }
}

int main(int argc, char **argv) {
    const char *al2p = NULL, *speechp = NULL, *pcmp = NULL;
    const char *roms = NULL, *disk = NULL, *disk2 = NULL, *tapep = NULL, *cartp = NULL, *pixp = NULL, *dumpp = NULL, *scriptp = NULL;
    unsigned frames = 600, pixevery = 60;
    bool sgm = false, noxram = false, ctrl2 = false, mamereset = false, waits = false;
    struct { unsigned n; const char *path; } shots[32];
    int nshots = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "-roms")) roms = v, i++;
        else if (!strcmp(a, "-disk")) disk = v, i++;
        else if (!strcmp(a, "-disk2")) disk2 = v, i++;
        else if (!strcmp(a, "-tape")) tapep = v, i++;
        else if (!strcmp(a, "-cart")) cartp = v, i++;
        else if (!strcmp(a, "-frames")) frames = (unsigned)atoi(v), i++;
        else if (!strcmp(a, "-pix")) pixp = v, i++;
        else if (!strcmp(a, "-pixevery")) pixevery = (unsigned)atoi(v), i++;
        else if (!strcmp(a, "-dump")) dumpp = v, i++;
        else if (!strcmp(a, "-al2")) al2p = v, i++;
        else if (!strcmp(a, "-speech")) speechp = v, i++;
        else if (!strcmp(a, "-pcm")) pcmp = v, i++;
        else if (!strcmp(a, "-script")) scriptp = v, i++;
        else if (!strcmp(a, "-sgm")) sgm = true;
        else if (!strcmp(a, "-noxram")) noxram = true;
        else if (!strcmp(a, "-ctrl2")) ctrl2 = true;
        else if (!strcmp(a, "-waits")) waits = true;
        else if (!strcmp(a, "-mamereset")) mamereset = adamnet_mame_reset = true;
        else if (!strcmp(a, "-log")) adamnet_log = stderr;
        else if (!strcmp(a, "-blog")) adam_log = stderr;
        else if (!strcmp(a, "-shot") && v && nshots < 32) {
            shots[nshots].n = (unsigned)atoi(v);
            shots[nshots++].path = strchr(v, ':') + 1;
            i++;
        } else if (!strcmp(a, "-type") && v && ntyping < 16) {
            typing[ntyping].frame = (unsigned)atoi(v);
            snprintf(typing[ntyping].text, sizeof typing[ntyping].text, "%s", strchr(v, ':') + 1);
            typing[ntyping++].at = 0;
            i++;
        } else {
            fprintf(stderr, "model: what is %s?\n", a);
            return 2;
        }
    }
    if (!roms) { fprintf(stderr, "model: -roms DIR (with adam.zip)\n"); return 2; }
    char path[1024];
    snprintf(path, sizeof path, "%s/adam.zip", roms);
    size_t zn;
    uint8_t *zip = load(path, &zn);
    if (!zip) { perror(path); return 1; }
    static uint8_t scratch[0x4000];
    const unsigned got = adam_roms_from_zip(zip, (uint32_t)zn, os7, wp, eos, scratch);
    if (got != ADAM_ROM_ALL) { fprintf(stderr, "model: no %s in %s\n", adam_roms_missing(got), path); return 1; }

    adam.ram = ram;
    adam.xram = noxram ? NULL : xram;
    adam.os7 = os7;
    adam.wp = wp;
    adam.eos = eos;
    adam.sgm = sgm;
    adam.m1_wait = waits;
    adam.ctrl[0] = true;
    adam.ctrl[1] = ctrl2;
    adamnet_init();
    static uint8_t al2[0x800];
    if (al2p) {
        size_t an;
        uint8_t *a = load(al2p, &an);
        if (!a || an != sizeof al2 || !adam_al2_ok(a)) { fprintf(stderr, "model: %s isn't the SP0256A-AL2's ROM\n", al2p); return 1; }
        memcpy(al2, a, sizeof al2);
    }
    speech_init(al2p ? al2 : NULL);
    FILE *speechf = speechp ? fopen(speechp, "wb") : NULL;
    uint32_t speech_n = 0;
    FILE *pcmf = pcmp ? fopen(pcmp, "wb") : NULL;
    uint32_t pcm_n = 0, pcm_frames = 0, pcm_first = 0;
    if (pcmf) fwrite("RIFF\0\0\0\0WAVEfmt \x10\0\0\0\1\0\1\0\x68\x17\0\0\xD0\x2E\0\0\2\0\x10\0data\0\0\0\0", 1, 44, pcmf);
    if (speechf) fwrite("RIFF\0\0\0\0WAVEfmt \x10\0\0\0\1\0\1\0\x00\x5D\0\0\x00\xBA\0\0\2\0\x10\0data\0\0\0\0", 1, 44, speechf);
    bool game = false;
    if (cartp) {
        size_t cn;
        uint8_t *c = load(cartp, &cn);
        if (!c) { perror(cartp); return 1; }
        adam_cart_set(c, (uint32_t)cn);
        game = (c[0] == 0x55 && c[1] == 0xAA) || (c[0] == 0xAA && c[1] == 0x55);
        if (cn > 0x8000) {          // a MegaCart's header is in its last bank
            const uint8_t *h = c + cn - 0x4000;
            game = (h[0] == 0x55 && h[1] == 0xAA) || (h[0] == 0xAA && h[1] == 0x55);
        }
    }
    const char *dp[2] = {disk, disk2};
    for (int d = 0; d < 2; d++) {
        if (!dp[d]) continue;
        size_t dn;
        uint8_t *img = load(dp[d], &dn);
        if (!img) { perror(dp[d]); return 1; }
        adamnet_disk_insert(d, img, (uint32_t)dn, true);
    }
    if (tapep) {
        size_t tn;
        uint8_t *img = load(tapep, &tn);
        if (!img) { perror(tapep); return 1; }
        adamnet_tape_insert(img, (uint32_t)tn, true);
    }
    adam_init();
    if (game && !mamereset) adam_reset(true);

    mc_script_t script = {0};
    if (mc_script_load(scriptp, &script) != 0) { perror(scriptp); return 1; }
    FILE *pix = pixp ? fopen(pixp, "wb") : NULL;
    FILE *dump = dumpp ? fopen(dumpp, "wb") : NULL;
    static uint32_t rgb[2][256 * 192];
    for (unsigned n = 1; n <= frames; n++) {
        type_step(n);
        // -mamereset: as test/adam/mame.sh with LUA=test/adam/cartreset.lua
        // starts a cartridge: the computer for 2 frames, Cartridge Reset
        // held for 2, then the cartridge
        if (mamereset && n >= 3 && n <= 4) adam_frame_held();
        else adam_frame();
        if (mamereset && n == 4) adam_reset(true);
        speech_run(adam_now());
        if (speechf) {              // the speech at 23,808 Hz (16 a line's time: 59736 T / 4 / 627)
            int16_t sp[397];
            speech_take(sp, 397, 397u * 256u * 60u);
            fwrite(sp, 2, 397, speechf);
            speech_n += 397;
        }
        pcm_frame(adam_now());
        if (pcmf) {
            int16_t ps[100] = {0};
            if (pcm_busy()) {
                pcm_take(ps, 100);
                if (!pcm_frames++) pcm_first = n;
            }
            fwrite(ps, 2, 100, pcmf);
            pcm_n += 100;
        }
        picture_rgb(rgb[n & 1]);
        if (pix && pixevery && n % pixevery == 0) mc_pix(pix, n, 256, 192, rgb[(n - 1) & 1]);
        for (int s = 0; s < nshots; s++)
            if (shots[s].n == n) write_ppm(shots[s].path);
        for (int i = 0; i < (int)script.n; i++)
            if (script.ev[i].frame == n) adamnet_input(script.ev[i].name, script.ev[i].value);
        if (dump) {
            z80_regs_t r;
            z80_regs(0, &r);
            mc_begin(dump, "ADFR", n);
            mc_u16(dump, r.pc); mc_u16(dump, r.sp); mc_u16(dump, r.af); mc_u16(dump, r.bc);
            mc_u16(dump, r.de); mc_u16(dump, r.hl); mc_u16(dump, r.ix); mc_u16(dump, r.iy);
            mc_bytes(dump, adam.vdp.reg, 8);
            mc_bytes(dump, adam.vdp.vram, 0x4000);
            mc_bytes(dump, adam.ram, 0x10000);
        }
    }
    if (pix) fclose(pix);
    if (dump) fclose(dump);
    if (speechf) {                  // the WAV's sizes, now they're known
        const uint32_t data = speech_n * 2, riff = data + 36;
        fseek(speechf, 4, SEEK_SET);
        fwrite(&riff, 4, 1, speechf);
        fseek(speechf, 40, SEEK_SET);
        fwrite(&data, 4, 1, speechf);
        fclose(speechf);
    }
    if (pcmf) {
        const uint32_t data = pcm_n * 2, riff = data + 36;
        fseek(pcmf, 4, SEEK_SET);
        fwrite(&riff, 4, 1, pcmf);
        fseek(pcmf, 40, SEEK_SET);
        fwrite(&data, 4, 1, pcmf);
        fclose(pcmf);
        fprintf(stderr, "model: samples through the volumes in %u frames, from frame %u\n", pcm_frames, pcm_first);
    }
    z80_regs_t r;
    z80_regs(0, &r);
    fprintf(stderr, "model: %u frames, PC %04X SP %04X MIOC %02X AN %02X R1 %02X AY %s\n", frames, r.pc, r.sp, adam.mioc,
            adam.an, adam.vdp.reg[1], adam.ay_on ? "used" : "not used");
    adamnet_report(stderr);
    return 0;
}
