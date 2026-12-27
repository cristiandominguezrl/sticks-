// A rough room between the song's file and the microphone, for the tools here: switched on with
// the environment variable ROOM="gain,noise,echo,highpass" (for example ROOM="0.01,0.0002,0.4,90").
//   gain      the level at the microphone against the file's (a stick near a speaker measured
//             about 0.001 to 0.003 on 2026-11-26; a file is about 0.1 to 0.3)
//   noise     the room's and the microphone's own hiss (a quiet room measured about 0.0002)
//   echo      how much of the sound comes back off the walls (0: none; two echoes, 47 and 83 ms)
//   highpass  the speaker's lowest note in Hz (a small Bluetooth speaker: 80 to 120)
// It is a guess at a room, not a measurement of one.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>

struct Room {
  bool on = false;
  float gain = 1, noise = 0, echo = 0, hp = 0;
  float lp1 = 0, lp2 = 0;
  static const int D = 2048;
  float line[D] = {0};
  int at = 0;
  uint32_t rng = 2463534242u;
  Room() {
    const char* r = getenv("ROOM");
    if (r && sscanf(r, "%f,%f,%f,%f", &gain, &noise, &echo, &hp) >= 1) on = true;
  }
  float white() {   // about unit variance
    float s = 0;
    for (int i = 0; i < 4; i++) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; s += (rng >> 8) / 8388608.0f - 1.0f; }
    return s * 0.866f;
  }
  void run(float* x, int n) {
    if (!on) return;
    const float k = hp > 0 ? 1.0f - expf(-2.0f * (float)M_PI * hp / 16000.0f) : 0;
    for (int i = 0; i < n; i++) {
      float v = x[i];
      if (hp > 0) { lp1 += (v - lp1) * k; lp2 += (lp1 - lp2) * k; v -= lp2; }       // two poles: the speaker's bottom end
      const float back = echo * (0.6f * line[(at - 752 + D) % D] + 0.4f * line[(at - 1328 + D) % D]);
      v += back;
      line[at] = v; at = (at + 1) % D;
      x[i] = v * gain + noise * white();
    }
  }
};
