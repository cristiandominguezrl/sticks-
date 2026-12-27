// The three colors that prove somebody is standing in front of the stick: it shows them, and they
// say which. Plain C++ with no Arduino in it, so test/fleet checks it on the computer.
// (Control from afar pairs the same way, with the same rules: farwire.h on its branch.)
#pragma once
#include <stdint.h>
#include <string.h>

namespace colorcheck {

const int CODE_LEN = 3, CODE_COLORS = 6;                // 216 codes
const uint32_t WINDOW_MS = 60000;

// One try for each time the colors are shown. After a wrong one the stick will not show colors
// again for a while, twice as long after each miss in a row: half a minute, a minute, up to a day.
// A guess is right one time in 216, so guessing blind takes weeks, and the owner sees every try.
inline uint32_t lockS(uint32_t misses) {
  if (!misses) return 0;
  if (misses > 12) return 86400;
  uint32_t s = 15u << misses;
  return s > 86400 ? 86400 : s;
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
    for (int i = 0; i < CODE_LEN; i++) code[i] = random[i] % CODE_COLORS;   // 256 is not a multiple of 6: the skew is one part in 43
    began = now;
    open = true;
    return true;
  }
  void stop() { open = false; memset(code, 0, sizeof(code)); }
  // `text`: three digits 0 to 5, bottom of the stick first.
  // Returns 1 right, 0 wrong (the colors go out, and the lock starts), -1 no colors showing.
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
