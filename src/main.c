// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart
//
// Jungle King: Taito's Jungle King (1982) on the ColecoVision, from your own
// MAME set (junglek.zip, in /JUNGLEK on the card or as /JUNGLEK.ZIP).
//
// The board (jk.c, jkvid.c) runs as MAME 0.288 runs it, a list at a time
// (lib/arcade): each list runs it for the list's 16.86 ms, sends 100
// samples of its sound (jksnd.c) and as much of the picture as fits. The
// picture is the board's 256 x 224 turned the right way up (the game is
// ROT180) and squeezed to 192 lines with the score lines at the top and
// the credit line at the bottom kept whole; it's drawn a few bands a list
// and sent as the lists can carry it, so the game runs at its own speed
// and the picture keeps up as it can.
//
// The controls are every arcade plugin's: the stick, either fire button
// to jump, keypad * or # for a coin, 1 and 2 to start. A USB pad: the
// d-pad or left stick, any face button, - for a coin, + to start.
//
// The note on the menu after RESET: "JK 14/s 0 late 15.1ms", the pictures
// a second, the lists the console ran again because the next wasn't ready
// (its sound repeats), and the longest list's work in the last second.
#include <string.h>

#include "pico/stdlib.h"

#include "arcade/arcdac.h"
#include "arcade/arclist.h"
#include "arcade/arcroms.h"
#include "arcade/arcrun.h"
#include "arcade/arcscreen.h"
#include "cvdiag.h"
#include "cvframes.h"
#include "cvinput.h"
#include "cvsd.h"
#include "cvusb.h"
#include "font8.h"
#include "gbkernel.h"
#include "handoff.h"
#include "jk.h"
#include "jkroms.h"
#include "jksnd.h"
#include "jkvid.h"
#include "scalen/scfit.h"

// the console DAC's levels for 1.0 of the board's output (tools/loudness.sh)
#ifndef JK_LEVELS
#define JK_LEVELS 1500.0f
#endif
// the picture's bands of 8 lines drawn a list (24 a picture)
#ifndef JK_BANDS_PER_LIST
#define JK_BANDS_PER_LIST 6
#endif

static arc_screen_t screen;
static arc_dac_t dac;
static arc_run_t run;
static arc_coin_t coin;
static arc_late_t late;
static uint8_t list[CVF_LIST_MAX];

// ---- the ROMs ------------------------------------------------------------------------------
static uint8_t main_rom[JK_MAIN_ROM], snd_rom[JK_SOUND_ROM], gfx[JK_GFX_ROM], prom[JK_PROM];
static uint8_t *const region[] = {main_rom, snd_rom, gfx, prom};
static arc_rom_t roms[JK_NROMS];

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
} game_t;
// the card's file system is needed only to load the ROMs, and the game's
// buffers only after
static union {
    fs_t fs;
    game_t g;
} u;
#define G (u.g)
static uint32_t line_hash[JK_H];        // each source line's hash in the last picture it was made for
static uint8_t line_new[JK_H];          // the last picture it changed in (its number's low byte)
static int win_lo, win_n;
static scfit_squeeze_t q;
static uint8_t cm[64];                  // each pen's colour, as the palette is now
static uint32_t pic_no;
static int next_band = -1;              // the next band to draw, -1 none
static bool full;                       // every band to be sent (the first picture)

static uint8_t colour_of(uint32_t rgb) { return arc_nearest(rgb, 0); }

static void vblank(void) {
    const int k = arc_run_vblank(&run, jk_time());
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
                line_new[y] = (uint8_t)pic_no;
            }
        }
        changed |= line_new[y] == (uint8_t)pic_no;   // (a match 256 pictures on only sends a band again)
    }
    return changed;
}

static void draw_bands(int n) {
    uint8_t line[JK_W];
    for (; n > 0 && next_band >= 0; n--) {
        const int b = next_band;
        if (band_lines(q.band_lo[b], q.band_hi[b])) {
            // scfit_squeeze_row reads the picture's lines by number: give it
            // where line 0 would be, the window holding lines win_lo on
            const uint8_t *base = (const uint8_t *)((uintptr_t)&G.win[0][0] - (uintptr_t)win_lo * JK_W);
            for (int r = b * 8; r < b * 8 + 8; r++) {
                scfit_squeeze_row(&q, base, JK_W, JK_W, r, line);
                for (int cx = 0; cx < 32; cx++)
                    arc_screen_span(&screen, (unsigned)(b * 256 + cx * 8 + (r & 7)), line + cx * 8);
            }
            arc_screen_band(&screen, (unsigned)b);
        }
        if (++next_band == q.bands) {
            next_band = -1;
            full = false;
            arc_screen_done(&screen);
        }
    }
}

// ---- the console ------------------------------------------------------------------------------
static bool pending;                    // a list made and not taken yet
static size_t pending_len;

static void serve(void) {
    cvf_task(time_us_32());
    cvusb_task();
}

// between the card's sectors: the console gets plain lists (the message, silence)
static void tick(void) {
    serve();
    if (!pending) {
        uint8_t psg[10];
        const int np = arc_dac_silence(&dac, psg);
        pending_len = arc_screen_plain_list(&screen, list, psg, np);
        pending = true;
    }
    if (cvf_publish(list, pending_len)) pending = false;
}

// a screen of text: the name, then up to three lines (rows 8, 10 and 11)
static void message(const char *l1, const char *l2, const char *l3) {
    const char *row[24] = {0};
    uint8_t fg[24] = {0};
    row[3] = "JUNGLE KING", fg[3] = 11;
    row[8] = l1, fg[8] = 15;
    row[10] = l2, fg[10] = 14;
    row[11] = l3, fg[11] = 14;
    for (int b = 0; b < 24; b++) {
        const size_t len = row[b] ? strlen(row[b]) : 0;
        for (int cx = 0; cx < 32; cx++) {
            int ch = cx >= 4 && (size_t)(cx - 4) < len ? row[b][cx - 4] : ' ';
            if (ch >= 'a' && ch <= 'z') ch -= 32;
            if (ch < 32 || ch > 95) ch = '?';
            for (int r = 0; r < 8; r++) {
                uint8_t c[8];
                for (int i = 0; i < 8; i++) c[i] = (font8[ch - 32][r] >> (7 - i) & 1) ? fg[b] : ARC_BLACK;
                arc_screen_span(&screen, (unsigned)(b * 256 + cx * 8 + r), c);
            }
        }
        arc_screen_band(&screen, (unsigned)b);
    }
    arc_screen_done(&screen);
}

static void __attribute__((noreturn)) stop(const char *l1, const char *l2, const char *l3, const char *note) {
    message(l1, l2, l3);
    cvf_note(note);
    for (;;) tick();
}

// small numbers into text (no printf: it's 6 KB)
static char *put_u(char *p, unsigned long v) {
    char t[12];
    int n = 0;
    do t[n++] = (char)('0' + v % 10); while (v /= 10);
    while (n) *p++ = t[--n];
    *p = 0;
    return p;
}
static char *put_s(char *p, const char *s) {
    while (*s) *p++ = *s++;
    *p = 0;
    return p;
}

// ---- player 1 -----------------------------------------------------------------------------------
static void inputs(void) {
    uint8_t joy, fire, lines;
    cvf_input(&joy, &fire, &lines);     // low = pressed
    const int key = cvin_decode_key(lines);
    uint32_t dirs = 0, buttons = 0;
    gamepad_t p;
    if (cvusb_pad(0, &p)) {
        dirs = cvusb_pad_dirs(&p);
        buttons = p.buttons;
    }
    const bool up = !(joy & 1) || (dirs & GP_UP), right = !(joy & 2) || (dirs & GP_RIGHT);
    const bool down = !(joy & 4) || (dirs & GP_DOWN), left = !(joy & 8) || (dirs & GP_LEFT);
    const bool jump = (fire & 3) != 3 || (buttons & (GP_SOUTH | GP_EAST | GP_WEST | GP_NORTH));
    const bool coin_key = key == CVIN_STAR || key == CVIN_HASH || (buttons & GP_MINUS);
    const bool start1 = key == 1 || (buttons & GP_PLUS), start2 = key == 2;
    // IN0: 01 left, 02 right, 04 down, 08 up, 10 jump; IN2: 20 coin, 40 and 80 the starts (all active low)
    jk.in0 = (uint8_t)~((left ? 0x01 : 0) | (right ? 0x02 : 0) | (down ? 0x04 : 0) | (up ? 0x08 : 0) | (jump ? 0x10 : 0));
    const bool coin_switch = arc_coin(&coin, coin_key);
    jk.in2 = (uint8_t)~((coin_switch ? 0x20 : 0) | (start1 ? 0x40 : 0) | (start2 ? 0x80 : 0));
}

int main(void) {
    static const cvf_config_t cfg = {gbkernel_bin, GBKERNEL_BIN_LEN, handoff_bin, HANDOFF_BIN_LEN};
    cvf_start(&cfg);
    cvd_start();
    cvusb_start();
    arc_screen_init(&screen);
    arc_dac_init(&dac);
    cvf_note("JK: loading");
    message("LOADING THE ROMS", "", "");

    // the ROMs, from /JUNGLEK (loose, or a zip) or /JUNGLEK.ZIP, through
    // the board's state as the scratch (jk_init clears it after)
    for (int i = 0; i < JK_NROMS; i++)
        roms[i] = (arc_rom_t){jk_roms[i].name, jk_roms[i].size, jk_roms[i].crc, region[jk_roms[i].region] + jk_roms[i].at};
    if (!cvsd_card_in() || !cvsd_init() || fs_mount(&u.fs, cvsd_read) != FS_OK)
        stop("NO CARD", "", "", "JK: no card");
    const uint32_t found = arc_roms_load(&u.fs, "/JUNGLEK", "/JUNGLEK.ZIP", roms, JK_NROMS, (uint8_t *)&jk, sizeof jk, tick);
    if (found != ARC_ROMS_ALL(JK_NROMS)) {
        const char *first;
        const int missing = arc_roms_missing(roms, JK_NROMS, found, &first);
        static char l2[40], note[48];
        put_s(put_s(put_u(put_s(put_u(l2, (unsigned long)missing), " OF "), JK_NROMS), " MISSING, FIRST"), "");
        put_s(put_s(put_u(put_s(note, "JK: "), (unsigned long)missing), " ROMs missing: "), first);
        note[32] = 0;
        stop("PUT JUNGLEK.ZIP IN /JUNGLEK", l2, first, note);
    }
    while (pending) tick();             // (the last plain list taken)

    // the board, its sound and its picture
    jk_init(main_rom, snd_rom, gfx, prom);
    jk.pal_dirty = true;
    jksnd_init(JK_LEVELS);
    scfit_squeeze_init(&q, JK_H, ARC_H, 16, 8);   // the two score lines and the credit line kept whole
    for (int b = 0; b < q.bands; b++)
        if (q.band_hi[b] - q.band_lo[b] + 1 > WIN) stop("A BAND READS TOO MANY LINES", "", "", "JK: WIN too small");
    full = true;
    jk_vblank_hook = vblank;
    arc_run_start(&run, jk_time(), ARC_CYCLES_Q16(JK_MAIN_HZ), 2600, 4);
    arc_late_start(&late, cvf_frames(), cvf_waiting());
    cvf_note("JK");
    uint32_t pics = 0, t_note = time_us_32(), worst = 0;
    for (;;) {
        const uint32_t t0 = time_us_32();
        inputs();
        jk_run_to(arc_run_next(&run));
        if (next_band < 0) {
            const int k = arc_run_picture(&run, screen.dirty);
            if (k >= 0) start_picture(k);
        }
        draw_bands(JK_BANDS_PER_LIST);
        int16_t pcm[ARC_PCM_N];
        jksnd_make(pcm, ARC_PCM_N);
        const size_t len = arc_screen_pcm_list(&screen, list, arc_dac_samples(&dac, pcm, ARC_PCM_N));
        const uint32_t work = time_us_32() - t0;
        if (work > worst) worst = work;
        while (!cvf_publish(list, len)) serve();
        arc_late_published(&late);
        serve();
        if (time_us_32() - t_note >= 1000000) {
            static char note[40];
            char *p = put_s(note, "JK ");
            p = put_s(put_u(p, run.pictures - pics), "/s ");
            p = put_s(put_u(p, arc_late(&late, cvf_frames(), cvf_waiting())), " late ");
            p = put_s(put_u(put_s(put_u(p, worst / 1000), "."), worst % 1000 / 100), "ms");
            cvf_note(note);
            pics = run.pictures;
            worst = 0;
            t_note += 1000000;
        }
    }
}
