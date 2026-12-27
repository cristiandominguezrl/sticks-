// Prints what Living Day sends each kind of stick over one 12-minute cycle, scene by scene, at a few
// times of day: the current limit, the current, how much of the light sits on the lowest steps
// (1 to 7, which a long stick rounds instead of dithering), and the light compared with the original
// pole. Simulated on a computer (sim.h), not measured on a stick.
//   survey [brightness]   (default 0.45, the Day look)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sim.h"

int main(int argc, char** argv) {
  const float bri = argc > 1 ? (float)atof(argv[1]) : 0.45f;
  const fx::Effect* e = fx::byId("livingday");
  if (!e) { printf("no livingday\n"); return 1; }
  const bool free = argc > 2 && !strcmp(argv[2], "free");   // no supply limit: the effect's own light
  sim::Stick sticks[] = {sim::BIG, sim::EIGHT, sim::SHORT};
  if (free) for (sim::Stick& s : sticks) s.supply = 1e9f;
  const char* names[] = {"big 1008", "stick8 900", "short 389"};
  const float walls[] = {600, 1080, 1230, 1305};   // 10:00, 18:00, 20:30, 21:45
  static sim::Frame f;
  printf("brightness %.2f\n", (double)bri);
  // low%: of the LEDs lit (red), those on steps 1 to 7; lowL%: the share of the light on those steps
  printf("%-11s %5s %-6s %6s %6s %6s %6s %7s %6s %6s %5s\n", "stick", "time", "scene", "limMin", "limAvg", "mA", "mAmax", "light", "low%", "lowL%", "peak");
  for (int si = 0; si < 3; si++) {
    for (float w : walls) {
      sim::Runner r(sticks[si], e, bri);
      const int frames = (int)(720 * sticks[si].fps);
      double lim[4] = {0}, ma[4] = {0}, light[4] = {0}, low[4] = {0}, lit[4] = {0}, cnt[4] = {0}, lowLight[4] = {0};
      float limMin[4] = {1, 1, 1, 1}, maMax[4] = {0}; int peak[4] = {0};
      const int body = sticks[si].n;   // the whole stick (the clock at the top was taken out in 0.9.16)
      for (int k = 0; k < frames; k++) {
        const float t = k / sticks[si].fps;
        r.frame(t, w, &f);
        const int sc = (int)(t / 180) % 4;
        if (t - sc * 180.0f < 30.0f || t - sc * 180.0f > 150.0f) continue;   // the middle of each scene
        lim[sc] += (double)f.limit; ma[sc] += (double)f.ma; cnt[sc]++;
        if (f.limit < limMin[sc]) limMin[sc] = f.limit;
        if (f.ma > maMax[sc]) maMax[sc] = f.ma;
        for (int i = 0; i < sticks[si].n * 3; i++) {
          const int b = f.px[i];
          light[sc] += b / 255.0;
          if (b < 8) lowLight[sc] += b / 255.0;
          if (i >= body * 3) continue;
          if (i % 3 == 0 && b) { lit[sc]++; if (b < 8) low[sc]++; }   // red, the brightest channel
          if (b > peak[sc]) peak[sc] = b;
        }
      }
      for (int sc = 0; sc < 4; sc++) {
        const char* sn[] = {"bands", "pools", "comet", "ribbon"};
        printf("%-11s %02d:%02d %-6s %6.2f %6.2f %6.0f %6.0f %7.4f %5.1f%% %5.1f%% %5d\n", names[si], (int)w / 60, (int)w % 60, sn[sc],
               (double)limMin[sc], lim[sc] / cnt[sc], ma[sc] / cnt[sc], (double)maMax[sc], light[sc] / cnt[sc] / sticks[si].n,
               lit[sc] ? 100.0 * low[sc] / lit[sc] : 0.0, light[sc] ? 100.0 * lowLight[sc] / light[sc] : 0.0, peak[sc]);
      }
    }
  }
  return 0;
}
