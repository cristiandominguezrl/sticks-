#include <esp_log.h>
// Sticks! firmware for the Adafruit Sparkle Motion Mini.
//
// A stick drives its strip, joins the Wi-Fi (or opens its own network to be given one), finds the
// other sticks and keeps in step with them, serves the control app and takes updates from it.
// See ../README.md for what has and has not been tried on a board.
#include <Arduino.h>

#include "account.h"
#include "audio.h"
#include "liveplay.h"
#include "loopwatch.h"
#include "effects.h"
#include "far.h"
#include "fleet.h"
#include "fwupdate.h"
#include "gameplay.h"
#include "lights.h"
#include "net.h"
#include "pair.h"
#include "paradeplay.h"
#include "personal.h"
#include "state.h"
#include "wallclock.h"
#include "web.h"

// The Boot button is the only one the firmware can read; Reset restarts the board by itself.
//   press            next effect
//   hold 10 seconds  forget the Wi-Fi and go back to setup (the strip turns red when it is time to let go)
static const uint32_t FORGET_HOLD_MS = 10000;

static void nextEffect() {
  state::lock();
  int at = 0;
  for (int i = 0; i < fx::COUNT; i++) if (!strcmp(fx::EFFECTS[i].id, state::scene.effect)) at = i;
  state::sticks.editScene(millis());
  strlcpy(state::scene.effect, fx::EFFECTS[(at + 1) % fx::COUNT].id, sizeof(state::scene.effect));
  state::me.own.effect[0] = 0;
  state::me.own.off = state::me.own.awake = false;
  state::scene.on = true;
  state::sticks.sceneEdited();
  state::touch();
  state::unlock();
  web::sceneChanged();
}

static void button() {
  static bool was = false;
  static uint32_t since = 0;
  bool down = digitalRead(STICK_BUTTON_PIN) == LOW;
  uint32_t now = millis();
  if (down && !was) since = now;
  uint32_t held = down ? now - since : 0;
  // nothing shows for a short press (next effect); after that the bar climbs to the ten seconds
  lights::holdProgress(held < 1500 ? 0.0f : held >= FORGET_HOLD_MS ? 1.0f : max(0.02f, (held - 1500) / (float)(FORGET_HOLD_MS - 1500)));
  if (!down && was) {
    uint32_t length = now - since;
    if (length >= FORGET_HOLD_MS) { state::forgetWifi(); net::restartSoon(300); }
    else if (length >= 30 && length < 1500) nextEffect();
  }
  was = down;
}

// Acts on what changed among the sticks since the last loop.
static void follow() {
  state::lock();
  bool roster = state::sticks.takeRosterChanged();
  bool scene = state::sticks.takeSceneChanged();
  bool me = state::sticks.takeMeChanged();
  bool memory = state::sticks.takeMemoryChanged();
  state::sticks.takeLeaderChanged();
  bool leads = state::sticks.isHost() && !state::sticks.settling(millis());   // answers at sticks.local
  state::unlock();

  static uint32_t rosterAt = 0;
  static bool rosterDue = false;
  rosterDue = rosterDue || roster;
  if (rosterDue && millis() - rosterAt > 250) { rosterDue = false; rosterAt = millis(); web::rosterChanged(); }
  if (scene) { web::sceneChanged(); state::touch(); }
  if (me || memory) state::touch();
  if (me || roster) net::describe();
  net::lead(leads);
  if (parade::takeChanged()) web::showChanged();
}

void setup() {
  loopwatch::starting();
  Serial.begin(115200);
#ifdef STICK_RADIO_LOG
  esp_log_level_set("*", ESP_LOG_WARN);
  esp_log_level_set("wifi", ESP_LOG_VERBOSE);
  esp_log_level_set("wifi_init", ESP_LOG_VERBOSE);
#endif
  fwupdate::begin();                 // first: a new build that keeps failing goes back to the old one
  parade::loadSongs();               // the stick's own songs, kept through updates (songstore.h)
  pinMode(STICK_BUTTON_PIN, INPUT_PULLUP);
  personal::begin();                 // effects given to its owner (personal.h); the saved scene may name one
  state::begin();
  fleet::begin();                    // the logbook: counts this start (fleet.h)
  loopwatch::begin();                // where the loop was, if the last start followed a hang or a crash (loopwatch.h)
  account::begin();                  // linking to its owner's account (account.h)
  far::begin();                      // control from afar: the phones that may, if any (far.h)
  wallclock::begin();
  lights::begin();
  net::begin();
  web::begin();
  gameplay::begin();
  audio::begin();
  Serial.printf("Sticks! %s  id %s  %u LEDs\n", FW_VERSION, state::me.id, state::me.leds);
  loopwatch::arm();                  // from here a loop that stops restarts the stick
}

void loop() {
  using namespace loopwatch;
  alive();
  at(BUTTON); button();
  at(NET); net::loop();
  at(UPDATE); fwupdate::loop();
  at(FLEET); fleet::loop();
  at(FAR); far::loop();
  at(CLOCK); wallclock::loop();
  at(WEB); web::loop();
  at(GAME); gameplay::loop();
  at(PAIR); pair::loop();
  at(AUDIO); audio::loop();
  float level;
  // while a parade song plays, its own beats drive the music effects and the microphone is ignored
  if (audio::takeBeat(&level)) {
    state::lock();
    bool show = parade::active(millis());
    state::unlock();
    if (!show) web::beat(level);
  }
  at(LIVE); liveshow::loop();
  at(SONG); parade::loop();
  at(FOLLOW); follow();
  at(STATE); state::loop();
  if (web::resizeWanted) { web::resizeWanted = false; lights::resize(); }
  at(LIGHTS); lights::loop();
  at(IDLE);
  delay(1);
}
