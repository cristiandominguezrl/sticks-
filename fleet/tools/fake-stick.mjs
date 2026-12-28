#!/usr/bin/env node
// A pretend stick, to try the check-in address without touching a real one. It makes itself a key
// (kept in a file, so it stays the same stick from run to run), signs a check-in as the firmware
// does and sends it the way the firmware does: HTTP/1.0 over a plain socket.
//   node fleet/tools/fake-stick.mjs --id 0000000000aa [--host sticks.party] [--port 80] [--state /tmp/fake-stick.json]
// Never give it the id of a real stick: the server would remember this key as that stick's.
import { connect } from 'node:net';
import { existsSync, readFileSync, writeFileSync } from 'node:fs';

const args = process.argv.slice(2);
const arg = (name, fallback) => (args.includes(name) ? args[args.indexOf(name) + 1] : fallback);
const id = arg('--id'), host = arg('--host', 'sticks.party'), port = Number(arg('--port', '80'));
if (!id || !/^[0-9a-f]{12}$/.test(id)) { console.error('usage: fake-stick.mjs --id <12 hex digits, not a real stick>'); process.exit(2); }
const stateFile = arg('--state', `/tmp/fake-stick-${id}.json`);

const b64 = (bytes) => Buffer.from(bytes).toString('base64');
let state = existsSync(stateFile) ? JSON.parse(readFileSync(stateFile, 'utf8')) : null;
if (!state) {
  const pair = await crypto.subtle.generateKey({ name: 'ECDSA', namedCurve: 'P-256' }, true, ['sign', 'verify']);
  state = { jwk: await crypto.subtle.exportKey('jwk', pair.privateKey), key: b64(new Uint8Array(await crypto.subtle.exportKey('raw', pair.publicKey)).slice(1)), seq: 0, on: 0, started: Date.now() };
}
const priv = await crypto.subtle.importKey('jwk', state.jwk, { name: 'ECDSA', namedCurve: 'P-256' }, false, ['sign']);
const up = Math.round((Date.now() - state.started) / 1000);
if (args.includes('--seq')) state.seq = Number(arg('--seq')) - 1;
const body = JSON.stringify({ v: 1, id, seq: ++state.seq, fw: '0.0.0-fake', slot: 0, group: 'main', leds: 60, channel: 'stable', release: false, up, rssi: -50, heap: 80000, heapMin: 46000,
  log: { on: state.on + up, lit: Math.round((state.on + up) / 2), fx: Math.round((state.on + up) / 2), song: 0, game: 0, desk: 0, starts: { power: 1, restart: 0, crash: 0, brownout: 0, other: 0 }, last: 'power' } });
const sig = b64(new Uint8Array(await crypto.subtle.sign({ name: 'ECDSA', hash: 'SHA-256' }, priv, new TextEncoder().encode(body))));
writeFileSync(stateFile, JSON.stringify(state));

const socket = connect(port, host, () => {
  socket.write(`POST /fleet/checkin HTTP/1.0\r\nHost: ${host}\r\nContent-Type: application/json\r\nContent-Length: ${Buffer.byteLength(body)}\r\n` +
    `X-Sticks-Key: ${state.key}\r\nX-Sticks-Sig: ${sig}\r\nConnection: close\r\n\r\n${body}`);
});
let reply = '';
socket.setTimeout(10000, () => { console.error('no answer in 10 s'); socket.destroy(); process.exit(1); });
socket.on('data', (d) => { reply += d; });
socket.on('error', (e) => { console.error(`could not connect: ${e.message}`); process.exit(1); });
socket.on('close', () => {
  const [head, ...rest] = reply.split('\r\n\r\n');
  console.log(`seq ${state.seq}: ${head.split('\r\n')[0]}  ${rest.join('\r\n\r\n').trim()}`);
  process.exit(/^HTTP\/1\.[01] 200/.test(head) ? 0 : 1);
});
