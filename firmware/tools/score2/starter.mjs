// The Composer's automatic starter score, written for the sticks.
//
// This is the Composer's scores/_starter.js (the copy the owner watches: the timeline-marks
// worktree, installed 2026-12-01, with the short landing flash of SHOW-DESIGN rule 15) taken over
// line for line. What a section is, where a drop lands, which drums are a roll, every height,
// level, colour and time constant are the starter's own; only the way a layer is written down
// differs (plain data for tools/score2/score2.h in place of the engine's closures). Keep the two
// in step: a change to the look belongs in the Composer first.
//
// What it does, per section (the starter's own summary):
//   quiet (no drums, no bass)  a low glow that follows the pads, the voice as a band when there is one
//   groove (drums or bass)     ground that follows the bass, light from the floor on each kick,
//                              backbeat hits high on one stick; the loudest section gets hats,
//                              sweeps and full brightness
//   build                      a rise that ends in a moment of black before the drop
//   break                      sparse points of light on plucked notes
//   intro / outro              a glow that rises / drains
// The same group letter gets the same look when the same material returns. Two or three colours
// come from the song's key.
//
// `opts.bike` (default off: the starter exactly) holds the few changes made for the bike; each is
// listed where it is applied.

import { paletteLut, hsl, rampKeys } from './lib.mjs';

const NOTE = { C: 0, 'C#': 1, Db: 1, D: 2, 'D#': 3, Eb: 3, E: 4, F: 5, 'F#': 6, Gb: 6, G: 7, 'G#': 8, Ab: 8, A: 9, 'A#': 10, Bb: 10, B: 11 };

function hashStr(s) {
  let h = 2166136261;
  for (let i = 0; i < s.length; i++) h = Math.imul(h ^ s.charCodeAt(i), 16777619);
  return (h >>> 0) / 4294967296;
}

/** Two or three colours from the key: major songs warm, minor songs cool (the starter's rule). opts.hue overrides the hue. */
export function colours(song, opts = {}) {
  const key = song.json.harmony && song.json.harmony.key;
  let minor, idx;
  if (key && key.tonic in NOTE && (key.confidence ?? 1) >= 0.5) {
    minor = key.mode === 'minor';
    idx = NOTE[key.tonic];
  } else {
    const r = hashStr(song.id || song.title || 'song');
    minor = r < 0.35;
    idx = Math.floor(hashStr(`${song.id}k`) * 12);
  }
  const h = opts.hue != null ? Number(opts.hue) : minor ? 205 + idx * (95 / 11) : 345 + idx * (75 / 11);
  const stops = [[0, hsl(h, 0.85, 0.1)], [0.4, hsl(h, 0.9, 0.34)], [0.75, hsl(h + 22, 0.9, 0.55)], [1, hsl(h + 38, 0.7, 0.82)]];
  return { hue: h, stops, pal: paletteLut(stops), base: hsl(h, 0.85, 0.5), accent: hsl(h + 30, 0.9, 0.62), pale: hsl(h + 45, 0.55, 0.86), deep: hsl(h - 25, 0.9, 0.3) };
}

/** Strong drums: kick 0.6, tom 0.5, backbeat (or snare) 0.6, hat 0.9. Sorted, [t, name, strength]. */
export function strongDrums(song) {
  const E = song.json.events || {};
  const bb = E.backbeat && E.backbeat.length ? 'backbeat' : 'snare';
  const out = [];
  for (const [name, min] of [['kick', 0.6], ['tom', 0.5], [bb, 0.6], ['hat', 0.9]]) {
    for (const [t, k] of song.events(name, 0, song.durationMs, { min })) out.push([t, name, k]);
  }
  return out.sort((a, b) => a[0] - b[0]);
}

/** Where the music lands near a section boundary b (the starter's landingTime). */
export function landingTime(song, b, drums = strongDrums(song)) {
  const bar = song.barLength(b);
  const win = drums.filter(([t]) => t >= b - 0.75 * bar && t <= b + bar);
  if (!win.length) return b;
  const kicks = drums.filter((d) => d[1] === 'kick').map((d) => d[0]);
  const count = (a, z) => kicks.filter((t) => t > a && t <= z).length;
  const start = win.find(([t, name]) => name === 'kick' && count(t, t + bar) >= 2 && count(t - bar, t - 1) <= 1);
  let best = start ? start[0] : null;
  if (best == null) for (const [t] of win) if (Math.abs(t - b) <= 0.25 * bar && (best == null || Math.abs(t - b) < Math.abs(best - b))) best = t;
  if (best == null) return b;
  if (best - b > 150) {
    const struck = [...song.events('snare', b - 80, b + 80, { min: 0.7 }), ...song.events('perc', b - 80, b + 80, { min: 0.7 })].map(([t]) => t);
    if (struck.length) return struck.reduce((a, t) => (Math.abs(t - b) < Math.abs(a - b) ? t : a));
  }
  return best;
}

/** Real drum rolls (the starter's strictRolls). */
export function strictRolls(song, drums = strongDrums(song)) {
  const END = song.durationMs;
  const merged = [...song.events('perc', 0, END, { min: 0.9 }), ...song.events('hat', 0, END, { min: 0.9 })].map(([t]) => t).sort((a, b) => a - b);
  const hits = [];
  for (const t of merged) if (!hits.length || t - hits[hits.length - 1] >= 40) hits.push(t);
  const rolls = [];
  let cur = [];
  const flush = () => {
    if (cur.length >= 6) {
      const start = cur[0], end = cur[cur.length - 1], dur = end - start;
      const before = hits.filter((t) => t >= start - 8000 && t < start).length / 8;
      if (dur <= 6000 && cur.length / (dur / 1000) >= 2 * before) {
        const big = drums.find(([t]) => t > end + 100 && t < end + 900);
        rolls.push({ start, end, hits: cur, big: big ? big[0] : null });
      }
    }
    cur = [];
  };
  for (const t of hits) {
    if (cur.length && t - cur[cur.length - 1] > 450) flush();
    cur.push(t);
  }
  flush();
  return rolls;
}

export default function starter(song, B, opts = {}) {
  const bike = opts.bike || {};
  const C = colours(song, opts);
  const J = song.json;
  const END = song.durationMs;
  const secs = (J.sections || []).filter((s) => s.endMs > s.startMs).map((s) => {
    const st = s.stems || {};
    return { ...s, group: s.group || s.label || '?', energy: s.energy ?? 0.5 * (st.drums ?? 0) + 0.3 * (st.bass ?? 0) + 0.1 * (st.vocals ?? 0) + 0.1 * (st.other ?? 0) };
  });
  const has = (ev) => (J.events && J.events[ev] && J.events[ev].length > 0);
  const backbeat = has('backbeat') ? 'backbeat' : has('snare') ? 'snare' : null;
  const kickEv = has('kick') ? 'kick' : null;
  const pluckEv = has('pluck') ? 'pluck' : has('other') ? 'other' : null;

  const emax = Math.max(0.05, ...secs.map((s) => s.energy ?? 0));
  const groups = [];
  for (const s of secs) if (!groups.includes(s.group)) groups.push(s.group);
  const gi = (s) => Math.max(0, groups.indexOf(s.group));

  const pal = (o) => B.along(o);
  const tintOf = (hex) => B.solid(hex);

  // --- pieces ----------------------------------------------------------------------------

  const voiceLayer = ({ y, lag = 900, dir = 1, size = 0.2, color, level, mods = [] }) =>
    B.layer({ name: 'voice', shape: B.voice({ y, lag, dir, size }), color, level, mods });

  const glow = ({ lo, hi, level = 1, soft = 0.25, rise = 800, fall = 2500, mods = [] }) =>
    B.layer({ name: 'glow', shape: B.fill(B.follow('other.level', rise, fall, { lo, hi }), { soft }), color: pal({ scale: 1.4 }), level, mods });
  const haze = (level, mods = []) =>
    B.layer({ name: 'haze', shape: B.noise({ speed: 0.12, driftY: 0.08, contrast: 1.6, seed: 3 }), color: pal({}), level, mods });

  const ground = ({ lo = 0.12, hi = 0.46, level = 0.7 }) =>
    B.layer({ name: 'ground', shape: B.fill(B.follow('bass.level', 20, 350, { lo, hi }), { soft: 0.14 }), color: pal({ scale: 1.7 }), level });

  const kick = ({ height, sticks = 'all', level = 0.85, decay = 130, tint, min = 0.35 }) =>
    B.layer({ name: 'kick', shape: B.fill(height, { soft: 0.3 }), mods: [B.hit(B.events('kick', min), { decay, sticks })], color: tintOf(tint), level });

  const chatter = ({ level = 0.5, min = 0.5, tint, y = 0.78 }) =>
    B.layer({ name: 'backbeat', shape: B.band(y, 0.3, { soft: 0.1 }), mods: [B.hit(B.events(backbeat, min), { decay: 90, sticks: 'one' })], color: tintOf(tint), level });

  const hats = ({ level = 0.5 }) =>
    B.layer({ name: 'hats', shape: B.sparkle({ density: B.smooth('drums.hat', 120, { lo: 0, hi: 0.03 }), life: 140, rampY: true }), color: tintOf(C.pale), level });

  // Plucked notes as points of light: across the line by where the note sits in the stereo
  // picture (widened), up the stick by its pitch.
  const points = ({ from, to, min = 0.35, decay = 700, size = 0.075, spread = 3.5, tint, level = 1 }) => {
    const ev = (J.events && J.events[pluckEv]) || [];
    const pan = (J.eventPan && J.eventPan[pluckEv]) || [];
    const list = [];
    for (let i = 0; i < ev.length; i++) {
      const [t, k] = ev[i];
      if (t < from || t >= to || k < min) continue;
      const p = song.has('other.pitch') ? song.read('other.pitch', t + 40) : 0;
      list.push({ t, k, x: Math.min(1, Math.max(0, 0.5 + (((pan[i] ?? 128) - 128) / 128) * spread)), y: p > 0 ? 0.2 + 0.65 * p : 0.25 + 0.5 * ((i * 0.618) % 1) });
    }
    list.sort((a, b) => a.t - b.t);
    const track = B.track(`notes ${Math.round(from)}-${Math.round(to)}`, list.map((e) => [e.t, e.k]), list.map((e) => [e.x, e.y]));
    return B.layer({ name: 'points', shape: B.points(track, { decay, size }), color: tintOf(tint), level });
  };

  // a slow band that crosses the line once every few bars, so bars are never identical
  const drift = (level, bars = 4, mods = []) =>
    B.layer({ name: 'drift', shape: B.band(0.5, 0.7, { soft: 0.25 }), mods: [B.sweep({ bars, w: 0.35, soft: 0.3 }), ...mods], color: tintOf(C.accent), level });

  const stars = ({ density, level = 0.45 }) => B.layer({ name: 'stars', shape: B.sparkle({ density, life: 1400, seed: 7 }), color: tintOf(C.pale), level });

  const blackBefore = (t, beats = 1) => B.layer({ name: 'black', shape: B.collapse(t - beats * song.beatLength(t), 140), blend: 'mask' });
  // The landing of a drop: the whole line at once, gone within a beat (SHOW-DESIGN rule 15).
  // bike.landing 'palette': the same hit coloured up the stick from the song's palette (its pale
  // colour only at the top) in place of one pale colour on every pixel, so no frame is a whole
  // stick of near-white.
  const landing = (t, level = 1.1) =>
    B.layer({ name: 'landing', shape: B.full(), mods: [B.hit(B.track(`landing ${Math.round(t)}`, [[t, 1]]), { decay: 200 })], color: bike.landing === 'palette' ? pal({ offset: 0.3, scale: 0.7 }) : tintOf(C.pale), level });

  // --- sections -> scenes ----------------------------------------------------------------

  const n = secs.length;
  const scenes = [];
  const barMs = (t) => song.barLength(t);
  const kind = (s, i) => {
    const d = s.stems?.drums ?? 0, b = s.stems?.bass ?? 0;
    if (s.label === 'build') return 'build';
    if (s.label === 'intro' && d < 0.3) return 'intro';
    if (s.label === 'outro') return 'outro';
    if (s.label === 'break' || (d < 0.3 && b < 0.3 && i > 0 && i < n - 1)) return 'break';
    if (d < 0.3 && b < 0.3) return i === 0 ? 'intro' : 'quiet';
    return 'groove';
  };

  // a drop that follows a longer section gets a short rise and a beat of black at that section's tail
  const riseAt = secs.map((s, i) => {
    const nx = secs[i + 1];
    if (!nx || kind(s, i) === 'build' || s.endMs - s.startMs < 8 * barMs(s.startMs)) return null;
    const drop = nx.label === 'drop' || ((nx.energy ?? 0) - (s.energy ?? 0) > 0.3 && (nx.stems?.drums ?? 0) > 0.5);
    return drop ? s.endMs - 2 * barMs(s.endMs - 1) : null;
  });

  const drums = strongDrums(song);
  const allRolls = strictRolls(song, drums);
  const marks = [];   // the owner's markers: none on the bike
  const intoDropAt = secs.map((s, i) => {
    const p = secs[i - 1];
    return !!p && (s.label === 'drop' || ((s.energy ?? 0) - (p.energy ?? 0) > 0.3 && (s.stems?.drums ?? 0) > 0.5));
  });
  const lands = secs.map((s, i) => {
    if (!intoDropAt[i]) return null;
    const b = s.startMs;
    let L = landingTime(song, b, drums);
    if (Math.abs(L - b) < 10) L = b;
    return Math.max(L, secs[i - 1].startMs + 500);
  });
  const endOf = (i) => (i < n - 1 && lands[i + 1] != null ? lands[i + 1] : secs[i].endMs);
  const fadeBars = (t, bars) => song.timeOfBar(song.barAt(t) + bars) - t;
  const fadeBeats = (t, beats) => song.timeOfBeat(song.beatAt(t) + beats) - t;

  secs.forEach((s, i) => {
    const k = kind(s, i);
    const prev = secs[i - 1];
    const from = s.startMs;
    const sceneFrom = lands[i] != null ? lands[i] : from;
    const to = i === n - 1 ? END : endOf(i);
    const sceneTo = riseAt[i] != null ? riseAt[i] : to;
    // when a landing moves a scene's ends, its slow ramps keep the bar timing they had
    const pinned = sceneFrom !== from || (i !== n - 1 && to !== s.endMs);
    const pin = (o = {}) => (pinned ? { ...o, from, to: riseAt[i] != null ? riseAt[i] : i === n - 1 ? END : s.endMs } : o);
    const ramp = (a, b, o = {}) => B.keys(rampKeys(a, b, o.from ?? sceneFrom, o.to ?? sceneTo, o.ease));
    const e = Math.min(1, (s.energy ?? 0.5) / emax);
    const loudest = e >= 0.995;
    const lvl = 0.5 + 0.5 * e * e * e;
    const g = gi(s);
    const stickMode = ['cycle', 'alternate', 'bounce'][g % 3];
    const tint = [C.pale, C.accent, C.base][g % 3];
    const vocals = (s.stems?.vocals ?? 0) > 0.3;
    const len = s.endMs - s.startMs;
    const name = `${s.label} ${s.group}${secs.filter((x) => x.group === s.group && x.label === s.label).length > 1 ? ` (${secs.slice(0, i + 1).filter((x) => x.group === s.group && x.label === s.label).length})` : ''}`;
    const jump = prev && (s.energy ?? 0) - (prev.energy ?? 0) > 0.3 && (s.stems?.drums ?? 0) > 0.5;
    const intoDrop = s.label === 'drop' || jump;
    const fade = intoDrop ? 0 : fadeBars(sceneFrom, 1);
    const layers = [];

    if (k === 'intro') {
      const mask = B.inOut(ramp(0.45, 1, pin({ ease: 'out' })), { soft: 0.6 });
      layers.push(glow({ lo: 0.1, hi: 0.45, level: ramp(0.7, 1.4, pin()), mods: [mask] }), haze(ramp(0, 0.16, pin()), [mask]), drift(ramp(0, 0.3, pin()), 4, [mask]));
      if (vocals) layers.push(voiceLayer({ y: 0.5, color: tintOf(C.accent), level: 0.8 }));
    } else if (k === 'quiet') {
      layers.push(glow({ lo: 0.1, hi: 0.45, level: 1.2 }), haze(0.15), drift(0.25, 4));
      if (vocals) layers.push(voiceLayer({ y: 0.55, dir: g % 2 ? -1 : 1, color: tintOf(C.accent), level: 0.85 }));
    } else if (k === 'break') {
      layers.push(glow({ lo: 0.04, hi: 0.26, level: 0.6 }));
      if (pluckEv) layers.push(points({ from: s.startMs, to: s.endMs, tint: C.accent, level: 1.1 }));
      else layers.push(stars({ density: 0.004 }));
      layers.push(stars({ density: ramp(0.001, 0.004, pin()), level: 0.3 }));
      if (vocals) layers.push(voiceLayer({ y: 0.6, dir: -1, color: tintOf(C.pale), level: 0.6 }));
    } else if (k === 'build') {
      layers.push(
        B.layer({ name: 'rise', shape: B.fill(ramp(0.3, 1, pin({ ease: 'in' })), { soft: 0.22 }), color: pal({}), level: ramp(0.55, 1.05, pin()) }),
        B.layer({ name: 'rise sparks', shape: B.sparkle({ density: ramp(0.004, 0.1, pin({ ease: 'in3' })), life: 120 }), color: tintOf(C.pale), level: 0.85 }),
      );
      layers.push(drift(0.3, 2));
      if (backbeat) layers.push(chatter({ level: ramp(0.1, 0.55, pin()), tint, min: 0.4 }));
      layers.push(blackBefore(to));
    } else if (k === 'outro') {
      layers.push(B.layer({ name: 'drain', shape: B.fill(ramp(0.35, 0.1, { from, to }), { soft: 0.22 }), color: pal({ scale: 1.8 }), level: ramp(0.8, 0.35, { from, to }) }));
      layers.push(haze(0.14), drift(0.35, 4));
      if ((s.stems?.drums ?? 0) > 0.3 && kickEv) layers.push(kick({ height: 0.3, tint, level: 0.5, sticks: 'cycle' }));
      if (vocals) layers.push(voiceLayer({ y: 0.5, color: tintOf(C.accent), level: 0.6 }));
    } else {
      // groove
      const hasBass = (s.stems?.bass ?? 0) > 0.4;
      if (hasBass) layers.push(ground({ level: 0.55 + 0.25 * e }));
      else layers.push(glow({ lo: 0.08, hi: 0.35, level: 0.8 }));
      if (kickEv && (s.stems?.drums ?? 0) > 0.3) layers.push(kick({ height: 0.3 + 0.42 * e * e * e, sticks: stickMode, tint, level: 0.6 + 0.35 * e }));
      if (backbeat && (s.stems?.drums ?? 0) > 0.5 && e > 0.55) layers.push(chatter({ level: 0.45, tint: C.pale }));
      if (loudest) {
        layers.push(hats({ level: 0.55 }));
        layers.push(B.layer({ name: 'top sweep', shape: B.band(0.86, 0.22, { soft: 0.1 }), mods: [B.sweep({ div: 1, w: 0.28, soft: 0.2 })], color: B.over(ramp(0.95, 0.6, pin())), level: 0.5 }));
      } else if (len > 14 * barMs(s.startMs)) {
        // a long section: a sweep joins for its second half, so it does not stand still
        layers.push(B.layer({ name: 'top sweep', shape: B.band(0.84, 0.2, { soft: 0.1 }), mods: [B.sweep({ div: 1, w: 0.25, soft: 0.2 })], color: tintOf(C.accent), level: ramp(0, 0.4, { from: from + len * 0.5, to: from + len * 0.7 }) }));
      }
      layers.push(haze(0.12), drift(0.3));
      if (vocals && e < 0.95) layers.push(voiceLayer({ y: 0.74, lag: 500, dir: -1, size: 0.22, color: tintOf(C.pale), level: 0.8, mods: [B.inOut(B.follow('vocals.level', 150, 1800, { lo: 0.15, hi: 1 }), { soft: 0.5 })] }));
      if (intoDrop) layers.push(landing(sceneFrom));
    }

    scenes.push({ name, kind: k, from: sceneFrom, to: sceneTo, fade, level: k === 'groove' ? lvl : 1, layers });
  });

  for (let i = 0; i < n - 1; i++) {
    if (riseAt[i] == null) continue;
    const s = secs[i], nx = secs[i + 1];
    const riseEnd = endOf(i);
    const pinR = (o = {}) => (riseEnd !== s.endMs ? { ...o, from: riseAt[i], to: s.endMs } : o);
    const ramp = (a, b, o = {}) => B.keys(rampKeys(a, b, o.from ?? riseAt[i], o.to ?? riseEnd, o.ease));
    scenes.push({
      name: `rise before ${nx.label} ${nx.group}`, kind: 'rise', from: riseAt[i], to: riseEnd, fade: fadeBeats(riseAt[i], 2), level: 1,
      layers: [
        B.layer({ name: 'rise', shape: B.fill(ramp(0.25, 0.9, pinR({ ease: 'in' })), { soft: 0.22 }), color: pal({}), level: ramp(0.5, 1, pinR()) }),
        B.layer({ name: 'rise sparks', shape: B.sparkle({ density: ramp(0.003, 0.08, pinR({ ease: 'in3' })), life: 120 }), color: tintOf(C.pale), level: 0.8 }),
        blackBefore(riseEnd),
      ],
    });
  }

  // --- drum rolls: master layers, drawn over every scene ------------------------------------------
  const landed = lands.filter((t) => t != null);
  const nearLanding = (t) => landed.some((l) => Math.abs(l - t) < 150);
  const protect = [];
  secs.forEach((sc, i) => {
    if (kind(sc, i) === 'build') protect.push([sc.startMs, endOf(i)]);
    if (riseAt[i] != null) protect.push([riseAt[i], endOf(i)]);
  });
  const inBuild = (t) => protect.some(([a, z]) => t >= a && t < z);
  const beforeLanding = (t) => landed.some((l) => t >= l - barMs(l) && t <= l + 150);
  const rolls = allRolls.map((r) => ({ ...r, full: r.big != null && marks.some((m) => m.kind === 2 && Math.abs(m.t - r.big) <= 500) }))
    .filter((r) => r.full || !(inBuild(r.start) || beforeLanding(r.big ?? r.end)));
  const closeAt = (t) => {
    let m = 1;
    for (const r of rolls) {
      const floor = r.full ? 0 : r.big != null ? 0.45 : 0.7;
      const stop = r.big ?? r.end + 300;
      if (t < r.start || t >= stop) continue;
      if (t < r.end) {
        const u = (t - r.start) / (r.end - r.start), q = (1 - u) * (1 - u);
        m *= r.full ? q : 1 - (1 - floor) * (1 - q);
      } else m *= floor;
    }
    return m;
  };
  const rollAccents = rolls.filter((r) => !r.full && r.big != null && !nearLanding(r.big)).map((r) => r.big);
  const accents = [...rollAccents].sort((a, b) => a - b);
  const master = [];
  if (rolls.length) {
    // the dimming over each roll as keys: sampled every 20 ms inside a roll, 1 outside
    const keys = [[0, 1]];
    for (const r of rolls) {
      const stop = r.big ?? r.end + 300;
      keys.push([r.start - 1, 1]);
      for (let t = r.start; t < stop; t += 20) keys.push([t, closeAt(t)]);
      keys.push([stop - 1, closeAt(stop - 1)], [stop, closeAt(stop)]);
    }
    keys.sort((a, b) => a[0] - b[0]);
    master.push(B.layer({ name: 'roll dims the light', shape: B.scalar(B.keys(keys)), blend: 'mask' }));
    master.push(B.layer({ name: 'roll hits', shape: B.band(0.72, 0.5, { soft: 0.1 }), mods: [B.hit(B.track('roll hits', rolls.flatMap((r) => r.hits.map((t) => [t, 1])).sort((a, b) => a[0] - b[0])), { decay: 85, sticks: 'cycle' })], color: tintOf(C.pale), level: 0.9 }));
  }
  if (accents.length) master.push(B.layer({ name: 'accents', shape: B.fill(0.88, { soft: 0.3 }), mods: [B.hit(B.track('accents', accents.map((t) => [t, 1])), { decay: 420 })], color: tintOf(C.accent), level: 0.8 }));

  return {
    title: `${song.title} (starter score, automatic)`,
    seed: 5,
    knee: 0.75,
    palette: C.pal,
    colours: C,
    scenes,
    master,
    facts: { rolls: rolls.length, landings: landed.map(Math.round), kinds: secs.map((s, i) => kind(s, i)) },
  };
}
