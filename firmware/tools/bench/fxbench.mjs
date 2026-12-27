// Cycles a stick's group through its effects and records what the stick reports for each:
// strip updates a second, time to work out a frame, the power limit it applied (1 = none) and
// the light it showed (GET /api/system). Node 22 or later, from any folder:
//   node firmware/tools/bench/fxbench.mjs <stick address> <label> <seconds an effect> [effect ids...]
// Writes <label>.json in the current folder. The group is put back on the effect it had.
import { writeFileSync } from 'node:fs';

const [ip, label, secsArg = '8', ...only] = process.argv.slice(2);
const SECS = Number(secsArg);
const ALL = ['rainbow', 'comet', 'sparkle', 'breathe', 'wipe', 'pulse', 'chase', 'wave', 'scanner', 'plasma',
  'confetti', 'relay', 'snake', 'pingpong', 'ripple', 'rain', 'aurora', 'stack', 'stripes', 'livingday',
  'celebrate', 'fire', 'harvest', 'candle', 'halloween', 'christmas', 'snow', 'valentine', 'newyear',
  'insync', 'thump', 'meter', 'sparks', 'hop', 'beatrelay', 'beatripple'];
const IDS = only.length ? only : ALL;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const sys = async () => (await fetch(`http://${ip}/api/system`, { signal: AbortSignal.timeout(4000) })).json();

const ws = new WebSocket(`ws://${ip}/ws?c=fxbench`);
await new Promise((res, rej) => { ws.onopen = res; ws.onerror = rej; });
ws.onmessage = () => {};
ws.send(JSON.stringify({ t: 'hello', c: 'fxbench' }));
let seq = 0;
const before = await sys();
const group = before.group.id;
const set = (s) => ws.send(JSON.stringify({ t: 'set', target: 'all', set: s, seq: ++seq, group }));
const med = (a) => { const b = [...a].sort((x, y) => x - y); return b[Math.floor(b.length / 2)]; };
const out = { ip, label, fw: (before.sticks.find((s) => s.id === before.self) || {}).fw, build: before.build, leds: (before.sticks.find((s) => s.id === before.self) || {}).leds, scene: before.scene, effects: {} };
console.log(`${label}: ${ip}, firmware ${out.fw} (${out.build}), ${out.leds} LEDs, heap ${before.heap ?? '?'}`);
console.log('effect       fps(min/med)  draw ms(med/max)  limit(min/med)  light  top   heap');
for (const id of IDS) {
  set({ effect: id });
  await sleep(1500);
  await sys();                                   // resets the brightest-frame probe
  const s = [];
  const end = Date.now() + (SECS - 1.5) * 1000;
  while (Date.now() < end) {
    await sleep(900);
    try {
      const d = await sys();
      if (d.scene.effect !== id) continue;
      s.push({ fps: d.fps, ms: d.draw_ms, limit: d.strip[4], light: d.strip[0] + d.strip[1] + d.strip[2], top: d.strip[3], peak: d.stripPeak, heap: d.heap });
    } catch (e) { /* a slow answer: skip it */ }
  }
  if (!s.length) { console.log(`${id.padEnd(12)} no samples`); continue; }
  const r = {
    fpsMin: Math.min(...s.map((x) => x.fps)), fps: med(s.map((x) => x.fps)),
    ms: med(s.map((x) => x.ms)), msMax: Math.max(...s.map((x) => x.ms)),
    limitMin: Math.min(...s.map((x) => x.limit)), limit: med(s.map((x) => x.limit)),
    light: s.reduce((a, x) => a + x.light, 0) / s.length, top: Math.max(...s.map((x) => x.top)),
    heapMin: s[0].heap === undefined ? null : Math.min(...s.map((x) => x.heap)), n: s.length,
  };
  out.effects[id] = r;
  console.log(`${id.padEnd(12)} ${r.fpsMin.toFixed(1).padStart(5)}/${r.fps.toFixed(1).padEnd(6)} ${r.ms.toFixed(1).padStart(6)}/${r.msMax.toFixed(1).padEnd(8)} ${r.limitMin.toFixed(3)}/${r.limit.toFixed(3)}    ${r.light.toFixed(4)} ${r.top.toFixed(3)} ${r.heapMin ?? ''}`);
}
set({ effect: before.scene.effect });
await sleep(500);
ws.close();
writeFileSync(`${label}.json`, JSON.stringify(out, null, 1));
console.log(`back to ${before.scene.effect}; saved ${label}.json`);
process.exit(0);
