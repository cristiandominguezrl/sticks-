#include "gameplay.h"

#include <Arduino.h>
#include <Preferences.h>
#include <lwip/sockets.h>

#include "gamehost.h"
#include "livestream.h"
#include "net.h"
#include "state.h"
#include "web.h"

namespace gameplay {

using namespace gamecore;

static gamehost::Host* host = nullptr;            // made once, in begin(): it is too big for the stick's fixed memory
static SemaphoreHandle_t mutex = nullptr;         // the host is used from the main loop and the web server's task
static Preferences records;
static int sock = -1;

// this stick's own lane
static Lane lane;
static uint32_t laneAt = 0, lanes = 0, sent = 0;
static uint16_t laneSeq = 0;
static bool fresh = false, on = false;

// where the other sticks are, from the last time the line was read
struct Where { char id[13]; uint32_t ip; };
static Where where[gamehost::MAX_LINE];
static int nwhere = 0;

static void open() {
  int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (s < 0) return;
  sockaddr_in at = {};
  at.sin_family = AF_INET;
  at.sin_port = htons(PORT);
  at.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(s, (sockaddr*)&at, sizeof(at)) < 0) { close(s); return; }
  fcntl(s, F_SETFL, O_NONBLOCK);
  sock = s;
  Serial.printf("games: listening on UDP %u\n", PORT);
}

static void take(const Lane& l, uint16_t seq, uint32_t now) {
  // an older lane that arrives late is dropped, unless the sender started again
  if (now - laneAt < 300 && (int16_t)(seq - laneSeq) <= 0) return;
  lane = l; laneSeq = seq; laneAt = now; fresh = true; lanes++;
}

// ---------- what the host needs from the stick ----------

static void toPhone(void*, int fd, const char* text, size_t len) { web::game(fd, text, len); }

static void toStick(void*, const char* id, const uint8_t* packet, size_t len) {
  if (!strcmp(id, state::me.id)) {
    Lane l; uint16_t seq;
    if (decode(packet, len, &l, &seq)) take(l, seq, millis());
    return;
  }
  if (sock < 0) return;
  for (int i = 0; i < nwhere; i++) {
    if (strcmp(where[i].id, id) || !where[i].ip) continue;
    sockaddr_in to = {};
    to.sin_family = AF_INET;
    to.sin_port = htons(PORT);
    to.sin_addr.s_addr = where[i].ip;
    sendto(sock, packet, len, MSG_DONTWAIT, (sockaddr*)&to, sizeof(to));
    sent++;
    return;
  }
}

// Every stick that is on, a player may pick any of them. The game's own choice is the "home" group:
// the one the table's first player controls from their phone (`want`). When that is not known, or
// none of its sticks is on: the one with the most sticks on (this stick's own when it is a tie).
// The home group's sticks come first, so they are all there when more sticks are on than a game takes.
static int line(void*, const char* want, gamehost::StickRef* out, int max) {
  model::Stick* all[model::MAX_STICKS];
  state::lock();
  int n = state::sticks.all(all, model::MAX_STICKS);
  auto isOn = [](const model::Stick* s) { return s == &state::me || s->online; };
  const char* best = state::me.group;
  int bestCount = 0;
  for (int i = 0; i < n; i++) {
    if (!isOn(all[i])) continue;
    int c = 0;
    for (int j = 0; j < n; j++) if (isOn(all[j]) && !strcmp(all[j]->group, all[i]->group)) c++;
    if (c > bestCount || (c == bestCount && !strcmp(all[i]->group, state::me.group))) { bestCount = c; best = all[i]->group; }
  }
  if (want && want[0]) for (int i = 0; i < n; i++) if (isOn(all[i]) && !strcmp(all[i]->group, want)) { best = all[i]->group; break; }
  int k = 0;
  nwhere = 0;
  for (int pass = 0; pass < 2; pass++) for (int i = 0; i < n && k < max; i++) {
    if (!isOn(all[i]) || (strcmp(all[i]->group, best) != 0) != (pass == 1)) continue;
    strlcpy(out[k].id, all[i]->id, sizeof(out[k].id));
    out[k].leds = all[i]->leds;
    strlcpy(out[k].name, all[i]->name, sizeof(out[k].name));
    out[k].home = !strcmp(all[i]->group, best);
    strlcpy(where[nwhere].id, all[i]->id, sizeof(where[nwhere].id));
    where[nwhere].ip = all[i] == &state::me ? 0 : all[i]->ip;
    nwhere++; k++;
  }
  state::unlock();
  return k;
}

// The house record of a board: "score\nname" under the board's id.
static bool load(void*, const char* board, char* name, size_t size, int* score) {
  String v = records.getString(board, "");
  int cut = v.indexOf('\n');
  if (cut <= 0) return false;
  *score = v.substring(0, cut).toInt();
  strlcpy(name, v.c_str() + cut + 1, size);
  return *score > 0 && name[0];
}
static bool shareNow = false;
static uint32_t sharedAt = 0, shared = 0, learned = 0;
static void save(void*, const char* board, const char* name, int score) {
  records.putString(board, String(score) + "\n" + name);
  shareNow = true;                               // the other sticks keep a copy
}

// ---------- every stick keeps the house records ----------
//
// A record travels as one small packet on the lanes' port: "SKR1", the board's id (16), the score
// (4, low byte first) and the name (64). The host sends its records to every stick when one is set
// and once a minute; every other stick sends its own to the host, so a record set while another
// stick was hosting comes back. The better score wins everywhere.

const size_t RECORD_BYTES = 88;

static void shareRecords() {
  if (sock < 0) return;
  uint32_t to[model::MAX_STICKS];
  int n = 0;
  model::Stick* all[model::MAX_STICKS];
  state::lock();
  if (state::sticks.isHost()) {
    int count = state::sticks.all(all, model::MAX_STICKS);
    for (int i = 0; i < count; i++) if (all[i] != &state::me && all[i]->online && all[i]->ip) to[n++] = all[i]->ip;
  } else if (state::sticks.hostIp()) to[n++] = state::sticks.hostIp();
  state::unlock();
  for (int b = 0; n && b < gamehost::NBOARDS; b++) {
    const char* board; const char* name; int score;
    if (!host || !host->recordAt(b, &board, &name, &score)) continue;
    uint8_t p[RECORD_BYTES] = {};
    memcpy(p, "SKR1", 4);
    strlcpy((char*)p + 4, board, 16);
    for (int k = 0; k < 4; k++) p[20 + k] = (uint8_t)((uint32_t)score >> (8 * k));
    strlcpy((char*)p + 24, name, 64);
    for (int i = 0; i < n; i++) {
      sockaddr_in at = {};
      at.sin_family = AF_INET;
      at.sin_port = htons(PORT);
      at.sin_addr.s_addr = to[i];
      sendto(sock, p, sizeof(p), MSG_DONTWAIT, (sockaddr*)&at, sizeof(at));
      shared++;
    }
  }
}

static void takeRecord(const uint8_t* p) {
  char board[17] = {}, name[65] = {};
  memcpy(board, p + 4, 16);
  memcpy(name, p + 24, 64);
  int score = (int)((uint32_t)p[20] | ((uint32_t)p[21] << 8) | ((uint32_t)p[22] << 16) | ((uint32_t)p[23] << 24));
  if (score <= 0 || score > 1000000 || !mutex || !host) return;
  xSemaphoreTake(mutex, portMAX_DELAY);
  if (host->learn(board, name, score)) learned++;
  xSemaphoreGive(mutex);
}

// ---------- the stick's loops ----------

void begin() {
  records.begin("games", false);
  host = new (std::nothrow) gamehost::Host();
  if (!host) { Serial.println("games: no memory for the host"); return; }
  gamehost::Io io = {nullptr, toPhone, toStick, line, load, save};
  host->begin(io, esp_random());
  mutex = xSemaphoreCreateMutex();
}

void loop() {
  if (!mutex) return;
  xSemaphoreTake(mutex, portMAX_DELAY);
  state::lock();
  bool mine = state::sticks.isHost();
  state::unlock();
  if (mine) host->loop(millis());
  else if (host->live()) host->stop();            // another stick answers at sticks.local now
  uint32_t now = millis();
  if (shareNow ? now - sharedAt > 1000 : now - sharedAt > (sharedAt ? 60000u : 15000u)) { shareNow = false; sharedAt = now ? now : 1; shareRecords(); }
  xSemaphoreGive(mutex);
}

void message(int fd, JsonObjectConst m) {
  if (!mutex) return;
  state::lock();
  bool mine = state::sticks.isHost();
  uint32_t ip = state::sticks.hostIp();
  state::unlock();
  if (!mine) {
    // the games are on the stick that answers at sticks.local: tell the phone where that is
    char text[64];
    int n = snprintf(text, sizeof(text), "{\"t\":\"host\",\"ip\":\"%u.%u.%u.%u\"}", (unsigned)(ip & 255), (unsigned)((ip >> 8) & 255), (unsigned)((ip >> 16) & 255), (unsigned)(ip >> 24));
    web::game(fd, text, (size_t)n);
    return;
  }
  xSemaphoreTake(mutex, portMAX_DELAY);
  host->message(fd, m, millis());
  xSemaphoreGive(mutex);
}

static void changed(bool now) {
  on = now;
  state::lock();
  state::me.streaming = now || stream::active();   // the app shows the sticks as busy, as with live frames
  state::unlock();
  web::rosterChanged();
  Serial.printf("games: %s\n", now ? "this stick is in a game" : "let go");
}

void poll(uint32_t now) {
  if (sock < 0) {
    if (!net::online()) return;
    open();
    if (sock < 0) return;
  }
  uint8_t packet[LANE_MAX + 1];
  for (int turn = 0; turn < 8; turn++) {
    int n = recv(sock, packet, sizeof(packet), MSG_DONTWAIT);
    if (n <= 0) break;
    Lane l; uint16_t seq;
    if (n == (int)RECORD_BYTES && !memcmp(packet, "SKR1", 4)) takeRecord(packet);
    else if (decode(packet, (size_t)n, &l, &seq)) take(l, seq, now);
  }
  bool is = lanes && lane.kind != LANE_DARK && now - laneAt < LANE_END_MS;
  if (is != on) changed(is);
}

bool active() { return on; }
bool takeFresh(Lane* out) { if (!fresh) return false; fresh = false; *out = lane; return true; }

void json(JsonObject o) {
  o["on"] = on;
  o["host"] = host && host->live();
  o["lanes"] = lanes;
  o["sent"] = sent;
  o["ago"] = lanes ? (long)(millis() - laneAt) : -1;
  o["shared"] = shared;                          // house records sent to other sticks, and better ones taken from them
  o["learned"] = learned;
  JsonObject rec = o["records"].to<JsonObject>();
  for (int b = 0; b < gamehost::NBOARDS; b++) { const char* board; const char* name; int score; if (host && host->recordAt(b, &board, &name, &score)) rec[board] = score; }
}

}  // namespace gameplay
