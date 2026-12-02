// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart
//
// Jungle King: Taito's Jungle King (1982) on the ColecoVision, from your own
// MAME set (junglek.zip: NEEDS /ARCADE/junglek.zip, wherever the menu found
// it, or under an older menu /ARCADE, then /JUNGLEK and /JUNGLEK.ZIP).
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
// Keypad 3 (or a USB pad's Home) opens the settings page: the board's DIP
// switches by MAME's names (lib/dips, src/junglek_dips.h), kept in
// junglek.dip next to the set. The game reads them as it starts, so a
// change starts it again. The card's file system shares its RAM with the
// picture's buffers (jkcart.c), so the card is mounted again to save a
// change, just before the board starts again. Built with DIPS_NO_CREATE
// (CMakeLists.txt): the plugin has too little RAM for the file system's
// fs_create(), so it writes only into a junglek.dip that's there, which
// the menu makes from firmware 1.14 (USES dips); under an older menu the
// page says a change isn't saved.
//
// The note on the menu after RESET: "JK 14/s 0 late 15.1ms", the pictures
// a second, the lists the console ran again because the next wasn't ready
// (its sound repeats), and the longest list's work in the last second.
#include <string.h>

#include "pico/stdlib.h"

#include "arcade/arcroms.h"
#include "cvdiag.h"
#include "cvframes.h"
#include "cvinput.h"
#include "cvsd.h"
#include "cvusb.h"
#include "dips/dipsarc.h"
#include "dips/dipscard.h"
#include "font8.h"
#include "gbkernel.h"
#include "handoff.h"
#include "jk.h"
#include "jkcart.h"
#include "jkroms.h"
#include "junglek_dips.h"

static arc_coin_t coin;
static arc_late_t late;
static uint8_t list[CVF_LIST_MAX];
static dips_t dips;                     // the settings page and the board's switches
static char dips_dir[FS_LNAME];
static const char *dips_where;          // the set's folder, where junglek.dip is (dips_dir, or "/")
static uint32_t pics;                   // jk_run.pictures at the last note

// ---- the ROMs ------------------------------------------------------------------------------
static uint8_t main_rom[JK_MAIN_ROM], snd_rom[JK_SOUND_ROM], gfx[JK_GFX_ROM], prom[JK_PROM];
static uint8_t *const region[] = {main_rom, snd_rom, gfx, prom};
static arc_rom_t roms[JK_NROMS];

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
        const int np = arc_dac_silence(&jk_dac, psg);
        pending_len = arc_screen_plain_list(&jk_screen, list, psg, np);
        pending = true;
    }
    if (cvf_publish(list, pending_len)) pending = false;
}

// a screen of text: the name, then up to three lines (rows 8, 10 and 11)
static void message(const char *l0, const char *l1, const char *l2, const char *l3) {
    const char *row[24] = {0};
    uint8_t fg[24] = {0};
    row[3] = "JUNGLE KING", fg[3] = 11;
    row[7] = l0, fg[7] = 15;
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
                arc_screen_span(&jk_screen, (unsigned)(b * 256 + cx * 8 + r), c);
            }
        }
        arc_screen_band(&jk_screen, (unsigned)b);
    }
    arc_screen_done(&jk_screen);
}

static void __attribute__((noreturn)) stop(const char *l0, const char *l1, const char *l2, const char *l3,
                                           const char *note) {
    message(l0, l1, l2, l3);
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
// Returns the settings page's keys (lib/dips): keypad 3 or a pad's Home
// opens and closes it, 0 is the factory's settings.
static unsigned inputs(void) {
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
    return dips_keys(up, down, left, right, jump, key, -1, buttons & GP_HOME);
}

// ---- the settings page (lib/dips's dips_frame()) -----------------------------------------
// the board's switches as the page has them (jk_init sets MAME's: after it,
// every time); the page's ports are DSW1, DSW3 and DSW2 (junglek_dips.h)
static void set_dips(void) {
    jk.dsw1 = dips_port(&dips, 0, jk.dsw1);
    jk.dsw3 = dips_port(&dips, 1, jk.dsw3);
    jk.dsw2 = dips_port(&dips, 2, jk.dsw2);
}

// The game stops while it's up; the lists are plain ones, the page and silence.
static void page_open(void *ctx) {
    (void)ctx;
    dips_arc_open(&jk_screen);
}

static void page_list(void *ctx) {
    (void)ctx;
    uint8_t psg[10];
    const size_t n = dips_arc_list(&dips, &jk_screen, list, psg, arc_dac_silence(&jk_dac, psg));
    while (!cvf_publish(list, n)) serve();
    arc_late_published(&late);
}

// The page closed: nothing changed, and the game's picture comes back; or
// the switches changed and the board starts again with them. The card's
// file system is in the picture's buffers, which the game was using: it's
// mounted again there to save the change, with the board's state as the
// sector's scratch (as for the ROMs), and jkcart_start() clears both.
static void page_back(void *ctx, bool changed) {
    (void)ctx;
    if (changed) {
        fs_t *fs = jkcart_fs();
        dips.saved = false;
        if (fs_mount(fs, cvsd_read) == FS_OK) {
            fs_set_writer(fs, cvsd_write);
            dips.saved = dips_save(&dips, fs, dips_where, (uint8_t *)&jk);
        }
        if (!dips.saved) cvf_note("JK: settings not saved");
        jkcart_start(main_rom, snd_rom, gfx, prom);
        set_dips();
        pics = jk_run.pictures;
    } else {
        jkcart_redraw();
    }
    arc_late_start(&late, cvf_frames(), cvf_waiting());
}

static const dips_calls_t page_calls = {page_open, page_list, page_back};

int main(void) {
    static const cvf_config_t cfg = {gbkernel_bin, GBKERNEL_BIN_LEN, handoff_bin, HANDOFF_BIN_LEN};
    cvf_start(&cfg);
    cvd_start();
    cvusb_start();
    jkcart_init();
    cvf_note("JK: loading");
    message("", "LOADING THE ROMS", "", "");

    // the ROMs, from the set the menu found and the rest of its folder, or
    // under an older menu /ARCADE, then /JUNGLEK (loose, or a zip) and
    // /JUNGLEK.ZIP, through the board's state as the scratch (jk_init
    // clears it after)
    for (int i = 0; i < JK_NROMS; i++)
        roms[i] = (arc_rom_t){jk_roms[i].name, jk_roms[i].size, jk_roms[i].crc, region[jk_roms[i].region] + jk_roms[i].at};
    if (!cvsd_card_in() || !cvsd_init() || fs_mount(jkcart_fs(), cvsd_read) != FS_OK)
        stop("", "NO CARD", "", "", "JK: no card");
    bool menu;
    const uint32_t found = arc_roms_need(jkcart_fs(), 0, CVPLUGIN_NEED0, "/JUNGLEK", "/JUNGLEK.ZIP", roms, JK_NROMS,
                                         (uint8_t *)&jk, sizeof jk, tick, &menu);
    if (found != ARC_ROMS_ALL(JK_NROMS)) {
        const char *first;
        const int missing = arc_roms_missing(roms, JK_NROMS, found, &first);
        static char l2[40], note[48];
        put_s(put_s(put_u(put_s(put_u(l2, (unsigned long)missing), " OF "), JK_NROMS), " MISSING, FIRST"), "");
        put_s(put_s(put_u(put_s(note, "JK: "), (unsigned long)missing), " ROMs missing: "), first);
        note[32] = 0;
        if (menu) {                     // the set the menu gave: it asks for another next time
            cvsd_need_bad(0);
            stop("THAT ISN'T JUNGLE KING'S SET", "PICK IT AGAIN NEXT TIME", l2, first, note);
        }
        stop("PUT MAME'S JUNGLEK.ZIP", "IN /ARCADE ON THE CARD", l2, first, note);
    }
    while (pending) tick();             // (the last plain list taken)

    // the settings, from junglek.dip next to the set if it's there (the
    // board's state the sector's scratch: jk_init clears it)
    dips_init(&dips, &junglek_dips);
    dips_where = dips_folder(jkcart_fs(), "/JUNGLEK", dips_dir);
    dips_load(&dips, jkcart_fs(), dips_where, (uint8_t *)&jk);

    // the board, its sound and its picture
    if (!jkcart_start(main_rom, snd_rom, gfx, prom)) stop("", "THE PICTURE WON'T FIT", "", "", "JK: no squeeze");
    set_dips();
    arc_late_start(&late, cvf_frames(), cvf_waiting());
    cvf_note("JK");
    uint32_t t_note = time_us_32(), worst = 0;
    for (;;) {
        const uint32_t t0 = time_us_32();
        const unsigned page = inputs();
        if (dips_frame(&dips, page, NULL, dips_where, NULL, &page_calls, NULL)) {
            const size_t len = jkcart_list(list);
            const uint32_t work = time_us_32() - t0;
            if (work > worst) worst = work;
            while (!cvf_publish(list, len)) serve();
            arc_late_published(&late);
        }
        serve();
        if (time_us_32() - t_note >= 1000000) {
            static char note[40];
            char *p = put_s(note, "JK ");
            p = put_s(put_u(p, jk_run.pictures - pics), "/s ");
            p = put_s(put_u(p, arc_late(&late, cvf_frames(), cvf_waiting())), " late ");
            p = put_s(put_u(put_s(put_u(p, worst / 1000), "."), worst % 1000 / 100), "ms");
            cvf_note(note);
            pics = jk_run.pictures;
            worst = 0;
            t_note += 1000000;
        }
    }
}
