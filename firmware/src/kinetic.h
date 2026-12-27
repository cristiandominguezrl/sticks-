// Kinetic for Sticks! V2. Include from effects.h immediately after fx2.h.
// The JS preview uses the same strokes, 256 intervals and per-frame light budget.
#ifndef STICKS_KINETIC_H
#define STICKS_KINETIC_H

namespace fx {
namespace kinetic {

static const int H = 256;
static const int LEN = (H + 1) * 3;  // RGB triplets followed by one common gain
static_assert(LEN + 1 <= QN, "Kinetic field exceeds the effect buffer");

inline float ease(float a, float b, float t) { return v2::smooth((t - a) / (b - a)); }
inline float blend(float a, float b, float f) { return a + (b - a) * f; }
inline float larger(float a, float b) { return a > b ? a : b; }

// Only frame preparation needs this small handle. The actual field stays in
// compose's buffer, including during a two-effect crossfade.
struct Drawing {
  float* q;
  float col[3];
  bool tinted;
  float gx, t, turn;

  Drawing(const Ctx& c, float* buf, float period) : q(buf) {
    memset(q, 0, LEN * sizeof(float));
    tinted = v2::chosen(c, col);
    gx = c.gn > 1 ? (float)v2::place(c) / (float)(c.gn - 1) : 0.5f;
    t = v2::wrap(c.t * (c.reduced ? 0.5f : 1.0f), period);
    const int n = c.n > 0 ? c.n : 1;
    const float pitch = v2::perTurn(n) / (float)n;
    turn = pitch < 0.025f ? pitch : 0.025f;
  }

  // A smooth rim on each side, clipped to the strip. One reciprocal per
  // stroke. In a crossing, keep the brighter sample of each channel.
  void stroke(float y, float radius, float edge, const float ink[3], float power, float pearl = 0.0f) {
    if (power <= 0.0f || radius <= 0.0f) return;
    const int first = -(int)flo((radius - y) * H);
    const int last = (int)flo((y + radius) * H);
    const float* color = tinted ? col : ink;
    const float inv = 1.0f / (edge < radius ? edge : radius);
    const float r = blend(color[0], 1.0f, pearl) * power;
    const float g = blend(color[1], 0.97f, pearl) * power;
    const float b = blend(color[2], 0.89f, pearl) * power;
    for (int j = first < 0 ? 0 : first; j <= last && j <= H; ++j) {
      const float x = v2::smooth((radius - fabsf((float)j / H - y)) * inv);
      float* p = q + j * 3;
      p[0] = larger(p[0], x * r);
      p[1] = larger(p[1], x * g);
      p[2] = larger(p[2], x * b);
    }
  }

  void finish() {
    float load = 0.0f;
    for (int i = 0; i < LEN; ++i) load += q[i] * q[i];
    const float limit = H * 0.132f;
    q[LEN] = load > limit ? sqrtf(limit / load) : 1.0f;
  }
};

// The pixel path is identical for all drawings. On the host the V2
// fallback can prepare a standalone pixel even if the caller supplied no q.
STICKS_PIXEL void sample(float s, int n, const Ctx& c, float out[3], Prep prep) {
  const float* q = v2::frame<float>(c, n, prep);
  if (!q) { out[0] = out[1] = out[2] = 0.0f; return; }
  const float y = s * H;
  const int j = y < 0.0f ? 0 : y >= H ? H - 1 : (int)y;
  const float u = y - (float)j;
  const float* p = q + j * 3;
  for (int k = 0; k < 3; ++k) out[k] = q[LEN] * blend(p[k], p[k + 3], u);
}

static const float copper[3] = {1.0f, 0.34f, 0.035f};

// Project both intersections of each tilted orbit onto this stick.
STICKS_PREP void orreryPrep(const Ctx& c, float* buf) {
  static const float lagoon[3] = {0.025f, 0.86f, 1.0f};
  static const float sol[3] = {1.0f, 0.68f, 0.11f};
  Drawing f(c, buf, 12.0f);
  const float a = TAU * f.t / 12.0f;
  const float x = (2.0f * f.gx - 1.0f) * (c.gn <= 2 ? 0.52f : c.gn < 5 ? 0.79f : 0.946f);
  const float d = sqrtf(1.0f - x * x);
  const float center = 0.5f + 0.032f * sinf(2.0f * a);
  const float sun = 1.0f - v2::smooth((fabsf(x) - 0.13f) / 0.44f);
  f.stroke(center, 0.092f, 0.082f, copper, sun * 0.46f);
  f.stroke(center, 0.038f, 0.024f, sol, sun * 0.96f, 0.2f);
  for (int k = 0; k < 2; ++k) {
    const float* ink = k ? copper : lagoon;
    const float tilt = a + k * TAU * 0.25f + 0.24f;
    const float phase = k ? 0.72f - 3.0f * a : 4.0f * a;
    const float reach = k ? 0.375f : 0.45f;
    const float rot = 0.88f * cosf(a * 2.0f + k * 1.8f + 0.8f);
    const float rise = x * sinf(tilt), depth = cosf(tilt);
    const float along = x * cosf(phase), across = sinf(phase);
    for (int side = -1; side <= 1; side += 2) {
      const float z = side * d;
      const float y = center + reach * (rise + z * depth * rot);
      const float light = 0.56f + 0.16f * z;
      const float comet = v2::smooth((along + z * across - 0.78f) / 0.22f);
      const float width = larger(1.28f * f.turn, 0.017f + 0.007f * z) + 0.012f * comet;
      f.stroke(y, width + 0.035f, 0.041f, ink, light * 0.51f);
      f.stroke(y, width, width * 0.65f, ink, light + 0.2f * comet, 0.13f * comet);
      f.stroke(y, larger(f.turn, 0.011f) + 0.007f * comet, 0.007f, ink, comet, 0.84f);
    }
  }
  f.finish();
}

// Seven teeth wrap around the seam. Reels lock in sequence, close, then fan.
STICKS_PREP void locksmithPrep(const Ctx& c, float* buf) {
  static const float rouge[3] = {1.0f, 0.024f, 0.092f};
  static const float pink[3] = {1.0f, 0.03f, 0.57f};
  static const float gold[3] = {1.0f, 0.65f, 0.03f};
  Drawing f(c, buf, 8.0f);
  const float t = f.t;
  const int j = v2::place(c);
  const float dir = j % 2 ? -1.0f : 1.0f;
  const float stop = 2.34f + 1.90f * f.gx;
  const float u = ease(0.16f, stop, t);
  const float click = clamp((t - stop) / 0.35f);
  const float recoil = 0.032f * sinf(TAU * click) * (1.0f - click);
  const float offset = dir * ((j % 3 == 1 ? 2.0f : 1.0f) * u + recoil);
  const float caught = ease(stop - 0.19f, stop + 0.16f, t) * (1.0f - ease(7.3f, 8.0f, t));
  const float squeeze = ease(4.45f, 5.32f, t) - ease(5.39f, 6.18f, t);
  const float fan = ease(5.38f, 6.32f, t) - ease(6.93f, 8.0f, t);
  const float opening = 0.44f - 0.336f * fabsf(2.0f * f.gx - 1.0f);
  const float kick = 0.035f * sinf(PI_F * ease(5.4f, 6.23f, t));
  const float gap = blend(1.0f / 7.0f, 0.023f, squeeze);
  const float pitch = gap + fan * (opening / 3.0f - 1.0f / 7.0f) + kick / 3.0f;
  const float rim = larger(f.turn * 0.86f, 0.009f);
  for (int h = -3; h <= 3; ++h) {
    const int idx = h < 0 ? -h : h;
    const bool anchor = idx == 0;
    const float* ink = anchor ? gold : idx == 1 ? rouge : idx == 2 ? pink : copper;
    const float width = (anchor ? 0.045f : 0.031f) * (1.0f - 0.64f * squeeze);
    const float heat = anchor ? 0.36f + 0.6f * caught : 0.10f + 0.48f * fan;
    const float pos = frac(0.5f + h * pitch + offset);
    for (int side = -1; side <= 1; ++side) {
      const float p = pos + side;
      if (p < -0.085f || p > 1.085f) continue;
      f.stroke(p, width, 0.008f, ink, anchor ? 0.8f : 0.46f + 0.14f * fan, 0.05f * caught);
      f.stroke(p + (h > 0 ? -1 : 1) * (width - rim), rim, 0.006f, ink, 0.93f, heat);
      if (anchor) f.stroke(p - width + rim, rim, 0.006f, ink, 1.0f, 0.56f + 0.38f * caught);
      if (idx == 2) f.stroke(p + dir * width * 1.6f, rim * 0.87f, 0.006f, ink, 0.69f * (1.0f - squeeze));
    }
  }
  f.finish();
}

// All 26 trajectories are functions of the shared clock. No flock history.
STICKS_PREP void murmurPrep(const Ctx& c, float* buf) {
  static const float iris[3] = {0.48f, 0.10f, 1.0f};
  static const float azure[3] = {0.06f, 0.42f, 1.0f};
  static const float mint[3] = {0.04f, 1.0f, 0.60f};
  Drawing f(c, buf, 10.0f);
  const float t = f.t, x = 2.0f * f.gx - 1.0f, a = t * TAU / 10.0f;
  const float wing = sinf(a - x * 0.94f);
  const float fold = ease(6.1f, 7.45f, t) - ease(7.63f, 9.13f, t);
  const float eye = (ease(1.1f, 3.34f, t) - ease(4.06f, 5.9f, t)) * sqrtf(1.0f - 0.91f * x * x);
  const float center = 0.5f + (1.0f - 0.83f * eye) * 0.207f * wing + 0.055f * sinf(3.0f * a + 1.7f * x);
  const float bank = 0.25f * eye + 0.11f * (1.0f - eye) * sinf(2.0f * a + 1.72f * x);
  const float base = larger(0.90f * f.turn, 0.008f);
  for (int k = 0; k < 2; ++k) {
    const float sign = k ? -1.0f : 1.0f;
    const float body = center + sign * bank * (1.0f - fold);
    const float width = (0.126f + 0.036f * sinf(3.0f * a + 2.0f * x + k) - 0.043f * eye) * (1.0f - 0.93f * fold);
    const float* ink = k ? iris : mint;
    f.stroke(body, width + 0.025f, width + 0.025f, k ? iris : azure, 0.264f);
    for (int h = 0; h < 12; ++h) {
      const float rank = h / 12.0f, b = a * (3 + h % 3) + 4.7f * rank + 2.6f * x + k;
      const float trail = sign * (2.0f * rank - 1.0f + 0.38f * sinf(b) + 0.17f * sinf(2.0f * b + h));
      const float y = body + width * trail;
      const float flash = v2::smooth((sinf(3.0f * a + 6.0f * rank - 2.1f * x + k * 2.7f) - 0.48f) / 0.52f);
      const float radius = base + 0.005f * flash + 0.003f * rank;
      f.stroke(y, radius, radius * 0.73f, h % 3 == 1 ? azure : ink,
               0.365f + 0.18f * rank + 0.24f * flash, 0.40f * flash + 0.23f * fold);
    }
    // The two leaders trade the foreground as the flock turns.
    const float lead = body + sign * width * (0.54f + 0.30f * sinf(3.0f*a - 1.8f*x + k));
    const float front = v2::smooth(0.5f + sign * 1.7f * sinf(2.0f*a - 2.5f*x));
    f.stroke(lead, 0.034f, 0.030f, ink, 0.64f);
    f.stroke(lead, larger(0.014f, 1.44f*f.turn), 0.005f, ink, 0.60f + 0.40f*front, 0.20f + 0.73f*front);
  }
  f.finish();
}

STICKS_PIXEL void orrery(float s, int, int n, const Ctx& c, float out[3]) { sample(s, n, c, out, orreryPrep); }
STICKS_PIXEL void locksmith(float s, int, int n, const Ctx& c, float out[3]) { sample(s, n, c, out, locksmithPrep); }
STICKS_PIXEL void murmur(float s, int, int n, const Ctx& c, float out[3]) { sample(s, n, c, out, murmurPrep); }


static const float inkCoral[3] = {1, 0.106f, 0.087f};
static const float inkTide[3] = {0.022f, 0.835f, 0.84f};
static const float inkGold[3] = {1, 0.67f, 0.109f};
static const float inkAmber[3] = {1, 0.39f, 0.03f};
static const float inkIce[3] = {0.53f, 0.87f, 1};

STICKS_PREP void counterPrep(const Ctx& c, float* buf) {
  Drawing f(c, buf, 12.0f);
  const float x = f.gx, t = f.t;
  const int gn = c.gn;
  // A suspended pair. Three detents, a hang, then a fall and damped rebound.
  // A solo stick uses opposing half-tracks so the weights cannot pass through each other.
  const float u = t < 6 ? t : t - 6;
  const float click = 0.094f * ease(0.38f,0.51f,u) + 0.063f * ease(1.14f,1.26f,u) + 0.035f * ease(1.87f,1.97f,u);
  const float fall = ease(2.82f,3.67f,u);
  const float recoil = 0.075f * sinf(13 * (u - 3.67f)) * ease(3.65f,3.72f,u) * (1 - ease(3.69f,4.91f,u));
  const float progress = click + 0.808f * fall + recoil;
  const float p = t < 6 ? progress : 1 - progress;
  if (gn > 2 && fabsf(x - 0.5f) < 0.001f) {
    for (int j=0; j<3; j++) {
      const float lit = ease(0.38f + j*0.75f,0.52f + j*0.75f,u) * (1 - ease(3.48f,3.78f,u));
      f.stroke(0.39f + j*0.11f,0.027f,0.01f,inkGold,0.21f + 0.74f*lit,0.23f*lit);
    }
    f.stroke(0.50f,0.24f,0.06f,inkAmber,0.14f);
  } else {
    for (int j=0; j<(gn == 1 ? 2 : 1); j++) {
      const bool left = gn == 1 ? j == 0 : x < 0.5f;
      const float level = left ? 1 - p : p;
      const float spread = gn < 3 ? 1 : 0.65f + 0.70f * fabsf(x - 0.5f);
      const float ceiling = gn == 1 && !left ? 0.50f : 0.99f;
      const float y = gn == 1 ? ceiling - 0.407f + level*0.323f : 0.50f + spread*(level - 0.5f)*0.714f;
      const float r = (gn == 1 ? 0.65f : spread)*(left ? 0.084f : 0.055f);
      f.stroke((ceiling+y)*0.5f,(ceiling-y)*0.5f,0.009f,inkIce,0.25f,0.35f);
      f.stroke(ceiling-0.014f,0.018f,0.008f,inkGold,0.62f,0.42f);
      f.stroke(y,r,0.012f,left ? inkCoral : inkTide,0.73f);
      f.stroke(y+r-0.013f,0.014f,0.008f,left ? inkCoral : inkTide,1,0.68f);
      f.stroke(y-r+0.009f,0.010f,0.006f,left ? inkCoral : inkTide,0.89f,0.21f);
    }
  }
  f.finish();
}
STICKS_PIXEL void counter(float s, int, int n, const Ctx& c, float out[3]) { sample(s, n, c, out, counterPrep); }

STICKS_PREP void eclipsePrep(const Ctx& c, float* buf) {
  Drawing f(c, buf, 12.0f);
  const float x = f.gx, t = f.t;
  // Two gilded rims surround an advancing shadow. Only the pin of light survives totality.
  const float center = 0.50f + 0.074f * sinf(TAU*t/12 + (x-0.5f)*2.6f);
  const float lag = fabsf(x - 0.5f) * 1.42f;
  const float open = ease(0.58f + lag,4.86f + lag,t) * (1 - ease(7.13f + lag,10.78f + lag,t));
  const float gap = 0.327f*open;
  const float star = ease(5.30f + lag,6.84f + lag,t)*(1 - ease(7.40f + lag,9.92f + lag,t));
  for (int j=0; j<2; j++) {
    const float d = j == 0 ? -1 : 1;
    const float rim = center + gap*d;
    const float end = j == 0 ? -0.038f : 1.038f;
    f.stroke((rim+end)*0.5f,fabsf(rim-end)*0.5f + 0.008f,0.026f,inkAmber,0.34f);
    f.stroke(rim,0.061f,0.058f,inkCoral,0.54f*open);
    f.stroke(rim,0.019f,0.014f,inkGold,open,0.48f);
  }
  f.stroke(center,0.014f+0.016f*star,0.014f,inkGold,star,0.80f);
  f.stroke(center,0.278f*ease(7.13f + lag,8.95f + lag,t),0.024f,inkAmber,0.48f*star);
  f.finish();
}
STICKS_PIXEL void eclipse(float s, int, int n, const Ctx& c, float out[3]) { sample(s, n, c, out, eclipsePrep); }

STICKS_PREP void imprintPrep(const Ctx& c, float* buf) {
  Drawing f(c, buf, 12.0f);
  const float x = f.gx, t = f.t;
  const int gn = c.gn;
  // Broad, narrow and medium impressions. Invert in the middle, then reconstruct.
  // Short groups take the missing steps in time. The next stamp travels in reverse.
  const bool back = t >= 6;
  const float u = back ? t - 6 : t;
  const float pos = back ? 1 - x : x;
  const float delay = gn == 1 ? 0 : 2.23f*pos;
  const float local = u - delay;
  const float visible = ease(0,0.34f,local) * (1 - ease(5.12f,5.94f,u));
  const float negative = gn == 1 ? ease(1.54f,1.84f,u)*(1-ease(3.21f,3.52f,u)) :
    (gn == 2 ? (pos > 0.5f ? 1 - ease(3.66f,4.02f,u) : 0) : (pos > 0.22f && pos < 0.78f ? 1 : 0));
  const float sweep = ease(0,1.24f,local);
  float last = 0.034f;
  for (int j=0; j<3; j++) {
    const float center = j == 0 ? 0.165f : j == 1 ? 0.454f : 0.789f;
    const float r = (back ? (j == 0 ? 0.049f : j == 1 ? 0.134f : 0.076f) : (j == 0 ? 0.096f : j == 1 ? 0.042f : 0.145f));
    const float ink = visible*ease(center-0.12f,center+0.09f,sweep);
    f.stroke((last+center-r)*0.5f,(center-r-last)*0.5f,0.009f,inkGold,ink*negative*0.56f);
    f.stroke(center,r,0.010f,back ? inkCoral : inkTide,ink*(1-negative)*0.61f);
    f.stroke(center+r-0.009f,0.011f,0.008f,inkIce,ink*(1-negative)*0.96f,0.51f);
    last = center+r;
  }
  f.stroke((last+0.978f)*0.5f,(0.978f-last)*0.5f,0.008f,inkGold,visible*negative*sweep*0.56f);
  f.stroke(sweep,0.021f,0.016f,inkIce,visible*(1-ease(0.95f,1.24f,local)),0.52f);
  f.finish();
}
STICKS_PIXEL void imprint(float s, int, int n, const Ctx& c, float out[3]) { sample(s, n, c, out, imprintPrep); }

STICKS_PREP void refrainPrep(const Ctx& c, float* buf) {
  Drawing f(c, buf, 16.0f);
  const float x = f.gx, t = f.t;
  const int gn = c.gn;
  const int bn = c.bn;
  const float *phrase = c.phrase, age = c.ba[0], strength = c.bl[0];
  const bool reduced = c.reduced;
  // Write four heights, then play them backwards. The current beat accents a
  // remembered height. With no recent beat a thin low breath remains.
  const int step = (bn - 1) & 7;
  const int current = step < 4 ? step : 7 - step;
  const float alive = bn > 0 ? 1 - ease(1.10f,2.41f,age) : 0;
  const float hit = (1 - ease(0.04f,0.47f,age)) * (0.46f + 0.54f * strength) * (reduced ? 0.47f : 1);
  f.stroke(0.12f + 0.065f*sinf(TAU*t/8 + x*1.6f),0.094f,0.087f,inkTide,0.25f*(1-alive));
  for (int j=0; j<4; j++) {
    if (step < 4 && j > step) continue;
    const float note = phrase[j] > 0 ? phrase[j] : 0.50f;
    const float y = 0.048f + 0.217f*j + 0.146f*note;
    const float lane = gn == 1 ? 1 : 1 - ease(0.01f,0.48f,fabsf(x - j/3.0f));
    const float emphasis = j == current ? 1 : 0;
    const float guide = alive*(0.28f + 0.72f*lane);
    const float accent = guide*emphasis*hit;
    f.stroke(y,0.093f,0.09f,step < 4 ? inkTide : inkCoral,accent*0.82f);
    f.stroke(y,0.011f + 0.021f*note,0.012f,step < 4 ? inkTide : inkCoral,guide*(0.43f + 0.45f*emphasis));
    f.stroke(y,0.014f,0.009f,inkGold,accent,0.68f);
  }
  f.finish();
}
STICKS_PIXEL void refrain(float s, int, int n, const Ctx& c, float out[3]) { sample(s, n, c, out, refrainPrep); }

}  // namespace kinetic
}  // namespace fx

#endif  // STICKS_KINETIC_H
