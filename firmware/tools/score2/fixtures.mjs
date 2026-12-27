// score2: the Composer's block programs (engine/fixtures.js and engine/hard.js), for baking.
//
// In the Composer these cut every stick into n blocks and give each block a value from a small
// function of (block, stick, time). Here the same functions, copied line for line, are run when a
// song is compiled: Builder.cells() samples them for the bike's line and keeps a frame whenever a
// block changes, so the stick only plays frames back. Fireworks are baked the same way, as a list
// of sparks. What is not here is drawn by the stick itself from a few numbers: rows, columns and
// the turning slats (score2.h).
//
// Each program returns { on(k, s, ctx), prep?(ctx) } with ctx = { t, beat, beatLen, S }.

const mod = (a, n) => ((a % n) + n) % n;
const clamp = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
/** fixtures.js hash: kept exactly, rounding included, so baked patterns are the Composer's. */
export const fxHash = (a, b, c) => {
  let h = (a * 374761393 + b * 668265263 + c * 2147483647) | 0;
  h = (h ^ (h >>> 13)) * 1274126177;
  return ((h ^ (h >>> 16)) >>> 0) / 4294967296;
};
const timesOf = (at) => (at || []).map((e) => (Array.isArray(e) ? e[0] : e)).sort((a, b) => a - b);
const pairsOf = (at) => (at || []).map((e) => (Array.isArray(e) ? e : [e, 1])).sort((a, b) => a[0] - b[0]);
function lastAt(list, t) {
  let lo = 0, hi = list.length - 1, r = -1;
  while (lo <= hi) { const m = (lo + hi) >> 1; if (list[m] <= t) { r = m; lo = m + 1; } else hi = m - 1; }
  return r;
}
const square = (age, hold, cut) => (age < 0 ? 0 : age <= hold ? 1 : cut > 0 && age < hold + cut ? 1 - (age - hold) / cut : 0);

function stepper({ at, div = 1, offset = 0 }) {
  if (at) {
    const list = timesOf(at);
    return (c) => {
      const i = lastAt(list, c.t);
      return { i: i + 1, age: i < 0 ? Infinity : c.t - list[i], len: i >= 0 && i + 1 < list.length ? list[i + 1] - list[i] : Infinity };
    };
  }
  return (c) => {
    const p = c.beat * div + offset;
    const i = Math.floor(p + 1e-6);
    const len = c.beatLen / div;
    return { i, age: Math.max(0, p - i) * len, len };
  };
}

export function alternate({ at, div, offset, side = 0, by = 'both', fade = 0, duty = 1 } = {}) {
  const step = stepper({ at, div, offset });
  let st = null;
  return {
    prep: (c) => { st = step(c); },
    on: (k, s) => {
      const p = by === 'stick' ? s : by === 'seg' ? k : k + s;
      const lit = mod(p + st.i, 2) === side;
      if (duty < 1 && st.age > duty * st.len) return 0;
      if (fade > 0 && st.age < fade) { const u = st.age / fade; return lit ? u : 1 - u; }
      return lit ? 1 : 0;
    },
  };
}

export function marquee({ at, div, offset, every = 3, skew = 1, dir = 1, width = 1 } = {}) {
  const step = stepper({ at, div, offset });
  let st = null;
  return { prep: (c) => { st = step(c); }, on: (k, s) => (mod(k - dir * st.i + s * skew, every) < width ? 1 : 0) };
}

export function wipe({ at, dur = 400, dir = 1 } = {}) {
  const list = timesOf(at);
  let i = -1, p = 0;
  return {
    prep: (c) => { i = lastAt(list, c.t); p = i < 0 ? 0 : (c.t - list[i]) / dur; },
    on: (k, s, c) => {
      if (i < 0) return 0;
      const d = dir === 'alternate' ? ((i >> 1) % 2 ? -1 : 1) : dir;
      const pos = d < 0 ? c.S - 1 - s : s;
      const reached = pos < p * c.S;
      return i % 2 === 0 ? (reached ? 1 : 0) : reached ? 0 : 1;
    },
  };
}

export function beam({ period = 4, width = 1.2, slope = 1.5, bounce = true, n = 6 } = {}) {
  let centre = 0;
  return {
    prep: (c) => {
      const m = width / 2 + Math.abs(slope) / 2;
      let u = c.beat / period;
      u = bounce ? 1 - Math.abs(mod(u, 2) - 1) : mod(u, 1);
      centre = -m + u * (c.S - 1 + 2 * m);
    },
    on: (k, s) => (Math.abs(s + slope * (k / (n - 1) - 0.5) - centre) <= width / 2 ? 1 : 0),
  };
}

export function sparkle({ density = 0.2, step = 90, seed = 1 } = {}) {
  let d = 0, q = 0;
  return {
    prep: (c) => { d = typeof density === 'function' ? density(c) : density; q = Math.floor(c.t / step); },
    on: (k, s) => (fxHash(k + seed * 31, s, q) < d ? 1 : 0),
  };
}

/** hard.js segHits (its own default gap is 0.2). */
export function segHits({ at, n = 6, order = 'up', hold = 60, cut = 40, width = 1, sticks = 'all' } = {}) {
  const list = pairsOf(at), ts = list.map((e) => e[0]);
  return {
    on: (k, s, c) => {
      const i = lastAt(ts, c.t);
      if (i < 0) return 0;
      const e = square(c.t - list[i][0], hold, cut);
      if (e <= 0) return 0;
      if (sticks === 'alternate' && (s + i) % 2) return 0;
      const x = c.S > 1 ? s / (c.S - 1) : 0;
      let sg;
      if (order === 'down') sg = n - 1 - (i % n);
      else if (order === 'pingpong') { const m = i % (2 * n - 2); sg = m < n ? m : 2 * n - 2 - m; }
      else if (order === 'random') sg = Math.floor(((Math.sin((i + 1) * 12.9898) * 43758.5453) % 1 + 1) % 1 * n);
      else if (order === 'stairs') sg = (i + s) % n;
      else if (order === 'mirror') sg = x <= 0.5 ? i % n : n - 1 - (i % n);
      else sg = i % n;
      for (let w = 0; w < width; w++) if (k === (sg + w) % n) return e * list[i][1];
      return 0;
    },
  };
}

/** hard.js scan: each trigger runs once along the line, one whole stick at a time (bake with n = 1, gap 0). */
export function scan({ at, dur = 220, dir = 1 } = {}) {
  const list = pairsOf(at), ts = list.map((e) => e[0]);
  return {
    on: (k, s, c) => {
      const i = lastAt(ts, c.t);
      if (i < 0) return 0;
      const age = c.t - list[i][0];
      if (age >= dur) return 0;
      const d = dir === 'alternate' ? (i % 2 ? -1 : 1) : dir;
      const pos = Math.min(c.S - 1, Math.floor((age / dur) * c.S));
      return s === (d < 0 ? c.S - 1 - pos : pos) ? list[i][1] : 0;
    },
  };
}

/** Two programs multiplied, block by block (the Composer's field.mul). */
export function both(a, b) {
  return { prep: (c) => { if (a.prep) a.prep(c); if (b.prep) b.prep(c); }, on: (k, s, c) => (a.on(k, s, c) || 0) * (b.on(k, s, c) || 0) };
}

/**
 * fixtures.js firework(), baked for a line of S sticks: every rocket and every spark as one
 * record. A spark: from t0 for life ms, on one stick, y = apex + v (1 - (1 - q)^2) - 0.16 q^2,
 * brightness (1 - q)^1.4, dimmed to a quarter in the 45 ms steps whose flick bit is 0, and to 0.7
 * on the neighbouring sticks. A rocket: for life ms before its burst, climbing to apex.
 */
export function fireworks({ at, part = 'sparks', rise = 420, life = 900, count = 9, spread = 0.36, wide = true, seed = 1 }, S) {
  const list = (at || []).map((e) => (Array.isArray(e) ? e : [e, 1])).sort((a, b) => a[0] - b[0]);
  const out = [];
  list.forEach(([tt, str, fixed], i) => {
    const t = Math.round(tt);
    if (fixed != null && fixed >= S) return;
    const s0 = fixed != null ? fixed : Math.floor(fxHash(i * 7 + seed, 3, 11) * S + i * 3) % S;
    const apex = 0.42 + 0.3 * fxHash(i, seed, 5) + 0.2 * Math.min(1, str);
    if (part === 'rocket') {
      if (rise > 0) out.push({ t0: t - rise, life: rise, stick: s0, rocket: true, side: false, apex, v: 0, flick: 0 });
      return;
    }
    const nSp = Math.max(3, Math.round(count * (0.5 + 0.5 * Math.min(1, str))));
    for (let m = 0; m < nSp; m++) {
      let s = s0;
      if (wide && S > 1 && m % 3) { s = s0 + (m % 3 === 1 ? -1 : 1) * (1 + (m % 2)); if (s < 0 || s >= S) continue; }
      const v = spread * (fxHash(i, m, seed + 9) * 2 - 0.9) * (s === s0 ? 1 : 0.7);
      // the flicker: one bit for each 45 ms step the spark lives through (bit 0: the step t0 is in)
      const f0 = Math.floor(t / 45);
      let flick = 0;
      for (let f = f0; f * 45 < t + life && f - f0 < 32; f++) {
        const q = clamp((Math.max(t, f * 45) - t) / life);
        if (fxHash(m + i * 13, f, seed) > 0.25 * q + 0.1) flick |= 1 << (f - f0);
      }
      out.push({ t0: t, life, stick: s, rocket: false, side: s !== s0, apex, v, flick: flick >>> 0 });
    }
  });
  return out;
}
