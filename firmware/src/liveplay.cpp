#include "liveplay.h"

#include <Arduino.h>

#include "livewire.h"
#include "state.h"

namespace liveshow {

static ear::Ear* hearing = nullptr;        // made the first time the microphone delivers: about 30 kB
static live::Director* director = nullptr;
static livewire::Wire wire;                // what the group draws from (lock)
static uint32_t wireAt = 0;                // millis() it was last set
// what the listening stick has to pass on, set in heard(), sent in loop()
static livewire::Wire outbox;
static bool sendShow = false, sendKick = false;
static uint32_t lastSeq = 0, lastBeat = 0;
static bool lastDark = false;

bool known(const char* effectId) { return livewire::known(effectId); }

void heard(const float* block) {
  if (!hearing) { hearing = new ear::Ear(); director = new live::Director(); }
  hearing->hear(block);
  director->heard(*hearing);
  const live::Show& s = director->show();
  const uint32_t now = millis();
  state::lock();
  const uint32_t clock = state::sticks.clock(now);
  state::unlock();
  // the block just heard ended now: other blocks are 8 ms apart from it
  const float blocksNow = (float)hearing->blocks();
  const bool kick = hearing->kickNow();
  if (kick) { outbox.kickClock = clock; outbox.kick = s.feel.kick; }
  const live::LiveCue& newest = s.hasNext ? s.next : s.cur;
  const bool news = s.beat != lastBeat || newest.seq != lastSeq || s.dark != lastDark;
  if (news) {
    lastBeat = s.beat; lastSeq = newest.seq; lastDark = s.dark;
    outbox.valid = true;
    outbox.cur = s.cur; outbox.next = s.next; outbox.hasNext = s.hasNext; outbox.dark = s.dark;
    outbox.beat = s.beat;
    outbox.beatClock = clock + (uint32_t)(int32_t)lroundf((s.beatBlock - blocksNow) * 8.0f);
    outbox.periodMs = s.period * 8.0f;
    outbox.bass = s.feel.bass; outbox.high = s.feel.high; outbox.loud = s.feel.loud; outbox.cls = s.cls;
    outbox.drive = s.drive; outbox.detail = s.detail; outbox.rate = s.rate; outbox.runQ = s.runQ;
    sendShow = true;
  } else if (kick) sendKick = true;
  if (news || kick) {
    state::lock();
    wire = outbox; wireAt = now;
    state::unlock();
  }
}

void loop() {
  if (!sendShow && !sendKick) return;
  JsonDocument doc;
  JsonObject m = doc.to<JsonObject>();
  if (sendShow) livewire::toJson(outbox, m);
  else { m["t"] = "lk"; m["c"] = outbox.kickClock; m["l"] = outbox.kick; }
  sendShow = sendKick = false;
  state::lock();
  state::sticks.sendCommand(doc.as<JsonObjectConst>(), millis());
  state::unlock();
}

void fromStick(JsonObjectConst m) {
  const char* t = m["t"] | "";
  if (!strcmp(t, "lk")) { if (wire.valid) livewire::kickIn(m, wire); return; }
  if (livewire::fromJson(m, wire)) wireAt = millis();
}

// ---------- drawing ----------
static live::Show shown;
static float shownBlock = 0, shownLevel = 0;
static int shownPos = 1, shownN = 1;
static parade::ShowFrame frame;
static bool standalone = false;

bool select(const char* effectId, uint32_t atMs, bool hasColor, const float rgb[3], float seconds, bool mic, int participants, float place) {
  const bool isLive = livewire::isLive(effectId);
  const livewire::Entry* e = isLive ? nullptr : livewire::entry(effectId);
  if (!isLive && !e) return false;
  const uint32_t clock = state::sticks.clock(atMs);
  const bool fresh = wire.valid && mic && (uint32_t)(millis() - wireAt) < 4000;      // the listening stick is heard
  standalone = !isLive;
  shownN = max(1, participants);
  shownPos = (int)floorf(place * (shownN - 1) + 0.5f) + 1;
  if (isLive && fresh) {
    livewire::showAt(wire, clock, shown, &shownBlock);
    return true;
  }
  // a held effect; "live" with nothing heard yet holds a slow wash
  static const livewire::Entry WAITING = {"live", "Live", {parade::WASH, 16, 128, 0, parade::FX_SPARKLE}};
  if (!e) e = &WAITING;
  uint8_t A[3], B[3];
  livewire::colours(hasColor, rgb, A, B);
  shown = live::Show();
  if (fresh) {
    livewire::showAt(wire, clock, shown, &shownBlock);
    shown.dark = false;
  } else {
    // no music: two beats a second of the shared effect time (which the scene's speed already scales)
    shown.beat = (uint32_t)(seconds * 2.0f); shown.beatBlock = shown.beat * 62.5f; shown.period = 62.5f;
    shownBlock = seconds * 125.0f;
    shown.feel.beatMs = 500;
    const float into = fmodf(seconds * 2.0f, 1.0f);
    shown.feel.kickAge = (int32_t)(into * 500);
  }
  shown.hasNext = false;
  livewire::heldCue(*e, A, B, live::beatQ(shown, shownBlock), shown.cur);
  return true;
}

void fxPrep(int pixels) { shownLevel = live::prep(shown, shownBlock, shownPos, shownN, pixels, frame, standalone); }

void fxPixel(int i, int n, float out[3]) {
  parade::showPixel(frame, i, n, out);
  out[0] *= shownLevel; out[1] *= shownLevel; out[2] *= shownLevel;
}

void json(JsonObject o) {
  o["hearing"] = hearing != nullptr;
  if (hearing) { o["bpm"] = hearing->bpm(); o["sure"] = hearing->sure(); o["locked"] = hearing->locked(); o["coasting"] = hearing->coasting(); }
  if (director) { o["class"] = director->cls(); o["drops"] = director->drops(); o["building"] = director->building(); }
  state::lock();
  o["valid"] = wire.valid; o["beat"] = wire.beat; o["cue"] = wire.cur.cue.effect; o["age"] = (uint32_t)(millis() - wireAt);
  state::unlock();
}

}  // namespace liveshow
