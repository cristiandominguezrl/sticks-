#include "lights.h"

#include <Adafruit_NeoPixel.h>

#include <esp_timer.h>

#include "stripio.h"
#include "pearlspi.h"
#include <atomic>
#include "updatepearl.h"
#include "compose.h"
#include "effects.h"
#include "personal.h"
#include "state.h"
#include "wallclock.h"
#include "dmx.h"
#include "account.h"
#include "livestream.h"
#include "gameplay.h"
#include "liveplay.h"
#include "paradeplay.h"

namespace lights {

static const uint32_t FRAME_MS = 20;            // 50 frames a second
static const float CROSSFADE_S = 0.5f;          // one effect fades into the next
static const float MA_PER_CHANNEL = 20.0f;      // one LED colour at full brightness
static const float MA_IDLE_PER_LED = 1.0f;
static const float MA_CONTROLLER = 120.0f;

static Adafruit_NeoPixel strip(STICK_DEFAULT_LEDS, STICK_DATA_PIN, NEO_GRB + NEO_KHZ800);
static void transmit();
static float* frame = nullptr;                  // r, g, b per LED, 0..1 before gamma
static int count = 0;

// Sending the strip takes 30 microseconds an LED: 12 ms for a short stick, 31 ms for a long one.
// A task of its own does the sending, so the next frame is worked out meanwhile and a long stick
// reaches the 32 frames a second the strip itself allows. While `sending` is set the strip's bytes
// must not be touched.
static TaskHandle_t sender = nullptr;
static volatile bool sending = false;
static volatile uint32_t sendTook = 0;          // microseconds the last background send took
static void senderTask(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    int64_t a = esp_timer_get_time();
    transmit();
    sendTook = (uint32_t)(esp_timer_get_time() - a);
    sending = false;
  }
}
static void waitSent() { while (sending) delay(1); }
static bool longStick = false;                  // more than model::LONG_FROM LEDs: see resize()
static uint32_t sentCount = 0, rateAt = 0;
static float rate_ = 0;                         // strip updates a second, measured over the last second or so
// A long stick's timing, in microseconds on the 64-bit timer: when the last send started, the
// smoothed time from one send to the next (one frame on the strip) and how long a send takes.
// A frame is drawn for the moment the strip will show it (see loop()).
static int64_t sentAt = 0;
static float periodUs = 32000, sendUs = 30500;
static void send(bool background = false) {
  sentCount++;
  if (!sender || !(longStick || background)) { transmit(); return; }   // a short stick is sent as it always was
  int64_t us = esp_timer_get_time();
  if (sentAt && us - sentAt < 100000) periodUs += ((float)(us - sentAt) - periodUs) * 0.1f;
  sentAt = us;
  sending = true;
  xTaskNotifyGive(sender);
}
float rate() { return rate_; }

// Motion blur on a long stick: each frame is the average of `blurK` pictures across one frame
// period (src/compose.h). Fewer when drawing them would take longer than sending the frame before.
static int blurK = compose::MAX_BLUR;
static float drawUs = 0;                        // smoothed time to work out a frame, for the app
static float pictureUs = 0;                     // smoothed time to paint one picture of one effect
static uint32_t blurHeldAt = 0;                 // when K last went down: it goes up again only later
static int blurFailK = 0;                       // the K that last did not fit, and when: not tried again for 20 s
static uint32_t blurFailAt = 0;
static float lastOneUs = 0;                     // what one picture cost in the frame before
// What pictureUs was measured on: the effect, and the one it fades from (null when not fading).
// When that changes the old figure says nothing about the new cost, so it is measured afresh.
static const fx::Effect* costCur = nullptr;
static const fx::Effect* costPrev = nullptr;
static float* acc = nullptr;                    // the blur's light sums, count * 3
static bool wholeShown = false;                 // the last frame was a picture that comes whole (showsWhole()): no blur in it
int blur() { return longStick && !wholeShown ? blurK : 1; }
float drawMs() { return drawUs / 1000.0f; }

static Status status = JOINING;
// OTA workers publish a small snapshot. Only the drawing task advances the pearl.
static pearl::Motion motion;
static pearl::Transfer transfer;
static portMUX_TYPE transferMux = portMUX_INITIALIZER_UNLOCKED;
static pearl::Transfer readTransfer() {
  portENTER_CRITICAL(&transferMux);
  const pearl::Transfer s = transfer;
  portEXIT_CRITICAL(&transferMux);
  return s;
}
static pearlwire::Output updateOutput;
static volatile bool wireOld = false;           // the memory transfer failed: strip.show() sends the strip
bool steadyWire() { return !wireOld; }
static uint32_t session = 0;
static std::atomic<uint32_t> updateFrames{0}, updateErrors{0};
static void transmit() {
  stripio::Guard gate;
  const pearl::Transfer state = readTransfer();
  if (state.phase != pearl::Transfer::IDLE) {
    if (session != state.serial) {
      session = state.serial;
      updateFrames = updateErrors = 0;
      if (!updateOutput.release()) ++updateErrors;
    }
    if (updateErrors) return;
    if (updateOutput.send(strip.getPixels(),strip.numPixels())) ++updateFrames;
    else ++updateErrors;
    return;
  }
  // The whole strip goes out in one memory transfer. strip.show() refills a small buffer every 40
  // microseconds from an interrupt, and one that comes late (the radio, a write to flash) sends
  // wrong colours down the rest of the strip. Should the transfer fail, the strip is sent the old
  // way until the count changes.
  static size_t sentLeds = 0;
  const size_t leds = strip.numPixels();
  if (sentLeds != leds) { updateOutput.release(); sentLeds = leds; wireOld = false; }
  if (!wireOld) {
    if (updateOutput.send(strip.getPixels(), leds)) return;
    wireOld = true;
  }
  if (updateOutput.release()) strip.show();
}
void updateStats(uint32_t& frames, uint32_t& errors) {
  // The LED pin may be busy for a complete frame. Never stall a status read.
  frames = updateFrames.load();
  errors = updateErrors.load();
}
// what was last sent to the strip, for checking from outside: mean red, green, blue, the brightest value, the current limit
static float probe_[5] = {0}, peak_[5] = {0}, peakSum_ = 0;
static float hold = 0;                          // Boot button: 0 not held, up to 1 = held long enough
static const float FAIL_S = 2.2f;
static float failLeft = 0;
static uint32_t lastFrame = 0;
static float t = 0;                             // effect time: advances with the speed setting
static float clock_s = 0;                       // plain seconds, for the status patterns
static const fx::Effect* current = nullptr;
static const fx::Effect* previous = nullptr;
static float mix = 1;
static float gain = 0;                          // brightness, eased so changes are not abrupt
static float effectFull = 0;                    // this frame's effect light at full brightness (compose::paintEffect); 0 when no effect is drawn
static float frameGain = 0;                     // the brightness that frame was painted at
static float identifyLeft = 0;
static float comet = -1;                        // head position 0..1.4, or -1 when none is running
// The last four beats, newest first: when each was heard and how strong it was. Effects made for
// music draw from these; the others swell on the newest.
static uint32_t beatAt[4] = {0, 0, 0, 0};
static float beatLevel[4] = {0, 0, 0, 0};
static int beatCount = 0, beatsKept = 0;
static float phrase[4] = {};    // keep the first bar through the four reply beats
static uint32_t cometAt = 0;
// Counting the LEDs from the app: the count being tried, when it was last sent, and how long the
// strip is driven meanwhile (longer than the saved count, so LEDs past it can light).
static volatile int countN = 0;
static volatile uint32_t countAt = 0;
static int countLen = 0;                    // a comet waiting for its turn in a sweep along the line

// A strip that is dark and was sent dark is not sent again at once: twice a second is enough to put
// out an LED that a glitch on the wire lit. A stick that is off then leaves the wire and the main
// loop alone. Anything else that writes to the strip clears `stripDark`, so the next dark frame goes
// out straight away.
static const uint32_t DARK_EVERY_MS = 500;
static bool stripDark = false;
static uint32_t darkAt = 0;

void resize() {
  state::lock();
  count = constrain((int)state::me.leds, 1, model::MAX_LEDS);
  state::supplyMa = model::supplyFor(count);
  state::unlock();
  // A long stick's strip is sent in the background, its power limit is eased and its low levels
  // are dithered. A short stick has none of the three: its look stays as it was.
  longStick = model::isLong(count);
  waitSent();
  free(frame);
  frame = (float*)calloc(count * 3, sizeof(float));
  free(acc);
  acc = longStick ? (float*)calloc(count * 3, sizeof(float)) : nullptr;
  sendUs = count * 30.0f + 300;                 // until the first send is measured
  periodUs = sendUs + 1000;
  strip.updateLength(count);
  strip.clear();
  countLen = 0;
  stripDark = false;
}

void begin() {
  strip.begin();
  resize();
  transmit();
  xTaskCreatePinnedToCore(senderTask, "strip", 4096, nullptr, 2, &sender, 1);
}

static const uint32_t WAIT_SHOWN_MS = 90000;   // how long the setup or joining pattern shows before the effect takes over
static uint32_t waitingSince = 0;
static bool held = false;
void setStatus(Status s) {
  // setup and joining alternate while a stick keeps looking for its Wi-Fi: that is one wait
  bool was = status == SETUP || status == JOINING, is = s == SETUP || s == JOINING;
  if (is && !was) waitingSince = millis();
  status = s;
}
void holdStatus(bool yes) { held = yes; }
static bool playsWithoutWifi() { return (status == SETUP || status == JOINING) && !held && millis() - waitingSince > WAIT_SHOWN_MS; }
void updateStarted() {
  portENTER_CRITICAL(&transferMux);
  transfer.start();
  portEXIT_CRITICAL(&transferMux);
}
void setProgress(float fraction) {
  portENTER_CRITICAL(&transferMux);
  transfer.accept(fraction);
  portEXIT_CRITICAL(&transferMux);
}
void updateComplete() {
  const uint32_t now = millis();
  portENTER_CRITICAL(&transferMux);
  transfer.complete(now);
  portEXIT_CRITICAL(&transferMux);
}
void updateCancelled() {
  portENTER_CRITICAL(&transferMux);
  transfer.cancel();
  portEXIT_CRITICAL(&transferMux);
}
void identify() { identifyLeft = 3.0f; }
void failed() { if (!playsWithoutWifi()) failLeft = FAIL_S; }   // not over an effect that plays without Wi-Fi
void holdProgress(float fraction) { hold = constrain(fraction, 0.0f, 1.0f); }
void countTest(int n) { countAt = millis(); countN = constrain(n, 0, model::MAX_LEDS); }

static int cueKind = -1;                        // the cue that is playing, or -1
static uint32_t cueStart = 0, cueAsked = 0;

void cue(int kind, int32_t inMs) {
  uint32_t now = millis();
  if (kind < 0 || kind >= fx::CUE_COUNT) return;
  if (dmx::owned()) return;                       // a stick in Desk mode shows only the desk
  if (cueAsked && now - cueAsked < 400) return;   // never more than 2.5 a second, however fast the button is tapped
  cueAsked = now | 1;
  cueKind = kind;
  cueStart = now + inMs;
}
static bool cometJoined = false;   // the comet is the "joined the Wi-Fi" sign: cyan, and the effect follows it up
void fire(uint32_t afterMs) { if (dmx::owned()) return; cometJoined = false; if (afterMs) cometAt = millis() + afterMs; else comet = -0.04f; }
void joined() { if (dmx::owned()) return; cometJoined = true; cometAt = 0; comet = -0.04f; }
void beat(float level, int n) {
  for (int i = 3; i > 0; i--) { beatAt[i] = beatAt[i - 1]; beatLevel[i] = beatLevel[i - 1]; }
  const int step = (n - 1) & 7;
  if (!step || !beatsKept || millis() - beatAt[0] > 3000 || n < beatCount)
    memset(phrase, 0, sizeof(phrase));
  if (step < 4) phrase[step] = level;
  beatAt[0] = millis(); beatLevel[0] = level;
  beatCount = n;
  if (beatsKept < 4) beatsKept++;
}

// ---- Living Day: its celebrations and the time-of-day preview. Everything here is written with
// state::lock() held (web.cpp's command(), prepEffect()), so the frame never sees half a change.
static int celForm = 0;                         // the celebration playing (fx::v2::LD_*), 0 = none
static uint32_t celAt = 0;                      // when it starts, on the shared clock
static float celRgb[3] = {-1, 0, 0};
static bool celHad = false, celPending = false; // one was asked for; one is kept for the morning
static uint32_t celLastMs = 0, pendAt = 0;      // pendAt: when the kept one is due, on the shared clock
static float celLastRgb[3] = {-1, 0, 0}, pendRgb[3] = {-1, 0, 0};
static const uint32_t PEND_LATE_MS = 165 * 60000UL;   // a kept one still plays this long after it was due
static float previewFrom = -1, previewRate = 60;
static uint32_t previewSince = 0;

// The time of day Living Day shows: the clock's, or the preview's while one runs. It only reads,
// so the main loop and the web server can both ask.
static float ldWall() {
  const float from = previewFrom, rate = previewRate;
  const uint32_t e = millis() - previewSince;
  if (from >= 0 && e < 15 * 60000UL) { float w = fmodf(from + e / 60000.0f * rate, 1440.0f); return w < 0 ? w + 1440.0f : w; }
  return wallclock::dayMinutes();
}
static bool previewing() { return previewFrom >= 0 && millis() - previewSince < 15 * 60000UL; }
// The day the weather comes from: the date of the last wake, so a bedtime after midnight keeps it.
static int ldDay(float wall) {
  int d = wallclock::dayNumber();
  const int w = wallclock::wake();
  if (d >= 0 && wall >= 0 && wall < (w >= 0 ? w : 420) - 30) d--;
  return d;
}
static fx::Ctx ldCtx(float wall) {
  fx::Ctx c;
  c.wall = wall; c.wake = (float)wallclock::wake(); c.bed = (float)wallclock::bed(); c.day = ldDay(wall);
  return c;
}
void preview(float minutes, float rate) {
  previewSince = millis();
  previewRate = rate > 0 && rate <= 3600 ? rate : 60;
  previewFrom = minutes >= 0 && minutes < 1440 ? minutes : -1;
}
static bool onLivingDay() { return !strcmp(state::effectId(), "livingday"); }

int celebrateForm(const float rgb[3], uint32_t* inMs) {
  uint32_t now = millis();
  state::lock();
  bool ld = onLivingDay();
  uint32_t clock = state::sticks.clock(now);
  int form = -1;
  *inMs = 300;
  if (ld && !dmx::owned() && !dmx::active() && !parade::active(now) &&
      !(celForm && (int32_t)(clock - celAt) < (int32_t)(fx::v2::ldLength(celForm) * 1000))) {   // none playing
    // the same goal again within 16 hours: an echo of it
    bool again = celHad && now - celLastMs < 16 * 3600000UL && fabsf(rgb[0] - celLastRgb[0]) < 0.02f &&
                 fabsf(rgb[1] - celLastRgb[1]) < 0.02f && fabsf(rgb[2] - celLastRgb[2]) < 0.02f;
    celHad = true; celLastMs = now;
    for (int k = 0; k < 3; k++) celLastRgb[k] = rgb[k];
    const float wall = ldWall();
    const fx::Ctx c = ldCtx(wall);
    form = fx::v2::ldForm(c, again);
    if (form == 0) {
      // kept for a quarter hour after waking: the minutes until then, in the preview's time while one runs
      const fx::v2::LdTimes T = fx::v2::ldTimes(c);
      const float x = fx::v2::ldRel(wall < 0 ? 0 : wall, T.W);
      const float m = x < 15 ? 15 - x : 1440 - x + 15;
      *inMs = (uint32_t)(m * 60000.0f / (previewing() ? previewRate : 1.0f));
    }
  }
  state::unlock();
  return form;
}
void celebrate(int form, const float rgb[3], uint32_t atClock) {
  if (form < 0 || form > 8 || dmx::owned()) return;
  state::lock();
  // one whose moment is far off on this stick's clock (not in step yet, or no moment) is let go
  const int32_t d = (int32_t)(atClock - state::sticks.clock(millis()));
  if (form == 0 ? (d >= 0 && d < 25 * 3600000) : (d > -60000 && d < 60000)) {
    if (form == 0) { celPending = true; pendAt = atClock; for (int k = 0; k < 3; k++) pendRgb[k] = rgb[k]; }
    else { celForm = form; celAt = atClock; for (int k = 0; k < 3; k++) celRgb[k] = rgb[k]; }
  }
  state::unlock();
}
// Into the effect's context, at the shared clock's clockMs: the time of day and the celebration.
// Call with state::lock() held. A celebration kept from the night is due at the same moment of the
// shared clock on every stick (the one that heard it worked it out); a stick on Living Day then,
// or within a while of it, starts it on that moment or a whole ten seconds after, so all together.
static void ldFeed(fx::Ctx& c, const fx::Effect* wanted, bool show, uint32_t clockMs) {
  c.wall = ldWall();
  c.wake = (float)wallclock::wake(); c.bed = (float)wallclock::bed();
  c.day = ldDay(c.wall);
  c.tick = (clockMs % 4096000u) / 1000.0f;   // the quick motion's seconds: exact, and the same on every stick
  c.cel = -1; c.celForm = 0;
  const bool ld = wanted && !strcmp(wanted->id, "livingday") && !show;
  if (celPending) {
    const int32_t d = (int32_t)(clockMs - pendAt);
    if (d > (int32_t)PEND_LATE_MS) celPending = false;          // the morning went by without Living Day
    else if (d >= 0 && ld) {
      celPending = false;
      celForm = fx::v2::LD_MORNING; celAt = pendAt + (uint32_t)((d + 9999) / 10000) * 10000;
      for (int k = 0; k < 3; k++) celRgb[k] = pendRgb[k];
    }
  }
  if (!celForm) return;
  const float e = (int32_t)(clockMs - celAt) / 1000.0f;
  if (e > fx::v2::ldLength(celForm) + 1 || e < -120) { celForm = 0; return; }
  if (!ld) return;
  c.cel = e < 0 ? -1 : e;
  c.celForm = celForm;
  for (int k = 0; k < 3; k++) c.celCol[k] = celRgb[k];
}

static bool colorOf(const char* id, float rgb[3]) {
  if (!strcmp(id, "auto")) return false;
  if (!strcmp(id, "white")) { rgb[0] = 1; rgb[1] = 0.9f; rgb[2] = 0.78f; return true; }
  if (id[0] == '#') {
    uint32_t v = strtoul(id + 1, nullptr, 16);
    rgb[0] = ((v >> 16) & 255) / 255.0f; rgb[1] = ((v >> 8) & 255) / 255.0f; rgb[2] = (v & 255) / 255.0f;
    return true;
  }
  return fx::paletteColor(id, rgb);
}

// Solid: the desk's effect 0, plain colour from its red, green and blue (src/dmx.h). Not one of the
// app's effects, so it is defined here and not in src/effects.h.
static void solidPixel(float, int, int, const fx::Ctx& c, float out[3]) {
  out[0] = c.hasColor ? c.color[0] : 0; out[1] = c.hasColor ? c.color[1] : 0; out[2] = c.hasColor ? c.color[2] : 0;
}
static const fx::Effect SOLID = {"solid", "Solid", solidPixel, false, nullptr, solidPixel, false};

// A parade song's show effect (an FX cue, src/parade.h): the picture is worked out in
// src/paradeplay.cpp from the song's time; brightness, crossfade and the power limit are the
// effect path's own. Not one of the app's effects.
static void showFxPrep(const fx::Ctx& c, float*) { parade::fxPrep(c.t, count); }
static void showFxPixel(float, int i, int n, const fx::Ctx&, float out[3]) { parade::fxPixel(i, n, out); }
static const fx::Effect SHOWFX = {"show", "Show", showFxPixel, false, showFxPrep, showFxPixel, false};

// The music-driven show and the held show effects (src/liveplay.h): the scene's effect "live" or
// "s-<name>". The picture is worked out there; brightness, crossfade and the power limit are the
// effect path's own.
static void liveFxPrep(const fx::Ctx&, float*) { liveshow::fxPrep(count); }
static void liveFxPixel(float, int i, int n, const fx::Ctx&, float out[3]) { liveshow::fxPixel(i, n, out); }
static const fx::Effect LIVEFX = {"live", "Live", liveFxPixel, true, liveFxPrep, liveFxPixel, false};

// Mirror the six hues and seven gap patterns in the order sheet. Sorting by ID
// instead of slot lets a physical stick keep its markings as the user moves it.
static void orderPattern(compose::Look& look) {
  static const float hues[][3] = {
    {0,.82f,1}, {1,.84f,0}, {1,0,.44f}, {.08f,1,.06f}, {.41f,.04f,1}, {1,.22f,0}
  };
  static const uint8_t bands[] = {1,2,4,5,3,6,7};
  int rank = state::orderMark;
  if (rank < 0) {
    rank = 0;
    for (int i=0; i<state::sticks.peerCount(); ++i) {
      const auto& other = state::sticks.peer(i);
      if (state::sticks.mate(other) && strcmp(other.id,state::me.id)<0) ++rank;
    }
  }
  memcpy(look.testRgb,hues[rank%6],sizeof(look.testRgb));
  look.testBands = bands[rank%7];
}

static void fill(float r, float g, float b) {
  for (int i = 0; i < count; i++) { frame[i * 3] = r; frame[i * 3 + 1] = g; frame[i * 3 + 2] = b; }
}

// What the frame's pictures need (src/compose.h), worked out once a frame by the three prep*()s.
// `at` is the reference instant in milliseconds on a long stick. On a short stick it is null and
// the clock is read where 0.9.7 read it.
static compose::Look look;

static void prepEffect(float dt, const uint32_t* at) {
  compose::Look& L = look;
  state::lock();
  const char* effectId = state::effectId();
  const fx::Effect* wanted = !strcmp(effectId, "solid") ? &SOLID : fx::byId(effectId);
  if (!wanted) wanted = personal::find(effectId);
  float rgb[3];
  fx::Ctx c;
  bool desk = dmx::active();
  // A parade song (src/paradeplay.h) overrides the scene while it plays, without changing it. A
  // desk still comes first, as the live frames do (showStream()).
  static parade::Frame pf;
  bool show = !desk && !dmx::owned() && parade::frame(at ? *at : millis(), &pf);
  bool showLook = show && pf.look.started;
  bool liveId = !showLook && !desk && liveshow::known(effectId);
  if (showLook) wanted = pf.look.fx ? &SHOWFX : &fx::EFFECTS[pf.look.effect < fx::COUNT ? pf.look.effect : 0];
  c.hasColor = desk && dmx::rgb(rgb) ? true : colorOf(showLook ? pf.look.color : state::colorId(), rgb);   // a desk's colour comes in 16 bits
  c.color[0] = rgb[0]; c.color[1] = rgb[1]; c.color[2] = rgb[2];
  c.k = max(0, state::me.slot - 1);
  if (show || desk) {
    c.gx = state::sticks.place();
    c.gn = state::sticks.lit();
  } else {
    state::sticks.effectLine(c.gn, c.gx);
    // Change roles at a short shared clock boundary. Never delay a fresh selection,
    // a newly powered stick or a solo override. The existing effect clock keeps running.
    static uint32_t epoch = 0;
    static int countLast = 0;
    static float placeLast = 0;
    static char idLast[12] = "";
    static bool ownLast = false, litLast = false;
    const bool own = state::me.own.effect[0] != 0;
    const bool litNow = state::lit() && !state::me.own.off;
    const uint32_t tick = state::sticks.clock(at ? *at : millis()) / 500;
    if (epoch != tick || !countLast || own != ownLast || litNow != litLast || strcmp(idLast,effectId)) {
      epoch = tick; ownLast = own; litLast = litNow;
      strlcpy(idLast,effectId,sizeof(idLast));
      countLast = c.gn; placeLast = c.gx;
    }
    c.gn = countLast; c.gx = placeLast;
  }
  c.reduced = false;
  c.fast = longStick;                           // a long stick's pixels use the quick maths (src/effects.h)
  float speed = state::speed();
  // The shared effect time is the same on every stick. A stick with its own speed, or with Sync
  // switched off, runs on its own time instead.
  bool together = state::me.own.speed < 0;
  float shared = state::sticks.effectTime(at ? *at : millis());
  float sharedRate = state::scene.speed;        // what effectTime() advances by a second
  // a lighting desk (src/dmx.cpp) sets the speed and whether the stick keeps the shared clock
  uint32_t clockMs = state::sticks.clock(at ? *at : millis());
  if (desk) {
    together = dmx::together();
    if (together) shared = dmx::effectTime(clockMs, shared, speed);
    sharedRate = speed;
  }
  bool strobeDark = desk && !dmx::strobeOpen(clockMs);
  float apart = state::scene.sync ? 0 : 0.35f + fx::hash(state::me.slot, 3, 9) * 2.6f;
  float target = state::lit() && !state::me.own.off ? powf(state::brightness(), 1.1f) : 0;
  if (showLook) {
    // the effect's time comes from the song's time, so it is the same on every stick
    speed = pf.look.speed;
    together = true;
    shared = pf.look.phase;
    sharedRate = pf.look.speed;
    apart = 0;
    target = pf.look.off ? 0 : powf(pf.look.brightness, 1.1f);
    if (pf.look.fx) { speed = 1; shared = pf.t / 1000.0f; sharedRate = 1; }   // a show effect runs on the song's seconds
  }
  if (liveId && liveshow::select(effectId, at ? *at : millis(), c.hasColor, rgb, shared, state::scene.audio, c.gn, c.gx)) wanted = &LIVEFX;
  bool test = state::testColors;
  if (test) orderPattern(L);
  const bool syncCheck = state::syncUntil && int32_t(state::syncUntil - millis()) > 0 && !test && !desk && !show;
  if (state::syncUntil && int32_t(state::syncUntil - millis()) <= 0) state::syncUntil = 0;
  uint32_t checkStart = state::syncStart;
  float checkGain = max(.35f, state::scene.brightness);
  float checkColor[3] = {};
  bool hasCheckColor = syncCheck && colorOf(state::scene.color,checkColor);
  bool audio = state::scene.audio;
  ldFeed(c, wanted ? wanted : &fx::EFFECTS[0], show, clockMs);   // the time of day and a celebration, for Living Day
  state::unlock();

  if (!wanted) wanted = &fx::EFFECTS[0];
  if (wanted != current) { previous = current ? current : wanted; current = wanted; mix = 0; }
  mix = min(1.0f, mix + dt / CROSSFADE_S);
  if (mix >= 1) personal::rest(current);         // the effect faded from is not drawn again
  t += dt * speed;
  c.t = together ? shared + apart : t;
  if (desk) gain = target;                       // a desk's dimmer is followed at once, as on any fixture
  else gain += (target - gain) * min(1.0f, dt * 14);
  // Off is off: the fade down ends at nothing (it would only ever come near it), and from there the
  // effect is not worked out (compose::paintEffect). Under 0.003 the strip is sent no light anyway.
  if (!(target > 0) && !(gain > 0.003f)) gain = 0;
    // times since the beats are made floats before any sign change: negating the unsigned number
  // itself gives a huge positive one, which once turned the whole strip white
  uint32_t nowMs = at ? *at : millis();
  c.bn = beatCount;
  if (!showLook) memcpy(c.phrase, phrase, sizeof(phrase));
  for (int i = 0; i < 4; i++) {
    L.age[i] = i < beatsKept ? (uint32_t)(nowMs - beatAt[i]) / 1000.0f : 99.0f;
    c.ba[i] = min(L.age[i], 99.0f);
    c.bl[i] = i < beatsKept ? beatLevel[i] : 0.0f;
  }
  if (show) {
    // the song's own beats, numbered from its first, in place of the microphone's
    c.bn = pf.bn;
    for (int i = 0; i < 4; i++) {
      L.age[i] = pf.ages[i];
      c.ba[i] = min(L.age[i], 99.0f);
      c.bl[i] = i < pf.bn ? 1.0f : 0.0f;
    }
  }
  L.c = c;
  L.cur = current; L.prev = previous; L.mix = mix;
  L.together = together; L.sharedRate = sharedRate; L.ownRate = speed;
  // audio reactive: dim between beats, full on the beat, falling away over about a quarter second.
  // Effects made for music draw the beat themselves. The others swell on it: up over 40 ms, then
  // away over about a fifth of a second, from a little under half brightness.
  L.gain = strobeDark ? 0 : gain;
  L.swell = audio && !desk && !show && !(current && current->audio);
  L.test = test;
  // Only replace the output frame. The original scene, phase and power remain intact.
  if (syncCheck) {
    L.cur = L.prev = fx::byId("insync");
    L.mix = 1;
    L.c.t = max(0.0f,int32_t(clockMs-checkStart) * .001f);
    L.c.hasColor = hasCheckColor;
    memcpy(L.c.color,checkColor,sizeof(checkColor));
    L.gain = checkGain;
    L.swell = false;
    L.together = true;
    L.sharedRate = 1;
  }
}

// A cue drawn over whatever is showing. Every stick is told the same start time on the shared clock.
// `centre`: the frame's own instant, seconds after `at`; the cue ends when that passes its length.
static void prepCue(const uint32_t* at, float centre) {
  look.cue = -1;
  if (cueKind < 0) return;
  float e = (int32_t)((at ? *at : millis()) - cueStart) / 1000.0f;
  if (e < 0 && !at) return;                     // a long stick may start it in a later picture of the frame
  float rgb[3] = {1, 0.85f, 0.6f};
  state::lock();
  bool on = ((state::scene.on || state::me.own.awake) && !state::me.own.off) || parade::active(at ? *at : millis());
  int gn = state::sticks.lit();
  int idx = (int)floorf(state::sticks.place() * (gn - 1) + 0.5f);
  float own[3];
  if (colorOf(state::colorId(), own)) { rgb[0] = own[0]; rgb[1] = own[1]; rgb[2] = own[2]; }
  state::unlock();
  if ((centre != 0 ? e + centre : e) > fx::cueLength(cueKind, gn)) { cueKind = -1; return; }
  if (!on) return;
  if (look.cur && !strcmp(look.cur->id, "livingday")) {
    // over Living Day a cue is as loud as the hour allows: softer at dusk, none from the evening on
    const float loud = fx::v2::ldLoud(ldCtx(ldWall()));
    if (loud < 0.5f) return;
    for (int k = 0; k < 3; k++) rgb[k] *= loud;
  }
  look.cue = cueKind; look.cueE = e; look.cueIdx = idx; look.cueGn = gn;
  look.cueRgb[0] = rgb[0]; look.cueRgb[1] = rgb[1]; look.cueRgb[2] = rgb[2];
}

// A comet drawn over whatever is showing: used when the stick joins and when the app asks.
// `at`: the frame's own instant in milliseconds on a long stick.
static void prepComet(float dt, const uint32_t* at) {
  look.cometOn = false;
  if (cometAt && (int32_t)((at ? *at : millis()) - cometAt) >= 0) { cometAt = 0; comet = -0.04f; }
  if (comet < -0.5f) return;
  comet += compose::COMET_SPEED * dt;
  if (comet > 1.4f) { comet = -1; return; }
  look.cometOn = true; look.comet = comet; look.cometJoined = cometJoined;
}

// The heroes (src/parade.h): effects a phone plays by hand, drawn at full level over the effect,
// the cue and the comet, with what is under them turned down. `atMs`: the frame's own instant.
// While one runs the power limit lets the current rise over three frames (currentLimit()).
static bool heroSoft = false;
static void drawHero(uint32_t atMs) {
  heroSoft = false;
  if (dmx::owned()) return;                       // a stick in Desk mode shows only the desk
  static parade::HeroView v;
  float rgb[3];
  state::lock();
  const bool any = parade::heroView(atMs, &v) && !state::testColors;
  const bool on = ((state::scene.on || state::me.own.awake) && !state::me.own.off) || parade::active(atMs);
  const bool own = any && !v.showColors && colorOf(state::colorId(), rgb);
  state::unlock();
  if (!any || !on) return;
  if (!v.showColors) {
    // no show effect running: the scene's colour and a lighter one, or amber and pink for "auto"
    static const uint8_t AMBER[3] = {255, 150, 40}, PINK[3] = {255, 70, 150};
    for (int j = 0; j < 3; j++) {
      v.a[j] = own ? (uint8_t)(rgb[j] * 255 + 0.5f) : AMBER[j];
      v.b[j] = own ? (uint8_t)((v.a[j] * 3 + 255) / 4) : PINK[j];
    }
  }
  float keep = 1;
  if (!parade::heroPaint(v.state, v.clock, v.pos, v.n, count, v.a, v.b, frame, &keep, v.beat)) return;
  heroSoft = true;
  effectFull *= keep * keep;                      // the effect under it was turned down: so was what it would draw at full
}

// A score2 song's picture (src/paradeplay.h) comes whole: worked out once for the frame's own
// instant and written to the frame in one go, not asked pixel by pixel and not blurred. Not while
// the show effect fades in or out against another effect: then it is painted like any other.
static bool showsWhole() { return look.cur == &SHOWFX && look.mix >= 1 && !look.test && !look.swell && parade::fxWhole(); }

// A short stick: one picture, the clock read as it always was. Exactly the 0.9.7 frame.
static void drawEffect(float dt) {
  look.centre = 0;
  prepEffect(dt, nullptr);
  wholeShown = showsWhole();
  effectFull = wholeShown ? parade::fxFill(look.c.t, count, look.gain, frame) : compose::paintEffect(look, 0, count, frame);
  frameGain = look.gain;
}
static void drawCue() { prepCue(nullptr, 0); compose::paintCue(look, 0, count, frame); }
static void drawComet(float dt) { prepComet(dt, nullptr); compose::paintComet(look, 0, count, frame); }

// A long stick: the frame for the moment the strip will show it, `centre` seconds after `refMs`,
// blurred over one frame period. Fewer pictures when they would take too long to paint.
static void drawBlurred(float dt, uint32_t refMs, float centre) {
  uint32_t t0 = micros();
  uint32_t ownMs = refMs + (uint32_t)lroundf(centre * 1000);
  look.centre = centre;
  prepEffect(dt, &refMs);
  prepCue(&refMs, centre);
  prepComet(dt, &ownMs);
  // The pictures must be painted while the frame before is sent, with room to spare: a frame
  // that is late lowers the frame rate, which is worse than less blur. A crossfade paints two
  // effects a picture, so it costs twice as much; K is chosen for this frame before painting.
  const float budget = min(22000.0f, sendUs * 0.75f);
  const int calls = look.mix < 1 ? 2 : 1;
  uint32_t ms = millis();
  // A new effect, or a fade starting or ending: what one picture costs is not known yet. This frame
  // paints one picture and measures it; from the next K climbs a step a frame while it fits, so it
  // settles within a few frames instead of waiting for the old effect's figure to wear off.
  const fx::Effect* fading = look.mix < 1 ? look.prev : nullptr;
  const bool fresh = look.cur != costCur || fading != costPrev;
  if (fresh) {
    blurK = 1;
    blurHeldAt = 0;
    blurFailK = 0;
  } else {
    // Down at once when the pictures no longer fit, remembering the K that did not fit. Up a step
    // when the next K would fit with room to spare, but not back to a K that failed for a while:
    // the cost a picture is measured at a lower K leaves out some of what a higher one adds, so an
    // effect near the limit would otherwise go up and down every few seconds.
    while (blurK > 1 && pictureUs * blurK * calls > budget) { blurFailK = blurK; blurFailAt = ms; blurK--; blurHeldAt = ms | 1; }
    const bool failedHere = blurFailK && blurK + 1 >= blurFailK && ms - blurFailAt < 20000u;
    if (blurK < compose::MAX_BLUR && pictureUs * (blurK + 1) * calls < budget * 0.8f && !failedHere &&
        ms - blurHeldAt > (blurHeldAt ? 2000u : 0u)) { blurK++; blurHeldAt = 0; }
  }
  // line-up colours stand still: one picture is enough
  int K = (look.test || !acc) ? 1 : blurK;
  float window = constrain(periodUs, 15000.0f, 60000.0f) / 1e6f;
  wholeShown = showsWhole();
  if (wholeShown) {
    // the whole picture at the frame's own instant, then the cue and the comet over it as in compose::paint
    K = 1;
    effectFull = parade::fxFill(look.c.t + look.centre * look.sharedRate, count, look.gain, frame);
    compose::paintCue(look, look.centre, count, frame);
    compose::paintComet(look, look.centre, count, frame);
  } else {
    effectFull = compose::render(look, K, window, count, frame, acc);
  }
  frameGain = look.gain;
  // What one picture of one effect cost: taken as it is when fresh, then up at once, down over a few
  // frames. Up only on what two frames in a row cost: a single frame slowed by something else on
  // this core (the web server, the radio) says nothing about the effect.
  float one = (uint32_t)(micros() - t0) / (float)(K * calls);
  const float seen = fresh ? one : min(one, lastOneUs);
  lastOneUs = one;
  if (fresh) { pictureUs = one; costCur = look.cur; costPrev = fading; }
  else pictureUs = seen > pictureUs ? seen : pictureUs + (seen - pictureUs) * 0.2f;
}

// A soft-edged lump of light: 1 at the middle, 0 at the given half-width and beyond.
static float lump(float d, float half) {
  d = fabsf(d) / half;
  if (d >= 1) return 0;
  float c = 0.5f + 0.5f * cosf(d * 3.14159265f);
  return c * c;
}

// The bottom tenth of the stick with a soft top edge: where the Wi-Fi signs are drawn.
static float foot(int i) {
  float x = (i + 0.5f) / count;
  return x < 0.07f ? 1.0f : x < 0.13f ? (0.13f - x) / 0.06f : 0.0f;
}

// Level lines (src/level.h) in place of the effect while the app's Align screen asks for them.
// A stick a lighting desk owns shows only the desk.
static bool levelShown(uint32_t now) {
  if (dmx::owned()) return false;
  state::lock();
  if (state::levelUntil && (int32_t)(state::levelUntil - now) <= 0) state::levelUntil = 0;
  const bool on = state::levelUntil != 0;
  const level::Lines lines = state::levelLines;
  const model::Body body = state::me.body();
  state::unlock();
  if (on) level::paint(lines, body, count, frame);
  return on;
}

static void drawStatus() {
  if (status == SETUP) {
    // waiting to be given a Wi-Fi: a soft yellow light walks up the stick over a faint glow
    float head = fmodf(clock_s * 0.3f, 1.4f) - 0.2f;
    for (int i = 0; i < count; i++) {
      float v = 0.02f + 0.5f * lump(head - (i + 0.5f) / count, 0.2f);
      frame[i * 3] = v; frame[i * 3 + 1] = v * 0.78f; frame[i * 3 + 2] = v * 0.02f;
    }
  } else if (status == JOINING) {
    // looking for the Wi-Fi: the bottom tenth breathes cyan
    float v = 0.1f + 0.26f * (0.5f - 0.5f * cosf(clock_s * 2.6f));
    for (int i = 0; i < count; i++) { float f = v * foot(i); frame[i * 3] = 0; frame[i * 3 + 1] = f * 0.75f; frame[i * 3 + 2] = f; }
  }
}

// "That did not work": the bottom tenth pulses red twice. Shown when the saved Wi-Fi could not be
// joined and when an update failed.
static void drawFailed(float dt) {
  failLeft -= dt;
  float e = FAIL_S - failLeft;
  float v = e < 1.6f ? 0.55f * (0.5f - 0.5f * cosf(e / 0.8f * 6.2831853f)) : 0.0f;
  for (int i = 0; i < count; i++) { float f = v * foot(i); frame[i * 3] = f; frame[i * 3 + 1] = f * 0.04f; frame[i * 3 + 2] = f * 0.06f; }
}

// The Boot button is being held: a red bar climbs for ten seconds, then the whole stick pulses
// red. Letting go before the top does nothing.
static void drawHold() {
  if (hold >= 1) { float v = 0.3f + 0.25f * (0.5f - 0.5f * cosf(clock_s * 6.0f)); fill(v, 0, 0); return; }
  for (int i = 0; i < count; i++) {
    float x = (i + 0.5f) / count;
    float v = (x < hold ? 0.3f : 0.0f) + 0.3f * lump(x - hold, 0.05f);
    frame[i * 3] = v; frame[i * 3 + 1] = 0; frame[i * 3 + 2] = 0;
  }
}

// The stick is being linked to its owner's account (account.h): three colors, bottom to top, with a
// dark gap between them. Only someone who can see the stick is meant to know them, so while they
// show, what the strip was sent is not noted for /api/system (probe()).
static bool hush = false;
static void drawColors(const uint8_t code[3]) {
  static const float RGB[6][3] = {{0.75f, 0, 0}, {0.7f, 0.5f, 0}, {0, 0.7f, 0}, {0, 0.05f, 0.8f}, {0.75f, 0, 0.45f}, {0.55f, 0.55f, 0.55f}};
  for (int i = 0; i < count; i++) {
    float x = (i + 0.5f) / count * 3;
    int band = min(2, (int)x);
    float in = x - band;
    const float* c = RGB[code[band] % 6];
    float v = in < 0.06f || in > 0.94f ? 0.0f : 1.0f;
    frame[i * 3] = c[0] * v; frame[i * 3 + 1] = c[1] * v; frame[i * 3 + 2] = c[2] * v;
  }
}

// Scales the frame down if showing it would draw more than the power supply can give.
static float currentLimit() {
  state::lock();
  float supply = state::supplyMa;
  state::unlock();
  float sum = 0;
  for (int i = 0; i < count * 3; i++) { float v = compose::fit(frame[i]); sum += v * v; }
  sum = compose::fullDemand(sum, effectFull, frameGain);   // the limit as at full brightness (0.9.13)
  float need = sum * MA_PER_CHANNEL + count * MA_IDLE_PER_LED + MA_CONTROLLER;
  float budget = supply - count * MA_IDLE_PER_LED - MA_CONTROLLER;
  float limit = need <= supply || budget <= 0 ? (budget <= 0 ? 0.0f : 1.0f) : budget / (sum * MA_PER_CHANNEL);
  // A hero (blinders above all) can take a stick from little to all its supply gives in one
  // frame, and two sticks share a power bank. While one runs, the LEDs' current may rise by a
  // third of what the supply leaves them a frame: full within 60 ms, never a step of amps. It
  // only ever lowers the limit, and without a hero nothing changes.
  static float lastLedMa = 0;
  float ledMa = sum * MA_PER_CHANNEL * limit;
  if (heroSoft && budget > 0 && ledMa > lastLedMa + budget / 3) {
    ledMa = lastLedMa + budget / 3;
    limit = ledMa / (sum * MA_PER_CHANNEL);
  }
  lastLedMa = ledMa;
  return limit;
}

// A colour value as the byte the LED is sent. Between two steps the LED is given the lower one on
// some frames and the upper one on others, in a cycle of four frames that starts at a different
// point for each LED and colour, so a slow fade has no visible steps. Below step 24 one step is too
// large a share of the light to switch without flicker (the cycle is about 7 a second at a long
// stick's 28 frames), so those values are rounded.
static const int DITHER_FROM = 24;
static uint32_t frameNo = 0;
static inline uint8_t toByte(float v, uint32_t phase) {
  static const float THRESH[4] = {0.125f, 0.625f, 0.375f, 0.875f};
  if (v >= 255) return 255;
  int lo = (int)v;
  float fr = v - lo;
  if (!longStick) return (uint8_t)(v + 0.5f);
  if (lo >= DITHER_FROM) return (uint8_t)(fr > THRESH[(frameNo + phase) & 3] ? lo + 1 : lo);
  return (uint8_t)(fr >= 0.5f ? lo + 1 : lo);
}

// The current limit drops at once when a frame needs it, and comes back over about a third of a
// second, so one bright thing passing does not make the whole strip jump.
static float limitNow = 1;
static uint32_t limitAt = 0;
uint32_t mended() { return compose::mended(); }

static void show(bool steady = false) {
  state::lock();
  bool bottomFirst = state::me.startsAtBottom;
  state::unlock();
  compose::mend(frame, count * 3);   // whatever drew this frame (src/compose.h, "the guard before the LEDs")
  float need = currentLimit();
  if (!compose::meant(need)) need = 0;   // a limit that is not a number dims to nothing, never to full
  uint32_t ms = millis();
  float since = min(0.1f, (ms - limitAt) / 1000.0f);
  limitAt = ms;
  if (need <= limitNow || !longStick) limitNow = need;
  else limitNow += (need - limitNow) * min(1.0f, since * 3.0f);
  float limit = limitNow;
  frameNo++;
  float sr = 0, sg = 0, sb = 0, top = 0;
  for (int i = 0; i < count; i++) {
    // gamma 2: LEDs are linear, eyes are not
    float r = compose::fit(frame[i * 3]), g = compose::fit(frame[i * 3 + 1]), b = compose::fit(frame[i * 3 + 2]);
    int px = bottomFirst ? i : count - 1 - i;
    sr += r * r * limit; sg += g * g * limit; sb += b * b * limit; top = max(top, max(r, max(g, b)) * limit);
    uint32_t ph = ((uint32_t)i * 2654435761u) >> 30;
    // At the lower OTA frame rate a four-frame dither can look like a flicker.
    if (steady) strip.setPixelColor(px, (uint8_t)(r*r*limit*255+0.5f), (uint8_t)(g*g*limit*255+0.5f), (uint8_t)(b*b*limit*255+0.5f));
    else strip.setPixelColor(px, toByte(r * r * limit * 255, ph), toByte(g * g * limit * 255, ph + 1), toByte(b * b * limit * 255, ph + 2));
  }
  if (!hush) {
    probe_[0] = sr / count; probe_[1] = sg / count; probe_[2] = sb / count; probe_[3] = top; probe_[4] = limit;
    if (probe_[0] + probe_[1] + probe_[2] > peakSum_) { peakSum_ = probe_[0] + probe_[1] + probe_[2]; memcpy(peak_, probe_, sizeof(peak_)); }
  }
  const bool dark = !(top > 0);
  if (dark && stripDark && ms - darkAt < DARK_EVERY_MS) return;   // dark already, and told so lately
  send();
  stripDark = dark;
  if (dark) darkAt = ms;
}

// Live frames from a computer (src/livestream.cpp). While they arrive they replace the effect, its colour
// and brightness, and are shown as soon as one comes rather than on the 20 ms beat. The current limit
// still applies. The Boot button, a firmware update and counting the LEDs still show over them.
// When the frames stop, the effect carries on from the shared clock as if nothing had happened.
static const uint32_t STREAM_GAP_MS = 8;        // never more than 125 strip updates a second
static uint32_t streamShownAt = 0;
// A live frame or a game's picture as bytes. Only one of the two is ever shown, so they share it.
static uint8_t px[model::MAX_LEDS * 3];
static bool showStream(uint32_t now, bool updating) {
  stream::poll(now);
  if (!stream::active() || dmx::owned() || hold > 0 || updating || countN > 0 || countLen) return false;
  if (now - streamShownAt < STREAM_GAP_MS) return true;
  if (sending) return true;                      // the frame before is still going out; the newest waits
  frames::Packet p;
  if (!stream::takeFresh(&p)) return true;
  streamShownAt = now;
  lastFrame = now;
  state::lock();
  bool bottomFirst = state::me.startsAtBottom;
  uint16_t supply = state::supplyMa;
  state::unlock();
  frames::place(p, count, bottomFirst, px);      // r, g, b in strip order
  float limit = frames::limit(px, count, supply);
  float sr = 0, sg = 0, sb = 0, top = 0;
  for (int i = 0; i < count; i++) {
    uint8_t r = px[i * 3], g = px[i * 3 + 1], b = px[i * 3 + 2];
    if (limit < 1) { r = (uint8_t)(r * limit + 0.5f); g = (uint8_t)(g * limit + 0.5f); b = (uint8_t)(b * limit + 0.5f); }
    strip.setPixelColor(i, r, g, b);
    sr += r; sg += g; sb += b; top = max(top, (float)max(r, max(g, b)));
  }
  probe_[0] = sr / count / 255; probe_[1] = sg / count / 255; probe_[2] = sb / count / 255; probe_[3] = top / 255; probe_[4] = limit;
  if (probe_[0] + probe_[1] + probe_[2] > peakSum_) { peakSum_ = probe_[0] + probe_[1] + probe_[2]; memcpy(peak_, probe_, sizeof(peak_)); }
  // In the background on every stick: only six packets wait at the port, so the loop has to be back
  // there soon. A stick of 597 LEDs would stand still for 18 ms here.
  send(true);
  stripDark = false;
  return true;
}

// A game on the sticks (src/gameplay.cpp): this stick draws the lane the host stick sends it, as
// each one comes (fifty a second). It replaces the effect as live frames do, and the same things
// still show over it. When the lanes stop, the effect carries on.
static bool showGame(uint32_t now, bool updating) {
  gameplay::poll(now);
  if (!gameplay::active() || dmx::owned() || hold > 0 || updating || countN > 0 || countLen) return false;
  if (now - streamShownAt < STREAM_GAP_MS) return true;
  if (sending) return true;
  gamecore::Lane lane;
  if (!gameplay::takeFresh(&lane)) return true;
  streamShownAt = now;
  lastFrame = now;
  state::lock();
  bool bottomFirst = state::me.startsAtBottom;
  uint16_t supply = state::supplyMa;
  state::unlock();
  // Drawn in the effects' own frame, which is worked out afresh when the game is over: a canvas of
  // its own held 14 KB for ever, on sticks that need it for their pages.
  gamecore::Canvas s = {frame, count, gamecore::budgetBytes(count, supply), 50};
  gamecore::clear(s);
  gamecore::draw(lane, s);
  gamecore::finish(s, px);                       // r, g, b; pixel 0 at the floor
  float limit = frames::limit(px, count, supply);
  float sr = 0, sg = 0, sb = 0, top = 0;
  for (int i = 0; i < count; i++) {
    int k = (bottomFirst ? i : count - 1 - i) * 3;
    uint8_t r = px[k], g = px[k + 1], b = px[k + 2];
    if (limit < 1) { r = (uint8_t)(r * limit + 0.5f); g = (uint8_t)(g * limit + 0.5f); b = (uint8_t)(b * limit + 0.5f); }
    strip.setPixelColor(i, r, g, b);
    sr += r; sg += g; sb += b; top = max(top, (float)max(r, max(g, b)));
  }
  probe_[0] = sr / count / 255; probe_[1] = sg / count / 255; probe_[2] = sb / count / 255; probe_[3] = top / 255; probe_[4] = limit;
  if (probe_[0] + probe_[1] + probe_[2] > peakSum_) { peakSum_ = probe_[0] + probe_[1] + probe_[2]; memcpy(peak_, probe_, sizeof(peak_)); }
  send();
  stripDark = false;
  return true;
}

// Only reads the strip's bytes: a frame half written or on its way out does not matter to a count
// made four times a second over months. Called from the main loop, like all that resizes the strip.
fleet::Drive drive() {
  state::lock();
  const bool bottomFirst = state::me.startsAtBottom;
  const float supply = state::supplyMa;
  state::unlock();
  const int n = min(count, (int)strip.numPixels());
  return fleet::measure(strip.getPixels(), n, bottomFirst, supply - n * MA_IDLE_PER_LED - MA_CONTROLLER, MA_PER_CHANNEL);
}

void probe(float out[5], bool brightest) { memcpy(out, brightest ? peak_ : probe_, sizeof(probe_)); if (brightest) peakSum_ = 0; }

static bool ready = false;                      // a frame is worked out and waits for the strip to be free

void loop() {
  uint32_t now = millis();
  if (now - rateAt >= 1000) {
    rate_ = sentCount * 1000.0f / (now - rateAt);
    sentCount = 0;
    rateAt = now;
  }
  dmx::poll(now);
  const pearl::Transfer update = readTransfer();
  const bool updating = update.phase != pearl::Transfer::IDLE;
  if (showGame(now, updating)) { ready = false; return; }
  if (showStream(now, updating)) { ready = false; return; }
  if (updating && !dmx::owned() && hold <= 0 && countN <= 0 && !countLen) {
    // Do not send a queued scene over the first frame, or touch in-flight pixels.
    ready = false;
    const uint32_t sampleAt = millis();  // after the snapshot, including a concurrent completion
    if (!sending && motion.draw(update, sampleAt, count, frame)) {
      lastFrame = sampleAt;
      effectFull = 0;
      heroSoft = false;
      show(true);  // keep the normal direction, gamma and current limiter
    }
    return;
  }
  if (ready) {
    if (sending) return;
    ready = false;
    show();
    return;
  }
  if (now - lastFrame < FRAME_MS) return;
  float dt = min(0.1f, (now - lastFrame) / 1000.0f);
  lastFrame = now;
  // A long stick draws a frame while the one before is still being sent, so the strip shows it
  // about two sends from now. It is drawn for that moment: the next send starts when this one
  // ends (or when the frame is worked out, if that is later), and the strip shows the frame when
  // that send ends. Times are in microseconds, so movement is not held to whole milliseconds, and
  // dt is the time between the moments two frames are shown.
  uint32_t refMs = now;
  float centre = 0;
  if (longStick) {
    int64_t us = esp_timer_get_time();
    uint32_t took = sendTook;
    if (took && took < 100000) sendUs += ((float)took - sendUs) * 0.1f;
    int64_t start = us + (int64_t)drawUs;
    if (sentAt && us - sentAt < 200000) start = max(start, sentAt + (int64_t)periodUs);
    int64_t shownAt = start + (int64_t)sendUs;
    static int64_t lastShownAt = 0;
    if (shownAt < lastShownAt) shownAt = lastShownAt;   // never back in time
    dt = lastShownAt ? min(0.1f, (shownAt - lastShownAt) / 1e6f) : dt;
    lastShownAt = shownAt;
    int64_t msUs = us / 1000;                     // millis(), from the same reading
    refMs = (uint32_t)msUs;
    centre = (shownAt - msUs * 1000) / 1e6f;
  }
  clock_s += dt;
  uint32_t drawStart = micros();

  // Counting the LEDs: a dim line from the start of the strip to the count being tried, a short
  // blue run before its end and a green light on the last one. LEDs are numbered from the end
  // the data goes in, whichever way up the strip is. Stops by itself 10 s after the last message.
  int n = countN;
  if (n > 0 && now - countAt > 10000) countN = n = 0;
  if (n > 0) {
    waitSent();
    int want = min(model::MAX_LEDS, ((n + 40) / 100 + 1) * 100);
    if (want > countLen) { strip.updateLength(want); countLen = want; }
    strip.clear();
    for (int i = 0; i < n - 1; i++) strip.setPixelColor(i, 5, 4, 2);
    for (int k = 1; k <= 4; k++) if (n - 1 - k >= 0) strip.setPixelColor(n - 1 - k, 0, 0, 12 + (4 - k) * 14);
    strip.setPixelColor(n - 1, 0, 255, 60);
    transmit();
    stripDark = false;
    return;
  }
  if (countLen) { waitSent(); strip.clear(); transmit(); resize(); }   // put out anything lit past the saved count

  effectFull = 0;                               // set again below when an effect is drawn
  heroSoft = false;                             // and this when a hero is
  uint8_t linkColors[3];
  hush = hold <= 0 && account::colors(linkColors);
  if (hold > 0) {
    drawHold();
  } else if (hush) {
    drawColors(linkColors);
  } else if (failLeft > 0 && !dmx::owned()) {
    drawFailed(dt);
  } else if (status != RUNNING && !playsWithoutWifi() && !dmx::owned()) {
    drawStatus();
  } else if (levelShown(now)) {
    // drawn above: level lines, in place of the effect
  } else if (identifyLeft > 0) {
    // three flashes, 1.5 a second: slow enough to be safe for everyone
    identifyLeft -= dt;
    float v = fmodf((3.0f - identifyLeft) * 1.5f, 1.0f) < 0.5f ? 1.0f : 0.04f;
    fill(v, v * 0.95f, v * 0.8f);
  } else if (longStick) {
    drawBlurred(dt, refMs, centre);
    drawHero(refMs + (uint32_t)lroundf(centre * 1000));
  } else {
    drawEffect(dt);
    drawCue();
    drawComet(dt);
    drawHero(now);
  }
  drawUs += ((float)(uint32_t)(micros() - drawStart) - drawUs) * 0.1f;
  // the frame before may still be going out: this one is sent as soon as the strip is free
  if (sending) { ready = true; return; }
  show();
}

}  // namespace lights
