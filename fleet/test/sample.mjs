// Reads one check-in signed by the stick's own code (firmware/test/fleet/run.sh pipes it in: the
// body, the key and the signature, a line each, then a ticket for linking) and puts it through the server's check-in, so the
// two ends are known to agree on the signature and on every field.
import { readFileSync } from 'node:fs';
import worker from '../worker.js';
import { readTicket } from '../links.js';
import { database } from './d1.mjs';

const [body, key, sig, ticket] = readFileSync(0, 'utf8').trim().split('\n');
const env = { DB: database() };
const send = (text, k = key, s = sig) =>
  worker.fetch(new Request('http://sticks.party/fleet/checkin', { method: 'POST', body: text, headers: { 'x-sticks-key': k, 'x-sticks-sig': s } }), env);

let fails = 0;
const expect = (ok, what) => { console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); if (!ok) fails++; };

let r = await send(body);
const answer = await r.text();
expect(r.status === 200 && answer.includes('"ok":true') && /"next":\d+/.test(answer), "the server takes the stick's signed check-in");
const row = env.DB.sql('SELECT * FROM sticks')[0];
expect(row && row.id === 'f1ee70000003' && row.fw === '0.9.42' && row.on_s === 90000 && row.starts_crash === 1 && row.pubkey === key, 'and stores what it said');
r = await send(body.replace('"seq":7', '"seq":8'));
expect(r.status === 401, 'the same check-in changed by one character is refused');
const t = await readTicket(ticket, 1_800_000_000);
expect(!t.error && t.id === 'f1ee70000003' && t.n === 8 && t.slot === 3 && t.key === key, "the server reads the stick's ticket, signed with the same key");
expect((await readTicket(ticket.replace('.8.', '.9.'), 1_800_000_000)).error === 'bad', 'and refuses it with another number');
process.exit(fails ? 1 : 0);
