#include "songstore.h"

#include <esp_partition.h>
#include <esp_spi_flash.h>
#include <stdlib.h>

#include "songfile.h"

namespace songstore {

static const uint32_t HALF = 64 * 1024;
static const esp_partition_t* part = nullptr;
static const uint8_t* mapped = nullptr;
static spi_flash_mmap_handle_t mapping;
static parade::Song* table = nullptr;
static int songCount = 0;
static uint32_t usedAt = 0, usedSeq = 0, usedCrc = 0, usedBytes = 0;
static bool inUse = false;
static char set[9] = "";
static const char* why = "";      // why a file in storage is not used ("" when none is there)

// a song file at `at` in storage: its header, when it has a sound one
static bool headerAt(uint32_t at, songfile::Header* h) {
  return !songfile::header(mapped + at, part->size - at, part->size - at, h)[0];
}

void begin(bool score2Ok) {
  part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr);
  if (!part || part->size < 2 * HALF) { why = "noStorage"; return; }
  const void* p = nullptr;
  if (esp_partition_mmap(part, 0, part->size, SPI_FLASH_MMAP_DATA, &p, &mapping) != ESP_OK) { part = nullptr; why = "noStorage"; return; }
  mapped = (const uint8_t*)p;
  // the newest file that checks out; an older one in the other place if the newest does not
  uint32_t places[2] = {0, HALF};
  songfile::Header h[2];
  bool there[2] = {headerAt(0, &h[0]), headerAt(HALF, &h[1])};
  if (there[0] && h[0].length > HALF) there[1] = false;     // a big file covers both places
  int order[2] = {0, 1};
  if (there[1] && (!there[0] || h[1].kept > h[0].kept)) { order[0] = 1; order[1] = 0; }
  // read into room for the most songs a file may hold, then keep only what is used (heap, not
  // static memory: the firmware's static memory is nearly full)
  parade::Song* scratch = (parade::Song*)malloc(sizeof(parade::Song) * songfile::MAX_SONGS);
  if (!scratch) { why = "noMemory"; return; }
  for (int k : order) {
    if (!there[k]) continue;
    uint32_t at = places[k];
    songfile::Header hh;
    const char* w = songfile::read(mapped + at, part->size - at, part->size - at, &hh, scratch, songfile::MAX_SONGS);
    if (!w[0] && (hh.flags & songfile::FLAG_SCORE2) && !score2Ok) w = "needsScore2";
    if (w[0]) { if (!why[0]) why = w; continue; }
    table = (parade::Song*)realloc(scratch, sizeof(parade::Song) * (hh.count ? hh.count : 1));
    if (!table) { free(scratch); why = "noMemory"; return; }
    songCount = hh.count;
    usedAt = at; usedSeq = hh.kept; usedCrc = hh.crc; usedBytes = hh.length;
    strlcpy(set, hh.set, sizeof(set));
    inUse = true;
    why = "";
    Serial.printf("songstore: %d songs from storage (set %s, %u bytes, CRC %08x)\n", songCount, set, (unsigned)usedBytes, (unsigned)usedCrc);
    return;
  }
  free(scratch);
  if (why[0]) Serial.printf("songstore: the songs in storage are not used: %s\n", why);
}

bool stored() { return inUse; }
const parade::Song* songs() { return table; }
int count() { return songCount; }
const char* setName() { return set; }

void json(JsonObject o) {
  o["stored"] = inUse;
  if (inUse) {
    char crc[9];
    snprintf(crc, sizeof(crc), "%08x", (unsigned)usedCrc);
    o["crc"] = crc;
    o["storedBytes"] = usedBytes;
  }
  o["storeRoom"] = part ? part->size : 0;
  if (why[0]) o["storeError"] = why;
}

// ---------- writing ----------

static struct {
  bool on = false;
  uint32_t at = 0, total = 0, got = 0, crc = 0;
  uint8_t header[songfile::HEADER];
} w;

const char* start(const uint8_t* header, size_t have, size_t total) {
  w.on = false;
  if (!part) return "noStorage";
  songfile::Header h;
  const char* bad = songfile::header(header, have, part->size, &h);
  if (bad[0]) return bad;
  if (h.length != total) return "badLength";
  // into the place the songs in use are not in; a file over 64 KB into the whole storage
  w.at = h.length > HALF ? 0 : (inUse && usedAt == 0 && usedBytes <= HALF ? HALF : 0);
  uint32_t erase = (h.length + 4095) & ~4095u;
  if (esp_partition_erase_range(part, w.at, erase) != ESP_OK) return "storageFailed";
  memcpy(w.header, header, songfile::HEADER);
  uint32_t seq = usedSeq + 1;
  memcpy(w.header + 28, &seq, 4);        // which file is newest: kept for the stick
  w.total = h.length;
  w.got = songfile::HEADER;
  w.crc = 0;
  w.on = true;
  return "";
}

const char* add(const uint8_t* p, size_t n) {
  if (!w.on) return "notStarted";
  if (w.got + n > w.total) { abort(); return "badLength"; }
  if (esp_partition_write(part, w.at + w.got, p, n) != ESP_OK) { abort(); return "storageFailed"; }
  w.got += n;
  return "";
}

const char* finish() {
  if (!w.on) return "notStarted";
  if (w.got != w.total) { abort(); return "short"; }
  // read it back from storage: what was written, not what was sent
  const uint32_t BUF = 1024;
  uint8_t* buf = (uint8_t*)malloc(BUF);
  if (!buf) { abort(); return "noMemory"; }
  uint32_t crc = 0;
  bool readOk = true;
  for (uint32_t at = songfile::HEADER; readOk && at < w.total; at += BUF) {
    uint32_t n = min(BUF, w.total - at);
    readOk = esp_partition_read(part, w.at + at, buf, n) == ESP_OK;
    if (readOk) crc = songfile::crc32(crc, buf, n);
  }
  free(buf);
  if (!readOk) { abort(); return "storageFailed"; }
  if (crc != songfile::u32(w.header + 12)) { abort(); return "crc"; }
  // the header last: until it is written, the file is not there
  if (esp_partition_write(part, w.at, w.header, songfile::HEADER) != ESP_OK) { abort(); return "storageFailed"; }
  w.on = false;
  Serial.printf("songstore: new songs stored (%u bytes, CRC %08x), used from the next start\n", (unsigned)w.total, (unsigned)crc);
  return "";
}

void abort() {
  if (part && w.on) esp_partition_erase_range(part, w.at, 4096);   // no header: nothing there
  w.on = false;
}

const char* clear() {
  if (!part) return "noStorage";
  if (esp_partition_erase_range(part, 0, 4096) != ESP_OK || esp_partition_erase_range(part, HALF, 4096) != ESP_OK) return "storageFailed";
  Serial.println("songstore: stored songs cleared, from the next start");
  return "";
}

}  // namespace songstore
