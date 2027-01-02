#include "web.h"

#include "gameplay.h"

#include <ArduinoJson.h>
#include <Update.h>
#include <WiFi.h>
#include <esp_http_server.h>

#include "audio.h"
#include "effects.h"
#include "lights.h"
#include "loopwatch.h"
#include "liveplay.h"
#include "net.h"
#include "pair.h"
#include "state.h"
#include "recall.h"
#include "wallclock.h"
#include "livestream.h"
#include "dmx.h"
#include "far.h"
#include "fleet.h"
#include "fwupdate.h"
#include "account.h"
#include "paradeplay.h"
#include "pieces.h"
#include "songfile.h"
#include "fxvm.h"
#include "personal.h"
#include "songstore.h"
#include "web_assets.h"
#include "origin.h"

namespace web {

static httpd_handle_t server = nullptr;
static bool allowed(httpd_req_t* req);   // who may ask: see "HTTP" below

// the web watchdog (see "watchdog" below)
static volatile uint32_t wdProbes = 0, wdMisses = 0, wdServerRestarts = 0;
static volatile bool wdHeard = false;
#ifndef STICK_RELEASE_BUILD
static volatile bool wdStopTest = false;
#endif
static volatile int wdLastOwn = -1, wdLastLoop = -1;

// ---------- who is connected ----------

// The app gives each phone a short id in the WebSocket address (?c=...). It is echoed back with
// every change so a phone can tell its own change from someone else's.
struct Client { int fd; char id[12]; };
static const int MAX_CLIENTS = 6;
static Client clients[MAX_CLIENTS];

static const char* clientId(int fd) {
  for (auto& c : clients) if (c.fd == fd) return c.id;
  return "";
}
static void remember(int fd, const char* id) {
  Client* slot = &clients[0];
  for (auto& c : clients) { if (c.fd == fd) { slot = &c; break; } if (c.fd < 0) slot = &c; }
  slot->fd = fd;
  strlcpy(slot->id, id, sizeof(slot->id));
}

// ---------- sending ----------

// Frames are sent from the server's own task. Anything may ask for one from any task.
struct Outgoing { int fd; size_t len; char text[1]; };   // fd < 0: every connected phone
static volatile uint32_t skippedNews = 0;                 // messages not sent to save memory

// A phone that stopped taking frames (asleep, out of range) is dropped; the app reconnects by itself.
static void sendTo(int fd, httpd_ws_frame_t* frame) {
  if (httpd_ws_send_frame_async(server, fd, frame) != ESP_OK) httpd_sess_trigger_close(server, fd);
}

// Cuts text to fit without leaving half a character at the end. Half a character makes the whole
// message invalid, and a browser closes the connection when it gets one.
static void copyName(char* to, size_t size, const char* from) {
  strlcpy(to, from, size);
  size_t n = strlen(to);
  if (strlen(from) <= n || ((uint8_t)from[n] & 0xC0) != 0x80) return;   // nothing cut, or cut between characters
  while (n && ((uint8_t)to[n - 1] & 0xC0) == 0x80) n--;   // continuation bytes of the cut character
  if (n && ((uint8_t)to[n - 1] & 0x80)) n--;              // and its first byte
  to[n] = 0;
}

static void deliver(void* arg) {
  Outgoing* o = (Outgoing*)arg;
  httpd_ws_frame_t frame = {};
  frame.type = HTTPD_WS_TYPE_TEXT;
  frame.payload = (uint8_t*)o->text;
  frame.len = o->len;
  if (o->fd >= 0) {
    sendTo(o->fd, &frame);
  } else {
    int fds[8];
    size_t n = 8;
    if (httpd_get_client_list(server, &n, fds) == ESP_OK) {
      for (size_t i = 0; i < n; i++) {
        if (httpd_ws_get_fd_info(server, fds[i]) == HTTPD_WS_CLIENT_WEBSOCKET) sendTo(fds[i], &frame);
      }
    }
  }
  free(o);
}

// News for the pages waits in memory until the server's task has sent it. With several pages open on
// slow Wi-Fi it could pile up until nothing was left for the Wi-Fi itself. This much stays free: a
// page that misses a piece of news gets the next one, a stick without memory is gone.
static const size_t KEEP_FREE = 14 * 1024;
static Outgoing* room(size_t bytes) {
  if (ESP.getFreeHeap() < KEEP_FREE + bytes) { skippedNews = skippedNews + 1; return nullptr; }
  return (Outgoing*)malloc(bytes);
}

static void send(int fd, const JsonDocument& doc) {
  if (!server) return;
  size_t len = measureJson(doc);
  Outgoing* o = room(sizeof(Outgoing) + len);
  if (!o) return;
  o->fd = fd;
  o->len = len;
  serializeJson(doc, o->text, len + 1);
  if (fd < 0) far::news(doc["t"] | "");      // what every phone at home hears, a phone afar hears too (far.h)
  if (httpd_queue_work(server, deliver, o) != ESP_OK) free(o);
}
static void broadcast(const JsonDocument& doc) { send(-1, doc); }

void game(int fd, const char* text, size_t len) {
  static const char HEAD[] = "{\"t\":\"game\",\"m\":";
  if (!server || fd < 0) return;
  size_t head = sizeof(HEAD) - 1, all = head + len + 1;
  Outgoing* o = room(sizeof(Outgoing) + all);
  if (!o) return;
  o->fd = fd;
  o->len = all;
  memcpy(o->text, HEAD, head);
  memcpy(o->text + head, text, len);
  o->text[all - 1] = '}';
  o->text[all] = 0;
  if (httpd_queue_work(server, deliver, o) != ESP_OK) free(o);
}

// ---------- state as JSON ----------

// Saved networks are listed by name only: a password never goes back to a phone. The one
// exception is the set's own network (AIL-236): the sticks made it up, and a phone needs its
// password to join it when there is no router.
static void networkJson(JsonObject n) {
  const state::Wifi* own = state::setNet();
  bool hosting = net::mode() == net::HOSTING;
  n["ssid"] = net::mode() == net::SETUP ? "" : hosting && own ? own->ssid : state::wifi.ssid;
  n["channel"] = net::channel();
  n["address"] = "http://sticks.local";   // the same with a router and without: a phone finds this name on the Wi-Fi it is on
  if (net::mode() == net::SETUP) n["ap"] = net::setupName();
  JsonArray saved = n["saved"].to<JsonArray>();
  for (int i = 0; i < state::savedCount; i++) if (!state::isSetNet(state::saved[i].ssid)) saved.add(state::saved[i].ssid);
  if (own) { JsonObject o = n["own"].to<JsonObject>(); o["ssid"] = own->ssid; o["pass"] = own->pass; }
  n["hosting"] = hosting;
  if (hosting) n["guests"] = net::guests();
  // AIL-376: away from home, and who hosts; the home Wi-Fi's name; the "get ready" window
  n["away"] = net::away();
  if (hosting) n["hostId"] = state::me.id;
  else if (net::away()) n["hostIp"] = net::hostIp();
  for (int i = 0; i < state::savedCount; i++) if (!state::isSetNet(state::saved[i].ssid)) { n["home"] = state::saved[i].ssid; break; }
  n["readyLeft"] = net::readyLeft();
}

// ---------- games ----------
// A Sticks! Games program on the network tells each stick where its pages are, and tells it again
// every 30 s. Phones then reach the games from sticks.local: the app shows a Games button, and
// sticks.local/play leads straight there. The address is forgotten 90 s after it was last heard,
// so the button goes away when the program stops (AIL-329).
static char gamesUrl[96] = "";
static uint32_t gamesHeard = 0;
static bool gamesOn() { return gamesUrl[0] && millis() - gamesHeard < 90000; }
static void gamesJson(JsonObject o) { if (gamesOn()) o["games"] = gamesUrl; }

// The name and password of the set's own network: the ones saved, or new ones made up here.
// Call with the state locked.
static void setNetLogin(char ssid[33], char key[64]) {
  if (const state::Wifi* own = state::setNet()) { strlcpy(ssid, own->ssid, 33); strlcpy(key, own->pass, 64); return; }
  strlcpy(ssid, state::SET_DEFAULT, 33);
  // A password to say aloud and type on a phone (AIL-376): two words and a number, "mangodisco42".
  static const char* const A[] = {"mango", "lemon", "disco", "comet", "neon", "tiger", "cosmo", "pixel", "sunny", "berry",
                                  "rocket", "velvet", "panda", "glow", "zebra", "cherry", "jelly", "turbo", "honey", "lucky"};
  static const char* const B[] = {"party", "dance", "spark", "beam", "wave", "groove", "flash", "bloom", "parade", "boogie",
                                  "shine", "twist", "jam", "swing", "bounce", "glitter", "funk", "fizz", "ride", "stars"};
  snprintf(key, 64, "%s%s%02u", A[esp_random() % 20], B[esp_random() % 20], (unsigned)(10 + esp_random() % 90));
}

// `lists` false: without the two long lists, the sticks and the songs (systemPieces writes those).
static void systemJson(JsonObject o, bool lists = true) {
  uint32_t dmaFrames, dmaErrors;
  lights::updateStats(dmaFrames, dmaErrors);
  state::lock();
  o["api"] = API_VERSION;
  o["ownPower"] = true;
  o["build"] = kWebBuild;   // which copy of the app this stick serves
  JsonObject mic = o["mic"].to<JsonObject>();
  mic["status"] = audio::status();
  mic["level"] = audio::level();
  mic["peak"] = audio::peakLevel();
  mic["usual"] = audio::usualLevel();
  mic["blocks"] = audio::blocksRead();
  mic["lost"] = audio::blocksLost();
  mic["gap"] = audio::longestGapMs();
  mic["wide"] = audio::wideLevel();
  mic["bpm"] = audio::tempo();
  mic["sure"] = audio::sure();
  mic["standout"] = audio::standOut();
  float pr[5];
  if (dmaFrames || dmaErrors) {
    o["otaLedFrames"] = dmaFrames;
    o["otaLedErrors"] = dmaErrors;
  }
  lights::probe(pr, false);
  JsonArray now_ = o["strip"].to<JsonArray>();
  for (float v : pr) now_.add(v);
  lights::probe(pr, true);
  JsonArray top_ = o["stripPeak"].to<JsonArray>();
  for (float v : pr) top_.add(v);
  mic["a"] = audio::channelLevel(0);
  mic["b"] = audio::channelLevel(1);
  o["mode"] = net::mode() == net::SETUP ? "setup" : "run";
  o["self"] = state::me.id;
  wallclock::json(o["clock"].to<JsonObject>());
  state::sceneJson(o["scene"].to<JsonObject>());
  if (lists) state::rosterJson(o["sticks"].to<JsonArray>());
  o["limit"] = model::MAX_STICKS;
  state::fullJson(o["full"].to<JsonArray>());
  state::groupJson(o["group"].to<JsonObject>());
  state::groupsJson(o["groups"].to<JsonArray>());
  pair::pendingJson(o["pending"].to<JsonArray>());
  o["test"] = state::testColors;
  stream::json(o["stream"].to<JsonObject>());
  gameplay::json(o["game"].to<JsonObject>());
  dmx::json(o["dmx"].to<JsonObject>());
  if (lists) parade::json(o["show"].to<JsonObject>(), millis());
  liveshow::json(o["live"].to<JsonObject>());
  o["fps"] = lround(lights::rate() * 10) / 10.0;   // strip updates a second, measured
  o["mended"] = lights::mended();    // values the guard before the LEDs had to put right; more than 0 means an effect went wrong
  loopwatch::json(o["stopped"].to<JsonObject>());   // where the loop was the last time the stick stopped by itself (loopwatch.h)
  o["blur"] = lights::blur();          // pictures averaged into each frame (motion blur on a long stick)
  o["wire"] = lights::steadyWire() ? "dma" : "rmt";   // how the strip is sent: in one memory transfer, or refilled from an interrupt
  o["draw_ms"] = lround(lights::drawMs() * 10) / 10.0;   // smoothed time to work out a frame
  o["supply"] = state::supplyMa;     // mA the power supply can give; the strip is dimmed to stay under it
  o["heap"] = ESP.getFreeHeap();     // bytes free now, the fewest since the start, and the largest piece
  o["heapMin"] = ESP.getMinFreeHeap();
  o["heapBlock"] = ESP.getMaxAllocHeap();
  o["newsSkipped"] = skippedNews;        // news not sent to the pages because memory was short
  JsonObject wd = o["webdog"].to<JsonObject>();
  wd["probes"] = wdProbes; wd["misses"] = wdMisses; wd["serverRestarts"] = wdServerRestarts; wd["heard"] = wdHeard; wd["loop"] = wdLastLoop; wd["own"] = wdLastOwn;
  net::linkJson(o["link"].to<JsonObject>());   // how the link to the router has held
  networkJson(o["network"].to<JsonObject>());
  gamesJson(o);
  state::unlock();
  fleet::logJson(o["log"].to<JsonObject>());   // hours on and lit, and how it started (fleet.h)
  JsonObject b = o["bench"].to<JsonObject>();
  net::benchJson(b);
  if (b.size() == 0) o.remove("bench");
}

static void networkChanged() {
  JsonDocument doc;
  doc["t"] = "network";
  state::lock();
  networkJson(doc["network"].to<JsonObject>());
  state::unlock();
  broadcast(doc);
}

// `by` and `seq` say whose change this was, so that phone can tell its own change coming back.
static const long NO_SEQ = -1;
static void tag(JsonDocument& doc, const char* by, long seq) {
  if (by && by[0]) doc["by"] = by;
  if (seq != NO_SEQ) doc["seq"] = seq;
}

static void sceneChanged(const char* by, long seq, JsonArrayConst cleared) {
  JsonDocument doc;
  doc["t"] = "scene";
  state::lock();
  state::sceneJson(doc["scene"].to<JsonObject>());
  state::unlock();
  if (!cleared.isNull()) doc["clear"] = cleared;
  tag(doc, by, seq);
  broadcast(doc);
}
void sceneChanged() { sceneChanged(nullptr, NO_SEQ, JsonArrayConst()); }

static void rosterChanged(const char* by, long seq) {
  JsonDocument doc;
  doc["t"] = "sticks";
  state::lock();
  state::rosterJson(doc["sticks"].to<JsonArray>());
  state::fullJson(doc["full"].to<JsonArray>());
  state::groupJson(doc["group"].to<JsonObject>());
  state::groupsJson(doc["groups"].to<JsonArray>());
  state::unlock();
  tag(doc, by, seq);
  broadcast(doc);
}
void rosterChanged() { rosterChanged(nullptr, NO_SEQ); }

static void event(const char* kind, const char* id) {
  JsonDocument doc;
  doc["t"] = "event";
  doc["kind"] = kind;
  if (id) doc["id"] = id;
  broadcast(doc);
}

void showChanged() {
  JsonDocument doc;
  doc["t"] = "show";
  state::lock();
  parade::json(doc["show"].to<JsonObject>(), millis());
  state::unlock();
  broadcast(doc);
}

static void cueToPhones(const char* id) {
  JsonDocument doc;
  doc["t"] = "event";
  doc["kind"] = "cue";
  doc["cue"] = id;
  broadcast(doc);
}

// ---------- commands (docs/interface.md) ----------
//
// A command comes from a phone (over the WebSocket) or from another stick that is passing one on.
// This stick does its own part. When the command came from a phone it also passes it to the other
// sticks, and updates what it believes about them straight away so the phone sees the change at
// once; their own heartbeats confirm it a moment later.

using model::Stick;
static const uint32_t HOLD_MS = 900;

static bool isAll(JsonVariantConst v) { return v.is<const char*>() && !strcmp(v.as<const char*>(), "all"); }

// Copies the accepted fields of `set` into one stick's own settings.
static void setOwn(Stick& s, JsonObjectConst set) {
  const char* e = set["effect"] | (const char*)nullptr;
  const char* c = set["color"] | (const char*)nullptr;
  if (state::validEffect(e)) strlcpy(s.own.effect, e, sizeof(s.own.effect));
  if (state::validColor(c)) strlcpy(s.own.color, strcmp(c, state::scene.color) ? c : "", sizeof(s.own.color));
  if (set["brightness"].is<float>()) { float v = constrain(set["brightness"].as<float>(), 0.05f, 1.0f); s.own.brightness = v == state::scene.brightness ? -1 : v; }
  if (set["speed"].is<float>()) { float v = constrain(set["speed"].as<float>(), 0.0f, 2.5f); s.own.speed = v == state::scene.speed ? -1 : v; }
  // "on" switches this stick alone off or on; changing how it looks switches it on
  if (set["on"].is<bool>()) s.own.off = !set["on"].as<bool>();
  else if (e || c || !set["brightness"].isNull() || !set["speed"].isNull()) s.own.off = false;
  if (set["on"].is<bool>() || state::validEffect(e) || state::validColor(c) ||
      set["brightness"].is<float>() || set["speed"].is<float>())
    s.own.awake = !s.own.off && !state::scene.on;
}

// Removes from one stick's own settings whatever `set` names: the scene now says it for everyone.
static void clearOwn(Stick& s, JsonObjectConst set) {
  s.own.awake = false;
  if (!set["effect"].isNull()) s.own.effect[0] = 0;
  if (!set["color"].isNull()) s.own.color[0] = 0;
  if (!set["brightness"].isNull()) s.own.brightness = -1;
  if (!set["speed"].isNull()) s.own.speed = -1;
}

static void setScene(JsonObjectConst set, JsonArray cleared) {
  const char* e = set["effect"] | (const char*)nullptr;
  const char* c = set["color"] | (const char*)nullptr;
  if (state::validEffect(e)) { strlcpy(state::scene.effect, e, sizeof(state::scene.effect)); cleared.add("effect"); }
  if (state::validColor(c)) { strlcpy(state::scene.color, c, sizeof(state::scene.color)); cleared.add("color"); }
  if (set["brightness"].is<float>()) { state::scene.brightness = constrain(set["brightness"].as<float>(), 0.05f, 1.0f); cleared.add("brightness"); }
  if (set["speed"].is<float>()) { state::scene.speed = constrain(set["speed"].as<float>(), 0.0f, 2.5f); cleared.add("speed"); }
}

static void renameIfDefault(Stick& s, bool wasDefault) { if (wasDefault) s.nameFromSlot(); }

// Runs `change` on every stick the command is for. Returns true if this stick was one of them.
template <typename F>
static bool onTargets(bool all, JsonVariantConst ids, bool fromPhone, F change) {
  uint32_t now = millis();
  bool mine = false;
  auto one = [&](Stick& s) {
    bool self = &s == &state::me;
    if (!self && !fromPhone) return;          // another stick's news about a third: its own heartbeat will tell
    change(s);
    if (self) mine = true; else s.holdUntil = now + HOLD_MS;
  };
  if (all) {
    // "all" is every stick in this stick's group
    one(state::me);
    for (int i = 0; i < state::sticks.peerCount(); i++) if (state::sticks.mate(state::sticks.peer(i))) one(state::sticks.peer(i));
  } else if (ids.is<JsonArrayConst>()) {
    for (JsonVariantConst id : ids.as<JsonArrayConst>()) if (Stick* s = state::sticks.find(id | "")) one(*s);
  } else if (Stick* s = state::sticks.find(ids | "")) {
    one(*s);
  }
  return mine;
}

static void beatToPhones(float level, int n);

// A wake time or bedtime from the "clock" command: minutes after midnight, or "h:mm"; null = the
// default (-1); missing or not understood = leave it (-2).
static int sleepTime(JsonVariantConst v) {
  if (v.isNull()) return v.isUnbound() ? -2 : -1;
  if (v.is<int>()) { int x = v.as<int>(); return x >= 0 && x < 1440 ? x : -2; }
  if (v.is<const char*>()) {
    int h, mi;
    if (sscanf(v.as<const char*>(), "%d:%d", &h, &mi) == 2 && h >= 0 && h < 24 && mi >= 0 && mi < 60) return h * 60 + mi;
  }
  return -2;
}

// Commands for a whole group. Passed on by a stick in another group, they are not for this one.
static bool groupWide(const char* t, JsonDocument& m) {
  static const char* const WIDE[] = {"set", "global", "match", "sweep", "cue", "celebrate", "test", "level", "sync-check", "recall", "renumber", "order", "beat", "group-name", "shows", "hits", "lv", "lk", "le"};
  for (const char* w : WIDE) if (!strcmp(t, w)) return true;
  return isAll(m["target"]) || isAll(m["id"]);
}

// A new group's id: six random hex digits no known group uses.
static void newGroupId(char* out, size_t size) {
  do snprintf(out, size, "%06lx", (unsigned long)(esp_random() & 0xffffff));
  while (state::groupMember(out, nullptr, nullptr) || !strcmp(out, model::DEFAULT_GROUP));
}

static volatile bool awayShareSoon = false;    // a stick asked for the set's network (awayTick)

static bool command(JsonDocument& m, const char* by, bool fromPhone, bool mate) {
  const char* t = m["t"] | "";
  // A command names the group it is for, if it likes: a phone, Home Assistant or Composer that
  // meant another group reached the wrong stick, and is told so.
  if (fromPhone && m["group"].is<const char*>() && strcmp(m["group"].as<const char*>(), state::me.group)) return false;
  if (!fromPhone && !mate && groupWide(t, m)) return true;
  long seq = m["seq"].isNull() ? NO_SEQ : m["seq"].as<long>();
  uint32_t now = millis();
  bool pass = false;        // pass the command on to the other sticks
  bool roster = false;      // tell the phones the list of sticks changed
  bool mine = false;        // this stick's own settings changed
  bool known = true;
  bool network = false;     // tell the phones the saved networks changed

  state::lock();
  if (!strcmp(t, "wifi")) {
    // Save a network on every stick; with "use", every stick moves to it. A stick that cannot join
    // it goes back to another saved network in range, so a wrong password does not strand the set.
    const char* ssid = m["ssid"] | "";
    if (!ssid[0] || strlen(ssid) > 32) known = false;
    else {
      if (fromPhone && m["pass"].isNull()) { const char* old = state::savedPass(ssid); m["pass"] = String(old ? old : ""); }
      String key = m["pass"] | "";
      bool use = m["use"] | false;
      bool already = net::mode() == net::ONLINE && !strcmp(ssid, state::wifi.ssid) && key == state::wifi.pass;
      state::rememberWifi(ssid, key.c_str(), use);
      if (use && !already) {
        if (fromPhone) state::shareWifiFor5Min();
        net::restartSoon(1500);          // long enough to pass it on first
      }
      pass = network = true;
    }
  } else if (!strcmp(t, "setnet")) {
    // The set's own network, for when there is no router (AIL-236). The stick the phone talks to
    // makes up a name and a password, or keeps the ones it has, and every stick saves them.
    // {"t":"setnet","off":true} forgets it on every stick.
    // Versions (AIL-376): the sticks also pass it round by themselves now and then (awayTick), so a
    // stick that was off when it changed catches up. A phone's change is a new version, which wins;
    // from another stick a later version wins, and of two at the same version the lower name.
    bool off = m["off"] | false;
    if (!fromPhone && (m["ask"] | false)) {        // a stick that has none asks: pass ours on soon
      if (state::setNet() || state::awayOff()) awayShareSoon = true;
      state::unlock();
      return true;
    }
    uint32_t have = state::setNetRev();
    uint32_t rev = fromPhone ? have + 1 : (m["rev"] | 0u);
    if (fromPhone) m["rev"] = rev;
    const state::Wifi* own = state::setNet();
    if (off) {
      if (rev > have || (rev == have && own)) {
        if (own) { char ssid[33]; strlcpy(ssid, own->ssid, sizeof(ssid)); state::forgetSaved(ssid); }
        state::setNetVersion(rev, true);
        pass = network = true;
      }
    } else {
      if (fromPhone && !m["ssid"].is<const char*>()) {
        char ssid[33], key[64];
        setNetLogin(ssid, key);
        m["ssid"] = String(ssid); m["pass"] = String(key);
      }
      const char* ssid = m["ssid"] | "";
      const char* key = m["pass"] | "";
      if (!state::isSetNet(ssid) || strlen(ssid) > 32 || strlen(key) < 8 || strlen(key) > 63) known = false;
      else {
        bool same = own && !strcmp(own->ssid, ssid) && !strcmp(own->pass, key);
        int order = own ? strcmp(ssid, own->ssid) : -1;
        if (!order) order = strcmp(key, own->pass);
        bool take = rev > have || (rev == have && !state::awayOff() && !same && order < 0);
        if (take) {
          state::rememberSetNet(ssid, key);
          state::setNetVersion(rev, false);
          pass = network = true;
        }
      }
    }
  } else if (!strcmp(t, "awayready")) {
    // {"t":"awayready"}: "Get this phone ready" (AIL-376), on the stick the phone talks to only
    if (!fromPhone) known = false;
    else { net::awayReady(); network = true; }
#ifndef STICK_RELEASE_BUILD
  } else if (!strcmp(t, "bench")) {
    // {"t":"bench","secs":240,"away":true,"drop":120}: a bench run on this stick only (net.h).
    // Test build (AIL-236): not passed on, so each stick of the run is sent it.
    uint32_t secs = m["secs"] | 0u;
    if (!fromPhone || secs < 10 || secs > 900) known = false;
    else net::bench(secs, m["away"] | false, m["drop"] | 0u, m["live"] | false, m["home"] | 0u);
#endif
  } else if (!strcmp(t, "wifi-forget")) {
    if (state::forgetSaved(m["ssid"] | "")) net::restartSoon(1500);
    pass = network = true;
  } else if (!strcmp(t, "recall")) {
    known = recall::apply(m.as<JsonObjectConst>(), fromPhone, now, HOLD_MS);
    mine = roster = known;
    if (known) {
      state::unlock();
      if (fromPhone) sceneChanged(by, seq, JsonArrayConst());
      else { sceneChanged(); rosterChanged(); }
      state::lock();
    }
  } else if (!strcmp(t, "set")) {
    JsonObjectConst set = m["set"];
    if (isAll(m["target"])) {
      JsonDocument note;
      JsonArray cleared = note.to<JsonArray>();
      if (fromPhone) {
        state::sticks.editScene(now);
        setScene(set, cleared);
        state::scene.on = true;
        state::sticks.sceneEdited();
      }
      mine = onTargets(true, JsonVariantConst(), fromPhone, [&](Stick& s) { clearOwn(s, set); });
      pass = true;
      state::unlock();
      if (fromPhone) sceneChanged(by, seq, cleared);
      state::lock();
    } else {
      // A targeted edit leaves the group's master power and every other group alone.
      mine = onTargets(false, m["target"], fromPhone, [&](Stick& s) {
        if (state::sticks.mate(s)) setOwn(s, set);
      });
      pass = roster = true;
    }
  } else if (!strcmp(t, "global")) {
    if (fromPhone) {
      JsonObjectConst g = m["set"];
      state::sticks.editScene(now);
      if (g["sync"].is<bool>()) state::scene.sync = g["sync"];
      if (g["audio"].is<bool>()) state::scene.audio = g["audio"];
      if (g["on"].is<bool>()) {
        state::scene.on = g["on"];
        state::scene.powerRev = state::scene.rev + 1;
      }
      state::sticks.sceneEdited();
      state::touch();
      state::unlock();
      sceneChanged(by, seq, JsonArrayConst());
      state::lock();
    }
    // all on: sticks switched off on their own come back on too
    if (m["set"]["on"].is<bool>()) {
      const bool on = m["set"]["on"];
      mine = onTargets(true, JsonVariantConst(), fromPhone, [on](Stick& s) {
        if (on) s.own.off = false;
        s.own.awake = false;
      });
      pass = roster = true;
    }
  } else if (!strcmp(t, "match") || !strcmp(t, "useGroup")) {
    mine = onTargets(!strcmp(t, "match"), m["id"], fromPhone, [](Stick& s) { s.own.clear(); });
    pass = roster = true;
  } else if (!strcmp(t, "count")) {
    bool me = onTargets(false, m["id"], fromPhone, [](Stick&) {});
    if (me) lights::countTest(m["n"] | 0);
    pass = !me;
  } else if (!strcmp(t, "identify") || !strcmp(t, "fire")) {
    bool me = onTargets(false, m["id"], fromPhone, [](Stick&) {});
    if (me) { if (!strcmp(t, "identify")) lights::identify(); else lights::fire(); }
    pass = !me;
    if (fromPhone) { state::unlock(); event(t, m["id"] | ""); state::lock(); }
  } else if (!strcmp(t, "sweep")) {
    // a comet runs along the line: each stick fires a little after the one to its left
    Stick* line[model::MAX_STICKS];
    int n = state::sticks.line(line, model::MAX_STICKS), at = 0;
    for (int i = 0; i < n; i++) if (line[i] == &state::me) at = i;
    lights::fire(at * 170);
    pass = true;
    if (fromPhone) { state::unlock(); event("sweep", nullptr); state::lock(); }
  } else if (!strcmp(t, "cue")) {
    // every stick starts the cue at the same moment on the shared clock
    const char* id = m["kind"] | "";
    int kind = fx::cueById(id);
    if (kind >= 0) {
      uint32_t clock = state::sticks.clock(now);
      if (fromPhone) {
        lights::cue(kind, 200);
        JsonDocument cmd;
        cmd["t"] = "cue";
        cmd["kind"] = id;
        cmd["at"] = clock + 200;
        state::sticks.sendCommand(cmd.as<JsonObjectConst>(), now);
      } else {
        lights::cue(kind, (int32_t)(m["at"].as<uint32_t>() - clock));
      }
      state::unlock(); cueToPhones(fx::CUE_IDS[kind]); state::lock();
    }
  } else if (!strcmp(t, "celebrate")) {
    // A goal reached: Living Day plays it in a form for the time of day (src/fx2.h). The stick that
    // hears it decides the form and the moment; every stick plays that. {"t":"celebrate","color":"#00c8b4"}
    float rgb[3] = {-1, 0, 0};
    const char* col = m["color"] | "";
    if (col[0] == '#' && strlen(col) == 7) {
      uint32_t v = strtoul(col + 1, nullptr, 16);
      rgb[0] = ((v >> 16) & 255) / 255.0f; rgb[1] = ((v >> 8) & 255) / 255.0f; rgb[2] = (v & 255) / 255.0f;
    }
    int form;
    if (fromPhone) {
      uint32_t inMs = 300;
      form = lights::celebrateForm(rgb, &inMs);
      if (form >= 0) {
        uint32_t at = state::sticks.clock(now) + inMs;
        lights::celebrate(form, rgb, at);
        JsonDocument cmd;
        cmd["t"] = "celebrate";
        cmd["form"] = form;
        if (rgb[0] >= 0) cmd["color"] = col;
        cmd["at"] = at;
        state::sticks.sendCommand(cmd.as<JsonObjectConst>(), now);
      }
      // what became of it: the form, 0 kept for the morning, -1 not played (not on Living Day, or busy)
      JsonDocument out;
      out["t"] = "event";
      out["kind"] = "celebrate";
      out["form"] = form;
      state::unlock(); broadcast(out); state::lock();
    } else {
      form = m["form"] | -1;
      lights::celebrate(form, rgb, m["at"] | 0u);
    }
  } else if (!strcmp(t, "preview")) {
    // Living Day at another time of day on this stick only, for trying it:
    // {"t":"preview","minutes":1290,"rate":60}; minutes -1 stops it
    if (fromPhone) lights::preview(m["minutes"] | -1.0f, m["rate"] | 60.0f);
  } else if (!strcmp(t, "sync-check")) {
    // A short lease protects against a tab closing or losing Wi-Fi.
    if (m["on"] | false) {
      if (fromPhone) {
        if (!state::syncUntil || (int32_t)(state::syncUntil - now) <= 0)
          state::syncStart = state::sticks.clock(now);
        m["start"] = state::syncStart;
      } else state::syncStart = m["start"] | state::sticks.clock(now);
      state::syncUntil = now + 6500;
    } else state::syncUntil = 0;
    pass = true;
  } else if (!strcmp(t, "level")) {
    // Level lines (src/level.h): {"t":"level","on":true,"lines":[400,1120],"pick":"<stick id>"}.
    // The app repeats it every few seconds; the lines end when it stops or sends "on": false.
    if (m["on"] | false) {
      level::Lines l;
      for (JsonVariantConst v : m["lines"].as<JsonArrayConst>()) {
        if (l.n >= level::MAX_LINES) break;
        if (v.is<int>()) l.mm[l.n++] = constrain(v.as<int>(), -model::BODY_MAX_MM, 2 * model::BODY_MAX_MM);
      }
      l.picked = !strcmp(m["pick"] | "", state::me.id);
      state::levelLines = l;
      state::levelUntil = (now + level::LEASE_MS) | 1;
    } else state::levelUntil = 0;
    pass = true;
  } else if (!strcmp(t, "test")) {
    state::testColors = m["on"] | false;
    state::orderMark = -1;
    int rank = 0;
    for (JsonVariantConst id : m["marks"].as<JsonArrayConst>()) {
      if (!strcmp(id | "",state::me.id)) { state::orderMark = rank; break; }
      if (++rank >= model::MAX_STICKS) break;
    }
    pass = true;
    if (fromPhone) { JsonDocument out; out["t"] = "test"; out["on"] = state::testColors; state::unlock(); broadcast(out); state::lock(); }
  } else if (!strcmp(t, "rename")) {
    String name = m["name"] | "";
    name.trim();
    mine = onTargets(false, m["id"], fromPhone, [&](Stick& s) {
      if (name.length()) copyName(s.name, sizeof(s.name), name.c_str()); else s.nameFromSlot();
    });
    pass = roster = true;
  } else if (!strcmp(t, "slot")) {
    // Give one stick a number. If another has it, the two swap. The old number travels with the
    // command, because by the time it arrives a stick may already have heard about the new one.
    int n = m["slot"] | 0;
    Stick* target = state::sticks.find(m["id"] | "");
    if (n < 1 || n > 99 || !target) { known = false; }
    else {
      int was = m["was"] | (int)target->slot;
      m["was"] = was;
      // numbers are for the whole network: they are written on the sticks
      Stick* all[model::MAX_STICKS];
      int count = state::sticks.all(all, model::MAX_STICKS);
      for (int i = 0; i < count; i++) {
        Stick& s = *all[i];
        bool self = &s == &state::me;
        if (!self && !fromPhone) continue;
        int next = &s == target ? n : (s.slot == n ? was : s.slot);
        if (next == s.slot) continue;
        bool wasDefault = s.defaultName();
        s.slot = next;
        renameIfDefault(s, wasDefault);
        if (self) mine = true; else s.holdUntil = now + HOLD_MS;
      }
      pass = roster = true;
    }
  } else if (!strcmp(t, "renumber")) {
    // this group's line, 1, 2, 3 from the left, passing over numbers sticks in other groups have
    Stick* all[model::MAX_STICKS];
    int count = state::sticks.line(all, model::MAX_STICKS), next = 0;
    auto takenElsewhere = [](int n) {
      for (int k = 0; k < state::sticks.peerCount(); k++) {
        Stick& p = state::sticks.peer(k);
        if (!state::sticks.mate(p) && p.slot == n) return true;
      }
      return false;
    };
    for (int i = 0; i < count; i++) {
      Stick& s = *all[i];
      do next++; while (takenElsewhere(next));
      bool self = &s == &state::me;
      if (!self && !fromPhone) continue;
      bool wasDefault = s.defaultName();
      s.slot = next;
      renameIfDefault(s, wasDefault);
      if (self) mine = true; else s.holdUntil = now + HOLD_MS;
    }
    pass = roster = true;
  } else if (!strcmp(t, "order")) {
    if (fromPhone) {
      const char* ids[model::MAX_STICKS];
      int n = 0;
      for (JsonVariantConst v : m["order"].as<JsonArrayConst>()) if (n < model::MAX_STICKS) ids[n++] = v | "";
      state::sticks.setOrder(ids, n);
      roster = true;
    }
  } else if (!strcmp(t, "hardware")) {
    // `lights`: where the stick's lights are, {"first": mm above the floor, "length": mm}, or null
    // for the usual of its build (model::usualBody). Both numbers, or it is refused.
    JsonVariantConst lt = m["lights"];
    const bool usual = !lt.isUnbound() && lt.isNull();
    const bool sized = lt["first"].is<int>() && lt["length"].is<int>();
    const int first = lt["first"] | 0, length = lt["length"] | 0;
    if (!lt.isUnbound() && !usual && !(sized && first >= -model::BODY_MAX_MM && first <= model::BODY_MAX_MM && length >= model::BODY_MIN_MM && length <= model::BODY_MAX_MM)) known = false;
    else {
      const bool strip = m["leds"].is<int>() || m["direction"].is<const char*>();
      mine = onTargets(false, m["id"], fromPhone, [&](Stick& s) {
        if (m["leds"].is<int>()) s.leds = constrain(m["leds"].as<int>(), 1, model::MAX_LEDS);
        const char* d = m["direction"] | "";
        if (!strcmp(d, "up")) s.startsAtBottom = true;
        if (!strcmp(d, "down")) s.startsAtBottom = false;
        if (usual) { s.firstMm = 0; s.litMm = 0; }
        else if (sized) { s.firstMm = first; s.litMm = length; }
      });
      if (mine && strip) resizeWanted = true;
      pass = roster = true;
    }
  } else if (!strcmp(t, "dmx")) {
    // A lighting desk: `desk` ("off", "auto" or "desk"), `mode` ("standard" or "extended"),
    // `universe` (1 to 63999) and `address` (the first channel, or 0 for the default for the
    // stick's number). Any of them may be left out. The address must leave room for the mode.
    const char* d = m["desk"] | "";
    const char* md = m["mode"] | "";
    int desk = !strcmp(d, "off") ? dmxp::OFF : !strcmp(d, "auto") ? dmxp::AUTO : !strcmp(d, "desk") ? dmxp::DESK : -1;
    int mode = !strcmp(md, "standard") ? dmxp::STANDARD : !strcmp(md, "extended") ? dmxp::EXTENDED : -1;
    int u = m["universe"] | -1, a = m["address"] | -1;
    bool bad = (d[0] && desk < 0) || (md[0] && mode < 0) ||
               (m["universe"].is<int>() && (u < 1 || u > dmxp::MAX_UNIVERSE)) || (m["address"].is<int>() && (a < 0 || a > dmxp::maxAddress(dmxp::STANDARD)));
    if (bad) known = false;
    else {
      mine = onTargets(isAll(m["id"]), m["id"], fromPhone, [&](Stick& s) {
        if (desk >= 0) s.deskMode = desk;
        if (mode >= 0) s.dmxMode = mode;
        if (m["universe"].is<int>()) s.dmxUniverse = u;
        if (m["address"].is<int>()) s.dmxAddress = a;
        if (s.dmxAddress > dmxp::maxAddress((dmxp::Mode)s.dmxMode)) s.dmxAddress = dmxp::maxAddress((dmxp::Mode)s.dmxMode);
      });
      pass = roster = true;
    }
#ifndef STICK_RELEASE_BUILD
  } else if (!strcmp(t, "webtest")) {   // bench only: stops this stick's web server to test the watchdog
    if (onTargets(false, m["id"], fromPhone, [](Stick&) {})) wdStopTest = true;
#endif
#ifdef STICK_LINK_TEST
  } else if (!strcmp(t, "linktest")) {   // bench only: loses the router, to try the way back (net.cpp)
    if (onTargets(false, m["id"], fromPhone, [](Stick&) {})) net::linkTest(m["kind"] | 0);
#endif
  } else if (!strcmp(t, "restart")) {
    bool me = onTargets(isAll(m["id"]), m["id"], fromPhone, [](Stick&) {});
    if (me) net::restartSoon(isAll(m["id"]) ? 1200 : 800);   // long enough to pass it on first
    pass = true;
  } else if (!strcmp(t, "reset")) {
    const char* level = m["level"] | "settings";
    bool wifi = !strcmp(level, "wifi");
    bool me = onTargets(false, m["id"], fromPhone, [&](Stick& s) { if (!wifi) { s.own.clear(); s.nameFromSlot(); } });
    if (me && wifi) { state::forgetWifi(); net::restartSoon(); }
    mine = me && !wifi;
    pass = roster = true;
  } else if (!strcmp(t, "group")) {
    // Puts one stick in another group: one that exists ("to" its id), or a new one ("name" only).
    // The stick the phone talks to fills in the new id and the group's name, so every stick that
    // hears the command does the same.
    Stick* target = state::sticks.find(m["id"] | "");
    char made[9] = "";
    // a stick that makes a new group belongs to it: it is not on loan from the group it left
    if (fromPhone && !(m["to"] | "")[0]) { newGroupId(made, sizeof(made)); m["to"] = made; m["stay"] = true; }
    bool stay = m["stay"] | false;
    String to = m["to"] | "";
    String name = m["name"] | "";
    name.trim();
    uint32_t rev = m["rev"] | 0u;
    if (fromPhone) {
      const char* known_ = nullptr;
      if (state::groupMember(to.c_str(), &rev, &known_)) name = known_;   // an existing group keeps its name
      else rev = 1;
      m["name"] = name;
      m["rev"] = rev;
    }
    if (!target || !model::validGroupId(to.c_str()) || !name.length()) known = false;
    else {
      onTargets(false, m["id"], fromPhone, [&](Stick& s) {
        // Where it can be sent back to (docs/interface.md, "Lending a stick"). Moved to the group
        // it is in already: it stays, and is not on loan any more. Otherwise it remembers the
        // group it leaves, unless it goes back there, makes a new group, or is on loan already.
        bool here = !strcmp(s.group, to.c_str());
        char from[9], fromName[21];
        strlcpy(from, s.from, sizeof(from)); strlcpy(fromName, s.fromName, sizeof(fromName));
        if (here || stay || !strcmp(from, to.c_str())) { from[0] = 0; fromName[0] = 0; }
        else if (!from[0]) { strlcpy(from, s.group, sizeof(from)); strlcpy(fromName, s.groupName, sizeof(fromName)); }
        if (&s == &state::me) {
          state::sticks.setFrom(from, fromName);
          if (!here) state::sticks.joinGroup(to.c_str(), name.c_str(), rev, now);
          return;
        }
        strlcpy(s.from, from, sizeof(s.from)); strlcpy(s.fromName, fromName, sizeof(s.fromName));
        if (here) return;
        strlcpy(s.group, to.c_str(), sizeof(s.group));
        copyName(s.groupName, sizeof(s.groupName), name.c_str());
        s.groupNameRev = rev;
      });
      pass = roster = true;
    }
  } else if (!strcmp(t, "group-name")) {
    // Renames this stick's group. The newest rename wins, so the stick the phone talks to numbers it.
    String name = m["name"] | "";
    name.trim();
    if (!name.length()) known = false;
    else {
      uint32_t rev = m["rev"] | 0u;
      if (fromPhone) {
        uint32_t newest = state::me.groupNameRev;
        state::groupMember(state::me.group, &newest, nullptr);
        rev = max(newest, state::me.groupNameRev) + 1;
        m["rev"] = rev;
        for (int i = 0; i < state::sticks.peerCount(); i++) {
          Stick& p = state::sticks.peer(i);
          if (!state::sticks.mate(p)) continue;
          copyName(p.groupName, sizeof(p.groupName), name.c_str());
          p.groupNameRev = rev;
          p.holdUntil = now + HOLD_MS;
        }
      }
      char clean[21];
      copyName(clean, sizeof(clean), name.c_str());
      state::sticks.renameGroup(clean, rev);
      pass = roster = true;
    }
  } else if (!strcmp(t, "forget")) {
    state::sticks.forget(m["id"] | "");
    pass = roster = true;
  } else if (!strcmp(t, "adopt")) {
    // every stick in range offers the login, so it does not matter which one the new stick hears
    pair::add(m["ids"]);
    pass = true;
  } else if (!strcmp(t, "show")) {
    // Parade (firmware/parade/README.md): a phone starts, re-syncs or stops a song. Only from a
    // phone; the sticks pass the resulting state on as "shows".
    if (!fromPhone) known = false;
    else if (m["stop"] | false) parade::phoneStop(now);
    else {
      double pos = m["pos"] | -1.0, lead = m["lead"] | 0.0;
      known = pos >= 0 && pos < 4e6 && parade::phoneStart(m["song"] | "", (int32_t)lround(pos), (int32_t)lround(constrain(lead, -2000.0, 5000.0)), now);
    }
  } else if (!strcmp(t, "shows")) {
    if (!fromPhone) parade::fromStick(m.as<JsonObjectConst>());
    else known = false;
  } else if (!strcmp(t, "hit")) {
    // A hero effect played by hand (src/parade.h): only from a phone. This stick stamps the start
    // and passes it on as "hits". For a hold, `on` false is the release; left out, it is a press.
    if (!fromPhone) known = false;
    else known = parade::phoneHit(m["fx"] | "", m["on"] | true, now);
  } else if (!strcmp(t, "hits")) {
    if (!fromPhone) parade::hitFromStick(m.as<JsonObjectConst>());
    else known = false;
  } else if (!strcmp(t, "lv") || !strcmp(t, "lk") || !strcmp(t, "le")) {
    // the music-driven show, from the stick that listens (src/liveplay.h)
    if (!fromPhone) liveshow::fromStick(m.as<JsonObjectConst>());
    else known = false;
  } else if (!strcmp(t, "clock")) {
    // {"t":"clock","zone":"Europe/Berlin","rule":"CET-1CEST,M3.5.0,M10.5.0/3","now":1796000000000}
    // The time zone, for every stick that hears it; "now" is taken only by a stick with no internet time.
    // "wake" and "bed" (minutes after midnight, or "7:00"; null for the defaults) set Living Day's day.
    known = wallclock::set(m["zone"] | (const char*)nullptr, m["rule"] | (const char*)nullptr, m["now"] | 0.0);
    const int wake = sleepTime(m["wake"]), bed = sleepTime(m["bed"]);
    wallclock::setSleep(wake, bed);
    if (wake != -2 || bed != -2) known = true;   // passed on even with a zone this stick could not use
    pass = true;
  } else if (!strcmp(t, "beat")) {
    if (!fromPhone) { float level = m["lv"] | 1.0f; int n = m["n"] | 0; lights::beat(level, n); state::unlock(); beatToPhones(level, n); state::lock(); }
  } else {
    known = false;
  }

  if (mine) { state::touch(); state::sticks.announce(); }
  if (known && pass && fromPhone) {
    m.remove("seq");
    state::sticks.sendCommand(m.as<JsonObjectConst>(), now);
  }
  state::unlock();
  if (known && roster && fromPhone) rosterChanged(by, seq);
  if (known && network) networkChanged();
  return known;
}

// A command from a phone afar (far.h), which has checked that it is one a phone afar may give.
bool fromFar(JsonDocument& m, const char* by) { return command(m, by, true, true); }

// A command another stick passed on.
void fromSticks(JsonObjectConst cmd, bool mate) {
  JsonDocument m;
  m.set(cmd);
  command(m, "", false, mate);
}

static void beatToPhones(float level, int n) {
  JsonDocument doc;
  doc["t"] = "beat";
  doc["level"] = level;
  doc["n"] = n;
  broadcast(doc);
}

// Beats are numbered by the stick that hears them, so every stick agrees which beat is which
// (effects that take turns from beat to beat need that).
void beat(float level) {
  static int heard = 0;
  int n = ++heard;
  lights::beat(level, n);
  JsonDocument cmd;
  cmd["t"] = "beat";
  cmd["n"] = n;
  cmd["lv"] = level;
  state::lock();
  state::sticks.sendCommand(cmd.as<JsonObjectConst>(), millis());
  state::unlock();
  beatToPhones(level, n);
}

// ---------- WebSocket ----------

// For a phone afar (far.h): the part of the state the Effects screen shows, a little over half of
// the whole. `playing`: a song is on.
void farHelloDoc(JsonDocument& doc) {
  doc["t"] = "hello";
  doc["far"] = true;
  JsonObject o = doc["system"].to<JsonObject>();
  state::lock();
  o["api"] = API_VERSION;
  o["self"] = state::me.id;
  state::sceneJson(o["scene"].to<JsonObject>());
  state::rosterJson(o["sticks"].to<JsonArray>());
  state::groupJson(o["group"].to<JsonObject>());
  state::groupsJson(o["groups"].to<JsonArray>());
  state::unlock();
  o["playing"] = parade::busy(millis());
}

// News for phones afar, written by the far link's own task when it sends it.
void sceneDoc(JsonDocument& doc) {
  doc["t"] = "scene";
  state::lock();
  state::sceneJson(doc["scene"].to<JsonObject>());
  state::unlock();
}

void sticksDoc(JsonDocument& doc) {
  doc["t"] = "sticks";
  state::lock();
  state::rosterJson(doc["sticks"].to<JsonArray>());
  state::groupJson(doc["group"].to<JsonObject>());
  state::groupsJson(doc["groups"].to<JsonArray>());
  state::unlock();
}

// The whole state as systemJson gives it, written a part at a time (pieces.h): the small fields,
// then each stick, then the show and each song. No part holds the state lock longer than it takes
// to copy its own values, so the list of sticks may change between two parts: a stick that left
// is skipped, and every change is followed by {t:"sticks"} as ever, which puts the phone right.
static void systemPieces(pieces::Out& out) {
  pieces::Object sys(out);
  sys.open();
  {
    JsonDocument doc;
    systemJson(doc.to<JsonObject>(), false);
    sys.members(doc.as<JsonObjectConst>());
  }
  {
    char ids[model::MAX_STICKS][13];
    state::lock();
    int n = state::rosterIds(ids, model::MAX_STICKS);
    state::unlock();
    sys.key("sticks");
    pieces::Array list(out);
    list.open();
    for (int i = 0; i < n && out.ok(); i++) {
      JsonDocument doc;
      state::lock();
      bool have = state::stickJsonOf(ids[i], doc.to<JsonObject>());
      state::unlock();
      if (have) list.add(doc);
    }
    list.close();
  }
  {
    sys.key("show");
    pieces::Object show(out);
    show.open();
    {
      JsonDocument doc;
      state::lock();
      parade::jsonHead(doc.to<JsonObject>(), millis());
      state::unlock();
      show.members(doc.as<JsonObjectConst>());
    }
    show.key("songs");
    pieces::Array list(out);
    list.open();
    for (int i = 0; out.ok(); i++) {
      JsonDocument doc;
      state::lock();
      bool have = parade::songJson(i, doc.to<JsonObject>());
      state::unlock();
      if (!have) break;
      list.add(doc);
    }
    list.close();
    show.close();
  }
  sys.close();
}

static const size_t PIECE = 1460;                // one piece of a long text: what fits one packet

// One fragment of a WebSocket text message, to the phone whose socket `ctx` names.
static bool wsPiece(void* ctx, const char* data, size_t n, bool first, bool last) {
  httpd_ws_frame_t frame = {};
  frame.type = first ? HTTPD_WS_TYPE_TEXT : HTTPD_WS_TYPE_CONTINUE;
  frame.fragmented = true;
  frame.final = last;
  frame.payload = (uint8_t*)data;
  frame.len = n;
  return httpd_ws_send_frame_async(server, (int)(intptr_t)ctx, &frame) == ESP_OK;
}

// On the server's own task, like every frame (deliver): nothing else is sent to the phone between
// two fragments. A phone that stops taking them is dropped and asks again when it is back.
static void helloWork(void* arg) {
  int fd = (int)(intptr_t)arg;
  if (httpd_ws_get_fd_info(server, fd) != HTTPD_WS_CLIENT_WEBSOCKET) return;   // gone while this waited
  char* buf = (char*)malloc(PIECE);
  if (!buf) return;
  pieces::Out out(buf, PIECE, wsPiece, arg);
  out.text("{\"t\":\"hello\",\"system\":");
  systemPieces(out);
  out.text("}");
  if (!out.end()) httpd_sess_trigger_close(server, fd);
  free(buf);
}

static void hello(int fd) {
  if (server) httpd_queue_work(server, helloWork, (void*)(intptr_t)fd);
}

static esp_err_t wsHandler(httpd_req_t* req) {
  int fd = httpd_req_to_sockfd(req);
  if (req->method == HTTP_GET) {
    if (!allowed(req)) return ESP_FAIL;      // a page from somewhere else: the connection is closed, nothing is sent
    // a phone has just connected: note who it is and send it everything
    char query[40] = "", id[12] = "";
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) httpd_query_key_value(query, "c", id, sizeof(id));
    remember(fd, id);
    hello(fd);
    return ESP_OK;
  }

  httpd_ws_frame_t frame = {};
  esp_err_t err = httpd_ws_recv_frame(req, &frame, 0);
  if (err != ESP_OK) return err;
  if (frame.len == 0 || frame.len > 6144) return frame.len ? ESP_FAIL : ESP_OK;
  char* buf = (char*)malloc(frame.len + 1);
  if (!buf) return ESP_ERR_NO_MEM;
  frame.payload = (uint8_t*)buf;
  err = httpd_ws_recv_frame(req, &frame, frame.len);
  if (err == ESP_OK && frame.type == HTTPD_WS_TYPE_TEXT) {
    buf[frame.len] = 0;
    JsonDocument m;
    const char* type = "";
    bool parsed = !deserializeJson(m, buf);
    if (parsed) type = m["t"] | "";
    if (parsed && !strcmp(type, "hello")) {
      // the app also asks for the state itself when its connection opens
      remember(fd, m["c"] | "");
      hello(fd);
    } else if (parsed && !strcmp(type, "game")) {
      // a game on the sticks (src/gameplay.cpp): the Games tab's own words, passed on as they are
      if (m["m"].is<JsonObjectConst>()) gameplay::message(fd, m["m"].as<JsonObjectConst>());
    } else if (parsed && strcmp(type, "pong")) {
      bool hadSeq = !m["seq"].isNull();
      long seqNumber = m["seq"] | 0L;
      bool ok = command(m, clientId(fd), true, true);
      if (hadSeq) {
        JsonDocument ack;
        ack["t"] = ok ? "ack" : "nack";
        ack["seq"] = seqNumber;
        send(fd, ack);
      }
    }
  }
  free(buf);
  return err;
}

// ---------- HTTP ----------

// Who is asking (src/origin.h). A page from the internet gets no answer and changes nothing.
static bool header(httpd_req_t* req, const char* name, char* out, size_t n) {
  out[0] = 0;
  size_t len = httpd_req_get_hdr_value_len(req, name);
  if (!len) return true;                        // not sent
  if (len >= n) return false;                   // too long to be one of ours
  return httpd_req_get_hdr_value_str(req, name, out, n) == ESP_OK;
}

static bool allowed(httpd_req_t* req) {
  char from[96], host[72];
  if (!header(req, "Origin", from, sizeof(from)) || !header(req, "Host", host, sizeof(host))) return false;
  bool ownNetwork = net::mode() == net::SETUP || net::mode() == net::HOSTING;
  return origin::hostOk(host, ownNetwork) && origin::originOk(from, host);
}

static esp_err_t refuse(httpd_req_t* req) {
  httpd_resp_set_status(req, "403 Forbidden");
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"origin\"}");
}

// Lets the page that asked read the answer: only ever a page allowed() has let through.
// `from` has to stay in place until the answer is sent.
static void allowReader(httpd_req_t* req, char* from, size_t n) {
  if (!header(req, "Origin", from, n) || !from[0]) return;
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", from);
  httpd_resp_set_hdr(req, "Vary", "Origin");
}

static esp_err_t preflight(httpd_req_t* req, const char* methods) {
  if (!allowed(req)) return refuse(req);
  char from[96];
  allowReader(req, from, sizeof(from));
  httpd_resp_set_hdr(req, "Access-Control-Allow-Methods", methods);
  httpd_resp_set_hdr(req, "Access-Control-Allow-Headers", "Content-Type");
  return httpd_resp_send(req, nullptr, 0);
}

static esp_err_t sendJson(httpd_req_t* req, const JsonDocument& doc) {
  String body;
  serializeJson(doc, body);
  char from[96];
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  allowReader(req, from, sizeof(from));
  return httpd_resp_send(req, body.c_str(), body.length());
}

static bool httpPiece(void* ctx, const char* data, size_t n, bool, bool) {
  return !n || httpd_resp_send_chunk((httpd_req_t*)ctx, data, n) == ESP_OK;
}

// The same text as systemJson in one document, sent in chunks (pieces.h).
static esp_err_t systemHandler(httpd_req_t* req) {
  if (!allowed(req)) return refuse(req);
  char* buf = (char*)malloc(PIECE);
  if (!buf) return httpd_resp_send_500(req);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  char from[96];
  allowReader(req, from, sizeof(from));        // `from` stays in place until the last chunk
  pieces::Out out(buf, PIECE, httpPiece, req);
  systemPieces(out);
  bool ok = out.end();
  free(buf);
  return ok ? httpd_resp_send_chunk(req, nullptr, 0) : ESP_FAIL;
}

static esp_err_t scanHandler(httpd_req_t* req) {
  if (!allowed(req)) return refuse(req);
  net::Found found[16];
  int n = net::scan(found, 16);
  JsonDocument doc;
  JsonArray list = doc["networks"].to<JsonArray>();
  for (int i = 0; i < n; i++) {
    JsonObject o = list.add<JsonObject>();
    o["ssid"] = found[i].ssid;
    o["rssi"] = found[i].rssi;
    o["lock"] = found[i].lock;
  }
  return sendJson(req, doc);
}

static esp_err_t wifiHandler(httpd_req_t* req) {
  if (!allowed(req)) return refuse(req);
  char body[256];
  int len = httpd_req_recv(req, body, min((size_t)req->content_len, sizeof(body) - 1));
  JsonDocument in, out;
  if (len <= 0 || deserializeJson(in, body, len) || !in["ssid"].is<const char*>()) {
    out["ok"] = false; out["error"] = "badRequest";
    return sendJson(req, out);
  }
  if (net::mode() != net::SETUP) {       // a running stick is moved with the "wifi" command instead
    out["ok"] = false; out["error"] = "notInSetup";
    return sendJson(req, out);
  }
  const char* ssid = in["ssid"];
  // no password given: use the one saved for this network, if there is one
  state::lock();
  const char* old = state::savedPass(ssid);
  String pass = in["pass"].is<const char*>() ? in["pass"].as<const char*>() : (old ? old : "");
  state::unlock();
  const char* problem = net::tryJoin(ssid, pass.c_str());
  if (problem[0]) {
    out["ok"] = false; out["error"] = problem;
    return sendJson(req, out);
  }
  state::rememberWifi(ssid, pass.c_str(), true);
  state::shareWifiFor5Min();             // the other sticks of the set get it by radio
  out["ok"] = true; out["ssid"] = ssid; out["address"] = "http://sticks.local";
  esp_err_t err = sendJson(req, out);
  net::restartSoon(1500);          // comes back on the chosen network, without the setup one
  return err;
}

// A new stick with no router (AIL-236): the setup screen's "No router" choice.
// POST {}                          -> a name and password for the set's own network, not saved yet
// POST {ssid, pass, start: true}   -> saves them, and the stick restarts hosting that network
// Two steps, because the phone has to show the password before the setup network goes away.
static esp_err_t setNetHandler(httpd_req_t* req) {
  if (!allowed(req)) return refuse(req);
  char body[256];
  int len = httpd_req_recv(req, body, min((size_t)req->content_len, sizeof(body) - 1));
  JsonDocument in, out;
  if (len > 0 && deserializeJson(in, body, len)) {
    out["ok"] = false; out["error"] = "badRequest";
    return sendJson(req, out);
  }
  if (net::mode() != net::SETUP) {       // a running set makes it with the "setnet" command instead
    out["ok"] = false; out["error"] = "notInSetup";
    return sendJson(req, out);
  }
  if (!(in["start"] | false)) {
    char ssid[33], key[64];
    state::lock();
    setNetLogin(ssid, key);
    state::unlock();
    out["ok"] = true; out["ssid"] = ssid; out["pass"] = key;
    return sendJson(req, out);
  }
  const char* ssid = in["ssid"] | "";
  const char* key = in["pass"] | "";
  if (!state::isSetNet(ssid) || strlen(ssid) > 32 || strlen(key) < 8 || strlen(key) > 63) {
    out["ok"] = false; out["error"] = "badRequest";
    return sendJson(req, out);
  }
  state::lock();
  state::rememberSetNet(ssid, key);
  if (!state::me.slot) {                 // the stick that makes the network is stick 1: it hosts first
    bool wasDefault = state::me.defaultName();
    state::me.slot = 1;
    if (wasDefault) state::me.nameFromSlot();
  }
  state::unlock();
  out["ok"] = true; out["ssid"] = ssid; out["address"] = "http://sticks.local";
  esp_err_t err = sendJson(req, out);
  net::hostNext();
  net::restartSoon(1500);          // comes back hosting the set's network, without the setup one
  return err;
}

// POST {"url":"http://192.168.1.20/"}: a games program says where it is. {"url":""} says it stopped.
static esp_err_t gamesOptions(httpd_req_t* req) {
  return preflight(req, "POST, OPTIONS");
}

static void gamesChanged() {
  JsonDocument doc;
  doc["t"] = "games";
  if (gamesOn()) doc["url"] = gamesUrl;
  broadcast(doc);
}

static esp_err_t gamesHandler(httpd_req_t* req) {
  if (!allowed(req)) return refuse(req);
  char body[160];
  int len = httpd_req_recv(req, body, min((size_t)req->content_len, sizeof(body) - 1));
  JsonDocument in, out;
  const char* url = nullptr;
  if (len > 0 && !deserializeJson(in, body, len) && in["url"].is<const char*>()) url = in["url"];
  bool ok = url && (!url[0] || (!strncmp(url, "http://", 7) && strlen(url) < sizeof(gamesUrl)));
  if (!ok) { out["ok"] = false; out["error"] = "badRequest"; return sendJson(req, out); }
  bool was = gamesOn(), same = !strcmp(url, gamesUrl);
  strlcpy(gamesUrl, url, sizeof(gamesUrl));
  gamesHeard = millis();
  if (was != gamesOn() || !same) gamesChanged();
  out["ok"] = true;
  return sendJson(req, out);
}

// sticks.local/play: straight to the app's Games tab if a program has said where the games are; otherwise a
// short page that says there are none right now and leads back to the app.
static esp_err_t playPage(httpd_req_t* req) {
  if (gamesOn()) {
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "/games");    // the games are a tab of the app now; the address stays here
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, nullptr, 0);
  }
  static const char page[] =
    "<!doctype html><html lang=en><head><meta charset=utf-8>"
    "<meta name=viewport content='width=device-width,initial-scale=1,viewport-fit=cover'>"
    "<meta name=apple-mobile-web-app-capable content=yes><meta name=apple-mobile-web-app-title content='Sticks! Games'>"
    "<link rel=apple-touch-icon href=/assets/bang-180.png><title>Sticks! Games</title>"
    "<style>body{margin:0;min-height:100vh;display:grid;place-content:center;gap:18px;text-align:center;"
    "background:#08080a;color:#fff;font:900 22px/1.2 -apple-system,system-ui,sans-serif}"
    "a{color:#08080a;background:#ffd400;padding:14px 22px;border-radius:12px 10px 13px 9px;text-decoration:none;"
    "transform:rotate(-1.5deg);justify-self:center}p{margin:0}small{font-weight:600;font-size:15px;color:#aaa}</style>"
    "<meta http-equiv=refresh content=10></head><body><p>No games right now</p>"
    "<small>They start when a games computer is on.</small><a href=/>Open Sticks!</a></body></html>";
  httpd_resp_set_type(req, "text/html");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, page, sizeof(page) - 1);
}

// The app posts the new firmware straight to each stick, from a page another stick served.
static esp_err_t otaOptions(httpd_req_t* req) {
  return preflight(req, "POST, OPTIONS");
}

// Updates from sticks.party (fwupdate.h). Open to pages served by any stick, like /api/ota.
static esp_err_t updateOptions(httpd_req_t* req) {
  return preflight(req, "GET, POST, OPTIONS");
}

// With the update status: the songs this stick has, and whether they are its own (stored, kept
// through updates) or the firmware's (an update from the feed would take them away).
static void songsStatus(JsonObject o) {
  o["songs"] = parade::songCount();
  o["songsStored"] = songstore::stored();
}

static esp_err_t updateGet(httpd_req_t* req) {
  if (!allowed(req)) return refuse(req);
  JsonDocument out;
  fwupdate::statusJson(out.to<JsonObject>());
  songsStatus(out.as<JsonObject>());
  return sendJson(req, out);
}

static esp_err_t updatePost(httpd_req_t* req) {
  if (!allowed(req)) return refuse(req);
  char body[128];
  int len = httpd_req_recv(req, body, min((size_t)req->content_len, sizeof(body) - 1));
  JsonDocument in, out;
  const char* err = "badRequest";
  if (len > 0 && !deserializeJson(in, body, len) && in.is<JsonObject>()) err = fwupdate::command(in.as<JsonObjectConst>());
  fwupdate::statusJson(out.to<JsonObject>());
  songsStatus(out.as<JsonObject>());
  out["ok"] = !err[0];
  if (err[0]) out["error"] = err;
  return sendJson(req, out);
}

// The logbook, and whether this stick checks in with sticks.party (fleet.h). Open to pages served
// by any stick, like /api/update.
static esp_err_t fleetGet(httpd_req_t* req) {
  if (!allowed(req)) return refuse(req);
  JsonDocument out;
  fleet::statusJson(out.to<JsonObject>());
  return sendJson(req, out);
}

static esp_err_t fleetPost(httpd_req_t* req) {
  if (!allowed(req)) return refuse(req);
  char body[96];
  int len = httpd_req_recv(req, body, min((size_t)req->content_len, sizeof(body) - 1));
  JsonDocument in, out;
  const char* err = "badRequest";
  if (len > 0 && !deserializeJson(in, body, len) && in.is<JsonObject>()) err = fleet::command(in.as<JsonObjectConst>());
  fleet::statusJson(out.to<JsonObject>());
  out["ok"] = !err[0];
  if (err[0]) out["error"] = err;
  return sendJson(req, out);
}

// Linking this stick to its owner's account (account.h). Open to pages served by any stick.
static esp_err_t linkGet(httpd_req_t* req) {
  if (!allowed(req)) return refuse(req);
  JsonDocument out;
  account::statusJson(out.to<JsonObject>());
  return sendJson(req, out);
}

static esp_err_t linkPost(httpd_req_t* req) {
  if (!allowed(req)) return refuse(req);
  char body[384];                              // an answer with a phone's two keys is about 270 bytes
  int len = 0;
  if (req->content_len < sizeof(body)) {
    while (len < (int)req->content_len) {
      int n = httpd_req_recv(req, body + len, req->content_len - len);
      if (n <= 0) { len = 0; break; }
      len += n;
    }
  }
  JsonDocument in, out;
  const char* err = "badRequest";
  JsonObject o = out.to<JsonObject>();
  if (len > 0 && !deserializeJson(in, body, len) && in.is<JsonObject>()) err = account::command(in.as<JsonObjectConst>(), o);
  o["ok"] = !err[0];
  if (err[0]) o["error"] = err;
  return sendJson(req, out);
}

// Control from afar (far.h): the line and the phones that may, and forgetting one. A phone is let in
// with the answer to the linking colors (linkPost), at home.
//   GET /api/far                  the line, the phones, this stick's public keys
//   DELETE /api/far/<phone id>    forget a phone
static esp_err_t farGet(httpd_req_t* req) {
  if (!allowed(req)) return refuse(req);
  JsonDocument out;
  far::statusJson(out.to<JsonObject>());
  return sendJson(req, out);
}

static esp_err_t farDelete(httpd_req_t* req) {
  if (!allowed(req)) return refuse(req);
  static const char PREFIX[] = "/api/far/";
  JsonDocument out;
  const char* err = strncmp(req->uri, PREFIX, sizeof(PREFIX) - 1) ? "badRequest" : far::forget(req->uri + sizeof(PREFIX) - 1);
  out["ok"] = !err[0];
  if (err[0]) out["error"] = err;
  return sendJson(req, out);
}

// ?sig= carries the build's signature (fwupdate.h). Without one, only a stick that takes unsigned
// files (a build made on a computer, or a release build just plugged in) installs it.
// Query values arrive as sent: %2B stays %2B. Decoded in place ("+" is kept: base64 uses it).
static void urlDecode(char* s) {
  auto hex = [](char c) -> int { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; };
  char* o = s;
  for (const char* i = s; *i; i++) {
    int h, l;
    if (*i == '%' && (h = hex(i[1])) >= 0 && (l = hex(i[2])) >= 0) { *o++ = (char)(h * 16 + l); i += 2; }
    else *o++ = *i;
  }
  *o = 0;
}

// The next piece of an uploaded file. Whoever sends it may go quiet (a phone that left, a link that
// dropped without a word): after 20 s of silence it is given up. The server has one task, so an
// upload waited for without end kept every other phone out, and the watchdog below, which stops the
// server and waits for that same task, waited with it.
static int nextPiece(httpd_req_t* req, char* to, size_t n) {
  for (int quiet = 0; quiet < 2; quiet++) {     // each wait is recv_wait_timeout, 10 s
    int got = httpd_req_recv(req, to, n);
    if (got != HTTPD_SOCK_ERR_TIMEOUT) return got;
  }
  return 0;
}

static esp_err_t otaHandler(httpd_req_t* req) {
  if (!allowed(req)) return refuse(req);
  JsonDocument out;
  char query[512] = "", sig[320] = "", version[16] = "";
  if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
    httpd_query_key_value(query, "sig", sig, sizeof(sig));
    httpd_query_key_value(query, "v", version, sizeof(version));
    urlDecode(sig);
    urlDecode(version);
  }
  if (!sig[0] && !fwupdate::unsignedAllowed()) {
    out["ok"] = false; out["error"] = "unsigned";
    httpd_resp_set_status(req, "403 Forbidden");
    return sendJson(req, out);
  }
  fwupdate::Signature check;
  check.start();
  size_t total = req->content_len, got = 0;
  bool ok = total > 0 && fwupdate::beginImage(total);
  const char* why = "updateFailed";
  if (ok) {
    static uint8_t chunk[2048];
    while (got < total) {
      int n = nextPiece(req, (char*)chunk, min(sizeof(chunk), total - got));
      if (n <= 0 || !fwupdate::writeImage(chunk, n)) { ok = false; break; }
      check.add(chunk, n);
      got += n;
      lights::setProgress((float)got / total);
    }
    if (ok && sig[0] && !check.check(sig)) { ok = false; why = check.why(); }
    ok = ok && fwupdate::finishImage(version);
    if (!ok) { fwupdate::cancelImage(); lights::failed(); }
  }
  out["ok"] = ok;
  if (ok) out["bytes"] = got; else out["error"] = why;
  if (!ok) httpd_resp_set_status(req, "500 Internal Server Error");
  esp_err_t err = sendJson(req, out);
  if (ok) net::restartSoon(1000);
  return err;
}

// POST /api/songs: a song file (tools/parade_bake.py --blob) into the stick's own storage, where it
// stays through firmware updates (songstore.h). DELETE /api/songs: no stored songs. Either takes
// effect at the restart that follows. Open to pages served by any stick, like /api/ota.
static esp_err_t songsOptions(httpd_req_t* req) {
  return preflight(req, "POST, DELETE, OPTIONS");
}

static const char* songsBusy() {
  if (parade::busy(millis())) return "playing";
  if (Update.isRunning() || fwupdate::busy()) return "updating";
  return "";
}

static esp_err_t songsAnswer(httpd_req_t* req, const char* why, size_t bytes) {
  JsonDocument out;
  out["ok"] = !why[0];
  if (why[0]) {
    out["error"] = why;
    httpd_resp_set_status(req, !strcmp(why, "playing") || !strcmp(why, "updating") ? "409 Conflict" : "400 Bad Request");
  } else if (bytes) out["bytes"] = bytes;
  esp_err_t err = sendJson(req, out);
  if (!why[0]) net::restartSoon(1000);   // the songs are read at start-up
  return err;
}

static esp_err_t songsPost(httpd_req_t* req) {
  if (!allowed(req)) return refuse(req);
  const char* why = songsBusy();
  size_t total = req->content_len, got = 0;
  uint8_t* chunk = (uint8_t*)malloc(2048);    // the heap: static memory is nearly full
  if (!chunk) return songsAnswer(req, "noMemory", 0);
  // the header first: a file that is not songs, or too big, is refused before anything is written
  while (!why[0] && got < songfile::HEADER && got < total) {
    int n = nextPiece(req, (char*)chunk + got, songfile::HEADER - got);
    if (n <= 0) { why = "short"; break; }
    got += n;
  }
  if (!why[0]) why = songstore::start(chunk, got, total);
  while (!why[0] && got < total) {
    int n = nextPiece(req, (char*)chunk, min((size_t)2048, total - got));
    if (n <= 0) { songstore::abort(); why = "short"; break; }
    why = songstore::add(chunk, n);
    got += n;
  }
  free(chunk);
  if (!why[0]) why = songstore::finish();
  return songsAnswer(req, why, total);
}

static esp_err_t songsDelete(httpd_req_t* req) {
  if (!allowed(req)) return refuse(req);
  const char* why = songsBusy();
  if (!why[0]) why = songstore::clear();
  return songsAnswer(req, why, 0);
}

// Personal effects (personal.h). GET: the ones this stick has. POST: one effect file, saved and ready
// at once, no restart. DELETE: takes them all off.
static esp_err_t fxOptions(httpd_req_t* req) { return preflight(req, "GET, POST, DELETE, OPTIONS"); }
static esp_err_t fxAnswer(httpd_req_t* req, const char* why) {
  JsonDocument out;
  out["ok"] = !why[0];
  if (why[0]) { out["error"] = why; httpd_resp_set_status(req, "400 Bad Request"); }
  personal::json(out["effects"].to<JsonArray>());
  return sendJson(req, out);
}
static esp_err_t fxGet(httpd_req_t* req) { return allowed(req) ? fxAnswer(req, "") : refuse(req); }
static esp_err_t fxPost(httpd_req_t* req) {
  if (!allowed(req)) return refuse(req);
  const size_t total = req->content_len;
  if (total < (size_t)fxvm::HEAD || total > (size_t)fxvm::MOST) return fxAnswer(req, "badLength");
  uint8_t* file = (uint8_t*)malloc(total);
  if (!file) return fxAnswer(req, "noMemory");
  const char* why = "";
  for (size_t got = 0; got < total;) {
    const int n = nextPiece(req, (char*)file + got, total - got);
    if (n <= 0) { why = "short"; break; }
    got += n;
  }
  if (!why[0]) why = personal::put(file, total);
  free(file);
  return fxAnswer(req, why);
}
static esp_err_t fxDelete(httpd_req_t* req) {
  if (!allowed(req)) return refuse(req);
  const char* why = personal::clear();
  rosterChanged();
  sceneChanged();
  return fxAnswer(req, why);
}

// On the set's own network there is no internet. A phone checks by asking a fixed address; told
// "no", it may leave the network or cover the app with a sign-in sheet. So the stick hosting it
// gives each phone the answer that means "yes" (AIL-236).
static bool internetOk(httpd_req_t* req, const char* path) {
  if (net::mode() != net::HOSTING) return false;
  if (!strcmp(path, "/generate_204") || !strcmp(path, "/gen_204")) {            // Android, Chrome
    httpd_resp_set_status(req, "204 No Content");
    httpd_resp_send(req, nullptr, 0);
    return true;
  }
  const char* text = nullptr;
  if (!strcmp(path, "/hotspot-detect.html") || !strcmp(path, "/library/test/success.html"))   // iPhone, Mac
    text = "<HTML><HEAD><TITLE>Success</TITLE></HEAD><BODY>Success</BODY></HTML>";
  else if (!strcmp(path, "/connecttest.txt")) text = "Microsoft Connect Test";      // Windows
  else if (!strcmp(path, "/ncsi.txt")) text = "Microsoft NCSI";
  if (!text) return false;
  httpd_resp_set_type(req, text[0] == '<' ? "text/html" : "text/plain");
  httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
  httpd_resp_sendstr(req, text);
  return true;
}

static esp_err_t fileHandler(httpd_req_t* req) {
  char path[96];
  strlcpy(path, req->uri, sizeof(path));
  if (char* q = strchr(path, '?')) *q = 0;
  if (internetOk(req, path)) return ESP_OK;
  if (!strcmp(path, "/play") || !strcmp(path, "/play/")) return playPage(req);
  const WebAsset* found = nullptr;
  for (size_t i = 0; i < kWebAssetCount; i++) if (!strcmp(kWebAssets[i].path, path)) found = &kWebAssets[i];
  // A cached page can request another version's bundle during an update.
  // Do not cache an HTML fallback as JavaScript or CSS.
  if (!found && !strncmp(path, "/assets/controller-", sizeof("/assets/controller-") - 1)) {
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send_404(req);
  }
  // "/", and any address a phone tries while on the setup network, opens the app
  if (!found) for (size_t i = 0; i < kWebAssetCount; i++) if (!strcmp(kWebAssets[i].path, "/index.html")) found = &kWebAssets[i];
  if (!found) return httpd_resp_send_404(req);
  // A tag made from the file's contents: the browser sends it back, and an unchanged file is
  // answered with "not modified" and no body. Bundles use content-based names.
  // Revalidation must preserve the same MIME type and encoding as a full response.
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < found->size; i++) h = (h ^ found->data[i]) * 16777619u;
  char etag[16], theirs[24] = "";
  snprintf(etag, sizeof(etag), "\"%08x\"", (unsigned)h);
  httpd_resp_set_hdr(req, "ETag", etag);
  httpd_resp_set_hdr(req, "Cache-Control", !strncmp(found->path, "/assets/", 8) ? "max-age=604800" : "no-cache");
  httpd_resp_set_type(req, found->mime);
  if (found->gzip) httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
  if (httpd_req_get_hdr_value_str(req, "If-None-Match", theirs, sizeof(theirs)) == ESP_OK && !strcmp(theirs, etag)) {
    httpd_resp_set_status(req, "304 Not Modified");
    return httpd_resp_send(req, nullptr, 0);
  }
  return httpd_resp_send(req, (const char*)found->data, found->size);
}

// ---------- watchdog ----------

// The web server stopped taking phones on a stick now and then (Stick 2, Dec 19 and 20): it took
// the connection and dropped it at once, while the lights and the other sticks carried on, so the
// app kept trying a stick that would never answer. So the stick asks itself, every 30 s, from its
// own task (a stuck answer must not hold up the lights). Three misses in a row restart the server;
// three more after that restart the stick. It only acts once it has heard itself answer since it
// started, so a stick that can't reach itself at all is left alone.
static esp_err_t aliveHandler(httpd_req_t* req) {
  httpd_resp_set_type(req, "text/plain");
  return httpd_resp_send(req, "ok", 2);
}


// 0 answered; 1 no connection; 2 no answer; 3 a wrong answer
static int askAt(IPAddress at) {
  WiFiClient c;
  if (!c.connect(at, 80, 3000)) return 1;
  c.print("GET /api/alive HTTP/1.0\r\nConnection: close\r\n\r\n");
  uint32_t t = millis();
  char head[16] = {0};
  size_t got = 0;
  while (millis() - t < 4000 && got < sizeof(head) - 1) {
    int b = c.read();
    if (b < 0) { if (!c.connected()) break; delay(10); continue; }
    head[got++] = (char)b;
  }
  c.stop();
  if (!got) return 2;
  return got >= 12 && !strncmp(head + 9, "200", 3) ? 0 : 3;
}
static bool askMyself() {
  IPAddress me = net::mode() == net::HOSTING ? WiFi.softAPIP() : WiFi.localIP();
  if ((uint32_t)me == 0) return true;   // no network: nothing to ask
  wdLastLoop = askAt(IPAddress(127, 0, 0, 1));
  if (wdLastLoop == 0) return true;
  wdLastOwn = askAt(me);
  return wdLastOwn == 0;
}

static void watchdogTask(void*) {
  int missed = 0;
  bool serverRestarted = false;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(30000));
#ifndef STICK_RELEASE_BUILD
    if (wdStopTest) {   // bench test: stop the server and let the watchdog find it
      wdStopTest = false;
      if (server) { httpd_handle_t old = server; server = nullptr; vTaskDelay(pdMS_TO_TICKS(200)); httpd_stop(old); }
      Serial.println("web watchdog test: server stopped");
    }
#endif
    if (!net::online() || fwupdate::busy()) { missed = 0; continue; }
    wdProbes = wdProbes + 1;
    if (askMyself()) { wdHeard = true; missed = 0; serverRestarted = false; continue; }
    wdMisses = wdMisses + 1;
    if (!wdHeard || ++missed < 3) continue;
    missed = 0;
    if (!serverRestarted) {
      Serial.println("web watchdog: the server stopped answering, restarting it");
      serverRestarted = true;
      wdServerRestarts = wdServerRestarts + 1;
      if (server) { httpd_handle_t old = server; server = nullptr; vTaskDelay(pdMS_TO_TICKS(200)); httpd_stop(old); }
      begin();
    } else {
      Serial.println("web watchdog: still no answer, restarting the stick");
      net::restartSoon(500);
    }
  }
}

// ---------- start ----------

bool resizeWanted = false;

void begin() {
  for (auto& c : clients) c.fd = -1;
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.max_uri_handlers = 34;
  config.max_open_sockets = 7;
  config.lru_purge_enable = true;      // a new phone can take the place of the one idle longest
  config.uri_match_fn = httpd_uri_match_wildcard;
  config.stack_size = 8192;
  config.recv_wait_timeout = 10;
  static bool watching = false;
  if (!watching) { watching = true; xTaskCreatePinnedToCore(watchdogTask, "webwd", 4096, nullptr, 1, nullptr, 0); }
  if (httpd_start(&server, &config) != ESP_OK) { server = nullptr; return; }

  static const httpd_uri_t routes[] = {
    {"/ws", HTTP_GET, wsHandler, nullptr, true, false, nullptr},
    {"/api/system", HTTP_GET, systemHandler, nullptr, false, false, nullptr},
    {"/api/alive", HTTP_GET, aliveHandler, nullptr, false, false, nullptr},
    {"/api/wifi/scan", HTTP_GET, scanHandler, nullptr, false, false, nullptr},
    {"/api/wifi", HTTP_POST, wifiHandler, nullptr, false, false, nullptr},
    {"/api/setnet", HTTP_POST, setNetHandler, nullptr, false, false, nullptr},
    {"/api/ota", HTTP_POST, otaHandler, nullptr, false, false, nullptr},
    {"/api/ota", HTTP_OPTIONS, otaOptions, nullptr, false, false, nullptr},
    {"/api/update", HTTP_GET, updateGet, nullptr, false, false, nullptr},
    {"/api/update", HTTP_POST, updatePost, nullptr, false, false, nullptr},
    {"/api/update", HTTP_OPTIONS, updateOptions, nullptr, false, false, nullptr},
    {"/api/fleet", HTTP_GET, fleetGet, nullptr, false, false, nullptr},
    {"/api/fleet", HTTP_POST, fleetPost, nullptr, false, false, nullptr},
    {"/api/fleet", HTTP_OPTIONS, updateOptions, nullptr, false, false, nullptr},
    {"/api/link", HTTP_GET, linkGet, nullptr, false, false, nullptr},
    {"/api/link", HTTP_POST, linkPost, nullptr, false, false, nullptr},
    {"/api/link", HTTP_OPTIONS, updateOptions, nullptr, false, false, nullptr},
    {"/api/far", HTTP_GET, farGet, nullptr, false, false, nullptr},
    {"/api/far/*", HTTP_DELETE, farDelete, nullptr, false, false, nullptr},
    {"/api/far/*", HTTP_OPTIONS, songsOptions, nullptr, false, false, nullptr},
    {"/api/songs", HTTP_POST, songsPost, nullptr, false, false, nullptr},
    {"/api/songs", HTTP_DELETE, songsDelete, nullptr, false, false, nullptr},
    {"/api/songs", HTTP_OPTIONS, songsOptions, nullptr, false, false, nullptr},
    {"/api/fx", HTTP_GET, fxGet, nullptr, false, false, nullptr},
    {"/api/fx", HTTP_POST, fxPost, nullptr, false, false, nullptr},
    {"/api/fx", HTTP_DELETE, fxDelete, nullptr, false, false, nullptr},
    {"/api/fx", HTTP_OPTIONS, fxOptions, nullptr, false, false, nullptr},
    {"/api/games", HTTP_POST, gamesHandler, nullptr, false, false, nullptr},
    {"/api/games", HTTP_OPTIONS, gamesOptions, nullptr, false, false, nullptr},
    {"/*", HTTP_GET, fileHandler, nullptr, false, false, nullptr},
  };
  for (auto& r : routes) httpd_register_uri_handler(server, &r);
}

// The set's network for leaving home (AIL-376). On a router, a set with none makes one by itself,
// so it is on every stick before any stick leaves; and each stick passes on the one it holds now
// and then, so sticks that were off, or new, catch up. Sticks that made one at the same moment
// settle on one (the lower name, in "setnet" above).
static const uint32_t AWAY_MAKE_MS = 60000;    // this long on a router first, plus 5 s per stick number
static const uint32_t AWAY_SHARE_MS = 120000;  // passed on this often, plus a little at random
static void awayTick(uint32_t now) {
  static uint32_t onSince = 0, sharedAt = 0, shareEvery = AWAY_SHARE_MS;
  static bool asked = false;
  state::lock();
  bool router = net::mode() == net::ONLINE && !state::isSetNet(state::wifi.ssid);
  state::unlock();
  if (!router) { onSince = 0; return; }
  if (!onSince) {
    onSince = now ? now : 1;
    sharedAt = now - shareEvery + 3000 + esp_random() % 5000;
    asked = false;
    return;   // Wait for peers before creating a network, even when the clock reads zero.
  }
  state::lock();
  const state::Wifi* own = state::setNet();
  bool off = state::awayOff();
  uint32_t rev = state::setNetRev();
  uint8_t slot = state::me.slot;
  JsonDocument cmd;
  bool made = false;
  if (!own && !off && now - onSince >= AWAY_MAKE_MS + 5000u * (slot ? slot : 20)) {
    char ssid[33], key[64];
    setNetLogin(ssid, key);
    state::rememberSetNet(ssid, key);
    state::setNetVersion(rev, false);
    own = state::setNet();
    made = true;
    Serial.printf("made the set's network \"%s\" for leaving home\n", ssid);
    sharedAt = now - shareEvery;     // pass it on at once
  }
  // A stick without one asks the others first, so a stick that comes online never makes a new one
  // over the set's (a stick made its own after an update, Dec 16, and its password won).
  if (!own && !off && !asked && now - onSince >= 2000) {
    asked = true;
    cmd["t"] = "setnet";
    cmd["ask"] = true;
    state::sticks.sendCommand(cmd.as<JsonObjectConst>(), now);
    cmd.clear();
  }
  if (awayShareSoon) { awayShareSoon = false; if (now - sharedAt > 5000) sharedAt = now - shareEvery + 500 + esp_random() % 1500; }
  if (now - sharedAt >= shareEvery && (own || off)) {
    sharedAt = now;
    shareEvery = AWAY_SHARE_MS + esp_random() % 30000;
    cmd["t"] = "setnet";
    cmd["rev"] = rev;
    if (own) { cmd["ssid"] = own->ssid; cmd["pass"] = own->pass; } else cmd["off"] = true;
    state::sticks.sendCommand(cmd.as<JsonObjectConst>(), now);
  }
  state::unlock();
  if (made) networkChanged();
}

// The app expects to hear from the stick every five seconds, and closes a silent connection.
void loop() {
  static uint32_t lastPing = 0, lastSignal = 0;
  uint32_t now = millis();
  if (now - lastPing >= 5000) {
    lastPing = now;
    JsonDocument doc;
    doc["t"] = "ping";
    doc["now"] = now;
    broadcast(doc);
  }
  if (pair::takeChanged()) {
    JsonDocument doc;
    doc["t"] = "pending";
    pair::pendingJson(doc["pending"].to<JsonArray>());
    broadcast(doc);
  }
  // signal strength and uptime change slowly: refresh the whole list now and then
  if (now - lastSignal >= 15000 && net::online()) {
    lastSignal = now;
    rosterChanged();
  }
  awayTick(now);
}

}  // namespace web
