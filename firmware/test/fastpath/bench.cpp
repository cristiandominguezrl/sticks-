// A rough guide to what the 0.9.9 changes save, worked out on a computer. NOT an ESP32 timing: the
// stick's own draw_ms and blur (/api/system) are the measurement.
//
// For each effect, one picture of a 1,008-LED stick painted three ways: as 0.9.8 did (every pixel
// works everything out), 0.9.9 exact (short sticks) and 0.9.9 fast (long sticks). Counted per pixel:
// the maths library calls, which are what is slow on the ESP32 (newlib, single precision in
// software-assisted float): sin/cos split by argument size as newlib splits its work (|x| <= pi/4:
// polynomial only; <= 201: short reduction; beyond: the long multi-word reduction, by far the
// slowest), exp, pow, sqrt, floor (a call there; inline in 0.9.9). Then the host's own time per
// pixel, which says little about the ESP32 (the host's library is fast at large arguments).
#include <math.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <time.h>

namespace cnt {
long trigS, trigM, trigL, expC, powC, sqrtC, floorC;
inline void trig(float x) {
  const float a = fabsf(x);
  if (a <= 0.7853981634f) trigS++; else if (a <= 201.06193f) trigM++; else trigL++;
}
}
static inline float c_sinf(float x) { cnt::trig(x); return sinf(x); }
static inline float c_cosf(float x) { cnt::trig(x); return cosf(x); }
static inline float c_expf(float x) { cnt::expC++; return expf(x); }
static inline float c_powf(float x, float y) { cnt::powC++; return powf(x, y); }
static inline float c_sqrtf(float x) { cnt::sqrtC++; return sqrtf(x); }
static inline float c_floorf(float x) { cnt::floorC++; return floorf(x); }
#define sinf c_sinf
#define cosf c_cosf
#define expf c_expf
#define powf c_powf
#define sqrtf c_sqrtf
#define floorf c_floorf

#include "../../src/compose.h"
#include "effects_098.h"

static const int N = 1008;
static float OUT[N * 3];

struct Counts { double trigS, trigM, trigL, exp, pow, sqrt, floor; };
static void reset() { cnt::trigS = cnt::trigM = cnt::trigL = cnt::expC = cnt::powC = cnt::sqrtC = cnt::floorC = 0; }
static Counts take(double pixels) {
  Counts c = {cnt::trigS / pixels, cnt::trigM / pixels, cnt::trigL / pixels, cnt::expC / pixels,
              cnt::powC / pixels, cnt::sqrtC / pixels, cnt::floorC / pixels};
  reset();
  return c;
}

// the cases: a few places in a line of five, auto colour and a chosen one, and beats for the music set
static const float GX[] = {0.0f, 0.25f, 0.5f, 1.0f};
struct Beat { int bn; float ba[4], bl[4]; };
static const Beat BEAT = {7, {0.05f, 0.55f, 1.05f, 1.55f}, {1, 0.6f, 0.9f, 0.5f}};

template <class C> static void fill(C& c, float t, float gx, bool colour) {
  c.t = t; c.k = 2; c.gx = gx; c.gn = 5; c.hasColor = colour;
  c.color[0] = 1.0f; c.color[1] = 0.08f; c.color[2] = 0.5f; c.reduced = false;
  c.bn = BEAT.bn;
  for (int j = 0; j < 4; j++) { c.ba[j] = BEAT.ba[j]; c.bl[j] = BEAT.bl[j]; }
}

static void paintOld(const fx098::Effect* old, float t, float gx, bool colour) {
  fx098::Ctx c = {};
  fill(c, t, gx, colour);
  float a[3];
  for (int i = 0; i < N; i++) { old->fn((i + 0.5f) / N, i, N, c, a); OUT[i * 3] = a[0]; }
}
static void paintNew(int e, float t, float gx, bool colour, bool fast, float wall) {
  compose::Look L;
  L.cur = L.prev = &fx::EFFECTS[e];
  fill(L.c, t, gx, colour);
  L.c.wall = wall;
  for (int j = 0; j < 4; j++) L.age[j] = BEAT.ba[j];
  L.gain = 1; L.c.fast = fast;
  compose::paintEffect(L, 0, N, OUT);
}

static double now() { timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec * 1e-9; }

// One row: effect e at effect time t and time of day wall, painted the three ways. The 0.9.8 way is
// matched by id (the order has changed since) and left out for an effect 0.9.8 did not have.
static void row(const char* label, int e, float t, float wall) {
  const fx098::Effect* old = fx098::byId(fx::EFFECTS[e].id);
  Counts k[3];
  double ns[3];
  for (int way = 0; way < 3; way++) {
    k[way] = Counts{0, 0, 0, 0, 0, 0, 0};
    ns[way] = 0;
    if (way == 0 && !old) continue;
    reset();
    long px = 0;
    for (float gx : GX) for (int colour = 0; colour < 2; colour++) {
      if (way == 0) paintOld(old, t, gx, colour != 0); else paintNew(e, t, gx, colour != 0, way == 2, wall);
      px += N;
    }
    k[way] = take((double)px);
    // host time, counting switched off by repetition being the same work
    const int reps = 40;
    const double t0 = now();
    for (int r = 0; r < reps; r++) {
      if (way == 0) paintOld(old, t + r * 0.03f, 0.25f, false); else paintNew(e, t + r * 0.03f, 0.25f, false, way == 2, wall);
    }
    ns[way] = (now() - t0) / (reps * (double)N) * 1e9;
    reset();
  }
  printf("%-11s", label);
  for (int way = 0; way < 3; way++) {
    const Counts& c = k[way];
    if (way == 0 && !old) printf(" | %-34s", "(new)");
    else printf(" | %4.2f|%4.2f|%4.2f %4.2f %4.2f %4.2f %4.2f", c.trigS, c.trigM, c.trigL, c.exp, c.pow, c.sqrt, c.floor);
  }
  if (old) printf(" | %6.1f %6.1f %6.1f\n", ns[0], ns[1], ns[2]);
  else printf(" | %6s %6.1f %6.1f\n", "-", ns[1], ns[2]);
}

int main() {
  const float T_SHOW = 1234.5f;   // twenty minutes into a scene
  printf("per pixel, one picture of %d LEDs, effect time %.1f s (calls: sin/cos small|mid|LARGE, exp, pow, sqrt, floor)\n", N, (double)T_SHOW);
  printf("%-11s | %-34s | %-34s | %-34s | host ns/pixel old exact fast\n", "effect", "0.9.8", "0.9.9 exact (short sticks)", "0.9.9 fast (long sticks)");
  for (int e = 0; e < fx::COUNT; e++) row(fx::EFFECTS[e].id, e, T_SHOW, -1.0f);
  // Living Day at its heaviest: the fade from the pools to the comet (345 s into its cycle), in the
  // evening's change, when the day's and the evening's movement are both drawn (18:20), with the
  // clock; and the same at 18:00:03, with the hour's wave
  const fx::Effect* ld = fx::byId("livingday");
  if (ld) {
    row("ld 18:20", (int)(ld - fx::EFFECTS), 345.0f, 1100.3f);
    row("ld 18:00:03", (int)(ld - fx::EFFECTS), 345.0f, 1080.05f);
  }
  // the blur's last step: one square root per LED colour per frame
  {
    reset();
    compose::Look L;
    L.cur = L.prev = &fx::EFFECTS[0];
    L.gain = 1; L.c.fast = true;
    static float acc[N * 3];
    compose::render(L, 3, 0.032f, N, OUT, acc);
    printf("render K=3: %.2f sqrt library calls per LED a frame (0.9.8: 3)\n", (double)cnt::sqrtC / N);
  }
  return 0;
}
