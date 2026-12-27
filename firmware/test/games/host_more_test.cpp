// The room on the host stick (src/gamehost.h) with the three games drawn by the host: Up and Over,
// Baton and Bonfire. Pretend phones play whole rounds: a table that grows from one player to five,
// a race, a round together, a slide, a fire for everyone and two fires, tutorials, and leaving.
#include <map>
#include <string>
#include <vector>

#include "../../src/gamehost.h"

using namespace gamehost;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

struct World {
  std::map<int, std::vector<std::string>> phone;
  std::map<int, JsonDocument> state;
  std::map<int, int> tut;                               // tutorials: what the phone was last told
  std::map<std::string, Lane> lane;
  int nsticks = 11, home = 5;
  size_t longest = 0;
  long drawn = 0;
  std::string group;
};

static float canvas[1008 * 3];
static uint8_t bytes[1008 * 3];

static void toPhone(void* ctx, int fd, const char* text, size_t len) {
  World& w = *(World*)ctx;
  w.phone[fd].push_back(std::string(text, len));
  if (len > w.longest) w.longest = len;
  JsonDocument d;
  if (deserializeJson(d, text, len)) { printf("FAIL: not JSON: %.80s\n", text); fails++; return; }
  if (!strcmp(d["t"] | "", "state")) w.state[fd] = d;
}
static void toStick(void* ctx, const char* id, const uint8_t* p, size_t len) {
  World& w = *(World*)ctx;
  Lane l; uint16_t seq;
  if (len > LANE_MAX || !decode(p, len, &l, &seq)) { printf("FAIL: bad lane of %d bytes\n", (int)len); fails++; return; }
  w.lane[id] = l;
  if (l.kind != LANE_DRAW || seq % 5) return;
  // a drawn lane fits a short stick and a long one, inside the power each has
  for (int n : {396, 1008}) {
    Canvas s = {canvas, n, budgetBytes(n, n > 600 ? 3000 : 2600), 50};
    clear(s); draw(l, s); finish(s, bytes);
    long sum = 0;
    for (int k = 0; k < n * 3; k++) sum += bytes[k];
    if (sum > s.budget + 1) { printf("FAIL: a drawn lane over the budget\n"); fails++; }
    w.drawn++;
  }
}
static int line(void* ctx, const char* group, StickRef* out, int max) {
  World& w = *(World*)ctx;
  w.group = group;
  int n = w.nsticks < max ? w.nsticks : max;
  for (int i = 0; i < n; i++) { snprintf(out[i].id, sizeof(out[i].id), "stick%d", i); out[i].leds = 396; snprintf(out[i].name, sizeof(out[i].name), "Stick %d", i + 1); out[i].home = i < w.home; }
  return n;
}
static bool load(void*, const char*, char*, size_t, int*) { return false; }
static void save(void*, const char*, const char*, int) {}

static World w;
static Host host;
static uint32_t now = 1000;
static const int PHONES = 5;

static void say(int fd, const std::string& json) {
  JsonDocument d;
  deserializeJson(d, json);
  host.message(fd, d.as<JsonObjectConst>(), now);
}
static bool got(int fd, const char* part) { for (auto& s : w.phone[fd]) if (s.find(part) != std::string::npos) return true; return false; }
static const char* phaseOf(int fd) { return w.state[fd]["phase"] | ""; }
static const char* viewOf(int fd) { return w.state[fd]["round"]["view"]["phase"] | ""; }

// One step of 10 ms. `bot`: what the phones do in it.
template <class F> static void run(uint32_t ms, F bot) {
  for (uint32_t t = 0; t < ms; t += 10) {
    now += 10;
    if (now % 2000 == 0) for (int fd = 1; fd <= PHONES; fd++) say(fd, "{\"t\":\"ping\",\"c\":1}");
    bot();
    host.loop(now);
  }
}
static void run(uint32_t ms) { run(ms, [] {}); }
template <class F> static void untilResult(int fd, uint32_t most, F bot) {
  for (uint32_t t = 0; t < most && strcmp(phaseOf(fd), "result"); t += 10) run(10, bot);
}

int main() {
  Io io = {&w, toPhone, toStick, line, load, save};
  host.begin(io, 777);
  const char* names[PHONES] = {"ana", "bo", "cy", "di", "eve"};
  for (int fd = 1; fd <= PHONES; fd++) say(fd, std::string("{\"t\":\"hello\",\"name\":\"") + names[fd - 1] + "\",\"group\":\"tree\"}");
  CHECK(got(1, "\"name\":\"Up and Over\"") && got(1, "\"name\":\"Baton\"") && got(1, "\"name\":\"Bonfire\"") && got(1, "\"id\":\"bonfire-sides\""), "the welcome or the boards lack a game");
  CHECK(w.longest < TEXT_BYTES - 600, "the longest message is %d bytes of %d", (int)w.longest, (int)TEXT_BYTES);
  CHECK(w.state[1]["sticks"] == 11 && w.group == "tree", "eleven sticks, in the phone's group (%s)", w.group.c_str());

  // a table for one has room for a second player, who turns it into a game for two
  say(1, "{\"t\":\"sit\",\"game\":\"puff\"}");
  CHECK(!strcmp(w.state[2]["table"]["mode"] | "", "solo") && w.state[2]["table"]["max"] == 2 && w.state[2]["table"]["need"] == 1, "a solo table has room for a second player");
  say(2, "{\"t\":\"sit\",\"game\":\"puff\"}");
  CHECK(!strcmp(w.state[1]["table"]["mode"] | "", "versus") && w.state[2]["you"]["seat"] == 1, "the second player was not seated");

  // Up and Over: the table moves, the race runs along the five home sticks
  say(1, "{\"t\":\"sit\",\"game\":\"upandover\"}");
  CHECK(!strcmp(w.state[2]["table"]["game"] | "", "upandover") && !strcmp(w.state[2]["table"]["mode"] | "", "versus") && w.state[2]["table"]["pick"] == false, "the table did not move to Up and Over");
  CHECK(!strcmp(w.state[1]["table"]["sticks"][4]["role"] | "", "row") && !strcmp(w.state[1]["table"]["sticks"][5]["role"] | "", "none"), "the row is the home group");
  say(1, "{\"t\":\"start\"}");
  run(800);
  CHECK(w.lane["stick0"].kind == LANE_FILL && w.lane["stick4"].kind == LANE_FILL && w.lane["stick2"].kind == LANE_BLACK && w.lane["stick7"].kind == LANE_DARK, "ready: each racer's end of the row");
  // ANA taps every end on time, BO a little late and misses some
  auto race = [] {
    const upandover::State* st = host.round().u;
    if (!st || host.phase() != 2) return;
    static int skip[2] = {0, 0}, seen[2] = {-1, -1};
    for (int p = 0; p < st->nplayers; p++) {
      const int q = upandover::pulseFor(*st, p);
      const upandover::Pulse& u = st->pulses[q];
      if (u.finished >= 0 || upandover::ownerOf(*st, q, u.leg) != p || u.early) continue;
      if (seen[p] != u.leg) { seen[p] = u.leg; skip[p] = p == 1 && u.leg % 4 == 3; }
      if (!skip[p] && upandover::eta(*st, q) <= (p == 0 ? 2 : 9)) say(p + 1, "{\"t\":\"tap\"}");
    }
  };
  run(1000 + 3100, race);
  CHECK(!strcmp(viewOf(1), "play") && w.lane["stick0"].kind == LANE_DRAW, "the race did not start: %s", viewOf(1));
  CHECK(w.state[1]["round"]["view"]["total"] == 20, "legs on five sticks: %d", w.state[1]["round"]["view"]["total"].as<int>());
  untilResult(1, 95000, race);
  {
    JsonObjectConst a = w.state[1]["you"]["result"], b = w.state[2]["you"]["result"];
    printf("Up and Over, a race: ANA %s, BO %s, \"%s\"\n", a["text"] | "", b["text"] | "", b["title"] | "");
    CHECK(a["won"] == true && b["won"] == false && !strcmp(b["title"] | "", "ANA wins") && strstr(a["text"] | "", " s"), "the race result");
    CHECK(got(1, "\"how\":\"good\"") && got(2, "\"how\":\"miss\"") && got(1, "\"voice\":\"over\"") && got(2, "\"voice\":\"stall\""), "words and sounds of the race");
    CHECK(strstr(w.state[1]["records"]["upandover"]["text"] | "", " s"), "the record is a time");
  }
  // together: one light, three misses end it
  say(1, "{\"t\":\"mode\",\"id\":\"coop\"}");
  say(1, "{\"t\":\"start\"}");
  untilResult(1, 160000, race);
  CHECK(!strcmp(w.state[2]["you"]["result"]["title"] | "", "Together") && w.state[2]["you"]["result"]["bars"].size() == 1 && w.state[2]["you"]["result"]["score"].as<int>() > 3, "together: %s, %d", w.state[2]["you"]["result"]["title"] | "", w.state[2]["you"]["result"]["score"].as<int>());
  CHECK(!strcmp(w.state[2]["you"]["result"]["bars"][0]["name"] | "", "ANA + BO"), "the pair's name: %s", w.state[2]["you"]["result"]["bars"][0]["name"] | "");

  // Baton: each on a stick of their own with the score beside it; ANA follows the mark, BO is a little off
  say(1, "{\"t\":\"seen\"}"); say(2, "{\"t\":\"seen\"}");
  say(1, "{\"t\":\"sit\",\"game\":\"baton\"}");
  say(1, "{\"t\":\"mode\",\"id\":\"versus\"}");
  CHECK(!strcmp(w.state[1]["table"]["sticks"][1]["role"] | "", "lane") && !strcmp(w.state[1]["table"]["sticks"][0]["role"] | "", "meter") && w.state[1]["table"]["pick"] == true, "Baton's lanes");
  say(2, "{\"t\":\"start\"}");
  auto follow = [] {
    const baton::State* st = host.round().b;
    if (!st || host.phase() != 2 || now % 30) return;
    char text[64];
    snprintf(text, sizeof(text), "{\"t\":\"slide\",\"y\":%.3f}", baton::markOf(*st, 0)); say(1, text);
    snprintf(text, sizeof(text), "{\"t\":\"slide\",\"y\":%.3f}", baton::markOf(*st, 1) + (now % 4000 < 1500 ? 0.12 : 0.0)); say(2, text);
  };
  run(1700 + 3100 + 2000, follow);
  CHECK(!strcmp(viewOf(1), "play") && w.lane["stick1"].kind == LANE_DRAW && w.lane["stick0"].kind == LANE_METER && w.lane["stick3"].kind == LANE_DRAW, "Baton in play");
  untilResult(1, 50000, follow);
  {
    JsonObjectConst a = w.state[1]["you"]["result"], b = w.state[2]["you"]["result"];
    printf("Baton: ANA %s, BO %s\n", a["text"] | "", b["text"] | "");
    CHECK(a["won"] == true && a["score"].as<int>() > 850 && b["score"].as<int>() < a["score"].as<int>() && strstr(a["text"] | "", "%"), "the Baton result");
    CHECK(got(1, "\"voice\":\"tune\"") && got(1, "\"at\":") && got(2, "\"how\":\"off\""), "the tune and the words");
  }

  // Bonfire: everyone at one fire, on every home stick
  for (int fd = 1; fd <= 2; fd++) say(fd, "{\"t\":\"seen\"}");
  say(1, "{\"t\":\"sit\",\"game\":\"bonfire\"}");
  for (int fd = 3; fd <= PHONES; fd++) say(fd, "{\"t\":\"sit\",\"game\":\"bonfire\"}");
  CHECK(w.state[5]["table"]["seats"].size() == 5 && !strcmp(w.state[5]["table"]["mode"] | "", "room") && w.state[5]["table"]["canStart"] == true && w.state[5]["table"]["max"] == 8, "five at the fire");
  run(100);
  CHECK(w.lane["stick3"].kind == LANE_FILL, "seat glow on the row");
  say(3, "{\"t\":\"start\"}");
  static int skipSide = -1;
  auto beat = [] {
    const bonfire::State* st = host.round().f;
    if (!st || host.phase() != 2) return;
    static int did[8] = {-9, -9, -9, -9, -9, -9, -9, -9};
    for (int p = 0; p < st->nplayers; p++) {
      if (st->players[p].team == skipSide) continue;
      if (did[p] != st->beat.n && bonfire::toNext(*st) <= 3 + p) { did[p] = st->beat.n; say(p + 1, "{\"t\":\"tap\"}"); }
    }
  };
  run(1700 + 3100 + 8000, beat);
  CHECK(!strcmp(viewOf(4), "play") && w.lane["stick0"].kind == LANE_DRAW && w.lane["stick4"].kind == LANE_DRAW && w.lane["stick5"].kind == LANE_DARK, "the fire on the row");
  CHECK(w.state[4]["round"]["view"]["heights"].size() == 1 && w.state[4]["round"]["view"]["heights"][0].as<double>() > 0.3 && w.state[4]["round"]["view"]["hits"][3].as<int>() > 5, "the fire did not rise: %.3f", w.state[4]["round"]["view"]["heights"][0].as<double>());
  say(5, "{\"t\":\"leave\"}");
  CHECK(!strcmp(phaseOf(1), "round") && got(1, "EVE left the fire.") && w.state[5]["you"]["player"] == -1, "one leaves, the fire burns on");
  untilResult(1, 60000, beat);
  {
    JsonObjectConst a = w.state[1]["you"]["result"];
    printf("Bonfire, everyone: %d, \"%s\", %s\n", a["score"].as<int>(), a["title"] | "", a["bars"][0]["name"] | "");
    CHECK(!strcmp(a["title"] | "", "Together") && a["won"].isNull() && a["score"].as<int>() > 400 && a["bars"][0]["colors"].size() == 5, "the fire's result");
    CHECK(w.state[5]["you"]["result"].isNull(), "the one who left has no result");
    CHECK(got(1, "\"voice\":\"beat\"") && got(1, "\"voice\":\"rain\"") && got(1, "\"voice\":\"hiss\""), "the fire's sounds");
  }
  // two fires: one side taps, the other does not
  for (int fd = 1; fd <= 4; fd++) say(fd, "{\"t\":\"seen\"}");
  CHECK(w.state[1]["table"]["seats"].size() == 4, "four still at the table");
  say(1, "{\"t\":\"mode\",\"id\":\"sides\"}");
  say(1, "{\"t\":\"start\"}");
  skipSide = 1;
  untilResult(1, 70000, beat);
  {
    JsonObjectConst a = w.state[1]["you"]["result"], b = w.state[2]["you"]["result"];
    printf("Bonfire, two fires: %s %d, %s %d\n", a["bars"][0]["name"] | "", a["bars"][0]["score"].as<int>(), a["bars"][1]["name"] | "", a["bars"][1]["score"].as<int>());
    CHECK(a["won"] == true && b["won"] == false && !strcmp(b["title"] | "", "The other fire wins") && a["bars"].size() == 2 && !strcmp(a["bars"][0]["name"] | "", "ANA + CY") && b["mine"] == 1, "two fires");
    int wins = 0;
    for (JsonObjectConst o : w.state[1]["wins"].as<JsonArrayConst>()) if (!strcmp(o["name"] | "", "CY")) wins = o["wins"];
    CHECK(wins == 1, "a win for each of the winning side");
  }
  run(4000);
  for (int fd = 1; fd <= 4; fd++) { say(fd, "{\"t\":\"seen\"}"); say(fd, "{\"t\":\"stand\"}"); }
  run(300);
  CHECK(!host.live(), "still live after everyone stood up");

  // the three tutorials, each on one stick
  say(1, "{\"t\":\"tut\",\"game\":\"upandover\"}");
  say(2, "{\"t\":\"tut\",\"game\":\"bonfire\"}");
  say(3, "{\"t\":\"tut\",\"game\":\"baton\"}");
  say(3, "{\"t\":\"mini\",\"on\":true}");
  run(300);
  CHECK(w.state[1]["you"]["tut"]["stick"] != w.state[2]["you"]["tut"]["stick"] && w.state[2]["you"]["tut"]["stick"] != w.state[3]["you"]["tut"]["stick"], "tutorials share a stick");
  // (the host keeps its tutorials to itself: the phones here tap by the clock and the words they are sent)
  for (int i = 0; i < 6000 && !((w.state[1]["you"]["tut"]["done"] | false) && (w.state[2]["you"]["tut"]["done"] | false) && (w.state[3]["you"]["tut"]["done"] | false)); i++) {
    run(10);
    // Up and Over: a leg takes 1.5 s at first and gets faster by 8% an end taken on time; a tap every end, timed from the last
    static double due = 1500, legT = 1500; static uint32_t t0 = now - 300;
    if (!(w.state[1]["you"]["tut"]["done"] | false) && now - t0 >= (uint32_t)due - 20) { say(1, "{\"t\":\"tap\"}"); legT = legT * 0.92 < 500 ? 500 : legT * 0.92; due += legT; }
    // Bonfire: the beat is 90 a minute before a round, from the tutorial's start
    static int beats = 0;
    if (!(w.state[2]["you"]["tut"]["done"] | false) && (now - t0) >= (uint32_t)((beats + 1) * 60000 / 90) - 20) { beats++; say(2, "{\"t\":\"tap\"}"); }
    // Baton: the opening phrase, looped: the first note's height for two beats is enough to learn each step
    if (now % 30 == 0 && !(w.state[3]["you"]["tut"]["done"] | false)) {
      const double beat = 60.0 / 96, t = fmod((now - t0) / 1000.0, 12 * beat);
      char text[64]; snprintf(text, sizeof(text), "{\"t\":\"slide\",\"y\":%.3f}", baton::markAt(t, 0, true)); say(3, text);
    }
  }
  CHECK(w.state[1]["you"]["tut"]["done"] == true && w.state[1]["you"]["tut"]["value"] == 4, "Up and Over tutorial: step %d, value %d", w.state[1]["you"]["tut"]["step"].as<int>(), w.state[1]["you"]["tut"]["value"].as<int>());
  CHECK(w.state[2]["you"]["tut"]["done"] == true && w.state[2]["you"]["tut"]["value"] == 8, "Bonfire tutorial: step %d, value %d", w.state[2]["you"]["tut"]["step"].as<int>(), w.state[2]["you"]["tut"]["value"].as<int>());
  CHECK(w.state[3]["you"]["tut"]["done"] == true && w.state[3]["you"]["tut"]["value"] == 5, "Baton tutorial: step %d, value %.1f", w.state[3]["you"]["tut"]["step"].as<int>(), w.state[3]["you"]["tut"]["value"].as<double>());
  CHECK(got(3, "\"t\":\"mini\""), "no live picture of a drawn lane");
  for (int fd = 1; fd <= 3; fd++) say(fd, "{\"t\":\"tutend\"}");
  run(300);
  CHECK(!host.live(), "still live after the tutorials");

  // a stop in the middle of everything frees what was made
  say(1, "{\"t\":\"sit\",\"game\":\"bonfire\"}"); say(1, "{\"t\":\"start\"}"); say(4, "{\"t\":\"tut\",\"game\":\"baton\"}");
  run(3000);
  host.stop();
  CHECK(!host.live(), "stop");

  printf("%ld drawn lanes kept inside the budget, longest message %d bytes\n", w.drawn, (int)w.longest);
  if (fails) { printf("%d checks failed\n", fails); return 1; }
  printf("ok\n");
  return 0;
}
