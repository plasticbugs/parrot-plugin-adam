// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// ADAM: a Coleco ADAM on the cart. ADAM disks, data packs and cartridges
// play on a ColecoVision, with a USB keyboard as the ADAM's.
//
// Core 0 (this file) runs the ADAM a TV frame at a time: adam.c is its Z80
// side, adamnet.c its keyboard, drives and printer. Each frame's list
// (lists.c) brings the console's video memory and sound chip to the
// ADAM's: the console has the same video chip and sound chip as the ADAM.
//
// Memory: the ADAM's 64K and its ROMs in the RP2350's RAM; its 64K
// expander, cartridges (up to 4 MB), disk images and data packs in the
// PSRAM.
// A disk the ADAM writes to is written back to its file on the card, a few
// sectors a frame, the rest on the way back to the menu.

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "pico/stdlib.h"

#include "adam.h"
#include "adamnet.h"
#include "cvdiag.h"
#include "cvframes.h"
#include "cvplayers.h"
#include "cvpsram.h"
#include "cvsd.h"
#include "cvusb.h"
#include "gbkernel.h"
#include "handoff.h"
#include "keys.h"
#include "lists.h"
#include "page.h"
#include "pcm.h"
#include "roms.h"
#include "speech.h"
#include "swzip.h"

#define NAME "ADAM"

// ---- memory ---------------------------------------------------------------------------------
static uint8_t ram[0x10000];
static uint8_t os7[0x2000], wp[0x8000], eos[0x2000];
static uint8_t al2[0x800];

// the PSRAM's 8 MB
#include "layout.h"

// ---- the console ----------------------------------------------------------------------------
static uint8_t list[CVF_LIST_MAX];
static size_t len;
static bool pending;
static uint32_t seen;
static bool page_on;                // the plugin's page shows, not the ADAM
static bool running;                // the ADAM runs (not stopped for the page)
static uint32_t late;               // lists the console ran again: the ADAM wasn't ready in time
static uint32_t worst_us;

static void make_list(void) {
    len = lists_make(list, running && !page_on);
    pending = true;
}

// Each pass of a loop that waits (a load, the card): the console's lists
// and the USB port keep going.
static void service(void) {
    cvf_task(time_us_32());
    cvusb_task();
    if (pending && cvf_publish(list, len)) pending = false;
    if (!pending && cvf_frames() != seen && page_on) {
        seen = cvf_frames();
        make_list();
    }
}

// ---- the page ---------------------------------------------------------------------------
static int row;
static void __attribute__((format(printf, 2, 3))) say(int hi, const char *fmt, ...) {
    char s[80];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    page_text(&adam.vdp, row++, 0, s, hi);
}

// the ADAM's video chip to the PSRAM, the page in its place
static bool vdp_saved;              // page_show put the ADAM's video chip in the PSRAM

static void page_show(void) {
    if (page_on) return;
    memcpy(PS(PS_SAVE), &adam.vdp, sizeof adam.vdp);
    vdp_saved = true;
    page_init(&adam.vdp);
    page_on = true;
}

// At the start nothing was saved (adam_init() has put the ADAM's chip in
// the page's place), and the PSRAM still holds what was there before: the
// menu's listing, another plugin's data. Copied in, that took the chip's
// beam function too, a jump to nowhere at the first sprite write.
static void page_hide(void) {
    if (!page_on) return;
    if (vdp_saved) memcpy(&adam.vdp, PS(PS_SAVE), sizeof adam.vdp);
    vdp_saved = false;
    memset(adam.vdp.dirty, 0xFF, sizeof adam.vdp.dirty);   // the console has the page: all of it again
    adam.vdp.spr_stale = true;
    page_on = false;
}

// ---- the card -------------------------------------------------------------------------------
static fs_t fs;

typedef struct {
    char name[FS_NAME];
    uint32_t size;
    uint32_t *lba;                  // in the PSRAM: the image's sectors on the card
    uint32_t nsec;
    bool in, writable;
} image_t;
static image_t disk[ADAMNET_DRIVES], tape, cart;

static const char *ext_of(const char *name) {
    const char *dot = strrchr(name, '.');
    return dot ? dot : "";
}

static bool ext_is(const char *name, const char *ext) { return !strcasecmp(ext_of(name), ext); }

// The file fs_open() opened into dst, size bytes, and its sectors' places
// on the card into lba (NULL: not kept), with a bar on row bar_row
static bool read_file(uint8_t *dst, uint32_t size, uint32_t *lba, int bar_row) {
    static uint8_t sec[512];
    const uint32_t n = (size + 511) / 512;
    for (uint32_t k = 0; k < n; k++) {
        const uint32_t at = fs_lba(&fs, k);
        if (!at || !cvsd_read(at, sec)) return false;
        if (lba) lba[k] = at;
        const uint32_t m = size - k * 512 < 512 ? size - k * 512 : 512;
        memcpy(dst + k * 512, sec, m);
        if ((k & 31) == 0 || k == n - 1) {
            char bar[31];
            const int w = (int)((k + 1) * 30 / n);
            memset(bar, '#', (size_t)w);
            memset(bar + w, '.', (size_t)(30 - w));
            bar[30] = 0;
            page_text(&adam.vdp, bar_row, 2, bar, 0);
            service();
        }
    }
    return true;
}

// ---- the ROMs -------------------------------------------------------------------------------
static const char *bios_problem;

static bool load_bios(void) {
    fs_file_t f;
    const char *path = cvsd_need(0, &f);
    if (!path) {
        path = "/BIOS/adam.zip";
        if (fs_find(&fs, path, &f) != FS_OK) {
            bios_problem = "No /BIOS/adam.zip";
            return false;
        }
    }
    if (f.size > ZIP_MAX || fs_open(&fs, &f) != FS_OK) {
        bios_problem = "adam.zip won't open";
        return false;
    }
    row = 4;
    say(0, "  Reading adam.zip");
    if (!read_file(PS(PS_ZIP), (uint32_t)f.size, NULL, 5)) {
        bios_problem = "adam.zip won't read";
        return false;
    }
    const unsigned got = adam_roms_from_zip(PS(PS_ZIP), (uint32_t)f.size, os7, wp, eos, PS(PS_SCRATCH));
    if (got != ADAM_ROM_ALL) {
        static char why[64];
        snprintf(why, sizeof why, "adam.zip has no %s", adam_roms_missing(got));
        bios_problem = why;
        cvsd_need_bad(0);
        return false;
    }
    return true;
}

// The speech card's chip ROM, if the card has it: /BIOS/sp0256-al2.bin
static bool load_al2(void) {
    fs_file_t f;
    if (fs_find(&fs, "/BIOS/sp0256-al2.bin", &f) != FS_OK || f.size != sizeof al2 || fs_open(&fs, &f) != FS_OK)
        return false;
    if (!cvsd_read(fs_lba(&fs, 0), al2) || !cvsd_read(fs_lba(&fs, 1), al2 + 512) ||
        !cvsd_read(fs_lba(&fs, 2), al2 + 1024) || !cvsd_read(fs_lba(&fs, 3), al2 + 1536))
        return false;
    return adam_al2_ok(al2);
}

// ---- the files ------------------------------------------------------------------------------
enum { IM_DISK1, IM_DISK2, IM_TAPE, IM_CART };

static image_t *image(int d) { return d == IM_CART ? &cart : d == IM_TAPE ? &tape : &disk[d]; }

static uint8_t *image_mem(int d) {
    return PS(d == IM_CART ? PS_CART : d == IM_TAPE ? PS_TAPE : d == IM_DISK2 ? PS_DISK1 : PS_DISK0);
}

static bool load_image(int d, const fs_file_t *f, const char *name) {
    image_t *im = image(d);
    const uint32_t max = d == IM_CART ? CART_MAX : d == IM_TAPE ? TAPE_MAX : DISK_MAX;
    uint8_t *dst = image_mem(d);
    if (f->size == 0 || f->size > max || fs_open(&fs, f) != FS_OK) return false;
    im->size = (uint32_t)f->size;
    im->nsec = (im->size + 511) / 512;
    im->lba = d == IM_CART ? NULL : (uint32_t *)PS(PS_LBA + (uint32_t)d * 0x4000u);
    row = 6;
    say(0, "  Reading %.30s", name);
    if (!read_file(dst, im->size, im->lba, 7)) return false;
    snprintf(im->name, sizeof im->name, "%s", name);
    im->in = true;
    im->writable = d != IM_CART && !(f->attr & 1);      // not read-only on the card
    if (d <= IM_DISK2) adamnet_disk_insert(d, dst, im->size, im->writable);
    else if (d == IM_TAPE) adamnet_tape_insert(dst, im->size, im->writable);
    else adam_cart_set(dst, im->size);
    return true;
}

// A ColecoVision game (55 AA or AA 55 at its start; a MegaCart's in its
// last bank) starts with the cartridge reset; others with the computer's.
static bool cart_is_game(void) {
    if (!cart.in) return false;
    const uint8_t *c = PS(PS_CART);
    if (cart.size > 0x8000) c += ((cart.size + 0x3FFF) & ~0x3FFFu) - 0x4000;
    return (c[0] == 0x55 && c[1] == 0xAA) || (c[0] == 0xAA && c[1] == 0x55);
}

// The image's changed sectors back to the card: `most` of them (a frame's)
static void flush_image(int d, int most) {
    image_t *im = image(d);
    if (d == IM_CART || !im->in || !im->writable) return;
    static uint32_t from[3];
    static uint8_t sec[512];
    const uint8_t *src = image_mem(d);
    for (int s; most-- > 0 && (s = adamnet_dirty_next(d, &from[d])) >= 0;) {
        if ((uint32_t)s >= im->nsec) continue;
        const uint32_t m = im->size - (uint32_t)s * 512 < 512 ? im->size - (uint32_t)s * 512 : 512;
        memset(sec, 0, sizeof sec);
        memcpy(sec, src + (uint32_t)s * 512, m);
        if (!cvsd_write(im->lba[s], sec)) adamnet_stats.errors++;
    }
}

static void flush_all(void) {
    for (int d = IM_DISK1; d <= IM_TAPE; d++)
        while (adamnet_dirty_count(d) && image(d)->in && image(d)->writable) {
            flush_image(d, 8);
            service();
        }
}

// on the way back to the menu: the rest of the writes
static void on_exit_save(void) {
    for (int d = IM_DISK1; d <= IM_TAPE; d++) flush_image(d, 1 << 30);
}

// ---- the plugin's menu ----------------------------------------------------------------------
#define LIST_MAX 256
typedef struct {
    fs_file_t f;
    char lname[FS_NAME];
} entry_t;
static entry_t *files;              // in the PSRAM
static int nfiles;
static char folder[256] = "/ADAM";

// The folder's files with one of the extensions (exts: ".dsk", ".col.rom"), by name
static void list_folder(const char *exts) {
    files = (entry_t *)PS(PS_LIST);
    nfiles = 0;
    static fs_dir_t dir;
    if (fs_dir_open_path(&fs, &dir, folder) != FS_OK) return;
    fs_file_t e;
    while (nfiles < LIST_MAX && fs_dir_next(&fs, &dir, &e) == 1) {
        if (e.is_dir || dir.lname[0] == '.') continue;
        const char *x = ext_of(dir.lname);
        bool want = false;
        for (const char *p = exts; *p && !want; p += 4) {
            const char one[5] = {p[0], p[1], p[2], p[3], 0};
            want = !strcasecmp(x, one);
        }
        if (!want) continue;
        entry_t *n = &files[nfiles++];
        n->f = e;
        snprintf(n->lname, sizeof n->lname, "%.63s", dir.lname);
    }
    static entry_t t;
    for (int i = 1; i < nfiles; i++)
        for (int j = i; j > 0 && strcasecmp(files[j - 1].lname, files[j].lname) > 0; j--) {
            t = files[j];
            files[j] = files[j - 1];
            files[j - 1] = t;
        }
}

enum { M_DRIVE1, M_DRIVE2, M_TAPE, M_CART, M_RESET, M_GAME_RESET, M_TIMING, M_KEYS, M_BACK, M_ITEMS };
static int menu_at, pick_at, pick_top, pick_for = -1;
static bool keys_on;

static const char *const keys_text[] = {
    "The ADAM's keys on a PC's",
    "",
    "F1-F6      SmartKeys I-VI",
    "F7         WILD CARD",
    "F8         UNDO",
    "F9         HOME",
    "Insert     MOVE/COPY",
    "Home       STORE/GET",
    "Page Up    CLEAR",
    "Delete     INSERT",
    "End        PRINT",
    "Page Down  DELETE",
    "Esc        ESCAPE/WP",
    "Caps Lock  LOCK (letters)",
    "Two arrows: a diagonal",
    "F10        this menu",
    "",
    "Pad: top *, left #,",
    "     L R ZL ZR 1-4",
    "Fires and * 2 s: cart's menu",
    "",
    "Any key: back",
};

static void draw_menu(void) {
    page_clear(&adam.vdp);
    row = 1;
    if (keys_on) {
        for (size_t i = 0; i < sizeof keys_text / sizeof *keys_text; i++) say(0, " %s", keys_text[i]);
        return;
    }
    if (pick_for >= 0) {
        say(0, " %s", pick_for == M_CART ? "Pick a cartridge" : pick_for == M_TAPE ? "Pick a data pack" : "Pick a disk");
        say(0, " in %.34s", folder);
        row++;
        const int rows = PAGE_ROWS - 6;
        if (pick_at < pick_top) pick_top = pick_at;
        if (pick_at >= pick_top + rows) pick_top = pick_at - rows + 1;
        for (int i = pick_top; i < pick_top + rows && i <= nfiles; i++)
            say(i == pick_at, " %.37s", i == 0 ? "(none)" : files[i - 1].lname);
        row = PAGE_ROWS - 1;
        say(0, " Arrows, Return. Esc: back");
        return;
    }
    say(0, " ADAM");
    row++;
    say(menu_at == M_DRIVE1, " Drive 1:    %.25s", disk[0].in ? disk[0].name : "-");
    say(menu_at == M_DRIVE2, " Drive 2:    %.25s", disk[1].in ? disk[1].name : "-");
    say(menu_at == M_TAPE, " Data pack:  %.25s", tape.in ? tape.name : "-");
    say(menu_at == M_CART, " Cartridge:  %.25s", cart.in ? cart.name : "-");
    say(menu_at == M_RESET, " Computer reset");
    say(menu_at == M_GAME_RESET, " Cartridge reset");
    say(menu_at == M_TIMING, " Timing:     %s", adam.m1_wait ? "a real ADAM's" : "MAME's");
    say(menu_at == M_KEYS, " Keys");
    say(menu_at == M_BACK, " Back to the ADAM");
    row = PAGE_ROWS - 4;
    say(0, " Disk writes go to the card.");
    say(0, " Speech card: %s", speech_card() ? "in" : "no /BIOS/sp0256-al2.bin");
    row = PAGE_ROWS - 1;
    say(0, " Arrows, Return. F10: back");
}

static void restart(bool game) {
    flush_all();
    adam_reset(game);
    lists_reset_sound();
    speech_reset();
    keys_reset();
}

static void menu_open(void) {
    running = false;
    page_show();
    menu_at = M_BACK;
    pick_for = -1;
    keys_on = false;
    draw_menu();
}

static void menu_close(void) {
    page_hide();
    running = true;
    keys_reset();
}

// item it's file picked: 0 none, else files[i - 1]
static void picked(int it, int i) {
    const int d = it == M_DRIVE1 ? IM_DISK1 : it == M_DRIVE2 ? IM_DISK2 : it == M_TAPE ? IM_TAPE : IM_CART;
    image_t *im = image(d);
    flush_all();
    im->in = false;
    if (d <= IM_DISK2) adamnet_disk_eject(d);
    else if (d == IM_TAPE) adamnet_tape_eject();
    else adam_cart_set(NULL, 0);
    if (i > 0) {
        page_clear(&adam.vdp);
        if (!load_image(d, &files[i - 1].f, files[i - 1].lname)) {
            im->in = false;
            if (d == IM_CART) adam_cart_set(NULL, 0);
        }
    }
    if (d == IM_CART) {                             // a cartridge goes in with the power off
        restart(cart_is_game());
        menu_close();
    }
}

static void menu_key(const cvkey_t *k) {
    if (!k->down) return;
    if (keys_on) {
        keys_on = false;
        draw_menu();
        return;
    }
    const uint8_t u = k->usage;
    const bool up = u == 0x52, down = u == 0x51, enter = u == 0x28 || u == 0x58, esc = u == 0x29, f10 = u == 0x43;
    if (pick_for >= 0) {
        if (up && pick_at > 0) pick_at--;
        if (down && pick_at < nfiles) pick_at++;
        if (esc) pick_for = -1;
        if (enter) {
            const int it = pick_for;
            pick_for = -1;
            picked(it, pick_at);
            if (!running) draw_menu();
            return;
        }
        draw_menu();
        return;
    }
    if (up && menu_at > 0) menu_at--;
    if (down && menu_at < M_ITEMS - 1) menu_at++;
    if (f10 || esc) {
        menu_close();
        return;
    }
    if (enter) {
        switch (menu_at) {
        case M_DRIVE1:
        case M_DRIVE2: list_folder(".dsk"); break;
        case M_TAPE: list_folder(".ddp"); break;
        case M_CART: list_folder(".col.rom"); break;
        case M_RESET: restart(false); menu_close(); return;
        case M_GAME_RESET: restart(true); menu_close(); return;
        case M_KEYS: keys_on = true; break;
        case M_TIMING: adam.m1_wait ^= 1; break;
        default: menu_close(); return;
        }
        if (menu_at <= M_CART) {
            pick_for = menu_at;
            pick_at = pick_top = 0;
        }
    }
    draw_menu();
}

// ---- the controllers --------------------------------------------------------------------
static cvplayers_t players;
static bool pad_home;                           // a pad's Home: the menu

// the keypad's code (as the console reads its 4 lines) for a USB pad's other buttons
static uint8_t pad_key(uint32_t b) {
    if (b & GP_NORTH) return 0x9;               // *
    if (b & GP_WEST) return 0x6;                // #
    if (b & GP_L) return 0xD;                   // 1
    if (b & GP_R) return 0x7;                   // 2
    if (b & GP_ZL) return 0xC;                  // 3
    if (b & GP_ZR) return 0x2;                  // 4
    return 0xF;
}

static void controllers(void) {
    uint8_t joy[2], fire[2], key[2];
    cvf_input(&joy[0], &fire[0], &key[0]);
    cvf_input2(&joy[1], &fire[1], &key[1]);
    for (int n = 0; n < CVUSB_PAD_MAX; n++) {
        gamepad_t g;
        if (!cvusb_pad(n, &g)) continue;
        const int who = cvplayers_pad(&players, n, &g);
        const uint32_t d = cvusb_pad_dirs(&g);
        joy[who] &= (uint8_t)~((d & GP_UP ? 1 : 0) | (d & GP_RIGHT ? 2 : 0) | (d & GP_DOWN ? 4 : 0) | (d & GP_LEFT ? 8 : 0));
        if (g.buttons & GP_SOUTH) fire[who] &= (uint8_t)~1;
        if (g.buttons & GP_EAST) fire[who] &= (uint8_t)~2;
        if ((key[who] & 15) == 15) key[who] = pad_key(g.buttons);
        if (g.buttons & GP_HOME) pad_home = true;
    }
    for (int n = 0; n < 2; n++) {
        adam.joy[n] = (uint8_t)(0xB0 | (joy[n] & 15) | (fire[n] & 1) << 6);
        adam.kpad[n] = (uint8_t)(0xB0 | (key[n] & 15) | (fire[n] & 2) << 5);
    }
}

// ---- the note -------------------------------------------------------------------------------
static void note(void) {
    static char s[33];
    snprintf(s, sizeof s, "ADAM %lu late %lu.%lums", (unsigned long)late, (unsigned long)(worst_us / 1000),
             (unsigned long)(worst_us / 100 % 10));
    cvf_note(s);
}

// ---- the start ------------------------------------------------------------------------------
static void __attribute__((noreturn)) fail(const char *why, const char *more) {
    page_clear(&adam.vdp);
    row = 2;
    say(0, " ADAM");
    row = 5;
    say(0, " %s", why);
    if (more) say(0, " %.38s", more);
    row = PAGE_ROWS - 2;
    say(0, " RESET: back to the menu");
    cvf_note(why);
    for (;;) service();
}

int main(void) {
    static const cvf_config_t cfg = {gbkernel_bin, GBKERNEL_BIN_LEN, handoff_bin, HANDOFF_BIN_LEN};
    cvf_start(&cfg);
    cvd_start();
    cvf_note(NAME);
    lists_init();
    page_init(&adam.vdp);
    page_on = true;
    row = 2;
    say(0, " ADAM");
    cvusb_start();
    if (!cvpsram_init()) fail("The PSRAM doesn't answer", NULL);

    // the card, and the file the menu started the plugin with
    const cvl_t *b = cvf_launch();
    const bool launched = b && b->path[0];
    fs_file_t lf;
    bool card = false;
    if (launched) {
        card = cvsd_open_launched(&fs, b, true, &lf) == FS_OK;
        snprintf(folder, sizeof folder, "%s", b->path);
        char *slash = strrchr(folder, '/');
        if (slash && slash != folder) *slash = 0;
        else snprintf(folder, sizeof folder, "/");
    } else if (cvsd_init() && fs_mount(&fs, cvsd_read) == FS_OK) {
        fs_set_writer(&fs, cvsd_write);
        card = true;
    }
    if (!card) fail("The card won't read", NULL);
    if (!load_bios()) fail(bios_problem, "MAME's adam.zip goes in /BIOS");
    speech_init(load_al2() ? al2 : NULL);

    adam.ram = ram;
    adam.xram = PS(PS_XRAM);
    adam.os7 = os7;
    adam.wp = wp;
    adam.eos = eos;
    adam.sgm = true;                // the Super Game Module's AY: a game that doesn't use it doesn't hear it
    adam.ctrl[0] = adam.ctrl[1] = true;
    adamnet_init();

    if (launched) {
        const char *slash = strrchr(b->path, '/');
        const char *name = slash ? slash + 1 : b->path;
        page_clear(&adam.vdp);
        cvsd_launched_file(b, &lf);
        const int d = ext_is(name, ".dsk") ? IM_DISK1 : ext_is(name, ".ddp") ? IM_TAPE : IM_CART;
        if (!load_image(d, &lf, name)) fail("This file won't load:", name);
    }
    cvf_on_exit(on_exit_save);

    adam_init();
    if (cart_is_game()) adam_reset(true);
    running = true;
    page_hide();

    for (;;) {
        cvf_task(time_us_32());
        cvusb_task();
        cvkey_t k;
        while (cvusb_key(&k)) {
            if (!running) menu_key(&k);
            else if (keys_event(&k) == KEYS_MENU) menu_open();
        }
        if (pending && cvf_publish(list, len)) pending = false;
        if (pending || cvf_frames() == seen) continue;
        const uint32_t frames = cvf_frames();
        if (seen && frames - seen > 1) late += frames - seen - 1;
        seen = frames;
        if (!running) {
            make_list();
            continue;
        }
        const uint32_t t0 = time_us_32();
        controllers();
        if (pad_home) {
            pad_home = false;
            menu_open();
            make_list();
            continue;
        }
        keys_frame();
        adam_frame();
        speech_run(adam_now());
        pcm_frame(adam_now());
        make_list();
        const uint32_t us = time_us_32() - t0;
        if (us > worst_us) worst_us = us;
        for (int d = IM_DISK1; d <= IM_TAPE; d++) flush_image(d, 1);
        if ((frames & 63) == 0) note();
    }
}
