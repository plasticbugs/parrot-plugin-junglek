// SPDX-License-Identifier: MIT
// tools/armcount/bench.c -- a bench for tools/armcount/armcount.py. Copy
// it next to your plugin's tests and put your plugin's work for one list
// in bench_list().
//
// The bench is your plugin's code without the cart: no SDK start, no
// console, no card, no USB. It runs on the M33 model in Unicorn, which
// counts the cycles from one bench_mark() call to the next, so call
// bench_mark() once after each list's work and nothing else between. Data
// from outside (a ROM set the user owns, a script of inputs) goes in a
// global that armcount.py fills before the start: --load SYMBOL=FILE. A
// plugin that keeps its ROM in the PSRAM reads it at 0x11000000 (the
// SDK's CVPSRAM_CACHED), and --load 0x11000000=FILE puts it there; the
// PSRAM's cache misses are counted too.
//
// This one is a working example: each "list" draws a moving picture of
// 224 x 256 pens and scales it by 3/4 with the SDK's cvscale34(), as an
// arcade plugin does every frame.
//
//   tools/armcount/build.sh /tmp/bench.elf tools/armcount/bench.c sdk/firmware/revc/sdk/cvscale.c
//   ARM_PY=~/armcount-venv/bin/python3
//   $ARM_PY tools/armcount/armcount.py /tmp/bench.elf --lists 120
//
// An emulator's files go after --hot, so they're built as the plugin's
// CMakeLists.txt builds them (-O3 -fno-data-sections), and a ROM set
// after --load:
//
//   tools/armcount/build.sh /tmp/bench.elf test/bench.c src/roms.c lib/arcade/arc*.c \
//       sdk/firmware/revc/sdk/swzip.c --hot src/board.c -- -Isrc
//   $ARM_PY tools/armcount/armcount.py /tmp/bench.elf --load bench_data=$HOME/roms/game.zip
#include <stdint.h>
#include <string.h>

#include "cvscale.h"

// What armcount.py may fill from a file before the start (--load
// bench_data=FILE): here, nothing needs it. A plugin puts its ROMs here:
// make it as big as the user's zip (or bigger), and in main() read the
// ROMs from it as the plugin reads them from the card (lib/arcade's
// arcroms.h; build lib/arcade/arcroms.c and the SDK's swzip.c too):
//
//   uint32_t size = arc_zip_size(bench_data, sizeof bench_data);   // where the zip ends
//   arc_roms_take_mem(bench_data, size, roms, n, 0, buf, sizeof buf);
uint8_t bench_data[4];

static uint8_t pens[256][224];          // the board's picture, a pen a pixel
static uint8_t scaled[192][168];
static uint32_t frame;

// one list's work: YOUR CODE (run the board for a frame, make the list)
static void bench_list(void) {
    frame++;
    for (int y = 0; y < 256; y++)
        for (int x = 0; x < 224; x++)
            pens[y][x] = (uint8_t)(((x + frame) >> 3 ^ y >> 3) & 1 ? 7 : (x + y + frame) % 31 == 0 ? 15 : 0);
    cvscale34(&pens[0][0], 224, 224, 256, 0, 224, &scaled[0][0], 168);
}

// armcount.py stops at each call: the cycles since the last are one list's
void __attribute__((noinline)) bench_mark(void) { __asm volatile("" ::: "memory"); }

int main(void) {
    // YOUR CODE: the plugin's start (decode the ROMs from bench_data, reset the board)
    for (;;) {
        bench_list();
        bench_mark();
    }
}

extern uint32_t __stack_top;
void __attribute__((naked, noreturn)) _start(void) {
    __asm volatile("ldr sp, =__stack_top\n bl main\n b .");
}
// what newlib asks of a system without one
void *_sbrk(int n) { (void)n; return (void *)-1; }
