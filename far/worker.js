// Control from afar: the relay between a stick and the phones it has let in.
//
//   ws://sticks.party/far/stick?id=<stick id>      a stick's line (plain HTTP: the sticks have no TLS)
//   wss://sticks.party/far/app?stick=<stick id>    a phone's line to one stick
//   POST https://sticks.party/far/presence         which of these sticks can be reached right now
//
// The relay passes frames along and nothing else. A frame is sealed between the stick and the
// phone with a key the relay never has (firmware/src/farwire.h), so it can neither read a command
// nor make one. What it does decide is who gets a line:
//
//   - A stick proves who it is by signing a fresh random value with its own key. The first key
//     seen for a stick id is remembered, and any other key is turned away from then on.
//   - A stick names the phones it will listen to, by the public keys they sign with. A phone gets
//     a line to a stick only if it signs a fresh random value with one of those keys.
//
// Nothing about a phone is stored. The list a stick gave lives with that stick's open line and is
// gone when the line closes. The one thing kept is each stick's own public key.
//
// Each stick has a Durable Object of its own, which holds that stick's line and its phones' lines.
// It sleeps while nothing is said (WebSocket hibernation) and the lines stay open while it sleeps.
// There are no secrets in this file or its settings.

const MAX_PHONES = 8;                // public keys a stick may name
const MAX_FRAME = 24576;             // characters in one message: a sealed 16 KB text (the most a stick sends) as base64, and its wrapping
const MAX_IDS = 32;                  // sticks in one presence question
const PROVE_MS = 15000;              // a line that has not proved who it is by then is closed
const FRESH_S = 120;                 // how far a presence question's clock may be off
const STICK_ID = /^[0-9a-f]{12}$/;

const json = (body, status = 200) =>
  new Response(JSON.stringify(body), { status, headers: { 'content-type': 'application/json', 'cache-control': 'no-store' } });

const stickProof = (id, nonce) => `sticks-far stick v1\n${id}\n${nonce}`;
const phoneProof = (stick, nonce) => `sticks-far phone v1\n${stick}\n${nonce}`;
const presenceProof = (at, ids) => `sticks-far presence v1\n${at}\n${ids.join(',')}`;

function fromBase64(text) {
  try {
    return Uint8Array.from(atob(String(text)), (c) => c.charCodeAt(0));
  } catch {
    return new Uint8Array(0);
  }
}
const toBase64 = (bytes) => btoa(String.fromCharCode(...bytes));
const isKey = (text) => typeof text === 'string' && text.length === 88 && fromBase64(text).length === 64;

// ECDSA P-256 over SHA-256. Key: 64 raw bytes (x then y). Signature: 64 raw bytes (r then s).
async function signedBy(key64, text, sig64) {
  try {
    const key = fromBase64(key64), sig = fromBase64(sig64);
    if (key.length !== 64 || sig.length !== 64) return false;
    const point = new Uint8Array(65);
    point[0] = 4;
    point.set(key, 1);
    const k = await crypto.subtle.importKey('raw', point, { name: 'ECDSA', namedCurve: 'P-256' }, false, ['verify']);
    return await crypto.subtle.verify({ name: 'ECDSA', hash: 'SHA-256' }, k, sig, new TextEncoder().encode(text));
  } catch {
    return false;
  }
}

// A phone's short name on a stick's line: 16 hex digits from the key it signs with.
async function phoneId(key64) {
  const hash = new Uint8Array(await crypto.subtle.digest('SHA-256', fromBase64(key64)));
  return [...hash.subarray(0, 8)].map((b) => b.toString(16).padStart(2, '0')).join('');
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    const stick = url.pathname === '/far/stick';
    if (stick || url.pathname === '/far/app') {
      const id = url.searchParams.get(stick ? 'id' : 'stick') || '';
      if (!STICK_ID.test(id)) return json({ ok: false, error: 'bad' }, 400);
      if ((request.headers.get('upgrade') || '').toLowerCase() !== 'websocket') return json({ ok: false, error: 'upgrade' }, 426);
      return env.FAR.get(env.FAR.idFromName(id)).fetch(request);
    }
    if (url.pathname === '/far/presence' && request.method === 'POST') return presence(request, env);
    return json({ ok: false, error: 'notFound' }, 404);
  },
};

// {"key": the phone's signing key, "at": its clock in seconds, "ids": [stick ids], "sig": its
// signature over presenceProof(at, ids)}. Answers {"ok":true,"on":[the ids that have a line open
// and name this phone]}. A stick that does not name the phone reads the same as one that is off.
async function presence(request, env) {
  let q;
  try {
    const text = await request.text();
    if (text.length > 4096) return json({ ok: false, error: 'bad' }, 400);
    q = JSON.parse(text);
  } catch {
    return json({ ok: false, error: 'bad' }, 400);
  }
  const ids = Array.isArray(q && q.ids) ? q.ids : null;
  if (!ids || !ids.length || ids.length > MAX_IDS || !ids.every((id) => typeof id === 'string' && STICK_ID.test(id)) || !isKey(q.key) || !Number.isInteger(q.at)) {
    return json({ ok: false, error: 'bad' }, 400);
  }
  if (Math.abs(Date.now() / 1000 - q.at) > FRESH_S) return json({ ok: false, error: 'clock', now: Math.floor(Date.now() / 1000) }, 401);
  if (!(await signedBy(q.key, presenceProof(q.at, ids), q.sig))) return json({ ok: false, error: 'sig' }, 401);
  const answers = await Promise.all([...new Set(ids)].map(async (id) => {
    const r = await env.FAR.get(env.FAR.idFromName(id)).fetch('https://far/has?key=' + encodeURIComponent(q.key));
    return r.status === 200 ? id : null;
  }));
  return json({ ok: true, on: answers.filter(Boolean) });
}

// One stick's lines. What is known about a line travels with the line (its attachment), so it is
// still there when this object wakes from sleep:
//   a stick's   { r: 's', id, n: the value to sign, at }   then   { r: 's', id, ok: true, phones: [keys] }
//   a phone's   { r: 'p', id, n, at }                      then   { r: 'p', id, ok: true, pid, key }
export class Far {
  constructor(state) {
    this.state = state;
  }

  lines(role) {
    const out = [];
    for (const ws of this.state.getWebSockets(role)) {
      const a = ws.deserializeAttachment();
      if (a && !a.gone) out.push([ws, a]);
    }
    return out;
  }
  // The stick's line, once it has proved who it is.
  stick() {
    return this.lines('s').find(([, a]) => a.ok) || null;
  }
  say(ws, message) {
    try { ws.send(JSON.stringify(message)); } catch { /* that line has just gone */ }
  }
  // Closes a line. It is marked first, so that it counts for nothing while the closing completes.
  shut(ws, code, why) {
    try {
      const a = ws.deserializeAttachment();
      ws.serializeAttachment({ ...a, ok: false, gone: true });
    } catch { /* nothing to mark */ }
    try { ws.close(code, why); } catch { /* already closed */ }
  }

  async fetch(request) {
    const url = new URL(request.url);
    if (url.pathname === '/has') {
      const line = this.stick();
      return new Response(null, { status: line && line[1].phones.includes(url.searchParams.get('key')) ? 200 : 404 });
    }
    const role = url.pathname === '/far/stick' ? 's' : 'p';
    const id = url.searchParams.get(role === 's' ? 'id' : 'stick');
    if (role === 'p' && !this.stick()) return json({ ok: false, error: 'offline' }, 404);
    const pair = new WebSocketPair();
    const n = toBase64(crypto.getRandomValues(new Uint8Array(16)));
    this.state.acceptWebSocket(pair[1], [role]);
    pair[1].serializeAttachment({ r: role, id, n, at: Date.now() });
    this.say(pair[1], { t: 'who', n });
    if (!(await this.state.storage.getAlarm())) await this.state.storage.setAlarm(Date.now() + PROVE_MS);
    return new Response(null, { status: 101, webSocket: pair[0] });
  }

  async webSocketMessage(ws, message) {
    if (typeof message !== 'string' || message.length > MAX_FRAME) return this.shut(ws, 1009, 'tooLong');
    let m;
    try { m = JSON.parse(message); } catch { m = null; }
    const a = ws.deserializeAttachment();
    if (a && a.gone) return;
    if (!a || !m || typeof m !== 'object') return this.shut(ws, 1007, 'bad');
    if (a.r === 's') return this.fromStick(ws, a, m);
    return this.fromPhone(ws, a, m);
  }

  async fromStick(ws, a, m) {
    if (!a.ok) {
      // {"t":"me","key":its public key,"sig":its signature over stickProof,"phones":[keys]}
      if (m.t !== 'me' || !isKey(m.key) || !phoneList(m.phones)) return this.shut(ws, 1007, 'bad');
      if (!(await signedBy(m.key, stickProof(a.id, a.n), m.sig))) return this.shut(ws, 4401, 'sig');
      const known = await this.state.storage.get('key');
      if (known && known !== m.key) return this.shut(ws, 4403, 'otherKey');
      if (!known) await this.state.storage.put('key', m.key);
      // A stick that connects again has started afresh: its old line and the sessions on it are over.
      for (const [old, o] of this.lines('s')) if (old !== ws && o.ok) this.shut(old, 4409, 'replaced');
      for (const [phone] of this.lines('p')) this.shut(phone, 4410, 'stickGone');
      ws.serializeAttachment({ r: 's', id: a.id, ok: true, phones: m.phones });
      return this.say(ws, { t: 'ok' });
    }
    if (m.t === 'phones') {
      // the list changed while the line was open: a phone that was dropped loses its line at once
      if (!phoneList(m.phones)) return this.shut(ws, 1007, 'bad');
      ws.serializeAttachment({ ...a, phones: m.phones });
      for (const [phone, p] of this.lines('p')) if (p.ok && !m.phones.includes(p.key)) this.shut(phone, 4403, 'forgotten');
      return;
    }
    if (m.t === 'to' && typeof m.p === 'string' && typeof m.m === 'string') {
      const phone = this.lines('p').find(([, p]) => p.ok && p.pid === m.p);
      if (phone) this.say(phone[0], { t: 'm', m: m.m });
    }
  }

  async fromPhone(ws, a, m) {
    const line = this.stick();
    if (!line) return this.shut(ws, 4410, 'stickGone');
    const [stick, s] = line;
    if (!a.ok) {
      // {"t":"me","key":the key it signs with,"sig":its signature over phoneProof}
      if (m.t !== 'me' || !isKey(m.key)) return this.shut(ws, 1007, 'bad');
      if (!s.phones.includes(m.key)) return this.shut(ws, 4403, 'unknown');
      if (!(await signedBy(m.key, phoneProof(a.id, a.n), m.sig))) return this.shut(ws, 4401, 'sig');
      const pid = await phoneId(m.key);
      for (const [old, p] of this.lines('p')) if (old !== ws && p.ok && p.pid === pid) this.shut(old, 4409, 'replaced');
      ws.serializeAttachment({ r: 'p', id: a.id, ok: true, pid, key: m.key });
      this.say(stick, { t: 'open', p: pid });
      return this.say(ws, { t: 'ok' });
    }
    if (m.t === 'm' && typeof m.m === 'string') this.say(stick, { t: 'from', p: a.pid, m: m.m });
  }

  // The other end closed a line, or it broke. (A line this object closed itself is marked gone,
  // and what follows from that was done then.)
  async webSocketClose(ws, code) {
    const a = ws.deserializeAttachment();
    this.shut(ws, code >= 3000 && code < 5000 ? code : 1000, '');
    if (!a || !a.ok) return;
    if (a.r === 's') {
      for (const [phone] of this.lines('p')) this.shut(phone, 4410, 'stickGone');
    } else {
      const line = this.stick();
      if (line) this.say(line[0], { t: 'shut', p: a.pid });
    }
  }
  async webSocketError(ws) {
    return this.webSocketClose(ws, 1011);
  }

  // Closes lines that never proved who they were.
  async alarm() {
    const now = Date.now();
    let waiting = false;
    for (const role of ['s', 'p']) {
      for (const [ws, a] of this.lines(role)) {
        if (a.ok) continue;
        if (now - a.at >= PROVE_MS) this.shut(ws, 4408, 'slow');
        else waiting = true;
      }
    }
    if (waiting) await this.state.storage.setAlarm(now + PROVE_MS);
  }
}

function phoneList(list) {
  return Array.isArray(list) && list.length <= MAX_PHONES && list.every(isKey);
}
