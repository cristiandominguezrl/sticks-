#!/usr/bin/env node
// Turns the inventory file (inventory.json: what only the builder knows about each stick) into SQL
// for the fleet database. It only writes the inventory's own columns, so it is safe to run again
// after sticks have checked in. The inventory holds people's names: it stays out of this repository.
//   node fleet/tools/inventory-sql.mjs path/to/inventory.json > /tmp/inventory.sql
//   npx wrangler d1 execute sticks-fleet --remote --file /tmp/inventory.sql      (from fleet/)
// It replaces what was typed on the page. With --names it only gives the sticks already there their
// number and name from the file, and adds the sticks and places that are missing.
import { readFileSync } from 'node:fs';
import { pathToFileURL } from 'node:url';

const q = (v) => (v === null || v === undefined || v === '' ? 'NULL' : typeof v === 'number' ? String(v) : `'${String(v).replace(/'/g, "''")}'`);

// The SQL for one inventory (the parsed file). Throws on a file it does not know how to read.
export function inventorySql(inv, { namesOnly = false } = {}) {
  if (!inv || inv.schema !== 1) throw new Error(`inventory schema ${inv && inv.schema}: this tool knows schema 1`);
  const out = [], skipped = [];
  (inv.places || []).forEach((p, i) => {
    out.push(`INSERT INTO places (id, name, note, keeper, wants, sort) VALUES (${q(p.id)}, ${q(p.name)}, ${q(p.note)}, ${q(p.keeper)}, ${q(p.wants)}, ${i})
  ON CONFLICT(id) DO ${namesOnly ? 'NOTHING' : 'UPDATE SET name = excluded.name, note = excluded.note, keeper = excluded.keeper, wants = excluded.wants, sort = excluded.sort'};`);
  });
  let sticks = 0;
  for (const [id, s] of Object.entries(inv.sticks || {})) {
    if (!/^[0-9a-f]{12}$/.test(id)) { skipped.push(id); continue; }
    const cols = { number: s.number, name: s.name, kind: s.kind, length_m: s.length_m, lit_m: s.lit_m, place: s.place, for_place: s.for, keeper: s.keeper, status: s.status,
      built: s.built, note: s.note, parts: JSON.stringify(s.parts || []), history: JSON.stringify(s.history || []) };
    const names = Object.keys(cols), renew = namesOnly ? ['number', 'name'] : names;
    out.push(`INSERT INTO sticks (id, confirmed, ${names.join(', ')}) VALUES (${q(id)}, 1, ${names.map((n) => q(cols[n])).join(', ')})
  ON CONFLICT(id) DO UPDATE SET confirmed = 1, ${renew.map((n) => `${n} = excluded.${n}`).join(', ')};`);
    sticks++;
  }
  return { sql: out.join('\n'), places: (inv.places || []).length, sticks, skipped };
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  const args = process.argv.slice(2), namesOnly = args.includes('--names'), [file, extra] = args.filter((a) => a !== '--names');
  if (!file || extra || file.startsWith('-')) { console.error('usage: inventory-sql.mjs [--names] path/to/inventory.json'); process.exit(2); }
  try {
    const made = inventorySql(JSON.parse(readFileSync(file, 'utf8')), { namesOnly });
    for (const id of made.skipped) console.error(`skipped ${id}: not a chip id`);
    console.log(made.sql);
    console.error(`${made.places} places, ${made.sticks} sticks`);
  } catch (e) {
    console.error(e.message);
    process.exit(1);
  }
}
