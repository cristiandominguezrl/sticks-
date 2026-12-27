// Writes the bytes Living Day sends a stick, frame by frame, for the pictures (preview.py).
// Simulated on a computer (sim.h): what the firmware's drawing code sends, not a camera.
//   frames <big|eight|short> <brightness> <time of day, minutes> <effect seconds from> <seconds> <out>
// out: per frame, the stick's n LEDs as r, g, b bytes, bottom LED first.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sim.h"

int main(int argc, char** argv) {
  if (argc < 7) { fprintf(stderr, "frames <big|eight|short> <brightness> <wall> <from> <seconds> <out>\n"); return 2; }
  const sim::Stick st = !strcmp(argv[1], "short") ? sim::SHORT : !strcmp(argv[1], "eight") ? sim::EIGHT : sim::BIG;
  const float bri = (float)atof(argv[2]), wall = (float)atof(argv[3]), from = (float)atof(argv[4]), secs = (float)atof(argv[5]);
  FILE* out = fopen(argv[6], "wb");
  if (!out) return 1;
  sim::Runner r(st, fx::byId("livingday"), bri);
  static sim::Frame f;
  // two seconds first, so the current limit has settled
  for (float t = from - 2.0f; t < from; t += 1.0f / st.fps) r.frame(t, wall, &f);
  const int frames = (int)(secs * st.fps);
  for (int k = 0; k < frames; k++) {
    r.frame(from + k / st.fps, wall + (wall >= 0 ? k / st.fps / 60.0f : 0.0f), &f);
    fwrite(f.px, 1, (size_t)st.n * 3, out);
  }
  fclose(out);
  printf("%d %d %.2f\n", st.n, frames, (double)st.fps);
  return 0;
}
