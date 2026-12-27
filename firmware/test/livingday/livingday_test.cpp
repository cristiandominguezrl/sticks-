// Checks Living Day V2 as the firmware draws it (sim.h: the current limit as at full brightness,
// gamma, a long stick's blur and rounding), on a computer:
//  1. At 100 % it never reaches the current limit, on the 1,008-LED stick, the 900-LED one or a party
//     stick: every five minutes of the day, through the hour's swell, and through every form of
//     celebration (in gold, teal and white) at the time of day it is played.
//  2. It is dark at night (bedtime to half an hour before waking), for other wake and bed times too.
//  3. The light follows the day: it rises through the dawn, is highest in the first hours after
//     waking, and falls from there to bedtime.
//  4. From a little after sunset (about three hours before bed) it has no blue light, celebrations
//     included.
//  5. Nothing sits in the LED's lowest steps: a lit LED's brightest channel is at step 8 or more on a
//     short stick, 5 on a long one (V2 runs at 0.77 there; its blur may soften an edge: under 1 %).
#include <math.h>
#include <stdio.h>

#include "sim.h"

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL: " __VA_ARGS__); printf("\n"); } else { printf("ok    " __VA_ARGS__); printf("\n"); } } while (0)

static int lowStep = 8;               // a lit LED's brightest channel is at least this
static int rForm = 0;                 // the celebration run() plays
static float rCol[3] = {-1, 0, 0};

struct Seen { float limMin = 1, maMax = 0, light = 0; long lit = 0, low = 0, blue = 0; };

// `secs` seconds at the time of day `wall` (minutes), a picture every frame; the light is the mean.
static Seen run(sim::Runner& r, const sim::Stick& st, float wall, float secs, float cel = -1) {
  static sim::Frame f;
  Seen s;
  const int frames = (int)(secs * st.fps) + 1;
  double light = 0;
  for (int k = 0; k < frames; k++) {
    const float dt = k / st.fps;
    if (cel >= 0) r.celebrate(cel + dt, rForm, rCol[0], rCol[1], rCol[2]);
    r.frame(100 + dt, wall + dt / 60.0f, &f);
    if (f.limit < s.limMin) s.limMin = f.limit;
    if (f.ma > s.maMax) s.maMax = f.ma;
    double sum = 0;
    for (int i = 0; i < st.n; i++) {
      const uint8_t* p = f.px + i * 3;
      sum += (p[0] + p[1] + p[2]) / 255.0;
      const int top = p[0] > p[1] ? (p[0] > p[2] ? p[0] : p[2]) : (p[1] > p[2] ? p[1] : p[2]);
      if (top) { s.lit++; if (top < lowStep) s.low++; }
      if (p[2]) s.blue++;
    }
    light += sum / st.n;
  }
  s.light = (float)(light / frames);
  return s;
}
// The wake horizon and first half hour are fixed even on the shortest and
// longest schedules. Test the whole curve including the joins to and from noon.
static void firstLight() {
  using fx::v2::ldSunHeight;
  const int sunsets[] = {180, 660, 690, 1199};
  for (int s : sunsets) {
    bool continuous = true;
    float last = ldSunHeight(-0.25f, (float)s, 0.0f);
    for (int j = 0; j <= 4 * s; j++) {
      const float x = 0.25f * (float)j;
      const float height = ldSunHeight(x, (float)s, sinf(3.14159265f * x / (float)s));
      const float step = (j <= 2 * s ? 1.0f : -1.0f) * (height - last);
      if (!isfinite(step) || step < -1e-6f || step > 0.0031f) continuous = false;
      if ((j == 0 || j == 4 * s) && fabsf(height - 0.143f) > 1e-6f) continuous = false;
      if (j == 120 && fabsf(height - 0.404f) > 1e-6f) continuous = false;
      if (j == 2 * s && fabsf(height - 0.72f) > 1e-6f) continuous = false;
      last = height;
    }
    CHECK(continuous, "dawn to sunset in %d minutes, crosses horizon at wake and climbs smoothly to noon", s);
  }
  // The first position owns the disk. At 7:10 its center is at 25.2%.
  // Test whole strips on both sides of a wall and in odd and even groups.
  static sim::Frame f;
  const int counts[] = {1, 2, 3, 4, 6};
  for (int n : counts) {
    bool ok = true;
    float peak = 0.0f;
    int disks = 0;
    for (int k = 0; k < n; k++) {
      const sim::Stick st = {k ? 1008 : 1016, 3000, true, 30};
      sim::Runner r(st, fx::byId("livingday"), 1.0f);
      r.position(k, n);
      r.day(420, 1350, 42);
      for (int h = -60; h <= 125; h++) {
        r.frame(110.0f + 30.0f * (float)(h + 60), 420.0f + 0.5f * (float)h, &f);
        if (f.ma > peak) peak = f.ma;
        if (f.limit < 1.0f || !isfinite(f.ma)) ok = false;
        if (h == -60 && f.full != 0.0f) ok = false;
        if (h > -60 && f.full <= 0.0f) ok = false;
        if (h == 20) {
          int width = 0, reflection = 0;
          for (int i = 0; i < st.n; i++) {
            const float y = ((float)i + 0.5f) / (float)st.n;
            if (y > 0.231f && y < 0.273f && f.px[3 * i] > 55) width++;
            if (y < 0.13f && f.px[3 * i] > 12) reflection++;
          }
          if (width > 22) disks++;
          if ((width > 22) != (k == 0) || !reflection) ok = false;
        }
      }
    }
    CHECK(ok && disks == 1, "%d sticks at dawn: one sun, reflections below, no limiting (max %.0f mA)", n, (double)peak);
  }
}
int main() {
  firstLight();
  const sim::Stick sticks[3] = {sim::BIG, sim::EIGHT, sim::SHORT};
  const char* names[3] = {"1,008 LEDs", "900 LEDs", "389 LEDs"};
  // forms and when they play (minutes): the day's fireworks, its echo, the morning show, evening
  // willows and their echo, the lantern and its echo
  const int forms[7] = {1, 5, 8, 2, 6, 3, 7};
  const float formWall[7] = {750, 780, 435, 1170, 1180, 1290, 1300};
  const float cols[3][3] = {{-1, 0, 0}, {0, 200 / 255.0f, 180 / 255.0f}, {1, 0.9f, 0.78f}};
  for (int s = 0; s < 3; s++) {
    const sim::Stick& st = sticks[s];
    // the 0.2 cut gives step 10 at full level; a 6 ft stick runs V2 at 0.77 (step 6); blur softens edges
    lowStep = st.longStick ? 5 : 8;
    float limMin = 1, maMax = 0;
    long lit = 0, low = 0, blueLate = 0;
    float dayLight[48] = {};
    for (int m = 0; m < 1440; m += 5) {
      sim::Runner r(st, fx::byId("livingday"), 1.0f);
      r.day(-1, -1, m / 5);
      const Seen a = run(r, st, (float)m + 0.5f, 1.0f);
      if (a.limMin < limMin) limMin = a.limMin;
      if (a.maMax > maMax) maMax = a.maMax;
      lit += a.lit; low += a.low;
      if (m >= 1150 || m < 360) blueLate += a.blue;   // 19:10 on: past the cap's last crimson
      if (m % 30 == 0) dayLight[m / 30] = a.light;
    }
    {   // the hour's swell at 11:00 and 20:00, and a minute either side of it
      const float at[2] = {659.9f, 1199.9f};
      for (float w : at) {
        sim::Runner r(st, fx::byId("livingday"), 1.0f);
        const Seen a = run(r, st, w, 14.0f);
        if (a.limMin < limMin) limMin = a.limMin;
        if (a.maMax > maMax) maMax = a.maMax;
      }
    }
    CHECK(limMin >= 1.0f, "%s at 100 %% through the day: never limited (most %.0f of %.0f mA)", names[s], (double)maMax, (double)st.supply);
    CHECK(blueLate == 0, "%s: no blue from 19:10 to the morning (%ld LED-frames with blue)", names[s], blueLate);
    const double share = lit ? (double)low / (double)lit : 0;
    CHECK(share < (st.longStick ? 0.01 : 1e-9), "%s: %.3f %% of lit LEDs under step %d", names[s], 100 * share, lowStep);
    // dark at night, light from the dawn
    CHECK(dayLight[0] == 0 && dayLight[2 * 5] == 0 && dayLight[2 * 6] == 0 && dayLight[2 * 23] == 0,
          "%s: dark at 0:00, 5:00, 6:00 and 23:00", names[s]);
    // the dawn rises, the first hours after waking are the brightest, then it falls to bedtime
    float peak = 0; int peakAt = 0;
    for (int k = 0; k < 48; k++) if (dayLight[k] > peak) { peak = dayLight[k]; peakAt = k; }
    CHECK(peakAt >= 15 && peakAt <= 20, "%s: brightest at %d:%02d (7:30 to 10:00)", names[s], peakAt / 2, peakAt % 2 * 30);
    const int fall[6] = {20, 24, 30, 34, 40, 44};   // 10:00, 12:00, 15:00, 17:00, 20:00, 22:00
    bool falls = true;
    for (int k = 1; k < 6; k++) if (!(dayLight[fall[k]] < dayLight[fall[k - 1]])) falls = false;
    CHECK(falls, "%s: falls from 10:00 to 22:00 (%.4f %.4f %.4f %.4f %.4f %.4f)", names[s], (double)dayLight[20], (double)dayLight[24],
          (double)dayLight[30], (double)dayLight[34], (double)dayLight[40], (double)dayLight[44]);
    CHECK(dayLight[44] < 0.25f * peak, "%s: 22:00 under a quarter of the morning's light (%.4f of %.4f)", names[s], (double)dayLight[44], (double)peak);
    // celebrations
    for (int f = 0; f < 7; f++) for (int k = 0; k < 3; k++) {
      sim::Runner r(st, fx::byId("livingday"), 1.0f);
      rForm = forms[f]; rCol[0] = cols[k][0]; rCol[1] = cols[k][1]; rCol[2] = cols[k][2];
      const float len = fx::v2::ldLength(forms[f]);
      const Seen a = run(r, st, formWall[f], len + 1.0f, 0.0f);
      CHECK(a.limMin >= 1.0f, "%s: celebration form %d in color %d never limited (most %.0f mA)", names[s], forms[f], k, (double)a.maMax);
      // the evening's willows show a cool goal color in the middle of their trails only; at wind-down nothing has blue
      if (formWall[f] >= 1290 || (formWall[f] >= 1170 && k == 0)) CHECK(a.blue == 0, "%s: form %d in color %d has no blue (%ld)", names[s], forms[f], k, a.blue);
      // the fireworks' glitter fades out through the low steps on a long stick, as Celebrate's does
      const double sh = a.lit ? (double)a.low / (double)a.lit : 0;
      CHECK(sh < (st.longStick ? 0.06 : 1e-9), "%s: form %d in color %d: %.3f %% of lit LEDs under step %d", names[s], forms[f], k, 100 * sh, lowStep);
    }
  }
  // other wake and bed times: dark from bedtime to the dawn
  {
    const float sleeps[3][2] = {{360, 1320}, {540, 60}, {600, 900}};
    for (const auto& sp : sleeps) {
      sim::Runner r(sim::SHORT, fx::byId("livingday"), 1.0f);
      r.day(sp[0], sp[1], 3);
      long litNight = 0, litDay = 0;
      for (int m = 0; m < 1440; m += 10) {
        float x = m - sp[0]; if (x < 0) x += 1440; if (x >= 1410) x -= 1440;
        float D = sp[1] - sp[0]; if (D < 0) D += 1440; if (D < 360) D = 360;
        const Seen a = run(r, sim::SHORT, (float)m + 0.5f, 0.1f);
        if (x < -30 || x >= D) litNight += a.lit; else if (x > 0) litDay += a.lit;
      }
      CHECK(litNight == 0 && litDay > 0, "wake %02d:%02d, bed %02d:%02d: dark at night, lit by day", (int)sp[0] / 60, (int)sp[0] % 60,
            (int)sp[1] / 60, (int)sp[1] % 60);
    }
  }
  printf(failures ? "%d FAILED\n" : "livingday: all checks passed\n", failures);
  return failures ? 1 : 0;
}
