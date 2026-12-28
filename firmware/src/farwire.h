// Control from afar: what travels between a stick and a phone that is not on its network.
//
// A stick that has let a phone in (far.h) keeps one WebSocket open to sticks.party (plain HTTP,
// like everything a stick sends: this Arduino core has no TLS). The server there is only a relay.
// It passes frames between the stick and the phones the stick has named, and cannot read or make
// one: every frame is sealed with a key only that stick and that phone have.
//
// That happens at home. The phone hands the stick two public keys (P-256: one it signs with,
// one for key agreement) and the stick hands back its own two. From then on both sides can work
// out the same 32-byte secret (ECDH, the x coordinate), and neither ever sends it.
//
// A session, each time a phone reaches the stick through the relay:
//   stick to phone   01 | Ns                      16 random bytes
//   phone to stick   02 | Np                      16 random bytes
//   either way       03 | n | ciphertext | tag    n: 4 bytes, big-endian, counting up from 1
// Keys, one for each direction, 32 bytes each:
//   HKDF-SHA256(secret, salt = Ns | Np, info = "sticks-far v1 phone to stick" or "... stick to phone")
// Sealing is AES-256-GCM. The nonce is eight zero bytes and then n; the first five bytes of the
// frame are the associated data; the tag is 16 bytes. A frame whose n is not higher than the last
// one taken is dropped, so nothing can be played again, and since both sides put fresh random
// bytes into the keys, nothing from an earlier session fits a later one.
//
// These are the formats Apple's CryptoKit uses as they come (rawRepresentation of keys and
// signatures, hkdfDerivedSymmetricKey, AES.GCM), and Node's crypto: test/far checks this file
// against Node.
//
// No hardware in this file. The firmware gives it SHA-256 and one AES block from the chip; the
// tests give it their own.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace farwire {

struct Crypto {
  void (*sha256)(const uint8_t* data, size_t n, uint8_t out[32]);
  void (*aes256)(const uint8_t key[32], const uint8_t in[16], uint8_t out[16]);   // encrypt one block
};

const size_t NONCE = 16;          // Ns and Np
const size_t HEAD = 5;            // 03 and the counter
const size_t TAG = 16;
const uint8_t STICK_HELLO = 1, PHONE_HELLO = 2, SEALED = 3;
const size_t MAX_TEXT = 16384;    // the longest message that is sealed: the state of a full line of sticks

// ---------- HMAC and HKDF (SHA-256) ----------

// `n` up to 128 bytes: everything signed here is short.
inline void hmac(const Crypto& c, const uint8_t* key, size_t keyLen, const uint8_t* msg, size_t n, uint8_t out[32]) {
  uint8_t k[64] = {0}, buf[64 + 128];
  if (n > 128) n = 128;
  if (keyLen > 64) c.sha256(key, keyLen, k); else memcpy(k, key, keyLen);
  for (int i = 0; i < 64; i++) buf[i] = k[i] ^ 0x36;
  memcpy(buf + 64, msg, n);
  uint8_t inner[32];
  c.sha256(buf, 64 + n, inner);
  for (int i = 0; i < 64; i++) buf[i] = k[i] ^ 0x5c;
  memcpy(buf + 64, inner, 32);
  c.sha256(buf, 64 + 32, out);
}

// One block of output (32 bytes), which is all a key here needs.
inline void hkdf(const Crypto& c, const uint8_t* secret, size_t secretLen, const uint8_t* salt, size_t saltLen,
                 const char* info, uint8_t out[32]) {
  uint8_t prk[32], block[100];
  hmac(c, salt, saltLen, secret, secretLen, prk);
  size_t n = strlen(info);
  if (n > sizeof(block) - 1) n = sizeof(block) - 1;
  memcpy(block, info, n);
  block[n] = 1;
  hmac(c, prk, sizeof(prk), block, n + 1, out);
  memset(prk, 0, sizeof(prk));
}

// ---------- AES-256-GCM ----------

namespace gcm {

// x = x * h in GF(2^128), the way GCM counts bits. No branch depends on the data.
inline void mul(uint8_t x[16], const uint8_t h[16]) {
  uint8_t z[16] = {0}, v[16];
  memcpy(v, h, 16);
  for (int i = 0; i < 128; i++) {
    uint8_t take = (uint8_t)-((x[i >> 3] >> (7 - (i & 7))) & 1);
    for (int k = 0; k < 16; k++) z[k] ^= v[k] & take;
    uint8_t carry = (uint8_t)-(v[15] & 1);
    for (int k = 15; k > 0; k--) v[k] = (uint8_t)((v[k] >> 1) | (v[k - 1] << 7));
    v[0] >>= 1;
    v[0] ^= 0xe1 & carry;
  }
  memcpy(x, z, 16);
}

inline void absorb(uint8_t y[16], const uint8_t h[16], const uint8_t* data, size_t n) {
  while (n) {
    size_t take = n < 16 ? n : 16;
    for (size_t k = 0; k < take; k++) y[k] ^= data[k];
    mul(y, h);
    data += take;
    n -= take;
  }
}

inline void counterBlock(uint8_t j[16], const uint8_t nonce[12], uint32_t n) {
  memcpy(j, nonce, 12);
  j[12] = (uint8_t)(n >> 24); j[13] = (uint8_t)(n >> 16); j[14] = (uint8_t)(n >> 8); j[15] = (uint8_t)n;
}

// Encrypts or decrypts `data` where it lies (the two are the same sum).
inline void crypt(const Crypto& c, const uint8_t key[32], const uint8_t nonce[12], uint8_t* data, size_t n) {
  uint8_t j[16], pad[16];
  uint32_t block = 2;
  for (size_t at = 0; at < n; at += 16) {
    counterBlock(j, nonce, block++);
    c.aes256(key, j, pad);
    for (size_t k = 0; k < 16 && at + k < n; k++) data[at + k] ^= pad[k];
  }
}

// The tag over the associated data and the ciphertext.
inline void tag(const Crypto& c, const uint8_t key[32], const uint8_t nonce[12], const uint8_t* aad, size_t aadLen,
                const uint8_t* cipher, size_t n, uint8_t out[16]) {
  uint8_t h[16], zero[16] = {0}, y[16] = {0}, len[16] = {0}, j[16];
  c.aes256(key, zero, h);
  absorb(y, h, aad, aadLen);
  absorb(y, h, cipher, n);
  uint64_t a = (uint64_t)aadLen * 8, b = (uint64_t)n * 8;
  for (int k = 0; k < 8; k++) { len[7 - k] = (uint8_t)(a >> (8 * k)); len[15 - k] = (uint8_t)(b >> (8 * k)); }
  absorb(y, h, len, 16);
  counterBlock(j, nonce, 1);
  c.aes256(key, j, out);
  for (int k = 0; k < 16; k++) out[k] ^= y[k];
}

}  // namespace gcm

// ---------- a session with one phone ----------

struct Session {
  bool live = false;              // the phone's hello came: the keys are made
  uint8_t ns[NONCE] = {0};
  uint8_t in[32] = {0};           // phone to stick
  uint8_t out[32] = {0};          // stick to phone
  uint32_t seen = 0;              // the highest counter taken
  uint32_t sent = 0;              // the last counter used
};

// The stick's hello for a new session. `random`: 16 fresh random bytes. `frame`: 17 bytes.
inline size_t start(Session& s, const uint8_t random[NONCE], uint8_t* frame) {
  s = Session();
  memcpy(s.ns, random, NONCE);
  frame[0] = STICK_HELLO;
  memcpy(frame + 1, random, NONCE);
  return 1 + NONCE;
}

// The phone's hello: makes the keys. `secret`: the 32 bytes this stick and that phone share.
// A second hello in the same session is refused.
inline bool phoneHello(const Crypto& c, Session& s, const uint8_t secret[32], const uint8_t* frame, size_t n) {
  if (s.live || n != 1 + NONCE || frame[0] != PHONE_HELLO) return false;
  uint8_t salt[2 * NONCE];
  memcpy(salt, s.ns, NONCE);
  memcpy(salt + NONCE, frame + 1, NONCE);
  hkdf(c, secret, 32, salt, sizeof(salt), "sticks-far v1 phone to stick", s.in);
  hkdf(c, secret, 32, salt, sizeof(salt), "sticks-far v1 stick to phone", s.out);
  s.seen = s.sent = 0;
  s.live = true;
  return true;
}

inline void nonceOf(uint8_t nonce[12], uint32_t n) {
  memset(nonce, 0, 8);
  nonce[8] = (uint8_t)(n >> 24); nonce[9] = (uint8_t)(n >> 16); nonce[10] = (uint8_t)(n >> 8); nonce[11] = (uint8_t)n;
}

// Seals a message piece by piece, so a long one is never held twice in memory:
//   sealBegin() gives the five bytes that go first, sealUpdate() seals each piece where it lies
//   (the pieces may be of any length), sealEnd() gives the 16 bytes that go last.
struct Sealer {
  const Crypto* c = nullptr;
  const uint8_t* key = nullptr;
  uint8_t nonce[12], h[16], y[16], pad[16], part[16];
  uint32_t block = 2;
  size_t padAt = 16, partLen = 0, total = 0;
};

// False when the session cannot seal: no keys yet, or its counter is used up.
inline bool sealBegin(Sealer& z, const Crypto& c, Session& s, uint8_t head[HEAD]) {
  if (!s.live || s.sent == 0xffffffffu) return false;
  uint32_t count = ++s.sent;
  z = Sealer();
  z.c = &c;
  z.key = s.out;
  nonceOf(z.nonce, count);
  head[0] = SEALED;
  memcpy(head + 1, z.nonce + 8, 4);
  uint8_t zero[16] = {0};
  c.aes256(z.key, zero, z.h);
  memset(z.y, 0, sizeof(z.y));
  gcm::absorb(z.y, z.h, head, HEAD);
  return true;
}

inline void sealUpdate(Sealer& z, uint8_t* data, size_t n) {
  for (size_t i = 0; i < n; i++) {
    if (z.padAt == 16) {
      uint8_t j[16];
      gcm::counterBlock(j, z.nonce, z.block++);
      z.c->aes256(z.key, j, z.pad);
      z.padAt = 0;
    }
    data[i] ^= z.pad[z.padAt++];
    z.part[z.partLen++] = data[i];
    if (z.partLen == 16) { gcm::absorb(z.y, z.h, z.part, 16); z.partLen = 0; }
  }
  z.total += n;
}

inline void sealEnd(Sealer& z, uint8_t tag[TAG]) {
  if (z.partLen) gcm::absorb(z.y, z.h, z.part, z.partLen);
  uint8_t len[16] = {0}, j[16];
  uint64_t a = (uint64_t)HEAD * 8, b = (uint64_t)z.total * 8;
  for (int k = 0; k < 8; k++) { len[7 - k] = (uint8_t)(a >> (8 * k)); len[15 - k] = (uint8_t)(b >> (8 * k)); }
  gcm::absorb(z.y, z.h, len, 16);
  gcm::counterBlock(j, z.nonce, 1);
  z.c->aes256(z.key, j, tag);
  for (int k = 0; k < 16; k++) tag[k] ^= z.y[k];
  memset(z.pad, 0, sizeof(z.pad));
}

// Seals a whole message where it lies. `frame` has room for HEAD + n + TAG bytes and holds the
// message from frame + HEAD on. Returns the length of the frame, or 0 when the session cannot seal.
inline size_t seal(const Crypto& c, Session& s, uint8_t* frame, size_t n) {
  Sealer z;
  if (!sealBegin(z, c, s, frame)) return 0;
  sealUpdate(z, frame + HEAD, n);
  sealEnd(z, frame + HEAD + n);
  return HEAD + n + TAG;
}

// Opens a sealed frame where it lies. Returns the length of the message, which starts at
// frame + HEAD, or -1: not sealed with this session's key, changed on the way, or seen before.
inline int open(const Crypto& c, Session& s, uint8_t* frame, size_t n) {
  if (!s.live || n < HEAD + TAG || frame[0] != SEALED) return -1;
  uint32_t count = ((uint32_t)frame[1] << 24) | ((uint32_t)frame[2] << 16) | ((uint32_t)frame[3] << 8) | frame[4];
  if (count <= s.seen) return -1;
  size_t len = n - HEAD - TAG;
  uint8_t nonce[12], want[TAG], diff = 0;
  nonceOf(nonce, count);
  gcm::tag(c, s.in, nonce, frame, HEAD, frame + HEAD, len, want);
  for (size_t k = 0; k < TAG; k++) diff |= want[k] ^ frame[HEAD + len + k];
  if (diff) return -1;
  gcm::crypt(c, s.in, nonce, frame + HEAD, len);
  s.seen = count;
  return (int)len;
}

// ---------- what a phone afar may ask ----------

// The Effects screen and no more: what the sticks show, and on or off. Nothing that changes a
// network, a number, a name, the hardware settings or the firmware, and no restart, travels the
// far link, whoever asks. `stop`: the message is a "show" that only stops a song.
inline bool allowed(const char* t, bool stop) {
  static const char* const OK[] = {"hello", "set", "global", "match", "useGroup", "recall"};   // "hello": tell me the state
  for (const char* ok : OK) if (!strcmp(t, ok)) return true;
  return !strcmp(t, "show") && stop;
}

// ---------- base64 and hex ----------

inline size_t base64Size(size_t n) { return (n + 2) / 3 * 4; }

// Writes base64Size(n) characters and a 0.
inline size_t base64Encode(const uint8_t* in, size_t n, char* out) {
  static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  size_t o = 0;
  for (size_t i = 0; i < n; i += 3) {
    uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
    out[o++] = A[v >> 18];
    out[o++] = A[(v >> 12) & 63];
    out[o++] = i + 1 < n ? A[(v >> 6) & 63] : '=';
    out[o++] = i + 2 < n ? A[v & 63] : '=';
  }
  out[o] = 0;
  return o;
}

// base64 or base64url, padding optional. `out` may be `in` itself. Returns the bytes, or -1.
inline int base64Decode(const char* in, size_t len, uint8_t* out, size_t cap) {
  uint32_t acc = 0;
  int bits = 0;
  size_t o = 0;
  for (size_t i = 0; i < len; i++) {
    char ch = in[i];
    int v;
    if (ch >= 'A' && ch <= 'Z') v = ch - 'A';
    else if (ch >= 'a' && ch <= 'z') v = ch - 'a' + 26;
    else if (ch >= '0' && ch <= '9') v = ch - '0' + 52;
    else if (ch == '+' || ch == '-') v = 62;
    else if (ch == '/' || ch == '_') v = 63;
    else if (ch == '=') break;
    else return -1;
    acc = (acc << 6) | (uint32_t)v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      if (o >= cap) return -1;
      out[o++] = (uint8_t)(acc >> bits);
    }
  }
  return (int)o;
}

// A phone's short name on the wire: the first 8 bytes of the SHA-256 of the key it signs with,
// as 16 hex digits. `out`: 17 characters.
inline void phoneId(const Crypto& c, const uint8_t signKey[64], char* out) {
  uint8_t hash[32];
  c.sha256(signKey, 64, hash);
  for (int i = 0; i < 8; i++) {
    out[2 * i] = "0123456789abcdef"[hash[i] >> 4];
    out[2 * i + 1] = "0123456789abcdef"[hash[i] & 15];
  }
  out[16] = 0;
}

// ---------- WebSocket frames (RFC 6455), the client's side ----------

const uint8_t WS_TEXT = 1, WS_CLOSE = 8, WS_PING = 9, WS_PONG = 10;

// The head of a frame the stick sends: always whole (FIN) and masked. `out`: up to 8 bytes.
inline size_t wsHead(uint8_t* out, uint8_t op, size_t len, const uint8_t mask[4]) {
  size_t n = 0;
  out[n++] = 0x80 | op;
  if (len < 126) out[n++] = (uint8_t)(0x80 | len);
  else { out[n++] = 0x80 | 126; out[n++] = (uint8_t)(len >> 8); out[n++] = (uint8_t)len; }   // nothing here is over 64 KB
  memcpy(out + n, mask, 4);
  return n + 4;
}

// The head of a frame from the server, of which `have` bytes have come. Returns its length, 0 when
// more bytes are needed, or -1: a masked frame, a piece of a split one, or one too long to be ours.
inline int wsParse(const uint8_t* in, size_t have, uint8_t* op, size_t* len) {
  if (have < 2) return 0;
  if (!(in[0] & 0x80) || (in[0] & 0x70) || (in[1] & 0x80)) return -1;
  *op = in[0] & 0x0f;
  size_t n = in[1] & 0x7f;
  if (n < 126) { *len = n; return 2; }
  if (n == 127) return -1;
  if (have < 4) return 0;
  *len = ((size_t)in[2] << 8) | in[3];
  return 4;
}

}  // namespace farwire
