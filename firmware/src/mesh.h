// How sticks find each other and stay together.
//
// Every stick shouts a short "heartbeat" to the whole network twice a second: who it is, its
// settings, the scene it is showing and what time it thinks it is. From what it hears, each stick
// keeps a list of the others, agrees who the leader is, takes the newest scene and sets its clock
// by the leader's. There is no central server: any stick can be switched off.
//
// Sticks are split into groups (model.h). A stick hears every stick on the network and lists them
// all, but takes the scene, the order of the line, the clock and the leader only from sticks in its
// own group, and acts on group-wide commands only from them. One stick on the whole network, the
// "host", answers at http://sticks.local, whatever group it is in.
//
// This file has no hardware in it. The firmware gives it a way to send a packet and hands it the
// packets that arrive; the tests in test/mesh run several of these against each other.
#pragma once
#include <ArduinoJson.h>

#include "model.h"

namespace mesh {

const uint32_t HEARTBEAT_MS = 500;
const uint32_t OFFLINE_AFTER_MS = 6000;   // twelve missed heartbeats: busy Wi-Fi drops several in a row
const uint32_t SETTLE_MS = 4000;          // a stick that has just started listens before it leads
const uint32_t SLOT_CONFLICT_MS = 3000;
// A heartbeat is at most this long, so it goes in one Wi-Fi frame (a UDP packet over about 1,470
// bytes is split, and a lost piece loses all of it). A line of 32 sticks fits (test/mesh).
const size_t HEARTBEAT_MAX = 1400;
// The order of the line goes in every fourth heartbeat, and in the three sent after a change. It is
// the part that grows with the stick count, and every heartbeat is sent to every stick.
const int ORDER_EVERY = 4;
// Sticks heard while the list is full, kept for the app to name.
const int FULL_LIST = 4;

typedef void (*SendFn)(void* ctx, const char* data, size_t len);        // to every stick on the network
// a command another stick passed on; `mate` is true when that stick is in this stick's group
typedef void (*CommandFn)(void* ctx, JsonObjectConst command, bool mate);

class Mesh {
 public:
  void begin(model::Stick* me, model::Scene* scene, SendFn send, CommandFn onCommand, void* ctx, uint32_t now);
  void tick(uint32_t now);
  void receive(const char* data, size_t len, uint32_t fromIp, uint32_t now);

  // --- the shared clock ---
  uint32_t clock(uint32_t now) const { return now + offset_; }
  // Command ids count up from here. A random start after each boot keeps a restarted stick's first
  // commands from looking like repeats of the ones it sent before the restart.
  void startCounter(uint32_t n) { sent_ = n; }
  float effectTime(uint32_t now) const;   // seconds, the same on every stick

  // --- changing things ---
  // Call editScene() before changing the scene (it keeps the effect from jumping when the speed
  // changes) and sceneEdited() after.
  void editScene(uint32_t now);
  void sceneEdited();
  void announce() { announceLeft_ = 3; announceAt_ = 0; }                // my own settings changed
  void sendCommand(JsonObjectConst command, uint32_t now);               // pass a command to the others
  void setOrder(const char* const* ids, int n);
  void forget(const char* id);
  // Moves this stick to another group. In a group that already has sticks it takes their scene,
  // clock and line, as a stick does when it starts; in a new group it keeps what it shows.
  void joinGroup(const char* id, const char* name, uint32_t nameRev, uint32_t now);
  // Renames this stick's group; `rev` must be higher than the group's current one.
  void renameGroup(const char* name, uint32_t rev);
  // This stick is on loan from that group, or (empty id) not on loan any more.
  void setFrom(const char* id, const char* name);

  // --- the other sticks ---
  int peerCount() const { return count_; }
  model::Stick& peer(int i) { return peers_[i]; }
  model::Stick* find(const char* id);      // this stick or another; nullptr if unknown
  int line(model::Stick** out, int max);   // the sticks in this group, left to right
  int all(model::Stick** out, int max);    // every known stick: this group's line, then the others by group and number
  bool mate(const model::Stick& s) const { return !strcmp(s.group, me_->group); }
  void effectLine(int& count, float& fraction);  // only lit peers playing this selection
  bool anyAwake() const;
  float place() const;                     // 0..1: where this stick stands in the line of lit sticks
  int lit() const;                         // how many sticks are in that line, this one included
  bool isLeader() const { return leaderIsMe_; }      // of this group: its clock, scene and microphone
  uint32_t hostIp() const { return hostIp_; }        // where the host is when it is another stick, else 0
  bool isHost() const { return hostIsMe_; }          // of the whole network: answers at sticks.local
  const char* leaderId() const { return leaderId_; }
  bool settling(uint32_t now) const { return now - startedAt_ < SETTLE_MS; }
  // Sticks this one hears but has no room for: every one it knows is on (model::MAX_STICKS).
  // Listed until they have not been heard for OFFLINE_AFTER_MS.
  struct Left { char id[13]; char name[21]; uint8_t slot; uint32_t heardAt; };
  int full(const Left** out) const { *out = left_; return leftCount_; }
  // How far the leader's clock readings land from this stick's clock, in ms: the delay and jitter
  // on the way. For bench runs (AIL-236 test build).
  struct ClockErr { uint32_t n, sum, max, over20; };
  ClockErr takeClockErr() { ClockErr e = clockErr_; clockErr_ = {}; return e; }

  // --- what changed since last asked ---
  bool takeRosterChanged() { bool v = rosterChanged_; rosterChanged_ = false; return v; }
  bool takeSceneChanged() { bool v = sceneChanged_; sceneChanged_ = false; return v; }
  bool takeLeaderChanged() { bool v = leaderChanged_; leaderChanged_ = false; return v; }
  bool takeMeChanged() { bool v = meChanged_; meChanged_ = false; return v; }
  bool takeMemoryChanged() { bool v = memoryChanged_; memoryChanged_ = false; return v; }

  // --- remembered across restarts: the sticks it knows and their order ---
  void remember(JsonObject out);
  void recall(JsonObjectConst in);

 private:
  void heartbeat(uint32_t now);
  void onHeartbeat(JsonObjectConst m, uint32_t fromIp, uint32_t now);
  void pickLeader(uint32_t now);
  void fixSlot(uint32_t now);
  uint8_t freeSlot() const;
  bool seen(const char* messageId);

  model::Stick* me_ = nullptr;
  model::Scene* scene_ = nullptr;
  SendFn send_ = nullptr;
  CommandFn onCommand_ = nullptr;
  void* ctx_ = nullptr;

  model::Stick peers_[model::MAX_STICKS - 1];
  bool peerSettling_[model::MAX_STICKS - 1] = {};
  int count_ = 0;

  char order_[model::MAX_STICKS][13] = {};
  int orderCount_ = 0;
  uint32_t orderRev_ = 0;

  uint32_t startedAt_ = 0, lastBeat_ = 0, announceAt_ = 0, conflictSince_ = 0;
  int announceLeft_ = 0;
  int32_t offset_ = 0;
  uint32_t clockSetAt_ = 0;
  bool clockSet_ = false, haveBest_ = false;
  int32_t best_ = 0;
  bool leaderIsMe_ = true, hostIsMe_ = true;
  uint32_t hostIp_ = 0;
  char leaderId_[13] = "";

  Left left_[FULL_LIST] = {};
  int leftCount_ = 0;
  void noRoom(JsonObjectConst m, const char* id, uint32_t now);
  bool makeRoom();
  uint32_t beats_ = 0;
  ClockErr clockErr_ = {};

  struct Pending { char text[1000]; uint16_t len; uint32_t at; uint8_t left; };
  Pending pending_[3] = {};
  uint32_t recent_[24] = {};
  int recentAt_ = 0;
  uint32_t sent_ = 0;

  bool rosterChanged_ = false, sceneChanged_ = false, leaderChanged_ = false, meChanged_ = false, memoryChanged_ = false;
};

}  // namespace mesh
