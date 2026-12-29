// Checks src/compose.h on a computer:
//  1. One picture at o = 0 (a short stick, and K = 1) is bit for bit the frame 0.9.7 drew. The
//     0.9.7 drawing code from src/lights.cpp is copied below as the reference, with one change
//     since: a V2 effect is drawn at its stick's level (src/fx2.h), 1 but on a 6 ft stick.
//  2. Blur on a long stick lights the stretch a fast comet sweeps during the frame, and keeps
//     the average light of a still picture.
#include <initializer_list>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../../src/compose.h"

static const int N_SHORT = 389, N_LONG = 1008;
static float A[1200 * 3], B[1200 * 3], ACC[1200 * 3];
static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

// ---------------------------------------------------------------- 0.9.7 reference (lights.cpp)
static float min97(float a, float b) { return (b < a) ? b : a; }   // std::min

struct Old {
  const fx::Effect* current; const fx::Effect* previous; float mix;
  fx::Ctx c; float age[4]; float gain; bool swell; bool test; float rgb[3];
  int cueKind; float e; int idx, gn; float cueRgb[3];
  bool cometOn; float comet; bool cometJoined;
};

static void oldEffect(const Old& o, int count, float* frame) {
  fx::Ctx c = o.c;
  for (int i = 0; i < 4; i++) c.ba[i] = min97(o.age[i], 99.0f);
  float level = o.gain;
  if (o.swell) {
    float age = c.ba[0];
    float shape = age < 0.04f ? age / 0.04f : expf(-(age - 0.04f) * 5.0f);
    level *= 0.45f + 0.55f * c.bl[0] * shape;
  }
  if (o.test) {
    float r = o.rgb[0] * 0.85f, g = o.rgb[1] * 0.85f, b = o.rgb[2] * 0.85f;
    for (int i = 0; i < count; i++) { frame[i * 3] = r; frame[i * 3 + 1] = g; frame[i * 3 + 2] = b; }
    return;
  }
  const float lv = fx::v2::stickLevel(count);
  const float la = o.current->v2 ? lv : 1.0f, lb = o.previous->v2 ? lv : 1.0f;
  float a[3], b[3];
  for (int i = 0; i < count; i++) {
    float s = (i + 0.5f) / count;
    o.current->fn(s, i, count, c, a);
    if (la != 1.0f) { a[0] *= la; a[1] *= la; a[2] *= la; }
    if (o.mix < 1) {
      o.previous->fn(s, i, count, c, b);
      if (lb != 1.0f) { b[0] *= lb; b[1] *= lb; b[2] *= lb; }
      a[0] = b[0] + (a[0] - b[0]) * o.mix; a[1] = b[1] + (a[1] - b[1]) * o.mix; a[2] = b[2] + (a[2] - b[2]) * o.mix;
    }
    frame[i * 3] = a[0] * level; frame[i * 3 + 1] = a[1] * level; frame[i * 3 + 2] = a[2] * level;
  }
}

static void oldCue(const Old& o, int count, float* frame) {
  if (o.cueKind < 0 || o.e < 0) return;
  for (int i = 0; i < count; i++) fx::cuePixel(o.cueKind, o.e, (i + 0.5f) / count, o.idx, o.gn, o.cueRgb, &frame[i * 3]);
}

static void oldComet(const Old& o, int count, float* frame) {
  if (!o.cometOn) return;
  const float comet = o.comet;
  const bool cometJoined = o.cometJoined;
  const float tail = 0.34f;
  for (int i = 0; i < count; i++) {
    float d = comet - (i + 0.5f) / count;
    if (cometJoined && d < 0) { frame[i * 3] = frame[i * 3 + 1] = frame[i * 3 + 2] = 0; continue; }
    if (d < 0 || d > tail) continue;
    float w = 1 - d / tail;
    w = w * w * w * 1.25f;
    float hot = d < 0.03f ? (1 - d / 0.03f) * 0.9f : 0;
    if (cometJoined) { frame[i * 3] += hot * 0.5f; frame[i * 3 + 1] += 0.75f * w + hot * 0.9f; frame[i * 3 + 2] += w + hot; }
    else { frame[i * 3] += w + hot; frame[i * 3 + 1] += 0.85f * w + hot; frame[i * 3 + 2] += 0.6f * w + hot; }
  }
}

// ---------------------------------------------------------------- the same inputs, both ways
static void toLook(const Old& o, bool together, compose::Look& L) {
  L.cur = o.current; L.prev = o.previous; L.mix = o.mix; L.c = o.c;
  for (int i = 0; i < 4; i++) { L.age[i] = o.age[i]; L.c.ba[i] = min97(o.age[i], 99.0f); }
  L.together = together; L.sharedRate = 1.3f; L.ownRate = 0.7f;
  L.gain = o.gain; L.swell = o.swell; L.test = o.test;
  memcpy(L.testRgb, o.rgb, sizeof(L.testRgb));
  L.cue = o.cueKind; L.cueE = o.e; L.cueIdx = o.idx; L.cueGn = o.gn; memcpy(L.cueRgb, o.cueRgb, sizeof(L.cueRgb));
  L.cometOn = o.cometOn; L.comet = o.comet; L.cometJoined = o.cometJoined;
  L.centre = 0;
}

static Old sample(int e, int prev, float t, int variant) {
  Old o = {};
  o.current = &fx::EFFECTS[e];
  o.previous = &fx::EFFECTS[prev];
  o.mix = (variant & 1) ? 0.37f : 1.0f;
  o.c.t = t; o.c.k = variant % 5; o.c.gx = (variant % 4) / 3.0f; o.c.gn = 4; o.c.reduced = false;
  o.c.hasColor = (variant & 2) != 0; o.c.color[0] = 0.2f; o.c.color[1] = 0.9f; o.c.color[2] = 0.4f;
  o.c.bn = 7 + variant;
  int kept = variant % 5;   // 0..4 beats heard
  for (int i = 0; i < 4; i++) {
    o.age[i] = i < kept ? 0.013f * (variant + 1) + 0.41f * i : 99.0f;
    o.c.bl[i] = i < kept ? 0.3f + 0.15f * i : 0.0f;
  }
  o.gain = 0.6f + 0.05f * (variant % 7);
  o.swell = (variant % 3) == 0 && !o.current->audio;
  o.test = variant == 11;
  o.rgb[0] = 0.9f; o.rgb[1] = 0.1f; o.rgb[2] = 0.5f;
  o.cueKind = (variant % 6) - 2 < 0 ? -1 : (variant % 6) - 2;   // none, none, run, wave, burst, pop
  o.e = 0.05f + 0.11f * (variant % 9) - (variant == 4 ? 0.3f : 0.0f);
  o.idx = 1; o.gn = 4; o.cueRgb[0] = 1; o.cueRgb[1] = 0.85f; o.cueRgb[2] = 0.6f;
  o.cometOn = (variant % 4) != 1; o.comet = 0.1f + 0.093f * variant; o.cometJoined = (variant % 4) == 2;
  return o;
}

static void testUnchanged() {
  const float times[] = {0.0f, 0.37f, 3.1f, 17.25f, 123.456f, 2047.9f};
  long frames = 0;
  for (int n : {N_SHORT, N_LONG}) {
    for (int e = 0; e < fx::COUNT; e++) {
      for (float t : times) {
        for (int variant = 0; variant < 12; variant++) {
          Old o = sample(e, (e + 5) % fx::COUNT, t, variant);
          oldEffect(o, n, A); oldCue(o, n, A); oldComet(o, n, A);
          compose::Look L;
          toLook(o, (variant & 4) != 0, L);
          // as a short stick paints it: the three parts one after another
          memset(B, 0x7f, sizeof(B));
          compose::paintEffect(L, 0, n, B); compose::paintCue(L, 0, n, B); compose::paintComet(L, 0, n, B);
          CHECK(!memcmp(A, B, sizeof(float) * n * 3), "short paint differs: %s t=%g variant=%d n=%d", fx::EFFECTS[e].id, (double)t, variant, n);
          // and render() with K = 1
          memset(B, 0x7f, sizeof(B));
          compose::render(L, 1, 0.032f, n, B, ACC);
          CHECK(!memcmp(A, B, sizeof(float) * n * 3), "K=1 render differs: %s t=%g variant=%d n=%d", fx::EFFECTS[e].id, (double)t, variant, n);
          frames++;
        }
      }
    }
  }
  printf("unchanged at K=1: %ld frames of %d effects compared bit for bit\n", frames, fx::COUNT);
}

static void testCometBlur() {
  // a long stick, a dark effect (gain 0) and the warm comet mid-way up
  const int n = N_LONG;
  const float window = 0.032f;                  // one frame on a long stick
  compose::Look L;
  L.cur = L.prev = fx::byId("rainbow");
  L.gain = 0;
  L.cometOn = true; L.comet = 0.5f; L.cometJoined = false;
  L.centre = 0.05f;                             // the frame is shown 50 ms after the reference instant
  compose::render(L, 1, window, n, A, ACC);
  compose::render(L, 3, window, n, B, ACC);
  // the pictures' heads: the window's first and last third centres
  const float lo = L.comet - compose::COMET_SPEED * window / 3, hi = L.comet + compose::COMET_SPEED * window / 3;
  int aboveSharp = 0, aboveBlur = 0, swept = 0, sweptLit = 0;
  for (int i = 0; i < n; i++) {
    float s = (i + 0.5f) / n;
    float va = A[i * 3] + A[i * 3 + 1] + A[i * 3 + 2], vb = B[i * 3] + B[i * 3 + 1] + B[i * 3 + 2];
    if (s > L.comet && s <= hi) { aboveSharp += va > 0; aboveBlur += vb > 0; }
    if (s >= lo && s <= hi) { swept++; sweptLit += vb > 0.05f; }
  }
  printf("comet blur: head moves %.1f LEDs a frame; %d of %d LEDs in the swept stretch lit (sharp frame lit %d of the %d ahead of its head, blurred %d)\n",
         (double)(compose::COMET_SPEED * window * n), sweptLit, swept, aboveSharp, (int)((hi - L.comet) * n), aboveBlur);
  CHECK(aboveSharp == 0, "sharp comet lights LEDs above its head");
  CHECK(aboveBlur >= (int)((hi - L.comet) * n) - 1, "blurred comet does not reach the last picture's head");
  CHECK(sweptLit == swept, "swept stretch not all lit");
  // the light (value squared) is the average of the three pictures' light
  for (int j = 0, i = (int)(hi * n) - 3; j < 1; j++) {
    float sum = 0;
    for (int p = 0; p < 3; p++) {
      compose::paint(L, L.centre + window * ((p + 0.5f) / 3 - 0.5f), n, A);
      float v = A[i * 3] < 1 ? A[i * 3] : 1;
      sum += v * v;
    }
    CHECK(fabsf(B[i * 3] * B[i * 3] - sum / 3) < 1e-5f, "blur is not the average light");
  }
  // a still picture stays as it was
  compose::Look S;
  S.cur = S.prev = fx::byId("rainbow");
  S.c.t = 5; S.together = false; S.ownRate = 0; S.gain = 0.8f; S.centre = 0.05f;
  compose::render(S, 1, window, n, A, ACC);
  compose::render(S, 3, window, n, B, ACC);
  float worst = 0;
  for (int k = 0; k < n * 3; k++) worst = fmaxf(worst, fabsf(A[k] - B[k]));
  CHECK(worst < 1e-5f, "a still picture changes under blur (%g)", (double)worst);
}

static void testTimeShift() {
  // shared time moves with the reference instant: painting 40 ms later is the effect 40 ms on
  const int n = N_LONG;
  compose::Look L;
  L.cur = L.prev = fx::byId("chase");
  L.c.t = 10; L.together = true; L.sharedRate = 1.5f; L.gain = 1;
  compose::paintEffect(L, 0.04f, n, A);
  compose::Look M = L;
  M.c.t = 10 + 0.04f * 1.5f;
  compose::paintEffect(M, 0, n, B);
  float worst = 0;
  for (int k = 0; k < n * 3; k++) worst = fmaxf(worst, fabsf(A[k] - B[k]));
  CHECK(worst < 1e-4f, "shared time shift wrong (%g)", (double)worst);
  // a beat heard 10 ms before the reference is 0.03 s old in a picture 20 ms after it
  L.cur = L.prev = fx::byId("thump");
  L.age[0] = 0.01f; L.c.bl[0] = 1; L.c.bn = 1;
  compose::paintEffect(L, 0.02f, n, A);
  M = L; M.c.t = L.c.t + 0.02f * 1.5f; M.age[0] = 0.03f;
  compose::paintEffect(M, 0, n, B);
  worst = 0;
  for (int k = 0; k < n * 3; k++) worst = fmaxf(worst, fabsf(A[k] - B[k]));
  CHECK(worst < 1e-4f, "beat age shift wrong (%g)", (double)worst);
}

// Speed 0 (0.9.13): the frame is the same picture whenever it is drawn. Built as lights.cpp builds
// it at two wall-clock moments a minute apart: the shared effect time stands still (test/mesh),
// the rate is 0, the frame's own instant and the beat ages differ (audio off, no cue, no comet).
// Some V2 effects are dark at times (a comet between throws, a relay on another stick), so each is
// stopped at a few moments, and must show light at one of them at least.
static float C[1200 * 3];
static void testSpeedZero() {
  int effects = 0, bad = 0;
  for (int e = 0; e < fx::COUNT; e++) {
    if (fx::EFFECTS[e].audio) continue;           // the music effects follow the beats (wall clock)
    effects++;
    for (int n : {N_SHORT, N_LONG}) for (int together = 0; together < 2; together++) {
     bool lit = false;
     for (int m = 0; m < 16; m++) {
      const float frozen = 119.43f + 7.3f * m;       // tAt; at speed 0 effectTime() is tAt at any time
      const bool longStick = n == N_LONG;
      compose::Look L[2];
      for (int w = 0; w < 2; w++) {
        compose::Look& l = L[w];
        l.cur = l.prev = &fx::EFFECTS[e];
        l.c.t = together ? frozen + 0.35f : frozen * 0.31f;   // shared time plus Sync-off offset, or own time
        l.c.k = 2; l.c.gx = 0.4f; l.c.gn = 6; l.c.fast = longStick;
        l.together = together != 0; l.sharedRate = 0; l.ownRate = 0;
        l.gain = 0.85f;
        for (int i = 0; i < 4; i++) { l.age[i] = 5.0f + 60.0f * w + 0.5f * i; l.c.bl[i] = 0.7f; }   // last beats heard long ago
        l.c.bn = 12;
        l.centre = longStick ? (w ? 0.0521f : 0.0473f) : 0;   // where in its send the frame falls
      }
      const int K = longStick ? 3 : 1;
      compose::render(L[0], K, 0.032f, n, A, ACC);
      compose::render(L[1], K, 0.032f, n, B, ACC);
      if (memcmp(A, B, sizeof(float) * n * 3)) {
        if (bad++ < 5) printf("  %s n=%d together=%d t=%g differs a minute later at speed 0\n", fx::EFFECTS[e].id, n, together, (double)L[0].c.t);
      }
      // and the picture itself is not black
      float sum = 0;
      for (int k = 0; k < n * 3; k++) sum += A[k];
      lit = lit || sum > 0;
      // the long stick's three blurred pictures are one picture: as K = 1 to the blur's rounding
      if (longStick) {
        compose::render(L[0], 1, 0.032f, n, C, ACC);
        float worst = 0;
        for (int k = 0; k < n * 3; k++) worst = fmaxf(worst, fabsf(fminf(C[k], 1.0f) - A[k]));
        if (worst > 1e-5f && bad++ < 5) printf("  %s blur of a still picture moved it by %g\n", fx::EFFECTS[e].id, (double)worst);
      }
     }
     if (!lit && bad++ < 5) printf("  %s n=%d together=%d is dark at every moment tried\n", fx::EFFECTS[e].id, n, together);
    }
  }
  for (const char* id : {"sparkle", "fire", "plasma", "snow", "christmas", "harvest", "candle", "valentine", "newyear"}) CHECK(fx::byId(id) && !fx::byId(id)->audio, "%s not checked at speed 0", id);
  CHECK(bad == 0, "speed 0: %d frame(s) changed between two moments a minute apart", bad);
  printf("speed 0: %d effects, short stick (K=1) and long stick (K=3 blur), shared and own time: frames a minute apart bit for bit the same\n", effects);
}


// 0.9.13: the power limit is worked out as at full brightness, and the brightness dims what it lets
// through, so a lower brightness is always less light, also when the supply is the limit.
static void testBrightnessAfterLimit() {
  const int n = 389;
  compose::Look L;
  L.cur = L.prev = fx::byId("rainbow");
  L.c.t = 12; L.together = true;
  L.gain = 1;
  const float full1 = compose::paintEffect(L, 0, n, A);
  float sum1 = 0;
  for (int k = 0; k < n * 3; k++) { float v = A[k] < 1 ? A[k] : 1; sum1 += v * v; }
  CHECK(fabsf(full1 - sum1) <= 1e-4f * sum1, "at full brightness the effect's light is the frame's (%g, %g)", (double)full1, (double)sum1);
  CHECK(compose::fullDemand(sum1, full1, 1) == sum1, "at full brightness the demand is the frame's own");
  // a supply that 100 % already exceeds: the light let through must follow the brightness
  const float budget = sum1 * 0.4f;
  float lightAt[3]; const float gains[3] = {1.0f, 0.7f, 0.4f};
  for (int j = 0; j < 3; j++) {
    L.gain = gains[j];
    const float full = compose::paintEffect(L, 0, n, B);
    CHECK(fabsf(full - full1) <= 1e-4f * full1, "the effect's full light does not depend on brightness (gain %g)", (double)gains[j]);
    float sum = 0;
    for (int k = 0; k < n * 3; k++) { float v = B[k] < 1 ? B[k] : 1; sum += v * v; }
    const float demand = compose::fullDemand(sum, full, L.gain);
    const float limit = demand > budget ? budget / demand : 1.0f;
    lightAt[j] = sum * limit;
  }
  CHECK(lightAt[1] < lightAt[0] * 0.55f && lightAt[1] > lightAt[0] * 0.45f, "70 %% gives about half the light of 100 %% (%g)", (double)(lightAt[1] / lightAt[0]));
  CHECK(lightAt[2] < lightAt[1] * 0.5f, "40 %% gives less than 70 %% (%g)", (double)(lightAt[2] / lightAt[1]));
  // test colours draw no effect
  L.test = true; L.gain = 1;
  CHECK(compose::paintEffect(L, 0, n, B) == 0.0f, "line-up colours report no effect light");
}

// The guard before the LEDs (0.9.47). An effect that goes wrong (0.9.45's Confetti gave "not a
// number" for one LED now and then) must give a dark LED, never a white one, at any brightness, and
// a stick that is off must not work its effect out at all.
static int brokenCalls = 0;
static void brokenFx(float, int i, int, const fx::Ctx&, float out[3]) {
  brokenCalls++;
  const float bad[6] = {NAN, -1.0f, INFINITY, -INFINITY, 1e9f, 1e6f};
  out[0] = i % 7 < 6 ? bad[i % 7] : 0.5f;     // six kinds of wrong, then one sound LED
  out[1] = 1.5f;                              // over 1 is meant: the output caps it
  out[2] = 0.25f;
}
static void testGuard() {
  CHECK(compose::fit(NAN) == 0 && compose::fit(-0.5f) == 0 && compose::fit(INFINITY) == 0 && compose::fit(1e9f) == 0, "a value that is not a brightness is dark");
  CHECK(compose::fit(0.0f) == 0 && compose::fit(0.3f) == 0.3f && compose::fit(1.0f) == 1 && compose::fit(3.2f) == 1, "a brightness is kept, and capped at full");
  const fx::Effect broken = {"broken", "Broken", brokenFx, false, nullptr, brokenFx, false};
  const int n = 70;
  for (float gain : {1.0f, 0.5f, 0.01f}) {
    compose::Look L;
    L.cur = L.prev = &broken;
    L.gain = gain;
    const uint32_t before = compose::mended();
    compose::paint(L, 0, n, B);
    int wrong = 0, lost = 0;
    for (int i = 0; i < n; i++) {
      const float want = i % 7 < 6 ? 0.0f : 0.5f * gain;
      if (!(B[i * 3] == want)) wrong++;
      if (!(B[i * 3 + 1] == 1.5f * gain) || !(B[i * 3 + 2] == 0.25f * gain)) lost++;
    }
    CHECK(wrong == 0, "every wrong value is dark and every sound one kept (gain %g: %d wrong)", (double)gain, wrong);
    CHECK(lost == 0, "the guard leaves sound values as they were (gain %g: %d changed)", (double)gain, lost);
    CHECK(compose::mended() - before == 60, "the guard counts what it put right (gain %g: %u)", (double)gain, (unsigned)(compose::mended() - before));
    // and through the blur of a long stick
    compose::render(L, 3, 0.032f, n, B, ACC);
    int odd = 0;
    for (int k = 0; k < n * 3; k++) if (!(B[k] >= 0.0f && B[k] <= 2.0f)) odd++;
    CHECK(odd == 0, "a blurred frame holds only brightnesses (gain %g: %d odd)", (double)gain, odd);
  }
  // off: nothing is worked out, and nothing is lit
  compose::Look L;
  L.cur = L.prev = &broken;
  L.gain = 0;
  brokenCalls = 0;
  memset(B, 0x7f, sizeof(B));
  const uint32_t before = compose::mended();
  const float full = compose::paint(L, 0, n, B);
  int lit = 0;
  for (int k = 0; k < n * 3; k++) if (B[k] != 0.0f) lit++;
  CHECK(brokenCalls == 0, "a stick that is off does not work its effect out (%d calls)", brokenCalls);
  CHECK(lit == 0 && full == 0.0f, "a stick that is off lights nothing (%d values lit)", lit);
  CHECK(compose::mended() == before, "and there is nothing to put right");
  // every real effect, off, at any time: dark, with no value put right
  int litReal = 0;
  for (int e = 0; e < fx::COUNT; e++) {
    compose::Look R;
    R.cur = R.prev = &fx::EFFECTS[e];
    R.gain = 0; R.c.t = 3.1f * e;
    compose::paint(R, 0, N_SHORT, B);
    for (int k = 0; k < N_SHORT * 3; k++) if (B[k] != 0.0f) litReal++;
  }
  CHECK(litReal == 0, "every effect is dark when the stick is off (%d values lit)", litReal);
  puts("guard: wrong values dark, sound ones kept, off draws nothing");
}

static void testOrderBands() {
  compose::Look L;
  L.test = true;
  L.testRgb[0] = 1;
  float pixels[300];
  for (unsigned m=1; m<=7; m++) {
    L.testBands = m;
    compose::paintEffect(L, 0, 100, pixels);
    CHECK(pixels[0] == .46f && pixels[297] == .46f, "order marker lit at both ends");
    const int gaps[] = {76, 50, 24};
    for (int bit=0; bit<3; ++bit) {
      CHECK((pixels[3*gaps[bit]] == 0) == bool(m & (1<<bit)), "correct dark band");
    }
  }
}

int main() {
  testOrderBands();
  testUnchanged();
  testCometBlur();
  testTimeShift();
  testSpeedZero();
  testBrightnessAfterLimit();
  testGuard();
  if (failures) { printf("%d check(s) failed\n", failures); return 1; }
  puts("compose: all checks passed");
  return 0;
}
