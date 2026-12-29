// Wi-Fi. A stick with no network yet opens its own ("Setup new stick 548C") so a phone can give
// it one. A stick that has a network joins it and answers at http://sticks.local.
//
// With no router (AIL-236, a test build): a stick that has the set's own network saved
// (state::setNet) and finds no saved network in range hosts the set's network itself. The other
// sticks and the phones join it as they would a router, and the sticks talk as they always do.
// The lowest number hosts: a stick waits a little longer the higher its number, and joins the
// set's network if another stick has started it meanwhile.
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

namespace net {

enum Mode { SETUP, JOINING, ONLINE, HOSTING };

void begin();
void loop();
Mode mode();
uint32_t association();           // increments even if a quick reconnect falls between loop ticks
bool online();                    // ONLINE or HOSTING: the sticks can hear each other
// On a router, keeps an IPv4 name server first: call before looking a name up. True if it changed one.
bool keepIPv4NameServers();
int guests();                     // phones and sticks on the network this stick hosts
const char* setupName();          // name of the setup network
int channel();

struct Found { String ssid; int rssi; bool lock; };
int scan(Found* out, int max);    // networks in range, strongest first

// Tries to join while the setup network stays up, so the phone gets an answer.
// Returns "" on success, or "wrongPassword" / "notFound" / "noAnswer".
const char* tryJoin(const char* ssid, const char* pass);

bool scanning();                  // looking for a saved network: leave the radio's channel alone

void restartSoon(uint32_t ms = 800);
void hostNext();
// Away from home (AIL-376).
bool away();                      // on the set's network: hosting it, or joined to the stick that hosts it
String hostIp();                  // joined: the address of the stick that hosts; "" otherwise
// "Get this phone ready": at home, this stick also offers the set's network for two minutes, so a
// phone can join it once and know it from then on. Started by the main loop.
void awayReady();
uint32_t readyLeft();             // seconds left of that window, 0 when it is off                  // after the next restart, host the set's network at once (it was made a moment ago, so no other stick has it)

// Only the host (one stick on the whole network, mesh.h) answers to sticks.local; the others take
// a name of their own.
void lead(bool yes);
void describe();                  // update the "_sticks._tcp" record when the stick or its group changed

// A bench run (AIL-236 test build only), so hosting can be tried with the router still on. For
// `secs` seconds the stick records what it hears: packets from each stick, the leader's clock
// readings, its own frame rate. With `away` it acts as if no router were in range, so the set's
// own network is hosted or joined, and at the end it restarts and goes back to the router; the
// record survives the restart. `dropAt` > 0: a stick hosting at that second switches its radio off,
// as if the host were switched off. Without `away` it records on the router, for comparison.
// `live` (AIL-376): leave the router while running instead of restarting, as when sticks are carried
// out of range; `homeAfter` > 0: after that many seconds a host may listen for home and go back.
void bench(uint32_t secs, bool away, uint32_t dropAt, bool live = false, uint32_t homeAfter = 0);
void benchJson(JsonObject o);
#ifdef STICK_LINK_TEST
void linkTest(int kind);
#endif
void linkJson(JsonObject o);        // how the link to the router has held since the start, for /api/system     // the last run's record, if any

}  // namespace net
