// Render effects on simulated sticks: contact sheets, spacetime images and stats.
// usage: node render.mjs <effects module path> <effect id[,id...]> [--stick pvc] [--count 2] [--t0 0] [--dur 4]
//        [--frames 8] [--fps 40] [--out dir] [--color pink|#rrggbb] [--tag v1] [--speed 1] [--wide 1.6]
import { writePNG } from './png.mjs';
import { STICKS, pipeline, evalEffect, renderRow, spacetime, text, blank, blit } from './stick.mjs';
import { mkdirSync } from 'node:fs';
import { resolve } from 'node:path';

const args = process.argv.slice(2);
const opt = (k, d) => { const j = args.indexOf('--' + k); return j >= 0 ? args[j + 1] : d; };
const modPath = resolve(args[0]);
const ids = args[1].split(',');
const stickKind = opt('stick', 'pvc');
const count = +opt('count', 2);
const t0 = +opt('t0', 0), dur = +opt('dur', 4), nFrames = +opt('frames', 8), fps = +opt('fps', 40);
const outDir = resolve(opt('out', 'out'));
const tag = opt('tag', 'v1');
const speed = +opt('speed', 1);
const wide = +opt('wide', 1.6);
const stDur = +opt('stdur', 12);
const colorArg = opt('color', null);
const beatsArg = opt('bpm', null);
mkdirSync(outDir, { recursive: true });

const mod = await import(modPath);
const list = mod.EFFECTS;
const PALETTE = mod.PALETTE || [];
function colorOf(a) {
  if (!a) return null;
  if (a[0] === '#') { const v = parseInt(a.slice(1), 16); return [(v >> 16 & 255) / 255, (v >> 8 & 255) / 255, (v & 255) / 255]; }
  const p = PALETTE.find((q) => q.id === a); return p ? p.rgb.slice() : null;
}
const color = colorOf(colorArg);
const st = STICKS[stickKind];

// beats: a steady made-up beat at bpm, levels varying
function beatCtx(tReal) {
  if (!beatsArg) return { bn: 0, ba: [99, 99, 99, 99], bl: [0, 0, 0, 0] };
  const per = 60 / +beatsArg;
  const nb = Math.floor(tReal / per) + 1;
  const ba = [], bl = [];
  for (let j = 0; j < 4; j++) {
    const b = nb - j;
    if (b < 1) { ba.push(99); bl.push(0); continue; }
    ba.push(tReal - (b - 1) * per);
    bl.push(0.55 + 0.45 * (((b * 2654435761) >>> 0) % 1000) / 1000);
  }
  return { bn: nb, ba, bl };
}

function ctxFor(k, tEff, tReal) {
  const gn = count;
  const gx = gn > 1 ? k / (gn - 1) : 0.5;
  const b = beatCtx(tReal);
  return { t: tEff, k, gx, gn, color, reduced: false, bn: b.bn, ba: b.ba, bl: b.bl, wall: 720 };
}

for (const id of ids) {
  const fx = list.find((e) => e.id === id);
  if (!fx) { console.error('no effect', id); continue; }
  // contact sheet
  const tiles = [];
  for (let f = 0; f < nFrames; f++) {
    const tr = t0 + (dur * f) / Math.max(1, nFrames - 1);
    const frames = [];
    for (let k = 0; k < count; k++) {
      const vals = evalEffect(fx.fn, st.n, ctxFor(k, tr * speed, tr));
      const { bytes } = pipeline(vals, st.n);
      frames.push({ st, bytes });
    }
    const cv = renderRow(frames, { wide, gapMm: 150 });
    const img = cv.toImage();
    text(img, `${tr.toFixed(2)}S`, 4, 4, 2, [150, 150, 160]);
    tiles.push(img);
  }
  const tw = tiles[0].w, th = tiles[0].h;
  const sheet = blank(tw * tiles.length + 4 * (tiles.length - 1), th + 30, 8);
  tiles.forEach((im, j) => blit(sheet, im, j * (tw + 4), 30));
  text(sheet, `${tag} ${fx.name} - ${st.name}${color ? ' - ' + colorArg : ''}`, 6, 6, 3, [230, 230, 235]);
  writePNG(`${outDir}/${tag}-${id}-sheet.png`, sheet);

  // spacetime + stats over stDur seconds for stick 0 (and 1)
  const cols = [];
  let needSum = 0, limMin = 1, lowBytes = 0, litBytes = 0, nF = 0, meanLum = [];
  for (let f = 0; f < stDur * fps; f++) {
    const tr = t0 + f / fps;
    const vals = evalEffect(fx.fn, st.n, ctxFor(0, tr * speed, tr));
    const { bytes, limit, needMa } = pipeline(vals, st.n);
    cols.push(bytes);
    needSum += needMa; limMin = Math.min(limMin, limit); nF++;
    let lum = 0;
    for (let k = 0; k < bytes.length; k++) { const b = bytes[k]; if (b > 0) { litBytes++; if (b < 8) lowBytes++; } lum += b; }
    meanLum.push(lum / bytes.length / 255);
  }
  // whole-stick flicker: count big swings of mean light per second
  let swings = 0, dir = 0, last = meanLum[0], ext = meanLum[0];
  for (const v of meanLum) {
    if (dir >= 0 && v < ext * 0.8 && ext - v > 0.02) { swings++; dir = -1; ext = v; }
    else if (dir <= 0 && v > ext * 1.25 && v - ext > 0.02) { swings++; dir = 1; ext = v; }
    else if ((dir >= 0 && v > ext) || (dir <= 0 && v < ext)) ext = v;
  }
  const stImg = spacetime(cols, st.n, { colW: 2, rowH: 1 });
  writePNG(`${outDir}/${tag}-${id}-spacetime.png`, stImg);
  console.log(`${tag} ${id}: needMa avg ${(needSum / nF).toFixed(0)}, min limit ${limMin.toFixed(2)}, lit bytes in low steps (1-7) ${(100 * lowBytes / Math.max(1, litBytes)).toFixed(1)}%, flicker swings/s ${(swings / stDur).toFixed(2)}`);
}
