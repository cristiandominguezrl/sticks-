// Plays a song (16 kHz mono s16le on stdin) through the first listening engine and the second, and
// prints every beat each one announced: "old <ms> <level>" and "new <ms> <index> <held> <bpm>",
// "kick <ms>", "acc <index> kick snare hat loud bass high busy". tools/live/eval.py scores them.
#include <stdio.h>
#include <vector>
#include "old_ear.h"
#include "ear.h"
#include "room.h"

static Room room;

int main() {
  static ear::Ear e;
  int16_t in[ear::BLOCK];
  float x[ear::BLOCK];
  int32_t st[ear::BLOCK * 2];
  uint32_t b = 0;
  while (fread(in, sizeof(int16_t), ear::BLOCK, stdin) == (size_t)ear::BLOCK) {
    for (int i = 0; i < ear::BLOCK; i++) x[i] = in[i] / 32768.0f;
      room.run(x, ear::BLOCK);
      for (int i = 0; i < ear::BLOCK; i++) st[2 * i] = st[2 * i + 1] = (int32_t)lroundf(fmaxf(-1.0f, fminf(0.999f, x[i])) * 8388608.0f) << 8;
    oldear::hear(st);
    float lvl;
    if (oldear::takeBeat(&lvl)) printf("old %.0f %.2f\n", (b + (oldear::lag > 0 ? oldear::LEAD : 0)) * 8.0, lvl);
    e.hear(x);
    if (e.beatNow()) printf("new %.0f %u %d %.1f\n", e.beat().block * 8.0, e.beat().index, e.beat().held ? 1 : 0, e.bpm());
    if (e.kickNow()) printf("kick %.0f %.2f\n", b * 8.0, e.kickLevel());
    if (e.accentReady()) { const ear::Accent& a = e.accent(); printf("acc %u %.2f %.2f %.2f %.2f %.2f %.2f %.0f\n", a.index, a.kick, a.snare, a.hat, a.loud, a.bass, a.high, a.busy); }
    b++;
  }
  return 0;
}
