#include "state.h"

#include "personal.h"

#include "liveplay.h"

#include <Preferences.h>
#include <WiFi.h>
#include <esp_wifi.h>

#include "dmx.h"
#include "effects.h"

namespace state {

model::Scene scene;
model::Stick me;
mesh::Mesh sticks;
Wifi wifi;
Wifi saved[MAX_SAVED];
int savedCount = 0;
bool shareWifi = false;
uint16_t supplyMa = model::SHORT_SUPPLY_MA;
bool testColors = false;
int orderMark = -1;
uint32_t syncStart = 0, syncUntil = 0;
level::Lines levelLines;
uint32_t levelUntil = 0;

static Preferences prefs;
static SemaphoreHandle_t mutex;
static uint32_t dirtyAt = 0;    // 0 = nothing to save

void lock() { xSemaphoreTakeRecursive(mutex, portMAX_DELAY); }
void unlock() { xSemaphoreGiveRecursive(mutex); }

static void copy(char* dst, size_t size, const String& src) { strlcpy(dst, src.c_str(), size); }

bool validEffect(const char* id) { return id && (fx::byId(id) != nullptr || liveshow::known(id) || personal::has(id)); }

bool validColor(const char* v) {
  if (!v) return false;
  if (!strcmp(v, "auto") || !strcmp(v, "white")) return true;
  if (v[0] == '#') {
    if (strlen(v) != 7) return false;
    for (int i = 1; i < 7; i++) if (!isxdigit((unsigned char)v[i])) return false;
    return true;
  }
  float rgb[3];
  return fx::paletteColor(v, rgb);
}

void begin() {
  mutex = xSemaphoreCreateRecursiveMutex();

  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(me.id, sizeof(me.id), "%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  strlcpy(me.fw, FW_VERSION, sizeof(me.fw));
  me.online = true;

  prefs.begin("sticks", false);
  copy(wifi.ssid, sizeof(wifi.ssid), prefs.getString("ssid", ""));
  copy(wifi.pass, sizeof(wifi.pass), prefs.getString("pass", ""));
#ifdef STICK_WIFI_SSID
  // a login built in at flash time (tools/wifi_default.py), used until the stick is given another
  // Once the Wi-Fi has been forgotten the built-in login is not used again, so the stick opens its setup network.
  if (!wifi.known() && !prefs.getBool("forgot", false)) { strlcpy(wifi.ssid, STICK_WIFI_SSID, sizeof(wifi.ssid)); strlcpy(wifi.pass, STICK_WIFI_PASS, sizeof(wifi.pass)); }
#endif

  JsonDocument nets;
  if (!deserializeJson(nets, prefs.getString("nets", "[]"))) {
    for (JsonArrayConst n : nets.as<JsonArrayConst>()) {
      if (savedCount >= MAX_SAVED || !(n[0] | "")[0]) continue;
      strlcpy(saved[savedCount].ssid, n[0] | "", sizeof(saved[0].ssid));
      strlcpy(saved[savedCount].pass, n[1] | "", sizeof(saved[0].pass));
      savedCount++;
    }
  }
  if (wifi.known() && !savedPass(wifi.ssid) && savedCount < MAX_SAVED) saved[savedCount++] = wifi;   // from before the list existed, or built in
  shareWifi = prefs.getBool("share", false);

  me.slot = prefs.getUChar("slot", 0);          // 0: a new stick, numbered when it meets the others
  copy(me.name, sizeof(me.name), prefs.getString("name", ""));
  if (!me.name[0]) me.nameFromSlot();
  me.leds = constrain(prefs.getUShort("leds", STICK_DEFAULT_LEDS), 1, model::MAX_LEDS);
  me.startsAtBottom = prefs.getBool("bottom", true);
  me.litMm = prefs.getUShort("litmm", 0);
  me.firstMm = prefs.getShort("firstmm", 0);
  if (me.litMm && (me.litMm < model::BODY_MIN_MM || me.litMm > model::BODY_MAX_MM)) me.litMm = 0;
  if (!me.litMm) me.firstMm = 0;
  me.deskMode = constrain(prefs.getUChar("dmxd", dmxp::OFF), dmxp::OFF, dmxp::DESK);
  me.dmxMode = constrain(prefs.getUChar("dmxm", dmxp::STANDARD), dmxp::STANDARD, dmxp::EXTENDED);
  me.dmxUniverse = constrain(prefs.getUShort("dmxu", 1), 1, dmxp::MAX_UNIVERSE);
  me.dmxAddress = constrain(prefs.getUShort("dmxa", 0), 0, dmxp::maxAddress((dmxp::Mode)me.dmxMode));
  String g = prefs.getString("group", model::DEFAULT_GROUP);
  if (model::validGroupId(g.c_str())) copy(me.group, sizeof(me.group), g);
  copy(me.groupName, sizeof(me.groupName), prefs.getString("gname", model::DEFAULT_GROUP_NAME));
  if (!me.groupName[0]) strlcpy(me.groupName, model::DEFAULT_GROUP_NAME, sizeof(me.groupName));
  me.groupNameRev = prefs.getUInt("gnrev", 0);
  String from = prefs.getString("from", "");
  if (model::validGroupId(from.c_str())) { copy(me.from, sizeof(me.from), from); copy(me.fromName, sizeof(me.fromName), prefs.getString("fname", "")); }
  supplyMa = model::supplyFor(me.leds);         // follows the length of the strip (src/model.h)

  scene.rev = prefs.getUInt("rev", 1);
  scene.on = prefs.getBool("on", true);
  String e = prefs.getString("fx", "rainbow"), c = prefs.getString("color", "auto");
  if (validEffect(e.c_str())) copy(scene.effect, sizeof(scene.effect), e);
  if (validColor(c.c_str())) copy(scene.color, sizeof(scene.color), c);
  scene.brightness = constrain(prefs.getFloat("bri", 0.85f), 0.05f, 1.0f);
  scene.speed = constrain(prefs.getFloat("speed", 1.0f), 0.0f, 2.5f);
  scene.sync = prefs.getBool("sync", true);
  scene.audio = prefs.getBool("audio", false);

  e = prefs.getString("ofx", ""); c = prefs.getString("ocolor", "");
  if (validEffect(e.c_str())) copy(me.own.effect, sizeof(me.own.effect), e);
  if (validColor(c.c_str())) copy(me.own.color, sizeof(me.own.color), c);
  me.own.brightness = prefs.getFloat("obri", -1);
  me.own.speed = prefs.getFloat("ospeed", -1);

  // the sticks it met before, and the order they stand in
  JsonDocument memory;
  if (!deserializeJson(memory, prefs.getString("mesh", "{}"))) sticks.recall(memory.as<JsonObjectConst>());
}

void touch() { dirtyAt = millis() | 1; }

void saveNow() {
  lock();
  prefs.putString("ssid", wifi.ssid);
  prefs.putString("pass", wifi.pass);
  {
    JsonDocument nets;
    JsonArray list = nets.to<JsonArray>();
    for (int i = 0; i < savedCount; i++) { JsonArray n = list.add<JsonArray>(); n.add(saved[i].ssid); n.add(saved[i].pass); }
    String text;
    serializeJson(nets, text);
    prefs.putString("nets", text);
  }
  prefs.putUChar("slot", me.slot);
  prefs.putString("name", me.name);
  prefs.putUShort("leds", me.leds);
  prefs.putBool("bottom", me.startsAtBottom);
  prefs.putUShort("litmm", me.litMm);
  prefs.putShort("firstmm", me.firstMm);
  prefs.putUChar("dmxd", me.deskMode);
  prefs.putUChar("dmxm", me.dmxMode);
  prefs.putUShort("dmxu", me.dmxUniverse);
  prefs.putUShort("dmxa", me.dmxAddress);
  prefs.putString("group", me.group);
  prefs.putString("gname", me.groupName);
  prefs.putUInt("gnrev", me.groupNameRev);
  prefs.putString("from", me.from);
  prefs.putString("fname", me.fromName);
  prefs.putUShort("supply", supplyMa);
  prefs.putUInt("rev", scene.rev);
  prefs.putBool("on", scene.on);
  prefs.putString("fx", scene.effect);
  prefs.putString("color", scene.color);
  prefs.putFloat("bri", scene.brightness);
  prefs.putFloat("speed", scene.speed);
  prefs.putBool("sync", scene.sync);
  prefs.putBool("audio", scene.audio);
  prefs.putString("ofx", me.own.effect);
  prefs.putString("ocolor", me.own.color);
  prefs.putFloat("obri", me.own.brightness);
  prefs.putFloat("ospeed", me.own.speed);
  JsonDocument memory;
  sticks.remember(memory.to<JsonObject>());
  String text;
  serializeJson(memory, text);
  prefs.putString("mesh", text);
  dirtyAt = 0;
  unlock();
}

// Flash wears out, so a slider being dragged is written once, two seconds after it stops.
void loop() {
  if (dirtyAt && millis() - dirtyAt > 2000) saveNow();
  if (shareWifi && millis() > 5 * 60000UL) { shareWifi = false; prefs.putBool("share", false); }
}

const char* savedPass(const char* ssid) {
  for (int i = 0; i < savedCount; i++) if (!strcmp(saved[i].ssid, ssid)) return saved[i].pass;
  return nullptr;
}

static void dropSaved(const char* ssid) {
  for (int i = 0; i < savedCount; i++) {
    if (strcmp(saved[i].ssid, ssid)) continue;
    for (int j = i; j < savedCount - 1; j++) saved[j] = saved[j + 1];
    savedCount--;
    return;
  }
}

void rememberWifi(const char* ssid, const char* pass, bool use) {
  if (!ssid || !ssid[0]) return;
  lock();
  Wifi w;
  strlcpy(w.ssid, ssid, sizeof(w.ssid));
  strlcpy(w.pass, pass ? pass : "", sizeof(w.pass));
  dropSaved(w.ssid);
  if (savedCount == MAX_SAVED) savedCount--;          // the list is full: the oldest goes
  for (int j = savedCount; j > 0; j--) saved[j] = saved[j - 1];
  saved[0] = w;
  savedCount++;
  if (use || !strcmp(wifi.ssid, w.ssid)) wifi = w;
  saveNow();
  unlock();
}

bool forgetSaved(const char* ssid) {
  lock();
  bool inUse = !strcmp(wifi.ssid, ssid ? ssid : "");
  dropSaved(ssid ? ssid : "");
  if (inUse) { wifi.ssid[0] = 0; wifi.pass[0] = 0; }
  prefs.putBool("forgot", true);                      // a login built in at flash time is not brought back
  saveNow();
  unlock();
  return inUse;
}

void forgetWifi() {
  lock();
  char ssid[33];
  strlcpy(ssid, wifi.ssid, sizeof(ssid));
  forgetSaved(ssid);
  unlock();
}

const Wifi* setNet() {
  for (int i = 0; i < savedCount; i++) if (isSetNet(saved[i].ssid)) return &saved[i];
  return nullptr;
}

void rememberSetNet(const char* ssid, const char* pass) {
  lock();
  for (int i = savedCount - 1; i >= 0; i--) if (isSetNet(saved[i].ssid) && strcmp(saved[i].ssid, ssid)) dropSaved(saved[i].ssid);
  rememberWifi(ssid, pass, false);
  unlock();
}

uint32_t setNetRev() { return prefs.getUInt("setrev", 0); }
bool awayOff() { return prefs.getBool("awayoff", false); }
void setNetVersion(uint32_t rev, bool off) {
  if (rev != setNetRev()) prefs.putUInt("setrev", rev);
  if (off != awayOff()) prefs.putBool("awayoff", off);
}
uint8_t homeChannel() { return prefs.getUChar("homech", 0); }
void rememberHomeChannel(uint8_t ch) { if (ch && ch != homeChannel()) prefs.putUChar("homech", ch); }

void shareWifiFor5Min() { shareWifi = true; prefs.putBool("share", true); }

// While a desk decides what this stick shows (src/dmx.cpp), its channels come first.
const char* effectId() {
  if (dmx::active()) return dmx::effectId();   // an effect id, or "solid" (src/lights.cpp)
  return me.own.effect[0] ? me.own.effect : scene.effect;
}
const char* colorId() {
  if (dmx::active() && dmx::colorId()) return dmx::colorId();
  return me.own.color[0] ? me.own.color : scene.color;
}
float brightness() {
  if (dmx::active()) return dmx::brightness();
  return me.own.brightness >= 0 ? me.own.brightness : scene.brightness;
}
float speed() {
  if (dmx::active()) return dmx::speed();
  return me.own.speed >= 0 ? me.own.speed : scene.speed;
}
bool lit() { return dmx::active() ? dmx::brightness() > 0 : (scene.on || me.own.awake); }

void sceneJson(JsonObject o) {
  o["rev"] = scene.rev;
  o["on"] = scene.on;
  o["effect"] = scene.effect;
  o["color"] = scene.color;
  o["brightness"] = scene.brightness;
  o["speed"] = scene.speed;
  o["sync"] = scene.sync;
  o["audio"] = scene.audio;
  o["audioSource"] = sticks.leaderId();
}

void stickJson(JsonObject o, const model::Stick& s) {
  bool self = &s == &me;
  uint32_t now = millis();
  o["id"] = s.id;
  o["slot"] = s.slot;
  o["name"] = s.name;
  o["online"] = self || s.online;
  // a stick remembered from before but not heard since this one started: at least that long ago
  o["seenAgo"] = self || s.online ? 0 : (s.everHeard ? (now - s.heardAt) / 1000 : now / 1000);
  o["rssi"] = s.rssi;
  o["ip"] = IPAddress(self ? (uint32_t)WiFi.localIP() : s.ip).toString();
  o["fw"] = s.fw;
  o["leds"] = s.leds;
  o["direction"] = s.startsAtBottom ? "up" : "down";
  const model::Body body = s.body();
  JsonObject lights = o["lights"].to<JsonObject>();
  lights["first"] = body.firstMm;
  lights["length"] = body.litMm;
  lights["set"] = body.set;
  o["uptime"] = s.uptime;
  o["restarts"] = 0;
  o["stream"] = s.streaming && (self || s.online);
  JsonObject d = o["dmx"].to<JsonObject>();
  static const char* const DESK[] = {"off", "auto", "desk"};
  static const char* const STATE[] = {"idle", "waiting", "live", "holding"};
  d["desk"] = DESK[s.deskMode > 2 ? 0 : s.deskMode];
  d["mode"] = s.dmxMode == dmxp::EXTENDED ? "extended" : "standard";
  d["universe"] = s.dmxUniverse;
  d["address"] = s.dmxStart();
  d["auto"] = s.dmxAddress == 0;
  d["state"] = s.deskMode == dmxp::OFF ? "off" : (self || s.online) ? STATE[s.deskState > 3 ? 0 : s.deskState] : "idle";
  // the desk decides what it shows: always in Desk mode, while a desk sends in Auto
  d["on"] = (self || s.online) && (s.deskMode == dmxp::DESK || (s.deskMode == dmxp::AUTO && s.deskState == 2));
  o["group"] = s.group;
  if (s.from[0]) { JsonObject f = o["from"].to<JsonObject>(); f["id"] = s.from; f["name"] = s.fromName; }
  else o["from"] = nullptr;
  JsonObject own = o["own"].to<JsonObject>();
  if (s.own.effect[0]) own["effect"] = s.own.effect;
  if (s.own.color[0]) own["color"] = s.own.color;
  if (s.own.brightness >= 0) own["brightness"] = s.own.brightness;
  if (s.own.speed >= 0) own["speed"] = s.own.speed;
  if (s.own.off) own["on"] = false;
  else if (s.own.awake) own["on"] = true;
}

// Every stick on the network: this stick's group first, in the order of its line, then the others.
void rosterJson(JsonArray list) {
  model::Stick* all[model::MAX_STICKS];
  int n = sticks.all(all, model::MAX_STICKS);
  for (int i = 0; i < n; i++) stickJson(list.add<JsonObject>(), *all[i]);
}

int rosterIds(char (*ids)[13], int max) {
  model::Stick* all[model::MAX_STICKS];
  int n = sticks.all(all, model::MAX_STICKS);
  if (n > max) n = max;
  for (int i = 0; i < n; i++) strlcpy(ids[i], all[i]->id, 13);
  return n;
}

bool stickJsonOf(const char* id, JsonObject o) {
  const model::Stick* s = sticks.find(id);
  if (!s) return false;
  stickJson(o, *s);
  return true;
}

// Sticks heard while the network already has model::MAX_STICKS: they are left out (AIL-232).
void fullJson(JsonArray list) {
  const mesh::Mesh::Left* l;
  int n = sticks.full(&l);
  for (int i = 0; i < n; i++) {
    JsonObject o = list.add<JsonObject>();
    o["id"] = l[i].id; o["name"] = l[i].name; o["slot"] = l[i].slot;
  }
}

void groupJson(JsonObject o) {
  o["id"] = me.group;
  o["name"] = me.groupName;
  o["leader"] = sticks.leaderId();
}

// Every group heard of, this stick's first. A group's name is the newest any of its sticks gave.
void groupsJson(JsonArray list) {
  model::Stick* all[model::MAX_STICKS];
  int n = sticks.all(all, model::MAX_STICKS);
  for (int i = 0; i < n; i++) {
    const model::Stick& s = *all[i];
    bool self = &s == &me;
    JsonObject g;
    for (JsonObject seen : list) if (!strcmp(seen["id"] | "", s.group)) g = seen;
    if (g.isNull()) {
      g = list.add<JsonObject>();
      g["id"] = s.group; g["name"] = s.groupName; g["rev"] = s.groupNameRev; g["sticks"] = 0; g["online"] = 0;
    } else if (s.groupNameRev > (g["rev"] | 0u)) {
      g["name"] = s.groupName; g["rev"] = s.groupNameRev;
    }
    g["sticks"] = (g["sticks"] | 0) + 1;
    if (self || s.online) g["online"] = (g["online"] | 0) + 1;
  }
  for (JsonObject g : list) g.remove("rev");
}

const model::Stick* groupMember(const char* group, uint32_t* nameRev, const char** name) {
  const model::Stick* found = nullptr;
  uint32_t best = 0;
  auto look = [&](const model::Stick& s) {
    if (strcmp(s.group, group)) return;
    if (!found || s.groupNameRev > best) { found = &s; best = s.groupNameRev; }
  };
  look(me);
  for (int i = 0; i < sticks.peerCount(); i++) look(sticks.peer(i));
  if (found) { if (nameRev) *nameRev = found->groupNameRev; if (name) *name = found->groupName; }
  return found;
}

}  // namespace state
