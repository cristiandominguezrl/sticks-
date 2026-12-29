#include <stdio.h>
#include "linkguard.h"
using namespace linkguard;
static int bad = 0, n = 0;
static void check(bool ok, const char* what) { n++; if (!ok) { bad++; printf("FAILED: %s\n", what); } }

static void run(uint32_t t) {
  Host h;
  h.started(t);
  check(!h.leave(t + 5 * MINUTE - 1, 0), "a host stays for five minutes");
  check(h.leave(t + 5 * MINUTE, 0), "then a host with no guests looks for home");
  h.left(); h.started(t);
  check(!h.leave(t + 10 * MINUTE - 1, 0) && h.leave(t + 10 * MINUTE, 0), "twice as long the next time");
  for (int i = 0; i < 10; i++) h.left();
  h.started(t);
  check(!h.leave(t + 30 * MINUTE - 1, 0) && h.leave(t + 30 * MINUTE, 0), "never more than half an hour");
  h.home(); h.started(t);
  check(h.leave(t + 5 * MINUTE, 0), "five minutes again once it was home");
  h.started(t);
  check(!h.leave(t + 40 * MINUTE, 2), "a host with guests stays");
  check(!h.leave(t + 44 * MINUTE, 0) && h.leave(t + 45 * MINUTE, 0), "and counts from when the last one left");
  h.started(t);
  for (int i = 0; i < 3; i++) h.looked(false);
  check(!h.leave(t + 1, 0), "three failed looks are not enough");
  h.looked(true); h.looked(false);
  check(!h.leave(t + 1, 0), "a look that worked starts the count again");
  for (int i = 0; i < 3; i++) h.looked(false);
  check(h.leave(t + 1, 0) && !h.leave(t + 1, 1), "four in a row: a host with no guests leaves at once");
  for (int i = 0; i < 16; i++) h.looked(false);
  check(h.leave(t + 1, 1), "after twenty a host with guests does too");

  Link l;
  l.joined(t);
  check(!l.ask(t + 500 * MINUTE), "a stick that never heard another asks nothing");
  l.heard(t);
  check(!l.ask(t + 89999) && l.ask(t + 90000), "silence for 90 s: ask the router");
  l.answered(t + 90000);
  check(!l.ask(t + 179999) && l.ask(t + 180000), "the router answered: ask again 90 s later");
  l.rejoined(t);
  l.joined(t + 3000);
  check(!l.ask(t + 182999) && l.ask(t + 183000), "after joining again it waits twice as long");
  for (int i = 0; i < 12; i++) l.rejoined(t);
  check(!l.ask(t + 30 * MINUTE - 1) && l.ask(t + 30 * MINUTE), "never more than half an hour");
  l.heard(t);
  check(l.ask(t + 90000), "90 s again once a stick was heard");
}

int main() {
  run(1000);
  run(0xFFFFFFFFu - 60000);   // the clock wraps after 49 days
  printf("link: %d checks, %d failed\n", n, bad);
  return bad != 0;
}
