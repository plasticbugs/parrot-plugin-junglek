// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria
//
// jkvid.h -- the Taito SJ board's video as MAME 0.288's taitosj_v.cpp has
// it: three 256 x 256 tile layers with column scroll, 24 sprites, a
// priority PROM, a palette of 64 pens in RAM, and the collision registers
// the game reads (sprite against sprite, sprite against each layer), made
// at each VBLANK as MAME's screen update makes them.
//
// The picture is made a line at a time from a snapshot of the video state
// (jkvid_snap), so the board can run on while the plugin draws it. The
// character RAM isn't in the snapshot: the game rewrites it only when a
// scene loads.
#ifndef JKVID_H
#define JKVID_H

#include <stdint.h>

#define JKVID_CLEAR 0x40                // MAME's TRANSPARENT_PEN

// what a picture is drawn from (3.3 KB): the tile maps, and the rest
typedef struct {
    uint8_t colscroll[0x60];            // d000-d05f
    uint8_t spr[0x80];                  // the page of d100-d1ff shown
    uint8_t scroll[6], colorbank[2], video_mode, priority;
} jkvid_regs_t;
typedef struct {
    uint8_t vram[3][0x400];             // c400-cfff: the layers' tiles
    jkvid_regs_t r;
} jkvid_snap_t;

// worked out from a snapshot, for drawing it
typedef struct {
    const uint8_t (*vram)[0x400];       // the layers' tiles
    uint8_t fx, fy;                     // the global flips
    uint8_t order[4];                   // bottom first: 0 the sprites, 1-3 the layers
    uint8_t on[3];                      // each layer enabled
    uint8_t sx[3];                      // each layer's x scroll (mod 256)
    uint8_t sy[3][32];                  // each layer's y scroll, a source column each
    uint8_t lcolor[3];                  // each layer's colour (pens color * 8 + 1..7)
    uint16_t lbase[3];                  // each layer's characters in the character RAM
    uint8_t bg;                         // the background's pen
    uint8_t nspr;                       // sprites shown, in drawing order (bottom first)
    struct {
        int16_t x;                      // after the flips
        uint8_t y, code, color, flipx, flipy;
        uint16_t base;                  // its characters in the character RAM
    } spr[24];
    uint8_t clip_x0, clip_x1;           // the sprites' visible columns
} jkvid_prep_t;

void jkvid_init(void);                  // the PROM's drawing orders (after jk_init sets jk.prom)
void jkvid_vblank(void);                // the screen update's collision registers (jk.c calls it)
void jkvid_snap(jkvid_snap_t *s);       // the video state now
void jkvid_prep(jkvid_prep_t *p, const jkvid_snap_t *s);
// the same from the registers and tile maps apart (the board's own, live)
void jkvid_prep_from(jkvid_prep_t *p, const jkvid_regs_t *r, const uint8_t (*vram)[0x400]);
// bitmap line y (0-255; 16-239 are shown): 256 pens, 0-63
void jkvid_row(const jkvid_prep_t *p, int y, uint8_t *out);
// upright line Y (0-223, the game turned the right way up: it's ROT180),
// each pen through cm (64 entries: the console's colour for each pen)
void jkvid_row_up(const jkvid_prep_t *p, int Y, const uint8_t *cm, uint8_t *out);
// the 64 pens' colours, 0xRRGGBB, from the palette RAM (MAME's set_pens)
void jkvid_palette(uint32_t *rgb);

#endif
