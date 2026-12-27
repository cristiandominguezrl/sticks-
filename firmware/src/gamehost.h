// The stick that runs a game for the others when no computer does (AIL-325).
//
// Phones talk to it through the app's own connection, in the words the app's Games tab already
// speaks with the Sticks! Games program (games/server/room.js): hello, sit, mode, start, tap, slide,
// tut, leave, seen; welcome, state, boards, cue, fb, note. So the tab is the same with or without a
// computer. What is here is the small room that program has: who is here, the table, a tutorial per
// guest, the round, the result, tonight's scores and the house records. Five games: Puff, Stick the
// Landing, Up and Over, Baton and Bonfire.
//
// No hardware in this file. The firmware (src/gameplay.cpp) and the tests (test/games) give it a
// way to send text to a phone, a lane to a stick, the line of sticks, and a place to keep records.
#pragma once
#include <ArduinoJson.h>
#include <stdio.h>
#include <stdlib.h>
#include <new>

#include "gamecore.h"
#include "gamemore.h"

namespace gamehost {

using namespace gamecore;

const int MAX_GUESTS = 8, MAX_SEATS = 8, MAX_LINE = 12, MINI_CELLS = 48, MINI_PX = 240, TONIGHT = 8;
const size_t TEXT_BYTES = 6144;        // the longest message to a phone (the welcome, with every game's words)
const uint32_t AWAY_MS = 7000, SEAT_HOLD_MS = 20000, ROUND_HOLD_MS = 8000, TABLE_IDLE_MS = 120000, TUT_IDLE_MS = 120000;
const uint32_t READY_MS = 1600, WIN_MS = 3200, LANE_EVERY_MS = 20, STATE_EVERY_MS = 250, MINI_EVERY_MS = 66, LINE_EVERY_MS = 2000;

// The games, in the order the Games tab lists them. A game has two boards: its own, and a second
// one for the mode that is scored another way (pairs; two fires).
enum Game : uint8_t { PUFF, LANDING, UPANDOVER, BATON, BONFIRE, NGAMES };
struct ModeDef { const char* id; const char* label; uint8_t min, max; bool team; uint8_t board; };
struct GameDef {
  const char* id; const char* name;
  bool row;                              // played on the whole home group at once, not a stick a player
  bool slide;                            // the phone sends a height, not taps
  uint8_t nmodes;
  ModeDef modes[3];
};
static const GameDef GAMES[NGAMES] = {
  {"puff", "Puff", false, false, 3, {{"solo", "Solo", 1, 1, false, 0}, {"versus", "Versus", 2, 2, false, 0}, {"coop", "Together", 2, 2, true, 1}}},
  {"landing", "Stick the Landing", false, false, 3, {{"solo", "Solo", 1, 1, false, 0}, {"versus", "Versus", 2, 2, false, 0}, {"coop", "Together", 2, 2, true, 1}}},
  {"upandover", "Up and Over", true, false, 3, {{"solo", "Time trial", 1, 1, false, 0}, {"versus", "Race", 2, 2, false, 0}, {"coop", "Together", 2, 2, true, 1}}},
  {"baton", "Baton", false, true, 3, {{"solo", "Solo", 1, 1, false, 0}, {"versus", "Versus", 2, 2, false, 0}, {"coop", "Duet", 2, 2, true, 1}}},
  {"bonfire", "Bonfire", true, false, 2, {{"room", "Everyone", 1, MAX_SEATS, true, 0}, {"sides", "Two fires", 2, MAX_SEATS, true, 1}, {"", "", 0, 0, false, 0}}},
};
const int NBOARDS = NGAMES * 2;
static const char* const BOARDS[NBOARDS] = {"puff", "puff-pairs", "landing", "landing-pairs", "upandover", "upandover-pairs", "baton", "baton-pairs", "bonfire", "bonfire-sides"};
static const char* const BOARD_LABELS[NBOARDS] = {"", "Pairs", "", "Pairs", "", "Pairs", "", "Pairs", "", "Two fires"};

// One game being played: a round, or a tutorial. Only the game in play has its state made.
struct Sim {
  uint8_t game = PUFF;
  puff::State* p = nullptr;
  landing::State* l = nullptr;
  upandover::State* u = nullptr;
  baton::State* b = nullptr;
  bonfire::State* f = nullptr;
  Sim() {}
  Sim(const Sim&) = delete;
  Sim& operator=(const Sim&) = delete;
  ~Sim() { drop(); }
  void drop() { delete p; delete l; delete u; delete b; delete f; p = nullptr; l = nullptr; u = nullptr; b = nullptr; f = nullptr; }
  bool made() const { return game == PUFF ? !!p : game == LANDING ? !!l : game == UPANDOVER ? !!u : game == BATON ? !!b : !!f; }
  int tick() const { return !made() ? 0 : game == PUFF ? p->tick : game == LANDING ? l->tick : game == UPANDOVER ? u->tick : game == BATON ? b->tick : f->tick; }
  uint8_t phase() const { return !made() ? (uint8_t)puff::DONE : game == PUFF ? p->phase : game == LANDING ? l->phase : game == UPANDOVER ? u->phase : game == BATON ? b->phase : f->phase; }
  bool done() const { return phase() == puff::DONE; }
  int score(int player) const {
    if (!made()) return 0;
    switch (game) {
      case PUFF: return puff::scoreOf(*p, player);
      case LANDING: return landing::scoreOf(*l, player);
      case UPANDOVER: return upandover::scoreOf(*u, player);
      case BATON: return baton::scoreOf(*b, player);
      default: return bonfire::scoreOf(*f, player);
    }
  }
  // the player who won a round between two, or -1
  int winner() const {
    if (!made()) return -1;
    switch (game) {
      case PUFF: return puff::winner(*p);
      case LANDING: return landing::winner(*l);
      case UPANDOVER: return upandover::winner(*u);
      case BATON: return baton::winner(*b);
      default: return -1;
    }
  }
  double left() const {
    if (!made()) return 0;
    switch (game) {
      case PUFF: return puff::leftOf(*p);
      case LANDING: return landing::leftOf(*l);
      case UPANDOVER: return upandover::leftOf(*u);
      case BATON: return baton::leftOf(*b);
      default: return bonfire::leftOf(*f);
    }
  }
  double length() const {
    if (!made()) return 0;
    switch (game) {
      case PUFF: return puff::lengthOf(*p);
      case LANDING: return landing::lengthOf(*l);
      case UPANDOVER: return upandover::lengthOf(*u);
      case BATON: return baton::lengthOf(*b);
      default: return bonfire::lengthOf(*f);
    }
  }
  float countLeft() const {
    if (!made()) return 1;
    double c = game == PUFF ? p->lenCountdown : game == LANDING ? l->lenCountdown : game == UPANDOVER ? u->lenCountdown : game == BATON ? b->lenCountdown : f->lenCountdown;
    int t = game == PUFF ? p->phaseTick : game == LANDING ? l->phaseTick : game == UPANDOVER ? u->phaseTick : game == BATON ? b->phaseTick : f->phaseTick;
    return (float)((c - floor(t / (double)HZ)) / c);
  }
  // A round with no warm-up, or a practice round that never ends. `sticks`: the row's length;
  // `players`: how many play (the games that need to know). False when there is no memory for it.
  bool create(uint8_t g, uint32_t seed, int mode, bool practice, int sticks, int players) {
    drop();
    game = g;
    const puff::Mode m = practice ? puff::SOLO : (puff::Mode)mode;
    switch (g) {
      case PUFF: p = new (std::nothrow) puff::State(); if (p) puff::create(*p, seed, m, practice, 0, -1, -1); break;
      case LANDING: l = new (std::nothrow) landing::State(); if (l) landing::create(*l, seed, m, practice, 0, -1); break;
      case UPANDOVER: u = new (std::nothrow) upandover::State(); if (u) upandover::create(*u, seed, m, practice, sticks, 0, -1, -1); break;
      case BATON: b = new (std::nothrow) baton::State(); if (b) baton::create(*b, seed, m, practice, 0, -1, -1); break;
      default: f = new (std::nothrow) bonfire::State(); if (f) bonfire::create(*f, seed, practice ? bonfire::ROOM : (bonfire::Mode)mode, practice, practice ? 1 : players, 0, -1, -1); break;
    }
    return made();
  }
};

// A stick a game can be played on. `home`: it is in the group the game is played in.
struct StickRef { char id[13]; uint16_t leds; char name[21]; bool home; };

struct Io {
  void* ctx;
  void (*toPhone)(void* ctx, int fd, const char* text, size_t len);
  void (*toStick)(void* ctx, const char* id, const uint8_t* packet, size_t len);
  // every stick that is on, the home group's first and marked. `group`: the group the table's
  // first player controls from their phone; empty, or a group with no stick on: the largest one
  int (*line)(void* ctx, const char* group, StickRef* out, int max);
  bool (*load)(void* ctx, const char* board, char* name, size_t size, int* score);
  void (*save)(void* ctx, const char* board, const char* name, int score);
};

struct Color { const char* id; uint8_t r, g, b; float rgb[3]; };

struct Result {
  bool on = false;
  uint8_t game = PUFF, mode = 0;
  int8_t won = -1;                       // 1 won, 0 lost, -1 neither
  char title[48] = "";
  int score = 0, nbars = 0, mine = 0;
  struct Bar { char name[64]; uint8_t colors[MAX_SEATS]; uint8_t ncolors; int score; } bars[2];
  bool record = false, better = false, hasOld = false, hasBest = false;
  char oldName[64] = "";
  int oldScore = 0, best = 0;
};

struct Guest {
  bool used = false;
  char token[13] = "", name[41] = "", group[9] = "";
  uint8_t color = 0;
  char pick[13] = "";                    // the stick this guest chose to play on; empty: the game chooses
  int fd = -1;
  uint32_t seen = 0;
  bool mini = false;
  Result result;
  // a tutorial: the game's own practice round, on one stick
  bool tut = false;
  Sim* tutSim = nullptr;
  uint32_t tutT0 = 0, tutAt = 0;
  int8_t tutStick = 0;
  uint8_t tutStep = 1, tutTaps = 0;
  bool tutDone = false;
  int tutTicks = 0;                      // what the tutorial counts: ticks (Puff, Baton) or how many (the others)
};

class Host {
 public:
  ~Host() { for (Guest& g : guests_) endTut(g); free(text_); }

  void begin(const Io& io, uint32_t seed) {
    io_ = io; rng_ = seed ? seed : 1;
    static const char* ids[6] = {"pink", "cyan", "lime", "orange", "violet", "yellow"};
    static const uint32_t hex[6] = {0xff2d95, 0x00c8ff, 0x7dff1a, 0xff7a00, 0x9b4dff, 0xffe100};
    for (int i = 0; i < 6; i++) {
      Color& c = colors_[i];
      c.id = ids[i]; c.r = hex[i] >> 16; c.g = (hex[i] >> 8) & 255; c.b = hex[i] & 255;
      float d[3] = {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f}, sum = 0;
      for (int j = 0; j < 3; j++) { d[j] *= d[j]; sum += d[j]; }
      float k = 1.3f / sum;                 // every party colour costs the same power
      for (int j = 0; j < 3; j++) c.rgb[j] = k < 1 ? d[j] * k : d[j];
    }
    for (int b = 0; b < NBOARDS; b++) {
      record_[b].name[0] = 0; record_[b].score = 0;
      if (io_.load) io_.load(io_.ctx, BOARDS[b], record_[b].name, sizeof(record_[b].name), &record_[b].score);
    }
    if (!text_) text_ = (char*)malloc(TEXT_BYTES);
    begun_ = text_ != nullptr;
  }

  // True while the sticks are the games': a table, a tutorial or a round.
  bool live() const {
    if (phase_ != IDLE || table_) return true;
    for (const Guest& g : guests_) if (g.used && g.tut) return true;
    return false;
  }

  // Stops everything at once (this stick no longer answers at sticks.local).
  void stop() { for (Guest& g : guests_) wipe(g); round_.drop(); table_ = false; phase_ = IDLE; nline_ = 0; nseats_ = nplayers_ = 0; }

  // The house records are kept by every stick: the host tells the others, and a stick that has a
  // better one tells the host. A record only ever goes up.
  bool recordAt(int b, const char** board, const char** name, int* score) const {
    if (b < 0 || b >= NBOARDS || !record_[b].name[0] || record_[b].score <= 0) return false;
    *board = BOARDS[b]; *name = record_[b].name; *score = record_[b].score;
    return true;
  }
  bool learn(const char* board, const char* name, int score) {
    for (int b = 0; b < NBOARDS; b++) {
      if (strcmp(BOARDS[b], board)) continue;
      if (!name[0] || score <= record_[b].score) return false;
      strlcpyLocal(record_[b].name, name, sizeof(record_[b].name));
      record_[b].score = score;
      if (io_.save) io_.save(io_.ctx, BOARDS[b], record_[b].name, record_[b].score);
      for (Guest& g : guests_) if (g.used && g.fd >= 0) sendBoards(g.fd);
      dirty_ = true;
      return true;
    }
    return false;
  }

  // ---------- a message from a phone ----------

  void message(int fd, JsonObjectConst m, uint32_t now) {
    if (!begun_) return;
    now_ = now;
    const char* t = m["t"] | "";
    Guest* g = byFd(fd);
    if (g) g->seen = now;
    if (!strcmp(t, "ping")) {
      JsonDocument d; d["t"] = "pong"; d["c"] = m["c"]; d["now"] = now;
      send(fd, d);
      return;
    }
    if (!strcmp(t, "hello")) { hello(fd, m); flush(true); return; }
    if (!g) return;
    if (!m["group"].isNull()) strlcpyLocal(g->group, m["group"] | "", sizeof(g->group));
    if (!strcmp(t, "mini")) { g->mini = m["on"] | false; return; }
    if (!strcmp(t, "me")) profile(*g, m);
    else if (!strcmp(t, "sit")) sit(*g, gameOf(m["game"] | ""));
    else if (!strcmp(t, "stand")) stand(*g);
    else if (!strcmp(t, "mode")) setMode(*g, m["id"] | "");
    else if (!strcmp(t, "pick")) pick(*g, m["stick"] | -1);
    else if (!strcmp(t, "start")) start(*g);
    else if (!strcmp(t, "tut")) tutorial(*g, gameOf(m["game"] | ""));
    else if (!strcmp(t, "tutend")) { if (g->tut) { endTut(*g); dirty_ = true; } }
    else if (!strcmp(t, "tap")) { tap(*g, m["at"] | 0.0); return; }
    else if (!strcmp(t, "slide")) { slide(*g, m["y"] | -1.0); return; }
    else if (!strcmp(t, "leave")) leave(*g);
    else if (!strcmp(t, "seen")) { if (g->result.on) { g->result.on = false; dirty_ = true; } }
    flush(false);
  }

  // ---------- time passes ----------

  void loop(uint32_t now) {
    if (!begun_) return;
    now_ = now;
    sweep();
    if (live() && (now - lineAt_ >= LINE_EVERY_MS || !nline_)) takeLine();

    if (phase_ == READY && (int32_t)(now - startAt_) >= 0) beginRound();
    if (phase_ == ROUND) advance();
    if (phase_ == RESULT && now - sceneAt_ >= WIN_MS) toIdle();
    for (Guest& g : guests_) if (g.used && g.tut) stepTutorial(g);

    if (live() && now - laneAt_ >= LANE_EVERY_MS) { laneAt_ = now; sendLanes(); }
    if (!live() && wasLive_) sendDark();
    wasLive_ = live();
    if (now - miniAt_ >= MINI_EVERY_MS) { miniAt_ = now; sendMinis(); }
    if (phase_ == ROUND && now - stateAt_ >= STATE_EVERY_MS) dirty_ = true;
    flush(false);
  }

  // for tests
  int phase() const { return phase_; }
  const Sim& round() const { return round_; }
  int lineCount() const { return nline_; }

 private:
  enum Phase { IDLE, READY, ROUND, RESULT };
  static const ModeDef& def(int game, int mode) { return GAMES[game].modes[mode < GAMES[game].nmodes ? mode : 0]; }
  static int boardOf(int game, int mode) { return game * 2 + def(game, mode).board; }
  // the most a table of this game can seat
  static int mostOf(int game) { int most = 1; for (int i = 0; i < GAMES[game].nmodes; i++) if (GAMES[game].modes[i].max > most) most = GAMES[game].modes[i].max; return most; }
  // The mode a table of `n` falls back to: the one it has if that many can play it, else the first that many can.
  static int modeFor(int game, int n, int keep) {
    const GameDef& G = GAMES[game];
    auto fits = [&](int i) { return G.modes[i].min <= n && G.modes[i].max >= n; };
    if (keep >= 0 && keep < G.nmodes && fits(keep)) return keep;
    for (int i = 0; i < G.nmodes; i++) if (fits(i)) return i;
    for (int i = 0; i < G.nmodes; i++) if (G.modes[i].min <= n) return i;
    return 0;
  }
  // The game a message names; an unknown name is taken as the table's game, or Puff.
  int gameOf(const char* id) const { for (int i = 0; i < NGAMES; i++) if (!strcmp(GAMES[i].id, id)) return i; return table_ ? game_ : PUFF; }

  // ---------- guests ----------

  Guest* byFd(int fd) { for (Guest& g : guests_) if (g.used && g.fd == fd) return &g; return nullptr; }
  int indexOf(const Guest& g) const { return (int)(&g - guests_); }
  bool here(const Guest& g) const { return g.fd >= 0 && now_ - g.seen < AWAY_MS; }
  int seatOf(const Guest& g) const { if (!table_) return -1; for (int i = 0; i < nseats_; i++) if (seats_[i] == indexOf(g)) return i; return -1; }
  // the guest's place in the round; -1 for a player who left it
  int playerOf(const Guest& g) const { if (phase_ == IDLE) return -1; for (int i = 0; i < nplayers_; i++) if (players_[i] == indexOf(g) && !gone_[i]) return i; return -1; }
  bool present(const Guest& g) const { return here(g) || seatOf(g) >= 0 || playerOf(g) >= 0; }
  void endTut(Guest& g) { g.tut = false; delete g.tutSim; g.tutSim = nullptr; }
  void wipe(Guest& g) { endTut(g); g = Guest(); }

  // A name as the games show it: at most ten characters, capitals, nothing a page could misread.
  static void cleanName(const char* in, char* out, size_t size) {
    size_t n = 0; int chars = 0;
    while (*in == ' ') in++;
    for (const unsigned char* p = (const unsigned char*)in; *p && chars < 10; ) {
      int len = *p < 0x80 ? 1 : (*p >> 5) == 6 ? 2 : (*p >> 4) == 14 ? 3 : (*p >> 3) == 30 ? 4 : 0;
      if (!len) { p++; continue; }
      bool whole = true;
      for (int j = 1; j < len; j++) if ((p[j] & 0xC0) != 0x80) whole = false;
      if (!whole) { p++; continue; }
      if (len == 1 && (*p < 0x20 || *p == '<' || *p == '>' || *p == '"' || *p == '\\')) { p++; continue; }
      if (n + len + 1 > size) break;
      if (len == 1) out[n++] = (char)(*p >= 'a' && *p <= 'z' ? *p - 32 : *p);
      else for (int j = 0; j < len; j++) out[n++] = (char)p[j];
      p += len; chars++;
    }
    while (n && out[n - 1] == ' ') n--;
    out[n] = 0;
  }

  int colorIndex(const char* id) const { for (int i = 0; i < 6; i++) if (!strcmp(colors_[i].id, id)) return i; return -1; }
  int freeColor(int wish, const Guest* self) const {
    int used[6] = {0, 0, 0, 0, 0, 0};
    for (const Guest& g : guests_) if (g.used && &g != self && present(g)) used[g.color]++;
    if (wish >= 0 && !used[wish]) return wish;
    int best = 0;
    for (int i = 1; i < 6; i++) if (used[i] < used[best]) best = i;
    return best;
  }

  void hello(int fd, JsonObjectConst m) {
    const char* token = m["token"] | "";
    Guest* g = nullptr;
    for (Guest& o : guests_) if (o.used && token[0] && !strcmp(o.token, token)) g = &o;
    if (!g) {
      // a phone this stick does not know: a new guest, in the place of whoever has been gone longest
      for (Guest& o : guests_) if (!o.used) { g = &o; break; }
      if (!g) for (Guest& o : guests_) if (seatOf(o) < 0 && playerOf(o) < 0 && !here(o) && (!g || o.seen < g->seen)) g = &o;
      if (!g) { JsonDocument d; d["t"] = "note"; d["text"] = "The games are full right now. Try again in a minute."; send(fd, d); return; }
      wipe(*g);
      g->used = true;
      snprintf(g->token, sizeof(g->token), "%06lx%06lx", (unsigned long)(next() & 0xffffff), (unsigned long)(next() & 0xffffff));
      cleanName(m["name"] | "", g->name, sizeof(g->name));
      g->color = (uint8_t)freeColor(colorIndex(m["color"] | ""), g);
    }
    for (Guest& o : guests_) if (o.used && &o != g && o.fd == fd) o.fd = -1;
    g->fd = fd; g->seen = now_; g->mini = false;
    if (!m["group"].isNull()) strlcpyLocal(g->group, m["group"] | "", sizeof(g->group));
    if (!live()) strlcpyLocal(group_, g->group, sizeof(group_));
    takeLine();                                  // so the phone is told how many sticks are ready
    JsonDocument d;
    d["t"] = "welcome"; d["v"] = 2; d["stick"] = true; d["token"] = g->token;
    JsonArray cs = d["colors"].to<JsonArray>();
    for (const Color& c : colors_) { JsonObject o = cs.add<JsonObject>(); char hex[8]; snprintf(hex, sizeof(hex), "#%02x%02x%02x", c.r, c.g, c.b); o["id"] = c.id; o["hex"] = hex; }
    // what the Games tab says about each game: the words the Sticks! Games program has (games/server/tutorials.js)
    struct About { const char* color; const char* line; const char* how; const char* players; int seconds; const char* word; const char* sound; const char* steps[3]; const char* label; int goal; const char* unit; };
    static const About ABOUT[NGAMES] = {
      {"pink", "Tap to keep your light between the lines.",
       "Tap to send a puff up your stick. A puff that hits your light bumps it up. Keep the light between the white lines to score.",
       "1 or 2 players", 60, "TAP", "puff",
       {"Tap to send a puff of light up your stick. Try three.", "A puff that hits your light bumps it up. Get it between the white lines.", "Keep it between the lines for 5 seconds."},
       "Between the lines", 5, "s"},
      {"lime", "Stop the falling light just above the ring.",
       "Your light falls down your stick. One tap stops it. The closer above the white ring, the more it scores. Past the ring it shatters and scores nothing.",
       "1 or 2 players", 26, "STOP", "click",
       {"A light falls down your stick. Tap to stop it.", "Stop it as close above the white ring as you dare.", "Past the ring it shatters. Land three above it."},
       "Landed", 3, ""},
      {"cyan", "Race a light along the sticks. Tap at each end.",
       "Your light runs up one stick and down the next. Tap as it reaches each end. On time makes it faster. A miss makes it stall.",
       "1 or 2 players", 90, "TAP", "click",
       {"Your light runs up and down your stick. Tap as it reaches an end.", "On time makes it faster. A miss makes it stall.", "Get four ends in a row."},
       "Ends in a row", 4, ""},
      {"violet", "Slide your thumb to follow the tune.",
       "Slide your thumb up and down and your light follows. Stay on the white mark as it moves with the tune. On the mark, your light turns gold.",
       "1 or 2 players", 45, "SLIDE", nullptr,
       {"Slide your thumb up and down. Your light follows it.", "Follow the white mark. On it, your light turns gold.", "Stay on the mark for 5 seconds."},
       "On the mark", 5, "s"},
      {"orange", "Everyone taps the beat to keep one fire high.",
       "The white tick at the foot of every stick is the beat. Tap on it. Each tap on the beat throws a spark and lifts the fire. Blue rain beats it down.",
       "1 to 8 players", 60, "TAP", "spark",
       {"The white tick at the foot of your stick is the beat. Tap on it.", "Each tap on the beat throws a spark and lifts the fire.", "Eight taps on the beat to finish."},
       "On the beat", 8, ""},
    };
    JsonArray games = d["games"].to<JsonArray>();
    for (int k = 0; k < NGAMES; k++) {
      const About& a = ABOUT[k];
      const GameDef& G = GAMES[k];
      JsonObject p = games.add<JsonObject>();
      p["id"] = G.id; p["name"] = G.name; p["color"] = a.color; p["line"] = a.line; p["how"] = a.how;
      p["players"] = a.players; p["seconds"] = a.seconds; p["kind"] = G.slide ? "slide" : "tap"; p["word"] = a.word; p["row"] = G.row;
      if (a.sound) p["sound"] = a.sound; else p["sound"] = nullptr;
      JsonArray modes = p["modes"].to<JsonArray>();
      for (int i = 0; i < G.nmodes; i++) { JsonObject o = modes.add<JsonObject>(); o["id"] = G.modes[i].id; o["label"] = G.modes[i].label; o["players"] = G.modes[i].min; o["max"] = G.modes[i].max; o["team"] = G.modes[i].team; }
      JsonObject tu = p["tutorial"].to<JsonObject>();
      JsonArray steps = tu["steps"].to<JsonArray>();
      for (const char* line : a.steps) steps.add(line);
      tu["label"] = a.label; tu["goal"] = a.goal; tu["unit"] = a.unit;
    }
    send(fd, d);
    sendBoards(fd);
    dirty_ = true;
  }

  void profile(Guest& g, JsonObjectConst m) {
    bool busy = playerOf(g) >= 0;
    if (!m["name"].isNull() && !busy) { char n[41]; cleanName(m["name"] | "", n, sizeof(n)); if (n[0]) strcpy(g.name, n); }
    if (!m["color"].isNull() && !busy) {
      int c = colorIndex(m["color"] | "");
      bool taken = false;
      for (const Guest& o : guests_) if (o.used && &o != &g && o.color == c && present(o)) taken = true;
      if (c >= 0 && !taken) g.color = (uint8_t)c;
    }
    dirty_ = true;
  }

  void note(const Guest& g, const char* text) { if (g.fd < 0) return; JsonDocument d; d["t"] = "note"; d["text"] = text; send(g.fd, d); }

  // A sound on a phone. `at`: the moment on this stick's clock it is due (0: now).
  struct Cue {
    const char* voice; double y; int n; bool buzz; uint32_t at; double dur;
    Cue(const char* voice_, double y_ = -1, int n_ = 0, bool buzz_ = false, uint32_t at_ = 0, double dur_ = 0) : voice(voice_), y(y_), n(n_), buzz(buzz_), at(at_), dur(dur_) {}
  };
  void cue(const Guest& g, const Cue& c) {
    if (g.fd < 0) return;
    JsonDocument d; d["t"] = "cue"; d["voice"] = c.voice;
    if (c.y >= 0) d["y"] = c.y;
    if (c.n) d["n"] = c.n;
    if (c.buzz) d["buzz"] = true;
    if (c.at) d["at"] = c.at;
    if (c.dur > 0) d["dur"] = c.dur;
    send(g.fd, d);
  }
  void cue(const Guest& g, const char* voice, double y = -1, int n = 0, bool buzz = false) { Cue c = {voice}; c.y = y; c.n = n; c.buzz = buzz; cue(g, c); }

  // ---------- the sticks ----------

  void takeLine() {
    lineAt_ = now_;
    StickRef got[MAX_LINE];
    int n = io_.line ? io_.line(io_.ctx, group_, got, MAX_LINE) : 0;
    if (phase_ == READY || phase_ == ROUND) {
      // mid-round the lanes stay where they are: only a line of the same length is taken
      if (n != nline_) return;
    }
    nline_ = n;
    for (int i = 0; i < n; i++) line_[i] = got[i];
    assign();
  }

  // Which stick each seat plays on, in the games played a stick a player. Unless a player picked
  // one: two lanes among the home group's sticks, each with its score on the stick outside it when
  // there are four or more. A picked stick shows the player's score itself; picking the other
  // player's stick swaps the two. (A game on the whole row uses every home stick: home_.)
  void assign() {
    int* h = home_;
    int n = 0;
    for (int k = 0; k < nline_; k++) if (line_[k].home) h[n++] = k;
    nhome_ = n;
    lane_[0] = lane_[1] = meter_[0] = meter_[1] = -1;
    if (n >= 5) { lane_[0] = h[1]; lane_[1] = h[n - 2]; meter_[0] = h[0]; meter_[1] = h[n - 1]; }
    else if (n == 4) { lane_[0] = h[1]; lane_[1] = h[2]; meter_[0] = h[0]; meter_[1] = h[3]; }
    else if (n == 3) { lane_[0] = h[0]; lane_[1] = h[2]; }
    else if (n == 2) { lane_[0] = h[0]; lane_[1] = h[1]; }
    else if (n == 1) lane_[0] = h[0];
    const bool playing = phase_ == READY || phase_ == ROUND;
    const int count = playing ? nplayers_ : nseats_;
    for (int i = 0; i < count && i < 2; i++) {
      const Guest& g = guests_[playing ? players_[i] : seats_[i]];
      int k = indexOfStick(g.pick);
      if (k < 0 || k == lane_[i]) continue;
      int o = 1 - i;
      if (lane_[o] == k) { lane_[o] = lane_[i]; meter_[o] = -1; }
      lane_[i] = k; meter_[i] = -1;
      for (int j = 0; j < 2; j++) if (meter_[j] == k) meter_[j] = -1;
    }
    // with no home stick left for the second seat, it takes any stick that is free
    for (int i = 0; i < 2; i++) {
      if (lane_[i] >= 0) continue;
      for (int k = 0; k < nline_ && lane_[i] < 0; k++) if (k != lane_[1 - i]) { lane_[i] = k; for (int j = 0; j < 2; j++) if (meter_[j] == k) meter_[j] = -1; }
    }
  }
  int indexOfStick(const char* id) const { if (!id[0]) return -1; for (int k = 0; k < nline_; k++) if (!strcmp(line_[k].id, id)) return k; return -1; }
  // where stick `k` is in the home group's row, or -1
  int homeIndex(int k) const { for (int j = 0; j < nhome_; j++) if (home_[j] == k) return j; return -1; }

  void pick(Guest& g, int k) {
    if (phase_ == READY || phase_ == ROUND) return;
    if (k < 0 || k >= nline_) return;
    if (table_ && GAMES[game_].row && seatOf(g) >= 0) return;      // a game on the whole row has no stick to pick
    strcpy(g.pick, line_[k].id);
    int seat = seatOf(g);
    // picking the stick the other player picked: they are moved back to the game's own choice
    if (seat >= 0 && seat < 2 && nseats_ == 2) { Guest& o = guests_[seats_[1 - seat]]; if (!strcmp(o.pick, g.pick)) o.pick[0] = 0; }
    assign();
    if (g.tut && g.tutSim) tutorial(g, g.tutSim->game);
    tableAt_ = now_;
    dirty_ = true;
  }

  // ---------- the table ----------

  bool canStart() const {
    if (!table_) return false;
    const ModeDef& m = def(game_, mode_);
    if (nseats_ < m.min || nseats_ > m.max) return false;
    for (int i = 0; i < nseats_; i++) if (!here(guests_[seats_[i]])) return false;
    return GAMES[game_].row ? nhome_ >= 1 : lane_[nseats_ - 1] >= 0;
  }

  void sit(Guest& g, int game) {
    if (!g.name[0]) return note(g, "Enter your name first.");
    if (phase_ == READY || phase_ == ROUND) return note(g, "A round is being played. You can join the next one.");
    if (phase_ == RESULT) toIdle();
    if (!table_) strlcpyLocal(group_, g.group, sizeof(group_));     // the table is played on its first player's group
    takeLine();
    if (!nline_) return note(g, "No sticks are on right now.");
    char text[112];
    if (!table_) { table_ = true; game_ = (uint8_t)game; nseats_ = 0; mode_ = (uint8_t)modeFor(game, 1, -1); }
    else if (game != game_) {
      // someone at the table may move it to another game, and whoever sits with them follows
      if (seatOf(g) < 0) { snprintf(text, sizeof(text), "A table for %s is open. Join that one, or wait for it to end.", GAMES[game_].name); return note(g, text); }
      game_ = (uint8_t)game;
      const int most = mostOf(game);
      while (nseats_ > most) { snprintf(text, sizeof(text), "%s is for %d. You can play the next round.", GAMES[game].name, most); note(guests_[seats_[nseats_ - 1]], text); nseats_--; }
      mode_ = (uint8_t)modeFor(game, nseats_, -1);
      for (int i = 0; i < nseats_; i++) endTut(guests_[seats_[i]]);
    }
    if (seatOf(g) < 0) {
      if (nseats_ >= mostOf(game_)) { snprintf(text, sizeof(text), "%s is full. You can play the next round.", GAMES[game_].name); return note(g, text); }
      if (!GAMES[game_].row && nseats_ == 1 && nline_ < 2) return note(g, "Two players need two sticks.");
      seats_[nseats_++] = (int8_t)indexOf(g);
      mode_ = (uint8_t)modeFor(game_, nseats_, nseats_ > def(game_, mode_).max ? -1 : mode_);
      // a second player turns a solo table into the first mode for two
      if (nseats_ == 2 && def(game_, mode_).max == 1) for (int i = 0; i < GAMES[game_].nmodes; i++) if (GAMES[game_].modes[i].min == 2) { mode_ = (uint8_t)i; break; }
    }
    tableAt_ = now_;
    endTut(g); g.result.on = false;
    assign();
    dirty_ = true;
  }

  void unseat(int i) {
    for (int j = i; j + 1 < nseats_; j++) seats_[j] = seats_[j + 1];
    nseats_--;
    if (!nseats_) table_ = false;
    else mode_ = (uint8_t)modeFor(game_, nseats_, mode_);
    assign();
    dirty_ = true;
  }
  void stand(Guest& g) {
    int i = seatOf(g);
    if (i < 0 || phase_ == READY || phase_ == ROUND) return;
    unseat(i);
  }

  void setMode(Guest& g, const char* id) {
    if (seatOf(g) < 0 || phase_ == READY || phase_ == ROUND) return;
    int mode = -1;
    for (int i = 0; i < GAMES[game_].nmodes; i++) if (!strcmp(GAMES[game_].modes[i].id, id)) mode = i;
    if (mode < 0) return;
    mode_ = (uint8_t)mode; tableAt_ = now_;
    // a mode for fewer than are seated: the last to sit stand up again
    const ModeDef& m = def(game_, mode);
    while (nseats_ > m.max) { char text[96]; snprintf(text, sizeof(text), "%s is for %d. You can play the next round.", m.label, m.max); note(guests_[seats_[nseats_ - 1]], text); nseats_--; }
    assign();
    dirty_ = true;
  }

  void start(Guest& g) {
    if (seatOf(g) < 0) return;
    if (phase_ == RESULT) toIdle();              // a rematch does not wait for the lights
    if (phase_ != IDLE) return;
    takeLine();
    if (!canStart()) return;
    // the round's game is made now, so that the sticks and the phones can be told about it while they get ready
    if (!round_.create(game_, next(), mode_, false, nhome_ > 0 ? nhome_ : 1, nseats_)) return note(g, "The sticks are busy. Try again in a moment.");
    nplayers_ = nseats_; rowS_ = nhome_ > 0 ? nhome_ : 1;
    for (int i = 0; i < nplayers_; i++) { players_[i] = seats_[i]; gone_[i] = false; guests_[players_[i]].result.on = false; cue(guests_[players_[i]], "called"); }
    for (Guest& o : guests_) endTut(o);          // the sticks are the round's now
    roundMode_ = mode_;
    phase_ = READY; sceneAt_ = now_; startAt_ = now_ + READY_MS;
    dirty_ = true;
  }

  // A player leaves the round. Between two it ends; a fire with others at it burns on without them.
  void leave(Guest& g) {
    int p = playerOf(g);
    if (p < 0 || phase_ == RESULT) return stand(g);
    char text[80];
    int left = 0;
    for (int i = 0; i < nplayers_; i++) if (i != p && !gone_[i]) left++;
    if (round_.game == BONFIRE && left > 0) {
      gone_[p] = true;
      snprintf(text, sizeof(text), "%s left the fire.", g.name);
      for (int i = 0; i < nplayers_; i++) if (!gone_[i]) note(guests_[players_[i]], text);
      int s = seatOf(g);
      if (s >= 0) { for (int j = s; j + 1 < nseats_; j++) seats_[j] = seats_[j + 1]; nseats_--; }
      dirty_ = true;
      return;
    }
    snprintf(text, sizeof(text), "%s left. The round ended.", g.name);
    for (int i = 0; i < nplayers_; i++) if (i != p && !gone_[i]) note(guests_[players_[i]], text);
    toIdle();
  }

  void toIdle() {
    phase_ = IDLE; nplayers_ = 0;
    if (table_) { tableAt_ = now_; if (!nseats_) table_ = false; else mode_ = (uint8_t)modeFor(game_, nseats_, mode_); }
    dirty_ = true;
  }

  // ---------- tutorials ----------

  void tutorial(Guest& g, int game) {
    if (phase_ == READY || phase_ == ROUND) return note(g, "A round is being played. The tutorial opens when it ends.");
    if (!live()) strlcpyLocal(group_, g.group, sizeof(group_));
    takeLine();
    if (!nline_) return note(g, "No sticks are on right now.");
    bool busy[MAX_LINE] = {};
    for (const Guest& o : guests_) if (o.used && &o != &g && o.tut) busy[o.tutStick] = true;
    int seat = seatOf(g), stick = seat >= 0 && seat < 2 && !(table_ && GAMES[game_].row) ? lane_[seat] : indexOfStick(g.pick);
    if (stick < 0 || busy[stick]) {
      stick = -1;
      for (int k = 0; k < 2 && stick < 0; k++) if (lane_[k] >= 0 && !busy[lane_[k]]) stick = lane_[k];
      for (int k = 0; k < nline_ && stick < 0; k++) if (!busy[k]) stick = k;
      if (stick < 0) return note(g, "Every stick has a tutorial on it. Try again in a moment.");
    }
    if (!g.tutSim) g.tutSim = new (std::nothrow) Sim();
    if (!g.tutSim || !g.tutSim->create((uint8_t)game, next(), 0, true, 1, 1)) { endTut(g); return note(g, "The sticks are busy. Try again in a moment."); }
    g.tut = true; g.tutStick = (int8_t)stick; g.tutT0 = g.tutAt = now_;
    g.tutStep = 1; g.tutTaps = 0; g.tutDone = false; g.tutTicks = 0;
    dirty_ = true;
  }

  // Brings a game up to the clock. `only`: the guest whose tutorial it is; without one it is the round.
  void run(Sim& s, uint32_t& t0, Guest* only) {
    int target = (int)(((uint64_t)(now_ - t0) * HZ) / 1000);
    if (target - s.tick() > 100) { t0 = now_ - (uint32_t)((s.tick() + 100) * 1000 / HZ); target = s.tick() + 100; }
    while (s.tick() < target && !s.done()) tick(s, t0, only);
  }

  void stepTutorial(Guest& g) { if (g.tutSim) run(*g.tutSim, g.tutT0, &g); }

  // a tutorial step only ever goes forward
  void stepUp(Guest& g, int n) { if (g.tutStep < n) { g.tutStep = (uint8_t)n; dirty_ = true; } }
  void reach(Guest& g, int goal) { if (g.tutTicks >= goal) { g.tutTicks = goal; g.tutDone = true; } dirty_ = true; }

  // ---------- touches ----------

  // The game a touch is for, brought up to the clock: the guest's tutorial, or the round they play in.
  Sim* simFor(Guest& g, int* player) {
    int p = playerOf(g);
    if (!g.tut && (p < 0 || phase_ != ROUND)) return nullptr;
    if (g.tut) { stepTutorial(g); g.tutAt = now_; *player = 0; return g.tutSim; }
    advance();
    if (phase_ != ROUND) return nullptr;
    *player = p;
    return &round_;
  }

  void tap(Guest& g, double at) {
    int age = 0, p = 0;
    if (at > 0) { double ms = (double)now_ - at; if (ms > 0 && ms < 1000) age = (int)(ms * HZ / 1000 + 0.5); }
    Sim* sp = simFor(g, &p);
    if (!sp || !sp->made()) return;
    Sim& s = *sp;
    const bool learning = g.tut && !g.tutDone;
    switch (s.game) {
      case PUFF: {
        bool ok = puff::input(*s.p, p, age);
        if (learning && ok && g.tutStep < 2 && ++g.tutTaps >= 3) { g.tutStep = 2; dirty_ = true; flush(false); }
        break;
      }
      case LANDING: if (landing::input(*s.l, p, age) == landing::TAP_EARLY) feedback(g, "early"); break;
      case UPANDOVER: if (upandover::input(*s.u, p, age) == upandover::TAP_EARLY) feedback(g, "early"); break;
      case BONFIRE: {
        bonfire::Tap r = bonfire::input(*s.f, p, age);
        if (r == bonfire::TAP_OFF) feedback(g, "off");
        else if (r == bonfire::TAP_FAST) feedback(g, "fast");
        else if (r == bonfire::TAP_OK && learning) { stepUp(g, 2); g.tutTicks++; if (g.tutTicks >= 3) stepUp(g, 3); reach(g, 8); flush(false); }
        break;
      }
      default: break;                              // Baton is played with a slide
    }
  }

  // A height from a thumb on the phone's track (Baton).
  void slide(Guest& g, double y) {
    int p = 0;
    if (!(y >= 0 && y <= 1)) return;
    Sim* sp = simFor(g, &p);
    if (!sp || !sp->made() || sp->game != BATON) return;
    bool ok = baton::input(*sp->b, p, y);
    if (g.tut && !g.tutDone && ok && g.tutStep < 2) { if (g.tutTaps < 255) g.tutTaps++; if (g.tutTaps >= 12) { stepUp(g, 2); flush(false); } }
  }

  void feedback(const Guest& g, const char* how, int score = -1) {
    if (g.fd < 0) return;
    JsonDocument d; d["t"] = "fb"; d["how"] = how;
    if (score >= 0) d["score"] = score;
    send(g.fd, d);
  }

  // ---------- the round ----------

  void beginRound() {
    rowS_ = nhome_ > 0 ? nhome_ : 1;
    if (!round_.create(round_.game, next(), roundMode_, false, rowS_, nplayers_)) { toIdle(); return; }
    roundT0_ = now_;
    phase_ = ROUND;
    dirty_ = true;
  }

  // One tick of a game: the rules move on, the phones get its sounds, a tutorial counts what was
  // reached. `t0`: when the game began on this stick's clock, for a sound that is due on a tick.
  void tick(Sim& s, uint32_t t0, Guest* only) {
    const int n = only ? 1 : nplayers_;
    // `who`: one player, or -1 for everyone playing
    auto say = [&](int who, const Cue& c) {
      for (int p = 0; p < n; p++) if ((who < 0 || who == p) && (only || !gone_[p])) cue(only ? *only : guests_[players_[p]], c);
    };
    auto each = [&](int who, const char* voice, double y, int num) { Cue c = {voice}; c.y = y; c.n = num; say(who, c); };
    auto guestOf = [&](int who) -> Guest& { return only ? *only : guests_[players_[who < n ? who : 0]]; };
    auto due = [&](int tick) -> uint32_t { uint32_t at = t0 + (uint32_t)tick * (1000 / HZ); return at ? at : 1; };
    const bool versus = !only && s.game != BONFIRE && roundMode_ == puff::VERSUS;
    const bool learning = only && !only->tutDone;
    switch (s.game) {
      case PUFF: {
        puff::Events ev;
        puff::step(*s.p, ev);
        if (learning && s.p->embers[0].inside && only->tutStep >= 2) {
          if (only->tutStep < 3) { only->tutStep = 3; dirty_ = true; }
          if (++only->tutTicks >= 500) { only->tutTicks = 500; only->tutDone = true; }
          if (only->tutTicks % 10 == 0) dirty_ = true;
        }
        for (int i = 0; i < ev.n; i++) {
          const puff::Event& e = ev.list[i];
          if (!only && (e.type == puff::EV_COUNT || e.type == puff::EV_GO || e.type == puff::EV_MULT || e.type == puff::EV_OUT)) dirty_ = true;
          switch (e.type) {
            case puff::EV_KICK: each(e.who, "note", e.y, 0); break;
            case puff::EV_OUT: each(versus ? e.who : -1, "thud", -1, 0); break;
            case puff::EV_MULT: each(versus ? e.who : -1, "chime", -1, e.n); break;
            case puff::EV_KNOCK: each(versus ? e.who : -1, "knock", -1, 0); break;
            case puff::EV_COUNT: each(-1, "tick", -1, 0); break;
            case puff::EV_GO: each(-1, "chord", -1, 0); break;
            default: break;
          }
        }
        break;
      }
      case LANDING: {
        landing::Events ev;
        landing::step(*s.l, ev);
        for (int i = 0; i < ev.n; i++) {
          const landing::Event& e = ev.list[i];
          if (e.type != landing::EV_STEP) dirty_ = true;
          switch (e.type) {
            case landing::EV_DROP: each(-1, "let", -1, 0); break;
            case landing::EV_STEP: each(e.who, "step", e.y, e.flag ? 2 : 1); break;
            case landing::EV_STOP:
              each(e.who, "stop", e.y, 0);
              if (e.n >= 95) each(e.who, "chime", -1, 3);
              feedback(guestOf(e.who), "stop", e.n);
              if (learning) { if (++only->tutTicks >= 3) { only->tutTicks = 3; only->tutDone = true; } int step = only->tutTicks >= 2 ? 3 : 2; if (step > only->tutStep) only->tutStep = (uint8_t)step; }
              break;
            case landing::EV_BREAK:
              each(e.who, "shatter", -1, 0);
              feedback(guestOf(e.who), "break");
              if (only) only->tutStep = 3;
              break;
            case landing::EV_TOOK: each(e.who, "chime", -1, 2); break;
            case landing::EV_LANDED: if (e.flag) each(-1, "chime", -1, 2); break;
            case landing::EV_COUNT: each(-1, "tick", -1, 0); break;
            case landing::EV_GO: each(-1, "chord", -1, 0); break;
            default: break;
          }
        }
        break;
      }
      case UPANDOVER: {
        upandover::Events ev;
        upandover::step(*s.u, ev);
        for (int i = 0; i < ev.n; i++) {
          const upandover::Event& e = ev.list[i];
          if (e.type != upandover::EV_OVER) dirty_ = true;
          switch (e.type) {
            case upandover::EV_LEG:
              // each end taken plays the next note of a climbing figure, so a good run is a tune that gets faster
              if (e.how == upandover::HOW_MISS) each(e.player, "stall", -1, 0);
              else each(e.player, "note", ((e.n * 3) % 11) / 10.5, e.how == upandover::HOW_GOOD ? 1 : 0);
              if (!only) feedback(guestOf(e.player), e.how == upandover::HOW_GOOD ? "good" : e.how == upandover::HOW_CLOSE ? "close" : "miss");
              if (learning) {
                if (e.how == upandover::HOW_MISS) { only->tutTicks = 0; if (only->tutStep >= 2) stepUp(*only, 3); }
                else { stepUp(*only, 2); only->tutTicks++; if (only->tutTicks >= 2) stepUp(*only, 3); reach(*only, 4); }
              }
              break;
            case upandover::EV_OVER: { Cue c = {"over"}; c.n = e.up ? 1 : 0; c.dur = e.dur; say(e.player, c); break; }
            case upandover::EV_HOME: each(-1, "chime", -1, 3); break;
            case upandover::EV_COUNT: each(-1, "tick", -1, 0); break;
            case upandover::EV_GO: each(-1, "chord", -1, 0); break;
            default: break;
          }
        }
        break;
      }
      case BATON: {
        baton::Events ev;
        baton::step(*s.b, ev);
        if (learning && s.b->players[0].on && only->tutStep >= 2) {
          stepUp(*only, 3);
          if (++only->tutTicks >= 500) { only->tutTicks = 500; only->tutDone = true; }
          if (only->tutTicks % 10 == 0) dirty_ = true;
        }
        for (int i = 0; i < ev.n; i++) {
          const baton::Event& e = ev.list[i];
          switch (e.type) {
            // the tune is the game: every phone playing carries it, each note on its tick
            case baton::EV_NOTE: { Cue c = {"tune"}; c.y = e.y; c.at = due(e.n); say(-1, c); break; }
            case baton::EV_BOTH: each(-1, "chime", -1, 1); break;
            case baton::EV_ON: if (!only) feedback(guestOf(e.who), "on"); break;
            case baton::EV_OFF: if (!only) feedback(guestOf(e.who), "off"); break;
            case baton::EV_COUNT: each(-1, "tick", -1, 0); dirty_ = true; break;
            case baton::EV_GO: each(-1, "chord", -1, 0); dirty_ = true; break;
            case baton::EV_END: dirty_ = true; break;
            default: break;
          }
        }
        break;
      }
      default: {
        bonfire::Events ev;
        bonfire::step(*s.f, ev);
        for (int i = 0; i < ev.n; i++) {
          const bonfire::Event& e = ev.list[i];
          switch (e.type) {
            // the beat, on time on every phone at the fire; every fourth one a little louder
            case bonfire::EV_BEAT: { Cue c = {"beat"}; c.n = e.n % 4 == 0 ? 1 : 0; c.at = due(e.tick); say(-1, c); break; }
            case bonfire::EV_RAIN: each(-1, "rain", -1, 0); dirty_ = true; break;
            case bonfire::EV_DOUSE: each(-1, "hiss", -1, 0); dirty_ = true; break;
            case bonfire::EV_COUNT: each(-1, "tick", -1, 0); dirty_ = true; break;
            case bonfire::EV_GO: each(-1, "chord", -1, 0); dirty_ = true; break;
            case bonfire::EV_END: dirty_ = true; break;
            default: break;
          }
        }
        break;
      }
    }
  }

  void advance() {
    run(round_, roundT0_, nullptr);
    if (round_.done()) finishRound();
  }

  struct Entry { char name[64]; int score; };

  // Adds a score to tonight's list of a board (one line a name, its best). Returns the name's best before.
  int addTonight(int board, const char* name, int score) {
    Entry* list = tonight_[board];
    int& n = ntonight_[board];
    int before = -1, at = -1;
    for (int i = 0; i < n; i++) if (!strcmp(list[i].name, name)) { before = list[i].score; at = i; }
    if (at >= 0) { if (score <= list[at].score) return before; for (int j = at; j + 1 < n; j++) list[j] = list[j + 1]; n--; }
    int pos = n;
    for (int i = 0; i < n; i++) if (score > list[i].score) { pos = i; break; }
    if (pos >= TONIGHT) return before;
    if (n < TONIGHT) n++;
    for (int j = n - 1; j > pos; j--) list[j] = list[j - 1];
    strlcpyLocal(list[pos].name, name, sizeof(list[pos].name));
    list[pos].score = score;
    return before;
  }

  static void strlcpyLocal(char* to, const char* from, size_t size) { strncpy(to, from, size - 1); to[size - 1] = 0; }

  void win(const Guest& g) {
    int at = -1;
    for (int i = 0; i < nwins_; i++) if (!strcmp(wins_[i].name, g.name)) at = i;
    if (at < 0) { if (nwins_ >= MAX_GUESTS) return; at = nwins_++; strlcpyLocal(wins_[at].name, g.name, sizeof(wins_[at].name)); wins_[at].wins = 0; }
    wins_[at].wins++; wins_[at].color = g.color;
    for (int i = at; i > 0 && wins_[i].wins > wins_[i - 1].wins; i--) { Win w = wins_[i]; wins_[i] = wins_[i - 1]; wins_[i - 1] = w; }
  }

  // One bar of the result: a player, a pair, or a side.
  struct Side { Result::Bar bar; int8_t members[MAX_SEATS]; int n; int8_t group; };

  // The players of a bar by name: "ANA + BO", and "+3" for those the line has no room for.
  void nameSide(Side& e) {
    size_t at = 0;
    e.bar.name[0] = 0; e.bar.ncolors = 0;
    for (int i = 0; i < e.n; i++) {
      const Guest& g = guests_[players_[e.members[i]]];
      e.bar.colors[e.bar.ncolors++] = g.color;
      const size_t need = strlen(g.name) + (i ? 3 : 0), room = sizeof(e.bar.name) - 5;
      if (at + need > room) { snprintf(e.bar.name + at, sizeof(e.bar.name) - at, " +%d", e.n - i); for (int j = i + 1; j < e.n; j++) e.bar.colors[e.bar.ncolors++] = guests_[players_[e.members[j]]].color; break; }
      at += (size_t)snprintf(e.bar.name + at, sizeof(e.bar.name) - at, "%s%s", i ? " + " : "", g.name);
    }
  }

  void finishRound() {
    const int mode = roundMode_, game = round_.game, board = boardOf(game, mode), n = nplayers_;
    const bool sides = game == BONFIRE && mode == bonfire::SIDES, team = def(game, mode).team, solo = n == 1;
    Entry old = record_[board];
    bool hadOld = old.name[0] != 0;

    // the bars of the result: one a player, one for a pair or a room, or one a side; the better score first
    Side e[2];
    int ne = 0;
    if (sides) {
      for (int t = 0; t < 2; t++) {
        Side& s = e[ne]; s.n = 0; s.group = (int8_t)t;
        for (int p = 0; p < n; p++) if (round_.f->players[p].team == t) s.members[s.n++] = (int8_t)p;
        if (!s.n) continue;
        s.bar.score = bonfire::fireScore(*round_.f, t);
        ne++;
      }
    } else if (team) {
      Side& s = e[ne++]; s.n = 0; s.group = -1;
      for (int p = 0; p < n; p++) s.members[s.n++] = (int8_t)p;
      s.bar.score = round_.score(0);
    } else {
      for (int p = 0; p < n && p < 2; p++) { Side& s = e[ne++]; s.n = 1; s.group = -1; s.members[0] = (int8_t)p; s.bar.score = round_.score(p); }
    }
    if (ne == 2 && e[1].bar.score > e[0].bar.score) { Side t = e[0]; e[0] = e[1]; e[1] = t; }
    for (int k = 0; k < ne; k++) nameSide(e[k]);
    // the bar that won, between two
    int winBar = -1;
    if (sides) { int w = bonfire::winSide(*round_.f); for (int k = 0; k < ne; k++) if (w >= 0 && e[k].group == w) winBar = k; }
    else if (!team && ne == 2) { int w = round_.winner(); for (int k = 0; k < ne; k++) if (w >= 0 && e[k].members[0] == w) winBar = k; }

    int best[2] = {-1, -1};
    bool isRecord[2] = {false, false};
    for (int k = 0; k < ne; k++) {
      best[k] = addTonight(board, e[k].bar.name, e[k].bar.score);
      if (e[k].bar.score > 0 && e[k].bar.score > record_[board].score) {
        isRecord[k] = true;
        strlcpyLocal(record_[board].name, e[k].bar.name, sizeof(record_[board].name));
        record_[board].score = e[k].bar.score;
      }
    }
    if (isRecord[0] || isRecord[1]) { if (io_.save) io_.save(io_.ctx, BOARDS[board], record_[board].name, record_[board].score); }
    if (winBar >= 0) for (int i = 0; i < e[winBar].n; i++) win(guests_[players_[e[winBar].members[i]]]);

    for (int k = 0; k < ne; k++) for (int i = 0; i < e[k].n; i++) {
      const int p = e[k].members[i];
      if (gone_[p]) continue;
      Guest& g = guests_[players_[p]];
      Result& r = g.result;
      r = Result();
      r.on = true; r.game = (uint8_t)game; r.mode = (uint8_t)mode;
      r.won = ne < 2 || winBar < 0 ? -1 : winBar == k ? 1 : 0;
      if (r.won == 1) strcpy(r.title, "You win");
      else if (r.won == 0) { if (e[winBar].n == 1) snprintf(r.title, sizeof(r.title), "%s wins", guests_[players_[e[winBar].members[0]]].name); else strcpy(r.title, "The other fire wins"); }
      else strcpy(r.title, ne == 2 ? "A tie" : team && !solo ? "Together" : "Done");
      r.score = e[k].bar.score; r.nbars = ne; r.mine = k;
      for (int b = 0; b < ne; b++) r.bars[b] = e[b].bar;
      r.record = isRecord[k];
      r.hasBest = best[k] >= 0; r.best = best[k]; r.better = best[k] >= 0 && e[k].bar.score > best[k];
      r.hasOld = hadOld; strlcpyLocal(r.oldName, old.name, sizeof(r.oldName)); r.oldScore = old.score;
      cue(g, r.won == 0 ? "fall" : "fanfare", -1, 0, r.won != 0);
    }
    winColor_ = winBar >= 0 && e[winBar].n == 1 ? guests_[players_[e[winBar].members[0]]].color : -1;
    winLane_ = winBar >= 0 && e[winBar].n == 1 ? e[winBar].members[0] : -1;
    winSide_ = sides && winBar >= 0 ? e[winBar].group : -1;
    phase_ = RESULT; sceneAt_ = now_;
    for (Guest& g : guests_) if (g.used && g.fd >= 0) sendBoards(g.fd);
    dirty_ = true;
  }

  void sweep() {
    bool playing = phase_ == READY || phase_ == ROUND;
    if (table_ && !playing) {
      for (int i = nseats_ - 1; i >= 0; i--) { const Guest& g = guests_[seats_[i]]; if (!here(g) && now_ - g.seen > SEAT_HOLD_MS) unseat(i); }
      if (table_ && now_ - tableAt_ > TABLE_IDLE_MS) { table_ = false; nseats_ = 0; dirty_ = true; }
    }
    for (Guest& g : guests_) {
      if (!g.used) continue;
      if (g.tut && (now_ - g.tutAt > TUT_IDLE_MS || !here(g))) { endTut(g); dirty_ = true; }
      bool away = !here(g);
      if (away != wasAway_[indexOf(g)]) { wasAway_[indexOf(g)] = away; dirty_ = true; }
    }
    if (playing) {
      // a round between one or two ends when a player has been gone too long; a fire burns on while anyone is at it
      int gone = 0, in = 0;
      for (int i = 0; i < nplayers_; i++) {
        if (gone_[i]) continue;
        in++;
        const Guest& g = guests_[players_[i]];
        if (!here(g) && now_ - g.seen > ROUND_HOLD_MS) gone++;
      }
      if (gone && (round_.game != BONFIRE || gone == in)) toIdle();
    }
  }

  // ---------- what the sticks are sent ----------

  const float* colorOf(int player) const { return colors_[guests_[players_[player]].color].rgb; }

  void laneFor(int k, Lane* l) {
    *l = Lane();
    if (phase_ != IDLE && line_[k].home) l->kind = LANE_BLACK;   // a round has the home group's sticks: the ones with no part in it stay dark
    const bool row = phase_ != IDLE && GAMES[round_.game].row;
    const int j = homeIndex(k);                                    // the stick's place in the row
    const float* cols[MAX_SEATS];
    for (int p = 0; p < MAX_SEATS; p++) cols[p] = phase_ != IDLE && p < nplayers_ ? colorOf(p) : WHITE;
    if (phase_ == READY) {
      // whose lane is whose: each player's stick fills with their colour from the floor
      float t = (now_ - sceneAt_) / 1000.0f, rise = t / 0.6f < 1 ? t / 0.6f : 1, e = 1 - (1 - rise) * (1 - rise);
      if (!row) { for (int p = 0; p < nplayers_ && p < 2; p++) if (lane_[p] == k) fillLane(cols[p], e, 0.5f, false, false, 1, l); return; }
      if (j < 0 || j >= rowS_) return;
      if (round_.game == BONFIRE) fillLane(EMBER_RGB, e, 0.45f, false, false, 1, l);
      else if (round_.u) for (int q = 0; q < round_.u->npulses; q++) if (upandover::stickOf(*round_.u, q, 0) % rowS_ == j) fillLane(cols[roundMode_ == puff::COOP ? 0 : round_.u->pulses[q].player], e, 0.5f, false, false, 1, l);
      return;
    }
    if (phase_ == ROUND) {
      if (!round_.made()) return;
      const int record = record_[boardOf(round_.game, roundMode_)].score;
      if (row) {
        if (j < 0 || j >= rowS_) return;
        if (round_.game == UPANDOVER) upandoverPicture(*round_.u, j, cols, l); else bonfirePicture(*round_.f, j, rowS_, cols, l);
        return;
      }
      for (int p = 0; p < nplayers_ && p < 2; p++) {
        const float* mine = cols[p];
        const float* theirs = nplayers_ > 1 ? cols[1 - p] : WHITE;
        if (round_.game == PUFF) {
          if (lane_[p] == k) {
            // together: one ember, on both lanes in the colour of the player whose puff it needs next
            const float* ember = roundMode_ == puff::COOP ? cols[round_.p->turn] : mine;
            puffLane(*round_.p, p, mine, ember, roundMode_ == puff::VERSUS ? theirs : WHITE, meter_[p] >= 0, record, l);
          } else if (meter_[p] == k) meterLane(*round_.p, p, mine, record, l);
        } else if (round_.game == LANDING) {
          if (lane_[p] == k) landingLane(*round_.l, p, mine, l);
          else if (meter_[p] == k) scoreLane(round_.phase(), round_.countLeft(), mine, round_.score(p) / (float)landing::METER_SCALE, record ? fminf(0.985f, record / (float)landing::METER_SCALE) : -1, l);
        } else {
          if (lane_[p] == k) batonPicture(*round_.b, p, mine, l);
          else if (meter_[p] == k) scoreLane(round_.phase(), round_.countLeft(), mine, round_.score(p) / 1000.0f, record ? fminf(0.985f, record / 1000.0f) : -1, l);
        }
      }
      return;
    }
    if (phase_ == RESULT) {
      float t = (now_ - sceneAt_) / 1000.0f, rise = t / 1.5f < 1 ? t / 1.5f : 1, e = 1 - (1 - rise) * (1 - rise) * (1 - rise);
      float fade = t > 2.6f ? (1 - (t - 2.6f) / 0.6f > 0 ? 1 - (t - 2.6f) / 0.6f : 0) : 1;
      if (row) {
        if (j < 0 || j >= rowS_ || !round_.made()) return;
        if (round_.game == BONFIRE) {
          // each fire as high as it was kept, the side that won with a gold top
          const int side = bonfire::fireOf(*round_.f, j, rowS_);
          const float h = 0.12f + 0.88f * bonfire::fireScore(*round_.f, side) / 1000.0f;
          fillLane(FLAME_RGB, e * h, 0.6f, rise < 1, winSide_ == side && rise >= 1, fade, l);
        } else fillLane(winColor_ >= 0 ? colors_[winColor_].rgb : cols[j % (nplayers_ > 0 ? nplayers_ : 1)], e, 0.6f, rise < 1, false, fade, l);
        return;
      }
      int color = winColor_;
      if (color < 0) { for (int p = 0; p < nplayers_ && p < 2; p++) if (lane_[p] == k || meter_[p] == k) color = guests_[players_[p]].color; }
      if (color < 0) return;
      bool cap = winLane_ >= 0 && winLane_ < 2 && nplayers_ > 1 && lane_[winLane_] == k && rise >= 1;
      fillLane(colors_[color].rgb, e, 0.6f, rise < 1, cap, fade, l);
      return;
    }
    // between rounds: a tutorial on its stick, or a low light of each seated player's colour on the stick they will play on
    for (const Guest& g : guests_) if (g.used && g.tut && g.tutSim && g.tutSim->made() && g.tutStick == k) {
      const float* c = colors_[g.color].rgb;
      const float* one[MAX_SEATS] = {c, c, c, c, c, c, c, c};
      const Sim& s = *g.tutSim;
      switch (s.game) {
        case PUFF: puffLane(*s.p, 0, c, c, WHITE, false, 0, l); break;
        case LANDING: landingLane(*s.l, 0, c, l); break;
        case UPANDOVER: upandoverPicture(*s.u, 0, one, l); break;
        case BATON: batonPicture(*s.b, 0, c, l); break;
        default: bonfirePicture(*s.f, 0, 1, one, l); break;
      }
      return;
    }
    if (!table_ || !nseats_) return;
    int seat = -1;
    if (GAMES[game_].row) { if (j >= 0) seat = j % nseats_; }
    else for (int i = 0; i < nseats_ && i < 2; i++) if (lane_[i] == k) seat = i;
    if (seat < 0) return;
    float breath = 0.42f + 0.1f * sinf(now_ / 1000.0f * 1.8f + seat);
    fillLane(colors_[guests_[seats_[seat]].color].rgb, 0.05f, 1, true, false, breath, l);
    l->share = -1;                                  // a seat's glow is drawn at a seen level, not a share of the power
  }

  void sendLanes() {
    uint8_t pkt[LANE_MAX];
    seq_++;
    for (int k = 0; k < nline_; k++) { Lane l; laneFor(k, &l); size_t len = encode(l, seq_, pkt); io_.toStick(io_.ctx, line_[k].id, pkt, len); }
  }
  // The last word to the sticks: dark, three times, so they let go at once instead of holding the last picture.
  void sendDark() {
    uint8_t pkt[LANE_MAX];
    Lane l;
    for (int n = 0; n < 3; n++) { seq_++; size_t len = encode(l, seq_, pkt); for (int k = 0; k < nline_; k++) io_.toStick(io_.ctx, line_[k].id, pkt, len); }
  }

  // The small live picture of a guest's tutorial stick, for their phone: MINI_CELLS cells of r, g, b as hex.
  void sendMinis() {
    static float buf[MINI_PX * 3];
    static uint8_t bytes[MINI_PX * 3], cells[MINI_CELLS * 3];
    static char text[40 + MINI_CELLS * 6];
    for (Guest& g : guests_) {
      if (!g.used || !g.tut || !g.mini || g.fd < 0 || !io_.toPhone) continue;
      Lane l; laneFor(g.tutStick, &l);
      Canvas s = {buf, MINI_PX, budgetBytes(MINI_PX, 2600) * 0.6f, 50};
      clear(s); draw(l, s); finish(s, bytes);
      reduce(bytes, MINI_PX, MINI_CELLS, cells);
      int n = snprintf(text, sizeof(text), "{\"t\":\"mini\",\"h\":\"");
      for (int k = 0; k < MINI_CELLS * 3; k++) n += snprintf(text + n, sizeof(text) - n, "%02x", cells[k]);
      n += snprintf(text + n, sizeof(text) - n, "\"}");
      io_.toPhone(io_.ctx, g.fd, text, (size_t)n);
    }
  }

  // ---------- what phones are told ----------

  void send(int fd, const JsonDocument& d) {
    if (!text_) return;
    size_t n = serializeJson(d, text_, TEXT_BYTES);
    if (n && n < TEXT_BYTES && io_.toPhone) io_.toPhone(io_.ctx, fd, text_, n);
  }

  // A score in words, as each game's formatScore() has it.
  static void scoreText(int score, int game, int mode, char* out, size_t size) {
    if (game == PUFF && mode == puff::COOP) snprintf(out, size, "%d.%d s", score / 10, score % 10);
    else if (game == UPANDOVER && mode != puff::COOP) {
      if (score >= 100) { int cs = upandover::ENCODE * 100 - score; snprintf(out, size, "%d.%02d s", cs / 100, cs % 100); }
      else snprintf(out, size, "%d ends", score);
    } else if (game == BATON) snprintf(out, size, "%d%%", (score + 5) / 10);
    else snprintf(out, size, "%d", score);
  }

  void sendBoards(int fd) {
    JsonDocument d;
    d["t"] = "boards";
    JsonArray boards = d["boards"].to<JsonArray>();
    for (int b = 0; b < NBOARDS; b++) {
      const int game = b / 2, mode = b % 2 ? (int)puff::COOP : (int)puff::SOLO;     // only what scoreText() tells apart
      JsonObject o = boards.add<JsonObject>();
      o["id"] = BOARDS[b]; o["game"] = GAMES[game].id; o["label"] = BOARD_LABELS[b];
      JsonArray tonight = o["tonight"].to<JsonArray>(), house = o["house"].to<JsonArray>();
      char text[16];
      for (int i = 0; i < ntonight_[b]; i++) { JsonObject e = tonight.add<JsonObject>(); scoreText(tonight_[b][i].score, game, mode, text, sizeof(text)); e["name"] = tonight_[b][i].name; e["text"] = text; }
      if (record_[b].name[0]) { JsonObject e = house.add<JsonObject>(); scoreText(record_[b].score, game, mode, text, sizeof(text)); e["name"] = record_[b].name; e["text"] = text; }
    }
    send(fd, d);
  }

  void flush(bool force) {
    if (!dirty_ && !force) return;
    dirty_ = false; stateAt_ = now_;
    for (Guest& g : guests_) if (g.used && here(g)) sendState(g);
  }

  // Each stick's part for `need` players, and its name, for the app's picture of the sticks.
  void layout(JsonArray sticks, int need, bool row) {
    for (int k = 0; k < nline_; k++) {
      JsonObject o = sticks.add<JsonObject>();
      int lane = -1, meter = -1;
      for (int p = 0; p < need && p < 2; p++) { if (lane_[p] == k) lane = p; if (meter_[p] == k) meter = p; }
      if (row) { o["role"] = line_[k].home ? "row" : "none"; o["seat"] = -1; }
      else { o["role"] = lane >= 0 ? "lane" : meter >= 0 ? "meter" : "none"; o["seat"] = lane >= 0 ? lane : meter; }
      o["name"] = line_[k].name; o["home"] = line_[k].home;
    }
  }

  void sendState(Guest& me) {
    JsonDocument d;
    char text[24];
    d["t"] = "state"; d["stick"] = true; d["live"] = live(); d["sticks"] = nline_;
    d["phase"] = phase_ == IDLE ? "idle" : phase_ == READY ? "ready" : phase_ == ROUND ? "round" : "result";

    if (phase_ == IDLE) d["round"] = nullptr;
    else {
      JsonObject r = d["round"].to<JsonObject>();
      const int mode = roundMode_;
      const int game = round_.game;
      const ModeDef& md = def(game, mode);
      r["game"] = GAMES[game].id; r["mode"] = md.id; r["label"] = md.label; r["team"] = md.team; r["ghost"] = nullptr;
      r["phase"] = d["phase"];
      JsonObject v = r["view"].to<JsonObject>();
      bool sim = phase_ != READY && round_.made();
      static const char* PHASES[5] = {"practice", "warmup", "countdown", "play", "done"};
      v["phase"] = sim ? PHASES[round_.phase()] : "ready";
      v["left"] = sim ? round_.left() : 0; v["of"] = sim ? round_.length() : 0;
      v["turn"] = !sim || mode != puff::COOP ? -1 : game == PUFF ? round_.p->turn : game == UPANDOVER ? upandover::turnOf(*round_.u) : -1;
      if (game == LANDING) {
        v["drop"] = sim ? round_.l->drop : 0;
        JsonArray drops = v["drops"].to<JsonArray>(), won = v["won"].to<JsonArray>();
        for (int p = 0; p < nplayers_ && p < 2; p++) {
          JsonArray mine = drops.add<JsonArray>();
          for (int i = 0; sim && i < round_.l->players[p].ndrops; i++) mine.add(round_.l->players[p].drops[i]);
          won.add(sim ? round_.l->players[p].won : 0);
        }
      } else if (game == UPANDOVER) {
        v["lives"] = sim && mode == puff::COOP ? round_.u->lives : -1;
        v["total"] = sim && round_.u->total < upandover::NO_END ? round_.u->total : 0;
        JsonArray done = v["done"].to<JsonArray>();
        for (int p = 0; p < nplayers_ && p < 2; p++) done.add(sim ? upandover::pulseOf(*round_.u, p).done : 0);
      } else if (game == BATON) {
        JsonArray on = v["on"].to<JsonArray>();
        for (int p = 0; p < nplayers_ && p < 2; p++) on.add(sim && round_.b->players[p].on);
      } else if (game == BONFIRE) {
        JsonArray heights = v["heights"].to<JsonArray>(), teams = v["teams"].to<JsonArray>(), hits = v["hits"].to<JsonArray>();
        const int fires = mode == bonfire::SIDES ? 2 : 1;
        for (int t = 0; t < fires; t++) heights.add(sim ? floor(round_.f->fires[t].h * 1000 + 0.5) / 1000 : 0.0);
        for (int p = 0; p < nplayers_; p++) { teams.add(sim ? round_.f->players[p].team : p % fires); hits.add(sim ? round_.f->players[p].hits : 0); }
        v["bpm"] = sim ? (int)floor(bonfire::bpmOf(*round_.f) + 0.5) : (int)bonfire::BPM0;
      }
      JsonArray scores = v["scores"].to<JsonArray>(), mults = v["mults"].to<JsonArray>(), players = r["players"].to<JsonArray>();
      for (int p = 0; p < nplayers_; p++) {
        const Guest& g = guests_[players_[p]];
        int score = sim ? round_.score(p) : 0, mult = sim && game == PUFF ? puff::emberOf(*round_.p, p).mult : 1;
        scores.add(score); mults.add(mult);
        JsonObject o = players.add<JsonObject>();
        scoreText(score, game, mode, text, sizeof(text));
        const int stick = GAMES[game].row || p > 1 || lane_[p] < 0 ? -1 : lane_[p];
        o["name"] = g.name; o["color"] = colors_[g.color].id; o["away"] = !here(g); o["left"] = (bool)gone_[p];
        o["stick"] = stick >= 0 ? stick : 0; o["score"] = score; o["text"] = text; o["mult"] = mult;
        if (stick >= 0) o["on"] = line_[stick].name;
      }
    }

    if (!table_) d["table"] = nullptr;
    else {
      JsonObject t = d["table"].to<JsonObject>();
      const ModeDef& md = def(game_, mode_);
      int hereCount = 0;
      for (int i = 0; i < nseats_; i++) if (here(guests_[seats_[i]])) hereCount++;
      t["game"] = GAMES[game_].id; t["mode"] = md.id; t["need"] = md.min; t["max"] = mostOf(game_);
      t["canStart"] = canStart(); t["waiting"] = md.min > hereCount ? md.min - hereCount : 0;
      JsonArray seats = t["seats"].to<JsonArray>();
      layout(t["sticks"].to<JsonArray>(), nseats_ > md.min ? nseats_ : md.min, GAMES[game_].row);
      t["pick"] = !GAMES[game_].row;                   // a seated player may choose their stick
      for (int i = 0; i < nseats_; i++) {
        const Guest& g = guests_[seats_[i]];
        const int stick = GAMES[game_].row || i > 1 || lane_[i] < 0 ? -1 : lane_[i];
        JsonObject o = seats.add<JsonObject>();
        o["name"] = g.name; o["color"] = colors_[g.color].id; o["away"] = !here(g); o["stick"] = stick >= 0 ? stick : 0;
        if (stick >= 0) o["on"] = line_[stick].name;
      }
    }

    layout(d["layout"].to<JsonArray>(), 2, false);     // before anyone sits: where two players would be
    JsonArray wins = d["wins"].to<JsonArray>();
    for (int i = 0; i < nwins_; i++) { JsonObject o = wins.add<JsonObject>(); o["name"] = wins_[i].name; o["color"] = colors_[wins_[i].color].id; o["wins"] = wins_[i].wins; }
    JsonObject records = d["records"].to<JsonObject>();
    for (int k = 0; k < NGAMES; k++) if (record_[k * 2].name[0]) { JsonObject o = records[GAMES[k].id].to<JsonObject>(); scoreText(record_[k * 2].score, k, puff::SOLO, text, sizeof(text)); o["name"] = record_[k * 2].name; o["text"] = text; }
    JsonArray people = d["people"].to<JsonArray>();
    JsonObject you = d["you"].to<JsonObject>(), taken = you["taken"].to<JsonObject>();
    for (const Guest& g : guests_) {
      if (!g.used || !g.name[0]) continue;
      if (here(g)) { JsonObject o = people.add<JsonObject>(); o["name"] = g.name; o["color"] = colors_[g.color].id; }
      if (present(g)) taken[colors_[g.color].id] = g.name;
    }
    you["name"] = me.name; you["color"] = colors_[me.color].id; you["seat"] = seatOf(me); you["player"] = playerOf(me);
    if (!me.tut || !me.tutSim) you["tut"] = nullptr;
    else {
      JsonObject t = you["tut"].to<JsonObject>();
      const int game = me.tutSim->game;
      t["game"] = GAMES[game].id; t["stick"] = me.tutStick; t["step"] = me.tutStep; t["done"] = me.tutDone;
      t["on"] = me.tutStick >= 0 && me.tutStick < nline_ ? line_[me.tutStick].name : "";
      if (game == PUFF || game == BATON) t["value"] = (me.tutTicks / 10) / 10.0; else t["value"] = me.tutTicks;
    }
    if (!me.result.on) you["result"] = nullptr;
    else {
      const Result& s = me.result;
      JsonObject r = you["result"].to<JsonObject>();
      r["game"] = GAMES[s.game].id; r["mode"] = def(s.game, s.mode).id; r["label"] = def(s.game, s.mode).label; r["title"] = s.title;
      if (s.won < 0) r["won"] = nullptr; else r["won"] = s.won == 1;
      scoreText(s.score, s.game, s.mode, text, sizeof(text));
      r["score"] = s.score; r["text"] = text; r["mine"] = s.mine; r["record"] = s.record; r["better"] = s.better;
      if (s.hasBest) { scoreText(s.best, s.game, s.mode, text, sizeof(text)); r["best"] = text; } else r["best"] = nullptr;
      if (s.hasOld) { JsonObject o = r["old"].to<JsonObject>(); scoreText(s.oldScore, s.game, s.mode, text, sizeof(text)); o["name"] = s.oldName; o["score"] = s.oldScore; o["text"] = text; } else r["old"] = nullptr;
      JsonArray bars = r["bars"].to<JsonArray>();
      for (int b = 0; b < s.nbars; b++) {
        JsonObject o = bars.add<JsonObject>();
        scoreText(s.bars[b].score, s.game, s.mode, text, sizeof(text));
        o["name"] = s.bars[b].name; o["score"] = s.bars[b].score; o["text"] = text;
        JsonArray cs = o["colors"].to<JsonArray>();
        for (int c = 0; c < s.bars[b].ncolors; c++) cs.add(colors_[s.bars[b].colors[c]].id);
      }
    }
    send(me.fd, d);
  }

  uint32_t next() { return (uint32_t)(rnd(rng_) * 4294967296.0); }

  Io io_ = {};
  bool begun_ = false;
  uint32_t rng_ = 1, now_ = 0;
  char* text_ = nullptr;
  Color colors_[6];
  Guest guests_[MAX_GUESTS];
  bool wasAway_[MAX_GUESTS] = {};

  char group_[9] = "";                   // the group the games are played in; empty: the largest one
  StickRef line_[MAX_LINE];
  int nline_ = 0, lane_[2] = {-1, -1}, meter_[2] = {-1, -1};
  int home_[MAX_LINE] = {}, nhome_ = 0;
  uint32_t lineAt_ = 0, laneAt_ = 0, miniAt_ = 0, stateAt_ = 0;
  uint16_t seq_ = 0;

  bool table_ = false;
  uint8_t game_ = PUFF, mode_ = 0;
  int8_t seats_[MAX_SEATS] = {};
  int nseats_ = 0;
  uint32_t tableAt_ = 0;

  Phase phase_ = IDLE;
  Sim round_;
  uint8_t roundMode_ = 0;
  int8_t players_[MAX_SEATS] = {};
  bool gone_[MAX_SEATS] = {};
  int nplayers_ = 0, rowS_ = 1;
  uint32_t roundT0_ = 0, startAt_ = 0, sceneAt_ = 0;
  int winColor_ = -1, winLane_ = -1, winSide_ = -1;

  Entry record_[NBOARDS] = {};
  Entry tonight_[NBOARDS][TONIGHT] = {};
  int ntonight_[NBOARDS] = {};
  struct Win { char name[41]; uint8_t color; int wins; };
  Win wins_[MAX_GUESTS] = {};
  int nwins_ = 0;
  bool dirty_ = false, wasLive_ = false;
};

}  // namespace gamehost
