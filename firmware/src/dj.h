// Auto DJ's director: what the sticks do with the music the listening stick hears.
//
// It reads the music bar by bar, as src/live.h does, and decides:
//   - A stretch of music (a chapter) has one family of looks and two colours. A chapter ends at a
//     breakdown once it has run for about three minutes, or when the music stops.
//   - Looks are counted in phrases of 8 bars, from the bar the kick came in on or from a drop.
//     Every phrase brings the next variation of the family (src/djlooks.h).
//   - How big the look is (small, middle, big) follows where the music stands between the
//     smallest and the biggest the chapter has had. It changes at a phrase line; off a line only
//     when the music has plainly become another music.
//   - The flash of the whole line and the landing are kept for a drop; a step up gets a beat of
//     black before it.
// It also keeps a cue of the older looks (src/parade.h) running, which a stick on an older
// firmware in the same group draws.
#pragma once
#include "live.h"

namespace dj {

using live::Look;
using live::LiveCue;
using live::Show;
using parade::Cue;

enum Scene : uint8_t { S_STILL = 0, S_BREAK, S_GROOVE };
enum Tier : uint8_t { T_LOW = 0, T_MID, T_PEAK };

struct Family {
  const char* name;
  Look brk;            // held through a stretch with no kick, shaped by the music
  Look tier[3];        // low, mid, peak
  Look land;           // a drop
  Look sister[3];      // what takes over when the music has stayed the same for a very long time
};

// Each family is one idea, from small to big. All of them are drawn on black: the second colour
// stays out until the top step (see putTier).
static const Family FAMILIES[] = {
  {"columns",
   {parade::TIDE, 8, 120, 0, 0},
   {{parade::PULSE, 1, 90, 0, 0}, {parade::TOWERS, 8, 170, 0, 0}, {parade::ECHO, 1, 130, 0, 0}},
   {parade::ECHO, 1, 230, 0, 0},
   {{parade::PULSE, 2, 120, 0, 0}, {parade::PULSE, 1, 255, 0, 0}, {parade::TOWERS, 4, 255, 0, 0}}},
  {"travel",
   {parade::SWEEP, 16, 170, 0, parade::FX_BOUNCE},
   {{parade::CHASE, 8, 153, 0, parade::FX_BOUNCE}, {parade::CHASE, 4, 128, 2, 0}, {parade::SWEEP, 4, 77, 0, parade::FX_BOUNCE}},
   {parade::SWEEP, 2, 120, 0, parade::FX_BOUNCE},
   {{parade::SNAKE, 16, 200, 0, 0}, {parade::CHASE, 4, 204, 0, parade::FX_BOUNCE}, {parade::SWEEP, 1, 0, 0, parade::FX_BLOCKS | parade::FX_BOUNCE}}},
  {"weave",
   {parade::RISE, 16, 170, 1, 0},
   {{parade::HELIX, 16, 110, 0, 0}, {parade::HELIX, 8, 140, 0, 0}, {parade::HELIX, 4, 90, 3, 0}},
   {parade::RISE, 2, 178, 3, 0},
   {{parade::RISE, 8, 100, 1, 0}, {parade::RISE, 4, 153, 2, 0}, {parade::RISE, 4, 0, 2, parade::FX_BLOCKS}}},
  {"sparks",
   {parade::RAIN, 4, 110, 0, 0},
   {{parade::FIREWORK, 2, 0, 0, 0}, {parade::ZIPPER, 2, 0, 0, 0}, {parade::ZIPPER, 1, 0, 1, 0}},
   {parade::SHATTER, 1, 255, 0, 0},
   {{parade::RAIN, 4, 60, 0, 0}, {parade::ZIPPER, 2, 0, 1, 0}, {parade::FIREWORK, 1, 0, 0, 0}}},
};
const int FAMILY_COUNT = (int)(sizeof(FAMILIES) / sizeof(Family));

// Two colours a chapter: hue A, hue B, how light.
struct Palette { float a, b, light; };
static const Palette PALETTES[] = {
  {222, 192, 0.50f},   // deep blue, with cyan
  {36, 12, 0.50f},     // amber, with red
  {312, 272, 0.52f},   // magenta, with violet
  {172, 205, 0.48f},   // teal, with blue
  {352, 24, 0.50f},    // red, with orange
  {48, 40, 0.62f},     // gold, with pale gold
};
const int PALETTE_COUNT = (int)(sizeof(PALETTES) / sizeof(Palette));

#ifndef DJ_PHRASE
#define DJ_PHRASE 8        // bars
#define DJ_TURN 16         // bars of the same music before the look is turned round
#define DJ_MID 0.38f       // where between the smallest and the biggest music the middle step begins
#define DJ_TOP 0.72f       // and the top step
#define DJ_EDGE 0.06f      // how far past a line the music has to be at a phrase line
#define DJ_FAR 0.22f        // and for two bars, to change the look off a phrase line
#define DJ_CHAPTER 96      // bars with a kick before a breakdown may end the chapter
#endif

class Director {
 public:
  explicit Director(int firstChapter = 0) { chapterNo_ = firstChapter; chapter(); scene(S_STILL, 0); promote(); }

  void heard(ear::Ear& e) {
    const uint32_t b = e.blocks();
    if (e.kickNow()) { kickBlock_ = b; show_.feel.kick = (uint8_t)(e.kickLevel() * 255); }
    show_.feel.kickAge = (int32_t)((b - kickBlock_) * 8);
    show_.feel.beatMs = (int32_t)(show_.period * 8);
    show_.feel.bass = (uint8_t)(e.part(0) * 255);
    show_.feel.high = (uint8_t)(e.part(2) * 255);
    show_.feel.loud = (uint8_t)(e.loud() * 255);

    follow(e);
    if (e.stopped() && heardMusic_) { heardMusic_ = false; newTrack(); }
    if (e.music() && e.loudNow() > 0.3f) heardMusic_ = true;
    if (e.kickNow()) kickPend_ = b;
    if (kickPend_ && b - kickPend_ <= 6) { if (maybeDrop(e, kickPend_)) { kickPend_ = 0; return; } }
    else kickPend_ = 0;

    if (e.beatNow()) beat(e.beat().block, e.periodBlocks());
    else if (!e.locked()) {
      if ((float)b >= show_.beatBlock + show_.period) { beat((uint32_t)(show_.beatBlock + show_.period + 0.5f), show_.period); freeAccent(e); }
    }
    if (e.accentReady() && e.locked()) accent(e.accent(), e);

    // a hush while building: dark until the sound is back
    if (scene_ == S_BREAK && drive_ > 0.6f && e.music()) {
      if (e.loudNow() < 0.3f * barLoud_) { if (++hush_ > 10) hushDark_ = true; }
      else if (e.loudNow() > 0.55f * barLoud_ || e.kickNow()) { hush_ = 0; hushDark_ = false; }
    } else { hush_ = 0; hushDark_ = false; }
    promote();
    // what is decided for a bar that has not begun shows from its first beat, with its cue
    if (n_ >= markAt_) { now_.scene = scene_; now_.tier = tier_; now_.landed = landed_; now_.phraseNo = phraseNo_; now_.phraseAt = phraseAt_; }
    show_.dark = hushDark_ || (breath_ && n_ >= breath_);
  }

  const Show& show() const { return show_; }
  int scene() const { return now_.scene; }
  int tier() const { return now_.tier; }
  uint32_t drops() const { return drops_; }
  int chapterNo() const { return chapterNo_; }
  const char* family() const { return fam_->name; }
  int lookFamily(int families) const { return (chapterNo_ - 1) % families; }      // which family of src/djlooks.h the chapter has
  // for the log: what the newest cue is
  const char* what() const { return what_; }
  // for looks drawn from the director's state instead of from a cue
  uint32_t phraseNo() const { return now_.phraseNo; }      // counts the phrases: each has its variation of the family
  uint32_t phraseAt() const { return now_.phraseAt; }      // the beat the phrase began on
  bool landed() const { return now_.landed; }
  float drive() const { return drive_; }
  const uint8_t* colA() const { return A_; }
  const uint8_t* colB() const { return B_; }

 private:
  void follow(ear::Ear& e) {
    const float raw = ear::clampf(0.45f * e.loud() + 0.35f * e.part(2) + 0.2f * e.part(1), 0.0f, 1.0f);
    raw_ += (raw - raw_) * 0.02f;
    if (scene_ != S_BREAK) { drive_ = 0.35f; detail_ = 0; entry_ = raw_ > 0.08f ? raw_ : 0.08f; }
    else {
      if (secBar_ < 2 && raw_ < entry_) entry_ = raw_ > 0.08f ? raw_ : 0.08f;
      const float room = (1.0f - entry_ > 0.2f ? 1.0f - entry_ : 0.2f) * 0.5f;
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

  void beat(uint32_t block, float period) {
    n_++;
    const bool starts = show_.hasNext && ((int64_t)n_ << 10) >= show_.next.startQ;
    if (show_.cur.burn && !starts) show_.runQ += show_.rate;
    show_.rate = (uint16_t)lroundf(1024.0f * powf(2.0f, 1.6f * (drive_ - 0.35f)));
    show_.beat = n_;
    show_.beatBlock = (float)block;
    if (period > 1) show_.period = period;
  }

  void promote() {
    if (show_.hasNext && ((int64_t)n_ << 10) >= show_.next.startQ) { show_.cur = show_.next; show_.hasNext = false; show_.runQ = 0; breath_ = 0; }
  }

  void freeAccent(ear::Ear& e) {
    ear::Accent a;
    a.index = n_; a.kick = 0; a.snare = 0; a.hat = 0;
    a.loud = e.loud(); a.bass = e.part(0); a.high = e.part(2); a.busy = 1;
    accent(a, e);
  }

  static float energy(float loud, float bass, float high) { return 0.35f * loud + 0.40f * bass + 0.25f * high; }
  float lately(int bars) const { float s = 0; for (int i = 0; i < bars; i++) s += hE_[i]; return s / bars; }

  void accent(const ear::Accent& a, ear::Ear& e) {
    acc_[n_ & 3] = a;
    if (a.kick > 0.35f) { if (n_ - lastKick_ >= 6) kickIn_ = n_; lastKick_ = n_; }
    const int pos = (int)((n_ - origin_) & 3);
    if (pos != 2) return;
    int kicks = 0;
    float loud = 0, bass = 0, high = 0;
    for (int i = 0; i < 4; i++) { kicks += acc_[i].kick > 0.35f; loud += acc_[i].loud; bass += acc_[i].bass; high += acc_[i].high; }
    loud /= 4; bass /= 4; high /= 4;
    barLoud_ = loud;
    for (int i = 7; i > 0; i--) hE_[i] = hE_[i - 1];
    hE_[0] = energy(loud, bass, high);
    if (bars_ < 1000) bars_++;
    kickRun_ = kicks >= 3 ? kickRun_ + 1 : 0;

    // the same reading of the bar as today's director: still, no kick, a kick
    Scene want;
    if (!e.music() || loud < 0.1f) want = S_STILL;
    else if (kicks >= 3 || (kicks >= 2 && bass > 0.45f)) want = S_GROOVE;
    else want = S_BREAK;
    if (want == S_BREAK && scene_ == S_GROOVE && bass >= 0.6f && kicks >= 2) want = S_GROOVE;   // today's rule, but a bar with one kick or none is not a misreading
    if (want == S_BREAK && scene_ == S_GROOVE && secBar_ < 3) want = S_GROOVE;
    const uint32_t nextBar = n_ + 2;
    bool changed = false;
    if (want != scene_) {
      if (want == wanted_ || (want == S_GROOVE && scene_ != S_GROOVE && kicks == 4 && e.locked())) changed = true;
      wanted_ = want;
    } else wanted_ = scene_;

    if (changed) {
      const Scene before = (Scene)scene_;
      if (want == S_BREAK && before == S_GROOVE && grooveBars_ >= DJ_CHAPTER) chapter();
      if (want == S_GROOVE) {
        // bars and phrases are counted from the beat the kick came in on, not from the bar it was believed
        uint32_t at = nextBar;
        gb_ = 1;
        if (kickIn_ && n_ - kickIn_ < 14) {
          origin_ = kickIn_;
          at = kickIn_ + 4 * ((n_ + 1 - kickIn_ + 3) / 4);
          gb_ = (int)((at - kickIn_) / 4);
        }
        entry_at_ = at; phraseAt_ = at; phraseNo_++;
        const bool strong = before == S_BREAK && loud >= 0.8f && bass >= 0.6f && kicks == 4;
        tier_ = T_MID; tier_ = strong ? T_PEAK : stepFor(place(hE_[0]), 0);
        turn_ = 0; held_ = 0; since_ = 0;
        scene(want, at);
        putTier(at, false, strong);                  // found a bar late: the top look and its sparkle, but no flash
        return;
      }
      scene(want, nextBar);
      return;
    }
    if (scene_ == S_GROOVE && nextBar <= entry_at_) return;
    secBar_++;
    if (scene_ == S_GROOVE) { gb_++; grooveBars_++; phrase(nextBar); }
  }

  // Where the music stands between the smallest and the biggest this chapter has had with a kick.
  float place(float e) const { const float span = hi_ - lo_; return span > 0.05f ? (e - lo_) / span : 0.5f; }
  // The step that goes with it. `margin`: how far past a line it has to be to leave the step it is on.
  int stepFor(float pl, float margin) const {
    int t = tier_;
    if (t == T_LOW) { if (pl > DJ_MID + margin) t = pl > DJ_TOP + margin ? T_PEAK : T_MID; }
    else if (t == T_MID) { if (pl > DJ_TOP + margin) t = T_PEAK; else if (pl < DJ_MID - margin) t = T_LOW; }
    else { if (pl < DJ_TOP - margin) t = pl < DJ_MID - margin ? T_LOW : T_MID; }
    return t;
  }
  void learn(float e) {
    if (e > hi_) hi_ = e;
    if (e < lo_) lo_ = e;
    if (hi_ - lo_ > 0.5f) { hi_ -= 0.01f; lo_ += 0.01f; }   // old extremes are let go slowly
  }

  // The bar that starts at `atBeat` is bar gb_ of the groove. Only a phrase line may change the look,
  // unless the music has plainly become another music.
  void phrase(uint32_t atBeat) {
    since_++;
    learn(hE_[0]);
    if (since_ >= 4 && (gb_ % DJ_PHRASE)) {
      // two bars that both belong to another step, by a wide margin: a section began that the
      // phrase count did not expect. The look follows at the next bar; phrases are counted from here.
      const int t0 = stepFor(place(hE_[0]), DJ_FAR), t1 = stepFor(place(hE_[1]), DJ_FAR);
      if (t0 != tier_ && t1 != tier_ && (t0 > tier_) == (t1 > tier_)) {
        tier_ = t0 > tier_ ? (t0 < t1 ? t0 : t1) : (t0 > t1 ? t0 : t1);
        turn_ = 0; held_ = 0; landed_ = false; gb_ = 0; since_ = 0; phraseAt_ = atBeat; phraseNo_++;
        putTier(atBeat, false, false);
        return;
      }
    }
    if (gb_ % DJ_PHRASE) return;
    phraseAt_ = atBeat; phraseNo_++; markAt_ = atBeat;
    const float now = lately(4);
    const int t = landed_ ? tier_ : stepFor(place(now), DJ_EDGE);
    if (t != tier_) {
      const bool up = t > tier_;
      tier_ = t; turn_ = 0; held_ = 0; landed_ = false; since_ = 0;
      putTier(atBeat, up && flashOk(atBeat), false);
      if (up) breath_ = n_ + 1;                      // a beat of black, then the bigger look
      return;
    }
    held_ += DJ_PHRASE;
    if (landed_) { landed_ = false; putTier(atBeat, false, false); return; }   // a landing lasts one phrase
    if (held_ % DJ_TURN == 0) { turn_ = (turn_ + 1) & 7; putTier(atBeat, false, false); }
  }
  // the whole line flashes at most once in 8 bars
  bool flashOk(uint32_t atBeat) { if (lastFlash_ && atBeat - lastFlash_ < 32) return false; lastFlash_ = atBeat; return true; }

  bool maybeDrop(ear::Ear& e, uint32_t block) {
    if (!e.locked()) return false;
    const float before = e.bassBefore(), now = e.partNow(0);
    if (now < LIVE_DROP_NOW || e.loudNow() < 0.7f) return false;
    const uint32_t gap = block - bigKick_;
    const bool first = bigKick_ != block;
    bigKick_ = block;
    if (!first) return false;
    if (gap < (uint32_t)(e.periodBlocks() * (scene_ == S_GROOVE ? 7.5f : 3.5f))) return false;
    if (n_ - lastDrop_ < 8 || bars_ < 4) return false;
    if (before > LIVE_DROP_BEFORE || now < before * 1.6f) return false;
    e.landOn(block);
    n_++;
    show_.beat = n_; show_.beatBlock = (float)block; show_.period = e.periodBlocks();
    origin_ = n_; phraseAt_ = n_; phraseNo_++;
    lastDrop_ = n_;
    drops_++;
    for (int i = 0; i < 4; i++) { acc_[i] = ear::Accent(); acc_[i].kick = 1; acc_[i].loud = e.loudNow() > 1 ? 1 : e.loudNow(); acc_[i].bass = 0.8f; }
    // a drop after a real breakdown gets the landing; the bass coming back after a bar or two
    // gets the flash and a step up
    const bool wasLanding = scene_ == S_GROOVE && landed_;
    const bool big = wasLanding || (scene_ == S_BREAK && secBar_ >= 6) || gap >= (uint32_t)(e.periodBlocks() * 24);
    const int t = big || scene_ != S_GROOVE ? T_PEAK : (tier_ < T_PEAK ? tier_ + 1 : T_PEAK);
    const bool same = scene_ == S_GROOVE && t == tier_ && !big;
    scene(S_GROOVE, n_);
    gb_ = 0; kickRun_ = 1; entry_at_ = 0; kickIn_ = lastKick_ = n_;
    const bool flash = big ? (lastFlash_ = n_, true) : flashOk(n_);
    if (same && !flash) { held_ = 0; since_ = 0; return true; }   // the bass came back into the look it already has: phrases count from here
    tier_ = t; turn_ = 0; held_ = 0; since_ = 0;
    putTier(n_, flash, big);
    hush_ = 0; hushDark_ = false; breath_ = 0;
    show_.cur = show_.next; show_.hasNext = false; show_.runQ = 0;
    show_.dark = false;
    return true;
  }

  void newTrack() {
    chapter();
    scene(S_STILL, n_ + 1);
    bars_ = 0;
  }

  // A new chapter: the next family and the next two colours.
  void chapter() {
    chapterNo_++;
    fam_ = &FAMILIES[(chapterNo_ - 1) % FAMILY_COUNT];
    const Palette& p = PALETTES[(chapterNo_ - 1 + (chapterNo_ - 1) / PALETTE_COUNT) % PALETTE_COUNT];   // the pairing of family and colours moves on each round
    live::hsl(p.a, 0.92f, p.light, A_);
    live::hsl(p.b, 0.95f, p.light + 0.03f, B_);
    for (int j = 0; j < 3; j++) { Bfaint_[j] = (uint8_t)(B_[j] * 0.3f); Bbreak_[j] = (uint8_t)(B_[j] * 0.25f); }
    grooveBars_ = 0;
    lo_ = 0.4f; hi_ = 0.85f;
  }

  void scene(Scene s, uint32_t atBeat) {
    scene_ = s; wanted_ = s; secBar_ = 0; landed_ = false;
    if (s == S_STILL) {
      static const Look still = {parade::RAIN, 4, 40, 0, 0};
      put(still, A_, BLACK, 0, 0.35f, atBeat, "still");
    } else if (s == S_BREAK) {
      put(fam_->brk, A_, Bbreak_, 0, 0.8f, atBeat, "break");
      show_.next.burn = 1;
    }
  }

  // The look of the tier the groove is in. `hit`: the whole line flashes; `land`: a drop.
  void putTier(uint32_t atBeat, bool hit, bool land) {
    static const char* names[3][2] = {{"low", "low, sister"}, {"mid", "mid, sister"}, {"peak", "peak, sister"}};
    const bool sister = turn_ >= 4, mirror = turn_ & 1;   // turned round every 16 bars; the sister after 64
    const Look& l = land ? fam_->land : (sister ? fam_->sister[tier_] : fam_->tier[tier_]);
    static const float levels[3] = {0.55f, 0.7f, 0.85f};
    int extra = (hit ? parade::FX_HIT : 0) | (land ? parade::FX_SPARKLE : 0) | (mirror ? parade::FX_REVERSE : 0);
    // one colour on black while the music is small or middling; the second colour comes in faintly
    // at the top step and in full on a drop
    const uint8_t* b = land ? B_ : (tier_ == T_PEAK ? Bfaint_ : BLACK);
    put(l, A_, b, extra, land ? 1.0f : levels[tier_], atBeat, land ? "drop" : names[tier_][sister]);
    landed_ = land;
  }

  void put(const Look& l, const uint8_t* a, const uint8_t* b, int extraFlags, float level, uint32_t atBeat, const char* what) {
    LiveCue& c = show_.next;
    c = LiveCue();
    c.seq = ++seq_;
    c.cue.type = parade::FX;
    c.cue.effect = l.prog;
    c.cue.set = (uint8_t)(l.flags | extraFlags);
    c.cue.group = (uint8_t)(l.count << 4);
    c.cue.speed = (uint8_t)(l.beats * 4 > 255 ? 255 : l.beats * 4);
    c.cue.brightness = (uint8_t)lroundf(ear::clampf(level, 0.0f, 1.0f) * 255);
    for (int j = 0; j < 3; j++) { c.cue.color[j] = (char)a[j]; c.cue.color[3 + j] = (char)b[j]; }
    c.cue.color[6] = (char)l.width;
    c.startQ = (int32_t)(atBeat << 10);
    markAt_ = atBeat;
    c.lenQ = 0;
    show_.hasNext = true;
    show_.cls = scene_ == S_GROOVE ? (tier_ == T_PEAK ? live::C_HIGH : live::C_MID) : (scene_ == S_BREAK ? live::C_CALM : live::C_STILL);
    what_ = what;
  }

  Show show_;
  uint32_t phraseNo_ = 0, phraseAt_ = 0, markAt_ = 0;
  struct { int scene = S_STILL, tier = T_LOW; bool landed = false; uint32_t phraseNo = 0, phraseAt = 0; } now_;
  uint32_t kickIn_ = 0, lastKick_ = 0, entry_at_ = 0, lastFlash_ = 0;
  uint32_t kickPend_ = 0, bigKick_ = 0, n_ = 0, origin_ = 0, seq_ = 0, lastDrop_ = 0, kickBlock_ = 0, drops_ = 0, breath_ = 0;
  ear::Accent acc_[4];
  float hE_[8] = {0};
  float barLoud_ = 0.5f, drive_ = 0.35f, raw_ = 0, entry_ = 0.08f, lo_ = 0.4f, hi_ = 0.85f;
  int scene_ = S_STILL, wanted_ = S_STILL, secBar_ = 0, bars_ = 0, gb_ = 0, kickRun_ = 0, grooveBars_ = 0;
  int since_ = 0;
  int tier_ = T_LOW, turn_ = 0, held_ = 0, hush_ = 0, detail_ = 0, chapterNo_ = 0;
  bool heardMusic_ = false, hushDark_ = false, landed_ = false;
  const Family* fam_ = &FAMILIES[0];
  const char* what_ = "";
  uint8_t A_[3] = {0, 0, 0}, B_[3] = {0, 0, 0}, Bfaint_[3] = {0, 0, 0}, Bbreak_[3] = {0, 0, 0};
  const uint8_t BLACK[3] = {0, 0, 0};
};

}  // namespace dj
