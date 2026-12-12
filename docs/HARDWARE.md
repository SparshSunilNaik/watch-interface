# Target hardware

> **Status: no part of this software has run on the physical watch.** Every
> hardware statement below comes from vendor documentation, schematics and
> vendor example code (desk research on 2026-12-12, details and links in
> [research/hardware-research-2026-12-12.md](research/hardware-research-2026-12-12.md)).
> Treat everything as *to be verified on the bench* (see [PORTING.md](PORTING.md)).

## 1. Which board

The AliExpress listing (item 1005008937756715, "ESP32-S3 1.69 inch LCD
watch") could not be read reliably during research. Its photos and
description match the **Waveshare ESP32-S3-LCD-1.69** (also sold as
ESP32-S3-Touch-LCD-1.69, and rebranded by Spotpear). PlatformIO's
`espressif32@9.0.0` platform ships board definitions for both
(`waveshare_esp32_s3_lcd_169`, `waveshare_esp32_s3_touch_lcd_169`; 16 MB
flash), which is consistent with that identification.

**Must be confirmed when the unit arrives:** silkscreen text
("ESP32-S3-LCD-1.69" or "ESP32-S3-Touch-LCD-1.69", Waveshare logo) and the
revision mark ("V2QC" on newer boards). A non-destructive I2C scan on
GPIO11/10 should find 0x6B (IMU) and 0x51 (RTC), plus 0x15 on the touch
variant.

## 2. Verified vs assumed

"Documented" = consistent across vendor schematic, vendor code and wiki.
Nothing is "measured".

| Item | Value | Confidence |
|---|---|---|
| SoC | ESP32-S3R8 (dual-core LX7 240 MHz, 8 MB octal PSRAM in package) | documented |
| Flash | 16 MB | documented (also PlatformIO board file) |
| Display | 1.69" IPS, ST7789V2, 4-wire SPI, **240 × 280** | documented |
| Display offsets | X = 0, Y = 20; colour inversion ON | documented (vendor BSP + examples) |
| LCD pins | DC 4, CS 5, SCK 6, MOSI 7, RST 8, backlight 15 (active high, PWM) | documented |
| Touch (touch variant) | CST816T at 0x15, SDA 11, SCL 10, RST 13, INT 14 | documented |
| IMU | QMI8658 at 0x6B, INT GPIO38 | documented (unused) |
| RTC | PCF85063 at 0x51 | documented (unused) |
| BOOT key | GPIO0, LOW when pressed (strapping pin) | documented |
| PWR key | sensed on SYS_OUT, LOW when pressed | documented |
| Power latch SYS_EN | output, HIGH keeps battery power on | documented |
| SYS_EN / SYS_OUT / buzzer / RTC_INT | **V1: 35 / 36 / 33 / 41 — V2: 41 / 40 / 42 / 39** | documented, **revision of our unit unknown** |
| Battery sense | GPIO1, 200k/100k divider (VBAT = 3 × VADC) | documented, **uncalibrated** |
| Charger | ETA6098 (no fuel gauge) | documented |
| USB | native USB-C (GPIO19/20), no USB-UART bridge | documented |
| Battery capacity, runtime | unknown | not found |
| Display corner radius | ~24 px (only used to draw the simulator bezel) | **assumed** |
| SPI clock 40 MHz | conservative start value | **assumed** |
| Wi-Fi range/latency in an orchard | unknown | not tested |

Possible conflict (inference, not verified): on ESP32-S3R8 the octal PSRAM
uses GPIO35–37, which collides with the V1 assignment of SYS_EN/SYS_OUT. The
firmware therefore does **not** enable PSRAM (it is not needed: the UI uses
two 19 KB DMA buffers in internal RAM and a 48 KB LVGL heap).

## 3. How the firmware uses the hardware

| Function | Implementation (`firmware/src`) |
|---|---|
| Display | `display.cpp`: `esp_lcd` SPI panel IO + ST7789 driver, gap (0,20), invert, RGB565 byte swap, LVGL partial rendering with two 240×40 DMA buffers, LEDC backlight |
| Primary button | BOOT (GPIO0) |
| Secondary button | PWR key via SYS_OUT (ignored until released once after power-on) |
| Touch | CST816T polled over I2C as an LVGL pointer (taps = primary button) |
| Power | SYS_EN driven HIGH first thing in `setup()`; buzzer pin held LOW |
| Storage | LittleFS on the `spiffs` partition (~7.9 MB, `partitions_16MB.csv`) |
| Clock | SNTP (UTC); RTC chip not used yet |
| Battery | disabled unless built with `-DELMA_BATTERY_ADC=1`; the UI then shows no battery value |
| Identity | `ELMA_DEVICE_ID` or `elma-watch-<last 3 MAC bytes>` |

Pins are in one place: `firmware/include/board_config.h`. Build environments
in `firmware/platformio.ini`:

| Environment | Board | Revision |
|---|---|---|
| `waveshare_s3_lcd169_v2` (default) | non-touch | V2 ("V2QC") |
| `waveshare_s3_lcd169_v1` | non-touch | original |
| `waveshare_s3_touch_lcd169_v2` | touch | V2.1 |

A wrong revision mostly affects the power latch: on USB power the watch works
anyway, on battery it may switch off when the PWR key is released, and the
secondary button will not respond.

## 4. Open questions for the bench

1. Revision of the delivered unit (V1 vs V2) and touch vs non-touch.
2. Display orientation, offsets and colours with our init sequence.
3. PWR-key behaviour through SYS_OUT (short/long press timing, power-off
   circuit interaction).
4. Battery ADC calibration against a multimeter; whether "charging" can be
   detected at all.
5. Real power consumption with Wi-Fi always on (`WiFi.setSleep(false)` is set
   for camera latency) and resulting runtime.
6. Wi-Fi coverage and latency in the orchard; whether the camera and watch
   share an access point or need a direct link (SoftAP), see
   [KNOWN_LIMITATIONS.md](KNOWN_LIMITATIONS.md).
