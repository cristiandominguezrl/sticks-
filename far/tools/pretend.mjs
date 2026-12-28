// A pretend stick and a pretend phone that talk through a relay over real WebSockets, the way the
// firmware and the app do. test/live.mjs runs them against a relay on this computer, or against
// the real one after a deploy. Never give the pretend stick a real stick's id: the relay
// remembers the first key it sees for an id, and the real stick would then be turned away.
import { PhoneSession, StickSession, b64, keyPair, phoneId, phoneProof, presenceProof, sharedSecret, signText, stickProof, unb64 } from '../lib/wire.mjs';

const wsBase = (base) => base.replace(/^http/, 'ws');
function once(target, check, ms, what) {
  return new Promise((resolve, reject) => {
    const timer = setTimeout(() => reject(new Error('no ' + what + ' in ' + ms + ' ms')), ms);
    target.waiting.push((m) => { if (!check(m)) return false; clearTimeout(timer); resolve(m); return true; });
  });
}
function listen(self, ws, onMessage) {
  self.waiting = [];
  self.closed = new Promise((resolve) => ws.addEventListener('close', (e) => { self.gone = e.code; resolve(e.code); }));
  ws.addEventListener('message', (e) => {
    const m = JSON.parse(e.data);
    const out = onMessage(m) || m;
    self.waiting = self.waiting.filter((w) => !w(out));
  });
}

export class PretendStick {
  // `phones`: [{ sign: public key, agree: public key }], the phones it was "paired" with
  constructor(id, phones = []) { this.id = id; this.sign = keyPair(); this.agree = keyPair(); this.phones = phones; this.sessions = new Map(); this.asked = []; }
  secretFor(pid) { const p = this.phones.find((x) => phoneId(x.sign) === pid); return p && sharedSecret(this.agree.priv, p.agree); }
  async connect(base) {
    const ws = this.ws = new WebSocket(`${wsBase(base)}/far/stick?id=${this.id}`);
    listen(this, ws, (m) => {
      if (m.t === 'who') ws.send(JSON.stringify({ t: 'me', key: b64(this.sign.pub), sig: b64(signText(this.sign, stickProof(this.id, m.n))), phones: this.phones.map((p) => b64(p.sign)) }));
      if (m.t === 'open') {
        const secret = this.secretFor(m.p);
        if (!secret) return;
        const s = new StickSession(secret);
        this.sessions.set(m.p, s);
        ws.send(JSON.stringify({ t: 'to', p: m.p, m: b64(s.hello()) }));
      }
      if (m.t === 'shut') this.sessions.delete(m.p);
      if (m.t === 'from') {
        const s = this.sessions.get(m.p);
        const text = s && s.take(unb64(m.m));
        if (text) {
          // answers a command the way a stick does: an ack with the command's seq
          const ask = JSON.parse(text);
          this.asked.push(ask);
          this.tell(m.p, { t: 'ack', seq: ask.seq });
          return { t: 'asked', ask };
        }
      }
    });
    await once(this, (m) => m.t === 'ok', 8000, 'ok for the stick');
    return this;
  }
  tell(pid, message) { this.ws.send(JSON.stringify({ t: 'to', p: pid, m: b64(this.sessions.get(pid).seal(JSON.stringify(message))) })); }
  named(phones) { this.phones = phones; this.ws.send(JSON.stringify({ t: 'phones', phones: phones.map((p) => b64(p.sign)) })); }
  next(check, ms = 8000) { return once(this, check, ms, 'message for the stick'); }
  close() { this.ws.close(); return this.closed; }
}

export class PretendPhone {
  // `keys`: { sign, agree } key pairs to use instead of new ones
  constructor(keys) { this.sign = keys ? keys.sign : keyPair(); this.agree = keys ? keys.agree : keyPair(); this.got = []; }
  get keys() { return { sign: this.sign.pub, agree: this.agree.pub }; }
  get pid() { return phoneId(this.sign.pub); }
  // `stick`: { id, agree: the stick's agreement public key }
  async connect(base, stick) {
    const ws = this.ws = new WebSocket(`${wsBase(base)}/far/app?stick=${stick.id}`);
    const session = this.session = new PhoneSession(sharedSecret(this.agree.priv, stick.agree));
    listen(this, ws, (m) => {
      if (m.t === 'who') ws.send(JSON.stringify({ t: 'me', key: b64(this.sign.pub), sig: b64(signText(this.sign, phoneProof(stick.id, m.n))) }));
      if (m.t === 'ok') ws.send(JSON.stringify({ t: 'm', m: b64(session.hello()) }));
      if (m.t === 'm') {
        const text = session.take(unb64(m.m));
        if (text === '') return { t: 'ready' };
        if (text) { const got = JSON.parse(text); this.got.push(got); return { t: 'got', got }; }
        return { t: 'dropped' };
      }
    });
    const first = await Promise.race([once(this, (m) => m.t === 'ready', 8000, 'session for the phone').catch((e) => e), this.closed]);
    if (first instanceof Error) throw first;
    return typeof first === 'number' ? first : this;          // a number: the code the relay closed the line with
  }
  send(message) { this.ws.send(JSON.stringify({ t: 'm', m: b64(this.session.seal(JSON.stringify(message))) })); }
  next(check, ms = 8000) { return once(this, (m) => m.t === 'got' && check(m.got), ms, 'message for the phone').then((m) => m.got); }
  async presence(base, ids, at = Math.floor(Date.now() / 1000)) {
    const r = await fetch(`${base}/far/presence`, { method: 'POST', body: JSON.stringify({ key: b64(this.sign.pub), at, ids, sig: b64(signText(this.sign, presenceProof(at, ids))) }) });
    return { status: r.status, ...(await r.json()) };
  }
  close() { this.ws.close(); return this.closed; }
}
