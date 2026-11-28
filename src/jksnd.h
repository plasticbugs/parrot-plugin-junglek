// jksnd.h -- Jungle King's sound as the cart plays it: the four AYs and the
// DAC, each through its route's gain as MAME's taitosj.cpp mixes them, the
// mean of each bin of the AYs' ticks, then lib/ay8910's aycart.h to the
// console's DAC.
#ifndef JKSND_H
#define JKSND_H

#include <stdint.h>

// levels: the console DAC's levels for 1.0 of the board's output (its loudness)
void jksnd_init(float levels);
// the next n samples (lib/arcade's ARC_PCM_N a list); the board must have run past them
void jksnd_make(int16_t *pcm, int n);
// the board's output (MAME's speaker, before the high-pass) for the next
// n samples at the same rate, for the Mac tests
void jksnd_raw(float *out, int n);
double jksnd_rate(void);                // samples a second

#endif
