// Checks the C++ effects (firmware/src/effects.h, the V2 ones in src/fx2.h) against vectors produced
// by the JavaScript effects (gen_vectors.mjs). Usage: effects_test <vectors-file>
//
// The JS computes in double and the C++ in float, so a few vectors that sit
// right on a floor() or threshold edge can legitimately differ. A vector
// fails if any channel is off by more than TOLERANCE. An effect passes if at
// most MAX_FAIL_RATE of its vectors fail and its mean error is below MAX_MEAN.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/effects.h"

static const float TOLERANCE = 0.004f;
static const double MAX_FAIL_RATE = 0.002;
static const double MAX_MEAN = 0.0005;

struct Stats {
  long vectors;
  long failures;
  double maxErr;
  double sumErr;  // over all channels
};

static int checkApi() {
  int bad = 0;
  if (fx::byId("rainbow") != &fx::EFFECTS[0]) { puts("byId(rainbow) wrong"); bad++; }
  if (fx::byId("beatripple") != &fx::EFFECTS[35]) { puts("byId(beatripple) wrong"); bad++; }
  if (fx::byId("orrery") != &fx::EFFECTS[36]) { puts("byId(orrery) wrong"); bad++; }
  if (fx::byId("locksmith") != &fx::EFFECTS[37]) { puts("byId(locksmith) wrong"); bad++; }
  if (fx::byId("murmur") != &fx::EFFECTS[38]) { puts("byId(murmur) wrong"); bad++; }
  if (fx::byId("counter") != &fx::EFFECTS[39]) { puts("byId(counter) wrong"); bad++; }
  if (fx::byId("eclipse") != &fx::EFFECTS[40]) { puts("byId(eclipse) wrong"); bad++; }
  if (fx::byId("imprint") != &fx::EFFECTS[41]) { puts("byId(imprint) wrong"); bad++; }
  if (fx::byId("refrain") != &fx::EFFECTS[42]) { puts("byId(refrain) wrong"); bad++; }
  if (fx::byId("swell") != &fx::EFFECTS[43]) { puts("byId(swell) wrong"); bad++; }
  if (fx::byId("flashbulbs") != &fx::EFFECTS[54]) { puts("byId(flashbulbs) wrong"); bad++; }
  if (fx::byId("surge") != &fx::EFFECTS[56]) { puts("byId(surge) wrong"); bad++; }
  // Keep the original six audio IDs in place. Refrain is appended, then Dark Room's Blackout and Surge.
  for (int e = 0; e < fx::COUNT; e++) if (fx::EFFECTS[e].audio != ((e >= 30 && e <= 35) || e == 42 || e == 55 || e == 56)) { printf("audio flag wrong: %s\n", fx::EFFECTS[e].id); bad++; }
  // the firmware keeps an effect id in char[12] (model.h), so an id longer than 11 is cut and not found
  for (int e = 0; e < fx::COUNT; e++) if (strlen(fx::EFFECTS[e].id) > 11) { printf("id too long: %s\n", fx::EFFECTS[e].id); bad++; }
  if (fx::byId("nope") != 0) { puts("byId(unknown) should be null"); bad++; }
  float c[3] = {9, 9, 9};
  if (!fx::paletteColor("pink", c) || c[0] != 1.0f || c[1] != 0.08f || c[2] != 0.5f) {
    puts("paletteColor(pink) wrong"); bad++;
  }
  if (!fx::paletteColor("violet", c) || c[0] != 0.55f || c[1] != 0.18f || c[2] != 1.0f) {
    puts("paletteColor(violet) wrong"); bad++;
  }
  c[0] = c[1] = c[2] = 9;
  if (fx::paletteColor("nope", c) || c[0] != 9.0f) { puts("paletteColor(unknown) wrong"); bad++; }
  // grain: dots are the same real size on 4 ft and 6 ft sticks
  if (fx::grain(60) != 1 || fx::grain(389) != 1 || fx::grain(780) != 1 || fx::grain(781) != 2 ||
      fx::grain(1008) != 2 || fx::grain(1300) != 2 || fx::grain(1301) != 3) {
    puts("grain wrong"); bad++;
  }
  return bad;
}

int main(int argc, char** argv) {
  if (argc < 2) { fprintf(stderr, "usage: %s <vectors-file>\n", argv[0]); return 2; }
  FILE* in = fopen(argv[1], "r");
  if (!in) { perror(argv[1]); return 2; }

  int failed = checkApi();

  static char line[512];
  if (!fgets(line, sizeof line, in) || line[0] != '#') {
    fprintf(stderr, "missing effect list on the first line\n");
    return 2;
  }
  // The generator names the effects in its order; the C++ order must match.
  char* save = 0;
  char* tok = strtok_r(line + 1, " \n", &save);
  for (int e = 0; e < fx::COUNT; e++, tok = strtok_r(0, " \n", &save)) {
    if (!tok || strcmp(tok, fx::EFFECTS[e].id) != 0) {
      fprintf(stderr, "effect %d: JS has '%s', C++ has '%s'\n", e, tok ? tok : "(none)", fx::EFFECTS[e].id);
      return 2;
    }
  }
  if (tok) { fprintf(stderr, "JS has more than %d effects\n", fx::COUNT); return 2; }

  Stats st[fx::COUNT];
  memset(st, 0, sizeof st);

  long lineNo = 1;
  while (fgets(line, sizeof line, in)) {
    lineNo++;
    int ei, k, gn, hasColor, reduced, bn, i, n, day, celForm;
    float t, gx, r, g, b, s, ba[4], bl[4], wall, wake, bed, cel, cc[3], exp[3];
    if (sscanf(line, "%d %f %d %f %d %d %f %f %f %d %d %f %f %f %f %f %f %f %f %f %f %f %d %f %d %f %f %f %d %d %f %f %f %f", &ei, &t,
               &k, &gx, &gn, &hasColor, &r, &g, &b, &reduced, &bn, &ba[0], &ba[1], &ba[2], &ba[3], &bl[0], &bl[1], &bl[2], &bl[3],
               &wall, &wake, &bed, &day, &cel, &celForm, &cc[0], &cc[1], &cc[2], &i, &n, &s, &exp[0], &exp[1], &exp[2]) != 34 ||
        ei < 0 || ei >= fx::COUNT) {
      fprintf(stderr, "bad vector on line %ld\n", lineNo);
      return 2;
    }
    fx::Ctx c;
    c.t = t; c.k = k; c.gx = gx; c.gn = gn; c.hasColor = hasColor != 0;
    c.color[0] = r; c.color[1] = g; c.color[2] = b;
    c.reduced = reduced != 0;
    c.bn = bn;
    for (int j = 0; j < 4; j++) { c.ba[j] = ba[j]; c.bl[j] = bl[j]; }
    c.wall = wall;
    c.n = n;
    c.wake = wake; c.bed = bed; c.day = day; c.cel = cel; c.celForm = celForm;
    c.celCol[0] = cc[0]; c.celCol[1] = cc[1]; c.celCol[2] = cc[2];

    // as compose paints: the effect's per-frame values worked out once for the picture (the vectors
    // of one picture come one after another), and every pixel drawn from them
    static float q[fx::QN];
    static float key[30];
    static bool have = false;
    const float now[30] = {(float)ei, t, (float)k, gx, (float)gn, (float)hasColor, r, g, b, (float)reduced, (float)bn,
                           ba[0], ba[1], ba[2], ba[3], bl[0], bl[1], bl[2], bl[3], wall, (float)n, wake, bed, (float)day,
                           cel, (float)celForm, cc[0], cc[1], cc[2], 0};
    if (fx::EFFECTS[ei].prep) {
      if (!have || memcmp(key, now, sizeof key) != 0) { fx::EFFECTS[ei].prep(c, q); memcpy(key, now, sizeof key); have = true; }
      c.q = q;
    }

    float out[3] = {0, 0, 0};
    fx::EFFECTS[ei].fn(s, i, n, c, out);

    Stats& a = st[ei];
    a.vectors++;
    bool bad = false;
    for (int ch = 0; ch < 3; ch++) {
      const double err = fabs((double)out[ch] - (double)exp[ch]);
      if (!(err <= TOLERANCE)) bad = true;  // also catches NaN
      if (!(err <= a.maxErr)) a.maxErr = err;
      a.sumErr += err;
    }
    if (bad && (++a.failures <= 3 || getenv("ALLFAIL")))   // the first few of each effect, to see where it differs
      printf("  %s line %ld: t=%g k=%d gx=%g gn=%d colour=%d reduced=%d bn=%d ba0=%g wall=%g i=%d n=%d: %.6f %.6f %.6f, JS %.6f %.6f %.6f\n",
             fx::EFFECTS[ei].id, lineNo, (double)t, k, (double)gx, gn, hasColor, reduced, bn, (double)ba[0], (double)wall, i, n,
             (double)out[0], (double)out[1], (double)out[2], (double)exp[0], (double)exp[1], (double)exp[2]);
  }
  fclose(in);

  printf("%-10s %8s %8s %9s %10s %10s\n", "effect", "vectors", "failures", "fail %", "max err", "mean err");
  long total = 0;
  for (int e = 0; e < fx::COUNT; e++) {
    const Stats& a = st[e];
    total += a.vectors;
    const double rate = a.vectors ? (double)a.failures / (double)a.vectors : 1.0;
    const double mean = a.vectors ? a.sumErr / (3.0 * (double)a.vectors) : 1.0;
    const bool ok = a.vectors > 0 && rate <= MAX_FAIL_RATE && mean < MAX_MEAN;
    printf("%-10s %8ld %8ld %8.3f%% %10.6f %10.7f%s\n", fx::EFFECTS[e].id, a.vectors, a.failures,
           rate * 100.0, a.maxErr, mean, ok ? "" : "  FAIL");
    if (!ok) failed++;
  }
  printf("%ld vectors; per-channel tolerance %.3f, max failure rate %.1f%%, max mean error %.4f\n",
         total, (double)TOLERANCE, MAX_FAIL_RATE * 100.0, MAX_MEAN);
  puts(failed ? "FAILED" : "PASSED");
  return failed ? 1 : 0;
}
