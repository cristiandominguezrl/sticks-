#include "fwsig.h"

#include <string.h>

#include "uECC.h"

namespace fwsig {

static int b64value(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+' || c == '-') return 62;
  if (c == '/' || c == '_') return 63;
  return -1;
}

int base64Decode(const char* in, uint8_t* out, size_t cap) {
  uint32_t acc = 0;
  int bits = 0;
  size_t n = 0;
  for (const char* p = in; *p; p++) {
    if (*p == '=') break;
    int v = b64value(*p);
    if (v < 0) return -1;
    acc = (acc << 6) | (uint32_t)v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      if (n >= cap) return -1;
      out[n++] = (uint8_t)(acc >> bits);
    }
  }
  return (int)n;
}

// One DER INTEGER at der[*at], into 32 bytes, right-aligned.
static bool integer(const uint8_t* der, size_t len, size_t* at, uint8_t out[32]) {
  if (*at + 2 > len || der[*at] != 0x02) return false;
  size_t n = der[*at + 1];
  *at += 2;
  if (n == 0 || n > 33 || *at + n > len) return false;
  const uint8_t* v = der + *at;
  *at += n;
  while (n > 32) {            // a leading zero keeps a high bit positive
    if (*v) return false;
    v++;
    n--;
  }
  memset(out, 0, 32);
  memcpy(out + 32 - n, v, n);
  return true;
}

bool derToRaw(const uint8_t* der, size_t len, uint8_t raw[64]) {
  if (len < 8 || der[0] != 0x30 || der[1] != len - 2) return false;
  size_t at = 2;
  return integer(der, len, &at, raw) && integer(der, len, &at, raw + 32) && at == len;
}

bool verify(const uint8_t pub[64], const uint8_t hash[32], const char* sigB64) {
  if (!sigB64 || !sigB64[0]) return false;
  uint8_t der[80], raw[64];
  int n = base64Decode(sigB64, der, sizeof(der));
  if (n <= 0 || !derToRaw(der, (size_t)n, raw)) return false;
  return uECC_verify(pub, hash, 32, raw, uECC_secp256r1()) == 1;
}

}  // namespace fwsig
