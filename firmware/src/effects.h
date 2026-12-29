// The thirty-four light effects and the sync check, ported from app/web/js/effects.js. Most are now
// the V2 effects of src/fx2.h (app/web/js/fx2.js); Ripple, Living Day, New Year, Thump, Meter and
// the sync check are still drawn here.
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
//
// Speed (0.9.9). A long stick paints 1,008 pixels up to three times a frame, so the work per pixel
// matters. Two things keep it small:
//  - Per-frame values. What does not change along the strip (a sine of the time, a colour, a beat's
//    envelope) is worked out once a picture by the effect's prep() into Ctx::q, and read from there
//    by every pixel. The numbers are the same ones, worked out the same way, so the picture is bit
//    for bit what it was (test/fastpath checks this against firmware 0.9.8). Without q (the tests
//    that call one pixel at a time) each pixel works them out itself.
//  - Ctx::fast, set on a long stick only: the per-pixel sin, cos, exp, pow and sqrt in pix:: use the
//    approximations in approx:: instead of the library. The newlib library on the ESP32 is exact but
//    slow, very slow for sines of large arguments (effect time in seconds times a rate, which passes
//    the library's quick range of +-201 after a few minutes of a scene). The approximations are within
//    a few millionths of the library (test/fastpath). A short stick never uses them.

#ifndef STICKS_EFFECTS_H
#define STICKS_EFFECTS_H

#include <math.h>
#include <stdint.h>
#include <string.h>

// A short stick's pixel functions are kept in internal RAM on the ESP32, outside the flash cache, as
// the paint loops are (src/compose.h); see xxxShort near the end. Weak, so the files that include
// this share one copy. Chase's copy also inlines its helpers (plain flatten: no reciprocal-math,
// every operation stays as it was).
#if defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_ESP32)
#include <esp_attr.h>
#define STICKS_IRAM_FN __attribute__((weak, noinline, flatten)) IRAM_ATTR
#define STICKS_SHORT_FN __attribute__((weak, noinline)) IRAM_ATTR
#elif defined(__GNUC__)
#define STICKS_IRAM_FN inline __attribute__((flatten))
#define STICKS_SHORT_FN inline
#else
#define STICKS_IRAM_FN inline
#define STICKS_SHORT_FN inline
#endif
// An effect's pixel function is inlined whole into its short-stick copy (xxxShort, below) and into
// the long stick's (flat<>), so the copy is the function itself, compiled the same.
#if defined(__GNUC__)
#define STICKS_PIXEL inline __attribute__((always_inline))
#else
#define STICKS_PIXEL inline
#endif

namespace fx {

// Floats an effect's per-frame values may take (Ctx::q). The V2 effects keep their fields along the
// stick there, and Sparks and Beat Ripple a picture of their sparks, one LED at a time (src/fx2.h).
static const int QN = 1600;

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
  float phrase[4] = {};      // strengths written by the first four beats of Refrain
  bool fast = false;         // a long stick: per-pixel maths may use the approximations (pix::)
  const float* q = nullptr;  // this effect's per-frame values from its prep(), made for this Ctx; null: none
  float wall = -1;           // local time of day in minutes after midnight, seconds as a fraction; -1 = not known
  int n = 0;                 // the stick's LEDs, for prep() (compose sets it); 0 = not known
  // Living Day (src/fx2.h)
  float wake = -1;           // the owner's wake time, minutes after midnight; -1 = 7:00
  float bed = -1;            // and bedtime; -1 = 22:30
  int day = -1;              // the local date, days since 1 January 1970 (picks the day's weather); -1 = not known
  float cel = -1;            // seconds into a celebration it plays; -1 = none
  int celForm = 0;           // the celebration's form (v2::LD_DAY and the rest), 0 = none
  float celCol[3] = {-1, 0, 0};  // its color; celCol[0] < 0 = gold
  float tick = -1;           // seconds of the sticks' shared clock, wrapped at 4096 (exact for quick motion); -1 = not known, t is used
};

typedef void (*Fn)(float s, int i, int n, const Ctx& c, float out[3]);
typedef void (*Prep)(const Ctx& c, float* q);  // fills up to QN floats
struct Effect {
  const char* id; const char* name; Fn fn; bool audio;  // audio: one of the music effects
  Prep prep;                                            // per-frame values, or null when there are none
  Fn flat;                                              // fn with everything inlined, for a long stick
  bool v2;                                              // a V2 effect: drawn at v2::stickLevel(n) (src/compose.h)
};

// fn compiled with every call inside it inlined (helpers, noise, the approximations), for a long
// stick (Ctx::fast). On the ESP32 each call is costly, and the effects make many small ones a pixel.
// Inlining lets the compiler fuse more multiply-adds, and under GCC a division by a constant
// becomes a multiplication by its reciprocal (float division is a library call on the ESP32); both
// change the last bit of some results, so a short stick keeps fn itself, compiled as before.
#if defined(__GNUC__) && !defined(__clang__)
#define STICKS_FLATTEN __attribute__((flatten, optimize("reciprocal-math")))
#elif defined(__GNUC__)
#define STICKS_FLATTEN __attribute__((flatten))
#else
#define STICKS_FLATTEN
#endif
template <Fn PIXEL> STICKS_FLATTEN void flat(float s, int i, int n, const Ctx& c, float out[3]) { PIXEL(s, i, n, c, out); }

static const int COUNT = 57;

// ---------------------------------------------------------------- helpers

static const float TAU = 6.28318530717958647692f;
static const float PI_F = 3.14159265358979323846f;
static const float STEP = 1.0f / 6.0f;  // one palette entry, as a cycle fraction

inline float clamp(float v, float a = 0.0f, float b = 1.0f) {
  return v < a ? a : (v > b ? b : v);
}

// floorf, inline: the same value for every float, -0 and NaN included. The library call is a slow
// one on the ESP32 and the effects call it often.
inline float flo(float x) {
  if (!(x > -8388608.0f && x < 8388608.0f)) return x;  // already a whole number (or NaN)
  const float r = (float)(int32_t)x;                    // x rounded toward zero
  if (r == x) return x;                                 // whole: keeps -0 as -0
  return r > x ? r - 1.0f : r;
}

inline float frac(float v) { return v - flo(v); }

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
  // round(n / 520), halves down: 780 -> 1, 781 -> 2. In 32 bits for any real strip (the 64-bit
  // division is a slow library call on the ESP32); the same whole number either way.
  const int32_t g = (n >= 0 && n < 100000000) ? (int32_t)((n * 2 + 519) / 1040)
                                               : (int32_t)(((int64_t)n * 2 + 519) / 1040);
  return g < 1 ? 1 : g;
}

// Smooth value noise on an integer lattice.
inline float noise2(float x, float y) {
  const float fx = flo(x), fy = flo(y);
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
  const int i = (int)flo(h);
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

// ---------------------------------------------------------------- fast maths (long stick only)
//
// Plain single-precision arithmetic, no tables, so the results are smooth in their argument.
// test/fastpath measures them against the library.

namespace approx {

inline float fromBits(uint32_t u) { float f; memcpy(&f, &u, sizeof f); return f; }
inline uint32_t toBits(float f) { uint32_t u; memcpy(&u, &f, sizeof u); return u; }

// a / b, correctly rounded: on the ESP32 the instructions of the library's __divsf3, inline. The same
// bits as a / b, without a call a pixel. A call from the effects to that one helper in flash once
// shared cache lines with the effect and the paint loop and thrashed the cache (src/compose.h).
inline float div(float a, float b) {
#if defined(__XTENSA__) && defined(ESP_PLATFORM)
  float q, t2 = b, t3, t4, t5, t6, t7, t8;
  __asm__("div0.s %[t3], %[t2]\n\tnexp01.s %[t4], %[t2]\n\tconst.s %[t5], 1\n\tmaddn.s %[t5], %[t4], %[t3]\n\t"
          "mov.s %[t6], %[t3]\n\tmov.s %[t7], %[t2]\n\tnexp01.s %[t2], %[a]\n\tmaddn.s %[t6], %[t5], %[t6]\n\t"
          "const.s %[t5], 1\n\tconst.s %[q], 0\n\tneg.s %[t8], %[t2]\n\tmaddn.s %[t5], %[t4], %[t6]\n\t"
          "maddn.s %[q], %[t8], %[t3]\n\tmkdadj.s %[t7], %[a]\n\tmaddn.s %[t6], %[t5], %[t6]\n\t"
          "maddn.s %[t8], %[t4], %[q]\n\tconst.s %[t3], 1\n\tmaddn.s %[t3], %[t4], %[t6]\n\t"
          "maddn.s %[q], %[t8], %[t6]\n\tneg.s %[t2], %[t2]\n\tmaddn.s %[t6], %[t3], %[t6]\n\t"
          "maddn.s %[t2], %[t4], %[q]\n\taddexpm.s %[q], %[t7]\n\taddexp.s %[t6], %[t7]\n\t"
          "divn.s %[q], %[t2], %[t6]"
          : [q] "=&f"(q), [t2] "+&f"(t2), [t3] "=&f"(t3), [t4] "=&f"(t4), [t5] "=&f"(t5), [t6] "=&f"(t6),
            [t7] "=&f"(t7), [t8] "=&f"(t8)
          : [a] "f"(a));
  return q;
#else
  return a / b;
#endif
}

// sin(x) (cosine = false) or cos(x). Argument reduced by pi/2 in three parts: the first two have
// 8 bits each, so k times them is exact for |k| < 2^16, and the reduced argument is good to a few
// units in its last place. Then Taylor series on |r| <= pi/4 (truncation below 2e-9).
//
// From 65536 up to 2^24 (an effect's time times its rate, after about a day of shared clock for the
// fastest and some months for the slowest; 0.9.11) k is split into kh 4096 + kl and pi/2 into parts
// of 12 bits, so every product is exact again; the big ones cancel exactly, and what is left is
// worked out to about 1e-7. k from the float product can be one off, so the remainder is reduced
// once more as above. Beyond 2^24, or NaN: the library.
inline float sinCos(float x, bool cosine) {
  float kf, r;
  if (fabsf(x) < 65536.0f) {
    kf = flo(x * 0.636619772f + 0.5f);
    r = ((x - kf * 1.5703125f) - kf * 4.844665527e-4f) - kf * -6.397578431e-7f;
  } else if (fabsf(x) < 16777216.0f) {
    kf = flo(x * 0.636619772f + 0.5f);
    const float kh = flo(kf * (1.0f / 4096.0f)), kl = kf - kh * 4096.0f;  // 0 <= kl < 4096, |kh| < 4096
    // pi/2 = 1.5703125 + 4.837512969970703e-4 + 7.549533620476723e-8 + 2.5632829192545614e-12 + 6e-17
    r = ((x - kh * 6432.0f) - kh * 1.9814453125f) - kl * 1.5703125f;     // exact
    r = (((r - kl * 4.837512969970703e-4f) - kh * 3.0922889709472656e-4f) - kl * 7.549533620476723e-8f) -
        (kh * 1.0499206837266684e-8f + kl * 2.5632829192545614e-12f);
    const float j = flo(r * 0.636619772f + 0.5f);                          // 0, or one off
    r = ((r - j * 1.5703125f) - j * 4.844665527e-4f) - j * -6.397578431e-7f;
    kf += j;
  } else {
    return cosine ? cosf(x) : sinf(x);
  }
  const float r2 = r * r;
  const int quadrant = ((int)kf + (cosine ? 1 : 0)) & 3;
  if (quadrant & 1) {
    const float cs = 1.0f + r2 * (-0.5f + r2 * (4.166666791e-2f + r2 * (-1.388888923e-3f +
                     r2 * (2.480158764e-5f + r2 * -2.755731884e-7f))));
    return quadrant == 1 ? cs : -cs;
  }
  const float sn = r + r * r2 * (-1.666666716e-1f + r2 * (8.333333768e-3f + r2 * (-1.984127011e-4f +
                   r2 * (2.755731884e-6f + r2 * -2.505210790e-8f))));
  return quadrant == 0 ? sn : -sn;
}
inline float sin(float x) { return sinCos(x, false); }
inline float cos(float x) { return sinCos(x, true); }

// 2^y: whole part into the exponent, the rest (|f| <= 1/2) by its Taylor series (below 2e-7).
// Below 2^-126 it gives 0, where the exact value is less than 1.2e-38.
inline float exp2(float y) {
  if (!(y > -126.0f)) return y != y ? y : 0.0f;
  if (y > 127.0f) y = 127.0f;
  const float nf = flo(y + 0.5f);
  const float f = y - nf;
  const float p = 1.0f + f * (6.931471806e-1f + f * (2.402265070e-1f + f * (5.550410866e-2f +
                  f * (9.618129108e-3f + f * (1.333355815e-3f + f * (1.540353039e-4f + f * 1.525273380e-5f))))));
  return p * fromBits((uint32_t)((int32_t)nf + 127) << 23);
}
// e^x: x = n ln2 + r with ln2 in two parts (n times the first is exact), then e^r (|r| <= 0.35) by
// its Taylor series (below 6e-9). Below -87.3 it gives 0, where the exact value is less than 1.2e-38.
inline float exp(float x) {
  if (!(x > -87.33f)) return x != x ? x : 0.0f;
  if (x > 88.7f) x = 88.7f;
  const float nf = flo(x * 1.442695041f + 0.5f);
  const float r = (x - nf * 6.9314575195e-01f) - nf * 1.4286067653e-06f;
  const float p = 1.0f + r * (1.0f + r * (0.5f + r * (1.666666716e-1f + r * (4.166666791e-2f +
                  r * (8.333333768e-3f + r * (1.388888923e-3f + r * 1.984127011e-4f))))));
  return p * fromBits((uint32_t)((int32_t)nf + 127) << 23);
}

// log2(x) for a positive normal x: exponent, and the mantissa m in [0.71, 1.41) by
// ln m = 2 atanh((m - 1) / (m + 1)) (|z| <= 0.172, truncation below 3e-9).
inline float log2(float x) {
  const uint32_t u = toBits(x);
  int e = (int)((u >> 23) & 255) - 127;
  float m = fromBits((u & 0x7fffffu) | 0x3f800000u);
  if (m > 1.414213562f) { m *= 0.5f; e += 1; }
  const float z = div(m - 1.0f, m + 1.0f), z2 = z * z;   // inline: pow is used a pixel
  const float ln = 2.0f * z * (1.0f + z2 * (3.333333433e-1f + z2 * (2.0e-1f + z2 * (1.428571492e-1f + z2 * 1.111111119e-1f))));
  return (float)e + ln * 1.442695041f;
}

// x^y for x >= 0. Zero, denormals, infinities and NaN go to the library.
inline float pow(float x, float y) {
  if (!(x >= 1.17549435e-38f && x < 3.0e38f)) return powf(x, y);
  return exp2(y * log2(x));
}

// sqrt(x) by the reciprocal square root and three Newton steps (to about 3e-7).
inline float sqrt(float x) {
  if (x == 0.0f) return x;                                         // dark LEDs, often: no library call
  if (!(x >= 1.17549435e-38f && x < 3.0e38f)) return sqrtf(x);
  float y = fromBits(0x5f3759dfu - (toBits(x) >> 1));
  const float h = 0.5f * x;
  y = y * (1.5f - h * y * y);
  y = y * (1.5f - h * y * y);
  y = y * (1.5f - h * y * y);
  return x * y;
}

// fx::noise2 for a run of pixels along the stick: the four lattice values of the cell the pixel
// before used are kept in `k` and worked out again only when the cell changes, which along the
// stick is a few times a picture. The same bits as noise2.
struct Cell { int32_t xi, yi; float a, b, c, d; bool ok; };
inline float noise2(float x, float y, Cell& k) {
  const float fx = flo(x), fy = flo(y);
  const int32_t xi = (int32_t)fx, yi = (int32_t)fy;
  const float xf = x - fx, yf = y - fy;
  const float u = xf * xf * (3.0f - 2.0f * xf);
  const float v = yf * yf * (3.0f - 2.0f * yf);
  if (!k.ok || k.xi != xi || k.yi != yi) {
    k.a = hash(xi, yi, 7); k.b = hash(xi + 1, yi, 7);
    k.c = hash(xi, yi + 1, 7); k.d = hash(xi + 1, yi + 1, 7);
    k.xi = xi; k.yi = yi; k.ok = true;
  }
  const float a = k.a, b = k.b, c = k.c, d = k.d;
  return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
}

}  // namespace approx

// The per-pixel maths of the effects: the library, or on a long stick (fast) the approximations.
namespace pix {

inline float sin(bool fast, float x) { return fast ? approx::sin(x) : sinf(x); }
inline float cos(bool fast, float x) { return fast ? approx::cos(x) : cosf(x); }
inline float pow(bool fast, float x, float y) {
  // 0 to a positive power that is not an odd whole number is +0 however it is worked out
  if (x == 0.0f && y > 0.0f && (flo(y) != y || flo(y * 0.5f) == y * 0.5f)) return 0.0f;
  return fast ? approx::pow(x, y) : powf(x, y);
}
inline float sqrt(bool fast, float x) { return fast ? approx::sqrt(x) : sqrtf(x); }
// e^-q for q >= 0. Past q = 104 e^-q is below the smallest float, so expf gives exactly 0: it is
// not worked out at all.
inline float gauss(bool fast, float q) {
  if (q > 104.0f) return 0.0f;
  return fast ? approx::exp(-q) : expf(-q);
}
// Value noise for the pixel loop: noise2 itself, or on a long stick the copy that keeps the cell
// (one per place it is used, SITE). Pictures are painted one at a time, on one task.
template <int SITE> inline float noise(const Ctx& c, float x, float y) {
  if (!c.fast) return noise2(x, y);
  static approx::Cell cell = {0, 0, 0, 0, 0, 0, false};
  return approx::noise2(x, y, cell);
}
inline float sin(const Ctx& c, float x) { return sin(c.fast, x); }
inline float cos(const Ctx& c, float x) { return cos(c.fast, x); }
inline float pow(const Ctx& c, float x, float y) { return pow(c.fast, x, y); }
inline float sqrt(const Ctx& c, float x) { return sqrt(c.fast, x); }
inline float gauss(const Ctx& c, float q) { return gauss(c.fast, q); }

}  // namespace pix

// The effect's per-frame values: those made for this Ctx by compose (c.q), or worked out into own.
inline const float* frameOf(const Ctx& c, Prep prep, float* own) {
  if (c.q) return c.q;
  prep(c, own);
  return own;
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
  int i = (int)flo(y);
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

// Not inlined, as when every effect called it: inlined into the few left that do (Ripple, Thump,
// Meter, the Sync check), the ESP32 compiler could fuse their products into multiply-adds, rounding
// them unlike 0.9.8 (test/fastpath).
__attribute__((noinline)) inline void addWhite(float out[3], float w) {
  out[0] += w; out[1] += w; out[2] += w;
}

// ---------------------------------------------------------------- effects
//
// An effect with per-frame values has a xxxPrep(c, q) that works them out, in the same expressions
// as before, and the pixel function reads them from q. Only whole values are moved out of the
// pixel (a function's result, or an expression that does not end in a multiplication feeding an
// addition), so a compiler that fuses multiply-adds fuses them as it did.

namespace detail {

STICKS_PIXEL void rainbow(float s, int, int, const Ctx& c, float out[3]) {
  if (c.hasColor) {
    const float v = 0.35f + 0.65f * (0.5f + 0.5f * pix::sin(c, TAU * (s * 1.2f + c.gx * 0.8f - c.t * 0.25f)));
    put(out, c.color, v);
    return;
  }
  hsv(s * 0.55f + c.gx * 0.45f - c.t * 0.11f, 1.0f, 1.0f, out);
}

// q: head, A[3]
inline void cometPrep(const Ctx& c, float* q) {
  const float x = c.t / 2.4f - c.gx * 0.22f;
  const float cyc = flo(x), ph = x - cyc;
  q[0] = ph * 1.42f - 0.1f;
  base(c, cyc * STEP + 0.01f, q + 1);
}
STICKS_PIXEL void comet(float s, int, int, const Ctx& c, float out[3]) {
  float own[4];
  const float* q = frameOf(c, cometPrep, own);
  const float head = q[0];
  const float d = head - s;
  float v = 0.025f;
  if (d >= 0.0f && d < 0.42f) { const float k = 1.0f - d / 0.42f; v += k * k * k; }
  put(out, q + 1, v);
  if (d >= 0.0f && d < 0.025f) addWhite(out, (1.0f - d / 0.025f) * 0.75f);
}

// q: A[3]
inline void sparklePrep(const Ctx& c, float* q) { base(c, 0.55f + c.t * 0.015f, q); }
STICKS_PIXEL void sparkle(float s, int i0, int n, const Ctx& c, float out[3]) {
  (void)s;
  float own[3];
  const float* A = frameOf(c, sparklePrep, own);
  const int32_t i = i0 / grain(n);
  const float rate = c.reduced ? 0.7f : 1.5f;
  const float x = c.t * rate + hash(i, c.k, 11) * 7.0f;
  const float fl = flo(x), ph = x - fl;
  const int32_t slot = (int32_t)fl;
  float B[3];
  put(out, A, 0.035f);
  if (hash(i, c.k, slot) > 0.88f) {
    const float e = pix::pow(c, 1.0f - ph, 2.4f);
    if (!c.hasColor) autoColor(hash(i, slot, 3), B);
    else { B[0] = A[0]; B[1] = A[1]; B[2] = A[2]; }
    out[0] += B[0] * e; out[1] += B[1] * e; out[2] += B[2] * e;
    addWhite(out, e * 0.45f);
  }
}

// q: v, A[3]
inline void breathePrep(const Ctx& c, float* q) {
  const float ph = c.t * 0.2f - c.gx * 0.3f;
  q[0] = powf(0.5f - 0.5f * cosf(TAU * ph), 1.7f);
  base(c, flo(ph) * STEP + 0.02f, q + 1);
}
STICKS_PIXEL void breathe(float s, int, int, const Ctx& c, float out[3]) {
  float own[4];
  const float* q = frameOf(c, breathePrep, own);
  const float v = q[0];
  put(out, q + 1, 0.04f + 0.96f * v * (0.8f + 0.2f * s));
}

STICKS_PIXEL void wipe(float s, int, int, const Ctx& c, float out[3]) {
  const float x = c.t * 0.3f + c.gx * 0.3f;
  const float fl = flo(x), ph = x - fl;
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
  addWhite(out, 0.6f * pix::gauss(c, d * d));
}

STICKS_PIXEL void fire(float s, int, int, const Ctx& c, float out[3]) {
  const float kf = (float)c.k;
  const float nz = noise2(s * 5.5f - c.t * 1.7f, kf * 3.1f + c.gx * 2.0f + c.t * 0.3f) * 0.65f +
                   noise2(s * 13.0f - c.t * 3.2f, kf * 5.7f + 40.0f) * 0.35f;
  const float h = clamp(nz * 1.45f - s * 1.05f + 0.12f);
  if (c.hasColor) {
    if (h < 0.65f) {
      put(out, c.color, pix::pow(c, h / 0.65f, 1.4f));
    } else {
      put(out, c.color, 1.0f);
      addWhite(out, (h - 0.65f) * 1.4f);
    }
    return;
  }
  out[0] = clamp(h * 2.3f);
  out[1] = pix::pow(c, clamp(h * 2.3f - 0.85f), 1.3f) * 0.75f;
  out[2] = clamp(h * 2.3f - 1.75f) * 0.6f;
}

// q: level, A[3]
inline void pulsePrep(const Ctx& c, float* q) {
  // 0.9 pulses per effect-second; the speed slider caps at 2.5x, so at most 2.25 Hz.
  const float x = c.t * (c.reduced ? 0.45f : 0.9f);
  const float cyc = flo(x), ph = x - cyc;
  const float env = ph < 0.1f ? sinf((ph / 0.1f) * PI_F * 0.5f)
                              : expf(-(ph - 0.1f) * 4.2f);
  base(c, cyc * STEP, q + 1);
  q[0] = 0.03f + 0.97f * env;
}
STICKS_PIXEL void pulse(float, int, int, const Ctx& c, float out[3]) {
  float own[4];
  const float* q = frameOf(c, pulsePrep, own);
  put(out, q + 1, q[0]);
}

// q: colour of the even segments [3], of the odd ones [3]
// Not inlined, so chaseShort's copy of chase keeps calling it, as chase always has (frameOf), and its
// multiply-adds stay where test/fastpath looks for them.
__attribute__((noinline)) inline void chasePrep(const Ctx& c, float* q) {
  // As 0.9.8 rounded it: there the product and the + 0.5 were apart (the odd/even choice between
  // them), so they were never fused into one multiply-add. Here the product has another use (the
  // even colour, where + 0 changes nothing), which keeps them apart again.
  const float m = c.t * 0.02f;
  autoColor(m, q);
  autoColor(m + 0.5f, q + 3);
}
inline void chase(float, int i, int n, const Ctx& c, float out[3]) {
  const float x = (float)(i / grain(n)) / 9.0f - c.t * 1.3f - c.gx * 0.8f;
  const float fl = flo(x), ph = x - fl;
  const int32_t seg = (int32_t)fl;
  const float w = 0.5f + 0.5f * pix::cos(c, TAU * ph);
  const float w2 = w * w;
  const float v = c.fast ? w2 * w2 * w : powf(w, 5.0f);
  const bool odd = (seg & 1) != 0;
  if (c.hasColor) {
    put(out, c.color, v);
    if (odd) {
      out[0] = out[0] * 0.5f + v * 0.45f;
      out[1] = out[1] * 0.5f + v * 0.45f;
      out[2] = out[2] * 0.5f + v * 0.45f;
    }
  } else {
    float own[6];
    const float* q = frameOf(c, chasePrep, own);
    put(out, q + (odd ? 3 : 0), v);
  }
}
// Chase on a short stick (0.9.11). Each pixel calls cosf, powf and the float division. In 0.9.10
// all of them ran from flash, and chase's out-of-line helper pix::cos landed on the same flash-cache
// lines as __ieee754_rem_pio2f (inside cosf) and __divsf3: three places for a two-way cache,
// evicting one another every pixel (5.6 ms a picture on 389 LEDs, 46 frames a second where 0.9.7
// made 48.5). Now the library runs from internal RAM (tools/libm_iram.py), and this copy is there
// too with its helpers inlined. The same operations as chase, so the same picture.

// q: y, A[3]
inline void wavePrep(const Ctx& c, float* q) {
  const float ph = c.gx * 0.9f - c.t * 0.28f;
  q[0] = 0.5f + 0.34f * sinf(TAU * ph);
  base(c, c.gx * 0.5f + c.t * 0.03f, q + 1);
}
STICKS_PIXEL void wave(float s, int, int, const Ctx& c, float out[3]) {
  float own[4];
  const float* q = frameOf(c, wavePrep, own);
  const float y = q[0];
  const float d = (s - y) / 0.1f;
  const float v = pix::gauss(c, d * d);
  put(out, q + 1, v + (s < y ? 0.06f : 0.0f));
  addWhite(out, 0.3f * pix::gauss(c, d * d * 9.0f));
}

// q: pos, vel, A[3]
inline void scannerPrep(const Ctx& c, float* q) {
  const float w = c.t * 1.25f + c.gx * 2.4f;
  q[0] = 0.5f + 0.46f * sinf(w);
  q[1] = cosf(w);
  base(c, c.gx * 0.35f + c.t * 0.02f, q + 2);
}
STICKS_PIXEL void scanner(float s, int, int, const Ctx& c, float out[3]) {
  float own[5];
  const float* q = frameOf(c, scannerPrep, own);
  const float pos = q[0], vel = q[1];
  const float d = s - pos;
  float v = pix::gauss(c, (d / 0.035f) * (d / 0.035f));
  if (d * vel < 0.0f) v += pix::gauss(c, fabsf(d) / 0.08f) * 0.55f;
  put(out, q + 2, v + 0.02f);
}

// q: the sine that does not depend on s
inline void plasmaPrep(const Ctx& c, float* q) { q[0] = sinf(c.gx * 7.0f - c.t * 0.6f); }
STICKS_PIXEL void plasma(float s, int, int, const Ctx& c, float out[3]) {
  float own[1];
  const float* q = frameOf(c, plasmaPrep, own);
  const float t = c.t;
  const float v1 = pix::sin(c, s * 9.0f + t * 0.9f) + q[0] +
                   pix::sin(c, (s * 1.3f + c.gx) * 6.0f + t * 0.45f);
  const float val = 0.3f + 0.7f * (0.5f + 0.5f * pix::sin(c, v1 * 2.2f));
  if (c.hasColor) { put(out, c.color, val); return; }
  hsv(v1 * 0.09f + t * 0.025f, 0.95f, val, out);
}

STICKS_PIXEL void confetti(float, int i, int n, const Ctx& c, float out[3]) {
  const int32_t blk = (i / grain(n)) / 6;
  const float x = c.t * 0.8f + hash(blk, c.k, 5) * 4.0f;
  const float fl = flo(x), ph = x - fl;
  const int32_t slot = (int32_t)fl;
  if (hash(blk, c.k, slot) > 0.45f) {
    const float sn = pix::sin(c, PI_F * ph);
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

// q: u, v, A[3]
inline void relayPrep(const Ctx& c, float* q) {
  const int gn = c.gn > 1 ? c.gn : 1;
  const int idx = (int)flo(c.gx * (float)(gn - 1) + 0.5f);
  const float span = gn < 3 ? 3.0f : (float)gn;  // never fewer than three steps, so one stick cannot flash fast
  const float y = c.t * (c.reduced ? 1.0f : 2.0f) / span - ((float)idx + 0.5f) / span + 0.5f;
  const float m = flo(y);
  const float u = (y - m - 0.5f) * span;         // steps since the light was centred on this stick
  q[0] = u;
  q[1] = expf(-u * u * 3.2f);
  base(c, m * STEP + 0.02f, q + 2);
}
STICKS_PIXEL void relay(float s, int, int, const Ctx& c, float out[3]) {
  float own[5];
  const float* q = frameOf(c, relayPrep, own);
  const float u = q[0], v = q[1];
  put(out, q + 2, 0.03f + 0.97f * v);
  const float d = (s - (u + 0.5f)) / 0.06f;      // a bright edge runs up the stick as the light passes
  addWhite(out, 0.5f * v * pix::gauss(c, d * d));
}

STICKS_PIXEL void snake(float s, int, int, const Ctx& c, float out[3]) {
  float A[3];
  const int gn = c.gn > 1 ? c.gn : 1;
  const int idx = (int)flo(c.gx * (float)(gn - 1) + 0.5f);
  const float coord = (float)idx + ((idx & 1) != 0 ? 1.0f - s : s);  // up one stick, down the next
  // a long stick divides inline (approx::div: the same bits, no library call a pixel)
  const float y = c.fast ? approx::div(c.t * 1.1f - coord, (float)gn) : (c.t * 1.1f - coord) / (float)gn;
  const float lap = flo(y);
  const float d = (y - lap) * (float)gn;         // how far behind the head, in sticks
  base(c, lap * STEP + 0.03f, A);
  float v = 0.02f;
  if (d < 0.7f) { const float k = 1.0f - d / 0.7f; v += k * k * k; }
  put(out, A, v);
  if (d < 0.03f) addWhite(out, (1.0f - d / 0.03f) * 0.7f);
}

// q: near, height of the ball, A[3]
inline void pingpongPrep(const Ctx& c, float* q) {
  const int gn = c.gn > 1 ? c.gn : 1;
  const float dx = (c.gx - (0.5f - 0.5f * cosf(c.t * 0.9f))) * (float)(gn - 1);
  q[0] = expf(-dx * dx * 1.6f);
  q[1] = 0.1f + 0.8f * fabsf(sinf(c.t * 2.7f));
  base(c, c.t * 0.03f, q + 2);
}
STICKS_PIXEL void pingpong(float s, int, int, const Ctx& c, float out[3]) {
  float own[5];
  const float* q = frameOf(c, pingpongPrep, own);
  const float near = q[0];
  const float dy = (s - q[1]) / 0.08f;
  // near * e^-q is 0 anyway when the ball is far from this stick
  const float g1 = near == 0.0f ? 0.0f : pix::gauss(c, dy * dy);
  const float g6 = near == 0.0f ? 0.0f : pix::gauss(c, dy * dy * 6.0f);
  put(out, q + 2, 0.02f + near * g1);
  addWhite(out, 0.35f * near * g6);
}

STICKS_PIXEL void ripple(float s, int, int, const Ctx& c, float out[3]) {
  float A[3];
  const float x = (c.gx - 0.5f) * 1.3f, y = s - 0.5f;
  const float r = pix::sqrt(c, x * x + y * y);   // distance from the middle of the line
  const float w = 0.5f + 0.5f * pix::cos(c, TAU * (r * 2.4f - c.t * 0.45f));
  const float v = w * w * w * w * (1.0f - 0.45f * r);
  base(c, c.t * 0.03f - r * 0.35f, A);
  put(out, A, 0.03f + v);
  addWhite(out, 0.25f * v * v * v);
}

// q: for each of the four drops, where its head is (or 99 when it is not drawn) and its colour[3]
inline void rainPrep(const Ctx& c, float* q) {
  for (int j = 0; j < 4; j++) {
    const float x = c.t * (0.45f + 0.35f * hash(j, c.k, 21)) + hash(j, c.k, 22) * 5.0f;
    const float cyc = flo(x);
    q[j * 4] = 1.15f - (x - cyc) * 1.45f;
    const float* col = c.color;
    if (!c.hasColor) {
      int idx = (int)(hash(j, (int32_t)cyc, c.k + 31) * 6.0f);
      if (idx > 5) idx = 5;
      col = P[idx];
    }
    q[j * 4 + 1] = col[0]; q[j * 4 + 2] = col[1]; q[j * 4 + 3] = col[2];
  }
}
STICKS_PIXEL void rain(float s, int, int, const Ctx& c, float out[3]) {
  float own[16];
  const float* q = frameOf(c, rainPrep, own);
  out[0] = out[1] = out[2] = 0.012f;
  for (int j = 0; j < 4; j++) {
    const float d = s - q[j * 4];                // above the falling head
    if (d < 0.0f || d >= 0.2f) continue;
    const float e = 1.0f - d / 0.2f;
    const float* col = q + j * 4 + 1;
    out[0] += col[0] * e * e; out[1] += col[1] * e * e; out[2] += col[2] * e * e;
    if (d < 0.02f) addWhite(out, (1.0f - d / 0.02f) * 0.6f);
  }
}

STICKS_PIXEL void aurora(float s, int, int, const Ctx& c, float out[3]) {
  const float kf = (float)c.k;
  const float a = pix::noise<3>(c, s * 3.0f - c.t * 0.18f, kf * 2.3f + c.gx * 1.5f + c.t * 0.07f);
  const float b = pix::noise<4>(c, s * 1.6f + c.t * 0.09f, c.gx * 2.0f + 11.5f);
  float v = clamp(a * 1.5f - 0.2f);
  v = 0.04f + 0.96f * v * v * (3.0f - 2.0f * v);
  if (c.hasColor) { put(out, c.color, v); addWhite(out, 0.15f * v * b); return; }
  hsv(0.3f + 0.45f * b, 0.9f, v, out);           // green through cyan to violet
}

// Eight blocks fall one at a time and pile up from the bottom; the full stick holds, then fades.
STICKS_PIXEL void stack(float s, int, int, const Ctx& c, float out[3]) {
  const float x = c.t * 1.2f + c.gx * 2.0f;
  const float cycf = flo(x / 10.0f);
  const int cyc = (int)cycf;
  float u = x - cycf * 10.0f;
  if (u < 0.0f) u = 0.0f;
  int blk = (int)flo(s * 8.0f);
  if (blk > 7) blk = 7;
  const float edge = s * 8.0f - (float)blk > 0.86f ? 0.25f : 1.0f;  // a dim line between blocks
  float lit = 0.0f;
  int which = blk;
  if (u >= 8.0f) {
    lit = (u < 9.0f ? 1.0f : 10.0f - u) * edge;
  } else {
    const float bf = flo(u), ph = u - bf;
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

// q: A[3], B[3]
inline void stripesPrep(const Ctx& c, float* q) {
  base(c, c.t * 0.02f + c.gx * 0.1f, q);
  if (c.hasColor) put(q + 3, c.color, 0.1f); else autoColor(c.t * 0.02f + c.gx * 0.1f + 0.5f, q + 3);
}
STICKS_PIXEL void stripes(float s, int, int, const Ctx& c, float out[3]) {
  float own[6];
  const float* q = frameOf(c, stripesPrep, own);
  const float* A = q;
  const float* B = q + 3;
  const float x = s * 5.0f + c.gx * 0.5f - c.t * 0.5f;
  const float e = clamp((fabsf(x - flo(x) - 0.5f) - 0.25f) / 0.05f + 0.5f);
  out[0] = B[0] + (A[0] - B[0]) * e; out[1] = B[1] + (A[1] - B[1]) * e; out[2] = B[2] + (A[2] - B[2]) * e;
}

// ---- the holiday set: calm scenes to leave on in low light. Each has its own colors, so the
// color setting does not change them. No whole-stick flashing: the quick things are single dots
// that sparkle (0.9.13) and, in New Year, a small firework now and then.

static const float HARVEST[4][3] = {{0.5f, 0.03f, 0.0f}, {1.0f, 0.26f, 0.0f}, {1.0f, 0.5f, 0.03f}, {1.0f, 0.7f, 0.1f}};
static const float SPOOKY[3][3] = {{0.42f, 0.0f, 0.9f}, {0.1f, 0.0f, 0.22f}, {1.0f, 0.3f, 0.0f}};
static const float ROSES[4][3] = {{0.7f, 0.0f, 0.04f}, {1.0f, 0.06f, 0.32f}, {1.0f, 0.4f, 0.55f}, {0.75f, 0.0f, 0.55f}};

// x in 0..1 runs from the first color to the last; count is how many colors.
inline void ramp(const float pal[][3], int count, float x, float out[3]) {
  const float y = clamp(x) * (float)(count - 1);
  int j = (int)flo(y);
  if (j > count - 2) j = count - 2;
  float f = y - (float)j;
  f = f * f * (3.0f - 2.0f * f);
  const float* a = pal[j];
  const float* b = pal[j + 1];
  out[0] = a[0] + (b[0] - a[0]) * f; out[1] = a[1] + (b[1] - a[1]) * f; out[2] = a[2] + (b[2] - a[2]) * f;
}

// Spreads noise, which bunches around the middle, over the whole 0..1 range.
inline float soft(float a) { const float v = clamp(a * 1.6f - 0.3f); return v * v * (3.0f - 2.0f * v); }

// A dot's sparkle (0.9.13), as Christmas's: each dot (i, already i / grain(n)) has its own slots of
// 1 / rate seconds, offset by its own hash; a slot is lit when its hash is above `above`. Returns
// sin(pi x) over the lit slot, x its fraction gone, else 0; the caller shapes and colours it.
// `seed` keeps each effect's dots apart.
STICKS_PIXEL float glintOf(const Ctx& c, int32_t i, float rate, float above, int32_t seed) {
  const float y = c.t * rate + hash(i, c.k, seed) * 8.0f;
  const float slotf = flo(y);
  if (!(hash(i, c.k + seed + 16, (int32_t)slotf) > above)) return 0.0f;
  return pix::sin(c, PI_F * (y - slotf));
}
// On a long stick two LEDs make one dot and are painted one after the other: the second takes the
// first's value (one per place it is used, SITE, as pix::noise). The same bits either way.
struct GlintMemo { int32_t i; int k; float t; float w; bool ok; };
template <int SITE> STICKS_PIXEL float glint(const Ctx& c, int32_t i, float rate, float above, int32_t seed) {
  if (!c.fast) return glintOf(c, i, rate, above, seed);
  static GlintMemo m = {0, 0, 0.0f, 0.0f, false};
  if (m.ok && m.i == i && m.k == c.k && m.t == c.t) return m.w;
  m.w = glintOf(c, i, rate, above, seed); m.i = i; m.k = c.k; m.t = c.t; m.ok = true;
  return m.w;
}

STICKS_PIXEL void thanksgiving(float s, int i0, int n, const Ctx& c, float out[3]) {
  float A[3];
  const float kf = (float)c.k;
  // 0.9.13: drifting three times as fast as before, so it reads as motion
  const float a = pix::noise<14>(c, s * 1.6f - c.t * 0.15f, kf * 2.3f + c.gx * 1.5f + c.t * 0.09f);
  const float b = pix::noise<15>(c, s * 2.4f + c.t * 0.12f, c.gx * 2.0f + kf * 1.3f + 5.5f);
  ramp(HARVEST, 4, soft(a), A);
  put(out, A, 0.4f + 0.6f * soft(b));
  // gold sparkles: slots of about 0.8 s, lit in 6 % of them, sin^4
  float w = glint<1>(c, i0 / grain(n), 1.2f, 0.94f, 43);
  if (w > 0.0f) { w = w * w; w = w * w; out[0] += w; out[1] += w * 0.7f; out[2] += w * 0.25f; }
}

// q: the flicker
inline void candlePrep(const Ctx& c, float* q) {
  const float kf = (float)c.k;
  q[0] = 0.62f + 0.26f * noise2(c.t * 0.9f, kf * 7.1f + 3.0f) + 0.12f * noise2(c.t * 2.3f, kf * 3.3f + 9.0f);
}
STICKS_PIXEL void candle(float s, int i0, int n, const Ctx& c, float out[3]) {
  float own[1];
  const float* q = frameOf(c, candlePrep, own);
  const float kf = (float)c.k;
  const float f = q[0];
  const float sh = 0.7f + 0.3f * pix::noise<5>(c, s * 3.0f - c.t * 0.6f, kf * 5.7f + 40.0f);   // 0.9.13: 0.35 -> 0.6
  const float v = f * sh;
  out[0] = v; out[1] = v * (0.36f + 0.14f * f); out[2] = v * 0.06f;
  // embers: slots of about 1.1 s, lit in 5 % of them, a softer rise and fall than Christmas (sin^2)
  float w = glint<2>(c, i0 / grain(n), 0.9f, 0.95f, 47);
  if (w > 0.0f) { w = w * w * 0.7f; out[0] += w; out[1] += w * 0.45f; out[2] += w * 0.05f; }
}

STICKS_PIXEL void halloween(float s, int, int, const Ctx& c, float out[3]) {
  float A[3];
  const float kf = (float)c.k;
  const float a = pix::noise<6>(c, s * 1.8f - c.t * 0.06f, kf * 2.3f + c.gx * 1.5f + c.t * 0.035f);
  const float b = pix::noise<7>(c, s * 2.6f + c.t * 0.05f, c.gx * 2.0f + kf * 1.3f + 5.5f);
  const float g = pix::noise<8>(c, s * 2.0f + c.t * 0.11f, c.gx * 3.0f + kf * 1.7f + 30.0f);
  ramp(SPOOKY, 3, soft(a), A);
  put(out, A, 0.35f + 0.65f * soft(b));
  if (g > 0.7f) { const float w = (g - 0.7f) * 2.2f; out[0] += 0.15f * w; out[1] += 0.9f * w; out[2] += 0.04f * w; }
}

STICKS_PIXEL void christmas(float s, int i0, int n, const Ctx& c, float out[3]) {
  const int32_t i = i0 / grain(n);
  // red and green bands drifting up the stick (0.9.13: three times the 0.9.12 drift, so it reads as
  // motion). The drift is taken modulo one band first: after weeks of effect time c.t * 0.16 is a
  // large number, and adding the pixel's place to it would round the edges coarsely.
  const float x = s * 2.5f + frac(c.gx * 0.5f - c.t * 0.16f);
  const float e = clamp((fabsf(x - flo(x) - 0.5f) - 0.25f) / 0.2f + 0.5f);
  const float m = e * e * (3.0f - 2.0f * e);
  const float v = 0.7f + 0.3f * pix::noise<9>(c, s * 3.0f + c.t * 0.06f, (float)c.k * 1.9f + 12.0f);
  out[0] = (0.02f + 0.98f * m) * v; out[1] = (0.62f - 0.6f * m) * v; out[2] = (0.07f - 0.05f * m) * v;
  // warm white-gold sparkles: each dot has its own slot of about 0.7 s, lit in 7 % of slots,
  // with a quick rise and fall (sin^4, about a quarter second)
  const float y = c.t * 1.4f + hash(i, c.k, 41) * 8.0f;
  const float slotf = flo(y);
  if (hash(i, c.k + 57, (int32_t)slotf) > 0.93f) {
    float w = pix::sin(c, PI_F * (y - slotf));
    w = w * w; w = w * w;
    out[0] += w; out[1] += w * 0.85f; out[2] += w * 0.55f;
  }
}

// q: for each of the five flakes, its height and its brightness
inline void snowPrep(const Ctx& c, float* q) {
  for (int j = 0; j < 5; j++) {
    const float x = c.t * (0.06f + 0.05f * hash(j, c.k, 61)) + hash(j, c.k, 62) * 5.0f;
    const float cycf = flo(x);
    q[j * 2] = 1.1f - (x - cycf) * 1.2f;
    q[j * 2 + 1] = 0.55f + 0.45f * hash(j, (int32_t)cycf, c.k + 63);
  }
}
STICKS_PIXEL void snow(float s, int, int, const Ctx& c, float out[3]) {
  float own[10];
  const float* q = frameOf(c, snowPrep, own);
  const float v = 0.6f + 0.4f * pix::noise<10>(c, s * 2.0f + c.t * 0.05f, (float)c.k * 2.1f + c.gx * 1.5f + 8.0f);
  out[0] = 0.02f * v; out[1] = 0.05f * v; out[2] = 0.24f * v;
  for (int j = 0; j < 5; j++) {
    const float d = (s - q[j * 2]) / 0.022f;
    if (d < -3.0f || d > 3.0f) continue;
    const float e = pix::gauss(c, d * d) * q[j * 2 + 1];
    out[0] += 0.8f * e; out[1] += 0.9f * e; out[2] += e;
  }
}

// q: the swell's phase from the time and the stick's place, modulo one turn (0.9.13)
inline void valentinePrep(const Ctx& c, float* q) { q[0] = frac(c.t * 0.2f - c.gx * 0.3f); }
STICKS_PIXEL void valentine(float s, int i0, int n, const Ctx& c, float out[3]) {
  float A[3], own[1];
  const float* q = frameOf(c, valentinePrep, own);
  const float kf = (float)c.k;
  // 0.9.13: drift three times as fast and the swell twice as fast as before. The swell's time part
  // is taken modulo one turn (prep), so its sine stays small after hours of effect time.
  const float a = pix::noise<12>(c, s * 1.6f - c.t * 0.15f, kf * 2.3f + c.gx * 1.5f + c.t * 0.09f);
  const float b = pix::noise<13>(c, s * 2.4f + c.t * 0.12f, c.gx * 2.0f + kf * 1.3f + 5.5f);
  ramp(ROSES, 4, soft(a), A);
  const float swell = 0.75f + 0.25f * pix::sin(c, TAU * (q[0] - s * 0.3f));
  put(out, A, (0.45f + 0.55f * soft(b)) * swell);
  // pink sparkles: slots of about 0.8 s, lit in 6 % of them, sin^4
  float w = glint<3>(c, i0 / grain(n), 1.2f, 0.94f, 49);
  if (w > 0.0f) { w = w * w; w = w * w; out[0] += w; out[1] += w * 0.55f; out[2] += w * 0.7f; }
}

// New Year (0.9.13): amber and gold bands drifting up, gold sparkles, and now and then a firework.
// Each stick has slots of 7 s of effect time, offset by its own hash; a slot fires with chance 0.6,
// at 0.3..0.9 of the stick, 0..4 s into the slot. A burst lasts 1.2 s: a white-gold flash at its
// centre and a ring running up and down from it at half the stick a second.
// q: the burst's place, its flash, the ring's radius and the ring's level (all 0: no burst)
static const float NY_BURST = 1.2f;
inline void newyearPrep(const Ctx& c, float* q) {
  q[0] = q[1] = q[2] = q[3] = 0.0f;
  const float u = c.t / 7.0f + hash(c.k, 91, 5);
  const float slotf = flo(u);
  const int32_t slot = (int32_t)slotf;
  if (!(hash(slot, c.k, 92) < 0.6f)) return;
  const float age = (u - slotf) * 7.0f - 4.0f * hash(slot, c.k, 94);
  if (!(age >= 0.0f && age < NY_BURST)) return;
  const float f = 1.0f - age / NY_BURST;
  q[0] = 0.3f + 0.6f * hash(slot, c.k, 93);
  q[1] = expf(-age * 6.0f);
  q[2] = age * 0.5f;
  q[3] = f * f;
}
STICKS_PIXEL void newyear(float s, int i0, int n, const Ctx& c, float out[3]) {
  float own[4];
  const float* q = frameOf(c, newyearPrep, own);
  const float x = s * 2.0f + frac(c.gx * 0.5f - c.t * 0.12f);
  const float e = clamp((fabsf(x - flo(x) - 0.5f) - 0.25f) / 0.2f + 0.5f);
  const float m = e * e * (3.0f - 2.0f * e);
  const float v = 0.6f * (0.7f + 0.3f * pix::noise<11>(c, s * 3.0f + c.t * 0.06f, (float)c.k * 3.1f + c.gx * 2.0f));
  out[0] = v; out[1] = (0.4f + 0.32f * m) * v; out[2] = 0.12f * m * v;    // amber (1, 0.4, 0) to gold (1, 0.72, 0.12)
  float w = glint<4>(c, i0 / grain(n), 1.4f, 0.93f, 51);
  if (w > 0.0f) { w = w * w; w = w * w; out[0] += w; out[1] += w * 0.85f; out[2] += w * 0.55f; }
  if (q[3] > 0.0f) {
    const float d = fabsf(s - q[0]);
    if (d < 0.12f) {                                       // the flash: three widths of 0.04
      const float z = d * 25.0f;
      const float g = q[1] * pix::gauss(c, z * z);
      out[0] += g; out[1] += g * 0.9f; out[2] += g * 0.7f;
    }
    const float r = (d - q[2]) * (1.0f / 0.039f);
    if (r > -3.0f && r < 3.0f) {                           // the ring
      const float g = q[3] * pix::gauss(c, r * r);
      out[0] += g; out[1] += g * 0.85f; out[2] += g * 0.55f;
    }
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
// level, idleLevel and addCol are not inlined, as in 0.9.8 when every music effect called them, so
// the ESP32 build of Thump and Meter keeps 0.9.8's multiply-adds function by function (test/fastpath).
__attribute__((noinline)) inline float level(float l) { return 0.45f + 0.55f * clamp(l); }
// 0 while beats are arriving, 1 once the last one is 2 s old.
inline float quiet(float ba0) { return smooth01((ba0 - 1.2f) / 0.8f); }
// The calm look with no beats: dim, drifting slowly.
__attribute__((noinline)) inline float idleLevel(const Ctx& c, float s) {
  return 0.1f + 0.035f * pix::sin(c, TAU * (c.t * 0.12f - c.gx * 0.25f + s * 0.4f));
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

__attribute__((noinline)) inline void addCol(float out[3], const float col[3], float v) {
  out[0] += col[0] * v; out[1] += col[1] * v; out[2] += col[2] * v;
}

// Hop: where the second block stands during pair-of-beats p. Each place is a fair step from the last.
static const float TAG_GAP = 0.15f;
inline float tagSpot(int p, int k) {
  return 0.2f + 0.6f * frac(0.31f + (float)(((p % 1000) + 1000) % 1000) * 0.382f + 0.15f * hash(p < 0 ? 0 : p, k, 23));
}

// For showing that the sticks keep time with each other: one comet from the bottom to the top,
// over and over, drawn exactly the same on every stick whatever its place or number.
// q: head, A[3]
inline void insyncPrep(const Ctx& c, float* q) {
  const float x = c.t / 2.4f;
  const float cyc = flo(x), ph = x - cyc;
  q[0] = ph * 1.42f - 0.1f;
  base(c, cyc * STEP + 0.01f, q + 1);
}
STICKS_PIXEL void insync(float s, int, int, const Ctx& c, float out[3]) {
  float own[4];
  const float* q = frameOf(c, insyncPrep, own);
  const float d = q[0] - s;
  float v = 0.025f;
  if (d >= 0.0f && d < 0.42f) { const float k = 1.0f - d / 0.42f; v += k * k * k; }
  put(out, q + 1, v);
  if (d >= 0.0f && d < 0.025f) addWhite(out, (1.0f - d / 0.025f) * 0.75f);
}

// a soft burst from the middle of the stick out to both ends on each beat, over a low glow
// q: quiet, M1[3]; then for each beat j at 4 + 7j: reach, its colour[3], burst level, core level
inline void thumpPrep(const Ctx& c, float* q) {
  q[0] = quiet(c.ba[0]);
  glowCol(c, c.ba[0], c.bn, q + 1);
  const float lag = c.gn > 1 ? fabsf(c.gx - 0.5f) * 0.12f : 0.0f;  // middle sticks of the line first
  const float speed = c.reduced ? 0.6f : 1.1f, amp = c.reduced ? 0.45f : 0.9f;
  for (int j = 0; j < 4; j++) {
    float* b = q + 4 + 7 * j;
    const float a = c.ba[j] - lag;
    if (a <= 0.0f || a >= 1.2f) continue;
    b[0] = a * speed * (0.7f + 0.3f * clamp(c.bl[j]));  // a stronger beat travels further
    beatCol(c, c.bn - j, b + 1);
    b[4] = amp * level(c.bl[j]) * beatEnv(a, 0.04f, 0.3f) * (1.0f - a / 1.2f);
    b[5] = (c.reduced ? 0.2f : 0.5f) * level(c.bl[j]) * beatEnv(a, 0.03f, 0.09f);
  }
}
STICKS_PIXEL void thump(float s, int, int, const Ctx& c, float out[3]) {
  float own[32];
  const float* q = frameOf(c, thumpPrep, own);
  put(out, q + 1, 0.1f + (idleLevel(c, s) - 0.1f) * q[0]);
  const float d = fabsf(s - 0.5f);
  const float lag = c.gn > 1 ? fabsf(c.gx - 0.5f) * 0.12f : 0.0f;
  for (int j = 0; j < 4; j++) {
    const float a = c.ba[j] - lag;
    if (a <= 0.0f || a >= 1.2f) continue;
    const float* b = q + 4 + 7 * j;
    const float reach = b[0];
    const float x = (d - reach) / 0.09f;
    const float g = pix::gauss(c, x * x);
    const float shape = d < reach ? 0.45f + 0.55f * g : g;
    addCol(out, b + 1, b[4] * shape);
    const float dk = d / 0.06f;                                       // a white-hot core at the middle as it hits
    addWhite(out, b[5] * pix::gauss(c, dk * dk));
  }
}

// a level bar from the bottom, kicked up by each beat; a brighter cap falls more slowly
// q: h, cap, M1[3], flare level
inline void meterPrep(const Ctx& c, float* q) {
  const float qq = quiet(c.ba[0]);
  const float top = c.reduced ? 0.55f : 0.95f, g = c.reduced ? 2.2f : 3.6f, gc = c.reduced ? 0.8f : 1.3f;
  float h = 0.05f + 0.07f * qq * (0.85f + 0.15f * sinf(TAU * (c.t * 0.1f + c.gx * 0.3f)));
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
  q[0] = h; q[1] = cap;
  glowCol(c, c.ba[0], c.bn, q + 2);
  q[5] = (c.reduced ? 0.12f : 0.35f) * beatEnv(c.ba[0], 0.03f, 0.15f);
}
STICKS_PIXEL void meter(float s, int, int, const Ctx& c, float out[3]) {
  float own[6];
  const float* q = frameOf(c, meterPrep, own);
  const float h = q[0], cap = q[1];
  float M1[3] = {q[2], q[3], q[4]};
  const float w = clamp(s * s * 0.8f);           // hotter toward the top
  M1[0] += (HOT[0] - M1[0]) * w; M1[1] += (HOT[1] - M1[1]) * w; M1[2] += (HOT[2] - M1[2]) * w;
  const float fill = clamp((h - s) / 0.025f + 0.5f);
  // the bar is cut into fourteen segments, like the lamps of a level meter
  const float seg = 0.72f + 0.28f * smooth01((0.5f - fabsf(frac(s * 14.0f) - 0.5f)) / 0.12f);
  put(out, M1, 0.03f + (c.reduced ? 0.6f : 0.85f) * fill * seg);
  const float de = (s - h) / 0.03f;              // the top of the bar flares as the beat kicks it
  addWhite(out, q[5] * pix::gauss(c, de * de));
  const float dc = (s - cap) / 0.018f;
  const float cv = 0.55f * pix::gauss(c, dc * dc);
  addCol(out, M1, cv);
  addWhite(out, cv * 0.45f);
}

// each beat throws a new set of sparkles that twinkle out over about half a second
// q: quiet, M1[3], b0
inline void sparksPrep(const Ctx& c, float* q) {
  q[0] = quiet(c.ba[0]);
  glowCol(c, c.ba[0], c.bn, q + 1);
  // the glow behind the sparks lifts with each beat
  q[4] = 0.05f + (c.reduced ? 0.05f : 0.13f) * beatEnv(c.ba[0], 0.04f, 0.22f) * level(c.bl[0]);
}
STICKS_PIXEL void sparks(float s, int i0, int n, const Ctx& c, float out[3]) {
  float own[5];
  const float* q = frameOf(c, sparksPrep, own);
  const int32_t i = i0 / grain(n);
  const float b0 = q[4];
  put(out, q + 1, b0 + (idleLevel(c, s) - b0) * q[0]);
  const float thr = c.reduced ? 0.9f : 0.8f, thr3 = c.reduced ? 0.96f : 0.9f;
  const int i3 = i / 3;
  for (int j = 0; j < 3; j++) {
    const float a = c.ba[j];
    if (a <= 0.0f || a >= 0.6f) continue;
    const int b = c.bn - j;
    if (hash(i, c.k + 101, b) >= thr) {
      const float h2 = hash(i, b, 7);
      const float life = 0.6f * (0.7f + 0.3f * h2);
      const float f = clamp(1.0f - (c.fast ? approx::div(a, life) : a / life));
      float e = smooth01(a / 0.035f) * f * f * level(c.bl[j]);
      if (!c.reduced) e *= 0.75f + 0.25f * pix::cos(c, a * 38.0f + h2 * 6.0f);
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
// q: posA, posB, hwA, hwB, vA, vB, old, mc, trail fade, spark place, spark level, 1 - quiet,
//    landing flash, M1[3] at 13, M2[3] at 16
inline void hopPrep(const Ctx& c, float* q) {
  float M1[3], M2[3], A[3], B[3];
  const float a = c.ba[0], qq = quiet(a);
  const int bn = c.bn;
  const int p = (int)flo((float)bn / 2.0f), odd = bn - 2 * p;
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
    if (qq > 0.0f) {
      autoColor(c.t * 0.02f + c.gx * 0.15f, A);
      autoColor(c.t * 0.02f + c.gx * 0.15f + 0.5f, B);
      for (int ch = 0; ch < 3; ch++) { M1[ch] += (A[ch] - M1[ch]) * qq; M2[ch] += (B[ch] - M2[ch]) * qq; }
    }
  }
  const float flare = beatEnv(a, 0.04f, 0.35f) * level(c.bl[0]) * (c.reduced ? 0.2f : 0.45f);
  const float idle = 0.22f + 0.05f * sinf(TAU * (c.t * 0.12f + c.gx * 0.3f));
  const float fA = odd ? 0.0f : flare, fB = odd ? flare : 0.0f;
  q[0] = posA; q[1] = posB; q[2] = hwA; q[3] = hwB;
  q[4] = 0.5f + fA + (idle - 0.5f - fA) * qq;
  q[5] = 0.5f + fB + (idle - 0.5f - fB) * qq;
  q[6] = old; q[7] = mc;
  q[8] = expf(-a / 0.25f);
  q[9] = hb1 + side * TAG_GAP * 0.5f;
  q[10] = 0.9f * beatEnv(a - hit, 0.02f, 0.1f);
  q[11] = 1.0f - qq;
  q[12] = beatEnv(a - T * 0.8f, 0.03f, 0.12f);
  for (int ch = 0; ch < 3; ch++) { q[13 + ch] = M1[ch]; q[16 + ch] = M2[ch]; }
}
STICKS_PIXEL void hop(float s, int, int, const Ctx& c, float out[3]) {
  float own[19];
  const float* q = frameOf(c, hopPrep, own);
  const int bn = c.bn;
  const int p = (int)flo((float)bn / 2.0f), odd = bn - 2 * p;
  const float* M1 = q + 13;
  const float* M2 = q + 16;
  const float posA = q[0], posB = q[1], hwA = q[2], hwB = q[3], vA = q[4], vB = q[5], old = q[6], mc = q[7];
  const float wA = clamp((hwA - fabsf(s - posA)) / 0.02f + 0.5f), wB = clamp((hwB - fabsf(s - posB)) / 0.02f + 0.5f);
  for (int ch = 0; ch < 3; ch++) out[ch] = M1[ch] * (0.02f + vA * wA) + M2[ch] * (0.02f + vB * wB);
  // a short trail where the mover was
  const float wt = clamp((0.07f - fabsf(s - old)) / 0.02f + 0.5f) * (1.0f - (odd ? wB : wA)) * 0.35f * mc * q[8];
  if (wt > 0.0f) addCol(out, odd ? M2 : M1, wt);
  if (!c.reduced) {
    if (!odd) {
      const float ds = (s - q[9]) / 0.035f;  // the spark where they touch
      addWhite(out, q[10] * pix::gauss(c, ds * ds) * q[11]);
    } else {
      addWhite(out, wB * 0.25f * q[12] * q[11]);  // a flash as the leaper lands
    }
  }
}

// the beat is passed along the line, one stick per beat; one stick alone: its two halves take turns
// q: quiet, M1[3]; then for each beat j at 4 + 6j: its colour[3], pour level, edge level, front
inline void beatrelayPrep(const Ctx& c, float* q) {
  q[0] = quiet(c.ba[0]);
  glowCol(c, c.ba[0], c.bn, q + 1);
  const float amp = c.reduced ? 0.55f : 0.95f;
  for (int j = 0; j < 4; j++) {
    float* r = q + 4 + 6 * j;
    const float a = c.ba[j];
    if (a <= 0.0f || a >= 1.6f) continue;
    beatCol(c, c.bn - j, r);
    r[3] = amp * level(c.bl[j]) * beatEnv(a, 0.05f, 0.4f) * (1.0f - a / 1.6f);
    r[4] = (c.reduced ? 0.1f : 0.3f) * level(c.bl[j]);
    r[5] = a / 0.11f;
  }
}
STICKS_PIXEL void beatrelay(float s, int, int, const Ctx& c, float out[3]) {
  float own[28];
  const float* q = frameOf(c, beatrelayPrep, own);
  const int gn = c.gn > 1 ? c.gn : 1;
  const int idx = (int)flo(c.gx * (float)(gn - 1) + 0.5f);
  put(out, q + 1, 0.06f + (idleLevel(c, s) - 0.06f) * q[0]);
  const float upper = smooth01((s - 0.5f) / 0.06f + 0.5f);
  for (int j = 0; j < 4; j++) {
    const float a = c.ba[j];
    if (a <= 0.0f || a >= 1.6f) continue;
    const float* r = q + 4 + 6 * j;
    const int b = c.bn - j;
    float w;
    if (gn > 1) w = ((b % gn) + gn) % gn == idx ? 1.0f : 0.0f;
    else w = ((b % 2) + 2) % 2 == 1 ? upper : 1.0f - upper;
    if (w <= 0.0f) continue;
    // the light is poured in rather than switched on: from the middle of a stick on its own,
    // from the bottom or the top by turns on a stick in a line
    const bool even = ((b % 2) + 2) % 2 == 0;
    const float from = gn > 1 ? (even ? s : 1.0f - s) : fabsf(s - 0.5f) * 2.0f;
    const float front = r[5];
    w *= clamp((front - from) / 0.08f + 0.5f);
    addCol(out, r, r[3] * w);
    const float df = (from - front) / 0.06f;      // a pale edge on the front as it pours
    if (front < 1.3f) addWhite(out, r[4] * w * pix::gauss(c, df * df));
  }
}

// each beat sends a ring of light from the bottom to the top, fading as it climbs
// q: quiet, M1[3]; then for each beat j at 4 + 9j: pos, ring level, white share, its colour[3],
//    foot flare level, top glow level
inline void beatripplePrep(const Ctx& c, float* q) {
  q[0] = quiet(c.ba[0]);
  glowCol(c, c.ba[0], c.bn, q + 1);
  const float lag = c.gn > 1 ? c.gx * 0.18f : 0.0f;  // sweeps across the line
  const float travel = c.reduced ? 1.3f : 0.9f, amp = c.reduced ? 0.5f : 0.95f;
  for (int j = 0; j < 4; j++) {
    float* r = q + 4 + 9 * j;
    const float a = c.ba[j] - lag;
    if (a <= 0.0f || a >= travel * 1.25f) continue;
    const float pos = a / travel;
    r[0] = pos;
    r[1] = amp * level(c.bl[j]) * smooth01(a / 0.04f) * clamp(1.0f - pos / 1.25f);
    r[2] = clamp(1.0f - pos / 0.5f);
    beatCol(c, c.bn - j, r + 3);
    r[6] = (c.reduced ? 0.2f : 0.5f) * level(c.bl[j]) * beatEnv(a, 0.03f, 0.12f);
    r[7] = pos > 1.0f ? amp * 0.6f * level(c.bl[j]) * clamp(1.0f - (pos - 1.0f) / 0.25f) : 0.0f;
  }
}
STICKS_PIXEL void beatripple(float s, int, int, const Ctx& c, float out[3]) {
  float own[40];
  const float* q = frameOf(c, beatripplePrep, own);
  put(out, q + 1, 0.05f + (idleLevel(c, s) - 0.05f) * q[0]);
  const float lag = c.gn > 1 ? c.gx * 0.18f : 0.0f;
  const float travel = c.reduced ? 1.3f : 0.9f, wd = c.reduced ? 0.09f : 0.06f;
  for (int j = 0; j < 4; j++) {
    const float a = c.ba[j] - lag;
    if (a <= 0.0f || a >= travel * 1.25f) continue;
    const float* r = q + 4 + 9 * j;
    const float pos = r[0];
    const float* M2 = r + 3;
    const float x = c.fast ? approx::div(s - pos, s < pos ? wd * 2.5f : wd) : (s - pos) / (s < pos ? wd * 2.5f : wd);  // a longer tail below the ring
    const float v = r[1] * pix::gauss(c, x * x);
    addCol(out, M2, v);
    addWhite(out, v * 0.35f * r[2]);                       // the ring leaves the bottom white-hot
    const float dfo = s / 0.07f;                           // the foot of the stick flares as the ring leaves
    addCol(out, M2, r[6] * pix::gauss(c, dfo * dfo));
    if (pos > 1.0f) {                                      // and the top glows as the ring goes out of it
      const float dt = (1.0f - s) / 0.08f;
      addCol(out, M2, r[7] * pix::gauss(c, dt * dt));
    }
  }
}

// ---- Living Day: the day cycle of an earlier LED pole, ported from a WLED effect, reworked for
// 0.9.13's power limit (AIL-217) and redrawn in 0.9.17 for what a long stick shows. Fixed colors, so
// the color setting does not change it.
//  - Four scenes of three minutes of effect time: bands climbing, drifting pools, a comet and a
//    quiet ribbon, in a cycle of 12 minutes. Every period in it divides 12 minutes, so the cycle
//    repeats exactly.
//  - The time of day (c.wall) sets two levels, worked out every minute:
//    the morph from day to evening, which warms the colors and moves to a slower copy of each
//    scene, and the gain, which dims the stick. It is dark from 22:30 to 7:00.
//  - In the first 9 s of each hour a wave of light climbs the stick. (A clock drawn at
//    the top was taken out in 0.9.16: it read as two bright lines, not a clock.)
//  - Without the time of day: the day look at full gain, and no wave.
// Drawn for 30 pictures a second and 255 steps (0.9.17). A 1,008-LED stick on a 3 A supply has
// light for about a fifth of its LEDs at a quarter level. Spread over the whole stick as soft glows
// (0.9.13 to 0.9.16), that light sat on steps 1 to 20 of 255: more than half the lit LEDs were on
// the lowest seven steps, which a long stick rounds, so slow movement showed as hundreds of LEDs a
// second jumping a whole step, and the rest flickered between two low steps. So:
//  - Each scene is a few shapes of light over a dark stick: full in the middle, 0.4 at the ends,
//    then to nothing over a short edge (livingdayBody). Lit LEDs sit around step 64 at 100 %, where a
//    step is 2 % and the dithering does not show; only the few LEDs of an edge pass the low steps.
//  - Nothing fades slowly. A scene gives way to the next by its shapes shrinking while the next
//    one's grow, at full level. The evening dims mostly by shorter shapes (the level is the fourth
//    root of the gain), and the slower evening copy takes over the same way, in a few minutes.
//  - What moves is an edge at a high level, so a part of an LED's length shows as a part of many
//    steps: movement is smooth at any speed from standing still to a few LEDs a picture.
//  - At 100 % no scene asks for more than a 1,008-LED stick's supply gives, so the limit is never
//    reached and every stick shows the same picture. The scenes are levelled to the same light.
// The strip squares the value it is given (gamma 2, src/lights.cpp), so the pixel gives the square
// root of the light worked out here.

static const float LD_GOLD[3] = {1.0f, 0.38f, 0.035f};
static const float LD_IVORY[3] = {1.0f, 0.76f, 0.42f};
static const float LD_EMBER[3] = {1.0f, 0.10f, 0.005f};
static const float LD_POOLH[3] = {0.032f, 0.040f, 0.048f};   // half of each pool's length, of the stick
static const int LD_DAY = 18, LD_EVE = 34;     // where each copy of the movement starts in q (16 each)
static const int LD_LVL = 50;                  // level and length for the time of day in q
static const int LD_AMT = 52;                  // four lengths (day and evening copy, scene and next), then one over each
// Each scene's level at full gain, the light of the middle of a shape: bands, pools, comet, ribbon.
// Set so the four ask for about the same light at 100 % (test/livingday prints it).
static const float LD_K[4] = {0.25f, 0.25f, 0.25f, 0.25f};
static const float LD_EDGE_INV = 1.0f / 0.014f;   // one over the length of a shape's edge, of the stick
static const float LD_WAVE = 0.38f;               // the hour's wave, its level
static const float LD_DUCK = 0.7f;                // how much of the rest gives way to it
// Below this much red light the LED's green rounds to 0 before its red, on a long stick most of all,
// and gold shows as dark red. Light that dim is left out: at full brightness the cut is at about
// step 2 of the red, where the green still rounds to 1.
static const float LD_TOE = 0.008f;

// Morph and gain (0..255) at the time of day m (minutes after midnight). At 7:00
// they would jump (the gain from 0 to 96), so there the gain is eased over 30 s and the morph over
// 60 s.
inline void livingdayLevels(float m, float* morph, float* gain) {
  if (!(m >= 0.0f && m < 1440.0f)) { *morph = 0.0f; *gain = 255.0f; return; }
  if (m < 420.0f || m >= 1350.0f) *gain = 0.0f;
  else if (m < 480.0f) *gain = 96.0f + 159.0f * smooth01((m - 420.0f) / 60.0f);
  else if (m < 990.0f) *gain = 255.0f;
  else if (m < 1080.0f) *gain = 255.0f - 75.0f * smooth01((m - 990.0f) / 90.0f);
  else if (m < 1170.0f) *gain = 180.0f - 84.0f * smooth01((m - 1080.0f) / 90.0f);
  else if (m < 1320.0f) *gain = 96.0f - 56.0f * smooth01((m - 1170.0f) / 150.0f);
  else *gain = 40.0f * (1.0f - smooth01((m - 1320.0f) / 30.0f));
  if (m < 420.0f || m >= 1170.0f) *morph = 255.0f;
  else if (m < 480.0f) *morph = 128.0f * (1.0f - smooth01((m - 420.0f) / 60.0f));
  else if (m < 990.0f) *morph = 0.0f;
  else if (m < 1080.0f) *morph = 128.0f * smooth01((m - 990.0f) / 90.0f);
  else *morph = 128.0f + 127.0f * smooth01((m - 1080.0f) / 90.0f);
  if (m >= 420.0f && m < 421.0f) {
    *morph = 255.0f + (*morph - 255.0f) * smooth01(m - 420.0f);
    *gain *= smooth01((m - 420.0f) * 2.0f);
  }
}

// The level and the length of the shapes for the gain g (0..1). The light is g: the level is its
// fourth root and the length the rest, so the evening dims mostly by lighting less of the stick, and
// what is lit stays well up the LED's scale (at a sixth of the light the level is still 0.63).
inline void livingdayConcentrate(float g, float* length, float* level) {
  const float l = sqrtf(sqrtf(g));
  *level = l;
  *length = l > 0.0f ? g / l : 0.0f;
}

// One copy of the scenes' movement at ph seconds into the cycle, into m: band place (0..1 of a band's
// spacing), pool centres[3], half of each pool's length[3], comet head, (one spare), ribbon centre,
// half the ribbon's length, one over each pool's half length[3], one over the ribbon's. The periods
// are in seconds; tail is the comet's length at this time of day, so the next one starts up the stick
// as the last LED of this one's tail leaves the top.
inline void livingdayMove(float ph, float band, float pool, float comet, float quiet, float tail, float* m) {
  m[0] = frac(ph / band);
  const float pp = TAU * frac(ph / pool);
  for (int j = 0; j < 3; j++) {
    m[1 + j] = 0.16f + (float)j * 0.33f + 0.10f * sinf(pp + (float)j * 2.1f);
    m[4 + j] = LD_POOLH[j] * (0.75f + 0.25f * sinf(pp * 2.0f + (float)j));
    m[11 + j] = 1.0f / m[4 + j];
  }
  const float x = ph - flo(ph / comet) * comet;  // seconds into the comet's climb
  m[7] = x / comet * (1.014f + tail) - 0.014f;   // from under the foot to its tail's length past the top
  m[8] = 0.0f;
  const float qp = TAU * frac(ph / quiet);
  m[9] = 0.5f + 0.24f * sinf(qp);
  m[10] = 0.107f * (0.8f + 0.2f * sinf(qp * 2.0f + 1.0f));
  m[14] = 1.0f / m[10];
  m[15] = 0.0f;
}

// q: evening share, gain, scene, next scene, share of the next, warm[3] at 5, dark[3] at 8, wave
// level, wave centre, (13 to 17 spare); the day's movement at 18 and the evening's at 34
// (livingdayMove); level and length at 50; the four lengths at 52 and one over each at 56.
inline void livingdayPrep(const Ctx& c, float* q) {
  // Seconds into the 12-minute cycle. c.t less its whole cycles is exact in float, so the cycle
  // keeps its place after days of effect time.
  float ph = c.t - flo(c.t * (1.0f / 720.0f)) * 720.0f;
  if (ph < 0.0f) ph += 720.0f;
  if (ph >= 720.0f) ph -= 720.0f;
  if (!(ph >= 0.0f && ph < 720.0f)) ph = 0.0f;
  float scene = flo(ph * (1.0f / 180.0f));
  if (scene > 3.0f) scene = 3.0f;
  q[2] = scene;
  q[3] = scene >= 3.0f ? 0.0f : scene + 1.0f;
  q[4] = smooth01((ph - scene * 180.0f - 150.0f) / 30.0f);
  float morph, gain;
  livingdayLevels(c.wall, &morph, &gain);
  const float mo = clamp(morph / 255.0f);
  q[0] = smooth01((mo - 0.60f) / 0.04f);   // the slower copy takes over in a few minutes, about 18:15
  q[1] = clamp(gain / 255.0f);
  const float fw = smooth01(mo * 1.7f);
  for (int ch = 0; ch < 3; ch++) {
    q[5 + ch] = LD_IVORY[ch] + (LD_GOLD[ch] - LD_IVORY[ch]) * fw;
    q[8 + ch] = LD_GOLD[ch] + (LD_EMBER[ch] - LD_GOLD[ch]) * mo;
  }
  livingdayConcentrate(q[1], &q[LD_LVL + 1], &q[LD_LVL]);
  // How long each scene's shapes are: the day's copy and the evening's by their shares, the scene
  // and the next one by how far the change has gone, all by the time of day. Shapes change places
  // by growing and shrinking at full level, never by fading through the LED's lowest steps.
  for (int k = 0; k < 2; k++) {
    const float share = q[LD_LVL + 1] * (k ? q[0] : 1.0f - q[0]);
    for (int w = 0; w < 2; w++) {
      float a = share * (w ? q[4] : 1.0f - q[4]);
      if (!(a > 0.004f)) a = 0.0f;
      q[LD_AMT + 2 * k + w] = a;
      q[LD_AMT + 4 + 2 * k + w] = a > 0.0f ? 1.0f / a : 0.0f;
    }
  }
  q[11] = q[12] = q[13] = q[14] = q[15] = q[16] = q[17] = 0.0f;
  const float w = c.wall;
  if (w >= 0.0f && w < 1440.0f) {
    const float hf = flo(w / 60.0f);
    float minute = w - hf * 60.0f;
    if (minute < 0.0f) minute = 0.0f;
    const float sec = minute * 60.0f;
    if (sec < 9.0f) {
      const float sw = sec / 9.0f;
      q[11] = smooth01(sw * 8.0f) * smooth01((1.0f - sw) * 8.0f);
      q[12] = -0.12f + 1.24f * sw;
    }
  }
  livingdayMove(ph, 24.0f, 90.0f, 40.0f, 60.0f, 0.30f * q[LD_LVL + 1], q + LD_DAY);
  livingdayMove(ph, 72.0f, 180.0f, 120.0f, 120.0f, 0.30f * q[LD_LVL + 1], q + LD_EVE);
}

// A shape of light at d from its middle, h half its length (invH one over it): 1 in the middle, 0.4
// at its ends, then to nothing over a short edge (LD_EDGE, or 0.6 of h on a short shape). core is how
// far the color is from the rim's toward the middle's.
STICKS_PIXEL float livingdayBody(float d, float h, float invH, float* core) {
  if (!(d < h)) { *core = 0.0f; return 0.0f; }
  const float r = d * invH;
  const float k = invH * (1.0f / 0.6f);
  const float x = (h - d) * (k > LD_EDGE_INV ? k : LD_EDGE_INV);
  const float e = x >= 1.0f ? 1.0f : x * x * (3.0f - 2.0f * x);
  const float cc = 1.0f - r * r;
  *core = cc * cc;
  return (0.4f + 0.6f * cc) * e;
}

// One scene at z (0 bottom, 1 top) for the movement m, with its shapes at A of their full length
// (invA one over it), its light added to out.
STICKS_PIXEL void livingdayScene(const Ctx& c, const float* q, const float* m, int scene, float A, float invA, float z,
                                 float out[3]) {
  const float* warm = q + 5;
  const float* dark = q + 8;
  const float amp = LD_K[scene] * (A < 0.08f ? A * 12.5f : 1.0f);   // a shape a few LEDs long goes out
  float v = 0.0f, core = 0.0f;
  switch (scene) {
    case 0: {  // bands climb, and a lighter color runs down through them
      const float u = frac(2.2f * z - m[0]);
      const float d = (u < 0.5f ? 0.5f - u : u - 0.5f) * (1.0f / 2.2f);
      v = livingdayBody(d, 0.045f * A, invA * (1.0f / 0.045f), &core);
      if (v > 0.0f) {
        const float hl = 0.5f + 0.5f * pix::sin(c, TAU * (0.8f * z + 2.0f * m[0]));
        core *= 0.3f + 0.7f * hl * hl;
      }
      break;
    }
    case 1: {  // three pools drift slowly and swell, with dark between them
      for (int j = 0; j < 3; j++) {
        float cj;
        const float d = z - m[1 + j];
        const float vj = livingdayBody(d < 0.0f ? -d : d, m[4 + j] * A, m[11 + j] * invA, &cj);
        if (vj > v) { v = vj; core = cj; }
      }
      break;
    }
    case 2: {  // one comet climbs: a light head, a tail that cools and ends
      const float len = 0.30f * A;
      const float back = m[7] - z;               // how far below the head
      if (!(back > -0.014f && back < len)) return;
      if (back < 0.0f) {                         // the head's front edge
        const float x = (back + 0.014f) * LD_EDGE_INV;
        const float e = x * x * (3.0f - 2.0f * x) * amp;
        for (int ch = 0; ch < 3; ch++) out[ch] += warm[ch] * e;
        return;
      }
      const float w = back * invA * (1.0f / 0.30f);   // 0 at the head, 1 at the tail's end
      const float x = (len - back) * LD_EDGE_INV;
      const float e = (x >= 1.0f ? 1.0f : x * x * (3.0f - 2.0f * x)) * (1.0f - 0.6f * w) * amp;
      if (w < 0.3f) {
        const float f = w * (1.0f / 0.3f);
        for (int ch = 0; ch < 3; ch++) out[ch] += (warm[ch] + (dark[ch] - warm[ch]) * f) * e;
      } else {
        const float f = (w - 0.3f) * 1.0f;
        for (int ch = 0; ch < 3; ch++) out[ch] += (dark[ch] + (LD_EMBER[ch] - dark[ch]) * f) * e;
      }
      return;
    }
    default: {  // the quiet one: a long ribbon that sways and swells
      const float d = z - m[9];
      v = livingdayBody(d < 0.0f ? -d : d, m[10] * A, m[14] * invA, &core);
    }
  }
  if (!(v > 0.0f)) return;
  v *= amp;
  for (int ch = 0; ch < 3; ch++) out[ch] += (dark[ch] + (warm[ch] - dark[ch]) * core) * v;
}

STICKS_PIXEL void livingday(float s, int i, int n, const Ctx& c, float out[3]) {
  (void)i; (void)n;
  float own[60];
  const float* q = frameOf(c, livingdayPrep, own);
  if (!(q[1] > 0.0f)) { out[0] = out[1] = out[2] = 0.0f; return; }   // the night: dark
  float col[3];
  col[0] = col[1] = col[2] = 0.0f;
  for (int k = 0; k < 2; k++) {                  // the day's movement, then the evening's
    const float* m = q + (k ? LD_EVE : LD_DAY);
    for (int w = 0; w < 2; w++) {                // the scene, then the one it is changing to
      const float A = q[LD_AMT + 2 * k + w];
      if (A > 0.0f) livingdayScene(c, q, m, (int)(w ? q[3] : q[2]), A, q[LD_AMT + 4 + 2 * k + w], s, col);
    }
  }
  // while the hour's wave climbs, the rest gives way to it, so the wave stands out and the stick
  // still asks for no more than the supply gives
  const float body = q[LD_LVL] * (1.0f - LD_DUCK * q[11]);
  for (int ch = 0; ch < 3; ch++) col[ch] *= body;
  if (q[11] > 0.0f) {                            // the hour's wave
    float core;
    const float d = s - q[12];
    const float w = LD_WAVE * q[11] * q[LD_LVL] * livingdayBody(d < 0.0f ? -d : d, 0.05f, 1.0f / 0.05f, &core);
    col[0] += w; col[1] += 0.61f * w; col[2] += 0.2f * w;
  }
  if (col[0] < LD_TOE) col[0] = col[1] = col[2] = 0.0f;   // red is always the largest of the three here
  for (int ch = 0; ch < 3; ch++) out[ch] = pix::sqrt(c, clamp(col[ch]));
}

// ---- Celebrate (0.9.18): fireworks drawn for a long stick. A 1,008-LED stick on 3 A can light
// about 50 LEDs fully, so an effect that lights the whole stick (Confetti, the cues) is dimmed to a
// quarter by the current limit. Here few LEDs are lit, high on the scale but a notch under full
// (sparks at 0.8, about two thirds of the light of a full LED; the owner found full too bright).
// 0.9.21, after 0.9.20's two equal busy shells lost what the first one had: the lead is again the big
// round shell of 0.9.18, every 2 s, with its wide arcs and a full white flash, and the dark between
// bursts is kept. What is new sits around it: flying sparks drag a short tail that ends in a cut
// (no long dim fade: the low steps look rough at 30 pictures a second), a spark ends in a glitter,
// one shell in five is a willow and one in five two breaks side by side, and about every other
// round a small second shell of six sparks goes up beside the lead. The chosen color (the second
// shell a little paler), or two palette colors.
// q: color[3] of each shell, half a spark's length at 6 and one over its edge at 7, then per shell
// 44 floats from 8: rocket head, rocket on, burst place, half the flash's length, white share,
// where its sparks start and end, a spare, then each spark's place (+8), level (+20) and tail (+32).
// A color that takes more current has shorter sparks, so none reaches the limit.
static const int CB_N = 10, CB_L = 2, CB_B = 44;
static const float CB_SLOT = 2.0f, CB_CLIMB = 0.45f, CB_LV = 0.8f;
static const float CB_HOT[3] = {1.0f, 0.9f, 0.7f};
// One spark of a shell that spreads: its place, and the tail it drags behind (signed, against its speed).
inline void celebrateFly(float* L, int j, float from, float reach, float e, float b, float sink, float tailK, float tailMax, float tk) {
  const float dir = (j & 1) ? -1.0f : 1.0f;
  L[8 + j] = from + dir * reach * (1.0f - e) - sink * b * b;
  float tl = -(dir * reach * 3.2f * e - 2.0f * sink * b) * tailK;
  tailMax *= tk;
  if (tl > tailMax) tl = tailMax;
  if (tl < -tailMax) tl = -tailMax;
  L[32 + j] = tl;
}
inline void celebrateLayer(const Ctx& c, int idx, int l, float h, float* L) {
  const float tk = h * (1.0f / 0.003f);         // a color that takes more current: shorter tails too
  const float u = c.t / CB_SLOT - 0.5f * (float)idx - (l ? 0.55f : 0.0f);
  const float slotf = flo(u);
  const int32_t sl = (int32_t)slotf * 2 + l;
  const float age = (u - slotf) * CB_SLOT;
  const float apex = l ? 0.3f + 0.55f * hash(sl, idx, 71) : 0.5f + 0.3f * hash(sl, idx, 71);
  L[0] = -9.0f; L[1] = 0.0f; L[2] = apex; L[3] = 0.0f; L[4] = 0.0f; L[5] = 2.0f; L[6] = -1.0f; L[7] = 0.0f;
  for (int j = 0; j < CB_N; j++) { L[8 + j] = 0.0f; L[20 + j] = 0.0f; L[32 + j] = 0.0f; }
  if (l && !(hash(sl, idx, 76) < 0.55f)) return; // the small second shell comes about every other round
  if (age < CB_CLIMB) {
    const float r = 1.0f - age / CB_CLIMB;
    L[0] = apex * (1.0f - r * r);
    L[1] = 1.0f;
    return;
  }
  const float b = age - CB_CLIMB;
  L[3] = b < 0.15f ? (l ? 0.005f : 0.010f) * (1.0f - b / 0.15f) : 0.0f;
  L[4] = b < 0.2f ? 0.5f * (1.0f - b / 0.2f) : 0.0f;
  const float kind = hash(sl, idx, 74);
  const float e = expf(-3.2f * b);
  const int32_t tick = (int32_t)flo(b * 15.0f);
  if (!l && !(kind < 0.8f)) {                    // two breaks: a small one, then a second beside it
    const float b2 = b - 0.4f;
    const float e2 = b2 > 0.0f ? expf(-3.2f * b2) : 1.0f;
    const float apex2 = apex + (hash(sl, idx, 75) < 0.5f ? -0.2f : 0.2f);
    for (int j = 0; j < CB_N; j++) {
      const bool late = j >= 6;
      const int k = late ? j - 6 : j;
      const float reach = 0.05f + 0.05f * (float)(k >> 1) + 0.03f * hash(sl, j, 72);
      const float life = 0.7f + 0.5f * hash(sl, j, 73);
      const float bb = late ? b2 : b;
      if (!(bb > 0.0f)) continue;
      celebrateFly(L, j, late ? apex2 : apex, reach, late ? e2 : e, bb, 0.05f, 0.03f, 0.006f, tk);
      if (bb < life) L[20 + j] = (bb > life * 0.6f && hash(sl, j, 80 + tick) < 0.4f) ? 0.0f : 1.0f;
    }
  } else {                                       // the big round shell of 0.9.18, a willow, or the small second shell
    const bool willow = !l && !(kind < 0.6f);
    const int n = l ? 6 : CB_N;
    const int32_t tg = (int32_t)flo(b * 20.0f);
    for (int j = 0; j < n; j++) {
      const float hr = hash(sl, j, 72), hl = hash(sl, j, 73);
      const float reach = l ? 0.03f + 0.03f * (float)(j >> 1) + 0.02f * hr
                        : willow ? 0.04f + 0.03f * (float)(j >> 1) + 0.02f * hr
                                 : 0.07f + 0.075f * (float)(j >> 1) + 0.04f * hr;
      const float life = l ? 0.5f + 0.4f * hl : willow ? 1.1f + 0.4f * hl : 0.75f + 0.65f * hl;
      celebrateFly(L, j, apex, reach, e, b, willow ? 0.11f : 0.05f, willow ? 0.06f : 0.03f, willow ? 0.012f : 0.006f, tk);
      if (b < life) {
        L[20 + j] = (b > life * 0.6f && hash(sl, j, 80 + tick) < 0.4f) ? 0.0f : 1.0f;
      } else if (!l && b < life + 0.35f && hash(sl, j, 400 + tg) < 0.5f) {   // it ends in a glitter
        L[20 + j] = 1.0f;
        L[8 + j] += (hash(sl, j, 500 + tg) - 0.5f) * 0.02f;
        L[32 + j] = 0.0f;
      }
    }
  }
  float lo = 2.0f, hi = -1.0f;                   // where this shell's sparks are, so the rest of the stick skips them
  for (int j = 0; j < CB_N; j++) {
    if (!(L[20 + j] > 0.0f)) continue;
    const float p = L[8 + j], t = L[32 + j];
    const float a0 = (t < 0.0f ? p + t : p) - h, a1 = (t > 0.0f ? p + t : p) + h;
    if (a0 < lo) lo = a0;
    if (a1 > hi) hi = a1;
  }
  L[5] = lo; L[6] = hi;
}
inline void celebratePrep(const Ctx& c, float* q) {
  const int idx = (int)flo(c.gx * (float)(c.gn - 1) + 0.5f);
  const float u = c.t / CB_SLOT - 0.5f * (float)idx;
  const float slotf = flo(u);
  const float x = frac(0.17f * (slotf - flo(slotf / 600.0f) * 600.0f) + 0.31f * (float)idx);
  base(c, x, q);
  if (c.hasColor) {                              // the second shell: the chosen color, paler
    for (int ch = 0; ch < 3; ch++) q[3 + ch] = q[ch] + (CB_HOT[ch] - q[ch]) * 0.2f;
  } else {
    base(c, frac(x + 0.37f), q + 3);
  }
  float cost = q[0] * q[0] + q[1] * q[1] + q[2] * q[2];
  const float cost2 = q[3] * q[3] + q[4] * q[4] + q[5] * q[5];
  if (cost2 > cost) cost = cost2;
  q[6] = 0.003f * (cost > 1.0f ? 1.0f / cost : 1.0f);
  q[7] = 1.0f / (0.43f * q[6]);
  for (int l = 0; l < CB_L; l++) celebrateLayer(c, idx, l, q[6], q + 8 + CB_B * l);
}
STICKS_PIXEL void celebrate(float s, int, int, const Ctx& c, float out[3]) {
  float own[8 + CB_L * CB_B];
  const float* q = frameOf(c, celebratePrep, own);
  out[0] = out[1] = out[2] = 0.0f;
  for (int l = 0; l < CB_L; l++) {
    const float* L = q + 8 + CB_B * l;
    const float* col = q + 3 * l;
    if (L[1] > 0.0f) {                           // the rocket: a white head, a short tail in the color
      const float back = L[0] - s;
      if (back > -0.004f && back < 0.06f) {
        if (back < 0.006f) {
          const float e = (back < 0.0f ? (back + 0.004f) * 250.0f : 1.0f) * 0.9f;
          out[0] += CB_HOT[0] * e; out[1] += CB_HOT[1] * e; out[2] += CB_HOT[2] * e;
        } else {
          const float v = 0.45f - 0.22f * (back * (1.0f / 0.06f));
          out[0] += col[0] * v; out[1] += col[1] * v; out[2] += col[2] * v;
        }
      }
      continue;
    }
    float fl = 0.0f;
    if (L[3] > 0.0f) {                           // the flash, shrinking
      const float d = s < L[2] ? L[2] - s : s - L[2];
      if (d < L[3]) {
        const float x = (L[3] - d) * (1.0f / 0.003f);
        fl = x < 1.0f ? x : 1.0f;
      }
    }
    float m = 0.0f;                              // sparks of one shell do not add up where they cross
    if (s >= L[5] && s <= L[6])
    for (int j = 0; j < CB_N; j++) {             // the sparks and their tails
      const float lv = L[20 + j];
      if (!(lv > m)) continue;
      const float rel = s - L[8 + j];
      const float d = rel < 0.0f ? -rel : rel;
      float v = 0.0f;
      if (d < q[6]) { const float x = (q[6] - d) * q[7]; v = x < 1.0f ? x : 1.0f; }
      const float tl = L[32 + j];
      if (tl > 0.0f ? (rel > 0.0f && rel < tl) : (rel < 0.0f && rel > tl)) {
        const float tv = 0.7f - 0.2f * (rel / tl);
        if (tv > v) v = tv;
      }
      v *= lv;
      if (v > m) m = v;
    }
    m *= CB_LV;
    for (int ch = 0; ch < 3; ch++) {
      const float a = (col[ch] + (CB_HOT[ch] - col[ch]) * L[4]) * m, f = CB_HOT[ch] * fl;
      out[ch] += a > f ? a : f;
    }
  }
  for (int ch = 0; ch < 3; ch++) if (out[ch] > 1.0f) out[ch] = 1.0f;
}

// Each effect's pixel function for a short stick, in internal RAM (0.9.11): with the library maths
// there too (tools/libm_iram.py) only the small helpers are left in flash, so where the linker puts
// things no longer decides how fast an effect draws. Each is the effect's own function, inlined whole.
#define STICKS_SHORT(name) \
  STICKS_SHORT_FN void name##Short(float s, int i, int n, const Ctx& c, float out[3]) { name(s, i, n, c, out); }
STICKS_SHORT(ripple)
STICKS_SHORT(newyear)
STICKS_SHORT(insync)
STICKS_SHORT(thump)
STICKS_SHORT(meter)
#undef STICKS_SHORT

}  // namespace detail
}  // namespace fx

#include "fx2.h"  // the V2 effects, in namespace fx::v2
#include "kinetic.h"
#include "darkroom.h"

namespace fx {

// Same order as EFFECTS in the JS, and it must stay so: a parade song's look cues name an effect by
// its place in this list (src/parade.h). Every effect but Ripple, New Year, Thump, Meter and the sync
// check is V2.
static const Effect EFFECTS[COUNT] = {
  {"rainbow",    "Rainbow",      v2::rainbowShort, false, v2::rainbowPrep, flat<v2::rainbow>, true},
  {"comet",      "Comet",        v2::cometShort, false, v2::cometPrep, flat<v2::comet>, true},
  {"sparkle",    "Sparkle",      v2::sparkleShort, false, v2::sparklePrep, flat<v2::sparkle>, true},
  {"breathe",    "Breathe",      v2::breatheShort, false, v2::breathePrep, flat<v2::breathe>, true},
  {"wipe",       "Color Wipe",   v2::wipeShort, false, v2::wipePrep, flat<v2::wipe>, true},
  {"pulse",      "Pulse",        v2::pulseShort, false, v2::pulsePrep, flat<v2::pulse>, true},
  {"chase",      "Chase",        v2::chaseShort, false, v2::chasePrep, flat<v2::chase>, true},
  {"wave",       "Wave",         v2::waveShort, false, v2::wavePrep, flat<v2::wave>, true},
  {"scanner",    "Scanner",      v2::scannerShort, false, v2::scannerPrep, flat<v2::scanner>, true},
  {"plasma",     "Plasma",       v2::plasmaShort, false, v2::plasmaPrep, flat<v2::plasma>, true},
  {"confetti",   "Confetti",     v2::confettiShort, false, v2::confettiPrep, flat<v2::confetti>, true},
  {"relay",      "Relay",        v2::relayShort, false, v2::relayPrep, flat<v2::relay>, true},
  {"snake",      "Snake",        v2::snakeShort, false, v2::snakePrep, flat<v2::snake>, true},
  {"pingpong",   "Ping Pong",    v2::pingpongShort, false, v2::pingpongPrep, flat<v2::pingpong>, true},
  {"ripple",     "Ripple",       detail::rippleShort, false, nullptr, flat<detail::ripple>, false},
  {"rain",       "Rain",         v2::rainShort, false, v2::rainPrep, flat<v2::rain>, true},
  {"aurora",     "Aurora",       v2::auroraShort, false, v2::auroraPrep, flat<v2::aurora>, true},
  {"stack",      "Stack",        v2::stackShort, false, v2::stackPrep, flat<v2::stack>, true},
  {"stripes",    "Stripes",      v2::stripesShort, false, v2::stripesPrep, flat<v2::stripes>, true},
  {"livingday",  "Living Day",   v2::livingdayShort, false, v2::livingdayPrep, flat<v2::livingday>, true},
  {"celebrate",  "Celebrate",    v2::celebrateShort, false, v2::celebratePrep, flat<v2::celebrate>, true},
  {"fire",       "Fire",         v2::fireShort, false, v2::firePrep, flat<v2::fire>, true},
  {"harvest",    "Thanksgiving", v2::harvestShort, false, v2::harvestPrep, flat<v2::harvest>, true},   // ids are at most 11 characters (model.h)
  {"candle",     "Candlelight",  v2::candleShort, false, v2::candlePrep, flat<v2::candle>, true},
  {"halloween",  "Halloween",    v2::halloweenShort, false, v2::halloweenPrep, flat<v2::halloween>, true},
  {"christmas",  "Christmas",    v2::christmasShort, false, v2::christmasPrep, flat<v2::christmas>, true},
  {"snow",       "Snowfall",     v2::snowShort, false, v2::snowPrep, flat<v2::snow>, true},
  {"valentine",  "Valentine",    v2::valentineShort, false, v2::valentinePrep, flat<v2::valentine>, true},
  {"newyear",    "New Year",     detail::newyearShort, false, detail::newyearPrep, flat<detail::newyear>, false},
  {"insync",     "Sync check",   detail::insyncShort, false, detail::insyncPrep, flat<detail::insync>, false},
  {"thump",      "Thump",        detail::thumpShort, true, detail::thumpPrep, flat<detail::thump>, false},
  {"meter",      "Meter",        detail::meterShort, true, detail::meterPrep, flat<detail::meter>, false},
  {"sparks",     "Sparks",       v2::sparksShort, true, v2::sparksPrep, flat<v2::sparks>, true},
  {"hop",        "Hop",          v2::hopShort, true, v2::hopPrep, flat<v2::hop>, true},
  {"beatrelay",  "Beat Relay",   v2::beatrelayShort, true, v2::beatrelayPrep, flat<v2::beatrelay>, true},
  {"beatripple", "Beat Ripple",  v2::beatrippleShort, true, v2::beatripplePrep, flat<v2::beatripple>, true},
  {"orrery", "Orrery", kinetic::orrery, false, kinetic::orreryPrep, flat<kinetic::orrery>, true},
  {"locksmith", "Locksmith", kinetic::locksmith, false, kinetic::locksmithPrep, flat<kinetic::locksmith>, true},
  {"murmur", "Murmur", kinetic::murmur, false, kinetic::murmurPrep, flat<kinetic::murmur>, true},
  {"counter", "Counterweight", kinetic::counter, false, kinetic::counterPrep, flat<kinetic::counter>, true},
  {"eclipse", "Eclipse", kinetic::eclipse, false, kinetic::eclipsePrep, flat<kinetic::eclipse>, true},
  {"imprint", "Imprint", kinetic::imprint, false, kinetic::imprintPrep, flat<kinetic::imprint>, true},
  {"refrain", "Refrain", kinetic::refrain, true, kinetic::refrainPrep, flat<kinetic::refrain>, true},
  {"swell", "Swell", dark::swell, false, dark::swellPrep, flat<dark::swell>, true},
  {"gather", "Gather", dark::gather, false, dark::gatherPrep, flat<dark::gather>, true},
  {"arch", "Arch", dark::arch, false, dark::archPrep, flat<dark::arch>, true},
  {"lighthouse", "Lighthouse", dark::lighthouse, false, dark::lighthousePrep, flat<dark::lighthouse>, true},
  {"unison", "Unison", dark::unison, false, dark::unisonPrep, flat<dark::unison>, true},
  {"morse", "Morse", dark::morse, false, dark::morsePrep, flat<dark::morse>, true},
  {"plumb", "Plumb", dark::plumb, false, dark::plumbPrep, flat<dark::plumb>, true},
  {"loom", "Loom", dark::loom, false, dark::loomPrep, flat<dark::loom>, true},
  {"arrival", "Arrival", dark::arrival, false, dark::arrivalPrep, flat<dark::arrival>, true},
  {"duet", "Duet", dark::duet, false, dark::duetPrep, flat<dark::duet>, true},
  {"shutter", "Shutter", dark::shutter, false, dark::shutterPrep, flat<dark::shutter>, true},
  {"flashbulbs", "Flashbulbs", dark::flashbulbs, false, dark::flashbulbsPrep, flat<dark::flashbulbs>, true},
  {"blackout", "Blackout", dark::blackout, true, dark::blackoutPrep, flat<dark::blackout>, true},
  {"surge", "Surge", dark::surge, true, dark::surgePrep, flat<dark::surge>, true},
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

// Pop lights the whole stick alike: its level, worked out once a picture (e >= 0).
inline float cuePop(float e) { return e < 1.2f ? expf(-e * 4.0f) * 1.2f : 0.0f; }

// One pixel of a cue whose pop level is already known (cuePaint), or of any cue (cuePixel).
inline void cuePaint(int kind, float e, float s, int idx, int gn, const float col[3], float out[3], float pop, bool fast) {
  if (e < 0.0f) return;
  if (kind == 3) {
    const float v = pop;
    out[0] += col[0] * v; out[1] += col[1] * v; out[2] += col[2] * v;
    return;
  }
  const float steps = kind == 2 ? fabsf((float)idx - (float)(gn - 1) * 0.5f) : (float)idx;
  const float go = (e - steps * CUE_STEP[kind]) * CUE_SPEED[kind];
  if (kind == 1) {  // Wave: a wide soft band, no bright head
    if (go < 0.0f || go > WAVE_TRAVEL) return;
    const float b = fast ? approx::div(s - (go - 0.35f), 0.17f) : (s - (go - 0.35f)) / 0.17f;
    const float v = pix::gauss(fast, b * b);
    out[0] += col[0] * v; out[1] += col[1] * v; out[2] += col[2] * v;
    return;
  }
  const float at = kind == 2 ? fabsf(s - 0.5f) * 2.0f : s;  // Burst measures from the middle of the stick
  const float d = -0.04f + go - at;                         // how far behind the comet's head
  if (d < 0.0f || d > 0.34f) return;
  float w = 1.0f - (fast ? approx::div(d, 0.34f) : d / 0.34f);
  w = w * w * w * 1.25f;
  const float hot = d < 0.03f ? (1.0f - (fast ? approx::div(d, 0.03f) : d / 0.03f)) * 0.9f : 0.0f;
  out[0] += col[0] * w + hot; out[1] += col[1] * w + hot; out[2] += col[2] * w + hot;
}

inline void cuePixel(int kind, float e, float s, int idx, int gn, const float col[3], float out[3]) {
  if (e < 0.0f) return;
  cuePaint(kind, e, s, idx, gn, col, out, kind == 3 ? cuePop(e) : 0.0f, false);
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

}  // namespace fx

#endif  // STICKS_EFFECTS_H
