#!/usr/bin/env node
// Rewords the changelog on sticks.party/firmware/ without touching any build.
//
//   node changelog_publish.mjs <changelog.json> <before dir> <after dir>
//
// <before dir> holds the live releases.json, stable.json and beta.json. The files to upload are
// written to <after dir>; a file that would not change is not written. See
// .github/workflows/changelog.yml for the rules.
import fs from 'node:fs';
import path from 'node:path';

const BUILD = ['bin', 'size', 'sha256', 'sig'];   // what makes a row a build a stick can install

const cmp = (a, b) => {
  const x = String(a).split('.').map(Number), y = String(b).split('.').map(Number);
  for (let i = 0; i < Math.max(x.length, y.length); i++) {
    if ((x[i] || 0) !== (y[i] || 0)) return (x[i] || 0) - (y[i] || 0);
  }
  return 0;
};

export function build(changelog, live) {
  const rows = changelog.releases;
  if (!Array.isArray(rows) || !rows.length) throw new Error('changelog.json has no releases');
  const seen = new Set();
  rows.forEach((r, i) => {
    if (!/^\d+(\.\d+)+$/.test(r.version || '')) throw new Error(`row ${i + 1}: no version`);
    if (seen.has(r.version)) throw new Error(`${r.version} is listed twice`);
    seen.add(r.version);
    if (!/^\d{4}-\d\d-\d\d$/.test(r.date || '')) throw new Error(`${r.version}: date must be YYYY-MM-DD`);
    if (!Array.isArray(r.notes) || !r.notes.length || r.notes.some((n) => typeof n !== 'string' || !n.trim())) {
      throw new Error(`${r.version}: notes must be a list of lines`);
    }
    if (i && cmp(rows[i - 1].version, r.version) <= 0) throw new Error(`${r.version}: rows must go newest first`);
    for (const k of BUILD) if (k in r) throw new Error(`${r.version}: leave "${k}" out, it comes from the published build`);
  });

  const liveRows = (live.releases && live.releases.releases) || [];
  const byVersion = new Map(liveRows.map((r) => [r.version, r]));
  const out = {};

  // releases the file has not caught up with stay on top, as they are
  const ahead = liveRows.filter((r) => cmp(r.version, rows[0].version) > 0);
  const merged = rows.map((r) => {
    const was = byVersion.get(r.version);
    const row = { ...r };
    if (was) for (const k of BUILD) if (k in was) row[k] = was[k];
    if (was && was.channel && !row.channel) row.channel = was.channel;
    return row;
  });
  const releases = { releases: [...ahead, ...merged] };
  if (JSON.stringify(releases) !== JSON.stringify(live.releases)) out['releases.json'] = releases;

  for (const name of ['stable', 'beta']) {
    const was = live[name];
    if (!was || !was.version) continue;
    const row = rows.find((r) => r.version === was.version);
    if (!row || JSON.stringify(row.notes) === JSON.stringify(was.notes)) continue;
    out[`${name}.json`] = { ...was, notes: row.notes };
  }
  return out;
}

if (process.argv[1] && path.resolve(process.argv[1]) === path.resolve(new URL(import.meta.url).pathname)) {
  const [file, before, after] = process.argv.slice(2);
  if (!file || !before || !after) {
    console.error('usage: changelog_publish.mjs <changelog.json> <before dir> <after dir>');
    process.exit(2);
  }
  const read = (p) => JSON.parse(fs.readFileSync(p, 'utf8'));
  const live = {};
  for (const n of ['releases', 'stable', 'beta']) live[n] = read(path.join(before, `${n}.json`));
  const out = build(read(file), live);
  fs.mkdirSync(after, { recursive: true });
  for (const [name, body] of Object.entries(out)) {
    fs.writeFileSync(path.join(after, name), JSON.stringify(body, null, 2) + '\n');
    console.log(`changed: ${name}`);
  }
  if (!Object.keys(out).length) console.log('nothing to change');
}
