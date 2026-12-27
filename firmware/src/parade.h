// Parade shows: a song's timed cue list, baked into the firmware (one set of the songs in
// firmware/parade, turned into src/parade_data.h by tools/parade_bake.py), that every stick plays
// by itself on the shared clock once a phone has started the song. The phone may lock: nothing
// more is needed from it.
//
// A song is one of two kinds. A cue song is the list of cues this file plays (the set "cue", which
// the bike build ships). A score2 song (Song::pack; the set "composer") is a whole show drawn from
// the song's own music by src/score2.h; of this file it uses the show state, the beats and the
// heroes.
//
// This file has no hardware in it: the song tables, "what does this stick show at show time t",
// the beats, and the rules for taking a show state heard from another stick. test/parade runs it
// on a computer; src/parade.cpp is the glue to the strip, the mesh and the app.
#pragma once
#include <stdint.h>
#include <string.h>

// The pixel loop of the heroes runs up to five times a frame over the whole stick. On the stick it
// is compiled for speed into internal RAM, with the pixel's sum part of the loop (PARADE_HOT,
// PARADE_INL; the build is for size and from flash otherwise, see STICKS_HOT in src/compose.h).
// On a computer both are plain inline functions.
#if defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_ESP32)
#include <esp_attr.h>
#define PARADE_HOT static __attribute__((noinline, unused, optimize("O2"))) IRAM_ATTR
#define PARADE_INL static inline __attribute__((always_inline))
#else
#define PARADE_HOT inline
#define PARADE_INL inline
#endif

namespace parade {

enum Type : uint8_t { LOOK = 0, CUE = 1, OFF = 2, FX = 3 };
enum Set : uint8_t { SET_EFFECT = 1, SET_COLOR = 2, SET_BRIGHTNESS = 4, SET_SPEED = 8 };
enum Group : uint8_t { ALL = 0, ODD, EVEN, LEFT, RIGHT };

// The show effects (FX cues): the sticks of the line drawn as one picture, each stick working out
// its own part from the song's time, the beats and its place in the line. See "show effects" below.
enum Prog : uint8_t { WASH = 0, TWINKLE, PULSE, CHASE, SWEEP, RISE, PING, STACK, CHECKER, BUILD, FIREWORK,
                      HELIX, RAIN, TOWERS, SNAKE, SHATTER, LADDER, TIDE, ZIPPER, ECHO, SUNRISE, PROG_COUNT };
enum FxFlag : uint8_t {
  FX_REVERSE = 1,   // the line mirrored: what started at the first stick starts at the last
  FX_BOUNCE = 2,    // there and back instead of round and round
  FX_HIT = 4,       // a flash of the whole line at the cue, gone within a beat and a half
  FX_SPARKLE = 8,   // twinkles laid over the effect
  FX_BLOCKS = 16,   // hard-edged blocks that move in steps (rise, sweep)
  FX_DOWN = 32,     // the stick drawn top to bottom
  FX_BASE = 64,     // colour B held low under the effect, where it would leave the stick dark
};

// One cue, 16 bytes, in flash.
struct Cue {
  uint32_t at;          // ms of song time
  uint8_t type;         // Type
  uint8_t set;          // LOOK: which fields it changes (Set). FX: FxFlag bits
  uint8_t effect;       // LOOK: index in fx::EFFECTS. CUE: cue kind (fx::CUE_IDS). FX: Prog
  uint8_t group;        // Group in the low 3 bits. FX: its `count` in the high 4
  uint8_t brightness;   // 0..255 = 0..1
  uint8_t speed;        // LOOK: speed * 100 (0..250). FX: the period in quarter beats
  char color[8];        // LOOK: "auto", "white", a palette id or "#rrggbb".
                        // FX: bytes 0..2 colour A (r, g, b), 3..5 colour B, 6 width (0..255)
};

struct Song {
  const char* id;            // at most 11 characters
  const char* title;
  uint32_t durationMs;
  const Cue* cues;           // sorted by `at`
  uint16_t cueCount;
  uint32_t firstBeat;        // ms of the first beat
  const uint16_t* beatGaps;  // ms from each beat to the next: beatCount - 1 of them
  uint16_t beatCount;
  const uint8_t* pack;       // a score2 song: its pack (src/score2.h), on a 4-byte boundary. Else null
  uint32_t packSize;
};

// ---------- the line-up ----------

// Is stick `pos` (1..n, left to right) one of the group's? Left is the first half, right the
// second; with an odd count the middle stick is in both, and a lone stick is in every group.
inline bool inGroup(uint8_t group, int pos, int n) {
  if (n < 1) n = 1;
  if (pos < 1) pos = 1;
  if (pos > n) pos = n;
  switch (group & 7) {
    case ODD: return pos % 2 == 1;
    case EVEN: return pos % 2 == 0 || n == 1;
    case LEFT: return pos * 2 <= n + 1;
    case RIGHT: return pos * 2 >= n + 1;
    default: return true;
  }
}

// ---------- time ----------

// The show state every stick holds and passes on. `anchor` is the shared clock at song time 0, so
// song time is clock - anchor, across the clock's wrap at 2^32 ms. A stop is a state too: a newer
// epoch that does not play, so a stick that missed the stop does not bring the song back.
//
// `from` is the song that was playing when this one was started, with its anchor and the shared
// clock at the change: a score2 song starts in that song's colours, and for a second after the
// change the two pictures are mixed. It is kept through re-syncs, seeks and a pause of the same
// song, and passed on with the state, so a stick that restarts mid-song agrees with the others.
struct State {
  uint32_t epoch = 0;   // 0: nothing heard since start-up
  int16_t song = -1;
  uint32_t anchor = 0;
  bool playing = false;
  int16_t from = -1;         // -1: none known
  uint32_t fromAnchor = 0;
  uint32_t switched = 0;     // the shared clock when `song` took over from `from`
};

inline int32_t songTime(const State& s, uint32_t clock) { return (int32_t)(clock - s.anchor); }

// Where the phone's audio is at `posMs` now and the speaker sounds `leadMs` later.
inline uint32_t anchorFor(uint32_t clock, int32_t posMs, int32_t leadMs) { return clock - (uint32_t)posMs + (uint32_t)leadMs; }

// A re-sync that moves the anchor by less than this keeps the old one: no visible jump.
const int32_t KEEP_ANCHOR_MS = 15;

// A phone started or re-synced `song` with the given anchor. Returns the new state: a newer epoch
// (at least `minEpoch`, so a stick that has just restarted still outranks what the others hold),
// and the old anchor when the same song is playing and the difference is small. `clock` is the
// shared clock now: when another song was playing, that song becomes `from`.
inline State start(const State& cur, int16_t song, uint32_t anchor, uint32_t minEpoch, uint32_t clock = 0) {
  State s;
  s.epoch = cur.epoch + 1 > minEpoch ? cur.epoch + 1 : minEpoch;
  s.song = song;
  s.playing = true;
  int32_t d = (int32_t)(anchor - cur.anchor);
  bool same = cur.playing && cur.song == song && d > -KEEP_ANCHOR_MS && d < KEEP_ANCHOR_MS;
  s.anchor = same ? cur.anchor : anchor;
  if (cur.song == song) { s.from = cur.from; s.fromAnchor = cur.fromAnchor; s.switched = cur.switched; }   // a re-sync, a seek, a resume
  else if (cur.playing && cur.song >= 0) { s.from = cur.song; s.fromAnchor = cur.anchor; s.switched = clock; }
  return s;
}

inline State stop(const State& cur, uint32_t minEpoch) {
  State s = cur;
  s.epoch = cur.epoch + 1 > minEpoch ? cur.epoch + 1 : minEpoch;
  s.playing = false;
  return s;
}

// A state another stick sent: taken when it is newer, or when it plays and this stick has heard
// nothing since it started. Returns true when `cur` changed.
inline bool adopt(State& cur, const State& in) {
  bool take = in.epoch > cur.epoch || (cur.epoch == 0 && !cur.playing && in.playing);
  if (!take) return false;
  bool changed = in.epoch != cur.epoch || in.song != cur.song || in.anchor != cur.anchor || in.playing != cur.playing;
  State next = in;
  // a sender that does not say where the song came from does not take away what is known here
  if (in.from < 0 && in.song == cur.song) { next.from = cur.from; next.fromAnchor = cur.fromAnchor; next.switched = cur.switched; }
  cur = next;
  return changed;
}

// ---------- what one stick shows ----------

struct Look {
  bool started = false;   // false before the first look for this stick: the stick shows its scene
  bool off = false;       // an OFF cue: dark until the next look
  uint8_t effect = 0;
  char color[8] = "auto";
  float brightness = 0.85f;
  float speed = 1.0f;
  float phase = 0;        // effect time in seconds at the asked time: the same on every stick
  bool fx = false;        // a show effect (FX cue) is what this stick shows
  const Cue* cue = nullptr;   // fx: the cue
  int32_t at = 0;         // fx: when it started, and when this stick's next look, effect or off comes
  int32_t end = 0;
};

// The look at song time `t` for stick `pos` of `n`. `base` gives the fields a look leaves out
// before any look has set them (the stick's scene). Walks the cues from the start: a pure
// function of (song, pos, n, t), so it is the same on every stick and after any seek.
inline Look resolve(const Song& s, int pos, int n, int32_t t, const Look& base) {
  Look L = base;
  L.started = false; L.off = false; L.phase = 0; L.fx = false; L.cue = nullptr;
  int32_t last = 0;
  uint16_t i = 0;
  for (; i < s.cueCount; i++) {
    const Cue& c = s.cues[i];
    if ((int32_t)c.at > t) break;
    if (c.type == CUE || !inGroup(c.group, pos, n)) continue;
    L.phase += (int32_t)(c.at - last) / 1000.0f * L.speed;
    last = (int32_t)c.at;
    L.started = true;
    L.fx = false;
    if (c.type == OFF) { L.off = true; continue; }
    L.off = false;
    if (c.type == FX) { L.fx = true; L.cue = &c; L.at = (int32_t)c.at; L.brightness = c.brightness / 255.0f; continue; }
    if (c.set & SET_EFFECT) L.effect = c.effect;
    if (c.set & SET_COLOR) { memcpy(L.color, c.color, sizeof(L.color)); L.color[7] = 0; }
    if (c.set & SET_BRIGHTNESS) L.brightness = c.brightness / 255.0f;
    if (c.set & SET_SPEED) L.speed = c.speed / 100.0f;
  }
  if (t > last) L.phase += (t - last) / 1000.0f * L.speed;
  L.end = (int32_t)s.durationMs;
  for (; i < s.cueCount; i++) {
    const Cue& c = s.cues[i];
    if (c.type != CUE && inGroup(c.group, pos, n)) { L.end = (int32_t)c.at; break; }
  }
  return L;
}

// One-shot cues. A cursor walks forward through the cue list; after a jump back (or forward by
// more than `skipMs`) it is set again, and cues it passes over are not played.
struct CueCursor {
  uint16_t next = 0;
  int32_t lastT = INT32_MIN;
};

// The next CUE cue for stick `pos` of `n` whose time has come by `t`, or -1. `*at` gets its time.
// Call until it returns -1.
inline int nextCue(const Song& s, CueCursor& k, int pos, int n, int32_t t, int32_t* at, int32_t skipMs = 300) {
  if (k.lastT == INT32_MIN || t < k.lastT || t - k.lastT > skipMs) {
    // first call, or a jump: start from the first cue still to come
    k.next = 0;
    while (k.next < s.cueCount && (int32_t)s.cues[k.next].at < t) k.next++;
  }
  k.lastT = t;
  while (k.next < s.cueCount && (int32_t)s.cues[k.next].at <= t) {
    const Cue& c = s.cues[k.next++];
    if (c.type == CUE && inGroup(c.group, pos, n)) { if (at) *at = (int32_t)c.at; return c.effect; }
  }
  return -1;
}

// ---------- beats ----------

// The last four beats before `t`, as the effects read them (fx::Ctx bn, ba): `count` beats have
// passed, ages in seconds newest first (99 when there is none). A cursor keeps the walk short.
struct BeatCursor {
  uint16_t passed = 0;   // beats at or before `at`
  int32_t at = 0;        // time of beat `passed - 1` (valid when passed > 0)
  int32_t recent[4] = {0, 0, 0, 0};  // times of the last four passed beats, newest first
};

inline int beatsAt(const Song& s, BeatCursor& k, int32_t t, float ages[4]) {
  if (s.beatCount == 0 || t < (int32_t)s.firstBeat) {
    k = BeatCursor();
    for (int i = 0; i < 4; i++) ages[i] = 99.0f;
    return 0;
  }
  if (k.passed == 0 || t < k.at) {   // start, or a jump back: from the first beat
    k = BeatCursor();
    k.passed = 1; k.at = (int32_t)s.firstBeat; k.recent[0] = k.at;
  }
  while (k.passed < s.beatCount) {
    int32_t nextAt = k.at + s.beatGaps[k.passed - 1];
    if (nextAt > t) break;
    k.at = nextAt; k.passed++;
    for (int i = 3; i > 0; i--) k.recent[i] = k.recent[i - 1];
    k.recent[0] = nextAt;
  }
  for (int i = 0; i < 4; i++) ages[i] = i < k.passed ? (t - k.recent[i]) / 1000.0f : 99.0f;
  return k.passed;
}


// ---------- show effects ----------
//
// An FX cue starts one of the programs below on the sticks it targets. Each stick draws its own
// part of one picture that spans the line: nothing is sent between sticks, the picture comes from
// (song time, the beats, this stick's place, the pixel's height). showPrep() works a frame out
// once (ShowFrame); showPixel() then costs a few integer operations a pixel: no division, no
// floating point but the last multiply.
//
// The cue's fields: `speed` is the period in quarter beats, `brightness` the level, colour A and B
// and `width` are in `color`, `count` in the high bits of `group`, FxFlag bits in `set`.
//
//   wash      A and B drifting up the sticks and across the line, breathing. width: how much of
//             the A-to-B-to-A cycle one stick shows (0: one colour a stick).
//   twinkle   colour A held low, single pixels twinkling. width: how many.
//   pulse     a kick from the floor every period; the tallest column moves one stick on each time,
//             and the columns grow over the cue. width: height.
//   chase     a comet up stick 1, then 2, 3, 4 (one period for the whole line); bounce: and back
//             down. width: tail. count 2: two comets.
//   sweep     a bar of light crossing the line; bounce: there and back. width: how wide. count:
//             lean in half sticks (the bar slants, so it also climbs). blocks: one stick a period,
//             in steps.
//   rise      bands climbing every stick, each stick a step behind its neighbour: diagonals.
//             count: bands a stick. width: tail. blocks: a marquee of six blocks instead.
//   ping      one half of the line against the other, swapping every period. count 0: left and
//             right, 1: outer and inner, 2: odd and even.
//   stack     the sticks fill one after another over a period in A; the next period B takes them
//             back the same way.
//   checker   six blocks a stick in A and B, swapping every period. count 0: checkerboard,
//             1: whole sticks, 2: rows.
//   build     over the whole cue (until the next one): a fill that climbs, bands that climb faster
//             and faster, the level rising; dark for the last `width` quarter beats.
//   firework  every period a rocket climbs one stick and bursts; its neighbours catch some.
//
// Added for the music-driven show (src/live.h); a song's cues may use them too:
//
//   helix     two strands (count: up to 3) winding round each other up the line, one turn of the
//             twist across the sticks a period; the strand in front is the brighter. width: tail.
//   rain      drops falling, each stick its own, a splash at the floor. width: how many.
//   towers    a column a stick that jumps with the kick and sinks back, a cap that hangs above it
//             and falls slower; the tall ones travel the line. width: height.
//   snake     one light running up the first stick, down the second, up the third: the line as
//             a single path. width: tail. count 2: a second one half a round behind in B.
//   shatter   every period a flash at mid height breaks into shards that fly to both ends, the
//             middle sticks first. width: how far.
//   ladder    six rungs a stick lit one a period from the first stick's floor to the last one's
//             top, staying lit; when all are lit the line flashes A and B, then it starts again.
//   tide      a water line a stick, the line of them a standing wave that swings once a period.
//             width: how high it swings.
//   zipper    a light from the floor and one from the top meet in the middle at the end of the
//             period with a flash; every second stick half a period apart. count 1: all together.
//   echo      a kick from the floor every period, and each kick's top keeps climbing as a ring
//             that fades over four periods. width: height.
//   sunrise   over the whole cue: a horizon that climbs the sticks from the floor, the light
//             under it warming from B to A, stars above it going out.
//
// What a stick knows of the music this moment (the music-driven show fills it from the
// microphone; with a song it is worked out from the beat).

struct Feel {
  int32_t kickAge = 0;      // ms since the last kick
  int32_t beatMs = 500;     // the time between beats
  uint8_t kick = 255;       // how hard it was
  uint8_t bass = 200, high = 128, loud = 200;   // the low part, the high part and the whole, against the loudest lately
};

struct Band {
  int32_t head;             // height, 65536 = the top of the stick (may lie outside the stick)
  uint16_t up, down;        // how far it reaches above and below the head
  uint32_t invUp, invDown;  // 2^24 / up, 2^24 / down
  uint8_t col[3];
  uint8_t lvl;
};

const int MAX_BANDS = 12;            // a song's effect uses up to 6; a firework volley more
const int BLOCKS = 6;                // blocks a stick, with a dark gap between them
const uint32_t BLOCK_GAP = 5900;     // dark at each end of a block, of 65536

struct ShowFrame {
  uint32_t step24 = 0;      // 2^24 / pixels
  bool flip = false;
  bool grad = false;        // the background runs from bgA to bgB and back along the stick
  uint8_t bgA[3] = {0, 0, 0}, bgB[3] = {0, 0, 0};
  uint32_t m0 = 0;          // where in that run pixel 0 is (65536 = one cycle), and the step a pixel
  uint32_t dm = 0;
  uint8_t nb = 0;           // blocks: 0 for none
  uint8_t la[8] = {0}, lb[8] = {0};   // each block's share of A and of B, 0..255
  uint8_t blA[3] = {0, 0, 0}, blB[3] = {0, 0, 0};
  bool fill = false;        // below fillTop the stick is fillCol
  int32_t fillTop = 0;
  uint8_t fillCol[3] = {0, 0, 0};
  uint8_t bands = 0;
  Band band[MAX_BANDS];
  uint8_t spDensity = 0;    // twinkles: the share of pixels lit, of 256
  uint8_t spCol[3] = {0, 0, 0};
  uint32_t spT = 0, spSeed = 0;
  int32_t spTop = 0x7FFFFFFF;   // and only below this height
  int32_t spLow = -0x7FFFFFFF;  // and from this one up
  int32_t flash[3] = {0, 0, 0};   // added to every pixel, 65280 = full
  float scale = 0;          // level / 65280
};

namespace showfx {

const uint8_t WHITE[3] = {255, 235, 205};

PARADE_INL int32_t tri(uint32_t x) { x &= 0xFFFF; return (int32_t)(x < 0x8000 ? x : 0x10000 - x) >> 7; }   // 0..256
// a sine from a parabola: -32768..32768 over 65536
PARADE_INL int32_t sinq(uint32_t x) { x &= 0xFFFF; const int32_t t = (int32_t)(x & 0x7FFF); const int32_t y = (t * (32768 - t)) >> 13; return x < 0x8000 ? y : -y; }
inline void mix(uint8_t out[3], const uint8_t a[3], const uint8_t b[3], int m) {   // m: the share of b, 0..256
  for (int k = 0; k < 3; k++) out[k] = (uint8_t)((a[k] * (256 - m) + b[k] * m) >> 8);
}
inline void dim(uint8_t out[3], const uint8_t a[3], int l) {   // l: 0..256
  for (int k = 0; k < 3; k++) out[k] = (uint8_t)((a[k] * l) >> 8);
}
inline void copy(uint8_t out[3], const uint8_t a[3]) { out[0] = a[0]; out[1] = a[1]; out[2] = a[2]; }
inline uint32_t hash(uint32_t a, uint32_t b) {
  uint32_t h = (a + 0x9E3779B9u) * 2654435761u ^ (b * 2246822519u);
  h ^= h >> 15; h *= 3266489917u; h ^= h >> 13;
  return h;
}
inline int32_t clampi(int64_t v, int32_t lo, int32_t hi) { return v < lo ? lo : (v > hi ? hi : (int32_t)v); }

inline void band(ShowFrame& f, int64_t head, int32_t up, int32_t down, const uint8_t col[3], int lvl) {
  if (f.bands >= MAX_BANDS || lvl <= 0) return;
  if (up > 65535) up = 65535;
  if (down > 65535) down = 65535;
  if (head - down >= 65536 || head + up <= 0) return;   // not on this stick
  Band& b = f.band[f.bands++];
  b.head = (int32_t)head;
  b.up = (uint16_t)up; b.down = (uint16_t)down;
  b.invUp = up ? 16777216u / (uint32_t)up : 0;
  b.invDown = down ? 16777216u / (uint32_t)down : 0;
  copy(b.col, col);
  b.lvl = (uint8_t)(lvl > 255 ? 255 : lvl);
}

}  // namespace showfx

// Beats as a number: 1024 a beat, 0 at the song's first beat. Before the first beat and after the
// last the nearest gap carries on; a song with no beats counts 120 a minute.
inline int32_t beatQ(const Song& s, BeatCursor& k, int32_t t) {
  if (s.beatCount < 2) return (int32_t)(((int64_t)(t - (int32_t)s.firstBeat) * 1024) / 500);
  if (t < (int32_t)s.firstBeat) return (int32_t)(((int64_t)(t - (int32_t)s.firstBeat) * 1024) / s.beatGaps[0]);
  float ages[4];
  const int passed = beatsAt(s, k, t, ages);
  const int32_t gap = passed < s.beatCount ? s.beatGaps[passed - 1] : s.beatGaps[s.beatCount - 2];
  return ((int32_t)(passed - 1) << 10) + (int32_t)(((int64_t)(t - k.at) * 1024) / (gap > 0 ? gap : 500));
}

// What showPrep keeps between frames: where the beats are now, and the beat numbers of the
// running cue's start and end.
struct ShowCursor {
  BeatCursor beats;
  const Cue* cue = nullptr;
  int32_t b0 = 0, b1 = 0;
};

// The frame of an FX cue for stick `pos` of `n`: `rb` beats since the cue (1024 a beat), `lenB`
// beats long in all (0: not known), `prog` how far through it (0..65535), `dur` its length in ms,
// `seed` something that differs from cue to cue. showPrep() below works these out for a song's cue;
// the music-driven show (src/live.h) from the beat it hears.
inline void showDraw(const Cue& c, uint32_t seedAt, int32_t rb, int32_t lenB, int32_t prog, int32_t dur, int pos, int n, int pixels, const Feel* feel, ShowFrame& f, bool held = false) {
  using namespace showfx;
  f = ShowFrame();
  if (n < 1) n = 1;
  if (pixels < 1) pixels = 1;
  int p0 = (pos < 1 ? 1 : (pos > n ? n : pos)) - 1;
  const uint8_t flags = c.set;
  if (flags & FX_REVERSE) p0 = n - 1 - p0;
  f.flip = (flags & FX_DOWN) != 0;
  f.step24 = 16777216u / (uint32_t)pixels;
  const int cnt = c.group >> 4;
  const int W = (uint8_t)c.color[6];
  uint8_t A[3], B[3], hot[3];
  for (int j = 0; j < 3; j++) { A[j] = (uint8_t)c.color[j]; B[j] = (uint8_t)c.color[3 + j]; }
  mix(hot, A, WHITE, 150);
  if (rb < 0) rb = 0;
  const int32_t per = c.speed ? c.speed * 256 : 4096;
  const int32_t cyc = rb / per;                       // whole periods since the cue
  const uint32_t ph = (uint32_t)(((uint64_t)(rb % per) << 16) / (uint32_t)per);   // and how far into this one, of 65536
  const uint32_t ph2 = ((uint32_t)(cyc & 1) << 15) + (ph >> 1);                   // the same over two periods
  const int64_t ONE = 65536;
  const uint32_t at = seedAt;
  // the music: as heard, or a kick on every beat
  Feel fl;
  if (feel) fl = *feel; else fl.kickAge = (int32_t)(((int64_t)(rb & 1023) * 500) >> 10);
  // how much of the last kick is left: 65536 on it, gone after most of a beat
  const int32_t kickLeft = clampi(65536 - ((int64_t)fl.kickAge << 16) / (fl.beatMs > 8 ? (fl.beatMs * 7) / 8 : 440), 0, 65536);
  const int32_t kick2 = (int32_t)(((int64_t)kickLeft * kickLeft) >> 16);
  int master = 256;
  uint8_t tmp3[3];

  switch (c.effect) {
    default:
    case WASH: {
      const int lvl = 150 + ((tri(ph2 + (uint32_t)p0 * (65536u / (uint32_t)(2 * n))) * 106) >> 8);
      f.grad = true;
      dim(f.bgA, A, lvl); dim(f.bgB, B, (lvl * 115) >> 8);   // B lower: soft bands of light that drift
      f.m0 = ph + (uint32_t)p0 * (65536u / (uint32_t)(2 * n));
      f.dm = (uint32_t)(-(int32_t)((W * 257) / pixels));
      if (held) {
        // A rolling fold catches the light as the gradient passes, leaving room for glints.
        dim(f.bgA, A, (lvl * 55) >> 8); dim(f.bgB, B, (lvl * 27) >> 8);
        const int crest = 32768 + sinq(f.m0);
        band(f, crest, 15900, 21300, A, 63);
      }
    } break;

    case TWINKLE: {
      // In the standalone preset the background breathes across the line. Stars stay bright.
      const int lvl = held ? 16 + ((tri(ph2 + (uint32_t)p0 * (32768u / (uint32_t)n)) * 20) >> 8)
                           : 110 + ((tri(ph2) * 60) >> 8);
      f.grad = true;
      dim(f.bgA, A, lvl);
      mix(tmp3, A, B, 128); dim(f.bgB, tmp3, lvl);
      f.m0 = (uint32_t)p0 * 16384u;
      f.dm = 32768u / (uint32_t)pixels;
      f.spDensity = (uint8_t)W;
      mix(f.spCol, B, WHITE, 100);
      f.spT = (uint32_t)(((uint64_t)rb << 16) / (uint32_t)per);
      f.spSeed = (uint32_t)p0 * 7919u + 13u;
    } break;

    case PULSE: {
      dim(f.bgA, B, 48);
      const int tall = (int)(cyc % n) == p0 || n == 1 ? 256 : 150;
      int H = 90 + (W * 166) / 255;                                   // of 256
      H = (H * (160 + (int)((prog * 96) >> 16))) >> 8;
      const uint32_t inv = 65536u - ph;
      const int32_t e2 = (int32_t)(((uint64_t)inv * inv) >> 16);      // 65536 on the beat, falling away
      f.fill = true;
      f.fillTop = (((H * tall) >> 8) * (16384 + ((e2 * 3) >> 2))) >> 8;
      dim(f.fillCol, A, 140 + (int)((e2 * 116) >> 16));
      band(f, f.fillTop, 700, 5000, hot, (int)((e2 * 255) >> 16));
    } break;

    case CHASE: {
      const int32_t tail = clampi(6000 + W * 300, 3000, 65535);
      if (!(flags & FX_BOUNCE)) {
        const int comets = cnt >= 2 ? 2 : 1;
        const int64_t g = (int64_t)ph * n;                            // how far along the line, 65536 a stick
        for (int j = 0; j < comets; j++) {
          int64_t gj = g + j * (n * ONE / comets);
          const bool wrapped = gj >= n * ONE;
          if (wrapped) gj -= n * ONE;
          int64_t h = gj - p0 * ONE;
          // not here yet this time round: what shows is the tail of the time before
          if (h < 0 && (cyc > 0 || wrapped)) h += n * ONE;
          band(f, h, 1500, tail, A, 255);
          band(f, h, 1500, 3500, hot, 255);
        }
      } else {
        const int64_t x2 = (int64_t)ph * 2 * n;                       // up the line in the first half
        const int64_t hu = x2 - p0 * ONE;
        band(f, hu, 1500, tail, A, 255);
        band(f, hu, 1500, 3500, hot, 255);
        if (ph >= 0x8000 || cyc > 0) {                                // and back down it in the second
          const int64_t hd = (ph >= 0x8000 ? 2 * n * ONE - x2 : -x2) - p0 * ONE;
          band(f, hd, tail, 1500, A, 255);
          band(f, hd, 3500, 1500, hot, 255);
        }
      }
    } break;

    case SWEEP: {
      if (held && n == 1) {
        // Ease into both corners of the stroke without an abrupt turnaround.
        const int u = ph < 32768 ? ph >> 7 : (65536 - ph) >> 7;
        const int y = 1680 + ((u*u*(768-2*u) >> 8)*243 >> 8);
        dim(f.bgA, B, 12);
        band(f, y, 13100, 13100, A, 154);
        band(f, y, 3200, 3200, hot, 136);
        break;
      }
      const int32_t wq = 40000 + W * 400;                             // half its width, 65536 a stick
      if (flags & FX_BLOCKS) {
        // one stick a period, on the beat, each ringing on into the next one's turn
        const int32_t round = (flags & FX_BOUNCE) && n > 1 ? 2 * n - 2 : n;
        int cur = (int)(cyc % round), was = (int)((cyc + round - 1) % round);
        if (cur >= n) cur = round - cur;
        if (was >= n) was = round - was;
        const uint32_t a = 65536u - (ph >> 1), b = 32768u - (ph >> 1);
        int lvl = 0;
        if (p0 == cur) lvl = (int)(((uint64_t)a * a) >> 24);
        else if (p0 == was && cyc > 0) lvl = (int)(((uint64_t)b * b) >> 24);
        dim(tmp3, B, 48);
        mix(f.bgA, tmp3, A, lvl > 256 ? 256 : lvl);
        break;
      }
      int64_t x;
      if (flags & FX_BOUNCE) x = (int64_t)(ph < 0x8000 ? ph : 0x10000 - ph) * 2 * (n - 1);
      else x = (int64_t)ph * n;
      if (cnt == 0) {
        int64_t d = x - p0 * ONE;
        if (d < 0) d = -d;
        if (!(flags & FX_BOUNCE) && d > n * ONE - d) d = n * ONE - d;
        int lvl = d >= wq ? 0 : 256 - (int)((d * 256) / wq);
        lvl = (lvl * lvl) >> 8;
        dim(tmp3, B, 48);
        mix(f.bgA, tmp3, A, lvl);
      } else {
        // slanted: on this stick the bar is a band that climbs as it crosses
        const int32_t hw = clampi((int64_t)wq * 2 / cnt, 2000, 65535);
        for (int ghost = -1; ghost <= 1; ghost++) {
          if (ghost && (flags & FX_BOUNCE)) continue;
          const int64_t y0 = (x + ghost * n * ONE - p0 * ONE) * 2 / cnt;
          band(f, y0, hw, hw, A, 255);
        }
      }
    } break;

    case RISE: {
      const int bandsN = cnt ? (cnt > 4 ? 4 : cnt) : 2;
      if (flags & FX_BLOCKS) {
        f.nb = BLOCKS;
        copy(f.blA, A); copy(f.blB, B);
        const int every = bandsN + 1;
        const int step = (int)(((int64_t)rb * BLOCKS) / per);
        for (int b = 0; b < BLOCKS; b++) {
          const bool lit = (((b - step - p0) % every) + every) % every == 0;
          f.la[b] = lit ? 255 : 0;
          f.lb[b] = lit ? 0 : 48;
        }
        break;
      }
      const int32_t space = 65536 / bandsN;
      const int32_t tail = (space * (60 + (W * 160) / 255)) >> 8;
      const uint32_t base = ph + (uint32_t)p0 * (uint32_t)(space / n);
      for (int j = 0; j < bandsN; j++) {
        const int32_t h = (int32_t)((base + (uint32_t)(j * space)) & 0xFFFF);
        const uint8_t* col = (j & 1) ? B : A;
        band(f, h, 1200, tail, col, 255);
        if (h < tail) band(f, (int64_t)h + ONE, 1200, tail, col, 255);
      }
    } break;

    case PING: {
      int side;
      if (cnt == 1) side = (p0 == 0 || p0 == n - 1) ? 0 : 1;
      else if (cnt == 2) side = p0 & 1;
      else side = p0 * 2 >= n ? 1 : 0;
      const uint32_t inv = 65536u - ph;
      const int32_t e2 = (int32_t)(((uint64_t)inv * inv) >> 16);
      if ((int)(cyc & 1) == side) dim(f.bgA, A, 96 + (int)((e2 * 160) >> 16));
      else dim(f.bgA, B, 56 + (cyc > 0 ? (int)((e2 * 40) >> 16) : 0));
    } break;

    case STACK: {
      if (held) {
        const int y = clampi((int)ph*n - p0*65536, 0, 65536);
        const bool clearing = (cyc & 1) != 0;
        dim(f.bgA, clearing ? A : B, clearing ? 68 : 14);
        dim(f.fillCol, clearing ? B : A, clearing ? 14 : 68);
        f.fill = y > 0;
        f.fillTop = y;
        if (y > 0 && y < 65536) {
          band(f, y, 1250, 5650, A, 156);
          band(f, y, 675, 1550, hot, 177);
        }
        break;
      }
      const int64_t x = (int64_t)ph * n;
      const int32_t hgt = clampi(x - p0 * ONE, 0, 65536);
      const int low = W ? W : 72;
      dim(tmp3, B, low);
      if (!(cyc & 1)) { copy(f.bgA, tmp3); copy(f.fillCol, A); }
      else { copy(f.bgA, A); copy(f.fillCol, tmp3); }
      if (cyc == 0) dim(f.bgA, B, low);
      f.fill = hgt > 0;
      f.fillTop = hgt;
      if (hgt > 0 && hgt < 65536) band(f, hgt, 800, 6000, hot, 255);
    } break;

    case CHECKER: {
      if (held) {
        // Crossfade a dim solid cell with two bright edges on its neighbour.
        f.nb = BLOCKS;
        copy(f.blA, A);
        const int blend = clampi(ph >> 5, 0, 256);
        for (int b = 0; b < BLOCKS; ++b) {
          const int solid = ((b + p0 + cyc) & 1) ? 256 - blend : blend;
          f.la[b] = (solid*80) >> 8;
          const int edge = ((256 - solid)*128) >> 8;
          const int y = (b*65536 + 32768)/BLOCKS;
          band(f, y-3940, 1060, 870, B, edge);
          band(f, y+3940, 870, 1060, B, edge);
        }
        break;
      }
      f.nb = BLOCKS;
      copy(f.blA, A); copy(f.blB, B);
      const int fade = cyc == 0 ? 256 : clampi((int64_t)ph * 8 >> 8, 0, 256);
      for (int b = 0; b < BLOCKS; b++) {
        const int parity = cnt == 1 ? (p0 & 1) : cnt == 2 ? (b & 1) : ((b + p0) & 1);
        const int a = (parity ^ (int)(cyc & 1)) == 0 ? fade : 256 - fade;   // the share of A
        f.la[b] = (uint8_t)(a > 255 ? 255 : a);
        f.lb[b] = (uint8_t)(((256 - a) * 150) >> 8);
      }
    } break;

    case BUILD: {
      const int32_t p2 = (int32_t)(((int64_t)prog * prog) >> 16);
      dim(f.bgA, B, 40 + (int)((prog * 40) >> 16));
      f.fill = true;
      f.fillTop = (p2 + 3 * prog) >> 2;
      dim(f.fillCol, A, 110 + (int)((prog * 146) >> 16));
      int32_t cycles = dur / 800;
      if (cycles < 3) cycles = 3;
      const uint32_t phb = (uint32_t)((int64_t)cycles * p2) + (uint32_t)p0 * (65536u / (uint32_t)(2 * n));
      for (int j = 0; j < 2; j++) {
        const int32_t h = (int32_t)((phb + (uint32_t)j * 32768u) & 0xFFFF);
        const int32_t tail = 9000 + (int32_t)((prog * 9000) >> 16);
        const int lvl = 120 + (int)((prog * 135) >> 16);
        band(f, h, 1200, tail, hot, lvl);
        if (h < tail) band(f, (int64_t)h + ONE, 1200, tail, hot, lvl);
      }
      if (flags & FX_SPARKLE) {
        f.spDensity = (uint8_t)(4 + ((prog * 50) >> 16));
        copy(f.spCol, hot);
        f.spT = (uint32_t)rb << 6;
        f.spSeed = (uint32_t)p0 * 7919u + 29u;
      }
      master = 150 + (int)((prog * 106) >> 16);
      if (W && lenB > 0 && lenB - rb < W * 256) master = 0;            // dark before what comes next
    } break;

    case FIREWORK: {
      if (held) {
        // A rocket leads into the following downbeat. The main burst opens at
        // the beat, then rings spread along the line or return from both ends.
        const int axis = (2*p0 >= n-1 ? 2*p0 - (n-1) : (n-1)-2*p0);
        const int dist = n < 3 ? 0 : ((axis - ((n-1)&1))*256) / (n-1-((n-1)&1));
        const int delay = n == 1 ? 0 : n == 2 ? ((cyc & 1) == p0 ? 0 : 18432)
                          : ((cyc & 1) ? 256 - dist : dist)*93;
        const int next = n == 1 ? 1 : n == 2 ? ((cyc & 1) != p0 ? 1 : 0)
                         : ((cyc & 1) ? dist == 0 : dist == 256);
        const int age = (int)ph - delay;
        const int y = 34816 + (cyc % 3)*2960;
        if (next && ph > 44032) {
          const int u = ((ph - 44032)*256)/21504;
          const int target = 34816 + ((cyc+1) % 3)*2960;
          const int hd = (target*(u*(512-u) >> 8)) >> 8;
          band(f, hd, 1010, 8600, A, 198);
          band(f, hd, 820, 1800, hot, 164);
        }
        if (age >= 0 && age < 52500) {
          const int u = (age*256)/52500;
          const int spread = 25400 - (delay >> 2);
          const int r = (spread*(u*(512-u) >> 8)) >> 8;
          const int fall = (u*u*9700) >> 16;
          const int level = ((256-u)*(256-u)*210) >> 16;
          const int tail = 1780 + (r >> 1);
          band(f, y+r-fall, 1230, tail, (cyc & 1) ? B : A, level);
          band(f, y-r-fall, tail, 1230, (cyc & 1) ? A : B, level);
          if (u < 36) band(f, y, 4950, 4950, hot, 245-6*u);
          f.spDensity = (256-u) >> 2;
          copy(f.spCol, hot);
          f.spLow = y-r-fall;
          f.spTop = y+r-fall;
          f.spSeed = p0*7919 + cyc;
          f.spT = (uint32_t)rb << 7;
        }
        break;
      }
      const uint32_t seed = (uint32_t)at * 31u + 7u;
      for (int back = 0; back < 2; back++) {
        const int32_t e = cyc - back;
        if (e < 0) break;
        const uint32_t h = hash((uint32_t)e, seed);
        const int sb = (int)(h % (uint32_t)n);
        const int dist = sb > p0 ? sb - p0 : p0 - sb;
        if (dist > 1) continue;
        const uint32_t age = (uint32_t)back * 65536u + ph;             // of a period
        if (age >= 98304u) continue;
        const uint32_t q = (uint32_t)(((uint64_t)age << 16) / 98304u);
        const uint32_t inv = 65536u - q;
        const uint32_t inv2 = (uint32_t)(((uint64_t)inv * inv) >> 16);
        const int32_t centre = 19660 + (int32_t)((h >> 8) & 0xFF) * 115;
        int32_t r = (int32_t)(((uint64_t)26000u * (65536u - inv2)) >> 16);
        int lvl = (int)((((inv + inv2) >> 1) * 255u) >> 16);
        if (dist) { r = (r * 5) >> 3; lvl = (lvl * 115) >> 8; }
        const uint8_t* col = (e & 1) ? B : A;
        const int32_t tl = (r < 15000 ? r : 15000) + 1500;
        band(f, centre + r, 1200, tl, col, lvl);
        band(f, centre - r - (int32_t)((q * 4000u) >> 16), tl, 1200, col, lvl);
        if (!back && !dist && q < 10923u) band(f, centre, 3500, 3500, hot, 255 - (int)((q * 255u) / 10923u));
        if (!back && !dist) {
          f.spDensity = (uint8_t)((inv * 70u) >> 16);
          copy(f.spCol, hot);
          f.spT = (uint32_t)rb << 7;
          f.spSeed = (uint32_t)p0 * 7919u + (uint32_t)e;
        }
      }
      // the next one's rocket, climbing to where it will burst
      if (ph > 36000u) {
        const uint32_t h = hash((uint32_t)(cyc + 1), seed);
        if ((int)(h % (uint32_t)n) == p0) {
          const int32_t centre = 19660 + (int32_t)((h >> 8) & 0xFF) * 115;
          const uint32_t left = ((65536u - ph) << 16) / 29536u;        // 65536 at the start of the climb, 0 at the burst
          const uint32_t l2 = (uint32_t)(((uint64_t)left * left) >> 16);
          band(f, (int32_t)(((uint64_t)centre * (65536u - l2)) >> 16), 600, 3000, hot, 200);
        }
      }
    } break;

    case HELIX: {
      const int strands = cnt >= 3 ? 3 : 2;
      const int32_t tail = 5000 + W * 45 + (int32_t)((kick2 * 3000) >> 16);
      dim(f.bgA, B, 26);
      const uint32_t twist = ph + (uint32_t)p0 * (65536u / (uint32_t)n);
      for (int j = 0; j < strands; j++) {
        const uint32_t a = twist + (uint32_t)j * (65536u / (uint32_t)strands);
        const int32_t h = 32768 + ((sinq(a) * 27000) >> 15);
        const int32_t depth = sinq(a + 16384u);                   // in front when positive
        const int lvl = 165 + ((depth * 90) >> 15);
        const uint8_t* col = j == 0 ? A : (j == 1 ? B : hot);
        band(f, h, tail, tail, col, lvl);
        if (depth > 0) band(f, h, 1800, 1800, hot, (int)((depth * 200) >> 15));
      }
    } break;

    case RAIN: {
      dim(f.bgA, B, 22);
      const int drops = 2 + W / 52;                                 // 2..6 a stick
      mix(tmp3, A, WHITE, 90);
      for (int d = 0; d < drops; d++) {
        const uint32_t hs = hash((uint32_t)d * 131u + (uint32_t)p0 * 17u, at);
        const int32_t perD = (per * (int32_t)(5 + (hs & 3))) >> 2;   // each drop its own time to fall
        const int32_t tq = rb + (int32_t)((hs >> 8) % (uint32_t)perD);
        const uint32_t e = (uint32_t)(tq / perD);
        const uint32_t q = (uint32_t)(((uint64_t)(tq % perD) << 16) / (uint32_t)perD);
        const uint32_t he = hash(e, hs);
        if ((he & 3) == 0) continue;                                 // one fall in four is skipped
        const uint32_t fallQ = q < 52000u ? (q << 16) / 52000u : 65536u;   // falling, then the splash
        const uint32_t f2 = (uint32_t)(((uint64_t)fallQ * fallQ) >> 16);
        const int32_t head = 72000 - (int32_t)(((uint64_t)72000 * ((fallQ + f2) >> 1)) >> 16);
        if (q < 52000u) band(f, head, 7000 + (int32_t)((f2 * 6000u) >> 16), 700, tmp3, 150 + (int)((he >> 4) & 63));
        else {
          const uint32_t s2 = ((q - 52000u) << 16) / 13536u;        // 0..65536 through the splash
          const int lvl = (int)(((65536u - s2) * 220u) >> 16);
          band(f, (int32_t)((s2 * 7000u) >> 16), 1500, 4000, A, lvl);
          band(f, 0, 2500, 0, hot, lvl);
        }
      }
    } break;

    case TOWERS: {
      dim(f.bgA, B, 34);
      // the tall ones travel: a slow wave across the line, one stick on a period
      const int wave = 150 + ((tri(ph2 + (uint32_t)p0 * (65536u / (uint32_t)n)) * 106) >> 8);      // 150..256
      const int Hmax = ((64 + (W * 150) / 255) * wave) >> 8;                                         // of 256
      const int loudness = 110 + ((int)fl.bass * 146) / 255;
      const int32_t top = (int32_t)(((int64_t)Hmax * loudness * (16384 + ((kick2 * 3) >> 2))) >> 16);
      f.fill = true;
      f.fillTop = top;
      dim(f.fillCol, A, 120 + (int)((kick2 * 136) >> 16));
      band(f, top, 700, 4500, hot, (int)((kick2 * 255) >> 16));
      // the cap: where the column's top was on the kick, sinking a third as fast
      const int32_t capFall = clampi(((int64_t)fl.kickAge << 16) / (fl.beatMs > 0 ? fl.beatMs * 3 : 1500), 0, 65536);
      const int32_t peak = (int32_t)(((int64_t)Hmax * loudness * 65536) >> 16);
      const int32_t cap = peak - (int32_t)(((int64_t)peak * capFall) >> 17);
      band(f, cap + 1500, 900, 900, WHITE, 230);
      // the hats: sparks in the air above the column
      f.spDensity = (uint8_t)((fl.high * 40) / 255);
      copy(f.spCol, B);
      f.spT = (uint32_t)rb << 6;
      f.spSeed = (uint32_t)p0 * 7919u + 41u;
      f.spLow = top;
    } break;

    case SNAKE: {
      dim(f.bgA, B, 26);
      const int32_t tail = clampi(26000 + W * 150, 12000, 62000);
      const int snakes = cnt >= 2 ? 2 : 1;
      const bool back = (flags & FX_BOUNCE) && (cyc & 1);
      for (int j = 0; j < snakes; j++) {
        int64_t s = (int64_t)(back ? 65536u - ph : ph) * n + j * (n * ONE / 2);     // along the path, 65536 a stick
        if (s >= n * ONE) s -= n * ONE;
        const uint8_t* col = j ? B : A;
        for (int ghost = -1; ghost <= 1; ghost++) {
          const int64_t sg = s + ghost * n * ONE;
          // an even stick is climbed, an odd one descended
          if (!(p0 & 1)) {
            const int64_t h = sg - p0 * ONE;
            if (back) { band(f, h, tail, 1500, col, 255); band(f, h, 3000, 1500, hot, 255); }
            else { band(f, h, 1500, tail, col, 255); band(f, h, 1500, 3000, hot, 255); }
          } else {
            const int64_t h = (p0 + 1) * ONE - sg;
            if (back) { band(f, h, 1500, tail, col, 255); band(f, h, 1500, 3000, hot, 255); }
            else { band(f, h, tail, 1500, col, 255); band(f, h, 3000, 1500, hot, 255); }
          }
        }
      }
    } break;

    case SHATTER: {
      dim(f.bgA, B, 30);
      // the middle of the line goes first, its neighbours a moment later
      const int dist2 = 2 * p0 - (n - 1) < 0 ? (n - 1) - 2 * p0 : 2 * p0 - (n - 1);        // twice the distance from the middle
      const int32_t late = dist2 * 3600;
      const int32_t reach = 12000 + W * 80;
      for (int backc = 0; backc < 2; backc++) {
        if (cyc - backc < 0) break;
        const int64_t age = (int64_t)backc * 65536 + (int64_t)ph - late;       // of a period, since this stick's flash
        if (age < 0 || age >= 81920) continue;
        const uint32_t q = (uint32_t)((age << 16) / 81920);
        const uint32_t inv = 65536u - q;
        const uint32_t out2 = 65536u - (uint32_t)(((uint64_t)inv * inv) >> 16);      // fast, then slowing
        const int fade = (int)((((uint64_t)inv * inv) >> 16) * 255u >> 16);
        for (int j = 0; j < 3; j++) {
          const int32_t r = (int32_t)(((uint64_t)(reach + j * 9000) * out2) >> 16);
          mix(tmp3, A, B, j * 100);
          const int32_t tl = 2500 + (r >> 2);
          band(f, 32768 + r, 900, tl, tmp3, fade - j * 30);
          band(f, 32768 - r, tl, 900, tmp3, fade - j * 30);
        }
        if (q < 14000u) band(f, 32768, 9000, 9000, hot, 255 - (int)((q * 255u) / 14000u));
      }
    } break;

    case LADDER: {
      f.nb = BLOCKS;
      copy(f.blA, A); copy(f.blB, B);
      const int total = n * BLOCKS, round = total + 8;
      const int step = (int)(cyc % round);
      const uint32_t inv = 65536u - ph;
      const int fresh = (int)((((uint64_t)inv * inv) >> 16) * 150u >> 16);          // the newest rung's extra, fading
      for (int b = 0; b < BLOCKS; b++) {
        const int idx = p0 * BLOCKS + b;
        if (step >= total) {                       // all lit: the line swaps A and B on the beat
          const bool a = ((step - total + b + p0) & 1) == 0;
          f.la[b] = a ? 255 : 0; f.lb[b] = a ? 0 : 230;
        } else if (idx < step) { f.la[b] = 105; f.lb[b] = 0; }
        else if (idx == step) { f.la[b] = (uint8_t)(105 + fresh); f.lb[b] = (uint8_t)fresh; }
        else { f.la[b] = 0; f.lb[b] = 26; }
      }
    } break;

    case TIDE: {
      dim(f.bgA, B, 40);
      const int32_t amp = 9000 + W * 60 + (int32_t)((kick2 * 2500) >> 16);            // of 65536
      // a standing wave: each stick's water rises and falls in place, the line a seesaw
      const int32_t shape = sinq(16384u + (uint32_t)p0 * (32768u / (uint32_t)(n > 1 ? n - 1 : 1)));   // high at one end of the line, low at the other
      const int32_t swing = sinq(ph);
      const int32_t lvl = 30000 + (int32_t)(((int64_t)amp * ((shape * swing) >> 15)) >> 15) * 2;
      f.fill = true;
      f.fillTop = clampi(lvl, 2000, 64000);
      dim(f.fillCol, A, 150);
      band(f, f.fillTop, 1200, 5000, hot, 210);
      band(f, f.fillTop - 9000, 4000, 4000, B, 90);
    } break;

    case ZIPPER: {
      dim(f.bgA, B, 26);
      const uint32_t zp = (cnt == 1 || !(p0 & 1)) ? ph : (ph + 32768u) & 0xFFFF;
      const bool first = cnt != 1 && (p0 & 1) ? (cyc == 0 && ph < 32768u) : cyc == 0;
      const uint32_t z2 = (uint32_t)(((uint64_t)zp * zp) >> 16);                        // slow, then rushing together
      const int32_t h1 = (int32_t)((z2 * 32768u) >> 16), h2 = 65536 - h1;
      band(f, h1, 1300, 4000 + (h1 >> 1), A, 255);
      band(f, h2, 4000 + (h1 >> 1), 1300, B, 255);
      band(f, h1, 1300, 2500, hot, 230);
      band(f, h2, 2500, 1300, hot, 230);
      if (!first && zp < 16000u) {                                                    // they have just met
        const int lvl = 255 - (int)((zp * 255u) / 16000u);
        band(f, 32768, 11000, 11000, hot, lvl);
      }
    } break;

    case ECHO: {
      dim(f.bgA, B, 34);
      const int H = 70 + (W * 120) / 255;                              // of 256
      const uint32_t inv = 65536u - ph;
      const int32_t e2 = (int32_t)(((uint64_t)inv * inv) >> 16);
      const int32_t top = (H * (16384 + ((e2 * 3) >> 2))) >> 8;
      f.fill = true;
      f.fillTop = top;
      dim(f.fillCol, A, 130 + (int)((e2 * 126) >> 16));
      // each kick's top carries on upward as a ring, four of them in the air
      const int32_t start = H * 256;
      for (int backc = 0; backc < 4; backc++) {
        if (cyc - backc < 0) break;
        const uint32_t age = (uint32_t)backc * 65536u + ph;            // of a period
        const int32_t h = start + (int32_t)(((uint64_t)age * 11000u) >> 16) + p0 * 1200;
        const uint32_t left = 262144u - age;
        const int lvl = (int)((((uint64_t)left * left) >> 20) * 235u >> 16);
        mix(tmp3, hot, B, backc * 80);
        band(f, h, 1400, 3200, tmp3, lvl);
      }
    } break;

    case SUNRISE: {
      // the outer sticks a little behind the middle ones: the light comes up as an arch
      const int dist2 = 2 * p0 - (n - 1) < 0 ? (n - 1) - 2 * p0 : 2 * p0 - (n - 1);
      const int32_t pr = (int32_t)(((int64_t)prog * (256 - (dist2 * 56) / (n > 1 ? n - 1 : 1))) >> 8);   // the outermost a fifth behind
      const int32_t p2 = (int32_t)(((int64_t)pr * pr) >> 16);
      const int32_t hz = 2000 + (int32_t)(((int64_t)60000 * ((pr + p2) >> 1)) >> 16);
      dim(f.bgA, B, 18 + (int)((pr * 30) >> 16));
      f.fill = true;
      f.fillTop = hz;
      mix(tmp3, B, A, (int)(pr >> 8));
      dim(f.fillCol, tmp3, 80 + (int)((pr * 150) >> 16));
      band(f, hz, 3000 + (int32_t)((pr * 5000) >> 16), 5000, hot, 140 + (int)((pr * 115) >> 16));
      f.spDensity = (uint8_t)(34 - (int)((pr * 30) >> 16));
      mix(f.spCol, B, WHITE, 140);
      f.spT = (uint32_t)rb << 4;
      f.spSeed = (uint32_t)p0 * 7919u + 53u;
      f.spLow = hz + 3000;
      master = 150 + (int)((pr * 106) >> 16);
    } break;
  }

  if ((flags & FX_SPARKLE) && !f.spDensity && c.effect != BUILD) {
    f.spDensity = 22;
    copy(f.spCol, hot);
    f.spT = (uint32_t)rb << 5;
    f.spSeed = (uint32_t)p0 * 7919u + 13u;
  }
  if ((flags & FX_BASE) && !f.nb && !f.grad) {
    dim(tmp3, B, 96);
    for (int j = 0; j < 3; j++) if (f.bgA[j] < tmp3[j]) f.bgA[j] = tmp3[j];
  }
  if ((flags & FX_HIT) && rb < 1536 && master > 0) {
    int e = 256 - (rb * 256) / 1536;
    e = (e * e) >> 8;
    for (int j = 0; j < 3; j++) f.flash[j] = hot[j] * e;
  }
  if (master <= 0) { f.spDensity = 0; f.bands = 0; }
  f.scale = (master < 0 ? 0 : master) / (256.0f * 65280.0f);
}

// The frame of FX cue `c` (started `at`, runs until `end`) for stick `pos` of `n` at song time `t`.
inline void showPrep(const Song& s, const Cue& c, int32_t at, int32_t end, int pos, int n, int pixels, int32_t t, ShowCursor& k, ShowFrame& f) {
  if (k.cue != &c) {
    BeatCursor tmp;
    k.b0 = beatQ(s, tmp, at);
    k.b1 = beatQ(s, tmp, end > at ? end : at);
    k.cue = &c;
    k.beats = BeatCursor();
  }
  const int32_t rb = beatQ(s, k.beats, t) - k.b0;          // beats since the cue, 1024 a beat
  const int32_t dur = end - at;
  const int32_t prog = dur > 0 ? showfx::clampi(((int64_t)(t - at) << 16) / dur, 0, 65535) : 0;
  showDraw(c, (uint32_t)at, rb, k.b1 - k.b0, prog, dur, pos, n, pixels, nullptr, f);
}

// Pixel i of n (0 at the bottom) of a frame showPrep made: r, g, b 0..1, before the brightness.
PARADE_INL void showPixel(const ShowFrame& f, int i, int n, float out[3]) {
  if (f.flip) i = n - 1 - i;
  const int32_t y = (int32_t)(((uint32_t)i * f.step24 + (f.step24 >> 1)) >> 8);
  int32_t r, g, b;   // 65280 = full
  if (f.nb) {
    const uint32_t q = (uint32_t)y * f.nb;
    const uint32_t blk = q >> 16, in = q & 0xFFFF;
    if (in < BLOCK_GAP || in > 0x10000u - BLOCK_GAP || blk >= 8) { r = g = b = 0; }
    else {
      const int32_t a = f.la[blk], bb = f.lb[blk];
      r = f.blA[0] * a + f.blB[0] * bb; g = f.blA[1] * a + f.blB[1] * bb; b = f.blA[2] * a + f.blB[2] * bb;
    }
  } else if (f.grad) {
    const int32_t m = showfx::tri(f.m0 + (uint32_t)i * f.dm);
    r = f.bgA[0] * (256 - m) + f.bgB[0] * m; g = f.bgA[1] * (256 - m) + f.bgB[1] * m; b = f.bgA[2] * (256 - m) + f.bgB[2] * m;
  } else {
    r = f.bgA[0] << 8; g = f.bgA[1] << 8; b = f.bgA[2] << 8;
  }
  if (f.fill && y < f.fillTop) {
    const int32_t d = f.fillTop - y;
    if (d >= 1024) { r = f.fillCol[0] << 8; g = f.fillCol[1] << 8; b = f.fillCol[2] << 8; }
    else {   // a soft top edge, about a sixtieth of the stick
      const int32_t w = d >> 2;
      r += (((f.fillCol[0] << 8) - r) * w) >> 8; g += (((f.fillCol[1] << 8) - g) * w) >> 8; b += (((f.fillCol[2] << 8) - b) * w) >> 8;
    }
  }
  for (int k = 0; k < f.bands; k++) {
    const Band& B = f.band[k];
    int32_t d = y - B.head;
    uint32_t w;
    if (d >= 0) { if (d >= B.up) continue; w = 256 - (((uint32_t)d * B.invUp) >> 16); }
    else { d = -d; if (d >= B.down) continue; w = 256 - (((uint32_t)d * B.invDown) >> 16); }
    w = (w * w * B.lvl) >> 16;
    r += B.col[0] * (int32_t)w; g += B.col[1] * (int32_t)w; b += B.col[2] * (int32_t)w;
  }
  if (f.spDensity && y < f.spTop && y >= f.spLow) {
    uint32_t h = ((uint32_t)i + f.spSeed) * 2654435761u;
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
    const uint32_t x = f.spT + (h & 0xFFFF);
    uint32_t h2 = (h ^ ((x >> 16) * 3266489917u)) * 668265263u;
    h2 ^= h2 >> 15;
    if ((h2 & 0xFF) < f.spDensity) {
      int32_t w = showfx::tri(x);
      w = (w * w) >> 8;
      r += f.spCol[0] * w; g += f.spCol[1] * w; b += f.spCol[2] * w;
    }
  }
  r += f.flash[0]; g += f.flash[1]; b += f.flash[2];
  out[0] = (r > 65280 ? 65280 : r) * f.scale;
  out[1] = (g > 65280 ? 65280 : g) * f.scale;
  out[2] = (b > 65280 ? 65280 : b) * f.scale;
}


// ---------- heroes ----------
//
// Effects the rider plays by hand from the phone ({t:"hit"}), drawn over whatever the stick shows:
// a song's show, or its scene. The stick the phone talks to stamps the start on the shared clock
// HERO_LEAD_MS ahead and passes it on, so every stick draws its part of the same picture from
// (the stamped start, the clock, its place in the line). They are drawn at full level whatever the
// show's brightness, and what is under them is turned down while they run, so they read as the
// biggest thing on the line.
//
// Choose six of these eight effects in Settings. The first six are the default Live pads:
//
//   charge  build. A hold: a bright churning mass gathers at the foot of every stick and gets
//           brighter, denser and more restless the longer it is held, full after CHARGE_FULL_MS.
//           It stays low: under a quarter of the stick for the first half of the hold, half the
//           stick at full. What is under it dims as it builds. When it is let go (on:false, or
//           the hold running out) the stored light shoots up the stick: fronts flying up from the
//           mass with glitter behind them. Long holds add a flash and up to five echoes.
//   fire    celebrate. A firework volley of about four seconds: bursts of different sizes, heights
//           and colours at uneven times, some with a rocket climbing first, some that crackle on,
//           and a finale on every stick at once. Drawn from the stamped start, so no two taps
//           give the same volley and every stick still sees the same one. One shot.
//   storm   lift. A hold: white and gold glitter over the whole of every stick with gold sparks
//           falling through it, swelling on the song's beats. Long holds add flashes.
//           The show stays visible underneath. Release fades in STORM_OUT_MS.
//   comet   accent. Every stick its own comet from the floor to the top, all at the same moment:
//           a white head, a tail the length of the stick, glitter behind, a glow left at the top.
//           One shot.
//   black   breakdown. A hold: the show is cut, a curtain falling from the top of every stick in
//           BLACK_IN_MS, and stays dark while held. Only the show: the other heroes still play
//           over the dark. Let go, the show slams back from the floor up in BLACK_OUT_MS behind a
//           front in its own colour, with a little glitter. No flash.
//   sides   groove. Follows the song's beats or accelerates from 120 bpm without a song. The two
//           sides of the bike trade hits, the left pair of sticks on one beat and the right pair
//           on the next, each hit filling its sticks from the floor and dying over the beat, with
//           a small echo low on the resting side on the half beat.
//   blind   blinders: every stick warm white while the button is held. A hold: the phone repeats
//           on:true while held. A stick lets go HOLD_KEEP_MS after the last one it heard.
//   kick    the beat, by hand. A thump from the floor on every stick: white at its core, two
//           thirds of the stick high, full for its first 60 ms and gone in KICK_MS, with a spark
//           flying off the top. The show under it dips for its first 80 ms. Made to be tapped
//           again and again: a new one takes the place of the last. One shot.

enum Hero : uint8_t { HERO_CHARGE = 0, HERO_FIRE, HERO_STORM, HERO_COMET, HERO_BLACK, HERO_SIDES, HERO_BLIND, HERO_KICK, HERO_COUNT };
struct HeroInfo { const char* id; const char* title; bool hold; };
static const HeroInfo HEROES[HERO_COUNT] = {
  {"charge", "Charge", true}, {"fire", "Fireworks", false}, {"storm", "Storm", true}, {"comet", "Comet", false},
  {"black", "Blackout", true}, {"sides", "Sides", true}, {"blind", "Blinders", true}, {"kick", "Kick", false}};
inline int heroById(const char* id) {
  if (!id) return -1;
  for (int i = 0; i < HERO_COUNT; i++) if (!strcmp(HEROES[i].id, id)) return i;
  return -1;
}

// How far ahead of the clock a hit is stamped. A command goes out at once, again after 20 ms and
// again after 60 (src/mesh.cpp): 60 ms lets the first two copies arrive and be handled (a frame
// is 20 ms) before the start, with the sticks' clocks up to 8 ms apart. A stick that only gets
// the third copy starts a frame late and in step, because the picture comes from the stamp.
const int32_t HERO_LEAD_MS = 60;
// The kick is tapped on the beat, so it is stamped closer: the first copy and its repeat 20 ms on
// are there in time, and a stick that needs the third copy joins 20 ms into a 320 ms punch.
const int32_t KICK_LEAD_MS = 40;
inline int32_t heroLead(int kind);
const int32_t HOLD_KEEP_MS = 600;       // a hold ends this long after the last on:true
const int32_t BLIND_ATTACK_MS = 90, BLIND_RELEASE_MS = 180;
const int32_t COMET_CLIMB_MS = 340, COMET_GLOW_MS = 650;
const int FIRE_BURSTS = 13;             // before the finale
const int32_t FIRE_ROCKET_MS = 260;     // a rocket's climb before its burst
const int32_t FIRE_FINALE_MS = 3000, FIRE_MS = 4300;
const int32_t CHARGE_FULL_MS = 6000;    // held this long the charge is full
const int32_t CHARGE_WILD_MS = 6000;    // held this much longer it has gone as wild as it gets
const int32_t KICK_MS = 320;
const int32_t KICK_BODY_MS = 60;       // it stays full this long, and has grown to its height by then
const int32_t STORM_IN_MS = 150, STORM_OUT_MS = 450;
const int32_t SIDES_IN_MS = 40, SIDES_OUT_MS = 150;
const int32_t SIDES_BEAT_MS = 500;      // its beat when no song plays
const int32_t BLACK_IN_MS = 140, BLACK_OUT_MS = 110, BLACK_BURST_MS = 380;
const int32_t NO_BEAT = (int32_t)0x80000000;   // for heroPaint: no song is playing
const int HERO_SLOTS = 2;               // one-shots of one kind that may run at once
static const uint8_t HERO_GOLD[3] = {255, 180, 70};
inline int32_t heroLead(int kind) { return kind == HERO_KICK ? KICK_LEAD_MS : HERO_LEAD_MS; }

struct HeroState {
  struct Shot { uint32_t start = 0; bool live = false; };
  Shot shot[HERO_COUNT][HERO_SLOTS];    // starts on the shared clock; a hold uses slot 0
  struct Hold {
    uint32_t lastOn = 0;                // the last on:true, and the release when one came
    uint32_t release = 0;
    bool releasing = false;
    bool pop = false;                   // the hold before this one, still bursting: when it let go, and after how long
    uint32_t popAt = 0;
    int32_t popHeld = 0;
  };
  Hold hold[HERO_COUNT];
};

inline int32_t heroLength(int kind, int n) {
  (void)n;
  switch (kind) {
    case HERO_COMET: return COMET_CLIMB_MS + COMET_GLOW_MS;
    case HERO_FIRE: return FIRE_MS;
    case HERO_KICK: return KICK_MS;
    default: return 0;
  }
}

// When hold `kind` lets go: at its release, or HOLD_KEEP_MS after the last on:true, whichever is first.
inline uint32_t holdRelease(const HeroState& h, int kind) {
  const HeroState::Hold& d = h.hold[kind];
  const uint32_t lost = d.lastOn + (uint32_t)HOLD_KEEP_MS;
  return d.releasing && (int32_t)(d.release - lost) < 0 ? d.release : lost;
}

// The blinders' level at `clock`, 0..256.
inline int blindLevel(const HeroState& h, uint32_t clock) {
  const HeroState::Shot& s = h.shot[HERO_BLIND][0];
  if (!s.live) return 0;
  const int32_t a = (int32_t)(clock - s.start);
  if (a < 0) return 0;
  const uint32_t r = holdRelease(h, HERO_BLIND);
  int32_t held = (int32_t)(r - s.start);
  if (held < 0) held = 0;
  const int32_t up = a < held ? a : held;
  int lvl = up >= BLIND_ATTACK_MS ? 256 : (int)(up * 256 / BLIND_ATTACK_MS);
  // Keep Blinders steady even on a long hold.
  const int32_t past = (int32_t)(clock - r);
  if (past > 0) lvl = past >= BLIND_RELEASE_MS ? 0 : (int)(lvl * (BLIND_RELEASE_MS - past) / BLIND_RELEASE_MS);
  return lvl;
}

// The charge: how full after `held` ms, 0..256, and how long its burst lasts.
inline int chargeFull(int32_t held) { return held <= 0 ? 0 : (held >= CHARGE_FULL_MS ? 256 : (int)(held * 256 / CHARGE_FULL_MS)); }
// Held on past full it overloads: 0..256 over the next CHARGE_WILD_MS.
inline int chargeWild(int32_t held) { const int32_t o = held - CHARGE_FULL_MS; return o <= 0 ? 0 : (o >= CHARGE_WILD_MS ? 256 : (int)((int64_t)o * 256 / CHARGE_WILD_MS)); }
inline int32_t chargeBurstMs(int32_t held) { return 450 + 1050 * chargeFull(held) / 256 + 1500 * chargeWild(held) / 256; }
// How high the mass stands, of 65536: 3 % of the stick within 200 ms, 15 % half way through the
// hold, 30 % at three quarters, half the stick at full. The charge builds in the mass, not in its height.
inline int32_t chargeTop(int32_t held) {
  const int64_t u = chargeFull(held);
  const int32_t foot = held <= 0 ? 0 : (held >= 200 ? 2000 : held * 10);
  const int32_t base = foot + (int32_t)(11000 * u >> 8) + (int32_t)(19768 * u * u * u >> 24);
  return base + (int32_t)((int64_t)(70000 - base) * chargeWild(held) >> 8);     // overloading, it climbs the whole stick
}
// How far its burst flies above the mass.
inline int32_t chargeReach(int32_t held) { return 6000 + (60000 * chargeFull(held) >> 8) + (50000 * chargeWild(held) >> 8); }

// What the charge shows at `clock`: up to two layers, the hold itself (filling, or bursting once it
// was let go) and the burst of the hold before it. Returns how many.
struct ChargeLayer { bool burst; int32_t age; int32_t held; };
inline int chargeLayers(const HeroState& h, uint32_t clock, ChargeLayer out[2]) {
  int count = 0;
  const HeroState::Shot& s = h.shot[HERO_CHARGE][0];
  const HeroState::Hold& d = h.hold[HERO_CHARGE];
  if (s.live) {
    const int32_t a = (int32_t)(clock - s.start);
    const uint32_t r = holdRelease(h, HERO_CHARGE);
    int32_t held = (int32_t)(r - s.start);
    if (held < 0) held = 0;
    const int32_t past = (int32_t)(clock - r);
    if (a >= 0 && past < 0) out[count++] = {false, a, a};
    else if (a >= 0 && past < chargeBurstMs(held)) out[count++] = {true, past, held};
  }
  if (d.pop) {
    const int32_t past = (int32_t)(clock - d.popAt);
    if (past >= 0 && past < chargeBurstMs(d.popHeld)) out[count++] = {true, past, d.popHeld};
  }
  return count;
}

// Where a hold is at `clock`: `age` since its start, `held` how long it was (or will have been)
// held, `past` since it let go (negative while held). `on` false when there is none.
struct HoldNow { bool on; int32_t age, held, past; };
inline HoldNow holdNow(const HeroState& h, int kind, uint32_t clock) {
  HoldNow x = {false, 0, 0, 0};
  const HeroState::Shot& s = h.shot[kind][0];
  if (!s.live) return x;
  x.age = (int32_t)(clock - s.start);
  if (x.age < 0) return x;
  const uint32_t r = holdRelease(h, kind);
  x.held = (int32_t)(r - s.start);
  if (x.held < 0) x.held = 0;
  x.past = (int32_t)(clock - r);
  x.on = true;
  return x;
}
// The level, 0..256, of a hold that comes up in `in` ms and goes in `out` ms once it is let go.
inline int holdLevel(const HoldNow& x, int32_t in, int32_t out) {
  if (!x.on) return 0;
  const int32_t up = x.age < x.held ? x.age : x.held;
  int lvl = up >= in ? 256 : (int)(up * 256 / in);
  if (x.past > 0) lvl = x.past >= out ? 0 : (int)(lvl * (out - x.past) / out);
  return lvl;
}
// How long a hold goes on after it is let go.
inline int32_t holdTail(int kind, int32_t held) {
  switch (kind) {
    case HERO_CHARGE: return chargeBurstMs(held);
    case HERO_STORM: return STORM_OUT_MS;
    case HERO_SIDES: return SIDES_OUT_MS;
    case HERO_BLACK: return BLACK_BURST_MS;
    default: return BLIND_RELEASE_MS;
  }
}
// The blackout: the height below which the show is lit. The curtain falls from the top while it
// is held; let go, the show comes back from the floor up.
inline int32_t blackLine(const HoldNow& x) {
  if (!x.on) return 0x7FFFFFFF;
  const int32_t in = x.age < x.held ? x.age : x.held;
  int32_t line = in >= BLACK_IN_MS ? 0 : 65536 - (int32_t)((int64_t)in * 65536 / BLACK_IN_MS);
  if (x.past > 0) {
    const int32_t back = x.past >= BLACK_OUT_MS ? 0x7FFFFFFF : (int32_t)((int64_t)x.past * 65536 / BLACK_OUT_MS);
    if (back > line) line = back;
  }
  return line;
}

// A hit stamped `at` on the shared clock. `on` matters for a hold only: true at the press and at
// every repeat, false at the release. Hearing the same hit twice changes nothing.
inline void heroHit(HeroState& h, int kind, bool on, uint32_t at) {
  if (kind < 0 || kind >= HERO_COUNT) return;
  if (HEROES[kind].hold) {
    HeroState::Shot& s = h.shot[kind][0];
    HeroState::Hold& d = h.hold[kind];
    if (!on) {
      if (s.live && !d.releasing && (int32_t)(at - s.start) >= 0) { d.releasing = true; d.release = at; }
      return;
    }
    if (s.live && d.releasing && (int32_t)(at - d.release) <= 0) return;      // a repeat from before the release, heard late
    if (s.live && !d.releasing && (int32_t)(at - (d.lastOn + (uint32_t)HOLD_KEEP_MS)) < 0) {
      if ((int32_t)(at - d.lastOn) > 0) d.lastOn = at;                          // a repeat: held on
      return;
    }
    if (s.live) {                                                               // a new press: what the last one let go plays on
      d.popAt = holdRelease(h, kind);
      d.popHeld = (int32_t)(d.popAt - s.start);
      d.pop = d.popHeld >= 0;
    }
    s.start = at; s.live = true; d.lastOn = at; d.releasing = false;
    return;
  }
  HeroState::Shot* slots = h.shot[kind];
  HeroState::Shot* take = &slots[0];
  for (int i = 0; i < HERO_SLOTS; i++) {
    const int32_t d = (int32_t)(at - slots[i].start);
    if (slots[i].live && (kind == HERO_KICK ? d == 0 : (d > -80 && d < 80))) return;   // heard twice, or two taps as one (a kick: never two as one)
    if (!slots[i].live) { take = &slots[i]; break; }
    if ((int32_t)(slots[i].start - take->start) < 0) take = &slots[i];         // none free: the older one goes
  }
  take->start = at; take->live = true;
}

// Forgets what is over. Returns true while anything is running or about to.
inline bool heroTidy(HeroState& h, uint32_t clock, int n) {
  bool any = false;
  for (int k = 0; k < HERO_COUNT; k++) {
    if (HEROES[k].hold) {
      HeroState::Hold& d = h.hold[k];
      if (d.pop) {
        if (k != HERO_CHARGE || (int32_t)(clock - d.popAt) >= chargeBurstMs(d.popHeld)) d.pop = false; else any = true;
      }
    }
    for (int i = 0; i < HERO_SLOTS; i++) {
      HeroState::Shot& s = h.shot[k][i];
      if (!s.live) continue;
      const int32_t a = (int32_t)(clock - s.start);
      bool over;
      if (HEROES[k].hold) {
        const uint32_t r = holdRelease(h, k);
        over = (int32_t)(clock - r) >= holdTail(k, (int32_t)(r - s.start));
      } else over = a >= heroLength(k, n);
      if (a < -5000) over = true;                                               // a start far in the future: not ours
      if (over) s.live = false; else any = true;
    }
  }
  return any;
}

// How much of what is under a one-shot stays, 256 = all, `age` ms into it: down within 60 ms,
// back over the last 250.
inline int heroKeep(int kind, int32_t age, int32_t len) {
  if (age < 0 || age >= len) return 256;
  // With eight heroes in play the show is dimmed less than it was: under the fireworks to 41 %
  // (was 22 %), under the comet to 65 % (was 41 %). Under the kick it dips to 61 % for 80 ms, at
  // once, and is back by 160 ms: the thump lands harder and the song is not holed.
  if (kind == HERO_KICK) return age < 80 ? 156 : (age < 160 ? 156 + (int)((age - 80) * 100 / 80) : 256);
  const int depth = kind == HERO_FIRE ? 150 : (kind == HERO_COMET ? 90 : 0);
  if (!depth) return 256;
  int env = age < 60 ? (int)(age * 256 / 60) : 256;
  if (len - age < 250) env = (int)((len - age) * 256 / 250);
  return 256 - ((depth * env) >> 8);
}
// The same under the charge: darker the fuller it is, and back over its burst.
inline int chargeKeep(const ChargeLayer& l) {
  const int depth = (200 * chargeFull(l.held) >> 8) + (56 * chargeWild(l.held) >> 8);
  if (!l.burst) return 256 - depth;
  const int32_t len = chargeBurstMs(l.held);
  return 256 - (int)(depth * (int64_t)(len - l.age) / len);
}

// One burst of a firework volley: when (ms after the start), on which stick (0-based), and what
// it is like. All from the volley's seed, the stamped start, so every stick works out the same.
struct FireBurst {
  int32_t at, life;
  int stick;
  int32_t centre, radius;     // of 65536
  uint8_t col;                // 0 the show's first colour, 1 its second, 2 gold, 3 white
  bool rocket, crackle;
};
inline FireBurst fireBurst(uint32_t seed, int j, int n) {
  using showfx::hash;
  if (n < 1) n = 1;
  const uint32_t h = hash(seed ^ ((uint32_t)j * 2654435761u), 77u), h2 = hash(h, 1013u);
  const uint32_t off = hash(seed, 5u);
  const uint32_t step = (off & 16) || n < 2 ? 1u : (uint32_t)(n - 1);           // across the line one way or the other
  FireBurst b;
  b.at = j == 0 ? 0 : j * 200 + (int32_t)(h % 330u);                            // uneven, and the first one at the tap
  b.stick = (int)(((off & 15) + (uint32_t)j * step + (uint32_t)(j / n)) % (uint32_t)n);
  b.radius = 9000 + (int32_t)((h >> 8) & 0xFF) * 100;                           // a seventh to a half of the stick
  b.centre = 16000 + (int32_t)((h >> 16) & 0xFF) * 140;                         // 0.24 to 0.79 up it
  b.life = 550 + b.radius / 60;
  b.col = (uint8_t)((h >> 24) & 3);
  b.rocket = (h2 & 7) < 3 && b.at >= FIRE_ROCKET_MS;
  b.crackle = ((h2 >> 3) & 3) == 0;
  return b;
}

// The picture of one-shot `kind`, `age` ms after its start, on stick `pos` of `n`. `seed`: the
// stamped start (what makes one firework volley differ from the next). False when it has nothing
// on this stick now.
inline bool heroPrep(int kind, int32_t age, uint32_t seed, int pos, int n, int pixels, const uint8_t A[3], const uint8_t B[3], ShowFrame& f) {
  using namespace showfx;
  f = ShowFrame();
  if (n < 1) n = 1;
  if (pixels < 1) pixels = 1;
  if (age < 0 || age >= heroLength(kind, n)) return false;
  const int p0 = (pos < 1 ? 1 : (pos > n ? n : pos)) - 1;
  f.step24 = 16777216u / (uint32_t)pixels;
  f.scale = 1.0f / 65280.0f;
  static const uint8_t GOLD[3] = {255, 180, 70};
  uint8_t hot[3];
  mix(hot, A, WHITE, 150);
  switch (kind) {
    case HERO_COMET: {
      // the same on every stick at the same moment; only the glitter is each stick's own
      const int32_t TOP = 69000;                                                // the head ends just off the stick
      copy(f.spCol, WHITE);
      f.spT = (uint32_t)age * 786u;                                             // twelve twinkles a second
      f.spSeed = (uint32_t)p0 * 7919u + 5u;
      if (age < COMET_CLIMB_MS) {
        const uint32_t u = (uint32_t)(((uint64_t)age << 16) / COMET_CLIMB_MS);
        const uint32_t e = (u + (uint32_t)(((uint64_t)u * (131072u - u)) >> 16)) >> 1;   // fast off the floor, a little slower at the top
        const int32_t hd = (int32_t)(((uint64_t)e * TOP) >> 16);
        band(f, hd, 2500, 65535, A, 255);
        band(f, hd, 2500, 30000, hot, 255);
        band(f, hd, 3000, 9000, WHITE, 255);
        f.spDensity = 110;
        f.spTop = hd;                                                           // glitter only behind the head
      } else {
        const int32_t g = age - COMET_CLIMB_MS;
        const uint32_t inv = 65536u - (uint32_t)(((uint64_t)g << 16) / COMET_GLOW_MS);
        const uint32_t inv2 = (uint32_t)(((uint64_t)inv * inv) >> 16);
        band(f, TOP, 2500, 65535, A, (int)((inv2 * 255u) >> 16));               // the tail drains away
        band(f, 65536, 3000, 20000, hot, (int)((inv * 255u) >> 16));            // and the head's glow stays at the top
        band(f, 65536, 3000, 8000, WHITE, (int)((inv2 * 255u) >> 16));
        f.spDensity = (uint8_t)((inv * 110u) >> 16);
        if (g < 140) for (int c = 0; c < 3; c++) f.flash[c] = WHITE[c] * (70 * (140 - g) / 140);   // a blink as it lands
      }
    } break;

    case HERO_FIRE: {
      int glitter = 0;
      bool gold = false;
      int32_t lo = 0x7FFFFFFF, hi = -0x7FFFFFFF;                                // where the glitter is: round the bursts
      // the finale first, so it never goes short of bands: every stick, a rocket up and one big burst
      const int32_t fa = age - FIRE_FINALE_MS;
      if (fa >= -FIRE_ROCKET_MS && fa < 0) {
        band(f, (int64_t)32768 * (fa + FIRE_ROCKET_MS) / FIRE_ROCKET_MS, 1200, 9000, GOLD, 230);
      } else if (fa >= 0) {
        const int32_t life = FIRE_MS - FIRE_FINALE_MS;
        const uint32_t q = (uint32_t)(((uint64_t)fa << 16) / life);
        const uint32_t inv = 65536u - q;
        const uint32_t inv2 = (uint32_t)(((uint64_t)inv * inv) >> 16);
        const int32_t r = (int32_t)(((uint64_t)40000u * (65536u - inv2)) >> 16);
        const int lvl = (int)((((inv + inv2) >> 1) * 255u) >> 16);
        uint8_t c1[3], c2[3];
        mix(c1, A, WHITE, 90);
        mix(c2, B, WHITE, 90);
        band(f, 32768 + r, 1500, (r < 22000 ? r : 22000) + 2500, c1, lvl);
        band(f, 32768 - r, (r < 22000 ? r : 22000) + 2500, 1500, c2, lvl);
        if (q < 16384u) {
          const int e = 255 - (int)((q * 255u) / 16384u);
          band(f, 32768, 14000, 14000, WHITE, e);
          for (int c = 0; c < 3; c++) f.flash[c] += WHITE[c] * (e * 3 / 5);
        }
        glitter = (int)((inv * 170u) >> 16);
        gold = true;
        lo = -0x7FFFFFFF; hi = 0x7FFFFFFF;                                      // the whole stick
      }
      for (int j = 0; j < FIRE_BURSTS; j++) {
        const FireBurst b = fireBurst(seed, j, n);
        if (b.stick != p0) continue;
        const int32_t a = age - b.at;
        if (b.rocket && a >= -FIRE_ROCKET_MS && a < 0) {                        // the climb: a short gold streak from the floor
          band(f, (int64_t)b.centre * (a + FIRE_ROCKET_MS) / FIRE_ROCKET_MS, 1200, 7000, GOLD, 200);
          continue;
        }
        const int32_t linger = b.crackle ? 600 : 0;
        if (a < 0 || a >= b.life + linger) continue;
        if (a < b.life) {
          const uint32_t q = (uint32_t)(((uint64_t)a << 16) / b.life);
          const uint32_t inv = 65536u - q;
          const uint32_t inv2 = (uint32_t)(((uint64_t)inv * inv) >> 16);
          const int32_t r = (int32_t)(((uint64_t)(uint32_t)b.radius * (65536u - inv2)) >> 16);
          const int lvl = (int)((((inv + inv2) >> 1) * 255u) >> 16);
          uint8_t c1[3], c2[3];
          if (b.col == 0) mix(c1, A, WHITE, 60);
          else if (b.col == 1) mix(c1, B, WHITE, 60);
          else if (b.col == 2) copy(c1, GOLD);
          else copy(c1, WHITE);
          if (b.radius > 26000) mix(c2, b.col == 1 ? A : B, WHITE, 60); else copy(c2, c1);   // a big one in two colours
          const int32_t tl = (r < 16000 ? r : 16000) + 2000;
          band(f, b.centre + r, 1500, tl, c1, lvl);
          band(f, b.centre - r - (int32_t)((q * 5000u) >> 16), tl, 1500, c2, lvl);   // the lower sparks fall a little
          if (q < 13107u) {                                                     // the burst itself: a white heart, and the stick lifts
            const int e = 255 - (int)((q * 255u) / 13107u);
            const int32_t heart = 2500 + b.radius / 4;
            band(f, b.centre, heart, heart, WHITE, e);
            const int lift = e * (b.radius >> 8) / 520;                         // the bigger the burst, the more
            for (int c = 0; c < 3; c++) f.flash[c] += hot[c] * lift;
          }
          const int g = (int)((inv * (b.crackle ? 150u : 90u)) >> 16);
          if (g > glitter) { glitter = g; gold = b.crackle; }
          if (b.centre - r - 3000 < lo) lo = b.centre - r - 3000;
          if (b.centre + r + 3000 > hi) hi = b.centre + r + 3000;
        } else {                                                                // crackle that hangs on after the burst
          const int g = 60 * (b.life + linger - a) / linger;
          if (g > glitter) { glitter = g; gold = true; }
          if (b.centre - b.radius < lo) lo = b.centre - b.radius;
          if (b.centre + b.radius > hi) hi = b.centre + b.radius;
        }
      }
      if (glitter > 0) {
        f.spDensity = (uint8_t)(glitter > 200 ? 200 : glitter);
        if (gold) mix(f.spCol, GOLD, WHITE, 90); else copy(f.spCol, WHITE);
        f.spT = (uint32_t)age * (gold ? 1180u : 786u);                          // crackle is quicker: eighteen a second
        f.spSeed = (uint32_t)p0 * 7919u + 41u;
        f.spLow = lo; f.spTop = hi;
      }
    } break;

    case HERO_KICK: {
      // the same on every stick: there in the first frame over a third of the stick, at two thirds
      // and still full KICK_BODY_MS on, then dying; gone in KICK_MS
      uint32_t inv = 65536u;
      if (age > KICK_BODY_MS) inv = 65536u - (uint32_t)(((uint64_t)(age - KICK_BODY_MS) << 16) / (KICK_MS - KICK_BODY_MS));
      const uint32_t inv2 = (uint32_t)(((uint64_t)inv * inv) >> 16);
      const uint32_t ui = age >= KICK_BODY_MS ? 0u : 65536u - (uint32_t)(((uint64_t)age << 16) / KICK_BODY_MS);
      const int32_t top = 24000 + (int32_t)(((uint64_t)20000u * (65536u - (uint32_t)(((uint64_t)ui * ui) >> 16))) >> 16);
      const int e = (int)((inv2 * 255u) >> 16);
      uint8_t c[3];
      mix(c, A, WHITE, 70);
      band(f, 0, top, 1, WHITE, e);                                             // white at the floor
      band(f, 0, top * 6 / 5, 1, hot, e);                                       // white-hot round it
      band(f, 0, top * 3 / 2, 1, c, e * 7 / 8);                                 // the colour above, thinning to nothing at the top of the stick
      // a spark flying on off the top
      band(f, top + (age > KICK_BODY_MS ? (int32_t)((int64_t)(age - KICK_BODY_MS) * 60000 / (KICK_MS - KICK_BODY_MS)) : 0), 1500, 8000, hot, e * 9 / 10);
    } break;

    default: return false;
  }
  return f.bands || f.spDensity || f.flash[0] || f.flash[1] || f.flash[2];
}

// The picture of one layer of the charge (chargeLayers) on stick `pos` of `n`.
inline void chargePrep(const ChargeLayer& l, int pos, int n, int pixels, const uint8_t A[3], const uint8_t B[3], ShowFrame& f) {
  using namespace showfx;
  f = ShowFrame();
  if (n < 1) n = 1;
  if (pixels < 1) pixels = 1;
  const int p0 = (pos < 1 ? 1 : (pos > n ? n : pos)) - 1;
  f.step24 = 16777216u / (uint32_t)pixels;
  f.scale = 1.0f / 65280.0f;
  const int full = chargeFull(l.held);                                          // 0..256
  const int wild = chargeWild(l.held);                                          // 0..256, past full
  const int32_t top = chargeTop(l.held);                                        // how high the mass stands
  const int core = 40 + (215 * full * full >> 16);                              // the white heat at the floor
  uint8_t hot[3], body[3];
  mix(hot, A, WHITE, 150);
  mix(body, A, WHITE, full * 100 >> 8);                                         // the fuller, the paler
  copy(f.spCol, WHITE);
  f.spSeed = (uint32_t)p0 * 7919u + 97u;
  if (!l.burst) {
    // held: a mass at the foot of the stick. Its level, its sparkle and how fast it churns all
    // grow with the hold; its height hardly does.
    const int64_t a = l.age < CHARGE_FULL_MS ? l.age : CHARGE_FULL_MS;
    // twinkles a second go from 5 to 24; the phase is that summed over the hold, 65536 a twinkle
    uint64_t phase = (uint64_t)(a * 5 * 65536 / 1000 + a * a * 19 * 65536 / (2 * (int64_t)CHARGE_FULL_MS * 1000));
    int lvl = 60 + (150 * full >> 8);
    if (l.age > CHARGE_FULL_MS) {                                               // full: it shudders, and overloads
      const int64_t over = l.age - CHARGE_FULL_MS, o = over < CHARGE_WILD_MS ? over : CHARGE_WILD_MS;
      // from 24 twinkles a second to 60 over the overload, and on at 60
      phase += (uint64_t)(over * 24 * 65536 / 1000 + o * o * 36 * 65536 / (2 * (int64_t)CHARGE_WILD_MS * 1000) + (over - o) * 36 * 65536 / 1000);
      lvl = 170 + (tri((uint32_t)(phase / 5)) * (60 + (25 * wild >> 8)) >> 8);  // five times a second at full, twelve when wild
      const int fl = wild * tri((uint32_t)(phase / 3)) >> 8;                    // and the whole stick flickers with it
      for (int c = 0; c < 3; c++) f.flash[c] += hot[c] * (fl * 64 >> 8);
    }
    f.fill = true;
    f.fillTop = top;
    dim(f.fillCol, body, lvl);
    band(f, 0, top, 1, WHITE, core);                                            // white at the floor, fading up the mass
    band(f, top, 1500, top / 3 + 1500, hot, 100 + (155 * full >> 8));           // its edge
    // the churn: two lumps of light sloshing through the mass, each stick's its own, 0.6 to 3 times a second
    const uint32_t ph1 = (uint32_t)(phase * 31 / 256), ph2 = (uint32_t)(phase * 47 / 256) + (uint32_t)p0 * 20000u + 9000u;
    // (kept inside the mass, so its top edge is the same on every stick)
    const int32_t w1 = top / 3, w2 = top / 4;
    band(f, w1 + ((int64_t)(top - 2 * w1) * tri(ph1 + (uint32_t)p0 * 13000u) >> 8), w1, w1, hot, 60 + (170 * full >> 8));
    band(f, top - w2 - ((int64_t)(top - 2 * w2) * tri(ph2) >> 8), w2, w2, WHITE, 40 + (150 * full >> 8));
    // bolts leap off the top of the mass and fly up the stick: none at first, one after two seconds,
    // four when it overloads, and quicker all the time
    if (full > 80) {
      const int bl = (full - 80) * 255 / 176;
      const int bolts = 1 + (full >= 200) + (wild > 50) + (wild > 150);
      for (int k = 0; k < bolts; k++) {
        const uint32_t fr = ((uint32_t)(phase * (uint64_t)(40 + 9 * k) / 256) + (uint32_t)p0 * 17000u + (uint32_t)k * 23000u) & 0xFFFFu;
        band(f, top + (int64_t)(74000 - top) * fr / 65536, 1200, 5000 + (4000 * wild >> 8), (k & 1) ? WHITE : hot, (int)((uint32_t)bl * (65536u - fr / 2) >> 16));
      }
    }
    f.spDensity = (uint8_t)(40 + (180 * full >> 8) + (30 * wild >> 8));
    f.spT = (uint32_t)phase;
    f.spTop = top;                                                              // sparkle only in the mass
    return;
  }
  // let go: what was stored shoots up the stick. The longer it was held the more there is of it:
  // more fronts one behind the other, a flash that reaches white at a full charge, thunder after
  // it when it had overloaded, and glitter over the whole stick.
  const int32_t len = chargeBurstMs(l.held);
  const uint32_t q = (uint32_t)(((uint64_t)l.age << 16) / len);
  const uint32_t inv = 65536u - q;
  const uint32_t inv2 = (uint32_t)(((uint64_t)inv * inv) >> 16);
  const uint32_t inv4 = (uint32_t)(((uint64_t)inv2 * inv2) >> 16);
  const int32_t reach = chargeReach(l.held);
  const int32_t r = (int32_t)(((uint64_t)(uint32_t)reach * (65536u - inv2)) >> 16);   // fast off the mass, slowing
  uint8_t c1[3], c2[3];
  mix(c1, A, WHITE, 100);
  mix(c2, B, WHITE, 60);
  const int waves = 2 + (full >= 150) + (full >= 256) + (wild * 4 >> 8);        // 2 for a tap, 4 at full, 8 overloaded
  const int32_t gap = 90;                                                       // ms between them
  for (int w = 0; w < waves; w++) {
    const int32_t aw = l.age - w * gap, lw = len - w * gap;
    if (aw < 0 || lw <= 0) continue;
    const uint32_t qw = (uint32_t)(((uint64_t)aw << 16) / lw);
    const uint32_t iw = 65536u - qw, iw2 = (uint32_t)(((uint64_t)iw * iw) >> 16);
    int32_t rw = (int32_t)(((uint64_t)(uint32_t)reach * (65536u - iw2)) >> 16);
    if (w == 1 && waves == 2) rw = rw * 5 / 8;                                  // a small charge: its second front stays lower
    const int lv = (int)((((iw + iw2) >> 1) * (uint32_t)(120 + (135 * full >> 8))) >> 16);
    const int32_t tl = (rw < 30000 ? rw : 30000) + 3000;
    band(f, top + rw, 1500, w ? tl / 2 : tl, (w % 3 == 2 && wild) ? WHITE : ((w & 1) ? c2 : c1), w ? lv * 3 / 4 : lv);
  }
  // the flash: nothing for a tap, the whole stick white for a full charge, gone in 300 ms
  int e = 0;
  if (l.age < 300) { const int32_t d = 300 - l.age; e = (int)((int64_t)d * d * 255 / 90000) * (full * full >> 8) >> 8; }
  // thunder: up to five more claps, 170 ms apart, each weaker
  const int claps = wild * 5 >> 8;
  for (int k = 1; k <= claps; k++) {
    const int32_t ac = l.age - 300 - (k - 1) * 170;
    if (ac >= 0 && ac < 140) { const int ce = (int)((140 - ac) * (230 - 30 * k) / 140); if (ce > e) e = ce; }
  }
  if (e > 0) for (int c = 0; c < 3; c++) f.flash[c] += hot[c] * e;
  f.fill = true;                                                                // what is left of the mass goes quickly
  f.fillTop = top;
  dim(f.fillCol, body, (int)(((uint32_t)(60 + (150 * full >> 8)) * inv4) >> 16));
  band(f, 0, top > 65535 ? 65535 : top, 1, WHITE, (int)(((uint32_t)core * inv4) >> 16));
  int dens = 40 + (140 * full >> 8) + (60 * wild >> 8);
  f.spDensity = (uint8_t)(((uint32_t)dens * inv) >> 16);
  f.spT = (uint32_t)l.age * 786u;
  f.spTop = wild ? 0x7FFFFFFF : top + r + 2000;                                 // glitter from the floor up to the front
}

// The storm, in two layers: 0 the white glitter and the falling sparks, 1 the gold glitter.
// `beat`: the song's beat, 1024 a beat, or NO_BEAT.
inline void stormPrep(const HoldNow& x, int layer, int32_t beat, int pos, int n, int pixels, ShowFrame& f) {
  using namespace showfx;
  f = ShowFrame();
  if (n < 1) n = 1;
  if (pixels < 1) pixels = 1;
  const int p0 = (pos < 1 ? 1 : (pos > n ? n : pos)) - 1;
  f.step24 = 16777216u / (uint32_t)pixels;
  f.scale = 1.0f / 65280.0f;
  const int lvl = holdLevel(x, STORM_IN_MS, STORM_OUT_MS);
  // held on, it grows from a shower to a tempest over six seconds, 0..256
  const int32_t up = x.age < x.held ? x.age : x.held;
  const int fz = up <= 1500 ? 0 : (up >= 7500 ? 256 : (int)((up - 1500) * 256 / 6000));
  int swell = 256;                                                              // thicker on the beat, thinning to the next
  if (beat != NO_BEAT) { const int32_t fr = 1024 - (beat & 1023); swell = 150 + (int)((106 * fr * fr) >> 20); }
  if (layer == 0) {
    copy(f.spCol, WHITE);
    f.spDensity = (uint8_t)(((36 * lvl * swell) >> 16) * (256 + 3 * fz) >> 8);
    f.spT = (uint32_t)x.age * 655u;                                             // ten twinkles a second
    f.spSeed = (uint32_t)p0 * 7919u + 211u;
    uint8_t spark[3];
    mix(spark, HERO_GOLD, WHITE, 110);
    const int sparks = 3 + (fz * 5 >> 8);                                       // three sparks falling down the stick, each at its own pace; eight in a tempest
    for (int k = 0; k < sparks; k++) {
      const int32_t period = (k < 3 ? 620 + 170 * k : 240 + 45 * k) + (int32_t)(hash((uint32_t)p0, (uint32_t)k) % 120u);
      const int32_t phase = (int32_t)(((uint32_t)x.age + hash((uint32_t)p0, (uint32_t)k + 9u) % (uint32_t)period) % (uint32_t)period);
      band(f, 72000 - (int64_t)phase * 80000 / period, 6000, 1200, spark, 220 * lvl >> 8);
    }
    if (fz > 0) {                                                               // lightning, the same on every stick, more often as it grows
      const uint32_t slot = (uint32_t)x.age / 70u;
      if ((int)(hash(slot, 77u) & 255u) < (fz * 56 >> 8)) {
        const int le = (int)(70 - (uint32_t)x.age % 70u) * 200 / 70 * lvl >> 8;
        for (int c = 0; c < 3; c++) f.flash[c] += WHITE[c] * le;
      }
    }
  } else {
    copy(f.spCol, HERO_GOLD);
    f.spDensity = (uint8_t)(((26 * lvl * swell) >> 16) * (256 + 3 * fz) >> 8);
    f.spT = (uint32_t)x.age * 1050u + 30000u;                                   // sixteen a second
    f.spSeed = (uint32_t)p0 * 7919u + 977u;
  }
}

// Which side of the bike stick `pos` of `n` is on: 0 the first half of the line, 1 the second.
inline int heroSide(int pos, int n) {
  if (n < 1) n = 1;
  const int p0 = (pos < 1 ? 1 : (pos > n ? n : pos)) - 1;
  return p0 * 2 >= n ? 1 : 0;
}
// The beat the sides go by: the song's, or SIDES_BEAT_MS from the hold's start. 1024 a beat.
inline int32_t sidesBeat(const HoldNow& x, int32_t beat) {
  if (beat != NO_BEAT) return beat;
  // after two seconds it gathers speed like a train, to three times as fast eight seconds on
  int64_t t = x.age;
  const int64_t e = t <= 2000 ? 0 : t - 2000;
  t += e <= 8000 ? e * e / 8000 : 8000 + (e - 8000) * 2;
  return (int32_t)(t * 1024 / SIDES_BEAT_MS);
}
// The sides: on even beats side 0 is hit, on odd beats side 1.
inline void sidesPrep(const HoldNow& x, int32_t beat, int pos, int n, int pixels, const uint8_t A[3], const uint8_t B[3], ShowFrame& f) {
  using namespace showfx;
  f = ShowFrame();
  if (pixels < 1) pixels = 1;
  f.step24 = 16777216u / (uint32_t)pixels;
  f.scale = 1.0f / 65280.0f;
  const int lvl = holdLevel(x, SIDES_IN_MS, SIDES_OUT_MS);
  const int32_t bq = sidesBeat(x, beat);
  const int32_t fr = bq & 1023;
  const int side = heroSide(pos, n);
  const uint8_t* C = side ? B : A;
  if ((int)((bq >> 10) & 1) == side) {
    // this side's beat: a hit from the floor that fills its sticks and dies over the beat
    const int32_t inv = 1024 - fr;
    const int lv = (int)((inv * inv) >> 12) * lvl >> 8;                         // 0..256
    uint8_t hotC[3], front[3];
    mix(hotC, C, WHITE, 80);
    mix(front, C, WHITE, 140);
    f.fill = true;
    f.fillTop = 0x7FFFFFFF;
    dim(f.fillCol, C, 110 * lv >> 8);
    band(f, 0, 65535, 1, hotC, 255 * lv >> 8);                                  // brightest at the floor
    if (fr < 340) band(f, (int64_t)fr * 70000 / 340, 1500, 14000, front, 230 * lvl >> 8);   // and a front up the stick in a third of a beat
  } else if (fr >= 512) {
    // the half beat: a small echo low on the resting side
    const int32_t inv = 1024 - fr;
    band(f, 0, 20000, 1, C, (int)((170 * ((inv * inv) >> 10) * lvl) >> 16));
  }
}

// The blackout's return, `past` ms after it let go: a front in the show's colour riding the edge of
// the returning show and on off the top, a second behind it, and glitter that is soon gone.
inline void blackPrep(int32_t past, int pos, int n, int pixels, const uint8_t A[3], const uint8_t B[3], ShowFrame& f) {
  using namespace showfx;
  f = ShowFrame();
  if (n < 1) n = 1;
  if (pixels < 1) pixels = 1;
  const int p0 = (pos < 1 ? 1 : (pos > n ? n : pos)) - 1;
  f.step24 = 16777216u / (uint32_t)pixels;
  f.scale = 1.0f / 65280.0f;
  if (past < 0 || past >= BLACK_BURST_MS) return;
  const int env = 256 - (int)(past * 256 / BLACK_BURST_MS);
  uint8_t c1[3], c2[3];
  mix(c1, A, WHITE, 60);
  mix(c2, B, WHITE, 40);
  band(f, (int64_t)past * 65536 / BLACK_OUT_MS, 1500, 18000, c1, 255 * env >> 8);
  band(f, (int64_t)past * 65536 / (BLACK_OUT_MS * 2), 1500, 12000, c2, 200 * env >> 8);
  copy(f.spCol, WHITE);
  f.spDensity = (uint8_t)(90 * env >> 8);
  f.spT = (uint32_t)past * 786u;
  f.spSeed = (uint32_t)p0 * 7919u + 389u;
  f.spTop = (int32_t)((int64_t)past * 65536 / BLACK_OUT_MS);                    // glitter only where the show is back
}

PARADE_HOT void heroAdd(const ShowFrame& f, int pixels, float* out) {
  float px[3];
  for (int j = 0; j < pixels; j++) {
    showPixel(f, j, pixels, px);
    out[j * 3] += px[0]; out[j * 3 + 1] += px[1]; out[j * 3 + 2] += px[2];
  }
}

// Draws the heroes of `h` at `clock` over `out` (pixels * 3 values 0..1, as painted so far) for
// stick `pos` of `n`. A and B: the colours they take (the show's, or the scene's). Returns false
// and leaves `out` alone when none is running. *keep: the share of what was under them that stays.
// `beat`: where the playing song is, 1024 a beat (beatQ), or NO_BEAT when none plays.
inline bool heroPaint(const HeroState& h, uint32_t clock, int pos, int n, int pixels, const uint8_t A[3], const uint8_t B[3], float* out, float* keep = nullptr,
                      int32_t beat = NO_BEAT) {
  if (pixels < 1) return false;
  int under = 256;
  bool any = false;
  for (int k = 0; k < HERO_COUNT; k++) {
    if (HEROES[k].hold) continue;
    for (int i = 0; i < HERO_SLOTS; i++) {
      if (!h.shot[k][i].live) continue;
      const int32_t age = (int32_t)(clock - h.shot[k][i].start);
      const int32_t len = heroLength(k, n);
      if (age < 0 || age >= len) continue;
      any = true;
      const int kp = heroKeep(k, age, len);
      if (kp < under) under = kp;
    }
  }
  ChargeLayer layers[2];
  const int charge = chargeLayers(h, clock, layers);
  for (int i = 0; i < charge; i++) {
    const int kp = chargeKeep(layers[i]);
    if (kp < under) under = kp;
  }
  const HoldNow storm = holdNow(h, HERO_STORM, clock), sides = holdNow(h, HERO_SIDES, clock), black = holdNow(h, HERO_BLACK, clock);
  const bool stormOn = storm.on && storm.past < STORM_OUT_MS;                    // the storm leaves the show as it is
  const bool sidesOn = sides.on && sides.past < SIDES_OUT_MS;
  const bool blackOn = black.on && black.past < BLACK_BURST_MS;
  if (sidesOn) {                                                                // the show steps back to 45 % for the sides
    const int kp = 256 - (140 * holdLevel(sides, SIDES_IN_MS, SIDES_OUT_MS) >> 8);
    if (kp < under) under = kp;
  }
  const int32_t line = blackOn ? blackLine(black) : 0x7FFFFFFF;
  const int blind = blindLevel(h, clock);
  if (keep) *keep = under / 256.0f * (line >= 65536 ? 1.0f : line / 65536.0f);
  if (!any && !charge && !stormOn && !sidesOn && !blackOn && blind <= 0) return false;
  if (under < 256) {
    const float kf = under / 256.0f;
    for (int i = 0; i < pixels * 3; i++) out[i] *= kf;
  }
  if (line < 65536) {                                                           // the blackout cuts the show, and only the show
    int from = (int)(((int64_t)line * pixels + 32767) / 65536);
    if (from < 0) from = 0;
    for (int i = from * 3; i < pixels * 3; i++) out[i] = 0;
  }
  ShowFrame f;
  for (int k = 0; k < HERO_COUNT; k++) {
    if (HEROES[k].hold) continue;
    for (int i = 0; i < HERO_SLOTS; i++) {
      const HeroState::Shot& s = h.shot[k][i];
      if (!s.live) continue;
      if (k == HERO_KICK) {                                                     // one kick at a time: the newest that has begun
        const HeroState::Shot& o = h.shot[k][1 - i];
        if (o.live && (int32_t)(clock - o.start) >= 0 && (int32_t)(o.start - s.start) > 0) continue;
      }
      if (!heroPrep(k, (int32_t)(clock - s.start), s.start, pos, n, pixels, A, B, f)) continue;
      heroAdd(f, pixels, out);
    }
  }
  for (int i = 0; i < charge; i++) {
    chargePrep(layers[i], pos, n, pixels, A, B, f);
    heroAdd(f, pixels, out);
  }
  if (sidesOn) {
    sidesPrep(sides, beat, pos, n, pixels, A, B, f);
    heroAdd(f, pixels, out);
  }
  if (blackOn && black.past >= 0) {
    blackPrep(black.past, pos, n, pixels, A, B, f);
    heroAdd(f, pixels, out);
  }
  if (stormOn) {
    for (int layer = 0; layer < 2; layer++) {
      stormPrep(storm, layer, beat, pos, n, pixels, f);
      heroAdd(f, pixels, out);
    }
  }
  if (blind > 0) {
    const float v = blind / 256.0f;
    const float r = showfx::WHITE[0] / 255.0f * v, g = showfx::WHITE[1] / 255.0f * v, b = showfx::WHITE[2] / 255.0f * v;
    for (int j = 0; j < pixels; j++) { out[j * 3] += r; out[j * 3 + 1] += g; out[j * 3 + 2] += b; }
  }
  return true;
}

}  // namespace parade
