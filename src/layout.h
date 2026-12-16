// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// layout.h -- where things are in the PSRAM (8 MB), for main.c and the
// armcount bench (test/bench.c).
#pragma once
#include "cvpsram.h"

#define PS_CART   0x000000u         // a cartridge, up to 4 MB
#define PS_DISK0  0x400000u         // drive 1's image, up to 1.25 MB
#define PS_DISK1  0x540000u         // drive 2's
#define PS_TAPE   0x680000u         // the data pack, 256K
#define PS_LBA    0x6C0000u         // the images' sectors on the card: 3 tables of 16K
#define PS_LIST   0x6D0000u         // the file list
#define PS_SAVE   0x6F0000u         // the ADAM's video chip while the plugin's page shows
#define PS_ZIP    0x700000u         // adam.zip while it's read: up to 256K
#define PS_SCRATCH 0x740000u        // 16K for the zip's 16K EOS chip
#define PS_XRAM   0x780000u         // the 64K expander
#define DISK_MAX  0x140000u
#define TAPE_MAX  0x40000u
#define CART_MAX  0x400000u
#define ZIP_MAX   0x40000u
#define LBA_MAX   (0x4000u / 4)
#define PS(off)   (CVPSRAM_CACHED + (off))
