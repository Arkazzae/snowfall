/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
// Compile on the host. The default output is app/snowfall/landscape.h.
#include <stdint.h>
#include <string.h>
#define RGB(r, g, b) ((uint16_t)(((r) >> 3) << 11 | ((g) >> 2) << 5 | ((b) >> 3)))
#define WHITE 0xffff
static int limit(int a, int lo, int hi) { return a < lo ? lo : a > hi ? hi : a; }
#include <stdio.h>
enum { W = 240, H = 148, TOP = 24, SEA = 108, MOON = 165 };
#define INK RGB(7, 15, 31)
#define ICE RGB(132, 244, 238)
#define FOG RGB(140, 173, 201)
#define CORAL RGB(255, 131, 105)
#define DIM RGB(36, 56, 79)
#define GOLD RGB(255, 213, 146)
static uint16_t land[H][W];
static int crest[W];
static uint32_t seed = 3323u;
static int dice(int n) {
  seed = seed * 1664525u + 1013904223u;
  return (int)((seed >> 12) % (unsigned)n);
}
static int magnitude(int x) { return x < 0 ? -x : x; }
static uint16_t tint(uint16_t a, uint16_t b, int k) {
  int t = limit(k, 0, 256);
  int r = ((a >> 11) * (256 - t) + (b >> 11) * t) >> 8;
  int g = (((a >> 5) & 63) * (256 - t) + ((b >> 5) & 63) * t) >> 8;
  int z = ((a & 31) * (256 - t) + (b & 31) * t) >> 8;
  return (uint16_t)((r << 11) | (g << 5) | z);
}
static void dot(int x, int y, uint16_t c) {
  if ((unsigned)x < W && (unsigned)y < H)
    land[y][x] = c;
}
static void pine(int x, int y, int h, uint16_t c, int snowy) {
  for (int i = 0; i < h; i++) {
    int w = (i * 4 / 5 + (i % 6) * h / 44) / 5;
    w = limit(w, 0, (h - i) * 3);
    int l = dice(3), r = dice(3);
    dot(x, y - h + i, c);
    for (int u = -w; u <= w; u++) {
      int j = magnitude(u);
      if (j > w - (u < 0 ? l : r) && j > 0)
        continue;
      int top = y - h + i + j / 2;
      dot(x + u, top, c);
      if (snowy && j >= w - 2 && i % 5 < 2 && dice(4))
        dot(x + u, top - 1, RGB(81, 137, 162));
    }
  }
}
static void ridge(const int *shape, int n, uint16_t shade, uint16_t lit, uint16_t snow, int layer) {
  for (int i = 1; i < n; i++) {
    int x0 = shape[(i - 1) * 2], x1 = shape[i * 2], a = shape[i * 2 - 1], b = shape[i * 2 + 1];
    int wobble = 0;
    for (int x = x0; x < x1; x++) {
      wobble = limit(wobble + dice(3) - 1, -2, 2);
      int y = a + (b - a) * (x - x0) / (x1 - x0) + wobble;
      if (!layer || y < crest[x])
        crest[x] = y;
      int bright = b > a;
      int flank = dice(5);
      for (int yy = y; yy <= SEA; yy++) {
        int d = yy - y, fracture = ((x + yy / 2) % 17) * 3 / 7;
        uint16_t c = bright ? lit : shade;
        if (layer < 2 && d + fracture < (bright ? 13 : 6) + flank - (y - 40) / 3)
          c = snow;
        if (layer < 2 && !bright && d < 15 && (x + yy / 2) % 9 == 0)
          c = lit;
        dot(x, yy, tint(c, RGB(53, 96, 132), d * (layer == 1 ? 3 : 1)));
      }
    }
  }
}
static void cabin(int x, int y) {
  uint16_t wood = RGB(32, 38, 53), roof = RGB(191, 224, 234);
  for (int dy = 0; dy < 10; dy++)
    for (int dx = 0; dx < 18; dx++)
      dot(x + dx, y - dy, wood);
  for (int dx = -2; dx < 20; dx++) {
    int py = y - 8 - limit(6 - magnitude(dx - 5), 0, 6);
    if (dx > 5)
      py = y - 14 + limit(dx - 13, 0, 6);
    for (int j = py; j <= y - 8; j++)
      dot(x + dx, j, RGB(25, 49, 71));
    dot(x + dx, py, roof);
    dot(x + dx, py - 1, WHITE);
  }
  for (int j = 0; j < 5; j++)
    for (int k = 0; k < 15; k++) {
      if (k < 3 || (k > 6 && k < 10) || k >= 12)
        dot(x + 2 + k, y - 2 - j, j == 2 ? RGB(249, 149, 92) : GOLD);
    }
  for (int j = 0; j < 5; j++)
    dot(x + 11, y - 15 - j, INK);
  for (int j = -4; j < 24; j++)
    dot(x + j, y + 1, RGB(136, 181, 201));
}
static void backdrop(void) {
  for (int y = 0; y <= SEA; y++) {
    uint16_t sky = tint(RGB(9, 21, 48), RGB(68, 164, 203), y * 3);
    if (y > 54)
      sky = tint(sky, RGB(247, 188, 171), (y - 54) * 6);
    for (int x = 0; x < W; x++) {
      int dx = x - MOON, dy = y - 35, r = dx * dx + dy * dy;
      uint16_t c = tint(sky, RGB(190, 239, 254), 62000 / (r + 240));
      if (r <= 254)
        c = RGB(255, 249, 217);
      if (r < 229 && ((dx + 5) * (dx + 5) + (dy - 6) * (dy - 6) < 13 || (dx - 9) * (dx - 9) + dy * dy < 8))
        c = RGB(252, 237, 203);
      dot(x, y, c);
    }
  }
  for (int j = 0; j < 112; j++) {
    int x = dice(W), y = dice(73);
    if (magnitude(x - MOON) < 19 && magnitude(y - 35) < 18)
      continue;
    dot(x, y, tint(land[y][x], WHITE, 95 + dice(161)));
    if (j % 19 == 0) {
      dot(x + 1, y, FOG);
      dot(x - 1, y, FOG);
      dot(x, y - 1, FOG);
      dot(x, y + 1, FOG);
    }
  }
  static const int far[] = {0, 75, 27, 60, 48, 70, 102, 46, 137, 72, 151, 64, 184, 80, 209, 59, 240, 76};
  static const int near[] = {0,  72,  17, 60,  23, 64,  54, 34,  63, 45,  68, 42,  99, 70,  118,
                             61, 137, 78, 143, 76, 164, 91, 188, 74, 196, 76, 222, 48, 240, 65};
  static const int bluff[] = {0, 72, 38, 84, 66, 91, 91, 88, 139, 102, 160, 103, 198, 92, 213, 93, 240, 75};
  ridge(far, 9, RGB(74, 114, 156), RGB(106, 160, 185), RGB(175, 208, 218), 0);
  ridge(near, 17, RGB(26, 51, 95), RGB(58, 110, 147), RGB(191, 230, 240), 1);
  ridge(bluff, 9, RGB(18, 42, 70), RGB(26, 59, 85), 0, 2);
  for (int x = 0; x < W; x += 2) {
    int h = magnitude(x - 142) / 7;
    pine(x, SEA, 3 + h + dice(9), RGB(12, 33, 55), 0);
  }
  for (int j = 0; j < 44; j++) {
    int x = dice(W);
    if (x < 115 || x > 186)
      pine(x, SEA, 8 + dice(21), RGB(8, 24, 44), 0);
  }
  for (int x = 0; x < W; x++) {
    int k = limit(5 - magnitude(x - 78) / 10, 0, 5);
    for (int y = 0; y < k; y++)
      dot(x, SEA - y, RGB(140, 187, 209));
  }
  cabin(73, SEA - 4);
  for (int y = SEA + 1; y < H; y++)
    for (int x = 0; x < W; x++) {
      int d = y - SEA;
      uint16_t c = land[SEA - d * 2][limit(x + dice(5) - 2, 0, W - 1)];
      c = tint(c, RGB(17, 48, 79), 150 + d);
      c = tint(c, RGB(94, 187, 212), limit(94 - magnitude(x - MOON), 0, 90));
      if (x > 70 && x < 94 && dice(5) == 0)
        c = tint(c, GOLD, dice(160));
      dot(x, y, c);
    }
  for (int j = 0; j < 135; j++) {
    int x = dice(W), y = SEA + 1 + dice(H - SEA - 1), len = 1 + dice(14);
    uint16_t c = tint(land[y][x], RGB(148, 205, 225), 20 + dice(87));
    for (int k = 0; k < len; k++)
      dot(x + k, y, c);
  }
  for (int x = 0; x < W; x++) {
    int base = H - limit((magnitude(x - 121) - 54) / 2, 0, 38);
    for (int y = base; y < H; y++)
      dot(x, y, INK);
  }
  for (int j = 0; j < 20; j++) {
    int x = dice(49);
    pine(x, 132 + dice(14), 15 + dice(43), INK, 0);
    pine(239 - x, 132 + dice(14), 15 + dice(39), INK, 0);
  }
  pine(14, 145, 98, INK, 1);
  pine(36, 149, 66, INK, 1);
  pine(225, 145, 89, INK, 1);
  pine(206, 151, 52, INK, 1);
}

// The range decoder on the FM-1 needs just the previous scanline.
static uint32_t lo, hi = UINT32_MAX;
static unsigned probability[832], bytes;

static void emit(unsigned byte) {
  if (bytes % 24 == 0)
    printf("\n  ");
  printf("%u,", byte);
  bytes++;
}

static void bit(unsigned i, int one) {
  unsigned p = probability[i];
  uint32_t split = lo + ((hi - lo) >> 12) * p;
  if (one) {
    hi = split;
    probability[i] += (4096 - p) >> 4;
  } else {
    lo = split + 1;
    probability[i] -= p >> 4;
  }
  while (lo >> 24 == hi >> 24) {
    emit(lo >> 24);
    lo <<= 8;
    hi = (hi << 8) | 255u;
  }
}

static void encode(uint16_t pixel, int left, int up, int diag, int right) {
  int choices[4] = {left, up, right, diag};
  int context = 8 * (left == diag) + 4 * (up == diag) + 2 * (up == left) + (up == right);
  for (int j = 0; j < 4; j++) {
    int i = 0;
    while (i < j && choices[i] != choices[j]) i++;
    if (i == j) bit(j * 16 + context, pixel == choices[j]);
    if (pixel == choices[j]) return;
  }
  int green = 0;
  for (int k = 0; k < 3; k++) {
    int shift = k == 0 ? 5 : k == 1 ? 11 : 0, mask = k ? 31 : 63;
    int a = (left >> shift) & mask, b = (up >> shift) & mask;
    int pred = limit(a + b - ((diag >> shift) & mask), a < b ? a : b, a < b ? b : a);
    int err = ((pixel >> shift) & mask) - pred;
    if (k == 0) green = err;
    else err -= green >> 1;
    unsigned n = err < 0 ? -2 * err - 1 : 2 * err;
    unsigned ctx = 64 + k * 256 + limit(magnitude(a - b), 0, 7) * 32;
    int len = 0;
    while (n >> len) bit(ctx + len++, 1);
    if (len < 8) bit(ctx + len, 0);
    for (int j = len - 2; j >= 0; j--) bit(ctx + 9 + j, (n >> j) & 1);
  }
}

int main(int argc, char **argv) {
  backdrop();
  if (argc == 2 && !strcmp(argv[1], "--pixels")) {
    for (int y = 0; y < H; y++)
      for (int x = 0; x < W; x++)
        printf("%u%c", (unsigned)land[y][x], x == W - 1 ? '\n' : ' ');
    return 0;
  }
  if (argc != 1) return 1;
  puts("// Generated from tools/landscape.c, RGB565. The boot decoder uses the");
  puts("// previous scanline, then caches exact runs for the 16-line display renderer.");
  printf("static const uint8_t crest[240]={");
  for (int x = 0; x < W; x++) printf("%d,", crest[x]);
  printf("};\nstatic const uint8_t packedRuns[] = {");
  for (int i = 0; i < 832; i++) probability[i] = 2048;
  for (int y = 0; y < H; y++) {
    int left = 0, diag = 0;
    for (int x = 0; x < W; x++) {
      int up = y ? land[y - 1][x] : 0;
      int right = y && x + 1 < W ? land[y - 1][x + 1] : up;
      encode(land[y][x], left, up, diag, right);
      left = land[y][x];
      diag = up;
    }
  }
  for (int i = 24; i >= 0; i -= 8) emit((lo >> i) & 255);
  puts("\n};");
  return 0;
}
