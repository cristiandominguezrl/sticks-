// What a stick knows: itself, the shared scene, the other sticks, and the Wi-Fi it uses.
// Kept in flash (NVS), so it survives a restart.
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

#include "level.h"
#include "mesh.h"
#include "model.h"

#ifndef FW_VERSION
#define FW_VERSION "0.0.0"
#endif

// The version of the app-to-stick interface (docs/interface.md). 2: groups and "_sticks._tcp".
#define API_VERSION 2

namespace state {

struct Wifi {
  char ssid[33] = "";
  char pass[65] = "";
  bool known() const { return ssid[0] != 0; }
};

extern model::Scene scene;
extern model::Stick me;
extern mesh::Mesh sticks;       // the other sticks, the leader, the shared clock
extern Wifi wifi;               // the network in use
// Networks the stick has been given, newest first. At start-up it joins whichever is in range.
const int MAX_SAVED = 6;
extern Wifi saved[MAX_SAVED];
extern int savedCount;
extern bool shareWifi;          // the owner has just changed the network: sticks met before get the login unasked
extern uint16_t supplyMa;       // what the power supply can give; the strip is dimmed to stay under it
extern bool testColors;
extern int orderMark;            // hue and three gaps for the order sheet
extern uint32_t syncStart, syncUntil;  // group clock and local expiry of the temporary test
extern level::Lines levelLines;  // the level lines (src/level.h) ...
extern uint32_t levelUntil;      // ... and when they end unless the app asks again; 0 = off

// Several tasks touch all of this (the main loop and the web server), so take the lock first.
void lock();
void unlock();

void begin();                   // load from flash
void touch();                   // something changed: save it soon
void saveNow();
void loop();                    // writes pending changes two seconds after the last one
void forgetWifi();              // forget the network in use
void rememberWifi(const char* ssid, const char* pass, bool use);   // save a network; `use` makes it the one in use
bool forgetSaved(const char* ssid);                                // true if that was the network in use
const char* savedPass(const char* ssid);                           // nullptr if the network is not saved
void shareWifiFor5Min();

// The set's own network, for when there is no router (AIL-236): one stick hosts it, the other
// sticks and the phones join it. It is saved like any other network, under a name that starts
// with SET_PREFIX, so a stick knows it for what it is. A stick keeps one at most.
// AIL-376: the set's network is now called "Sticks! " and a word ("Sticks! Party" unless the owner
// picks another); "Sticks-Set-XXXX", the name before, is still known.
const char SET_PREFIX[] = "Sticks! ";
const char OLD_SET_PREFIX[] = "Sticks-Set-";
const char SET_DEFAULT[] = "Sticks! Party";
inline bool setPrefix(const char* ssid) {
  return !strncmp(ssid, SET_PREFIX, sizeof(SET_PREFIX) - 1) || !strncmp(ssid, OLD_SET_PREFIX, sizeof(OLD_SET_PREFIX) - 1);
}
#ifdef STICK_SET_NAME
// A build may also know one exact name as the set's network (STICKS_SET_NAME in the shell of the
// build, tools/wifi_default.py), so an owner can call it what they like.
inline bool isSetNet(const char* ssid) { return ssid && (setPrefix(ssid) || !strcmp(ssid, STICK_SET_NAME)); }
#else
inline bool isSetNet(const char* ssid) { return ssid && setPrefix(ssid); }
#endif
const Wifi* setNet();                                              // nullptr if none is saved
void rememberSetNet(const char* ssid, const char* pass);           // replaces the one saved before
// Which version of the set's network this stick holds (AIL-376). The sticks pass it round on a
// router, so every stick has it before it leaves home: a later version wins; between two made at
// once, the lower name wins. `awayOff`: the owner switched it off, so no stick makes one by itself.
uint32_t setNetRev();
bool awayOff();
void setNetVersion(uint32_t rev, bool off);
// The home router's channel, kept so a stick hosting the set's network away can listen for home
// on that one channel without leaving its own for long. 0 = not known.
uint8_t homeChannel();
void rememberHomeChannel(uint8_t ch);

// What this stick should be showing right now: the scene with its own overrides applied.
const char* effectId();
const char* colorId();
float brightness();
float speed();
bool lit();                     // false when switched off from the app, or the desk's dimmer is at 0

bool validEffect(const char* id);
bool validColor(const char* v);

// JSON for the app (docs/interface.md).
void sceneJson(JsonObject o);
void stickJson(JsonObject o, const model::Stick& s);
void rosterJson(JsonArray list);
// The same list one stick at a time (pieces.h): the ids in rosterJson's order, then each stick by
// its id. False for a stick that has gone since the ids were taken.
int rosterIds(char (*ids)[13], int max);
bool stickJsonOf(const char* id, JsonObject o);
void fullJson(JsonArray list);      // sticks left out: the network has model::MAX_STICKS already
void groupJson(JsonObject o);       // this stick's group
void groupsJson(JsonArray list);    // every group heard of
// A stick known to be in `group`, with the newest name of that group; nullptr if none is known.
const model::Stick* groupMember(const char* group, uint32_t* nameRev, const char** name);

}  // namespace state
