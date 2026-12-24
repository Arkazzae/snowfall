// SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
#include "score.h"
#include "snow.h"
#include <stddef.h>
#ifndef FM1_OPEN_WEB
#include "fm1_device.h"
#include "board/fm1_gpio.h"
#endif

#define VERSION 0x534E0102u
volatile Bank bank;
volatile int ready, frozen;
volatile int track;
int page, grid, bar, rec, octave, lastNote[TRACKS] = {69, 53, 53, 1};
const char *notice;
int noticeValue;
uint32_t noticeEnd;
const char *const tracks[] = {"Felt", "Veil", "Sub", "Dust"};
const char *const names[] = {"Snowfall", "Motif", "Hush", "Blue hour", "Blank", "Distant"};
const char *const params[] = {"Tone", "Drift", "Echo", "Space", "Felt", "Veil", "Sub",
                              "Dust", "Cents", "Shift", "Tail", "Width", "Air", "Comp"};
static const int lows[FX_END] = {0, 0, 0, 0, 0, 0, 0, 0, -50, -12, 0, 0, 0, 0};
static const int highs[FX_END] = {100, 100, 100, 100, 100, 100, 100, 100, 50, 12, 100, 100, 100, 100};

int knob_index(int k) {
  static const int fx[] = {AIR, COMP, SPACE, WIDTH};
  if (button_held(BTN_FX))
    return fx[k];
  return button_held(BTN_SEL) ? MIX1 + k : 4 * page + k;
}

static void default_fx(void) {
  for (int s = 0; s < BASE_SCENES; s++) {
    *setting(s, AIR) = s < 2 ? 50 : 0;
    *setting(s, COMP) = 75;
  }
}

static const int8_t blank[PARAMS] = {43, 32, 31, 69, 76, 59, 68, 60, 0, 0, 60, 78};
static uint8_t highNote = 81;
uint8_t last_value(int t) {
  return t == DUST && bank.preset == DISTANT ? highNote : lastNote[t];
}
const char *track_label(int t) {
  static const char *const labels[] = {"Keys", "Pad", "Bass", "High"};
  return bank.preset == DISTANT ? labels[t] : tracks[t];
}
const char *knob_label(int p) {
  return p >= MIX1 && p <= MIX4 ? track_label(p - MIX1) : params[p];
}

static void init_distant(void) {
  const int8_t controls[PARAMS] = {43, 26, 82, 62, 92, 81, 93, 92, 30, 0, 44, 88};
  for (int p = 0; p < PARAMS; p++)
    bank.distant.p[p] = controls[p];
  bank.distant.bpm = 76;
  bank.distant.mute = bank.distant.arp = 0;
  bank.distant.tape = 1;
  *setting(DISTANT, AIR) = 52;
  *setting(DISTANT, COMP) = 35;
  for (int t = 0; t < TRACKS; t++)
    for (int i = 0; i < DISTANT_STEPS; i++)
      *cell(&bank.distant, t, i) = 0;
  distant_fill();
}

static void factory(void) {
  static const int8_t settings[][PARAMS] = {{37, 52, 49, 80, 88, 52, 80, 56, 48, 0, 49, 72},
                                           {37, 52, 49, 80, 88, 52, 80, 56, 48, 0, 49, 72},
                                           {22, 70, 62, 92, 76, 68, 61, 44, 0, -2, 92, 96},
                                           {61, 38, 46, 61, 78, 53, 72, 69, 0, 2, 56, 72}};
  static const uint8_t tempo[] = {95, 95, 76, 108, 95};
  static const uint8_t otherRoots[2][8] = {{50, 46, 53, 48, 50, 46, 55, 48},
                                           {46, 48, 50, 53, 46, 48, 53, 55}};
  // A separate arrangement for each bank, voiced with one finger per chord.
  static const uint8_t otherNotes[2][8][5] = {{{69, 0, 0, 64, 0},
                                               {65, 0, 0, 0, 72},
                                               {67, 0, 0, 69, 0},
                                               {64, 0, 62, 0, 0},
                                               {60, 0, 0, 65, 0},
                                               {62, 0, 0, 0, 69},
                                               {65, 0, 0, 62, 0},
                                               {60, 0, 64, 0, 0}},
                                              {{65, 69, 72, 69, 65},
                                               {67, 72, 76, 74, 72},
                                               {69, 64, 65, 69, 72},
                                               {67, 65, 64, 60, 64},
                                               {62, 65, 69, 72, 74},
                                               {72, 67, 64, 62, 64},
                                               {65, 67, 69, 72, 76},
                                               {74, 70, 69, 67, 62}}};
  static const uint8_t at[2][5] = {{1, 4, 7, 10, 13}, {0, 3, 6, 10, 12}};
  bank.version = VERSION;
  default_fx();
  init_distant();
  bank.preset = 0;
  for (int s = 0; s < BASE_SCENES; s++) {
    volatile Scene *a = &bank.s[s];
    for (int p = 0; p < PARAMS; p++)
      a->p[p] = s == 4 ? blank[p] : settings[s][p];
    a->bpm = tempo[s];
    a->mute = s < 3 ? 8 : 0;
    a->tape = 1;
    a->arp = s <= 1;
    for (int t = 0; t < TRACKS; t++)
      for (int j = 0; j < (s ? STEPS : SONG); j++)
        *cell(a, t, j) = 0;
    if (s == 4)
      continue;
    for (int b = 0; b < (s ? BARS : SONG / 16); b++) {
      int j = b * 16;
      if (s <= 1) {
        int row = s ? b + 8 : b;
        *cell(a, SUB, j) = roots[row][1];
        *cell(a, VEIL, j) = roots[row][0];
        for (int k = 0; k < 8; k++)
          *cell(a, FELT, j + 2 * k) = melody[row][k];
      } else {
        a->step[SUB][j] = a->step[VEIL][j] = otherRoots[s - 2][b];
        for (int k = 0; k < 5; k++)
          a->step[FELT][j + at[s - 2][k]] = otherNotes[s - 2][b][k];
      }
      *cell(a, DUST, j) = 1;
      *cell(a, DUST, j + 8) = 2;
      *cell(a, DUST, j + 6) = 4;
      *cell(a, DUST, j + 14) = 4;
      if (s == 3 || (b & 1)) {
        *cell(a, DUST, j + 11) = 1;
        *cell(a, DUST, j + 2) = 4;
      }
    }
  }
}

static int valid(void) {
  if (bank.version != VERSION || bank.preset >= SCENES)
    return 0;
  for (int s = 0; s < SCENES; s++) {
    volatile Scene *a = scene_at(s);
    if (a->bpm < 50 || a->bpm > 160 || a->mute > 15 || a->tape > 1 || a->arp > 1)
      return 0;
    for (int p = 0; p < FX_END; p++)
      if (*setting(s, p) < lows[p] || *setting(s, p) > highs[p])
        return 0;
    for (int t = 0; t < TRACKS; t++)
      for (int j = 0; j < scene_steps(s); j++)
        if (*cell(a, t, j) > (t == DUST && s != DISTANT ? 7 : 127))
          return 0;
  }
  return 1;
}
static void show(const char *s, int v) {
  notice = s;
  noticeValue = v;
  noticeEnd = millis() + 1150;
}
// The audio interrupt counts blocks it could not deliver in time. Compare
// against a baseline so only new overruns since boot or Save are reported.
static struct fm1_audio_stats audioSeen;
static uint32_t audioCheckAt;
static void audio_baseline(void) {
  fm1_audio_stats_read(&audioSeen);
  audioCheckAt = millis();
}
static void audio_check(uint32_t now) {
  if (now - audioCheckAt < 500)
    return;
  struct fm1_audio_stats s;
  fm1_audio_stats_read(&s);
  unsigned lost = s.overruns - audioSeen.overruns;
  audioSeen = s;
  audioCheckAt = now;
  if (lost)
    show("Audio overload", lost > 999 ? 999 : (int)lost);
}
// Longest audio interrupt since boot, stock engine included, as a share of
// one 128-frame block. Above about 87 percent the block misses the DMA.
static void audio_report(void) {
#ifndef FM1_OPEN_WEB
  // FM1_AUDIO_HARDWARE_RATE in app/board/fm1_audio.h.
  uint64_t block = (uint64_t)fm1_device_clock() * FM1_BLOCK_FRAMES / 44118u;
  if (block) {
    show("Audio peak", (int)(audioSeen.peak_ticks * 100ull / block));
    return;
  }
#endif
  show("Overruns", (int)audioSeen.overruns);
}
// The headphone jack's switch pulls PB5 low. It bounces for about 150 ms.
static void jack_check(uint32_t now) {
#ifndef FM1_OPEN_WEB
  static int seen;
  static uint32_t since;
  int in = !(FM1_PR(FM1_PB, FM1_IN) >> 5 & 1u);
  if (in != seen) {
    seen = in;
    since = now;
  } else if (in != headphones && now - since >= 200) {
    headphones = in;
    show(in ? "Headphones" : "Speaker", -999);
  }
#else
  (void)now;
#endif
}
static void live(int source, int note, int velocity) {
  int value = track == DUST && bank.preset != DISTANT ? (1 << ((note + 1) % 3)) : note;
  trigger(source, track, value, velocity);
  if (!velocity)
    return;
  if (track == DUST && bank.preset == DISTANT)
    highNote = value;
  else
    lastNote[track] = value;
  if (rec && running) {
    int step = (playhead + (substep >= 3)) % steps();
    volatile uint8_t *slot = cell(&scene, track, step);
    *slot = track == DUST && bank.preset != DISTANT ? (*slot | value) : value;
  }
}
static void parameter(int p, int value) {
  volatile int8_t *dst = setting(bank.preset, p);
  *dst = limit(value, lows[p], highs[p]);
  show(knob_label(p), *dst);
}
static void mute_track(int t) {
  scene.mute ^= 1 << t;
  show(scene.mute >> t & 1 ? "Muted" : "On", t + 1);
}
void preset(int target) {
  target = scene_id((target % SCENES + SCENES) % SCENES);
  if (running) {
    queued = target == (int)bank.preset ? -1 : target;
    return;
  }
  queued = -1;
  bank.preset = target;
  clock_tempo(scene.bpm * 100u);
  frozen = rec = grid = bar = page = 0;
  panic();
  show(names[bank.preset], -999);
}
void setup(void) {
  int bytes = settings_load((void *)&bank, sizeof bank);
  if (bytes == (int)offsetof(Bank, fx))
    default_fx();
  if (bytes > 0 && bytes < (int)sizeof bank)
    init_distant();
  if (bytes <= 0 || (bytes < (int)sizeof bank && bank.preset >= BASE_SCENES) || !valid())
    factory();
  clock_tempo(scene.bpm * 100u);
  page = track = rec = octave = frozen = bar = grid = 0;
  notice = 0;
  clock_stop();
  panic();
  engineInit();
  displayInit();
  audio_baseline();
  ready = 1;
}
void loop(void) {
  static uint32_t eraseAt;
  static int erasing;
  // A turn or a key chord consumes the tap, even before the hold threshold.
  static uint32_t pressedAt[2];
  static unsigned used;
  uint32_t now = millis();
  unsigned held = panel_now.buttons & ((1u << BTN_SEL) | (1u << BTN_FX));
  for (int b = BTN_FX; b <= BTN_SEL; b++) {
    if (button_pressed(b)) {
      pressedAt[b - BTN_FX] = now;
      used &= ~(1u << b);
      notice = 0;
    }
    if (button_released(b) && !(used & (1u << b)) && now - pressedAt[b - BTN_FX] < 350) {
      if (b == BTN_SEL)
        mute_track(track);
      else {
        frozen ^= 1;
        show(frozen ? "Freeze" : "Thaw", -999);
      }
    }
  }
  if ((panel_now.buttons & ~panel_before.buttons & ~held) || (held && (held & (held - 1))) ||
      (keys() & ~panel_before.keys))
    used |= held;
  if (bar >= steps() / 16)
    bar = 0;
  int n;
  if ((n = encoder(ENC_PRESETS))) {
    int next = queued;
    preset((int)scene_position(next < 0 ? bank.preset : (unsigned)next) + n);
  }
  if ((n = encoder(ENC_SELECT))) {
    track = (track + n) & 3;
    show(track_label(track), -999);
  }
  if ((n = encoder(ENC_ALGORITHM))) {
    scene.bpm = limit(scene.bpm + n, 50, 160);
    clock_tempo(scene.bpm * 100u);
    show("Tempo", scene.bpm);
  }
  if (button_pressed(BTN_HOME)) {
    if (button_held(BTN_SEL))
      audio_report();
    else {
      page = grid = 0;
      notice = 0;
    }
  }
  if (button_pressed(BTN_ENV)) {
    page = page == 1 ? 0 : 1;
    show(page ? "Levels" : "Sound", -999);
  }
  if (button_pressed(BTN_GLO)) {
    page = page == 2 ? 0 : 2;
    show(page ? "Tuning" : "Sound", -999);
  }
  for (int k = 0; k < 4; k++) {
    if ((n = encoder(ENC_KNOB1 + k))) {
      used |= held;
      int p = knob_index(k);
      parameter(p, *setting(bank.preset, p) + n);
    }
  }
  if (button_pressed(BTN_PLAY)) {
    if (running) {
      clock_stop();
      rec = 0;
      frozen = 0;
    } else
      clock_start();
  }
  if (button_pressed(BTN_REC)) {
    rec = !rec;
    if (rec) {
      grid = 0;
      if (!running)
        clock_start();
    }
  }
  if (button_pressed(BTN_LFO)) {
    scene.tape ^= 1;
    show(scene.tape ? "Tape on" : "Tape off", -999);
  }
  if (button_pressed(BTN_ARP)) {
    scene.arp ^= 1;
    show(bank.preset == DISTANT ? (scene.arp ? "Loop on" : "Loop off") : (scene.arp ? "Arp on" : "Arp off"), -999);
  }
  if (button_pressed(BTN_SEQ)) {
    grid ^= 1;
    bar = playhead / 16;
    rec = 0;
    notice = 0;
  }
  n = button_pressed(BTN_OCT_UP) - button_pressed(BTN_OCT_DOWN);
  if (n) {
    if (grid)
      bar = (bar + n + steps() / 16) % (steps() / 16);
    else {
      octave = limit(octave + n, -2, 2);
      show("Octave", octave);
    }
  }
  if (button_pressed(BTN_EDIT)) {
    eraseAt = millis();
    erasing = 1;
    show("Hold: clear bar", -999);
  }
  if (!button_held(BTN_EDIT))
    erasing = 0;
  if (erasing && millis() - eraseAt >= 850) {
    int b = grid ? bar : playhead / 16;
    for (int j = 0; j < 16; j++)
      *cell(&scene, track, b * 16 + j) = 0;
    erasing = 0;
    show("Cleared bar", b + 1);
  }
  if (button_pressed(BTN_SAVE)) {
    if (running || keys() || frozen || meter > 3)
      show(running ? "Stop to save" : "Wait for silence", -999);
    else {
      show(settings_save((const void *)&bank, sizeof bank) ? "Save failed" : "Bank saved", -999);
      // Writing Flash suspends audio. Don't count that pause as an overload.
      audio_baseline();
    }
  }
  for (int k = 0; k < KEY_COUNT; k++) {
    if (key_pressed(k)) {
      int ix = whiteStep(k);
      if (button_held(BTN_SEL) && ix >= 0 && ix < TRACKS) {
        mute_track(ix);
      } else if (grid && ix >= 0) {
        volatile uint8_t *slot = cell(&scene, track, bar * 16 + ix);
        *slot = track == DUST && bank.preset != DISTANT ? (*slot ^ last_value(track)) : (*slot ? 0 : last_value(track));
        if (*slot && !running)
          trigger(k, track, *slot, 96);
      } else
        live(k, KEY_FIRST_NOTE + k + 12 * octave, 108);
    }
    if (key_released(k))
      trigger(k, 0, 0, 0);
  }
  uint8_t st, d, v;
  while (midi_read(&st, &d, &v)) {
    switch (st & 240) {
    case 144:
      live(32 + d, d, v);
      break;
    case 128:
      trigger(32 + d, 0, 0, 0);
      break;
    case 176:
      if (d >= 20 && d <= 23)
        parameter(d - 20, v * 100 / 127);
      if (d == 120 || d == 123)
        panic();
      break;
    case 192:
      preset(d % SCENES);
      break;
    }
  }
  int b = grid ? bar : playhead / 16;
  for (int k = 0; k < KEY_COUNT; k++) {
    int ix = whiteStep(k);
    if (button_held(BTN_SEL) && ix >= 0 && ix < TRACKS)
      led_key(k, !(scene.mute & (1 << ix)));
    else if (grid)
      led_key(k, ix >= 0 && (!!*cell(&scene, track, b * 16 + ix) ^ (running && playhead == b * 16 + ix)));
    else
      led_key(k, key_held(k) || (running && (track != DUST || bank.preset == DISTANT) && sounding == KEY_FIRST_NOTE + k + 12 * octave));
  }
  led_button(BTN_PLAY, running);
  led_button(BTN_REC, rec);
  led_button(BTN_SEQ, grid);
  led_button(BTN_ENV, page == 1);
  led_button(BTN_GLO, page == 2);
  led_button(BTN_FX, frozen || button_held(BTN_FX));
  led_button(BTN_SEL, (scene.mute >> track & 1) || button_held(BTN_SEL));
  led_button(BTN_ARP, scene.arp);
  led_button(BTN_LFO, scene.tape);
  audio_check(now);
  jack_check(now);
  draw(millis());
}
