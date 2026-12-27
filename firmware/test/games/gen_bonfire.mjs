// Plays rounds of Bonfire with the Sticks! Games program's own rules and writes what happened, for
// more_test.cpp to play again with the firmware's rules.
//   node gen_bonfire.mjs <path to games/shared/games/bonfire.js>  > vectors.txt
import { pathToFileURL } from 'node:url';
const game = await import(pathToFileURL(process.argv[2]).href);
const MODES = ['room', 'sides'], PH = ['practice', 'warmup', 'countdown', 'play', 'done'];
let s = 3131;
const r = () => { s = (Math.imul(s, 1664525) + 1013904223) >>> 0; return s / 4294967296; };
const out = [];
const f = (v) => (Number.isInteger(v) ? String(v) : v.toPrecision(17));
for (let round = 0; round < 14; round++) {
  const mode = round % 2, practice = round >= 12, seed = Math.floor(r() * 4294967296) >>> 0, players = [1, 2, 3, 4, 5, 6, 8, 8][round % 8];
  const timing = { warmup: round % 2 ? 0 : 3, countdown: 3 };
  if (round % 5 === 4) timing.play = 20;
  const st = game.create({ seed, mode: MODES[mode], practice, timing, players });
  const ticks = practice ? 2500 : Math.round((timing.warmup + timing.countdown + st.len.play) * 100) + 200;
  out.push(`R ${seed} ${mode} ${practice ? 1 : 0} ${timing.warmup} ${timing.countdown} ${players} ${timing.play ?? -1} ${st.players.length}`);
  const n = st.players.length;
  const lead = Array.from({ length: n }, () => 0), did = Array.from({ length: n }, () => -9), lazy = Array.from({ length: n }, () => 0.05 + 0.5 * r());
  for (let t = 0; t < ticks; t++) {
    const next = (1 - st.beat.phase) / ((game.bpmOf(st) / 60) * 0.01);
    for (let p = 0; p < n; p++) {
      let tap = r() < 0.004;
      if (did[p] !== st.beat.n && next <= lead[p]) { did[p] = st.beat.n; lead[p] = Math.floor(r() * 16); tap = r() > lazy[p]; }
      if (tap) { const age = Math.floor(r() * 20); game.input(st, { player: p, age: age / 100 }); out.push(`T ${p} ${age}`); }
    }
    const ev = game.step(st);
    const a = st.fires[0], b = st.fires[1] || a, v = game.view(st);
    const hits = st.players.reduce((x, p) => x + p.hits, 0), offs = st.players.reduce((x, p) => x + p.offs, 0);
    out.push(`C ${st.tick} ${PH.indexOf(st.phase)} ${ev.length} ${st.beat.n} ${f(st.beat.phase)} ${f(a.h)} ${f(a.acc)} ${a.sparks.length} ${a.rain ? 1 : 0} ${f(b.h)} ${f(b.acc)} ${hits} ${offs} ${st.offs.length} ${v.scores[0]} ${v.scores[n - 1]} ${f(v.left)}`);
  }
  const res = game.result(st);
  out.push(`E ${res.winGroup == null ? -1 : res.winGroup} ${res.scores[0]} ${res.scores[n - 1]}`);
}
console.log(out.join('\n'));
