// Giving a new stick the Wi-Fi login.
//
// A stick with no Wi-Fi cannot be reached over the network, so this uses ESP-NOW: short radio
// messages between ESP32s that need no network. A new stick calls out "I am new" while it waits in
// setup. Sticks already on the Wi-Fi hear it and list it in the app as a new stick nearby. When the
// owner taps Add, they answer its next call with the network name and password; it saves them and
// restarts onto the Wi-Fi.
//
// The login travels unencrypted, and only during the minute after the owner taps Add.
#pragma once
#include <ArduinoJson.h>

namespace pair {

void begin();                          // call once the radio is up, in setup mode or online
void loop();
void add(JsonVariantConst ids);        // "all" or a list of ids: the owner wants these on the Wi-Fi
void pendingJson(JsonArray list);      // the new sticks heard lately
bool takeChanged();                    // the list of new sticks changed

}  // namespace pair
