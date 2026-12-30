// Checks the release feed worker on this computer: node firmware/feed/test/feed.test.mjs
// GitHub, the bucket and the release key are stand-ins; nothing here reaches the real site.
import fs from 'node:fs';
import { createHash, generateKeyPairSync, sign, createSign } from 'node:crypto';
import real, { feed, KEY, AUDIENCE, cmp, rawSignature } from '../feed.js';

let fails = 0;
const expect = (ok, what) => { console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); if (!ok) fails++; };
const sha = (b) => createHash('sha256').update(b).digest('hex');
const url64 = (o) => Buffer.from(typeof o === 'string' ? o : JSON.stringify(o)).toString('base64url');

// the release key of this test, and GitHub's
const release = generateKeyPairSync('ec', { namedCurve: 'P-256' });
const github = generateKeyPairSync('rsa', { modulusLength: 2048 });
const stranger = generateKeyPairSync('rsa', { modulusLength: 2048 });
const worker = feed(release.publicKey.export({ type: 'spki', format: 'der' }).toString('base64'));
const signed = (bin, key = release.privateKey) => sign('sha256', bin, key).toString('base64') + '\n';
const firmware = (version, extra = '') => Buffer.concat([Buffer.from([0xe9]), Buffer.from(`fw\0${version}\0slot${extra}`), Buffer.alloc(3000, 7)]);

let files = {};
globalThis.fetch = async (url) => {
  if (url.endsWith('/.well-known/jwks')) return Response.json({ keys: [{ ...github.publicKey.export({ format: 'jwk' }), kid: 'k1' }] });
  const name = url.replace('https://github.com/cristiandominguezrl/sticks-/releases/download/', '');
  return files[name] ? new Response(files[name]) : new Response('', { status: 404 });
};
const attach = (v, bin = firmware(v), sig = signed(bin)) => { files[`v${v}/sticks-${v}.bin`] = bin; files[`v${v}/sticks-${v}.sig`] = sig; return bin; };

function bucket(seed) {
  const all = new Map(Object.entries(seed).map(([k, v]) => [k, Buffer.from(typeof v === 'string' || Buffer.isBuffer(v) ? v : JSON.stringify(v, null, 2))]));
  return {
    all, order: [], meddle: null,
    async get(k) {
      const b = all.get(k); if (!b) return null;
      return { etag: sha(b), size: b.length, json: async () => JSON.parse(b), arrayBuffer: async () => new Uint8Array(b).buffer };
    },
    async head(k) { return all.has(k) ? { size: all.get(k).length } : null; },
    async put(k, v, o = {}) {
      this.meddle?.(k);
      if (o.onlyIf && sha(all.get(k)) !== o.onlyIf.etagMatches) return null;
      const b = Buffer.from(v);
      if (o.sha256 && sha(b) !== Buffer.from(o.sha256).toString('hex')) throw Error('checksum');
      this.order.push(k); all.set(k, b); return { key: k };
    },
    json(k) { return JSON.parse(all.get(k)); },
  };
}
const old = (version, channel = 'stable') => ({ version, date: '2026-12-01', channel, bin: `https://sticks.party/firmware/sticks-${version}.bin`, size: 1, sha256: 'x', sig: 'y', notes: ['old'], github: 'z' });
const site = () => bucket({ 'releases.json': { releases: [old('0.9.9'), old('0.9.8')] }, 'stable.json': old('0.9.9'), 'beta.json': old('0.9.9') });

const claims = (tag, over = {}) => ({
  iss: 'https://token.actions.githubusercontent.com', aud: AUDIENCE, exp: Date.now() / 1000 + 300, nbf: Date.now() / 1000 - 5,
  repository: 'cristiandominguezrl/sticks-', repository_id: '1513440326', event_name: 'release', ref: `refs/tags/${tag}`,
  workflow_ref: `cristiandominguezrl/sticks-/.github/workflows/publish.yml@refs/tags/${tag}`, ...over,
});
const token = (c, key = github.privateKey, head = { alg: 'RS256', kid: 'k1' }) => {
  const text = `${url64(head)}.${url64(c)}`;
  return `${text}.${createSign('RSA-SHA256').update(text).sign(key).toString('base64url')}`;
};
const rel = (v, over = {}) => ({ tag_name: `v${v}`, draft: false, prerelease: false, published_at: '2027-01-02T05:00:00Z', body: 'Intro\n\n- One thing.\r\n* Another.\nnot a note', ...over });
async function call(b, r, { c, t, dry, w = worker, url = AUDIENCE } = {}) {
  b.order = [];
  const res = await w.fetch(new Request(url, { method: 'POST', headers: { authorization: `Bearer ${t ?? token(c ?? claims(r.tag_name))}` }, body: JSON.stringify({ release: r, dry }) }), { FIRMWARE: b });
  return { status: res.status, ...(await res.json()) };
}
const refused = async (what, status, b, ...a) => {
  const before = JSON.stringify([...b.all]);
  const r = await call(b, ...a);
  expect(r.status === status && !r.ok && JSON.stringify([...b.all]) === before, `${what}: refused, nothing changed (${r.status} ${r.error})`);
};

expect(KEY === fs.readFileSync(new URL('../../src/fwkey.h', import.meta.url), 'utf8').match(/^ {2}"([A-Za-z0-9+/=]+)\\n"$/gm).map((l) => l.trim().slice(1, -3)).join(''), 'the key here is the one in the firmware');
expect(cmp('0.9.10', '0.9.9') > 0 && cmp('1.0.0', '0.9.50') > 0, 'versions compare as numbers');
{
  let same = true;
  for (let i = 0; i < 300; i++) {
    const m = Buffer.from([i & 255, i >> 8]);
    const raw = rawSignature(new Uint8Array(sign('sha256', m, release.privateKey)));
    const ok = await crypto.subtle.verify({ name: 'ECDSA', hash: 'SHA-256' }, await crypto.subtle.importKey('spki', release.publicKey.export({ type: 'spki', format: 'der' }), { name: 'ECDSA', namedCurve: 'P-256' }, false, ['verify']), raw, m);
    same &&= ok;
  }
  expect(same, 'signatures of every length are read');
}

// ---------- a release ----------
{
  const b = site(), bin = attach('0.9.10');
  let r = await call(b, rel('0.9.10'), { dry: true });
  expect(r.ok && r.changed.length === 4 && b.order.length === 0, 'a dry run says what would change and changes nothing');
  r = await call(b, rel('0.9.10'));
  expect(r.ok && b.order.join() === 'sticks-0.9.10.bin,releases.json,beta.json,stable.json', 'the file goes first, then the lists');
  const s = b.json('stable.json');
  expect(s.version === '0.9.10' && s.sha256 === sha(bin) && s.size === bin.length && s.channel === 'stable' && s.date === '2027-01-01' && s.notes.join('|') === 'One thing.|Another.' && s.bin.endsWith('/sticks-0.9.10.bin'), 'stable.json is what the sticks read');
  expect(b.json('releases.json').releases.map((x) => x.version).join() === '0.9.10,0.9.9,0.9.8', 'the changelog has it on top, and all the others');
  r = await call(b, rel('0.9.10'));
  expect(r.ok && !r.changed.length, 'again: nothing to change');
  r = await call(b, rel('0.9.10', { body: '- Said better.' }));
  expect(r.ok && r.changed.join() === 'releases.json,beta.json,stable.json' && b.json('stable.json').notes[0] === 'Said better.', 'reworded notes come over');

  attach('0.9.11');
  r = await call(b, rel('0.9.11', { prerelease: true }));
  expect(r.ok && b.json('beta.json').version === '0.9.11' && b.json('stable.json').version === '0.9.10', 'a pre-release goes to test sticks only');
  r = await call(b, rel('0.9.11'));
  expect(r.ok && b.json('stable.json').version === '0.9.11' && b.json('releases.json').releases[0].channel === 'stable', 'made a regular release, every stick is offered it');
  r = await call(b, rel('0.9.10', { body: '- Older.' }));
  expect(r.ok && r.changed.join() === 'releases.json' && b.json('stable.json').version === '0.9.11', 'an older release never takes the place of a newer one');

  attach('0.9.11', firmware('0.9.11', 'other'));
  await refused('another file under a version that is out', 409, b, rel('0.9.11'));
}
// ---------- files that must not go on ----------
{
  const b = site();
  attach('0.9.12', firmware('0.9.12'), signed(firmware('0.9.12'), generateKeyPairSync('ec', { namedCurve: 'P-256' }).privateKey));
  await refused('a file signed with another key', 422, b, rel('0.9.12'));
  attach('0.9.12', firmware('0.9.12'), signed(firmware('0.9.12', '!')));
  await refused('a file changed after signing', 422, b, rel('0.9.12'));
  attach('0.9.12', firmware('0.9.7'));
  await refused('an old signed build under a new version', 422, b, rel('0.9.12'));
  attach('0.9.12', firmware('0.9.12'), 'rubbish!');
  await refused('a signature that is not one', 422, b, rel('0.9.12'));
  attach('0.9.12'); delete files['v0.9.12/sticks-0.9.12.sig'];
  await refused('no signature attached', 422, b, rel('0.9.12'));
  attach('0.9.12');
  await refused('a draft', 422, b, rel('0.9.12', { draft: true }));
  await refused('a tag that is not a version', 422, b, rel('x', { tag_name: 'v0.9.12/../v0.9.9' }));
  await refused('the real key does not take the test\'s file', 422, b, rel('0.9.12'), { w: real });
  b.meddle = (k) => { if (k === 'releases.json') b.all.set(k, Buffer.from('{"releases":[{"version":"0.9.9"}]}')); };
  const r = await call(b, rel('0.9.12'));
  expect(r.status === 409 && b.json('stable.json').version === '0.9.9', 'two at once: the second stops before any stick is told');
  const empty = bucket({});
  await refused('a list that cannot be read', 500, empty, rel('0.9.12'));
}
// ---------- callers that must not be listened to ----------
{
  const b = site(), r = rel('0.9.12'); attach('0.9.12');
  const no = (what, status, c, extra = {}) => refused(what, status, b, r, { c: claims('v0.9.12', c), ...extra });
  await refused('no token', 401, b, r, { t: '' });
  await refused('a token somebody else signed', 401, b, r, { t: token(claims('v0.9.12'), stranger.privateKey) });
  await refused('a token with no signature', 401, b, r, { t: `${url64({ alg: 'none', kid: 'k1' })}.${url64(claims('v0.9.12'))}.` });
  await no('another repository', 403, { repository: 'someone/sticks-' });
  await no('a repository that took the name', 403, { repository_id: '1' });
  await no('another workflow', 403, { workflow_ref: 'cristiandominguezrl/sticks-/.github/workflows/checks.yml@refs/heads/main' });
  await no('a token for another service', 401, { aud: 'https://github.com/cristiandominguezrl' });
  await no('an old token', 401, { exp: Date.now() / 1000 - 1 });
  await no('a run for another tag', 403, { ref: 'refs/tags/v0.9.9' });
  await no('a pull request', 403, { event_name: 'pull_request', ref: 'refs/heads/main' });
  await no('a run by hand from a branch', 403, { event_name: 'workflow_dispatch', ref: 'refs/heads/x' });
  await no('plain http', 403, {}, { url: AUDIENCE.replace('https', 'http') });
  const ok = await call(b, r, { c: claims('v0.9.12', { event_name: 'workflow_dispatch', ref: 'refs/heads/main' }), dry: true });
  expect(ok.ok, 'a run by hand from main is listened to');
}
console.log(fails ? `\n${fails} FAILED` : '\nall passed');
process.exit(fails ? 1 : 0);
