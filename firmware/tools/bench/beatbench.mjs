// Plays the music effects on a group with beats sent from this computer, as a stick of the group
// would pass them on (UDP 4877, unicast to the sticks named, so no other stick hears them), and
// records what each stick reports. Node 22 or later, from any folder:
//   node firmware/tools/bench/beatbench.mjs <label> <seconds an effect> <stick address> [address ...]
// The effect is set through the first stick (its whole group follows). Writes <label>.json in the
// current folder.
import { writeFileSync } from 'node:fs';
import dgram from 'node:dgram';

const [label, secsArg, ...ips] = process.argv.slice(2);
const SECS = Number(secsArg);
const IDS = ['thump', 'meter', 'sparks', 'hop', 'beatrelay', 'beatripple'];
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const sys = async (ip) => (await fetch(`http://${ip}/api/system`, { signal: AbortSignal.timeout(4000) })).json();
const med = (a) => { const b = [...a].sort((x, y) => x - y); return b[Math.floor(b.length / 2)]; };

const ws = new WebSocket(`ws://${ips[0]}/ws?c=fxbench`);
await new Promise((res, rej) => { ws.onopen = res; ws.onerror = rej; });
ws.onmessage = () => {};
ws.send(JSON.stringify({ t: 'hello', c: 'fxbench' }));
let seq = 0;
const before = await sys(ips[0]);
const group = before.group.id;
const set = (s) => ws.send(JSON.stringify({ t: 'set', target: 'all', set: s, seq: ++seq, group }));

const udp = dgram.createSocket('udp4');
let beatN = 1000, sent = 0;
const LV = [1.0, 0.55, 0.8, 0.6];
const sendBeat = () => {
  const n = ++beatN;
  const lv = Math.min(1, Math.max(0.3, LV[n % 4] + (Math.random() - 0.5) * 0.15));
  const msg = Buffer.from(JSON.stringify({ t: 'cmd', g: group, mid: `fxbench:${n}`, m: { t: 'beat', n, lv } }));
  for (const ip of ips) udp.send(msg, 4877, ip);
  sent++;
};
const timer = setInterval(sendBeat, 500);        // 120 beats a minute

const out = { label, group, sticks: {}, effects: {} };
for (const ip of ips) { const d = await sys(ip); const me = d.sticks.find((s) => s.id === d.self) || {}; out.sticks[ip] = { fw: me.fw, build: d.build, leds: me.leds }; }
console.log(`${label}: ${JSON.stringify(out.sticks)}`);
console.log('effect       stick            fps(min/med)  draw ms(med/max)  limit(min)  light  peak light (its limit)');
for (const id of IDS) {
  set({ effect: id });
  await sleep(1500);
  await Promise.all(ips.map((ip) => sys(ip).catch(() => null)));   // resets the brightest-frame probes
  const s = Object.fromEntries(ips.map((ip) => [ip, []]));
  const end = Date.now() + (SECS - 1.5) * 1000;
  while (Date.now() < end) {
    await sleep(900);
    await Promise.all(ips.map(async (ip) => {
      try {
        const d = await sys(ip);
        if (d.scene.effect !== id) return;
        s[ip].push({ fps: d.fps, ms: d.draw_ms, limit: d.strip[4], light: d.strip[0] + d.strip[1] + d.strip[2],
          peak: d.stripPeak[0] + d.stripPeak[1] + d.stripPeak[2], peakLimit: d.stripPeak[4] });
      } catch (e) { /* a slow answer: skip it */ }
    }));
  }
  out.effects[id] = {};
  for (const ip of ips) {
    const a = s[ip];
    if (!a.length) { console.log(`${id.padEnd(12)} ${ip.padEnd(16)} no samples`); continue; }
    const pk = a.reduce((m, x) => (x.peak > m.peak ? x : m), a[0]);
    const r = { fpsMin: Math.min(...a.map((x) => x.fps)), fps: med(a.map((x) => x.fps)), ms: med(a.map((x) => x.ms)),
      msMax: Math.max(...a.map((x) => x.ms)), limitMin: Math.min(...a.map((x) => Math.min(x.limit, x.peakLimit))),
      light: a.reduce((m, x) => m + x.light, 0) / a.length, peak: pk.peak, peakLimit: pk.peakLimit, n: a.length };
    out.effects[id][ip] = r;
    console.log(`${id.padEnd(12)} ${ip.padEnd(16)} ${r.fpsMin.toFixed(1).padStart(5)}/${r.fps.toFixed(1).padEnd(6)} ${r.ms.toFixed(1).padStart(6)}/${r.msMax.toFixed(1).padEnd(8)} ${r.limitMin.toFixed(3).padEnd(10)}  ${r.light.toFixed(4)} ${r.peak.toFixed(4)} (${r.peakLimit.toFixed(3)})`);
  }
}
clearInterval(timer);
set({ effect: before.scene.effect });
await sleep(500);
ws.close();
udp.close();
writeFileSync(`${label}.json`, JSON.stringify(out, null, 1));
console.log(`${sent} beats sent; back to ${before.scene.effect}; saved ${label}.json`);
process.exit(0);
