// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria
//
// jk.c -- the Taito SJ board without its 68705, as MAME 0.288 has it
// (src/mame/taito/taitosj.cpp, taitosj_m.cpp), for Jungle King: two Z80s
// on lib/z80, MAME's scheduler (lib/sched) with every timer MAME's machine
// has, four AY-3-8910s (lib/ay8910), the sound CPU's latch, semaphore and
// NMI through MAME's two input mergers, and the DAC's writes logged for
// jksnd.c. The video's state is here; jkvid.c draws it and makes the
// collision registers at each VBLANK.
//
// Built with -O3 -fno-data-sections (CMakeLists.txt): lib/z80 and
// lib/sched are included here so the bus inlines into the core.
#include "jk.h"

#include <string.h>

#include "jkvid.h"
#include "sched/sched.h"
#include "z80/z80.h"

jk_t jk;
void (*jk_vblank_hook)(void);
#ifndef Z80_NO_TRACE
void (*jk_trace_hook)(int cpu);
#endif
#ifdef JK_TAPS
void (*jk_tap_hook)(int cpu, uint16_t a, uint8_t d);
#define TAP(cpu, a, d) do { if (jk_tap_hook) jk_tap_hook(cpu, a, d); } while (0)
#else
#define TAP(cpu, a, d) ((void)0)
#endif

enum { D_MAIN, D_SOUND, D_N };          // MAME's device order
enum { IN_MAIN_IRQ, IN_SND_IRQ, IN_SND_NMI };

// ---- the Z80s ------------------------------------------------------------------------------
static uint8_t m_rd(uint16_t a);
static void m_wr(uint16_t a, uint8_t d);
static uint8_t s_rd(uint16_t a);
static void s_wr(uint16_t a, uint8_t d);
static const struct {
    uint8_t (*rd)(uint16_t);
    void (*wr)(uint16_t, uint8_t);
} jk_bus[2] = {{m_rd, m_wr}, {s_rd, s_wr}};

#define Z80_CPUS 2
#define Z80_RD(cpu, a) jk_bus[cpu].rd(a)
#define Z80_WR(cpu, a, d) jk_bus[cpu].wr(a, d)
// (no I/O map on either CPU: MAME reads 0 from an unmapped port)
#define Z80_IRQ_VECTOR(cpu) ((uint8_t)sched_irq_ack((cpu) ? IN_SND_IRQ : IN_MAIN_IRQ))
// Before each instruction: the Mac's trace, and the idle loops skipped
// (below). PC and Z.service_attention are lib/z80's own, as z80.c has
// them where this expands: the instruction's address, and whether an
// interrupt, a HALT or an EI's delay wants the core's attention. Every
// instruction pays only the test of its address against the loop's top.
#ifndef JK_NO_IDLE
static const struct {
    uint16_t top;                       // the loop's first instruction
    uint8_t cycles, r;                  // a round's cycles, and R's count over it
    uint8_t by_a;                       // 1: A counts the rounds down (DEC A / JR NZ)
} idle_loop[2][2] = {
    {{0x0d14, 24, 4, 0}, {0x0d14, 24, 4, 0}},   // main: waiting for the VBLANK (the one loop, twice)
    {{0x00bf, 91, 8, 0}, {0x01a4, 16, 2, 1}},   // sound: waiting for a command; the 1-bit sample's wait
};
static void jk_idle_top(int cpu, uint16_t pc, unsigned attention);
#define JK_IDLE(cpu, pc, attention)                                                                     \
    do {                                                                                                \
        if (__builtin_expect((pc) == idle_loop[cpu][0].top || (pc) == idle_loop[cpu][1].top, 0))         \
            jk_idle_top(cpu, pc, attention);                                                            \
    } while (0)
#else
#define JK_IDLE(cpu, pc, attention) ((void)0)
#endif
#ifndef Z80_NO_TRACE
#define Z80_TRACE(cpu)                                \
    do {                                              \
        if (jk_trace_hook) jk_trace_hook(cpu);        \
        JK_IDLE(cpu, PC, Z.service_attention);        \
    } while (0)
#elif !defined(JK_NO_IDLE)
#define Z80_TRACE(cpu) JK_IDLE(cpu, PC, Z.service_attention)
#endif
#include "z80/z80.c"

#define SCHED_CPUS D_N
#define SCHED_RUN(d, n) z80_run(d, n)
#define SCHED_ABORT(d) z80_abort(d)
#define SCHED_DONE(d) z80_done(d)
#define SCHED_RESET(d) z80_reset(d)
#include "sched/sched.c"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#define JK_HOT __attribute__((section(".time_critical.jk")))
#else
#define JK_HOT
#endif

// ---- the idle loops ------------------------------------------------------------------------
// Both CPUs spend much of their time in loops that wait: the main CPU's
// at 0d14 for the VBLANK (NOP NOP NOP JR 0d14: 24 cycles, R up 4), the
// sound CPU's at 00bf for a command (the DAC to its middle, then (4013)
// until the NMI or IRQ puts one there: 91 cycles, R up 8), and its 1-bit
// sample player's wait between bits at 01a4 (LD A,8 then DEC A / JR NZ:
// 16 cycles a round, R up 2; 36% of the sound CPU's time while the sample
// plays). Within a timeslice nothing can break in: an interrupt comes
// only with a line that changes between slices, and the core sees it then
// (its service attention), and only this CPU writes its RAM. So once a
// loop has gone round once by itself, the rounds after it in the slice are
// the same, and the whole rounds that fit in the slice's cycles are taken
// at once: the cycles eaten and R moved on (and A counted down), the rest
// as the rounds leave it. The DEC A loop's last round (A from 1) is always
// run, so its flags and its JR not taken are the core's own. "By itself":
// exactly a round's cycles since the CPU was last at the top. Any other
// way back takes longer (out of the sound CPU's loop and back is 115
// cycles, a sample bit 205, and an interrupt adds at least its
// acknowledge's 11), and the main CPU's loop reads nothing at all. MAME's
// results are the same, cycle for cycle (test/jk); only the sound CPU's
// writes to the AYs in the command loop's rounds, which change nothing,
// aren't made.
uint32_t jk_idle_skips[2];
uint64_t jk_idle_cycles[2];             // the cycles the skips took
#ifndef JK_NO_IDLE
static uint64_t top_at[2][2];           // each CPU's total cycles when it was last at each loop's top

static JK_HOT __attribute__((noinline)) void jk_idle_top(int cpu, uint16_t pc, unsigned attention) {
    const int w = pc == idle_loop[cpu][0].top ? 0 : 1;
    const uint64_t now = z80_total(cpu), was = top_at[cpu][w];
    top_at[cpu][w] = now;
    const int period = idle_loop[cpu][w].cycles;
    if (now - was != (uint64_t)period || attention) return;
#ifdef JK_IDLE_MASK
    if (!(JK_IDLE_MASK >> cpu & 1)) return;
#endif
    const int left = z80_icount(cpu);
    if (left <= period) return;
    int k = (left - 1) / period;        // (at least a cycle left: the slice ends where it would have)
    z80_regs_t r;
    z80_regs(cpu, &r);
    if (idle_loop[cpu][w].by_a) {
        const int a = r.af >> 8;
        if (a < 2) return;
        if (k > a - 1) k = a - 1;
        r.af = (uint16_t)((a - k) << 8 | (r.af & 0xff));
    }
    z80_adjust_icount(cpu, -k * period);
    jk_idle_cycles[cpu] += (uint64_t)k * (uint64_t)period;
    top_at[cpu][w] = z80_total(cpu);
    r.r = (uint8_t)((r.r & 0x80) | ((r.r + k * idle_loop[cpu][w].r) & 0x7f));
    z80_set_regs(cpu, &r);
    jk_idle_skips[cpu]++;
}
#endif

// ---- the screen's times (MAME's set_raw(6 MHz, 384, 0, 256, 264, 16, 240)) ------------------
// frame_period = HZ_TO_ATTOSECONDS(6000000) * 384 * 264, scantime = it / 264
#define FRAME_AS 16895999999932416LL
#define SCAN_AS 63999999999744LL
// the sound CPU's periodic IRQ: attotime::from_hz(12 MHz / 327680), 36.62 Hz
#define SNDIRQ_AS 27306666666666668LL
// the sound manager's update, 50 a second
#define SNDUPD_AS 20000000000000000LL

static int tm_vblank_begin, tm_vblank_end, tm_scanline0, tm_sndirq, tm_sndupd;

// ---- the sound chips' streams -----------------------------------------------------------------
// (lib/ay8910/README.md, "The write's tick"): where each AY's stream has got to
static JK_HOT void ay_update(int i) {
    const uint64_t t = sched_ticks(sched_now(), JK_AY_RATE) + 1;
    if (t > jk.ay_made[i]) jk.ay_made[i] = t;
}
uint32_t jk_ay_writes;                  // (the bench's numbers)
static JK_HOT void ay_data_w(int i, uint8_t v) {
    ay8910_t *c = &jk.ay[i];
    jk_ay_writes++;
    if (c->active && (c->latch == 13 || c->regs[c->latch] != v)) ay_update(i);
    ay8910_data_w(c, jk.ay_made[i], v);
}

uint64_t jk_ay_clock(void) { return sched_ticks(sched_now(), JK_AY_HZ); }

static JK_HOT void ev_push(uint8_t kind, uint8_t value) {
    jk_ev_t *e = &jk.evq[jk.ev_head & (JK_EVQ - 1)];
    e->t = (uint32_t)jk_ay_clock();
    e->kind = kind;
    e->value = value;
    jk.ev_head++;
    if (jk.ev_head - jk.ev_tail > JK_EVQ) jk.ev_tail = jk.ev_head - JK_EVQ;   // (nobody reading: the oldest go)
}

// ---- the input mergers (machine/input_merger.cpp) ------------------------------------------
// 0: ALL_HIGH of the NMI enable (bit 0) and the latch's flag (bit 1), into
// 1: ANY_HIGH of that (bit 0) and the second semaphore (bit 1), the sound CPU's NMI.
// Each input goes through a synchronize, as MAME's in_w does.
static void merge_in(int m, int bit, int state);
static void merge_cb(int param) {
    const int m = param >> 8, bit = (param >> 1) & 0x1f, state = param & 1;
    if ((int)((jk.merge[m] >> bit) & 1) == state) return;
    jk.merge[m] ^= 1u << bit;
    if (m == 0)
        merge_in(1, 0, (jk.merge[0] ^ 0xffffffffu) ? 0 : 1);   // xor ~0, active 0: all high
    else
        sched_set_input(IN_SND_NMI, jk.merge[1] ? SCHED_ASSERT_LINE : SCHED_CLEAR_LINE);
}
static void merge_in(int m, int bit, int state) { sched_synchronize(merge_cb, m << 8 | bit << 1 | (state ? 1 : 0)); }

// ---- the latch and the semaphore (taitosj.cpp) ---------------------------------------------
static void cb_latch(int d) {
    jk.latch = (uint8_t)d;
    jk.latch_flag = true;
    merge_in(0, 1, 1);
}
static void cb_clear7(int d) {
    (void)d;
    jk.latch &= 0x7f;
}
static void cb_sem2(int d) {
    jk.sem2 = d & 1;
    merge_in(1, 1, d & 1);
}
static void cb_sem2_clear(int d) {
    (void)d;
    jk.sem2 = false;
    merge_in(1, 1, 0);
}

// ---- the AYs' ports ----------------------------------------------------------------------
static void ay_port_w(void *user, int port, uint8_t v) {
    switch ((int)(intptr_t)user * 2 + port) {
    case 2:                             // ay[1] port A: the DAC (dac_8bit_r2r data_w)
        if (v != jk.dac) {
            jk.dac = v;
            ev_push(JK_EV_DAC, v);
        }
        break;
    case 3:                             // ay[1] port B: the DAC's volume (dacvol_w, through a 7416)
        if (v != jk.dacvol) {
            jk.dacvol = v;
            ev_push(JK_EV_VOL, v);
        }
        break;
    case 4:                             // ay[2] port A: IN4's top four bits for the main CPU
        jk.in4_f0 = v >> 4;
        break;
    case 7:                             // ay[3] port B: bit 0 the sound NMI's enable, active low
        merge_in(0, 0, (~v) & 1);
        break;
    default:
        break;
    }
}
static uint8_t ay_port_r(void *user, int port) {   // ay[0]'s: DSW2, DSW3
    (void)user;
    return port ? jk.dsw3 : jk.dsw2;
}

// ---- the main CPU's bus ---------------------------------------------------------------------
static const uint8_t zero_page[256];    // nothing there, or an empty ROM socket: reads 0

// the bank at 6000-7fff: the ROMs at 6000 or MAME's region at 10000 (empty,
// then kn60 at 11000)
static void set_bank(int b) {
    for (int p = 0; p < 0x20; p++)
        z80_rd_page[D_MAIN][0x60 + p] = !b ? jk.main_rom + 0x6000 + (p << 8)
                                        : p < 0x10 ? zero_page : jk.main_rom + 0x8000 + ((p - 0x10) << 8);
}

// d50e: coin lockout, the sound's on/off (all outputs' gains) and the bank
static void bankswitch_w(uint8_t d) {
    const uint8_t was = jk.bank;
    jk.bank = d;
    if ((was ^ d) & 2) {
        // set_output_gain brings each stream up to date when it changes the gain
        for (int i = 0; i < 4; i++) ay_update(i);
        ev_push(JK_EV_GATE, (d >> 1) & 1);
    }
    if ((was ^ d) & 0x80) set_bank(d >> 7);
}

static JK_HOT uint8_t gfxrom_r(void) {
    unsigned offs = jk.gfxptr[0] | jk.gfxptr[1] << 8;
    const uint8_t r = offs < JK_GFX_ROM ? jk.gfx[offs] : 0;
    offs++;
    jk.gfxptr[0] = (uint8_t)offs;
    jk.gfxptr[1] = (uint8_t)(offs >> 8);
    return r;
}

static JK_HOT uint8_t m_rd(uint16_t a) {
    switch (a >> 8) {
    case 0x88: case 0x89: case 0x8a: case 0x8b: case 0x8c: case 0x8d: case 0x8e: case 0x8f:
        return (a & 1) ? 0xff : 0x00;   // fake_status_r, fake_data_r
    case 0xd2:
        return jk.pal[a & 0x7f];
    case 0xd4: {
        const int o = a & 0x0f;
        if (o < 4) return jk.coll[o];
        if (o < 8) return gfxrom_r();
        switch (o) {
        case 8: return jk.in0;
        case 9: return jk.in1;
        case 10: return jk.dsw1;
        case 11: return jk.in2;
        case 12: return jk.in3;
        case 13: return (uint8_t)(0x0f | jk.in4_f0 << 4);
        case 15: return ay8910_data_r(&jk.ay[0]);
        default: return 0;
        }
    }
    default:
        return 0;                       // write only, or nothing there
    }
}

static JK_HOT void m_wr(uint16_t a, uint8_t d) {
    switch (a >> 8) {
    case 0x90: case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97:
    case 0x98: case 0x99: case 0x9a: case 0x9b: case 0x9c: case 0x9d: case 0x9e: case 0x9f:
    case 0xa0: case 0xa1: case 0xa2: case 0xa3: case 0xa4: case 0xa5: case 0xa6: case 0xa7:
    case 0xa8: case 0xa9: case 0xaa: case 0xab: case 0xac: case 0xad: case 0xae: case 0xaf:
    case 0xb0: case 0xb1: case 0xb2: case 0xb3: case 0xb4: case 0xb5: case 0xb6: case 0xb7:
    case 0xb8: case 0xb9: case 0xba: case 0xbb: case 0xbc: case 0xbd: case 0xbe: case 0xbf: {
        const unsigned o = a - 0x9000u;
        if (jk.chr[o] != d) {
            jk.chr[o] = d;
            const int bank = o >= 0x1800, c = (int)(((o - (bank ? 0x1800u : 0)) >> 3) & 0xff);
            jk.chr_dirty_tile[bank][c >> 3] |= (uint8_t)(1u << (c & 7));
            jk.chr_dirty = true;
        }
        break;
    }
    case 0xd2:
        if (jk.pal[a & 0x7f] != d) {
            jk.pal[a & 0x7f] = d;
            jk.pal_dirty = true;
        }
        break;
    case 0xd3:
        jk.priority = d;
        break;
    case 0xd4:
        if ((a & 0x0e) == 0x0e) TAP(D_MAIN, a, d);
        if ((a & 0x0f) == 0x0e) ay8910_address_w(&jk.ay[0], d);
        else if ((a & 0x0f) == 0x0f) ay_data_w(0, d);
        break;
    case 0xd5: {
        const int o = a & 0x0f;
        if (o < 6) jk.scroll[o] = d;
        else if (o < 8) jk.colorbank[o - 6] = d;
        else if (o == 8) memset(jk.coll, 0, sizeof jk.coll);
        else if (o < 11) jk.gfxptr[o - 9] = d;
        else if (o == 11) sched_synchronize(cb_latch, d);
        else if (o == 12) sched_synchronize(cb_sem2, d);
        else if (o == 13) jk.watchdog = 0;
        else if (o == 14) bankswitch_w(d);
        break;
    }
    case 0xd6:
        jk.video_mode = d;
        break;
    default:
        break;                          // ROM, the 68705's place, nothing
    }
}

// ---- the sound CPU's bus ---------------------------------------------------------------------
static JK_HOT uint8_t s_rd(uint16_t a) {
    switch (a >> 11) {
    case 0x48 >> 3:                     // 4800-4fff: the AYs
        switch (a & 7) {
        case 1: return ay8910_data_r(&jk.ay[1]);
        case 3: return ay8910_data_r(&jk.ay[2]);
        case 5: case 7: return ay8910_data_r(&jk.ay[3]);
        default: return 0;
        }
    case 0x50 >> 3:                     // 5000-57ff
        switch (a & 3) {
        case 0:                         // soundlatch_r
            jk.latch_flag = false;
            merge_in(0, 1, 0);
            return jk.latch;
        case 1:                         // soundlatch_flags_r
            return (uint8_t)((jk.latch_flag ? 8 : 0) | (jk.sem2 ? 4 : 0) | 3);
        default:
            return 0;
        }
    default:
        return 0;
    }
}

static JK_HOT void s_wr(uint16_t a, uint8_t d) {
    switch (a >> 11) {
    case 0x48 >> 3:
        TAP(D_SOUND, a, d);
        switch (a & 7) {
        case 0: ay8910_address_w(&jk.ay[1], d); break;
        case 1: ay_data_w(1, d); break;
        case 2: ay8910_address_w(&jk.ay[2], d); break;
        case 3: ay_data_w(2, d); break;
        case 4: case 6: ay8910_address_w(&jk.ay[3], d); break;
        default: ay_data_w(3, d); break;
        }
        break;
    case 0x50 >> 3:
        if ((a & 3) == 0) sched_synchronize(cb_clear7, d);
        else if ((a & 3) == 1) sched_synchronize(cb_sem2_clear, d);
        break;
    default:
        break;
    }
}

// ---- the lines and the timers ------------------------------------------------------------------
static void main_irq(int state) { z80_set_irq(D_MAIN, state); }
static void snd_irq(int state) { z80_set_irq(D_SOUND, state); }
static void snd_nmi(int state) { z80_set_nmi(D_SOUND, state); }

// the screen's VBLANK: MAME's vblank_begin. The screen update (VIDEO_ALWAYS_UPDATE:
// every frame) makes the collision registers; the watchdog counts; the main
// CPU's IRQ is held until it's taken.
static void vblank_begin(int param) {
    (void)param;
    jkvid_vblank();
    jk.frame++;
    if (jk_vblank_hook) jk_vblank_hook();
    if (++jk.watchdog == 128) jk.watchdog_fired++;   // (MAME would reset the machine: never seen)
    sched_set_input(IN_MAIN_IRQ, SCHED_HOLD_LINE);
    sched_timer_adjust(tm_vblank_begin, FRAME_AS, 0, SCHED_NEVER);
    sched_timer_adjust(tm_vblank_end, 40 * SCAN_AS, 0, SCHED_NEVER);
}
// VBLANK's end, and the first scanline's reset of partial updates, do
// nothing here, but they end MAME's timeslices, so they end the model's.
// (The held IRQ isn't cleared at VBLANK's end: MAME's trace shows it taken
// after a long DI.)
static void vblank_end(int param) { (void)param; }
static void scanline0(int param) {
    (void)param;
    sched_timer_adjust(tm_scanline0, FRAME_AS, 0, SCHED_NEVER);
}
static void sndirq(int param) {
    (void)param;
    sched_set_input(IN_SND_IRQ, SCHED_HOLD_LINE);
}
static void sndupd(int param) {
    (void)param;
    for (int i = 0; i < 4; i++) ay_update(i);
}

// ---- power on and reset -------------------------------------------------------------------------
void jk_init(const uint8_t *main_rom, const uint8_t *snd_rom, const uint8_t *gfx, const uint8_t *prom) {
    static float tab3d[AY8910_TABLE3D_N];
    memset(&jk, 0, sizeof jk);
    jk.main_rom = main_rom;
    jk.snd_rom = snd_rom;
    jk.gfx = gfx;
    jk.prom = prom;
    // the inputs at rest (MAME's ports' defaults)
    jk.in0 = jk.in1 = jk.in2 = 0xff;
    jk.in3 = 0xef;                      // service (0x10) active high
    jk.dsw1 = 0x3f;                     // no finish bonus, 3 lives, upright, not flipped
    jk.dsw2 = 0x00;                     // 1 coin 1 credit
    jk.dsw3 = 0xff;                     // no bonus life, year shown, coin slots A and B
    jk.merge[0] = 0xffffffffu;          // ALL_HIGH starts all high, ANY_HIGH all low
    jk.merge[1] = 0;

    // the scheduler: the sound manager's timer (made first), the screen's, the CPUs
    sched_init();
    sched_cpu(D_MAIN, JK_MAIN_HZ, 1, 1);
    sched_cpu(D_SOUND, JK_SOUND_HZ, 1, 1);
    sched_line(IN_MAIN_IRQ, D_MAIN, SCHED_LINE_NORMAL, 0xff, main_irq);
    sched_line(IN_SND_IRQ, D_SOUND, SCHED_LINE_NORMAL, 0xff, snd_irq);
    sched_line(IN_SND_NMI, D_SOUND, SCHED_LINE_NORMAL, 0xff, snd_nmi);
    tm_sndupd = sched_timer_alloc(sndupd);
    sched_timer_adjust(tm_sndupd, SNDUPD_AS, 0, SNDUPD_AS);
    tm_vblank_begin = sched_timer_alloc(vblank_begin);
    tm_vblank_end = sched_timer_alloc(vblank_end);
    tm_scanline0 = sched_timer_alloc(scanline0);
    sched_timer_adjust(tm_vblank_begin, FRAME_AS, 0, SCHED_NEVER);
    sched_timer_adjust(tm_scanline0, 24 * SCAN_AS, 0, SCHED_NEVER);
    tm_sndirq = sched_timer_alloc(sndirq);

    // memory
    for (int p = 0; p < 0x60; p++) z80_rd_page[D_MAIN][p] = main_rom + (p << 8);
    for (int p = 0; p < 0x20; p++) z80_rd_page[D_MAIN][0xe0 + p] = zero_page;   // (an empty ROM socket)
    for (int p = 0; p < 8; p++) z80_rd_page[D_MAIN][0x80 + p] = z80_wr_page[D_MAIN][0x80 + p] = jk.wram + (p << 8);
    for (int p = 0; p < 0x10; p++) z80_rd_page[D_MAIN][0xc0 + p] = z80_wr_page[D_MAIN][0xc0 + p] = jk.tram + (p << 8);
    z80_rd_page[D_MAIN][0xd0] = z80_wr_page[D_MAIN][0xd0] = jk.d0;
    z80_rd_page[D_MAIN][0xd1] = z80_wr_page[D_MAIN][0xd1] = jk.spr;
    for (int p = 0; p < 0x40; p++) z80_rd_page[D_SOUND][p] = p < 0x30 ? snd_rom + (p << 8) : zero_page;
    for (int p = 0; p < 4; p++) z80_rd_page[D_SOUND][0x40 + p] = z80_wr_page[D_SOUND][0x40 + p] = jk.sram + (p << 8);
    for (int p = 0; p < 0x10; p++) z80_rd_page[D_SOUND][0xe0 + p] = zero_page;   // (space for a diagnostics ROM)

    // the AYs: ay[0] as MAME's default (legacy output), the others' outputs tied
    for (int i = 0; i < 4; i++) {
        ay8910_config_t cfg = {0};
        cfg.clock = JK_AY_HZ;
        cfg.type = AY8910_AY;
        cfg.flags = i ? AY8910_SINGLE_OUTPUT : AY8910_LEGACY_OUTPUT;
        cfg.table3d = i ? tab3d : NULL;
        cfg.user = (void *)(intptr_t)i;
        cfg.port_w = ay_port_w;
        cfg.port_r = i ? NULL : ay_port_r;  // (the others have none: a read gives what was written)
        ay8910_init(&jk.ay[i], &cfg);   // (its reset: the ports to inputs, 0xff through port_w)
    }

    // the CPUs out of reset
    z80_start(D_MAIN);
    z80_start(D_SOUND);
    sched_reset_cpu(D_MAIN);
    z80_reset(D_MAIN);
    sched_reset_cpu(D_SOUND);
    z80_reset(D_SOUND);
    sched_timer_adjust(tm_sndirq, SNDIRQ_AS, 0, SNDIRQ_AS);   // the periodic IRQ, after the reset

    // machine_reset: bankswitch_w(0) (each gain 1 -> 0: the streams brought up to date)
    jk.bank = 0x02;                     // (as if the gains were on: bankswitch_w(0) turns them off)
    bankswitch_w(0);
    set_bank(0);
    // reset_common
    jk.sem2 = false;
    merge_in(1, 1, 0);
    jk.latch = 0xff;
    jk.latch_flag = false;
    merge_in(0, 1, 0);
    merge_in(0, 0, 0);
    jk.in4_f0 = 0;
    jkvid_init();
}

void jk_run_frame(uint32_t frame) {
    while (jk.frame < frame) sched_timeslice();
}

void jk_run_to(uint64_t cycles) { sched_run_to(cycles, JK_MAIN_HZ); }

uint64_t jk_time(void) { return sched_ticks(sched_base(), JK_MAIN_HZ); }

void jk_regs(int cpu, jk_regs_t *r) {
    z80_regs_t z;
    z80_regs(cpu, &z);
    r->pc = z.pc;
    r->sp = z.sp;
    r->af = z.af;
    r->bc = z.bc;
    r->de = z.de;
    r->hl = z.hl;
    r->ix = z.ix;
    r->iy = z.iy;
}

uint64_t jk_total(int cpu) { return sched_total_cycles(cpu); }
