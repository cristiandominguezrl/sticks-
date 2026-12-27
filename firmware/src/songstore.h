// Songs kept in the stick's own storage, so they stay through firmware updates (the "spiffs" data
// partition, which an update does not touch; no file system on it). The song file
// (tools/parade_bake.py --blob, src/songfile.h) is read in place. Songs stored here win over the
// songs built into the firmware.
//
// Two places of 64 KB: a new file goes into the one the songs in use are not in, so a file that
// arrives damaged leaves the old songs as they were. A file over 64 KB takes the whole 128 KB, and
// then a damaged one leaves no stored songs (the firmware's own, if any, are used).
#pragma once
#include <ArduinoJson.h>
#include <stddef.h>
#include <stdint.h>

#include "parade.h"

namespace songstore {

// At start-up, before the songs are used. score2Ok: this firmware can play score2 songs; stored
// songs that need it are not used otherwise.
void begin(bool score2Ok);

bool stored();                    // songs from storage are in use
const parade::Song* songs();      // the stored songs (when stored())
int count();
const char* setName();
void json(JsonObject o);          // "stored", "crc", "storedBytes", "storeRoom", "storeError" (why a file there is not used)

// Writing a new file (POST /api/songs). start() with its first 32 bytes and its full size: "" or
// why it is refused, before anything is written. Then add() every byte after those 32, in order,
// and finish(): "" when the file is in storage and checks out (it is used from the next start).
const char* start(const uint8_t* header, size_t have, size_t total);
const char* add(const uint8_t* p, size_t n);
const char* finish();
void abort();
const char* clear();              // DELETE /api/songs: no stored songs from the next start

}  // namespace songstore
