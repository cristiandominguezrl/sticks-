// Encode the already limited, physically ordered GRB bytes for clockless LEDs.
// Each emitted bit lasts 3 SPI clocks. A 0 is 100, a 1 is 110. Idle stays low.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace pearlwire {
constexpr int HZ = 2424242;
constexpr size_t QUIET = 96;  // at least 316 us of low data on each side
inline size_t length(size_t pixels) {
  return (2*QUIET + 9*pixels + 3) & ~size_t(3);
}
inline bool encode(const uint8_t* grb, size_t pixels, uint8_t* buffer, size_t capacity) {
  if (!grb || !buffer || !pixels || capacity < 2*QUIET || pixels > (capacity-2*QUIET)/9 || length(pixels)>capacity) return false;
  memset(buffer,0,QUIET);
  uint8_t* dst = buffer + QUIET;
  for (size_t i=0; i<3*pixels; ++i) {
    uint32_t bits=0;
    const uint8_t c=grb[i];
    for (uint32_t mask=128; mask; mask>>=1) bits=(bits<<3) | ((c & mask) ? 6u : 4u);
    *dst++ = uint8_t(bits >> 16);
    *dst++ = uint8_t(bits >> 8);
    *dst++ = uint8_t(bits);
  }
  memset(dst,0,length(pixels)-size_t(dst-buffer));
  return true;
}
}  // namespace pearlwire
