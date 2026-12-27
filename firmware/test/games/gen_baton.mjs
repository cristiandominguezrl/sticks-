// Plays rounds of Baton with the Sticks! Games program's own rules and writes what happened, for
// more_test.cpp to play again with the firmware's rules.
//   node gen_baton.mjs <path to games/shared/games/baton.js>  > vectors.txt
import { pathToFileURL } from 'node:url';
const game = await import(pathToFileURL(process.argv[2]).href);
const MODES = ['solo', 'versus', 'coop'], PH = ['practice', 'warmup', 'countdown', 'play', 'done'];
let s = 9191;
const r = () => { s = (Math.imul(s, 1664525) + 1013904223) >>> 0; return s / 4294967296; };
const out = [];
const f = (v) => (Number.isInteger(v) ? String(v) : v.toPrecision(17));
for (let round = 0; round < 12; round++) {
  const mode = round % 3, practice = round >= 9, seed = Math.floor(r() * 4294967296) >>> 0;
  const timing = { warmup: round % 2 ? 0 : 3, countdown: 3 };
  if (round % 4 === 3) timing.play = 20;
  const st = game.create({ seed, mode: MODES[mode], practice, timing });
  const ticks = practice ? 2500 : Math.round((timing.warmup + timing.countdown + st.len.play) * 100) + 200;
  out.push(`R ${seed} ${mode} ${practice ? 1 : 0} ${timing.warmup} ${timing.countdown} ${timing.play ?? -1} ${f(st.len.play)}`);
  const wobble = st.players.map(() => 0.01 + 0.08 * r());
  for (let t = 0; t < ticks; t++) {
    for (let p = 0; p < st.players.length; p++) {
      if (t % 3 !== p % 3) continue;
      // the thumb follows the mark, a little off, and now and then goes somewhere else
      let y = game.markOf(st, p) + (r() - 0.5) * wobble[p];
      if (r() < 0.02) y = r() * 1.4 - 0.2;
      game.input(st, { player: p, y });
      out.push(`T ${p} ${f(y)}`);
    }
    const ev = game.step(st);
    const a = st.players[0], b = st.players[1] || a, v = game.view(st);
    out.push(`C ${st.tick} ${PH.indexOf(st.phase)} ${ev.length} ${f(a.y)} ${a.on ? 1 : 0} ${a.onTicks} ${f(b.y)} ${b.on ? 1 : 0} ${b.onTicks} ${st.team} ${f(game.markOf(st, 0))} ${f(game.markOf(st, st.players.length - 1))} ${v.scores[0]} ${v.scores[v.scores.length - 1]} ${f(v.left)}`);
  }
  const res = game.result(st);
  out.push(`E ${res.winner == null ? -1 : res.winner} ${res.scores[0]} ${res.scores[res.scores.length - 1]}`);
}
console.log(out.join('\n'));
