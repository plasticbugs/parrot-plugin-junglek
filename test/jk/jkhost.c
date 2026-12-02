// test/jk/jkhost.c -- the board (src/jk.c, src/jkvid.c) on the Mac, writing
// the records, pictures and AY writes that tools/mame-compare's dump.lua
// writes in MAME, from test/jk/junglek.desc. test/jk/compare.sh runs both
// and compares them.
//
//   jkhost ZIP OUT FRAMES PIXEVERY [SCRIPT]
//
// ZIP is your MAME junglek.zip (read with `unzip -p`, never copied). OUT
// gets model.dump, model.pix (every PIXEVERY frames, 0 for none) and
// model.taps. SCRIPT is an input script (tools/mame-compare/README.md).
// JK_DSW="D1 D2 D3" sets the DIP switches (DSW1 DSW2 DSW3 in hex, as the
// board reads them; MAME's defaults are 3f 00 ff), after jk_init as the
// cart sets them; test/jk/compare.sh gives MAME the same through a cfg file.
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "jk.h"
#include "jkroms.h"
#include "jksnd.h"
#include "jkvid.h"
#include "mame_compare.h"
#include "sched/sched.h"

static uint8_t main_rom[JK_MAIN_ROM], snd_rom[JK_SOUND_ROM], gfx[JK_GFX_ROM], prom[JK_PROM];
static uint8_t *const region[] = {main_rom, snd_rom, gfx, prom};

static uint32_t crc32(const uint8_t *p, size_t n) {
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1)));
    }
    return ~c;
}

static int load_roms(const char *zip) {
    for (int i = 0; i < JK_NROMS; i++) {
        const jk_romdef_t *r = &jk_roms[i];
        char cmd[1024];
        snprintf(cmd, sizeof cmd, "unzip -p '%s' '%s'", zip, r->name);
        FILE *f = popen(cmd, "r");
        if (!f) return 0;
        uint8_t *to = region[r->region] + r->at;
        const size_t got = fread(to, 1, r->size, f);
        pclose(f);
        if (got != r->size || crc32(to, r->size) != r->crc) {
            fprintf(stderr, "jkhost: %s: not in %s, or not MAME's\n", r->name, zip);
            return 0;
        }
    }
    return 1;
}

// ---- the pictures: the one MAME's frame_done sees is the one finished a
// VBLANK before, its pens in the palette as it is now (the screen's bitmap
// holds pens, and screen:pixels() looks them up when it's called)
static uint8_t pic[2][JK_W * JK_H];
static int pic_cur;
static jkvid_snap_t snap;
static uint32_t up_checked, up_wrong;
static void vblank(void) {
    jkvid_prep_t p;
    jkvid_snap(&snap);
    jkvid_prep(&p, &snap);
    pic_cur ^= 1;
    for (int y = 0; y < JK_H; y++) jkvid_row(&p, y + JK_Y0, pic[pic_cur] + y * JK_W);
    // the cart's way (upright, a line at a time) against it, pen for pen
    static uint8_t ident[64];
    for (int i = 0; i < 64; i++) ident[i] = (uint8_t)i;
    for (int Y = 0; Y < JK_H; Y++) {
        uint8_t up[JK_W];
        jkvid_row_up(&p, Y, ident, up);
        const uint8_t *b = pic[pic_cur] + (JK_H - 1 - Y) * JK_W;
        for (int x = 0; x < JK_W; x++) up_wrong += up[x] != b[JK_W - 1 - x];
        up_checked += JK_W;
    }
}
static void write_pix(FILE *f, uint32_t n) {
    static uint32_t rgb[JK_W * JK_H];
    uint32_t pal[64];
    jkvid_palette(pal);
    for (int i = 0; i < JK_W * JK_H; i++) rgb[i] = pal[pic[pic_cur ^ 1][i] & 63];
    mc_pix(f, n, JK_W, JK_H, rgb);
}

// ---- the AYs' writes, with the machine time inside them
static FILE *taps;
static uint32_t frames_done;
static void tap(int cpu, uint16_t a, uint8_t d) {
    const sched_time_t t = sched_now();
    mc_tap_at(taps, cpu ? "snd" : "ay0", frames_done, a, d, sched_epoch(), t);
}

// JK_TRACE=PREFIX: each CPU's instructions (their PCs) to PREFIX.main.tr
// and PREFIX.sound.tr, for MAME's debugger traces (test/jk/trace.sh)
static FILE *trf[2];
static uint32_t trace_to;
static void trace(int cpu) {
    if (frames_done >= trace_to) return;
    jk_regs_t r;
    jk_regs(cpu, &r);
    if (getenv("JK_TRACE_CYCLES")) fprintf(trf[cpu], "%04X %llu %04X\n", r.pc, (unsigned long long)jk_total(cpu), r.af);
    else fprintf(trf[cpu], "%04X\n", r.pc);
}

static void input(const char *name, unsigned v) {
    if (!strcmp(name, "p1"))
        jk.in0 = (uint8_t)(0xff & ~(v & 0x1f));
    else if (!strcmp(name, "sys"))
        jk.in2 = (uint8_t)((jk.in2 | 0xe0) & ~(v & 0xe0));
    else {
        fprintf(stderr, "jkhost: no input %s\n", name);
        exit(2);
    }
}

int main(int argc, char **argv) {
    if (argc < 5) {
        fprintf(stderr, "usage: jkhost ZIP OUT FRAMES PIXEVERY [SCRIPT]\n");
        return 2;
    }
    if (!load_roms(argv[1])) return 1;
    const char *out = argv[2];
    const uint32_t frames = (uint32_t)strtoul(argv[3], NULL, 0);
    const uint32_t pixevery = (uint32_t)strtoul(argv[4], NULL, 0);
    mc_script_t script = {0};
    if (argc > 5 && mc_script_load(argv[5], &script) != 0) {
        fprintf(stderr, "jkhost: can't read %s\n", argv[5]);
        return 1;
    }
    char path[1024];
    snprintf(path, sizeof path, "%s/model.dump", out);
    FILE *dump = fopen(path, "wb");
    snprintf(path, sizeof path, "%s/model.pix", out);
    FILE *pix = pixevery ? fopen(path, "wb") : NULL;
    snprintf(path, sizeof path, "%s/model.taps", out);
    taps = fopen(path, "w");
    if (!dump || (pixevery && !pix) || !taps) {
        fprintf(stderr, "jkhost: can't write in %s\n", out);
        return 1;
    }

    jk_init(main_rom, snd_rom, gfx, prom);
    const char *dsw = getenv("JK_DSW");
    if (dsw && *dsw) {
        char *e;
        jk.dsw1 = (uint8_t)strtoul(dsw, &e, 16);
        jk.dsw2 = (uint8_t)strtoul(e, &e, 16);
        jk.dsw3 = (uint8_t)strtoul(e, NULL, 16);
    }
    // the sound, as the cart makes it before its high-pass: OUT/model.f32
    // at the cart's rate (jksnd_rate), for tools/samplecmp.py
    snprintf(path, sizeof path, "%s/model.f32", out);
    FILE *wav = getenv("JK_SOUND") ? fopen(path, "wb") : NULL;
    jksnd_init(1.0f);
    uint64_t made = 0;
    jk_vblank_hook = vblank;
    jk_tap_hook = tap;
    const char *tr = getenv("JK_TRACE");
    if (tr) {
        snprintf(path, sizeof path, "%s.main.tr", tr);
        trf[0] = fopen(path, "w");
        snprintf(path, sizeof path, "%s.sound.tr", tr);
        trf[1] = fopen(path, "w");
        trace_to = getenv("JK_TRACE_FRAMES") ? (uint32_t)strtoul(getenv("JK_TRACE_FRAMES"), NULL, 0) : 11;
        jk_trace_hook = trace;
    }
    for (uint32_t n = 1; n <= frames; n++) {
        jk_run_frame(n);
        frames_done = n;
        if (wav) {                      // the samples whose time has passed, less 1 ms
            const double now = (double)jk_ay_clock() / JK_AY_HZ - 0.001;
            while ((double)(made + 100) / jksnd_rate() < now) {
                float f[100];
                jksnd_raw(f, 100);
                fwrite(f, sizeof f[0], 100, wav);
                made += 100;
            }
        } else
            jk.ev_tail = jk.ev_head;
        if (pix && n % pixevery == 0) write_pix(pix, n);
        for (int i = 0; i < script.n; i++)
            if (script.ev[i].frame == n) input(script.ev[i].name, script.ev[i].value);
        mc_begin(dump, "JKFR", n);
        mc_bytes(dump, jk.wram, sizeof jk.wram);
        mc_bytes(dump, jk.tram, sizeof jk.tram);
        mc_bytes(dump, jk.d0, sizeof jk.d0);
        mc_bytes(dump, jk.spr, sizeof jk.spr);
        mc_bytes(dump, jk.pal, sizeof jk.pal);
        mc_bytes(dump, jk.chr, sizeof jk.chr);
        mc_bytes(dump, jk.scroll, 6);
        mc_bytes(dump, jk.colorbank, 2);
        mc_bytes(dump, jk.gfxptr, 2);
        mc_u8(dump, jk.video_mode);
        mc_u8(dump, jk.priority);
        mc_bytes(dump, jk.coll, 4);
        mc_bytes(dump, jk.sram, sizeof jk.sram);
        mc_u8(dump, jk.latch);
        mc_u8(dump, jk.latch_flag);
        mc_u8(dump, jk.sem2);
        mc_u8(dump, jk.in4_f0);
        for (int cpu = 0; cpu < 2; cpu++) {
            jk_regs_t r;
            jk_regs(cpu, &r);
            mc_u16(dump, r.pc);
            mc_u16(dump, r.sp);
            mc_u16(dump, r.af);
            mc_u16(dump, r.bc);
            mc_u16(dump, r.de);
            mc_u16(dump, r.hl);
            mc_u16(dump, r.ix);
            mc_u16(dump, r.iy);
        }
        uint32_t pal[64];
        jkvid_palette(pal);
        mc_palette(dump, pal, 64);
    }
    fclose(dump);
    if (pix) fclose(pix);
    fclose(taps);
    if (wav) {
        fclose(wav);
        fprintf(stderr, "jkhost: %llu samples at %.3f a second\n", (unsigned long long)made, jksnd_rate());
    }
    fprintf(stderr, "jkhost: %u frames, watchdog %u; upright lines: %u of %u pixels wrong\n", frames, jk.watchdog_fired,
            up_wrong, up_checked);
    if (up_wrong) return 1;
    return 0;
}
