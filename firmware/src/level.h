// Level lines: thin lines of light at the same heights above the floor on every stick of a group,
// for lining the sticks up by eye (the app's Align screen, docs/interface.md, "Level lines").
// Each stick places the lines from where its own lights are (model::Body), so a stick whose saved
// sizes are off shows its lines too high or too low, and the app corrects the sizes until they meet.
#pragma once

#include <math.h>
#include <stdint.h>
#include "model.h"

namespace level {

const int MAX_LINES = 4;
const float BAND_MM = 12;         // how tall a line is: about one turn of the strip round the stick
const uint32_t LEASE_MS = 6500;   // the app repeats the command; lines end by themselves when it stops

struct Lines {
  int16_t mm[MAX_LINES] = {};     // heights above the floor
  uint8_t n = 0;
  bool picked = false;            // this stick is the one being moved: its lines are yellow
};

// The LED (counted from the bottom, may be a fraction) whose middle is `mm` above the floor.
inline float ledAt(float mm, const model::Body& b, int count) {
  return (mm - b.firstMm) / (float)b.litMm * count - 0.5f;
}

// Paint the lines into a frame of `count` LEDs (three floats each, bottom first), dark between
// them. A line the stick's lights do not reach is shown at the nearest end.
inline void paint(const Lines& l, const model::Body& b, int count, float* frame) {
  for (int i = 0; i < count * 3; i++) frame[i] = 0;
  if (count < 1 || !b.litMm) return;
  const float rgb[3] = {l.picked ? 1.0f : 0.8f, l.picked ? 0.84f : 0.8f, l.picked ? 0.0f : 0.8f};
  float half = BAND_MM / (float)b.litMm * count * 0.5f;
  if (half < 1.5f) half = 1.5f;   // never under three LEDs
  for (int k = 0; k < l.n && k < MAX_LINES; k++) {
    float c = ledAt(l.mm[k], b, count);
    if (c < half) c = half;
    if (c > count - 1 - half) c = count - 1 - half;
    int from = (int)ceilf(c - half), to = (int)floorf(c + half);
    if (from < 0) from = 0;
    if (to > count - 1) to = count - 1;
    for (int i = from; i <= to; i++) { frame[i * 3] = rgb[0]; frame[i * 3 + 1] = rgb[1]; frame[i * 3 + 2] = rgb[2]; }
  }
}

}  // namespace level
