// The effects exactly as firmware 0.9.8 drew them (src/effects.h at that version), kept as the
// reference that a short stick's output must still match bit for bit. Namespace renamed to fx098.
// Generated from git: do not edit.
// The thirty-three light effects, ported from app/web/js/effects.js.
//
// Each effect is a per-pixel color function. The app previews the JavaScript
// version; this is the version that runs on the stick. The two are compared
// by firmware/test/effects/run.sh, so keep them in step.
//
//   s    position along the strip, 0 = bottom, 1 = top
//   i    pixel index, n = pixel count
//   c    effect context (see Ctx)
//   out  r, g, b in 0..1 (hot pixels may exceed 1 slightly)
//
// Header only, no Arduino includes. Uses single-precision math throughout
// because the ESP32 has a single-precision FPU and no double hardware.

#ifndef STICKS_EFFECTS_098_H
#define STICKS_EFFECTS_098_H

#include <math.h>
#include <stdint.h>
#include <string.h>

namespace fx098 {

struct Ctx {
  float t;        // effect time in seconds
  int k;          // stick number, 0-based
  float gx;       // 0..1 position of this stick in the line
  int gn;         // how many sticks are in the line (at least 1)
  bool hasColor;  // false = "auto" (cycle the party palette)
  float color[3]; // used when hasColor
  bool reduced;   // calmer variant
  int bn;         // how many beats have been heard so far (counts up; 0 = none yet)
  float ba[4];    // seconds since each of the last four beats, newest first; 99 when there is none
  float bl[4];    // how strong each of those beats was, 0..1
};

typedef void (*Fn)(float s, int i, int n, const Ctx& c, float out[3]);
struct Effect { const char* id; const char* name; Fn fn; bool audio; };  // audio: one of the music effects

static const int COUNT = 34;

// ---------------------------------------------------------------- helpers

static const float TAU = 6.28318530717958647692f;
static const float PI_F = 3.14159265358979323846f;
static const float STEP = 1.0f / 6.0f;  // one palette entry, as a cycle fraction

inline float clamp(float v, float a = 0.0f, float b = 1.0f) {
  return v < a ? a : (v > b ? b : v);
}

inline float frac(float v) { return v - floorf(v); }

// Integer hash to [0,1). The 32-bit arithmetic matches the JavaScript
// (Math.imul and unsigned shifts). The final scale keeps the top 24 bits so
// the result is exact in float and always below 1.
inline float hash(int32_t a, int32_t b = 0, int32_t c = 0) {
  uint32_t h = ((uint32_t)a * 374761393u) ^
               (((uint32_t)b + 0x9e37u) * 668265263u) ^
               (((uint32_t)c + 0x85ebu) * 2246822519u);
  h = (h ^ (h >> 13)) * 1274126177u;
  h ^= h >> 16;
  return (float)(h >> 8) * (1.0f / 16777216.0f);
}

// How many LEDs make one dot, so dots are about the same real size on a short and a long stick;
// 4 ft sticks keep 1, 6 ft sticks get 2. Effects tied to the pixel index use i / grain(n).
inline int32_t grain(int n) {
  const int32_t g = (int32_t)(((int64_t)n * 2 + 519) / 1040);  // round(n / 520), halves down: 780 -> 1, 781 -> 2
  return g < 1 ? 1 : g;
}

// Smooth value noise on an integer lattice.
inline float noise2(float x, float y) {
  const float fx = floorf(x), fy = floorf(y);
  const int32_t xi = (int32_t)fx, yi = (int32_t)fy;
  const float xf = x - fx, yf = y - fy;
  const float u = xf * xf * (3.0f - 2.0f * xf);
  const float v = yf * yf * (3.0f - 2.0f * yf);
  const float a = hash(xi, yi, 7), b = hash(xi + 1, yi, 7);
  const float c = hash(xi, yi + 1, 7), d = hash(xi + 1, yi + 1, 7);
  return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
}

inline void hsv(float h, float s, float v, float out[3]) {
  h = frac(h) * 6.0f;
  const int i = (int)floorf(h);
  const float f = h - (float)i;
  const float p = v * (1.0f - s);
  const float q = v * (1.0f - s * f);
  const float t = v * (1.0f - s * (1.0f - f));
  switch (i) {
    case 0: out[0] = v; out[1] = t; out[2] = p; break;
    case 1: out[0] = q; out[1] = v; out[2] = p; break;
    case 2: out[0] = p; out[1] = v; out[2] = t; break;
    case 3: out[0] = p; out[1] = q; out[2] = v; break;
    case 4: out[0] = t; out[1] = p; out[2] = v; break;
    default: out[0] = v; out[1] = p; out[2] = q;
  }
}

// Party palette, used as light. Same values and order as PALETTE in the JS.
static const char* const PALETTE_IDS[6] = {
  "pink", "yellow", "cyan", "lime", "orange", "violet"
};
static const float P[6][3] = {
  {1.0f, 0.08f, 0.5f},
  {1.0f, 0.78f, 0.02f},
  {0.0f, 0.75f, 1.0f},
  {0.45f, 1.0f, 0.06f},
  {1.0f, 0.38f, 0.0f},
  {0.55f, 0.18f, 1.0f},
};

// Smoothly cycles through the palette; x in [0,1) is one full cycle.
inline void autoColor(float x, float out[3]) {
  const float y = frac(x) * 6.0f;
  int i = (int)floorf(y);
  float f = y - (float)i;
  // In float, frac() of a tiny negative number can round up to exactly 1.
  // That lands on palette entry 6, which is entry 0 with no blend.
  if (i >= 6) i = 0;
  f = f * f * (3.0f - 2.0f * f);
  const float* a = P[i];
  const float* b = P[(i + 1) % 6];
  out[0] = a[0] + (b[0] - a[0]) * f;
  out[1] = a[1] + (b[1] - a[1]) * f;
  out[2] = a[2] + (b[2] - a[2]) * f;
}

// The effect's main color: the chosen one, or the palette at position x.
inline void base(const Ctx& c, float x, float out[3]) {
  if (c.hasColor) {
    out[0] = c.color[0]; out[1] = c.color[1]; out[2] = c.color[2];
  } else {
    autoColor(x, out);
  }
}

inline void put(float out[3], const float col[3], float v) {
  out[0] = col[0] * v; out[1] = col[1] * v; out[2] = col[2] * v;
}

inline void addWhite(float out[3], float w) {
  out[0] += w; out[1] += w; out[2] += w;
}

// ---------------------------------------------------------------- effects

namespace detail {

inline void rainbow(float s, int, int, const Ctx& c, float out[3]) {
  if (c.hasColor) {
    const float v = 0.35f + 0.65f * (0.5f + 0.5f * sinf(TAU * (s * 1.2f + c.gx * 0.8f - c.t * 0.25f)));
    put(out, c.color, v);
    return;
  }
  hsv(s * 0.55f + c.gx * 0.45f - c.t * 0.11f, 1.0f, 1.0f, out);
}

inline void comet(float s, int, int, const Ctx& c, float out[3]) {
  const float x = c.t / 2.4f - c.gx * 0.22f;
  const float cyc = floorf(x), ph = x - cyc;
  const float head = ph * 1.42f - 0.1f;
  const float d = head - s;
  float A[3];
  base(c, cyc * STEP + 0.01f, A);
  float v = 0.025f;
  if (d >= 0.0f && d < 0.42f) { const float q = 1.0f - d / 0.42f; v += q * q * q; }
  put(out, A, v);
  if (d >= 0.0f && d < 0.025f) addWhite(out, (1.0f - d / 0.025f) * 0.75f);
}

inline void sparkle(float s, int i0, int n, const Ctx& c, float out[3]) {
  (void)s;
  const int32_t i = i0 / grain(n);
  const float rate = c.reduced ? 0.7f : 1.5f;
  const float x = c.t * rate + hash(i, c.k, 11) * 7.0f;
  const float fl = floorf(x), ph = x - fl;
  const int32_t slot = (int32_t)fl;
  float A[3], B[3];
  base(c, 0.55f + c.t * 0.015f, A);
  put(out, A, 0.035f);
  if (hash(i, c.k, slot) > 0.88f) {
    const float e = powf(1.0f - ph, 2.4f);
    if (!c.hasColor) autoColor(hash(i, slot, 3), B);
    else { B[0] = A[0]; B[1] = A[1]; B[2] = A[2]; }
    out[0] += B[0] * e; out[1] += B[1] * e; out[2] += B[2] * e;
    addWhite(out, e * 0.45f);
  }
}

inline void breathe(float s, int, int, const Ctx& c, float out[3]) {
  const float ph = c.t * 0.2f - c.gx * 0.3f;
  const float v = powf(0.5f - 0.5f * cosf(TAU * ph), 1.7f);
  float A[3];
  base(c, floorf(ph) * STEP + 0.02f, A);
  put(out, A, 0.04f + 0.96f * v * (0.8f + 0.2f * s));
}

inline void wipe(float s, int, int, const Ctx& c, float out[3]) {
  const float x = c.t * 0.3f + c.gx * 0.3f;
  const float fl = floorf(x), ph = x - fl;
  const int32_t cyc = (int32_t)fl;
  const float front = ph * 1.12f;
  float n0, n1, n2;  // color behind the front (new)
  float o0, o1, o2;  // color ahead of the front (old)
  if (c.hasColor) {
    const bool on = (cyc & 1) == 0;
    const float a = on ? 1.0f : 0.03f, b = on ? 0.03f : 1.0f;
    n0 = c.color[0] * a; n1 = c.color[1] * a; n2 = c.color[2] * a;
    o0 = c.color[0] * b; o1 = c.color[1] * b; o2 = c.color[2] * b;
  } else {
    // Wrap into 0..5 for negative cycles as well.
    const float* p1 = P[((cyc % 6) + 6) % 6];
    const float* p0 = P[(((cyc - 1) % 6) + 6) % 6];
    n0 = p1[0]; n1 = p1[1]; n2 = p1[2];
    o0 = p0[0]; o1 = p0[1]; o2 = p0[2];
  }
  const float e = clamp((front - s) / 0.03f + 0.5f);
  out[0] = o0 + (n0 - o0) * e;
  out[1] = o1 + (n1 - o1) * e;
  out[2] = o2 + (n2 - o2) * e;
  const float d = (s - front) / 0.014f;
  addWhite(out, 0.6f * expf(-d * d));
}

inline void fire(float s, int, int, const Ctx& c, float out[3]) {
  const float kf = (float)c.k;
  const float nz = noise2(s * 5.5f - c.t * 1.7f, kf * 3.1f + c.gx * 2.0f + c.t * 0.3f) * 0.65f +
                   noise2(s * 13.0f - c.t * 3.2f, kf * 5.7f + 40.0f) * 0.35f;
  const float h = clamp(nz * 1.45f - s * 1.05f + 0.12f);
  if (c.hasColor) {
    if (h < 0.65f) {
      put(out, c.color, powf(h / 0.65f, 1.4f));
    } else {
      put(out, c.color, 1.0f);
      addWhite(out, (h - 0.65f) * 1.4f);
    }
    return;
  }
  out[0] = clamp(h * 2.3f);
  out[1] = powf(clamp(h * 2.3f - 0.85f), 1.3f) * 0.75f;
  out[2] = clamp(h * 2.3f - 1.75f) * 0.6f;
}

inline void pulse(float, int, int, const Ctx& c, float out[3]) {
  // 0.9 pulses per effect-second; the speed slider caps at 2.5x, so at most 2.25 Hz.
  const float x = c.t * (c.reduced ? 0.45f : 0.9f);
  const float cyc = floorf(x), ph = x - cyc;
  const float env = ph < 0.1f ? sinf((ph / 0.1f) * PI_F * 0.5f)
                              : expf(-(ph - 0.1f) * 4.2f);
  float A[3];
  base(c, cyc * STEP, A);
  put(out, A, 0.03f + 0.97f * env);
}

inline void chase(float, int i, int n, const Ctx& c, float out[3]) {
  const float x = (float)(i / grain(n)) / 9.0f - c.t * 1.3f - c.gx * 0.8f;
  const float fl = floorf(x), ph = x - fl;
  const int32_t seg = (int32_t)fl;
  const float v = powf(0.5f + 0.5f * cosf(TAU * ph), 5.0f);
  const bool odd = (seg & 1) != 0;
  if (c.hasColor) {
    put(out, c.color, v);
    if (odd) {
      out[0] = out[0] * 0.5f + v * 0.45f;
      out[1] = out[1] * 0.5f + v * 0.45f;
      out[2] = out[2] * 0.5f + v * 0.45f;
    }
  } else {
    float A[3];
    autoColor(c.t * 0.02f + (odd ? 0.5f : 0.0f), A);
    put(out, A, v);
  }
}

inline void wave(float s, int, int, const Ctx& c, float out[3]) {
  const float ph = c.gx * 0.9f - c.t * 0.28f;
  const float y = 0.5f + 0.34f * sinf(TAU * ph);
  const float d = (s - y) / 0.1f;
  const float v = expf(-d * d);
  float A[3];
  base(c, c.gx * 0.5f + c.t * 0.03f, A);
  put(out, A, v + (s < y ? 0.06f : 0.0f));
  addWhite(out, 0.3f * expf(-d * d * 9.0f));
}

inline void scanner(float s, int, int, const Ctx& c, float out[3]) {
  const float w = c.t * 1.25f + c.gx * 2.4f;
  const float pos = 0.5f + 0.46f * sinf(w);
  const float vel = cosf(w);
  const float d = s - pos;
  float v = expf(-(d / 0.035f) * (d / 0.035f));
  if (d * vel < 0.0f) v += expf(-fabsf(d) / 0.08f) * 0.55f;
  float A[3];
  base(c, c.gx * 0.35f + c.t * 0.02f, A);
  put(out, A, v + 0.02f);
}

inline void plasma(float s, int, int, const Ctx& c, float out[3]) {
  const float t = c.t;
  const float v1 = sinf(s * 9.0f + t * 0.9f) + sinf(c.gx * 7.0f - t * 0.6f) +
                   sinf((s * 1.3f + c.gx) * 6.0f + t * 0.45f);
  const float val = 0.3f + 0.7f * (0.5f + 0.5f * sinf(v1 * 2.2f));
  if (c.hasColor) { put(out, c.color, val); return; }
  hsv(v1 * 0.09f + t * 0.025f, 0.95f, val, out);
}

inline void confetti(float, int i, int n, const Ctx& c, float out[3]) {
  const int32_t blk = (i / grain(n)) / 6;
  const float x = c.t * 0.8f + hash(blk, c.k, 5) * 4.0f;
  const float fl = floorf(x), ph = x - fl;
  const int32_t slot = (int32_t)fl;
  if (hash(blk, c.k, slot) > 0.45f) {
    const float sn = sinf(PI_F * ph);
    const float env = sn * sn;
    if (c.hasColor) {
      const float wm = hash(blk, slot, 2) * 0.5f;
      put(out, c.color, env * (1.0f - wm));
      addWhite(out, env * wm);
    } else {
      int idx = (int)(hash(blk, slot, 9) * 6.0f);
      if (idx > 5) idx = 5;
      put(out, P[idx], env);
    }
  } else {
    out[0] = out[1] = out[2] = 0.015f;
  }
}

// The next four travel from stick to stick. They use the stick's place in the line (gx) and the
// number of sticks (gn); with one stick they still run, on that stick alone.

inline void relay(float s, int, int, const Ctx& c, float out[3]) {
  float A[3];
  const int gn = c.gn > 1 ? c.gn : 1;
  const int idx = (int)floorf(c.gx * (float)(gn - 1) + 0.5f);
  const float span = gn < 3 ? 3.0f : (float)gn;  // never fewer than three steps, so one stick cannot flash fast
  const float y = c.t * (c.reduced ? 1.0f : 2.0f) / span - ((float)idx + 0.5f) / span + 0.5f;
  const float m = floorf(y);
  const float u = (y - m - 0.5f) * span;         // steps since the light was centred on this stick
  const float v = expf(-u * u * 3.2f);
  base(c, m * STEP + 0.02f, A);
  put(out, A, 0.03f + 0.97f * v);
  const float d = (s - (u + 0.5f)) / 0.06f;      // a bright edge runs up the stick as the light passes
  addWhite(out, 0.5f * v * expf(-d * d));
}

inline void snake(float s, int, int, const Ctx& c, float out[3]) {
  float A[3];
  const int gn = c.gn > 1 ? c.gn : 1;
  const int idx = (int)floorf(c.gx * (float)(gn - 1) + 0.5f);
  const float coord = (float)idx + ((idx & 1) != 0 ? 1.0f - s : s);  // up one stick, down the next
  const float y = (c.t * 1.1f - coord) / (float)gn;
  const float lap = floorf(y);
  const float d = (y - lap) * (float)gn;         // how far behind the head, in sticks
  base(c, lap * STEP + 0.03f, A);
  float v = 0.02f;
  if (d < 0.7f) { const float k = 1.0f - d / 0.7f; v += k * k * k; }
  put(out, A, v);
  if (d < 0.03f) addWhite(out, (1.0f - d / 0.03f) * 0.7f);
}

inline void pingpong(float s, int, int, const Ctx& c, float out[3]) {
  float A[3];
  const int gn = c.gn > 1 ? c.gn : 1;
  const float dx = (c.gx - (0.5f - 0.5f * cosf(c.t * 0.9f))) * (float)(gn - 1);
  const float dy = (s - (0.1f + 0.8f * fabsf(sinf(c.t * 2.7f)))) / 0.08f;
  const float near = expf(-dx * dx * 1.6f);
  base(c, c.t * 0.03f, A);
  put(out, A, 0.02f + near * expf(-dy * dy));
  addWhite(out, 0.35f * near * expf(-dy * dy * 6.0f));
}

inline void ripple(float s, int, int, const Ctx& c, float out[3]) {
  float A[3];
  const float x = (c.gx - 0.5f) * 1.3f, y = s - 0.5f;
  const float r = sqrtf(x * x + y * y);          // distance from the middle of the line
  const float w = 0.5f + 0.5f * cosf(TAU * (r * 2.4f - c.t * 0.45f));
  const float v = w * w * w * w * (1.0f - 0.45f * r);
  base(c, c.t * 0.03f - r * 0.35f, A);
  put(out, A, 0.03f + v);
  addWhite(out, 0.25f * v * v * v);
}

inline void rain(float s, int, int, const Ctx& c, float out[3]) {
  out[0] = out[1] = out[2] = 0.012f;
  for (int j = 0; j < 4; j++) {
    const float x = c.t * (0.45f + 0.35f * hash(j, c.k, 21)) + hash(j, c.k, 22) * 5.0f;
    const float cyc = floorf(x);
    const float d = s - (1.15f - (x - cyc) * 1.45f);  // above the falling head
    if (d < 0.0f || d >= 0.2f) continue;
    const float e = 1.0f - d / 0.2f;
    const float* col = c.color;
    if (!c.hasColor) {
      int idx = (int)(hash(j, (int32_t)cyc, c.k + 31) * 6.0f);
      if (idx > 5) idx = 5;
      col = P[idx];
    }
    out[0] += col[0] * e * e; out[1] += col[1] * e * e; out[2] += col[2] * e * e;
    if (d < 0.02f) addWhite(out, (1.0f - d / 0.02f) * 0.6f);
  }
}

inline void aurora(float s, int, int, const Ctx& c, float out[3]) {
  const float kf = (float)c.k;
  const float a = noise2(s * 3.0f - c.t * 0.18f, kf * 2.3f + c.gx * 1.5f + c.t * 0.07f);
  const float b = noise2(s * 1.6f + c.t * 0.09f, c.gx * 2.0f + 11.5f);
  float v = clamp(a * 1.5f - 0.2f);
  v = 0.04f + 0.96f * v * v * (3.0f - 2.0f * v);
  if (c.hasColor) { put(out, c.color, v); addWhite(out, 0.15f * v * b); return; }
  hsv(0.3f + 0.45f * b, 0.9f, v, out);           // green through cyan to violet
}

// Eight blocks fall one at a time and pile up from the bottom; the full stick holds, then fades.
inline void stack(float s, int, int, const Ctx& c, float out[3]) {
  const float x = c.t * 1.2f + c.gx * 2.0f;
  const float cycf = floorf(x / 10.0f);
  const int cyc = (int)cycf;
  float u = x - cycf * 10.0f;
  if (u < 0.0f) u = 0.0f;
  int blk = (int)floorf(s * 8.0f);
  if (blk > 7) blk = 7;
  const float edge = s * 8.0f - (float)blk > 0.86f ? 0.25f : 1.0f;  // a dim line between blocks
  float lit = 0.0f;
  int which = blk;
  if (u >= 8.0f) {
    lit = (u < 9.0f ? 1.0f : 10.0f - u) * edge;
  } else {
    const float bf = floorf(u), ph = u - bf;
    const int b = (int)bf;
    if (blk < b) {
      lit = edge;
    } else {
      const float low = 1.0f - ph * ph * (1.0f - bf / 8.0f);  // bottom of the falling block
      if (s >= low && s < low + 0.125f) { lit = 1.0f; which = b; }
    }
  }
  if (lit <= 0.0f) { out[0] = out[1] = out[2] = 0.015f; return; }
  if (c.hasColor) put(out, c.color, lit * ((which & 1) != 0 ? 0.55f : 1.0f));
  else put(out, P[(((which + cyc) % 6) + 6) % 6], lit);
}

inline void stripes(float s, int, int, const Ctx& c, float out[3]) {
  float A[3], B[3];
  const float x = s * 5.0f + c.gx * 0.5f - c.t * 0.5f;
  const float e = clamp((fabsf(x - floorf(x) - 0.5f) - 0.25f) / 0.05f + 0.5f);
  base(c, c.t * 0.02f + c.gx * 0.1f, A);
  if (c.hasColor) put(B, c.color, 0.1f); else autoColor(c.t * 0.02f + c.gx * 0.1f + 0.5f, B);
  out[0] = B[0] + (A[0] - B[0]) * e; out[1] = B[1] + (A[1] - B[1]) * e; out[2] = B[2] + (A[2] - B[2]) * e;
}

// ---- the holiday set: slow scenes to leave on in low light. Each has its own colors, so the
// color setting does not change them.

static const float HARVEST[4][3] = {{0.5f, 0.03f, 0.0f}, {1.0f, 0.26f, 0.0f}, {1.0f, 0.5f, 0.03f}, {1.0f, 0.7f, 0.1f}};
static const float SPOOKY[3][3] = {{0.42f, 0.0f, 0.9f}, {0.1f, 0.0f, 0.22f}, {1.0f, 0.3f, 0.0f}};
static const float ROSES[4][3] = {{0.7f, 0.0f, 0.04f}, {1.0f, 0.06f, 0.32f}, {1.0f, 0.4f, 0.55f}, {0.75f, 0.0f, 0.55f}};

// x in 0..1 runs from the first color to the last; count is how many colors.
inline void ramp(const float pal[][3], int count, float x, float out[3]) {
  const float y = clamp(x) * (float)(count - 1);
  int j = (int)floorf(y);
  if (j > count - 2) j = count - 2;
  float f = y - (float)j;
  f = f * f * (3.0f - 2.0f * f);
  const float* a = pal[j];
  const float* b = pal[j + 1];
  out[0] = a[0] + (b[0] - a[0]) * f; out[1] = a[1] + (b[1] - a[1]) * f; out[2] = a[2] + (b[2] - a[2]) * f;
}

// Spreads noise, which bunches around the middle, over the whole 0..1 range.
inline float soft(float a) { const float v = clamp(a * 1.6f - 0.3f); return v * v * (3.0f - 2.0f * v); }

inline void thanksgiving(float s, int, int, const Ctx& c, float out[3]) {
  float A[3];
  const float kf = (float)c.k;
  const float a = noise2(s * 1.6f - c.t * 0.05f, kf * 2.3f + c.gx * 1.5f + c.t * 0.03f);
  const float b = noise2(s * 2.4f + c.t * 0.04f, c.gx * 2.0f + kf * 1.3f + 5.5f);
  ramp(HARVEST, 4, soft(a), A);
  put(out, A, 0.4f + 0.6f * soft(b));
}

inline void candle(float s, int, int, const Ctx& c, float out[3]) {
  const float kf = (float)c.k;
  const float f = 0.62f + 0.26f * noise2(c.t * 0.9f, kf * 7.1f + 3.0f) + 0.12f * noise2(c.t * 2.3f, kf * 3.3f + 9.0f);
  const float sh = 0.7f + 0.3f * noise2(s * 3.0f - c.t * 0.35f, kf * 5.7f + 40.0f);
  const float v = f * sh;
  out[0] = v; out[1] = v * (0.36f + 0.14f * f); out[2] = v * 0.06f;
}

inline void halloween(float s, int, int, const Ctx& c, float out[3]) {
  float A[3];
  const float kf = (float)c.k;
  const float a = noise2(s * 1.8f - c.t * 0.06f, kf * 2.3f + c.gx * 1.5f + c.t * 0.035f);
  const float b = noise2(s * 2.6f + c.t * 0.05f, c.gx * 2.0f + kf * 1.3f + 5.5f);
  const float g = noise2(s * 2.0f + c.t * 0.11f, c.gx * 3.0f + kf * 1.7f + 30.0f);
  ramp(SPOOKY, 3, soft(a), A);
  put(out, A, 0.35f + 0.65f * soft(b));
  if (g > 0.7f) { const float w = (g - 0.7f) * 2.2f; out[0] += 0.15f * w; out[1] += 0.9f * w; out[2] += 0.04f * w; }
}

inline void christmas(float s, int i0, int n, const Ctx& c, float out[3]) {
  const int32_t i = i0 / grain(n);
  const float x = s * 2.5f + c.gx * 0.5f - c.t * 0.05f;
  const float e = clamp((fabsf(x - floorf(x) - 0.5f) - 0.25f) / 0.2f + 0.5f);
  const float m = e * e * (3.0f - 2.0f * e);
  const float v = 0.7f + 0.3f * noise2(s * 3.0f + c.t * 0.06f, (float)c.k * 1.9f + 12.0f);
  out[0] = (0.02f + 0.98f * m) * v; out[1] = (0.62f - 0.6f * m) * v; out[2] = (0.07f - 0.05f * m) * v;
  const float y = c.t * 0.25f + hash(i, c.k, 41) * 8.0f;
  const float slotf = floorf(y);
  if (hash(i, c.k + 57, (int32_t)slotf) > 0.9f) {
    float w = sinf(PI_F * (y - slotf));
    w = w * w * 0.8f;
    out[0] += w; out[1] += w * 0.8f; out[2] += w * 0.5f;
  }
}

inline void snow(float s, int, int, const Ctx& c, float out[3]) {
  const float v = 0.6f + 0.4f * noise2(s * 2.0f + c.t * 0.05f, (float)c.k * 2.1f + c.gx * 1.5f + 8.0f);
  out[0] = 0.02f * v; out[1] = 0.05f * v; out[2] = 0.24f * v;
  for (int j = 0; j < 5; j++) {
    const float x = c.t * (0.06f + 0.05f * hash(j, c.k, 61)) + hash(j, c.k, 62) * 5.0f;
    const float cycf = floorf(x);
    const float d = (s - (1.1f - (x - cycf) * 1.2f)) / 0.022f;
    if (d < -3.0f || d > 3.0f) continue;
    const float e = expf(-d * d) * (0.55f + 0.45f * hash(j, (int32_t)cycf, c.k + 63));
    out[0] += 0.8f * e; out[1] += 0.9f * e; out[2] += e;
  }
}

inline void valentine(float s, int, int, const Ctx& c, float out[3]) {
  float A[3];
  const float kf = (float)c.k;
  const float a = noise2(s * 1.6f - c.t * 0.05f, kf * 2.3f + c.gx * 1.5f + c.t * 0.03f);
  const float b = noise2(s * 2.4f + c.t * 0.04f, c.gx * 2.0f + kf * 1.3f + 5.5f);
  ramp(ROSES, 4, soft(a), A);
  const float swell = 0.75f + 0.25f * sinf(TAU * (c.t * 0.1f - c.gx * 0.3f - s * 0.3f));
  put(out, A, (0.45f + 0.55f * soft(b)) * swell);
}

inline void newyear(float s, int, int, const Ctx& c, float out[3]) {
  const float v = 0.16f + 0.2f * noise2(s * 4.0f - c.t * 0.25f, (float)c.k * 3.1f + c.gx * 2.0f);
  out[0] = v; out[1] = v * 0.6f; out[2] = v * 0.1f;
  for (int j = 0; j < 6; j++) {
    const float x = c.t * (0.08f + 0.07f * hash(j, c.k, 71)) + hash(j, c.k, 72) * 5.0f;
    const float cycf = floorf(x);
    const float d = (s - (-0.1f + (x - cycf) * 1.2f)) / 0.018f;
    if (d < -3.0f || d > 3.0f) continue;
    const float e = expf(-d * d) * (0.5f + 0.5f * hash(j, (int32_t)cycf, c.k + 73));
    out[0] += e; out[1] += 0.85f * e; out[2] += 0.55f * e;
  }
}

// ---- the music set: driven by the beats the listening stick hears (bn, ba, bl). Shown in the
// app only while Audio is on. With no beat for 2 s each settles into a dim, slow idle look.

static const float HOT[3] = {1.0f, 0.9f, 0.7f};

inline float smooth01(float x) { const float v = clamp(x); return v * v * (3.0f - 2.0f * v); }

// Rises over `rise` seconds, then falls away with time constant `fall`.
inline float beatEnv(float a, float rise, float fall) {
  if (a <= 0.0f) return 0.0f;
  if (a < rise) return smooth01(a / rise);
  return expf(-(a - rise) / fall);
}

inline const float* pal(int b) { return P[((b % 6) + 6) % 6]; }
inline float level(float l) { return 0.45f + 0.55f * clamp(l); }
// 0 while beats are arriving, 1 once the last one is 2 s old.
inline float quiet(float ba0) { return smooth01((ba0 - 1.2f) / 0.8f); }
// The calm look with no beats: dim, drifting slowly.
inline float idleLevel(const Ctx& c, float s) {
  return 0.1f + 0.035f * sinf(TAU * (c.t * 0.12f - c.gx * 0.25f + s * 0.4f));
}

// Color of beat b, blended from the color of beat b - 1 by m.
inline void stepCol(const Ctx& c, int b, float m, float out[3]) {
  if (c.hasColor) { out[0] = c.color[0]; out[1] = c.color[1]; out[2] = c.color[2]; return; }
  const float* a = pal(b - 1);
  const float* d = pal(b);
  out[0] = a[0] + (d[0] - a[0]) * m; out[1] = a[1] + (d[1] - a[1]) * m; out[2] = a[2] + (d[2] - a[2]) * m;
}

inline void blendIdle(const Ctx& c, float q, float out[3]) {
  if (c.hasColor || !(q > 0.0f)) return;
  float M[3];
  autoColor(c.t * 0.02f + c.gx * 0.15f, M);
  out[0] += (M[0] - out[0]) * q; out[1] += (M[1] - out[1]) * q; out[2] += (M[2] - out[2]) * q;
}

// The glow color: the newest beat's, moving to the slow palette cycle when the music stops.
inline void glowCol(const Ctx& c, float ba0, int bn, float out[3]) {
  stepCol(c, bn, smooth01(ba0 / 0.05f), out);
  blendIdle(c, quiet(ba0), out);
}

inline void beatCol(const Ctx& c, int b, float out[3]) {
  const float* p = c.hasColor ? c.color : pal(b);
  out[0] = p[0]; out[1] = p[1]; out[2] = p[2];
}

inline void addCol(float out[3], const float col[3], float v) {
  out[0] += col[0] * v; out[1] += col[1] * v; out[2] += col[2] * v;
}

// Hop: where the second block stands during pair-of-beats p. Each place is a fair step from the last.
static const float TAG_GAP = 0.15f;
inline float tagSpot(int p, int k) {
  return 0.2f + 0.6f * frac(0.31f + (float)(((p % 1000) + 1000) % 1000) * 0.382f + 0.15f * hash(p < 0 ? 0 : p, k, 23));
}

// For showing that the sticks keep time with each other: one comet from the bottom to the top,
// over and over, drawn exactly the same on every stick whatever its place or number.
inline void insync(float s, int, int, const Ctx& c, float out[3]) {
  float A[3];
  const float x = c.t / 2.4f;
  const float cyc = floorf(x), ph = x - cyc;
  const float d = ph * 1.42f - 0.1f - s;
  base(c, cyc * STEP + 0.01f, A);
  float v = 0.025f;
  if (d >= 0.0f && d < 0.42f) { const float k = 1.0f - d / 0.42f; v += k * k * k; }
  put(out, A, v);
  if (d >= 0.0f && d < 0.025f) addWhite(out, (1.0f - d / 0.025f) * 0.75f);
}

// a soft burst from the middle of the stick out to both ends on each beat, over a low glow
inline void thump(float s, int, int, const Ctx& c, float out[3]) {
  float M1[3], M2[3];
  const float q = quiet(c.ba[0]);
  glowCol(c, c.ba[0], c.bn, M1);
  put(out, M1, 0.1f + (idleLevel(c, s) - 0.1f) * q);
  const float d = fabsf(s - 0.5f);
  const float lag = c.gn > 1 ? fabsf(c.gx - 0.5f) * 0.12f : 0.0f;  // middle sticks of the line first
  const float speed = c.reduced ? 0.6f : 1.1f, amp = c.reduced ? 0.45f : 0.9f;
  for (int j = 0; j < 4; j++) {
    const float a = c.ba[j] - lag;
    if (a <= 0.0f || a >= 1.2f) continue;
    const float reach = a * speed * (0.7f + 0.3f * clamp(c.bl[j]));  // a stronger beat travels further
    const float x = (d - reach) / 0.09f;
    const float shape = d < reach ? 0.45f + 0.55f * expf(-x * x) : expf(-x * x);
    beatCol(c, c.bn - j, M2);
    addCol(out, M2, amp * level(c.bl[j]) * beatEnv(a, 0.04f, 0.3f) * (1.0f - a / 1.2f) * shape);
    const float dk = d / 0.06f;                                       // a white-hot core at the middle as it hits
    addWhite(out, (c.reduced ? 0.2f : 0.5f) * level(c.bl[j]) * beatEnv(a, 0.03f, 0.09f) * expf(-dk * dk));
  }
}

// a level bar from the bottom, kicked up by each beat; a brighter cap falls more slowly
inline void meter(float s, int, int, const Ctx& c, float out[3]) {
  float M1[3];
  const float q = quiet(c.ba[0]);
  const float top = c.reduced ? 0.55f : 0.95f, g = c.reduced ? 2.2f : 3.6f, gc = c.reduced ? 0.8f : 1.3f;
  float h = 0.05f + 0.07f * q * (0.85f + 0.15f * sinf(TAU * (c.t * 0.1f + c.gx * 0.3f)));
  float cap = h;
  for (int j = 0; j < 4; j++) {
    const float a = c.ba[j];
    if (a <= 0.0f || a >= 2.0f) continue;
    const float peak = top * (0.35f + 0.65f * clamp(c.bl[j])) * (0.85f + 0.15f * hash(c.bn - j, c.k, 17)) * smooth01(a / 0.05f);
    const float fa = a - 0.06f > 0.0f ? a - 0.06f : 0.0f;
    const float fc = a - 0.3f > 0.0f ? a - 0.3f : 0.0f;
    const float hj = peak - 0.5f * g * fa * fa, cj = peak - 0.5f * gc * fc * fc;
    if (hj > h) h = hj;
    if (cj > cap) cap = cj;
  }
  glowCol(c, c.ba[0], c.bn, M1);
  const float w = clamp(s * s * 0.8f);           // hotter toward the top
  M1[0] += (HOT[0] - M1[0]) * w; M1[1] += (HOT[1] - M1[1]) * w; M1[2] += (HOT[2] - M1[2]) * w;
  const float fill = clamp((h - s) / 0.025f + 0.5f);
  // the bar is cut into fourteen segments, like the lamps of a level meter
  const float seg = 0.72f + 0.28f * smooth01((0.5f - fabsf(frac(s * 14.0f) - 0.5f)) / 0.12f);
  put(out, M1, 0.03f + (c.reduced ? 0.6f : 0.85f) * fill * seg);
  const float de = (s - h) / 0.03f;              // the top of the bar flares as the beat kicks it
  addWhite(out, (c.reduced ? 0.12f : 0.35f) * beatEnv(c.ba[0], 0.03f, 0.15f) * expf(-de * de));
  const float dc = (s - cap) / 0.018f;
  const float cv = 0.55f * expf(-dc * dc);
  addCol(out, M1, cv);
  addWhite(out, cv * 0.45f);
}

// each beat throws a new set of sparkles that twinkle out over about half a second
inline void sparks(float s, int i0, int n, const Ctx& c, float out[3]) {
  const int32_t i = i0 / grain(n);
  float M1[3];
  const float q = quiet(c.ba[0]);
  glowCol(c, c.ba[0], c.bn, M1);
  // the glow behind the sparks lifts with each beat
  const float b0 = 0.05f + (c.reduced ? 0.05f : 0.13f) * beatEnv(c.ba[0], 0.04f, 0.22f) * level(c.bl[0]);
  put(out, M1, b0 + (idleLevel(c, s) - b0) * q);
  const float thr = c.reduced ? 0.9f : 0.8f, thr3 = c.reduced ? 0.96f : 0.9f;
  const int i3 = i / 3;
  for (int j = 0; j < 3; j++) {
    const float a = c.ba[j];
    if (a <= 0.0f || a >= 0.6f) continue;
    const int b = c.bn - j;
    if (hash(i, c.k + 101, b) >= thr) {
      const float h2 = hash(i, b, 7);
      const float life = 0.6f * (0.7f + 0.3f * h2);
      const float f = clamp(1.0f - a / life);
      float e = smooth01(a / 0.035f) * f * f * level(c.bl[j]);
      if (!c.reduced) e *= 0.75f + 0.25f * cosf(a * 38.0f + h2 * 6.0f);
      const float* col = c.color;
      if (!c.hasColor) {
        int idx = (int)(hash(i, b, 9) * 6.0f);
        if (idx > 5) idx = 5;
        col = P[idx];
      }
      addCol(out, col, e);
      addWhite(out, e * 0.3f);
    }
    // fewer, larger embers, three LEDs wide, that go out sooner
    if (hash(i3, c.k + 131, b) >= thr3) {
      const float f3 = clamp(1.0f - a / 0.42f);
      const float e3 = 0.6f * smooth01(a / 0.035f) * f3 * f3 * level(c.bl[j]);
      const float* col3 = c.color;
      if (!c.hasColor) {
        int idx3 = (int)(hash(i3, b, 11) * 6.0f);
        if (idx3 > 5) idx3 = 5;
        col3 = P[idx3];
      }
      addCol(out, col3, e3);
    }
  }
}

// Two blocks play tag. On one beat the first springs across the stick and bumps into the second,
// which rocks back with a spark where they touch; on the next beat the second leaps away to a new
// place, and the first leans after it.
inline void hop(float s, int, int, const Ctx& c, float out[3]) {
  float M1[3], M2[3], A[3], B[3];
  const float a = c.ba[0], q = quiet(a);
  const int bn = c.bn;
  const int p = (int)floorf((float)bn / 2.0f), odd = bn - 2 * p;
  const float T = c.reduced ? 0.35f : 0.2f;
  const float x = clamp(a / T), x1 = x - 1.0f;
  const float m = c.reduced ? smooth01(x) : 1.0f + 2.2f * x1 * x1 * x1 + 1.2f * x1 * x1;  // a little past the mark, then back
  const float mc = clamp(m);
  // where the second block stands in the pair of beats before, in this one, and in the next
  const float hb0 = tagSpot(p - 1, c.k), hb1 = tagSpot(p, c.k), hb2 = tagSpot(p + 1, c.k);
  // the first block stops beside the second, on the side it came from
  const float side = hb0 > hb1 ? 1.0f : -1.0f, sideBefore = tagSpot(p - 2, c.k) > hb0 ? 1.0f : -1.0f;
  const float aPrev = hb0 + sideBefore * TAG_GAP, aNow = hb1 + side * TAG_GAP;
  const float hit = T * 0.7f;                    // when they touch
  float posA, posB, hwA = 0.07f, hwB = 0.07f, old;
  if (!odd) {
    posA = aPrev + (aNow - aPrev) * m; posB = hb1; old = aPrev;
    if (!c.reduced) {
      hwA += 0.07f * sinf(TAU * 0.5f * x) * fabsf(aNow - aPrev);  // it stretches while it travels
      if (a > hit) posB -= side * 0.035f * sinf((a - hit) * 20.0f) * expf(-(a - hit) / 0.18f);  // the bumped one rocks
    }
  } else {
    posB = hb1 + (hb2 - hb1) * m; posA = aNow; old = hb1;
    if (!c.reduced) {
      hwB += 0.07f * sinf(TAU * 0.5f * x) * fabsf(hb2 - hb1);
      posA += (hb2 > aNow ? 1.0f : -1.0f) * 0.02f * beatEnv(a, 0.06f, 0.25f);  // the other leans after it
    }
  }
  // each keeps its own color and takes the next one as it moves
  if (c.hasColor) {
    for (int ch = 0; ch < 3; ch++) { M1[ch] = c.color[ch]; M2[ch] = c.color[ch] + (1.0f - c.color[ch]) * 0.6f; }
  } else {
    const float* ca0 = pal(odd ? p : p - 1); const float* ca1 = pal(p);
    const float* cb0 = pal(p + 3); const float* cb1 = pal(odd ? p + 4 : p + 3);
    const float fa = odd ? 1.0f : mc, fb = odd ? mc : 1.0f;
    for (int ch = 0; ch < 3; ch++) { M1[ch] = ca0[ch] + (ca1[ch] - ca0[ch]) * fa; M2[ch] = cb0[ch] + (cb1[ch] - cb0[ch]) * fb; }
    if (q > 0.0f) {
      autoColor(c.t * 0.02f + c.gx * 0.15f, A);
      autoColor(c.t * 0.02f + c.gx * 0.15f + 0.5f, B);
      for (int ch = 0; ch < 3; ch++) { M1[ch] += (A[ch] - M1[ch]) * q; M2[ch] += (B[ch] - M2[ch]) * q; }
    }
  }
  const float flare = beatEnv(a, 0.04f, 0.35f) * level(c.bl[0]) * (c.reduced ? 0.2f : 0.45f);
  const float idle = 0.22f + 0.05f * sinf(TAU * (c.t * 0.12f + c.gx * 0.3f));
  const float fA = odd ? 0.0f : flare, fB = odd ? flare : 0.0f;
  const float vA = 0.5f + fA + (idle - 0.5f - fA) * q, vB = 0.5f + fB + (idle - 0.5f - fB) * q;
  const float wA = clamp((hwA - fabsf(s - posA)) / 0.02f + 0.5f), wB = clamp((hwB - fabsf(s - posB)) / 0.02f + 0.5f);
  for (int ch = 0; ch < 3; ch++) out[ch] = M1[ch] * (0.02f + vA * wA) + M2[ch] * (0.02f + vB * wB);
  // a short trail where the mover was
  const float wt = clamp((0.07f - fabsf(s - old)) / 0.02f + 0.5f) * (1.0f - (odd ? wB : wA)) * 0.35f * mc * expf(-a / 0.25f);
  if (wt > 0.0f) addCol(out, odd ? M2 : M1, wt);
  if (!c.reduced) {
    if (!odd) {
      const float ds = (s - (hb1 + side * TAG_GAP * 0.5f)) / 0.035f;  // the spark where they touch
      addWhite(out, 0.9f * beatEnv(a - hit, 0.02f, 0.1f) * expf(-ds * ds) * (1.0f - q));
    } else {
      addWhite(out, wB * 0.25f * beatEnv(a - T * 0.8f, 0.03f, 0.12f) * (1.0f - q));  // a flash as the leaper lands
    }
  }
}

// the beat is passed along the line, one stick per beat; one stick alone: its two halves take turns
inline void beatrelay(float s, int, int, const Ctx& c, float out[3]) {
  float M1[3], M2[3];
  const int gn = c.gn > 1 ? c.gn : 1;
  const int idx = (int)floorf(c.gx * (float)(gn - 1) + 0.5f);
  const float q = quiet(c.ba[0]);
  glowCol(c, c.ba[0], c.bn, M1);
  put(out, M1, 0.06f + (idleLevel(c, s) - 0.06f) * q);
  const float upper = smooth01((s - 0.5f) / 0.06f + 0.5f);
  const float amp = c.reduced ? 0.55f : 0.95f;
  for (int j = 0; j < 4; j++) {
    const float a = c.ba[j];
    if (a <= 0.0f || a >= 1.6f) continue;
    const int b = c.bn - j;
    float w;
    if (gn > 1) w = ((b % gn) + gn) % gn == idx ? 1.0f : 0.0f;
    else w = ((b % 2) + 2) % 2 == 1 ? upper : 1.0f - upper;
    if (w <= 0.0f) continue;
    // the light is poured in rather than switched on: from the middle of a stick on its own,
    // from the bottom or the top by turns on a stick in a line
    const bool even = ((b % 2) + 2) % 2 == 0;
    const float from = gn > 1 ? (even ? s : 1.0f - s) : fabsf(s - 0.5f) * 2.0f;
    const float front = a / 0.11f;
    w *= clamp((front - from) / 0.08f + 0.5f);
    beatCol(c, b, M2);
    addCol(out, M2, amp * level(c.bl[j]) * beatEnv(a, 0.05f, 0.4f) * (1.0f - a / 1.6f) * w);
    const float df = (from - front) / 0.06f;      // a pale edge on the front as it pours
    if (front < 1.3f) addWhite(out, (c.reduced ? 0.1f : 0.3f) * level(c.bl[j]) * w * expf(-df * df));
  }
}

// each beat sends a ring of light from the bottom to the top, fading as it climbs
inline void beatripple(float s, int, int, const Ctx& c, float out[3]) {
  float M1[3], M2[3];
  const float q = quiet(c.ba[0]);
  glowCol(c, c.ba[0], c.bn, M1);
  put(out, M1, 0.05f + (idleLevel(c, s) - 0.05f) * q);
  const float lag = c.gn > 1 ? c.gx * 0.18f : 0.0f;  // sweeps across the line
  const float travel = c.reduced ? 1.3f : 0.9f, wd = c.reduced ? 0.09f : 0.06f, amp = c.reduced ? 0.5f : 0.95f;
  for (int j = 0; j < 4; j++) {
    const float a = c.ba[j] - lag;
    if (a <= 0.0f || a >= travel * 1.25f) continue;
    const float pos = a / travel;
    const float x = (s - pos) / (s < pos ? wd * 2.5f : wd);  // a longer tail below the ring
    const float v = amp * level(c.bl[j]) * smooth01(a / 0.04f) * clamp(1.0f - pos / 1.25f) * expf(-x * x);
    beatCol(c, c.bn - j, M2);
    addCol(out, M2, v);
    addWhite(out, v * 0.35f * clamp(1.0f - pos / 0.5f));   // the ring leaves the bottom white-hot
    const float dfo = s / 0.07f;                           // the foot of the stick flares as the ring leaves
    addCol(out, M2, (c.reduced ? 0.2f : 0.5f) * level(c.bl[j]) * beatEnv(a, 0.03f, 0.12f) * expf(-dfo * dfo));
    if (pos > 1.0f) {                                      // and the top glows as the ring goes out of it
      const float dt = (1.0f - s) / 0.08f;
      addCol(out, M2, amp * 0.6f * level(c.bl[j]) * clamp(1.0f - (pos - 1.0f) / 0.25f) * expf(-dt * dt));
    }
  }
}

}  // namespace detail

// Same order as EFFECTS in the JS.
static const Effect EFFECTS[COUNT] = {
  {"rainbow",  "Rainbow",     detail::rainbow, false},
  {"comet",    "Comet",       detail::comet, false},
  {"sparkle",  "Sparkle",     detail::sparkle, false},
  {"breathe",  "Breathe",     detail::breathe, false},
  {"wipe",     "Color Wipe",  detail::wipe, false},
  {"fire",     "Fire",        detail::fire, false},
  {"pulse",    "Pulse",       detail::pulse, false},
  {"chase",    "Chase",       detail::chase, false},
  {"wave",     "Wave",        detail::wave, false},
  {"scanner",  "Scanner",     detail::scanner, false},
  {"plasma",   "Plasma",      detail::plasma, false},
  {"confetti", "Confetti",    detail::confetti, false},
  {"relay",    "Relay",       detail::relay, false},
  {"snake",    "Snake",       detail::snake, false},
  {"pingpong", "Ping Pong",   detail::pingpong, false},
  {"ripple",   "Ripple",      detail::ripple, false},
  {"rain",     "Rain",        detail::rain, false},
  {"aurora",   "Aurora",      detail::aurora, false},
  {"stack",    "Stack",       detail::stack, false},
  {"stripes",  "Stripes",     detail::stripes, false},
  {"harvest",   "Thanksgiving", detail::thanksgiving, false},   // ids are at most 11 characters (model.h)
  {"candle",    "Candlelight", detail::candle, false},
  {"halloween", "Halloween",   detail::halloween, false},
  {"christmas", "Christmas",   detail::christmas, false},
  {"snow",      "Snowfall",    detail::snow, false},
  {"valentine", "Valentine",   detail::valentine, false},
  {"newyear",   "New Year",    detail::newyear, false},
  {"insync",    "Sync check",  detail::insync, false},
  {"thump",      "Thump",       detail::thump,      true},
  {"meter",      "Meter",       detail::meter,      true},
  {"sparks",     "Sparks",      detail::sparks,     true},
  {"hop",        "Hop",         detail::hop,        true},
  {"beatrelay",  "Beat Relay",  detail::beatrelay,  true},
  {"beatripple", "Beat Ripple", detail::beatripple, true},
};

// ---------------------------------------------------------------- cues
//
// Cues play once, over whatever effect is showing. Each stick starts its part a little later than
// the one before, so the light travels along the line. Same code as cuePixel in the JS.
//   e     seconds since the cue started
//   idx   this stick's place in the line, 0 = leftmost; gn = how many sticks
//   col   the color to draw in; the pixel is added to out

static const int CUE_COUNT = 4;
static const char* const CUE_IDS[CUE_COUNT] = {"run", "wave", "burst", "pop"};
static const float CUE_STEP[3] = {0.45f, 0.17f, 0.22f};
static const float CUE_SPEED[3] = {2.2f, 1.0f, 1.6f};
static const float WAVE_TRAVEL = 1.7f;  // the band starts 0.35 below the stick and ends 0.35 above it

// The cue's number, or -1 for an unknown id.
inline int cueById(const char* id) {
  if (!id) return -1;
  for (int k = 0; k < CUE_COUNT; k++) if (strcmp(CUE_IDS[k], id) == 0) return k;
  return -1;
}

inline float cueLength(int kind, int gn) {
  if (kind == 3) return 1.2f;
  const float steps = kind == 2 ? (float)(gn - 1) * 0.5f : (float)(gn - 1);
  return steps * CUE_STEP[kind] + (kind == 1 ? WAVE_TRAVEL : 1.44f) / CUE_SPEED[kind];
}

inline void cuePixel(int kind, float e, float s, int idx, int gn, const float col[3], float out[3]) {
  if (e < 0.0f) return;
  if (kind == 3) {
    const float v = e < 1.2f ? expf(-e * 4.0f) * 1.2f : 0.0f;
    out[0] += col[0] * v; out[1] += col[1] * v; out[2] += col[2] * v;
    return;
  }
  const float steps = kind == 2 ? fabsf((float)idx - (float)(gn - 1) * 0.5f) : (float)idx;
  const float go = (e - steps * CUE_STEP[kind]) * CUE_SPEED[kind];
  if (kind == 1) {  // Wave: a wide soft band, no bright head
    if (go < 0.0f || go > WAVE_TRAVEL) return;
    const float b = (s - (go - 0.35f)) / 0.17f;
    const float v = expf(-b * b);
    out[0] += col[0] * v; out[1] += col[1] * v; out[2] += col[2] * v;
    return;
  }
  const float at = kind == 2 ? fabsf(s - 0.5f) * 2.0f : s;  // Burst measures from the middle of the stick
  const float d = -0.04f + go - at;                         // how far behind the comet's head
  if (d < 0.0f || d > 0.34f) return;
  float w = 1.0f - d / 0.34f;
  w = w * w * w * 1.25f;
  const float hot = d < 0.03f ? (1.0f - d / 0.03f) * 0.9f : 0.0f;
  out[0] += col[0] * w + hot; out[1] += col[1] * w + hot; out[2] += col[2] * w + hot;
}

// Look an effect up by id; nullptr if there is none.
inline const Effect* byId(const char* id) {
  if (!id) return 0;
  for (int e = 0; e < COUNT; e++) {
    if (strcmp(EFFECTS[e].id, id) == 0) return &EFFECTS[e];
  }
  return 0;
}

// Copy a palette color (pink, yellow, cyan, lime, orange, violet) into out.
// Returns false and leaves out alone for an unknown id.
inline bool paletteColor(const char* id, float out[3]) {
  if (!id) return false;
  for (int j = 0; j < 6; j++) {
    if (strcmp(PALETTE_IDS[j], id) == 0) {
      out[0] = P[j][0]; out[1] = P[j][1]; out[2] = P[j][2];
      return true;
    }
  }
  return false;
}

}  // namespace fx098

#endif  // STICKS_EFFECTS_098_H
