// Linking this stick to its owner's Sticks! account.
//
// Somebody on the same network asks for it in the stick's app (POST /api/link {"action":"show"}):
// the stick shows three colors for a minute, and only who can see it can say which. The right
// answer gets a ticket (fleet.h), signed with the stick's own key, that sticks.party/link/ trades
// for a link to the account of whoever is signed in there. The stick learns nothing about the
// account: it only hears, later, that it is linked and whether its owner lets it report.
//
// The app on an iPhone sends its keys along with the answer, and may then control the stick from
// anywhere (far.h). One look at the stick does both.
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

namespace account {

void begin();                          // in setup(), after fleet::begin()
bool colors(uint8_t code[3]);          // for lights.cpp: the colors to show now, bottom first, 0 to 5; false: none
void statusJson(JsonObject o);         // GET /api/link
// POST /api/link: {"action":"show"} | {"action":"answer","code":"052"} | {"action":"stop"} |
// {"action":"linked"}: the app has used the ticket. A stick with a phone put aside asks the server at once,
// and the reply says who was let in (far::whoJson).
// An answer may bring "far":{"sign","agree","label"}, a phone's keys. The reply then has "far" too:
// {"id","sign","agree","phone"}, or {"error"} (far::add). The ticket is good either way.
// Returns "" when done (with "seconds" or "ticket" in `out`), or why not: "busy", "locked" and
// "wrongColors" (with "seconds" until the next try), "noColors", "failed", "badRequest".
const char* command(JsonObjectConst in, JsonObject out);

}  // namespace account
