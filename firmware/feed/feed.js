// Puts a published GitHub release on sticks.party/firmware/, where the sticks, the app and the
// website's changelog look for it. .github/workflows/publish.yml calls it:
//   POST /firmware/publish   {"release": <the release, as GitHub's API gives it>, "dry": false}
//
// Nothing secret is kept here or at GitHub:
//   who is calling   GitHub signs a short-lived token for each workflow run. Only a run of
//                    publish.yml in this repository is listened to.
//   the file         the firmware is built and signed on the maintainer's computer and attached
//                    to the release with its signature. Only a file signed with the release key
//                    (firmware/src/fwkey.h), and carrying the version it is released as, goes on.
//
// The firmware file is written first and checked, then releases.json, then beta.json and
// stable.json, so a stick is never pointed at a file that is not there. Doing it again changes
// nothing, or brings over what was reworded in the release.

const REPO = 'cristiandominguezrl/sticks-';
const REPO_ID = '1513440326';
const WORKFLOW = `${REPO}/.github/workflows/publish.yml@`;
const ISSUER = 'https://token.actions.githubusercontent.com';
export const AUDIENCE = 'https://sticks.party/firmware/publish';
const SITE = 'https://sticks.party/firmware';
const SLOT = 0x1e0000;               // a firmware slot on the stick (min_spiffs.csv)
// The public half of the release key, as in firmware/src/fwkey.h.
export const KEY = 'MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAESCBh8wNE3+k9wePBzR/nSHBiBJ7BYskkQZ9A5s7ix2oAOrK27fbICaM1Jq9NN842oF/YWrgdxU5OoES8t06xMw==';

class No extends Error { constructor(status, message) { super(message); this.status = status; } }

const answer = (body, status = 200) => new Response(JSON.stringify(body, null, 2) + '\n', {
  status, headers: { 'content-type': 'application/json; charset=utf-8', 'cache-control': 'no-store' },
});
const bytes = (b64) => Uint8Array.from(atob(b64), (c) => c.charCodeAt(0));
const fromUrl64 = (s) => bytes(s.replace(/-/g, '+').replace(/_/g, '/'));
const hex = (buf) => [...new Uint8Array(buf)].map((b) => b.toString(16).padStart(2, '0')).join('');
export const cmp = (a, b) => {
  const x = a.split('.').map(Number), y = b.split('.').map(Number);
  return x[0] - y[0] || x[1] - y[1] || x[2] - y[2];
};

// ---------- who is calling ----------
async function caller(request) {
  const token = (request.headers.get('authorization') || '').replace(/^Bearer /, '');
  const parts = token.split('.');
  if (parts.length !== 3) throw new No(401, 'no GitHub token');
  let head, claims, sig;
  try {
    const read = (s) => JSON.parse(new TextDecoder().decode(fromUrl64(s)));
    head = read(parts[0]); claims = read(parts[1]); sig = fromUrl64(parts[2]);
  } catch { throw new No(401, 'the token cannot be read'); }
  if (head.alg !== 'RS256') throw new No(401, 'wrong kind of token');
  const r = await fetch(`${ISSUER}/.well-known/jwks`);
  if (!r.ok) throw new No(502, 'GitHub did not give its keys');
  const jwk = (await r.json()).keys.find((k) => k.kid === head.kid && k.kty === 'RSA');
  if (!jwk) throw new No(401, 'the token is not from GitHub');
  const alg = { name: 'RSASSA-PKCS1-v1_5', hash: 'SHA-256' };
  const key = await crypto.subtle.importKey('jwk', { kty: jwk.kty, n: jwk.n, e: jwk.e }, alg, false, ['verify']);
  if (!await crypto.subtle.verify(alg, key, sig, new TextEncoder().encode(`${parts[0]}.${parts[1]}`))) throw new No(401, 'the token is not from GitHub');
  const now = Date.now() / 1000;
  if (claims.iss !== ISSUER || claims.aud !== AUDIENCE) throw new No(401, 'the token is for something else');
  if (!(claims.exp > now) || !(claims.nbf <= now + 60)) throw new No(401, 'the token has run out');
  if (claims.repository !== REPO || String(claims.repository_id) !== REPO_ID || !String(claims.workflow_ref).startsWith(WORKFLOW)) throw new No(403, 'not this repository\'s publish workflow');
  return claims;
}

// ---------- the release ----------
// An ECDSA signature as openssl writes it (DER) as the 64 bytes WebCrypto reads.
export function rawSignature(der) {
  let at = 2;
  const number = () => {
    if (der[at] !== 0x02) throw new No(422, 'the signature cannot be read');
    const n = der.slice(at + 2, at + 2 + der[at + 1]);
    at += 2 + der[at + 1];
    const short = n.slice(Math.max(0, n.length - 32));
    if (n.length > 33 || (n.length === 33 && n[0] !== 0)) throw new No(422, 'the signature cannot be read');
    const out = new Uint8Array(32);
    out.set(short, 32 - short.length);
    return out;
  };
  if (der[0] !== 0x30 || der[1] !== der.length - 2) throw new No(422, 'the signature cannot be read');
  const r = number(), s = number();
  if (at !== der.length) throw new No(422, 'the signature cannot be read');
  return new Uint8Array([...r, ...s]);
}

async function attached(tag, name) {
  const r = await fetch(`https://github.com/${REPO}/releases/download/${tag}/${name}`);
  if (r.status === 404) throw new No(422, `${name} is not attached to the release`);
  if (!r.ok) throw new No(502, `GitHub did not give ${name} (${r.status})`);
  return new Uint8Array(await r.arrayBuffer());
}

const notesOf = (body) => String(body || '').split(/\r?\n/).filter((l) => /^\s*[-*] /.test(l))
  .map((l) => l.replace(/^\s*[-*] /, '').trim()).filter(Boolean);
const dayOf = (iso) => new Date(iso).toLocaleDateString('en-CA', { timeZone: 'America/Los_Angeles' });

async function publish(claims, { release, dry }, bucket, releaseKey) {
  const tag = String(release?.tag_name || '');
  if (!/^v\d+\.\d+\.\d+$/.test(tag)) throw new No(422, `the tag "${tag}" is not v and a version, such as v0.9.50`);
  // a release speaks for its own tag only; a run by hand comes from main
  const from = claims.event_name === 'release' ? `refs/tags/${tag}` : claims.event_name === 'workflow_dispatch' ? 'refs/heads/main' : null;
  if (!from || claims.ref !== from) throw new No(403, 'this run may not publish this release');
  if (release.draft || !release.published_at) throw new No(422, 'the release is still a draft');
  const version = tag.slice(1), name = `sticks-${version}.bin`;

  const file = await attached(tag, name);
  const sig = new TextDecoder().decode(await attached(tag, `sticks-${version}.sig`)).replace(/\s+/g, '');
  let der;
  try { der = bytes(sig); } catch { throw new No(422, 'the signature cannot be read'); }
  if (file.length > SLOT || file[0] !== 0xe9) throw new No(422, `${name} is not a firmware file that fits a stick`);
  const alg = { name: 'ECDSA', namedCurve: 'P-256', hash: 'SHA-256' };
  const key = await crypto.subtle.importKey('spki', bytes(releaseKey), alg, false, ['verify']);
  if (!await crypto.subtle.verify(alg, key, rawSignature(der), file)) throw new No(422, `${name} is not signed with the release key`);
  // the signature does not cover the version it is released as, so an old build cannot pass as new
  const inside = new RegExp(`(?<![\\d.])${version.replaceAll('.', '\\.')}(?![\\d.])`);
  if (!inside.test(new TextDecoder('latin1').decode(file))) throw new No(422, `${name} does not carry version ${version}`);
  const digest = await crypto.subtle.digest('SHA-256', file);
  const sha256 = hex(digest);

  // what is live now
  const listObject = await bucket.get('releases.json');
  const list = listObject && (await listObject.json()).releases;
  if (!Array.isArray(list) || !list.length) throw new No(500, 'the live list of releases cannot be read');
  const was = list.find((r) => r.version === version);
  const entry = {
    version, date: was?.date || dayOf(release.published_at), channel: release.prerelease ? 'beta' : 'stable',
    bin: `${SITE}/${name}`, size: file.length, sha256, sig, notes: notesOf(release.body), github: `https://github.com/${REPO}/releases/tag/${tag}`,
  };
  const there = await bucket.get(name);
  if (there && hex(await crypto.subtle.digest('SHA-256', await there.arrayBuffer())) !== sha256) {
    throw new No(409, `another ${name} is already on the site; a changed build needs a new version`);
  }
  // an older signature of the same file is as good
  if (was?.sha256 === sha256 && was.sig) entry.sig = was.sig;

  const changed = [];
  const put = async (what, body, options) => {
    changed.push(what);
    if (dry) return;
    if (!await bucket.put(what, body, options)) throw new No(409, `${what} changed meanwhile; run it again`);
  };
  const json = { httpMetadata: { contentType: 'application/json' } };
  const text = (o) => JSON.stringify(o, null, 2);

  if (!there) {
    await put(name, file, { httpMetadata: { contentType: 'application/octet-stream' }, sha256: digest });
    if (!dry && (await bucket.head(name))?.size !== file.length) throw new No(500, `${name} did not arrive whole`);
  }
  const rows = [...list.filter((r) => r.version !== version), entry].sort((a, b) => cmp(b.version, a.version));
  if (text(rows) !== text(list)) await put('releases.json', text({ releases: rows }), { ...json, onlyIf: { etagMatches: listObject.etag } });
  // a regular release is also the newest test version; a pre-release only moves beta
  for (const channel of entry.channel === 'stable' ? ['beta', 'stable'] : ['beta']) {
    const object = await bucket.get(`${channel}.json`);
    const now = object && await object.json();
    if (now && cmp(now.version, version) > 0) continue;
    if (!now || text(now) !== text(entry)) await put(`${channel}.json`, text(entry), object ? { ...json, onlyIf: { etagMatches: object.etag } } : json);
  }
  return { ok: true, dry: !!dry, version, channel: entry.channel, sha256, notes: entry.notes.length, changed };
}

// The key is a parameter only so the tests can sign files of their own.
export const feed = (releaseKey) => ({
  async fetch(request, env) {
    try {
      if (new URL(request.url).protocol !== 'https:') throw new No(403, 'https only');
      if (request.method !== 'POST') throw new No(405, 'POST only');
      const claims = await caller(request);
      let body;
      try { body = await request.json(); } catch { throw new No(400, 'the request cannot be read'); }
      return answer(await publish(claims, body, env.FIRMWARE, releaseKey));
    } catch (err) {
      if (!(err instanceof No)) console.log('publish failed', err && err.stack);
      return answer({ ok: false, error: err instanceof No ? err.message : 'something went wrong here' }, err.status || 500);
    }
  },
});

export default feed(KEY);
