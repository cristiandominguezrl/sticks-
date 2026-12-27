// Plays rounds of Up and Over with the Sticks! Games program's own rules and writes what happened,
// for more_test.cpp to play again with the firmware's rules.
//   node gen_upandover.mjs <path to games/shared/games/upandover.js>  > vectors.txt
import { pathToFileURL } from 'node:url';
const game = await import(pathToFileURL(process.argv[2]).href);
const MODES = ['solo', 'versus', 'coop'], PH = ['practice', 'warmup', 'countdown', 'play', 'done'];
let s = 4242;
const r = () => { s = (Math.imul(s, 1664525) + 1013904223) >>> 0; return s / 4294967296; };
const out = [];
const f = (v) => (Number.isInteger(v) ? String(v) : v.toPrecision(17));
for (let round = 0; round < 18; round++) {
  const mode = round % 3, practice = round >= 15, seed = Math.floor(r() * 4294967296) >>> 0, sticks = [1, 2, 3, 4, 5, 8][round % 6];
  const timing = { warmup: round % 2 ? 0 : 3, countdown: 3 };
  if (round % 5 === 4) timing.play = 20;
  const st = game.create({ seed, mode: MODES[mode], practice, timing, sticks });
  const ticks = practice ? 3000 : Math.round((timing.warmup + timing.countdown + st.len.play) * 100) + 200;
  out.push(`R ${seed} ${mode} ${practice ? 1 : 0} ${timing.warmup} ${timing.countdown} ${sticks} ${timing.play ?? -1} ${st.total} ${f(st.len.play)}`);
  // a player's skill: how many ticks before the end they tap, how often they sleep through one
  const lead = st.players.map(() => Math.floor(r() * 14) - 3), sleepy = st.players.map(() => 0.05 + 0.2 * r());
  const skip = st.players.map(() => false), seen = st.players.map(() => -1);
  for (let t = 0; t < ticks && st.phase !== 'done'; t++) {
    for (let p = 0; p < st.players.length; p++) {
      const q = game.pulseOf(st, p), u = st.pulses[q];
      let tap = r() < 0.003;
      if (u && u.finished < 0) {
        if (seen[p] !== u.leg) { seen[p] = u.leg; skip[p] = r() < sleepy[p]; lead[p] = Math.floor(r() * 22) - 6; }
        const e = game.etaOf(st, q);
        if (!skip[p] && lead[p] >= 0 && e <= lead[p] && !u.early && game.ownerOf(st, q, u.leg) === p) tap = true;
        if (!skip[p] && lead[p] < 0 && u.pending >= 0 && st.tick - u.pending >= -lead[p] * 3) tap = true;
      }
      if (tap) { const age = Math.floor(r() * 20); game.input(st, { player: p, age: age / 100 }); out.push(`T ${p} ${age}`); }
    }
    const ev = game.step(st);
    const a = st.pulses[0], b = st.pulses[1] || a, v = game.view(st);
    const P = (u) => `${u.leg} ${f(u.pos)} ${f(u.gp)} ${u.gap ? 1 : 0} ${f(u.legT)} ${u.done} ${u.good} ${u.misses} ${f(u.finished)} ${f(u.pending)}`;
    out.push(`C ${st.tick} ${PH.indexOf(st.phase)} ${st.lives} ${ev.length} ${P(a)} ${P(b)} ${v.scores[0]} ${v.scores[v.scores.length - 1]} ${v.turn} ${f(v.left)}`);
  }
  const res = game.result(st);
  out.push(`E ${res.winner == null ? -1 : res.winner} ${res.scores[0]} ${res.scores[res.scores.length - 1]}`);
}
console.log(out.join('\n'));
