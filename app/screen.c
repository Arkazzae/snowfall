/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* Snowfall firmware panel. Both targets use the actual FM1 control task. */
#include "instrument.h"
#include "snowfall/snow.h"
#include <string.h>

struct fm1_controls panel_now, panel_before;
static volatile uint8_t input[64][3];
/* The routing task writes in_write and the two counters, the control task
   writes in_read and the seen copies. A shared flag could lose a reset. */
static volatile unsigned in_write, in_read, lost, resets;
static unsigned lost_seen, resets_seen;
void snow_midi(const uint8_t *m, size_t n) {
  if (!n || !m)
    return;
  if (m[0] == 255) {
    ++resets;
    return;
  }
  if (in_write - in_read == 64) {
    ++lost;
    return;
  }
  if (n < 2 || m[0] >= 240)
    return;
  volatile uint8_t *dst = input[in_write & 63];
  dst[0] = m[0];
  dst[1] = m[1] & 127;
  dst[2] = n > 2 ? m[2] & 127 : 0;
  fence();
  ++in_write;
}
int midi_read(uint8_t *s, uint8_t *d, uint8_t *v) {
  unsigned reset = resets, dropped = lost;
  if (reset != resets_seen || dropped != lost_seen) {
    if (reset != resets_seen) {
      clock_stop();
      rec = frozen = 0;
    }
    resets_seen = reset;
    lost_seen = dropped;
    in_read = in_write;
    panic();
    return 0;
  }
  if (in_read == in_write)
    return 0;
  fence();
  const volatile uint8_t *src = input[in_read & 63];
  *s = src[0];
  *d = src[1];
  *v = src[2];
  fence();
  ++in_read;
  return 1;
}
void groove_screen_init(void) {
  ready = 0;
  memset(&panel_now, 0, sizeof panel_now);
  fm1_controls_init();
  fm1_screen_init();
  in_read = in_write;
  lost_seen = lost;
  resets_seen = resets;
  setup();
}
void groove_screen_control(void) {
  panel_before = panel_now;
  fm1_controls_read(&panel_now);
  groove_master_update(panel_now.knob);
  loop();
}
void groove_screen_mmc(unsigned command) {
  if (command == 1)
    clock_stop();
  else if (command == 2)
    clock_start();
}
void groove_screen_tap(uint32_t now) {
  static uint32_t previous;
  unsigned elapsed = now - previous;
  if (previous && elapsed >= 375 && elapsed <= 1200) {
    scene.bpm = (60000 + elapsed / 2) / elapsed;
    clock_tempo(scene.bpm * 100u);
  }
  previous = now;
}

#ifdef FM1_OPEN_WEB
/* The official Workbench shows up to 64 steps. Follow the active four bars. */
static int first_step(void) { return ((grid ? bar * 16 : playhead) / 64) * 64; }
void snow_view(unsigned t, struct groove_view *v) {
  v->sequence_length = v->next_length = 64;
  v->playing = running && t < TRACKS;
  v->play_step = playhead % 64;
  v->clock_mode = 0;
  v->tempo = scene.bpm;
  v->muted = t >= TRACKS || ((scene.mute >> t) & 1);
  v->audible = !v->muted;
  v->active_steps = 0;
  v->level = 0;
  if (t >= TRACKS)
    return;
  v->volume = scene.p[MIX1 + t] * 127 / 100;
  if (!v->muted && *cell(&scene, t, playhead))
    v->level = meter / 2;
  for (unsigned i = 0; i < 64; i++)
    if (*cell(&scene, t, first_step() + i))
      v->active_steps |= (uint64_t)1 << i;
}
int groove_screen_preset(unsigned slot) {
  if (slot >= SCENES)
    return -1;
  preset(slot);
  return 0;
}
unsigned groove_screen_preset_position(void) { return scene_position(bank.preset) | 768u; }
int groove_screen_open(unsigned target) {
  if (target == 1) {
    grid = 1;
    bar = playhead / 16;
    rec = 0;
    return 0;
  }
  if (target != 0 && target != 3 && target != 10)
    return -1;
  page = target == 3 ? 1 : target == 10 ? 2 : 0;
  grid = 0;
  return 0;
}
void groove_screen_snapshot(uint8_t state[8]) {
  memset(state, 0, 8);
  state[0] = track;
  state[1] = grid ? 1 : page == 1 ? 3 : page == 2 ? 10 : 0;
  state[2] = grid ? (bar % 4) * 16 : playhead % 64;
  state[4] = rec;
  state[7] = octave + 24;
}
void groove_screen_web_fine(unsigned fine) { (void)fine; }
unsigned groove_screen_web_context(void) {
  return (track + 1) * 32 + page + 4 * grid + 8 * button_held(BTN_FX) + 16 * button_held(BTN_SEL);
}
unsigned groove_screen_web_mask(void) { return 15; }
const void *groove_screen_web_targets(void) { return NULL; }
unsigned groove_screen_web_target_count(void) { return 0; }
int groove_screen_web_adjust(unsigned context, unsigned action, unsigned index, unsigned owner, int delta) {
  if (context != groove_screen_web_context() || !delta || (int)owner != track)
    return -1;
  if (action == 0 && index < 4)
    return index + 3;
  if (action == 1)
    return 2;
  return -1;
}
const char *groove_screen_web_knobs(void) {
  static char labels[4][2][16];
  for (int j = 0; j < 4; j++) {
    int p = knob_index(j);
    memcpy(labels[j][0], knob_label(p), strlen(knob_label(p)) + 1);
    format_int(labels[j][1], *setting(bank.preset, p));
  }
  return &labels[0][0][0];
}
unsigned groove_screen_web_first(void) { return ((grid ? bar : playhead / 16) % 4) * 16; }
int groove_screen_web_step(unsigned step, unsigned toggle) {
  if (step >= 64 || toggle > 1)
    return -1;
  int i = first_step() + step;
  grid = 1;
  rec = 0;
  bar = i / 16;
  volatile uint8_t *slot = cell(&scene, track, i);
  if (toggle)
    *slot = *slot ? 0 : last_value(track);
  return 0;
}
#endif
const char *snow_project(void) { return names[bank.preset]; }
const char *snow_factory(unsigned i) { return i < SCENES ? names[scene_id(i)] : NULL; }
/* Explicit implementations for the router's optional weak hooks. */
void groove_midi_panel_reset(void) { panic(); }
void groove_midi_panel_track_reset(unsigned owner) {
  if (owner == (unsigned)track)
    panic();
}
#ifndef FM1_OPEN_WEB
/* The SDK's optional BLE background hook has no Snowfall work. */
void ble_profile_loop(void) {}
#endif
