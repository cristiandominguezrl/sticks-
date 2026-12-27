// The room on the host stick (src/gamehost.h), with pretend phones and sticks: a tutorial, a table,
// a round of two, the result, tonight's scores, the record, and a player who leaves.
#include <map>
#include <string>
#include <vector>

#include "../../src/gamehost.h"

using namespace gamehost;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static int homeSticks = 99;

struct World {
  std::map<int, std::vector<std::string>> phone;        // every text a phone got
  std::map<int, JsonDocument> state;                    // its last state
  std::map<int, std::string> token;
  std::map<int, int> minis;
  std::map<std::string, Lane> lane;                     // each stick's last lane
  std::map<std::string, int> packets;
  int nsticks = 4;
  std::string savedName; int savedScore = 0, saves = 0;
};

static void toPhone(void* ctx, int fd, const char* text, size_t len) {
  World& w = *(World*)ctx;
  w.phone[fd].push_back(std::string(text, len));
  JsonDocument d;
  if (deserializeJson(d, text, len)) { printf("FAIL: not JSON: %.80s\n", text); fails++; return; }
  if (!strcmp(d["t"] | "", "state")) w.state[fd] = d;
  if (!strcmp(d["t"] | "", "welcome")) w.token[fd] = d["token"] | "";
  if (!strcmp(d["t"] | "", "mini")) w.minis[fd]++;
}
static void toStick(void* ctx, const char* id, const uint8_t* p, size_t len) {
  World& w = *(World*)ctx;
  Lane l; uint16_t seq;
  if (!decode(p, len, &l, &seq)) { printf("FAIL: bad lane\n"); fails++; return; }
  w.lane[id] = l; w.packets[id]++;
}
static int line(void* ctx, const char*, StickRef* out, int max) {
  World& w = *(World*)ctx;
  int n = w.nsticks < max ? w.nsticks : max;
  for (int i = 0; i < n; i++) { snprintf(out[i].id, sizeof(out[i].id), "stick%d", i); out[i].leds = 396; snprintf(out[i].name, sizeof(out[i].name), "Stick %d", i + 1); out[i].home = i < homeSticks; }
  return n;
}
static bool load(void*, const char*, char*, size_t, int*) { return false; }
static void save(void* ctx, const char*, const char* name, int score) { World& w = *(World*)ctx; w.savedName = name; w.savedScore = score; w.saves++; }

static World w;
static Host host;
static uint32_t now = 1000;

static void say(int fd, const char* json) {
  JsonDocument d;
  deserializeJson(d, json);
  host.message(fd, d.as<JsonObjectConst>(), now);
}
static void run(uint32_t ms, int tapEvery0 = 0, int tapEvery1 = 0) {
  for (uint32_t t = 0; t < ms; t += 10) {
    now += 10;
    if (now % 2000 == 0) { say(1, "{\"t\":\"ping\",\"c\":1}"); say(2, "{\"t\":\"ping\",\"c\":1}"); if (w.token.count(7)) say(7, "{\"t\":\"ping\",\"c\":1}"); }
    if (tapEvery0 && now % tapEvery0 == 0) say(1, "{\"t\":\"tap\"}");
    if (tapEvery1 && now % tapEvery1 == 0) say(2, "{\"t\":\"tap\"}");
    host.loop(now);
  }
}
static bool got(int fd, const char* part) { for (auto& s : w.phone[fd]) if (s.find(part) != std::string::npos) return true; return false; }

int main() {
  Io io = {&w, toPhone, toStick, line, load, save};
  host.begin(io, 4242);
  CHECK(!host.live(), "live before anyone came");

  say(1, "{\"t\":\"hello\",\"name\":\"cris\",\"color\":\"pink\"}");
  say(2, "{\"t\":\"hello\",\"name\":\"<b>sam</b> the second\",\"color\":\"pink\"}");
  CHECK(w.token[1].size() == 12 && w.token[1] != w.token[2], "tokens");
  CHECK(!strcmp(w.state[1]["you"]["name"] | "", "CRIS"), "name %s", w.state[1]["you"]["name"] | "");
  CHECK(!strcmp(w.state[2]["you"]["name"] | "", "BSAM/B THE"), "cleaned name '%s'", w.state[2]["you"]["name"] | "");
  CHECK(strcmp(w.state[2]["you"]["color"] | "", "pink"), "second guest got the taken colour");
  say(2, "{\"t\":\"me\",\"name\":\"Sam\"}");
  CHECK(got(1, "\"boards\"") && got(1, "\"name\":\"Puff\"") && got(1, "#ff2d95"), "no boards or no catalog");

  // a tutorial: three taps, then the light between the lines for five seconds
  say(1, "{\"t\":\"tut\",\"game\":\"puff\"}");
  say(1, "{\"t\":\"mini\",\"on\":true}");
  run(300);
  CHECK(host.live() && w.state[1]["you"]["tut"]["step"] == 1, "tutorial did not open");
  CHECK(w.lane["stick1"].kind == LANE_PUFF && w.lane["stick1"].phase == puff::PRACTICE, "tutorial not on the first lane stick");
  CHECK(w.lane["stick0"].kind == LANE_DARK, "another stick lit in a tutorial");
  CHECK(w.minis[1] > 2, "no live picture");
  run(20000, 400);
  CHECK(w.state[1]["you"]["tut"]["step"].as<int>() >= 2, "tutorial step %d", w.state[1]["you"]["tut"]["step"].as<int>());
  CHECK(got(1, "\"voice\":\"note\""), "no sound for a kick");
  say(1, "{\"t\":\"tutend\"}");
  run(200);
  CHECK(!host.live() && w.lane["stick1"].kind == LANE_DARK, "sticks not let go after the tutorial");

  // a table: solo for one, versus when a second sits
  say(1, "{\"t\":\"sit\",\"game\":\"puff\"}");
  CHECK(!strcmp(w.state[1]["table"]["mode"] | "", "solo") && w.state[1]["table"]["canStart"] == true, "solo table");
  CHECK(!strcmp(w.state[1]["table"]["sticks"][1]["role"] | "", "lane") && !strcmp(w.state[1]["table"]["sticks"][0]["role"] | "", "meter") && !strcmp(w.state[1]["table"]["sticks"][2]["role"] | "", "none"), "solo diagram");
  say(2, "{\"t\":\"sit\",\"game\":\"puff\"}");
  CHECK(!strcmp(w.state[2]["table"]["mode"] | "", "versus") && w.state[2]["you"]["seat"] == 1, "versus table");
  run(100);
  CHECK(w.lane["stick1"].kind == LANE_FILL && w.lane["stick2"].kind == LANE_FILL && w.lane["stick0"].kind == LANE_DARK, "seat glow");

  say(1, "{\"t\":\"start\"}");
  CHECK(!strcmp(w.state[2]["phase"] | "", "ready") && w.state[2]["you"]["player"] == 1, "ready");
  run(1700);
  CHECK(!strcmp(w.state[1]["round"]["view"]["phase"] | "", "countdown"), "countdown, got %s", w.state[1]["round"]["view"]["phase"] | "");
  CHECK(w.lane["stick0"].kind == LANE_METER && w.lane["stick3"].kind == LANE_METER, "meters");
  CHECK(w.lane["stick1"].kind == LANE_PUFF && w.lane["stick1"].phase == puff::COUNTDOWN, "countdown lane");
  run(3100);
  CHECK(!strcmp(w.state[1]["round"]["view"]["phase"] | "", "play"), "play");
  say(1, "{\"t\":\"sit\",\"game\":\"puff\"}");
  run(30000, 430, 900);
  int s0 = w.state[1]["round"]["view"]["scores"][0], s1 = w.state[1]["round"]["view"]["scores"][1];
  CHECK(s0 > 0, "player one scored nothing by tapping every 430 ms (%d, %d)", s0, s1);
  CHECK(w.lane["stick1"].kind == LANE_PUFF && w.lane["stick1"].ownMeter, "lane in play");
  run(31000, 430, 900);
  CHECK(!strcmp(w.state[1]["phase"] | "", "result") || !strcmp(w.state[1]["phase"] | "", "idle"), "round did not end: %s", w.state[1]["phase"] | "");
  JsonObjectConst r1 = w.state[1]["you"]["result"], r2 = w.state[2]["you"]["result"];
  CHECK(!r1.isNull() && !r2.isNull(), "no results");
  int a = r1["score"], b = r2["score"];
  printf("versus round: CRIS %d, SAM %d, title for CRIS \"%s\"\n", a, b, r1["title"] | "");
  CHECK(a != b ? (r1["won"] == (a > b) && r2["won"] == (b > a)) : r1["won"].isNull(), "who won");
  CHECK(r1["bars"].size() == 2 && r1["bars"][0]["score"].as<int>() >= r1["bars"][1]["score"].as<int>(), "bars");
  CHECK(w.saves == 1 && w.savedScore == (a > b ? a : b), "record not kept (%d saves)", w.saves);
  CHECK(w.state[1]["wins"].size() == (a != b ? 1u : 0u), "wins tonight");
  CHECK(got(1, "\"tonight\":[{\"name\""), "tonight's scores not sent");
  run(4000);
  CHECK(!strcmp(w.state[1]["phase"] | "", "idle") && !w.state[1]["table"].isNull() && !w.state[1]["you"]["result"].isNull(), "after the result the table stays and the result waits to be seen");
  say(1, "{\"t\":\"seen\"}");
  CHECK(w.state[1]["you"]["result"].isNull(), "seen");

  // a rematch, and one player leaves: the round ends for both, the table stays
  say(2, "{\"t\":\"start\"}");
  run(6000, 500, 500);
  CHECK(!strcmp(w.state[1]["phase"] | "", "round"), "rematch");
  say(2, "{\"t\":\"leave\"}");
  CHECK(!strcmp(w.state[1]["phase"] | "", "idle") && got(1, "SAM left. The round ended."), "leaving");
  CHECK(w.state[1]["table"]["seats"].size() == 2, "table after leaving");

  // together, then solo for one
  say(1, "{\"t\":\"mode\",\"id\":\"coop\"}");
  say(1, "{\"t\":\"start\"}");
  run(1700 + 3100 + 61000, 600, 600);
  CHECK(!strcmp(w.state[1]["you"]["result"]["title"] | "", "Together") && w.state[1]["you"]["result"]["bars"].size() == 1, "together result: %s", w.state[1]["you"]["result"]["title"] | "");
  CHECK(strstr(w.state[1]["you"]["result"]["text"] | "", " s"), "together score text");
  say(1, "{\"t\":\"mode\",\"id\":\"solo\"}");
  CHECK(w.state[1]["table"]["seats"].size() == 1 && w.state[2]["you"]["seat"] == -1, "solo keeps one seat");
  say(1, "{\"t\":\"stand\"}");
  run(4000);
  CHECK(!host.live(), "still live with nobody at the table");

  // a phone that comes back keeps its name; two sticks only: lanes, no meters
  say(7, (std::string("{\"t\":\"hello\",\"token\":\"") + w.token[1] + "\"}").c_str());
  CHECK(!strcmp(w.state[7]["you"]["name"] | "", "CRIS"), "token did not bring the guest back");
  w.nsticks = 2;
  say(7, "{\"t\":\"sit\",\"game\":\"puff\"}");
  say(7, "{\"t\":\"start\"}");
  run(6000);
  CHECK(w.lane["stick0"].kind == LANE_PUFF && !w.lane["stick0"].ownMeter, "two sticks: the score is on the lane");

  // picking a stick: seven on, five at home; a player takes one outside the home group, then the other player's
  say(7, "{\"t\":\"leave\"}");
  say(7, "{\"t\":\"stand\"}");
  run(4000);
  w.nsticks = 7; homeSticks = 5;
  say(7, "{\"t\":\"sit\",\"game\":\"puff\"}");
  say(2, "{\"t\":\"sit\",\"game\":\"puff\"}");
  CHECK(w.state[7]["table"]["sticks"].size() == 7 && !strcmp(w.state[7]["table"]["sticks"][1]["role"] | "", "lane") && !strcmp(w.state[7]["table"]["sticks"][3]["role"] | "", "lane") && !strcmp(w.state[7]["table"]["sticks"][6]["name"] | "", "Stick 7"), "seven sticks, lanes at home");
  say(7, "{\"t\":\"pick\",\"stick\":6}");
  CHECK(!strcmp(w.state[7]["table"]["sticks"][6]["role"] | "", "lane") && w.state[7]["table"]["sticks"][6]["seat"] == 0 && !strcmp(w.state[7]["table"]["sticks"][0]["role"] | "", "none"), "picked stick");
  CHECK(!strcmp(w.state[7]["table"]["sticks"][3]["role"] | "", "lane") && !strcmp(w.state[7]["table"]["sticks"][4]["role"] | "", "meter"), "the other player keeps their place and score");
  say(2, "{\"t\":\"pick\",\"stick\":6}");
  CHECK(w.state[7]["table"]["sticks"][6]["seat"] == 1 && w.state[7]["table"]["sticks"][1]["seat"] == 0 && !strcmp(w.state[7]["table"]["sticks"][1]["role"] | "", "lane"), "taking the other player's stick sends them back to the game's choice");
  say(7, "{\"t\":\"start\"}");
  run(6000);
  CHECK(w.lane["stick6"].kind == LANE_PUFF && !w.lane["stick6"].ownMeter && w.lane["stick1"].kind == LANE_PUFF && w.lane["stick5"].kind == LANE_DARK && w.lane["stick2"].kind == LANE_BLACK, "round on picked sticks");

  // Stick the Landing: the tutorial, then a round of two on the same table
  say(7, "{\"t\":\"leave\"}");
  run(200);
  say(7, "{\"t\":\"sit\",\"game\":\"landing\"}");
  CHECK(!strcmp(w.state[2]["table"]["game"] | "", "landing") && w.state[2]["you"]["seat"] == 1, "a seated player moves the table to another game, and the other follows");
  CHECK(got(7, "\"name\":\"Stick the Landing\"") && got(7, "\"id\":\"landing-pairs\""), "the second game is not in the welcome or the boards");
  say(7, "{\"t\":\"tut\",\"game\":\"landing\"}");
  for (int i = 0; i < 4000 && !(w.state[7]["you"]["tut"]["done"] | false); i++) {
    run(10);
    const Lane& l = w.lane["stick1"];
    if (l.kind == LANE_LAND && l.npuffs == landing::FALL && l.y - l.wc < 0.08f) say(7, "{\"t\":\"tap\"}");
  }
  CHECK(w.state[7]["you"]["tut"]["done"] == true && w.state[7]["you"]["tut"]["value"] == 3 && !strcmp(w.state[7]["you"]["tut"]["game"] | "", "landing"), "landing tutorial: value %d", w.state[7]["you"]["tut"]["value"].as<int>());
  CHECK(got(7, "\"how\":\"stop\"") && got(7, "\"voice\":\"step\"") && got(7, "\"voice\":\"let\""), "landing feedback and sounds");
  say(7, "{\"t\":\"tutend\"}");
  say(7, "{\"t\":\"pick\",\"stick\":1}");
  say(7, "{\"t\":\"start\"}");
  run(1700 + 3100);
  CHECK(!strcmp(w.state[7]["round"]["game"] | "", "landing") && !strcmp(w.state[7]["round"]["view"]["phase"] | "", "play"), "landing round did not start: %s", w.state[7]["round"]["view"]["phase"] | "");
  for (int i = 0; i < 4000 && strcmp(w.state[7]["phase"] | "", "result"); i++) {
    run(10);
    const Lane& a = w.lane["stick1"];
    const Lane& b2 = w.lane["stick6"];
    if (a.kind == LANE_LAND && a.npuffs == landing::FALL && a.y - a.wc < 0.06f) say(7, "{\"t\":\"tap\"}");
    if (b2.kind == LANE_LAND && b2.npuffs == landing::FALL && b2.y - b2.wc < 0.2f) say(2, "{\"t\":\"tap\"}");
  }
  JsonObjectConst l1 = w.state[7]["you"]["result"], l2 = w.state[2]["you"]["result"];
  printf("landing versus: CRIS %d, SAM %d, \"%s\"\n", l1["score"].as<int>(), l2["score"].as<int>(), l1["title"] | "");
  CHECK(!strcmp(l1["game"] | "", "landing") && l1["score"].as<int>() > l2["score"].as<int>() && l1["won"] == true && l2["won"] == false, "landing result");
  CHECK(l1["score"].as<int>() > 250 && l1["score"].as<int>() <= 500, "landing score %d", l1["score"].as<int>());
  CHECK(w.state[7]["records"]["landing"]["name"] == "CRIS" && !w.state[7]["records"]["puff"].isNull(), "records for each game");

  // every stick keeps the records: a better one from another stick is taken and saved, a worse one is not
  {
    const char* board; const char* name; int score;
    CHECK(host.recordAt(2, &board, &name, &score) && !strcmp(board, "landing") && score == l1["score"].as<int>(), "the landing record is not on offer");
    CHECK(!host.learn("landing", "ZED", score - 1) && host.learn("landing", "ZED", score + 5), "learning a record");
    CHECK(host.recordAt(2, &board, &name, &score) && !strcmp(name, "ZED") && got(7, "\"name\":\"ZED\""), "a learned record is kept and shown");
    CHECK(!host.learn("nothing", "ZED", 99), "an unknown board");
  }

  if (fails) { printf("%d checks failed\n", fails); return 1; }
  printf("ok\n");
  return 0;
}
