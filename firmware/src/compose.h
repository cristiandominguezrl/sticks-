// Paints the running effect, a cue and the comet into the frame, at any instant near the frame's
// own, and the motion blur of a long stick built from those. Plain numbers only, no hardware, so
// the same code runs in the tests on a computer (test/compose).
//
// src/lights.cpp works out a Look once a frame: everything the paint needs, read from the clock
// and the settings at one reference instant. paint*() then draws it at `o` seconds after that
// instant. A short stick paints once at o = 0, which is the 0.9.7 picture exactly: every shift
// below is skipped when it is zero, so no number changes. A long stick paints K times across one
// frame period and shows the average light (render()).
//
// Each picture works out the effects' per-frame values once (Effect::prep, into Ctx::q) before its
// pixels; L.c.fast (a long stick) lets the pixels use the approximate maths (src/effects.h).

#ifndef STICKS_COMPOSE_H
#define STICKS_COMPOSE_H

#include <math.h>
#include <stdlib.h>

#include "effects.h"

// The loops that run once a pixel for every effect are kept in internal RAM on the ESP32, outside
// the flash cache. Code run from flash shares a two-way cache; when the paint loop, an effect and a
// helper it calls fall on the same cache lines they evict one another every pixel (each miss is a
// few microseconds), which once made one picture of Snake take 25 ms instead of 3 on a long stick.
// The cost depended only on where the linker happened to put the three. (Not inline there: the
// literals of an inline function would stay in flash, out of reach of code in internal RAM.)
#if defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_ESP32)
#include <esp_attr.h>
#define STICKS_HOT static __attribute__((noinline)) IRAM_ATTR
#else
#define STICKS_HOT inline
#endif

namespace compose {

const int MAX_BLUR = 3;           // sub-samples a frame, at most
const float COMET_SPEED = 1.15f;  // the comet's head, stick lengths a second

struct Look {
  // the effect
  const fx::Effect* cur = nullptr;
  const fx::Effect* prev = nullptr;
  float mix = 1;                  // 0..1 from prev to cur
  fx::Ctx c = {};                 // c.t at the reference instant (shared time) or at `centre` (own time)
  bool together = false;          // c.t follows the shared clock
  float sharedRate = 1;           // effect seconds per second, shared time
  float ownRate = 1;              // and own time
  float age[4] = {99, 99, 99, 99};  // seconds since each beat at the reference instant, before the cap at 99
  float gain = 0;                 // brightness
  bool swell = false;             // the beat swells an effect not made for music
  bool test = false;              // line-up colour instead of the effect
  float testRgb[3] = {0, 0, 0};
  uint8_t testBands = 0;
  // the cue: -1 for none
  int cue = -1;
  float cueE = 0;                 // seconds since it started, at the reference instant
  int cueIdx = 0, cueGn = 1;
  float cueRgb[3] = {0, 0, 0};
  // the comet
  bool cometOn = false;
  float comet = 0;                // head at `centre`
  bool cometJoined = false;
  // where the frame's own instant is, in seconds after the reference instant (0 on a short stick)
  float centre = 0;
};

inline float cap99(float a) { return (99.0f < a) ? 99.0f : a; }   // as std::min(a, 99.0f)

// The guard before the LEDs (0.9.47). An effect is a great deal of arithmetic, and one wrong step
// (the root of a number a hair under zero, a division by nothing) gives a value that is not a
// number, or a huge or a negative one. Sent on, "not a number" came out of std::min(1.0f, v) as 1:
// full white, at any brightness, also on a stick that is off (the Confetti flash of 0.9.45). A
// negative value was squared into light. So a value that cannot be meant is shown as dark, here
// and nowhere else: an effect that goes wrong loses a pixel for a frame and lights nothing.
//   fit(v)    the value as the strip may be sent it, 0..1
//   mend()    puts 0 where a frame holds a value that cannot be meant, and counts them (mended())
// Values a little over 1 are meant (a hot pixel) and are left to the cap at 1. Over WILD they are
// not: no picture adds up to that.
const float WILD = 64.0f;
inline bool meant(float v) { return v >= 0.0f && v <= WILD; }          // false for not-a-number too
inline float fit(float v) { return meant(v) ? (v < 1.0f ? v : 1.0f) : 0.0f; }
inline uint32_t& mended() { static uint32_t count = 0; return count; }  // values put right since the start
STICKS_HOT void mend(float* p, int n) {
  uint32_t bad = 0;
  for (int k = 0; k < n; k++) if (!meant(p[k])) { p[k] = 0.0f; bad++; }
  if (bad) mended() += bad;
}

// The effect at o seconds after the reference instant, written over out (r, g, b per LED, 0..1).
// Returns the light the effect would draw at full brightness: the sum over LEDs and colours of
// v * v, v being the value before the brightness setting, capped at 1 (see fullDemand below).
STICKS_HOT float paintEffect(const Look& L, float o, int n, float* out) {
  fx::Ctx c = L.c;
  const float shift = L.together ? o : o - L.centre;
  if (shift != 0.0f) c.t += shift * (L.together ? L.sharedRate : L.ownRate);
  if (o != 0.0f) {                // Living Day's clock and celebration: at this picture's own instant
    if (c.wall >= 0.0f) { c.wall += o / 60.0f; if (c.wall >= 1440.0f) c.wall -= 1440.0f; else if (c.wall < 0.0f) c.wall += 1440.0f; }
    if (c.cel >= 0.0f) c.cel += o;
    if (c.tick >= 0.0f) { c.tick += o; if (c.tick >= 4096.0f) c.tick -= 4096.0f; else if (c.tick < 0.0f) c.tick += 4096.0f; }
  }
  for (int i = 0; i < 4; i++) {
    float a = L.age[i];
    if (o != 0.0f) { a += o; if (a < 0.0f) a = 0.0f; }   // a beat cannot be heard in the future
    c.ba[i] = cap99(a);
  }
  float sw = 1.0f;                // the beat's swell, 1 when there is none
  if (L.swell) {
    float age = c.ba[0];
    float shape = age < 0.04f ? age / 0.04f : expf(-(age - 0.04f) * 5.0f);
    sw = 0.45f + 0.55f * c.bl[0] * shape;
  }
  const float level = L.gain * sw;
  if (L.test) {
    for (int i = 0; i < n; i++) {
      float y = (i + .5f) / n;
      bool gap = ((L.testBands & 1) && fabsf(y - .76f) < .049f)
              || ((L.testBands & 2) && fabsf(y - .50f) < .049f)
              || ((L.testBands & 4) && fabsf(y - .24f) < .049f);
      for (int k=0; k<3; k++) out[i*3+k] = gap ? 0 : L.testRgb[k] * (L.testBands ? .46f : .85f);
    }
    return 0.0f;
  }
  // Off (0.9.47): at no brightness the effect is not worked out at all. Dark is then dark whatever
  // the effect would have done, and a stick that is off does none of the work. (!(level > 0): a
  // brightness that is not a number is dark too.)
  if (!(level > 0.0f)) {
    for (int k = 0; k < n * 3; k++) out[k] = 0.0f;
    return 0.0f;
  }
  // the per-frame values of each effect, worked out once for this picture: a V2 effect's take up to
  // QN floats (src/fx2.h). On the heap, taken once: static memory is full, and they are too big for
  // the stack. One task paints, one picture at a time. Should the heap ever refuse them, a V2 effect
  // draws dark (it has no values), and the others work them out for each pixel as before.
  static float* qa = nullptr;
  static float* qb = nullptr;
  if (!qa) qa = (float*)malloc(sizeof(float) * fx::QN);
  if (!qb) qb = (float*)malloc(sizeof(float) * fx::QN);
  c.n = n;
  fx::Ctx ca = c, cb = c;
  ca.q = cb.q = nullptr;
  if (L.cur->prep && qa) { L.cur->prep(ca, qa); ca.q = qa; }
  if (L.mix < 1 && L.prev->prep && qb) { L.prev->prep(cb, qb); cb.q = qb; }
  // a V2 effect is drawn at its stick's level: 1, but lower on a 6 ft stick, whose supply would not
  // carry every V2 picture at full (src/fx2.h); the light below is then what the stick really draws
  const float lv2 = fx::v2::stickLevel(n);
  const float la = L.cur->v2 ? lv2 : 1.0f, lb = L.mix < 1 && L.prev->v2 ? lv2 : 1.0f;
  // a long stick paints with the inlined copies (Effect::flat), a short one with the effects as they were
  const fx::Fn fa = c.fast ? L.cur->flat : L.cur->fn;
  const fx::Fn fb = c.fast ? L.prev->flat : L.prev->fn;
  float a[3], b[3];
  const float invN = 1.0f / n;
  float full = 0;
  for (int i = 0; i < n; i++) {
    // where the LED is; a long stick multiplies (a division is a library call on the ESP32)
    float s = c.fast ? (i + 0.5f) * invN : (i + 0.5f) / n;
    fa(s, i, n, ca, a);
    if (la != 1.0f) { a[0] *= la; a[1] *= la; a[2] *= la; }
    if (L.mix < 1) {
      fb(s, i, n, cb, b);
      if (lb != 1.0f) { b[0] *= lb; b[1] *= lb; b[2] *= lb; }
      a[0] = b[0] + (a[0] - b[0]) * L.mix; a[1] = b[1] + (a[1] - b[1]) * L.mix; a[2] = b[2] + (a[2] - b[2]) * L.mix;
    }
    out[i * 3] = a[0] * level; out[i * 3 + 1] = a[1] * level; out[i * 3 + 2] = a[2] * level;
    for (int k = 0; k < 3; k++) { float v = a[k] * sw; v = v < 1.0f ? v : 1.0f; full += v * v; }
  }
  return full;
}

// What a frame would draw at full brightness, for the power limit: the frame's own light
// (frameSum, the sum of v * v over the frame as sent) plus what the brightness setting took off
// the effect (effectFull from paintEffect, gain the brightness it was painted at). The limit is
// worked out on this, so it is the same at every brightness, and the brightness then dims what
// the limit lets through: 70 % is always less light than 100 %, also when the supply is the
// limit. At full brightness it is the frame's own light, as before (0.9.13).
inline float fullDemand(float frameSum, float effectFull, float gain) {
  const float g = gain < 0.0f ? 0.0f : (gain > 1.0f ? 1.0f : gain);
  return frameSum + (1.0f - g * g) * effectFull;
}

// The cue, added over out.
STICKS_HOT void paintCue(const Look& L, float o, int n, float* out) {
  if (L.cue < 0) return;
  float e = L.cueE;
  if (o != 0.0f) e += o;
  if (e < 0) return;
  const float pop = L.cue == 3 ? fx::cuePop(e) : 0.0f;   // the same on every pixel
  for (int i = 0; i < n; i++) fx::cuePaint(L.cue, e, L.c.fast ? fx::approx::div(i + 0.5f, (float)n) : (i + 0.5f) / n, L.cueIdx, L.cueGn, L.cueRgb, &out[i * 3], pop, L.c.fast);
}

// The comet, added over out.
STICKS_HOT void paintComet(const Look& L, float o, int n, float* out) {
  if (!L.cometOn) return;
  float comet = L.comet;
  if (o != L.centre) comet += COMET_SPEED * (o - L.centre);
  const float tail = 0.34f;
  const bool fast = L.c.fast;   // a long stick divides inline (fx::approx::div: the same bits)
  for (int i = 0; i < n; i++) {
    float d = comet - (fast ? fx::approx::div(i + 0.5f, (float)n) : (i + 0.5f) / n);
    // joining: the stick is dark above the comet, so the effect arrives behind it
    if (L.cometJoined && d < 0) { out[i * 3] = out[i * 3 + 1] = out[i * 3 + 2] = 0; continue; }
    if (d < 0 || d > tail) continue;
    float w = 1 - (fast ? fx::approx::div(d, tail) : d / tail);
    w = w * w * w * 1.25f;
    float hot = d < 0.03f ? (1 - (fast ? fx::approx::div(d, 0.03f) : d / 0.03f)) * 0.9f : 0;
    // the app's comet is warm white; the joined one keeps the cyan of the light that looked for the Wi-Fi
    if (L.cometJoined) { out[i * 3] += hot * 0.5f; out[i * 3 + 1] += 0.75f * w + hot * 0.9f; out[i * 3 + 2] += w + hot; }
    else { out[i * 3] += w + hot; out[i * 3 + 1] += 0.85f * w + hot; out[i * 3 + 2] += 0.6f * w + hot; }
  }
}

inline float paint(const Look& L, float o, int n, float* out) {
  const float full = paintEffect(L, o, n, out);
  paintCue(L, o, n, out);
  paintComet(L, o, n, out);
  mend(out, n * 3);               // before a blur squares it or anything is drawn over it
  return full;
}

// out = sqrt(acc / K), the square root inlined (a call per LED colour is costly on the ESP32).
// Only a long stick blurs, so the quick square root (to about 3e-7) is used; zero stays zero.
STICKS_HOT STICKS_FLATTEN void rootMean(int K, int n, const float* acc, float* out) {
  const float inv = 1.0f / K;
  for (int k = 0; k < n * 3; k++) out[k] = fx::approx::sqrt(acc[k] * inv);
}

// One frame as the eye sees it over `window` seconds centred on the frame's own instant: K
// pictures spread evenly across the window, their light averaged. The strip shows a value v as
// light v * v (gamma 2, in lights.cpp), so the light is what is averaged, and the average is
// turned back into a value. Each picture is capped at 1 first, as the strip would cap it.
// `acc` holds n * 3 floats. K = 1 is the one picture at the centre. Returns the effect's light at
// full brightness (paintEffect), averaged over the pictures.
inline float render(const Look& L, int K, float window, int n, float* out, float* acc) {
  if (K <= 1) return paint(L, L.centre, n, out);
  float full = 0;
  for (int j = 0; j < K; j++) {
    const float o = L.centre + window * ((j + 0.5f) / K - 0.5f);
    full += paint(L, o, n, out);
    for (int k = 0; k < n * 3; k++) {
      float v = out[k] < 1.0f ? out[k] : 1.0f;
      acc[k] = j ? acc[k] + v * v : v * v;
    }
  }
  rootMean(K, n, acc, out);
  return full / K;
}

}  // namespace compose

#endif  // STICKS_COMPOSE_H
