// Physical inputs: BOOT key (primary), PWR key via SYS_OUT (secondary) and,
// on the touch variant, the CST816T controller as an LVGL pointer device.
#pragma once

#include <lvgl.h>

#include "hal/buttons.h"

namespace elma::esp {

class Inputs {
 public:
  void begin();
  // Poll every 5-20 ms from the UI task. Returns true when a press was recognised.
  bool poll(uint32_t now_ms, hal::ButtonEvent& out);
  // Registers the touch panel with LVGL (no-op without ELMA_HAS_TOUCH).
  void attach_touch();

 private:
  hal::ButtonClassifier primary_{hal::Button::Primary};
  hal::ButtonClassifier secondary_{hal::Button::Secondary};
  bool secondary_armed_ = false;  // ignore the PWR key until it has been released once after boot
};

}  // namespace elma::esp
