// The ten effects added with the music-driven show, side by side on four sticks each, at 120 beats
// a minute with a kick on every beat: 32 seconds (16 bars), 50 frames a second, 1280x720 rgb24 on
// stdout. tools/live/make_reel.sh turns it into a video.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <vector>

#include "livewire.h"

int main() {
  static const char* IDS[10] = {"s-helix", "s-rain", "s-towers", "s-snake", "s-shatter", "s-ladder", "s-tide", "s-zipper", "s-echo", "s-sunrise"};
  const int W = 1280, H = 720, STICKS = 4, LEDS = 60, LED_H = 4, CELL_W = 256, CELL_H = 360, STICK_W = 10, GAP = 34;
  std::vector<unsigned char> img((size_t)W * H * 3);
  const uint8_t A[3] = {255, 150, 40}, B[3] = {255, 70, 150};
  for (int frame = 0; frame < 32 * 50; frame++) {
    memset(img.data(), 0, img.size());
    const float seconds = frame / 50.0f;
    for (int e = 0; e < 10; e++) {
      const livewire::Entry* en = livewire::entry(IDS[e]);
      live::Show s;
      s.beat = (uint32_t)(seconds * 2); s.beatBlock = s.beat * 62.5f; s.period = 62.5f;
      s.feel.kickAge = (int32_t)(fmodf(seconds * 2, 1.0f) * 500);
      const float blk = seconds * 125.0f;
      livewire::heldCue(*en, A, B, live::beatQ(s, blk), s.cur);
      const int cx = (e % 5) * CELL_W, cy = (e / 5) * CELL_H;
      for (int p = 0; p < STICKS; p++) {
        parade::ShowFrame f;
        const float level = live::prep(s, blk, p + 1, STICKS, LEDS, f);
        const int x0 = cx + (CELL_W - (STICKS * STICK_W + (STICKS - 1) * GAP)) / 2 + p * (STICK_W + GAP);
        for (int i = 0; i < LEDS; i++) {
          float out[3];
          parade::showPixel(f, i, LEDS, out);
          unsigned char c[3];
          for (int j = 0; j < 3; j++) { float v = out[j] * level; v = v < 0 ? 0 : (v > 1 ? 1 : v); c[j] = (unsigned char)lroundf(powf(v, 0.8f) * 255); }
          const int y0 = cy + 70 + (LEDS - 1 - i) * LED_H;
          for (int y = y0; y < y0 + LED_H; y++) for (int x = x0; x < x0 + STICK_W; x++) memcpy(&img[((size_t)y * W + x) * 3], c, 3);
        }
      }
    }
    fwrite(img.data(), 1, img.size(), stdout);
  }
  return 0;
}
