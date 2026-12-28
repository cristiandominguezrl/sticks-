#include "account.h"

#include <Preferences.h>

#include "colorcheck.h"
#include "dmx.h"
#include "far.h"
#include "fleet.h"
#include "fleetlog.h"
#include "fwupdate.h"
#include "gameplay.h"
#include "livestream.h"
#include "paradeplay.h"
#include "state.h"
#include "stripio.h"

namespace account {

static Preferences prefs;
static colorcheck::Check check;
static volatile uint32_t showUntil = 0;       // the colors show until then (0: not showing)
static uint8_t showCode[colorcheck::CODE_LEN] = {0};

// The check is touched by the web server's task only; the strip reads showUntil and showCode.
// Misses are remembered, so a restart does not give a guesser a fresh start: the lock runs again
// from the start.
void begin() {
  prefs.begin("link", false);
  check.misses = prefs.isKey("miss") ? prefs.getUInt("miss", 0) : 0;
  check.lockedAt = millis();
}

bool colors(uint8_t code[3]) {
  uint32_t until = showUntil;
  if (!until || (int32_t)(millis() - until) >= 0) return false;
  memcpy(code, showCode, sizeof(showCode));
  return true;
}

void statusJson(JsonObject o) {
  uint32_t now = millis();
  o["linked"] = fleet::linked();
  o["share"] = fleet::sharing();
  o["showing"] = check.showing(now);
  if (check.showing(now)) o["seconds"] = check.showLeftS(now);
  if (check.locked(now)) o["locked"] = check.lockLeftS(now);
#ifdef FAR_BENCH
#ifdef STICK_RELEASE_BUILD
#error "FAR_BENCH tells the colors to anyone on the network: never in a release"
#endif
  // A bench build only (set in the environment of one build, never in platformio.ini): the colors are
  // also told to whoever asks, so a test can link a stick nobody is looking at.
  if (check.showing(now)) {
    char digits[colorcheck::CODE_LEN + 1] = "";
    for (int i = 0; i < colorcheck::CODE_LEN; i++) digits[i] = (char)('0' + check.code[i]);
    o["code"] = digits;
  }
#endif
}

static const char* show(JsonObject out) {
  uint32_t now = millis();
  state::lock();
  bool song = parade::active(now);
  state::unlock();
  if (song || gameplay::active() || stream::active() || dmx::owned() || fwupdate::busy()) return "busy";
  uint8_t random[colorcheck::CODE_LEN];
  esp_fill_random(random, sizeof(random));
  if (!check.begin(random, now)) { out["seconds"] = check.lockLeftS(now); return "locked"; }
  showUntil = 0;
  memcpy(showCode, check.code, sizeof(showCode));
  uint32_t until = now + colorcheck::WINDOW_MS;
  showUntil = until ? until : 1;
  out["seconds"] = colorcheck::WINDOW_MS / 1000;
  return "";
}

static const char* answer(const char* code, JsonObjectConst phone, JsonObject out) {
  uint32_t now = millis(), before = check.misses;
  int r = check.answer(code, now);
  showUntil = 0;
  if (check.misses != before) {
    stripio::Guard gate;                       // not while the strip is being sent (stripio.h)
    prefs.putUInt("miss", check.misses);
  }
  if (r < 0) return "noColors";
  if (r == 0) { if (check.locked(now)) out["seconds"] = check.lockLeftS(now); return "wrongColors"; }
  char ticket[fleet::TICKET_SIZE];
  uint32_t number = 0;
  if (!fleet::ticket(ticket, sizeof(ticket), &number)) return "failed";
  out["ticket"] = (char*)ticket;               // as a char*, ArduinoJson keeps a copy
  if (!phone.isNull()) {
    JsonObject far_ = out["far"].to<JsonObject>();
    const char* err = far::add(phone, number, far_);
    if (err[0]) far_["error"] = err;
  }
  return "";
}

const char* command(JsonObjectConst in, JsonObject out) {
  const char* action = in["action"] | "";
  if (!strcmp(action, "show")) return show(out);
  if (!strcmp(action, "answer")) return answer(in["code"] | "", in["far"], out);
  if (!strcmp(action, "linked")) {
    if (far::waiting()) fleet::ask();
    far::whoJson(out);
    return "";
  }
  if (!strcmp(action, "stop")) { check.stop(); showUntil = 0; return ""; }
  return "badRequest";
}

}  // namespace account
