#include "fwupdate.h"

#include <Preferences.h>
#include <Update.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <lwip/dns.h>

#include "fwcheck.h"
#include "fwkey.h"
#include "fwselftest.h"
#include "fwsig.h"
#include "lights.h"
#include "stripio.h"
#include "net.h"

// The bootloader in this Arduino core cannot undo an update by itself (no APP_ROLLBACK), so the
// trial count below does it. Should a later core turn that on, this keeps Arduino from marking a
// new build good at once: loop() marks it good after a minute.
extern "C" bool verifyRollbackLater() { return true; }

namespace fwupdate {

// Plain HTTP on purpose: this Arduino core is built without TLS (no mbedtls SSL), and what makes a
// download safe is the signature, which is checked before the stick switches to it. Only newer
// versions are taken, so an old signed build cannot be pushed back onto a stick either.
static const char* FEED = "http://sticks.party/firmware/";
static const uint32_t TRIAL_MS = 60000;                     // up this long: the new build is good
static const uint8_t TRIAL_STARTS = 3;                      // starts that may fail before going back
static const uint32_t UNSIGNED_WINDOW_MS = 120000;
// The channel a stick follows until told otherwise. A bench stick is built with
// -DSTICK_UPDATE_CHANNEL=\"beta\" to try test releases that no other stick is offered.
#ifndef STICK_UPDATE_CHANNEL
#define STICK_UPDATE_CHANNEL "stable"
#endif

enum State { IDLE, CHECKING, DOWNLOADING, INSTALLING, DONE, FAILED };
static const char* STATE_NAMES[] = {"idle", "checking", "downloading", "installing", "done", "failed"};

struct Latest {
  bool have = false;
  char version[16] = "", date[12] = "", bin[128] = "", sha256[65] = "", sig[128] = "";
  uint32_t size = 0;
  String notes[4];
  int noteCount = 0;
};

static Preferences prefs;
static Latest latest;
static volatile State state = IDLE;
static volatile int pct = 0;
static const char* error = "";
// Protect the published feed, scheduler and job admission across the HTTP
// server, main loop and downloader. Never hold this across socket I/O.
static StaticSemaphore_t guardStorage;
static SemaphoreHandle_t guard;
struct Guard {
  Guard() { xSemaphoreTake(guard, portMAX_DELAY); }
  ~Guard() { xSemaphoreGive(guard); }
};
static CheckSchedule schedule;
static char channel[8] = STICK_UPDATE_CHANNEL;
static char rolledBack[16] = "";
static bool onTrial = false;
static bool sigCheckWorks = false;

// ---------- versions ----------

int compare(const char* a, const char* b) {
  for (int i = 0; i < 3; i++) {
    long x = strtol(a, (char**)&a, 10), y = strtol(b, (char**)&b, 10);
    if (x != y) return x < y ? -1 : 1;
    if (*a == '.') a++;
    if (*b == '.') b++;
  }
  return 0;
}

// ---------- signatures ----------

void Signature::start() {
  mbedtls_sha256_init(&ctx_);
  mbedtls_sha256_starts_ret(&ctx_, 0);
}

void Signature::add(const uint8_t* data, size_t n) { mbedtls_sha256_update_ret(&ctx_, data, n); }

bool Signature::check(const char* sig, const char* sha256Hex) {
  uint8_t hash[32];
  mbedtls_sha256_finish_ret(&ctx_, hash);
  mbedtls_sha256_free(&ctx_);
  why_ = "badSignature";
  if (!sig || !sig[0]) return false;
  if (sha256Hex && sha256Hex[0]) {
    char hex[65];
    for (int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02x", hash[i]);
    if (strcasecmp(hex, sha256Hex)) { why_ = "badHash"; return false; }   // not the file the feed names
  }
  // mbedtls can't do this here (see fwsig.h)
  if (!fwsig::verify(FW_PUBLIC_KEY_RAW, hash, sig)) return false;
  why_ = "";
  return true;
}

bool unsignedAllowed() {
#ifdef STICK_RELEASE_BUILD
  return esp_reset_reason() == ESP_RST_POWERON && millis() < UNSIGNED_WINDOW_MS;
#else
  return true;
#endif
}

// ---------- trial of a new build ----------

static void installed(const char* to) {
  prefs.putString("to", to ? to : "");
  prefs.putUChar("trial", 1);   // the first start of the new build makes it 1 of TRIAL_STARTS
  prefs.putUChar("starts", 0);
  prefs.putString("from", FW_VERSION);
  const esp_partition_t* running = esp_ota_get_running_partition();
  prefs.putUInt("fromSlot", running ? running->address : 0);   // where the build that installed it lives
  prefs.putString("slotFor", to ? to : "");                     // ...for this update only
  prefs.remove("back");
}

// The trial is over, however it ended: what it knew about the slots goes with it, so a later update
// installed by a build that does not save them is never judged by them.
static void endTrial() {
  prefs.putUChar("trial", 0);
  prefs.remove("fromSlot");
  prefs.remove("slotFor");
}

void begin() {
  guard = xSemaphoreCreateMutexStatic(&guardStorage);
  sigCheckWorks = fwselftest::run();
  Serial.printf("fwupdate: signature check %s\n", sigCheckWorks ? "works" : "FAILED its self-test");
  prefs.begin("fwupdate", false);
  strlcpy(channel, prefs.getString("channel", STICK_UPDATE_CHANNEL).c_str(), sizeof(channel));
  // A test build keeps its channel after it updates itself to a published build (which starts on
  // stable): the channel it was built for is saved the first time it starts.
  if (strcmp(STICK_UPDATE_CHANNEL, "stable") != 0 && !prefs.isKey("channel")) prefs.putString("channel", channel);
  strlcpy(rolledBack, prefs.getString("back", "").c_str(), sizeof(rolledBack));
  if (!prefs.getUChar("trial", 0)) return;
  String from = prefs.getString("from", "");
  const esp_partition_t* running = esp_ota_get_running_partition();
  const esp_partition_t* chosen = esp_ota_get_boot_partition();
  if (running && chosen && running != chosen) {
    // The new build is the one chosen to start, yet the old one is running: the new build never
    // started (the bootloader went back to the other slot). The update did not take.
    endTrial();
    strlcpy(rolledBack, prefs.getString("to", "?").c_str(), sizeof(rolledBack));
    prefs.putString("back", rolledBack);
    Serial.printf("fwupdate: %s never started, back on %s\n", rolledBack, FW_VERSION);
    return;
  }
  bool slotKnown = prefs.isKey("fromSlot") && prefs.getString("slotFor", "") == prefs.getString("to", "");
  if (running && slotKnown && running->address == prefs.getUInt("fromSlot", 0)) {
    // Running from the slot the update was installed from, and chosen to: a build was put on over
    // USB while the new one was on trial. Nothing went back; the trial is over.
    endTrial();
    Serial.printf("fwupdate: %s was put on over USB during the trial of %s, nothing went back\n", FW_VERSION, prefs.getString("to", "?").c_str());
    return;
  }
  // Otherwise this is the new build (a reinstall of the same version included), on trial.
  uint8_t starts = prefs.getUChar("starts", 0) + 1;
  if (starts > TRIAL_STARTS) {
    const esp_partition_t* old = esp_ota_get_next_update_partition(nullptr);   // two slots: the other one
    endTrial();
    prefs.putString("back", FW_VERSION);
    if (old && esp_ota_set_boot_partition(old) == ESP_OK) {
      Serial.printf("fwupdate: %s did not stay up, going back to %s\n", FW_VERSION, from.c_str());
      delay(100);
      ESP.restart();
    }
    return;
  }
  prefs.putUChar("starts", starts);
  onTrial = true;
}

bool busy() { return state == DOWNLOADING || state == INSTALLING; }

// ---------- the feed ----------

// One GET. Returns true with the headers read; *length is the body's size, -1 when not given.
static bool httpOpen(HTTPClient& http, WiFiClient& client, const char* url, int timeoutMs, int* length, bool* missing) {
  http.setTimeout(timeoutMs);
  http.useHTTP10(true);         // no chunked answers: the body is read straight from the socket
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  *missing = false;
  // Look the name up first, as IPv4. Without it the first connection on a stick was refused every
  // time (found on the bench stick: most likely the lookup handed back an IPv6 address).
  String host = url;
  int at = host.indexOf("://");
  if (at >= 0) host = host.substring(at + 3);
  int end = host.indexOf('/');
  if (end >= 0) host = host.substring(0, end);
  IPAddress ip;
  net::keepIPv4NameServers();   // a router's IPv6 name server is no use to the stick (net.cpp)
  if (!WiFi.hostByName(host.c_str(), ip) || ip == IPAddress(0, 0, 0, 0)) {
    // Should no longer happen (net.cpp keeps an IPv4 name server first); kept as a last resort:
    // ask the router, with a public one behind it, and try once more.
    Serial.printf("fwupdate: no address for %s (name server %s), asking the router\n", host.c_str(), WiFi.dnsIP(0).toString().c_str());
    IPAddress gw = WiFi.gatewayIP();
    ip_addr_t a, b;
    IP_ADDR4(&a, gw[0], gw[1], gw[2], gw[3]);
    IP_ADDR4(&b, 1, 1, 1, 1);
    dns_setserver(0, &a);
    dns_setserver(1, &b);
    if (!WiFi.hostByName(host.c_str(), ip) || ip == IPAddress(0, 0, 0, 0)) { Serial.printf("fwupdate: still no address for %s\n", host.c_str()); return false; }
  }
  if (!http.begin(client, url)) return false;
  int code = http.GET();
  if (code != 200) {
    Serial.printf("fwupdate: GET %s -> %d\n", url, code);
    *missing = code == 404;
    http.end();
    return false;
  }
  *length = http.getSize();
  return true;
}

static const char* fetchFeed(Latest& l) {
  String url = String(FEED) + channel + ".json";
  WiFiClient client;
  HTTPClient http;
  int length = 0;
  bool missing = false;
  if (!httpOpen(http, client, url.c_str(), 10000, &length, &missing)) return missing ? "noFeed" : "noInternet";
  static char body[4096];
  int got = 0;
  WiFiClient* in = http.getStreamPtr();
  uint32_t quiet = millis();
  while (got < (int)sizeof(body) - 1 && (length < 0 || got < length) && millis() - quiet < 10000) {
    int n = in->available() ? in->read((uint8_t*)body + got, sizeof(body) - 1 - got) : 0;
    if (n > 0) { got += n; quiet = millis(); }
    else if (!in->connected()) break;
    else delay(5);
  }
  http.end();
  JsonDocument doc;
  DeserializationError bad = deserializeJson(doc, body, got);
  if (bad || !doc["version"].is<const char*>() || !doc["bin"].is<const char*>() || !doc["sig"].is<const char*>()) {
    return "badFeed";
  }
  l.have = true;
  strlcpy(l.version, doc["version"] | "", sizeof(l.version));
  strlcpy(l.date, doc["date"] | "", sizeof(l.date));
  strlcpy(l.bin, doc["bin"] | "", sizeof(l.bin));
  strlcpy(l.sha256, doc["sha256"] | "", sizeof(l.sha256));
  strlcpy(l.sig, doc["sig"] | "", sizeof(l.sig));
  l.size = doc["size"] | 0;
  for (JsonVariantConst v : doc["notes"].as<JsonArrayConst>()) {
    if (l.noteCount >= 4) break;
    if (v.is<const char*>()) l.notes[l.noteCount++] = v.as<const char*>();
  }
  return nullptr;
}

static bool available() { return latest.have && compare(latest.version, FW_VERSION) > 0; }   // never offers an older build

// ---------- download and install ----------

// Hold the gate only while accessing flash. No socket I/O or signature checks
// under this lock. The renderer keeps its previous complete frame during erases.
bool beginImage(size_t bytes) {
  stripio::Guard gate;
  if (!Update.begin(bytes)) return false;
  lights::updateStarted();
  return true;
}

bool writeImage(uint8_t* data, size_t bytes) {
  stripio::Guard gate;
  return Update.write(data, bytes) == bytes;
}

bool finishImage(const char* to) {
  stripio::Guard gate;
  if (!Update.end(true)) return false;
  installed(to);
  lights::updateComplete();
  return true;
}

void cancelImage() {
  stripio::Guard gate;
  Update.abort();
  lights::updateCancelled();
}

static void fail(const char* why) {
  error = why;
  state = FAILED;
  lights::failed();
}

static void install() {
  WiFiClient client;
  HTTPClient http;
  int length = 0;
  bool missing = false;
  String url = latest.bin;
  if (url.startsWith("https://")) url = "http://" + url.substring(8);   // see FEED
  if (!httpOpen(http, client, url.c_str(), 15000, &length, &missing)) { fail(missing ? "downloadFailed" : "noInternet"); return; }
  int total = length;
  if (total <= 0 || (latest.size && (uint32_t)total != latest.size)) { http.end(); fail("downloadFailed"); return; }
  if (!beginImage(total)) { http.end(); fail("noRoom"); return; }
  Signature sig;
  sig.start();
  static uint8_t chunk[2048];
  WiFiClient* in = http.getStreamPtr();
  int got = 0;
  uint32_t quiet = millis();
  while (got < total) {
    size_t ready = in->available();
    if (!ready) {
      if (!in->connected() || millis() - quiet > 15000) break;
      delay(5);
      continue;
    }
    int n = in->read(chunk, min(ready, min(sizeof(chunk), (size_t)(total - got))));
    if (n <= 0) break;
    quiet = millis();
    sig.add(chunk, n);
    if (!writeImage(chunk, n)) break;
    got += n;
    pct = got * 100 / total;
    lights::setProgress((float)got / total);
  }
  http.end();
  if (got != total) { cancelImage(); fail("downloadFailed"); return; }
  state = INSTALLING;
  if (!sig.check(latest.sig, latest.sha256)) { cancelImage(); fail(sig.why()); return; }
  if (!finishImage(latest.version)) { cancelImage(); fail("updateFailed"); return; }
  state = DONE;
  net::restartSoon(1500);
}

enum Job { NONE, CHECK, INSTALL };
static volatile Job job = NONE;

static uint32_t checkSession;

static void worker(void*) {
  Job j = job;
  if (j == CHECK || (j == INSTALL && !latest.have)) {
    Latest result;
    const char* why = fetchFeed(result);
    {
      Guard lock;
      schedule.finish(millis(), checkSession, !why);
      if (!why) latest = result;
      error = why ? why : "";
      state = why && j == INSTALL ? FAILED : IDLE;
    }
    if (why && j == INSTALL) lights::failed();
  }
  if (j == INSTALL && state != FAILED) {
    if (!available()) error = "noUpdate", state = IDLE;
    else { state = DOWNLOADING; pct = 0; install(); }
  }
  {
    Guard lock;
    job = NONE;
  }
  vTaskDelete(nullptr);
}

// Called with the guard held. A timer and a tap can arrive on different cores.
// Never let either change the other worker's job or channel mid-request.
static bool start(Job j) {
  if (job != NONE || busy() || state == DONE || Update.isRunning()) return false;
  job = j;
  checkSession = schedule.session();
  error = "";
  state = (j == CHECK || !latest.have) ? CHECKING : DOWNLOADING;
  pct = 0;
  if (xTaskCreate(worker, "fwupdate", 10240, nullptr, 1, nullptr) != pdPASS) {
    job = NONE;
    state = IDLE;
    schedule.finish(millis(), checkSession, false);
    return false;
  }
  return true;
}

void loop() {
  uint32_t now = millis();
  if (onTrial && now > TRIAL_MS) {
    onTrial = false;
    endTrial();
    esp_ota_mark_app_valid_cancel_rollback();
    Serial.printf("fwupdate: %s is good\n", FW_VERSION);
  }
  // ONLINE includes joining another stick's Wi-Fi. Only a router can
  // reach the feed. The association counter also catches brief dropouts.
  static uint32_t lastPoll = 0;
  if (now - lastPoll < 250) return;
  lastPoll = now;
  const bool router = net::mode() == net::ONLINE && !net::away();
  const uint32_t association = net::association();
  Guard lock;
  // The worker may have finished since the poll began. Sample time under
  // the same lock so a later completion cannot look like a timer wrap.
  const uint32_t observed = millis();
  schedule.observe(observed, router, association);
  if (schedule.due(observed)) start(CHECK);
}

void statusJson(JsonObject o) {
  Guard lock;
  o["fw"] = FW_VERSION;
  o["channel"] = channel;
  o["state"] = STATE_NAMES[state];
  o["pct"] = (int)pct;
  o["error"] = error;
  o["checked"] = schedule.checked();
  o["available"] = available();
  o["rolledBack"] = rolledBack;
  o["sigCheck"] = sigCheckWorks;
#ifdef STICK_RELEASE_BUILD
  o["release"] = true;
#else
  o["release"] = false;       // built on a computer: may hold songs the public builds do not
#endif
  if (latest.have) {
    JsonObject l = o["latest"].to<JsonObject>();
    l["version"] = latest.version;
    l["date"] = latest.date;
    l["size"] = latest.size;
    JsonArray notes = l["notes"].to<JsonArray>();
    for (int i = 0; i < latest.noteCount; i++) notes.add(latest.notes[i]);
  } else {
    o["latest"] = nullptr;
  }
}

const char* command(JsonObjectConst in) {
  Guard lock;
  if (job != NONE || busy() || state == DONE || Update.isRunning()) return "busy";
  if (in["channel"].is<const char*>()) {
    const char* c = in["channel"];
    if (strcmp(c, "stable") && strcmp(c, "beta")) return "badRequest";
    if (strcmp(c, channel)) {
      strlcpy(channel, c, sizeof(channel));
      prefs.putString("channel", channel);
      latest = Latest();
      schedule.changeChannel();
    }
    if (net::mode() == net::ONLINE && !net::away()) start(CHECK);
    return "";
  }
  const char* action = in["action"] | "";
  if (!strcmp(action, "check")) return start(CHECK) ? "" : "busy";
  if (!strcmp(action, "install")) {
    if (latest.have && !available()) return "noUpdate";
    if (!strcmp(rolledBack, latest.version)) { rolledBack[0] = 0; prefs.remove("back"); }   // trying again
    return start(INSTALL) ? "" : "busy";
  }
  return "badRequest";
}

}  // namespace fwupdate
