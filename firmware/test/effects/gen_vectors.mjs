// Writes test vectors for the C++ effects port: inputs and the outputs the
// JavaScript effects produce for them. Usage: node gen_vectors.mjs <out-file>
//
// The first line lists the effect ids in index order. Every other line is
//   effectIndex t k gx gn hasColor r g b reduced bn ba0 ba1 ba2 ba3 bl0 bl1 bl2 bl3 wall
//   wake bed day cel celForm celR celG celB i n s outR outG outB
// bn is the beat count, ba the seconds since each of the last four beats (99 = none), bl their
// levels. The music effects (group 'audio') get several beat states; the others get no beats.
// wall is the local time of day in minutes (-1 = not known); Living Day reads it with the wake time,
// the bedtime, the date (its weather) and a celebration (seconds into it, its form and color; -1, -1,
// -1, -1, 0, -1 0 0 when there is none), and gets times across the day, other wake and bed times, the
// weathers and every form of celebration through its length.
// Inputs are rounded to float first, so the JS (double) and the C++ (float)
// see identical inputs and any difference comes from the arithmetic.

import { openSync, writeSync, closeSync } from 'node:fs';
import { EFFECTS, PALETTE } from '../../../app/web/js/effects.js';

const outPath = process.argv[2];
if (!outPath) {
  console.error('usage: node gen_vectors.mjs <out-file>');
  process.exit(2);
}

const f32 = Math.fround;
const fmt = (v) => v.toPrecision(9);

// Multiples of 1/64, so exact in float. Covers the start, small steps,
// several cycles of every effect, and late times (about 40 s).
const T = [0, 1, 32, 65, 200, 333, 640, 901, 1500, 2047, 2560].map((j) => j / 64);
const K = [0, 3, 9];
// Place in the line and how many sticks are in it.
const LINE = [[0.5, 1], [0, 2], [1, 2], [0, 6], [0.4, 6], [1, 6]].map(([gx, gn]) => [f32(gx), gn]);
// null is "auto"; the rest are palette colors.
const COLORS = [null, ...['pink', 'lime'].map((id) => PALETTE.find((p) => p.id === id).rgb.map(f32))];
// a tiny strip, a 4 ft stick, a 5 ft stick, a 6 ft stick (the V2 effects' turn differs on each)
const N = [60, 389, 598, 1008];
const PIXELS_PER_CASE = 8;

const NONE = { bn: 0, ba: [99, 99, 99, 99], bl: [0, 0, 0, 0] };
// Beat states for the music effects: none, one beat at several ages, steady runs, going quiet.
const BEATS = [
  NONE,
  { bn: 1, ba: [0.01, 99, 99, 99], bl: [0.8, 0, 0, 0] },
  { bn: 7, ba: [0.05, 0.55, 1.05, 1.55], bl: [1, 0.6, 0.9, 0.5] },
  { bn: 12, ba: [0.2, 0.7, 1.2, 1.7], bl: [0.4, 1, 0.7, 0.8] },
  { bn: 2, ba: [0.6, 1.1, 99, 99], bl: [0.9, 0.3, 0, 0] },
  { bn: 25, ba: [0.1, 0.5, 0.9, 1.4], bl: [0.7, 0.75, 0.8, 0.85] },
  { bn: 101, ba: [0.033, 0.4, 0.75, 1.1], bl: [0.3, 0.5, 1, 0.2] },
  { bn: 40, ba: [1.5, 2, 2.5, 3], bl: [1, 1, 1, 1] },
  { bn: 9, ba: [2.6, 3.1, 3.6, 4.1], bl: [0.6, 0.6, 0.6, 0.6] },
].map((b) => ({ bn: b.bn, ba: b.ba.map(f32), bl: b.bl.map(f32) }));
const AUDIO_T = [0, 333, 2047].map((j) => j / 64);
const AUDIO_K = [0, 4];
const AUDIO_LINE = [[0.5, 1], [0, 5], [0.5, 5], [0.75, 5], [1, 5]].map(([gx, gn]) => [f32(gx), gn]);

const lines = ['# ' + EFFECTS.map((e) => e.id).join(' ')];

// Living Day: times of day across the night, the dawn, the day, dusk, the evening and the wind-down
// (each hour's first seconds, the shooting stars' and sparks' moments among them), for the default
// wake and bed times and two others, and the five weathers; and each form of celebration through it.
const LD_T = [0, 37.5, 400.25].map(f32);
const LD_WALL = [-1, 0, 300, 390, 405.5, 419.9, 420.25, 435, 450, 480.05, 540.02, 600.05, 663.3, 720.1, 785.4, 900.04, 990, 1000.5,
  1035, 1050, 1080.125, 1100.3, 1140.1, 1169.99, 1200, 1260.15, 1290, 1300.5, 1320.08, 1335, 1349.9, 1439.99].map(f32);
const LD_SLEEP = [[-1, -1], [360, 1320], [540, 60], [600, 900]].map(([a, b]) => [f32(a), f32(b)]);
const LD_CEL = [[1, [0.05, 0.9, 2.2, 6.1, 14.3, 29.4, 31.5]], [5, [0.3, 1.1, 4.2]], [8, [0.4, 3.3, 9.9, 12.2]],
  [2, [0.2, 1.4, 3.6, 9.8, 19.2, 26.5]], [6, [0.5, 2.5, 6.3]], [3, [0.5, 3.4, 6.8, 7.4, 9.1, 13.5, 16.2]], [7, [1.2, 4.6, 5.5]]];
const LD_CEL_WALL = { 1: 750.5, 5: 780.25, 8: 435.5, 2: 1140.5, 6: 1150.75, 3: 1290.5, 7: 1300.25 };
const TEAL = [0, 200 / 255, 180 / 255].map(f32), GOLD = [1, 214 / 255, 10 / 255].map(f32);

const NO_LD = { wake: -1, bed: -1, day: -1, cel: -1, celForm: 0, celCol: [-1, 0, 0] };
function emit(ei, effect, t, ti, k, gx, gn, color, reduced, n, beat, wall = -1, extra = [], ld = NO_LD) {
  const picks = [];
  // Spread over the strip; the time index shifts the picks between cases.
  for (let j = 0; j < PIXELS_PER_CASE; j++) picks.push((Math.floor((j * (n - 1)) / (PIXELS_PER_CASE - 1)) + ti * 3) % n);
  for (const i of [...picks, ...extra]) {
    const s = f32((i + 0.5) / n);
    const out = [0, 0, 0];
    effect.fn(s, i, n, { t, k, gx, gn, color, reduced, bn: beat.bn, ba: beat.ba, bl: beat.bl, wall,
      wake: ld.wake, bed: ld.bed, day: ld.day, cel: ld.cel, celForm: ld.celForm, celCol: ld.celCol[0] >= 0 ? ld.celCol : null }, out);
    const c = color || [0, 0, 0];
    lines.push([
      ei, fmt(t), k, fmt(gx), gn, color ? 1 : 0, fmt(c[0]), fmt(c[1]), fmt(c[2]), reduced ? 1 : 0,
      beat.bn, ...beat.ba.map(fmt), ...beat.bl.map(fmt), fmt(wall),
      fmt(ld.wake), fmt(ld.bed), ld.day, fmt(ld.cel), ld.celForm, ...ld.celCol.map(fmt),
      i, n, fmt(s), fmt(out[0]), fmt(out[1]), fmt(out[2]),
    ].join(' '));
  }
}

EFFECTS.forEach((effect, ei) => {
  if (effect.id === 'livingday') {
    // the colour setting does not change it: two are enough; more pixels, the stars and the sun's
    // core are narrow
    const more = (n, wi) => { const x = []; for (let j = 0; j < 16; j++) x.push((Math.floor((j * (n - 1)) / 15) + 7 * wi + 2) % n); return x; };
    LD_T.forEach((t, ti) => {
      LD_WALL.forEach((wall, wi) => {
        for (const [k, gx, gn] of [[0, f32(0.5), 1], [3, f32(0.4), 6]]) for (const color of COLORS.slice(0, 2)) for (const n of N) {
          const [wake, bed] = LD_SLEEP[(wi + ti) % LD_SLEEP.length];
          emit(ei, effect, t, ti, k, gx, gn, color, false, n, NONE, wall, more(n, wi), { ...NO_LD, wake, bed, day: (wi * 7 + ti) % 11 });
        }
      });
    });
    for (const [form, cels] of LD_CEL) cels.forEach((cel, ci) => {
      for (const [k, gx, gn] of [[0, f32(0.5), 1], [2, f32(0.25), 5], [3, f32(0.4), 6]]) for (const n of N) for (const celCol of [[-1, 0, 0], TEAL, GOLD]) {
        const wall = f32(LD_CEL_WALL[form] + Math.round(cel * 64) / 64 / 60);
        emit(ei, effect, f32(100), ci, k, gx, gn, null, false, n, NONE, wall, more(n, ci + form),
          { ...NO_LD, day: form, cel: Math.round(cel * 64) / 64, celForm: form, celCol });   // in 64ths, exact in float
      }
    });
    return;
  }
  for (const reduced of [false, true]) {
    if (effect.group === 'audio') {
      AUDIO_T.forEach((t, ti) => {
        for (const beat of BEATS) for (const k of AUDIO_K) for (const [gx, gn] of AUDIO_LINE) for (const color of COLORS) {
          for (const n of [389, 598, 1008]) emit(ei, effect, t, ti + beat.bn, k, gx, gn, color, reduced, n, beat);
        }
      });
      continue;
    }
    T.forEach((t, ti) => {
      for (const k of K) for (const [gx, gn] of LINE) for (const color of COLORS) for (const n of N) {
        emit(ei, effect, t, ti, k, gx, gn, color, reduced, n, NONE);
      }
    });
  }
});

// Written in pieces: the whole file is longer than one string may be.
const fd = openSync(outPath, 'w');
for (let j = 0; j < lines.length; j += 50000) writeSync(fd, lines.slice(j, j + 50000).join('\n') + '\n');
closeSync(fd);
console.log(`${lines.length - 1} vectors -> ${outPath}`);
