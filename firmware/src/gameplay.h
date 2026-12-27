// Games on the sticks, with no computer (AIL-325): this stick's side of them.
//
// The stick that answers at sticks.local runs the game (src/gamehost.h) and sends every stick its
// lane over UDP (gamecore::PORT); every stick, that one included, draws the lane it is sent
// (src/lights.cpp, showGame()). Phones play through the app's own connection: {"t":"game","m":{...}}.
#pragma once
#include <ArduinoJson.h>

#include "gamecore.h"

namespace gameplay {

void begin();
void loop();                                      // the main loop: runs the game when this stick is the host
void message(int fd, JsonObjectConst m);          // a phone's game message; from the web server's task

// For the LED loop: takes the lanes that came, and says whether a game has this stick.
void poll(uint32_t now);
bool active();
bool takeFresh(gamecore::Lane* out);              // the newest lane, once
void json(JsonObject o);                          // for /api/system

}  // namespace gameplay
