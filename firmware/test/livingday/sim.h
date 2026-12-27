// A stick on a computer: one effect drawn the way src/lights.cpp draws it today (0.9.13-dmx-groups),
// down to the bytes the strip is sent. Used by test/livingday and by its picture maker (frames.cpp).
//
// Copied from src/lights.cpp, which needs the hardware: the current limit (worked out as at full
// brightness, compose::fullDemand; on a long stick it drops at once and comes back over a third of a
// second), gamma 2, and toByte (a long stick dithers from step 24 up and rounds below). A long stick
// paints three pictures a frame (motion blur, compose::render) with the quick maths; a short one
// paints one with the exact maths, as on the sticks. Times are exact, with no Wi-Fi or radio.
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "../../src/compose.h"

namespace sim {

const float MA_PER_CHANNEL = 20.0f, MA_IDLE_PER_LED = 1.0f, MA_CONTROLLER = 120.0f;

struct Stick {
  int n;              // LEDs
  float supply;       // mA
  bool longStick;     // more than 600 LEDs
  float fps;          // frames a second it reaches (long 30, Stick 8 33, short 50)
};
const Stick BIG = {1008, 3000, true, 30};      // Stick 1 (CD14)
const Stick EIGHT = {900, 3000, true, 33.3f};  // Stick 8
const Stick SHORT = {389, 2600, false, 50};    // a party stick

struct Frame {
  uint8_t px[1200 * 3];  // bytes as sent, bottom LED first
  float limit;           // the current limit applied, 0..1
  float ma;              // what the LEDs draw, mA, with the idle LEDs and the controller
  float full;            // the effect's light at full brightness (compose)
};

class Runner {
 public:
  Runner(const Stick& s, const fx::Effect* e, float brightness) : s_(s), e_(e), bri_(brightness) {}
  // a chosen colour (r, g, b 0..1) instead of the effect's own
  void color(float r, float g, float b) { hasColor_ = true; col_[0] = r; col_[1] = g; col_[2] = b; }
  // Living Day's settings: wake and bed times, the date, a celebration (cel < 0: none)
  void day(float wake, float bed, int date) { wake_ = wake; bed_ = bed; date_ = date; }
  void position(int index, int count) { index_ = index; count_ = count; }
  void celebrate(float cel, int form, float r = -1, float g = 0, float b = 0) { cel_ = cel; form_ = form; cc_[0] = r; cc_[1] = g; cc_[2] = b; }

  // Draws the frame shown at effect time t (seconds, speed 1) and time of day `wall` (minutes after
  // midnight, -1 none). Frames must come in order, 1 / fps apart, for the limit's easing.
  void frame(float t, float wall, Frame* f) {
    compose::Look L;
    L.cur = L.prev = e_;
    L.mix = 1;
    L.c.t = t;
    L.c.wall = wall;
    L.c.k = index_; L.c.gx = count_ > 1 ? (float)index_ / (float)(count_ - 1) : 0.5f; L.c.gn = count_;
    L.c.wake = wake_; L.c.bed = bed_; L.c.day = date_;
    L.c.cel = cel_; L.c.celForm = form_;
    for (int k = 0; k < 3; k++) L.c.celCol[k] = cc_[k];
    L.c.hasColor = hasColor_;
    for (int k = 0; k < 3; k++) L.c.color[k] = col_[k];
    L.c.fast = s_.longStick;
    L.c.bn = 0;
    for (int i = 0; i < 4; i++) { L.age[i] = 99; L.c.ba[i] = 99; L.c.bl[i] = 0; }
    L.together = true; L.sharedRate = 1; L.ownRate = 1;
    L.gain = powf(bri_, 1.1f);
    L.centre = 0;
    const int K = s_.longStick ? compose::MAX_BLUR : 1;
    const float window = 1.0f / s_.fps;
    const float full = compose::render(L, K, window, s_.n, out_, acc_);
    // currentLimit()
    float sum = 0;
    for (int i = 0; i < s_.n * 3; i++) { float v = out_[i] < 1.0f ? out_[i] : 1.0f; sum += v * v; }
    sum = compose::fullDemand(sum, full, L.gain);
    const float need = sum * MA_PER_CHANNEL + s_.n * MA_IDLE_PER_LED + MA_CONTROLLER;
    const float budget = s_.supply - s_.n * MA_IDLE_PER_LED - MA_CONTROLLER;
    float want = need <= s_.supply ? 1.0f : budget / (sum * MA_PER_CHANNEL);
    // show(): the long stick's eased limit
    if (want <= limitNow_ || !s_.longStick) limitNow_ = want;
    else { const float since = 1.0f / s_.fps; limitNow_ += (want - limitNow_) * (since * 3.0f < 1.0f ? since * 3.0f : 1.0f); }
    const float limit = limitNow_;
    frameNo_++;
    float light = 0;
    for (int i = 0; i < s_.n; i++) {
      const uint32_t ph = ((uint32_t)i * 2654435761u) >> 30;
      for (int k = 0; k < 3; k++) {
        float v = out_[i * 3 + k]; v = v < 1.0f ? v : 1.0f;
        const uint8_t b = toByte(v * v * limit * 255, ph + k);
        f->px[i * 3 + k] = b;
        light += b / 255.0f;
      }
    }
    f->limit = limit;
    f->ma = light * MA_PER_CHANNEL + s_.n * MA_IDLE_PER_LED + MA_CONTROLLER;
    f->full = full;
  }

 private:
  uint8_t toByte(float v, uint32_t phase) const {
    static const float THRESH[4] = {0.125f, 0.625f, 0.375f, 0.875f};
    if (v >= 255) return 255;
    const int lo = (int)v;
    const float fr = v - lo;
    if (!s_.longStick) return (uint8_t)(v + 0.5f);
    if (lo >= 24) return (uint8_t)(fr > THRESH[(frameNo_ + phase) & 3] ? lo + 1 : lo);
    return (uint8_t)(fr >= 0.5f ? lo + 1 : lo);
  }
  Stick s_;
  const fx::Effect* e_;
  float bri_;
  bool hasColor_ = false;
  float col_[3] = {0, 0, 0};
  float limitNow_ = 1;
  float wake_ = -1, bed_ = -1, cel_ = -1, cc_[3] = {-1, 0, 0};
  int date_ = -1, form_ = 0;
  int index_ = 0, count_ = 1;
  uint32_t frameNo_ = 0;
  float out_[1200 * 3], acc_[1200 * 3];
};

}  // namespace sim
