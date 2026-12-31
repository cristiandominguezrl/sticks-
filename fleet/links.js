// Sticks linked to people's accounts.
//
// A person links a stick by proving they stand in front of it: the stick shows three colors, they
// tap the same three in its app, and the stick hands out a ticket signed with its own key (the one
// it signs check-ins with). sticks.party/link/ sends the ticket here with the person's sign-in.
//
//   GET  /fleet/mine                          the signed-in person's sticks
//   POST /fleet/link      {tickets, share}    links the sticks whose tickets these are
//   POST /fleet/share     {id, share}         whether a stick reports to the dashboard
//   POST /fleet/unlink    {id}
//   POST /fleet/forget-me                     every link and everything known about the person
//   POST /fleet/linked                        a stick asks whether it is linked, and may report
//
// The person's requests carry their sign-in (Authorization: Bearer ...), which is checked with the
// accounts service each time. No cookie is read, so another site cannot act as them. A stick's
// request is signed like a check-in.
//
// A ticket is   L1.<chip id>.<ticket number>.<stick number>.<time or 0>.<key>.<signature>
// with key and signature in base64url; the signature covers everything before its dot. Its number
// goes up with every ticket the stick makes, so a used one is refused. The time is there when the
// stick knows it, and the ticket is then good for an hour.

import { bodyUpTo, fromBase64, json, signedBy } from './wire.js';

const TICKET_S = 3600, AHEAD_S = 600;       // how old a ticket may be, and how far ahead the stick's clock
const MAX_TICKETS = 20;                     // in one go
const MAX_STICKS = 100;                     // one person's
const ASK_AGAIN_S = 86400;                  // a stick that may not report asks once a day whether that changed

// The site's pages and the iPhone app's. LINK_ORIGINS (comma-separated) adds more on a test copy.
const ORIGINS = ['https://sticks.party', 'https://www.sticks.party', 'sticks://app'];

// ---------- tickets ----------

const TICKET = /^(L1\.([0-9a-f]{12})\.([1-9][0-9]{0,9})\.([0-9]{1,3})\.([0-9]{1,10})\.([A-Za-z0-9_-]{86}))\.([A-Za-z0-9_-]{86})$/;
const plain64 = (s) => `${s.replace(/-/g, '+').replace(/_/g, '/')}==`;

// A ticket taken apart, or { error }: 'bad' (not a ticket, or changed on the way) or 'old'.
export async function readTicket(text, now) {
  const m = typeof text === 'string' ? TICKET.exec(text) : null;
  if (!m) return { error: 'bad' };
  const [, signed, id, n, slot, time, key, sig] = m, key64 = plain64(key);
  const keyBytes = fromBase64(key64), sigBytes = fromBase64(plain64(sig));
  if (!keyBytes || !sigBytes || Number(n) > 0xffffffff) return { id, error: 'bad' };
  if (!(await signedBy(keyBytes, sigBytes, new TextEncoder().encode(signed)))) return { id, error: 'bad' };
  const at = Number(time);
  if (at && (now - at > TICKET_S || at - now > AHEAD_S)) return { id, error: 'old' };
  return { id, n: Number(n), slot: Number(slot), key: key64 };
}

// ---------- who is asking ----------

const text = (v, max) => (typeof v === 'string' && v.trim() ? v.trim().slice(0, max) : null);

// The person a sign-in belongs to: { id, email, name }; null when it is not (or no longer) good;
// 'down' when the accounts service does not answer.
export async function personOf(request, env) {
  const auth = /^Bearer ([A-Za-z0-9_-]+\.[A-Za-z0-9_-]+\.[A-Za-z0-9_-]+)$/.exec(request.headers.get('authorization') || '');
  if (!auth || auth[1].length > 4096) return null;
  if (!env.ACCOUNTS_URL || !env.ACCOUNTS_KEY) return 'down';
  const headers = { apikey: env.ACCOUNTS_KEY, authorization: `Bearer ${auth[1]}` };
  try {
    const r = await fetch(`${env.ACCOUNTS_URL}/auth/v1/user`, { headers });
    if (r.status === 401 || r.status === 403) return null;
    if (!r.ok) return 'down';
    const u = await r.json();
    if (typeof u.id !== 'string' || !/^[0-9a-f-]{36}$/.test(u.id)) return 'down';
    const meta = u.user_metadata || {};
    let name = text(meta.full_name, 60) || text(meta.name, 60);
    // the name they chose on their account page goes before Google's; without it Google's will do
    try {
      const p = await fetch(`${env.ACCOUNTS_URL}/rest/v1/profiles?select=display_name&id=eq.${u.id}`, { headers });
      if (p.ok) name = text((await p.json())[0]?.display_name, 60) || name;
    } catch { /* their Google name stays */ }
    return { id: u.id, email: text(u.email, 254), name };
  } catch {
    return 'down';
  }
}

// ---------- what is kept, and what goes ----------

// What a stick reported about itself, as columns of its row.
const REPORTED = ['fw', 'channel', 'release', 'rolled_back', 'slot', 'grp', 'leds', 'up', 'rssi', 'heap', 'heap_min',
  'on_s', 'lit_s', 'fx_s', 'song_s', 'game_s', 'desk_s', 'starts_power', 'starts_restart', 'starts_crash', 'starts_brownout', 'starts_other', 'last_start'];
const WHERE = ['city', 'region', 'country', 'tz', 'lat', 'lon'];
const empty = (columns) => columns.map((c) => `${c} = NULL`).join(', ');

// Statements that take away what a stick reported, whoever built it. Nothing is left but the hours
// it added to the fleet's totals, which name no stick. What its builder wrote in the inventory is
// no report, and stays.
function eraseReports(db, id) {
  return [
    db.prepare(`UPDATE sticks SET ${empty([...REPORTED, ...WHERE])}, first_seen = NULL, last_seen = NULL, checkins = 0 WHERE id = ?`).bind(id),
    db.prepare('DELETE FROM checkins WHERE stick = ?').bind(id),
    db.prepare('DELETE FROM events WHERE stick = ?').bind(id),
    db.prepare('DELETE FROM alerts WHERE stick = ?').bind(id),
    db.prepare('DELETE FROM wear WHERE stick = ?').bind(id),
  ];
}

// Statements that unlink a stick. Its line in `links` stays, with nobody in it: that is how the
// stick hears it must stop reporting, and how a ticket used before stays used.
function unlinkOne(db, link, confirmed, now) {
  return [
    ...eraseReports(db, link.stick),
    ...(confirmed ? [db.prepare("INSERT INTO events (stick, at, kind, detail) VALUES (?, ?, 'unlinked', NULL)").bind(link.stick, now)]
      : [db.prepare('DELETE FROM sticks WHERE id = ?').bind(link.stick)]),
    db.prepare('UPDATE links SET person = NULL, share = 0, slot = NULL, at = ? WHERE stick = ? AND person = ?').bind(now, link.stick, link.person),
    // a person with no stick left is not kept either
    db.prepare('DELETE FROM people WHERE id = ? AND NOT EXISTS (SELECT 1 FROM links WHERE person = people.id)').bind(link.person),
  ];
}

// Unlinks a stick whoever it belongs to (the dashboard's button). False when it is not linked.
export async function unlink(db, id, now) {
  const link = await db.prepare('SELECT l.stick, l.person, s.confirmed FROM links l LEFT JOIN sticks s ON s.id = l.stick WHERE l.stick = ? AND l.person IS NOT NULL').bind(id).first();
  if (!link) return false;
  await db.batch(unlinkOne(db, link, !!link.confirmed, now));
  return true;
}

const remember = (db, who, now) =>
  db.prepare('INSERT INTO people (id, email, name, since) VALUES (?, ?, ?, ?) ON CONFLICT (id) DO UPDATE SET email = excluded.email, name = excluded.name').bind(who.id, who.email, who.name, now);

// ---------- the person's requests ----------

async function mine(db, who, now, every) {
  const rows = await db.prepare(
    `SELECT l.stick AS id, l.slot, l.at, l.share, s.last_seen, s.slot AS slot_now, s.lit_s, s.fw, s.confirmed, s.name FROM links l LEFT JOIN sticks s ON s.id = l.stick
     WHERE l.person = ? ORDER BY COALESCE(s.slot, l.slot), l.stick`).bind(who.id).all();
  return rows.results.map((r) => ({
    id: r.id, number: ((r.share ? r.slot_now : null) ?? r.slot) || null,   // 0 is a stick without a number
    name: r.confirmed ? r.name : null,       // what its builder calls it in the inventory; a stick sends no name
    linkedAt: r.at, share: !!r.share,
    // only what the stick itself reported, and only while it may
    lastSeen: r.share ? r.last_seen : null, on: !!r.share && !!r.last_seen && now - r.last_seen <= every * 1.25 + 300,
    litSeconds: r.share ? r.lit_s : null, firmware: r.share ? r.fw : null,
  }));
}

async function linkOne(db, who, ticket, share, now) {
  const t = await readTicket(ticket, now);
  if (t.error) return { id: t.id, ok: false, error: t.error };
  const no = (error) => ({ id: t.id, ok: false, error });
  const [link, stick] = await Promise.all([
    db.prepare('SELECT * FROM links WHERE stick = ?').bind(t.id).first(),
    db.prepare('SELECT id, pubkey, confirmed FROM sticks WHERE id = ?').bind(t.id).first(),
  ]);
  const already = !!link && link.person === who.id;
  if (link && link.person && !already) return no('taken');
  // The same ticket again from the person it linked (a page sent twice, an answer that got lost) is
  // no harm. It links nothing new and can only turn sharing off: a page left open must not turn on
  // what they switched off since.
  const again = already && link.key === t.key && t.n === link.ticket;
  if (again && !link.share) share = false;
  if (link && link.key === t.key && (t.n < link.ticket || (t.n === link.ticket && !already))) return no('used');
  const newKey = !!(stick && stick.pubkey && stick.pubkey !== t.key);
  if (newKey && !already) {
    // A stick we know, under another key: wiped, or somebody pretending. The dashboard asks.
    await db.prepare('UPDATE sticks SET conflict_key = ?, conflict_at = ? WHERE id = ?').bind(t.key, now, t.id).run();
    return no('key');
  }
  if (!already && (await db.prepare('SELECT COUNT(*) AS n FROM links WHERE person = ?').bind(who.id).first()).n >= MAX_STICKS) return no('full');

  // The one step that decides whose it is: two people at once, and only one gets it.
  const got = await db.prepare(
    `INSERT INTO links (stick, person, at, share, slot, key, ticket) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7)
     ON CONFLICT (stick) DO UPDATE SET at = CASE WHEN person IS NULL THEN excluded.at ELSE at END,
       person = excluded.person, share = CASE WHEN key = excluded.key AND ticket = excluded.ticket THEN MIN(share, excluded.share) ELSE excluded.share END, slot = excluded.slot, key = excluded.key, ticket = excluded.ticket
     WHERE (person IS NULL OR person = excluded.person) AND (key <> excluded.key OR ticket < excluded.ticket OR (ticket = excluded.ticket AND person = excluded.person))`
  ).bind(t.id, who.id, now, share ? 1 : 0, t.slot, t.key, t.n).run();
  if (!got.meta.changes) return no('taken');
  const steps = [
    remember(db, who, now),
    db.prepare('INSERT OR IGNORE INTO sticks (id) VALUES (?)').bind(t.id),
    db.prepare('UPDATE sticks SET pubkey = ?1, seq = CASE WHEN pubkey = ?1 THEN seq ELSE 0 END, conflict_key = NULL, conflict_at = NULL WHERE id = ?2 AND (pubkey IS NULL OR pubkey <> ?1)').bind(t.key, t.id),
  ];
  if (newKey) steps.push(db.prepare("INSERT INTO events (stick, at, kind, detail) VALUES (?, ?, 'newKey', NULL)").bind(t.id, now));
  if (!already) steps.push(db.prepare("INSERT INTO events (stick, at, kind, detail) VALUES (?, ?, 'linked', NULL)").bind(t.id, now));
  if (already && link.share && !share) steps.push(...eraseReports(db, t.id));
  await db.batch(steps);
  return { id: t.id, ok: true, number: t.slot || null, share };
}

export async function people(request, env, url, every) {
  const origin = request.headers.get('origin');
  const known = [...ORIGINS, ...String(env.LINK_ORIGINS || '').split(',').filter(Boolean)].includes(origin);
  const cors = origin && known ? { 'access-control-allow-origin': origin, vary: 'origin' } : {};
  const say = (body, status = 200) => json(body, status, cors);
  if (origin && !known) return say({ ok: false, error: 'origin' }, 403);
  if (request.method === 'OPTIONS') {
    return new Response(null, { status: 204, headers: { ...cors, 'access-control-allow-methods': 'GET, POST', 'access-control-allow-headers': 'authorization, content-type', 'access-control-max-age': '86400' } });
  }
  const what = url.pathname.slice('/fleet/'.length);
  if (request.method !== (what === 'mine' ? 'GET' : 'POST')) return say({ ok: false, error: 'method' }, 405);

  let m = {};
  if (what === 'link' || what === 'share' || what === 'unlink') {
    const body = await bodyUpTo(request, 8192);
    if (!body) return say({ ok: false, error: 'long' }, 413);
    try { m = JSON.parse(new TextDecoder().decode(body)); } catch { m = null; }
    const id = m && typeof m.id === 'string' && /^[0-9a-f]{12}$/.test(m.id);
    const good = m && typeof m === 'object' && (
      what === 'link' ? Array.isArray(m.tickets) && m.tickets.length > 0 && m.tickets.length <= MAX_TICKETS && typeof m.share === 'boolean'
        : what === 'share' ? id && typeof m.share === 'boolean' : id);
    if (!good) return say({ ok: false, error: 'bad' }, 400);
  }

  const who = await personOf(request, env);
  if (who === 'down') return say({ ok: false, error: 'accounts' }, 503);
  if (!who) return say({ ok: false, error: 'signin' }, 401);
  const db = env.DB, now = Math.floor(Date.now() / 1000);

  if (what === 'link') {
    const results = [];
    for (const ticket of m.tickets) results.push(await linkOne(db, who, ticket, m.share, now));
    return say({ ok: results.every((r) => r.ok), results, sticks: await mine(db, who, now, every) });
  }
  if (what === 'share' || what === 'unlink') {
    const link = await db.prepare('SELECT l.*, s.confirmed FROM links l LEFT JOIN sticks s ON s.id = l.stick WHERE l.stick = ? AND l.person = ?').bind(m.id, who.id).first();
    if (!link) return say({ ok: false, error: 'unknown' }, 404);
    if (what === 'unlink') await db.batch(unlinkOne(db, link, !!link.confirmed, now));
    else {
      await db.batch([
        db.prepare('UPDATE links SET share = ? WHERE stick = ? AND person = ?').bind(m.share ? 1 : 0, m.id, who.id),
        ...(link.share && !m.share ? eraseReports(db, m.id) : []),
      ]);
    }
  } else if (what === 'forget-me') {
    const links = await db.prepare('SELECT l.stick, l.person, s.confirmed FROM links l LEFT JOIN sticks s ON s.id = l.stick WHERE l.person = ?').bind(who.id).all();
    await db.batch([...links.results.flatMap((l) => unlinkOne(db, l, !!l.confirmed, now)), db.prepare('DELETE FROM people WHERE id = ?').bind(who.id)]);
    return say({ ok: true });
  } else {
    // the copy of their name and email the dashboard shows is brought up to date when they look
    await db.prepare('UPDATE people SET email = ?, name = ? WHERE id = ?').bind(who.email, who.name, who.id).run();
  }
  return say({ ok: true, sticks: await mine(db, who, now, every) });
}

// ---------- the stick's question ----------

// {"v":1,"id":"...","ask":"linked"}, signed like a check-in. Asked a few times after a stick has
// handed out a ticket, and daily while it is linked and may not report. Nothing about it is kept.
export async function linked(request, env, every) {
  if (request.method !== 'POST') return json({ ok: false, error: 'method' }, 405);
  const body = await bodyUpTo(request, 256);
  if (!body || !body.length) return json({ ok: false, error: 'long' }, 413);
  const key64 = request.headers.get('x-sticks-key'), key = fromBase64(key64), sig = fromBase64(request.headers.get('x-sticks-sig'));
  if (!key || !sig) return json({ ok: false, error: 'bad' }, 400);
  if (!(await signedBy(key, sig, body))) return json({ ok: false, error: 'sig' }, 401);
  let m;
  try { m = JSON.parse(new TextDecoder().decode(body)); } catch { m = null; }
  if (!m || m.v !== 1 || m.ask !== 'linked' || typeof m.id !== 'string' || !/^[0-9a-f]{12}$/.test(m.id)) return json({ ok: false, error: 'bad' }, 400);
  const link = await env.DB.prepare('SELECT person, share, ticket FROM links WHERE stick = ? AND key = ?').bind(m.id, key64).first();
  const yes = !!(link && link.person), share = yes && !!link.share;
  return json({ ok: true, linked: yes, share, next: share ? every : ASK_AGAIN_S, ...(yes ? { owner: await ownerOf(m.id, link.person), ticket: link.ticket } : {}) });
}

// With the owner goes the number of the last ticket that linked the stick. A phone that is to control it
// from afar came with one ticket, and the stick lets it in only once that very ticket was used.

// A name for the person a stick is linked to, for the stick alone: it says nothing about them, and is
// another one on every stick. When it changes the stick has a new owner, and forgets the phones that
// controlled it from afar for the one before.
async function ownerOf(stick, person) {
  const sum = new Uint8Array(await crypto.subtle.digest('SHA-256', new TextEncoder().encode(`sticks owner v1\n${stick}\n${person}`)));
  return [...sum.subarray(0, 8)].map((b) => b.toString(16).padStart(2, '0')).join('');
}

// For the check-in: null when nobody ever linked this stick, else whether it may report.
export async function mayReport(db, id) {
  const link = await db.prepare('SELECT person, share, ticket FROM links WHERE stick = ?').bind(id).first();
  return link ? { linked: !!link.person, share: !!(link.person && link.share), next: ASK_AGAIN_S, ...(link.person ? { owner: await ownerOf(id, link.person), ticket: link.ticket } : {}) } : null;
}
