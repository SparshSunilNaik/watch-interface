#include "input.h"

#include <Arduino.h>
#include <Wire.h>

#include "board_config.h"

namespace elma::esp {

void Inputs::begin() {
  pinMode(board::kButtonPrimary, INPUT_PULLUP);
  pinMode(board::kButtonSecondary, INPUT);  // SYS_OUT is driven by the power circuit [DOC]
}

bool Inputs::poll(uint32_t now_ms, hal::ButtonEvent& out) {
  bool primary = digitalRead(board::kButtonPrimary) == LOW;
  bool secondary = digitalRead(board::kButtonSecondary) == LOW;
  // The PWR key that switched the watch on is usually still held at boot.
  if (!secondary_armed_) {
    if (!secondary) secondary_armed_ = true;
    secondary = false;
  }
  if (primary_.feed(primary, now_ms, out)) return true;
  if (secondary_.feed(secondary, now_ms, out)) return true;
  return false;
}

#if ELMA_HAS_TOUCH
namespace {

// CST816T: register 0x02 = number of touch points, 0x03..0x06 = X/Y (12 bit).
bool cst816_read(int& x, int& y) {
  Wire.beginTransmission(board::kTouchAddr);
  Wire.write(0x02);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(static_cast<int>(board::kTouchAddr), 5) != 5) return false;
  uint8_t n = Wire.read();
  uint8_t xh = Wire.read(), xl = Wire.read(), yh = Wire.read(), yl = Wire.read();
  if ((n & 0x0F) == 0) return false;
  x = ((xh & 0x0F) << 8) | xl;
  y = ((yh & 0x0F) << 8) | yl;
  return true;
}

void touch_read(lv_indev_t*, lv_indev_data_t* data) {
  static int last_x = 0, last_y = 0;
  int x, y;
  if (cst816_read(x, y)) {
    last_x = x < board::kLcdWidth ? x : board::kLcdWidth - 1;
    last_y = y < board::kLcdHeight ? y : board::kLcdHeight - 1;
    data->state = LV_INDEV_STATE_PRESSED;
  } else {
    data->state = LV_INDEV_STATE_RELEASED;
  }
  data->point.x = last_x;
  data->point.y = last_y;
}

}  // namespace
#endif

void Inputs::attach_touch() {
#if ELMA_HAS_TOUCH
  pinMode(board::kTouchRst, OUTPUT);
  digitalWrite(board::kTouchRst, LOW);
  delay(10);
  digitalWrite(board::kTouchRst, HIGH);
  delay(50);
  Wire.begin(board::kI2cSda, board::kI2cScl, 400000);
  lv_indev_t* indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, touch_read);
#endif
}

}  // namespace elma::esp
