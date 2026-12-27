// Router sessions and automatic feed checks. No installation path here.
#pragma once

#include <stdint.h>

namespace fwupdate {

class CheckSchedule {
 public:
  // A new router association gets a fresh check even if the previous check
  // succeeded a moment ago. Wait for DHCP and DNS to settle after joining.
  void observe(uint32_t now, bool router, uint32_t association) {
    if (!router) {
      online_ = false;
      return;
    }
    if (online_ && association_ == association) return;
    online_ = true;
    association_ = association;
    ++session_;
    checked_ = false;
    failures_ = 0;
    since_ = now;
    delay_ = 5000;
  }

  bool due(uint32_t now) const { return online_ && now - since_ >= delay_; }
  uint32_t session() const { return session_; }
  bool checked() const { return checked_; }
  void changeChannel() { checked_ = false; failures_ = 0; }

  // A manual check also counts. A worker from an old connection finishing
  // late must not postpone the new connection's check.
  void finish(uint32_t now, uint32_t session, bool ok) {
    if (!online_ || session != session_) return;
    since_ = now;
    if (ok) {
      checked_ = true;
      failures_ = 0;
      delay_ = 12UL * 3600 * 1000;
    } else {
      // Internet access can lag behind Wi-Fi, or be absent for the whole day.
      static const uint32_t retryMs[] = {30000, 120000, 600000, 3600000};
      delay_ = retryMs[failures_];
      if (failures_ < 3) ++failures_;
    }
  }

 private:
  bool online_ = false, checked_ = false;
  uint8_t failures_ = 0;
  uint32_t association_ = 0, session_ = 0, since_ = 0, delay_ = 0;
};

} // namespace fwupdate
