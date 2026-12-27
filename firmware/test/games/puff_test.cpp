// Plays the rounds in vectors.txt (gen_vectors.mjs) with the firmware's Puff and checks every tick
// against what the Sticks! Games program's JavaScript did. Then checks that a lane survives its
// packet and that drawing it stays inside a stick's power budget.
#include <stdio.h>
#include <stdlib.h>
#include <vector>

#include "../../src/gamecore.h"

using namespace gamecore;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { if (fails < 12) { printf("FAIL: " __VA_ARGS__); printf("\n"); } fails++; } } while (0)

int main(int argc, char** argv) {
  FILE* in = fopen(argc > 1 ? argv[1] : "vectors.txt", "r");
  if (!in) { printf("no vectors\n"); return 2; }
  puff::State st;
  char line[400];
  long rounds = 0, ticks = 0;
  struct Tap { int tick, player, age; };
  std::vector<Tap> taps;
  // taps are written before the tick they belong to, so read ahead a line at a time
  while (fgets(line, sizeof(line), in)) {
    if (line[0] == 'R') {
      unsigned long seed; int mode, practice; double w, c, p; int n;
      sscanf(line + 2, "%lu %d %d %lf %lf %lf %d", &seed, &mode, &practice, &w, &c, &p, &n);
      puff::create(st, (uint32_t)seed, (puff::Mode)mode, practice, w, c, p);
      rounds++;
    } else if (line[0] == 'T') {
      int t, p, a; sscanf(line + 2, "%d %d %d", &t, &p, &a);
      puff::input(st, p, a);
    } else if (line[0] == 'C') {
      int tick, phase, a0, s0, m0, a1, s1, np, nr, turn, nev; double wc, y0, v0, y1;
      sscanf(line + 2, "%d %d %lf %d %lf %lf %d %d %d %lf %d %d %d %d %d", &tick, &phase, &wc, &a0, &y0, &v0, &s0, &m0, &a1, &y1, &s1, &np, &nr, &turn, &nev);
      puff::Events ev;
      puff::step(st, ev);
      ticks++;
      const puff::Ember& e0 = st.embers[0];
      const puff::Ember& e1 = st.nembers > 1 ? st.embers[1] : st.embers[0];
      int rings = e0.nrings + (st.nembers > 1 ? st.embers[1].nrings : e0.nrings);
      CHECK(st.tick == tick && st.phase == phase, "round %ld tick %d: tick %d phase %d (want %d)", rounds, tick, st.tick, st.phase, phase);
      CHECK(st.wC == wc, "round %ld tick %d: window %.17g want %.17g", rounds, tick, st.wC, wc);
      CHECK(e0.alive == (bool)a0 && e0.y == y0 && e0.v == v0, "round %ld tick %d: ember y %.17g v %.17g want %.17g %.17g", rounds, tick, e0.y, e0.v, y0, v0);
      CHECK(e0.score == s0 && e0.mult == m0, "round %ld tick %d: score %d x%d want %d x%d", rounds, tick, e0.score, e0.mult, s0, m0);
      CHECK(e1.alive == (bool)a1 && e1.y == y1 && e1.score == s1, "round %ld tick %d: second ember", rounds, tick);
      CHECK(st.players[0].n == np && rings == nr && st.turn == turn && ev.n == nev, "round %ld tick %d: puffs %d rings %d turn %d events %d, want %d %d %d %d", rounds, tick, st.players[0].n, rings, st.turn, ev.n, np, nr, turn, nev);
    } else if (line[0] == 'E') {
      int w, scale; sscanf(line + 2, "%d %d", &w, &scale);
      CHECK(puff::winner(st) == w, "round %ld: winner %d want %d", rounds, puff::winner(st), w);
      CHECK(puff::meterScale(st.embers[0].score) == scale, "round %ld: meter scale", rounds);
    }
  }
  fclose(in);
  printf("%ld rounds, %ld ticks against the JavaScript\n", rounds, ticks);

  // a lane through its packet, and its picture inside the budget
  const float pink[3] = {1.0f, 0.03f, 0.27f}, cyan[3] = {0.0f, 0.6f, 0.7f};
  puff::create(st, 99, puff::VERSUS, false, 0, 1, 30);
  static float buf[1008 * 3];
  static uint8_t bytes[1008 * 3];
  long frames = 0;
  for (int t = 0; t < 3200; t++) {
    if (t % 37 == 0) puff::input(st, 0, 0);
    if (t % 53 == 0) puff::input(st, 1, 3);
    puff::Events ev; puff::step(st, ev);
    if (t % 2) continue;
    for (int n : {396, 1008}) {
      Lane a, b; uint8_t pkt[LANE_BYTES]; uint16_t seq = 0;
      puffLane(st, t % 4 ? 0 : 1, pink, pink, cyan, n == 396, 450, &a);
      if (t % 6 == 0) meterLane(st, 0, pink, 450, &a);
      if (t % 10 == 0) fillLane(cyan, 0.7f, 0.6f, true, true, 0.9f, &a);
      encode(a, (uint16_t)t, pkt);
      CHECK(decode(pkt, LANE_BYTES, &b, &seq) && seq == (uint16_t)t, "lane does not decode");
      CHECK(b.kind == a.kind && b.alive == a.alive && b.npuffs == a.npuffs && fabsf(b.y - a.y) < 1e-4f && fabsf(b.wc - a.wc) < 1e-4f && fabsf(b.h - a.h) < 1e-4f, "lane changed in its packet");
      Canvas s = {buf, n, budgetBytes(n, n > 600 ? 3000 : 2600), 50};
      clear(s); draw(b, s); finish(s, bytes);
      long sum = 0, lit = 0;
      for (int k = 0; k < n * 3; k++) { sum += bytes[k]; lit += bytes[k] > 0; }
      CHECK(sum <= s.budget + 1, "frame over budget: %ld > %.0f", sum, s.budget);
      if (a.kind == LANE_PUFF && a.phase == puff::PLAY) CHECK(lit > 0, "a lane in play drew nothing");
      frames++;
    }
  }
  CHECK(!decode((const uint8_t*)"SKF1................................................", LANE_BYTES, new Lane, new uint16_t), "a frame packet was taken for a lane");
  printf("%ld lanes sent, drawn and kept inside the budget\n", frames);
  if (fails) { printf("%d checks failed\n", fails); return 1; }
  printf("ok\n");
  return 0;
}
