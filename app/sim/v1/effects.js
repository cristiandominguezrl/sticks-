// The thirty-four effects and the sync check, as the app previews them. The firmware implements the same functions.
// Each effect is a per-pixel color function: fn(s, i, n, c, out)
//   s   position along the strip, 0 = bottom, 1 = top
//   i   pixel index, n = pixel count
//   c   context: { t (effect time, s), k (stick id), gx (0..1 position in the line), gn (how many sticks are in the line), color (rgb or null = auto), reduced,
//                  bn (beats heard so far), ba (seconds since each of the last four beats, newest first, 99 = none), bl (their levels, 0..1),
//                  wall (local time of day in minutes after midnight, seconds as a fraction; -1 or missing = not known) }
//       bn, ba and bl are only read by the music effects (group 'audio'); a missing ba means no beats. wall is only read by Living Day.
//   out [r, g, b] in 0..1 (may exceed 1 slightly for hot pixels)
// Full-field brightness changes never repeat faster than 3 Hz (Pulse is clamped to 2.25 Hz).

import { SHOW_EFFECTS, LIVE_EFFECT } from './showlib.js';

export const TAU = Math.PI * 2;
export const clamp = (v, a = 0, b = 1) => (v < a ? a : v > b ? b : v);
export const frac = (v) => v - Math.floor(v);

export function hash(a, b = 0, c = 0) {
  let h = Math.imul(a | 0, 374761393) ^ Math.imul((b | 0) + 0x9e37, 668265263) ^ Math.imul((c | 0) + 0x85eb, 2246822519);
  h = Math.imul(h ^ (h >>> 13), 1274126177);
  h ^= h >>> 16;
  return (h >>> 0) / 4294967296;
}

// How many LEDs make one dot, so dots are about the same real size on a short and a long stick;
// 4 ft sticks keep 1, 6 ft sticks get 2. Effects tied to the pixel index use floor(i / grain(n)).
export function grain(n) {
  return Math.max(1, Math.floor((2 * n + 519) / 1040));  // round(n / 520), halves down: 780 -> 1, 781 -> 2
}

export function noise2(x, y) {
  const xi = Math.floor(x), yi = Math.floor(y);
  const xf = x - xi, yf = y - yi;
  const u = xf * xf * (3 - 2 * xf), v = yf * yf * (3 - 2 * yf);
  const a = hash(xi, yi, 7), b = hash(xi + 1, yi, 7), c = hash(xi, yi + 1, 7), d = hash(xi + 1, yi + 1, 7);
  return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
}

export function hsv(h, s, v, out) {
  h = frac(h) * 6;
  const i = Math.floor(h), f = h - i;
  const p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
  switch (i) {
    case 0: out[0] = v; out[1] = t; out[2] = p; break;
    case 1: out[0] = q; out[1] = v; out[2] = p; break;
    case 2: out[0] = p; out[1] = v; out[2] = t; break;
    case 3: out[0] = p; out[1] = q; out[2] = v; break;
    case 4: out[0] = t; out[1] = p; out[2] = v; break;
    default: out[0] = v; out[1] = p; out[2] = q;
  }
  return out;
}

// Party palette, used as light.
export const PALETTE = [
  { id: 'pink', name: 'Pink', css: '#ff2d95', rgb: [1, 0.08, 0.5] },
  { id: 'yellow', name: 'Yellow', css: '#ffd60a', rgb: [1, 0.78, 0.02] },
  { id: 'cyan', name: 'Cyan', css: '#00c8ff', rgb: [0, 0.75, 1] },
  { id: 'lime', name: 'Lime', css: '#7dff1a', rgb: [0.45, 1, 0.06] },
  { id: 'orange', name: 'Orange', css: '#ff7a00', rgb: [1, 0.38, 0] },
  { id: 'violet', name: 'Violet', css: '#9b4dff', rgb: [0.55, 0.18, 1] },
];
export const P = PALETTE.map((p) => p.rgb);

// Smoothly cycles through the palette; x in [0,1) is one full cycle.
export function autoColor(x, out) {
  const y = frac(x) * 6;
  const i = Math.floor(y);
  let f = y - i;
  f = f * f * (3 - 2 * f);
  const a = P[i], b = P[(i + 1) % 6];
  out[0] = a[0] + (b[0] - a[0]) * f;
  out[1] = a[1] + (b[1] - a[1]) * f;
  out[2] = a[2] + (b[2] - a[2]) * f;
  return out;
}

export function base(c, x, out) {
  if (c.color) { out[0] = c.color[0]; out[1] = c.color[1]; out[2] = c.color[2]; return out; }
  return autoColor(x, out);
}

export function put(out, col, v) { out[0] = col[0] * v; out[1] = col[1] * v; out[2] = col[2] * v; }
export function addWhite(out, w) { out[0] += w; out[1] += w; out[2] += w; }

const A = [0, 0, 0], B = [0, 0, 0];
const STEP = 1 / 6;

// For the holiday scenes: fixed sets of colors, blended from the first to the last.
const HARVEST = [[0.5, 0.03, 0], [1, 0.26, 0], [1, 0.5, 0.03], [1, 0.7, 0.1]];
const SPOOKY = [[0.42, 0, 0.9], [0.1, 0, 0.22], [1, 0.3, 0]];
const ROSES = [[0.7, 0, 0.04], [1, 0.06, 0.32], [1, 0.4, 0.55], [0.75, 0, 0.55]];
// x in 0..1 runs from the first color to the last; count is how many colors.
function ramp(pal, count, x, out) {
  const y = clamp(x) * (count - 1);
  let j = Math.floor(y);
  if (j > count - 2) j = count - 2;
  let f = y - j;
  f = f * f * (3 - 2 * f);
  const a = pal[j], b = pal[j + 1];
  out[0] = a[0] + (b[0] - a[0]) * f; out[1] = a[1] + (b[1] - a[1]) * f; out[2] = a[2] + (b[2] - a[2]) * f;
  return out;
}
// Spreads noise, which bunches around the middle, over the whole 0..1 range.
function soft(a) { const v = clamp(a * 1.6 - 0.3); return v * v * (3 - 2 * v); }
// A dot's sparkle (0.9.13), as Christmas's: dot gi has its own slots of 1 / rate seconds, offset by
// its own hash; a slot is lit when its hash is above `above`. sin(pi x) over the lit slot, else 0.
function glint(c, gi, rate, above, seed) {
  const y = c.t * rate + hash(gi, c.k, seed) * 8;
  const slot = Math.floor(y);
  if (!(hash(gi, c.k + seed + 16, slot) > above)) return 0;
  return Math.sin(Math.PI * (y - slot));
}

// For the music effects. The stick that listens sends each beat; the context carries the last four.
export const NO_BEATS = [99, 99, 99, 99];
const NO_LEVELS = [0, 0, 0, 0];
const M1 = [0, 0, 0], M2 = [0, 0, 0];
const HOT = [1, 0.9, 0.7];
function smooth01(x) { const v = clamp(x); return v * v * (3 - 2 * v); }
// Rises over `rise` seconds, then falls away with time constant `fall`.
function beatEnv(a, rise, fall) {
  if (a <= 0) return 0;
  if (a < rise) return smooth01(a / rise);
  return Math.exp(-(a - rise) / fall);
}
const pal = (b) => P[((b % 6) + 6) % 6];
const level = (l) => 0.45 + 0.55 * clamp(l);
// 0 while beats are arriving, 1 once the last one is 2 s old.
const quiet = (ba0) => smooth01((ba0 - 1.2) / 0.8);
// The calm look with no beats: dim, drifting slowly.
const idleLevel = (c, s) => 0.1 + 0.035 * Math.sin(TAU * (c.t * 0.12 - c.gx * 0.25 + s * 0.4));
// Color of beat b, blended from the color of beat b - 1 by m.
function stepCol(c, b, m, out) {
  if (c.color) { out[0] = c.color[0]; out[1] = c.color[1]; out[2] = c.color[2]; return out; }
  const a = pal(b - 1), d = pal(b);
  out[0] = a[0] + (d[0] - a[0]) * m; out[1] = a[1] + (d[1] - a[1]) * m; out[2] = a[2] + (d[2] - a[2]) * m;
  return out;
}
// The glow color: the newest beat's, moving to the slow palette cycle when the music stops.
function glowCol(c, ba0, bn, out) {
  stepCol(c, bn, smooth01(ba0 / 0.05), out);
  if (c.color) return out;
  const q = quiet(ba0);
  if (q > 0) {
    autoColor(c.t * 0.02 + c.gx * 0.15, M2);
    out[0] += (M2[0] - out[0]) * q; out[1] += (M2[1] - out[1]) * q; out[2] += (M2[2] - out[2]) * q;
  }
  return out;
}
function beatCol(c, b, out) { const p = c.color || pal(b); out[0] = p[0]; out[1] = p[1]; out[2] = p[2]; return out; }
function addCol(out, col, v) { out[0] += col[0] * v; out[1] += col[1] * v; out[2] += col[2] * v; }
// Hop: where the second block stands during pair-of-beats p. Each place is a fair step from the last.
const TAG_GAP = 0.15;
const tagSpot = (p, k) => 0.2 + 0.6 * frac(0.31 + ((p % 1000) + 1000) % 1000 * 0.382 + 0.15 * hash(p < 0 ? 0 : p, k, 23));

// Living Day: the day cycle of an earlier LED pole, as firmware/src/effects.h tells it (redrawn in
// 0.9.17 for a long stick's 30 pictures a second and 255 steps: see there). Four scenes of three
// minutes in a cycle of 12 minutes of effect time, a morph from day to evening and a gain worked out
// from the time of day (c.wall, minutes after midnight, -1 = not known). Fixed colors. Each scene is a
// few shapes of light with short edges over a dark stick, lit well up the LED's scale; scenes change
// and the evening dims by the shapes' length, not their level, and no scene asks for more light at
// 100 % than a 1,008-LED stick's supply gives. The pixel is the square root of the light, since the
// strip squares it. The values that are the same along the stick are worked out once a picture
// (livingdayFrame), in the same order as the firmware's livingdayPrep.
const LD_GOLD = [1, 0.38, 0.035], LD_IVORY = [1, 0.76, 0.42], LD_EMBER = [1, 0.1, 0.005];
const LD_POOLH = [0.032, 0.040, 0.048];     // half of each pool's length, of the stick
const LD_DAY = 18, LD_EVE = 34, LD_LVL = 50, LD_AMT = 52;
const LD_K = [0.25, 0.25, 0.25, 0.25];      // each scene's level at full gain: bands, pools, comet, ribbon
const LD_EDGE_INV = 1 / 0.014;              // one over the length of a shape's edge
const LD_WAVE = 0.38, LD_DUCK = 0.7;        // the hour's wave, and how much of the rest gives way to it
const LD_TOE = 0.008;                       // red light below which gold fades to black
const LDQ = new Float64Array(60), LDL = [0, 0];
let ldT = NaN, ldW = NaN;
// Morph and gain (0..255) at the time of day m, eased at 7:00.
function livingdayLevels(m, out) {
  if (!(m >= 0 && m < 1440)) { out[0] = 0; out[1] = 255; return out; }
  let morph, gain;
  if (m < 420 || m >= 1350) gain = 0;
  else if (m < 480) gain = 96 + 159 * smooth01((m - 420) / 60);
  else if (m < 990) gain = 255;
  else if (m < 1080) gain = 255 - 75 * smooth01((m - 990) / 90);
  else if (m < 1170) gain = 180 - 84 * smooth01((m - 1080) / 90);
  else if (m < 1320) gain = 96 - 56 * smooth01((m - 1170) / 150);
  else gain = 40 * (1 - smooth01((m - 1320) / 30));
  if (m < 420 || m >= 1170) morph = 255;
  else if (m < 480) morph = 128 * (1 - smooth01((m - 420) / 60));
  else if (m < 990) morph = 0;
  else if (m < 1080) morph = 128 * smooth01((m - 990) / 90);
  else morph = 128 + 127 * smooth01((m - 1080) / 90);
  if (m >= 420 && m < 421) { morph = 255 + (morph - 255) * smooth01(m - 420); gain *= smooth01((m - 420) * 2); }
  out[0] = morph; out[1] = gain;
  return out;
}
// The level and the length of the shapes for the gain g: the light is g, the level its fourth root.
function livingdayConcentrate(g, q) {
  const l = Math.sqrt(Math.sqrt(g));
  q[LD_LVL] = l;
  q[LD_LVL + 1] = l > 0 ? g / l : 0;
}
function livingdayMove(ph, band, pool, comet, quiet, tail, q, at) {
  q[at] = frac(ph / band);
  const pp = TAU * frac(ph / pool);
  for (let j = 0; j < 3; j++) {
    q[at + 1 + j] = 0.16 + j * 0.33 + 0.1 * Math.sin(pp + j * 2.1);
    q[at + 4 + j] = LD_POOLH[j] * (0.75 + 0.25 * Math.sin(pp * 2 + j));
    q[at + 11 + j] = 1 / q[at + 4 + j];
  }
  const x = ph - Math.floor(ph / comet) * comet;
  q[at + 7] = x / comet * (1.014 + tail) - 0.014;   // the next comet starts as this one's tail leaves the top
  q[at + 8] = 0;
  const qp = TAU * frac(ph / quiet);
  q[at + 9] = 0.5 + 0.24 * Math.sin(qp);
  q[at + 10] = 0.107 * (0.8 + 0.2 * Math.sin(qp * 2 + 1));
  q[at + 14] = 1 / q[at + 10];
  q[at + 15] = 0;
}
function livingdayFrame(c) {
  const w = c.wall === undefined ? -1 : c.wall;
  if (c.t === ldT && w === ldW) return LDQ;
  ldT = c.t; ldW = w;
  const q = LDQ;
  let ph = c.t - Math.floor(c.t / 720) * 720;           // seconds into the 12-minute cycle
  if (ph < 0) ph += 720;
  if (ph >= 720) ph -= 720;
  if (!(ph >= 0 && ph < 720)) ph = 0;
  const scene = Math.min(3, Math.floor(ph / 180));
  q[2] = scene; q[3] = scene >= 3 ? 0 : scene + 1;
  q[4] = smooth01((ph - scene * 180 - 150) / 30);
  livingdayLevels(w, LDL);
  const mo = clamp(LDL[0] / 255);
  q[0] = smooth01((mo - 0.6) / 0.04);                   // the slower copy takes over in a few minutes
  q[1] = clamp(LDL[1] / 255);
  const fw = smooth01(mo * 1.7);
  for (let ch = 0; ch < 3; ch++) {
    q[5 + ch] = LD_IVORY[ch] + (LD_GOLD[ch] - LD_IVORY[ch]) * fw;
    q[8 + ch] = LD_GOLD[ch] + (LD_EMBER[ch] - LD_GOLD[ch]) * mo;
  }
  livingdayConcentrate(q[1], q);
  for (let k = 0; k < 2; k++) {                         // how long each scene's shapes are
    const share = q[LD_LVL + 1] * (k ? q[0] : 1 - q[0]);
    for (let n = 0; n < 2; n++) {
      let a = share * (n ? q[4] : 1 - q[4]);
      if (!(a > 0.004)) a = 0;
      q[LD_AMT + 2 * k + n] = a;
      q[LD_AMT + 4 + 2 * k + n] = a > 0 ? 1 / a : 0;
    }
  }
  for (let k = 11; k <= 17; k++) q[k] = 0;
  if (w >= 0 && w < 1440) {
    const hf = Math.floor(w / 60);
    const minute = Math.max(0, w - hf * 60);
    const sec = minute * 60;
    if (sec < 9) {                                        // the hour's wave
      const sw = sec / 9;
      q[11] = smooth01(sw * 8) * smooth01((1 - sw) * 8); q[12] = -0.12 + 1.24 * sw;
    }
  }
  livingdayMove(ph, 24, 90, 40, 60, 0.3 * q[LD_LVL + 1], q, LD_DAY);
  livingdayMove(ph, 72, 180, 120, 120, 0.3 * q[LD_LVL + 1], q, LD_EVE);
  return q;
}
// A shape of light at d from its middle, h half its length: 1 in the middle, 0.4 at its ends, then to
// nothing over a short edge. Returns the light; LD_CORE is how far the color is toward the middle's.
let LD_CORE = 0;
function livingdayBody(d, h, invH) {
  if (!(d < h)) { LD_CORE = 0; return 0; }
  const r = d * invH;
  const k = invH * (1 / 0.6);
  const x = (h - d) * (k > LD_EDGE_INV ? k : LD_EDGE_INV);
  const e = x >= 1 ? 1 : x * x * (3 - 2 * x);
  const cc = 1 - r * r;
  LD_CORE = cc * cc;
  return (0.4 + 0.6 * cc) * e;
}
// One scene at z (0 bottom, 1 top) for the movement at q[at], with its shapes at A of their full
// length, its light added to out.
function livingdayScene(q, at, scene, A, invA, z, out) {
  const amp = LD_K[scene] * (A < 0.08 ? A * 12.5 : 1);
  let v = 0, core = 0;
  switch (scene) {
    case 0: {   // bands climb, and a lighter color runs down through them
      const u = frac(2.2 * z - q[at]);
      const d = (u < 0.5 ? 0.5 - u : u - 0.5) * (1 / 2.2);
      v = livingdayBody(d, 0.045 * A, invA * (1 / 0.045)); core = LD_CORE;
      if (v > 0) {
        const hl = 0.5 + 0.5 * Math.sin(TAU * (0.8 * z + 2 * q[at]));
        core *= 0.3 + 0.7 * hl * hl;
      }
      break;
    }
    case 1: {   // three pools drift slowly and swell, with dark between them
      for (let j = 0; j < 3; j++) {
        const d = z - q[at + 1 + j];
        const vj = livingdayBody(d < 0 ? -d : d, q[at + 4 + j] * A, q[at + 11 + j] * invA);
        if (vj > v) { v = vj; core = LD_CORE; }
      }
      break;
    }
    case 2: {   // one comet climbs: a light head, a tail that cools and ends
      const len = 0.3 * A;
      const back = q[at + 7] - z;
      if (!(back > -0.014 && back < len)) return;
      if (back < 0) {
        const x = (back + 0.014) * LD_EDGE_INV;
        const e = x * x * (3 - 2 * x) * amp;
        for (let ch = 0; ch < 3; ch++) out[ch] += q[5 + ch] * e;
        return;
      }
      const w = back * invA * (1 / 0.3);
      const x = (len - back) * LD_EDGE_INV;
      const e = (x >= 1 ? 1 : x * x * (3 - 2 * x)) * (1 - 0.6 * w) * amp;
      if (w < 0.3) {
        const f = w * (1 / 0.3);
        for (let ch = 0; ch < 3; ch++) out[ch] += (q[5 + ch] + (q[8 + ch] - q[5 + ch]) * f) * e;
      } else {
        const f = w - 0.3;
        for (let ch = 0; ch < 3; ch++) out[ch] += (q[8 + ch] + (LD_EMBER[ch] - q[8 + ch]) * f) * e;
      }
      return;
    }
    default: {  // the quiet one: a long ribbon that sways and swells
      const d = z - q[at + 9];
      v = livingdayBody(d < 0 ? -d : d, q[at + 10] * A, q[at + 14] * invA); core = LD_CORE;
    }
  }
  if (!(v > 0)) return;
  v *= amp;
  for (let ch = 0; ch < 3; ch++) out[ch] += (q[8 + ch] + (q[5 + ch] - q[8 + ch]) * core) * v;
}
// Celebrate: what is the same along the stick, once a picture (the firmware's celebratePrep).
const CB_N = 10, CB_L = 2, CB_B = 44, CB_SLOT = 2, CB_LV = 0.8;
const CBQ = new Float64Array(8 + CB_L * CB_B), CBC = [0, 0, 0];
function celebrateFly(q, o, j, from, reach, e, b, sink, tailK, tailMax, tk) {
  const dir = (j & 1) ? -1 : 1;
  q[o + 8 + j] = from + dir * reach * (1 - e) - sink * b * b;
  let tl = -(dir * reach * 3.2 * e - 2 * sink * b) * tailK;
  tailMax *= tk;
  if (tl > tailMax) tl = tailMax;
  if (tl < -tailMax) tl = -tailMax;
  q[o + 32 + j] = tl;
}
function celebrateLayer(c, idx, l, h, q, o) {
  const tk = h * (1 / 0.003);
  const u = c.t / CB_SLOT - 0.5 * idx - (l ? 0.55 : 0);
  const slot = Math.floor(u);
  const sl = slot * 2 + l;
  const age = (u - slot) * CB_SLOT;
  const apex = l ? 0.3 + 0.55 * hash(sl, idx, 71) : 0.5 + 0.3 * hash(sl, idx, 71);
  q[o] = -9; q[o + 1] = 0; q[o + 2] = apex; q[o + 3] = 0; q[o + 4] = 0; q[o + 5] = 2; q[o + 6] = -1; q[o + 7] = 0;
  for (let j = 0; j < CB_N; j++) { q[o + 8 + j] = 0; q[o + 20 + j] = 0; q[o + 32 + j] = 0; }
  if (l && !(hash(sl, idx, 76) < 0.55)) return;
  if (age < 0.45) {
    const r = 1 - age / 0.45;
    q[o] = apex * (1 - r * r); q[o + 1] = 1;
    return;
  }
  const b = age - 0.45;
  q[o + 3] = b < 0.15 ? (l ? 0.005 : 0.01) * (1 - b / 0.15) : 0;
  q[o + 4] = b < 0.2 ? 0.5 * (1 - b / 0.2) : 0;
  const kind = hash(sl, idx, 74);
  const e = Math.exp(-3.2 * b);
  const tick = Math.floor(b * 15);
  if (!l && !(kind < 0.8)) {
    const b2 = b - 0.4;
    const e2 = b2 > 0 ? Math.exp(-3.2 * b2) : 1;
    const apex2 = apex + (hash(sl, idx, 75) < 0.5 ? -0.2 : 0.2);
    for (let j = 0; j < CB_N; j++) {
      const late = j >= 6, k = late ? j - 6 : j;
      const reach = 0.05 + 0.05 * (k >> 1) + 0.03 * hash(sl, j, 72);
      const life = 0.7 + 0.5 * hash(sl, j, 73);
      const bb = late ? b2 : b;
      if (!(bb > 0)) continue;
      celebrateFly(q, o, j, late ? apex2 : apex, reach, late ? e2 : e, bb, 0.05, 0.03, 0.006, tk);
      if (bb < life) q[o + 20 + j] = (bb > life * 0.6 && hash(sl, j, 80 + tick) < 0.4) ? 0 : 1;
    }
  } else {
    const willow = !l && !(kind < 0.6);
    const n = l ? 6 : CB_N;
    const tg = Math.floor(b * 20);
    for (let j = 0; j < n; j++) {
      const hr = hash(sl, j, 72), hl = hash(sl, j, 73);
      const reach = l ? 0.03 + 0.03 * (j >> 1) + 0.02 * hr : willow ? 0.04 + 0.03 * (j >> 1) + 0.02 * hr : 0.07 + 0.075 * (j >> 1) + 0.04 * hr;
      const life = l ? 0.5 + 0.4 * hl : willow ? 1.1 + 0.4 * hl : 0.75 + 0.65 * hl;
      celebrateFly(q, o, j, apex, reach, e, b, willow ? 0.11 : 0.05, willow ? 0.06 : 0.03, willow ? 0.012 : 0.006, tk);
      if (b < life) {
        q[o + 20 + j] = (b > life * 0.6 && hash(sl, j, 80 + tick) < 0.4) ? 0 : 1;
      } else if (!l && b < life + 0.35 && hash(sl, j, 400 + tg) < 0.5) {
        q[o + 20 + j] = 1;
        q[o + 8 + j] += (hash(sl, j, 500 + tg) - 0.5) * 0.02;
        q[o + 32 + j] = 0;
      }
    }
  }
  let lo = 2, hi = -1;
  for (let j = 0; j < CB_N; j++) {
    if (!(q[o + 20 + j] > 0)) continue;
    const p = q[o + 8 + j], t = q[o + 32 + j];
    const a0 = (t < 0 ? p + t : p) - h, a1 = (t > 0 ? p + t : p) + h;
    if (a0 < lo) lo = a0;
    if (a1 > hi) hi = a1;
  }
  q[o + 5] = lo; q[o + 6] = hi;
}
function celebrateFrame(c) {
  const q = CBQ;
  const idx = Math.floor(c.gx * (c.gn - 1) + 0.5);
  const u = c.t / CB_SLOT - 0.5 * idx;
  const slot = Math.floor(u);
  const x = frac(0.17 * (slot - Math.floor(slot / 600) * 600) + 0.31 * idx);
  base(c, x, CBC);
  q[0] = CBC[0]; q[1] = CBC[1]; q[2] = CBC[2];
  if (c.color) {
    for (let ch = 0; ch < 3; ch++) q[3 + ch] = q[ch] + (HOT[ch] - q[ch]) * 0.2;
  } else {
    base(c, frac(x + 0.37), CBC);
    q[3] = CBC[0]; q[4] = CBC[1]; q[5] = CBC[2];
  }
  let cost = q[0] * q[0] + q[1] * q[1] + q[2] * q[2];
  const cost2 = q[3] * q[3] + q[4] * q[4] + q[5] * q[5];
  if (cost2 > cost) cost = cost2;
  q[6] = 0.003 * (cost > 1 ? 1 / cost : 1);         // a color that takes more current has shorter sparks
  q[7] = 1 / (0.43 * q[6]);
  for (let l = 0; l < CB_L; l++) celebrateLayer(c, idx, l, q[6], q, 8 + CB_B * l);
  return q;
}
const LD_C = [0, 0, 0];
// e^-q, or 0 once that is below 2.3e-6 (q > 13), as the firmware skips it.
const ldGauss = (q) => (q > 13 ? 0 : Math.exp(-q));

export const EFFECTS = [
  {
    id: 'rainbow', name: 'Rainbow',
    fn(s, i, n, c, out) {
      if (c.color) {
        const v = 0.35 + 0.65 * (0.5 + 0.5 * Math.sin(TAU * (s * 1.2 + c.gx * 0.8 - c.t * 0.25)));
        put(out, c.color, v);
        return;
      }
      hsv(s * 0.55 + c.gx * 0.45 - c.t * 0.11, 1, 1, out);
    },
  },
  {
    id: 'comet', name: 'Comet',
    fn(s, i, n, c, out) {
      const x = c.t / 2.4 - c.gx * 0.22;
      const cyc = Math.floor(x), ph = x - cyc;
      const head = ph * 1.42 - 0.1;
      const d = head - s;
      base(c, cyc * STEP + 0.01, A);
      let v = 0.025;
      if (d >= 0 && d < 0.42) { const k = 1 - d / 0.42; v += k * k * k; }
      put(out, A, v);
      if (d >= 0 && d < 0.025) addWhite(out, (1 - d / 0.025) * 0.75);
    },
  },
  {
    id: 'sparkle', name: 'Sparkle',
    fn(s, i, n, c, out) {
      const rate = c.reduced ? 0.7 : 1.5;
      const gi = Math.floor(i / grain(n));
      const x = c.t * rate + hash(gi, c.k, 11) * 7;
      const slot = Math.floor(x), ph = x - slot;
      base(c, 0.55 + c.t * 0.015, A);
      put(out, A, 0.035);
      if (hash(gi, c.k, slot) > 0.88) {
        const e = Math.pow(1 - ph, 2.4);
        if (!c.color) autoColor(hash(gi, slot, 3), B); else { B[0] = A[0]; B[1] = A[1]; B[2] = A[2]; }
        out[0] += B[0] * e; out[1] += B[1] * e; out[2] += B[2] * e;
        addWhite(out, e * 0.45);
      }
    },
  },
  {
    id: 'breathe', name: 'Breathe',
    fn(s, i, n, c, out) {
      const ph = c.t * 0.2 - c.gx * 0.3;
      const v = Math.pow(0.5 - 0.5 * Math.cos(TAU * ph), 1.7);
      base(c, Math.floor(ph) * STEP + 0.02, A);
      put(out, A, 0.04 + 0.96 * v * (0.8 + 0.2 * s));
    },
  },
  {
    id: 'wipe', name: 'Color Wipe',
    fn(s, i, n, c, out) {
      const x = c.t * 0.3 + c.gx * 0.3;
      const cyc = Math.floor(x), ph = x - cyc;
      const front = ph * 1.12;
      let nr, ng, nb, or, og, ob;
      if (c.color) {
        const on = (cyc & 1) === 0;
        const a = on ? 1 : 0.03, b = on ? 0.03 : 1;
        nr = c.color[0] * a; ng = c.color[1] * a; nb = c.color[2] * a;
        or = c.color[0] * b; og = c.color[1] * b; ob = c.color[2] * b;
      } else {
        const p1 = P[((cyc % 6) + 6) % 6], p0 = P[(((cyc - 1) % 6) + 6) % 6];
        nr = p1[0]; ng = p1[1]; nb = p1[2]; or = p0[0]; og = p0[1]; ob = p0[2];
      }
      const e = clamp((front - s) / 0.03 + 0.5);
      out[0] = or + (nr - or) * e; out[1] = og + (ng - og) * e; out[2] = ob + (nb - ob) * e;
      const d = (s - front) / 0.014;
      addWhite(out, 0.6 * Math.exp(-d * d));
    },
  },
  {
    id: 'pulse', name: 'Pulse',
    fn(s, i, n, c, out) {
      // 0.9 pulses per effect-second; speed slider caps at 2.5x, so at most 2.25 Hz.
      const x = c.t * (c.reduced ? 0.45 : 0.9);
      const cyc = Math.floor(x), ph = x - cyc;
      const env = ph < 0.1 ? Math.sin((ph / 0.1) * Math.PI * 0.5) : Math.exp(-(ph - 0.1) * 4.2);
      base(c, cyc * STEP, A);
      put(out, A, 0.03 + 0.97 * env);
    },
  },
  {
    id: 'chase', name: 'Chase',
    fn(s, i, n, c, out) {
      const x = Math.floor(i / grain(n)) / 9 - c.t * 1.3 - c.gx * 0.8;
      const seg = Math.floor(x), ph = x - seg;
      const v = Math.pow(0.5 + 0.5 * Math.cos(TAU * ph), 5);
      const odd = (seg & 1) !== 0;
      if (c.color) {
        put(out, c.color, v);
        if (odd) { out[0] = out[0] * 0.5 + v * 0.45; out[1] = out[1] * 0.5 + v * 0.45; out[2] = out[2] * 0.5 + v * 0.45; }
      } else {
        autoColor(c.t * 0.02 + (odd ? 0.5 : 0), A);
        put(out, A, v);
      }
    },
  },
  {
    id: 'wave', name: 'Wave',
    fn(s, i, n, c, out) {
      const ph = c.gx * 0.9 - c.t * 0.28;
      const y = 0.5 + 0.34 * Math.sin(TAU * ph);
      const d = (s - y) / 0.1;
      const v = Math.exp(-d * d);
      base(c, c.gx * 0.5 + c.t * 0.03, A);
      put(out, A, v + (s < y ? 0.06 : 0));
      addWhite(out, 0.3 * Math.exp(-d * d * 9));
    },
  },
  {
    id: 'scanner', name: 'Scanner',
    fn(s, i, n, c, out) {
      const w = c.t * 1.25 + c.gx * 2.4;
      const pos = 0.5 + 0.46 * Math.sin(w);
      const vel = Math.cos(w);
      const d = s - pos;
      let v = Math.exp(-(d / 0.035) * (d / 0.035));
      if (d * vel < 0) v += Math.exp(-Math.abs(d) / 0.08) * 0.55;
      base(c, c.gx * 0.35 + c.t * 0.02, A);
      put(out, A, v + 0.02);
    },
  },
  {
    id: 'plasma', name: 'Plasma',
    fn(s, i, n, c, out) {
      const t = c.t;
      const v1 = Math.sin(s * 9 + t * 0.9) + Math.sin(c.gx * 7 - t * 0.6) + Math.sin((s * 1.3 + c.gx) * 6 + t * 0.45);
      const val = 0.3 + 0.7 * (0.5 + 0.5 * Math.sin(v1 * 2.2));
      if (c.color) { put(out, c.color, val); return; }
      hsv(v1 * 0.09 + t * 0.025, 0.95, val, out);
    },
  },
  {
    id: 'confetti', name: 'Confetti',
    fn(s, i, n, c, out) {
      const blk = Math.floor(Math.floor(i / grain(n)) / 6);
      const x = c.t * 0.8 + hash(blk, c.k, 5) * 4;
      const slot = Math.floor(x), ph = x - slot;
      if (hash(blk, c.k, slot) > 0.45) {
        const env = Math.pow(Math.sin(Math.PI * ph), 2);
        if (c.color) {
          const wm = hash(blk, slot, 2) * 0.5;
          put(out, c.color, env * (1 - wm)); addWhite(out, env * wm);
        } else put(out, P[Math.floor(hash(blk, slot, 9) * 6)], env);
      } else { out[0] = out[1] = out[2] = 0.015; }
    },
  },
  // The next four travel from stick to stick. They use the stick's place in the line (gx) and the
  // number of sticks (gn); with one stick they still run, on that stick alone.
  {
    id: 'relay', name: 'Relay',
    fn(s, i, n, c, out) {
      const gn = c.gn > 1 ? c.gn : 1, idx = Math.floor(c.gx * (gn - 1) + 0.5);
      const span = gn < 3 ? 3 : gn;                       // never fewer than three steps, so one stick cannot flash fast
      const y = c.t * (c.reduced ? 1 : 2) / span - (idx + 0.5) / span + 0.5;
      const m = Math.floor(y);
      const u = (y - m - 0.5) * span;                     // steps since the light was centred on this stick
      const v = Math.exp(-u * u * 3.2);
      base(c, m * STEP + 0.02, A);
      put(out, A, 0.03 + 0.97 * v);
      const d = (s - (u + 0.5)) / 0.06;                   // a bright edge runs up the stick as the light passes
      addWhite(out, 0.5 * v * Math.exp(-d * d));
    },
  },
  {
    id: 'snake', name: 'Snake',
    fn(s, i, n, c, out) {
      const gn = c.gn > 1 ? c.gn : 1, idx = Math.floor(c.gx * (gn - 1) + 0.5);
      const coord = idx + ((idx & 1) !== 0 ? 1 - s : s);  // up one stick, down the next
      const y = (c.t * 1.1 - coord) / gn;
      const lap = Math.floor(y);
      const d = (y - lap) * gn;                           // how far behind the head, in sticks
      base(c, lap * STEP + 0.03, A);
      let v = 0.02;
      if (d < 0.7) { const k = 1 - d / 0.7; v += k * k * k; }
      put(out, A, v);
      if (d < 0.03) addWhite(out, (1 - d / 0.03) * 0.7);
    },
  },
  {
    id: 'pingpong', name: 'Ping Pong',
    fn(s, i, n, c, out) {
      const gn = c.gn > 1 ? c.gn : 1;
      const dx = (c.gx - (0.5 - 0.5 * Math.cos(c.t * 0.9))) * (gn - 1);
      const dy = (s - (0.1 + 0.8 * Math.abs(Math.sin(c.t * 2.7)))) / 0.08;
      const near = Math.exp(-dx * dx * 1.6);
      base(c, c.t * 0.03, A);
      put(out, A, 0.02 + near * Math.exp(-dy * dy));
      addWhite(out, 0.35 * near * Math.exp(-dy * dy * 6));
    },
  },
  {
    id: 'ripple', name: 'Ripple',
    fn(s, i, n, c, out) {
      const x = (c.gx - 0.5) * 1.3, y = s - 0.5;
      const r = Math.sqrt(x * x + y * y);                 // distance from the middle of the line
      const w = 0.5 + 0.5 * Math.cos(TAU * (r * 2.4 - c.t * 0.45));
      const v = w * w * w * w * (1 - 0.45 * r);
      base(c, c.t * 0.03 - r * 0.35, A);
      put(out, A, 0.03 + v);
      addWhite(out, 0.25 * v * v * v);
    },
  },
  {
    id: 'rain', name: 'Rain',
    fn(s, i, n, c, out) {
      out[0] = out[1] = out[2] = 0.012;
      for (let j = 0; j < 4; j++) {
        const x = c.t * (0.45 + 0.35 * hash(j, c.k, 21)) + hash(j, c.k, 22) * 5;
        const cyc = Math.floor(x);
        const d = s - (1.15 - (x - cyc) * 1.45);          // above the falling head
        if (d < 0 || d >= 0.2) continue;
        const e = 1 - d / 0.2;
        const col = c.color || P[Math.min(5, Math.floor(hash(j, cyc, c.k + 31) * 6))];
        out[0] += col[0] * e * e; out[1] += col[1] * e * e; out[2] += col[2] * e * e;
        if (d < 0.02) addWhite(out, (1 - d / 0.02) * 0.6);
      }
    },
  },
  {
    id: 'aurora', name: 'Aurora',
    fn(s, i, n, c, out) {
      const a = noise2(s * 3 - c.t * 0.18, c.k * 2.3 + c.gx * 1.5 + c.t * 0.07);
      const b = noise2(s * 1.6 + c.t * 0.09, c.gx * 2 + 11.5);
      let v = clamp(a * 1.5 - 0.2);
      v = 0.04 + 0.96 * v * v * (3 - 2 * v);
      if (c.color) { put(out, c.color, v); addWhite(out, 0.15 * v * b); return; }
      hsv(0.3 + 0.45 * b, 0.9, v, out);                   // green through cyan to violet
    },
  },
  {
    id: 'stack', name: 'Stack',
    fn(s, i, n, c, out) {
      // Eight blocks fall one at a time and pile up from the bottom; the full stick holds, then fades.
      const x = c.t * 1.2 + c.gx * 2;
      const cyc = Math.floor(x / 10);
      let u = x - cyc * 10;
      if (u < 0) u = 0;
      let blk = Math.floor(s * 8);
      if (blk > 7) blk = 7;
      const edge = s * 8 - blk > 0.86 ? 0.25 : 1;         // a dim line between blocks
      let lit = 0, which = blk;
      if (u >= 8) lit = (u < 9 ? 1 : 10 - u) * edge;
      else {
        const b = Math.floor(u), ph = u - b;
        if (blk < b) lit = edge;
        else {
          const low = 1 - ph * ph * (1 - b / 8);          // bottom of the falling block
          if (s >= low && s < low + 0.125) { lit = 1; which = b; }
        }
      }
      if (lit <= 0) { out[0] = out[1] = out[2] = 0.015; return; }
      if (c.color) put(out, c.color, lit * ((which & 1) !== 0 ? 0.55 : 1));
      else put(out, P[(((which + cyc) % 6) + 6) % 6], lit);
    },
  },
  {
    id: 'stripes', name: 'Stripes',
    fn(s, i, n, c, out) {
      const x = s * 5 + c.gx * 0.5 - c.t * 0.5;
      const e = clamp((Math.abs(x - Math.floor(x) - 0.5) - 0.25) / 0.05 + 0.5);
      base(c, c.t * 0.02 + c.gx * 0.1, A);
      if (c.color) put(B, c.color, 0.1); else autoColor(c.t * 0.02 + c.gx * 0.1 + 0.5, B);
      out[0] = B[0] + (A[0] - B[0]) * e; out[1] = B[1] + (A[1] - B[1]) * e; out[2] = B[2] + (A[2] - B[2]) * e;
    },
  },
  {
    // a day cycle; follows the time of day (c.wall)
    id: 'livingday', name: 'Living Day',
    fn(s, i, n, c, out) {
      const q = livingdayFrame(c);
      if (!(q[1] > 0)) { out[0] = out[1] = out[2] = 0; return; }   // the night: dark
      const col = LD_C;
      col[0] = col[1] = col[2] = 0;
      for (let k = 0; k < 2; k++) {                         // the day's movement, then the evening's
        const at = k ? LD_EVE : LD_DAY;
        for (let n = 0; n < 2; n++) {                       // the scene, then the one it is changing to
          const A = q[LD_AMT + 2 * k + n];
          if (A > 0) livingdayScene(q, at, n ? q[3] : q[2], A, q[LD_AMT + 4 + 2 * k + n], s, col);
        }
      }
      const body = q[LD_LVL] * (1 - LD_DUCK * q[11]);       // the rest gives way to the hour's wave
      for (let ch = 0; ch < 3; ch++) col[ch] *= body;
      if (q[11] > 0) {
        const d = s - q[12];
        const w = LD_WAVE * q[11] * q[LD_LVL] * livingdayBody(d < 0 ? -d : d, 0.05, 1 / 0.05);
        col[0] += w; col[1] += 0.61 * w; col[2] += 0.2 * w;
      }
      if (col[0] < LD_TOE) col[0] = col[1] = col[2] = 0;   // too dim to stay gold: left out
      for (let ch = 0; ch < 3; ch++) out[ch] = Math.sqrt(clamp(col[ch]));
    },
  },
  {
    // fireworks drawn for a long stick: few LEDs lit, a notch under full level (see firmware/src/effects.h)
    id: 'celebrate', name: 'Celebrate',
    fn(s, i, n, c, out) {
      const q = celebrateFrame(c);
      out[0] = out[1] = out[2] = 0;
      for (let l = 0; l < CB_L; l++) {
        const o = 8 + CB_B * l, k = 3 * l;
        if (q[o + 1] > 0) {                                   // the rocket
          const back = q[o] - s;
          if (back > -0.004 && back < 0.06) {
            if (back < 0.006) {
              const e = (back < 0 ? (back + 0.004) * 250 : 1) * 0.9;
              out[0] += HOT[0] * e; out[1] += HOT[1] * e; out[2] += HOT[2] * e;
            } else {
              const v = 0.45 - 0.22 * (back * (1 / 0.06));
              out[0] += q[k] * v; out[1] += q[k + 1] * v; out[2] += q[k + 2] * v;
            }
          }
          continue;
        }
        let fl = 0;
        if (q[o + 3] > 0) {                                   // the flash, shrinking
          const d = s < q[o + 2] ? q[o + 2] - s : s - q[o + 2];
          if (d < q[o + 3]) {
            const x = (q[o + 3] - d) * (1 / 0.003);
            fl = x < 1 ? x : 1;
          }
        }
        let m = 0;                                            // sparks of one shell do not add up where they cross
        if (s >= q[o + 5] && s <= q[o + 6])
        for (let j = 0; j < CB_N; j++) {                      // the sparks and their tails
          const lv = q[o + 20 + j];
          if (!(lv > m)) continue;
          const rel = s - q[o + 8 + j], d = rel < 0 ? -rel : rel;
          let v = 0;
          if (d < q[6]) { const x = (q[6] - d) * q[7]; v = x < 1 ? x : 1; }
          const tl = q[o + 32 + j];
          if (tl > 0 ? (rel > 0 && rel < tl) : (rel < 0 && rel > tl)) {
            const tv = 0.7 - 0.2 * (rel / tl);
            if (tv > v) v = tv;
          }
          v *= lv;
          if (v > m) m = v;
        }
        m *= CB_LV;
        for (let ch = 0; ch < 3; ch++) {
          const a = (q[k + ch] + (HOT[ch] - q[k + ch]) * q[o + 4]) * m, f = HOT[ch] * fl;
          out[ch] += a > f ? a : f;
        }
      }
      for (let ch = 0; ch < 3; ch++) if (out[ch] > 1) out[ch] = 1;
    },
  },
  {
    id: 'fire', name: 'Fire',
    fn(s, i, n, c, out) {
      const nz = noise2(s * 5.5 - c.t * 1.7, c.k * 3.1 + c.gx * 2 + c.t * 0.3) * 0.65 +
        noise2(s * 13 - c.t * 3.2, c.k * 5.7 + 40) * 0.35;
      const h = clamp(nz * 1.45 - s * 1.05 + 0.12);
      if (c.color) {
        if (h < 0.65) put(out, c.color, Math.pow(h / 0.65, 1.4));
        else { put(out, c.color, 1); addWhite(out, (h - 0.65) * 1.4); }
        return;
      }
      out[0] = clamp(h * 2.3);
      out[1] = Math.pow(clamp(h * 2.3 - 0.85), 1.3) * 0.75;
      out[2] = clamp(h * 2.3 - 1.75) * 0.6;
    },
  },
  // The holiday set: calm scenes to leave on in low light. Each has its own colors, so the color
  // setting does not change them. No whole-stick flashing: the quick things are single dots that
  // sparkle (0.9.13) and, in New Year, a small firework now and then.
  {
    id: 'harvest', name: 'Thanksgiving', group: 'holiday',
    fn(s, i, n, c, out) {
      // deep red, rust, amber and gold drifting up the stick, with gold sparkles
      const a = noise2(s * 1.6 - c.t * 0.15, c.k * 2.3 + c.gx * 1.5 + c.t * 0.09);
      const b = noise2(s * 2.4 + c.t * 0.12, c.gx * 2 + c.k * 1.3 + 5.5);
      ramp(HARVEST, 4, soft(a), A);
      put(out, A, 0.4 + 0.6 * soft(b));
      let w = glint(c, Math.floor(i / grain(n)), 1.2, 0.94, 43);
      if (w > 0) { w = w * w; w = w * w; out[0] += w; out[1] += w * 0.7; out[2] += w * 0.25; }
    },
  },
  {
    id: 'candle', name: 'Candlelight', group: 'holiday',
    fn(s, i, n, c, out) {
      // a warm glow that wavers a little, each stick in its own time, with soft embers
      const f = 0.62 + 0.26 * noise2(c.t * 0.9, c.k * 7.1 + 3) + 0.12 * noise2(c.t * 2.3, c.k * 3.3 + 9);
      const sh = 0.7 + 0.3 * noise2(s * 3 - c.t * 0.6, c.k * 5.7 + 40);
      const v = f * sh;
      out[0] = v; out[1] = v * (0.36 + 0.14 * f); out[2] = v * 0.06;
      let w = glint(c, Math.floor(i / grain(n)), 0.9, 0.95, 47);
      if (w > 0) { w = w * w * 0.7; out[0] += w; out[1] += w * 0.45; out[2] += w * 0.05; }
    },
  },
  {
    id: 'halloween', name: 'Halloween', group: 'holiday',
    fn(s, i, n, c, out) {
      // purple and orange fog, with a faint green wisp now and then
      const a = noise2(s * 1.8 - c.t * 0.06, c.k * 2.3 + c.gx * 1.5 + c.t * 0.035);
      const b = noise2(s * 2.6 + c.t * 0.05, c.gx * 2 + c.k * 1.3 + 5.5);
      const g = noise2(s * 2 + c.t * 0.11, c.gx * 3 + c.k * 1.7 + 30);
      ramp(SPOOKY, 3, soft(a), A);
      put(out, A, 0.35 + 0.65 * soft(b));
      if (g > 0.7) { const w = (g - 0.7) * 2.2; out[0] += 0.15 * w; out[1] += 0.9 * w; out[2] += 0.04 * w; }
    },
  },
  {
    id: 'christmas', name: 'Christmas', group: 'holiday',
    fn(s, i, n, c, out) {
      // soft red and green bands drifting up, with quick warm white-gold sparkles
      const x = s * 2.5 + frac(c.gx * 0.5 - c.t * 0.16);   // the drift modulo one band, as the firmware
      const e = clamp((Math.abs(x - Math.floor(x) - 0.5) - 0.25) / 0.2 + 0.5);
      const m = e * e * (3 - 2 * e);
      const v = 0.7 + 0.3 * noise2(s * 3 + c.t * 0.06, c.k * 1.9 + 12);
      out[0] = (0.02 + 0.98 * m) * v; out[1] = (0.62 - 0.6 * m) * v; out[2] = (0.07 - 0.05 * m) * v;
      const gi = Math.floor(i / grain(n));
      const y = c.t * 1.4 + hash(gi, c.k, 41) * 8;
      const slot = Math.floor(y);
      if (hash(gi, c.k + 57, slot) > 0.93) {
        let w = Math.sin(Math.PI * (y - slot));
        w = w * w; w = w * w;                               // sin^4: a quick rise and fall
        out[0] += w; out[1] += w * 0.85; out[2] += w * 0.55;
      }
    },
  },
  {
    id: 'snow', name: 'Snowfall', group: 'holiday',
    fn(s, i, n, c, out) {
      // pale flakes drifting down a deep blue night
      const v = 0.6 + 0.4 * noise2(s * 2 + c.t * 0.05, c.k * 2.1 + c.gx * 1.5 + 8);
      out[0] = 0.02 * v; out[1] = 0.05 * v; out[2] = 0.24 * v;
      for (let j = 0; j < 5; j++) {
        const x = c.t * (0.06 + 0.05 * hash(j, c.k, 61)) + hash(j, c.k, 62) * 5;
        const cyc = Math.floor(x);
        const d = (s - (1.1 - (x - cyc) * 1.2)) / 0.022;
        if (d < -3 || d > 3) continue;
        const e = Math.exp(-d * d) * (0.55 + 0.45 * hash(j, cyc, c.k + 63));
        out[0] += 0.8 * e; out[1] += 0.9 * e; out[2] += e;
      }
    },
  },
  {
    id: 'valentine', name: 'Valentine', group: 'holiday',
    fn(s, i, n, c, out) {
      // reds, rose and pink, swelling along the line, with pink sparkles
      const a = noise2(s * 1.6 - c.t * 0.15, c.k * 2.3 + c.gx * 1.5 + c.t * 0.09);
      const b = noise2(s * 2.4 + c.t * 0.12, c.gx * 2 + c.k * 1.3 + 5.5);
      ramp(ROSES, 4, soft(a), A);
      const swell = 0.75 + 0.25 * Math.sin(TAU * (frac(c.t * 0.2 - c.gx * 0.3) - s * 0.3));   // modulo one turn, as the firmware
      put(out, A, (0.45 + 0.55 * soft(b)) * swell);
      let w = glint(c, Math.floor(i / grain(n)), 1.2, 0.94, 49);
      if (w > 0) { w = w * w; w = w * w; out[0] += w; out[1] += w * 0.55; out[2] += w * 0.7; }
    },
  },
  {
    id: 'newyear', name: 'New Year', group: 'holiday',
    fn(s, i, n, c, out) {
      // amber and gold bands drifting up, gold sparkles, and now and then a firework: each stick has
      // slots of 7 s, offset by its own hash; a slot fires with chance 0.6, at 0.3..0.9 of the stick,
      // 0..4 s in. A burst lasts 1.2 s: a white-gold flash and a ring running out at 0.5 a second.
      const x = s * 2 + frac(c.gx * 0.5 - c.t * 0.12);
      const e = clamp((Math.abs(x - Math.floor(x) - 0.5) - 0.25) / 0.2 + 0.5);
      const m = e * e * (3 - 2 * e);
      const v = 0.6 * (0.7 + 0.3 * noise2(s * 3 + c.t * 0.06, c.k * 3.1 + c.gx * 2));
      out[0] = v; out[1] = (0.4 + 0.32 * m) * v; out[2] = 0.12 * m * v;   // amber (1, 0.4, 0) to gold (1, 0.72, 0.12)
      let w = glint(c, Math.floor(i / grain(n)), 1.4, 0.93, 51);
      if (w > 0) { w = w * w; w = w * w; out[0] += w; out[1] += w * 0.85; out[2] += w * 0.55; }
      const u = c.t / 7 + hash(c.k, 91, 5);
      const slot = Math.floor(u);
      if (!(hash(slot, c.k, 92) < 0.6)) return;
      const age = (u - slot) * 7 - 4 * hash(slot, c.k, 94);
      if (!(age >= 0 && age < 1.2)) return;
      const p = 0.3 + 0.6 * hash(slot, c.k, 93);
      const d = Math.abs(s - p);
      if (d < 0.12) {
        const z = d / 0.04;
        const g = Math.exp(-age * 6) * Math.exp(-z * z);
        out[0] += g; out[1] += g * 0.9; out[2] += g * 0.7;
      }
      const r = (d - age * 0.5) / 0.039;
      if (r > -3 && r < 3) {
        const f = 1 - age / 1.2;
        const g = f * f * Math.exp(-r * r);
        out[0] += g; out[1] += g * 0.85; out[2] += g * 0.55;
      }
    },
  },
  {
    // For showing that the sticks keep time with each other: one comet from the bottom to the
    // top, over and over, drawn exactly the same on every stick whatever its place or number.
    // It is started from the Sync block in the app, not from the effect grid.
    id: 'insync', name: 'Sync check', group: 'sync',
    fn(s, i, n, c, out) {
      const x = c.t / 2.4;
      const cyc = Math.floor(x), ph = x - cyc;
      const d = ph * 1.42 - 0.1 - s;
      base(c, cyc * STEP + 0.01, A);
      let v = 0.025;
      if (d >= 0 && d < 0.42) { const k = 1 - d / 0.42; v += k * k * k; }
      put(out, A, v);
      if (d >= 0 && d < 0.025) addWhite(out, (1 - d / 0.025) * 0.75);
    },
  },
  // The music set: driven by the beats the listening stick hears (bn, ba, bl). Shown in the app
  // only while Audio is on. With no beat for 2 s each settles into a dim, slow idle look.
  {
    id: 'thump', name: 'Thump', group: 'audio',
    fn(s, i, n, c, out) {
      // a soft burst from the middle of the stick out to both ends on each beat, over a low glow
      const ba = c.ba || NO_BEATS, bl = c.bl || NO_LEVELS, bn = c.bn | 0;
      const q = quiet(ba[0]);
      glowCol(c, ba[0], bn, M1);
      put(out, M1, 0.1 + (idleLevel(c, s) - 0.1) * q);
      const d = Math.abs(s - 0.5);
      const lag = c.gn > 1 ? Math.abs(c.gx - 0.5) * 0.12 : 0;   // middle sticks of the line first
      const speed = c.reduced ? 0.6 : 1.1, amp = c.reduced ? 0.45 : 0.9;
      for (let j = 0; j < 4; j++) {
        const a = ba[j] - lag;
        if (a <= 0 || a >= 1.2) continue;
        const reach = a * speed * (0.7 + 0.3 * clamp(bl[j]));   // a stronger beat travels further
        const x = (d - reach) / 0.09;
        const shape = d < reach ? 0.45 + 0.55 * Math.exp(-x * x) : Math.exp(-x * x);
        addCol(out, beatCol(c, bn - j, M2), amp * level(bl[j]) * beatEnv(a, 0.04, 0.3) * (1 - a / 1.2) * shape);
        const dk = d / 0.06;                                    // a white-hot core at the middle as it hits
        addWhite(out, (c.reduced ? 0.2 : 0.5) * level(bl[j]) * beatEnv(a, 0.03, 0.09) * Math.exp(-dk * dk));
      }
    },
  },
  {
    id: 'meter', name: 'Meter', group: 'audio',
    fn(s, i, n, c, out) {
      // a level bar from the bottom, kicked up by each beat; a brighter cap falls more slowly
      const ba = c.ba || NO_BEATS, bl = c.bl || NO_LEVELS, bn = c.bn | 0;
      const q = quiet(ba[0]);
      const top = c.reduced ? 0.55 : 0.95, g = c.reduced ? 2.2 : 3.6, gc = c.reduced ? 0.8 : 1.3;
      let h = 0.05 + 0.07 * q * (0.85 + 0.15 * Math.sin(TAU * (c.t * 0.1 + c.gx * 0.3)));
      let cap = h;
      for (let j = 0; j < 4; j++) {
        const a = ba[j];
        if (a <= 0 || a >= 2) continue;
        const peak = top * (0.35 + 0.65 * clamp(bl[j])) * (0.85 + 0.15 * hash(bn - j, c.k, 17)) * smooth01(a / 0.05);
        const fa = Math.max(0, a - 0.06), fc = Math.max(0, a - 0.3);
        const hj = peak - 0.5 * g * fa * fa, cj = peak - 0.5 * gc * fc * fc;
        if (hj > h) h = hj;
        if (cj > cap) cap = cj;
      }
      glowCol(c, ba[0], bn, M1);
      const w = clamp(s * s * 0.8);                             // hotter toward the top
      M1[0] += (HOT[0] - M1[0]) * w; M1[1] += (HOT[1] - M1[1]) * w; M1[2] += (HOT[2] - M1[2]) * w;
      const fill = clamp((h - s) / 0.025 + 0.5);
      // the bar is cut into fourteen segments, like the lamps of a level meter
      const seg = 0.72 + 0.28 * smooth01((0.5 - Math.abs(frac(s * 14) - 0.5)) / 0.12);
      put(out, M1, 0.03 + (c.reduced ? 0.6 : 0.85) * fill * seg);
      const de = (s - h) / 0.03;                                // the top of the bar flares as the beat kicks it
      addWhite(out, (c.reduced ? 0.12 : 0.35) * beatEnv(ba[0], 0.03, 0.15) * Math.exp(-de * de));
      const dc = (s - cap) / 0.018;
      const cv = 0.55 * Math.exp(-dc * dc);
      addCol(out, M1, cv);
      addWhite(out, cv * 0.45);
    },
  },
  {
    id: 'sparks', name: 'Sparks', group: 'audio',
    fn(s, i, n, c, out) {
      // each beat throws a new set of sparkles that twinkle out over about half a second
      const ba = c.ba || NO_BEATS, bl = c.bl || NO_LEVELS, bn = c.bn | 0;
      const q = quiet(ba[0]);
      glowCol(c, ba[0], bn, M1);
      // the glow behind the sparks lifts with each beat
      const b0 = 0.05 + (c.reduced ? 0.05 : 0.13) * beatEnv(ba[0], 0.04, 0.22) * level(bl[0]);
      put(out, M1, b0 + (idleLevel(c, s) - b0) * q);
      const thr = c.reduced ? 0.9 : 0.8, thr3 = c.reduced ? 0.96 : 0.9;
      const gi = Math.floor(i / grain(n));
      const i3 = Math.floor(gi / 3);
      for (let j = 0; j < 3; j++) {
        const a = ba[j];
        if (a <= 0 || a >= 0.6) continue;
        const b = bn - j;
        if (hash(gi, c.k + 101, b) >= thr) {
          const h2 = hash(gi, b, 7);
          const life = 0.6 * (0.7 + 0.3 * h2);
          const f = clamp(1 - a / life);
          let e = smooth01(a / 0.035) * f * f * level(bl[j]);
          if (!c.reduced) e *= 0.75 + 0.25 * Math.cos(a * 38 + h2 * 6);
          const col = c.color || P[Math.min(5, Math.floor(hash(gi, b, 9) * 6))];
          addCol(out, col, e);
          addWhite(out, e * 0.3);
        }
        // fewer, larger embers, three LEDs wide, that go out sooner
        if (hash(i3, c.k + 131, b) >= thr3) {
          const f3 = clamp(1 - a / 0.42);
          const e3 = 0.6 * smooth01(a / 0.035) * f3 * f3 * level(bl[j]);
          const col3 = c.color || P[Math.min(5, Math.floor(hash(i3, b, 11) * 6))];
          addCol(out, col3, e3);
        }
      }
    },
  },
  {
    id: 'hop', name: 'Hop', group: 'audio',
    fn(s, i, n, c, out) {
      // Two blocks play tag. On one beat the first springs across the stick and bumps into the
      // second, which rocks back with a spark where they touch; on the next beat the second leaps
      // away to a new place, and the first leans after it.
      const ba = c.ba || NO_BEATS, bl = c.bl || NO_LEVELS, bn = c.bn | 0;
      const a = ba[0], q = quiet(a);
      const p = Math.floor(bn / 2), odd = bn - 2 * p;
      const T = c.reduced ? 0.35 : 0.2;
      const x = clamp(a / T), x1 = x - 1;
      const m = c.reduced ? smooth01(x) : 1 + 2.2 * x1 * x1 * x1 + 1.2 * x1 * x1;   // a little past the mark, then back
      const mc = clamp(m);
      // where the second block stands in the pair of beats before, in this one, and in the next
      const hb0 = tagSpot(p - 1, c.k), hb1 = tagSpot(p, c.k), hb2 = tagSpot(p + 1, c.k);
      // the first block stops beside the second, on the side it came from
      const side = hb0 > hb1 ? 1 : -1, sideBefore = tagSpot(p - 2, c.k) > hb0 ? 1 : -1;
      const aPrev = hb0 + sideBefore * TAG_GAP, aNow = hb1 + side * TAG_GAP;
      const hit = T * 0.7;                                     // when they touch
      let posA, posB, hwA = 0.07, hwB = 0.07, old;
      if (!odd) {
        posA = aPrev + (aNow - aPrev) * m; posB = hb1; old = aPrev;
        if (!c.reduced) {
          hwA += 0.07 * Math.sin(Math.PI * x) * Math.abs(aNow - aPrev);            // it stretches while it travels
          if (a > hit) posB -= side * 0.035 * Math.sin((a - hit) * 20) * Math.exp(-(a - hit) / 0.18);   // the bumped one rocks
        }
      } else {
        posB = hb1 + (hb2 - hb1) * m; posA = aNow; old = hb1;
        if (!c.reduced) {
          hwB += 0.07 * Math.sin(Math.PI * x) * Math.abs(hb2 - hb1);
          posA += (hb2 > aNow ? 1 : -1) * 0.02 * beatEnv(a, 0.06, 0.25);           // the other leans after it
        }
      }
      // each keeps its own color and takes the next one as it moves
      if (c.color) {
        M1[0] = c.color[0]; M1[1] = c.color[1]; M1[2] = c.color[2];
        M2[0] = c.color[0] + (1 - c.color[0]) * 0.6; M2[1] = c.color[1] + (1 - c.color[1]) * 0.6; M2[2] = c.color[2] + (1 - c.color[2]) * 0.6;
      } else {
        const ca0 = pal(odd ? p : p - 1), ca1 = pal(p), fa = odd ? 1 : mc;
        const cb0 = pal(p + 3), cb1 = pal(odd ? p + 4 : p + 3), fb = odd ? mc : 1;
        for (let ch = 0; ch < 3; ch++) { M1[ch] = ca0[ch] + (ca1[ch] - ca0[ch]) * fa; M2[ch] = cb0[ch] + (cb1[ch] - cb0[ch]) * fb; }
        if (q > 0) {
          autoColor(c.t * 0.02 + c.gx * 0.15, A);
          autoColor(c.t * 0.02 + c.gx * 0.15 + 0.5, B);
          for (let ch = 0; ch < 3; ch++) { M1[ch] += (A[ch] - M1[ch]) * q; M2[ch] += (B[ch] - M2[ch]) * q; }
        }
      }
      const flare = beatEnv(a, 0.04, 0.35) * level(bl[0]) * (c.reduced ? 0.2 : 0.45);
      const idle = 0.22 + 0.05 * Math.sin(TAU * (c.t * 0.12 + c.gx * 0.3));
      const fA = odd ? 0 : flare, fB = odd ? flare : 0;
      const vA = 0.5 + fA + (idle - 0.5 - fA) * q, vB = 0.5 + fB + (idle - 0.5 - fB) * q;
      const wA = clamp((hwA - Math.abs(s - posA)) / 0.02 + 0.5), wB = clamp((hwB - Math.abs(s - posB)) / 0.02 + 0.5);
      out[0] = M1[0] * (0.02 + vA * wA) + M2[0] * (0.02 + vB * wB);
      out[1] = M1[1] * (0.02 + vA * wA) + M2[1] * (0.02 + vB * wB);
      out[2] = M1[2] * (0.02 + vA * wA) + M2[2] * (0.02 + vB * wB);
      // a short trail where the mover was
      const wt = clamp((0.07 - Math.abs(s - old)) / 0.02 + 0.5) * (1 - (odd ? wB : wA)) * 0.35 * mc * Math.exp(-a / 0.25);
      if (wt > 0) addCol(out, odd ? M2 : M1, wt);
      if (!c.reduced) {
        if (!odd) {
          const ds = (s - (hb1 + side * TAG_GAP * 0.5)) / 0.035;                   // the spark where they touch
          addWhite(out, 0.9 * beatEnv(a - hit, 0.02, 0.1) * Math.exp(-ds * ds) * (1 - q));
        } else addWhite(out, wB * 0.25 * beatEnv(a - T * 0.8, 0.03, 0.12) * (1 - q));   // a flash as the leaper lands
      }
    },
  },
  {
    id: 'beatrelay', name: 'Beat Relay', group: 'audio',
    fn(s, i, n, c, out) {
      // the beat is passed along the line, one stick per beat; one stick alone: its two halves take turns
      const ba = c.ba || NO_BEATS, bl = c.bl || NO_LEVELS, bn = c.bn | 0;
      const gn = c.gn > 1 ? c.gn : 1, idx = Math.floor(c.gx * (gn - 1) + 0.5);
      const q = quiet(ba[0]);
      glowCol(c, ba[0], bn, M1);
      put(out, M1, 0.06 + (idleLevel(c, s) - 0.06) * q);
      const upper = smooth01((s - 0.5) / 0.06 + 0.5);
      const amp = c.reduced ? 0.55 : 0.95;
      for (let j = 0; j < 4; j++) {
        const a = ba[j];
        if (a <= 0 || a >= 1.6) continue;
        const b = bn - j;
        let w;
        if (gn > 1) w = ((b % gn) + gn) % gn === idx ? 1 : 0;
        else w = ((b % 2) + 2) % 2 === 1 ? upper : 1 - upper;
        if (w <= 0) continue;
        // the light is poured in rather than switched on: from the middle of a stick on its own,
        // from the bottom or the top by turns on a stick in a line
        const even = ((b % 2) + 2) % 2 === 0;
        const from = gn > 1 ? (even ? s : 1 - s) : Math.abs(s - 0.5) * 2;
        const front = a / 0.11;
        w *= clamp((front - from) / 0.08 + 0.5);
        addCol(out, beatCol(c, b, M2), amp * level(bl[j]) * beatEnv(a, 0.05, 0.4) * (1 - a / 1.6) * w);
        const df = (from - front) / 0.06;                       // a pale edge on the front as it pours
        if (front < 1.3) addWhite(out, (c.reduced ? 0.1 : 0.3) * level(bl[j]) * w * Math.exp(-df * df));
      }
    },
  },
  {
    id: 'beatripple', name: 'Beat Ripple', group: 'audio',
    fn(s, i, n, c, out) {
      // each beat sends a ring of light from the bottom to the top, fading as it climbs
      const ba = c.ba || NO_BEATS, bl = c.bl || NO_LEVELS, bn = c.bn | 0;
      const q = quiet(ba[0]);
      glowCol(c, ba[0], bn, M1);
      put(out, M1, 0.05 + (idleLevel(c, s) - 0.05) * q);
      const lag = c.gn > 1 ? c.gx * 0.18 : 0;                    // sweeps across the line
      const travel = c.reduced ? 1.3 : 0.9, wd = c.reduced ? 0.09 : 0.06, amp = c.reduced ? 0.5 : 0.95;
      for (let j = 0; j < 4; j++) {
        const a = ba[j] - lag;
        if (a <= 0 || a >= travel * 1.25) continue;
        const pos = a / travel;
        const x = (s - pos) / (s < pos ? wd * 2.5 : wd);         // a longer tail below the ring
        const v = amp * level(bl[j]) * smooth01(a / 0.04) * clamp(1 - pos / 1.25) * Math.exp(-x * x);
        addCol(out, beatCol(c, bn - j, M2), v);
        addWhite(out, v * 0.35 * clamp(1 - pos / 0.5));         // the ring leaves the bottom white-hot
        const dfo = s / 0.07;                                   // the foot of the stick flares as the ring leaves
        addCol(out, M2, (c.reduced ? 0.2 : 0.5) * level(bl[j]) * beatEnv(a, 0.03, 0.12) * Math.exp(-dfo * dfo));
        if (pos > 1) {                                          // and the top glows as the ring goes out of it
          const dt = (1 - s) / 0.08;
          addCol(out, M2, amp * 0.6 * level(bl[j]) * clamp(1 - (pos - 1) / 0.25) * Math.exp(-dt * dt));
        }
      }
    },
  },
];

// Cues play once, over whatever effect is showing. Each stick starts its part a little later than
// the one before, so the light travels along the line. The firmware has the same code.
//   e     seconds since the cue started
//   idx   this stick's place in the line, 0 = leftmost; gn = how many sticks
//   col   the color to draw in; the pixel is added to out
export const CUES = [
  { id: 'run', name: 'Run' },       // a fast comet up each stick, one stick after another
  { id: 'wave', name: 'Wave' },     // a wide soft band rolls up each stick, a quick wave along the line
  { id: 'burst', name: 'Burst' },   // from the middle of each stick out to both ends, middle sticks first
  { id: 'pop', name: 'Pop' },       // every stick at once, then it fades
];
// Each looks different on a single stick too: Run is a comet, Wave a soft band, Burst opens from the middle.
const CUE_STEP = [0.45, 0.17, 0.22], CUE_SPEED = [2.2, 1.0, 1.6];
const WAVE_TRAVEL = 1.7;   // the band starts 0.35 below the stick and ends 0.35 above it

export function cueLength(kind, gn) {
  if (kind === 3) return 1.2;
  const steps = kind === 2 ? (gn - 1) * 0.5 : gn - 1;
  return steps * CUE_STEP[kind] + (kind === 1 ? WAVE_TRAVEL : 1.44) / CUE_SPEED[kind];
}

export function cuePixel(kind, e, s, idx, gn, col, out) {
  if (e < 0) return;
  if (kind === 3) {
    const v = e < 1.2 ? Math.exp(-e * 4) * 1.2 : 0;
    out[0] += col[0] * v; out[1] += col[1] * v; out[2] += col[2] * v;
    return;
  }
  const steps = kind === 2 ? Math.abs(idx - (gn - 1) * 0.5) : idx;
  const go = (e - steps * CUE_STEP[kind]) * CUE_SPEED[kind];
  if (kind === 1) {
    if (go < 0 || go > WAVE_TRAVEL) return;
    const b = (s - (go - 0.35)) / 0.17;
    const v = Math.exp(-b * b);
    out[0] += col[0] * v; out[1] += col[1] * v; out[2] += col[2] * v;
    return;
  }
  const at = kind === 2 ? Math.abs(s - 0.5) * 2 : s;                       // Burst measures from the middle of the stick
  const d = -0.04 + go - at;                                               // how far behind the comet's head
  if (d < 0 || d > 0.34) return;
  let w = 1 - d / 0.34;
  w = w * w * w * 1.25;
  const hot = d < 0.03 ? (1 - d / 0.03) * 0.9 : 0;
  out[0] += col[0] * w + hot; out[1] += col[1] * w + hot; out[2] += col[2] * w + hot;
}

// The show effects (js/showlib.js) are effects too, listed apart: EFFECTS stays the list the
// firmware's src/effects.h mirrors.
export { SHOW_EFFECTS, LIVE_EFFECT };
export const EFFECT_BY_ID = Object.fromEntries([...EFFECTS, ...SHOW_EFFECTS, LIVE_EFFECT].map((e) => [e.id, e]));
