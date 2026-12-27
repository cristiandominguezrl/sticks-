// Checks src/fwsig.cpp, the stick's release-signature check, on the computer (test/fwsig/run.sh).
// The vector is the real 0.9.30 beta release: its SHA-256 and the signature in its beta.json.
// With two arguments (a SHA-256 in hex and a signature), it checks those too: run.sh passes the
// live beta.json's signature and the SHA-256 of the .bin it names.
#include <stdio.h>
#include <string.h>

#include "../../src/fwkey.h"
#include "../../src/fwsig.h"
#include "../../src/fwselftest.h"

static int fails = 0;
static void expect(bool got, bool want, const char* what) {
  printf("%s %s\n", got == want ? "ok  " : "FAIL", what);
  if (got != want) fails++;
}

static bool hex32(const char* s, uint8_t out[32]) {
  if (strlen(s) != 64) return false;
  for (int i = 0; i < 32; i++) if (sscanf(s + 2 * i, "%2hhx", &out[i]) != 1) return false;
  return true;
}

int main(int argc, char** argv) {
  uint8_t hash[32];
  memcpy(hash, fwselftest::HASH, 32);
  expect(fwsig::verify(FW_PUBLIC_KEY_RAW, hash, fwselftest::SIG), true, "0.9.30 signature verifies");
  expect(fwselftest::run(), true, "the stick's start-up self-test passes");

  uint8_t bad[32];
  memcpy(bad, hash, 32);
  bad[17] ^= 0x01;
  expect(fwsig::verify(FW_PUBLIC_KEY_RAW, bad, fwselftest::SIG), false, "a file changed by one bit is refused");

  char sig[160];
  strcpy(sig, fwselftest::SIG);
  sig[20] = sig[20] == 'A' ? 'B' : 'A';
  expect(fwsig::verify(FW_PUBLIC_KEY_RAW, hash, sig), false, "a changed signature is refused");

  uint8_t otherKey[64];
  memcpy(otherKey, FW_PUBLIC_KEY_RAW, 64);
  otherKey[63] ^= 0x01;
  expect(fwsig::verify(otherKey, hash, fwselftest::SIG), false, "another key is refused");
  expect(fwsig::verify(FW_PUBLIC_KEY_RAW, hash, ""), false, "no signature is refused");
  expect(fwsig::verify(FW_PUBLIC_KEY_RAW, hash, "not base64!"), false, "garbage is refused");

  // base64url without padding, as a link would carry it
  char url[160];
  size_t j = 0;
  for (const char* p = fwselftest::SIG; *p && *p != '='; p++) url[j++] = *p == '+' ? '-' : *p == '/' ? '_' : *p;
  url[j] = 0;
  expect(fwsig::verify(FW_PUBLIC_KEY_RAW, hash, url), true, "base64url without padding verifies");

  if (argc == 3) {
    uint8_t live[32];
    bool parsed = hex32(argv[1], live);
    expect(parsed && fwsig::verify(FW_PUBLIC_KEY_RAW, live, argv[2]), true, "the live beta.json signature verifies over the live .bin");
  }
  printf(fails ? "%d FAILED\n" : "all passed\n", fails);
  return fails ? 1 : 0;
}
