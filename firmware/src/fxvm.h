// Personal effects: an effect that comes as a small file (compile.mjs writes it) and not as
// firmware. check() once when it arrives, then begin() for each picture and draw() for its lights.
// A program only does sums: it has no jumps and no memory of its own, every place it names is
// checked first, and its length is limited, so a damaged or hostile file can draw an ugly picture
// and nothing else. Sixteen lights at a time, so choosing the instruction costs little.
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "effects.h"

namespace fxvm {

enum Op : uint8_t { ADD, SUB, MUL, DIV, MIN, MAX, NEG, ABS, FLOOR, FRAC, SIN, EXP, SQRT, CLAMP, GAUSS, SOFT,
                    LT, LE, SEL, MIX, HASH, NOISE, GLINT, OPS };
static const uint8_t ARGS[OPS] = {2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 3, 3, 3, 2, 4};
static const uint8_t COST[OPS] = {1, 1, 1, 2, 1, 1, 1, 1, 1, 1, 4, 4, 3, 1, 4, 2, 1, 1, 1, 1, 3, 8, 8};
static const int HEAD = 56, INPUTS = 10, VALUES = 128, REGS = 32, RUN = 16, MOST = 2048, WORK = 260;

inline uint32_t crc32(uint32_t crc, const uint8_t* p, size_t n) {
  crc = ~crc;
  while (n--) { crc ^= *p++; for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1))); }
  return ~crc;
}

// "" when the file can be played, else why not.
inline const char* check(const uint8_t* p, size_t n) {
  if (n < (size_t)HEAD || memcmp(p, "SKFX", 4)) return "notAnEffect";
  if (p[4] != 1) return "newer";
  const int nc = p[5], nf = p[6], np = p[7], regs = p[8];
  if (n > (size_t)MOST || n != (size_t)(HEAD + nc * 4 + (nf + np) * 6)) return "badLength";
  uint32_t want; memcpy(&want, p + 52, 4);
  if (crc32(crc32(0, p, 52), p + HEAD, n - HEAD) != want) return "damaged";
  if (!p[12] || p[27] || !p[28] || p[51]) return "badName";
  if (p[12] != 'x' || p[13] != '-' || !p[14] || p[23]) return "badName";   // "x-" and up to 9 more: never a built-in effect's id
  for (int i = 12; i < 28 && p[i]; i++) if (!((p[i] >= 'a' && p[i] <= 'z') || (p[i] >= '0' && p[i] <= '9') || p[i] == '-')) return "badName";
  if (INPUTS + nc + nf > VALUES || nf > 128 || np > 128 || regs < 2 || regs > REGS) return "tooBig";
  for (int i = 0; i < nc; i++) { float f; memcpy(&f, p + HEAD + i * 4, 4); if (!isfinite(f)) return "badProgram"; }
  const uint8_t* c = p + HEAD + nc * 4;
  int ready = INPUTS + nc, work = 0;
  uint32_t set = 3;                                  // registers that hold something: s and dot
  auto good = [&](uint8_t a, bool pixel) { return a < 128 ? a < ready : pixel && a - 128 < regs && ((set >> (a - 128)) & 1); };
  for (int j = 0; j < nf + np; j++, c += 6) {
    const bool pixel = j >= nf;
    if (c[0] >= OPS) return "newer";
    for (int a = 0; a < ARGS[c[0]]; a++) {
      if (!good(c[2 + a], pixel)) return "badProgram";
    }
    if (pixel) {
      if (c[1] < 130 || c[1] - 128 >= regs) return "badProgram";
      set |= 1u << (c[1] - 128);
      work += COST[c[0]];
    } else {
      if (c[1] != ready) return "badProgram";       // one after another
      ready++;
    }
  }
  for (int j = 0; j < 3; j++) if (!good(p[9 + j], true)) return "badProgram";
  return work > WORK ? "tooMuch" : "";
}

inline float soft(float a) { const float v = fx::clamp(a * 1.6f - 0.3f); return v * v * (3.0f - 2.0f * v); }
inline int32_t whole(float x) { return x > -2.1e9f && x < 2.1e9f ? (int32_t)x : 0; }
inline float noise(float x, float y, fx::approx::Cell& k) { return fabsf(x) < 1e9f && fabsf(y) < 1e9f ? fx::approx::noise2(x, y, k) : 0.0f; }
inline float glint(float dot, float rate, float above, float seed, float t, float k) {
  const int32_t d = whole(dot), kk = whole(k), sd = whole(seed);
  const float y = t * rate + fx::hash(d, kk, sd) * 8.0f, slot = fx::flo(y);
  return fx::hash(d, (int32_t)((uint32_t)kk + (uint32_t)sd + 16u), whole(slot)) > above ? fx::approx::sin(fx::PI_F * (y - slot)) : 0.0f;
}

class Player {
 public:
  // A file that passed check(). It is read in place and must stay where it is.
  void use(const uint8_t* p) {
    p_ = p; nc_ = p[5]; nf_ = p[6]; np_ = p[7];
    memcpy(v_ + INPUTS, p + HEAD, nc_ * 4);
    code_ = p + HEAD + nc_ * 4;
  }
  const char* id() const { return (const char*)p_ + 12; }
  const char* name() const { return (const char*)p_ + 28; }

  void begin(const fx::Ctx& c, int n) {
    const float in[INPUTS] = {c.t, (float)c.k, c.gx, (float)c.gn, (float)n, c.ba[0], c.bl[0],
                              c.hasColor ? c.color[0] : 1.0f, c.hasColor ? c.color[1] : 0.08f, c.hasColor ? c.color[2] : 0.5f};
    memcpy(v_, in, sizeof in);
    n_ = n; grain_ = fx::grain(n); step_ = n > 1 ? 1.0f / (float)(n - 1) : 0.0f;
    for (int j = 0; j < nf_; j++) one(code_ + j * 6, 1);
  }

  // Lights `from` to `to` (not included), three floats each, into out.
  void draw(int from, int to, float* out) {
    for (int at = from; at < to; at += RUN) {
      const int m = to - at < RUN ? to - at : RUN;
      for (int i = 0; i < m; i++) { r_[0][i] = (float)(at + i) * step_; r_[1][i] = (float)((at + i) / grain_); }
      for (int j = nf_; j < nf_ + np_; j++) one(code_ + j * 6, m);
      for (int j = 0; j < 3; j++) {
        int d; const float* x = place(p_[9 + j], d);
        float* o = out + (at - from) * 3 + j;
        for (int i = 0; i < m; i++, o += 3, x += d) *o = *x > 0.0f ? (*x < 4.0f ? *x : 4.0f) : 0.0f;   // not a number: dark
      }
    }
  }

 private:
  const float* place(uint8_t a, int& d) const { if (a < 128) { d = 0; return v_ + a; } d = 1; return r_[a - 128]; }

  void one(const uint8_t* c, int m) {
    int da, db = 0, dc = 0, dd = 0;
    const float *a = place(c[2], da), *b = v_, *e = v_, *f = v_;
    const int args = ARGS[c[0]];
    if (args > 1) b = place(c[3], db);
    if (args > 2) e = place(c[4], dc);
    if (args > 3) f = place(c[5], dd);
    float* o = c[1] < 128 ? v_ + c[1] : r_[c[1] - 128];
#define EACH(X) for (int i = 0; i < m; i++, a += da, b += db, e += dc, f += dd) o[i] = (X); break
    switch (c[0]) {
      case ADD: EACH(*a + *b);
      case SUB: EACH(*a - *b);
      case MUL: EACH(*a * *b);
      case DIV: if (!db) { const float k = *b == 0.0f ? 0.0f : 1.0f / *b; EACH(*a * k); } EACH(*b == 0.0f ? 0.0f : fx::approx::div(*a, *b));
      case MIN: EACH(*a < *b ? *a : *b);
      case MAX: EACH(*a > *b ? *a : *b);
      case NEG: EACH(-*a);
      case ABS: EACH(fabsf(*a));
      case FLOOR: EACH(fx::flo(*a));
      case FRAC: EACH(fx::frac(*a));
      case SIN: EACH(fabsf(*a) < 1.6e7f ? fx::approx::sin(*a) : 0.0f);
      case EXP: EACH(fx::approx::exp(*a < 80.0f ? *a : 80.0f));
      case SQRT: EACH(*a > 0.0f ? fx::approx::sqrt(*a) : 0.0f);
      case CLAMP: EACH(fx::clamp(*a));
      case GAUSS: EACH(*a > 20.0f ? 0.0f : fx::approx::exp(*a > 0.0f ? -*a : 0.0f));
      case SOFT: EACH(soft(*a));
      case LT: EACH(*a < *b ? 1.0f : 0.0f);
      case LE: EACH(*a <= *b ? 1.0f : 0.0f);
      case SEL: EACH(*a != 0.0f ? *b : *e);
      case MIX: EACH(*a + (*b - *a) * *e);
      case HASH: EACH(fx::hash(whole(*a), whole(*b), whole(*e)));
      case NOISE: { fx::approx::Cell k = {0, 0, 0, 0, 0, 0, false}; EACH(noise(*a, *b, k)); }
      case GLINT: EACH(glint(*a, *b, *e, *f, v_[0], v_[1]));
    }
#undef EACH
  }

  const uint8_t *p_ = nullptr, *code_ = nullptr;
  int nc_ = 0, nf_ = 0, np_ = 0, n_ = 0, grain_ = 1;
  float step_ = 0;
  float v_[VALUES];
  float r_[REGS][RUN];
};

}  // namespace fxvm
