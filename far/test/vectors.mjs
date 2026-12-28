// Holds the stick's wire code (firmware/src/farwire.h) against this folder's (lib/wire.mjs), run
// by firmware/test/far/run.sh:
//   node vectors.mjs | far_test --wire | node vectors.mjs --verify
// The first step plays the phone with Node's own crypto and prints what a stick needs to answer:
// keys, both hellos and one sealed message. The stick's code checks the shared secret, opens the
// message and seals an answer. The last step opens that answer as the phone.
import { readFileSync } from 'node:fs';
import { keyPair, sharedSecret, PhoneSession } from '../lib/wire.mjs';

const hex = (b) => Buffer.from(b).toString('hex');
// fixed keys, so both steps of the pipe make the same session
const stick = keyPair(Buffer.from('1f'.repeat(31) + '07', 'hex'));
const phone = keyPair(Buffer.from('5a'.repeat(31) + '11', 'hex'));
const NS = Buffer.from('000102030405060708090a0b0c0d0e0f', 'hex');
const ASK = JSON.stringify({ t: 'set', target: 'all', set: { effect: 'aurora', brightness: 0.4 }, seq: 12 });
// long enough to cross several AES blocks, and not a whole number of them
const ANSWER = JSON.stringify({ t: 'scene', by: 'far', scene: { on: true, effect: 'aurora', color: '#00c8b4', brightness: 0.4, speed: 1 }, note: 'é'.repeat(41) });

const session = new PhoneSession(sharedSecret(phone.priv, stick.pub));
session.mine = Buffer.from('f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff', 'hex');
session.take(Buffer.concat([Buffer.from([1]), NS]));

if (process.argv[2] !== '--verify') {
  console.log(['stickPriv ' + hex(stick.priv), 'stickPub ' + hex(stick.pub), 'phonePub ' + hex(phone.pub), 'secret ' + hex(session.secret),
    'ns ' + hex(NS), 'hello ' + hex(session.hello()), 'ask ' + hex(session.seal(ASK)), 'askText ' + hex(ASK), 'answerText ' + hex(ANSWER)].join('\n'));
} else {
  let fails = 0;
  const expect = (ok, what) => { console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); if (!ok) fails++; };
  const lines = Object.fromEntries(readFileSync(0, 'utf8').trim().split('\n').map((l) => l.split(' ')));
  expect(lines.stick === 'ok', "the stick's code made the same secret, opened the phone's message and refused it a second time");
  const frame = Buffer.from(lines.answer || '', 'hex');
  expect(session.take(frame) === ANSWER, "the phone opens the stick's sealed answer");
  expect(session.take(frame) === null, 'and refuses the same frame a second time');
  const bent = Buffer.from(frame); bent[9] ^= 1;
  const again = new PhoneSession(session.secret); again.mine = session.mine; again.take(Buffer.concat([Buffer.from([1]), NS]));
  expect(again.take(bent) === null && again.take(frame) === ANSWER, 'and one changed by a single bit');
  process.exit(fails ? 1 : 0);
}
