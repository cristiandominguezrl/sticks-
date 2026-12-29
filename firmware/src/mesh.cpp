#include "mesh.h"

namespace mesh {

using model::Stick;
using model::copyText;

static uint32_t hashText(const char* s) {
  uint32_t h = 2166136261u;
  while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; }
  return h ? h : 1;
}

void Mesh::begin(Stick* me, model::Scene* scene, SendFn send, CommandFn onCommand, void* ctx, uint32_t now) {
  me_ = me; scene_ = scene; send_ = send; onCommand_ = onCommand; ctx_ = ctx;
  startedAt_ = now;
  lastBeat_ = now - HEARTBEAT_MS;
  copyText(leaderId_, sizeof(leaderId_), me->id);
}

// ---------- the clock and effect time ----------

float Mesh::effectTime(uint32_t now) const {
  // signed difference: the clock may be set back a little when a better reading arrives
  int32_t elapsed = (int32_t)(clock(now) - scene_->cAt);
  return scene_->tAt + elapsed / 1000.0f * scene_->speed;
}

void Mesh::editScene(uint32_t now) {
  scene_->tAt = effectTime(now);
  scene_->cAt = clock(now);
}

void Mesh::sceneEdited() {
  scene_->rev++;
  announce();
}

// ---------- who is there ----------

Stick* Mesh::find(const char* id) {
  if (!id) return nullptr;
  if (!strcmp(id, me_->id)) return me_;
  for (int i = 0; i < count_; i++) if (!strcmp(peers_[i].id, id)) return &peers_[i];
  return nullptr;
}

// Left to right: the order the owner set, then any stick not in it yet, by number. Only this
// stick's group stands in its line.
int Mesh::line(Stick** out, int max) {
  int n = 0;
  for (int i = 0; i < orderCount_ && n < max; i++) if (Stick* s = find(order_[i])) if (mate(*s)) out[n++] = s;
  int ordered = n;
  for (int k = -1; k < count_ && n < max; k++) {
    Stick* s = k < 0 ? me_ : &peers_[k];
    if (!mate(*s)) continue;
    bool in = false;
    for (int i = 0; i < ordered; i++) in = in || out[i] == s;
    if (in) continue;
    // insert by number among the ones that are not in the owner's order
    int at = n;
    while (at > ordered && (out[at - 1]->slot ? out[at - 1]->slot : 255) > (s->slot ? s->slot : 255)) { out[at] = out[at - 1]; at--; }
    out[at] = s; n++;
  }
  return n;
}

int Mesh::all(Stick** out, int max) {
  int n = line(out, max), mine = n;
  for (int i = 0; i < count_ && n < max; i++) {
    Stick* s = &peers_[i];
    if (mate(*s)) continue;
    int at = n;
    auto before = [](const Stick* a, const Stick* b) {
      int g = strcmp(a->group, b->group);
      return g ? g < 0 : (a->slot ? a->slot : 255) < (b->slot ? b->slot : 255);
    };
    while (at > mine && before(s, out[at - 1])) { out[at] = out[at - 1]; at--; }
    out[at] = s; n++;
  }
  return n;
}

// Preserve the original full line for scores, cues, games, pads and desk control.
// An individual override gets a separate composition even if it matches the group ID.
void Mesh::effectLine(int& count, float& fraction) {
  Stick* ordered[model::MAX_STICKS];
  const int total = line(ordered, model::MAX_STICKS);
  count = 0;
  int rank = -1;
  for (int i=0; i<total; ++i) {
    const Stick& s = *ordered[i];
    if (&s != me_ && !s.online) continue;
    if (s.own.off || (!scene_->on && !s.own.awake)) continue;
    if (strcmp(s.own.effect, me_->own.effect)) continue;
    if (&s == me_) rank = count;
    ++count;
  }
  if (rank < 0) count = 1;
  fraction = count > 1 ? (float)rank / (count - 1) : 0.5f;
}

bool Mesh::anyAwake() const {
  if (!me_->own.off && (scene_->on || me_->own.awake)) return true;
  for (int i=0; i<count_; ++i)
    if (peers_[i].online && mate(peers_[i]) && !peers_[i].own.off &&
        (scene_->on || peers_[i].own.awake)) return true;
  return false;
}

float Mesh::place() const {
  Stick* all[model::MAX_STICKS];
  int n = const_cast<Mesh*>(this)->line(all, model::MAX_STICKS);
  int lit = 0, mine = 0;
  for (int i = 0; i < n; i++) {
    if (all[i] != me_ && !all[i]->online) continue;
    if (all[i] == me_) mine = lit;
    lit++;
  }
  return lit > 1 ? (float)mine / (lit - 1) : 0.5f;
}

int Mesh::lit() const {
  int n = 1;
  for (int i = 0; i < count_; i++) if (peers_[i].online && mate(peers_[i])) n++;
  return n;
}

void Mesh::setOrder(const char* const* ids, int n) {
  orderCount_ = 0;
  for (int i = 0; i < n && orderCount_ < model::MAX_STICKS; i++) copyText(order_[orderCount_++], 13, ids[i]);
  orderRev_++;
  rosterChanged_ = memoryChanged_ = true;
  announce();
}

void Mesh::forget(const char* id) {
  for (int i = 0; i < count_; i++) {
    if (strcmp(peers_[i].id, id) || peers_[i].online) continue;
    for (int j = i; j < count_ - 1; j++) { peers_[j] = peers_[j + 1]; peerSettling_[j] = peerSettling_[j + 1]; }
    count_--;
    rosterChanged_ = memoryChanged_ = true;
    return;
  }
}

uint8_t Mesh::freeSlot() const {
  for (uint8_t n = 1; n < 100; n++) {
    bool taken = false;
    for (int i = 0; i < count_; i++) taken = taken || peers_[i].slot == n;
    if (!taken) return n;
  }
  return 99;
}

// The leader is the lit stick with the lowest number in this group. A stick that has only just
// started does not lead yet: it first takes the scene and the clock from the ones already running.
// The host is picked the same way from every group.
void Mesh::pickLeader(uint32_t now) {
  const Stick* best = nullptr;
  const Stick* host = nullptr;
  bool bestSettling = true, hostSettling = true;
  auto better = [](const Stick* s, bool st, const Stick* than, bool thanSt) {
    int a = s->slot ? s->slot : 200, b = than->slot ? than->slot : 200;
    return st != thanSt ? !st : (a != b ? a < b : strcmp(s->id, than->id) < 0);
  };
  for (int k = -1; k < count_; k++) {
    const Stick* s = k < 0 ? me_ : &peers_[k];
    if (k >= 0 && !s->online) continue;
    bool st = k < 0 ? settling(now) : peerSettling_[k];
    if (!host || better(s, st, host, hostSettling)) { host = s; hostSettling = st; }
    if (!mate(*s)) continue;
    if (!best || better(s, st, best, bestSettling)) { best = s; bestSettling = st; }
  }
  hostIsMe_ = host == me_;
  hostIp_ = host == me_ ? 0 : host->ip;
  if (strcmp(best->id, leaderId_)) {
    copyText(leaderId_, sizeof(leaderId_), best->id);
    leaderChanged_ = true;
    clockSet_ = false;            // take the new leader's next reading as it comes
  }
  leaderIsMe_ = best == me_;
}

// A new stick takes the lowest free number. Two sticks with the same number: the one with the
// higher id moves, once the clash has lasted long enough not to be a swap in progress.
void Mesh::fixSlot(uint32_t now) {
  if (settling(now)) return;
  if (me_->slot == 0) {
    // one at a time, lowest id first, so several new sticks do not all take the same number
    for (int i = 0; i < count_; i++) if (peers_[i].online && peers_[i].slot == 0 && strcmp(peers_[i].id, me_->id) < 0) return;
    bool wasDefault = me_->defaultName();
    me_->slot = freeSlot();
    if (wasDefault) me_->nameFromSlot();
    meChanged_ = rosterChanged_ = true;
    announce();
    return;
  }
  bool clash = false;
  for (int i = 0; i < count_; i++) clash = clash || (peers_[i].online && peers_[i].slot == me_->slot && strcmp(peers_[i].id, me_->id) < 0);
  if (!clash) { conflictSince_ = 0; return; }
  if (!conflictSince_) { conflictSince_ = now | 1; return; }
  if (now - conflictSince_ < SLOT_CONFLICT_MS) return;
  bool wasDefault = me_->defaultName();
  me_->slot = freeSlot();
  if (wasDefault) me_->nameFromSlot();
  conflictSince_ = 0;
  meChanged_ = rosterChanged_ = true;
  announce();
}

// ---------- groups ----------

void Mesh::joinGroup(const char* id, const char* name, uint32_t nameRev, uint32_t now) {
  if (!model::validGroupId(id)) return;
  bool moved = strcmp(id, me_->group) != 0;
  copyText(me_->group, sizeof(me_->group), id);
  if (name && name[0]) { copyText(me_->groupName, sizeof(me_->groupName), name); me_->groupNameRev = nameRev; }
  if (moved) {
    me_->own.awake = false;
    bool others = false;
    for (int i = 0; i < count_; i++) others = others || (peers_[i].online && mate(peers_[i]));
    // Listen first, as a stick does when it starts: the group's own scene, clock and line win.
    // In a group of its own there is nothing to take, so it keeps showing what it shows.
    if (others) { startedAt_ = now; scene_->rev = 0; }
    clockSet_ = false;
    orderCount_ = 0;
    orderRev_ = 0;
    pickLeader(now);
    leaderChanged_ = true;
  }
  meChanged_ = rosterChanged_ = memoryChanged_ = true;
  announce();
}

void Mesh::setFrom(const char* id, const char* name) {
  bool on = id && id[0] && model::validGroupId(id);
  if (!strcmp(me_->from, on ? id : "") && !strcmp(me_->fromName, on && name ? name : "")) return;
  copyText(me_->from, sizeof(me_->from), on ? id : "");
  copyText(me_->fromName, sizeof(me_->fromName), on && name ? name : "");
  meChanged_ = rosterChanged_ = true;
  announce();
}

void Mesh::renameGroup(const char* name, uint32_t rev) {
  if (!name || !name[0] || rev <= me_->groupNameRev) return;
  copyText(me_->groupName, sizeof(me_->groupName), name);
  me_->groupNameRev = rev;
  meChanged_ = rosterChanged_ = true;
  announce();
}

// ---------- sending ----------

static void sceneOut(JsonObject o, const model::Scene& s) {
  if (s.powerRev) o["pr"] = s.powerRev;
  o["rev"] = s.rev; o["on"] = s.on; o["fx"] = s.effect; o["col"] = s.color;
  o["bri"] = s.brightness; o["spd"] = s.speed; o["sync"] = s.sync; o["aud"] = s.audio;
  o["tAt"] = s.tAt; o["cAt"] = s.cAt;
}

void Mesh::heartbeat(uint32_t now) {
  JsonDocument doc;
  doc["t"] = "hb";
  doc["id"] = me_->id;
  doc["s"] = me_->slot;
  doc["n"] = me_->name;
  doc["l"] = me_->leds;
  doc["b"] = me_->startsAtBottom;
  if (me_->litMm) { doc["lf"] = me_->firstMm; doc["ll"] = me_->litMm; }
  doc["f"] = me_->fw;
  doc["g"] = me_->group;
  doc["gn"] = me_->groupName;
  doc["gr"] = me_->groupNameRev;
  if (me_->from[0]) { doc["fg"] = me_->from; doc["fn"] = me_->fromName; }
  doc["r"] = me_->rssi;
  doc["u"] = me_->uptime;
  doc["c"] = clock(now);
  if (settling(now)) doc["st"] = true;
  if (me_->streaming) doc["sm"] = true;
  doc["dd"] = me_->deskMode;
  doc["dm"] = me_->dmxMode;
  doc["du"] = me_->dmxUniverse;
  doc["da"] = me_->dmxAddress;
  if (me_->deskState) doc["ds"] = me_->deskState;
  if (me_->own.any()) {
    JsonObject o = doc["o"].to<JsonObject>();
    if (me_->own.effect[0]) o["fx"] = me_->own.effect;
    if (me_->own.color[0]) o["col"] = me_->own.color;
    if (me_->own.brightness >= 0) o["bri"] = me_->own.brightness;
    if (me_->own.speed >= 0) o["spd"] = me_->own.speed;
    if (me_->own.off) o["off"] = true;
    if (me_->own.awake) o["awake"] = true;
  }
  sceneOut(doc["sc"].to<JsonObject>(), *scene_);
  // the order of the line, the part that grows with the stick count: not in every heartbeat
  // (ORDER_EVERY). A heartbeat without it has no "orv" either, which every firmware reads as no news.
  if (announceLeft_ > 0 || beats_++ % ORDER_EVERY == 0) {
    doc["orv"] = orderRev_;
    JsonArray ord = doc["or"].to<JsonArray>();
    for (int i = 0; i < orderCount_; i++) ord.add(order_[i]);
  }
  char buf[HEARTBEAT_MAX];
  size_t len = serializeJson(doc, buf, sizeof(buf));
  if (len && len < sizeof(buf)) send_(ctx_, buf, len);
}

// A command is sent three times a few milliseconds apart: Wi-Fi drops the odd broadcast.
void Mesh::sendCommand(JsonObjectConst command, uint32_t now) {
  JsonDocument doc;
  doc["t"] = "cmd";
  doc["g"] = me_->group;
  char mid[28];
  snprintf(mid, sizeof(mid), "%s:%lu", me_->id, (unsigned long)++sent_);
  doc["mid"] = mid;
  doc["m"] = command;
  Pending* slot = &pending_[0];
  for (auto& p : pending_) if (!p.left) { slot = &p; break; }
  size_t len = serializeJson(doc, slot->text, sizeof(slot->text));
  if (!len || len >= sizeof(slot->text)) { slot->left = 0; return; }
  slot->len = len; slot->left = 2; slot->at = now + 20;
  seen(mid);
  send_(ctx_, slot->text, len);
}

bool Mesh::seen(const char* messageId) {
  uint32_t h = hashText(messageId);
  for (uint32_t r : recent_) if (r == h) return true;
  recent_[recentAt_] = h;
  recentAt_ = (recentAt_ + 1) % 24;
  return false;
}

// ---------- receiving ----------

static bool sceneIn(JsonObjectConst o, model::Scene& s) {
  if (o.isNull()) return false;
  s.powerRev = o["pr"] | 0u;
  s.rev = o["rev"] | 0u; s.on = o["on"] | true;
  copyText(s.effect, sizeof(s.effect), o["fx"] | "rainbow");
  copyText(s.color, sizeof(s.color), o["col"] | "auto");
  s.brightness = o["bri"] | 0.85f; s.speed = o["spd"] | 1.0f;
  s.sync = o["sync"] | true; s.audio = o["aud"] | false;
  s.tAt = o["tAt"] | 0.0f; s.cAt = o["cAt"] | 0u;
  return true;
}

void Mesh::onHeartbeat(JsonObjectConst m, uint32_t fromIp, uint32_t now) {
  const char* id = m["id"] | "";
  if (strlen(id) != 12 || !strcmp(id, me_->id)) return;

  Stick* p = nullptr;
  int at = -1;
  for (int i = 0; i < count_; i++) if (!strcmp(peers_[i].id, id)) { p = &peers_[i]; at = i; }
  if (!p) {
    if (count_ >= model::MAX_STICKS - 1 && !makeRoom()) { noRoom(m, id, now); return; }
    at = count_++;
    p = &peers_[at];
    *p = Stick();
    copyText(p->id, sizeof(p->id), id);
    rosterChanged_ = memoryChanged_ = true;
    for (int i = 0; i < leftCount_; i++) if (!strcmp(left_[i].id, id)) left_[i--] = left_[--leftCount_];   // it is in now
  }

  if (!p->online) rosterChanged_ = true;
  p->online = true; p->everHeard = true; p->heardAt = now; p->ip = fromIp;
  p->rssi = m["r"] | 0; p->uptime = m["u"] | 0u;
  peerSettling_[at] = m["st"] | false;
  bool streaming = m["sm"] | false;
  if (streaming != p->streaming) rosterChanged_ = true;
  p->streaming = streaming;
  uint8_t deskState = m["ds"] | 0;
  if (deskState != p->deskState) rosterChanged_ = true;
  p->deskState = deskState;

  // Its own description of itself, unless a change made here is still on its way to it.
  if ((int32_t)(now - p->holdUntil) >= 0) {
    Stick was = *p;
    p->slot = m["s"] | 0;
    copyText(p->name, sizeof(p->name), m["n"] | "");
    p->leds = m["l"] | 0;
    p->startsAtBottom = m["b"] | true;
    p->litMm = m["ll"] | 0;
    p->firstMm = p->litMm ? (m["lf"] | 0) : 0;
    p->deskMode = m["dd"] | 0;
    p->dmxMode = m["dm"] | 0;
    p->dmxUniverse = m["du"] | 1;
    p->dmxAddress = m["da"] | 0;
    copyText(p->fw, sizeof(p->fw), m["f"] | "");
    // a stick from before groups sends no group: it is in the default one
    const char* g = m["g"] | model::DEFAULT_GROUP;
    copyText(p->group, sizeof(p->group), model::validGroupId(g) ? g : model::DEFAULT_GROUP);
    copyText(p->groupName, sizeof(p->groupName), m["gn"] | model::DEFAULT_GROUP_NAME);
    p->groupNameRev = m["gr"] | 0u;
    const char* fg = m["fg"] | "";
    copyText(p->from, sizeof(p->from), model::validGroupId(fg) ? fg : "");
    copyText(p->fromName, sizeof(p->fromName), p->from[0] ? (m["fn"] | "") : "");
    p->own.clear();
    JsonObjectConst o = m["o"];
    if (!o.isNull()) {
      copyText(p->own.effect, sizeof(p->own.effect), o["fx"] | "");
      copyText(p->own.color, sizeof(p->own.color), o["col"] | "");
      p->own.brightness = o["bri"] | -1.0f;
      p->own.speed = o["spd"] | -1.0f;
      p->own.off = o["off"] | false;
      p->own.awake = !p->own.off && (o["awake"] | false);
    }
    bool identity = was.slot != p->slot || strcmp(was.name, p->name) || strcmp(was.group, p->group) || strcmp(was.groupName, p->groupName) || strcmp(was.from, p->from) || strcmp(was.fromName, p->fromName);
    if (identity || was.leds != p->leds || was.startsAtBottom != p->startsAtBottom || was.firstMm != p->firstMm || was.litMm != p->litMm ||
        was.deskMode != p->deskMode || was.dmxMode != p->dmxMode || was.dmxUniverse != p->dmxUniverse || was.dmxAddress != p->dmxAddress || strcmp(was.fw, p->fw) || !was.own.same(p->own)) rosterChanged_ = true;
    if (identity) memoryChanged_ = true;
  }

  // A stick in another group: listed, and counted for the host and the numbers, but its scene,
  // line and clock are its group's, not this one's.
  if (!mate(*p)) { pickLeader(now); return; }

  // The group's name: the newest rename wins.
  uint32_t gr = m["gr"] | 0u;
  const char* gn = m["gn"] | model::DEFAULT_GROUP_NAME;
  if (gr > me_->groupNameRev && gn[0]) {
    copyText(me_->groupName, sizeof(me_->groupName), gn);
    me_->groupNameRev = gr;
    meChanged_ = rosterChanged_ = true;
  }

  // The scene: the newest wins. A stick that has just started takes whatever the running ones show.
  model::Scene theirs;
  if (sceneIn(m["sc"], theirs)) {
    bool joining = settling(now) && !(m["st"] | false);
    bool newer = theirs.rev > scene_->rev || (theirs.rev == scene_->rev && strcmp(id, me_->id) < 0 &&
      (theirs.tAt != scene_->tAt || theirs.cAt != scene_->cAt || strcmp(theirs.effect, scene_->effect) || strcmp(theirs.color, scene_->color) ||
       theirs.brightness != scene_->brightness || theirs.speed != scene_->speed || theirs.on != scene_->on || theirs.sync != scene_->sync || theirs.audio != scene_->audio));
    if (joining || newer) {
      bool visible = theirs.rev != scene_->rev || strcmp(theirs.effect, scene_->effect) || strcmp(theirs.color, scene_->color) ||
        theirs.brightness != scene_->brightness || theirs.speed != scene_->speed || theirs.on != scene_->on || theirs.sync != scene_->sync || theirs.audio != scene_->audio;
      if ((theirs.on || theirs.powerRev != scene_->powerRev) && me_->own.awake) {
        me_->own.awake = false;
        rosterChanged_ = true;
      }
      *scene_ = theirs;
      if (visible) sceneChanged_ = true;
    }
  }

  // The order of the line, when this heartbeat carries it.
  uint32_t orv = m["orv"] | 0u;
  if (m["orv"].is<uint32_t>() && (orv > orderRev_ || (orv == orderRev_ && settling(now) && !(m["st"] | false)))) {
    JsonArrayConst ord = m["or"];
    int n = 0;
    char next[model::MAX_STICKS][13];
    for (JsonVariantConst v : ord) if (n < model::MAX_STICKS) copyText(next[n++], 13, v | "");
    bool differs = n != orderCount_;
    for (int i = 0; i < n && !differs; i++) differs = strcmp(next[i], order_[i]) != 0;
    memcpy(order_, next, sizeof(order_));
    orderCount_ = n;
    orderRev_ = orv;
    if (differs) rosterChanged_ = memoryChanged_ = true;
  }

  // The clock. While starting, any running stick will do; after that, only the leader's.
  // A reading that was delayed on the way looks older than it is, so the newest-looking one is
  // the best; every ten seconds the clock moves to the best reading of those ten seconds, so slow
  // drift is followed without ever taking a single delayed reading.
  pickLeader(now);
  bool fromLeader = !leaderIsMe_ && !strcmp(id, leaderId_);
  bool fromRunning = settling(now) && !(m["st"] | false);
  if (fromLeader || fromRunning) {
    int32_t sample = (int32_t)((m["c"] | 0u) - now);
    if (!clockSet_) {
      offset_ = best_ = sample;
      clockSet_ = haveBest_ = true;
      clockSetAt_ = now;
    } else {
      if (fromLeader) {   // how far each reading lands from the clock in use (bench runs, AIL-236)
        uint32_t e = (uint32_t)abs(offset_ - sample);
        clockErr_.n++;
        clockErr_.sum += e;
        if (e > clockErr_.max) clockErr_.max = e;
        if (e > 20) clockErr_.over20++;
      }
      if (!haveBest_ || sample - best_ > 0) { best_ = sample; haveBest_ = true; }
      if (sample - offset_ > 0) offset_ = sample;
      if (now - clockSetAt_ > 10000) { offset_ = best_; haveBest_ = false; clockSetAt_ = now; }
    }
  }
}

// The list is full. A stick that is off makes room: one remembered from before and not heard
// since this one started goes first, then the one heard longest ago. Its place in the line is kept.
bool Mesh::makeRoom() {
  int out = -1;
  for (int i = 0; i < count_; i++) {
    if (peers_[i].online) continue;
    if (out < 0 || (!peers_[i].everHeard && peers_[out].everHeard) ||
        (peers_[i].everHeard == peers_[out].everHeard && (int32_t)(peers_[out].heardAt - peers_[i].heardAt) > 0)) out = i;
  }
  if (out < 0) return false;
  for (int j = out; j < count_ - 1; j++) { peers_[j] = peers_[j + 1]; peerSettling_[j] = peerSettling_[j + 1]; }
  count_--;
  rosterChanged_ = memoryChanged_ = true;
  return true;
}

// Every stick it knows is on: this one is left out, and listed for the app.
void Mesh::noRoom(JsonObjectConst m, const char* id, uint32_t now) {
  Left* l = nullptr;
  for (int i = 0; i < leftCount_; i++) if (!strcmp(left_[i].id, id)) l = &left_[i];
  if (!l) {
    if (leftCount_ < FULL_LIST) l = &left_[leftCount_++];
    else { l = &left_[0]; for (auto& x : left_) if ((int32_t)(l->heardAt - x.heardAt) > 0) l = &x; }
    copyText(l->id, sizeof(l->id), id);
    l->name[0] = 0;
    rosterChanged_ = true;
  }
  const char* name = m["n"] | "";
  uint8_t slot = m["s"] | 0;
  if (strcmp(l->name, name) || l->slot != slot) rosterChanged_ = true;
  copyText(l->name, sizeof(l->name), name);
  l->slot = slot;
  l->heardAt = now;
}

void Mesh::receive(const char* data, size_t len, uint32_t fromIp, uint32_t now) {
  JsonDocument doc;
  if (deserializeJson(doc, data, len)) return;
  const char* t = doc["t"] | "";
  if (!strcmp(t, "hb")) {
    onHeartbeat(doc.as<JsonObjectConst>(), fromIp, now);
  } else if (!strcmp(t, "cmd")) {
    const char* mid = doc["mid"] | "";
    if (!mid[0] || seen(mid)) return;
    const char* g = doc["g"] | model::DEFAULT_GROUP;
    if (onCommand_) onCommand_(ctx_, doc["m"], !strcmp(g, me_->group));
  }
}

// ---------- every loop ----------

void Mesh::tick(uint32_t now) {
  for (int i = 0; i < count_; i++) {
    if (peers_[i].online && now - peers_[i].heardAt > OFFLINE_AFTER_MS) { peers_[i].online = false; rosterChanged_ = true; }
  }
  for (int i = 0; i < leftCount_; i++) {
    if (now - left_[i].heardAt <= OFFLINE_AFTER_MS) continue;
    left_[i--] = left_[--leftCount_];
    rosterChanged_ = true;
  }
  pickLeader(now);
  fixSlot(now);

  for (auto& p : pending_) {
    if (p.left && (int32_t)(now - p.at) >= 0) { send_(ctx_, p.text, p.len); p.left--; p.at = now + 40; }
  }
  if (announceLeft_ && (int32_t)(now - announceAt_) >= 0) {
    heartbeat(now);
    lastBeat_ = now;
    announceLeft_--;
    announceAt_ = now + (announceLeft_ == 2 ? 25 : 45);
  } else if (now - lastBeat_ >= HEARTBEAT_MS) {
    heartbeat(now);
    lastBeat_ = now;
  }
}

// ---------- remembered across restarts ----------

void Mesh::remember(JsonObject out) {
  out["orv"] = orderRev_;
  JsonArray ord = out["or"].to<JsonArray>();
  for (int i = 0; i < orderCount_; i++) ord.add(order_[i]);
  JsonArray known = out["known"].to<JsonArray>();
  for (int i = 0; i < count_; i++) {
    JsonObject o = known.add<JsonObject>();
    o["id"] = peers_[i].id; o["s"] = peers_[i].slot; o["n"] = peers_[i].name; o["l"] = peers_[i].leds;
    o["g"] = peers_[i].group; o["gn"] = peers_[i].groupName;
    if (peers_[i].from[0]) { o["fg"] = peers_[i].from; o["fn"] = peers_[i].fromName; }   // so a group whose sticks are all away, and off, is still listed
  }
}

void Mesh::recall(JsonObjectConst in) {
  orderRev_ = in["orv"] | 0u;
  orderCount_ = 0;
  for (JsonVariantConst v : in["or"].as<JsonArrayConst>()) if (orderCount_ < model::MAX_STICKS) copyText(order_[orderCount_++], 13, v | "");
  count_ = 0;
  for (JsonObjectConst o : in["known"].as<JsonArrayConst>()) {
    if (count_ >= model::MAX_STICKS - 1) break;
    Stick& p = peers_[count_++];
    p = Stick();
    copyText(p.id, sizeof(p.id), o["id"] | "");
    p.slot = o["s"] | 0;
    copyText(p.name, sizeof(p.name), o["n"] | "");
    p.leds = o["l"] | 0;
    const char* g = o["g"] | model::DEFAULT_GROUP;
    copyText(p.group, sizeof(p.group), model::validGroupId(g) ? g : model::DEFAULT_GROUP);
    copyText(p.groupName, sizeof(p.groupName), o["gn"] | model::DEFAULT_GROUP_NAME);
    const char* fg = o["fg"] | "";
    if (model::validGroupId(fg)) { copyText(p.from, sizeof(p.from), fg); copyText(p.fromName, sizeof(p.fromName), o["fn"] | ""); }
  }
}

}  // namespace mesh
