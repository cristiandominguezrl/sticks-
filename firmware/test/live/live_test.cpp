// The music-driven show on a computer: the listening engine and the director on made-up music, the
// message between sticks, and every show effect drawn.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

#include "livewire.h"

static int checks = 0, bad = 0;
static void check(bool ok, const char* what) { checks++; if (!ok) { bad++; printf("FAILED: %s\n", what); } }

// Made-up dance music at `bpm`: a kick on every beat (a 55 Hz thump), a hat between beats, a pad.
// Bars are four beats. `kickOn(bar)` says whether a bar has its kick and bass.
static uint32_t rng = 12345;
static float noise() { rng = rng * 1664525u + 1013904223u; return ((rng >> 8) & 0xFFFF) / 32768.0f - 1.0f; }
template <typename F>
static std::vector<float> music(float bpm, int bars, F kickOn) {
  const int RATE = 16000;
  const double beat = 60.0 / bpm;
  std::vector<float> x((size_t)(bars * 4 * beat * RATE));
  for (size_t i = 0; i < x.size(); i++) {
    const double t = (double)i / RATE;
    const int b = (int)(t / beat), bar = b / 4;
    const double into = t - b * beat;
    float v = 0.05f * sinf(2 * M_PI * 440 * t) + 0.04f * sinf(2 * M_PI * 660 * t);          // the pad
    if (kickOn(bar)) {
      v += 0.7f * expf(-into * 18) * sinf(2 * M_PI * 55 * into);                               // the kick
      v += 0.18f * sinf(2 * M_PI * 82 * t) * (into > 0.12 ? 1.0f : 0.0f);                      // a bass note after it
    }
    const double off = into - beat / 2;
    if (off >= 0) v += 0.12f * expf(-off * 60) * noise();                                      // the hat
    x[i] = v;
  }
  return x;
}

int main() {
  // 1. the engine and the director: 16 bars with the kick, 8 without, 16 with
  {
    const float bpm = 125;
    auto x = music(bpm, 40, [](int bar) { return bar < 16 || bar >= 24; });
    static ear::Ear e;
    static live::Director d;
    const double beatMs = 60000.0 / bpm;
    const double dropMs = 24 * 4 * beatMs;
    uint32_t dropsBefore = 0;
    double dropSeenMs = -1, worstOff = 0;
    int lockedAtBar = -1, calmSeen = 0, fullSeen = 0, cues = 0, tooClose = 0, heldCues = 0, swapsInCalm = 0;
    uint32_t lastSeq = 0, lastBeat = 0;
    double lastCueMs = -1e9;
    for (size_t at = 0; at + ear::BLOCK <= x.size(); at += ear::BLOCK) {
      e.hear(&x[at]);
      d.heard(e);
      const double ms = (double)e.blocks() * 8;
      const int bar = (int)(ms / (4 * beatMs));
      if (e.locked() && lockedAtBar < 0) lockedAtBar = bar;
      const live::Show& s = d.show();
      if (s.beat != lastBeat) {
        lastBeat = s.beat;
        // in the full parts, once settled, a beat falls on a kick
        if (e.locked() && ((bar >= 8 && bar < 15) || bar >= 28)) {
          double off = fmod(s.beatBlock * 8.0, beatMs);
          if (off > beatMs / 2) off -= beatMs;
          if (fabs(off) > worstOff) worstOff = fabs(off);
        }
      }
      if (bar >= 19 && bar < 23 && d.cls() <= live::C_CALM) calmSeen++;
      if (bar >= 10 && bar < 15 && d.cls() >= live::C_MID) fullSeen++;
      if (d.drops() != dropsBefore) { dropsBefore = d.drops(); if (ms > dropMs - 500 && dropSeenMs < 0) dropSeenMs = ms; }
      const live::LiveCue& c = s.hasNext ? s.next : s.cur;
      if (c.seq != lastSeq) {
        lastSeq = c.seq; cues++;
        if (d.cls() == live::C_CALM) { if (c.burn) heldCues++; else swapsInCalm++; }
        const double startMs = (c.startQ / 1024.0 - s.beat) * s.period * 8 + s.beatBlock * 8;
        if (startMs - lastCueMs < 1500 && bar > 2 && fabs(startMs - dropMs) > 2500) tooClose++;
        lastCueMs = startMs;
      }
    }
    check(lockedAtBar >= 0 && lockedAtBar <= 4, "the tempo is found within four bars");
    check(heldCues >= 1 && swapsInCalm == 0, "a stretch with no kick holds one look to its end");
    check(fabsf(e.bpm() - bpm) < 1.0f, "the tempo is 125 a minute");
    check(worstOff < 40, "in the full parts every beat is within 40 ms of a kick");
    check(fullSeen > 100, "with the kick the music is mid or high");
    check(calmSeen > 100, "without it, calm");
    check(dropSeenMs >= 0 && fabs(dropSeenMs - dropMs) < 120, "the kick's return is a drop, acted on within 120 ms");
    check(cues >= 12 && cues <= 60, "a look is held: 12 to 60 cues in 77 seconds");
    check(tooClose == 0, "no two cues within a second and a half, away from the drop");
    printf("  made-up music: locked in bar %d, %.1f a minute, worst beat %.0f ms off, drop seen %.0f ms after it, %d cues\n",
           lockedAtBar, e.bpm(), worstOff, dropSeenMs - dropMs, cues);

    // 2. the message between sticks
    livewire::Wire w;
    w.valid = true; w.cur = d.show().cur; w.next = d.show().cur; w.next.seq++; w.next.startQ += 8192; w.hasNext = true;
    w.beat = 4011; w.beatClock = 4000000123u; w.periodMs = 483.25f; w.kickClock = 4000000001u;
    w.kick = 200; w.bass = 180; w.high = 90; w.loud = 250; w.cls = 3; w.dark = true;
    w.drive = 201; w.detail = 2; w.rate = 1777; w.runQ = 123456; w.cur.burn = 1;
    JsonDocument doc;
    livewire::toJson(w, doc.to<JsonObject>());
    char text[1000];
    const size_t len = serializeJson(doc, text, sizeof(text));
    check(len > 0 && len < 600, "a show message is under 600 characters (the mesh carries 1,000)");
    JsonDocument back;
    deserializeJson(back, text);
    livewire::Wire r;
    check(livewire::fromJson(back.as<JsonObjectConst>(), r), "it is read back");
    check(r.beat == w.beat && r.beatClock == w.beatClock && fabsf(r.periodMs - w.periodMs) < 0.07f && r.kickClock == w.kickClock && r.dark && r.hasNext, "with its beat, clock and flags");
    check(!memcmp(&r.cur.cue, &w.cur.cue, sizeof(parade::Cue)) && r.cur.startQ == w.cur.startQ && r.cur.lenQ == w.cur.lenQ && r.next.seq == w.next.seq && r.next.startQ == w.next.startQ, "and its cues");
    check(r.kick == 200 && r.bass == 180 && r.high == 90 && r.loud == 250 && r.cls == 3, "and how the music feels");
    check(r.drive == 201 && r.detail == 2 && r.rate == 1777 && r.runQ == 123456 && r.cur.burn == 1, "and how far a held look has come");
    back["c"][1] = 200;
    check(!livewire::fromJson(back.as<JsonObjectConst>(), r), "a cue with an effect this firmware does not have is refused");
    // two sticks at the same shared-clock instant draw the same frame
    live::Show a, b2;
    float ba, bb;
    livewire::showAt(w, 4000000300u, a, &ba);
    livewire::showAt(r, 4000000300u, b2, &bb);
    w.dark = false; a.dark = false; b2.dark = false;
    parade::ShowFrame fa, fb;
    live::prep(a, ba, 2, 4, 60, fa);
    live::prep(b2, bb, 2, 4, 60, fb);
    float pa[3], pb[3];
    bool same = true;
    for (int i = 0; i < 60; i++) { parade::showPixel(fa, i, 60, pa); parade::showPixel(fb, i, 60, pb); if (memcmp(pa, pb, sizeof(pa))) same = false; }
    check(same, "the stick that got the message draws what the sender draws");
    // the clock wraps: a beat just before the wrap, drawn just after
    w.beatClock = 0xFFFFFF00u; w.kickClock = 0xFFFFFE00u;
    livewire::showAt(w, 0x00000040u, a, &ba);
    check(fabsf(ba - 0x140 / 8.0f) < 0.01f && a.feel.kickAge == 0x240, "the shared clock may wrap between a beat and the frame");
  }

  // 3. every show effect, held: light somewhere, nothing out of range, with and without music
  {
    const float rgb[3] = {0.1f, 0.4f, 1.0f};
    for (int i = 0; i < livewire::LIBRARY_COUNT; i++) {
      const livewire::Entry& en = livewire::LIBRARY[i];
      check(strlen(en.id) <= 11 && livewire::entry(en.id) == &en, "an effect id fits the scene's 11 characters and is found");
      double light = 0;
      bool inRange = true;
      for (int n : {1, 4, 8}) for (int pos = 1; pos <= n; pos++) for (int step = 0; step < 400; step++) {
        uint8_t A[3], B[3];
        livewire::colours(step % 3 != 0, rgb, A, B);
        live::Show s;
        const float seconds = step * 0.11f;
        s.beat = (uint32_t)(seconds * 2); s.beatBlock = s.beat * 62.5f; s.period = 62.5f;
        const float blk = seconds * 125.0f;
        if (step & 1) { s.feel.kickAge = step % 500; s.feel.bass = (uint8_t)(step * 7); s.feel.high = (uint8_t)(step * 13); s.feel.kick = 255; }
        livewire::heldCue(en, A, B, live::beatQ(s, blk), s.cur);
        parade::ShowFrame f;
        const float level = live::prep(s, blk, pos, n, 60, f);
        if (!(level >= 0 && level <= 1)) inRange = false;
        for (int p = 0; p < 60; p++) {
          float out[3];
          parade::showPixel(f, p, 60, out);
          for (int k = 0; k < 3; k++) { if (!(out[k] >= 0.0f && out[k] <= 1.0f)) inRange = false; light += out[k]; }
        }
      }
      char what[80];
      snprintf(what, sizeof(what), "%s gives light", en.id);
      check(light > 100, what);
      snprintf(what, sizeof(what), "%s stays between 0 and 1", en.id);
      check(inRange, what);
    }
    check(livewire::known("live") && livewire::known("s-helix") && !livewire::known("rainbow") && !livewire::known("s-nothing") && !livewire::known(nullptr), "the ids this adds are known, others are not");
  }
  printf("live: %d checks, %d failed\n", checks, bad);
  return bad ? 1 : 0;
}
