// score2: what the score writers (starter.mjs and hand-written ones) are built from.
//
//   Song     reads a "sticks-features" analysis file the way the Composer's engine does (the same
//            curve decoding, followers, event lists and beat/bar grid), so a score written here
//            decides exactly what the Composer's score decides.
//   colours  the Composer's colour maths (sRGB to linear, OKLab palettes), so a palette baked here
//            is the palette the Composer draws.
//   Builder  collects a score as plain data: scenes of layers, each layer a shape, up to two
//            modifiers, a colour and a level. Numbers that change with time are "vals": a
//            constant or a list of keys, optionally with a baked curve added or multiplied in.
//            Nothing is drawn here; firmware/tools/score2/score2.h draws it.
//
// The names follow the Composer's engine (app/stage/engine) on purpose: shape.level is "fill",
// gesture.hit is the "hit" modifier, env.follow is a baked "follow" curve, and so on.

// ---------------------------------------------------------------- hashing (engine/noise.js)

export function hashInt(a, b = 0, c = 0, d = 0) {
  let h = Math.imul(a | 0, 0x27d4eb2d) ^ Math.imul(b | 0, 0x165667b1);
  h = Math.imul(h ^ (h >>> 15), 0x2c1b3c6d) ^ Math.imul(c | 0, 0x9e3779b1);
  h = Math.imul(h ^ (h >>> 12), 0x297a2d39) ^ Math.imul(d | 0, 0x85ebca77);
  h = Math.imul(h ^ (h >>> 15), 0x2c1b3c6d);
  h ^= h >>> 13;
  return h >>> 0;
}
export const mixSeed = (a, b) => hashInt(a, b, 0x5eed) & 0x7fffffff;

// ---------------------------------------------------------------- the analysis (engine/features.js)

function upperBound(arr, t) {
  let lo = 0, hi = arr.length;
  while (lo < hi) { const mid = (lo + hi) >>> 1; if (arr[mid] <= t) lo = mid + 1; else hi = mid; }
  return lo;
}
function lowerBound(arr, t) {
  let lo = 0, hi = arr.length;
  while (lo < hi) { const mid = (lo + hi) >>> 1; if (arr[mid] < t) lo = mid + 1; else hi = mid; }
  return lo;
}
function gridPos(g, t) {
  const n = g.length;
  if (n === 1) return t - g[0];
  if (t < g[0]) return (t - g[0]) / (g[1] - g[0]);
  if (t >= g[n - 1]) return n - 1 + (t - g[n - 1]) / (g[n - 1] - g[n - 2]);
  const i = upperBound(g, t) - 1;
  return i + (t - g[i]) / (g[i + 1] - g[i]);
}
function gridTime(g, p) {
  const n = g.length;
  if (n === 1) return g[0] + p;
  if (p < 0) return g[0] + p * (g[1] - g[0]);
  if (p >= n - 1) return g[n - 1] + (p - (n - 1)) * (g[n - 1] - g[n - 2]);
  const i = Math.floor(p);
  return g[i] + (p - i) * (g[i + 1] - g[i]);
}

export class Song {
  constructor(json) {
    if (!json || json.format !== 'sticks-features') throw new Error('not a sticks-features file');
    this.json = json;
    this.id = json.id || 'untitled';
    this.title = json.title || this.id;
    this.durationMs = Number(json.durationMs) || 0;
    this.hopMs = Number(json.hopMs) || 20;
    this._raw = json.curves || {};
    this._curves = new Map();
    this._cache = new Map();
    this._events = {};
    for (const [k, list] of Object.entries(json.events || {})) {
      const rows = (list || []).map((e) => [Number(e[0]), e[1] == null ? 1 : Number(e[1])]);
      rows.sort((a, b) => a[0] - b[0]);
      this._events[k] = { t: Float64Array.from(rows, (r) => r[0]), s: Float32Array.from(rows, (r) => r[1]) };
    }
    const beats = (json.beatsMs || []).map(Number).filter(Number.isFinite).sort((a, b) => a - b);
    if (beats.length < 2) throw new Error('the analysis has no beats');
    this.beatsMs = Float64Array.from(beats);
    const bars = (json.barsMs || []).map(Number).filter(Number.isFinite).sort((a, b) => a - b);
    this.barsMs = Float64Array.from(bars.length >= 2 ? bars : beats.filter((_, i) => i % 4 === 0));
    this.sections = (json.sections || []).map((s, i) => ({ ...s, index: i, startMs: Number(s.startMs), endMs: Number(s.endMs) })).sort((a, b) => a.startMs - b.startMs);
  }
  has(name) { return name in this._raw; }
  curve(name) {
    let c = this._curves.get(name);
    if (c) return c;
    const raw = this._raw[name];
    if (raw == null) c = new Float32Array(Math.max(1, Math.ceil(this.durationMs / this.hopMs)));
    else {
      const u = Buffer.from(raw, 'base64');
      c = new Float32Array(u.length);
      for (let i = 0; i < u.length; i++) c[i] = u[i] / 255;
    }
    this._curves.set(name, c);
    return c;
  }
  sampleArr(arr, t) {
    const x = t / this.hopMs;
    if (x <= 0) return arr[0] || 0;
    const n = arr.length;
    if (x >= n - 1) return arr[n - 1] || 0;
    const i = x | 0;
    return arr[i] + (arr[i + 1] - arr[i]) * (x - i);
  }
  smoothed(name, ms) {
    const w = Math.max(1, Math.round(ms / this.hopMs));
    if (w <= 1) return this.curve(name);
    const key = `s|${name}|${w}`;
    let c = this._cache.get(key);
    if (c) return c;
    const src = this.curve(name), n = src.length;
    const pre = new Float64Array(n + 1);
    for (let i = 0; i < n; i++) pre[i + 1] = pre[i] + src[i];
    c = new Float32Array(n);
    const h = w >> 1;
    for (let i = 0; i < n; i++) { const a = Math.max(0, i - h), b = Math.min(n, i - h + w); c[i] = (pre[b] - pre[a]) / (b - a); }
    this._cache.set(key, c);
    return c;
  }
  follow(name, riseMs, fallMs) {
    const key = `f|${name}|${riseMs}|${fallMs}`;
    let c = this._cache.get(key);
    if (c) return c;
    const src = this.curve(name);
    const cr = riseMs > 0 ? 1 - Math.exp(-this.hopMs / riseMs) : 1;
    const cf = fallMs > 0 ? 1 - Math.exp(-this.hopMs / fallMs) : 1;
    c = new Float32Array(src.length);
    let y = 0;
    for (let i = 0; i < src.length; i++) { const x = src[i]; y += (x > y ? cr : cf) * (x - y); c[i] = y; }
    this._cache.set(key, c);
    return c;
  }
  read(name, t, opts = {}) {
    const arr = opts.smooth ? this.smoothed(name, opts.smooth) : this.curve(name);
    return this.sampleArr(arr, t - (opts.lag || 0) + (opts.ahead || 0));
  }
  eventsOf(name) { return this._events[name] || { t: new Float64Array(0), s: new Float32Array(0) }; }
  events(name, t0 = -Infinity, t1 = Infinity, opts = {}) {
    const e = this.eventsOf(name), out = [];
    for (let i = lowerBound(e.t, t0); i < e.t.length && e.t[i] < t1; i++) if (e.s[i] >= (opts.min || 0)) out.push([e.t[i], e.s[i]]);
    return out;
  }
  beatAt(t) { return gridPos(this.beatsMs, t); }
  timeOfBeat(b) { return gridTime(this.beatsMs, b); }
  barAt(t) { return gridPos(this.barsMs, t); }
  timeOfBar(b) { return gridTime(this.barsMs, b); }
  beatLength(t) { const b = Math.floor(this.beatAt(t)); return this.timeOfBeat(b + 1) - this.timeOfBeat(b); }
  barLength(t) { const b = Math.floor(this.barAt(t)); return this.timeOfBar(b + 1) - this.timeOfBar(b); }
  marks() { return []; }   // the owner's hand-placed markers: none are baked for the bike
}

// ---------------------------------------------------------------- colour (engine/color.js)

export const srgbToLinear = (v) => (v <= 0.04045 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4));
export function rgb(c) {
  if (Array.isArray(c)) return [c[0], c[1], c[2]];
  let h = String(c).trim().replace(/^#/, '');
  if (h.length === 3) h = h.split('').map((x) => x + x).join('');
  const n = parseInt(h, 16);
  return [srgbToLinear(((n >> 16) & 255) / 255), srgbToLinear(((n >> 8) & 255) / 255), srgbToLinear((n & 255) / 255)];
}
function linearToOklab([r, g, b]) {
  const l = Math.cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
  const m = Math.cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
  const s = Math.cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
  return [0.2104542553 * l + 0.793617785 * m - 0.0040720468 * s, 1.9779984951 * l - 2.428592205 * m + 0.4505937099 * s, 0.0259040371 * l + 0.7827717662 * m - 0.808675766 * s];
}
function oklabToLinear([L, a, b]) {
  const l = (L + 0.3963377774 * a + 0.2158037573 * b) ** 3;
  const m = (L - 0.1055613458 * a - 0.0638541728 * b) ** 3;
  const s = (L - 0.0894841775 * a - 1.291485548 * b) ** 3;
  return [Math.max(0, 4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s), Math.max(0, -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s), Math.max(0, -0.0041960863 * l - 0.7034186147 * m + 1.707614701 * s)];
}
/** A palette as the Composer builds it: 256 entries of linear RGB, stops [[pos, '#hex'], ...] blended in OKLab. */
export function paletteLut(stops) {
  const pts = stops.map(([p, c]) => [p, linearToOklab(rgb(c))]).sort((a, b) => a[0] - b[0]);
  const lut = new Float32Array(256 * 3);
  for (let i = 0; i < 256; i++) {
    const u = i / 255;
    let k = 0;
    while (k < pts.length - 2 && pts[k + 1][0] < u) k++;
    const [p0, c0] = pts[k], [p1, c1] = pts[Math.min(k + 1, pts.length - 1)];
    const w = p1 > p0 ? Math.min(1, Math.max(0, (u - p0) / (p1 - p0))) : 0;
    const o = oklabToLinear([c0[0] + (c1[0] - c0[0]) * w, c0[1] + (c1[1] - c0[1]) * w, c0[2] + (c1[2] - c0[2]) * w]);
    lut[i * 3] = o[0]; lut[i * 3 + 1] = o[1]; lut[i * 3 + 2] = o[2];
  }
  return lut;
}
export function hsl(h, s, l) {
  h = ((h % 360) + 360) % 360;
  const a = s * Math.min(l, 1 - l);
  const f = (n) => { const k = (n + h / 30) % 12; const c = l - a * Math.max(-1, Math.min(k - 3, 9 - k, 1)); return Math.round(255 * c).toString(16).padStart(2, '0'); };
  return `#${f(0)}${f(8)}${f(4)}`;
}

// ---------------------------------------------------------------- easing (engine/time.js)

export const EASE = {
  linear: (u) => u, in: (u) => u * u, out: (u) => 1 - (1 - u) * (1 - u),
  inOut: (u) => (u < 0.5 ? 2 * u * u : 1 - 2 * (1 - u) * (1 - u)), in3: (u) => u * u * u,
};
const clamp01 = (u) => (u < 0 ? 0 : u > 1 ? 1 : u);

// ---------------------------------------------------------------- the builder

/** Keys of a ramp from a to b between t0 and t1 with an ease: straight pieces, 12 for a curved ease. */
export function rampKeys(a, b, t0, t1, ease = 'linear') {
  if (!(t1 > t0)) return [[t0, b]];
  if (ease === 'linear' || ease == null) return [[t0, a], [t1, b]];
  const e = EASE[ease], N = 12, out = [];
  for (let i = 0; i <= N; i++) out.push([t0 + ((t1 - t0) * i) / N, a + (b - a) * e(i / N)]);
  return out;
}

export class Builder {
  constructor(song, { seed = 1, lean = false } = {}) {
    this.song = song;
    this.seed = seed;
    // lean: level curves at coarser steps (the bass at 40 ms in place of 20, slow followers at
    // 100 ms), for when the whole set has to fit the stick. About a third fewer bytes.
    this.lean = lean;
    this.curves = new Map();   // key -> { name, hopMs, values (Float32Array at the song's hop) }
    this.tracks = new Map();   // key -> { name, events: [[t, strength]], xy: [[x, y]] | null }
    this.palettes = [];        // extra palettes (the song's own is palette 0): { n, lut }
    this.cellTracks = [];      // baked block programs: { name, cells, lerp, times, frames }
    this.partTracks = [];      // baked particles (fireworks): { name, parts: [...] }
    this.sticks = 4;           // block programs and particles are baked for a line of this many sticks
  }

  // --- vals -----------------------------------------------------------------------------------
  /** A list of keys [[t, v], ...]: straight lines between them, held before the first and after the last. */
  keys(points) { return { k: points.map(([t, v]) => [t, v]) }; }
  /** env.follow(name, {rise, fall, range}) as a baked curve: lo + (hi - lo) * follower. lagX: ms later per line width. */
  follow(name, rise, fall, { lo = 0, hi = 1, lagX = 0, dir = 1, hop } = {}) {
    const key = this._curve(`follow ${name} ${rise}/${fall}`, this.song.follow(name, rise, fall), hop ?? (this.lean ? (rise < 120 ? 40 : 100) : rise < 40 ? 20 : rise < 300 ? 40 : 100));
    return { b: lo, c: key, g: hi - lo, lx: lagX, dir };
  }
  /** feature(name, {smooth, range}) as a baked curve. */
  smooth(name, ms, { lo = 0, hi = 1, lagX = 0, dir = 1, hop } = {}) {
    const key = this._curve(`smooth ${name} ${ms}`, this.song.smoothed(name, ms), hop ?? (ms >= 80 ? 40 : 20));
    return { b: lo, c: key, g: hi - lo, lx: lagX, dir };
  }
  /** A val times a baked curve val (curve read as 0..1 times gain). */
  times(val, curveVal) {
    const v = typeof val === 'number' ? { b: val } : { ...val };
    return { ...v, c: curveVal.c, g: curveVal.g, lx: curveVal.lx || 0, dir: curveVal.dir || 1, mul: true };
  }
  /**
   * Any number that changes with time only, as keys: f(t) is sampled every 5 ms between from and
   * to, jumps are found to the millisecond, and the samples are thinned to straight pieces that
   * stay within tol of f. Outside [from, to] the value holds.
   */
  fn(f, { from = 0, to = this.song.durationMs, tol = 0.004, step = 5 } = {}) {
    const pts = [];
    let pv = f(from);
    pts.push([from, pv]);
    for (let t = from + step; t <= to + 1e-6; t += step) {
      const v = f(t);
      if (Math.abs(v - pv) > 0.12) {
        // a jump: find it
        let a = t - step, b = t;
        while (b - a > 1) { const m = (a + b) / 2; if (Math.abs(f(m) - pv) > Math.abs(v - f(m))) b = m; else a = m; }
        const tj = Math.ceil(b);
        const before = f(tj - 1), after = f(tj);
        if (tj - 1 > pts[pts.length - 1][0]) pts.push([tj - 1, before]);
        if (tj > pts[pts.length - 1][0]) pts.push([tj, after]); else pts[pts.length - 1][1] = after;
        pts[pts.length - 1].jump = true;
        if (pts.length > 1) pts[pts.length - 2].jump = true;
        if (t > tj) pts.push([t, v]);
      } else pts.push([t, v]);
      pv = v;
    }
    // thin: keep jumps, drop points that a straight line between their kept neighbours explains
    const keep = new Uint8Array(pts.length);
    keep[0] = keep[pts.length - 1] = 1;
    pts.forEach((p, i) => { if (p.jump) keep[i] = 1; });
    const stack = [];
    let last = 0;
    for (let i = 1; i < pts.length; i++) if (keep[i]) { stack.push([last, i]); last = i; }
    while (stack.length) {
      const [a, b] = stack.pop();
      if (b - a < 2) continue;
      const [ta, va] = pts[a], [tb, vb] = pts[b];
      let worst = 0, wi = -1;
      for (let i = a + 1; i < b; i++) { const d = Math.abs(pts[i][1] - (va + ((vb - va) * (pts[i][0] - ta)) / (tb - ta))); if (d > worst) { worst = d; wi = i; } }
      if (worst > tol) { keep[wi] = 1; stack.push([a, wi], [wi, b]); }
    }
    return { k: pts.filter((_, i) => keep[i]).map(([t, v]) => [t, v]) };
  }
  /** A level curve worked out here from the analysis: f(t) in 0..1, baked every hop ms. gain scales it back. */
  curveFn(name, f, { hop = 40, gain = 1, lagX = 0, dir = 1 } = {}) {
    if (!this.curves.has(name)) {
      const n = Math.ceil(this.song.durationMs / this.song.hopMs), values = new Float32Array(n);
      for (let i = 0; i < n; i++) values[i] = f(i * this.song.hopMs) / gain;
      this.curves.set(name, { name, hopMs: hop, values });
    }
    return { b: 0, c: name, g: gain, lx: lagX, dir };
  }
  /** An extra palette (stops as for the song's own), n entries. Returns its number for along() and across(). */
  palette(stops, n = 64) {
    const full = paletteLut(stops), lut = new Float32Array(n * 3);
    for (let i = 0; i < n; i++) { const k = Math.round((i / (n - 1)) * 255) * 3; lut[i * 3] = full[k]; lut[i * 3 + 1] = full[k + 1]; lut[i * 3 + 2] = full[k + 2]; }
    this.palettes.push({ n, lut });
    return this.palettes.length;
  }

  // --- block programs (the Composer's engine/fixtures.js): each stick cut into n blocks ----------
  /**
   * A block program baked for this line: on(k, s, ctx) gives block k of stick s its value at
   * ctx = { t, beat, beatLen, S }. Sampled every `step` ms (2, or 10 with lerp) between from and to; a frame is kept
   * whenever a block changes. lerp: values move smoothly between kept frames (for fades);
   * otherwise each frame holds until the next. Outside [from, to) every block is 0.
   */
  cells(name, { n = 6, on, prep, ranges, lerp = false, step = lerp ? 10 : 2 }) {
    const S = this.sticks, song = this.song, times = [], frames = [];
    const push = (t, f) => {
      const tt = Math.ceil(t - 1e-6);      // a frame drawn at a whole millisecond at or after t shows it
      if (times.length && times[times.length - 1] >= tt) { frames[frames.length - 1] = f; return; }
      times.push(tt); frames.push(f);
    };
    const at = (t) => {
      const ctx = { t, beat: song.beatAt(t), beatLen: song.beatLength(t), S };
      if (prep) prep(ctx);
      const f = new Uint8Array(S * n);
      for (let s = 0; s < S; s++) for (let k = 0; k < n; k++) f[s * n + k] = Math.round(255 * Math.min(1, Math.max(0, on(k, s, ctx) || 0)));
      return f;
    };
    const same = (a, b) => a.every((v, i) => v === b[i]);
    const zero = new Uint8Array(S * n);
    let prev = zero;
    for (const [from, to] of ranges) {
      let held = null;      // lerp: the newest sample not yet written
      for (let t = from; t < to; t += step) {
        const f = at(t);
        if (!same(f, prev)) {
          if (lerp) { if (held) push(held.t, held.f); push(t, f); }
          else if (t === from) push(t, f);
          else {
            // a step: find when it happened (to 0.05 ms), in case more than one block changed, in order
            let a = t - step, cur = prev;
            while (!same(cur, f)) {
              let lo = a, hi = t;
              while (hi - lo > 0.05) { const m = (lo + hi) / 2; if (same(at(m), cur)) lo = m; else hi = m; }
              cur = at(hi);
              push(hi, cur);
              a = hi;
              if (hi >= t - 0.05) break;
            }
            if (!same(cur, f)) push(t, f);
          }
          held = null;
        } else if (lerp) held = { t, f };
        prev = f;
      }
      if (lerp && held) push(held.t, held.f);
      push(to, zero);
      prev = zero;
    }
    this.cellTracks.push({ name, cells: S * n, n, lerp, times, frames });
    return this.cellTracks.length - 1;
  }
  /** Particles (fireworks), baked by fireworks() in fixtures.mjs. */
  particles(name, parts) {
    this.partTracks.push({ name, parts: parts.slice().sort((a, b) => a.t0 - b.t0) });
    return this.partTracks.length - 1;
  }

  _curve(key, values, hopMs) {
    if (!this.curves.has(key)) this.curves.set(key, { name: key, hopMs, values });
    return key;
  }

  // --- event tracks ---------------------------------------------------------------------------
  /** A trigger list [[t, strength], ...] (sorted). Lists with the same content share a track. */
  track(name, events, xy = null, marks = null) {
    const ev = events.map((e) => (Array.isArray(e) ? [e[0], e[1] ?? 1] : [e, 1]));
    const key = JSON.stringify([ev, xy, marks]);
    if (!this.tracks.has(key)) this.tracks.set(key, { name, events: ev, xy, marks });
    return key;
  }
  /** on.events(name, {min}): the whole song's events of a name at or above a strength. */
  events(name, min = 0) { return this.track(`${name} >= ${min}`, this.song.events(name, 0, this.song.durationMs, { min })); }

  // --- shapes ---------------------------------------------------------------------------------
  fill(h, { soft = 0.03, from = 'floor' } = {}) { return { kind: 'fill', h, soft, from }; }
  band(y, w = 0.1, { soft = 0.05 } = {}) { return { kind: 'band', y, w, soft }; }
  full() { return { kind: 'full' }; }
  /** The voice band (engine/parts.js voice): amp is the vocal follower, read later along the line. */
  voice({ y, lag = 900, dir = 1, size = 0.2 }) {
    return { kind: 'voice', y, amp: this.follow('vocals.level', 60, 500, { lagX: lag, dir }), size };
  }
  /** Plucked notes as points (engine/parts.js melody): a track with a place (x, y) for every note. */
  points(track, { decay = 700, size = 0.075 } = {}) { return { kind: 'points', track, decay, size }; }
  /** engine/parts.js melody(): the notes of an event list between from and to as points, by stereo place and pitch. */
  melody({ from, to, min = 0.3, decay = 700, size = 0.075, spread = 3.5, event = 'pluck', scatter = false }) {
    const J = this.song.json, song = this.song;
    const ev = (J.events && J.events[event]) || [], pan = (J.eventPan && J.eventPan[event]) || [];
    const list = [];
    for (let i = 0; i < ev.length; i++) {
      const [t, k] = ev[i];
      if (t < from || t >= to || k < min) continue;
      const p = scatter ? (song.has('other.pitch') ? song.read('other.pitch', t + 40) : 0) : song.read('other.pitch', t + 40);
      list.push({ t, k, x: Math.min(1, Math.max(0, 0.5 + (((pan[i] ?? 128) - 128) / 128) * spread)), y: p > 0 ? 0.2 + 0.65 * p : scatter ? 0.25 + 0.5 * ((i * 0.618) % 1) : 0.5 });
    }
    list.sort((a, b) => a.t - b.t);
    return this.points(this.track(`notes ${event} ${Math.round(from)}-${Math.round(to)}`, list.map((e) => [e.t, e.k]), list.map((e) => [e.x, e.y])), { decay, size });
  }
  sparkle({ density, life = 300, seed = null, rampY = false }) { return { kind: 'sparkle', density, life, rampY, seed: seed == null ? 'auto' : { user: seed } }; }
  noise({ speed = 0.3, driftY = 0, contrast = 1, seed = null }) { return { kind: 'noise', speed, driftY, contrast, seed: seed == null ? 'auto' : { user: seed } }; }
  /** gesture.collapse mode 'fall' for a mask layer: 1 before `at`, drains to the floor over dur ms, then stays 0. */
  collapse(at, dur = 140) { return { kind: 'collapse', at, dur }; }
  /** One number for the whole line (a mask that dims everything). */
  scalar(v) { return { kind: 'scalar', v }; }
  /** A baked block program (cells()). split: the blocks open in the middle (0..1). rows: only the lowest `rows` blocks show. */
  blocks(track, { n = 6, gap = 0.18, split = null, rows = null, rowsOf = 0 } = {}) { return { kind: 'blocks', cells: track, n, gap, split, rows, rowsOf }; }
  /** fixtures.js rows() and columns(): blocks lit from the floor, the top or the middle up to `count` (a val; per stick when it has a lag). */
  rows(count, { from = 'floor', n = 6, gap = 0.18 } = {}) { return { kind: 'rows', count, from, n, gap }; }
  /** fixtures.js slats(): blocks that turn. angle and shift are programs from flips(), spin() and wave(). */
  slats({ n = 6, gap = 0.18, angle = null, shift = null, face = 'both', split = null, thin = 0.06 } = {}) { return { kind: 'slats', n, gap, angle, shift, face, split, thin }; }
  flips(track, { dur = 260, lag = 300, rows = 0 } = {}) { return { kind: 'flips', track, dur, lag, rows }; }
  spin({ beats = 2, wave = 0.5, rowWave = 0.08, counter = true } = {}) { return { kind: 'spin', beats, wave, rowWave, counter }; }
  /** shift = amp * sin(2 pi (beat / period + dir * s / S)) */
  wave({ amp, period, dir = 1 }) { return { kind: 'wave', amp, period, dir }; }
  sparks(track) { return { kind: 'sparks', parts: track }; }
  /** shape.blob: one soft light at (x across the line, y up the stick), both vals. */
  blob({ x, y, rx = 0.2, ry = 0.2 }) { return { kind: 'blob', x, y, rx, ry }; }
  /** gesture.streak on a stick picked at random for each trigger. */
  streak(track, { travel = 400, length = 0.3, down = false, decay = 150 } = {}) { return { kind: 'streak', track, travel, length, down, decay, seed: 'auto' }; }
  /**
   * Events drawn on the sticks they name (score2.h MARKS). list: [{ t, k (strength 0..1), sticks (a bit a
   * stick of the line of B.sticks), ya, yb, life, shape: 'block' | 'ring' | 'pair' | 'span',
   * move: 'linear' | 'square' | 'smooth', fade: 'linear' | 'exp' | 'hold' | 'half', hold (ms),
   * tilt, cool (ms) }], in any order. lag: ms later for every stick from the middle. hot: the
   * colour (hex) marks with a `cool` start in. mid, more: vals. taper: a block's top by distance.
   * Levels are the Composer's pole levels: the stick shows their square as light.
   */
  marks(name, list, { lag = 0, width = 0.01, hot = null, mid = null, more = null, taper = 0 } = {}) {
    const sorted = list.slice().sort((a, b) => a.t - b.t);
    const track = this.track(name, sorted.map((m) => [m.t, m.k ?? 1]), null, sorted.map(({ t, k, ...m }) => m));
    return { kind: 'marks', track, lag, width, hot: hot ? rgb(hot) : null, mid, more, taper };
  }
  /** A val read later the further from the middle (curves only), and made larger or smaller by distance. */
  centre(val, { taper = 0 } = {}) { return { ...(typeof val === 'number' ? { b: val } : val), centre: true, taper }; }
  /** Single-pixel sparks: the track's strength byte is how many each note sets off (see score2.h TWINKLE). */
  twinkle(track, { seed = 1 } = {}) { return { kind: 'twinkle', track, seed: { fixed: seed } }; }

  // --- modifiers: one number per stick that multiplies the shape ---------------------------------
  /** gesture.hit: every trigger lights its sticks at once and decays (exp, time constant decay ms). */
  hit(track, { decay = 300, sticks = 'all' } = {}) { return { kind: 'hit', track, decay, sticks, seed: 'auto' }; }
  /** gesture.ripple from the centre of the line. */
  ripple(track, { speed = 1.5, w = 0.12, decay = 500 } = {}) { return { kind: 'ripple', track, speed, w, decay, seed: 'auto' }; }
  /** shape.sweep across the line driven by clock.phrase({bars}) or clock.bar({div}). */
  sweep({ bars = 0, div = 0, w = 0.15, soft = 0.1 }) { return { kind: 'sweep', bars, div, w, soft }; }
  /** pick.inOut(p, {soft}): the sticks within p of the centre. */
  inOut(p, { soft = 0 } = {}) { return { kind: 'inout', p, soft }; }
  /** hard.js slam(): full for hold ms after each trigger, then gone within cut ms. sticks: 'all', or 'alternate' (the sticks swap at every trigger; first: which half starts). */
  slam(track, { hold = 70, cut = 50, sticks = 'all', first = 0 } = {}) { return { kind: 'slam', track, hold, cut, sticks, first }; }
  /** Times a val (a curve read later along the line for fixtures.js travel(), or keys). Never below 0. */
  times_(v) { return { kind: 'val', p: v }; }

  // --- colours --------------------------------------------------------------------------------
  solid(hex) { return { solid: rgb(hex) }; }
  along({ offset = 0, scale = 1, pal = 0 } = {}) { return { pal: 'y', offset, scale, n: pal }; }
  over(u) { return { pal: 't', u }; }
  /** color.along(palette, 'x'): one colour a stick, from an extra palette across the line. */
  across(pal) { return { pal: 'x', n: pal }; }

  layer({ name = '', shape, mods = [], color = null, level = 1, blend = 'add', edge = false, dots = false, row = false, twinkle = 0 }) {
    return { name, shape, mods: mods.filter(Boolean), color: color || this.solid('#ffffff'), level, blend, edge, dots, row, twinkle };
  }
}

/**
 * Turns a score (what a writer returns) into the baked document: scenes sorted and given their
 * fades as level keys, seeds dealt in the Composer's order, curves resampled and quantised.
 *   score: { title, seed, palette (Float32Array 256*3), scenes: [{name, from, to, fade, level, layers}], master: [layers] }
 */
export function finish(B, score, meta) {
  const song = B.song;
  // seeds, in the order the Composer's assignSeeds meets them: scenes as written, then the master
  let n = 0;
  const deal = (node) => {
    if (!node || node.seed == null) return;
    node.seed = node.seed === 'auto' ? mixSeed(score.seed, 1000 + n++) : node.seed.fixed != null ? node.seed.fixed : mixSeed(score.seed, node.seed.user);
  };
  const dealLayer = (l) => { for (const m of l.mods) if (m.kind === 'hit' || m.kind === 'ripple') deal(m); deal(l.shape); };
  for (const s of score.scenes) s.layers.forEach(dealLayer);
  (score.master || []).forEach(dealLayer);

  // scenes in time order; a scene that fades in takes its level from 0, and the scene it follows
  // fades out over the same time (engine/score.js weights())
  const list = score.scenes.map((s, i) => ({ ...s, i })).sort((a, b) => a.from - b.from || a.i - b.i);
  const scenes = list.map((r, k) => {
    const next = list[k + 1];
    const lv = r.level ?? 1;
    const keys = [];
    const fade = r.fade || 0;
    if (fade > 0) for (let i = 0; i <= 8; i++) keys.push([r.from + (fade * i) / 8, lv * EASE.inOut(i / 8)]);
    else keys.push([r.from, lv]);
    let end = r.to;
    if (next && next.fade > 0 && Math.abs(next.from - r.to) < 1) {
      for (let i = 0; i <= 8; i++) keys.push([r.to + (next.fade * i) / 8, lv * (1 - EASE.inOut(i / 8))]);
      end = r.to + next.fade;
    }
    return { name: r.name, from: Math.round(r.from), to: Math.round(r.to), end: Math.round(end), gate: Math.round(r.from - 50), level: r.levelVal ? r.levelVal(keys) : { k: keys }, layers: r.layers, mask: r.mask || null };
  });

  const curves = [...B.curves.values()].map((c) => {
    const step = Math.max(1, Math.round(c.hopMs / song.hopMs));
    const q = [];
    for (let i = 0; i < c.values.length; i += step) q.push(Math.max(0, Math.min(255, Math.round(c.values[i] * 255))));
    let a = 0, z = q.length;
    while (a < z && q[a] === 0) a++;
    while (z > a && q[z - 1] === 0) z--;
    // one zero sample is kept at each end so the curve rises from and falls to nothing as in the source
    a = Math.max(0, a - 1); z = Math.min(q.length, z + 1);
    return { name: c.name, hopMs: step * song.hopMs, startMs: a * step * song.hopMs, data: Buffer.from(q.slice(a, z)).toString('base64') };
  });
  const tracks = [...B.tracks.entries()].map(([key, t]) => ({ key, name: t.name, events: t.events.map(([tt, s]) => [Math.round(tt), Math.max(0, Math.min(255, Math.round(s * 255)))]), ...(t.marks ? { marks: t.marks } : {}), ...(t.xy ? { xy: t.xy.map(([x, y]) => [Math.round(x * 255), Math.round(y * 255)]) } : {}) }));
  const trackIndex = new Map(tracks.map((t, i) => [t.key, i]));
  const curveIndex = new Map([...B.curves.keys()].map((k, i) => [k, i]));
  const fixVal = (v) => {
    if (v == null) return null;
    if (typeof v === 'number') return v;
    const o = {};
    if (v.k) o.k = v.k.map(([t, x]) => [Math.round(t), +x.toFixed(5)]);
    else o.b = v.b ?? 0;
    if (v.c != null) { o.c = curveIndex.get(v.c); o.g = v.g ?? 1; if (v.lx) o.lx = v.lx; if (v.dir < 0) o.dir = -1; if (v.mul) o.mul = true; }
    if (v.centre) o.centre = true;
    if (v.taper) o.taper = v.taper;
    return o;
  };
  const fixLayer = (l) => {
    const sh = { ...l.shape };
    for (const k of ['h', 'y', 'w', 'amp', 'density', 'v', 'split', 'rows', 'count', 'x', 'mid', 'more']) if (k in sh) sh[k] = fixVal(sh[k]);
    if (sh.angle && 'track' in sh.angle) sh.angle = { ...sh.angle, track: trackIndex.get(sh.angle.track) };
    if ('track' in sh) sh.track = trackIndex.get(sh.track);
    const mods = l.mods.map((m) => ({ ...m, ...('track' in m ? { track: trackIndex.get(m.track) } : {}), ...('p' in m ? { p: fixVal(m.p) } : {}) }));
    const color = l.color.pal === 't' ? { pal: 't', u: fixVal(l.color.u) } : l.color.solid ? { solid: l.color.solid.map((x) => +x.toFixed(5)) } : l.color;
    return { name: l.name, shape: sh, mods, color, level: fixVal(l.level), blend: l.blend, ...(l.edge ? { edge: true } : {}), ...(l.dots ? { dots: true } : {}), ...(l.row ? { row: true } : {}), ...(l.twinkle ? { twinkle: l.twinkle } : {}) };
  };
  for (const t of tracks) delete t.key;
  const lut = Array.from(score.palette, (x) => Math.max(0, Math.min(65535, Math.round(x * 65535))));
  return {
    format: 'sticks-score2', version: 1, ...meta, durationMs: Math.round(song.durationMs),
    note: score.title,
    beats: Array.from(song.beatsMs, Math.round), bars: Array.from(song.barsMs, Math.round),
    palette: Buffer.from(Uint16Array.from(lut).buffer).toString('base64'),
    palettes: B.palettes.map((p) => ({ n: p.n, data: Buffer.from(Uint16Array.from(Array.from(p.lut, (x) => Math.max(0, Math.min(65535, Math.round(x * 65535))))).buffer).toString('base64') })),
    sticks: B.sticks,
    ...(score.row ? { row: score.row } : {}), ...(score.knee != null ? { knee: score.knee } : {}),
    cellTracks: B.cellTracks.map((c) => ({ name: c.name, cells: c.cells, n: c.n, lerp: c.lerp, times: c.times, data: Buffer.concat(c.frames.map((f) => Buffer.from(f))).toString('base64') })),
    partTracks: B.partTracks,
    curves, tracks,
    scenes: scenes.map((s) => ({ ...s, level: fixVal(s.level), layers: s.layers.map(fixLayer), mask: s.mask ? { ...s.mask, p: fixVal(s.mask.p) } : null })),
    master: (score.master || []).map(fixLayer),
  };
}
