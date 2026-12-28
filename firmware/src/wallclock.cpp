#include "wallclock.h"

#include <Preferences.h>
#include <esp_sntp.h>
#include <sys/time.h>
#include <time.h>

#include "net.h"

namespace wallclock {

// Wall time is only believed between these (2026-01-01 and 2100-01-01): a stick never shows a
// time of day from a clock that was never set.
static const uint64_t WALL_MIN_MS = 1767225600ULL * 1000, WALL_MAX_MS = 4102444800ULL * 1000;
enum Source { NONE, PHONE, INTERNET };   // weakest first: a phone's time never replaces the internet's

static Preferences prefs;
static char zoneName[40] = "";
static char zoneRule[48] = "";           // POSIX TZ rule, such as "CET-1CEST,M3.5.0,M10.5.0/3"
static bool sntpStarted = false;
static int wakeAt = -1, bedAt = -1;      // minutes after midnight, -1 = Living Day's defaults

// The wall time was baseMs (milliseconds since 1970, UTC) when millis() read baseAt. Written by
// the time server's task and by the web server's, read by the main loop.
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static uint64_t baseMs = 0;
static uint32_t baseAt = 0;
static Source source = NONE;

static void useZone() {
  setenv("TZ", zoneRule[0] ? zoneRule : "UTC0", 1);
  tzset();
}

static bool take(uint64_t ms, Source from) {
  if (ms < WALL_MIN_MS || ms >= WALL_MAX_MS) return false;
  bool took = false;
  uint32_t at = millis();
  portENTER_CRITICAL(&mux);
  if (from >= source) { baseMs = ms; baseAt = at; source = from; took = true; }
  portEXIT_CRITICAL(&mux);
  return took;
}

static uint64_t nowMs() {
  portENTER_CRITICAL(&mux);
  uint64_t ms = source == NONE ? 0 : baseMs + (uint32_t)(millis() - baseAt);
  portEXIT_CRITICAL(&mux);
  return ms;
}

uint32_t unixNow() { return (uint32_t)(nowMs() / 1000); }

static void onSync(struct timeval* tv) {
  take((uint64_t)tv->tv_sec * 1000 + tv->tv_usec / 1000, INTERNET);
}

void begin() {
  prefs.begin("clock", false);
  strlcpy(zoneName, prefs.getString("zone", "").c_str(), sizeof(zoneName));
  strlcpy(zoneRule, prefs.getString("rule", "").c_str(), sizeof(zoneRule));
  wakeAt = prefs.getShort("wake", -1);
  bedAt = prefs.getShort("bed", -1);
  useZone();
}

void setSleep(int w, int b) {
  if (w >= -1 && w < 1440 && w != wakeAt) { wakeAt = w; prefs.putShort("wake", (int16_t)w); }
  if (b >= -1 && b < 1440 && b != bedAt) { bedAt = b; prefs.putShort("bed", (int16_t)b); }
}
int wake() { return wakeAt; }
int bed() { return bedAt; }

void loop() {
  if (!sntpStarted && net::mode() == net::ONLINE) {
    sntpStarted = true;
    sntp_set_time_sync_notification_cb(onSync);
    configTime(0, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
    useZone();                            // configTime() sets TZ itself: put ours back
  }
  // millis() wraps after 49 days: move the reading up once an hour
  static uint32_t movedAt = 0;
  if (millis() - movedAt > 3600000UL) {
    movedAt = millis();
    portENTER_CRITICAL(&mux);
    if (source != NONE) { uint32_t at = millis(); baseMs += (uint32_t)(at - baseAt); baseAt = at; }
    portEXIT_CRITICAL(&mux);
  }
}

bool set(const char* zone, const char* rule, double ms) {
  if (rule) {
    size_t n = strlen(rule);
    if (!n || n >= sizeof(zoneRule)) return false;
    for (size_t i = 0; i < n; i++) if (rule[i] < 0x21 || rule[i] > 0x7e) return false;
    if (strcmp(rule, zoneRule) || strcmp(zone ? zone : "", zoneName)) {
      strlcpy(zoneRule, rule, sizeof(zoneRule));
      strlcpy(zoneName, zone ? zone : "", sizeof(zoneName));
      prefs.putString("zone", zoneName);
      prefs.putString("rule", zoneRule);
      useZone();
    }
  }
  if (ms > 0) take((uint64_t)ms, PHONE);
  return true;
}

// The local time of day and date for the second sec, worked out once a second.
static uint32_t lastSec = 0;
static int32_t daySec = 0, dayNo = -1;
static void local(uint32_t sec) {
  static char ruleUsed[48] = "";
  if (sec == lastSec && !strcmp(ruleUsed, zoneRule)) return;
  time_t tt = (time_t)sec;
  struct tm lt;
  localtime_r(&tt, &lt);
  daySec = lt.tm_hour * 3600 + lt.tm_min * 60 + lt.tm_sec;
  // days since 1970 for the local date (the civil-from-days count, Howard Hinnant's)
  int y = lt.tm_year + 1900, m = lt.tm_mon + 1, d = lt.tm_mday;
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400;
  const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  dayNo = era * 146097 + doe - 719468;
  lastSec = sec;
  strlcpy(ruleUsed, zoneRule, sizeof(ruleUsed));
}

float dayMinutes() {
  if (!zoneRule[0]) return -1;            // without the zone the local time would be UTC
  uint64_t ms = nowMs();
  if (!ms) return -1;
  uint32_t sec = (uint32_t)(ms / 1000);
  local(sec);
  return (daySec + (uint32_t)(ms % 1000) / 1000.0f) / 60.0f;
}

int dayNumber() {
  if (!zoneRule[0]) return -1;
  uint64_t ms = nowMs();
  if (!ms) return -1;
  local((uint32_t)(ms / 1000));
  return dayNo;
}

void json(JsonObject o) {
  uint64_t ms = nowMs();
  o["known"] = ms != 0 && zoneRule[0] != 0;
  if (ms) o["now"] = (uint32_t)(ms / 1000); else o["now"] = nullptr;
  o["source"] = source == INTERNET ? "internet" : source == PHONE ? "phone" : "none";
  o["zone"] = zoneName;
  o["day"] = dayNumber();
  o["rule"] = zoneRule;
  float m = dayMinutes();
  if (m >= 0) o["minutes"] = (int)m; else o["minutes"] = nullptr;
  if (wakeAt >= 0) o["wake"] = wakeAt; else o["wake"] = nullptr;
  if (bedAt >= 0) o["bed"] = bedAt; else o["bed"] = nullptr;
}

}  // namespace wallclock
