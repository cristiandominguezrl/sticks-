#!/usr/bin/env node
// Reference picture: renders a Composer score (the automatic starter, or a written score) for a
// line of bike sticks with the Composer's own engine, read in place and never written to, and
// stores the frames in the "s2 frames" layout that s2_host (the firmware prototype) also writes,
// so tools/score2/compare.py can lay the two side by side and measure the difference.
//
//   node ref_render.mjs --features <file.features.json> --out out/<id>.ref.frames
//        [--score <score.js>] [--stage <composer app/stage folder>] [--sticks 4] [--px 400]
//        [--rows 100] [--step 20] [--from 0] [--to <ms>]
//
// Frames layout: a text line of JSON ({frames, sticks, rows, stepMs, fromMs, px, title}), a
// newline, then frames x sticks x rows x 3 little-endian uint16 values of linear light
// (65535 = full), each row the mean of px/rows pixels, row 0 at the floor.
import { readFileSync, writeFileSync, mkdirSync } from 'node:fs';
import { resolve, dirname, join } from 'node:path';
import { pathToFileURL, fileURLToPath } from 'node:url';

const HERE = dirname(fileURLToPath(import.meta.url));
const a = {};
for (let i = 2; i < process.argv.length; i++) if (process.argv[i].startsWith('--')) a[process.argv[i].slice(2)] = process.argv[i + 1]?.startsWith('--') ? true : process.argv[++i];
const STAGE = resolve(a.stage || join(HERE, '../../../../../sticks-composer-worktrees/timeline-marks/app/stage'));
const scorePath = resolve(a.score || join(STAGE, 'scores/_starter.js'));
const S = Number(a.sticks ?? 4), PX = Number(a.px ?? 400), ROWS = Number(a.rows ?? 100), STEP = Number(a.step ?? 20);
if (!a.features || !a.out) { console.error('give --features and --out'); process.exit(2); }

const { Features, compile } = await import(pathToFileURL(join(STAGE, 'engine/index.js')).href);
const mod = await import(pathToFileURL(scorePath).href);
const f = new Features(JSON.parse(readFileSync(resolve(a.features), 'utf8')));
const show = compile(mod, f, { sticks: S, pixels: PX });
const T0 = Number(a.from ?? 0), T1 = Number(a.to ?? f.durationMs);
const frames = Math.floor((T1 - T0) / STEP);
const per = PX / ROWS;
const out = new Uint16Array(frames * S * ROWS * 3);
const t00 = performance.now();
for (let k = 0; k < frames; k++) {
  const { lin } = show.render(T0 + k * STEP);
  let o = k * S * ROWS * 3;
  for (let s = 0; s < S; s++) for (let r = 0; r < ROWS; r++) {
    let R = 0, G = 0, B = 0;
    for (let j = Math.floor(r * per), e = Math.floor((r + 1) * per); j < e; j++) { const i = (s * PX + j) * 3; R += lin[i]; G += lin[i + 1]; B += lin[i + 2]; }
    const n = Math.floor((r + 1) * per) - Math.floor(r * per);
    out[o++] = Math.min(65535, Math.round((R / n) * 65535)); out[o++] = Math.min(65535, Math.round((G / n) * 65535)); out[o++] = Math.min(65535, Math.round((B / n) * 65535));
  }
}
const head = JSON.stringify({ frames, sticks: S, rows: ROWS, stepMs: STEP, fromMs: T0, px: PX, title: show.title, source: 'composer' }) + '\n';
mkdirSync(dirname(resolve(a.out)), { recursive: true });
writeFileSync(resolve(a.out), Buffer.concat([Buffer.from(head), Buffer.from(out.buffer)]));
console.log(`${show.title}: ${frames} frames, ${((performance.now() - t00) / frames).toFixed(2)} ms a frame -> ${a.out}`);
if (a.scenes) for (const r of show.scenes) console.log(`  ${(r.from / 1000).toFixed(2).padStart(7)} - ${(r.to / 1000).toFixed(2).padStart(7)}  fade ${Math.round(r.fade)}  ${r.name}`);
