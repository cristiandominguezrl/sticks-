// Checks the fleet worker (worker.js) on this computer: node fleet/test/worker.test.mjs
// Sticks here are made up: each gets a real P-256 key and signs its check-ins as a stick does.
import worker, { readCheckin, accessUser, added, alertsFor, NEXT_S, LOW_HEAP } from '../worker.js';
import { database } from './d1.mjs';
import { inventorySql } from '../tools/inventory-sql.mjs';

let fails = 0;
const expect = (ok, what) => { console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); if (!ok) fails++; };
const b64 = (bytes) => Buffer.from(bytes).toString('base64');
// rows that come as plain lists, as objects again
const named = (cols, rows) => rows.map((row) => Object.fromEntries(cols.map((c, i) => [c, row[i]])));
const sticksOf = (fleet) => named(fleet.sticks.cols, fleet.sticks.rows);

async function makeStick(id) {
  const pair = await crypto.subtle.generateKey({ name: 'ECDSA', namedCurve: 'P-256' }, true, ['sign', 'verify']);
  const raw = new Uint8Array(await crypto.subtle.exportKey('raw', pair.publicKey));
  return { id, key: b64(raw.slice(1)), priv: pair.privateKey, seq: 0 };
}
const report = (stick, over = {}) => ({
  v: 1, id: stick.id, seq: ++stick.seq, fw: '0.9.42', slot: 3, group: 'main', leds: 597, channel: 'stable', release: true,
  up: 120, rssi: -60, heap: 81000, heapMin: 45000,
  log: { on: 1000, lit: 600, fx: 500, song: 60, game: 30, desk: 10, starts: { power: 3, restart: 1, crash: 0, brownout: 0, other: 0 }, last: 'power' },
  ...over,
});
async function send(env, stick, message, { cf = { city: 'Oakland', region: 'California', country: 'US', timezone: 'America/Los_Angeles', latitude: '37.80437', longitude: '-122.27080' }, text, key, sig } = {}) {
  const body = text ?? JSON.stringify(message);
  const signature = sig ?? b64(new Uint8Array(await crypto.subtle.sign({ name: 'ECDSA', hash: 'SHA-256' }, stick.priv, new TextEncoder().encode(body))));
  const request = new Request('http://sticks.party/fleet/checkin', { method: 'POST', body, headers: { 'x-sticks-key': key ?? stick.key, 'x-sticks-sig': signature } });
  Object.defineProperty(request, 'cf', { value: cf });
  // what the worker leaves to finish after its answer (notes to the phone) is waited for here
  const after = [];
  const r = await worker.fetch(request, env, { waitUntil: (work) => after.push(work) });
  await Promise.all(after);
  return { status: r.status, body: await r.text() };
}
// the clock, so check-ins can be an hour apart
let clock = 1_800_000_000_000;
Date.now = () => clock;
const later = (seconds) => { clock += seconds * 1000; };

// ---------- check-ins ----------
{
  const env = { DB: database() };
  const a = await makeStick('f1ee70000003');
  let r = await send(env, a, report(a));
  expect(r.status === 200 && r.body === `{"ok":true,"next":${NEXT_S}}`, 'a first check-in is taken, with the answer the stick reads');
  let row = env.DB.sql('SELECT * FROM sticks')[0];
  expect(row.pubkey === a.key && row.confirmed === 0 && row.seq === 1 && row.checkins === 1, 'its key is remembered, not yet confirmed');
  expect(row.city === 'Oakland' && row.lat === 37.8 && row.lon === -122.3, 'the place is a town, with the map position rounded to about 10 km');
  expect(env.DB.sql('SELECT kind FROM events').map((e) => e.kind).join() === 'first', 'its story starts');

  later(10);
  r = await send(env, a, report(a));
  expect(r.status === 429, 'a second one seconds later waits');
  later(3600);
  const old = JSON.stringify(report(a, { fw: '0.9.43', log: { ...report(a).log, starts: { power: 3, restart: 2, crash: 2, brownout: 1, other: 0 } } }));
  const oldSig = b64(new Uint8Array(await crypto.subtle.sign({ name: 'ECDSA', hash: 'SHA-256' }, a.priv, new TextEncoder().encode(old))));
  r = await send(env, a, null, { text: old, sig: oldSig, cf: { city: 'Reno', country: 'US' } });
  expect(r.status === 200, 'an hour later the next is taken');
  row = env.DB.sql('SELECT * FROM sticks')[0];
  expect(row.fw === '0.9.43' && row.starts_crash === 2 && row.city === 'Reno' && row.checkins === 2, 'the row shows the latest');
  const kinds = env.DB.sql('SELECT kind, detail FROM events ORDER BY id').map((e) => `${e.kind}:${e.detail}`).join(' ');
  expect(kinds === 'first:0.9.42 firmware:0.9.42 to 0.9.43 crash:2 brownout:1 moved:Oakland to Reno', 'new firmware, crashes and a move are written in its story');
  expect(env.DB.sql('SELECT COUNT(*) AS n FROM checkins')[0].n === 2, 'every check-in is kept');

  later(3600);
  r = await send(env, a, null, { text: old, sig: oldSig });
  expect(r.status === 409 && r.body.includes(`"seq":${a.seq}`), 'the same check-in sent again is refused, and the answer gives the number reached');
  a.seq = 1;
  r = await send(env, a, report(a));
  expect(r.status === 409, 'a stick that lost count is told where the server is');
  a.seq = Number(/"seq":(\d+)/.exec(r.body)[1]);
  r = await send(env, a, report(a));
  expect(r.status === 200, 'and is taken once it counts on from there');

  // somebody else claims to be this stick
  later(3600);
  const fake = await makeStick(a.id);
  fake.seq = 100;
  r = await send(env, fake, report(fake));
  expect(r.status === 403, 'another key for a known stick is refused');
  row = env.DB.sql('SELECT * FROM sticks')[0];
  expect(row.pubkey === a.key && row.conflict_key === fake.key && row.seq === a.seq, 'it is flagged, and the real stick is untouched');
  r = await send(env, a, report(a));
  expect(r.status === 200, 'the real stick still checks in');

  // tampering
  later(3600);
  const m = report(a);
  r = await send(env, a, m, { text: JSON.stringify(m).replace('"on":1000', '"on":9999') , sig: b64(new Uint8Array(await crypto.subtle.sign({ name: 'ECDSA', hash: 'SHA-256' }, a.priv, new TextEncoder().encode(JSON.stringify(m))))) });
  expect(r.status === 401, 'a check-in changed on the way is refused');
  r = await send(env, a, m, { sig: 'AAAA' });
  expect(r.status === 400, 'a signature of the wrong length is refused');
  r = await send(env, a, m, { key: b64(new Uint8Array(64)) });
  expect(r.status === 401, 'a key that is not a key is refused');
  r = await send(env, a, null, { text: 'x'.repeat(2000) });
  expect(r.status === 413, 'a long body is refused before any work');
  const get = await worker.fetch(new Request('http://sticks.party/fleet/checkin'), env);
  expect(get.status === 405, 'only POST');
  const other = await worker.fetch(new Request('http://sticks.party/fleet/anything'), env);
  expect(other.status === 404, 'nothing else lives under /fleet on the public site');
  const noPage = await worker.fetch(new Request('http://sticks.party/api/fleet'), { ...env, PAGE_HOST: 'dashboard.sticks.party' });
  expect(noPage.status === 404, 'the fleet data is not served on the public site');
}

// ---------- a move, and what only looks like one ----------
{
  const env = { DB: database() };
  const a = await makeStick('f1ee70000007');
  const from = (city, latitude, longitude) => send(env, a, report(a), { cf: { city, country: 'US', latitude, longitude } });
  await from('Oakland', '37.80437', '-122.27080');
  later(1800);
  await from('Berkeley', '37.87159', '-122.27275');           // the home connection, placed in the next town over
  later(1800);
  await from('Oakland', '37.80437', '-122.27080');
  const story = () => env.DB.sql("SELECT detail FROM events WHERE kind = 'moved' ORDER BY id").map((e) => e.detail).join();
  expect(story() === '' && env.DB.sql('SELECT city FROM sticks')[0].city === 'Oakland', "the connection's town wandering to a neighbour is not a move");
  later(1800);
  await from('Reno', '39.52963', '-119.81380');
  expect(story() === 'Oakland to Reno', 'a town far away is');

  // a body with no length given is still only read as far as a check-in can be
  let pulled = 0;
  const endless = new ReadableStream({ pull(c) { pulled++; c.enqueue(new Uint8Array(400)); } });
  const r = await worker.fetch(new Request('http://sticks.party/fleet/checkin', { method: 'POST', body: endless, duplex: 'half', headers: { 'x-sticks-key': a.key, 'x-sticks-sig': a.key } }), env);
  expect(r.status === 413 && pulled < 10, 'a body that never ends is dropped after the first kilobyte');
}

// ---------- what a check-in may hold ----------
{
  const s = { id: 'aabbccddeeff', seq: 0 };
  const good = report(s);
  expect(readCheckin(JSON.stringify(good)) !== null, 'a well-formed check-in reads');
  const bad = (change, what) => {
    const m = JSON.parse(JSON.stringify(good));
    change(m);
    expect(readCheckin(JSON.stringify(m)) === null, what);
  };
  bad((m) => { m.id = 'AABBCCDDEEFF'; }, 'an id that is not 12 small hex digits is refused');
  bad((m) => { m.id = "x'; DROP TABLE"; }, 'an id that is not an id is refused');
  bad((m) => { m.fw = '<script>alert(1)</script>'; }, 'a firmware name with markup is refused');
  bad((m) => { m.group = 'My Group'; }, 'a group that is not a group id is refused');
  bad((m) => { m.seq = 0; }, 'check-in number 0 is refused');
  bad((m) => { m.seq = 1.5; }, 'a fractional number is refused');
  bad((m) => { m.log.on = -1; }, 'negative hours are refused');
  bad((m) => { m.log.on = 2 ** 33; }, 'hours beyond the counter are refused');
  bad((m) => { delete m.log.starts.crash; }, 'a missing count is refused');
  bad((m) => { m.log.last = 'magic'; }, 'an unknown start cause is refused');
  bad((m) => { m.v = 2; }, 'another version is refused');
  bad((m) => { m.rssi = 20; }, 'an impossible signal is refused');
  expect(readCheckin('not json') === null && readCheckin('null') === null && readCheckin('[]') === null, 'not JSON, null and a list are refused');
  const more = JSON.parse(JSON.stringify(good));
  more.rolledBack = '0.9.44';
  expect(readCheckin(JSON.stringify(more)) !== null, 'a build it went back from may be named');
}

// ---------- strangers ----------
{
  const env = { DB: database() };
  // a stick from the inventory, before its first check-in
  env.DB.exec("INSERT INTO sticks (id, confirmed, number, name) VALUES ('f1ee70000001', 1, '01', 'Stick 01')");
  const mine = await makeStick('f1ee70000001');
  let r = await send(env, mine, report(mine));
  let row = env.DB.sql("SELECT * FROM sticks WHERE id = 'f1ee70000001'")[0];
  expect(r.status === 200 && row.pubkey === mine.key && row.confirmed === 1 && row.name === 'Stick 01', 'a stick from the inventory keeps its details at its first check-in');
  let last = 0;
  for (let i = 0; i < 52; i++) {
    const s = await makeStick((0x100000000000 + i).toString(16));
    last = (await send(env, s, report(s))).status;
  }
  const unlisted = env.DB.sql('SELECT COUNT(*) AS n FROM sticks WHERE confirmed = 0')[0].n;
  expect(unlisted === 50 && last === 429, 'only 50 sticks nobody has confirmed are let in');
  later(3600);
  r = await send(env, mine, report(mine));
  expect(r.status === 200, 'a known stick is not shut out by them');
  // a stick nobody has confirmed may only check in every 20 minutes
  const fresh = { DB: database() };
  const n = await makeStick('00000000beef');
  await send(fresh, n, report(n));
  later(600);
  expect((await send(fresh, n, report(n))).status === 429, 'an unconfirmed stick is held to one check-in in 20 minutes');
  later(700);
  expect((await send(fresh, n, report(n))).status === 200, 'and is taken after that');
}

// ---------- the private page ----------
{
  const db = database();
  db.exec("INSERT INTO places (id, name, sort) VALUES ('show', 'Show', 0), ('bench', 'Bench', 1)");
  // Access's pass, signed here with a key the test owns
  const pair = await crypto.subtle.generateKey({ name: 'RSASSA-PKCS1-v1_5', modulusLength: 2048, publicExponent: new Uint8Array([1, 0, 1]), hash: 'SHA-256' }, true, ['sign', 'verify']);
  const jwk = { ...(await crypto.subtle.exportKey('jwk', pair.publicKey)), kid: 'k1' };
  const b64url = (v) => Buffer.from(typeof v === 'string' ? v : JSON.stringify(v)).toString('base64url');
  const pass = async (claims, key = pair.privateKey, head = { alg: 'RS256', kid: 'k1' }) => {
    const start = `${b64url(head)}.${b64url(claims)}`;
    const sig = Buffer.from(await crypto.subtle.sign('RSASSA-PKCS1-v1_5', key, new TextEncoder().encode(start))).toString('base64url');
    return `${start}.${sig}`;
  };
  const realFetch = globalThis.fetch;
  let certFetches = 0;
  globalThis.fetch = async (url) => {
    certFetches++;
    return String(url) === 'https://team.cloudflareaccess.com/cdn-cgi/access/certs' ? new Response(JSON.stringify({ keys: [jwk] })) : new Response('', { status: 404 });
  };
  const env = { DB: db, PAGE_HOST: 'dashboard.sticks.party', ACCESS_TEAM: 'team', ACCESS_AUD: 'aud123', ASSETS: { fetch: async () => new Response('<html>page</html>') } };
  const now = Math.floor(clock / 1000);
  const good = await pass({ iss: 'https://team.cloudflareaccess.com', aud: ['aud123'], exp: now + 30 * 86400, email: 'owner@example.com' });   // a month, like the print page
  const call = (path, token, init = {}) =>
    worker.fetch(new Request(`https://dashboard.sticks.party${path}`, { ...init, headers: { ...(token ? { 'cf-access-jwt-assertion': token } : {}), ...(init.headers || {}) } }), env);

  expect((await call('/', null)).status === 403 && (await call('/api/fleet', null)).status === 403, 'no pass: the page and its data are shut');
  expect((await call('/api/fleet', good)).status === 200, "with Access's pass it opens");
  const html = await call('/', good);
  expect(html.status === 200 && /script-src 'self'/.test(html.headers.get('content-security-policy') || ''), 'and so does the page, which may only run its own script');
  expect((await call('/api/fleet', await pass({ iss: 'https://team.cloudflareaccess.com', aud: ['aud123'], exp: now - 5, email: 'x' }))).status === 403, 'a pass that ran out is refused');
  expect((await call('/api/fleet', await pass({ iss: 'https://team.cloudflareaccess.com', aud: ['other'], exp: now + 600 }))).status === 403, 'a pass for another page is refused');
  expect((await call('/api/fleet', await pass({ iss: 'https://evil.cloudflareaccess.com', aud: ['aud123'], exp: now + 600 }))).status === 403, 'a pass from another account is refused');
  const stranger = await crypto.subtle.generateKey({ name: 'RSASSA-PKCS1-v1_5', modulusLength: 2048, publicExponent: new Uint8Array([1, 0, 1]), hash: 'SHA-256' }, true, ['sign', 'verify']);
  expect((await call('/api/fleet', await pass({ iss: 'https://team.cloudflareaccess.com', aud: ['aud123'], exp: now + 600 }, stranger.privateKey))).status === 403, 'a pass signed by someone else is refused');
  const none = `${b64url({ alg: 'none', kid: 'k1' })}.${b64url({ iss: 'https://team.cloudflareaccess.com', aud: ['aud123'], exp: now + 600 })}.`;
  expect((await call('/api/fleet', none)).status === 403, 'an unsigned pass is refused');
  expect((await worker.fetch(new Request('https://dashboard.sticks.party/api/fleet', { headers: { 'cf-access-jwt-assertion': good } }), { ...env, ACCESS_AUD: '' })).status === 403, 'Access not set up: everything is shut');
  expect(await accessUser(new Request('https://dashboard.sticks.party/', { headers: { 'cf-access-jwt-assertion': good } }), env) === 'owner@example.com', 'the pass says who it is');
  const old = await worker.fetch(new Request('https://fleet.sticks.party/?demo'), { ...env, OLD_HOSTS: 'fleet.sticks.party' });
  expect(old.status === 308 && old.headers.get('location') === 'https://dashboard.sticks.party/?demo', "the page's first address forwards to the one it has now");
  expect((await worker.fetch(new Request('https://fleet.sticks.party/'), env)).status === 404, 'an address nobody listed shows nothing');
  expect(certFetches <= 3, "Access's keys are fetched once and kept");

  // data and edits
  const a = await makeStick('f1ee70000003');
  await send(env, a, report(a));
  let fleet = await (await call('/api/fleet', good)).json();
  const s = sticksOf(fleet)[0];
  expect(fleet.sticks.rows.length === 1 && s.id === a.id && s.has_key === 1 && s.confirmed === 0 && !('pubkey' in s) && fleet.places.length === 2, 'the fleet lists the stick, without its key');
  expect(fleet.versions.cols[0] === 'fw' && named(fleet.versions.cols, fleet.versions.rows)[0].fw === '0.9.42' && named(fleet.versions.cols, fleet.versions.rows)[0].checkins === 1,
    'with each firmware version over the time looked at');
  expect(fleet.alerts.on === false && fleet.alerts.list.length === 1 && fleet.alerts.list[0].kind === 'newStick', 'and the notes, which are off until there is a topic');
  expect((await call('/api/alerts/test', good, { method: 'POST', headers: { origin: 'https://dashboard.sticks.party' } })).status === 409, 'a test note without a topic says so');
  expect((await call('/api/alerts/test', null, { method: 'POST', headers: { origin: 'https://dashboard.sticks.party' } })).status === 403, 'and is not for strangers');
  {
    const before = globalThis.fetch;
    let to = '';
    globalThis.fetch = async (url, init) => (String(url).startsWith('https://ntfy.sh/') ? (to = `${url} ${init.headers.Title}`, new Response('')) : before(url, init));
    env.NTFY_TOPIC = 'topic-of-the-test';
    const r = await call('/api/alerts/test', good, { method: 'POST', headers: { origin: 'https://dashboard.sticks.party' } });
    expect(r.status === 200 && to === 'https://ntfy.sh/topic-of-the-test Sticks! A test from the dashboard', 'with one it reaches the phone');
    expect((await call('/api/alerts/test', good, { method: 'POST', headers: { origin: 'https://evil.example' } })).status === 403, 'but not when another site asks');
    delete env.NTFY_TOPIC;
    globalThis.fetch = before;
  }
  const post = (body, headers = { origin: 'https://dashboard.sticks.party' }) =>
    call(`/api/stick/${a.id}`, good, { method: 'POST', body: JSON.stringify(body), headers: { 'content-type': 'application/json', ...headers } });
  expect((await post({ action: 'confirm' }, { origin: 'https://evil.example' })).status === 403, 'a change from another site is refused');
  expect((await post({ action: 'confirm' }, {})).status === 403, 'and so is one that does not say where it is from');
  expect((await post({ action: 'confirm' })).status === 200, 'the owner confirms a new stick');
  expect((await post({ action: 'edit', name: 'Stick 03', number: '03', place: 'show', status: 'earmarked', keeper: 'Someone', note: 'A note' })).status === 200, 'and fills in its details');
  expect((await post({ action: 'edit', place: 'nowhere' })).status === 400, 'a place that does not exist is refused');
  expect((await post({ action: 'edit', status: 'lost in space' })).status === 400, 'a status that does not exist is refused');
  fleet = await (await call('/api/fleet', good)).json();
  const e = sticksOf(fleet)[0];
  expect(e.confirmed === 1 && e.name === 'Stick 03' && e.number === '03' && e.place === 'show' && e.status === 'earmarked', 'the details are stored');
  const detail = await (await call(`/api/stick/${a.id}`, good)).json();
  expect(detail.checkins.length === 1 && detail.events[0].kind === 'first' && detail.stick.id === a.id && detail.stick.note === 'A note' && detail.days === null, "a stick's own page has its check-ins, story and notes");
  expect((await call('/api/stick/ffffffffffff', good)).status === 404, 'an unknown stick is a 404');
  expect((await post({ action: 'edit', number: 'Left' })).status === 200 && (await post({ action: 'edit', number: '<b>' })).status === 400, 'a number can be a short word, not markup');
  expect((await post({ action: 'edit', number: '03', confirmed: 0 })).status === 400, 'a field that cannot be set is refused');

  // what it did in the time looked at, and in the time before
  for (let h = 1; h <= 30; h++) {
    later(3600);
    await send(env, a, report(a, { log: { ...report(a).log, on: 1000 + h * 3600, lit: 600 + h * 1800 } }));
  }
  const at = () => Math.floor(clock / 1000);
  let t = sticksOf(await (await call(`/api/fleet?from=${at() - 12 * 3600}`, good)).json())[0];
  expect(t.on_s - t.then_on_s === 12 * 3600 && t.lit_s - t.then_lit_s === 12 * 1800, 'the last 12 hours count from the check-in 12 hours ago');
  expect(t.then_on_s - t.before_on_s === 12 * 3600 && t.then_lit_s - t.before_lit_s === 12 * 1800 && t.before_at === at() - 24 * 3600, 'and the 12 hours before that from the one a day ago');
  t = sticksOf(await (await call('/api/fleet', good)).json())[0];
  expect(t.on_s - t.then_on_s === 30 * 3600 && t.then_at > at() - 7 * 86400 && t.then_on_s === t.before_on_s && t.checkins === 31, 'a week counts from its first check-in when it is newer than that, with nothing before');

  // the fleet hour by hour
  let series = await (await call(`/api/series?from=${at() - 12 * 3600}`, good)).json();
  let hours = named(series.cols, series.rows);
  expect(hours.length === 13 && hours.at(-1).at === at() - (at() % 3600) && hours.every((h) => h.checkins === 1 && h.sticks === 1), 'each hour has a line, the running one too');
  expect(hours.slice(1).every((h) => h.on_s === 3600 && h.lit_s === 1800) && hours.reduce((n, h) => n + h.fresh, 0) === 0, 'with what the stick added in it');
  expect(series.prev.on_s === 12 * 3600 && series.prev.lit_s === 12 * 1800 && series.prev.checkins === 12, 'and the 12 hours before, summed, to compare with');
  series = await (await call('/api/series', good)).json();
  hours = named(series.cols, series.rows);
  expect(hours.length === 31 && hours[0].fresh === 1 && hours[0].on_s === 120, 'a first check-in counts as a new stick, and no more than its run so far');
  expect((await call('/api/series', null)).status === 403, 'the history is as private as the rest');

  // one stick, far back: single check-ins for the last month, a line a day before that
  const far = await (await call(`/api/stick/${a.id}?from=${at() - 60 * 86400}&tz=-28800`, good)).json();
  expect(far.checkins.length === 31 && far.base === null && far.days.length === 2 && far.days.reduce((n, d) => n + d.checkins, 0) === 31, "a stick's own page can look back by the day");
  expect(far.days.at(-1).on_s === 1000 + 30 * 3600 && far.days.at(-1).rssi === -60, 'each day gives the counters it ended on');
  const near = await (await call(`/api/stick/${a.id}?from=${at() - 6 * 3600}`, good)).json();
  expect(near.checkins.length === 7 && near.base.on_s === 1000 + 23 * 3600 && near.days === null, 'and close up, from the check-in just before');

  // how hard its LEDs worked, from firmware 0.9.52
  expect(t.wear_day === null && t.wear_levels === null, 'a stick on older firmware has no wear counts');
  const base = { ...report(a).log, on: 1000 + 30 * 3600, lit: 600 + 30 * 1800 }, worn = (n) => ({ ...base, full: [n, 2 * n, 3 * n], zones: [n, n, n, n, n, n, n, 9 * n], levels: [n, n, 0, 0, 0] });
  later(3600);
  expect((await send(env, a, report(a, { log: worn(100) }))).status === 200, 'a check-in with wear counts is taken');
  later(3600);
  await send(env, a, report(a, { log: worn(200) }));
  t = sticksOf(await (await call('/api/fleet', good)).json())[0];
  expect(t.wear_red_s === 200 && t.wear_blue_s === 600 && JSON.parse(t.wear_zones)[7] === 1800 && JSON.parse(t.wear_levels).length === 5 && t.wear_lit_s === base.lit, 'and the list has the latest');
  later(86400);
  await send(env, a, report(a, { log: worn(300) }));
  const wear = (await (await call(`/api/stick/${a.id}`, good)).json()).wear;
  expect(wear.length >= 2 && wear.length <= 3 && wear.at(-1).red_s === 300 && wear.at(-1).day - wear.at(-2).day === 86400, "a stick's own page has them by the day");
  expect(env.DB.sql('SELECT COUNT(*) AS n FROM wear')[0].n === wear.length, 'one row a day, however many check-ins');
  for (const [what, bad] of [['a short list', { ...worn(1), zones: [1] }], ['one list missing', { ...worn(1), levels: undefined }], ['words for numbers', { ...worn(1), full: ['a', 1, 1] }]]) {
    expect(readCheckin(JSON.stringify(report(a, { log: bad }))) === null, `wear counts with ${what} are refused`);
  }

  // the stick was wiped: a new key
  later(3600);
  const wiped = await makeStick(a.id);
  expect((await send(env, wiped, report(wiped))).status === 403, 'after a wipe its new key is refused at first');
  expect((await post({ action: 'trustNewKey' })).status === 200, 'the owner accepts the new key');
  later(60);
  expect((await send(env, wiped, report(wiped))).status === 200, 'and the stick checks in again, counting from 1');
  later(3600);
  expect((await send(env, a, report(a))).status === 403, 'the old key no longer works');
  expect((await post({ action: 'forget' })).status === 200 && db.sql('SELECT COUNT(*) AS n FROM sticks')[0].n === 0 && db.sql('SELECT COUNT(*) AS n FROM checkins')[0].n === 0, 'forgetting a stick removes all of it');
  globalThis.fetch = realFetch;
}

// ---------- what a check-in adds to its hour ----------
{
  const m = (log, up = 500) => ({ up, log: { on: 0, lit: 0, fx: 0, song: 0, game: 0, desk: 0, ...log, starts: { power: 0, restart: 0, crash: 0, brownout: 0, other: 0, ...(log.starts || {}) } } });
  const now = 1_800_000_000 + 1800, hour = now - (now % 3600);
  const was = { pubkey: 'k', last_seen: now - 1801, on_s: 5000, lit_s: 4000, fx_s: 4000, song_s: 0, game_s: 0, desk_s: 0, starts_power: 2, starts_restart: 0, starts_crash: 1, starts_brownout: 0, starts_other: 0 };
  let add = added(was, m({ on: 6800, lit: 5000, fx: 4700, song: 300, starts: { power: 2, crash: 3 } }), now);
  expect(add.at === hour && add.on_s === 1800 && add.lit_s === 1000 && add.fx_s === 700 && add.song_s === 300 && add.crash === 2 && add.power === 0 && add.fresh === 0, 'the seconds and starts since its last check-in');
  expect(add.sticks === 1 && added({ ...was, last_seen: hour + 60 }, m({ on: 6800 }), now).sticks === 0, 'a stick is counted once an hour');
  add = added(was, m({ on: 99999, lit: 99999 }), now);
  expect(add.on_s === 1801 && add.lit_s === 1801, 'a counter cannot grow faster than the clock');
  add = added(was, m({ on: 700, lit: 300, starts: { power: 1 } }), now);
  expect(add.on_s === 700 && add.lit_s === 300 && add.power === 0 && add.crash === 0, 'a stick that was wiped starts its counters over');
  add = added(null, m({ on: 90000, lit: 80000, starts: { power: 40 } }, 600), now);
  expect(add.fresh === 1 && add.sticks === 1 && add.on_s === 600 && add.lit_s === 0 && add.power === 0, 'a first check-in counts this run, and no time lit that may be from the life before it');
  add = added(null, m({ on: 250000, lit: 108000, fx: 107800, song: 200 }, 54000), now);
  expect(add.on_s === 3600 && add.lit_s === 0 && add.fx_s === 0 && add.song_s === 0, 'a stick that ran for days before its first check-in does not put them all in one hour');
  add = added({ pubkey: null, last_seen: null, on_s: null }, m({ on: 50 }, 600), now);
  expect(add.fresh === 1 && add.on_s === 50, 'a stick from the inventory checking in for the first time is new too');
}

// ---------- each firmware version's days, and notes to the phone ----------
{
  const db = database(), env = { DB: db, NTFY_TOPIC: 'topic-of-the-test', PAGE_HOST: 'dashboard.sticks.party' };
  const realFetch = globalThis.fetch;
  let posts = [], taken = true;
  globalThis.fetch = async (url, init) => { posts.push({ url: String(url), body: init.body, ...init.headers }); return new Response('', { status: taken ? 200 : 503 }); };
  const starts = { power: 3, restart: 1, crash: 0, brownout: 0, other: 0 };
  const logOf = (on, over = {}) => ({ on, lit: 0, fx: 0, song: 0, game: 0, desk: 0, starts: { ...starts, ...over }, last: 'power' });
  const a = await makeStick('f1ee7000ab03');
  const go = async (over) => { posts = []; const r = await send(env, a, report(a, { heapMin: 60000, ...over })); if (r.status !== 200) throw new Error(r.body); return posts; };
  const alerts = () => db.sql('SELECT stick, kind, level, title, body, sent FROM alerts ORDER BY id');
  const day = () => db.sql('SELECT * FROM fwdays ORDER BY fw, day');
  // the test's clock may cross midnight (UTC) on the way: the version's days, added up
  const total = () => db.sql("SELECT SUM(checkins) AS checkins, SUM(on_s) AS on_s, SUM(steady_s) AS steady_s, SUM(crash) AS crash, SUM(brownout) AS brownout FROM fwdays WHERE fw = '0.9.42'")[0];

  let sent = await go({ log: logOf(1000) });
  expect(sent.length === 1 && sent[0].url === 'https://ntfy.sh/topic-of-the-test' && sent[0].Title === 'Sticks! A new stick checked in' && /AB03/.test(sent[0].body) && !sent[0].body.includes(a.id),
    'a stick nobody listed: one note, with the end of its id only');
  expect(day().length === 1 && day()[0].fw === '0.9.42' && day()[0].checkins === 1 && day()[0].on_s === 120 && day()[0].steady_s === 120 && day()[0].heap_low === 60000, "the version's day starts with this run");
  db.sql("UPDATE sticks SET confirmed = 1, number = '03', name = 'Disco', keeper = 'Somebody Real', place = 'cart' WHERE id = ? RETURNING id", a.id);

  later(1800);
  sent = await go({ log: logOf(2800) });
  expect(sent.length === 0 && alerts().length === 1, 'a quiet check-in sends nothing');
  expect(total().on_s === 1920 && total().steady_s === 1920 && total().checkins === 2, 'and its half hour counts as steady');

  later(1800);
  sent = await go({ log: logOf(4600, { crash: 1 }) });
  expect(sent.length === 1 && sent[0].Title === 'Sticks! Stick 03 restarted by itself' && sent[0].Priority === 'high' && /crashed once/.test(sent[0].body) && sent[0].Click === `https://dashboard.sticks.party/#${a.id}`,
    'a crash: one urgent note that opens the stick on the dashboard');
  expect(!/Disco|Somebody|cart|Oakland/.test(JSON.stringify(sent)), 'which names no person, place or nickname');
  expect(total().on_s === 3720 && total().steady_s === 1920 && total().crash === 1, 'the half hour with the crash is not steady');

  later(1800);
  sent = await go({ log: logOf(6400, { crash: 2 }) });
  expect(sent.length === 0 && alerts().length === 2 && total().crash === 2, 'a second crash soon after is counted, without a second note');
  later(6 * 3600);
  sent = await go({ log: logOf(8200, { crash: 3, brownout: 1 }) });
  expect(sent.map((p) => p.Title).join() === 'Sticks! Stick 03 restarted by itself,Sticks! Stick 03 lost power for a moment' && sent[1].Priority === 'default', 'six hours on it is said again, and a power dip beside it, less urgent');

  later(1800);
  sent = await go({ log: logOf(10000, { crash: 3, brownout: 2 }) });
  expect(sent.length === 0 && total().brownout === 2 && total().on_s === 9120 && total().steady_s === 3720, 'a power dip does not count against the firmware');

  later(1800);
  sent = await go({ log: logOf(11800, { crash: 3, brownout: 2 }), heapMin: 18000 });
  expect(sent.length === 1 && sent[0].Title === 'Sticks! Stick 03 is low on memory' && /18 KB/.test(sent[0].body) && LOW_HEAP === 20000, 'memory falling under the mark: a note');
  later(1800);
  sent = await go({ log: logOf(13600, { crash: 3, brownout: 2 }), heapMin: 17000 });
  expect(sent.length === 0 && db.sql('SELECT MIN(heap_low) AS low FROM fwdays')[0].low === 17000, 'staying under it: no more notes, and the version keeps the lowest');

  // an update that did not stay up
  later(1800);
  taken = false;
  sent = await go({ log: logOf(15400, { crash: 3, brownout: 2 }), rolledBack: '0.9.43' });
  expect(sent.length === 1 && alerts().at(-1).kind === 'wentBack' && alerts().at(-1).sent === 0, 'the phone service is down: the note waits');
  expect(db.sql("SELECT SUM(went_back) AS n, SUM(checkins) AS c FROM fwdays WHERE fw = '0.9.43'")[0].n === 1, 'the version that did not stay up gets the mark, from the stick that left it');
  later(1800);
  taken = true;
  sent = await go({ log: logOf(17200, { crash: 3, brownout: 2 }), rolledBack: '0.9.43' });
  expect(sent.length === 1 && sent[0].Title === 'Sticks! Stick 03 went back to its old firmware' && /tried 0\.9\.43.*back on 0\.9\.42.*Sent late: this was 30 minutes ago/.test(sent[0].body) && alerts().at(-1).sent === 1,
    'and goes out with the next check-in, saying it is late');
  expect(db.sql("SELECT SUM(went_back) AS n FROM fwdays WHERE fw = '0.9.43'")[0].n === 1, 'told once, counted once');

  // something else claims to be the stick
  later(1800);
  const twin = await makeStick(a.id);
  twin.seq = a.seq;
  posts = [];
  db.sql("UPDATE sticks SET number = 'W02' WHERE id = ? RETURNING id", a.id);      // the wooden ones are W01, W02 ...
  const refused = await send(env, twin, report(twin, { heapMin: 60000 }));
  expect(refused.status === 403 && posts.length === 1 && posts[0].Title === 'Sticks! Wood 02: a second key' && posts[0].Priority === 'high', 'a second key for a confirmed stick: refused, and an urgent note, with a wooden stick called Wood');
  db.sql("UPDATE sticks SET number = '03' WHERE id = ? RETURNING id", a.id);

  // the dashboard's own view
  expect(alertsFor(null, { id: a.id, fw: '1', heapMin: 1 }, { crash: 1, other: 0, brownout: 1 }).length === 0
    && alertsFor({ confirmed: 0, pubkey: 'k' }, { id: a.id, fw: '1', heapMin: 1 }, { crash: 1, other: 0, brownout: 1 }).length === 0, 'a stick nobody confirmed cannot raise trouble notes');
  const quiet = { DB: database() };
  const b = await makeStick('f1ee7000ab04');
  posts = [];
  await send(quiet, b, report(b));
  expect(posts.length === 0 && quiet.DB.sql('SELECT sent FROM alerts')[0].sent === 0, 'without a topic nothing leaves, and the note is still listed');
  globalThis.fetch = realFetch;
}

// ---------- a thousand sticks ----------
{
  const db = database(), now = Math.floor(clock / 1000), env = { DB: db, PAGE_HOST: 'dashboard.sticks.party', ACCESS_TEAM: 'team', ACCESS_AUD: 'aud123' };
  db.exec('BEGIN');
  for (let i = 0; i < 1000; i++) {
    const id = `f1ee7${i.toString(16).padStart(7, '0')}`;
    db.sql("INSERT INTO sticks (id, pubkey, confirmed, last_seen, checkins, seq, fw, on_s, lit_s, keeper) VALUES (?, 'k', 1, ?, 96, 96, '0.9.42', ?, ?, ?) RETURNING id", id, now - i, 96 * 1800, 96 * 900, `Owner ${i % 700}`);
    for (let n = 1; n <= 96; n++) {
      db.sql('INSERT INTO checkins (stick, at, seq, on_s, lit_s, unplanned) VALUES (?, ?, ?, ?, ?, 0) RETURNING seq', id, now - i - (96 - n) * 1800, n, n * 1800, n * 900);
    }
  }
  db.exec('COMMIT');
  const { privateKey, publicKey } = await crypto.subtle.generateKey({ name: 'RSASSA-PKCS1-v1_5', modulusLength: 2048, publicExponent: new Uint8Array([1, 0, 1]), hash: 'SHA-256' }, true, ['sign', 'verify']);
  const jwk = { ...(await crypto.subtle.exportKey('jwk', publicKey)), kid: 'big' };
  const b64url = (v) => Buffer.from(JSON.stringify(v)).toString('base64url');
  const start = `${b64url({ alg: 'RS256', kid: 'big' })}.${b64url({ iss: 'https://team.cloudflareaccess.com', aud: ['aud123'], exp: now + 600 })}`;
  const token = `${start}.${Buffer.from(await crypto.subtle.sign('RSASSA-PKCS1-v1_5', privateKey, new TextEncoder().encode(start))).toString('base64url')}`;
  const realFetch = globalThis.fetch;
  globalThis.fetch = async () => new Response(JSON.stringify({ keys: [jwk] }));
  clock += 61_000;                                         // long enough for Access's keys to be asked for again
  const began = performance.now();
  const r = await worker.fetch(new Request(`https://dashboard.sticks.party/api/fleet?from=${now - 86400}`, { headers: { 'cf-access-jwt-assertion': token } }), env);
  const text = await r.text(), took = performance.now() - began, fleet = JSON.parse(text);
  globalThis.fetch = realFetch;
  const all = sticksOf(fleet);
  expect(r.status === 200 && all.length === 1000 && all.every((s) => s.lit_s - s.then_lit_s === 47 * 900 || s.lit_s - s.then_lit_s === 48 * 900), 'a thousand sticks, each with its last day');
  expect(text.length < 400_000 && took < 2000, `in one answer of ${Math.round(text.length / 1024)} KB, ${Math.round(took)} ms here`);
}

{ // loading the inventory: all of it, or only the numbers and names
  const DB = database(), row = (id) => DB.sql(`SELECT * FROM sticks WHERE id = '${id}'`)[0];
  const file = { schema: 1, places: [{ id: 'home', name: 'Home' }, { id: 'cart', name: "Ben's cart" }],
    sticks: { f1ee70000001: { number: 'W02', name: 'Wood 02', kind: 'wood', place: 'cart' }, f1ee70000002: { number: '03', name: 'Stick 03', kind: 'pvc', place: 'cart' }, spare: { name: 'No id' } } };
  DB.exec(`INSERT INTO places (id, name, note) VALUES ('home', 'Home', 'Typed on the page');
    INSERT INTO sticks (id, confirmed, number, name, kind, place, keeper, note, seq, lit_s) VALUES ('f1ee70000001', 1, '7', 'Stick 7', 'dowel', 'home', 'Ana', 'Typed on the page', 5, 900)`);
  const before = row('f1ee70000001'), made = inventorySql(file, { namesOnly: true });
  DB.exec(made.sql);
  const { number, name, ...rest } = row('f1ee70000001'), { number: n0, name: name0, ...rest0 } = before;
  expect(number === 'W02' && name === 'Wood 02' && JSON.stringify(rest) === JSON.stringify(rest0), 'names only: a stick gets its new number and name, and nothing else changes');
  expect(row('f1ee70000002').name === 'Stick 03' && row('f1ee70000002').place === 'cart' && row('f1ee70000002').confirmed === 1, 'a missing stick is added with all the file says');
  expect(DB.sql("SELECT note FROM places WHERE id = 'home'")[0].note === 'Typed on the page' && DB.sql("SELECT name FROM places WHERE id = 'cart'")[0].name === "Ben's cart", 'a known place stays as it is, a missing one is added');
  expect(made.sticks === 2 && made.skipped.join() === 'spare', 'what has no chip id is left out');
  DB.exec(inventorySql(file).sql);
  const all = row('f1ee70000001');
  expect(all.kind === 'wood' && all.place === 'cart' && all.keeper === null && all.note === null && all.lit_s === 900 && all.seq === 5, 'the whole file replaces the rest too, but not what the stick reported');
}

console.log(fails ? `\n${fails} FAILED` : '\nall passed');
process.exit(fails ? 1 : 0);
