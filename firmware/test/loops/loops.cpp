// Looks for visible jumps in every effect over ten minutes of effect time, and for how long each
// takes to repeat, on a computer (src/effects.h, the short-stick code). A lighting desk loops an
// effect for as long as a scene lasts, so an effect that restarts with a jump shows it every loop.
//
// For each effect, frames are drawn 30 times a second at normal speed on a 389 LED stick. The
// change from one frame to the next is the mean over all LEDs and colours. A jump is a frame whose
// change is over 0.04 and over 6 times the effect's usual (median) change. The repeat length is
// the shortest time after which two seconds of frames come back within 0.004.
//
// Some effects are sharp on purpose (SHARP below): their jumps are flashes or falling blocks, not a
// restart. Each was checked in src/effects.h: its loop meets its own start.
//
//   run.sh                        report every effect
//   run.sh --check                fail if an effect on the desk (src/dmxpacket.cpp) jumps
//   run.sh --json effects.json    also write each desk effect's facts for fixtures/build.py
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <vector>

#include "../../src/dmxpacket.h"
#include "../../src/effects.h"

static const int N = 389, KEEP = 130;          // LEDs drawn, LEDs kept for the repeat search
static const float FPS = 30, SECONDS = 600;

struct Result { float median, worst, worstAt; int jumps; float firstJump; float repeat; std::vector<float> at10; };

// Jumps that are part of the effect, as read in src/effects.h:
static const char* const SHARP[][2] = {
  {"pulse", "each pulse rises in a tenth of its cycle; the cycle ends at 2 % and starts again from 0"},
  {"comet", "its comets are quick and bright, so a picture moves a lot of light; each starts below the stick and fades out"},
  {"stack", "each block drops in from the top; the full stick fades to dark before it starts again"},
  {"newyear", "firework flashes; the background moves on smoothly"},
};
static const char* sharpWhy(const char* id) {
  for (auto& s : SHARP) if (!strcmp(s[0], id)) return s[1];
  return nullptr;
}

static Result run(const fx::Effect& e, bool colour) {
  const int frames = (int)(SECONDS * FPS);
  std::vector<float> keep((size_t)frames * KEEP * 3);
  std::vector<float> change(frames, 0);
  std::vector<float> prev(N * 3), cur(N * 3), at10;
  fx::Ctx c = {};
  c.k = 0; c.gx = 0; c.gn = 1; c.reduced = false; c.bn = 0;
  for (int i = 0; i < 4; i++) { c.ba[i] = 99; c.bl[i] = 0; }
  c.hasColor = colour;
  if (colour) fx::paletteColor("cyan", c.color);
  float q[fx::QN];
  for (int f = 0; f < frames; f++) {
    c.t = f / FPS;
    c.q = nullptr;
    c.n = N;   // the LEDs, as compose gives them to prep
    if (e.prep) { e.prep(c, q); c.q = q; }
    for (int i = 0; i < N; i++) e.fn((i + 0.5f) / N, i, N, c, &cur[i * 3]);
    if (f) {
      double sum = 0;
      for (int j = 0; j < N * 3; j++) sum += fabsf(fminf(cur[j], 1) - fminf(prev[j], 1));
      change[f] = (float)(sum / (N * 3));
    }
    for (int k = 0; k < KEEP; k++) for (int ch = 0; ch < 3; ch++) keep[((size_t)f * KEEP + k) * 3 + ch] = fminf(cur[(k * 3) * 3 + ch], 1);
    if (f % (int)FPS == 0 && f < 20 * FPS) for (int j = 0; j < N * 3; j++) at10.push_back(fminf(cur[j], 1));
    std::swap(prev, cur);
  }
  Result r = {};
  r.at10 = at10;
  std::vector<float> sorted(change.begin() + 1, change.end());
  std::nth_element(sorted.begin(), sorted.begin() + sorted.size() / 2, sorted.end());
  r.median = sorted[sorted.size() / 2];
  r.firstJump = -1;
  for (int f = 1; f < frames; f++) {
    if (change[f] > r.worst) { r.worst = change[f]; r.worstAt = f / FPS; }
    if (change[f] > 0.04f && change[f] > 6 * r.median) { r.jumps++; if (r.firstJump < 0) r.firstJump = f / FPS; }
  }
  // the repeat: compare two seconds from 10 s on with two seconds from 10 s + T on
  const int from = (int)(10 * FPS), span = (int)(2 * FPS);
  r.repeat = -1;
  for (int T = (int)(0.5f * FPS); from + T + span < frames; T++) {
    double sum = 0;
    for (int f = 0; f < span && sum < 0.004 * span * KEEP * 3; f++)
      for (int j = 0; j < KEEP * 3; j++) sum += fabsf(keep[((size_t)(from + f)) * KEEP * 3 + j] - keep[((size_t)(from + T + f)) * KEEP * 3 + j]);
    if (sum / (span * KEEP * 3) < 0.004) { r.repeat = T / FPS; break; }
  }
  return r;
}

int main(int argc, char** argv) {
  bool check = false;
  const char* jsonPath = nullptr;
  for (int a = 1; a < argc; a++) {
    if (!strcmp(argv[a], "--check")) check = true;
    else if (!strcmp(argv[a], "--json") && a + 1 < argc) jsonPath = argv[++a];
  }
  FILE* js = jsonPath ? fopen(jsonPath, "w") : nullptr;
  if (js) fprintf(js, "{\n  \"note\": \"Written by firmware/test/loops/run.sh --json. Loop lengths at rate 128 (normal speed), with the desk's colour.\",\n  \"effects\": {\n");
  bool firstJs = true;
  int bad = 0;
  printf("%-11s %-6s %8s %8s %9s %6s %9s %s\n", "effect", "colour", "median", "worst", "worst at", "jumps", "first", "repeats every");
  for (int i = 0; i < fx::COUNT; i++) {
    const fx::Effect& e = fx::EFFECTS[i];
    bool onDesk = false;
    for (int k = 0; k < dmxp::EFFECT_COUNT; k++) onDesk = onDesk || !strcmp(dmxp::EFFECTS[k].id, e.id);
    Result both[2];
    for (int colour = 0; colour < 2; colour++) {
      Result r = run(e, colour);
      both[colour] = r;
      char rep[32];
      if (r.repeat < 0) snprintf(rep, sizeof rep, "not within %.0f s", SECONDS - 12); else snprintf(rep, sizeof rep, "%.2f s", r.repeat);
      printf("%-11s %-6s %8.4f %8.4f %8.1fs %6d %8.1fs %s%s\n", e.id, colour ? "cyan" : "auto", r.median, r.worst, r.worstAt, r.jumps,
             r.firstJump, rep, onDesk ? "" : "  (not on the desk)");
      if (onDesk && r.jumps && !sharpWhy(e.id)) bad++;
    }
    // does the desk's colour change it? compare the auto and cyan pictures over the first 20 s
    double d = 0;
    for (size_t j = 0; j < both[0].at10.size(); j++) d += fabs(both[0].at10[j] - both[1].at10[j]);
    bool usesColour = d / both[0].at10.size() > 0.01;
    if (sharpWhy(e.id)) printf("            sharp by design: %s\n", sharpWhy(e.id));
    if (js && onDesk) {
      fprintf(js, "%s    \"%s\": {\"usesColour\": %s, \"audio\": %s, \"loopSeconds\": ", firstJs ? "" : ",\n", e.id, usesColour ? "true" : "false", e.audio ? "true" : "false");
      if (both[1].repeat < 0) fprintf(js, "null"); else fprintf(js, "%.2f", both[1].repeat);
      fprintf(js, ", \"sharp\": %s}", sharpWhy(e.id) ? "true" : "false");
      firstJs = false;
    }
  }
  if (js) { fprintf(js, "\n  }\n}\n"); fclose(js); }
  printf("%s\n", bad ? "effects on the desk with jumps that are not by design: see above" : "no jumps in any effect on the desk, apart from those sharp by design");
  return check && bad ? 1 : 0;
}
