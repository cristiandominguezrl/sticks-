// Control from afar, the phone's side of the wire, in Node: keys, the handshake with a stick and
// the sealing of every message. firmware/src/farwire.h is the stick's side and describes the
// formats; firmware/test/far holds the two against each other. The relay's tests and
// tools/phone.mjs use this file, and it is the reference for the iPhone app: every call here has a
// CryptoKit call that gives the same bytes.
import { createCipheriv, createDecipheriv, createECDH, createHash, createPrivateKey, createPublicKey, hkdfSync, randomBytes, sign, verify } from 'node:crypto';

export const STICK_HELLO = 1, PHONE_HELLO = 2, SEALED = 3;
const INFO_IN = 'sticks-far v1 phone to stick', INFO_OUT = 'sticks-far v1 stick to phone';

const b64url = (buf) => Buffer.from(buf).toString('base64url');
export const b64 = (buf) => Buffer.from(buf).toString('base64');
export const unb64 = (text) => Buffer.from(String(text), 'base64');

// A P-256 key pair as raw bytes: 32 private, 64 public (x then y).
// `priv`: use these 32 bytes instead of new ones.
export function keyPair(priv) {
  const ecdh = createECDH('prime256v1');
  if (priv) ecdh.setPrivateKey(priv); else ecdh.generateKeys();
  return { priv: ecdh.getPrivateKey(), pub: ecdh.getPublicKey().subarray(1) };
}

// The 32 bytes a stick and a phone share: ECDH, the x coordinate.
export function sharedSecret(myPriv, theirPub) {
  const ecdh = createECDH('prime256v1');
  ecdh.setPrivateKey(myPriv);
  return ecdh.computeSecret(Buffer.concat([Buffer.from([4]), theirPub]));
}

const jwk = (pub, priv) => ({ kty: 'EC', crv: 'P-256', x: b64url(pub.subarray(0, 32)), y: b64url(pub.subarray(32)), ...(priv ? { d: b64url(priv) } : {}) });

// ECDSA over SHA-256, the signature as 64 raw bytes (r then s).
export function signText(pair, text) {
  return sign('sha256', Buffer.from(text), { key: createPrivateKey({ key: jwk(pair.pub, pair.priv), format: 'jwk' }), dsaEncoding: 'ieee-p1363' });
}
export function verifyText(pub, text, sig) {
  try {
    return verify('sha256', Buffer.from(text), { key: createPublicKey({ key: jwk(pub), format: 'jwk' }), dsaEncoding: 'ieee-p1363' }, sig);
  } catch { return false; }
}

// A phone's short name on the wire: 16 hex digits from the key it signs with.
export const phoneId = (signPub) => createHash('sha256').update(signPub).digest('hex').slice(0, 16);

// What each side signs for the relay.
export const stickProof = (id, nonce) => `sticks-far stick v1\n${id}\n${nonce}`;
export const phoneProof = (stick, nonce) => `sticks-far phone v1\n${stick}\n${nonce}`;
export const presenceProof = (at, ids) => `sticks-far presence v1\n${at}\n${ids.join(',')}`;

// One session between a stick and a phone, either side of it. `secret`: sharedSecret(my agreement
// key, the other side's agreement key).
class Session {
  constructor(secret, phone) { this.secret = secret; this.phone = phone; this.mine = randomBytes(16); this.sent = 0; this.seen = 0; this.live = false; }
  // My hello: the stick sends it when it hears a phone has come, the phone when its line opens.
  hello() { return Buffer.concat([Buffer.from([this.phone ? PHONE_HELLO : STICK_HELLO]), this.mine]); }
  // A frame from the other side. Returns the message as text, '' for its hello, or null for one to drop.
  take(frame) {
    frame = Buffer.from(frame);
    if (frame[0] === (this.phone ? STICK_HELLO : PHONE_HELLO) && frame.length === 17 && !this.live) {
      const salt = this.phone ? Buffer.concat([frame.subarray(1), this.mine]) : Buffer.concat([this.mine, frame.subarray(1)]);
      const toStick = Buffer.from(hkdfSync('sha256', this.secret, salt, INFO_IN, 32)), toPhone = Buffer.from(hkdfSync('sha256', this.secret, salt, INFO_OUT, 32));
      this.out = this.phone ? toStick : toPhone;
      this.in = this.phone ? toPhone : toStick;
      this.live = true;
      return '';
    }
    if (!this.live || frame[0] !== SEALED || frame.length < 21) return null;
    const count = frame.readUInt32BE(1);
    if (count <= this.seen) return null;
    const d = createDecipheriv('aes-256-gcm', this.in, nonce(count));
    d.setAAD(frame.subarray(0, 5));
    d.setAuthTag(frame.subarray(frame.length - 16));
    try {
      const text = Buffer.concat([d.update(frame.subarray(5, frame.length - 16)), d.final()]).toString();
      this.seen = count;
      return text;
    } catch { return null; }
  }
  // A message for the other side, sealed.
  seal(text) {
    if (!this.live) throw new Error('no session yet');
    const head = Buffer.alloc(5);
    head[0] = SEALED;
    head.writeUInt32BE(++this.sent, 1);
    const c = createCipheriv('aes-256-gcm', this.out, nonce(this.sent));
    c.setAAD(head);
    return Buffer.concat([head, c.update(Buffer.from(text)), c.final(), c.getAuthTag()]);
  }
}
export class PhoneSession extends Session { constructor(secret) { super(secret, true); } }
export class StickSession extends Session { constructor(secret) { super(secret, false); } }

function nonce(count) {
  const n = Buffer.alloc(12);
  n.writeUInt32BE(count, 8);
  return n;
}
