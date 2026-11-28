// SPDX-License-Identifier: BSD-3-Clause
// test/bench.c -- Jungle King's lists on tools/armcount's M33 model: the
// cart's own list (src/jkcart.c), from the ROMs (your MAME junglek.zip,
// --load bench_data=) with an input script (--load bench_script=, test/jk's
// format: "FRAME p1|sys HEX" a line, at the board's frames).
//
//   tools/armcount/build.sh /tmp/jkbench.elf test/bench.c src/jkcart.c src/jksnd.c \
//       lib/ay8910/ay8910.c lib/arcade/arclist.c lib/arcade/arcdac.c lib/arcade/arcscreen.c \
//       lib/arcade/arcroms.c lib/scalen/scalen.c lib/scalen/scfit.c sdk/firmware/revc/sdk/cvscale.c \
//       sdk/firmware/revc/sdk/swzip.c --hot src/jk.c src/jkvid.c -- -Isrc -DZ80_NO_TRACE -DZ80_COMPACT=1
//   ~/armcount-venv/bin/python3 tools/armcount/armcount.py /tmp/jkbench.elf \
//       --load bench_data=junglek.zip --load bench_script=test/jk/game.script --lists 7000 --from 300
//
// (test/run.sh's bench block builds it as the plugin's CMakeLists.txt does.)
#include <stdint.h>
#include <string.h>

#include "arcade/arcroms.h"
#include "cvframes.h"
#include "jk.h"
#include "jkcart.h"
#include "jkroms.h"

uint8_t bench_data[64 * 1024];          // the zip
char bench_script[16 * 1024];           // the script's text

static uint8_t main_rom[JK_MAIN_ROM], snd_rom[JK_SOUND_ROM], gfx[JK_GFX_ROM], prom[JK_PROM];
static uint8_t *const region[] = {main_rom, snd_rom, gfx, prom};
static uint8_t list[CVF_LIST_MAX];
static const char *at;                  // the script's next line
static uint32_t next_frame;             // its frame, or never

static unsigned number(int base) {
    unsigned v = 0;
    for (;;) {
        const char c = *at;
        const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 99;
        if (d >= base) return v;
        v = v * (unsigned)base + (unsigned)d;
        at++;
    }
}
static void skip_spaces(void) {
    while (*at == ' ' || *at == '\t') at++;
}
static void next_line(void) {
    while (*at && (*at == '\n' || *at == '\r' || *at == '#')) {
        if (*at == '#')
            while (*at && *at != '\n') at++;
        else
            at++;
    }
    next_frame = *at ? number(10) : UINT32_MAX;
}

// the script's inputs due by the board's frame now, applied as jkhost does
// (test/jk/jkhost.c): after the frame they're set at
static void inputs(void) {
    while (next_frame <= jk.frame) {
        skip_spaces();
        const int sys = *at == 's';
        while (*at && *at != ' ') at++;
        skip_spaces();
        const unsigned v = number(16);
        if (sys)
            jk.in2 = (uint8_t)((jk.in2 | 0xe0) & ~(v & 0xe0));
        else
            jk.in0 = (uint8_t)(0xff & ~(v & 0x1f));
        while (*at && *at != '\n') at++;
        next_line();
    }
}

#ifdef BENCH_HOST
// on the Mac (test/bench-host.sh): each list's numbers
// the cost model in jkcart.h is fitted to, against armcount's --each
#include <stdio.h>
#include <stdlib.h>
static uint32_t lists, last_bands, last_changed, last_ev, last_ay, last_bytes;
static uint64_t last_ran[2];
static void bench_mark(void) {
    uint64_t ran[2];
    for (int c = 0; c < 2; c++) ran[c] = jk_total(c) - jk_idle_cycles[c];
    const uint32_t bytes = jk_screen.stats.pat_bytes + jk_screen.stats.col_bytes + jk_screen.stats.refreshed;
    printf("%u %llu %u %u %u %llu %u %u %u\n", ++lists, (unsigned long long)(ran[0] + ran[1] - last_ran[0] - last_ran[1]),
           jkcart_bands - last_bands, jkcart_changed - last_changed, jk.frame,
           (unsigned long long)(ran[1] - last_ran[1]), jk.ev_head - last_ev, jk_ay_writes - last_ay, bytes - last_bytes);
    last_bytes = bytes;
    for (int c = 0; c < 2; c++) last_ran[c] = ran[c];
    last_bands = jkcart_bands;
    last_changed = jkcart_changed;
    last_ev = jk.ev_head;
    last_ay = jk_ay_writes;
    if (lists == (uint32_t)atoi(getenv("BENCH_LISTS") ? getenv("BENCH_LISTS") : "7000")) exit(0);
}
#else
void __attribute__((noinline)) bench_mark(void) { __asm volatile("" ::: "memory"); }
#endif

#ifdef BENCH_HOST
static void halt(void) { exit(1); }
static void read_file(const char *path, void *to, size_t max) {
    FILE *f = fopen(path, "rb");
    if (!f || fread(to, 1, max - 1, f) == 0) halt();
    fclose(f);
}
int main(int argc, char **argv) {
    if (argc < 3) halt();
    read_file(argv[1], bench_data, sizeof bench_data);
    read_file(argv[2], bench_script, sizeof bench_script);
#else
static void halt(void) {
    for (;;) __asm volatile("bkpt #1");
}
int main(void) {
#endif
    arc_rom_t roms[JK_NROMS];
    for (int i = 0; i < JK_NROMS; i++)
        roms[i] = (arc_rom_t){jk_roms[i].name, jk_roms[i].size, jk_roms[i].crc, region[jk_roms[i].region] + jk_roms[i].at};
    const uint32_t size = arc_zip_size(bench_data, sizeof bench_data);
    static uint8_t buf[16 * 1024];
    if (arc_roms_take_mem(bench_data, size, roms, JK_NROMS, 0, buf, sizeof buf) != ARC_ROMS_ALL(JK_NROMS)) halt();
    jkcart_init();
    if (!jkcart_start(main_rom, snd_rom, gfx, prom)) halt();
    at = bench_script;
    next_line();
    for (;;) {
        inputs();
        jkcart_list(list);
        bench_mark();
    }
}

#ifndef BENCH_HOST
extern uint32_t __stack_top;
void __attribute__((naked, noreturn)) _start(void) { __asm volatile("ldr sp, =__stack_top\n bl main\n b ."); }
void *_sbrk(int n) {
    (void)n;
    return (void *)-1;
}
#endif
