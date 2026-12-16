// SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
#pragma once
#include "panel.h"

enum { FELT, VEIL, SUB, DUST, TRACKS };
enum { COLOR, DRIFT, ECHO, SPACE, MIX1, MIX2, MIX3, MIX4, TUNE, SHIFT, TAIL, WIDTH, PARAMS };
enum { AIR = PARAMS, COMP, FX_END };
enum { SCENES = 5, BARS = 8, STEPS = 16 * BARS, SONG = 48 * 16 };
typedef struct {
  uint8_t step[TRACKS][STEPS]; // MIDI root (0 = rest), or kick/snare/hat mask
  int8_t p[PARAMS];
  uint8_t bpm, mute, arp, tape;
} Scene;
typedef struct {
  uint32_t version;
  Scene s[SCENES];
  uint32_t preset;
  uint8_t extension[TRACKS][SONG - STEPS];
  // Append new controls so older banks keep their original byte layout.
  int8_t fx[SCENES][FX_END - PARAMS];
} Bank;
extern volatile Bank bank;
extern volatile int running, playhead, substep, frozen, meter, sounding, ready;
extern const char *const tracks[], *const names[], *const params[];
extern volatile int track;
extern volatile int queued;
extern int page, grid, bar, rec, octave, lastNote[TRACKS];
extern const char *notice;
extern int noticeValue;
extern uint32_t noticeEnd;
#define scene (bank.s[bank.preset])
// Audio code runs from RAM while Flash is erased. Its helpers must inline.
static inline __attribute__((always_inline)) volatile int8_t *setting(unsigned s, int p) {
  return p < PARAMS ? &bank.s[s].p[p] : &bank.fx[s][p - PARAMS];
}
int knob_index(int k);
_Static_assert(sizeof(Bank) <= SETTINGS_MAX, "Bank too large");
static inline __attribute__((always_inline)) int steps(void) { return bank.preset == 0 ? SONG : STEPS; }
static inline __attribute__((always_inline)) volatile uint8_t *cell(volatile Scene *s, int t, int i) {
  // Only the song owns the extension. The audio interrupt can switch scenes
  // under a step index computed for the song, so wrap it into the 8-bar scene.
  if (i >= STEPS && s != &bank.s[0])
    i &= STEPS - 1;
  return i < STEPS ? &s->step[t][i] : &bank.extension[t][i - STEPS];
}
// Publish a ring entry before its index, as the SDK's own queues do.
static inline __attribute__((always_inline)) void fence(void) {
#if defined(FM1_OPEN_WEB) || defined(FM1_HOST_TEST)
  __asm__ volatile("" ::: "memory");
#else
  __asm__ volatile("csync" ::: "memory");
#endif
}
static inline __attribute__((always_inline)) int limit(int a, int lo, int hi) {
  return a < lo ? lo : a > hi ? hi : a;
}
static inline __attribute__((always_inline)) int whiteStep(int key) {
  static const int8_t row[12] = {0, -1, 1, -1, 2, -1, 3, 4, -1, 5, -1, 6};
  int v = row[key % 12];
  return v < 0 ? -1 : v + 7 * (key / 12);
}
void engineInit(void);
void trigger(int source, int tr, int note, int vel);
void panic(void);
void displayInit(void);
void draw(uint32_t now);
