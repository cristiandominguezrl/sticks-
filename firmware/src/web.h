// The web side of a stick: serves the control app, answers the app's HTTP requests and keeps a
// WebSocket open to every connected phone. The messages are described in docs/interface.md.
#pragma once
#include <ArduinoJson.h>

namespace web {

void begin();
void loop();
void sceneChanged();                 // tell every phone the scene changed
void rosterChanged();                // tell every phone the list of sticks changed
void fromSticks(JsonObjectConst cmd, bool mate);  // a command another stick passed on; `mate`: from this stick's group
void beat(float level);
void game(int fd, const char* text, size_t len);   // a game's message to one phone, sent as {"t":"game","m":<text>}
void showChanged();                  // tell every phone the parade show state changed              // this stick heard a beat: tell the other sticks and the phones

extern bool resizeWanted;                      // the LED count changed; the main loop resizes the strip

}  // namespace web
