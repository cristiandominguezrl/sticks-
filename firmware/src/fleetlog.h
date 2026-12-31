// The stick's logbook and the timing of its check-ins (fleet.h). Plain logic, no Arduino: the same
// code runs in test/fleet on the computer.
//
// The logbook counts what only the stick can know about itself: how long it has been powered, how
// long it has been showing light and what kind of light, and how it started each time. It holds
// nothing about people or places: no names, no networks, no addresses.
#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace fleet {

// What a lit stick is showing.
enum Kind : uint8_t { EFFECT, SONG, GAME, DESK, KINDS };

// Why the stick started this time.
enum Start : uint8_t { POWER_UP, RESTART, CRASH, BROWNOUT, OTHER, STARTS };
inline const char* startName(uint8_t s) {
  static const char* const NAMES[] = {"power", "restart", "crash", "brownout", "other"};
  return s < STARTS ? NAMES[s] : "other";
}

// How hard the LEDs work, for judging their wear. WS2812B LEDs are dimmed by switching them on and
// off quickly, so a second at a quarter of full counts as a quarter of a second at full.
const int ZONES = 8;                // the strip in eight equal parts, the bottom one first
const int LEVELS = 5;               // lit time by how much of the most its supply allows the stick drew
inline int levelOf(float power) { return power < .1f ? 0 : power < .25f ? 1 : power < .5f ? 2 : power < .75f ? 3 : 4; }

// What the strip was sent at one moment. Every value is a share of full, from 0 to 1.
struct Drive {
  float rgb[3] = {};                // each colour, over the whole strip
  float zone[ZONES] = {};           // all three colours together, by part
  float power = 0;                  // of the current the LEDs may draw (`ledMa`)
};

// Reads the strip's own bytes (green, red, blue an LED, in the order they are sent), so it sees the
// light as it goes out, whatever drew it. `ledMa`: what the supply leaves the LEDs.
inline Drive measure(const uint8_t* grb, int count, bool bottomFirst, float ledMa, float maPerChannel) {
  Drive d;
  if (!grb || count <= 0) return d;
  uint32_t all[3] = {};
  for (int z = 0; z < ZONES; z++) {
    const int from = count * z / ZONES, to = count * (z + 1) / ZONES;
    uint32_t sum = 0;
    for (const uint8_t *p = grb + from * 3, *end = grb + to * 3; p < end; p += 3) {
      all[0] += p[1]; all[1] += p[0]; all[2] += p[2];
      sum += p[0] + p[1] + p[2];
    }
    if (to > from) d.zone[bottomFirst ? z : ZONES - 1 - z] = sum / (765.0f * (to - from));
  }
  for (int c = 0; c < 3; c++) d.rgb[c] = all[c] / (255.0f * count);
  const float ma = (all[0] + all[1] + all[2]) / 255.0f * maPerChannel;
  d.power = ledMa <= 0 ? 0 : ma >= ledMa ? 1 : ma / ledMa;
  return d;
}

// Kept in flash exactly as it stands. Only ever add fields at the end: a stick that had a shorter
// logbook keeps its counts, and the new fields start at zero (load()).
struct Log {
  uint32_t onS = 0;                 // seconds powered, over the stick's whole life
  uint32_t litS = 0;                // seconds showing light
  uint32_t kindS[KINDS] = {};       // seconds lit, by what was showing
  uint32_t starts[STARTS] = {};     // how many times it started, by cause
  uint32_t seq = 0;                 // check-ins made (each one carries the next number)
  uint8_t lastStart = POWER_UP;
  uint8_t pad[3] = {0, 0, 0};
  // From 0.9.52. A stick that ran before has lit time these do not know: litS less the sum of levelS.
  uint32_t fullS[3] = {};           // what red, green and blue have done, in seconds at full brightness
  uint32_t zoneS[ZONES] = {};       // the same by part of the strip, all three colours together
  uint32_t levelS[LEVELS] = {};     // seconds lit, by how hard (levelOf)

  uint32_t startsTotal() const {
    uint32_t n = 0;
    for (int i = 0; i < STARTS; i++) n += starts[i];
    return n;
  }
  // Starts nobody asked for: what the app's "restarts" figure shows.
  uint32_t unplanned() const { return starts[CRASH] + starts[BROWNOUT] + starts[OTHER]; }
};

// Reads a stored logbook of any earlier length.
inline Log load(const void* bytes, size_t n) {
  Log l;
  if (bytes && n) memcpy(&l, bytes, n < sizeof(l) ? n : sizeof(l));
  if (l.lastStart >= STARTS) l.lastStart = OTHER;
  return l;
}

// Turns the main loop's ticks into whole seconds in the logbook.
class Counter {
 public:
  // Call often. Returns true when a second was added somewhere.
  bool tick(uint32_t nowMs, bool lit, Kind kind, Log& log, const Drive& drive = Drive()) {
    if (!started_) { started_ = true; last_ = nowMs; return false; }
    uint32_t dt = nowMs - last_;      // right across the 49-day turn of the clock too
    last_ = nowMs;
    bool added = add(dt, onMs_, log.onS);
    if (lit) {
      add(dt, litMs_, log.litS);
      if (kind < KINDS) add(dt, kindMs_[kind], log.kindS[kind]);
      const int level = levelOf(drive.power);
      add(dt, levelMs_[level], log.levelS[level]);
    }
    for (int c = 0; c < 3; c++) addPart(dt, drive.rgb[c], fullMs_[c], log.fullS[c]);
    for (int z = 0; z < ZONES; z++) addPart(dt, drive.zone[z], zoneMs_[z], log.zoneS[z]);
    return added;
  }

 private:
  static void addPart(uint32_t dt, float share, float& carry, uint32_t& seconds) {
    if (!(share > 0)) return;
    carry += dt * (share < 1 ? share : 1);
    if (carry < 1000) return;
    const uint32_t s = (uint32_t)(carry / 1000);
    seconds += s;
    carry -= s * 1000.0f;
  }
  static bool add(uint32_t dt, uint32_t& carry, uint32_t& seconds) {
    carry += dt;
    if (carry < 1000) return false;
    seconds += carry / 1000;
    carry %= 1000;
    return true;
  }
  bool started_ = false;
  uint32_t last_ = 0, onMs_ = 0, litMs_ = 0, kindMs_[KINDS] = {}, levelMs_[LEVELS] = {};
  float fullMs_[3] = {}, zoneMs_[ZONES] = {};
};

// When the logbook goes to flash: soon after a start (the start itself is news), then every few
// minutes while it changes. A power cut loses at most that much counting. While a song or a game
// runs it waits longer: a flash write holds the strip back for a few milliseconds, and a show is
// the wrong moment for that.
class SaveTimer {
 public:
  static const uint32_t EVERY_MS = 5UL * 60 * 1000;
  static const uint32_t SHOW_MS = 30UL * 60 * 1000;
  void changed() { dirty_ = true; }
  bool due(uint32_t nowMs, bool show = false) const { return dirty_ && (!saved_ || nowMs - at_ >= (show ? SHOW_MS : EVERY_MS)); }
  void saved(uint32_t nowMs) { dirty_ = false; saved_ = true; at_ = nowMs; }

 private:
  bool dirty_ = false, saved_ = false;
  uint32_t at_ = 0;
};

// When the stick checks in with sticks.party. Only on a router, only when the owner has said yes,
// and never in the way of a song, a game or an update (those ask it to wait).
class CheckIn {
 public:
  static const uint32_t FIRST_MS = 30000;                   // after joining: let the update check go first
  static const uint32_t EVERY_S = 3600, MIN_S = 600, MAX_S = 86400;
  static const uint32_t WAIT_MS = 120000;                   // busy with a show: look again in two minutes

  void observe(uint32_t now, bool router, uint32_t association, bool share) {
    if (!router || !share) { online_ = false; return; }
    if (online_ && association_ == association) return;
    online_ = true;
    association_ = association;
    ++session_;
    failures_ = 0;
    since_ = now;
    delay_ = FIRST_MS;
  }

  bool due(uint32_t now) const { return online_ && !running_ && now - since_ >= delay_; }
  uint32_t session() const { return session_; }
  bool running() const { return running_; }
  void started() { running_ = true; }
  void now(uint32_t at) { if (online_) { since_ = at; delay_ = 0; } }        // asked for by hand
  void wait(uint32_t at) { since_ = at; delay_ = WAIT_MS; }

  void in(uint32_t at, uint32_t ms) { if (online_) { since_ = at; delay_ = ms; } }

  // `nextS`: when the server would like the next one, 0 when it did not say.
  void finish(uint32_t at, uint32_t session, bool ok, uint32_t nextS) {
    running_ = false;
    if (!online_ || session != session_) return;
    since_ = at;
    if (ok) {
      failures_ = 0;
      uint32_t s = nextS ? nextS : EVERY_S;
      delay_ = (s < MIN_S ? MIN_S : s > MAX_S ? MAX_S : s) * 1000UL;
    } else {
      static const uint32_t retryMs[] = {60000, 300000, 1800000, 3600000};
      delay_ = retryMs[failures_];
      if (failures_ < 3) ++failures_;
    }
  }

 private:
  bool online_ = false, running_ = false;
  uint8_t failures_ = 0;
  uint32_t association_ = 0, session_ = 0, since_ = 0, delay_ = 0;
};

// Whether an answer settles the ticket given out last. `used`: the ticket the server says linked the
// stick, 0 from a server that does not say: then a link that is new, or that may report, has to do.
inline bool ticketSettled(uint32_t given, uint32_t used, bool linked, bool share, bool before) {
  if (!linked) return false;
  return used ? used == given : share || !before;
}

// Whether the stick may report after an answer to its question. `may`: before it. `before`: linked before
// it. A stick switched on by hand and linked to nobody (POST /api/fleet) hears "not linked" when a ticket
// was given out and not used yet: that is no news, and does not switch it off.
inline bool shareAfter(bool may, bool before, bool linked, bool share) {
  return linked || before ? share : may;
}

// A stick that has handed out a ticket asks the server whether it is linked now: often at first,
// while its owner is signing in, then less and less, and after some two hours no more.
class Asks {
 public:
  static const uint32_t FIRST_MS = 10000;
  void begin() { left_ = N; }
  void done() { left_ = 0; }
  bool wanted() const { return left_ > 0; }
  // Not linked yet: how long until the next ask, 0 when it was the last.
  uint32_t notYet() {
    static const uint16_t S[N] = {0, 3600, 1800, 900, 300, 120, 60, 30, 20, 15};
    if (left_) --left_;
    return left_ ? S[left_] * 1000UL : 0;
  }

 private:
  static const uint8_t N = 10;
  uint8_t left_ = 0;
};

// ---------- what goes on the wire ----------

// Base64 (standard alphabet, padded). `out` needs 4 * ((n + 2) / 3) + 1 bytes.
inline size_t base64Encode(const uint8_t* in, size_t n, char* out) {
  static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  size_t o = 0;
  for (size_t i = 0; i < n; i += 3) {
    uint32_t v = (uint32_t)in[i] << 16;
    if (i + 1 < n) v |= (uint32_t)in[i + 1] << 8;
    if (i + 2 < n) v |= in[i + 2];
    out[o++] = A[(v >> 18) & 63];
    out[o++] = A[(v >> 12) & 63];
    out[o++] = i + 1 < n ? A[(v >> 6) & 63] : '=';
    out[o++] = i + 2 < n ? A[v & 63] : '=';
  }
  out[o] = 0;
  return o;
}

// The same without padding and with - and _ in place of + and /, to travel in a web address.
inline size_t base64Url(const uint8_t* in, size_t n, char* out) {
  size_t o = base64Encode(in, n, out);
  while (o && out[o - 1] == '=') out[--o] = 0;
  for (size_t i = 0; i < o; i++) out[i] = out[i] == '+' ? '-' : out[i] == '/' ? '_' : out[i];
  return o;
}

// A ticket up to its signature (fleet/links.js reads it): what the signature covers. Returns its
// length, or 0 when it does not fit. ticketEnd() adds the signature: a dot and 86 characters.
inline size_t ticketText(char* out, size_t cap, const char* id, uint32_t n, unsigned slot, uint32_t unixTime, const uint8_t pub[64]) {
  int o = snprintf(out, cap, "L1.%s.%lu.%u.%lu.", id, (unsigned long)n, slot, (unsigned long)unixTime);
  if (o < 0 || (size_t)o + 89 > cap) return 0;      // base64Encode writes 88 and a 0 before the padding goes
  return o + base64Url(pub, 64, out + o);
}
inline bool ticketEnd(char* out, size_t cap, size_t len, const uint8_t sig[64]) {
  if (len + 1 + 89 > cap) return false;
  out[len] = '.';
  base64Url(sig, 64, out + len + 1);
  return true;
}

// The server's answer as it comes off the socket: the status from the first line, past the headers
// whatever their length (the web's front door adds several hundred bytes of its own, and how many
// is its business), then the start of the body, kept as text.
class Reply {
 public:
  Reply(char* body, size_t cap) : body_(body), cap_(cap) {
    if (cap_) body_[0] = 0;
  }
  void feed(const uint8_t* in, size_t n) {
    for (size_t i = 0; i < n; i++) {
      char c = (char)in[i];
      if (ends_ == 4) {                                   // in the body
        if (got_ + 1 < cap_) { body_[got_++] = c; body_[got_] = 0; }
        else full_ = true;
        continue;
      }
      if (first_ < sizeof(line_)) line_[first_++] = c;
      // how much of the blank line that ends the headers has just gone by
      if (c == '\r') ends_ = ends_ == 2 ? 3 : 1;
      else if (c == '\n') ends_ = ends_ == 1 ? 2 : ends_ == 3 ? 4 : 0;
      else ends_ = 0;
    }
  }
  bool full() const { return full_; }                    // no more of the body fits: stop reading
  // "HTTP/1.1 200 OK": 200. 0 when this is not an answer from a web server.
  int status() const {
    if (first_ < 12 || memcmp(line_, "HTTP/1.", 7) || line_[8] != ' ') return 0;
    int n = 0;
    for (int i = 9; i < 12; i++) {
      if (line_[i] < '0' || line_[i] > '9') return 0;
      n = n * 10 + (line_[i] - '0');
    }
    return n;
  }

 private:
  char* body_;
  size_t cap_, got_ = 0, first_ = 0;
  char line_[12] = {};
  uint8_t ends_ = 0;
  bool full_ = false;
};

// The answer's body, as far as the stick reads it: {"ok":true,"next":3600}. No JSON library: the
// answer is short and the stick only wants one number from it.
inline bool answerOk(const char* body) { return body && strstr(body, "\"ok\":true") != nullptr; }
// "linked":true: the stick is linked to an account. "share":true or false: whether it may report.
inline bool answerHas(const char* body, const char* what) { return body && strstr(body, what) != nullptr; }
// "owner":"<16 hex digits>": a name for whoever the stick is linked to, that says nothing about them and is
// another one on every stick. False when the answer has none.
inline bool answerOwner(const char* body, char out[17]) {
  static const char KEY[] = "\"owner\":\"";
  out[0] = 0;
  const char* p = body ? strstr(body, KEY) : nullptr;
  if (!p) return false;
  p += sizeof(KEY) - 1;
  for (int i = 0; i < 16; i++) if (!((p[i] >= '0' && p[i] <= '9') || (p[i] >= 'a' && p[i] <= 'f'))) return false;
  if (p[16] != '"') return false;
  memcpy(out, p, 16);
  out[16] = 0;
  return true;
}
// Which phones may still control the stick from afar (far.h) after the server has said how it is linked.
// Unlinked: none, once nobody is in the middle of linking it again. Somebody else's: only those let
// in with the latest ticket.
class Owner {
 public:
  char name[17] = "";              // whose it is, as last heard; kept across restarts, like the two below
  uint32_t ticket = 0;             // the latest one given out
  bool leaving = false;            // it was unlinked, and its phones are still to be forgotten
  // `was`, `is`: linked before this answer and by it. True when something is to be written down.
  // `before`: phones let in with a ticket below this are to be forgotten (0: none).
  bool heard(bool was, bool is, const char* now, uint32_t& before) {
    before = 0;
    if (!is) {
      if (!was || leaving) return false;
      return leaving = true;
    }
    bool news = leaving;
    leaving = false;
    if (now[0] && strcmp(now, name)) {
      if (name[0]) before = ticket;
      memcpy(name, now, sizeof(name));
      news = true;
    }
    return news;
  }
};
inline uint32_t answerNumber(const char* body, const char* key) {
  const char* p = body ? strstr(body, key) : nullptr;
  if (!p) return 0;
  p += strlen(key);
  uint32_t n = 0;
  int digits = 0;
  while (*p >= '0' && *p <= '9' && digits < 9) { n = n * 10 + (uint32_t)(*p - '0'); p++; digits++; }
  return n;
}
inline uint32_t answerNext(const char* body) { return answerNumber(body, "\"next\":"); }   // seconds
// The number of the last ticket that linked the stick, 0 when the server did not say.
inline uint32_t answerTicket(const char* body) { return answerNumber(body, "\"ticket\":"); }
// With a 409: the highest check-in number the server has from this stick.
inline uint32_t answerSeq(const char* body) { return answerNumber(body, "\"seq\":"); }

}  // namespace fleet
