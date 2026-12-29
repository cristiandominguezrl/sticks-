// The music-driven show on a computer: the listening engine and the director on made-up music, the
// message between sticks, every show effect drawn, and Auto DJ: its director and its looks.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

#include "dj.h"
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

  // 4. Auto DJ's director on made-up music: 24 bars with the kick, 8 without, 24 with
  {
    const float bpm = 125;
    auto x = music(bpm, 56, [](int bar) { return bar < 24 || bar >= 32; });
    static ear::Ear e;
    static dj::Director d;
    const double beatMs = 60000.0 / bpm, dropMs = 32 * 4 * beatMs;
    int grooveSeen = 0, breakSeen = 0, cues = 0, hats = 0, chapters = 0, lastChapter = d.chapterNo();
    uint32_t lastSeq = 0, lastPhrase = 0, dropsBefore = 0, phraseBeat = 0;
    double dropSeenMs = -1, shortestPhrase = 1e9, lastPhraseMs = -1;
    bool anchorsAhead = true, sizes = true;
    for (size_t at = 0; at + ear::BLOCK <= x.size(); at += ear::BLOCK) {
      e.hear(&x[at]);
      d.heard(e);
      const double ms = (double)e.blocks() * 8;
      const int bar = (int)(ms / (4 * beatMs));
      if (bar >= 4 && bar < 23) grooveSeen += d.scene() == dj::S_GROOVE;
      if (bar >= 27 && bar < 31) breakSeen += d.scene() == dj::S_BREAK;
      const live::Show& s = d.show();
      const live::LiveCue& newest = s.hasNext ? s.next : s.cur;
      if (newest.seq != lastSeq) { lastSeq = newest.seq; cues++; }
      if (d.phraseNo() != lastPhrase) {
        if (lastPhraseMs >= 0 && d.scene() == dj::S_GROOVE && bar > 4 && bar < 22 && ms - lastPhraseMs < shortestPhrase) shortestPhrase = ms - lastPhraseMs;
        lastPhrase = d.phraseNo(); lastPhraseMs = ms; phraseBeat = d.phraseAt();
        if (phraseBeat > s.beat) anchorsAhead = false;
      }
      if (d.tier() < 0 || d.tier() > 2) sizes = false;
      if (d.drops() != dropsBefore) { dropsBefore = d.drops(); if (ms > dropMs - 1000) dropSeenMs = ms; }
      if (d.chapterNo() != lastChapter) { lastChapter = d.chapterNo(); chapters++; }
      if (e.rose(2) > 0.08f) hats++;
    }
    printf("  Auto DJ: %d cues, %u phrases, shortest %.1f s, drop seen %.0f ms after it, %d blocks with a hat\n", cues, lastPhrase, shortestPhrase / 1000, dropSeenMs - dropMs, hats);
    check(grooveSeen > 2000, "with the kick Auto DJ is in its groove");
    check(breakSeen > 300, "without it, in the breakdown");
    check(dropSeenMs >= 0 && fabs(dropSeenMs - dropMs) < 120, "the kick's return is a drop, acted on within 120 ms");
    check(lastPhrase >= 5 && lastPhrase <= 12, "a new variation every 8 bars: 5 to 12 in 56 bars");
    check(shortestPhrase > 5.5 * 4 * beatMs, "no two variations less than 6 bars apart while the music stays the same (the first phrase is counted from the kick's first beat)");
    check(anchorsAhead && sizes, "a phrase is told from its own first beat, and the size is small, middle or big");
    check(chapters == 0, "one chapter: the family and the colours stay");
    check(hats > 50, "the hats between the beats are heard as rises in the high part");
    check(d.lookFamily(djlooks::FAMILY_COUNT) >= 0 && d.lookFamily(djlooks::FAMILY_COUNT) < djlooks::FAMILY_COUNT, "the family is one the looks have");

    // 5. what the group is told, and that two sticks draw the same from it
    livewire::Wire w;
    w.valid = true; w.cur = d.show().cur; w.next = d.show().cur; w.next.seq++; w.hasNext = true;
    w.beat = 4011; w.beatClock = 4000000123u; w.periodMs = 483.25f; w.kickClock = 4000000001u; w.kick = 200; w.bass = 180; w.high = 90; w.loud = 250; w.cls = 3;
    w.drive = 201; w.rate = 1777; w.runQ = 123456;
    w.looks = true; w.scene = djlooks::GROOVE; w.tier = 2; w.land = true; w.family = 3; w.var = 5; w.anchor = 4000; w.flashed = true; w.flashClock = 4000000100u; w.kickN = 65535;
    for (int j = 0; j < 3; j++) { w.A[j] = d.colA()[j]; w.B[j] = d.colB()[j]; }
    JsonDocument doc;
    livewire::toJson(w, doc.to<JsonObject>());
    char text[1000];
    const size_t len = serializeJson(doc, text, sizeof(text));
    check(len > 0 && len < 600, "Auto DJ's show message is under 600 characters (the mesh carries 1,000)");
    JsonDocument back;
    deserializeJson(back, text);
    livewire::Wire r;
    check(livewire::fromJson(back.as<JsonObjectConst>(), r) && r.looks, "it is read back, with its looks");
    check(r.scene == w.scene && r.tier == 2 && r.land && r.family == 3 && r.var == 5 && r.anchor == 4000 && r.flashed && r.flashClock == w.flashClock && r.kickN == 65535 && !memcmp(r.A, w.A, 3) && !memcmp(r.B, w.B, 3), "family, variation, size, colours, phrase and flash");
    livewire::Hits ha[livewire::HIT_KINDS], hb[livewire::HIT_KINDS];
    for (int i = 0; i < 9; i++) for (int k = 0; k < livewire::HIT_KINDS; k++) {
      const uint32_t c = 3999996000u + i * 483 + k * 120; const uint8_t l = (uint8_t)(120 + i * 13); const uint16_t n = (uint16_t)(65530 + i);
      ha[k].push(c, l, n);
      hb[k].push(c, l, n); hb[k].push(c + 5, l, n);                     // the same hit heard twice counts once
    }
    bool same = true, light = false;
    for (int clock = 0; clock < 2000; clock += 37) {
      djlooks::Stage sa, sb;
      livewire::stageAt(w, ha, 4000000150u + clock, sa);
      livewire::stageAt(r, hb, 4000000150u + clock, sb);
      djlooks::Frame fa, fb;
      djlooks::prep(sa, 2, 7, 144, fa);
      djlooks::prep(sb, 2, 7, 144, fb);
      float pa[3], pb[3];
      for (int i = 0; i < 144; i++) { djlooks::pixel(fa, i, pa); djlooks::pixel(fb, i, pb); if (memcmp(pa, pb, sizeof(pa))) same = false; if (pa[0] + pa[1] + pa[2] > 0.2f) light = true; }
    }
    check(same && light, "the stick that got the messages draws what the listening stick draws");
    // the clock wraps between a kick and the frame
    livewire::Hits wrap[livewire::HIT_KINDS];
    wrap[0].push(0xFFFFFF00u, 255, 1);
    w.beatClock = 0xFFFFFF00u; w.flashClock = 0xFFFFFF80u;
    djlooks::Stage sw;
    livewire::stageAt(w, wrap, 0x40u, sw);
    check(fabs(sw.t - sw.kick.e[0].t - 0x140) < 0.01 && fabs(sw.t - sw.flashT - 0xC0) < 0.01 && fabs(sw.bp - (4011 + 0x140 / 483.25)) < 0.001, "the shared clock may wrap between a kick and the frame");
    back.remove("z");
    check(livewire::fromJson(back.as<JsonObjectConst>(), r) && !r.looks, "a message from an older listening stick has no looks: the cue is drawn");
    back["z"][0] = 1; back["z"][1] = 0; back["z"][2] = 99;
    for (int i = 3; i < 12; i++) back["z"][i] = 0;
    check(livewire::fromJson(back.as<JsonObjectConst>(), r) && !r.looks, "a family this firmware does not have falls back to the cue");
  }

  // 5b. what the coming beat will have, told from the bar before
  {
    livewire::Ahead ah;
    check(ah.kickOn(10) && !ah.clapOn(10) && !ah.hatAfter(10), "with nothing known yet a beat has its kick and nothing else");
    for (uint32_t b = 100; b < 108; b++) ah.heard(b, 0.8f, b % 4 == 1 || b % 4 == 3 ? 0.9f : 0.3f, 0.5f);      // four on the floor, a clap on 2 and 4
    check(ah.kickOn(108) && ah.kickOn(109), "four on the floor: every beat is told its kick");
    check(!ah.clapOn(108) && ah.clapOn(109) && !ah.clapOn(110) && ah.clapOn(111), "the clap is told on the beats that had it a bar ago");
    check(ah.hatAfter(108), "and the hat between the beats");
    for (uint32_t b = 108; b < 116; b++) ah.heard(b, b % 2 ? 0.0f : 0.8f, 0.2f, 0.0f);                           // a kick on every other beat
    check(ah.kickOn(116) && !ah.kickOn(117), "a beat is told no kick when the beat two before it had none");
    ah.forget();
    check(ah.kickOn(117), "and after the tempo was lost nothing is assumed");
  }

  // 5c. a kick that was told ahead is not told again when it is heard, also after a kick off the beat
  {
    livewire::Told told;
    const uint32_t beat = 480, gap = 144;
    int doubles = 0, count = 0;
    for (uint32_t b = 0; b < 64; b++) {
      const uint32_t t = 100000 + b * beat;
      told.add(t + beat - livewire::AHEAD_MS); count++;                    // at beat b the kick of beat b + 1 is told
      if (!told.near(t + 8, gap)) { told.add(t + 8); count++; doubles++; }   // the kick of beat b is heard
      if (b % 8 == 3 && !told.near(t + beat / 2, gap)) { told.add(t + beat / 2); count++; }   // and now and then one off the beat
    }
    check(doubles == 1, "only the first kick, which nobody told ahead, is told as it is heard");
    check(count == 64 + 1 + 8, "one kick a beat and the eight off the beat");
    livewire::Told wrap; wrap.add(0xFFFFFFF0u);
    check(wrap.near(5, gap) && !wrap.near(400, gap), "and the clock may wrap");
  }

  // 6. every look, every size, any music: light between 0 and 1, never a value that is not a number
  {
    uint32_t seed = 99;
    auto u = [&](float lo, float hi) { seed = seed * 1664525u + 1013904223u; return lo + (hi - lo) * ((seed >> 8) & 0xFFFF) / 65535.0f; };
    long outside = 0;
    for (int family = 0; family < djlooks::FAMILY_COUNT; family++) for (int var = 0; var < 6; var++) {
      double lit = 0;
      for (int it = 0; it < 240; it++) {
        djlooks::Stage S;
        S.family = family; S.var = var; S.scene = it % 8 == 0 ? djlooks::BREAK : (it % 8 == 1 ? djlooks::STILL : djlooks::GROOVE);
        S.tier = it % 3; S.land = it % 5 == 0;
        S.t = u(0, 4.0e9f); S.beatMs = u(200, 2000); S.bp = u(0, 100000); S.anchor = u(0, 100000);
        S.drive = u(0, 1); S.bass = u(0, 1);
        for (int j = 0; j < 3; j++) { S.A[j] = u(0, 1); S.B[j] = u(0, 1); }
        if (it % 3 == 0) S.flashT = S.t - u(0, 900);
        for (int q = 0; q < 6; q++) { S.kick.e[q].t = S.t - u(-50, 2500); S.kick.e[q].lvl = u(0, 1); S.kick.e[q].n = (int)u(0, 70000); }
        for (int q = 0; q < 3; q++) { S.clap.e[q].t = S.t - u(-50, 900); S.clap.e[q].lvl = u(0, 1); S.clap.e[q].n = (int)u(0, 70000); S.hat.e[q].t = S.t - u(-50, 500); S.hat.e[q].lvl = 1; S.hat.e[q].n = (int)u(0, 70000); }
        const int n = 1 + (int)u(0, 14), leds = it % 2 ? 597 : 1 + (int)u(0, 1199);
        for (int k = 0; k < n; k += 1 + n / 4) {
          djlooks::Frame f;
          djlooks::prep(S, k, n, leds, f);
          float px[3];
          for (int i = 0; i < leds; i++) { djlooks::pixel(f, i, px); for (int j = 0; j < 3; j++) { if (!(px[j] >= 0 && px[j] <= 1)) outside++; else if (S.scene == djlooks::GROOVE) lit += px[j]; } }
        }
      }
      char what[80];
      snprintf(what, sizeof(what), "%s, %s gives light", djlooks::FAMILIES[family].name, djlooks::FAMILIES[family].v[var].name);
      check(lit > 100, what);
    }
    check(outside == 0, "no look ever gives a value outside 0 to 1");
    djlooks::Stage dark; dark.dark = true; dark.scene = djlooks::GROOVE; dark.kick.e[0].t = 0; dark.flashT = 0;
    djlooks::Frame f; float px[3];
    djlooks::prep(dark, 0, 3, 60, f); djlooks::pixel(f, 10, px);
    check(px[0] == 0 && px[1] == 0 && px[2] == 0, "a hush is black");
  }
  printf("live: %d checks, %d failed\n", checks, bad);
  return bad ? 1 : 0;
}
