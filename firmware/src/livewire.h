// The music-driven show between sticks, and the show effects as effects of their own.
//
// The stick that listens (the group's leader) runs the listening engine and the director
// (src/ear.h, src/live.h). Once a beat, and at once when a drop lands or the sticks go dark, it
// tells the group what the director has decided: the cue that is running, the one that comes
// next, where the beat is on the shared clock and how the music feels. Every stick, the listening
// one included, draws from that (Wire). Nothing here touches hardware; test/live runs it.
//
// From 0.9.49 the show is Auto DJ (src/dj.h, src/djlooks.h): the message also says which family
// and variation of looks is on, how big, in which two colours and where the phrase began, and
// each kick, clap and hat goes out as it is heard ({t:"lk"}, {t:"le"}). A stick on an older
// firmware ignores what it does not know and draws the cue.
//
// The effect ids this adds to the scene's `effect` (11 characters at most, model.h):
//   live        the music-driven show: needs the microphone (the scene's `audio`)
//   s-<name>    one show effect, held: s-helix, s-rain, ... (LIBRARY below). With the microphone
//               on it runs on the music's beat, kicks and levels; without, at 120 beats a minute
//               times the scene's speed. Its colours are the scene's colour and a neighbour.
#pragma once
#include <ArduinoJson.h>

#include "live.h"
#include "djlooks.h"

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
  // Auto DJ's looks (src/djlooks.h); `looks` false when the listening stick's firmware has none
  bool looks = false, land = false, flashed = false;
  uint8_t scene = 0, tier = 0, family = 0, var = 0;
  uint32_t anchor = 0;        // the beat the phrase began on
  uint32_t flashClock = 0;    // when the whole line last flashed, on the shared clock
  uint8_t A[3] = {0, 0, 0}, B[3] = {0, 0, 0};
  uint16_t kickN = 0;         // the count of the kick at kickClock
};

// The kicks, claps and hats the looks answer, newest first, each with when it was (shared clock),
// how strong (0..255) and its count, which every stick of the group has the same.
struct Hits {
  static const int KEEP = 6;
  uint32_t clock[KEEP] = {0}; uint8_t level[KEEP] = {0}; uint16_t n[KEEP] = {0};
  int have = 0;
  void push(uint32_t c, uint8_t l, uint16_t count) {
    if (have && n[0] == count) return;                               // the same one, heard twice
    for (int i = KEEP - 1; i > 0; i--) { clock[i] = clock[i - 1]; level[i] = level[i - 1]; n[i] = n[i - 1]; }
    clock[0] = c; level[0] = l; n[0] = count;
    if (have < KEEP) have++;
  }
  void into(djlooks::Ring& r, uint32_t now, double t) const {
    for (int i = 0; i < have; i++) { r.e[i].t = t - (double)(int32_t)(now - clock[i]); r.e[i].lvl = level[i] / 255.0f; r.e[i].n = n[i]; }
    r.count = have;
  }
};
enum { HIT_KICK = 0, HIT_CLAP = 1, HIT_HAT = 2, HIT_KINDS = 3 };

// Which hits the coming beat will have, told before it falls. A hit that is only shown once it
// has been heard is late: by the time it takes to hear it, to tell the group and to light the
// strip. Music repeats, so while the tempo is held the listening stick says ahead of each beat
// what the beat a bar earlier had, and the hit is drawn on the beat. What the music does off that
// pattern is still shown as it is heard (src/liveplay.cpp).
struct Ahead {
  static const int BARS = 8;                 // beats remembered
  float kick[BARS] = {0}, snare[BARS] = {0}, hat[BARS] = {0};
  bool known[BARS] = {false};
  void heard(uint32_t beat, float k, float s, float h) { const int i = beat % BARS; kick[i] = k; snare[i] = s; hat[i] = h; known[i] = true; }
  void forget() { for (int i = 0; i < BARS; i++) known[i] = false; }
  bool was(uint32_t beat) const { return known[beat % BARS]; }
  // the beat has its kick if the beat two before had one (or, when that is not known, this place in the bar)
  bool kickOn(uint32_t beat) const {
    const bool barAgo = was(beat - 4) && kick[(beat - 4) % BARS] > 0.3f, before = was(beat - 2) && kick[(beat - 2) % BARS] > 0.3f;
    if (!was(beat - 4) && !was(beat - 2)) return true;
    return was(beat - 2) ? before : barAgo;                   // when the kick stops, the telling stops two beats on
  }
  // a clap or snare: this place in the bar had a clear rise in the middle part a bar ago, clearer than the beat after it
  bool clapOn(uint32_t beat) const {
    if (!was(beat - 4) || !was(beat - 3)) return false;
    const float s = snare[(beat - 4) % BARS];
    return s > 0.4f && s > 1.3f * snare[(beat - 3) % BARS];
  }
  // a hat between the beats: the last beat had a rise in the high part
  bool hatAfter(uint32_t beat) const { return was(beat - 1) && hat[(beat - 1) % BARS] > 0.2f; }
};
// The kicks told lately. A kick is told a beat ahead, so when it is then heard, the newest one
// told is already the next beat's, and a kick off the beat may have been told in between: the one
// heard is compared with the last six. (0.9.49 kept two. One kick off the beat pushed the right
// one out, the kick on the next beat was then told twice, which pushed the next one out too, and
// so on: about one kick in four was a double.)
struct Told {
  static const int KEEP = 6;
  uint32_t at[KEEP] = {0};
  int n = 0;
  void add(uint32_t clock) { for (int i = KEEP - 1; i > 0; i--) at[i] = at[i - 1]; at[0] = clock; if (n < KEEP) n++; }
  bool near(uint32_t clock, uint32_t gap) const {
    for (int i = 0; i < n; i++) { const int32_t d = (int32_t)(clock - at[i]); if ((uint32_t)(d < 0 ? -d : d) < gap) return true; }
    return false;
  }
};
const int AHEAD_MS = 30;                     // a told hit is shown this much before the beat: a frame and the strip's own time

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
  if (w.looks) {
    JsonArray z = m["z"].to<JsonArray>();
    z.add(w.scene); z.add(w.land ? 3 : w.tier); z.add(w.family); z.add(w.var); z.add(w.anchor);
    for (int j = 0; j < 3; j++) z.add(w.A[j]);
    for (int j = 0; j < 3; j++) z.add(w.B[j]);
    z.add(w.kickN);
    if (w.flashed) z.add(w.flashClock);
  }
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
  JsonArrayConst z = m["z"].as<JsonArrayConst>();
  if (z.size() >= 12) {
    const int scene = z[0] | 0, tier = z[1] | 0, family = z[2] | 0, var = z[3] | 0;
    if (scene >= 0 && scene <= 2 && tier >= 0 && tier <= 3 && family >= 0 && family < djlooks::FAMILY_COUNT && var >= 0 && var < 6) {
      in.looks = true;
      in.scene = (uint8_t)scene; in.land = tier == 3; in.tier = (uint8_t)(tier == 3 ? 2 : tier); in.family = (uint8_t)family; in.var = (uint8_t)var;
      in.anchor = z[4] | 0u;
      for (int j = 0; j < 3; j++) { in.A[j] = (uint8_t)(z[5 + j] | 0); in.B[j] = (uint8_t)(z[8 + j] | 0); }
      in.kickN = (uint16_t)(z[11] | 0);
      in.flashed = z.size() >= 13;
      in.flashClock = z[12] | 0u;
    }
  }
  in.valid = true;
  w = in;
  return true;
}
// A kick between beats: {t:"lk", c: clock, l: level}
inline void kickIn(JsonObjectConst m, Wire& w) { w.kickClock = m["c"] | w.kickClock; w.kick = m["l"] | w.kick; w.kickN = m["n"] | w.kickN; }

// What Auto DJ's looks are drawn from, at shared-clock time `clock`.
inline void stageAt(const Wire& w, const Hits hits[HIT_KINDS], uint32_t clock, djlooks::Stage& s) {
  s = djlooks::Stage();
  s.t = (double)clock;
  s.beatMs = w.periodMs;
  s.bp = (double)w.beat + (double)(int32_t)(clock - w.beatClock) / w.periodMs;
  s.anchor = (double)w.anchor;
  s.scene = w.scene; s.tier = w.tier; s.land = w.land; s.family = w.family; s.var = w.var; s.dark = w.dark;
  s.drive = w.drive / 255.0f; s.bass = w.bass / 255.0f; s.high = w.high / 255.0f; s.loud = w.loud / 255.0f;
  for (int j = 0; j < 3; j++) { s.A[j] = w.A[j] / 255.0f; s.B[j] = w.B[j] / 255.0f; }
  hits[HIT_KICK].into(s.kick, clock, s.t); hits[HIT_CLAP].into(s.clap, clock, s.t); hits[HIT_HAT].into(s.hat, clock, s.t);
  s.flashT = w.flashed ? s.t - (double)(int32_t)(clock - w.flashClock) : -1e9;
}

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
