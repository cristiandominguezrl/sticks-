// Checks src/fleetlog.h, the stick's logbook and the timing of its check-ins, on the computer
// (test/fleet/run.sh). With --sign it prints one check-in signed the way the stick signs it
// (micro-ecc, P-256 over the body's SHA-256), for fleet/test to check with the server's own code.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>

#include "../../src/colorcheck.h"
#include "../../src/fleetlog.h"
#include "uECC.h"

using namespace fleet;

static int fails = 0;
static bool near(float a, float b) { return a > b - .001f && a < b + .001f; }
static void expect(bool ok, const char* what) {
  printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) fails++;
}

// A small SHA-256, for the --sign sample only (the stick uses the chip's own).
static void sha256(const uint8_t* data, size_t n, uint8_t out[32]) {
  static const uint32_t K[64] = {
      0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
      0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
      0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
      0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
      0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
      0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
  uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  size_t total = ((n + 9 + 63) / 64) * 64;
  uint8_t* m = (uint8_t*)calloc(total, 1);
  memcpy(m, data, n);
  m[n] = 0x80;
  uint64_t bits = (uint64_t)n * 8;
  for (int i = 0; i < 8; i++) m[total - 1 - i] = (uint8_t)(bits >> (8 * i));
  auto rotr = [](uint32_t x, int r) { return (x >> r) | (x << (32 - r)); };
  for (size_t off = 0; off < total; off += 64) {
    uint32_t w[64];
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)m[off + 4 * i] << 24 | (uint32_t)m[off + 4 * i + 1] << 16 | (uint32_t)m[off + 4 * i + 2] << 8 | m[off + 4 * i + 3];
    for (int i = 16; i < 64; i++) {
      uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3), s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; i++) {
      uint32_t t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
      uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
      hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
  }
  free(m);
  for (int i = 0; i < 8; i++) for (int j = 0; j < 4; j++) out[4 * i + j] = (uint8_t)(h[i] >> (24 - 8 * j));
}

static int rng(uint8_t* dest, unsigned size) {
  FILE* f = fopen("/dev/urandom", "rb");
  if (!f) return 0;
  size_t got = fread(dest, 1, size, f);
  fclose(f);
  return got == size;
}

// One check-in as the stick sends it: the body on the first line, then its two headers.
static int sample() {
  uECC_set_rng(rng);
  uint8_t pub[64], priv[32], hash[32], sig[64];
  if (!uECC_make_key(pub, priv, uECC_secp256r1())) return 1;
  const char* body =
      "{\"v\":1,\"id\":\"f1ee70000003\",\"seq\":7,\"fw\":\"0.9.42\",\"slot\":3,\"group\":\"main\",\"leds\":597,\"channel\":\"stable\","
      "\"release\":false,\"up\":3605,\"rssi\":-58,\"heap\":81064,\"heapMin\":45428,\"log\":{\"on\":90000,\"lit\":40000,\"fx\":30000,"
      "\"song\":8000,\"game\":1500,\"desk\":500,\"starts\":{\"power\":12,\"restart\":4,\"crash\":1,\"brownout\":0,\"other\":0},\"last\":\"power\","
      "\"full\":[900,400,1300],\"zones\":[700,800,900,900,900,900,800,700],\"levels\":[20000,5000,2000,500,100]}}";
  sha256((const uint8_t*)body, strlen(body), hash);
  if (!uECC_sign(priv, hash, sizeof(hash), sig, uECC_secp256r1())) return 1;
  char key64[92], sig64[92];
  base64Encode(pub, sizeof(pub), key64);
  base64Encode(sig, sizeof(sig), sig64);
  printf("%s\n%s\n%s\n", body, key64, sig64);
  // and a ticket for linking to an account, by the same stick
  char ticket[224];
  size_t n = ticketText(ticket, sizeof(ticket), "f1ee70000003", 8, 3, 0, pub);
  sha256((const uint8_t*)ticket, n, hash);
  if (!n || !uECC_sign(priv, hash, sizeof(hash), sig, uECC_secp256r1()) || !ticketEnd(ticket, sizeof(ticket), n, sig)) return 1;
  printf("%s\n", ticket);
  return 0;
}

int main(int argc, char** argv) {
  if (argc > 1 && !strcmp(argv[1], "--sign")) return sample();

  // ---- the logbook ----
  {
    Log log;
    Counter c;
    uint32_t t = 5000;
    c.tick(t, true, EFFECT, log);                                  // the first look only sets the clock
    for (int i = 0; i < 40; i++) c.tick(t += 250, true, EFFECT, log);   // 10 s of an effect
    for (int i = 0; i < 20; i++) c.tick(t += 250, true, SONG, log);     // 5 s of a song
    for (int i = 0; i < 12; i++) c.tick(t += 250, false, EFFECT, log);  // 3 s dark
    for (int i = 0; i < 8; i++) c.tick(t += 250, true, GAME, log);      // 2 s of a game
    for (int i = 0; i < 4; i++) c.tick(t += 250, true, DESK, log);      // 1 s of a lighting desk
    expect(log.onS == 21, "21 s powered");
    expect(log.litS == 18, "18 s lit");
    expect(log.kindS[EFFECT] == 10 && log.kindS[SONG] == 5 && log.kindS[GAME] == 2 && log.kindS[DESK] == 1, "lit time split by what was showing");
  }
  {
    Log log;
    Counter c;
    c.tick(0xFFFFFF00u, true, EFFECT, log);
    bool added = c.tick(0x00000300u, true, EFFECT, log);           // the millisecond clock wraps after 49 days
    expect(added && log.onS == 1 && log.litS == 1, "counting carries on when the clock wraps");
    expect(!c.tick(0x00000400u, true, EFFECT, log), "no change inside a second");
  }
  {
    // a logbook from an older, shorter build keeps its counts; new fields start at zero
    Log old;
    old.onS = 1234;
    old.litS = 99;
    old.starts[CRASH] = 3;
    Log got = load(&old, 8);                                        // only the first two fields were stored
    expect(got.onS == 1234 && got.litS == 99 && got.starts[CRASH] == 0 && got.seq == 0, "a shorter stored logbook loads");
    uint8_t longer[128];
    memset(longer, 0xEE, sizeof(longer));
    memcpy(longer, &old, sizeof(old));
    got = load(longer, sizeof(longer));                             // a later build stored more
    expect(got.onS == 1234 && got.starts[CRASH] == 3, "a longer stored logbook loads");
    got = load(nullptr, 0);
    expect(got.onS == 0 && got.startsTotal() == 0 && got.lastStart == POWER_UP, "no stored logbook: all zero");
    old.lastStart = 200;
    expect(load(&old, sizeof(old)).lastStart == OTHER, "an unknown start cause reads as other");
    old.starts[BROWNOUT] = 2;
    old.starts[OTHER] = 1;
    old.starts[POWER_UP] = 40;
    old.starts[RESTART] = 9;
    expect(old.unplanned() == 6 && old.startsTotal() == 55, "starts nobody asked for are counted apart");
    expect(sizeof(Log) == 116, "the stored logbook is 116 bytes");
    got = load(&old, 52);                                           // as stored by 0.9.45 to 0.9.51
    expect(got.starts[RESTART] == 9 && got.fullS[0] == 0 && got.zoneS[7] == 0 && got.levelS[0] == 0, "a logbook from before the wear counts keeps its hours and starts them at zero");
  }

  // ---- how hard the LEDs work ----
  {
    uint8_t px[80 * 3] = {};                                        // green, red, blue an LED
    for (int i = 0; i < 10; i++) px[i * 3 + 1] = 255;               // the first eighth of the strip: red at full
    Drive d = measure(px, 80, true, 1000, 20);
    expect(near(d.rgb[0], .125f) && d.rgb[1] == 0 && d.rgb[2] == 0, "red on an eighth of the strip is an eighth of full, and red only");
    expect(near(d.zone[0], 1 / 3.0f) && d.zone[1] == 0 && d.zone[7] == 0, "and falls to the bottom part");
    expect(near(d.power, .2f), "10 LEDs at 20 mA are a fifth of 1000 mA");
    d = measure(px, 80, false, 1000, 20);
    expect(near(d.zone[7], 1 / 3.0f) && d.zone[0] == 0, "to the top part on a stick whose strip starts there");
    expect(measure(px, 80, true, 0, 20).power == 0 && measure(nullptr, 80, true, 1000, 20).power == 0 && measure(px, 0, true, 1000, 20).zone[0] == 0, "no supply, no strip or no LEDs: nothing");
    uint8_t one[3] = {255, 255, 255};
    expect(near(measure(one, 1, true, 1000, 20).zone[7], 1), "a strip shorter than its parts does not break it");
    memset(px, 255, sizeof(px));
    d = measure(px, 80, true, 1000, 20);
    expect(near(d.rgb[2], 1) && near(d.zone[3], 1) && d.power == 1, "all white is full everywhere, and never above it");

    Log log;
    Counter c;
    uint32_t t = 0;
    Drive half;
    half.rgb[0] = .5f; half.zone[2] = .004f; half.power = .3f;
    c.tick(t, true, EFFECT, log, half);
    for (int i = 0; i < 4 * 1000; i++) c.tick(t += 250, true, EFFECT, log, half);     // 1000 s
    expect(log.fullS[0] >= 499 && log.fullS[0] <= 500 && log.fullS[1] == 0, "1000 s at half are 500 s at full");
    expect(log.zoneS[2] >= 3 && log.zoneS[2] <= 4, "a faint glow adds up too");
    expect(log.levelS[2] == 1000 && log.levelS[0] == 0, "lit time goes to its level");
    for (int i = 0; i < 400; i++) c.tick(t += 250, false, EFFECT, log);
    expect(log.levelS[0] == 0 && log.fullS[0] <= 500 && log.onS == 1100, "a dark stick adds powered time only");
  }

  // ---- how often it is written to flash ----
  {
    SaveTimer s;
    expect(!s.due(1000), "nothing to save yet");
    s.changed();
    expect(s.due(1000), "the first change is saved at once");
    s.saved(1000);
    s.changed();
    expect(!s.due(1000 + 4 * 60 * 1000), "then not again for five minutes");
    expect(s.due(1000 + 5 * 60 * 1000), "saved after five minutes");
    s.saved(1000 + 5 * 60 * 1000);
    expect(!s.due(1000 + 60 * 60 * 1000), "nothing changed: nothing written");
    s.changed();
    expect(!s.due(1000 + 34 * 60 * 1000, true) && s.due(1000 + 35 * 60 * 1000, true), "during a song or a game it waits half an hour");
    // a stick on all day and night writes at most 288 times
    SaveTimer day;
    int writes = 0;
    for (uint32_t t = 0; t < 24UL * 3600 * 1000; t += 250) {
      day.changed();
      if (day.due(t)) { day.saved(t); writes++; }
    }
    expect(writes == 288, "288 writes in a day at most");
  }

  // ---- when it checks in ----
  {
    CheckIn c;
    c.observe(0, true, 1, false);
    expect(!c.due(10UL * 3600 * 1000), "sharing off: never");
    c.observe(1000, false, 1, true);
    expect(!c.due(10UL * 3600 * 1000), "no router: never");
    c.observe(2000, true, 1, true);
    expect(!c.due(2000 + 29000) && c.due(2000 + 30000), "first check-in 30 s after reaching a router");
    uint32_t session = c.session();
    c.started();
    expect(!c.due(2000 + 40000) && c.running(), "one at a time");
    c.finish(40000, session, true, 0);
    expect(!c.due(40000 + 3599000) && c.due(40000 + 3600000), "then every hour");
    c.started();
    c.finish(50000, session, true, 900);
    expect(!c.due(50000 + 899000) && c.due(50000 + 900000), "or when the server asks: 15 minutes");
    c.started();
    c.finish(60000, session, true, 5);
    expect(!c.due(60000 + 599000) && c.due(60000 + 600000), "never more often than every 10 minutes");
    c.started();
    c.finish(70000, session, true, 9999999);
    expect(!c.due(70000 + 86399000) && c.due(70000 + 86400000), "never less often than daily");
  }
  {
    CheckIn c;
    c.observe(0, true, 1, true);
    uint32_t s = c.session(), t = 30000;
    const uint32_t waits[] = {60000, 300000, 1800000, 3600000, 3600000};
    bool ok = true;
    for (uint32_t w : waits) {
      c.started();
      c.finish(t, s, false, 0);
      ok = ok && !c.due(t + w - 1000) && c.due(t + w);
      t += w;
    }
    expect(ok, "misses are tried again after 1, 5, 30, then every 60 minutes");
    c.started();
    c.finish(t, s, true, 0);
    c.started();
    c.finish(t += 3600000, s, false, 0);
    expect(c.due(t + 60000), "a success starts the retries over");
  }
  {
    CheckIn c;
    c.observe(0, true, 1, true);
    uint32_t first = c.session();
    c.started();
    c.observe(5000, true, 2, true);                                 // dropped and rejoined while one was out
    c.finish(9000, first, true, 0);
    expect(!c.running() && c.due(5000 + 30000), "an answer from before a reconnect does not set the next one");
    c.wait(40000);
    expect(!c.due(40000 + 119000) && c.due(40000 + 120000), "busy with a show: looks again in two minutes");
    c.now(50000);
    expect(c.due(50000), "asked for from the app: goes at once");
    c.observe(60000, true, 2, false);
    expect(!c.due(60000 + 7200000), "sharing switched off: stops");
    CheckIn off;
    off.now(1000);
    expect(!off.due(1000), "asked for while offline: nothing");
  }

  // ---- what goes on the wire ----
  {
    char out[16];
    base64Encode((const uint8_t*)"", 0, out);
    bool ok = !strcmp(out, "");
    base64Encode((const uint8_t*)"f", 1, out);
    ok = ok && !strcmp(out, "Zg==");
    base64Encode((const uint8_t*)"fo", 2, out);
    ok = ok && !strcmp(out, "Zm8=");
    base64Encode((const uint8_t*)"foobar", 6, out);
    ok = ok && !strcmp(out, "Zm9vYmFy");
    const uint8_t hi[] = {0xfb, 0xff, 0xfe};
    base64Encode(hi, 3, out);
    ok = ok && !strcmp(out, "+//+");
    expect(ok, "base64 matches the standard's examples");
    uint8_t key[64];
    char long64[92];
    memset(key, 0xA5, sizeof(key));
    expect(base64Encode(key, sizeof(key), long64) == 88 && strlen(long64) == 88, "a key or signature is 88 characters");
  }
  {
    expect(answerOk("{\"ok\":true,\"next\":3600}") && answerNext("{\"ok\":true,\"next\":3600}") == 3600, "reads the server's yes and its next time");
    expect(!answerOk("{\"ok\":false,\"error\":\"seq\",\"seq\":41}") && answerSeq("{\"ok\":false,\"error\":\"seq\",\"seq\":41}") == 41,
           "reads the server's number when the stick's is behind");
    expect(!answerOk("") && !answerOk(nullptr) && answerNext("") == 0 && answerNext(nullptr) == 0, "an empty answer is a no");
    expect(answerNext("{\"ok\":true}") == 0, "no next time given: the stick keeps its own");
    expect(answerSeq("{\"seq\":99999999999999999999}") == 999999999, "an absurd number cannot wrap the counter");
    expect(!answerOk("<html>502 Bad Gateway</html>"), "an error page is a no");
  }
  {
    // the answer as the web's front door sends it, with far more headers than it sends today
    std::string wire = "HTTP/1.1 200 OK\r\nDate: Wed, 23 Dec 2026 08:24:12 GMT\r\nContent-Type: application/json\r\n";
    for (int i = 0; i < 40; i++) wire += "X-Padding-" + std::to_string(i) + ": " + std::string(60, 'x') + "\r\n";
    wire += "Connection: close\r\n\r\n{\"ok\":true,\"next\":1800}";
    bool same = true;
    for (size_t step : {1u, 2u, 3u, 7u, 128u, 4096u}) {       // however the bytes happen to arrive
      char body[160];
      Reply r(body, sizeof(body));
      for (size_t at = 0; at < wire.size(); at += step) r.feed((const uint8_t*)wire.data() + at, wire.size() - at < step ? wire.size() - at : step);
      same = same && r.status() == 200 && !strcmp(body, "{\"ok\":true,\"next\":1800}") && !r.full();
    }
    expect(wire.size() > 3000 && same, "reads the answer past any length of headers, in pieces of any size");

    char body[160];
    Reply taken(body, sizeof(body));
    const char* behind = "HTTP/1.1 409 Conflict\r\nContent-Length: 38\r\n\r\n{\"ok\":false,\"error\":\"seq\",\"seq\":41}";
    taken.feed((const uint8_t*)behind, strlen(behind));
    expect(taken.status() == 409 && answerSeq(body) == 41, "reads a refusal and its number");

    char small[8];
    Reply cut(small, sizeof(small));
    const char* big = "HTTP/1.0 200 OK\r\n\r\n0123456789abcdef";
    cut.feed((const uint8_t*)big, strlen(big));
    expect(cut.status() == 200 && !strcmp(small, "0123456") && cut.full(), "a body longer than its room is cut, never overrun");

    char none[16];
    Reply nothing(none, sizeof(none));
    expect(nothing.status() == 0 && none[0] == 0, "no answer at all: no status, no body");
    Reply junk(none, sizeof(none));
    const char* page = "<html>hello there, this is not a web server's answer</html>\r\n\r\nmore";
    junk.feed((const uint8_t*)page, strlen(page));
    Reply half(none, sizeof(none));
    half.feed((const uint8_t*)"HTTP/1.1 20", 11);
    Reply odd(none, sizeof(none));
    odd.feed((const uint8_t*)"HTTP/1.1 2x0 OK\r\n\r\n", 19);
    expect(junk.status() == 0 && half.status() == 0 && odd.status() == 0, "something that is not a web answer has no status");

    char line[32];
    Reply lines(line, sizeof(line));
    const char* tricky = "HTTP/1.1 200 OK\r\nA: b\r\r\nC: d\n\nE: f\r\n\r\nbody\r\n\r\nmore";
    lines.feed((const uint8_t*)tricky, strlen(tricky));
    expect(!strcmp(line, "body\r\n\r\nmore"), "only a proper blank line ends the headers, and the body keeps its own");
  }

  {
    // linking to an account: the three colors
    using namespace colorcheck;
    Check c;
    uint8_t random[CODE_LEN] = {6, 11, 255};
    expect(c.begin(random, 1000) && c.code[0] == 0 && c.code[1] == 2 && c.code[2] == 3 && c.showing(1000) && c.showLeftS(1000) == 60, "three colors of six, for a minute");
    expect(c.answer("023", 30000) == 1 && !c.showing(30000), "the right ones are right, and the colors go out");
    expect(c.answer("023", 30001) == -1, "they count once");
    c.begin(random, 40000);
    expect(!c.showing(100000) && c.answer("023", 100000) == -1 && !c.misses, "after a minute it is too late, and that is no miss");
    c.begin(random, 200000);
    expect(c.answer("320", 200500) == 0 && !c.locked(200500) && c.lockLeftS(200500) == 0, "wrong once: new colors at once");
    expect(c.begin(random, 200501) && c.answer("02", 200600) == 0 && !c.locked(200600), "too few is wrong; a second slip costs nothing either");
    expect(c.begin(random, 200601) && c.answer("0233", 200700) == 0 && c.lockLeftS(200700) == 30 && !c.begin(random, 201000), "so is too many; after the third no colors for half a minute");
    expect(c.begin(random, 230701) && c.answer("022", 230800) == 0 && c.lockLeftS(230800) == 60, "and the wait doubles");
    expect(c.begin(random, 290801) && c.answer("023", 290900) == 1 && !c.misses && !c.locked(290900), "a right answer clears the count");
    expect(lockS(14) == 61440 && lockS(15) == 86400 && lockS(40) == 86400, "never longer than a day");
    c.begin(random, 500000);
    c.stop();
    expect(!c.showing(500001) && c.answer("023", 500001) == -1 && c.answer("000", 500001) == -1, "called off: nothing is right");
    bool seen[216] = {false};
    int codes = 0;
    bool apart = true;
    for (int a = 0; a < 30; a++) for (int b = 0; b < 30; b++) for (int d = 0; d < 30; d++) {
      uint8_t r[CODE_LEN] = {(uint8_t)a, (uint8_t)b, (uint8_t)d};
      Check k;
      k.begin(r, 1);
      apart = apart && k.code[0] < 6 && k.code[1] < 6 && k.code[2] < 6 && k.code[0] != k.code[1] && k.code[1] != k.code[2];
      bool& s = seen[k.code[0] * 36 + k.code[1] * 6 + k.code[2]];
      codes += !s;
      s = true;
    }
    expect(apart && codes == 150, "neighbors always differ, and all 150 codes come up");
  }
  {
    // ... and the asking afterwards
    Asks a;
    expect(!a.wanted() && a.notYet() == 0, "a stick that gave out no ticket asks nothing");
    a.begin();
    uint32_t total = Asks::FIRST_MS / 1000, n = 1, ms, before = 0;
    bool grows = true;
    while ((ms = a.notYet())) { grows = grows && ms / 1000 >= before; before = ms / 1000; total += ms / 1000; n++; }
    expect(n == 10 && grows && total > 6000 && total < 9000 && !a.wanted(), "after one it asks ten times over two hours, less and less often");
    a.begin(); a.done();
    expect(!a.wanted(), "and no more once it is linked");
    // which ticket linked it: a phone afar is let in with its own ticket and no other (far.h)
    expect(answerTicket("{\"ok\":true,\"linked\":true,\"owner\":\"0123456789abcdef\",\"ticket\":12}") == 12 && !answerTicket("{\"ok\":true,\"linked\":true}"), "the ticket that linked it is read");
    expect(ticketSettled(12, 12, true, true, true) && ticketSettled(12, 12, true, false, false), "the ticket given out was used");
    expect(!ticketSettled(12, 11, true, true, true) && !ticketSettled(12, 13, true, true, false), "linked with another ticket: this one was not used");
    expect(!ticketSettled(12, 12, false, true, true) && !ticketSettled(12, 0, false, false, false), "not linked: nothing was used");
    expect(ticketSettled(12, 0, true, true, true) && ticketSettled(12, 0, true, false, false) && !ticketSettled(12, 0, true, false, true), "a server that names no ticket: a new link, or one that may report");
    expect(shareAfter(true, false, false, false) && !shareAfter(false, false, false, false), "a stick switched on by hand stays on while its ticket is unused");
    expect(!shareAfter(true, true, false, false) && !shareAfter(true, false, true, false) && shareAfter(false, false, true, true), "unlinked, or linked and not allowed: off; linked and allowed: on");
    // whose it is, and the phones that go with them (far.h)
    char who[17];
    expect(answerOwner("{\"ok\":true,\"linked\":true,\"next\":1800,\"owner\":\"0123456789abcdef\"}", who) && !strcmp(who, "0123456789abcdef"), "the owner's name is read");
    expect(!answerOwner("{\"owner\":\"0123\"}", who) && !who[0] && !answerOwner("{\"owner\":\"0123456789abcdeX\"}", who) && !answerOwner("", who), "and only a whole one");
    const char *me = "aaaaaaaaaaaaaaaa", *you = "bbbbbbbbbbbbbbbb";
    Owner o;
    uint32_t drop = 9;
    o.ticket = 5;
    expect(!o.heard(false, false, "", drop) && !drop, "never linked: a phone let in without an account stays");
    expect(o.heard(false, true, me, drop) && !drop && !o.leaving, "linked for the first time: the phones stay");
    expect(!o.heard(true, true, me, drop) && !drop, "still linked: nothing to write down");
    expect(!o.heard(true, true, "", drop) && !drop && !strcmp(o.name, me), "a server that names nobody changes nothing");
    expect(o.heard(true, false, "", drop) && o.leaving && !drop, "unlinked: the phones are to go");
    expect(!o.heard(false, false, "", drop) && o.leaving, "and that is not forgotten while it stays unlinked");
    o.ticket = 8;
    expect(o.heard(false, true, me, drop) && !o.leaving && !drop, "linked again by the same person before they went: they stay");
    o.ticket = 12;
    expect(o.heard(true, true, you, drop) && drop == 12 && !strcmp(o.name, you), "somebody else's now: only phones let in with the latest ticket stay");
    CheckIn c;
    c.in(0, 5);
    expect(!c.due(1000), "not on a router: nothing is due");
    c.observe(1000, true, 1, true);
    c.in(1000, 10000);
    expect(!c.due(10999) && c.due(11000), "asked for ten seconds from now");
  }
  {
    uint8_t pub[64], sig[64];
    memset(pub, 0xFB, sizeof(pub)); memset(sig, 0xFF, sizeof(sig));
    char out[224];                                        // TICKET_SIZE (fleet.h)
    size_t n = ticketText(out, sizeof(out), "f1ee70000003", 4294967295u, 255, 4294967295u, pub);
    expect(n && ticketEnd(out, sizeof(out), n, sig) && strlen(out) == n + 87 && !strpbrk(out, "+/="), "the longest ticket fits, and travels in a web address as it is");
    char tight[190];
    n = ticketText(tight, sizeof(tight), "f1ee70000003", 1, 1, 0, pub);
    expect(n && !ticketEnd(tight, sizeof(tight), n, sig) && !ticketText(tight, 80, "f1ee70000003", 1, 1, 0, pub), "one that does not fit is not made");
  }

  printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
  return fails ? 1 : 0;
}
