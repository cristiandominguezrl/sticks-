#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "fwcheck.h"

using fwupdate::CheckSchedule;

static void test(uint32_t now) {
  CheckSchedule schedule;
  schedule.observe(now, false, 1);             // setup or the sticks' own network
  assert(!schedule.due(now + 50000000));
  schedule.observe(now, true, 2);
  assert(!schedule.checked());
  schedule.observe(now + 4999, true, 2);
  assert(!schedule.due(now + 4999));
  assert(schedule.due(now + 5000));

  now += 5200;
  schedule.finish(now, schedule.session(), true);
  assert(schedule.checked());
  assert(!schedule.due(now + 43199999));
  assert(schedule.due(now + 43200000));

  // The same stick returns without a reboot. It needn't wait twelve hours.
  schedule.observe(++now, false, 2);
  assert(!schedule.due(now + 43200000));
  schedule.observe(++now, true, 2);
  assert(!schedule.checked());
  assert(schedule.due(now + 5000));
  const auto old = schedule.session();
  now += 5000;

  // Even a disconnect and reassociation between polls counts. A stale
  // completion cannot turn off the check for the fresh connection.
  schedule.observe(++now, true, 3);
  schedule.finish(now + 200, old, true);
  assert(!schedule.checked());
  assert(!schedule.due(now + 4999));
  assert(schedule.due(now + 5000));
  now += 5000;
  const uint32_t retry[] = {30000, 120000, 600000, 3600000, 3600000};
  for (auto interval : retry) {
    schedule.finish(now, schedule.session(), false);
    assert(!schedule.checked());
    assert(!schedule.due(now + interval - 1));
    assert(schedule.due(now + interval));
    now += interval;
  }

  schedule.observe(++now, true, 4);
  schedule.finish(now + 2000, schedule.session(), true); // app asked first
  assert(schedule.checked() && !schedule.due(now + 5000));
  schedule.changeChannel();
  assert(!schedule.checked());
  schedule.finish(now + 2500, schedule.session(), false);
  assert(schedule.due(now + 32500));
}

int main() {
  test(0);
  test(UINT32_MAX - 2440);
  test(UINT32_MAX - 11000);
  test(UINT32_MAX - 3000000);
  puts("Router join, reconnect, stale responses, retries, manual checks and timer rollover passed.");
}
