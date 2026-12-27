// Checks src/parade.h on a computer: group targeting for four sticks, the look at song time t,
// one-shot cues, beat lookup, epoch adoption and the re-anchor threshold. Also runs the baked
// test songs (firmware/parade/test-songs, through tools/parade_bake.py; run.sh runs this once with
// each set of songs). The show effects (FX cues):
// every stick draws the same whatever its history, a chase travels the line in order, a build
// ends dark and lands on all four. The heroes (hits played by hand): every stick agrees given the
// stamped start, a hold ends 600 ms after its last repeat, and they draw over a show or over nothing.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "parade_data.h"

using namespace parade;

static int failures = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static bool near(float a, float b, float e = 1e-3f) { return fabsf(a - b) <= e; }

static void groups() {
  // four sticks: odd 1,3; even 2,4; left 1,2; right 3,4
  const bool want[5][4] = {{1, 1, 1, 1}, {1, 0, 1, 0}, {0, 1, 0, 1}, {1, 1, 0, 0}, {0, 0, 1, 1}};
  for (int g = 0; g < 5; g++)
    for (int p = 1; p <= 4; p++) CHECK(inGroup(g, p, 4) == want[g][p - 1], "group %d stick %d of 4", g, p);
  // five sticks: the middle one is in left and right
  CHECK(inGroup(LEFT, 3, 5) && inGroup(RIGHT, 3, 5), "middle of 5 in both halves");
  CHECK(inGroup(LEFT, 2, 5) && !inGroup(RIGHT, 2, 5), "stick 2 of 5 left only");
  // a lone stick takes everything
  for (int g = 0; g < 5; g++) CHECK(inGroup(g, 1, 1), "lone stick in group %d", g);
}

static const Cue CUES[] = {
  {0, LOOK, SET_EFFECT | SET_COLOR | SET_BRIGHTNESS | SET_SPEED, 3, ALL, 255, 100, "pink"},
  {1000, LOOK, SET_COLOR, 0, LEFT, 0, 0, "white"},
  {2000, CUE, 0, 2, ALL, 0, 0, ""},
  {2000, LOOK, SET_SPEED, 0, ODD, 0, 200, ""},
  {3000, OFF, 0, 0, EVEN, 0, 0, ""},
  {3500, CUE, 0, 3, RIGHT, 0, 0, ""},
  {4000, LOOK, SET_EFFECT, 7, ALL, 0, 0, ""},
};
static const uint16_t GAPS[] = {500, 500, 500, 250, 250};
static const Song SONG = {"t", "T", 10000, CUES, sizeof(CUES) / sizeof(CUES[0]), 1000, GAPS, 6, nullptr, 0};

static void looks() {
  Look base;
  base.effect = 9; strcpy(base.color, "cyan"); base.brightness = 0.5f; base.speed = 0.5f;
  Look L = resolve(SONG, 1, 4, -50, base);
  CHECK(!L.started && L.effect == 9 && !strcmp(L.color, "cyan"), "before the first look: the scene");
  L = resolve(SONG, 1, 4, 500, base);
  CHECK(L.started && L.effect == 3 && !strcmp(L.color, "pink") && near(L.brightness, 1) && near(L.speed, 1), "first look");
  CHECK(near(L.phase, 0.5f), "phase at 500 ms is 0.5 s (got %f)", L.phase);
  L = resolve(SONG, 1, 4, 1500, base);
  CHECK(!strcmp(L.color, "white") && L.effect == 3, "left stick 1 turns white, keeps effect");
  L = resolve(SONG, 3, 4, 1500, base);
  CHECK(!strcmp(L.color, "pink"), "right stick 3 stays pink");
  // odd sticks double speed at 2 s: phase 2 + 2*0.5 = 3 at 2.5 s; even sticks 2.5
  CHECK(near(resolve(SONG, 1, 4, 2500, base).phase, 3.0f), "odd phase after speed change");
  CHECK(near(resolve(SONG, 2, 4, 2500, base).phase, 2.5f), "even phase unchanged");
  // the same stick position gets the same phase whatever stick works it out: pure in (pos, n, t)
  CHECK(resolve(SONG, 3, 4, 2500, base).phase == resolve(SONG, 3, 4, 2500, base).phase, "deterministic");
  L = resolve(SONG, 2, 4, 3200, base);
  CHECK(L.off, "even stick dark after OFF");
  CHECK(!resolve(SONG, 1, 4, 3200, base).off, "odd stick not dark");
  L = resolve(SONG, 2, 4, 4100, base);
  CHECK(!L.off && L.effect == 7 && !strcmp(L.color, "white"), "next look ends OFF, colour carried (stick 2 is left)");
  L = resolve(SONG, 4, 4, 4100, base);
  CHECK(L.effect == 7 && !strcmp(L.color, "pink") && near(L.speed, 1), "stick 4 carries pink and speed 1");
}

static void cues() {
  CueCursor k;
  int32_t at = 0;
  // stick 4 (right): burst at 2000, pop at 3500
  CHECK(nextCue(SONG, k, 4, 4, 1990, &at) == -1, "no cue yet");
  CHECK(nextCue(SONG, k, 4, 4, 2010, &at) == 2 && at == 2000, "burst at 2 s");
  CHECK(nextCue(SONG, k, 4, 4, 2030, &at) == -1, "burst once only");
  CHECK(nextCue(SONG, k, 4, 4, 3510, &at) == -1, "a jump forward of more than 300 ms skips the pop");
  CueCursor k2;
  nextCue(SONG, k2, 1, 4, 3300, &at);
  CHECK(nextCue(SONG, k2, 1, 4, 3520, &at) == -1, "stick 1 (left) does not get the right-side pop");
  CueCursor k3;
  nextCue(SONG, k3, 3, 4, 3300, &at);
  CHECK(nextCue(SONG, k3, 3, 4, 3520, &at) == 3 && at == 3500, "stick 3 gets the pop");
  // a seek back starts again from the seek point
  CHECK(nextCue(SONG, k3, 3, 4, 1900, &at) == -1, "seek back");
  CHECK(nextCue(SONG, k3, 3, 4, 2005, &at) == 2, "burst again after seeking back");
}

static void beats() {
  BeatCursor k;
  float a[4];
  CHECK(beatsAt(SONG, k, 900, a) == 0 && a[0] == 99.0f, "before the first beat");
  CHECK(beatsAt(SONG, k, 1000, a) == 1 && near(a[0], 0) && a[1] == 99.0f, "first beat");
  CHECK(beatsAt(SONG, k, 2100, a) == 3 && near(a[0], 0.1f) && near(a[1], 0.6f) && near(a[2], 1.1f), "three beats");
  // beats at 1000 1500 2000 2500 2750 3000
  CHECK(beatsAt(SONG, k, 5000, a) == 6 && near(a[0], 2.0f) && near(a[1], 2.25f) && near(a[2], 2.5f) && near(a[3], 3.0f), "all six");
  BeatCursor fresh;
  float b[4];
  beatsAt(SONG, fresh, 5000, b);
  CHECK(near(a[3], b[3]), "same result walking or jumping");
  CHECK(beatsAt(SONG, k, 1600, a) == 2 && near(a[0], 0.1f), "after a seek back");
}

static void epochs() {
  State a;
  State s = start(a, 0, 1000, 50);
  CHECK(s.epoch == 50 && s.playing && s.anchor == 1000, "first start takes minEpoch");
  State s2 = start(s, 0, 1010, 0);
  CHECK(s2.epoch == 51 && s2.anchor == 1000, "re-sync 10 ms off keeps the old anchor");
  State s3 = start(s2, 0, 1000 - 14, 0);
  CHECK(s3.anchor == 1000, "14 ms early keeps it too");
  State s4 = start(s3, 0, 1030, 0);
  CHECK(s4.anchor == 1030, "30 ms off re-anchors");
  State s5 = start(s4, 1, 1031, 0);
  CHECK(s5.anchor == 1031 && s5.song == 1, "another song always re-anchors");
  // anchors either side of the clock's wrap
  State w = start(State(), 0, 0xFFFFFFF8u, 0);
  CHECK(start(w, 0, 4, 0).anchor == 0xFFFFFFF8u, "12 ms across the wrap keeps the anchor");
  CHECK(songTime(w, 2) == 10, "song time across the wrap");

  // adoption
  State booted;
  CHECK(adopt(booted, s4) && booted.anchor == 1030, "a stick that just started takes a playing state");
  State b2;
  State stopped = stop(s4, 0);
  CHECK(!stopped.playing && stopped.epoch == s4.epoch + 1, "stop is a newer state");
  CHECK(adopt(b2, stopped) && !b2.playing && b2.epoch == stopped.epoch, "a stop with a higher epoch is taken, so it is not resurrected");
  CHECK(!adopt(stopped, s4), "an older playing state does not bring the song back");
  CHECK(stopped.epoch == s4.epoch + 1 && !stopped.playing, "still stopped");
  State p = s4;
  CHECK(!adopt(p, s3), "older epoch ignored");
  CHECK(!adopt(p, s4), "same state: no change");
  CHECK(adopt(p, s5) && p.song == 1, "newer epoch taken");
}

static void baked() {
  // the album songs sort before test-a and test-b; find the bench songs by id
  int ia = -1;
  for (int i = 0; i < SONG_COUNT; i++) if (!strcmp(SONGS[i].id, "test-a")) ia = i;
  CHECK(ia >= 0 && SONG_COUNT >= 2, "test songs baked (got %d songs)", SONG_COUNT);
  if (ia < 0) return;
  const Song& a = SONGS[ia];
  CHECK(!strcmp(a.id, "test-a") && a.durationMs == 60000 && a.beatCount == 120, "test-a header");
  BeatCursor k;
  float ages[4];
  CHECK(beatsAt(a, k, 59999, ages) == 120 && near(ages[0], 0.499f), "120 BPM beats");
  // look changes every 8 s for everyone; left or right goes white 4 s later
  Look base;
  Look l1 = resolve(a, 1, 4, 5000, base), l4 = resolve(a, 4, 4, 5000, base);
  CHECK(!strcmp(l1.color, "white") && strcmp(l4.color, "white"), "left white at 5 s, right not");
  l1 = resolve(a, 1, 4, 13000, base); l4 = resolve(a, 4, 4, 13000, base);
  CHECK(strcmp(l1.color, "white") && !strcmp(l4.color, "white"), "right white at 13 s, left not");
  CueCursor c;
  int32_t at;
  int bursts = 0;
  for (int32_t t = 0; t <= 60000; t += 20) { int kind; while ((kind = nextCue(a, c, 2, 4, t, &at)) >= 0) bursts += kind == 2; }
  CHECK(bursts == 3, "three bursts in test-a (got %d)", bursts);
  // all four sticks agree on the phase
  float ph = resolve(a, 1, 4, 20000, base).phase;
  for (int p = 2; p <= 4; p++) CHECK(near(resolve(a, p, 4, 20000, base).phase, ph), "stick %d phase", p);
}

// ---------- show effects ----------

static const int LEDS = 400;

// A song at 120 beats a minute whose only cue is `c`, then a look change at `endAt`.
struct FxSong {
  Cue cues[3];
  uint16_t gaps[63];
  Song song;
  FxSong(const Cue& c, uint32_t endAt, const Cue* then = nullptr) {
    cues[0] = c;
    Cue end = {endAt, LOOK, SET_EFFECT, 0, ALL, 0, 0, ""};
    cues[1] = then ? *then : end;
    for (int i = 0; i < 63; i++) gaps[i] = 500;
    song = Song{"fx", "FX", 32000, cues, 2, 0, gaps, 64, nullptr, 0};
  }
};

static Cue fxCue(uint32_t at, uint8_t prog, uint8_t flags, uint8_t quarterBeats, uint8_t width, uint8_t count = 0, uint8_t group = ALL) {
  Cue c = {at, FX, flags, prog, (uint8_t)(group | (count << 4)), 255, quarterBeats, "\377\100\240\100\140\377\000"};
  c.color[6] = (char)width;
  return c;
}

// The picture of stick `pos` of 4 at t, with a cursor of its own (a stick that has just joined).
static void picture(const Song& s, int pos, int32_t t, float* out, ShowCursor* keep = nullptr) {
  Look base;
  Look L = resolve(s, pos, 4, t, base);
  ShowCursor fresh;
  ShowFrame f;
  if (!L.fx) { for (int i = 0; i < LEDS * 3; i++) out[i] = -1; return; }
  showPrep(s, *L.cue, L.at, L.end, pos, 4, LEDS, t, keep ? *keep : fresh, f);
  for (int i = 0; i < LEDS; i++) showPixel(f, i, LEDS, &out[i * 3]);
}
static float lit(const float* p) { float v = 0; for (int i = 0; i < LEDS * 3; i++) v += p[i]; return v / (LEDS * 3); }
static int brightest(const float* p) {
  int best = -1; float top = 0.05f;
  for (int i = 0; i < LEDS; i++) { float v = p[i * 3] + p[i * 3 + 1] + p[i * 3 + 2]; if (v > top) { top = v; best = i; } }
  return best;
}

static void fxLooks() {
  // an FX cue is a look: it has its start and its end, takes the group's sticks, and a later look ends it
  Cue right = fxCue(1000, CHASE, 0, 16, 128, 2, RIGHT);
  FxSong s(right, 5000);
  Look base;
  Look L = resolve(s.song, 4, 4, 2000, base);
  CHECK(L.fx && L.started && L.cue == &s.cues[0] && L.at == 1000 && L.end == 5000 && near(L.brightness, 1), "fx look on a right stick");
  CHECK(!resolve(s.song, 1, 4, 2000, base).fx, "not on a left stick (count bits are not part of the group)");
  CHECK(!resolve(s.song, 4, 4, 6000, base).fx, "a later look ends the show effect");
  FxSong last(fxCue(0, WASH, 0, 16, 128), 40000);
  last.song.cueCount = 1;
  CHECK(resolve(last.song, 2, 4, 100, base).end == 32000, "the last cue runs to the end of the song");
  // beats as a number
  BeatCursor k;
  CHECK(beatQ(s.song, k, 0) == 0 && beatQ(s.song, k, 750) == 1536 && beatQ(s.song, k, 2000) == 4096, "beatQ on the grid");
  BeatCursor k2;
  CHECK(beatQ(s.song, k2, 40000) == 80 * 1024, "beatQ carries on after the last beat");
  CHECK(beatQ(SONG, k2, 500) == -1024, "and counts down to the first");
}

static void fxSame() {
  // Every program, every stick: the picture depends on (song, stick, time) only. A stick that has
  // played from the start, one that joined just now and one that sought back draw the same.
  static float a[LEDS * 3], b[LEDS * 3], c[LEDS * 3];
  for (int prog = 0; prog < PROG_COUNT; prog++) {
    for (int variant = 0; variant < 3; variant++) {
      const uint8_t flags = variant == 1 ? (FX_BOUNCE | FX_SPARKLE | FX_HIT) : variant == 2 ? (FX_BLOCKS | FX_REVERSE | FX_DOWN | FX_BASE) : 0;
      FxSong s(fxCue(0, (uint8_t)prog, flags, 8, prog == BUILD ? 4 : 140, variant), 8000);
      bool differ = false, anyLight = false;
      for (int pos = 1; pos <= 4; pos++) {
        ShowCursor played;
        for (int32_t t = 0; t <= 5000; t += 20) picture(s.song, pos, t, a, &played);
        picture(s.song, pos, 5000, b);
        CHECK(!memcmp(a, b, sizeof(a)), "prog %d variant %d stick %d: played and just joined agree", prog, variant, pos);
        picture(s.song, pos, 1230, c, &played);
        picture(s.song, pos, 1230, b);
        CHECK(!memcmp(c, b, sizeof(c)), "prog %d variant %d stick %d: after a seek back", prog, variant, pos);
        for (int i = 0; i < LEDS * 3; i++) CHECK(c[i] >= 0 && c[i] <= 1.0f, "prog %d value in range", prog);
        if (lit(c) > 0.01f) anyLight = true;
        static float first[LEDS * 3];
        if (pos == 1) memcpy(first, c, sizeof(c)); else if (memcmp(first, c, sizeof(c))) differ = true;
      }
      CHECK(anyLight, "prog %d variant %d lights something", prog, variant);
      // one picture across the line: the sticks do not all show the same
      // (but for the build, which rises as one, and the checker's rows, count 2, which are rows)
      if (prog != BUILD && prog != TWINKLE && !(prog == CHECKER && variant == 2)) CHECK(differ, "prog %d variant %d: the four sticks differ", prog, variant);
    }
  }
}

static void fxChase() {
  // one trip a bar (4 beats = 2 s): the comet passes the middle of stick 1, 2, 3, 4 half a second apart
  static float p[LEDS * 3];
  for (int rev = 0; rev < 2; rev++) {
    FxSong s(fxCue(0, CHASE, rev ? FX_REVERSE : 0, 16, 100), 8000);
    int32_t mid[5] = {0, -1, -1, -1, -1};
    for (int pos = 1; pos <= 4; pos++)
      for (int32_t t = 0; t < 2000 && mid[pos] < 0; t += 5) { picture(s.song, pos, t, p); if (brightest(p) >= LEDS / 2) mid[pos] = t; }
    for (int pos = 1; pos <= 4; pos++) {
      const int order = rev ? 4 - pos : pos - 1;
      CHECK(abs(mid[pos] - (order * 500 + 250)) <= 15, "chase%s reaches the middle of stick %d at %d ms", rev ? " reversed" : "", pos, mid[pos]);
    }
    // while it is on one stick the others are dark (the tail is shorter than a stick)
    picture(s.song, rev ? 2 : 3, 1250, p);
    const float on = lit(p);
    picture(s.song, rev ? 4 : 1, 1250, p);
    CHECK(on > 0.01f && lit(p) == 0, "only the stick the comet is on is lit");
  }
  // there and back: up the line in the first half of the period, down it in the second
  FxSong s(fxCue(0, CHASE, FX_BOUNCE, 32, 60), 16000);
  picture(s.song, 4, 1750, p);
  const int up = brightest(p);
  picture(s.song, 4, 2250, p);
  const int down = brightest(p);
  CHECK(up > LEDS / 3 && up < LEDS && down > LEDS / 3 && abs(up - down) < 12, "bounce: stick 4 sees it climb at 1.75 s and come back at 2.25 s (%d, %d)", up, down);
  picture(s.song, 1, 3750, p);
  CHECK(abs(brightest(p) - LEDS / 2) < 12, "and stick 1 last, on the way down (%d)", brightest(p));
  // a sweep on the beat: stick 1, 2, 3, 4, one a beat
  FxSong sw(fxCue(0, SWEEP, FX_BLOCKS, 4, 0), 8000);
  for (int beat = 0; beat < 4; beat++) {
    int best = 0; float top = -1;
    for (int pos = 1; pos <= 4; pos++) { picture(sw.song, pos, beat * 500 + 40, p); if (lit(p) > top) { top = lit(p); best = pos; } }
    CHECK(best == beat + 1, "sweep: beat %d lights stick %d", beat, best);
  }
  // rise: the same band reaches a given height later on each stick (a diagonal)
  FxSong rs(fxCue(0, RISE, 0, 16, 60, 1), 8000);
  int at[5] = {0, 0, 0, 0, 0};
  for (int pos = 1; pos <= 4; pos++) { picture(rs.song, pos, 700, p); at[pos] = brightest(p); }
  for (int pos = 1; pos < 4; pos++) {
    const int step = ((at[pos + 1] - at[pos]) % LEDS + LEDS) % LEDS;   // the band wraps at the top
    CHECK(abs(step - LEDS / 4) <= 3, "rise: stick %d is a quarter of a stick ahead of stick %d (%d %d %d %d)", pos + 1, pos, at[1], at[2], at[3], at[4]);
  }
}

static void fxDrop() {
  // a 4 s build (8 beats), dark for its last beat, then a landing with a hit on all four
  Cue land = fxCue(4000, PULSE, FX_HIT, 4, 255);
  FxSong s(fxCue(0, BUILD, FX_SPARKLE, 16, 4), 4000, &land);
  static float p[LEDS * 3];
  float before = 0;
  for (int32_t t = 200; t <= 3400; t += 400) {
    picture(s.song, 1, t, p);
    const float v = lit(p);
    CHECK(v > before, "the build grows (%.3f after %.3f at %d ms)", v, before, t);
    before = v;
  }
  for (int pos = 1; pos <= 4; pos++) {
    picture(s.song, pos, 3480, p);
    CHECK(lit(p) > 0.2f, "stick %d lit just before the dark beat", pos);
    picture(s.song, pos, 3520, p);
    CHECK(lit(p) == 0, "stick %d dark in the last beat", pos);
    picture(s.song, pos, 3990, p);
    CHECK(lit(p) == 0, "stick %d still dark 10 ms before the landing", pos);
    picture(s.song, pos, 4000, p);
    float low = 1;
    for (int i = 0; i < LEDS * 3; i++) if (p[i] < low) low = p[i];
    CHECK(low > 0.5f, "stick %d: every pixel lit on the landing (lowest %.2f)", pos, low);
    picture(s.song, pos, 4700, p);
    CHECK(lit(p) < 0.6f, "stick %d: the flash is gone a beat and a half later", pos);
  }
}

static void fxBaked() {
  int n = -1;
  for (int i = 0; i < SONG_COUNT; i++) if (!strcmp(SONGS[i].id, "test-fx")) n = i;
  CHECK(n >= 0, "test-fx baked");
  if (n < 0) return;
  const Song& s = SONGS[n];
  Look base;
  // the bake keeps the parameters: cue 3 is a chase in #ff4fa3 / #7a5cff, a bar a trip, width 0.5
  const Cue& c = s.cues[3];
  CHECK(c.type == FX && c.effect == CHASE && c.speed == 16 && (uint8_t)c.color[0] == 0xff && (uint8_t)c.color[1] == 0x4f &&
        (uint8_t)c.color[2] == 0xa3 && (uint8_t)c.color[3] == 0x7a && (uint8_t)c.color[6] == 128 && c.brightness == 230, "baked chase cue");
  CHECK(s.cues[6].group == (2 << 4) && s.cues[4].set == FX_BOUNCE, "count and flags baked");
  // every cue of every baked song that is a show effect names a program
  for (int i = 0; i < SONG_COUNT; i++)
    for (int j = 0; j < SONGS[i].cueCount; j++) {
      const Cue& q = SONGS[i].cues[j];
      CHECK(q.type != FX || q.effect < PROG_COUNT, "%s cue %d program", SONGS[i].id, j);
    }
  // through the whole bench song no stick is dark for long, except the beat before the landing
  static float p[LEDS * 3];
  int darkRun = 0, worst = 0;
  for (int32_t t = 0; t < (int32_t)s.durationMs; t += 50) {
    float all = 0;
    for (int pos = 1; pos <= 4; pos++) {
      Look L = resolve(s, pos, 4, t, base);
      CHECK(L.fx, "test-fx is show effects throughout");
      picture(s, pos, t, p);
      all += lit(p);
    }
    darkRun = all < 0.002f ? darkRun + 1 : 0;
    if (darkRun > worst) worst = darkRun;
  }
  CHECK(worst * 50 <= 600, "test-fx: longest dark stretch %d ms", worst * 50);
}

// ---------- heroes ----------

static const uint8_t HA[3] = {255, 150, 40}, HB[3] = {255, 70, 150};
static float white(const float* p, int i) { return p[i * 3] < p[i * 3 + 1] ? (p[i * 3] < p[i * 3 + 2] ? p[i * 3] : p[i * 3 + 2]) : (p[i * 3 + 1] < p[i * 3 + 2] ? p[i * 3 + 1] : p[i * 3 + 2]); }
// the highest white pixel (a comet's head: its glitter is behind it), or -1
static int head(const float* p) {
  for (int i = LEDS - 1; i >= 0; i--) if (white(p, i) > 0.8f) return i;
  return -1;
}
static bool heroOn(const HeroState& h, uint32_t clock, int pos, float* out) {
  for (int i = 0; i < LEDS * 3; i++) out[i] = 0;
  return heroPaint(h, clock, pos, 4, LEDS, HA, HB, out);
}

static void heroAgree() {
  static float a[LEDS * 3], b[LEDS * 3];
  // the eight, in the order of the pads: two wide, four tall, the bottom row under the thumb
  static const char* const ORDER[8] = {"charge", "fire", "storm", "comet", "black", "sides", "blind", "kick"};
  static const bool HOLD[8] = {true, false, true, false, true, true, true, false};
  CHECK(HERO_COUNT == 8, "eight heroes");
  for (int i = 0; i < 8 && i < HERO_COUNT; i++)
    CHECK(heroById(ORDER[i]) == i && HEROES[i].hold == HOLD[i] && HEROES[i].title[0], "pad %d is %s", i + 1, ORDER[i]);
  CHECK(heroById("wave") < 0 && heroById("zap") < 0 && heroById(nullptr) < 0, "and no others");
  CHECK(heroLead(HERO_KICK) < heroLead(HERO_COMET) && heroLead(HERO_KICK) >= 40 && heroLead(HERO_BLIND) == HERO_LEAD_MS, "the kick is stamped closer");
  // The stamp is all that matters: a stick that heard the hit at once, one that heard it three
  // times and one that heard it 50 ms after the start draw the same at the same clock. Also
  // across the clock's wrap.
  const uint32_t starts[2] = {100000u, 0xFFFFFF00u};
  for (int w = 0; w < 2; w++) {
    const uint32_t at = starts[w];
    for (int kind = 0; kind < HERO_COUNT; kind++) {
      HeroState once, thrice;
      heroHit(once, kind, true, at);
      for (int i = 0; i < 3; i++) heroHit(thrice, kind, true, at);
      bool anyLight = false;
      for (int pos = 1; pos <= 4; pos++)
        for (int32_t t = -20; t <= 4400; t += 40) {
          const bool la = heroOn(once, at + t, pos, a), lb = heroOn(thrice, at + t, pos, b);
          CHECK(la == lb && !memcmp(a, b, sizeof(a)), "hero %d stick %d at %d ms: heard once and three times agree", kind, pos, t);
          HeroState late;                       // heard only now, after it began
          heroHit(late, kind, true, at);
          heroOn(late, at + t, pos, b);
          CHECK(!memcmp(a, b, sizeof(a)), "hero %d stick %d at %d ms: heard late agrees", kind, pos, t);
          for (int i = 0; i < LEDS * 3; i++) CHECK(a[i] >= 0 && a[i] < 8.0f, "hero %d value sane", kind);
          if (t < 0) CHECK(!la || lit(a) == 0, "hero %d: nothing before the stamped start", kind);
          if (lit(a) > 0.01f) anyLight = true;
        }
      CHECK(anyLight, "hero %d lights the line", kind);
    }
  }
  // the comet: every stick its own, the head at the same height on all four at every moment
  HeroState h;
  heroHit(h, HERO_COMET, true, 5000);
  int32_t mid = -1;
  int last = -1;
  for (int32_t t = 0; t < COMET_CLIMB_MS; t += 5) {
    heroOn(h, 5000 + t, 1, a);
    const int h1 = head(a);
    for (int pos = 2; pos <= 4; pos++) {
      heroOn(h, 5000 + t, pos, b);
      CHECK(head(b) == h1, "comet after %d ms: the head on stick %d (%d) where it is on stick 1 (%d)", t, pos, head(b), h1);
    }
    CHECK(h1 >= last, "the comet climbs (%d after %d)", h1, last);
    last = h1;
    if (mid < 0 && h1 >= LEDS / 2) mid = t;
  }
  CHECK(mid > 60 && mid < COMET_CLIMB_MS * 2 / 3, "the head passes the middle of every stick after %d ms", mid);
  CHECK(last > LEDS * 9 / 10, "and reaches the top (%d)", last);
  for (int pos = 1; pos <= 4; pos++) {
    heroOn(h, 5000 + COMET_CLIMB_MS + 100, pos, a);
    CHECK(white(a, LEDS - 1) > 0.5f && white(a, LEDS / 3) < 0.9f, "stick %d: a glow left at the top", pos);
  }
  CHECK(heroLength(HERO_COMET, 4) <= 1200, "a fast one");
  CHECK(!heroOn(h, 5000 + heroLength(HERO_COMET, 4), 1, a), "the comet is over after its length");
  HeroState tidy = h;
  CHECK(heroTidy(tidy, 5200, 4) && !heroTidy(tidy, 5000 + heroLength(HERO_COMET, 4), 4), "and forgotten");

  // the fireworks: about four seconds; every burst on one stick, where the volley's plan says;
  // the finale on all four at once; another start, another volley
  CHECK(heroLength(HERO_FIRE, 4) >= 3500 && heroLength(HERO_FIRE, 4) <= 4600, "a volley of about four seconds");
  const uint32_t stamps[2] = {20000u, 20730u};
  for (int w = 0; w < 2; w++) {
    HeroState fw;
    heroHit(fw, HERO_FIRE, true, stamps[w]);
    int on[4] = {0, 0, 0, 0}, rockets = 0, crackles = 0, colours = 0, small = 0, big = 0;
    int32_t gapLow = 99999, gapHigh = 0, before = 0;
    for (int j = 0; j < FIRE_BURSTS; j++) {
      const FireBurst fb = fireBurst(stamps[w], j, 4);
      CHECK(fb.stick >= 0 && fb.stick < 4 && fb.at >= 0 && fb.at + fb.life <= FIRE_MS, "burst %d fits the volley", j);
      on[fb.stick]++;
      rockets += fb.rocket; crackles += fb.crackle; colours |= 1 << fb.col;
      small += fb.radius < 17000; big += fb.radius > 26000;
      if (j) { const int32_t g = fb.at - before; if (g < gapLow) gapLow = g; if (g > gapHigh) gapHigh = g; }
      before = fb.at;
      // its white heart is on its own stick, at its height, 20 ms after it goes off
      heroOn(fw, stamps[w] + fb.at + 20, fb.stick + 1, a);
      CHECK(white(a, fb.centre * LEDS / 65536) > 0.6f, "volley %d burst %d: its heart on stick %d", w, j, fb.stick + 1);
      if (fb.rocket) {   // and its rocket half way up to there, half its climb earlier
        heroOn(fw, stamps[w] + fb.at - FIRE_ROCKET_MS / 2, fb.stick + 1, a);
        const int at = fb.centre / 2 * LEDS / 65536;
        CHECK(a[at * 3] > 0.5f, "volley %d burst %d: its rocket on the way up", w, j);
      }
    }
    CHECK(on[0] >= 2 && on[1] >= 2 && on[2] >= 2 && on[3] >= 2, "volley %d: every stick has bursts (%d %d %d %d)", w, on[0], on[1], on[2], on[3]);
    CHECK(gapHigh - gapLow >= 150, "volley %d: uneven timing (gaps %d to %d ms)", w, gapLow, gapHigh);
    CHECK(small >= 1 && big >= 1, "volley %d: small ones and big ones (%d, %d)", w, small, big);
    CHECK(rockets >= 1 && colours != 1 && colours != 2 && colours != 4 && colours != 8, "volley %d: rockets (%d) and more than one colour", w, rockets);
    (void)crackles;
    // the finale: a rocket up every stick, then all four lift at the same moment
    for (int pos = 1; pos <= 4; pos++) {
      float low = 9;
      heroOn(fw, stamps[w] + FIRE_FINALE_MS + 10, pos, a);
      for (int i = 0; i < LEDS; i++) if (white(a, i) < low) low = white(a, i);
      CHECK(low > 0.3f, "volley %d: the finale lifts stick %d (%.2f)", w, pos, low);
      CHECK(white(a, LEDS / 2) > 0.95f, "volley %d: the finale's heart on stick %d", w, pos);
      heroOn(fw, stamps[w] + FIRE_FINALE_MS - 10, pos, a);
      low = 9;
      for (int i = 0; i < LEDS; i++) if (white(a, i) < low) low = white(a, i);
      CHECK(low < 0.1f, "volley %d: not before it (stick %d, %.2f)", w, pos, low);
    }
    CHECK(!heroOn(fw, stamps[w] + FIRE_MS, 1, a), "volley %d: over after its length", w);
  }
  int same = 0, differ = 0;
  for (int j = 0; j < FIRE_BURSTS; j++) {
    const FireBurst x = fireBurst(stamps[0], j, 4), y = fireBurst(stamps[1], j, 4);
    if (x.at == y.at && x.stick == y.stick && x.centre == y.centre) same++;
  }
  HeroState f0, f1;
  heroHit(f0, HERO_FIRE, true, stamps[0]);
  heroHit(f1, HERO_FIRE, true, stamps[1]);
  for (int pos = 1; pos <= 4; pos++)
    for (int32_t t = 100; t < FIRE_FINALE_MS - FIRE_ROCKET_MS; t += 50) {
      heroOn(f0, stamps[0] + t, pos, a);
      heroOn(f1, stamps[1] + t, pos, b);
      if (memcmp(a, b, sizeof(a))) differ++;
    }
  CHECK(same <= 1 && differ > 150, "another start gives another volley (%d bursts alike, %d pictures differ)", same, differ);
}

// the highest pixel with light on it, or -1
static int topLit(const float* p) {
  for (int i = LEDS - 1; i >= 0; i--) if (p[i * 3] + p[i * 3 + 1] + p[i * 3 + 2] > 0.05f) return i;
  return -1;
}

// the least white on any pixel: high only when the whole stick is white
static float leastWhite(const float* p) {
  float low = 9;
  for (int i = 0; i < LEDS; i++) if (white(p, i) < low) low = white(p, i);
  return low;
}
// the light in the lowest twentieth of the stick
static float footLight(const float* p) {
  float sum = 0;
  for (int i = 0; i < LEDS / 20 * 3; i++) sum += p[i];
  return sum / (LEDS / 20 * 3);
}

static void heroCharge() {
  static float a[LEDS * 3], b[LEDS * 3];
  // held from 1000, repeated every 250 ms: the mass grows the same on all four.
  // It stays low (under a quarter of the stick for the first half of the hold, half at full after
  // CHARGE_FULL_MS) while its light grows, and what is under it dims.
  CHECK(CHARGE_FULL_MS >= 5000 && CHARGE_FULL_MS <= 7000, "full after about six seconds");
  CHECK(chargeFull(0) == 0 && chargeFull(CHARGE_FULL_MS / 2) == 128 && chargeFull(CHARGE_FULL_MS) == 256 && chargeFull(99999) == 256, "the charge by hold time");
  CHECK(chargeTop(0) == 0 && chargeTop(CHARGE_FULL_MS / 2) < 65536 / 4 && chargeTop(CHARGE_FULL_MS * 3 / 4) < 65536 * 2 / 5 &&
        chargeTop(CHARGE_FULL_MS) >= 65536 * 2 / 5 && chargeTop(CHARGE_FULL_MS) <= 65536 * 11 / 20 && chargeTop(12000) == 70000 && chargeTop(99999) == chargeTop(12000),
        "the mass stays low: %d %% half way, %d %% at full", chargeTop(CHARGE_FULL_MS / 2) * 100 / 65536, chargeTop(CHARGE_FULL_MS) * 100 / 65536);
  HeroState h;
  int last = -1;
  float lastKeep = 2, footEarly = 0, footLate = 0;
  for (uint32_t t = 1000; t <= 8000; t += 250) {
    heroHit(h, HERO_CHARGE, true, t);
    const int32_t held = (int32_t)(t + 200 - 1000);
    float keep = 1;
    for (int i = 0; i < LEDS * 3; i++) a[i] = 0;
    CHECK(heroPaint(h, t + 200, 1, 4, LEDS, HA, HB, a, &keep), "charging after %d ms", held);
    // The fill line is shared. Bolts above it move independently on each stick.
    const int top = chargeTop(held);
    CHECK(top >= last, "the fill keeps rising");
    for (int pos = 1; pos <= 4; pos++) {
      ShowFrame f;
      chargePrep({false, held, held}, pos, 4, LEDS, HA, HB, f);
      CHECK(f.fill && f.fillTop == top, "charge after %d ms: same fill height on stick %d", held, pos);
      CHECK(f.spTop == top, "glitter follows the fill");
    }
    if (held <= CHARGE_FULL_MS / 2) CHECK(top < 65536 / 4, "low fill in the first half");
    if (chargeFull(held) <= 80) CHECK(topLit(a) < LEDS / 4, "no early bolts");
    if (held < CHARGE_FULL_MS) {
      CHECK(keep < lastKeep, "and the show under it dimmer (%.2f)", keep);
    } else {
      CHECK(top > 32768, "the fill climbs above halfway after six seconds");
      CHECK(keep < 0.25f, "and the show under it nearly out (%.2f)", keep);
    }
    // the light at the foot, averaged over the four sticks (each has its own churn)
    float foot = footLight(a);
    for (int pos = 2; pos <= 4; pos++) { heroOn(h, t + 200, pos, b); foot += footLight(b); }
    foot /= 4;
    if (held == 1200) footEarly = foot;
    if (held == 5700) footLate = foot;
    last = top; lastKeep = keep;
  }
  CHECK(footLate > footEarly * 1.6f && footEarly > 0.05f, "the charge builds in the mass: the foot %.2f after 1.2 s, %.2f after 5.7 s", footEarly, footLate);
  {
    HeroState sp;
    for (uint32_t t = 0; t <= 5500; t += 250) heroHit(sp, HERO_CHARGE, true, t);
    int lo = 0, hi = 0;
    for (int pos = 1; pos <= 4; pos++) {   // white pixels in the lowest fortieth of the stick, early and late
      heroOn(sp, 600, pos, a);
      for (int i = 0; i < LEDS / 40; i++) if (white(a, i) > 0.5f) lo++;
      heroOn(sp, 5600, pos, a);
      for (int i = 0; i < LEDS / 40; i++) if (white(a, i) > 0.5f) hi++;
    }
    CHECK(hi > lo * 2 && hi > LEDS / 40 * 2, "the mass whitens with the hold (%d white pixels, then %d)", lo, hi);
  }
  // A long hold adds waves and a bright release.
  heroHit(h, HERO_CHARGE, false, 8300);
  const int32_t len = chargeBurstMs(7300);
  CHECK(chargeBurstMs(0) == 450 && chargeBurstMs(3000) == 975 && chargeBurstMs(6000) == 1500 &&
        len == 1822 && chargeBurstMs(12000) == 3000 && chargeBurstMs(99000) == 3000, "charge release timings");
  for (int pos = 1; pos <= 4; pos++) {
    int high = 0;
    float most = 0;
    int was = -1;
    bool up = true;
    for (int32_t t = 0; t < len; t += 10) {
      heroOn(h, 8300 + t, pos, a);
      if (leastWhite(a) > most) most = leastWhite(a);
      const int top = topLit(a);
      if (top > high) high = top;
      if (t <= 150) { if (top < was) up = false; was = top; }
    }
    CHECK(most > 0.5f && most < 0.55f, "overloaded charge: brief lift on stick %d (%.2f)", pos, most);
    CHECK(up && high == LEDS - 1, "release: the light flies up stick %d to its top (%d)", pos, high);
    heroOn(h, 8300 + len / 2, pos, a);
    CHECK(lit(a) > 0.005f, "release: stick %d fading half way (%.3f)", pos, lit(a));
    CHECK(!heroOn(h, 8300 + len, pos, a) && lit(a) == 0, "release: stick %d dark after the burst", pos);
  }
  { float keep = 1; for (int i = 0; i < LEDS * 3; i++) a[i] = 0; heroPaint(h, 8300 + len - 50, 1, 4, LEDS, HA, HB, a, &keep); CHECK(keep > 0.9f, "the show is back by the end of the burst (%.2f)", keep); }
  HeroState done = h;
  CHECK(heroTidy(done, 8300 + len - 1, 4) && !heroTidy(done, 8300 + len, 4), "and forgotten");
  // A half charge sends its main wave to about two thirds, with a brief full-length glow.
  HeroState half;
  for (uint32_t t = 0; t <= 3000; t += 250) heroHit(half, HERO_CHARGE, true, t);
  heroHit(half, HERO_CHARGE, false, 3000);
  int high = 0;
  float most = 0;
  for (int32_t t = 0; t < chargeBurstMs(3000); t += 10) {
    heroOn(half, 3000 + t, 2, a);
    if (topLit(a) > high) high = topLit(a);
    if (leastWhite(a) > most) most = leastWhite(a);
  }
  CHECK(chargeTop(3000) + chargeReach(3000) == 45971 && high == LEDS-1 && most < 0.2f, "half charge: limited reach with a faint glow");
  CHECK(chargeBurstMs(3000) > chargeBurstMs(120) + 300 && chargeBurstMs(6000) > chargeBurstMs(3000) + 300 && chargeReach(6000) > chargeReach(3000) * 3 / 2,
        "longer held: longer and further");
  // a tap: a small pop at the floor, soon over, and no flash
  HeroState tap;
  heroHit(tap, HERO_CHARGE, true, 100);
  heroHit(tap, HERO_CHARGE, false, 220);
  high = 0; most = 0;
  float light = 0;
  for (int32_t t = 0; t < chargeBurstMs(120); t += 10) {
    heroOn(tap, 220 + t, 3, a);
    if (topLit(a) > high) high = topLit(a);
    if (leastWhite(a) > most) most = leastWhite(a);
    if (lit(a) > light) light = lit(a);
  }
  CHECK(high > 8 && high < LEDS / 4 && most < 0.01f && light > 0.002f, "a tap pops at the floor (up to %d of %d)", high, LEDS);
  CHECK(chargeBurstMs(120) < 520 && !heroOn(tap, 220 + chargeBurstMs(120), 3, a), "and is over in half a second");
  // A lost release still fires 600 ms after the last on:true.
  HeroState lost;
  for (uint32_t t = 1000; t <= 3500; t += 250) heroHit(lost, HERO_CHARGE, true, t);
  const uint32_t go = 3500 + HOLD_KEEP_MS;
  const int32_t lostLen = chargeBurstMs((int32_t)(go - 1000));
  for (int pos = 1; pos <= 4; pos++) {
    heroOn(lost, go - 10, pos, a);
    ChargeLayer layers[2];
    CHECK(chargeLayers(lost,go-1,layers) == 1 && !layers[0].burst && lit(a) > 0, "still charging before timeout");
    CHECK(chargeLayers(lost,go,layers) == 1 && layers[0].burst && layers[0].age == 0 &&
          layers[0].held == 3100, "lost release: fires exactly 600 ms after the last press");
    most = 0;
    for (int32_t t = 0; t < lostLen; t += 10) { heroOn(lost, go + t, pos, a); if (leastWhite(a) > most) most = leastWhite(a); }
    CHECK(most < 0.2f, "lost release: limited glow on stick %d (%.2f)", pos, most);
    CHECK(!heroOn(lost, go + lostLen, pos, a), "lost release: stick %d dark after it", pos);
    CHECK(!heroOn(lost, go + 60000, pos, a), "and it never hangs");
  }
  HeroState gone = lost;
  CHECK(heroTidy(gone, go + 100, 4) && !heroTidy(gone, go + lostLen, 4), "lost release: forgotten");
  // pressed again while the last one bursts: the burst plays on beside the new fill
  HeroState again;
  for (uint32_t t = 0; t <= 3000; t += 250) heroHit(again, HERO_CHARGE, true, t);
  heroHit(again, HERO_CHARGE, false, 3100);
  heroHit(again, HERO_CHARGE, true, 3200);
  ChargeLayer layers[2];
  CHECK(chargeLayers(again, 3300, layers) == 2 && !layers[0].burst && layers[0].age == 100 && layers[1].burst && layers[1].age == 200 && layers[1].held == 3100,
        "a new press over a burst: both run");
  CHECK(chargeLayers(again, 3100 + chargeBurstMs(3100), layers) == 1, "then only the new one");
  HeroState keepOn = again;
  CHECK(heroTidy(keepOn, 3100 + chargeBurstMs(3100) - 1, 4) && keepOn.hold[HERO_CHARGE].pop, "the old burst is kept until it ends");
  heroTidy(keepOn, 3100 + chargeBurstMs(3100), 4);
  CHECK(!keepOn.hold[HERO_CHARGE].pop, "and then dropped");
  // blinders and charge are two holds: one does not touch the other
  HeroState two;
  heroHit(two, HERO_BLIND, true, 0);
  heroHit(two, HERO_CHARGE, true, 0);
  heroHit(two, HERO_CHARGE, false, 200);
  CHECK(blindLevel(two, 400) == 256 && chargeLayers(two, 300, layers) == 1 && layers[0].burst, "the two holds are apart");
}

// a song whose beats are not 500 ms apart: 610 and 430 ms in turn, the first at 300 ms
struct GridSong {
  Cue cues[2];
  uint16_t gaps[63];
  Song song;
  GridSong() {
    cues[0] = fxCue(0, PULSE, 0, 4, 255);
    Cue end = {60000, LOOK, SET_EFFECT, 0, ALL, 0, 0, ""};
    cues[1] = end;
    for (int i = 0; i < 63; i++) gaps[i] = (i % 2) ? 430 : 610;
    song = Song{"grid", "Grid", 62000, cues, 2, 300, gaps, 64, nullptr, 0};
  }
};

// stick `pos` at `clock` over dark sticks, with the song at `beat`
static bool heroAt(const HeroState& h, uint32_t clock, int pos, float* out, int32_t beat = NO_BEAT, float* keep = nullptr) {
  for (int i = 0; i < LEDS * 3; i++) out[i] = 0;
  return heroPaint(h, clock, pos, 4, LEDS, HA, HB, out, keep, beat);
}

static void heroKit() {
  static float a[LEDS * 3], b[LEDS * 3], c[LEDS * 3];

  // ----- kick: the same on all four, there in its first frame, a thump two thirds of the stick
  // high with a white core, gone in KICK_MS, and never smeared
  HeroState k;
  heroHit(k, HERO_KICK, true, 1000);
  for (int32_t t = 0; t < KICK_MS; t += 5) {
    float keep = 0;
    heroAt(k, 1000 + t, 1, a, NO_BEAT, &keep);
    for (int pos = 2; pos <= 4; pos++) { heroAt(k, 1000 + t, pos, b); CHECK(!memcmp(a, b, sizeof(a)), "kick after %d ms: stick %d as stick 1", t, pos); }
    CHECK(t < 80 ? (keep > 0.55f && keep < 0.7f) : (t >= 160 ? keep == 1.0f : (keep > 0.6f && keep < 1.0f)), "kick after %d ms: the show under it dips only at first (%.2f)", t, keep);
    CHECK(leastWhite(a) < 0.05f, "kick after %d ms: never the whole stick white (%.2f)", t, leastWhite(a));
  }
  heroAt(k, 1000, 1, a);
  CHECK(white(a, 0) > 0.99f && topLit(a) > LEDS / 3 && topLit(a) < LEDS * 7 / 10, "the kick is there in its first frame, white at the floor, over a third of the stick (to %d)", topLit(a));
  heroAt(k, 1000 + KICK_BODY_MS, 1, a);
  CHECK(white(a, 0) > 0.99f && white(a, LEDS / 4) > 0.5f && topLit(a) > LEDS * 6 / 10, "60 ms on: still full, white a quarter of the way up, light to %d of %d", topLit(a), LEDS);
  CHECK(a[(LEDS * 2 / 3) * 3] > 0.05f && white(a, LEDS - 1) < 0.01f, "two thirds of the stick high, the top dark");
  bool offTop = false;
  for (int32_t t = KICK_BODY_MS; t < KICK_MS; t += 5) { heroAt(k, 1000 + t, 1, b); if (b[(LEDS - 1) * 3] > 0.02f) offTop = true; }
  CHECK(offTop, "its spark flies off the top");
  heroAt(k, 1000 + KICK_MS * 3 / 4, 1, b);
  CHECK(white(b, 0) < 0.3f && lit(b) > 0, "and dying (%.2f at the floor three quarters through)", white(b, 0));
  CHECK(KICK_MS <= 350 && !heroAt(k, 1000 + KICK_MS, 1, a), "and gone in %d ms, before the next beat at 128 a minute", KICK_MS);
  // tapped again 120 ms on: until the new one starts the old one plays, then only the new one
  HeroState one, two;
  heroHit(two, HERO_KICK, true, 1000);
  heroHit(two, HERO_KICK, true, 1120);
  heroHit(two, HERO_KICK, true, 1120);           // heard twice
  heroHit(one, HERO_KICK, true, 1000);
  heroAt(two, 1110, 2, a); heroAt(one, 1110, 2, b);
  CHECK(!memcmp(a, b, sizeof(a)), "before the second kick starts: the first");
  HeroState fresh;
  heroHit(fresh, HERO_KICK, true, 1120);
  for (int32_t t = 0; t < KICK_MS; t += 20) {
    heroAt(two, 1120 + t, 2, a); heroAt(fresh, 1120 + t, 2, b);
    CHECK(!memcmp(a, b, sizeof(a)), "tapped fast: %d ms into the second kick there is only the second", t);
  }
  // sixteenths at 128 a minute for two seconds: every tap its own punch, none merged
  HeroState fast;
  int punches = 0;
  bool was = false;
  for (uint32_t t = 0; t < 2000; t++) {
    if (t % 117 == 0) heroHit(fast, HERO_KICK, true, t + KICK_LEAD_MS);
    heroAt(fast, t, 1, a);
    const bool now = white(a, LEDS / 4) > 0.6f;   // the white core a quarter of the way up: each thump brings it back
    if (now && !was) punches++;
    was = now;
    heroTidy(fast, t, 4);
  }
  CHECK(punches == 17, "seventeen taps, seventeen punches (%d)", punches);

  // ----- storm: glitter on every stick, each its own, over the show without dimming it
  HeroState st;
  for (uint32_t t = 1000; t <= 3000; t += 250) heroHit(st, HERO_STORM, true, t);
  float mean = 0;
  int frames = 0;
  for (int32_t t = 1200; t < 3000; t += 50)
    for (int pos = 1; pos <= 4; pos++) {
      float keep = 0;
      CHECK(heroAt(st, t, pos, a, NO_BEAT, &keep) && keep == 1.0f, "the storm leaves the show under it alone");
      CHECK(leastWhite(a) < 0.01f && lit(a) > 0.01f, "storm at %d ms on stick %d: glitter, not a wash (%.3f)", t, pos, lit(a));
      mean += lit(a); frames++;
    }
  mean /= frames;
  CHECK(mean > 0.02f && mean < 0.14f, "the storm costs little: %.3f of full", mean);
  heroAt(st, 2000, 1, a); heroAt(st, 2000, 2, b);
  CHECK(memcmp(a, b, sizeof(a)) != 0, "each stick its own glitter");
  heroAt(st, 2000, 1, b);
  CHECK(!memcmp(a, b, sizeof(a)), "and the same stick the same");
  // it swells on the song's beat
  float onBeat = 0, offBeat = 0;
  for (int pos = 1; pos <= 4; pos++)
    for (int32_t t = 1500; t < 2900; t += 37) {
      heroAt(st, t, pos, a, 7 * 1024 + 20); onBeat += lit(a);
      heroAt(st, t, pos, a, 7 * 1024 + 1000); offBeat += lit(a);
    }
  CHECK(onBeat > offBeat * 1.15f, "thicker on the beat (%.2f) than before the next (%.2f)", onBeat, offBeat);
  // the release is lost: it thins out from 600 ms after the last on:true and is gone
  CHECK(heroAt(st, 3000 + HOLD_KEEP_MS + STORM_OUT_MS - 1, 1, a) && !heroAt(st, 3000 + HOLD_KEEP_MS + STORM_OUT_MS, 1, a), "the storm ends after its hold");
  heroAt(st, 3000 + HOLD_KEEP_MS - 10, 1, a); heroAt(st, 3000 + HOLD_KEEP_MS + STORM_OUT_MS * 3 / 4, 1, b);
  CHECK(lit(b) < lit(a) * 0.6f, "thinning out (%.3f then %.3f)", lit(a), lit(b));
  HeroState stGone = st;
  CHECK(heroTidy(stGone, 3000 + HOLD_KEEP_MS, 4) && !heroTidy(stGone, 3000 + HOLD_KEEP_MS + STORM_OUT_MS, 4), "and forgotten");

  // ----- sides: locked to the song's beats, whatever their spacing
  CHECK(heroSide(1, 4) == 0 && heroSide(2, 4) == 0 && heroSide(3, 4) == 1 && heroSide(4, 4) == 1, "sticks 1 and 2 against 3 and 4");
  CHECK(heroSide(1, 1) == 0 && heroSide(1, 2) == 0 && heroSide(2, 2) == 1 && heroSide(2, 3) == 0 && heroSide(3, 3) == 1, "and with fewer sticks");
  GridSong grid;
  BeatCursor cursor;
  HeroState sd;
  for (uint32_t t = 0; t <= 9000; t += 250) heroHit(sd, HERO_SIDES, true, t);
  int32_t T = 300;
  for (int beat = 0; beat < 16; beat++) {
    static float px[4][LEDS * 3];
    const int32_t bq = beatQ(grid.song, cursor, T + 40);
    CHECK((bq >> 10) == beat && (bq & 1023) < 120, "the song's beat %d is at %d ms", beat, T);
    float keep = 1;
    for (int pos = 1; pos <= 4; pos++) heroAt(sd, (uint32_t)(T + 40), pos, px[pos - 1], bq, &keep);
    const int hit = beat & 1;
    CHECK(lit(px[hit * 2]) > 0.2f && lit(px[2 - hit * 2]) == 0, "beat %d (at %d ms): the %s pair is hit, the other dark (%.2f, %.2f)", beat, T,
          hit ? "right" : "left", lit(px[hit * 2]), lit(px[2 - hit * 2]));
    CHECK(!memcmp(px[0], px[1], sizeof(px[0])) && !memcmp(px[2], px[3], sizeof(px[0])), "beat %d: the two sticks of a side alike", beat);
    CHECK(leastWhite(px[hit * 2]) < 0.2f, "beat %d: a hit in colour, not white", beat);
    CHECK(keep > 0.4f && keep < 0.5f, "the show steps back for the sides (%.2f)", keep);
    // 30 ms before the next beat the side that was hit has nearly died, and the other shows only its echo
    const int32_t next = T + grid.gaps[beat];
    const int32_t late = beatQ(grid.song, cursor, next - 30);
    heroAt(sd, (uint32_t)(next - 30), hit * 2 + 1, a, late);
    heroAt(sd, (uint32_t)(next - 30), 3 - hit * 2, b, late);
    CHECK((late >> 10) == beat && lit(a) < 0.02f && lit(b) < 0.02f && topLit(b) < LEDS / 3, "beat %d: both low before the next", beat);
    T = next;
  }
  // half a beat in: the resting side's echo, low on the stick
  { BeatCursor c2; const int32_t bq = beatQ(grid.song, c2, 300 + 610 / 2 + 20);
    heroAt(sd, 300 + 610 / 2 + 20, 3, a, bq);
    CHECK(lit(a) > 0.005f && topLit(a) < LEDS / 3, "the half beat: an echo low on the resting side (to %d)", topLit(a)); }
  // no song: 120 a minute from the press
  HeroState free;
  for (uint32_t t = 1000; t <= 4000; t += 250) heroHit(free, HERO_SIDES, true, t);
  for (int beat = 0; beat < 5; beat++) {
    const uint32_t t = 1000 + (uint32_t)(beat * SIDES_BEAT_MS) + 60;
    heroAt(free, t, 1, a); heroAt(free, t, 4, b);
    CHECK((beat & 1) ? (lit(b) > 0.2f && lit(a) == 0) : (lit(a) > 0.2f && lit(b) == 0), "no song, beat %d: the sides trade every %d ms", beat, SIDES_BEAT_MS);
  }
  CHECK(heroAt(free, 4000 + HOLD_KEEP_MS + SIDES_OUT_MS - 1, 1, a) && !heroAt(free, 4000 + HOLD_KEEP_MS + SIDES_OUT_MS, 1, a), "the sides end after their hold");
  HeroState sdGone = free;
  CHECK(!heroTidy(sdGone, 4000 + HOLD_KEEP_MS + SIDES_OUT_MS, 4), "and are forgotten");

  // ----- blackout: the show is cut from the top down, stays dark, and comes back from the floor up
  HeroState bk;
  for (uint32_t t = 1000; t <= 2000; t += 250) heroHit(bk, HERO_BLACK, true, t);
  heroHit(bk, HERO_BLACK, false, 2100);
  for (int pos = 1; pos <= 4; pos++) {
    float keep = 1;
    for (int i = 0; i < LEDS * 3; i++) a[i] = 0.5f;
    heroPaint(bk, 1000 + BLACK_IN_MS / 2, pos, 4, LEDS, HA, HB, a, &keep);
    CHECK(a[0] == 0.5f && a[(LEDS / 4) * 3] == 0.5f && a[(LEDS * 3 / 4) * 3] == 0 && a[(LEDS - 1) * 3] == 0 && fabsf(keep - 0.5f) < 0.02f,
          "blackout, stick %d: the curtain half way down after %d ms", pos, BLACK_IN_MS / 2);
    for (int32_t t = 1000 + BLACK_IN_MS; t <= 2100; t += 50) {
      for (int i = 0; i < LEDS * 3; i++) a[i] = 0.5f;
      CHECK(heroPaint(bk, t, pos, 4, LEDS, HA, HB, a, &keep) && lit(a) == 0 && keep == 0, "blackout, stick %d: dark at %d ms", pos, t);
    }
    // let go: back from the floor up, all of it within BLACK_OUT_MS, behind a front in colour
    for (int i = 0; i < LEDS * 3; i++) a[i] = 0.5f;
    heroPaint(bk, 2100 + BLACK_OUT_MS / 2, pos, 4, LEDS, HA, HB, a, &keep);
    CHECK(a[2] >= 0.5f && a[(LEDS / 4) * 3 + 2] >= 0.5f && a[(LEDS - 1) * 3] == 0, "blackout, stick %d: coming back from the floor", pos);
    for (int i = 0; i < LEDS * 3; i++) a[i] = 0.5f;
    heroPaint(bk, 2100 + BLACK_OUT_MS, pos, 4, LEDS, HA, HB, a, &keep);
    float low = 9;
    for (int i = 0; i < LEDS * 3; i++) if (a[i] < low) low = a[i];
    CHECK(low >= 0.5f && keep == 1.0f, "blackout, stick %d: the whole show back %d ms after the release", pos, BLACK_OUT_MS);
    float most = 0, burst = 0;
    for (int32_t t = 0; t < BLACK_BURST_MS; t += 10) {
      heroAt(bk, 2100 + t, pos, a);
      if (leastWhite(a) > most) most = leastWhite(a);
      if (lit(a) > burst) burst = lit(a);
    }
    CHECK(most < 0.2f && burst > 0.01f, "blackout, stick %d: a burst on the way back and no white frame (%.2f)", pos, most);
    CHECK(!heroAt(bk, 2100 + BLACK_BURST_MS, pos, a), "blackout, stick %d: over %d ms after the release", pos, BLACK_BURST_MS);
  }
  // the other heroes still play over the dark
  HeroState dark;
  for (uint32_t t = 1000; t <= 2000; t += 250) heroHit(dark, HERO_BLACK, true, t);
  heroHit(dark, HERO_KICK, true, 1500);
  for (int i = 0; i < LEDS * 3; i++) a[i] = 0.5f;
  heroPaint(dark, 1500, 2, 4, LEDS, HA, HB, a);
  CHECK(a[0] > 0.9f && a[(LEDS - 1) * 3] == 0, "a kick in the blackout: the kick on dark sticks");
  // the release is lost: the show is back 600 ms after the last on:true all the same
  HeroState lostBk;
  heroHit(lostBk, HERO_BLACK, true, 1000);
  for (int i = 0; i < LEDS * 3; i++) a[i] = 0.5f;
  heroPaint(lostBk, 1000 + HOLD_KEEP_MS - 10, 1, 4, LEDS, HA, HB, a);
  CHECK(lit(a) == 0, "lost release: still dark 590 ms on");
  for (int i = 0; i < LEDS * 3; i++) a[i] = 0.5f;
  heroPaint(lostBk, 1000 + HOLD_KEEP_MS + BLACK_OUT_MS, 1, 4, LEDS, HA, HB, a);
  CHECK(a[(LEDS - 1) * 3 + 2] >= 0.5f && a[2] >= 0.5f, "lost release: the show back after 600 ms");
  CHECK(!heroAt(lostBk, 1000 + HOLD_KEEP_MS + BLACK_BURST_MS, 1, a), "lost release: over");
  HeroState bkGone = lostBk;
  CHECK(heroTidy(bkGone, 1000 + HOLD_KEEP_MS, 4) && !heroTidy(bkGone, 1000 + HOLD_KEEP_MS + BLACK_BURST_MS, 4), "lost release: forgotten");
  // a tap: the curtain only starts down, and the show is whole again BLACK_OUT_MS after the release
  HeroState tapBk;
  heroHit(tapBk, HERO_BLACK, true, 1000);
  heroHit(tapBk, HERO_BLACK, false, 1050);
  for (int i = 0; i < LEDS * 3; i++) a[i] = 0.5f;
  heroPaint(tapBk, 1049, 1, 4, LEDS, HA, HB, a);
  CHECK(a[(LEDS / 2) * 3] == 0.5f && a[(LEDS - 1) * 3] == 0, "a tapped blackout: the curtain a third of the way down");

  // ----- no hero but the blinders lights a whole stick white, at any moment, alone or all at once
  for (int kind = 0; kind <= HERO_COUNT; kind++) {
    if (kind == HERO_BLIND) continue;
    HeroState h;
    for (int each = 0; each < HERO_COUNT; each++) {
      if (each == HERO_BLIND || (kind < HERO_COUNT && each != kind)) continue;
      if (HEROES[each].hold) { for (uint32_t t = 1000; t <= 8000; t += 250) heroHit(h, each, true, t); heroHit(h, each, false, 8100); }
      else { heroHit(h, each, true, 1000); heroHit(h, each, true, 8100); }
    }
    float most = 0;
    for (int pos = 1; pos <= 4; pos++)
      for (int32_t t = 1000; t < 13000; t += 17) {
        heroAt(h, t, pos, c, (t * 1024) / 470);
        if (leastWhite(c) > most) most = leastWhite(c);
      }
    if (kind < HERO_COUNT) CHECK(most < (kind == HERO_STORM ? 0.65f : kind == HERO_CHARGE ? 0.55f : kind == HERO_FIRE ? 0.5f : kind == HERO_COMET ? 0.25f : 0.2f), "%s never lights a whole stick white (%.2f)", HEROES[kind].id, most);
    else CHECK(most < 0.75f, "nor do the seven of them together (%.2f)", most);
  }
  // and the blinders do
  HeroState bl;
  heroHit(bl, HERO_BLIND, true, 1000);
  heroAt(bl, 1300, 1, c);
  CHECK(leastWhite(c) > 0.79f, "the blinders light it all");
}

static void heroHold() {
  static float a[LEDS * 3], b[LEDS * 3];
  // pressed at 1000, repeated every 250 ms, released at 1900
  HeroState h;
  for (uint32_t t = 1000; t <= 1750; t += 250) heroHit(h, HERO_BLIND, true, t);
  CHECK(blindLevel(h, 999) == 0 && blindLevel(h, 1000 + BLIND_ATTACK_MS) == 256 && blindLevel(h, 1899) == 256, "blinders on while held");
  heroHit(h, HERO_BLIND, false, 1900);
  CHECK(blindLevel(h, 1900) == 256 && blindLevel(h, 1900 + BLIND_RELEASE_MS / 2) == 128 && blindLevel(h, 1900 + BLIND_RELEASE_MS) == 0, "a soft release in %d ms", BLIND_RELEASE_MS);
  heroHit(h, HERO_BLIND, true, 1750);            // a repeat from before the release, heard late
  CHECK(blindLevel(h, 1900 + BLIND_RELEASE_MS) == 0, "a late repeat does not bring them back");
  CHECK(!heroTidy(h, 1900 + BLIND_RELEASE_MS, 4), "over");
  // the release is lost: they end 600 ms after the last on:true
  HeroState lost;
  for (uint32_t t = 1000; t <= 2000; t += 250) heroHit(lost, HERO_BLIND, true, t);
  CHECK(blindLevel(lost, 2000 + HOLD_KEEP_MS - 1) == 256, "still on 599 ms after the last repeat");
  CHECK(blindLevel(lost, 2000 + HOLD_KEEP_MS) == 256 && blindLevel(lost, 2000 + HOLD_KEEP_MS + 1) < 256, "letting go at 600 ms");
  CHECK(blindLevel(lost, 2000 + HOLD_KEEP_MS + BLIND_RELEASE_MS) == 0, "dark %d ms later", BLIND_RELEASE_MS);
  CHECK(heroTidy(lost, 2000 + HOLD_KEEP_MS, 4) && !heroTidy(lost, 2000 + HOLD_KEEP_MS + BLIND_RELEASE_MS, 4), "and forgotten");
  CHECK(HOLD_KEEP_MS == 600, "600 ms, as the phone expects");
  // a single tap with no repeat and no release: the same 600 ms
  HeroState tap;
  heroHit(tap, HERO_BLIND, true, 500);
  CHECK(blindLevel(tap, 1000) == 256 && blindLevel(tap, 500 + HOLD_KEEP_MS + BLIND_RELEASE_MS) == 0, "one on:true alone");
  // a stick that missed two repeats lets go, and comes back with the next one
  HeroState gap;
  heroHit(gap, HERO_BLIND, true, 1000);
  CHECK(blindLevel(gap, 1790) == 0, "missed repeats: let go");
  heroHit(gap, HERO_BLIND, true, 1800);
  CHECK(blindLevel(gap, 1800 + BLIND_ATTACK_MS) == 256, "and on again with the next");
  // pressed again right after a release
  heroHit(h, HERO_BLIND, true, 2300);
  CHECK(blindLevel(h, 2300 + BLIND_ATTACK_MS) == 256, "a new press after a release");
  HeroState steady;
  for (uint32_t t=0; t<9000; t+=250) {
    heroHit(steady,HERO_BLIND,true,t);
    if (t>0) CHECK(blindLevel(steady,t+100)==256,"steady light during an extended hold");
  }
  // all four sticks: the same warm white, every pixel
  HeroState on;
  heroHit(on, HERO_BLIND, true, 0);
  heroOn(on, 300, 1, a);
  CHECK(near(a[0], 1.0f) && a[1] > 0.85f && a[2] > 0.7f && a[2] < a[1] && a[1] < a[0], "warm white (%.2f %.2f %.2f)", a[0], a[1], a[2]);
  for (int i = 1; i < LEDS; i++) CHECK(!memcmp(a, &a[i * 3], 3 * sizeof(float)), "every pixel the same");
  for (int pos = 2; pos <= 4; pos++) { heroOn(on, 300, pos, b); CHECK(!memcmp(a, b, sizeof(a)), "stick %d shows the same as stick 1", pos); }
  // a release for a one-shot is nothing, and on:false alone starts nothing
  HeroState none;
  heroHit(none, HERO_BLIND, false, 100);
  heroHit(none, HERO_COMET, false, 100);
  CHECK(blindLevel(none, 150) == 0, "a release alone lights nothing");
}

static void heroOver() {
  static float show[LEDS * 3], out[LEDS * 3], bare[LEDS * 3];
  // over a show: the song's pulse, with a comet started at song time 2000 (clock = song time here)
  FxSong s(fxCue(0, PULSE, 0, 4, 255), 30000);
  HeroState h;
  heroHit(h, HERO_COMET, true, 2000);
  picture(s.song, 2, 2000 + COMET_CLIMB_MS / 3, show);
  memcpy(out, show, sizeof(out));
  float keep = 1;
  const uint8_t A[3] = {255, 64, 160}, B[3] = {64, 96, 255};
  CHECK(heroPaint(h, 2000 + COMET_CLIMB_MS / 3, 2, 4, LEDS, A, B, out, &keep), "a comet over the show");
  CHECK(keep < 0.8f && keep > 0.5f, "the show under it is turned down a little (%.2f)", keep);
  const int hd = head(out);
  CHECK(hd > LEDS / 4 && hd < LEDS * 3 / 4, "its head is part way up stick 2 (%d)", hd);
  CHECK(out[(LEDS - 1) * 3] <= show[(LEDS - 1) * 3] * keep + 1e-4f, "above the head only the show, turned down");
  CHECK(out[hd * 3 + 1] > show[hd * 3 + 1] + 0.5f, "the head is far brighter than the show under it");
  // over no show: the same comet on a dark stick is the same light, less the show
  for (int i = 0; i < LEDS * 3; i++) bare[i] = 0;
  CHECK(heroPaint(h, 2000 + COMET_CLIMB_MS / 3, 2, 4, LEDS, A, B, bare), "a comet over nothing");
  bool same = true;
  for (int i = 0; i < LEDS * 3; i++) if (fabsf(out[i] - (show[i] * keep + bare[i])) > 1e-4f) same = false;
  CHECK(same, "over a show it is the show turned down plus the comet");
  CHECK(abs(head(bare) - hd) <= 8, "the same head with or without a show (%d, %d)", head(bare), hd);
  // when nothing runs the frame is left alone
  memcpy(out, show, sizeof(out));
  CHECK(!heroPaint(h, 1990, 2, 4, LEDS, A, B, out) && !memcmp(out, show, sizeof(out)), "before the start: untouched");
  CHECK(!heroPaint(h, 9000, 2, 4, LEDS, A, B, out) && !memcmp(out, show, sizeof(out)), "after the end: untouched");
  CHECK(!heroPaint(HeroState(), 2000, 2, 4, LEDS, A, B, out) && !memcmp(out, show, sizeof(out)), "no hit: untouched");
  // blinders over a show: full white, the show still under them
  HeroState bl;
  heroHit(bl, HERO_BLIND, true, 2000);
  memcpy(out, show, sizeof(out));
  heroPaint(bl, 2300, 2, 4, LEDS, A, B, out, &keep);
  float low = 9;
  for (int i = 0; i < LEDS * 3; i++) if (out[i] < low) low = out[i];
  CHECK(low >= 0.79f && keep == 1.0f, "blinders: every value at least warm white (%.2f)", low);

  // rapid taps: two comets run together, a third takes the older one's place, a double tap is one
  HeroState taps;
  heroHit(taps, HERO_COMET, true, 1000);
  heroHit(taps, HERO_COMET, true, 1040);         // within 80 ms: the same tap
  CHECK(taps.shot[HERO_COMET][0].live && !taps.shot[HERO_COMET][1].live, "a double tap is one comet");
  heroHit(taps, HERO_COMET, true, 1300);
  CHECK(taps.shot[HERO_COMET][1].live && taps.shot[HERO_COMET][1].start == 1300, "a second comet 300 ms later");
  heroOn(taps, 1400, 1, out);                    // the first glowing at the top, the second on its way up
  HeroState one;
  heroHit(one, HERO_COMET, true, 1300);
  heroOn(one, 1400, 1, bare);
  CHECK(head(bare) < LEDS * 3 / 4 && head(out) == LEDS - 1 && white(out, head(bare)) > 0.8f, "both run: one climbing (%d), one at the top", head(bare));
  heroHit(taps, HERO_COMET, true, 1500);
  CHECK(taps.shot[HERO_COMET][0].start == 1500 && taps.shot[HERO_COMET][1].start == 1300, "a third replaces the oldest");
  // thirty taps a second on every button for three seconds: always a sane picture
  HeroState mash;
  bool ok = true;
  for (uint32_t t = 0; t < 3000; t += 33) {
    heroHit(mash, (int)((t / 33) % HERO_COUNT), ((t / 33) & 4) != 0, t + 60);
    for (int pos = 1; pos <= 4; pos++) {
      heroOn(mash, t, pos, out);
      for (int i = 0; i < LEDS * 3; i++) if (!(out[i] >= 0 && out[i] < 8.0f)) ok = false;
    }
    heroTidy(mash, t, 4);
  }
  CHECK(ok, "mashing every button never gives a bad value");
  CHECK(!heroTidy(mash, 3060 + 5000, 4), "and it all ends");
}

int main() {
  heroAgree();
  heroCharge();
  heroKit();
  heroHold();
  heroOver();
  fxLooks();
  fxSame();
  fxChase();
  fxDrop();
  fxBaked();
  groups();
  looks();
  cues();
  beats();
  epochs();
  baked();
  printf("parade: %d checks, %d failed\n", checks, failures);
  return failures ? 1 : 0;
}
