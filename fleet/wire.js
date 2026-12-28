// What the fleet worker's two halves share: reading a request, checking a signature, answering.

export const json = (body, status = 200, headers = {}) =>
  new Response(JSON.stringify(body), { status, headers: { 'content-type': 'application/json', 'cache-control': 'no-store', ...headers } });

export const fromBase64 = (s) => {
  if (typeof s !== 'string' || !/^[A-Za-z0-9+/]{86}==$/.test(s)) return null;   // exactly 64 bytes
  const bin = atob(s);
  const out = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
  return out.length === 64 ? out : null;
};

// True when `sig` (r and s, 32 bytes each) is `key`'s signature (x and y, 32 bytes each) of `body`.
export async function signedBy(key, sig, body) {
  try {
    const point = new Uint8Array(65);
    point[0] = 4;
    point.set(key, 1);
    const k = await crypto.subtle.importKey('raw', point, { name: 'ECDSA', namedCurve: 'P-256' }, false, ['verify']);
    return await crypto.subtle.verify({ name: 'ECDSA', hash: 'SHA-256' }, k, sig, body);
  } catch {
    return false;                                         // not a point on the curve
  }
}

// The request's body, or null as soon as it turns out longer than `max`: never read to the end first.
export async function bodyUpTo(request, max) {
  if (Number(request.headers.get('content-length') || 0) > max) return null;
  const parts = [];
  let n = 0;
  if (request.body) {
    const reader = request.body.getReader();
    for (;;) {
      const { done, value } = await reader.read();
      if (done) break;
      n += value.length;
      if (n > max) { await reader.cancel(); return null; }
      parts.push(value);
    }
  }
  const out = new Uint8Array(n);
  let at = 0;
  for (const part of parts) { out.set(part, at); at += part.length; }
  return out;
}
