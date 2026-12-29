// When a stick that lost its router should start its radio again (net.cpp).
//
// Only the decisions, with no radio in them, so the tests can run them on a computer
// (test/link/link_test.cpp). Times are milliseconds and may wrap.
#pragma once
#include <stdint.h>

namespace linkguard {

static const uint32_t MINUTE = 60000;

// A stick that lost its router and hosts the set's own network listens for home between other
// work. Should those looks fail or keep missing the router, it would host for good, off the
// router and with nobody on its network (this fits what Wood 03 did on Dec 29). So a host nobody
// has joined leaves after a while and looks for every saved network with a radio started afresh.
// Each time it finds none it waits longer before the next.
struct Host {
  static const uint32_t FIRST = 5 * MINUTE, LAST = 30 * MINUTE;
  static const int BAD_ALONE = 4, BAD_WITH_GUESTS = 20;   // looks in a row that failed; one a 30 s
  uint32_t since = 0, wait = FIRST;
  int bad = 0;
  void started(uint32_t now) { since = now; bad = 0; }
  void looked(bool worked) { bad = worked ? 0 : bad + 1; }
  bool leave(uint32_t now, int guests) {
    if (guests > 0) { since = now; return bad >= BAD_WITH_GUESTS; }
    return bad >= BAD_ALONE || now - since >= wait;
  }
  void left() { bad = 0; wait = wait * 2 > LAST ? LAST : wait * 2; }
  void home() { wait = FIRST; }
};

// A link that is up in name only: the radio says it is joined, yet nothing comes through. Sticks
// call out all the time, so when a stick that has heard others hears none for a while it asks the
// router (a ping). An answer means the others are just off. None means the link is dead: join again.
struct Link {
  static const uint32_t FIRST = 90000, LAST = 30 * MINUTE;
  uint32_t last = 0, wait = FIRST;
  bool peers = false;
  void joined(uint32_t now) { last = now; }
  void heard(uint32_t now) { last = now; wait = FIRST; peers = true; }
  bool ask(uint32_t now) const { return peers && now - last >= wait; }
  void answered(uint32_t now) { last = now; wait = FIRST; }
  void rejoined(uint32_t now) { last = now; wait = wait * 2 > LAST ? LAST : wait * 2; }
};

}  // namespace linkguard
