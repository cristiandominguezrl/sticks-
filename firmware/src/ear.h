// The listening engine, second version: what a stick can tell about music from its microphone.
// Plain C++ with no hardware in it, so the same code runs on the stick (src/audio.cpp feeds it the
// microphone) and on a computer (tools/live plays a song file through it and test/ear checks it
// against songs whose beats are known).
//
// The first engine (0.9.14, kept as tools/live/old_ear.h for comparison) heard one thing: a beat.
// This one hears, from the same 16 kHz microphone and at about the same cost:
//
//   - three parts of the sound apart: low (the kick and the bass, under about 160 Hz), middle
//     (snares, claps, voices, 300 Hz to 2.5 kHz) and high (hats and air, over 4 kHz)
//   - the tempo from eight seconds of history instead of four, and it keeps counting through a
//     breakdown: when the drums stop but music still plays, the beat carries on at the tempo it
//     had, for up to a minute, so the lights are still on the grid when the kick comes back
//   - every beat numbered, and for each one whether a kick, a snare or hats were on it
//   - how loud the music is against the loudest it has been in the last minutes, and how much of
//     it is bass: what tells a verse from a drop
//   - the moment a kick comes back after a stretch without one (a drop), within one block (8 ms)
//
// What it cannot know is what comes next. The director (src/live.h) deals with that.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace ear {

const int RATE = 16000;
const int BLOCK = 128;                    // 8 ms
const float BLOCK_MS = 8.0f;
const int HIST = 1024;                    // blocks of history the tempo is read from: 8.2 s
static_assert((HIST & (HIST - 1)) == 0, "the history is a ring whose size is a power of two");
const int LAG_MIN = 38, LAG_MAX = 125;    // 304 ms to 1 s between beats: 197 down to 60 a minute
const float LEAD = 2.0f;                  // blocks: a beat is announced this early
const float FLOOR = 0.0006f;              // below this the room counts as quiet (measured on a Mini, 2026-11-26)
const int COAST_BLOCKS = 7500;            // a tempo is carried this long through music with no pulse: 60 s

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// One beat, as far as it is known when the next block after it has been heard.
struct Beat {
  uint32_t index = 0;       // counts up from 1; 0: none yet
  uint32_t block = 0;       // the block it fell on
  float periodMs = 0;       // the time between beats at this moment
  bool held = false;        // the pulse was not heard, the beat is carried on from the tempo before
};

// What the beat before the newest one turned out to have on it (known a few blocks after it).
struct Accent {
  uint32_t index = 0;
  float kick = 0, snare = 0, hat = 0;   // how far each part rose on the beat, 0..1
  float loud = 0;                       // the music's level over that beat, against the loudest of the last minutes, 0..1
  float bass = 0;                       // the low part's level, the same way
  float high = 0;                       // the high part's
  float busy = 0;                       // onsets in the beat (1: only the beat itself; 4: sixteenths)
};

class Ear {
 public:
  // One block of sound, BLOCK samples, -1..1.
  void hear(const float* x) {
    float sL = 0, sM = 0, sH = 0, sAll = 0;
    for (int i = 0; i < BLOCK; i++) {
      float v = x[i];
      dc_ += (v - dc_) * 0.02f;                 // the microphone's offset and rumble below about 50 Hz
      v -= dc_;
      lo1_ += (v - lo1_) * 0.061f;              // twice through a 160 Hz low-pass: the kick and the bass
      lo2_ += (lo1_ - lo2_) * 0.061f;
      m1_ += (v - m1_) * 0.625f;                // under 2.5 kHz ...
      m2_ += (v - m2_) * 0.111f;                // ... less what is under 300 Hz: snares, claps, voices
      h1_ += (v - h1_) * 0.79f;                 // over 4 kHz: hats
      const float mid = m1_ - m2_, high = v - h1_;
      sAll += v * v; sL += lo2_ * lo2_; sM += mid * mid; sH += high * high;
    }
    const float all = sqrtf(sAll / BLOCK);
    const float e[3] = {sqrtf(sL / BLOCK) * 2.0f, sqrtf(sM / BLOCK), sqrtf(sH / BLOCK) * 2.5f};
    blocks_++;
    level_ = all;

    wide_ += (all - wide_) * 0.15f;             // the whole sound over about 50 ms
    slow_ += (all - slow_) * 0.004f;            // and over about 2 s
    // music: above the floor now, or a little under it while the last seconds were above it (a
    // quiet moment inside a song heard from across a room is still the song)
#ifndef EAR_QUIET
#define EAR_QUIET 0.5f
#endif
    const bool music = wide_ > FLOOR || (slow_ > FLOOR && wide_ > FLOOR * EAR_QUIET);
    quiet_ = music ? 0 : quiet_ + 1;
    // the loudest the music has been lately: falls away over about two minutes, so a quiet song
    // after a loud one is not read as a breakdown for ever
    ref_ = slow_ > ref_ ? slow_ : ref_ * 0.99996f;
    if (ref_ < FLOOR * 2) ref_ = FLOOR * 2;

    // How sharply each part rose, against the usual level of the three together: a part that is
    // nearly silent (the low part on a phone's speaker, or in a breakdown) then counts for nothing,
    // instead of its noise being blown up to the size of a beat.
    const float usualAll = usual_[0] + usual_[1] + usual_[2] + 0.00001f;
    float flux[3];
    for (int b = 0; b < 3; b++) {
      const float before = quick_[b];
      quick_[b] += (e[b] - quick_[b]) * 0.4f;
      flux[b] = music ? clampf((quick_[b] - before) / usualAll * 1.6f, 0.0f, 3.0f) : 0.0f;
      usual_[b] += (e[b] - usual_[b]) * 0.016f;
      band_[b] += (e[b] - band_[b]) * 0.03f;            // about a quarter second: the part's level now
      if (b == 0) bassSlow_ += (e[0] - bassSlow_) * 0.003f;   // the low part over about 2.5 s: what a drop jumps out of
      bref_[b] = band_[b] > bref_[b] ? band_[b] : bref_[b] * 0.99996f;
      if (bref_[b] < 0.00002f) bref_[b] = 0.00002f;
    }
    // The pulse is looked for in the low and the middle part together. A phone's speaker has
    // nothing in the low part, a big speaker outdoors has mostly that: whichever carries the beat
    // carries it here. Hats would put beats between the beats and count for little.
    const float rise = clampf(flux[0] + 0.6f * flux[1] + 0.1f * flux[2], 0.0f, 3.0f);
    // for where the beats fall the kick counts double: the bass between the kicks rises too
    onset_[at_] = rise;
    phase_[at_] = rise + flux[0];
    lowFlux_[at_] = (uint8_t)(flux[0] * 85); midFlux_[at_] = (uint8_t)(flux[1] * 85); highFlux_[at_] = (uint8_t)(flux[2] * 85);
    at_ = (at_ + 1) % HIST;
    recent_ = rise > recent_ * 0.99f ? rise : recent_ * 0.99f;

    // sums over the running beat, for its accent
    accLoud_ += wide_; accBass_ += band_[0]; accHigh_ += band_[2]; accN_++;
    if (rise > 0.2f && !inOnset_) { onsetsInBeat_++; inOnset_ = true; }
    if (rise < 0.08f) inOnset_ = false;

    kickNow_ = false;
    // a kick: the low part jumps well clear of where it has been
    if (music && flux[0] > 0.2f && quick_[0] > usual_[0] * 1.25f && blocks_ - lastKick_ > 20) {
      lastKick_ = blocks_;
      kickNow_ = true;
      kickLevel_ = clampf(quick_[0] / (bref_[0] + 0.00001f), 0.0f, 1.0f);
    }

    if (quiet_ > 190) {                           // a second and a half of quiet: the music stopped
      if (lag_ > 0) { lag_ = 0; sure_ = 0; weak_ = 0; coast_ = 0; found_ = 0; }
      stopped_ = true;
    } else {
      scan();                                     // one beat spacing looked at a block
      if (blocks_ - estimatedAt_ >= 48) {         // about every 0.4 s
        estimatedAt_ = blocks_;
        follow();
      }
    }

    beatNow_ = false;
    if (lag_ > 0) {
      if ((float)blocks_ + LEAD >= nextBeat_) {
        closeBeat();
        beat_.index = ++count_;
        beat_.block = (uint32_t)(nextBeat_ + 0.5f);
        beat_.periodMs = lag_ * BLOCK_MS;
        beat_.held = coast_ > 0;
        // The spacing measured over the last 16 beats, while the pulse is clear and nothing has
        // jumped: finer than the history's own steps (one block in sixty is 2 beats a minute),
        // and what the beat is carried on with when the drums stop.
        ring_[ringAt_] = nextBeat_; ringAt_ = (ringAt_ + 1) % 17;
        if (clean_ < 1000) clean_++;
        if (clean_ > 16 && strong_) {
          const float measured = (nextBeat_ - ring_[ringAt_]) / 16;
          if (fabsf(measured - lag_) < lag_ * 0.03f) {
            solid_ = solid_ > 0 ? solid_ + (measured - solid_) * 0.3f : measured;
            lag_ += (solid_ - lag_) * 0.3f;
          }
        }
        nextBeat_ += lag_;
        beatNow_ = true;
      }
    }
    accentReady_ = false;
    // the accent of a beat is read once the blocks just after it are in
    if (pending_ && blocks_ >= pendingBlock_ + 7) { readAccent(); pending_ = false; accentReady_ = true; }
  }

  // ---- what was heard ----
  bool beatNow() const { return beatNow_; }           // a beat is due LEAD blocks from this one
  const Beat& beat() const { return beat_; }
  bool accentReady() const { return accentReady_; }   // the beat before has been read
  const Accent& accent() const { return accent_; }
  bool kickNow() const { return kickNow_; }           // a kick started in this block
  float kickLevel() const { return kickLevel_; }
  bool music() const { return quiet_ == 0; }
  bool stopped() { const bool s = stopped_; stopped_ = false; return s; }   // the music stopped since last asked
  bool locked() const { return lag_ > 0; }
  bool coasting() const { return coast_ > 0; }
  float bpm() const { return lag_ > 0 ? 60000.0f / (lag_ * BLOCK_MS) : 0; }
  float sure() const { return sure_; }
  float periodBlocks() const { return lag_; }
  float nextBeatBlock() const { return nextBeat_; }
  uint32_t blocks() const { return blocks_; }
  float level() const { return level_; }
  float wide() const { return wide_; }
  float loud() const { return clampf(slow_ / ref_, 0.0f, 1.0f); }           // over 2 s, against the loudest lately
  float loudNow() const { return clampf(wide_ / ref_, 0.0f, 1.5f); }         // over 50 ms
  float part(int b) const { return clampf(band_[b] / bref_[b], 0.0f, 1.0f); }   // 0 low, 1 middle, 2 high
  float partNow(int b) const { return clampf(quick_[b] / bref_[b], 0.0f, 1.5f); }
  // how sharply a part rose in the newest block (0 low, 1 middle, 2 high): what a clap or a hat is read from
  float rose(int b) const { const uint8_t* h = b == 0 ? lowFlux_ : (b == 1 ? midFlux_ : highFlux_); return h[(at_ - 1 + HIST) % HIST] / 85.0f; }
  float bassBefore() const { return clampf(bassSlow_ / bref_[0], 0.0f, 1.0f); }   // the low part over the last seconds

  // A kick the director takes as the first beat after a breakdown: the beat grid is moved onto it
  // at once instead of over the next seconds.
  void landOn(uint32_t block) {
    if (lag_ <= 0) return;
    nextBeat_ = (float)block + lag_;
    count_++;
    beat_.index = count_; beat_.block = block; beat_.periodMs = lag_ * BLOCK_MS; beat_.held = false;
    coast_ = 0; moved_ = 0;
    pending_ = true; pendingBlock_ = block; pendingIndex_ = count_;
    accLoud_ = accBass_ = accHigh_ = 0; accN_ = 0; onsetsInBeat_ = 0;
  }

 private:
  float past(const uint8_t* h, int back) const { return h[(at_ - 1 - back + 2 * HIST) % HIST] / 85.0f; }

  void closeBeat() {
    // the beat that ends here: remember where it was so its accent can be read
    if (count_ > 0) {
      lastLoud_ = accN_ ? accLoud_ / accN_ / ref_ : 0;
      lastBass_ = accN_ ? accBass_ / accN_ / bref_[0] : 0;
      lastHigh_ = accN_ ? accHigh_ / accN_ / bref_[2] : 0;
      lastBusy_ = (float)onsetsInBeat_;
    }
    accLoud_ = accBass_ = accHigh_ = 0; accN_ = 0; onsetsInBeat_ = 0;
    pending_ = true; pendingBlock_ = (uint32_t)(nextBeat_ + 0.5f); pendingIndex_ = count_ + 1;
  }

  void readAccent() {
    // the most each part rose around the beat: from two blocks before it to six after (a rise is
    // heard a few blocks after the sound that made it)
    const int back0 = (int)(blocks_ - pendingBlock_);
    float k = 0, s = 0, h = 0;
    for (int d = -6; d <= 2; d++) {
      const int back = back0 + d;
      if (back < 0 || back >= HIST) continue;
      const float a = past(lowFlux_, back), b = past(midFlux_, back), c = past(highFlux_, back);
      if (a > k) k = a;
      if (b > s) s = b;
      if (c > h) h = c;
    }
    accent_.index = pendingIndex_;
    // (measured on dance tracks: a kick in a full section reads 0.2 to 0.3 here, where the bass
    // under it keeps the usual level up; a beat with no kick under 0.1)
    accent_.kick = clampf(k / 0.4f, 0.0f, 1.0f);
    accent_.snare = clampf(s / 0.4f, 0.0f, 1.0f);
    accent_.hat = clampf(h / 0.4f, 0.0f, 1.0f);
    // levels of the beat that just ended belong to the beat before this accent's; near enough
    accent_.loud = clampf(lastLoud_, 0.0f, 1.0f);
    accent_.bass = clampf(lastBass_, 0.0f, 1.0f);
    accent_.high = clampf(lastHigh_, 0.0f, 1.0f);
    accent_.busy = lastBusy_;
  }

  // The history compared with itself shifted by L blocks.
  float corr(int L) const {
    float sum = 0;
    for (int i = L; i < HIST; i++) sum += on(i) * on(i - L);
    return sum / (HIST - L);
  }
  // Ordinary tempos are preferred when half or double fits as well: centred on 125 a minute, where
  // most music people dance to sits.
  static float prior(float L) { const float oct = log2f(L / 60.0f); return expf(-0.5f * oct * oct / 0.32f); }

  // Looks at one beat spacing each block, all of them in turn (0.7 s for the round). Music with a
  // steady pulse matches itself at the beat's spacing AND at twice and three times it; a spacing
  // that only fits by accident (seven sixteenths, say) does not. The first engine looked at the
  // spacing alone, and only near the tempo it already had, so a wrong tempo was kept for good.
  void scan() {
    const int L = scanL_;
    raw_[L] = corr(L);
    comb_[L] = raw_[L] + 0.5f * corr(2 * L) + 0.25f * corr(3 * L);
    if (++scanL_ <= LAG_MAX) return;
    scanL_ = LAG_MIN;
    float power = 0;
    for (int i = 0; i < HIST; i++) power += on(i) * on(i);
    power /= HIST;
    if (power < 0.0005f) return;
    int best = 0;
    float bestScore = 0;
    for (int l = LAG_MIN + 1; l < LAG_MAX; l++) {
      if (raw_[l] < raw_[l - 1] || raw_[l] < raw_[l + 1]) continue;      // tops of the curve only
      const float sc = comb_[l] * prior((float)l);
      if (sc > bestScore) { bestScore = sc; best = l; }
    }
    if (!best) return;
    const float fit = raw_[best] / power;
    if (lag_ <= 0) {
      found_ += (fit - found_) * 0.5f;
      if (found_ < 0.3f || fit < 0.3f) return;
      lag_ = top(best);
      sure_ = fit; weak_ = 0; coast_ = 0; rival_ = 0; clean_ = 0; solid_ = 0; strong_ = fit >= STRONG;
      place(true);
      return;
    }
    // A tempo is held. Another one has to fit clearly better for several rounds in a row to take
    // its place: about five seconds.
    const int cur = (int)(lag_ + 0.5f);
    const float mine = cur > LAG_MIN && cur < LAG_MAX ? fmaxf(comb_[cur], fmaxf(comb_[cur - 1], comb_[cur + 1])) * prior(lag_) : 0;
    if (fabsf(best - lag_) > lag_ * 0.06f && bestScore > mine * 1.3f && fit > 0.3f) {
      if (rival_ && abs(best - rivalL_) <= 2) { if (++rival_ >= 7) { lag_ = top(best); rival_ = 0; weak_ = 0; coast_ = 0; clean_ = 0; solid_ = 0; place(true); } }
      else { rival_ = 1; rivalL_ = best; }
    } else rival_ = 0;
  }

  // the exact spacing lies between whole blocks: the top of the curve through three points
  float top(int best) const {
    const float y0 = raw_[best - 1], y1 = raw_[best], y2 = raw_[best + 1];
    const float bend = y0 - 2 * y1 + y2;
    return clampf(best + (bend < 0 ? 0.5f * (y0 - y2) / bend : 0.0f), best - 0.5f, best + 0.5f);
  }

  // Keeps a held tempo on the music: the spacing a little, then where the beats fall.
  void follow() {
    if (lag_ <= 0) return;
    float power = 0;
    for (int i = 0; i < HIST; i++) power += on(i) * on(i);
    power /= HIST;
    const int c = (int)(lag_ + 0.5f);
    int best = c;
    if (power >= 0.0005f) {
      for (int L = c - 2; L <= c + 2; L++) { if (L < LAG_MIN - 1 || L > LAG_MAX + 1) continue; raw_[L] = corr(L); }
      for (int L = c - 1; L <= c + 1; L++) if (L >= LAG_MIN && L <= LAG_MAX && raw_[L] > raw_[best]) best = L;
    }
    const float now_ = power >= 0.0005f ? raw_[best] / power : 0;
    sure_ += (now_ - sure_) * 0.5f;
    weak_ = now_ < 0.3f ? weak_ + 1 : 0;
    strong_ = now_ >= STRONG;
    if (weak_ == 5 && solid_ > 0 && fabsf(solid_ - lag_) < lag_ * 0.04f) lag_ = solid_;
    if (weak_ >= 5) {
      // The pulse has not been heard for two seconds, but music still plays (or the quiet branch
      // would have run): the beat is carried on as it was, and nothing is moved, until the pulse
      // is back or a minute has gone.
      if (++coast_ * 48 > COAST_BLOCKS) { lag_ = 0; sure_ = 0; weak_ = 0; coast_ = 0; found_ = 0; }
      return;
    }
    if (weak_ > 0) return;        // one doubtful reading moves nothing
    // the pulse is back after a stretch carried on blind: the beat goes where it is now, at once
    const bool back = coast_ > 0 && strong_;
    coast_ = 0;
    // Between "clearly there" and "not there" (a breakdown with a melody but no drums fits a
    // little at many spacings) the tempo is left alone and the beat only nudged.
    if (strong_ && best > LAG_MIN && best < LAG_MAX && clean_ <= 16) lag_ += (top(best) - lag_) * 0.06f;
    place(false, back);
  }

  // Where the beats fall: the position that collects the most rises when stepped back through the
  // history at the beat's spacing. The newest two seconds count double: after a breakdown the beat
  // is where the kick is now.
  void place(bool fresh, bool snap = false) {
    const int steps = (int)(lag_ + 0.5f);
    int where = 0;
    float most = -1;
    for (int p = 0; p < steps; p++) {
      float sum = 0;
      for (float back = (float)p; back < HIST - 2; back += lag_) {
        const int i = HIST - 1 - (int)(back + 0.5f);
        const float v = ph(i) + 0.5f * (ph(i - 1) + (i + 1 < HIST ? ph(i + 1) : 0));
        sum += back < 250 ? 2 * v : v;
      }
      if (sum > most) { most = sum; where = p; }
    }
    // a rise is heard DELAY blocks after the sound that made it (the followers take that long)
    const float lastOne = (float)blocks_ - where - DELAY;
    if (fresh) {
      nextBeat_ = lastOne + lag_;
      moved_ = 0;
    } else {
      float off = fmodf(lastOne - nextBeat_, lag_);
      if (off > lag_ / 2) off -= lag_;
      if (off < -lag_ / 2) off += lag_;
      if (snap) { nextBeat_ += off; moved_ = 0; if (fabsf(off) > 3) clean_ = 0; }
      else if (fabsf(off) <= 3) { nextBeat_ += off * (strong_ ? 0.4f : 0.15f); moved_ = 0; }
      else if (!strong_) moved_ = 0;
      else if (moved_ && fabsf(off - movedBy_) <= 3) { if (++moved_ >= 3) { nextBeat_ += off; moved_ = 0; clean_ = 0; } }
      else { moved_ = 1; movedBy_ = off; }
    }
    // (a whole beat stepped over or back is not a change of tempo: the 16-beat measure starts again)
    while (nextBeat_ <= (float)blocks_ + LEAD) { nextBeat_ += lag_; clean_ = 0; }
    while (nextBeat_ > (float)blocks_ + LEAD + lag_ + 1) { nextBeat_ -= lag_; clean_ = 0; }
  }

  static constexpr float DELAY = 3.0f;
  #ifndef EAR_STRONG
#define EAR_STRONG 0.36f
#endif
  static constexpr float STRONG = EAR_STRONG;   // how well the history has to repeat for the pulse to count as clearly there

  float dc_ = 0, lo1_ = 0, lo2_ = 0, m1_ = 0, m2_ = 0, h1_ = 0;
  float quick_[3] = {0, 0, 0}, usual_[3] = {0, 0, 0}, band_[3] = {0, 0, 0}, bref_[3] = {0.00002f, 0.00002f, 0.00002f};
  float bassSlow_ = 0, wide_ = 0, slow_ = 0, ref_ = FLOOR * 2, level_ = 0, recent_ = 0;
  // rings of HIST: the oldest is at at_. (Until 0.9.48 each was kept twice over so that the history
  // lay in a row, which cost the listening stick 8 kB it needs elsewhere.)
  float onset_[HIST] = {0}, phase_[HIST] = {0};
  float on(int i) const { return onset_[(at_ + i) & (HIST - 1)]; }      // i: 0 the oldest, HIST - 1 the newest
  float ph(int i) const { return phase_[(at_ + i) & (HIST - 1)]; }
  uint8_t lowFlux_[HIST] = {0}, midFlux_[HIST] = {0}, highFlux_[HIST] = {0};
  float raw_[LAG_MAX + 3] = {0}, comb_[LAG_MAX + 3] = {0};
  int scanL_ = LAG_MIN, rival_ = 0, rivalL_ = 0;
  float found_ = 0, solid_ = 0, ring_[17] = {0};
  int ringAt_ = 0, clean_ = 0;
  bool strong_ = false;
  int at_ = 0;
  uint32_t blocks_ = 0, quiet_ = 0, estimatedAt_ = 0, lastKick_ = 0;
  float lag_ = 0, sure_ = 0, nextBeat_ = 0, movedBy_ = 0;
  int weak_ = 0, moved_ = 0, coast_ = 0;
  bool beatNow_ = false, kickNow_ = false, accentReady_ = false, stopped_ = false, inOnset_ = false;
  float kickLevel_ = 0;
  uint32_t count_ = 0;
  Beat beat_;
  Accent accent_;
  bool pending_ = false;
  uint32_t pendingBlock_ = 0, pendingIndex_ = 0;
  float accLoud_ = 0, accBass_ = 0, accHigh_ = 0, lastLoud_ = 0, lastBass_ = 0, lastHigh_ = 0, lastBusy_ = 0;
  int accN_ = 0, onsetsInBeat_ = 0;
};

}  // namespace ear
