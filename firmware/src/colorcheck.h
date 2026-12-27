// The three colors that prove somebody is standing in front of the stick: it shows them, and they
// say which. Plain C++ with no Arduino in it, so test/fleet checks it on the computer.
// (Control from afar pairs the same way, with the same rules: farwire.h on its branch.)
#pragma once
#include <stdint.h>
#include <string.h>

namespace colorcheck {

const int CODE_LEN = 3, CODE_COLORS = 6;                // 150 codes: neighbors differ
const uint32_t WINDOW_MS = 60000;

// One try for each time the colors are shown. The first two wrong ones in a row cost nothing but
// new colors, because people slip. From the third on the stick waits before it shows any again,
// twice as long after each miss: half a minute, a minute, up to a day. A guess is right one time in
// 150, so guessing blind gets fourteen tries on the first day and one a day after that, and the
// owner sees every one.
inline uint32_t lockS(uint32_t misses) {
  if (misses < 3) return 0;
  if (misses > 14) return 86400;
  return 30u << (misses - 3);
}

struct Check {
  bool open = false;
  uint8_t code[CODE_LEN] = {0};
  uint32_t began = 0;
  uint32_t misses = 0;            // wrong tries in a row; kept across restarts by the firmware
  uint32_t lockedAt = 0;          // when the last one was, or the start-up after it
  bool locked(uint32_t now) const { return misses && now - lockedAt < lockS(misses) * 1000u; }
  uint32_t lockLeftS(uint32_t now) const { return locked(now) ? lockS(misses) - (now - lockedAt) / 1000u : 0; }
  bool showing(uint32_t now) const { return open && now - began < WINDOW_MS; }
  uint32_t showLeftS(uint32_t now) const { return showing(now) ? (WINDOW_MS - (now - began) + 999) / 1000u : 0; }

  // `random`: fresh random bytes. False while locked.
  bool begin(const uint8_t random[CODE_LEN], uint32_t now) {
    if (locked(now)) return false;
    // Never the same color twice side by side: two equal parts would look like one.
    code[0] = random[0] % CODE_COLORS;
    for (int i = 1; i < CODE_LEN; i++) code[i] = (code[i - 1] + 1 + random[i] % (CODE_COLORS - 1)) % CODE_COLORS;
    began = now;
    open = true;
    return true;
  }
  void stop() { open = false; memset(code, 0, sizeof(code)); }
  // `text`: three digits 0 to 5, bottom of the stick first.
  // Returns 1 right, 0 wrong (the colors go out, and lockS says how long for), -1 no colors showing.
  int answer(const char* text, uint32_t now) {
    if (!showing(now)) { stop(); return -1; }
    uint8_t diff = strlen(text) == (size_t)CODE_LEN ? 0 : 1;
    for (int i = 0; i < CODE_LEN && text[i]; i++) diff |= (uint8_t)(text[i] - '0') ^ code[i];
    stop();
    if (diff) { misses++; lockedAt = now; return 0; }
    misses = 0;
    return 1;
  }
};

}  // namespace colorcheck
