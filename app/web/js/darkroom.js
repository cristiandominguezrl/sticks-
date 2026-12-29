// Dark Room • effects for a dark room. Black is the room: most of the stick is off most of the
// time. Auto is white; a chosen color takes its place. Every stick makes the same move, later the
// further it stands from the middle of the row, and a hit is short with black after it.
// On one stick alone the row's part is folded onto the stick.
// Drawn with Kinetic's strokes and light budget. See darkroom.h for the on-stick implementation.
import { TAU, smooth, hash, hashU, chance } from './fx2.js';
import { drawing, stroke } from './kinetic.js';

const { sin, cos, exp, abs, floor, max, min, PI } = Math;
const ease = (a, b, t) => smooth((t - a) / (b - a));
const frac = (v) => v - floor(v);
const clamp = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);

const WHITE = [1, 0.97, 0.92], CYAN = [0.02, 0.8, 1], EMBER = [1, 0.36, 0.02];
const NO_BEATS = [99, 99, 99, 99], NO_LEVELS = [0, 0, 0, 0];

// How many sticks this one stands from the middle of the row (halves in an even row).
const away = (x, gn) => abs(x - 0.5) * (gn - 1);
// A line one turn of the strip thick: the thinnest thing seen from every side.
const hairOf = (turn) => max(0.9 * turn, 0.008);
// A stroke in its own ink, whatever color is chosen.
function own(f, y, radius, edge, ink, power, pearl = 0) {
  const keep = f.col; f.col = null;
  stroke(f, y, radius, edge, ink, power, pearl);
  f.col = keep;
}
// The whole stick, or a piece of it from lo to hi, hard on.
const block = (f, lo, hi, pearl = 0) => stroke(f, (lo + hi) * 0.5, (hi - lo) * 0.5, 0.006, WHITE, 1, pearl);

// ---------------------------------------------------------------- Swell
// One band rides a slow wave, three hairlines trailing where it has just been. Each stick is a
// little behind its neighbor; twice a minute the delay is pulled to nothing and the row is one line.
export const swell = drawing(24, (f, t, x, gn, turn) => {
  const hair = hairOf(turn);
  const pull = ease(13, 16, t) - ease(19, 22, t);
  const u = t - away(x, gn) * 0.42 * (1 - pull);
  const y = 0.5 + 0.36 * sin(TAU * u / 6);
  stroke(f, y, 0.046 + 0.03 * pull, 0.03, WHITE, 0.62);
  stroke(f, y, hair * 1.3, 0.006, WHITE, 1, 0.5);
  const gap = 0.3 * (1 - 0.8 * pull);
  for (let j = 1; j <= 3; j++) stroke(f, 0.5 + 0.36 * sin(TAU * (u - gap * j) / 6), hair, 0.005, WHITE, 0.62 - 0.1 * j);
});

// ---------------------------------------------------------------- Gather
// Black. A point at the foot of the middle stick, then pairs join from the middle. The points
// climb, the middle first. One hit of every stick at once, and black.
export const gather = drawing(16, (f, t, x, gn, turn) => {
  const half = (gn - 1) * 0.5, dot = max(1.2 * turn, 0.012);
  const solo = gn === 1, m = solo ? 5 : 1;
  if (t >= 12.5 && t < 12.9) { block(f, 0.5 - 0.52 * (1 - ease(12.62, 12.9, t)), 0.5 + 0.52 * (1 - ease(12.62, 12.9, t)), 0.3); return; }
  if (t >= 12.9) return;
  for (let j = 0; j < m; j++) {
    const d = solo ? j * 0.25 : half > 0 ? away(x, gn) / half : 0;   // alone, the points join one above the other
    const join = 0.4 + 4.2 * d;
    const rise = ease(6 + 1.3 * d, 10.2 + 1.3 * d, t);
    const y = 0.035 + (solo ? 0.05 * j + 0.72 * rise : 0.92 * rise);
    const run = 4 * rise * (1 - rise);
    stroke(f, y, dot + 0.035 * run, 0.008, WHITE, ease(join, join + 0.5, t), 0.5 * run);
  }
});

// ---------------------------------------------------------------- Arch
// A short line on each stick; together they draw one line across the row. It bends from an arch
// to a bowl and tips to a slope, and where it bends hardest the line opens into three.
export const arch = drawing(24, (f, t, x, gn, turn) => {
  const hair = hairOf(turn), solo = gn === 1, m = solo ? 5 : 1;
  for (let j = 0; j < m; j++) {
    const e = solo ? j * 0.5 - 1 : 2 * x - 1;                        // alone, five places of the row on one stick
    const u = t - abs(e) * 0.35;
    const a = sin(TAU * u / 12), b = sin(TAU * u / 8 + 1);
    const y = 0.5 + 0.3 * a * (1 - 2 * e * e) + 0.17 * b * e;
    stroke(f, y, hair * 1.3, 0.006, WHITE, 1, 0.4);
    if (solo) continue;
    const gap = hair * 2.4 + 0.034 * min(1, abs(0.17 * b - 1.2 * a * e));
    stroke(f, y + gap, hair, 0.005, WHITE, 0.6);
    stroke(f, y - gap, hair, 0.005, WHITE, 0.6);
  }
});

// ---------------------------------------------------------------- Lighthouse
// A beam turns through the dark. Each stick opens from its middle as the beam passes and closes
// behind it; between passes only a point at the foot stays on.
export const lighthouse = drawing(6, (f, t, x, gn, turn) => {
  let g;
  if (gn === 1) g = max(1 - abs(t - 1) / 0.35, 0.7 * (1 - abs(t - 1.8) / 0.25));   // alone: a long flash and a short one
  else {
    const per = min(0.17, 4.2 / (gn + 3));
    g = 1 - abs(x * (gn - 1) - ((t - 0.4) / per - 1.6)) / 1.6;
  }
  stroke(f, 0.03, max(1.2 * turn, 0.011), 0.006, WHITE, 0.55);
  if (g <= 0) return;
  const open = smooth(g * 1.6);
  stroke(f, 0.5, 0.52 * open, 0.012, WHITE, 0.85);
  stroke(f, 0.5, 0.012 + 0.02 * open, 0.01, WHITE, 1, 0.6);
});

// ---------------------------------------------------------------- Unison
// A line swings on each stick, each a touch quicker than the one nearer the middle. The row
// drifts into waves, splits in two and comes back into one line every 24 seconds.
export const unison = drawing(24, (f, t, x, gn, turn) => {
  const hair = hairOf(turn), solo = gn === 1, m = solo ? 5 : 1;
  for (let j = 0; j < m; j++) {
    const k = solo ? j : floor(away(x, gn) + 0.01);
    const sw = cos(TAU * (8 + k) * t / 24);
    const y = 0.5 + 0.38 * sw;
    stroke(f, y, solo ? 0.016 : 0.03, 0.012, WHITE, 0.72);
    stroke(f, y, hair * 1.2, 0.006, WHITE, 1, 0.5);
    stroke(f, sw > 0 ? 0.94 : 0.06, hair, 0.005, WHITE, ease(0.95, 1, abs(sw)), 0.8);   // a tick where it turns
  }
});

// ---------------------------------------------------------------- Morse
// Dots and dashes climb the stick in one repeating phrase. Each stick sends it a moment later.
const PHRASE = [0.02, 0.012, 0.085, 0.035, 0.16, 0.012, 0.205, 0.012, 0.28, 0.035, 0.385, 0.035, 0.46, 0.012,
  0.62, 0.035, 0.69, 0.012, 0.76, 0.035];
export const morse = drawing(8, (f, t, x, gn, turn) => {
  const hair = hairOf(turn);
  const head = 1.85 * frac((t - away(x, gn) * 0.3) / 8);
  for (let j = 0; j < PHRASE.length; j += 2) {
    const y = head - PHRASE[j], r = max(PHRASE[j + 1], 1.3 * hair);
    if (y < -0.05 || y > 1.05) continue;
    stroke(f, y, r, 0.006, WHITE, j ? 0.8 : 1, j ? 0 : 0.5);
    if (r > 0.02) stroke(f, y + r - hair, hair, 0.005, WHITE, 1, 0.6);   // a dash leads with a bright edge
  }
});

// ---------------------------------------------------------------- Plumb
// A line hangs at the top, lets go and falls. It lands with a splash and one small bounce, then
// black. Three rounds: the middle first, all together, the ends first.
function fall(f, tau, hair) {
  if (tau < -0.5 || tau >= 1.9) return;
  if (tau < 0) { stroke(f, 0.965, 0.022, 0.008, WHITE, ease(-0.5, -0.35, tau), 0.3); return; }
  if (tau < 0.9) {
    const v = tau / 0.9, y = 0.965 - 0.935 * v * v;
    stroke(f, y + 0.03 * v, 0.022 + 0.03 * v, 0.008, WHITE, 0.85);
    stroke(f, y, hair, 0.005, WHITE, 1, 0.7);
    return;
  }
  const b = tau - 0.9;
  if (b < 0.14) stroke(f, 0, 0.03 + b, 0.01, WHITE, 1, 0.3);
  if (b < 0.5) { const q = b / 0.5; stroke(f, 0.03 + 0.64 * q * (1 - q), 0.02, 0.008, WHITE, 0.85); }
  else if (b < 0.8) { const q = (b - 0.5) / 0.3; stroke(f, 0.03 + 0.2 * q * (1 - q), 0.02, 0.008, WHITE, 0.85); }
  else stroke(f, 0.03, 0.02 * (1 - (b - 0.8) / 0.2), 0.008, WHITE, 0.85);
}
export const plumb = drawing(12, (f, t, x, gn, turn) => {
  const hair = hairOf(turn), half = (gn - 1) * 0.5, k = away(x, gn);
  const step = half > 0 ? min(0.3, 1.5 / half) : 0;
  fall(f, t - 0.6 - step * k, hair);
  fall(f, t - 5.2, hair);
  fall(f, t - 8.2 - step * (half - k), hair);
});

// ---------------------------------------------------------------- Shutter (flashes)
// Hard hits, eight a second, with black between and a long dark after each burst: every other
// stick, one side and the other, out from the middle, then all.
// Calmer variant: each burst is one slow opening and closing.
const BURSTS = [0.5, 8, 3.5, 6, 6.5, 8, 9.5, 6];
export const shutter = drawing(12, (f, t, x, gn, turn, c) => {
  const solo = gn === 1, p = floor(x * (gn - 1) + 0.5), k = floor(away(x, gn) + 0.01);
  const rings = solo ? 4 : floor((gn - 1) * 0.5 + 0.01) + 1;
  for (let j = 0; j < 4; j++) {
    const q = (t - BURSTS[j * 2]) * 8, count = BURSTS[j * 2 + 1];
    if (q < 0 || q >= count) continue;
    if (c.reduced) { const o = 0.5 * smooth(sin(PI * q / count) * 1.4); block(f, 0.5 - o, 0.5 + o); return; }
    const n = floor(q);
    if (q - n >= 0.5) return;
    if (j === 0) {
      if (solo) block(f, n & 1 ? 0.5 : -0.02, n & 1 ? 1.02 : 0.5);
      else if (((p + n) & 1) === 0) block(f, -0.02, 1.02);
    } else if (j === 1) {
      if (solo) { if (n & 1) { block(f, -0.02, 0.25); block(f, 0.75, 1.02); } else block(f, 0.25, 0.75); }
      else if (x === 0.5 || (x > 0.5) === ((n & 1) === 1)) block(f, -0.02, 1.02);
    } else if (j === 2) {
      const ring = n % rings;
      if (solo) { block(f, 0.5 + ring * 0.125, 0.625 + ring * 0.125); block(f, 0.375 - ring * 0.125, 0.5 - ring * 0.125); }
      else if (k === ring) block(f, -0.02, 1.02);
    } else block(f, -0.02, 1.02, 0.3);
    return;
  }
  if (!c.reduced && t >= 10.25 && t < 10.5) { const o = 0.52 * (1 - ease(10.25, 10.5, t)); block(f, 0.5 - o, 0.5 + o, 0.5); }
});

// ---------------------------------------------------------------- Flashbulbs (flashes)
// Single flashes here and there in the dark, like cameras in a crowd. They come quicker, break
// into a burst and stop.
export const flashbulbs = drawing(12, (f, t, x, gn, turn, c) => {
  const p = floor(x * (gn - 1) + 0.5), q = floor(t * 8), a = t - q * 0.125, tq = q * 0.125;
  let rate = tq < 4.5 ? 0.05 : tq < 9 ? 0.05 + 0.3 * (tq - 4.5) / 4.5 : tq < 10 ? 0.75 : 0;
  if (gn === 1) rate *= 2.2;
  if (c.reduced) rate = min(rate, 0.2);
  if (hashU(q, p, 91) >= chance(min(rate, 0.9))) return;
  const y = 0.12 + 0.76 * hash(q, p, 5), r = tq >= 9 ? 0.22 : 0.06 + 0.1 * hash(q, p, 6);
  if (a < 0.06) stroke(f, y, r, 0.008, WHITE, 1, 0.3);
  else stroke(f, y, max(0.012, r * (1 - (a - 0.06) / 0.065)), 0.008, WHITE, 1, 0.6);
});

// ---------------------------------------------------------------- Arrival
// White for most of it: one rung at a time steps up the stick and back. Late, color rises from
// the floor, middle sticks first, and the rung becomes a gap in it. A second color touches the
// tops of the middle sticks. Then it drains and the white is back.
export const arrival = drawing(24, (f, t, x, gn, turn) => {
  const hair = hairOf(turn), k = away(x, gn);
  const u = t - 0.25 * k, w = u - floor(u / 24) * 24;
  const n = floor(w / 0.6), seq = n % 10, a = w - n * 0.6;
  const y = 0.1 + 0.16 * (seq <= 5 ? seq : 10 - seq);
  const r = 0.03 - 0.008 * ease(0, 0.15, a);
  const level = (ease(15 + 0.15 * k, 17 + 0.15 * k, t) - ease(21, 23, t)) * 1.02;
  const second = k < 1.3 ? 0.36 * (ease(18.5, 19.2, t) - ease(20.2, 20.8, t)) : 0;
  const top = min(level, 1.02 - second);
  if (y - r >= top) own(f, y, r, 0.008, WHITE, 1, 0.3);
  if (level <= 0) return;
  // the color below the rung and above it
  const lo = min(top, y - r - 0.012), hi = max(-0.02, y + r + 0.012);
  if (lo > -0.02) stroke(f, (lo - 0.02) * 0.5, (lo + 0.02) * 0.5, 0.008, CYAN, 0.9);
  if (top > hi) stroke(f, (top + hi) * 0.5, (top - hi) * 0.5, 0.008, CYAN, 0.9);
  if (level < 1) stroke(f, top, hair, 0.005, CYAN, 1, 0.6);
  if (second > 0) {
    if (f.col) stroke(f, 1.02 - second * 0.5, second * 0.5, 0.008, CYAN, 0.9, 0.7);
    else stroke(f, 1.02 - second * 0.5, second * 0.5, 0.008, EMBER, 0.9);
  }
});

// ---------------------------------------------------------------- Loom
// A bundle of fine threads travels up and down the stick. Where it passes the threads are drawn
// together into a bright knot; away from it they go dark.
export const loom = drawing(20, (f, t, x, gn, turn) => {
  const hair = hairOf(turn);
  const at = 0.5 + 0.36 * sin(TAU * (t - 0.3 * away(x, gn)) / 10);
  const draw = 0.25 + 0.6 * (0.5 - 0.5 * cos(TAU * t / 20));
  for (let j = 0; j < 16; j++) {
    const y0 = (j + 0.5) / 16, d = y0 - at;
    const w = exp(-d * d / 0.035);
    if (w < 0.2) continue;
    stroke(f, y0 - d * draw * w, hair, 0.005, WHITE, 0.2 + 0.8 * ease(0.2, 0.55, w), 0.6 * w * draw);
  }
});

// ---------------------------------------------------------------- Duet
// Two colors, each a band, moving as mirror images. Where they cross there is one white flash.
// With a chosen color the second voice is white.
export const duet = drawing(16, (f, t, x, gn, turn) => {
  const hair = hairOf(turn);
  const u = t - 0.45 * away(x, gn);
  const s1 = sin(TAU * u / 8), s0 = sin(TAU * (u - 0.3) / 8);
  const second = f.col ? WHITE : EMBER;
  stroke(f, 0.5 + 0.36 * s1, 0.04, 0.03, CYAN, 0.6);
  stroke(f, 0.5 + 0.36 * s1, hair * 1.3, 0.006, CYAN, 1, 0.35);
  stroke(f, 0.5 + 0.36 * s0, hair, 0.005, CYAN, 0.5);
  own(f, 0.5 - 0.36 * s1, 0.04, 0.03, second, 0.6);
  own(f, 0.5 - 0.36 * s1, hair * 1.3, 0.006, second, 1, 0.35);
  own(f, 0.5 - 0.36 * s0, hair, 0.005, second, 0.5);
  const meet = 1 - smooth(abs(s1) / 0.16);
  if (meet > 0) own(f, 0.5, hair * 1.3 + 0.03 * meet, 0.01, WHITE, meet, 1);
});

// ---------------------------------------------------------------- Blackout (music)
// Black until the beat. Each beat is one short hit on a pair of sticks, walking out from the
// middle and back; every eighth beat is every stick. With no beat, one point waits at the foot.
export const blackout = drawing(16, (f, t, x, gn, turn, c) => {
  const bn = c.bn | 0, ba = c.ba || NO_BEATS, bl = c.bl || NO_LEVELS;
  const solo = gn === 1, k = floor(away(x, gn) + 0.01);
  const rings = solo ? 3 : floor((gn - 1) * 0.5 + 0.01);
  const quiet = bn > 0 ? ease(1.6, 2.4, ba[0]) : 1;
  if (quiet > 0 && k === 0) stroke(f, 0.03, max(1.2 * turn, 0.012), 0.006, WHITE, 0.55 * quiet);
  for (let j = 0; j < 2; j++) {
    const a = ba[j], b = bn - j;
    if (b < 1 || !(a >= 0 && a < 0.32)) continue;
    const size = (0.55 + 0.45 * clamp(bl[j])) * (1 - ease(0.07, 0.3, a)) * (c.reduced ? 0.6 : 1);
    const cyc = rings > 0 ? 2 * rings : 1, sq = (b - 1) % cyc, ring = sq <= rings ? sq : cyc - sq;
    if ((b & 7) === 0) stroke(f, 0.5, 0.52 * size, 0.01, WHITE, 1, 0.3);
    else if (solo) {
      stroke(f, 0.5 + (ring + 0.5) * 0.125, 0.0625 * size, 0.008, WHITE, 1);
      stroke(f, 0.5 - (ring + 0.5) * 0.125, 0.0625 * size, 0.008, WHITE, 1);
    } else if (k === ring) stroke(f, 0.5, 0.52 * size, 0.01, WHITE, 1);
  }
});

// ---------------------------------------------------------------- Surge (music, flashes)
// Each beat pushes a line one rung higher and leaves the rungs below lit. The eighth beat lets
// go: three flashes, the rungs fall, black. With no beat, one low line breathes.
export const surge = drawing(16, (f, t, x, gn, turn, c) => {
  const bn = c.bn | 0, ba = c.ba || NO_BEATS, bl = c.bl || NO_LEVELS, hair = hairOf(turn);
  if (bn < 1 || ba[0] >= 2.4) { stroke(f, 0.07 + 0.02 * sin(TAU * t / 8), hair * 1.2, 0.006, WHITE, 0.55); return; }
  // The beat reaches the middle of the row first; the letting go is every stick at once.
  let m = (bn - 1) & 7, a = ba[0], lv = clamp(bl[0]);
  if (m < 7) {
    a -= 0.025 * away(x, gn);
    if (a < 0) {
      if (bn === 1) { stroke(f, 0.07 + 0.02 * sin(TAU * t / 8), hair * 1.2, 0.006, WHITE, 0.55); return; }
      if (m === 0) { m = 7; a = ba[1]; } else { m -= 1; a = 1; lv = clamp(bl[1]); }
    }
  }
  if (m === 7) {
    if (a < 0.375) {
      if (c.reduced) { const o = 0.5 * smooth(sin(PI * a / 0.375) * 1.4); block(f, 0.5 - o, 0.5 + o); }
      else if (frac(a * 8) < 0.5) block(f, -0.02, 1.02, 0.3);
      return;
    }
    const drop = 3.2 * (a - 0.375) * (a - 0.375);
    for (let j = 0; j < 8; j++) { const y = 0.07 + 0.118 * j - drop; if (y > 0) stroke(f, y, hair, 0.005, WHITE, 0.7); }
    return;
  }
  for (let j = 0; j < m; j++) stroke(f, 0.07 + 0.118 * j, hair, 0.005, WHITE, 0.5);
  const y = 0.07 + 0.118 * m - (m > 0 ? 0.118 * (1 - ease(0, 0.09, a)) : 0);
  stroke(f, y, 0.018 + 0.03 * lv * (1 - ease(0, 0.25, a)), 0.008, WHITE, 1, 0.5);
});
