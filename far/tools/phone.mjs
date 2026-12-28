// A phone for the bench: is let in by a real stick at home and talks to it through the relay, the
// way the iPhone app will. Its keys and the sticks it knows live in one file that is NOT part of
// this repository (--file, or far-phone.json in the folder it is run from). Whoever has that file
// controls those sticks, so keep it where the keys of a phone would be.
//
//   node phone.mjs link <stick's address at home> [--code 204] [--label "Bench"]
//       asks the stick to show its linking colors and answers. They are three of 0 red, 1 yellow,
//       2 green, 3 blue, 4 pink, 5 white, bottom first. Without --code it asks for them (a bench
//       build of the firmware tells them itself).
//   node phone.mjs sticks                      which of its sticks can be reached right now
//   node phone.mjs send '<command>' [--stick <id>] [--times 5]
//       sends a command through the relay and times the stick's answer
//   node phone.mjs hello [--stick <id>]        asks for the whole state and says how big it is
//   node phone.mjs listen [--stick <id>] [--seconds 30]    prints what the stick tells its phones
//   node phone.mjs forget <stick's address at home> [--stick <id>]
import { existsSync, readFileSync, writeFileSync } from 'node:fs';
import { createInterface } from 'node:readline/promises';
import { b64, keyPair, phoneId, unb64 } from '../lib/wire.mjs';
import { PretendPhone } from './pretend.mjs';

const args = process.argv.slice(2);
const option = (name, fallback) => { const i = args.indexOf('--' + name); return i < 0 ? fallback : args.splice(i, 2)[1]; };
const file = option('file', 'far-phone.json');
const relay = option('relay', 'https://sticks.party').replace(/\/$/, '');
const [verb, what] = args;

const pack = (pair) => ({ priv: b64(pair.priv), pub: b64(pair.pub) });
const unpack = (pair) => ({ priv: unb64(pair.priv), pub: unb64(pair.pub) });
let book = existsSync(file) ? JSON.parse(readFileSync(file, 'utf8')) : null;
if (!book) book = { sign: pack(keyPair()), agree: pack(keyPair()), sticks: {} };
const save = () => writeFileSync(file, JSON.stringify(book, null, 2) + '\n', { mode: 0o600 });
const phone = () => new PretendPhone({ sign: unpack(book.sign), agree: unpack(book.agree) });
const stickId = () => {
  const id = option('stick', Object.keys(book.sticks)[0]);
  if (!id || !book.sticks[id]) throw new Error('no such stick');
  return id;
};
const line = async () => {
  const id = stickId(), p = phone();
  const t = performance.now();
  const r = await p.connect(relay, { id, agree: unb64(book.sticks[id].agree) });
  if (typeof r === 'number') throw new Error('the relay closed the line: ' + r);
  return { p, id, ms: Math.round(performance.now() - t) };
};
const post = async (address, path, body) => (await fetch(`http://${address}${path}`, { method: 'POST', body: body ? JSON.stringify(body) : undefined })).json();

if (verb === 'link') {
  const started = await post(what, '/api/link', { action: 'show' });
  if (!started.ok) { console.log('the stick says:', started); process.exit(1); }
  let code = option('code');
  if (!code) code = (await (await fetch(`http://${what}/api/link`)).json()).code;
  if (!code) {
    const ask = createInterface({ input: process.stdin, output: process.stdout });
    code = (await ask.question('The three colors, bottom first (0 red, 1 yellow, 2 green, 3 blue, 4 pink, 5 white): ')).trim();
    ask.close();
  }
  const t = performance.now();
  const answer = await post(what, '/api/link', { action: 'answer', code, far: { sign: book.sign.pub, agree: book.agree.pub, label: option('label', 'Bench phone') } });
  const r = answer.far || {};
  if (!r.id) { console.log('the stick says:', answer); process.exit(1); }
  book.sticks[r.id] = { sign: r.sign, agree: r.agree };
  save();
  console.log(`let in by ${r.id} as phone ${r.phone} in ${Math.round(performance.now() - t)} ms`);
} else if (verb === 'forget') {
  const id = stickId();
  const r = await (await fetch(`http://${what}/api/far/${phoneId(unb64(book.sign.pub))}`, { method: 'DELETE' })).json();
  if (r.ok) { delete book.sticks[id]; save(); }
  console.log(r);
} else if (verb === 'sticks') {
  console.log(await phone().presence(relay, Object.keys(book.sticks)));
} else if (verb === 'send') {
  const times = Number(option('times', 1)), command = JSON.parse(what);
  const { p, ms } = await line();
  console.log(`line and session in ${ms} ms`);
  for (let i = 1; i <= times; i++) {
    const seq = Date.now() % 1000000 + i, t = performance.now();
    p.send({ ...command, seq });
    const answer = await p.next((m) => (m.t === 'ack' || m.t === 'nack') && m.seq === seq);
    console.log(`${answer.t}${answer.why ? ' (' + answer.why + ')' : ''} in ${Math.round(performance.now() - t)} ms`);
    if (i < times) await new Promise((done) => setTimeout(done, 700));
  }
  await new Promise((done) => setTimeout(done, 400));
  console.log('also heard:', p.got.filter((m) => m.t !== 'ack' && m.t !== 'nack').map((m) => m.t).join(', ') || 'nothing');
  await p.close();
} else if (verb === 'hello') {
  const { p, ms } = await line();
  const t = performance.now();
  p.send({ t: 'hello', c: 'bench0000001' });
  const state = await p.next((m) => m.t === 'hello' || m.t === 'busy', 15000);
  console.log(`line and session in ${ms} ms; ${state.t} in ${Math.round(performance.now() - t)} ms, ${JSON.stringify(state).length} characters`);
  if (state.system) console.log(`scene: ${JSON.stringify(state.system.scene)}; sticks listed: ${(state.system.sticks || []).length}`);
  await p.close();
} else if (verb === 'listen') {
  const seconds = Number(option('seconds', 30));
  const { p } = await line();
  p.send({ t: 'hello', c: 'bench0000001' });
  const began = Date.now();
  let shown = 0;
  while (Date.now() - began < seconds * 1000) {
    await new Promise((done) => setTimeout(done, 250));
    for (; shown < p.got.length; shown++) console.log(((Date.now() - began) / 1000).toFixed(1), p.got[shown].t, JSON.stringify(p.got[shown]).length);
  }
  await p.close();
} else {
  console.log('link, sticks, send, hello, listen or forget: see the top of this file');
}
