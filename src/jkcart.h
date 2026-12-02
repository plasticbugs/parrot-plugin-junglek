// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart
//
// jkcart.h -- a list's work, for the cart (main.c) and the bench
// (test/bench.c) alike: run the board for the list's time, draw what of
// the picture fits, make the list's samples, and the list.
#ifndef JKCART_H
#define JKCART_H

#include <stddef.h>
#include <stdint.h>

#include "arcade/arcdac.h"
#include "arcade/arcrun.h"
#include "arcade/arcscreen.h"
#include "cvsd.h"                       // fs_t

// the console DAC's levels for 1.0 of the board's output: a played minute
// measures -24.0 dBFS rms in tools/loudness.sh (cartridges -20.5 to -23.9;
// 1500 was -25.5). The yell, a 1-bit sample at the DAC's full swing, goes
// through arcdac's soft knee either way (5% of the samples at 2000)
#ifndef JK_LEVELS
#define JK_LEVELS 2000.0f
#endif
// The picture's bands of 8 lines (24 a picture) drawn in a list: while
// the list's work, as estimated, leaves room for one more under
// JK_BUDGET_US, JK_BANDS_MIN to JK_BANDS_MAX. The estimate is the board's
// cycles run (the idle rounds skipped not counted) and the bands drawn so
// far, at the costs tools/armcount measures for each (test/bench.c,
// fitted to 1,900 lists of a played game); the sound and the rest cost
// about the same each list. Deterministic, so the bench's count is the
// cart's.
#ifndef JK_BUDGET_US
#define JK_BUDGET_US 13000
#endif
#define JK_FIXED_US 5160                // the sound, the collisions, the list and the rest
#define JK_MAIN_NS 101                  // a cycle run by the main CPU
#define JK_SOUND_NS 79                  // by the sound CPU
#define JK_BAND_SAME_US 182             // a band drawn that hasn't changed
#define JK_BAND_NEW_US 900              // one that has (squeezed and sent)
#ifndef JK_BANDS_MIN
#define JK_BANDS_MIN 2
#endif
#ifndef JK_BANDS_MAX
#define JK_BANDS_MAX 8
#endif

extern arc_screen_t jk_screen;
extern arc_dac_t jk_dac;
extern arc_run_t jk_run;
// the card's file system: needed only to load the ROMs, so it shares its
// RAM with the picture's buffers, which are needed only after
fs_t *jkcart_fs(void);

void jkcart_init(void);                 // before anything is drawn (jk_screen, jk_dac)
// the ROMs are in: the board, its sound and its picture. 0 if the picture
// can't be squeezed (it always can: a check)
int jkcart_start(const uint8_t *main_rom, const uint8_t *snd_rom, const uint8_t *gfx, const uint8_t *prom);
// one list into out (CVF_LIST_MAX of room), with the inputs as they are now
// (jk.in0 and jk.in2): its length
size_t jkcart_list(uint8_t *out);
// the whole picture again, from the next list on: something else (the
// settings page) was drawn over it, so the picture being drawn, or the last
// one, starts again from its first band and every band is sent
void jkcart_redraw(void);
// the bands drawn so far, and those of them that changed (the bench's numbers)
extern uint32_t jkcart_bands, jkcart_changed;

#endif
