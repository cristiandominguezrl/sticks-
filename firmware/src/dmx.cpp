#include "dmx.h"

#include <Arduino.h>
#include <WiFi.h>
#include <lwip/sockets.h>

#include "dmxpacket.h"
#include "net.h"
#include "state.h"
#include "web.h"

namespace dmx {

static dmxp::Listener rx;
static dmxp::Settings now_;           // the channels, decoded; read under the state lock
static dmxp::Timing timing;
static bool active_ = false, owned_ = false, waiting_ = false, lost_ = false;
static int artSock = -1, sacnSock = -1;
static uint16_t joined = 0;           // the sACN universe whose multicast group the stick has joined
static uint32_t polls = 0;
// an Art-Net packet of 512 values is 530 bytes, sACN 638; anything longer is read whole and refused
static uint8_t packet[700];

static int openPort(uint16_t port) {
  int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (s < 0) return -1;
  int yes = 1;
  setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  setsockopt(s, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
  sockaddr_in at = {};
  at.sin_family = AF_INET;
  at.sin_port = htons(port);
  at.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(s, (sockaddr*)&at, sizeof(at)) < 0) { close(s); return -1; }
  fcntl(s, F_SETFL, O_NONBLOCK);
  return s;
}

// sACN desks send to 239.255.<universe high>.<universe low> unless told to send to one address.
static void group(uint16_t universe, bool join) {
  if (sacnSock < 0 || !universe) return;
  ip_mreq m = {};
  m.imr_multiaddr.s_addr = htonl(0xefff0000u | universe);
  m.imr_interface.s_addr = htonl(INADDR_ANY);
  setsockopt(sacnSock, IPPROTO_IP, join ? IP_ADD_MEMBERSHIP : IP_DROP_MEMBERSHIP, &m, sizeof(m));
}

const char* stateName() {
  if (rx.desk() == dmxp::OFF) return "off";
  if (rx.waiting()) return "waiting";
  if (rx.live()) return "live";
  if (rx.lost()) return "holding";
  return "idle";                      // Auto, no desk sending
}

// The answer to an ArtPoll, sent back to the desk that asked.
static void answerPoll(const sockaddr_in& from) {
  dmxp::PollInfo info;
  uint32_t ip = (uint32_t)WiFi.localIP();
  memcpy(info.ip, &ip, 4);
  WiFi.macAddress(info.mac);
  char shortName[18], longName[64], report[64];
  state::lock();
  strlcpy(shortName, state::me.name, sizeof(shortName));
  snprintf(longName, sizeof(longName), "Sticks! %s, %s v1 at %u", state::me.name,
           rx.mode() == dmxp::EXTENDED ? "Extended" : "Standard", rx.address());
  info.universe = rx.universe();
  state::unlock();
  snprintf(report, sizeof(report), "#0001 [%04u] %s", (unsigned)(polls % 10000), stateName());
  info.shortName = shortName; info.longName = longName; info.report = report;
  uint8_t reply[dmxp::ARTPOLLREPLY];
  size_t n = dmxp::buildPollReply(info, reply);
  sockaddr_in to = from;
  to.sin_port = htons(dmxp::ARTNET_PORT);
  sendto(artSock, reply, n, 0, (sockaddr*)&to, sizeof(to));
}

void poll(uint32_t now) {
  // the setting, universe, address and mode, as the app last set them
  state::lock();
  dmxp::Desk desk = (dmxp::Desk)state::me.deskMode;
  dmxp::Mode mode = (dmxp::Mode)state::me.dmxMode;
  uint16_t universe = state::me.dmxUniverse;
  uint16_t address = state::me.dmxStart();
  state::unlock();
  if (desk != rx.desk() || universe != rx.universe() || address != rx.address() || mode != rx.mode()) rx.setPatch(universe, address, mode, desk);

  if (desk != dmxp::OFF && (artSock < 0 || sacnSock < 0) && net::online()) {
    if (artSock < 0) artSock = openPort(dmxp::ARTNET_PORT);
    if (sacnSock < 0) sacnSock = openPort(dmxp::SACN_PORT);
    if (artSock >= 0 && sacnSock >= 0) Serial.printf("desk: listening for Art-Net on UDP %u and sACN on UDP %u\n", dmxp::ARTNET_PORT, dmxp::SACN_PORT);
  }
  uint16_t want = desk == dmxp::OFF ? 0 : universe;
  if (sacnSock >= 0 && want != joined) { group(joined, false); group(want, true); joined = want; }

  bool got = false;
  if (artSock >= 0) {
    for (int turn = 0; turn < 16; turn++) {
      sockaddr_in from = {};
      socklen_t fl = sizeof(from);
      int n = recvfrom(artSock, packet, sizeof(packet), MSG_DONTWAIT, (sockaddr*)&from, &fl);
      if (n < 0) break;
      if (desk != dmxp::OFF && dmxp::isArtPoll(packet, (size_t)n)) { polls++; answerPoll(from); continue; }
      got |= rx.offer(packet, (size_t)n, false, now);
    }
  }
  if (sacnSock >= 0) {
    for (int turn = 0; turn < 16; turn++) {
      int n = recv(sacnSock, packet, sizeof(packet), MSG_DONTWAIT);
      if (n < 0) break;
      got |= rx.offer(packet, (size_t)n, true, now);
    }
  }
  rx.tick(now);

  bool changed = rx.changedSince();
  bool wasWaiting = waiting_, wasLost = lost_, wasOwned = owned_;
  state::lock();
  if (got) now_ = dmxp::decode(rx.channels(), rx.mode());
  if (changed && rx.active()) timing.reset();
  active_ = rx.active();
  owned_ = rx.desk() == dmxp::DESK;
  waiting_ = rx.waiting();
  lost_ = rx.lost();
  uint8_t s = waiting_ ? 1 : rx.live() ? 2 : lost_ ? 3 : 0;
  bool stateChanged = state::me.deskState != s;
  state::me.deskState = s;
  state::unlock();
  if (changed || stateChanged || wasWaiting != waiting_ || wasLost != lost_ || wasOwned != owned_) {
    web::rosterChanged();
    Serial.printf("desk: %s\n", stateName());
  }
}

bool active() { return active_; }
bool owned() { return owned_; }
bool waiting() { return waiting_; }

const char* effectId() { return now_.effect ? now_.effect : "solid"; }

bool rgb(float out[3]) {
  if (now_.color != dmxp::Settings::RGB) return false;
  out[0] = now_.rgb[0]; out[1] = now_.rgb[1]; out[2] = now_.rgb[2];
  return true;
}

const char* colorId() {
  if (now_.color == dmxp::Settings::PALETTE) return dmxp::PALETTE_IDS[now_.palette];
  if (now_.color == dmxp::Settings::AUTO) return "auto";
  return nullptr;
}

float brightness() { return waiting_ ? 0.0f : now_.dimmer; }
float speed() { return now_.speed; }
bool together() { return now_.together; }
float effectTime(uint32_t clockMs, float shared, float speed) { return timing.time(clockMs, speed, shared); }
bool strobeOpen(uint32_t clockMs) { return lost_ || dmxp::strobeOpen(now_.strobeHz, clockMs); }

void json(JsonObject o) {
  o["state"] = stateName();
  o["protocol"] = rx.packets ? (rx.sacn ? "sacn" : "artnet") : "";
  o["universe"] = rx.universe();
  o["address"] = rx.address();
  o["mode"] = rx.mode() == dmxp::EXTENDED ? "extended" : "standard";
  o["packets"] = rx.packets;
  o["others"] = rx.others;
  o["bad"] = rx.bad;
  o["polls"] = polls;
  o["ago"] = rx.lastAt() ? (uint32_t)(millis() - rx.lastAt()) : 0;
  JsonArray ch = o["channels"].to<JsonArray>();
  for (int i = 0; i < dmxp::footprint(rx.mode()); i++) ch.add(rx.channels()[i]);
}

}  // namespace dmx
