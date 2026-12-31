// The short links given out in each place Sticks! is shared, and the count of them.
//
//   https://sticks.party/go/<place>       the home page
//   https://sticks.party/go/<place>/app   straight to the App Store
//   POST https://sticks.party/go/tap      a tap on the site's App Store button (the site's js/count.js)
//
// Kept: how many, per day, place and kind. Nothing about who: no address, no browser, no cookie.
// The places are in the table go_places, and are added on the dashboard's launch page.

import { downloads } from './apple.js';
import { bodyUpTo, json } from './wire.js';

const HOME = 'https://sticks.party/', STORE = 'https://apps.apple.com/us/app/sticks-party/id6851363504';
export const PLACE = /^[a-z0-9-]{2,24}$/;
const TAKEN = ['tap', 'app', 'site', 'link'];              // names with a meaning of their own
// programs that fetch a link to draw its preview, search engines, and scripts: sent on, not counted
const PROGRAM = /bot\b|crawl|spider|slurp|preview|facebookexternalhit|facebot|meta-external|whatsapp|telegram|slack|discord|embedly|curl|wget|python|node|axios|okhttp|go-http|headless|playwright|lighthouse/i;

// The day where Sticks! lives, so a day here is a day there.
const days = new Intl.DateTimeFormat('en-CA', { timeZone: 'America/Los_Angeles', year: 'numeric', month: '2-digit', day: '2-digit' });
export const dayOf = (ms) => days.format(new Date(ms));

const add = (env, place, kind) => env.DB.prepare('INSERT INTO go_days (day, place, kind, n) VALUES (?, ?, ?, 1) ON CONFLICT (day, place, kind) DO UPDATE SET n = n + 1')
  .bind(dayOf(Date.now()), place, kind).run();
const known = async (env, place) => !!(await env.DB.prepare('SELECT 1 AS y FROM go_places WHERE place = ?').bind(place).first());

export function storeLink(env, place) {
  const to = new URL(STORE);
  // Apple's campaign names: its number for this developer account, and the place
  if (/^\d{1,12}$/.test(env.APPLE_PROVIDER || '')) { to.searchParams.set('pt', env.APPLE_PROVIDER); to.searchParams.set('ct', place); to.searchParams.set('mt', '8'); }
  return to.toString();
}

const send = (to) => new Response(null, { status: 302, headers: { location: to, 'cache-control': 'no-store', 'x-robots-tag': 'noindex' } });

export async function go(request, env, url) {
  if (url.pathname === '/go/tap') {
    if (request.method !== 'POST') return json({ ok: false }, 405);
    if (request.headers.get('origin') !== 'https://sticks.party') return json({ ok: false }, 403);
    const body = await bodyUpTo(request, 64);
    if (!body) return json({ ok: false }, 413);
    const from = new TextDecoder().decode(body);
    await add(env, PLACE.test(from) && (await known(env, from)) ? from : 'site', 'tap');
    return new Response(null, { status: 204 });
  }
  if (request.method !== 'GET' && request.method !== 'HEAD') return json({ ok: false }, 405);
  const m = /^\/go\/([A-Za-z0-9-]+)(\/app)?\/?$/.exec(url.pathname), place = m ? m[1].toLowerCase() : '';
  let ours = false;
  try {
    ours = PLACE.test(place) && (await known(env, place));
    const early = /prefetch|prerender/i.test(request.headers.get('sec-purpose') || request.headers.get('purpose') || '');
    const ua = request.headers.get('user-agent') || '';
    if (ours && request.method === 'GET' && !early && ua && !PROGRAM.test(ua)) await add(env, place, m[2] ? 'store' : 'home');
  } catch (e) {
    console.error('go: not counted', e && e.message);        // the link must work whatever happens to the count
  }
  if (m && m[2]) return send(storeLink(env, ours ? place : 'link'));
  return send(ours ? `${HOME}?from=${place}` : HOME);
}

// ---------- the dashboard's launch page ----------

// Visits as Cloudflare Web Analytics has them. Needs CF_ACCOUNT and CF_ANALYTICS_TOKEN (a token that
// can only read analytics). Not before COUNT_SINCE: until then our own tests were in the numbers.
const RUM = 'rumPageloadEventsAdaptiveGroups';
const visitsQuery = (account, from, to) => {
  const filter = `filter: { datetime_geq: "${from}", datetime_leq: "${to}", requestHost: "sticks.party", bot: 0 }`;
  return `{ viewer { accounts(filter: { accountTag: "${account}" }) {
    hours: ${RUM}(limit: 5000, ${filter}) { count sum { visits } dimensions { hour: datetimeHour } }
    sources: ${RUM}(limit: 12, ${filter}, orderBy: [sum_visits_DESC]) { sum { visits } dimensions { name: refererHost } }
    pages: ${RUM}(limit: 12, ${filter}, orderBy: [count_DESC]) { count dimensions { name: requestPath } }
    countries: ${RUM}(limit: 12, ${filter}, orderBy: [sum_visits_DESC]) { sum { visits } dimensions { name: countryName } }
  } } }`;
};
async function visits(env, from, now, fetcher) {
  if (!env.CF_ANALYTICS_TOKEN || !/^[0-9a-f]{32}$/.test(env.CF_ACCOUNT || '')) return { state: 'off' };
  const since = Math.max(from, Math.floor(Date.parse(env.COUNT_SINCE || '') / 1000) || 0), iso = (s) => `${new Date(s * 1000).toISOString().slice(0, 19)}Z`;
  try {
    const r = await fetcher('https://api.cloudflare.com/client/v4/graphql', {
      method: 'POST', headers: { authorization: `Bearer ${env.CF_ANALYTICS_TOKEN}`, 'content-type': 'application/json' }, signal: AbortSignal.timeout(8000),
      body: JSON.stringify({ query: visitsQuery(env.CF_ACCOUNT, iso(Math.min(since, now - 1)), iso(now)) }),
    });
    const got = await r.json(), a = got?.data?.viewer?.accounts?.[0];
    if (!r.ok || got.errors?.length || !a) { console.error('launch: visits', r.status, JSON.stringify(got.errors || '').slice(0, 300)); return { state: 'failed' }; }
    const byDay = new Map();
    for (const g of a.hours) {
      const day = dayOf(Date.parse(g.dimensions.hour)), d = byDay.get(day) || { day, visits: 0, views: 0 };
      d.visits += g.sum.visits; d.views += g.count; byDay.set(day, d);
    }
    const list = (rows, n) => rows.map((g) => ({ name: g.dimensions.name || '', n: n(g) })).filter((x) => x.n > 0);
    return { state: 'on', since, days: [...byDay.values()], sources: list(a.sources, (g) => g.sum.visits), pages: list(a.pages, (g) => g.count), countries: list(a.countries, (g) => g.sum.visits) };
  } catch (e) {
    console.error('launch: visits', e && e.message);
    return { state: 'failed' };
  }
}

// How many accounts were made each day: the accounts service answers with counts only, and only to
// whoever has ACCOUNTS_COUNT_KEY (accounts-count.sql).
async function accounts(env, fetcher) {
  if (!env.ACCOUNTS_COUNT_KEY || !env.ACCOUNTS_URL) return { state: 'off' };
  try {
    const r = await fetcher(`${env.ACCOUNTS_URL}/rest/v1/rpc/launch_accounts`, {
      method: 'POST', headers: { apikey: env.ACCOUNTS_KEY, 'content-type': 'application/json' }, body: JSON.stringify({ key: env.ACCOUNTS_COUNT_KEY }), signal: AbortSignal.timeout(8000),
    });
    const rows = await r.json();
    if (!r.ok || !Array.isArray(rows)) { console.error('launch: accounts', r.status); return { state: 'failed' }; }
    return { state: 'on', days: rows.map((x) => ({ day: String(x.day), n: Number(x.n) })) };
  } catch (e) {
    console.error('launch: accounts', e && e.message);
    return { state: 'failed' };
  }
}

export async function launch(request, env, url, fetcher = fetch) {
  const db = env.DB;
  if (request.method === 'GET') {
    const now = Math.floor(Date.now() / 1000), asked = Number(url.searchParams.get('from'));
    const from = asked > now - 400 * 86400 && asked < now ? Math.floor(asked) : now - 7 * 86400;
    const [places, counted, seen, made, got] = await Promise.all([
      db.prepare('SELECT place, label FROM go_places ORDER BY label').all(),
      db.prepare('SELECT day, place, kind, n FROM go_days WHERE day >= ? ORDER BY day').bind(dayOf(from * 1000)).all(),
      visits(env, from, now, fetcher), accounts(env, fetcher), downloads(env, dayOf(now * 1000), dayOf(from * 1000), fetcher),
    ]);
    return json({ now, from, first: dayOf(from * 1000), today: dayOf(now * 1000), places: places.results, counted: counted.results, visits: seen, accounts: made, downloads: got });
  }
  if (request.method === 'POST') {
    // a new place to share in: its short link is made from its name
    if (request.headers.get('origin') !== url.origin) return json({ ok: false, error: 'origin' }, 403);
    let m;
    try { m = await request.json(); } catch { m = null; }
    const label = typeof m?.label === 'string' ? m.label.replace(/\s+/g, ' ').trim() : '';
    const place = label.toLowerCase().normalize('NFKD').replace(/[\u0300-\u036f]/g, '').replace(/[^a-z0-9]+/g, '-').replace(/^-+|-+$/g, '');
    if (!label || label.length > 40 || !PLACE.test(place) || TAKEN.includes(place)) return json({ ok: false, error: 'bad' }, 400);
    const r = await db.prepare('INSERT INTO go_places (place, label, since) VALUES (?, ?, ?) ON CONFLICT (place) DO NOTHING').bind(place, label, Math.floor(Date.now() / 1000)).run();
    return r.meta.changes ? json({ ok: true, place }) : json({ ok: false, error: 'taken' }, 409);
  }
  return json({ ok: false, error: 'method' }, 405);
}
