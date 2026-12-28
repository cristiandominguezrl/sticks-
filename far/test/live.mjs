// A pretend stick and two pretend phones through a real relay, over real WebSockets:
//   npx wrangler dev --port 8787          in far/, a relay on this computer
//   node far/test/live.mjs http://127.0.0.1:8787
// or, after a deploy, against http://sticks.party. It uses made-up stick ids (they start f1ee7)
// and takes about ten seconds.
import http from 'node:http';
import https from 'node:https';
import { PretendPhone, PretendStick } from '../tools/pretend.mjs';

const base = (process.argv[2] || 'http://127.0.0.1:8787').replace(/\/$/, '');
const run = Date.now().toString(16).slice(-7);
const ID = 'f1ee7' + run, NOBODY = 'f1ee6' + run;
let fails = 0;
const expect = (ok, what) => { console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); if (!ok) fails++; };
const ms = async (work) => { const t = performance.now(); await work(); return Math.round(performance.now() - t); };

const phone = new PretendPhone(), other = new PretendPhone(), stranger = new PretendPhone();
// what a WebSocket client gets when the relay answers without opening a line (fetch cannot ask for one)
const refusal = (path) => new Promise((resolve) => {
  const u = new URL(base + path);
  const q = (u.protocol === 'https:' ? https : http).request(u, { headers: { upgrade: 'websocket', connection: 'Upgrade', 'sec-websocket-key': 'dGhlIHNhbXBsZSBub25jZQ==', 'sec-websocket-version': '13' } });
  q.on('response', (res) => { res.resume(); resolve(res.statusCode); });
  q.on('upgrade', (res, socket) => { socket.destroy(); resolve(101); });
  q.on('error', () => resolve(0));
  q.end();
});
let r = { status: await refusal(`/far/app?stick=${ID}`) };
expect(r && r.status === 404, 'a phone is told the stick is offline while it has no line');

const stick = await new PretendStick(ID, [phone.keys]).connect(base);
expect(true, 'the stick proves who it is and gets its line');
r = await phone.presence(base, [ID, NOBODY]);
expect(r.status === 200 && r.on.join() === ID, 'the phone it names sees it as reachable, and a stick with no line as not');
r = await stranger.presence(base, [ID]);
expect(r.status === 200 && r.on.length === 0, 'a phone it does not name sees nothing');
expect((await stranger.connect(base, { id: ID, agree: stick.agree.pub })) === 4403, 'and is turned away from its line');

await phone.connect(base, { id: ID, agree: stick.agree.pub });
expect(true, 'the named phone gets a line and a session with the stick');
const times = [];
for (let seq = 1; seq <= 5; seq++) {
  times.push(await ms(async () => { phone.send({ t: 'set', target: 'all', set: { brightness: seq / 10 }, seq }); await phone.next((m) => m.t === 'ack' && m.seq === seq); }));
}
expect(stick.asked.length === 5 && stick.asked[4].set.brightness === 0.5, 'five sealed commands reach the stick and are answered');
console.log(`     there and back, ms: ${times.join(', ')}`);
stick.tell(phone.pid, { t: 'scene', scene: { effect: 'aurora' } });
expect((await phone.next((m) => m.t === 'scene')).scene.effect === 'aurora', "the stick's news reaches the phone");

stick.named([phone.keys, other.keys]);
await new Promise((done) => setTimeout(done, 300));
await other.connect(base, { id: ID, agree: stick.agree.pub });
other.send({ t: 'global', set: { on: false }, seq: 9 });
await other.next((m) => m.t === 'ack' && m.seq === 9);
expect(stick.asked[5].t === 'global' && phone.got.every((m) => m.seq !== 9), 'a second phone, named later, has a session of its own');

stick.named([other.keys]);
expect((await phone.closed) === 4403, 'a phone the stick drops loses its line');
const again = await new PretendStick(ID, [other.keys]).connect(base).catch((e) => e);
expect(again instanceof Error || again.gone === 4403 || (await Promise.race([again.closed, new Promise((d) => setTimeout(d, 1500, 0))])) === 4403, "another key under the stick's id is turned away");
expect(!stick.gone, 'and the stick keeps its line');
await stick.close();
expect((await other.closed) === 4410, "when the stick's line closes, its phone is told");
r = await other.presence(base, [ID]);
expect(r.status === 200 && r.on.length === 0, 'and the stick reads as off again');

console.log(fails ? `${fails} FAILED` : 'all passed');
process.exit(fails ? 1 : 0);
