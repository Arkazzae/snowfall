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
static AUDIO inline int clip(int v) { return limit(v, -32767, 32767); }
static int16_t table[5][2048];
static AUDIO inline int wave(int t, uint32_t ph) { return table[t][ph >> 21]; }
static uint32_t ticks, flutter, wow;
// wow only moves in control(), once every 32 samples. Its lookups are cached
// there instead of repeated in every sample.
static int wowSine, shimmerL, shimmerR, fdnWave[4];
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
void engineInit(void) {
  for (unsigned i = 0; i < 2048; i++) {
    uint32_t p = i << 21;
    int a = sine(p), b = sine(2 * p), c = sine(3 * p), d = sine(4 * p), e = sine(5 * p);
    table[0][i] = a;
    // Odd partials of the struck keys, pre-emphasized before the output filter.
    table[4][i] = (b * 24 - c * 65 + d * 17 + e * 54 - sine(7 * p) * 26 + sine(9 * p) * 16) / 184;
    table[1][i] = (a * 100 + b * 24 + c * 7 - d * 3) / 125;
    // A soft missing fundamental: the strongest partials are harmonics two and three.
    table[2][i] = clip((a * 24 + b * 119 - c * 110 - d * 62 + e * 53 + sine(6 * p) * 24 - sine(7 * p) * 13 +
                        sine(8 * p) * 6 + sine(9 * p) * 4 - sine(10 * p) * 3) /
                       273);
    table[3][i] = (a * 100 + b * 50 + c * 30 + d * 22 + e * 13 + sine(6 * p) * 7) / 165;
  }
}
typedef struct {
  uint32_t ph, ph2, inc, delta, age, strike, rim;
  int env, peak, pan, off, id, kind, pitch, remaining, accent;
} Voice;
enum { POLY = 16, AUTO = 200 };
static Voice v[POLY];
static int kick, hiss, snap, noise1, noise2;
static uint32_t thump;
static AUDIO void release(int id) {
  for (int j = 0; j < POLY; j++)
    if (v[j].id == id)
      v[j].off = 1;
}
static AUDIO void add(int id, int kind, int note, int vel, int pan) {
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
  a->age = a->env = a->off = a->remaining = 0;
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
  a->strike = a->rim = 0;
  a->ph = kind == VEIL ? random32() : 0;
  a->ph2 = kind == SUB ? 19000000u : kind == FELT ? (random32() >> 3) : random32();
  a->inc = hz(note);
  a->delta = a->inc;
  if (id == AUTO && bank.preset < 2) {
    int row = playhead / 16 + (bank.preset ? 8 : 0);
    if (row < 48)
      a->remaining = gate[row][(playhead & 15) / 2] * 3;
  }
}
static AUDIO int interval(int note, int index) {
  static const int maj[] FM1_AUDIO_DATA = {0, 7, 11, 16}, min[] FM1_AUDIO_DATA = {0, 7, 10, 15},
                         dom[] FM1_AUDIO_DATA = {0, 7, 10, 16};
  int pc = note % 12;
  if (pc == 0)
    return dom[index];
  return (pc == 2 || pc == 7 || pc == 9 || pc == 4) ? min[index] : maj[index];
}
static AUDIO void hit(int source, int tr, int note, int vel) {
  if (!vel) {
    release(source);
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

static AUDIO void tick(void) {
  // Commit before reading step zero. Keep the clock phase and wet tails alive.
  int next = queued;
  if ((playhead & 15) == 15 && next >= 0) {
    for (int t = 0; t < 3; t++)
      release(AUTO + t);
    playhead = 0;
    bank.preset = next;
    queued = -1;
    tempo24 = scene.bpm * 24u;
    frozen = 0;
    read_scene();
  } else
    playhead = (playhead + 1) % steps();
  volatile Scene *a = &scene;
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
static AUDIO void transport(int event) {
  switch (event) {
  case CLOCK_START:
    playhead = bank.preset == 1 ? 123 : steps() - 1;
    substep = 5;
    running = 1;
    break;
  case CLOCK_STOP:
    // A scene queued while the stop was pending must not launch on next play.
    queued = -1;
    running = 0;
    playhead = substep = sounding = 0;
    for (int t = 0; t < 3; t++)
      release(AUTO + t);
    break;
  case CLOCK_TICK:
    for (int j = 0; j < POLY; j++)
      if (v[j].remaining && !--v[j].remaining)
        v[j].off = 1;
    if (running && ++substep == 6) {
      substep = 0;
      tick();
    }
    break;
  }
}
static AUDIO void control(void) {
  wow += 3800000u;
  flutter += 30900000u;
  wowSine = wave(0, wow);
  shimmerL = wave(0, wow * 2u + 1200000000u);
  shimmerR = wave(0, wow * 3u);
  for (unsigned j = 1; j < 8; j += 2)
    fdnWave[j / 2] = wave(0, wow * (j + 1) + j * 734799312u);
  int bend = tape ? q(wowSine + wave(0, flutter) / 5, drift * 5) : 0;
  for (int t = 0; t < 4; t++)
    level[t] += (gain[t] - level[t]) / 3;
  for (int j = 0; j < POLY; j++) {
    Voice *a = &v[j];
    if (!a->peak)
      continue;
    int k = a->kind;
    int attack = k == FELT ? (intro ? 10 : a->accent ? 4 : 11) : k == SUB ? 7 : 96;
    int age = a->age++;
    int detune = (k == SUB ? 0 : drift * 3);
    a->inc = hz(a->pitch);
    int wobble = wave(0, wow * 3u + j * 957734821u) * drift / 14100;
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
      a->env -= a->env / (k == SUB ? 6 : 95 + decay * 2) + 1;
    } else if (age <= attack) {
      a->env += (a->peak - a->env) / (attack + 1 - age);
    }
    if (a->env < 1 || (k == VEIL && a->id == AUTO + VEIL && a->pitch == 72 && chord == 50 && age >= 1410))
      a->peak = 0;
  }
}
static AUDIO void voices(int *left, int *right, int *bass) {
  int l = 0, r = 0, b = 0, ping = 0;

  for (int j = 0; j < POLY; j++) {
    Voice *a = &v[j];
    if (!a->peak)
      continue;
    uint32_t p = a->ph += a->delta;
    uint32_t p2 = a->ph2 += a->delta + (a->inc >> 15) * (a->kind == SUB ? 0 : drift * 3);
    int s, k = a->kind;
    if (k == SUB) {
      // Bass has a short crossfade between notes and its own mono bus.
      // No sends to the modulated early reflections, delay or reverb.
      int z = q(q(wave(2, p), a->env), level[k]);
      if (a->pitch == 26) {
        z = z * 94 / 100;
        z -= q(q(wave(0, p * 7u), a->env), level[k]) / 14;
      }
      b += z * 98 / 100 + q(z, limit(132 - (int)a->age, 0, 132) * 171);
      continue;
    }
    if (k == FELT) {
      int transient = limit(247 - (int)a->age, 0, 247) * 4 / 5;
      // Separate stable attack from the drifting pair in the tail.
      uint32_t first = a->strike += a->inc - (a->inc >> 13);
      int chime = wave(4, first);
      // Two lightly stretched, independently decaying partials make the bell.
      // The short upper mode dies before the round, sustained second partial.
      uint32_t rim = a->rim += a->inc * 2u + (a->inc >> 7);
      int excite = limit(104 - (int)a->age, 0, 104);
      int bell = q(wave(0, rim), 120 + transient * (a->pitch == 76 ? 4
                                                    : a->accent    ? 15
                                                                   : 7)) +
                 q(wave(0, rim * 2u), excite * (a->accent ? 23 : 11));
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
      s = (wave(0, p) * 4 + wave(0, p2) * 3 + wave(0, first) * 3) / 10 + q(chime, bite) + bell;
      if (a->pitch >= 76) {
        if (a->pitch == 76 && (a->accent || (chord == 50 && playhead % 32 < 16)))
          s += q(wave(0, first * 2), 340 + transient * (a->accent ? 8 : 13));
        if (a->pitch == 76)
          s = s * (a->accent ? 123 : 143) / 100;
      }
      if (a->pitch == 65 && a->id == AUTO)
        s = s * (chord == 50 && playhead % 16 < 5 ? 87 : 69) / 100;
      if (a->pitch == 67 && a->id == AUTO)
        s = s * 3 / 5;
      if (intro && a->pitch > 76)
        s = s * (playhead <= 89 ? 89 : 61) / 100;
      // Keep the hammer centre in focus while the fundamental goes into the tank.
      int hammer = wave(0, first * 3u);
      if (a->pitch < 68)
        hammer = -wave(0, first * 5u);
      int bright = a->pitch > 76    ? 1060
                   : a->accent      ? 2710
                   : a->pitch == 76 ? 1630
                   : a->pitch == 69 ? 890
                   : a->pitch == 72 ? 1040
                                    : 625;
      ping -= q(q(q(hammer, a->env), level[k]), q(bright, transient * 150));
    } else {
      s = (wave(1, p) + mix(wave(0, p2), wave(3, p2), tone * 280)) / 2;
      if (a->pitch == 72 && !intro) {
        s = (wave(0, p) + wave(0, p2)) * (chord == 55 ? 41 : 78) / 100 +
            (wave(0, p * 3u) + wave(0, p2 * 3u)) / (chord == 55 ? 10 : 8);
        // Release the top C of D minor before the answering high E.
        if (chord == 50 && a->id == AUTO + VEIL)
          s = s * limit(1410 - (int)a->age, 0, 550) / 550;
      }
      if (a->pitch == 60)
        s = s * (intro ? 173 : chord == 50 ? 206 : chord == 53 ? 54 : 124) / 100;
      if (a->pitch == 64)
        s = s * (intro ? 161 : 123) / 100;
      if (a->pitch == 67)
        s = s * 3 / 5;
      if (a->pitch == 62 || a->pitch == 65)
        s = s * (intro ? 83 : chord == 55 ? 33 : 68) / 100;
    }
    int z = q(q(s, a->env), level[k]);
    int side = q(z, a->pan);
    side += q(q(wave(0, p) - wave(0, p2), a->env), level[k]) / 4;
    if (k == FELT) {
      // Only the upper partials spread to the sides of each strike.
      int edge = wave(4, p) - wave(4, p2);
      side += q(q(q(edge, 1720 + tone * 43), a->env), level[k]);
      // Let the bell open up after the initial strike. The two slightly
      // detuned partials also feed the room, leaving the hammer in the centre.
      if (a->pitch == 76 || a->pitch == 72) {
        int ring = wave(0, p * 3u) - wave(0, p2 * 3u);
        int swell = limit((int)a->age - 15, 0, 76);
        int send = swell * (a->pitch == 76 ? 41 : 31);
        side += q(q(q(ring, send), a->env), level[k]);
      }
    }
    l += z + side;
    r += z - side;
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
    l += q(wave(0, bloomL), bloom);
    r += q(wave(0, bloomR), bloom);
  }
  if (kick || snap || hiss) {
    int n = (int)(random32() >> 16) - 32768;
    noise1 += (n - noise1) / 2;
    noise2 += (noise1 - noise2) / 5;
    thump += 9000000u + kick * 1200u;
    int drum = q(wave(0, thump), kick) + q(noise1 - noise2, snap) + q(n - noise1, hiss);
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
    int target = running && (bank.preset || playhead < 44 * 16) ? level[VEIL] * air / 50 : 0;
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
      l += q(q(wave(0, ph), mist[0][k]), vol);
      r += q(q(wave(0, ph + 1073741824u), mist[1][k]), vol);
      // Softly voiced upper modes follow the same slow movement as the pad.
      int partial = wave(0, ph * (k == 3 ? 3u : 4u));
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
  *bass = b + ping;
}

// Eight prime-length delays, an orthogonal scattering matrix, and a
// separate tempo-synced cross delay. No allocation or floating point in ISR.
static int16_t tank[11892], delay[2][8192];
static const unsigned start[8] FM1_AUDIO_DATA = {0, 953, 2070, 3319, 4692, 6203, 7902, 9781};
static const int length[8] FM1_AUDIO_DATA = {953, 1117, 1249, 1373, 1511, 1699, 1879, 2111};
static int pos[8], damp[8], dp, dl, dr, tap, tapPrev, fade;
static int lp[2][3], dc[2];
// Modulated early reflections, with fractional reads for continuous pitch.
static int16_t early[2][1024];
static int ep;
static AUDIO int shimmer(int ch, int x, int lfo) {
  early[ch][ep] = clip(x);
  int posQ8 = (ch ? 558 : 417) * 256 + q(lfo, drift * 92);
  int index = (ep - (posQ8 >> 8)) & 1023;
  return mix(early[ch][index], early[ch][(index - 1) & 1023], (posQ8 & 255) * 128);
}
static AUDIO int smooth(int x, int *state, int c) {
  int delta = limit(x - *state, -65000, 65000);
  *state += q(delta, c);
  return *state;
}
static AUDIO int output(int input, int ch) {
  int f = (intro ? 7230 : 8530) + tone * 147;
  int z = smooth(input * 4 / 5, &lp[ch][0], f);
  z = smooth(z, &lp[ch][1], f);
  z = smooth(z, &lp[ch][2], f + 2400);
  // DC blocker and a symmetric soft knee with headroom for live chords.
  int ac = z - (dc[ch] >> 6);
  dc[ch] += ac;
  int x = ac < 0 ? -ac : ac;
  if (x > 25100) {
    int a = x - 25100;
    x = 25100 + 7300 * a / (7300 + a);
  }
  return ac < 0 ? -x : x;
}
// Decorrelate the wet signal before scattering. Leave the direct notes intact.
static int16_t diffuser[2][2][512];
static int writeHead;
static AUDIO int spread(int ch, int z) {
  static int low[2];
  z -= smooth(z, &low[ch], 840);
  for (int j = 0; j < 2; j++) {
    int t = j ? (ch ? 419 : 337) : (ch ? 163 : 113);
    int d = diffuser[ch][j][(writeHead - t) & 511];
    int a = d - q(clip(z), 19800);
    diffuser[ch][j][writeHead] = clip(z + q(a, 19800));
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
  static int16_t history[2][32];
  static int peak, envelope, gainHP = 32768, targetHP = 32768;
  unsigned head = ticks & 31u;
  int *channel[2] = {left, right};
  gainHP += (targetHP - gainHP) / 32;
  for (int c = 0; c < 2; c++) {
    int16_t *h = history[c];
    h[head] = clip(*channel[c]);
    int full = h[(head - 9) & 31u];
    int band = full * tapHP[9];
    for (unsigned j = 0; j < 9; j++)
      band += (h[(head - j) & 31u] + h[(head + j - 18) & 31u]) * tapHP[j];
    band >>= 14;
    int magnitude = band < 0 ? -band : band;
    if (magnitude > peak)
      peak = magnitude;
    *channel[c] = full + q(q(band, gainHP), parallel);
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
  voices(&l, &r, &b);
  int u = shimmer(0, l, shimmerL);
  int w = shimmer(1, r, shimmerR);
  ep = (ep + 1) & 1023;
  l = (l * 3) / 4 + q(w, drift * 196);
  r = (r * 3) / 4 + q(u, drift * 196);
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
    delay[0][dp] = clip((lastL + l) / 2 + q(dr, echo * 292));
    delay[1][dp] = clip((lastR + r) / 2 + q(dl, echo * 292));
    dp = (dp + 1) & 8191;
  }
  l += q(dr, echo * 254);
  r += q(dl, echo * 254);
  int sl = spread(0, l), sr = spread(1, r);
  writeHead = (writeHead + 1) & 511;
  int d[8];
  // Modulate alternate FDN lines by a few samples to diffuse pitched reflections.
  for (int j = 0; j < 8; j++) {
    int read = tank[start[j] + pos[j]];
    if ((j & 1) && !hold && drift) {
      int frac = (fdnWave[j / 2] + 32768) * drift / 1600;
      int ix = pos[j] + (frac >> 8);
      if (ix >= length[j])
        ix -= length[j];
      int next = ix + 1 == length[j] ? 0 : ix + 1;
      read = mix(tank[start[j] + ix], tank[start[j] + next], (frac & 255) << 7);
    }
    d[j] = smooth(read, &damp[j], hold ? 31300 : (intro ? 15000 : 13400) + tone * 86);
  }
  int wl = (d[0] - d[2] + d[4] - d[6]) / 2, wr2 = (d[1] - d[3] + d[5] - d[7]) / 2;
  for (int h = 1; h <= 4; h *= 2)
    for (int j = 0; j < 8; j += 2 * h)
      for (int i = j; i < j + h; i++) {
        int x = d[i], y = d[i + h];
        d[i] = x + y;
        d[i + h] = x - y;
      }
  int feedback = hold ? 11576 : 10030 + room * 14;
  for (int j = 0; j < 8; j++) {
    int in = hold ? 0 : (j & 1 ? sr : sl) / 2;
    int z = ((d[j] / 2 * feedback) >> 14) + (j == 1 || j == 2 || j == 4 || j == 7 ? -in : in);
    tank[start[j] + pos[j]] = clip(z);
    if (++pos[j] == length[j])
      pos[j] = 0;
  }
  roomAir(&wl, &wr2);
  // Align the direct path to the linear-phase return at the final sum.
  // Keep the 9-sample delay outside both feedback loops.
  static int direct[3][16];
  unsigned put = ticks & 15u, get = (ticks - 9u) & 15u;
  direct[0][put] = l;
  direct[1][put] = r;
  direct[2][put] = b;
  l = direct[0][get];
  r = direct[1][get];
  b = direct[2][get];
  l = q(limit(l, -65000, 65000), 32767 - room * (intro ? 205 : 166)) +
      q(clip(wl), room * (intro ? 339 : 347));
  r = q(limit(r, -65000, 65000), 32767 - room * (intro ? 205 : 166)) +
      q(clip(wr2), room * (intro ? 339 : 347));
  int mid = (l + r) / 2 + b;
  int side =
      q(limit((l - r) / 2, -39000, 39000), width * (intro ? 551 - limit(playhead - 70, 0, 58) * 3 : 408));
  *left = output(mid + side, 0);
  *right = output(mid - side, 1);
}

static volatile int transport_request;
void clock_tempo(unsigned bpm100) { tempo24 = bpm100 * 24u / 100u; }
void clock_start(void) { transport_request = CLOCK_START; }
void clock_stop(void) {
  queued = -1;
  transport_request = CLOCK_STOP;
}
static AUDIO void read_scene(void) {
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
    gain[t] = (a->mute >> t & 1) ? 0 : a->p[MIX1 + t] * 325;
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
    if (!gain[t])
      release(AUTO + t);
  }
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
  meter = limit(peak / 128, meter * 97 / 100, 255);
}
