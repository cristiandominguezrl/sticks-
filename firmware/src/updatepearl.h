// A status light for one controller. Inputs are acknowledged byte progress and
// the instant the installation succeeded. All heights are relative to the floor.
#pragma once
#include <stdint.h>
#include <math.h>

namespace pearl {
struct Transfer {
  enum Phase { IDLE, WRITING, DONE } phase = IDLE;
  uint32_t serial = 0;
  uint32_t at = 0;
  float target = 0;
  void start() { ++serial; target = 0; phase = WRITING; }
  void accept(float fraction) {
    if (phase == WRITING && fraction > target) target = fraction > 1 ? 1 : fraction;
  }
  void complete(uint32_t now) {
    if (phase == WRITING) { phase = DONE; at = now; target = 1; }
  }
  void cancel() { phase = IDLE; target = 0; }
};

inline float ease(float t) {
  if (t <= 0) return 0;
  if (t >= 1) return 1;
  return t*t*(3-2*t);
}
inline float bell(float x) {
  if (x <= -1 || x >= 1) return 0;
  float b = 1-x*x;
  return b*b;
}

struct Motion {
  uint32_t serial = 0, first = 0, last = 0;
  float head = 0, landing = 0;
  bool started = false, finishing = false, dark = false;

  // Limit transmissions while writing flash. The normal frame rate is available
  // for the short finish. Never resend a black frame while waiting to restart.
  bool draw(const Transfer& s, uint32_t now, int n, float* rgb) {
    if (s.phase == Transfer::IDLE || n < 1) return false;
    const bool fresh = !started || serial != s.serial;
    if (fresh) {
      started = true; serial = s.serial; first = last = now;
      head = 0; finishing = dark = false;
    }
    const bool done = s.phase == Transfer::DONE;
    const uint32_t ms = now-last;
    if (dark || (!fresh && done == finishing && ms < (done ? 20u : 66u))) return false;
    last = now;
    const uint32_t endMs = done ? now-s.at : 0;
    if (done) {
      if (!finishing) { finishing = true; landing = head; }
      // The header and image passed the updater. Reach the tip before the return.
      head = landing + (1-landing)*ease(endMs/190.0f);
      dark = endMs >= 830;
    } else {
      // A burst of packets cannot teleport the pearl. No extrapolation on a stall.
      const float dt = (ms < 100 ? ms : 100)*0.001f;
      const float gap = s.target-head;
      const float step = gap*dt/(0.115f+dt);
      if (gap > 0) head += gap < 0.0001f ? gap : fminf(step,0.34f*dt);
    }
    // Leave headroom for the halo when the trail fills the longest strips.
    // Apply once by length so the whole trail never pulses with the pearl.
    const float supply = n > 600 ? 3000.0f : 2600.0f;
    const float level = fminf(1.0f,sqrtf((supply-n-120.0f)/(20*n*0.090f)));
    const float enter = level*(0.30f+0.70f*ease((now-first)/240.0f));
    const float turn = ease((endMs-60.0f)/205.0f);
    const float returnY = 1.14f-1.30f*ease((endMs-180.0f)/650.0f);
    const float pos = 0.008f+0.984f*head;
    const float breath = 0.94f-0.06f*cosf((now-first)*0.0024f);
    const float scale = 1.0f/n;
    for (int i=0;i<n;++i) {
      const float x = (i+0.5f)*scale, d = pos-x;
      // Azure at the foot, turquoise just below the gold. Leave the unfilled
      // part completely dark. The softer outer glow straddles the progress mark.
      const float bed = ease((d+0.008f)*16.0f);
      const float sea = bed*(0.25f+0.75f*ease(1-d*1.9f));
      const float halo = bell(d*10.4f)*breath;
      const float bead = bell(d*30.0f)*breath;
      const float gold = (1-turn)*(0.25f*halo+0.49f*bead);
      const float mint = turn*bell((x-returnY)*6.1f);
      const float fade = dark ? 0 : enter*ease((returnY+0.14f-x)*4.2f);
      rgb[3*i]   = fade*(0.042f*bed+gold+0.17f*mint);
      rgb[3*i+1] = fade*(0.038f*bed+0.15f*sea+0.71f*gold+0.26f*mint);
      rgb[3*i+2] = fade*(0.182f*bed+0.27f*gold+0.14f*mint);
    }
    return true;
  }
};
} // namespace pearl
