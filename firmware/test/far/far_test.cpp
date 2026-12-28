// Checks src/farwire.h, what travels between a stick and a phone afar, on the computer
// (test/far/run.sh): the sealing against known answers, a whole session, the pairing colors and
// their lock, and the WebSocket frames. With --wire it plays the stick against the phone's side as
// far/lib/wire.mjs writes it with Node's own crypto, so the two ends cannot drift apart.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <map>
#include <string>
#include <vector>

#include "../../src/farwire.h"
#include "uECC.h"

using namespace farwire;

static int fails = 0;
static void expect(bool ok, const char* what) {
  printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) fails++;
}

// A small SHA-256 (the stick uses the chip's own).
static void sha256(const uint8_t* data, size_t n, uint8_t out[32]) {
  static const uint32_t K[64] = {
      0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
      0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
      0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
      0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
      0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
      0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
  uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  size_t total = ((n + 9 + 63) / 64) * 64;
  uint8_t* m = (uint8_t*)calloc(total, 1);
  memcpy(m, data, n);
  m[n] = 0x80;
  uint64_t bits = (uint64_t)n * 8;
  for (int i = 0; i < 8; i++) m[total - 1 - i] = (uint8_t)(bits >> (8 * i));
  auto rotr = [](uint32_t x, int r) { return (x >> r) | (x << (32 - r)); };
  for (size_t off = 0; off < total; off += 64) {
    uint32_t w[64];
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)m[off + 4 * i] << 24 | (uint32_t)m[off + 4 * i + 1] << 16 | (uint32_t)m[off + 4 * i + 2] << 8 | m[off + 4 * i + 3];
    for (int i = 16; i < 64; i++) {
      uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3), s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; i++) {
      uint32_t t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
      uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
      hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
  }
  free(m);
  for (int i = 0; i < 8; i++) for (int j = 0; j < 4; j++) out[4 * i + j] = (uint8_t)(h[i] >> (24 - 8 * j));
}


// A small AES-256, encryption only (the stick uses the chip's own).
static void aes256(const uint8_t key[32], const uint8_t in[16], uint8_t out[16]) {
  static uint8_t S[256];
  static bool made = false;
  auto xt = [](uint8_t x) { return (uint8_t)((x << 1) ^ ((x >> 7) * 0x1b)); };
  if (!made) {                                   // the S-box, from inverses in GF(2^8)
    uint8_t p = 1, q = 1;
    do {
      p = (uint8_t)(p ^ xt(p));
      q ^= q << 1; q ^= q << 2; q ^= q << 4;
      if (q & 0x80) q ^= 0x09;
      auto rol = [](uint8_t x, int r) { return (uint8_t)((x << r) | (x >> (8 - r))); };
      S[p] = (uint8_t)(q ^ rol(q, 1) ^ rol(q, 2) ^ rol(q, 3) ^ rol(q, 4) ^ 0x63);
    } while (p != 1);
    S[0] = 0x63;
    made = true;
  }
  uint8_t w[240];
  memcpy(w, key, 32);
  uint8_t rcon = 1;
  for (int i = 32; i < 240; i += 4) {
    uint8_t t[4] = {w[i - 4], w[i - 3], w[i - 2], w[i - 1]};
    if (i % 32 == 0) { uint8_t t0 = t[0]; t[0] = S[t[1]] ^ rcon; t[1] = S[t[2]]; t[2] = S[t[3]]; t[3] = S[t0]; rcon = xt(rcon); }
    else if (i % 32 == 16) for (auto& b : t) b = S[b];
    for (int k = 0; k < 4; k++) w[i + k] = w[i - 32 + k] ^ t[k];
  }
  uint8_t s[16];
  for (int i = 0; i < 16; i++) s[i] = in[i] ^ w[i];
  for (int round = 1; round <= 14; round++) {
    uint8_t t[16];
    for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) t[4 * c + r] = S[s[4 * ((c + r) % 4) + r]];   // SubBytes and ShiftRows
    if (round < 14) {
      for (int c = 0; c < 4; c++) {
        uint8_t* a = t + 4 * c, all = a[0] ^ a[1] ^ a[2] ^ a[3], a0 = a[0];
        a[0] ^= all ^ xt(a[0] ^ a[1]); a[1] ^= all ^ xt(a[1] ^ a[2]); a[2] ^= all ^ xt(a[2] ^ a[3]); a[3] ^= all ^ xt(a[3] ^ a0);
      }
    }
    for (int i = 0; i < 16; i++) s[i] = t[i] ^ w[16 * round + i];
  }
  memcpy(out, s, 16);
}

static const Crypto crypto = {sha256, aes256};

static std::vector<uint8_t> unhex(const std::string& h) {
  std::vector<uint8_t> out;
  for (size_t i = 0; i + 1 < h.size(); i += 2) out.push_back((uint8_t)strtol(h.substr(i, 2).c_str(), nullptr, 16));
  return out;
}
static std::string hex(const uint8_t* b, size_t n) {
  std::string out;
  char two[3];
  for (size_t i = 0; i < n; i++) { snprintf(two, sizeof(two), "%02x", b[i]); out += two; }
  return out;
}

// The stick's side of one session, against what the phone's code printed (far/test/vectors.mjs).
static int wire() {
  std::map<std::string, std::vector<uint8_t>> in;
  char name[32];
  static char value[20000];
  while (scanf("%31s %19999s", name, value) == 2) in[name] = unhex(value);
  uint8_t secret[32];
  bool ok = uECC_shared_secret(in["phonePub"].data(), in["stickPriv"].data(), secret, uECC_secp256r1()) == 1;
  ok = ok && in["secret"].size() == 32 && !memcmp(secret, in["secret"].data(), 32);
  Session s;
  uint8_t hello[1 + NONCE];
  start(s, in["ns"].data(), hello);
  ok = ok && phoneHello(crypto, s, secret, in["hello"].data(), in["hello"].size());
  std::vector<uint8_t> ask = in["ask"], twice = ask;
  int n = open(crypto, s, ask.data(), ask.size());
  ok = ok && n == (int)in["askText"].size() && !memcmp(ask.data() + HEAD, in["askText"].data(), n);
  ok = ok && open(crypto, s, twice.data(), twice.size()) == -1;
  const std::vector<uint8_t>& text = in["answerText"];
  std::vector<uint8_t> frame(HEAD + text.size() + TAG);
  memcpy(frame.data() + HEAD, text.data(), text.size());
  size_t len = seal(crypto, s, frame.data(), text.size());
  printf("stick %s\nanswer %s\n", ok ? "ok" : "FAIL", hex(frame.data(), len).c_str());
  return ok ? 0 : 1;
}

int main(int argc, char** argv) {
  if (argc > 1 && !strcmp(argv[1], "--wire")) return wire();

  // --- the sums, against published answers ---
  uint8_t out[32];
  sha256((const uint8_t*)"abc", 3, out);
  expect(hex(out, 32) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 of abc");
  {
    // FIPS 197, appendix C.3
    auto key = unhex("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"), plain = unhex("00112233445566778899aabbccddeeff");
    uint8_t block[16];
    aes256(key.data(), plain.data(), block);
    expect(hex(block, 16) == "8ea2b7ca516745bfeafc49904b496089", "AES-256, one block");
  }
  {
    // RFC 4231, test case 2
    hmac(crypto, (const uint8_t*)"Jefe", 4, (const uint8_t*)"what do ya want for nothing?", 28, out);
    expect(hex(out, 32) == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843", "HMAC-SHA256");
  }
  {
    // RFC 5869, test case 1, the first 32 bytes
    auto ikm = unhex("0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b"), salt = unhex("000102030405060708090a0b0c");
    const char info[] = "\xf0\xf1\xf2\xf3\xf4\xf5\xf6\xf7\xf8\xf9";
    hkdf(crypto, ikm.data(), ikm.size(), salt.data(), salt.size(), info, out);
    expect(hex(out, 32) == "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf", "HKDF-SHA256");
  }
  {
    // The GCM paper's test case 16: AES-256, 60 bytes of text, 20 of associated data
    auto key = unhex("feffe9928665731c6d6a8f9467308308feffe9928665731c6d6a8f9467308308"), nonce = unhex("cafebabefacedbaddecaf888");
    auto aad = unhex("feedfacedeadbeeffeedfacedeadbeefabaddad2");
    uint8_t tag[16];
    std::vector<uint8_t> buf = unhex("d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a72" "1c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39");
    gcm::crypt(crypto, key.data(), nonce.data(), buf.data(), buf.size());
    gcm::tag(crypto, key.data(), nonce.data(), aad.data(), aad.size(), buf.data(), buf.size(), tag);
    expect(hex(buf.data(), buf.size()) == "522dc1f099567d07f47f37a32a84427d643a8cdcbfe5c0c97598a2bd2555d1aa" "8cb08e48590dbb3da7b08b1056828838c5f61e6393ba7a0abcc9f662", "AES-256-GCM seals as the standard's example");
    expect(hex(tag, 16) == "76fc6ece0f4e1768cddf8853bb2d551b", "and makes its tag");
  }

  // --- a session ---
  {
    uint8_t secret[32], ns[NONCE], hello[1 + NONCE], np[1 + NONCE] = {PHONE_HELLO};
    for (int i = 0; i < 32; i++) secret[i] = (uint8_t)(i * 7 + 1);
    for (size_t i = 0; i < NONCE; i++) { ns[i] = (uint8_t)i; np[1 + i] = (uint8_t)(200 + i); }
    Session stick;
    expect(start(stick, ns, hello) == 17 && hello[0] == STICK_HELLO && !memcmp(hello + 1, ns, NONCE), "a session starts with the stick's 16 random bytes");
    uint8_t early[64] = {0};
    expect(seal(crypto, stick, early, 4) == 0 && open(crypto, stick, early, 30) == -1, "nothing is sealed or opened before the phone's hello");
    expect(!phoneHello(crypto, stick, secret, np, 16) && phoneHello(crypto, stick, secret, np, sizeof(np)), "the phone's hello makes the keys");
    expect(!phoneHello(crypto, stick, secret, np, sizeof(np)), "a second hello in the same session is refused");
    expect(memcmp(stick.in, stick.out, 32) != 0, "each direction has a key of its own");
    // the phone's side of the same session: the same keys, the other way round
    Session phone = stick;
    memcpy(phone.in, stick.out, 32);
    memcpy(phone.out, stick.in, 32);
    const char* text = "{\"t\":\"set\",\"target\":\"all\",\"set\":{\"effect\":\"fire\"},\"seq\":12}";
    size_t n = strlen(text);
    std::vector<uint8_t> frame(HEAD + n + TAG);
    memcpy(frame.data() + HEAD, text, n);
    size_t len = seal(crypto, phone, frame.data(), n);
    expect(len == HEAD + n + TAG && frame[0] == SEALED && frame[4] == 1 && memcmp(frame.data() + HEAD, text, n) != 0, "a sealed frame is 21 bytes longer and unreadable");
    std::vector<uint8_t> copy = frame, bent = frame, cut = frame;
    expect(open(crypto, stick, frame.data(), len) == (int)n && !memcmp(frame.data() + HEAD, text, n), "the stick opens it");
    expect(open(crypto, stick, copy.data(), len) == -1, "the same frame a second time is dropped");
    bent[HEAD + 3] ^= 0x20;
    Session fresh = stick;
    fresh.seen = 0;
    expect(open(crypto, fresh, bent.data(), len) == -1, "a frame changed on the way is dropped");
    cut[4] = 2;                                  // a later number on the same sealed bytes
    expect(open(crypto, fresh, cut.data(), len) == -1, "and one whose number was changed");
    expect(open(crypto, phone, copy.data(), len) == -1, "a frame does not open with the other direction's key");
    // out of order: 2 arrives, then 1 is too late
    std::vector<uint8_t> one(HEAD + 2 + TAG), two(HEAD + 2 + TAG);
    memcpy(one.data() + HEAD, "{}", 2); memcpy(two.data() + HEAD, "{}", 2);
    seal(crypto, phone, one.data(), 2); seal(crypto, phone, two.data(), 2);
    expect(open(crypto, stick, two.data(), two.size()) == 2 && open(crypto, stick, one.data(), one.size()) == -1, "a frame older than the last one taken is dropped");
    // a new session with other random bytes: an old frame does not fit it
    Session later;
    uint8_t ns2[NONCE] = {9};
    start(later, ns2, hello);
    phoneHello(crypto, later, secret, np, sizeof(np));
    std::vector<uint8_t> old = copy;
    expect(open(crypto, later, old.data(), len) == -1, "a frame from an earlier session does not open in a later one");
    // sealed in pieces of odd lengths: the same frame as sealed in one go
    {
      Session whole = phone, pieces = phone;
      std::vector<uint8_t> text(1000), one(HEAD + 1000 + TAG), other(HEAD + 1000 + TAG);
      for (size_t i = 0; i < text.size(); i++) text[i] = (uint8_t)(i * 31 + 7);
      memcpy(one.data() + HEAD, text.data(), text.size());
      seal(crypto, whole, one.data(), text.size());
      Sealer z;
      bool began = sealBegin(z, crypto, pieces, other.data());
      memcpy(other.data() + HEAD, text.data(), text.size());
      const size_t cuts[] = {1, 15, 16, 17, 48, 3, 250, 650};
      size_t at = 0;
      for (size_t cut : cuts) { sealUpdate(z, other.data() + HEAD + at, cut); at += cut; }
      sealEnd(z, other.data() + HEAD + at);
      expect(began && at == text.size() && one == other, "a message sealed piece by piece is the same frame as one sealed whole");
    }
    std::vector<uint8_t> big(HEAD + MAX_TEXT + TAG, 'x');
    size_t all = seal(crypto, stick, big.data(), MAX_TEXT);
    expect(all == big.size() && open(crypto, phone, big.data(), all) == (int)MAX_TEXT && big[HEAD] == 'x' && big[HEAD + MAX_TEXT - 1] == 'x', "the longest message goes through whole");
  }

  // --- what may be asked from afar ---
  expect(allowed("set", false) && allowed("global", false) && allowed("match", false) && allowed("recall", false) && allowed("hello", false), "the Effects screen's commands travel");
  expect(!allowed("wifi", false) && !allowed("restart", false) && !allowed("reset", false) && !allowed("hardware", false) && !allowed("slot", false)
         && !allowed("group", false) && !allowed("adopt", false) && !allowed("setnet", false) && !allowed("dmx", false) && !allowed("rename", false)
         && !allowed("wifi-forget", false) && !allowed("game", false) && !allowed("hit", false) && !allowed("", false),
         "nothing that changes a network, a number, a name or the hardware does");
  expect(!allowed("show", false) && allowed("show", true), "a song can be stopped from afar, not started");

  // --- base64 and names ---
  {
    char text[64];
    uint8_t back[32];
    expect(base64Encode((const uint8_t*)"any carnal pleas", 16, text) == 24 && !strcmp(text, "YW55IGNhcm5hbCBwbGVhcw=="), "base64 writes padding");
    expect(base64Decode(text, strlen(text), back, sizeof(back)) == 16 && !memcmp(back, "any carnal pleas", 16), "and reads it back");
    expect(base64Decode("_-8", 3, back, sizeof(back)) == 2 && back[0] == 0xff && back[1] == 0xef, "base64url is read too");
    expect(base64Decode("a b", 3, back, sizeof(back)) == -1 && base64Decode("AAAAAAAA", 8, back, 5) == -1, "a wrong character or too many bytes is refused");
    strcpy(text, "aGVsbG8gdGhlcmU=");
    expect(base64Decode(text, strlen(text), (uint8_t*)text, sizeof(text)) == 11 && !memcmp(text, "hello there", 11), "base64 can be read where it lies");
    uint8_t key[64];
    for (int i = 0; i < 64; i++) key[i] = (uint8_t)i;
    char id[17];
    phoneId(crypto, key, id);
    expect(!strcmp(id, "fdeab9acf3710362"), "a phone's short name is 16 hex digits of its key's SHA-256");
  }

  // --- WebSocket frames ---
  {
    uint8_t head[8], op = 0;
    const uint8_t mask[4] = {1, 2, 3, 4};
    size_t len = 0;
    expect(wsHead(head, WS_PING, 0, mask) == 6 && head[0] == 0x89 && head[1] == 0x80 && head[5] == 4, "a ping is six bytes, masked");
    expect(wsHead(head, WS_TEXT, 125, mask) == 6 && head[1] == (0x80 | 125), "a short frame says its length in one byte");
    expect(wsHead(head, WS_TEXT, 3000, mask) == 8 && head[1] == (0x80 | 126) && head[2] == 0x0b && head[3] == 0xb8 && head[4] == 1, "a longer one in two more");
    const uint8_t small[] = {0x81, 5}, big[] = {0x81, 126, 0x01, 0x00}, pong[] = {0x8a, 0}, masked[] = {0x81, 0x85}, part[] = {0x01, 5}, huge[] = {0x81, 127};
    expect(wsParse(small, 1, &op, &len) == 0 && wsParse(small, 2, &op, &len) == 2 && op == WS_TEXT && len == 5, "a frame's head is read once it is all there");
    expect(wsParse(big, 3, &op, &len) == 0 && wsParse(big, 4, &op, &len) == 4 && len == 256, "with a two-byte length");
    expect(wsParse(pong, 2, &op, &len) == 2 && op == WS_PONG && len == 0, "a pong");
    expect(wsParse(masked, 2, &op, &len) == -1 && wsParse(part, 2, &op, &len) == -1 && wsParse(huge, 2, &op, &len) == -1, "a masked, split or huge frame is not ours");
  }

  printf(fails ? "%d FAILED\n" : "all passed\n", fails);
  return fails ? 1 : 0;
}
