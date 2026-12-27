#include "fwselftest.h"

#include <string.h>

#include "fwkey.h"
#include "fwsig.h"

namespace fwselftest {

bool run() {
  uint8_t bad[32];
  memcpy(bad, HASH, 32);
  bad[0] ^= 0x80;
  return fwsig::verify(FW_PUBLIC_KEY_RAW, HASH, SIG) && !fwsig::verify(FW_PUBLIC_KEY_RAW, bad, SIG);
}

}  // namespace fwselftest
