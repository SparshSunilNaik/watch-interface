// Board support configuration: Waveshare ESP32-S3-LCD-1.69 / ESP32-S3-Touch-LCD-1.69.
//
// Sources and confidence are documented in docs/HARDWARE.md and
// docs/research/hardware-research-2026-12-12.md. Values marked [DOC] come from
// Waveshare schematics/vendor code (cross-checked); none of them has been
// measured on the unit ordered for this project. Revision-dependent pins are
// selected with ELMA_BOARD_REV (1 = original, 2 = "V2QC"/V2.1) in platformio.ini.
#pragma once

#include <driver/gpio.h>

#ifndef ELMA_BOARD_REV
#define ELMA_BOARD_REV 2
#endif
#ifndef ELMA_HAS_TOUCH
#define ELMA_HAS_TOUCH 0
#endif

namespace board {

// ---------------------------------------------------------------- display [DOC]
constexpr int kLcdWidth = 240;
constexpr int kLcdHeight = 280;
constexpr int kLcdOffsetX = 0;   // column offset
constexpr int kLcdOffsetY = 20;  // row offset (panel RAM is 240x320)
constexpr bool kLcdInvertColors = true;
constexpr gpio_num_t kLcdDc = GPIO_NUM_4;
constexpr gpio_num_t kLcdCs = GPIO_NUM_5;
constexpr gpio_num_t kLcdSck = GPIO_NUM_6;
constexpr gpio_num_t kLcdMosi = GPIO_NUM_7;
constexpr gpio_num_t kLcdRst = GPIO_NUM_8;
constexpr gpio_num_t kLcdBacklight = GPIO_NUM_15;  // active high, PWM capable
// ST7789 accepts up to 62.5 MHz writes; 40 MHz is a conservative start [ASSUMED].
constexpr int kLcdPixelClockHz = 40 * 1000 * 1000;

// ---------------------------------------------------------------- buttons [DOC]
// BOOT (Key1): GPIO0, pulled up, LOW when pressed. Strapping pin: do not hold
// it during reset or the chip enters download mode.
constexpr gpio_num_t kButtonPrimary = GPIO_NUM_0;
#if ELMA_BOARD_REV == 1
constexpr gpio_num_t kPowerHold = GPIO_NUM_35;  // SYS_EN: HIGH keeps battery power on
constexpr gpio_num_t kPowerKey = GPIO_NUM_36;   // SYS_OUT: PWR key sense, LOW when pressed
constexpr gpio_num_t kBuzzer = GPIO_NUM_33;
constexpr gpio_num_t kRtcInt = GPIO_NUM_41;
#else
constexpr gpio_num_t kPowerHold = GPIO_NUM_41;
constexpr gpio_num_t kPowerKey = GPIO_NUM_40;
constexpr gpio_num_t kBuzzer = GPIO_NUM_42;
constexpr gpio_num_t kRtcInt = GPIO_NUM_39;
#endif
// The PWR key (Key2) is sensed through SYS_OUT and used as the secondary button.
constexpr gpio_num_t kButtonSecondary = kPowerKey;

// ---------------------------------------------------------------- I2C bus [DOC]
constexpr gpio_num_t kI2cSda = GPIO_NUM_11;
constexpr gpio_num_t kI2cScl = GPIO_NUM_10;
constexpr uint8_t kTouchAddr = 0x15;  // CST816T (touch variant only)
constexpr uint8_t kImuAddr = 0x6B;    // QMI8658 (unused by the application)
constexpr uint8_t kRtcAddr = 0x51;    // PCF85063 (unused; see docs/KNOWN_LIMITATIONS.md)
constexpr gpio_num_t kTouchRst = GPIO_NUM_13;
constexpr gpio_num_t kTouchInt = GPIO_NUM_14;

// ---------------------------------------------------------------- battery [DOC, UNCALIBRATED]
// BAT_ADC on GPIO1 through a 200k/100k divider: VBAT = VADC * 3. Disabled by
// default (ELMA_BATTERY_ADC=0) until the conversion has been checked against a
// meter on real hardware; the UI then shows no battery value at all.
constexpr int kBatteryAdcPin = 1;
constexpr float kBatteryDividerRatio = 3.0f;

inline const char* model_name() {
#if ELMA_HAS_TOUCH
  return ELMA_BOARD_REV == 1 ? "waveshare-esp32-s3-touch-lcd-1.69-v1" : "waveshare-esp32-s3-touch-lcd-1.69-v2";
#else
  return ELMA_BOARD_REV == 1 ? "waveshare-esp32-s3-lcd-1.69-v1" : "waveshare-esp32-s3-lcd-1.69-v2";
#endif
}

}  // namespace board
