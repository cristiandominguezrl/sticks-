// The V2 effects and their toolkit. firmware/src/fx2.h has the same functions; keep the two in step
// (firmware/test/effects checks the effects built on them).
//
// V2 effect constraints
// - Light: a picture never asks for more than the stick's supply, so the current limit never dims
//   it; a PVC stick's 2.6 A is about 0.158 of full white per LED on average, and an effect aims
//   for 0.13 or less.
// - Every lit LED is lit well up its scale (a level of 0.2 or more in its main color), or off:
//   no faint tails, backgrounds or long fades, which an 8-bit LED shows as flicker and wrong color.
// - Drawn along the stick and across the line. The strip is wound round the pole, about 5 LEDs a
//   turn, so a point is drawn as a ring of one turn, seen from every side; the angle round the pole
//   (u) is used for little, at most one cycle a turn and a small difference front to back.
// - Cheap: what is the same for every LED is worked out once a picture (prep), fields along the
//   stick on a grid of GN + 1 points, and each LED reads the grid; time goes into prep only, as
//   phases and offsets kept small, so the firmware's float maths stays exact after days.

export const TAU = Math.PI * 2;
export const clamp = (v, a = 0, b = 1) => (v < a ? a : v > b ? b : v);
export const frac = (v) => v - Math.floor(v);
export const smooth = (x) => { const v = x < 0 ? 0 : x > 1 ? 1 : x; return v * v * (3 - 2 * v); };
// x reduced into [0, p): time offsets are kept small this way before the LEDs use them.
export const wrap = (x, p = 256) => x - Math.floor(x / p) * p;

// The same hash as effects.js: integers in, 0..1 out.
export function hash(a, b = 0, c = 0) {
  return hashU(a, b, c) / 4294967296;
}
// The hash as an unsigned 32-bit integer. A yes-or-no decision compares it with chance(p), an
// integer, so the firmware decides exactly as the app does.
export function hashU(a, b = 0, c = 0) {
  let h = Math.imul(a | 0, 374761393) ^ Math.imul((b | 0) + 0x9e37, 668265263) ^ Math.imul((c | 0) + 0x85eb, 2246822519);
  h = Math.imul(h ^ (h >>> 13), 1274126177);
  h ^= h >>> 16;
  return h >>> 0;
}
export const chance = (p) => Math.floor(p * 4294967296);

// LEDs per turn of the spiral: the context's (the app's drawing, a stick's own setting), else a
// guess from the LED count: a 4 ft, a 5 ft or a 6 ft stick.
export function perTurn(c, n) {
  const l = c.lpt;
  return l > 0 ? l : n < 500 ? 4.35 : n < 800 ? 5.21 : 6.12;
}

// Value noise, as effects.js's noise2, with the x lattice wrapped every p cells (p >= 1), so
// noise(u * p, y, p) runs round the pole without a seam, and y wrapped every 256 cells, so a time
// offset can be reduced with wrap() without a jump.
export function wnoise(x, y, p) {
  const x0 = Math.floor(x), y0 = Math.floor(y);
  const xf = x - x0, yf = y - y0;
  const xi = x0 - Math.floor(x0 / p) * p;
  let xj = xi + 1; if (xj >= p) xj = 0;
  const yi = y0 & 255, yj = (y0 + 1) & 255;
  const u = xf * xf * (3 - 2 * xf), v = yf * yf * (3 - 2 * yf);
  const a = hash(xi, yi, 7), b = hash(xj, yi, 7), c = hash(xi, yj, 7), d = hash(xj, yj, 7);
  return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
}

// A field along the stick: GN + 1 values at s = j / GN, filled in prep; grid() reads it at s.
export const GN = 128;
export function grid(g, s) {
  const y = s * GN;
  let j = Math.floor(y);
  if (j > GN - 1) j = GN - 1; else if (j < 0) j = 0;
  return g[j] + (g[j + 1] - g[j]) * (y - j);
}

// Look up a palette table T (r g b triples) at x: cyclic wraps x round the table, else 0..1 runs
// from the first entry to the last. Linear between entries.
export function pal(T, x, cyclic, out) {
  const K = T.length / 3;
  let y, j, j1;
  if (cyclic) {
    y = (x - Math.floor(x)) * K;
    j = Math.floor(y); if (j >= K) j = K - 1;
    j1 = j + 1 === K ? 0 : j + 1;
  } else {
    y = (x < 0 ? 0 : x > 1 ? 1 : x) * (K - 1);
    j = Math.floor(y); if (j > K - 2) j = K - 2;
    j1 = j + 1;
  }
  const f = y - j, a = j * 3, b = j1 * 3;
  out[0] = T[a] + (T[b] - T[a]) * f;
  out[1] = T[a + 1] + (T[b + 1] - T[a + 1]) * f;
  out[2] = T[a + 2] + (T[b + 2] - T[a + 2]) * f;
  return out;
}

// The warm white that hot light turns to.
export const HOT = [1, 0.9, 0.72];
// Blend out toward warm white by h (0..1): the core of a bright thing.
export function hot(out, h) {
  out[0] += (HOT[0] - out[0]) * h; out[1] += (HOT[1] - out[1]) * h; out[2] += (HOT[2] - out[2]) * h;
}
export function add(out, col, v) { out[0] += col[0] * v; out[1] += col[1] * v; out[2] += col[2] * v; }
export function set(out, col, v) { out[0] = col[0] * v; out[1] = col[1] * v; out[2] = col[2] * v; }
export function lerp3(out, a, b, f) {
  out[0] = a[0] + (b[0] - a[0]) * f; out[1] = a[1] + (b[1] - a[1]) * f; out[2] = a[2] + (b[2] - a[2]) * f;
  return out;
}
// Scale a color to the light of full red (the sum of its squared outputs 1), so colors that take
// two or three channels cost no more than one.
export function equal(col) {
  const p = col[0] * col[0] + col[1] * col[1] + col[2] * col[2];
  if (p > 0) { const k = 1 / Math.sqrt(p); col[0] *= k; col[1] *= k; col[2] *= k; }
  return col;
}

// The light of a color in units of full red: what the current limit counts.
export const light = (col) => col[0] * col[0] + col[1] * col[1] + col[2] * col[2];

// Light per LED: what a V2 picture aims for on average, and the most a field effect lets one
// picture have (a PVC stick's supply carries 0.158). fit() is the level that brings a picture's
// light down to FIT; field effects work their light out from their fields in prep.
export const BUDGET = 0.125, FIT = 0.13;
export const fit = (load) => (load > FIT ? Math.sqrt(FIT / load) : 1);

// How bright V2 effects run on a stick. They are drawn for a PVC stick's supply per LED; a stick
// with less per LED (the 6 ft: 1008 LEDs on 3 A) runs every V2 picture a little lower, the same
// for all of them, so its supply carries them too. The firmware applies it with the brightness,
// before gamma; sticks of up to 5 ft run at 1.
export function stickLevel(n) {
  const supply = n > 600 ? 3000 : 2600;
  return Math.min(1, Math.sqrt((supply - n - 120) / 20 / n / 0.158));
}

// A chosen color's palette: x 0 = a deeper, more saturated shade, 0.5 = the color, 1 = a pale tint.
export function shade(col, x, out) {
  if (x < 0.5) {
    const f = x * 2;
    for (let ch = 0; ch < 3; ch++) { const d = col[ch] * col[ch] * 0.62; out[ch] = d + (col[ch] - d) * f; }
  } else {
    const f = (x - 0.5) * 2;
    for (let ch = 0; ch < 3; ch++) { const p = col[ch] + (1 - col[ch]) * 0.55; out[ch] = col[ch] + (p - col[ch]) * f; }
  }
  return out;
}

// PALETTES (generated by the effects-v2 palette tool from OKLab blends; do not edit by hand)
// @@PALETTES@@
// SPECTRUM: 64 entries, cyclic
export const SPECTRUM = new Float32Array([
  0.9994, 0.03, 0.02,  0.9879, 0.155, 0,  0.9755, 0.2201, 0,  0.9623, 0.2721, 0,
  0.9483, 0.3174, 0,  0.9337, 0.3579, 0,  0.9197, 0.3926, 0,  0.9046, 0.4262, 0,
  0.8887, 0.4585, 0,  0.872, 0.4895, 0,  0.8551, 0.5185, 0,  0.8387, 0.5446, 0,
  0.8216, 0.57, 0,  0.8042, 0.5943, 0,  0.7867, 0.6174, 0,  0.7643, 0.6449, 0,
  0.7168, 0.6973, 0,  0.6557, 0.755, 0,  0.5806, 0.8142, 0,  0.4887, 0.8725, 0,
  0.3977, 0.9149, 0.0687,  0.355, 0.9291, 0.1038,  0.3047, 0.9432, 0.1324,  0.2426, 0.9572, 0.158,
  0.1553, 0.971, 0.1818,  0.0223, 0.9704, 0.2404,  0, 0.9444, 0.3289,  0, 0.9173, 0.3982,
  0, 0.8895, 0.4569,  0, 0.8611, 0.5085,  0, 0.8277, 0.5611,  0, 0.7818, 0.6235,
  0, 0.7265, 0.6872,  0, 0.6682, 0.744,  0, 0.6181, 0.7861,  0, 0.5818, 0.8133,
  0, 0.5445, 0.8388,  0, 0.503, 0.8643,  0, 0.4574, 0.8893,  0, 0.4076, 0.9132,
  0.0384, 0.3633, 0.9309,  0.0694, 0.3212, 0.9445,  0.0954, 0.2738, 0.9571,  0.119, 0.2184, 0.9686,
  0.1409, 0.1471, 0.979,  0.2089, 0.1242, 0.97,  0.2841, 0.1324, 0.9496,  0.3509, 0.1399, 0.9259,
  0.411, 0.1471, 0.8997,  0.4646, 0.1541, 0.872,  0.5148, 0.142, 0.8455,  0.5647, 0.1232, 0.816,
  0.613, 0.1027, 0.7834,  0.6586, 0.0787, 0.7484,  0.7005, 0.0462, 0.7122,  0.7401, 0.0372, 0.6714,
  0.7807, 0.0339, 0.624,  0.8206, 0.0348, 0.5705,  0.8576, 0.0467, 0.5121,  0.8899, 0.0693, 0.4508,
  0.9169, 0.0403, 0.3971,  0.9419, 0, 0.336,  0.9641, 0, 0.2655,  0.9836, 0, 0.1806,
]);
// AUTO_PALETTE: 48 entries, cyclic
export const AUTO_PALETTE = new Float32Array([
  1, 0.08, 0.5,  1, 0.1186, 0.4911,  1, 0.1927, 0.4593,  1, 0.2834, 0.3865,
  1, 0.399, 0.2444,  1, 0.5413, 0,  1, 0.6708, 0,  1, 0.7522, 0,
  1, 0.78, 0.02,  0.9814, 0.7799, 0.0403,  0.9221, 0.7838, 0.087,  0.7866, 0.806, 0.1914,
  0.4084, 0.8629, 0.4796,  0, 0.8467, 0.862,  0, 0.7919, 0.979,  0, 0.7604, 0.9985,
  0.0002, 0.75, 1,  0, 0.7679, 0.9956,  0, 0.8181, 0.9547,  0, 0.8836, 0.8239,
  0, 0.9323, 0.6282,  0, 0.9607, 0.4464,  0.3224, 0.9806, 0.2932,  0.4195, 0.9946, 0.156,
  0.45, 1, 0.06,  0.487, 0.9795, 0,  0.5835, 0.922, 0,  0.7227, 0.8285, 0,
  0.8798, 0.6982, 0,  0.9931, 0.555, 0,  1, 0.45, 0,  1, 0.3963, 0,
  1, 0.38, 0,  1, 0.3586, 0.0945,  1, 0.2983, 0.2237,  0.9822, 0.2224, 0.4271,
  0.8719, 0.201, 0.6848,  0.7306, 0.2083, 0.8682,  0.628, 0.201, 0.9545,  0.5696, 0.1871, 0.9901,
  0.55, 0.18, 1,  0.5703, 0.177, 0.9901,  0.626, 0.1673, 0.9575,  0.7087, 0.1494, 0.8935,
  0.8035, 0.1224, 0.7964,  0.8897, 0.0921, 0.6844,  0.9521, 0.0741, 0.5868,  0.9881, 0.0757, 0.5228,
]);
// FIRE: 32 entries
export const FIRE = new Float32Array([
  0, 0, 0,  0.0343, 0, 0,  0.0971, 0, 0,  0.1784, 0, 0,
  0.2747, 0, 0,  0.3634, 0.007, 0,  0.4435, 0.0132, 0,  0.5288, 0.019, 0,
  0.619, 0.0248, 0,  0.7077, 0.0411, 0,  0.7624, 0.0897, 0,  0.8183, 0.126, 0,
  0.8752, 0.1591, 0,  0.9332, 0.191, 0,  0.9606, 0.2397, 0,  0.9739, 0.2909, 0,
  0.9854, 0.3395, 0,  0.9947, 0.3867, 0,  1, 0.4335, 0,  1, 0.4817, 0,
  1, 0.5311, 0,  1, 0.5816, 0,  1, 0.6327, 0.0176,  1, 0.6777, 0.1085,
  1, 0.7225, 0.1646,  1, 0.7679, 0.2169,  1, 0.8138, 0.2693,  1, 0.8511, 0.3491,
  1, 0.8766, 0.4514,  1, 0.9015, 0.5447,  1, 0.926, 0.6335,  1, 0.95, 0.72,
]);
// NEBULA: 48 entries, cyclic
export const NEBULA = new Float32Array([
  0.42, 0.1, 1,  0.4846, 0.0981, 0.9947,  0.5521, 0.0943, 0.9801,  0.6216, 0.0884, 0.956,
  0.6918, 0.0805, 0.9233,  0.761, 0.0706, 0.8837,  0.8279, 0.0598, 0.8398,  0.8911, 0.0511, 0.7944,
  0.95, 0.05, 0.75,  0.9657, 0.0917, 0.6986,  0.9809, 0.1207, 0.6428,  0.9948, 0.1464, 0.5828,
  1, 0.1721, 0.5189,  1, 0.1998, 0.4521,  1, 0.2305, 0.3839,  1, 0.2642, 0.316,
  1, 0.3, 0.25,  1, 0.3439, 0.2347,  1, 0.3884, 0.2166,  1, 0.4341, 0.1963,
  1, 0.4813, 0.1762,  1, 0.5299, 0.1605,  1, 0.5798, 0.1559,  1, 0.6301, 0.1689,
  1, 0.68, 0.2,  1, 0.6046, 0.1643,  1, 0.5247, 0.1969,  1, 0.4467, 0.2645,
  1, 0.3747, 0.3339,  1, 0.3084, 0.393,  1, 0.244, 0.4395,  1, 0.1751, 0.4745,
  1, 0.08, 0.5,  0.9739, 0.0548, 0.5603,  0.9427, 0.0376, 0.623,  0.907, 0.0343, 0.6863,
  0.8678, 0.0417, 0.7482,  0.8262, 0.051, 0.8068,  0.7837, 0.0579, 0.8605,  0.7413, 0.0611, 0.9083,
  0.7, 0.06, 0.95,  0.6658, 0.0656, 0.9615,  0.6311, 0.0709, 0.9719,  0.5961, 0.0761, 0.9811,
  0.5609, 0.0812, 0.9887,  0.5256, 0.0861, 0.9945,  0.4903, 0.0909, 0.9984,  0.455, 0.0955, 1,
]);
// LAGOON: 48 entries, cyclic
export const LAGOON = new Float32Array([
  0.0001, 0.38, 1,  0, 0.4322, 1,  0, 0.4836, 1,  0, 0.5347, 1,
  0, 0.5855, 1,  0, 0.636, 1,  0, 0.6858, 0.9914,  0, 0.7341, 0.9729,
  0.0002, 0.78, 0.95,  0, 0.8104, 0.9217,  0, 0.8395, 0.8791,  0, 0.8656, 0.826,
  0, 0.888, 0.7678,  0, 0.9068, 0.709,  0, 0.9229, 0.6526,  0, 0.9371, 0.5995,
  0.08, 0.95, 0.55,  0.1815, 0.9565, 0.5623,  0.246, 0.9629, 0.5746,  0.2987, 0.9692, 0.587,
  0.3451, 0.9755, 0.5995,  0.3873, 0.9818, 0.612,  0.4268, 0.9879, 0.6246,  0.4642, 0.994, 0.6373,
  0.5, 1, 0.65,  0.4523, 0.983, 0.6622,  0.4035, 0.9656, 0.6751,  0.3536, 0.9477, 0.6885,
  0.3024, 0.9293, 0.7019,  0.2493, 0.9103, 0.7152,  0.1929, 0.8908, 0.7278,  0.1288, 0.8706, 0.7396,
  0.0002, 0.85, 0.75,  0, 0.8203, 0.7982,  0, 0.7841, 0.8541,  0, 0.7413, 0.9086,
  0, 0.6935, 0.9531,  0, 0.6435, 0.9831,  0, 0.5939, 0.999,  0, 0.5459, 1,
  0.1, 0.5, 1,  0.0888, 0.4855, 1,  0.0777, 0.4709, 1,  0.0668, 0.4561, 1,
  0.0559, 0.4412, 1,  0.045, 0.4262, 1,  0.0338, 0.411, 1,  0.0217, 0.3956, 1,
]);
// EMBER: 48 entries, cyclic
export const EMBER = new Float32Array([
  0.9, 0, 0.12,  0.9141, 0.0968, 0.1126,  0.9277, 0.1401, 0.1043,  0.941, 0.1755, 0.0949,
  0.9538, 0.2073, 0.0843,  0.9661, 0.237, 0.0722,  0.978, 0.2654, 0.058,  0.9893, 0.293, 0.0401,
  1, 0.32, 0,  1, 0.3612, 0,  1, 0.4026, 0,  1, 0.4443, 0,
  1, 0.4867, 0,  1, 0.5296, 0,  1, 0.573, 0,  1, 0.6166, 0,
  1, 0.66, 0.05,  1, 0.6289, 0,  1, 0.5979, 0,  1, 0.567, 0,
  1, 0.5366, 0,  1, 0.5066, 0,  1, 0.4771, 0,  1, 0.4482, 0.0526,
  1, 0.42, 0.08,  1, 0.3832, 0.1361,  1, 0.3465, 0.1842,  1, 0.3102, 0.2282,
  1, 0.2743, 0.2688,  1, 0.2386, 0.3062,  1, 0.2023, 0.3405,  1, 0.1639, 0.3717,
  1, 0.12, 0.4,  1, 0.111, 0.3769,  1, 0.102, 0.3535,  1, 0.093, 0.3296,
  1, 0.0841, 0.3053,  1, 0.0753, 0.2804,  1, 0.0667, 0.2548,  1, 0.0582, 0.2281,
  1, 0.05, 0.2,  0.9874, 0.046, 0.1905,  0.9748, 0.0419, 0.181,  0.9622, 0.0376, 0.1713,
  0.9497, 0.0331, 0.1615,  0.9372, 0.0281, 0.1515,  0.9248, 0.0226, 0.1413,  0.9124, 0.0157, 0.1308,
]);
// AURORA: 32 entries
export const AURORA = new Float32Array([
  0.12, 1, 0.3,  0.1089, 0.992, 0.3221,  0.0975, 0.984, 0.3429,  0.0855, 0.976, 0.3626,
  0.0728, 0.9679, 0.3814,  0.0591, 0.9598, 0.3994,  0.0435, 0.9516, 0.4166,  0, 0.9313, 0.4468,
  0, 0.9077, 0.4784,  0, 0.8839, 0.5083,  0, 0.8598, 0.5369,  0, 0.8353, 0.5641,
  0, 0.8102, 0.5901,  0, 0.7809, 0.628,  0, 0.7447, 0.6876,  0, 0.6999, 0.7553,
  0, 0.646, 0.8139,  0, 0.588, 0.8481,  0, 0.5316, 0.8555,  0.103, 0.4859, 0.8616,
  0.1536, 0.4491, 0.8867,  0.1957, 0.4109, 0.9068,  0.2307, 0.3713, 0.9225,  0.2597, 0.3303, 0.9346,
  0.2837, 0.287, 0.944,  0.3076, 0.2469, 0.9513,  0.3441, 0.2308, 0.9561,  0.3786, 0.2142, 0.9587,
  0.4112, 0.197, 0.9591,  0.4422, 0.1791, 0.9577,  0.4718, 0.1602, 0.9546,  0.5, 0.14, 0.95,
]);
// HARVEST: 32 entries
export const HARVEST = new Float32Array([
  0.999, 0.0444, 0,  0.996, 0.0892, 0,  0.993, 0.1181, 0,  0.99, 0.1411, 0,
  0.987, 0.1608, 0,  0.984, 0.1783, 0,  0.981, 0.1942, 0,  0.9779, 0.2089, 0,
  0.9749, 0.2226, 0,  0.9719, 0.2355, 0,  0.9688, 0.2477, 0,  0.9637, 0.2668, 0,
  0.9575, 0.2886, 0,  0.9509, 0.3094, 0,  0.9442, 0.3293, 0,  0.9373, 0.3486, 0,
  0.9301, 0.3672, 0,  0.9228, 0.3853, 0,  0.9153, 0.4028, 0,  0.9076, 0.4199, 0,
  0.8997, 0.4364, 0,  0.8921, 0.4515, 0.0181,  0.8856, 0.4645, 0,  0.8787, 0.4774, 0,
  0.8717, 0.4901, 0,  0.8645, 0.5027, 0,  0.8571, 0.5151, 0,  0.8497, 0.5273, 0,
  0.8421, 0.5392, 0.0108,  0.8338, 0.5504, 0.0423,  0.8253, 0.5612, 0.063,  0.8165, 0.5715, 0.0816,
]);
// SPOOKY: 32 entries
export const SPOOKY = new Float32Array([
  0.3868, 0.0461, 0.921,  0.3778, 0.0433, 0.9249,  0.3687, 0.0405, 0.9287,  0.3595, 0.0376, 0.9324,
  0.3501, 0.0346, 0.9361,  0.3405, 0.0314, 0.9397,  0.3309, 0.028, 0.9433,  0.3211, 0.0242, 0.9467,
  0.3111, 0.02, 0.9502,  0.301, 0.015, 0.9535,  0.2908, 0.0074, 0.9568,  0.318, 0.0544, 0.9465,
  0.3719, 0.0779, 0.925,  0.4391, 0.0856, 0.8944,  0.5249, 0.0801, 0.8474,  0.6336, 0.053, 0.7718,
  0.7559, 0, 0.6546,  0.8624, 0, 0.5062,  0.9322, 0, 0.3619,  0.9664, 0.0953, 0.2387,
  0.9765, 0.1742, 0.1271,  0.9751, 0.2219, 0,  0.9703, 0.2419, 0,  0.9654, 0.2608, 0,
  0.9604, 0.2787, 0,  0.9552, 0.2959, 0,  0.95, 0.3123, 0,  0.9446, 0.3282, 0,
  0.9391, 0.3436, 0,  0.9335, 0.3586, 0,  0.9278, 0.3731, 0,  0.922, 0.3872, 0,
]);
// ROSES: 32 entries
export const ROSES = new Float32Array([
  0.9988, 0, 0.0499,  0.9954, 0, 0.0961,  0.9919, 0, 0.1273,  0.9882, 0, 0.153,
  0.9844, 0, 0.1757,  0.9806, 0, 0.1963,  0.9764, 0.0152, 0.2154,  0.9721, 0.024, 0.2333,
  0.9677, 0.0316, 0.2503,  0.9631, 0.0388, 0.2665,  0.9583, 0.0456, 0.282,  0.9496, 0.0901, 0.3002,
  0.9388, 0.1296, 0.3193,  0.9277, 0.1592, 0.3377,  0.9164, 0.1838, 0.3556,  0.9049, 0.2051, 0.3729,
  0.8933, 0.2241, 0.3896,  0.8815, 0.2412, 0.4058,  0.8697, 0.2569, 0.4215,  0.8577, 0.2714, 0.4367,
  0.8457, 0.2848, 0.4513,  0.8368, 0.2874, 0.4661,  0.8333, 0.27, 0.4823,  0.8291, 0.2523, 0.499,
  0.8241, 0.2341, 0.5158,  0.8185, 0.2152, 0.5326,  0.8124, 0.1953, 0.5494,  0.8058, 0.1737, 0.5661,
  0.7988, 0.1498, 0.5826,  0.7915, 0.1218, 0.5989,  0.7839, 0.0859, 0.6149,  0.7761, 0.0001, 0.6306,
]);
// @@END@@

// Each Auto color has unit length, matching full red for per-LED color choices.
export const UNIT_AUTO_PALETTE = new Float32Array(AUTO_PALETTE.length);
for (let k = 0; k < AUTO_PALETTE.length; k += 3) {
  const r = AUTO_PALETTE[k], g = AUTO_PALETTE[k + 1], b = AUTO_PALETTE[k + 2], m = 1 / Math.sqrt(r * r + g * g + b * b);
  UNIT_AUTO_PALETTE[k] = r * m; UNIT_AUTO_PALETTE[k + 1] = g * m; UNIT_AUTO_PALETTE[k + 2] = b * m;
}

// ---------------------------------------------------------------- per-frame values
// What is the same for every pixel of a picture is worked out once (the firmware's prep(), into
// Ctx::q). Here a small cache per effect holds it, made again when the picture's context changes,
// with `grids` fields along the stick.
export class Frame {
  constructor(size, grids = 0) {
    this.q = new Float64Array(size);
    this.g = [];
    for (let k = 0; k < grids; k++) this.g.push(new Float64Array(GN + 1));
    this.key = [];
    this.cc = [0, 0, 0];
    this.col = null;                                      // the chosen color at the light of full red
  }
  // true when the values must be made again for this context
  stale(c, n) {
    const k = this.key;
    const col = c.color;
    const ba0 = c.ba ? c.ba[0] : 99;
    if (k[0] === c.t && k[1] === c.k && k[2] === c.gx && k[3] === c.gn && k[4] === n && k[5] === (c.lpt || 0) &&
        k[6] === (c.reduced ? 1 : 0) && k[7] === (col ? col[0] : -1) && k[8] === (col ? col[1] : -1) &&
        k[9] === (col ? col[2] : -1) && k[10] === (c.bn | 0) && k[11] === ba0) return false;
    k[0] = c.t; k[1] = c.k; k[2] = c.gx; k[3] = c.gn; k[4] = n; k[5] = c.lpt || 0; k[6] = c.reduced ? 1 : 0;
    k[7] = col ? col[0] : -1; k[8] = col ? col[1] : -1; k[9] = col ? col[2] : -1; k[10] = c.bn | 0; k[11] = ba0;
    if (col) { const cc = this.cc; cc[0] = col[0]; cc[1] = col[1]; cc[2] = col[2]; this.col = equal(cc); }
    else this.col = null;
    return true;
  }
}

// The stick's place in the line, 0 = leftmost.
export const place = (c) => (c.gn > 1 ? Math.floor(c.gx * (c.gn - 1) + 0.5) : 0);

const T0 = [0, 0, 0], T1 = [0, 0, 0], T2 = [0, 0, 0];

// ---------------------------------------------------------------- Rainbow
// Keeps V1's scroll up the stick and spread along the line. New: an even spectrum at the same light
// for every hue (more room for orange, gold, aqua and cyan than HSV gives), bands that swell and
// narrow slowly, and two soft sheens drifting up through the colors, tinted toward the next hue.
// The colors sit at a level the supply carries, so the stick is never turned down.
const RB = new Frame(8, 1), RBC = new Float64Array(48);
export function rainbow(s, i, n, c, out) {
  const q = RB.q, g = RB.g[0];
  if (RB.stale(c, n)) {
    q[0] = frac(c.gx * 0.45 - c.t * 0.11);              // V1's scroll and spread along the line
    const y = c.t * 0.165 - c.gx * 0.35;                 // the sheens climb a tenth of the stick a second,
    q[1] = frac(y); q[2] = -Math.floor(y);                // a little later on each stick along the line
    const y0 = wrap(c.t * 0.05);
    for (let j = 0; j <= GN; j++) {
      const s1 = j / GN;
      g[j] = s1 * 0.55 + 0.09 * (wnoise(c.gx * 3.1 + 5, s1 * 2.2 - y0, 64) - 0.5);
    }
    if (RB.col) {                                       // the chosen color's shades, deep to pale and back
      for (let e = 0; e < 16; e++) {
        shade(RB.col, 0.25 + 0.75 * Math.abs(e / 8 - 1), T0);
        equal(T0);
        RBC[e * 3] = T0[0]; RBC[e * 3 + 1] = T0[1]; RBC[e * 3 + 2] = T0[2];
      }
    }
  }
  const h = grid(g, s) + q[0];
  // the sheens: 0.6 of the stick apart, a narrow core in a softer glow, each a little different
  const y = s * (1 / 0.6) - q[1] + 0.5, k = Math.floor(y), d = (y - k - 0.5) * 0.6;
  const x1 = d * (1 / 0.014), x2 = d * (1 / 0.045);
  const sh = (0.8 * Math.exp(-x1 * x1) + 0.2 * Math.exp(-x2 * x2)) * (0.7 + 0.3 * hash(k + q[2], 3, 411));
  if (RB.col) pal(RBC, h, true, out);
  else pal(SPECTRUM, h + 0.04 * sh, true, out);
  const v = 0.3 + 0.28 * sh;
  out[0] *= v; out[1] *= v; out[2] *= v;
  hot(out, 0.05 * sh * sh);
}

// ---------------------------------------------------------------- Comet
// Keeps V1's comet every 2.4 s, its color stepping each lap, and its place along the line. New: each
// is thrown up the stick and slowed by a steady pull, at its own speed: most leave by the top, some
// run out of speed, hang and fall back, fading. The head is a hot ring drawn over the distance it
// covers in a picture; the tail grows with speed and runs from pale to the color, and ends while
// still bright; glitter it sheds twinkles out where it passed. Sometimes a smaller piece follows.
const CM = new Frame(32), CMT = new Float64Array(48);
const FPS = 38;                                          // a short stick's pictures a second
function cometFly(q, o, cyc, ph, late) {
  const hv = hash(cyc, late, 401), ht = hash(cyc, late, 402);
  const v0 = (late ? 1.3 : 1.55) + 0.6 * hv;             // stick lengths a second at the bottom
  const top = ht < 0.3 ? 0.5 + 1.5 * ht : 1.1 + 0.45 * (ht - 0.3);   // where it would stop
  const g = (v0 * v0) / (2 * (top + 0.06));
  const tau = (ph - late * 0.18) * 2.4;                  // seconds since it was thrown
  q[o + 5] = (late ? 0.1 : 0.2) + (late ? 0.06 : 0.12) * hash(cyc, late, 403);
  q[o + 6] = v0; q[o + 7] = g;
  if (tau <= 0) { q[o] = -9; return; }
  const z = -0.06 + v0 * tau - 0.5 * g * tau * tau, v = v0 - g * tau;
  const fade = v < 0 ? 1 - smooth(-v / g / 0.75) : 1;    // falling back, it fades over 0.75 s
  if (z < -0.1 || z > 1.5 || !(fade > 0)) { q[o] = -9; return; }
  q[o] = z; q[o + 1] = v; q[o + 2] = fade;
  const sp = v < 0 ? -v : v;
  q[o + 3] = sp / FPS;                                    // how far it moves in a picture
  q[o + 4] = q[o + 5] * Math.max(0.02, Math.min(1, sp / 1.2));   // at the top of its flight it is all head
}
export function comet(s, i, n, c, out) {
  const q = CM.q;
  if (CM.stale(c, n)) {
    const x = c.t / 2.4 - c.gx * 0.22;
    const cyc = Math.floor(x), ph = x - cyc;
    q[0] = cyc; q[1] = ph;
    cometFly(q, 2, cyc, ph, 0);
    q[10] = hashU(cyc, 7, 404) < chance(0.35) ? 1 : 0;   // a smaller piece follows
    cometFly(q, 11, cyc, ph, 1);
    if (CM.col) { q[19] = CM.col[0]; q[20] = CM.col[1]; q[21] = CM.col[2]; }
    else { pal(AUTO_PALETTE, cyc / 6 + 0.01, true, T0); q[19] = T0[0]; q[20] = T0[1]; q[21] = T0[2]; }
    T1[0] = q[19]; T1[1] = q[20]; T1[2] = q[21];
    for (let e = 0; e < 16; e++) {                        // the tail's colors, pale to the color, at equal light
      shade(T1, 1 - 0.5 * Math.min(1, e / 15 * 2.5), T0);
      equal(T0);
      CMT[e * 3] = T0[0]; CMT[e * 3 + 1] = T0[1]; CMT[e * 3 + 2] = T0[2];
    }
  }
  out[0] = out[1] = out[2] = 0;
  T1[0] = q[19]; T1[1] = q[20]; T1[2] = q[21];
  for (let m = 0; m < 2; m++) {
    if (m && !q[10]) break;
    const o = m ? 11 : 2;
    const z = q[o];
    if (z < -1) continue;
    const up = q[o + 1] >= 0;
    const d = up ? z - s : s - z;                         // behind the head > 0
    if (d < -0.04 || d > 0.4) continue;
    const gain = (m ? 0.5 : 1) * q[o + 2];
    // the head: a ring smeared over the picture's travel, its light spread over the smear
    const sm = q[o + 3];
    const dd = d < 0 ? -d : d > sm ? d - sm : 0;
    const xh = dd * (1 / 0.0065);
    const hd = xh < 4 ? 0.82 * Math.exp(-xh * xh) * Math.pow(0.016 / (0.016 + sm), 0.6) * gain : 0;
    let tv = 0;
    if (d > 0) {
      // the tail, from the back of the smear: pale behind the head to the color, gone before it is faint
      const w = (d > sm ? d - sm : 0) / q[o + 4];
      if (w < 1.15) {
        tv = 0.72 * Math.exp(-1.25 * w) * (1 - smooth((w - 0.95) / 0.2)) * gain * (1 - hd);
        pal(CMT, w > 1 ? 1 : w, false, T2);
      }
    }
    // the head over the tail, blended so the two never add up past white
    out[0] += T2[0] * tv + hd * (0.65 + 0.35 * T1[0]);
    out[1] += T2[1] * tv + hd * (0.6 + 0.35 * T1[1]);
    out[2] += T2[2] * tv + hd * (0.52 + 0.35 * T1[2]);
  }
  // glitter shed by the main comet on its way up: some LEDs twinkle out after it passed
  if (q[2] > -1 && hashU(i, q[0], 405) < chance(0.085)) {
    const v0 = q[8], g = q[9], r = v0 * v0 - 2 * g * (s + 0.06);
    if (r > 0) {
      const tp = (v0 - Math.sqrt(r)) / g;                 // when the head passed this LED
      const age = q[1] * 2.4 - tp;
      const life = 0.35 + 0.8 * hash(i, q[0], 406);
      if (age > 0.06 && age < life) {
        const tw = 0.6 + 0.4 * (0.5 + 0.5 * Math.sin(age * (17 + 13 * hash(i, q[0], 407))));
        const e = 0.52 * tw * (1 - smooth((age - life * 0.75) / (life * 0.25))) * q[4];
        out[0] += e * (0.45 + 0.55 * T1[0]); out[1] += e * (0.42 + 0.55 * T1[1]); out[2] += e * (0.38 + 0.55 * T1[2]);
      }
    }
  }
}

// ---------------------------------------------------------------- Fire
// Keeps V1's fire rising up the stick, each stick its own. New: three layers of turbulence climbing
// at their own speeds, a flame height that breathes, flame tips that break off as puffs and burn
// out as they rise (two a second, as a real flame sheds them), a low bed of coals, sparks that rise
// from it and flicker, a little difference round the pole, and a blackbody palette (or the chosen
// color's shades) cut off before it turns too faint to be red.
const FI = new Frame(64, 1), FPW = new Float64Array(32);
const EMB = 6, PUFF = 3;
export function fire(s, i, n, c, out) {
  const q = FI.q, g = FI.g[0];
  if (FI.stale(c, n)) {
    const L = perTurn(c, n);
    q[0] = 1 / L;
    const ko = c.k * 0.37 + c.gx * 2.7, t = c.t;
    const hgt = 0.8 + 0.2 * (wnoise(wrap(t * 0.07, 64), ko * 3 + 11, 64) - 0.5) * 2;   // flame height
    q[1] = hgt;
    q[2] = wrap(t * 0.9 + ko * 5, 64);
    q[3] = wrap(t * 1.2);
    const xa = wrap(ko + t * 0.3, 64), xb = wrap(ko + 17.3 + t * 0.21, 64), xc = wrap(ko + 31.1 + t * 0.13, 64);
    const y1 = wrap(t * 1.55), y2 = wrap(t * 2.7), y3 = wrap(t * 4.6);
    for (let j = 0; j <= GN; j++) {
      const s1 = j / GN;
      const nz = wnoise(xa, s1 * 4.2 - y1, 64) * 0.55 + wnoise(xb, s1 * 8.5 - y2 + 3.3, 64) * 0.3 +
        wnoise(xc, s1 * 17 - y3 + 7.7, 64) * 0.15;
      const r = s1 / hgt;
      g[j] = 1 - r + (nz - 0.5) * (0.6 + 1.6 * r);        // solid low down, tongues higher up
    }
    // the picture's light, from the field: a big flame burns a little lower so the supply carries it
    for (let e = 0; e < 32; e++) {
      const h = e / 31, hp = h * h * (1.6 - 0.6 * h) * 0.84;
      if (hp < 0.16) { FPW[e] = 0; continue; }
      let v = 0.52;
      if (FI.col) { shade(FI.col, hp, T0); v *= 0.35 + 0.65 * hp; } else pal(FIRE, hp, false, T0);
      FPW[e] = light(T0) * v * v;
    }
    let load = 0;
    for (let j = 0; j <= GN; j++) { const h = g[j] < 0 ? 0 : g[j] > 1 ? 1 : g[j]; load += FPW[Math.round(h * 31)]; }
    q[40] = fit(load / (GN + 1));
    // puffs: three streams, one every 0.55 s
    for (let p = 0; p < PUFF; p++) {
      const u0 = t / 1.65 + p / PUFF + hash(p, c.k, 521), sl = Math.floor(u0), age = (u0 - sl) * 1.65;
      const life = 0.7 + 0.35 * hash(sl, p, 522 + c.k);
      const o = 4 + p * 3;
      if (age > life) { q[o] = -9; continue; }
      const a = age / life;
      q[o] = hgt * (0.82 + 0.25 * hash(sl, p, 523 + c.k)) + age * (0.32 + 0.16 * hash(sl, p, 524));
      q[o + 1] = 1 / (0.04 - 0.022 * a);
      q[o + 2] = 0.5 * (1 - a * a);
    }
    // sparks: each lives in slots of 2.6 s, starts at its own time and place
    for (let e = 0; e < EMB; e++) {
      const u0 = t / 2.6 + hash(e, c.k, 501), sl = Math.floor(u0), age = (u0 - sl) * 2.6;
      const life = 1.2 + 1.2 * hash(sl, e, 502 + c.k);
      const o = 16 + e * 4;
      if (age > life || hashU(sl, e, 503 + c.k) < chance(0.25)) { q[o] = -99; continue; }
      const z = 0.04 + 0.25 * hash(sl, e, 504) + age * (0.22 + 0.2 * hash(sl, e, 505));
      const uu = hash(sl, e, 506) + 0.08 * Math.sin(age * 3.1 + e);
      // the LED nearest to the point (z, uu) on the spiral
      const iz = z * n - 0.5;
      const turn = Math.round(iz / L - uu);
      q[o] = L * (turn + uu);
      q[o + 1] = 1 - age / life;
      q[o + 2] = 0.55 + 0.45 * Math.sin(age * (10 + 9 * hash(sl, e, 507)) + e * 1.7);
    }
  }
  const u = frac(i * q[0]);
  let h = grid(g, s);
  h += 0.12 * (wnoise(u * 2 + q[2], s * 3 - q[3], 2) - 0.5);   // a little difference round the pole
  for (let p = 0; p < PUFF; p++) {
    const o = 4 + p * 3;
    if (q[o] < -1) continue;
    const d = (s - q[o]) * q[o + 1];
    if (d > -2 && d < 2) { const v = q[o + 2] * Math.exp(-d * d); if (v > h) h = v; }
  }
  if (s < 0.05) {                                         // the coals
    const b = (0.33 + 0.12 * wnoise(u * 2 + q[2], q[3] * 0.75, 2)) * (0.6 + 0.4 * (1 - s / 0.05));
    if (b > h) h = b;
  }
  h = clamp(h);
  h *= h * (1.6 - 0.6 * h) * 0.84;                        // most of the fire red and orange, the core yellow
  if (h < 0.16) { out[0] = out[1] = out[2] = 0; }         // too faint to stay red: dark
  else {
    let v = 0.52 * q[40];                                 // the level a stick's supply carries
    if (FI.col) { shade(FI.col, h, out); v *= 0.35 + 0.65 * h; }
    else pal(FIRE, h, false, out);
    out[0] *= v; out[1] *= v; out[2] *= v;
  }
  for (let e = 0; e < EMB; e++) {                         // the sparks
    const o = 16 + e * 4;
    if (q[o] < -9) continue;
    const di = i - q[o];
    if (di > 1.2 || di < -1.2) continue;
    const v = (1 - (di < 0 ? -di : di) / 1.2) * q[o + 1] * q[o + 2];
    if (v > 0.2) { out[0] += v; out[1] += v * 0.55; out[2] += v * 0.12; }
  }
}

// ---------------------------------------------------------------- Sparkle
// Keeps V1's sparkle in the Auto palette over a dark stick. New: stars that come out quickly,
// twinkle while they are out and go out quickly, in three brightnesses, the brightest with a white
// core; veils of more and fewer stars drifting along the stick and the line; colors from a family
// that moves round the palette over a minute, some stars near white; and now and then a glint, a
// ring of one turn that flashes white.
const SP = new Frame(48, 1);
const GLINTS = 3, CLS = 16;
export function sparkle(s, i, n, c, out) {
  const q = SP.q, g = SP.g[0];
  const rate = c.reduced ? 0.45 : 1;
  if (SP.stale(c, n)) {
    q[0] = perTurn(c, n);
    q[1] = frac(c.t / 70);                               // the color family's place in the palette
    for (let j = 0; j < CLS; j++) {                      // sixteen classes of star, each its own period
      const x = c.t * rate / (1.4 + 2 * j / 15);
      q[2 + 2 * j] = Math.floor(x); q[3 + 2 * j] = x - Math.floor(x);
    }
    const y0 = wrap(c.t * 0.07 + c.k * 0.31);
    for (let j = 0; j <= GN; j++) {                      // the veils: how many stars are out
      const s1 = j / GN;
      g[j] = 0.17 + 0.3 * smooth((wnoise(s1 * 2.6 + c.gx * 1.9, y0, 64) - 0.3) * 2.2);
    }
    for (let k = 0; k < GLINTS; k++) {                   // glints: slots of about a second
      const per = 0.9 + 0.35 * k, x = c.t * rate / per + hash(k, c.k, 611);
      const sl = Math.floor(x), ph = (x - sl) * per;
      const o = 36 + k * 2;
      if (hashU(sl, k, 612 + c.k) < chance(0.4) || ph > 0.3) { q[o] = -99; continue; }
      q[o] = Math.floor(hash(sl, k, 613 + c.k) * n);
      const e = Math.sin(Math.PI * ph / 0.3);
      q[o + 1] = e * e;
    }
  }
  out[0] = out[1] = out[2] = 0;
  // the star at this LED
  const cl = hashU(i, c.k, 601) & 15;
  const xx = q[3 + 2 * cl] + hash(i, c.k, 602), xi = Math.floor(xx);
  const cyc = q[2 + 2 * cl] + xi, p = xx - xi;
  if (p < 0.42 && hashU(i, cyc, 603 + c.k) < grid(g, s) * 4294967296) {
    const per = (1.4 + 2 * cl / 15) / rate;
    const e = smooth(p * (1 / 0.03)) * (1 - smooth((p - 0.39) * (1 / 0.03)));
    const tw = 0.6 + 0.4 * (0.5 + 0.5 * Math.sin(TAU * (p * per * (1.5 + 2.5 * hash(i, cyc, 606)) + hash(i, cyc, 607))));
    const r = hashU(i, cyc, 604) >>> 24;
    const b = r < 140 ? 0.5 : r < 217 ? 0.72 : 1;         // three brightnesses: many, some, few
    const cx = hash(i, cyc, 605);
    if (SP.col) shade(SP.col, 0.5 + 0.5 * cx, T0);
    else {
      pal(AUTO_PALETTE, q[1] + 0.24 * cx, true, T0);
      if (cx > 0.65) hot(T0, 0.6);                        // some near white
    }
    set(out, T0, b * e * tw);
    if (b === 1) hot(out, 0.45 * e);
  }
  // glints: a ring of one turn
  const half = q[0] * 0.5;
  for (let k = 0; k < GLINTS; k++) {
    const o = 36 + k * 2;
    if (q[o] < 0) continue;
    const d = i - q[o];
    if (d < -half || d > half) continue;
    const v = q[o + 1];
    if (SP.col) shade(SP.col, 0.85, T1); else { T1[0] = 1; T1[1] = 0.94; T1[2] = 0.86; }
    out[0] += T1[0] * v; out[1] += T1[1] * v; out[2] += T1[2] * v;
  }
}

// ---------------------------------------------------------------- Aurora
// Keeps V1's slow greens and violets. New: a curtain with a bright green lower edge, fading up
// through teal to violet; folds that travel along the line raise and lower the edge; slow swells of
// light climb the curtain, each over about three seconds; every minute or so a brighter spell with
// more swells. A chosen color gives a curtain of its shades.
const AU = new Frame(24);
export function aurora(s, i, n, c, out) {
  const q = AU.q;
  if (AU.stale(c, n)) {
    const t = c.reduced ? c.t * 0.65 : c.t;
    const x = t / 75, sl = Math.floor(x), ph = (x - sl) * 75;   // spells: slots of 75 s
    const on = hashU(sl, 5, 701) < chance(0.6);
    const sw = on ? smooth(ph / 6) * (1 - smooth((ph - 16) / 10)) : 0;
    // Opposite lifts on a pair. On a line the hem rolls right and the inner fold travels left.
    const phase = c.gx * (c.gn === 2 ? 0.5 : 0.78), fold = TAU * frac(phase - t * 0.035);
    const ripple = Math.sin(TAU * frac(c.gx * 1.15 + t * 0.063));
    q[0] = 0.205 + 0.113 * Math.sin(fold) + (c.gn > 2 ? 0.034 * ripple : 0) +
      0.095 * (wnoise(wrap(c.gx * 1.3 - t * 0.02, 64), wrap(t * 0.015) + 3.1, 64) - 0.5);
    q[10] = 0.225 + 0.148 * ripple;
    q[11] = c.gn > 1 ? -1 : 0.225 + 0.14 * Math.cos(fold);   // crossing folds on a single pole
    q[1] = 0.42 + 0.22 * wnoise(wrap(c.gx * 2.1 + t * 0.013, 64), wrap(t * 0.02) + 7.7, 64);   // how far up it reaches
    q[2] = (0.82 + 0.18 * sw) * (0.84 + 0.16 * wnoise(wrap(c.gx * 4.3 - t * 0.12, 64), 9.5, 64));   // the curtain's light
    q[3] = sw;
    for (let k = 0; k < 3; k++) {                        // swells, from the edge up: one every 3.4 s at most
      const u0 = t / 3.4 + k / 3 + hash(k, c.k, 711), su = Math.floor(u0), age = (u0 - su) * 3.4;
      const o = 4 + k * 2;
      if (!(hashU(su, k, 712 + c.k) < chance(0.35 + 0.5 * sw))) { q[o] = -9; continue; }
      q[o] = q[0] + age * 0.3;
      q[o + 1] = (1 - smooth((age - 1.3) / 1.4)) * smooth(age / 0.6);
    }
    // the picture's light, from 64 points along the stick: a bright spell runs a little lower
    q[15] = 1;
    let load = 0;
    for (let j = 0; j < 64; j++) { auroraAt((j + 0.5) / 64, q, c, T0); load += light(T0); }
    q[15] = fit(load / 64);
  }
  auroraAt(s, q, c, out);
}
function auroraAt(s, q, c, out) {
  const above = s - q[0], f = q[15];
  if (above < 0 || above > q[1] + 0.05) { out[0] = out[1] = out[2] = 0; return; }
  const H = q[1];
  let sg = 0;
  for (let k = 0; k < 3; k++) {
    const o = 4 + k * 2;
    if (q[o] < -1) continue;
    const d = (s - q[o]) * (1 / 0.07);
    if (d > -3 && d < 3) sg += q[o + 1] * Math.exp(-d * d);
  }
  sg += 1.12 * smooth(1 - Math.abs(above - q[10]) / 0.054);
  if (q[11] > 0) sg += 0.85 * smooth(1 - Math.abs(above - q[11]) / 0.035);
  let v = (0.28 + 0.6 * Math.exp(-above * (1 / 0.09))) * (1 - smooth((above - H) * (1 / 0.05))) * q[2] * (1 + 0.75 * sg);
  if (v > 1) v = 1;
  if (AU.col) shade(AU.col, 0.62 - 0.4 * clamp(above / H), out);
  else pal(AURORA, above / H, false, out);
  out[0] *= v; out[1] *= v; out[2] *= v;
  if (above < 0.03) hot(out, 0.22 * (1 - above * (1 / 0.03)));   // the edge glows
  out[0] *= f; out[1] *= f; out[2] *= f;
}

// ---------------------------------------------------------------- Plasma
// Keeps V1's slow, flowing color. New: a field of folded noise along the stick and across the line,
// so the colors flow from stick to stick; the light gathers into clouds with dark between them,
// brighter at their cores; thin bright rings run along the field's contours. The palette moves
// through three moods (nebula, lagoon, ember) over about four and a half minutes. A chosen color
// gives its shades.
const PL = new Frame(8, 2);
const PLASMAS = [NEBULA, LAGOON, EMBER];
function plasmaColor(x, q, out) {
  if (PL.col) shade(PL.col, 0.3 + 0.6 * Math.abs(frac(x) * 2 - 1), out);
  else {
    pal(PLASMAS[q[0]], x, true, out);
    if (q[1] > 0) { pal(PLASMAS[(q[0] + 1) % 3], x, true, T0); lerp3(out, out, T0, q[1]); }
  }
}
export function plasma(s, i, n, c, out) {
  const q = PL.q, gf = PL.g[0], gb = PL.g[1];
  if (PL.stale(c, n)) {
    const t = c.t;
    const m = t / 90, j = Math.floor(m), f = smooth((m - j - 0.8) / 0.2);
    q[0] = ((j % 3) + 3) % 3; q[1] = f;                  // the mood and the blend to the next
    q[2] = frac(t * 0.035);
    q[3] = frac(t * 0.2);
    const X = c.gx * 2.4;
    const ya = wrap(t * 0.16), yb = wrap(t * 0.13), yc = wrap(t * 0.08), yd = wrap(t * 0.1);
    for (let k = 0; k <= GN; k++) {
      const Y = (k / GN) * 3.1;
      const w1 = wnoise(X * 1.1 + 1.7, Y + ya, 64);
      const w2 = wnoise(X * 1.1 + 8.3, Y - yb + 5.1, 64);
      gf[k] = wnoise(X * 1.3 + w1 * 1.8, Y * 1.2 + w2 * 1.8 - yc, 64);
      gb[k] = wnoise(X * 0.9 + w2 * 1.4 + 3.3, Y * 0.8 + w1 * 1.4 + yd + 9.1, 64);
    }
    // the picture's light, from every other point of the fields (the rings add about 0.06)
    let load = 0;
    for (let k = 0; k <= GN; k += 2) {
      const b = gb[k], lit = smooth((b - 0.46) * (1 / 0.09));
      if (lit <= 0) continue;
      plasmaColor(gf[k] * 1.5 + q[2], q, T1);
      const v = lit * (0.39 + 0.2 * smooth((b - 0.6) * (1 / 0.2)));
      load += v * v * light(T1);
    }
    q[4] = fit(load / (GN / 2 + 1));
  }
  const f = grid(gf, s), b = grid(gb, s);
  const lit = smooth((b - 0.46) * (1 / 0.09));            // clouds, with dark between
  if (lit <= 0) { out[0] = out[1] = out[2] = 0; return; }
  plasmaColor(f * 1.5 + q[2], q, out);
  // the contour rings, about two turns wide whatever the field's slope (none where it is flat)
  let j = Math.floor(s * GN); if (j > GN - 1) j = GN - 1;
  const slope = (gf[j + 1] - gf[j]) * (GN * 3 * 0.009);
  const cl = frac(f * 3 + q[3]) - 0.5;
  const z = slope > 1e-4 || slope < -1e-4 ? cl / slope : 99;
  const line = z < 3 && z > -3 ? Math.exp(-z * z) : 0;
  const v = lit * (0.33 + 0.2 * smooth((b - 0.6) * (1 / 0.2)) + 0.26 * line) * q[4];
  out[0] *= v; out[1] *= v; out[2] *= v;
  hot(out, 0.2 * line * lit);
}

// ---------------------------------------------------------------- Breathe
// Keeps V1's breath every 5 s, a new color each breath and the breath travelling along the line.
// New: the stick breathes in reach, not in level. The inhale grows from a bright core in the middle
// out to both ends, its level falling as it spreads so the light stays about the same (never turned
// down), with a luminous rim at its edges; the exhale draws back into the core, which cools to an
// ember and shrinks, and the ember passes to the next breath's color. Inside, a slow shimmer rises,
// paler at the middle and deeper toward the rims.
const BR = new Frame(16, 1);
const BR_CORE = 0.05, BR_EMBER = 0.012, BR_FULL = 0.53;  // half lengths: the core, the ember, all
function breathColor(cyc, out) {
  if (BR.col) shade(BR.col, 0.5, out); else pal(AUTO_PALETTE, cyc / 6 + 0.01, true, out);
  return equal(out);
}
export function breathe(s, i, n, c, out) {
  const q = BR.q, g = BR.g[0];
  if (BR.stale(c, n)) {
    // Offset only the intake. Everyone exhales together and rests at the ember.
    const x = c.t * 0.2, cyc = Math.floor(x), a = x - cyc;
    const lag = c.gn === 2 ? c.gx * 0.095 : c.gn > 2 ? Math.abs(2 * c.gx - 1) * 0.14 : 0;
    const start = 0.04 + lag;
    const ph = a < 0.52 ? Math.max(0, a - start) * 0.52 / (0.52 - start) : a;
    let r, v, cool = 0;                                   // reach, level, how far the core has cooled
    if (ph < 0.1) {                                       // the ember brightens into the core
      const f = smooth(ph / 0.1);
      r = BR_EMBER + (BR_CORE - BR_EMBER) * f; v = 0.24 + 0.56 * f; cool = 1 - f;
    } else if (ph < 0.86) {                               // in to the ends, held, back to the core
      const f = ph < 0.42 ? smooth((ph - 0.1) / 0.32) : ph < 0.52 ? 1 : 1 - smooth((ph - 0.52) / 0.34);
      r = BR_CORE + (BR_FULL - BR_CORE) * f;
      v = 0.8 * Math.pow(BR_CORE / r, 0.425);             // about the same light at every reach
    } else {                                              // the core cools to an ember
      const f = smooth((ph - 0.86) / 0.14);
      r = BR_CORE + (BR_EMBER - BR_CORE) * f; v = 0.8 - 0.56 * f; cool = f;
    }
    q[0] = r; q[1] = v; q[2] = cool;
    q[3] = n / perTurn(c, n);                             // turns per unit of s
    breathColor(cyc, T0); breathColor(cyc + 1, T1);
    lerp3(T2, T0, T1, ph > 0.93 ? smooth((ph - 0.93) / 0.07) : 0);
    q[4] = T2[0]; q[5] = T2[1]; q[6] = T2[2];
    const y = wrap(c.t * 0.35), xo = c.gx * 3.1 + 1.3;
    for (let j = 0; j <= GN; j++) g[j] = 1 + 0.16 * (wnoise(xo, (j / GN) * 7 - y, 64) - 0.5);   // the shimmer
  }
  const d = s < 0.5 ? 0.5 - s : s - 0.5;
  const e = (q[0] - d) * q[3];                            // turns inside the edge
  if (e < -0.5) { out[0] = out[1] = out[2] = 0; return; }
  const edge = e < 0 ? smooth((e + 0.5) * 2) : 1;
  const rim = Math.exp(-(e - 0.7) * (e - 0.7) * 0.9);     // the luminous rim
  T0[0] = q[4]; T0[1] = q[5]; T0[2] = q[6];
  shade(T0, 0.62 - 0.22 * clamp(d / q[0]) - 0.35 * q[2], out);   // paler at the middle
  const v = q[1] * edge * (1 + 0.65 * rim) * grid(g, s);
  out[0] *= v; out[1] *= v; out[2] *= v;
}

// ---------------------------------------------------------------- Color Wipe
// Keeps V1's wipe: every 3.3 s a new color rises up the stick behind a bright edge, a little later
// on each stick along the line. New: the colors sit at a level the supply carries; the edge is a
// line of foam with the new color surging up behind it and settling; droplets are thrown up ahead
// of the edge and fall back into it. A chosen color takes turns with its own deep shade.
const WP = new Frame(32);
const DROPS = 3;
function wipeColor(cyc, out) {
  if (WP.col) shade(WP.col, (cyc & 1) ? 0.1 : 0.55, out); else pal(AUTO_PALETTE, cyc / 6 + 0.01, true, out);
  return equal(out);
}
export function wipe(s, i, n, c, out) {
  const q = WP.q;
  if (WP.stale(c, n)) {
    const x = c.t * 0.3 + c.gx * 0.3, cyc = Math.floor(x), ph = x - cyc;
    q[0] = ph * 1.12 - 0.03;                              // the front
    q[1] = n / perTurn(c, n);
    wipeColor(cyc, T0); q[2] = T0[0]; q[3] = T0[1]; q[4] = T0[2];
    shade(T0, 0.92, T1); hot(T1, 0.35); q[8] = T1[0]; q[9] = T1[1]; q[10] = T1[2];   // the foam
    shade(T0, 0.75, T1); q[11] = T1[0]; q[12] = T1[1]; q[13] = T1[2];                // the surge
    wipeColor(cyc - 1, T0); q[5] = T0[0]; q[6] = T0[1]; q[7] = T0[2];
    const tt = ph / 0.3;                                  // seconds into this wipe
    for (let k = 0; k < DROPS; k++) {                     // droplets: hops up out of the front
      const per = 0.5 + 0.17 * k, u = tt / per + hash(k, cyc, 801), sl = Math.floor(u), a = (u - sl) * per;
      const vr = 0.25 + 0.2 * hash(sl, k, 802 + cyc), life = vr / 1.2;    // up at vr, gravity 2.4
      const o = 16 + k * 2;
      if (a > life || q[0] < 0.02 || q[0] > 0.98 || hashU(sl, k, 803 + cyc) < chance(0.3)) { q[o] = -9; continue; }
      q[o] = q[0] + vr * a - 1.2 * a * a;
      q[o + 1] = 0.75 * (1 - 0.4 * a / life);
    }
  }
  const d = s - q[0];
  if (d > 0) { out[0] = q[5] * 0.29; out[1] = q[6] * 0.29; out[2] = q[7] * 0.29; }   // the old color above
  else {                                                  // the new color below, surging behind the front
    const sg = Math.exp(d * (1 / 0.07));
    T0[0] = q[2]; T0[1] = q[3]; T0[2] = q[4]; T1[0] = q[11]; T1[1] = q[12]; T1[2] = q[13];
    lerp3(out, T0, T1, 0.6 * sg);
    const v = 0.29 * (1 + 1.1 * sg);
    out[0] *= v; out[1] *= v; out[2] *= v;
  }
  const ft = d * q[1];                                    // turns from the front
  if (ft > -1.6 && ft < 1.6) {                            // the foam: a ring a turn and a half tall
    const f = Math.exp(-ft * ft * 2.2), v = 0.85 * f;
    out[0] += (q[8] * v - out[0]) * f; out[1] += (q[9] * v - out[1]) * f; out[2] += (q[10] * v - out[2]) * f;
  }
  for (let k = 0; k < DROPS; k++) {                       // the droplets, one-turn rings
    const o = 16 + k * 2;
    if (q[o] < -1) continue;
    const dd = (s - q[o]) * q[1];
    if (dd < -0.75 || dd > 0.75) continue;
    const v = q[o + 1] * smooth((0.75 - (dd < 0 ? -dd : dd)) * (1 / 0.3));
    out[0] += (q[11] - out[0]) * v; out[1] += (q[12] - out[1]) * v; out[2] += (q[13] - out[2]) * v;
  }
}

// ---------------------------------------------------------------- Pulse
// Keeps V1's pulse, 0.9 a second (0.45 when calmer) with a new color each pulse. New: each pulse
// starts as a hot ring at a point (the middle, then the bottom, then the top) that runs out to the
// ends; the stick glows behind it, and the glow does not fade evenly: each LED goes out at its own
// moment after a last glint, so the glow dissolves into glitter before the next pulse.
const PU = new Frame(16);
const PU_FROM = [0.5, 0, 1];
const PU_RUN = 2.6;                                       // the ring's speed, stick lengths a second
export function pulse(s, i, n, c, out) {
  const q = PU.q;
  if (PU.stale(c, n)) {
    const rate = c.reduced ? 0.45 : 0.9, x = c.t * rate, cyc = Math.floor(x), age = (x - cyc) / rate;
    q[0] = PU_FROM[((cyc % 3) + 3) % 3];
    q[1] = age * PU_RUN;                                  // how far the ring has run
    q[2] = age; q[3] = cyc; q[4] = n / perTurn(c, n); q[5] = 1 / rate;
    q[6] = PU_RUN / 38;                                   // the ring's run in a picture, smeared
    q[13] = 1 - 0.45 * smooth(age / 0.4);                 // the ring's light
    if (PU.col) shade(PU.col, 0.5, T0); else pal(AUTO_PALETTE, cyc / 6 + 0.01, true, T0);
    equal(T0); q[7] = T0[0]; q[8] = T0[1]; q[9] = T0[2];
    shade(T0, 0.85, T1); hot(T1, 0.4); q[10] = T1[0]; q[11] = T1[1]; q[12] = T1[2];
  }
  out[0] = out[1] = out[2] = 0;
  const d = s > q[0] ? s - q[0] : q[0] - s;
  if (d > q[1] + 0.02) return;                            // the ring has not come yet
  const age = q[2], per = q[5];
  const te = per * (0.3 + 0.56 * hash(i, q[3], 821));     // this LED's last moment
  if (age < te) {                                         // the glow, with a glint before it goes
    const lft = te - age, gl = (lft - 0.06) * (1 / 0.035);
    let v = 0.28 * smooth((q[1] - d) * q[4] * 0.5) * (1 + 1.3 * Math.exp(-gl * gl));
    if (lft < 0.03) v *= lft * (1 / 0.03);
    out[0] = q[7] * v; out[1] = q[8] * v; out[2] = q[9] * v;
  }
  if (q[1] - d < 0.25) {                                  // the ring, smeared over its run in a picture
    const dr = q[1] - d, sm = q[6];
    const dd = (dr < 0 ? -dr : dr > sm ? dr - sm : 0) * q[4];
    if (dd < 2) {
      const v = q[13] * Math.exp(-dd * dd * 1.6) * Math.sqrt(1.5 / (1.5 + sm * q[4]));
      out[0] += (q[10] - out[0]) * v; out[1] += (q[11] - out[1]) * v; out[2] += (q[12] - out[2]) * v;
    }
  }
}

// ---------------------------------------------------------------- Chase
// V1's soft segments ran along the strip, so on a wound pole they circled it and blinked from the
// front. V2 is a theatre chase up the stick: bulbs one and a half turns tall every six turns, in two
// colors by turns, lit in three phases that step five times a second (half that when calmer), each
// lighting and cooling like an incandescent bulb (60 ms up, 150 ms down) round a warm filament. The
// chase is one step later on each stick along the line.
const CH = new Frame(16);
const FIL = [1, 0.78, 0.5];
export function chase(s, i, n, c, out) {
  const q = CH.q;
  if (CH.stale(c, n)) {
    const rate = c.reduced ? 2.5 : 5, T = 1 / rate;
    const x = c.t * rate - place(c), st = Math.floor(x), f = (x - st) * T;   // seconds into the step
    q[0] = 1 / perTurn(c, n);
    const low = (1 - Math.exp(-T / 0.06)) * Math.exp(-2 * T / 0.15);     // a bulb's level when it lights
    const top = 1 - (1 - low) * Math.exp(-T / 0.06);                     // and when it goes out
    q[1] = 1 - (1 - low) * Math.exp(-f / 0.06);           // just lit
    q[2] = top * Math.exp(-f / 0.15);                     // cooling for one step
    q[3] = top * Math.exp(-(T + f) / 0.15);               // for two
    for (let k = 1; k <= 3; k++) if (q[k] < 0.3) q[k] *= smooth((q[k] - 0.16) * (1 / 0.14));   // out, not faint
    q[4] = ((st % 3) + 3) % 3;
    if (CH.col) { shade(CH.col, 0.5, T0); shade(CH.col, 0.85, T1); }
    else { pal(AUTO_PALETTE, c.t * 0.02, true, T0); pal(AUTO_PALETTE, c.t * 0.02 + 0.5, true, T1); }
    equal(T0); equal(T1);
    q[5] = T0[0]; q[6] = T0[1]; q[7] = T0[2]; q[8] = T1[0]; q[9] = T1[1]; q[10] = T1[2];
  }
  out[0] = out[1] = out[2] = 0;
  const tn = i * q[0], b = Math.floor(tn / 6), dc = tn - b * 6 - 3;
  if (dc > 0.75 || dc < -0.75) return;
  const lv = q[1 + (((q[4] - b) % 3) + 3) % 3] * smooth((0.75 - (dc < 0 ? -dc : dc)) * 4);
  if (lv <= 0) return;
  const o = (b & 1) ? 8 : 5;
  const fh = Math.exp(-dc * dc * 8) * 0.7 * smooth((lv - 0.45) * 2);   // the filament, while hot
  out[0] = (q[o] + (FIL[0] - q[o]) * fh) * lv;
  out[1] = (q[o + 1] + (FIL[1] - q[o + 1]) * fh) * lv;
  out[2] = (q[o + 2] + (FIL[2] - q[o + 2]) * fh) * lv;
}

// ---------------------------------------------------------------- Wave
// Keeps V1's swell: a bright surface rising and falling, a little later on each stick along the
// line, in a color that drifts along the line and in time. New: a smaller second swell in the
// motion; the water under the surface a deeper shade at a level the supply carries, with rings of
// light (caustics) sinking through it; spray thrown up from the crest that falls back.
const WV = new Frame(40);
const CAUS = 3, SPRAY = 4;
export function wave(s, i, n, c, out) {
  const q = WV.q;
  if (WV.stale(c, n)) {
    const ph = c.gx * 0.9 - c.t * 0.28;
    q[0] = 0.5 + 0.3 * Math.sin(TAU * frac(ph)) + 0.05 * Math.sin(TAU * frac(2 * ph + 0.11));   // the surface
    q[1] = n / perTurn(c, n);
    if (WV.col) { T0[0] = WV.col[0]; T0[1] = WV.col[1]; T0[2] = WV.col[2]; }
    else pal(AUTO_PALETTE, c.gx * 0.5 + c.t * 0.03, true, T0);
    equal(T0);
    shade(T0, 0.28, T1); equal(T1); q[2] = T1[0]; q[3] = T1[1]; q[4] = T1[2];          // the water
    shade(T0, 0.8, T1); hot(T1, 0.25); q[5] = T1[0]; q[6] = T1[1]; q[7] = T1[2];        // the surface
    shade(T0, 0.66, T1); q[8] = T1[0]; q[9] = T1[1]; q[10] = T1[2];                     // caustics
    for (let k = 0; k < CAUS; k++) {                      // caustic rings sink from the surface
      const u = c.t / 2.6 + k / CAUS + hash(k, c.k, 811), sl = Math.floor(u), a = u - sl;
      const o = 12 + k * 2;
      if (hashU(sl, k, 812 + c.k) < chance(0.2)) { q[o] = -9; continue; }
      q[o] = q[0] * (1 - a) - 0.02;
      const e = Math.sin(Math.PI * a);
      q[o + 1] = 0.5 * e * e;
    }
    // spray: each time the swell crests, drops are thrown up from it and fall back
    const w = 0.25 - ph, ci = Math.floor(w), tc = (w - ci) / 0.28;   // seconds since the crest
    for (let k = 0; k < SPRAY; k++) {
      const o = 20 + k * 2;
      const v0 = 0.22 + 0.22 * hash(ci, k, 821 + c.k), td = 0.04 * k;   // up at v0, gravity 2.2
      const a = tc - td, end = (v0 + Math.sqrt(v0 * v0 + 0.11)) / 2.2;
      if (a < 0 || a > end || hashU(ci, k, 822 + c.k) < chance(0.25)) { q[o] = -9; continue; }
      q[o] = 0.77 + v0 * a - 1.1 * a * a;
      q[o + 1] = 0.75 * (1 - 0.5 * a / end);
    }
  }
  const dt = (s - q[0]) * q[1];                           // turns above the surface
  if (dt < 0) {                                           // the water: deeper and a little darker down low
    const v = 0.25 + 0.07 * smooth(1 + dt * (1 / 30));
    out[0] = q[2] * v; out[1] = q[3] * v; out[2] = q[4] * v;
    for (let k = 0; k < CAUS; k++) {
      const o = 12 + k * 2;
      if (q[o] < -1) continue;
      const dd = (s - q[o]) * q[1];
      if (dd > -1.5 && dd < 1.5) { const f = q[o + 1] * Math.exp(-dd * dd * 2); out[0] += q[8] * f; out[1] += q[9] * f; out[2] += q[10] * f; }
    }
  } else out[0] = out[1] = out[2] = 0;
  if (dt > -12 && dt < 1.2) {                             // the surface: a bright layer, sharp on top
    const f = dt > 0 ? smooth((1.2 - dt) * (1 / 0.7)) : Math.exp(dt * (1 / 3.2));
    const v = 0.85 * f;
    out[0] += (q[5] * v - out[0]) * f; out[1] += (q[6] * v - out[1]) * f; out[2] += (q[7] * v - out[2]) * f;
  }
  for (let k = 0; k < SPRAY; k++) {                       // spray: one-turn rings above the surface
    const o = 20 + k * 2;
    if (q[o] < -1 || q[o] < q[0]) continue;
    const dd = (s - q[o]) * q[1];
    if (dd < -0.75 || dd > 0.75) continue;
    const v = q[o + 1] * smooth((0.75 - (dd < 0 ? -dd : dd)) * (1 / 0.3));
    out[0] += (q[5] - out[0]) * v; out[1] += (q[6] - out[1]) * v; out[2] += (q[7] - out[2]) * v;
  }
}

// ---------------------------------------------------------------- Scanner
// Keeps V1's sweep: a light swinging up and down the stick every 5 s, a little later on each stick
// along the line. New: a hot head with a colored halo, smeared by its speed, and behind it a
// phosphor afterglow that fades by the time since the head passed (so it lingers where the head
// turns), cooling to a deeper shade, and ends before it is faint.
const SC = new Frame(16, 1);
export function scanner(s, i, n, c, out) {
  const q = SC.q, g = SC.g[0];
  if (SC.stale(c, n)) {
    const w = wrap(c.t * 1.25 + c.gx * 2.4, TAU);
    q[0] = 0.5 + 0.46 * Math.sin(w);                       // the head
    q[1] = n / perTurn(c, n);
    q[2] = Math.abs(Math.cos(w)) * 0.46 * 1.25 / 38;      // its run in a picture
    if (SC.col) { T0[0] = SC.col[0]; T0[1] = SC.col[1]; T0[2] = SC.col[2]; }
    else { pal(AUTO_PALETTE, c.gx * 0.35 + c.t * 0.02, true, T0); equal(T0); }
    q[3] = T0[0]; q[4] = T0[1]; q[5] = T0[2];
    shade(T0, 0.9, T1); hot(T1, 0.5); q[6] = T1[0]; q[7] = T1[1]; q[8] = T1[2];
    // the afterglow along the stick: the time since the head last passed each point
    for (let j = 0; j <= GN; j++) {
      const a = (j / GN - 0.5) / 0.46;
      if (a <= -1 || a >= 1) { g[j] = 0; continue; }
      const as = Math.asin(a);
      let d1 = w - as; d1 -= Math.floor(d1 / TAU) * TAU;            // since it passed going up
      let d2 = w - (Math.PI - as); d2 -= Math.floor(d2 / TAU) * TAU;   // going down
      const v = 0.85 * Math.exp(-(d1 < d2 ? d1 : d2) / 1.25 / 0.35);
      g[j] = v > 0.25 ? v : 0;
    }
  }
  out[0] = out[1] = out[2] = 0;
  const v = grid(g, s);
  if (v > 0.25) {                                          // the afterglow, cooling to a deeper shade
    T0[0] = q[3]; T0[1] = q[4]; T0[2] = q[5];
    shade(T0, 0.38 + 0.4 * (v - 0.25) / 0.6, out);
    out[0] *= v; out[1] *= v; out[2] *= v;
  }
  const d = s - q[0], ad = d < 0 ? -d : d;
  if (ad < 0.06) {
    const sm = q[2], dd = (ad > sm ? ad - sm : 0) * q[1];
    const h = Math.exp(-dd * dd * 0.9) * Math.sqrt(1.2 / (1.2 + sm * q[1]));   // the head
    const hl = 0.35 * smooth((0.035 - ad) * (1 / 0.02));                     // its halo
    out[0] += q[3] * hl; out[1] += q[4] * hl; out[2] += q[5] * hl;
    out[0] += (q[6] - out[0]) * h; out[1] += (q[7] - out[1]) * h; out[2] += (q[8] - out[2]) * h;
  }
}

// ---------------------------------------------------------------- Relay
// Keeps V1's relay: the light passes from stick to stick along the line, a new color each round,
// with one step per participant. A single pole catches the light and returns it in gold. The baton is
// a ball of light that climbs the stick holding it in a little over a second, smeared by its speed;
// the stick fills with the color behind it and drains back down once it has gone, and the next stick
// catches it at the bottom.
const RL = new Frame(16);
export function relay(s, i, n, c, out) {
  const q = RL.q;
  if (RL.stale(c, n)) {
    const solo = !(c.gn > 1), span = solo ? 2 : c.gn, rate = c.reduced ? 0.5 : 0.8;
    const y = c.t * rate / span + (solo ? 0 : 0.5 - (place(c) + 0.5) / span);
    const m = Math.floor(y), z = solo ? 2 * (y - m) : (y - m - 0.5) * span + 0.5;
    q[0] = z;
    q[1] = (z - 1) / rate;
    q[10] = solo && z > 1 ? 1 : 0;
    q[2] = n / perTurn(c, n);
    q[3] = rate / 38;                                      // its run in a picture
    if (RL.col) { T0[0] = RL.col[0]; T0[1] = RL.col[1]; T0[2] = RL.col[2]; }
    else { pal(AUTO_PALETTE, m / 6 + 0.02, true, T0); equal(T0); }
    q[4] = T0[0]; q[5] = T0[1]; q[6] = T0[2];
    shade(T0, 0.88, T1); hot(T1, 0.45);
    if (q[10]) {
      // Hold at the tip, then chase the draining column with a gold return.
      const a = clamp((z - 1.07) / 0.93);
      q[0] = 1 - smooth(a);
      q[3] *= 6 * a * (1 - a) / 0.93;
      if (!RL.col) { T1[0] = 1; T1[1] = 0.69; T1[2] = 0.14; }
    }
    q[7] = T1[0]; q[8] = T1[1]; q[9] = T1[2];
  }
  out[0] = out[1] = out[2] = 0;
  const z = q[0];
  if (z < -0.05) return;                                   // not here yet
  // the fill below the ball; once the ball has gone over the top, it drains down in 0.6 s
  const top = q[1] <= 0 ? z : 1 - q[1] / 0.6;
  if (s < top) { const v = 0.3 + 0.3 * Math.exp((s - z) * (1 / 0.1)); out[0] = q[4] * v; out[1] = q[5] * v; out[2] = q[6] * v; }
  const dr = q[10] ? s - z : z - s, sm = q[3];
  if (dr > -0.03 && dr < sm + 0.03) {
    const dd = (dr < 0 ? -dr : dr > sm ? dr - sm : 0) * q[2];
    const h = Math.exp(-dd * dd * 0.7) * Math.sqrt(2 / (2 + sm * q[2]));
    out[0] += (q[7] - out[0]) * h; out[1] += (q[8] - out[1]) * h; out[2] += (q[9] - out[2]) * h;
  }
}

// ---------------------------------------------------------------- Snake
// Keeps V1's snake: up one stick and down the next along the line, 1.1 sticks a second, a new
// color each lap. New: its body is coiled round the pole, a coil every 15 cm, so from any side it
// reads as coiling. The coils stay where they are and the body slides through them, as a snake's
// body follows its head, so each LED lights once as the snake passes instead of flickering as coils
// go by. A hot head; the body deepens and thins toward the tail.
const SN = new Frame(16);
const SN_LEN = 0.7, SN_COIL = 14.5;                       // body length in sticks; strip turns a coil
export function snake(s, i, n, c, out) {
  const q = SN.q;
  if (SN.stale(c, n)) {
    const gn = c.gn > 1 ? c.gn : 1, idx = place(c), L = perTurn(c, n);
    const Y = c.t * 1.1 / gn;
    q[0] = idx; q[1] = gn; q[2] = idx & 1;
    q[3] = Y - Math.floor(Y); q[4] = Math.floor(Y);
    q[5] = 1 / L; q[6] = n / L;
    q[7] = 1.1 / 38;                                       // the head's run in a picture, in sticks
    for (let k = 0; k < 2; k++) {                          // this lap's color and the last one's
      if (SN.col) { T0[0] = SN.col[0]; T0[1] = SN.col[1]; T0[2] = SN.col[2]; }
      else { pal(AUTO_PALETTE, (q[4] - k) / 6 + 0.03, true, T0); equal(T0); }
      q[8 + k * 3] = T0[0]; q[9 + k * 3] = T0[1]; q[10 + k * 3] = T0[2];
    }
  }
  out[0] = out[1] = out[2] = 0;
  const coord = q[0] + (q[2] ? 1 - s : s);                 // along the path, in sticks
  let y = q[3] - coord / q[1];
  const back = y < 0 ? 1 : 0;                              // the head is a lap behind here
  y -= Math.floor(y);
  const d = y * q[1];                                      // how far behind the head, in sticks
  if (d > SN_LEN) return;
  const o = back ? 11 : 8;
  const sm = q[7];
  if (d < 0.02 + sm) {                                     // the head: a full ring, smeared, white hot
    const dd = (d > sm ? d - sm : 0) * q[6];
    const h = Math.exp(-dd * dd * 0.8) * Math.sqrt(1.5 / (1.5 + sm * q[6]));
    out[0] = q[o] * h; out[1] = q[o + 1] * h; out[2] = q[o + 2] * h;
    hot(out, 0.55 * h);
    if (d < sm) return;
  }
  // the body: a coil round the pole, still on the stick as the body slides along it
  const f = d / SN_LEN;
  const ca = frac(i * q[5] + s * q[6] / SN_COIL);
  const dc = ca < 0.5 ? ca : 1 - ca;                       // round the pole from the coil's line
  const hw = 0.29 - 0.1 * f;
  if (dc > hw) return;
  const v = (0.9 - 0.55 * f) * smooth((hw - dc) * (1 / 0.07)) * smooth((SN_LEN - d) * (1 / 0.05));
  T0[0] = q[o]; T0[1] = q[o + 1]; T0[2] = q[o + 2];
  shade(T0, 0.62 - 0.4 * f, T1);
  out[0] += T1[0] * v; out[1] += T1[1] * v; out[2] += T1[2] * v;
}

// ---------------------------------------------------------------- Ping Pong
// The first bounce carries the ball to the receiver, who serves back after two smaller hops. A launch
// to the top of the stick, three hops that keep 0.6 of their speed and so lose height, a moment's rest,
// then the next launch; the ball smeared by its speed; a ring flashes at the floor on each landing
// (never more than three a second), and a glow at the floor grows as the ball falls toward it.
const PP = new Frame(24);
// launch speeds in sticks a second (the first reaches the top), and how long each hop takes
const PP_V = [2.757, 1.654, 0.9925], PP_T = [1.3785, 0.827, 0.49625], PP_REST = 0.29825, PP_G = 4;
const PP_CYC = 3;                                         // the hops and the rest
export function pingpong(s, i, n, c, out) {
  const q = PP.q;
  if (PP.stale(c, n)) {
    const gn = c.gn > 1 ? c.gn : 1;
    const x = c.t * (c.reduced ? 0.66 : 1) / PP_CYC;
    let a = (x - Math.floor(x)) * PP_CYC, z = 0.035, vz = 0, since = a + PP_REST;
    const flight = smooth(a / PP_T[0]);
    const dx = (c.gx - ((Math.floor(x) & 1) ? 1 - flight : flight)) * (gn - 1);
    q[0] = smooth((Math.exp(-dx * dx * 1.6) - 0.25) * (1 / 0.35));
    for (let h = 0; h < 3; h++) {
      if (a < PP_T[h]) { z = 0.035 + PP_V[h] * a - 0.5 * PP_G * a * a; vz = PP_V[h] - PP_G * a; since = h ? a : a + PP_REST; break; }
      a -= PP_T[h]; since = a;                             // landed a seconds ago
    }
    q[1] = z; q[2] = (vz < 0 ? -vz : vz) / 38; q[3] = since; q[4] = n / perTurn(c, n);
    q[5] = vz < 0 ? 0.4 * smooth((0.3 - z) * (1 / 0.26)) : 0;   // the floor's glow as it falls
    if (PP.col) { T0[0] = PP.col[0]; T0[1] = PP.col[1]; T0[2] = PP.col[2]; }
    else { pal(AUTO_PALETTE, c.t * 0.03, true, T0); equal(T0); }
    q[6] = T0[0]; q[7] = T0[1]; q[8] = T0[2];
    T1[0] = T0[0]; T1[1] = T0[1]; T1[2] = T0[2]; hot(T1, 0.7); equal(T1);
    q[9] = T1[0]; q[10] = T1[1]; q[11] = T1[2];
  }
  out[0] = out[1] = out[2] = 0;
  const near = q[0];
  if (near <= 0) return;
  const tn = s * q[4];                                     // turns from the bottom
  if (tn < 3.5) {                                          // the floor: its glow, and a flash on landing
    const fl = 0.85 * Math.exp(-q[3] * (1 / 0.1)), gl = q[5];
    const e = smooth((3.5 - tn) * (1 / 1.5));
    const v = (gl > fl ? gl : fl) * e;
    out[0] = q[6] * v; out[1] = q[7] * v; out[2] = q[8] * v;
    if (fl > 0.05) hot(out, fl * 0.5 * e);
  }
  const dr = s - q[1], sm = q[2];                          // the ball, 7 cm across, smeared over its run
  const dd = dr < -sm ? -dr - sm : dr > sm ? dr - sm : 0;
  if (dd < 0.07) {
    const e = dd < 0.018 ? 0 : (dd - 0.018) * (1 / 0.022), k = Math.exp(-e * e);
    const h = 0.92 * k * Math.sqrt(0.06 / (0.06 + 2 * sm));
    if (h > 0.12) {                                        // its color, hot at the middle
      const w = dd < 0.012 ? 0.55 * (1 - dd / 0.012) : 0;
      const r = q[6] + (q[9] - q[6]) * w, g2 = q[7] + (q[10] - q[7]) * w, b = q[8] + (q[11] - q[8]) * w;
      out[0] += (r - out[0]) * h; out[1] += (g2 - out[1]) * h; out[2] += (b - out[2]) * h;
    }
  }
  out[0] *= near; out[1] *= near; out[2] *= near;
}

// ---------------------------------------------------------------- Celebrate
// The firework show of ten seconds from the Celebrate redraw (shells with fading trails, a gold
// willow, crackle and a finale; the stars fly along the stick, never round the pole, so every seat
// sees them all). New for V2: Auto colors at equal brightness, trails that end before they are
// faint, and the picture's light worked out in prep from 96 points along the stick, so a busy
// moment (the finale, a heart flash) runs a little lower instead of the supply turning it down.
const CB_N = 10, CB_L = 3, CB_B = 45, CB_CYCLE = 10, CB_CLIMB = 0.75, CB_GOLD = [1, 0.6, 0.16];
// reach, speed, sink, trail, life, glitter, hang
const CB_KINDS = [
  [0.34, 2.6, 0.035, 0.50, 1.9, 0.08, 0.5],   // a big round shell
  [0.15, 3.4, 0.030, 0.35, 1.1, 0.06, 0.2],   // a small one
  [0.27, 2.2, 0.050, 1.30, 2.9, 0.10, 0.2],   // a gold willow
  [0.24, 3.2, 0.030, 0.40, 1.0, 0.26, 1.3],   // crackle
  [0.48, 2.4, 0.030, 0.60, 2.1, 0.18, 0.8],   // the finale
  // Living Day's calm kinds (no white flash and no heart at the burst, and their glitter and heads
  // are ember, not white, so they have no blue of their own): Celebrate never uses them
  [0.30, 1.6, 0.030, 1.60, 4.0, 0.12, 1.0],   // 5: an evening willow, slow and long
  [0.07, 1.2, 0.008, 0.35, 9.0, 0.06, 2.0],   // 6: the lantern's embers, falling slowly
];
// the heart's level for each kind (Celebrate's kinds 1)
const CB_HEART = [1, 1, 1, 1, 1, 0, 0];
const CB_EMBER = [1, 0.45, 0];
// when it bursts, kind, layer, how high (from, span)
const CB_SHOW = [
  [1.0, 0, 0, 0.50, 0.16], [2.4, 1, 1, 0.22, 0.14], [4.1, 2, 0, 0.66, 0.12], [4.9, 1, 1, 0.24, 0.12],
  [5.6, 3, 2, 0.42, 0.20], [7.2, 1, 1, 0.68, 0.14], [7.85, 1, 0, 0.28, 0.16], [9.0, 4, 2, 0.50, 0.06],
];
const CB_ROLE = [0, 2, 1, 0, 2, 1, 0, 0];
const CB = new Frame(CB_L * CB_B + 2), CBC = [0, 0, 0], CBD = [0, 0, 0];
const cbCell = (i, n) => Math.floor(i / Math.max(1, Math.floor((2 * n + 519) / 1040)));
function cbMix(a, b, m, k, q, o) {
  for (let ch = 0; ch < 3; ch++) q[o + ch] = (a[ch] + (b[ch] - a[ch]) * m) * k;
}
function cbShell(c, w, seed, idx, b, col, col2, q, o) {
  const K = CB_KINDS[w[1]];
  const reach0 = K[0], speed = K[1], sink = K[2], trail = K[3], life = K[4], glitter = K[5], hang = K[6];
  const willow = w[1] === 2, calm = w[1] >= 5;
  const at = w[3] + w[4] * hash(seed, idx, 71);
  q[o + 2] = at;
  q[o + 8] = (b + 1) * 6;
  q[o + 9] = (seed * 7 + idx * 131) & 1023;
  if (b < 0) {                                             // the rocket and its tail
    const r = -b / CB_CLIMB, r0 = (0.18 - b) / CB_CLIMB;
    const p = at * (1 - r * r), p0 = r0 < 1 ? at * (1 - r0 * r0) : 0;
    const len = Math.max(0.02, p - p0);
    q[o + 3] = 1; q[o + 24] = p; q[o + 34] = 1 / len;
    q[o] = p - len; q[o + 1] = p + 0.005;
    cbMix(calm ? CB_EMBER : HOT, HOT, 0, 1, q, o + 12);          // its head and its tail
    cbMix(calm ? CB_EMBER : CB_GOLD, HOT, 0, 1, q, o + 15);
    return;
  }
  q[o + 3] = 2;
  const x = b / life, e = 1 - Math.exp(-speed * b);
  const b0 = b > trail ? b - trail : 0;
  const e0 = b0 > 0 ? 1 - Math.exp(-speed * b0) : 0;
  const g = sink * b * b, g0 = sink * b0 * b0;
  const lv = x < 1 ? (x < 0.25 ? 1 : (1 - x) / 0.75) : 0;
  let lo = at, hi = at;
  for (let j = 0; j < CB_N; j++) {
    const reach = ((j & 1) ? -1 : 1) * reach0 * (1 - 0.19 * (j >> 1) + 0.1 * (hash(seed, j, 72) - 0.5));
    const p = at + reach * e - g;
    let t = p - (at + reach * e0 - g0);
    if (t >= 0 && t < 0.012) t = 0.012;
    if (t < 0 && t > -0.012) t = -0.012;
    q[o + 24 + j] = p; q[o + 34 + j] = 1 / t;
    if (p < lo) lo = p; if (p > hi) hi = p;
    if (p - t < lo) lo = p - t; if (p - t > hi) hi = p - t;
  }
  const hx = b / 0.4, half = (0.1 + 0.2 * e) * reach0;    // the heart
  q[o + 4] = 1 / half;
  q[o + 5] = hx < 1 ? (1 - hx) * (1 - hx) * (c.reduced ? 0.5 : 1) * CB_HEART[w[1]] : 0;
  if (hx < 1) { if (at - half < lo) lo = at - half; if (at + half > hi) hi = at + half; }
  q[o + 6] = 1 / (reach0 * e + 0.02);
  const gx = b / (life + hang);
  q[o + 7] = gx < 1 ? glitter * (b < 0.25 ? b * 4 : 1) * (1 - gx) : 0;
  q[o + 10] = 1 - 0.5 * gx;
  q[o + 11] = reach0 * e * 1.05;
  q[o + 44] = x < 0.6 ? 1 : (1 - x) * 2.5;
  const hot = calm ? 0 : b < 0.35 ? 1 - b / 0.35 : 0;
  const ends = willow ? CB_GOLD : col, mid = willow ? HOT : col2;
  cbMix(mid, HOT, hot, (willow ? 0.42 : 0.58) * lv, q, o + 12);
  cbMix(ends, HOT, hot * 0.7, (willow ? 0.55 : 0.68) * lv, q, o + 15);
  cbMix(calm ? CB_EMBER : HOT, CB_GOLD, willow ? 0.7 : calm ? 0 : 0.15, 1, q, o + 18);
  cbMix(ends, calm ? CB_EMBER : HOT, 0.35 + 0.6 * hot, lv > 0 ? 0.35 + 0.65 * lv : 0, q, o + 21);
  const gm = at - g;
  q[o + 2] = gm;
  q[o] = Math.min(lo, gm - q[o + 11]) - 0.004; q[o + 1] = Math.max(hi, gm + q[o + 11]) + 0.004;
}
export function celebrate(s, i, n, c, out) {
  const q = CB.q;
  if (CB.stale(c, n)) cbFill(c, Infinity, CB.col, q, true);
  celebrateAt(s, cbCell(i, n), q, out, false);
}
// The show at c.t for this stick into q (CB_L * CB_B + 1 values), in the color col (at the light of
// full red) or the Auto palette (null); shells that would burst at or after `end` seconds are left
// out (none when end is undefined). Fits the picture to FIT and returns its light before the fit.
export function cbFill(c, end, col, q, grouped = false) {
  for (let l = 0; l < CB_L; l++) { q[CB_B * l] = 2; q[CB_B * l + 1] = -1; q[CB_B * l + 3] = 0; }
  const idx = place(c);
  const cf = Math.floor(c.t / CB_CYCLE), u = c.t - cf * CB_CYCLE;
  for (let k = 0; k < CB_SHOW.length; k++) {
    const w = CB_SHOW[k], finale = w[1] === 4;
    // Keep Living Day’s own cue timing. In standalone Celebrate, trade opening shells,
    // separate the willow and crackle, then light the whole group for the finale.
    let delay = finale ? 0 : 0.45 * (idx & 1);
    if (grouped && c.gn > 1 && !finale) {
      const side = (cf & 1) ? c.gn - 1 - idx : idx;
      if (c.gn === 2) {
        if ((k & 1) !== side) continue;
      } else {
        const lane = Math.min(2, Math.floor(3 * side / c.gn));
        const role = CB_ROLE[k];
        if (lane !== role) continue;
      }
      delay = 0.08 * c.gx;
    }
    let b = u - w[0] - delay, cyc = cf;
    if (finale && u < 5) { if (cf < 1) continue; b += CB_CYCLE; cyc--; }   // the finale runs on into the next round
    if (cyc * CB_CYCLE + w[0] >= end) continue;          // a short show (Living Day's) stops here
    if (!(b > -CB_CLIMB && b < CB_KINDS[w[1]][4] + CB_KINDS[w[1]][6])) continue;
    const seed = cyc * CB_SHOW.length + k;
    const x = frac(0.17 * (seed & 1023) + 0.31 * idx);
    if (col) {
      CBC[0] = col[0]; CBC[1] = col[1]; CBC[2] = col[2];
      cbMix(CBC, HOT, 0.45, 1, CBD, 0);
    } else {
      pal(AUTO_PALETTE, x, true, CBC); equal(CBC);
      pal(AUTO_PALETTE, x + 0.3, true, CBD); equal(CBD);
    }
    cbShell(c, w, seed, idx, b, CBC, CBD, q, CB_B * w[2]);
  }
  const load = cbLoad(q);
  q[CB_L * CB_B] = fit(load);
  return load;
}
// The picture's light at full level: the trails and hearts from 128 points along the stick, and
// what is too narrow to sample (rocket heads, star heads, glitter) added up from their sizes and colors.
export function cbLoad(q) {
  const L = CB_L * CB_B;
  q[L] = 1;
  let load = 0;
  for (let j = 0; j < 128; j++) { celebrateAt((j + 0.5) / 128, 0, q, T2, true); load += light(T2); }
  load /= 128;
  for (let l = 0; l < CB_L; l++) {
    const o = CB_B * l;
    if (q[o + 3] < 0.5) continue;
    if (q[o + 3] < 1.5) { load += 0.009 * (q[o + 12] * q[o + 12] + q[o + 13] * q[o + 13] + q[o + 14] * q[o + 14]); continue; }
    const tk = Math.floor(q[o + 8] * 2.5);
    const lh = q[o + 21] * q[o + 21] + q[o + 22] * q[o + 22] + q[o + 23] * q[o + 23];
    for (let j = 0; j < CB_N; j++) {
      const pj = q[o + 24 + j];
      if (pj > 0 && pj < 1 && hash(j, tk, 94) < q[o + 44]) load += 0.005 * lh;
    }
    if (q[o + 7] > 0) {
      const lg = q[o + 18] * q[o + 18] + q[o + 19] * q[o + 19] + q[o + 20] * q[o + 20];
      const span = 2 * q[o + 11] < 1 ? 2 * q[o + 11] : 1;
      load += span * q[o + 7] * 0.233 * q[o + 10] * q[o + 10] * lg;
    }
  }
  return load;
}
// One LED of the show; part: the trails and hearts only, for the light worked out in prep.
export function celebrateAt(s, cell, q, out, part) {
  out[0] = out[1] = out[2] = 0;
  for (let l = 0; l < CB_L; l++) {
    const o = CB_B * l;
    if (s < q[o] || s > q[o + 1]) continue;
    let r0 = 0, r1 = 0, r2 = 0;
    if (q[o + 3] < 1.5) {                                  // the rocket: a white head, a gold tail that sputters
      const back = q[o + 24] - s;
      if (back < 0.004) { if (part) continue; r0 = q[o + 12]; r1 = q[o + 13]; r2 = q[o + 14]; }
      else {
        let v = 1 - back * q[o + 34];
        v = v * v * (part ? 0.65 : 0.4 + 0.5 * hash(cell, Math.floor(q[o + 8] * 3), 91));
        r0 = q[o + 15] * v; r1 = q[o + 16] * v; r2 = q[o + 17] * v;
      }
    } else {
      let m = 0, hd = false;                               // the brightest trail here, and a star's head
      for (let j = s >= q[o + 2] ? 0 : 1; j < CB_N; j += 2) {
        const d = q[o + 24 + j] - s;
        if (!part && d < 0.0025 && d > -0.0025 && hash(j, Math.floor(q[o + 8] * 2.5), 94) < q[o + 44]) hd = true;
        const v = 1 - d * q[o + 34 + j];
        if (v <= 1 && v > m) m = v;
      }
      m *= 0.15 + 0.85 * m;
      const dist = s > q[o + 2] ? s - q[o + 2] : q[o + 2] - s;
      if (m > 0) {
        const w = dist * q[o + 6] < 1 ? dist * q[o + 6] : 1;
        r0 = (q[o + 12] + (q[o + 15] - q[o + 12]) * w) * m;
        r1 = (q[o + 13] + (q[o + 16] - q[o + 13]) * w) * m;
        r2 = (q[o + 14] + (q[o + 17] - q[o + 14]) * w) * m;
      }
      if (hd) { if (q[o + 21] > r0) r0 = q[o + 21]; if (q[o + 22] > r1) r1 = q[o + 22]; if (q[o + 23] > r2) r2 = q[o + 23]; }
      if (q[o + 5] > 0) {                                  // the heart
        let v = 1 - dist * q[o + 4];
        if (v > 0) { v = v * (2 - v) * q[o + 5]; r0 += HOT[0] * v; r1 += HOT[1] * v; r2 += HOT[2] * v; }
      }
      if (!part && q[o + 7] > 0 && dist < q[o + 11]) {     // glitter: a dot comes on at once and fades
        const y = q[o + 8] + ((cell * 79 + q[o + 9]) & 127) / 128, yf = Math.floor(y);
        if (hash(cell, q[o + 9] + 5 * yf, 93) < q[o + 7]) {
          let v = 1 - (y - yf);
          v *= (0.3 + 0.7 * v) * q[o + 10];
          if (q[o + 18] * v > r0) r0 = q[o + 18] * v; if (q[o + 19] * v > r1) r1 = q[o + 19] * v;
          if (q[o + 20] * v > r2) r2 = q[o + 20] * v;
        }
      }
    }
    // too faint to keep its color: left out, so trails and stars end cleanly
    const mx = r0 > r1 ? (r0 > r2 ? r0 : r2) : (r1 > r2 ? r1 : r2);
    if (mx < 0.2) continue;
    if (r0 > out[0]) out[0] = r0; if (r1 > out[1]) out[1] = r1; if (r2 > out[2]) out[2] = r2;
  }
  const f = q[CB_L * CB_B];
  for (let ch = 0; ch < 3; ch++) out[ch] = (out[ch] > 1 ? 1 : out[ch]) * f;
}

// ---------------------------------------------------------------- Living Day
// The stick is your sky, and it follows your day, not the astronomical one: the sun rises at your
// wake time, stands highest in the early afternoon and sets four hours before your bedtime; the
// evening glow sinks to the floor and becomes an ember that breathes slowly and goes out at
// bedtime. The day is drawn in saturated bands over a dark stick (a warm horizon, the sun in its
// halo inside a band of cool sky, a deep blue cap overhead) that grow, shrink and change places.
// Half an hour before waking a rose thread opens above the floor. At wake a single sun
// clears that horizon. The rest of the wall catches its reflections and lit cloud edges.
// the sky is fullest an hour or two after waking and then narrows hour by hour, so the day tones
// down by lighting less of the stick, never by dimming into the LED's lowest steps. From about
// three hours before bed (a little after sunset) there is no blue light. Clouds cross the sun now and then, a moment later
// on each stick along the line, by a weather the date picks; each hour a swell of light rises into
// the sun (into the afterglow in the evening); at dusk warm stars come out, a shooting star now
// and then, and sparks rise off the afterglow. A celebration (the celebrate command) is played
// inside it in a form that fits the hour: fireworks in the goal's color by day, slow gold willows
// in the evening, one lantern at wind-down; one sent at night is kept for the morning.
// Times are in minutes after the wake time W (c.wake, default 7:00); the bedtime B is c.bed
// (default 22:30). Without the time of day: the late morning.
const LD_GOLD = equal([1, 0.5, 0.06]), LD_AMBER = equal([1, 0.32, 0]);
const LD_CYAN = equal([0, 0.7, 1]), LD_STAR = equal([1, 0.62, 0]);
// the warm ramp, 0 to 1: ember, red-orange, amber, gold; all red with a little green, so they blend cleanly
const LD_WARM = new Float32Array([1, 0.05, 0, 1, 0.14, 0, 1, 0.32, 0, 1, 0.5, 0.06]);
for (let k = 0; k < 12; k += 3) equal(LD_WARM.subarray(k, k + 3));
// the cap overhead, 0 to 1: deep blue, violet, crimson
const LD_CAP = new Float32Array([0, 0.4, 1, 0.4, 0, 0.6, 0.9, 0, 0.15]);
for (let k = 0; k < 9; k += 3) equal(LD_CAP.subarray(k, k + 3));
// the sun by its height: red-orange low, then amber, gold, and the hot white-gold of the day
const LD_SUNP = new Float32Array([1, 0.14, 0, 1, 0.32, 0, 1, 0.5, 0.06, 1, 0.8, 0.55]);
for (let k = 0; k < 12; k += 3) equal(LD_SUNP.subarray(k, k + 3));
const LD_EDGE = 0.012;                     // the soft edge of a band, of the stick
const LD_STARS = 7, LD_MOTES = 4, LD_MOTE = 1 / 0.007;
// celebration forms: 1 the day's fireworks, 2 evening willows, 3 the lantern, +4 an echo (the same
// goal again within 16 h: one shell), 8 the morning's show of a goal kept from the night
export const LD_DAY = 1, LD_EVENING = 2, LD_LANTERN = 3, LD_ECHO = 4, LD_MORNING = 8;
export const LD_LEN = [0, 32, 30, 17, 0, 5, 9, 6, 13];
export const ldLength = (form) => (form >= 1 && form <= 8 ? LD_LEN[form] : 0);
// evening willows: when they burst, kind, layer, how high (from, span)
const LD_WILLOWS = [[1.0, 5, 0, 0.5, 0.15], [9.5, 5, 1, 0.42, 0.14], [18, 5, 2, 0.56, 0.12]];

// The times of the day for wake W and bedtime B (minutes after midnight): the length of the day D
// (W to B), sunset S, the start of the wind-down. All in minutes after W.
export function ldTimes(c, out = [0, 0, 0, 0]) {
  const W = c.wake >= 0 && c.wake < 1440 ? c.wake : 420, B = c.bed >= 0 && c.bed < 1440 ? c.bed : 1350;
  let D = B - W; if (D < 0) D += 1440;
  if (D < 360) D = 360;                                   // at least six hours of day
  out[0] = W; out[1] = D;
  out[2] = Math.min(D - 150, Math.max(D * 0.5, D - 240));  // sunset
  if (c.day >= 0 && hashU(c.day, 0, 901) % 5 === 4) out[2] -= 30;   // a day of the long golden hour
  out[3] = D - 90;                                         // the wind-down
  return out;
}
// Minutes after the wake time for the time of day w: -30..0 is the dawn, D..1410 the night.
export function ldRel(w, W) { let x = w - W; if (x < 0) x += 1440; if (x >= 1410) x -= 1440; return x; }

// How loud anything drawn over Living Day may be at the time of day (cues, the app's buttons):
// 1 by day, less at dusk and in the evening, 0.3 at wind-down, 0 at night.
export function ldLoud(c) {
  if (!(c.wall >= 0 && c.wall < 1440)) return 1;
  const T = ldTimes(c, LDT), x = ldRel(c.wall, T[0]);
  if (x < 0 || x >= T[1]) return 0;
  if (x >= T[3]) return 0.3;
  if (x >= T[2] + 30) return 0.45;
  if (x >= T[2] - 60) return 0.6;
  return 1;
}
// The form a celebration takes now; again: the same goal was celebrated in the last 16 hours.
// 0: kept for the morning.
export function ldForm(c, again) {
  const e = again ? LD_ECHO : 0;
  if (!(c.wall >= 0 && c.wall < 1440)) return LD_EVENING + e;
  const T = ldTimes(c, LDT), x = ldRel(c.wall, T[0]);
  if (x < 0 || x >= T[1] - 1) return 0;               // the last minute too: none is cut off at bedtime
  if (x >= T[3]) return LD_LANTERN + e;
  if (x >= T[2] - 60) return LD_EVENING + e;
  return LD_DAY + e;
}

// Key frames: rows of [x, values...]; the values at x, eased between rows, into out. A row placed
// before the one above it (a short day) is taken as at that row's place.
function ldKey(K, x, out) {
  const m = out.length;
  let ax = K[0][0];
  if (x <= ax) { for (let j = 0; j < m; j++) out[j] = K[0][j + 1]; return out; }
  for (let r = 1; r < K.length; r++) {
    const bx = K[r][0] > ax ? K[r][0] : ax;
    if (x < bx) {
      const a = K[r - 1], b = K[r], f = smooth((x - ax) / (bx - ax));
      for (let j = 0; j < m; j++) out[j] = a[j + 1] + (b[j + 1] - a[j + 1]) * f;
      return out;
    }
    ax = bx;
  }
  const z = K[K.length - 1];
  for (let j = 0; j < m; j++) out[j] = z[j + 1];
  return out;
}
// A band from a to b (a < b) with soft edges: 1 inside, 0 outside, over LD_EDGE at each end.
function ldBand(s, a, b) {
  if (b - a < 0.004) return 0;
  return smooth((s - a) / LD_EDGE + 0.5) * smooth((b - s) / LD_EDGE + 0.5);
}

// First Light shares one sunrise across the wall. All distances are fractions of
// height. A single stick carries both the disk and the rippling strip below it.
const LD_HORIZON = 0.143;
function ldSunHeight(x, sunset, elevation) {
  if (x < 0.0) return LD_HORIZON + x * 0.008;
  if (x <= 30.0) return LD_HORIZON + 0.012 * x - 0.00011 * x * x;
  const noon = sunset * 0.5;
  if (x >= noon) return LD_HORIZON + 0.577 * elevation;
  // Join the study's last frame (0.404) to the midday maximum, easing
  // to rest. Cap the first tangent so even an extended day climbs monotonically.
  const u = (x - 30.0) / (noon - 30.0);
  const slope = Math.min(0.0054 * (noon - 30.0), 0.948);
  return 0.404 + 0.316 * smooth(u) + slope * u * (1.0 - u) * (1.0 - u);
}
// Gaussian profile without exp() in the inner loop. Drop the tails below 0.0002.
function ldBell(d, w) {
  if (Math.abs(d) >= 3.0 * w) return 0.0;
  const a = d / w;
  let v = 1.0 - a * a * (1.0 / 128.0);
  v *= v; v *= v; v *= v; v *= v; v *= v; v *= v; v *= v;
  return v;
}
function ldFirstLight(m, pos, disk, sun, dayMix, keep, gr, gg, gb) {
  const rise = smooth((m + 26.0) / 29.0), meet = smooth((m + 6.0) / 9.0);
  const top = 0.18 + 0.85 * smooth((m + 26.0) / 45.0);
  const radius = 0.022 + 0.008 * smooth((m + 1.0) / 11.0);
  const opening = disk ? smooth((m + 7.0) / 5.0) : 0.0;
  const level = (disk ? 0.89 : 1.0) * (1.0 - dayMix) * keep;
  const warmth = smooth((m + 19.0) / 27.0), blue = smooth((m + 3.0) / 26.0);
  const pale = smooth((m + 4.0) / 18.0), lit = smooth((m + 6.0) / 29.0);
  const violet = smooth((m + 12.0) / 29.0);
  const gold = [1.0, 0.65, 0.13], rose = [1.0, 0.19, 0.37];
  const warm = [1.0, 0.18 + 0.47 * warmth, 0.06 + 0.07 * warmth];
  const glow = [1.0, 0.39 + 0.43 * pale, 0.045 + 0.325 * pale];
  const opal = [1.0, 0.19 + 0.63 * lit, 0.37];
  const sky = [0.26 - 0.16 * blue, 0.18 + 0.35 * blue, 0.96 + 0.04 * blue];
  const dusk = [0.65, 0.16, 1.0];
  const tint = [0, 0, 0];
  lerp3(tint, dusk, sky, violet);
  const cloud = [
    0.335 + 0.043 * Math.sin(m * 0.135 - 0.8 * pos) + 0.0025 * m,
    0.54 + 0.066 * Math.cos(m * 0.14 - 0.9 * pos) + 0.0023 * m,
    0.778 + 0.033 * Math.sin(m * 0.161 - 0.7 * pos)
  ];
  const widths = [0.033, 0.021, 0.04];
  const shade = [], shine = [];
  for (let k = 0; k < 3; k++) {
    shade[k] = smooth((m + 20.0 - 6.0 * k) / 12.0);
    shine[k] = shade[k] * (0.84 + 0.16 * Math.cos(0.36 * m - k - 0.91 * pos));
  }
  const reflection = sun + 0.128 + 0.021 * Math.cos(m * 0.26);
  const gleam = pos * meet * (0.27 + 0.10 * Math.cos(m * 0.47));
  const exposure = smooth((m + 30.0) / 10.0);
  const haze = 0.33 * smooth((m + 30.0) / 12.0);
  const gild = 0.64 * smooth((m + 24.0) / 20.0);
  // A narrow rose edge carries the earliest light above the low-step cutoff.
  const thread = 0.31 * smooth((m + 30.0) / 0.5) * (1.0 - smooth((m + 15.0) / 8.0));
  const rim = smooth((m + 14.0) / 15.0) * (0.34 - 0.13 * pos);
  const floorLight = smooth((m + 17.0) / 17.0) * (0.12 + 0.09 * rise);
  const water = smooth((m + 7.0) / 11.0) * (0.59 + 0.32 * pos);
  const cap = 0.22 * smooth((m + 11.0) / 16.0);
  const channels = [gr, gg, gb];
  let load = 0.0;
  for (let j = 0; j <= GN; j++) {
    const y = j / GN, d = y - LD_HORIZON, dist = sun - y;
    const above = smooth((d + 0.003) / 0.005);
    const height = smooth((top + 0.08 - y) * 10.0);
    const blush = haze * ldBell(d, 0.023 + 0.107 * rise);
    const edge = ldBell(d, 0.007 + 0.004 * meet);
    const air = 0.22 * rise * height * above * (0.45 + 0.55 * smooth((y - 0.32) / 0.68))
                    * (1.0 - 0.31 * ldBell(y - 0.76, 0.09));
    const halo = rim * above * ldBell(dist, 0.088 + 0.08 * meet);
    const core = opening * above * smooth((radius + 0.009 - Math.abs(dist)) / 0.017)
                     * (0.82 + 0.08 * ldBell(dist, 0.012));
    const back = floorLight * smooth((0.72 - y) / 0.62);
    const wave = d < 0.002 ? 0.5 + 0.5 * Math.cos(85.0 * d - 0.8 * m + 0.52 * pos) : 0.0;
    const ripples = (0.12 * rise + water * wave * wave * wave) * smooth((d + 0.152) / 0.142) * (1.0 - above);
    const high = cap * ldBell(y - 0.949, 0.064);
    let bank = 0.0, lining = 0.0;
    for (let k = 0; k < 3; k++) {
      const delta = y - cloud[k];
      bank += ldBell(delta, widths[k]) * shade[k];
      lining += ldBell(delta + widths[k] * 0.7, 0.008) * shine[k];
    }
    lining *= (0.71 + 0.29 * ldBell(dist, 0.35)) * (0.42 + 0.12 * pos);
    const glint = gleam * ldBell(y - reflection, 0.014);
    for (let ch = 0; ch < 3; ch++) {
      const base = warm[ch] * (blush + gild * edge + halo + ripples) + tint[ch] * air + rose[ch] * back + sky[ch] * high;
      const body = Math.max(0.57 * base, core * glow[ch]) * (1.0 - 0.75 * bank);
      const dawn = Math.min(1.0, Math.max(thread * edge * rose[ch], exposure * (body + opal[ch] * lining + gold[ch] * glint)));
      const old = dayMix > 0.0 ? channels[ch][j] : 0.0;
      const value = old * dayMix + dawn * level;
      channels[ch][j] = value;
      load += value * value;
    }
  }
  return load;
}

const LDT = [0, 0, 0, 0], LDK = [0, 0, 0, 0], LDZ = [0, 0, 0], LDH = [0, 0];
const LDA = [0, 0, 0], LDB = [0, 0, 0];
// q: 0 lit, 1 sun height, 2 core half, 3 core level, 4 hot spot place round the pole (0..1),
// 5 hot spot strength, 6..8 core color, 9 chime place, 10 chime level, 11..13 chime color,
// 14 glint, 15 the fit, 16 stars' level, 17 shooting star place, 18 its level, 19 spark place,
// 20 spark level, 21 lantern place, 22 lantern level, 23 shells on, 24 the lowest place stars sit,
// 30.. stars: LED place (0..1) and level, two each; 48.. motes: place and level, two each;
// 56..58 the motes' color, 59 and 60 the lowest and highest place a mote lights, 61 daylight disk opacity
const LD = new Frame(64, 3), LDS = new Float64Array(CB_L * CB_B + 2), LDC = { t: 0, k: 0, gx: 0, gn: 1, color: null, reduced: false };
export function livingday(s, i, n, c, out) {
  const q = LD.q, gr = LD.g[0], gg = LD.g[1], gb = LD.g[2];
  const cc = c.celCol, k = LD.key;
  if (LD.stale(c, n) || k[13] !== c.wake || k[14] !== c.bed || k[15] !== c.cel || k[16] !== c.celForm || k[17] !== c.day ||
      k[18] !== (cc ? cc[0] : -1) || k[19] !== (cc ? cc[1] : -1) || k[20] !== (cc ? cc[2] : -1) || k[21] !== (c.tick >= 0 ? c.tick : -1)) {
    k[21] = c.tick >= 0 ? c.tick : -1;
    k[13] = c.wake; k[14] = c.bed; k[15] = c.cel; k[16] = c.celForm; k[17] = c.day;
    k[18] = cc ? cc[0] : -1; k[19] = cc ? cc[1] : -1; k[20] = cc ? cc[2] : -1;
    ldPrep(c, n, q, gr, gg, gb);
  }
  if (!q[0]) { out[0] = out[1] = out[2] = 0; return; }
  // the sky, the bands and the halo from the grid
  out[0] = grid(gr, s); out[1] = grid(gg, s); out[2] = grid(gb, s);
  // the sun's core, finer than the grid, with a hot spot that goes round the pole
  const d = s - q[1];
  if (q[3] > 0 && d < q[2] && d > -q[2]) {
    const r = d / q[2], body = 1 - r * r;
    let u = frac(i / perTurn(c, n) - q[4]); u = u < 0.5 ? u : 1 - u;          // 0..0.5 from the spot
    const spot = u < 0.3 ? 1 - u / 0.3 : 0;
    const v = q[3] * (0.72 + 0.28 * body) * (1 + q[5] * spot * spot);
    const e = q[61] * smooth((q[2] - Math.abs(d)) / 0.006);
    LDB[0] = q[6] * v; LDB[1] = q[7] * v; LDB[2] = q[8] * v;
    if (q[14] > 0) hot(LDB, q[14] * body);
    lerp3(out, out, LDB, e);
  }
  // the hour's swell: added
  if (q[10] > 0) {
    const e = (s - q[9]) / 0.06;
    if (e > -1 && e < 1) { const u = 1 - e * e; add(out, q.subarray(11, 14), q[10] * u * u); }
  }
  // stars: single LEDs, so from the side a star blinks out as the pole turns, as stars do
  if (q[16] > 0 && s > q[24]) {
    for (let k = 0; k < LD_STARS; k++) {
      const o = 30 + 2 * k;
      if (q[o + 1] > 0 && i === Math.floor(q[o] * n)) { set(out, LD_STAR, q[o + 1] * q[16]); break; }
    }
  }
  // the shooting star, a spark off the afterglow and the lantern: rings of light
  if (q[18] > 0) { const e = (s - q[17]) / 0.012; if (e > -1 && e < 4) { const v = q[18] * (e < 0 ? 1 + e : 1 - e / 4); set(out, LD_STAR, Math.max(v, out[0])); } }
  if (q[20] > 0) { const e = (s - q[19]) / 0.008; if (e > -1 && e < 1) set(out, LD_AMBER, q[20] * (1 - e * e)); }
  // motes of light rising through the day's sky, each with a short tail below it
  if (s > q[59] && s < q[60]) for (let j = 0; j < LD_MOTES; j++) {
    const o = 48 + 2 * j;
    if (q[o + 1] > 0) {
      const e = (s - q[o]) * LD_MOTE;
      if (e > -3 && e < 1) {
        const v = q[o + 1] * (e < 0 ? 1 + e / 3 : 1 - e * e);
        if (v > out[0] && v > out[1] && v > out[2]) { out[0] = q[56] * v; out[1] = q[57] * v; out[2] = q[58] * v; }
      }
    }
  }
  if (q[22] > 0) { const e = (s - q[21]) / 0.014; if (e > -1 && e < 1) { const v = q[22] * (1 - e * e); if (v > out[0]) set(out, LD_AMBER, v); } }
  // a celebration
  if (q[23]) {
    celebrateAt(s, cbCell(i, n), LDS, LDA, false);
    if (LDA[0] + LDA[1] + LDA[2] > 0) { out[0] = Math.max(out[0], LDA[0]); out[1] = Math.max(out[1], LDA[1]); out[2] = Math.max(out[2], LDA[2]); }
  }
  // the light of the sky is fitted to the budget in prep; nothing is left in the LED's lowest steps
  const f = q[15];
  out[0] *= f; out[1] *= f; out[2] *= f;
  const mx = out[0] > out[1] ? (out[0] > out[2] ? out[0] : out[2]) : (out[1] > out[2] ? out[1] : out[2]);
  if (mx < 0.2) { out[0] = out[1] = out[2] = 0; return; }
  if (out[0] > 1) out[0] = 1; if (out[1] > 1) out[1] = 1; if (out[2] > 1) out[2] = 1;
}

function ldPrep(c, n, q, gr, gg, gb) {
  const known = c.wall >= 0 && c.wall < 1440;
  const T = ldTimes(c, LDT), W = T[0], D = T[1], S0 = T[2], WD = T[3];
  const x = known ? ldRel(c.wall, W) : 240;
  q[0] = x >= -30 && x < D ? 1 : 0;
  q[23] = 0;
  if (!q[0]) return;
  // the motion's own seconds: from the dawn, so they run on without a jump through the whole day
  const tau = known ? (x + 30) * 60 : wrap(c.t, 86400);
  const idx = place(c);
  // the quick motion's seconds: the sticks' shared clock, wrapped at 4096 s (every quick motion
  // repeats within that), so it is exact however long the day has run
  const tm = c.tick >= 0 ? c.tick : wrap(c.t, 4096);
  // the weather: 0 clear, 1 broken clouds, 2 soft, 3 windy, 4 a long golden hour
  const wx = c.day >= 0 ? hashU(c.day, 0, 901) % 5 : 0;
  const S = S0;                                       // ldTimes moved it for the golden hour
  // a celebration: how far the sky gives way to it
  const form = c.celForm | 0, cel = c.cel, len = ldLength(form);
  const on = form > 0 && cel >= 0 && cel < len;
  const big = on && (form === LD_DAY || form === LD_MORNING);
  const duck = big ? smooth(cel / 1.5) * (1 - smooth((cel - (len - 2.5)) / 2)) : 0;
  const keep = 1 - 0.9 * duck;

  // how lively the hour is: the most from waking through the morning, less by day, little in the
  // evening, still for the night; and how much of it is the morning's quick motion
  const act = ldKey([[-30, 0.2], [-5, 0.45], [0, 1], [45, 1], [120, 0.75], [240, 0.6], [S - 120, 0.5], [S - 45, 0.3], [S + 10, 0.16], [WD, 0.08], [WD + 30, 0]], x, LDH)[0];
  const morn = ldKey([[-30, 0], [-5, 0.3], [0, 1], [60, 1], [150, 0.4], [300, 0.15], [S - 60, 0]], x, LDH)[0];
  // the warm band at the floor: height, the ramp's place at the floor and at the top, level
  const warm = ldKey([
    [-30, 0.02, 0.10, 0.00, 0.45], [-15, 0.10, 0.35, 0.05, 0.46], [0, 0.22, 0.72, 0.28, 0.48],
    [30, 0.10, 0.92, 0.70, 0.43], [75, 0.03, 1, 0.9, 0.42], [S - 75, 0.03, 1, 0.9, 0.42],
    [S - 20, 0.13, 0.85, 0.35, 0.46], [S + 30, 0.15, 0.66, 0.22, 0.47], [WD, 0.09, 0.55, 0.18, 0.47],
    [WD + 60, 0.05, 0.45, 0.05, 0.46], [D - 10, 0.025, 0.35, 0, 0.45], [D, 0, 0.3, 0, 0.45]], x, LDK);
  // the cool band above it by day, and the cap overhead (its place on the blue-violet-crimson ramp)
  // the morning sky is the day's fullest (the light that wakes you), then the sky narrows hour by hour
  const cool = ldKey([[0, 0], [15, 0.09], [45, 0.16], [100, 0.145], [200, 0.09], [320, 0.065], [S - 90, 0.045], [S - 40, 0]], x, LDH)[0] * keep;
  ldKey([[0, 0, 0], [20, 0.06, 0], [45, 0.11, 0], [110, 0.09, 0], [300, 0.065, 0], [S - 90, 0.045, 0], [S - 30, 0.07, 0.55], [S + 20, 0.03, 0.8], [S + 35, 0, 0.85]], x, LDZ);
  const capH = LDZ[0] * keep, capZ = LDZ[1];
  // breathing at wind-down: 8 breaths a minute easing to 6 over the first half hour, faint at first,
  // full in the last half hour; in for 40 % of a breath, out for 60 %
  let breath = 0;
  if (x >= WD) {
    const u = x - WD;
    const cyc = u < 30 ? 8 * u - u * u / 30 : 210 + 6 * (u - 30);
    const p = cyc - Math.floor(cyc);
    const b = p < 0.4 ? smooth(p / 0.4) : 1 - smooth((p - 0.4) / 0.6);
    breath = b * (0.35 + 0.65 * smooth((x - (D - 30)) / 10));
  }
  const Hw = LDK[0] * (1 + 0.2 * breath) * keep, wLev = LDK[3];   // the breath moves the ember's height, not its level
  const wa = LDK[1], wb = LDK[2];
  const coolLev = (0.47 - 0.07 * smooth((x - 60) / 180)) * smooth(cool / 0.04);   // a thin band fades, not just narrows

  // the sun: up from W to S, highest halfway, at 0.72 of the stick
  const el = x > 0 && x < S ? Math.sin(Math.PI * x / S) : 0;
  const sunOn = x > -2 && x < S + 4;
  const h = ldSunHeight(x, S, el);
  const pos = c.gn > 1 ? idx / (c.gn - 1) : 0;
  const dayMix = smooth((x - 30) / 32);
  const dusk = smooth((x - S + 38) / 30) * (1 - smooth((x - S) / (10 + 16 * pos)));
  const setting = 1 - smooth((x - S + 5) / 9);
  q[61] = dayMix * setting;
  const soft = wx === 2;
  let Rc = (0.024 + 0.014 * el) * (soft ? 1.4 : 1) * (1 - 0.6 * duck);
  let core = sunOn ? (soft ? 0.5 : 0.62) + 0.08 * (1 - smooth((x - 60) / 120)) : 0;
  let Rh = Rc + ldKey([[0, 0.04], [30, 0.10], [100, 0.10], [260, 0.075], [S - 60, 0.055], [S, 0.04]], x, LDH)[0] * keep;
  let halo = soft ? 0.40 : 0.45;
  { const y = Math.pow(el, 0.6), K = 4, z = y * (K - 1), j = Math.min(K - 2, Math.floor(z)), f = z - j;
    for (let ch = 0; ch < 3; ch++) LDA[ch] = LD_SUNP[j * 3 + ch] + (LD_SUNP[j * 3 + 3 + ch] - LD_SUNP[j * 3 + ch]) * f; }
  // clouds cross the sun: passes a slot each, a moment later on each stick along the line
  let cover = 0, lining = 0;
  if (sunOn && x > 20 && x < S - 30) {
    const per = [3600, 720, 1800, 515, 1200][wx];
    const t1 = tau - 4 * idx, sl = Math.floor(t1 / per), ph = t1 - sl * per;
    const dur = wx === 3 ? 18 + 12 * hash(sl, 3, 903) : 30 + 30 * hash(sl, 3, 903);
    const st = (per - dur - 12) * hash(sl, 4, 904);
    const a = ph - st;
    if (a > 0 && a < dur) {
      cover = smooth(a / 6) * (1 - smooth((a - dur + 6) / 6));
      lining = cover;
    }
  }
  core *= 1 - 0.5 * cover;
  halo *= (1 - 0.25 * cover) * setting;
  const silver = lining * smooth((x - 0.5 * S) / 35);
  // a glint off the sun, at most three an hour
  let glint = 0;
  if (sunOn && x > 30 && x < S - 60) {
    const sl = Math.floor(tau / 1200), at = 60 + 1080 * hash(sl, 5, 905), a = tau - at - sl * 1200;
    if (hashU(sl, 6, 906) < chance(0.7) && a > 0 && a < 0.6 && cover < 0.1) glint = 0.6 * (1 - a / 0.6);
  }

  // the grid: each band its own color, the brightest one wins (blends of far hues are muddy)
  // light climbs through the bands: slow swells always, quicker ones on top in the morning; rays
  // leave the sun through its halo. Crests are added, so no LED falls into its lowest steps.
  const upW = wrap(tm * 0.75), up1 = wrap(tm * 0.5), up2 = wrap(tm * 1.75), rayT = tm * 0.375;
  const Aw = 0.12 + 0.45 * act, As = 0.6 * act, Ar = 0.5 * act;
  let load = 0;
  for (let j = 0; dayMix > 0 && j <= GN; j++) {
    const z = j / GN;
    let best = 0, r = 0, g = 0, b = 0;
    // the sun stands in front of the cool band: none of it shows through the halo
    const dd = Math.abs(z - h), eh = sunOn && dd < Rh + LD_EDGE ? ldBand(dd, -1, Rh) : 0;
    // warm band
    let ew = 0;
    if (Hw > 0.004 && z < Hw + LD_EDGE) {
      const e = ew = ldBand(z, -1, Hw);
      if (e > 0) {
        const y = z / Hw;
        const pos = wa + (wb - wa) * (y > 1 ? 1 : y);
        pal4(LD_WARM, pos, LDB);
        const m = wnoise(c.k * 2.3, z * 7 - upW, 64);
        const fl = 1 + Aw * (1.5 * m * m - 0.42);
        const v = wLev * fl * (0.85 + 0.15 * (1 - y)) * e;
        if (v > best) { best = v; r = LDB[0] * v; g = LDB[1] * v; b = LDB[2] * v; }
      }
    }
    // the sky's swells, for the cool band and the cap
    let sky = 1;
    if (As > 0 && ((cool > 0.004 && sunOn) || capH > 0.004)) {
      let m = wnoise(c.k * 1.7 + 11, z * 5 - up1, 64);
      if (morn > 0) m += (wnoise(c.k * 1.7 + 18.3, z * 9 - up2, 64) - m) * 0.5 * morn;
      sky = 1 + As * (1.6 * m * m - 0.45);
    }
    // the cool sky round the sun, half above the halo and half below it
    if (cool > 0.004 && sunOn) {
      const hc = 0.5 * cool, e = Math.max(ldBand(z, h + Rh, h + Rh + hc), ldBand(z, h - Rh - hc, h - Rh));
      if (e > 0) {
        const v = coolLev * sky * e * (1 - eh) * (1 - ew);
        if (v > best) { best = v; r = LD_CYAN[0] * v; g = LD_CYAN[1] * v; b = LD_CYAN[2] * v; }
      }
    }
    // the cap overhead
    if (capH > 0.004) {
      const e = ldBand(z, 1 - capH, 2);
      if (e > 0) {
        const depth = (z - (1 - capH)) / capH;
        let p = capZ + 0.3 * (1 - depth) - 0.15;
        pal3(LD_CAP, p, LDB);
        const v = 0.42 * (0.8 + 0.2 * depth) * sky * e;
        if (v > best) { best = v; r = LDB[0] * v; g = LDB[1] * v; b = LDB[2] * v; }
      }
    }
    // the halo round the sun: gold near it, amber further out; a silver lining when a cloud is on it
    if (eh > 0) {
      if (dd > Rc * 0.6) {
        const e = eh, y = (dd - Rc) / (Rh - Rc);
        const ray = 1 - Math.abs(2 * frac(dd * 14 - rayT) - 1);
        let v = halo * (1 - 0.35 * clamp(y)) * (1 + Ar * (0.9 * ray * ray - 0.2)) * e;
        lerp3(LDB, LD_GOLD, LD_AMBER, clamp(y) * (0.5 + 0.5 * (1 - el)));
        if (lining > 0 && dd > Rh - 0.02) { const l = 0.5 * lining * smooth((dd - (Rh - 0.02)) / 0.008) * e; if (l > v) { v = l; hot(LDB, 0.5); } }
        if (v > best) { best = v; r = LDB[0] * v; g = LDB[1] * v; b = LDB[2] * v; }
      }
    }
    // Silver along the lower edge of a passing cloud. The last gold at dusk
    // stays a little longer at the far end of the wall.
    if (silver > 0) {
      const v = silver * ldBell(z - (h + Rh - 0.01), 0.013);
      r += (0.55 - r) * v; g += (0.62 - g) * v; b += (0.67 - b) * v;
    }
    if (dusk > 0) {
      const v = dusk * ldBell(z - LD_HORIZON, 0.014);
      r += (0.65 - r) * v; g += (0.38 - g) * v; b *= 1 - v;
    }
    gr[j] = r; gg[j] = g; gb[j] = b;
    load += r * r + g * g + b * b;
  }
  if (dayMix < 1) load = ldFirstLight(x, pos, idx === 0, h, dayMix, keep, gr, gg, gb);
  load /= GN + 1;
  // the core's light (it is drawn over the grid)
  q[1] = h; q[2] = Rc; q[3] = core;
  q[4] = frac(tm * 0.125); q[5] = 0.3 + 0.35 * act;
  q[6] = LDA[0]; q[7] = LDA[1]; q[8] = LDA[2];
  q[14] = glint;
  if (core > 0) load += 2 * Rc * core * core * 0.9 * q[61];

  // the hour: a swell rises from the floor into the sun (the afterglow in the evening), 0.25 s later
  // on each stick along the line; none in the first half hour or at wind-down
  q[10] = 0;
  if (known && x >= 0 && x < 30) {
    // waking: a swell climbs the whole stick every 16 s, every 32 s after the first 20 minutes
    const per = x < 20 ? 16 : 32, sec = tm - Math.floor(tm / per) * per - 0.25 * idx;
    if (sec > 0 && sec < 5) {
      const p = sec / 5;
      q[9] = -0.05 + (1 - (1 - p) * (1 - p));
      q[10] = 0.24 * smooth(x / 5) * smooth(p / 0.15) * (1 - smooth((p - 0.7) / 0.3));
      q[11] = HOT[0]; q[12] = HOT[1]; q[13] = HOT[2];
      load += 0.06 * q[10] * q[10] * 2;
    }
  }
  if (known && x >= 30 && x < WD) {
    const sec = (c.wall - Math.floor(c.wall / 60) * 60) * 60 - 0.25 * idx;
    const eve = x >= S + 30, dur = eve ? 12 : 6;
    if (sec > 0 && sec < dur) {
      const p = sec / dur, top = eve ? Hw + 0.03 : Math.max(h, 0.1);
      q[9] = -0.05 + (top + 0.05) * (1 - (1 - p) * (1 - p));
      q[10] = (eve ? 0.15 : 0.2) * smooth(p / 0.15) * (1 - smooth((p - 0.75) / 0.25));
      const cc = eve ? LD_AMBER : HOT;
      q[11] = cc[0]; q[12] = cc[1]; q[13] = cc[2];
      load += 0.06 * q[10] * q[10] * 2;
    }
  }
  // warm stars from just after sunset until half an hour into the wind-down
  q[16] = known ? smooth((x - S - 5) / 20) * (1 - smooth((x - WD - 10) / 20)) * keep : 0;
  q[24] = Hw + 0.1;
  if (q[16] > 0) {
    for (let k = 0; k < LD_STARS; k++) {
      const o = 30 + 2 * k;
      const life = 40 + 50 * hash(k, c.k, 911), y = tau / life + hash(k, c.k, 912), cyc = Math.floor(y), a = (y - cyc) * life;
      q[o] = 0.3 + 0.66 * hash(k, cyc, 913 + c.k);
      // comes out over 3 s, twinkles, goes out over 3 s, then rests
      const tw = 0.85 + 0.15 * Math.sin(TAU * (a / (2.5 + hash(k, cyc, 914)) ));
      q[o + 1] = a < life - 8 ? 0.5 * smooth(a / 3) * (1 - smooth((a - (life - 11)) / 3)) * tw : 0;
      if (q[o + 1] < 0.3) q[o + 1] = 0;
      load += q[o + 1] * q[o + 1] / n;
    }
  }
  // a shooting star at dusk and in the evening, at most two an hour, crossing the line
  q[18] = 0;
  if (known && x > S + 10 && x < WD) {
    const sl = Math.floor(tau / 1800), at = 30 + 1700 * hash(sl, 7, 907), a = tau - sl * 1800 - at - 0.35 * idx;
    if (hashU(sl, 8, 908) < chance(0.8) && a > 0 && a < 0.7) {
      q[17] = 0.95 - 0.12 * a / 0.7 - 0.05 * hash(sl, 9, 909);
      q[18] = 0.55 * (1 - smooth((a - 0.45) / 0.25));
    }
  }
  // sparks rise off the afterglow and the ember, now and then
  q[20] = 0;
  if (x > S + 30 && x < D - 10) {
    const sl = Math.floor((tau + 7 * c.k) / 40), at = 37 * hash(sl, c.k, 915), a = tau + 7 * c.k - sl * 40 - at;
    if (hashU(sl, c.k, 916) < chance(0.6) && a > 0 && a < 2.8) {
      const p = a / 2.8;
      q[19] = Hw + 0.01 + (0.08 + 0.06 * hash(sl, c.k, 917)) * (1 - (1 - p) * (1 - p));
      q[20] = 0.55 * (1 - smooth((p - 0.6) / 0.4));
      load += q[20] * q[20] * 0.016;
    }
  }

  // motes rise off the floor's glow into the sky, slowing as they climb: three or so at a time at
  // waking, about one by day, none from the hour before sunset; each stick has its own
  {
    const pm = act * act * smooth((x + 12) / 10) * (1 - smooth((x - (S - 60)) / 40)) * keep;
    lerp3(LDB, LD_GOLD, HOT, 0.6 * smooth((x - 30) / 120));
    q[56] = LDB[0]; q[57] = LDB[1]; q[58] = LDB[2];
    q[59] = 2; q[60] = -1;
    for (let j = 0; j < LD_MOTES; j++) {
      const o = 48 + 2 * j, tj = tm + 2 * j, cf = Math.floor(tj / 8), a = tj - cf * 8, cyc = cf & 511, id = j + 8 * c.k;
      q[o + 1] = 0;
      if (pm > 0 && hash(cyc, id, 931) < pm) {
        const dur = 5.5 + 2.4 * hash(cyc, id, 932);
        if (a < dur) {
          const p = a / dur;
          q[o] = 0.7 * Hw + (0.25 + 0.35 * hash(cyc, id, 933)) * p * (1.5 - 0.5 * p);
          const v = 0.6 * smooth(p / 0.1) * (1 - smooth((p - 0.55) / 0.45));
          if (v >= 0.2) {
            q[o + 1] = v; load += v * v * 0.014;
            if (q[o] - 0.021 < q[59]) q[59] = q[o] - 0.021;
            if (q[o] + 0.007 > q[60]) q[60] = q[o] + 0.007;
          }
        }
      }
    }
  }
  // the celebration
  q[22] = 0;
  if (on) {
    const col = c.celCol ? equal([c.celCol[0], c.celCol[1], c.celCol[2]]) : LD_GOLD.slice();
    const coolGoal = col[2] > 0.3 || col[1] > col[0];
    let shellLoad = 0, budget = FIT - load;
    const style = form & 3, echo = (form & 4) && form !== LD_MORNING;
    LDC.k = c.k; LDC.gx = c.gx; LDC.gn = c.gn; LDC.reduced = c.reduced;
    if (form === LD_DAY || form === LD_MORNING || form === LD_DAY + LD_ECHO) {
      LDC.t = cel;
      shellLoad = cbFill(LDC, form === LD_DAY ? 30 : form === LD_MORNING ? 10 : 1.5, col, LDS);
      q[23] = 1;
    } else if (style === LD_EVENING) {
      // slow willows: gold trails, the goal's color in the hearts' trail; a cool color (teal, blue)
      // only there, warm colors throughout
      for (let l = 0; l < CB_L; l++) { LDS[CB_B * l] = 2; LDS[CB_B * l + 1] = -1; LDS[CB_B * l + 3] = 0; }
      const ends = coolGoal ? LD_GOLD : col;
      for (let k = 0; k < (echo ? 1 : LD_WILLOWS.length); k++) {
        const w = LD_WILLOWS[k], b = cel - w[0] - 0.45 * (idx & 1);
        if (!(b > -CB_CLIMB && b < CB_KINDS[5][4] + CB_KINDS[5][6])) continue;
        cbShell(c, w, 300 + k, idx, b, ends, col, LDS, CB_B * w[2]);
      }
      shellLoad = cbLoad(LDS);
      budget = Math.min(budget, 0.35 * FIT);
      q[23] = 1;
    } else if (style === LD_LANTERN) {
      // a lantern rises slowly off the ember and opens into embers that fall slowly; the goal's
      // color only if it is a warm one
      const rise = echo ? 5 : 7;
      if (cel < rise) {
        const p = cel / rise;
        q[21] = Hw + (0.42 - Hw) * (1 - (1 - p) * (1 - p) * (1 - p));
        q[22] = 0.46 * smooth(p / 0.1) * (echo ? 1 - smooth((p - 0.7) / 0.3) : 1);
        load += q[22] * q[22] * 0.028;
      } else if (!echo) {
        for (let l = 0; l < CB_L; l++) { LDS[CB_B * l] = 2; LDS[CB_B * l + 1] = -1; LDS[CB_B * l + 3] = 0; }
        const ends = coolGoal ? LD_AMBER : col;
        cbShell(c, [rise, 6, 0, 0.42, 0], 400, idx, cel - rise, ends, LD_AMBER, LDS, 0);
        shellLoad = cbLoad(LDS);
        budget = Math.min(budget, 0.22 * FIT);
        q[23] = 1;
      } else q[22] = 0;
    }
    if (q[23]) {
      if (budget < 0.03) budget = 0.03;
      LDS[CB_L * CB_B] = shellLoad > budget ? Math.sqrt(budget / shellLoad) : 1;
      load += Math.min(shellLoad, budget);
    }
  }
  q[15] = load > FIT ? Math.sqrt(FIT / load) : 1;
  // the shells are fitted on their own: undo the sky's fit on them
  if (q[23] && q[15] < 1) LDS[CB_L * CB_B] /= q[15];
}
// a palette of 4 (or 3) entries, 0..1, clamped
function pal4(T, x, out) { return palK(T, 4, x, out); }
function pal3(T, x, out) { return palK(T, 3, x, out); }
function palK(T, K, x, out) {
  const y = (x < 0 ? 0 : x > 1 ? 1 : x) * (K - 1);
  let j = Math.floor(y); if (j > K - 2) j = K - 2;
  const f = y - j, a = j * 3, b = a + 3;
  out[0] = T[a] + (T[b] - T[a]) * f; out[1] = T[a + 1] + (T[b + 1] - T[a + 1]) * f; out[2] = T[a + 2] + (T[b + 2] - T[a + 2]) * f;
  return out;
}

// ---------------------------------------------------------------- Rain
// Keeps V1's colored drops falling down the stick. New: the weather swells from a drizzle (a drop
// or two) to a downpour (ten or more at once) and back over about 50 s, reaching the sticks along
// the line a moment apart. Each drop is a ring of light, so it shows from every side, falling at
// V1's pace, each at its own speed and a little faster as it goes, its streak growing with its
// speed; it splashes as a ring at the bottom. The drops' light is added up in prep, so a downpour
// runs a little lower instead of being turned down.
const RN_N = 32, RN_B = 12;
const RN = new Frame(8 + RN_N * RN_B);
export function rain(s, i, n, c, out) {
  const q = RN.q;
  if (RN.stale(c, n)) {
    const L = perTurn(c, n), lt = L / n;                   // a turn, in sticks
    // The front takes 8 s across a pair, 20 s across a longer row. Each pole still sees a full 52 s storm.
    const lag = c.gn > 1 ? c.gx * (c.gn === 2 ? 8 : 20) : 0;
    let W = 0.5 - 0.5 * Math.cos(TAU * frac((c.t - lag) / 52 - (c.gn > 1 ? 0 : c.gx * 0.05)));
    W = smooth(W * 0.8 + 0.4 * (wnoise(wrap((c.t - lag) / 9), 3.7, 256) - 0.5) + 0.1);
    q[0] = W;
    const sp = 1 + 0.2 * W, pa = (0.08 + 0.92 * W) * (c.reduced ? 0.5 : 1);
    const cb = wrap(c.t * 0.012, 1) + c.gx * 0.08;
    let load = 0, m = 0;
    for (let j = 0; j < RN_N; j++) {
      const per = 1.7 + 1.8 * hash(j, c.k, 501);           // longer than the slowest drop's fall and splash
      const u = c.t / per + hash(j, c.k, 502), cyc = Math.floor(u), a = (u - cyc) * per;
      const vj = sp * (0.8 + 0.45 * hash(j, c.k, 505));     // this drop's speed, V1's range
      const hit = (-0.62 + Math.sqrt(0.3844 + 0.6784 / vj)) / 0.32;   // seconds to the bottom
      if (a > hit + 0.12 || hashU(cyc, j + 37 * c.k, 503) >= chance(pa)) continue;
      const o = 8 + m * RN_B;
      m++;
      const z = 1.06 - vj * (0.62 * a + 0.16 * a * a), v = vj * (0.62 + 0.32 * a);
      q[o] = z;
      q[o + 1] = v / 38;                                   // its run in a picture
      q[o + 2] = q[o + 1] + 0.05 + 0.04 * v;               // the streak above it, its run included
      q[o + 3] = 0.85;
      q[o + 4] = a > hit ? (c.reduced ? 0.3 : 0.6) * Math.exp(-(a - hit) * (1 / 0.06)) : 0;   // the splash
      if (RN.col) { T0[0] = RN.col[0]; T0[1] = RN.col[1]; T0[2] = RN.col[2]; shade(T0, 0.38 + 0.24 * hash(cyc, j, 504), T1); equal(T1); }
      else { pal(AUTO_PALETTE, cb + 0.28 * hash(cyc, j + 37 * c.k, 504), true, T1); equal(T1); }
      q[o + 5] = T1[0]; q[o + 6] = T1[1]; q[o + 7] = T1[2];
      shade(T1, 0.78, T2); equal(T2);
      q[o + 8] = T2[0]; q[o + 9] = T2[1]; q[o + 10] = T2[2];
      if (a > hit) { q[o + 3] = 0; q[o + 2] = 0; }           // landed: only the splash is left
      // its light: the streak, 0.85 at its foot falling away as x^1.3 until it is cut at 0.2
      // (0.197 of its length at full), the soft front below the foot, and the splash
      load += 0.197 * q[o + 2] + 0.143 * lt + q[o + 4] * q[o + 4] * 1.6 * lt * light(HOT);
    }
    q[1] = m;
    q[2] = lt;
    q[3] = fit(load);
  }
  out[0] = out[1] = out[2] = 0;
  const lt = q[2], m = q[1];
  for (let k = 0; k < m; k++) {
    const o = 8 + k * RN_B;
    const d = s - q[o];
    if (q[o + 4] > 0 && s < 1.6 * lt) {                    // the splash: a ring at the bottom
      const y = s / lt, v = q[o + 4] * (y < 0.8 ? 1 : 1 - (y - 0.8) / 0.8);
      if (v > out[0] && v > 0.2) { T0[0] = q[o + 8]; T0[1] = q[o + 9]; T0[2] = q[o + 10]; out[0] = T0[0] * v; out[1] = T0[1] * v; out[2] = T0[2] * v; hot(out, 0.5 * v); }
    }
    if (q[o + 3] <= 0) continue;
    const Lt = q[o + 2];
    if (d < -0.6 * lt || d > Lt) continue;
    // the streak: brightest at its foot (the drop), falling away above it, cut before it is faint
    let v;
    if (d < 0) v = q[o + 3] * (1 + d / (0.6 * lt));
    else { const x = 1 - d / Lt; v = q[o + 3] * Math.pow(x, 1.3); }
    if (v < 0.2) continue;
    const pf = d < 0 ? 1 : d < 1.5 * lt ? 1 - d / (1.5 * lt) : 0;   // paler at the foot
    const r0 = (q[o + 5] + (q[o + 8] - q[o + 5]) * pf) * v, r1 = (q[o + 6] + (q[o + 9] - q[o + 6]) * pf) * v;
    const r2 = (q[o + 7] + (q[o + 10] - q[o + 7]) * pf) * v;
    if (r0 > out[0]) out[0] = r0; if (r1 > out[1]) out[1] = r1; if (r2 > out[2]) out[2] = r2;
  }
  const f = q[3];
  out[0] *= f; out[1] *= f; out[2] *= f;
}

// ---------------------------------------------------------------- Stack
// Keeps V1's eight blocks falling one at a time and piling up from the bottom. New: each block is
// drawn with bright rims at its top and bottom and a low fill, so a full stack stays inside the
// supply and no landing turns the others down; a block lands with a squash and the jolt runs down
// the blocks below it; when the stick is full a highlight climbs it, then the floor opens and the
// whole stack drops out of the bottom, and the next round starts.
const SK = new Frame(8 + 8 * 8), SKC = new Float64Array(24);   // the blocks' places, their colors
const SK_RIM = 0.72, SK_FILL = 0.23;
export function stack(s, i, n, c, out) {
  const q = SK.q;
  if (SK.stale(c, n)) {
    const lt = perTurn(c, n) / n;
    q[0] = lt;
    const x = c.t * (c.reduced ? 0.8 : 1.2) + (c.gn > 1 ? 0 : c.gx * 2), cyc = Math.floor(x / 10);
    const phase = x - cyc * 10;
    const side = (cyc & 1) ? 1 - c.gx : c.gx;
    // Paired towers grow from opposite ends, meeting at the fourth landing.
    // The line starts as a staircase, then levels just before the shared highlight.
    const delay = c.gn === 2 ? 0.62 * side * Math.abs(Math.sin(phase * (Math.PI / 4))) :
      c.gn > 2 ? 2.6 * side * smooth((8 - phase) / 4) : 0;
    const u = phase >= 8 ? phase : phase - delay;
    q[4] = c.gn === 2 && side > 0.5 ? 1 : 0;
    let drop = 0;                                          // how far the whole stack has dropped
    if (u > 8.7) { const tau = (u - 8.7) / 1.2; drop = 0.86 * tau * tau; }
    q[2] = u >= 8 && u < 8.7 ? (u - 8) / 0.55 * 1.15 - 0.05 : -1;   // the highlight's height
    let load = 0;
    for (let b = 0; b < 8; b++) {
      const o = 8 + b * 8;
      let lo = b / 8 - drop, hi = (b + 1) / 8 - drop, lv = 1;   // its place
      if (b > u) { q[o + 7] = 0; continue; }              // not yet
      if (b === Math.floor(u) && u < 8) {                  // falling, then landing with a squash
        const ph = u - b;
        if (ph < 0.85) {
          const f = ph / 0.85, low = 1 - f * f * (1 - b / 8);
          lo = low; hi = low + 0.125;
          q[o + 6] = 2 * f * (1 - b / 8) / 0.85 * 1.2 / 38; // its run in a picture
        } else {
          const a = (ph - 0.85) / 1.2, sq = 0.16 * Math.exp(-a * 9) * Math.cos(a * 38);
          hi = lo + 0.125 * (1 - sq);
          q[o + 6] = 0;
        }
        lv = 1.06;
      } else q[o + 6] = 0;
      // the jolt from the block that landed last runs down the stack
      let jolt = 0;
      const top = Math.floor(u);
      if (u < 8 && b < top) {
        const since = (u - top - 0.85) / 1.2 - (top - b) * 0.035;
        if (since > 0) jolt = 0.5 * Math.exp(-since * since * 150);
      }
      q[o] = lo; q[o + 1] = hi; q[o + 2] = lv; q[o + 7] = 1;
      q[o + 5] = jolt;
      if (SK.col) shade(SK.col, (b & 1) ? 0.38 : 0.62, T1);
      else pal(AUTO_PALETTE, cyc * 0.21 + b * 0.13, true, T1);
      equal(T1);
      SKC[b * 3] = T1[0]; SKC[b * 3 + 1] = T1[1]; SKC[b * 3 + 2] = T1[2];
      const vis = (hi < 0 ? 0 : hi) - (lo < 0 ? 0 : lo);
      if (vis > 0) {
        const rim = SK_RIM * lv, fill = (SK_FILL + jolt * 0.3) * lv;
        T2[0] = T1[0] * rim; T2[1] = T1[1] * rim; T2[2] = T1[2] * rim; hot(T2, 0.25 * rim);
        load += 2 * lt * light(T2) + (vis - 2.5 * lt) * fill * fill + q[o + 6] * rim * rim;
      }
    }
    q[3] = fit(load);
  }
  out[0] = out[1] = out[2] = 0;
  const lt = q[0];
  if (q[4]) s = 1 - s;
  for (let b = 0; b < 8; b++) {
    const o = 8 + b * 8;
    if (!q[o + 7]) continue;
    const lo = q[o], hi = q[o + 1] + q[o + 6];               // a falling block smeared over its run
    if (s < lo || s >= hi || s < 0) continue;
    const e = (s - lo < hi - s ? s - lo : hi - s) / lt;    // turns in from its nearer edge
    if (e < 0.25) break;                                   // the seam between two blocks
    const lv = q[o + 2] * q[3];
    const col = T0; col[0] = SKC[b * 3]; col[1] = SKC[b * 3 + 1]; col[2] = SKC[b * 3 + 2];
    let v = (SK_FILL + q[o + 5] * 0.3) * lv, pale = 0;
    if (e < 1.25) { v = SK_RIM * lv; pale = 0.25; }        // its rims, a turn wide
    if (q[2] > 0) {                                        // the highlight climbing the full stack
      const dh = (s - q[2]) / (3 * lt);
      if (dh > -1 && dh < 1) { const h = 1 - dh * dh; v += (0.85 * q[3] - v) * h * 0.8; pale += 0.3 * h; }
    }
    out[0] = col[0] * v; out[1] = col[1] * v; out[2] = col[2] * v;
    if (pale > 0) hot(out, pale * v);
    break;
  }
}

// ---------------------------------------------------------------- Stripes
// Keeps V1's bands of two colors scrolling up the stick, a little later on each stick along the
// line. New: the bands narrow toward the top (about 27 cm at the bottom, 10 cm at the top on a PVC
// stick) and a bright pinstripe, one turn wide, runs where the colors meet; the bands sit lower so
// the pinstripes carry the picture.
const ST = new Frame(16);
export function stripes(s, i, n, c, out) {
  const q = ST.q;
  if (ST.stale(c, n)) {
    q[0] = wrap(c.gx * 0.5 - c.t * 0.5, 1);
    q[1] = n / perTurn(c, n);
    const x = wrap(c.t * 0.02, 1) + c.gx * 0.1;
    for (let k = 0; k < 2; k++) {
      if (ST.col) shade(ST.col, k ? 0.15 : 0.5, T1);
      else pal(AUTO_PALETTE, x + 0.5 * k, true, T1);
      equal(T1);
      q[2 + k * 6] = T1[0]; q[3 + k * 6] = T1[1]; q[4 + k * 6] = T1[2];
      shade(T1, 0.8, T2); equal(T2);
      q[5 + k * 6] = T2[0]; q[6 + k * 6] = T2[1]; q[7 + k * 6] = T2[2];
    }
    // the light: the bands, and a pinstripe at each edge (about 1.33 turns of it at full level)
    const edges = Math.floor(2 * (5 + q[0])) - Math.floor(2 * q[0]), lt = 1 / q[1];
    q[14] = fit(ST_BAND * ST_BAND * (1 - edges * 2.2 * lt) + edges * 1.33 * lt * ST_PIN * ST_PIN);
  }
  const x = s * 2.8 + s * s * 2.2 + q[0];                  // periods: two bands each
  const y = x * 2, b = Math.floor(y), f = y - b;
  const o = (b & 1) ? 8 : 2;
  const fb = f < 0.5 ? f : 1 - f;                          // to the nearer edge, in bands
  const turns = fb / (2 * (2.8 + 4.4 * s)) * q[1];
  const v = ST_BAND * q[14];
  out[0] = q[o] * v; out[1] = q[o + 1] * v; out[2] = q[o + 2] * v;
  if (turns < 1.1) {                                       // the pinstripe
    const p = turns < 0.45 ? 1 : 1 - (turns - 0.45) / 0.65, pv = ST_PIN * q[14] * p;
    out[0] += (q[o + 3] * pv - out[0]) * p; out[1] += (q[o + 4] * pv - out[1]) * p; out[2] += (q[o + 5] * pv - out[2]) * p;
  }
}
const ST_BAND = 0.27, ST_PIN = 0.86;

// ---------------------------------------------------------------- Confetti
// Keeps V1's pieces of color lighting up here and there along the stick. New: each piece is a ring
// of one turn, seen from every side, that glints two to four times as it tumbles and drifts down a
// little before it is gone; every 20 to 40 s a cannon at the bottom fires a burst of pieces up the
// stick (a moment later on each stick along the line) that flutter back down glinting. Everything
// is worked out a turn at a time in prep, and its light added up there.
const CF = new Frame(8), CFC = new Float64Array(3 * 260), CFW = new Float64Array(260);
const CF_BURST = 36;
function cfPut(cell, turns, col, v, glint) {
  if (cell < 0 || cell >= turns || v < 0.2) return;
  const k = cell * 3;
  if (v * v * light(col) <= CFW[cell]) return;            // the brighter piece wins a turn
  CFW[cell] = v * v * light(col);
  CFC[k] = col[0] * v; CFC[k + 1] = col[1] * v; CFC[k + 2] = col[2] * v;
  if (glint > 0) { T2[0] = CFC[k]; T2[1] = CFC[k + 1]; T2[2] = CFC[k + 2]; hot(T2, glint * v); CFC[k] = T2[0]; CFC[k + 1] = T2[1]; CFC[k + 2] = T2[2]; CFW[cell] = light(T2); }
}
export function confetti(s, i, n, c, out) {
  const q = CF.q;
  if (CF.stale(c, n)) {
    const L = perTurn(c, n), turns = Math.min(259, Math.ceil(n / L));
    q[0] = L; q[1] = turns;
    for (let k = 0; k < turns; k++) { CFC[3 * k] = CFC[3 * k + 1] = CFC[3 * k + 2] = 0; CFW[k] = 0; }
    const rf = c.reduced ? 0.5 : 1;
    // pieces in the air: each turn has its own times
    for (let h = 0; h < turns; h++) {
      const per = 1.2 + 1.4 * hash(h, c.k, 601);
      const u = c.t / per + hash(h, c.k, 602), cyc = Math.floor(u), a = (u - cyc) * per;
      const life = 0.6 + 0.5 * hash(h, cyc, 603);
      if (a > life || hashU(h, cyc + 7 * c.k, 604) >= chance(0.85)) continue;
      const x = a / life, env = Math.pow(Math.sin(Math.PI * x), 0.6);
      const glints = 2 + Math.floor(3 * hash(h, cyc, 605));       // 2 to 4 as it tumbles
      const g = Math.cos(TAU * (glints * x * rf + hash(h, cyc, 606)));
      const gl = g > 0 ? g * g * g * g : 0;
      const v = 0.9 * env * (0.45 + 0.55 * gl);
      if (CF.col) { T1[0] = CF.col[0]; T1[1] = CF.col[1]; T1[2] = CF.col[2]; }
      else pal(UNIT_AUTO_PALETTE, hash(h, cyc, 607), true, T1);
      const cell = h - Math.floor(a * (0.8 + 1.2 * hash(h, cyc, 608)));   // drifting down
      cfPut(cell, turns, T1, v, 0.45 * gl);
    }
    // One surprise cannon every 30 s. Trade the toss and catch, or fan out and drift back.
    const R = Math.floor(c.t / 30);
    for (let r = R - 1; r <= R; r++) {
      const tb = r * 30 + 6 + 18 * hash(r, 0, 611);
      const side = (r & 1) ? 1 - c.gx : c.gx, gust = (c.t - tb) * (c.reduced && c.gn > 1 ? 0.7 : 1);
      const tau = gust - (c.gn > 2 ? 1.32 * side : 0);
      if (tau < 0 || tau > 6) continue;
      // On a pair the same individual pieces cross over near their apex.
      const pass = smooth((tau - 0.72) / 0.56);
      const gain = c.gn === 2 ? (side < 0.5 ? 1 - pass : pass) : 1;
      if (gain <= 0) continue;
      if (tau < 0.09 && !c.reduced) {                      // the cannon's flash: two turns at the bottom
        T1[0] = HOT[0]; T1[1] = HOT[1]; T1[2] = HOT[2];
        cfPut(0, turns, T1, 0.9 * (1 - tau / 0.09), 0); cfPut(1, turns, T1, 0.6 * (1 - tau / 0.09), 0);
      }
      for (let j = 0; j < CF_BURST; j++) {
        const v0 = 1.2 + 1.3 * hash(r, j, 612), kd = 2.6, fall = 0.06 + 0.06 * hash(r, j, 613);
        const zf = (tt) => 0.03 + (v0 / kd) * (1 - Math.exp(-kd * tt)) - fall * tt;
        const z = zf(tau), z0 = tau > 1 / 38 ? zf(tau - 1 / 38) : 0.03;
        const life = 3 + 2.5 * hash(r, j, 614);
        if (tau > life || z < 0) continue;
        const env = tau < life - 0.6 ? 1 : (life - tau) / 0.6;
        const fr = tau < 0.5 ? 9 : 5 + 2 * hash(r, j, 615);
        const g = Math.cos(TAU * (fr * tau * rf + hash(r, j, 616))), gl = g > 0 ? g * g * g * g : 0;
        pal(UNIT_AUTO_PALETTE, hash(r, j, 617) + 0.37 * r, true, T1);
        if (CF.col) { T1[0] = CF.col[0]; T1[1] = CF.col[1]; T1[2] = CF.col[2]; }
        const c0 = Math.floor(z * n / L), c1 = Math.floor(z0 * n / L);
        const lo = c0 < c1 ? c0 : c1, hi = c0 < c1 ? c1 : c0, span = hi - lo + 1;
        const v = 0.85 * gain * env * (0.4 + 0.6 * gl) * Math.sqrt(1 / span);
        for (let cell = lo; cell <= hi; cell++) cfPut(cell, turns, T1, v, 0.45 * gl);
      }
      // A loose ribbon of foil comes back from the far end along an opposing diagonal.
      const back = gust - 2.15 - (1 - side) * 1.58;
      if (c.gn > 2 && back > 0 && back < 2.25) {
        for (let j = 0; j < 18; j++) {
          const a = (back - 0.34 * hash(r, j, 618)) / (1.3 + 0.5 * hash(r, j, 619));
          if (a <= 0 || a >= 1) continue;
          const z = (0.76 + 0.23 * hash(r, j, 620)) * (1 - a * (0.45 + 0.55 * a));
          const gl = Math.max(0, Math.cos(TAU * (4 * a * rf + hash(r, j, 616))));
          if (CF.col) set(T1, CF.col, 1);
          else pal(UNIT_AUTO_PALETTE, hash(r, j, 617) + 0.37 * r, true, T1);
          cfPut(Math.floor(z * n / L), turns, T1, Math.sin(Math.PI * a) * (0.42 + 0.5 * gl * gl), 0.45 * gl);
        }
      }
    }
    let load = 0;
    for (let k = 0; k < turns; k++) load += CFW[k];
    q[2] = fit(load * L / n);
  }
  const cell = Math.floor(i / q[0]), f = q[2];
  if (cell >= q[1]) { out[0] = out[1] = out[2] = 0; return; }
  out[0] = CFC[3 * cell] * f; out[1] = CFC[3 * cell + 1] * f; out[2] = CFC[3 * cell + 2] * f;
}

// ================================================================ The holiday set
// Calm scenes to leave on in low light. Each has its own colors, so the color setting does not
// change them, and none flashes the whole stick.
const soft = (a) => smooth(a * 1.6 - 0.3);
// A ring round the pole at z (sticks), lt the turn in sticks: 1 within hw turns of z, fading to 0
// over the next half turn. A ring of a turn or more shows from every side.
function ring(s, z, lt, hw) {
  const d = (s > z ? s - z : z - s) / lt;
  return d < hw ? 1 : d < hw + 0.5 ? 1 - (d - hw) * 2 : 0;
}
// A soft one: 1 within hw turns, easing to 0 over the next fw turns.
function puff(s, z, lt, hw, fw) {
  const d = (s > z ? s - z : z - s) / lt;
  return d < hw ? 1 : d < hw + fw ? smooth(1 - (d - hw) / fw) : 0;
}
// out moves toward col at level v, by w (0..1)
function over(out, col, v, w) {
  out[0] += (col[0] * v - out[0]) * w; out[1] += (col[1] * v - out[1]) * w; out[2] += (col[2] * v - out[2]) * w;
}

// ---------------------------------------------------------------- Thanksgiving
// Keeps V1's warm field of deep red, rust, amber and gold drifting up the stick and along the line,
// now at a level the supply carries and never in the dim steps. New, in place of its sparkles: four
// leaves fall down the stick, each a ring round the pole that glints as it tumbles and sways a
// little, a new color each time.
const HV = new Frame(8 + 4 * 8, 2);
export function harvest(s, i, n, c, out) {
  const q = HV.q, g = HV.g[0], h = HV.g[1];
  if (HV.stale(c, n)) {
    const lt = perTurn(c, n) / n;
    q[0] = lt;
    const ya = wrap(c.t * 0.15), yb = wrap(c.t * 0.12), xa = c.gx * 1.5 + c.k * 2.3 + wrap(c.t * 0.09, 64);
    const xb = c.gx * 2 + c.k * 1.3 + 5.5;
    let load = 0;
    for (let j = 0; j <= GN; j++) {
      const sj = j / GN;
      g[j] = soft(wnoise(xa, sj * 1.6 - ya, 64));
      h[j] = (0.3 + 0.2 * soft(wnoise(xb, sj * 2.4 + yb, 64))) * (0.85 + 0.3 * g[j]);   // gold a little brighter
      load += h[j] * h[j];
    }
    load /= GN + 1;
    for (let l = 0; l < 4; l++) {
      const o = 8 + l * 8;
      const T = 12 + 6 * hash(l, c.k, 701), per = T + 2 + 6 * hash(l, c.k, 702);
      const u = c.t / per + hash(l, c.k, 703), cyc = Math.floor(u), a = (u - cyc) * per;
      if (a > T) { q[o] = -1; continue; }
      q[o] = 1.03 - 1.06 * (a / T) + 0.025 * Math.sin(TAU * (0.35 + 0.2 * hash(l, cyc, 704)) * a);   // swaying
      const gl = Math.cos(TAU * ((0.7 + 0.7 * hash(l, cyc, 705)) * a + hash(l, cyc, 706)));
      q[o + 1] = 0.55 + 0.4 * gl * gl * gl * gl;           // it glints as it turns
      pal(HARVEST, 0.15 + 0.85 * hash(l, cyc, 707), false, T1);
      q[o + 2] = T1[0]; q[o + 3] = T1[1]; q[o + 4] = T1[2];
      load += 1.8 * lt * q[o + 1] * q[o + 1];
    }
    q[1] = fit(load);
  }
  const lt = q[0];
  pal(HARVEST, grid(g, s), false, out);
  const v = grid(h, s);
  out[0] *= v; out[1] *= v; out[2] *= v;
  for (let l = 0; l < 4; l++) {
    const o = 8 + l * 8;
    if (q[o] < -0.5) continue;
    const w = ring(s, q[o], lt, 0.65);
    if (w > 0) { T0[0] = q[o + 2]; T0[1] = q[o + 3]; T0[2] = q[o + 4]; over(out, T0, q[o + 1], w); }
  }
  const f = q[1];
  out[0] *= f; out[1] *= f; out[2] *= f;
}

// ---------------------------------------------------------------- Candlelight
// Keeps V1's warm light that wavers a little, each stick in its own time. New: the stick becomes a
// candle: a flame at the top, a warm white core rising into a yellow and orange tip that flickers,
// taller when it burns brighter; below it the body glows a flat warm amber, never in the dim steps,
// and follows the flame 70 ms late, as a room lit by a candle does; the wax just under the flame
// is a little brighter.
const CN = new Frame(16);
const CN_FLAME = [1, 0.62, 0.16], CN_TIP = [1, 0.36, 0.03], CN_BODY = equal([1, 0.42, 0.06]);
function candleFlicker(t, k) {
  return 0.62 + 0.26 * wnoise(wrap(t * 0.9, 64), k * 7.1 + 3, 64) + 0.12 * wnoise(wrap(t * 2.3, 64), k * 3.3 + 9, 64);
}
export function candle(s, i, n, c, out) {
  const q = CN.q;
  if (CN.stale(c, n)) {
    const lt = perTurn(c, n) / n;
    const f = candleFlicker(c.t, c.k), fl = candleFlicker(c.t - 0.07, c.k);
    q[0] = lt;
    q[1] = 1 - 8.5 * lt;                                   // the flame's base
    q[2] = (5.5 + 2.5 * f) * lt;                           // its height
    q[3] = 0.6 + 0.4 * f;                                  // its light
    q[4] = 0.25 + 0.07 * (fl - 0.62) / 0.38;               // the body, following it late
    q[5] = wnoise(wrap(c.t * 7, 64), c.k * 5.3 + 21, 64);  // the tip's quick flutter
  }
  const lt = q[0], top = q[1] - 1.4 * lt;
  out[0] = out[1] = out[2] = 0;
  if (s < top) {                                           // the body
    let v = q[4];
    const d = (top - s) / lt;
    if (d < 6) v += 0.1 * (1 - d / 6) * q[3];              // the wax under the flame
    out[0] = CN_BODY[0] * v; out[1] = CN_BODY[1] * v; out[2] = CN_BODY[2] * v;
    return;
  }
  if (s < q[1]) return;                                    // the wick
  const x = (s - q[1]) / (q[2] * (0.94 + 0.12 * q[5]));
  if (x > 1) return;
  let v;
  if (x < 0.12) v = 0.5 + 0.4 * x / 0.12;                  // the flame's foot
  else if (x < 0.42) v = 0.9;                              // its core
  else v = 0.9 - 0.62 * (x - 0.42) / 0.58;                 // the tip
  v *= q[3];
  if (v < 0.2) return;
  const tip = x < 0.42 ? 0 : (x - 0.42) / 0.58;
  T0[0] = CN_FLAME[0] + (CN_TIP[0] - CN_FLAME[0]) * tip; T0[1] = CN_FLAME[1] + (CN_TIP[1] - CN_FLAME[1]) * tip;
  T0[2] = CN_FLAME[2] + (CN_TIP[2] - CN_FLAME[2]) * tip;
  out[0] = T0[0] * v; out[1] = T0[1] * v; out[2] = T0[2] * v;
  if (x > 0.08 && x < 0.45) hot(out, 0.45 * v * (1 - tip));   // the white heart of the flame
}

// ---------------------------------------------------------------- Halloween
// Keeps V1's purple and orange fog, with a green wisp now and then. New: the fog sits at a level the
// supply carries; and now and then the fog goes dark in one place and a pair of eyes opens there,
// yellow-green or orange, looks out for a few seconds, blinks, and closes. The eyes are two LEDs
// side by side; the stick does not know which way it faces, so the pair is drawn twice, on opposite
// sides of the pole, and from any side one pair looks out (from the edge, one eye, as a face in
// profile).
const HW = new Frame(8 + 2 * 8, 3);
const HW_EYES = [equal([0.62, 1, 0.04]), equal([1, 0.42, 0])], HW_WISP = equal([0.1, 1, 0.05]);
export function halloween(s, i, n, c, out) {
  const q = HW.q, g = HW.g[0], h = HW.g[1], w = HW.g[2];
  if (HW.stale(c, n)) {
    const L = perTurn(c, n);
    q[1] = L;
    // the second pair: a turn and a half on, or two and a half, whichever lands nearer the far side
    const m1 = Math.round(1.5 * L), m2 = Math.round(2.5 * L);
    const f1 = frac(m1 / L) - 0.5, f2 = frac(m2 / L) - 0.5;
    q[3] = (f1 < 0 ? -f1 : f1) <= (f2 < 0 ? -f2 : f2) ? m1 : m2;
    const ya = wrap(c.t * 0.06), yb = wrap(c.t * 0.05), yw = wrap(c.t * 0.22);
    const xa = c.gx * 1.5 + c.k * 2.3 + wrap(c.t * 0.035, 64), xb = c.gx * 2 + c.k * 1.3 + 5.5, xw = c.gx * 3 + c.k * 1.7 + 30;
    let load = 0;
    for (let j = 0; j <= GN; j++) {
      const sj = j / GN;
      g[j] = smooth((wnoise(xa, sj * 1.8 - ya, 64) - 0.5) * 4 + 0.5);   // purple or orange, briefly between
      h[j] = 0.26 + 0.16 * soft(wnoise(xb, sj * 2.6 + yb, 64));
      w[j] = 0.7 * smooth((wnoise(xw, sj * 4 + yw, 64) - 0.74) * 10);   // a green wisp
      load += h[j] * h[j];
    }
    load /= GN + 1;
    for (let e = 0; e < 2; e++) {                          // two sets of eyes, each in its own time
      const o = 8 + e * 8;
      const per = 8 + 6 * hash(e, c.k, 711);
      const u = c.t / per + hash(e, c.k, 712), cyc = Math.floor(u), a = (u - cyc) * per;
      const open = 2.2 + 2 * hash(e, cyc, 713), D = open + 0.9;
      q[o] = -1;
      if (a > D || hashU(e, cyc + 9 * c.k, 714) >= chance(0.45)) continue;
      const b = a - 0.5;                                   // the eyes open once the fog round them is dark
      let lv = b < 0 || b > open ? 0 : b < 0.15 ? b / 0.15 : b > open - 0.15 ? (open - b) / 0.15 : 1;
      for (let k = 0; k < 2; k++) {                        // one or two blinks
        if (k === 1 && hash(e, cyc, 717) < 0.5) break;
        const tb = open * (0.35 + 0.3 * k) + 0.3 * hash(e, cyc, 715 + k);
        if (b > tb && b < tb + 0.13) lv = 0;
      }
      q[o] = Math.floor((0.22 + 0.6 * hash(e, cyc, 718)) * n);   // the first eye's LED
      q[o + 1] = lv * 0.9;
      q[o + 2] = hash(e, cyc, 719) < 0.6 ? 0 : 1;
      q[o + 3] = smooth(a / 0.5) * smooth((D - a) / 0.4); // how dark the fog round them is
      load += 4 * q[o + 1] * q[o + 1] / n;
    }
    q[2] = fit(load);
  }
  const L = q[1], m = q[3];
  let dark = 0;
  for (let e = 0; e < 2; e++) {
    const o = 8 + e * 8;
    if (q[o] < 0) continue;
    const j = i - q[o];
    if (j < -1.5 * L || j > m + 1 + 1.5 * L) continue;
    if (q[o + 1] > 0.2 && (j === 0 || j === 1 || j === m || j === m + 1)) { set(out, HW_EYES[q[o + 2]], q[o + 1] * q[2]); return; }
    if (q[o + 3] > dark) dark = q[o + 3];
  }
  const v = grid(h, s) * q[2] * (1 - dark);
  if (v < 0.2) { out[0] = out[1] = out[2] = 0; return; }
  pal(SPOOKY, grid(g, s), false, out);
  const wv = grid(w, s);
  if (wv > 0) over(out, HW_WISP, 1, wv);
  out[0] *= v; out[1] *= v; out[2] *= v;
}

// ---------------------------------------------------------------- Christmas
// Keeps V1's red and green bands drifting up the stick, a little later on each stick along the line,
// and its quick warm white and gold sparkles, single LEDs that flash at random, a few more than V1
// had. New: a gold thread between the bands, and twinkles that are rings round the pole coming and
// going slowly, as fairy lights do.
const XM = new Frame(16, 1), XMT = new Float64Array(260);
// red a little above the others and green a little below, so they look as strong as each other
const XM_RED = equal([1, 0.03, 0.06]).map((v) => v * 1.15), XM_GREEN = equal([0.03, 0.9, 0.2]).map((v) => v * 0.86);
const XM_GOLD = equal([1, 0.62, 0.12]);
const XM_WARM = equal([1, 0.8, 0.5]);
// the sparkles: slots a second, and the chance that an LED's slot sparkles. A sparkle is sin^4 over
// its slot, so its light over the slot is 0.27 of its peak's.
const XM_SR = 1.35, XM_SP = 0.08;
export function christmas(s, i, n, c, out) {
  const q = XM.q, g = XM.g[0];
  if (XM.stale(c, n)) {
    const L = perTurn(c, n), lt = L / n, turns = Math.min(259, Math.ceil(n / L));
    q[0] = lt; q[1] = L;
    q[2] = frac(c.gx * 0.5 - c.t * 0.16);
    const y0 = wrap(c.t * 0.06);
    let load = 0;
    for (let j = 0; j <= GN; j++) {
      g[j] = 0.33 * (0.86 + 0.14 * wnoise(c.k * 1.9 + 12, (j / GN) * 3 + y0, 64));
      load += g[j] * g[j];
    }
    load /= GN + 1;
    // the sparkles: each LED has its own slots, offset by its own hash; the count of slots and the
    // place in one are kept apart, so the firmware's float stays exact
    const y = c.t * XM_SR;
    q[3] = Math.floor(y); q[4] = y - q[3];
    load += XM_SP * 0.27;
    // the twinkles: each turn has its own slow times
    for (let k = 0; k < turns; k++) {
      const y = c.t * 0.5 + hash(k, c.k, 41) * 8, sl = Math.floor(y);
      XMT[k] = 0;
      if (hashU(k, c.k + 57, sl) < chance(0.06)) {
        const e = Math.sin(Math.PI * (y - sl));
        XMT[k] = (hashU(k, sl, 58) & 1 ? 1 : -1) * 0.85 * e * e;   // the sign picks warm white or gold
        if (XMT[k] > 0.2 || XMT[k] < -0.2) load += XMT[k] * XMT[k] * lt;
      }
    }
    q[5] = fit(load);
  }
  const xx = q[4] + hash(i, c.k, 43), xi = Math.floor(xx), sl = q[3] + xi;
  if (hashU(i, sl, 44 + c.k) < chance(XM_SP)) {            // a sparkle: a quick rise and fall
    let w = Math.sin(Math.PI * (xx - xi));
    w *= w; w *= w;
    if (w > 0.2) { set(out, hashU(i, sl, 45) & 3 ? XM_WARM : XM_GOLD, w * q[5]); return; }
  }
  const lt = q[0];
  const tw = XMT[Math.floor(i / q[1])];
  if (tw > 0.2 || tw < -0.2) {                             // a twinkle
    set(out, tw > 0 ? XM_WARM : XM_GOLD, (tw > 0 ? tw : -tw) * q[5]);
    return;
  }
  const x = s * 2.5 + q[2], f = x - Math.floor(x);
  const fb = (f < 0.5 ? (f < 0.25 ? f : 0.5 - f) : (f < 0.75 ? f - 0.5 : 1 - f)) / 2.5 / lt;   // turns to the nearer edge
  set(out, fb < 0.6 ? XM_GOLD : f < 0.5 ? XM_RED : XM_GREEN, grid(g, s) * q[5]);
}

// ---------------------------------------------------------------- Snowfall
// Keeps V1's pale flakes drifting down a deep blue night. New: each flake is a ring round the pole,
// so it shows from every side; near flakes are bigger, brighter and quicker than far ones; and now
// and then a gust lifts the flakes and lets them settle again (up and down, never round the pole),
// the near ones more, reaching the sticks along the line a moment apart.
const SW = new Frame(8 + 8 * 4, 1);
const SW_NIGHT = equal([0.05, 0.13, 1]), SW_FLAKE = equal([0.82, 0.9, 1]);
export function snow(s, i, n, c, out) {
  const q = SW.q, g = SW.g[0];
  if (SW.stale(c, n)) {
    const lt = perTurn(c, n) / n;
    q[0] = lt;
    const y0 = wrap(c.t * 0.05), xo = c.k * 2.1 + c.gx * 1.5 + 8;
    let load = 0;
    for (let j = 0; j <= GN; j++) {
      g[j] = 0.25 * (0.88 + 0.12 * wnoise(xo, (j / GN) * 2 + y0, 64));
      load += g[j] * g[j];
    }
    load /= GN + 1;
    // the air: a slow wander, and now and then a gust of a few seconds, the same along the line
    const tg = c.t - c.gx * 0.8;
    let lift = 0.04 * (wnoise(wrap(tg / 2.5, 64), 5.5 + c.k * 0.37, 64) - 0.5) * 2;
    const gu = tg / 9, gs = Math.floor(gu), ga = (gu - gs) * 9;
    if (hashU(gs, 0, 731) < chance(0.45) && ga < 3.2) { const e = Math.sin(Math.PI * ga / 3.2); lift += 0.09 * e * e; }
    for (let f = 0; f < 8; f++) {
      const o = 8 + f * 4;
      const dz = hash(f, c.k, 738);                        // how near it is: 0 far, 1 near
      const y = c.t * (0.04 + 0.06 * dz) / 1.15 + hash(f, c.k, 733), cyc = Math.floor(y);
      q[o] = 1.07 - (y - cyc) * 1.15 + lift * (0.6 + 0.8 * dz) +
        0.012 * Math.sin(TAU * frac(c.t * (0.3 + 0.3 * hash(f, c.k, 735)) + hash(f, cyc, 736)));
      q[o + 1] = (0.42 + 0.43 * dz) * (0.9 + 0.1 * hash(f, cyc, 737));
      q[o + 2] = 0.25 + dz;                                // its core, turns each way
      q[o + 3] = 0.6 + 1.6 * dz;                           // its soft edge
      load += (2 * q[o + 2] + q[o + 3]) * lt * q[o + 1] * q[o + 1];
    }
    q[1] = fit(load);
  }
  const lt = q[0];
  set(out, SW_NIGHT, grid(g, s));
  for (let f = 0; f < 8; f++) {
    const o = 8 + f * 4, w = puff(s, q[o], lt, q[o + 2], q[o + 3]);
    if (w > 0) over(out, SW_FLAKE, q[o + 1], w);
  }
  const k = q[1];
  out[0] *= k; out[1] *= k; out[2] *= k;
}

// ---------------------------------------------------------------- Valentine
// Keeps V1's reds, rose, pink and magenta, swelling along the line, and its pale pink sparkles,
// single LEDs that flash at random. New: a heart beats slowly in the middle of each stick, all the
// sticks together, every 1.6 s: a double beat, strong then softer; the middle glows pale rose with
// each beat and a soft ring of it runs out toward the ends, and the roses brighten a little.
const VL = new Frame(16, 2);
const VL_PALE = equal([1, 0.42, 0.6]), VL_SPARK = equal([1, 0.55, 0.7]);
const VL_BEAT = 1.6, VL_SR = 1.2, VL_SP = 0.07;          // the heartbeat; the sparkles, as Christmas's
export function valentine(s, i, n, c, out) {
  const q = VL.q, g = VL.g[0], h = VL.g[1];
  if (VL.stale(c, n)) {
    const lt = perTurn(c, n) / n;
    q[0] = lt;
    const ya = wrap(c.t * 0.15), yb = wrap(c.t * 0.12), xa = c.gx * 1.5 + c.k * 2.3 + wrap(c.t * 0.09, 64);
    const xb = c.gx * 2 + c.k * 1.3 + 5.5, sw = frac(c.t * 0.2 - c.gx * 0.3);
    let load = 0;
    for (let j = 0; j <= GN; j++) {
      const sj = j / GN;
      g[j] = soft(wnoise(xa, sj * 1.6 - ya, 64));
      h[j] = (0.33 + 0.1 * soft(wnoise(xb, sj * 2.4 + yb, 64))) * (0.88 + 0.12 * Math.sin(TAU * (sw - sj * 0.3)));
      load += h[j] * h[j];
    }
    load /= GN + 1;
    const p = (c.t / VL_BEAT - Math.floor(c.t / VL_BEAT)) * VL_BEAT;   // seconds since the beat
    const e1 = Math.exp(-p / 0.16), p2 = p - 0.36, e2 = p2 > 0 ? 0.6 * Math.exp(-p2 / 0.16) : 0;
    q[1] = 1 + 0.03 * (e1 + e2);                           // the roses brighten a little with the beats
    q[2] = p * 0.6; q[3] = p > 1 ? 0 : 0.5 * (1 - p);                     // the first beat's ring
    q[4] = p2 * 0.6; q[5] = p2 > 0 && p2 < 0.8 ? 0.38 * (1 - p2 / 0.8) : 0;   // the second's
    q[7] = 0.3 * (e1 + e2);                                // the glow in the middle
    const y = c.t * VL_SR;                                 // the sparkles' slots
    q[8] = Math.floor(y); q[9] = y - q[8];
    load = load * q[1] * q[1] + (q[3] * q[3] + q[5] * q[5]) * 4.5 * lt + q[7] * q[7] * 5.5 * lt + VL_SP * 0.27;
    q[6] = fit(load);
  }
  const xx = q[9] + hash(i, c.k, 52), xi = Math.floor(xx), sl = q[8] + xi;
  if (hashU(i, sl, 53 + c.k) < chance(VL_SP)) {            // a sparkle: a quick rise and fall
    let w = Math.sin(Math.PI * (xx - xi));
    w *= w; w *= w;
    if (w > 0.2) { set(out, VL_SPARK, w * q[6]); return; }
  }
  const lt = q[0];
  pal(ROSES, grid(g, s), false, out);
  const v = grid(h, s) * q[1];
  out[0] *= v; out[1] *= v; out[2] *= v;
  const d = s > 0.5 ? s - 0.5 : 0.5 - s;
  for (let b = 0; b < 2; b++) {                            // the rings running out from the middle
    const lv = q[3 + 2 * b];
    if (lv < 0.2) continue;
    const w = ring(d, q[2 + 2 * b], lt, 0.7);
    if (w > 0) over(out, VL_PALE, lv, w);
  }
  const dt = d / lt;
  if (dt < 4 && q[7] > 0.02) add(out, VL_PALE, q[7] * (dt < 1.5 ? 1 : 1 - (dt - 1.5) / 2.5));
  const f = q[6];
  out[0] *= f; out[1] *= f; out[2] *= f;
}

// ================================================================ The music set
// Driven by the beats the listening stick hears: c.ba[j] is the seconds since each of the last four
// beats (99 when there is none), c.bl[j] its strength 0..1 and c.bn the count. Each beat draws its
// own shapes on a stick that is otherwise dark or softly lit, so a beat never dims the stick as a
// whole; with no beat for 2 s each settles into the same calm idle look.
const NOB = [99, 99, 99, 99], NOL = [0, 0, 0, 0];
const mquiet = (ba0) => smooth((ba0 - 1.2) / 0.8);         // 0 while beats arrive, 1 once the last is 2 s old
const mlevel = (l) => 0.45 + 0.55 * clamp(l);
const benv = (a, rise, fall) => (a <= 0 ? 0 : a < rise ? smooth(a / rise) : Math.exp(-(a - rise) / fall));
// The color of beat b: the chosen one, or the Auto colors in turn, one a beat.
function beatColor(col, b, out) {
  if (col) { out[0] = col[0]; out[1] = col[1]; out[2] = col[2]; return out; }
  return pal(UNIT_AUTO_PALETTE, (((b % 6) + 6) % 6) / 6, true, out);
}
// The idle look: a slow swell of the chosen color, or of the slow Auto color cycle, at 0.27 to
// 0.35. idlePrep puts its color and phase in q[o..o+3] once a picture; idleAt moves out toward it by k.
function idlePrep(c, col, q, o) {
  if (col) { q[o] = col[0]; q[o + 1] = col[1]; q[o + 2] = col[2]; }
  else { pal(UNIT_AUTO_PALETTE, wrap(c.t * 0.02, 1) + c.gx * 0.15, true, T2); q[o] = T2[0]; q[o + 1] = T2[1]; q[o + 2] = T2[2]; }
  q[o + 3] = frac(c.t * 0.12 - c.gx * 0.25);
}
function idleAt(s, q, o, k, out) {
  const v = (0.31 + 0.04 * Math.sin(TAU * (q[o + 3] + s * 0.4))) * k, r = 1 - k;
  out[0] = out[0] * r + q[o] * v; out[1] = out[1] * r + q[o + 1] * v; out[2] = out[2] * r + q[o + 2] * v;
}
// out times f, or off if that would leave it in the dim steps.
function finish(out, f) {
  const r = out[0] * f, g = out[1] * f, b = out[2] * f, m = r > g ? (r > b ? r : b) : g > b ? g : b;
  if (m < 0.2) { out[0] = out[1] = out[2] = 0; return; }
  out[0] = r; out[1] = g; out[2] = b;
}
// Sparks drawn LED by LED: a picture's prep clears a buffer and puts each spark on its LEDs (three
// numbers an LED; of two that land on one LED the brighter stays), and each LED reads its own.
// Sparks and Beat Ripple have one each, so a fade from one to the other keeps both.
const SPN = 1024, SPB = new Float64Array(3 * SPN), SPR = new Float64Array(3 * SPN);
function spbClear(B, n) { for (let k = 0, m = 3 * (n < SPN ? n : SPN); k < m; k++) B[k] = 0; }
// Puts col at level v on LED i, unless that is in the dim steps; returns the light it adds.
function spbPut(B, i, n, col, v) {
  if (i < 0 || i >= n || i >= SPN) return 0;
  const r = col[0] * v, g = col[1] * v, b = col[2] * v, m = r > g ? (r > b ? r : b) : g > b ? g : b;
  if (m < 0.2) return 0;
  const o = 3 * i, r0 = B[o], g0 = B[o + 1], b0 = B[o + 2], m0 = r0 > g0 ? (r0 > b0 ? r0 : b0) : g0 > b0 ? g0 : b0;
  if (m <= m0) return 0;
  B[o] = r; B[o + 1] = g; B[o + 2] = b;
  return r * r + g * g + b * b - r0 * r0 - g0 * g0 - b0 * b0;
}
// One spark, a single LED seen from its side of the stick: at height z turns, phi LEDs into its
// turn, moving vz turns a second. Its head is shared between the LEDs a turn below and above it,
// and a short trail lies behind it on the turns it has just left.
function spark(B, z, phi, vz, L, n, col, v) {
  const k0 = Math.floor(z), f = z - k0;
  let load = spbPut(B, Math.floor(k0 * L + phi + 0.5), n, col, v * Math.sqrt(1 - f));
  load += spbPut(B, Math.floor((k0 + 1) * L + phi + 0.5), n, col, v * Math.sqrt(f));
  const sp = vz < 0 ? -vz : vz, dir = vz < 0 ? 1 : -1, tl = sp * 0.04, base = dir > 0 ? k0 + 1 : k0;
  for (let m = 1; m <= 3 && m <= tl + 0.5; m++) load += spbPut(B, Math.floor((base + dir * m) * L + phi + 0.5), n, col, v * 0.6 * (1 - m / (tl + 1.5)));
  return load;
}
// A spark's color as it cools: white-hot, then its color, then deeper.
function cool(col, T, out) {
  if (T > 0.7) lerp3(out, col, HOT, (T - 0.7) / 0.3);
  else if (T > 0.35) set(out, col, 1);
  else shade(col, 0.5 * T / 0.35, out);
  return out;
}

// ---------------------------------------------------------------- Sparks
// Keeps V1's sparks over the whole stick on each beat, each in its own color from the Auto palette (or all in
// the chosen color), more of them for a stronger beat. New: a spark is one bright point that hops
// up a little and falls with a short trail, white-hot as it is thrown, then its color, then deeper,
// and it goes out before it would sink into the dim steps; the stick stays dark between them.
const SZ = new Frame(8);
export function sparks(s, i, n, c, out) {
  const q = SZ.q;
  if (SZ.stale(c, n)) {
    const ba = c.ba || NOB, bl = c.bl || NOL, bn = c.bn | 0, L = perTurn(c, n), top = n / L;
    q[0] = mquiet(ba[0]);
    idlePrep(c, SZ.col, q, 4);
    spbClear(SPB, n);
    let load = 0;
    for (let j = 0; j < 3; j++) {
      const a = ba[j];
      if (!(a > 0 && a < 0.75)) continue;
      const b = bn - j, st = clamp(bl[j]);
      const count = Math.round(c.reduced ? 12 + 12 * st : 28 + 36 * st);
      for (let m = 0; m < count; m++) {
        const hm = m + 64 * c.k;
        const life = 0.4 + 0.35 * hash(hm, b, 811);
        if (a >= life) continue;
        const v0 = (c.reduced ? 6 : 12) + 30 * hash(hm, b, 813) * (0.6 + 0.4 * st);   // turns a second, up
        const z = (0.02 + 0.96 * hash(hm, b, 812)) * top + v0 * a - 80 * a * a;
        if (SZ.col) { T1[0] = SZ.col[0]; T1[1] = SZ.col[1]; T1[2] = SZ.col[2]; }
        else pal(UNIT_AUTO_PALETTE, hash(hm, b, 814), true, T1);
        const T = 1 - a / life;
        load += spark(SPB, z, hash(hm, b, 815) * L, v0 - 160 * a, L, n, cool(T1, T, T2), 0.95 * Math.sqrt(T) * smooth(a / 0.02));
      }
    }
    q[1] = fit(load / n);
  }
  if (i < SPN) { const o = 3 * i; out[0] = SPB[o]; out[1] = SPB[o + 1]; out[2] = SPB[o + 2]; }
  else out[0] = out[1] = out[2] = 0;
  if (q[0] > 0) idleAt(s, q, 4, q[0], out);
  finish(out, q[1]);
}

// ---------------------------------------------------------------- Hop
// Keeps V1's game of tag: on one beat the first block springs across the stick and bumps into the
// second, which rocks back with a spark where they touch; on the next the second leaps away to a
// new place and the first leans after it. New: the blocks are solid with pale rims, the mover
// stretches as it travels and leaves a short trail that goes out cleanly, the spark is a white-hot
// ring, and the stick round them stays dark.
const HP = new Frame(32);
const TAG_GAP = 0.15;
const tagSpot = (p, k) => 0.2 + 0.6 * frac(0.31 + (((p % 1000) + 1000) % 1000) * 0.382 + 0.15 * hash(p < 0 ? 0 : p, k, 23));
export function hop(s, i, n, c, out) {
  const q = HP.q;
  if (HP.stale(c, n)) {
    const ba = c.ba || NOB, bl = c.bl || NOL, bn = c.bn | 0, lt = perTurn(c, n) / n;
    const a = ba[0], qq = mquiet(a);
    const p = Math.floor(bn / 2), odd = bn - 2 * p;
    const T = c.reduced ? 0.35 : 0.2;
    const x = clamp(a / T), x1 = x - 1;
    const m = c.reduced ? smooth(x) : 1 + 2.2 * x1 * x1 * x1 + 1.2 * x1 * x1;   // a little past the mark, then back
    const mc = clamp(m);
    const hb0 = tagSpot(p - 1, c.k), hb1 = tagSpot(p, c.k), hb2 = tagSpot(p + 1, c.k);
    const side = hb0 > hb1 ? 1 : -1, sideBefore = tagSpot(p - 2, c.k) > hb0 ? 1 : -1;
    const aPrev = hb0 + sideBefore * TAG_GAP, aNow = hb1 + side * TAG_GAP;
    const hit = T * 0.7;                                   // when they touch
    let posA, posB, hwA = 0.07, hwB = 0.07, old;
    if (!odd) {
      posA = aPrev + (aNow - aPrev) * m; posB = hb1; old = aPrev;
      if (!c.reduced) {
        hwA += 0.07 * Math.sin(Math.PI * x) * Math.abs(aNow - aPrev);            // it stretches as it travels
        if (a > hit) posB -= side * 0.035 * Math.sin((a - hit) * 20) * Math.exp(-(a - hit) / 0.18);   // the bumped one rocks
      }
    } else {
      posB = hb1 + (hb2 - hb1) * m; posA = aNow; old = hb1;
      if (!c.reduced) {
        hwB += 0.07 * Math.sin(Math.PI * x) * Math.abs(hb2 - hb1);
        posA += (hb2 > aNow ? 1 : -1) * 0.02 * benv(a, 0.06, 0.25);           // the other leans after it
      }
    }
    q[0] = lt; q[1] = posA; q[2] = hwA; q[3] = posB; q[4] = hwB; q[5] = odd;
    // each keeps its own color and takes the next as it moves; with no beats, the slow cycle
    if (HP.col) { T0[0] = HP.col[0]; T0[1] = HP.col[1]; T0[2] = HP.col[2]; equal(shade(HP.col, 0.85, T1)); }
    else {
      beatColor(null, odd ? p : p - 1, T0); beatColor(null, p, T1); lerp3(T0, T0, T1, odd ? 1 : mc);
      beatColor(null, p + 3, T1); beatColor(null, odd ? p + 4 : p + 3, T2); lerp3(T1, T1, T2, odd ? mc : 1);
      if (qq > 0) {
        pal(UNIT_AUTO_PALETTE, wrap(c.t * 0.02, 1) + c.gx * 0.15, true, T2); lerp3(T0, T0, T2, qq);
        pal(UNIT_AUTO_PALETTE, wrap(c.t * 0.02, 1) + c.gx * 0.15 + 0.5, true, T2); lerp3(T1, T1, T2, qq);
      }
    }
    for (let ch = 0; ch < 3; ch++) { q[8 + ch] = T0[ch]; q[11 + ch] = T1[ch]; }
    const flare = benv(a, 0.04, 0.35) * mlevel(bl[0]) * (c.reduced ? 0.1 : 0.2);
    const idle = 0.33 + 0.04 * Math.sin(TAU * frac(c.t * 0.12 + c.gx * 0.3));
    const fA = odd ? 0 : flare, fB = odd ? flare : 0;
    q[14] = 0.45 + fA + (idle - 0.45 - fA) * qq; q[15] = 0.45 + fB + (idle - 0.45 - fB) * qq;
    q[16] = old; q[17] = 0.35 * mc * Math.exp(-a / 0.25) * (1 - qq);   // the trail
    q[18] = c.reduced ? 0 : odd ? 0 : 0.9 * benv(a - hit, 0.02, 0.1) * (1 - qq);   // the spark where they touch
    q[19] = hb1 + side * TAG_GAP * 0.5;
    q[20] = c.reduced ? 0 : odd ? 0.45 * benv(a - T * 0.8, 0.03, 0.12) * (1 - qq) : 0;   // the leaper lands
    let load = 0;
    for (let b = 0; b < 2; b++) {
      const v = q[14 + b], hw = q[2 + 2 * b], cb = 8 + 3 * b, r = v + 0.15;
      T2[0] = q[cb]; T2[1] = q[cb + 1]; T2[2] = q[cb + 2];
      load += 2 * hw * v * v * light(T2);
      shade(T2, 0.8, T2);
      load += 2.5 * lt * r * r * light(T2);
    }
    if (q[17] > 0.2) load += 0.14 * q[17] * q[17];
    if (q[18] > 0.2) load += 3 * lt * q[18] * q[18] * light(HOT);
    load += 2 * hwB * q[20] * 1.5;
    q[6] = fit(load);
  }
  const lt = q[0];
  out[0] = out[1] = out[2] = 0;
  for (let b = 0; b < 2; b++) {
    const pos = q[1 + 2 * b], hw = q[2 + 2 * b], d = s > pos ? s - pos : pos - s;
    if (d >= hw) continue;
    const v = q[14 + b], cb = 8 + 3 * b;
    T0[0] = q[cb]; T0[1] = q[cb + 1]; T0[2] = q[cb + 2];
    if ((hw - d) / lt < 1) { shade(T0, 0.8, T1); set(out, T1, v + 0.15 > 1 ? 1 : v + 0.15); }   // its rim
    else set(out, T0, v);
    if (b === 1 && q[20] > 0.05) hot(out, q[20]);
    break;
  }
  if (out[0] + out[1] + out[2] === 0 && q[17] >= 0.2) {  // the trail
    const d = s > q[16] ? s - q[16] : q[16] - s;
    if (d < 0.07) { const cb = q[5] ? 11 : 8; T0[0] = q[cb]; T0[1] = q[cb + 1]; T0[2] = q[cb + 2]; set(out, T0, q[17]); }
  }
  if (q[18] >= 0.2) { const w = ring(s, q[19], lt, 1); if (w > 0) over(out, HOT, q[18], w); }
  finish(out, q[6]);
}

// ---------------------------------------------------------------- Beat Relay
// Keeps V1's relay: the beat is passed along the line, one stick per beat, and the light is poured
// in, from the bottom and from the top by turns (a stick on its own: its halves take turns, poured
// from the middle out). New: a pale foam edge runs ahead of the pour, the light in it shimmers a
// little, and it drains out the far end in time for the next beat instead of fading through the
// dim steps.
const BY = new Frame(8 + 4 * 8, 1);
export function beatrelay(s, i, n, c, out) {
  const q = BY.q, g = BY.g[0];
  if (BY.stale(c, n)) {
    const ba = c.ba || NOB, bl = c.bl || NOL, bn = c.bn | 0, lt = perTurn(c, n) / n;
    const gn = c.gn > 1 ? c.gn : 1, idx = place(c);
    q[0] = lt; q[1] = mquiet(ba[0]);
    idlePrep(c, BY.col, q, 4);
    const y0 = wrap(c.t * 0.8), xo = c.gx * 3.3 + 7;
    for (let j = 0; j <= GN; j++) g[j] = 1 + 0.12 * (wnoise(xo, (j / GN) * 5 - y0, 64) - 0.5);   // the shimmer
    let load = 0;
    for (let j = 0; j < 4; j++) {
      const o = 8 + j * 8, a = ba[j], b = bn - j;
      q[o] = -1;
      if (!(a > 0 && a < 0.8)) continue;
      if (gn > 1 && ((b % gn) + gn) % gn !== idx) continue;
      const even = ((b % 2) + 2) % 2 === 0, st = clamp(bl[j]);
      q[o] = a;
      q[o + 1] = gn > 1 ? (even ? 0 : 1) : even ? 2 : 3;  // from the bottom, from the top; the lower half, the upper
      q[o + 2] = a / 0.2;                                  // the front, 0..1 along the way it pours
      q[o + 3] = a > 0.45 ? (a - 0.45) / 0.3 : 0;          // the tail, as it drains
      q[o + 4] = (c.reduced ? 0.27 : 0.3) + 0.08 * st;     // the light poured in
      beatColor(BY.col, b, T1); q[o + 5] = T1[0]; q[o + 6] = T1[1]; q[o + 7] = T1[2];
      const span = gn > 1 ? 1 : 0.5;
      const fill = clamp((q[o + 2] < 1 ? q[o + 2] : 1) - q[o + 3]) * span;
      load += fill * q[o + 4] * q[o + 4] * 1.02;
      if (q[o + 2] < 1.1) load += 2.6 * lt * (gn > 1 ? 1 : 2) * 0.81 * 1.5;   // the foam
    }
    q[2] = fit(load);
  }
  const lt = q[0];
  out[0] = out[1] = out[2] = 0;
  for (let j = 0; j < 4; j++) {
    const o = 8 + j * 8;
    if (q[o] < 0) continue;
    const mode = q[o + 1];
    let from, ltf = lt;
    if (mode === 0) from = s;
    else if (mode === 1) from = 1 - s;
    else {                                                 // a half of a stick on its own, from the middle out
      if ((mode === 3) !== (s >= 0.5)) continue;
      from = (s > 0.5 ? s - 0.5 : 0.5 - s) * 2; ltf = lt * 2;
    }
    const fr = q[o + 2], tl = q[o + 3];
    if (from < tl || from > fr + 1.1 * ltf) continue;
    T0[0] = q[o + 5]; T0[1] = q[o + 6]; T0[2] = q[o + 7];
    if (from <= fr) set(out, T0, q[o + 4] * grid(g, s));
    if (fr < 1.1) {                                        // the foam on the front
      const w = ring(from, fr, ltf, 0.5);
      if (w > 0) { shade(T0, 0.85, T1); over(out, T1, 0.9, w); }
    }
    break;
  }
  if (q[1] > 0) idleAt(s, q, 4, q[1], out);
  finish(out, q[2]);
}

// ---------------------------------------------------------------- Beat Ripple
// Keeps V1's ring of light sent up the stick on each beat, fading as it climbs and sweeping across
// the line, with the foot of the stick flaring as it leaves. New: the ring leaves white-hot, two
// smaller ripples follow it up, and at the top a strong beat bursts into sparks that fall back a
// little way, while a softer one just lights the top as it goes out.
const BP = new Frame(8 + 4 * 10);
export function beatripple(s, i, n, c, out) {
  const q = BP.q;
  if (BP.stale(c, n)) {
    const ba = c.ba || NOB, bl = c.bl || NOL, bn = c.bn | 0, L = perTurn(c, n), lt = L / n, top = n / L;
    q[0] = lt; q[1] = mquiet(ba[0]); q[2] = top;
    idlePrep(c, BP.col, q, 4);
    spbClear(SPR, n);
    const lag = c.gn > 1 ? c.gx * 0.18 : 0, travel = c.reduced ? 1.3 : 0.9, amp = c.reduced ? 0.55 : 0.9;
    let load = 0;
    for (let j = 0; j < 4; j++) {
      const o = 8 + j * 10, a = ba[j] - lag, b = bn - j;
      q[o] = -1;
      if (!(a > 0 && a < travel * 1.15 + 0.7)) continue;
      const st = clamp(bl[j]), Lv = mlevel(bl[j]), pos = a / travel;
      q[o] = a; q[o + 1] = pos;
      q[o + 2] = pos < 1.15 ? amp * Lv * smooth(a / 0.04) * (1 - 0.5 * pos) : 0;   // the ring
      q[o + 3] = c.reduced ? 0 : 0.6 * clamp(1 - pos / 0.35);                       // how hot it leaves
      q[o + 4] = (c.reduced ? 0.3 : 0.6) * Lv * benv(a, 0.03, 0.12);                // the foot's flare
      beatColor(BP.col, b, T1); q[o + 5] = T1[0]; q[o + 6] = T1[1]; q[o + 7] = T1[2];
      q[o + 8] = 0;
      if (pos > 1) {
        const ab = (pos - 1) * travel;                     // seconds since it reached the top
        if (st > 0.7 && !c.reduced) {                      // a strong beat bursts into sparks
          for (let m = 0; m < 12; m++) {
            const hm = m + 64 * c.k, life = 0.35 + 0.3 * hash(hm, b, 821);
            if (ab >= life) continue;
            const v0 = 4 + 14 * hash(hm, b, 822);
            const z = top - 1.5 - 4 * hash(hm, b, 823) + v0 * ab - 80 * ab * ab;
            load += spark(SPR, z, hash(hm, b, 824) * L, v0 - 160 * ab, L, n, cool(T1, 1 - ab / life, T2), 0.95 * Math.sqrt(1 - ab / life)) / n;
          }
        } else q[o + 8] = amp * 0.7 * Lv * clamp(1 - ab / 0.3);                     // a softer one: the top glows
      }
      q[o + 9] = 0.03 * top;                               // half the ring's width, in turns
      const rv = q[o + 2];
      if (rv > 0.2) load += (2 * q[o + 9] + 3 + 0.55 * 0.55 * (q[o + 9] + 2) + 0.3 * 0.3 * (q[o + 9] + 2)) * lt * rv * rv * (1 + 0.5 * q[o + 3]);
      if (q[o + 4] > 0.2) load += 8 * lt * q[o + 4] * q[o + 4];
      if (q[o + 8] > 0.2) load += 6 * lt * q[o + 8] * q[o + 8];
    }
    q[3] = fit(load);
  }
  const lt = q[0];
  if (i < SPN) { const o = 3 * i; out[0] = SPR[o]; out[1] = SPR[o + 1]; out[2] = SPR[o + 2]; }   // the sparks of a burst
  else out[0] = out[1] = out[2] = 0;
  for (let j = 0; j < 4; j++) {
    const o = 8 + j * 10;
    if (q[o] < 0) continue;
    T1[0] = q[o + 5]; T1[1] = q[o + 6]; T1[2] = q[o + 7];
    const rv = q[o + 2], pos = q[o + 1], hw = q[o + 9];
    if (rv >= 0.2) {
      let w = puff(s, pos, lt, hw, 1.5), lv = rv;
      if (w <= 0) { w = puff(s, pos - 0.075, lt, hw * 0.5, 1); lv = rv * 0.55; }   // the ripples behind it
      if (w <= 0) { w = puff(s, pos - 0.13, lt, hw * 0.3, 1); lv = rv * 0.3; }
      if (w > 0 && lv >= 0.2) { over(out, T1, lv, w); if (lv === rv && q[o + 3] > 0) hot(out, q[o + 3] * w); }
    }
    if (q[o + 4] >= 0.2) { const w = puff(s, 0, lt, 3, 2); if (w > 0) over(out, T1, q[o + 4], w); }
    if (q[o + 8] >= 0.2) { const w = puff(s, 1, lt, 3, 2); if (w > 0) over(out, T1, q[o + 8], w); }
  }
  if (q[1] > 0) idleAt(s, q, 4, q[1], out);
  finish(out, q[3]);
}
