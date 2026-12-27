// A signature check the stick can do with nothing downloaded: the real 0.9.30 beta release (its
// SHA-256 and the signature from its beta.json), checked once at start-up so the serial log and
// GET /api/update say whether this build can check signatures at all.
#pragma once
#include <stdint.h>

namespace fwselftest {
static const uint8_t HASH[32] = {
  0x83, 0x86, 0x76, 0xef, 0x6e, 0x6b, 0xbc, 0xc2, 0x16, 0x36, 0x9b, 0x02, 0xa5, 0xfd, 0x9b, 0x48,
  0x41, 0xd3, 0xbb, 0xf3, 0x05, 0x01, 0x05, 0x51, 0x51, 0x95, 0x39, 0x30, 0x1c, 0x2c, 0x9f, 0x7c,
};
static const char SIG[] = "MEYCIQCPdm46Orf/5mzCTYppG0iqL8muEDFp/FN6Yf81CtT0mwIhAOnxoS1c/K4WNHkYEeulM3znQUNzHVWrptLIz6qzOWrT";
// true when the vector verifies and the same vector with one bit changed does not
bool run();
}  // namespace fwselftest
