#include "liveplay.h"

#include <Arduino.h>

#include "dj.h"
#include "livewire.h"
#include "state.h"

namespace liveshow {

static ear::Ear* hearing = nullptr;        // made the first time the microphone delivers: about 30 kB
static dj::Director* director = nullptr;
static livewire::Wire wire;                // what the group draws from (lock)
static uint32_t wireAt = 0;                // millis() it was last set
// what the listening stick has to pass on, set in heard(), sent in loop()
static livewire::Wire outbox;
static bool sendShow = false, sendKick = false;
static uint32_t lastSeq = 0, lastBeat = 0;
static bool lastDark = false;
// the kicks, claps and hats Auto DJ's looks answer (lock): on the listening stick as they are
// heard, on the others as its messages come
static livewire::Hits hits[livewire::HIT_KINDS];
static uint16_t counts[livewire::HIT_KINDS] = {0, 0, 0};
static uint32_t lastClap = 0, lastHat = 0, lastCur = 0;
struct Pending { uint8_t kind, level; uint16_t n; uint32_t clock; };
static Pending pend[4];                    // claps and hats heard and not yet passed on (lock)
static int pendN = 0;

bool known(const char* effectId) { return livewire::known(effectId); }

void heard(const float* block) {
  if (!hearing) { hearing = new ear::Ear(); director = new dj::Director((int)(esp_random() % 36)); }
  hearing->hear(block);
  director->heard(*hearing);
  const live::Show& s = director->show();
  const uint32_t now = millis();
  state::lock();
  const uint32_t clock = state::sticks.clock(now);
  state::unlock();
  // the block just heard ended now: other blocks are 8 ms apart from it
  const float blocksNow = (float)hearing->blocks();
  const uint32_t blocks = hearing->blocks();
  const bool kick = hearing->kickNow();
  if (kick) { outbox.kickClock = clock; outbox.kick = s.feel.kick; outbox.kickN = ++counts[livewire::HIT_KICK]; }
  // a clap or a snare is a sharp rise in the middle part, a hat one in the high part
  int extra = -1;
  if (hearing->rose(1) > 0.22f && blocks - lastClap > 22) { lastClap = blocks; extra = livewire::HIT_CLAP; }
  else if (hearing->rose(2) > 0.08f && blocks - lastHat > 22) { lastHat = blocks; extra = livewire::HIT_HAT; }
  uint8_t extraLevel = 255;
  if (extra == livewire::HIT_CLAP) { const float r = hearing->rose(1); extraLevel = (uint8_t)(255 * (r > 0.6f ? 1.0f : 0.55f + 0.75f * r)); }
  if (s.cur.seq != lastCur) { lastCur = s.cur.seq; if (s.cur.cue.set & parade::FX_HIT) { outbox.flashed = true; outbox.flashClock = clock; } }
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
    outbox.looks = true;
    outbox.scene = (uint8_t)director->scene(); outbox.tier = (uint8_t)director->tier(); outbox.land = director->landed();
    outbox.family = (uint8_t)director->lookFamily(djlooks::FAMILY_COUNT); outbox.var = (uint8_t)(director->phraseNo() % 6);
    outbox.anchor = director->phraseAt();
    for (int j = 0; j < 3; j++) { outbox.A[j] = director->colA()[j]; outbox.B[j] = director->colB()[j]; }
    sendShow = true;
  } else if (kick) sendKick = true;
  if (news || kick || extra >= 0) {
    state::lock();
    wire = outbox; wireAt = now;
    if (kick) hits[livewire::HIT_KICK].push(clock, outbox.kick, outbox.kickN);
    if (extra >= 0) {
      hits[extra].push(clock, extraLevel, ++counts[extra]);
      if (pendN < 4) { pend[pendN].kind = (uint8_t)extra; pend[pendN].clock = clock; pend[pendN].level = extraLevel; pend[pendN].n = counts[extra]; pendN++; }
    }
    state::unlock();
  }
}

void loop() {
  if (!sendShow && !sendKick && !pendN) return;
  // what waits is taken under the lock; the messages are made without it
  state::lock();
  Pending out[4];
  const int n = pendN;
  for (int i = 0; i < n; i++) out[i] = pend[i];
  pendN = 0;
  const bool show = sendShow, kick = sendKick;
  sendShow = sendKick = false;
  const livewire::Wire w = outbox;
  state::unlock();
  if (show || kick) {
    JsonDocument doc;
    JsonObject m = doc.to<JsonObject>();
    if (show) livewire::toJson(w, m);
    else { m["t"] = "lk"; m["c"] = w.kickClock; m["l"] = w.kick; m["n"] = w.kickN; }
    state::lock();
    state::sticks.sendCommand(doc.as<JsonObjectConst>(), millis());
    state::unlock();
  }
  for (int i = 0; i < n; i++) {
    JsonDocument doc;
    JsonObject m = doc.to<JsonObject>();
    m["t"] = "le"; m["k"] = out[i].kind; m["c"] = out[i].clock; m["l"] = out[i].level; m["n"] = out[i].n;
    state::lock();
    state::sticks.sendCommand(doc.as<JsonObjectConst>(), millis());
    state::unlock();
  }
}

void fromStick(JsonObjectConst m) {
  const char* t = m["t"] | "";
  if (!strcmp(t, "le")) {
    const int k = m["k"] | -1;
    if (k == livewire::HIT_CLAP || k == livewire::HIT_HAT) hits[k].push(m["c"] | 0u, (uint8_t)(m["l"] | 255), (uint16_t)(m["n"] | 0));
    return;
  }
  const uint16_t before = wire.kickN;
  if (!strcmp(t, "lk")) { if (wire.valid) livewire::kickIn(m, wire); }
  else if (livewire::fromJson(m, wire)) wireAt = millis();
  else return;
  if (wire.looks && wire.kickN != before) hits[livewire::HIT_KICK].push(wire.kickClock, wire.kick, wire.kickN);
}

// ---------- drawing ----------
static live::Show shown;
static float shownBlock = 0, shownLevel = 0;
static int shownPos = 1, shownN = 1;
static parade::ShowFrame frame;
static bool standalone = false;
static bool looksOn = false;               // the frame is Auto DJ's own looks, not a cue
static djlooks::Stage stage;
static djlooks::Frame looksFrame;

bool select(const char* effectId, uint32_t atMs, bool hasColor, const float rgb[3], float seconds, bool mic, int participants, float place) {
  const bool isLive = livewire::isLive(effectId);
  const livewire::Entry* e = isLive ? nullptr : livewire::entry(effectId);
  if (!isLive && !e) return false;
  const uint32_t clock = state::sticks.clock(atMs);
  const bool fresh = wire.valid && mic && (uint32_t)(millis() - wireAt) < 4000;      // the listening stick is heard
  standalone = !isLive;
  shownN = max(1, participants);
  shownPos = (int)floorf(place * (shownN - 1) + 0.5f) + 1;
  looksOn = isLive && fresh && wire.looks;
  if (looksOn) { livewire::stageAt(wire, hits, clock, stage); return true; }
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

void fxPrep(int pixels) {
  if (looksOn) djlooks::prep(stage, shownPos - 1, shownN, pixels, looksFrame);
  else shownLevel = live::prep(shown, shownBlock, shownPos, shownN, pixels, frame, standalone);
}

void fxPixel(int i, int n, float out[3]) {
  if (looksOn) { djlooks::pixel(looksFrame, i, out); return; }
  parade::showPixel(frame, i, n, out);
  out[0] *= shownLevel; out[1] *= shownLevel; out[2] *= shownLevel;
}

void json(JsonObject o) {
  o["hearing"] = hearing != nullptr;
  if (hearing) { o["bpm"] = hearing->bpm(); o["sure"] = hearing->sure(); o["locked"] = hearing->locked(); o["coasting"] = hearing->coasting(); }
  if (director) {
    o["class"] = director->show().cls; o["drops"] = director->drops();
    const djlooks::Family& f = djlooks::FAMILIES[director->lookFamily(djlooks::FAMILY_COUNT)];
    o["scene"] = director->scene(); o["size"] = director->landed() ? 3 : director->tier();
    o["family"] = f.name; o["look"] = f.v[director->phraseNo() % 6].name; o["phrase"] = director->phraseNo();
  }
  state::lock();
  o["looks"] = wire.looks; o["kicks"] = wire.kickN; o["claps"] = hits[livewire::HIT_CLAP].have ? hits[livewire::HIT_CLAP].n[0] : 0; o["hats"] = hits[livewire::HIT_HAT].have ? hits[livewire::HIT_HAT].n[0] : 0;
  o["valid"] = wire.valid; o["beat"] = wire.beat; o["cue"] = wire.cur.cue.effect; o["age"] = (uint32_t)(millis() - wireAt);
  state::unlock();
}

}  // namespace liveshow
