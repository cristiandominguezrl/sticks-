// The V2 effects (app/web/js/fx2.js, where each is described), in float for the stick. Included by
// effects.h after its helpers, so it is not a header of its own. firmware/test/effects checks every
// effect LED by LED against the JavaScript, so keep the two in step.
//
// An effect's per-frame values (its fields along the stick, its colors, where the things that move
// are) are worked out once a picture by its prep(), into the buffer compose gives it (Ctx::q, QN
// floats, laid out as the effect's own struct), and every LED reads them from there. Time goes
// into prep only, as phases and offsets kept small (wrap), so float stays exact after days.

#ifndef STICKS_FX2_H
#define STICKS_FX2_H

// prep() runs once a picture: kept out of the pixel copies that inline everything they call
#if defined(__GNUC__)
#define STICKS_PREP inline __attribute__((noinline))
#else
#define STICKS_PREP inline
#endif

namespace fx {
namespace v2 {

// ---------------------------------------------------------------- toolkit (fx2.js, the top)

static const int GN = 128;                         // a field along the stick: GN + 1 points
static const float FIT = 0.13f;                    // the most light per LED a field effect lets a picture have
static const float HOT[3] = {1.0f, 0.9f, 0.72f};   // the warm white that hot light turns to

inline float smooth(float x) {
  const float v = x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
  return v * v * (3.0f - 2.0f * v);
}
// x reduced into [0, p)
inline float wrap(float x, float p = 256.0f) { return x - flo(x / p) * p; }
// The hash as an unsigned 32-bit integer (fx::hash is the same, scaled to 0..1).
inline uint32_t hashU(int32_t a, int32_t b = 0, int32_t c = 0) {
  uint32_t h = ((uint32_t)a * 374761393u) ^ (((uint32_t)b + 0x9e37u) * 668265263u) ^
               (((uint32_t)c + 0x85ebu) * 2246822519u);
  h = (h ^ (h >> 13)) * 1274126177u;
  return h ^ (h >> 16);
}
// A yes-or-no with chance p: hashU(...) < chance(p), in integers as the app decides it.
constexpr uint32_t chance(double p) { return (uint32_t)(p * 4294967296.0); }
// The same for a chance worked out while drawing.
inline bool below(uint32_t h, float p) { return (float)h < p * 4294967296.0f; }

// LEDs per turn of the spiral, a guess from the LED count: a 4 ft, a 5 ft or a 6 ft stick.
inline float perTurn(int n) { return n < 500 ? 4.35f : (n < 800 ? 5.21f : 6.12f); }

// Value noise with the x lattice wrapped every p cells and y every 256.
inline float wnoise(float x, float y, float p) {
  const float x0 = flo(x), y0 = flo(y);
  const float xf = x - x0, yf = y - y0;
  const int32_t xi = (int32_t)(x0 - flo(x0 / p) * p);
  int32_t xj = xi + 1;
  if ((float)xj >= p) xj = 0;
  const int32_t yi = (int32_t)y0 & 255, yj = ((int32_t)y0 + 1) & 255;
  const float u = xf * xf * (3.0f - 2.0f * xf), v = yf * yf * (3.0f - 2.0f * yf);
  const float a = hash(xi, yi, 7), b = hash(xj, yi, 7), c = hash(xi, yj, 7), d = hash(xj, yj, 7);
  return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
}

// A field along the stick, read at s.
inline float grid(const float* g, float s) {
  const float y = s * (float)GN;
  int j = (int)flo(y);
  if (j > GN - 1) j = GN - 1; else if (j < 0) j = 0;
  return g[j] + (g[j + 1] - g[j]) * (y - (float)j);
}

// A palette: k r g b triples.
struct Pal { const float* v; int k; };
// The palette at x: cyclic wraps x round it, else 0..1 runs from the first entry to the last.
inline void pal(const Pal& T, float x, bool cyclic, float out[3]) {
  const int K = T.k;
  float y;
  int j, j1;
  if (cyclic) {
    y = (x - flo(x)) * (float)K;
    j = (int)flo(y);
    if (j >= K) j = K - 1;
    j1 = j + 1 == K ? 0 : j + 1;
  } else {
    y = (x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x)) * (float)(K - 1);
    j = (int)flo(y);
    if (j > K - 2) j = K - 2;
    j1 = j + 1;
  }
  const float f = y - (float)j;
  const float* a = T.v + j * 3;
  const float* b = T.v + j1 * 3;
  out[0] = a[0] + (b[0] - a[0]) * f;
  out[1] = a[1] + (b[1] - a[1]) * f;
  out[2] = a[2] + (b[2] - a[2]) * f;
}

inline void hot(float out[3], float h) {
  out[0] += (HOT[0] - out[0]) * h; out[1] += (HOT[1] - out[1]) * h; out[2] += (HOT[2] - out[2]) * h;
}
inline void add(float out[3], const float col[3], float v) { out[0] += col[0] * v; out[1] += col[1] * v; out[2] += col[2] * v; }
inline void set(float out[3], const float col[3], float v) { out[0] = col[0] * v; out[1] = col[1] * v; out[2] = col[2] * v; }
inline void lerp3(float out[3], const float a[3], const float b[3], float f) {
  out[0] = a[0] + (b[0] - a[0]) * f; out[1] = a[1] + (b[1] - a[1]) * f; out[2] = a[2] + (b[2] - a[2]) * f;
}
inline void copy3(float out[3], const float a[3]) { out[0] = a[0]; out[1] = a[1]; out[2] = a[2]; }
// The light of a color in units of full red: what the current limit counts.
inline float light(const float c[3]) { return c[0] * c[0] + c[1] * c[1] + c[2] * c[2]; }
// The color scaled to the light of full red.
inline void equal(float col[3]) {
  const float p = light(col);
  if (p > 0.0f) { const float k = 1.0f / sqrtf(p); col[0] *= k; col[1] *= k; col[2] *= k; }
}
// The level that brings a picture's light per LED down to FIT.
inline float fit(float load) { return load > FIT ? sqrtf(FIT / load) : 1.0f; }
// How bright V2 effects run on a stick of n LEDs: 1 on sticks of up to 5 ft, lower on a 6 ft
// stick, so its supply carries every V2 picture (applied by compose with the brightness).
inline float stickLevel(int n) {
  const float supply = n > 600 ? 3000.0f : 2600.0f;
  const float v = sqrtf((supply - (float)n - 120.0f) / 20.0f / (float)n / 0.158f);
  return v < 1.0f ? v : 1.0f;
}
// A chosen color's palette: x 0 = a deeper shade, 0.5 = the color, 1 = a pale tint.
inline void shade(const float col[3], float x, float out[3]) {
  if (x < 0.5f) {
    const float f = x * 2.0f;
    for (int ch = 0; ch < 3; ch++) { const float d = col[ch] * col[ch] * 0.62f; out[ch] = d + (col[ch] - d) * f; }
  } else {
    const float f = (x - 0.5f) * 2.0f;
    for (int ch = 0; ch < 3; ch++) { const float p = col[ch] + (1.0f - col[ch]) * 0.55f; out[ch] = col[ch] + (p - col[ch]) * f; }
  }
}
// The stick's place in the line, 0 = leftmost.
inline int place(const Ctx& c) { return c.gn > 1 ? (int)flo(c.gx * (float)(c.gn - 1) + 0.5f) : 0; }
// The chosen color at the light of full red into col; false for auto.
inline bool chosen(const Ctx& c, float col[3]) {
  // Always initialize all three channels, even when an effect selects its own palette.
  if (!c.hasColor) {
    col[0] = col[1] = col[2] = 0.0f;
    return false;
  }
  col[0] = c.color[0]; col[1] = c.color[1]; col[2] = c.color[2];
  equal(col);
  return true;
}
// e^-x for x >= 0, 0 where it is below anything an LED shows.
inline float gs(float x) { return x < 40.0f ? expf(-x) : 0.0f; }
// The positive remainder of a by m.
inline int mod(int a, int m) { return ((a % m) + m) % m; }

// The effect's per-frame values, made by its prep for this picture. In the tests a pixel may be
// asked for without them: they are made here then.
#if defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_ESP32)
template <class S> inline const S* frame(const Ctx& c, int, Prep) { return reinterpret_cast<const S*>(c.q); }
#else
template <class S> inline const S* frame(const Ctx& c, int n, Prep prep) {
  if (c.q) return reinterpret_cast<const S*>(c.q);
  static float own[QN];
  Ctx cn = c;
  cn.n = n;
  prep(cn, own);
  return reinterpret_cast<const S*>(own);
}
#endif
// The start of a pixel function: F its per-frame values, q their numbers.
#define V2_FRAME(S, PREP)                               \
  const S* F = frame<S>(c, n, PREP);                    \
  if (!F) { out[0] = out[1] = out[2] = 0.0f; return; } \
  const float* q = F->q;                                \
  (void)q; (void)n; (void)i;
// The start of a prep function: F the values it makes, q their numbers, n the LEDs.
#define V2_PREP(S)                                                                   \
  static_assert(sizeof(S) <= sizeof(float) * QN, "per-frame values do not fit in QN"); \
  S& F = *reinterpret_cast<S*>(buf);                                                 \
  float* q = F.q;                                                                    \
  const int n = c.n > 0 ? c.n : 1;                                                   \
  (void)q; (void)n;

// ---------------------------------------------------------------- palettes (generated from fx2.js)
static const float SPECTRUM_V[192] = {
  0.99940002f, 0.0299999993f, 0.0199999996f,  0.987900019f, 0.155000001f, 0.0f,  0.975499988f, 0.220100001f, 0.0f,  0.962300003f, 0.272100002f, 0.0f,
  0.948300004f, 0.317400008f, 0.0f,  0.933700025f, 0.357899994f, 0.0f,  0.919700027f, 0.3926f, 0.0f,  0.904600024f, 0.426200002f, 0.0f,
  0.888700008f, 0.458499998f, 0.0f,  0.871999979f, 0.489499986f, 0.0f,  0.855099976f, 0.51849997f, 0.0f,  0.838699996f, 0.54460001f, 0.0f,
  0.82160002f, 0.569999993f, 0.0f,  0.804199994f, 0.594299972f, 0.0f,  0.78670001f, 0.617399991f, 0.0f,  0.764299989f, 0.644900024f, 0.0f,
  0.716799974f, 0.697300017f, 0.0f,  0.655700028f, 0.754999995f, 0.0f,  0.580600023f, 0.814199984f, 0.0f,  0.488700002f, 0.872500002f, 0.0f,
  0.397700012f, 0.914900005f, 0.0687000006f,  0.354999989f, 0.929099977f, 0.103799999f,  0.304699987f, 0.943199992f, 0.132400006f,  0.242599994f, 0.957199991f, 0.158000007f,
  0.155300006f, 0.971000016f, 0.181799993f,  0.0222999994f, 0.970399976f, 0.240400001f,  0.0f, 0.944400012f, 0.328900009f,  0.0f, 0.917299986f, 0.398200005f,
  0.0f, 0.889500022f, 0.456900001f,  0.0f, 0.861100018f, 0.50849998f,  0.0f, 0.827700019f, 0.561100006f,  0.0f, 0.781799972f, 0.62349999f,
  0.0f, 0.726499975f, 0.68720001f,  0.0f, 0.668200016f, 0.744000018f,  0.0f, 0.618099988f, 0.78609997f,  0.0f, 0.581799984f, 0.813300014f,
  0.0f, 0.544499993f, 0.838800013f,  0.0f, 0.503000021f, 0.864300013f,  0.0f, 0.457399994f, 0.889299989f,  0.0f, 0.407599986f, 0.913200021f,
  0.0384000018f, 0.363299996f, 0.930899978f,  0.0693999976f, 0.321200013f, 0.944500029f,  0.0953999981f, 0.273799986f, 0.957099974f,  0.119000003f, 0.218400002f, 0.968599975f,
  0.140900001f, 0.147100002f, 0.978999972f,  0.208900005f, 0.124200001f, 0.970000029f,  0.284099996f, 0.132400006f, 0.949599981f,  0.350899994f, 0.139899999f, 0.925899982f,
  0.411000013f, 0.147100002f, 0.899699986f,  0.464599997f, 0.154100001f, 0.871999979f,  0.514800012f, 0.142000005f, 0.845499992f,  0.564700007f, 0.123199999f, 0.815999985f,
  0.612999976f, 0.102700002f, 0.783399999f,  0.658599973f, 0.0786999986f, 0.748399973f,  0.700500011f, 0.0461999997f, 0.712199986f,  0.740100026f, 0.0372000001f, 0.671400011f,
  0.780700028f, 0.0339000002f, 0.624000013f,  0.820599973f, 0.0348000005f, 0.570500016f,  0.857599974f, 0.0467000008f, 0.512099981f,  0.889900029f, 0.0693000033f, 0.450800002f,
  0.916899979f, 0.0403000005f, 0.397100002f,  0.941900015f, 0.0f, 0.335999995f,  0.964100003f, 0.0f, 0.265500009f,  0.98360002f, 0.0f, 0.180600002f,
};
static const Pal SPECTRUM = {SPECTRUM_V, 64};
static const float PARTY_V[144] = {
  1.0f, 0.0799999982f, 0.5f,  1.0f, 0.118600003f, 0.491100013f,  1.0f, 0.192699999f, 0.459300011f,  1.0f, 0.283399999f, 0.386500001f,
  1.0f, 0.398999989f, 0.244399995f,  1.0f, 0.541299999f, 0.0f,  1.0f, 0.670799971f, 0.0f,  1.0f, 0.752200007f, 0.0f,
  1.0f, 0.779999971f, 0.0199999996f,  0.981400013f, 0.779900014f, 0.0403000005f,  0.922100008f, 0.783800006f, 0.0869999975f,  0.786599994f, 0.805999994f, 0.191400006f,
  0.408399999f, 0.862900019f, 0.479600012f,  0.0f, 0.846700013f, 0.861999989f,  0.0f, 0.791899979f, 0.978999972f,  0.0f, 0.760399997f, 0.99849999f,
  0.000199999995f, 0.75f, 1.0f,  0.0f, 0.76789999f, 0.995599985f,  0.0f, 0.818099976f, 0.954699993f,  0.0f, 0.883599997f, 0.823899984f,
  0.0f, 0.932299972f, 0.628199995f,  0.0f, 0.960699975f, 0.446399987f,  0.322400004f, 0.980599999f, 0.293199986f,  0.419499993f, 0.994599998f, 0.156000003f,
  0.449999988f, 1.0f, 0.0599999987f,  0.486999989f, 0.979499996f, 0.0f,  0.583500028f, 0.921999991f, 0.0f,  0.7227f, 0.828499973f, 0.0f,
  0.879800022f, 0.698199987f, 0.0f,  0.993099988f, 0.555000007f, 0.0f,  1.0f, 0.449999988f, 0.0f,  1.0f, 0.396299988f, 0.0f,
  1.0f, 0.379999995f, 0.0f,  1.0f, 0.358599991f, 0.0944999978f,  1.0f, 0.298299998f, 0.223700002f,  0.982200027f, 0.222399995f, 0.427100003f,
  0.871900022f, 0.201000005f, 0.684800029f,  0.730599999f, 0.208299994f, 0.868200004f,  0.628000021f, 0.201000005f, 0.95450002f,  0.569599986f, 0.187099993f, 0.990100026f,
  0.550000012f, 0.180000007f, 1.0f,  0.570299983f, 0.177000001f, 0.990100026f,  0.625999987f, 0.167300001f, 0.957499981f,  0.708700001f, 0.149399996f, 0.89349997f,
  0.803499997f, 0.122400001f, 0.796400011f,  0.889699996f, 0.0921000019f, 0.684400022f,  0.952099979f, 0.0741000026f, 0.586799979f,  0.988099992f, 0.0756999999f, 0.522800028f,
};
static const Pal PARTY = {PARTY_V, 48};
static const float PARTYQ_V[144] = {
  0.89214623f, 0.0713716969f, 0.446073115f,  0.892556489f, 0.105857201f, 0.438334525f,  0.895111382f, 0.172487959f, 0.411124676f,  0.901780427f, 0.25556457f, 0.348538131f,
  0.905753851f, 0.361395776f, 0.221366242f,  0.879426956f, 0.476033807f, 0.0f,  0.830462635f, 0.557074308f, 0.0f,  0.799155295f, 0.601124644f, 0.0f,
  0.788404286f, 0.614955306f, 0.0157680847f,  0.782491744f, 0.621831357f, 0.0321320742f,  0.759971976f, 0.645988584f, 0.0717032403f,  0.688568413f, 0.705550671f, 0.167546406f,
  0.382266462f, 0.807682991f, 0.448910385f,  0.0f, 0.700747132f, 0.713409722f,  0.0f, 0.628898919f, 0.777487099f,  0.0f, 0.60586077f, 0.795570731f,
  0.000159999996f, 0.599999964f, 0.800000012f,  0.0f, 0.610736489f, 0.791833878f,  0.0f, 0.650693119f, 0.759340823f,  0.0f, 0.731382728f, 0.681967199f,
  0.0f, 0.829303145f, 0.558798969f,  0.0f, 0.906878889f, 0.421391398f,  0.300445706f, 0.913824677f, 0.273234129f,  0.384628475f, 0.911922514f, 0.143032297f,
  0.409751773f, 0.910559535f, 0.054633569f,  0.445201278f, 0.895430505f, 0.0f,  0.534768641f, 0.844998538f, 0.0f,  0.657351196f, 0.753584385f, 0.0f,
  0.783312321f, 0.621628344f, 0.0f,  0.872931361f, 0.487843037f, 0.0f,  0.911921501f, 0.410364658f, 0.0f,  0.929658055f, 0.368423492f, 0.0f,
  0.934783578f, 0.355217755f, 0.0f,  0.937604487f, 0.336224973f, 0.0886036232f,  0.936986744f, 0.279503137f, 0.209603935f,  0.897897363f, 0.203311309f, 0.390441835f,
  0.773819685f, 0.178389445f, 0.607766628f,  0.633287609f, 0.180555448f, 0.75255996f,  0.541327953f, 0.173259437f, 0.822766781f,  0.492105603f, 0.161644936f, 0.85539639f,
  0.476034403f, 0.155793071f, 0.86551708f,  0.493240714f, 0.153083652f, 0.856317103f,  0.541454494f, 0.144705027f, 0.828183234f,  0.616163433f, 0.129892498f, 0.776833653f,
  0.706116974f, 0.107565299f, 0.699877501f,  0.789962709f, 0.0817753896f, 0.607677281f,  0.849439621f, 0.0661101565f, 0.523528159f,  0.881883502f, 0.0675625801f, 0.466601282f,
};
static const Pal PARTYQ = {PARTYQ_V, 48};
static const float FIRE_V[96] = {
  0.0f, 0.0f, 0.0f,  0.0342999995f, 0.0f, 0.0f,  0.0970999971f, 0.0f, 0.0f,  0.178399995f, 0.0f, 0.0f,
  0.274699986f, 0.0f, 0.0f,  0.363400012f, 0.00700000022f, 0.0f,  0.443500012f, 0.0131999999f, 0.0f,  0.528800011f, 0.0189999994f, 0.0f,
  0.619000018f, 0.0248000007f, 0.0f,  0.707700014f, 0.0410999991f, 0.0f,  0.762399971f, 0.0896999985f, 0.0f,  0.818300009f, 0.126000002f, 0.0f,
  0.875199974f, 0.159099996f, 0.0f,  0.933200002f, 0.191f, 0.0f,  0.960600019f, 0.239700004f, 0.0f,  0.97390002f, 0.290899992f, 0.0f,
  0.985400021f, 0.33950001f, 0.0f,  0.994700015f, 0.386700004f, 0.0f,  1.0f, 0.433499992f, 0.0f,  1.0f, 0.481700003f, 0.0f,
  1.0f, 0.531099975f, 0.0f,  1.0f, 0.58160001f, 0.0f,  1.0f, 0.632700026f, 0.0175999999f,  1.0f, 0.677699983f, 0.108499996f,
  1.0f, 0.722500026f, 0.1646f,  1.0f, 0.76789999f, 0.216900006f,  1.0f, 0.813799977f, 0.269300014f,  1.0f, 0.851100028f, 0.349099994f,
  1.0f, 0.876600027f, 0.451400012f,  1.0f, 0.901499987f, 0.544700027f,  1.0f, 0.925999999f, 0.63349998f,  1.0f, 0.949999988f, 0.720000029f,
};
static const Pal FIRE = {FIRE_V, 32};
static const float NEBULA_V[144] = {
  0.419999987f, 0.100000001f, 1.0f,  0.484600008f, 0.0980999991f, 0.994700015f,  0.552100003f, 0.0943000019f, 0.980099976f,  0.621599972f, 0.0883999988f, 0.95599997f,
  0.691799998f, 0.0804999992f, 0.923300028f,  0.760999978f, 0.070600003f, 0.883700013f,  0.827899992f, 0.059799999f, 0.8398f,  0.891099989f, 0.0511000007f, 0.794399977f,
  0.949999988f, 0.0500000007f, 0.75f,  0.965699971f, 0.0917000026f, 0.698599994f,  0.98089999f, 0.120700002f, 0.642799973f,  0.994799972f, 0.146400005f, 0.582799971f,
  1.0f, 0.172099993f, 0.518899977f,  1.0f, 0.1998f, 0.452100009f,  1.0f, 0.230499998f, 0.383899987f,  1.0f, 0.264200002f, 0.316000015f,
  1.0f, 0.300000012f, 0.25f,  1.0f, 0.343899995f, 0.234699994f,  1.0f, 0.388399988f, 0.216600001f,  1.0f, 0.434100002f, 0.1963f,
  1.0f, 0.481299996f, 0.176200002f,  1.0f, 0.529900014f, 0.160500005f,  1.0f, 0.57980001f, 0.155900002f,  1.0f, 0.630100012f, 0.168899998f,
  1.0f, 0.680000007f, 0.200000003f,  1.0f, 0.604600012f, 0.164299995f,  1.0f, 0.524699986f, 0.196899995f,  1.0f, 0.446700007f, 0.264499992f,
  1.0f, 0.37470001f, 0.333900005f,  1.0f, 0.308400005f, 0.393000007f,  1.0f, 0.244000003f, 0.439500004f,  1.0f, 0.175099999f, 0.4745f,
  1.0f, 0.0799999982f, 0.5f,  0.97390002f, 0.0548f, 0.560299993f,  0.942700028f, 0.0375999995f, 0.623000026f,  0.907000005f, 0.0342999995f, 0.68629998f,
  0.867799997f, 0.0417000018f, 0.748199999f,  0.826200008f, 0.050999999f, 0.806800008f,  0.783699989f, 0.0579000004f, 0.860499978f,  0.741299987f, 0.0610999987f, 0.908299983f,
  0.699999988f, 0.0599999987f, 0.949999988f,  0.665799975f, 0.0656000003f, 0.961499989f,  0.631099999f, 0.0709000006f, 0.971899986f,  0.596099973f, 0.0760999992f, 0.981100023f,
  0.560899973f, 0.0812000036f, 0.988699973f,  0.525600016f, 0.0860999972f, 0.994499981f,  0.4903f, 0.0908999965f, 0.998399973f,  0.455000013f, 0.0954999998f, 1.0f,
};
static const Pal NEBULA = {NEBULA_V, 48};
static const float LAGOON_V[144] = {
  0.0000999999975f, 0.379999995f, 1.0f,  0.0f, 0.432200015f, 1.0f,  0.0f, 0.483599991f, 1.0f,  0.0f, 0.534699976f, 1.0f,
  0.0f, 0.585500002f, 1.0f,  0.0f, 0.635999978f, 1.0f,  0.0f, 0.685800016f, 0.991400003f,  0.0f, 0.734099984f, 0.972899973f,
  0.000199999995f, 0.779999971f, 0.949999988f,  0.0f, 0.810400009f, 0.921700001f,  0.0f, 0.83950001f, 0.879100025f,  0.0f, 0.86559999f, 0.825999975f,
  0.0f, 0.888000011f, 0.767799973f,  0.0f, 0.906799972f, 0.708999991f,  0.0f, 0.922900021f, 0.65259999f,  0.0f, 0.937099993f, 0.5995f,
  0.0799999982f, 0.949999988f, 0.550000012f,  0.181500003f, 0.956499994f, 0.562300026f,  0.246000007f, 0.962899983f, 0.574599981f,  0.298700005f, 0.969200015f, 0.587000012f,
  0.345099986f, 0.975499988f, 0.5995f,  0.387300014f, 0.98180002f, 0.611999989f,  0.426800013f, 0.987900019f, 0.624599993f,  0.46419999f, 0.994000018f, 0.637300014f,
  0.5f, 1.0f, 0.649999976f,  0.452300012f, 0.98299998f, 0.662199974f,  0.403499991f, 0.965600014f, 0.675100029f,  0.353599995f, 0.947700024f, 0.688499987f,
  0.302399993f, 0.92930001f, 0.701900005f,  0.249300003f, 0.910300016f, 0.715200007f,  0.192900002f, 0.890799999f, 0.727800012f,  0.128800005f, 0.870599985f, 0.739600003f,
  0.000199999995f, 0.850000024f, 0.75f,  0.0f, 0.820299983f, 0.798200011f,  0.0f, 0.784099996f, 0.854099989f,  0.0f, 0.741299987f, 0.908599973f,
  0.0f, 0.693499982f, 0.953100026f,  0.0f, 0.64349997f, 0.983099997f,  0.0f, 0.593900025f, 0.999000013f,  0.0f, 0.545899987f, 1.0f,
  0.100000001f, 0.5f, 1.0f,  0.0887999982f, 0.485500008f, 1.0f,  0.0776999965f, 0.470899999f, 1.0f,  0.0667999983f, 0.456099987f, 1.0f,
  0.0559f, 0.441199988f, 1.0f,  0.0450000018f, 0.426200002f, 1.0f,  0.0337999985f, 0.411000013f, 1.0f,  0.0217000004f, 0.395599991f, 1.0f,
};
static const Pal LAGOON = {LAGOON_V, 48};
static const float EMBER_V[144] = {
  0.899999976f, 0.0f, 0.119999997f,  0.914099991f, 0.0967999995f, 0.112599999f,  0.927699983f, 0.140100002f, 0.1043f,  0.940999985f, 0.175500005f, 0.0948999971f,
  0.953800023f, 0.207300007f, 0.0842999965f,  0.966099977f, 0.237000003f, 0.0722000003f,  0.977999985f, 0.265399992f, 0.0579999983f,  0.989300013f, 0.293000013f, 0.0401000008f,
  1.0f, 0.319999993f, 0.0f,  1.0f, 0.361200005f, 0.0f,  1.0f, 0.40259999f, 0.0f,  1.0f, 0.444299996f, 0.0f,
  1.0f, 0.486699998f, 0.0f,  1.0f, 0.529600024f, 0.0f,  1.0f, 0.573000014f, 0.0f,  1.0f, 0.616599977f, 0.0f,
  1.0f, 0.660000026f, 0.0500000007f,  1.0f, 0.628899992f, 0.0f,  1.0f, 0.597899973f, 0.0f,  1.0f, 0.566999972f, 0.0f,
  1.0f, 0.536599994f, 0.0f,  1.0f, 0.506600022f, 0.0f,  1.0f, 0.477100015f, 0.0f,  1.0f, 0.448199987f, 0.0526000001f,
  1.0f, 0.419999987f, 0.0799999982f,  1.0f, 0.38319999f, 0.136099994f,  1.0f, 0.346500009f, 0.184200004f,  1.0f, 0.310200006f, 0.228200004f,
  1.0f, 0.274300009f, 0.26879999f,  1.0f, 0.238600001f, 0.306199998f,  1.0f, 0.202299997f, 0.340499997f,  1.0f, 0.163900003f, 0.371699989f,
  1.0f, 0.119999997f, 0.400000006f,  1.0f, 0.111000001f, 0.376899987f,  1.0f, 0.101999998f, 0.353500009f,  1.0f, 0.0930000022f, 0.329600006f,
  1.0f, 0.0841000006f, 0.305299997f,  1.0f, 0.0753000006f, 0.280400008f,  1.0f, 0.0666999966f, 0.254799992f,  1.0f, 0.0582000017f, 0.228100002f,
  1.0f, 0.0500000007f, 0.200000003f,  0.987399995f, 0.0460000001f, 0.190500006f,  0.974799991f, 0.0419000015f, 0.180999994f,  0.962199986f, 0.0375999995f, 0.171299994f,
  0.949699998f, 0.0331000015f, 0.161500007f,  0.93720001f, 0.0281000007f, 0.151500002f,  0.924799979f, 0.0226000007f, 0.141299993f,  0.912400007f, 0.0156999994f, 0.130799994f,
};
static const Pal EMBER = {EMBER_V, 48};
static const float AURORA_V[96] = {
  0.119999997f, 1.0f, 0.300000012f,  0.108900003f, 0.991999984f, 0.322100013f,  0.0974999964f, 0.984000027f, 0.342900008f,  0.0855000019f, 0.976000011f, 0.362599999f,
  0.072800003f, 0.967899978f, 0.381399989f,  0.0590999983f, 0.959800005f, 0.399399996f,  0.0434999987f, 0.951600015f, 0.416599989f,  0.0f, 0.931299984f, 0.446799994f,
  0.0f, 0.907700002f, 0.478399992f,  0.0f, 0.883899987f, 0.508300006f,  0.0f, 0.859799981f, 0.536899984f,  0.0f, 0.835300028f, 0.564100027f,
  0.0f, 0.810199976f, 0.59009999f,  0.0f, 0.780900002f, 0.628000021f,  0.0f, 0.744700015f, 0.687600017f,  0.0f, 0.699899971f, 0.755299985f,
  0.0f, 0.646000028f, 0.813899994f,  0.0f, 0.588f, 0.848100007f,  0.0f, 0.531599998f, 0.855499983f,  0.103f, 0.485900015f, 0.861599982f,
  0.153600007f, 0.449099988f, 0.886699975f,  0.195700005f, 0.410899997f, 0.906799972f,  0.230700001f, 0.371300012f, 0.922500014f,  0.2597f, 0.330300003f, 0.934599996f,
  0.283699989f, 0.287f, 0.944000006f,  0.307599992f, 0.246900007f, 0.951300025f,  0.344099998f, 0.230800003f, 0.956099987f,  0.378600001f, 0.214200005f, 0.958700001f,
  0.411199987f, 0.196999997f, 0.959100008f,  0.442200005f, 0.179100007f, 0.957700014f,  0.471799999f, 0.1602f, 0.954599977f,  0.5f, 0.140000001f, 0.949999988f,
};
static const Pal AURORA = {AURORA_V, 32};
static const float HARVEST_V[96] = {
  0.999000013f, 0.0443999991f, 0.0f,  0.995999992f, 0.0891999975f, 0.0f,  0.992999971f, 0.118100002f, 0.0f,  0.99000001f, 0.141100004f, 0.0f,
  0.986999989f, 0.160799995f, 0.0f,  0.984000027f, 0.178299993f, 0.0f,  0.981000006f, 0.194199994f, 0.0f,  0.977900028f, 0.208900005f, 0.0f,
  0.974900007f, 0.222599998f, 0.0f,  0.971899986f, 0.235499993f, 0.0f,  0.968800008f, 0.247700006f, 0.0f,  0.963699996f, 0.266799986f, 0.0f,
  0.957499981f, 0.288599998f, 0.0f,  0.950900018f, 0.309399992f, 0.0f,  0.944199979f, 0.329299986f, 0.0f,  0.937300026f, 0.3486f, 0.0f,
  0.930100024f, 0.367199987f, 0.0f,  0.922800004f, 0.38530001f, 0.0f,  0.915300012f, 0.402799994f, 0.0f,  0.907599986f, 0.4199f, 0.0f,
  0.899699986f, 0.436399996f, 0.0f,  0.892099977f, 0.451499999f, 0.0181000009f,  0.885599971f, 0.46450001f, 0.0f,  0.878700018f, 0.477400005f, 0.0f,
  0.871699989f, 0.490099996f, 0.0f,  0.864499986f, 0.502699971f, 0.0f,  0.85710001f, 0.515100002f, 0.0f,  0.849699974f, 0.5273f, 0.0f,
  0.842100024f, 0.539200008f, 0.0108000003f,  0.833800018f, 0.550400019f, 0.0423000008f,  0.825299978f, 0.561200023f, 0.063000001f,  0.816500008f, 0.571500003f, 0.0816000029f,
};
static const Pal HARVEST = {HARVEST_V, 32};
static const float SPOOKY_V[96] = {
  0.386799991f, 0.0461000018f, 0.921000004f,  0.377799988f, 0.0432999991f, 0.924899995f,  0.368699998f, 0.0405000001f, 0.92869997f,  0.359499991f, 0.0375999995f, 0.932399988f,
  0.350100011f, 0.0346000008f, 0.936100006f,  0.340499997f, 0.0313999988f, 0.939700007f,  0.330900013f, 0.0280000009f, 0.943300009f,  0.321099997f, 0.0241999999f, 0.946699977f,
  0.311100006f, 0.0199999996f, 0.950200021f,  0.300999999f, 0.0149999997f, 0.953499973f,  0.290800005f, 0.0074f, 0.956799984f,  0.317999989f, 0.0544000007f, 0.946500003f,
  0.371899992f, 0.0778999999f, 0.925000012f,  0.439099997f, 0.0856000036f, 0.894400001f,  0.524900019f, 0.0800999999f, 0.84740001f,  0.633599997f, 0.0529999994f, 0.771799982f,
  0.755900025f, 0.0f, 0.654600024f,  0.862399995f, 0.0f, 0.506200016f,  0.932200015f, 0.0f, 0.361900002f,  0.966400027f, 0.0952999964f, 0.238700002f,
  0.976499975f, 0.174199998f, 0.127100006f,  0.975099981f, 0.221900001f, 0.0f,  0.970300019f, 0.241899997f, 0.0f,  0.965399981f, 0.260800004f, 0.0f,
  0.960399985f, 0.278699994f, 0.0f,  0.955200016f, 0.295899987f, 0.0f,  0.949999988f, 0.312299997f, 0.0f,  0.944599986f, 0.328200012f, 0.0f,
  0.939100027f, 0.343600005f, 0.0f,  0.933499992f, 0.358599991f, 0.0f,  0.9278f, 0.373100013f, 0.0f,  0.921999991f, 0.387199998f, 0.0f,
};
static const Pal SPOOKY = {SPOOKY_V, 32};
static const float ROSES_V[96] = {
  0.99879998f, 0.0f, 0.0498999991f,  0.995400012f, 0.0f, 0.0961000025f,  0.991900027f, 0.0f, 0.127299994f,  0.988200009f, 0.0f, 0.152999997f,
  0.984399974f, 0.0f, 0.175699994f,  0.980599999f, 0.0f, 0.1963f,  0.976400018f, 0.0152000003f, 0.215399995f,  0.972100019f, 0.0240000002f, 0.2333f,
  0.967700005f, 0.0315999985f, 0.25029999f,  0.963100016f, 0.0388000011f, 0.266499996f,  0.958299994f, 0.0456000008f, 0.282000005f,  0.949599981f, 0.0900999978f, 0.300199986f,
  0.938799977f, 0.129600003f, 0.319299996f,  0.927699983f, 0.159199998f, 0.337700009f,  0.916400015f, 0.183799997f, 0.355599999f,  0.904900014f, 0.2051f, 0.372900009f,
  0.893299997f, 0.224099994f, 0.389600009f,  0.881500006f, 0.2412f, 0.405800015f,  0.869700015f, 0.256900012f, 0.421499997f,  0.85769999f, 0.271400005f, 0.436699986f,
  0.845700026f, 0.284799993f, 0.451299995f,  0.836799979f, 0.287400007f, 0.466100007f,  0.833299994f, 0.270000011f, 0.482300013f,  0.829100013f, 0.252299994f, 0.499000013f,
  0.824100018f, 0.234099999f, 0.515799999f,  0.818499982f, 0.215200007f, 0.532599986f,  0.812399983f, 0.195299998f, 0.549399972f,  0.805800021f, 0.173700005f, 0.566100001f,
  0.798799992f, 0.149800003f, 0.582599998f,  0.791499972f, 0.121799998f, 0.59890002f,  0.783900023f, 0.0859000012f, 0.614899993f,  0.77609998f, 0.0000999999975f, 0.630599976f,
};
static const Pal ROSES = {ROSES_V, 32};

// ---------------------------------------------------------------- Rainbow
struct RainbowF { float q[3]; float g[GN + 1]; bool hc; float rbc[48]; };
STICKS_PREP void rainbowPrep(const Ctx& c, float* buf) {
  V2_PREP(RainbowF)
  q[0] = frac(c.gx * 0.45f - c.t * 0.11f);
  const float y = c.t * 0.165f - c.gx * 0.35f;
  q[1] = frac(y); q[2] = -flo(y);
  const float y0 = wrap(c.t * 0.05f);
  for (int j = 0; j <= GN; j++) {
    const float s1 = (float)j / (float)GN;
    F.g[j] = s1 * 0.55f + 0.09f * (wnoise(c.gx * 3.1f + 5.0f, s1 * 2.2f - y0, 64.0f) - 0.5f);
  }
  float col[3];
  F.hc = chosen(c, col);
  if (F.hc) {
    for (int e = 0; e < 16; e++) {
      float t0[3];
      shade(col, 0.25f + 0.75f * fabsf((float)e / 8.0f - 1.0f), t0);
      equal(t0);
      copy3(F.rbc + e * 3, t0);
    }
  }
}
STICKS_PIXEL void rainbow(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(RainbowF, rainbowPrep)
  const float h = grid(F->g, s) + q[0];
  // the sheens: 0.6 of the stick apart, a narrow core in a softer glow, each a little different
  const float y = s * (1.0f / 0.6f) - q[1] + 0.5f, k = flo(y), d = (y - k - 0.5f) * 0.6f;
  const float x1 = d * (1.0f / 0.014f), x2 = d * (1.0f / 0.045f);
  const float sh = (0.8f * gs(x1 * x1) + 0.2f * gs(x2 * x2)) * (0.7f + 0.3f * hash((int32_t)(k + q[2]), 3, 411));
  if (F->hc) { const Pal P = {F->rbc, 16}; pal(P, h, true, out); }
  else pal(SPECTRUM, h + 0.04f * sh, true, out);
  const float v = 0.3f + 0.28f * sh;
  out[0] *= v; out[1] *= v; out[2] *= v;
  hot(out, 0.05f * sh * sh);
}

// ---------------------------------------------------------------- Comet
struct CometF { float q[22]; float cmt[48]; };
inline void cometFly(float* q, int o, int32_t cyc, float ph, int late) {
  const float hv = hash(cyc, late, 401), ht = hash(cyc, late, 402);
  const float v0 = (late ? 1.3f : 1.55f) + 0.6f * hv;              // stick lengths a second at the bottom
  const float top = ht < 0.3f ? 0.5f + 1.5f * ht : 1.1f + 0.45f * (ht - 0.3f);   // where it would stop
  const float g = (v0 * v0) / (2.0f * (top + 0.06f));
  const float tau = (ph - (float)late * 0.18f) * 2.4f;             // seconds since it was thrown
  q[o + 5] = (late ? 0.1f : 0.2f) + (late ? 0.06f : 0.12f) * hash(cyc, late, 403);
  q[o + 6] = v0; q[o + 7] = g;
  if (tau <= 0.0f) { q[o] = -9.0f; return; }
  const float z = -0.06f + v0 * tau - 0.5f * g * tau * tau, v = v0 - g * tau;
  const float fade = v < 0.0f ? 1.0f - smooth(-v / g / 0.75f) : 1.0f;
  if (z < -0.1f || z > 1.5f || !(fade > 0.0f)) { q[o] = -9.0f; return; }
  q[o] = z; q[o + 1] = v; q[o + 2] = fade;
  const float sp = v < 0.0f ? -v : v;
  q[o + 3] = sp / 38.0f;                                            // how far it moves in a picture
  q[o + 4] = q[o + 5] * fmaxf(0.02f, fminf(1.0f, sp / 1.2f));     // at the top of its flight it is all head
}
STICKS_PREP void cometPrep(const Ctx& c, float* buf) {
  V2_PREP(CometF)
  const float x = c.t / 2.4f - c.gx * 0.22f;
  const float cf = flo(x), ph = x - cf;
  const int32_t cyc = (int32_t)cf;
  q[0] = cf; q[1] = ph;
  cometFly(q, 2, cyc, ph, 0);
  q[10] = hashU(cyc, 7, 404) < chance(0.35) ? 1.0f : 0.0f;         // a smaller piece follows
  cometFly(q, 11, cyc, ph, 1);
  float col[3], t0[3];
  if (!chosen(c, col)) pal(PARTY, cf / 6.0f + 0.01f, true, col);
  q[19] = col[0]; q[20] = col[1]; q[21] = col[2];
  for (int e = 0; e < 16; e++) {                                    // the tail, pale to the color, at equal light
    shade(col, 1.0f - 0.5f * fminf(1.0f, (float)e / 15.0f * 2.5f), t0);
    equal(t0);
    copy3(F.cmt + e * 3, t0);
  }
}
STICKS_PIXEL void comet(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(CometF, cometPrep)
  out[0] = out[1] = out[2] = 0.0f;
  const float* T1 = q + 19;
  const Pal CMT = {F->cmt, 16};
  for (int m = 0; m < 2; m++) {
    if (m && q[10] == 0.0f) break;
    const int o = m ? 11 : 2;
    const float z = q[o];
    if (z < -1.0f) continue;
    const bool up = q[o + 1] >= 0.0f;
    const float d = up ? z - s : s - z;                              // behind the head > 0
    if (d < -0.04f || d > 0.4f) continue;
    const float gain = (m ? 0.5f : 1.0f) * q[o + 2];
    // the head: a ring smeared over the picture's travel, its light spread over the smear
    const float sm = q[o + 3];
    const float dd = d < 0.0f ? -d : (d > sm ? d - sm : 0.0f);
    const float xh = dd * (1.0f / 0.0065f);
    const float hd = xh < 4.0f ? 0.82f * expf(-xh * xh) * powf(0.016f / (0.016f + sm), 0.6f) * gain : 0.0f;
    float tv = 0.0f, t2[3] = {0.0f, 0.0f, 0.0f};
    if (d > 0.0f) {
      const float w = (d > sm ? d - sm : 0.0f) / q[o + 4];
      if (w < 1.15f) {
        tv = 0.72f * expf(-1.25f * w) * (1.0f - smooth((w - 0.95f) / 0.2f)) * gain * (1.0f - hd);
        pal(CMT, w > 1.0f ? 1.0f : w, false, t2);
      }
    }
    out[0] += t2[0] * tv + hd * (0.65f + 0.35f * T1[0]);
    out[1] += t2[1] * tv + hd * (0.6f + 0.35f * T1[1]);
    out[2] += t2[2] * tv + hd * (0.52f + 0.35f * T1[2]);
  }
  // glitter shed by the main comet on its way up
  const int32_t cyc = (int32_t)q[0];
  if (q[2] > -1.0f && hashU(i, cyc, 405) < chance(0.085)) {
    const float v0 = q[8], g = q[9], r = v0 * v0 - 2.0f * g * (s + 0.06f);
    if (r > 0.0f) {
      const float tp = (v0 - sqrtf(r)) / g;                          // when the head passed this LED
      const float age = q[1] * 2.4f - tp;
      const float life = 0.35f + 0.8f * hash(i, cyc, 406);
      if (age > 0.06f && age < life) {
        const float tw = 0.6f + 0.4f * (0.5f + 0.5f * sinf(age * (17.0f + 13.0f * hash(i, cyc, 407))));
        const float e = 0.52f * tw * (1.0f - smooth((age - life * 0.75f) / (life * 0.25f))) * q[4];
        out[0] += e * (0.45f + 0.55f * T1[0]); out[1] += e * (0.42f + 0.55f * T1[1]); out[2] += e * (0.38f + 0.55f * T1[2]);
      }
    }
  }
}

// ---------------------------------------------------------------- Fire
struct FireF { float q[41]; float g[GN + 1]; float fpw[32]; bool hc; float col[3]; };
static const int FIRE_EMB = 6, FIRE_PUFF = 3;
STICKS_PREP void firePrep(const Ctx& c, float* buf) {
  V2_PREP(FireF)
  F.hc = chosen(c, F.col);
  const float L = perTurn(n);
  q[0] = 1.0f / L;
  const float ko = (float)c.k * 0.37f + c.gx * 2.7f, t = c.t;
  const float hgt = 0.8f + 0.2f * (wnoise(wrap(t * 0.07f, 64.0f), ko * 3.0f + 11.0f, 64.0f) - 0.5f) * 2.0f;   // flame height
  q[1] = hgt;
  q[2] = wrap(t * 0.9f + ko * 5.0f, 64.0f);
  q[3] = wrap(t * 1.2f);
  const float xa = wrap(ko + t * 0.3f, 64.0f), xb = wrap(ko + 17.3f + t * 0.21f, 64.0f), xc = wrap(ko + 31.1f + t * 0.13f, 64.0f);
  const float y1 = wrap(t * 1.55f), y2 = wrap(t * 2.7f), y3 = wrap(t * 4.6f);
  for (int j = 0; j <= GN; j++) {
    const float s1 = (float)j / (float)GN;
    const float nz = wnoise(xa, s1 * 4.2f - y1, 64.0f) * 0.55f + wnoise(xb, s1 * 8.5f - y2 + 3.3f, 64.0f) * 0.3f +
                     wnoise(xc, s1 * 17.0f - y3 + 7.7f, 64.0f) * 0.15f;
    const float r = s1 / hgt;
    F.g[j] = 1.0f - r + (nz - 0.5f) * (0.6f + 1.6f * r);           // solid low down, tongues higher up
  }
  // the picture's light, from the field: a big flame burns a little lower so the supply carries it
  for (int e = 0; e < 32; e++) {
    const float h = (float)e / 31.0f, hp = h * h * (1.6f - 0.6f * h) * 0.84f;
    if (hp < 0.16f) { F.fpw[e] = 0.0f; continue; }
    float v = 0.52f, t0[3];
    if (F.hc) { shade(F.col, hp, t0); v *= 0.35f + 0.65f * hp; } else pal(FIRE, hp, false, t0);
    F.fpw[e] = light(t0) * v * v;
  }
  float load = 0.0f;
  for (int j = 0; j <= GN; j++) {
    const float h = F.g[j] < 0.0f ? 0.0f : (F.g[j] > 1.0f ? 1.0f : F.g[j]);
    load += F.fpw[(int)flo(h * 31.0f + 0.5f)];
  }
  q[40] = fit(load / (float)(GN + 1));
  // puffs: three streams, one every 0.55 s
  for (int p = 0; p < FIRE_PUFF; p++) {
    const float u0 = t / 1.65f + (float)p / (float)FIRE_PUFF + hash(p, c.k, 521), sf = flo(u0), age = (u0 - sf) * 1.65f;
    const int32_t sl = (int32_t)sf;
    const float life = 0.7f + 0.35f * hash(sl, p, 522 + c.k);
    const int o = 4 + p * 3;
    if (age > life) { q[o] = -9.0f; continue; }
    const float a = age / life;
    q[o] = hgt * (0.82f + 0.25f * hash(sl, p, 523 + c.k)) + age * (0.32f + 0.16f * hash(sl, p, 524));
    q[o + 1] = 1.0f / (0.04f - 0.022f * a);
    q[o + 2] = 0.5f * (1.0f - a * a);
  }
  // sparks: each lives in slots of 2.6 s, starts at its own time and place
  for (int e = 0; e < FIRE_EMB; e++) {
    const float u0 = t / 2.6f + hash(e, c.k, 501), sf = flo(u0), age = (u0 - sf) * 2.6f;
    const int32_t sl = (int32_t)sf;
    const float life = 1.2f + 1.2f * hash(sl, e, 502 + c.k);
    const int o = 16 + e * 4;
    if (age > life || hashU(sl, e, 503 + c.k) < chance(0.25)) { q[o] = -99.0f; continue; }
    const float z = 0.04f + 0.25f * hash(sl, e, 504) + age * (0.22f + 0.2f * hash(sl, e, 505));
    const float uu = hash(sl, e, 506) + 0.08f * sinf(age * 3.1f + (float)e);
    // the LED nearest to the point (z, uu) on the spiral
    const float iz = z * (float)n - 0.5f;
    const float turn = flo(iz / L - uu + 0.5f);
    q[o] = L * (turn + uu);
    q[o + 1] = 1.0f - age / life;
    q[o + 2] = 0.55f + 0.45f * sinf(age * (10.0f + 9.0f * hash(sl, e, 507)) + (float)e * 1.7f);
  }
}
STICKS_PIXEL void fire(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(FireF, firePrep)
  const float u = frac((float)i * q[0]);
  float h = grid(F->g, s);
  h += 0.12f * (wnoise(u * 2.0f + q[2], s * 3.0f - q[3], 2.0f) - 0.5f);   // a little difference round the pole
  for (int p = 0; p < FIRE_PUFF; p++) {
    const int o = 4 + p * 3;
    if (q[o] < -1.0f) continue;
    const float d = (s - q[o]) * q[o + 1];
    if (d > -2.0f && d < 2.0f) { const float v = q[o + 2] * expf(-d * d); if (v > h) h = v; }
  }
  if (s < 0.05f) {                                                  // the coals
    const float b = (0.33f + 0.12f * wnoise(u * 2.0f + q[2], q[3] * 0.75f, 2.0f)) * (0.6f + 0.4f * (1.0f - s / 0.05f));
    if (b > h) h = b;
  }
  h = clamp(h);
  h *= h * (1.6f - 0.6f * h) * 0.84f;                               // most of the fire red and orange, the core yellow
  if (h < 0.16f) { out[0] = out[1] = out[2] = 0.0f; }               // too faint to stay red: dark
  else {
    float v = 0.52f * q[40];                                        // the level a stick's supply carries
    if (F->hc) { shade(F->col, h, out); v *= 0.35f + 0.65f * h; }
    else pal(FIRE, h, false, out);
    out[0] *= v; out[1] *= v; out[2] *= v;
  }
  for (int e = 0; e < FIRE_EMB; e++) {                              // the sparks
    const int o = 16 + e * 4;
    if (q[o] < -9.0f) continue;
    const float di = (float)i - q[o];
    if (di > 1.2f || di < -1.2f) continue;
    const float v = (1.0f - (di < 0.0f ? -di : di) / 1.2f) * q[o + 1] * q[o + 2];
    if (v > 0.2f) { out[0] += v; out[1] += v * 0.55f; out[2] += v * 0.12f; }
  }
}

// ---------------------------------------------------------------- Sparkle
struct SparkleF { float q[42]; float g[GN + 1]; bool hc; float col[3]; };
static const int SPARKLE_GLINTS = 3, SPARKLE_CLS = 16;
STICKS_PREP void sparklePrep(const Ctx& c, float* buf) {
  V2_PREP(SparkleF)
  F.hc = chosen(c, F.col);
  const float rate = c.reduced ? 0.45f : 1.0f;
  q[0] = perTurn(n);
  q[1] = frac(c.t / 70.0f);                                         // the color family's place in the palette
  for (int j = 0; j < SPARKLE_CLS; j++) {                           // sixteen classes of star, each its own period
    const float x = c.t * rate / (1.4f + 2.0f * (float)j / 15.0f);
    q[2 + 2 * j] = flo(x); q[3 + 2 * j] = x - flo(x);
  }
  const float y0 = wrap(c.t * 0.07f + (float)c.k * 0.31f);
  for (int j = 0; j <= GN; j++) {                                   // the veils: how many stars are out
    const float s1 = (float)j / (float)GN;
    F.g[j] = 0.17f + 0.3f * smooth((wnoise(s1 * 2.6f + c.gx * 1.9f, y0, 64.0f) - 0.3f) * 2.2f);
  }
  for (int k = 0; k < SPARKLE_GLINTS; k++) {                        // glints: slots of about a second
    const float per = 0.9f + 0.35f * (float)k, x = c.t * rate / per + hash(k, c.k, 611);
    const float sf = flo(x), ph = (x - sf) * per;
    const int32_t sl = (int32_t)sf;
    const int o = 36 + k * 2;
    if (hashU(sl, k, 612 + c.k) < chance(0.4) || ph > 0.3f) { q[o] = -99.0f; continue; }
    q[o] = flo(hash(sl, k, 613 + c.k) * (float)n);
    const float e = sinf(PI_F * ph / 0.3f);
    q[o + 1] = e * e;
  }
}
STICKS_PIXEL void sparkle(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(SparkleF, sparklePrep)
  const float rate = c.reduced ? 0.45f : 1.0f;
  out[0] = out[1] = out[2] = 0.0f;
  // the star at this LED
  const int cl = (int)(hashU(i, c.k, 601) & 15u);
  const float xx = q[3 + 2 * cl] + hash(i, c.k, 602), xi = flo(xx);
  const int32_t cyc = (int32_t)(q[2 + 2 * cl] + xi);
  const float p = xx - xi;
  if (p < 0.42f && below(hashU(i, cyc, 603 + c.k), grid(F->g, s))) {
    const float per = (1.4f + 2.0f * (float)cl / 15.0f) / rate;
    const float e = smooth(p * (1.0f / 0.03f)) * (1.0f - smooth((p - 0.39f) * (1.0f / 0.03f)));
    const float tw = 0.6f + 0.4f * (0.5f + 0.5f * sinf(TAU * (p * per * (1.5f + 2.5f * hash(i, cyc, 606)) + hash(i, cyc, 607))));
    const uint32_t r = hashU(i, cyc, 604) >> 24;
    const float b = r < 140u ? 0.5f : (r < 217u ? 0.72f : 1.0f);   // three brightnesses: many, some, few
    const float cx = hash(i, cyc, 605);
    float t0[3];
    if (F->hc) shade(F->col, 0.5f + 0.5f * cx, t0);
    else {
      pal(PARTY, q[1] + 0.24f * cx, true, t0);
      if (cx > 0.65f) hot(t0, 0.6f);                                // some near white
    }
    set(out, t0, b * e * tw);
    if (b == 1.0f) hot(out, 0.45f * e);
  }
  // glints: a ring of one turn
  const float half = q[0] * 0.5f;
  for (int k = 0; k < SPARKLE_GLINTS; k++) {
    const int o = 36 + k * 2;
    if (q[o] < 0.0f) continue;
    const float d = (float)i - q[o];
    if (d < -half || d > half) continue;
    const float v = q[o + 1];
    float t1[3] = {1.0f, 0.94f, 0.86f};
    if (F->hc) shade(F->col, 0.85f, t1);
    add(out, t1, v);
  }
}

// ---------------------------------------------------------------- Aurora
struct AuroraF { float q[16]; bool hc; float col[3]; };
inline void auroraAt(float s, const AuroraF& F, float out[3]) {
  const float* q = F.q;
  const float above = s - q[0], f = q[15];
  if (above < 0.0f || above > q[1] + 0.05f) { out[0] = out[1] = out[2] = 0.0f; return; }
  const float H = q[1];
  float sg = 0.0f;
  for (int k = 0; k < 3; k++) {
    const int o = 4 + k * 2;
    if (q[o] < -1.0f) continue;
    const float d = (s - q[o]) * (1.0f / 0.07f);
    if (d > -3.0f && d < 3.0f) sg += q[o + 1] * expf(-d * d);
  }
  sg += 1.12f * smooth(1.0f - fabsf(above - q[10]) / 0.054f);
  if (q[11] > 0.0f) sg += 0.85f * smooth(1.0f - fabsf(above - q[11]) / 0.035f);
  float v = (0.28f + 0.6f * expf(-above * (1.0f / 0.09f))) * (1.0f - smooth((above - H) * (1.0f / 0.05f))) * q[2] * (1.0f + 0.75f * sg);
  if (v > 1.0f) v = 1.0f;
  if (F.hc) shade(F.col, 0.62f - 0.4f * clamp(above / H), out);
  else pal(AURORA, above / H, false, out);
  out[0] *= v; out[1] *= v; out[2] *= v;
  if (above < 0.03f) hot(out, 0.22f * (1.0f - above * (1.0f / 0.03f)));   // the edge glows
  out[0] *= f; out[1] *= f; out[2] *= f;
}
STICKS_PREP void auroraPrep(const Ctx& c, float* buf) {
  V2_PREP(AuroraF)
  F.hc = chosen(c, F.col);
  const float t = c.reduced ? c.t * 0.65f : c.t;
  const float x = t / 75.0f, sf = flo(x), ph = (x - sf) * 75.0f;   // spells: slots of 75 s
  const bool on = hashU((int32_t)sf, 5, 701) < chance(0.6);
  const float sw = on ? smooth(ph / 6.0f) * (1.0f - smooth((ph - 16.0f) / 10.0f)) : 0.0f;
  // Opposite lifts on a pair. On a line the hem rolls right and the inner fold travels left.
  const float phase = c.gx * (c.gn == 2 ? 0.5f : 0.78f), fold = TAU * frac(phase - t * 0.035f);
  const float ripple = sinf(TAU * frac(c.gx * 1.15f + t * 0.063f));
  q[0] = 0.205f + 0.113f * sinf(fold) + (c.gn > 2 ? 0.034f * ripple : 0.0f) +
         0.095f * (wnoise(wrap(c.gx * 1.3f - t * 0.02f, 64.0f), wrap(t * 0.015f) + 3.1f, 64.0f) - 0.5f);
  q[10] = 0.225f + 0.148f * ripple;
  q[11] = c.gn > 1 ? -1.0f : 0.225f + 0.14f * cosf(fold);   // crossing folds on a single pole
  q[1] = 0.42f + 0.22f * wnoise(wrap(c.gx * 2.1f + t * 0.013f, 64.0f), wrap(t * 0.02f) + 7.7f, 64.0f);   // how far up it reaches
  q[2] = (0.82f + 0.18f * sw) * (0.84f + 0.16f * wnoise(wrap(c.gx * 4.3f - t * 0.12f, 64.0f), 9.5f, 64.0f));   // the curtain's light
  q[3] = sw;
  for (int k = 0; k < 3; k++) {                                     // swells, from the edge up: one every 3.4 s at most
    const float u0 = t / 3.4f + (float)k / 3.0f + hash(k, c.k, 711), su = flo(u0), age = (u0 - su) * 3.4f;
    const int o = 4 + k * 2;
    if (!below(hashU((int32_t)su, k, 712 + c.k), 0.35f + 0.5f * sw)) { q[o] = -9.0f; continue; }
    q[o] = q[0] + age * 0.3f;
    q[o + 1] = (1.0f - smooth((age - 1.3f) / 1.4f)) * smooth(age / 0.6f);
  }
  // the picture's light, from 64 points along the stick: a bright spell runs a little lower
  q[15] = 1.0f;
  float load = 0.0f, t0[3];
  for (int j = 0; j < 64; j++) { auroraAt(((float)j + 0.5f) / 64.0f, F, t0); load += light(t0); }
  q[15] = fit(load / 64.0f);
}
STICKS_PIXEL void aurora(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(AuroraF, auroraPrep)
  auroraAt(s, *F, out);
}

// ---------------------------------------------------------------- Plasma
struct PlasmaF { float q[5]; float gf[GN + 1], gb[GN + 1]; bool hc; float col[3]; };
static const Pal* const PLASMAS[3] = {&NEBULA, &LAGOON, &EMBER};
inline void plasmaColor(float x, const PlasmaF& F, float out[3]) {
  if (F.hc) shade(F.col, 0.3f + 0.6f * fabsf(frac(x) * 2.0f - 1.0f), out);
  else {
    const int m = (int)F.q[0];
    pal(*PLASMAS[m], x, true, out);
    if (F.q[1] > 0.0f) { float t0[3]; pal(*PLASMAS[(m + 1) % 3], x, true, t0); lerp3(out, out, t0, F.q[1]); }
  }
}
STICKS_PREP void plasmaPrep(const Ctx& c, float* buf) {
  V2_PREP(PlasmaF)
  F.hc = chosen(c, F.col);
  const float t = c.t;
  const float m = t / 90.0f, jf = flo(m), f = smooth((m - jf - 0.8f) / 0.2f);
  q[0] = (float)mod((int)jf, 3); q[1] = f;                         // the mood and the blend to the next
  q[2] = frac(t * 0.035f);
  q[3] = frac(t * 0.2f);
  const float X = c.gx * 2.4f;
  const float ya = wrap(t * 0.16f), yb = wrap(t * 0.13f), yc = wrap(t * 0.08f), yd = wrap(t * 0.1f);
  for (int k = 0; k <= GN; k++) {
    const float Y = ((float)k / (float)GN) * 3.1f;
    const float w1 = wnoise(X * 1.1f + 1.7f, Y + ya, 64.0f);
    const float w2 = wnoise(X * 1.1f + 8.3f, Y - yb + 5.1f, 64.0f);
    F.gf[k] = wnoise(X * 1.3f + w1 * 1.8f, Y * 1.2f + w2 * 1.8f - yc, 64.0f);
    F.gb[k] = wnoise(X * 0.9f + w2 * 1.4f + 3.3f, Y * 0.8f + w1 * 1.4f + yd + 9.1f, 64.0f);
  }
  // the picture's light, from every other point of the fields (the rings add about 0.06)
  float load = 0.0f, t1[3];
  for (int k = 0; k <= GN; k += 2) {
    const float b = F.gb[k], lit = smooth((b - 0.46f) * (1.0f / 0.09f));
    if (lit <= 0.0f) continue;
    plasmaColor(F.gf[k] * 1.5f + q[2], F, t1);
    const float v = lit * (0.39f + 0.2f * smooth((b - 0.6f) * (1.0f / 0.2f)));
    load += v * v * light(t1);
  }
  q[4] = fit(load / (float)(GN / 2 + 1));
}
STICKS_PIXEL void plasma(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(PlasmaF, plasmaPrep)
  const float f = grid(F->gf, s), b = grid(F->gb, s);
  const float lit = smooth((b - 0.46f) * (1.0f / 0.09f));           // clouds, with dark between
  if (lit <= 0.0f) { out[0] = out[1] = out[2] = 0.0f; return; }
  plasmaColor(f * 1.5f + q[2], *F, out);
  // the contour rings, about two turns wide whatever the field's slope (none where it is flat)
  int j = (int)flo(s * (float)GN);
  if (j > GN - 1) j = GN - 1; else if (j < 0) j = 0;
  const float slope = (F->gf[j + 1] - F->gf[j]) * ((float)GN * 3.0f * 0.009f);
  const float cl = frac(f * 3.0f + q[3]) - 0.5f;
  const float z = slope > 1e-4f || slope < -1e-4f ? cl / slope : 99.0f;
  const float line = z < 3.0f && z > -3.0f ? expf(-z * z) : 0.0f;
  const float v = lit * (0.33f + 0.2f * smooth((b - 0.6f) * (1.0f / 0.2f)) + 0.26f * line) * q[4];
  out[0] *= v; out[1] *= v; out[2] *= v;
  hot(out, 0.2f * line * lit);
}

// ---------------------------------------------------------------- Breathe
struct BreatheF { float q[7]; float g[GN + 1]; };
static const float BR_CORE = 0.05f, BR_EMBER = 0.012f, BR_FULL = 0.53f;   // half lengths: the core, the ember, all
inline void breathColor(bool hc, const float col[3], float cyc, float out[3]) {
  if (hc) shade(col, 0.5f, out); else pal(PARTY, cyc / 6.0f + 0.01f, true, out);
  equal(out);
}
STICKS_PREP void breathePrep(const Ctx& c, float* buf) {
  V2_PREP(BreatheF)
  float col[3];
  const bool hc = chosen(c, col);
  // Offset only the intake. Everyone exhales together and rests at the ember.
  const float x = c.t * 0.2f, cyc = flo(x), a = x - cyc;
  const float lag = c.gn == 2 ? c.gx * 0.095f : c.gn > 2 ? fabsf(2.0f * c.gx - 1.0f) * 0.14f : 0.0f;
  const float start = 0.04f + lag;
  const float ph = a < 0.52f ? fmaxf(0.0f, a - start) * 0.52f / (0.52f - start) : a;
  float r, v, cool = 0.0f;                                          // reach, level, how far the core has cooled
  if (ph < 0.1f) {                                                  // the ember brightens into the core
    const float f = smooth(ph / 0.1f);
    r = BR_EMBER + (BR_CORE - BR_EMBER) * f; v = 0.24f + 0.56f * f; cool = 1.0f - f;
  } else if (ph < 0.86f) {                                          // in to the ends, held, back to the core
    const float f = ph < 0.42f ? smooth((ph - 0.1f) / 0.32f) : (ph < 0.52f ? 1.0f : 1.0f - smooth((ph - 0.52f) / 0.34f));
    r = BR_CORE + (BR_FULL - BR_CORE) * f;
    v = 0.8f * powf(BR_CORE / r, 0.425f);                           // about the same light at every reach
  } else {                                                          // the core cools to an ember
    const float f = smooth((ph - 0.86f) / 0.14f);
    r = BR_CORE + (BR_EMBER - BR_CORE) * f; v = 0.8f - 0.56f * f; cool = f;
  }
  q[0] = r; q[1] = v; q[2] = cool;
  q[3] = (float)n / perTurn(n);                                     // turns per unit of s
  float t0[3], t1[3], t2[3];
  breathColor(hc, col, cyc, t0); breathColor(hc, col, cyc + 1.0f, t1);
  lerp3(t2, t0, t1, ph > 0.93f ? smooth((ph - 0.93f) / 0.07f) : 0.0f);
  q[4] = t2[0]; q[5] = t2[1]; q[6] = t2[2];
  const float y = wrap(c.t * 0.35f), xo = c.gx * 3.1f + 1.3f;
  for (int j = 0; j <= GN; j++) F.g[j] = 1.0f + 0.16f * (wnoise(xo, ((float)j / (float)GN) * 7.0f - y, 64.0f) - 0.5f);   // the shimmer
}
STICKS_PIXEL void breathe(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(BreatheF, breathePrep)
  const float d = s < 0.5f ? 0.5f - s : s - 0.5f;
  const float e = (q[0] - d) * q[3];                                // turns inside the edge
  if (e < -0.5f) { out[0] = out[1] = out[2] = 0.0f; return; }
  const float edge = e < 0.0f ? smooth((e + 0.5f) * 2.0f) : 1.0f;
  const float rim = expf(-(e - 0.7f) * (e - 0.7f) * 0.9f);          // the luminous rim
  shade(q + 4, 0.62f - 0.22f * clamp(d / q[0]) - 0.35f * q[2], out);   // paler at the middle
  const float v = q[1] * edge * (1.0f + 0.65f * rim) * grid(F->g, s);
  out[0] *= v; out[1] *= v; out[2] *= v;
}

// ---------------------------------------------------------------- Color Wipe
struct WipeF { float q[22]; };
static const int WIPE_DROPS = 3;
inline void wipeColor(bool hc, const float col[3], int32_t cyc, float out[3]) {
  if (hc) shade(col, (cyc & 1) ? 0.1f : 0.55f, out); else pal(PARTY, (float)cyc / 6.0f + 0.01f, true, out);
  equal(out);
}
STICKS_PREP void wipePrep(const Ctx& c, float* buf) {
  V2_PREP(WipeF)
  float col[3], t0[3], t1[3];
  const bool hc = chosen(c, col);
  const float x = c.t * 0.3f + c.gx * 0.3f, cf = flo(x), ph = x - cf;
  const int32_t cyc = (int32_t)cf;
  q[0] = ph * 1.12f - 0.03f;                                        // the front
  q[1] = (float)n / perTurn(n);
  wipeColor(hc, col, cyc, t0); q[2] = t0[0]; q[3] = t0[1]; q[4] = t0[2];
  shade(t0, 0.92f, t1); hot(t1, 0.35f); q[8] = t1[0]; q[9] = t1[1]; q[10] = t1[2];   // the foam
  shade(t0, 0.75f, t1); q[11] = t1[0]; q[12] = t1[1]; q[13] = t1[2];               // the surge
  wipeColor(hc, col, cyc - 1, t0); q[5] = t0[0]; q[6] = t0[1]; q[7] = t0[2];
  const float tt = ph / 0.3f;                                       // seconds into this wipe
  for (int k = 0; k < WIPE_DROPS; k++) {                            // droplets: hops up out of the front
    const float per = 0.5f + 0.17f * (float)k, u = tt / per + hash(k, cyc, 801), sf = flo(u), a = (u - sf) * per;
    const int32_t sl = (int32_t)sf;
    const float vr = 0.25f + 0.2f * hash(sl, k, 802 + cyc), life = vr / 1.2f;   // up at vr, gravity 2.4
    const int o = 16 + k * 2;
    if (a > life || q[0] < 0.02f || q[0] > 0.98f || hashU(sl, k, 803 + cyc) < chance(0.3)) { q[o] = -9.0f; continue; }
    q[o] = q[0] + vr * a - 1.2f * a * a;
    q[o + 1] = 0.75f * (1.0f - 0.4f * a / life);
  }
}
STICKS_PIXEL void wipe(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(WipeF, wipePrep)
  const float d = s - q[0];
  if (d > 0.0f) { out[0] = q[5] * 0.29f; out[1] = q[6] * 0.29f; out[2] = q[7] * 0.29f; }   // the old color above
  else {                                                            // the new color below, surging behind the front
    const float sg = expf(d * (1.0f / 0.07f));
    lerp3(out, q + 2, q + 11, 0.6f * sg);
    const float v = 0.29f * (1.0f + 1.1f * sg);
    out[0] *= v; out[1] *= v; out[2] *= v;
  }
  const float ft = d * q[1];                                        // turns from the front
  if (ft > -1.6f && ft < 1.6f) {                                    // the foam: a ring a turn and a half tall
    const float f = expf(-ft * ft * 2.2f), v = 0.85f * f;
    out[0] += (q[8] * v - out[0]) * f; out[1] += (q[9] * v - out[1]) * f; out[2] += (q[10] * v - out[2]) * f;
  }
  for (int k = 0; k < WIPE_DROPS; k++) {                            // the droplets, one-turn rings
    const int o = 16 + k * 2;
    if (q[o] < -1.0f) continue;
    const float dd = (s - q[o]) * q[1];
    if (dd < -0.75f || dd > 0.75f) continue;
    const float v = q[o + 1] * smooth((0.75f - (dd < 0.0f ? -dd : dd)) * (1.0f / 0.3f));
    out[0] += (q[11] - out[0]) * v; out[1] += (q[12] - out[1]) * v; out[2] += (q[13] - out[2]) * v;
  }
}

// ---------------------------------------------------------------- Pulse
struct PulseF { float q[14]; };
static const float PU_FROM[3] = {0.5f, 0.0f, 1.0f};
static const float PU_RUN = 2.6f;                                   // the ring's speed, stick lengths a second
STICKS_PREP void pulsePrep(const Ctx& c, float* buf) {
  V2_PREP(PulseF)
  float col[3], t0[3], t1[3];
  const bool hc = chosen(c, col);
  const float rate = c.reduced ? 0.45f : 0.9f, x = c.t * rate, cf = flo(x), age = (x - cf) / rate;
  q[0] = PU_FROM[mod((int)cf, 3)];
  q[1] = age * PU_RUN;                                              // how far the ring has run
  q[2] = age; q[3] = cf; q[4] = (float)n / perTurn(n); q[5] = 1.0f / rate;
  q[6] = PU_RUN / 38.0f;                                            // the ring's run in a picture, smeared
  q[13] = 1.0f - 0.45f * smooth(age / 0.4f);                        // the ring's light
  if (hc) shade(col, 0.5f, t0); else pal(PARTY, cf / 6.0f + 0.01f, true, t0);
  equal(t0); q[7] = t0[0]; q[8] = t0[1]; q[9] = t0[2];
  shade(t0, 0.85f, t1); hot(t1, 0.4f); q[10] = t1[0]; q[11] = t1[1]; q[12] = t1[2];
}
STICKS_PIXEL void pulse(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(PulseF, pulsePrep)
  out[0] = out[1] = out[2] = 0.0f;
  const float d = s > q[0] ? s - q[0] : q[0] - s;
  if (d > q[1] + 0.02f) return;                                     // the ring has not come yet
  const float age = q[2], per = q[5];
  const float te = per * (0.3f + 0.56f * hash(i, (int32_t)q[3], 821));   // this LED's last moment
  if (age < te) {                                                   // the glow, with a glint before it goes
    const float lft = te - age, gl = (lft - 0.06f) * (1.0f / 0.035f);
    float v = 0.28f * smooth((q[1] - d) * q[4] * 0.5f) * (1.0f + 1.3f * gs(gl * gl));
    if (lft < 0.03f) v *= lft * (1.0f / 0.03f);
    out[0] = q[7] * v; out[1] = q[8] * v; out[2] = q[9] * v;
  }
  if (q[1] - d < 0.25f) {                                           // the ring, smeared over its run in a picture
    const float dr = q[1] - d, sm = q[6];
    const float dd = (dr < 0.0f ? -dr : (dr > sm ? dr - sm : 0.0f)) * q[4];
    if (dd < 2.0f) {
      const float v = q[13] * expf(-dd * dd * 1.6f) * sqrtf(1.5f / (1.5f + sm * q[4]));
      out[0] += (q[10] - out[0]) * v; out[1] += (q[11] - out[1]) * v; out[2] += (q[12] - out[2]) * v;
    }
  }
}

// ---------------------------------------------------------------- Chase
struct ChaseF { float q[11]; };
static const float FIL[3] = {1.0f, 0.78f, 0.5f};
STICKS_PREP void chasePrep(const Ctx& c, float* buf) {
  V2_PREP(ChaseF)
  float col[3], t0[3], t1[3];
  const bool hc = chosen(c, col);
  const float rate = c.reduced ? 2.5f : 5.0f, T = 1.0f / rate;
  const float x = c.t * rate - (float)place(c), st = flo(x), f = (x - st) * T;   // seconds into the step
  q[0] = 1.0f / perTurn(n);
  const float low = (1.0f - expf(-T / 0.06f)) * expf(-2.0f * T / 0.15f);   // a bulb's level when it lights
  const float top = 1.0f - (1.0f - low) * expf(-T / 0.06f);                // and when it goes out
  q[1] = 1.0f - (1.0f - low) * expf(-f / 0.06f);                    // just lit
  q[2] = top * expf(-f / 0.15f);                                    // cooling for one step
  q[3] = top * expf(-(T + f) / 0.15f);                              // for two
  for (int k = 1; k <= 3; k++) if (q[k] < 0.3f) q[k] *= smooth((q[k] - 0.16f) * (1.0f / 0.14f));   // out, not faint
  q[4] = (float)mod((int)st, 3);
  if (hc) { shade(col, 0.5f, t0); shade(col, 0.85f, t1); }
  else { pal(PARTY, c.t * 0.02f, true, t0); pal(PARTY, c.t * 0.02f + 0.5f, true, t1); }
  equal(t0); equal(t1);
  q[5] = t0[0]; q[6] = t0[1]; q[7] = t0[2]; q[8] = t1[0]; q[9] = t1[1]; q[10] = t1[2];
}
STICKS_PIXEL void chase(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(ChaseF, chasePrep)
  (void)s;
  out[0] = out[1] = out[2] = 0.0f;
  const float tn = (float)i * q[0];
  const int b = (int)flo(tn / 6.0f);
  const float dc = tn - (float)b * 6.0f - 3.0f;
  if (dc > 0.75f || dc < -0.75f) return;
  const float lv = q[1 + mod((int)q[4] - b, 3)] * smooth((0.75f - (dc < 0.0f ? -dc : dc)) * 4.0f);
  if (lv <= 0.0f) return;
  const int o = (b & 1) ? 8 : 5;
  const float fh = expf(-dc * dc * 8.0f) * 0.7f * smooth((lv - 0.45f) * 2.0f);   // the filament, while hot
  out[0] = (q[o] + (FIL[0] - q[o]) * fh) * lv;
  out[1] = (q[o + 1] + (FIL[1] - q[o + 1]) * fh) * lv;
  out[2] = (q[o + 2] + (FIL[2] - q[o + 2]) * fh) * lv;
}

// ---------------------------------------------------------------- Wave
struct WaveF { float q[28]; };
static const int WAVE_CAUS = 3, WAVE_SPRAY = 4;
STICKS_PREP void wavePrep(const Ctx& c, float* buf) {
  V2_PREP(WaveF)
  float t0[3], t1[3];
  const float ph = c.gx * 0.9f - c.t * 0.28f;
  q[0] = 0.5f + 0.3f * sinf(TAU * frac(ph)) + 0.05f * sinf(TAU * frac(2.0f * ph + 0.11f));   // the surface
  q[1] = (float)n / perTurn(n);
  if (!chosen(c, t0)) pal(PARTY, c.gx * 0.5f + c.t * 0.03f, true, t0);
  equal(t0);
  shade(t0, 0.28f, t1); equal(t1); q[2] = t1[0]; q[3] = t1[1]; q[4] = t1[2];          // the water
  shade(t0, 0.8f, t1); hot(t1, 0.25f); q[5] = t1[0]; q[6] = t1[1]; q[7] = t1[2];      // the surface
  shade(t0, 0.66f, t1); q[8] = t1[0]; q[9] = t1[1]; q[10] = t1[2];                    // caustics
  for (int k = 0; k < WAVE_CAUS; k++) {                             // caustic rings sink from the surface
    const float u = c.t / 2.6f + (float)k / (float)WAVE_CAUS + hash(k, c.k, 811), sf = flo(u), a = u - sf;
    const int o = 12 + k * 2;
    if (hashU((int32_t)sf, k, 812 + c.k) < chance(0.2)) { q[o] = -9.0f; continue; }
    q[o] = q[0] * (1.0f - a) - 0.02f;
    const float e = sinf(PI_F * a);
    q[o + 1] = 0.5f * e * e;
  }
  // spray: each time the swell crests, drops are thrown up from it and fall back
  const float w = 0.25f - ph, cf = flo(w), tc = (w - cf) / 0.28f;   // seconds since the crest
  const int32_t ci = (int32_t)cf;
  for (int k = 0; k < WAVE_SPRAY; k++) {
    const int o = 20 + k * 2;
    const float v0 = 0.22f + 0.22f * hash(ci, k, 821 + c.k), td = 0.04f * (float)k;   // up at v0, gravity 2.2
    const float a = tc - td, end = (v0 + sqrtf(v0 * v0 + 0.11f)) / 2.2f;
    if (a < 0.0f || a > end || hashU(ci, k, 822 + c.k) < chance(0.25)) { q[o] = -9.0f; continue; }
    q[o] = 0.77f + v0 * a - 1.1f * a * a;
    q[o + 1] = 0.75f * (1.0f - 0.5f * a / end);
  }
}
STICKS_PIXEL void wave(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(WaveF, wavePrep)
  const float dt = (s - q[0]) * q[1];                               // turns above the surface
  if (dt < 0.0f) {                                                  // the water: deeper and a little darker down low
    const float v = 0.25f + 0.07f * smooth(1.0f + dt * (1.0f / 30.0f));
    out[0] = q[2] * v; out[1] = q[3] * v; out[2] = q[4] * v;
    for (int k = 0; k < WAVE_CAUS; k++) {
      const int o = 12 + k * 2;
      if (q[o] < -1.0f) continue;
      const float dd = (s - q[o]) * q[1];
      if (dd > -1.5f && dd < 1.5f) { const float f = q[o + 1] * expf(-dd * dd * 2.0f); out[0] += q[8] * f; out[1] += q[9] * f; out[2] += q[10] * f; }
    }
  } else out[0] = out[1] = out[2] = 0.0f;
  if (dt > -12.0f && dt < 1.2f) {                                   // the surface: a bright layer, sharp on top
    const float f = dt > 0.0f ? smooth((1.2f - dt) * (1.0f / 0.7f)) : expf(dt * (1.0f / 3.2f));
    const float v = 0.85f * f;
    out[0] += (q[5] * v - out[0]) * f; out[1] += (q[6] * v - out[1]) * f; out[2] += (q[7] * v - out[2]) * f;
  }
  for (int k = 0; k < WAVE_SPRAY; k++) {                            // spray: one-turn rings above the surface
    const int o = 20 + k * 2;
    if (q[o] < -1.0f || q[o] < q[0]) continue;
    const float dd = (s - q[o]) * q[1];
    if (dd < -0.75f || dd > 0.75f) continue;
    const float v = q[o + 1] * smooth((0.75f - (dd < 0.0f ? -dd : dd)) * (1.0f / 0.3f));
    out[0] += (q[5] - out[0]) * v; out[1] += (q[6] - out[1]) * v; out[2] += (q[7] - out[2]) * v;
  }
}

// ---------------------------------------------------------------- Scanner
struct ScannerF { float q[9]; float g[GN + 1]; };
STICKS_PREP void scannerPrep(const Ctx& c, float* buf) {
  V2_PREP(ScannerF)
  float t0[3], t1[3];
  const float w = wrap(c.t * 1.25f + c.gx * 2.4f, TAU);
  q[0] = 0.5f + 0.46f * sinf(w);                                    // the head
  q[1] = (float)n / perTurn(n);
  q[2] = fabsf(cosf(w)) * 0.46f * 1.25f / 38.0f;                    // its run in a picture
  if (!chosen(c, t0)) { pal(PARTY, c.gx * 0.35f + c.t * 0.02f, true, t0); equal(t0); }
  q[3] = t0[0]; q[4] = t0[1]; q[5] = t0[2];
  shade(t0, 0.9f, t1); hot(t1, 0.5f); q[6] = t1[0]; q[7] = t1[1]; q[8] = t1[2];
  // the afterglow along the stick: the time since the head last passed each point
  for (int j = 0; j <= GN; j++) {
    const float a = ((float)j / (float)GN - 0.5f) / 0.46f;
    if (a <= -1.0f || a >= 1.0f) { F.g[j] = 0.0f; continue; }
    const float as = asinf(a);
    float d1 = w - as; d1 -= flo(d1 / TAU) * TAU;                  // since it passed going up
    float d2 = w - (PI_F - as); d2 -= flo(d2 / TAU) * TAU;         // going down
    const float v = 0.85f * expf(-(d1 < d2 ? d1 : d2) / 1.25f / 0.35f);
    F.g[j] = v > 0.25f ? v : 0.0f;
  }
}
STICKS_PIXEL void scanner(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(ScannerF, scannerPrep)
  out[0] = out[1] = out[2] = 0.0f;
  const float v = grid(F->g, s);
  if (v > 0.25f) {                                                  // the afterglow, cooling to a deeper shade
    shade(q + 3, 0.38f + 0.4f * (v - 0.25f) / 0.6f, out);
    out[0] *= v; out[1] *= v; out[2] *= v;
  }
  const float d = s - q[0], ad = d < 0.0f ? -d : d;
  if (ad < 0.06f) {
    const float sm = q[2], dd = (ad > sm ? ad - sm : 0.0f) * q[1];
    const float h = expf(-dd * dd * 0.9f) * sqrtf(1.2f / (1.2f + sm * q[1]));   // the head
    const float hl = 0.35f * smooth((0.035f - ad) * (1.0f / 0.02f));            // its halo
    out[0] += q[3] * hl; out[1] += q[4] * hl; out[2] += q[5] * hl;
    out[0] += (q[6] - out[0]) * h; out[1] += (q[7] - out[1]) * h; out[2] += (q[8] - out[2]) * h;
  }
}

// ---------------------------------------------------------------- Relay
struct RelayF { float q[11]; };
STICKS_PREP void relayPrep(const Ctx& c, float* buf) {
  V2_PREP(RelayF)
  float t0[3], t1[3];
  const bool solo = c.gn <= 1;
  const int span = solo ? 2 : c.gn;
  const float rate = c.reduced ? 0.5f : 0.8f;
  const float y = c.t * rate / (float)span + (solo ? 0.0f : 0.5f - ((float)place(c) + 0.5f) / (float)span);
  const float m = flo(y), z = solo ? 2.0f * (y - m) : (y - m - 0.5f) * (float)span + 0.5f;
  q[0] = z;
  q[1] = (z - 1.0f) / rate;
  q[10] = solo && z > 1.0f ? 1.0f : 0.0f;
  q[2] = (float)n / perTurn(n);
  q[3] = rate / 38.0f;                                              // its run in a picture
  if (!chosen(c, t0)) { pal(PARTY, m / 6.0f + 0.02f, true, t0); equal(t0); }
  q[4] = t0[0]; q[5] = t0[1]; q[6] = t0[2];
  shade(t0, 0.88f, t1); hot(t1, 0.45f);
  if (q[10]) {
    // Hold at the tip, then chase the draining column with a gold return.
    const float a = clamp((z - 1.07f) / 0.93f);
    q[0] = 1.0f - smooth(a);
    q[3] *= 6.0f * a * (1.0f - a) / 0.93f;
    if (!c.hasColor) { t1[0] = 1.0f; t1[1] = 0.69f; t1[2] = 0.14f; }
  }
  q[7] = t1[0]; q[8] = t1[1]; q[9] = t1[2];
}
STICKS_PIXEL void relay(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(RelayF, relayPrep)
  out[0] = out[1] = out[2] = 0.0f;
  const float z = q[0];
  if (z < -0.05f) return;                                           // not here yet
  // the fill below the ball; once the ball has gone over the top, it drains down in 0.6 s
  const float top = q[1] <= 0.0f ? z : 1.0f - q[1] / 0.6f;
  if (s < top) { const float v = 0.3f + 0.3f * expf((s - z) * (1.0f / 0.1f)); out[0] = q[4] * v; out[1] = q[5] * v; out[2] = q[6] * v; }
  const float dr = q[10] ? s - z : z - s, sm = q[3];
  if (dr > -0.03f && dr < sm + 0.03f) {
    const float dd = (dr < 0.0f ? -dr : (dr > sm ? dr - sm : 0.0f)) * q[2];
    const float h = expf(-dd * dd * 0.7f) * sqrtf(2.0f / (2.0f + sm * q[2]));
    out[0] += (q[7] - out[0]) * h; out[1] += (q[8] - out[1]) * h; out[2] += (q[9] - out[2]) * h;
  }
}

// ---------------------------------------------------------------- Snake
struct SnakeF { float q[14]; };
static const float SN_LEN = 0.7f, SN_COIL = 14.5f;                  // body length in sticks; strip turns a coil
STICKS_PREP void snakePrep(const Ctx& c, float* buf) {
  V2_PREP(SnakeF)
  float t0[3];
  const int gn = c.gn > 1 ? c.gn : 1, idx = place(c);
  const float L = perTurn(n);
  const float Y = c.t * 1.1f / (float)gn;
  q[0] = (float)idx; q[1] = (float)gn; q[2] = (float)(idx & 1);
  q[3] = Y - flo(Y); q[4] = flo(Y);
  q[5] = 1.0f / L; q[6] = (float)n / L;
  q[7] = 1.1f / 38.0f;                                              // the head's run in a picture, in sticks
  for (int k = 0; k < 2; k++) {                                     // this lap's color and the last one's
    if (!chosen(c, t0)) { pal(PARTY, (q[4] - (float)k) / 6.0f + 0.03f, true, t0); equal(t0); }
    q[8 + k * 3] = t0[0]; q[9 + k * 3] = t0[1]; q[10 + k * 3] = t0[2];
  }
}
STICKS_PIXEL void snake(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(SnakeF, snakePrep)
  out[0] = out[1] = out[2] = 0.0f;
  const float coord = q[0] + (q[2] != 0.0f ? 1.0f - s : s);         // along the path, in sticks
  float y = q[3] - coord / q[1];
  const bool back = y < 0.0f;                                       // the head is a lap behind here
  y -= flo(y);
  const float d = y * q[1];                                         // how far behind the head, in sticks
  if (d > SN_LEN) return;
  const int o = back ? 11 : 8;
  const float sm = q[7];
  if (d < 0.02f + sm) {                                             // the head: a full ring, smeared, white hot
    const float dd = (d > sm ? d - sm : 0.0f) * q[6];
    const float h = expf(-dd * dd * 0.8f) * sqrtf(1.5f / (1.5f + sm * q[6]));
    out[0] = q[o] * h; out[1] = q[o + 1] * h; out[2] = q[o + 2] * h;
    hot(out, 0.55f * h);
    if (d < sm) return;
  }
  // the body: a coil round the pole, still on the stick as the body slides along it
  const float f = d / SN_LEN;
  const float ca = frac((float)i * q[5] + s * q[6] / SN_COIL);
  const float dc = ca < 0.5f ? ca : 1.0f - ca;                      // round the pole from the coil's line
  const float hw = 0.29f - 0.1f * f;
  if (dc > hw) return;
  const float v = (0.9f - 0.55f * f) * smooth((hw - dc) * (1.0f / 0.07f)) * smooth((SN_LEN - d) * (1.0f / 0.05f));
  float t1[3];
  shade(q + o, 0.62f - 0.4f * f, t1);
  add(out, t1, v);
}

// ---------------------------------------------------------------- Ping Pong
struct PingpongF { float q[12]; };
static const float PP_V[3] = {2.757f, 1.654f, 0.9925f}, PP_T[3] = {1.3785f, 0.827f, 0.49625f};   // the first reaches the top
static const float PP_REST = 0.29825f, PP_G = 4.0f, PP_CYC = 3.0f;   // the hops and the rest
STICKS_PREP void pingpongPrep(const Ctx& c, float* buf) {
  V2_PREP(PingpongF)
  float t0[3], t1[3];
  const int gn = c.gn > 1 ? c.gn : 1;
  const float x = c.t * (c.reduced ? 0.66f : 1.0f) / PP_CYC;
  float a = (x - flo(x)) * PP_CYC, z = 0.035f, vz = 0.0f, since = a + PP_REST;
  // The first bounce crosses the line. The receiver keeps the last two hops, then serves back.
  const float flight = smooth(a / PP_T[0]);
  const float dx = (c.gx - (((int)flo(x) & 1) ? 1.0f - flight : flight)) * (float)(gn - 1);
  q[0] = smooth((expf(-dx * dx * 1.6f) - 0.25f) * (1.0f / 0.35f));
  for (int h = 0; h < 3; h++) {
    if (a < PP_T[h]) { z = 0.035f + PP_V[h] * a - 0.5f * PP_G * a * a; vz = PP_V[h] - PP_G * a; since = h ? a : a + PP_REST; break; }
    a -= PP_T[h]; since = a;                                        // landed a seconds ago
  }
  q[1] = z; q[2] = (vz < 0.0f ? -vz : vz) / 38.0f; q[3] = since; q[4] = (float)n / perTurn(n);
  q[5] = vz < 0.0f ? 0.4f * smooth((0.3f - z) * (1.0f / 0.26f)) : 0.0f;   // the floor's glow as it falls
  if (!chosen(c, t0)) { pal(PARTY, c.t * 0.03f, true, t0); equal(t0); }
  q[6] = t0[0]; q[7] = t0[1]; q[8] = t0[2];
  copy3(t1, t0); hot(t1, 0.7f); equal(t1);
  q[9] = t1[0]; q[10] = t1[1]; q[11] = t1[2];
}
STICKS_PIXEL void pingpong(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(PingpongF, pingpongPrep)
  out[0] = out[1] = out[2] = 0.0f;
  const float near = q[0];
  if (near <= 0.0f) return;
  const float tn = s * q[4];                                        // turns from the bottom
  if (tn < 3.5f) {                                                  // the floor: its glow, and a flash on landing
    const float fl = 0.85f * gs(q[3] * (1.0f / 0.1f)), gl = q[5];
    const float e = smooth((3.5f - tn) * (1.0f / 1.5f));
    const float v = (gl > fl ? gl : fl) * e;
    out[0] = q[6] * v; out[1] = q[7] * v; out[2] = q[8] * v;
    if (fl > 0.05f) hot(out, fl * 0.5f * e);
  }
  const float dr = s - q[1], sm = q[2];                             // the ball, 7 cm across, smeared over its run
  const float dd = dr < -sm ? -dr - sm : (dr > sm ? dr - sm : 0.0f);
  if (dd < 0.07f) {
    const float e = dd < 0.018f ? 0.0f : (dd - 0.018f) * (1.0f / 0.022f), k = expf(-e * e);
    const float h = 0.92f * k * sqrtf(0.06f / (0.06f + 2.0f * sm));
    if (h > 0.12f) {                                                // its color, hot at the middle
      const float w = dd < 0.012f ? 0.55f * (1.0f - dd / 0.012f) : 0.0f;
      const float r = q[6] + (q[9] - q[6]) * w, g2 = q[7] + (q[10] - q[7]) * w, b = q[8] + (q[11] - q[8]) * w;
      out[0] += (r - out[0]) * h; out[1] += (g2 - out[1]) * h; out[2] += (b - out[2]) * h;
    }
  }
  out[0] *= near; out[1] *= near; out[2] *= near;
}

// ---------------------------------------------------------------- Celebrate
static const int CB_N = 10, CB_L = 3, CB_B = 45, CB_SHOWS = 8;
static const float CB_CYCLE = 10.0f, CB_CLIMB = 0.75f;
static const float CB_GOLD[3] = {1.0f, 0.6f, 0.16f};
// reach, speed, sink, trail, life, glitter, hang
static const float CB_KINDS[7][7] = {
  {0.34f, 2.6f, 0.035f, 0.50f, 1.9f, 0.08f, 0.5f},   // a big round shell
  {0.15f, 3.4f, 0.030f, 0.35f, 1.1f, 0.06f, 0.2f},   // a small one
  {0.27f, 2.2f, 0.050f, 1.30f, 2.9f, 0.10f, 0.2f},   // a gold willow
  {0.24f, 3.2f, 0.030f, 0.40f, 1.0f, 0.26f, 1.3f},   // crackle
  {0.48f, 2.4f, 0.030f, 0.60f, 2.1f, 0.18f, 0.8f},   // the finale
  // Living Day's calm kinds (no white flash and no heart at the burst, and their glitter and heads
  // are ember, not white, so they have no blue of their own): Celebrate never uses them
  {0.30f, 1.6f, 0.030f, 1.60f, 4.0f, 0.12f, 1.0f},   // 5: an evening willow, slow and long
  {0.07f, 1.2f, 0.008f, 0.35f, 9.0f, 0.06f, 2.0f},   // 6: the lantern's embers, falling slowly
};
// the heart's level for each kind
static const float CB_HEART[7] = {1, 1, 1, 1, 1, 0, 0};
static const float CB_EMBER[3] = {1.0f, 0.45f, 0.0f};
// when it bursts, kind, layer, how high (from, span)
static const float CB_SHOW[CB_SHOWS][5] = {
  {1.0f, 0, 0, 0.50f, 0.16f}, {2.4f, 1, 1, 0.22f, 0.14f}, {4.1f, 2, 0, 0.66f, 0.12f}, {4.9f, 1, 1, 0.24f, 0.12f},
  {5.6f, 3, 2, 0.42f, 0.20f}, {7.2f, 1, 1, 0.68f, 0.14f}, {7.85f, 1, 0, 0.28f, 0.16f}, {9.0f, 4, 2, 0.50f, 0.06f},
};
struct CelebrateF { float q[CB_L * CB_B + 2]; };
inline void cbMix(const float a[3], const float b[3], float m, float k, float* q, int o) {
  for (int ch = 0; ch < 3; ch++) q[o + ch] = (a[ch] + (b[ch] - a[ch]) * m) * k;
}
inline void cbShell(const Ctx& c, const float* w, int32_t seed, int idx, float b, const float col[3], const float col2[3], float* q, int o) {
  const int kind = (int)w[1];
  const float* K = CB_KINDS[kind];
  const float reach0 = K[0], speed = K[1], sink = K[2], trail = K[3], life = K[4], glitter = K[5], hang = K[6];
  const bool willow = kind == 2, calm = kind >= 5;
  const float at = w[3] + w[4] * hash(seed, idx, 71);
  q[o + 2] = at;
  q[o + 8] = (b + 1.0f) * 6.0f;
  q[o + 9] = (float)((seed * 7 + idx * 131) & 1023);
  if (b < 0.0f) {                                                   // the rocket and its tail
    const float r = -b / CB_CLIMB, r0 = (0.18f - b) / CB_CLIMB;
    const float p = at * (1.0f - r * r), p0 = r0 < 1.0f ? at * (1.0f - r0 * r0) : 0.0f;
    const float len = fmaxf(0.02f, p - p0);
    q[o + 3] = 1.0f; q[o + 24] = p; q[o + 34] = 1.0f / len;
    q[o] = p - len; q[o + 1] = p + 0.005f;
    copy3(q + o + 12, calm ? CB_EMBER : HOT);                       // its head and its tail
    copy3(q + o + 15, calm ? CB_EMBER : CB_GOLD);
    return;
  }
  q[o + 3] = 2.0f;
  const float x = b / life, e = 1.0f - expf(-speed * b);
  const float b0 = b > trail ? b - trail : 0.0f;
  const float e0 = b0 > 0.0f ? 1.0f - expf(-speed * b0) : 0.0f;
  const float g = sink * b * b, g0 = sink * b0 * b0;
  const float lv = x < 1.0f ? (x < 0.25f ? 1.0f : (1.0f - x) / 0.75f) : 0.0f;
  float lo = at, hi = at;
  for (int j = 0; j < CB_N; j++) {
    const float reach = ((j & 1) ? -1.0f : 1.0f) * reach0 * (1.0f - 0.19f * (float)(j >> 1) + 0.1f * (hash(seed, j, 72) - 0.5f));
    const float p = at + reach * e - g;
    float t = p - (at + reach * e0 - g0);
    if (t >= 0.0f && t < 0.012f) t = 0.012f;
    if (t < 0.0f && t > -0.012f) t = -0.012f;
    q[o + 24 + j] = p; q[o + 34 + j] = 1.0f / t;
    if (p < lo) lo = p;
    if (p > hi) hi = p;
    if (p - t < lo) lo = p - t;
    if (p - t > hi) hi = p - t;
  }
  const float hx = b / 0.4f, half = (0.1f + 0.2f * e) * reach0;     // the heart
  q[o + 4] = 1.0f / half;
  q[o + 5] = hx < 1.0f ? (1.0f - hx) * (1.0f - hx) * (c.reduced ? 0.5f : 1.0f) * CB_HEART[kind] : 0.0f;
  if (hx < 1.0f) { if (at - half < lo) lo = at - half; if (at + half > hi) hi = at + half; }
  q[o + 6] = 1.0f / (reach0 * e + 0.02f);
  const float gx = b / (life + hang);
  q[o + 7] = gx < 1.0f ? glitter * (b < 0.25f ? b * 4.0f : 1.0f) * (1.0f - gx) : 0.0f;
  q[o + 10] = 1.0f - 0.5f * gx;
  q[o + 11] = reach0 * e * 1.05f;
  q[o + 44] = x < 0.6f ? 1.0f : (1.0f - x) * 2.5f;
  const float hotv = calm ? 0.0f : b < 0.35f ? 1.0f - b / 0.35f : 0.0f;
  const float* ends = willow ? CB_GOLD : col;
  const float* mid = willow ? HOT : col2;
  cbMix(mid, HOT, hotv, (willow ? 0.42f : 0.58f) * lv, q, o + 12);
  cbMix(ends, HOT, hotv * 0.7f, (willow ? 0.55f : 0.68f) * lv, q, o + 15);
  cbMix(calm ? CB_EMBER : HOT, CB_GOLD, willow ? 0.7f : calm ? 0.0f : 0.15f, 1.0f, q, o + 18);
  cbMix(ends, calm ? CB_EMBER : HOT, 0.35f + 0.6f * hotv, lv > 0.0f ? 0.35f + 0.65f * lv : 0.0f, q, o + 21);
  const float gm = at - g;
  q[o + 2] = gm;
  q[o] = fminf(lo, gm - q[o + 11]) - 0.004f; q[o + 1] = fmaxf(hi, gm + q[o + 11]) + 0.004f;
}
// One LED of the show; part: the trails and hearts only, for the light worked out in prep.
inline void celebrateAt(float s, int32_t cell, const float* q, float out[3], bool part) {
  out[0] = out[1] = out[2] = 0.0f;
  for (int l = 0; l < CB_L; l++) {
    const int o = CB_B * l;
    if (s < q[o] || s > q[o + 1]) continue;
    float r0 = 0.0f, r1 = 0.0f, r2 = 0.0f;
    if (q[o + 3] < 1.5f) {                                          // the rocket: a white head, a gold tail that sputters
      const float back = q[o + 24] - s;
      if (back < 0.004f) { if (part) continue; r0 = q[o + 12]; r1 = q[o + 13]; r2 = q[o + 14]; }
      else {
        float v = 1.0f - back * q[o + 34];
        v = v * v * (part ? 0.65f : 0.4f + 0.5f * hash(cell, (int32_t)flo(q[o + 8] * 3.0f), 91));
        r0 = q[o + 15] * v; r1 = q[o + 16] * v; r2 = q[o + 17] * v;
      }
    } else {
      float m = 0.0f;
      bool hd = false;                                              // the brightest trail here, and a star's head
      const int32_t tk = (int32_t)flo(q[o + 8] * 2.5f);
      for (int j = s >= q[o + 2] ? 0 : 1; j < CB_N; j += 2) {
        const float d = q[o + 24 + j] - s;
        if (!part && d < 0.0025f && d > -0.0025f && hash(j, tk, 94) < q[o + 44]) hd = true;
        const float v = 1.0f - d * q[o + 34 + j];
        if (v <= 1.0f && v > m) m = v;
      }
      m *= 0.15f + 0.85f * m;
      const float dist = s > q[o + 2] ? s - q[o + 2] : q[o + 2] - s;
      if (m > 0.0f) {
        const float w = dist * q[o + 6] < 1.0f ? dist * q[o + 6] : 1.0f;
        r0 = (q[o + 12] + (q[o + 15] - q[o + 12]) * w) * m;
        r1 = (q[o + 13] + (q[o + 16] - q[o + 13]) * w) * m;
        r2 = (q[o + 14] + (q[o + 17] - q[o + 14]) * w) * m;
      }
      if (hd) { if (q[o + 21] > r0) r0 = q[o + 21]; if (q[o + 22] > r1) r1 = q[o + 22]; if (q[o + 23] > r2) r2 = q[o + 23]; }
      if (q[o + 5] > 0.0f) {                                        // the heart
        float v = 1.0f - dist * q[o + 4];
        if (v > 0.0f) { v = v * (2.0f - v) * q[o + 5]; r0 += HOT[0] * v; r1 += HOT[1] * v; r2 += HOT[2] * v; }
      }
      if (!part && q[o + 7] > 0.0f && dist < q[o + 11]) {           // glitter: a dot comes on at once and fades
        const int32_t q9 = (int32_t)q[o + 9];
        const float y = q[o + 8] + (float)((cell * 79 + q9) & 127) / 128.0f, yf = flo(y);
        if (hash(cell, (int32_t)((float)q9 + 5.0f * yf), 93) < q[o + 7]) {
          float v = 1.0f - (y - yf);
          v *= (0.3f + 0.7f * v) * q[o + 10];
          if (q[o + 18] * v > r0) r0 = q[o + 18] * v;
          if (q[o + 19] * v > r1) r1 = q[o + 19] * v;
          if (q[o + 20] * v > r2) r2 = q[o + 20] * v;
        }
      }
    }
    // too faint to keep its color: left out, so trails and stars end cleanly
    const float mx = r0 > r1 ? (r0 > r2 ? r0 : r2) : (r1 > r2 ? r1 : r2);
    if (mx < 0.2f) continue;
    if (r0 > out[0]) out[0] = r0;
    if (r1 > out[1]) out[1] = r1;
    if (r2 > out[2]) out[2] = r2;
  }
  const float f = q[CB_L * CB_B];
  for (int ch = 0; ch < 3; ch++) out[ch] = (out[ch] > 1.0f ? 1.0f : out[ch]) * f;
}
inline float cbLoad(float* q);
// The show at c.t for this stick into q, in the color col (at the light of full red) or the party
// colors (null); shells that would burst at or after `end` seconds are left out. Fits the picture
// to FIT and returns its light before the fit.
inline float cbFill(const Ctx& c, float end, const float* col, float* q, bool grouped = false) {
  for (int l = 0; l < CB_L; l++) { q[CB_B * l] = 2.0f; q[CB_B * l + 1] = -1.0f; q[CB_B * l + 3] = 0.0f; }
  float cbc[3], cbd[3];
  const bool hc = col != nullptr;
  const int idx = place(c);
  const float cff = flo(c.t / CB_CYCLE), u = c.t - cff * CB_CYCLE;
  const int32_t cf = (int32_t)cff;
  for (int k = 0; k < CB_SHOWS; k++) {
    const float* w = CB_SHOW[k];
    const int kind = (int)w[1];
    const bool finale = kind == 4;
    // Keep Living Day’s own cue timing. In standalone Celebrate, trade opening shells,
    // separate the willow and crackle, then light the whole group for the finale.
    float delay = finale ? 0.0f : 0.45f * (float)(idx & 1);
    if (grouped && c.gn > 1 && !finale) {
      const int side = (cf & 1) ? c.gn - 1 - idx : idx;
      if (c.gn == 2) {
        if ((k & 1) != side) continue;
      } else {
        static const int role[CB_SHOWS] = {0, 2, 1, 0, 2, 1, 0, 0};
        const int lane = 3 * side / c.gn;
        if (lane != role[k]) continue;
      }
      delay = 0.08f * c.gx;
    }
    float b = u - w[0] - delay;
    int32_t cyc = cf;
    if (finale && u < 5.0f) { if (cf < 1) continue; b += CB_CYCLE; cyc--; }   // the finale runs on into the next round
    if ((float)cyc * CB_CYCLE + w[0] >= end) continue;              // a short show (Living Day's) stops here
    if (!(b > -CB_CLIMB && b < CB_KINDS[kind][4] + CB_KINDS[kind][6])) continue;
    const int32_t seed = cyc * CB_SHOWS + k;
    const float x = frac(0.17f * (float)(seed & 1023) + 0.31f * (float)idx);
    if (hc) {
      copy3(cbc, col);
      cbMix(cbc, HOT, 0.45f, 1.0f, cbd, 0);
    } else {
      pal(PARTY, x, true, cbc); equal(cbc);
      pal(PARTY, x + 0.3f, true, cbd); equal(cbd);
    }
    cbShell(c, w, seed, idx, b, cbc, cbd, q, CB_B * (int)w[2]);
  }
  const float load = cbLoad(q);
  q[CB_L * CB_B] = fit(load);
  return load;
}
// The picture's light at full level: the trails and hearts from 128 points along the stick, and
// what is too narrow to sample (rocket heads, star heads, glitter) added up from their sizes and colors.
inline float cbLoad(float* q) {
  const int L = CB_L * CB_B;
  q[L] = 1.0f;
  float load = 0.0f, t2[3];
  for (int j = 0; j < 128; j++) { celebrateAt(((float)j + 0.5f) / 128.0f, 0, q, t2, true); load += light(t2); }
  load /= 128.0f;
  for (int l = 0; l < CB_L; l++) {
    const int o = CB_B * l;
    if (q[o + 3] < 0.5f) continue;
    if (q[o + 3] < 1.5f) { load += 0.009f * light(q + o + 12); continue; }
    const int32_t tk = (int32_t)flo(q[o + 8] * 2.5f);
    const float lh = q[o + 21] * q[o + 21] + q[o + 22] * q[o + 22] + q[o + 23] * q[o + 23];
    for (int j = 0; j < CB_N; j++) {
      const float pj = q[o + 24 + j];
      if (pj > 0.0f && pj < 1.0f && hash(j, tk, 94) < q[o + 44]) load += 0.005f * lh;
    }
    if (q[o + 7] > 0.0f) {
      const float lg = q[o + 18] * q[o + 18] + q[o + 19] * q[o + 19] + q[o + 20] * q[o + 20];
      const float span = 2.0f * q[o + 11] < 1.0f ? 2.0f * q[o + 11] : 1.0f;
      load += span * q[o + 7] * 0.233f * q[o + 10] * q[o + 10] * lg;
    }
  }
  return load;
}
// The show at c.t in the chosen color or the party colors.
inline void celebrateFill(const Ctx& c, float end, float* q) {
  float col[3];
  const bool hc = chosen(c, col);
  cbFill(c, end, hc ? col : nullptr, q, true);
}
STICKS_PREP void celebratePrep(const Ctx& c, float* buf) {
  V2_PREP(CelebrateF)
  celebrateFill(c, 3.0e38f, q);
}
STICKS_PIXEL void celebrate(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(CelebrateF, celebratePrep)
  celebrateAt(s, (int32_t)i / grain(n), q, out, false);
}

// ---------------------------------------------------------------- Living Day
// The stick as your sky through your day (fx2.js has the whole description). Times in prep are
// minutes after the wake time; the celebration (Ctx::cel, celForm, celCol) is played inside it.
static const float LD_GOLD[3] = {0.893141985f, 0.446570992f, 0.0535885207f};
static const float LD_AMBER[3] = {0.952424169f, 0.304775715f, 0.0f};
static const float LD_CYAN[3] = {0.0f, 0.573462367f, 0.819231927f};
static const float LD_STAR[3] = {0.849902689f, 0.526939690f, 0.0f};
static const float LD_WARM_V[12] = {0.998752356f, 0.0499376170f, 0.0f, 0.990341723f, 0.138647839f, 0.0f,
                                    0.952424169f, 0.304775715f, 0.0f, 0.893141985f, 0.446570992f, 0.0535885207f};
static const Pal LD_WARM = {LD_WARM_V, 4};
static const float LD_CAP_V[9] = {0.0f, 0.371390671f, 0.928476691f, 0.554700196f, 0.0f, 0.832050323f,
                                  0.986393929f, 0.0f, 0.164398983f};
static const Pal LD_CAP = {LD_CAP_V, 3};
static const float LD_SUNP_V[12] = {0.990341723f, 0.138647839f, 0.0f, 0.952424169f, 0.304775715f, 0.0f,
                                    0.893141985f, 0.446570992f, 0.0535885207f, 0.717495978f, 0.573996782f, 0.394622803f};
static const float LD_EDGE = 0.012f;
static const int LD_STARS = 7, LD_MOTES = 4;
static const float LD_MOTE = 1.0f / 0.007f;   // a mote's half height, as a factor
// celebration forms: 1 the day's fireworks, 2 evening willows, 3 the lantern, +4 an echo (the same
// goal again within 16 h), 8 the morning's show of a goal kept from the night
static const int LD_DAY = 1, LD_EVENING = 2, LD_LANTERN = 3, LD_ECHO = 4, LD_MORNING = 8;
static const float LD_LEN[9] = {0, 32, 30, 17, 0, 5, 9, 6, 13};
inline float ldLength(int form) { return form >= 1 && form <= 8 ? LD_LEN[form] : 0.0f; }
// evening willows: when they burst, kind, layer, how high (from, span)
static const float LD_WILLOWS[3][5] = {{1.0f, 5, 0, 0.5f, 0.15f}, {9.5f, 5, 1, 0.42f, 0.14f}, {18.0f, 5, 2, 0.56f, 0.12f}};

// The times of the day: W (minutes after midnight), then the length of the day D, sunset, the
// start of the wind-down, in minutes after W.
struct LdTimes { float W, D, S, WD; };
inline LdTimes ldTimes(const Ctx& c) {
  const float W = c.wake >= 0.0f && c.wake < 1440.0f ? c.wake : 420.0f, B = c.bed >= 0.0f && c.bed < 1440.0f ? c.bed : 1350.0f;
  float D = B - W;
  if (D < 0.0f) D += 1440.0f;
  if (D < 360.0f) D = 360.0f;
  LdTimes T;
  T.W = W; T.D = D;
  T.S = fminf(D - 150.0f, fmaxf(D * 0.5f, D - 240.0f));
  if (c.day >= 0 && hashU(c.day, 0, 901) % 5u == 4u) T.S -= 30.0f;   // a day of the long golden hour
  T.WD = D - 90.0f;
  return T;
}
// Minutes after the wake time for the time of day w: -30..0 the dawn, D..1410 the night.
inline float ldRel(float w, float W) {
  float x = w - W;
  if (x < 0.0f) x += 1440.0f;
  if (x >= 1410.0f) x -= 1440.0f;
  return x;
}
// How loud anything drawn over Living Day may be at the time of day (cues): 1 by day, less at dusk
// and in the evening, 0.3 at wind-down, 0 at night.
inline float ldLoud(const Ctx& c) {
  if (!(c.wall >= 0.0f && c.wall < 1440.0f)) return 1.0f;
  const LdTimes T = ldTimes(c);
  const float x = ldRel(c.wall, T.W);
  if (x < 0.0f || x >= T.D) return 0.0f;
  if (x >= T.WD) return 0.3f;
  if (x >= T.S + 30.0f) return 0.45f;
  if (x >= T.S - 60.0f) return 0.6f;
  return 1.0f;
}
// The form a celebration takes now; again: the same goal was celebrated in the last 16 hours.
// 0: kept for the morning.
inline int ldForm(const Ctx& c, bool again) {
  const int e = again ? LD_ECHO : 0;
  if (!(c.wall >= 0.0f && c.wall < 1440.0f)) return LD_EVENING + e;
  const LdTimes T = ldTimes(c);
  const float x = ldRel(c.wall, T.W);
  if (x < 0.0f || x >= T.D - 1.0f) return 0;           // the last minute too: none is cut off at bedtime
  if (x >= T.WD) return LD_LANTERN + e;
  if (x >= T.S - 60.0f) return LD_EVENING + e;
  return LD_DAY + e;
}
// Key frames: rows of m + 1 floats (x, values); the values at x, eased between rows, into out. A row
// placed before the one above it (a short day) is taken as at that row's place.
inline void ldKey(const float* K, int rows, int m, float x, float* out) {
  float ax = K[0];
  if (x <= ax) { for (int j = 0; j < m; j++) out[j] = K[j + 1]; return; }
  for (int r = 1; r < rows; r++) {
    const float* b = K + r * (m + 1);
    const float bx = b[0] > ax ? b[0] : ax;
    if (x < bx) {
      const float* a = b - (m + 1);
      const float f = smooth((x - ax) / (bx - ax));
      for (int j = 0; j < m; j++) out[j] = a[j + 1] + (b[j + 1] - a[j + 1]) * f;
      return;
    }
    ax = bx;
  }
  const float* z = K + (rows - 1) * (m + 1);
  for (int j = 0; j < m; j++) out[j] = z[j + 1];
}
// A band from a to b with soft edges: 1 inside, 0 outside, over LD_EDGE at each end.
inline float ldBand(float s, float a, float b) {
  if (b - a < 0.004f) return 0.0f;
  return smooth((s - a) / LD_EDGE + 0.5f) * smooth((b - s) / LD_EDGE + 0.5f);
}

// First Light shares one sunrise across the wall. All distances are fractions of
// height. A single stick carries both the disk and the rippling strip below it.
static const float LD_HORIZON = 0.143f;
inline float ldSunHeight(float x, float sunset, float elevation) {
  if (x < 0.0f) return LD_HORIZON + x * 0.008f;
  if (x <= 30.0f) return LD_HORIZON + 0.012f * x - 0.00011f * x * x;
  const float noon = sunset * 0.5f;
  if (x >= noon) return LD_HORIZON + 0.577f * elevation;
  // Join the study's last frame (0.404) to the midday maximum, easing
  // to rest. Cap the first tangent so even an extended day climbs monotonically.
  const float u = (x - 30.0f) / (noon - 30.0f);
  const float slope = fminf(0.0054f * (noon - 30.0f), 0.948f);
  return 0.404f + 0.316f * smooth(u) + slope * u * (1.0f - u) * (1.0f - u);
}
// Gaussian profile without exp() in the inner loop. Drop the tails below 0.0002.
inline float ldBell(float d, float w) {
  if (fabsf(d) >= 3.0f * w) return 0.0f;
  const float a = d / w;
  float v = 1.0f - a * a * (1.0f / 128.0f);
  v *= v; v *= v; v *= v; v *= v; v *= v; v *= v; v *= v;
  return v;
}
STICKS_PREP float ldFirstLight(float m, float pos, bool disk, float sun, float dayMix,
                               float keep, float* gr, float* gg, float* gb) {
  const float rise = smooth((m + 26.0f) / 29.0f), meet = smooth((m + 6.0f) / 9.0f);
  const float top = 0.18f + 0.85f * smooth((m + 26.0f) / 45.0f);
  const float radius = 0.022f + 0.008f * smooth((m + 1.0f) / 11.0f);
  const float opening = disk ? smooth((m + 7.0f) / 5.0f) : 0.0f;
  const float level = (disk ? 0.89f : 1.0f) * (1.0f - dayMix) * keep;
  const float warmth = smooth((m + 19.0f) / 27.0f), blue = smooth((m + 3.0f) / 26.0f);
  const float pale = smooth((m + 4.0f) / 18.0f), lit = smooth((m + 6.0f) / 29.0f);
  const float violet = smooth((m + 12.0f) / 29.0f);
  const float gold[3] = {1.0f, 0.65f, 0.13f}, rose[3] = {1.0f, 0.19f, 0.37f};
  const float warm[3] = {1.0f, 0.18f + 0.47f * warmth, 0.06f + 0.07f * warmth};
  const float glow[3] = {1.0f, 0.39f + 0.43f * pale, 0.045f + 0.325f * pale};
  const float opal[3] = {1.0f, 0.19f + 0.63f * lit, 0.37f};
  const float sky[3] = {0.26f - 0.16f * blue, 0.18f + 0.35f * blue, 0.96f + 0.04f * blue};
  const float dusk[3] = {0.65f, 0.16f, 1.0f};
  float tint[3];
  lerp3(tint, dusk, sky, violet);
  const float cloud[3] = {
    0.335f + 0.043f * sinf(m * 0.135f - 0.8f * pos) + 0.0025f * m,
    0.54f + 0.066f * cosf(m * 0.14f - 0.9f * pos) + 0.0023f * m,
    0.778f + 0.033f * sinf(m * 0.161f - 0.7f * pos)
  };
  const float widths[3] = {0.033f, 0.021f, 0.04f};
  float shade[3], shine[3];
  for (int k = 0; k < 3; k++) {
    shade[k] = smooth((m + 20.0f - 6.0f * (float)k) / 12.0f);
    shine[k] = shade[k] * (0.84f + 0.16f * cosf(0.36f * m - (float)k - 0.91f * pos));
  }
  const float reflection = sun + 0.128f + 0.021f * cosf(m * 0.26f);
  const float gleam = pos * meet * (0.27f + 0.10f * cosf(m * 0.47f));
  const float exposure = smooth((m + 30.0f) / 10.0f);
  const float haze = 0.33f * smooth((m + 30.0f) / 12.0f);
  const float gild = 0.64f * smooth((m + 24.0f) / 20.0f);
  // A narrow rose edge carries the earliest light above the low-step cutoff.
  const float thread = 0.31f * smooth((m + 30.0f) / 0.5f) * (1.0f - smooth((m + 15.0f) / 8.0f));
  const float rim = smooth((m + 14.0f) / 15.0f) * (0.34f - 0.13f * pos);
  const float floorLight = smooth((m + 17.0f) / 17.0f) * (0.12f + 0.09f * rise);
  const float water = smooth((m + 7.0f) / 11.0f) * (0.59f + 0.32f * pos);
  const float cap = 0.22f * smooth((m + 11.0f) / 16.0f);
  float* channels[3] = {gr, gg, gb};
  float load = 0.0f;
  for (int j = 0; j <= GN; j++) {
    const float y = (float)j / (float)GN, d = y - LD_HORIZON, dist = sun - y;
    const float above = smooth((d + 0.003f) / 0.005f);
    const float height = smooth((top + 0.08f - y) * 10.0f);
    const float blush = haze * ldBell(d, 0.023f + 0.107f * rise);
    const float edge = ldBell(d, 0.007f + 0.004f * meet);
    const float air = 0.22f * rise * height * above * (0.45f + 0.55f * smooth((y - 0.32f) / 0.68f))
                    * (1.0f - 0.31f * ldBell(y - 0.76f, 0.09f));
    const float halo = rim * above * ldBell(dist, 0.088f + 0.08f * meet);
    const float core = opening * above * smooth((radius + 0.009f - fabsf(dist)) / 0.017f)
                     * (0.82f + 0.08f * ldBell(dist, 0.012f));
    const float back = floorLight * smooth((0.72f - y) / 0.62f);
    const float wave = d < 0.002f ? 0.5f + 0.5f * cosf(85.0f * d - 0.8f * m + 0.52f * pos) : 0.0f;
    const float ripples = (0.12f * rise + water * wave * wave * wave) * smooth((d + 0.152f) / 0.142f) * (1.0f - above);
    const float high = cap * ldBell(y - 0.949f, 0.064f);
    float bank = 0.0f, lining = 0.0f;
    for (int k = 0; k < 3; k++) {
      const float delta = y - cloud[k];
      bank += ldBell(delta, widths[k]) * shade[k];
      lining += ldBell(delta + widths[k] * 0.7f, 0.008f) * shine[k];
    }
    lining *= (0.71f + 0.29f * ldBell(dist, 0.35f)) * (0.42f + 0.12f * pos);
    const float glint = gleam * ldBell(y - reflection, 0.014f);
    for (int ch = 0; ch < 3; ch++) {
      const float base = warm[ch] * (blush + gild * edge + halo + ripples) + tint[ch] * air + rose[ch] * back + sky[ch] * high;
      const float body = fmaxf(0.57f * base, core * glow[ch]) * (1.0f - 0.75f * bank);
      const float dawn = fminf(1.0f, fmaxf(thread * edge * rose[ch], exposure * (body + opal[ch] * lining + gold[ch] * glint)));
      const float old = dayMix > 0.0f ? channels[ch][j] : 0.0f;
      const float value = old * dayMix + dawn * level;
      channels[ch][j] = value;
      load += value * value;
    }
  }
  return load;
}

// q: 0 lit, 1 sun height, 2 core half, 3 core level, 4 hot spot place round the pole (0..1),
// 5 hot spot strength, 6..8 core color, 9 chime place, 10 chime level, 11..13 chime color,
// 14 glint, 15 the fit, 16 stars' level, 17 shooting star place, 18 its level, 19 spark place,
// 20 spark level, 21 lantern place, 22 lantern level, 23 shells on, 24 the lowest place stars sit,
// 30.. stars: LED place (0..1) and level, two each, 61 daylight disk opacity
struct LivingDayF { float q[64]; float gr[GN + 1], gg[GN + 1], gb[GN + 1]; float cb[CB_L * CB_B + 2]; };
STICKS_PREP void livingdayPrep(const Ctx& c, float* buf) {
  V2_PREP(LivingDayF)
  const bool known = c.wall >= 0.0f && c.wall < 1440.0f;
  const LdTimes T = ldTimes(c);
  const float D = T.D, S0 = T.S, WD = T.WD;
  const float x = known ? ldRel(c.wall, T.W) : 240.0f;
  q[0] = x >= -30.0f && x < D ? 1.0f : 0.0f;
  q[23] = 0.0f;
  if (q[0] == 0.0f) return;
  const float tau = known ? (x + 30.0f) * 60.0f : wrap(c.t, 86400.0f);
  const int idx = place(c);
  // the quick motion's seconds: the sticks' shared clock, wrapped at 4096 s (every quick motion
  // repeats within that), so it is exact however long the day has run
  const float tm = c.tick >= 0.0f ? c.tick : wrap(c.t, 4096.0f);
  // the weather: 0 clear, 1 broken clouds, 2 soft, 3 windy, 4 a long golden hour
  const int wx = c.day >= 0 ? (int)(hashU(c.day, 0, 901) % 5u) : 0;
  const float S = S0;                                  // ldTimes moved it for the golden hour
  // a celebration: how far the sky gives way to it
  const int form = c.celForm;
  const float cel = c.cel, len = ldLength(form);
  const bool on = form > 0 && cel >= 0.0f && cel < len;
  const bool big = on && (form == LD_DAY || form == LD_MORNING);
  const float duck = big ? smooth(cel / 1.5f) * (1.0f - smooth((cel - (len - 2.5f)) / 2.0f)) : 0.0f;
  const float keep = 1.0f - 0.9f * duck;

  // how lively the hour is: the most from waking through the morning, less by day, little in the
  // evening, still for the night; and how much of it is the morning's quick motion
  float act, morn;
  {
    const float K[11 * 2] = {-30, 0.2f, -5, 0.45f, 0, 1, 45, 1, 120, 0.75f, 240, 0.6f, S - 120.0f, 0.5f, S - 45.0f, 0.3f,
                             S + 10.0f, 0.16f, WD, 0.08f, WD + 30.0f, 0};
    ldKey(K, 11, 1, x, &act);
    const float Km[7 * 2] = {-30, 0, -5, 0.3f, 0, 1, 60, 1, 150, 0.4f, 300, 0.15f, S - 60.0f, 0};
    ldKey(Km, 7, 1, x, &morn);
  }
  // the warm band at the floor: height, the ramp's place at the floor and at the top, level
  float W4[4];
  {
    const float K[12 * 5] = {
      -30, 0.02f, 0.10f, 0.00f, 0.45f,  -15, 0.10f, 0.35f, 0.05f, 0.46f,  0, 0.22f, 0.72f, 0.28f, 0.48f,
      30, 0.10f, 0.92f, 0.70f, 0.43f,  75, 0.03f, 1, 0.9f, 0.42f,  S - 75.0f, 0.03f, 1, 0.9f, 0.42f,
      S - 20.0f, 0.13f, 0.85f, 0.35f, 0.46f,  S + 30.0f, 0.15f, 0.66f, 0.22f, 0.47f,  WD, 0.09f, 0.55f, 0.18f, 0.47f,
      WD + 60.0f, 0.05f, 0.45f, 0.05f, 0.46f,  D - 10.0f, 0.025f, 0.35f, 0, 0.45f,  D, 0, 0.3f, 0, 0.45f};
    ldKey(K, 12, 4, x, W4);
  }
  // the morning sky is the day's fullest (the light that wakes you), then the sky narrows hour by hour
  float cool, Z2[2];
  {
    const float K[8 * 2] = {0, 0, 15, 0.09f, 45, 0.16f, 100, 0.145f, 200, 0.09f, 320, 0.065f, S - 90.0f, 0.045f, S - 40.0f, 0};
    ldKey(K, 8, 1, x, &cool);
    cool *= keep;
    const float Kz[9 * 3] = {0, 0, 0,  20, 0.06f, 0,  45, 0.11f, 0,  110, 0.09f, 0,  300, 0.065f, 0,  S - 90.0f, 0.045f, 0,
                             S - 30.0f, 0.07f, 0.55f,  S + 20.0f, 0.03f, 0.8f,  S + 35.0f, 0, 0.85f};
    ldKey(Kz, 9, 2, x, Z2);
  }
  const float capH = Z2[0] * keep, capZ = Z2[1];
  // breathing at wind-down: 8 breaths a minute easing to 6 over the first half hour, faint at first,
  // full in the last half hour; in for 40 % of a breath, out for 60 %
  float breath = 0.0f;
  if (x >= WD) {
    const float u = x - WD;
    const float cyc = u < 30.0f ? 8.0f * u - u * u / 30.0f : 210.0f + 6.0f * (u - 30.0f);
    const float p = cyc - flo(cyc);
    const float b = p < 0.4f ? smooth(p / 0.4f) : 1.0f - smooth((p - 0.4f) / 0.6f);
    breath = b * (0.35f + 0.65f * smooth((x - (D - 30.0f)) / 10.0f));
  }
  const float Hw = W4[0] * (1.0f + 0.2f * breath) * keep, wLev = W4[3];   // the breath moves the ember's height, not its level
  const float wa = W4[1], wb = W4[2];
  const float coolLev = (0.47f - 0.07f * smooth((x - 60.0f) / 180.0f)) * smooth(cool / 0.04f);

  // the sun: up from W to S, highest halfway, at 0.72 of the stick
  const float el = x > 0.0f && x < S ? sinf(3.14159265f * x / S) : 0.0f;
  const bool sunOn = x > -2.0f && x < S + 4.0f;
  const float h = ldSunHeight(x, S, el);
  const float pos = c.gn > 1 ? (float)idx / (float)(c.gn - 1) : 0.0f;
  const float dayMix = smooth((x - 30.0f) / 32.0f);
  const float dusk = smooth((x - S + 38.0f) / 30.0f) * (1.0f - smooth((x - S) / (10.0f + 16.0f * pos)));
  const float setting = 1.0f - smooth((x - S + 5.0f) / 9.0f);
  q[61] = dayMix * setting;
  const bool soft = wx == 2;
  const float Rc = (0.024f + 0.014f * el) * (soft ? 1.4f : 1.0f) * (1.0f - 0.6f * duck);
  float core = sunOn ? (soft ? 0.5f : 0.62f) + 0.08f * (1.0f - smooth((x - 60.0f) / 120.0f)) : 0.0f;
  float Rh;
  {
    const float K[6 * 2] = {0, 0.04f, 30, 0.10f, 100, 0.10f, 260, 0.075f, S - 60.0f, 0.055f, S, 0.04f};
    ldKey(K, 6, 1, x, &Rh);
    Rh = Rc + Rh * keep;
  }
  float halo = soft ? 0.40f : 0.45f;
  float sunc[3];
  {
    const float y = el > 0.0f ? powf(el, 0.6f) : 0.0f, z = y * 3.0f;
    int j = (int)flo(z);
    if (j > 2) j = 2;
    const float f = z - (float)j;
    for (int ch = 0; ch < 3; ch++) sunc[ch] = LD_SUNP_V[j * 3 + ch] + (LD_SUNP_V[j * 3 + 3 + ch] - LD_SUNP_V[j * 3 + ch]) * f;
  }
  // clouds cross the sun: passes a slot each, a moment later on each stick along the line
  float cover = 0.0f, lining = 0.0f;
  if (sunOn && x > 20.0f && x < S - 30.0f) {
    static const float PER[5] = {3600, 720, 1800, 515, 1200};
    const float per = PER[wx];
    const float t1 = tau - 4.0f * (float)idx, slf = flo(t1 / per), ph = t1 - slf * per;
    const int32_t sl = (int32_t)slf;
    const float dur = wx == 3 ? 18.0f + 12.0f * hash(sl, 3, 903) : 30.0f + 30.0f * hash(sl, 3, 903);
    const float st = (per - dur - 12.0f) * hash(sl, 4, 904);
    const float a = ph - st;
    if (a > 0.0f && a < dur) {
      cover = smooth(a / 6.0f) * (1.0f - smooth((a - dur + 6.0f) / 6.0f));
      lining = cover;
    }
  }
  core *= 1.0f - 0.5f * cover;
  halo *= (1.0f - 0.25f * cover) * setting;
  const float silver = lining * smooth((x - 0.5f * S) / 35.0f);
  // a glint off the sun, at most three an hour
  float glint = 0.0f;
  if (sunOn && x > 30.0f && x < S - 60.0f) {
    const float slf = flo(tau / 1200.0f);
    const int32_t sl = (int32_t)slf;
    const float at = 60.0f + 1080.0f * hash(sl, 5, 905), a = tau - at - slf * 1200.0f;
    if (hashU(sl, 6, 906) < chance(0.7) && a > 0.0f && a < 0.6f && cover < 0.1f) glint = 0.6f * (1.0f - a / 0.6f);
  }

  // the grid: each band its own color, the brightest one wins (blends of far hues are muddy)
  // light climbs through the bands: slow swells always, quicker ones on top in the morning; rays
  // leave the sun through its halo. Crests are added, so no LED falls into its lowest steps.
  const float upW = wrap(tm * 0.75f), up1 = wrap(tm * 0.5f), up2 = wrap(tm * 1.75f), rayT = tm * 0.375f;
  const float Aw = 0.12f + 0.45f * act, As = 0.6f * act, Ar = 0.5f * act;
  float load = 0.0f, B[3];
  for (int j = 0; dayMix > 0.0f && j <= GN; j++) {
    const float z = (float)j / (float)GN;
    float best = 0.0f, r = 0.0f, g = 0.0f, b = 0.0f;
    // the sun stands in front of the cool band: none of it shows through the halo
    const float dd = fabsf(z - h), eh = sunOn && dd < Rh + LD_EDGE ? ldBand(dd, -1.0f, Rh) : 0.0f;
    float ew = 0.0f;
    if (Hw > 0.004f && z < Hw + LD_EDGE) {                         // the warm band
      const float e = ew = ldBand(z, -1.0f, Hw);
      if (e > 0.0f) {
        const float y = z / Hw;
        pal(LD_WARM, wa + (wb - wa) * (y > 1.0f ? 1.0f : y), false, B);
        const float m = wnoise((float)c.k * 2.3f, z * 7.0f - upW, 64.0f);
        const float fl = 1.0f + Aw * (1.5f * m * m - 0.42f);
        const float v = wLev * fl * (0.85f + 0.15f * (1.0f - y)) * e;
        if (v > best) { best = v; r = B[0] * v; g = B[1] * v; b = B[2] * v; }
      }
    }
    float sky = 1.0f;                                              // the sky's swells, for the cool band and the cap
    if (As > 0.0f && ((cool > 0.004f && sunOn) || capH > 0.004f)) {
      float m = wnoise((float)c.k * 1.7f + 11.0f, z * 5.0f - up1, 64.0f);
      if (morn > 0.0f) m += (wnoise((float)c.k * 1.7f + 18.3f, z * 9.0f - up2, 64.0f) - m) * 0.5f * morn;
      sky = 1.0f + As * (1.6f * m * m - 0.45f);
    }
    if (cool > 0.004f && sunOn) {                                  // the cool sky round the sun
      const float hc = 0.5f * cool, e = fmaxf(ldBand(z, h + Rh, h + Rh + hc), ldBand(z, h - Rh - hc, h - Rh));
      if (e > 0.0f) {
        const float v = coolLev * sky * e * (1.0f - eh) * (1.0f - ew);
        if (v > best) { best = v; r = LD_CYAN[0] * v; g = LD_CYAN[1] * v; b = LD_CYAN[2] * v; }
      }
    }
    if (capH > 0.004f) {                                           // the cap overhead
      const float e = ldBand(z, 1.0f - capH, 2.0f);
      if (e > 0.0f) {
        const float depth = (z - (1.0f - capH)) / capH;
        pal(LD_CAP, capZ + 0.3f * (1.0f - depth) - 0.15f, false, B);
        const float v = 0.42f * (0.8f + 0.2f * depth) * sky * e;
        if (v > best) { best = v; r = B[0] * v; g = B[1] * v; b = B[2] * v; }
      }
    }
    if (eh > 0.0f && dd > Rc * 0.6f) {                             // the halo; a silver lining under a cloud
      const float y = clamp((dd - Rc) / (Rh - Rc));
      const float ray = 1.0f - fabsf(2.0f * frac(dd * 14.0f - rayT) - 1.0f);
      float v = halo * (1.0f - 0.35f * y) * (1.0f + Ar * (0.9f * ray * ray - 0.2f)) * eh;
      lerp3(B, LD_GOLD, LD_AMBER, y * (0.5f + 0.5f * (1.0f - el)));
      if (lining > 0.0f && dd > Rh - 0.02f) {
        const float l = 0.5f * lining * smooth((dd - (Rh - 0.02f)) / 0.008f) * eh;
        if (l > v) { v = l; hot(B, 0.5f); }
      }
      if (v > best) { best = v; r = B[0] * v; g = B[1] * v; b = B[2] * v; }
    }
    // Silver along the lower edge of a passing cloud. The last gold at dusk
    // stays a little longer at the far end of the wall.
    if (silver > 0.0f) {
      const float v = silver * ldBell(z - (h + Rh - 0.01f), 0.013f);
      r += (0.55f - r) * v; g += (0.62f - g) * v; b += (0.67f - b) * v;
    }
    if (dusk > 0.0f) {
      const float v = dusk * ldBell(z - LD_HORIZON, 0.014f);
      r += (0.65f - r) * v; g += (0.38f - g) * v; b *= 1.0f - v;
    }
    F.gr[j] = r; F.gg[j] = g; F.gb[j] = b;
    load += r * r + g * g + b * b;
  }
  if (dayMix < 1.0f) load = ldFirstLight(x, pos, idx == 0, h, dayMix, keep, F.gr, F.gg, F.gb);
  load /= (float)(GN + 1);
  // the core (drawn over the grid)
  q[1] = h; q[2] = Rc; q[3] = core;
  q[4] = frac(tm * 0.125f); q[5] = 0.3f + 0.35f * act;
  q[6] = sunc[0]; q[7] = sunc[1]; q[8] = sunc[2];
  q[14] = glint;
  if (core > 0.0f) load += 2.0f * Rc * core * core * 0.9f * q[61];

  // the hour: a swell rises from the floor into the sun (the afterglow in the evening)
  q[10] = 0.0f;
  if (known && x >= 0.0f && x < 30.0f) {
    // waking: a swell climbs the whole stick every 16 s, every 32 s after the first 20 minutes
    const float per = x < 20.0f ? 16.0f : 32.0f, sec = tm - flo(tm / per) * per - 0.25f * (float)idx;
    if (sec > 0.0f && sec < 5.0f) {
      const float p = sec / 5.0f;
      q[9] = -0.05f + (1.0f - (1.0f - p) * (1.0f - p));
      q[10] = 0.24f * smooth(x / 5.0f) * smooth(p / 0.15f) * (1.0f - smooth((p - 0.7f) / 0.3f));
      q[11] = HOT[0]; q[12] = HOT[1]; q[13] = HOT[2];
      load += 0.06f * q[10] * q[10] * 2.0f;
    }
  }
  if (known && x >= 30.0f && x < WD) {
    const float sec = (c.wall - flo(c.wall / 60.0f) * 60.0f) * 60.0f - 0.25f * (float)idx;
    const bool eve = x >= S + 30.0f;
    const float dur = eve ? 12.0f : 6.0f;
    if (sec > 0.0f && sec < dur) {
      const float p = sec / dur, top = eve ? Hw + 0.03f : fmaxf(h, 0.1f);
      q[9] = -0.05f + (top + 0.05f) * (1.0f - (1.0f - p) * (1.0f - p));
      q[10] = (eve ? 0.15f : 0.2f) * smooth(p / 0.15f) * (1.0f - smooth((p - 0.75f) / 0.25f));
      const float* cc = eve ? LD_AMBER : HOT;
      q[11] = cc[0]; q[12] = cc[1]; q[13] = cc[2];
      load += 0.06f * q[10] * q[10] * 2.0f;
    }
  }
  // warm stars from just after sunset until half an hour into the wind-down
  q[16] = known ? smooth((x - S - 5.0f) / 20.0f) * (1.0f - smooth((x - WD - 10.0f) / 20.0f)) * keep : 0.0f;
  q[24] = Hw + 0.1f;
  if (q[16] > 0.0f) {
    for (int k = 0; k < LD_STARS; k++) {
      const int o = 30 + 2 * k;
      const float life = 40.0f + 50.0f * hash(k, c.k, 911), y = tau / life + hash(k, c.k, 912), cycf = flo(y), a = (y - cycf) * life;
      const int32_t cyc = (int32_t)cycf;
      q[o] = 0.3f + 0.66f * hash(k, cyc, 913 + c.k);
      const float tw = 0.85f + 0.15f * sinf(6.28318531f * (a / (2.5f + hash(k, cyc, 914))));
      q[o + 1] = a < life - 8.0f ? 0.5f * smooth(a / 3.0f) * (1.0f - smooth((a - (life - 11.0f)) / 3.0f)) * tw : 0.0f;
      if (q[o + 1] < 0.3f) q[o + 1] = 0.0f;
      load += q[o + 1] * q[o + 1] / (float)n;
    }
  }
  // a shooting star at dusk and in the evening, at most two an hour, crossing the line
  q[18] = 0.0f;
  if (known && x > S + 10.0f && x < WD) {
    const float slf = flo(tau / 1800.0f);
    const int32_t sl = (int32_t)slf;
    const float at = 30.0f + 1700.0f * hash(sl, 7, 907), a = tau - slf * 1800.0f - at - 0.35f * (float)idx;
    if (hashU(sl, 8, 908) < chance(0.8) && a > 0.0f && a < 0.7f) {
      q[17] = 0.95f - 0.12f * a / 0.7f - 0.05f * hash(sl, 9, 909);
      q[18] = 0.55f * (1.0f - smooth((a - 0.45f) / 0.25f));
    }
  }
  // sparks rise off the afterglow and the ember, now and then
  q[20] = 0.0f;
  if (x > S + 30.0f && x < D - 10.0f) {
    const float tk = tau + 7.0f * (float)c.k, slf = flo(tk / 40.0f);
    const int32_t sl = (int32_t)slf;
    const float at = 37.0f * hash(sl, c.k, 915), a = tk - slf * 40.0f - at;
    if (hashU(sl, c.k, 916) < chance(0.6) && a > 0.0f && a < 2.8f) {
      const float p = a / 2.8f;
      q[19] = Hw + 0.01f + (0.08f + 0.06f * hash(sl, c.k, 917)) * (1.0f - (1.0f - p) * (1.0f - p));
      q[20] = 0.55f * (1.0f - smooth((p - 0.6f) / 0.4f));
      load += q[20] * q[20] * 0.016f;
    }
  }

  // motes rise off the floor's glow into the sky, slowing as they climb: three or so at a time at
  // waking, about one by day, none from the hour before sunset; each stick has its own
  {
    const float pm = act * act * smooth((x + 12.0f) / 10.0f) * (1.0f - smooth((x - (S - 60.0f)) / 40.0f)) * keep;
    float M[3];
    lerp3(M, LD_GOLD, HOT, 0.6f * smooth((x - 30.0f) / 120.0f));
    q[56] = M[0]; q[57] = M[1]; q[58] = M[2];
    q[59] = 2.0f; q[60] = -1.0f;                // the lowest and highest place a mote lights
    for (int j = 0; j < LD_MOTES; j++) {
      const int o = 48 + 2 * j;
      const float tj = tm + 2.0f * (float)j, cf = flo(tj / 8.0f), a = tj - cf * 8.0f;
      const int32_t cyc = (int32_t)cf & 511, id = j + 8 * c.k;
      q[o + 1] = 0.0f;
      if (pm > 0.0f && hash(cyc, id, 931) < pm) {
        const float dur = 5.5f + 2.4f * hash(cyc, id, 932);
        if (a < dur) {
          const float p = a / dur;
          q[o] = 0.7f * Hw + (0.25f + 0.35f * hash(cyc, id, 933)) * p * (1.5f - 0.5f * p);
          const float v = 0.6f * smooth(p / 0.1f) * (1.0f - smooth((p - 0.55f) / 0.45f));
          if (v >= 0.2f) {
            q[o + 1] = v; load += v * v * 0.014f;
            if (q[o] - 0.021f < q[59]) q[59] = q[o] - 0.021f;
            if (q[o] + 0.007f > q[60]) q[60] = q[o] + 0.007f;
          }
        }
      }
    }
  }
  // the celebration
  q[22] = 0.0f;
  float* cb = F.cb;
  const int L = CB_L * CB_B;
  if (on) {
    float col[3];
    if (c.celCol[0] >= 0.0f) { copy3(col, c.celCol); equal(col); } else copy3(col, LD_GOLD);
    const bool coolGoal = col[2] > 0.3f || col[1] > col[0];
    float shellLoad = 0.0f, budget = FIT - load;
    const int style = form & 3;
    const bool echo = (form & 4) && form != LD_MORNING;
    if (form == LD_DAY || form == LD_MORNING || form == LD_DAY + LD_ECHO) {
      Ctx lc = c;
      lc.t = cel;
      shellLoad = cbFill(lc, form == LD_DAY ? 30.0f : form == LD_MORNING ? 10.0f : 1.5f, col, cb);
      q[23] = 1.0f;
    } else if (style == LD_EVENING) {
      // slow willows: gold trails, the goal's color in the hearts' trail; a cool color only there
      for (int l = 0; l < CB_L; l++) { cb[CB_B * l] = 2.0f; cb[CB_B * l + 1] = -1.0f; cb[CB_B * l + 3] = 0.0f; }
      const float* ends = coolGoal ? LD_GOLD : col;
      for (int k = 0; k < (echo ? 1 : 3); k++) {
        const float* w = LD_WILLOWS[k];
        const float b = cel - w[0] - 0.45f * (float)(idx & 1);
        if (!(b > -CB_CLIMB && b < CB_KINDS[5][4] + CB_KINDS[5][6])) continue;
        cbShell(c, w, 300 + k, idx, b, ends, col, cb, CB_B * (int)w[2]);
      }
      shellLoad = cbLoad(cb);
      budget = fminf(budget, 0.35f * FIT);
      q[23] = 1.0f;
    } else if (style == LD_LANTERN) {
      // a lantern rises slowly off the ember and opens into embers that fall slowly
      const float rise = echo ? 5.0f : 7.0f;
      if (cel < rise) {
        const float p = cel / rise;
        q[21] = Hw + (0.42f - Hw) * (1.0f - (1.0f - p) * (1.0f - p) * (1.0f - p));
        q[22] = 0.46f * smooth(p / 0.1f) * (echo ? 1.0f - smooth((p - 0.7f) / 0.3f) : 1.0f);
        load += q[22] * q[22] * 0.028f;
      } else if (!echo) {
        for (int l = 0; l < CB_L; l++) { cb[CB_B * l] = 2.0f; cb[CB_B * l + 1] = -1.0f; cb[CB_B * l + 3] = 0.0f; }
        const float* ends = coolGoal ? LD_AMBER : col;
        const float w[5] = {rise, 6, 0, 0.42f, 0};
        cbShell(c, w, 400, idx, cel - rise, ends, LD_AMBER, cb, 0);
        shellLoad = cbLoad(cb);
        budget = fminf(budget, 0.22f * FIT);
        q[23] = 1.0f;
      }
    }
    if (q[23] != 0.0f) {
      if (budget < 0.03f) budget = 0.03f;
      cb[L] = shellLoad > budget ? sqrtf(budget / shellLoad) : 1.0f;
      load += fminf(shellLoad, budget);
    }
  }
  q[15] = fit(load);
  // the shells are fitted on their own: undo the sky's fit on them
  if (q[23] != 0.0f && q[15] < 1.0f) cb[L] /= q[15];
}
STICKS_PIXEL void livingday(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(LivingDayF, livingdayPrep)
  if (q[0] == 0.0f) { out[0] = out[1] = out[2] = 0.0f; return; }
  // the sky, the bands and the halo from the grid
  out[0] = grid(F->gr, s); out[1] = grid(F->gg, s); out[2] = grid(F->gb, s);
  // the sun's core, finer than the grid, with a hot spot that goes round the pole
  const float d = s - q[1];
  if (q[3] > 0.0f && d < q[2] && d > -q[2]) {
    const float r = d / q[2], body = 1.0f - r * r;
    float u = frac((float)i / perTurn(n) - q[4]);
    u = u < 0.5f ? u : 1.0f - u;
    const float spot = u < 0.3f ? 1.0f - u / 0.3f : 0.0f;
    const float v = q[3] * (0.72f + 0.28f * body) * (1.0f + q[5] * spot * spot);
    const float e = q[61] * smooth((q[2] - fabsf(d)) / 0.006f);
    float B[3] = {q[6] * v, q[7] * v, q[8] * v};
    if (q[14] > 0.0f) hot(B, q[14] * body);
    lerp3(out, out, B, e);
  }
  // the hour's swell: added
  if (q[10] > 0.0f) {
    const float e = (s - q[9]) / 0.06f;
    if (e > -1.0f && e < 1.0f) { const float u = 1.0f - e * e; add(out, q + 11, q[10] * u * u); }
  }
  // stars: single LEDs, so from the side a star blinks out as the pole turns
  if (q[16] > 0.0f && s > q[24]) {
    for (int k = 0; k < LD_STARS; k++) {
      const int o = 30 + 2 * k;
      if (q[o + 1] > 0.0f && i == (int)flo(q[o] * (float)n)) { set(out, LD_STAR, q[o + 1] * q[16]); break; }
    }
  }
  // the shooting star, a spark off the afterglow and the lantern: rings of light
  if (q[18] > 0.0f) {
    const float e = (s - q[17]) / 0.012f;
    if (e > -1.0f && e < 4.0f) { const float v = q[18] * (e < 0.0f ? 1.0f + e : 1.0f - e / 4.0f); set(out, LD_STAR, fmaxf(v, out[0])); }
  }
  if (q[20] > 0.0f) { const float e = (s - q[19]) / 0.008f; if (e > -1.0f && e < 1.0f) set(out, LD_AMBER, q[20] * (1.0f - e * e)); }
  // motes of light rising through the day's sky, each with a short tail below it
  if (s > q[59] && s < q[60]) for (int j = 0; j < LD_MOTES; j++) {
    const int o = 48 + 2 * j;
    if (q[o + 1] > 0.0f) {
      const float e = (s - q[o]) * LD_MOTE;
      if (e > -3.0f && e < 1.0f) {
        const float v = q[o + 1] * (e < 0.0f ? 1.0f + e / 3.0f : 1.0f - e * e);
        if (v > out[0] && v > out[1] && v > out[2]) { out[0] = q[56] * v; out[1] = q[57] * v; out[2] = q[58] * v; }
      }
    }
  }
  if (q[22] > 0.0f) {
    const float e = (s - q[21]) / 0.014f;
    if (e > -1.0f && e < 1.0f) { const float v = q[22] * (1.0f - e * e); if (v > out[0]) set(out, LD_AMBER, v); }
  }
  // a celebration
  if (q[23] != 0.0f) {
    float A[3];
    celebrateAt(s, (int32_t)i / grain(n), F->cb, A, false);
    if (A[0] + A[1] + A[2] > 0.0f) { out[0] = fmaxf(out[0], A[0]); out[1] = fmaxf(out[1], A[1]); out[2] = fmaxf(out[2], A[2]); }
  }
  // fitted to the budget in prep; nothing is left in the LED's lowest steps
  const float f = q[15];
  out[0] *= f; out[1] *= f; out[2] *= f;
  const float mx = out[0] > out[1] ? (out[0] > out[2] ? out[0] : out[2]) : (out[1] > out[2] ? out[1] : out[2]);
  if (mx < 0.2f) { out[0] = out[1] = out[2] = 0.0f; return; }
  if (out[0] > 1.0f) out[0] = 1.0f;
  if (out[1] > 1.0f) out[1] = 1.0f;
  if (out[2] > 1.0f) out[2] = 1.0f;
}

// ---------------------------------------------------------------- Rain
static const int RN_N = 32, RN_B = 12;
struct RainF { float q[8 + RN_N * RN_B]; };
STICKS_PREP void rainPrep(const Ctx& c, float* buf) {
  V2_PREP(RainF)
  float col[3], t0[3], t1[3], t2[3];
  const bool hc = chosen(c, col);
  const float L = perTurn(n), lt = L / (float)n;                    // a turn, in sticks
  // The front takes 8 s across a pair, 20 s across a longer row. Each pole still sees a full 52 s storm.
  const float lag = c.gn > 1 ? c.gx * (c.gn == 2 ? 8.0f : 20.0f) : 0.0f;
  float W = 0.5f - 0.5f * cosf(TAU * frac((c.t - lag) / 52.0f - (c.gn > 1 ? 0.0f : c.gx * 0.05f)));
  W = smooth(W * 0.8f + 0.4f * (wnoise(wrap((c.t - lag) / 9.0f), 3.7f, 256.0f) - 0.5f) + 0.1f);
  q[0] = W;
  const float sp = 1.0f + 0.2f * W, pa = (0.08f + 0.92f * W) * (c.reduced ? 0.5f : 1.0f);
  const float cb = wrap(c.t * 0.012f, 1.0f) + c.gx * 0.08f;
  float load = 0.0f;
  int m = 0;
  for (int j = 0; j < RN_N; j++) {
    const float per = 1.7f + 1.8f * hash(j, c.k, 501);              // longer than the slowest drop's fall and splash
    const float u = c.t / per + hash(j, c.k, 502), cf = flo(u), a = (u - cf) * per;
    const int32_t cyc = (int32_t)cf;
    const float vj = sp * (0.8f + 0.45f * hash(j, c.k, 505));       // this drop's speed, V1's range
    const float hit = (-0.62f + sqrtf(0.3844f + 0.6784f / vj)) / 0.32f;   // seconds to the bottom
    if (a > hit + 0.12f || !below(hashU(cyc, j + 37 * c.k, 503), pa)) continue;
    const int o = 8 + m * RN_B;
    m++;
    const float z = 1.06f - vj * (0.62f * a + 0.16f * a * a), v = vj * (0.62f + 0.32f * a);
    q[o] = z;
    q[o + 1] = v / 38.0f;                                           // its run in a picture
    q[o + 2] = q[o + 1] + 0.05f + 0.04f * v;                        // the streak above it, its run included
    q[o + 3] = 0.85f;
    q[o + 4] = a > hit ? (c.reduced ? 0.3f : 0.6f) * expf(-(a - hit) * (1.0f / 0.06f)) : 0.0f;   // the splash
    if (hc) { copy3(t0, col); shade(t0, 0.38f + 0.24f * hash(cyc, j, 504), t1); equal(t1); }
    else { pal(PARTY, cb + 0.28f * hash(cyc, j + 37 * c.k, 504), true, t1); equal(t1); }
    q[o + 5] = t1[0]; q[o + 6] = t1[1]; q[o + 7] = t1[2];
    shade(t1, 0.78f, t2); equal(t2);
    q[o + 8] = t2[0]; q[o + 9] = t2[1]; q[o + 10] = t2[2];
    if (a > hit) { q[o + 3] = 0.0f; q[o + 2] = 0.0f; }              // landed: only the splash is left
    load += 0.197f * q[o + 2] + 0.143f * lt + q[o + 4] * q[o + 4] * 1.6f * lt * light(HOT);
  }
  q[1] = (float)m;
  q[2] = lt;
  q[3] = fit(load);
}
STICKS_PIXEL void rain(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(RainF, rainPrep)
  out[0] = out[1] = out[2] = 0.0f;
  const float lt = q[2];
  const int m = (int)q[1];
  for (int k = 0; k < m; k++) {
    const int o = 8 + k * RN_B;
    const float d = s - q[o];
    if (q[o + 4] > 0.0f && s < 1.6f * lt) {                         // the splash: a ring at the bottom
      const float y = s / lt, v = q[o + 4] * (y < 0.8f ? 1.0f : 1.0f - (y - 0.8f) / 0.8f);
      if (v > out[0] && v > 0.2f) { out[0] = q[o + 8] * v; out[1] = q[o + 9] * v; out[2] = q[o + 10] * v; hot(out, 0.5f * v); }
    }
    if (q[o + 3] <= 0.0f) continue;
    const float Lt = q[o + 2];
    if (d < -0.6f * lt || d > Lt) continue;
    // the streak: brightest at its foot (the drop), falling away above it, cut before it is faint
    float v;
    if (d < 0.0f) v = q[o + 3] * (1.0f + d / (0.6f * lt));
    else { const float x = 1.0f - d / Lt; v = q[o + 3] * powf(x, 1.3f); }
    if (v < 0.2f) continue;
    const float pf = d < 0.0f ? 1.0f : (d < 1.5f * lt ? 1.0f - d / (1.5f * lt) : 0.0f);   // paler at the foot
    const float r0 = (q[o + 5] + (q[o + 8] - q[o + 5]) * pf) * v, r1 = (q[o + 6] + (q[o + 9] - q[o + 6]) * pf) * v;
    const float r2 = (q[o + 7] + (q[o + 10] - q[o + 7]) * pf) * v;
    if (r0 > out[0]) out[0] = r0;
    if (r1 > out[1]) out[1] = r1;
    if (r2 > out[2]) out[2] = r2;
  }
  const float f = q[3];
  out[0] *= f; out[1] *= f; out[2] *= f;
}

// ---------------------------------------------------------------- Stack
struct StackF { float q[72]; float skc[24]; };                     // the blocks' places, their colors
static const float SK_RIM = 0.72f, SK_FILL = 0.23f;
STICKS_PREP void stackPrep(const Ctx& c, float* buf) {
  V2_PREP(StackF)
  float col[3], t1[3], t2[3];
  const bool hc = chosen(c, col);
  const float lt = perTurn(n) / (float)n;
  q[0] = lt;
  const float x = c.t * (c.reduced ? 0.8f : 1.2f) + (c.gn > 1 ? 0.0f : c.gx * 2.0f), cyc = flo(x / 10.0f);
  const float phase = x - cyc * 10.0f;
  const float side = ((int)cyc & 1) ? 1.0f - c.gx : c.gx;
  // Paired towers grow from opposite ends, meeting at the fourth landing.
  // The line starts as a staircase, then levels just before the shared highlight.
  const float delay = c.gn == 2 ? 0.62f * side * fabsf(sinf(phase * (PI_F / 4.0f))) :
                      c.gn > 2 ? 2.6f * side * smooth((8.0f - phase) / 4.0f) : 0.0f;
  const float u = phase >= 8.0f ? phase : phase - delay;
  q[4] = c.gn == 2 && side > 0.5f ? 1.0f : 0.0f;
  float drop = 0.0f;                                                // how far the whole stack has dropped
  if (u > 8.7f) { const float tau = (u - 8.7f) / 1.2f; drop = 0.86f * tau * tau; }
  q[2] = u >= 8.0f && u < 8.7f ? (u - 8.0f) / 0.55f * 1.15f - 0.05f : -1.0f;   // the highlight's height
  float load = 0.0f;
  for (int b = 0; b < 8; b++) {
    const int o = 8 + b * 8;
    float lo = (float)b / 8.0f - drop, hi = (float)(b + 1) / 8.0f - drop, lv = 1.0f;   // its place
    if ((float)b > u) { q[o + 7] = 0.0f; continue; }                // not yet
    if ((float)b == flo(u) && u < 8.0f) {                           // falling, then landing with a squash
      const float ph = u - (float)b;
      if (ph < 0.85f) {
        const float f = ph / 0.85f, low = 1.0f - f * f * (1.0f - (float)b / 8.0f);
        lo = low; hi = low + 0.125f;
        q[o + 6] = 2.0f * f * (1.0f - (float)b / 8.0f) / 0.85f * 1.2f / 38.0f;   // its run in a picture
      } else {
        const float a = (ph - 0.85f) / 1.2f, sq = 0.16f * expf(-a * 9.0f) * cosf(a * 38.0f);
        hi = lo + 0.125f * (1.0f - sq);
        q[o + 6] = 0.0f;
      }
      lv = 1.06f;
    } else q[o + 6] = 0.0f;
    // the jolt from the block that landed last runs down the stack
    float jolt = 0.0f;
    const float top = flo(u);
    if (u < 8.0f && (float)b < top) {
      const float since = (u - top - 0.85f) / 1.2f - (top - (float)b) * 0.035f;
      if (since > 0.0f) jolt = 0.5f * expf(-since * since * 150.0f);
    }
    q[o] = lo; q[o + 1] = hi; q[o + 2] = lv; q[o + 7] = 1.0f;
    q[o + 5] = jolt;
    if (hc) shade(col, (b & 1) ? 0.38f : 0.62f, t1);
    else pal(PARTY, cyc * 0.21f + (float)b * 0.13f, true, t1);
    equal(t1);
    copy3(F.skc + b * 3, t1);
    const float vis = (hi < 0.0f ? 0.0f : hi) - (lo < 0.0f ? 0.0f : lo);
    if (vis > 0.0f) {
      const float rim = SK_RIM * lv, fill = (SK_FILL + jolt * 0.3f) * lv;
      t2[0] = t1[0] * rim; t2[1] = t1[1] * rim; t2[2] = t1[2] * rim; hot(t2, 0.25f * rim);
      load += 2.0f * lt * light(t2) + (vis - 2.5f * lt) * fill * fill + q[o + 6] * rim * rim;
    }
  }
  q[3] = fit(load);
}
STICKS_PIXEL void stack(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(StackF, stackPrep)
  if (q[4]) s = 1.0f - s;
  out[0] = out[1] = out[2] = 0.0f;
  const float lt = q[0];
  for (int b = 0; b < 8; b++) {
    const int o = 8 + b * 8;
    if (q[o + 7] == 0.0f) continue;
    const float lo = q[o], hi = q[o + 1] + q[o + 6];                // a falling block smeared over its run
    if (s < lo || s >= hi || s < 0.0f) continue;
    const float e = (s - lo < hi - s ? s - lo : hi - s) / lt;       // turns in from its nearer edge
    if (e < 0.25f) break;                                           // the seam between two blocks
    const float lv = q[o + 2] * q[3];
    const float* col = F->skc + b * 3;
    float v = (SK_FILL + q[o + 5] * 0.3f) * lv, pale = 0.0f;
    if (e < 1.25f) { v = SK_RIM * lv; pale = 0.25f; }               // its rims, a turn wide
    if (q[2] > 0.0f) {                                              // the highlight climbing the full stack
      const float dh = (s - q[2]) / (3.0f * lt);
      if (dh > -1.0f && dh < 1.0f) { const float h = 1.0f - dh * dh; v += (0.85f * q[3] - v) * h * 0.8f; pale += 0.3f * h; }
    }
    out[0] = col[0] * v; out[1] = col[1] * v; out[2] = col[2] * v;
    if (pale > 0.0f) hot(out, pale * v);
    break;
  }
}

// ---------------------------------------------------------------- Stripes
struct StripesF { float q[15]; };
static const float ST_BAND = 0.27f, ST_PIN = 0.86f;
STICKS_PREP void stripesPrep(const Ctx& c, float* buf) {
  V2_PREP(StripesF)
  float col[3], t1[3], t2[3];
  const bool hc = chosen(c, col);
  q[0] = wrap(c.gx * 0.5f - c.t * 0.5f, 1.0f);
  q[1] = (float)n / perTurn(n);
  const float x = wrap(c.t * 0.02f, 1.0f) + c.gx * 0.1f;
  for (int k = 0; k < 2; k++) {
    if (hc) shade(col, k ? 0.15f : 0.5f, t1);
    else pal(PARTY, x + 0.5f * (float)k, true, t1);
    equal(t1);
    q[2 + k * 6] = t1[0]; q[3 + k * 6] = t1[1]; q[4 + k * 6] = t1[2];
    shade(t1, 0.8f, t2); equal(t2);
    q[5 + k * 6] = t2[0]; q[6 + k * 6] = t2[1]; q[7 + k * 6] = t2[2];
  }
  // the light: the bands, and a pinstripe at each edge (about 1.33 turns of it at full level)
  const float edges = flo(2.0f * (5.0f + q[0])) - flo(2.0f * q[0]), lt = 1.0f / q[1];
  q[14] = fit(ST_BAND * ST_BAND * (1.0f - edges * 2.2f * lt) + edges * 1.33f * lt * ST_PIN * ST_PIN);
}
STICKS_PIXEL void stripes(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(StripesF, stripesPrep)
  const float x = s * 2.8f + s * s * 2.2f + q[0];                  // periods: two bands each
  const float y = x * 2.0f, bf = flo(y), f = y - bf;
  const int o = ((int32_t)bf & 1) ? 8 : 2;
  const float fb = f < 0.5f ? f : 1.0f - f;                         // to the nearer edge, in bands
  const float turns = fb / (2.0f * (2.8f + 4.4f * s)) * q[1];
  const float v = ST_BAND * q[14];
  out[0] = q[o] * v; out[1] = q[o + 1] * v; out[2] = q[o + 2] * v;
  if (turns < 1.1f) {                                               // the pinstripe
    const float p = turns < 0.45f ? 1.0f : 1.0f - (turns - 0.45f) / 0.65f, pv = ST_PIN * q[14] * p;
    out[0] += (q[o + 3] * pv - out[0]) * p; out[1] += (q[o + 4] * pv - out[1]) * p; out[2] += (q[o + 5] * pv - out[2]) * p;
  }
}

// ---------------------------------------------------------------- Confetti
static const int CF_TURNS = 260, CF_BURST = 36;
struct ConfettiF { float q[3]; float cfc[3 * CF_TURNS]; float cfw[CF_TURNS]; };
inline void cfPut(ConfettiF& F, int cell, int turns, const float col[3], float v, float glint) {
  if (cell < 0 || cell >= turns || v < 0.2f) return;
  const int k = cell * 3;
  if (v * v * light(col) <= F.cfw[cell]) return;                   // the brighter piece wins a turn
  F.cfw[cell] = v * v * light(col);
  F.cfc[k] = col[0] * v; F.cfc[k + 1] = col[1] * v; F.cfc[k + 2] = col[2] * v;
  if (glint > 0.0f) { hot(F.cfc + k, glint * v); F.cfw[cell] = light(F.cfc + k); }
}
STICKS_PREP void confettiPrep(const Ctx& c, float* buf) {
  V2_PREP(ConfettiF)
  float col[3], t1[3];
  const bool hc = chosen(c, col);
  const float L = perTurn(n);
  const int turns = (int)fminf(259.0f, ceilf((float)n / L));
  q[0] = L; q[1] = (float)turns;
  for (int k = 0; k < turns; k++) { F.cfc[3 * k] = F.cfc[3 * k + 1] = F.cfc[3 * k + 2] = 0.0f; F.cfw[k] = 0.0f; }
  const float rf = c.reduced ? 0.5f : 1.0f;
  // pieces in the air: each turn has its own times
  for (int h = 0; h < turns; h++) {
    const float per = 1.2f + 1.4f * hash(h, c.k, 601);
    const float u = c.t / per + hash(h, c.k, 602), cf = flo(u), a = (u - cf) * per;
    const int32_t cyc = (int32_t)cf;
    const float life = 0.6f + 0.5f * hash(h, cyc, 603);
    if (a > life || hashU(h, cyc + 7 * c.k, 604) >= chance(0.85)) continue;
    // PI_F is a hair over pi, so at x = 1 the sine is a hair under 0 and its power is not a number,
    // which the strip shows as one turn of full white, even at brightness 0 (a stick that is off).
    const float x = a / life, env = powf(fmaxf(0.0f, sinf(PI_F * x)), 0.6f);
    const float glints = 2.0f + flo(3.0f * hash(h, cyc, 605));      // 2 to 4 as it tumbles
    const float g = cosf(TAU * (glints * x * rf + hash(h, cyc, 606)));
    const float gl = g > 0.0f ? g * g * g * g : 0.0f;
    const float v = 0.9f * env * (0.45f + 0.55f * gl);
    if (hc) copy3(t1, col);
    else pal(PARTYQ, hash(h, cyc, 607), true, t1);
    const int cell = h - (int)flo(a * (0.8f + 1.2f * hash(h, cyc, 608)));   // drifting down
    cfPut(F, cell, turns, t1, v, 0.45f * gl);
  }
  // One surprise cannon every 30 s. Trade the toss and catch, or fan out and drift back.
  const int32_t R = (int32_t)flo(c.t / 30.0f);
  for (int32_t r = R - 1; r <= R; r++) {
    const float tb = (float)r * 30.0f + 6.0f + 18.0f * hash(r, 0, 611);
    const float side = (r & 1) ? 1.0f - c.gx : c.gx, gust = (c.t - tb) * (c.reduced && c.gn > 1 ? 0.7f : 1.0f);
    const float tau = gust - (c.gn > 2 ? 1.32f * side : 0.0f);
    if (tau < 0.0f || tau > 6.0f) continue;
    // On a pair the same individual pieces cross over near their apex.
    const float pass = smooth((tau - 0.72f) / 0.56f);
    const float gain = c.gn == 2 ? (side < 0.5f ? 1.0f - pass : pass) : 1.0f;
    if (gain <= 0.0f) continue;
    if (tau < 0.09f && !c.reduced) {                                // the cannon's flash: two turns at the bottom
      cfPut(F, 0, turns, HOT, 0.9f * (1.0f - tau / 0.09f), 0.0f); cfPut(F, 1, turns, HOT, 0.6f * (1.0f - tau / 0.09f), 0.0f);
    }
    for (int j = 0; j < CF_BURST; j++) {
      const float v0 = 1.2f + 1.3f * hash(r, j, 612), kd = 2.6f, fall = 0.06f + 0.06f * hash(r, j, 613);
      const float z = 0.03f + (v0 / kd) * (1.0f - expf(-kd * tau)) - fall * tau;
      const float t0 = tau - 1.0f / 38.0f;
      const float z0 = tau > 1.0f / 38.0f ? 0.03f + (v0 / kd) * (1.0f - expf(-kd * t0)) - fall * t0 : 0.03f;
      const float life = 3.0f + 2.5f * hash(r, j, 614);
      if (tau > life || z < 0.0f) continue;
      const float env = tau < life - 0.6f ? 1.0f : (life - tau) / 0.6f;
      const float fr = tau < 0.5f ? 9.0f : 5.0f + 2.0f * hash(r, j, 615);
      const float g = cosf(TAU * (fr * tau * rf + hash(r, j, 616))), gl = g > 0.0f ? g * g * g * g : 0.0f;
      pal(PARTYQ, hash(r, j, 617) + 0.37f * (float)r, true, t1);
      if (hc) copy3(t1, col);
      const int c0 = (int)flo(z * (float)n / L), c1 = (int)flo(z0 * (float)n / L);
      const int lo = c0 < c1 ? c0 : c1, hi = c0 < c1 ? c1 : c0, span = hi - lo + 1;
      const float v = 0.85f * gain * env * (0.4f + 0.6f * gl) * sqrtf(1.0f / (float)span);
      for (int cell = lo; cell <= hi; cell++) cfPut(F, cell, turns, t1, v, 0.45f * gl);
    }
    // A loose ribbon of foil comes back from the far end along an opposing diagonal.
    const float back = gust - 2.15f - (1.0f - side) * 1.58f;
    if (c.gn > 2 && back > 0.0f && back < 2.25f) {
      for (int j = 0; j < 18; j++) {
        const float a = (back - 0.34f * hash(r, j, 618)) / (1.3f + 0.5f * hash(r, j, 619));
        if (a <= 0.0f || a >= 1.0f) continue;
        const float z = (0.76f + 0.23f * hash(r, j, 620)) * (1.0f - a * (0.45f + 0.55f * a));
        const float gl = fmaxf(0.0f, cosf(TAU * (4.0f * a * rf + hash(r, j, 616))));
        if (hc) copy3(t1, col);
        else pal(PARTYQ, hash(r, j, 617) + 0.37f * (float)r, true, t1);
        cfPut(F, (int)flo(z * (float)n / L), turns, t1, sinf(PI_F * a) * (0.42f + 0.5f * gl * gl), 0.45f * gl);
      }
    }
  }
  float load = 0.0f;
  for (int k = 0; k < turns; k++) load += F.cfw[k];
  q[2] = fit(load * L / (float)n);
}
STICKS_PIXEL void confetti(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(ConfettiF, confettiPrep)
  (void)s;
  const int cell = (int)flo((float)i / q[0]);
  const float f = q[2];
  if ((float)cell >= q[1]) { out[0] = out[1] = out[2] = 0.0f; return; }
  out[0] = F->cfc[3 * cell] * f; out[1] = F->cfc[3 * cell + 1] * f; out[2] = F->cfc[3 * cell + 2] * f;
}

// ================================================================ The holiday set (fx2.js has their stories)
inline float soft(float a) { return smooth(a * 1.6f - 0.3f); }
// A ring round the pole at z (sticks), lt the turn in sticks: 1 within hw turns of z, fading to 0
// over the next half turn.
inline float ring(float s, float z, float lt, float hw) {
  const float d = (s > z ? s - z : z - s) / lt;
  return d < hw ? 1.0f : (d < hw + 0.5f ? 1.0f - (d - hw) * 2.0f : 0.0f);
}
// A soft one: 1 within hw turns, easing to 0 over the next fw turns.
inline float puff(float s, float z, float lt, float hw, float fw) {
  const float d = (s > z ? s - z : z - s) / lt;
  return d < hw ? 1.0f : (d < hw + fw ? smooth(1.0f - (d - hw) / fw) : 0.0f);
}
// out moves toward col at level v, by w (0..1)
inline void over(float out[3], const float col[3], float v, float w) {
  out[0] += (col[0] * v - out[0]) * w; out[1] += (col[1] * v - out[1]) * w; out[2] += (col[2] * v - out[2]) * w;
}

// ---------------------------------------------------------------- Thanksgiving
struct HarvestF { float q[40]; float g[GN + 1]; float h[GN + 1]; };
STICKS_PREP void harvestPrep(const Ctx& c, float* buf) {
  V2_PREP(HarvestF)
  float t1[3];
  const float lt = perTurn(n) / (float)n;
  q[0] = lt;
  const float ya = wrap(c.t * 0.15f), yb = wrap(c.t * 0.12f);
  const float xa = c.gx * 1.5f + (float)c.k * 2.3f + wrap(c.t * 0.09f, 64.0f);
  const float xb = c.gx * 2.0f + (float)c.k * 1.3f + 5.5f;
  float load = 0.0f;
  for (int j = 0; j <= GN; j++) {
    const float sj = (float)j / (float)GN;
    F.g[j] = soft(wnoise(xa, sj * 1.6f - ya, 64.0f));
    F.h[j] = (0.3f + 0.2f * soft(wnoise(xb, sj * 2.4f + yb, 64.0f))) * (0.85f + 0.3f * F.g[j]);   // gold a little brighter
    load += F.h[j] * F.h[j];
  }
  load /= (float)(GN + 1);
  for (int l = 0; l < 4; l++) {
    const int o = 8 + l * 8;
    const float T = 12.0f + 6.0f * hash(l, c.k, 701), per = T + 2.0f + 6.0f * hash(l, c.k, 702);
    const float u = c.t / per + hash(l, c.k, 703), cf = flo(u), a = (u - cf) * per;
    const int32_t cyc = (int32_t)cf;
    if (a > T) { q[o] = -1.0f; continue; }
    q[o] = 1.03f - 1.06f * (a / T) + 0.025f * sinf(TAU * (0.35f + 0.2f * hash(l, cyc, 704)) * a);   // swaying
    const float gl = cosf(TAU * ((0.7f + 0.7f * hash(l, cyc, 705)) * a + hash(l, cyc, 706)));
    q[o + 1] = 0.55f + 0.4f * gl * gl * gl * gl;                    // it glints as it turns
    pal(HARVEST, 0.15f + 0.85f * hash(l, cyc, 707), false, t1);
    q[o + 2] = t1[0]; q[o + 3] = t1[1]; q[o + 4] = t1[2];
    load += 1.8f * lt * q[o + 1] * q[o + 1];
  }
  q[1] = fit(load);
}
STICKS_PIXEL void harvest(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(HarvestF, harvestPrep)
  const float lt = q[0];
  pal(HARVEST, grid(F->g, s), false, out);
  const float v = grid(F->h, s);
  out[0] *= v; out[1] *= v; out[2] *= v;
  for (int l = 0; l < 4; l++) {
    const int o = 8 + l * 8;
    if (q[o] < -0.5f) continue;
    const float w = ring(s, q[o], lt, 0.65f);
    if (w > 0.0f) over(out, q + o + 2, q[o + 1], w);
  }
  const float f = q[1];
  out[0] *= f; out[1] *= f; out[2] *= f;
}

// ---------------------------------------------------------------- Candlelight
struct CandleF { float q[6]; };
static const float CN_FLAME[3] = {1.0f, 0.62f, 0.16f}, CN_TIP[3] = {1.0f, 0.36f, 0.03f};
static const float CN_BODY[3] = {0.920574605f, 0.386641353f, 0.0552344769f};
inline float candleFlicker(float t, int32_t k) {
  return 0.62f + 0.26f * wnoise(wrap(t * 0.9f, 64.0f), (float)k * 7.1f + 3.0f, 64.0f) +
         0.12f * wnoise(wrap(t * 2.3f, 64.0f), (float)k * 3.3f + 9.0f, 64.0f);
}
STICKS_PREP void candlePrep(const Ctx& c, float* buf) {
  V2_PREP(CandleF)
  const float lt = perTurn(n) / (float)n;
  const float f = candleFlicker(c.t, c.k), fl = candleFlicker(c.t - 0.07f, c.k);
  q[0] = lt;
  q[1] = 1.0f - 8.5f * lt;                                          // the flame's base
  q[2] = (5.5f + 2.5f * f) * lt;                                    // its height
  q[3] = 0.6f + 0.4f * f;                                           // its light
  q[4] = 0.25f + 0.07f * (fl - 0.62f) / 0.38f;                      // the body, following it late
  q[5] = wnoise(wrap(c.t * 7.0f, 64.0f), (float)c.k * 5.3f + 21.0f, 64.0f);   // the tip's quick flutter
}
STICKS_PIXEL void candle(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(CandleF, candlePrep)
  const float lt = q[0], top = q[1] - 1.4f * lt;
  out[0] = out[1] = out[2] = 0.0f;
  if (s < top) {                                                    // the body
    float v = q[4];
    const float d = (top - s) / lt;
    if (d < 6.0f) v += 0.1f * (1.0f - d / 6.0f) * q[3];             // the wax under the flame
    set(out, CN_BODY, v);
    return;
  }
  if (s < q[1]) return;                                             // the wick
  const float x = (s - q[1]) / (q[2] * (0.94f + 0.12f * q[5]));
  if (x > 1.0f) return;
  float v;
  if (x < 0.12f) v = 0.5f + 0.4f * x / 0.12f;                       // the flame's foot
  else if (x < 0.42f) v = 0.9f;                                     // its core
  else v = 0.9f - 0.62f * (x - 0.42f) / 0.58f;                      // the tip
  v *= q[3];
  if (v < 0.2f) return;
  const float tip = x < 0.42f ? 0.0f : (x - 0.42f) / 0.58f;
  float t0[3];
  lerp3(t0, CN_FLAME, CN_TIP, tip);
  set(out, t0, v);
  if (x > 0.08f && x < 0.45f) hot(out, 0.45f * v * (1.0f - tip));   // the white heart of the flame
}

// ---------------------------------------------------------------- Halloween
struct HalloweenF { float q[24]; float g[GN + 1]; float h[GN + 1]; float w[GN + 1]; };
static const float HW_EYES[2][3] = {{0.526635408f, 0.849411964f, 0.0339764804f}, {0.92198211f, 0.387232482f, 0.0f}};
static const float HW_WISP[3] = {0.0993807986f, 0.993807971f, 0.0496903993f};
STICKS_PREP void halloweenPrep(const Ctx& c, float* buf) {
  V2_PREP(HalloweenF)
  const float L = perTurn(n);
  q[1] = L;
  // the second pair: a turn and a half on, or two and a half, whichever lands nearer the far side
  const float m1 = flo(1.5f * L + 0.5f), m2 = flo(2.5f * L + 0.5f);
  const float f1 = frac(m1 / L) - 0.5f, f2 = frac(m2 / L) - 0.5f;
  q[3] = (f1 < 0.0f ? -f1 : f1) <= (f2 < 0.0f ? -f2 : f2) ? m1 : m2;
  const float ya = wrap(c.t * 0.06f), yb = wrap(c.t * 0.05f), yw = wrap(c.t * 0.22f);
  const float xa = c.gx * 1.5f + (float)c.k * 2.3f + wrap(c.t * 0.035f, 64.0f);
  const float xb = c.gx * 2.0f + (float)c.k * 1.3f + 5.5f, xw = c.gx * 3.0f + (float)c.k * 1.7f + 30.0f;
  float load = 0.0f;
  for (int j = 0; j <= GN; j++) {
    const float sj = (float)j / (float)GN;
    F.g[j] = smooth((wnoise(xa, sj * 1.8f - ya, 64.0f) - 0.5f) * 4.0f + 0.5f);   // purple or orange, briefly between
    F.h[j] = 0.26f + 0.16f * soft(wnoise(xb, sj * 2.6f + yb, 64.0f));
    F.w[j] = 0.7f * smooth((wnoise(xw, sj * 4.0f + yw, 64.0f) - 0.74f) * 10.0f);   // a green wisp
    load += F.h[j] * F.h[j];
  }
  load /= (float)(GN + 1);
  for (int e = 0; e < 2; e++) {                                     // two sets of eyes, each in its own time
    const int o = 8 + e * 8;
    const float per = 8.0f + 6.0f * hash(e, c.k, 711);
    const float u = c.t / per + hash(e, c.k, 712), cf = flo(u), a = (u - cf) * per;
    const int32_t cyc = (int32_t)cf;
    const float open = 2.2f + 2.0f * hash(e, cyc, 713), D = open + 0.9f;
    q[o] = -1.0f;
    if (a > D || hashU(e, cyc + 9 * c.k, 714) >= chance(0.45)) continue;
    const float b = a - 0.5f;                                       // the eyes open once the fog round them is dark
    float lv = b < 0.0f || b > open ? 0.0f : (b < 0.15f ? b / 0.15f : (b > open - 0.15f ? (open - b) / 0.15f : 1.0f));
    for (int k = 0; k < 2; k++) {                                   // one or two blinks
      if (k == 1 && hash(e, cyc, 717) < 0.5f) break;
      const float tb = open * (0.35f + 0.3f * (float)k) + 0.3f * hash(e, cyc, 715 + k);
      if (b > tb && b < tb + 0.13f) lv = 0.0f;
    }
    q[o] = flo((0.22f + 0.6f * hash(e, cyc, 718)) * (float)n);     // the first eye's LED
    q[o + 1] = lv * 0.9f;
    q[o + 2] = hash(e, cyc, 719) < 0.6f ? 0.0f : 1.0f;
    q[o + 3] = smooth(a / 0.5f) * smooth((D - a) / 0.4f);          // how dark the fog round them is
    load += 4.0f * q[o + 1] * q[o + 1] / (float)n;
  }
  q[2] = fit(load);
}
STICKS_PIXEL void halloween(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(HalloweenF, halloweenPrep)
  const float L = q[1];
  const int m = (int)q[3];
  float dark = 0.0f;
  for (int e = 0; e < 2; e++) {
    const int o = 8 + e * 8;
    if (q[o] < 0.0f) continue;
    const int j = i - (int)q[o];
    if ((float)j < -1.5f * L || (float)j > (float)(m + 1) + 1.5f * L) continue;
    if (q[o + 1] > 0.2f && (j == 0 || j == 1 || j == m || j == m + 1)) { set(out, HW_EYES[(int)q[o + 2]], q[o + 1] * q[2]); return; }
    if (q[o + 3] > dark) dark = q[o + 3];
  }
  const float v = grid(F->h, s) * q[2] * (1.0f - dark);
  if (v < 0.2f) { out[0] = out[1] = out[2] = 0.0f; return; }
  pal(SPOOKY, grid(F->g, s), false, out);
  const float wv = grid(F->w, s);
  if (wv > 0.0f) over(out, HW_WISP, 1.0f, wv);
  out[0] *= v; out[1] *= v; out[2] *= v;
}

// ---------------------------------------------------------------- Christmas
static const int XM_TURNS = 260;
struct ChristmasF { float q[6]; float g[GN + 1]; float xmt[XM_TURNS]; };
// red a little above the others and green a little below, so they look as strong as each other
static const float XM_RED[3] = {1.14742124f, 0.034422636f, 0.0688452721f};
static const float XM_GREEN[3] = {0.0279692262f, 0.839076757f, 0.186461508f};
static const float XM_GOLD[3] = {0.845516682f, 0.524220347f, 0.101462007f};
static const float XM_WARM[3] = {0.727392972f, 0.581914365f, 0.363696486f};
// the sparkles: slots a second, and the chance that an LED's slot sparkles (its light over the slot
// is 0.27 of its peak's)
static const float XM_SR = 1.35f, XM_SP = 0.08f;
STICKS_PREP void christmasPrep(const Ctx& c, float* buf) {
  V2_PREP(ChristmasF)
  const float L = perTurn(n), lt = L / (float)n;
  const int turns = (int)fminf(259.0f, ceilf((float)n / L));
  q[0] = lt; q[1] = L;
  q[2] = frac(c.gx * 0.5f - c.t * 0.16f);
  const float y0 = wrap(c.t * 0.06f);
  float load = 0.0f;
  for (int j = 0; j <= GN; j++) {
    F.g[j] = 0.33f * (0.86f + 0.14f * wnoise((float)c.k * 1.9f + 12.0f, ((float)j / (float)GN) * 3.0f + y0, 64.0f));
    load += F.g[j] * F.g[j];
  }
  load /= (float)(GN + 1);
  // the sparkles: the count of slots and the place in one, kept apart so the float stays exact
  const float y = c.t * XM_SR;
  q[3] = flo(y); q[4] = y - q[3];
  load += XM_SP * 0.27f;
  // the twinkles: each turn has its own slow times
  for (int k = 0; k < turns; k++) {
    const float y = c.t * 0.5f + hash(k, c.k, 41) * 8.0f, slf = flo(y);
    const int32_t sl = (int32_t)slf;
    F.xmt[k] = 0.0f;
    if (hashU(k, c.k + 57, sl) < chance(0.06)) {
      const float e = sinf(PI_F * (y - slf));
      F.xmt[k] = ((hashU(k, sl, 58) & 1u) ? 1.0f : -1.0f) * 0.85f * e * e;   // the sign picks warm white or gold
      if (F.xmt[k] > 0.2f || F.xmt[k] < -0.2f) load += F.xmt[k] * F.xmt[k] * lt;
    }
  }
  q[5] = fit(load);
}
STICKS_PIXEL void christmas(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(ChristmasF, christmasPrep)
  const float xx = q[4] + hash(i, c.k, 43), xi = flo(xx);
  const int32_t sl = (int32_t)q[3] + (int32_t)xi;
  if (hashU(i, sl, 44 + c.k) < chance(0.08)) {                     // a sparkle: a quick rise and fall
    float w = sinf(PI_F * (xx - xi));
    w *= w; w *= w;
    if (w > 0.2f) { set(out, (hashU(i, sl, 45) & 3u) ? XM_WARM : XM_GOLD, w * q[5]); return; }
  }
  const float lt = q[0];
  int cell = (int)flo((float)i / q[1]);
  if (cell > XM_TURNS - 1) cell = XM_TURNS - 1;
  const float tw = F->xmt[cell];
  if (tw > 0.2f || tw < -0.2f) {                                    // a twinkle
    set(out, tw > 0.0f ? XM_WARM : XM_GOLD, (tw > 0.0f ? tw : -tw) * q[5]);
    return;
  }
  const float x = s * 2.5f + q[2], f = x - flo(x);
  const float fb = (f < 0.5f ? (f < 0.25f ? f : 0.5f - f) : (f < 0.75f ? f - 0.5f : 1.0f - f)) / 2.5f / lt;   // turns to the nearer edge
  set(out, fb < 0.6f ? XM_GOLD : (f < 0.5f ? XM_RED : XM_GREEN), grid(F->g, s) * q[5]);
}

// ---------------------------------------------------------------- Snowfall
struct SnowF { float q[40]; float g[GN + 1]; };
static const float SW_NIGHT[3] = {0.0495219454f, 0.12875706f, 0.990438879f};
static const float SW_FLAKE[3] = {0.520448744f, 0.571224213f, 0.634693623f};
STICKS_PREP void snowPrep(const Ctx& c, float* buf) {
  V2_PREP(SnowF)
  const float lt = perTurn(n) / (float)n;
  q[0] = lt;
  const float y0 = wrap(c.t * 0.05f), xo = (float)c.k * 2.1f + c.gx * 1.5f + 8.0f;
  float load = 0.0f;
  for (int j = 0; j <= GN; j++) {
    F.g[j] = 0.25f * (0.88f + 0.12f * wnoise(xo, ((float)j / (float)GN) * 2.0f + y0, 64.0f));
    load += F.g[j] * F.g[j];
  }
  load /= (float)(GN + 1);
  // the air: a slow wander, and now and then a gust of a few seconds, the same along the line
  const float tg = c.t - c.gx * 0.8f;
  float lift = 0.04f * (wnoise(wrap(tg / 2.5f, 64.0f), 5.5f + (float)c.k * 0.37f, 64.0f) - 0.5f) * 2.0f;
  const float gu = tg / 9.0f, gsf = flo(gu), ga = (gu - gsf) * 9.0f;
  if (hashU((int32_t)gsf, 0, 731) < chance(0.45) && ga < 3.2f) { const float e = sinf(PI_F * ga / 3.2f); lift += 0.09f * e * e; }
  for (int f = 0; f < 8; f++) {
    const int o = 8 + f * 4;
    const float dz = hash(f, c.k, 738);                             // how near it is: 0 far, 1 near
    const float y = c.t * (0.04f + 0.06f * dz) / 1.15f + hash(f, c.k, 733), cf = flo(y);
    const int32_t cyc = (int32_t)cf;
    q[o] = 1.07f - (y - cf) * 1.15f + lift * (0.6f + 0.8f * dz) +
           0.012f * sinf(TAU * frac(c.t * (0.3f + 0.3f * hash(f, c.k, 735)) + hash(f, cyc, 736)));
    q[o + 1] = (0.42f + 0.43f * dz) * (0.9f + 0.1f * hash(f, cyc, 737));
    q[o + 2] = 0.25f + dz;                                          // its core, turns each way
    q[o + 3] = 0.6f + 1.6f * dz;                                    // its soft edge
    load += (2.0f * q[o + 2] + q[o + 3]) * lt * q[o + 1] * q[o + 1];
  }
  q[1] = fit(load);
}
STICKS_PIXEL void snow(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(SnowF, snowPrep)
  const float lt = q[0];
  set(out, SW_NIGHT, grid(F->g, s));
  for (int f = 0; f < 8; f++) {
    const int o = 8 + f * 4;
    const float w = puff(s, q[o], lt, q[o + 2], q[o + 3]);
    if (w > 0.0f) over(out, SW_FLAKE, q[o + 1], w);
  }
  const float k = q[1];
  out[0] *= k; out[1] *= k; out[2] *= k;
}

// ---------------------------------------------------------------- Valentine
struct ValentineF { float q[10]; float g[GN + 1]; float h[GN + 1]; };
static const float VL_PALE[3] = {0.80676651f, 0.338841915f, 0.4840599f};
static const float VL_SPARK[3] = {0.746913687f, 0.410802528f, 0.522839581f};
static const float VL_BEAT = 1.6f, VL_SR = 1.2f, VL_SP = 0.07f;    // the heartbeat; the sparkles, as Christmas's
STICKS_PREP void valentinePrep(const Ctx& c, float* buf) {
  V2_PREP(ValentineF)
  const float lt = perTurn(n) / (float)n;
  q[0] = lt;
  const float ya = wrap(c.t * 0.15f), yb = wrap(c.t * 0.12f);
  const float xa = c.gx * 1.5f + (float)c.k * 2.3f + wrap(c.t * 0.09f, 64.0f);
  const float xb = c.gx * 2.0f + (float)c.k * 1.3f + 5.5f, sw = frac(c.t * 0.2f - c.gx * 0.3f);
  float load = 0.0f;
  for (int j = 0; j <= GN; j++) {
    const float sj = (float)j / (float)GN;
    F.g[j] = soft(wnoise(xa, sj * 1.6f - ya, 64.0f));
    F.h[j] = (0.33f + 0.1f * soft(wnoise(xb, sj * 2.4f + yb, 64.0f))) * (0.88f + 0.12f * sinf(TAU * (sw - sj * 0.3f)));
    load += F.h[j] * F.h[j];
  }
  load /= (float)(GN + 1);
  const float p = (c.t / VL_BEAT - flo(c.t / VL_BEAT)) * VL_BEAT;   // seconds since the beat
  const float e1 = expf(-p / 0.16f), p2 = p - 0.36f, e2 = p2 > 0.0f ? 0.6f * expf(-p2 / 0.16f) : 0.0f;
  q[1] = 1.0f + 0.03f * (e1 + e2);                                  // the roses brighten a little with the beats
  q[2] = p * 0.6f; q[3] = p > 1.0f ? 0.0f : 0.5f * (1.0f - p);      // the first beat's ring
  q[4] = p2 * 0.6f; q[5] = p2 > 0.0f && p2 < 0.8f ? 0.38f * (1.0f - p2 / 0.8f) : 0.0f;   // the second's
  q[7] = 0.3f * (e1 + e2);                                          // the glow in the middle
  const float y = c.t * VL_SR;                                      // the sparkles' slots
  q[8] = flo(y); q[9] = y - q[8];
  load = load * q[1] * q[1] + (q[3] * q[3] + q[5] * q[5]) * 4.5f * lt + q[7] * q[7] * 5.5f * lt + VL_SP * 0.27f;
  q[6] = fit(load);
}
STICKS_PIXEL void valentine(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(ValentineF, valentinePrep)
  const float xx = q[9] + hash(i, c.k, 52), xi = flo(xx);
  const int32_t sl = (int32_t)q[8] + (int32_t)xi;
  if (hashU(i, sl, 53 + c.k) < chance(0.07)) {                     // a sparkle: a quick rise and fall
    float w = sinf(PI_F * (xx - xi));
    w *= w; w *= w;
    if (w > 0.2f) { set(out, VL_SPARK, w * q[6]); return; }
  }
  const float lt = q[0];
  pal(ROSES, grid(F->g, s), false, out);
  const float v = grid(F->h, s) * q[1];
  out[0] *= v; out[1] *= v; out[2] *= v;
  const float d = s > 0.5f ? s - 0.5f : 0.5f - s;
  for (int b = 0; b < 2; b++) {                                     // the rings running out from the middle
    const float lv = q[3 + 2 * b];
    if (lv < 0.2f) continue;
    const float w = ring(d, q[2 + 2 * b], lt, 0.7f);
    if (w > 0.0f) over(out, VL_PALE, lv, w);
  }
  const float dt = d / lt;
  if (dt < 4.0f && q[7] > 0.02f) add(out, VL_PALE, q[7] * (dt < 1.5f ? 1.0f : 1.0f - (dt - 1.5f) / 2.5f));
  const float f = q[6];
  out[0] *= f; out[1] *= f; out[2] *= f;
}

// ================================================================ The music set (fx2.js has their stories)
// c.ba[j]: seconds since each of the last four beats (99 when there is none), c.bl[j] its strength
// 0..1, c.bn the count.
inline float mquiet(float ba0) { return smooth((ba0 - 1.2f) / 0.8f); }   // 0 while beats arrive, 1 once the last is 2 s old
inline float mlevel(float l) { return 0.45f + 0.55f * clamp(l); }
inline float benv(float a, float rise, float fall) { return a <= 0.0f ? 0.0f : (a < rise ? smooth(a / rise) : expf(-(a - rise) / fall)); }
// The color of beat b: the chosen one (col), or the party colors in turn, one a beat.
inline void beatColor(const float* col, int32_t b, float out[3]) {
  if (col) { copy3(out, col); return; }
  pal(PARTYQ, (float)mod(b, 6) / 6.0f, true, out);
}
// The idle look: a slow swell of the chosen color, or of the party colors' slow cycle, at 0.27 to
// 0.35. idlePrep puts its color and phase in q[o..o+3] once a picture; idleAt moves out toward it by k.
inline void idlePrep(const Ctx& c, const float* col, float* q, int o) {
  if (col) copy3(q + o, col);
  else pal(PARTYQ, wrap(c.t * 0.02f, 1.0f) + c.gx * 0.15f, true, q + o);
  q[o + 3] = frac(c.t * 0.12f - c.gx * 0.25f);
}
inline void idleAt(float s, const float* q, int o, float k, float out[3]) {
  const float v = (0.31f + 0.04f * sinf(TAU * (q[o + 3] + s * 0.4f))) * k, r = 1.0f - k;
  out[0] = out[0] * r + q[o] * v; out[1] = out[1] * r + q[o + 1] * v; out[2] = out[2] * r + q[o + 2] * v;
}
// out times f, or off if that would leave it in the dim steps.
inline void finish(float out[3], float f) {
  const float r = out[0] * f, g = out[1] * f, b = out[2] * f, m = r > g ? (r > b ? r : b) : (g > b ? g : b);
  if (m < 0.2f) { out[0] = out[1] = out[2] = 0.0f; return; }
  out[0] = r; out[1] = g; out[2] = b;
}
// Sparks drawn LED by LED: a picture's prep clears a buffer and puts each spark on its LEDs (three
// numbers an LED, 0..1 in 16 bits; of two that land on one LED the brighter stays), and each LED
// reads its own. Sparks and Beat Ripple keep one each in their per-frame values, so a fade from one
// to the other keeps both.
static const int SPN = 1024;
inline float spbGet(const uint16_t* B, int k) { return (float)B[k] * (1.0f / 65535.0f); }
inline uint16_t spbQ(float x) { return x <= 0.0f ? (uint16_t)0 : (x >= 1.0f ? (uint16_t)65535 : (uint16_t)(x * 65535.0f + 0.5f)); }
inline void spbClear(uint16_t* B, int n) { const int m = 3 * (n < SPN ? n : SPN); for (int k = 0; k < m; k++) B[k] = 0; }
// Puts col at level v on LED i, unless that is in the dim steps; returns the light it adds.
inline float spbPut(uint16_t* B, int i, int n, const float col[3], float v) {
  if (i < 0 || i >= n || i >= SPN) return 0.0f;
  const float r = col[0] * v, g = col[1] * v, b = col[2] * v, m = r > g ? (r > b ? r : b) : (g > b ? g : b);
  if (m < 0.2f) return 0.0f;
  const int o = 3 * i;
  const float r0 = spbGet(B, o), g0 = spbGet(B, o + 1), b0 = spbGet(B, o + 2);
  const float m0 = r0 > g0 ? (r0 > b0 ? r0 : b0) : (g0 > b0 ? g0 : b0);
  if (m <= m0) return 0.0f;
  B[o] = spbQ(r); B[o + 1] = spbQ(g); B[o + 2] = spbQ(b);
  return r * r + g * g + b * b - r0 * r0 - g0 * g0 - b0 * b0;
}
// One spark, a single LED seen from its side of the stick: at height z turns, phi LEDs into its
// turn, moving vz turns a second. Its head is shared between the LEDs a turn below and above it,
// and a short trail lies behind it on the turns it has just left.
inline float spark(uint16_t* B, float z, float phi, float vz, float L, int n, const float col[3], float v) {
  const float k0 = flo(z), f = z - k0;
  float load = spbPut(B, (int)flo(k0 * L + phi + 0.5f), n, col, v * sqrtf(1.0f - f));
  load += spbPut(B, (int)flo((k0 + 1.0f) * L + phi + 0.5f), n, col, v * sqrtf(f));
  const float sp = vz < 0.0f ? -vz : vz, dir = vz < 0.0f ? 1.0f : -1.0f, tl = sp * 0.04f, base = dir > 0.0f ? k0 + 1.0f : k0;
  for (int m = 1; m <= 3 && (float)m <= tl + 0.5f; m++)
    load += spbPut(B, (int)flo((base + dir * (float)m) * L + phi + 0.5f), n, col, v * 0.6f * (1.0f - (float)m / (tl + 1.5f)));
  return load;
}
// A spark's color as it cools: white-hot, then its color, then deeper.
inline void cool(const float col[3], float T, float out[3]) {
  if (T > 0.7f) lerp3(out, col, HOT, (T - 0.7f) / 0.3f);
  else if (T > 0.35f) copy3(out, col);
  else shade(col, 0.5f * T / 0.35f, out);
}

// ---------------------------------------------------------------- Sparks
struct SparksF { float q[8]; uint16_t spb[3 * SPN]; };
STICKS_PREP void sparksPrep(const Ctx& c, float* buf) {
  V2_PREP(SparksF)
  float col[3], t1[3], t2[3];
  const bool hc = chosen(c, col);
  const int bn = c.bn;
  const float L = perTurn(n), top = (float)n / L;
  q[0] = mquiet(c.ba[0]);
  idlePrep(c, hc ? col : nullptr, q, 4);
  spbClear(F.spb, n);
  float load = 0.0f;
  for (int j = 0; j < 3; j++) {
    const float a = c.ba[j];
    if (!(a > 0.0f && a < 0.75f)) continue;
    const int32_t b = bn - j;
    const float st = clamp(c.bl[j]);
    const int count = (int)flo((c.reduced ? 12.0f + 12.0f * st : 28.0f + 36.0f * st) + 0.5f);
    for (int m = 0; m < count; m++) {
      const int32_t hm = m + 64 * c.k;
      const float life = 0.4f + 0.35f * hash(hm, b, 811);
      if (a >= life) continue;
      const float v0 = (c.reduced ? 6.0f : 12.0f) + 30.0f * hash(hm, b, 813) * (0.6f + 0.4f * st);   // turns a second, up
      const float z = (0.02f + 0.96f * hash(hm, b, 812)) * top + v0 * a - 80.0f * a * a;
      if (hc) copy3(t1, col);
      else pal(PARTYQ, hash(hm, b, 814), true, t1);
      const float T = 1.0f - a / life;
      cool(t1, T, t2);
      load += spark(F.spb, z, hash(hm, b, 815) * L, v0 - 160.0f * a, L, n, t2, 0.95f * sqrtf(T) * smooth(a / 0.02f));
    }
  }
  q[1] = fit(load / (float)n);
}
STICKS_PIXEL void sparks(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(SparksF, sparksPrep)
  if (i < SPN) { const int o = 3 * i; out[0] = spbGet(F->spb, o); out[1] = spbGet(F->spb, o + 1); out[2] = spbGet(F->spb, o + 2); }
  else out[0] = out[1] = out[2] = 0.0f;
  if (q[0] > 0.0f) idleAt(s, q, 4, q[0], out);
  finish(out, q[1]);
}

// ---------------------------------------------------------------- Hop
struct HopF { float q[21]; };
static const float TAG_GAP = 0.15f;
inline float tagSpot(int32_t p, int32_t k) {
  return 0.2f + 0.6f * frac(0.31f + (float)mod(p, 1000) * 0.382f + 0.15f * hash(p < 0 ? 0 : p, k, 23));
}
STICKS_PREP void hopPrep(const Ctx& c, float* buf) {
  V2_PREP(HopF)
  float col[3], t0[3], t1[3], t2[3];
  const bool hc = chosen(c, col);
  const int bn = c.bn;
  const float lt = perTurn(n) / (float)n;
  const float a = c.ba[0], qq = mquiet(a);
  const int32_t p = bn >= 0 ? bn / 2 : (bn - 1) / 2, odd = bn - 2 * p;
  const float T = c.reduced ? 0.35f : 0.2f;
  const float x = clamp(a / T), x1 = x - 1.0f;
  const float m = c.reduced ? smooth(x) : 1.0f + 2.2f * x1 * x1 * x1 + 1.2f * x1 * x1;   // a little past the mark, then back
  const float mc = clamp(m);
  const float hb0 = tagSpot(p - 1, c.k), hb1 = tagSpot(p, c.k), hb2 = tagSpot(p + 1, c.k);
  const float side = hb0 > hb1 ? 1.0f : -1.0f, sideBefore = tagSpot(p - 2, c.k) > hb0 ? 1.0f : -1.0f;
  const float aPrev = hb0 + sideBefore * TAG_GAP, aNow = hb1 + side * TAG_GAP;
  const float hit = T * 0.7f;                                       // when they touch
  float posA, posB, hwA = 0.07f, hwB = 0.07f, old;
  if (!odd) {
    posA = aPrev + (aNow - aPrev) * m; posB = hb1; old = aPrev;
    if (!c.reduced) {
      hwA += 0.07f * sinf(PI_F * x) * fabsf(aNow - aPrev);          // it stretches as it travels
      if (a > hit) posB -= side * 0.035f * sinf((a - hit) * 20.0f) * expf(-(a - hit) / 0.18f);   // the bumped one rocks
    }
  } else {
    posB = hb1 + (hb2 - hb1) * m; posA = aNow; old = hb1;
    if (!c.reduced) {
      hwB += 0.07f * sinf(PI_F * x) * fabsf(hb2 - hb1);
      posA += (hb2 > aNow ? 1.0f : -1.0f) * 0.02f * benv(a, 0.06f, 0.25f);   // the other leans after it
    }
  }
  q[0] = lt; q[1] = posA; q[2] = hwA; q[3] = posB; q[4] = hwB; q[5] = (float)odd;
  // each keeps its own color and takes the next as it moves; with no beats, the slow cycle
  if (hc) { copy3(t0, col); shade(col, 0.85f, t1); equal(t1); }
  else {
    beatColor(nullptr, odd ? p : p - 1, t0); beatColor(nullptr, p, t1); lerp3(t0, t0, t1, odd ? 1.0f : mc);
    beatColor(nullptr, p + 3, t1); beatColor(nullptr, odd ? p + 4 : p + 3, t2); lerp3(t1, t1, t2, odd ? mc : 1.0f);
    if (qq > 0.0f) {
      pal(PARTYQ, wrap(c.t * 0.02f, 1.0f) + c.gx * 0.15f, true, t2); lerp3(t0, t0, t2, qq);
      pal(PARTYQ, wrap(c.t * 0.02f, 1.0f) + c.gx * 0.15f + 0.5f, true, t2); lerp3(t1, t1, t2, qq);
    }
  }
  for (int ch = 0; ch < 3; ch++) { q[8 + ch] = t0[ch]; q[11 + ch] = t1[ch]; }
  const float flare = benv(a, 0.04f, 0.35f) * mlevel(c.bl[0]) * (c.reduced ? 0.1f : 0.2f);
  const float idle = 0.33f + 0.04f * sinf(TAU * frac(c.t * 0.12f + c.gx * 0.3f));
  const float fA = odd ? 0.0f : flare, fB = odd ? flare : 0.0f;
  q[14] = 0.45f + fA + (idle - 0.45f - fA) * qq; q[15] = 0.45f + fB + (idle - 0.45f - fB) * qq;
  q[16] = old; q[17] = 0.35f * mc * expf(-a / 0.25f) * (1.0f - qq);   // the trail
  q[18] = c.reduced ? 0.0f : (odd ? 0.0f : 0.9f * benv(a - hit, 0.02f, 0.1f) * (1.0f - qq));   // the spark where they touch
  q[19] = hb1 + side * TAG_GAP * 0.5f;
  q[20] = c.reduced ? 0.0f : (odd ? 0.45f * benv(a - T * 0.8f, 0.03f, 0.12f) * (1.0f - qq) : 0.0f);   // the leaper lands
  float load = 0.0f;
  for (int b = 0; b < 2; b++) {
    const float v = q[14 + b], hw = q[2 + 2 * b], r = v + 0.15f;
    copy3(t2, q + 8 + 3 * b);
    load += 2.0f * hw * v * v * light(t2);
    shade(t2, 0.8f, t2);
    load += 2.5f * lt * r * r * light(t2);
  }
  if (q[17] > 0.2f) load += 0.14f * q[17] * q[17];
  if (q[18] > 0.2f) load += 3.0f * lt * q[18] * q[18] * light(HOT);
  load += 2.0f * hwB * q[20] * 1.5f;
  q[6] = fit(load);
}
STICKS_PIXEL void hop(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(HopF, hopPrep)
  const float lt = q[0];
  out[0] = out[1] = out[2] = 0.0f;
  for (int b = 0; b < 2; b++) {
    const float pos = q[1 + 2 * b], hw = q[2 + 2 * b], d = s > pos ? s - pos : pos - s;
    if (d >= hw) continue;
    const float v = q[14 + b];
    const float* bc = q + 8 + 3 * b;
    if ((hw - d) / lt < 1.0f) { float t1[3]; shade(bc, 0.8f, t1); set(out, t1, v + 0.15f > 1.0f ? 1.0f : v + 0.15f); }   // its rim
    else set(out, bc, v);
    if (b == 1 && q[20] > 0.05f) hot(out, q[20]);
    break;
  }
  if (out[0] + out[1] + out[2] == 0.0f && q[17] >= 0.2f) {           // the trail
    const float d = s > q[16] ? s - q[16] : q[16] - s;
    if (d < 0.07f) set(out, q + (q[5] != 0.0f ? 11 : 8), q[17]);
  }
  if (q[18] >= 0.2f) { const float w = ring(s, q[19], lt, 1.0f); if (w > 0.0f) over(out, HOT, q[18], w); }
  finish(out, q[6]);
}

// ---------------------------------------------------------------- Beat Relay
struct BeatrelayF { float q[40]; float g[GN + 1]; };
STICKS_PREP void beatrelayPrep(const Ctx& c, float* buf) {
  V2_PREP(BeatrelayF)
  float col[3], t1[3];
  const bool hc = chosen(c, col);
  const float* cc = hc ? col : nullptr;
  const int bn = c.bn;
  const float lt = perTurn(n) / (float)n;
  const int gn = c.gn > 1 ? c.gn : 1, idx = place(c);
  q[0] = lt; q[1] = mquiet(c.ba[0]);
  idlePrep(c, cc, q, 4);
  const float y0 = wrap(c.t * 0.8f), xo = c.gx * 3.3f + 7.0f;
  for (int j = 0; j <= GN; j++) F.g[j] = 1.0f + 0.12f * (wnoise(xo, ((float)j / (float)GN) * 5.0f - y0, 64.0f) - 0.5f);   // the shimmer
  float load = 0.0f;
  for (int j = 0; j < 4; j++) {
    const int o = 8 + j * 8;
    const float a = c.ba[j];
    const int32_t b = bn - j;
    q[o] = -1.0f;
    if (!(a > 0.0f && a < 0.8f)) continue;
    if (gn > 1 && mod(b, gn) != idx) continue;
    const bool even = mod(b, 2) == 0;
    const float st = clamp(c.bl[j]);
    q[o] = a;
    q[o + 1] = gn > 1 ? (even ? 0.0f : 1.0f) : (even ? 2.0f : 3.0f);   // from the bottom, from the top; the lower half, the upper
    q[o + 2] = a / 0.2f;                                            // the front, 0..1 along the way it pours
    q[o + 3] = a > 0.45f ? (a - 0.45f) / 0.3f : 0.0f;               // the tail, as it drains
    q[o + 4] = (c.reduced ? 0.27f : 0.3f) + 0.08f * st;             // the light poured in
    beatColor(cc, b, t1); q[o + 5] = t1[0]; q[o + 6] = t1[1]; q[o + 7] = t1[2];
    const float span = gn > 1 ? 1.0f : 0.5f;
    const float fill = clamp((q[o + 2] < 1.0f ? q[o + 2] : 1.0f) - q[o + 3]) * span;
    load += fill * q[o + 4] * q[o + 4] * 1.02f;
    if (q[o + 2] < 1.1f) load += 2.6f * lt * (gn > 1 ? 1.0f : 2.0f) * 0.81f * 1.5f;   // the foam
  }
  q[2] = fit(load);
}
STICKS_PIXEL void beatrelay(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(BeatrelayF, beatrelayPrep)
  const float lt = q[0];
  out[0] = out[1] = out[2] = 0.0f;
  for (int j = 0; j < 4; j++) {
    const int o = 8 + j * 8;
    if (q[o] < 0.0f) continue;
    const int mode = (int)q[o + 1];
    float from, ltf = lt;
    if (mode == 0) from = s;
    else if (mode == 1) from = 1.0f - s;
    else {                                                          // a half of a stick on its own, from the middle out
      if ((mode == 3) != (s >= 0.5f)) continue;
      from = (s > 0.5f ? s - 0.5f : 0.5f - s) * 2.0f; ltf = lt * 2.0f;
    }
    const float fr = q[o + 2], tl = q[o + 3];
    if (from < tl || from > fr + 1.1f * ltf) continue;
    const float* bc = q + o + 5;
    if (from <= fr) set(out, bc, q[o + 4] * grid(F->g, s));
    if (fr < 1.1f) {                                                // the foam on the front
      const float w = ring(from, fr, ltf, 0.5f);
      if (w > 0.0f) { float t1[3]; shade(bc, 0.85f, t1); over(out, t1, 0.9f, w); }
    }
    break;
  }
  if (q[1] > 0.0f) idleAt(s, q, 4, q[1], out);
  finish(out, q[2]);
}

// ---------------------------------------------------------------- Beat Ripple
struct BeatrippleF { float q[48]; uint16_t spr[3 * SPN]; };
STICKS_PREP void beatripplePrep(const Ctx& c, float* buf) {
  V2_PREP(BeatrippleF)
  float col[3], t1[3], t2[3];
  const bool hc = chosen(c, col);
  const float* cc = hc ? col : nullptr;
  const int bn = c.bn;
  const float L = perTurn(n), lt = L / (float)n, top = (float)n / L;
  q[0] = lt; q[1] = mquiet(c.ba[0]); q[2] = top;
  idlePrep(c, cc, q, 4);
  spbClear(F.spr, n);
  const float lag = c.gn > 1 ? c.gx * 0.18f : 0.0f, travel = c.reduced ? 1.3f : 0.9f, amp = c.reduced ? 0.55f : 0.9f;
  float load = 0.0f;
  for (int j = 0; j < 4; j++) {
    const int o = 8 + j * 10;
    const float a = c.ba[j] - lag;
    const int32_t b = bn - j;
    q[o] = -1.0f;
    if (!(a > 0.0f && a < travel * 1.15f + 0.7f)) continue;
    const float st = clamp(c.bl[j]), Lv = mlevel(c.bl[j]), pos = a / travel;
    q[o] = a; q[o + 1] = pos;
    q[o + 2] = pos < 1.15f ? amp * Lv * smooth(a / 0.04f) * (1.0f - 0.5f * pos) : 0.0f;   // the ring
    q[o + 3] = c.reduced ? 0.0f : 0.6f * clamp(1.0f - pos / 0.35f);                       // how hot it leaves
    q[o + 4] = (c.reduced ? 0.3f : 0.6f) * Lv * benv(a, 0.03f, 0.12f);                    // the foot's flare
    beatColor(cc, b, t1); q[o + 5] = t1[0]; q[o + 6] = t1[1]; q[o + 7] = t1[2];
    q[o + 8] = 0.0f;
    if (pos > 1.0f) {
      const float ab = (pos - 1.0f) * travel;                       // seconds since it reached the top
      if (st > 0.7f && !c.reduced) {                                // a strong beat bursts into sparks
        for (int m = 0; m < 12; m++) {
          const int32_t hm = m + 64 * c.k;
          const float life = 0.35f + 0.3f * hash(hm, b, 821);
          if (ab >= life) continue;
          const float v0 = 4.0f + 14.0f * hash(hm, b, 822);
          const float z = top - 1.5f - 4.0f * hash(hm, b, 823) + v0 * ab - 80.0f * ab * ab;
          cool(t1, 1.0f - ab / life, t2);
          load += spark(F.spr, z, hash(hm, b, 824) * L, v0 - 160.0f * ab, L, n, t2, 0.95f * sqrtf(1.0f - ab / life)) / (float)n;
        }
      } else q[o + 8] = amp * 0.7f * Lv * clamp(1.0f - ab / 0.3f); // a softer one: the top glows
    }
    q[o + 9] = 0.03f * top;                                         // half the ring's width, in turns
    const float rv = q[o + 2];
    if (rv > 0.2f) load += (2.0f * q[o + 9] + 3.0f + 0.55f * 0.55f * (q[o + 9] + 2.0f) + 0.3f * 0.3f * (q[o + 9] + 2.0f)) * lt * rv * rv * (1.0f + 0.5f * q[o + 3]);
    if (q[o + 4] > 0.2f) load += 8.0f * lt * q[o + 4] * q[o + 4];
    if (q[o + 8] > 0.2f) load += 6.0f * lt * q[o + 8] * q[o + 8];
  }
  q[3] = fit(load);
}
STICKS_PIXEL void beatripple(float s, int i, int n, const Ctx& c, float out[3]) {
  V2_FRAME(BeatrippleF, beatripplePrep)
  const float lt = q[0];
  if (i < SPN) { const int o = 3 * i; out[0] = spbGet(F->spr, o); out[1] = spbGet(F->spr, o + 1); out[2] = spbGet(F->spr, o + 2); }   // the sparks of a burst
  else out[0] = out[1] = out[2] = 0.0f;
  for (int j = 0; j < 4; j++) {
    const int o = 8 + j * 10;
    if (q[o] < 0.0f) continue;
    const float* bc = q + o + 5;
    const float rv = q[o + 2], pos = q[o + 1], hw = q[o + 9];
    if (rv >= 0.2f) {
      float w = puff(s, pos, lt, hw, 1.5f), lv = rv;
      if (w <= 0.0f) { w = puff(s, pos - 0.075f, lt, hw * 0.5f, 1.0f); lv = rv * 0.55f; }   // the ripples behind it
      if (w <= 0.0f) { w = puff(s, pos - 0.13f, lt, hw * 0.3f, 1.0f); lv = rv * 0.3f; }
      if (w > 0.0f && lv >= 0.2f) { over(out, bc, lv, w); if (lv == rv && q[o + 3] > 0.0f) hot(out, q[o + 3] * w); }
    }
    if (q[o + 4] >= 0.2f) { const float w = puff(s, 0.0f, lt, 3.0f, 2.0f); if (w > 0.0f) over(out, bc, q[o + 4], w); }
    if (q[o + 8] >= 0.2f) { const float w = puff(s, 1.0f, lt, 3.0f, 2.0f); if (w > 0.0f) over(out, bc, q[o + 8], w); }
  }
  if (q[1] > 0.0f) idleAt(s, q, 4, q[1], out);
  finish(out, q[3]);
}

// Each effect's pixel function for a short stick, in internal RAM, as effects.h's xxxShort.
#define STICKS_SHORT(name) \
  STICKS_SHORT_FN void name##Short(float s, int i, int n, const Ctx& c, float out[3]) { name(s, i, n, c, out); }
STICKS_SHORT(rainbow)
STICKS_SHORT(comet)
STICKS_SHORT(sparkle)
STICKS_SHORT(breathe)
STICKS_SHORT(wipe)
STICKS_SHORT(pulse)
STICKS_SHORT(chase)
STICKS_SHORT(wave)
STICKS_SHORT(scanner)
STICKS_SHORT(plasma)
STICKS_SHORT(confetti)
STICKS_SHORT(relay)
STICKS_SHORT(snake)
STICKS_SHORT(pingpong)
STICKS_SHORT(rain)
STICKS_SHORT(aurora)
STICKS_SHORT(stack)
STICKS_SHORT(stripes)
STICKS_SHORT(celebrate)
STICKS_SHORT(livingday)
STICKS_SHORT(fire)
STICKS_SHORT(harvest)
STICKS_SHORT(candle)
STICKS_SHORT(halloween)
STICKS_SHORT(christmas)
STICKS_SHORT(snow)
STICKS_SHORT(valentine)
STICKS_SHORT(sparks)
STICKS_SHORT(hop)
STICKS_SHORT(beatrelay)
STICKS_SHORT(beatripple)
#undef STICKS_SHORT

}  // namespace v2
}  // namespace fx

#endif  // STICKS_FX2_H
