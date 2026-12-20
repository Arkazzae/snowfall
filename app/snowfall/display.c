// SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
// The static landscape comes from tools/landscape.c.
#include "snow.h"

enum { W = 240, H = 148, TOP = 24, SEA = 108, MOON = 165 };
#define INK RGB(7, 15, 31)
#define ICE RGB(132, 244, 238)
#define FOG RGB(140, 173, 201)
#define CORAL RGB(255, 131, 105)
#define DIM RGB(36, 56, 79)
#define GOLD RGB(255, 213, 146)
/* Five columns per glyph, bit 0 at the top. Digits followed by uppercase. */
static const uint8_t font[36][5] = {
    {0x3e, 0x51, 0x49, 0x45, 0x3e}, {0, 0x42, 0x7f, 0x40, 0},       {0x42, 0x61, 0x51, 0x49, 0x46},
    {0x21, 0x41, 0x45, 0x4b, 0x31}, {0x18, 0x14, 0x12, 0x7f, 0x10}, {0x27, 0x45, 0x45, 0x45, 0x39},
    {0x3c, 0x4a, 0x49, 0x49, 0x30}, {0x01, 0x71, 0x09, 0x05, 0x03}, {0x36, 0x49, 0x49, 0x49, 0x36},
    {0x06, 0x49, 0x49, 0x29, 0x1e}, {0x7e, 0x11, 0x11, 0x11, 0x7e}, {0x7f, 0x49, 0x49, 0x49, 0x36},
    {0x3e, 0x41, 0x41, 0x41, 0x22}, {0x7f, 0x41, 0x41, 0x22, 0x1c}, {0x7f, 0x49, 0x49, 0x49, 0x41},
    {0x7f, 0x09, 0x09, 0x09, 0x01}, {0x3e, 0x41, 0x49, 0x49, 0x7a}, {0x7f, 0x08, 0x08, 0x08, 0x7f},
    {0, 0x41, 0x7f, 0x41, 0},       {0x20, 0x40, 0x41, 0x3f, 0x01}, {0x7f, 0x08, 0x14, 0x22, 0x41},
    {0x7f, 0x40, 0x40, 0x40, 0x40}, {0x7f, 0x02, 0x0c, 0x02, 0x7f}, {0x7f, 0x04, 0x08, 0x10, 0x7f},
    {0x3e, 0x41, 0x41, 0x41, 0x3e}, {0x7f, 0x09, 0x09, 0x09, 0x06}, {0x3e, 0x41, 0x51, 0x21, 0x5e},
    {0x7f, 0x09, 0x19, 0x29, 0x46}, {0x46, 0x49, 0x49, 0x49, 0x31}, {0x01, 0x01, 0x7f, 0x01, 0x01},
    {0x3f, 0x40, 0x40, 0x40, 0x3f}, {0x1f, 0x20, 0x40, 0x20, 0x1f}, {0x3f, 0x40, 0x38, 0x40, 0x3f},
    {0x63, 0x14, 0x08, 0x14, 0x63}, {0x07, 0x08, 0x70, 0x08, 0x07}, {0x61, 0x51, 0x49, 0x45, 0x43}};

int sine(uint32_t phase) {
  static const int16_t quarter[257] = {
      0,     201,   402,   603,   804,   1005,  1206,  1407,  1608,  1809,  2009,  2210,  2410,  2611,  2811,
      3012,  3212,  3412,  3612,  3811,  4011,  4210,  4410,  4609,  4808,  5007,  5205,  5404,  5602,  5800,
      5998,  6195,  6393,  6590,  6786,  6983,  7179,  7375,  7571,  7767,  7962,  8157,  8351,  8545,  8739,
      8933,  9126,  9319,  9512,  9704,  9896,  10087, 10278, 10469, 10659, 10849, 11039, 11228, 11417, 11605,
      11793, 11980, 12167, 12353, 12539, 12725, 12910, 13094, 13279, 13462, 13645, 13828, 14010, 14191, 14372,
      14553, 14732, 14912, 15090, 15269, 15446, 15623, 15800, 15976, 16151, 16325, 16499, 16673, 16846, 17018,
      17189, 17360, 17530, 17700, 17869, 18037, 18204, 18371, 18537, 18703, 18868, 19032, 19195, 19357, 19519,
      19680, 19841, 20000, 20159, 20317, 20475, 20631, 20787, 20942, 21096, 21250, 21403, 21554, 21705, 21856,
      22005, 22154, 22301, 22448, 22594, 22739, 22884, 23027, 23170, 23311, 23452, 23592, 23731, 23870, 24007,
      24143, 24279, 24413, 24547, 24680, 24811, 24942, 25072, 25201, 25329, 25456, 25582, 25708, 25832, 25955,
      26077, 26198, 26319, 26438, 26556, 26674, 26790, 26905, 27019, 27133, 27245, 27356, 27466, 27575, 27683,
      27790, 27896, 28001, 28105, 28208, 28310, 28411, 28510, 28609, 28706, 28803, 28898, 28992, 29085, 29177,
      29268, 29358, 29447, 29534, 29621, 29706, 29791, 29874, 29956, 30037, 30117, 30195, 30273, 30349, 30424,
      30498, 30571, 30643, 30714, 30783, 30852, 30919, 30985, 31050, 31113, 31176, 31237, 31297, 31356, 31414,
      31470, 31526, 31580, 31633, 31685, 31736, 31785, 31833, 31880, 31926, 31971, 32014, 32057, 32098, 32137,
      32176, 32213, 32250, 32285, 32318, 32351, 32382, 32412, 32441, 32469, 32495, 32521, 32545, 32567, 32589,
      32609, 32628, 32646, 32663, 32678, 32692, 32705, 32717, 32728, 32737, 32745, 32752, 32757, 32761, 32765,
      32766, 32767};
  unsigned at = phase >> 22;
  int v = quarter[(at & 256) ? 256 - (at & 255) : at & 255];
  return (at & 512) ? -v : v;
}
static uint16_t band[16][W];
static int startY;
static void pixel(int x, int y, uint16_t c) {
  if ((unsigned)x < W && (unsigned)(y - startY) < 16)
    band[y - startY][x] = c;
}
static void rect(int x, int y, int w, int h, uint16_t c) {
  int last = limit(y + h - startY, 0, 16), end = limit(x + w, 0, W);
  for (int j = limit(y - startY, 0, 16); j < last; j++)
    for (int k = limit(x, 0, W); k < end; k++)
      band[j][k] = c;
}
static void line(int x, int y, int ex, int ey, uint16_t c) {
  int dx = ex > x ? ex - x : x - ex, dy = ey > y ? y - ey : ey - y, err = dx + dy;
  while (1) {
    pixel(x, y, c);
    if (x == ex && y == ey)
      break;
    int e = err * 2;
    if (e >= dy) {
      err += dy;
      x += x < ex ? 1 : -1;
    }
    if (e <= dx) {
      err += dx;
      y += y < ey ? 1 : -1;
    }
  }
}
static int text(int x, int y, const char *s, uint16_t c, int unused) {
  (void)unused;
  for (; *s; s++, x += 8) {
    int a = *s;
    if (a >= 'a' && a <= 'z')
      a -= 32;
    if (y >= startY + 16 || y + 15 < startY)
      continue;
    int glyph = a >= 'A' && a <= 'Z' ? a - 'A' + 10 : a >= '0' && a <= '9' ? a - '0' : -1;
    for (int i = 0; i < 5; i++) {
      unsigned col = glyph >= 0           ? font[glyph][i]
                     : a == '-'           ? 8
                     : a == '/'           ? 32u >> i
                     : a == ':' && i == 2 ? 36
                                          : 0;
      for (int j = 0; j < 7; j++)
        if ((col >> j) & 1)
          rect(x + i, y + 1 + 2 * j, 2, 2, c);
    }
  }
  return x;
}
void format_int(char *dst, int v) {
  if (v < 0) {
    *dst++ = '-';
    v = -v;
  }
  if (v >= 10) {
    format_int(dst, v / 10);
    while (*dst)
      dst++;
  }
  *dst++ = '0' + v % 10;
  *dst = 0;
}
#include "landscape.h"

// Build the palette at startup. Ten bits select a colour, six store length - 1.
static uint16_t runs[10145], palette[1024];
static uint16_t offsets[H];
typedef struct {
  uint32_t lo, hi, value;
  const uint8_t *next;
  uint16_t probability[832];
} SceneDecoder;

static unsigned unpack_bit(SceneDecoder *d, unsigned i) {
  unsigned p = d->probability[i];
  uint32_t split = d->lo + ((d->hi - d->lo) >> 12) * p;
  unsigned one = d->value <= split;
  if (one) {
    d->hi = split;
    d->probability[i] += (4096 - p) >> 4;
  } else {
    d->lo = split + 1;
    d->probability[i] -= p >> 4;
  }
  while ((d->lo >> 24) == (d->hi >> 24)) {
    d->lo <<= 8;
    d->hi = (d->hi << 8) | 255u;
    d->value = (d->value << 8) | *d->next++;
  }
  return one;
}

static int color_step(SceneDecoder *d, unsigned ctx) {
  unsigned len = 0;
  while (len < 8 && unpack_bit(d, ctx + len)) len++;
  if (!len) return 0;
  unsigned n = 1;
  while (--len) n = 2*n + unpack_bit(d, ctx + 8 + len);
  return (n & 1u) ? -(int)(n / 2) - 1 : (int)(n / 2);
}

static uint16_t next_color(SceneDecoder *d, int left, int up, int diag, int right) {
  int choices[4] = {left, up, right, diag};
  int context = 8*(left == diag) + 4*(up == diag) + 2*(up == left) + (up == right);
  for (int j = 0; j < 4; ++j) {
    int i = 0;
    while (i < j && choices[i] != choices[j]) i++;
    if (i == j && unpack_bit(d, j*16 + context)) return choices[j];
  }
  // Predict green first, then use its residual in both chroma channels.
  int pixel = 0, green = 0;
  for (unsigned k = 0; k < 3; ++k) {
    int shift = k == 0 ? 5 : k == 1 ? 11 : 0, mask = k ? 31 : 63;
    int a = (left >> shift) & mask, b = (up >> shift) & mask;
    int delta = a > b ? a-b : b-a;
    int pred = a+b-((diag >> shift) & mask);
    if (pred < a && pred < b) pred = a < b ? a : b;
    if (pred > a && pred > b) pred = a > b ? a : b;
    int err = color_step(d, 64 + k*256 + (delta < 7 ? delta : 7)*32);
    if (!k) green = err;
    else err += green >> 1;
    pixel |= (pred + err) << shift;
  }
  return pixel;
}

// Keep each control callback short while the native audio and LCD start.
// The workbench can decode the entire image before its first frame.
static unsigned decodedRows;
static void unpack_runs(void) {
  static SceneDecoder ctx;
  static uint16_t row[W];
  static unsigned n;
  if (!decodedRows) {
    for (unsigned i = 0; i < 832; ++i) ctx.probability[i] = 2048;
    ctx.lo = ctx.value = 0;
    ctx.hi = 0xffffffffu;
    ctx.next = packedRuns;
    for (int i = 0; i < 4; i++) ctx.value = (ctx.value << 8) | *ctx.next++;
    for (int i = 0; i < W; i++) row[i] = 0;
    for (unsigned i = 0; i < 1024; i++) palette[i] = 0;
    n = 0;
  }
  unsigned end = decodedRows + 4;
  while (decodedRows < H && decodedRows < end) {
    unsigned y = decodedRows++;
    int left = 0, diag = 0;
    offsets[y] = n;
    for (int x = 0; x < W; ++x) {
      int up = row[x], right = row[x + 1 < W ? x + 1 : x];
      uint16_t c = next_color(&ctx, left, up, diag, right);
      if (x && c == left && runs[n-1] < (63u << 10)) {
        runs[n-1] += 1024;
      } else {
        unsigned index = (c * 2654435761u) >> 22;
        while (c && (!index || (palette[index] && palette[index] != c))) index = (index + 1) & 1023;
        palette[index] = c;
        runs[n++] = index;
      }
      row[x] = left = c;
      diag = up;
    }
  }
}

static uint16_t tint(uint16_t a, uint16_t b, int k) {
  int t = limit(k, 0, 256);
  int r = ((a >> 11) * (256 - t) + (b >> 11) * t) >> 8;
  int g = (((a >> 5) & 63) * (256 - t) + ((b >> 5) & 63) * t) >> 8;
  int z = ((a & 31) * (256 - t) + (b & 31) * t) >> 8;
  return (uint16_t)((r << 11) | (g << 5) | z);
}
// Reuse the landscape runs. Shift the blue shadows towards violet once per
// run, leaving the highlights alone. No second framebuffer or bitmap.
static uint16_t twilight(uint16_t c) {
  int r = c >> 11, g = (c >> 5) & 63, b = c & 31;
  int blue = b > r ? b - r : 0;
  return (uint16_t)(((r + blue / 2) << 11) | ((g * 3 / 4 + r / 2) << 5 & 0x7e0) | b);
}
static void orbit(uint32_t t) {
  if (startY >= TOP + 70 || startY + 16 <= TOP)
    return;
  // Tilt the orbit. Its far half passes behind the moon.
  for (int i = 0; i < 256; i++) {
    uint32_t angle = (uint32_t)i << 24;
    int x = sine(angle) * 35 / 32768;
    int y = sine(angle + 0x40000000u) * 7 / 32768 - x / 3;
    if (i >= 64 && i < 192 && x * x + y * y <= 254)
      continue;
    pixel(MOON + x, TOP + 35 + y, RGB(171, 130, 195));
    pixel(MOON + x, TOP + 36 + y, RGB(255, 202, 177));
  }
  for (unsigned j = 0; j < 20; j++) {
    int x = 6 + (j * 73u) % 228, y = 5 + (j * 39u) % 47;
    if (y >= crest[x] || (x > MOON - 37 && x < MOON + 37))
      continue;
    int glow = sine(t * 950000u + j * 1865620173u);
    pixel(x, TOP + y, tint(FOG, WHITE, 128 + glow / 256));
    if (glow > 30400) {
      line(x - 1, TOP + y, x + 1, TOP + y, GOLD);
      line(x, TOP + y - 2, x, TOP + y + 2, WHITE);
    }
  }
  int travel = (t % 10500u) / 17u;
  for (int i = 0; i < 25 && travel < 143; i++) {
    int x = 118 - travel + i, y = 3 + (travel - i) / 3;
    if ((unsigned)x < W && y >= 0 && y < crest[x] && (unsigned)(TOP + y - startY) < 16)
      pixel(x, TOP + y, tint(band[TOP + y - startY][x], GOLD, 256 - 10 * i));
  }
}
static void lights(uint32_t t) {
  int distant = bank.preset == DISTANT;
  for (int i = 0; i < 16; i++) {
    int y = startY + i - TOP;
    if ((unsigned)y < H) {
      const uint16_t *run = &runs[offsets[y]];
      for (int x = 0; x < W;) {
        unsigned item = *run++;
        int count = (item >> 10) + 1;
        uint16_t c = palette[item & 1023];
        if (distant)
          c = twilight(c);
        while (count--)
          band[i][x++] = c;
      }
    }
  }
  int strength = meter;
  uint32_t phase = t * 290000u;
  for (int x = 0; !distant && startY < TOP + 39 && x < 144; x++) {
    int y = 19 + sine(phase + x * 24300000u) / 3730 + sine(phase * 2u + x * 46000000u) / 7300;
    int a = (144 - x) * (85 + strength / 3) / 144;
    int h = 6 + ((x * 31 + x * x * 7) % 7) + strength / 20;
    for (int j = -h; j < 5; j++) {
      int py = y + j;
      if (py < 0 || py >= crest[x] || (unsigned)(TOP + py - startY) >= 16)
        continue;
      int k = j < 0 ? a * (h + j) / h : a * (5 - j) / 5;
      pixel(x, TOP + py, tint(band[TOP + py - startY][x], j < 0 ? RGB(85, 240, 202) : ICE, k));
    }
  }
  for (int j = 0; j < 29; j++) {
    int y = SEA + 2 + j, center = MOON + sine(phase * 3u + j * 237000000u) / 7600;
    int half = 1 + ((j * 23 + (int)(t / 180)) % 6) + strength / 32;
    uint16_t c = tint(distant ? RGB(142, 95, 169) : RGB(81, 148, 174), RGB(255, 250, 220),
                      limit(215 - j * 6 + sine(phase * 6u + j * 469000000u) / 450, 0, 255));
    line(center - half, TOP + y, center + half, TOP + y, c);
  }
  // Three planes of parallax. Freeze holds the flakes with the reverb.
  static uint32_t snowTime, prev;
  if (!frozen)
    snowTime += t - prev;
  prev = t;
  if (distant) {
    orbit(snowTime);
    return;
  }
  for (unsigned j = 0; j < 91; j++) {
    unsigned layer = j % 3;
    int x = (int)((j * 307u + j * j * 113u + (snowTime / (105u - layer * 20u))) % 260u) - 10;
    x += sine(snowTime * 451800u + j * 837431117u) / 4000;
    int y = (j * 31u + snowTime / (86u - layer * 30u)) % (H - 2) + 1;
    pixel(x, y + TOP, layer == 0 ? FOG : WHITE);
    if (layer == 2 && j % 2) {
      pixel(x + 1, y + TOP, ICE);
      pixel(x, y + TOP + 1, WHITE);
    }
  }
}
static int num(int x, int y, int n, uint16_t c) {
  char buf[12];
  format_int(buf, n);
  return text(x, y, buf, c, 0);
}
static void flake(int x, int y) {
  line(x, y - 7, x, y + 7, ICE);
  line(x - 6, y - 4, x + 6, y + 4, ICE);
  line(x - 6, y + 4, x + 6, y - 4, ICE);
  for (int s = -1; s < 2; s += 2) {
    line(x - 2, y + 6 * s, x, y + s * 4, ICE);
    line(x + 2, y + 6 * s, x, y + s * 4, ICE);
    line(x + 6 * s, y - 1, x + 6 * s, y + 1, ICE);
  }
}
void displayInit(void) {
  decodedRows = 0;
#ifdef FM1_OPEN_WEB
  while (decodedRows < H) unpack_runs();
#endif
  fm1_control_request();
}
static void quick_panel(int fx) {
  text(9, 176, fx ? "FX" : "MIX", ICE, 0);
  text(65, 176, fx ? "ROOM" : "MUTE 1-4", FOG, 0);
  if (frozen)
    text(180, 176, "FREEZE", GOLD, 0);
  for (int k = 0; k < 4; k++) {
    int x = 9 + k * 56, p = knob_index(k);
    int value = *setting(bank.preset, p);
    int muted = !fx && (scene.mute & (1 << k));
    text(x, 196, knob_label(p), muted ? CORAL : WHITE, 0);
    if (muted)
      text(x, 214, "MUTE", CORAL, 0);
    else
      num(x, 214, value, ICE);
    rect(x, 232, 44, 2, DIM);
    rect(x, 232, (value * 44 + 50) / 100, 2, muted ? CORAL : ICE);
  }
}
static void compose(uint32_t now) {
  int head = playhead, b = grid ? bar : head / 16;
  volatile Scene *a = &scene;
  rect(0, 0, W, TOP, INK);
  flake(15, 12);
  text(30, 4, names[bank.preset], WHITE, 0);
  if (running)
    for (int j = 0; j < 8; j++)
      rect(140 + j, 7 + j * 5 / 8, 1, 11 - j * 10 / 8, ICE);
  else
    rect(140, 8, 8, 8, FOG);
  num(a->bpm < 100 ? 165 : 157, 4, a->bpm, ICE);
  text(188, 4, "BPM", FOG, 0);
  for (int j = 0; j < 4; j++)
    rect(217 + j * 4, 16 - 3 * j, 3, 3 + 3 * j, meter > j * 42 ? ICE : DIM);
  lights(now);
  int next = queued;
  if (next >= 0) {
    rect(99, TOP + 5, 135, 21, INK);
    text(106, TOP + 7, "NEXT", GOLD, 0);
    text(148, TOP + 7, names[next], WHITE, 0);
    rect(99, TOP + 25, (head % 16 + 1) * 135 / 16, 2, GOLD);
  }
  if (frozen || rec || grid) {
    rect(6, TOP + 5, 57, 18, INK);
    text(11, TOP + 6, rec ? "REC" : grid ? "STEPS" : "FREEZE", rec ? CORAL : ICE, 0);
  }
  rect(0, 172, 240, 68, INK);
  if (button_held(BTN_FX) || button_held(BTN_SEL)) {
    quick_panel(button_held(BTN_FX));
    return;
  }
  int mute = (a->mute >> track) & 1;
  num(10, 176, track + 1, ICE);
  text(26, 176, track_label(track), mute ? FOG : WHITE, 0);
  if (mute)
    text(68, 176, "MUTE", CORAL, 0);
  else if (a->arp)
    text(68, 176, bank.preset == DISTANT ? "LOOP" : "ARP", GOLD, 0);
  text(153, 176, "Bar", FOG, 0);
  num(b >= 9 ? 185 : 193, 176, b + 1, WHITE);
  num(text(201, 176, "/", FOG, 0), 176, steps() / 16, FOG);
  for (int j = 0; j < 16; j++) {
    int on = !!*cell(a, track, b * 16 + j), active = running && b * 16 + j == head;
    int x = 9 + 14 * j;
    rect(x, 196, 11, 8, active ? GOLD : on ? (mute ? FOG : ICE) : j % 4 == 0 ? RGB(60, 83, 104) : DIM);
    if (active)
      rect(x, 207, 11, 2, rec ? CORAL : WHITE);
  }
  for (int k = 0; k < 4; k++) {
    int x = 9 + 56 * k, ix = page * 4 + k;
    text(x, 214, knob_label(ix), FOG, 0);
    int val = a->p[ix];
    if (ix == TUNE)
      val += 50;
    if (ix == SHIFT)
      val = (val + 12) * 100 / 24;
    rect(x, 232, 44, 2, DIM);
    rect(x, 232, (val * 44 + 50) / 100, 2, ICE);
  }
  if (notice && (int32_t)(noticeEnd - now) > 0) {
    rect(30, TOP + H - 29, 180, 25, INK);
    int end = text(38, TOP + H - 25, notice, WHITE, 0);
    if (noticeValue != -999)
      num(end + 12, TOP + H - 25, noticeValue, ICE);
  } else
    notice = 0;
}

void draw(uint32_t now) {
  if (decodedRows < H) {
    unpack_runs();
    fm1_control_request();
    return;
  }
  static int next = 240;
  static uint32_t last;
  if (next == 240) {
    unsigned interval = button_held(BTN_FX) || button_held(BTN_SEL) ? 40u : 87u;
    if (now && now - last < interval && panel_now.buttons == panel_before.buttons)
      return;
    next = 0;
    last = now;
  }
  while (next < 240) {
    if (fm1_screen_pending() > 0) {
      fm1_control_request();
      return;
    }
    startY = next;
    compose(last);
    if (fm1_screen_submit(0, next, W, 16, &band[0][0], W * 16) != 0)
      return;
    next += 16;
  }
}
