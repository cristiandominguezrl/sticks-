// Personal effects: effects somebody was given on their account, which the app saves on the stick as
// small files (src/fxvm.h plays them). They are kept in the settings storage, so they stay through
// firmware updates. Their ids begin with "x-", which no built-in effect's does.
#pragma once
#include <ArduinoJson.h>
#include <stddef.h>
#include <stdint.h>

#include "effects.h"

namespace personal {

const int MOST = 12;              // effects a stick keeps

void begin();                     // before state::begin(): the saved scene may name one
bool has(const char* id);         // call these two with the state locked
const fx::Effect* find(const char* id);   // ready to draw, or null. Only the task that paints asks.

void rest(const fx::Effect* shown);       // no fade is running and this is what shows: gives back the memory of any other

const char* put(const uint8_t* file, size_t n);   // "" when it is saved, else why not. Replaces one with the same id.
const char* clear();              // takes them all off
void json(JsonArray a);           // id and crc of each

}  // namespace personal
