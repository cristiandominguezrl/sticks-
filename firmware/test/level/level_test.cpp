// Host test of where a stick's lights are (model::Body) and of the level lines (src/level.h).
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
#include "../../src/level.h"

static int lit(const std::vector<float>& f, int i) { return f[i * 3] > 0 || f[i * 3 + 1] > 0 || f[i * 3 + 2] > 0; }
// The middle of the lit LEDs nearest to `near`, as a height in mm on a stick whose lights really are at `real`.
static float lineMm(const std::vector<float>& f, int count, const model::Body& real, float nearLed) {
  int best = -1;
  for (int i = 0; i < count; i++) if (lit(f, i) && (best < 0 || fabsf(i - nearLed) < fabsf(best - nearLed))) best = i;
  assert(best >= 0);
  int a = best, b = best;
  while (a > 0 && lit(f, a - 1)) a--;
  while (b < count - 1 && lit(f, b + 1)) b++;
  return real.firstMm + ((a + b) / 2.0f + 0.5f) / count * real.litMm;
}

int main() {
  // the usual bodies are the ones the song player has always guessed
  model::Body pvc = model::usualBody(597), wood = model::usualBody(400);
  assert(pvc.litMm == 1184 && pvc.firstMm == 334 && !pvc.set);
  assert(wood.litMm == 984 && wood.firstMm == 210 && !wood.set);
  assert(model::usualBody(0).litMm >= 1 && model::usualBody(2400).litMm <= model::BODY_MAX_MM);

  // a stick's own sizes win over the usual, and 0 length means not set
  model::Stick s;
  s.leds = 597;
  assert(s.body().firstMm == 334 && !s.body().set);
  s.firstMm = 430; s.litMm = 1190;
  assert(s.body().firstMm == 430 && s.body().litMm == 1190 && s.body().set);

  // two sticks of different builds whose sizes are right show the lines at the same heights
  level::Lines l;
  l.mm[0] = 400; l.mm[1] = 1120; l.n = 2;
  std::vector<float> a(597 * 3, 9), b(400 * 3, 9);
  level::paint(l, pvc, 597, a.data());
  level::paint(l, wood, 400, b.data());
  for (int k = 0; k < 2; k++) {
    float ha = lineMm(a, 597, pvc, level::ledAt(l.mm[k], pvc, 597)), hb = lineMm(b, 400, wood, level::ledAt(l.mm[k], wood, 400));
    assert(fabsf(ha - l.mm[k]) < 3 && fabsf(hb - l.mm[k]) < 3);
  }
  // dark between the lines, and a line is about 12 mm tall
  int na = 0, nb = 0;
  for (int i = 0; i < 597; i++) na += lit(a, i);
  for (int i = 0; i < 400; i++) nb += lit(b, i);
  assert(na >= 10 && na <= 16 && nb >= 8 && nb <= 12);
  assert(a[0] == 0 && a[596 * 3] == 0);

  // a stick that stands 96 mm lower than its sizes say shows its lines 96 mm too low ...
  model::Body real = pvc;
  real.firstMm -= 96;
  assert(fabsf(lineMm(a, 597, real, level::ledAt(400, pvc, 597)) - 304) < 3);
  // ... and level once its sizes are corrected
  level::paint(l, real, 597, a.data());
  assert(fabsf(lineMm(a, 597, real, level::ledAt(400, real, 597)) - 400) < 3);

  // white, or yellow on the stick being moved
  assert(a[3 * (int)level::ledAt(400, real, 597) + 2] > 0.5f);
  l.picked = true;
  level::paint(l, real, 597, a.data());
  int at = (int)level::ledAt(400, real, 597);
  assert(a[at * 3] == 1.0f && a[at * 3 + 2] == 0.0f);

  // a line the lights do not reach is shown at the nearest end, inside the strip
  l.mm[0] = -500; l.mm[1] = 4000;
  std::vector<float> c(60 * 3 + 3, 7);
  level::paint(l, model::usualBody(60), 60, c.data());
  assert(lit(c, 0) && lit(c, 59) && !lit(c, 30) && c[60 * 3] == 7);

  // nothing to draw on: no crash, nothing written past the frame
  level::paint(l, model::Body{0, 0, false}, 60, c.data());
  assert(!lit(c, 0) && c[60 * 3] == 7);
  level::paint(l, wood, 0, c.data());
  l.n = 9;                                   // more lines than there is room for
  level::paint(l, wood, 60, c.data());
  assert(c[60 * 3] == 7);

  puts("level: ok");
  return 0;
}
