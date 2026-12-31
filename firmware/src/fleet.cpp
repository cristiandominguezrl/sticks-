#include "fleet.h"

#include <Preferences.h>
#include <WiFi.h>
#include <esp_system.h>
#include <mbedtls/sha256.h>

#include "dmx.h"
#include "far.h"
#include "fleetlog.h"
#include "fwupdate.h"
#include "gameplay.h"
#include "lights.h"
#include "livestream.h"
#include "net.h"
#include "paradeplay.h"
#include "state.h"
#include "stripio.h"
#include "uECC.h"
#include "wallclock.h"

namespace fleet {

static const char HOST[] = "sticks.party";
static const char CHECKIN[] = "/fleet/checkin", LINKED[] = "/fleet/linked";
// A check-in borrows about 12 KB for a few seconds (its task's stack, a socket, the JSON). The
// lowest the free memory gets during songs is about 45 KB, and that floor is not to be touched:
// with less than this free, the check-in waits.
static const uint32_t NEED_HEAP = 58000;
static const uint32_t TASK_STACK = 8192;

static Preferences prefs;
static Log logbook;
static Counter counter;
static SaveTimer saver;
static CheckIn checkin;
static Asks asks;
static bool share = false;                    // it may report
static bool isLinked = false;                 // to an account, as the server last said
static Owner owner;                           // and to whose, for the phones afar (far.h)
static bool haveKey = false;
static uint8_t pubKey[64];
static bool tried = false, lastOk = false;
static uint32_t lastAt = 0, checkSession = 0, lastSpare = 0;
static const char* lastWhy = "";
static bool nowLit = true, nowBusy = false, nowShow = false;
static Kind nowKind = EFFECT;

// The logbook and the check-in's timing are touched by the main loop, the web server and the
// check-in's own task. Never held across flash or socket work.
static StaticSemaphore_t guardStorage;
static SemaphoreHandle_t guard;
struct Guard {
  Guard() { xSemaphoreTake(guard, portMAX_DELAY); }
  ~Guard() { xSemaphoreGive(guard); }
};
// One maker of the key pair at a time: a check-in and a ticket may both want the first one.
static StaticSemaphore_t makerStorage;
static SemaphoreHandle_t maker;

static Start startKind() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return POWER_UP;
    case ESP_RST_SW: return RESTART;                 // asked for: an update, a new Wi-Fi
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return CRASH;
    case ESP_RST_BROWNOUT: return BROWNOUT;          // the supply sagged
    default: return OTHER;
  }
}

static int rng(uint8_t* dest, unsigned size) {
  esp_fill_random(dest, size);                       // true random numbers while the radio is on
  return 1;
}

void begin() {
  guard = xSemaphoreCreateMutexStatic(&guardStorage);
  maker = xSemaphoreCreateMutexStatic(&makerStorage);
  prefs.begin("fleet", false);
  uint8_t raw[192];                                  // room for a longer logbook from a later build
  size_t n = prefs.isKey("log") ? prefs.getBytes("log", raw, sizeof(raw)) : 0;
  logbook = load(raw, n);
  Start s = startKind();
  logbook.starts[s]++;
  logbook.lastStart = s;
  share = prefs.getBool("share", false);
  isLinked = prefs.getBool("linked", false);
  if (prefs.isKey("owner")) prefs.getString("owner", owner.name, sizeof(owner.name));
  owner.ticket = prefs.isKey("ticket") ? prefs.getUInt("ticket", 0) : 0;
  owner.leaving = prefs.isKey("leaving");
  haveKey = prefs.isKey("pub") && prefs.getBytes("pub", pubKey, sizeof(pubKey)) == sizeof(pubKey);
  uECC_set_rng(rng);
  saver.changed();                                   // this start is written down at once
}

static void save(uint32_t now) {
  Log copy;
  {
    Guard lock;
    copy = logbook;
  }
  {
    stripio::Guard gate;                             // not while the strip is being sent (stripio.h)
    prefs.putBytes("log", &copy, sizeof(copy));
  }
  Guard lock;
  saver.saved(now);
}

void saveNow() { save(millis()); }

// ---------- the check-in ----------

// The stick's key pair, made the first time it is needed. Half a second of sums, done on the
// check-in's own task, so the lights never wait for it.
static bool makeKeys(uint8_t priv[32]) {
  if (haveKey && prefs.getBytes("key", priv, 32) == 32) return true;
  uint8_t pub[64];
  if (!uECC_make_key(pub, priv, uECC_secp256r1())) return false;
  {
    stripio::Guard gate;
    prefs.putBytes("key", priv, 32);
    prefs.putBytes("pub", pub, sizeof(pub));
  }
  Guard lock;
  memcpy(pubKey, pub, sizeof(pubKey));
  haveKey = true;
  return true;
}
static bool keys(uint8_t priv[32]) {
  xSemaphoreTake(maker, portMAX_DELAY);
  bool ok = makeKeys(priv);
  xSemaphoreGive(maker);
  return ok;
}

// Signs `n` bytes with the stick's key.
static bool sign(uint8_t priv[32], const char* text, size_t n, uint8_t sig[64]) {
  uint8_t hash[32];
  mbedtls_sha256_ret((const uint8_t*)text, n, hash, 0);
  int ok = uECC_sign(priv, hash, sizeof(hash), sig, uECC_secp256r1());
  memset(priv, 0, 32);
  delay(1);                                          // the sums are long: let the rest of this core breathe
  return ok;
}

static void logFields(JsonObject o, const Log& l) {
  o["on"] = l.onS;
  o["lit"] = l.litS;
  o["fx"] = l.kindS[EFFECT];
  o["song"] = l.kindS[SONG];
  o["game"] = l.kindS[GAME];
  o["desk"] = l.kindS[DESK];
  JsonObject s = o["starts"].to<JsonObject>();
  for (int i = 0; i < STARTS; i++) s[startName(i)] = l.starts[i];
  o["last"] = startName(l.lastStart);
  JsonArray full = o["full"].to<JsonArray>(), zones = o["zones"].to<JsonArray>(), levels = o["levels"].to<JsonArray>();
  for (uint32_t v : l.fullS) full.add(v);
  for (uint32_t v : l.zoneS) zones.add(v);
  for (uint32_t v : l.levelS) levels.add(v);
}

// Everything a check-in says. No names and nothing a person typed: see fleet.h.
static size_t body(char* out, size_t cap, uint32_t seq, const Log& l) {
  JsonDocument doc;
  doc["v"] = 1;
  state::lock();
  doc["id"] = state::me.id;
  doc["seq"] = seq;
  doc["fw"] = FW_VERSION;
  doc["slot"] = state::me.slot;
  doc["group"] = state::me.group;
  doc["leds"] = state::me.leds;
  state::unlock();
  char channel[13] = "", back[24] = "";               // copied out: the update status is gone before this is written
  bool release = false;
  {
    JsonDocument up;
    fwupdate::statusJson(up.to<JsonObject>());
    strlcpy(channel, up["channel"] | "", sizeof(channel));
    strlcpy(back, up["rolledBack"] | "", sizeof(back));
    release = up["release"] | false;
  }
  doc["channel"] = channel;
  doc["release"] = release;
  if (back[0]) doc["rolledBack"] = back;
  doc["up"] = millis() / 1000;
  doc["rssi"] = WiFi.RSSI();
  doc["heap"] = ESP.getFreeHeap();
  doc["heapMin"] = ESP.getMinFreeHeap();
  logFields(doc["log"].to<JsonObject>(), l);
  return serializeJson(doc, out, cap);
}

// One POST. Returns the HTTP status (0: no connection, or no answer) with the start of the
// answer's body in `answer`.
static int post(const char* path, const char* text, size_t n, const uint8_t sig[64], char* answer, size_t cap) {
  char key64[92], sig64[92];
  base64Encode(pubKey, sizeof(pubKey), key64);
  base64Encode(sig, 64, sig64);
  Reply reply(answer, cap);
  IPAddress ip;
  net::keepIPv4NameServers();
  if (!WiFi.hostByName(HOST, ip) || ip == IPAddress(0, 0, 0, 0)) return 0;
  WiFiClient client;
  if (!client.connect(ip, 80, 8000)) return 0;
  client.printf("POST %s HTTP/1.0\r\nHost: %s\r\nContent-Type: application/json\r\nContent-Length: %u\r\n"
                "X-Sticks-Key: %s\r\nX-Sticks-Sig: %s\r\nConnection: close\r\n\r\n",
                path, HOST, (unsigned)n, key64, sig64);
  client.write((const uint8_t*)text, n);
  uint8_t chunk[128];
  const uint32_t began = millis();
  uint32_t quiet = began;
  // until the server hangs up, goes quiet, or has had long enough altogether
  while (!reply.full() && millis() - quiet < 8000 && millis() - began < 20000) {
    int r = client.available() ? client.read(chunk, sizeof(chunk)) : 0;
    if (r > 0) { reply.feed(chunk, r); quiet = millis(); }
    else if (!client.connected()) break;
    else delay(5);
  }
  client.stop();
  return reply.status();
}

// What came of a check-in or a question. `why`: nullptr when the server answered as hoped, or why
// not. `next`: when it would like to hear again. `linked` and `share`: as it said.
struct Result {
  const char* why = nullptr;
  uint32_t next = 0;
  bool linked = false, share = false;
  char owner[17] = "";
  uint32_t ticket = 0;                         // the ticket that linked it
};

static Result report() {
  Result r;
  auto no = [&r](const char* why) { r.why = why; return r; };
  uint8_t priv[32], sig[64];
  if (!keys(priv)) return no("noKey");
  delay(1);
  Log l;
  uint32_t seq;
  {
    Guard lock;
    seq = ++logbook.seq;
    l = logbook;
    saver.changed();
  }
  char text[896];                                    // the server takes up to 1024
  size_t n = body(text, sizeof(text), seq, l);
  if (!n || n >= sizeof(text) - 1) return no("tooLong");
  if (!sign(priv, text, n, sig)) return no("noKey");
  char answer[160];
  int status = post(CHECKIN, text, n, sig, answer, sizeof(answer));
  if (!status) return no("noInternet");
  if (status == 409) {
    // The server has a later number from this stick than the stick remembers (the power went
    // before the logbook was saved): take up from where the server is.
    uint32_t their = answerSeq(answer);
    Guard lock;
    if (their > logbook.seq) { logbook.seq = their; saver.changed(); }
    return no("again");
  }
  if (status == 403) return no("otherKey");  // the server knows this stick under another key
  if (status != 200 || !answerOk(answer)) return no("refused");
  r.next = answerNext(answer);
  r.linked = answerHas(answer, "\"linked\":true");
  answerOwner(answer, r.owner);
  r.ticket = answerTicket(answer);
  r.share = !answerHas(answer, "\"share\":false");   // said only to a stick whose owner does not share
  return r;
}

// Am I linked, and may I report? Nothing else is said (fleet.h).
static Result question() {
  Result r;
  auto no = [&r](const char* why) { r.why = why; return r; };
  uint8_t priv[32], sig[64];
  if (!keys(priv)) return no("noKey");
  delay(1);
  char text[64], answer[160];
  state::lock();
  int n = snprintf(text, sizeof(text), "{\"v\":1,\"id\":\"%s\",\"ask\":\"linked\"}", state::me.id);
  state::unlock();
  if (n <= 0 || n >= (int)sizeof(text)) return no("tooLong");
  if (!sign(priv, text, n, sig)) return no("noKey");
  int status = post(LINKED, text, n, sig, answer, sizeof(answer));
  if (!status) return no("noInternet");
  if (status != 200 || !answerOk(answer)) return no("refused");
  r.next = answerNext(answer);
  r.linked = answerHas(answer, "\"linked\":true");
  answerOwner(answer, r.owner);
  r.ticket = answerTicket(answer);
  r.share = r.linked && answerHas(answer, "\"share\":true");
  return r;
}

static void remember(bool newShare, bool newLinked) {
  bool wasShare, wasLinked;
  {
    Guard lock;
    wasShare = share; wasLinked = isLinked;
    share = newShare; isLinked = newLinked;
  }
  if (wasShare == newShare && wasLinked == newLinked) return;
  stripio::Guard gate;
  if (wasShare != newShare) prefs.putBool("share", newShare);
  if (wasLinked != newLinked) prefs.putBool("linked", newLinked);
}

// The phones that may control the stick from afar go when its owner does.
static void heardOwner(const Result& r, bool was) {
  uint32_t before;
  Owner copy;
  {
    Guard lock;
    if (!owner.heard(was, r.linked, r.owner, before)) return;
    copy = owner;
  }
  if (before && r.ticket) before = r.ticket;        // the ticket of the new owner's link, not one given out since
  if (before) far::forgetBefore(before);            // first, so a power cut in between forgets twice, not never
  stripio::Guard gate;
  prefs.putString("owner", copy.name);
  if (copy.leaving) prefs.putBool("leaving", true); else if (prefs.isKey("leaving")) prefs.remove("leaving");
}

static uint32_t choice = 0;                          // counts the owner's own changes on the stick

static void worker(void*) {
  uint32_t session = checkSession, asked;
  bool reporting;
  {
    Guard lock;
    // A ticket is out: ask whether it was used. A check-in would say so too, but may come only so often.
    reporting = share && !asks.wanted();
    asked = choice;
  }
  Result r = reporting ? report() : question();
  uint32_t now = millis();
  const uint32_t spare = uxTaskGetStackHighWaterMark(nullptr);   // the least stack this task ever had left
  bool same, before;
  {
    Guard lock;
    before = isLinked;
    same = asked == choice;                          // switched by hand meanwhile: that goes before this answer
    if (!r.why && !reporting) r.share = shareAfter(share, before, r.linked, r.share);
  }
  if (!r.why && same) {
    heardOwner(r, before);
    remember(r.share, r.linked);
    if (r.linked) far::confirm(r.ticket);            // after the last owner's phones went
  }
  {
    Guard lock;
    // "again" is tried again in a minute, like any other miss, with the number put right
    checkin.finish(now, session, !r.why, r.next);
    // Linked before this ticket already and still not allowed: its owner may be changing that now.
    if (!r.why && ticketSettled(owner.ticket, r.ticket, r.linked, r.share, before)) {
      asks.done();
      if (!reporting && r.share) checkin.in(now, before ? 60000 : 0);   // just allowed: say hello now
    } else if (!r.why && asks.wanted()) {
      uint32_t ms = asks.notYet();
      // One that reports goes back to that when the asks grow rare: its check-ins hear of the ticket too.
      if (r.share && (!ms || ms > 300000)) { asks.done(); ms = 60000; }
      if (ms) checkin.in(now, ms);
    }
    tried = true;
    lastOk = !r.why;
    lastWhy = r.why ? r.why : "";
    lastAt = now;
    lastSpare = spare;
  }
  Serial.printf("fleet: %s %s%s, %u bytes of stack to spare\n", reporting ? "check-in" : "question", r.why ? "failed: " : "ok", r.why ? r.why : "", (unsigned)spare);
  vTaskDelete(nullptr);
}

void loop() {
  uint32_t now = millis();
  // what the stick is doing, looked at once a second
  static uint32_t sampled = 0;
  static bool first = true;
  if (first || now - sampled >= 1000) {
    first = false;
    sampled = now;
    state::lock();
    bool song = parade::active(now);
    bool desk = dmx::active();
    // as the strip decides it (lights.cpp): the desk's dimmer, or the scene unless this stick is switched off
    bool lit = desk ? dmx::brightness() > 0 : ((state::scene.on || state::me.own.awake) && !state::me.own.off);
    state::unlock();
    bool game = gameplay::active();
    desk = desk || stream::active();                 // frames from a computer count as a desk
    nowLit = lit || song || game || stream::active();
    nowKind = game ? GAME : song ? SONG : desk ? DESK : EFFECT;
    nowBusy = game || song || desk;
    nowShow = game || song;
  }
  static uint32_t polled = 0;
  if (now - polled < 250) return;
  polled = now;
  const Drive drive = lights::drive();               // four looks a second at what the strip is showing
  bool write;
  {
    Guard lock;
    if (counter.tick(now, nowLit, nowKind, logbook, drive)) saver.changed();
    write = saver.due(now, nowShow);
  }
  if (write) save(now);

  bool leave;
  {
    Guard lock;
    leave = owner.leaving && !checkin.running();
  }
  if (leave) {                                       // unlinked (a phone put aside for a new link is not among them)
    far::forgetBefore(UINT32_MAX);
    {
      Guard lock;
      owner.leaving = false;
      owner.name[0] = 0;
    }
    stripio::Guard gate;
    prefs.remove("leaving");
    prefs.remove("owner");
  }

  const bool router = net::mode() == net::ONLINE && !net::away();
  const uint32_t association = net::association();
  Guard lock;
  checkin.observe(now, router, association, share || isLinked || asks.wanted());
  if (!checkin.due(now)) return;
  // never in the way of a show or an update, and never with memory short
  if (nowBusy || fwupdate::busy() || ESP.getFreeHeap() < NEED_HEAP) { checkin.wait(now); return; }
  checkSession = checkin.session();
  checkin.started();
  // on the radio's core, away from the one that draws the strip
  if (xTaskCreatePinnedToCore(worker, "fleet", TASK_STACK, nullptr, 1, nullptr, 0) != pdPASS) {
    checkin.finish(now, checkSession, false, 0);
  }
}

// ---------- for the app ----------

void logJson(JsonObject o) {
  Log l;
  {
    Guard lock;
    l = logbook;
  }
  logFields(o, l);
}

void statusJson(JsonObject o) {
  uint32_t now = millis();
  Log l;
  {
    Guard lock;
    l = logbook;
    o["share"] = share;
    o["linked"] = isLinked;
    o["state"] = checkin.running() ? "checking" : "idle";
    if (tried) {
      JsonObject last = o["last"].to<JsonObject>();
      last["ok"] = lastOk;
      last["error"] = lastWhy;
      last["ago"] = (now - lastAt) / 1000;
      last["stack"] = lastSpare;
    } else {
      o["last"] = nullptr;
    }
    if (haveKey) {
      char key64[92];
      base64Encode(pubKey, sizeof(pubKey), key64);
      o["key"] = key64;
    } else {
      o["key"] = "";
    }
    o["seq"] = l.seq;
  }
  logFields(o["log"].to<JsonObject>(), l);
}

const char* command(JsonObjectConst in) {
  if (in["share"].is<bool>()) {
    // By hand, on the stick. Off means quiet altogether: it does not ask the account either, until
    // it is linked again.
    bool yes = in["share"];
    bool still;
    {
      Guard lock;
      ++choice;
      if (!yes) asks.done();
      still = yes && isLinked;
    }
    remember(yes, still);
    return "";
  }
  if (!strcmp(in["action"] | "", "checkin")) {
    const bool router = net::mode() == net::ONLINE && !net::away();
    Guard lock;
    if (!share) return "off";
    if (!router) return "offline";
    checkin.observe(millis(), router, net::association(), share);
    checkin.now(millis());
    return "";
  }
  return "badRequest";
}

void ask() {
  static uint32_t asked = 0;
  const bool router = net::mode() == net::ONLINE && !net::away();
  const uint32_t now = millis();
  Guard lock;
  if (!router || checkin.running() || (asked && now - asked < 3000)) return;
  asked = now | 1;
  if (!asks.wanted()) asks.begin();
  checkin.observe(now, router, net::association(), true);
  checkin.now(now);
}

bool linked() { Guard lock; return isLinked; }
bool sharing() { Guard lock; return share; }

bool ticket(char* out, size_t cap, uint32_t* number) {
  uint8_t priv[32], sig[64];
  if (!keys(priv)) return false;
  char id[16];
  state::lock();
  strlcpy(id, state::me.id, sizeof(id));
  unsigned slot = state::me.slot;
  state::unlock();
  uint32_t n;
  {
    Guard lock;
    n = ++logbook.seq;
    owner.ticket = n;
  }
  if (number) *number = n;
  {
    stripio::Guard gate;
    prefs.putUInt("ticket", n);
  }
  save(millis());                                    // at once: a number must never be given twice
  size_t len = ticketText(out, cap, id, n, slot, wallclock::unixNow(), pubKey);
  if (!sign(priv, out, len, sig) || !len || !ticketEnd(out, cap, len, sig)) return false;
  const bool router = net::mode() == net::ONLINE && !net::away();
  Guard lock;
  asks.begin();
  checkin.observe(millis(), router, net::association(), true);
  checkin.in(millis(), Asks::FIRST_MS);
  return true;
}

}  // namespace fleet
