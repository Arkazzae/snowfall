/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#pragma once
#include "fm1.h"

enum {
  BTN_OCT_DOWN,
  BTN_OCT_UP,
  BTN_FX,
  BTN_SEL,
  BTN_ENV,
  BTN_LFO,
  BTN_EDIT,
  BTN_GLO,
  BTN_HOME,
  BTN_SAVE,
  BTN_ARP,
  BTN_SEQ,
  BTN_PLAY,
  BTN_REC
};
enum { ENC_SELECT, ENC_ALGORITHM, ENC_KNOB1, ENC_PRESETS = 6 };
enum { KEY_COUNT = 27, KEY_FIRST_NOTE = 53, SETTINGS_MAX = 8128 };
extern struct fm1_controls panel_now, panel_before;
static inline int encoder(int i) { return panel_now.encoders[i]; }
static inline uint32_t keys(void) { return panel_now.keys; }
static inline int key_held(int i) { return (keys() >> i) & 1; }
static inline int key_pressed(int i) { return ((keys() & ~panel_before.keys) >> i) & 1; }
static inline int key_released(int i) { return ((panel_before.keys & ~keys()) >> i) & 1; }
static inline int button_pressed(int i) { return ((panel_now.buttons & ~panel_before.buttons) >> i) & 1; }
static inline int button_released(int i) { return ((panel_before.buttons & ~panel_now.buttons) >> i) & 1; }
static inline int button_held(int i) { return (panel_now.buttons >> i) & 1; }
static inline void led_key(int i, int on) { fm1_led_set(i + 14, on); }
#define led_button fm1_led_set
#define millis fm1_millis
#define RGB(r, g, b) ((uint16_t)(((r) >> 3) << 11 | ((g) >> 2) << 5 | ((b) >> 3)))
#define WHITE 0xffff
int midi_read(uint8_t *s, uint8_t *d, uint8_t *v);
void snow_midi(const uint8_t *msg, size_t count);
int settings_load(void *dst, size_t bytes);
int settings_save(const void *src, size_t bytes);
enum { CLOCK_START = 1, CLOCK_TICK, CLOCK_STOP };
void clock_start(void);
void clock_stop(void);
void clock_tempo(unsigned value);
int sine(uint32_t phase);
void format_int(char *dst, int value);
void setup(void);
void loop(void);
void preset(int index);
void snow_render(int32_t *buffer);
void snow_output(int32_t *buffer);
