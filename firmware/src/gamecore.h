// Games that run on the sticks themselves, with no computer (AIL-325).
//
// This file is the part with no hardware in it: the rules of Puff, what one stick is told to draw
// (a "lane", small enough for one short packet), and the drawing. The rules are the ones the
// Sticks! Games program has (games/shared/games/puff.js) and give the same round from the same
// seed and taps; test/games checks that against the JavaScript, tick by tick.
//
// One stick, the host, runs the round (src/gamehost.h). Fifty times a second it sends every stick
// of the group its lane; each stick draws its own picture from it (draw()). A stick that hears no
// lane for LANE_END_MS goes back to its scene.
#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace gamecore {

const int HZ = 100;
const double DT = 1.0 / HZ;
const uint16_t PORT = 4879;            // UDP: lanes from the host stick
const uint32_t LANE_END_MS = 600;
const int TURN_PX = 5;                 // the smallest thing drawn: one turn of the wound strip

// ---------- small maths, as games/shared/core.js ----------

inline double rnd(uint32_t& s) {
  s += 0x6d2b79f5u;
  uint32_t t = s;
  t = (t ^ (t >> 15)) * (t | 1u);
  t ^= t + (t ^ (t >> 7)) * (t | 61u);
  return (double)(t ^ (t >> 14)) / 4294967296.0;
}
inline double sinTurn(double turns) {
  double u = turns - floor(turns), sign = 1;
  if (u >= 0.5) { u -= 0.5; sign = -1; }
  if (u > 0.25) u = 0.5 - u;
  double x = u * 6.283185307179586, x2 = x * x;
  return sign * x * (1 - x2 / 6 * (1 - x2 / 20 * (1 - x2 / 42 * (1 - x2 / 72))));
}
inline double clampd(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }

// ---------- Puff: the rules ----------

namespace puff {

const double GRAVITY = 1.8, KICK = 0.8, PUFF_TIME = 0.45, MAX_AGE = 0.15, WINDOW = 0.2, EMBER = 0.036;
const double SPAWN_Y = 0.16, SPAWN_V = 0.9, RESPAWN = 1.5, TOP_BOUNCE = 1.3, RING_FALL = 1.4, KNOCK = 0.9;
const int MAX_PUFFS = 3, MAX_RINGS = 4, DOUBLE_S = 5, TRIPLE_S = 10;

enum Mode : uint8_t { SOLO, VERSUS, COOP };
enum Phase : uint8_t { PRACTICE, WARMUP, COUNTDOWN, PLAY, DONE };
enum EventType : uint8_t { EV_COUNT, EV_GO, EV_END, EV_TOP, EV_OUT, EV_SPAWN, EV_KNOCK, EV_PASS, EV_KICK, EV_WASTED, EV_MULT, EV_RING };

struct Event { EventType type; int8_t who; int n; double y; };   // who: the ember or the player; n: a count
struct Events {
  Event list[16];
  int n = 0;
  void say(EventType type, int who = 0, int num = 0, double y = 0) { if (n < 16) list[n++] = {type, (int8_t)who, num, y}; }
};

struct Puff { double y; bool passed; };
struct Ember {
  double y = 0, v = 0;
  bool alive = false, inside = false;
  int respawnAt = -1, streak = 0, mult = 1, acc = 0, score = 0, floors = 0, kickTick = -1000, outTick = -1000;
  double rings[MAX_RINGS];
  int nrings = 0;
};
struct Player { Puff puffs[MAX_PUFFS]; int n = 0, taps = 0, wasted = 0; };

struct State {
  uint32_t seed = 0, rng = 0;
  Mode mode = SOLO;
  Phase phase = WARMUP;
  int tick = 0, phaseTick = 0;
  double lenWarmup = 8, lenCountdown = 3, lenPlay = 60;
  double wTurns = 0, wA = 0, wB = 0, wC = 0.4;
  Player players[2];
  Ember embers[2];
  int nplayers = 1, nembers = 1, turn = 0;
};

inline Ember& emberOf(State& st, int player) { return st.embers[st.mode == VERSUS ? player : 0]; }
inline const Ember& emberOf(const State& st, int player) { return st.embers[st.mode == VERSUS ? player : 0]; }

inline void spawn(State& st, Ember& e) {
  e.alive = true; e.y = SPAWN_Y; e.v = SPAWN_V; e.respawnAt = -1;
  for (int p = 0; p < st.nplayers; p++) {
    if (&emberOf(st, p) != &e) continue;
    Player& pl = st.players[p];
    for (int k = 0; k < pl.n; k++) if (pl.puffs[k].y > e.y) pl.puffs[k].passed = true;
  }
}

inline void moveWindow(State& st) {
  double p = st.phase == PLAY ? st.phaseTick / (st.lenPlay * HZ) : 0;
  st.wTurns += DT * (0.055 + 0.145 * p);
  double wave = 0.65 * sinTurn(st.wTurns + st.wA) + 0.35 * sinTurn(st.wTurns * 2.3 + st.wB);
  st.wC = clampd(0.38 + 0.2 * p + (0.12 + 0.16 * p) * wave, WINDOW / 2 + 0.06, 1 - WINDOW / 2 - 0.04);
}

// A new round. `practice`: taps work, nothing is scored, it never ends (the tutorial).
// `warmup`, `countdown`, `play` in seconds; a negative one keeps the game's own.
inline void create(State& st, uint32_t seed, Mode mode, bool practice, double warmup = -1, double countdown = -1, double play = -1) {
  st = State();
  st.seed = st.rng = seed;
  st.mode = mode;
  st.phase = practice ? PRACTICE : WARMUP;
  if (warmup >= 0) st.lenWarmup = warmup;
  if (countdown >= 0) st.lenCountdown = countdown;
  if (play >= 0) st.lenPlay = play;
  st.wA = rnd(st.rng); st.wB = rnd(st.rng);
  st.nplayers = mode == SOLO ? 1 : 2;
  st.nembers = mode == VERSUS ? 2 : 1;
  for (int i = 0; i < st.nembers; i++) spawn(st, st.embers[i]);
  moveWindow(st);
}

// A tap. `ageTicks`: how long ago it was made; the puff starts that far up. False: the tap is not used.
inline bool input(State& st, int player, int ageTicks = 0) {
  if (player < 0 || player >= st.nplayers) return false;
  if (st.phase != WARMUP && st.phase != PRACTICE && st.phase != PLAY) return false;
  Player& pl = st.players[player];
  if (pl.n >= MAX_PUFFS) return false;
  int maxAge = (int)lround(MAX_AGE * HZ);
  if (ageTicks < 0) ageTicks = 0;
  if (ageTicks > maxAge) ageTicks = maxAge;
  pl.puffs[pl.n++] = {(ageTicks * DT) / PUFF_TIME, false};
  pl.taps++;
  return true;
}

inline void dropPuff(Player& pl, int k) { for (int j = k; j + 1 < pl.n; j++) pl.puffs[j] = pl.puffs[j + 1]; pl.n--; }
inline void dropRing(Ember& e, int k) { for (int j = k; j + 1 < e.nrings; j++) e.rings[j] = e.rings[j + 1]; e.nrings--; }

// One tick of 1/100 s. What happened is added to `ev`.
inline void step(State& st, Events& ev) {
  if (st.phase == DONE) return;
  st.tick++; st.phaseTick++;

  if (st.phase == WARMUP && st.phaseTick >= st.lenWarmup * HZ) {
    st.phase = COUNTDOWN; st.phaseTick = 0;
    for (int p = 0; p < st.nplayers; p++) st.players[p].n = 0;
    for (int i = 0; i < st.nembers; i++) { st.embers[i].alive = false; st.embers[i].nrings = 0; st.embers[i].outTick = -1000; }
    ev.say(EV_COUNT, 0, (int)st.lenCountdown);
    return;
  }
  if (st.phase == COUNTDOWN) {
    if (st.phaseTick >= st.lenCountdown * HZ) {
      st.phase = PLAY; st.phaseTick = 0;
      for (int i = 0; i < st.nembers; i++) spawn(st, st.embers[i]);
      ev.say(EV_GO);
    } else if (st.phaseTick % HZ == 0) ev.say(EV_COUNT, 0, (int)(st.lenCountdown - st.phaseTick / HZ));
    return;
  }
  if (st.phase == PLAY && st.phaseTick > st.lenPlay * HZ) { st.phase = DONE; ev.say(EV_END); return; }

  moveWindow(st);
  bool scoring = st.phase == PLAY;

  for (int i = 0; i < st.nembers; i++) {
    Ember& e = st.embers[i];
    if (e.alive) {
      e.v -= GRAVITY * DT;
      e.y += e.v * DT;
      double top = 1 - EMBER / 2;
      if (e.y >= top) { e.y = top; e.v = -TOP_BOUNCE; ev.say(EV_TOP, i); }
      if (e.y <= 0) {
        e.alive = false; e.y = 0; e.v = 0; e.inside = false; e.streak = 0; e.mult = 1; e.floors++;
        e.outTick = st.tick; e.respawnAt = st.tick + (int)lround(RESPAWN * HZ);
        ev.say(EV_OUT, i);
      }
    } else if (e.respawnAt >= 0 && st.tick >= e.respawnAt) {
      spawn(st, e);
      ev.say(EV_SPAWN, i);
    }
    for (int k = e.nrings - 1; k >= 0; k--) {
      e.rings[k] -= RING_FALL * DT;
      if (e.alive && e.rings[k] <= e.y) { e.v = (e.v < 0 ? e.v : 0) - KNOCK; dropRing(e, k); ev.say(EV_KNOCK, i); }
      else if (e.rings[k] <= 0) dropRing(e, k);
    }
  }

  for (int p = 0; p < st.nplayers; p++) {
    Player& pl = st.players[p];
    Ember& e = emberOf(st, p);
    for (int k = pl.n - 1; k >= 0; k--) {
      Puff& f = pl.puffs[k];
      f.y += DT / PUFF_TIME;
      if (!f.passed && e.alive && f.y >= e.y) {
        if (st.mode == COOP && st.turn != p) { f.passed = true; ev.say(EV_PASS, p); }
        else {
          e.v = KICK; e.kickTick = st.tick;
          dropPuff(pl, k);
          if (st.mode == COOP) st.turn = 1 - p;
          ev.say(EV_KICK, p, 0, e.y);
          continue;
        }
      }
      if (f.y > 1.04) { dropPuff(pl, k); pl.wasted++; ev.say(EV_WASTED, p); }
    }
  }

  for (int i = 0; i < st.nembers; i++) {
    Ember& e = st.embers[i];
    e.inside = e.alive && fabs(e.y - st.wC) <= WINDOW / 2;
    if (!scoring || !e.inside) continue;
    e.streak++;
    int mult = st.mode == COOP ? 1 : e.streak >= TRIPLE_S * HZ ? 3 : e.streak >= DOUBLE_S * HZ ? 2 : 1;
    if (mult > e.mult) {
      ev.say(EV_MULT, i, mult);
      if (mult == 3 && st.mode == VERSUS) {
        Ember& o = st.embers[1 - i];
        if (o.nrings < MAX_RINGS) o.rings[o.nrings++] = 1;
        ev.say(EV_RING, i);
      }
    }
    e.mult = mult;
    e.acc += mult;
    e.score = e.acc / 10;
  }
}

inline int scoreOf(const State& st, int player) { return emberOf(st, player).score; }
// The player who won, or -1 for a tie or a team.
inline int winner(const State& st) {
  if (st.mode == COOP) return -1;
  if (st.mode == SOLO) return 0;
  int a = st.embers[0].score, b = st.embers[1].score;
  return a > b ? 0 : b > a ? 1 : -1;
}
inline int meterScale(int record) { int v = (int)ceil((record * 1.25) / 100.0) * 100; return v > 600 ? v : 600; }
// Seconds of the phase left, and the phase's whole length.
inline double lengthOf(const State& st) { return st.phase == WARMUP ? st.lenWarmup : st.phase == COUNTDOWN ? st.lenCountdown : st.phase == PLAY ? st.lenPlay : 0; }
inline double leftOf(const State& st) { double l = lengthOf(st) - st.phaseTick / (double)HZ; return l > 0 ? l : 0; }

}  // namespace puff

// ---------- Stick the Landing: the rules ----------
//
// As games/shared/games/landing.js: five drops, each faster; one tap stops the light where it was
// when the finger touched the glass; past the ring it breaks and scores nothing.

namespace landing {

const double TOP = 0.96, SIZE = 0.03, WAIT = 1.3, SHOW = 1.7, ZONE = 0.3, HAND = 0.06, MAX_AGE = 0.15, DARK_FROM = 0.7;
const int DROPS = 5;
struct Drop { double fall, ring, sway, rate; bool dark; };
const Drop DROP[DROPS] = {
  {2.6, 0.24, 0, 0, false},
  {2.1, 0.3, 0, 0, false},
  {1.9, 0.3, 0.08, 0.35, false},
  {1.9, 0.26, 0, 0, true},
  {1.45, 0.32, 0.1, 0.5, false},
};

using Mode = puff::Mode;         // solo, versus, coop
using Phase = puff::Phase;       // practice, warmup, countdown, play, done
enum Stage : uint8_t { WAIT_STAGE, FALL_STAGE, SHOW_STAGE };
enum Light : uint8_t { HANG, FALL, STOPPED, BROKEN };
enum EventType : uint8_t { EV_COUNT, EV_GO, EV_END, EV_DROP, EV_STOP, EV_BREAK, EV_STEP, EV_TOOK, EV_LANDED };
struct Event { EventType type; int8_t who; int n; double y; bool flag; };   // n: a count or a score; flag: dark, or together
struct Events {
  Event list[16];
  int n = 0;
  void say(EventType type, int who = 0, int num = 0, double y = 0, bool flag = false) { if (n < 16) list[n++] = {type, (int8_t)who, num, y, flag}; }
};

struct Player {
  Light state = HANG;
  double y = TOP, d = 0;
  int at = -1000, cross = -1, last = -1, score = 0, total = 0, won = 0, taps = 0;
  bool said = false;
  int drops[DROPS] = {0, 0, 0, 0, 0}, ndrops = 0;
};

struct State {
  uint32_t seed = 0, rng = 0;
  Mode mode = puff::SOLO;
  Phase phase = puff::WARMUP;
  int tick = 0, phaseTick = 0;
  double lenWarmup = 8, lenCountdown = 3, lenPlay = 0;
  int drop = 0, stageTick = 0, fallAt = 0;
  Stage stage = WAIT_STAGE;
  double sway[DROPS] = {0, 0, 0, 0, 0};
  Player players[2];
  int nplayers = 1, team = 0;
};

inline const Drop& dropOf(const State& st) { return DROP[st.drop % DROPS]; }

// The ring's height at a tick: still, or swaying on a slow wave from the drop's own start.
inline double ringAt(const State& st, int tick) {
  const Drop& d = dropOf(st);
  if (d.sway == 0) return d.ring;
  double t = (tick - (st.fallAt - (int)lround(WAIT * HZ))) * DT;
  return d.ring + d.sway * sinTurn(t * d.rate + st.sway[st.drop % DROPS]);
}
// The light's height `t` seconds after it was let go. It speeds up as it falls, and goes on past the ring.
inline double heightAt(const State& st, double t) {
  const Drop& d = dropOf(st);
  double D = TOP - d.ring, f = (t > 0 ? t : 0) / d.fall;
  return TOP - D * f * sqrt(f);
}

inline void startDrop(State& st, int i) {
  st.drop = i; st.stage = WAIT_STAGE; st.stageTick = 0;
  st.fallAt = st.tick + (int)lround(WAIT * HZ);
  for (int p = 0; p < st.nplayers; p++) {
    Player& pl = st.players[p];
    pl.state = HANG; pl.y = TOP; pl.at = -1000; pl.cross = -1; pl.last = (int)floor(TOP * 11); pl.d = 0; pl.score = 0; pl.said = false;
  }
}

inline void create(State& st, uint32_t seed, Mode mode, bool practice, double warmup = -1, double countdown = -1) {
  st = State();
  st.seed = st.rng = seed;
  st.mode = mode;
  st.phase = practice ? puff::PRACTICE : puff::WARMUP;
  if (warmup >= 0) st.lenWarmup = warmup;
  if (countdown >= 0) st.lenCountdown = countdown;
  for (int i = 0; i < DROPS; i++) st.sway[i] = rnd(st.rng);
  st.lenPlay = 0;
  for (int i = 0; i < DROPS; i++) st.lenPlay = st.lenPlay + WAIT + DROP[i].fall + MAX_AGE + SHOW;
  st.nplayers = mode == puff::SOLO ? 1 : 2;
  startDrop(st, 0);
}

enum Tap : uint8_t { TAP_IDLE, TAP_EARLY, TAP_DONE, TAP_OK };

// A tap: stops the player's light where it was `ageTicks` ago, if it is falling.
inline Tap input(State& st, int player, int ageTicks = 0) {
  if (player < 0 || player >= st.nplayers) return TAP_IDLE;
  if (st.phase != puff::WARMUP && st.phase != puff::PRACTICE && st.phase != puff::PLAY) return TAP_IDLE;
  Player& pl = st.players[player];
  if (st.stage != FALL_STAGE || pl.state != FALL) return pl.state == HANG ? TAP_EARLY : TAP_DONE;
  int maxAge = (int)lround(MAX_AGE * HZ);
  if (ageTicks < 0) ageTicks = 0;
  if (ageTicks > maxAge) ageTicks = maxAge;
  int tt = st.tick - ageTicks;
  if (tt < st.fallAt) tt = st.fallAt;
  double y = heightAt(st, (tt - st.fallAt) * DT), r = ringAt(st, tt);
  pl.taps++;
  if (y >= r) {
    pl.state = STOPPED; pl.y = y; pl.at = st.tick; pl.d = y - r;
    double v = floor(100 * (1 - pl.d / ZONE) + 0.5);
    pl.score = v > 0 ? (int)v : 0;
  } else { pl.state = BROKEN; pl.y = r; pl.at = st.tick; pl.score = 0; }
  return TAP_OK;
}

inline void sayEnd(State& st, int i, Events& ev) {
  Player& p = st.players[i];
  p.said = true;
  if (p.state == STOPPED) ev.say(EV_STOP, i, p.score, p.y); else ev.say(EV_BREAK, i);
}

// A drop is over: who took it, and what it was worth.
inline void settle(State& st, Events& ev) {
  for (int i = 0; i < st.nplayers; i++) if (!st.players[i].said) sayEnd(st, i, ev);
  if (st.phase != puff::PLAY) return;
  Player* P = st.players;
  auto push = [](Player& p, int v) { if (p.ndrops < DROPS) p.drops[p.ndrops++] = v; };
  if (st.mode == puff::COOP) {
    bool both = P[0].state == STOPPED && P[1].state == STOPPED && fabs(P[0].y - P[1].y) <= HAND;
    int s = both ? (P[0].score < P[1].score ? P[0].score : P[1].score) : 0;
    st.team += s;
    for (int i = 0; i < 2; i++) { push(P[i], P[i].score); P[i].total = st.team; }
    ev.say(EV_LANDED, 0, s, 0, both);
    return;
  }
  for (int i = 0; i < st.nplayers; i++) { push(P[i], P[i].score); P[i].total += P[i].score; }
  if (st.mode == puff::VERSUS) {
    int w = P[0].score > P[1].score ? 0 : P[1].score > P[0].score ? 1 : -1;
    if (w >= 0) { P[w].won++; ev.say(EV_TOOK, w); }
  }
}

inline void step(State& st, Events& ev) {
  if (st.phase == puff::DONE) return;
  st.tick++; st.phaseTick++;

  if (st.phase == puff::WARMUP && st.phaseTick >= st.lenWarmup * HZ) {
    st.phase = puff::COUNTDOWN; st.phaseTick = 0;
    ev.say(EV_COUNT, 0, (int)st.lenCountdown);
    return;
  }
  if (st.phase == puff::COUNTDOWN) {
    if (st.phaseTick >= st.lenCountdown * HZ) {
      st.phase = puff::PLAY; st.phaseTick = 0;
      for (int i = 0; i < st.nplayers; i++) { st.players[i].total = 0; st.players[i].won = 0; st.players[i].ndrops = 0; }
      st.team = 0;
      startDrop(st, 0);
      ev.say(EV_GO);
    } else if (st.phaseTick % HZ == 0) ev.say(EV_COUNT, 0, (int)(st.lenCountdown - st.phaseTick / HZ));
    return;
  }

  st.stageTick++;
  if (st.stage == WAIT_STAGE) {
    if (st.tick >= st.fallAt) {
      st.stage = FALL_STAGE; st.stageTick = 0;
      for (int i = 0; i < st.nplayers; i++) st.players[i].state = FALL;
      ev.say(EV_DROP, 0, st.drop, 0, dropOf(st).dark);
    }
    return;
  }

  if (st.stage == FALL_STAGE) {
    double t = (st.tick - st.fallAt) * DT, y = heightAt(st, t), r = ringAt(st, st.tick);
    // stops and breaks made by input() since the last tick are announced here
    for (int i = 0; i < st.nplayers; i++) { Player& p = st.players[i]; if (!p.said && p.state != FALL) sayEnd(st, i, ev); }
    int open = 0;
    for (int i = 0; i < st.nplayers; i++) {
      Player& p = st.players[i];
      if (p.state != FALL) continue;
      p.y = y;
      int k = (int)floor(clampd(y, 0, 0.999) * 11);
      if (k < p.last) { p.last = k; ev.say(EV_STEP, i, 0, y, dropOf(st).dark); }
      if (p.cross < 0 && y < r) p.cross = st.tick;
      // a tap made just before the light passed may still be on its way: the light breaks a moment later
      if (p.cross >= 0 && st.tick - p.cross >= MAX_AGE * HZ) { p.state = BROKEN; p.y = r; p.at = st.tick; p.score = 0; p.said = true; ev.say(EV_BREAK, i); }
      else open++;
    }
    if (!open) { st.stage = SHOW_STAGE; st.stageTick = 0; settle(st, ev); }
    return;
  }

  if (st.stageTick >= SHOW * HZ) {
    if (st.phase == puff::PLAY && st.drop == DROPS - 1) { st.phase = puff::DONE; ev.say(EV_END); return; }
    startDrop(st, st.phase == puff::PLAY || st.phase == puff::PRACTICE ? (st.drop + 1) % DROPS : 0);
  }
}

inline int scoreOf(const State& st, int player) { return st.players[player].total; }
// Head-to-head: more drops taken wins, then more points. -1: a tie or a team.
inline int winner(const State& st) {
  if (st.mode == puff::COOP) return -1;
  if (st.mode == puff::SOLO) return 0;
  int a = st.players[0].won * 1000 + st.players[0].total, b = st.players[1].won * 1000 + st.players[1].total;
  return a > b ? 0 : b > a ? 1 : -1;
}
const int METER_SCALE = 500;
inline double lengthOf(const State& st) { return st.phase == puff::WARMUP ? st.lenWarmup : st.phase == puff::COUNTDOWN ? st.lenCountdown : st.phase == puff::PLAY ? st.lenPlay : 0; }
inline double leftOf(const State& st) {
  double left = 0;
  if (st.phase == puff::WARMUP) left = st.lenWarmup - st.phaseTick * DT;
  else if (st.phase == puff::COUNTDOWN) left = st.lenCountdown - st.phaseTick * DT;
  else if (st.phase == puff::PLAY) {
    double rest = 0;
    for (int i = st.drop; i < DROPS; i++) rest += WAIT + DROP[i].fall + MAX_AGE + SHOW;
    double done = st.stage == WAIT_STAGE ? (st.tick - (st.fallAt - WAIT * HZ)) * DT : st.stage == FALL_STAGE ? WAIT + (st.tick - st.fallAt) * DT : WAIT + DROP[st.drop].fall + MAX_AGE + st.stageTick * DT;
    left = rest - done;
  }
  return left > 0 ? left : 0;
}

}  // namespace landing

// ---------- what one stick draws ----------

// A lane is everything one stick needs for its picture of the moment. Heights are 0 (floor) to 1
// (top). Colours are duty values 0..1 (what the LED is sent before it is turned into a byte).
// LANE_DARK lets the stick go back to its scene; LANE_BLACK keeps it dark while a round is on.
// LANE_DRAW is a picture the host drew itself: a short list of shapes (see Prim), for the games a
// stick knows nothing about.
enum LaneKind : uint8_t { LANE_DARK = 0, LANE_PUFF = 1, LANE_METER = 2, LANE_FILL = 3, LANE_BLACK = 4, LANE_LAND = 5, LANE_DRAW = 6 };

// One shape of a LANE_DRAW picture, as it travels (PRIM_BYTES): kind, r, g, b, a (2), b (2), level, share.
//   PRIM_BAND    solid from height a to b          PRIM_RING   a thin band at a, b * 100 pixels thick (0: one turn)
//   PRIM_BLOB    soft, at a, b tall                PRIM_STREAK bright at a, fading to nothing at b
//   PRIM_CAP     the end of the stick: the top when a is above one half, else the floor
// `level` is the seen brightness. With a share above 0 the shape is no brighter than the level at
// which the whole stick in its colour would use that share of the stick's power.
enum PrimKind : uint8_t { PRIM_BAND = 0, PRIM_RING = 1, PRIM_BLOB = 2, PRIM_STREAK = 3, PRIM_CAP = 4 };
const int MAX_PRIMS = 24;
const size_t PRIM_BYTES = 10;

struct Lane {
  uint8_t kind = LANE_DARK;
  float col[3] = {0, 0, 0}, ember[3] = {0, 0, 0}, other[3] = {0, 0, 0};
  // LANE_PUFF and LANE_METER
  uint8_t phase = puff::PLAY;
  float countLeft = 0;          // countdown: the share of the lane still lit (1, 2/3, 1/3)
  float h = 0, gold = -1;       // the score as a height, and the record's (below 0: none)
  bool ownMeter = false;        // LANE_PUFF: the score is on another stick, so not drawn here
  // LANE_PUFF
  float wc = 0.4;
  bool inside = false, alive = false;
  float y = 0;
  uint8_t kickAge = 255, outAge = 255;   // ticks since the ember was last kicked, and since it went out; 255: long ago
  uint8_t npuffs = 0, nrings = 0;
  float puffY[3] = {0, 0, 0};
  bool puffPassed[3] = {false, false, false};
  float ringY[2] = {0, 0};
  // LANE_FILL: the stick filled from the floor to `h` at a share of its power, a bright ring at the
  // top of the fill, and a gold cap at the very top
  float share = 0;
  bool edge = false, cap = false;
  float fade = 1;
  // LANE_LAND (Stick the Landing) uses: wc the ring's height, y the light's, kickAge the ticks since
  // it stopped or broke, npuffs its state (landing::Light), puffY[0] the tail's length, puffY[1] the
  // ring's level, puffY[2] the hanging light's level, inside: the light is hidden (the dark drop),
  // alive: a landing worth 95 or more, and marks: the level of each drop's mark at the foot (0: none)
  uint8_t marks[5] = {0, 0, 0, 0, 0};
  // LANE_DRAW: the shapes, as they travel
  uint8_t nprims = 0;
  uint8_t prims[MAX_PRIMS * PRIM_BYTES] = {};
};

const size_t LANE_BYTES = 48;                             // every lane but a LANE_DRAW
const size_t LANE_HEAD = 8;                               // a LANE_DRAW: this, then its shapes
const size_t LANE_MAX = LANE_HEAD + MAX_PRIMS * PRIM_BYTES;
const uint8_t MAGIC[4] = {'S', 'K', 'G', '1'};

inline void put16(uint8_t* p, float v, float scale) { long q = lroundf(v * scale); if (q < -32768) q = -32768; if (q > 32767) q = 32767; p[0] = (uint8_t)(q & 255); p[1] = (uint8_t)((q >> 8) & 255); }
inline float get16(const uint8_t* p, float scale) { return (int16_t)(p[0] | (p[1] << 8)) / scale; }
inline uint8_t unit8(float v) { long q = lroundf(v * 255); return (uint8_t)(q < 0 ? 0 : q > 255 ? 255 : q); }

// Adds a shape to a LANE_DRAW picture. One more than fits is left out.
inline void prim(Lane* l, uint8_t kind, const float rgb[3], float a, float b, float level, float share = 0) {
  if (l->nprims >= MAX_PRIMS || level <= 0) return;
  uint8_t* o = l->prims + l->nprims * PRIM_BYTES;
  uint8_t lv = unit8(level);
  if (!lv) return;
  o[0] = kind;
  for (int j = 0; j < 3; j++) o[1 + j] = unit8(rgb[j]);
  put16(o + 4, a, 20000); put16(o + 6, b, 20000);
  o[8] = lv; o[9] = unit8(share);
  l->nprims++;
}

// Writes a lane into `o` (room for LANE_MAX) and returns its length: "SKG1", sequence (2), then the lane.
inline size_t encode(const Lane& l, uint16_t seq, uint8_t* o) {
  memset(o, 0, LANE_BYTES);
  memcpy(o, MAGIC, 4);
  o[4] = seq & 255; o[5] = seq >> 8;
  o[6] = l.kind;
  if (l.kind == LANE_DRAW) {
    const uint8_t n = l.nprims > MAX_PRIMS ? MAX_PRIMS : l.nprims;
    o[7] = n;
    memcpy(o + LANE_HEAD, l.prims, n * PRIM_BYTES);
    return LANE_HEAD + n * PRIM_BYTES;
  }
  o[7] = (l.ownMeter ? 1 : 0) | (l.inside ? 2 : 0) | (l.alive ? 4 : 0) | (l.edge ? 8 : 0) | (l.cap ? 16 : 0) | (l.puffPassed[0] ? 32 : 0) | (l.puffPassed[1] ? 64 : 0) | (l.puffPassed[2] ? 128 : 0);
  for (int j = 0; j < 3; j++) { o[8 + j] = unit8(l.col[j]); o[11 + j] = unit8(l.ember[j]); o[14 + j] = unit8(l.other[j]); }
  o[17] = l.phase;
  o[18] = unit8(l.countLeft);
  put16(o + 19, l.h, 20000); put16(o + 21, l.gold, 20000); put16(o + 23, l.wc, 20000); put16(o + 25, l.y, 20000);
  o[27] = l.kickAge; o[28] = l.outAge;
  o[29] = (uint8_t)(l.npuffs | (l.nrings << 4));
  for (int j = 0; j < 3; j++) put16(o + 30 + j * 2, l.puffY[j], 20000);
  for (int j = 0; j < 2; j++) put16(o + 36 + j * 2, l.ringY[j], 20000);
  put16(o + 40, l.share, 20000);
  o[42] = unit8(l.fade);
  for (int j = 0; j < 5; j++) o[43 + j] = l.marks[j];
  return LANE_BYTES;
}

// False for anything that is not a lane. `seq` gets the packet's sequence number.
inline bool decode(const uint8_t* o, size_t len, Lane* l, uint16_t* seq) {
  if (len < LANE_HEAD || memcmp(o, MAGIC, 4)) return false;
  *seq = (uint16_t)(o[4] | (o[5] << 8));
  *l = Lane();
  l->kind = o[6];
  if (l->kind == LANE_DRAW) {
    if (o[7] > MAX_PRIMS || len != LANE_HEAD + o[7] * PRIM_BYTES) return false;
    l->nprims = o[7];
    memcpy(l->prims, o + LANE_HEAD, l->nprims * PRIM_BYTES);
    return true;
  }
  if (len != LANE_BYTES || l->kind > LANE_LAND) return false;
  l->ownMeter = o[7] & 1; l->inside = o[7] & 2; l->alive = o[7] & 4; l->edge = o[7] & 8; l->cap = o[7] & 16;
  l->puffPassed[0] = o[7] & 32; l->puffPassed[1] = o[7] & 64; l->puffPassed[2] = o[7] & 128;
  for (int j = 0; j < 3; j++) { l->col[j] = o[8 + j] / 255.0f; l->ember[j] = o[11 + j] / 255.0f; l->other[j] = o[14 + j] / 255.0f; }
  l->phase = o[17];
  l->countLeft = o[18] / 255.0f;
  l->h = get16(o + 19, 20000); l->gold = get16(o + 21, 20000); l->wc = get16(o + 23, 20000); l->y = get16(o + 25, 20000);
  l->kickAge = o[27]; l->outAge = o[28];
  l->npuffs = o[29] & 15; l->nrings = o[29] >> 4;
  if (l->npuffs > 3) l->npuffs = 3;
  if (l->nrings > 2) l->nrings = 2;
  for (int j = 0; j < 3; j++) l->puffY[j] = get16(o + 30 + j * 2, 20000);
  for (int j = 0; j < 2; j++) l->ringY[j] = get16(o + 36 + j * 2, 20000);
  l->share = get16(o + 40, 20000);
  l->fade = o[42] / 255.0f;
  for (int j = 0; j < 5; j++) l->marks[j] = o[43 + j];
  return true;
}

// The lane of one Puff player: their ember, puffs and score. `meter`: their score has a stick of
// its own. `record`: the house record, 0 for none.
inline void puffLane(const puff::State& st, int player, const float col[3], const float emberCol[3], const float other[3], bool meter, int record, Lane* l) {
  *l = Lane();
  const puff::Ember& e = puff::emberOf(st, player);
  const puff::Player& pl = st.players[player];
  l->kind = LANE_PUFF;
  for (int j = 0; j < 3; j++) { l->col[j] = col[j]; l->ember[j] = emberCol[j]; l->other[j] = other[j]; }
  l->phase = st.phase;
  l->countLeft = (float)((st.lenCountdown - floor(st.phaseTick / (double)HZ)) / st.lenCountdown);
  int scale = puff::meterScale(record);
  l->h = (float)(e.score / (double)scale); if (l->h > 1) l->h = 1;
  l->gold = record ? (float)fmin(0.985, record / (double)scale) : -1;
  l->ownMeter = meter;                 // kept for the packet; a lane never shows the score itself (see draw())
  l->wc = (float)st.wC; l->inside = e.inside; l->alive = e.alive; l->y = (float)e.y;
  int ka = st.tick - e.kickTick, oa = st.tick - e.outTick;
  l->kickAge = (uint8_t)(ka < 0 ? 0 : ka > 255 ? 255 : ka);
  l->outAge = (uint8_t)(oa < 0 ? 0 : oa > 255 ? 255 : oa);
  l->npuffs = (uint8_t)pl.n;
  for (int k = 0; k < pl.n; k++) { l->puffY[k] = (float)pl.puffs[k].y; l->puffPassed[k] = pl.puffs[k].passed; }
  l->nrings = (uint8_t)(e.nrings > 2 ? 2 : e.nrings);
  for (int k = 0; k < l->nrings; k++) l->ringY[k] = (float)e.rings[k];
}

// The stick beside a lane that shows only that player's score.
inline void meterLane(const puff::State& st, int player, const float col[3], int record, Lane* l) {
  Lane full;
  puffLane(st, player, col, col, col, true, record, &full);
  *l = Lane();
  l->kind = LANE_METER;
  for (int j = 0; j < 3; j++) l->col[j] = col[j];
  l->phase = full.phase; l->countLeft = full.countLeft; l->h = full.h; l->gold = full.gold;
}

inline void fillLane(const float col[3], float h, float share, bool edge, bool cap, float fade, Lane* l) {
  *l = Lane();
  l->kind = LANE_FILL;
  for (int j = 0; j < 3; j++) l->col[j] = col[j];
  l->h = h; l->share = share; l->edge = edge; l->cap = cap; l->fade = fade;
}

// ---------- drawing, as games/shared/draw.js ----------

// A stick's picture: n pixels of r, g, b duty values, pixel 0 at the floor. `budget` is the sum of
// channel bytes it shows without dimming (frames.cpp, limit()).
struct Canvas { float* buf; int n; float budget; float fps; };

inline float budgetBytes(int pixels, float supplyMa) { float b = ((supplyMa - pixels * 1.0f - 120.0f) / 20.0f) * 255.0f; return b > 0 ? b : 0; }
inline void clear(Canvas& s) { memset(s.buf, 0, sizeof(float) * (size_t)s.n * 3); }
inline void add(Canvas& s, int i, const float rgb[3], float d) { float* b = s.buf + i * 3; b[0] += rgb[0] * d; b[1] += rgb[1] * d; b[2] += rgb[2] * d; }

inline void band(Canvas& s, float y0, float y1, const float rgb[3], float level) {
  if (level <= 0) return;
  float d = level * level;
  float a = (y0 > 0 ? y0 : 0) * s.n, b = (y1 < 1 ? y1 : 1) * s.n;
  if (b <= a) return;
  int i0 = (int)floorf(a), i1 = (int)floorf(b);
  if (i1 > s.n - 1) i1 = s.n - 1;
  for (int i = i0; i <= i1; i++) {
    float cover = fminf(i + 1, b) - fmaxf(i, a);
    if (cover > 0) add(s, i, rgb, d * cover);
  }
}
inline void ring(Canvas& s, float y, const float rgb[3], float level, int px = 0) {
  float half = (float)(px > TURN_PX ? px : TURN_PX) / s.n / 2;
  band(s, y - half, y + half, rgb, level);
}
inline void blob(Canvas& s, float y, float size, const float rgb[3], float level) {
  if (level <= 0) return;
  float half = fmaxf(size * s.n, TURN_PX * 2.0f) / 2, c = y * s.n, d = level * level;
  int i0 = (int)floorf(c - half), i1 = (int)ceilf(c + half);
  if (i0 < 0) i0 = 0;
  if (i1 > s.n - 1) i1 = s.n - 1;
  for (int i = i0; i <= i1; i++) {
    float u = fabsf(i + 0.5f - c) / half;
    if (u < 1) { float w = 1 - u * u; add(s, i, rgb, d * w * w); }
  }
}
inline void streak(Canvas& s, float yHead, float yTail, const float rgb[3], float level) {
  if (level <= 0) return;
  float d = level * level, lo = fminf(yHead, yTail), hi = fmaxf(yHead, yTail), len = fmaxf(hi - lo, 1e-6f);
  int i0 = (int)floorf(lo * s.n), i1 = (int)floorf(hi * s.n);
  if (i0 < 0) i0 = 0;
  if (i1 > s.n - 1) i1 = s.n - 1;
  for (int i = i0; i <= i1; i++) {
    float u = fabsf((i + 0.5f) / s.n - yTail) / len;
    if (u <= 1) add(s, i, rgb, d * u * u);
  }
}
// The seen level at which the whole stick in `rgb` uses `share` of its power budget.
inline float levelFor(const Canvas& s, float share, const float rgb[3]) {
  float per = (rgb[0] + rgb[1] + rgb[2]) * 255 * s.n;
  if (per <= 0) return 0;
  float v = sqrtf((share * s.budget) / per);
  return v < 1 ? v : 1;
}

const float GOLD[3] = {1.0f, 0.4763552f, 0.0f};      // #ffb000 as duty values
const float WHITE[3] = {1, 1, 1};

// The lane of one Stick the Landing player. `versus`: the marks at the foot are the drops taken.
inline void landingLane(const landing::State& st, int player, const float col[3], Lane* l) {
  *l = Lane();
  const landing::Player& pl = st.players[player];
  const landing::Drop& d = landing::dropOf(st);
  l->kind = LANE_LAND;
  for (int j = 0; j < 3; j++) l->col[j] = col[j];
  l->phase = st.phase;
  l->countLeft = (float)((st.lenCountdown - floor(st.phaseTick / (double)HZ)) / st.lenCountdown);
  double r = landing::ringAt(st, st.tick);
  bool dark = d.dark && st.stage == landing::FALL_STAGE;
  double rl = 0.5;
  if (dark && pl.state == landing::FALL && pl.y < landing::DARK_FROM) rl = 0.35 + 0.65 * clampd(1 - (pl.y - r) / (landing::DARK_FROM - r), 0, 1);
  l->wc = (float)r; l->puffY[1] = (float)rl;
  l->y = (float)pl.y;
  l->npuffs = pl.state;
  l->inside = dark && pl.y < landing::DARK_FROM;
  l->alive = pl.score >= 95;
  int since = st.tick - pl.at;
  l->kickAge = (uint8_t)(since < 0 ? 0 : since > 255 ? 255 : since);
  l->puffY[2] = (float)(0.75 + 0.25 * sinTurn(st.stageTick * DT * 1.5));
  if (pl.state == landing::FALL) {
    double t = (st.tick - st.fallAt) * DT, v = (landing::heightAt(st, t - 0.05) - landing::heightAt(st, t)) / 0.05;
    double tail = v * 1.5 / 50;
    l->puffY[0] = (float)(tail > 0.04 ? tail : 0.04);
  }
  for (int i = 0; i < 5; i++) {
    if (st.mode == puff::VERSUS) l->marks[i] = i < pl.won ? unit8(0.8f) : 0;
    else l->marks[i] = i < pl.ndrops && pl.drops[i] > 0 ? unit8(0.25f + 0.6f * pl.drops[i] / 100.0f) : 0;
  }
}

// A score stick: `h` and `gold` as heights (gold below 0: no record yet).
inline void scoreLane(uint8_t phase, float countLeft, const float col[3], float h, float gold, Lane* l) {
  *l = Lane();
  l->kind = LANE_METER;
  for (int j = 0; j < 3; j++) l->col[j] = col[j];
  l->phase = phase; l->countLeft = countLeft; l->h = h < 1 ? h : 1; l->gold = gold;
}

struct Canvas;
inline void drawLanding(const Lane& l, Canvas& s);

// Draws a lane into a cleared canvas.
inline void draw(const Lane& l, Canvas& s) {
  if (l.kind == LANE_DARK || l.kind == LANE_BLACK) return;
  if (l.kind == LANE_DRAW) {
    for (int k = 0; k < l.nprims && k < MAX_PRIMS; k++) {
      const uint8_t* o = l.prims + k * PRIM_BYTES;
      const float rgb[3] = {o[1] / 255.0f, o[2] / 255.0f, o[3] / 255.0f}, a = get16(o + 4, 20000), b = get16(o + 6, 20000);
      float level = o[8] / 255.0f;
      if (o[9]) level = fminf(level, levelFor(s, o[9] / 255.0f, rgb));
      const float end = fmaxf(0.015f, (float)TURN_PX / s.n);
      switch (o[0]) {
        case PRIM_BAND: band(s, a, b, rgb, level); break;
        case PRIM_RING: ring(s, a, rgb, level, (int)lroundf(b * 100)); break;
        case PRIM_BLOB: blob(s, a, b, rgb, level); break;
        case PRIM_STREAK: streak(s, a, b, rgb, level); break;
        case PRIM_CAP: if (a > 0.5f) band(s, 1 - end, 1, rgb, level); else band(s, 0, end, rgb, level); break;
        default: break;
      }
    }
    return;
  }
  if (l.kind == LANE_FILL) {
    // a share below 0: the fill is drawn at the seen level `fade` itself (a seat's low glow)
    band(s, 0, l.h, l.col, (l.share < 0 ? 1.0f : levelFor(s, l.share, l.col)) * l.fade);
    if (l.edge && l.h > 0) ring(s, l.h, l.col, 0.8f * l.fade);
    if (l.cap) band(s, 0.955f, 1, GOLD, 0.85f * l.fade);
    return;
  }
  if (l.phase == puff::COUNTDOWN) { band(s, 0, l.countLeft, l.col, levelFor(s, 0.5f, l.col)); return; }
  bool scored = l.phase == puff::PLAY || l.phase == puff::DONE;
  if (l.kind == LANE_METER) {
    if (!scored) return;
    band(s, 0, l.h, l.col, fminf(0.5f, levelFor(s, 0.6f, l.col)));
    if (l.h > 0) ring(s, l.h, l.col, 0.9f);
    if (l.gold >= 0) ring(s, l.gold, GOLD, 0.9f, TURN_PX + 1);
    return;
  }
  if (l.kind == LANE_LAND) { drawLanding(l, s); return; }
  // A lane is only the game: the score is on the stick beside it when there is one, and on the
  // phone always. (It used to fill the lane from the floor, which got in the way of the window.)
  (void)scored;
  float half = (float)puff::WINDOW / 2, seen = l.inside ? 0.6f : 0.42f;
  ring(s, l.wc - half, WHITE, seen);
  ring(s, l.wc + half, WHITE, seen);
  float tail = fmaxf(0.1f, (1.5f / (float)puff::PUFF_TIME) / s.fps);
  for (int k = 0; k < l.npuffs; k++) streak(s, l.puffY[k], l.puffY[k] - tail, l.col, l.puffPassed[k] ? 0.28f : 0.4f);
  for (int k = 0; k < l.nrings; k++) ring(s, l.ringY[k], l.other, 0.8f, TURN_PX * 2);
  if (l.alive) {
    float since = l.kickAge * (float)DT, pop = since < 0.15f ? 1 - since / 0.15f : 0;
    blob(s, l.y, (float)puff::EMBER * (1 + 0.5f * pop), l.ember, 1);
    if (pop > 0) blob(s, l.y, (float)puff::EMBER * 0.5f, WHITE, 0.45f * pop);
  } else {
    float since = l.outAge * (float)DT;
    if (since < 0.4f) band(s, 0, 0.03f, l.ember, 0.6f * (1 - since / 0.4f));
  }
}

inline void drawLanding(const Lane& l, Canvas& s) {
  const float r = l.wc, since = l.kickAge * (float)DT, size = (float)landing::SIZE;
  ring(s, r, WHITE, l.puffY[1], TURN_PX + 1);
  for (int i = 0; i < 5; i++) if (l.marks[i]) ring(s, 0.02f + i * 0.03f, l.col, l.marks[i] / 255.0f);
  switch (l.npuffs) {
    case landing::HANG: blob(s, (float)landing::TOP, size, l.col, l.puffY[2]); break;
    case landing::FALL:
      if (!l.inside) { streak(s, l.y, fminf(1, l.y + l.puffY[0]), l.col, 0.6f); blob(s, l.y, size, l.col, 1); }
      break;
    case landing::STOPPED:
      blob(s, l.y, size, l.col, 1);
      if (since < 0.2f) blob(s, l.y, size * 0.6f, WHITE, 0.6f * (1 - since / 0.2f));
      if (l.alive && since < 1.2f) ring(s, l.y + size, GOLD, 0.7f * (1 - since / 1.2f), TURN_PX);
      break;
    default:
      // broken: six pieces flying apart below the ring
      if (since < 0.9f) for (int j = 0; j < 6; j++) {
        float y = r - (0.03f + 0.05f * j) * since * 2.2f - 0.4f * since * since;
        if (y > 0) blob(s, y, 0.008f, l.col, 0.8f * (1 - since / 0.9f));
      }
  }
}

// Turns the picture into the bytes the strip is sent (r, g, b; pixel 0 at the floor), dimmed to the
// stick's budget and with low levels dithered along the strip so they keep their colour.
inline void finish(const Canvas& s, uint8_t* bytes) {
  int total3 = s.n * 3;
  float sum = 0;
  for (int k = 0; k < total3; k++) { float v = s.buf[k]; sum += v > 1 ? 255 : v * 255; }
  float scale = sum > s.budget ? s.budget / sum : 1;
  for (int tries = 0; tries < 6; tries++) {
    float total = 0;
    for (int i = 0, k = 0; i < s.n; i++) {
      float t = i * 0.6180339887f; t -= floorf(t);
      for (int c = 0; c < 3; c++, k++) {
        float v = s.buf[k];
        int out = (int)floorf((v > 1 ? 255 : v * 255) * scale + t);
        bytes[k] = (uint8_t)(out > 255 ? 255 : out);
        total += bytes[k];
      }
    }
    if (total <= s.budget || total <= 0) break;
    scale *= (s.budget / total) * 0.998f;
  }
}

// A frame reduced to `cells` cells for the small live picture on a phone: each keeps its brightest pixel.
inline void reduce(const uint8_t* bytes, int n, int cells, uint8_t* out) {
  for (int c = 0; c < cells; c++) {
    int i0 = (c * n) / cells, i1 = ((c + 1) * n) / cells;
    if (i1 < i0 + 1) i1 = i0 + 1;
    int best = -1, bk = 0;
    for (int i = i0; i < i1 && i < n; i++) { int k = i * 3, v = bytes[k] + bytes[k + 1] + bytes[k + 2]; if (v > best) { best = v; bk = k; } }
    out[c * 3] = bytes[bk]; out[c * 3 + 1] = bytes[bk + 1]; out[c * 3 + 2] = bytes[bk + 2];
  }
}

}  // namespace gamecore
