// The stick's desk decoder (src/dmxpacket.*) on a computer: listens on the Art-Net and sACN ports,
// as a stick would, for up to eight sticks patched one after another, and prints what each would
// show. For trying a desk such as QLC+ without flashing a stick.
//
//   listen.sh                       sticks 1 to 8, Standard, on universe 1 at 1, 17 ... 113
//   listen.sh --universe 2 --sticks 4 --seconds 60 --extended --desk
//
// --desk listens as sticks in Desk mode (they hold when the signal goes); without it, as Auto.
// Ends with a report per stick: packets taken, the longest gap between them, gaps longer than
// 100 ms, and steps skipped on the fine byte of the dimmer (channel 2). A test desk may count up on
// it, one step per change, to show whether every change arrived. Joins the sACN multicast group.
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#include "../../src/dmxpacket.h"

static uint32_t ms() {
  using namespace std::chrono;
  static auto t0 = steady_clock::now();
  return (uint32_t)duration_cast<milliseconds>(steady_clock::now() - t0).count();
}

static int openPort(uint16_t port) {
  int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  int yes = 1;
  setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  setsockopt(s, SOL_SOCKET, SO_REUSEPORT, &yes, sizeof(yes));
  sockaddr_in at = {};
  at.sin_family = AF_INET;
  at.sin_port = htons(port);
  at.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(s, (sockaddr*)&at, sizeof(at)) < 0) { perror("bind"); exit(1); }
  fcntl(s, F_SETFL, O_NONBLOCK);
  return s;
}

static const char* colorName(const dmxp::Settings& s, char* buf) {
  switch (s.color) {
    case dmxp::Settings::AUTO: return "auto";
    case dmxp::Settings::PALETTE: return dmxp::PALETTE_IDS[s.palette];
    default: snprintf(buf, 24, "%.3f %.3f %.3f", s.rgb[0], s.rgb[1], s.rgb[2]); return buf;
  }
}

int main(int argc, char** argv) {
  int universe = 1, sticks = 8, seconds = 0;
  dmxp::Mode mode = dmxp::STANDARD;
  dmxp::Desk desk = dmxp::AUTO;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--extended")) mode = dmxp::EXTENDED;
    else if (!strcmp(argv[i], "--desk")) desk = dmxp::DESK;
    else if (i + 1 < argc && !strcmp(argv[i], "--universe")) universe = atoi(argv[++i]);
    else if (i + 1 < argc && !strcmp(argv[i], "--sticks")) sticks = atoi(argv[++i]);
    else if (i + 1 < argc && !strcmp(argv[i], "--seconds")) seconds = atoi(argv[++i]);
  }
  if (sticks < 1 || sticks > 8) sticks = 8;
  int art = openPort(dmxp::ARTNET_PORT), sacn = openPort(dmxp::SACN_PORT);
  ip_mreq m = {};
  m.imr_multiaddr.s_addr = htonl(0xefff0000u | (uint16_t)universe);
  m.imr_interface.s_addr = htonl(INADDR_ANY);
  setsockopt(sacn, IPPROTO_IP, IP_ADD_MEMBERSHIP, &m, sizeof(m));
  printf("listening for Art-Net on %u and sACN on %u (group 239.255.%d.%d), universe %d, %d sticks\n",
         dmxp::ARTNET_PORT, dmxp::SACN_PORT, universe >> 8, universe & 0xff, universe, sticks);
  fflush(stdout);

  dmxp::Listener rx[8];
  uint8_t last[8][dmxp::MAX_CHANNELS] = {};
  uint32_t lastAt[8] = {}, maxGap[8] = {}, changes[8] = {}, longGaps[8] = {}, skipped[8] = {}, desks[8] = {};
  for (int k = 0; k < sticks; k++) rx[k].setPatch((uint16_t)universe, dmxp::autoAddress((uint8_t)(k + 1)), mode, desk);
  uint8_t packet[700];
  uint32_t printedAt = 0, endAt = seconds ? (uint32_t)seconds * 1000 : 0;
  while (!endAt || ms() < endAt) {
    for (int sock : {art, sacn}) {
      for (;;) {
        ssize_t n = recv(sock, packet, sizeof(packet), 0);
        if (n < 0) break;
        uint32_t now = ms();
        for (int k = 0; k < sticks; k++) {
          if (!rx[k].offer(packet, (size_t)n, sock == sacn, now)) continue;
          if (lastAt[k] && now - lastAt[k] > maxGap[k]) maxGap[k] = now - lastAt[k];
          if (lastAt[k] && now - lastAt[k] > 100) longGaps[k]++;
          lastAt[k] = now;
          const uint8_t* ch = rx[k].channels();
          if (changes[k] && ch[1] != last[k][1] && (uint8_t)(ch[1] - last[k][1]) != 1) skipped[k] += (uint8_t)(ch[1] - last[k][1]) - 1;
          if (memcmp(last[k], ch, dmxp::MAX_CHANNELS)) { changes[k]++; memcpy(last[k], ch, dmxp::MAX_CHANNELS); }
        }
      }
    }
    uint32_t now = ms();
    for (int k = 0; k < sticks; k++) {
      rx[k].tick(now);
      static bool wasLive[8] = {};
      if (rx[k].live() != wasLive[k]) {
        wasLive[k] = rx[k].live();
        if (wasLive[k]) { desks[k]++; printf("%6.1f s  stick %d: desk sending (%s)\n", now / 1000.0, k + 1, rx[k].sacn ? "sACN" : "Art-Net"); }
        else printf("%6.1f s  stick %d: signal gone, %s\n", now / 1000.0, k + 1, rx[k].lost() ? "holding the last look" : "back to the app's scene");
      }
      rx[k].changedSince();
    }
    if (now - printedAt >= (seconds > 120 ? 60000u : 1000u)) {
      printedAt = now;
      for (int k = 0; k < sticks; k++) {
        if (!rx[k].active()) continue;
        dmxp::Settings s = dmxp::decode(rx[k].channels(), rx[k].mode());
        char rgb[24];
        printf("%6.1f s  stick %d @%3u  dim %6.2f%%  effect %-10s  rate %5.2f  colour %-18s  strobe %4.1f/s  %s%s\n",
               now / 1000.0, k + 1, rx[k].address(), s.dimmer * 100, s.effect ? s.effect : "solid", s.speed,
               colorName(s, rgb), rx[k].lost() ? 0.0f : s.strobeHz, s.together ? "shared clock" : "own clock", rx[k].lost() ? "  (holding)" : "");
      }
      fflush(stdout);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  printf("\nreport after %.0f s\n", ms() / 1000.0);
  for (int k = 0; k < sticks; k++)
    printf("stick %d @%3u: %u packets, %u other universes, %u bad, %u channel changes, longest gap %u ms, %u gaps over 100 ms, "
           "%u dimmer fine steps skipped, desk took over %u time(s)\n", k + 1, rx[k].address(),
           rx[k].packets, rx[k].others, rx[k].bad, changes[k], maxGap[k], longGaps[k], skipped[k], desks[k]);
  return 0;
}
