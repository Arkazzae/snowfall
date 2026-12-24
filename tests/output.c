// SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
// Exercise the last stage before the DAC: 6 dB of headroom and the speaker cut.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SNOW_OUTPUT_TEST
#include "../app/snowfall/engine.c"

volatile Bank bank;
volatile int ready, frozen, track;
int rec;
int sine(uint32_t p) { return (int)(32767.0 * sin(p * (6.283185307179586 / 4294967296.0))); }

static uint32_t at;
static int highest;
// Gain in dB of a stereo tone, once the stage has settled.
static double measure(double hz, double amplitude) {
  int32_t out[FM1_BLOCK_WORDS];
  double in = 0, sum = 0;
  for (int block = 0; block < 700; block++) {
    double x[FM1_BLOCK_WORDS];
    for (unsigned i = 0; i < FM1_BLOCK_WORDS; i += 2, at++) {
      x[i] = amplitude * sin(6.283185307179586 * hz * at / FM1_SAMPLE_RATE);
      x[i + 1] = -x[i] / 2;
      out[i] = (int32_t)x[i], out[i + 1] = (int32_t)x[i + 1];
    }
    snow_output(out);
    for (unsigned i = 0; i < FM1_BLOCK_WORDS; i++) {
      highest = abs(out[i]) > highest ? abs(out[i]) : highest;
      if (block >= 350)
        in += x[i] * x[i], sum += (double)out[i] * out[i];
    }
  }
  return 10 * log10(sum / in);
}

int main(void) {
  const double full = 8388607;
  double sub = measure(55, full), low = measure(110, full), mid = measure(1000, full), high = measure(6000, full);
  assert(sub < -19 && low < -11);
  assert(fabs(mid + 6.2) < .2 && fabs(high + 6.1) < .2);
  assert(highest <= 5900000);
  headphones = 1;
  assert(fabs(measure(55, full) + 6) < .05 && fabs(measure(1000, full) + 6) < .05);
  headphones = 0;
  assert(fabs(measure(55, full) - sub) < .05);
  int32_t rest[FM1_BLOCK_WORDS];
  for (int block = 0; block < 200; block++) {
    memset(rest, 0, sizeof rest);
    snow_output(rest);
  }
  for (unsigned i = 0; i < FM1_BLOCK_WORDS; i++)
    assert(!rest[i]);
  // The interpolated pad tables stay within -70 dB of the mixtures they replace.
  static const int mixture[2][7] = {{100, 24, 7, -3, 0, 0, 125}, {100, 50, 30, 22, 13, 7, 165}};
  engineInit();
  for (int bright = 0; bright < 2; bright++) {
    double error = 0;
    for (uint32_t i = 0; i < 65536; i++) {
      double exact = 0;
      for (int k = 0; k < 6; k++)
        exact += mixture[bright][k] * 32767 * sin((k + 1) * i * (6.283185307179586 / 65536));
      error = fmax(error, fabs(padTone(i << 16, bright) - exact / mixture[bright][6]));
    }
    assert(error < 9);
  }
  printf("PASS output 55 Hz %.1f, 110 Hz %.1f, 1 kHz %.1f, 6 kHz %.1f dB on the speaker, -6 dB on headphones\n",
         sub, low, mid, high);
}
