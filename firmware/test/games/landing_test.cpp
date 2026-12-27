// Plays the rounds gen_landing.mjs wrote with the firmware's Stick the Landing and checks every
// tick against the Sticks! Games program's JavaScript. Then a lane through its packet and its picture.
#include <stdio.h>
#include <stdlib.h>
#include <initializer_list>

#include "../../src/gamecore.h"

using namespace gamecore;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { if (fails < 12) { printf("FAIL: " __VA_ARGS__); printf("\n"); } fails++; } } while (0)

int main(int argc, char** argv) {
  FILE* in = fopen(argc > 1 ? argv[1] : "vectors.txt", "r");
  if (!in) { printf("no vectors\n"); return 2; }
  landing::State st;
  char line[400];
  long rounds = 0, ticks = 0, lanes = 0;
  static float buf[1008 * 3];
  static uint8_t bytes[1008 * 3];
  const float lime[3] = {0.24f, 1.0f, 0.01f};
  while (fgets(line, sizeof(line), in)) {
    if (line[0] == 'R') {
      unsigned long seed; int mode, practice, n; double w, c, play;
      sscanf(line + 2, "%lu %d %d %lf %lf %d %lf", &seed, &mode, &practice, &w, &c, &n, &play);
      landing::create(st, (uint32_t)seed, (puff::Mode)mode, practice, w, c);
      CHECK(st.lenPlay == play, "round length %.17g want %.17g", st.lenPlay, play);
      rounds++;
    } else if (line[0] == 'T') {
      int p, a; sscanf(line + 2, "%d %d", &p, &a);
      landing::input(st, p, a);
    } else if (line[0] == 'C') {
      int tick, phase, stage, drop, s0, sc0, t0, w0, s1, t1, nev; double ring, y0, y1, left;
      sscanf(line + 2, "%d %d %d %d %lf %d %lf %d %d %d %d %lf %d %d %lf", &tick, &phase, &stage, &drop, &ring, &s0, &y0, &sc0, &t0, &w0, &s1, &y1, &t1, &nev, &left);
      landing::Events ev;
      landing::step(st, ev);
      ticks++;
      const landing::Player& a = st.players[0];
      const landing::Player& b = st.nplayers > 1 ? st.players[1] : st.players[0];
      CHECK(st.tick == tick && st.phase == phase && st.stage == stage && st.drop == drop, "round %ld tick %d: phase %d stage %d drop %d, want %d %d %d", rounds, tick, st.phase, st.stage, st.drop, phase, stage, drop);
      CHECK(landing::ringAt(st, st.tick) == ring, "round %ld tick %d: ring %.17g want %.17g", rounds, tick, landing::ringAt(st, st.tick), ring);
      CHECK(a.state == s0 && a.y == y0 && a.score == sc0 && a.total == t0 && a.won == w0, "round %ld tick %d: light state %d y %.17g score %d total %d, want %d %.17g %d %d", rounds, tick, a.state, a.y, a.score, a.total, s0, y0, sc0, t0);
      CHECK(b.state == s1 && b.y == y1 && b.total == t1, "round %ld tick %d: second light", rounds, tick);
      CHECK(ev.n == nev, "round %ld tick %d: %d events, want %d", rounds, tick, ev.n, nev);
      CHECK(fabs(landing::leftOf(st) - left) < 1e-9, "round %ld tick %d: left %.12g want %.12g", rounds, tick, landing::leftOf(st), left);
      if (tick % 7 == 0) {
        for (int n : {396, 1008}) {
          Lane l, m; uint8_t pkt[LANE_BYTES]; uint16_t seq;
          landingLane(st, tick % 2 && st.nplayers > 1 ? 1 : 0, lime, &l);
          encode(l, (uint16_t)tick, pkt);
          CHECK(decode(pkt, LANE_BYTES, &m, &seq) && m.kind == LANE_LAND && m.npuffs == l.npuffs && fabsf(m.y - l.y) < 1e-4f && m.marks[0] == l.marks[0], "lane changed in its packet");
          Canvas s = {buf, n, budgetBytes(n, n > 600 ? 3000 : 2600), 50};
          clear(s); draw(m, s); finish(s, bytes);
          long sum = 0, lit = 0;
          for (int k = 0; k < n * 3; k++) { sum += bytes[k]; lit += bytes[k] > 0; }
          CHECK(sum <= s.budget + 1, "frame over budget");
          CHECK(lit > 0, "round %ld tick %d: a lane drew nothing", rounds, tick);
          lanes++;
        }
      }
    } else if (line[0] == 'E') {
      int w; sscanf(line + 2, "%d", &w);
      CHECK(landing::winner(st) == w, "round %ld: winner %d want %d", rounds, landing::winner(st), w);
    }
  }
  fclose(in);
  printf("Stick the Landing: %ld rounds, %ld ticks against the JavaScript, %ld lanes drawn\n", rounds, ticks, lanes);
  if (fails) { printf("%d checks failed\n", fails); return 1; }
  printf("ok\n");
  return 0;
}
