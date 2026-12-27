// The music-driven show: the look of a scored song, made up as the music plays.
//
// A scored song (src/parade.h, tools/parade_from_analysis.py) knows the whole track before it
// starts: its sections, its drops, every bar line. Here nobody does. The listening stick hears the
// music through the second listening engine (src/ear.h), and this director turns what was heard
// into the same thing a scored song is made of: FX cues, one after another, on the bar lines. The
// sticks then draw them with the same code that draws a scored song (parade::showDraw), so the
// two look alike.
//
// The rules are the scored show's own, with what a listener can know in place of what an analysis
// knows:
//
//   - Every bar the music is put in one of four classes from what was heard in it: still (quiet),
//     calm (music with no kick), mid (a kick), high (a kick, loud, with the bass in). Two bars in
//     a row have to say the same before the class changes, so one odd bar changes nothing.
//   - A class has a pool of looks. A section takes three of them and plays them as a scored song
//     does: A, B, A the other way round with the colours swapped, then the third as a turnaround;
//     a look is held for 2 bars (4 when calm, 8 when still). Nothing changes every two seconds.
//   - A mid or high section that runs on builds and lands again every 16 bars.
//   - When the kick has gone and the music climbs (more high end, busier, louder), the sticks
//     build: for as long as the music does. An analysis knows where the drop is; a listener
//     guesses the next 8-bar line, and holds at the top if the music holds.
//   - The first kick after a stretch without one is the drop. It is acted on in the same block it
//     is heard in (8 ms): the beat grid is moved onto it, the bar starts there, the whole line
//     flashes and the pulse under sparkle lands.
//   - A sudden hush while building turns the sticks dark until the sound comes back.
//   - Colours: two neighbouring hues, a step round for each new section, a bigger step when the
//     music stops and another track starts.
//
// Everything a stick needs to draw the picture is in Show (a cue, where the beat is, how the music
// feels this moment); the listening stick sends that, the others only draw.
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "ear.h"
#include "parade.h"

namespace live {

// A drop (Director::maybeDrop): the low part of the music, against its loudest lately, was at most
// BEFORE over the last seconds and reaches NOW with the kick. Measured on 25 dance tracks.
#ifndef LIVE_DROP_BEFORE
#define LIVE_DROP_BEFORE 0.4f
#define LIVE_DROP_NOW 1.0f
#endif

using parade::Cue;
using parade::Feel;
using parade::ShowFrame;

enum Class : uint8_t { C_STILL = 0, C_CALM, C_MID, C_HIGH };

struct Look { uint8_t prog, beats, width, count, flags; };   // beats: the period; width 0..255

// ---------- the looks of each class ----------
// The first rows of each pool are the scored show's own (tools/parade_from_analysis.py); the rest
// are the effects added with this show.
static const Look STILL_POOL[] = {
  {parade::WASH, 16, 204, 0, parade::FX_SPARKLE},
  {parade::TWINKLE, 4, 18, 0, 0},
  {parade::RAIN, 8, 40, 0, 0},
};
static const Look CALM_POOL[] = {
  {parade::WASH, 16, 128, 0, 0},
  {parade::TWINKLE, 2, 31, 0, 0},
  {parade::SWEEP, 16, 230, 0, parade::FX_BOUNCE | parade::FX_BASE},
  {parade::RISE, 16, 230, 1, parade::FX_BASE},
  {parade::WASH, 32, 255, 0, parade::FX_SPARKLE},
  {parade::CHASE, 16, 255, 0, parade::FX_BOUNCE | parade::FX_BASE},
  {parade::RAIN, 4, 110, 0, 0},
  {parade::TIDE, 8, 120, 0, 0},
  {parade::HELIX, 16, 200, 0, 0},
  {parade::SNAKE, 16, 255, 0, parade::FX_BASE},
};
static const Look MID_POOL[] = {
  {parade::PULSE, 1, 140, 0, 0},
  {parade::SWEEP, 4, 77, 0, parade::FX_BOUNCE},
  {parade::RISE, 4, 153, 2, 0},
  {parade::CHASE, 8, 153, 0, parade::FX_BOUNCE},
  {parade::STACK, 4, 0, 0, 0},
  {parade::PING, 2, 0, 0, 0},
  {parade::CHECKER, 2, 0, 0, 0},
  {parade::SWEEP, 8, 51, 2, 0},
  {parade::FIREWORK, 2, 0, 0, 0},
  {parade::HELIX, 8, 140, 0, 0},
  {parade::SNAKE, 8, 180, 0, 0},
  {parade::TOWERS, 8, 170, 0, 0},
  {parade::ECHO, 1, 130, 0, 0},
  {parade::ZIPPER, 2, 0, 0, 0},
  {parade::TIDE, 4, 200, 0, 0},
  {parade::LADDER, 1, 0, 0, 0},
};
static const Look HIGH_POOL[] = {
  {parade::PULSE, 1, 255, 0, 0},
  {parade::CHASE, 4, 128, 2, 0},
  {parade::RISE, 2, 178, 3, 0},
  {parade::SWEEP, 1, 0, 0, parade::FX_BLOCKS | parade::FX_BOUNCE},
  {parade::FIREWORK, 1, 0, 0, 0},
  {parade::PING, 1, 0, 0, 0},
  {parade::CHECKER, 1, 0, 0, 0},
  {parade::RISE, 4, 0, 2, parade::FX_BLOCKS},
  {parade::STACK, 2, 0, 0, 0},
  {parade::CHASE, 4, 204, 0, parade::FX_BOUNCE},
  {parade::SHATTER, 2, 200, 0, 0},
  {parade::SNAKE, 4, 120, 2, 0},
  {parade::TOWERS, 4, 255, 0, 0},
  {parade::ECHO, 1, 230, 0, 0},
  {parade::ZIPPER, 1, 0, 1, 0},
  {parade::HELIX, 4, 90, 3, 0},
};
// A stretch with no kick under it (a breakdown, a slow burn, a long crescendo) keeps ONE look from
// its first bar to the break that ends it. The look does not change; how fast it moves, how
// bright and how wide it is and what lies over it follow the music (Show::drive, prep()).
// These move without showing where the beat is, so a tempo that is hard to hear does no harm.
static const Look BURN_POOL[] = {
  {parade::HELIX, 16, 150, 0, 0},
  {parade::TIDE, 8, 120, 0, 0},
  {parade::SWEEP, 16, 170, 0, parade::FX_BOUNCE | parade::FX_BASE},
  {parade::TOWERS, 8, 170, 0, 0},
  {parade::RISE, 16, 170, 1, parade::FX_BASE},
  {parade::SNAKE, 16, 190, 0, parade::FX_BASE},
  {parade::RAIN, 4, 110, 0, 0},
  {parade::CHASE, 16, 190, 0, parade::FX_BOUNCE | parade::FX_BASE},
};
const int BURN_COUNT = (int)(sizeof(BURN_POOL) / sizeof(Look));
struct Pool { const Look* looks; int n; int unit; };   // unit: bars a look is held
static const Pool POOLS[4] = {
  {STILL_POOL, (int)(sizeof(STILL_POOL) / sizeof(Look)), 8},
  {CALM_POOL, (int)(sizeof(CALM_POOL) / sizeof(Look)), 4},
  {MID_POOL, (int)(sizeof(MID_POOL) / sizeof(Look)), 2},
  {HIGH_POOL, (int)(sizeof(HIGH_POOL) / sizeof(Look)), 2},
};
inline bool travels(uint8_t p) { return p == parade::CHASE || p == parade::SWEEP || p == parade::RISE || p == parade::SNAKE || p == parade::HELIX; }
static const Look SPARKLE_PULSE[2] = {{parade::PULSE, 1, 204, 0, parade::FX_SPARKLE}, {parade::PULSE, 1, 255, 0, parade::FX_SPARKLE}};
static const Look LANDING_FIREWORK = {parade::FIREWORK, 1, 0, 0, 0};
static const Look LANDING_SHATTER = {parade::SHATTER, 1, 255, 0, parade::FX_SPARKLE};
const int INNER_BARS = 16;
static const int HUE_STEP[8] = {0, 16, -12, 28, -22, 8, 36, -30};

// ---------- what the sticks are told ----------
struct LiveCue {
  uint32_t seq = 0;       // counts up with every cue
  Cue cue = {};           // an FX cue as in a song; its `at` is not used
  int32_t startQ = 0;     // the beat it starts on, 1024 a beat
  int32_t lenQ = 0;       // how long it is meant to run (build, sunrise), 0: until the next one
  uint8_t burn = 0;       // 1: held for a whole stretch and shaped by Show::drive
};
struct Show {
  LiveCue cur, next;      // next takes over when the beat reaches its start
  bool hasNext = false;
  bool dark = false;      // a hush: the sticks are dark until it ends
  uint32_t beat = 0;      // the newest beat's number
  float beatBlock = 0;    // the block it falls on (8 ms each, the listening stick's count)
  float period = 62.5f;   // blocks between beats
  Feel feel;
  uint8_t cls = C_STILL;
  // for a cue with `burn`: how far the music has come since the stretch began (90 where it began,
  // 255 the top of a crescendo, 0 all but gone), what is laid over the look (0 nothing, 1 the
  // second colour under it, 2 sparkle too), how fast it moves (1024: the speed of the cue) and
  // how far its motion had come at the newest beat (1024 a beat at the speed of the cue)
  uint8_t drive = 90, detail = 0;
  uint16_t rate = 1024;
  int32_t runQ = 0;
};

inline void hsl(float h, float s, float l, uint8_t out[3]) {
  h = fmodf(fmodf(h, 360.0f) + 360.0f, 360.0f) / 60.0f;
  const float c = (1 - fabsf(2 * l - 1)) * s, x = c * (1 - fabsf(fmodf(h, 2.0f) - 1)), m = l - c / 2;
  float r = 0, g = 0, b = 0;
  switch ((int)h) { case 0: r = c; g = x; break; case 1: r = x; g = c; break; case 2: g = c; b = x; break;
                    case 3: g = x; b = c; break; case 4: r = x; b = c; break; default: r = c; b = x; }
  out[0] = (uint8_t)lroundf((r + m) * 255); out[1] = (uint8_t)lroundf((g + m) * 255); out[2] = (uint8_t)lroundf((b + m) * 255);
}

// Where the beat is at block `b` (may lie between blocks), 1024 a beat.
inline int64_t beatQ(const Show& s, float b) {
  const float ahead = (b - s.beatBlock) / (s.period > 1 ? s.period : 62.5f);
  return ((int64_t)s.beat << 10) + (int64_t)lroundf((ahead > 2.5f ? 2.5f : ahead) * 1024);
}

// One stick's frame at block `b`. Returns the level to draw it at, 0..1.
inline float prep(const Show& s, float b, int pos, int n, int pixels, ShowFrame& f, bool held = false) {
  const int64_t q = beatQ(s, b);
  const LiveCue& c = s.hasNext && q >= s.next.startQ ? s.next : s.cur;
  int32_t rb = (int32_t)(q - c.startQ);
  if (rb < 0) rb = 0;
  const int32_t prog = c.lenQ > 0 ? parade::showfx::clampi(((int64_t)rb << 16) / c.lenQ, 0, 65535) : 0;
  const int32_t dur = (int32_t)((int64_t)c.lenQ * (int32_t)(s.period * 8) >> 10);
  Feel fl = s.feel;
  Cue cue = c.cue;
  float level = cue.brightness / 255.0f;
  if (c.burn) {
    const float d = s.drive / 255.0f;
    if (&c == &s.cur) {
      rb = s.runQ + (int32_t)(((q - ((int64_t)s.beat << 10)) * s.rate) >> 10);
      if (rb < 0) rb = 0;
    }
    const int w = (uint8_t)cue.color[6];
    if (w) cue.color[6] = (char)(uint8_t)parade::showfx::clampi((int)(w * (0.6f + 0.8f * d)), 1, 255);
    if (s.detail >= 1) cue.set |= parade::FX_BASE;
    if (s.detail >= 2) cue.set |= parade::FX_SPARKLE;
    level *= 0.3f + 0.7f * d;
  }
  parade::showDraw(cue, c.seq * 977u + 3u, rb, c.lenQ, prog, dur, pos, n, pixels, &fl, f, held);
  if (s.dark) return 0.0f;
  return level;
}

// ---------- the director ----------
class Director {
 public:
  Director() { section(C_STILL, 0, 0, false); cut(0); promote(); }

  // Call after every block the ear has heard.
  void heard(ear::Ear& e) {
    const uint32_t b = e.blocks();
    // the feel of this moment
    if (e.kickNow()) { kickBlock_ = b; show_.feel.kick = (uint8_t)(e.kickLevel() * 255); }
    show_.feel.kickAge = (int32_t)((b - kickBlock_) * 8);
    show_.feel.beatMs = (int32_t)(show_.period * 8);
    show_.feel.bass = (uint8_t)(e.part(0) * 255);
    show_.feel.high = (uint8_t)(e.part(2) * 255);
    show_.feel.loud = (uint8_t)(e.loud() * 255);

    follow(e);
    if (e.stopped() && heardMusic_) { heardMusic_ = false; newTrack(); }      // once a silence
    if (e.music() && e.loudNow() > 0.3f) heardMusic_ = true;
    // a kick is a few blocks in rising: it is weighed for 48 ms, and the drop lands on its first block
    if (e.kickNow()) kickPend_ = b;
    if (kickPend_ && b - kickPend_ <= 6) { if (maybeDrop(e, kickPend_)) { kickPend_ = 0; return; } }
    else kickPend_ = 0;

    if (e.beatNow()) beat(e.beat().block, e.periodBlocks(), e.beat().held);
    else if (!e.locked()) {
      // no tempo: the beat runs on by itself at the last one, so the looks keep moving
      if ((float)b >= show_.beatBlock + show_.period) { beat((uint32_t)(show_.beatBlock + show_.period + 0.5f), show_.period, true); freeAccent(e); }
    }
    if (e.accentReady() && e.locked()) accent(e.accent(), e);

    // a hush while building: dark until the sound is back
    if (cls_ == C_CALM && drive_ > 0.6f && e.music()) {
      if (e.loudNow() < 0.3f * barLoud_) { if (++hush_ > 10) show_.dark = true; }
      else if (e.loudNow() > 0.55f * barLoud_ || e.kickNow()) { hush_ = 0; show_.dark = false; }
    } else { hush_ = 0; show_.dark = false; }
    promote();
  }

  const Show& show() const { return show_; }
  int cls() const { return cls_; }
  bool building() const { return cls_ == C_CALM && drive_ > 0.6f; }
  uint32_t drops() const { return drops_; }
  int bar() const { return secBar_; }

 private:
  static uint32_t hash(uint32_t a, uint32_t b) { return parade::showfx::hash(a, b); }

  // How far the music has come since this stretch began, for the look a slow burn holds.
  void follow(ear::Ear& e) {
    const float raw = ear::clampf(0.45f * e.loud() + 0.35f * e.part(2) + 0.2f * e.part(1), 0.0f, 1.0f);
    raw_ += (raw - raw_) * 0.02f;
    if (cls_ != C_CALM) { drive_ = 0.35f; detail_ = 0; entry_ = raw_ > 0.08f ? raw_ : 0.08f; }
    else {
      // where it began: the lowest of the first two bars (the music is still falling as a breakdown starts)
      if (secBar_ < 2 && raw_ < entry_) entry_ = raw_ > 0.08f ? raw_ : 0.08f;
      const float room = (1.0f - entry_ > 0.2f ? 1.0f - entry_ : 0.2f) * 0.5f;   // half the way to full is the top
      const float want = raw_ >= entry_ ? 0.35f + 0.65f * (raw_ - entry_) / room : 0.35f * raw_ / entry_;
      drive_ += (ear::clampf(want, 0.0f, 1.0f) - drive_) * 0.006f;
      if (detail_ < 1 && drive_ > 0.5f) detail_ = 1;
      if (detail_ < 2 && drive_ > 0.72f) detail_ = 2;
      if (detail_ == 2 && drive_ < 0.62f) detail_ = 1;
      if (detail_ == 1 && drive_ < 0.42f) detail_ = 0;
    }
    show_.drive = (uint8_t)lroundf(drive_ * 255);
    show_.detail = (uint8_t)detail_;
  }

  void beat(uint32_t block, float period, bool held) {
    n_++;
    // the held look moves on by a beat at the speed it had, and takes its new speed from here
    const bool starts = show_.hasNext && ((int64_t)n_ << 10) >= show_.next.startQ;
    if (show_.cur.burn && !starts) show_.runQ += show_.rate;
    show_.rate = (uint16_t)lroundf(1024.0f * powf(2.0f, 1.6f * (drive_ - 0.35f)));
    show_.beat = n_;
    show_.beatBlock = (float)block;
    if (period > 1) show_.period = period;
    (void)held;
  }

  void promote() {
    if (show_.hasNext && ((int64_t)n_ << 10) >= show_.next.startQ) { show_.cur = show_.next; show_.hasNext = false; show_.runQ = 0; }
  }

  // with no tempo there is no accent from the ear: one is made from the levels
  void freeAccent(ear::Ear& e) {
    ear::Accent a;
    a.index = n_; a.kick = 0; a.snare = 0; a.hat = 0;
    a.loud = e.loud(); a.bass = e.part(0); a.high = e.part(2); a.busy = 1;
    accent(a, e);
  }

  void accent(const ear::Accent& a, ear::Ear& e) {
    acc_[n_ & 3] = a;
    if (a.kick > 0.35f) lastKickBeat_ = n_;
    const int pos = (int)((n_ - origin_) & 3);       // 0: the first beat of a bar
    if (pos != 2) return;
    // the third beat of the bar has been read: the bar that starts in two beats is decided now
    int kicks = 0;
    float loud = 0, bass = 0, high = 0, busy = 0;
    for (int i = 0; i < 4; i++) { kicks += acc_[i].kick > 0.35f; loud += acc_[i].loud; bass += acc_[i].bass; high += acc_[i].high; busy += acc_[i].busy; }
    loud /= 4; bass /= 4; high /= 4; busy /= 4;
    barLoud_ = loud;
    for (int i = 7; i > 0; i--) { hLoud_[i] = hLoud_[i - 1]; hHigh_[i] = hHigh_[i - 1]; hBusy_[i] = hBusy_[i - 1]; }
    hLoud_[0] = loud; hHigh_[0] = high; hBusy_[0] = busy;
    if (bars_ < 1000) bars_++;

    Class want;
    if (!e.music() || loud < 0.1f) want = C_STILL;
    else if (kicks >= 3 || (kicks >= 2 && bass > 0.45f)) want = loud >= 0.8f && bass >= 0.6f ? C_HIGH : C_MID;
    else want = C_CALM;
    // a full section does not go calm because a bar's kicks were misread: the bass has to go too
    if (want == C_CALM && cls_ >= C_MID && bass >= 0.6f) want = (Class)cls_;
    // nor in its first four bars: a kick that has just come in is not gone again that soon
    if (want == C_CALM && cls_ >= C_MID && secBar_ < 3) want = (Class)cls_;
    const uint32_t nextBar = n_ + 2;                 // the beat the next bar starts on
    bool changed = false;
    if (want != cls_) {
      // a change takes two bars saying the same; up from no kick is believed at once only when
      // the kick was on all four beats of a bar the ear has the tempo of
      if (want == wanted_ || (want >= C_MID && cls_ <= C_CALM && kicks == 4 && e.locked())) { changed = true; }
      wanted_ = want;
    } else wanted_ = cls_;

    if (changed) {
      const bool up = want > cls_ && want >= C_MID;
      section((Class)want, nextBar, up ? 1 : 0, false);
      cut(nextBar);
      return;
    }
    secBar_++;                                       // the bar about to start, counted from the section's first
    plan(nextBar, e);
  }

  // A drop: a heavy kick, loud, after the low part of the music has been down for some seconds
  // and no heavy kick has sounded for most of a bar. `block` is the kick's first block; it is
  // weighed for a few blocks after (heard()), while it rises.
  bool maybeDrop(ear::Ear& e, uint32_t block) {
    if (!e.locked()) return false;
    const float before = e.bassBefore(), now = e.partNow(0);
    if (now < LIVE_DROP_NOW || e.loudNow() < 0.7f) return false;
    // a heavy kick: remembered, whether or not it is a drop
    const uint32_t gap = block - bigKick_;
    const bool first = bigKick_ != block;
    bigKick_ = block;
    if (!first) return false;                       // this kick was weighed already
    // most of a bar without one; in a section that has its kick, most of two (a fill is not a break)
    if (gap < (uint32_t)(e.periodBlocks() * (cls_ >= C_MID ? 7.5f : 3.5f))) return false;
    if (n_ - lastDrop_ < 8 || bars_ < 4) return false;
    if (before > LIVE_DROP_BEFORE || now < before * 1.6f) return false;
    e.landOn(block);
    n_++;
    show_.beat = n_; show_.beatBlock = (float)block; show_.period = e.periodBlocks();
    origin_ = n_;
    lastDrop_ = lastKickBeat_ = n_;
    drops_++;
    for (int i = 0; i < 4; i++) { acc_[i] = ear::Accent(); acc_[i].kick = 1; acc_[i].loud = e.loudNow() > 1 ? 1 : e.loudNow(); acc_[i].bass = 0.8f; }
    section(e.loudNow() >= 0.8f ? C_HIGH : C_MID, n_, 2, true);
    cut(n_);
    show_.dark = false; hush_ = 0;
    show_.cur = show_.next; show_.hasNext = false; show_.runQ = 0;
    return true;
  }

  void newTrack() {
    track_++;
    hue_ += 47;
    section(C_STILL, n_ + 1, 0, false);
    cut(n_ + 1);
    bars_ = 0;
  }

  // A new section: its class, its three looks and its colours.
  void section(Class c, uint32_t atBeat, int landing, bool drop) {
    (void)atBeat;
    const Class before = (Class)cls_;
    cls_ = c; wanted_ = c;
    secBar_ = 0; k_ = 0; landed_ = 0;
    landing_ = landing;                               // 0 none, 1 a step up (hit), 2 a drop
    const int visit = visits_[c]++;
    group_ = visit % 3;                               // the same looks come back every third visit
    sections_++;
    const uint32_t seed = hash(track_ * 31u + (uint32_t)c * 7u + (uint32_t)group_, 0x51ed270bu);
    const Pool& pool = POOLS[c];
    // an order of the pool for this section
    int order[20];
    for (int i = 0; i < pool.n; i++) order[i] = i;
    for (int i = pool.n - 1; i > 0; i--) { const int j = (int)(hash(seed, (uint32_t)i) % (uint32_t)(i + 1)); const int t = order[i]; order[i] = order[j]; order[j] = t; }
    if (c >= C_MID) {
      // light that travels the line opens and turns round; between them one that fills the sticks
      int open = -1, turn = -1, body = -1, fire = -1;
      for (int i = 0; i < pool.n; i++) {
        const Look& l = pool.looks[order[i]];
        if (l.prog == parade::FIREWORK) { if (fire < 0) fire = order[i]; }
        else if (travels(l.prog)) {
          if (open < 0 && l.prog != lastOpen_) open = order[i];
          else if (turn < 0 && (open < 0 || l.prog != pool.looks[open].prog)) turn = order[i];
        } else if (body < 0) body = order[i];
      }
      if (open < 0) open = order[0];
      if (turn < 0) turn = order[1];
      if (body < 0) body = order[2];
      looks_[0] = pool.looks[open];
      looks_[1] = (hash(seed, 77) % 100) < (c == C_HIGH ? 45u : 35u) ? SPARKLE_PULSE[c == C_HIGH] : pool.looks[body];
      looks_[2] = fire >= 0 && (hash(seed, 78) % 100) < (c == C_HIGH ? 55u : 35u) ? pool.looks[fire] : pool.looks[turn];
      lastOpen_ = looks_[0].prog;
    } else {
      for (int i = 0; i < 3; i++) looks_[i] = pool.looks[order[i % pool.n]];
      if (c == C_CALM) {
        // one look for the whole stretch, and not the one the stretch before had
        int pick = (int)(hash(track_ * 131u + (uint32_t)visit, 0x2f6b1d3u) % (uint32_t)BURN_COUNT);
        if (pick == lastBurn_) pick = (pick + 1 + (int)(hash(seed, 5) % (uint32_t)(BURN_COUNT - 1))) % BURN_COUNT;
        lastBurn_ = pick;
        looks_[0] = BURN_POOL[pick];
      }
      (void)before;
    }
    (void)drop;
    const float h = hue_ + HUE_STEP[(sections_ + group_) & 7];
    static const float gap[4] = {26, 26, 32, 42}, light[4] = {0.5f, 0.5f, 0.52f, 0.55f};
    hsl(h, 0.9f, light[c], A_);
    hsl(h + gap[c], 0.95f, light[c] + 0.03f, B_);
    hue_ += 9;                                        // the colours walk on a little with every section
  }

  void put(const Look& l, bool prime, int extraFlags, float level, uint32_t atBeat, int lenBars) {
    LiveCue& c = show_.next;
    c = LiveCue();
    c.seq = ++seq_;
    c.cue.type = parade::FX;
    c.cue.effect = l.prog;
    c.cue.set = (uint8_t)(l.flags | extraFlags | (prime ? parade::FX_REVERSE : 0));
    c.cue.group = (uint8_t)(l.count << 4);
    c.cue.speed = (uint8_t)(l.beats * 4 > 255 ? 255 : l.beats * 4);
    c.cue.brightness = (uint8_t)lroundf(ear::clampf(level, 0.0f, 1.0f) * 255);
    const uint8_t* a = prime ? B_ : A_;
    const uint8_t* b = prime ? A_ : B_;
    for (int j = 0; j < 3; j++) { c.cue.color[j] = (char)a[j]; c.cue.color[3 + j] = (char)b[j]; }
    c.cue.color[6] = (char)l.width;
    c.startQ = (int32_t)(atBeat << 10);
    c.lenQ = lenBars * 4 * 1024;
    show_.hasNext = true;
    show_.cls = cls_;
  }

  float level() const {
    const float e = barLoud_;
    switch (cls_) {
      case C_STILL: return 0.45f;
      case C_CALM: return 0.42f + 0.4f * e;
      case C_MID: return 0.5f + 0.4f * e;
      default: return 0.6f + 0.4f * e;
    }
  }

  // The first cue of a section.
  void cut(uint32_t atBeat) {
    if (cls_ >= C_MID && landing_ == 2) {
      // the drop: the pulse under sparkle (every third drop the shatter), and the whole line flashes
      const Look& l = drops_ % 3 == 2 ? LANDING_SHATTER : SPARKLE_PULSE[cls_ == C_HIGH];
      put(l, false, parade::FX_HIT, 1.0f, atBeat, 0);
      landed_ = 1;
      return;
    }
    if (cls_ == C_CALM) {
      put(looks_[0], false, 0, 1.0f, atBeat, 0);
      show_.next.burn = 1;
      return;
    }
    const Look& l = looks_[0];
    put(l, false, landing_ == 1 ? (parade::FX_HIT | parade::FX_SPARKLE) : 0, landing_ == 1 ? fmaxf(level(), 0.9f) : level(), atBeat, 0);
    k_ = 1;
  }

  // The bar that starts at `atBeat` is bar `secBar_` of the section: does a new cue start on it?
  void plan(uint32_t atBeat, ear::Ear& e) {
    (void)e;
    const int unit = POOLS[cls_].unit;
    if (cls_ >= C_MID) {
      // a long section builds and lands again every 16 bars
      const int into = secBar_ % INNER_BARS;
      if (secBar_ >= INNER_BARS - unit && into == INNER_BARS - unit) {
        const Look b = {parade::BUILD, 1, 0, 0, parade::FX_SPARKLE};
        put(b, false, 0, fmaxf(level(), 0.75f), atBeat, unit);
        return;
      }
      if (secBar_ >= INNER_BARS && into == 0) {
        landed_++;
        const Look& l = landed_ % 2 == 0 ? LANDING_FIREWORK : SPARKLE_PULSE[cls_ == C_HIGH];
        put(l, false, parade::FX_HIT, fmaxf(level(), 0.95f), atBeat, 0);
        return;
      }
      if (secBar_ % unit) return;
      // after a landing its look is held for one unit, then the section's own looks go round
      const int block = k_ / 4, step = k_ % 4;
      static const uint8_t seqA[4][2] = {{0, 0}, {1, 0}, {0, 1}, {2, 0}}, seqB[4][2] = {{1, 1}, {0, 0}, {1, 0}, {2, 1}};
      const uint8_t* s = (block & 1) ? seqB[step] : seqA[step];
      const Look& l = looks_[s[0]];
      int extra = 0;
      if (block >= 2 && !(block & 1) && l.prog == parade::RISE && !(l.flags & parade::FX_BLOCKS)) extra |= parade::FX_DOWN;
      float br = level();
      if (step == 3) br = fminf(1.0f, br + 0.05f);
      if (cls_ == C_HIGH && barLoud_ > 0.93f && l.prog != parade::FIREWORK) { br = 1.0f; extra |= parade::FX_SPARKLE; }
      put(l, s[1] != 0, extra, br, atBeat, 0);
      k_++;
      return;
    }
    if (cls_ == C_CALM) return;                       // the look is held until the break
    if (secBar_ % unit) return;
    put(looks_[k_ % 2], (k_ / 2) % 2 == 1, 0, level(), atBeat, 0);
    k_++;
  }

  Show show_;
  uint32_t kickPend_ = 0, bigKick_ = 0, n_ = 0, origin_ = 0, seq_ = 0, lastKickBeat_ = 0, lastDrop_ = 0, kickBlock_ = 0, drops_ = 0, track_ = 0;
  ear::Accent acc_[4];
  float hLoud_[8] = {0}, hHigh_[8] = {0}, hBusy_[8] = {0};
  float barLoud_ = 0.5f, hue_ = 205, drive_ = 0.35f, raw_ = 0, entry_ = 0.08f;
  int cls_ = C_STILL, wanted_ = C_STILL, secBar_ = 0, k_ = 0, landed_ = 0, landing_ = 0, group_ = 0, sections_ = 0, bars_ = 0;
  int visits_[4] = {0, 0, 0, 0}, hush_ = 0, detail_ = 0, lastBurn_ = -1;
  uint8_t lastOpen_ = 255;
  bool heardMusic_ = false;
  Look looks_[3];
  uint8_t A_[3] = {0, 0, 0}, B_[3] = {0, 0, 0};
};

}  // namespace live
