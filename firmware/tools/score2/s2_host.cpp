// Runs src/score2.h on a computer: the stick's drawing code, for sticks 1 to N of N.
//
//   s2_host frames <song.s2b> <out.frames> [--sticks 4] [--px 400] [--rows 100] [--step 20] [--from ms] [--to ms]
//       every frame, in the "s2 frames" layout tools/score2/compare.py and ref_render.mjs use
//   s2_host bench <song.s2b> [--sticks 4] [--px 400]
//       time per stick frame on this computer, and the busiest moments of the song
//
//   s2_host leds <song.s2b> <out.raw> --line PWPWP [--fps 30] [--from ms] [--to ms]
//       a line of sticks of two builds (P: 597 LEDs, W: 400), each told its own body
//       (score2::bodyOf): every LED of every frame as three 16-bit values of light, stick after
//       stick. --line also works with bench.
//
// Built by tools/score2/run.sh. Simulated pictures, not measurements of sticks.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

struct Counts { unsigned long puts, sparks, haze, layers; };
static Counts counts;
#define S2_COUNT(what) (++counts.what)
#include "../../src/score2.h"

static int opt(int argc, char** argv, const char* name, int def) {
  for (int i = 0; i + 1 < argc; i++) if (!strcmp(argv[i], name)) return atoi(argv[i + 1]);
  return def;
}

int main(int argc, char** argv) {
  if (argc < 3) { fprintf(stderr, "see the top of s2_host.cpp\n"); return 2; }
  const std::string mode = argv[1];
  FILE* in = fopen(argv[2], "rb");
  if (!in) { fprintf(stderr, "cannot read %s\n", argv[2]); return 1; }
  std::vector<uint8_t> blob;
  uint8_t buf[65536];
  size_t got;
  while ((got = fread(buf, 1, sizeof(buf), in)) > 0) blob.insert(blob.end(), buf, buf + got);
  fclose(in);
  // on a stick the pack sits in flash at an address that is a multiple of 4; so here
  std::vector<uint32_t> aligned((blob.size() + 3) / 4);
  memcpy(aligned.data(), blob.data(), blob.size());
  score2::Pack P;
  P.p = (const uint8_t*)aligned.data();
  if (!P.ok() || P.h(score2::H_SIZE) != blob.size()) { fprintf(stderr, "%s is not a score2 pack\n", argv[2]); return 1; }
  if (!score2::check(P.p, (uint32_t)blob.size())) { fprintf(stderr, "%s does not pass score2::check\n", argv[2]); return 1; }
  std::string line;
  for (int i = 0; i + 1 < argc; i++) if (!strcmp(argv[i], "--line")) line = argv[i + 1];
  const int S = line.empty() ? opt(argc, argv, "--sticks", 4) : (int)line.size(), PX = line.empty() ? opt(argc, argv, "--px", 400) : 597;
  auto ledsOf = [&](int s) { return line.empty() ? PX : (line[s - 1] == 'W' ? 400 : 597); };
  const int32_t dur = (int32_t)P.h(score2::H_DURATION);
  std::vector<int32_t> acc(PX * 3);
  std::vector<uint16_t> led(PX * 3);
  std::vector<uint16_t> field(PX);
  score2::Work w;
  w.acc = acc.data();
  w.field = field.data();
  auto draw = [&](int s, int32_t t) {
    if (!line.empty()) score2::bodyOf(ledsOf(s), w);
    return score2::render(P, s, S, ledsOf(s), t, w, led.data());
  };
  if (mode == "leds") {
    if (argc < 4 || line.empty()) return 2;
    const int fps = opt(argc, argv, "--fps", 30);
    const int32_t T0 = opt(argc, argv, "--from", 0), T1 = opt(argc, argv, "--to", dur);
    FILE* out = fopen(argv[3], "wb");
    if (!out) { fprintf(stderr, "cannot write %s\n", argv[3]); return 1; }
    int frames = 0;
    for (int64_t k = 0; T0 + k * 1000 / fps < T1; k++, frames++)
      for (int s = 1; s <= S; s++) { draw(s, (int32_t)(T0 + k * 1000 / fps)); fwrite(led.data(), 2, (size_t)ledsOf(s) * 3, out); }
    fclose(out);
    printf("%d frames -> %s\n", frames, argv[3]);
    return 0;
  }

  if (mode == "bench") {
    double worst = 0, sum = 0;
    int32_t worstAt = 0, n = 0;
    for (int32_t t = 0; t < dur; t += 20) {
      auto a = std::chrono::steady_clock::now();
      for (int rep = 0; rep < 4; rep++) for (int s = 1; s <= S; s++) draw(s, t);
      const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - a).count() / (4.0 * S);
      sum += us; n++;
      if (us > worst) { worst = us; worstAt = t; }
    }
    printf("%d px, %d sticks: mean %.1f us a stick frame, worst %.1f us at %.2f s (this computer)\n", PX, S, sum / n, worst, worstAt / 1000.0);
    // the work itself, which does not depend on the computer: per stick frame, how many layers
    // were looked at, pixels written by a layer, pixels tested for a sparkle, haze points worked out
    Counts top = {0, 0, 0, 0}, all = {0, 0, 0, 0};
    unsigned long topCost = 0;
    int32_t topAt = 0;
    for (int32_t t = 0; t < dur; t += 20) for (int s = 1; s <= S; s++) {
      counts = {0, 0, 0, 0};
      draw(s, t);
      all.puts += counts.puts; all.sparks += counts.sparks; all.haze += counts.haze; all.layers += counts.layers;
      const unsigned long cost = counts.puts + 2 * counts.sparks + 12 * counts.haze + 8 * counts.layers;
      if (cost > topCost) { topCost = cost; top = counts; topAt = t; }
    }
    const double f = (double)n * S;
    printf("work a stick frame: mean %.0f layers, %.0f pixel writes, %.0f sparkle tests, %.0f haze points; busiest (%.2f s) %lu layers, %lu pixel writes, %lu sparkle tests, %lu haze points\n",
           all.layers / f, all.puts / f, all.sparks / f, all.haze / f, topAt / 1000.0, top.layers, top.puts, top.sparks, top.haze);
    return 0;
  }

  if (argc < 4) return 2;
  const int ROWS = opt(argc, argv, "--rows", 100), STEP = opt(argc, argv, "--step", 20);
  const int32_t T0 = opt(argc, argv, "--from", 0), T1 = opt(argc, argv, "--to", dur);
  const int frames = (T1 - T0) / STEP;
  FILE* out = fopen(argv[3], "wb");
  if (!out) { fprintf(stderr, "cannot write %s\n", argv[3]); return 1; }
  fprintf(out, "{\"frames\": %d, \"sticks\": %d, \"rows\": %d, \"stepMs\": %d, \"fromMs\": %d, \"px\": %d, \"title\": \"stick prototype (score2.h)\", \"source\": \"score2\"}\n", frames, S, ROWS, STEP, T0, PX);
  std::vector<uint16_t> row(S * ROWS * 3);
  for (int k = 0; k < frames; k++) {
    for (int s = 0; s < S; s++) {
      score2::render(P, s + 1, S, PX, T0 + k * STEP, w, led.data());
      for (int r = 0; r < ROWS; r++) {
        const int j0 = r * PX / ROWS, j1 = (r + 1) * PX / ROWS;
        uint32_t sum[3] = {0, 0, 0};
        for (int j = j0; j < j1; j++) for (int c = 0; c < 3; c++) sum[c] += led[j * 3 + c];
        for (int c = 0; c < 3; c++) row[(s * ROWS + r) * 3 + c] = (uint16_t)((sum[c] + (j1 - j0) / 2) / (j1 - j0));
      }
    }
    fwrite(row.data(), 2, row.size(), out);
  }
  fclose(out);
  printf("%d frames -> %s\n", frames, argv[3]);
  return 0;
}
