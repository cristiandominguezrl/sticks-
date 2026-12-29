// The looks Auto DJ draws (the scene's effect "live", with the microphone on).
//
// A look is a few layers that each answer one thing in the music: the kick, the clap or snare,
// the hats, and something that holds (a line, strands, a floor). A family is one idea (blocks at
// the feet, rings, a water line, comets, strands, bursts) in six variations. A chapter of the
// music keeps its family; every phrase of 8 bars brings the next variation, bar 5 adds a layer,
// bar 8 turns round (src/dj.h decides). Everything is drawn on black, mirrored about the middle
// of the line-up, each stick a moment later the further out it stands.
// Nothing here touches hardware; test/live runs it.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace djlooks {

struct Ev { double t = -1e9; float lvl = 0; int n = 0; };
struct Ring {
  Ev e[12]; int count = 0;
  void push(double t, float lvl) { for (int i = 11; i > 0; i--) e[i] = e[i - 1]; e[0].t = t; e[0].lvl = lvl; e[0].n = count++; }
};

enum K : uint8_t { K_BLOCK, K_RING, K_COMET, K_BURST, K_PUSH, K_STRAND };
enum Shape : uint8_t { ARCH, VALLEY, ALT, WALK, ALL, SIDE };           // how the sticks of the line differ
enum C : uint8_t { C_NONE, C_COMB, C_RING, C_PAIR, C_GLINT };
enum H : uint8_t { H_NONE, H_TICK, H_DUST };
enum S : uint8_t { S_NONE, S_FLOOR, S_LINE, S_TWOLINES, S_HELIX, S_HELIX3, S_CHEVRON };

struct Var { const char* name; uint8_t k, shape, flip, c, h, s; };
struct Family { const char* name; Var v[6]; };

static const Family FAMILIES[] = {
  {"heartbeat", {
    {"arch", K_BLOCK, ARCH, 0, C_COMB, H_TICK, S_NONE},
    {"odd and even", K_BLOCK, ALT, 0, C_RING, H_TICK, S_NONE},
    {"valley", K_BLOCK, VALLEY, 0, C_COMB, H_DUST, S_NONE},
    {"walker", K_BLOCK, WALK, 0, C_PAIR, H_TICK, S_NONE},
    {"hanging", K_BLOCK, ARCH, 1, C_PAIR, H_DUST, S_NONE},
    {"side to side", K_BLOCK, SIDE, 0, C_COMB, H_TICK, S_FLOOR}}},
  {"rings", {
    {"rings up", K_RING, ARCH, 0, C_PAIR, H_TICK, S_NONE},
    {"odd and even", K_RING, ALT, 0, C_COMB, H_DUST, S_NONE},
    {"rings down", K_RING, ALL, 1, C_PAIR, H_TICK, S_FLOOR},
    {"meeting", K_RING, VALLEY, 0, C_RING, H_TICK, S_NONE},
    {"walker", K_RING, WALK, 0, C_COMB, H_DUST, S_NONE},
    {"up and down", K_RING, ALT, 2, C_PAIR, H_TICK, S_NONE}}},
  {"tide", {
    {"seesaw", K_PUSH, SIDE, 0, C_GLINT, H_DUST, S_LINE},
    {"arch", K_PUSH, ARCH, 0, C_GLINT, H_DUST, S_LINE},
    {"two lines", K_PUSH, SIDE, 0, C_PAIR, H_DUST, S_TWOLINES},
    {"valley", K_PUSH, VALLEY, 0, C_GLINT, H_TICK, S_LINE},
    {"feet under", K_BLOCK, ARCH, 0, C_GLINT, H_DUST, S_LINE},
    {"odd and even", K_PUSH, ALT, 0, C_COMB, H_DUST, S_LINE}}},
  {"comets", {
    {"from the middle", K_COMET, ARCH, 0, C_COMB, H_TICK, S_NONE},
    {"across", K_COMET, SIDE, 0, C_PAIR, H_TICK, S_NONE},
    {"to the middle", K_COMET, VALLEY, 0, C_COMB, H_DUST, S_NONE},
    {"falling", K_COMET, ARCH, 1, C_PAIR, H_TICK, S_FLOOR},
    {"up and down", K_COMET, ALT, 2, C_COMB, H_TICK, S_NONE},
    {"walker", K_COMET, WALK, 0, C_RING, H_DUST, S_NONE}}},
  {"weave", {
    {"two strands", K_STRAND, ALL, 0, C_PAIR, H_DUST, S_HELIX},
    {"chevron", K_STRAND, ALL, 0, C_COMB, H_TICK, S_CHEVRON},
    {"three strands", K_STRAND, ALL, 0, C_PAIR, H_DUST, S_HELIX3},
    {"strands and feet", K_BLOCK, ALT, 0, C_NONE, H_DUST, S_HELIX},
    {"chevron down", K_STRAND, ALL, 1, C_PAIR, H_TICK, S_CHEVRON},
    {"strands and rings", K_RING, ARCH, 0, C_NONE, H_DUST, S_HELIX}}},
  {"bursts", {
    {"from the middle", K_BURST, ARCH, 0, C_RING, H_DUST, S_NONE},
    {"odd and even", K_BURST, ALT, 0, C_COMB, H_DUST, S_NONE},
    {"valley", K_BURST, VALLEY, 0, C_PAIR, H_TICK, S_NONE},
    {"walker", K_BURST, WALK, 0, C_RING, H_DUST, S_FLOOR},
    {"low and high", K_BURST, SIDE, 0, C_COMB, H_TICK, S_NONE},
    {"wide", K_BURST, ALL, 0, C_PAIR, H_DUST, S_NONE}}},
};
const int FAMILY_COUNT = (int)(sizeof(FAMILIES) / sizeof(Family));

enum Scene : uint8_t { STILL = 0, BREAK, GROOVE };

struct Stage {
  double t = 0;              // ms
  double bp = 0;             // where the beat is, in beats
  double anchor = 0;         // the beat the phrases are counted from
  double beatMs = 500;
  int scene = STILL, tier = 0, family = 0, var = 0;
  bool land = false, dark = false;
  float drive = 0.35f;       // through a stretch with no kick: how far the music has come
  float bass = 0, high = 0, loud = 0;
  float A[3] = {0, 0, 0}, B[3] = {0, 0, 0};
  Ring kick, clap, hat;
  double flashT = -1e9;
};

inline uint32_t hash(uint32_t a, uint32_t b) { uint32_t h = (a + 0x9E3779B9u) * 2654435761u ^ (b * 2246822519u); h ^= h >> 15; h *= 3266489917u; h ^= h >> 13; return h; }
inline float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
inline float soft(float x, float c, float hw) { const float v = 1 - fabsf(x - c) / hw; return v < 0 ? 0 : v * v * (3 - 2 * v); }
inline float fade(double age, float ms) { return age < 0 ? 0 : expf(-(float)age / ms); }

// What one stick shows in one frame, worked out once (prep) so that a pixel costs little (pixel).
struct KickP { uint8_t on; bool flip; int nn; float a, amp, p0, p1, p2, p3, p4, p5, p6; };
struct ClapP { uint8_t on; float amp, pos; bool top; };
struct HatP { uint8_t on; float amp; int n; };
struct Frame {
  bool dark = true;
  int scene = STILL, k = 0, leds = 1, tier = 0, kind = 0, shape = 0, flipV = 0, c = 0, h = 0, s = 0;
  float A[3], B[3], pale[3];
  const float* lid = nullptr;
  float master = 1, flash = 0, x = 0, d = 0, planeY = -1, tNow = 0;
  int ring = 0, rings = 1, nk = 0, nc = 0, nh = 0;
  bool claps = false, hats = false, second = false, holds = false;
  KickP kp[6]; ClapP cp[3]; HatP hp[3];
  // what holds
  float lineY = 0, lineY2 = 0, holdLvl = 0, push = 0, floorAmp = 0, under = 0;
  float strandY[3], strandAmp[3], strandW = 0; int strands = 0; bool strandB[3];
  float sparkAmp = 0; int sparkN = 0;
  // no kick
  float dr = 0, lvl = 0, rise = 0, top = 0, dens = 0, dustAmp = 0, glint[3];
  bool weave = false, dustPale = false; uint32_t slot = 0;
};

inline void prep(const Stage& S, int k, int n, int leds, Frame& f) {
  f = Frame();
  f.dark = S.dark; f.scene = S.scene; f.k = k; f.leds = leds;
  if (S.dark) return;
  const float c = (n - 1) * 0.5f;
  const float d = c > 0 ? fabsf(k - c) / c : 0;            // 0 the middle stick, 1 the outer ones
  const int ring = (int)lroundf(fabsf(k - c));             // 0, 1, 2 ... from the middle
  const int rings = (int)lroundf(c) + 1;
  const float x = n > 1 ? k / (float)(n - 1) : 0.5f;       // 0 the first stick, 1 the last
  f.d = d; f.ring = ring; f.rings = rings; f.x = x;
  for (int j = 0; j < 3; j++) { f.A[j] = S.A[j]; f.B[j] = S.B[j]; f.pale[j] = S.A[j] * 0.45f + 0.55f * (j == 2 ? 0.82f : (j == 1 ? 0.92f : 1.0f)); }
  const Family& F = FAMILIES[S.family % FAMILY_COUNT];
  const Var& V = F.v[S.var % 6];
  f.kind = V.k; f.shape = V.shape; f.flipV = V.flip; f.c = V.c; f.h = V.h; f.s = V.s;
  const float fl = S.t - S.flashT < 700 ? fade(S.t - S.flashT, 150) : 0.0f;
  f.flash = fl * 0.9f;
  f.tNow = (float)fmod(S.t, 90.0) / 90.0f;
  f.slot = (uint32_t)(S.t / 90.0);

  // ---- no music, or a stretch with no kick: one held picture that the music shapes ----
  if (S.scene != GROOVE) {
    const float dr = S.scene == BREAK ? S.drive : 0.12f;
    f.dr = dr; f.lvl = 0.25f + 0.75f * dr;
    f.weave = F.v[0].s == S_HELIX;
    f.rise = clamp01((dr - 0.55f) * 2.2f);        // a build: the floor climbs
    f.top = f.rise * (0.5f - 0.2f * d);
    if (f.weave) { const float ph = (float)(S.bp / 16.0) + x * 0.8f; f.strandY[0] = 0.5f + 0.36f * sinf(6.2832f * ph); f.strandY[1] = 0.5f - 0.36f * sinf(6.2832f * ph); }
    else f.lineY = 0.36f + 0.2f * dr + (0.1f + 0.1f * dr) * cosf(3.1416f * x) * sinf(6.2832f * (float)(S.bp / 16.0));
    f.dens = S.scene == BREAK ? 0.004f + 0.05f * dr * dr : 0.004f;
    f.dustPale = S.scene == BREAK && dr > 0.5f;
    f.dustAmp = (0.35f + 0.5f * dr) * (1 - f.tNow);
    for (int q = 0; q < 3; q++) { const Ev& e = S.clap.e[q]; const double a = S.t - e.t; f.glint[q] = (a < 0 || a > 500 || ring != e.n % rings) ? 0.0f : 0.5f * f.lvl * fade(a, 150); }
    return;
  }

  // ---- with a kick ----
  const double inPhrase = fmod(fmod(S.bp - S.anchor, 32.0) + 32.0, 32.0);   // beats into the phrase of 8 bars
  const int bar = (int)(inPhrase / 4);
  const bool dev = bar >= 4;                                  // bar 5 on: one layer more
  const bool turn = bar == 7;
  const int tier = S.land ? 3 : S.tier;
  f.tier = tier;
  f.claps = tier >= 1 || dev;
  f.hats = tier >= 2 || (tier == 1 && dev);
  f.second = tier >= 3 || (tier == 2 && dev);       // the second colour
  f.holds = V.s != S_NONE && (V.s != S_FLOOR || tier >= 2);
  static const float SIZE[4] = {0.7f, 0.9f, 1.1f, 1.3f}, MASTER[4] = {0.7f, 0.85f, 1.0f, 1.0f};
  const float size = SIZE[tier];
  f.master = MASTER[tier];
  if (turn && inPhrase >= 31.0) f.master *= 0.15f;            // the last beat of the phrase: nearly black
  // a stick's delay behind its inner neighbour: the whole line is through within a sixth of a beat,
  // so that a long line still lands on the beat
  const float step = (float)S.beatMs * (rings > 4 ? 0.16f / (rings - 1) : 0.045f);
  f.lid = f.second ? f.B : f.pale;

  // what each kick does on this stick
  for (int q = 0; q < 6; q++) {
    const Ev& e = S.kick.e[q];
    float amp = 1, delay = ring * step;
    switch (V.shape) {
      case ARCH: amp = 1 - 0.6f * d; break;
      case VALLEY: amp = 0.4f + 0.6f * d; delay = (rings - 1 - ring) * step; break;
      case ALT: amp = ((k + e.n) & 1) ? 1.0f : 0.14f; delay = 0; break;
      case WALK: { const int span = 2 * (n - 1); int w = span ? e.n % span : 0; if (w >= n) w = span - w; const int far = abs(k - w); amp = far == 0 ? 1.0f : (far == 1 ? 0.6f : (far == 2 ? 0.3f : 0.14f)); delay = (far < 3 ? far : 3) * step; break; }
      case SIDE: { const float xx = (e.n & 1) ? 1 - x : x; amp = 0.3f + 0.7f * (1 - xx); delay = xx * (float)S.beatMs * 0.16f; break; }
      default: amp = 0.85f; delay = 0; break;
    }
    if (V.k == K_COMET) delay *= 1.6f;
    const double age = S.t - e.t - delay;
    if (age < 0 || age > 1400) continue;
    const float a = (float)age, lvl = 0.6f + 0.4f * e.lvl;
    if (f.nk == 0) f.push = amp * fade(a, 240);
    KickP p; memset(&p, 0, sizeof p);
    p.on = 1; p.a = a; p.amp = amp; p.nn = e.n;
    p.flip = V.flip == 1 || (V.flip == 2 && ((k + e.n) & 1)) || (turn && V.k == K_BLOCK && (S.var % 3) == 2);
    switch (V.k) {
      case K_BLOCK:
        if (a > 900) { p.on = 0; break; }
        p.p0 = 0.36f * size * amp * lvl * (1 - 0.3f * clamp01(a / 320));          // height
        p.p1 = fade(a, 230);                                                        // body
        p.p2 = amp > 0.3f ? 0.9f * fade(a, 420) : 0.0f;                             // lid
        p.p3 = p.p0 + 0.16f * amp * (1 - expf(-a / 260));                           // where the lid is
        break;
      case K_RING: {
        const float life = (float)S.beatMs * 0.95f;
        if (a > life * 1.6f) { p.on = 0; break; }
        p.p0 = powf(a / life, 0.8f) * (0.45f + 0.6f * amp) * size;
        p.p1 = 0.04f + 0.03f * a / life;
        p.p2 = 1.3f * amp * lvl * fade(a, life * 0.75f);
        p.p3 = 0.8f * amp * fade(a, 110);
        break; }
      case K_COMET: {
        const float life = (float)S.beatMs * 0.8f;
        if (a > life * 1.5f) { p.on = 0; break; }
        p.p0 = a / life * 1.15f * (0.6f + 0.4f * size);                             // head
        p.p1 = 0.26f * size;                                                        // tail
        p.p2 = amp * lvl;
        break; }
      case K_BURST:
        if (a > 900) { p.on = 0; break; }
        p.p0 = V.shape == SIDE ? (((k + e.n) & 1) ? 0.3f : 0.7f) : 0.5f;            // the middle
        p.p1 = 0.42f * size * amp * (1 - expf(-a / 190));                           // reach
        p.p2 = 1.3f * amp * lvl * fade(a, 380);
        p.p3 = amp * fade(a, 85);
        p.p4 = 0.05f * size;
        p.p5 = 0.22f * amp * fade(a, 260);
        break;
      default: p.on = 2; break;                                                     // only its push and its sparks count
    }
    if (p.on) f.kp[f.nk++] = p;
  }
  // the turnaround of every third phrase: a plane falls through the whole line in the last two beats
  if (turn && (S.var % 3) == 1 && inPhrase >= 30.0 && tier >= 1) f.planeY = 1.05f - (float)(inPhrase - 30.0) * 0.6f - x * 0.25f;

  // what holds
  const float bars8 = (float)(S.bp / 8.0), bars4 = (float)(S.bp / 4.0);
  f.holdLvl = 0.55f + 0.45f * f.push;
  f.floorAmp = 0.25f + 0.5f * S.bass;
  f.under = tier >= 2 ? 0.07f + 0.1f * f.push : 0.0f;
  if (V.s == S_LINE || V.s == S_TWOLINES) {
    float y;
    if (V.shape == ARCH) y = 0.3f + (0.14f + 0.2f * size * 0.6f) * (1 - d) * (0.6f + 0.4f * sinf(6.2832f * bars8));
    else if (V.shape == VALLEY) y = 0.3f + 0.3f * size * 0.7f * d * (0.6f + 0.4f * sinf(6.2832f * bars8));
    else y = 0.42f + 0.22f * size * 0.8f * cosf(3.1416f * x) * sinf(6.2832f * bars8);
    f.lineY = y + 0.07f * size * f.push * (V.k == K_PUSH ? 1 : 0);
    f.lineY2 = 0.42f - 0.22f * size * 0.8f * cosf(3.1416f * x) * sinf(6.2832f * bars8) + 0.07f * size * f.push;
  } else if (V.s == S_HELIX || V.s == S_HELIX3) {
    f.strands = V.s == S_HELIX3 ? 3 : 2;
    f.strandW = 0.022f + 0.02f * f.push;
    for (int q = 0; q < f.strands; q++) {
      const float ph = bars4 * 0.5f + x * 0.9f + q / (float)f.strands;
      f.strandY[q] = 0.5f + 0.4f * size * 0.8f * sinf(6.2832f * ph);
      f.strandAmp[q] = (0.35f + 0.65f * (0.5f + 0.5f * cosf(6.2832f * ph))) * f.holdLvl;
      f.strandB[q] = q == 1 && f.second;
    }
  } else if (V.s == S_CHEVRON) {
    f.strands = 2;
    f.strandW = 0.024f + 0.02f * f.push;
    for (int q = 0; q < 2; q++) {
      f.strandY[q] = (float)fmod(bars4 + q * 0.5f - d * 0.45f + 8.0f, 1.0f) * 1.2f - 0.1f;
      f.strandAmp[q] = f.holdLvl * (0.5f + 0.5f * (1 - d));
      f.strandB[q] = q == 1 && f.second;
    }
  }
  // the clap
  if (f.claps) for (int q = 0; q < 3; q++) {
    const Ev& e = S.clap.e[q];
    const double age = S.t - e.t;
    if (age < 0 || age > 600) continue;
    const float a = (float)age;
    ClapP p; p.on = 0; p.amp = 0; p.pos = 0; p.top = V.flip != 1;
    switch (V.c) {
      case C_COMB: p.on = 1; p.amp = (((k + e.n) & 1) ? 1.0f : 0.15f) * e.lvl * fade(a, 170); break;
      case C_RING: if (ring == e.n % rings || tier >= 3) { p.on = 1; p.amp = e.lvl * fade(a, 260); p.pos = 1.0f - 0.35f * (1 - expf(-a / 200)); } break;
      case C_PAIR: if (ring == (rings - 1 - e.n % rings)) { p.on = 1; p.amp = 0.85f * e.lvl * fade(a, 170); } break;
      case C_GLINT: { const float gx = (e.n & 1) ? 1 - a / 320 : a / 320; p.on = 1; p.amp = e.lvl * soft(x, gx, 0.16f); break; }
      default: break;
    }
    if (p.on && p.amp > 0.003f) f.cp[f.nc++] = p;
  }
  // the hats
  if (f.hats) for (int q = 0; q < 3; q++) {
    const Ev& e = S.hat.e[q];
    const double age = S.t - e.t;
    if (age < 0 || age > 320) continue;
    HatP p; p.on = 0; p.n = e.n; p.amp = 0;
    if (V.h == H_TICK) { if (ring == e.n % rings) { p.on = 1; p.amp = 0.7f * fade(age, 80); } }
    else if (V.h == H_DUST) { p.on = 1; p.amp = 0.6f * fade(age, 130); }
    if (p.on) f.hp[f.nh++] = p;
  }
  // a landing: sparks on every kick, everywhere
  if (tier >= 3 && f.nk) { f.sparkAmp = 0.8f * fade(f.kp[0].a, 200); f.sparkN = f.kp[0].nn; }
}

// Pixel i of the stick prep() was called for. out: r, g, b, 0..1.
inline void pixel(const Frame& f, int i, float out[3]) {
  out[0] = out[1] = out[2] = 0;
  if (f.dark) return;
  const int leds = f.leds, k = f.k;
  const float s = (i + 0.5f) / leds;
  auto add = [&](const float* col, float v) { if (v <= 0) return; out[0] += col[0] * v; out[1] += col[1] * v; out[2] += col[2] * v; };
  if (f.scene != GROOVE) {
    if (f.scene == BREAK) {
      float v;
      if (f.weave) v = soft(s, f.strandY[0], 0.035f) + 0.5f * soft(s, f.strandY[1], 0.03f);
      else v = soft(s, f.lineY, 0.014f) + (s < f.lineY ? 0.05f + 0.05f * f.dr : 0);
      add(f.A, v * f.lvl);
      if (f.rise > 0) { if (s < f.top) add(f.A, 0.25f * f.rise); add(f.pale, 0.8f * f.rise * soft(s, f.top, 0.012f)); }
    }
    // dust: more of it the further the music has come
    if ((hash(f.slot + (uint32_t)k * 7919u, (uint32_t)i) & 0xFFFF) < f.dens * 65536 && (f.scene != BREAK || f.weave || s > 0.4f)) add(f.dustPale ? f.pale : f.A, f.dustAmp);
    // a clap or a voice in the stretch: a glint high on a pair of sticks
    for (int q = 0; q < 3; q++) if (f.glint[q] > 0) add(f.pale, f.glint[q] * soft(s, 0.8f, 0.05f));
  } else {
    // --- the kick ---
    for (int q = 0; q < f.nk; q++) {
      const KickP& p = f.kp[q];
      if (p.on != 1) continue;
      const float sf = p.flip ? 1 - s : s;
      switch (f.kind) {
        case K_BLOCK:
          if (sf < p.p0) add(f.A, p.p1 * clamp01((p.p0 - sf) * leds * 0.5f + 0.3f));
          if (p.p2 > 0) add(f.lid, p.p2 * soft(sf, p.p3, 0.011f));
          break;
        case K_RING:
          add(f.A, p.p2 * soft(sf, p.p0, p.p1));
          if (sf < 0.045f) add(f.lid, p.p3);
          break;
        case K_COMET:
          if (sf <= p.p0 && sf > p.p0 - p.p1) { const float u = 1 - (p.p0 - sf) / p.p1; add(f.A, p.p2 * u * u); }
          add(f.lid, p.amp * soft(sf, p.p0, 0.012f));
          break;
        case K_BURST:
          add(f.A, p.p2 * (soft(sf, p.p0 + p.p1, 0.05f) + soft(sf, p.p0 - p.p1, 0.05f)));
          add(f.lid, p.p3 * soft(sf, p.p0, p.p4));
          if (fabsf(sf - p.p0) < p.p1) add(f.A, p.p5);
          break;
        default: break;
      }
    }
    // --- what holds ---
    if (f.holds || f.kind == K_PUSH || f.kind == K_STRAND) {
      switch (f.s) {
        case S_FLOOR: if (s < 0.05f) add(f.second ? f.B : f.A, f.floorAmp); break;
        case S_LINE: case S_TWOLINES:
          add(f.pale, f.holdLvl * soft(s, f.lineY, 0.013f));
          if (s < f.lineY && f.under > 0) add(f.A, f.under);
          if (f.s == S_TWOLINES) add(f.second ? f.B : f.A, f.holdLvl * soft(s, f.lineY2, 0.013f));
          break;
        case S_HELIX: case S_HELIX3: case S_CHEVRON: {
          const float sf = f.s == S_CHEVRON && f.flipV == 1 ? 1 - s : s;
          for (int q = 0; q < f.strands; q++) add(f.strandB[q] ? f.B : f.A, f.strandAmp[q] * soft(sf, f.strandY[q], f.strandW));
          break; }
        default: break;
      }
    }
    // --- the clap ---
    for (int q = 0; q < f.nc; q++) {
      const ClapP& p = f.cp[q];
      switch (f.c) {
        case C_COMB: if (p.top ? s > 0.9f : s < 0.1f) add(f.pale, p.amp); break;
        case C_RING: add(f.pale, p.amp * soft(s, p.pos, 0.014f)); break;
        case C_PAIR: add(f.pale, p.amp * soft(s, 0.78f, 0.07f)); break;
        case C_GLINT: if (out[0] + out[1] + out[2] > 0.25f) add(f.pale, p.amp * soft(s, 0.42f, 0.3f)); break;
        default: break;
      }
    }
    // --- the hats ---
    for (int q = 0; q < f.nh; q++) {
      const HatP& p = f.hp[q];
      if (f.h == H_TICK) { if (f.flipV == 1 ? s < 0.035f : s > 0.965f) add(f.pale, p.amp); }
      else if (s > 0.45f && (hash((uint32_t)p.n * 31u + (uint32_t)k, (uint32_t)i) & 0xFF) < (f.tier >= 3 ? 14 : 6)) add(f.pale, p.amp);
    }
    if (f.sparkAmp > 0 && (hash((uint32_t)f.sparkN * 131u + (uint32_t)k, (uint32_t)i) & 0xFF) < 10) add(f.pale, f.sparkAmp);
    if (f.planeY > -0.2f) { add(f.pale, soft(s, f.planeY, 0.016f)); if (s > f.planeY && s < f.planeY + 0.2f && (hash((uint32_t)(f.slot * 3 / 2) + (uint32_t)k, (uint32_t)i) & 0xFF) < 20) add(f.A, 0.6f); }
  }
  // the whole line flashes on a drop or a step up; nothing leaves here that is not a level
  for (int j = 0; j < 3; j++) { float v = out[j] * f.master + f.pale[j] * f.flash; out[j] = v > 0 ? (v < 1 ? v : 1) : 0; }
}

// One stick's pixels. out: leds * 3, 0..1.
inline void draw(const Stage& S, int k, int n, int leds, float* out) {
  Frame f;
  prep(S, k, n, leds, f);
  for (int i = 0; i < leds; i++) pixel(f, i, out + i * 3);
}

}  // namespace djlooks
