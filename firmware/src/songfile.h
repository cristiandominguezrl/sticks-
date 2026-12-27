// The song file a stick keeps in its own storage (tools/parade_bake.py --blob writes it; the layout
// is described there). Read in place: the Song table points into the file. No ESP code here, so the
// tests on a computer read files exactly as a stick does (test/songstore).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "parade.h"

namespace songfile {

static const uint32_t HEADER = 32, SONG = 40, FORMAT = 1;
static const uint32_t FLAG_SCORE2 = 1;
static const int MAX_SONGS = 200;

// CRC-32 as zlib's (crc32(0, ...)), a bit at a time: no table to keep in memory, and the song file
// is checked once at start-up and once after it is written.
inline uint32_t crc32(uint32_t crc, const uint8_t* p, size_t n) {
  crc = ~crc;
  while (n--) {
    crc ^= *p++;
    for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
  }
  return ~crc;
}

inline uint32_t u32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
inline uint16_t u16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }

struct Header {
  uint16_t format = 0, count = 0;
  uint32_t length = 0, crc = 0, flags = 0, kept = 0;
  char set[9] = "";
};

// The header alone: "" when it can be a song file of at most `room` bytes, else why not. Enough to
// refuse a file before anything is written.
inline const char* header(const uint8_t* p, size_t have, size_t room, Header* h) {
  if (have < HEADER) return "short";
  if (memcmp(p, "STKS", 4)) return "notSongs";
  h->format = u16(p + 4);
  h->count = u16(p + 6);
  h->length = u32(p + 8);
  h->crc = u32(p + 12);
  h->flags = u32(p + 16);
  memcpy(h->set, p + 20, 8);
  h->set[8] = 0;
  h->kept = u32(p + 28);
  if (h->format != FORMAT) return "format";
  if (h->count > MAX_SONGS) return "tooMany";
  if (h->length > room) return "tooBig";
  if (h->length < HEADER + SONG * (uint32_t)h->count || h->length % 4) return "badLength";
  return "";
}

// The whole file, `have` bytes of it at p (4-byte aligned). Fills out[0..count) with songs that
// point into p. Returns "" or why the file is refused; nothing in it is used then.
inline const char* read(const uint8_t* p, size_t have, size_t room, Header* h, parade::Song* out, int outRoom) {
  const char* why = header(p, have, room, h);
  if (why[0]) return why;
  if (have < h->length) return "short";
  if (crc32(0, p + HEADER, h->length - HEADER) != h->crc) return "crc";
  if (h->count > outRoom) return "tooMany";
  const uint32_t len = h->length;
  auto inside = [len](uint32_t at, uint64_t bytes) { return at >= HEADER && at + bytes <= len; };
  auto str = [&](uint32_t at, size_t most) -> const char* {
    if (!inside(at, 1)) return nullptr;
    const char* s = (const char*)(p + at);
    size_t n = strnlen(s, len - at);
    return n < len - at && n <= most ? s : nullptr;
  };
  for (int i = 0; i < h->count; i++) {
    const uint8_t* e = p + HEADER + SONG * i;
    uint32_t idAt = u32(e), titleAt = u32(e + 4), dur = u32(e + 8), cuesAt = u32(e + 12), cueCount = u32(e + 16);
    uint32_t firstBeat = u32(e + 20), beatsAt = u32(e + 24), beatCount = u32(e + 28), packAt = u32(e + 32), packSize = u32(e + 36);
    parade::Song& s = out[i];
    s.id = str(idAt, 11);
    s.title = str(titleAt, 200);
    if (!s.id || !s.title) return "badSong";
    if (cueCount > 0xFFFF || beatCount > 0xFFFF) return "badSong";
    if (cuesAt % 4 || !inside(cuesAt, (uint64_t)sizeof(parade::Cue) * (cueCount ? cueCount : 1))) return "badSong";
    uint32_t gaps = beatCount > 1 ? beatCount - 1 : 1;
    if (beatsAt % 2 || !inside(beatsAt, 2ull * gaps)) return "badSong";
    if (packAt && (packAt % 4 || !packSize || !inside(packAt, packSize))) return "badSong";
    if (packAt && !(h->flags & FLAG_SCORE2)) return "badSong";
    s.durationMs = dur;
    s.cues = (const parade::Cue*)(p + cuesAt);
    s.cueCount = (uint16_t)cueCount;
    s.firstBeat = firstBeat;
    s.beatGaps = (const uint16_t*)(p + beatsAt);
    s.beatCount = (uint16_t)beatCount;
    s.pack = packAt ? p + packAt : nullptr;
    s.packSize = packAt ? packSize : 0;
    for (int j = 0; j < i; j++) if (!strcmp(out[j].id, s.id)) return "badSong";
  }
  return "";
}

}  // namespace songfile
