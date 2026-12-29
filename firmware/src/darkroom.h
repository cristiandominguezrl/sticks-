// Dark Room for Sticks! V2. Include from effects.h immediately after kinetic.h.
// Effects for a dark room: most of the stick is off most of the time, Auto is white, and a hit is
// short with black after it. Drawn with Kinetic's strokes and light budget.
// app/web/js/darkroom.js has the same drawings; keep the two in step.
#ifndef STICKS_DARKROOM_H
#define STICKS_DARKROOM_H

namespace fx {
namespace dark {

using kinetic::Drawing;
using kinetic::ease;
using kinetic::larger;

static const float white[3] = {1.0f, 0.97f, 0.92f};
static const float cyan[3] = {0.02f, 0.8f, 1.0f};
static const float ember[3] = {1.0f, 0.36f, 0.02f};

inline float smaller(float a, float b) { return a < b ? a : b; }
inline float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
inline float part(float v) { return v - flo(v); }
// How many sticks this one stands from the middle of the row (halves in an even row).
inline float away(const Drawing& f, int gn) { return fabsf(f.gx - 0.5f) * (float)(gn - 1); }
// A line one turn of the strip thick: the thinnest thing seen from every side.
inline float hairOf(const Drawing& f) { return larger(0.9f * f.turn, 0.008f); }
// A stroke in its own ink, whatever color is chosen.
inline void own(Drawing& f, float y, float radius, float edge, const float ink[3], float power, float pearl = 0.0f) {
  const bool keep = f.tinted;
  f.tinted = false;
  f.stroke(y, radius, edge, ink, power, pearl);
  f.tinted = keep;
}
// The whole stick, or a piece of it from lo to hi, hard on.
inline void block(Drawing& f, float lo, float hi, float pearl = 0.0f) {
  f.stroke((lo + hi) * 0.5f, (hi - lo) * 0.5f, 0.006f, white, 1.0f, pearl);
}

// One band rides a slow wave, three hairlines trailing where it has just been.
STICKS_PREP void swellPrep(const Ctx& c, float* buf) {
  Drawing f(c, buf, 24.0f);
  const float t = f.t, hair = hairOf(f);
  const float pull = ease(13.0f, 16.0f, t) - ease(19.0f, 22.0f, t);
  const float u = t - away(f, c.gn) * 0.42f * (1.0f - pull);
  const float y = 0.5f + 0.36f * sinf(TAU * u / 6.0f);
  f.stroke(y, 0.046f + 0.03f * pull, 0.03f, white, 0.62f);
  f.stroke(y, hair * 1.3f, 0.006f, white, 1.0f, 0.5f);
  const float gap = 0.3f * (1.0f - 0.8f * pull);
  for (int j = 1; j <= 3; ++j)
    f.stroke(0.5f + 0.36f * sinf(TAU * (u - gap * (float)j) / 6.0f), hair, 0.005f, white, 0.62f - 0.1f * (float)j);
  f.finish();
}
STICKS_PIXEL void swell(float s, int, int n, const Ctx& c, float out[3]) { kinetic::sample(s, n, c, out, swellPrep); }

// Points join from the middle, climb, one hit of every stick, and black.
STICKS_PREP void gatherPrep(const Ctx& c, float* buf) {
  Drawing f(c, buf, 16.0f);
  const float t = f.t, half = (float)(c.gn - 1) * 0.5f, dot = larger(1.2f * f.turn, 0.012f);
  const bool solo = c.gn == 1;
  if (t >= 12.5f && t < 12.9f) {
    const float o = 0.52f * (1.0f - ease(12.62f, 12.9f, t));
    block(f, 0.5f - o, 0.5f + o, 0.3f);
  } else if (t < 12.5f) {
    for (int j = 0; j < (solo ? 5 : 1); ++j) {
      const float d = solo ? (float)j * 0.25f : half > 0.0f ? away(f, c.gn) / half : 0.0f;
      const float join = 0.4f + 4.2f * d;
      const float rise = ease(6.0f + 1.3f * d, 10.2f + 1.3f * d, t);
      const float y = 0.035f + (solo ? 0.05f * (float)j + 0.72f * rise : 0.92f * rise);
      const float run = 4.0f * rise * (1.0f - rise);
      f.stroke(y, dot + 0.035f * run, 0.008f, white, ease(join, join + 0.5f, t), 0.5f * run);
    }
  }
  f.finish();
}
STICKS_PIXEL void gather(float s, int, int n, const Ctx& c, float out[3]) { kinetic::sample(s, n, c, out, gatherPrep); }

// A short line on each stick; together they draw one line across the row.
STICKS_PREP void archPrep(const Ctx& c, float* buf) {
  Drawing f(c, buf, 24.0f);
  const float hair = hairOf(f);
  const bool solo = c.gn == 1;
  for (int j = 0; j < (solo ? 5 : 1); ++j) {
    const float e = solo ? (float)j * 0.5f - 1.0f : 2.0f * f.gx - 1.0f;
    const float u = f.t - fabsf(e) * 0.35f;
    const float a = sinf(TAU * u / 12.0f), b = sinf(TAU * u / 8.0f + 1.0f);
    const float y = 0.5f + 0.3f * a * (1.0f - 2.0f * e * e) + 0.17f * b * e;
    f.stroke(y, hair * 1.3f, 0.006f, white, 1.0f, 0.4f);
    if (solo) continue;
    const float gap = hair * 2.4f + 0.034f * smaller(1.0f, fabsf(0.17f * b - 1.2f * a * e));
    f.stroke(y + gap, hair, 0.005f, white, 0.6f);
    f.stroke(y - gap, hair, 0.005f, white, 0.6f);
  }
  f.finish();
}
STICKS_PIXEL void arch(float s, int, int n, const Ctx& c, float out[3]) { kinetic::sample(s, n, c, out, archPrep); }

// A beam turns through the dark; between passes only a point at the foot stays on.
STICKS_PREP void lighthousePrep(const Ctx& c, float* buf) {
  Drawing f(c, buf, 6.0f);
  const float t = f.t;
  float g;
  if (c.gn == 1) g = larger(1.0f - fabsf(t - 1.0f) / 0.35f, 0.7f * (1.0f - fabsf(t - 1.8f) / 0.25f));
  else {
    const float per = smaller(0.17f, 4.2f / (float)(c.gn + 3));
    g = 1.0f - fabsf(f.gx * (float)(c.gn - 1) - ((t - 0.4f) / per - 1.6f)) / 1.6f;
  }
  f.stroke(0.03f, larger(1.2f * f.turn, 0.011f), 0.006f, white, 0.55f);
  if (g > 0.0f) {
    const float open = v2::smooth(g * 1.6f);
    f.stroke(0.5f, 0.52f * open, 0.012f, white, 0.85f);
    f.stroke(0.5f, 0.012f + 0.02f * open, 0.01f, white, 1.0f, 0.6f);
  }
  f.finish();
}
STICKS_PIXEL void lighthouse(float s, int, int n, const Ctx& c, float out[3]) { kinetic::sample(s, n, c, out, lighthousePrep); }

// A line swings on each stick, each a touch quicker than the one nearer the middle.
STICKS_PREP void unisonPrep(const Ctx& c, float* buf) {
  Drawing f(c, buf, 24.0f);
  const float hair = hairOf(f);
  const bool solo = c.gn == 1;
  for (int j = 0; j < (solo ? 5 : 1); ++j) {
    const int k = solo ? j : (int)flo(away(f, c.gn) + 0.01f);
    const float sw = cosf(TAU * (float)(8 + k) * f.t / 24.0f);
    const float y = 0.5f + 0.38f * sw;
    f.stroke(y, solo ? 0.016f : 0.03f, 0.012f, white, 0.72f);
    f.stroke(y, hair * 1.2f, 0.006f, white, 1.0f, 0.5f);
    f.stroke(sw > 0.0f ? 0.94f : 0.06f, hair, 0.005f, white, ease(0.95f, 1.0f, fabsf(sw)), 0.8f);
  }
  f.finish();
}
STICKS_PIXEL void unison(float s, int, int n, const Ctx& c, float out[3]) { kinetic::sample(s, n, c, out, unisonPrep); }

// Dots and dashes climb the stick in one repeating phrase.
STICKS_PREP void morsePrep(const Ctx& c, float* buf) {
  static const float phrase[20] = {0.02f, 0.012f, 0.085f, 0.035f, 0.16f, 0.012f, 0.205f, 0.012f, 0.28f, 0.035f,
                                   0.385f, 0.035f, 0.46f, 0.012f, 0.62f, 0.035f, 0.69f, 0.012f, 0.76f, 0.035f};
  Drawing f(c, buf, 8.0f);
  const float hair = hairOf(f);
  const float head = 1.85f * part((f.t - away(f, c.gn) * 0.3f) / 8.0f);
  for (int j = 0; j < 20; j += 2) {
    const float y = head - phrase[j], r = larger(phrase[j + 1], 1.3f * hair);
    if (y < -0.05f || y > 1.05f) continue;
    f.stroke(y, r, 0.006f, white, j ? 0.8f : 1.0f, j ? 0.0f : 0.5f);
    if (r > 0.02f) f.stroke(y + r - hair, hair, 0.005f, white, 1.0f, 0.6f);
  }
  f.finish();
}
STICKS_PIXEL void morse(float s, int, int n, const Ctx& c, float out[3]) { kinetic::sample(s, n, c, out, morsePrep); }

// A line hangs at the top, falls, lands with a splash and one small bounce.
inline void fall(Drawing& f, float tau, float hair) {
  if (tau < -0.5f || tau >= 1.9f) return;
  if (tau < 0.0f) { f.stroke(0.965f, 0.022f, 0.008f, white, ease(-0.5f, -0.35f, tau), 0.3f); return; }
  if (tau < 0.9f) {
    const float v = tau / 0.9f, y = 0.965f - 0.935f * v * v;
    f.stroke(y + 0.03f * v, 0.022f + 0.03f * v, 0.008f, white, 0.85f);
    f.stroke(y, hair, 0.005f, white, 1.0f, 0.7f);
    return;
  }
  const float b = tau - 0.9f;
  if (b < 0.14f) f.stroke(0.0f, 0.03f + b, 0.01f, white, 1.0f, 0.3f);
  if (b < 0.5f) { const float q = b / 0.5f; f.stroke(0.03f + 0.64f * q * (1.0f - q), 0.02f, 0.008f, white, 0.85f); }
  else if (b < 0.8f) { const float q = (b - 0.5f) / 0.3f; f.stroke(0.03f + 0.2f * q * (1.0f - q), 0.02f, 0.008f, white, 0.85f); }
  else f.stroke(0.03f, 0.02f * (1.0f - (b - 0.8f) / 0.2f), 0.008f, white, 0.85f);
}
STICKS_PREP void plumbPrep(const Ctx& c, float* buf) {
  Drawing f(c, buf, 12.0f);
  const float hair = hairOf(f), half = (float)(c.gn - 1) * 0.5f, k = away(f, c.gn);
  const float step = half > 0.0f ? smaller(0.3f, 1.5f / half) : 0.0f;
  fall(f, f.t - 0.6f - step * k, hair);
  fall(f, f.t - 5.2f, hair);
  fall(f, f.t - 8.2f - step * (half - k), hair);
  f.finish();
}
STICKS_PIXEL void plumb(float s, int, int n, const Ctx& c, float out[3]) { kinetic::sample(s, n, c, out, plumbPrep); }

// A bundle of fine threads, drawn together into a bright knot where it passes.
STICKS_PREP void loomPrep(const Ctx& c, float* buf) {
  Drawing f(c, buf, 20.0f);
  const float hair = hairOf(f);
  const float at = 0.5f + 0.36f * sinf(TAU * (f.t - 0.3f * away(f, c.gn)) / 10.0f);
  const float draw = 0.25f + 0.6f * (0.5f - 0.5f * cosf(TAU * f.t / 20.0f));
  for (int j = 0; j < 16; ++j) {
    const float y0 = ((float)j + 0.5f) / 16.0f, d = y0 - at;
    const float w = expf(-d * d / 0.035f);
    if (w < 0.2f) continue;
    f.stroke(y0 - d * draw * w, hair, 0.005f, white, 0.2f + 0.8f * ease(0.2f, 0.55f, w), 0.6f * w * draw);
  }
  f.finish();
}
STICKS_PIXEL void loom(float s, int, int n, const Ctx& c, float out[3]) { kinetic::sample(s, n, c, out, loomPrep); }

// White rungs for most of it; late, color rises from the floor and the rung becomes a gap in it.
STICKS_PREP void arrivalPrep(const Ctx& c, float* buf) {
  Drawing f(c, buf, 24.0f);
  const float t = f.t, hair = hairOf(f), k = away(f, c.gn);
  const float u = t - 0.25f * k, w = u - flo(u / 24.0f) * 24.0f;
  const int n = (int)flo(w / 0.6f), seq = n % 10;
  const float a = w - (float)n * 0.6f;
  const float y = 0.1f + 0.16f * (float)(seq <= 5 ? seq : 10 - seq);
  const float r = 0.03f - 0.008f * ease(0.0f, 0.15f, a);
  const float level = (ease(15.0f + 0.15f * k, 17.0f + 0.15f * k, t) - ease(21.0f, 23.0f, t)) * 1.02f;
  const float second = k < 1.3f ? 0.36f * (ease(18.5f, 19.2f, t) - ease(20.2f, 20.8f, t)) : 0.0f;
  const float top = smaller(level, 1.02f - second);
  if (y - r >= top) own(f, y, r, 0.008f, white, 1.0f, 0.3f);
  if (level > 0.0f) {
    const float lo = smaller(top, y - r - 0.012f), hi = larger(-0.02f, y + r + 0.012f);
    if (lo > -0.02f) f.stroke((lo - 0.02f) * 0.5f, (lo + 0.02f) * 0.5f, 0.008f, cyan, 0.9f);
    if (top > hi) f.stroke((top + hi) * 0.5f, (top - hi) * 0.5f, 0.008f, cyan, 0.9f);
    if (level < 1.0f) f.stroke(top, hair, 0.005f, cyan, 1.0f, 0.6f);
    if (second > 0.0f) {
      if (f.tinted) f.stroke(1.02f - second * 0.5f, second * 0.5f, 0.008f, cyan, 0.9f, 0.7f);
      else f.stroke(1.02f - second * 0.5f, second * 0.5f, 0.008f, ember, 0.9f);
    }
  }
  f.finish();
}
STICKS_PIXEL void arrival(float s, int, int n, const Ctx& c, float out[3]) { kinetic::sample(s, n, c, out, arrivalPrep); }

// Two colors as mirror images; one white flash where they cross.
STICKS_PREP void duetPrep(const Ctx& c, float* buf) {
  Drawing f(c, buf, 16.0f);
  const float hair = hairOf(f);
  const float u = f.t - 0.45f * away(f, c.gn);
  const float s1 = sinf(TAU * u / 8.0f), s0 = sinf(TAU * (u - 0.3f) / 8.0f);
  const float* second = f.tinted ? white : ember;
  f.stroke(0.5f + 0.36f * s1, 0.04f, 0.03f, cyan, 0.6f);
  f.stroke(0.5f + 0.36f * s1, hair * 1.3f, 0.006f, cyan, 1.0f, 0.35f);
  f.stroke(0.5f + 0.36f * s0, hair, 0.005f, cyan, 0.5f);
  own(f, 0.5f - 0.36f * s1, 0.04f, 0.03f, second, 0.6f);
  own(f, 0.5f - 0.36f * s1, hair * 1.3f, 0.006f, second, 1.0f, 0.35f);
  own(f, 0.5f - 0.36f * s0, hair, 0.005f, second, 0.5f);
  const float meet = 1.0f - v2::smooth(fabsf(s1) / 0.16f);
  if (meet > 0.0f) own(f, 0.5f, hair * 1.3f + 0.03f * meet, 0.01f, white, meet, 1.0f);
  f.finish();
}
STICKS_PIXEL void duet(float s, int, int n, const Ctx& c, float out[3]) { kinetic::sample(s, n, c, out, duetPrep); }

// Hard hits, eight a second, in four bursts. Calmer: each burst is one slow opening and closing.
inline void shutterDraw(Drawing& f, const Ctx& c) {
  static const float bursts[8] = {0.5f, 8.0f, 3.5f, 6.0f, 6.5f, 8.0f, 9.5f, 6.0f};
  const float t = f.t, x = f.gx;
  const bool solo = c.gn == 1;
  const int p = (int)flo(x * (float)(c.gn - 1) + 0.5f), k = (int)flo(away(f, c.gn) + 0.01f);
  const int rings = solo ? 4 : (int)flo((float)(c.gn - 1) * 0.5f + 0.01f) + 1;
  for (int j = 0; j < 4; ++j) {
    const float q = (t - bursts[j * 2]) * 8.0f, count = bursts[j * 2 + 1];
    if (q < 0.0f || q >= count) continue;
    if (c.reduced) { const float o = 0.5f * v2::smooth(sinf(3.14159265f * q / count) * 1.4f); block(f, 0.5f - o, 0.5f + o); return; }
    const int n = (int)flo(q);
    if (q - (float)n >= 0.5f) return;
    if (j == 0) {
      if (solo) block(f, n & 1 ? 0.5f : -0.02f, n & 1 ? 1.02f : 0.5f);
      else if (((p + n) & 1) == 0) block(f, -0.02f, 1.02f);
    } else if (j == 1) {
      if (solo) { if (n & 1) { block(f, -0.02f, 0.25f); block(f, 0.75f, 1.02f); } else block(f, 0.25f, 0.75f); }
      else if (x == 0.5f || (x > 0.5f) == ((n & 1) == 1)) block(f, -0.02f, 1.02f);
    } else if (j == 2) {
      const int ring = n % rings;
      if (solo) { block(f, 0.5f + (float)ring * 0.125f, 0.625f + (float)ring * 0.125f); block(f, 0.375f - (float)ring * 0.125f, 0.5f - (float)ring * 0.125f); }
      else if (k == ring) block(f, -0.02f, 1.02f);
    } else block(f, -0.02f, 1.02f, 0.3f);
    return;
  }
  if (!c.reduced && t >= 10.25f && t < 10.5f) { const float o = 0.52f * (1.0f - ease(10.25f, 10.5f, t)); block(f, 0.5f - o, 0.5f + o, 0.5f); }
}
STICKS_PREP void shutterPrep(const Ctx& c, float* buf) {
  Drawing f(c, buf, 12.0f);
  shutterDraw(f, c);
  f.finish();
}
STICKS_PIXEL void shutter(float s, int, int n, const Ctx& c, float out[3]) { kinetic::sample(s, n, c, out, shutterPrep); }

// Single flashes here and there, quicker, a burst, and they stop.
STICKS_PREP void flashbulbsPrep(const Ctx& c, float* buf) {
  Drawing f(c, buf, 12.0f);
  const float t = f.t;
  const int p = (int)flo(f.gx * (float)(c.gn - 1) + 0.5f), q = (int)flo(t * 8.0f);
  const float a = t - (float)q * 0.125f, tq = (float)q * 0.125f;
  float rate = tq < 4.5f ? 0.05f : tq < 9.0f ? 0.05f + 0.3f * (tq - 4.5f) / 4.5f : tq < 10.0f ? 0.75f : 0.0f;
  if (c.gn == 1) rate *= 2.2f;
  if (c.reduced) rate = smaller(rate, 0.2f);
  if (v2::below(v2::hashU(q, p, 91), smaller(rate, 0.9f))) {
    const float y = 0.12f + 0.76f * hash(q, p, 5), r = tq >= 9.0f ? 0.22f : 0.06f + 0.1f * hash(q, p, 6);
    if (a < 0.06f) f.stroke(y, r, 0.008f, white, 1.0f, 0.3f);
    else f.stroke(y, larger(0.012f, r * (1.0f - (a - 0.06f) / 0.065f)), 0.008f, white, 1.0f, 0.6f);
  }
  f.finish();
}
STICKS_PIXEL void flashbulbs(float s, int, int n, const Ctx& c, float out[3]) { kinetic::sample(s, n, c, out, flashbulbsPrep); }

// Black until the beat: each beat one short hit on a pair of sticks, every eighth on all.
STICKS_PREP void blackoutPrep(const Ctx& c, float* buf) {
  Drawing f(c, buf, 16.0f);
  const bool solo = c.gn == 1;
  const int bn = c.bn, k = (int)flo(away(f, c.gn) + 0.01f);
  const int rings = solo ? 3 : (int)flo((float)(c.gn - 1) * 0.5f + 0.01f);
  const float quiet = bn > 0 ? ease(1.6f, 2.4f, c.ba[0]) : 1.0f;
  if (quiet > 0.0f && k == 0) f.stroke(0.03f, larger(1.2f * f.turn, 0.012f), 0.006f, white, 0.55f * quiet);
  for (int j = 0; j < 2; ++j) {
    const float a = c.ba[j];
    const int b = bn - j;
    if (b < 1 || !(a >= 0.0f && a < 0.32f)) continue;
    const float size = (0.55f + 0.45f * unit(c.bl[j])) * (1.0f - ease(0.07f, 0.3f, a)) * (c.reduced ? 0.6f : 1.0f);
    const int cyc = rings > 0 ? 2 * rings : 1, sq = (b - 1) % cyc, ring = sq <= rings ? sq : cyc - sq;
    if ((b & 7) == 0) f.stroke(0.5f, 0.52f * size, 0.01f, white, 1.0f, 0.3f);
    else if (solo) {
      f.stroke(0.5f + ((float)ring + 0.5f) * 0.125f, 0.0625f * size, 0.008f, white, 1.0f);
      f.stroke(0.5f - ((float)ring + 0.5f) * 0.125f, 0.0625f * size, 0.008f, white, 1.0f);
    } else if (k == ring) f.stroke(0.5f, 0.52f * size, 0.01f, white, 1.0f);
  }
  f.finish();
}
STICKS_PIXEL void blackout(float s, int, int n, const Ctx& c, float out[3]) { kinetic::sample(s, n, c, out, blackoutPrep); }

// Each beat pushes a line one rung higher; the eighth lets go: three flashes, the rungs fall.
inline void surgeDraw(Drawing& f, const Ctx& c) {
  const float t = f.t, hair = hairOf(f);
  const int bn = c.bn;
  if (bn < 1 || c.ba[0] >= 2.4f) { f.stroke(0.07f + 0.02f * sinf(TAU * t / 8.0f), hair * 1.2f, 0.006f, white, 0.55f); return; }
  int m = (bn - 1) & 7;
  float a = c.ba[0], lv = unit(c.bl[0]);
  if (m < 7) {
    a -= 0.025f * away(f, c.gn);
    if (a < 0.0f) {
      if (bn == 1) { f.stroke(0.07f + 0.02f * sinf(TAU * t / 8.0f), hair * 1.2f, 0.006f, white, 0.55f); return; }
      if (m == 0) { m = 7; a = c.ba[1]; } else { m -= 1; a = 1.0f; lv = unit(c.bl[1]); }
    }
  }
  if (m == 7) {
    if (a < 0.375f) {
      if (c.reduced) { const float o = 0.5f * v2::smooth(sinf(3.14159265f * a / 0.375f) * 1.4f); block(f, 0.5f - o, 0.5f + o); }
      else if (part(a * 8.0f) < 0.5f) block(f, -0.02f, 1.02f, 0.3f);
      return;
    }
    const float drop = 3.2f * (a - 0.375f) * (a - 0.375f);
    for (int j = 0; j < 8; ++j) { const float y = 0.07f + 0.118f * (float)j - drop; if (y > 0.0f) f.stroke(y, hair, 0.005f, white, 0.7f); }
    return;
  }
  for (int j = 0; j < m; ++j) f.stroke(0.07f + 0.118f * (float)j, hair, 0.005f, white, 0.5f);
  const float y = 0.07f + 0.118f * (float)m - (m > 0 ? 0.118f * (1.0f - ease(0.0f, 0.09f, a)) : 0.0f);
  f.stroke(y, 0.018f + 0.03f * lv * (1.0f - ease(0.0f, 0.25f, a)), 0.008f, white, 1.0f, 0.5f);
}
STICKS_PREP void surgePrep(const Ctx& c, float* buf) {
  Drawing f(c, buf, 16.0f);
  surgeDraw(f, c);
  f.finish();
}
STICKS_PIXEL void surge(float s, int, int n, const Ctx& c, float out[3]) { kinetic::sample(s, n, c, out, surgePrep); }

}  // namespace dark
}  // namespace fx

#endif  // STICKS_DARKROOM_H
