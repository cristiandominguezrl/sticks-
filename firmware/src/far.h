// Control from afar: a phone that is not on the stick's network changes what the sticks show.
//
// Nothing here runs until a phone has been let in, at home, while the stick is being linked to its
// owner's account (account.h): the stick shows three colors, the person taps them in the app, and the
// app sends the phone's two public keys along with the answer. Only someone who can see the stick
// knows the colors. The stick answers with its own two public keys and puts the phone's aside. The phone
// is let in once the account's server says that the ticket given out with it linked the stick: not
// before the person pressed Link, and not on a stick that is somebody else's.
//
// The keys go from phone to stick on the network they share. The account's server never sees them and
// cannot let a phone in: it can only have phones forgotten. When the stick hears that it was unlinked, every
// phone is; when it hears that it is somebody else's now, every phone from before is (fleet.cpp).
//
// A stick with a phone, on a router with internet, keeps one WebSocket open to
// sticks.party (plain HTTP). The relay there (far/worker.js) lets only those phones talk to
// it. Every message between phone and stick is sealed with a key the relay never has
// (farwire.h), so neither the relay nor anyone on the way can read a command, change one, make
// one or play one again.
//
// A phone afar can do what the Effects screen does and no more (farwire::allowed): nothing that
// touches a network, a number, a name, the hardware settings or the firmware. It is told what the
// phones at home are told about the scene, the sticks and the show. A command for the group goes
// on to the other sticks the way a phone's at home does, so one stick with a line reaches its group.
//
// The line costs memory, so it is the first thing to go: it is not opened with little free, and
// is closed when memory gets short, and the show goes on.
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

namespace far {

void begin();                     // in setup(), after state::begin()
void loop();                      // starts the far link's own task when there is work for it

void statusJson(JsonObject o);    // GET /api/far: the line, the phones (names only), this stick's public keys
// Puts a phone aside, after the right answer to the colors: {"sign":<base64, 64 bytes>,"agree":<the same>,
// "label":"…"}. `ticket`: the number of the ticket given out with it. Returns "" and fills in
// {"id","sign","agree","phone"}, or "badKey", "full" (eight phones), "failed". Takes up to a few seconds.
// Only the last one is kept, in memory alone, until confirm() or a restart.
const char* add(JsonObjectConst in, uint32_t ticket, JsonObject out);
void confirm(uint32_t ticket);           // this ticket linked the stick: the phone that came with it is let in
bool waiting();                          // a phone is still put aside
void whoJson(JsonObject o);              // {"in":[<phone id>, ...],"aside":true}: who was let in, and whether one waits
const char* forget(const char* phone);   // DELETE /api/far/<phone id>: "" or "unknown"
void forgetBefore(uint32_t ticket);      // every phone let in with an earlier ticket than this; UINT32_MAX: all

// What the phones at home are being told, for the phones afar. Called from any task; returns at
// once when no phone afar is listening.
void news(const char* type);          // "scene" or "sticks" changed: phones afar are told, by the far link's own task

}  // namespace far
