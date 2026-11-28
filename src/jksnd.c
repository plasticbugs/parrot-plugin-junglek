// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria
//
// jksnd.c -- Jungle King's sound for the cart (jksnd.h). MAME 0.288's
// taitosj.cpp mixes, into one speaker:
//
//   ay[0]   three outputs (normalized), 0.15 each
//   ay[1]   one output, 0.5        ay[2]  one output, 0.5
//   ay[3]   one output, 1.0
//   DAC     8 bits from ay[1]'s port A, its swing +-V from a resistor
//           ladder on ay[1]'s port B (through a 7416), 0.15:
//           out = V * (2 * code / 256 - 1)
//
// each gated by d50e's bit 1 (bankswitch_w's set_output_gain). The AYs
// come from lib/ay8910's queues; the DAC, its volume and the gate from
// the board's event queue (jk.evq), each at its time in the AYs' clock.
#include "jksnd.h"

#include <math.h>

#include "arcade/arclist.h"
#include "ay8910/aycart.h"
#include "jk.h"

static aycart_t snd;
static uint64_t tick;                   // the AYs' next tick to make
static uint8_t gate = 1, dac, dacvol;   // as MAME starts them: gain 1, code 0, NODE_01 0
static float vol;                       // the DAC's swing V for dacvol (vol_of)

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#define JKS_HOT __attribute__((section(".time_critical.jksnd")))
#else
#define JKS_HOT
#endif

// the DAC's swing for a port B value: DISCRETE_DAC_R1 with
// taitosj_dacvol_ladder (no bias, no ground resistor, no capacitor, 3.4 V
// for a 1), and DISCRETE_OUTPUT's gain 9637 / 32768. Worked out when port B
// changes, which is seldom (a table of the 256 took 1 KB of RAM)
static float __attribute__((noinline)) vol_of(uint8_t v) {
    static const double r[8] = {680e3, 330e3, 150e3, 82e3, 39e3, 20e3, 10e3, 4.7e3};
    double g = 0, i = 0;
    const int data = v ^ 0xff;          // dacvol_w: the 7416 inverts
    for (int b = 0; b < 8; b++) {
        g += 1.0 / r[b];
        if (data >> b & 1) i += 3.4 / r[b];
    }
    return (float)(i / g * 9637.0 / 32768.0);
}

void jksnd_init(float levels) {
    aycart_init(&snd, JK_AY_RATE, ARC_PCM_PERIOD_T, ARC_PCM_N, ARC_CONSOLE_HZ, 2, 15.0f, levels);
    tick = 0;
    gate = 1;
    dac = 0;
    dacvol = 0xff;                      // (NODE_01 starts at 0: port B 0xff)
    vol = vol_of(dacvol);
}

double jksnd_rate(void) { return snd.sample_hz; }

static inline float dac_level(void) { return gate ? 0.15f * vol * (2.0f * dac / 256.0f - 1.0f) : 0.0f; }

// the board's output, a bin's mean: n ticks of the AYs from `tick`
static JKS_HOT float bin(int n) {
    const uint32_t t0 = (uint32_t)(tick * 8), t1 = (uint32_t)((tick + (uint64_t)n) * 8);
    // the DAC and the gate over the bin's clocks, a piece at a time
    float dsum = 0, gsum = 0;
    uint32_t t = t0;
    while (jk.ev_tail != jk.ev_head) {
        const jk_ev_t *e = &jk.evq[jk.ev_tail & (JK_EVQ - 1)];
        if ((int32_t)(e->t - t1) >= 0) break;
        if ((int32_t)(e->t - t) > 0) {
            const float d = (float)(e->t - t);
            dsum += dac_level() * d;
            gsum += gate * d;
            t = e->t;
        }
        if (e->kind == JK_EV_DAC) dac = e->value;
        else if (e->kind == JK_EV_VOL) vol = vol_of(dacvol = e->value);
        else gate = e->value;
        jk.ev_tail++;
    }
    const float d = (float)(t1 - t);
    dsum += dac_level() * d;
    gsum += gate * d;
    // the AYs
    float s0[3] = {0, 0, 0}, s1 = 0, s2 = 0, s3 = 0;
    ay8910_run(&jk.ay[0], n, s0);
    ay8910_run(&jk.ay[1], n, &s1);
    ay8910_run(&jk.ay[2], n, &s2);
    ay8910_run(&jk.ay[3], n, &s3);
    tick += (uint64_t)n;
    const float ays = 0.15f * (s0[0] + s0[1] + s0[2]) + 0.5f * (s1 + s2) + s3;
    const float span = (float)(t1 - t0);
    return ays / (float)n * (gsum / span) + dsum / span;   // the AYs' mean, gated; the DAC's mean
}

JKS_HOT void jksnd_make(int16_t *pcm, int n) {
    for (int k = 0; k < n; k++) {
        float x = 0;
        for (int b = 0; b < snd.over; b++) x += bin(aycart_ticks(&snd));
        pcm[k] = aycart_sample(&snd, x / (float)snd.over);
    }
}

void jksnd_raw(float *out, int n) {
    for (int k = 0; k < n; k++) {
        float x = 0;
        for (int b = 0; b < snd.over; b++) x += bin(aycart_ticks(&snd));
        out[k] = x / (float)snd.over;
    }
}
