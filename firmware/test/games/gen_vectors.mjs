// Plays rounds of Puff with the Sticks! Games program's own rules (games/shared/games/puff.js) and
// writes what happened, for puff_test.cpp to play again with the firmware's rules.
//   node gen_vectors.mjs <path to games/shared/games/puff.js>  > vectors.txt
// Lines: R seed mode practice warmup countdown play ticks | T tick player ageTicks | C tick ... | E
import { pathToFileURL } from 'node:url';
const puff = await import(pathToFileURL(process.argv[2]).href);
const MODES = ['solo', 'versus', 'coop'];
let s = 12345;
const r = () => { s = (Math.imul(s, 1664525) + 1013904223) >>> 0; return s / 4294967296; };
const out = [];
const f = (v) => (Number.isInteger(v) ? String(v) : v.toPrecision(17));
for (let round = 0; round < 12; round++) {
  const mode = round % 3, practice = round >= 9, seed = Math.floor(r() * 4294967296) >>> 0;
  const timing = { warmup: round % 2 ? 0 : 2, countdown: 3, play: 25 };
  const ticks = practice ? 1500 : (timing.warmup + timing.countdown + timing.play) * 100 + 50;
  const st = puff.create({ seed, mode: MODES[mode], practice, timing });
  out.push(`R ${seed} ${mode} ${practice ? 1 : 0} ${timing.warmup} ${timing.countdown} ${timing.play} ${ticks}`);
  const rate = 0.02 + 0.03 * r();
  for (let t = 0; t < ticks; t++) {
    for (let p = 0; p < st.players.length; p++) {
      if (r() < rate) { const age = Math.floor(r() * 20); puff.input(st, { player: p, age: age / 100 }); out.push(`T ${t} ${p} ${age}`); }
    }
    const ev = puff.step(st);
    const e0 = st.embers[0], e1 = st.embers[1] || e0;
    out.push(`C ${st.tick} ${['practice', 'warmup', 'countdown', 'play', 'done'].indexOf(st.phase)} ${f(st.w.c)} ${e0.alive ? 1 : 0} ${f(e0.y)} ${f(e0.v)} ${e0.score} ${e0.mult} ${e1.alive ? 1 : 0} ${f(e1.y)} ${e1.score} ${st.players[0].puffs.length} ${e0.rings.length + e1.rings.length} ${st.turn} ${ev.length}`);
  }
  const res = puff.result(st);
  out.push(`E ${res.winner == null ? -1 : res.winner} ${puff.meterScale(st.embers[0].score)}`);
}
console.log(out.join('\n'));
