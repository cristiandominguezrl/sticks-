// Runs several sticks against each other on a pretend network (delays up to 25 ms, 5 % of packets
// lost, every stick's own clock starting at a different number) and checks that they end up
// numbered, agreeing on a leader, showing the same scene at the same effect time, and that this
// survives the leader being switched off and coming back.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <queue>
#include <string>
#include <vector>

#include "../../src/mesh.h"

struct Packet { uint32_t at; int to; std::string data; int from; };
struct Later { bool operator()(const Packet& a, const Packet& b) const { return a.at > b.at; } };

struct Node {
  model::Stick me;
  model::Scene scene;
  mesh::Mesh* mesh = nullptr;
  uint32_t bootedAt = 0;      // world time
  uint32_t skew = 0;          // its own clock = world time - bootedAt + skew
  bool on = false;
  int commands = 0, mateCommands = 0;
  uint32_t local(uint32_t world) const { return world - bootedAt + skew; }
};

static std::vector<Node> nodes;
static std::priority_queue<Packet, std::vector<Packet>, Later> net;
static uint32_t world = 0;
static unsigned seed = 12345;
static int rnd(int n) { seed = seed * 1103515245u + 12345u; return (seed >> 16) % n; }
static int failures = 0;

static void check(bool ok, const char* what) {
  printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) failures++;
}

static size_t longestBeat = 0;
static int beats = 0, beatsWithOrder = 0;
static void sendFrom(void* ctx, const char* data, size_t len) {
  int from = (int)(intptr_t)ctx;
  if (!strncmp(data, "{\"t\":\"hb\"", 9)) {
    longestBeat = std::max(longestBeat, len);
    beats++;
    if (strstr(data, "\"orv\"")) beatsWithOrder++;
  }
  for (int to = 0; to < (int)nodes.size(); to++) {
    if (to == from || rnd(100) < 5) continue;
    net.push({world + 1 + rnd(25), to, std::string(data, len), from});
  }
}
static void onCommand(void* ctx, JsonObjectConst, bool mate) { Node& n = nodes[(int)(intptr_t)ctx]; n.commands++; if (mate) n.mateCommands++; }

static void boot(int i, uint8_t slot) {
  Node& n = nodes[i];
  delete n.mesh;
  n.mesh = new mesh::Mesh();
  n.me = model::Stick();
  snprintf(n.me.id, sizeof(n.me.id), "a0b76530c%03x", 0x100 + i * 37);
  n.me.slot = slot;
  n.me.nameFromSlot();
  n.me.leds = 389;
  n.scene = model::Scene();
  n.bootedAt = world;
  n.skew = 1000 + rnd(500000);
  n.on = true;
  n.commands = 0;
  n.mesh->begin(&n.me, &n.scene, sendFrom, onCommand, (void*)(intptr_t)i, n.local(world));
}

static void run(uint32_t ms) {
  uint32_t until = world + ms;
  for (; world < until; world++) {
    while (!net.empty() && net.top().at <= world) {
      Packet p = net.top(); net.pop();
      Node& n = nodes[p.to];
      if (n.on) n.mesh->receive(p.data.data(), p.data.size(), 0x0a000000 + p.from, n.local(world));
    }
    for (auto& n : nodes) if (n.on) { n.me.uptime = (world - n.bootedAt) / 1000; n.mesh->tick(n.local(world)); }
  }
}

static float spreadOfEffectTime() {
  float lo = 1e9f, hi = -1e9f;
  for (auto& n : nodes) if (n.on) { float t = n.mesh->effectTime(n.local(world)); lo = std::min(lo, t); hi = std::max(hi, t); }
  return hi - lo;
}
static bool sameLeader(const char* id) {
  for (auto& n : nodes) if (n.on && strcmp(n.mesh->leaderId(), id)) return false;
  return true;
}
static int withSlot(int slot) { for (int i = 0; i < (int)nodes.size(); i++) if (nodes[i].on && nodes[i].me.slot == slot) return i; return -1; }

static bool sameBits(float a, float b) { return !memcmp(&a, &b, sizeof a); }
static bool allFrozenAt(float t) {
  for (auto& n : nodes) if (n.on && !sameBits(n.mesh->effectTime(n.local(world)), t)) return false;
  return true;
}

// Speed 0 (0.9.13): every effect stands still at one effect time, the same on every stick, and
// carries on from it when the speed goes up again.
static void testSpeedZero() {
  printf("speed 0:\n");
  // the JSON a phone or another stick sends: 0 is a number like any other, not "missing"
  {
    JsonDocument d;
    deserializeJson(d, "{\"speed\":0,\"sc\":{\"spd\":0},\"o\":{\"spd\":0}}");
    JsonObjectConst o = d.as<JsonObjectConst>();
    check(o["speed"].is<float>() && o["speed"].as<float>() == 0.0f, "JSON speed 0 is read as the number 0 (web.cpp set[\"speed\"].is<float>())");
    check((o["sc"]["spd"] | 1.0f) == 0.0f, "scene spd 0 is 0, not the default 1");
    check((o["o"]["spd"] | -1.0f) == 0.0f, "own spd 0 is 0, not \"none\" (-1)");
  }

  // one stick on its own
  {
    model::Stick me; model::Scene sc;
    strcpy(me.id, "a0b76530cfff"); me.slot = 1;
    mesh::Mesh m;
    m.begin(&me, &sc, [](void*, const char*, size_t) {}, [](void*, JsonObjectConst, bool) {}, nullptr, 5000);
    const uint32_t now = 123456;
    m.editScene(now); sc.speed = 0; m.sceneEdited();
    const float t0 = m.effectTime(now);
    check(sameBits(m.effectTime(now + 1000), t0) && sameBits(m.effectTime(now + 60000), t0),
          "at speed 0 effect time is the same at now, now + 1 s and now + 60 s");
    m.editScene(now + 60000); sc.speed = 1.5f; m.sceneEdited();
    check(sameBits(m.effectTime(now + 60000), t0), "raising the speed carries on from the frozen effect time");
    check(std::fabs(m.effectTime(now + 62000) - (t0 + 3.0f)) < 1e-3f, "and then runs at the new speed");
  }

  // six sticks: stop the effect on one, the others take it with tAt as it was
  int editorAt = withSlot(4);
  Node& ed = nodes[editorAt];
  ed.mesh->editScene(ed.local(world));
  ed.scene.speed = 0;
  ed.mesh->sceneEdited();
  const float sent = ed.mesh->effectTime(ed.local(world));
  run(400);
  bool took = true;
  for (auto& n : nodes) took = took && n.scene.speed == 0.0f && sameBits(n.scene.tAt, ed.scene.tAt) && n.scene.cAt == ed.scene.cAt;
  check(took, "speed 0 reaches every stick with tAt and cAt bit for bit");
  // The heartbeat carries tAt as JSON text with fewer digits than a float holds. When another stick
  // repeats the scene at the same rev, the editor can take that rounded value back (the lower id
  // wins a tie), so the frozen time may move by a rounding step once, the same on every stick. It is
  // the value every stick then holds that has to stay put.
  const float frozen = ed.mesh->effectTime(ed.local(world));
  check(std::fabs(frozen - sent) <= 1e-5f * std::fabs(sent) + 1e-6f, "the frozen time differs from the one sent by at most a rounding step");
  check(allFrozenAt(frozen), "every stick shows the same frozen effect time");
  run(60000);
  check(allFrozenAt(frozen), "a minute later it is still the same on every stick");

  // the leader leaves, and comes back after a restart
  int lead = -1;
  for (int i = 0; i < (int)nodes.size(); i++) if (nodes[i].on && nodes[i].mesh->isLeader()) lead = i;
  nodes[lead].on = false;
  run(9000);
  check(allFrozenAt(frozen), "the frozen picture is unchanged under a new leader");
  boot(lead, nodes[lead].me.slot ? nodes[lead].me.slot : 1);
  run(8000);
  check(allFrozenAt(frozen), "and unchanged when the old leader comes back");

  // a stick's own speed of 0 is its own setting, not "follows the scene"
  Node& own = nodes[withSlot(2)];
  own.me.own.speed = 0;
  own.mesh->announce();
  run(1500);
  bool seenOwn = true;
  for (auto& n : nodes) {
    if (&n == &own || !n.on) continue;
    model::Stick* p = n.mesh->find(own.me.id);
    seenOwn = seenOwn && p && p->own.speed == 0.0f && p->own.any();
  }
  check(seenOwn, "a stick's own speed 0 reaches the others as 0 (own.any() is true)");
  own.me.own.speed = -1;
  own.mesh->announce();

  // where a stick's lights are (the app's Align screen): its own sizes reach the others, and a
  // stick that has none set is the usual for its LEDs on every stick
  own.me.firstMm = -40; own.me.litMm = 1190;
  own.mesh->announce();
  run(1500);
  bool sized = true, usual = true;
  for (auto& n : nodes) {
    if (&n == &own || !n.on) continue;
    model::Stick* p = n.mesh->find(own.me.id);
    sized = sized && p && p->body().set && p->body().firstMm == -40 && p->body().litMm == 1190;
    model::Stick* q = own.mesh->find(n.me.id);
    usual = usual && q && !q->body().set && q->body().litMm == model::usualBody(389).litMm && q->body().firstMm == model::usualBody(389).firstMm;
  }
  check(sized, "a stick's own sizes (first light, lit length) reach the others");
  check(usual, "a stick with no sizes set is the usual for its LEDs");
  own.me.firstMm = 0; own.me.litMm = 0;
  own.mesh->announce();
  run(1500);
  bool cleared = true;
  for (auto& n : nodes) { if (&n == &own || !n.on) continue; model::Stick* p = n.mesh->find(own.me.id); cleared = cleared && p && !p->body().set; }
  check(cleared, "and going back to the usual reaches them too");

  // the speed goes up again on another stick: everyone carries on from the frozen time
  Node& up = nodes[withSlot(6)];
  up.mesh->editScene(up.local(world));
  up.scene.speed = 1.0f;
  up.mesh->sceneEdited();
  run(2000);
  float lo = 1e9f, hi = -1e9f;
  for (auto& n : nodes) if (n.on) { float t = n.mesh->effectTime(n.local(world)); lo = std::min(lo, t); hi = std::max(hi, t); }
  check(std::fabs(lo - (frozen + 2.0f)) < 0.05f && hi - lo < 0.03f, "raising the speed carries on from the frozen time on every stick");
  printf("      frozen at %.4f s, 2 s after speed 1: %.4f .. %.4f\n", (double)frozen, (double)lo, (double)hi);
}

// Groups (AIL-216): two groups on one network keep their own scene, leader and clock.
static bool inGroup(const Node& n, const char* g) { return n.on && !strcmp(n.me.group, g); }
static float spreadIn(const char* g) {
  float lo = 1e9f, hi = -1e9f;
  for (auto& n : nodes) if (inGroup(n, g)) { float t = n.mesh->effectTime(n.local(world)); lo = std::min(lo, t); hi = std::max(hi, t); }
  return hi - lo;
}
static bool allShow(const char* g, const char* effect) {
  for (auto& n : nodes) if (inGroup(n, g) && strcmp(n.scene.effect, effect)) return false;
  return true;
}
static void editOn(Node& n, const char* effect, float speed) {
  n.mesh->editScene(n.local(world));
  strcpy(n.scene.effect, effect);
  n.scene.speed = speed;
  n.mesh->sceneEdited();
}

static void testGroups() {
  printf("groups:\n");
  // stick 6 goes into a new group "Home"; 1 to 5 stay in "main", called the lab here
  Node& home = nodes[withSlot(6)];
  editOn(home, "candle", 1.0f);           // what it showed before the move, still in the lab
  run(500);
  home.mesh->joinGroup("a1b2c3", "Home", 1, home.local(world));
  run(6000);
  check(home.mesh->isLeader() && !strcmp(home.mesh->leaderId(), home.me.id), "a stick alone in a new group leads it");
  check(!strcmp(home.scene.effect, "candle"), "and keeps showing what it showed");
  bool labLeader = true;
  for (auto& n : nodes) if (inGroup(n, "main")) labLeader = labLeader && !strcmp(n.mesh->leaderId(), nodes[withSlot(1)].me.id);
  check(labLeader, "the lab keeps stick 1 as its leader");
  int hosts = 0;
  for (auto& n : nodes) if (n.on && n.mesh->isHost()) hosts++;
  check(hosts == 1 && nodes[withSlot(1)].mesh->isHost(), "one stick on the whole network is the host (sticks.local)");
  model::Stick* seen = nodes[withSlot(2)].mesh->find(home.me.id);
  check(seen && !strcmp(seen->group, "a1b2c3") && !strcmp(seen->groupName, "Home"), "the lab sticks list the home stick with its group");
  model::Stick* line[model::MAX_STICKS];
  check(nodes[withSlot(2)].mesh->line(line, model::MAX_STICKS) == 5 && nodes[withSlot(2)].mesh->all(line, model::MAX_STICKS) == 6,
        "but leave it out of their line");

  // the home stick gets a slow look; the lab changes effect and speed again and again
  editOn(home, "harvest", 0.5f);
  run(500);
  float homeBefore = home.mesh->effectTime(home.local(world));
  const char* labLooks[] = {"comet", "rainbow", "sparkle", "comet"};
  int crosstalk = 0;
  for (int minute = 0; minute < 30; minute++) {
    if (minute % 5 == 0) editOn(nodes[withSlot(1 + minute / 5 % 5)], labLooks[minute / 5 % 4], 1.0f + (minute % 3) * 0.5f);
    run(60000);
    if (strcmp(home.scene.effect, "harvest") || home.scene.speed != 0.5f) crosstalk++;
    if (!allShow("main", nodes[withSlot(1)].scene.effect)) crosstalk++;
  }
  float homeAfter = home.mesh->effectTime(home.local(world));
  check(crosstalk == 0, "30 minutes of lab changes: home keeps its look, the lab agrees on its own");
  check(std::fabs((homeAfter - homeBefore) - 30 * 60 * 0.5f) < 0.5f, "home's effect time ran on smoothly at its own speed");
  check(spreadIn("main") < 0.03f, "the lab sticks stay in step with each other");
  printf("      lab spread %.1f ms after 30 min\n", spreadIn("main") * 1000);

  // a group command from the lab does not reach home, a command for one stick does
  for (auto& n : nodes) { n.commands = 0; n.mateCommands = 0; }
  JsonDocument cue; cue["t"] = "cue"; cue["kind"] = "run";
  Node& sender = nodes[withSlot(3)];
  sender.mesh->sendCommand(cue.as<JsonObjectConst>(), sender.local(world));
  run(300);
  check(home.commands == 1 && home.mateCommands == 0, "a lab command reaches home marked as from another group (web.cpp drops group-wide ones)");
  check(nodes[withSlot(2)].mateCommands == 1, "and reaches the lab marked as from its own group");

  // a second stick joins home; then home's leader is unplugged
  Node& second = nodes[withSlot(5)];
  second.mesh->joinGroup("a1b2c3", "Home", 1, second.local(world));
  run(8000);
  check(!strcmp(second.scene.effect, "harvest") && second.scene.speed == 0.5f, "a stick moved into home takes home's look");
  check(spreadIn("a1b2c3") < 0.03f, "and home's clock");
  check(!strcmp(home.mesh->leaderId(), second.me.id) && second.mesh->isLeader(), "home's leader is now its lowest number, stick 5");
  check(!strcmp(home.me.groupName, "Home"), "the group name is kept");
  second.mesh->renameGroup("Living room", home.me.groupNameRev + 1);
  run(1500);
  bool renamed = !strcmp(home.me.groupName, "Living room");
  model::Stick* fromLab = nodes[withSlot(1)].mesh->find(home.me.id);
  check(renamed && fromLab && !strcmp(fromLab->groupName, "Living room") && !strcmp(home.me.group, "a1b2c3"),
        "renaming home reaches its sticks and the lab's list; the id stays");
  check(!strcmp(nodes[withSlot(1)].me.groupName, "Sticks"), "the lab's own name is untouched");
  float before = home.mesh->effectTime(home.local(world));
  second.on = false;
  run(9000);
  check(!strcmp(home.me.group, "a1b2c3") && !strcmp(home.scene.effect, "harvest"), "home's leader unplugged: the group id and look stay");
  check(home.mesh->isLeader(), "the other home stick leads");
  check(std::fabs((home.mesh->effectTime(home.local(world)) - before) - 9 * 0.5f) < 0.1f, "with no jump");

  // a lab stick is lent to home: it says where it came from, and every stick lists that
  Node& lent = nodes[withSlot(4)];
  lent.mesh->setFrom("main", "Sticks");
  lent.mesh->joinGroup("a1b2c3", "Living room", home.me.groupNameRev, lent.local(world));
  run(8000);
  model::Stick* inLab = nodes[withSlot(1)].mesh->find(lent.me.id);
  model::Stick* inHome = home.mesh->find(lent.me.id);
  check(inLab && inHome && !strcmp(inLab->from, "main") && !strcmp(inHome->from, "main") && !strcmp(inHome->fromName, "Sticks"),
        "a lent stick tells every stick, in both groups, which group it came from");
  JsonDocument kept;
  nodes[withSlot(1)].mesh->remember(kept.to<JsonObject>());
  bool written = false;
  for (JsonObjectConst o : kept["known"].as<JsonArrayConst>()) if (!strcmp(o["id"] | "", lent.me.id)) written = !strcmp(o["fg"] | "", "main");
  check(written, "and the other sticks keep that over a restart");
  lent.mesh->setFrom("", "");
  lent.mesh->joinGroup("main", "Sticks", 0, lent.local(world));
  run(8000);
  check(!strcmp(lent.me.group, "main") && !lent.me.from[0] && inLab && !inLab->from[0] && !strcmp(inLab->group, "main"),
        "sent back: it is in its old group and no longer on loan");
}

// 32 sticks on one network, the most there may be (AIL-232), then two more than that.
static bool listed(Node& n, const char* id) { return n.mesh->find(id) != nullptr; }
static bool leftOut(Node& n, const char* id, const char* name) {
  const mesh::Mesh::Left* l;
  int k = n.mesh->full(&l);
  for (int i = 0; i < k; i++) if (!strcmp(l[i].id, id) && !strcmp(l[i].name, name)) return true;
  return false;
}
static void testMany() {
  printf("32 sticks:\n");
  for (auto& n : nodes) delete n.mesh;
  nodes.clear();
  while (!net.empty()) net.pop();
  const int M = model::MAX_STICKS;
  nodes.resize(M + 2);
  for (auto& n : nodes) n.on = false;
  for (int i = 0; i < M; i++) { run(rnd(300)); boot(i, 0); }
  run(60000);
  std::vector<int> slots;
  for (int i = 0; i < M; i++) slots.push_back(nodes[i].me.slot);
  std::sort(slots.begin(), slots.end());
  bool numbered = true;
  for (int i = 0; i < M; i++) numbered = numbered && slots[i] == i + 1;
  check(numbered, "32 new sticks number themselves 1 to 32");
  int first = withSlot(1);
  check(first >= 0 && sameLeader(nodes[first].me.id), "all agree the leader is stick 1");
  bool everyone = true;
  for (int i = 0; i < M; i++) everyone = everyone && nodes[i].mesh->peerCount() == M - 1 && nodes[i].mesh->lit() == M;
  check(everyone, "every stick lists the other 31, all lit");
  check(spreadOfEffectTime() < 0.03f, "effect time agrees within 30 ms");
  printf("      spread %.1f ms\n", spreadOfEffectTime() * 1000);

  // the owner sets the order of all 32
  Node& sorter = nodes[withSlot(7)];
  const char* ids[M];
  for (int i = 0; i < M; i++) ids[i] = nodes[M - 1 - i].me.id;
  sorter.mesh->setOrder(ids, M);
  run(3000);
  bool ordered = true;
  for (int k = 0; k < M; k++) {
    model::Stick* line[model::MAX_STICKS];
    int got = nodes[k].mesh->line(line, model::MAX_STICKS);
    ordered = ordered && got == M;
    for (int i = 0; i < M && ordered; i++) ordered = !strcmp(line[i]->id, ids[i]);
  }
  check(ordered, "an order of 32 reaches every stick");
  longestBeat = 0; beats = beatsWithOrder = 0;
  run(10000);
  check(longestBeat < mesh::HEARTBEAT_MAX, "the longest heartbeat fits HEARTBEAT_MAX (one Wi-Fi frame)");
  printf("      longest heartbeat %zu bytes, %d of %d heartbeats carry the order\n", longestBeat, beatsWithOrder, beats);

  // the leader restarts: it takes the order of 32 back from the others while it listens
  boot(first, 1);
  run(8000);
  model::Stick* line[model::MAX_STICKS];
  int got = nodes[first].mesh->line(line, model::MAX_STICKS);
  check(got == M && !strcmp(line[0]->id, ids[0]) && !strcmp(line[M - 1]->id, ids[M - 1]) && sameLeader(nodes[first].me.id),
        "the leader restarts, takes the order back and leads again");

  // what it would remember: every stick it knows, saved as one text (state.cpp, "mesh")
  {
    JsonDocument d;
    nodes[first].mesh->remember(d.to<JsonObject>());
    size_t plain = measureJson(d);
    for (int i = 0; i < nodes[first].mesh->peerCount(); i++) {
      model::Stick& p = nodes[first].mesh->peer(i);
      model::copyText(p.name, sizeof(p.name), "Twenty characters!!!");
      model::copyText(p.groupName, sizeof(p.groupName), "Twenty characters!!!");
      model::copyText(p.group, sizeof(p.group), "abcdefgh");
    }
    JsonDocument w;
    nodes[first].mesh->remember(w.to<JsonObject>());
    size_t worst = measureJson(w);
    check(worst < 3900, "what a stick remembers of 31 others fits a saved text (NVS holds up to 4000 bytes)");
    printf("      remembered: %zu bytes as named today, %zu with every name 20 characters\n", plain, worst);
    nodes[first].mesh->recall(d.as<JsonObjectConst>());
  }
  run(3000);

  // two more are switched on: no room on the others, which name them for the app
  boot(M, 0); boot(M + 1, 0);
  model::copyText(nodes[M].me.name, sizeof(nodes[M].me.name), "Porch");
  model::copyText(nodes[M + 1].me.name, sizeof(nodes[M + 1].me.name), "Kitchen");
  run(8000);
  bool named = true, unlisted = true;
  for (int k = 0; k < M; k++) {
    named = named && leftOut(nodes[k], nodes[M].me.id, "Porch") && leftOut(nodes[k], nodes[M + 1].me.id, "Kitchen");
    unlisted = unlisted && !listed(nodes[k], nodes[M].me.id) && !listed(nodes[k], nodes[M + 1].me.id);
  }
  check(unlisted && named, "a 33rd and 34th stick are left out, and every stick names them");
  bool calm = sameLeader(nodes[first].me.id);
  for (int k = 0; k < M; k++) calm = calm && nodes[k].mesh->peerCount() == M - 1;
  check(calm, "the 32 keep their list and their leader");

  // one of the 32 is switched off: one of the two waiting takes its place
  int gone = withSlot(20);
  nodes[gone].on = false;
  run(10000);
  int in = 0;
  const mesh::Mesh::Left* l;
  bool roomTaken = true;
  for (int k = 0; k < M; k++) {
    if (k == gone) continue;
    int now = listed(nodes[k], nodes[M].me.id) + listed(nodes[k], nodes[M + 1].me.id);
    in = std::max(in, now);
    roomTaken = roomTaken && now == 1 && nodes[k].mesh->full(&l) == 1;
  }
  check(roomTaken, "a stick switched off for good makes room: one of the two joins, the other is still named");

  // the other one goes away too: after a while it is no longer named
  nodes[M].on = false; nodes[M + 1].on = false;
  run(10000);
  bool cleared = true;
  for (int k = 0; k < M; k++) if (k != gone) cleared = cleared && nodes[k].mesh->full(&l) == 0;
  check(cleared, "a left-out stick that is switched off is no longer named");
}

// Adaptive effects use a filtered line. Scores, pads and desk control still use
// the original line. Drive the real heartbeat path, including lost packets.
static void testEffectLine() {
  printf("adaptive effects:\n");
  for (auto& n : nodes) delete n.mesh;
  nodes.clear();
  while (!net.empty()) net.pop();
  nodes.resize(6);
  for (int i = 0; i < 6; i++) boot(i, i + 1);
  run(10000);
  Node& lead = nodes[0];
  Node& solo = nodes[1];
  Node& drop = nodes[2];
  Node& quiet = nodes[3];
  Node& other = nodes[5];
  other.mesh->joinGroup("home", "Home", 1, other.local(world));
  editOn(lead, "relay", 1.0f);
  const char* ids[] = {nodes[4].me.id, solo.me.id, drop.me.id, quiet.me.id, lead.me.id};
  lead.mesh->setOrder(ids, 5);
  run(6000);

  // Every participant must compute its own rank from the same active line.
  auto line = [](std::initializer_list<int> order) {
    int rank = 0;
    for (int i : order) {
      int count = 0;
      float position = -1;
      nodes[i].mesh->effectLine(count, position);
      const float expected = order.size() == 1 ? 0.5f : (float)rank / (float)(order.size() - 1);
      if (count != (int)order.size() || !std::isfinite(position) || std::fabs(position - expected) > 1e-6f) return false;
      rank++;
    }
    return true;
  };
  auto power = [](Node& n, bool on) {
    n.mesh->editScene(n.local(world));
    n.scene.on = on;
    n.scene.powerRev = n.scene.rev + 1;
    n.me.own.awake = false;
    n.mesh->sceneEdited();
  };
  check(lead.mesh->anyAwake() && line({4, 1, 2, 3, 0}) && line({5}), "each powered group uses its own physical order");
  other.me.own.off = true;
  check(!other.mesh->anyAwake() && lead.mesh->anyAwake(), "no listening for a group with every member individually off");
  other.me.own.off = false;
  strcpy(solo.me.own.effect, "relay");
  solo.mesh->announce();
  quiet.me.own.off = true;
  quiet.mesh->announce();
  run(3000);
  check(allShow("main", "relay") && line({1}) && line({4, 2, 0}) && line({3}),
        "same-ID solo plays alone, group skips it and the individually dark stick");
  check(solo.mesh->lit() == 5 && solo.mesh->place() == 0.25f && quiet.mesh->place() == 0.75f,
        "scores and pads retain the unfiltered online positions");
  drop.on = false;
  run(9000);
  check(line({4, 0}) && line({1}) && lead.mesh->lit() == 4, "dropout closes the gap in the active line");
  boot(2, 3);
  run(8000);
  check(line({4, 2, 0}) && line({1}) && lead.mesh->lit() == 5, "rejoin restores the missing role in owner order");
  strcpy(drop.me.own.effect, "relay");
  drop.mesh->announce();
  run(3000);
  check(line({1, 2}) && line({4, 0}), "matching explicit selections form a separate pair");
  strcpy(drop.me.own.effect, "confetti");
  drop.mesh->announce();
  run(3000);
  check(line({1}) && line({2}) && line({4, 0}), "different individual effects have independent layouts");

  power(lead, false);
  power(other, false);
  run(3000);
  other.me.own.awake = true;
  other.mesh->announce();
  run(3000);
  check(other.mesh->anyAwake() && !lead.mesh->anyAwake() && !solo.mesh->anyAwake(),
        "a single wake in Home leaves the sleeping group's audio leader idle");
  drop.me.own.awake = true;
  drop.mesh->announce();
  run(3000);
  check(!lead.scene.on && !drop.scene.on && lead.mesh->anyAwake() && drop.mesh->anyAwake() &&
        line({2}) && line({0}), "one wake is heard by its leader without turning on the group");
  nodes[4].me.own.awake = true;
  nodes[4].mesh->announce();
  run(3000);
  check(line({4}) && line({0}) && line({2}), "a wake without an effect override skips sleeping peers");
  nodes[4].me.own.off = true;
  nodes[4].me.own.awake = false;
  nodes[4].mesh->announce();
  drop.on = false;
  run(9000);
  check(!lead.mesh->anyAwake(), "a lost peer's last wake cannot keep audio running");
  drop.on = true;
  run(5000);
  check(lead.mesh->anyAwake() && line({2}), "a still-awake peer is heard after reconnecting");
  editOn(lead, "rain", 1.0f);
  run(3000);
  check(drop.me.own.awake && !drop.scene.on, "an unrelated scene edit preserves a temporary wake");
  power(lead, false);
  run(4000);
  check(!drop.me.own.awake && !lead.mesh->anyAwake() && other.mesh->anyAwake(),
        "repeating group Off cancels a temporary wake even when the group was already off");
  other.mesh->joinGroup("main", "Sticks", 0, other.local(world));
  run(6000);
  check(!other.me.own.awake && !lead.mesh->anyAwake(), "a change of group clears the temporary wake");
  for (auto& n : nodes) delete n.mesh;
  nodes.clear();
}

int main() {
  const int N = 6;
  nodes.resize(N);

  // six new sticks are plugged in within three seconds of each other
  for (int i = 0; i < N; i++) { run(rnd(600)); boot(i, 0); }
  run(20000);
  std::vector<int> slots;
  for (auto& n : nodes) slots.push_back(n.me.slot);
  std::sort(slots.begin(), slots.end());
  bool numbered = true;
  for (int i = 0; i < N; i++) numbered = numbered && slots[i] == i + 1;
  check(numbered, "six new sticks number themselves 1 to 6");
  int first = withSlot(1);
  check(first >= 0 && sameLeader(nodes[first].me.id), "all agree the leader is stick 1");
  check(spreadOfEffectTime() < 0.03f, "effect time agrees within 30 ms");
  printf("      spread %.1f ms\n", spreadOfEffectTime() * 1000);

  // someone changes the effect and the speed on stick 3
  Node& editor = nodes[withSlot(3)];
  editor.mesh->editScene(editor.local(world));
  strcpy(editor.scene.effect, "comet");
  editor.scene.speed = 2.0f;
  editor.mesh->sceneEdited();
  run(300);
  bool same = true;
  for (auto& n : nodes) same = same && !strcmp(n.scene.effect, "comet") && n.scene.speed == 2.0f && n.scene.rev == editor.scene.rev;
  check(same, "a change on one stick reaches the others within 0.3 s");
  check(spreadOfEffectTime() < 0.06f, "effect time still agrees after a speed change");

  // a command for the others arrives exactly once on each
  JsonDocument cmd; cmd["t"] = "identify"; cmd["id"] = "x";
  for (auto& n : nodes) n.commands = 0;
  nodes[withSlot(2)].mesh->sendCommand(cmd.as<JsonObjectConst>(), nodes[withSlot(2)].local(world));
  run(300);
  bool once = true;
  for (int i = 0; i < N; i++) once = once && nodes[i].commands == (i == withSlot(2) ? 0 : 1);
  check(once, "a command reaches every other stick exactly once");

  // the owner sets the order of the line on stick 4
  Node& sorter = nodes[withSlot(4)];
  const char* ids[N];
  for (int i = 0; i < N; i++) ids[i] = nodes[N - 1 - i].me.id;
  sorter.mesh->setOrder(ids, N);
  run(1500);
  bool ordered = true;
  for (auto& n : nodes) {
    model::Stick* line[model::MAX_STICKS];
    int k = n.mesh->line(line, model::MAX_STICKS);
    ordered = ordered && k == N;
    for (int i = 0; i < N && ordered; i++) ordered = !strcmp(line[i]->id, ids[i]);
  }
  check(ordered, "the order of the line is the same on every stick");

  // the leader is switched off
  int watcher = withSlot(5);
  float before = nodes[watcher].mesh->effectTime(nodes[watcher].local(world));
  nodes[first].on = false;
  run(9000);   // longer than OFFLINE_AFTER_MS
  int second = withSlot(2);
  check(sameLeader(nodes[second].me.id), "with stick 1 off, all agree the leader is stick 2");
  float after = nodes[watcher].mesh->effectTime(nodes[watcher].local(world));
  check(std::fabs((after - before) - 9.0f * 2.0f) < 0.1f, "the effect did not jump when the leader left");
  check(spreadOfEffectTime() < 0.03f, "effect time agrees under the new leader");

  // it is switched on again: it restarted, so its clock and scene are stale
  before = nodes[watcher].mesh->effectTime(nodes[watcher].local(world));
  boot(first, 1);
  run(8000);
  check(sameLeader(nodes[first].me.id), "stick 1 comes back and leads again");
  check(!strcmp(nodes[first].scene.effect, "comet"), "the returning stick took the scene the others were showing");
  after = nodes[watcher].mesh->effectTime(nodes[watcher].local(world));
  check(std::fabs((after - before) - 8.0f * 2.0f) < 0.1f, "the effect did not jump when the leader came back");
  check(spreadOfEffectTime() < 0.03f, "effect time agrees after the leader came back");
  printf("      spread %.1f ms\n", spreadOfEffectTime() * 1000);

  // two sticks that were given the same number sort it out
  nodes[withSlot(6)].me.slot = 3;
  run(8000);
  slots.clear();
  for (auto& n : nodes) slots.push_back(n.me.slot);
  std::sort(slots.begin(), slots.end());
  bool unique = std::adjacent_find(slots.begin(), slots.end()) == slots.end();
  check(unique, "two sticks with the same number end up with different ones");

  testSpeedZero();
  // stick 2 is put in Desk mode, Extended, universe 4, address 101, and is holding a look
  {
    Node& patched = nodes[withSlot(2)];
    patched.me.deskMode = dmxp::DESK;
    patched.me.dmxMode = dmxp::EXTENDED;
    patched.me.dmxUniverse = 4;
    patched.me.dmxAddress = 101;
    patched.me.deskState = 3;
    run(2500);
    bool heard = true;
    for (auto& n : nodes) {
      if (&n == &patched) continue;
      model::Stick* p = n.mesh->find(patched.me.id);
      heard = heard && p && p->deskMode == dmxp::DESK && p->dmxMode == dmxp::EXTENDED && p->dmxUniverse == 4 && p->dmxStart() == 101 && p->deskState == 3;
    }
    check(heard, "the others hear a stick's desk setting, mode, universe, start address and desk state");
    Node& other = nodes[withSlot(5)];
    model::Stick* five = nodes[withSlot(1)].mesh->find(other.me.id);
    check(five && five->deskMode == dmxp::OFF && five->dmxUniverse == 1 && five->dmxStart() == 65, "a stick left on the defaults is heard as Off, universe 1, address (number - 1) * 16 + 1");
    patched.me.deskMode = dmxp::OFF; patched.me.dmxMode = dmxp::STANDARD; patched.me.dmxUniverse = 1; patched.me.dmxAddress = 0; patched.me.deskState = 0;
    run(2500);
  }


  // stick 5 is switched off on its own (Solo on another stick); the others hear it, then hear it come back
  Node& quiet = nodes[withSlot(5)];
  quiet.me.own.off = true;
  quiet.mesh->announce();
  run(3000);
  auto seenOff = [&](bool want) {
    for (auto& n : nodes) {
      if (&n == &quiet) continue;
      model::Stick* s = n.mesh->find(quiet.me.id);
      if (!s || s->own.off != want) return false;
    }
    return true;
  };
  check(seenOff(true), "a stick switched off on its own is seen as off by the others");
  quiet.me.own.off = false;
  quiet.mesh->announce();
  run(3000);
  check(seenOff(false), "and as on again when it comes back on");

  testGroups();
  testMany();
  testEffectLine();

  printf("%s\n", failures ? "FAILED" : "PASSED");
  return failures ? 1 : 0;
}
