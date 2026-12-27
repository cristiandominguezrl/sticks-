// Writes app/sim/intent.js, what each V2 effect is meant to do, from the comment that heads it in
// app/web/js/fx2.js; an effect still drawn by V1's code says so.
// usage: node app/sim/tools/intent.mjs
import { readFileSync, writeFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '../../..');
const lines = readFileSync(resolve(root, 'app/web/js/fx2.js'), 'utf8').split('\n');
const { EFFECTS } = await import(resolve(root, 'app/web/js/effects.js'));

const heads = {
  "Orrery": "Two colored orbits turn across the row. Watch the pearl on each orbit cross from back to front.",
  "Locksmith": "The reels brake one by one. When the keys line up, the lock springs open.",
  "Murmur": "A flock splits around an empty center, folds back into a single line and wheels away."
};
for (let i = 0; i < lines.length; i++) {
  const m = /^\/\/ -{20,} (.+)$/.exec(lines[i]);
  if (!m) continue;
  const words = [];
  for (let j = i + 1; j < lines.length && lines[j].startsWith('//'); j++) words.push(lines[j].slice(2).trim());
  heads[m[1].trim()] = words.join(' ').replace(/\s+/g, ' ').trim();
}

const intent = {};
for (const e of EFFECTS) {
  if (e.group === 'sync') continue;
  if (!e.v2) { intent[e.id] = `${e.name} stays as in V1: both sides show the same effect.`; continue; }
  if (!heads[e.name]) throw new Error(`no comment heads ${e.name} in fx2.js`);
  intent[e.id] = heads[e.name];
}

const body = Object.entries(intent).map(([id, text]) => ` ${JSON.stringify(id)}: ${JSON.stringify(text)}`).join(',\n');
writeFileSync(resolve(root, 'app/sim/intent.js'),
  `// What each V2 effect is meant to do, from the comment that heads it in app/web/js/fx2.js.\n` +
  `// Made again from that file by tools/intent.mjs when the effects change.\n` +
  `export const INTENT = {\n${body}\n};\n`);
console.log(`${Object.keys(intent).length} effects`);
