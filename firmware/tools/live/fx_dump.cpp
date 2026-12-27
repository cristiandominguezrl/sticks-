// Dumps showDraw/showPixel of firmware/src/parade.h for a fixed list of test cases, one line per
// case, for showfx_test.mjs to compare against app/web/js/showfx.js.
//
// build: c++ -std=c++17 -O2 -Ifirmware/src firmware/tools/live/fx_dump.cpp -o fx_dump
// run:   ./fx_dump > dump.txt
//
// Line: effect set group speed brightness c0..c7 seedAt rb lenB prog dur pos n pixels
//       hasFeel kickAge beatMs kick bass high loud digest  then r g b (lround(v*1e6)) per pixel.
// digest: FNV-1a over the integer contents of the frame (see digest()).
#include "parade.h"
#include <stdio.h>
#include <math.h>
#include <vector>

using namespace parade;

static uint64_t rngState = 0x2545F4914F6CDD1DULL;
static uint32_t rnd() {   // 64-bit LCG, high half
  rngState = rngState * 6364136223846793005ULL + 1442695040888963407ULL;
  return (uint32_t)(rngState >> 32);
}
static uint32_t pick(uint32_t n) { return rnd() % n; }

static uint32_t fnv(uint32_t h, uint32_t w) { return (h ^ w) * 16777619u; }

static uint32_t digest(const ShowFrame& f) {
  uint32_t h = 2166136261u;
  h = fnv(h, f.step24); h = fnv(h, f.flip); h = fnv(h, f.grad);
  for (int k = 0; k < 3; k++) { h = fnv(h, f.bgA[k]); h = fnv(h, f.bgB[k]); }
  h = fnv(h, f.m0); h = fnv(h, f.dm); h = fnv(h, f.nb);
  for (int k = 0; k < 8; k++) { h = fnv(h, f.la[k]); h = fnv(h, f.lb[k]); }
  for (int k = 0; k < 3; k++) { h = fnv(h, f.blA[k]); h = fnv(h, f.blB[k]); }
  h = fnv(h, f.fill); h = fnv(h, (uint32_t)f.fillTop);
  for (int k = 0; k < 3; k++) h = fnv(h, f.fillCol[k]);
  h = fnv(h, f.bands);
  for (int b = 0; b < f.bands; b++) {
    const Band& B = f.band[b];
    h = fnv(h, (uint32_t)B.head); h = fnv(h, B.up); h = fnv(h, B.down);
    h = fnv(h, B.invUp); h = fnv(h, B.invDown);
    for (int k = 0; k < 3; k++) h = fnv(h, B.col[k]);
    h = fnv(h, B.lvl);
  }
  h = fnv(h, f.spDensity);
  for (int k = 0; k < 3; k++) h = fnv(h, f.spCol[k]);
  h = fnv(h, f.spT); h = fnv(h, f.spSeed); h = fnv(h, (uint32_t)f.spTop); h = fnv(h, (uint32_t)f.spLow);
  for (int k = 0; k < 3; k++) h = fnv(h, (uint32_t)f.flash[k]);
  uint32_t sb; memcpy(&sb, &f.scale, 4);
  h = fnv(h, sb);
  return h;
}

int main(int argc, char** argv) {
  const bool held = argc > 1 && !strcmp(argv[1], "--held");
  const uint8_t flagList[] = {0, FX_REVERSE, FX_BOUNCE, FX_HIT, FX_SPARKLE, FX_BLOCKS, FX_DOWN, FX_BASE,
                              FX_REVERSE | FX_BOUNCE, FX_HIT | FX_SPARKLE, FX_BLOCKS | FX_BOUNCE,
                              FX_DOWN | FX_BASE | FX_HIT, FX_BLOCKS | FX_SPARKLE | FX_BASE, 127, 0x15, 0x2A};
  const int nFlags = sizeof(flagList);
  const int speeds[] = {4, 8, 16, 32, 64};
  const int widths[] = {0, 31, 128, 255};
  const int sticks[] = {1, 4, 6};
  const int pixelsList[] = {60, 60, 60, 60, 60, 60, 60, 60, 1, 7, 150};
  const int32_t durs[] = {0, 1000, 4000, 20000, 60000};
  const int32_t lens[] = {0, 16 * 1024, 64 * 1024};
  const int PER_EFFECT = 120;

  std::vector<int> effects;
  for (int e = 0; e < PROG_COUNT; e++) effects.push_back(e);
  effects.push_back(21); effects.push_back(255);   // out of range: drawn as WASH

  for (int e : effects) {
    const int cases = e < PROG_COUNT ? PER_EFFECT : 12;
    for (int k = 0; k < cases; k++) {
      Cue c;
      memset(&c, 0, sizeof c);
      c.effect = (uint8_t)e;
      // the first cases walk every flag and combination, the rest are drawn at random
      c.set = k < nFlags ? flagList[k] : (pick(4) == 0 ? (uint8_t)pick(128) : flagList[pick(nFlags)]);
      const int cnt = pick(10) == 0 ? (int)pick(16) : (int)pick(4);
      c.group = (uint8_t)((cnt << 4) | pick(5));
      c.speed = pick(12) == 0 ? (uint8_t)(pick(3) == 0 ? 0 : pick(256)) : (uint8_t)speeds[pick(5)];
      c.brightness = (uint8_t)pick(256);
      for (int j = 0; j < 6; j++) c.color[j] = (char)(pick(5) == 0 ? (pick(2) ? 255 : 0) : pick(256));
      c.color[6] = (char)widths[pick(4)];
      c.color[7] = (char)pick(256);
      const uint32_t seedAt = pick(8) == 0 ? 0xFFFFFFFFu - pick(1000) : pick(60000);
      int32_t rb;
      switch (pick(5)) {
        case 0: rb = (int32_t)pick(41) * 1024; break;                 // on a beat
        case 1: rb = (int32_t)pick(41 * 1024 + 1); break;             // anywhere
        case 2: rb = (int32_t)pick(1700); break;                      // the first moments (hit)
        case 3: rb = (int32_t)pick(41) * 1024 + (int32_t)pick(8) * 128; break;
        default: rb = pick(30) == 0 ? -(int32_t)pick(2000) : (int32_t)pick(41 * 1024 + 1); break;
      }
      const int32_t lenB = lens[pick(3)];
      int32_t prog;
      if (lenB > 0) {
        int64_t p = ((int64_t)(rb < 0 ? 0 : rb) * 65536) / lenB;
        prog = (int32_t)(p < 0 ? 0 : p > 65535 ? 65535 : p);
      } else prog = (int32_t)pick(65536);
      const int32_t dur = durs[pick(5)];
      const int n = sticks[pick(3)];
      const int pos = pick(15) == 0 ? (pick(2) ? 0 : n + 1) : 1 + (int)pick(n);
      const int pixels = pixelsList[pick(11)];
      Feel feel;
      const bool has = pick(2) == 0;
      if (has) {
        feel.kickAge = (int32_t)pick(601);
        feel.beatMs = 400 + (int32_t)pick(201);
        feel.kick = (uint8_t)pick(256); feel.bass = (uint8_t)pick(256);
        feel.high = (uint8_t)pick(256); feel.loud = (uint8_t)pick(256);
      }
      ShowFrame f;
      showDraw(c, seedAt, rb, lenB, prog, dur, pos, n, pixels, has ? &feel : nullptr, f, held);
      printf("%d %d %d %d %d", c.effect, c.set, c.group, c.speed, c.brightness);
      for (int j = 0; j < 8; j++) printf(" %d", (uint8_t)c.color[j]);
      printf(" %u %d %d %d %d %d %d %d", seedAt, rb, lenB, prog, dur, pos, n, pixels);
      printf(" %d %d %d %d %d %d %d", has ? 1 : 0, feel.kickAge, feel.beatMs, feel.kick, feel.bass, feel.high, feel.loud);
      printf(" %u", digest(f));
      for (int i = 0; i < pixels; i++) {
        float px[3];
        showPixel(f, i, pixels, px);
        for (int j = 0; j < 3; j++) printf(" %ld", lround((double)px[j] * 1e6));
      }
      printf("\n");
    }
  }
  return 0;
}
