// SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
// Integer stereo synth. The oscillator bank and the tank run at 22.05 kHz,
// interpolated at the DAC. The 24 PPQN transport stays on the 44.1 kHz clock.
#include "score.h"
#include "snow.h"
#ifdef FM1_OPEN_WEB
#define AUDIO
#else
#define AUDIO __attribute__((section(".volatile_ram_code")))
#endif

// The image nearly fills its Flash area. Code that runs once per note or per
// block, not per sample, is built for size.
#define SMALL __attribute__((minsize))
volatile int running, playhead, substep, meter, sounding;
volatile int queued = -1;
static volatile unsigned tempo24;
static AUDIO void read_scene(void);
static int chord = 53, intro;
typedef struct {
  uint8_t id, track, note, vel;
} Hit;
static volatile Hit queue[64];
// Control writes wr and resets, audio writes rd. One writer per index.
static volatile uint32_t wr, rd, resets;
void panic(void) { resets++; }
void trigger(int source, int tr, int note, int vel) {
  if (wr - rd >= 64) {
    panic();
    return;
  }
  volatile Hit *e = &queue[wr & 63];
  e->id = source;
  e->track = tr;
  e->note = note;
  e->vel = vel;
  fence();
  wr++;
}
static AUDIO inline int q(int a, int b) { return (a * b) >> 15; }
static AUDIO inline int wide_q(int x, int y) { return (int)(((int64_t)x * y) >> 15); }
static AUDIO inline int clip(int v) { return limit(v, -32767, 32767); }
// The fine sine contains the original coarse values at even indices.
enum Wave { SINE, LOW, STRIKE, FINE };
// One zero guard sample at the end of the sine cycle for interpolation. The
// other two are odd as well, and stored as half a cycle: the SDK's start-up
// needs nearly all of the heap that these tables leave (see tools/device.py).
static int16_t table[2049], half[2][1025];
static AUDIO inline int wave(enum Wave t, uint32_t ph) {
  unsigned i = ph >> 21;
  if (t == SINE)
    return table[i & ~1u];
  if (t == FINE)
    return table[i];
  return i > 1024 ? -half[t - LOW][2048 - i] : half[t - LOW][i];
}
// Both pad mixtures, interpolated. Up to 16 pad voices read them, and summing
// six harmonics for each one took most of an audio block.
static int16_t padTable[2][513];
static AUDIO inline int padTone(uint32_t p, int bright) {
  const int16_t *y = &padTable[bright][p >> 23];
  return y[0] + (((y[1] - y[0]) * (int)((p >> 11) & 4095)) >> 12);
}
static uint32_t ticks, flutter, wow;
// wow only moves in control(), once every 32 samples. Its lookups are cached
// there instead of repeated in every sample.
static int wowSine, shimmerL, shimmerR, fdnWave[4], fdnShift[4], fdnWander[4];
static int level[4], gain[4], tone, drift, decay, width, room, echo, cents, trans, tape, hold;
static int air, parallel = 24576;
static AUDIO int mix(int a, int b, int amt) { return a + q(b - a, amt); }
static AUDIO inline uint32_t random32(void) {
  static uint32_t state = 0x5ca4efe1;
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return state;
}
static AUDIO inline uint32_t note_inc(int n) {
  static const uint32_t phase[12] FM1_AUDIO_DATA = {203840952u, 215961966u, 228803732u, 242409110u,
                                                    256823506u, 272095026u, 288274639u, 305416341u,
                                                    323577341u, 342818251u, 363203285u, 384800477u};
  return phase[n % 12] >> (8 - n / 12);
}
static AUDIO uint32_t hz(int note) {
  uint32_t step = note_inc(limit(note + trans, 16, 96)) * 2u;
  return step + ((int)(step >> 15) * cents);
}
SMALL void engineInit(void) {
  for (unsigned i = 0; i < 2048; i++) {
    uint32_t p = i << 21;
    int a = sine(p), b = sine(2 * p), c = sine(3 * p), d = sine(4 * p), e = sine(5 * p);
    // Fill odd addresses too, leaving the original oscillators unchanged.
    table[i] = i & 1 ? (a + sine(p + (1u << 21))) / 2 : a;
    if (i > 1024)
      continue;
    // Odd partials of the struck keys, pre-emphasized before the output filter.
    half[STRIKE - LOW][i] = (b * 24 - c * 65 + d * 17 + e * 54 - sine(7 * p) * 26 + sine(9 * p) * 16) / 184;
    // A soft missing fundamental: the strongest partials are harmonics two and three.
    half[0][i] = clip((a * 24 + b * 119 - c * 110 - d * 62 + e * 53 + sine(6 * p) * 24 - sine(7 * p) * 13 +
                        sine(8 * p) * 6 + sine(9 * p) * 4 - sine(10 * p) * 3) /
                       273);
  }
  for (unsigned i = 0; i < 513; i++) {
    uint32_t p = i << 23;
    int a = sine(p), b = sine(2 * p), c = sine(3 * p), d = sine(4 * p);
    padTable[0][i] = (a * 100 + b * 24 + c * 7 - d * 3) / 125;
    padTable[1][i] = (a * 100 + b * 50 + c * 30 + d * 22 + sine(5 * p) * 13 + sine(6 * p) * 7) / 165;
  }
}
typedef struct {
  uint32_t ph, ph2, inc, delta, age, strike, rim;
  int env, peak, pan, off, id, kind, pitch, remaining, accent;
  int shape, smoothGain, spread, lift, glide, event, contour;
  int directMid, directSide, spreadTail, gainTarget, centrePad;
  // The maximum signed gain is 128 * 135, including interpolation.
  int16_t partial[7][4];
} Voice;
enum { POLY = 24, AUTO = 200 };
static Voice v[POLY];
static int kick, hiss, snap, noise1, noise2;
static int distantWidth, distantFade, distance, shimmerGain, earlyWidth;
static int roomEntry, bassSide, bloomDepth, haze, coda;
static int darkM, darkS, bottomS, detail;
static int frontM, frontS, returnLP;
enum { VOICE_FRAMES = 32 };
typedef struct { int mid, side, directMid, directSide, sub, edge; } MixFrame;
static MixFrame frames[VOICE_FRAMES];
static int voiceFramesReady;
static AUDIO SMALL void clear_frames(void) {
  // Volatile stores, as in snow_render: memset lives in Flash.
  volatile int *word = &frames[0].mid;
  for (unsigned i = 0; i < VOICE_FRAMES * sizeof(MixFrame) / sizeof(int); i++)
    word[i] = 0;
}
static uint32_t roomSeed = 0x49c53ec7u;
static inline __attribute__((always_inline)) int breeze(void) {
  roomSeed ^= roomSeed << 13;
  roomSeed ^= roomSeed >> 17;
  roomSeed ^= roomSeed << 5;
  return (int)(roomSeed >> 16) - 32768;
}
static AUDIO inline int cleanWave(uint32_t p) {
  unsigned i = p >> 21;
  int y = table[i];
  return y + (((table[i+1] - y) * (int)((p >> 9) & 4095)) >> 12);
}
static uint32_t thump;
static AUDIO void release(int id) {
  for (int j = 0; j < POLY; j++)
    if (v[j].id == id && !v[j].off)
      v[j].off = 1;
}
static AUDIO SMALL Voice *add(int id, int kind, int note, int vel, int pan) {
  int best = 0, cost = 1000000;
  for (int j = 0; j < POLY; j++) {
    Voice *a = &v[j];
    int score = a->peak ? a->env + (a->off ? 0 : 40000) + (a->age < 1024 ? 40000 : 0) : -1;
    if (score < cost) {
      best = j;
      cost = score;
    }
    if (score < 0)
      break;
  }
  Voice *a = &v[best];
  a->accent = (id == AUTO && kind == FELT && bank.preset < 2 && (note > 76 || (note == 76 && vel == 65)));
  a->age = a->env = a->off = a->remaining = a->smoothGain = 0;
  a->kind = kind;
  a->id = id;
  a->pan = pan;
  a->pitch = note;
  a->peak = (kind == FELT ? 10200 : kind == VEIL ? 4050 : 17500) * vel / 110;
  if (id == AUTO && kind == FELT && bank.preset < 2) {
    int row = playhead / 16 + (bank.preset ? 8 : 0);
    // The two answering phrases have different weight.
    if (note == 69) {
      int early = row % 4 == 0 && playhead % 16 < 5;
      a->peak = a->peak * (row % 4 == 1 ? 70 : row % 4 == 3 ? 121 : early ? 114 : 97) / 100;
    }
    if (note == 72 && row % 4 == 1 && row > 7 && row < 44)
      a->peak = a->peak * 4 / 5;
    if (note == 70)
      a->peak = a->peak * (row % 4 == 1 ? 102 : 97) / 100;
    if (note == 72 && row % 8 == 3 && row >= 8 && row < 44)
      a->peak = a->peak * (playhead % 16 == 12 ? 83 : 37) / 100;
    if (note == 76 && vel != 65 && row >= 8)
      a->peak = a->peak * 5 / 4;
    if (a->accent)
      a->peak = a->peak * (note > 76 ? 136 : 108) / 100;
  }
  if (bank.preset == DISTANT) {
    a->accent = 0;
    a->gainTarget = a->lift = a->spread = a->glide = 0;
    a->event = a->shape = -1;
    a->centrePad = 0;
    a->contour = 128;
    int peak = kind == SUB ? 23500 :
               kind == VEIL ? (note >= 83 ? 7100 : note == 69 ? (playhead >= 256 ? 10750 : 8900) : 12500) :
               note == 71 ? 17900 : note < 64 ? 15200 : note < 70 ? 17000 :
               note >= 86 ? 18400 : note > 74 ? 15400 : 16800;
    // A longer body on the two sustained voices, shorter decay in the low plucks.
    if (kind != VEIL && kind != SUB) {
      if (note == 59 || note == 62) peak = note == 59 ? 18100 : 19350;
      if (note == 64) peak = 19800;
      if (note == 60) peak = playhead < 120 ? 14200 : playhead < 360 ? 14900 : 17700;
      if (note == 67) peak = playhead < 256 ? 15700 : 17800;
      if (note == 71) peak = playhead >= 376 ? 17000 : 19100;
      if (note == 74) peak = playhead >= 365 && playhead < 448 ? 21000 : 19100;
      if (note == 77) peak = 11900;
      if (note == 78) peak = playhead < 446 ? 18900 : 16500;
      if (note == 79) peak = 19500;
      if (note == 81) peak = 16000;
      if (kind == DUST && note < 86) peak += 1600;
      if (note >= 86) peak = playhead < 448 ? 17700 : 18100;
      if (note == 76 && playhead >= 256 && playhead < 480) peak = 19000;
      if (note == 71) peak = peak * (playhead >= 365 && playhead < 448 ? 101 : 90) / 100;
      if (note == 81 && playhead >= 126 && playhead < 380) peak = 16900;
    }
    if (kind == VEIL && note == 69 && playhead >= 380) peak = 14900;
    if (kind == VEIL && note == 64 && playhead >= 376) peak = 14600;
    if (kind == DUST && note < 86 && playhead >= 126 && playhead < 448)
      peak = peak * (playhead >= 352 ? 120 : 113) / 100;
    if (kind == FELT && playhead >= 340 && playhead < 480) {
      if (note == 64 || note == 78) peak = peak * 119 / 100;
      if (note == 74 || note == 76) peak = peak * 112 / 100;
    }
    if (kind == VEIL && note == 57) peak = 19700;
    if (kind == VEIL && playhead >= 384 && note < 82) peak += 1950;
    if (kind == VEIL && note == 64 && playhead < 376) peak = 14500;
    if (kind == VEIL && note == 85) peak = 9450;
    if (kind == DUST && note == 86 && playhead < 360) peak = 13700;
    if (kind == FELT && note < 50) peak = 19200;
    if (kind == VEIL && (note == 67 || note == 72)) peak = 11000;
    if (kind == VEIL && note == 69 && playhead < 380) peak = peak * 106 / 100;
    a->peak = peak * vel / 110 * vel / 110;
  }
  a->strike = a->rim = 0;
  a->ph = kind == VEIL ? random32() : 0;
  a->ph2 = kind == SUB ? 19000000u : kind == FELT ? (random32() >> 3) : random32();
  a->inc = hz(note);
  a->delta = a->inc;
  if (bank.preset == DISTANT) {
    // Events can arrive between two control ticks. Their envelope is still
    // silent until the next tick, but phase must advance in the meantime.
    unsigned skip = (0u - ticks) & (VOICE_FRAMES - 1);
    a->ph += skip * a->inc;
    if (kind != SUB) a->ph2 += skip * a->inc;
  }
  if (id == AUTO && bank.preset < 2) {
    int row = playhead / 16 + (bank.preset ? 8 : 0);
    if (row < 48)
      a->remaining = gate[row][(playhead & 15) / 2] * 3;
  }
  return a;
}
#include "distant.inc"
static inline __attribute__((always_inline)) int key_value(const DistantEvent *e) {
  return e->note + (e->layer == SUB ? 24 : 0);
}
void distant_fill(void) {
  for (int i = 0; i < DISTANT_STEPS; ++i) {
    for (int j = distantIndex[i]; j < distantIndex[i+1]; ++j) {
      const DistantEvent *e = &distantEvents[j];
      volatile uint8_t *key = cell(&bank.distant, e->layer, i);
      if (!*key) *key = key_value(e);
    }
  }
}

static AUDIO SMALL void distant_step(int i, int offset) {
  int anchor[TRACKS] = {0,0,0,0};
  for (int j = distantIndex[i]; j < distantIndex[i+1]; ++j) {
    const DistantEvent *e = &distantEvents[j];
    int tr = e->layer;
    if (!anchor[tr]) anchor[tr] = key_value(e);
    if (e->offset != offset || (bank.distant.mute >> tr & 1)) continue;
    int key = *cell(&bank.distant, tr, i);
    if (!key || key != anchor[tr]) continue;
    Voice *a = add(AUTO+tr, tr, e->note, e->velocity, ((int)(random32() & 2047)-1024));
    a->remaining = e->gate;
    if (tr != SUB) a->event = j;
    a->centrePad = tr == VEIL && e->note == 64 && e->velocity > 75;
    if (tr == SUB && i >= 64 && i < 384) {
      a->shape = i/16 - 4;
      a->peak = 30400;
    }
  }
  if (offset) return;
  for (int tr = 0; tr < TRACKS; ++tr) {
    int key = *cell(&bank.distant, tr, i);
    if (!key || key == anchor[tr] || (bank.distant.mute >> tr & 1)) continue;
    // User-edited steps replace the original stack, including its pickup.
    Voice *a = add(AUTO+tr, tr, key - (tr == SUB ? 24 : 0), 100, 0);
    a->remaining = tr == SUB || tr == VEIL ? 24 : 7;
  }
  sounding = *cell(&bank.distant, track, i);
}
static AUDIO int interval(int note, int index) {
  static const int maj[] FM1_AUDIO_DATA = {0, 7, 11, 16}, min[] FM1_AUDIO_DATA = {0, 7, 10, 15},
                         dom[] FM1_AUDIO_DATA = {0, 7, 10, 16};
  int pc = note % 12;
  if (pc == 0)
    return dom[index];
  return (pc == 2 || pc == 7 || pc == 9 || pc == 4) ? min[index] : maj[index];
}
static AUDIO SMALL void hit(int source, int tr, int note, int vel) {
  if (!vel) {
    release(source);
    return;
  }
  if (bank.preset == DISTANT) {
    add(source, tr, note - (tr == SUB ? 24 : 0), vel, 0);
    return;
  }
  if (tr == DUST) {
    if (note & 1) {
      thump = 0;
      kick = 16200;
    }
    if (note & 2)
      snap = 10300;
    if (note & 4)
      hiss = 6900;
    return;
  }
  if (tr == VEIL) {
    // One key is four voices. Chords that were already fading make room for
    // the new one, and a fourth held chord replaces the oldest played one.
    int held = 0;
    Voice *oldest = 0;
    for (int j = 0; j < POLY; j++) {
      Voice *a = &v[j];
      if (!a->peak || a->kind != VEIL || a->id == source)
        continue;
      if (a->off)
        a->off = 2;
      else if (a->id < AUTO) {
        held++;
        if (!oldest || a->age > oldest->age)
          oldest = a;
      }
    }
    if (held >= 12)
      release(oldest->id);
    release(source);
    for (int k = 0; k < 4; k++) {
      int key = note + interval(note, k);
      if (key < 52)
        key += 12;
      if (source == AUTO + VEIL && bank.preset <= 1) {
        for (unsigned j = 0; j < sizeof(voicings) / sizeof(voicings[0]); j++)
          if (voicings[j][0] == note)
            key = voicings[j][1 + k];
      }
      add(source, VEIL, key, vel, (k & 1 ? 1 : -1) * (k < 2 ? 9500 : 17500));
    }
  } else if (tr == SUB) {
    for (int i = 0; i < POLY; i++)
      if (v[i].kind == SUB)
        v[i].off = 1;
    add(source, tr, note - 24, vel, 0);
  } else {
    add(source, FELT, note, vel, ((int)(random32() & 8191) - 4096));
  }
}

static AUDIO SMALL void tick(void) {
  // Commit before reading step zero. Keep the clock phase and wet tails alive.
  int next = queued;
  if ((playhead & 15) == 15 && next >= 0) {
    for (int t = 0; t < TRACKS; t++)
      release(AUTO + t);
    playhead = 0;
    if (bank.preset == DISTANT || next == DISTANT) {
      for (int j = 0; j < POLY; ++j) v[j].peak = 0;
      distantWidth = distantFade = distance = shimmerGain = earlyWidth = bloomDepth = coda = haze = 0;
      kick = hiss = snap = 0;
      // The room in Distant is scaled down internally. Fade any pre-existing
      // return across the handoff so the previous tail cannot jump in level.
      roomEntry = meter > 2 ? 23500 : 0;
      // Previous tone filter memories must not be replayed on re-entry.
      darkM = darkS = bottomS = detail = returnLP = 0;
      voiceFramesReady = 0;
    }
    bank.preset = next;
    queued = -1;
    tempo24 = scene.bpm * 24u;
    frozen = 0;
    read_scene();
  } else
    playhead = (playhead + 1) % steps();
  volatile Scene *a = &scene;
  if (bank.preset == DISTANT) {
    distant_step(playhead, 0);
    return;
  }
  int cover = bank.preset < 2, row = (bank.preset == 1 ? 8 : 0) + playhead / 16;
  int i = (playhead % 16) / 2;
  if (bank.preset == 0 && (playhead == 0 || playhead == 44 * 16)) {
    release(AUTO + VEIL);
    release(AUTO + SUB);
  }
  for (int t = 0; t < TRACKS; t++) {
    int note = *cell(a, t, playhead);
    if (!note)
      continue;
    if (t == VEIL)
      chord = note;
    if (a->mute >> t & 1)
      continue;
    int vel = t == FELT ? (playhead % 4 ? 89 : 106) : 108;
    if (cover && t == FELT && !(playhead & 1) && melody[row][i] == note) {
      vel = velocity[row][i];
      // The second voice follows the edited step, not a pre-rendered sample.
      int high = accents[row][i];
      if (high == 72 && a->arp)
        hit(AUTO, FELT, 76, 65);
      if (high && (high == 72 || a->arp))
        hit(AUTO, FELT, high, high == 72 ? 74 : high > 76 ? 81 : 65);
    }
    if (cover && t == VEIL)
      vel = row < 8 ? 47 : 83;
    hit(AUTO + t, t, note, vel);
  }
  if (!cover && a->arp && !(a->mute & 1) && !(playhead & 1) && !*cell(a, FELT, playhead)) {
    int i = (playhead >> 1) & 3;
    hit(AUTO, FELT, chord + interval(chord, i) + (i < 2 ? 12 : 0), 63);
  }
  sounding = *cell(a, track, playhead);
}
static AUDIO SMALL void transport(int event) {
  static int first;
  switch (event) {
  case CLOCK_START:
    playhead = bank.preset == 1 ? 123 : steps() - 1;
    substep = 5;
    first = 1;
    distantWidth = distantFade = distance = shimmerGain = earlyWidth = bloomDepth = coda = haze = 0;
    running = 1;
    break;
  case CLOCK_STOP:
    // A scene queued while the stop was pending must not launch on next play.
    queued = -1;
    running = 0;
    playhead = substep = sounding = 0;
    for (int t = 0; t < TRACKS; t++)
      release(AUTO + t);
    break;
  case CLOCK_TICK:
    for (int j = 0; j < POLY; j++)
      if (v[j].remaining && !--v[j].remaining)
        v[j].off = 1;
    if (running && ++substep == 6) {
      substep = 0;
      if (!first && bank.preset == DISTANT && playhead == DISTANT_STEPS-1 &&
          queued < 0 && !bank.distant.arp && !rec) {
        running = playhead = sounding = 0;
        for (int t = 0; t < TRACKS; ++t) release(AUTO+t);
      } else {
        tick();
      }
      first = 0;
    } else if (running && bank.preset == DISTANT && (substep == 1 || substep == 2 || substep == 4)) {
      distant_step(playhead, substep);
    }
    break;
  }
}
static AUDIO SMALL void control(void) {
  // Follow the measured shift from centre to sides, then back on the outro.
  if (bank.preset == DISTANT) {
    roomEntry -= roomEntry > 0 ? 1 + roomEntry/330 : 0;
    if (running) {
      int pos = 6 * playhead + substep;
      earlyWidth += ((pos >= 384 && pos < 1152 ? 5600 : 0) - earlyWidth)/95;
      int rise = limit((pos - 1440) * 55, 0, 32767);
      int fall = limit((2904 - pos) * 385, 0, 32767);
      int target = rise < fall ? rise : fall;
      int full = limit((pos - 700) * 195, 0, 32767);
      int ending = limit((pos - 2130) * 225, 0, 32767);
      int open = limit((pos - 313) * 51, 0, 32767);
      bloomDepth += ((full < fall ? full : fall) - bloomDepth) / 75;
      coda += ((ending < fall ? ending : fall) - coda) / 43;
      haze += ((open < fall ? open : fall) - haze) / 60;
      distantWidth += (target - distantWidth) / 55;
      distantFade += ((pos >= 2880 ? 4200 : 0) - distantFade) / 64;
      int wet = limit((pos - 1950) * 92, 0, 32767);
      distance += ((wet < fall ? wet : fall) - distance) / 32;
      int rise2 = limit((pos - 1050) * 105, 0, 32767);
      shimmerGain += ((rise2 < fall ? rise2 : fall) - shimmerGain) / 48;
    } else {
      distantWidth -= distantWidth / 80;
      distantFade -= distantFade / 240;
      earlyWidth -= earlyWidth / 140;
      bloomDepth -= bloomDepth / 280;
      coda -= coda / 260;
      haze -= haze / 300;
      distance -= distance / 140;
      shimmerGain -= shimmerGain / 160;
    }
  }
  wow += 3800000u;
  flutter += 30900000u;
  wowSine = wave(SINE, wow);
  shimmerL = wave(SINE, wow * 2u + 1200000000u);
  shimmerR = wave(SINE, wow * 3u);
  // The reverb feeds its own output back many times, so every pass repeats this
  // detuning. Faster than about 1 Hz, it turns steady tones into noise.
  static uint32_t sway;
  sway += 950000u;
  for (unsigned j = 1; j < 8; j += 2) {
    fdnWave[j / 2] = wave(SINE, sway * (j + 1) + j * 734799312u);
    fdnShift[j / 2] = (fdnWave[j / 2] + 32768) * drift / 1600;
    fdnWander[j / 2] = fdnWave[j / 2] / 6;
  }
  int bend = tape ? q(wowSine + wave(SINE, flutter) / 5, drift * 5) : 0;
  for (int t = 0; t < 4; t++)
    level[t] += (gain[t] - level[t]) / 3;
  for (int j = 0; j < POLY; j++) {
    Voice *a = &v[j];
    if (!a->peak)
      continue;
    int k = a->kind;
    int attack = k == FELT ? (intro ? 10 : a->accent ? 4 : 11) : k == SUB ? 7 : 96;
    int age = a->age++;
    if (bank.preset == DISTANT) {
      a->inc = hz(a->pitch);
      int pad = k == VEIL;
      int slow = pad || a->pitch >= 86;
      int expression = slow ? 117 : 46 + (bloomDepth >> 10);
      expression += (shimmerGain >> 8) * (slow ? 1 : 0) + (distance >> 10);
      a->lift = slow ? 1120 : 195 + (haze >> 7) + (distance >> 7);
      a->spread = slow ? (a->pitch == 69 ? 9850 : a->pitch == 64 ? 4850 : 8300) : 1800 + (distance >> 3);
      if (!slow && k != SUB) {
        // Trim the sustained centre independently from the attack. Preserve
        // the faster, wider key onset as the room takes over in the outro.
        int head = limit(120 - age, 0, 76);
        int tail = limit(age - 64, 0, 104);
        a->spreadTail = a->pitch > 69 ? tail * 24 : 0;
        a->directMid = head * (coda >> 9) - a->spreadTail;
        a->directSide = head * (coda >> (k == DUST ? 11 : 9));
      }
      a->glide = (a->inc >> 15) * (slow ? drift*6 : drift*3);
      int wobble = q(wave(FINE, wow * (slow ? 6u : 4u) + j * 957734821u), expression*drift/26);
      int mod = k == SUB ? 0 : bend / 4 + wobble - drift / 2 + limit(9-age,0,9)*12;
      if (pad && a->pitch == 64) mod = bend/6 + wobble/4 + 16;
      a->delta = a->inc + (int)(a->inc >> 15)*mod;
      attack = pad ? (a->pitch >= 83 ? 81 : (a->pitch == 69 || a->pitch == 57) ? 87 : a->centrePad ? 314 : 196) :
               k == SUB ? 23 : a->pitch >= 86 ? 20 : 5 + distance / 14600;
      if (a->off) {
        int tail = pad ? 225 : k == SUB ? 16 : (slow ? 139 : 36) + decay;
        a->env -= a->env/tail + 1;
      } else if (age <= attack) {
        a->env += (a->peak-a->env)/(attack+1-age);
      } else if (k != SUB && !pad) {
        a->env -= 1+a->env/((slow ? 190 : a->pitch == 71 ? 219 : a->pitch == 74 ? 159 : a->pitch < 69 ? 95 : 100)+decay*2);
      }
      if (a->env <= 0) {
        a->peak = 0;
        continue;
      }
      if (a->event >= 0) {
        // Three expression values per attack, interpolated in the control loop.
        const uint8_t *g = distantEvents[a->event].expression;
        int pos = limit(age - 48, 0, 256);
        if (pad) {
          int gate = distantEvents[a->event].gate;
          pos = limit((gate - a->remaining) * 256 / gate, 0, 256);
        }
        int part = pos > 128;
        a->contour = g[part] + (((g[part+1]-g[part])*(pos - part*128)) >> 7);
      }
      // All of these factors change at the control rate. Only interpolate
      // the resulting gain in the sample loop.
      int target = (q(a->env,level[k])*a->contour) >> 7;
      if (k != SUB && k != VEIL && a->pitch < 86) {
        int accent = limit(102 - (int)a->age, 0, 76);
        int lift = a->pitch < 69 ? -1540 : -1620;
        if (k == DUST) lift -= 880;
        target += wide_q(target, lift + accent * 38 - (coda >> 5));
      }
      a->gainTarget = target * 256;
      if (k == SUB && a->shape >= 0 && !a->off) {
        // Read a spectral envelope at musical time and glide between knots.
        int tick = limit(((playhead & 15)*6 + substep) - 6, 0, 84);
        int row = tick/12, frac = tick%12;
        const int8_t (*lo)[4] = bassShape[a->shape][row];
        const int8_t (*hi)[4] = bassShape[a->shape][row < 7 ? row+1 : row];
        // Reconstruct the measured phase relationships of the upper harmonics.
        // Leave the sub in the centre and move only the quiet upper bands.
        static const int scale[7] FM1_AUDIO_DATA = {135, 125, 111, 108, 108, 102, 98};
        for (int h = 0; h < 7; h++) {
          for (int c = 0; c < 4; c++) {
            int target = (lo[h][c]*12 + (hi[h][c]-lo[h][c])*frac) * (c < 2 ? scale[h] : 43) / 12;
            int16_t *amp = &a->partial[h][c];
            *amp = age ? *amp + (target - *amp) / 18 : target;
          }
        }
      }
      continue;
    }
    int detune = (k == SUB ? 0 : drift * 3);
    a->inc = hz(a->pitch);
    int wobble = wave(SINE, wow * 3u + j * 957734821u) * drift / 14100;
    int scoop = k == FELT && age < 34 ? (age - 34) * 13 : 0;
    int mod = bend / 3 + wobble * 2 / 3 - detune / 2 + scoop / 3;
    if (k == VEIL)
      mod += wobble / 3;
    if (k == SUB)
      mod = 15;
    if (a->accent)
      mod = bend / 4 - detune / 2 + limit(5 - age, 0, 5) * 85;
    a->delta = a->inc + (int)(a->inc >> 15) * mod;
    if (k == FELT && age > attack) {
      int d = a->accent ? (a->pitch > 76 ? 155 : 110) + decay : 172 + decay * 4;
      if (a->off && age > 100 && !a->accent)
        d = a->pitch == 76 ? d * 3 / 5 : a->pitch == 65 ? d / 3 : d * 2 / 5;
      a->env -= a->env / d + 1;
    } else if (a->off && age > attack) {
      a->env -= a->env / (k == SUB ? 6 : a->off > 1 ? 40 : 95 + decay * 2) + 1;
    } else if (age <= attack) {
      a->env += (a->peak - a->env) / (attack + 1 - age);
    }
    if (a->env < 1 || (k == VEIL && a->id == AUTO + VEIL && a->pitch == 72 && chord == 50 && age >= 1410))
      a->peak = 0;
  }
}
static AUDIO inline int scaled(int64_t gain, int s) { return (int)((gain * s) >> 23); }
// Everything about a note that holds between two control steps. The sample loop
// is built twice, for the slow voices and for the keys, and only adds products.
typedef struct {
  int body, wide, second, third, lift, fifth, spread, halo2, wide2, wide3, accent, direct;
} Tone;
static AUDIO inline __attribute__((always_inline)) void distant_tone(Voice *a, const Tone *t, int slow) {
  uint32_t p = a->ph, p2 = a->ph2, delta = a->delta, detuned = delta + a->glide;
  uint32_t rotation = (unsigned)a->pitch * 1523900879u;
  int gainNow = a->smoothGain, goal = a->gainTarget, pan = a->pan;
  int dip = t->accent * 2 / 3;
  for (int i = 0; i < VOICE_FRAMES; ++i) {
    MixFrame *f = &frames[i];
    gainNow += (goal - gainNow) >> 5;
    p += delta;
    p2 += detuned;
    int body = cleanWave(p), wide = cleanWave(p2), h2 = wave(FINE, 2u*p);
    int y = body*t->body + wide*t->wide + h2*t->second + wave(FINE, 3u*p)*t->third + wave(FINE, 4u*p)*t->lift;
    int s = (body - wide)*t->spread + h2*t->halo2 + wave(FINE, 2u*p2)*t->wide2 + wave(FINE, 3u*p2)*t->wide3;
    if (slow)
      s += wave(FINE, 4u*p2)*1180;
    else {
      if (t->fifth) y += (wave(FINE, 5u*p) - wave(FINE, 6u*p))*t->fifth;
      if (t->accent) s += wave(FINE, p2 + rotation)*t->accent;
    }
    int z = scaled(gainNow, y >> 15);
    int sd = scaled(gainNow, s >> 15) + q(z, pan);
    if (slow) {
      if (a->centrePad) {
        // Keep the sustained centre out of the long stereo tail.
        f->directMid += scaled(gainNow, q(body, 20200 + (distantWidth >> 4) + (distance >> 4)));
        z /= 3;
        sd /= 3;
      }
    } else {
      z -= q(z, dip);
      if (t->direct) {
        f->directMid += q(z, a->directMid);
        f->directSide += q(sd, a->directSide) + scaled(gainNow, q(wave(FINE, p2 + 0x40000000u), a->spreadTail));
      }
    }
    f->mid += z;
    f->side += sd;
  }
  a->smoothGain = gainNow;
  a->ph = p;
  a->ph2 = p2;
}
// Mix one voice at a time between envelope updates. Oscillator phases,
// gain interpolation, dry paths and all seven bass partials run at audio rate.
static AUDIO __attribute__((noinline)) void distant_block(void) {
  clear_frames();
  for (int j = 0; j < POLY; ++j) {
    Voice *a = &v[j];
    if (!a->peak) continue;
    int k = a->kind, pitch = a->pitch;
    if (k == SUB) {
      uint32_t p = a->ph, delta = a->delta;
      int gainNow = a->smoothGain, goal = a->gainTarget;
      for (int i = 0; i < VOICE_FRAMES; ++i) {
        gainNow += (goal - gainNow) >> 5;
        int amt = gainNow >> 8;
        p += delta;
        int y = 0;
        if (a->shape >= 0) {
          uint32_t ph = p;
          int edge = 0;
          for (int h = 0; h < 7; ++h, ph += p) {
            const int16_t *coef = a->partial[h];
            int s = cleanWave(ph), c = cleanWave(ph + 0x40000000u);
            y += q(s, coef[0]) + q(c, coef[1]);
            edge += q(s, coef[2]) + q(c, coef[3]);
          }
          frames[i].edge += q(edge, amt);
        } else {
          y = cleanWave(2u*p)*2/5 - cleanWave(3u*p)/5;
        }
        frames[i].sub += q(y,amt);
      }
      a->smoothGain = gainNow;
      a->ph = p;
    } else {
      int slow = k == VEIL || pitch >= 86;
      int broad = slow && pitch != 69 && pitch != 64;
      int pad = k == VEIL && pitch < 82;
      Tone t;
      t.body = broad ? 20480 : 28672;
      t.wide = 32768 - t.body;
      t.lift = a->lift;
      t.spread = a->spread;
      t.second = pitch >= 86 ? 4990 : pitch >= 82 ? 1720 : 1090 + tone * 13;
      t.third = pitch >= 86 ? -1700 : pitch >= 82 ? -1050 :
                1020 + tone * 22 + air * 8 + (distance >> 5) + (shimmerGain >> 7);
      t.halo2 = 215 + (haze >> 6);
      t.wide2 = (pitch >= 86 ? 2170 : 0) - t.halo2;
      t.wide3 = 430 + (distance >> 6);
      if (pad) {
        t.third += 670 + (shimmerGain >> 5);
        t.wide3 += 950 + (shimmerGain >> 5);
      }
      t.fifth = pitch < 72 ? 314 + (haze >> 7) : 0;
      t.accent = q(distance, limit(132 - (int)a->age, 0, 82) * (k == DUST ? 177 : 230));
      t.direct = a->directMid || a->directSide || a->spreadTail;
      if (slow)
        distant_tone(a, &t, 1);
      else
        distant_tone(a, &t, 0);
    }
  }
  voiceFramesReady = 1;
}
// The same for the other scenes. Everything about a note except its oscillator
// phases changes at the control rate, so it is worked out once per 32 samples.
// The gain ramps between control steps: a stepped one buzzes at 690 Hz.
static AUDIO __attribute__((noinline)) void voice_block(void) {
  clear_frames();
  for (int j = 0; j < POLY; j++) {
    Voice *a = &v[j];
    if (!a->peak)
      continue;
    int k = a->kind, age = (int)a->age, pan = a->pan;
    uint32_t p = a->ph, p2 = a->ph2, delta = a->delta;
    uint32_t delta2 = delta + (a->inc >> 15) * (drift * 3);
    int goal = (a->env * level[k]) >> 7;
    if (k == SUB)
      // Bass has a short crossfade between notes and its own mono bus.
      // No sends to the modulated early reflections, delay or reverb.
      goal = wide_q(goal, 32113 + limit(132 - age, 0, 132) * 171);
    int amp = a->smoothGain, step = (goal - amp) >> 5;
    a->smoothGain = goal;
    if (k == SUB) {
      int seventh = a->pitch == 26;
      for (int i = 0; i < VOICE_FRAMES; i++) {
        amp += step;
        p += delta;
        int s = wave(LOW, p);
        if (seventh)
          s = (s * 30802 - wave(SINE, p * 7u) * 2341) >> 15;
        frames[i].sub += scaled(amp, s);
      }
    } else if (k == FELT) {
      int transient = limit(247 - age, 0, 247) * 4 / 5;
      int excite = limit(104 - age, 0, 104);
      int bite = 2390 + tone * 46 + transient * (a->accent ? 11 : 9);
      if (a->pitch == 69)
        bite = bite * (chord == 55 ? 96 : 72) / 100;
      if (intro)
        bite = bite * 3 / 5;
      if (a->pitch < 68)
        bite = bite * 2 / 3;
      if (a->pitch >= 76)
        bite = bite * 3 / 5;
      if (a->pitch == 70)
        bite = bite * 4 / 5;
      int scale = 16384, octave = 0;
      if (a->pitch == 76) {
        if (a->accent || (chord == 50 && playhead % 32 < 16))
          octave = 340 + transient * (a->accent ? 8 : 13);
        scale = scale * (a->accent ? 123 : 143) / 100;
      }
      if (a->pitch == 65 && a->id == AUTO)
        scale = scale * (chord == 50 && playhead % 16 < 5 ? 87 : 69) / 100;
      if (a->pitch == 67 && a->id == AUTO)
        scale = scale * 3 / 5;
      if (intro && a->pitch > 76)
        scale = scale * (playhead <= 89 ? 89 : 61) / 100;
      int body = scale * 4 / 10, pair = scale * 3 / 10;
      // Two lightly stretched, independently decaying partials make the bell.
      // The short upper mode dies before the round, sustained second partial.
      int bell = q(scale, 120 + transient * (a->pitch == 76 ? 4 : a->accent ? 15 : 7));
      int upper = q(scale, excite * (a->accent ? 23 : 11));
      bite = q(scale, bite);
      octave = q(scale, octave);
      // Keep the hammer centre in focus while the fundamental goes into the tank.
      uint32_t odd = a->pitch < 68 ? 5u : 3u;
      int hammer = a->pitch > 76    ? 1060
                   : a->accent      ? 2710
                   : a->pitch == 76 ? 1630
                   : a->pitch == 69 ? 890
                   : a->pitch == 72 ? 1040
                                    : 625;
      hammer = q(hammer, transient * 150);
      if (a->pitch >= 68)
        hammer = -hammer;
      // Only the upper partials spread to the sides of each strike.
      int edge = 1720 + tone * 43;
      // Let the bell open up after the initial strike. The two slightly
      // detuned partials also feed the room, leaving the hammer in the centre.
      int ring = a->pitch == 76 ? 41 : a->pitch == 72 ? 31 : 0;
      ring *= limit(age - 15, 0, 76);
      // Separate stable attack from the drifting pair in the tail.
      uint32_t first = a->strike, rim = a->rim;
      uint32_t firstDelta = a->inc - (a->inc >> 13), rimDelta = a->inc * 2u + (a->inc >> 7);
      for (int i = 0; i < VOICE_FRAMES; i++) {
        amp += step;
        p += delta;
        p2 += delta2;
        first += firstDelta;
        rim += rimDelta;
        int one = wave(SINE, p), two = wave(SINE, p2);
        int s = one * body + (two + wave(SINE, first)) * pair + wave(STRIKE, first) * bite + wave(SINE, rim) * bell;
        if (upper)
          s += wave(SINE, rim * 2u) * upper;
        if (octave)
          s += wave(SINE, first * 2u) * octave;
        if (hammer)
          frames[i].sub += scaled(amp, q(wave(SINE, first * odd), hammer));
        int w = (one - two) * 8192 + (wave(STRIKE, p) - wave(STRIKE, p2)) * edge;
        if (ring)
          w += (wave(SINE, p * 3u) - wave(SINE, p2 * 3u)) * ring;
        int z = scaled(amp, s >> 14);
        frames[i].mid += z;
        frames[i].side += q(z, pan) + scaled(amp, w >> 15);
      }
      a->strike = first;
      a->rim = rim;
    } else {
      int scale = 8192;
      if (a->pitch == 60)
        scale = scale * (intro ? 173 : chord == 50 ? 206 : chord == 53 ? 54 : 124) / 100;
      if (a->pitch == 64)
        scale = scale * (intro ? 161 : 123) / 100;
      if (a->pitch == 67)
        scale = scale * 3 / 5;
      if (a->pitch == 62 || a->pitch == 65)
        scale = scale * (intro ? 83 : chord == 55 ? 33 : 68) / 100;
      if (a->pitch == 72 && !intro) {
        // Release the top C of D minor before the answering high E.
        if (chord == 50 && a->id == AUTO + VEIL)
          scale = scale * limit(1410 - age, 0, 550) / 550;
        int low = scale * (chord == 55 ? 82 : 156) / 100, third = scale / (chord == 55 ? 5 : 4);
        for (int i = 0; i < VOICE_FRAMES; i++) {
          amp += step;
          p += delta;
          p2 += delta2;
          int one = wave(SINE, p), two = wave(SINE, p2);
          int s = (one + two) * low + (wave(SINE, p * 3u) + wave(SINE, p2 * 3u)) * third;
          int z = scaled(amp, s >> 14);
          frames[i].mid += z;
          frames[i].side += q(z, pan) + scaled(amp, (one - two) >> 2);
        }
      } else {
        int bright = q(scale, tone * 280), plain = scale - bright;
        for (int i = 0; i < VOICE_FRAMES; i++) {
          amp += step;
          p += delta;
          p2 += delta2;
          int two = wave(SINE, p2);
          int z = scaled(amp, (padTone(p, 0) * scale + two * plain + padTone(p2, 1) * bright) >> 14);
          frames[i].mid += z;
          frames[i].side += q(z, pan) + scaled(amp, (wave(SINE, p) - two) >> 2);
        }
      }
    }
    a->ph = p;
    a->ph2 = p2;
  }
  voiceFramesReady = 1;
}
// The per-sample rest of these scenes: bloom, drums, overtones and air.
static AUDIO void voices(int *left, int *right, int *bass) {
  const MixFrame *f = &frames[(ticks - 1u) & (VOICE_FRAMES - 1)];
  int l = 0, r = 0, b = 0;
  if (voiceFramesReady) {
    l = f->mid + f->side;
    r = f->mid - f->side;
    b = f->sub;
  }
  static const int notes[4] FM1_AUDIO_DATA = {65, 67, 69, 76};
  // Warm lower octave of the pad. Its slow, wide bloom sits above the
  // mono bass and remains independently controllable on the Veil channel.
  static uint32_t bloomL, bloomR;
  static int bloom;
  // The pitch tables only change with the chord, Shift or Cents.
  static int tunedTrans = -999, tunedCents = -999, tunedChord = -1;
  static uint32_t bloomInc, cloudInc[4];
  if (trans != tunedTrans || cents != tunedCents) {
    tunedTrans = trans;
    tunedCents = cents;
    tunedChord = -1;
    for (int k = 0; k < 4; k++)
      cloudInc[k] = hz(notes[k]);
  }
  if ((ticks & 31) == 1) {
    int active = running && bank.preset < 2 && !intro && (bank.preset || playhead < 44 * 16);
    int target = active ? level[VEIL] / 9 : 0;
    bloom += (target - bloom) / (active ? 48 : 25);
  }
  if (bloom > 48) {
    if (chord != tunedChord) {
      tunedChord = chord;
      bloomInc = hz(limit(chord, 50, 64));
    }
    uint32_t mid = bloomInc;
    bloomL += mid - (mid >> 9);
    bloomR += mid + (mid >> 9);
    l += q(wave(SINE, bloomL), bloom);
    r += q(wave(SINE, bloomR), bloom);
  }
  if (kick || snap || hiss) {
    int n = (int)(random32() >> 16) - 32768;
    noise1 += (n - noise1) / 2;
    noise2 += (noise1 - noise2) / 5;
    thump += 9000000u + kick * 1200u;
    int drum = q(wave(SINE, thump), kick) + q(noise1 - noise2, snap) + q(n - noise1, hiss);
    kick -= kick ? 1 + kick / 1670 : 0;
    snap -= snap ? 1 + snap / 1170 : 0;
    hiss -= hiss ? 1 + hiss / 430 : 0;
    b += q(drum, level[DUST]);
  }
  // Quiet, diffuse overtones above the chords. Each pair of quadrature
  // oscillators gets its own slow, filtered noise envelope in each channel.
  static int mist[2][4], airGain;
  static uint32_t cloud[4];
  if ((ticks & 31u) == 1u) {
    int target = running && bank.preset != DISTANT && (bank.preset || playhead < 44 * 16) ? level[VEIL] * air / 50 : 0;
    airGain += (target - airGain) / 41;
    for (int k = 0; k < 4; k++)
      for (int c = 0; c < 2; c++) {
        int n = (int)(random32() >> 16) - 32768;
        mist[c][k] += (n - mist[c][k]) / 18;
      }
  }
  if (airGain > 64)
    for (int k = 0; k < 4; k++) {
      uint32_t ph = cloud[k] += cloudInc[k];
      int vol = q(airGain, k == 3 ? 12300 : k == 1 ? 11200 : 15100);
      l += q(q(wave(SINE, ph), mist[0][k]), vol);
      r += q(q(wave(SINE, ph + 1073741824u), mist[1][k]), vol);
      // Softly voiced upper modes follow the same slow movement as the pad.
      int partial = wave(SINE, ph * (k == 3 ? 3u : 4u));
      int halo = q(q(partial, mist[0][k] - mist[1][k]), q(airGain, intro ? 800 : 370));
      l += halo;
      r -= halo;
    }
  if (airGain > 64) {
    // Narrow the centre of the noise bed and spread the upper band.
    // Slower fluctuations follow the pad and leave space for the bell.
    static int airL, airR, smoothL, smoothR, lowSide, lastWide;
    int a = (int)(random32() >> 16) - 32768;
    int b2 = (int)(random32() >> 16) - 32768;
    airL += (a - airL) / 2;
    airR += (b2 - airR) / 2;
    smoothL += (airL - smoothL) / 4;
    smoothR += (airR - smoothR) / 4;
    int common = ((airL - smoothL) + (airR - smoothR)) / 2;
    int wide = ((airL - smoothL) - (airR - smoothR)) / 2;
    lowSide += (wide - lowSide) / 4;
    int lift = (intro ? 2240 : 2510) + wowSine / 155;
    int diffuse = q(wide - lowSide, q(airGain, lift)) + q(wide - lastWide, q(airGain, intro ? 470 : 810));
    lastWide = wide;
    int centre = q(common, airGain / 54);
    l += centre + diffuse;
    r += centre - diffuse;
  }
  *left = l;
  *right = r;
  *bass = b;
}

// Eight prime-length delays, an orthogonal scattering matrix, and a
// separate tempo-synced cross delay. No allocation or floating point in ISR.
// Full 17-bit signed delay samples without the padding of a 32-bit array.
// Keep the sign plane separate. All filtering uses 32/64-bit arithmetic.
enum { EARLY_AT = 11892, DIFFUSE_AT = EARLY_AT + 2048, ROOM_SIZE = DIFFUSE_AT + 2048 };
static uint16_t roomBits[ROOM_SIZE];
static uint32_t roomSigns[(ROOM_SIZE + 31) / 32];
static inline __attribute__((always_inline)) int room_read(unsigned i) {
  unsigned sign = (roomSigns[i >> 5] >> (i & 31)) & 1;
  return (int)roomBits[i] - (int)(sign << 16);
}
static inline __attribute__((always_inline)) void room_write(unsigned i, int value) {
  unsigned mask = 1u << (i & 31);
  roomBits[i] = (uint16_t)value;
  roomSigns[i >> 5] = (roomSigns[i >> 5] & ~mask) | (value < 0 ? mask : 0u);
}
static int16_t delay[2][8192];
static AUDIO inline int headroom(int x) { return limit(x, -59000, 59000); }

static const unsigned start[8] FM1_AUDIO_DATA = {0, 953, 2070, 3319, 4692, 6203, 7902, 9781};
static const int length[8] FM1_AUDIO_DATA = {953, 1117, 1249, 1373, 1511, 1699, 1879, 2111};
static int pos[8], damp[8], dp, dl, dr, tap, tapPrev, fade;
static int lp[2][3], dc[2];
// Modulated early reflections, with fractional reads for continuous pitch.

static int ep;
static AUDIO int shimmer(int ch, int x, int lfo) {
  unsigned base = EARLY_AT + ch * 1024;
  room_write(base + ep, headroom(x));
  int depth = bank.preset == DISTANT ? 194 + (shimmerGain >> 7) + (distance >> 7) : 92;
  int posQ8 = (ch ? 558 : 417) * 256 + q(lfo, drift * depth);
  int index = (ep - (posQ8 >> 8)) & 1023;
  int here = room_read(base + index);
  return here + wide_q(room_read(base + ((index - 1) & 1023)) - here, (posQ8 & 255) * 128);
}
static AUDIO int smooth(int x, int *state, int c) {
  int delta = limit(x - *state, -65000, 65000);
  *state += q(delta, c);
  return *state;
}
static AUDIO int output(int input, int ch) {
  int f = bank.preset == DISTANT ? 14500 + tone*150 + (coda >> 4) : (intro ? 7230 : 8530) + tone * 147;
  int z = smooth(input * 4 / 5, &lp[ch][0], f);
  z = smooth(z, &lp[ch][1], f);
  z = smooth(z, &lp[ch][2], f + 2400);
  // DC blocker. The stereo peak detector follows both channel filters.
  int ac = z - (dc[ch] >> 6);
  dc[ch] += ac;
  return ac;
}

// A stereo-linked 64-sample lookahead keeps simultaneous attacks clean.
// Peak groups span 32 frames. The following group ramps to the requested
// gain before the detected peak reaches the DAC. The 0.6 s release keeps
// the bass and the beating of held notes from modulating the gain.
static AUDIO void master_pair(int *left, int *right) {
  static int future[64][2];
  static int gain = 32768 << 5, stepGain, peak, previous = 32768;
  unsigned pos = ticks & 63u;
  int l = future[pos][0], r = future[pos][1];
  int x = *left, y = *right;
  future[pos][0] = x;
  future[pos][1] = y;
  int a = x < 0 ? -x : x, b = y < 0 ? -y : y;
  if (a > peak) peak = a;
  if (b > peak) peak = b;
  gain += stepGain;
  *left = wide_q(l, gain >> 5);
  *right = wide_q(r, gain >> 5);
  if (!(ticks & 31)) {
    const int ceiling = 28836;
    int next = peak <= ceiling ? 32768 : (ceiling << 15) / peak;
    int bound = next < previous ? next : previous;
    previous = next;
    peak = 0;
    int change = bound - (gain >> 5);
    stepGain = change < 0 ? change : (change + 399) / 400;
  }
}
// Decorrelate the wet signal before scattering. Leave the direct notes intact.

static int writeHead;
static AUDIO int spread(int ch, int z) {
  static int low[2];
  z -= smooth(z, &low[ch], bank.preset == DISTANT ? 3270 : 840);
  for (int j = 0; j < 2; j++) {
    int t = j ? (ch ? 419 : 337) : (ch ? 163 : 113);
    if (bank.preset == DISTANT) t = j ? (ch ? 487 : 449) : (ch ? 283 : 239);
    unsigned base = DIFFUSE_AT + (2*ch + j)*512;
    int d = room_read(base + ((writeHead - t) & 511));
    int diffusion = bank.preset == DISTANT ? 15400 : 19800;
    int a = d - wide_q(headroom(z), diffusion);
    room_write(base + writeHead, headroom(z + wide_q(a, diffusion)));
    z = a;
  }
  return z;
}
// A parallel, stereo-linked compressor on the upper part of the room return.
// No dry signal or bass enters the detector. The wet signal is delayed by
// the same 9 samples as the FIR branch, so the two sum without comb filtering.
static AUDIO void roomAir(int *left, int *right) {
  // Symmetric Q14 high pass at 22050 Hz. Stop band to 810 Hz, pass from 2600 Hz.
  static const int16_t tapHP[10] FM1_AUDIO_DATA = {451, 300, 226, -17, -438, -997, -1614, -2174, -2566, 13658};
  static int32_t history[2][32];
  static int peak, envelope, gainHP = 32768, targetHP = 32768;
  unsigned head = ticks & 31u;
  int *channel[2] = {left, right};
  gainHP += (targetHP - gainHP) / 32;
  for (int c = 0; c < 2; c++) {
    int32_t *h = history[c];
    h[head] = headroom(*channel[c]);
    int full = h[(head - 9) & 31u];
    int64_t sum = full * tapHP[9];
    for (unsigned j = 0; j < 9; j++)
      sum += (h[(head - j) & 31u] + h[(head + j - 18) & 31u]) * tapHP[j];
    int band = (int)(sum >> 14);
    int magnitude = band < 0 ? -band : band;
    if (magnitude > peak)
      peak = magnitude;
    *channel[c] = full + wide_q(wide_q(band, gainHP), parallel);
  }
  if (!head) {
    // One update every 1.45 ms. Peak attack about 11 ms, release about 190 ms.
    int delta = peak * 256 - envelope;
    envelope += delta / (delta > 0 ? 8 : 132);
    peak = 0;
    // 2:1 above threshold: gain = sqrt(threshold / peak). Newton step in Q15.
    int env = envelope >> 8;
    int threshold = 210;
    if (env <= threshold)
      targetHP = 32768;
    else {
      int ratio = (threshold << 15) / env;
      targetHP = limit((targetHP + (ratio << 15) / targetHP) / 2, 1, 32768);
    }
  }
}
static AUDIO void process(int *left, int *right) {
  if (!(ticks++ & 31))
    control();
  int l, r, b;
  int distant = bank.preset == DISTANT;
  if (distant) {
    unsigned i = (ticks - 1u) & (VOICE_FRAMES - 1);
    if (!i) distant_block();
    // A bar-aligned scene switch can land inside a control interval.
    const MixFrame *f = &frames[i];
    l = r = b = bassSide = frontM = frontS = 0;
    if (voiceFramesReady) {
      l = f->mid + f->side;
      r = f->mid - f->side;
      b = f->sub;
      bassSide = f->edge;
      frontM = f->directMid;
      frontS = f->directSide;
    }
  } else {
    if (!((ticks - 1u) & (VOICE_FRAMES - 1))) voice_block();
    voices(&l, &r, &b);
  }
  if (distant) {
    // Scale before the 16-bit delay and diffusion network, then compensate
    // only in the dry/wet mixer. This preserves headroom on stacked notes.
    l = l / 3;
    r = r / 3;
  }
  int u = shimmer(0, l, shimmerL);
  int w = shimmer(1, r, shimmerR);
  ep = (ep + 1) & 1023;
  if (distant) {
    // Smooth, decorrelated reflections. Motion grows as the dry keys recede.
    int depth = drift * (92 + (shimmerGain >> 8) + (distance >> 10));
    int wash = wide_q(u - w, depth);
    l = (l * 3) / 4 + wash;
    r = (r * 3) / 4 - wash;
  } else {
    l = (l * 3) / 4 + q(w, drift * 196);
    r = (r * 3) / 4 + q(u, drift * 196);
  }
  int di = (dp - tap) & 8191;
  int el = delay[0][di], er = delay[1][di];
  if (fade) {
    int old = (dp - tapPrev) & 8191;
    el = mix(el, delay[0][old], fade);
    er = mix(er, delay[1][old], fade);
    fade -= 32;
  }
  smooth(el, &dl, 11750);
  smooth(er, &dr, 11750);
  // Store the dark echo at 11.025 kHz. Average each pair before decimation.
  static int lastL, lastR;
  if (ticks & 1u) {
    lastL = l;
    lastR = r;
  } else {
    delay[0][dp] = clip((lastL + l) / 2 + q(dr, echo * (bank.preset == DISTANT ? 155 : 292)));
    delay[1][dp] = clip((lastR + r) / 2 + q(dl, echo * (bank.preset == DISTANT ? 155 : 292)));
    dp = (dp + 1) & 8191;
  }
  int send = distant ? echo * (322 - (distance >> 9)) : echo * 254;
  if (distant && roomEntry) send -= q(send, roomEntry);
  l += q(dr, send);
  r += q(dl, send);
  int sl = spread(0, l), sr = spread(1, r);
  writeHead = (writeHead + 1) & 511;
  int d[8];
  static int heading[8], flutterNoise[8], scatter[8], excursion[8];
  // Modulate alternate FDN lines by a few samples to diffuse pitched reflections.
  for (int j = 0; j < 8; j++) {
    int read = room_read(start[j] + pos[j]);
    if (distant && !hold && drift) {
      // Smooth independent, aperiodic motion in the late reflections. Each line
      // glides to a new random offset every 0.74 s, one line after another.
      // Centre the modulation around a fixed tap to avoid pitch ramps.
      if ((ticks & 31u) == 1) {
        if (!(((ticks >> 5) + 64u * j) & 511u)) heading[j] = breeze() / 4;
        flutterNoise[j] += (heading[j] - flutterNoise[j]) / 64;
        scatter[j] += (flutterNoise[j] - scatter[j]) / 64;
      }
      excursion[j] += (scatter[j] - excursion[j]) >> 6;
      int motion = excursion[j] + fdnWander[j / 2];
      int frac = 1536 + limit((motion * drift * (28 + (haze >> 11) - (coda >> 11))) >> 14, -1510, 1510);
      int ix = pos[j] + (frac >> 8);
      if (ix >= length[j]) ix -= length[j];
      int next = ix+1 == length[j] ? 0 : ix+1;
      int at = room_read(start[j] + ix);
      read = at + wide_q(room_read(start[j] + next) - at, (frac & 255) << 7);
    } else if ((j & 1) && !hold && drift) {
      int frac = fdnShift[j / 2];
      int ix = pos[j] + (frac >> 8);
      if (ix >= length[j])
        ix -= length[j];
      int next = ix + 1 == length[j] ? 0 : ix + 1;
      int at = room_read(start[j] + ix);
      read = at + wide_q(room_read(start[j] + next) - at, (frac & 255) << 7);
    }
    d[j] = smooth(read, &damp[j], hold ? 31300 : distant ? 18300 + tone * 86 : (intro ? 15000 : 13400) + tone * 86);
  }
  int wl = (d[0] - d[2] + d[4] - d[6]) / 2, wr2 = (d[1] - d[3] + d[5] - d[7]) / 2;
  int earlyL = d[1]-d[6], earlyR = d[2]+d[7];
  for (int h = 1; h <= 4; h *= 2)
    for (int j = 0; j < 8; j += 2 * h)
      for (int i = j; i < j + h; i++) {
        int x = d[i], y = d[i + h];
        d[i] = x + y;
        d[i + h] = x - y;
      }
  if (distant) {
    // Smooth spectral motion across the existing reflections. Each channel
    // receives a different, slowly changing combination of delay lines.
    static int roomMotion[2], cross[2];
    for (int j = 0; j < 2; j++) {
      if ((ticks & 31u) == 1) roomMotion[j] += (scatter[3 * j + 1] - roomMotion[j]) / 8;
      cross[j] += (roomMotion[j] - cross[j]) >> 6;
    }
    int depth = drift * (76 + (bloomDepth >> 7) + (shimmerGain >> 6) + (distance >> 6));
    wl += wide_q(earlyL, wide_q(cross[0], depth));
    wr2 += wide_q(earlyR, wide_q(cross[1], depth));
  }
  int feedback = hold ? 11576 : distant ? 10270 + room * 12 + (haze >> 8) - (coda >> 7) : 10030 + room * 14;
  int in[2] = {hold ? 0 : sl / 2, hold ? 0 : sr / 2};
  for (int j = 0; j < 8; j++) {
    // Lines 1, 2, 4 and 7 take the input inverted.
    int x = 0x96 >> j & 1 ? -in[j & 1] : in[j & 1];
    int z = wide_q(d[j], feedback) + x;
    room_write(start[j] + pos[j], headroom(z));
    if (++pos[j] == length[j])
      pos[j] = 0;
  }
  static int direct[3][16];
  unsigned put = ticks & 15u, get = (ticks - 9u) & 15u;
  direct[0][put] = l;
  direct[1][put] = r;
  direct[2][put] = b;
  if (distant) {
    int dry = 28100 - room*74 - distance/3;
    int wet = room * (240 + bloomDepth/748 + distance/647);
    if (roomEntry) wet -= q(wet, roomEntry);
    // A faint opposite-channel reflection arrives 8 ms after the wet field.
    static int16_t reflections[177];
    static unsigned cursor, lastTap, priming;
    if (ticks - lastTap != 1) priming = 177;
    lastTap = ticks;
    if (priming) --priming;
    else wr2 -= reflections[cursor];
    reflections[cursor] = (int16_t)wide_q(limit(wl,-59000,59000), 6250);
    if (++cursor == 177) cursor = 0;
    l = (q(limit(l, -60000, 60000), dry) + wide_q(headroom(wl), wet))*3 + frontM + frontS;
    r = (q(limit(r, -60000, 60000), dry) + wide_q(headroom(wr2), wet))*3 + frontM - frontS;
  } else {
    roomAir(&wl, &wr2);
    // Align the direct path to the linear-phase return at the final sum.
    // Keep the 9-sample delay outside both feedback loops.
    l = direct[0][get];
    r = direct[1][get];
    b = direct[2][get];
    l = q(limit(l, -65000, 65000), 32767 - room * (intro ? 205 : 166)) +
        wide_q(headroom(wl), room * (intro ? 339 : 347));
    r = q(limit(r, -65000, 65000), 32767 - room * (intro ? 205 : 166)) +
        wide_q(headroom(wr2), room * (intro ? 339 : 347));
  }
  int mid = (l + r) / 2 + b;
  int side =
      q(limit((l - r) / 2, -39000, 39000), width * (intro ? 551 - limit(playhead - 70, 0, 58) * 3 : 408));
  if (distant) {
    int reduce = distantWidth * 15 / 100 + distantFade + coda/36;
    mid -= q(limit(mid-b,-56000,56000),reduce);
    side += wide_q(side, 18100 + (bloomDepth >> 4) + (shimmerGain >> 3) - distance/9 + earlyWidth + distantFade*2);
    // Let the first repeat move outward while keeping bass and key onsets centred.
    unsigned after = (dp - (tap * 2 / 3)) & 8191;
    int repeat = delay[0][after] + delay[1][after];
    if (fade) {
      unsigned old = (dp - (tapPrev * 2 / 3)) & 8191;
      repeat += wide_q(delay[0][old] + delay[1][old] - repeat, fade);
    }
    int tail = smooth(repeat, &returnLP, 12000);
    side += wide_q(tail, wide_q(width * 335, send) >> 1);
    // Compensate for L/R energy in the cross-delay without panning the bass.
    side -= wide_q(mid-b, width * (75 + (bloomDepth >> 10) - (shimmerGain >> 10)));
    // Diffuse upper air follows the room level, not the sub or the dry lead.
    int brightM = mid - b - smooth(mid - b, &darkM, 7230);
    int brightS = side - smooth(side, &darkS, 6850);
    mid -= wide_q(brightM, 3050 - (distantWidth >> 3));
    side += wide_q(brightS, 12200 - (shimmerGain >> 3));
    side -= wide_q(smooth(side, &bottomS, 2850), 11600 - coda / 6);
    // With only low harmonics in the dry source, the return needs a small
    // band of soft breath. Its envelope follows the summed room, across notes.
    static int airNoise[2][7];
    int dust[2];
    for (int c = 0; c < 2; ++c) {
      int *f = airNoise[c];
      int z = smooth(breeze(), f, 16100);
      for (int j = 1; j < 5; j++) z = smooth(z, f+j, 14300);
      for (int j = 5; j < 7; j++) z -= smooth(z, f+j, 7100);
      dust[c] = z;
    }
    int rustle = (air * (6950 + (haze >> 2) + (bloomDepth >> 2) + (shimmerGain >> 1) + (distance >> 2))) / 100;
    int power = (wl<0?-wl:wl)+(wr2<0?-wr2:wr2);
    detail += (power*512-detail) >> 10;
    int breath = wide_q(detail >> 9, rustle);
    breath = wide_q(breath, room * 490);
    mid += wide_q(dust[0], breath);
    side += wide_q(dust[1], wide_q(breath, width * 450));
    side += wide_q(bassSide, width * 360);
    // The musical compressor and peak protection have separate detectors.
    static int peak, envelope, goal = 32768, compression = 32768 << 8;
    // Give the sustained sub less weight in the compressor sidechain.
    int detector = mid - b / 3;
    int vol = (detector < 0 ? -detector : detector) + (side < 0 ? -side : side);
    if (vol > peak) peak = vol;
    if ((ticks & 31u) == 0) {
      // About 35 ms down and 1.5 s back up. Faster, the gain follows the beating
      // between held notes and roughens them.
      envelope += (peak - envelope) / (peak > envelope ? 24 : 1000);
      int amount = limit(envelope - 14000, 0, 31000);
      goal = 32768 - q(amount, parallel);
      peak = 0;
    }
    compression += ((goal << 8) - compression) >> 5;
    mid = q(limit(mid, -65000, 65000), compression >> 8);
    side = q(limit(side, -65000, 65000), compression >> 8);
  }
  *left = output(mid + side, 0);
  *right = output(mid - side, 1);
  master_pair(left, right);
}

static volatile int transport_request;
void clock_tempo(unsigned bpm100) { tempo24 = bpm100 * 24u / 100u; }
void clock_start(void) { transport_request = CLOCK_START; }
void clock_stop(void) {
  queued = -1;
  transport_request = CLOCK_STOP;
}
static AUDIO SMALL void read_scene(void) {
  const volatile Scene *a = &scene;
  air = *setting(bank.preset, AIR);
  parallel = *setting(bank.preset, COMP) * 32768 / 100;
  intro = running && !bank.preset && playhead < 128;
  tone = a->p[COLOR];
  drift = a->p[DRIFT];
  decay = a->p[TAIL];
  width = a->p[WIDTH];
  room = a->p[SPACE];
  echo = a->p[ECHO];
  cents = a->p[TUNE] * 19;
  trans = a->p[SHIFT];
  tape = a->tape;
  hold = frozen;
  int target = limit((bank.preset < 2 ? 661500 : 496125) / a->bpm, 500, 8191);
  if (tap != target && !fade) {
    tapPrev = tap;
    tap = target;
    fade = 32768;
  }
  for (int t = 0; t < 4; t++) {
    // Distant sums more long notes. 4 dB less at the source keeps it off the limiter.
    gain[t] = (a->mute >> t & 1) ? 0 : a->p[MIX1 + t] * (bank.preset == DISTANT ? 205 : 325);
    // Slow crescendo of the pickup, with space for the first bass attack.
    if (running && !bank.preset && playhead < 128) {
      int ramp = 22 + playhead * 46 / 128 + limit(playhead - 92, 0, 36) * 32 / 36;
      // At the start the upper notes sit well behind the wide pad.
      if (t == FELT)
        ramp = ramp * (56 + limit(playhead - 88, 0, 40) * 44 / 40) / 100;
      if (t == VEIL)
        ramp = ramp * (107 + limit(playhead - 62, 0, 38) * 45 / 38 + limit(playhead - 100, 0, 28) * 6 / 28) /
               100;
      gain[t] = gain[t] * ramp / 100;
    }
    if (queued >= 0 && (bank.preset == DISTANT || queued == DISTANT) &&
        (playhead & 15) == 15 && substep == 5) gain[t] = 0;
    if (!gain[t])
      release(AUTO + t);
  }
}
// Last stage before the DAC, after the USB recording tap. The FM-1's output
// stage distorts near full scale, so everything leaves 6 dB below it. The small
// speaker can't reproduce the sub either, it only rattles: without headphones,
// two one-pole high passes at 55 Hz take most of it out, and 3.5 dB more below
// 220 Hz lets the harmonics carry the bass line.
// The headphone amplifier also breaks up when loud left and right channels swing
// far apart, as a wide reverb does (found by ECHOFIELD, clean up to -17 dBFS).
// So half the difference stays under -18 dBFS and the sum is never touched.
// The one speaker gets mono. The browser has none of these problems.
volatile int headphones;
FM1_AUDIO_CODE void snow_output(int32_t *out) {
#if !defined(FM1_OPEN_WEB) || defined(SNOW_OUTPUT_TEST)
  enum { SIDE = 1056000 };
  static int32_t low[2][3];
  static int cut = 32768, open;
  int goal = headphones ? 0 : 32768, peak = SIDE;
  // Crossfade over about 45 ms when the headphones go in or out.
  cut += limit(goal - cut, -2048, 2048);
  for (unsigned i = 0; i < FM1_BLOCK_WORDS; i++) {
    int32_t *z = low[i & 1], x = out[i] >> 1, y = x;
    for (int j = 0; j < 2; j++) {
      z[j] += y - (z[j] >> 7); // seven more bits, so silence settles on zero
      y -= z[j] >> 7;
    }
    z[2] += y - (z[2] >> 5);
    y += z[2] >> 6;
    out[i] = limit(x + wide_q(y - x, cut), -5900000, 5900000);
    if (i & 1) {
      int side = (out[i - 1] - out[i]) / 2;
      peak = side > peak ? side : -side > peak ? -side : peak;
    }
  }
  // Q23. Down within 32 frames, back up over about 0.2 s.
  goal = limit((SIDE << 8) / (peak >> 7), 0, 32768 - cut) << 8;
  int down = goal < open, step = (goal - open) / (down ? 32 : 64 * (int)FM1_BLOCK_FRAMES);
  for (unsigned i = 0; i < FM1_BLOCK_WORDS; i += 2) {
    int side = (out[i] - out[i + 1]) / 2, mid = out[i + 1] + side;
    open += step;
    if (down && open <= goal)
      open = goal, step = 0;
    side = wide_q(side, open >> 8);
    out[i] = mid + side;
    out[i + 1] = mid - side;
  }
#else
  (void)out;
#endif
}
FM1_AUDIO_CODE void snow_render(int32_t *out) {
  const uint32_t frames = FM1_BLOCK_FRAMES;
  _Static_assert(FM1_BLOCK_FRAMES % 2 == 0, "Stereo interpolator needs an even frame count");
  // Six-point half-sample interpolation suppresses the high-frequency
  // mirror of the lead without adding delay between the channels.
  static int hist[2][6];
  int curL = 0, curR = 0;
  if (!ready) {
    // Volatile stores keep the compiler from calling memset, which lives in
    // Flash. The render loop below writes every word, so it needs no clear.
    volatile int32_t *silence = out;
    for (unsigned j = 0; j < FM1_BLOCK_WORDS; j++)
      silence[j] = 0;
    return;
  }
  static unsigned previousScene;
  if (previousScene != bank.preset) {
    if (previousScene == DISTANT || bank.preset == DISTANT) {
      for (int j = 0; j < POLY; j++) v[j].peak = 0;
      distantWidth = distantFade = distance = shimmerGain = earlyWidth = bloomDepth = coda = haze = 0;
      kick = hiss = snap = 0;
      // The room in Distant is scaled down internally. Fade any pre-existing
      // return across the handoff so the previous tail cannot jump in level.
      roomEntry = meter > 2 ? 23500 : 0;
      // Previous tone filter memories must not be replayed on re-entry.
      darkM = darkS = bottomS = detail = returnLP = 0;
      voiceFramesReady = 0;
    }
    previousScene = bank.preset;
  }
  read_scene();
  static uint32_t resetsSeen;
  uint32_t reset = resets;
  if (reset != resetsSeen) {
    resetsSeen = reset;
    rd = wr;
    for (int j = 0; j < POLY; j++)
      v[j].off = 1;
  }
  while (rd != wr) {
    fence();
    Hit h = queue[rd & 63];
    fence();
    rd++;
    hit(h.id, h.track, h.note, h.vel);
  }
  static unsigned phase;
  unsigned tempo = tempo24;
  int event = transport_request;
  if (event) {
    transport_request = 0;
    transport(event);
    if (event == CLOCK_START) {
      phase = 0;
      transport(CLOCK_TICK);
    }
  }
  int peak = 0;
  for (uint32_t i = 0; i < frames; i++) {
    if (running && phase >= 60u * FM1_SAMPLE_RATE) {
      phase -= 60u * FM1_SAMPLE_RATE;
      transport(CLOCK_TICK);
      tempo = tempo24;
    }
    phase += tempo;
    if (!(i & 1)) {
      process(&curL, &curR);
      for (int c = 0; c < 2; c++) {
        int *h = hist[c];
        for (int j = 0; j < 5; j++)
          h[j] = h[j + 1];
        h[5] = c ? curR : curL;
        out[2 * i + c] = h[2];
        out[2 * i + c + 2] = (3 * (h[0] + h[5]) - 25 * (h[1] + h[4]) + 150 * (h[2] + h[3])) >> 8;
      }
      int mag = curL < 0 ? -curL : curL;
      if (mag > peak)
        peak = mag;
    }
  }
  for (unsigned j = 0; j < FM1_BLOCK_WORDS; j++)
    out[j] *= 256;
  previousScene = bank.preset;
  meter = limit(peak / 128, meter * 97 / 100, 255);
}
