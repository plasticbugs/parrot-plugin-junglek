// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart
//
// jkcart.c -- a list's work (jkcart.h). The board runs a list at a time
// (lib/arcade's arcrun.h): to the list's end, and `lead` cycles past it
// so the sound's writes are all made. Its picture is the one at the last
// VBLANK in the list's time, turned the right way up (the game is ROT180)
// and squeezed to 192 lines, the two score lines at the top and the
// credit line at the bottom kept whole (scfit). It's drawn a few bands a
// list; a picture the lists can't carry at once goes over the lists it
// takes, and the game runs on at its own speed meanwhile.
#include "jkcart.h"

#include <string.h>

#include "arcade/arclist.h"
#include "jk.h"
#include "jksnd.h"
#include "jkvid.h"
#include "scalen/scfit.h"

arc_screen_t jk_screen;
arc_dac_t jk_dac;
arc_run_t jk_run;

// ---- the picture ---------------------------------------------------------------------------
// The board's picture turned upright, in the console's colours, is made a
// band at a time: the source lines a band of the squeezed picture reads
// (scfit_squeeze_t's band_lo to band_hi, 11 at most) into a window, the
// lines the last band read too kept from it. A line's hash says whether it
// changed since the last picture, and a band none of whose lines did is
// left as the console has it.
#define WIN 11                          // (11 at most, for 224 lines to 192 with 16 and 8 kept)
typedef struct {
    jkvid_snap_t keep[2];               // the board at a VBLANK, a slot each (arcrun.h)
    uint8_t keep_cm[2][64];
    jkvid_snap_t cur;                   // the picture being drawn
    uint8_t cur_cm[64];
    jkvid_prep_t cur_p;
    uint8_t win[WIN][JK_W];             // source lines win_lo on
    uint8_t line_new[JK_H];             // the last picture each source line changed in (its number's low byte)
} game_t;
// the card's file system is needed only to load the ROMs, and the game's
// buffers only after
static union {
    fs_t fs;
    game_t g;
} u;
#define G (u.g)
fs_t *jkcart_fs(void) { return &u.fs; }
static uint32_t line_hash[JK_H];        // each source line's hash in the last picture it was made for
static int win_lo, win_n;
static scfit_squeeze_t q;
static uint8_t cm[64];                  // each pen's colour, as the palette is now
static uint32_t pic_no;
static int next_band = -1;              // the next band to draw, -1 none
static bool full;                       // every band to be sent (the first picture)

uint32_t jkcart_bands, jkcart_changed;

static uint8_t colour_of(uint32_t rgb) { return arc_nearest(rgb, 0); }

static void vblank(void) {
    const int k = arc_run_vblank(&jk_run, jk_time());
    jkvid_snap(&G.keep[k]);
    if (jk.pal_dirty) {
        jk.pal_dirty = false;
        uint32_t rgb[64];
        jkvid_palette(rgb);
        for (int i = 0; i < 64; i++) cm[i] = colour_of(rgb[i]);
    }
    memcpy(G.keep_cm[k], cm, sizeof cm);
}

static void start_picture(int k) {
    G.cur = G.keep[k];
    memcpy(G.cur_cm, G.keep_cm[k], sizeof G.cur_cm);
    jkvid_prep(&G.cur_p, &G.cur);
    pic_no++;
    next_band = 0;
    win_n = 0;
}

static uint32_t hash_line(const uint8_t *l) {
    uint32_t h = 0x811c9dc5u, w;
    for (int i = 0; i < JK_W; i += 4) {
        memcpy(&w, l + i, 4);
        h = (h ^ w) * 0x01000193u;
        h ^= h >> 15;
    }
    return h | 1;                       // (0: never made)
}

// source lines lo to hi into the window: whether any changed
static bool band_lines(int lo, int hi) {
    const int kept = win_n > 0 ? win_lo + win_n - lo : 0;    // the last band's lines this one reads too
    if (kept > 0 && lo > win_lo) memmove(G.win[0], G.win[lo - win_lo], (size_t)kept * JK_W);
    win_n = kept > 0 ? kept : 0;
    win_lo = lo;
    bool changed = full;
    for (int y = lo; y <= hi; y++) {
        if (y >= lo + win_n) {
            jkvid_row_up(&G.cur_p, y, G.cur_cm, G.win[win_n++]);
            const uint32_t h = hash_line(G.win[y - lo]);
            if (h != line_hash[y]) {
                line_hash[y] = h;
                G.line_new[y] = (uint8_t)pic_no;
            }
        }
        changed |= G.line_new[y] == (uint8_t)pic_no;   // (a match 256 pictures on only sends a band again)
    }
    return changed;
}

// the next band: drawn, and sent if it changed (returns whether it did)
static bool draw_band(void) {
    uint8_t line[JK_W];
    const int b = next_band;
    jkcart_bands++;
    const bool changed = band_lines(q.band_lo[b], q.band_hi[b]);
    if (changed) {
        jkcart_changed++;
        // scfit_squeeze_row reads the picture's lines by number: give it
        // where line 0 would be, the window holding lines win_lo on
        const uint8_t *base = (const uint8_t *)((uintptr_t)&G.win[0][0] - (uintptr_t)win_lo * JK_W);
        for (int r = b * 8; r < b * 8 + 8; r++) {
            scfit_squeeze_row(&q, base, JK_W, JK_W, r, line);
            for (int cx = 0; cx < 32; cx++)
                arc_screen_span(&jk_screen, (unsigned)(b * 256 + cx * 8 + (r & 7)), line + cx * 8);
        }
        arc_screen_band(&jk_screen, (unsigned)b);
    }
    if (++next_band == q.bands) {
        next_band = -1;
        full = false;
        arc_screen_done(&jk_screen);
    }
    return changed;
}


void jkcart_init(void) {
    arc_screen_init(&jk_screen);
    arc_dac_init(&jk_dac);
}

int jkcart_start(const uint8_t *main_rom, const uint8_t *snd_rom, const uint8_t *gfx, const uint8_t *prom) {
    if (!scfit_squeeze_init(&q, JK_H, ARC_H, 16, 8)) return 0;   // the two score lines and the credit line whole
    for (int b = 0; b < q.bands; b++)
        if (q.band_hi[b] - q.band_lo[b] + 1 > WIN) return 0;
    memset(&u, 0, sizeof u);            // (the file system's done with)
    memset(line_hash, 0, sizeof line_hash);
    full = true;
    next_band = -1;
    jk_init(main_rom, snd_rom, gfx, prom);
    jk.pal_dirty = true;
    jksnd_init(JK_LEVELS);
    jk_vblank_hook = vblank;
    arc_run_start(&jk_run, jk_time(), ARC_CYCLES_Q16(JK_MAIN_HZ), 2600, 4);
    return 1;
}

void jkcart_redraw(void) {
    full = true;
    if (pic_no) {                       // (before the first picture, full alone does it)
        next_band = 0;
        win_n = 0;
    }
}

static uint64_t ran(int cpu) { return jk_total(cpu) - jk_idle_cycles[cpu]; }

size_t jkcart_list(uint8_t *out) {
    const uint64_t main0 = ran(0), sound0 = ran(1);
    jk_run_to(arc_run_next(&jk_run));
    // the list's work so far, estimated (jkcart.h)
    uint32_t us = JK_FIXED_US + (uint32_t)((ran(0) - main0) * JK_MAIN_NS / 1000) +
                  (uint32_t)((ran(1) - sound0) * JK_SOUND_NS / 1000);
    if (next_band < 0) {
        const int k = arc_run_picture(&jk_run, jk_screen.dirty);
        if (k >= 0) start_picture(k);
    }
    for (int n = 0; n < JK_BANDS_MAX && next_band >= 0; n++) {
        if (n >= JK_BANDS_MIN && us + JK_BAND_NEW_US > JK_BUDGET_US) break;
        us += draw_band() ? JK_BAND_NEW_US : JK_BAND_SAME_US;
    }
    int16_t pcm[ARC_PCM_N];
    jksnd_make(pcm, ARC_PCM_N);
    return arc_screen_pcm_list(&jk_screen, out, arc_dac_samples(&jk_dac, pcm, ARC_PCM_N));
}
