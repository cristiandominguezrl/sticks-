// Checks linking sticks to accounts (links.js) on this computer: node fleet/test/links.test.mjs
// The sticks, the people and the accounts service are made up.
import worker, { FLEET_COLS } from '../worker.js';
import { database } from './d1.mjs';

let fails = 0;
const expect = (ok, what) => { console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); if (!ok) fails++; };
const b64 = (bytes) => Buffer.from(bytes).toString('base64');
const b64url = (bytes) => Buffer.from(bytes).toString('base64url');
let clock = 1_800_000_000_000;
Date.now = () => clock;
const later = (seconds) => { clock += seconds * 1000; };
const now = () => Math.floor(clock / 1000);

// ---------- made-up sticks ----------
async function makeStick(id, slot = 3) {
  const pair = await crypto.subtle.generateKey({ name: 'ECDSA', namedCurve: 'P-256' }, true, ['sign', 'verify']);
  const raw = new Uint8Array(await crypto.subtle.exportKey('raw', pair.publicKey)).slice(1);
  return { id, slot, raw, key: b64(raw), priv: pair.privateKey, seq: 0, tickets: 0 };
}
const sign = async (stick, text) => new Uint8Array(await crypto.subtle.sign({ name: 'ECDSA', hash: 'SHA-256' }, stick.priv, new TextEncoder().encode(text)));
async function ticket(stick, { at = now(), n = ++stick.tickets } = {}) {
  const text = `L1.${stick.id}.${n}.${stick.slot}.${at}.${b64url(stick.raw)}`;
  return `${text}.${b64url(await sign(stick, text))}`;
}
const report = (stick) => ({
  v: 1, id: stick.id, seq: ++stick.seq, fw: '0.9.45', slot: stick.slot, group: 'main', leds: 597, channel: 'stable', release: true,
  up: 120, rssi: -60, heap: 81000, heapMin: 45000,
  log: { on: 1000, lit: 600, fx: 500, song: 60, game: 30, desk: 10, starts: { power: 3, restart: 1, crash: 0, brownout: 0, other: 0 }, last: 'power' },
});
async function fromStick(env, stick, path, message) {
  const body = JSON.stringify(message);
  const request = new Request(`http://sticks.party/fleet/${path}`, { method: 'POST', body, headers: { 'x-sticks-key': stick.key, 'x-sticks-sig': b64(await sign(stick, body)) } });
  Object.defineProperty(request, 'cf', { value: { city: 'Oakland', region: 'California', country: 'US', latitude: '37.8', longitude: '-122.3' } });
  const r = await worker.fetch(request, env);
  return { status: r.status, ...(await r.json()) };
}
const checkin = (env, stick) => fromStick(env, stick, 'checkin', report(stick));
const ask = (env, stick) => fromStick(env, stick, 'linked', { v: 1, id: stick.id, ask: 'linked' });

// ---------- made-up people, and the accounts service that knows them ----------
const person = (n, name, email) => ({ id: `00000000-0000-4000-8000-00000000000${n}`, token: `head.person${n}.sig`, name, email });
const ana = person(1, 'Ana', 'ana@example.com'), ben = person(2, 'Ben', 'ben@example.com');
const chosen = {};                  // names picked on the account page
let down = false;
globalThis.fetch = async (url, { headers = {} } = {}) => {
  url = String(url);
  if (url.startsWith('https://team.cloudflareaccess.com')) return new Response(JSON.stringify({ keys: [jwk] }));
  if (!url.startsWith('https://accounts.test/') || headers.apikey !== 'public-key') throw new Error(`asked for ${url}`);
  if (down) return new Response('', { status: 500 });
  const who = [ana, ben].find((p) => headers.authorization === `Bearer ${p.token}`);
  if (!who) return new Response('{}', { status: 401 });
  if (url.endsWith('/auth/v1/user')) return new Response(JSON.stringify({ id: who.id, email: who.email, user_metadata: { full_name: `${who.name} Google` } }));
  return new Response(JSON.stringify([{ display_name: chosen[who.id] || null }]));
};
async function as(env, who, what, body, { origin = 'https://sticks.party', method } = {}) {
  const headers = { 'content-type': 'application/json' };
  if (who) headers.authorization = `Bearer ${who.token}`;
  if (origin) headers.origin = origin;
  const verb = method || (what === 'mine' ? 'GET' : 'POST');
  const r = await worker.fetch(new Request(`https://sticks.party/fleet/${what}`, { method: verb, headers, body: verb === 'POST' ? JSON.stringify(body || {}) : undefined }), env);
  const text = await r.text();
  return { status: r.status, cors: r.headers.get('access-control-allow-origin'), ...(text ? JSON.parse(text) : {}) };
}

// ---------- the dashboard, as its owner sees it ----------
const { privateKey, publicKey } = await crypto.subtle.generateKey({ name: 'RSASSA-PKCS1-v1_5', modulusLength: 2048, publicExponent: new Uint8Array([1, 0, 1]), hash: 'SHA-256' }, true, ['sign', 'verify']);
const jwk = { ...(await crypto.subtle.exportKey('jwk', publicKey)), kid: 'k1' };
async function dashboard(env, path = '/api/fleet', body) {
  const part = (v) => b64url(Buffer.from(JSON.stringify(v)));
  const start = `${part({ alg: 'RS256', kid: 'k1' })}.${part({ iss: 'https://team.cloudflareaccess.com', aud: ['aud'], exp: now() + 600 })}`;
  const token = `${start}.${b64url(await crypto.subtle.sign('RSASSA-PKCS1-v1_5', privateKey, new TextEncoder().encode(start)))}`;
  const r = await worker.fetch(new Request(`https://dashboard.sticks.party${path}`, { method: body ? 'POST' : 'GET', headers: { 'cf-access-jwt-assertion': token, origin: 'https://dashboard.sticks.party' }, body: body && JSON.stringify(body) }), env);
  const answer = await r.json();
  return answer.sticks ? answer.sticks.rows.map((row) => Object.fromEntries(FLEET_COLS.map((c, i) => [c, row[i]]))) : answer;
}
const setup = () => ({ DB: database(), PAGE_HOST: 'dashboard.sticks.party', ACCESS_TEAM: 'team', ACCESS_AUD: 'aud', ACCOUNTS_URL: 'https://accounts.test', ACCOUNTS_KEY: 'public-key' });
const count = (env, table) => env.DB.sql(`SELECT COUNT(*) AS n FROM ${table}`)[0].n;

// ---------- linking, sharing, unlinking ----------
{
  const env = setup(), s = await makeStick('f1ee70000003');
  expect((await as(env, ana, 'mine')).sticks.length === 0, 'someone new has no sticks');
  let r = await ask(env, s);
  expect(r.ok && r.linked === false && r.share === false && count(env, 'sticks') === 0, 'a stick asks before it is linked: no, and nothing is kept');

  const first = await ticket(s);
  r = await as(env, ana, 'link', { tickets: [first], share: true });
  expect(r.ok && r.results[0].ok && r.sticks.length === 1 && r.sticks[0].id === s.id && r.sticks[0].number === 3 && r.sticks[0].share && r.sticks[0].lastSeen === null, 'a ticket links the stick, sharing');
  r = await ask(env, s);
  expect(r.linked === true && r.share === true && r.next === 1800, 'the stick hears that it may report');
  r = await checkin(env, s);
  expect(r.status === 200 && r.ok && r.share === undefined, 'and its check-in is taken');
  expect(count(env, 'alerts') === 0, "someone else's stick sends no note to the builder's phone");
  r = await as(env, ana, 'mine');
  expect(r.sticks[0].on && r.sticks[0].litSeconds === 600 && r.sticks[0].firmware === '0.9.45', 'its owner sees it on');
  let row = (await dashboard(env))[0];
  expect(row.owner === 'Ana Google' && row.owner_email === 'ana@example.com' && row.linked_at === now() && row.shares === 1 && row.city === 'Oakland' && row.confirmed === 0, 'the dashboard shows whose it is and what it reports');
  chosen[ana.id] = 'Ana Banana';
  await as(env, ana, 'mine');
  expect((await dashboard(env))[0].owner === 'Ana Banana', 'under the name they picked, once they used their account');
  later(60);
  expect((await checkin(env, s)).status === 200, 'a linked stick is not held to the long wait of an unknown one');

  // the same ticket, and somebody else's hands on it
  r = await as(env, ana, 'link', { tickets: [first], share: true });
  expect(r.ok && r.sticks.length === 1 && r.results[0].share === true, 'the page sent twice does no harm');
  r = await as(env, ben, 'link', { tickets: [first], share: true });
  expect(!r.ok && r.results[0].error === 'taken' && r.sticks.length === 0, 'the ticket is no good to anybody else');
  r = await as(env, ben, 'link', { tickets: [await ticket(s)], share: true });
  expect(r.results[0].error === 'taken', 'nor is a fresh one, while the stick is linked');
  expect((await as(env, ben, 'unlink', { id: s.id })).status === 404 && (await as(env, ben, 'share', { id: s.id, share: false })).status === 404, "nobody can change another's stick");

  // sharing off
  later(1800);
  r = await as(env, ana, 'share', { id: s.id, share: false });
  expect(r.ok && r.sticks[0].share === false && r.sticks[0].lastSeen === null && r.sticks[0].number === 3, 'sharing goes off, the stick stays linked');
  expect(count(env, 'checkins') === 0 && count(env, 'events') === 0, 'and what it had reported is erased');
  r = await checkin(env, s);
  expect(r.status === 200 && r.ok && r.linked === true && r.share === false && r.next === 86400 && count(env, 'checkins') === 0, 'its next check-in is told to stop, and not kept');
  row = (await dashboard(env))[0];
  expect(row.owner === 'Ana Banana' && row.shares === 0 && row.last_seen === null && row.city === null && row.fw === null, 'the dashboard shows the owner and nothing else');
  await as(env, ana, 'share', { id: s.id, share: true });
  expect((await ask(env, s)).share === true && (await checkin(env, s)).status === 200 && (await dashboard(env))[0].checkins === 1, 'sharing on again: it reports from now on');

  // unlinked
  r = await as(env, ana, 'unlink', { id: s.id });
  expect(r.ok && r.sticks.length === 0, 'unlinked');
  expect(['sticks', 'checkins', 'events', 'people'].every((t) => count(env, t) === 0), 'nothing about the stick or the person is left');
  expect(!Object.values(env.DB.sql('SELECT * FROM links')[0]).some((v) => String(v).includes('ana') || v === ana.id), 'its line names nobody');
  later(1800);
  r = await checkin(env, s);
  expect(r.ok && r.linked === false && r.share === false && count(env, 'sticks') === 0 && (await dashboard(env)).length === 0, 'the stick is told to stop, and does not come back as a new one');
  r = await as(env, ana, 'link', { tickets: [first], share: true });
  expect(r.results[0].error === 'used' || r.results[0].error === 'old', 'the old ticket stays used');
  r = await as(env, ben, 'link', { tickets: [await ticket(s)], share: false });
  expect(r.ok && r.sticks[0].share === false && (await ask(env, s)).linked === true && (await ask(env, s)).share === false, 'and the stick can go to somebody else, who does not share');
}

// ---------- tickets that are not good ----------
{
  const env = setup(), s = await makeStick('f1ee70000004'), good = await ticket(s);
  const bad = async (t) => (await as(env, ana, 'link', { tickets: [t], share: true })).results?.[0].error;
  expect(await bad(good.replace(s.id, 'f1ee70000005')) === 'bad', 'a ticket changed to another stick');
  expect(await bad(good.slice(0, -5) + 'AAAAA') === 'bad' && await bad('hello') === 'bad' && await bad(7) === 'bad', 'a signature that is not right, and things that are no tickets');
  expect(await bad(await ticket(s, { at: now() - 3700 })) === 'old' && await bad(await ticket(s, { at: now() + 3600 })) === 'old', 'one from over an hour ago, or from the future');
  expect(await bad(await ticket(s, { at: 0 })) === undefined, 'one from a stick that does not know the time is good');
  await as(env, ana, 'unlink', { id: s.id });
  expect(await bad(await ticket(s, { at: 0, n: s.tickets })) === 'used' && await bad(await ticket(s, { at: 0, n: 1 })) === 'used', 'but only once');
  const own = JSON.stringify({ v: 1, id: s.id, ask: 'linked' });
  const r = await worker.fetch(new Request('http://sticks.party/fleet/linked', { method: 'POST', body: own, headers: { 'x-sticks-key': s.key, 'x-sticks-sig': b64(await sign(await makeStick(s.id), own)) } }), env);
  expect(r.status === 401, "a question signed by something else gets no answer");
  const many = await Promise.all(['a', 'b', 'c'].map(async (x) => ticket(await makeStick(`f1ee7000000${x}`))));
  const all = await as(env, ana, 'link', { tickets: [...many, 'nonsense'], share: true });
  expect(!all.ok && all.results.filter((x) => x.ok).length === 3 && all.sticks.length === 3, 'several at once: the good ones are linked, the bad one is named');
}

// ---------- a ticket sent again by the person it linked ----------
{
  const env = setup(), s = await makeStick('f1ee70000005'), t = await ticket(s);
  const again = async (share, one = t) => { const r = await as(env, ana, 'link', { tickets: [one], share }); return r.ok && [r.results[0].share, r.sticks[0].share].join(); };
  await as(env, ana, 'link', { tickets: [t], share: true });
  await checkin(env, s);
  expect(await again(false) === 'false,false' && count(env, 'checkins') === 0, 'it can turn sharing off, which erases what was reported');
  expect(await again(true) === 'false,false' && (await ask(env, s)).share === false, 'it cannot turn sharing on again');
  expect(await again(true, await ticket(s)) === 'true,true', 'a new ticket can');
  await as(env, ana, 'unlink', { id: s.id });
  const last = await ticket(s, { n: s.tickets });
  expect((await as(env, ana, 'link', { tickets: [last], share: true })).results[0].error === 'used', 'and once unlinked, the used ticket links nothing');
}

// ---------- two people at once ----------
{
  const env = setup(), s = await makeStick('f1ee70000006');
  const [a, b] = await Promise.all([as(env, ana, 'link', { tickets: [await ticket(s)], share: true }), as(env, ben, 'link', { tickets: [await ticket(s)], share: true })]);
  expect(a.ok !== b.ok && count(env, 'links') === 1, 'two people link one stick at the same moment: one gets it');
}

// ---------- a wiped stick, and one that pretends ----------
{
  const env = setup(), s = await makeStick('f1ee70000007');
  s.tickets = 40;
  await as(env, ana, 'link', { tickets: [await ticket(s)], share: true });
  await checkin(env, s);
  const wiped = await makeStick(s.id);
  expect((await as(env, ben, 'link', { tickets: [await ticket(wiped)], share: true })).results[0].error === 'taken', 'another key does not take a linked stick');
  later(1800);
  expect((await checkin(env, wiped)).status === 403, 'nor does it report as that stick');
  expect((await as(env, ana, 'link', { tickets: [await ticket(wiped)], share: true })).ok && (await checkin(env, wiped)).status === 200, 'its owner links it again after a wipe, and it reports with its new key');

  // one the builder knows, linked to nobody
  const known = await makeStick('f1ee70000008');
  await checkin(env, known);
  const fake = await makeStick(known.id);
  expect((await as(env, ben, 'link', { tickets: [await ticket(fake)], share: true })).results[0].error === 'key', 'a known stick under another key is not linked');
  expect((await dashboard(env)).find((x) => x.id === known.id).conflict_at === now(), 'and the dashboard asks about it');
}

// ---------- a stick from the builder's own inventory ----------
{
  const env = setup(), s = await makeStick('f1ee70000009');
  env.DB.exec(`INSERT INTO sticks (id, confirmed, number, name, keeper) VALUES ('${s.id}', 1, '09', 'Porch', 'Ana')`);
  await as(env, ana, 'link', { tickets: [await ticket(s)], share: true });
  await checkin(env, s);
  const named = async (who) => (await as(env, who, 'mine')).sticks.map((x) => x.name).join();
  expect(await named(ana) === 'Porch' && (await as(env, ben, 'mine')).sticks.length === 0, 'its owner sees the name it has in the inventory, and nobody else does');
  expect((await dashboard(env, `/api/stick/${s.id}`, { action: 'edit', name: 'Wood 02' })).ok && await named(ana) === 'Wood 02', 'a new name there shows at once');
  expect(!JSON.stringify((await as(env, ana, 'mine')).sticks).includes('keeper'), 'and nothing else the builder wrote is given out');
  await dashboard(env, `/api/stick/${s.id}`, { action: 'edit', name: 'Porch' });
  const other = await makeStick('f1ee7000000f');
  await as(env, ben, 'link', { tickets: [await ticket(other)], share: true });
  expect((await as(env, ben, 'mine')).sticks[0].name === null, 'a stick that is not in the inventory has no name');
  await as(env, ben, 'unlink', { id: other.id });
  let r = await dashboard(env, `/api/stick/${s.id}`, { action: 'unlink' });
  const row = (await dashboard(env))[0];
  expect(r.ok && row.owner === null && row.name === 'Porch' && row.number === '09' && row.keeper === 'Ana', 'the builder unlinks it: it keeps its place in the inventory');
  expect([row.lit_s, row.on_s, row.fw, row.heap, row.city, row.last_seen, row.first_seen].every((v) => v === null) && row.checkins === 0, 'and none of what it reported');
  expect(['people', 'checkins', 'alerts'].every((t) => count(env, t) === 0) && env.DB.sql('SELECT kind FROM events').map((e) => e.kind).join() === 'unlinked', 'nothing but the unlinking is left in its story');
  expect(env.DB.sql('SELECT SUM(on_s) AS n FROM hours')[0].n > 0, 'the hours it added to the totals stay');
  r = await dashboard(env, `/api/stick/${s.id}`, { action: 'unlink' });
  expect(r.ok === false && r.error === 'notLinked', 'there is nothing to unlink twice');
}

// ---------- deleting an account ----------
{
  const env = setup(), a = await makeStick('f1ee7000000a'), b = await makeStick('f1ee7000000b'), c = await makeStick('f1ee7000000c');
  await as(env, ana, 'link', { tickets: [await ticket(a), await ticket(b)], share: true });
  await as(env, ben, 'link', { tickets: [await ticket(c)], share: true });
  for (const s of [a, b, c]) await checkin(env, s);
  const r = await as(env, ana, 'forget-me', {}, { origin: null });
  expect(r.ok && count(env, 'people') === 1 && count(env, 'sticks') === 1 && count(env, 'checkins') === 1, 'an account goes with all its sticks and their reports; others stay');
  expect((await as(env, ana, 'forget-me')).ok, 'asking again is fine');
  // the function that deletes an account asks from a server, which sends no Origin, and for everybody
  const never = await as(setup(), ana, 'forget-me', {}, { origin: null });
  expect(never.status === 200 && never.ok === true, 'someone who never linked a stick is forgotten just the same, with no Origin');
}

// ---------- whose it is, for the stick (phones afar go with their owner) ----------
{
  const env = setup(), s = await makeStick('f1ee70000010'), o = await makeStick('f1ee70000011');
  expect(!('owner' in await ask(env, s)) && !('owner' in await checkin(env, s)), 'a stick nobody linked hears of no owner');
  await as(env, ana, 'link', { tickets: [await ticket(s), await ticket(o)], share: true });
  const one = (await ask(env, s)).owner, said = await fromStick(env, s, 'checkin', report(s));
  expect(/^[0-9a-f]{16}$/.test(one) && (said.owner === one || said.error === 'soon'), 'a linked one hears a name for its owner');
  expect(!JSON.stringify([one]).includes(ana.id.slice(0, 8)) && one !== (await ask(env, o)).owner, 'which says nothing about them, and is another one on their next stick');
  await as(env, ana, 'link', { tickets: [await ticket(s)], share: true });
  expect((await ask(env, s)).owner === one, 'linking it again changes nothing');
  await as(env, ana, 'unlink', { id: s.id });
  expect(!('owner' in await ask(env, s)), 'unlinked: no owner');
  await as(env, ben, 'link', { tickets: [await ticket(s)], share: true });
  const two = (await ask(env, s)).owner;
  expect(/^[0-9a-f]{16}$/.test(two) && two !== one, 'and somebody else is somebody else');
  // a phone afar is let in with its own ticket, once that one was used
  const used = (await ask(env, s)).ticket, unused = await ticket(s), number = (t) => Number(t.split('.')[2]);
  expect(used > 0 && number(unused) > used && (await ask(env, s)).ticket === used, 'the stick hears which ticket linked it, not one that was only given out');
  expect((await as(env, ana, 'link', { tickets: [unused], share: true })).status !== 500 && (await ask(env, s)).ticket === used && (await ask(env, s)).owner === two, 'nor one that somebody else tried to use');
  const again = await ticket(s);
  await as(env, ben, 'link', { tickets: [again], share: true });
  expect((await ask(env, s)).ticket === number(again), 'its owner linking it once more is heard with the new ticket');
}

// ---------- who may ask ----------
{
  const env = setup();
  expect((await as(env, null, 'mine')).status === 401 && (await as(env, { token: 'head.nobody.sig' }, 'mine')).status === 401 && (await as(env, { token: 'nonsense' }, 'mine')).status === 401, 'nothing without a good sign-in');
  const other = await as(env, ana, 'mine', null, { origin: 'https://example.com' });
  expect(other.status === 403 && other.cors === null, 'nor from another site');
  const app = await as(env, ana, 'mine', null, { origin: 'sticks://app' });
  expect(app.status === 200 && app.cors === 'sticks://app', 'the iPhone app may');
  // everything the website can do, from the app's own code (no Origin) and from the page inside it
  for (const [origin, id] of [[null, 'f1ee7000000d'], ['sticks://app', 'f1ee7000000e']]) {
    const s = await makeStick(id), from = { origin }, has = (r) => r.sticks.find((x) => x.id === id);
    const linked = await as(env, ana, 'link', { tickets: [await ticket(s)], share: false }, from), shared = await as(env, ana, 'share', { id, share: true }, from);
    const onSite = has(await as(env, ana, 'mine')), gone = await as(env, ana, 'unlink', { id }, from);
    expect(linked.ok && has(linked).share === false && has(shared).share && onSite.share && gone.ok && !has(gone) && !has(await as(env, ana, 'mine')), `list, link, share and unlink ${origin ? "from the app's page" : "from the app's own code"}, and the website shows the same`);
  }
  const pre = await as(env, null, 'link', null, { method: 'OPTIONS', origin: 'https://www.sticks.party' });
  expect(pre.status === 204 && pre.cors === 'https://www.sticks.party', 'and the browser is told so before it asks');
  expect((await as(env, ana, 'link', { tickets: [], share: true })).status === 400 && (await as(env, ana, 'link', { tickets: ['x'] })).status === 400 && (await as(env, ana, 'share', { id: 'x', share: true })).status === 400, 'half a question is no question');
  expect((await as(env, ana, 'mine', {}, { method: 'POST' })).status === 405, 'mine is only read');
  down = true;
  expect((await as(env, ana, 'mine')).status === 503, 'accounts not answering is said as such, not as signed out');
  down = false;
  expect((await as({ ...env, ACCOUNTS_URL: '' }, ana, 'mine')).status === 503, 'and not set up means shut');
}

console.log(fails ? `\n${fails} FAILED` : '\nall passed');
process.exit(fails ? 1 : 0);
