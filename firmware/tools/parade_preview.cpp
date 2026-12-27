// Draws every baked parade song as the four bike sticks would show it: the same src/parade.h the
// firmware runs, for stick 1 to 4 of 4. Run through tools/parade_preview.py, which builds this,
// turns the pictures into PNGs and prints the figures below.
//
// One picture a song. Time runs left to right, ROW_S seconds a row, rows top to bottom. In a row
// the four sticks are stacked, stick 1 at the bottom, each with its pixel 0 at the bottom, so a
// comet that climbs stick 1, then 2, 3, 4 is one rising line. Values are the frame before gamma
// (which a screen shows about right), with the cue's brightness; the power limit is not applied.
// The strip under a row marks every cue (white) and every beat (grey).
//
// A score2 song (src/score2.h) is drawn the same way from its pack, as it plays after the song
// before it in the list: its colours start from that song's (the hand-over).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

#include "effects.h"
#include "parade_data.h"
#include "score2.h"

using namespace parade;

static const int STICKS = 4, LEDS = 400;
static const int ROW_S = 30, COL_MS = 25, STICK_H = 56, GAP = 2, MARK_H = 6, ROW_GAP = 10;
static const int W = ROW_S * 1000 / COL_MS;
static const int ROW_H = STICKS * STICK_H + (STICKS - 1) * GAP + MARK_H + ROW_GAP;

static bool colorOf(const char* id, float rgb[3]) {
  if (!strcmp(id, "auto")) return false;
  if (!strcmp(id, "white")) { rgb[0] = 1; rgb[1] = 0.9f; rgb[2] = 0.78f; return true; }
  if (id[0] == '#') {
    unsigned long v = strtoul(id + 1, nullptr, 16);
    rgb[0] = ((v >> 16) & 255) / 255.0f; rgb[1] = ((v >> 8) & 255) / 255.0f; rgb[2] = (v & 255) / 255.0f;
    return true;
  }
  return fx::paletteColor(id, rgb);
}

// The song before a score2 song in the list, when that is a score2 song too.
static const Song* songBefore(const Song& s) {
  const int i = (int)(&s - SONGS);
  return i > 0 && SONGS[i - 1].pack ? &SONGS[i - 1] : nullptr;
}
static score2::Pack packOf(const Song& s) {
  score2::Pack P;
  P.p = s.pack;
  if (const Song* b = songBefore(s)) { score2::Pack F; F.p = b->pack; P.cameFrom = F.palette(); }
  return P;
}

// One stick's LEDs at song time t: r, g, b 0..1 before gamma, brightness applied.
static void stick(const Song& s, int pos, int32_t t, ShowCursor& sc, BeatCursor& bc, float* out) {
  if (s.pack) {
    // a score2 song: light worked out by src/score2.h, shown as the frame value (its square root)
    static int32_t acc[LEDS * 3];
    static uint16_t field[LEDS], lin[LEDS * 3];
    static score2::Work w;
    w.acc = acc; w.field = field;
    if (!score2::check(s.pack, s.packSize) || !score2::render(packOf(s), pos, STICKS, LEDS, t, w, lin)) { for (int i = 0; i < LEDS * 3; i++) out[i] = 0; return; }
    for (int i = 0; i < LEDS * 3; i++) out[i] = sqrtf(lin[i] / 65535.0f);
    return;
  }
  Look base;
  Look L = resolve(s, pos, STICKS, t, base);
  float gain = L.off || !L.started ? 0.0f : powf(L.brightness, 1.1f);
  if (L.fx) {
    ShowFrame f;
    showPrep(s, *L.cue, L.at, L.end, pos, STICKS, LEDS, t, sc, f);
    for (int i = 0; i < LEDS; i++) { showPixel(f, i, LEDS, &out[i * 3]); for (int k = 0; k < 3; k++) out[i * 3 + k] *= gain; }
    return;
  }
  fx::Ctx c = {};
  c.t = L.phase; c.k = pos - 1; c.gx = (pos - 1) / (float)(STICKS - 1); c.gn = STICKS;
  c.hasColor = colorOf(L.color, c.color);
  float ages[4];
  c.bn = beatsAt(s, bc, t, ages);
  for (int i = 0; i < 4; i++) { c.ba[i] = ages[i]; c.bl[i] = i < c.bn ? 1.0f : 0.0f; }
  const fx::Effect& e = fx::EFFECTS[L.effect < fx::COUNT ? L.effect : 0];
  float q[fx::QN];
  if (e.prep) { e.prep(c, q); c.q = q; }
  for (int i = 0; i < LEDS; i++) {
    e.fn((i + 0.5f) / LEDS, i, LEDS, c, &out[i * 3]);
    for (int k = 0; k < 3; k++) out[i * 3 + k] *= gain;
  }
}

// The heroes (hits played by hand), in a picture of their own: 6 s a row, 5 ms a column.
//   row 1  dark sticks: a comet at 0.2 s, fireworks at 1.5 s
//   row 2  dark sticks: blinders held 0.2 to 0.9 s; a charge tapped at 1.4 s; a charge held 2.2 to 4.6 s
//   row 3  over test-fx's pulse (120 a minute): kicks on every beat from 0.2 s, sixteenths from 2.6 to
//          3.6 s; a storm held 4.0 to 5.2 s
//   row 4  over the same: the sides held 0.2 to 2.8 s, on the song's beats; a blackout held 3.3 to
//          4.8 s with kicks in it at 3.75 and 4.25 s
//   row 5  over test-fx's chase: a comet, and another firework volley (tapped 0.1 s later than row 1's)
//   row 6  dark sticks: a charge already held 2.5 s when the row starts, full at 3.5 s, the release
//          lost (the last repeat at 3.8 s, so it shoots at 4.46 s), and a comet at 2.0 s over it
//   row 7  dark sticks, no song: the sides held 0.2 to 2.4 s (120 a minute from the press); a storm
//          held 2.8 to 4.4 s; kicks at 5.0, 5.3 and 5.6 s
//   row 8  with the Composer scores (PARADE_SET=composer; dark sticks with no song otherwise):
//          over a score2 song (the first in the list, from 60 s in), in two of its palette's
//          colours and on its beats: a comet at 0.2 s, the sides held 1.0 to 2.8 s, a storm held
//          3.2 to 4.4 s, fireworks at 4.8 s
static void heroesPicture(const char* dir) {
  const int HCOL = 5, HW = 1200, rowsN = 8;
  const int H = rowsN * ROW_H;
  std::vector<unsigned char> img((size_t)HW * H * 3, 0);
  const Song* fxSong = nullptr;
  const Song* s2Song = nullptr;
  for (int i = 0; i < SONG_COUNT; i++) {
    if (!strcmp(SONGS[i].id, "test-fx")) fxSong = &SONGS[i];
    if (SONGS[i].pack && !s2Song) s2Song = &SONGS[i];
  }
  const uint8_t AMBER[3] = {255, 150, 40}, PINK[3] = {255, 70, 150};
  std::vector<float> led(LEDS * 3);
  for (int row = 0; row < rowsN; row++) {
    const bool lost = row == 5;
    const bool over2 = row == 7;
    const Song* under = over2 ? s2Song : fxSong;
    const int32_t songAt = over2 ? 60000 : row >= 5 ? -1 : (row == 4 ? 19000 : (row >= 2 ? 13000 : -1));
    HeroState h[STICKS];
    ShowCursor sc[STICKS];
    BeatCursor bc[STICKS];
    BeatCursor hb[STICKS];
    for (int x = 0; x < HW; x++) {
      const uint32_t t = (uint32_t)x * HCOL;
      for (int p = 1; p <= STICKS; p++) {
        HeroState& hs = h[p - 1];
        // the hits, each stamped HERO_LEAD_MS ahead as the stick the phone talks to does
        auto hit = [&](uint32_t when, int kind, bool on) { if (t == when) heroHit(hs, kind, on, when + (uint32_t)heroLead(kind)); };
        if (lost) {
          if (t == 0) { heroHit(hs, HERO_CHARGE, true, (uint32_t)-2500); hs.hold[HERO_CHARGE].lastOn = (uint32_t)-1; }   // held since before the row
          for (uint32_t r = 0; r <= 3800; r += 250) hit(r, HERO_CHARGE, true);
          hit(2000, HERO_COMET, true);
        } else if (row == 0 || row == 4) {
          hit(200, HERO_COMET, true); hit(row == 4 ? 1600 : 1500, HERO_FIRE, true);
        } else if (row == 1) {
          for (uint32_t r = 200; r <= 700; r += 250) hit(r, HERO_BLIND, true);
          hit(900, HERO_BLIND, false);
          hit(1400, HERO_CHARGE, true); hit(1520, HERO_CHARGE, false);
          for (uint32_t r = 2200; r <= 4450; r += 250) hit(r, HERO_CHARGE, true);
          hit(4600, HERO_CHARGE, false);
        } else if (row == 2) {
          for (uint32_t r = 200; r <= 2200; r += 500) hit(r, HERO_KICK, true);
          for (uint32_t r = 2600; r <= 3600; r += 125) hit(r, HERO_KICK, true);
          for (uint32_t r = 4000; r <= 5000; r += 250) hit(r, HERO_STORM, true);
          hit(5200, HERO_STORM, false);
        } else if (row == 3) {
          for (uint32_t r = 200; r <= 2700; r += 250) hit(r, HERO_SIDES, true);
          hit(2800, HERO_SIDES, false);
          for (uint32_t r = 3300; r <= 4550; r += 250) hit(r, HERO_BLACK, true);
          hit(4800, HERO_BLACK, false);
          hit(3750, HERO_KICK, true); hit(4250, HERO_KICK, true);
        } else if (over2) {
          hit(200, HERO_COMET, true);
          for (uint32_t r = 1000; r <= 2750; r += 250) hit(r, HERO_SIDES, true);
          hit(2800, HERO_SIDES, false);
          for (uint32_t r = 3200; r <= 4200; r += 250) hit(r, HERO_STORM, true);
          hit(4400, HERO_STORM, false);
          hit(4800, HERO_FIRE, true);
        } else {
          for (uint32_t r = 200; r <= 2200; r += 250) hit(r, HERO_SIDES, true);
          hit(2400, HERO_SIDES, false);
          for (uint32_t r = 2800; r <= 4300; r += 250) hit(r, HERO_STORM, true);
          hit(4400, HERO_STORM, false);
          hit(5000, HERO_KICK, true); hit(5300, HERO_KICK, true); hit(5600, HERO_KICK, true);
        }
        const uint8_t* A = AMBER; const uint8_t* B = PINK;
        uint8_t ca[3], cb[3];
        int32_t beat = NO_BEAT;
        if (songAt >= 0 && under) {
          beat = beatQ(*under, hb[p - 1], songAt + (int32_t)t);
          stick(*under, p, songAt + (int32_t)t, sc[p - 1], bc[p - 1], led.data());
          if (under->pack) {
            score2::twoColors(packOf(*under), songAt + (int32_t)t, ca, cb); A = ca; B = cb;
          } else {
            Look base;
            Look L = resolve(*under, p, STICKS, songAt + (int32_t)t, base);
            if (L.fx) { for (int j = 0; j < 3; j++) { ca[j] = (uint8_t)L.cue->color[j]; cb[j] = (uint8_t)L.cue->color[3 + j]; } A = ca; B = cb; }
          }
        } else {
          for (int i = 0; i < LEDS * 3; i++) led[i] = 0;
        }
        heroPaint(hs, t, p, STICKS, LEDS, A, B, led.data(), nullptr, beat);
        for (int y = 0; y < STICK_H; y++) {
          float v[3] = {0, 0, 0};
          const int i0 = y * LEDS / STICK_H, i1 = (y + 1) * LEDS / STICK_H;
          for (int i = i0; i < i1; i++) for (int k = 0; k < 3; k++) if (led[i * 3 + k] > v[k]) v[k] = led[i * 3 + k];
          const int py = row * ROW_H + (STICKS - p) * (STICK_H + GAP) + (STICK_H - 1 - y);
          for (int k = 0; k < 3; k++) img[((size_t)py * HW + x) * 3 + k] = (unsigned char)((v[k] > 1 ? 1 : v[k]) * 255 + 0.5f);
        }
      }
      if (x % 200 == 0) {   // a mark every second
        const int y0 = row * ROW_H + STICKS * STICK_H + (STICKS - 1) * GAP + 1;
        for (int y = 0; y < MARK_H - 1; y++) for (int k = 0; k < 3; k++) img[((size_t)(y0 + y) * HW + x) * 3 + k] = 255;
      }
    }
  }
  const std::string path = std::string(dir) + "/heroes.ppm";
  FILE* fp = fopen(path.c_str(), "wb");
  if (!fp) return;
  fprintf(fp, "P6\n%d %d\n255\n", HW, H);
  fwrite(img.data(), 1, img.size(), fp);
  fclose(fp);
}

int main(int argc, char** argv) {
  if (argc < 2) { fprintf(stderr, "usage: parade_preview <output folder> [song id]\n"); return 2; }
  if (argc < 3 || !strcmp(argv[2], "heroes")) heroesPicture(argv[1]);
  for (int n = 0; n < SONG_COUNT; n++) {
    const Song& s = SONGS[n];
    if (argc > 2 && strcmp(argv[2], s.id)) continue;
    const int cols = (int)(s.durationMs / COL_MS) + 1;
    const int rows = (cols + W - 1) / W;
    const int H = rows * ROW_H;
    std::vector<unsigned char> img((size_t)W * H * 3, 0);
    ShowCursor sc[STICKS];
    BeatCursor bc[STICKS];
    std::vector<float> led(LEDS * 3);
    // figures: columns where nothing is lit, columns where all four sticks show the same, mean level
    long dark = 0, same = 0, darkRun = 0, darkWorst = 0;
    double level = 0;
    std::vector<unsigned char> colPix(STICKS * STICK_H * 3);
    for (int x = 0; x < cols; x++) {
      const int32_t t = x * COL_MS;
      const int row = x / W, cx = x % W;
      float colMax = 0;
      for (int p = 1; p <= STICKS; p++) {
        stick(s, p, t, sc[p - 1], bc[p - 1], led.data());
        for (int y = 0; y < STICK_H; y++) {
          float v[3] = {0, 0, 0};
          const int i0 = y * LEDS / STICK_H, i1 = (y + 1) * LEDS / STICK_H;
          for (int i = i0; i < i1; i++) for (int k = 0; k < 3; k++) if (led[i * 3 + k] > v[k]) v[k] = led[i * 3 + k];
          // stick 1 at the bottom of the row, pixel 0 at the bottom of the stick
          const int py = row * ROW_H + (STICKS - p) * (STICK_H + GAP) + (STICK_H - 1 - y);
          for (int k = 0; k < 3; k++) {
            const float c = v[k] > 1 ? 1 : v[k];
            const unsigned char b = (unsigned char)(c * 255 + 0.5f);
            img[((size_t)py * W + cx) * 3 + k] = b;
            colPix[((p - 1) * STICK_H + y) * 3 + k] = b;
            if (c > colMax) colMax = c;
            level += c;
          }
        }
      }
      if (colMax < 0.02f) { dark++; darkRun++; if (darkRun > darkWorst) darkWorst = darkRun; } else darkRun = 0;
      bool eq = true;
      for (int p = 1; p < STICKS && eq; p++) eq = !memcmp(&colPix[0], &colPix[p * STICK_H * 3], STICK_H * 3);
      if (eq && colMax >= 0.02f) same++;
    }
    // the marks under each row: beats grey, cues white
    auto mark = [&](int32_t t, int g, int h) {
      const int x = t / COL_MS;
      if (x < 0 || x >= cols) return;
      const int y0 = (x / W) * ROW_H + STICKS * STICK_H + (STICKS - 1) * GAP + 1;
      for (int y = 0; y < h; y++) for (int k = 0; k < 3; k++) img[((size_t)(y0 + y) * W + x % W) * 3 + k] = (unsigned char)g;
    };
    int32_t bt = (int32_t)s.firstBeat;
    for (int i = 0; i < s.beatCount; i++) { mark(bt, 70, 2); if (i + 1 < s.beatCount) bt += s.beatGaps[i]; }
    for (int i = 0; i < s.cueCount; i++) mark((int32_t)s.cues[i].at, 255, MARK_H - 1);
    const std::string path = std::string(argv[1]) + "/" + s.id + ".ppm";
    FILE* fp = fopen(path.c_str(), "wb");
    if (!fp) { fprintf(stderr, "cannot write %s\n", path.c_str()); return 1; }
    fprintf(fp, "P6\n%d %d\n255\n", W, H);
    fwrite(img.data(), 1, img.size(), fp);
    fclose(fp);
    printf("%-12s %6.1f s  cues %3d  mean level %.3f  dark %4.1f %% (longest %.1f s)  all four alike %4.1f %%\n", s.id,
           s.durationMs / 1000.0, s.cueCount, level / ((double)cols * STICKS * STICK_H * 3), 100.0 * dark / cols,
           darkWorst * COL_MS / 1000.0, 100.0 * same / cols);
  }
  return 0;
}
