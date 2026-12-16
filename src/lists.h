// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// lists.h -- each TV frame's list for the console: the ADAM's video chip
// and sound chip (lib/tms9918's mirror, lib/ay2sn), or, while the speech
// card talks or a program plays samples through the volumes (pcm.h),
// samples back to back with the picture's changes between them
// (lib/arcade). The plugin and the armcount bench (test/bench.c)
// make their lists here.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void lists_init(void);
void lists_reset_sound(void);       // after the ADAM's reset
// The next list into list (CVF_LIST_MAX): its length. adam_on false: the
// plugin's page shows, so the sound is quiet and the speech waits.
size_t lists_make(uint8_t *list, bool adam_on);
