// The plain version: src/score2.h as it was in 0.9.14-bike-9, before its pixel loops were made
// quick (0.9.14-bike-10), in a namespace of its own (score2ref). test/score2 draws every song with
// both and compares every value. Not part of the firmware; not to be changed with src/score2.h:
// when a picture is meant to change, this file is replaced by a copy of the new src/score2.h.
//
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
// S2_BUDGET_US: a picture that takes longer than this to work out is drawn with less in it for a
// while (see Load below), so the frame rate holds.
#ifndef S2_BUDGET_US
#define S2_BUDGET_US 8000
#endif

// S2_COUNT(what): a hook for counting the work of a frame (s2_host bench). Nothing on a stick.
#ifndef S2_COUNT
#define S2_COUNT(what)
#endif

namespace score2ref {

// ---------- the pack ----------

enum Shape : uint8_t { FILL = 0, BAND, FULL, VOICE, POINTS, SPARKLE, NOISE, COLLAPSE, SCALAR, BLOCKS, ROWS, SLATS, SPARKS, BLOB, STREAK, TWINKLE };
enum Blend : uint8_t { ADD = 0, MASK = 1, OVER = 2 };
enum ColorMode : uint8_t { SOLID = 0, PAL_Y = 1, PAL_T = 2, PAL_X = 3 };
// Modifiers, and (from PRG_FLIPS on) the programs a SLATS layer turns and slides its blocks by.
enum ModKind : uint8_t { MOD_NONE = 0, MOD_HIT, MOD_RIPPLE, MOD_SWEEP, MOD_INOUT, MOD_SLAM, MOD_VAL, PRG_FLIPS, PRG_SPIN, PRG_WAVE };
enum Sticks : uint8_t { ST_ALL = 0, ST_ONE, ST_CYCLE, ST_BOUNCE, ST_ALTERNATE };
enum ValFlag : uint8_t { VAL_MUL = 1, VAL_REVERSE = 2 };

struct Scene { int32_t from, end, gate; int16_t level; uint16_t first, count, mask; };                    // 20 bytes; mask: a modifier + 1 over the whole scene, 0: none
struct Layer {                                                                                           // 40 bytes
  uint8_t shape, blend, colorMode, colorIdx;
  int16_t level, p0, p1, p2, mod0, mod1;   // vals (-1: none); mods (-1: none)
  int16_t palOff, palScale;                // PAL_Y: place in the palette = off + height * scale, 4096 = 1
  int32_t soft, a, b, c, d;                // per shape, see draw()
};
struct Val { int32_t base, gain; int16_t keys, lagX; int8_t curve; uint8_t flags; uint16_t pad; };        // 16 bytes
struct Mod { uint8_t kind, mode; int16_t track; int32_t a, b, c; uint32_t seed; int16_t val, pad; };       // 24 bytes
struct KeyList { uint32_t first, count; };
struct Key { int32_t t, v; };              // v: 65536 = 1
struct Curve { uint32_t off, count; int32_t startMs; uint16_t hopMs, pad; };
struct Track { uint32_t off, offXY, count; };   // events: time << 8 | strength; xy: two bytes an event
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
enum Head { H_MAGIC = 0, H_DURATION, H_KNEE, H_SCENES, H_OFF_SCENES, H_LAYERS, H_OFF_LAYERS, H_MASTER, H_VALS, H_OFF_VALS,
            H_MODS, H_OFF_MODS, H_KEYLISTS, H_OFF_KEYLISTS, H_OFF_KEYS, H_CURVES, H_OFF_CURVES, H_TRACKS, H_OFF_TRACKS,
            H_BARS, H_OFF_BARS, H_OFF_PALETTE, H_OFF_PALETTE_FROM, H_HANDOVER_MS, H_COLORS, H_OFF_COLORS, H_SIZE,
            H_BEATS, H_OFF_BEATS, H_PALETTES, H_OFF_PALETTES, H_CELLS, H_OFF_CELLS, H_PARTS, H_OFF_PARTS, H_STICKS, H_WORDS };

struct Pack {
  const uint8_t* p = nullptr;
  // The song played before this one, when the player knows it: its palette (that pack's
  // palette()). This song's colours start there and move to its own over handoverMs(). Takes
  // the place of a palette baked into the pack (compile.mjs --after).
  const uint16_t* cameFrom = nullptr;
  uint32_t h(int i) const { uint32_t v; memcpy(&v, p + 4 * i, 4); return v; }
  bool ok() const { return p && h(H_MAGIC) == MAGIC; }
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

// ---------- small maths ----------

const int32_t ONE = 65536;

// The Composer's hash (engine/noise.js), so sparkles, the haze and "one stick at random" fall
// where they fall there.
inline uint32_t hashInt(uint32_t a, uint32_t b = 0, uint32_t c = 0, uint32_t d = 0) {
  uint32_t h = (a * 0x27d4eb2du) ^ (b * 0x165667b1u);
  h = ((h ^ (h >> 15)) * 0x2c1b3c6du) ^ (c * 0x9e3779b1u);
  h = ((h ^ (h >> 12)) * 0x297a2d39u) ^ (d * 0x85ebca77u);
  h = (h ^ (h >> 15)) * 0x2c1b3c6du;
  h ^= h >> 13;
  return h;
}

// exp(-u) for u = 0, 1/32 ... 8, 65536 = 1 (made by s2pack.py --tables)
static const uint16_t EXPN[257] = {
#include "score2_expn.inc"
};
// exp(-u), u with 65536 = 1; 0 from u = 8 on.
inline int32_t expn(int64_t u) {
  if (u <= 0) return ONE;
  if (u >= 8 * (int64_t)ONE) return 0;
  const int32_t i = (int32_t)(u >> 11), f = (int32_t)(u & 2047);
  const int32_t a = i == 0 ? ONE : EXPN[i], b = EXPN[i + 1];
  return a + (((b - a) * f) >> 11);
}

// cos of a turn: phase 0..65535 is once round. Out: -32768..32768. (table: s2pack.py --tables)
static const int16_t COSQ[257] = {
#include "score2_cos.inc"
};
inline int32_t cosTurn(uint32_t phase) {
  phase &= 0xFFFF;
  const int32_t i = (int32_t)(phase >> 8), f = (int32_t)(phase & 255);
  const int32_t a = COSQ[i], b = COSQ[i + 1];
  return (a + (((b - a) * f) >> 8)) * 2;
}
// r ^ 1.4 for r = 0..1 (65536 = 1): how a firework spark fades
static const uint16_t POW14[65] = {
#include "score2_pow14.inc"
};
inline int32_t pow14(int32_t r) {
  if (r <= 0) return 0;
  if (r >= ONE) return ONE;
  const int32_t i = r >> 10, f = r & 1023;
  const int32_t a = POW14[i], b = i == 63 ? ONE : POW14[i + 1];
  return a + (((b - a) * f) >> 10);
}

// The engine's soft edge: 1 inside (d <= 0), 0 from `soft` outside on, a smooth step between.
inline int32_t inside(int64_t d, int32_t soft) {
  if (d <= 0) return ONE;
  if (soft <= 0 || d >= soft) return 0;
  // one division a pixel, and only on an edge: 32-bit when the edge is narrower than the stick
  const uint64_t u = (uint64_t)ONE - (soft < ONE ? (uint64_t)(((uint32_t)d << 16) / (uint32_t)soft) : (uint64_t)((d << 16) / soft));
  const uint64_t u2 = (u * u) >> 16;
  return (int32_t)((u2 * (3 * (uint64_t)ONE - 2 * u)) >> 16);
}

inline int32_t clampi(int64_t v, int32_t lo, int32_t hi) { return v < lo ? lo : (v > hi ? hi : (int32_t)v); }

// a * 65536 / b. On the stick a 64-bit division is a library call and a 32-bit one is one
// instruction: the common case (a small age over a decay) is done in 32 bits, with the same result.
inline int64_t ratio16(int64_t a, int32_t b) {
  if (a >= 0 && a < 32768 && b > 0) return (int64_t)(((uint32_t)a << 16) / (uint32_t)b);
  return (a << 16) / b;
}

// ---------- reading the pack ----------

inline int32_t keysAt(const Pack& P, int list, int32_t t) {
  const KeyList& L = P.keyLists()[list];
  const Key* k = P.keys() + L.first;
  if (L.count == 0) return 0;
  if (t <= k[0].t) return k[0].v;
  if (t >= k[L.count - 1].t) return k[L.count - 1].v;
  uint32_t lo = 0, hi = L.count - 1;            // k[lo].t <= t < k[hi].t
  while (hi - lo > 1) { const uint32_t mid = (lo + hi) >> 1; if (k[mid].t <= t) lo = mid; else hi = mid; }
  const int32_t span = k[hi].t - k[lo].t;
  return k[lo].v + (int32_t)(((int64_t)(k[hi].v - k[lo].v) * (t - k[lo].t)) / (span > 0 ? span : 1));
}

// A curve at time t, 0..65536, straight between its steps (as the Composer reads its curves).
inline int32_t curveAt(const Pack& P, int ci, int32_t t) {
  const Curve& c = P.curves()[ci];
  if (c.count == 0) return 0;
  const uint8_t* d = P.p + c.off;
  const int32_t rel = t - c.startMs;
  if (rel <= 0) return d[0] * 257 + (d[0] >> 7);
  const uint32_t i = (uint32_t)rel / c.hopMs;
  if (i >= c.count - 1) return d[c.count - 1] * 257 + (d[c.count - 1] >> 7);
  const int32_t f = (int32_t)((uint32_t)rel - i * c.hopMs);
  const int32_t v = d[i] * (int32_t)c.hopMs + ((int32_t)d[i + 1] - (int32_t)d[i]) * f;   // byte * hop, 0 .. 255 * hop
  if (c.hopMs <= 256) return (int32_t)(((uint32_t)v * 65536u) / (255u * c.hopMs));       // fits 32 bits
  return (int32_t)(((int64_t)v * 65536) / (255 * (int32_t)c.hopMs));
}

// A val at time t for the stick at x (0..65536 across the line): its keys or its constant, with
// its curve added in (base + gain * curve) or multiplied in. The curve is read later the further
// along the line the stick is (lagX ms for the whole line), from the other end when reversed.
inline int32_t valAt(const Pack& P, int vi, int32_t t, int32_t x) {
  if (vi < 0) return 0;
  const Val& v = P.vals()[vi];
  int32_t base = v.keys >= 0 ? keysAt(P, v.keys, t) : v.base;
  if (v.curve < 0) return base;
  const int32_t xx = (v.flags & VAL_REVERSE) ? ONE - x : x;
  const int32_t c = curveAt(P, v.curve, t - (int32_t)(((int64_t)v.lagX * xx) >> 16));
  const int32_t gc = (int32_t)(((int64_t)v.gain * c) >> 16);
  return (v.flags & VAL_MUL) ? (int32_t)(((int64_t)base * gc) >> 16) : base + gc;
}

// The newest event of a track at or before t: its index, or -1.
inline int32_t lastEvent(const Pack& P, const Track& tr, int32_t t) {
  const uint8_t* d = P.p + tr.off;
  int32_t lo = -1, hi = (int32_t)tr.count;      // event[lo].t <= t < event[hi].t
  while (hi - lo > 1) {
    const int32_t mid = (lo + hi) >> 1;
    uint32_t e; memcpy(&e, d + 4 * mid, 4);
    if ((int32_t)(e >> 8) <= t) lo = mid; else hi = mid;
  }
  return lo;
}
inline void eventAt(const Pack& P, const Track& tr, int32_t i, int32_t* t, int32_t* strength) {
  uint32_t e; memcpy(&e, P.p + tr.off + 4 * i, 4);
  *t = (int32_t)(e >> 8);
  *strength = (int32_t)(e & 255) * 257;          // 0..65535
}

// Bars (or beats) as a number at time t, 65536 a bar, 0 at the first bar line; the nearest bar
// carries on before the first and after the last.
inline int64_t gridAt(const int32_t* g, int32_t n, int32_t t);
inline int64_t barAt(const Pack& P, int32_t t) { return gridAt(P.bars(), (int32_t)P.h(H_BARS), t); }
inline int64_t beatAt(const Pack& P, int32_t t) { return gridAt(P.beats(), (int32_t)P.h(H_BEATS), t); }
inline int64_t gridAt(const int32_t* g, int32_t n, int32_t t) {
  if (n < 2) return 0;
  if (t < g[0]) return ((int64_t)(t - g[0]) << 16) / (g[1] - g[0]);
  if (t >= g[n - 1]) return ((int64_t)(n - 1) << 16) + ((int64_t)(t - g[n - 1]) << 16) / (g[n - 1] - g[n - 2]);
  int32_t lo = 0, hi = n - 1;
  while (hi - lo > 1) { const int32_t mid = (lo + hi) >> 1; if (g[mid] <= t) lo = mid; else hi = mid; }
  return ((int64_t)lo << 16) + ((int64_t)(t - g[lo]) << 16) / (g[lo + 1] - g[lo]);
}

// ---------- one frame of one stick ----------

// What a picture may leave out when it takes too long to work out (Load, below).
enum Skip : uint32_t {
  SKIP_HAZE = 1,   // the haze layers: the faintest thing in a picture
  SKIP_HALF = 2,   // every second pixel worked out, each shown on two LEDs
};

struct Frame {
  const Pack* P;
  int32_t t;
  int stick, sticks, pixels;     // this stick's place 0..sticks-1, and its LEDs
  int32_t x;                     // the same across the line, 0..65536
  uint32_t step24;               // 2^24 / pixels
  int32_t* acc;                  // pixels * 3: r, g, b of light, 1 << 20 = full (more is allowed)
  const uint16_t* lut;           // the palette in use, 256 * 3
  int32_t mixFrom;               // how much of the song before is still in the colours, 0..65536
  int64_t bar, beat;             // barAt(t), beatAt(t)
  uint16_t* field;               // pixels: one layer's own picture while it is put together (fireworks)
  uint32_t skip;                 // Skip bits: what this picture leaves out
};
inline int32_t yOf(const Frame& f, int j) { return (int32_t)(((uint32_t)j * f.step24 + (f.step24 >> 1)) >> 8); }
// The pixels a span of heights [lo, hi) covers.
inline void span(const Frame& f, int64_t lo, int64_t hi, int* j0, int* j1) {
  int64_t a = (lo * f.pixels) >> 16, b = ((hi * f.pixels) >> 16) + 1;
  *j0 = (int)(a < 0 ? 0 : (a > f.pixels ? f.pixels : a));
  *j1 = (int)(b < 0 ? 0 : (b > f.pixels ? f.pixels : b));
}

// What a modifier makes of this stick: 0..65536 (more for a strong hit is not possible: strengths
// are at most 1).
inline int32_t modAmp(const Frame& f, int mi, int32_t gate) {
  if (mi < 0) return ONE;
  const Pack& P = *f.P;
  const Mod& m = P.mods()[mi];
  const int S = f.sticks;
  switch (m.kind) {
    case MOD_HIT: case MOD_RIPPLE: {
      const Track& tr = P.tracks()[m.track];
      const int32_t decay = m.a > 0 ? m.a : 1, life = decay * 6;
      int32_t best = 0;
      int n = 0;
      for (int32_t i = lastEvent(P, tr, f.t); i >= 0 && n < 48; i--, n++) {
        int32_t at, k;
        eventAt(P, tr, i, &at, &k);
        const int32_t age = f.t - at;
        if (age >= life || at < gate) break;
        int32_t e = expn(ratio16(age, decay));
        if (m.kind == MOD_RIPPLE) {
          // a front leaving the middle of the line: b line widths a second, c wide
          const int64_t front = ((int64_t)m.b * age) / 1000;
          int64_t d = (f.x > 32768 ? f.x - 32768 : 32768 - f.x) - front;
          d = (d << 16) / (m.c > 0 ? m.c : 1);
          e = (int32_t)(((int64_t)e * expn((d * d) >> 16)) >> 16);
        } else {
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
        }
        e = (int32_t)(((int64_t)e * k) >> 16);
        if (e > best) best = e;
      }
      return best;
    }
    case MOD_SWEEP: {
      // a bar of light crossing the line once every `a` bars (mode 0) or `a` times a bar (mode 1)
      const int64_t q = m.mode == 0 ? f.bar / (m.a > 0 ? m.a : 1) : f.bar * (m.a > 0 ? m.a : 1);
      const int32_t pos = (int32_t)(q & 0xFFFF);
      const int64_t ctr = -(m.b / 2) - m.c + (((int64_t)pos * (ONE + m.b + 2 * (int64_t)m.c)) >> 16);
      const int64_t d = (f.x > ctr ? f.x - ctr : ctr - f.x) - m.b / 2;
      return inside(d, m.c);
    }
    case MOD_SLAM: {
      // full for a ms after the newest trigger, gone b ms later; mode ST_ALTERNATE: on every other
      // stick, the two halves swapping at each trigger
      const Track& tr = P.tracks()[m.track];
      const int32_t i = lastEvent(P, tr, f.t);
      if (i < 0) return 0;
      int32_t at, k;
      eventAt(P, tr, i, &at, &k);
      const int32_t age = f.t - at;
      if (age > m.a + m.b || (age > m.a && m.b <= 0)) return 0;
      if (m.mode == ST_ALTERNATE && ((f.stick + i + m.c) & 1)) return 0;
      if (k >= 65535) k = ONE;
      return age <= m.a ? k : (int32_t)(((int64_t)k * (m.a + m.b - age)) / m.b);
    }
    case MOD_VAL: {
      const int32_t v = valAt(P, m.val, f.t, f.x);
      return v < 0 ? 0 : v;
    }
    case MOD_INOUT: {
      // the sticks within p of the middle of the line
      const int32_t p = valAt(P, m.val, f.t, f.x);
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
inline void inkAt(const Ink& k, int32_t y, uint32_t c[3]) {
  if (!k.along) { c[0] = k.rgb[0]; c[1] = k.rgb[1]; c[2] = k.rgb[2]; return; }
  const int32_t u = clampi(k.off + (((int64_t)y * k.scale) >> 12), 0, ONE);
  const uint16_t* e = k.lut + (((uint32_t)u * k.last + 32768u) >> 16) * 3;
  c[0] = e[0]; c[1] = e[1]; c[2] = e[2];
}
// Adds weight w (65536 = 1) times amp (4096 = 1) of the ink to pixel j.
inline void put(const Frame& f, const Ink& k, int j, int32_t y, uint32_t w, uint32_t amp) {
  S2_COUNT(puts);
  if (w > 65536u) w = 65536u;
  uint32_t W = (w * amp) >> 16;                  // 65536 * 32767 fits 32 bits
  if (!W) return;
  if (W > 32767) W = 32767;
  uint32_t c[3];
  inkAt(k, y, c);
  int32_t* a = f.acc + j * 3;
  if (k.over) {
    // "over": the layer's colour takes the place of what is there, as far as its weight goes
    if (W > 4096) W = 4096;
    for (int q = 0; q < 3; q++) a[q] += (int32_t)((((int64_t)c[q] << 4) - a[q]) * (int32_t)W >> 12);
    return;
  }
  a[0] += (int32_t)((c[0] * W) >> 8); a[1] += (int32_t)((c[1] * W) >> 8); a[2] += (int32_t)((c[2] * W) >> 8);
}

// A block program's value for block k of this stick at time t, 0..65536.
struct Cells { const uint8_t* a; const uint8_t* b; int32_t mix; int first; bool bits; };   // b and mix: the frame it moves toward (lerp)
inline bool cellsAt(const Frame& f, const CellTrack& ct, Cells* out) {
  const Pack& P = *f.P;
  if (ct.count == 0) return false;
  const uint8_t* times = P.p + ct.offTimes;
  int32_t lo = -1, hi = (int32_t)ct.count;
  while (hi - lo > 1) {
    const int32_t mid = (lo + hi) >> 1;
    int32_t tm; memcpy(&tm, times + 4 * mid, 4);
    if (tm <= f.t) lo = mid; else hi = mid;
  }
  if (lo < 0) return false;
  const int sticks = ct.cells / ct.n, s = f.stick < sticks ? f.stick : sticks - 1;
  const uint8_t* data = P.p + ct.offData;
  out->bits = (ct.flags & CELL_BITS) != 0;
  out->first = s * ct.n;
  const uint32_t size = out->bits ? (ct.cells + 7u) / 8u : ct.cells;
  out->a = data + (uint32_t)lo * size;
  out->b = nullptr; out->mix = 0;
  if ((ct.flags & CELL_LERP) && lo + 1 < (int32_t)ct.count) {
    int32_t t0, t1; memcpy(&t0, times + 4 * lo, 4); memcpy(&t1, times + 4 * (lo + 1), 4);
    out->b = data + (uint32_t)(lo + 1) * size;
    out->mix = t1 > t0 ? (int32_t)(((int64_t)(f.t - t0) << 16) / (t1 - t0)) : 0;
  }
  return true;
}
inline int32_t cellValue(const Cells& c, int k) {
  const int i = c.first + k;
  if (c.bits) return ((c.a[i >> 3] >> (i & 7)) & 1) ? ONE : 0;
  const int32_t a = c.a[i] * 257 + (c.a[i] >> 7);
  if (!c.b) return a;
  const int32_t b = c.b[i] * 257 + (c.b[i] >> 7);
  return a + (int32_t)(((int64_t)(b - a) * c.mix) >> 16);
}
// Lit from the floor (0), the top (1) or the middle (2) up to u blocks: how much of block k of n.
inline int32_t rowValue(int32_t u, int k, int n, int from) {
  const int d = from == 1 ? n - 1 - k : (from == 2 ? (k < n / 2 ? n / 2 - 1 - k : k - n / 2) : k);
  const int32_t r = u - (d << 16);
  return r >= ONE ? ONE : (r > 0 ? r : 0);
}
// A firework dot on the layer's own picture: brightness b at pixel j, 0.45 b on the pixels beside it.
inline void dot(const Frame& f, int32_t y, int32_t b, int* lo, int* hi) {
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
inline float lattice(int32_t x, int32_t y, int32_t z, uint32_t seed) { return hashInt((uint32_t)x, (uint32_t)y, (uint32_t)z, seed) * (1.0f / 4294967296.0f); }
inline float vnoise3(float x, float y, float z, uint32_t seed) {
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
inline void hazeColumn(const Frame& f, const Layer& L, int32_t out[33]) {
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
inline void draw(const Frame& f, const Layer& L, uint32_t amp, int32_t gate) {
  const Pack& P = *f.P;
  const int n = f.pixels;
  (void)gate;
  if (L.blend == MASK) {
    // a mask multiplies what is there: m at each pixel, 65536 = leave it
    if (L.shape == SCALAR) {
      const int32_t m = clampi(valAt(P, L.p0, f.t, f.x), 0, ONE);
      if (m >= ONE) return;
      for (int i = 0; i < n * 3; i++) f.acc[i] = (int32_t)(((int64_t)f.acc[i] * m) >> 16);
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
  ink.over = L.blend == OVER;
  ink.lut = f.lut;
  ink.last = 255;
  ink.off = (int32_t)L.palOff << 4;
  ink.scale = L.palScale;
  ink.rgb[0] = ink.rgb[1] = ink.rgb[2] = 0;
  if ((L.colorMode == PAL_Y || L.colorMode == PAL_X) && L.colorIdx > 0) {
    const Pal& pl = P.palettes()[L.colorIdx - 1];
    ink.lut = (const uint16_t*)(P.p + pl.off);
    ink.last = pl.count - 1;
  }
  if (L.colorMode == PAL_X) {
    const uint16_t* e = ink.lut + (((uint32_t)f.x * ink.last + 32768u) >> 16) * 3;
    for (int k = 0; k < 3; k++) ink.rgb[k] = e[k];
  } else if (L.colorMode == SOLID) {
    const uint16_t* c = P.colors() + L.colorIdx * 4;
    for (int k = 0; k < 3; k++) ink.rgb[k] = c[k];
    if (f.mixFrom > 0 && P.paletteFrom() && c[3] < 256) {
      // the song before is still in the colours: its palette at this colour's place in ours
      const uint16_t* was = P.paletteFrom() + c[3] * 3;
      for (int k = 0; k < 3; k++) ink.rgb[k] = (uint16_t)(c[k] + (((int32_t)was[k] - (int32_t)c[k]) * (int64_t)f.mixFrom >> 16));
    }
  } else if (L.colorMode == PAL_T) {
    const int32_t u = clampi(valAt(P, L.p2, f.t, f.x), 0, ONE);
    const uint16_t* e = f.lut + (((uint32_t)u * 255u + 32768u) >> 16) * 3;
    for (int k = 0; k < 3; k++) ink.rgb[k] = e[k];
  }

  switch (L.shape) {
    case FILL: {
      // lit from the floor (a = 1: from the top) to height p0, with an edge `soft` wide
      const int32_t h = valAt(P, L.p0, f.t, f.x);
      const int64_t e = (((int64_t)h * (ONE + L.soft)) >> 16) - L.soft;
      for (int j = 0; j < n; j++) {
        const int32_t y = yOf(f, j);
        const int64_t d = (L.a ? ONE - y : y) - e;
        if (d >= L.soft) { if (L.a) continue; else break; }
        put(f, ink, j, y, (uint32_t)inside(d, L.soft), amp);
      }
    } break;
    case BAND: {
      const int32_t yc = valAt(P, L.p0, f.t, f.x), hw = valAt(P, L.p1, f.t, f.x) / 2;
      int j0, j1;
      span(f, (int64_t)yc - hw - L.soft, (int64_t)yc + hw + L.soft, &j0, &j1);
      for (int j = j0; j < j1; j++) {
        const int32_t y = yOf(f, j);
        const int64_t d = (y > yc ? y - yc : yc - y) - hw;
        put(f, ink, j, y, (uint32_t)inside(d, L.soft), amp);
      }
    } break;
    case FULL:
      for (int j = 0; j < n; j++) put(f, ink, j, yOf(f, j), ONE, amp);
      break;
    case VOICE: {
      // a soft band at height p0 whose size and brightness are the vocal level p1 (a = how much it widens)
      const int32_t raw = valAt(P, L.p1, f.t, f.x);
      const int32_t v = (int32_t)(((int64_t)(raw - 7864) << 16) / 57672);       // (level - 0.12) / 0.88
      if (v <= 0) break;
      const int32_t y0 = valAt(P, L.p0, f.t, f.x);
      const int32_t sigma = 3277 + (int32_t)(((int64_t)L.a * v) >> 16);          // 0.05 + size * v
      const int64_t inv = ((int64_t)1 << 32) / sigma;                            // one division a frame, none a pixel
      int j0, j1;
      span(f, (int64_t)y0 - 3 * (int64_t)sigma, (int64_t)y0 + 3 * (int64_t)sigma, &j0, &j1);
      for (int j = j0; j < j1; j++) {
        const int32_t y = yOf(f, j);
        const int64_t q = ((int64_t)(y - y0) * inv) >> 16;
        const uint32_t w = (uint32_t)(((int64_t)v * expn((q * q) >> 16)) >> 16);
        put(f, ink, j, y, w, amp);
      }
    } break;
    case POINTS: {
      // notes as points of light: each at its own place across the line and up the stick, fading (b ms)
      const Track& tr = P.tracks()[L.a];
      const int32_t decay = L.b > 0 ? L.b : 1, size = L.c > 0 ? L.c : 1;
      int32_t sx = f.sticks > 1 ? 39322 / (f.sticks - 1) : 39322;               // max(0.12, 0.6 / (sticks - 1))
      if (sx < 7864) sx = 7864;
      const int64_t inv = ((int64_t)1 << 32) / size;
      const uint8_t* xy = P.p + tr.offXY;
      for (int32_t i = lastEvent(P, tr, f.t); i >= 0; i--) {
        int32_t at, k;
        eventAt(P, tr, i, &at, &k);
        const int32_t age = f.t - at;
        if (age >= decay * 5) break;
        const int32_t ex = xy[2 * i] * 257, ey = xy[2 * i + 1] * 257;
        const int64_t dx = ((int64_t)(f.x - ex) << 16) / sx;
        const int32_t a = (int32_t)(((int64_t)k * expn(ratio16(age, decay) + ((dx * dx) >> 16))) >> 16);
        if (a < 16) continue;
        int j0, j1;
        span(f, (int64_t)ey - 3 * (int64_t)size, (int64_t)ey + 3 * (int64_t)size, &j0, &j1);
        for (int j = j0; j < j1; j++) {
          const int32_t y = yOf(f, j);
          const int64_t q = ((int64_t)(y - ey) * inv) >> 16;
          put(f, ink, j, y, (uint32_t)(((int64_t)a * expn((q * q) >> 16)) >> 16), amp);
        }
      }
    } break;
    case SPARKLE: {
      // single pixels that flash and fade: p0 the share lit, a ms each lasts; c: fewer toward the floor
      const int32_t dens = valAt(P, L.p0, f.t, f.x);
      if (dens <= 0) break;
      const uint32_t thr = dens >= ONE ? 0xFFFFFFFFu : (uint32_t)dens << 16;
      // times here in 1/256 ms, in 32 bits (good for songs up to 4 hours and lives up to 60 s):
      // every pixel costs two hashes and one 32-bit division, a lit one a 64-bit division more
      const uint32_t life = L.a < 10 ? 10u : (L.a > 60000 ? 60000u : (uint32_t)L.a), seed = (uint32_t)L.b;
      const uint32_t t8 = (uint32_t)(f.t > 0 ? f.t : 0) << 8, life8 = life << 8;
      const uint32_t base = (uint32_t)(f.stick * n);
      for (int j = 0; j < n; j++) {
        S2_COUNT(sparks);
        const uint32_t i = base + (uint32_t)j;
        const uint32_t tt = t8 + (uint32_t)(((uint64_t)hashInt(i, seed, 11) * life8) >> 32);
        const uint32_t k = tt / life8;
        if (hashInt(i, k, seed, 13) >= thr) continue;
        const int32_t a = ONE - (int32_t)(((uint64_t)(tt - k * life8) << 16) / life8);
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
      if (!cellsAt(f, P.cellTracks()[L.a], &cells)) break;
      const int nb = L.b;
      const int32_t g2 = L.c / 2;
      const int32_t hole = L.p0 >= 0 ? (int32_t)(((int64_t)clampi(valAt(P, L.p0, f.t, f.x), 0, ONE) * g2) >> 16) : 0;
      const int32_t rows = L.p1 >= 0 ? valAt(P, L.p1, f.t, f.x) : -1;
      int kNow = -1;
      uint32_t w = 0;
      for (int j = 0; j < n; j++) {
        const int32_t y = yOf(f, j);
        const uint32_t u = (uint32_t)y * (uint32_t)nb;
        int k = (int)(u >> 16);
        if (k > nb - 1) k = nb - 1;
        const int32_t fr = (int32_t)(u - ((uint32_t)k << 16));
        if (fr < g2 || fr > ONE - g2) continue;
        if (hole > 0 && (fr > 32768 ? fr - 32768 : 32768 - fr) < hole) continue;
        if (rows >= 0 && L.d > 0) {
          const int32_t fr2 = (int32_t)(((uint32_t)y * (uint32_t)L.d) & 0xFFFF);
          if (y < ONE && (fr2 < L.soft / 2 || fr2 > ONE - L.soft / 2)) continue;
        }
        if (k != kNow) {
          kNow = k;
          w = (uint32_t)cellValue(cells, k);
          if (rows >= 0) w = (uint32_t)(((uint64_t)w * (uint32_t)rowValue(rows, L.d > 0 ? k * L.d / nb : k, L.d > 0 ? L.d : nb, 0)) >> 16);
        }
        if (w) put(f, ink, j, y, w, amp);
      }
    } break;
    case ROWS: {
      // blocks lit from the floor, the top or the middle (a) up to p0 blocks
      const int nb = L.b;
      const int32_t g2 = L.c / 2, cnt = valAt(P, L.p0, f.t, f.x);
      if (cnt <= 0) break;
      int kNow = -1;
      uint32_t w = 0;
      for (int j = 0; j < n; j++) {
        const int32_t y = yOf(f, j);
        const uint32_t u = (uint32_t)y * (uint32_t)nb;
        int k = (int)(u >> 16);
        if (k > nb - 1) k = nb - 1;
        const int32_t fr = (int32_t)(u - ((uint32_t)k << 16));
        if (fr < g2 || fr > ONE - g2) continue;
        if (k != kNow) { kNow = k; w = (uint32_t)rowValue(cnt, k, nb, L.a); }
        if (w) put(f, ink, j, y, w, amp);
      }
    } break;
    case SLATS: {
      // blocks that turn: a block seen edge on is thin, face on it is full; its two faces can be
      // two layers (b >> 8: 1 front, 2 back). a: what turns them, d: what slides the whole stack.
      const int nb = L.b & 255, face = (L.b >> 8) & 3;
      int32_t cosv[32];
      const Mod* ang = L.a >= 0 ? &P.mods()[L.a] : nullptr;
      for (int k = 0; k < nb && k < 32; k++) {
        if (!ang) { cosv[k] = ONE; continue; }
        if (ang->kind == PRG_FLIPS) {
          // every trigger turns each block half a turn, stick after stick (b ms for the line) and
          // block after block (c ms each), the other way round at each trigger
          const Track& tr = P.tracks()[ang->track];
          const int32_t i = lastEvent(P, tr, f.t);
          if (i < 0) { cosv[k] = ONE; continue; }
          int32_t at, str;
          eventAt(P, tr, i, &at, &str);
          const int32_t xx = (i & 1) ? ONE - f.x : f.x;
          const int32_t q = f.t - at - (int32_t)(((int64_t)xx * ang->b) >> 16) - k * ang->c;
          int32_t e = q <= 0 ? 0 : (q >= ang->a ? ONE : (int32_t)(((int64_t)q << 16) / ang->a));
          e = (int32_t)(((int64_t)e * e >> 16) * (3 * (int64_t)ONE - 2 * (int64_t)e) >> 16);
          cosv[k] = cosTurn((uint32_t)(i * 32768 + (e >> 1)));
        } else {
          // PRG_SPIN: once round every a beats, neighbours the other way, a wave along the line (b) and up the stick (c)
          int64_t turn = (f.beat << 16) / (ang->a > 0 ? ang->a : ONE);
          if (ang->mode && (k & 1)) turn = -turn;
          turn += ((int64_t)f.x * ang->b >> 16) + (int64_t)k * ang->c;
          cosv[k] = cosTurn((uint32_t)(turn & 0xFFFF));
        }
      }
      int32_t sh = 0;
      if (L.d >= 0) {
        const Mod& wv = P.mods()[L.d];
        const int64_t turn = (f.beat << 16) / (wv.b > 0 ? wv.b : ONE) + (wv.mode ? -1 : 1) * (((int64_t)f.stick << 16) / (f.sticks > 0 ? f.sticks : 1));
        sh = (int32_t)(((int64_t)wv.a * cosTurn((uint32_t)((turn - 16384) & 0xFFFF))) >> 16);
      }
      const int32_t hole = L.p0 >= 0 ? (int32_t)(((int64_t)clampi(valAt(P, L.p0, f.t, f.x), 0, ONE) * (L.c / 2)) >> 16) : 0;
      const int32_t open2 = (ONE - L.c) / 2;
      for (int j = 0; j < n; j++) {
        const int32_t y = yOf(f, j);
        const int64_t u = (int64_t)y * nb - sh;
        const int64_t fl = u >> 16;
        int k = (int)(fl % nb);
        if (k < 0) k += nb;
        const int32_t fr = (int32_t)(u - (fl << 16)), off = fr > 32768 ? fr - 32768 : 32768 - fr;
        const int32_t cv = cosv[k], a = cv < 0 ? -cv : cv;
        const int32_t half = (int32_t)(((int64_t)open2 * (a > L.soft ? a : L.soft)) >> 16);
        if (off > half) continue;
        if (hole > 0 && off < hole && a > 32768) continue;
        if (face && (face == 1) != (cv >= 0)) continue;
        put(f, ink, j, y, (uint32_t)(26214 + (int32_t)(((int64_t)39322 * a) >> 16)), amp);
      }
    } break;
    case BLOB: {
      // one soft light at (p0 across the line, p1 up the stick), a wide across and b tall
      const int32_t xc = valAt(P, L.p0, f.t, f.x), yc = valAt(P, L.p1, f.t, f.x);
      const int64_t dx = ((int64_t)(f.x - xc) << 16) / (L.a > 6 ? L.a : 6);
      const int32_t ax = expn((dx * dx) >> 16);
      if (ax < 16) break;
      const int32_t ry = L.b > 6 ? L.b : 6;
      const int64_t inv = ((int64_t)1 << 32) / ry;
      int j0, j1;
      span(f, (int64_t)yc - 3 * (int64_t)ry, (int64_t)yc + 3 * (int64_t)ry, &j0, &j1);
      for (int j = j0; j < j1; j++) {
        const int32_t y = yOf(f, j);
        const int64_t q = ((int64_t)(y - yc) * inv) >> 16;
        put(f, ink, j, y, (uint32_t)(((int64_t)ax * expn((q * q) >> 16)) >> 16), amp);
      }
    } break;
    case STREAK: {
      // every trigger a streak on one stick picked at random: its head crosses the stick in b ms
      // (from the top when down), a tail c long behind it, fading (d ms) once it has arrived
      if (!f.field) break;
      const Track& tr = P.tracks()[L.a];
      const int32_t travel = L.b > 0 ? L.b : 1, decay = (L.d & 0xFFFF) > 0 ? (L.d & 0xFFFF) : 1, len = L.c > 0 ? L.c : 1;
      const bool down = (L.d >> 16) & 1;
      const int64_t invLen = ((int64_t)1 << 32) / len;                         // one division a frame, none a pixel
      const uint32_t seed = (uint32_t)L.soft;
      bool any = false;
      int n2 = 0;
      for (int32_t i = lastEvent(P, tr, f.t); i >= 0 && n2 < 48; i--, n2++) {
        int32_t at, k;
        eventAt(P, tr, i, &at, &k);
        const int32_t age = f.t - at;
        if (age >= travel + decay * 6 || at < gate) break;
        if (f.sticks > 1 && (int)(((uint64_t)hashInt((uint32_t)i, seed, 41) * (uint32_t)f.sticks) >> 32) != f.stick) continue;
        const int32_t hd = age >= travel ? ONE : (int32_t)ratio16(age, travel);
        const int32_t fade = age > travel ? expn(ratio16(age - travel, decay)) : ONE;
        if (!any) { memset(f.field, 0, sizeof(uint16_t) * n); any = true; }
        for (int j = 0; j < n; j++) {
          const int32_t y = down ? ONE - yOf(f, j) : yOf(f, j);
          if (y > hd) continue;
          const int32_t u = ONE - (int32_t)(((int64_t)(hd - y) * invLen) >> 16);
          if (u <= 0) continue;
          const int32_t v = (int32_t)((((int64_t)u * u) >> 16) * fade >> 16);
          const uint16_t v16 = (uint16_t)(v > 65535 ? 65535 : v);
          if (v16 > f.field[j]) f.field[j] = v16;
        }
      }
      if (any) for (int j = 0; j < n; j++) if (f.field[j]) put(f, ink, j, yOf(f, j), f.field[j] + (f.field[j] >> 15), amp);
    } break;
    case TWINKLE: {
      // fairy lights: every note of the track sets off as many single-pixel sparks as its strength
      // byte says, each within 45 ms of the note, at a place of its own on the whole line, gone in
      // under half a second. More notes, more sparks; never bigger ones.
      if (!f.field) break;
      const Track& tr = P.tracks()[L.a];
      bool any = false;
      for (int32_t i = lastEvent(P, tr, f.t); i >= 0; i--) {
        uint32_t e; memcpy(&e, P.p + tr.off + 4 * i, 4);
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
        }
      }
      if (any) for (int j = 0; j < n; j++) if (f.field[j]) put(f, ink, j, yOf(f, j), f.field[j] + (f.field[j] >> 15), amp);
    } break;
    case SPARKS: {
      // baked fireworks: every spark a dot that flies and fades, every rocket a short climbing streak
      if (!f.field) break;
      const PartTrack& pt = P.partTracks()[L.a];
      const Part* parts = (const Part*)(P.p + pt.off);
      int32_t lo = -1, hi = (int32_t)pt.count;
      while (hi - lo > 1) { const int32_t mid = (lo + hi) >> 1; if (parts[mid].t0 <= f.t) lo = mid; else hi = mid; }
      int j0 = n, j1 = 0;
      bool any = false;
      for (int32_t i = lo; i >= 0 && parts[i].t0 > f.t - pt.maxLife; i--) {
        const Part& q = parts[i];
        const int32_t age = f.t - q.t0;
        if (age >= q.life || q.stick != f.stick) continue;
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
    default: break;
  }
}

// The Composer's output stage: values above the knee are pressed smoothly toward full, hue kept.
// In: 1 << 20 = full. Out: 0..65535 of linear light. invSp: 2^32 / (65536 - knee), worked out once a
// frame, so a bright pixel costs one 32-bit division and no 64-bit one.
inline void limit(const int32_t a[3], int32_t knee, int64_t invSp, uint16_t out[3]) {
  int32_t r = a[0] >> 4, g = a[1] >> 4, b = a[2] >> 4;
  if (r < 0) r = 0; if (g < 0) g = 0; if (b < 0) b = 0;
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

// What render() needs to keep: the light sums of one stick and a palette to mix into.
struct Work {
  int32_t* acc = nullptr;        // pixels * 3, given by the caller
  uint16_t* field = nullptr;     // pixels, given by the caller (songs with fireworks need it)
  uint32_t skip = 0;             // Skip bits
  int32_t floor = S2_FLOOR;      // thousandths of full light no pixel goes under while the song plays
  uint16_t lut[256 * 3];
};

// How far the colours are from the song before at time t: 65536 at the start, 0 from
// handoverMs() on and when no song before is known.
inline int32_t mixFromAt(const Pack& P, int32_t t) {
  const int32_t until = P.handoverMs();
  if (!P.paletteFrom() || until <= 0 || t >= until) return 0;
  const int32_t u = t <= 0 ? 0 : (int32_t)(((int64_t)t << 16) / until);
  return ONE - (int32_t)(((int64_t)u * u >> 16) * (3 * (int64_t)ONE - 2 * (int64_t)u) >> 16);
}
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
inline bool render(const Pack& P, int pos, int n, int pixels, int32_t t, Work& w, uint16_t* out) {
  if (!P.ok() || pixels < 1 || !w.acc) return false;
  if (n < 1) n = 1;
  const int leds = pixels;
  if ((w.skip & SKIP_HALF) && pixels >= 8) pixels = (pixels + 1) / 2;
  Frame f;
  f.P = &P; f.t = t; f.sticks = n; f.pixels = pixels;
  f.stick = (pos < 1 ? 1 : (pos > n ? n : pos)) - 1;
  f.x = n == 1 ? 32768 : (int32_t)(((int64_t)f.stick << 16) / (n - 1));
  f.step24 = 16777216u / (uint32_t)pixels;
  f.acc = w.acc;
  f.field = w.field;
  f.skip = w.skip;
  f.bar = barAt(P, t);
  f.beat = beatAt(P, t);
  memset(w.acc, 0, sizeof(int32_t) * pixels * 3);
  // the colours start from the song before and move to this song's own over the opening
  f.lut = P.palette();
  f.mixFrom = mixFromAt(P, t);
  if (f.mixFrom > 0) {
    const int32_t e = ONE - f.mixFrom;
    const uint16_t* a = P.paletteFrom(), *b = P.palette();
    for (int i = 0; i < 768; i++) w.lut[i] = (uint16_t)(a[i] + (((int32_t)b[i] - (int32_t)a[i]) * (int64_t)e >> 16));
    f.lut = w.lut;
  }
  const Scene* sc = P.scenes();
  const Layer* ly = P.layers();
  const int scenes = (int)P.h(H_SCENES), master = (int)P.h(H_MASTER), layers = (int)P.h(H_LAYERS);
  for (int s = 0; s <= scenes; s++) {
    int first, count;
    int32_t gate, lv;
    if (s < scenes) {
      if (t < sc[s].from || t >= sc[s].end) continue;
      first = sc[s].first; count = sc[s].count; gate = sc[s].gate;
      lv = valAt(P, sc[s].level, t, f.x);
      if (lv > 0 && sc[s].mask) lv = (int32_t)(((int64_t)lv * modAmp(f, sc[s].mask - 1, gate)) >> 16);
      if (lv <= 0) continue;
    } else { first = layers - master; count = master; gate = -50; lv = ONE; }
    for (int i = first; i < first + count; i++) {
      const Layer& L = ly[i];
      S2_COUNT(layers);
      int64_t amp = L.blend == MASK ? ONE : ((int64_t)valAt(P, L.level, t, f.x) * lv) >> 16;
      if (amp <= 0) continue;
      if (L.mod0 >= 0) amp = (amp * modAmp(f, L.mod0, gate)) >> 16;
      if (amp > 0 && L.mod1 >= 0) amp = (amp * modAmp(f, L.mod1, gate)) >> 16;
      if (amp <= 0) continue;
      draw(f, L, (uint32_t)clampi(amp >> 4, 0, 32767), gate);
    }
  }
  const int32_t knee = (int32_t)P.h(H_KNEE);
  const bool inSong = t >= 0 && t < (int32_t)P.h(H_DURATION);
  const int64_t invSp = knee > 0 && knee < ONE ? ((int64_t)1 << 32) / (ONE - knee) : 0;
  for (int j = 0; j < pixels; j++) limit(w.acc + j * 3, knee, invSp, out + j * 3);
  if (w.floor > 0 && inSong) {
    // the floor: one of the song's colours (the palette six tenths up, as bright as it goes),
    // at w.floor thousandths; a pixel that is brighter in a channel keeps what it has
    uint16_t c[3];
    paletteAt(P, f.mixFrom, 153, c);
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

// When a picture took too long (S2_BUDGET_US): less is drawn, at once, for at least RECOVER_MS;
// then a step back when a picture takes under half the budget. Level 1 leaves the haze out,
// level 2 also works out every second pixel only.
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
  if (!p || ((uintptr_t)p & 3) || size < 4u * H_WORDS || (size & 3)) return false;
  Pack P;
  P.p = p;
  if (P.h(H_MAGIC) != MAGIC || P.h(H_SIZE) != size) return false;
  if (P.h(H_DURATION) == 0 || P.h(H_DURATION) > 4u * 3600u * 1000u) return false;
  // a table of `count` records of `rec` bytes at the offset in header word `word`
  struct In {
    const Pack& P; uint32_t size;
    bool span(uint32_t off, uint64_t bytes, uint32_t align) const { return off >= 4u * H_WORDS && off <= size && (off & (align - 1)) == 0 && bytes <= size - off; }
    bool table(int word, uint64_t count, uint32_t rec, uint32_t align = 4) const { return span(P.h(word), count * rec, align); }
  } in = {P, size};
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
  for (uint32_t i = 0; i < tracks; i++) {
    const Track& t = P.tracks()[i];
    if (!in.span(t.off, (uint64_t)t.count * 4, 4) || (t.offXY && !in.span(t.offXY, (uint64_t)t.count * 2, 1))) return false;
  }
  for (uint32_t i = 0; i < palettes; i++) { const Pal& q = P.palettes()[i]; if (q.count < 1 || q.count > 4096 || !in.span(q.off, (uint64_t)q.count * 6, 2)) return false; }
  for (uint32_t i = 0; i < cells; i++) {
    const CellTrack& c = P.cellTracks()[i];
    if (c.n < 1 || c.cells < c.n || !in.span(c.offTimes, (uint64_t)c.count * 4, 4)) return false;
    if (!in.span(c.offData, (uint64_t)c.count * ((c.flags & CELL_BITS) ? (c.cells + 7u) / 8u : c.cells), 1)) return false;
  }
  for (uint32_t i = 0; i < parts; i++) { const PartTrack& q = P.partTracks()[i]; if (q.maxLife < 0 || !in.span(q.off, (uint64_t)q.count * sizeof(Part), 4)) return false; }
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
    if (L.shape > TWINKLE || L.blend > OVER || L.colorMode > PAL_X) return false;
    if (!valOk(L.level) || !valOk(L.p0) || !valOk(L.p1) || !valOk(L.p2)) return false;
    if (L.mod0 < -1 || L.mod0 >= (int32_t)mods || L.mod1 < -1 || L.mod1 >= (int32_t)mods) return false;
    if (L.blend == MASK) { if (L.shape != SCALAR && L.shape != COLLAPSE) return false; continue; }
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
      default: break;
    }
  }
  return true;
}

}  // namespace score2ref
