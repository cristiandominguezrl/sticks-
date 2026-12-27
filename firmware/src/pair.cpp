#include "pair.h"

#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

#include "net.h"
#include "state.h"

namespace pair {

static const uint8_t EVERYONE[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
static const int HOME_CHANNEL = 6;               // where the setup network lives (net.cpp starts it there)
static const uint32_t TRIP_EVERY_MS = 700;       // a new stick steps out to call this often
static const uint32_t TRIP_MS = 140;             // and stays this long to hear an answer
static const uint32_t PENDING_FOR_MS = 45000;    // a new stick is listed this long after its last call (a full round of channels takes about 11 s)
static const uint32_t ADD_FOR_MS = 60000;        // after "Add", the login is offered for a minute

struct Pending { char id[13]; uint32_t heardAt; uint32_t addUntil; };
static Pending pending[12];
static bool changed = false, addAll = false;
static uint32_t addAllUntil = 0;
static bool started = false;

// Messages arrive on the Wi-Fi task; they are handed to the main loop through a small queue.
struct Heard { char text[200]; };
static QueueHandle_t inbox;

static void onReceive(const uint8_t*, const uint8_t* data, int len) {
  Heard h;
  if (len <= 0 || len >= (int)sizeof(h.text)) return;
  memcpy(h.text, data, len);
  h.text[len] = 0;
  xQueueSend(inbox, &h, 0);
}

static void say(const JsonDocument& doc) {
  char text[200];
  size_t len = serializeJson(doc, text, sizeof(text));
  if (len && len < sizeof(text)) esp_now_send(EVERYONE, (const uint8_t*)text, len);
}

void begin() {
  if (!inbox) inbox = xQueueCreate(8, sizeof(Heard));
  if (started) { esp_now_deinit(); started = false; }
  if (esp_now_init() != ESP_OK) return;
  esp_now_register_recv_cb(onReceive);
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, EVERYONE, 6);
  peer.channel = 0;                                // whatever channel the radio is on
  peer.ifidx = net::mode() == net::SETUP || net::mode() == net::HOSTING ? WIFI_IF_AP : WIFI_IF_STA;
  esp_now_add_peer(&peer);
  started = true;
}

static Pending* find(const char* id, bool make) {
  Pending* empty = nullptr;
  for (auto& p : pending) {
    if (!strcmp(p.id, id)) return &p;
    if (!p.id[0] && !empty) empty = &p;
  }
  if (!make || !empty) return nullptr;
  *empty = Pending();
  strlcpy(empty->id, id, sizeof(empty->id));
  return empty;
}

void add(JsonVariantConst ids) {
  uint32_t until = millis() + ADD_FOR_MS;
  if (ids.is<const char*>() && !strcmp(ids.as<const char*>(), "all")) {
    addAll = true; addAllUntil = until;
    for (auto& p : pending) if (p.id[0]) p.addUntil = until;
  } else {
    for (JsonVariantConst v : ids.as<JsonArrayConst>()) if (Pending* p = find(v | "", true)) p->addUntil = until;
  }
  changed = true;       // they leave the "new sticks" list at once; they come back as sticks when they join
}

void pendingJson(JsonArray list) {
  uint32_t now = millis();
  for (auto& p : pending) {
    if (!p.id[0] || now - p.heardAt > PENDING_FOR_MS || (int32_t)(p.addUntil - now) > 0) continue;
    JsonObject o = list.add<JsonObject>();
    o["id"] = p.id;
    o["rssi"] = 0;      // not known: this radio message carries no signal reading
  }
}

bool takeChanged() { bool v = changed; changed = false; return v; }

// --- a stick on the Wi-Fi: listen for new ones, and answer the ones the owner added ---

static void online(uint32_t now) {
  Heard h;
  while (xQueueReceive(inbox, &h, 0) == pdTRUE) {
    JsonDocument m;
    if (deserializeJson(m, h.text) || strcmp(m["t"] | "", "new")) continue;
    const char* id = m["id"] | "";
    if (strlen(id) != 12) continue;
    state::lock();
    bool known = state::sticks.find(id) != nullptr && state::sticks.find(id)->online;
    bool met = state::sticks.find(id) != nullptr;
    state::unlock();
    if (known) continue;
    Pending* p = find(id, true);
    if (!p) continue;
    // the owner has just moved the sticks to this network: the ones met before get the login unasked
    if (met && state::shareWifi) p->addUntil = now + ADD_FOR_MS;
    bool fresh = !p->heardAt || now - p->heardAt > PENDING_FOR_MS;
    p->heardAt = now | 1;
    if (addAll && (int32_t)(addAllUntil - now) > 0) p->addUntil = addAllUntil;
    if (fresh) changed = true;
    if ((int32_t)(p->addUntil - now) > 0) {
      JsonDocument out;
      out["t"] = "join";
      out["to"] = id;
      // The network the set is on. With no router that is the set's own network, which this stick
      // may be hosting. On a router, the set's own network goes along too, so the new stick can
      // also be used where there is no router.
      state::lock();
      const state::Wifi* own = state::setNet();
      if (net::mode() == net::HOSTING && own) {
        out["ssid"] = own->ssid;
        out["pass"] = own->pass;
      } else {
        out["ssid"] = state::wifi.ssid;
        out["pass"] = state::wifi.pass;
        if (own && strcmp(own->ssid, state::wifi.ssid)) { out["set"] = own->ssid; out["key"] = own->pass; }
      }
      state::unlock();
      if (measureJson(out) >= 199) { out.remove("set"); out.remove("key"); }   // too long for one message
      say(out);
    }
  }
  if (addAll && (int32_t)(addAllUntil - now) <= 0) addAll = false;
  for (auto& p : pending) {
    if (p.id[0] && now - p.heardAt > PENDING_FOR_MS && (int32_t)(p.addUntil - now) <= 0) { p.id[0] = 0; changed = true; }
  }
}

// --- a new stick: call out on every channel in turn until someone answers ---
//
// The sticks on the Wi-Fi only hear a call on the router's channel, which a new stick does not
// know. Its setup network stays on one channel so a phone can find and join it; between times the
// radio steps out to another channel for a moment, calls, listens for an answer and comes back.
// It does not step out while a phone is connected.

static void waiting(uint32_t now) {
  static uint32_t nextTrip = 0, backAt = 0;
  static int channel = 0;
  static bool away = false;

  Heard h;
  while (xQueueReceive(inbox, &h, 0) == pdTRUE) {
    JsonDocument m;
    if (deserializeJson(m, h.text) || strcmp(m["t"] | "", "join") || strcmp(m["to"] | "", state::me.id)) continue;
    const char* ssid = m["ssid"] | "";
    if (!ssid[0]) continue;
    const char* set = m["set"] | "";
    if (state::isSetNet(set)) state::rememberSetNet(set, m["key"] | "");
    state::rememberWifi(ssid, m["pass"] | "", true);
    Serial.printf("given the login for \"%s\"\n", ssid);
    net::restartSoon(300);
    return;
  }

  if (away) {
    if ((int32_t)(now - backAt) < 0) return;
    esp_wifi_set_channel(HOME_CHANNEL, WIFI_SECOND_CHAN_NONE);
    away = false;
    nextTrip = now + TRIP_EVERY_MS;
    return;
  }
  if ((int32_t)(now - nextTrip) < 0 || WiFi.softAPgetStationNum() > 0 || net::scanning()) return;
  channel = channel % 13 + 1;
  esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
  JsonDocument out;
  out["t"] = "new";
  out["id"] = state::me.id;
  say(out);
  away = true;
  backAt = now + TRIP_MS;
}

void loop() {
  if (!started) return;
  uint32_t now = millis();
  if (net::mode() == net::SETUP) waiting(now);
  else if (net::online()) online(now);
}

}  // namespace pair
