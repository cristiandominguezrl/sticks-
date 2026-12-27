// Three more games for the sticks: Up and Over, Baton and Bonfire.
//
// The rules are the ones the Sticks! Games program has (games/shared/games/upandover.js, baton.js,
// bonfire.js) and give the same round from the same seed and touches; test/games checks each
// against its JavaScript, tick by tick. No hardware in this file.
//
// These three are drawn by the host as a short list of shapes for each stick (gamecore.h,
// LANE_DRAW), so a stick needs to know nothing about the game it is showing.
#pragma once
#include "gamecore.h"

namespace gamecore {

inline double jsRound(double x) { return floor(x + 0.5); }       // Math.round

// ---------- Up and Over ----------
//
// A pulse of light runs up one stick, over to the next and down it, along the row and back. A tap
// is due at every end: on time the pulse speeds up, close keeps its speed, a miss stalls it.

namespace upandover {

using Mode = puff::Mode;         // solo (time trial), versus (race), coop (together)
using Phase = puff::Phase;

const double PLAY = 90, COOP_PLAY = 150, LEG0 = 1.5, LEG_MIN = 0.5, LEG_MAX = 2.0, FASTER = 0.92, SLOWER = 1.1;
const double GAP = 0.35, GOOD = 0.06, CLOSE = 0.14, EARLY = 0.45, MAX_AGE = 0.15, STALL = 0.6, HEAD = 0.035, TAIL = 0.14;
const int LEGS = 24, LIVES = 3, ENCODE = 120, NO_END = 1000000000;

enum How : uint8_t { HOW_GOOD, HOW_CLOSE, HOW_MISS };
enum EventType : uint8_t { EV_COUNT, EV_GO, EV_END, EV_LEG, EV_OVER, EV_HOME };
struct Event { EventType type; int8_t pulse, player; uint8_t how; int n, leg; int8_t stick, to; bool up; double dur; };
struct Events {
  Event list[16];
  int n = 0;
  void add(const Event& e) { if (n < 16) list[n++] = e; }
};

struct Pulse {
  int player = 0, leg = 0;
  double pos = 0, gp = 0, legT = LEG0;
  bool gap = false;
  int stallUntil = -1, done = 0, good = 0, misses = 0;
  double finished = -1, pending = -1;
  int pendingLeg = -1;
  bool early = false, earlyMiss = false;
  int earlyTt = 0;
  int flash = -1000, flashLeg = -1, missAt = -1000;
  double shrink = 0;
};
struct Player { int taps = 0, wasted = 0; };

struct State {
  uint32_t seed = 0, rng = 0;
  Mode mode = puff::SOLO;
  Phase phase = puff::WARMUP;
  int tick = 0, phaseTick = 0;
  double lenWarmup = 8, lenCountdown = 3, lenPlay = PLAY;
  int S = 1, total = NO_END, lives = LIVES, playAt = 0;
  Player players[2];
  Pulse pulses[2];
  int nplayers = 1, npulses = 1;
  Events q;                      // what happened since the last step (a tap can end a leg too)
};

inline int legsFor(int S) { int k = (int)jsRound(LEGS / (2.0 * S)); return 2 * S * (k > 1 ? k : 1); }
struct Leg { int stick; bool up; };
inline Leg legAt(int S, int g) { int pass = g / S, i = g % S; return {pass % 2 == 0 ? i : S - 1 - i, g % 2 == 0}; }

inline void create(State& st, uint32_t seed, Mode mode, bool practice, int sticks, double warmup = -1, double countdown = -1, double play = -1) {
  st = State();
  st.seed = st.rng = seed;
  st.mode = mode;
  st.phase = practice ? puff::PRACTICE : puff::WARMUP;
  if (warmup >= 0) st.lenWarmup = warmup;
  if (countdown >= 0) st.lenCountdown = countdown;
  st.lenPlay = play >= 0 ? play : mode == puff::COOP ? COOP_PLAY : PLAY;
  st.S = practice ? 1 : sticks > 1 ? sticks : 1;
  st.total = practice || mode == puff::COOP ? NO_END : legsFor(st.S);
  st.nplayers = mode == puff::SOLO ? 1 : 2;
  st.npulses = mode == puff::COOP ? 1 : st.nplayers;
  for (int i = 0; i < st.npulses; i++) st.pulses[i].player = i;
  if (practice && mode == puff::COOP) { st.pulses[1] = Pulse(); st.pulses[1].player = 1; st.npulses = 2; }
}

inline bool shared(const State& st) { return st.mode == puff::COOP && st.phase != puff::PRACTICE; }
inline bool mirror(const State& st, int q) { return st.mode == puff::VERSUS && st.pulses[q].player == 1 && st.phase != puff::PRACTICE; }
inline int stickOf(const State& st, int q, int g) { int s = legAt(st.S, g).stick; return mirror(st, q) ? st.S - 1 - s : s; }
inline int ownerOf(const State& st, int q, int g) { return shared(st) ? (legAt(st.S, g).up ? 0 : 1) : st.pulses[q].player; }
inline int pulseFor(const State& st, int player) {
  if (shared(st)) return 0;
  for (int q = 0; q < st.npulses; q++) if (st.pulses[q].player == player) return q;
  return -1;
}
// Ticks until pulse `q` reaches its next end.
inline double eta(const State& st, int q) {
  const Pulse& u = st.pulses[q];
  double T = u.legT * HZ;
  double t = u.gap ? (1 - u.gp) * T * GAP + T : (1 - u.pos) * T;
  if (u.stallUntil > st.tick) t += u.stallUntil - st.tick;
  return t;
}

inline void judge(State& st, int q, How how) {
  Pulse& u = st.pulses[q];
  if (u.pending < 0) return;
  int leg = u.pendingLeg;
  u.pending = -1; u.pendingLeg = -1;
  Event e = {};
  e.type = EV_LEG; e.pulse = (int8_t)q; e.player = (int8_t)ownerOf(st, q, leg); e.how = how; e.n = u.done; e.leg = leg;
  e.stick = (int8_t)stickOf(st, q, leg); e.up = legAt(st.S, leg).up;
  st.q.add(e);
  u.done++;
  if (how == HOW_GOOD) {
    double t = u.legT * FASTER;
    u.legT = t > LEG_MIN ? t : LEG_MIN; u.good++; u.flash = st.tick; u.flashLeg = leg;
    u.shrink = u.shrink - 0.5 > 0 ? u.shrink - 0.5 : 0;
  } else if (how == HOW_MISS) {
    double t = u.legT * SLOWER;
    u.misses++; u.legT = t < LEG_MAX ? t : LEG_MAX; u.stallUntil = st.tick + (int)jsRound(STALL * HZ); u.missAt = st.tick;
    u.shrink = u.shrink + 0.5 < 1 ? u.shrink + 0.5 : 1;
    if (st.mode == puff::COOP && st.phase == puff::PLAY) st.lives--;
  } else u.good++;
}

enum Tap : uint8_t { TAP_IDLE, TAP_HOME, TAP_OK, TAP_LATE, TAP_NOT_YOURS, TAP_AGAIN, TAP_EARLY };

// A tap: judged against the end it is closest to, on the time the finger touched.
inline Tap input(State& st, int player, int ageTicks = 0) {
  if (player < 0 || player >= st.nplayers) return TAP_IDLE;
  if (st.phase != puff::WARMUP && st.phase != puff::PRACTICE && st.phase != puff::PLAY) return TAP_IDLE;
  int q = pulseFor(st, player);
  if (q < 0 || st.pulses[q].finished >= 0) return TAP_HOME;
  Pulse& u = st.pulses[q];
  Player& pl = st.players[player];
  int maxAge = (int)jsRound(MAX_AGE * HZ);
  if (ageTicks < 0) ageTicks = 0;
  if (ageTicks > maxAge) ageTicks = maxAge;
  int tt = st.tick - ageTicks;
  pl.taps++;
  if (u.pending >= 0 && ownerOf(st, q, u.pendingLeg) == player) {
    double d = tt - u.pending;
    if (fabs(d) <= CLOSE * HZ) { judge(st, q, fabs(d) <= GOOD * HZ ? HOW_GOOD : HOW_CLOSE); return TAP_OK; }
    if (d > CLOSE * HZ) { judge(st, q, HOW_MISS); return TAP_LATE; }
  }
  if (ownerOf(st, q, u.leg) != player) { pl.wasted++; return TAP_NOT_YOURS; }
  if (u.early) { pl.wasted++; return TAP_AGAIN; }
  double before = st.tick + eta(st, q) - tt;
  if (before > EARLY * HZ) { pl.wasted++; return TAP_EARLY; }
  u.early = true; u.earlyTt = tt; u.earlyMiss = before > CLOSE * HZ;
  return TAP_OK;
}

inline void step(State& st, Events& ev) {
  ev.n = 0;
  if (st.phase == puff::DONE) return;
  st.tick++; st.phaseTick++;
  auto drain = [&] { ev = st.q; st.q.n = 0; };
  auto say = [&](EventType type, int n = 0) { Event e = {}; e.type = type; e.n = n; st.q.add(e); };

  if (st.phase == puff::WARMUP && st.phaseTick >= st.lenWarmup * HZ) {
    st.phase = puff::COUNTDOWN; st.phaseTick = 0;
    say(EV_COUNT, (int)st.lenCountdown);
    drain();
    return;
  }
  if (st.phase == puff::COUNTDOWN) {
    if (st.phaseTick >= st.lenCountdown * HZ) {
      st.phase = puff::PLAY; st.phaseTick = 0; st.playAt = st.tick;
      for (int q = 0; q < st.npulses; q++) { int p = st.pulses[q].player; st.pulses[q] = Pulse(); st.pulses[q].player = p; }
      st.q.n = 0;
      for (int p = 0; p < st.nplayers; p++) st.players[p] = Player();
      st.lives = LIVES;
      say(EV_GO);
    } else if (st.phaseTick % HZ == 0) say(EV_COUNT, (int)(st.lenCountdown - st.phaseTick / HZ));
    drain();
    return;
  }

  for (int q = 0; q < st.npulses; q++) {
    Pulse& u = st.pulses[q];
    // an end nobody tapped: a miss, once a late tap could no longer be on its way
    if (u.pending >= 0 && st.tick - u.pending > (CLOSE + MAX_AGE) * HZ) judge(st, q, HOW_MISS);
    if (u.finished >= 0) continue;
    if (u.stallUntil > st.tick) continue;
    double dp = DT / u.legT;
    if (u.gap) {
      u.gp += dp / GAP;
      if (u.gp >= 1) { u.gap = false; u.pos = (u.gp - 1) * GAP; u.gp = 0; }
      continue;
    }
    u.pos += dp;
    if (u.pos < 1) continue;
    // the end of a leg
    double over = u.pos - 1, at = st.tick - over / dp;
    int leg = u.leg;
    u.pending = at; u.pendingLeg = leg;
    if (u.early) {
      double d = at - u.earlyTt;
      How how = u.earlyMiss || d > CLOSE * HZ ? HOW_MISS : d <= GOOD * HZ ? HOW_GOOD : HOW_CLOSE;
      u.early = false;
      judge(st, q, how);
    }
    u.leg++;
    if (u.leg >= st.total) {
      u.finished = at; u.pos = 1;
      Event e = {}; e.type = EV_HOME; e.pulse = (int8_t)q; e.player = (int8_t)u.player; st.q.add(e);
      continue;
    }
    if (stickOf(st, q, u.leg) != stickOf(st, q, leg)) {
      u.gap = true; u.gp = over / GAP; u.pos = 0;
      Event e = {}; e.type = EV_OVER; e.pulse = (int8_t)q; e.player = (int8_t)u.player; e.stick = (int8_t)stickOf(st, q, leg); e.to = (int8_t)stickOf(st, q, u.leg);
      e.up = legAt(st.S, leg).up; e.dur = u.legT * GAP;
      st.q.add(e);
    } else u.pos = over;
  }

  if (st.phase == puff::PLAY) {
    bool allHome = true, nonePending = true;
    for (int q = 0; q < st.npulses; q++) { if (st.pulses[q].finished < 0) allHome = false; if (st.pulses[q].pending >= 0) nonePending = false; }
    bool timeUp = st.phaseTick > st.lenPlay * HZ;
    // the last pending ends are judged before the round closes
    if ((allHome && nonePending) || timeUp || (st.mode == puff::COOP && st.lives <= 0)) { st.phase = puff::DONE; say(EV_END); }
  }
  drain();
}

inline const Pulse& pulseOf(const State& st, int player) { int q = pulseFor(st, player); return st.pulses[q < 0 ? 0 : q]; }
// Seconds a pulse that came home took; below 0 if it has not.
inline double timeOf(const State& st, const Pulse& u) { return u.finished >= 0 ? (u.finished - st.playAt) * DT : -1; }
// A finished race scores (ENCODE - seconds) * 100; otherwise the ends passed. Together: the ends taken on time or close.
inline int scoreOf(const State& st, int player) {
  const Pulse& u = pulseOf(st, player);
  if (st.mode == puff::COOP) return u.good;
  double t = timeOf(st, u);
  if (t < 0) return u.done;
  int v = (int)jsRound((ENCODE - t) * 100);
  return v > 100 ? v : 100;
}
inline int winner(const State& st) {
  if (st.mode == puff::COOP) return -1;
  if (st.mode == puff::SOLO) return 0;
  int a = scoreOf(st, 0), b = scoreOf(st, 1);
  return a > b ? 0 : b > a ? 1 : -1;
}
inline double lengthOf(const State& st) { return st.phase == puff::WARMUP ? st.lenWarmup : st.phase == puff::COUNTDOWN ? st.lenCountdown : st.phase == puff::PLAY ? st.lenPlay : 0; }
inline double leftOf(const State& st) { double l = lengthOf(st) - st.phaseTick / (double)HZ; return l > 0 ? l : 0; }
// Whose tap the pulse needs next, in a round played together; -1 otherwise.
inline int turnOf(const State& st) {
  if (st.mode != puff::COOP) return -1;
  const Pulse& u = st.pulses[0];
  return ownerOf(st, 0, u.pending >= 0 ? u.pendingLeg : u.leg);
}

}  // namespace upandover

// ---------- Baton ----------
//
// Your light follows your thumb; hold it on a white mark that glides through a tune.

namespace baton {

using Mode = puff::Mode;         // solo, versus, coop (a duet: the second voice is three steps away)
using Phase = puff::Phase;

const double BPM = 96, LO = 0.1, HI = 0.9, TOL = 0.045, SPEED = 3, GLIDE = 0.3, SIZE = 0.04, MARK = 0.05;
const int LEAD = 15, NOTES = 35;
const double BEAT = 60 / BPM;
// The tune: the step of the scale (0..10) and the beats of each note. Six phrases of twelve beats.
const uint8_t TUNE[NOTES][2] = {
  {4, 2}, {5, 1}, {7, 1}, {5, 2}, {4, 2}, {2, 4},
  {5, 2}, {7, 2}, {8, 2}, {7, 1}, {5, 1}, {4, 4},
  {7, 1}, {8, 1}, {10, 2}, {8, 2}, {7, 2}, {5, 4},
  {2, 2}, {4, 2}, {5, 2}, {4, 1}, {2, 1}, {0, 4},
  {4, 2}, {5, 1}, {7, 1}, {8, 2}, {7, 2}, {5, 4},
  {7, 2}, {5, 2}, {4, 2}, {2, 2}, {4, 4},
};
inline int startOf(int i) { int b = 0; for (int k = 0; k < i; k++) b += TUNE[k][1]; return b; }
const int TOTAL_BEATS = 72;
const double TUNE_SECONDS = TOTAL_BEATS * BEAT;
inline double heightOf(int step) { return LO + ((HI - LO) * step) / 10; }
inline int harmony(int step) { return step >= 3 ? step - 3 : step + 3; }

// The mark's height `t` seconds into the tune (looped when `loop`), for a voice.
inline double markAt(double t, int voice, bool loop) {
  const double total = TOTAL_BEATS;
  double beat = t / BEAT;
  if (loop) beat -= floor(beat / total) * total;
  beat = clampd(beat, 0, total - 1e-6);
  int i = 0, start = 0;
  while (i + 1 < NOTES && start + TUNE[i][1] <= beat) { start += TUNE[i][1]; i++; }
  auto step = [&](int k) { return voice == 1 ? harmony(TUNE[k][0]) : (int)TUNE[k][0]; };
  double y = heightOf(step(i)), into = beat - start;
  if (i == 0 || into >= GLIDE) return y;
  double prev = heightOf(step(i - 1)), u = into / GLIDE, e = u * u * (3 - 2 * u);
  return prev + (y - prev) * e;
}

enum EventType : uint8_t { EV_COUNT, EV_GO, EV_END, EV_NOTE, EV_ON, EV_OFF, EV_BOTH };
struct Event { EventType type; int8_t who; int n; double y; };       // EV_NOTE: n is the tick it is due on, y its height
struct Events {
  Event list[16];
  int n = 0;
  void say(EventType type, int who = 0, int num = 0, double y = 0) { if (n < 16) list[n++] = {type, (int8_t)who, num, y}; }
};

struct Player { double target = LO, y = LO, moved = 0; bool on = false; int onTicks = 0, inputs = 0; };
struct State {
  uint32_t seed = 0, rng = 0;
  Mode mode = puff::SOLO;
  Phase phase = puff::WARMUP;
  int tick = 0, phaseTick = 0;
  double lenWarmup = 8, lenCountdown = 3, lenPlay = TUNE_SECONDS;
  Player players[2];
  int nplayers = 1, team = 0, next = 0;
  bool both = false;
};

inline void create(State& st, uint32_t seed, Mode mode, bool practice, double warmup = -1, double countdown = -1, double play = -1) {
  st = State();
  st.seed = st.rng = seed;
  st.mode = mode;
  st.phase = practice ? puff::PRACTICE : puff::WARMUP;
  if (warmup >= 0) st.lenWarmup = warmup;
  if (countdown >= 0) st.lenCountdown = countdown;
  st.lenPlay = play >= 0 && play < TUNE_SECONDS ? play : TUNE_SECONDS;
  st.nplayers = mode == puff::SOLO ? 1 : 2;
}

inline int voiceOf(const State& st, int p) { return st.mode == puff::COOP && p == 1 ? 1 : 0; }
// Where the mark for a player is now: in play the tune from its first note; before that the opening phrase, looped.
inline double markOf(const State& st, int p) {
  bool play = st.phase == puff::PLAY;
  return markAt(play ? st.phaseTick * DT : fmod(st.phaseTick * DT, 12 * BEAT), voiceOf(st, p), !play);
}

// A height from the phone (0 floor, 1 top). The light goes there at SPEED.
inline bool input(State& st, int player, double y) {
  if (player < 0 || player >= st.nplayers) return false;
  if (st.phase != puff::WARMUP && st.phase != puff::PRACTICE && st.phase != puff::PLAY) return false;
  if (!(y == y)) return false;
  st.players[player].target = jsRound(clampd(y, 0, 1) * 1000) / 1000;
  st.players[player].inputs++;
  return true;
}

inline void step(State& st, Events& ev) {
  ev.n = 0;
  if (st.phase == puff::DONE) return;
  st.tick++; st.phaseTick++;

  if (st.phase == puff::WARMUP && st.phaseTick >= st.lenWarmup * HZ) {
    st.phase = puff::COUNTDOWN; st.phaseTick = 0;
    ev.say(EV_COUNT, 0, (int)st.lenCountdown);
    return;
  }
  if (st.phase == puff::COUNTDOWN) {
    if (st.phaseTick >= st.lenCountdown * HZ) {
      st.phase = puff::PLAY; st.phaseTick = 0; st.next = 0; st.team = 0;
      for (int p = 0; p < st.nplayers; p++) { st.players[p].onTicks = 0; st.players[p].moved = 0; }
      ev.say(EV_GO);
      ev.say(EV_NOTE, 0, st.tick, heightOf(TUNE[0][0]));
      st.next = 1;
    } else if (st.phaseTick % HZ == 0) ev.say(EV_COUNT, 0, (int)(st.lenCountdown - st.phaseTick / HZ));
    return;
  }
  if (st.phase == puff::PLAY && st.phaseTick > st.lenPlay * HZ) { st.phase = puff::DONE; ev.say(EV_END); return; }

  const bool playing = st.phase == puff::PLAY;
  bool all = st.nplayers > 0;
  for (int i = 0; i < st.nplayers; i++) {
    Player& p = st.players[i];
    double d = p.target - p.y, max = SPEED * DT;
    double mv = d > max ? max : d < -max ? -max : d;
    p.y += mv; p.moved += fabs(mv);
    bool on = fabs(p.y - markOf(st, i)) <= TOL;
    if (on != p.on) { p.on = on; if (playing) ev.say(on ? EV_ON : EV_OFF, i); }
    if (on && playing) p.onTicks++;
    if (!on) all = false;
  }
  if (playing && st.mode == puff::COOP) { if (all) st.team++; if (all != st.both) { st.both = all; if (all) ev.say(EV_BOTH); } }
  // the tune's notes are said a little ahead, with the tick they are due on
  if (playing && st.next < NOTES) {
    int due = (int)jsRound(startOf(st.next) * BEAT * HZ);
    if (due <= st.lenPlay * HZ && due - st.phaseTick <= LEAD) { ev.say(EV_NOTE, 0, st.tick + (due - st.phaseTick), heightOf(TUNE[st.next][0])); st.next++; }
  }
}

// Per mille of the round spent on the mark (a duet: both on their marks at once).
inline int scoreOf(const State& st, int p) {
  if (st.phase != puff::PLAY && st.phase != puff::DONE) return 0;
  int elapsed = st.phase == puff::PLAY ? (st.phaseTick > 1 ? st.phaseTick : 1) : (int)jsRound(st.lenPlay * HZ);
  int n = st.mode == puff::COOP ? st.team : st.players[p].onTicks;
  int v = (int)jsRound((1000.0 * n) / elapsed);
  return v < 1000 ? v : 1000;
}
inline int winner(const State& st) {
  if (st.mode == puff::COOP) return -1;
  if (st.mode == puff::SOLO) return 0;
  int a = scoreOf(st, 0), b = scoreOf(st, 1);
  return a > b ? 0 : b > a ? 1 : -1;
}
inline double lengthOf(const State& st) { return st.phase == puff::WARMUP ? st.lenWarmup : st.phase == puff::COUNTDOWN ? st.lenCountdown : st.phase == puff::PLAY ? st.lenPlay : 0; }
inline double leftOf(const State& st) { double l = lengthOf(st) - st.phaseTick / (double)HZ; return l > 0 ? l : 0; }

}  // namespace baton

// ---------- Bonfire ----------
//
// The whole row is one fire. Each tap on the beat throws a spark up a stick and lifts the fire;
// what one beat can add is shared by the people in the fire. Blue rain beats it down, less so
// when its people are on the beat as it lands. The score is the fire's mean height.

namespace bonfire {

using Phase = puff::Phase;
enum Mode : uint8_t { ROOM, SIDES };       // one fire for everyone, or two fires against each other

const double PLAY = 60, BPM0 = 90, BPM1 = 130, WIN = 0.11, GAP_MIN = 0.25, LIFT = 0.095, COOL = 0.05, COOL_H = 0.1, START = 0.12;
const double RAIN_LO = 5, RAIN_HI = 9, RAIN_FALL = 1.4, RAIN_HIT = 0.16, RISE = 0.35, MAX_AGE = 0.15;
const int MAX_PLAYERS = 8, MAX_SPARKS = 28, MAX_OFFS = 20;

enum EventType : uint8_t { EV_COUNT, EV_GO, EV_END, EV_BEAT, EV_RAIN, EV_DOUSE };
struct Event { EventType type; int8_t who; int n, tick; double kept; };      // who: the fire; EV_BEAT: n the beat, tick when it falls
struct Events {
  Event list[16];
  int n = 0;
  void say(EventType type, int who = 0, int num = 0, int tick = 0, double kept = 0) { if (n < 16) list[n++] = {type, (int8_t)who, num, tick, kept}; }
};

struct Spark { int8_t p; bool in; int at, beat; };
struct Fire {
  double h = START, acc = 0;
  Spark sparks[MAX_SPARKS];
  int nsparks = 0, nextRain = 0, hits[3] = {0, 0, 0}, size = 1, rainAt = 0;
  bool rain = false;
};
struct Player { int8_t team = 0; int last = -1000, beat = -1, hits = 0, offs = 0, taps = 0; };
struct Off { int8_t p; int at; };
struct Beat { double phase = 0, last = -1000; int n = -1, said = -1; };

struct State {
  uint32_t seed = 0, rng = 0;
  Mode mode = ROOM;
  Phase phase = puff::WARMUP;
  int tick = 0, phaseTick = 0;
  double lenWarmup = 8, lenCountdown = 3, lenPlay = PLAY;
  Player players[MAX_PLAYERS];
  Fire fires[2];
  int nplayers = 1, nfires = 1;
  Beat beat;
  Off offs[MAX_OFFS];
  int noffs = 0;
};

inline void create(State& st, uint32_t seed, Mode mode, bool practice, int players, double warmup = -1, double countdown = -1, double play = -1) {
  st = State();
  st.seed = st.rng = seed;
  st.mode = mode;
  st.phase = practice ? puff::PRACTICE : puff::WARMUP;
  if (warmup >= 0) st.lenWarmup = warmup;
  if (countdown >= 0) st.lenCountdown = countdown;
  if (play >= 0) st.lenPlay = play;
  int least = mode == SIDES ? 2 : 1;
  st.nplayers = players < least ? least : players > MAX_PLAYERS ? MAX_PLAYERS : players;
  st.nfires = mode == SIDES ? 2 : 1;
  for (int i = 0; i < st.nplayers; i++) st.players[i].team = (int8_t)(i % st.nfires);
  for (int t = 0; t < st.nfires; t++) {
    int n = 0;
    for (int i = 0; i < st.nplayers; i++) if (st.players[i].team == t) n++;
    st.fires[t].size = n ? n : 1;
  }
}

// Beats a minute now: 90 before and at the start of play, climbing to 130 at the end.
inline double bpmOf(const State& st) {
  if (st.phase != puff::PLAY) return BPM0;
  double u = st.phaseTick / (st.lenPlay * HZ);
  return BPM0 + ((BPM1 - BPM0) * (u < 1 ? u : 1));
}
inline double toNext(const State& st) { return (1 - st.beat.phase) / ((bpmOf(st) / 60) * DT); }
inline int mod3(int k) { return ((k % 3) + 3) % 3; }

enum Tap : uint8_t { TAP_IDLE, TAP_FAST, TAP_OFF, TAP_OK };

// A tap. On the beat it throws a spark; off it, it is dull and the beat is spent.
inline Tap input(State& st, int player, int ageTicks = 0) {
  if (player < 0 || player >= st.nplayers) return TAP_IDLE;
  if (st.phase != puff::WARMUP && st.phase != puff::PRACTICE && st.phase != puff::PLAY) return TAP_IDLE;
  Player& pl = st.players[player];
  int maxAge = (int)jsRound(MAX_AGE * HZ);
  if (ageTicks < 0) ageTicks = 0;
  if (ageTicks > maxAge) ageTicks = maxAge;
  int tt = st.tick - ageTicks;
  if (tt - pl.last < GAP_MIN * HZ) return TAP_FAST;
  pl.last = tt; pl.taps++;
  const double W = WIN * HZ;
  Beat& b = st.beat;
  double after = tt - b.last, before = st.tick + toNext(st) - tt;
  bool hit = after <= W || before <= W;
  int k = after <= W ? b.n : b.n + 1;
  if (!hit || k <= pl.beat) {
    // off the beat: the nearest beat is spent
    int near = after < before ? b.n : b.n + 1;
    if (near > pl.beat) pl.beat = near;
    pl.offs++;
    if (st.noffs < MAX_OFFS) st.offs[st.noffs++] = {(int8_t)player, st.tick};
    return TAP_OFF;
  }
  pl.beat = k; pl.hits++;
  Fire& f = st.fires[pl.team];
  if (f.nsparks < MAX_SPARKS) f.sparks[f.nsparks++] = {(int8_t)player, false, st.tick, k};
  f.hits[mod3(k)]++;
  return TAP_OK;
}

inline int nextRain(State& st) { return st.tick + (int)jsRound((RAIN_LO + rnd(st.rng) * (RAIN_HI - RAIN_LO)) * HZ); }

inline void step(State& st, Events& ev) {
  ev.n = 0;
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
      for (int t = 0; t < st.nfires; t++) { int size = st.fires[t].size; st.fires[t] = Fire(); st.fires[t].size = size; }
      st.beat = Beat(); st.beat.last = st.tick;
      for (int p = 0; p < st.nplayers; p++) { Player& pl = st.players[p]; pl.beat = -1; pl.hits = 0; pl.offs = 0; pl.taps = 0; pl.last = -1000; }
      for (int t = 0; t < st.nfires; t++) st.fires[t].nextRain = nextRain(st);
      st.noffs = 0;
      ev.say(EV_GO);
    } else if (st.phaseTick % HZ == 0) ev.say(EV_COUNT, 0, (int)(st.lenCountdown - st.phaseTick / HZ));
    return;
  }
  if (st.phase == puff::PLAY && st.phaseTick > st.lenPlay * HZ) { st.phase = puff::DONE; ev.say(EV_END); return; }

  // the beat; each one is said a little ahead, with the tick it falls on
  Beat& b = st.beat;
  const double rate = (bpmOf(st) / 60) * DT;
  b.phase += rate;
  if (b.phase >= 1) { b.phase -= 1; b.n++; b.last = st.tick - b.phase / rate; for (int t = 0; t < st.nfires; t++) st.fires[t].hits[mod3(b.n + 1)] = 0; }
  const double next = (1 - b.phase) / rate;
  if (b.said < b.n + 1 && next <= 15) { b.said = b.n + 1; ev.say(EV_BEAT, 0, b.n + 1, st.tick + (int)jsRound(next)); }

  const bool playing = st.phase == puff::PLAY;
  for (int t = 0; t < st.nfires; t++) {
    Fire& f = st.fires[t];
    double h = f.h - (COOL + COOL_H * f.h) * DT;
    f.h = h > 0 ? h : 0;
    for (int i = f.nsparks - 1; i >= 0; i--) {
      Spark& s = f.sparks[i];
      if (!s.in && (st.tick - s.at) * DT >= RISE) { s.in = true; double up = f.h + LIFT / f.size; f.h = up < 1 ? up : 1; }
      if ((st.tick - s.at) * DT > RISE + 0.25) { for (int j = i; j + 1 < f.nsparks; j++) f.sparks[j] = f.sparks[j + 1]; f.nsparks--; }
    }
    if (playing) {
      if (!f.rain && st.tick >= f.nextRain) { f.rain = true; f.rainAt = st.tick; ev.say(EV_RAIN, t); }
      if (f.rain) {
        double u = (st.tick - f.rainAt) * DT / RAIN_FALL, y = 1 - u;
        if (y <= f.h) {
          // the people on the beat as it lands keep some of the fire
          double sync = clampd((f.hits[mod3(b.n)] + f.hits[mod3(b.n + 2)]) / (2.0 * f.size), 0, 1);
          double left = f.h - RAIN_HIT * (1 - 0.7 * sync);
          f.h = left > 0 ? left : 0;
          f.rain = false;
          f.nextRain = nextRain(st);
          ev.say(EV_DOUSE, t, 0, 0, sync);
        }
      }
      f.acc += f.h;
    }
  }
  int gone = 0;
  while (gone < st.noffs && (st.tick - st.offs[gone].at) * DT > 0.3) gone++;
  if (gone) { for (int j = gone; j < st.noffs; j++) st.offs[j - gone] = st.offs[j]; st.noffs -= gone; }
}

inline int fireScore(const State& st, int t) {
  const Fire& f = st.fires[t];
  if (st.phase == puff::PLAY) return (int)jsRound((1000 * f.acc) / (st.phaseTick > 1 ? st.phaseTick : 1));
  if (st.phase == puff::DONE) return (int)jsRound((1000 * f.acc) / jsRound(st.lenPlay * HZ));
  return 0;
}
inline int scoreOf(const State& st, int player) { return fireScore(st, st.players[player].team); }
// The side that won a round of two fires, or -1.
inline int winSide(const State& st) {
  if (st.mode != SIDES) return -1;
  int a = fireScore(st, 0), b = fireScore(st, 1);
  return a > b ? 0 : b > a ? 1 : -1;
}
inline double lengthOf(const State& st) { return st.phase == puff::WARMUP ? st.lenWarmup : st.phase == puff::COUNTDOWN ? st.lenCountdown : st.phase == puff::PLAY ? st.lenPlay : 0; }
inline double leftOf(const State& st) { double l = lengthOf(st) - st.phaseTick / (double)HZ; return l > 0 ? l : 0; }
// Which fire stick `j` of `S` shows: one fire on every stick, or the left half against the right.
inline int fireOf(const State& st, int j, int S) { return st.nfires == 1 || S < 2 ? 0 : j < S / 2.0 ? 0 : 1; }
// The stick a player's sparks go up: guests are spread along their fire's sticks.
inline int stickOf(const State& st, int p, int S) {
  int t = st.players[p].team, mine[16], n = 0, k = 0;
  for (int j = 0; j < S && n < 16; j++) if (fireOf(st, j, S) == t) mine[n++] = j;
  for (int i = 0; i < p; i++) if (st.players[i].team == t) k++;
  return n ? mine[k % n] : 0;
}

}  // namespace bonfire

// ---------- what the sticks show ----------
//
// The host draws these three games itself, as a few shapes for each stick (LANE_DRAW), as the
// games' own render() does in the Sticks! Games program. A stick is taken to show 50 pictures a second.

const float PICTURE_FPS = 50;
const float EMBER_RGB[3] = {1.0f, 0.0842f, 0.0f};        // #ff4a00 as duty values
const float FLAME_RGB[3] = {1.0f, 0.3937f, 0.0157f};     // #ffa020
const float RAIN_RGB[3] = {0.04f, 0.22f, 1.0f};
const float GREY_RGB[3] = {0.3f, 0.3f, 0.3f};

inline void startPicture(Lane* l) { *l = Lane(); l->kind = LANE_DRAW; }

// Up and Over on stick `j` of the row. `colors`: each player's colour.
inline void upandoverPicture(const upandover::State& st, int j, const float* const* colors, Lane* l) {
  using namespace upandover;
  startPicture(l);
  const int S = st.S;
  if (st.phase == puff::COUNTDOWN) {
    const float left = (float)((st.lenCountdown - floor(st.phaseTick / (double)HZ)) / st.lenCountdown);
    const float* rgb = nullptr;
    for (int q = 0; q < st.npulses; q++) if (stickOf(st, q, 0) % S == j) rgb = colors[st.mode == puff::COOP ? 0 : st.pulses[q].player];
    prim(l, PRIM_BAND, rgb ? rgb : WHITE, 0, left, 1, rgb ? 0.5f : 0.12f);
    return;
  }
  for (int q = 0; q < st.npulses; q++) {
    const Pulse& u = st.pulses[q];
    const float* rgb = colors[st.mode == puff::COOP ? ownerOf(st, q, u.leg >= st.total ? st.total - 1 : u.leg) : u.player];
    if (u.finished >= 0) {
      const int last = u.leg - 1 > 0 ? u.leg - 1 : 0;
      if (stickOf(st, q, last) % S == j) prim(l, PRIM_BLOB, rgb, legAt(S, last).up ? 1 - (float)HEAD / 2 : (float)HEAD / 2, (float)HEAD, 0.7f);
      continue;
    }
    // the cap at the end this pulse is heading for; it brightens as the pulse comes near
    const double left = eta(st, q) * DT;
    const int g = u.leg;
    const bool up = legAt(S, g).up, here = stickOf(st, q, g) % S == j;
    if (here) prim(l, PRIM_CAP, st.mode == puff::COOP && st.phase != puff::PRACTICE ? colors[ownerOf(st, q, g)] : rgb, up ? 1 : 0, 0, left < 0.3 ? 0.8f : 0.35f);
    if (u.gap) {
      // crossing: nothing lit, then a flicker where it is about to come in
      if (here && left - u.legT < 0.12) prim(l, PRIM_CAP, rgb, up ? 0 : 1, 0, (float)(0.3 + 0.2 * sinTurn(st.tick * 0.23)));
      continue;
    }
    if (here) {
      const double y = up ? u.pos : 1 - u.pos, dir = up ? -1 : 1;
      const bool stalled = u.stallUntil > st.tick;
      const double tailMin = (1.5 / u.legT) / PICTURE_FPS, tailOwn = TAIL * (1 - 0.45 * u.shrink), tail = tailOwn > tailMin ? tailOwn : tailMin;
      const double lvl = stalled ? 0.55 + 0.35 * sinTurn(st.tick * 0.08) : 1;
      // two racers on one stick share its power: shorter, dimmer trails, so the heads stay at full
      int crowd = 0;
      for (int r = 0; r < st.npulses; r++) { const Pulse& v = st.pulses[r]; if (v.finished < 0 && !v.gap && stickOf(st, r, v.leg) % S == j) crowd++; }
      prim(l, PRIM_STREAK, rgb, (float)y, (float)clampd(y + dir * tail * (crowd > 1 ? 0.7 : 1), 0, 1), (float)(0.7 * (crowd > 1 ? 0.5 : 1) * lvl));
      prim(l, PRIM_BLOB, rgb, (float)y, (float)(HEAD * (1 - 0.3 * u.shrink) * (crowd > 1 ? 0.8 : 1)), (float)lvl);
    }
    // an end taken on time: a white pop where it was
    const double since = (st.tick - u.flash) * DT;
    if (since < 0.18 && u.flashLeg >= 0 && stickOf(st, q, u.flashLeg) % S == j) prim(l, PRIM_CAP, WHITE, legAt(S, u.flashLeg).up ? 1 : 0, 0, (float)(0.8 * (1 - since / 0.18)));
  }
}

// Baton: the lane of player `p`. (The score beside it is a score stick: scoreLane().)
inline void batonPicture(const baton::State& st, int p, const float col[3], Lane* l) {
  using namespace baton;
  startPicture(l);
  if (st.phase == puff::COUNTDOWN) {
    prim(l, PRIM_BAND, col, 0, (float)((st.lenCountdown - floor(st.phaseTick / (double)HZ)) / st.lenCountdown), 1, 0.5f);
    return;
  }
  const Player& pl = st.players[p];
  const float y = (float)markOf(st, p);
  prim(l, PRIM_BAND, WHITE, y - (float)MARK / 2, y + (float)MARK / 2, pl.on ? 0.42f : 0.32f);
  // on the mark the light turns gold; in the duet, both lights pulse together while both are on
  const bool together = st.mode == puff::COOP && st.both;
  prim(l, PRIM_BLOB, pl.on ? GOLD : col, (float)pl.y, (float)SIZE, together ? (float)(0.8 + 0.2 * sinTurn(st.tick * DT * 1.6)) : 1);
}

// Bonfire on stick `j` of a row of `S`. `colors`: each player's colour, for their sparks.
inline void bonfirePicture(const bonfire::State& st, int j, int S, const float* const* colors, Lane* l) {
  using namespace bonfire;
  startPicture(l);
  if (st.phase == puff::COUNTDOWN) {
    prim(l, PRIM_BAND, EMBER_RGB, 0, (float)((st.lenCountdown - floor(st.phaseTick / (double)HZ)) / st.lenCountdown), 1, 0.45f);
    return;
  }
  const Fire& f = st.fires[fireOf(st, j, S)];
  const double now = st.tick * DT, sinceBeat = (st.tick - st.beat.last) * DT;
  // a dim body and a bright moving front: a full stick of flame is more than the supply gives
  const double wob = 0.012 * sinTurn(now * 0.9 + j * 0.31) + 0.006 * sinTurn(now * 2.3 + j * 0.17);
  const float top = (float)clampd(f.h + wob, 0, 1);
  if (top > 0.01f) prim(l, PRIM_BAND, EMBER_RGB, 0, top, 1, 0.16f);
  prim(l, PRIM_BAND, FLAME_RGB, top - 0.03f > 0 ? top - 0.03f : 0, top, 0.75f);
  for (int k = 0; k < 2; k++) {
    // tongues licking up above the front
    double u = now * 1.3 + k * 0.5 + j * 0.37; u -= floor(u);
    prim(l, PRIM_BLOB, FLAME_RGB, (float)(top + 0.015 + u * 0.07), 0.012f, (float)(0.55 * (1 - u)));
  }
  // the beat: a white tick at the foot of every stick
  prim(l, PRIM_RING, WHITE, 0.01f, 0, sinceBeat < 0.09 ? 0.9f : 0.22f);
  if (f.rain) {
    const double y = 1 - (st.tick - f.rainAt) * DT / RAIN_FALL;
    for (int k = 0; k < 3; k++) { const double yk = y + k * 0.06; if (yk <= 1) prim(l, PRIM_STREAK, RAIN_RGB, (float)yk, (float)(yk + 0.025 < 1 ? yk + 0.025 : 1), 0.45f); }
  }
  // sparks share what the fire leaves of the stick's power: the more in the air at once, the fainter each trail
  int busy = 0;
  for (int t = 0; t < st.nfires; t++) for (int i = 0; i < st.fires[t].nsparks; i++) { const Spark& sp = st.fires[t].sparks[i]; if ((st.tick - sp.at) * DT < RISE && stickOf(st, sp.p, S) == j) busy++; }
  for (int t = 0; t < st.nfires; t++) {
    const Fire& g = st.fires[t];
    for (int i = 0; i < g.nsparks; i++) {
      const Spark& sp = g.sparks[i];
      if (stickOf(st, sp.p, S) != j) continue;
      const double age = (st.tick - sp.at) * DT;
      const float* rgb = colors && colors[sp.p] ? colors[sp.p] : FLAME_RGB;
      if (age < RISE) {
        const double y = (age / RISE) * (g.h > 0.05 ? g.h : 0.05);
        prim(l, PRIM_STREAK, rgb, (float)y, (float)(y - 0.035 > 0 ? y - 0.035 : 0), (float)(0.5 / sqrt(busy / 2.0 > 1 ? busy / 2.0 : 1)));
        prim(l, PRIM_BLOB, rgb, (float)y, 0.012f, 1);
      } else prim(l, PRIM_BLOB, rgb, (float)g.h, 0.02f, (float)(0.9 * (1 - (age - RISE) / 0.25)));
    }
  }
  for (int i = 0; i < st.noffs; i++) if (stickOf(st, st.offs[i].p, S) == j) prim(l, PRIM_BLOB, GREY_RGB, 0.03f, 0.01f, 0.5f);
}

}  // namespace gamecore
