// The relay's checks, on this computer: node far/test/relay.test.mjs
// The worker runs as it is, on a stand-in for the part of Cloudflare it uses (lines that can be
// accepted, tagged and given an attachment, a small store, an alarm). Sticks and phones are played
// with lib/wire.mjs, so every signature here is a real one.
import { keyPair, signText, stickProof, phoneProof, presenceProof, phoneId, b64 } from '../lib/wire.mjs';

// --- the stand-in ---
class Line {
  constructor() { this.got = []; this.closed = null; this.att = null; this.tags = []; }
  send(text) { if (this.closed) throw new Error('closed'); this.got.push(JSON.parse(text)); }
  close(code, why) { if (!this.closed) this.closed = { code, why }; }
  serializeAttachment(a) { this.att = structuredClone(a); }
  deserializeAttachment() { return structuredClone(this.att); }
  last() { return this.got[this.got.length - 1]; }
}
globalThis.WebSocketPair = class { constructor() { this[1] = new Line(); this[0] = { server: this[1] }; } };
const RealResponse = globalThis.Response;
globalThis.Response = class extends RealResponse {       // Node's own refuses status 101
  constructor(body, init = {}) {
    if (init.status !== 101) { super(body, init); return; }
    super(null, { status: 200 });
    Object.defineProperty(this, 'status', { value: 101 });
    this.webSocket = init.webSocket;
  }
};
class State {
  constructor() {
    this.all = []; this.kv = new Map(); this.alarmAt = null;
    this.storage = {
      get: async (k) => this.kv.get(k), put: async (k, v) => { this.kv.set(k, v); },
      getAlarm: async () => this.alarmAt, setAlarm: async (t) => { this.alarmAt = t; },
    };
  }
  acceptWebSocket(ws, tags) { ws.tags = tags; this.all.push(ws); }
  // a line the object closed is still listed for a moment on Cloudflare: here it stays listed for good
  getWebSockets(tag) { return this.all.filter((ws) => !ws.left && (!tag || ws.tags.includes(tag))); }
}

const { default: worker, Far } = await import('../worker.js');
const objects = new Map();
const env = {
  FAR: {
    idFromName: (name) => name,
    get: (name) => {
      if (!objects.has(name)) { const state = new State(); objects.set(name, { state, far: new Far(state) }); }
      return { fetch: (r) => objects.get(name).far.fetch(typeof r === 'string' ? new Request(r) : r) };
    },
  },
};

let fails = 0;
const expect = (ok, what) => { console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); if (!ok) fails++; };

const ID = 'f1ee70000003', OTHER = 'f1ee70000004';
const far = (id) => objects.get(id).far;
async function connect(path, upgrade = true) {
  const r = await worker.fetch(new Request('http://sticks.party' + path, upgrade ? { headers: { upgrade: 'websocket' } } : {}), env);
  return r.status === 101 ? r.webSocket.server : r;
}
const tell = (id, ws, m) => far(id).webSocketMessage(ws, typeof m === 'string' ? m : JSON.stringify(m));
async function hangUp(id, ws, code = 1006) { await far(id).webSocketClose(ws, code, '', false); ws.left = true; }

const stickKey = keyPair(), phoneA = keyPair(), phoneB = keyPair(), stranger = keyPair();
const key = (pair) => b64(pair.pub);
const sig = (pair, text) => b64(signText(pair, text));

// A stick's line, proved. `phones`: the key pairs it names.
async function stickOn(id, pair, phones) {
  const ws = await connect(`/far/stick?id=${id}`);
  await tell(id, ws, { t: 'me', key: key(pair), sig: sig(pair, stickProof(id, ws.got[0].n)), phones: phones.map(key) });
  return ws;
}
async function phoneOn(id, pair) {
  const ws = await connect(`/far/app?stick=${id}`);
  if (!(ws instanceof Line)) return ws;
  await tell(id, ws, { t: 'me', key: key(pair), sig: sig(pair, phoneProof(id, ws.got[0].n)) });
  return ws;
}

// --- getting a line ---
let r = await connect('/far/stick?id=nothex');
expect(r.status === 400, 'a line for something that is not a stick id is refused');
r = await connect(`/far/stick?id=${ID}`, false);
expect(r.status === 426, 'so is a plain request where a WebSocket is meant');
r = await connect('/far/elsewhere');
expect(r.status === 404, 'and an address the relay does not have');
r = await connect(`/far/app?stick=${ID}`);
expect(r.status === 404 && (await r.json()).error === 'offline', 'a phone is told a stick is offline before it gets a line');

let stick = await connect(`/far/stick?id=${ID}`);
expect(stick.got[0].t === 'who' && Buffer.from(stick.got[0].n, 'base64').length === 16, 'a stick is asked who it is, with 16 fresh random bytes');
r = await connect(`/far/app?stick=${ID}`);
expect(r.status === 404, 'a stick that has not proved itself is still offline to phones');
await tell(ID, stick, { t: 'me', key: key(stickKey), sig: sig(stickKey, stickProof(OTHER, stick.got[0].n)), phones: [] });
expect(stick.closed && stick.closed.code === 4401, 'a signature over another stick id is turned away');
stick = await connect(`/far/stick?id=${ID}`);
const stale = stick.got[0].n;
await tell(ID, stick, { t: 'me', key: key(stickKey), sig: sig(stickKey, stickProof(ID, 'AAAAAAAAAAAAAAAAAAAAAA==')), phones: [] });
expect(stick.closed && stick.closed.code === 4401, 'and one over another random value');
stick = await connect(`/far/stick?id=${ID}`);
await tell(ID, stick, { t: 'me', key: key(stickKey), sig: sig(stickKey, stickProof(ID, stale)), phones: [] });
expect(stick.closed && stick.closed.code === 4401, 'and one made for an earlier line');
stick = await connect(`/far/stick?id=${ID}`);
await tell(ID, stick, { t: 'to', p: 'x', m: 'x' });
expect(stick.closed && stick.closed.code === 1007, 'a line that talks before it proved itself is closed');
expect(!objects.get(ID).state.kv.has('key'), 'none of that is remembered');

stick = await stickOn(ID, stickKey, [phoneA]);
expect(stick.last().t === 'ok' && !stick.closed, 'a stick that signs the value with its own key gets its line');
expect(objects.get(ID).state.kv.get('key') === key(stickKey), "and the relay remembers that stick's key");
const thief = await stickOn(ID, stranger, [stranger]);
expect(thief.closed && thief.closed.code === 4403 && !stick.closed, "another key under that stick's id is turned away, and the stick keeps its line");

// --- phones ---
let phone = await connect(`/far/app?stick=${ID}`);
expect(phone.got[0].t === 'who', 'a phone is asked who it is');
await tell(ID, phone, { t: 'me', key: key(stranger), sig: sig(stranger, phoneProof(ID, phone.got[0].n)) });
expect(phone.closed && phone.closed.code === 4403, 'a phone the stick did not name is turned away');
phone = await connect(`/far/app?stick=${ID}`);
await tell(ID, phone, { t: 'me', key: key(phoneA), sig: sig(stranger, phoneProof(ID, phone.got[0].n)) });
expect(phone.closed && phone.closed.code === 4401, "so is one that claims a named phone's key without its signature");
expect(!stick.got.some((m) => m.t === 'open'), 'the stick hears of neither');
phone = await phoneOn(ID, phoneA);
const pidA = phoneId(phoneA.pub);
expect(phone.last().t === 'ok' && stick.last().t === 'open' && stick.last().p === pidA, 'a named phone that signs gets a line, and the stick is told which phone came');

await tell(ID, phone, { t: 'm', m: 'c2VhbGVk' });
expect(stick.last().t === 'from' && stick.last().p === pidA && stick.last().m === 'c2VhbGVk', "a phone's frame reaches the stick as it was sent, with the phone's name");
await tell(ID, stick, { t: 'to', p: pidA, m: 'YW5zd2Vy' });
expect(phone.last().t === 'm' && phone.last().m === 'YW5zd2Vy', "the stick's frame reaches that phone");
const before = phone.got.length;
await tell(ID, stick, { t: 'to', p: '0000000000000000', m: 'x' });
expect(phone.got.length === before, 'a frame for a phone that is not there goes nowhere');
await tell(ID, phone, 'x'.repeat(24577));
expect(phone.closed && phone.closed.code === 1009, 'a frame longer than a sealed message can be closes the line');
expect(stick.last().t === 'from', 'and is not passed on');

// two phones, and one phone twice
phone = await phoneOn(ID, phoneA);
await tell(ID, stick, { t: 'phones', phones: [key(phoneA), key(phoneB)] });
const second = await phoneOn(ID, phoneB);
await tell(ID, stick, { t: 'to', p: phoneId(phoneB.pub), m: 'Zm9yIEI=' });
expect(second.last().m === 'Zm9yIEI=' && phone.last().t === 'ok', 'with two phones on, a frame goes to the one it is for');
const again = await phoneOn(ID, phoneA);
expect(phone.closed && phone.closed.code === 4409 && again.last().t === 'ok', "a phone's newer line replaces its older one");
const opens = stick.got.filter((m) => m.t === 'open' && m.p === pidA).length;
await hangUp(ID, phone, 4409);
expect(stick.last().t !== 'shut' && opens === 3, 'and the stick is not told that phone left');
await hangUp(ID, again);
expect(stick.last().t === 'shut' && stick.last().p === pidA, 'when a phone goes, the stick is told');

// the stick drops a phone
phone = await phoneOn(ID, phoneA);
await tell(ID, stick, { t: 'phones', phones: [key(phoneB)] });
expect(phone.closed && phone.closed.code === 4403 && !second.closed, 'a phone the stick stops naming loses its line at once, and the other keeps its own');
r = await phoneOn(ID, phoneA);
expect(r.closed && r.closed.code === 4403, 'and cannot come back');
await tell(ID, stick, { t: 'phones', phones: new Array(9).fill(key(phoneB)) });
expect(stick.closed && stick.closed.code === 1007, 'a stick may name eight phones, not nine');
await hangUp(ID, stick, 1007);

// --- the stick goes, and comes back ---
stick = await stickOn(ID, stickKey, [phoneA, phoneB]);
phone = await phoneOn(ID, phoneA);
const newer = await stickOn(ID, stickKey, [phoneA]);
expect(stick.closed && stick.closed.code === 4409 && phone.closed && phone.closed.code === 4410, "a stick that connects again replaces its old line, and the phones on it are told the stick's line is gone");
phone = await phoneOn(ID, phoneA);
await hangUp(ID, stick, 4409);
expect(!phone.closed && newer.last().t === 'open', 'the old line closing afterwards does not disturb the new one');
r = await phoneOn(ID, phoneB);
expect(r.closed && r.closed.code === 4403, 'the new line counts with its own list of phones');
await hangUp(ID, newer);
expect(phone.closed && phone.closed.code === 4410, "when the stick's line breaks, its phones are told");
r = await connect(`/far/app?stick=${ID}`);
expect(r.status === 404, 'and the stick is offline again');
expect(objects.get(ID).state.kv.size === 1, "all the relay kept is the stick's own key: nothing about a phone");

// --- lines that never say who they are ---
const quiet = await connect(`/far/stick?id=${OTHER}`);
const state = objects.get(OTHER).state;
expect(state.alarmAt > Date.now() && state.alarmAt <= Date.now() + 15000, 'a new line sets a clock');
await far(OTHER).alarm();
expect(!quiet.closed, 'a line that is still within its time stays');
quiet.att = { ...quiet.att, at: Date.now() - 16000 };
const proved = await stickOn(OTHER, stickKey, [phoneA]);
await far(OTHER).alarm();
expect(quiet.closed && quiet.closed.code === 4408 && !proved.closed, 'one that has not proved itself in 15 seconds is closed, and a proved one is left alone');

// --- how long a message may be ---
// (the alarm test above left a proved stick on OTHER: it names phoneA)
const reader = await phoneOn(OTHER, phoneA);
const had = reader.got.length;
await tell(OTHER, proved, { t: 'to', p: pidA, m: 'A'.repeat(21900) });
expect(!proved.closed && reader.got.length === had + 1 && reader.last().m.length === 21900, 'the longest message a stick sends, a sealed 16 KB text, goes through');
await tell(OTHER, proved, { t: 'to', p: pidA, m: 'A'.repeat(24600) });
expect(proved.closed && proved.closed.code === 1009, 'and a line that sends more than that is closed');
await stickOn(OTHER, stickKey, [phoneA]);

// --- which sticks can be reached ---
const ask = async (pair, ids, at = Math.floor(Date.now() / 1000), signer = pair) =>
  worker.fetch(new Request('https://sticks.party/far/presence', { method: 'POST', body: JSON.stringify({ key: key(pair), at, ids, sig: sig(signer, presenceProof(at, ids)) }) }), env);
stick = await stickOn(ID, stickKey, [phoneA]);
r = await ask(phoneA, [ID, OTHER, 'f1ee70000099']);
let answer = await r.json();
expect(r.status === 200 && answer.on.join() === [ID, OTHER].join(), 'a phone learns which of its sticks have a line open');
r = await ask(phoneB, [ID, OTHER]);
answer = await r.json();
expect(r.status === 200 && answer.on.length === 0, 'a phone no stick names learns nothing: every stick reads as off');
r = await ask(phoneA, [ID], undefined, stranger);
expect(r.status === 401, "a question signed by someone else is refused");
r = await ask(phoneA, [ID], Math.floor(Date.now() / 1000) - 600);
expect(r.status === 401 && (await r.json()).error === 'clock', 'so is one signed ten minutes ago');
r = await ask(phoneA, new Array(33).fill(ID));
expect(r.status === 400, 'and one about more than 32 sticks');
r = await worker.fetch(new Request('https://sticks.party/far/presence', { method: 'POST', body: '{' }), env);
expect(r.status === 400, 'and one that is not JSON');

console.log(fails ? `${fails} FAILED` : 'all passed');
process.exit(fails ? 1 : 0);
