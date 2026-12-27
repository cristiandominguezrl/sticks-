#include <assert.h>
#include <stdio.h>
#include <strings.h>
#include "origin.h"

using origin::hostOk;
using origin::originOk;

int main() {
  // not a browser: the iPhone app's own requests, Home Assistant, Composer, scripts
  assert(originOk(nullptr, "sticks.local"));
  assert(originOk("", "192.168.1.40"));

  // the app the stick serves, by name and by address
  assert(originOk("http://sticks.local", "sticks.local"));
  assert(originOk("http://Sticks.local", "sticks.local"));
  assert(originOk("http://192.168.1.40", "192.168.1.40"));
  // one stick's app updating another stick
  assert(originOk("http://192.168.1.40", "192.168.1.41"));
  assert(originOk("http://sticks.local", "10.0.0.7"));
  assert(originOk("http://sticks-c40c.local", "192.168.4.1"));
  // a games program or Home Assistant on the same network, a simulator on this computer
  assert(originOk("http://192.168.1.20:8080", "192.168.1.40"));
  assert(originOk("http://homeassistant.local:8123", "192.168.1.40"));
  assert(originOk("http://localhost:5173", "192.168.1.40"));
  assert(originOk("http://172.20.10.2", "172.20.10.1"));
  // the iPhone app's page
  assert(originOk("sticks://app", "192.168.1.40"));
  // a phone on the setup network asked for some other name and got the app
  assert(originOk("http://captive.apple.com", "captive.apple.com"));

  // pages from the internet
  assert(!originOk("https://evil.example", "sticks.local"));
  assert(!originOk("http://evil.example", "192.168.1.40"));
  assert(!originOk("https://evil.example", "evil.example"));        // https is never the stick's own page
  assert(!originOk("http://8.8.8.8", "192.168.1.40"));
  assert(!originOk("http://172.32.0.1", "192.168.1.40"));
  assert(!originOk("null", "sticks.local"));
  assert(!originOk("file://", "sticks.local"));
  assert(!originOk("sticks://other", "sticks.local"));
  // look-alikes
  assert(!originOk("http://sticks.local.evil.example", "sticks.local"));
  assert(!originOk("http://192.168.1.40.evil.example", "192.168.1.40"));
  assert(!originOk("http://evil.example/.local", "sticks.local"));
  assert(!originOk("http://192.168.1.40@evil.example", "192.168.1.40"));
  assert(!originOk("http://.local", "sticks.local"));
  assert(!originOk("http://1920.168.1.1", "sticks.local"));

  // the name asked for, on a router
  assert(hostOk("sticks.local", false));
  assert(hostOk("STICKS-C40C.local:80", false));
  assert(hostOk("192.168.1.40", false));
  assert(hostOk("192.168.1.40:80", false));
  assert(hostOk(nullptr, false));
  assert(hostOk("", false));
  assert(!hostOk("evil.example", false));                            // a name pointed at the stick
  assert(!hostOk("sticks.local.evil.example", false));
  assert(!hostOk("captive.apple.com", false));
  // on the stick's own network every name is the stick
  assert(hostOk("captive.apple.com", true));
  assert(hostOk("connectivitycheck.gstatic.com", true));

  puts("origin: ok");
  return 0;
}
