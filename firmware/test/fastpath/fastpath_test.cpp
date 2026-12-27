// Checks the 0.9.9 speed-ups in src/effects.h and src/compose.h on a computer:
//  1. Exact path (every short stick, and any stick with Ctx::fast off): every effect and cue is bit
//     for bit what firmware 0.9.8 drew (effects_098.h), one pixel at a time and painted a picture at
//     a time with the per-frame values worked out once (prep); except the effects changed on purpose
//     since (0.9.13: christmas, harvest, candle, valentine, newyear), those new since (livingday), and
//     the V2 effects (src/fx2.h), which the simulator checks (test/effects).
//  2. Fast path (a long stick, 1,008 LEDs): the picture against the exact one. Errors are measured
//     on the value the strip is given (capped at 1) and on the light it shows (value squared times
//     255, the 8-bit step before dithering). Also how much the step from one LED to the next changes,
//     which would show banding.
//  3. The approximations themselves against double precision, over the arguments the effects use.
#include <initializer_list>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/compose.h"
#include "effects_098.h"

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static const int NMAX = 1008;
static float RA[NMAX * 3], RB[NMAX * 3], RC[NMAX * 3];

// ---------------------------------------------------------------- the cases
static const float TIMES[] = {0.0f, 0.37f, 3.1f, 17.25f, 40.0f, 123.456f, 250.7f, 777.7f, 2047.9f, 5000.3f, 20000.1f, 86400.5f, -1.7f};
static const int NT = sizeof(TIMES) / sizeof(TIMES[0]);
static const float LINE[][2] = {{0.5f, 1}, {0, 2}, {1, 2}, {0, 6}, {0.4f, 6}, {1, 6}, {0.37f, 5}};
static const int NL = sizeof(LINE) / sizeof(LINE[0]);
static const float COLORS[][3] = {{-1, 0, 0}, {1.0f, 0.08f, 0.5f}, {0.45f, 1.0f, 0.06f}, {1, 0.9f, 0.78f}};
static const int NC = sizeof(COLORS) / sizeof(COLORS[0]);
struct Beat { int bn; float ba[4], bl[4]; };
static const Beat BEATS[] = {
  {0, {99, 99, 99, 99}, {0, 0, 0, 0}},
  {1, {0.01f, 99, 99, 99}, {0.8f, 0, 0, 0}},
  {7, {0.05f, 0.55f, 1.05f, 1.55f}, {1, 0.6f, 0.9f, 0.5f}},
  {12, {0.2f, 0.7f, 1.2f, 1.7f}, {0.4f, 1, 0.7f, 0.8f}},
  {2, {0.6f, 1.1f, 99, 99}, {0.9f, 0.3f, 0, 0}},
  {25, {0.1f, 0.5f, 0.9f, 1.4f}, {0.7f, 0.75f, 0.8f, 0.85f}},
  {101, {0.033f, 0.4f, 0.75f, 1.1f}, {0.3f, 0.5f, 1, 0.2f}},
  {40, {1.5f, 2, 2.5f, 3}, {1, 1, 1, 1}},
  {9, {2.6f, 3.1f, 3.6f, 4.1f}, {0.6f, 0.6f, 0.6f, 0.6f}},
  {33, {0.31f, 0.019f, 99, 99}, {0.5f, 0.9f, 0, 0}},
};
static const int NB = sizeof(BEATS) / sizeof(BEATS[0]);

template <class C> static void fill(C& c, float t, int k, int li, int ci, bool reduced, const Beat& b) {
  c.t = t; c.k = k; c.gx = LINE[li][0]; c.gn = (int)LINE[li][1];
  c.hasColor = COLORS[ci][0] >= 0;
  for (int j = 0; j < 3; j++) c.color[j] = c.hasColor ? COLORS[ci][j] : 0.0f;
  c.reduced = reduced; c.bn = b.bn;
  for (int j = 0; j < 4; j++) { c.ba[j] = b.ba[j]; c.bl[j] = b.bl[j]; }
}

// ---------------------------------------------------------------- 1. exact path == 0.9.8
// Effects whose look was changed on purpose since 0.9.8: not compared with it (0.9.13: christmas,
// thanksgiving and valentine drift faster and sparkle, candlelight has embers, new year was redone
// with fireworks). They stay in the fast path's checks below.
static const char* const CHANGED[] = {"christmas", "harvest", "candle", "valentine", "newyear"};
static bool changedSince098(const char* id) {
  for (const char* c : CHANGED) if (!strcmp(id, c)) return true;
  return false;
}
// Effects that 0.9.8 did not have: nothing to compare them with. They stay in the fast path's checks.
static const char* const NEW[] = {"livingday", "celebrate"};
static bool newSince098(const char* id) {
  for (const char* c : NEW) if (!strcmp(id, c)) return true;
  return false;
}

static void testExact() {
  static const int NS[] = {60, 389, 403, 1008};
  long pixels = 0, bad[fx::COUNT] = {0};
  int compared = 0, redrawn = 0;
  for (int e = 0; e < fx::COUNT; e++) {
    if (fx::EFFECTS[e].v2) { redrawn++; continue; }   // a V2 effect: its reference is the simulator (test/effects)
    if (changedSince098(fx::EFFECTS[e].id)) { printf("exact path: %s changed on purpose since 0.9.8, not compared\n", fx::EFFECTS[e].id); continue; }
    if (newSince098(fx::EFFECTS[e].id)) {
      CHECK(fx098::byId(fx::EFFECTS[e].id) == nullptr, "effect %s is listed as new but is in 0.9.8", fx::EFFECTS[e].id);
      printf("exact path: %s is new since 0.9.8, not compared\n", fx::EFFECTS[e].id);
      continue;
    }
    // matched by id: the list order may change (0.9.13 moved Fire after Stripes)
    const fx098::Effect* old = fx098::byId(fx::EFFECTS[e].id);
    CHECK(old != nullptr, "effect %s is not in 0.9.8", fx::EFFECTS[e].id);
    if (!old) continue;
    compared++;
    const bool audio = fx::EFFECTS[e].audio;
    for (int ti = 0; ti < NT; ti++) for (int k : {0, 7}) for (int li = 0; li < NL; li++) for (int ci = 0; ci < NC; ci++)
    for (int red = 0; red < 2; red++) for (int bi = 0; bi < (audio ? NB : 1); bi++) for (int n : NS) {
      fx098::Ctx r = {};
      fx::Ctx c;
      fill(r, TIMES[ti], k, li, ci, red != 0, BEATS[bi]);
      fill(c, TIMES[ti], k, li, ci, red != 0, BEATS[bi]);
      float q[fx::QN];
      fx::Ctx cp = c;
      if (fx::EFFECTS[e].prep) { fx::EFFECTS[e].prep(c, q); cp.q = q; }
      for (int i = 0; i < n; i++) {
        const float s = (i + 0.5f) / n;
        float a[3] = {0, 0, 0}, b[3] = {0, 0, 0}, d[3] = {0, 0, 0};
        old->fn(s, i, n, r, a);
        fx::EFFECTS[e].fn(s, i, n, cp, b);          // as compose paints it
        if (i % 5 == 0) fx::EFFECTS[e].fn(s, i, n, c, d);  // one pixel on its own
        else memcpy(d, b, sizeof d);
        if (memcmp(a, b, sizeof a) || memcmp(a, d, sizeof a)) {
          if (bad[e]++ < 3) printf("  %s differs: t=%g k=%d line=%d colour=%d reduced=%d beat=%d n=%d i=%d: %.9g %.9g %.9g vs %.9g %.9g %.9g\n",
                                   fx::EFFECTS[e].id, (double)TIMES[ti], k, li, ci, red, bi, n, i,
                                   (double)a[0], (double)a[1], (double)a[2], (double)b[0], (double)b[1], (double)b[2]);
        }
        pixels++;
      }
    }
    CHECK(bad[e] == 0, "exact path: %s differs from 0.9.8 in %ld pixels", fx::EFFECTS[e].id, bad[e]);
  }
  CHECK(compared > 0, "exact path compared no effect");
  printf("exact path: %ld pixels of %d effects bit for bit as 0.9.8 (n = 60, 389, 403, 1008); %d V2 effects not compared\n", pixels, compared, redrawn);

  // cues, one pixel at a time and as compose paints them
  long cuePixels = 0, cueBad = 0;
  const float col[3] = {1, 0.85f, 0.6f};
  for (int kind = 0; kind < fx::CUE_COUNT; kind++) for (int ei = -3; ei < 80; ei++) for (int gn = 1; gn <= 6; gn++)
  for (int idx = 0; idx < gn; idx++) for (int n : {389, 1008}) {
    const float e = ei * 0.0413f;
    compose::Look L;
    L.cur = L.prev = &fx::EFFECTS[0];
    L.cue = kind; L.cueE = e; L.cueIdx = idx; L.cueGn = gn; memcpy(L.cueRgb, col, sizeof col);
    for (int i = 0; i < n * 3; i++) RA[i] = RB[i] = RC[i] = 0.01f * (float)(i % 7);
    compose::paintCue(L, 0, n, RC);
    for (int i = 0; i < n; i++) {
      const float s = (i + 0.5f) / n;
      fx098::cuePixel(kind, e, s, idx, gn, col, &RA[i * 3]);
      fx::cuePixel(kind, e, s, idx, gn, col, &RB[i * 3]);
    }
    if (memcmp(RA, RB, sizeof(float) * n * 3) || (e >= 0 && memcmp(RA, RC, sizeof(float) * n * 3))) cueBad++;
    cuePixels += n;
  }
  CHECK(cueBad == 0, "exact path: cues differ from 0.9.8 in %ld cases", cueBad);
  printf("exact path: %ld cue pixels bit for bit as 0.9.8\n", cuePixels);
}

// ---------------------------------------------------------------- 2. fast path against exact
static inline float capped(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
static inline float light(float v) { v = capped(v); return v * v * 255.0f; }   // gamma 2, before the current limit

struct Err { double value, step, dimStep, jump; long flips; };

static void compare(const float* ex, const float* fa, int n, Err& er) {
  for (int k = 0; k < n * 3; k++) {
    const double dv = fabs((double)capped(fa[k]) - (double)capped(ex[k]));
    const double ds = fabs((double)light(fa[k]) - (double)light(ex[k]));
    if (dv > er.value) er.value = dv;
    if (ds > er.step) er.step = ds;
    if (light(ex[k]) < 32.0f && ds > er.dimStep) er.dimStep = ds;
    if (ds > 0.5) er.flips++;
    if (k >= 3) {
      const double j = fabs(((double)capped(fa[k]) - (double)capped(fa[k - 3])) - ((double)capped(ex[k]) - (double)capped(ex[k - 3])));
      if (j > er.jump) er.jump = j;
    }
  }
}

// Times of day for Living Day (minutes after midnight, -1 = not known): unknown, night, the eased
// start at 7:00, morning, an hour's wave and its clock, evening, the late fade.
static const float WALLS[] = {-1.0f, 300.0f, 420.25f, 450.0f, 600.05f, 785.4f, 1050.0f, 1080.125f, 1100.3f, 1200.0f, 1335.0f};
static const int NWALL = sizeof(WALLS) / sizeof(WALLS[0]);

static void testFast() {
  const int n = 1008;
  printf("\nfast path at %d LEDs against exact: largest difference in value (0..1), in light steps (0..255,\n"
         "all pixels / pixels darker than step 32), and in the change from one LED to the next\n", n);
  printf("%-11s %11s %9s %9s %11s %7s\n", "effect", "value", "step", "dim step", "LED to LED", "pixels");
  Err all = {0, 0, 0, 0, 0};
  for (int e = 0; e < fx::COUNT; e++) {
    const bool audio = fx::EFFECTS[e].audio;
    const bool clock = !strcmp(fx::EFFECTS[e].id, "livingday");
    Err er = {0, 0, 0, 0, 0};
    long px = 0;
    for (int ti = 0; ti < NT; ti++) for (int k : {0, 3, 9}) for (int li = 0; li < NL; li++) for (int ci = 0; ci < NC; ci++)
    for (int red = 0; red < 2; red++) for (int bi = 0; bi < (audio ? NB : 1); bi++) for (int wi = 0; wi < (clock ? NWALL : 1); wi++) {
      compose::Look L;
      L.cur = L.prev = &fx::EFFECTS[e];
      fill(L.c, TIMES[ti], k, li, ci, red != 0, BEATS[bi]);
      if (clock) L.c.wall = WALLS[wi];
      for (int j = 0; j < 4; j++) L.age[j] = BEATS[bi].ba[j];
      L.gain = 1;
      L.c.fast = false; compose::paintEffect(L, 0, n, RA);
      L.c.fast = true;  compose::paintEffect(L, 0, n, RB);
      compare(RA, RB, n, er);
      px += n;
    }
    printf("%-11s %11.2e %9.4f %9.4f %11.2e %7ld\n", fx::EFFECTS[e].id, er.value, er.step, er.dimStep, er.jump, px);
    CHECK(er.dimStep <= 1.0, "%s: dim pixels differ by more than one step (%g)", fx::EFFECTS[e].id, er.dimStep);
    CHECK(er.value <= 0.01, "%s: differs by more than 1%% of full scale (%g)", fx::EFFECTS[e].id, er.value);
    CHECK(er.jump <= 0.01, "%s: LED-to-LED steps differ (%g)", fx::EFFECTS[e].id, er.jump);
    if (er.value > all.value) all.value = er.value;
    if (er.step > all.step) all.step = er.step;
    if (er.dimStep > all.dimStep) all.dimStep = er.dimStep;
    if (er.jump > all.jump) all.jump = er.jump;
  }
  // the cues (the wave uses a Gaussian)
  Err cue = {0, 0, 0, 0, 0};
  for (int kind = 0; kind < fx::CUE_COUNT; kind++) for (int ei = 0; ei < 80; ei++) for (int gn = 1; gn <= 6; gn++) for (int idx = 0; idx < gn; idx++) {
    compose::Look L;
    L.cur = L.prev = &fx::EFFECTS[0];
    L.cue = kind; L.cueE = ei * 0.0413f; L.cueIdx = idx; L.cueGn = gn;
    L.cueRgb[0] = 1; L.cueRgb[1] = 0.85f; L.cueRgb[2] = 0.6f;
    memset(RA, 0, sizeof(float) * n * 3); memset(RB, 0, sizeof(float) * n * 3);
    L.c.fast = false; compose::paintCue(L, 0, n, RA);
    L.c.fast = true;  compose::paintCue(L, 0, n, RB);
    compare(RA, RB, n, cue);
  }
  printf("%-11s %11.2e %9.4f %9.4f %11.2e\n", "cues", cue.value, cue.step, cue.dimStep, cue.jump);
  CHECK(cue.value <= 0.01 && cue.dimStep <= 1.0, "cues: fast path too far from exact");
  printf("all effects: value %.2e, step %.4f, dim step %.4f, LED to LED %.2e\n", all.value, all.step, all.dimStep, all.jump);

  // blur's square root: render() against the same average with sqrtf
  double worst = 0;
  for (int e = 0; e < fx::COUNT; e++) {
    compose::Look L;
    L.cur = L.prev = &fx::EFFECTS[e];
    fill(L.c, 123.456f, 2, 4, 0, false, BEATS[5]);
    L.together = true; L.sharedRate = 1; L.gain = 1; L.c.fast = true;
    compose::render(L, 3, 0.032f, n, RB, RC);
    for (int j = 0; j < 3; j++) {
      compose::paint(L, 0.032f * ((j + 0.5f) / 3 - 0.5f), n, RA);
      for (int k = 0; k < n * 3; k++) { float v = RA[k] < 1.0f ? RA[k] : 1.0f; RC[k] = j ? RC[k] + v * v : v * v; }
    }
    for (int k = 0; k < n * 3; k++) worst = fmax(worst, fabs((double)RB[k] - sqrt((double)RC[k] / 3.0)));
  }
  printf("blur square root: largest difference from the exact average %.2e\n", worst);
  CHECK(worst < 1e-5, "blur square root off (%g)", worst);
}

// Far out (0.9.11): the effects whose sines grow with time, after a day and up to four weeks of
// shared clock, where the arguments pass 65536 (the fast sine's first range).
static void testFar() {
  const int n = 1008;
  const float far[] = {104400.3f, 604800.7f, 2419200.1f};
  printf("\nfast path at %d LEDs, 29 hours to four weeks of effect time:\n", n);
  for (const char* id : {"rainbow", "chase", "confetti", "ripple", "harvest", "candle", "christmas", "valentine", "newyear", "sparks", "livingday"}) {
    const fx::Effect* fe = fx::byId(id);
    const bool clock = !strcmp(id, "livingday");
    Err er = {0, 0, 0, 0, 0};
    for (float t : far) for (int k : {0, 3}) for (int li = 0; li < NL; li++) for (int ci = 0; ci < NC; ci++)
    for (int bi = 0; bi < (fe->audio ? NB : 1); bi++) for (int wi = 0; wi < (clock ? NWALL : 1); wi++) {
      compose::Look L;
      L.cur = L.prev = fe;
      fill(L.c, t, k, li, ci, false, BEATS[bi]);
      if (clock) L.c.wall = WALLS[wi];
      for (int j = 0; j < 4; j++) L.age[j] = BEATS[bi].ba[j];
      L.gain = 1;
      L.c.fast = false; compose::paintEffect(L, 0, n, RA);
      L.c.fast = true;  compose::paintEffect(L, 0, n, RB);
      compare(RA, RB, n, er);
    }
    printf("%-11s %11.2e %9.4f %9.4f %11.2e\n", id, er.value, er.step, er.dimStep, er.jump);
    CHECK(er.dimStep <= 1.0 && er.value <= 0.01 && er.jump <= 0.01, "%s: fast path too far from exact at large times", id);
  }
}

// ---------------------------------------------------------------- 3. the approximations
static uint32_t rng = 12345;
static float uni(float a, float b) { rng = rng * 1664525u + 1013904223u; return a + (b - a) * (float)(rng >> 8) * (1.0f / 16777216.0f); }

static void testApprox() {
  printf("\napproximations against double precision (and the float library), largest error:\n");
  double es = 0, ec = 0, ls = 0, lc = 0;
  for (int k = 0; k < 4000000; k++) {
    const float x = k < 2000000 ? uni(-7.0f, 7.0f) : uni(-65000.0f, 65000.0f);
    es = fmax(es, fabs((double)fx::approx::sin(x) - sin((double)x)));
    ec = fmax(ec, fabs((double)fx::approx::cos(x) - cos((double)x)));
    ls = fmax(ls, fabs((double)sinf(x) - sin((double)x)));
    lc = fmax(lc, fabs((double)cosf(x) - cos((double)x)));
  }
  printf("  sin, cos  |x| < 65000      %.2e, %.2e absolute   (library %.2e, %.2e)\n", es, ec, ls, lc);
  CHECK(es < 2e-6 && ec < 2e-6, "sin/cos approximation");
  // far out (0.9.11): an effect's time times its rate after a day to some months of shared clock,
  // up to 2^24, where the approximation hands over to the library
  es = ec = ls = lc = 0;
  for (int k = 0; k < 4000000; k++) {
    const float m = k < 1000000 ? uni(65536.0f, 70000.0f) : expf(uni(11.09f, 16.63f));   // 65536 .. 1.67e7
    const float x = k & 1 ? -m : m;
    if (!(fabsf(x) < 16777216.0f)) continue;
    es = fmax(es, fabs((double)fx::approx::sin(x) - sin((double)x)));
    ec = fmax(ec, fabs((double)fx::approx::cos(x) - cos((double)x)));
    ls = fmax(ls, fabs((double)sinf(x) - sin((double)x)));
    lc = fmax(lc, fabs((double)cosf(x) - cos((double)x)));
  }
  for (float x : {65536.0f, -65536.0f, 16777215.0f, -16777215.0f, 102943.7f, 1e6f, 3.6e6f, 1.2e7f}) {
    es = fmax(es, fabs((double)fx::approx::sin(x) - sin((double)x)));
    ec = fmax(ec, fabs((double)fx::approx::cos(x) - cos((double)x)));
  }
  printf("  sin, cos  65536 <= |x| < 2^24  %.2e, %.2e absolute   (library %.2e, %.2e)\n", es, ec, ls, lc);
  CHECK(es < 2e-6 && ec < 2e-6, "sin/cos approximation far out");
  double ee = 0, le = 0, ea = 0;
  for (int k = 0; k < 2000000; k++) {
    const float x = uni(-110.0f, 3.0f);
    const double ref = exp((double)x);
    const double a = (double)fx::approx::exp(x);
    ea = fmax(ea, fabs(a - ref));
    if (ref > 1e-30) { ee = fmax(ee, fabs(a - ref) / ref); le = fmax(le, fabs((double)expf(x) - ref) / ref); }
  }
  printf("  exp       -110 < x < 3     %.2e relative, %.2e absolute   (library %.2e)\n", ee, ea, le);
  CHECK(ee < 3e-6 && ea < 1e-5, "exp approximation");
  double ep = 0, lp = 0;
  const float ys[] = {1.3f, 1.4f, 1.7f, 2.4f, 5.0f, 0.5f};
  for (float y : ys) for (int k = 0; k < 400000; k++) {
    const float x = k < 200000 ? uni(0.0f, 1.0f) : expf(uni(-30.0f, 0.0f));
    if (x <= 0) continue;
    const double ref = pow((double)x, (double)y);
    if (ref < 1e-30) continue;
    ep = fmax(ep, fabs((double)fx::approx::pow(x, y) - ref) / ref);
    lp = fmax(lp, fabs((double)powf(x, y) - ref) / ref);
  }
  printf("  pow       0 < x <= 1, y in {0.5, 1.3, 1.4, 1.7, 2.4, 5}   %.2e relative   (library %.2e)\n", ep, lp);
  CHECK(ep < 2e-5, "pow approximation");
  double eq = 0;
  for (int k = 0; k < 2000000; k++) {
    const float x = k < 1000000 ? uni(0.0f, 4.0f) : expf(uni(-80.0f, 2.0f));
    if (x <= 0) continue;
    const double ref = sqrt((double)x);
    eq = fmax(eq, fabs((double)fx::approx::sqrt(x) - ref) / ref);
  }
  printf("  sqrt      0 < x < 4        %.2e relative\n", eq);
  CHECK(eq < 1e-6, "sqrt approximation");
  // floor: exact for every float in the ranges the effects use, -0 and halves included
  long badFloor = 0;
  for (int k = 0; k < 4000000; k++) {
    float x = k & 1 ? uni(-1e5f, 1e5f) : uni(-4.0f, 4.0f);
    if (k % 97 == 0) x = (float)((k / 97) % 41 - 20) * 0.5f;
    if (k == 2) x = -0.0f;
    const float a = fx::flo(x), b = floorf(x);
    if (memcmp(&a, &b, sizeof a)) badFloor++;
  }
  const float specials[] = {-0.0f, 0.0f, 8388607.5f, -8388607.5f, 8388608.0f, -8388609.0f, 3e38f, -3e38f, 1e-40f, -1e-40f, -0.5f, 0.5f};
  for (float x : specials) { const float a = fx::flo(x), b = floorf(x); if (memcmp(&a, &b, sizeof a)) badFloor++; }
  { const float x = NAN; CHECK(fx::flo(x) != fx::flo(x), "flo(NaN) is not NaN"); }
  CHECK(badFloor == 0, "flo differs from floorf %ld times", badFloor);
  printf("  floor     bit for bit as floorf (%s)\n", badFloor ? "NO" : "yes");
  long badGrain = 0;
  for (int n = 1; n < 200000; n++) {
    const int32_t g0 = (int32_t)(((int64_t)n * 2 + 519) / 1040);
    if (fx::grain(n) != (g0 < 1 ? 1 : g0)) badGrain++;
  }
  CHECK(badGrain == 0, "grain changed");
}

int main() {
  testApprox();
  testFast();
  testFar();
  printf("\n");
  testExact();
  if (failures) { printf("%d check(s) failed\n", failures); return 1; }
  puts("fastpath: all checks passed");
  return 0;
}
