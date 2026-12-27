// Plays rounds of Stick the Landing with the Sticks! Games program's own rules and writes what
// happened, for landing_test.cpp to play again with the firmware's rules.
//   node gen_landing.mjs <path to games/shared/games/landing.js>  > vectors.txt
import { pathToFileURL } from 'node:url';
const game = await import(pathToFileURL(process.argv[2]).href);
const MODES = ['solo', 'versus', 'coop'], PH = ['practice', 'warmup', 'countdown', 'play', 'done'], ST = ['hang', 'fall', 'stopped', 'broken'], SG = ['wait', 'fall', 'show'];
let s = 777;
const r = () => { s = (Math.imul(s, 1664525) + 1013904223) >>> 0; return s / 4294967296; };
const out = [];
const f = (v) => (Number.isInteger(v) ? String(v) : v.toPrecision(17));
for (let round = 0; round < 24; round++) {
  const mode = round % 3, practice = round >= 20, seed = Math.floor(r() * 4294967296) >>> 0;
  const timing = { warmup: round % 2 ? 0 : 3, countdown: 3 };
  const st = game.create({ seed, mode: MODES[mode], practice, timing });
  const ticks = practice ? 2500 : Math.round((timing.warmup + timing.countdown + st.len.play) * 100) + 300;
  out.push(`R ${seed} ${mode} ${practice ? 1 : 0} ${timing.warmup} ${timing.countdown} ${ticks} ${f(st.len.play)}`);
  // each player taps once a drop, somewhere around the ring; sometimes too early, too late or never
  const plan = st.players.map(() => 0.55 + 0.6 * r());
  for (let t = 0; t < ticks; t++) {
    for (let p = 0; p < st.players.length; p++) {
      const pl = st.players[p];
      let tap = r() < 0.004;
      if (st.stage === 'fall' && pl.state === 'fall') {
        const d = game.R.drops[st.drop % 5], since = (st.tick - st.fallAt) / 100;
        if (since >= d.fall * plan[p]) { tap = true; plan[p] = 0.55 + 0.6 * r(); if (r() < 0.12) plan[p] = 9; }
      } else if (st.stage === 'wait' && plan[p] === 9) plan[p] = 0.55 + 0.6 * r();
      if (tap) { const age = Math.floor(r() * 20); game.input(st, { player: p, age: age / 100 }); out.push(`T ${p} ${age}`); }
    }
    const ev = game.step(st);
    const a = st.players[0], b = st.players[1] || a, v = game.view(st);
    out.push(`C ${st.tick} ${PH.indexOf(st.phase)} ${SG.indexOf(st.stage)} ${st.drop} ${f(game.ringAt(st, st.tick))} ${ST.indexOf(a.state)} ${f(a.y)} ${a.score} ${a.total} ${a.won} ${ST.indexOf(b.state)} ${f(b.y)} ${b.total} ${ev.length} ${f(v.left)}`);
  }
  const res = game.result(st);
  out.push(`E ${res.winner == null ? -1 : res.winner}`);
}
console.log(out.join('\n'));
