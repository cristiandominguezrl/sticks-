#include "paradeplay.h"

#include <Arduino.h>
#include <new>

#include "effects.h"
#include "lights.h"
#include "parade_data.h"
#include "songstore.h"
#include "state.h"

// The songs baked into this firmware are one of two sets (PARADE_SET at build time, see
// firmware/parade/README.md): the cue shows, or the Composer scores. Only a set with score2 songs
// in it (PARADE_SCORE2, from src/parade_data.h) has src/score2.h and what belongs to it here.
// STICK_SONG_PLAYER (platformio.ini): the score2 player is part of the firmware whatever songs it
// holds, so a score2 song put into the stick's own storage (songstore.h) plays.
#if defined(STICK_SONG_PLAYER) && STICK_SONG_PLAYER && !PARADE_SCORE2
#undef PARADE_SCORE2
#define PARADE_SCORE2 1
// internal RAM has no room for the player's loops beside the effects' (they overflow it by 11 KB
// in 0.9.47): here they run from flash. A build with score2 songs baked in keeps them in RAM.
#ifndef S2_FLASH
#define S2_FLASH 1
#endif
#endif
#if PARADE_SCORE2
#include "score2.h"
#endif

namespace parade {

// The songs in use: the ones in the stick's own storage when there are any (songstore.h), else the
// ones built into this firmware (src/parade_data.h).
static const Song* songList = SONGS;
static int songN = SONG_COUNT;

#if PARADE_SCORE2
// A score2 song (Song::pack, src/score2.h) is drawn at this brightness, as a show effect at full is.
static const float SCORE2_BRIGHTNESS = 1.0f;
#endif

static State st;                 // guarded by the state lock
static volatile bool changed = false;
static uint32_t stoppedAt = 0;   // a stop is passed on for a while, then not any more
static const uint32_t RESEND_MS = 3000;
static const uint32_t STOP_RESEND_MS = 12000;

void loadSongs() {
  songstore::begin(PARADE_SCORE2 != 0);
  if (songstore::stored()) { songList = songstore::songs(); songN = songstore::count(); }
}

bool busy(uint32_t now) { return active(now) || st.playing; }
int songCount() { return songN; }

static int songIndex(const char* id) {
  if (!id || !id[0]) return -1;
  for (int i = 0; i < songN; i++) if (!strcmp(songList[i].id, id)) return i;
  return -1;
}

// Where this stick stands in the line of lit sticks, 1..n: the order cues travel in.
static void position(int* pos, int* n) {
  int gn = max(1, state::sticks.lit());
  *n = gn;
  *pos = (int)floorf(state::sticks.place() * (gn - 1) + 0.5f) + 1;
}

static void relay(uint32_t now) {
  JsonDocument cmd;
  cmd["t"] = "shows";
  cmd["e"] = st.epoch;
  cmd["s"] = st.song >= 0 ? songList[st.song].id : "";
  cmd["a"] = st.anchor;
  cmd["p"] = st.playing ? 1 : 0;
#if PARADE_SCORE2
  // the song this one took over from (State::from): its id, its anchor, the clock at the change.
  // Only score2 songs use it; a firmware with the cue shows sends the state as it always did.
  if (st.from >= 0 && st.from < songN) { cmd["f"] = songList[st.from].id; cmd["fa"] = st.fromAnchor; cmd["x"] = st.switched; }
#endif
  state::sticks.sendCommand(cmd.as<JsonObjectConst>(), now);
}

static void set(const State& s, uint32_t now) {
  bool wasPlaying = st.playing;
  st = s;
  if (wasPlaying && !st.playing) stoppedAt = now | 1;
  changed = true;
}

bool phoneStart(const char* id, int32_t posMs, int32_t leadMs, uint32_t now) {
  int song = songIndex(id);
  if (song < 0) return false;
  uint32_t clock = state::sticks.clock(now);
  set(start(st, (int16_t)song, anchorFor(clock, posMs, leadMs), clock / 1000, clock), now);
  relay(now);
  return true;
}

static void clearPads();

void phoneStop(uint32_t now) {
  clearPads();
  set(stop(st, state::sticks.clock(now) / 1000), now);
  relay(now);
}

void fromStick(JsonObjectConst m) {
  State in;
  in.epoch = m["e"] | 0u;
  in.song = (int16_t)songIndex(m["s"] | "");
  in.anchor = m["a"] | 0u;
  in.playing = (m["p"] | 0) != 0 && in.song >= 0;
  in.from = (int16_t)songIndex(m["f"] | "");
  in.fromAnchor = m["fa"] | 0u;
  in.switched = m["x"] | 0u;
  bool wasPlaying = st.playing;
  if (adopt(st, in)) {
    if (!st.playing) clearPads();
    changed = true;
    if (wasPlaying && !st.playing) stoppedAt = millis() | 1;
  }
}

bool active(uint32_t now) {
  if (!st.playing || st.song < 0) return false;
  int32_t t = songTime(st, state::sticks.clock(now));
  return t <= (int32_t)songList[st.song].durationMs;
}

#if PARADE_SCORE2
// ---------- score2 songs ----------
//
// frame() says which song, where in it and for which stick (s2); the picture is worked out once
// for each frame() (score2::render, a pure function of those) and handed to the strip as frame
// values: the strip shows a value v as light v * v, so a pixel is the square root of its light.
// lights.cpp takes the whole picture in one go (fxFill); while the show effect fades in or out
// against another effect it is asked pixel by pixel like any other effect (fxPrep, fxPixel).
// For a second after the phone has changed the song the old song's picture is mixed in, on the
// shared clock, so every stick is at the same point of the change.

static int8_t* packState = nullptr;   // one for each song in use, on the heap: static memory is full   // 0: not looked at, 1: good, -1: refused
static bool packOk(int song) {
  if (song < 0 || song >= songN || !songList[song].pack) return false;
  if (!packState && !(packState = (int8_t*)calloc(songN, 1))) return false;
  if (!packState[song]) packState[song] = score2::check(songList[song].pack, songList[song].packSize) ? 1 : -1;
  return packState[song] > 0;
}

static struct {
  bool on = false;           // the show effect is a score2 song's picture (also while it fades out)
  int song = -1, from = -1;  // from: the song before, when it is a score2 song too
  int32_t t = 0, fromT = 0;  // song time of each at the frame asked
  int32_t mix = score2::ONE; // how far the change from `from` to `song` is, 0..65536
  int pos = 1, n = 1;
  uint32_t frame = 0;        // counts the frames asked: a picture is worked out once for each
} s2;
static struct { int32_t* acc = nullptr; uint16_t* field = nullptr; uint16_t* out = nullptr; uint16_t* old = nullptr; int pixels = 0; } s2buf;
// the picture in s2buf.out, and the old song's in s2buf.old: which frame, song and size they are
static struct { bool valid = false; uint32_t frame = 0; int song = -1, pixels = 0, oldSong = -1; } s2drawn;
// the song's and the song before's: each keeps its own palette and places. On the heap, taken
// with the first picture (s2Room): 10 KB that a stick which plays no such song keeps free.
static score2::Work* s2works = nullptr;
#define s2work (s2works[0])
#define s2workOld (s2works[1])
static score2::Load s2load;

// How long the pictures take (the last second, and the worst frame since the song was started),
// for /api/system. Once a second the mean a frame also decides whether less is drawn (score2::Load):
// never a single frame, so sticks side by side do not come to draw different pictures.
static struct {
  uint32_t frameUs = 0, framePics = 0;                 // the frame being drawn
  uint32_t sum = 0, frames = 0, pics = 0, worst = 0, since = 0;   // the second being counted
  volatile uint32_t meanUs = 0, maxUs = 0, oneUs = 0, peakUs = 0, level = 0, shown = 0;
  int song = -1;
} s2time;

static void s2Count(uint32_t now) {
  if (s2time.framePics) {
    s2time.sum += s2time.frameUs; s2time.frames++; s2time.pics += s2time.framePics;
    if (s2time.frameUs > s2time.worst) s2time.worst = s2time.frameUs;
    if (s2time.frameUs > s2time.peakUs) s2time.peakUs = s2time.frameUs;
  }
  s2time.frameUs = 0; s2time.framePics = 0;
  if (now - s2time.since < 1000) return;
  s2time.meanUs = s2time.frames ? s2time.sum / s2time.frames : 0;
  s2time.oneUs = s2time.pics ? s2time.sum / s2time.pics : 0;
  s2time.maxUs = s2time.worst;
  if (s2time.frames >= 20) score2::loadStep(s2load, s2time.meanUs, now);   // a second of frames, not the odd one
  s2time.level = s2load.level;
  s2time.shown = s2time.frames ? now | 1 : 0;
  s2time.sum = 0; s2time.frames = 0; s2time.pics = 0; s2time.worst = 0; s2time.since = now;
}

static bool s2Room(int pixels) {
  if (!s2works && !(s2works = new (std::nothrow) score2::Work[2])) return false;
  if (s2buf.pixels == pixels && s2buf.acc) return true;
  free(s2buf.acc); free(s2buf.field); free(s2buf.out); free(s2buf.old);
  s2buf.acc = (int32_t*)malloc(sizeof(int32_t) * pixels * 3);
  s2buf.field = (uint16_t*)malloc(sizeof(uint16_t) * pixels);
  s2buf.out = (uint16_t*)calloc(pixels * 3, sizeof(uint16_t));
  s2buf.old = (uint16_t*)malloc(sizeof(uint16_t) * pixels * 3);
  s2drawn.valid = false;
  if (!s2buf.acc || !s2buf.field || !s2buf.out || !s2buf.old) {
    free(s2buf.acc); free(s2buf.field); free(s2buf.out); free(s2buf.old);
    s2buf.acc = nullptr; s2buf.field = nullptr; s2buf.out = nullptr; s2buf.old = nullptr; s2buf.pixels = 0;
    return false;
  }
  s2buf.pixels = pixels;
  return true;
}

static score2::Pack packOf(int song, int from) {
  score2::Pack P;
  P.p = songList[song].pack;
  if (from >= 0) { score2::Pack F; F.p = songList[from].pack; P.cameFrom = F.palette(); }
  return P;
}

// The picture of the frame last asked with frame(), into s2buf.out: worked out once, whatever
// instant within the frame it is asked for again.
static void s2Prep(float tSec, int pixels) {
  if (pixels < 1 || s2.song < 0 || !s2Room(pixels)) return;
  if (s2drawn.valid && s2drawn.frame == s2.frame && s2drawn.song == s2.song && s2drawn.pixels == pixels) return;
  // tSec is the frame's own song time: the instant the strip will show it. While the picture
  // fades out under another effect its time is not the song's: the last picture stays.
  const float d = (tSec - s2.t / 1000.0f) * 1000.0f;
  const int32_t off = d > -200.0f && d < 200.0f ? (int32_t)lroundf(d) : 0;
  const uint32_t t0 = micros();
  s2work.acc = s2workOld.acc = s2buf.acc;
  s2work.field = s2workOld.field = s2buf.field;
  s2work.skip = s2workOld.skip = score2::skipFor(s2load.level);
  // the stick's own body, for layers placed by true height and dotted ones
  score2::bodyOf(pixels, s2work);
  score2::bodyOf(pixels, s2workOld);
  {
    // sizes set on this stick (the app's Align screen) win over the guess from its LEDs
    const model::Body b = state::me.body();
    if (b.set) { s2work.botMm = s2workOld.botMm = b.firstMm; s2work.lenMm = s2workOld.lenMm = b.litMm; }
  }
  score2::render(packOf(s2.song, s2.from), s2.pos, s2.n, pixels, s2.t + off, s2work, s2buf.out);
  if (s2.from >= 0 && s2.mix < score2::ONE) {
    // The song before, carried on at its own time and in its own colours, fading out. Its picture
    // is worked out every second frame (it is on its way out, and two songs a frame for a second
    // is the dearest moment there is); a song that had run out is dark.
    if (s2drawn.oldSong != s2.from || !s2drawn.valid || (s2.frame & 1)) {
      if (!score2::render(packOf(s2.from, -1), s2.pos, s2.n, pixels, s2.fromT + off, s2workOld, s2buf.old)) memset(s2buf.old, 0, sizeof(uint16_t) * pixels * 3);
      s2drawn.oldSong = s2.from;
    }
    score2::crossfade(s2buf.out, s2buf.old, pixels * 3, s2.mix);
  } else {
    s2drawn.oldSong = -1;
  }
  s2time.frameUs += micros() - t0; s2time.framePics++;
  s2drawn.valid = true; s2drawn.frame = s2.frame; s2drawn.song = s2.song; s2drawn.pixels = pixels;
}

// Light (0..65535) as the frame value the strip squares again, times the brightness: the quick
// square root of src/effects.h (fx::approx::sqrt), here so it is part of this loop in internal
// RAM. Returns the light of the picture at full brightness, as compose::paintEffect does.
S2_INL float valueOf(uint32_t lin) {
  const float x = lin * (1.0f / 65535.0f);
  uint32_t u;
  memcpy(&u, &x, sizeof u);
  u = 0x5f3759dfu - (u >> 1);
  float y;
  memcpy(&y, &u, sizeof y);
  const float h = 0.5f * x;
  y = y * (1.5f - h * y * y);
  y = y * (1.5f - h * y * y);
  y = y * (1.5f - h * y * y);
  return x * y;
}
S2_HOT float s2Fill(const uint16_t* lin, int count, float gain, float* out) {
  uint32_t sum = 0;
  for (int i = 0; i < count; i++) {
    const uint32_t c = lin[i];
    sum += c;
    out[i] = c ? valueOf(c) * gain : 0.0f;
  }
  return sum * (1.0f / 65535.0f);
}

bool fxWhole() { return s2.on; }

float fxFill(float tSec, int pixels, float gain, float* out) {
  s2Prep(tSec, pixels);
  if (!s2buf.out || s2buf.pixels != pixels) { for (int i = 0; i < pixels * 3; i++) out[i] = 0; return 0; }
  return s2Fill(s2buf.out, pixels * 3, gain, out);
}
#else
// the cue shows: no picture comes whole, every effect is painted pixel by pixel and blurred as ever
bool fxWhole() { return false; }
float fxFill(float, int pixels, float, float* out) { for (int i = 0; i < pixels * 3; i++) out[i] = 0; return 0; }
#endif

bool songJson(int i, JsonObject s) {
  if (i < 0 || i >= songN) return false;
  s["id"] = songList[i].id;
  s["title"] = songList[i].title;
  s["durationMs"] = songList[i].durationMs;
  return true;
}

void json(JsonObject o, uint32_t now) {
  JsonArray list = o["songs"].to<JsonArray>();
  for (int i = 0; i < songN; i++) songJson(i, list.add<JsonObject>());
  jsonHead(o, now);
}

void jsonHead(JsonObject o, uint32_t now) {
  if (st.song >= 0) o["song"] = songList[st.song].id; else o["song"] = nullptr;
  o["playing"] = active(now);
  o["anchor"] = st.anchor;
  o["clock"] = state::sticks.clock(now);
  o["epoch"] = st.epoch;
  o["set"] = songstore::stored() ? songstore::setName() : PARADE_SET_NAME;   // which set: "cue" or "composer"
  songstore::json(o);           // whether the songs are the stick's own (stored) or the firmware's
#if PARADE_SCORE2
  // a score2 song's pictures in the last second: microseconds a frame (mean, worst), one picture,
  // the worst frame since the song was started, and how much is being left out (0: nothing)
  const uint32_t shown = s2time.shown;
  if (shown && now - shown < 3000) {
    o["renderUs"] = s2time.meanUs;
    o["renderMaxUs"] = s2time.maxUs;
    o["renderOneUs"] = s2time.oneUs;
    o["renderPeakUs"] = s2time.peakUs;
    o["renderLevel"] = s2time.level;
  }
#endif
  // the effects a phone may play by hand ({t:"hit"}); the page draws its buttons from this
  JsonArray hits = o["hits"].to<JsonArray>();
  for (int i = 0; i < HERO_COUNT; i++) {
    JsonObject h = hits.add<JsonObject>();
    h["id"] = HEROES[i].id;
    h["title"] = HEROES[i].title;
    h["hold"] = HEROES[i].hold;
  }
}

static BeatCursor beats;
static bool fxLive = false;      // the last frame() showed a show effect: its colours are the heroes' too

// the show effect of the last frame(): which cue, for which stick, at what song time
static struct { const Song* song; const Cue* cue; int32_t at, end, t; int pos, n; } fxNow = {nullptr, nullptr, 0, 0, 0, 1, 1};
static ShowCursor fxCursor;
static ShowFrame fxFrame;

void fxPrep(float tSec, int pixels) {
#if PARADE_SCORE2
  if (s2.on) { s2Prep(tSec, pixels); return; }
#endif
  if (!fxNow.cue || !fxNow.song) { fxFrame = ShowFrame(); return; }
  // tSec is the frame's own song time, or a sub-frame instant near it (a long stick's blur). While
  // the show effect fades out under another effect its time is not the song's: the last picture stays.
  float d = (tSec - fxNow.t / 1000.0f) * 1000.0f;
  int32_t t = fxNow.t + (d > -200.0f && d < 200.0f ? (int32_t)lroundf(d) : 0);
  showPrep(*fxNow.song, *fxNow.cue, fxNow.at, fxNow.end, fxNow.pos, fxNow.n, pixels, t, fxCursor, fxFrame);
}

void fxPixel(int i, int n, float out[3]) {
#if PARADE_SCORE2
  if (s2.on) {
    if (!s2buf.out || i < 0 || i >= s2buf.pixels) { out[0] = out[1] = out[2] = 0; return; }
    const uint16_t* c = s2buf.out + i * 3;
    out[0] = valueOf(c[0]); out[1] = valueOf(c[1]); out[2] = valueOf(c[2]);
    return;
  }
#endif
  showPixel(fxFrame, i, n, out);
}

// ---------- heroes ----------

static HeroState heroes;         // guarded by the state lock
static bool heroesLive = false;
static char padGroup[sizeof(state::me.group)] = {};

static void clearPads() {
  heroesLive = false;
  heroes = HeroState();
}

static void checkPadGroup() {
  if (strcmp(padGroup, state::me.group) == 0) return;
  clearPads();
  strlcpy(padGroup, state::me.group, sizeof(padGroup));
}

bool phoneHit(const char* fx, bool on, uint32_t now) {
  int kind = heroById(fx);
  if (kind < 0) return false;
  uint32_t at = state::sticks.clock(now) + (uint32_t)heroLead(kind);
  checkPadGroup();
  heroHit(heroes, kind, on, at);
  heroesLive = true;
  JsonDocument cmd;
  cmd["t"] = "hits";
  cmd["k"] = HEROES[kind].id;
  cmd["at"] = at;
  if (HEROES[kind].hold) cmd["on"] = on ? 1 : 0;
  state::sticks.sendCommand(cmd.as<JsonObjectConst>(), now);
  return true;
}

void hitFromStick(JsonObjectConst m) {
  int kind = heroById(m["k"] | "");
  if (kind < 0 || !m["at"].is<uint32_t>()) return;
  uint32_t at = m["at"].as<uint32_t>();
  // a stamp far from this stick's clock is not a hit for now (a stick whose clock has not settled)
  int32_t d = (int32_t)(at - state::sticks.clock(millis()));
  if (d < -3000 || d > 3000) return;
  checkPadGroup();
  heroHit(heroes, kind, (m["on"] | 1) != 0, at);
  heroesLive = true;
}

bool heroView(uint32_t atMs, HeroView* out) {
  if (heroesLive) checkPadGroup();
  if (!heroesLive) return false;
  int pos, n;
  position(&pos, &n);
  uint32_t clock = state::sticks.clock(atMs);
  if (!heroTidy(heroes, clock, n)) { heroesLive = false; return false; }
  out->state = heroes;
  out->clock = clock;
  out->pos = pos; out->n = n;
#if PARADE_SCORE2
  const bool song2 = s2.on && st.song >= 0 && st.song == s2.song;
#else
  const bool song2 = false;
#endif
  out->showColors = fxLive && (fxNow.cue || song2) && active(atMs);
  out->beat = NO_BEAT;
  if (active(atMs)) {   // the song's beat, for the heroes that go by it
    static BeatCursor heroBeats;
    static int heroBeatSong = -1;
    if (heroBeatSong != st.song) { heroBeats = BeatCursor(); heroBeatSong = st.song; }
    out->beat = beatQ(songList[st.song], heroBeats, songTime(st, clock));
  }
#if PARADE_SCORE2
  if (out->showColors && song2)   // a score2 song: two colours of its palette as it is now
    score2::twoColors(packOf(s2.song, s2.from), songTime(st, clock), out->a, out->b);
  else
#endif
  if (out->showColors)
    for (int j = 0; j < 3; j++) { out->a[j] = (uint8_t)fxNow.cue->color[j]; out->b[j] = (uint8_t)fxNow.cue->color[3 + j]; }
  return true;
}

bool frame(uint32_t atMs, Frame* out) {
#if PARADE_SCORE2
  s2Count(millis());
#endif
  if (!active(atMs)) { fxLive = false; return false; }
  const Song& s = songList[st.song];
  const uint32_t clock = state::sticks.clock(atMs);
  int32_t t = songTime(st, clock);
  int pos, n;
  position(&pos, &n);
  Look base;
  const fx::Effect* e = fx::byId(state::effectId());
  base.effect = e ? (uint8_t)(e - fx::EFFECTS) : 0;
  strlcpy(base.color, state::colorId(), sizeof(base.color));
  base.brightness = state::brightness();
  base.speed = state::speed();
#if PARADE_SCORE2
  if (s.pack) {
    // a score2 song: the whole song is one show effect. A pack that does not check out is not
    // drawn: the stick keeps its scene, with the song's beats.
    out->look = base;
    out->look.started = packOk(st.song);
    if (out->look.started) {
      out->look.fx = true; out->look.cue = nullptr; out->look.brightness = SCORE2_BRIGHTNESS;
      out->look.at = 0; out->look.end = (int32_t)s.durationMs;
      if (s2time.song != st.song) { s2time.song = st.song; s2time.peakUs = 0; }
      s2.on = true; s2.song = st.song; s2.t = t; s2.pos = pos; s2.n = n;
      s2.frame++;
      s2.from = st.from != st.song && packOk(st.from) ? st.from : -1;
      s2.fromT = (int32_t)(clock - st.fromAnchor);
      // a stick whose clock is a few ms behind the one that made the change is at its start;
      // a change that is not within the last second on this stick's clock is over
      const int32_t since = (int32_t)(clock - st.switched);
      s2.mix = s2.from < 0 || since < -200 ? score2::ONE : score2::switchMix(since < 0 ? 0u : (uint32_t)since);
    }
  } else
#endif
  {
    out->look = resolve(s, pos, n, t, base);
  }
  out->t = t;
  fxLive = out->look.fx;
  if (out->look.fx && !s.pack) {
#if PARADE_SCORE2
    s2.on = false;
#endif
    fxNow.song = &s; fxNow.cue = out->look.cue; fxNow.at = out->look.at; fxNow.end = out->look.end;
    fxNow.t = t; fxNow.pos = pos; fxNow.n = n;
  }
  static int beatSong = -1;
  if (beatSong != st.song) { beats = BeatCursor(); beatSong = st.song; }
  out->bn = beatsAt(s, beats, t, out->ages);
  return true;
}

static CueCursor cues;

void loop() {
  uint32_t now = millis();
  state::lock();
  bool on = active(now);
  uint32_t clock = state::sticks.clock(now);
  int32_t t = songTime(st, clock);
  int song = st.song;
  int pos = 1, n = 1;
  if (on) position(&pos, &n);
  // pass the state on about every 3 s, each stick at its own moment within the 3 s
  static uint32_t lastWindow = 0;
  uint32_t window = (clock - (uint32_t)state::me.slot * 331u) / RESEND_MS;
  bool stopping = !st.playing && stoppedAt && now - stoppedAt < STOP_RESEND_MS;
  if (window != lastWindow) {
    lastWindow = window;
    if ((st.playing && on) || stopping) relay(now);
  }
  state::unlock();

#if PARADE_SCORE2
  // The score2 packs are looked over (score2::check) one a pass after the start, so the frame
  // that first draws a song does not wait for it: the longest takes some milliseconds.
  static int looked = 0;
  if (looked < songN) packOk(looked++);
#endif

  static int cueSong = -1;
  if (!on || song != cueSong) { cues = CueCursor(); cueSong = on ? song : -1; }
  if (!on) return;
  int32_t at;
  int kind;
  while ((kind = nextCue(songList[song], cues, pos, n, t, &at)) >= 0) lights::cue(kind, -(t - at));
}

bool takeChanged() { bool v = changed; changed = false; return v; }

}  // namespace parade
