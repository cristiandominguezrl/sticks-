#!/usr/bin/env node
// The fleet page on this computer, with made-up sticks: node fleet/tools/dev.mjs [--port 8790] [--empty]
// Runs the real worker on an in-memory database, plays two weeks of signed check-ins into it, and
// lets every request in as if Cloudflare Access had (there is nothing private here).
//   --empty              the inventory only, as on the first day: no stick has checked in yet
//   --evening            the made-up sticks keep hours that make it mid-evening for them right now
//   --inventory <file>   your own inventory file in place of the made-up sticks, before any check-in
//                        (only on this computer; nothing is sent anywhere)
// It answers sticks.party/fleet/... too, for the site's pages on this computer. Sign-ins: the token
// `dev.robin.x` is a made-up person called Robin (any name will do); a real one is checked with the
// accounts service, as it is live. The link page's tickets can come from app/mock/server.mjs.
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { dirname, extname, join, normalize } from 'node:path';
import { fileURLToPath } from 'node:url';
import worker from '../worker.js';
import { database } from '../test/d1.mjs';
import { inventorySql } from './inventory-sql.mjs';

const here = dirname(fileURLToPath(import.meta.url));
const args = process.argv.slice(2);
const port = args.includes('--port') ? Number(args[args.indexOf('--port') + 1]) : 8790;
const b64 = (bytes) => Buffer.from(bytes).toString('base64');

// ---------- Access's pass, signed with a key made here ----------
const rsa = { name: 'RSASSA-PKCS1-v1_5', modulusLength: 2048, publicExponent: new Uint8Array([1, 0, 1]), hash: 'SHA-256' };
const pair = await crypto.subtle.generateKey(rsa, true, ['sign', 'verify']);
const jwk = { ...(await crypto.subtle.exportKey('jwk', pair.publicKey)), kid: 'dev' };
const realFetch = globalThis.fetch;
const live = await readFile(join(here, '..', 'wrangler.toml'), 'utf8');
const setting = (name) => new RegExp(`^${name} = "([^"]*)"`, 'm').exec(live)[1];
const accounts = setting('ACCOUNTS_URL');
// a made-up person: the same name is always the same person
function madeUp(name) {
  const id = `00000000-0000-4000-8000-${Buffer.from(name).toString('hex').slice(0, 12).padStart(12, '0')}`;
  return { id, email: `${name}@example.com`, user_metadata: { full_name: name[0].toUpperCase() + name.slice(1) } };
}
function madeUpAccounts(url, { headers = {} } = {}) {
  const name = /^Bearer dev\.([a-z]+)\./.exec(headers.authorization || '')?.[1];
  if (!name || !url.startsWith(accounts)) return null;
  return new Response(JSON.stringify(url.endsWith('/auth/v1/user') ? madeUp(name) : []));
}
// Made-up answers for the launch page (go.js): what the analytics and accounts services would say.
function madeUpLaunch(url) {
  const hour = (n) => new Date(Math.floor(Date.now() / 3600e3 - n * 24) * 3600e3).toISOString();
  const by = (rows, key) => rows.map(([name, n]) => (key === 'count' ? { count: n, dimensions: { name } } : { sum: { visits: n }, dimensions: { name } }));
  if (url === 'https://api.cloudflare.com/client/v4/graphql') {
    return new Response(JSON.stringify({ errors: null, data: { viewer: { accounts: [{
      hours: [21, 10, 5, 14, 9, 17, 12].map((n, i) => ({ count: Math.round(n * 1.6), sum: { visits: n }, dimensions: { hour: hour(i) } })),
      sources: by([['', 48], ['l.threads.com', 24], ['l.instagram.com', 9], ['www.google.com', 5], ['github.com', 2]]), pages: by([['/', 90], ['/build/', 21], ['/prints/', 14], ['/setup/', 9], ['/games/', 6]], 'count'),
      countries: by([['US', 61], ['ES', 14], ['MX', 6], ['DE', 4], ['EE', 3]]) }] } } }));
  }
  if (url.startsWith('https://api.appstoreconnect.apple.com/v1/salesReports?')) {
    const day = new URL(url).searchParams.get('filter[reportDate]'), old = Math.round((Date.now() - Date.parse(day)) / 86400e3);
    if (old < 2) return new Response('{}', { status: 404 });
    return new Response(new Blob([`Product Type Identifier\tUnits\tApple Identifier\n1\t${(old * 7) % 5}\t6851363504`]).stream().pipeThrough(new CompressionStream('gzip')));
  }
  if (url === `${accounts}/rest/v1/rpc/launch_accounts`) return new Response(JSON.stringify([{ day: hour(5).slice(0, 10), n: 1 }, { day: hour(1).slice(0, 10), n: 2 }]));
  return null;
}
const appleKey = Buffer.from(await crypto.subtle.exportKey('pkcs8', (await crypto.subtle.generateKey({ name: 'ECDSA', namedCurve: 'P-256' }, true, ['sign', 'verify'])).privateKey)).toString('base64');
// Notes for the phone stay on this computer: the worker is given a topic, and what it posts there is
// only counted.
globalThis.fetch = async (url, ...rest) => madeUpLaunch(String(url)) || madeUpAccounts(String(url), ...rest) ||
  (String(url) === 'https://dev.cloudflareaccess.com/cdn-cgi/access/certs' ? new Response(JSON.stringify({ keys: [jwk] }))
    : String(url).startsWith('https://ntfy.sh/') ? new Response('') : realFetch(url, ...rest));
// what the worker finishes after its answer is waited for, so the made-up weeks play in order
const run = async (request) => { const after = [], r = await worker.fetch(request, env, { waitUntil: (work) => after.push(work) }); await Promise.all(after); return r; };
const b64url = (v) => Buffer.from(JSON.stringify(v)).toString('base64url');
async function pass() {
  const start = `${b64url({ alg: 'RS256', kid: 'dev' })}.${b64url({ iss: 'https://dev.cloudflareaccess.com', aud: ['dev'], exp: Math.floor(Date.now() / 1000) + 3600, email: 'you@example.com' })}`;
  return `${start}.${Buffer.from(await crypto.subtle.sign('RSASSA-PKCS1-v1_5', pair.privateKey, new TextEncoder().encode(start))).toString('base64url')}`;
}

const types = { '.html': 'text/html; charset=utf-8', '.css': 'text/css', '.js': 'text/javascript', '.svg': 'image/svg+xml', '.png': 'image/png', '.webmanifest': 'application/manifest+json', '.ico': 'image/x-icon' };
const env = {
  DB: database(), PAGE_HOST: 'localhost', ACCESS_TEAM: 'dev', ACCESS_AUD: 'dev', NTFY_TOPIC: 'kept-on-this-computer',
  CF_ACCOUNT: '0'.repeat(32), CF_ANALYTICS_TOKEN: 'made-up', ACCOUNTS_COUNT_KEY: 'made-up', APPLE_PROVIDER: setting('APPLE_PROVIDER'),
  ...(process.argv.includes('--no-apple') ? {} : { APPLE_KEY: appleKey, APPLE_KEY_ID: 'dev', APPLE_ISSUER: 'dev', APPLE_VENDOR: 'dev' }),
  ACCOUNTS_URL: accounts, ACCOUNTS_KEY: setting('ACCOUNTS_KEY'),
  LINK_ORIGINS: ['localhost', '127.0.0.1'].flatMap((h) => [8080, 8788, port].map((p) => `http://${h}:${p}`)).join(','),   // the site's pages, on this computer
  ASSETS: {
    fetch: async (request) => {
      const path = normalize(new URL(request.url).pathname).replace(/^(\.\.[/\\])+/, '');
      const file = join(here, '..', 'public', path === '/' ? 'index.html' : path);
      try { return new Response(await readFile(file), { headers: { 'content-type': types[extname(file)] || 'application/octet-stream' } }); }
      catch { return new Response('Not found', { status: 404 }); }
    },
  },
};

// ---------- the sticks: your own inventory, or made-up ones ----------
const own = args.includes('--inventory') ? args[args.indexOf('--inventory') + 1] : null;
if (own) {
  env.DB.exec(inventorySql(JSON.parse(await readFile(own, 'utf8'))).sql);
} else {
  env.DB.exec(`INSERT INTO places (id, name, note, keeper, wants, sort) VALUES
    ('show', 'Show', NULL, NULL, NULL, 0), ('porch', 'Porch', NULL, NULL, NULL, 1), ('hall', 'Hallway', NULL, NULL, NULL, 2),
    ('float', 'Parade float', NULL, 'Robin', 2, 3), ('friend', 'Sam', NULL, 'Sam', NULL, 4), ('bench', 'Bench', 'Test boards', NULL, NULL, 5)`);
  const inventory = [
    ['f1ee70000001', '01', 'Stick 01', 'pvc', 1.5, null, 'show', null, 'You', 'in use', '2026-10-03', null],
    ['f1ee70000002', '02', 'Stick 02', 'pvc', 1.5, null, 'show', null, 'You', 'in use', '2026-10-05', null],
    ['f1ee70000003', '03', 'Stick 03', 'pvc', 1.5, null, 'show', 'float', 'You', 'earmarked', '2026-10-09', 'Goes to the float once its twin is built'],
    ['f1ee70000004', '04', 'Stick 04', 'pvc', 1.5, null, 'show', null, 'You', 'building', null, null],
    ['f1ee70000005', '05', 'Stick 05', 'wood', 1.2, null, 'porch', null, 'You', 'in use', '2026-08-14', null],
    ['f1ee70000006', '06', 'Stick 06', 'wood', 1.2, null, 'porch', null, 'You', 'in use', '2026-08-14', null],
    ['f1ee70000007', '07', 'Stick 07', 'wood', 1.2, null, 'porch', null, 'You', 'in use', '2026-08-20', null],
    ['f1ee70000008', 'East', 'East', 'wood', 1.8, 1.6, 'hall', null, 'You', 'in use', '2026-09-01', null],
    ['f1ee70000009', 'West', 'West', 'wood', 1.8, 1.6, 'hall', null, 'You', 'in use', null, null],
    ['f1ee7000000a', '08', "Sam's stick", 'wood', null, null, 'friend', null, 'Sam', 'given', '2026-08-22', 'Lives across town'],
    ['f1ee7000000b', null, 'Bench board', 'board', null, null, 'bench', null, 'You', 'test', null, 'A bare board for trying things, not a stick'],
  ];
  for (const s of inventory) {
    env.DB.sql(`INSERT INTO sticks (id, confirmed, number, name, kind, length_m, lit_m, place, for_place, keeper, status, built, note, parts, history)
                VALUES (?, 1, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, '[]', ?) RETURNING id`, ...s, JSON.stringify(s[10] ? [`${s[10]} built`] : []));
  }
}

if (!own && !args.includes('--empty')) {
  // Two weeks of evenings, played through the worker's own check-in, each stick with its own key.
  const realClock = Date.now, realNow = Date.now();
  let clock = realNow - 14 * 86400e3;
  Date.now = () => clock;
  const where = { city: 'Oakland', region: 'California', country: 'US', timezone: 'America/Los_Angeles', latitude: '37.80437', longitude: '-122.27080' };
  const sticks = [];
  // [id, hours it is on each day (from, to), share of that time lit, slot, leds]
  const plan = [
    ['f1ee70000001', 17, 23, 0.8, 1, 597], ['f1ee70000002', 17, 23, 0.8, 2, 597], ['f1ee70000003', 9, 23, 0.5, 3, 597],
    ['f1ee70000005', 16, 24, 0.95, 5, 300], ['f1ee70000006', 16, 24, 0.95, 6, 300], ['f1ee70000007', 16, 22, 0.95, 7, 300],
    ['f1ee70000008', 0, 24, 0.6, 1, 420], ['f1ee70000009', 0, 24, 0.6, 2, 420], ['c0ffee123456', 19, 22, 1, 0, 389],
  ];
  for (const [id, from, to, lit, slot, leds] of plan) {
    const keys = await crypto.subtle.generateKey({ name: 'ECDSA', namedCurve: 'P-256' }, true, ['sign', 'verify']);
    sticks.push({ id, from, to, lit, slot, leds, priv: keys.privateKey, key: b64(new Uint8Array(await crypto.subtle.exportKey('raw', keys.publicKey)).slice(1)),
      seq: 0, up: 0, wasOn: false, log: { on: 0, lit: 0, fx: 0, song: 0, game: 0, desk: 0, starts: { power: 0, restart: 0, crash: 0, brownout: 0, other: 0 }, last: 'power',
        ...(slot === 7 ? {} : { full: [0, 0, 0], zones: new Array(8).fill(0), levels: new Array(5).fill(0) }) } });    // Stick 07 is on firmware that does not count its wear
  }
  const end = realNow - 10 * 60e3;
  const shift = args.includes('--evening') ? (21.25 * 3600e3 - ((realNow - 8 * 3600e3) % 86400e3) + 86400e3) % 86400e3 : 0;
  const STEP = 1800;                                                             // a check-in every half hour
  for (let step = 0; clock < end; step++, clock += STEP * 1000) {
    const local = new Date(clock - 8 * 3600e3 + shift), h = local.getUTCHours(), first = local.getUTCMinutes() < 30, day = Math.floor(step * STEP / 86400);
    for (const s of sticks) {
      if (s.id === 'c0ffee123456' && day < 13) continue;                       // a stick nobody has listed, new yesterday
      const on = h >= s.from && h < s.to && !(s.id === 'f1ee70000007' && day >= 11);   // Stick 07 went quiet three days ago
      if (!on) { s.wasOn = false; continue; }
      if (!s.wasOn) {
        s.up = 0;
        const crash = s.id === 'f1ee70000003' && day === 9, sag = s.id === 'f1ee70000008' && day % 5 === 2;
        s.log.last = crash ? 'crash' : sag ? 'brownout' : day % 6 === 3 ? 'restart' : 'power';
        s.log.starts[s.log.last]++;
      }
      s.wasOn = true;
      const litS = Math.round(STEP * s.lit), song = s.from === 17 && h === 20 && first ? 900 : 0, game = s.from === 17 && h === 21 && first ? 600 : 0;
      s.up += STEP; s.log.on += STEP; s.log.lit += litS; s.log.song += song; s.log.game += game; s.log.fx += litS - song - game;
      if (s.log.full) {
        const drive = 0.012 + 0.004 * s.slot;                                    // of full white, on average
        [1.3, 0.5, 1.2].forEach((c, i) => { s.log.full[i] += Math.round(litS * drive * c); });
        [1.25, 1.1, 1, 0.95, 0.9, 0.9, 0.95, 0.95].forEach((z, i) => { s.log.zones[i] += Math.round(litS * drive * z); });
        [0.35, 0.4, 0.17, 0.06, 0.02].forEach((v, i) => { s.log.levels[i] += Math.round(litS * v); });
      }
      const body = JSON.stringify({ v: 1, id: s.id, seq: ++s.seq, fw: day < 6 ? '0.9.42' : '0.9.43', slot: s.slot, group: s.from === 16 ? 'porch' : s.from === 0 ? 'hall' : 'main', leds: s.leds,
        channel: 'stable', release: true, up: s.up, rssi: -48 - (s.slot * 7) % 30, heap: 80000 - s.slot * 500, heapMin: 46000 - s.slot * 300, log: s.log });
      const sig = b64(new Uint8Array(await crypto.subtle.sign({ name: 'ECDSA', hash: 'SHA-256' }, s.priv, new TextEncoder().encode(body))));
      const request = new Request('http://sticks.party/fleet/checkin', { method: 'POST', body, headers: { 'x-sticks-key': s.key, 'x-sticks-sig': sig } });
      Object.defineProperty(request, 'cf', { value: where });
      const r = await run(request);
      if (r.status !== 200) console.error(`check-in refused: ${s.id} ${r.status} ${await r.text()}`);
    }
  }
  // someone else's key turns up claiming to be Stick 02
  clock = realNow - 3 * 3600e3;
  const other = await crypto.subtle.generateKey({ name: 'ECDSA', namedCurve: 'P-256' }, true, ['sign', 'verify']);
  const body = JSON.stringify({ v: 1, id: 'f1ee70000002', seq: 1, fw: '0.9.43', slot: 2, group: 'main', leds: 597, channel: 'stable', release: true, up: 60, rssi: -60, heap: 80000, heapMin: 46000,
    log: { on: 60, lit: 60, fx: 60, song: 0, game: 0, desk: 0, starts: { power: 1, restart: 0, crash: 0, brownout: 0, other: 0 }, last: 'power' } });
  const sig = b64(new Uint8Array(await crypto.subtle.sign({ name: 'ECDSA', hash: 'SHA-256' }, other.privateKey, new TextEncoder().encode(body))));
  await run(new Request('http://sticks.party/fleet/checkin', { method: 'POST', body, headers: { 'x-sticks-key': b64(new Uint8Array(await crypto.subtle.exportKey('raw', other.publicKey)).slice(1)), 'x-sticks-sig': sig } }));
  // sticks linked to accounts: Robin's reports, Sam's two do not, and yours do
  const link = async (name, share, ids) => {
    const tickets = [];
    for (const id of ids) {
      let s = sticks.find((x) => x.id === id);
      if (!s) {
        const keys = await crypto.subtle.generateKey({ name: 'ECDSA', namedCurve: 'P-256' }, true, ['sign', 'verify']);
        s = { slot: 8, priv: keys.privateKey, key: b64(new Uint8Array(await crypto.subtle.exportKey('raw', keys.publicKey)).slice(1)), seq: 0 };
      }
      const url64 = (v) => Buffer.from(v).toString('base64url');
      const text = `L1.${id}.${s.seq + 1}.${s.slot}.${Math.floor(clock / 1000)}.${url64(Buffer.from(s.key, 'base64'))}`;
      tickets.push(`${text}.${url64(await crypto.subtle.sign({ name: 'ECDSA', hash: 'SHA-256' }, s.priv, new TextEncoder().encode(text)))}`);
    }
    const r = await run(new Request('https://sticks.party/fleet/link', { method: 'POST', headers: { authorization: `Bearer dev.${name}.x` }, body: JSON.stringify({ tickets, share }) }));
    if (!(await r.json()).ok) console.error(`not linked: ${ids}`);
  };
  clock = realNow - 2 * 3600e3;
  await link('robin', true, ['c0ffee123456']);
  await link('sam', false, ['f1ee7000000a', 'f1ee7000000c']);
  await link('you', true, ['f1ee70000001', 'f1ee70000003', 'f1ee70000005']);
  Date.now = realClock;
}

if (!own && !args.includes('--empty')) {
  const pacific = (n) => new Intl.DateTimeFormat('en-CA', { timeZone: 'America/Los_Angeles' }).format(new Date(Date.now() - n * 86400e3));
  for (let i = 0; i < 7; i++) for (const [place, kind, n] of [['threads', 'home', 5 - (i % 4)], ['instagram', 'home', i % 3], ['threads', 'store', i % 2], ['threads', 'tap', i % 3], ['site', 'tap', (i + 1) % 3]])
    if (n) env.DB.sql('INSERT INTO go_days (day, place, kind, n) VALUES (?, ?, ?, ?) RETURNING n', pacific(i), place, kind, n);
}

createServer(async (req, res) => {
  const chunks = [];
  for await (const c of req) chunks.push(c);
  const headers = new Headers(Object.entries(req.headers).filter(([, v]) => typeof v === 'string'));
  headers.set('cf-access-jwt-assertion', await pass());
  const request = new Request(`http://localhost:${port}${req.url}`, { method: req.method, headers, body: chunks.length ? Buffer.concat(chunks) : undefined });
  const r = await run(request);
  res.writeHead(r.status, Object.fromEntries(r.headers));
  res.end(Buffer.from(await r.arrayBuffer()));
}).listen(port, () => console.log(`fleet page with ${own ? 'your inventory' : 'made-up sticks'}: http://localhost:${port}/`));
