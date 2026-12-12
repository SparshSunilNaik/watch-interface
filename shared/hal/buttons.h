// Turns raw button levels into short/long press events. Shared by the ESP32
// GPIO polling code and the desktop keyboard/mouse emulation so both behave
// identically (debounce + long-press threshold).
#pragma once

#include <cstdint>

#include "hal/hal.h"

namespace elma::hal {

constexpr uint32_t kDebounceMs = 30;
constexpr uint32_t kLongPressMs = 700;

class ButtonClassifier {
 public:
  explicit ButtonClassifier(Button b) : button_(b) {}

  // Feed the current level periodically (every 5-20 ms). Returns true and
  // fills `out` when a press was recognised. A long press is reported as soon
  // as the threshold is reached (while still held), a short press on release.
  bool feed(bool pressed, uint32_t now_ms, ButtonEvent& out) {
    if (pressed != raw_) {
      raw_ = pressed;
      changed_at_ = now_ms;
    }
    if (now_ms - changed_at_ < kDebounceMs) return false;
    if (raw_ && !down_) {
      down_ = true;
      down_at_ = now_ms;
      long_sent_ = false;
    } else if (raw_ && down_ && !long_sent_ && now_ms - down_at_ >= kLongPressMs) {
      long_sent_ = true;
      out = {button_, Press::Long};
      return true;
    } else if (!raw_ && down_) {
      down_ = false;
      if (!long_sent_) {
        out = {button_, Press::Short};
        return true;
      }
    }
    return false;
  }

 private:
  Button button_;
  bool raw_ = false;
  bool down_ = false;
  bool long_sent_ = false;
  uint32_t changed_at_ = 0;
  uint32_t down_at_ = 0;
};

}  // namespace elma::hal
