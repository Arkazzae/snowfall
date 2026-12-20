// SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
// Exercise the real room return in isolation with phase-coherent tones.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "../app/snowfall/engine.c"

volatile Bank bank;
volatile int ready, frozen, track;
int rec;
int sine(uint32_t p) { return (int)(32767.0 * sin(p * (6.283185307179586 / 4294967296.0))); }

static double probe(double hz, int amplitude, int rightLevel, double *rightGain) {
  const int rate = FM1_SAMPLE_RATE / 2;
  double dry = 0, aux = 0, right = 0, ref = 0;
  int history[2][16] = {0};
  for (int i = 0; i < rate * 3; i++) {
    double sample = sin(6.283185307179586 * i * hz / rate);
    int l = history[0][i & 15] = (int)round(amplitude * sample);
    int r = history[1][i & 15] = (int)round(rightLevel * sample);
    ticks++;
    roomAir(&l, &r);
    if (i < rate * 2)
      continue;
    int a = history[0][(i - 9) & 15], b = history[1][(i - 9) & 15];
    dry += (double)a * a;
    aux += (double)(l - a) * (l - a);
    ref += (double)b * b;
    right += (double)(r - b) * (r - b);
  }
  *rightGain = sqrt(right / ref);
  return sqrt(aux / dry);
}

int main(void) {
  double r;
  double low = probe(440, 9000, 9000, &r);
  assert(low < 0.015);
  double quiet = probe(3200, 100, 100, &r);
  assert(quiet > .68 && quiet < .82);
  double medium = probe(3200, 900, 300, &r);
  assert(fabs(r - medium) < .01);
  double loud = probe(3200, 3600, 300, &r);
  assert(fabs(r - loud) < .01);
  // 12 dB more input above threshold gives 6 dB more on the parallel branch.
  double change = 20 * log10(4 * loud / medium);
  assert(change > 5.85 && change < 6.2);
  assert(fabs(probe(3200, 100, 100, &r) - quiet) < .01);
  printf("PASS room HP, stereo link, 2:1 (+12 dB -> +%.2f dB), release\n", change);
}
