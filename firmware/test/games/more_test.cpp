// Plays the rounds gen_upandover.mjs, gen_baton.mjs and gen_bonfire.mjs wrote with the firmware's
// rules (src/gamemore.h) and checks every tick against the Sticks! Games program's JavaScript.
//   more_test <upandover|baton|bonfire> <vectors.txt>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/gamemore.h"

using namespace gamecore;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { if (fails < 12) { printf("FAIL: " __VA_ARGS__); printf("\n"); } fails++; } } while (0)

static char line[600];
static long rounds = 0, ticks = 0;

static void upandoverRun(FILE* in) {
  upandover::State st;
  while (fgets(line, sizeof(line), in)) {
    if (line[0] == 'R') {
      unsigned long seed; int mode, practice, sticks, total; double w, c, play, len;
      sscanf(line + 2, "%lu %d %d %lf %lf %d %lf %d %lf", &seed, &mode, &practice, &w, &c, &sticks, &play, &total, &len);
      upandover::create(st, (uint32_t)seed, (puff::Mode)mode, practice, sticks, w, c, play);
      CHECK(st.total == total && st.lenPlay == len, "round %ld: %d legs in %.17g s, want %d in %.17g", rounds + 1, st.total, st.lenPlay, total, len);
      rounds++;
    } else if (line[0] == 'T') {
      int p, a; sscanf(line + 2, "%d %d", &p, &a);
      upandover::input(st, p, a);
    } else if (line[0] == 'C') {
      int tick, phase, lives, nev, s0, s1, turn; double left;
      struct P { int leg, gap, done, good, misses; double pos, gp, legT, finished, pending; } w[2];
      sscanf(line + 2, "%d %d %d %d %d %lf %lf %d %lf %d %d %d %lf %lf %d %lf %lf %d %lf %d %d %d %lf %lf %d %d %d %lf", &tick, &phase, &lives, &nev,
        &w[0].leg, &w[0].pos, &w[0].gp, &w[0].gap, &w[0].legT, &w[0].done, &w[0].good, &w[0].misses, &w[0].finished, &w[0].pending,
        &w[1].leg, &w[1].pos, &w[1].gp, &w[1].gap, &w[1].legT, &w[1].done, &w[1].good, &w[1].misses, &w[1].finished, &w[1].pending, &s0, &s1, &turn, &left);
      upandover::Events ev;
      upandover::step(st, ev);
      ticks++;
      CHECK(st.tick == tick && st.phase == phase && st.lives == lives, "round %ld tick %d: phase %d lives %d, want %d %d", rounds, tick, st.phase, st.lives, phase, lives);
      CHECK(ev.n == nev, "round %ld tick %d: %d events, want %d", rounds, tick, ev.n, nev);
      for (int q = 0; q < 2; q++) {
        const upandover::Pulse& u = st.pulses[q < st.npulses ? q : 0];
        CHECK(u.leg == w[q].leg && u.pos == w[q].pos && u.gp == w[q].gp && u.gap == (w[q].gap != 0) && u.legT == w[q].legT, "round %ld tick %d pulse %d: leg %d pos %.17g gp %.17g legT %.17g, want %d %.17g %.17g %.17g", rounds, tick, q, u.leg, u.pos, u.gp, u.legT, w[q].leg, w[q].pos, w[q].gp, w[q].legT);
        CHECK(u.done == w[q].done && u.good == w[q].good && u.misses == w[q].misses && u.finished == w[q].finished && u.pending == w[q].pending, "round %ld tick %d pulse %d: done %d good %d misses %d finished %.17g pending %.17g, want %d %d %d %.17g %.17g", rounds, tick, q, u.done, u.good, u.misses, u.finished, u.pending, w[q].done, w[q].good, w[q].misses, w[q].finished, w[q].pending);
      }
      CHECK(upandover::scoreOf(st, 0) == s0 && upandover::scoreOf(st, st.nplayers - 1) == s1, "round %ld tick %d: scores %d %d want %d %d", rounds, tick, upandover::scoreOf(st, 0), upandover::scoreOf(st, st.nplayers - 1), s0, s1);
      CHECK(upandover::turnOf(st) == turn, "round %ld tick %d: turn %d want %d", rounds, tick, upandover::turnOf(st), turn);
      CHECK(fabs(upandover::leftOf(st) - left) < 1e-9, "round %ld tick %d: left", rounds, tick);
    } else if (line[0] == 'E') {
      int w, s0, s1; sscanf(line + 2, "%d %d %d", &w, &s0, &s1);
      CHECK(upandover::winner(st) == w && upandover::scoreOf(st, 0) == s0 && upandover::scoreOf(st, st.nplayers - 1) == s1, "round %ld: winner %d (%d, %d), want %d (%d, %d)", rounds, upandover::winner(st), upandover::scoreOf(st, 0), upandover::scoreOf(st, st.nplayers - 1), w, s0, s1);
    }
  }
}

static void batonRun(FILE* in) {
  baton::State st;
  while (fgets(line, sizeof(line), in)) {
    if (line[0] == 'R') {
      unsigned long seed; int mode, practice; double w, c, play, len;
      sscanf(line + 2, "%lu %d %d %lf %lf %lf %lf", &seed, &mode, &practice, &w, &c, &play, &len);
      baton::create(st, (uint32_t)seed, (puff::Mode)mode, practice, w, c, play);
      CHECK(st.lenPlay == len, "round %ld: %.17g s, want %.17g", rounds + 1, st.lenPlay, len);
      rounds++;
    } else if (line[0] == 'T') {
      int p; double y; sscanf(line + 2, "%d %lf", &p, &y);
      baton::input(st, p, y);
    } else if (line[0] == 'C') {
      int tick, phase, nev, on0, t0, on1, t1, team, s0, s1; double y0, y1, m0, m1, left;
      sscanf(line + 2, "%d %d %d %lf %d %d %lf %d %d %d %lf %lf %d %d %lf", &tick, &phase, &nev, &y0, &on0, &t0, &y1, &on1, &t1, &team, &m0, &m1, &s0, &s1, &left);
      baton::Events ev;
      baton::step(st, ev);
      ticks++;
      const baton::Player& a = st.players[0];
      const baton::Player& b = st.players[st.nplayers - 1];
      CHECK(st.tick == tick && st.phase == phase, "round %ld tick %d: phase %d want %d", rounds, tick, st.phase, phase);
      CHECK(ev.n == nev, "round %ld tick %d: %d events, want %d", rounds, tick, ev.n, nev);
      CHECK(a.y == y0 && a.on == (on0 != 0) && a.onTicks == t0, "round %ld tick %d: light %.17g on %d for %d, want %.17g %d %d", rounds, tick, a.y, a.on, a.onTicks, y0, on0, t0);
      CHECK(b.y == y1 && b.on == (on1 != 0) && b.onTicks == t1 && st.team == team, "round %ld tick %d: second light %.17g on %d for %d team %d, want %.17g %d %d %d", rounds, tick, b.y, b.on, b.onTicks, st.team, y1, on1, t1, team);
      CHECK(baton::markOf(st, 0) == m0 && baton::markOf(st, st.nplayers - 1) == m1, "round %ld tick %d: mark %.17g %.17g want %.17g %.17g", rounds, tick, baton::markOf(st, 0), baton::markOf(st, st.nplayers - 1), m0, m1);
      CHECK(baton::scoreOf(st, 0) == s0 && baton::scoreOf(st, st.nplayers - 1) == s1, "round %ld tick %d: scores %d %d want %d %d", rounds, tick, baton::scoreOf(st, 0), baton::scoreOf(st, st.nplayers - 1), s0, s1);
      CHECK(fabs(baton::leftOf(st) - left) < 1e-9, "round %ld tick %d: left", rounds, tick);
    } else if (line[0] == 'E') {
      int w, s0, s1; sscanf(line + 2, "%d %d %d", &w, &s0, &s1);
      CHECK(baton::winner(st) == w && baton::scoreOf(st, 0) == s0 && baton::scoreOf(st, st.nplayers - 1) == s1, "round %ld: winner %d want %d", rounds, baton::winner(st), w);
    }
  }
}

static void bonfireRun(FILE* in) {
  bonfire::State st;
  while (fgets(line, sizeof(line), in)) {
    if (line[0] == 'R') {
      unsigned long seed; int mode, practice, players, n; double w, c, play;
      sscanf(line + 2, "%lu %d %d %lf %lf %d %lf %d", &seed, &mode, &practice, &w, &c, &players, &play, &n);
      bonfire::create(st, (uint32_t)seed, (bonfire::Mode)mode, practice, players, w, c, play);
      CHECK(st.nplayers == n, "round %ld: %d players, want %d", rounds + 1, st.nplayers, n);
      rounds++;
    } else if (line[0] == 'T') {
      int p, a; sscanf(line + 2, "%d %d", &p, &a);
      bonfire::input(st, p, a);
    } else if (line[0] == 'C') {
      int tick, phase, nev, bn, sp, rain, hits, offs, noffs, s0, s1; double bp, h0, a0, h1, a1, left;
      sscanf(line + 2, "%d %d %d %d %lf %lf %lf %d %d %lf %lf %d %d %d %d %d %lf", &tick, &phase, &nev, &bn, &bp, &h0, &a0, &sp, &rain, &h1, &a1, &hits, &offs, &noffs, &s0, &s1, &left);
      bonfire::Events ev;
      bonfire::step(st, ev);
      ticks++;
      const bonfire::Fire& a = st.fires[0];
      const bonfire::Fire& b = st.fires[st.nfires - 1];
      int H = 0, O = 0;
      for (int p = 0; p < st.nplayers; p++) { H += st.players[p].hits; O += st.players[p].offs; }
      CHECK(st.tick == tick && st.phase == phase, "round %ld tick %d: phase %d want %d", rounds, tick, st.phase, phase);
      CHECK(ev.n == nev, "round %ld tick %d: %d events, want %d", rounds, tick, ev.n, nev);
      CHECK(st.beat.n == bn && st.beat.phase == bp, "round %ld tick %d: beat %d %.17g want %d %.17g", rounds, tick, st.beat.n, st.beat.phase, bn, bp);
      CHECK(a.h == h0 && a.acc == a0 && a.nsparks == sp && a.rain == (rain != 0), "round %ld tick %d: fire %.17g acc %.17g sparks %d rain %d, want %.17g %.17g %d %d", rounds, tick, a.h, a.acc, a.nsparks, a.rain, h0, a0, sp, rain);
      CHECK(b.h == h1 && b.acc == a1, "round %ld tick %d: second fire %.17g want %.17g", rounds, tick, b.h, h1);
      CHECK(H == hits && O == offs && st.noffs == noffs, "round %ld tick %d: hits %d offs %d shown %d, want %d %d %d", rounds, tick, H, O, st.noffs, hits, offs, noffs);
      CHECK(bonfire::scoreOf(st, 0) == s0 && bonfire::scoreOf(st, st.nplayers - 1) == s1, "round %ld tick %d: scores %d %d want %d %d", rounds, tick, bonfire::scoreOf(st, 0), bonfire::scoreOf(st, st.nplayers - 1), s0, s1);
      CHECK(fabs(bonfire::leftOf(st) - left) < 1e-9, "round %ld tick %d: left", rounds, tick);
    } else if (line[0] == 'E') {
      int w, s0, s1; sscanf(line + 2, "%d %d %d", &w, &s0, &s1);
      CHECK(bonfire::winSide(st) == w && bonfire::scoreOf(st, 0) == s0 && bonfire::scoreOf(st, st.nplayers - 1) == s1, "round %ld: side %d want %d", rounds, bonfire::winSide(st), w);
    }
  }
}

int main(int argc, char** argv) {
  if (argc < 3) { printf("more_test <game> <vectors>\n"); return 2; }
  FILE* in = fopen(argv[2], "r");
  if (!in) { printf("no vectors\n"); return 2; }
  const char* name = "";
  if (!strcmp(argv[1], "upandover")) { upandoverRun(in); name = "Up and Over"; }
  else if (!strcmp(argv[1], "baton")) { batonRun(in); name = "Baton"; }
  else if (!strcmp(argv[1], "bonfire")) { bonfireRun(in); name = "Bonfire"; }
  fclose(in);
  printf("%s: %ld rounds, %ld ticks against the JavaScript\n", name, rounds, ticks);
  if (fails) { printf("%d checks failed\n", fails); return 1; }
  printf("ok\n");
  return 0;
}
