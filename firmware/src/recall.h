// A saved scene is one edit. The base and this stick's own settings must both be
// installed under the state lock, including when the group was previously dark.
#pragma once

#include "state.h"

namespace recall {

static inline bool number(JsonVariantConst v, float lo, float hi) {
  return v.is<float>() && v.as<float>() >= lo && v.as<float>() <= hi;
}

// Validate the complete phone message before issuing any mesh command. IDs are
// hardware identities. The order in which the sticks stood is irrelevant.
static inline bool valid(JsonObjectConst base, JsonObjectConst own) {
  if (!base["on"].is<bool>() || !base["audio"].is<bool>() || !base["sync"].is<bool>() ||
      !state::validEffect(base["effect"] | "") || !state::validColor(base["color"] | "") ||
      !number(base["brightness"], .05f, 1.f) || !number(base["speed"], 0.f, 2.5f) ||
      own.isNull() || own.size() > model::MAX_STICKS) return false;
  for (JsonPairConst p : own) {
    JsonObjectConst o = p.value().as<JsonObjectConst>();
    if (o.isNull() || strlen(p.key().c_str()) != 12 ||
        (!o["effect"].isUnbound() && !state::validEffect(o["effect"] | "")) ||
        (!o["color"].isUnbound() && !state::validColor(o["color"] | "")) ||
        (!o["brightness"].isUnbound() && !number(o["brightness"], .05f, 1.f)) ||
        (!o["speed"].isUnbound() && !number(o["speed"], 0.f, 2.5f)) ||
        (!o["on"].isUnbound() && !o["on"].is<bool>())) return false;
  }
  return true;
}

static inline void restore(model::Stick& st, JsonObjectConst o, bool on) {
  model::Own& a = st.own;
  model::copyText(a.effect, sizeof(a.effect), o["effect"] | "");
  model::copyText(a.color, sizeof(a.color), o["color"] | "");
  a.brightness = o["brightness"] | -1.f;
  a.speed = o["speed"] | -1.f;
  a.off = o["on"].is<bool>() && !o["on"].as<bool>();
  a.awake = !on && (o["on"] | false);
}

// Each packet has the same stamped scene and only the recipients it covers.
// Missing key = another packet owns this stick. Empty row = clear overrides.
// Compact rows keep all 31 peers within the normal three retry slots.
static inline void encode(JsonDocument& cmd, const model::Scene& s) {
  cmd.clear();
  cmd["t"] = "recall";
  JsonArray b = cmd["s"].to<JsonArray>();
  b.add(s.rev); b.add(s.cAt); b.add(s.tAt);
  b.add((s.on ? 1 : 0) | (s.sync ? 2 : 0) | (s.audio ? 4 : 0));
  b.add(s.effect); b.add(s.color); b.add(s.brightness); b.add(s.speed);
  cmd["o"].to<JsonObject>();
}

static inline void row(JsonDocument& cmd, const model::Stick& st) {
  const model::Own& a = st.own;
  JsonArray o = cmd["o"][st.id].to<JsonArray>();
  if (!a.any()) return;
  o.add(a.effect); o.add(a.color); o.add(a.brightness); o.add(a.speed);
  o.add(a.off ? 2 : a.awake ? 1 : 0);
}

static inline bool receive(JsonObjectConst msg) {
  JsonArrayConst b = msg["s"], o = msg["o"][state::me.id];
  if (o.isNull() || b.size() != 8 || !b[0].is<uint32_t>() ||
      b[0].as<uint32_t>() < state::scene.rev ||
      !b[1].is<uint32_t>() || !b[2].is<float>() || !b[3].is<unsigned>() || b[3].as<unsigned>() > 7 ||
      !state::validEffect(b[4] | "") || !state::validColor(b[5] | "") ||
      !number(b[6], .05f, 1.f) || !number(b[7], 0.f, 2.5f)) return false;
  model::Own a;
  if (o.size()) {
    if (o.size() != 5 || !o[0].is<const char*>() || !o[1].is<const char*>() ||
        !o[2].is<float>() || !o[3].is<float>() || !o[4].is<unsigned>() || o[4].as<unsigned>() > 2) return false;
    const char* e = o[0], *c = o[1];
    if ((*e && !state::validEffect(e)) || (*c && !state::validColor(c)) ||
        (o[2].as<float>() != -1.f && !number(o[2], .05f, 1.f)) ||
        (o[3].as<float>() != -1.f && !number(o[3], 0.f, 2.5f))) return false;
    model::copyText(a.effect, sizeof(a.effect), e);
    model::copyText(a.color, sizeof(a.color), c);
    a.brightness = o[2]; a.speed = o[3];
    a.off = o[4].as<unsigned>() == 2;
    a.awake = o[4].as<unsigned>() == 1;
  }
  model::Scene& s = state::scene;
  s.rev = s.powerRev = b[0].as<uint32_t>();
  s.cAt = b[1]; s.tAt = b[2];
  unsigned flags = b[3];
  s.on = flags & 1; s.sync = flags & 2; s.audio = flags & 4;
  model::copyText(s.effect, sizeof(s.effect), b[4]);
  model::copyText(s.color, sizeof(s.color), b[5]);
  s.brightness = b[6]; s.speed = b[7];
  state::me.own = a;
  return true;
}

// web.cpp checks the group and holds state::lock(). Its normal "mine" path
// schedules persistence and announces the changes to the rest of the group.
static inline bool apply(JsonObjectConst msg, bool fromPhone, uint32_t now, uint32_t holdMs) {
  if (!fromPhone) return receive(msg);
  JsonObjectConst base = msg["set"], own = msg["own"];
  if (!valid(base, own)) return false;

  model::Scene& s = state::scene;
  state::sticks.editScene(now);
  model::copyText(s.effect, sizeof(s.effect), base["effect"]);
  model::copyText(s.color, sizeof(s.color), base["color"]);
  s.brightness = base["brightness"]; s.speed = base["speed"];
  s.on = base["on"]; s.sync = base["sync"]; s.audio = base["audio"];
  // Audio comes from the current group leader, as it does for ordinary edits.
  state::sticks.sceneEdited();
  s.powerRev = s.rev;
  restore(state::me, own[state::me.id], s.on);

  JsonDocument cmd;
  encode(cmd, s);
  for (int i = 0; i < state::sticks.peerCount(); ++i) {
    model::Stick& peer = state::sticks.peer(i);
    if (!state::sticks.mate(peer)) continue;
    restore(peer, own[peer.id], s.on);
    peer.holdUntil = now + holdMs;
    row(cmd, peer);
    if (cmd.overflowed()) return false;
    // Reserve 80 bytes for g, mid and the mesh envelope (1000-byte slot).
    if (measureJson(cmd) > 920) {
      cmd["o"].remove(peer.id);
      state::sticks.sendCommand(cmd.as<JsonObjectConst>(), now);
      encode(cmd, s);
      row(cmd, peer);
      if (cmd.overflowed()) return false;
    }
  }
  if (cmd["o"].size()) state::sticks.sendCommand(cmd.as<JsonObjectConst>(), now);
  return true;
}
}  // namespace recall
