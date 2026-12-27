// The song file (tools/parade_bake.py --blob, src/songfile.h) holds exactly the songs the header
// bake holds, and a damaged file is refused. Built by run.sh with parade_data.h baked from the
// same folder.
#include <stdio.h>
#include <stdlib.h>

#include <vector>

#include "parade_data.h"
#include "songfile.h"

using namespace parade;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static size_t ROOM = 1 << 24;   // the stick's storage is 128 KB; the file's fit is checked there
static const char* readFile(std::vector<uint32_t>& buf, std::vector<uint8_t> bytes, Song* out, songfile::Header* h, size_t room = ROOM) {
  buf.assign((bytes.size() + 3) / 4 + 1, 0);   // 4-byte aligned, as the stick maps it
  memcpy(buf.data(), bytes.data(), bytes.size());
  return songfile::read((const uint8_t*)buf.data(), bytes.size(), room, h, out, songfile::MAX_SONGS);
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  FILE* f = fopen(argv[1], "rb");
  if (!f) return 2;
  std::vector<uint8_t> file;
  int c;
  while ((c = fgetc(f)) != EOF) file.push_back((uint8_t)c);
  fclose(f);

  static Song got[songfile::MAX_SONGS];
  std::vector<uint32_t> buf;
  songfile::Header h;
  const char* why = readFile(buf, file, got, &h);
  CHECK(!why[0], "the baked file is refused: %s", why);
  CHECK(h.count == SONG_COUNT, "%d songs in the file, %d in the header", h.count, SONG_COUNT);
  CHECK(h.length == file.size(), "length %u, file %zu", (unsigned)h.length, file.size());
  for (int i = 0; !why[0] && i < SONG_COUNT && i < h.count; i++) {
    const Song &a = SONGS[i], &b = got[i];
    CHECK(!strcmp(a.id, b.id) && !strcmp(a.title, b.title), "song %d: id or title differs", i);
    CHECK(a.durationMs == b.durationMs && a.cueCount == b.cueCount && a.firstBeat == b.firstBeat && a.beatCount == b.beatCount,
          "song %s: numbers differ", a.id);
    CHECK(!memcmp(a.cues, b.cues, sizeof(Cue) * a.cueCount), "song %s: cues differ", a.id);
    if (a.beatCount > 1) CHECK(!memcmp(a.beatGaps, b.beatGaps, 2 * (a.beatCount - 1)), "song %s: beats differ", a.id);
    CHECK((a.pack == nullptr) == (b.pack == nullptr) && a.packSize == b.packSize, "song %s: pack differs", a.id);
    if (a.pack && b.pack) CHECK(!memcmp(a.pack, b.pack, a.packSize), "song %s: pack bytes differ", a.id);
    CHECK(((uintptr_t)b.cues & 3) == 0, "song %s: cues not 4-byte aligned", a.id);
  }
  // the same CRC as zlib's
  CHECK(songfile::crc32(0, (const uint8_t*)"123456789", 9) == 0xCBF43926u, "CRC-32 is not zlib's");

  // damaged files are refused
  auto refused = [&](const char* what, std::vector<uint8_t> bad, size_t room = ROOM) {
    songfile::Header hb;
    const char* w = readFile(buf, bad, got, &hb, room);
    CHECK(w[0], "accepted %s", what);
  };
  for (size_t at : {(size_t)songfile::HEADER, file.size() / 2, file.size() - 1}) {
    std::vector<uint8_t> bad = file;
    bad[at] ^= 0x40;
    refused("a flipped byte", bad);
  }
  refused("a cut file", std::vector<uint8_t>(file.begin(), file.begin() + file.size() / 2));
  refused("only the header", std::vector<uint8_t>(file.begin(), file.begin() + songfile::HEADER));
  refused("nothing", std::vector<uint8_t>());
  std::vector<uint8_t> junk(4096);
  for (size_t i = 0; i < junk.size(); i++) junk[i] = (uint8_t)(i * 2654435761u >> 13);
  refused("garbage", junk);
  { std::vector<uint8_t> bad = file; bad[0] = 'X'; refused("a wrong magic", bad); }
  { std::vector<uint8_t> bad = file; bad[4] = 9; refused("an unknown format", bad); }
  refused("a file bigger than the room", file, file.size() - 4);
  { std::vector<uint8_t> bad = file; bad[8] += 4; refused("a length past the end", bad); }
  if (h.count) {   // an offset that points outside the file, with the CRC made right again
    std::vector<uint8_t> bad = file;
    bad[songfile::HEADER + 12] = 0xFF; bad[songfile::HEADER + 13] = 0xFF; bad[songfile::HEADER + 14] = 0x0F;
    uint32_t crc = songfile::crc32(0, bad.data() + songfile::HEADER, bad.size() - songfile::HEADER);
    memcpy(bad.data() + 12, &crc, 4);
    refused("cues outside the file", bad);
  }
  if (fails) return 1;
  printf("songstore: %d songs read back the same, %zu bytes; damaged files refused\n", h.count, file.size());
  return 0;
}
