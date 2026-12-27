// Checks the desk packets, modes and channels (src/dmxpacket.*), on a computer: Art-Net and sACN
// packets as QLC+ sends them, universes counted from 1, start addresses, a short universe, sACN
// priority and stream end, Off, Auto and Desk mode (timeouts, hold, dark until the first packet),
// both fixture modes with their 16-bit channels, the effect numbers, the rate curve, the strobe,
// the effect time and the ArtPollReply. Also checks the effect numbers against src/effects.h.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../../src/dmxpacket.h"
#include "../../src/effects.h"

static int failures = 0;
static void check(bool ok, const char* what) {
  printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) failures++;
}
static bool near(float a, float b) { return std::fabs(a - b) < 0.002f; }

// ArtDmx for Art-Net port address `port` (universe 1 here is port 0)
static std::vector<uint8_t> artnet(uint16_t port, const std::vector<uint8_t>& values, uint8_t seq = 1) {
  std::vector<uint8_t> p = {'A', 'r', 't', '-', 'N', 'e', 't', 0, 0x00, 0x50, 0, 14, seq, 0,
                            (uint8_t)(port & 0xff), (uint8_t)(port >> 8),
                            (uint8_t)(values.size() >> 8), (uint8_t)values.size()};
  p.insert(p.end(), values.begin(), values.end());
  return p;
}

// E1.31 data packet
static std::vector<uint8_t> sacn(uint16_t universe, const std::vector<uint8_t>& values, uint8_t priority = 100, uint8_t options = 0) {
  std::vector<uint8_t> p(126 + values.size(), 0);
  size_t n = p.size();
  p[1] = 0x10;
  memcpy(&p[4], "ASC-E1.17", 9);
  p[16] = (uint8_t)(0x70 | ((n - 16) >> 8)); p[17] = (uint8_t)(n - 16);
  p[21] = 0x04;
  p[38] = (uint8_t)(0x70 | ((n - 38) >> 8)); p[39] = (uint8_t)(n - 38);
  p[43] = 0x02;
  memcpy(&p[44], "QLC+", 4);
  p[108] = priority;
  p[112] = options;
  p[113] = (uint8_t)(universe >> 8); p[114] = (uint8_t)universe;
  p[115] = (uint8_t)(0x70 | ((n - 115) >> 8)); p[116] = (uint8_t)(n - 115);
  p[117] = 0x02; p[118] = 0xa1; p[122] = 0x01;
  p[123] = (uint8_t)((values.size() + 1) >> 8); p[124] = (uint8_t)(values.size() + 1);
  memcpy(&p[126], values.data(), values.size());
  return p;
}


static std::vector<uint8_t> universeWith(uint16_t address, std::vector<uint8_t> vals, size_t size = 512) {
  std::vector<uint8_t> v(size, 0);
  for (size_t i = 0; i < vals.size() && address - 1 + i < size; i++) v[address - 1 + i] = vals[i];
  return v;
}

// Standard channels: dimmer, red, green, blue as 16-bit values, then strobe, effect, rate.
static std::vector<uint8_t> standard(uint16_t dim, uint16_t r, uint16_t g, uint16_t b, uint8_t strobe, uint8_t effect, uint8_t rate) {
  return {(uint8_t)(dim >> 8), (uint8_t)dim, (uint8_t)(r >> 8), (uint8_t)r, (uint8_t)(g >> 8), (uint8_t)g,
          (uint8_t)(b >> 8), (uint8_t)b, strobe, effect, rate};
}

int main() {
  using namespace dmxp;

  // ---------- effect numbers against the firmware ----------
  bool allKnown = true, unique = true, inOrder = true;
  for (int i = 0; i < EFFECT_COUNT; i++) {
    if (!fx::byId(EFFECTS[i].id)) allKnown = false;
    if (EFFECTS[i].number == 0) unique = false;
    for (int j = 0; j < i; j++) if (EFFECTS[i].number == EFFECTS[j].number || !strcmp(EFFECTS[i].id, EFFECTS[j].id)) unique = false;
    if (i && EFFECTS[i].number <= EFFECTS[i - 1].number) inOrder = false;
  }
  check(allKnown, "every numbered effect is one the firmware knows");
  check(unique, "no number or effect twice, and 0 is left for Solid");
  check(inOrder, "numbers are listed in rising order (new ones go at the end)");
  bool covered = true;
  for (int j = 0; j < fx::COUNT; j++) {
    bool found = false;
    for (int i = 0; i < EFFECT_COUNT; i++) found = found || !strcmp(EFFECTS[i].id, fx::EFFECTS[j].id);
    for (int i = 0; i < NOT_ON_DESK_COUNT; i++) found = found || !strcmp(NOT_ON_DESK[i], fx::EFFECTS[j].id);
    if (!found) { covered = false; printf("      %s has no number: give it the next free one\n", fx::EFFECTS[j].id); }
  }
  check(covered, "every firmware effect has a number, apart from those kept off the desk");
  check(EFFECT_COUNT == 33 && EFFECTS[0].number == 1 && EFFECTS[32].number == 33, "33 effects, numbered 1 to 33 (insync is not on the desk)");
  check(effectFor(0) == nullptr && effectFor(1) && !strcmp(effectFor(1), "rainbow") && !strcmp(effectFor(33), "beatripple"), "value 0 is Solid, 1 rainbow, 33 beatripple");
  check(effectFor(34) == nullptr && effectFor(200) == nullptr && effectFor(255) == nullptr, "values with no effect play Solid");
  float rgb[3];
  bool palettes = true;
  for (int i = 0; i < PALETTE_COUNT; i++) if (!fx::paletteColor(PALETTE_IDS[i], rgb)) palettes = false;
  check(palettes, "every palette id is one the firmware knows");

  // ---------- addresses and modes ----------
  check(autoAddress(1) == 1 && autoAddress(2) == 17 && autoAddress(8) == 113, "default start addresses 1, 17 ... 113 for sticks 1 to 8");
  check(autoAddress(32) == 497 && autoAddress(33) == 1 && autoAddress(0) == 1, "sticks 33 and up start again from 1; an unnumbered stick sits at 1");
  check(footprint(STANDARD) == 11 && footprint(EXTENDED) == 13, "Standard takes 11 channels, Extended 13");
  check(autoAddress(32) <= maxAddress(EXTENDED) && maxAddress(EXTENDED) == 500 && maxAddress(STANDARD) == 502, "the highest default address fits Extended");

  // ---------- Art-Net ----------
  Universe u;
  auto a = artnet(0, universeWith(11, {200, 1, 2, 3, 4, 5, 6, 7, 8, 9}));
  check(parseArtnet(a.data(), a.size(), &u) && u.universe == 1 && u.slots == 512 && !u.sacn, "ArtDmx on port address 0 is universe 1");
  check(u.data[10] == 200 && u.data[19] == 9, "ArtDmx values start at DMX address 1");
  auto a2 = artnet(0x0123, {1, 2});
  check(parseArtnet(a2.data(), a2.size(), &u) && u.universe == 0x124, "net, sub-net and universe make the port address");
  auto poll = artnet(0, {1, 2}); poll[9] = 0x20;             // ArtPoll
  check(!parseArtnet(poll.data(), poll.size(), &u), "ArtPoll is refused");
  auto shortA = artnet(0, std::vector<uint8_t>(20, 1)); shortA.resize(30);
  check(!parseArtnet(shortA.data(), shortA.size(), &u), "ArtDmx shorter than its length field is refused");
  auto odd = artnet(0, {1}); 
  check(!parseArtnet(odd.data(), odd.size(), &u), "ArtDmx of fewer than 2 values is refused");
  auto old = artnet(0, {1, 2}); old[11] = 13;
  check(!parseArtnet(old.data(), old.size(), &u), "Art-Net protocol older than 14 is refused");
  check(!parseArtnet((const uint8_t*)"Art-Net", 7, &u), "a cut-off packet is refused");

  // ---------- sACN ----------
  auto s = sacn(1, universeWith(1, {10, 20, 30}));
  check(parseSacn(s.data(), s.size(), &u) && u.universe == 1 && u.slots == 512 && u.sacn && u.data[0] == 10, "sACN universe 1, 512 values");
  auto s0 = sacn(0, {1});
  check(!parseSacn(s0.data(), s0.size(), &u), "sACN universe 0 is refused");
  auto preview = sacn(1, {1}, 100, 0x80);
  check(!parseSacn(preview.data(), preview.size(), &u), "sACN preview data is refused");
  auto disc = sacn(64214, {1}); disc[21] = 0x08;
  check(!parseSacn(disc.data(), disc.size(), &u), "sACN discovery is refused");
  auto alt = sacn(1, {1}); alt[125] = 0xdd;
  check(!parseSacn(alt.data(), alt.size(), &u), "sACN with a start code other than 0 is refused");
  auto cut = sacn(1, std::vector<uint8_t>(100, 1)); cut.resize(150);
  check(!parseSacn(cut.data(), cut.size(), &u), "sACN shorter than its value count is refused");
  auto term = sacn(1, {1}, 100, 0x40);
  check(parseSacn(term.data(), term.size(), &u) && u.terminated, "sACN stream end is read");


  // ---------- ArtPoll and the reply ----------
  auto pollPkt = artnet(0, {1, 2}); pollPkt[8] = 0x00; pollPkt[9] = 0x20; pollPkt.resize(14);
  check(isArtPoll(pollPkt.data(), pollPkt.size()) && !isArtPoll(a.data(), a.size()), "an ArtPoll is told apart from ArtDmx");
  PollInfo info;
  uint8_t ip[4] = {192, 168, 4, 43}, mac[6] = {0x90, 0x15, 0x06, 0xaa, 0xb2, 0x24};
  memcpy(info.ip, ip, 4); memcpy(info.mac, mac, 6);
  info.universe = 0x125; info.shortName = "Stick 2"; info.longName = "Sticks! Stick 2, Standard v1 at 17"; info.report = "#0001 [0042] desk";
  uint8_t r[ARTPOLLREPLY];
  check(buildPollReply(info, r) == 239 && !memcmp(r, "Art-Net\0", 8) && r[8] == 0x00 && r[9] == 0x21, "ArtPollReply: 239 bytes, opcode 0x2100");
  check(!memcmp(r + 10, ip, 4) && r[14] == 0x36 && r[15] == 0x19 && !memcmp(r + 201, mac, 6), "it carries the stick's address, port 6454 and MAC");
  check(r[18] == 0x01 && r[19] == 0x02 && r[190] == 0x04, "universe 0x125 goes out as net 1, sub-net 2, universe 4 (port address 0x124)");
  check(!strcmp((const char*)r + 26, "Stick 2") && !strcmp((const char*)r + 44, "Sticks! Stick 2, Standard v1 at 17"), "short and long names");
  check(r[173] == 1 && r[174] == 0x80 && r[212] == 0x08 && (r[217] & 0xc0) == 0, "one output port, 15-bit addresses, failsafe: hold");
  PollInfo longOne = info; longOne.shortName = "A name far longer than seventeen";
  buildPollReply(longOne, r);
  check(r[26 + 17] == 0 && strlen((const char*)r + 26) == 17, "a long short name is cut to 17 characters");

  // ---------- modes: Off, Auto, Desk ----------
  auto mine = artnet(0, universeWith(17, standard(65535, 0, 0, 0, 0, 2, 128)));
  Listener off;
  off.setPatch(1, 17, STANDARD, OFF);
  check(!off.offer(mine.data(), mine.size(), false, 0) && !off.active() && off.packets == 0, "Off: a desk is ignored");

  Listener A;
  A.setPatch(1, 17, STANDARD, AUTO);
  check(!A.active() && !A.waiting(), "Auto: the app's scene until a desk sends");
  check(A.offer(mine.data(), mine.size(), false, 1000) && A.active() && A.live() && A.changedSince(), "Auto: the first packet hands the stick to the desk");
  check(A.channels()[0] == 255 && A.channels()[9] == 2 && A.channels()[10] == 128, "the channels from the stick's own start address");
  check(A.channels()[11] == 0 && A.channels()[12] == 0, "Standard reads no more than its 11 channels");
  auto other = artnet(5, universeWith(17, {1}));
  check(!A.offer(other.data(), other.size(), false, 1100) && A.others == 1, "another universe is counted and ignored");
  check(!A.offer(a.data(), 5, false, 1150) && A.bad == 1, "a broken packet is counted as bad");
  A.tick(1000 + 2000);
  check(A.active(), "Auto, Art-Net: still the desk's through QLC+'s 2 s repeat");
  A.tick(1000 + ARTNET_END_MS + 1);
  check(!A.active() && A.changedSince(), "Auto, Art-Net: back to the app 10 s after the last packet");
  Listener As;
  As.setPatch(1, 1, STANDARD, AUTO);
  auto sq = sacn(1, standard(65535, 0, 0, 0, 0, 0, 128));
  As.offer(sq.data(), sq.size(), true, 0);
  As.tick(SACN_END_MS);
  check(As.active(), "Auto, sACN: still the desk's 3 s after the last packet");
  As.tick(SACN_END_MS + 1);
  check(!As.active(), "Auto, sACN: back to the app after 3 s");
  As.offer(sq.data(), sq.size(), true, 10000);
  auto sqEnd = sacn(1, {0}, 100, 0x40);
  As.offer(sqEnd.data(), sqEnd.size(), true, 10100);
  check(!As.active(), "Auto, sACN: a stream end hands the stick back at once");

  Listener D;
  D.setPatch(1, 17, STANDARD, DESK);
  check(D.active() && D.waiting() && !D.lost(), "Desk: before the first packet the desk owns the stick and it waits, dark");
  D.offer(mine.data(), mine.size(), false, 500);
  check(D.active() && !D.waiting() && D.live() && !D.lost(), "Desk: the first packet lights it");
  D.tick(500 + ARTNET_END_MS + 1);
  check(D.active() && D.lost() && D.channels()[0] == 255 && D.channels()[9] == 2, "Desk: when the signal goes it holds the last look");
  D.tick(500 + 24u * 3600 * 1000);
  check(D.active() && D.lost() && D.channels()[0] == 255, "Desk: and still holds a day later");
  D.offer(mine.data(), mine.size(), false, 600000);
  check(D.live() && !D.lost(), "Desk: new data takes over again");
  Listener Ds;
  Ds.setPatch(1, 1, STANDARD, DESK);
  Ds.offer(sq.data(), sq.size(), true, 0);
  Ds.offer(sqEnd.data(), sqEnd.size(), true, 50);
  check(Ds.active() && Ds.lost() && Ds.channels()[0] == 255, "Desk, sACN: a stream end holds the look, as a lost signal does");
  D.setPatch(1, 17, STANDARD, AUTO);
  check(D.active(), "switching to Auto while the desk sends keeps it on the desk");
  D.tick(600000 + ARTNET_END_MS + 1);
  check(!D.active(), "and Auto gives it back to the app when the signal goes");
  D.setPatch(1, 17, STANDARD, DESK);
  check(D.waiting(), "and switching back to Desk waits for the desk again, dark");
  D.setPatch(1, 17, STANDARD, OFF);
  D.setPatch(1, 17, STANDARD, DESK);
  check(D.waiting() && D.channels()[0] == 0, "Off forgets the held look");

  Listener S;
  S.setPatch(1, 505, STANDARD, AUTO);
  auto shortU = artnet(0, universeWith(505, {9, 8, 7, 6}, 508));
  S.offer(shortU.data(), shortU.size(), false, 0);
  check(S.channels()[0] == 9 && S.channels()[3] == 6 && S.channels()[4] == 0 && S.channels()[10] == 0, "channels past a short universe read 0");

  Listener P;
  P.setPatch(3, 1, STANDARD, AUTO);
  auto hi = sacn(3, {100}, 150), lo = sacn(3, {50}, 100), hiEnd = sacn(3, {0}, 150, 0x40);
  P.offer(hi.data(), hi.size(), true, 0);
  P.offer(lo.data(), lo.size(), true, 100);
  check(P.channels()[0] == 100, "sACN of lower priority is ignored while a higher one sends");
  P.offer(lo.data(), lo.size(), true, 100 + SACN_END_MS);
  check(P.channels()[0] == 50, "and taken once the higher one has been quiet for 3 s");
  P.offer(hi.data(), hi.size(), true, 4000);
  P.offer(hiEnd.data(), hiEnd.size(), true, 4100);
  P.offer(lo.data(), lo.size(), true, 4200);
  check(P.active() && P.channels()[0] == 50, "after a stream end any priority is taken");

  Listener E;
  E.setPatch(2, 100, EXTENDED, AUTO);
  auto ext = sacn(2, universeWith(100, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 40, 200}));
  E.offer(ext.data(), ext.size(), true, 0);
  check(E.channels()[11] == 40 && E.channels()[12] == 200, "Extended reads all 13 channels");

  // ---------- Standard channels ----------
  auto sd = [](std::vector<uint8_t> v) { v.resize(13, 0); return decode(v.data(), STANDARD); };
  auto ex = [](std::vector<uint8_t> v) { v.resize(13, 0); return decode(v.data(), EXTENDED); };
  check(sd(standard(0, 0, 0, 0, 0, 0, 0)).dimmer == 0 && sd(standard(65535, 0, 0, 0, 0, 0, 0)).dimmer == 1, "1-2 dimmer: 0 to 1");
  check(near(sd(standard(1, 0, 0, 0, 0, 0, 0)).dimmer, 1 / 65535.0f) && sd(standard(256, 0, 0, 0, 0, 0, 0)).dimmer > sd(standard(255, 0, 0, 0, 0, 0, 0)).dimmer, "dimmer is 16-bit, coarse byte first");
  Settings c = sd(standard(0, 65535, 32768, 1, 0, 0, 0));
  check(c.rgb[0] == 1 && near(c.rgb[1], 0.5f) && c.rgb[2] > 0 && c.rgb[2] < 0.0001f, "3-8 red, green, blue: 16-bit each");
  check(c.color == Settings::RGB && c.together, "Standard always uses red, green and blue, and the shared clock");
  check(sd(standard(0, 0, 0, 0, 7, 0, 0)).strobeHz == 0 && near(sd(standard(0, 0, 0, 0, 8, 0, 0)).strobeHz, 1) && near(sd(standard(0, 0, 0, 0, 255, 0, 0)).strobeHz, 10), "9 strobe: open to 7, then 1 to 10 a second");
  check(sd(standard(0, 0, 0, 0, 0, 0, 0)).effect == nullptr && !strcmp(sd(standard(0, 0, 0, 0, 0, 6, 0)).effect, "fire"), "10 effect: 0 Solid, 6 fire");
  check(sd(standard(0, 0, 0, 0, 0, 0, 0)).speed == 0, "11 rate: 0 holds still");
  check(near(speedFor(1), 0.1f) && near(speedFor(128), 1.0f) && near(speedFor(255), 2.5f), "rate: 1 is a tenth, 128 normal, 255 two and a half times");
  bool rising = true;
  for (int v = 1; v < 255; v++) if (!(speedFor((uint8_t)(v + 1)) > speedFor((uint8_t)v))) rising = false;
  check(rising, "rate rises with every step");
  check(near(speedFor(64) / speedFor(63), speedFor(100) / speedFor(99)) && near(speedFor(200) / speedFor(199), speedFor(250) / speedFor(249)), "each step is the same ratio within each half");

  // ---------- Extended channels ----------
  std::vector<uint8_t> e12 = standard(0, 0, 0, 0, 0, 0, 0);
  auto withPal = [&](uint8_t pal, uint8_t clock) { std::vector<uint8_t> v = e12; v.push_back(pal); v.push_back(clock); return ex(v); };
  check(withPal(0, 0).color == Settings::RGB && withPal(15, 0).color == Settings::RGB, "12 palette: 0-15 red, green and blue");
  check(withPal(16, 0).color == Settings::PALETTE && withPal(16, 0).palette == 0 && withPal(111, 0).palette == 5 && withPal(96, 0).palette == 5, "12 palette: pink from 16 to violet at 96-111");
  check(withPal(112, 0).color == Settings::AUTO && withPal(127, 0).color == Settings::AUTO, "12 palette: 112-127 auto");
  check(withPal(128, 0).color == Settings::RGB && withPal(255, 0).color == Settings::RGB, "12 palette: 128-255 red, green and blue (kept for later)");
  check(withPal(0, 127).together && !withPal(0, 128).together, "13 clock: shared to 127, own from 128");

  // ---------- strobe ----------
  check(strobeOpen(0, 12345), "no strobe: always lit");
  int lit = 0;
  for (uint32_t ms = 0; ms < 1000; ms++) lit += strobeOpen(10, ms);
  check(lit == 400, "10 a second: ten 40 ms flashes a second");
  lit = 0;
  for (uint32_t ms = 0; ms < 1000; ms++) lit += strobeOpen(1, ms);
  check(lit == 40, "once a second: one 40 ms flash");
  check(strobeOpen(10, 4000000000u) && !strobeOpen(10, 4000000050u), "the strobe keeps time late in the shared clock");
  check(strobeOpen(50, 0) && !strobeOpen(50, 45), "faster than 10 a second is held to 10");

  // ---------- effect time on the desk's rate ----------
  Timing T, T2;
  check(near(T.time(10000, 1.0f, 5.0f), 5.0f), "the desk starts from the app's shared effect time");
  check(near(T.time(12000, 1.0f, 99.0f), 7.0f), "then runs at the desk's speed on the shared clock");
  check(near(T.time(14000, 2.0f, 99.0f), 9.0f) && near(T.time(15000, 2.0f, 99.0f), 11.0f), "a rate change carries on from where it was");
  check(near(T.time(16000, 0, 0), 13.0f) && near(T.time(30000, 0, 0), 13.0f), "rate 0 holds still");
  T.reset(); T2.reset();
  T.time(1000, 1.0f, 1.0f); T2.time(1030, 1.0f, 1.03f);
  T.time(2000, 1.5f, 0); T2.time(2004, 1.5f, 0);
  check(std::fabs(T.time(9000, 1.5f, 0) - T2.time(9000, 1.5f, 0)) < 0.01f, "two sticks a few ms apart on the same rates stay within 10 ms");

  printf("%s\n", failures ? "FAILED" : "all passed");
  return failures ? 1 : 0;
}
