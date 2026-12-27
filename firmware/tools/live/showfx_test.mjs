// Compares app/web/js/showfx.js with the C++ in firmware/src/parade.h.
// usage: node showfx_test.mjs <dump file made by fx_dump>
// Each dump line is one case: its inputs, a digest of the C++ frame's integer contents, and every
// pixel as lround(v * 1e6). The port is run on the same inputs and both are compared.
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';
import { showDraw, showPixel, PROG } from '../../../app/web/js/showfx.js';

const file = process.argv[2];
if (!file) { console.error('usage: node showfx_test.mjs <dump file>'); process.exit(2); }

// The same digest as fx_dump.cpp: FNV-1a over the integer contents of a frame.
function digest(f) {
  let h = 2166136261;
  const w = (v) => { h = Math.imul((h ^ v) >>> 0, 16777619) >>> 0; };
  w(f.step24); w(f.flip ? 1 : 0); w(f.grad ? 1 : 0);
  for (let k = 0; k < 3; k++) { w(f.bgA[k]); w(f.bgB[k]); }
  w(f.m0); w(f.dm); w(f.nb);
  for (let k = 0; k < 8; k++) { w(f.la[k]); w(f.lb[k]); }
  for (let k = 0; k < 3; k++) { w(f.blA[k]); w(f.blB[k]); }
  w(f.fill ? 1 : 0); w(f.fillTop >>> 0);
  for (let k = 0; k < 3; k++) w(f.fillCol[k]);
  w(f.bands);
  for (let b = 0; b < f.bands; b++) {
    const B = f.band[b];
    w(B.head >>> 0); w(B.up); w(B.down); w(B.invUp); w(B.invDown);
    for (let k = 0; k < 3; k++) w(B.col[k]);
    w(B.lvl);
  }
  w(f.spDensity);
  for (let k = 0; k < 3; k++) w(f.spCol[k]);
  w(f.spT); w(f.spSeed); w(f.spTop >>> 0); w(f.spLow >>> 0);
  for (let k = 0; k < 3; k++) w(f.flash[k] >>> 0);
  w(new Uint32Array(Float32Array.of(f.scale).buffer)[0]);
  return h;
}

const names = Object.keys(PROG);
const lines = readFileSync(file, 'utf8').split('\n').filter((l) => l.trim());
const perEffect = {};
let bad = 0, badDigest = 0, maxDiff = 0, firstBad = null;
const out = [0, 0, 0];

for (const line of lines) {
  const t = line.trim().split(/\s+/).map(Number);
  const cue = { effect: t[0], set: t[1], group: t[2], speed: t[3], brightness: t[4], color: t.slice(5, 13) };
  const [seedAt, rb, lenB, prog, dur, pos, n, pixels] = t.slice(13, 21);
  const hasFeel = t[21] === 1;
  const feel = hasFeel ? { kickAge: t[22], beatMs: t[23], kick: t[24], bass: t[25], high: t[26], loud: t[27] } : null;
  const wantDigest = t[28];
  const px = t.slice(29);
  const key = cue.effect < PROG.PROG_COUNT ? names[cue.effect] : `out-of-range ${cue.effect}`;
  perEffect[key] = (perEffect[key] || 0) + 1;

  const f = showDraw(cue, seedAt, rb, lenB, prog, dur, pos, n, pixels, feel, process.argv.includes('--held'));
  let caseBad = false;
  if (digest(f) !== wantDigest) { badDigest++; caseBad = true; }
  for (let i = 0; i < pixels; i++) {
    showPixel(f, i, pixels, out);
    for (let k = 0; k < 3; k++) {
      const got = Math.round(out[k] * 1e6), want = px[i * 3 + k];
      const d = Math.abs(got - want);
      if (d > maxDiff) maxDiff = d;
      if (d !== 0) caseBad = true;
    }
  }
  if (caseBad) { bad++; if (!firstBad) firstBad = line.slice(0, 160); }
}

const flagsSeen = new Set();
for (const line of lines) flagsSeen.add(Number(line.split(' ')[1]));
console.log('cases per effect:', Object.entries(perEffect).map(([k, v]) => `${k}=${v}`).join(' '));
console.log(`single flags seen: ${[1, 2, 4, 8, 16, 32, 64].every((b) => flagsSeen.has(b))}`);
if (firstBad) console.log('first mismatch:', firstBad);
console.log(`cases ${lines.length}, mismatching ${bad} (frame digest ${badDigest}), max abs diff ${maxDiff}`);
process.exit(bad ? 1 : 0);
