// ST7789V2 SPI panel through esp_lcd, registered as an LVGL 9 display.
#pragma once

#include <lvgl.h>

namespace elma::esp {

class Display {
 public:
  // Initialises SPI, the panel and LVGL draw buffers. Call after lv_init().
  bool begin();
  // 0..100 % backlight (LEDC PWM).
  void set_backlight(int percent);
  lv_display_t* lv() const { return disp_; }

 private:
  lv_display_t* disp_ = nullptr;
};

}  // namespace elma::esp
