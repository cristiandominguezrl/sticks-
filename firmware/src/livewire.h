// The music-driven show between sticks, and the show effects as effects of their own.
//
// The stick that listens (the group's leader) runs the listening engine and the director
// (src/ear.h, src/live.h). Once a beat, and at once when a drop lands or the sticks go dark, it
// tells the group what the director has decided: the cue that is running, the one that comes
// next, where the beat is on the shared clock and how the music feels. Every stick, the listening
// one included, draws from that (Wire). Nothing here touches hardware; test/live runs it.
//
// The effect ids this adds to the scene's `effect` (11 characters at most, model.h):
//   live        the music-driven show: needs the microphone (the scene's `audio`)
//   s-<name>    one show effect, held: s-helix, s-rain, ... (LIBRARY below). With the microphone
//               on it runs on the music's beat, kicks and levels; without, at 120 beats a minute
//               times the scene's speed. Its colours are the scene's colour and a neighbour.
#pragma once
#include <ArduinoJson.h>

#include "live.h"

namespace livewire {

struct Wire {
  bool valid = false;
  live::LiveCue cur, next;
  bool hasNext = false, dark = false;
  uint32_t beat = 0;          // the newest beat's number
  uint32_t beatClock = 0;     // when it falls, on the shared clock (ms)
  float periodMs = 500;       // between beats
  uint32_t kickClock = 0;     // the last kick, on the shared clock
  uint8_t kick = 0, bass = 0, high = 0, loud = 0, cls = 0;
  uint8_t drive = 90, detail = 0;   // for a held look (live::Show)
  uint16_t rate = 1024;
  int32_t runQ = 0;
};

// ---------- on the wire: {t:"lv"} ----------
inline void cueOut(JsonArray a, const live::LiveCue& c) {
  a.add(c.seq); a.add(c.cue.effect); a.add(c.cue.set); a.add(c.cue.group); a.add(c.cue.speed); a.add(c.cue.brightness);
  a.add(c.startQ); a.add(c.lenQ);
  for (int j = 0; j < 7; j++) a.add((uint8_t)c.cue.color[j]);
  a.add(c.burn);
}
inline bool cueIn(JsonArrayConst a, live::LiveCue& c) {
  if (a.size() != 15 && a.size() != 16) return false;
  const int effect = a[1] | -1;
  if (effect < 0 || effect >= parade::PROG_COUNT) return false;       // an effect this firmware does not have
  c = live::LiveCue();
  c.seq = a[0] | 0u;
  c.cue.type = parade::FX;
  c.cue.effect = (uint8_t)effect;
  c.cue.set = (uint8_t)(a[2] | 0); c.cue.group = (uint8_t)(a[3] | 0); c.cue.speed = (uint8_t)(a[4] | 4); c.cue.brightness = (uint8_t)(a[5] | 0);
  c.startQ = a[6] | 0; c.lenQ = a[7] | 0;
  for (int j = 0; j < 7; j++) c.cue.color[j] = (char)(uint8_t)(a[8 + j] | 0);
  c.burn = (uint8_t)(a[15] | 0);
  return true;
}
inline void toJson(const Wire& w, JsonObject m) {
  m["t"] = "lv";
  m["n"] = w.beat; m["bc"] = w.beatClock; m["p"] = (uint32_t)lroundf(w.periodMs * 16);
  m["kc"] = w.kickClock;
  if (w.dark) m["d"] = 1;
  JsonArray f = m["f"].to<JsonArray>();
  f.add(w.kick); f.add(w.bass); f.add(w.high); f.add(w.loud); f.add(w.cls);
  f.add(w.drive); f.add(w.detail); f.add(w.rate); f.add(w.runQ);
  cueOut(m["c"].to<JsonArray>(), w.cur);
  if (w.hasNext) cueOut(m["x"].to<JsonArray>(), w.next);
}
inline bool fromJson(JsonObjectConst m, Wire& w) {
  Wire in;
  if (!cueIn(m["c"].as<JsonArrayConst>(), in.cur)) return false;
  in.hasNext = cueIn(m["x"].as<JsonArrayConst>(), in.next);
  const uint32_t p = m["p"] | 0u;
  if (p < 16 * 200 || p > 16 * 2000) return false;                   // 30 to 300 beats a minute
  in.periodMs = p / 16.0f;
  in.beat = m["n"] | 0u; in.beatClock = m["bc"] | 0u; in.kickClock = m["kc"] | 0u;
  in.dark = (m["d"] | 0) != 0;
  JsonArrayConst f = m["f"].as<JsonArrayConst>();
  in.kick = f[0] | 0; in.bass = f[1] | 0; in.high = f[2] | 0; in.loud = f[3] | 0; in.cls = f[4] | 0;
  in.drive = f[5] | 90; in.detail = f[6] | 0; in.rate = f[7] | 1024; in.runQ = f[8] | 0;
  in.valid = true;
  w = in;
  return true;
}
// A kick between beats: {t:"lk", c: clock, l: level}
inline void kickIn(JsonObjectConst m, Wire& w) { w.kickClock = m["c"] | w.kickClock; w.kick = m["l"] | w.kick; }

// The show as live::prep() takes it, for shared-clock time `clock`; `*b` is where that is, in the
// show's blocks (8 ms).
inline void showAt(const Wire& w, uint32_t clock, live::Show& s, float* b) {
  s.cur = w.cur; s.next = w.next; s.hasNext = w.hasNext; s.dark = w.dark;
  s.beat = w.beat; s.beatBlock = 0; s.period = w.periodMs / 8.0f;
  s.cls = w.cls;
  s.drive = w.drive; s.detail = w.detail; s.rate = w.rate; s.runQ = w.runQ;
  s.feel.kickAge = (int32_t)(clock - w.kickClock);
  if (s.feel.kickAge < 0) s.feel.kickAge = 0;
  s.feel.beatMs = (int32_t)w.periodMs;
  s.feel.kick = w.kick; s.feel.bass = w.bass; s.feel.high = w.high; s.feel.loud = w.loud;
  *b = (int32_t)(clock - w.beatClock) / 8.0f;
}

// ---------- the show effects as effects of their own ----------
struct Entry { const char* id; const char* name; live::Look look; };
static const Entry LIBRARY[] = {
  {"s-wash", "Wash", {parade::WASH, 16, 128, 0, parade::FX_SPARKLE}},
  {"s-twinkle", "Twinkle", {parade::TWINKLE, 2, 31, 0, 0}},
  {"s-pulse", "Piston", {parade::PULSE, 1, 204, 0, parade::FX_SPARKLE}},
  {"s-chase", "Round Trip", {parade::CHASE, 8, 153, 0, parade::FX_BOUNCE}},
  {"s-sweep", "Sweep", {parade::SWEEP, 4, 77, 0, parade::FX_BOUNCE}},
  {"s-rise", "Rise", {parade::RISE, 4, 153, 2, 0}},
  {"s-ping", "Ping", {parade::PING, 2, 0, 0, 0}},
  {"s-stack", "Cascade Fill", {parade::STACK, 4, 0, 0, 0}},
  {"s-checker", "Checker", {parade::CHECKER, 2, 0, 0, 0}},
  {"s-build", "Build", {parade::BUILD, 1, 0, 0, parade::FX_SPARKLE}},
  {"s-firework", "Fireworks", {parade::FIREWORK, 2, 0, 0, 0}},
  {"s-helix", "Helix", {parade::HELIX, 8, 140, 0, 0}},
  {"s-rain", "Splash", {parade::RAIN, 4, 110, 0, 0}},
  {"s-towers", "Towers", {parade::TOWERS, 8, 200, 0, 0}},
  {"s-snake", "Switchback", {parade::SNAKE, 8, 180, 0, 0}},
  {"s-shatter", "Shatter", {parade::SHATTER, 2, 200, 0, 0}},
  {"s-ladder", "Ladder", {parade::LADDER, 1, 0, 0, 0}},
  {"s-tide", "Tide", {parade::TIDE, 8, 160, 0, 0}},
  {"s-zipper", "Zipper", {parade::ZIPPER, 2, 0, 0, 0}},
  {"s-echo", "Echo", {parade::ECHO, 1, 180, 0, 0}},
  {"s-sunrise", "Sunrise", {parade::SUNRISE, 4, 0, 0, 0}},
};
const int LIBRARY_COUNT = (int)(sizeof(LIBRARY) / sizeof(LIBRARY[0]));
const int HELD_BARS = 16;     // a build and a sunrise run over this many bars, then start again
inline const Entry* entry(const char* id) {
  if (!id || id[0] != 's' || id[1] != '-') return nullptr;
  for (const Entry& e : LIBRARY) if (!strcmp(e.id, id)) return &e;
  return nullptr;
}
inline bool isLive(const char* id) { return id && !strcmp(id, "live"); }
inline bool known(const char* id) { return isLive(id) || entry(id) != nullptr; }

// The second colour of a held show effect: the scene's colour a sixth of the way round the wheel
// on, or (no colour chosen) amber and pink as the heroes have.
inline void colours(bool has, const float rgb[3], uint8_t A[3], uint8_t B[3]) {
  if (!has) { A[0] = 255; A[1] = 150; A[2] = 40; B[0] = 255; B[1] = 70; B[2] = 150; return; }
  int v[3];
  for (int j = 0; j < 3; j++) { v[j] = (int)(rgb[j] * 255.0f + 0.5f); v[j] = v[j] < 0 ? 0 : (v[j] > 255 ? 255 : v[j]); A[j] = (uint8_t)v[j]; }
  int hi = 0, lo = 0;
  for (int j = 1; j < 3; j++) { if (v[j] > v[hi]) hi = j; if (v[j] < v[lo]) lo = j; }
  const int span = v[hi] - v[lo];
  if (span < 20) { B[0] = (uint8_t)(v[0] * 140 / 255); B[1] = (uint8_t)(v[1] * 180 / 255); B[2] = (uint8_t)v[2]; return; }   // white: a cool second
  // the hue in degrees, from whole numbers
  const int next = (hi + 1) % 3, prev = (hi + 2) % 3;
  int deg = hi * 120 + (v[next] - v[prev]) * 60 / span;
  if (deg < 0) deg += 360;
  live::hsl((float)(deg + 40), 0.95f, 0.53f, B);
}

// A held show effect's cue. `q`: where the beat is, 1024 a beat (from the music or the clock).
inline void heldCue(const Entry& e, const uint8_t A[3], const uint8_t B[3], int64_t q, live::LiveCue& c) {
  c = live::LiveCue();
  c.seq = 1;
  c.cue.type = parade::FX;
  c.cue.effect = e.look.prog; c.cue.set = e.look.flags; c.cue.group = (uint8_t)(e.look.count << 4);
  c.cue.speed = (uint8_t)(e.look.beats * 4 > 255 ? 255 : e.look.beats * 4);
  c.cue.brightness = 255;
  for (int j = 0; j < 3; j++) { c.cue.color[j] = (char)A[j]; c.cue.color[3 + j] = (char)B[j]; }
  c.cue.color[6] = (char)e.look.width;
  // a build and a sunrise have a length: they go round every HELD_BARS bars
  const bool timed = e.look.prog == parade::BUILD || e.look.prog == parade::SUNRISE;
  c.lenQ = timed ? HELD_BARS * 4 * 1024 : 0;
  c.startQ = timed ? (int32_t)(q - q % c.lenQ) : 0;
}

}  // namespace livewire
