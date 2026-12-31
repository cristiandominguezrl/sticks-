// The Sticks! fleet: where sticks check in, and the private page that shows them.
//
//   POST http://sticks.party/fleet/checkin    a stick's check-in (firmware/src/fleet.h)
//   https://sticks.party/fleet/mine, link ...  people and the sticks linked to their accounts (links.js)
//   https://sticks.party/go/<place>            the short links, counted by day (go.js)
//   https://dashboard.sticks.party/           the dashboard and its API, behind Cloudflare Access
//   https://fleet.sticks.party/               its first address, which forwards there
//
// A check-in comes over plain HTTP (the sticks have no TLS), so anyone on the way can read it;
// nothing personal is in one. What they cannot do is fake one: each stick signs its check-ins with
// its own key (ECDSA P-256 over the body). The first key seen for a stick is remembered, and a
// check-in signed with any other key is refused and flagged on the fleet page. Each check-in
// carries the next number, so an old one sent again is refused too.
//
// The page is a dashboard, drawn for a fleet of a thousand as well as a dozen: the list of sticks
// comes as rows of plain values, history comes from hourly totals that each check-in adds to, and
// only one stick's own page reads single check-ins.
//
// Each check-in also adds to its firmware version's day (how many powered hours went by without a
// restart nobody asked for), and when it tells of trouble (a crash, a power dip, a version that did
// not stay up, memory running low, a second key) a note goes to the owner's phone through ntfy.
//
// There are no secrets in this file or its settings. The data is in D1 (schema.sql).

import { bodyUpTo, fromBase64, json, signedBy } from './wire.js';
import { linked, mayReport, people, unlink } from './links.js';
import { go, launch } from './go.js';

export { signedBy };
export const NEXT_S = 1800;          // how long a stick is asked to wait before its next check-in (NEXT_S in the settings changes it)
const MAX_BODY = 1024;               // a check-in is about 500 bytes
const MIN_GAP_S = 45;                // one stick, two check-ins closer than this: the second waits
const NEW_GAP_S = 1200;              // ... and for a stick nobody has confirmed, this much longer
const MAX_NEW = 50;                  // sticks nobody has confirmed yet; more are turned away
const KEEP_DAYS = 400;               // how long single check-ins are kept (the totals stay for ever)
export const LOW_HEAP = 20000;       // a stick whose free memory has been below this is low on memory (bytes)
const ALERT_GAP_S = 6 * 3600;        // one stick, one kind of trouble: at most one note to the phone in this time
const ALERT_KEEP_S = 12 * 3600;      // a note the phone service did not take is tried again for this long

const PEOPLE = new Set(['mine', 'link', 'share', 'unlink', 'forget-me'].map((p) => `/fleet/${p}`));

export default {
  async fetch(request, env, ctx) {
    const url = new URL(request.url);
    try {
      if (url.pathname === '/fleet/checkin') return await checkin(request, env, ctx);
      if (url.pathname === '/fleet/linked') return await linked(request, env, every(env));
      if (PEOPLE.has(url.pathname)) return await people(request, env, url, every(env));
      if (url.pathname.startsWith('/go/') && url.hostname === 'sticks.party') return await go(request, env, url);
      if (env.PAGE_HOST && url.hostname === env.PAGE_HOST) return await page(request, env, url);
      // an address the page used to have: the same path on the one it has now
      if (env.PAGE_HOST && String(env.OLD_HOSTS || '').split(',').includes(url.hostname)) return Response.redirect(`https://${env.PAGE_HOST}${url.pathname}${url.search}`, 308);
    } catch (e) {
      console.error(e && e.stack ? e.stack : e);
      return json({ ok: false, error: 'server' }, 500);
    }
    return new Response('Not found', { status: 404 });
  },
};

// ---------- a stick checks in ----------

const whole = (v, min, max) => Number.isInteger(v) && v >= min && v <= max;
const U32 = 0xffffffff;
const WEAR = [['full', 3], ['zones', 8], ['levels', 5]];
const START_NAMES = ['power', 'restart', 'crash', 'brownout', 'other'];

// Takes a check-in's JSON apart. Returns null unless every field is there and makes sense: a
// check-in is written by the firmware, never by hand, so anything odd is not from a stick.
export function readCheckin(text) {
  let m;
  try { m = JSON.parse(text); } catch { return null; }
  if (!m || typeof m !== 'object' || m.v !== 1) return null;
  const l = m.log, s = l && l.starts;
  if (!l || typeof l !== 'object' || !s || typeof s !== 'object') return null;
  const ok =
    typeof m.id === 'string' && /^[0-9a-f]{12}$/.test(m.id) &&
    whole(m.seq, 1, U32) &&
    typeof m.fw === 'string' && /^[0-9A-Za-z.+_-]{1,23}$/.test(m.fw) &&
    whole(m.slot, 0, 255) &&
    typeof m.group === 'string' && /^[0-9a-z]{1,8}$/.test(m.group) &&
    whole(m.leds, 0, 65535) &&
    typeof m.channel === 'string' && /^[a-z]{0,12}$/.test(m.channel) &&
    typeof m.release === 'boolean' &&
    (m.rolledBack === undefined || (typeof m.rolledBack === 'string' && /^[0-9A-Za-z.+_-]{1,23}$/.test(m.rolledBack))) &&
    whole(m.up, 0, U32) && whole(m.rssi, -127, 0) && whole(m.heap, 0, U32) && whole(m.heapMin, 0, U32) &&
    ['on', 'lit', 'fx', 'song', 'game', 'desk'].every((k) => whole(l[k], 0, U32)) &&
    START_NAMES.every((k) => whole(s[k], 0, U32)) &&
    START_NAMES.includes(l.last) &&
    // how hard the LEDs worked: all three lists or, from firmware before 0.9.52, none
    (WEAR.every(([k]) => l[k] === undefined) || WEAR.every(([k, n]) => Array.isArray(l[k]) && l[k].length === n && l[k].every((v) => whole(v, 0, U32))));
  return ok ? m : null;
}

// Where the connection comes out, as Cloudflare sees it: a town, never an address.
function whereabouts(request) {
  const cf = request.cf || {};
  const text = (v) => (typeof v === 'string' && v.length <= 80 ? v : null);
  const coarse = (v) => (Number.isFinite(Number(v)) && v !== null && v !== '' ? Math.round(Number(v) * 10) / 10 : null);   // about 10 km
  return { city: text(cf.city), region: text(cf.region), country: text(cf.country), tz: text(cf.timezone), lat: coarse(cf.latitude), lon: coarse(cf.longitude) };
}

// How far apart two of whereabouts()'s spots are, in km; null when either has no position.
function km(a, b) {
  if ([a.lat, a.lon, b.lat, b.lon].some((v) => typeof v !== 'number')) return null;
  const rad = Math.PI / 180, dLat = (b.lat - a.lat) * rad, dLon = (b.lon - a.lon) * rad;
  const h = Math.sin(dLat / 2) ** 2 + Math.cos(a.lat * rad) * Math.cos(b.lat * rad) * Math.sin(dLon / 2) ** 2;
  return 12742 * Math.asin(Math.sqrt(h));
}
const MOVED_KM = 60;                 // a home connection's town wanders between neighbours; a move is further than that

// What a check-in adds to its hour's totals: the seconds its counters grew by since the stick's
// last check-in, and the starts since then. A counter cannot grow faster than the clock, so each is
// held to the time that passed. A first check-in, or the first after a wipe, has nothing to take
// away: it counts at most an hour of this run (`up`), and no starts.
export function added(was, m, now) {
  const l = m.log, s = l.starts, known = !!(was && was.pubkey && was.last_seen);
  // A first check-in tells of a whole life. At most an hour of being on belongs to this one, and time
  // lit only when all of it fits: nothing says when the rest was.
  const room = known ? Math.max(0, now - was.last_seen) : Math.min(m.up, 3600);
  const grew = (latest, before) => Math.max(0, Math.min(known && before !== null && latest >= before ? latest - before : latest, room));
  const used = (latest, before) => (known || l.lit <= room ? grew(latest, before) : 0);
  const more = (latest, before) => (known && before !== null ? Math.max(0, latest - before) : 0);
  const hour = now - (now % 3600);
  return {
    at: hour, sticks: known && was.last_seen >= hour ? 0 : 1, fresh: was && was.last_seen ? 0 : 1,
    on_s: grew(l.on, was?.on_s ?? null), lit_s: used(l.lit, was?.lit_s ?? null), fx_s: used(l.fx, was?.fx_s ?? null),
    song_s: used(l.song, was?.song_s ?? null), game_s: used(l.game, was?.game_s ?? null), desk_s: used(l.desk, was?.desk_s ?? null),
    power: more(s.power, was?.starts_power ?? null), restart: more(s.restart, was?.starts_restart ?? null), crash: more(s.crash, was?.starts_crash ?? null),
    brownout: more(s.brownout, was?.starts_brownout ?? null), other: more(s.other, was?.starts_other ?? null),
  };
}
const HOUR_SUMS = ['on_s', 'lit_s', 'fx_s', 'song_s', 'game_s', 'desk_s', 'power', 'restart', 'crash', 'brownout', 'other'];

// ---------- notes to the owner's phone ----------

// What a stick is called in a note: its number, or the end of its chip id. Never a name a person
// gave it or a place: a note travels through a public service.
// The wooden ones are numbered W01, W02 and so on.
const called = (was, id) => (was && was.number ? `Stick ${was.number}`.replace(/^Stick W(?=\d)/, 'Wood ') : `Stick ${id.slice(-4).toUpperCase()}`);
const times = (n) => (n === 1 ? 'once' : n === 2 ? 'twice' : `${n} times`);

// The notes a check-in calls for: [{ kind, level, title, body }]. `was`: the stick's row before this
// check-in, `add`: what added() made of it. Only a stick its owner has confirmed can raise one.
export function alertsFor(was, m, add) {
  if (!was || !was.confirmed) return [];
  const name = called(was, m.id), out = [];
  const unplanned = add.crash + add.other;
  if (m.rolledBack && was.rolled_back !== m.rolledBack) {
    out.push({ kind: 'wentBack', level: 'high', title: `${name} went back to its old firmware`, body: `It tried ${m.rolledBack}, which did not stay up, and is back on ${m.fw}.` });
  }
  if (unplanned) {
    out.push({ kind: 'crash', level: 'high', title: `${name} restarted by itself`,
      body: `${add.crash ? 'It crashed' : 'It restarted for no known reason'} ${times(unplanned)} since its last check-in. Firmware ${m.fw}.` });
  }
  if (add.brownout) {
    out.push({ kind: 'brownout', level: 'normal', title: `${name} lost power for a moment`, body: `Its power dipped ${times(add.brownout)} since its last check-in. A weak supply or cable is the usual cause.` });
  }
  if (m.heapMin < LOW_HEAP && (was.heap_min === null || was.heap_min >= LOW_HEAP)) {
    out.push({ kind: 'memory', level: 'normal', title: `${name} is low on memory`, body: `Its free memory fell to ${Math.round(m.heapMin / 1000)} KB. Firmware ${m.fw}.` });
  }
  return out;
}

// One note to the phone. True when the service took it. Without a topic nothing is sent.
async function push(env, a, fetcher = fetch) {
  if (!env.NTFY_TOPIC) return false;
  try {
    const r = await fetcher(`${env.NTFY_URL || 'https://ntfy.sh'}/${env.NTFY_TOPIC}`, { method: 'POST', body: a.body, headers: {
      Title: `Sticks! ${a.title}`.replace(/[^\x20-\x7e]/g, ''), Priority: a.level === 'high' ? 'high' : a.level === 'low' ? 'low' : 'default',
      Tags: a.level === 'high' ? 'warning' : 'bulb', Click: env.PAGE_HOST ? `https://${env.PAGE_HOST}/${a.stick ? `#${a.stick}` : ''}` : '' } });
    return r.ok;
  } catch {
    return false;
  }
}

// Sends the notes that are due and keeps a line of each for the dashboard. One stick and one kind
// of trouble raise at most one note in six hours, however often the stick checks in with it. Notes
// the phone service did not take earlier are tried again here, for half a day.
export async function alert(env, stick, list, now, fetcher = fetch) {
  const db = env.DB;
  for (const a of list) {
    const last = await db.prepare('SELECT MAX(at) AS at FROM alerts WHERE stick = ? AND kind = ?').bind(stick, a.kind).first();
    if (last && last.at && now - last.at < ALERT_GAP_S) continue;
    const sent = await push(env, { ...a, stick }, fetcher);
    await db.prepare('INSERT INTO alerts (stick, at, kind, level, title, body, sent) VALUES (?, ?, ?, ?, ?, ?, ?)').bind(stick, now, a.kind, a.level, a.title, a.body, sent ? 1 : 0).run();
  }
  if (!env.NTFY_TOPIC) return;
  const waiting = await db.prepare('SELECT id, stick, at, kind, level, title, body FROM alerts WHERE sent = 0 AND at > ? AND at < ? ORDER BY at LIMIT 3').bind(now - ALERT_KEEP_S, now).all();
  for (const a of waiting.results) {
    const late = Math.round((now - a.at) / 60);
    if (await push(env, { ...a, body: `${a.body} (Sent late: this was ${late < 90 ? `${late} minutes` : `${Math.round(late / 60)} hours`} ago.)` }, fetcher)) {
      await db.prepare('UPDATE alerts SET sent = 1 WHERE id = ?').bind(a.id).run();
    }
  }
}
// After the stick has its answer: a note that fails must never cost a check-in.
const later = (ctx, work) => { const quiet = work.catch((e) => console.error(e && e.stack ? e.stack : e)); if (ctx && ctx.waitUntil) ctx.waitUntil(quiet); return quiet; };

async function checkin(request, env, ctx) {
  if (request.method !== 'POST') return json({ ok: false, error: 'method' }, 405);
  const body = await bodyUpTo(request, MAX_BODY);
  if (!body || !body.length) return json({ ok: false, error: 'long' }, 413);
  const key64 = request.headers.get('x-sticks-key'), key = fromBase64(key64), sig = fromBase64(request.headers.get('x-sticks-sig'));
  if (!key || !sig) return json({ ok: false, error: 'bad' }, 400);
  if (!(await signedBy(key, sig, body))) return json({ ok: false, error: 'sig' }, 401);
  const m = readCheckin(new TextDecoder().decode(body));
  if (!m) return json({ ok: false, error: 'bad' }, 400);

  const db = env.DB, now = Math.floor(Date.now() / 1000), at = whereabouts(request);
  let was = await db.prepare('SELECT * FROM sticks WHERE id = ?').bind(m.id).first();
  if (was && was.pubkey && was.pubkey !== key64) {
    // Somebody else's key for a stick we know. Noted for the fleet page (at most hourly), and refused.
    if (was.conflict_key !== key64 || now - (was.conflict_at || 0) > 3600) {
      await db.prepare('UPDATE sticks SET conflict_key = ?, conflict_at = ? WHERE id = ?').bind(key64, now, m.id).run();
      if (was.confirmed) {
        later(ctx, alert(env, m.id, [{ kind: 'conflict', level: 'high', title: `${called(was, m.id)}: a second key`,
          body: 'Something else is checking in as this stick, with another key. The dashboard asks which one to keep.' }], now));
      }
    }
    return json({ ok: false, error: 'key' }, 403);
  }
  // Linked to an account: its owner decides whether it reports. One that may not (any more) is told
  // so and nothing of this check-in is kept. That goes for an unlinked stick too, until it is
  // linked again.
  const link = await mayReport(db, m.id);
  if (link && !link.share) return json({ ok: true, linked: link.linked, share: false, next: link.next, owner: link.owner, ticket: link.ticket });
  if (was && was.pubkey) {
    if (m.seq <= was.seq) return json({ ok: false, error: 'seq', seq: was.seq }, 409);
    if (now - (was.last_seen || 0) < (was.confirmed || link ? MIN_GAP_S : NEW_GAP_S)) return json({ ok: false, error: 'soon' }, 429);
  } else {
    // A key seen for the first time: a stick from the inventory checking in for the first time, or
    // a stick nobody has listed yet. Only so many unlisted ones are let in before someone looks.
    if (!was) {
      const unlisted = await db.prepare('SELECT COUNT(*) AS n FROM sticks WHERE confirmed = 0 AND pubkey IS NOT NULL AND id NOT IN (SELECT stick FROM links)').first();
      if (unlisted.n >= MAX_NEW) return json({ ok: false, error: 'full' }, 429);
      await db.prepare('INSERT OR IGNORE INTO sticks (id) VALUES (?)').bind(m.id).run();
    }
    const pinned = await db.prepare('UPDATE sticks SET pubkey = ?, first_seen = COALESCE(first_seen, ?), seq = 0 WHERE id = ? AND pubkey IS NULL').bind(key64, now, m.id).run();
    if (!pinned.meta.changes) return json({ ok: false, error: 'soon' }, 429);   // another check-in got in first
  }

  const l = m.log, s = l.starts;
  const taken = await db.prepare(
    `UPDATE sticks SET last_seen = ?, first_seen = COALESCE(first_seen, ?), checkins = checkins + 1, seq = ?,
       fw = ?, channel = ?, release = ?, rolled_back = ?, slot = ?, grp = ?, leds = ?, up = ?, rssi = ?, heap = ?, heap_min = ?,
       on_s = ?, lit_s = ?, fx_s = ?, song_s = ?, game_s = ?, desk_s = ?,
       starts_power = ?, starts_restart = ?, starts_crash = ?, starts_brownout = ?, starts_other = ?, last_start = ?,
       city = ?, region = ?, country = ?, tz = ?, lat = ?, lon = ?
     WHERE id = ? AND pubkey = ? AND seq < ?`
  ).bind(now, now, m.seq, m.fw, m.channel, m.release ? 1 : 0, m.rolledBack || null, m.slot, m.group, m.leds, m.up, m.rssi, m.heap, m.heapMin,
    l.on, l.lit, l.fx, l.song, l.game, l.desk, s.power, s.restart, s.crash, s.brownout, s.other, l.last,
    at.city, at.region, at.country, at.tz, at.lat, at.lon, m.id, key64, m.seq).run();
  if (!taken.meta.changes) return json({ ok: false, error: 'seq', seq: m.seq }, 409);   // the same check-in, twice at once

  // What changed since last time, for the stick's story.
  const events = [];
  const note = (kind, detail) => events.push(db.prepare('INSERT INTO events (stick, at, kind, detail) VALUES (?, ?, ?, ?)').bind(m.id, now, kind, detail));
  const first = !was || !was.last_seen;           // linked a while ago or not: its first word
  if (first) note('first', m.fw);
  else {
    if (was.fw && was.fw !== m.fw) note('firmware', `${was.fw} to ${m.fw}`);
    if (s.crash > (was.starts_crash ?? s.crash)) note('crash', String(s.crash - was.starts_crash));
    if (s.brownout > (was.starts_brownout ?? s.brownout)) note('brownout', String(s.brownout - was.starts_brownout));
    if (s.other > (was.starts_other ?? s.other)) note('oddStart', String(s.other - was.starts_other));
    // somewhere else: far from last time, or (with no position to go by) another town's name
    const far = km(was, at);
    if (at.city && was.city && (far === null ? at.city !== was.city || at.country !== was.country : far >= MOVED_KM)) note('moved', `${was.city} to ${at.city}`);
    if (was.slot !== null && was.slot !== m.slot) note('number', `${was.slot} to ${m.slot}`);
  }
  const wentBack = !!m.rolledBack && (first || was.rolled_back !== m.rolledBack);
  if (wentBack) note('wentBack', m.rolledBack);
  const starts = s.power + s.restart + s.crash + s.brownout + s.other;
  const add = added(was, m, now);
  // The version's day: the powered time since the last check-in counts as steady unless a restart
  // nobody asked for fell into it (a power dip is the supply's doing, not the firmware's). All of
  // it goes to the version that reports, also across an update.
  const day = now - (now % 86400), steady = add.crash + add.other ? 0 : add.on_s;
  await db.batch([
    db.prepare(
      `INSERT INTO fwdays (fw, day, checkins, on_s, steady_s, crash, brownout, other, heap_low) VALUES (?, ?, 1, ?, ?, ?, ?, ?, ?)
       ON CONFLICT (fw, day) DO UPDATE SET checkins = checkins + 1, on_s = on_s + excluded.on_s, steady_s = steady_s + excluded.steady_s,
         crash = crash + excluded.crash, brownout = brownout + excluded.brownout, other = other + excluded.other,
         heap_low = MIN(COALESCE(heap_low, excluded.heap_low), excluded.heap_low)`
    ).bind(m.fw, day, add.on_s, steady, add.crash, add.brownout, add.other, m.heapMin),
    // a version a stick gave up on never checks in itself: the stick that went back says so for it
    ...(wentBack ? [db.prepare('INSERT INTO fwdays (fw, day, went_back) VALUES (?, ?, 1) ON CONFLICT (fw, day) DO UPDATE SET went_back = went_back + 1').bind(m.rolledBack, day)] : []),
    db.prepare(
      `INSERT INTO hours (at, checkins, sticks, fresh, ${HOUR_SUMS.join(', ')}) VALUES (?, 1, ?, ?, ${HOUR_SUMS.map(() => '?').join(', ')})
       ON CONFLICT (at) DO UPDATE SET checkins = checkins + 1, sticks = sticks + excluded.sticks, fresh = fresh + excluded.fresh, ${HOUR_SUMS.map((c) => `${c} = ${c} + excluded.${c}`).join(', ')}`
    ).bind(add.at, add.sticks, add.fresh, ...HOUR_SUMS.map((c) => add[c])),
    db.prepare(
      `INSERT OR REPLACE INTO checkins (stick, at, seq, fw, slot, grp, up, rssi, heap, heap_min, on_s, lit_s, fx_s, song_s, game_s, desk_s, starts, unplanned, city, country)
       VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`
    ).bind(m.id, now, m.seq, m.fw, m.slot, m.group, m.up, m.rssi, m.heap, m.heapMin, l.on, l.lit, l.fx, l.song, l.game, l.desk, starts, s.crash + s.brownout + s.other, at.city, at.country),
    ...(l.full ? [db.prepare('INSERT OR REPLACE INTO wear (stick, day, on_s, lit_s, red_s, green_s, blue_s, zones, levels) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)')
      .bind(m.id, day, l.on, l.lit, ...l.full, JSON.stringify(l.zones), JSON.stringify(l.levels))] : []),
    ...events,
  ]);
  // Now and then, old single check-ins are cleared out.
  if (m.seq % 24 === 0) {
    await db.batch([
      db.prepare('DELETE FROM checkins WHERE stick = ? AND at < ?').bind(m.id, now - KEEP_DAYS * 86400),
      db.prepare('DELETE FROM alerts WHERE stick = ? AND at < ?').bind(m.id, now - KEEP_DAYS * 86400),
    ]);
  }
  const notes = alertsFor(was, m, add);
  // a stick nobody has listed: these share one six-hour gap, however many arrive
  if (!was) notes.push({ kind: 'newStick', level: 'normal', title: 'A new stick checked in', body: `${called(null, m.id)}, firmware ${m.fw}. The dashboard asks whether it is yours.` });
  if (notes.length || env.NTFY_TOPIC) later(ctx, alert(env, was ? m.id : '', notes, now));
  return json({ ok: true, next: every(env), ...(link ? { linked: true, owner: link.owner, ticket: link.ticket } : {}) });
}

const every = (env) => { const n = Number(env.NEXT_S); return Number.isInteger(n) && n >= 600 && n <= 86400 ? n : NEXT_S; };

// ---------- the private page ----------

// Cloudflare Access stands in front of the page's address and only lets its owner through. The
// worker checks Access's signed pass on every request as well, so the data stays shut even if the
// address were ever reached another way. Not set up (no ACCESS_TEAM or ACCESS_AUD): everything is shut.
let accessKeys = null, accessKeysAt = 0;
const fromBase64Url = (s) => Uint8Array.from(atob(s.replace(/-/g, '+').replace(/_/g, '/')), (c) => c.charCodeAt(0));

export async function accessUser(request, env, fetcher = fetch) {
  if (!env.ACCESS_TEAM || !env.ACCESS_AUD) return null;
  const token = request.headers.get('cf-access-jwt-assertion');
  if (!token) return null;
  const parts = token.split('.');
  if (parts.length !== 3) return null;
  try {
    const head = JSON.parse(new TextDecoder().decode(fromBase64Url(parts[0])));
    const claims = JSON.parse(new TextDecoder().decode(fromBase64Url(parts[1])));
    const issuer = `https://${env.ACCESS_TEAM}.cloudflareaccess.com`;
    const now = Date.now() / 1000;
    if (head.alg !== 'RS256' || claims.iss !== issuer || !(claims.exp > now) || (claims.nbf && claims.nbf > now + 60)) return null;
    if (![].concat(claims.aud || []).includes(env.ACCESS_AUD)) return null;
    // Access's public keys, fetched hourly, and sooner (but not more than once a minute) when a pass names one we have not seen
    const age = Date.now() - accessKeysAt;
    if (!accessKeys || age > 3600e3 || (age > 60e3 && !accessKeys.some((k) => k.kid === head.kid))) {
      const r = await fetcher(`${issuer}/cdn-cgi/access/certs`);
      if (!r.ok) return null;
      accessKeys = (await r.json()).keys || [];
      accessKeysAt = Date.now();
    }
    const jwk = accessKeys.find((k) => k.kid === head.kid);
    if (!jwk) return null;
    const key = await crypto.subtle.importKey('jwk', jwk, { name: 'RSASSA-PKCS1-v1_5', hash: 'SHA-256' }, false, ['verify']);
    const good = await crypto.subtle.verify('RSASSA-PKCS1-v1_5', key, fromBase64Url(parts[2]), new TextEncoder().encode(`${parts[0]}.${parts[1]}`));
    return good ? claims.email || claims.common_name || 'someone' : null;
  } catch {
    return null;
  }
}

// One stick in full, for its own page.
const STICK_FIELDS = `id, confirmed, first_seen, last_seen, checkins, fw, channel, release, rolled_back, slot, grp, leds, up, rssi, heap, heap_min,
  on_s, lit_s, fx_s, song_s, game_s, desk_s, starts_power, starts_restart, starts_crash, starts_brownout, starts_other, last_start,
  city, region, country, tz, lat, lon, number, name, kind, length_m, lit_m, place, for_place, keeper, status, built, note, parts, history,
  pubkey IS NOT NULL AS has_key, conflict_at`;
const list = (text) => { try { const v = JSON.parse(text || '[]'); return Array.isArray(v) ? v : []; } catch { return []; } };
const stickOut = (r) => ({ ...r, parts: list(r.parts), history: list(r.history), has_key: !!r.has_key, confirmed: !!r.confirmed, release: r.release === null ? null : !!r.release });

// Every stick, for the dashboard: plain values in LIST's order, then the stick's counters as they
// stood at the start of the time being looked at (then_...) and one such stretch earlier
// (before_...), so the page can say what each stick did in that time and in the time before it.
// Each is the last check-in up to that moment, or failing that the stick's first one after it.
const LIST = ['id', 'confirmed', 'first_seen', 'last_seen', 'checkins', 'fw', 'channel', 'release', 'rolled_back', 'slot', 'grp', 'leds', 'up', 'rssi', 'heap', 'heap_min',
  'on_s', 'lit_s', 'fx_s', 'song_s', 'game_s', 'desk_s', 'starts_power', 'starts_restart', 'starts_crash', 'starts_brownout', 'starts_other', 'last_start',
  'city', 'region', 'country', 'lat', 'lon', 'number', 'name', 'kind', 'length_m', 'lit_m', 'place', 'for_place', 'keeper', 'status', 'conflict_at'];
const THEN = ['at', 'on_s', 'lit_s', 'fx_s', 'song_s', 'game_s', 'desk_s', 'unplanned'];
const BEFORE = ['at', 'on_s', 'lit_s', 'unplanned'];
// Whose account it is linked to, since when, whether it may report, and its number at the time.
const LINKED = {
  owner: "COALESCE(p.name, p.email, CASE WHEN l.person IS NOT NULL THEN 'Someone' END)", owner_email: 'p.email',
  linked_at: 'CASE WHEN l.person IS NOT NULL THEN l.at END', shares: 'CASE WHEN l.person IS NOT NULL THEN l.share END', linked_slot: 'l.slot',
};
// How hard its LEDs have worked, at its latest check-in that said so (null for older firmware).
const WORN = ['day', 'on_s', 'lit_s', 'red_s', 'green_s', 'blue_s', 'zones', 'levels'];
const WORN_JOIN = 'LEFT JOIN wear w ON w.stick = s.id AND w.day = (SELECT MAX(day) FROM wear WHERE stick = s.id)';
export const FLEET_COLS = [...LIST, 'has_key', ...Object.keys(LINKED), ...THEN.map((c) => `then_${c}`), ...BEFORE.map((c) => `before_${c}`), ...WORN.map((c) => `wear_${c}`)];
const asOf = (alias, n) =>
  `LEFT JOIN checkins ${alias} ON ${alias}.stick = s.id AND ${alias}.at = COALESCE(
     (SELECT MAX(at) FROM checkins WHERE stick = s.id AND at <= ?${n}), (SELECT MIN(at) FROM checkins WHERE stick = s.id AND at > ?${n}))`;
const LINKED_JOIN = 'LEFT JOIN links l ON l.stick = s.id LEFT JOIN people p ON p.id = l.person';
const FLEET_SQL = `SELECT ${LIST.map((c) => `s.${c}`).join(', ')}, s.pubkey IS NOT NULL AS has_key, ${Object.entries(LINKED).map(([c, sql]) => `${sql} AS ${c}`).join(', ')},
    ${THEN.map((c) => `a.${c} AS then_${c}`).join(', ')}, ${BEFORE.map((c) => `b.${c} AS before_${c}`).join(', ')},
    ${WORN.map((c) => `w.${c} AS wear_${c}`).join(', ')}
  FROM sticks s ${LINKED_JOIN} ${asOf('a', 1)} ${asOf('b', 2)} ${WORN_JOIN} ORDER BY s.number IS NULL, s.number, s.id`;

const HOUR_COLS = ['at', 'checkins', 'sticks', 'fresh', ...HOUR_SUMS];
const VERSION_COLS = ['fw', 'checkins', 'on_s', 'steady_s', 'crash', 'brownout', 'other', 'went_back', 'heap_low'];
const number = (text, otherwise) => { const n = Number(text); return text !== null && text !== '' && Number.isFinite(n) ? Math.floor(n) : otherwise; };
const within = (n, low, high) => Math.min(high, Math.max(low, n));

const STATUSES = ['building', 'in use', 'earmarked', 'given', 'test', 'retired'];
const short = (v, max) => (v === null || v === '' ? null : typeof v === 'string' && v.length <= max ? v.trim() : undefined);

async function page(request, env, url) {
  const who = await accessUser(request, env);
  if (!who) return new Response('This page is private.', { status: 403 });
  const db = env.DB, path = url.pathname;

  if (path === '/api/launch') return await launch(request, env, url);

  if (request.method === 'GET' && path === '/api/fleet') {
    // ?from= the start of the time being looked at (a week ago unless said)
    const now = Math.floor(Date.now() / 1000);
    const from = within(number(url.searchParams.get('from'), now - 7 * 86400), now - KEEP_DAYS * 86400, now - 3600);
    const before = from - (now - from);
    const [sticks, places, versions, alerts] = await Promise.all([
      db.prepare(FLEET_SQL).bind(from, before).raw(),
      db.prepare('SELECT id, name, note, keeper, wants FROM places ORDER BY sort, name').all(),
      // each firmware version over the time looked at, from the days (of UTC) that touch it
      db.prepare(`SELECT fw, SUM(checkins) AS checkins, SUM(on_s) AS on_s, SUM(steady_s) AS steady_s, SUM(crash) AS crash, SUM(brownout) AS brownout, SUM(other) AS other,
                    SUM(went_back) AS went_back, MIN(heap_low) AS heap_low FROM fwdays WHERE day >= ? GROUP BY fw`).bind(from - (from % 86400)).raw(),
      db.prepare('SELECT at, stick, kind, level, title, body, sent FROM alerts ORDER BY at DESC, id DESC LIMIT 30').all(),
    ]);
    return json({ now, from, before, every: every(env), who, statuses: STATUSES, places: places.results, sticks: { cols: FLEET_COLS, rows: sticks },
      versions: { cols: VERSION_COLS, rows: versions }, alerts: { on: !!env.NTFY_TOPIC, list: alerts.results } });
  }

  if (request.method === 'POST' && path === '/api/alerts/test') {
    // a note to the phone, to see that it arrives
    if (request.headers.get('origin') !== url.origin) return json({ ok: false, error: 'origin' }, 403);
    if (!env.NTFY_TOPIC) return json({ ok: false, error: 'off' }, 409);
    const now = Math.floor(Date.now() / 1000);
    const a = { kind: 'test', level: 'normal', title: 'A test from the dashboard', body: 'Notes about your sticks arrive here.' };
    const sent = await push(env, a);
    await db.prepare('INSERT INTO alerts (stick, at, kind, level, title, body, sent) VALUES (?, ?, ?, ?, ?, ?, ?)').bind('', now, a.kind, a.level, a.title, a.body, sent ? 1 : 0).run();
    return json({ ok: sent, error: sent ? undefined : 'notTaken' }, sent ? 200 : 502);
  }

  if (request.method === 'GET' && path === '/api/series') {
    // The whole fleet hour by hour from ?from= to ?to= (hours with no check-in are left out), and the
    // sums of the stretch of the same length just before it, to compare with.
    const now = Math.floor(Date.now() / 1000);
    const to = within(number(url.searchParams.get('to'), now), now - KEEP_DAYS * 86400, now + 3600);
    const from = within(number(url.searchParams.get('from'), to - 7 * 86400), to - KEEP_DAYS * 86400, to - 3600);
    const first = from - (from % 3600), before = first - (to - from);
    const sums = ['checkins', 'fresh', ...HOUR_SUMS];
    const [rows, prev] = await Promise.all([
      db.prepare(`SELECT ${HOUR_COLS.join(', ')} FROM hours WHERE at >= ? AND at < ? ORDER BY at`).bind(first, to).raw(),
      db.prepare(`SELECT ${sums.map((c) => `COALESCE(SUM(${c}), 0) AS ${c}`).join(', ')}, COALESCE(MAX(sticks), 0) AS sticks FROM hours WHERE at >= ? AND at < ?`).bind(before, first).first(),
    ]);
    return json({ now, from, to, cols: HOUR_COLS, rows, prev });
  }

  const one = path.match(/^\/api\/stick\/([0-9a-f]{12})$/);
  if (one && request.method === 'GET') {
    // ?from= how far back (eight days unless said). Single check-ins for the last month of that;
    // further back, one line a day, with days cut at ?tz= seconds east of Greenwich.
    const id = one[1], now = Math.floor(Date.now() / 1000);
    const stick = await db.prepare(`SELECT ${STICK_FIELDS} FROM sticks WHERE id = ?`).bind(id).first();
    if (!stick) return json({ ok: false, error: 'unknown' }, 404);
    const from = within(number(url.searchParams.get('from'), now - 8 * 86400), now - KEEP_DAYS * 86400, now);
    const tz = within(number(url.searchParams.get('tz'), 0), -14 * 3600, 14 * 3600);
    const single = Math.max(from, now - 31 * 86400);
    const [checkins, base, events, wear, days] = await Promise.all([
      db.prepare('SELECT at, seq, fw, up, rssi, heap, heap_min, on_s, lit_s, fx_s, song_s, game_s, desk_s, starts, unplanned, city FROM checkins WHERE stick = ? AND at >= ? ORDER BY at DESC LIMIT 1600')
        .bind(id, single).all(),
      // its counters as the time looked at began
      db.prepare('SELECT at, on_s, lit_s, fx_s, song_s, game_s, desk_s, starts, unplanned FROM checkins WHERE stick = ? AND at < ? ORDER BY at DESC LIMIT 1').bind(id, from).first(),
      db.prepare('SELECT at, kind, detail FROM events WHERE stick = ? ORDER BY at DESC, id DESC LIMIT 100').bind(id).all(),
      // how hard its LEDs had worked by the end of each day, and before the time looked at
      db.prepare(`SELECT ${WORN.join(', ')} FROM wear WHERE stick = ?1 AND day >= COALESCE((SELECT MAX(day) FROM wear WHERE stick = ?1 AND day < ?2), 0) ORDER BY day`).bind(id, from - (from % 86400)).all(),
      from < single
        ? db.prepare(`SELECT CAST((at + ?3) / 86400 AS INTEGER) AS day, COUNT(*) AS checkins, MAX(on_s) AS on_s, MAX(lit_s) AS lit_s, MAX(fx_s) AS fx_s, MAX(song_s) AS song_s, MAX(game_s) AS game_s, MAX(desk_s) AS desk_s,
                        MAX(starts) AS starts, MAX(unplanned) AS unplanned, MIN(rssi) AS rssi_low, CAST(ROUND(AVG(rssi)) AS INTEGER) AS rssi, MIN(heap_min) AS heap_min
                      FROM checkins WHERE stick = ?1 AND at >= ?2 GROUP BY day ORDER BY day`).bind(id, from, tz).all()
        : { results: null },
    ]);
    return json({ now, from, single, tz, stick: stickOut(stick), base, checkins: checkins.results, days: days.results, events: events.results, wear: wear.results });
  }

  if (one && request.method === 'POST') {
    // only from the page itself
    if (request.headers.get('origin') !== url.origin) return json({ ok: false, error: 'origin' }, 403);
    const id = one[1], now = Math.floor(Date.now() / 1000);
    let m;
    try { m = await request.json(); } catch { m = null; }
    if (!m || typeof m !== 'object') return json({ ok: false, error: 'bad' }, 400);
    const stick = await db.prepare('SELECT id, pubkey, conflict_key FROM sticks WHERE id = ?').bind(id).first();
    if (!stick) return json({ ok: false, error: 'unknown' }, 404);

    if (m.action === 'confirm') {
      await db.prepare('UPDATE sticks SET confirmed = 1 WHERE id = ?').bind(id).run();
    } else if (m.action === 'trustNewKey') {
      // The stick was wiped and made itself a new key: take the new one, and start its numbers over.
      if (!stick.conflict_key) return json({ ok: false, error: 'noConflict' }, 409);
      await db.batch([
        db.prepare('UPDATE sticks SET pubkey = conflict_key, conflict_key = NULL, conflict_at = NULL, seq = 0 WHERE id = ?').bind(id),
        db.prepare("INSERT INTO events (stick, at, kind, detail) VALUES (?, ?, 'newKey', NULL)").bind(id, now),
      ]);
    } else if (m.action === 'keepKey') {
      await db.prepare('UPDATE sticks SET conflict_key = NULL, conflict_at = NULL WHERE id = ?').bind(id).run();
    } else if (m.action === 'forget') {
      await db.batch([
        db.prepare('DELETE FROM checkins WHERE stick = ?').bind(id),
        db.prepare('DELETE FROM events WHERE stick = ?').bind(id),
        db.prepare('DELETE FROM alerts WHERE stick = ?').bind(id),
        db.prepare('DELETE FROM wear WHERE stick = ?').bind(id),
        db.prepare('DELETE FROM sticks WHERE id = ?').bind(id),
        db.prepare('DELETE FROM links WHERE stick = ?').bind(id),
        db.prepare('DELETE FROM people WHERE NOT EXISTS (SELECT 1 FROM links WHERE person = people.id)'),
      ]);
    } else if (m.action === 'unlink') {
      if (!(await unlink(db, id, now))) return json({ ok: false, error: 'notLinked' }, 409);
    } else if (m.action === 'edit') {
      const set = [], args = [];
      const put = (column, value) => { if (value !== undefined) { set.push(`${column} = ?`); args.push(value); } };
      if ('name' in m) put('name', short(m.name, 40));
      if ('number' in m) put('number', m.number === null || (typeof m.number === 'string' && /^[0-9A-Za-z][0-9A-Za-z ]{0,7}$/.test(m.number)) ? m.number : undefined);
      if ('keeper' in m) put('keeper', short(m.keeper, 60));
      if ('note' in m) put('note', short(m.note, 400));
      if ('status' in m) put('status', m.status === null || STATUSES.includes(m.status) ? m.status : undefined);
      for (const [field, column] of [['place', 'place'], ['for', 'for_place']]) {
        if (!(field in m)) continue;
        const known = m[field] === null || (typeof m[field] === 'string' && (await db.prepare('SELECT 1 AS y FROM places WHERE id = ?').bind(m[field]).first()));
        put(column, known ? m[field] : undefined);
      }
      if (!set.length || set.length !== Object.keys(m).length - 1) return json({ ok: false, error: 'bad' }, 400);   // every field given must be one that can be set
      await db.prepare(`UPDATE sticks SET ${set.join(', ')} WHERE id = ?`).bind(...args, id).run();
    } else {
      return json({ ok: false, error: 'bad' }, 400);
    }
    return json({ ok: true });
  }

  if (request.method === 'GET' || request.method === 'HEAD') {
    if (path.startsWith('/api/')) return json({ ok: false, error: 'unknown' }, 404);
    const file = await env.ASSETS.fetch(request);           // the page itself (public/)
    const out = new Response(file.body, file);
    // the page runs its own script and styles, talks to this address, and nothing else
    out.headers.set('content-security-policy', "default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self'; connect-src 'self'; manifest-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'");
    out.headers.set('x-content-type-options', 'nosniff');
    out.headers.set('referrer-policy', 'no-referrer');
    out.headers.set('cache-control', 'no-cache');
    return out;
  }
  return json({ ok: false, error: 'method' }, 405);
}
