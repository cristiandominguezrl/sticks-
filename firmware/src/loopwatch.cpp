#include "loopwatch.h"

#include <Preferences.h>
#include <esp_system.h>
#include <esp_task_wdt.h>

namespace loopwatch {

static const char* const NAMES[STAGES] = {
  "setup", "button", "net", "update", "fleet", "far", "clock", "web", "game", "pair", "audio", "live", "song",
  "follow", "state", "lights", "idle"
};

// Kept through a restart, lost in a power cut. The mark says the stage was written by this code.
static const uint32_t MARK = 0x571C4A7u;
static RTC_NOINIT_ATTR uint32_t mark;
static RTC_NOINIT_ATTR uint8_t stage;
#ifdef STICK_HANG_TEST
static RTC_NOINIT_ATTR uint32_t tested;   // a test build hangs once, on purpose (see `alive`)
#endif

static char lastAt[10] = "";
static uint32_t count = 0;

static bool stoppedByItself() {
  switch (esp_reset_reason()) {
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return true;
    default: return false;
  }
}

void begin() {
  Preferences prefs;
  prefs.begin("loopwatch", false);
  count = prefs.getUInt("count", 0);
  if (prefs.isKey("at")) prefs.getString("at", lastAt, sizeof(lastAt));
  if (stoppedByItself()) {
    strlcpy(lastAt, mark == MARK && stage < STAGES ? NAMES[stage] : "unknown", sizeof(lastAt));
    count++;
    prefs.putString("at", lastAt);
    prefs.putUInt("count", count);
  }
  prefs.end();
  mark = MARK;
  stage = SETUP;
}

void arm() {
  // The core already watches for the radio's side being starved; this adds the main loop, and sets
  // one time for both.
  esp_task_wdt_init(HANG_S, true);
  esp_task_wdt_add(nullptr);
}

void at(Stage s) { stage = s; }

void alive() {
  esp_task_wdt_reset();
#ifdef STICK_HANG_TEST
  // Only in a build made to try the watchdog: 100 seconds after the first start the loop stops in
  // "audio", once. The stick must restart by itself about HANG_S later and say so in /api/system.
  if (tested != MARK && millis() > 100000) { tested = MARK; stage = AUDIO; for (;;) delay(1000); }
#endif
}

void json(JsonObject o) {
  if (!count) return;
  o["at"] = lastAt;
  o["count"] = count;
}

}  // namespace loopwatch
