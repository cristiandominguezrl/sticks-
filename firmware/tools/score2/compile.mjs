#!/usr/bin/env node
// Writes a song's show for the sticks from its analysis: firmware/parade/composer-scores/<id>.json, which
// tools/parade_bake.py packs into the firmware.
//
//   node compile.mjs --features <folder> --track <features file stem> --id my-song --title "My Song"
//        [--score starter|<name>] [--after <previous song's .json>]
//        [--hue <degrees>] [--exact] [--lean] [--out <folder>]
//
// --score   which writer: the automatic starter (starter.mjs, default) or a hand-written score,
//           personal/<name>.mjs with - written as _ (the folder is yours; git ignores it).
// --after   the song played before this one: its palette is where this song's colours start from,
//           moving to its own over the opening (SHOW-DESIGN rule 13). On the sticks the player
//           knows which song came before and gives its palette itself, so the playlist is written
//           without this; the length of the move (handoverMs) is always written.
// --exact   the Composer's score with nothing changed for the bike (for the side-by-side check).
// --no-strobe   leaves out a score's strobe layer, if it has one.
// --lean    level curves at coarser steps (see lib.mjs), about a third fewer bytes.
// What is baked: beats and bars, level curves already run through the followers the score uses,
// the drum and note events it answers, and the score itself as scenes of layers. No audio.
import { readFileSync, writeFileSync, mkdirSync } from 'node:fs';
import { resolve, dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { Song, Builder, finish } from './lib.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const a = {};
for (let i = 2; i < process.argv.length; i++) if (process.argv[i].startsWith('--')) a[process.argv[i].slice(2)] = process.argv[i + 1] == null || process.argv[i + 1].startsWith('--') ? true : process.argv[++i];
if (!a.track || !a.id || !a.features || a.features === true) { console.error('give --features, --track and --id'); process.exit(2); }
const featuresDir = resolve(a.features);
const outDir = resolve(a.out || join(process.env.PARADE_SONGS || join(HERE, '../../parade'), 'composer-scores'));
const song = new Song(JSON.parse(readFileSync(join(featuresDir, `${a.track}.features.json`), 'utf8')));
const writer = (await import(!a.score || a.score === 'starter' ? './starter.mjs' : `./personal/${a.score.replace(/-/g, '_')}.mjs`)).default;
const opts = { hue: a.hue, bike: a.exact ? {} : { landing: 'palette', ...(a['no-strobe'] ? { strobe: false } : {}) } };
const B = new Builder(song, { lean: !!a.lean });
const score = writer(song, B, opts);
const doc = finish(B, score, { id: a.id, title: a.title || a.id, writer: a.score || 'starter', exact: !!a.exact });
if (score.handoverSolids === false) doc.handoverSolids = false;
if (score.sections) doc.sections = score.sections.map((s) => ({ name: s.name, from: Math.round(s.from), to: Math.round(s.to) }));
const first = doc.scenes[0];
doc.handoverMs = Math.min(first ? Math.max(first.to, 12000) : 12000, 30000);
if (a.after) {
  const prev = JSON.parse(readFileSync(resolve(a.after), 'utf8'));
  doc.handover = { from: prev.id, untilMs: doc.handoverMs, palette: prev.palette };
}
mkdirSync(outDir, { recursive: true });
const file = join(outDir, `${a.id}${a.exact ? '.exact' : ''}.json`);
writeFileSync(file, JSON.stringify(doc));
const layers = doc.scenes.reduce((s, x) => s + x.layers.length, 0) + doc.master.length;
console.log(`${a.id}: ${doc.scenes.length} scenes, ${layers} layers, ${doc.curves.length} curves, ${doc.tracks.length} tracks (${doc.tracks.reduce((s, t) => s + t.events.length, 0)} events) -> ${file}`);
if (a.verbose) {
  for (const s of doc.scenes) console.log(`  ${(s.from / 1000).toFixed(2).padStart(7)} - ${(s.to / 1000).toFixed(2).padStart(7)}  ${s.name}: ${s.layers.map((l) => l.name).join(', ')}`);
  console.log('  master:', doc.master.map((l) => l.name).join(', '), JSON.stringify(score.facts || {}));
}
