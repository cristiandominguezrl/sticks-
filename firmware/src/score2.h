// score2: a song's show drawn the way the Composer draws it, by the stick itself.
//
// A baked song ("pack", made by tools/score2/compile.mjs and s2pack.py from the song's analysis)
// holds what a Composer score reads and what it is made of:
//   curves   level curves of the music already run through the score's followers (bass, pads,
//            voice, hats), one byte a step
//   tracks   the drum hits and notes the score answers, each a time and a strength
//   keys     slow ramps and fades as straight pieces
//   scenes   one for each section of the song, each a list of layers; plus master layers over all
// A layer is a shape up the stick (a fill from the floor, a band, the voice, points, sparkle,
// haze), times up to two modifiers that give one number per stick (a hit on a drum, a sweep across
// the line, the sticks nearest the middle), in a colour (one colour, or the song's palette up the
// stick), at a level. Layers add; a mask layer dims what is under it.
//
// render() works one stick's frame out from (pack, song time, the stick's place in the line): no
// state is carried from frame to frame, so every stick draws its part of one picture and a seek or
// a late start gives the same picture. Whole numbers throughout, tables for exp and sqrt; the only
// floating point is the haze's 33 control points a frame.
//
// Speed (0.9.14-bike-10). On the stick this file is the busiest code there is, so:
//   - what runs once a pixel or once a layer is compiled into internal RAM (S2_HOT) with its small
//     helpers inlined (S2_INL): code in flash goes through a small cache that the pack's own data
//     also needs, and a call a pixel costs more than the work it does
//   - the tables and the palette in use are in RAM, not read from flash a pixel at a time
//   - nothing in a pixel loop calls the 64-bit division of the library; where a division is left
//     it is one or two 32-bit ones with the same result (ratio16, recip32)
//   - block shapes step over the blocks that are dark instead of asking every pixel
//   - where a search through a track, a key list or the bar lines ended last time is remembered
//     (Work), and looked at first: the answer is checked against the pack, so it is the same answer
// The picture is the one test/score2/score2_ref.h draws (this file as it was in bike-9, kept as
// the plain version), value for value: test/score2 compares the two on every song.
//
// No hardware in this file. tools/score2/s2_host.cpp and test/score2 run it on a computer;
// src/paradeplay.cpp is the glue to the strip. The tables (score2_*.inc) are written by
// tools/score2/s2pack.py --tables.
#pragma once
#include <stdint.h>
#include <string.h>

// S2_FLOOR: a build's own choice, off (0) unless the build sets it. In thousandths of full light:
// while a song plays no pixel is darker than this much of one of the song's palette colours, so a
// stick never reads as switched off in a quiet stretch. 8 is one or two steps of the LED's 255.
#ifndef S2_FLOOR
#define S2_FLOOR 0
#endif
// S2_BUDGET_US: when working the pictures out takes longer than this a frame, on average over a
// whole second, the pictures are drawn with less in them for a while (see Load below).
#ifndef S2_BUDGET_US
#define S2_BUDGET_US 8000
#endif

// S2_COUNT(what): a hook for counting the work of a frame (s2_host bench). Nothing on a stick.
#ifndef S2_COUNT
#define S2_COUNT(what)
#endif

// S2_HOT: a function of the pixel loops, in internal RAM on the stick and compiled for speed
// (the build is for size). Not inline there: see STICKS_HOT in src/compose.h. S2_INL: a helper
// that becomes part of the function that uses it. S2_RAM: a table kept in RAM.
// S2_FLASH: the pixel loops stay in flash with the rest of the firmware (still compiled for speed).
// For a firmware that has the player for stored songs but no room for it in internal RAM.
#if defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_ESP32)
#include <esp_attr.h>
#if defined(S2_FLASH) && S2_FLASH
#define S2_HOT static __attribute__((noinline, optimize("O2")))
#else
#define S2_HOT static __attribute__((noinline, optimize("O2"))) IRAM_ATTR
#endif
#define S2_INL static inline __attribute__((always_inline))
#define S2_RAM DRAM_ATTR
#else
#define S2_HOT inline
#define S2_INL inline
#define S2_RAM
#endif

namespace score2 {

// ---------- the pack ----------

enum Shape : uint8_t { FILL = 0, BAND, FULL, VOICE, POINTS, SPARKLE, NOISE, COLLAPSE, SCALAR, BLOCKS, ROWS, SLATS, SPARKS, BLOB, STREAK, TWINKLE, MARKS };
enum Blend : uint8_t { ADD = 0, MASK = 1, OVER = 2, BLEND_BITS = 3 };
// More about a layer, in the bits of `blend` above the blend itself (a pack without them is a pack
// as it always was):
//   LF_EDGE  a BAND shows only its two edges, a FILL only its surface, each a ring `soft` wide
//   LF_DOTS  only every other part of the strip is lit, by the stick's own winding: stripes up a
//            stick whose turns are near a whole number of LEDs, rings of one turn on any other
//   LF_ROW   heights are true heights in the row's band (the pack's H_ROW0 and H_ROWLEN, in mm
//            above the floor), not shares of the stick's own strip: sticks of different builds
//            then show one level line between them. Needs a stick that knows its own body
//            (Work::botMm, lenMm); one that does not draws the layer on its own strip.
//   LF_TWINK a MARKS layer's blocks and spans are not solid: each LED in them swells and fades on a
//            clock of its own, `soft` ms a turn, a share of the LEDs (the mark's cool byte / 255) in
//            each turn. Never a flash. (Such a layer has no hot colour and draws no rings.)
enum LayerFlag : uint8_t { LF_EDGE = 4, LF_DOTS = 8, LF_ROW = 16, LF_TWINK = 32, LF_BITS = 60 };
enum ColorMode : uint8_t { SOLID = 0, PAL_Y = 1, PAL_T = 2, PAL_X = 3 };
// Modifiers, and (from PRG_FLIPS on) the programs a SLATS layer turns and slides its blocks by.
enum ModKind : uint8_t { MOD_NONE = 0, MOD_HIT, MOD_RIPPLE, MOD_SWEEP, MOD_INOUT, MOD_SLAM, MOD_VAL, PRG_FLIPS, PRG_SPIN, PRG_WAVE };
enum Sticks : uint8_t { ST_ALL = 0, ST_ONE, ST_CYCLE, ST_BOUNCE, ST_ALTERNATE };
// VAL_CENTRE: the curve is read later the further the stick stands from the middle of the line
// (lagX ms at the ends), not from one end to the other.
enum ValFlag : uint8_t { VAL_MUL = 1, VAL_REVERSE = 2, VAL_CENTRE = 4 };

struct Scene { int32_t from, end, gate; int16_t level; uint16_t first, count, mask; };                    // 20 bytes; mask: a modifier + 1 over the whole scene, 0: none
struct Layer {                                                                                           // 40 bytes
  uint8_t shape, blend, colorMode, colorIdx;
  int16_t level, p0, p1, p2, mod0, mod1;   // vals (-1: none); mods (-1: none)
  int16_t palOff, palScale;                // PAL_Y: place in the palette = off + height * scale, 4096 = 1
  int32_t soft, a, b, c, d;                // per shape, see draw()
};
struct Val { int32_t base, gain; int16_t keys, lagX; int8_t curve; uint8_t flags; int16_t taper; };       // 16 bytes; taper: the value times (1 + taper * how far from the middle), 4096 = 1
struct Mod { uint8_t kind, mode; int16_t track; int32_t a, b, c; uint32_t seed; int16_t val, pad; };       // 24 bytes
struct KeyList { uint32_t first, count; };
struct Key { int32_t t, v; };              // v: 65536 = 1
struct Curve { uint32_t off, count; int32_t startMs; uint16_t hopMs, pad; };
struct Track { uint32_t off, offXY, count; };   // events: time << 8 | strength, in time order; xy: two bytes an event (POINTS), or a Mark an event (MARKS)
// A mark: one event of a MARKS layer, drawn on the sticks it names and nowhere else.
//   sticks   bit k: stick k of the line the song was written for (H_STICKS of them)
//   ya, yb   heights, 4096 = 1: the two ends of a block; where a ring starts and ends its way;
//            for a pair or a span, how far from the middle it starts and ends
//   life     ms it lasts; hold: 16 ms steps (see the envelopes); tilt: 1/1024 of a height at the
//            ends of the line, up at the right when positive (blocks only)
//   kind     bits 0-1 the shape, 2-3 how it moves from ya to yb, 4-5 how it fades
//   cool     4 ms steps from the layer's hot colour to its own (0: its own from the start)
struct Mark { uint16_t sticks; int16_t ya, yb; uint16_t life; uint8_t hold; int8_t tilt; uint8_t kind, cool; };   // 12 bytes
enum MarkShape : uint8_t { MK_BLOCK = 0, MK_RING = 1, MK_PAIR = 2, MK_SPAN = 3 };          // pair: two rings either side of the middle; span: lit between them
enum MarkMove : uint8_t { MV_LINEAR = 0, MV_SQUARE = 1, MV_SMOOTH = 2 };
enum MarkFade : uint8_t { FD_LINEAR = 0, FD_EXP = 1, FD_HOLD = 2, FD_HALF = 3 };            // exp: time constant hold; hold: full for hold, then linear; half: to half by the end
// A baked block program: `count` frames, each one byte for every block of every stick (stick
// after stick, floor block first), with the time each frame starts. lerp: values move smoothly
// from a frame to the next; otherwise a frame holds until the next. CELL_BITS: every block is on
// or off, and a frame is one bit a block.
struct CellTrack { uint32_t offTimes, offData, count; uint16_t cells; uint8_t n, flags; };                 // 16 bytes
enum CellFlag : uint8_t { CELL_LERP = 1, CELL_BITS = 2 };
// Baked particles (fireworks), in the order they start.
struct PartTrack { uint32_t off, count; int32_t maxLife; };
struct Part { int32_t t0; uint16_t life, apex; int16_t v; uint8_t stick, flags; uint32_t flick; };          // 16 bytes
enum PartFlag : uint8_t { PART_ROCKET = 1, PART_SIDE = 2 };
struct Pal { uint32_t off, count; };            // an extra palette: count entries of r, g, b

const uint32_t MAGIC = 0x31423253;   // "S2B1"
const uint32_t MAGIC2 = 0x32423253;  // "S2B2": the header also has H_ROW0 and H_ROWLEN
enum Head { H_MAGIC = 0, H_DURATION, H_KNEE, H_SCENES, H_OFF_SCENES, H_LAYERS, H_OFF_LAYERS, H_MASTER, H_VALS, H_OFF_VALS,
            H_MODS, H_OFF_MODS, H_KEYLISTS, H_OFF_KEYLISTS, H_OFF_KEYS, H_CURVES, H_OFF_CURVES, H_TRACKS, H_OFF_TRACKS,
            H_BARS, H_OFF_BARS, H_OFF_PALETTE, H_OFF_PALETTE_FROM, H_HANDOVER_MS, H_COLORS, H_OFF_COLORS, H_SIZE,
            H_BEATS, H_OFF_BEATS, H_PALETTES, H_OFF_PALETTES, H_CELLS, H_OFF_CELLS, H_PARTS, H_OFF_PARTS, H_STICKS, H_WORDS1,
            H_ROW0 = H_WORDS1, H_ROWLEN, H_WORDS };   // a "S2B1" header ends at H_WORDS1

struct Pack {
  const uint8_t* p = nullptr;
  // The song played before this one, when the player knows it: its palette (that pack's
  // palette()). This song's colours start there and move to its own over handoverMs(). Takes
  // the place of a palette baked into the pack (compile.mjs --after).
  const uint16_t* cameFrom = nullptr;
  uint32_t h(int i) const { uint32_t v; memcpy(&v, p + 4 * i, 4); return v; }
  bool ok() const { return p && (h(H_MAGIC) == MAGIC || h(H_MAGIC) == MAGIC2); }
  template <class T> const T* at(int offWord) const { return (const T*)(p + h(offWord)); }
  const Scene* scenes() const { return at<Scene>(H_OFF_SCENES); }
  const Layer* layers() const { return at<Layer>(H_OFF_LAYERS); }
  const Val* vals() const { return at<Val>(H_OFF_VALS); }
  const Mod* mods() const { return at<Mod>(H_OFF_MODS); }
  const KeyList* keyLists() const { return at<KeyList>(H_OFF_KEYLISTS); }
  const Key* keys() const { return at<Key>(H_OFF_KEYS); }
  const Curve* curves() const { return at<Curve>(H_OFF_CURVES); }
  const Track* tracks() const { return at<Track>(H_OFF_TRACKS); }
  const int32_t* bars() const { return at<int32_t>(H_OFF_BARS); }
  const uint16_t* palette() const { return at<uint16_t>(H_OFF_PALETTE); }
  const uint16_t* paletteFrom() const { return cameFrom ? cameFrom : (h(H_OFF_PALETTE_FROM) ? at<uint16_t>(H_OFF_PALETTE_FROM) : nullptr); }
  int32_t handoverMs() const { return (int32_t)h(H_HANDOVER_MS); }
  const uint16_t* colors() const { return at<uint16_t>(H_OFF_COLORS); }   // r, g, b, role
  const int32_t* beats() const { return at<int32_t>(H_OFF_BEATS); }
  const Pal* palettes() const { return at<Pal>(H_OFF_PALETTES); }           // palette n (from 1) is palettes()[n - 1]
  const CellTrack* cellTracks() const { return at<CellTrack>(H_OFF_CELLS); }
  const PartTrack* partTracks() const { return at<PartTrack>(H_OFF_PARTS); }
};

// Where a pack's tables are: read from its header once a picture, so the pixel loops do not go
// back to the header (in flash) for every table they touch.
struct View {
  const uint8_t* p;
  const Scene* scenes; const Layer* layers; const Val* vals; const Mod* mods; const KeyList* keyLists; const Key* keys;
  const Curve* curves; const Track* tracks; const int32_t* bars; const int32_t* beats; const uint16_t* colors;
  const Pal* palettes; const CellTrack* cellTracks; const PartTrack* partTracks;
  int32_t nScenes, nLayers, nMaster, nBars, nBeats, knee, duration;
  int32_t baked, row0, rowLen;   // the line the song was written for; the row's band in mm (0: none)
};
// (Pack's own readers are ordinary functions, in flash on the stick: render() reads the header
// with this one, which is part of it.)
S2_INL uint32_t headAt(const uint8_t* p, int i) { uint32_t v; memcpy(&v, p + 4 * i, 4); return v; }
S2_INL void viewOf(const uint8_t* p, View* v) {
  v->p = p;
  v->scenes = (const Scene*)(p + headAt(p, H_OFF_SCENES)); v->layers = (const Layer*)(p + headAt(p, H_OFF_LAYERS));
  v->vals = (const Val*)(p + headAt(p, H_OFF_VALS)); v->mods = (const Mod*)(p + headAt(p, H_OFF_MODS));
  v->keyLists = (const KeyList*)(p + headAt(p, H_OFF_KEYLISTS)); v->keys = (const Key*)(p + headAt(p, H_OFF_KEYS));
  v->curves = (const Curve*)(p + headAt(p, H_OFF_CURVES)); v->tracks = (const Track*)(p + headAt(p, H_OFF_TRACKS));
  v->bars = (const int32_t*)(p + headAt(p, H_OFF_BARS)); v->beats = (const int32_t*)(p + headAt(p, H_OFF_BEATS));
  v->colors = (const uint16_t*)(p + headAt(p, H_OFF_COLORS)); v->palettes = (const Pal*)(p + headAt(p, H_OFF_PALETTES));
  v->cellTracks = (const CellTrack*)(p + headAt(p, H_OFF_CELLS)); v->partTracks = (const PartTrack*)(p + headAt(p, H_OFF_PARTS));
  v->nScenes = (int32_t)headAt(p, H_SCENES); v->nLayers = (int32_t)headAt(p, H_LAYERS); v->nMaster = (int32_t)headAt(p, H_MASTER);
  v->nBars = (int32_t)headAt(p, H_BARS); v->nBeats = (int32_t)headAt(p, H_BEATS); v->knee = (int32_t)headAt(p, H_KNEE);
  v->duration = (int32_t)headAt(p, H_DURATION);
  v->baked = (int32_t)headAt(p, H_STICKS);
  const bool two = headAt(p, H_MAGIC) == MAGIC2;
  v->row0 = two ? (int32_t)headAt(p, H_ROW0) : 0; v->rowLen = two ? (int32_t)headAt(p, H_ROWLEN) : 0;
}

// ---------- small maths ----------

const int32_t ONE = 65536;

// The Composer's hash (engine/noise.js), so sparkles, the haze and "one stick at random" fall
// where they fall there.
S2_INL uint32_t hashInt(uint32_t a, uint32_t b = 0, uint32_t c = 0, uint32_t d = 0) {
  uint32_t h = (a * 0x27d4eb2du) ^ (b * 0x165667b1u);
  h = ((h ^ (h >> 15)) * 0x2c1b3c6du) ^ (c * 0x9e3779b1u);
  h = ((h ^ (h >> 12)) * 0x297a2d39u) ^ (d * 0x85ebca77u);
  h = (h ^ (h >> 15)) * 0x2c1b3c6du;
  h ^= h >> 13;
  return h;
}

// exp(-u) for u = 0, 1/32 ... 8, 65536 = 1 (made by s2pack.py --tables)
static const uint16_t EXPN[257] S2_RAM = {
#include "score2_expn.inc"
};
// exp(-u), u with 65536 = 1; 0 from u = 8 on.
S2_INL int32_t expn(int64_t u) {
  if (u <= 0) return ONE;
  if (u >= 8 * (int64_t)ONE) return 0;
  const int32_t v = (int32_t)u;
  const int32_t i = v >> 11, f = v & 2047;
  const int32_t a = i == 0 ? ONE : EXPN[i], b = EXPN[i + 1];
  return a + (((b - a) * f) >> 11);
}
// exp(-q * q) for a distance q (65536 = 1) however large: one 32-bit multiply.
S2_INL int32_t gauss(int64_t q) {
  const int32_t c = q > 1048576 ? 1048576 : (q < -1048576 ? -1048576 : (int32_t)q);   // from 16 on it is 0 either way
  return expn(((int64_t)c * c) >> 16);
}

// cos of a turn: phase 0..65535 is once round. Out: -32768..32768. (table: s2pack.py --tables)
static const int16_t COSQ[257] S2_RAM = {
#include "score2_cos.inc"
};
S2_INL int32_t cosTurn(uint32_t phase) {
  phase &= 0xFFFF;
  const int32_t i = (int32_t)(phase >> 8), f = (int32_t)(phase & 255);
  const int32_t a = COSQ[i], b = COSQ[i + 1];
  return (a + (((b - a) * f) >> 8)) * 2;
}
// r ^ 1.4 for r = 0..1 (65536 = 1): how a firework spark fades
static const uint16_t POW14[65] S2_RAM = {
#include "score2_pow14.inc"
};
S2_INL int32_t pow14(int32_t r) {
  if (r <= 0) return 0;
  if (r >= ONE) return ONE;
  const int32_t i = r >> 10, f = r & 1023;
  const int32_t a = POW14[i], b = i == 63 ? ONE : POW14[i + 1];
  return a + (((b - a) * f) >> 10);
}

S2_INL int32_t clampi(int64_t v, int32_t lo, int32_t hi) { return v < lo ? lo : (v > hi ? hi : (int32_t)v); }

// a * 65536 / b, rounded toward zero as the 64-bit division rounds it. On the stick that division
// is a library call of a microsecond or more and a 32-bit one is an instruction: for numbers under
// 2^24 (every age, height and length a picture has) it is worked out in one or two of those, by
// long division in two steps of eight bits.
S2_INL int64_t ratio16(int64_t a, int32_t b) {
  if (b > 0 && b < (1 << 24) && a > -(1 << 24) && a < (1 << 24)) {
    const uint32_t m = (uint32_t)(a < 0 ? -a : a), ub = (uint32_t)b;
    if (m < 32768u) { const uint32_t q = (m << 16) / ub; return a < 0 ? -(int64_t)q : (int64_t)q; }
    const uint32_t q1 = (m << 8) / ub, r1 = (m << 8) - q1 * ub;
    const int64_t q = ((int64_t)q1 << 8) + (int64_t)((r1 << 8) / ub);
    return a < 0 ? -q : q;
  }
  return (a << 16) / b;
}
// 2^32 / x for x > 0, by a 32-bit division: (2^32 - 1) / x, one more when x divides 2^32.
S2_INL int64_t recip32(int32_t x) {
  const uint32_t ux = (uint32_t)x;
  const int64_t q = (int64_t)(0xFFFFFFFFu / ux);
  return (ux & (ux - 1)) == 0 ? q + 1 : q;
}

// The engine's soft edge: 1 inside (d <= 0), 0 from `soft` outside on, a smooth step between.
S2_INL int32_t inside(int64_t d, int32_t soft) {
  if (d <= 0) return ONE;
  if (soft <= 0 || d >= soft) return 0;
  // one division a pixel, and only on an edge: 32-bit when the edge is narrower than the stick
  const uint64_t u = (uint64_t)ONE - (soft < ONE ? (uint64_t)(((uint32_t)d << 16) / (uint32_t)soft) : (uint64_t)ratio16(d, soft));
  const uint64_t u2 = (u * u) >> 16;
  return (int32_t)((u2 * (3 * (uint64_t)ONE - 2 * u)) >> 16);
}

// ---------- one frame of one stick ----------

// What a picture may leave out when it takes too long to work out (Load, below).
enum Skip : uint32_t {
  SKIP_HAZE = 1,   // the haze layers: the faintest thing in a picture
  SKIP_HALF = 2,   // every second pixel worked out, each shown on two LEDs
};

// What render() needs to keep: the light sums of one stick, the palettes in RAM, and where it last
// found things in the pack. The last two never change a picture: the palettes are copies, and a
// remembered place is only where a search looks first (what it finds there is checked against the
// pack, and the search is done in full when it does not fit).
//
// The copies are told apart by the pack's address: a caller that puts other bytes at the same
// address (the tests do; a stick's packs are in flash) calls forget() first.
const int HINT_TRACKS = 16, HINT_KEYS = 48, HINT_CELLS = 16, HINT_PARTS = 8;
struct Work {
  int32_t* acc = nullptr;        // pixels * 3, given by the caller
  uint16_t* field = nullptr;     // pixels, given by the caller (songs with fireworks need it)
  uint32_t skip = 0;             // Skip bits
  int32_t floor = S2_FLOOR;      // thousandths of full light no pixel goes under while the song plays
  // The stick's own body, for layers placed by true height (LF_ROW) and dotted ones (LF_DOTS):
  // where its first LED is above the floor and how much of the stick its strip covers, in mm
  // (lenMm 0: not known), and its winding (turn16: 65536 / LEDs a turn; 0: stripes of five).
  int32_t botMm = 0, lenMm = 0;
  uint32_t turn16 = 0;
  uint16_t lut[256 * 3];         // the palette of this frame while the song before is still in it
  // render()'s own
  const uint8_t* of = nullptr;   // the pack own[] is a copy of
  const uint16_t* ofFrom = nullptr;   // and the palette was[] is a copy of
  uint16_t own[256 * 3], was[256 * 3];
  int32_t barAt = 0, beatAt = 0, partAt[HINT_PARTS];
  int16_t trackAt[HINT_TRACKS], keyAt[HINT_KEYS], cellAt[HINT_CELLS];
  void forget() { of = nullptr; ofFrom = nullptr; }
};

struct Frame {
  View v;
  Work* w;
  int32_t t;
  int stick, sticks, pixels;     // this stick's place 0..sticks-1, and its LEDs
  int32_t x;                     // the same across the line, 0..65536
  uint32_t step24, half24;       // a pixel's height and half of it, 2^24 = the stick (or, by true height, the row's band)
  int32_t ya;                    // the height of the strip's foot, 65536 = 1 (0 on the stick's own strip)
  int64_t ppu;                   // pixels in a height of 1, times 65536
  uint32_t ownStep; int64_t ownPpu;                    // the stick's own strip
  uint32_t rowStep; int32_t rowYa; int64_t rowPpu;     // by true height (rowStep 0: not known, the own strip is used)
  int32_t cd;                    // how far from the middle of the line, 0..65536, in whole sticks
  int bi, bd;                    // its place in the line the song was written for, and its sticks from that line's middle
  int32_t bx;                    // the same place, -65536 (left end) .. 65536 (right end)
  uint32_t turn16;               // the winding (Work::turn16)
  int32_t* acc;                  // pixels * 3: r, g, b of light, 1 << 20 = full (more is allowed)
  const uint16_t* lut;           // the palette in use, 256 * 3, in RAM
  const uint16_t* was;           // the palette of the song before, in RAM (null: none)
  int32_t mixFrom;               // how much of the song before is still in the colours, 0..65536
  int64_t bar, beat;             // bars and beats at t, 65536 each
  uint16_t* field;               // pixels: one layer's own picture while it is put together (fireworks)
  uint32_t skip;                 // Skip bits: what this picture leaves out
};
S2_INL int32_t yOf(const Frame& f, int j) { return (int32_t)(((uint32_t)j * f.step24 + f.half24) >> 8) + f.ya; }
// Heights on the stick's own strip, or by true height in the row's band.
S2_INL void space(Frame& f, bool row) {
  if (row && f.rowStep) { f.step24 = f.rowStep; f.ya = f.rowYa; f.ppu = f.rowPpu; }
  else { f.step24 = f.ownStep; f.ya = 0; f.ppu = f.ownPpu; }
  f.half24 = f.step24 >> 1;
}
// Whether LED j is one of the lit ones of a dotted layer.
S2_INL bool dotAt(const Frame& f, int j) { return f.turn16 ? ((((uint32_t)j * f.turn16) >> 16) & 1u) == 0 : (uint32_t)j % 5u < 2u; }
// The pixels a span of heights [lo, hi) covers.
S2_INL void span(const Frame& f, int64_t lo, int64_t hi, int* j0, int* j1) {
  int64_t a = ((lo - f.ya) * f.ppu) >> 32, b = (((hi - f.ya) * f.ppu) >> 32) + 1;
  *j0 = (int)(a < 0 ? 0 : (a > f.pixels ? f.pixels : a));
  *j1 = (int)(b < 0 ? 0 : (b > f.pixels ? f.pixels : b));
}
// The same with room to spare (64 of 65536 in height and a pixel each end), for loops that test
// every pixel themselves and only want to skip the ones that cannot pass.
S2_INL void around(const Frame& f, int64_t lo, int64_t hi, int* j0, int* j1) {
  span(f, lo - 64, hi + 64, j0, j1);
  if (*j0 > 0) (*j0)--;
  if (*j1 < f.pixels) (*j1)++;
}

// ---------- reading the pack ----------

S2_INL int32_t keysAt(const Frame& f, int list, int32_t t) {
  const KeyList& L = f.v.keyLists[list];
  const Key* k = f.v.keys + L.first;
  if (L.count == 0) return 0;
  if (t <= k[0].t) return k[0].v;
  if (t >= k[L.count - 1].t) return k[L.count - 1].v;
  // k[lo].t <= t < k[lo + 1].t: where it was last time, the piece after it, or a search
  uint32_t lo = list < HINT_KEYS ? (uint32_t)(uint16_t)f.w->keyAt[list] : 0xFFFFu;
  if (!(lo + 1 < L.count && k[lo].t <= t && t < k[lo + 1].t)) {
    if (lo + 2 < L.count && k[lo + 1].t <= t && t < k[lo + 2].t) lo++;
    else {
      uint32_t hi = L.count - 1;
      lo = 0;
      while (hi - lo > 1) { const uint32_t mid = (lo + hi) >> 1; if (k[mid].t <= t) lo = mid; else hi = mid; }
    }
    if (list < HINT_KEYS && lo < 32768u) f.w->keyAt[list] = (int16_t)lo;
  }
  const int32_t span = k[lo + 1].t - k[lo].t, dv = k[lo + 1].v - k[lo].v, dt = t - k[lo].t;
  const int64_t rise = (int64_t)dv * dt;
  if (span > 0 && rise > -2147483647 && rise < 2147483647) return k[lo].v + (int32_t)rise / span;   // fits 32 bits, as nearly every ramp does
  return k[lo].v + (int32_t)(rise / (span > 0 ? span : 1));
}

// A curve at time t, 0..65536, straight between its steps (as the Composer reads its curves).
S2_INL int32_t curveAt(const Frame& f, int ci, int32_t t) {
  const Curve& c = f.v.curves[ci];
  if (c.count == 0) return 0;
  const uint8_t* d = f.v.p + c.off;
  const int32_t rel = t - c.startMs;
  if (rel <= 0) return d[0] * 257 + (d[0] >> 7);
  const uint32_t i = (uint32_t)rel / c.hopMs;
  if (i >= c.count - 1) return d[c.count - 1] * 257 + (d[c.count - 1] >> 7);
  const int32_t fr = (int32_t)((uint32_t)rel - i * c.hopMs);
  const int32_t v = d[i] * (int32_t)c.hopMs + ((int32_t)d[i + 1] - (int32_t)d[i]) * fr;   // byte * hop, 0 .. 255 * hop
  if (c.hopMs <= 256) return (int32_t)(((uint32_t)v * 65536u) / (255u * c.hopMs));       // fits 32 bits
  return (int32_t)(((int64_t)v * 65536) / (255 * (int32_t)c.hopMs));
}

// A val at the frame's time for its stick: its keys or its constant, with its curve added in
// (base + gain * curve) or multiplied in. The curve is read later the further along the line the
// stick is (lagX ms for the whole line), from the other end when reversed.
S2_HOT int32_t valAt(const Frame& f, int vi) {
  if (vi < 0) return 0;
  const Val& v = f.v.vals[vi];
  int32_t out = v.keys >= 0 ? keysAt(f, v.keys, f.t) : v.base;
  if (v.curve >= 0) {
    const int32_t xx = (v.flags & VAL_CENTRE) ? f.cd : ((v.flags & VAL_REVERSE) ? ONE - f.x : f.x);
    const int32_t c = curveAt(f, v.curve, f.t - (int32_t)(((int64_t)v.lagX * xx) >> 16));
    const int32_t gc = (int32_t)(((int64_t)v.gain * c) >> 16);
    out = (v.flags & VAL_MUL) ? (int32_t)(((int64_t)out * gc) >> 16) : out + gc;
  }
  if (v.taper) out = (int32_t)(((int64_t)out * (4096 + (((int64_t)v.taper * f.cd) >> 16))) >> 12);
  return out;
}

S2_INL int32_t eventTime(const uint8_t* d, int32_t i) { uint32_t e; memcpy(&e, d + 4 * i, 4); return (int32_t)(e >> 8); }
// The newest event of track ti at or before the frame's time: its index, or -1. A track is asked
// by several layers a frame and its answer moves on by an event now and then: where it was is
// looked at first.
S2_INL int32_t lastEvent(const Frame& f, int ti) {
  const Track& tr = f.v.tracks[ti];
  const uint8_t* d = f.v.p + tr.off;
  const int32_t n = (int32_t)tr.count, t = f.t;
  const bool kept = ti >= 0 && ti < HINT_TRACKS;
  if (kept) {
    int32_t i = f.w->trackAt[ti];
    if (i >= -1 && i < n) {
      for (int step = 0; step < 2; step++) {   // as it was, or one further on
        if (i >= 0 && eventTime(d, i) > t) break;
        if (i + 1 >= n || eventTime(d, i + 1) > t) { if (step && i < 32768) f.w->trackAt[ti] = (int16_t)i; return i; }
        i++;
      }
    }
  }
  int32_t lo = -1, hi = n;                       // event[lo].t <= t < event[hi].t
  while (hi - lo > 1) {
    const int32_t mid = (lo + hi) >> 1;
    if (eventTime(d, mid) <= t) lo = mid; else hi = mid;
  }
  if (kept && lo < 32768) f.w->trackAt[ti] = (int16_t)lo;
  return lo;
}
S2_INL void eventAt(const Frame& f, const Track& tr, int32_t i, int32_t* t, int32_t* strength) {
  uint32_t e; memcpy(&e, f.v.p + tr.off + 4 * i, 4);
  *t = (int32_t)(e >> 8);
  *strength = (int32_t)(e & 255) * 257;          // 0..65535
}

// Bars (or beats) as a number at time t, 65536 a bar, 0 at the first bar line; the nearest bar
// carries on before the first and after the last. *at: the bar it was in last time.
S2_INL int64_t gridAt(const int32_t* g, int32_t n, int32_t t, int32_t* at) {
  if (n < 2) return 0;
  if (t < g[0]) return ((int64_t)(t - g[0]) << 16) / (g[1] - g[0]);
  if (t >= g[n - 1]) return ((int64_t)(n - 1) << 16) + ((int64_t)(t - g[n - 1]) << 16) / (g[n - 1] - g[n - 2]);
  int32_t lo = *at;
  if (!(lo >= 0 && lo < n - 1 && g[lo] <= t && t < g[lo + 1])) {
    if (lo >= 0 && lo < n - 2 && g[lo + 1] <= t && t < g[lo + 2]) lo++;
    else {
      int32_t hi = n - 1;
      lo = 0;
      while (hi - lo > 1) { const int32_t mid = (lo + hi) >> 1; if (g[mid] <= t) lo = mid; else hi = mid; }
    }
    *at = lo;
  }
  return ((int64_t)lo << 16) + ratio16(t - g[lo], g[lo + 1] - g[lo]);
}

// What a modifier makes of this stick: 0..65536 (more for a strong hit is not possible: strengths
// are at most 1).
S2_HOT int32_t modAmp(const Frame& f, int mi, int32_t gate) {
  if (mi < 0) return ONE;
  const Mod& m = f.v.mods[mi];
  const int S = f.sticks;
  switch (m.kind) {
    case MOD_HIT: case MOD_RIPPLE: {
      const Track& tr = f.v.tracks[m.track];
      const int32_t decay = m.a > 0 ? m.a : 1, life = decay * 6;
      int32_t best = 0;
      int n = 0;
      for (int32_t i = lastEvent(f, m.track); i >= 0 && n < 48; i--, n++) {
        int32_t at, k;
        eventAt(f, tr, i, &at, &k);
        const int32_t age = f.t - at;
        if (age >= life || at < gate) break;
        int32_t e;
        if (m.kind == MOD_RIPPLE) {
          // a front leaving the middle of the line: b line widths a second, c wide
          e = expn(ratio16(age, decay));
          int64_t front;
          if (m.b >= 0 && age >= 0 && age < (1 << 21)) front = (int64_t)(m.b / 1000) * age + (int32_t)((uint32_t)(m.b % 1000) * (uint32_t)age / 1000u);   // m.b * age / 1000
          else front = ((int64_t)m.b * age) / 1000;
          int64_t d = (f.x > 32768 ? f.x - 32768 : 32768 - f.x) - front;
          d = ratio16(d, m.c > 0 ? m.c : 1);
          e = (int32_t)(((int64_t)e * gauss(d)) >> 16);
        } else {
          // whose hit it is comes first: three of four are another stick's
          bool mine = true;
          switch (m.mode) {
            case ST_ONE: mine = (int)(((uint64_t)hashInt((uint32_t)i, m.seed, 31) * (uint32_t)S) >> 32) == f.stick; break;
            case ST_CYCLE: mine = i % S == f.stick; break;
            case ST_BOUNCE: {
              if (S == 1) break;
              const int r = 2 * S - 2, q = i % r;
              mine = (q < S ? q : r - q) == f.stick;
            } break;
            case ST_ALTERNATE: mine = ((f.stick + i) & 1) == 0; break;
            default: break;
          }
          if (!mine) continue;
          e = expn(ratio16(age, decay));
        }
        e = (int32_t)(((int64_t)e * k) >> 16);
        if (e > best) best = e;
      }
      return best;
    }
    case MOD_SWEEP: {
      // a bar of light crossing the line once every `a` bars (mode 0) or `a` times a bar (mode 1)
      const int32_t per = m.a > 0 ? m.a : 1;
      const int64_t q = m.mode != 0 ? f.bar * per : (f.bar >= 0 && f.bar < 0x7FFFFFFF ? (int64_t)((int32_t)f.bar / per) : f.bar / per);
      const int32_t pos = (int32_t)(q & 0xFFFF);
      const int64_t ctr = -(m.b / 2) - m.c + (((int64_t)pos * (ONE + m.b + 2 * (int64_t)m.c)) >> 16);
      const int64_t d = (f.x > ctr ? f.x - ctr : ctr - f.x) - m.b / 2;
      return inside(d, m.c);
    }
    case MOD_SLAM: {
      // full for a ms after the newest trigger, gone b ms later; mode ST_ALTERNATE: on every other
      // stick, the two halves swapping at each trigger
      const Track& tr = f.v.tracks[m.track];
      const int32_t i = lastEvent(f, m.track);
      if (i < 0) return 0;
      int32_t at, k;
      eventAt(f, tr, i, &at, &k);
      const int32_t age = f.t - at;
      if (age > m.a + m.b || (age > m.a && m.b <= 0)) return 0;
      if (m.mode == ST_ALTERNATE && ((f.stick + i + m.c) & 1)) return 0;
      if (k >= 65535) k = ONE;
      if (age <= m.a) return k;
      const int32_t left = m.a + m.b - age;
      return m.b < 32768 && left >= 0 ? (k * left) / m.b : (int32_t)(((int64_t)k * left) / m.b);
    }
    case MOD_VAL: {
      const int32_t v = valAt(f, m.val);
      return v < 0 ? 0 : v;
    }
    case MOD_INOUT: {
      // the sticks within p of the middle of the line
      const int32_t p = valAt(f, m.val);
      const int64_t d = S == 1 ? 0 : 2 * (int64_t)(f.x > 32768 ? f.x - 32768 : 32768 - f.x);
      return inside(d - (((int64_t)p * (ONE + m.c)) >> 16) + m.c, m.c);
    }
    default: return ONE;
  }
}

// One layer's colour: a function of height for PAL_Y, one colour otherwise.
struct Ink {
  bool along, over;
  int32_t off, scale;            // PAL_Y: 65536 = 1, and 4096 = 1
  uint16_t rgb[3];
  const uint16_t* lut;
  uint32_t last;                 // entries in lut, less one
};
// Adds weight w (65536 = 1) times amp (4096 = 1) of the ink to pixel j.
S2_INL void put(const Frame& f, const Ink& k, int j, int32_t y, uint32_t w, uint32_t amp) {
  S2_COUNT(puts);
  if (w > 65536u) w = 65536u;
  uint32_t W = (w * amp) >> 16;                  // 65536 * 32767 fits 32 bits
  if (!W) return;
  if (W > 32767) W = 32767;
  const uint16_t* c = k.rgb;
  if (k.along) {
    // the place in the palette: height (under 65536) times a 16-bit scale fits 32 bits
    int32_t u = k.off + ((y * k.scale) >> 12);
    u = u < 0 ? 0 : (u > ONE ? ONE : u);
    c = k.lut + (((uint32_t)u * k.last + 32768u) >> 16) * 3;
  }
  int32_t* a = f.acc + j * 3;
  if (k.over) {
    // "over": the layer's colour takes the place of what is there, as far as its weight goes
    if (W > 4096) W = 4096;
    for (int q = 0; q < 3; q++) a[q] += (int32_t)((((int64_t)c[q] << 4) - a[q]) * (int32_t)W >> 12);
    return;
  }
  a[0] += (int32_t)(((uint32_t)c[0] * W) >> 8); a[1] += (int32_t)(((uint32_t)c[1] * W) >> 8); a[2] += (int32_t)(((uint32_t)c[2] * W) >> 8);
}

// A block program's value for block k of this stick at the frame's time, 0..65536.
struct Cells { const uint8_t* a; const uint8_t* b; int32_t mix; int first; bool bits; };   // b and mix: the frame it moves toward (lerp)
S2_INL int32_t cellTime(const uint8_t* times, int32_t i) { int32_t tm; memcpy(&tm, times + 4 * i, 4); return tm; }
S2_INL bool cellsAt(const Frame& f, int ci, Cells* out) {
  const CellTrack& ct = f.v.cellTracks[ci];
  if (ct.count == 0) return false;
  const uint8_t* times = f.v.p + ct.offTimes;
  const int32_t n = (int32_t)ct.count, t = f.t;
  const bool kept = ci >= 0 && ci < HINT_CELLS;
  const int32_t was = kept ? f.w->cellAt[ci] : -2;
  int32_t lo = was;
  bool found = false;
  if (lo >= -1 && lo < n) {
    for (int step = 0; step < 2 && !found; step++) {   // the frame it was in, or the next
      if (lo >= 0 && cellTime(times, lo) > t) break;
      if (lo + 1 >= n || cellTime(times, lo + 1) > t) found = true; else lo++;
    }
  }
  if (!found) {
    int32_t hi = n;
    lo = -1;
    while (hi - lo > 1) { const int32_t mid = (lo + hi) >> 1; if (cellTime(times, mid) <= t) lo = mid; else hi = mid; }
  }
  if (kept && lo != was && lo < 32768) f.w->cellAt[ci] = (int16_t)lo;
  if (lo < 0) return false;
  const int sticks = ct.cells / ct.n, s = f.stick < sticks ? f.stick : sticks - 1;
  const uint8_t* data = f.v.p + ct.offData;
  out->bits = (ct.flags & CELL_BITS) != 0;
  out->first = s * ct.n;
  const uint32_t size = out->bits ? (ct.cells + 7u) / 8u : ct.cells;
  out->a = data + (uint32_t)lo * size;
  out->b = nullptr; out->mix = 0;
  if ((ct.flags & CELL_LERP) && lo + 1 < n) {
    const int32_t t0 = cellTime(times, lo), t1 = cellTime(times, lo + 1);
    out->b = data + (uint32_t)(lo + 1) * size;
    out->mix = t1 > t0 ? (int32_t)ratio16(t - t0, t1 - t0) : 0;
  }
  return true;
}
S2_INL int32_t cellValue(const Cells& c, int k) {
  const int i = c.first + k;
  if (c.bits) return ((c.a[i >> 3] >> (i & 7)) & 1) ? ONE : 0;
  const int32_t a = c.a[i] * 257 + (c.a[i] >> 7);
  if (!c.b) return a;
  const int32_t b = c.b[i] * 257 + (c.b[i] >> 7);
  return a + (int32_t)(((int64_t)(b - a) * c.mix) >> 16);
}
// Lit from the floor (0), the top (1) or the middle (2) up to u blocks: how much of block k of n.
S2_INL int32_t rowValue(int32_t u, int k, int n, int from) {
  const int d = from == 1 ? n - 1 - k : (from == 2 ? (k < n / 2 ? n / 2 - 1 - k : k - n / 2) : k);
  const int32_t r = u - (d << 16);
  return r >= ONE ? ONE : (r > 0 ? r : 0);
}
// Which of nb blocks pixel j is in, and the first pixel after j in a later block than k: a block
// that is dark is stepped over in one go. (About where the next block starts, then exactly.)
S2_INL int blockOf(const Frame& f, int nb, int j) {
  const int k = (int)(((uint32_t)yOf(f, j) * (uint32_t)nb) >> 16);
  return k > nb - 1 ? nb - 1 : k;
}
S2_INL int blockEnd(const Frame& f, int nb, int k, int j) {
  const int n = f.pixels;
  if (k >= nb - 1) return n;
  int e = (int)(((uint32_t)(k + 1) * (uint32_t)n) / (uint32_t)nb);
  if (e <= j) e = j + 1;
  if (e > n) e = n;
  while (e > j + 1 && blockOf(f, nb, e - 1) > k) e--;
  while (e < n && blockOf(f, nb, e) <= k) e++;
  return e;
}
// A firework dot on the layer's own picture: brightness b at pixel j, 0.45 b on the pixels beside it.
S2_INL void dot(const Frame& f, int32_t y, int32_t b, int* lo, int* hi) {
  if (y < 0 || b <= 0) return;
  const int j = (int)(((int64_t)y * f.pixels) >> 16);
  if (j >= f.pixels) return;
  if (b > 65535) b = 65535;
  const uint16_t side = (uint16_t)((b * 29491) >> 16);
  if (b > f.field[j]) f.field[j] = (uint16_t)b;
  if (j + 1 < f.pixels && side > f.field[j + 1]) f.field[j + 1] = side;
  if (j > 0 && side > f.field[j - 1]) f.field[j - 1] = side;
  if (j - 1 < *lo) *lo = j > 0 ? j - 1 : 0;
  if (j + 2 > *hi) *hi = j + 2 < f.pixels ? j + 2 : f.pixels;
}

// The haze: the Composer's drifting value noise (two octaves), worked out at 33 heights of the
// stick and joined by straight lines. Out: 0..65536 at each of the 33.
// One LED's twinkle at time t, as light (65536 = full): see LF_TWINK. period in ms, thr the share
// of LEDs lit in a turn (2^32 = all).
S2_INL uint32_t twinkAt(uint32_t i, int32_t t, uint32_t period, uint32_t thr, uint32_t seed) {
  const uint32_t x = (uint32_t)(t > 0 ? t : 0) + (uint32_t)(((uint64_t)hashInt(i, seed, 11) * period) >> 32);
  const uint32_t k = x / period, r = x - k * period;
  if (hashInt(i, k, seed, 13) >= thr) return 0;
  const uint32_t u = (r << 16) / period;                                   // period under 65536 ms
  const uint32_t e = (uint32_t)(((uint64_t)u * (65536u - u)) >> 14);       // 4u(1-u)
  const uint32_t e2 = (uint32_t)(((uint64_t)e * e) >> 16);
  return (uint32_t)(((uint64_t)e2 * e2) >> 16);
}
S2_INL float lattice(int32_t x, int32_t y, int32_t z, uint32_t seed) { return hashInt((uint32_t)x, (uint32_t)y, (uint32_t)z, seed) * (1.0f / 4294967296.0f); }
S2_INL float vnoise3(float x, float y, float z, uint32_t seed) {
  const float fx = __builtin_floorf(x), fy = __builtin_floorf(y), fz = __builtin_floorf(z);
  const int32_t xi = (int32_t)fx, yi = (int32_t)fy, zi = (int32_t)fz;
  const float xf = x - fx, yf = y - fy, zf = z - fz;
  const float u = xf * xf * xf * (xf * (xf * 6 - 15) + 10), v = yf * yf * yf * (yf * (yf * 6 - 15) + 10), w = zf * zf * zf * (zf * (zf * 6 - 15) + 10);
  const float a000 = lattice(xi, yi, zi, seed), a100 = lattice(xi + 1, yi, zi, seed), a010 = lattice(xi, yi + 1, zi, seed), a110 = lattice(xi + 1, yi + 1, zi, seed);
  const float a001 = lattice(xi, yi, zi + 1, seed), a101 = lattice(xi + 1, yi, zi + 1, seed), a011 = lattice(xi, yi + 1, zi + 1, seed), a111 = lattice(xi + 1, yi + 1, zi + 1, seed);
  const float x00 = a000 + (a100 - a000) * u, x10 = a010 + (a110 - a010) * u, x01 = a001 + (a101 - a001) * u, x11 = a011 + (a111 - a011) * u;
  const float y0 = x00 + (x10 - x00) * v, y1 = x01 + (x11 - x01) * v;
  return y0 + (y1 - y0) * w;
}
S2_HOT void hazeColumn(const Frame& f, const Layer& L, int32_t out[33]) {
  const float ts = f.t / 1000.0f, sp = L.b / 65536.0f, dy = L.c / 65536.0f, k = L.d / 65536.0f;
  const float X = (f.x / 65536.0f) * 2 + 17.3f, z = ts * sp;
  for (int i = 0; i < 33; i++) {
    S2_COUNT(haze);
    const float Y = (i / 32.0f) * 2 + dy * ts + 5.1f;
    const float n = (vnoise3(X, Y, z, (uint32_t)L.a) + 0.5f * vnoise3(X * 2.03f, Y * 2.03f, z * 2.03f, (uint32_t)L.a + 7919u)) * (1.0f / 1.5f);
    const float v = 0.5f + (n - 0.5f) * 2 * k;
    out[i] = v <= 0 ? 0 : (v >= 1 ? ONE : (int32_t)(v * 65536.0f));
  }
}

// Draws layer L at `amp` (4096 = 1: its level, the scene's level and its modifiers together).
S2_HOT void draw(const Frame& f, const Layer& L, uint32_t amp, int32_t gate) {
  const int n = f.pixels;
  (void)gate;
  if ((L.blend & BLEND_BITS) == MASK) {
    // a mask multiplies what is there: m at each pixel, 65536 = leave it
    if (L.shape == SCALAR) {
      const int32_t m = clampi(valAt(f, L.p0), 0, ONE);
      if (m >= ONE) return;
      for (int i = 0; i < n * 3; i++) if (f.acc[i]) f.acc[i] = (int32_t)(((int64_t)f.acc[i] * m) >> 16);
    } else if (L.shape == COLLAPSE) {
      // the light drains to the floor over b ms from time a, then stays dark
      const int32_t age = f.t - L.a;
      if (age < 0) return;
      if (age >= L.b) { memset(f.acc, 0, sizeof(int32_t) * n * 3); return; }
      const int64_t q = ratio16(age, L.b);
      const int32_t top = ONE - (int32_t)((q * q) >> 16);
      for (int j = 0; j < n; j++) {
        const int32_t m = inside(yOf(f, j) - top, 2621);
        if (m >= ONE) continue;
        int32_t* a = f.acc + j * 3;
        a[0] = (int32_t)(((int64_t)a[0] * m) >> 16); a[1] = (int32_t)(((int64_t)a[1] * m) >> 16); a[2] = (int32_t)(((int64_t)a[2] * m) >> 16);
      }
    }
    return;
  }
  if (!amp) return;
  Ink ink;
  ink.along = L.colorMode == PAL_Y;
  ink.over = (L.blend & BLEND_BITS) == OVER;
  const bool dots = (L.blend & LF_DOTS) != 0;
  ink.lut = f.lut;
  ink.last = 255;
  ink.off = (int32_t)L.palOff << 4;
  ink.scale = L.palScale;
  ink.rgb[0] = ink.rgb[1] = ink.rgb[2] = 0;
  if ((L.colorMode == PAL_Y || L.colorMode == PAL_X) && L.colorIdx > 0) {
    const Pal& pl = f.v.palettes[L.colorIdx - 1];
    ink.lut = (const uint16_t*)(f.v.p + pl.off);
    ink.last = pl.count - 1;
  }
  if (L.colorMode == PAL_X) {
    const uint16_t* e = ink.lut + (((uint32_t)f.x * ink.last + 32768u) >> 16) * 3;
    for (int k = 0; k < 3; k++) ink.rgb[k] = e[k];
  } else if (L.colorMode == SOLID) {
    const uint16_t* c = f.v.colors + L.colorIdx * 4;
    for (int k = 0; k < 3; k++) ink.rgb[k] = c[k];
    if (f.mixFrom > 0 && f.was && c[3] < 256) {
      // the song before is still in the colours: its palette at this colour's place in ours
      const uint16_t* was = f.was + c[3] * 3;
      for (int k = 0; k < 3; k++) ink.rgb[k] = (uint16_t)(c[k] + (((int32_t)was[k] - (int32_t)c[k]) * (int64_t)f.mixFrom >> 16));
    }
  } else if (L.colorMode == PAL_T) {
    const int32_t u = clampi(valAt(f, L.p2), 0, ONE);
    const uint16_t* e = f.lut + (((uint32_t)u * 255u + 32768u) >> 16) * 3;
    for (int k = 0; k < 3; k++) ink.rgb[k] = e[k];
  }

  switch (L.shape) {
    case FILL: {
      // lit from the floor (a = 1: from the top) to height p0, with an edge `soft` wide
      const int32_t h = valAt(f, L.p0);
      if ((L.blend & LF_BITS) && h <= L.b) break;                                // a flagged fill shows nothing at or under height b
      if (L.blend & LF_EDGE) {
        // only its surface: one ring `soft` wide at height p0
        if (L.soft <= 0) break;
        const int64_t inv = recip32(L.soft), reach = 3 * (int64_t)L.soft;
        int j0, j1;
        span(f, (int64_t)h - reach, (int64_t)h + reach, &j0, &j1);
        for (int j = j0; j < j1; j++) {
          const int32_t y = yOf(f, j);
          put(f, ink, j, y, (uint32_t)gauss(((((int64_t)(y - h) * inv) >> 16) * 92682) >> 16), amp);
        }
        break;
      }
      const int64_t e = (((int64_t)h * (ONE + L.soft)) >> 16) - L.soft;
      int j = 0;
      if (L.a) { int j1; around(f, (int64_t)ONE - e - L.soft, ONE, &j, &j1); }   // from the top: the pixels under the edge are not asked
      for (; j < n; j++) {
        const int32_t y = yOf(f, j);
        const int64_t d = (L.a ? ONE - y : y) - e;
        if (d >= L.soft) { if (L.a) continue; else break; }
        if (dots && !dotAt(f, j)) continue;
        put(f, ink, j, y, (uint32_t)inside(d, L.soft), amp);
      }
    } break;
    case BAND: {
      const int32_t yc = valAt(f, L.p0), hw = valAt(f, L.p1) / 2;
      int j0, j1;
      if (L.blend & LF_EDGE) {
        // its two edges only, each a ring `soft` wide; nothing while it has no width
        if (hw <= 0 || L.soft <= 0) break;
        const int64_t inv = recip32(L.soft), reach = 3 * (int64_t)L.soft;
        span(f, (int64_t)yc - hw - reach, (int64_t)yc + hw + reach, &j0, &j1);
        for (int j = j0; j < j1; j++) {
          const int32_t y = yOf(f, j);
          const int64_t d = (y > yc ? y - yc : yc - y) - hw;
          if (d > reach || d < -reach) { if (d < 0 && y < yc) { int a, b; span(f, (int64_t)yc + hw - reach, (int64_t)yc + hw + reach, &a, &b); if (a > j + 1) j = a - 1; } continue; }
          put(f, ink, j, y, (uint32_t)gauss((((d * inv) >> 16) * 92682) >> 16), amp);   // a ring's level is exp(-q q); its light the square
        }
        break;
      }
      if (dots && hw <= 0) break;
      span(f, (int64_t)yc - hw - L.soft, (int64_t)yc + hw + L.soft, &j0, &j1);
      for (int j = j0; j < j1; j++) {
        const int32_t y = yOf(f, j);
        const int64_t d = (y > yc ? y - yc : yc - y) - hw;
        if (dots && !dotAt(f, j)) continue;
        put(f, ink, j, y, (uint32_t)inside(d, L.soft), amp);
      }
    } break;
    case FULL:
      for (int j = 0; j < n; j++) put(f, ink, j, yOf(f, j), ONE, amp);
      break;
    case VOICE: {
      // a soft band at height p0 whose size and brightness are the vocal level p1 (a = how much it widens)
      const int32_t raw = valAt(f, L.p1);
      const int32_t v = (int32_t)ratio16(raw - 7864, 57672);                     // (level - 0.12) / 0.88
      if (v <= 0) break;
      const int32_t y0 = valAt(f, L.p0);
      const int32_t sigma = 3277 + (int32_t)(((int64_t)L.a * v) >> 16);          // 0.05 + size * v
      const int64_t inv = sigma > 0 ? recip32(sigma) : ((int64_t)1 << 32) / sigma;   // one division a frame, none a pixel
      int j0, j1;
      span(f, (int64_t)y0 - 3 * (int64_t)sigma, (int64_t)y0 + 3 * (int64_t)sigma, &j0, &j1);
      for (int j = j0; j < j1; j++) {
        const int32_t y = yOf(f, j);
        const int64_t q = ((int64_t)(y - y0) * inv) >> 16;
        const uint32_t w = (uint32_t)(((int64_t)v * gauss(q)) >> 16);
        put(f, ink, j, y, w, amp);
      }
    } break;
    case POINTS: {
      // notes as points of light: each at its own place across the line and up the stick, fading (b ms)
      const Track& tr = f.v.tracks[L.a];
      const int32_t decay = L.b > 0 ? L.b : 1, size = L.c > 0 ? L.c : 1;
      int32_t sx = f.sticks > 1 ? 39322 / (f.sticks - 1) : 39322;               // max(0.12, 0.6 / (sticks - 1))
      if (sx < 7864) sx = 7864;
      const int64_t inv = recip32(size);
      const uint8_t* xy = f.v.p + tr.offXY;
      for (int32_t i = lastEvent(f, L.a); i >= 0; i--) {
        int32_t at, k;
        eventAt(f, tr, i, &at, &k);
        const int32_t age = f.t - at;
        if (age >= decay * 5) break;
        const int32_t ex = xy[2 * i] * 257, ey = xy[2 * i + 1] * 257;
        const int32_t dx = (int32_t)ratio16(f.x - ex, sx);                       // under 9 either way: 32 bits
        const int32_t a = (int32_t)(((int64_t)k * expn(ratio16(age, decay) + (((int64_t)dx * dx) >> 16))) >> 16);
        if (a < 16) continue;
        int j0, j1;
        span(f, (int64_t)ey - 3 * (int64_t)size, (int64_t)ey + 3 * (int64_t)size, &j0, &j1);
        for (int j = j0; j < j1; j++) {
          const int32_t y = yOf(f, j);
          const int64_t q = ((int64_t)(y - ey) * inv) >> 16;
          put(f, ink, j, y, (uint32_t)(((int64_t)a * gauss(q)) >> 16), amp);
        }
      }
    } break;
    case SPARKLE: {
      // single pixels that flash and fade: p0 the share lit, a ms each lasts; c: fewer toward the floor
      const int32_t dens = valAt(f, L.p0);
      if (dens <= 0) break;
      const uint32_t thr = dens >= ONE ? 0xFFFFFFFFu : (uint32_t)dens << 16;
      // Times here in 1/256 ms, in 32 bits (good for songs up to 4 hours and lives up to 60 s).
      // Each pixel has its own start in the life (a hash), so which life it is in and how far
      // along is the frame's own count and rest, one life further when the pixel's start carries:
      // two hashes a pixel and no division; a lit pixel two 32-bit ones (ratio16).
      const uint32_t life = L.a < 10 ? 10u : (L.a > 60000 ? 60000u : (uint32_t)L.a), seed = (uint32_t)L.b;
      const uint32_t t8 = (uint32_t)(f.t > 0 ? f.t : 0) << 8, life8 = life << 8;
      const uint32_t k0 = t8 / life8, r0 = t8 - k0 * life8;
      const bool plain = t8 <= 0xFFFFFFFFu - life8;     // (past 4.6 hours the sum wraps: then as it was, a division a pixel)
      const uint32_t base = (uint32_t)(f.stick * n);
      for (int j = 0; j < n; j++) {
        S2_COUNT(sparks);
        const uint32_t i = base + (uint32_t)j;
        const uint32_t own = (uint32_t)(((uint64_t)hashInt(i, seed, 11) * life8) >> 32);
        uint32_t k, r;
        if (plain) { r = r0 + own; k = k0; if (r >= life8) { r -= life8; k++; } }
        else { const uint32_t tt = t8 + own; k = tt / life8; r = tt - k * life8; }
        if (hashInt(i, k, seed, 13) >= thr) continue;
        const int32_t a = ONE - (int32_t)ratio16(r, (int32_t)life8);
        uint32_t w = (uint32_t)(((uint64_t)a * a) >> 16);
        w = (uint32_t)(((uint64_t)w * (29491u + (uint32_t)(((uint64_t)hashInt(i, k, seed, 17) * 36045u) >> 32))) >> 16);   // 0.45 + 0.55 * hash
        const int32_t y = yOf(f, j);
        if (L.c) w = (uint32_t)(((uint64_t)w * (uint32_t)y) >> 16);
        put(f, ink, j, y, w, amp);
      }
    } break;
    case NOISE: {
      if (f.skip & SKIP_HAZE) break;
      int32_t col[33];
      hazeColumn(f, L, col);
      for (int j = 0; j < n; j++) {
        const int32_t y = yOf(f, j);
        const int32_t i = y >> 11, fr = y & 2047;
        put(f, ink, j, y, (uint32_t)(col[i] + (((col[i + 1 > 32 ? 32 : i + 1] - col[i]) * fr) >> 11)), amp);
      }
    } break;
    case BLOCKS: {
      // a baked block program: a = its track, b blocks a stick with a gap of c between them;
      // p0: the blocks open in the middle; p1: only the lowest p1 rows show (rows of d to a stick
      // with their own gap `soft`, when d is given: a fine program seen through coarse rows)
      Cells cells;
      if (!cellsAt(f, L.a, &cells)) break;
      const int nb = L.b;
      const int32_t g2 = L.c / 2;
      const int32_t hole = L.p0 >= 0 ? (int32_t)(((int64_t)clampi(valAt(f, L.p0), 0, ONE) * g2) >> 16) : 0;
      const int32_t rows = L.p1 >= 0 ? valAt(f, L.p1) : -1;
      const bool fine = rows >= 0 && L.d > 0;
      const int32_t s2 = L.soft / 2;
      // block after block: a dark one is stepped over, a lit one asks its pixels
      for (int j = 0; j < n;) {
        const int k = blockOf(f, nb, j);
        const int end = blockEnd(f, nb, k, j);
        uint32_t w = (uint32_t)cellValue(cells, k);
        if (w && rows >= 0) w = (uint32_t)(((uint64_t)w * (uint32_t)rowValue(rows, L.d > 0 ? k * L.d / nb : k, L.d > 0 ? L.d : nb, 0)) >> 16);
        if (w) for (; j < end; j++) {
          const int32_t y = yOf(f, j);
          const int32_t fr = (int32_t)((uint32_t)y * (uint32_t)nb - ((uint32_t)k << 16));
          if (fr < g2 || fr > ONE - g2) continue;
          if (hole > 0 && (fr > 32768 ? fr - 32768 : 32768 - fr) < hole) continue;
          if (fine) {
            const int32_t fr2 = (int32_t)(((uint32_t)y * (uint32_t)L.d) & 0xFFFF);
            if (y < ONE && (fr2 < s2 || fr2 > ONE - s2)) continue;
          }
          put(f, ink, j, y, w, amp);
        }
        j = end;
      }
    } break;
    case ROWS: {
      // blocks lit from the floor, the top or the middle (a) up to p0 blocks
      const int nb = L.b;
      const int32_t g2 = L.c / 2, cnt = valAt(f, L.p0);
      if (cnt <= 0) break;
      for (int j = 0; j < n;) {
        const int k = blockOf(f, nb, j);
        const int end = blockEnd(f, nb, k, j);
        const uint32_t w = (uint32_t)rowValue(cnt, k, nb, L.a);
        if (w) for (; j < end; j++) {
          const int32_t y = yOf(f, j);
          const int32_t fr = (int32_t)((uint32_t)y * (uint32_t)nb - ((uint32_t)k << 16));
          if (fr < g2 || fr > ONE - g2) continue;
          put(f, ink, j, y, w, amp);
        }
        j = end;
      }
    } break;
    case SLATS: {
      // blocks that turn: a block seen edge on is thin, face on it is full; its two faces can be
      // two layers (b >> 8: 1 front, 2 back). a: what turns them, d: what slides the whole stack.
      const int nb = L.b & 255, face = (L.b >> 8) & 3;
      int32_t cosv[32];
      const Mod* ang = L.a >= 0 ? &f.v.mods[L.a] : nullptr;
      if (!ang) {
        for (int k = 0; k < nb && k < 32; k++) cosv[k] = ONE;
      } else if (ang->kind == PRG_FLIPS) {
        // every trigger turns each block half a turn, stick after stick (b ms for the line) and
        // block after block (c ms each), the other way round at each trigger
        const Track& tr = f.v.tracks[ang->track];
        const int32_t i = lastEvent(f, ang->track);
        int32_t at = 0, str = 0;
        if (i >= 0) eventAt(f, tr, i, &at, &str);
        const int32_t xx = (i & 1) ? ONE - f.x : f.x;
        const int32_t q0 = f.t - at - (int32_t)(((int64_t)xx * ang->b) >> 16);
        for (int k = 0; k < nb && k < 32; k++) {
          if (i < 0) { cosv[k] = ONE; continue; }
          const int32_t q = q0 - k * ang->c;
          int32_t e = q <= 0 ? 0 : (q >= ang->a ? ONE : (int32_t)ratio16(q, ang->a));
          e = (int32_t)(((int64_t)e * e >> 16) * (3 * (int64_t)ONE - 2 * (int64_t)e) >> 16);
          cosv[k] = cosTurn((uint32_t)(i * 32768 + (e >> 1)));
        }
      } else {
        // PRG_SPIN: once round every a beats, neighbours the other way, a wave along the line (b) and up the stick (c)
        const int64_t round = (f.beat << 16) / (ang->a > 0 ? ang->a : ONE);     // the same for every block: one division
        const int64_t wave = ((int64_t)f.x * ang->b >> 16);
        for (int k = 0; k < nb && k < 32; k++) {
          const int64_t turn = (ang->mode && (k & 1) ? -round : round) + wave + (int64_t)k * ang->c;
          cosv[k] = cosTurn((uint32_t)(turn & 0xFFFF));
        }
      }
      int32_t sh = 0;
      if (L.d >= 0) {
        const Mod& wv = f.v.mods[L.d];
        const int64_t turn = (f.beat << 16) / (wv.b > 0 ? wv.b : ONE) + (wv.mode ? -1 : 1) * ratio16(f.stick, f.sticks > 0 ? f.sticks : 1);
        sh = (int32_t)(((int64_t)wv.a * cosTurn((uint32_t)((turn - 16384) & 0xFFFF))) >> 16);
      }
      const int32_t hole = L.p0 >= 0 ? (int32_t)(((int64_t)clampi(valAt(f, L.p0), 0, ONE) * (L.c / 2)) >> 16) : 0;
      const int32_t open2 = (ONE - L.c) / 2;
      // what a block shows is the same for all its pixels: how far it is open, how bright, whether
      // this layer is the face that is turned to the front
      int32_t half[32];
      uint32_t wgt[32];
      uint8_t how[32];             // 1: not this layer's face, 2: the hole in the middle is open
      for (int k = 0; k < nb && k < 32; k++) {
        const int32_t cv = cosv[k], a = cv < 0 ? -cv : cv;
        half[k] = (int32_t)(((int64_t)open2 * (a > L.soft ? a : L.soft)) >> 16);
        wgt[k] = (uint32_t)(26214 + (int32_t)(((int64_t)39322 * a) >> 16));
        how[k] = (uint8_t)((face && (face == 1) != (cv >= 0) ? 1 : 0) | (a > 32768 ? 2 : 0));
      }
      int64_t flNow = INT64_MIN;
      int k = 0;
      for (int j = 0; j < n; j++) {
        const int32_t y = yOf(f, j);
        const int64_t u = (int64_t)(y * nb) - sh;
        const int64_t fl = u >> 16;
        if (fl != flNow) {         // into another block: which one, a few times a stick
          flNow = fl;
          k = (int)((int32_t)fl % nb);   // fl is a few blocks either way: 32 bits hold it
          if (k < 0) k += nb;
        }
        const int32_t fr = (int32_t)(u - (fl << 16)), off = fr > 32768 ? fr - 32768 : 32768 - fr;
        if (off > half[k] || (how[k] & 1)) continue;
        if (hole > 0 && off < hole && (how[k] & 2)) continue;
        put(f, ink, j, y, wgt[k], amp);
      }
    } break;
    case BLOB: {
      // one soft light at (p0 across the line, p1 up the stick), a wide across and b tall
      const int32_t xc = valAt(f, L.p0), yc = valAt(f, L.p1);
      const int32_t ax = gauss(ratio16((int64_t)f.x - xc, L.a > 6 ? L.a : 6));
      if (ax < 16) break;
      const int32_t ry = L.b > 6 ? L.b : 6;
      const int64_t inv = recip32(ry);
      int j0, j1;
      span(f, (int64_t)yc - 3 * (int64_t)ry, (int64_t)yc + 3 * (int64_t)ry, &j0, &j1);
      for (int j = j0; j < j1; j++) {
        const int32_t y = yOf(f, j);
        const int64_t q = ((int64_t)(y - yc) * inv) >> 16;
        put(f, ink, j, y, (uint32_t)(((int64_t)ax * gauss(q)) >> 16), amp);
      }
    } break;
    case STREAK: {
      // every trigger a streak on one stick picked at random: its head crosses the stick in b ms
      // (from the top when down), a tail c long behind it, fading (d ms) once it has arrived
      if (!f.field) break;
      const Track& tr = f.v.tracks[L.a];
      const int32_t travel = L.b > 0 ? L.b : 1, decay = (L.d & 0xFFFF) > 0 ? (L.d & 0xFFFF) : 1, len = L.c > 0 ? L.c : 1;
      const bool down = (L.d >> 16) & 1;
      const int64_t invLen = recip32(len);                                     // one division a frame, none a pixel
      const uint32_t seed = (uint32_t)L.soft;
      bool any = false;
      int n2 = 0, lit0 = n, lit1 = 0;
      for (int32_t i = lastEvent(f, L.a); i >= 0 && n2 < 48; i--, n2++) {
        int32_t at, k;
        eventAt(f, tr, i, &at, &k);
        const int32_t age = f.t - at;
        if (age >= travel + decay * 6 || at < gate) break;
        if (f.sticks > 1 && (int)(((uint64_t)hashInt((uint32_t)i, seed, 41) * (uint32_t)f.sticks) >> 32) != f.stick) continue;
        const int32_t hd = age >= travel ? ONE : (int32_t)ratio16(age, travel);
        const int32_t fade = age > travel ? expn(ratio16(age - travel, decay)) : ONE;
        if (!any) { memset(f.field, 0, sizeof(uint16_t) * n); any = true; }
        // only the pixels the tail can reach are asked: from its end to the head
        int j0 = 0, j1 = n;
        if (len <= ONE) { if (down) around(f, (int64_t)ONE - hd, (int64_t)ONE - hd + len, &j0, &j1); else around(f, (int64_t)hd - len, hd, &j0, &j1); }
        if (j0 < lit0) lit0 = j0;
        if (j1 > lit1) lit1 = j1;
        for (int j = j0; j < j1; j++) {
          const int32_t y = down ? ONE - yOf(f, j) : yOf(f, j);
          if (y > hd) continue;
          const int32_t u = ONE - (int32_t)(((int64_t)(hd - y) * invLen) >> 16);
          if (u <= 0) continue;
          const int32_t v = (int32_t)((((int64_t)u * u) >> 16) * fade >> 16);
          const uint16_t v16 = (uint16_t)(v > 65535 ? 65535 : v);
          if (v16 > f.field[j]) f.field[j] = v16;
        }
      }
      if (any) for (int j = lit0; j < lit1; j++) if (f.field[j]) put(f, ink, j, yOf(f, j), f.field[j] + (f.field[j] >> 15), amp);
    } break;
    case TWINKLE: {
      // fairy lights: every note of the track sets off as many single-pixel sparks as its strength
      // byte says, each within 45 ms of the note, at a place of its own on the whole line, gone in
      // under half a second. More notes, more sparks; never bigger ones.
      if (!f.field) break;
      const Track& tr = f.v.tracks[L.a];
      bool any = false;
      int lit0 = n, lit1 = 0;
      for (int32_t i = lastEvent(f, L.a); i >= 0; i--) {
        uint32_t e; memcpy(&e, f.v.p + tr.off + 4 * i, 4);
        const int32_t at = (int32_t)(e >> 8), count = (int32_t)(e & 255);
        if (f.t - at >= 465) break;
        for (int32_t m = 0; m < count; m++) {
          const uint32_t h = hashInt((uint32_t)i, (uint32_t)m, (uint32_t)L.b);
          if ((int)(((uint64_t)(h & 0xFFFF) * (uint32_t)f.sticks) >> 16) != f.stick) continue;
          const int32_t age = f.t - at - (int32_t)(((h >> 16) & 0xFF) * 45 >> 8);
          if (age < 0 || age >= 420) continue;
          const int j = (int)(((uint64_t)hashInt((uint32_t)i, (uint32_t)m, (uint32_t)L.b, 7) * (uint32_t)n) >> 32);
          if (!any) { memset(f.field, 0, sizeof(uint16_t) * n); any = true; }
          const uint32_t v = f.field[j] + (uint32_t)(expn((int64_t)(((uint32_t)age << 16) / 110u)) - 1);
          f.field[j] = (uint16_t)(v > 65535u ? 65535u : v);
          if (j < lit0) lit0 = j;
          if (j + 1 > lit1) lit1 = j + 1;
        }
      }
      if (any) for (int j = lit0; j < lit1; j++) if (f.field[j]) put(f, ink, j, yOf(f, j), f.field[j] + (f.field[j] >> 15), amp);
    } break;
    case SPARKS: {
      // baked fireworks: every spark a dot that flies and fades, every rocket a short climbing streak
      if (!f.field) break;
      const PartTrack& pt = f.v.partTracks[L.a];
      const Part* parts = (const Part*)(f.v.p + pt.off);
      const int32_t count = (int32_t)pt.count;
      // the newest spark that has started: where it was last time, the one after, or a search
      const bool kept = L.a < HINT_PARTS;
      const int32_t was = kept ? f.w->partAt[L.a] : -2;
      int32_t lo = was;
      bool found = false;
      if (lo >= -1 && lo < count) {
        for (int step = 0; step < 2 && !found; step++) {
          if (lo >= 0 && parts[lo].t0 > f.t) break;
          if (lo + 1 >= count || parts[lo + 1].t0 > f.t) found = true; else lo++;
        }
      }
      if (!found) {
        int32_t hi = count;
        lo = -1;
        while (hi - lo > 1) { const int32_t mid = (lo + hi) >> 1; if (parts[mid].t0 <= f.t) lo = mid; else hi = mid; }
      }
      if (kept && lo != was) f.w->partAt[L.a] = lo;
      int j0 = n, j1 = 0;
      bool any = false;
      for (int32_t i = lo; i >= 0 && parts[i].t0 > f.t - pt.maxLife; i--) {
        const Part& q = parts[i];
        if (q.stick != f.stick) continue;
        const int32_t age = f.t - q.t0;
        if (age >= q.life) continue;
        if (!any) { memset(f.field, 0, sizeof(uint16_t) * n); any = true; }
        const int32_t u = (int32_t)ratio16(age, q.life), r = ONE - u;
        const int32_t apex = q.apex;
        if (q.flags & PART_ROCKET) {
          const int32_t y = (int32_t)(((int64_t)apex * (ONE - (int32_t)(((int64_t)r * r) >> 16))) >> 16);
          for (int m = 0; m < 5; m++) dot(f, y - m * 786, (int32_t)(((int64_t)(ONE - m * 13107) * (32768 + (u >> 1))) >> 16), &j0, &j1);
        } else {
          const int32_t rise = ONE - (int32_t)(((int64_t)r * r) >> 16), fall = (int32_t)(((int64_t)u * u) >> 16);
          const int32_t y = apex + (int32_t)(((int64_t)q.v * 2 * rise) >> 16) - (int32_t)(((int64_t)10486 * fall) >> 16);
          const uint32_t bit = (uint32_t)(f.t / 45 - q.t0 / 45);
          int32_t b = pow14(r);
          if (!(bit < 32 && ((q.flick >> bit) & 1))) b >>= 2;
          if (q.flags & PART_SIDE) b = (int32_t)(((int64_t)b * 45875) >> 16);
          dot(f, y, b, &j0, &j1);
        }
      }
      if (any) for (int j = j0; j < j1; j++) if (f.field[j]) put(f, ink, j, yOf(f, j), f.field[j] + (f.field[j] >> 15), amp);
    } break;
    case MARKS: {
      // events drawn on the sticks they name: a = the track (a Mark an event), b ms later for every
      // stick from the middle of the line, c the longest life, d the hot colour marks start in
      // (-1: none), soft a ring's width; p0 the middle pairs and spans open from, p1 added to
      // every ring's place; palOff: a block's top times (1 + that * how far from the middle).
      const Track& tr = f.v.tracks[L.a];
      const Mark* marks = (const Mark*)(f.v.p + tr.offXY);
      const int32_t now = f.t - L.b * f.bd, longest = L.c > 0 ? L.c : 1;
      const int32_t mid = L.p0 >= 0 ? valAt(f, L.p0) : 0, more = L.p1 >= 0 ? valAt(f, L.p1) : 0;
      const int32_t rw = L.soft > 0 ? L.soft : 1;
      const int64_t inv = recip32(rw), reach = 3 * (int64_t)rw;
      const uint16_t* hot = L.d >= 0 ? f.v.colors + L.d * 4 : nullptr;
      const uint16_t own[3] = {ink.rgb[0], ink.rgb[1], ink.rgb[2]};
      const uint32_t bit = 1u << f.bi;
      const bool twink = (L.blend & LF_TWINK) != 0;
      const uint32_t tPeriod = L.soft < 20 ? 20u : (L.soft > 60000 ? 60000u : (uint32_t)L.soft), tBase = (uint32_t)(f.stick * n), tSeed = (uint32_t)L.a + 1;
      int seen = 0;
      for (int32_t i = lastEvent(f, L.a); i >= 0 && seen < 96; i--) {
        int32_t at, k;
        eventAt(f, tr, i, &at, &k);
        const int32_t age = now - at;
        if (age < 0) continue;
        if (age >= longest) break;
        seen++;
        const Mark& m = marks[i];
        if (!(m.sticks & bit) || age >= m.life || !m.life) continue;
        const int32_t u = (int32_t)ratio16(age, m.life), hold = (int32_t)m.hold * 16;
        int32_t lv;
        switch ((m.kind >> 4) & 3) {
          case FD_EXP: lv = expn(ratio16(age, hold > 0 ? hold : 1)); break;
          case FD_HOLD: lv = age <= hold ? ONE : (m.life > hold ? ONE - (int32_t)ratio16(age - hold, m.life - hold) : 0); break;
          case FD_HALF: lv = ONE - (u >> 1); break;
          default: lv = ONE - u; break;
        }
        lv = (int32_t)(((int64_t)lv * (k >= 65535 ? ONE : k)) >> 16);
        if (lv <= 0) continue;
        const uint32_t w = (uint32_t)(((int64_t)lv * lv) >> 16);            // levels in, light out
        if (hot) {
          const int32_t c = m.cool ? (age >= m.cool * 4 ? ONE : (int32_t)ratio16(age, m.cool * 4)) : ONE;
          for (int q = 0; q < 3; q++) ink.rgb[q] = (uint16_t)(hot[q] + (((int32_t)own[q] - (int32_t)hot[q]) * (int64_t)c >> 16));
        }
        int32_t e = u;
        if (((m.kind >> 2) & 3) == MV_SQUARE) e = (int32_t)(((int64_t)u * u) >> 16);
        else if (((m.kind >> 2) & 3) == MV_SMOOTH) e = (int32_t)((((int64_t)u * u) >> 16) * (3 * (int64_t)ONE - 2 * (int64_t)u) >> 16);
        const int32_t ya = (int32_t)m.ya << 4, yb = (int32_t)m.yb << 4;
        const int shape = m.kind & 3;
        int j0, j1;
        const uint32_t tThr = m.cool >= 255 ? 0xFFFFFFFFu : (uint32_t)m.cool * 16843009u;
        const int32_t lift = m.tilt ? (int32_t)(((int64_t)m.tilt * 64 * f.bx) >> 16) : 0;
        if (shape == MK_BLOCK) {
          const int32_t lo = ya + lift, hi = (L.palOff ? (int32_t)(((int64_t)yb * (4096 + (((int64_t)L.palOff * f.cd) >> 16))) >> 12) : yb) + lift;
          around(f, lo, hi, &j0, &j1);
          for (int j = j0; j < j1; j++) {
            const int32_t y = yOf(f, j);
            if (y < lo || y >= hi || (dots && !dotAt(f, j))) continue;
            if (twink) { const uint32_t tw = twinkAt(tBase + (uint32_t)j, f.t, tPeriod, tThr, tSeed); if (tw) put(f, ink, j, y, (uint32_t)(((uint64_t)w * tw) >> 16), amp); continue; }
            put(f, ink, j, y, w, amp);
          }
          continue;
        }
        if (twink && shape != MK_SPAN) continue;
        // a ring's place takes the layer's taper and the mark's tilt, as a block's top does
        int32_t at2 = ya + (int32_t)(((int64_t)(yb - ya) * e) >> 16);
        if (L.palOff && shape == MK_RING) at2 = (int32_t)(((int64_t)at2 * (4096 + (((int64_t)L.palOff * f.cd) >> 16))) >> 12);
        at2 += more + (shape == MK_RING ? lift : 0);
        if (shape == MK_RING) {
          span(f, (int64_t)at2 - reach, (int64_t)at2 + reach, &j0, &j1);
          for (int j = j0; j < j1; j++) {
            const int32_t y = yOf(f, j);
            put(f, ink, j, y, (uint32_t)(((uint64_t)w * (uint32_t)gauss(((((int64_t)(y - at2) * inv) >> 16) * 92682) >> 16)) >> 16), amp);
          }
          continue;
        }
        if (at2 < (shape == MK_SPAN ? 1 : -(int32_t)reach)) continue;      // a pair that has closed, a span with nothing in it
        span(f, (int64_t)mid - at2 - reach, (int64_t)mid + at2 + reach, &j0, &j1);
        for (int j = j0; j < j1; j++) {
          const int32_t y = yOf(f, j);
          const int32_t off = y > mid ? y - mid : mid - y;
          if (shape == MK_SPAN) {
            if (off >= at2 || (dots && !dotAt(f, j))) continue;
            if (twink) { const uint32_t tw = twinkAt(tBase + (uint32_t)j, f.t, tPeriod, tThr, tSeed); if (tw) put(f, ink, j, y, (uint32_t)(((uint64_t)w * tw) >> 16), amp); continue; }
            put(f, ink, j, y, w, amp);
            continue;
          }
          const int64_t d = (int64_t)off - at2;
          if (d > reach || d < -reach) continue;
          put(f, ink, j, y, (uint32_t)(((uint64_t)w * (uint32_t)gauss((((d * inv) >> 16) * 92682) >> 16)) >> 16), amp);
        }
      }
      ink.rgb[0] = own[0]; ink.rgb[1] = own[1]; ink.rgb[2] = own[2];
    } break;
    default: break;
  }
}

// A stick's own body from the number of its LEDs, for the two builds there are: a PVC stick
// (5 ft, two reels: about 597 LEDs at 5.21 a turn, the strip ending 6 mm under the top) and a
// wood stick (4 ft, about 400 LEDs at 4.35 a turn, ending 25 mm under the top). The strip is
// taken to end where it does on those and to start as far down as its LEDs reach.
inline void bodyOf(int leds, Work& w) {
  if (leds >= 500) { w.lenMm = (leds * 1983 + 500) / 1000; w.botMm = 1518 - w.lenMm; w.turn16 = 0; }
  else { w.lenMm = (leds * 2460 + 500) / 1000; w.botMm = 1194 - w.lenMm; w.turn16 = 15066; }
}

// The Composer's output stage: values above the knee are pressed smoothly toward full, hue kept.
// In: 1 << 20 = full. Out: 0..65535 of linear light. invSp: 2^32 / (65536 - knee), worked out once a
// frame, so a bright pixel costs one 32-bit division and no 64-bit one.
S2_INL void limit(const int32_t a[3], int32_t knee, int64_t invSp, uint16_t out[3]) {
  if ((a[0] | a[1] | a[2]) == 0) { out[0] = out[1] = out[2] = 0; return; }   // dark, as most of a stick often is
  int32_t r = a[0] >> 4, g = a[1] >> 4, b = a[2] >> 4;
  if (r < 0) r = 0;
  if (g < 0) g = 0;
  if (b < 0) b = 0;
  const int32_t m = r > g ? (r > b ? r : b) : (g > b ? g : b);
  if (knee > 0 && knee < ONE && m > knee) {
    const int32_t sp = ONE - knee;
    const int32_t m2 = knee + (int32_t)(((int64_t)sp * (ONE - expn(((int64_t)(m - knee) * invSp) >> 16))) >> 16);
    const uint32_t k = ((uint32_t)m2 << 15) / (uint32_t)m;                     // m2 is under 65536
    r = (int32_t)(((uint64_t)r * k) >> 15); g = (int32_t)(((uint64_t)g * k) >> 15); b = (int32_t)(((uint64_t)b * k) >> 15);
  } else if (m > ONE) {
    r = (int32_t)(((int64_t)r << 16) / m); g = (int32_t)(((int64_t)g << 16) / m); b = (int32_t)(((int64_t)b << 16) / m);
  }
  out[0] = (uint16_t)(r > 65535 ? 65535 : r); out[1] = (uint16_t)(g > 65535 ? 65535 : g); out[2] = (uint16_t)(b > 65535 ? 65535 : b);
}

// How far the colours are from the song before at time t: 65536 at the start, 0 from
// handoverMs() on and when no song before is known.
S2_INL int32_t mixOf(bool from, int32_t until, int32_t t) {
  if (!from || until <= 0 || t >= until) return 0;
  const int32_t u = t <= 0 ? 0 : (int32_t)ratio16(t, until);
  return ONE - (int32_t)(((int64_t)u * u >> 16) * (3 * (int64_t)ONE - 2 * (int64_t)u) >> 16);
}
inline int32_t mixFromAt(const Pack& P, int32_t t) { return mixOf(P.paletteFrom() != nullptr, P.handoverMs(), t); }
// Palette entry i (0..255) as the song shows it at that moment.
inline void paletteAt(const Pack& P, int32_t mixFrom, int i, uint16_t c[3]) {
  const uint16_t* b = P.palette() + i * 3;
  if (mixFrom <= 0 || !P.paletteFrom()) { c[0] = b[0]; c[1] = b[1]; c[2] = b[2]; return; }
  const uint16_t* a = P.paletteFrom() + i * 3;
  for (int k = 0; k < 3; k++) c[k] = (uint16_t)(b[k] + (((int32_t)a[k] - (int32_t)b[k]) * (int64_t)mixFrom >> 16));
}

// The frame of stick `pos` of `n` (1 at the left) with `pixels` LEDs at song time t: out gets
// pixels * 3 values of linear light, 0..65535, pixel 0 at the floor. False outside the song.
// Nothing but (pack, the song before, pos, n, pixels, t) and w.skip and w.floor goes into the
// picture: asked again after a seek, or by a stick that has just joined, it is the same.
S2_HOT bool render(const Pack& P, int pos, int n, int pixels, int32_t t, Work& w, uint16_t* out) {
  const uint8_t* const p = P.p;
  if (!p || (headAt(p, H_MAGIC) != MAGIC && headAt(p, H_MAGIC) != MAGIC2) || pixels < 1 || !w.acc) return false;
  if (n < 1) n = 1;
  const int leds = pixels;
  if ((w.skip & SKIP_HALF) && pixels >= 8) pixels = (pixels + 1) / 2;
  Frame f;
  viewOf(p, &f.v);
  f.w = &w; f.t = t; f.sticks = n; f.pixels = pixels;
  f.stick = (pos < 1 ? 1 : (pos > n ? n : pos)) - 1;
  f.x = n == 1 ? 32768 : (int32_t)ratio16(f.stick, n - 1);
  f.ownStep = 16777216u / (uint32_t)pixels;
  f.ownPpu = (int64_t)pixels << 16;
  f.rowStep = 0; f.rowYa = 0; f.rowPpu = f.ownPpu;
  if (f.v.rowLen > 0 && w.lenMm > 0) {
    // the strip in the row's band: its foot at (botMm - row0) / rowLen, its length lenMm / rowLen
    f.rowStep = (uint32_t)(((uint64_t)w.lenMm << 24) / ((uint64_t)f.v.rowLen * (uint32_t)pixels));
    f.rowYa = (int32_t)((((int64_t)w.botMm - f.v.row0) << 16) / f.v.rowLen);
    f.rowPpu = (((int64_t)pixels * f.v.rowLen) << 16) / w.lenMm;
  }
  space(f, false);
  f.turn16 = w.turn16;
  {
    // from the middle of the line, in whole sticks (an even line has two middle sticks)
    const int far = (n - 1) / 2 > 0 ? (n - 1) / 2 : 1;
    int d = 2 * f.stick - (n - 1);
    d = (d < 0 ? -d : d) / 2;
    f.cd = d >= far ? ONE : (int32_t)ratio16(d, far);
    // the place in the line the song was written for: the middle of that line when this one is shorter
    const int B = f.v.baked > 0 && f.v.baked <= 16 ? f.v.baked : 1;
    int bi = f.stick + (B - n + 1) / 2;
    bi = bi < 0 ? 0 : (bi > B - 1 ? B - 1 : bi);
    const int bfar = (B - 1) / 2 > 0 ? (B - 1) / 2 : 1;
    int b2 = 2 * bi - (B - 1);
    f.bi = bi;
    f.bd = (b2 < 0 ? -b2 : b2) / 2;
    f.bx = (int32_t)(((int64_t)b2 << 15) / bfar);
  }
  f.acc = w.acc;
  f.field = w.field;
  f.skip = w.skip;
  // another pack than last time: its palette into RAM, and nothing remembered of where things were
  const uint16_t* from = P.cameFrom ? P.cameFrom : (headAt(p, H_OFF_PALETTE_FROM) ? (const uint16_t*)(p + headAt(p, H_OFF_PALETTE_FROM)) : nullptr);
  if (w.of != p) {
    memcpy(w.own, p + headAt(p, H_OFF_PALETTE), sizeof(w.own));
    w.of = p;
    w.barAt = w.beatAt = 0;
    for (int i = 0; i < HINT_PARTS; i++) w.partAt[i] = -2;
    for (int i = 0; i < HINT_TRACKS; i++) w.trackAt[i] = -2;
    for (int i = 0; i < HINT_KEYS; i++) w.keyAt[i] = -1;
    for (int i = 0; i < HINT_CELLS; i++) w.cellAt[i] = -2;
  }
  if (w.ofFrom != from) { if (from) memcpy(w.was, from, sizeof(w.was)); w.ofFrom = from; }
  f.bar = gridAt(f.v.bars, f.v.nBars, t, &w.barAt);
  f.beat = gridAt(f.v.beats, f.v.nBeats, t, &w.beatAt);
  memset(w.acc, 0, sizeof(int32_t) * pixels * 3);
  // the colours start from the song before and move to this song's own over the opening
  f.lut = w.own;
  f.was = from ? w.was : nullptr;
  f.mixFrom = mixOf(from != nullptr, (int32_t)headAt(p, H_HANDOVER_MS), t);
  if (f.mixFrom > 0) {
    const int32_t e = ONE - f.mixFrom;
    const uint16_t* a = w.was, *b = w.own;
    for (int i = 0; i < 768; i++) w.lut[i] = (uint16_t)(a[i] + (((int32_t)b[i] - (int32_t)a[i]) * (int64_t)e >> 16));
    f.lut = w.lut;
  }
  const Scene* sc = f.v.scenes;
  const Layer* ly = f.v.layers;
  const int scenes = f.v.nScenes, master = f.v.nMaster, layers = f.v.nLayers;
  for (int s = 0; s <= scenes; s++) {
    int first, count;
    int32_t gate, lv;
    if (s < scenes) {
      if (t < sc[s].from || t >= sc[s].end) continue;
      first = sc[s].first; count = sc[s].count; gate = sc[s].gate;
      lv = valAt(f, sc[s].level);
      if (lv > 0 && sc[s].mask) lv = (int32_t)(((int64_t)lv * modAmp(f, sc[s].mask - 1, gate)) >> 16);
      if (lv <= 0) continue;
    } else { first = layers - master; count = master; gate = -50; lv = ONE; }
    for (int i = first; i < first + count; i++) {
      const Layer& L = ly[i];
      S2_COUNT(layers);
      int64_t amp = (L.blend & BLEND_BITS) == MASK ? ONE : ((int64_t)valAt(f, L.level) * lv) >> 16;
      if (amp <= 0) continue;
      if (L.mod0 >= 0) amp = (amp * modAmp(f, L.mod0, gate)) >> 16;
      if (amp > 0 && L.mod1 >= 0) amp = (amp * modAmp(f, L.mod1, gate)) >> 16;
      if (amp <= 0) continue;
      if (f.rowStep) space(f, (L.blend & LF_ROW) != 0);
      draw(f, L, (uint32_t)clampi(amp >> 4, 0, 32767), gate);
    }
  }
  const int32_t knee = f.v.knee;
  const bool inSong = t >= 0 && t < f.v.duration;
  const int64_t invSp = knee > 0 && knee < ONE ? recip32(ONE - knee) : 0;
  for (int j = 0; j < pixels; j++) limit(w.acc + j * 3, knee, invSp, out + j * 3);
  if (w.floor > 0 && inSong) {
    // the floor: one of the song's colours (the palette six tenths up, as bright as it goes),
    // at w.floor thousandths; a pixel that is brighter in a channel keeps what it has
    uint16_t c[3];
    for (int k = 0; k < 3; k++) c[k] = f.lut[153 * 3 + k];
    uint32_t m = c[0] > c[1] ? (c[0] > c[2] ? c[0] : c[2]) : (c[1] > c[2] ? c[1] : c[2]);
    if (m == 0) { c[0] = c[1] = c[2] = 1; m = 1; }
    const uint32_t top = (uint32_t)(w.floor > 1000 ? 1000 : w.floor) * 65535u / 1000u;
    uint16_t fl[3];
    for (int k = 0; k < 3; k++) fl[k] = (uint16_t)(((uint64_t)c[k] * top) / m);
    for (int j = 0; j < pixels; j++) for (int k = 0; k < 3; k++) if (out[j * 3 + k] < fl[k]) out[j * 3 + k] = fl[k];
  }
  if (pixels != leds)   // every second pixel was worked out: each goes to two LEDs, from the top down
    for (int j = leds - 1; j >= 0; j--) { const uint16_t* a = out + (j >> 1) * 3; uint16_t* b = out + j * 3; b[0] = a[0]; b[1] = a[1]; b[2] = a[2]; }
  return inSong;
}

// ---------- for the player ----------

inline uint32_t isqrt(uint32_t v) {
  uint32_t r = 0, bit = 1u << 30;
  while (bit > v) bit >>= 2;
  while (bit) { if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; } else r >>= 1; bit >>= 2; }
  return r;
}
// Two colours of the song at time t for what is drawn over it by hand (the heroes): the body of
// its palette (55 % up) and its top (95 % up), each as bright as it goes, as 8-bit frame values
// (the strip shows a value v as light v * v). They follow the hand-over from the song before.
inline void twoColors(const Pack& P, int32_t t, uint8_t a[3], uint8_t b[3]) {
  const int32_t mix = mixFromAt(P, t);
  const int at[2] = {140, 242};
  uint8_t* out[2] = {a, b};
  for (int q = 0; q < 2; q++) {
    uint16_t c[3];
    paletteAt(P, mix, at[q], c);
    uint32_t m = c[0] > c[1] ? (c[0] > c[2] ? c[0] : c[2]) : (c[1] > c[2] ? c[1] : c[2]);
    if (m == 0) { out[q][0] = out[q][1] = out[q][2] = 255; continue; }
    for (int k = 0; k < 3; k++) out[q][k] = (uint8_t)isqrt((uint32_t)(((uint64_t)c[k] * 65025u) / m));
  }
}

// Two pictures mixed, for the second after the phone has changed the song: out = from + (to - from) * u.
inline void crossfade(uint16_t* to, const uint16_t* from, int count, int32_t u) {
  if (u >= ONE) return;
  if (u < 0) u = 0;
  for (int i = 0; i < count; i++) to[i] = (uint16_t)(from[i] + (((int32_t)to[i] - (int32_t)from[i]) * (int64_t)u >> 16));
}
// Where the change from one song's picture to the next is, `since` ms after the change: 0..65536.
const int32_t SWITCH_MS = 1000;
inline int32_t switchMix(uint32_t since) {
  if (since >= (uint32_t)SWITCH_MS) return ONE;
  const int64_t u = ((int64_t)since << 16) / SWITCH_MS;
  return (int32_t)((u * u >> 16) * (3 * (int64_t)ONE - 2 * u) >> 16);
}

// When the pictures take too long (S2_BUDGET_US): less is drawn, for at least RECOVER_MS; then a
// step back when they take under half the budget. Level 1 leaves the haze out, level 2 also works
// out every second pixel only. The player gives this the mean time a frame over a whole second
// (src/paradeplay.cpp), not single pictures: one slow frame says nothing, and sticks side by side
// must not draw different pictures because one of them was interrupted for a moment.
const uint32_t RECOVER_MS = 5000;
struct Load { uint8_t level = 0; uint32_t heldAt = 0; };
inline uint32_t skipFor(int level) { return level <= 0 ? 0u : (level == 1 ? (uint32_t)SKIP_HAZE : (uint32_t)(SKIP_HAZE | SKIP_HALF)); }
inline void loadStep(Load& L, uint32_t tookUs, uint32_t nowMs, uint32_t budgetUs = S2_BUDGET_US) {
  if (tookUs > budgetUs) { if (L.level < 2) L.level++; L.heldAt = nowMs; }
  else if (L.level > 0 && nowMs - L.heldAt > RECOVER_MS && tookUs < budgetUs / 2) { L.level--; L.heldAt = nowMs; }
}

// ---------- is this a pack? ----------

// True when `size` bytes at p are a pack render() can draw without reading outside them: the
// header, every table inside the bytes, every number a layer points with inside its table.
// p must be on a 4-byte boundary (the tables are read in place).
inline bool check(const uint8_t* p, uint32_t size) {
  if (!p || ((uintptr_t)p & 3) || size < 4u * H_WORDS1 || (size & 3)) return false;
  Pack P;
  P.p = p;
  if (!P.ok() || P.h(H_SIZE) != size) return false;
  const uint32_t head = P.h(H_MAGIC) == MAGIC2 ? 4u * H_WORDS : 4u * H_WORDS1;
  if (size < head) return false;
  if (P.h(H_MAGIC) == MAGIC2 && ((P.h(H_ROWLEN) == 0) != (P.h(H_ROW0) == 0 && P.h(H_ROWLEN) == 0) || P.h(H_ROWLEN) > 100000u || P.h(H_ROW0) > 100000u)) return false;
  if (P.h(H_DURATION) == 0 || P.h(H_DURATION) > 4u * 3600u * 1000u) return false;
  // a table of `count` records of `rec` bytes at the offset in header word `word`
  struct In {
    const Pack& P; uint32_t size, head;
    bool span(uint32_t off, uint64_t bytes, uint32_t align) const { return off >= head && off <= size && (off & (align - 1)) == 0 && bytes <= size - off; }
    bool table(int word, uint64_t count, uint32_t rec, uint32_t align = 4) const { return span(P.h(word), count * rec, align); }
  } in = {P, size, head};
  const uint32_t scenes = P.h(H_SCENES), layers = P.h(H_LAYERS), master = P.h(H_MASTER), vals = P.h(H_VALS), mods = P.h(H_MODS);
  const uint32_t keyLists = P.h(H_KEYLISTS), curves = P.h(H_CURVES), tracks = P.h(H_TRACKS), colors = P.h(H_COLORS);
  const uint32_t palettes = P.h(H_PALETTES), cells = P.h(H_CELLS), parts = P.h(H_PARTS);
  if (scenes > 4096 || layers > 8192 || vals > 32767 || mods > 32767 || keyLists > 32767 || curves > 127 || tracks > 32767 || colors > 255 || palettes > 255) return false;
  if (!in.table(H_OFF_SCENES, scenes, sizeof(Scene)) || !in.table(H_OFF_LAYERS, layers, sizeof(Layer)) || !in.table(H_OFF_VALS, vals, sizeof(Val)) ||
      !in.table(H_OFF_MODS, mods, sizeof(Mod)) || !in.table(H_OFF_KEYLISTS, keyLists, sizeof(KeyList)) || !in.table(H_OFF_KEYS, 0, sizeof(Key)) ||
      !in.table(H_OFF_CURVES, curves, sizeof(Curve)) || !in.table(H_OFF_TRACKS, tracks, sizeof(Track)) || !in.table(H_OFF_BARS, P.h(H_BARS), 4) ||
      !in.table(H_OFF_BEATS, P.h(H_BEATS), 4) || !in.table(H_OFF_PALETTE, 768, 2, 2) || !in.table(H_OFF_COLORS, colors, 8, 2) ||
      !in.table(H_OFF_PALETTES, palettes, sizeof(Pal)) || !in.table(H_OFF_CELLS, cells, sizeof(CellTrack)) || !in.table(H_OFF_PARTS, parts, sizeof(PartTrack)))
    return false;
  if (P.h(H_OFF_PALETTE_FROM) && !in.table(H_OFF_PALETTE_FROM, 768, 2, 2)) return false;
  if (master > layers || (int32_t)P.h(H_HANDOVER_MS) < 0 || P.h(H_KNEE) > (uint32_t)ONE) return false;
  // bar lines and beats rise: the time between two is divided by
  for (int g = 0; g < 2; g++) {
    const int32_t* v = g ? P.beats() : P.bars();
    const uint32_t n = P.h(g ? H_BEATS : H_BARS);
    for (uint32_t i = 1; i < n; i++) if (v[i] <= v[i - 1]) return false;
  }
  const uint32_t keysMax = (size - P.h(H_OFF_KEYS)) / sizeof(Key);
  for (uint32_t i = 0; i < keyLists; i++) { const KeyList& k = P.keyLists()[i]; if (k.first > keysMax || k.count > keysMax - k.first) return false; }
  for (uint32_t i = 0; i < vals; i++) { const Val& v = P.vals()[i]; if (v.keys < -1 || v.keys >= (int32_t)keyLists || v.curve < -1 || v.curve >= (int32_t)curves) return false; }
  for (uint32_t i = 0; i < curves; i++) { const Curve& c = P.curves()[i]; if (c.hopMs == 0 || !in.span(c.off, c.count, 1)) return false; }
  // tracks, key lists, block programs and particles are searched by time: each in time order
  for (uint32_t i = 0; i < keyLists; i++) {
    const KeyList& k = P.keyLists()[i];
    const Key* key = P.keys() + k.first;
    for (uint32_t j = 1; j < k.count; j++) if (key[j].t < key[j - 1].t) return false;
  }
  for (uint32_t i = 0; i < tracks; i++) {
    const Track& t = P.tracks()[i];
    if (!in.span(t.off, (uint64_t)t.count * 4, 4) || (t.offXY && !in.span(t.offXY, (uint64_t)t.count * 2, 1))) return false;
    const uint8_t* d = p + t.off;
    for (uint32_t j = 1; j < t.count; j++) { uint32_t a, b; memcpy(&a, d + 4 * (j - 1), 4); memcpy(&b, d + 4 * j, 4); if ((b >> 8) < (a >> 8)) return false; }
  }
  for (uint32_t i = 0; i < palettes; i++) { const Pal& q = P.palettes()[i]; if (q.count < 1 || q.count > 4096 || !in.span(q.off, (uint64_t)q.count * 6, 2)) return false; }
  for (uint32_t i = 0; i < cells; i++) {
    const CellTrack& c = P.cellTracks()[i];
    if (c.n < 1 || c.cells < c.n || !in.span(c.offTimes, (uint64_t)c.count * 4, 4)) return false;
    if (!in.span(c.offData, (uint64_t)c.count * ((c.flags & CELL_BITS) ? (c.cells + 7u) / 8u : c.cells), 1)) return false;
    const uint8_t* times = p + c.offTimes;
    for (uint32_t j = 1; j < c.count; j++) { int32_t a, b; memcpy(&a, times + 4 * (j - 1), 4); memcpy(&b, times + 4 * j, 4); if (b < a) return false; }
  }
  for (uint32_t i = 0; i < parts; i++) {
    const PartTrack& q = P.partTracks()[i];
    if (q.maxLife < 0 || !in.span(q.off, (uint64_t)q.count * sizeof(Part), 4)) return false;
    const Part* part = (const Part*)(p + q.off);
    for (uint32_t j = 1; j < q.count; j++) if (part[j].t0 < part[j - 1].t0) return false;
  }
  auto valOk = [&](int32_t v) { return v >= -1 && v < (int32_t)vals; };
  auto trackOk = [&](int32_t t) { return t >= 0 && t < (int32_t)tracks; };
  for (uint32_t i = 0; i < mods; i++) {
    const Mod& m = P.mods()[i];
    if (m.kind > PRG_WAVE || !valOk(m.val)) return false;
    if ((m.kind == MOD_HIT || m.kind == MOD_RIPPLE || m.kind == MOD_SLAM || m.kind == PRG_FLIPS) && !trackOk(m.track)) return false;
  }
  for (uint32_t i = 0; i < scenes; i++) {
    const Scene& sc = P.scenes()[i];
    if (sc.first > layers - master || sc.count > layers - master - sc.first || !valOk(sc.level) || sc.mask > mods) return false;
  }
  for (uint32_t i = 0; i < layers; i++) {
    const Layer& L = P.layers()[i];
    if (L.shape > MARKS || (L.blend & BLEND_BITS) > OVER || (L.blend & ~(BLEND_BITS | LF_BITS)) || L.colorMode > PAL_X) return false;
    if ((L.blend & LF_ROW) && L.shape != FILL && L.shape != BAND && L.shape != MARKS) return false;
    if ((L.blend & LF_EDGE) && L.shape != BAND && L.shape != FILL) return false;
    if ((L.blend & LF_TWINK) && (L.shape != MARKS || L.d != -1 || L.soft < 20 || L.soft > 60000)) return false;
    if ((L.blend & LF_BITS) && (L.blend & BLEND_BITS) == MASK) return false;
    if (!valOk(L.level) || !valOk(L.p0) || !valOk(L.p1) || !valOk(L.p2)) return false;
    if (L.mod0 < -1 || L.mod0 >= (int32_t)mods || L.mod1 < -1 || L.mod1 >= (int32_t)mods) return false;
    if ((L.blend & BLEND_BITS) == MASK) { if (L.shape != SCALAR && L.shape != COLLAPSE) return false; continue; }
    if (L.colorMode == SOLID ? L.colorIdx >= colors : (L.colorMode != PAL_T && L.colorIdx > palettes)) return false;
    switch (L.shape) {
      case POINTS: if (!trackOk(L.a) || !P.tracks()[L.a].offXY) return false; break;
      case STREAK: case TWINKLE: if (!trackOk(L.a)) return false; break;
      case BLOCKS: if (L.a < 0 || L.a >= (int32_t)cells || L.b < 1 || L.b > 4096 || L.d < 0 || L.d > 4096) return false; break;
      case ROWS: if (L.b < 1 || L.b > 4096) return false; break;
      case SLATS:
        if ((L.b & 255) < 1 || (L.b & 255) > 32 || L.a < -1 || L.a >= (int32_t)mods || L.d < -1 || L.d >= (int32_t)mods) return false;
        if (L.a >= 0 && P.mods()[L.a].kind == PRG_SPIN && P.h(H_BEATS) < 2) return false;
        break;
      case SPARKS: if (L.a < 0 || L.a >= (int32_t)parts) return false; break;
      case MARKS:
        if (!trackOk(L.a) || !P.tracks()[L.a].offXY || !in.span(P.tracks()[L.a].offXY, (uint64_t)P.tracks()[L.a].count * sizeof(Mark), 2)) return false;
        if (L.colorMode != SOLID || L.d < -1 || L.d >= (int32_t)colors || L.b < 0 || L.b > 1000 || P.h(H_STICKS) < 1 || P.h(H_STICKS) > 16) return false;
        break;
      default: break;
    }
  }
  return true;
}

}  // namespace score2
