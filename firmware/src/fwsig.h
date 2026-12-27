// Release signatures: ECDSA P-256 over a build's SHA-256, checked with micro-ecc (lib/micro-ecc).
// The Arduino core these sticks use is built without mbedtls' elliptic-curve code, so mbedtls
// cannot check these signatures at all; this file does it on its own. No Arduino here: the same
// code runs in test/fwsig on the computer.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace fwsig {

// base64 or base64url, padding optional. Returns the number of bytes, or -1.
int base64Decode(const char* in, uint8_t* out, size_t cap);

// An ECDSA signature as DER (SEQUENCE of two INTEGERs) to the 64 raw bytes r then s.
bool derToRaw(const uint8_t* der, size_t len, uint8_t raw[64]);

// `sigB64`: the signature as written in the feed. `pub`: the key, 64 raw bytes (X then Y).
bool verify(const uint8_t pub[64], const uint8_t hash[32], const char* sigB64);

}  // namespace fwsig
