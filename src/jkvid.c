// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria
//
// jkvid.c -- the Taito SJ board's video, from MAME 0.288's taitosj_v.cpp
// (jkvid.h). MAME draws each layer into a 256 x 256 bitmap and copies it
// through its scroll; this works out each pixel from the tiles instead,
// which gives the same pixels: a layer's pixel at (x, y) on the screen is
// its bitmap's at ((x - scrollx) & 255, (y - scrolly[column]) & 255), and
// a flipped bitmap is the plain one turned round.
#include "jkvid.h"

#include <string.h>

#include "jk.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#define JKV_HOT __attribute__((section(".time_critical.jkvid")))
#else
#define JKV_HOT
#endif

static uint8_t draw_order[32][4];       // MAME's m_draw_order: [priority][0 bottom .. 3 top]
static uint32_t spread[256];            // a byte's 8 bits, each to its own nibble (bit 0 to nibble 0)
static uint8_t rev8[256];               // a byte's bits the other way round

void jkvid_init(void) {
    // compute_draw_order
    for (int i = 0; i < 32; i++) {
        int mask = 0;
        for (int j = 3; j >= 0; j--) {
            int data = jk.prom[0x10 * (i & 0x0f) + mask] & 0x0f;
            data = (i & 0x10) ? data >> 2 : data & 3;
            mask |= 1 << data;
            draw_order[i][j] = (uint8_t)data;
        }
    }
    for (int b = 0; b < 256; b++) {
        uint32_t v = 0;
        for (int k = 0; k < 8; k++)
            if (b & (1 << k)) v |= 1u << (4 * k);
        spread[b] = v;
        uint8_t r = 0;
        for (int k = 0; k < 8; k++)
            if (b & (1 << k)) r |= (uint8_t)(0x80 >> k);
        rev8[b] = r;
    }
}

// a character's line: its 8 pens (0-7) a nibble each, x = 0 in the low nibble
static inline uint32_t chr_line(unsigned at) {
    return spread[jk.chr[at]] | spread[jk.chr[at + 0x800]] << 1 | spread[jk.chr[at + 0x1000]] << 2;
}
// a sprite's line (16 pixels): two words of 8 nibbles; at = base + code * 32 + line's offset
static inline uint32_t spr_half(unsigned at) { return chr_line(at); }
static inline unsigned spr_row_at(unsigned base, unsigned code, int r) {
    return base + code * 32 + (unsigned)(r < 8 ? r : r + 8);
}
// ---- the collision registers (check_collision) -------------------------------------------------
static uint8_t spage(void) { return (jk.video_mode & 0x04) ? 0x80 : 0x00; }
static int get_sprite_xy(int which, uint8_t *sx, uint8_t *sy) {
    const uint8_t *s = jk.spr + spage() + which * 4;
    *sx = (uint8_t)(s[0] - 1);
    *sy = (uint8_t)(240 - s[1]);
    return *sy < 240;
}
static unsigned spr_base(int which) { return (jk.spr[spage() + which * 4 + 3] & 0x40) ? 0x1800 : 0; }

// The collisions a row at a time: a row's pixels that aren't clear as a
// mask, bit i for the i-th pixel from the left, sprites and layers alike.
// The same pixels as MAME's tests a pixel at a time (test/jk compares the
// registers every frame).
static inline unsigned opaque(unsigned at) { return jk.chr[at] | jk.chr[at + 0x800] | jk.chr[at + 0x1000]; }
// sprite `which`'s row j (0-15, from its top as drawn) with the given flips
static inline unsigned spr_row_mask(int which, int flipx, int flipy, int j) {
    const uint8_t *s = jk.spr + spage() + which * 4;
    const unsigned at = spr_row_at(spr_base(which), s[3] & 0x3f, flipy ? 15 - j : j);
    const unsigned l = opaque(at), r = opaque(at + 8);
    return flipx ? (unsigned)rev8[r] | (unsigned)rev8[l] << 8 : l | r << 8;
}

static int sprite_sprite_bits(int sx1, int sy1, int which1, int sx2, int sy2, int which2) {
    int minx, miny;
    if (sx1 < sx2) {
        sx2 -= sx1;
        sx1 = 0;
        minx = sx2;
    } else {
        sx1 -= sx2;
        sx2 = 0;
        minx = sx1;
    }
    if (sy1 < sy2) {
        sy2 -= sy1;
        sy1 = 0;
        miny = sy2;
    } else {
        sy1 -= sy2;
        sy2 = 0;
        miny = sy1;
    }
    if (minx > 15 || miny > 15) return 0;  // (apart across the edge: MAME's loops run no rounds)
    const uint8_t *s1 = jk.spr + spage() + which1 * 4, *s2 = jk.spr + spage() + which2 * 4;
    const unsigned window = (0xffffu >> minx) << minx;     // x from minx to 15
    for (int y = miny; y < 16; y++) {
        const unsigned m1 = spr_row_mask(which1, s1[2] & 1, s1[2] & 2, y - sy1) << sx1;
        const unsigned m2 = spr_row_mask(which2, s2[2] & 1, s2[2] & 2, y - sy2) << sx2;
        if (m1 & m2 & window) return 1;
    }
    return 0;
}

// layer l's row y (bitmap coordinates), the 16 pixels from x0 on
static JKV_HOT unsigned layer_row_mask(const jkvid_prep_t *p, int l, int x0, int y) {
    const int lx0 = (x0 - p->sx[l]) & 255;
    uint32_t w = 0;
    for (int t = 0; t < 3; t++) {
        const int c = ((lx0 >> 3) + t) & 31;            // the column (in the scrolled layer)
        const int ly = (y - p->sy[l][c]) & 255;
        const int uy = p->fy ? 255 - ly : ly, ucol = p->fx ? 31 - c : c;
        const unsigned code = p->vram[l][(uy >> 3) * 32 + ucol];
        const unsigned ob = opaque(p->lbase[l] + code * 8 + (unsigned)(uy & 7));
        w |= (uint32_t)(p->fx ? rev8[ob] : ob) << (8 * t);
    }
    return (unsigned)(w >> (lx0 & 7)) & 0xffff;
}

static void snap_regs(jkvid_regs_t *r) {
    memcpy(r->colscroll, jk.d0, sizeof r->colscroll);
    memcpy(r->spr, jk.spr + spage(), sizeof r->spr);
    memcpy(r->scroll, jk.scroll, 6);
    memcpy(r->colorbank, jk.colorbank, 2);
    r->video_mode = jk.video_mode;
    r->priority = jk.priority;
}

void jkvid_snap(jkvid_snap_t *s) {
    memcpy(s->vram, jk.tram + 0x400, sizeof s->vram);
    snap_regs(&s->r);
}

void jkvid_vblank(void) {
    if (!(jk.video_mode & 0x80)) return;   // SPRITES_ON
    // sprite against sprite
    for (int w1 = 0; w1 < 0x20; w1++) {
        uint8_t sx1, sy1;
        if (w1 >= 0x10 && w1 <= 0x17) continue;
        if (!get_sprite_xy(w1, &sx1, &sy1)) continue;
        for (int w2 = w1 + 1; w2 < 0x20; w2++) {
            uint8_t sx2, sy2;
            if (w2 >= 0x10 && w2 <= 0x17) continue;
            if (!get_sprite_xy(w2, &sx2, &sy2)) continue;
            const int dx = (int8_t)sx1 - (int8_t)sx2, dy = (int8_t)sy1 - (int8_t)sy2;
            if (dx > -16 && dx < 16 && dy > -16 && dy < 16) {
                if (!sprite_sprite_bits(sx1, sy1, w1, sx2, sy2, w2)) continue;
                const int w = w2 == 0x1f ? w1 : w2;
                int reg = w >> 3;
                if (reg == 3) reg = 2;
                jk.coll[reg] |= (uint8_t)(1 << (w & 7));
            }
        }
    }
    // sprite against the layers: each sprite's pixels against what each
    // enabled layer has under it (the layers as copy_layer scrolls them)
    static jkvid_regs_t regs;
    jkvid_prep_t p;
    snap_regs(&regs);
    jkvid_prep_from(&p, &regs, (const uint8_t (*)[0x400])(jk.tram + 0x400));
    const int en = jk.video_mode >> 4 & 7;
    if (!en) return;
    for (int which = 0; which < 0x20; which++) {
        uint8_t sx, sy;
        if (which >= 0x10 && which <= 0x17) continue;
        if (!get_sprite_xy(which, &sx, &sy)) continue;
        if (p.fx) sx = (uint8_t)(238 - sx);
        if (p.fy) sy = (uint8_t)(242 - sy);
        const int minx = sx, miny = sy;
        const int maxx = minx + 15 > 255 ? 256 : minx + 16, maxy = miny + 15 > 255 ? 256 : miny + 16;
        const uint8_t *s = jk.spr + spage() + which * 4;
        const int flipx = (s[2] & 1) ^ p.fx, flipy = ((s[2] & 2) >> 1) ^ p.fy;
        const unsigned cols = (unsigned)(maxx - minx) >= 16 ? 0xffffu : (1u << (maxx - minx)) - 1;
        int result = 0;
        for (int y = miny; y < maxy && result != en; y++) {
            const unsigned m = spr_row_mask(which, flipx, flipy, y - miny) & cols;
            if (!m) continue;
            for (int l = 0; l < 3; l++)
                if ((en >> l & 1) && !(result >> l & 1) && (m & layer_row_mask(&p, l, minx, y))) result |= 1 << l;
        }
        jk.coll[3] |= (uint8_t)result;
    }
}

// ---- the picture ------------------------------------------------------------------------------
void jkvid_prep(jkvid_prep_t *p, const jkvid_snap_t *s) { jkvid_prep_from(p, &s->r, s->vram); }

void jkvid_prep_from(jkvid_prep_t *p, const jkvid_regs_t *s, const uint8_t (*vram)[0x400]) {
    static const int fudge1[3] = {3, 1, -1}, fudge2[3] = {8, 10, 12};
    p->vram = vram;
    p->fx = s->video_mode & 1;
    p->fy = s->video_mode >> 1 & 1;
    memcpy(p->order, draw_order[s->priority & 0x1f], 4);
    for (int l = 0; l < 3; l++) {
        p->on[l] = (s->video_mode >> (4 + l)) & 1;
        int sx = s->scroll[2 * l];
        sx = p->fx ? (sx & 0xf8) + ((sx + fudge1[l]) & 7) + fudge2[l] : -(sx & 0xf8) + ((sx + fudge1[l]) & 7) + fudge2[l];
        p->sx[l] = (uint8_t)sx;
        for (int i = 0; i < 32; i++) {
            if (p->fy)
                p->sy[l][31 - i] = (uint8_t)(s->colscroll[32 * l + i] + s->scroll[2 * l + 1]);
            else
                p->sy[l][i] = (uint8_t)(-s->colscroll[32 * l + i] - s->scroll[2 * l + 1]);
        }
    }
    const uint8_t cb0 = s->colorbank[0], cb1 = s->colorbank[1];
    p->lcolor[0] = (uint8_t)((cb0 & 7) * 8);
    p->lbase[0] = (cb0 & 0x08) ? 0x1800 : 0;
    p->lcolor[1] = (uint8_t)((cb0 >> 4 & 7) * 8);
    p->lbase[1] = (cb0 & 0x80) ? 0x1800 : 0;
    p->lcolor[2] = (uint8_t)((cb1 & 7) * 8);
    p->lbase[2] = (cb1 & 0x08) ? 0x1800 : 0;
    p->bg = (uint8_t)(8 * (cb1 & 7));
    // the sprites, in MAME's order: 1e down to 00, then 1f on top
    p->nspr = 0;
    if (p->fx) {
        p->clip_x0 = 1;
        p->clip_x1 = 252;
    } else {
        p->clip_x0 = 3;
        p->clip_x1 = 254;
    }
    if (!(s->video_mode & 0x80)) return;
    for (int sprite = 0x1f; sprite >= 0; sprite--) {
        const int which = (sprite - 1) & 0x1f;
        if (which >= 0x10 && which <= 0x17) continue;
        const uint8_t *o = s->spr + which * 4;
        uint8_t sx = (uint8_t)(o[0] - 1), sy = (uint8_t)(240 - o[1]);
        if (sy >= 240) continue;
        int flipx = o[2] & 1, flipy = (o[2] >> 1) & 1;
        if (p->fx) {
            sx = (uint8_t)(238 - sx);
            flipx = !flipx;
        }
        if (p->fy) {
            sy = (uint8_t)(242 - sy);
            flipy = !flipy;
        }
        const int k = p->nspr++;
        p->spr[k].x = sx;
        p->spr[k].y = sy;
        p->spr[k].code = o[3] & 0x3f;
        p->spr[k].base = (o[3] & 0x40) ? 0x1800 : 0;
        p->spr[k].color = (uint8_t)(8 * (2 * ((cb1 >> 4) & 3) + ((o[2] >> 2) & 1)));
        p->spr[k].flipx = (uint8_t)flipx;
        p->spr[k].flipy = (uint8_t)flipy;
    }
}

// a layer over line y of the picture (copyscrollbitmap_trans)
static JKV_HOT void row_layer(const jkvid_prep_t *p, int l, int y, uint8_t *out) {
    const uint8_t *vram = p->vram[l];
    const unsigned base = p->lbase[l];
    const uint8_t color = p->lcolor[l];
    // x on the screen = lx + sx: the layer's columns one 8-pixel group at a time
    for (int c = 0; c < 32; c++) {
        const int lx0 = c * 8;
        const int ly = (y - p->sy[l][c]) & 255;
        const int uy = p->fy ? 255 - ly : ly;
        // the group's 8 pixels in layer order (lx0 .. lx0 + 7)
        uint32_t px8;
        if (p->fx) {                     // ux = 255 - lx: tile column 31 - c, its pixels backwards
            const unsigned code = vram[(uy >> 3) * 32 + (31 - c)];
            const uint32_t v = chr_line(base + code * 8 + (unsigned)(uy & 7));
            // reverse the nibbles: layer pixel k is the tile's 7 - k
            uint32_t r = 0;
            for (int k = 0; k < 8; k++) r |= ((v >> (4 * (7 - k))) & 15) << (4 * k);
            px8 = r;
        } else {
            const unsigned code = vram[(uy >> 3) * 32 + c];
            px8 = chr_line(base + code * 8 + (unsigned)(uy & 7));
        }
        if (!px8) continue;
        int x = (lx0 + p->sx[l]) & 255;
        for (int k = 0; k < 8; k++, px8 >>= 4, x = (x + 1) & 255)
            if (px8 & 15) out[x] = (uint8_t)(color + (px8 & 15));
    }
}

static JKV_HOT void row_sprites(const jkvid_prep_t *p, int y, uint8_t *out) {
    if (y < 16 || y > 239) return;
    for (int k = 0; k < p->nspr; k++) {
        const int j = y - p->spr[k].y;
        if (j < 0 || j > 15) continue;
        const int r = p->spr[k].flipy ? 15 - j : j;
        const unsigned at = spr_row_at(p->spr[k].base, p->spr[k].code, r);
        const uint64_t line = (uint64_t)spr_half(at) | (uint64_t)spr_half(at + 8) << 32;   // pixel i at nibble i
        if (!line) continue;
        for (int i = 0; i < 16; i++) {
            const int px = (int)(line >> (4 * (p->spr[k].flipx ? 15 - i : i)) & 15);
            if (!px) continue;
            const int x = p->spr[k].x + i;
            if (x >= p->clip_x0 && x <= p->clip_x1) out[x] = (uint8_t)(p->spr[k].color + px);
            const int x2 = x - 256;      // drawn again 256 to the left
            if (x2 >= p->clip_x0 && x2 <= p->clip_x1) out[x2] = (uint8_t)(p->spr[k].color + px);
        }
    }
}

JKV_HOT void jkvid_row(const jkvid_prep_t *p, int y, uint8_t *out) {
    memset(out, p->bg, 256);
    for (int i = 0; i < 4; i++) {
        const int w = p->order[i];
        if (w == 0)
            row_sprites(p, y, out);
        else if (p->on[w - 1])
            row_layer(p, w - 1, y, out);
    }
}

// ---- the picture turned the right way up (the game is ROT180) -----------------------------------
// The board flips both ways (video mode bits 0 and 1, which the game sets),
// and the monitor is upside down, so turned round the layers are the tile
// maps as they are: upright pixel (X, Y), Y = 0 the top line shown, is
// bitmap (255 - X, 239 - Y), and a layer's pixel there is its tile map's
// at ((X + scrollx) & 255, (Y + 16 + scrolly[31 - column]) & 255). This
// draws that directly, 8 pixels a tile, in the console's colours (cm: a
// TMS9918 colour for each of the 64 pens). Without both flips it falls
// back to jkvid_row, turned.
static JKV_HOT void up_layer(const jkvid_prep_t *p, int l, int Y, const uint8_t *cm, uint8_t *out) {
    const uint8_t *vram = p->vram[l];
    const unsigned base = p->lbase[l];
    const uint8_t *lut = cm + p->lcolor[l];
    const int sx = p->sx[l];
    for (int t = 0; t < 32; t++) {
        const int uy = (Y + 16 + p->sy[l][31 - t]) & 255;
        const unsigned at = base + vram[(uy >> 3) * 32 + t] * 8u + (unsigned)(uy & 7);
        const unsigned c0 = jk.chr[at], c1 = jk.chr[at + 0x800], c2 = jk.chr[at + 0x1000];
        if (!(c0 | c1 | c2)) continue;  // all clear
        uint32_t v = spread[c0] | spread[c1] << 1 | spread[c2] << 2;
        const int x0 = (8 * t - sx) & 255;
        if (x0 <= 248) {
            uint8_t *o = out + x0;
            if ((c0 | c1 | c2) == 0xff)  // none clear: no tests
                for (int i = 0; i < 8; i++, v >>= 4) o[i] = lut[v & 15];
            else
                for (int i = 0; i < 8; i++, v >>= 4)
                    if (v & 15) o[i] = lut[v & 15];
        } else {
            for (int i = 0; i < 8; i++, v >>= 4)
                if (v & 15) out[(x0 + i) & 255] = lut[v & 15];
        }
    }
}

static JKV_HOT void up_sprites(const jkvid_prep_t *p, int Y, const uint8_t *cm, uint8_t *out) {
    const int y = 239 - Y;
    for (int k = 0; k < p->nspr; k++) {
        const int j = y - p->spr[k].y;
        if (j < 0 || j > 15) continue;
        const int r = p->spr[k].flipy ? 15 - j : j;
        const unsigned at = spr_row_at(p->spr[k].base, p->spr[k].code, r);
        const uint64_t line = (uint64_t)spr_half(at) | (uint64_t)spr_half(at + 8) << 32;
        if (!line) continue;
        const uint8_t *lut = cm + p->spr[k].color;
        for (int i = 0; i < 16; i++) {
            const int px = (int)(line >> (4 * (p->spr[k].flipx ? 15 - i : i)) & 15);
            if (!px) continue;
            const int x = p->spr[k].x + i;
            if (x >= p->clip_x0 && x <= p->clip_x1) out[255 - x] = lut[px];
            const int x2 = x - 256;
            if (x2 >= p->clip_x0 && x2 <= p->clip_x1) out[255 - x2] = lut[px];
        }
    }
}

JKV_HOT void jkvid_row_up(const jkvid_prep_t *p, int Y, const uint8_t *cm, uint8_t *out) {
    if (!(p->fx && p->fy)) {
        uint8_t row[256];
        jkvid_row(p, 239 - Y, row);
        for (int x = 0; x < 256; x++) out[x] = cm[row[255 - x] & 63];
        return;
    }
    memset(out, cm[p->bg], 256);
    for (int i = 0; i < 4; i++) {
        const int w = p->order[i];
        if (w == 0)
            up_sprites(p, Y, cm, out);
        else if (p->on[w - 1])
            up_layer(p, w - 1, Y, cm, out);
    }
}

// ---- the palette (set_pens) -------------------------------------------------------------------
// compute_resistor_weights(0, 255, -1.0, 3, {1000, 470, 270}, ...) with
// no pull-up or pull-down: each resistor's share of the network's
// conductance, scaled so all three give 255 (video/resnet.cpp)
void jkvid_palette(uint32_t *rgb) {
    static int level[8];
    if (!level[7]) {
        static const double res[3] = {1000.0, 470.0, 270.0};
        double w[3], sum = 0;
        for (int i = 0; i < 3; i++) {
            double r0 = 1.0 / 1e12, r1 = 1.0 / 1e12;
            for (int j = 0; j < 3; j++) {
                if (j == i) r1 += 1.0 / res[j];
                else r0 += 1.0 / res[j];
            }
            r0 = 1.0 / r0;
            r1 = 1.0 / r1;
            double v = 255.0 * r0 / (r1 + r0);
            w[i] = v < 0 ? 0 : v > 255 ? 255 : v;
            sum += w[i];
        }
        const double scale = 255.0 / sum;
        for (int i = 0; i < 3; i++) w[i] *= scale;
        for (int b = 0; b < 8; b++) level[b] = (int)(w[0] * (b & 1) + w[1] * (b >> 1 & 1) + w[2] * (b >> 2 & 1) + 0.5);
    }
    for (int i = 0; i < 64; i++) {
        const unsigned hi = (uint8_t)~jk.pal[i * 2 + 1], lo = (uint8_t)~jk.pal[i * 2];
        const int r = level[(hi >> 6 & 1) | (hi >> 7 & 1) << 1 | (lo & 1) << 2];
        const int g = level[(hi >> 3 & 1) | (hi >> 4 & 1) << 1 | (hi >> 5 & 1) << 2];
        const int b = level[(hi & 1) | (hi >> 1 & 1) << 1 | (hi >> 2 & 1) << 2];
        rgb[i] = (uint32_t)(r << 16 | g << 8 | b);
    }
}
