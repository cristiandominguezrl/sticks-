// Checks the short links, the tap count and the launch page's numbers (go.js): node fleet/test/go.test.mjs
import worker from '../worker.js';
import { dayOf, go, launch } from '../go.js';
import { database } from './d1.mjs';

let fails = 0;
const expect = (ok, what) => { console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); if (!ok) fails++; };
const PHONE = 'Mozilla/5.0 (iPhone; CPU iPhone OS 26_1 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/26.1 Mobile/15E148 Safari/604.1';
const env = { DB: database(), APPLE_PROVIDER: '123', PAGE_HOST: 'dashboard.sticks.party' };
const ask = (path, { ua = PHONE, method = 'GET', headers = {}, body } = {}) => worker.fetch(new Request(`https://sticks.party${path}`, { method, body, headers: { 'user-agent': ua, ...headers } }), env, {});
const rows = () => env.DB.sql('SELECT day, place, kind, n FROM go_days ORDER BY place, kind');
const n = (place, kind) => rows().find((r) => r.place === place && r.kind === kind)?.n || 0;

let r = await ask('/go/threads');
expect(r.status === 302 && r.headers.get('location') === 'https://sticks.party/?from=threads', 'a short link leads to the home page and says which one it was');
expect(n('threads', 'home') === 1 && rows()[0].day === dayOf(Date.now()) && Object.keys(rows()[0]).join() === 'day,place,kind,n', 'it is counted: day, place, kind and how many, nothing else');
expect(!r.headers.get('set-cookie'), 'no cookie is set');
await ask('/go/Threads/');
expect(n('threads', 'home') === 2, 'capitals and a last slash are the same link');
r = await ask('/go/threads/app');
expect(r.headers.get('location') === 'https://apps.apple.com/us/app/sticks-party/id6851363504?pt=123&ct=threads&mt=8' && n('threads', 'store') === 1, '/app goes to the App Store with Apple\'s campaign name');
for (const ua of ['facebookexternalhit/1.1', 'Mozilla/5.0 (compatible; Googlebot/2.1)', 'WhatsApp/2.23', 'curl/8.7.1', '']) await ask('/go/threads', { ua });
await ask('/go/threads', { method: 'HEAD' });
await ask('/go/threads', { headers: { 'sec-purpose': 'prefetch' } });
expect(n('threads', 'home') === 2, 'previews, crawlers, scripts and prefetches are sent on but not counted');
r = await ask('/go/nowhere');
expect(r.headers.get('location') === 'https://sticks.party/' && rows().every((x) => x.place !== 'nowhere'), 'an unknown link still leads home, uncounted');
r = await go(new Request('https://sticks.party/go/threads', { headers: { 'user-agent': PHONE } }), { DB: { prepare() { throw new Error('down'); } } }, new URL('https://sticks.party/go/threads'));
expect(r.status === 302, 'the link works with the database down');

const site = { origin: 'https://sticks.party' };
r = await ask('/go/tap', { method: 'POST', body: 'threads', headers: site });
expect(r.status === 204 && n('threads', 'tap') === 1, 'a tap counts for the link the visit came by');
await ask('/go/tap', { method: 'POST', body: '', headers: site });
await ask('/go/tap', { method: 'POST', body: 'made-up', headers: site });
expect(n('site', 'tap') === 2, 'without a known link it counts for the site');
r = await ask('/go/tap', { method: 'POST', body: 'threads', headers: { origin: 'https://elsewhere.example' } });
expect(r.status === 403 && n('threads', 'tap') === 1, 'another site cannot add taps');
expect((await ask('/go/tap', { method: 'POST', body: 'x'.repeat(100), headers: site })).status === 413, 'a long body is turned away');

const at = 'https://dashboard.sticks.party/api/launch';
const post = (label, origin = 'https://dashboard.sticks.party') => launch(new Request(at, { method: 'POST', headers: { origin }, body: JSON.stringify({ label }) }), env, new URL(at));
r = await (await post('  Café Tacuba flyer ')).json();
expect(r.ok && r.place === 'cafe-tacuba-flyer', 'a new place gets a link made from its name');
expect((await post('Threads')).status === 409 && (await post('tap')).status === 400 && (await post('!')).status === 400, 'a taken, reserved or empty name is refused');
expect((await post('Reddit', 'https://elsewhere.example')).status === 403, 'only the page itself can add one');
expect((await worker.fetch(new Request(at), env, {})).status === 403, 'nobody reads the numbers without signing in');

const get = async (more, fetcher) => (await launch(new Request(at), { ...env, ...more }, new URL(at), fetcher)).json();
let d = await get({});
expect(d.visits.state === 'off' && d.accounts.state === 'off' && d.counted.length === 4, 'without keys the links are there and the rest says it needs one');
let sent;
const keys = { CF_ACCOUNT: 'a'.repeat(32), CF_ANALYTICS_TOKEN: 't', ACCOUNTS_COUNT_KEY: 'k', ACCOUNTS_URL: 'https://accounts.example', ACCOUNTS_KEY: 'p' };
const answers = async (url, o) => {
  if (url.includes('graphql')) { sent = JSON.parse(o.body).query; return Response.json({ data: { viewer: { accounts: [{ hours: [{ count: 3, sum: { visits: 2 }, dimensions: { hour: '2026-12-31T07:00:00Z' } }, { count: 1, sum: { visits: 1 }, dimensions: { hour: '2026-12-31T08:00:00Z' } }], sources: [], pages: [], countries: [] }] } } }); }
  return Response.json([{ day: '2026-12-26', n: 1 }]);
};
const since = new Date(Date.now() - 86400e3).toISOString();
d = await get({ ...keys, COUNT_SINCE: since }, answers);
expect(d.visits.days.length === 2 && d.visits.days[0].day === '2026-12-30' && d.visits.days[0].views === 3, 'visits are put on Pacific days');
expect(sent.includes(`${since.slice(0, 19)}Z`) && sent.includes('requestHost: "sticks.party"') && sent.includes('bot: 0'), 'only sticks.party, no bots, and nothing from before our tests were kept out');
expect(d.accounts.days[0].n === 1, 'accounts come as counts');
const quiet = console.error; console.error = () => {};
d = await get(keys, async () => new Response('{"errors":[{"message":"no"}]}', { status: 400 }));
console.error = quiet;
expect(d.visits.state === 'failed' && d.accounts.state === 'failed' && d.counted.length === 4, 'a service that fails leaves the rest standing');

// Apple's daily reports
const pair = await crypto.subtle.generateKey({ name: 'ECDSA', namedCurve: 'P-256' }, true, ['sign', 'verify']);
const p8 = `-----BEGIN PRIVATE KEY-----\n${Buffer.from(await crypto.subtle.exportKey('pkcs8', pair.privateKey)).toString('base64').replace(/(.{64})/g, '$1\n')}\n-----END PRIVATE KEY-----\n`;
const ago = (x) => new Date(Date.parse(`${dayOf(Date.now())}T12:00:00Z`) - x * 86400e3).toISOString().slice(0, 10);
const apple = { APPLE_KEY: p8, APPLE_KEY_ID: 'KEY', APPLE_ISSUER: 'issuer', APPLE_VENDOR: '9', APPLE_SINCE: ago(6) };
const line = (id, type, units) => ['APPLE', type, units, id].join('\t');
const table = ['Provider\tProduct Type Identifier\tUnits\tApple Identifier', line('6851363504', '1', 2), line('6851363504', '1F', 3), line('6851363504', '3F', 5), line('6851363504', '7F', 9), line('42', '1', 7)].join('\n');
let asked = [], good = true;
const reports = async (url, o) => {
  const u = new URL(url), day = u.searchParams.get('filter[reportDate]'), [h, c, s] = o.headers.authorization.slice(7).split('.');
  asked.push(day);
  good &&= u.searchParams.get('filter[vendorNumber]') === '9' && await crypto.subtle.verify({ name: 'ECDSA', hash: 'SHA-256' }, pair.publicKey, Buffer.from(s, 'base64url'), new TextEncoder().encode(`${h}.${c}`));
  const claims = JSON.parse(Buffer.from(c, 'base64url')); good &&= claims.aud === 'appstoreconnect-v1' && claims.exp - claims.iat < 1200;
  return day === ago(2) ? new Response(new Blob([table]).stream().pipeThrough(new CompressionStream('gzip'))) : new Response('{}', { status: 404 });
};
expect((await get({})).downloads.state === 'off', 'without a key the downloads say they need one');
d = (await get(apple, reports)).downloads;
expect(good && asked.length === 6, 'every day since the app came out is asked for, signed with the key');
expect(d.all === 5 && d.through === ago(2), 'only first downloads of this app count, and the page knows how far Apple is');
expect(!env.DB.sql('SELECT day FROM app_days').some((x) => [ago(1), ago(3)].includes(x.day)) && env.DB.sql('SELECT n FROM app_days WHERE n = 0').length === 3, 'a late report stays open for four days before it counts as none');
asked = []; await get(apple, reports);
expect(asked.sort().join() === [ago(3), ago(1)].join(), 'a day that is known is not asked for again');
env.DB.sql('DELETE FROM app_days'); console.error = () => {};
d = (await get(apple, async () => new Response('{}', { status: 401 }))).downloads;
expect(d.state === 'failed' && !env.DB.sql('SELECT day FROM app_days').length, 'a refused key is no answer, never a zero');
console.error = quiet;

console.log(fails ? `${fails} failed` : 'all good');
process.exit(fails ? 1 : 0);
