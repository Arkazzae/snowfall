// SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
#pragma once
#include "panel.h"

enum { FELT, VEIL, SUB, DUST, TRACKS };
enum { COLOR, DRIFT, ECHO, SPACE, MIX1, MIX2, MIX3, MIX4, TUNE, SHIFT, TAIL, WIDTH, PARAMS };
enum { AIR = PARAMS, COMP, FX_END };
enum { BASE_SCENES = 5, DISTANT = BASE_SCENES, SCENES = BASE_SCENES + 1 };
enum { BARS = 8, STEPS = 16 * BARS, SONG = 48 * 16, DISTANT_STEPS = 32 * 16 };
typedef struct {
  uint8_t step[TRACKS][STEPS]; // MIDI root (0 = rest), or kick/snare/hat mask
  int8_t p[PARAMS];
  uint8_t bpm, mute, arp, tape;
} Scene;
typedef struct {
  uint32_t version;
  Scene s[BASE_SCENES];
  uint32_t preset;
  uint8_t extension[TRACKS][SONG - STEPS];
  // Append new controls so older banks keep their original byte layout.
  int8_t fx[BASE_SCENES][FX_END - PARAMS];
  // Keep the original bank, including its trailing padding, byte-for-byte.
  _Alignas(4) Scene distant;
  int8_t distant_fx[FX_END - PARAMS];
  uint8_t distant_steps[TRACKS][DISTANT_STEPS - STEPS];
} Bank;
extern volatile Bank bank;
extern volatile int running, playhead, substep, frozen, meter, sounding, ready;
extern const char *const tracks[], *const names[], *const params[];
extern volatile int track;
extern volatile int queued;
extern volatile int headphones; // set by the control task, read by snow_output
extern int page, grid, bar, rec, octave, lastNote[TRACKS];
extern const char *notice;
extern int noticeValue;
extern uint32_t noticeEnd;
// Storage IDs stay stable. The panel and MIDI use the order on PRESETS.
static inline unsigned scene_id(unsigned slot) {
  return slot == 1 ? DISTANT : slot > 1 ? slot - 1 : 0;
}
static inline unsigned scene_position(unsigned id) {
  return id == DISTANT ? 1 : id ? id + 1 : 0;
}
#define scene (*scene_at(bank.preset))
// Audio code runs from RAM while Flash is erased. Its helpers must inline.
static inline __attribute__((always_inline)) volatile Scene *scene_at(unsigned s) {
  return s == DISTANT ? &bank.distant : &bank.s[s];
}
static inline __attribute__((always_inline)) volatile int8_t *setting(unsigned s, int p) {
  if (p < PARAMS)
    return &scene_at(s)->p[p];
  return &(s == DISTANT ? bank.distant_fx : bank.fx[s])[p - PARAMS];
}
int knob_index(int k);
_Static_assert(sizeof(Bank) <= SETTINGS_MAX, "Bank too large");
static inline __attribute__((always_inline)) int scene_steps(unsigned id) {
  return id == 0 ? SONG : id == DISTANT ? DISTANT_STEPS : STEPS;
}
static inline __attribute__((always_inline)) int steps(void) { return scene_steps(bank.preset); }
static inline __attribute__((always_inline)) volatile uint8_t *cell(volatile Scene *s, int t, int i) {
  if (i >= STEPS) {
    // A queued launch can leave the UI with an index from a longer scene.
    if (s == &bank.s[0] && i < SONG)
      return &bank.extension[t][i - STEPS];
    if (s == &bank.distant && i < DISTANT_STEPS)
      return &bank.distant_steps[t][i - STEPS];
  }
  return &s->step[t][i & (STEPS - 1)];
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

const char *track_label(int t);
const char *knob_label(int p);
uint8_t last_value(int t);
void distant_fill(void);
