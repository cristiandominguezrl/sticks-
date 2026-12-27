// Host tests use the actual mesh command envelope, queue, and duplicate filter.
#include <cassert>
#include <cmath>
#include <string>
#include <vector>
#include <algorithm>
#include "../../src/recall.h"

namespace state {
model::Scene scene;
model::Stick me;
mesh::Mesh sticks;
bool validEffect(const char* v) { return v && (!strcmp(v,"locksmith") || !strcmp(v,"s-firework") || !strcmp(v,"rainbow")); }
bool validColor(const char* v) { return v && (!strcmp(v,"auto") || !strcmp(v,"#123abc")); }
}

static std::vector<std::string> packets;
static void capture(void*, const char* data, size_t n) {
  JsonDocument env;
  assert(!deserializeJson(env, data, n));
  if (!strcmp(env["t"] | "", "cmd")) {
    assert(n < 1000);
    packets.emplace_back(data, n);
  }
}

static int installed;
static void accept(void*, JsonObjectConst msg, bool mate) {
  if (mate && recall::apply(msg, false, 1001, 900)) installed++;
}

static void boot(int id, bool other=false) {
  state::sticks = mesh::Mesh();
  state::scene = model::Scene();
  state::me = model::Stick();
  snprintf(state::me.id,sizeof(state::me.id),"%012d",id);
  strcpy(state::me.group,other ? "other" : "12345678");
  state::me.own.off = true;
  state::me.own.speed = 2;
  state::scene.rev = 125;
  state::sticks.begin(&state::me, &state::scene, capture, accept, nullptr, 0);
  state::sticks.startCounter(4000000000u);
  installed=0;
}

static void run(int n, bool on, bool individual) {
  boot(0);
  JsonDocument members, phone;
  JsonArray known = members["known"].to<JsonArray>();
  JsonObject base = phone["set"].to<JsonObject>();
  base["on"] = on; base["sync"] = false; base["audio"] = true;
  base["effect"] = "locksmith"; base["color"] = "#123abc";
  base["brightness"] = .72f; base["speed"] = 0;
  JsonObject own = phone["own"].to<JsonObject>();
  for(int i=0;i<n;i++) {
    char id[13]; snprintf(id,sizeof(id),"%012d",i);
    if(i) {
      auto p = known.add<JsonObject>();
      p["id"] = id; p["g"] = "12345678";
    }
    if(individual) {
      auto a = own[id].to<JsonObject>();
      a["effect"]="s-firework"; a["color"]="#123abc";
      a["brightness"]=.86754321f;
      a["speed"]=2.4123456f;
      a["on"]=i%3==0;
    }
  }
  state::sticks.recall(members.as<JsonObjectConst>());
  assert(state::sticks.peerCount()==n-1);
  assert(measureJson(phone)<6000);
  packets.clear();
  base["speed"]=-1;
  assert(!recall::apply(phone.as<JsonObjectConst>(),true,1000,900));
  assert(state::scene.rev==125 && packets.empty() && state::me.own.off);
  base["speed"]=0;
  assert(recall::apply(phone.as<JsonObjectConst>(),true,1000,900));
  assert(state::scene.rev==126 && state::scene.powerRev==126);
  assert(state::scene.on==on && state::scene.audio && !state::scene.sync);
  assert(!strcmp(state::scene.effect,"locksmith") && state::scene.speed==0);
  assert(!state::me.own.off && state::me.own.awake==(individual&&!on));
  assert(packets.size()<=3 && (n>1)==!packets.empty());
  auto count = packets.size();
  state::sticks.tick(1025); state::sticks.tick(1066);
  assert(packets.size()==count*3);
  std::reverse(packets.begin(),packets.end());
  for(int i=1;i<n;i++) {
    boot(i);
    for (auto& p : packets) state::sticks.receive(p.data(), p.size(), 0, 1002);
    assert(installed==1);
    assert(state::scene.rev==126 && state::scene.on==on);
    assert(state::scene.powerRev==126 && state::scene.tAt==1.f && state::scene.cAt==1000);
    assert(!strcmp(state::scene.effect,"locksmith") && state::scene.speed==0);
    const auto& a = state::me.own;
    if(individual) {
      assert(!strcmp(a.effect,"s-firework") && !strcmp(a.color,"#123abc"));
      assert(std::fabs(a.speed-2.4123456f)<1.e-6f && std::fabs(a.brightness-.86754321f)<1.e-6f);
      assert(a.off==(i%3!=0) && a.awake==(!on && i%3==0));
    } else assert(!a.any());
  }
  boot(1,true);
  for(auto& p : packets) state::sticks.receive(p.data(),p.size(),0,1004);
  assert(installed==0 && state::scene.rev==125);
  boot(1);
  state::scene.rev=127;
  for(auto& p : packets) state::sticks.receive(p.data(),p.size(),0,1005);
  assert(installed==0 && state::me.own.off);
}

int main() {
  for(int n=1;n<=32;n++) for(bool on:{false,true}) for(bool split:{false,true}) run(n,on,split);
  puts("Recall passed for 1–32 sticks, group power, ID overrides, retries, stale packets, invalid inputs and isolation.");
}
