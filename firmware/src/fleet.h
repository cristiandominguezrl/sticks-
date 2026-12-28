// The stick's logbook, and its check-ins with sticks.party.
//
// The logbook (fleetlog.h) is always kept: hours powered, hours lit and by what, and how the stick
// started each time. It stays on the stick and shows in the app.
//
// Checking in is off until the owner says yes (POST /api/fleet {"share":true}). A stick that
// shares sends its logbook to http://sticks.party/fleet/checkin while it is on a router: every
// hour, or as often as the server's answer asks (10 minutes to a day). What it sends: its id,
// firmware version, number, group id, LED count, Wi-Fi signal, free memory and the logbook. Never
// a name, a network name, a password, an address or a song.
//
// A stick linked to an account (account.h) does what its owner chose there: after handing out a ticket
// it asks http://sticks.party/fleet/linked a few times whether it is linked and may report. If it
// may, sharing goes on; if not, it asks once a day whether that changed, and says nothing else.
//
// Plain HTTP, like the update feed (this Arduino core has no TLS), so anyone on the way can read a
// check-in, which is why nothing personal is in one. What they cannot do is fake one: each stick
// makes its own key pair the first time it checks in and signs every check-in with it (ECDSA
// P-256 over the body's SHA-256, micro-ecc). The private key never leaves the stick; the server
// remembers the public key it saw first for a stick, and each check-in carries the next number,
// so an old one sent again is refused.
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

namespace fleet {

void begin();                     // in setup(), after state::begin(): reads the logbook, counts this start
void loop();                      // counts, saves now and then, and checks in when it is time
void saveNow();                   // before a restart, so the last minutes are not lost

void logJson(JsonObject o);       // the logbook, for /api/system
void statusJson(JsonObject o);    // GET /api/fleet
// POST /api/fleet: {"share":true|false} | {"action":"checkin"}.
// Returns "" when taken, or why not: "off", "offline", "badRequest".
const char* command(JsonObjectConst in);

// For linking to an account (account.h). A ticket says "whoever holds this stood in front of me": the
// stick's id, the next number, its stick number, the time if it knows it, and its public key,
// signed. False when it could not be made. Takes up to a second.
const size_t TICKET_SIZE = 224;
bool ticket(char* out, size_t cap, uint32_t* number = nullptr);
void ask();                       // asks the server about the last ticket now instead of later; at most every 3 s
bool linked();                    // the server said so, last time it was asked
bool sharing();

}  // namespace fleet
