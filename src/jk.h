// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria
//
// jk.h -- the Taito SJ board as MAME 0.288's taitosj.cpp, taitosj_m.cpp and
// taitosj_v.cpp have it, without the 68705 (MAME's "nomcu" machine), for
// Jungle King (MAME's junglek). The same code builds for the cart and for
// the Mac, where test/jk compares it with MAME frame by frame.
//
//   main CPU   Z80 at 4 MHz: the game, three tile layers, 32 sprites,
//              a palette of 64 pens in RAM, an AY-3-8910 (ay[0])
//   sound CPU  Z80 at 3 MHz: three more AYs, an 8-bit DAC on ay[1]'s port A
//              with its volume on port B
//
// The board runs a timeslice at a time on lib/sched, as MAME's scheduler
// does, so its CPUs, timers and the sound CPU's NMI come at MAME's cycles.
// Its video (jkvid.c) works out the collision registers at each VBLANK, as
// MAME's screen update does, and draws its picture when asked.
#ifndef JK_BOARD_H
#define JK_BOARD_H

#include <stdbool.h>
#include <stdint.h>

#include "ay8910/ay8910.h"

#define JK_MAIN_HZ 4000000u             // 8 MHz / 2
#define JK_SOUND_HZ 3000000u            // 12 MHz / 4
#define JK_AY_HZ 1500000u               // 12 MHz / 8: each AY's clock
#define JK_AY_RATE (JK_AY_HZ / 8)       // its ticks a second, 187,500

// the screen: 6 MHz, 384 x 264, lines 16-239 shown (MAME's set_raw)
#define JK_W 256
#define JK_H 224
#define JK_Y0 16

// the ROMs, as MAME's regions hold them
#define JK_MAIN_ROM 0x9000              // "maincpu": 0000-7fff, then kn60 (MAME's 11000: the bank's 7000-7fff)
#define JK_SOUND_ROM 0x3000             // "audiocpu": 0000-2fff
#define JK_GFX_ROM 0x8000               // "gfx": read through d404
#define JK_PROM 0x100                   // "proms": the layer priorities

// the DAC's events for the sound (jksnd.c): what changed, at what time
enum { JK_EV_DAC, JK_EV_VOL, JK_EV_GATE };
typedef struct __attribute__((packed, aligned(2))) {   // 6 bytes
    uint32_t t;                         // in the AYs' clock, 1.5 MHz, from power on (low 32 bits)
    uint8_t kind, value;
} jk_ev_t;
#define JK_EVQ 512                      // a power of 2 (the busiest frame of a game had 201; the sound takes them every list)

typedef struct {
    // ---- the ROMs (the board's own copies: pointers to the plugin's)
    const uint8_t *main_rom, *snd_rom, *gfx, *prom;
    // ---- the main CPU's memory
    uint8_t wram[0x800];                // 8000-87ff
    uint8_t chr[0x3000];                // 9000-bfff: the character generator (write only)
    uint8_t tram[0x1000];               // c000-cfff: RAM, then the three layers' tiles
    uint8_t d0[0x100];                  // d000-d0ff: column scroll (d000-d05f) and RAM
    uint8_t spr[0x100];                 // d100-d1ff: sprites
    uint8_t pal[0x80];                  // d200-d27f (mirrored at d280)
    uint8_t scroll[6];                  // d500-d505
    uint8_t colorbank[2];               // d506-d507
    uint8_t gfxptr[2];                  // d509-d50a
    uint8_t video_mode;                 // d600
    uint8_t priority;                   // d300
    uint8_t coll[4];                    // d400-d403
    uint8_t bank;                       // d50e's last value
    // ---- the sound CPU's
    uint8_t sram[0x400];                // 4000-43ff
    uint8_t latch;                      // m_soundlatch_data
    bool latch_flag;                    // m_soundlatch_flag
    bool sem2;                          // m_sound_semaphore2
    uint8_t in4_f0;                     // m_input_port_4_f0
    uint32_t merge[2];                  // the two input mergers' states (m_state)
    // ---- the inputs, as the board reads them (active low, as MAME's ports)
    uint8_t in0, in1, in2, in3, dsw1, dsw2, dsw3;
    // ---- the AYs and the DAC
    ay8910_t ay[4];
    uint64_t ay_made[4];                // each AY's stream: the next tick MAME makes
    uint8_t dac, dacvol;                // ay[1]'s ports A and B as last written
    jk_ev_t evq[JK_EVQ];                // DAC, volume and gate changes for the sound
    uint32_t ev_head, ev_tail;
    // ---- the screen
    uint32_t frame;                     // VBLANKs since power on
    uint32_t watchdog;                  // VBLANKs since the last watchdog write
    uint32_t watchdog_fired;
    bool chr_dirty;                     // the character RAM changed since jkvid last looked
    uint8_t chr_dirty_tile[2][32];      // which characters changed, a bit each (bank, char >> 3)
    bool pal_dirty;
} jk_t;

extern jk_t jk;

// power on, then the machine's reset; the ROMs stay the caller's
void jk_init(const uint8_t *main_rom, const uint8_t *snd_rom, const uint8_t *gfx, const uint8_t *prom);
// run until VBLANK `frame` has begun (MAME's frame_done, where its Lua sees the frame)
void jk_run_frame(uint32_t frame);
// run until the main CPU's total cycles reach `cycles` (a list's time)
void jk_run_to(uint64_t cycles);
// the main CPU's cycles since power on (the board's clock)
uint64_t jk_time(void);
// the time now in the AYs' clock (1.5 MHz ticks), for the sound
uint64_t jk_ay_clock(void);

// at each VBLANK, after the collision registers are made: the plugin's hook
// (the picture, arcrun's slot); may be NULL
extern void (*jk_vblank_hook)(void);

// Mac tests: every instruction (before it runs), and the registers
#ifndef Z80_NO_TRACE
extern void (*jk_trace_hook)(int cpu);
#endif
#ifdef JK_TAPS
extern void (*jk_tap_hook)(int cpu, uint16_t a, uint8_t d);   // the AYs' writes (the description's taps)
#endif
typedef struct {
    uint16_t pc, sp, af, bc, de, hl, ix, iy;
} jk_regs_t;
void jk_regs(int cpu, jk_regs_t *r);
uint64_t jk_total(int cpu);
// the idle loops skipped (jk.c): how many times, and the cycles they took
extern uint32_t jk_idle_skips[2];
extern uint64_t jk_idle_cycles[2];
extern uint32_t jk_ay_writes;           // writes to the AYs' data registers

#endif
