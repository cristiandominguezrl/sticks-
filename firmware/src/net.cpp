#include "net.h"
#include "fleet.h"

#include <atomic>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include <Update.h>
#include <esp_netif.h>
#include <esp_wifi.h>
#include <lwip/dns.h>
#include <lwip/sockets.h>
#include <ping/ping_sock.h>

#include "lights.h"
#include "linkguard.h"
#include "loopwatch.h"
#include "pair.h"
#include "state.h"
#include "web.h"

namespace net {

static const char* LEADER_NAME = "sticks";
static const uint16_t STICKS_PORT = 4877;        // sticks talk to each other here, by UDP broadcast
static Mode current = JOINING;
static char ownName[20];                        // "sticks-c1f4": this stick's name when it does not lead
static bool leading = false;
// The port the sticks talk on. The library's WiFiUDP asks for memory for every packet it reads and
// crashes the stick when there is none, so this one reads into a buffer that is always there.
static int port = -1;
static void openPort() {
  if (port >= 0) close(port);
  port = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (port < 0) return;                         // tried again by loop()
  int yes = 1;
  setsockopt(port, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  setsockopt(port, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
  sockaddr_in at = {};
  at.sin_family = AF_INET;
  at.sin_port = htons(STICKS_PORT);
  at.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(port, (sockaddr*)&at, sizeof(at)) < 0) { close(port); port = -1; return; }
  fcntl(port, F_SETFL, O_NONBLOCK);
}
static char apName[24];
static DNSServer dns;
static uint32_t lastTry = 0, restartAt = 0;
static bool announced = false;

// Choosing a network. The stick scans, then tries the saved networks that are in range: the one it
// used last first, then the strongest. If none works it opens its setup network, and from there it
// looks again now and then, so it joins by itself when a saved network comes into range.
enum Phase { IDLE, SCANNING, TRYING };
static Phase phase = IDLE;
static state::Wifi candidates[state::MAX_SAVED];
static int candidateCount = 0, candidateAt = 0, emptyScans = 0;
static uint32_t phaseAt = 0, nextLook = 0, lookEvery = 30000;
static bool everOnline = false;
// Away from home (AIL-376): no saved router in range, so the stick looks only for the set's
// network, hosts it when its turn comes, and listens for home now and then while it hosts.
static bool awayMode = false;
static const uint32_t AWAY_AFTER_MS = 45000;    // the router gone this long while running: go away
static const int AWAY_SCANS = 2;                // full scans that find no router before going away at power-on
static const uint32_t DUP_LOOK_MS = 15000;      // a host checks this often that no other stick hosts the same network
static const uint32_t HOME_LOOK_MS = 30000;     // and listens for home this often
// Hosting the set's own network (AIL-236). 7 guests: 4 more sticks and up to 3 phones.
static const uint8_t HOST_CHANNEL = 6;
static const int HOST_GUESTS = 7;
static const uint32_t HOST_WAIT_MS = 6000;      // per number above 1: stick 1 hosts first
static const uint32_t HOST_LOST_MS = 6000;      // the set's network gone this long: look again
static uint32_t hostAt = 0, downSince = 0;
// Getting back to the router after losing it (linkguard.h), and what /api/system says about it.
static linkguard::Host hostGuard;
static linkguard::Link linkGuard;
static const uint32_t FRESH_EVERY_MS = 120000;  // the router gone, no set's network: start the radio again this often
static uint32_t freshAt = 0;
static uint32_t readyUntil = 0;                 // "Get this phone ready" is on until then (readyTick)
static volatile uint32_t drops = 0;             // times the router's link was lost since the start
static volatile uint8_t dropReason = 0;         // the Wi-Fi driver's reason for the last one
// Bench builds only (-DSTICK_LINK_TEST), to try each way back on a real stick: 1 the router is lost
// and no look for home sees it, 2 the link is up but nothing comes through, 3 the router is lost,
// no set's network is saved and asking again does not help. Over once the radio is started afresh.
#ifdef STICK_LINK_TEST
static volatile uint8_t testAsked = 0;
static uint8_t testing = 0;
void linkTest(int kind) { testAsked = kind; }
#else
static const uint8_t testing = 0;
#endif
static uint32_t radioStarts = 0, offMs = 0;     // radio started again to get back; how long the last loss took
// With only the set's network to look for, a stick looks for that one name on its channel, which
// takes under half a second, instead of scanning every channel, which takes about seven.
static const uint32_t QUICK_FIRST_MS = 2500;    // stick 1 looks this long before it hosts
static const uint32_t QUICK_EVERY_MS = 1200;    // between two looks
static uint32_t lookAt = 0, lookStarted = 0;
// "Host at once" asked for from the setup screen (hostNext): kept across the restart that follows.
static const uint32_t HOST_NEXT = 0x4057A11E;
RTC_NOINIT_ATTR static uint32_t hostNextFlag;
static bool hostNow = false;
static volatile bool phoneBusy = false;         // the app is scanning or testing a password
static const uint32_t TRY_MS = 12000, SCAN_MS = 10000, LOOK_MAX_MS = 300000;

// --- bench runs (AIL-236 test build; net.h, bench()) ---
// Kept in memory that a restart does not clear, so a run "away" from the router can be read once
// the stick is back on it. A power cut loses it; `magic` and `check` tell a record from noise.
struct BenchRecord {
  uint32_t magic, secs, dropAt;
  uint8_t away, done, events, sources, pending;
  struct { uint32_t t; char what; } event[24];
  struct { uint32_t ip, n, first, last, maxGap; char id[13]; } source[10];
  uint32_t clockN, clockSum, clockMax, clockOver20;
  float fpsMin, fpsSum, drawMax;
  uint32_t fpsN, guestsMax;
  // what the radio did: the host's network started (apOk, on apChan); scans and what they found
  int32_t apOk, apChan, scans, scanFail, scanMaxN, setSeen, looks, lookLast;
  // what the Wi-Fi driver reported: scans ended (status 0 = ok), how long one took, connections
  int32_t doneOk, doneBad, doneZero, durMin, durMax, starts, startFail, staConn, staDisc, lastReason, scansBefore;
  uint32_t check;
};
static const uint32_t BENCH_MAGIC = 0x5B3C2360;
RTC_NOINIT_ATTR static BenchRecord rec;
static bool benching = false, benchAway = false, benchSilent = false;
static uint32_t benchStart = 0, benchSampled = 0, benchHostedAt = 0;
static volatile bool benchAsked = false;
static volatile uint32_t askSecs = 0, askDrop = 0;
static volatile bool askAway = false;
// AIL-376 bench: `live` leaves the router while running (no restart), as when sticks are carried
// out; `homeAfter` > 0 lets a host listen for home again after that many seconds of the run.
static volatile bool askLive = false;
static volatile uint32_t askHome = 0;
static uint32_t benchHome = 0;

static uint32_t recCheck() {
  uint32_t h = 2166136261u;
  const uint8_t* p = (const uint8_t*)&rec;
  for (size_t i = 0; i < offsetof(BenchRecord, check); i++) h = (h ^ p[i]) * 16777619u;
  return h;
}
static void benchEvent(char what) {
  if (!benching || rec.events >= 24) return;
  rec.event[rec.events].t = millis() - benchStart;
  rec.event[rec.events++].what = what;
  Serial.printf("bench %.1f s: %c\n", (millis() - benchStart) / 1000.0, what);
}
static void benchHeard(uint32_t ip) {
  if (!benching) return;
  uint32_t t = millis() - benchStart;
  for (int i = 0; i < rec.sources; i++) {
    auto& s = rec.source[i];
    if (s.ip != ip) continue;
    if (t - s.last > s.maxGap) s.maxGap = t - s.last;
    s.last = t;
    s.n++;
    return;
  }
  if (rec.sources >= 10) return;
  auto& s = rec.source[rec.sources++];
  s.ip = ip; s.n = 1; s.first = s.last = t; s.maxGap = 0; s.id[0] = 0;
}

Mode mode() { return current; }
bool online() { return current == ONLINE || current == HOSTING; }
int guests() { return current == HOSTING ? WiFi.softAPgetStationNum() : 0; }
const char* setupName() { return apName; }
int channel() { return WiFi.channel(); }
void restartSoon(uint32_t ms) { restartAt = millis() + ms; }

static void startSetup() {
  current = SETUP;
  lights::setStatus(lights::SETUP);
  WiFi.mode(WIFI_AP_STA);          // the station half is used to scan and to test a password
  WiFi.softAP(apName, nullptr, 6);
  // every name resolves to this stick, so the phone's "sign in to network" page opens the app
  dns.start(53, "*", WiFi.softAPIP());
  pair::begin();
  Serial.printf("setup network \"%s\" at %s\n", apName, WiFi.softAPIP().toString().c_str());
}

// A scan started straight after another has ended fails at once with nothing found, and the next
// one started at once fails the same way, for good (bench run, Nov 30: thousands of 1 ms scans).
// So a scan starts SCAN_GAP_MS after it is asked for.
static const uint32_t SCAN_GAP_MS = 500;
static volatile uint32_t scanStartedAt = 0;
static uint32_t scanGo = 0;         // when the scan asked for starts; 0 = started
static void startScan() {
  WiFi.scanDelete();
  scanGo = (millis() + SCAN_GAP_MS) | 1;
  phase = SCANNING;
  phaseAt = millis();
}
// true while the scan asked for is waiting to start (and the moment it starts)
static bool scanWaiting(uint32_t now) {
  if (!scanGo) return false;
  if ((int32_t)(now - scanGo) < 0) return true;
  scanGo = 0;
  scanStartedAt = millis();
  // in the background, the lights running; up to 500 ms a channel, so the library waits 10 s for it
  int r = WiFi.scanNetworks(true, false, false, 500);
#ifdef STICK_RADIO_LOG
  Serial.printf("[radio %lu] scan start -> %d, mode %d, sta status %d\n", millis(), r, (int)WiFi.getMode(), (int)WiFi.status());
#endif
  if (benching) { rec.starts++; if (r != WIFI_SCAN_RUNNING) rec.startFail++; }
  phaseAt = now;
  return true;
}

// The saved networks found by the scan that has just finished.
static void gatherCandidates() {
  int n = WiFi.scanComplete();
  if (benching) {
    rec.scans++;
    if (n < 0) rec.scanFail++;
    if (n > rec.scanMaxN) rec.scanMaxN = n;
    for (int i = 0; i < n; i++) if (state::isSetNet(WiFi.SSID(i).c_str())) { rec.setSeen++; break; }
  }
  int rssi[state::MAX_SAVED];
  candidateCount = 0;
  state::lock();
  for (int s = 0; s < state::savedCount; s++) {
    int best = -1000;
    for (int i = 0; i < n; i++) if (WiFi.SSID(i) == state::saved[s].ssid && WiFi.RSSI(i) > best) best = WiFi.RSSI(i);
    if (best == -1000) continue;
    if (!strcmp(state::saved[s].ssid, state::wifi.ssid)) best = 1000;      // the one used last goes first
    if (state::isSetNet(state::saved[s].ssid)) best = -1000;              // a router in range comes before the set's network
    else if (benchAway || awayMode) continue;                                         // a bench run acts as if no router were in range
    int at = candidateCount++;
    while (at > 0 && rssi[at - 1] < best) { candidates[at] = candidates[at - 1]; rssi[at] = rssi[at - 1]; at--; }
    candidates[at] = state::saved[s];
    rssi[at] = best;
  }
  state::unlock();
  WiFi.scanDelete();
  candidateAt = 0;
}

static void tryCandidate() {
  WiFi.disconnect();
  WiFi.begin(candidates[candidateAt].ssid, candidates[candidateAt].pass);
  Serial.printf("joining \"%s\"\n", candidates[candidateAt].ssid);
  phase = TRYING;
  phaseAt = lastTry = millis();
}

static void startJoin() {
  current = JOINING;
  lights::setStatus(lights::JOINING);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(ownName);
  WiFi.setAutoReconnect(true);
}

static void backToSetup() {
  WiFi.disconnect();
  phase = IDLE;
  nextLook = millis() + lookEvery;
  startSetup();
}

static void announce(bool shared);
static void claimSoon();

static bool haveSetNet() {
  state::lock();
  bool have = state::setNet() != nullptr && testing != 3;
  state::unlock();
  return have;
}

static bool haveRouter() {
  state::lock();
  bool have = false;
  for (int i = 0; i < state::savedCount; i++) if (!state::isSetNet(state::saved[i].ssid)) have = true;
  state::unlock();
  return have;
}

// Hosts the set's own network: the phones and the other sticks join it as they would a router.
static void startHosting() {
  char ssid[33], pass[65];
  state::lock();
  const state::Wifi* own = state::setNet();
  strlcpy(ssid, own ? own->ssid : "", sizeof(ssid));
  strlcpy(pass, own ? own->pass : "", sizeof(pass));
  state::unlock();
  if (!ssid[0]) { backToSetup(); return; }
  hostAt = 0;
  phase = IDLE;
  WiFi.disconnect();
  WiFi.mode(WIFI_AP_STA);          // the station half listens for home and for a second host (hostTick)
  bool apOk = WiFi.softAP(ssid, pass, HOST_CHANNEL, 0, HOST_GUESTS);
  if (benching) { rec.apOk = apOk; rec.apChan = WiFi.channel(); }
  // A phone keeps its mobile data: the addresses this stick hands out name no router, so a phone
  // takes the network for a local one, reaches the sticks on it and sends the rest over mobile data.
  if (esp_netif_t* ap = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF")) {
    uint8_t router = 0;
    esp_netif_dhcps_stop(ap);
    esp_netif_dhcps_option(ap, ESP_NETIF_OP_SET, ESP_NETIF_ROUTER_SOLICITATION_ADDRESS, &router, sizeof(router));
    esp_netif_dhcps_start(ap);
  }
  // Reach: full power, and the narrow 20 MHz channel, which holds up better far away and among
  // other networks than the wide one.
  WiFi.setTxPower(WIFI_POWER_19_5dBm);
  esp_wifi_set_bandwidth(WIFI_IF_AP, WIFI_BW_HT20);
  // every name answers with this stick: the app opens at any address, and the phone's "is there
  // internet" check reaches web.cpp, which says yes
  dns.start(53, "*", WiFi.softAPIP());
  current = HOSTING;
  openPort();
  pair::begin();                   // new sticks nearby are heard, and given this network when added
  announced = false;
  announce(false);
  claimSoon();
  lights::holdStatus(false);
  lights::setStatus(lights::RUNNING);
  lights::joined();
  benchEvent('H');
  benchHostedAt = millis();
  hostGuard.started(millis());
  Serial.printf("hosting \"%s\" at %s\n", ssid, WiFi.softAPIP().toString().c_str());
}

// No saved network to join. With the set's own network saved, this stick hosts it, unless another
// stick starts it first: each waits HOST_WAIT_MS for each number above 1, looking all the while.
static void nothingToJoin(uint32_t now) {
  if (!hostAt) {
    state::lock();
    uint8_t slot = state::me.slot;
    state::unlock();
    hostAt = (now + HOST_WAIT_MS * (slot ? slot - 1 : 9)) | 1;
  }
  if ((int32_t)(now - hostAt) >= 0) {
    // A last look on the set's channel, for that network only: a full scan can miss a network
    // that has only just started, and two sticks then both host it (bench run, Nov 30).
    state::Wifi own = {};
    state::lock();
    if (const state::Wifi* s = state::setNet()) own = *s;
    state::unlock();
    WiFi.scanDelete();
    delay(SCAN_GAP_MS);              // not straight after the last scan (startScan)
    int found = own.ssid[0] ? WiFi.scanNetworks(false, false, false, 400, HOST_CHANNEL, own.ssid) : -9;
    bool there = found > 0;
    if (benching) { rec.looks++; rec.lookLast = found; }
    WiFi.scanDelete();
    if (there) {
      benchEvent('F');
      candidates[0] = own;
      candidateCount = 1;
      candidateAt = 0;
      tryCandidate();
      return;
    }
    startHosting();
  } else startScan();
}

// The set's network is the only one to look for: look for it by name on its channel, and host it
// when this stick's turn comes (stick 1 first, then HOST_WAIT_MS for each number above 1).
static bool onlySetNet() {
  state::lock();
  bool only = state::setNet() != nullptr && (state::savedCount == 1 || benchAway || awayMode);
  state::unlock();
  return only;
}
static void quickLook(uint32_t now) {
  scanGo = 0;
  if (!hostAt) {
    state::lock();
    uint8_t slot = state::me.slot;
    state::unlock();
    hostAt = (now + QUICK_FIRST_MS + HOST_WAIT_MS * (slot ? slot - 1 : 9)) | 1;
    lookAt = now + SCAN_GAP_MS;
  }
  if ((int32_t)(now - lookAt) < 0) return;
  state::Wifi own = {};
  state::lock();
  if (const state::Wifi* s = state::setNet()) own = *s;
  state::unlock();
  // In the background (AIL-376): a look that waited here held the lights for 400 ms each time.
  static bool looking = false;
  int found;
  if (!looking) {
    WiFi.scanDelete();
    if (own.ssid[0] && WiFi.scanNetworks(true, false, false, 400, HOST_CHANNEL, own.ssid) == WIFI_SCAN_RUNNING) {
      looking = true;
      lookStarted = now;
      return;
    }
    found = -9;
  } else {
    found = WiFi.scanComplete();
    if (found == WIFI_SCAN_RUNNING && now - lookStarted < 3000) return;
    looking = false;
  }
  if (benching) { rec.looks++; rec.lookLast = found; }
  WiFi.scanDelete();
  if (found > 0) {
    benchEvent('F');
    candidates[0] = own;
    candidateCount = 1;
    candidateAt = 0;
    tryCandidate();
    return;
  }
  if ((int32_t)(millis() - hostAt) >= 0) { startHosting(); return; }
  lookAt = millis() + QUICK_EVERY_MS;
}

static void freshRadio();

// Back from away: leave the set's network and look for every saved network again.
static void lookEverywhere() {
  awayMode = false;
  everOnline = false;
  emptyScans = 0;
  hostAt = 0;
  freshRadio();
  startScan();
}

// While hosting (AIL-376), in the background so the lights keep their pace: now and then look on
// the set's channel for a second stick hosting the same network (two that started at once, or
// two groups of sticks meeting): the one with the higher radio address gives way and joins the
// other. And listen for home on the router's channel: when a saved router is back in range, the
// host leaves, and the sticks that joined it follow it home.
enum HostLook { LOOK_NONE, LOOK_DUP, LOOK_HOME };
static HostLook hostLook = LOOK_NONE;
static uint32_t dupAt = 0, homeAt = 0;
static uint8_t homeRound = 0;
static void leaveHosting() {
#ifdef STICK_LINK_TEST
  testing = 0;
#endif
  WiFi.scanDelete();
  dns.stop();
  WiFi.softAPdisconnect(true);
  current = JOINING;
  hostLook = LOOK_NONE;
  lookEverywhere();
}
static void hostTick(uint32_t now) {
  if (hostLook == LOOK_NONE) {
    if (hostGuard.leave(now, WiFi.softAPgetStationNum()) && haveRouter()) {
      Serial.println("hosting for a while and not home: looking everywhere with a fresh radio");
      hostGuard.left();
      radioStarts++;
      benchEvent('L');
      leaveHosting();
      return;
    }
    if (now - dupAt >= DUP_LOOK_MS) {
      dupAt = now;
      char ssid[33] = "";
      state::lock();
      if (const state::Wifi* own = state::setNet()) strlcpy(ssid, own->ssid, sizeof(ssid));
      state::unlock();
      if (!ssid[0]) return;
      WiFi.scanDelete();
      if (WiFi.scanNetworks(true, false, false, 300, HOST_CHANNEL, ssid) == WIFI_SCAN_RUNNING) hostLook = LOOK_DUP;
    } else if (now - homeAt >= HOME_LOOK_MS) {
      homeAt = now;
      state::lock();
      bool routers = false;
      for (int i = 0; i < state::savedCount; i++) if (!state::isSetNet(state::saved[i].ssid)) routers = true;
      uint8_t ch = state::homeChannel();
      state::unlock();
      if (!routers) return;
      // Every other look is on the channel home was last on (1, 6, 11 in turn when none is
      // saved). The looks in between walk every channel: a router that restarted after an
      // outage often comes back on another one, and the host would wait there for good.
      static const uint8_t COMMON[] = {1, 6, 11};
      static const uint8_t EVERY[] = {1, 6, 11, 3, 8, 2, 9, 4, 10, 5, 7, 12, 13};
      uint8_t turn = homeRound >> 1;
      if (homeRound++ & 1) ch = EVERY[turn % sizeof(EVERY)];
      else if (!ch) ch = COMMON[turn % 3];
      WiFi.scanDelete();
      if (WiFi.scanNetworks(true, false, false, 250, ch) == WIFI_SCAN_RUNNING) hostLook = LOOK_HOME;
      else hostGuard.looked(false);
    }
    return;
  }
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;
  HostLook was = hostLook;
  hostLook = LOOK_NONE;
  if (was == LOOK_HOME) hostGuard.looked(n >= 0);
  if (n < 0) { WiFi.scanDelete(); return; }
  if (was == LOOK_DUP) {
    uint8_t mine[6];
    WiFi.softAPmacAddress(mine);
    for (int i = 0; i < n; i++) {
      const uint8_t* other = WiFi.BSSID(i);
      if (!other || memcmp(other, mine, 6) >= 0) continue;
      Serial.println("another stick hosts the set's network: joining it");
      benchEvent('Y');
      WiFi.scanDelete();
      state::Wifi own = {};
      state::lock();
      if (const state::Wifi* s = state::setNet()) own = *s;
      state::unlock();
      dns.stop();
      WiFi.softAPdisconnect(true);
      WiFi.mode(WIFI_STA);
      current = JOINING;
      everOnline = false;
      hostAt = 0;
      candidates[0] = own;
      candidateCount = 1;
      candidateAt = 0;
      tryCandidate();
      return;
    }
  } else {
    bool home = false;
    state::lock();
    for (int i = 0; i < n && !home; i++)
      for (int s = 0; s < state::savedCount; s++)
        if (!state::isSetNet(state::saved[s].ssid) && WiFi.SSID(i) == state::saved[s].ssid) { home = true; break; }
    state::unlock();
    if (home && testing != 1) {
      Serial.println("home is back in range: leaving the set's network");
      benchEvent('B');
      benchAway = false;              // a bench run that let the host listen for home: home it is
      leaveHosting();
      return;
    }
  }
  WiFi.scanDelete();
}

// Before the stick has been online: scan, then try each saved network in range.
static void choose(uint32_t now) {
  if (hostNow) { hostNow = false; startHosting(); return; }
  if (phase == SCANNING && onlySetNet()) { quickLook(now); return; }
  if (phase == SCANNING) {
    if (scanWaiting(now)) return;
    if (WiFi.scanComplete() == WIFI_SCAN_RUNNING && now - phaseAt < SCAN_MS) return;
    gatherCandidates();
    if (candidateCount) { tryCandidate(); return; }
    bool setNet = haveSetNet();
    // a scan can miss a network, more so right after power-on: look again (four times with no
    // set's network to fall back on; twice with one, then away)
    if (!hostAt && ++emptyScans < (setNet ? AWAY_SCANS : 4)) { startScan(); return; }
    if (setNet && !hostAt) {
      Serial.println("no router in range: away, looking for the set's network");
      awayMode = true;
      benchEvent('A');
      startScan();                    // the next loop looks for the set's network only (quickLook)
      return;
    }
    if (setNet) { nothingToJoin(now); return; }
    Serial.println("no saved network in range");
    lights::failed();
    backToSetup();
  } else if (phase == TRYING && now - phaseAt > TRY_MS) {
    if (++candidateAt < candidateCount) { tryCandidate(); return; }
    if (haveSetNet()) { nothingToJoin(now); return; }
    Serial.println("could not join a saved network");
    lights::failed();
    lookEvery = min(lookEvery * 2, LOOK_MAX_MS);          // wait longer before each new attempt
    backToSetup();
  }
}

// In setup: look for a saved network now and then, unless a phone is using the setup network.
static void lookFromSetup(uint32_t now) {
  if (!state::savedCount || phoneBusy) return;
  if (phase == IDLE) {
    if ((int32_t)(now - nextLook) < 0 || WiFi.softAPgetStationNum() > 0) return;
    startScan();
  } else if (phase == SCANNING) {
    if (scanWaiting(now)) return;
    if (WiFi.scanComplete() == WIFI_SCAN_RUNNING && now - phaseAt < SCAN_MS) return;
    gatherCandidates();
    phase = IDLE;
    nextLook = now + lookEvery;
    if (!candidateCount || WiFi.softAPgetStationNum() > 0) return;
    dns.stop();
    WiFi.softAPdisconnect(true);
    startJoin();
    emptyScans = 4;
    tryCandidate();
  }
}

bool scanning() { return phase == SCANNING; }

static void sendToSticks(void*, const char* data, size_t len) {
  if (!online()) return;
  if (port < 0) return;
  sockaddr_in to = {};
  to.sin_family = AF_INET;
  to.sin_port = htons(STICKS_PORT);
  to.sin_addr.s_addr = (uint32_t)(current == HOSTING ? WiFi.softAPBroadcastIP() : WiFi.broadcastIP());
  sendto(port, data, len, 0, (sockaddr*)&to, sizeof(to));
}
static void commandFromSticks(void*, JsonObjectConst cmd, bool mate) { web::fromSticks(cmd, mate); }

// Two sticks must never hold the name "sticks" at once: the network then renames the second one
// ("sticks-2") and the app's address stops working. So a stick that stops leading lets go of the
// name at once, and a stick that starts leading takes it a few seconds later. The leader also
// takes the name again every two minutes, which puts right anything that went wrong meanwhile.
static uint32_t claimAt = 0;   // when the leader next (re)takes the name; 0 = not leading
static const uint32_t CLAIM_AFTER_MS = 3000, CLAIM_EVERY_MS = 120000;

// What this stick tells the network about itself in its "_sticks._tcp" service (docs/interface.md,
// "Finding sticks"), so Home Assistant and other programs find every stick and its group without
// asking each one.
static char described[160] = "";
static void txt(bool force) {
  if (!announced) return;
  state::lock();
  char was[sizeof(described)];
  strlcpy(was, described, sizeof(was));
  snprintf(described, sizeof(described), "%s|%s|%s|%s|%s|%u", state::me.fw, state::me.group, state::me.groupName,
           state::me.name, model::isLong(state::me.leds) ? "long" : "short", state::me.slot);
  bool changed = force || strcmp(was, described);
  if (changed) {
    MDNS.addServiceTxt("sticks", "tcp", "mac", (const char*)state::me.id);
    MDNS.addServiceTxt("sticks", "tcp", "api", String(API_VERSION));
    MDNS.addServiceTxt("sticks", "tcp", "fw", (const char*)state::me.fw);
    MDNS.addServiceTxt("sticks", "tcp", "model", model::isLong(state::me.leds) ? "long" : "short");
    MDNS.addServiceTxt("sticks", "tcp", "group", (const char*)state::me.group);
    MDNS.addServiceTxt("sticks", "tcp", "gname", (const char*)state::me.groupName);
    MDNS.addServiceTxt("sticks", "tcp", "name", (const char*)state::me.name);
    MDNS.addServiceTxt("sticks", "tcp", "slot", String(state::me.slot));
  }
  state::unlock();
}
void describe() { txt(false); }

// Announces this stick on the network: under the shared name, or under its own. The "_sticks._tcp"
// service keeps the stick's own name as its instance, so it does not change when the host does.
static void announce(bool shared) {
  if (announced) MDNS.end();
  MDNS.begin(shared ? LEADER_NAME : ownName);
  MDNS.setInstanceName(ownName);
  MDNS.addService("http", "tcp", 80);
  MDNS.addService("sticks", "tcp", 80);
  announced = true;
  txt(true);
}

static void claimSoon() { if (leading) claimAt = (millis() + CLAIM_AFTER_MS) | 1; }

void lead(bool yes) {
  if (yes == leading) return;
  leading = yes;
  if (yes) claimAt = (millis() + CLAIM_AFTER_MS) | 1;
  else { claimAt = 0; if (online()) announce(false); }
  Serial.printf("%s\n", yes ? "leading: answering at http://sticks.local" : "following");
}

// Hears the other sticks and keeps the list of them up to date.
static void listen() {
  static char packet[1500];   // more than a heartbeat (mesh::HEARTBEAT_MAX)
  static uint32_t openAt = 0;
  if (port < 0 && millis() - openAt >= 1000) { openAt = millis(); openPort(); }
  if (port < 0) return;
  for (int turn = 0; turn < 32; turn++) {        // a flood must not keep the loop here
    sockaddr_in who = {};
    socklen_t size = sizeof(who);
    int len = recvfrom(port, packet, sizeof(packet) - 1, MSG_DONTWAIT, (sockaddr*)&who, &size);
    if (len < 0) break;
    if (!len) continue;
    const uint32_t from = who.sin_addr.s_addr;
    state::lock();
    state::sticks.receive(packet, len, from, millis());
    state::unlock();
    benchHeard(from);
    if (from != (uint32_t)WiFi.localIP() && testing != 2) linkGuard.heard(millis());
  }
}

void bench(uint32_t secs, bool away, uint32_t dropAt, bool live, uint32_t homeAfter) {
  askSecs = secs; askAway = away; askDrop = dropAt; askLive = live; askHome = homeAfter;
  benchAsked = true;   // started by loop(), which owns the radio
}

static void benchBegin() {
  benchAsked = false;
  memset(&rec, 0, sizeof(rec));
  rec.magic = BENCH_MAGIC;
  rec.secs = askSecs;
  rec.away = askAway;
  rec.dropAt = askDrop;
  rec.fpsMin = 1e9f;
  benching = true;
  benchStart = benchSampled = millis();
  state::lock();
  state::sticks.takeClockErr();
  state::unlock();
  benchEvent('S');
  if (!askAway) return;
  if (!haveSetNet()) { benchEvent('!'); return; }   // nothing to host or join: stays on the router
  if (askLive) {
    // Leaves the router now, the lights running, and acts as if no router were in range.
    benchAway = true;
    benchHome = askHome;
    WiFi.setAutoReconnect(false);
    WiFi.disconnect();
    return;
  }
  // Away from the router: restart and start as a stick switched on where no router is (begin()).
  // Leaving the router while running left the scans finding nothing (bench run, Nov 30).
  benching = false;
  rec.pending = 1;
  rec.check = recCheck();
  restartSoon(100);
}

// After a restart: a run away from the router that was asked for and has not started yet.
static void benchResume() {
  if (rec.magic != BENCH_MAGIC || !rec.pending || rec.done || rec.check != recCheck()) return;
  rec.pending = 0;
  rec.events = 0;
  rec.fpsMin = 1e9f;
  benching = benchAway = true;
  benchStart = benchSampled = millis();
  benchEvent('S');
}

// Back to a radio as it is after power-on. Scans started after leaving a network found nothing
// until this was done (bench run, Nov 30).
static void freshRadio() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  delay(50);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(ownName);
  WiFi.setAutoReconnect(true);
}

// Joins the router in use again, on a radio started afresh. The lights keep running.
static void rejoin() {
  state::Wifi w;
  state::lock();
  w = state::wifi;
  state::unlock();
  if (!w.ssid[0]) return;
  radioStarts++;
#ifdef STICK_LINK_TEST
  testing = 0;
#endif
  freshRadio();
  WiFi.begin(w.ssid, w.pass);
  lastTry = millis();
}

// Is the router still there? Asked only when a stick that heard others hears none (linkguard.h).
enum Ping { PING_NONE, PING_ASKED, PING_ANSWERED, PING_SILENT };
static volatile Ping ping = PING_NONE;
static void pingEnd(esp_ping_handle_t h, void*) {
  uint32_t got = 0;
  esp_ping_get_profile(h, ESP_PING_PROF_REPLY, &got, sizeof(got));
  esp_ping_delete_session(h);
  ping = got && testing != 2 ? PING_ANSWERED : PING_SILENT;
}
static void askRouter() {
  IPAddress gw = WiFi.gatewayIP();
  esp_ping_config_t c = ESP_PING_DEFAULT_CONFIG();
  IP_ADDR4(&c.target_addr, gw[0], gw[1], gw[2], gw[3]);
  c.count = 4;
  esp_ping_callbacks_t cb = {};
  cb.on_ping_end = pingEnd;
  esp_ping_handle_t h = nullptr;
  if (esp_ping_new_session(&c, &cb, &h) != ESP_OK) { linkGuard.answered(millis()); return; }   // no memory for it: next time
  ping = PING_ASKED;
  if (esp_ping_start(h) != ESP_OK) { ping = PING_NONE; esp_ping_delete_session(h); }
}
static void linkTick(uint32_t now) {
  if (ping == PING_ASKED) return;
  Ping was = ping;
  ping = PING_NONE;
  if (current != ONLINE || away() || benching || phoneBusy || readyUntil || Update.isRunning()) return;
  if (was == PING_ANSWERED) linkGuard.answered(now);
  if (!linkGuard.ask(now)) return;
  if (was != PING_SILENT) { askRouter(); return; }
  Serial.println("joined, but neither the router nor a stick answers: joining again");
  linkGuard.rejoined(now);          // counted as a drop when the loop sees the link go
  rejoin();
}

void linkJson(JsonObject o) {
  o["drops"] = drops;
  o["reason"] = dropReason;
  o["radioStarts"] = radioStarts;
  o["offMs"] = offMs;
}

static void benchEnd() {
  benchEvent('E');
  state::lock();
  for (int i = 0; i < rec.sources; i++)
    for (int p = 0; p < state::sticks.peerCount(); p++)
      if (state::sticks.peer(p).ip == rec.source[i].ip) strlcpy(rec.source[i].id, state::sticks.peer(p).id, 13);
  mesh::Mesh::ClockErr e = state::sticks.takeClockErr();
  state::unlock();
  rec.clockN = e.n; rec.clockSum = e.sum; rec.clockMax = e.max; rec.clockOver20 = e.over20;
  rec.done = 1;
  rec.check = recCheck();
  benching = false;
  if (benchAway) restartSoon(300);   // back to the router
}

// Once a second: the frame rate and the guests; and the host switched off at `dropAt`.
static void benchTick(uint32_t now) {
  if (!benching) return;
  if (now - benchSampled >= 1000) {
    benchSampled = now;
    float fps = lights::rate(), draw = lights::drawMs();
    if (fps < rec.fpsMin) rec.fpsMin = fps;
    rec.fpsSum += fps; rec.fpsN++;
    if (draw > rec.drawMax) rec.drawMax = draw;
    uint32_t g = guests();
    if (g > rec.guestsMax) rec.guestsMax = g;
  }
  // only the stick that was already hosting at `dropAt` goes off, not one that takes over later
  if (rec.dropAt && current == HOSTING && benchHostedAt && benchHostedAt - benchStart < rec.dropAt * 1000 &&
      now - benchStart >= rec.dropAt * 1000) {
    benchEvent('X');
    dns.stop();
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);
    current = JOINING;
    benchSilent = true;              // the radio stays off until the run ends
  }
  if (now - benchStart >= rec.secs * 1000) benchEnd();
}

void benchJson(JsonObject o) {
  if (rec.magic != BENCH_MAGIC || (rec.done && rec.check != recCheck())) return;
  o["secs"] = rec.secs;
  o["away"] = (bool)rec.away;
  o["dropAt"] = rec.dropAt;
  o["done"] = (bool)rec.done;
  JsonArray ev = o["events"].to<JsonArray>();
  for (int i = 0; i < rec.events && i < 24; i++) {
    JsonArray e = ev.add<JsonArray>();
    e.add(rec.event[i].t);
    e.add(String(rec.event[i].what));
  }
  JsonArray src = o["heard"].to<JsonArray>();
  for (int i = 0; i < rec.sources && i < 10; i++) {
    JsonObject s = src.add<JsonObject>();
    s["id"] = rec.source[i].id;
    s["ip"] = IPAddress(rec.source[i].ip).toString();
    s["n"] = rec.source[i].n;
    s["first"] = rec.source[i].first;
    s["last"] = rec.source[i].last;
    s["maxGap"] = rec.source[i].maxGap;
  }
  if (rec.done) {
    JsonObject c = o["clock"].to<JsonObject>();
    c["n"] = rec.clockN;
    c["meanMs"] = rec.clockN ? (float)rec.clockSum / rec.clockN : 0;
    c["maxMs"] = rec.clockMax;
    c["over20"] = rec.clockOver20;
  }
  o["fpsMin"] = rec.fpsN ? rec.fpsMin : 0;
  o["fpsMean"] = rec.fpsN ? rec.fpsSum / rec.fpsN : 0;
  o["drawMax"] = rec.drawMax;
  o["guestsMax"] = rec.guestsMax;
  JsonObject r = o["radio"].to<JsonObject>();
  r["apOk"] = rec.apOk; r["apChan"] = rec.apChan;
  r["scans"] = rec.scans; r["scanFail"] = rec.scanFail; r["scanMaxN"] = rec.scanMaxN; r["setSeen"] = rec.setSeen;
  r["looks"] = rec.looks; r["lookLast"] = rec.lookLast;
  JsonObject d = o["driver"].to<JsonObject>();
  d["starts"] = rec.starts; d["startFail"] = rec.startFail;
  d["doneOk"] = rec.doneOk; d["doneBad"] = rec.doneBad; d["doneZero"] = rec.doneZero;
  d["durMin"] = rec.durMin; d["durMax"] = rec.durMax;
  d["staConn"] = rec.staConn; d["staDisc"] = rec.staDisc; d["lastReason"] = rec.lastReason;
}

// Bench runs: what the Wi-Fi driver says (diagnosing scans that find nothing, Nov 30).
// Name servers. A router that also gives out IPv6 announces its IPv6 name server a
// moment after DHCP, and lwIP puts it in slot 0 in place of the router's IPv4 one. The stick has no
// IPv6 address to reach it from, so every lookup failed until something put an IPv4 server back
// (seen as the "made-up" 253.59.154.166: the first four bytes of fd3b:9aa6:...). The server DHCP
// gave is kept here and put back first, with a public one behind it.
static ip_addr_t dhcpDns;
static bool haveDhcpDns = false;

static void noteDhcpDns() {
  const ip_addr_t* d = dns_getserver(0);
  if (d && IP_IS_V4(d) && !ip_addr_isany(d)) { dhcpDns = *d; haveDhcpDns = true; }
  else {
    IPAddress gw = WiFi.gatewayIP();
    IP_ADDR4(&dhcpDns, gw[0], gw[1], gw[2], gw[3]);
    haveDhcpDns = gw != IPAddress(0, 0, 0, 0);
  }
}

bool keepIPv4NameServers() {
  if (current != ONLINE || !haveDhcpDns) return false;
  const ip_addr_t* d0 = dns_getserver(0);
  const ip_addr_t* d1 = dns_getserver(1);
  bool good0 = d0 && IP_IS_V4(d0) && !ip_addr_isany(d0);
  bool good1 = d1 && IP_IS_V4(d1) && !ip_addr_isany(d1);
  if (good0 && good1) return false;
  if (!good0) {
    char was[48] = "none";
    if (d0) ipaddr_ntoa_r(d0, was, sizeof(was));
    Serial.printf("net: name server was %s, using %s\n", was, ipaddr_ntoa(&dhcpDns));
    dns_setserver(0, &dhcpDns);
  }
  if (!good1) {
    ip_addr_t pub;
    IP_ADDR4(&pub, 1, 1, 1, 1);
    dns_setserver(1, &pub);
  }
  return true;
}

static std::atomic<uint32_t> associations{0};
uint32_t association() { return associations.load(); }

static void radioEvent(arduino_event_id_t id, arduino_event_info_t info) {
  if (id == ARDUINO_EVENT_WIFI_STA_CONNECTED) ++associations;
  if (id == ARDUINO_EVENT_WIFI_STA_GOT_IP) noteDhcpDns();
  if (id == ARDUINO_EVENT_WIFI_STA_DISCONNECTED && current == ONLINE) dropReason = info.wifi_sta_disconnected.reason;
#ifdef STICK_RADIO_LOG
  if (id == ARDUINO_EVENT_WIFI_SCAN_DONE)
    Serial.printf("[radio %lu] scan done: status %u, %u networks, %ld ms after start\n", millis(), info.wifi_scan_done.status,
                  info.wifi_scan_done.number, scanStartedAt ? (long)(millis() - scanStartedAt) : -1L);
  else
    Serial.printf("[radio %lu] event %d %s\n", millis(), (int)id, WiFi.eventName(id));
#endif
  if (!benching) return;
  if (id == ARDUINO_EVENT_WIFI_SCAN_DONE) {
    if (info.wifi_scan_done.status == 0) rec.doneOk++; else rec.doneBad++;
    if (info.wifi_scan_done.number == 0) rec.doneZero++;
    int32_t d = scanStartedAt ? (int32_t)(millis() - scanStartedAt) : -1;
    if (d >= 0 && (rec.durMin == 0 || d < rec.durMin)) rec.durMin = d ? d : 1;
    if (d > rec.durMax) rec.durMax = d;
  } else if (id == ARDUINO_EVENT_WIFI_STA_CONNECTED) {
    rec.staConn++;
  } else if (id == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    rec.staDisc++;
    rec.lastReason = info.wifi_sta_disconnected.reason;
  }
}

void begin() {
  WiFi.onEvent(radioEvent);
  // "Setup Stick 5"; "Setup new stick 548C" before it has a number (AIL-376): never like the set's network
  if (state::me.slot) snprintf(apName, sizeof(apName), "Setup Stick %u", state::me.slot);
  else {
    snprintf(apName, sizeof(apName), "Setup new stick %s", state::me.id + 8);
    for (char* p = apName + 16; *p; p++) *p = toupper(*p);
  }
  snprintf(ownName, sizeof(ownName), "sticks-%s", state::me.id + 8);
  state::sticks.begin(&state::me, &state::scene, sendToSticks, commandFromSticks, nullptr, millis());
  state::sticks.startCounter(esp_random() >> 4);
  WiFi.persistent(false);
  benchResume();
  hostNow = hostNextFlag == HOST_NEXT && haveSetNet();
  hostNextFlag = 0;
  if (state::savedCount) { startJoin(); startScan(); } else startSetup();
}

void hostNext() { hostNextFlag = HOST_NEXT; }

bool away() {
  if (current == HOSTING) return true;
  if (current != ONLINE) return false;
  state::lock();
  bool set = state::isSetNet(state::wifi.ssid);
  state::unlock();
  return set;
}
String hostIp() { return current == ONLINE && away() ? WiFi.gatewayIP().toString() : String(); }

// "Get this phone ready" (AIL-376): the set's network beside the router, on the router's channel
// (one radio, one channel), on its own addresses so the two networks never mix.
static const uint32_t READY_MS = 120000;
static volatile bool readyAsked = false;
void awayReady() { readyAsked = true; }
uint32_t readyLeft() { return readyUntil ? (readyUntil - millis()) / 1000 + 1 : 0; }
static void readyTick(uint32_t now) {
  if (readyAsked) {
    readyAsked = false;
    char ssid[33] = "", pass[65] = "";
    state::lock();
    const state::Wifi* own = state::setNet();
    if (own) { strlcpy(ssid, own->ssid, sizeof(ssid)); strlcpy(pass, own->pass, sizeof(pass)); }
    state::unlock();
    if (!ssid[0] || current != ONLINE || away()) return;
    if (!readyUntil) {
      WiFi.mode(WIFI_AP_STA);
      WiFi.softAPConfig(IPAddress(10, 77, 0, 1), IPAddress(10, 77, 0, 1), IPAddress(255, 255, 255, 0));
      WiFi.softAP(ssid, pass, WiFi.channel(), 0, 4);
      if (esp_netif_t* ap = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF")) {
        uint8_t router = 0;           // as when hosting: the phone keeps its mobile data
        esp_netif_dhcps_stop(ap);
        esp_netif_dhcps_option(ap, ESP_NETIF_OP_SET, ESP_NETIF_ROUTER_SOLICITATION_ADDRESS, &router, sizeof(router));
        esp_netif_dhcps_start(ap);
      }
      dns.start(53, "*", WiFi.softAPIP());
      Serial.printf("get ready: \"%s\" on for two minutes\n", ssid);
    }
    readyUntil = (now + READY_MS) | 1;
  }
  if (!readyUntil) return;
  if (current == ONLINE) dns.processNextRequest();
  if ((int32_t)(now - readyUntil) >= 0 || current != ONLINE) {
    readyUntil = 0;
    dns.stop();
    WiFi.softAPdisconnect(true);
    if (current == ONLINE) WiFi.mode(WIFI_STA);
    Serial.println("get ready: off");
  }
}

void loop() {
  if (restartAt && (int32_t)(millis() - restartAt) >= 0) { state::saveNow(); fleet::saveNow(); loopwatch::at(loopwatch::RESTART); ESP.restart(); }
  static uint32_t dnsCheckedAt = 0;
  if (millis() - dnsCheckedAt >= 1000) { dnsCheckedAt = millis(); keepIPv4NameServers(); }
  if (benchAsked && !benching) benchBegin();
#ifdef STICK_LINK_TEST
  if (testAsked) {
    testing = testAsked;
    testAsked = 0;
    if (testing != 2) { WiFi.setAutoReconnect(false); WiFi.disconnect(); }
  }
#endif
  benchTick(millis());
  if (benchSilent) {                 // a bench run's host, switched off: lights only
    state::lock();
    state::sticks.tick(millis());
    state::unlock();
    return;
  }

  if (current == SETUP) {
    static uint32_t checked = 0;
    if (millis() - checked > 1000) { checked = millis(); lights::holdStatus(!state::savedCount || WiFi.softAPgetStationNum() > 0); }
    dns.processNextRequest(); lookFromSetup(millis()); return;
  }

  static uint32_t rssiAt = 0;
  if (!rssiAt || millis() - rssiAt >= 1000) {       // asks the radio, which can take a moment: once a second, and without the lock
    rssiAt = millis() | 1;
    const int8_t rssi = WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0;   // not while it scans
    state::lock();
    state::me.rssi = rssi;
    state::unlock();
  }
  state::lock();
  state::me.uptime = millis() / 1000;
  state::unlock();
  if (current == HOSTING) dns.processNextRequest();
  if (online()) listen();
  if (online() && leading && claimAt && (int32_t)(millis() - claimAt) >= 0) {
    announce(true);
    claimAt = (millis() + CLAIM_EVERY_MS) | 1;
  }
  state::lock();
  state::sticks.tick(millis());
  state::unlock();
  if (current == HOSTING) {
    bool homeOk = !benching || !benchAway || (benchHome && millis() - benchStart >= benchHome * 1000);
    if (homeOk) hostTick(millis());
    return;
  }

  readyTick(millis());
  bool up = WiFi.status() == WL_CONNECTED;
  if (up && current == JOINING) {
    current = ONLINE;
    if (downSince) { offMs = millis() - downSince; downSince = 0; }
    linkGuard.joined(millis());
    everOnline = true;
    hostAt = 0;
    if (phase == TRYING && strcmp(candidates[candidateAt].ssid, state::wifi.ssid))
      state::rememberWifi(candidates[candidateAt].ssid, candidates[candidateAt].pass, true);
    phase = IDLE;
    if (!state::isSetNet(WiFi.SSID().c_str())) { awayMode = false; hostGuard.home(); state::rememberHomeChannel(WiFi.channel()); }
    WiFi.setSleep(false);          // answer at once: a sleeping radio would delay the heartbeats
    openPort();
    pair::begin();
    announced = false;
    announce(false);                 // its own name first; a leader takes the shared one a few seconds later
    if (leading) claimAt = (millis() + CLAIM_AFTER_MS) | 1;
    lights::holdStatus(false);
    lights::setStatus(lights::RUNNING);
    lights::joined();              // the "joined" sign: a cyan comet up the stick, the effect behind it
    benchEvent('J');
    Serial.printf("online: %s  http://%s.local\n", WiFi.localIP().toString().c_str(), ownName);
  } else if (!up && current == ONLINE) {
    // the router went away: keep the lights running and keep trying
    current = JOINING;
    lastTry = freshAt = millis();
    downSince = lastTry | 1;
    drops = drops + 1;
    benchEvent('D');
  } else if (!up && everOnline && state::isSetNet(state::wifi.ssid) && millis() - downSince > HOST_LOST_MS) {
    // the stick hosting the set's network went off: look again, and host it if no one else does
    Serial.println("the set's network is gone: looking again");
    benchEvent('R');
    lookEverywhere();
  } else if (!up && everOnline && !state::isSetNet(state::wifi.ssid) && millis() - downSince > AWAY_AFTER_MS && haveSetNet()) {
    // the router went away while running (the sticks were taken out): look for the set's network,
    // and host it when this stick's turn comes. The lights keep running all the while.
    Serial.println("the router is gone: away, looking for the set's network");
    benchEvent('A');
    lookEverywhere();
    awayMode = true;
  } else if (!up && !everOnline) {
    choose(millis());
  } else if (!up && !benchAway && millis() - freshAt > FRESH_EVERY_MS) {
    // no set's network to fall back on, and asking again is not getting through: start the radio again
    freshAt = millis();
    rejoin();
  } else if (!up && !benchAway && millis() - lastTry > 10000) {
    lastTry = millis();
    if (!testing) WiFi.reconnect();
  }
  if (up) linkTick(millis());
}

// Keeps the background search for saved networks out of the way while the app uses the radio.
static void takeRadio() {
  phoneBusy = true;
  for (int i = 0; i < 120 && phase == SCANNING; i++) delay(50);
}
static void giveRadio() { nextLook = millis() + lookEvery; phoneBusy = false; }

int scan(Found* out, int max) {
  takeRadio();
  int n = WiFi.scanNetworks(false, false);
  int kept = 0;
  for (int i = 0; i < n && kept < max; i++) {
    String ssid = WiFi.SSID(i);
    if (!ssid.length()) continue;
    bool seen = false;
    for (int j = 0; j < kept; j++) if (out[j].ssid == ssid) seen = true;   // one entry per name
    if (seen) continue;
    out[kept++] = {ssid, (int)WiFi.RSSI(i), WiFi.encryptionType(i) != WIFI_AUTH_OPEN};
  }
  WiFi.scanDelete();
  giveRadio();
  return kept;
}

const char* tryJoin(const char* ssid, const char* pass) {
  takeRadio();
  struct Done { ~Done() { giveRadio(); } } done;
  WiFi.disconnect();
  WiFi.begin(ssid, pass);
  uint32_t start = millis();
  wl_status_t st = WL_IDLE_STATUS;
  while (millis() - start < 15000) {
    st = WiFi.status();
    if (st == WL_CONNECTED || st == WL_CONNECT_FAILED || st == WL_NO_SSID_AVAIL) break;
    delay(100);
  }
  if (st == WL_CONNECTED) return "";
  WiFi.disconnect();
  if (st == WL_NO_SSID_AVAIL) return "notFound";
  // a wrong password shows up as a failed or an endlessly retried handshake
  return st == WL_CONNECT_FAILED || st == WL_DISCONNECTED ? "wrongPassword" : "noAnswer";
}

}  // namespace net
