// Checks src/score2.h (the drawing of a score2 song) and what src/parade.h adds for it, on a
// computer, with the Composer scores baked by tools/parade_bake.py (the set "composer" of
// firmware/parade):
//   the playlist       ids, titles and order as the phone expects them
//   the pack reader    every baked pack checks out; damaged ones are refused, and what is not
//                      refused is drawn without reading outside the pack (run.sh builds this
//                      with the address sanitizer when the compiler has one)
//   one picture        a frame is the same whatever was drawn before it (a seek, a stick that
//                      joins mid-song), for every song and each of the four places in the line
//   the song before    its colours at the start, the song's own from handoverMs on; the second
//                      of mixed pictures after the phone changes the song; the show state that
//                      carries "the song before" from stick to stick
//   the heroes         drawn over a score2 song, with the song's beats and two of its colours
//   the build options  the floor (S2_FLOOR), and what a slow picture leaves out (S2_BUDGET_US)
//   the plain version  score2_ref.h is the renderer as it was before it was made quick (bike-9):
//                      both draw every song, in order and at random times, and every value of
//                      every picture is the same
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

#include "parade_data.h"
#include "score2.h"
#include "score2_ref.h"

using namespace parade;

static int failures = 0;
static long checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; if (failures < 40) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static const int LEDS = 389, STICKS = 4;
static uint32_t rngState = 12345;
static uint32_t rnd() { rngState = rngState * 1664525u + 1013904223u; return rngState >> 8; }

// One stick's frame of a song, on buffers of its own filled with rubbish first: nothing a frame
// needs may be left over from the frame before.
struct Bench {
  std::vector<int32_t> acc;
  std::vector<uint16_t> field;
  score2::Work w;
  explicit Bench(int pixels = LEDS) : acc(pixels * 3), field(pixels) { w.acc = acc.data(); w.field = field.data(); }
  void rubbish() {
    for (auto& v : acc) v = (int32_t)rnd();
    for (auto& v : field) v = (uint16_t)rnd();
    for (auto& v : w.lut) v = (uint16_t)rnd();
    // where things were found last time is only where a search starts: anything may stand there
    w.barAt = (int32_t)rnd() - 8000000; w.beatAt = (int32_t)rnd() - 8000000;
    for (auto& v : w.partAt) v = (int32_t)rnd() - 8000000;
    for (auto& v : w.trackAt) v = (int16_t)rnd();
    for (auto& v : w.keyAt) v = (int16_t)rnd();
    for (auto& v : w.cellAt) v = (int16_t)rnd();
  }
};
static score2::Pack packOf(const Song& s, const Song* from = nullptr) {
  score2::Pack P;
  P.p = s.pack;
  if (from) { score2::Pack F; F.p = from->pack; P.cameFrom = F.palette(); }
  return P;
}
static bool draw(Bench& b, const score2::Pack& P, int pos, int32_t t, std::vector<uint16_t>& out, int pixels = LEDS, int n = STICKS) {
  out.assign(pixels * 3, 0xBEEF);
  return score2::render(P, pos, n, pixels, t, b.w, out.data());
}
static double level(const std::vector<uint16_t>& v) { double s = 0; for (uint16_t x : v) s += x; return s / (v.size() * 65535.0); }

static std::vector<const Song*> scored() {
  std::vector<const Song*> v;
  for (int i = 0; i < SONG_COUNT; i++) if (SONGS[i].pack) v.push_back(&SONGS[i]);
  return v;
}

// ---------- the playlist ----------

static void playlist() {
  // which songs are in the build is the owner's own list; this checks what every one of them needs
  CHECK(!scored().empty(), "the build has score2 songs (got %d songs)", SONG_COUNT);
  for (const Song* s : scored()) {
    CHECK(s->cueCount == 0, "%s is a score2 song", s->id);
    CHECK(s->beatCount > 100, "%s has its beats for the heroes (%d)", s->id, s->beatCount);
  }
  bool cueSong = false;
  for (int i = 0; i < SONG_COUNT; i++)
    if (!strcmp(SONGS[i].id, "test-fx")) cueSong = !SONGS[i].pack && SONGS[i].cueCount > 0;
  CHECK(cueSong, "test-fx is still a cue song");
}

// ---------- the pack reader ----------

static void reader() {
  Bench b;
  std::vector<uint16_t> out;
  for (const Song* s : scored()) {
    CHECK(score2::check(s->pack, s->packSize), "%s: the baked pack checks out", s->id);
    score2::Pack P = packOf(*s);
    CHECK(P.h(score2::H_DURATION) == s->durationMs, "%s: the pack and the song agree on the length", s->id);
    CHECK(P.handoverMs() >= 12000 && P.handoverMs() <= 30000, "%s: the colours take 12 to 30 s to leave the song before (%d)", s->id, (int)P.handoverMs());
    CHECK(!draw(b, P, 1, -1, out) && !draw(b, P, 1, (int32_t)s->durationMs, out), "%s: no song before 0 or after the end", s->id);
  }
  const Song& s = *scored()[0];
  const uint32_t size = s.packSize, words = size / 4;
  std::vector<uint32_t> good(words);
  memcpy(good.data(), s.pack, size);
  // refused outright
  CHECK(!score2::check(nullptr, size), "no pack");
  CHECK(!score2::check((const uint8_t*)good.data() + 1, size - 4), "a pack off the 4-byte boundary");
  CHECK(!score2::check((const uint8_t*)good.data(), size - 4), "a pack cut short");
  CHECK(!score2::check((const uint8_t*)good.data(), 64), "a pack of a header's worth of bytes");
  {
    std::vector<uint32_t> bad = good; bad[score2::H_MAGIC] ^= 1;
    CHECK(!score2::check((const uint8_t*)bad.data(), size), "another magic number");
  }
  // every header word pushed out of range, one at a time
  int refused = 0;
  for (int wd = 1; wd < score2::H_WORDS1; wd++) {
    std::vector<uint32_t> bad = good;
    bad[wd] = 0x7FFFFFF0u;
    if (!score2::check((const uint8_t*)bad.data(), size)) refused++;
    else CHECK(wd == score2::H_STICKS || wd == score2::H_HANDOVER_MS || wd == score2::H_KNEE, "header word %d out of range is refused", wd);
  }
  CHECK(refused >= score2::H_WORDS1 - 4, "header words out of range refused (%d of %d)", refused, score2::H_WORDS1 - 1);
  // a layer, a val, a modifier, a scene, a curve, a track pointing outside its table
  struct Poke { int offWord; uint32_t rec; uint32_t at; int bytes; uint32_t value; const char* what; };
  const Poke pokes[] = {
    {score2::H_OFF_LAYERS, 40, 0, 1, 99, "a layer of an unknown shape"},
    {score2::H_OFF_LAYERS, 40, 4, 2, 32000, "a layer whose level is not a val"},
    {score2::H_OFF_LAYERS, 40, 12, 2, 32000, "a layer whose modifier is not one"},
    {score2::H_OFF_VALS, 16, 8, 2, 32000, "a val whose keys are not a key list"},
    {score2::H_OFF_VALS, 16, 12, 1, 100, "a val whose curve is not one"},
    {score2::H_OFF_SCENES, 20, 14, 2, 60000, "a scene whose layers are not there"},
    {score2::H_OFF_CURVES, 16, 12, 2, 0, "a curve with no step"},
    {score2::H_OFF_CURVES, 16, 4, 4, 0x7FFFFFFFu, "a curve longer than the pack"},
    {score2::H_OFF_TRACKS, 12, 8, 4, 0x3FFFFFFFu, "a track longer than the pack"},
    {score2::H_OFF_KEYLISTS, 8, 4, 4, 0x3FFFFFFFu, "a key list longer than the pack"},
  };
  for (const Poke& k : pokes) {
    std::vector<uint32_t> bad = good;
    uint8_t* at = (uint8_t*)bad.data() + bad[k.offWord] + k.at;
    memcpy(at, &k.value, k.bytes);
    CHECK(!score2::check((const uint8_t*)bad.data(), size), "%s is refused", k.what);
  }
  {
    std::vector<uint32_t> bad = good;   // a drum hit's modifier on a track that is not there
    score2::Mod* mods = (score2::Mod*)((uint8_t*)bad.data() + bad[score2::H_OFF_MODS]);
    bool found = false;
    for (uint32_t i = 0; i < bad[score2::H_MODS] && !found; i++) if (mods[i].kind == score2::MOD_HIT) { mods[i].track = 32000; found = true; }
    CHECK(found && !score2::check((const uint8_t*)bad.data(), size), "a modifier on a track that is not there is refused");
  }
  {
    std::vector<uint32_t> bad = good;   // two bar lines at the same time: a division by nothing
    uint32_t* bars = (uint32_t*)((uint8_t*)bad.data() + bad[score2::H_OFF_BARS]);
    bars[1] = bars[0];
    CHECK(!score2::check((const uint8_t*)bad.data(), size), "bar lines that do not rise are refused");
  }
  {
    // what is searched by time must be in time order: a track, a key list
    std::vector<uint32_t> bad = good;
    const score2::Track* tr = (const score2::Track*)((uint8_t*)bad.data() + bad[score2::H_OFF_TRACKS]);
    bool found = false;
    for (uint32_t i = 0; i < bad[score2::H_TRACKS] && !found; i++) if (tr[i].count >= 2) {
      uint32_t* e = (uint32_t*)((uint8_t*)bad.data() + tr[i].off);
      const uint32_t x = e[0]; e[0] = e[tr[i].count - 1]; e[tr[i].count - 1] = x;
      found = (e[0] >> 8) != (e[tr[i].count - 1] >> 8);
    }
    CHECK(found && !score2::check((const uint8_t*)bad.data(), size), "a track out of time order is refused");
    bad = good;
    const score2::KeyList* kl = (const score2::KeyList*)((uint8_t*)bad.data() + bad[score2::H_OFF_KEYLISTS]);
    found = false;
    for (uint32_t i = 0; i < bad[score2::H_KEYLISTS] && !found; i++) if (kl[i].count >= 2) {
      score2::Key* k = (score2::Key*)((uint8_t*)bad.data() + bad[score2::H_OFF_KEYS]) + kl[i].first;
      if (k[0].t != k[kl[i].count - 1].t) { const int32_t x = k[0].t; k[0].t = k[kl[i].count - 1].t; k[kl[i].count - 1].t = x; found = true; }
    }
    CHECK(found && !score2::check((const uint8_t*)bad.data(), size), "a key list out of time order is refused");
  }
  // random damage: whatever still checks out must draw without leaving the pack. The copy is
  // exactly as long as the pack, so the address sanitizer sees a read past it.
  int stillGood = 0, tried = 0;
  for (const Song* song : scored()) {
    const uint32_t n = song->packSize / 4;
    for (int round = 0; round < 400; round++) {
      uint32_t* bad = (uint32_t*)malloc(song->packSize);
      memcpy(bad, song->pack, song->packSize);
      const int hits = 1 + rnd() % 3;
      for (int h = 0; h < hits; h++) {
        // mostly in the header and the tables at the front (scenes, layers, vals, modifiers, key
        // lists), where the numbers that point are; the rest anywhere
        const uint32_t front = ((const uint32_t*)song->pack)[score2::H_OFF_KEYS] / 4;
        const uint32_t where = (rnd() % 4) ? rnd() % front : rnd() % n;
        const uint32_t kind = rnd() % 4;
        bad[where] = kind == 0 ? rnd() : kind == 1 ? bad[where] ^ (1u << (rnd() % 32)) : kind == 2 ? 0xFFFFFFFFu : bad[where] + (rnd() % 64);
      }
      tried++;
      if (score2::check((const uint8_t*)bad, song->packSize)) {
        stillGood++;
        score2::Pack P;
        P.p = (const uint8_t*)bad;
        b.w.forget();   // other bytes at an address it may have seen: the palette it kept is not this one's
        for (int k = 0; k < 6; k++) draw(b, P, 1 + (int)(rnd() % 4), (int32_t)(rnd() % song->durationMs), out);
      }
      free(bad);
    }
  }
  CHECK(tried == 400 * (int)scored().size(), "damaged packs tried");
  printf("score2: %d damaged packs, %d refused, %d still drawable and drawn\n", tried, tried - stillGood, stillGood);
}

// ---------- one picture, whatever came before ----------

static void pure() {
  Bench fresh, used;
  std::vector<uint16_t> a, b2, c;
  const std::vector<const Song*> songs = scored();
  for (size_t si = 0; si < songs.size(); si++) {
    const Song& s = *songs[si];
    const Song& before = *songs[(si + songs.size() - 1) % songs.size()];
    const score2::Pack P = packOf(s, &before);
    double light[STICKS] = {0, 0, 0, 0};
    long differ = 0, frames = 0;
    for (int k = 0; k < 160; k++) {
      // times all over the song, a third of them in the opening where the colours still move
      const int32_t t = (k % 3 == 0) ? (int32_t)(rnd() % 30000) : (int32_t)(rnd() % s.durationMs);
      const int pos = 1 + k % STICKS;
      // a stick that has been playing: the frames before this one, then this one
      for (int back = 3; back >= 1; back--) draw(used, P, pos, t - back * 20, a);
      draw(used, P, pos, t, a);
      // a stick that has just joined, or the phone has just jumped here
      fresh.rubbish();
      draw(fresh, P, pos, t, b2);
      CHECK(a == b2, "%s stick %d at %d ms: the same picture after a seek or a late start", s.id, pos, (int)t);
      // and after having drawn somewhere else in the song, another stick's part, another song
      draw(used, P, 1 + (int)(rnd() % STICKS), (int32_t)(rnd() % s.durationMs), c);
      draw(used, packOf(before), pos, (int32_t)(rnd() % before.durationMs), c);
      draw(used, P, pos, t, c);
      CHECK(a == c, "%s stick %d at %d ms: the same picture after other pictures", s.id, pos, (int)t);
      light[pos - 1] += level(a);
      // the four places in the line: the sticks are not four copies of one picture
      std::vector<uint16_t> other;
      draw(fresh, P, pos % STICKS + 1, t, other);
      frames++;
      if (other != a) differ++;
    }
    for (int p = 0; p < STICKS; p++) CHECK(light[p] > 0.5, "%s: stick %d has light (%f)", s.id, p + 1, light[p]);
    CHECK(differ * 5 > frames, "%s: neighbouring sticks differ in more than a fifth of the frames (%ld of %ld)", s.id, differ, frames);
    // a place outside the line is the nearest end; a line of one is drawn too
    draw(fresh, P, 0, 60000, a); draw(fresh, P, 1, 60000, b2);
    CHECK(a == b2, "%s: place 0 is the first stick", s.id);
    draw(fresh, P, 9, 60000, a); draw(fresh, P, STICKS, 60000, b2);
    CHECK(a == b2, "%s: place 9 of 4 is the last stick", s.id);
    CHECK(draw(fresh, P, 1, 60000, a, LEDS, 1), "%s: a lone stick", s.id);
    CHECK(draw(fresh, P, 2, 60000, a, 60, 3), "%s: three short sticks", s.id);
  }
}

// ---------- the song before ----------

static void handover() {
  Bench b;
  std::vector<uint16_t> with, without, a;
  const std::vector<const Song*> songs = scored();
  for (size_t si = 0; si < songs.size(); si++) {
    const Song& s = *songs[si];
    const Song& before = *songs[(si + 3) % songs.size()];
    const score2::Pack own = packOf(s), P = packOf(s, &before), F = packOf(before);
    const int32_t until = P.handoverMs();
    CHECK(score2::mixFromAt(own, 0) == 0, "%s: no song before, nothing to leave", s.id);
    CHECK(score2::mixFromAt(P, 0) == score2::ONE && score2::mixFromAt(P, until) == 0, "%s: all of the song before at 0, none from %d ms", s.id, (int)until);
    int32_t last = score2::ONE;
    bool falls = true;
    for (int32_t t = 0; t <= until; t += 250) { const int32_t m = score2::mixFromAt(P, t); if (m > last) falls = false; last = m; }
    CHECK(falls, "%s: the song before only ever fades", s.id);
    // after the hand-over: exactly the song's own picture
    for (int k = 0; k < 12; k++) {
      const int32_t t = until + (int32_t)(rnd() % (s.durationMs - until));
      const int pos = 1 + k % STICKS;
      draw(b, P, pos, t, with); draw(b, own, pos, t, without);
      CHECK(with == without, "%s at %d ms: its own colours after the hand-over", s.id, (int)t);
    }
    // the palette at the start is the song before's, entry for entry
    uint16_t c[3];
    bool same = true;
    for (int i = 0; i < 256; i += 5) {
      score2::paletteAt(P, score2::mixFromAt(P, 0), i, c);
      const uint16_t* f = F.palette() + i * 3;
      if (c[0] != f[0] || c[1] != f[1] || c[2] != f[2]) same = false;
    }
    CHECK(same, "%s: at 0 the palette is the one of %s", s.id, before.id);
    // the heroes' two colours follow: the song before's at 0, the song's own after
    uint8_t a0[3], b0[3], a1[3], b1[3], fa[3], fb[3], oa[3], ob[3];
    score2::twoColors(P, 0, a0, b0); score2::twoColors(F, 3600000, fa, fb);
    score2::twoColors(P, until, a1, b1); score2::twoColors(own, 0, oa, ob);
    CHECK(!memcmp(a0, fa, 3) && !memcmp(b0, fb, 3), "%s: the heroes start in the colours of %s", s.id, before.id);
    CHECK(!memcmp(a1, oa, 3) && !memcmp(b1, ob, 3), "%s: and take the song's own after the hand-over", s.id);
    CHECK((oa[0] == 255 || oa[1] == 255 || oa[2] == 255) && (ob[0] == 255 || ob[1] == 255 || ob[2] == 255), "%s: both colours as bright as they go", s.id);
  }
  // somewhere in the first seconds a song that came from another is drawn in other colours
  int coloured = 0;
  for (size_t si = 0; si < songs.size(); si++) {
    const Song& s = *songs[si];
    const Song& before = *songs[(si + 3) % songs.size()];
    bool any = false;
    for (int32_t t = 500; t < 9000 && !any; t += 500)
      for (int pos = 1; pos <= STICKS && !any; pos++) { draw(b, packOf(s, &before), pos, t, with); draw(b, packOf(s), pos, t, without); any = with != without; }
    if (any) coloured++;
  }
  CHECK(coloured >= (int)songs.size() - 1, "the song before shows in the opening of the songs (%d of %d)", coloured, (int)songs.size());

  // the second after the phone changed the song
  CHECK(score2::switchMix(0) == 0 && score2::switchMix(1000) == score2::ONE && score2::switchMix(5000000) == score2::ONE, "the change runs from 0 to 1 over a second");
  CHECK(abs(score2::switchMix(500) - 32768) < 4, "half way at half a second");
  int32_t m0 = -1; bool rises = true;
  for (uint32_t ms = 0; ms <= 1000; ms += 10) { const int32_t m = score2::switchMix(ms); if (m < m0) rises = false; m0 = m; }
  CHECK(rises, "the change only goes forward");
  const Song& s1 = *songs[0]; const Song& s2 = *songs[1];
  std::vector<uint16_t> oldPic, newPic, mixed;
  draw(b, packOf(s1), 2, 61000, oldPic); draw(b, packOf(s2, &s1), 2, 3000, newPic);
  mixed = newPic; score2::crossfade(mixed.data(), oldPic.data(), LEDS * 3, 0);
  CHECK(mixed == oldPic, "at the change: the old song's picture");
  mixed = newPic; score2::crossfade(mixed.data(), oldPic.data(), LEDS * 3, score2::ONE);
  CHECK(mixed == newPic, "a second later: the new song's");
  mixed = newPic; score2::crossfade(mixed.data(), oldPic.data(), LEDS * 3, 32768);
  bool between = true;
  for (int i = 0; i < LEDS * 3; i++) { const int lo = oldPic[i] < newPic[i] ? oldPic[i] : newPic[i], hi = oldPic[i] > newPic[i] ? oldPic[i] : newPic[i]; if (mixed[i] < lo || mixed[i] > hi) between = false; }
  CHECK(between, "in between: between the two");

  // the show state: which song came before
  State st;
  st = start(st, 3, 1000, 5, 9000);
  CHECK(st.from == -1, "the first song has no song before");
  State next = start(st, 7, 61000, 0, 70000);
  CHECK(next.from == 3 && next.fromAnchor == 1000 && next.switched == 70000, "a song started over another remembers it, its anchor and the clock");
  State again = start(next, 7, 61004, 0, 72000);
  CHECK(again.from == 3 && again.fromAnchor == 1000 && again.switched == 70000, "a re-sync keeps the song before");
  State seek = start(again, 7, 20000, 0, 75000);
  CHECK(seek.from == 3 && seek.switched == 70000 && seek.anchor == 20000, "a seek keeps it too");
  State paused = stop(seek, 0);
  State resumed = start(paused, 7, 30000, 0, 90000);
  CHECK(resumed.from == 3 && resumed.switched == 70000, "a pause and a resume of the same song keep it");
  State other = start(paused, 9, 30000, 0, 91000);
  CHECK(other.from == -1, "a song started from silence has no song before");
  State third = start(resumed, 9, 95000, 0, 96000);
  CHECK(third.from == 7 && third.fromAnchor == 30000 && third.switched == 96000, "the next change remembers the song it left");
  // from stick to stick
  State booted;
  CHECK(adopt(booted, third) && booted.from == 7 && booted.fromAnchor == 30000 && booted.switched == 96000, "a stick that restarted takes the song before with the state");
  State plain = third; plain.epoch++; plain.from = -1; plain.fromAnchor = 0; plain.switched = 0;
  State holder = third;
  adopt(holder, plain);
  CHECK(holder.epoch == plain.epoch && holder.from == 7 && holder.switched == 96000, "a sender that does not say keeps what is known");
  State moved = start(third, 2, 99000, 0, 99500);
  holder = third;
  CHECK(adopt(holder, moved) && holder.song == 2 && holder.from == 9, "a change heard from another stick brings its song before");
}

// ---------- the heroes over a score2 song ----------

static void frameValues(const std::vector<uint16_t>& lin, std::vector<float>& out) {
  out.resize(lin.size());
  for (size_t i = 0; i < lin.size(); i++) out[i] = sqrtf(lin[i] / 65535.0f);
}

static void heroes() {
  Bench b;
  std::vector<uint16_t> lin;
  std::vector<float> plain, with[STICKS], again;
  const std::vector<const Song*> songs = scored();
  for (size_t si = 0; si < songs.size(); si++) {
    const Song& s = *songs[si];
    const score2::Pack P = packOf(s);
    // the beats the heroes go by: 1024 a beat, rising, from the song's own grid
    BeatCursor bc;
    const int32_t mid = (int32_t)(s.durationMs / 2);
    const int32_t q0 = beatQ(s, bc, mid), q1 = beatQ(s, bc, mid + 4000);
    CHECK(q1 > q0 + 4 * 1024 && q1 < q0 + 16 * 1024, "%s: 4 s of the song are 4 to 16 beats (%d)", s.id, (int)((q1 - q0) / 1024));
    uint8_t A[3], B[3];
    score2::twoColors(P, mid, A, B);
    for (int kind = 0; kind < HERO_COUNT; kind++) {
      const uint32_t clock = 500000u + (uint32_t)kind * 7777u;
      const uint32_t at = clock + (uint32_t)heroLead(kind);
      bool drew = false, changed = false, agree = true;
      // through the hero's life: every 50 ms for 1.5 s, held ones repeated as a phone repeats them
      for (int step = 0; step < 30; step++) {
        const uint32_t now = at + (uint32_t)step * 50u;
        const int32_t t = mid + (int32_t)(now - clock);
        BeatCursor hb;
        const int32_t beat = beatQ(s, hb, t);
        for (int pos = 1; pos <= STICKS; pos++) {
          HeroState h;
          heroHit(h, kind, true, at);
          if (HEROES[kind].hold) for (uint32_t r = at + 250; r <= now; r += 250) heroHit(h, kind, true, r);
          draw(b, P, pos, t, lin);
          frameValues(lin, plain);
          with[pos - 1] = plain;
          float keep = 1;
          const bool on = heroPaint(h, now, pos, STICKS, LEDS, A, B, with[pos - 1].data(), &keep, beat);
          if (on) drew = true;
          if (with[pos - 1] != plain) changed = true;
          CHECK(keep >= 0 && keep <= 1, "%s %s: what is left of the song under it is 0 to 1 (%f)", s.id, HEROES[kind].id, keep);
          bool finite = true;
          for (float v : with[pos - 1]) if (!(v >= 0) || v > 8) finite = false;
          CHECK(finite, "%s %s: frame values stay numbers", s.id, HEROES[kind].id);
          // another stick working the same place out gets the same frame
          HeroState h2;
          heroHit(h2, kind, true, at);
          if (HEROES[kind].hold) for (uint32_t r = at + 250; r <= now; r += 250) heroHit(h2, kind, true, r);
          again = plain;
          heroPaint(h2, now, pos, STICKS, LEDS, A, B, again.data(), nullptr, beat);
          if (again != with[pos - 1]) agree = false;
        }
      }
      CHECK(drew && changed, "%s: %s draws over the song", s.id, HEROES[kind].id);
      CHECK(agree, "%s: %s is the same on every stick that works it out", s.id, HEROES[kind].id);
    }
  }
}

// ---------- the floor, and a slow picture ----------

static void options() {
  Bench b;
  std::vector<uint16_t> a, f;
  const std::vector<const Song*> songs = scored();
  int darkFound = 0;
  for (const Song* sp : songs) {
    const Song& s = *sp;
    const score2::Pack P = packOf(s);
    CHECK(b.w.floor == S2_FLOOR, "the floor is the build's (%d)", S2_FLOOR);
    for (int k = 0; k < 60; k++) {
      const int32_t t = (int32_t)(rnd() % s.durationMs);
      const int pos = 1 + k % STICKS;
      b.w.floor = 0; draw(b, P, pos, t, a);
      b.w.floor = 8; draw(b, P, pos, t, f);
      b.w.floor = 0;
      uint16_t lowest[3] = {65535, 65535, 65535};
      bool never = true, top = false;
      for (int j = 0; j < LEDS; j++) for (int c = 0; c < 3; c++) {
        if (f[j * 3 + c] < a[j * 3 + c]) never = false;
        if (f[j * 3 + c] < lowest[c]) lowest[c] = f[j * 3 + c];
      }
      const int m = lowest[0] > lowest[1] ? (lowest[0] > lowest[2] ? lowest[0] : lowest[2]) : (lowest[1] > lowest[2] ? lowest[1] : lowest[2]);
      top = m >= 520 && m <= 530;     // 8 thousandths of 65535 in the floor colour's strongest channel
      CHECK(never, "%s at %d: the floor never takes light away", s.id, (int)t);
      if (level(a) < 0.0005) { darkFound++; CHECK(top && level(f) > 0.001, "%s at %d: a dark frame glows at the floor (%d)", s.id, (int)t, m); }
      else CHECK(m >= 520, "%s at %d: no pixel under the floor (%d)", s.id, (int)t, m);
    }
    b.w.floor = 8;
    draw(b, P, 1, -500, f);
    CHECK(level(f) == 0, "%s: no floor before the song", s.id);
    b.w.floor = 0;
  }
  CHECK(darkFound > 5, "dark frames were among those tried (%d)", darkFound);

  // slow pictures (the player gives the mean of a second each time): the haze goes first, then
  // every second pixel
  score2::Load L;
  CHECK(score2::skipFor(0) == 0 && score2::skipFor(1) == score2::SKIP_HAZE && score2::skipFor(2) == (score2::SKIP_HAZE | score2::SKIP_HALF), "what each level leaves out");
  score2::loadStep(L, 3000, 1000);
  CHECK(L.level == 0, "a picture inside the budget changes nothing");
  score2::loadStep(L, S2_BUDGET_US + 1, 1020);
  CHECK(L.level == 1, "one over the budget: level 1 at once");
  score2::loadStep(L, S2_BUDGET_US + 1, 1040);
  score2::loadStep(L, S2_BUDGET_US + 1, 1060);
  CHECK(L.level == 2, "still over: level 2, and no further");
  score2::loadStep(L, 1000, 3000);
  CHECK(L.level == 2, "not back before 5 s");
  score2::loadStep(L, S2_BUDGET_US * 3 / 4, 6100);
  CHECK(L.level == 2, "not back while a picture takes over half the budget");
  score2::loadStep(L, 1000, 6200);
  CHECK(L.level == 1, "back a step after 5 s of quick pictures");
  score2::loadStep(L, 1000, 6300);
  CHECK(L.level == 1, "and the next step 5 s later");
  score2::loadStep(L, 1000, 11300);
  CHECK(L.level == 0, "back to everything");

  int hazy = 0;
  for (const Song* sp : songs) {
    const Song& s = *sp;
    const score2::Pack P = packOf(s);
    double full = 0, half = 0, clear = 0;
    bool differs = false, pairs = true;
    for (int k = 0; k < 40; k++) {
      const int32_t t = (int32_t)(rnd() % s.durationMs);
      const int pos = 1 + k % STICKS;
      b.w.skip = 0; draw(b, P, pos, t, a);
      b.w.skip = score2::SKIP_HAZE; draw(b, P, pos, t, f);
      if (f != a) differs = true;
      clear += level(f);
      b.w.skip = score2::SKIP_HALF; draw(b, P, pos, t, f);
      for (int j = 0; j + 1 < LEDS; j += 2) if (memcmp(&f[j * 3], &f[(j + 1) * 3], 6)) pairs = false;
      full += level(a); half += level(f);
      b.w.skip = 0;
    }
    if (differs) hazy++;
    CHECK(clear <= full * 1.001 && clear > full * 0.6, "%s: without the haze the picture is a little darker, not another one (%f against %f)", s.id, clear, full);
    CHECK(pairs, "%s: at half the pixels each is shown on two LEDs", s.id);
    CHECK(fabs(half - full) < 0.12 * full + 0.01, "%s: and the picture is as bright (%f against %f)", s.id, half, full);
  }
  CHECK(hazy >= 8, "songs with a haze lose it at level 1 (%d)", hazy);
}

// ---------- the plain version ----------

// score2_ref.h is src/score2.h as it was in 0.9.14-bike-9, before the pixel loops were made quick.
// The quick one must draw the same: every value, for every song, the song before in its colours,
// each place in the line, in playing order (where it remembers its place in the pack) and at
// times out of order (where what it remembers is wrong), with the haze left out, at half the
// pixels, with a floor, on sticks of other lengths.
static void plain() {
  Bench b(400);
  std::vector<int32_t> acc(400 * 3);
  std::vector<uint16_t> field(400), a, r;
  score2ref::Work w;
  w.acc = acc.data(); w.field = field.data();
  const std::vector<const Song*> songs = scored();
  long pictures = 0, differ = 0;
  auto both = [&](const Song& s, const Song* before, int pos, int32_t t, int pixels, int n) {
    score2::Pack P = packOf(s, before);
    score2ref::Pack Q;
    Q.p = s.pack; Q.cameFrom = P.cameFrom;
    a.assign(pixels * 3, 0xBEEF); r.assign(pixels * 3, 0xF00D);
    w.skip = b.w.skip; w.floor = b.w.floor;
    const bool in = score2::render(P, pos, n, pixels, t, b.w, a.data());
    const bool was = score2ref::render(Q, pos, n, pixels, t, w, r.data());
    pictures++;
    if (in != was || a != r) { differ++; CHECK(false, "%s stick %d of %d at %d ms, %d pixels, skip %u, floor %d: not the picture of the plain version", s.id, pos, n, (int)t, pixels, (unsigned)b.w.skip, (int)b.w.floor); }
  };
  for (size_t i = 0; i < songs.size(); i++) {
    const Song& s = *songs[i];
    const Song* before = songs[(i + songs.size() - 1) % songs.size()];
    // in playing order, a frame every 20 ms, from before the song to past its end: every fifth
    // second of it, each place in the line in turn
    for (int32_t from = -1000; from < (int32_t)s.durationMs + 1000; from += 5000)
      for (int32_t t = from; t < from + 1000; t += 20) both(s, before, 1 + (t / 20) % STICKS, t, LEDS, STICKS);
    // out of order, as after a seek, with what it remembers scribbled over now and then
    for (int k = 0; k < 500; k++) {
      if (k % 7 == 0) b.rubbish();
      const int32_t t = (int32_t)(rnd() % (s.durationMs + 2000)) - 1000;
      const int n = k % 5 == 4 ? 1 + (int)(rnd() % 8) : STICKS;
      both(s, k % 3 ? before : nullptr, 1 + (int)(rnd() % n), t, k % 4 == 3 ? 8 + (int)(rnd() % 393) : LEDS, n);
    }
    // what a build or a slow stick changes
    for (int k = 0; k < 120; k++) {
      b.w.skip = (uint32_t)(k % 4);
      b.w.floor = k % 3 == 2 ? 8 : 0;
      both(s, before, 1 + k % STICKS, (int32_t)(rnd() % s.durationMs), k % 2 ? LEDS : 400, STICKS);
    }
    b.w.skip = 0; b.w.floor = S2_FLOOR;
  }
  // two songs in turn on one Work, as the second after a change of song has them
  for (int k = 0; k < 400; k++) {
    const Song& s = *songs[(k & 1) ? 3 : 9];
    both(s, songs[5], 1 + k % STICKS, 60000 + (k / 2) * 20, LEDS, STICKS);
  }
  CHECK(differ == 0, "%ld of %ld pictures differ from the plain version", differ, pictures);
  CHECK(pictures > 15000, "pictures compared (%ld)", pictures);
  printf("score2: %ld pictures against the plain version, %ld differ\n", pictures, differ);
}

int main() {
  playlist();
  reader();
  pure();
  plain();
  handover();
  heroes();
  options();
  printf("score2: %ld checks, %d failed\n", checks, failures);
  return failures ? 1 : 0;
}
