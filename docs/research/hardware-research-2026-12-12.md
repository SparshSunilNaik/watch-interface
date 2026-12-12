# Hardware research: ESP32-S3 1.69" LCD watch-style board (AliExpress item 1005008937756715)

Research date: 2026-12-12. Read-only research; no project files modified.

## 0. Summary

- The AliExpress listing could not be fetched (details in section 1). Nothing in this report is verified from the listing itself.
- The listing's description (ESP32-S3, 240 MHz, 1.69" LCD, Wi-Fi + BT, touch and non-touch variants) matches the Waveshare **ESP32-S3-LCD-1.69** and **ESP32-S3-Touch-LCD-1.69** pair exactly. Spotpear sells the same two boards and says they are "designed by Waveshare". No other independent design with this exact feature set turned up.
- The 240x280 resolution is **confirmed** for the Waveshare board: ST7789V2 over 4-wire SPI, with a Y offset of 20 (0x14).
- **Important:** there are two hardware revisions with **different GPIOs** for the power latch, PWR-key sense, buzzer and RTC interrupt. Firmware must handle both, or the user must identify the revision.

## 1. AliExpress listing

| Attempt | Result |
|---|---|
| WebFetch `https://www.aliexpress.com/item/1005008937756715.html` | Returned only site chrome (navigation and footer). No product title or specs: the page is rendered client-side. |
| WebFetch `https://www.aliexpress.us/item/1005008937756715.html` | 302 to `login.aliexpress.com/sync_cookie_read.htm`, then to `sync_cookie_write.htm` (a cookie-sync redirect loop). Not followed further. |
| WebSearch `"1005008937756715"` | No relevant results. |
| WebSearch for descriptive title terms | Returned only Waveshare, Spotpear, The Pi Hut and Newegg pages. No AliExpress page was indexed. |

**Conclusion:** the listing's content (title, store, photos, chip markings) could not be retrieved, so its identity **cannot be verified**.

## 2. Candidate boards

| Candidate | Source | Notes |
|---|---|---|
| Waveshare ESP32-S3-LCD-1.69 (non-touch) | https://www.waveshare.com/wiki/ESP32-S3-LCD-1.69 , https://docs.waveshare.com/ESP32-S3-LCD-1.69 | Primary candidate for the non-touch variant |
| Waveshare ESP32-S3-Touch-LCD-1.69 (touch) | https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-1.69 , https://docs.waveshare.com/ESP32-S3-Touch-LCD-1.69 | Primary candidate for the touch variant |
| Spotpear "ESP32-S3R8 1.69inch LCD" / "1.69inch Touchscreen LCD" | https://spotpear.com/shop/ESP32-S3R8-1.69inch-LCD-Display-ST7789-Gyro-QMI8658-Arduino-Python.html , https://spotpear.com/wiki/ESP32-S3R8-1.69inch-Touchscreen-LCD-Round-Display-WiFi-Bluetooth-ST7789-CST816-QST-Attitude-Gyro-QMI8658-Arduino-Python.html | Same board under Spotpear's brand. The wiki says "designed by Waveshare", the Arduino board name is "waveshare esp32-s3-lcd-1.69", and its files are hosted on files.waveshare.com. Its pin text gives the old-revision values (GPIO35/36/33). |
| CircuitPython board definition | https://circuitpython.org/board/waveshare_esp32_s3_touch_lcd_1_69/ | Third-party confirmation of the chip set |

No other clone with a different pinout was found. If the AliExpress unit is a different or cloned design, none of the pins below are guaranteed.

## 3. Verified facts for the Waveshare board (primary sources)

Source keys used in the tables:
- **[SCH-T1]** Touch schematic V1: https://files.waveshare.com/wiki/ESP32-S3-Touch-LCD-1.69/ESP32-S3-Touch-LCD-1.69.pdf (Altium PDF, dated 2024-04-23; text extracted with pdftotext)
- **[SCH-T2]** Touch schematic V2.1: https://files.waveshare.com/wiki/ESP32-S3-Touch-LCD-1.69/ESP32-S3-Touch-LCD-1.69_V2.1.pdf
- **[SCH-N2]** Non-touch schematic V2: https://files.waveshare.com/wiki/ESP32-S3-LCD-1.69/ESP32-S3-LCD-1.69_V2.pdf (dated 2024-11-04)
- **[PINCFG]** Arduino pin config: https://raw.githubusercontent.com/waveshareteam/ESP32-S3-Touch-LCD-1.69/main/examples/arduino/libraries/board_config/pin_config.h
- **[EX07]** https://raw.githubusercontent.com/waveshareteam/ESP32-S3-Touch-LCD-1.69/main/examples/arduino/examples/07_LVGL_Measuring_voltage/07_LVGL_Measuring_voltage.ino
- **[EX09]** https://raw.githubusercontent.com/waveshareteam/ESP32-S3-Touch-LCD-1.69/main/examples/arduino/examples/09_LVGL_Keys_Bee/09_LVGL_Keys_Bee.ino
- **[EX02]** https://raw.githubusercontent.com/waveshareteam/ESP32-S3-Touch-LCD-1.69/main/examples/arduino/examples/02_Drawing_board/02_Drawing_board.ino
- **[BSP-H]** ESP-IDF BSP header: https://raw.githubusercontent.com/waveshareteam/Waveshare-ESP32-components/master/bsp/esp32_s3_touch_lcd_1_69/include/bsp/esp32_s3_touch_lcd_1_69.h
- **[BSP-D]** https://raw.githubusercontent.com/waveshareteam/Waveshare-ESP32-components/master/bsp/esp32_s3_touch_lcd_1_69/include/bsp/display.h
- **[BSP-C]** https://raw.githubusercontent.com/waveshareteam/Waveshare-ESP32-components/master/bsp/esp32_s3_touch_lcd_1_69/esp32_s3_touch_lcd_1_69.c
- **[WIKI-N]** https://www.waveshare.com/wiki/ESP32-S3-LCD-1.69
- **[WIKI-T]** https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-1.69
- **[DOCS-T]** https://docs.waveshare.com/ESP32-S3-Touch-LCD-1.69
- **[DOCS-N]** https://docs.waveshare.com/ESP32-S3-LCD-1.69
- **[FAQ-T]** https://docs.waveshare.com/ESP32-S3-Touch-LCD-1.69/FAQ
- **[SP]** Spotpear wiki (URL in section 2)
- **[CP]** CircuitPython page (URL in section 2)

### 3.1 MCU, memory, USB

| Item | Value | Source |
|---|---|---|
| SoC | ESP32-S3R8, dual-core Xtensa LX7, up to 240 MHz, 512 KB SRAM, 384 KB ROM | [DOCS-T], [DOCS-N]; "ESP32-S3R8" also appears in [SCH-N2] |
| PSRAM | 8 MB, in-package ("stacked") | [DOCS-T], [DOCS-N], [WIKI-N], [WIKI-T] |
| PSRAM type | **Octal**. [CP] says "8 MB octal PSRAM". The ESP32-S3R8 part is listed with 8 MB Octal SPI PSRAM in Espressif's ESP32-S3 series datasheet (seen via search summary only; the PDF was not opened). Waveshare's own pages do not state the type. | [CP]; Espressif ESP32-S3 datasheet |
| Flash | 16 MB external NOR, W25Q128JVSIQ | [DOCS-T], [DOCS-N]; part number in [SCH-T1], [SCH-T2], [SCH-N2] |
| USB | USB Type-C wired to the ESP32-S3's **native USB** (GPIO19 D-, GPIO20 D+). There is no USB-UART bridge. Serial output needs "USB CDC On Boot" or an `HWCDC` object. | [DOCS-T] (pin table, Arduino page); [WIKI-N] "connected to the ESP32-S3 USB" |
| UART0 | TX GPIO43, RX GPIO44 (on the header) | [DOCS-T] |
| 3.3 V LDO | ME6217C33M5G | [DOCS-T]; [SCH-*] |
| Charger | ETA6098, MX1.25 2P battery connector | [DOCS-T], [WIKI-*]; [SCH-*] |
| Wireless | 2.4 GHz Wi-Fi 802.11 b/g/n, BLE 5, onboard antenna | [DOCS-T], [WIKI-*] |

### 3.2 LCD (identical in all revisions checked)

| Item | Value | Source |
|---|---|---|
| Controller | ST7789V2 | [WIKI-N], [WIKI-T], [FAQ-T], [CP] |
| Panel | 1.69", 240(H) x 280(V), IPS, 262K colors. The controller RAM is 240x320. | [WIKI-N], [WIKI-T]; [BSP-D] `BSP_LCD_H_RES (240)` / `BSP_LCD_V_RES (280)`; [PINCFG] `LCD_WIDTH 240` / `LCD_HEIGHT 280` |
| Interface | 4-wire SPI, write-only (no MISO). The BSP uses `SPI2_HOST` at `24 * 1000 * 1000` Hz. | [WIKI-*], [DOCS-T], [BSP-H] |
| LCD_DC | **GPIO4** | [PINCFG] `#define LCD_DC 4`; [BSP-H] `BSP_LCD_DC (GPIO_NUM_4)`; schematics: "LCD_DC GPIO4" |
| LCD_CS | **GPIO5** | [PINCFG] `LCD_CS 5`; [BSP-H] `GPIO_NUM_5`; schematics |
| LCD_SCK / SCL | **GPIO6** | [PINCFG] `LCD_SCK 6`; [BSP-H] `BSP_LCD_PCLK (GPIO_NUM_6)`; schematics "LCD_SCL GPIO6" |
| LCD_MOSI / SDA / DIN | **GPIO7** | [PINCFG] `LCD_MOSI 7`; [BSP-H] `BSP_LCD_MOSI (GPIO_NUM_7)`; schematics "LCD_SDA GPIO7" |
| LCD_RST | **GPIO8** | [PINCFG] `LCD_RST 8`; [BSP-H] `GPIO_NUM_8`; schematics |
| LCD_BL (backlight) | **GPIO15**, active high. The BSP drives it with LEDC PWM at 5 kHz, 10-bit resolution, non-inverted. Arduino examples use `digitalWrite(LCD_BL, HIGH)`. | [PINCFG] `LCD_BL 15`; [BSP-H] `BSP_LCD_BACKLIGHT (GPIO_NUM_15)`; [BSP-C]; schematics |
| Offsets | **X = 0, Y = 20.** Arduino_GFX: `new Arduino_ST7789(bus, LCD_RST, 0 /* rotation */, true /* IPS */, LCD_WIDTH, LCD_HEIGHT, 0, 20, 0, 20)`. ESP-IDF: `esp_lcd_panel_set_gap(panel_handle, 0, 0x14);` | [EX02], [EX07], [EX09]; [BSP-C] |
| Color inversion | Required: `esp_lcd_panel_invert_color(panel_handle, true)`, which matches `true /* IPS */` in Arduino_GFX | [BSP-C] |
| Color format | RGB565, 16 bpp, RGB element order, `BSP_LCD_BIGENDIAN (0)` | [BSP-D] |
| Corner radius | Screen corner radius 5 mm | [FAQ-T] |

### 3.3 Touch (touch variant only)

| Item | Value | Source |
|---|---|---|
| Controller | **CST816T** per [FAQ-T], [DOCS-T], [CP], [SP] and the Arduino code (`Arduino_CST816x`, `CST816T_DEVICE_ADDRESS`). The [WIKI-T] touch section says **CST816D** and its datasheet links say CST816T/CST816S, so Waveshare is inconsistent. The ESP-IDF BSP uses the `esp_lcd_touch_new_i2c_cst816s` driver. | [FAQ-T], [WIKI-T], [EX02], [BSP-C] |
| I2C address | 0x15 (7-bit) | [WIKI-T], [DOCS-T] |
| TP_SDA | **GPIO11** (shared I2C bus) | [PINCFG] `IIC_SDA 11`; [BSP-H] `BSP_I2C_SDA (GPIO_NUM_11)`; [SCH-T1]/[SCH-T2] "TP_SDA ESP32_SDA" |
| TP_SCL | **GPIO10** (shared I2C bus) | [PINCFG] `IIC_SCL 10`; [BSP-H] `BSP_I2C_SCL (GPIO_NUM_10)`; schematics |
| TP_RST | **GPIO13** | [PINCFG] `TP_RST 13`; [BSP-H] `BSP_LCD_TOUCH_RST (GPIO_NUM_13)`; [SCH-T1]/[SCH-T2] "TP_RST GPIO13". The BSP comment "Shared with LCD reset" contradicts the schematic, where LCD_RST is GPIO8. |
| TP_INT | **GPIO14** | [PINCFG] `TP_INT 14`; [BSP-H] `BSP_LCD_TOUCH_INT (GPIO_NUM_14)`; schematics "TP_INT GPIO14" |
| Touch reset/INT levels in BSP | `.reset = 0`, `.interrupt = 0` (active low); no swap or mirror | [BSP-C] |
| Physical | LCD and touch share one 20-pin FPC (H1 pins 13-16 are TP_SCL, TP_SDA, TP_RST, TP_INT) | [SCH-T1], [SCH-T2] |

### 3.4 Shared I2C bus, IMU, RTC

| Item | Value | Source |
|---|---|---|
| I2C SDA / SCL | **GPIO11 / GPIO10**, nets "ESP32_SDA" / "ESP32_SCL", also on the expansion header | [DOCS-T]; [BSP-H]; [PINCFG]; all three schematics |
| IMU | QMI8658C (6-axis), I2C address **0x6B** ("0X6B" printed on all three schematics) | [DOCS-T]; [SCH-T1], [SCH-T2], [SCH-N2] |
| IMU interrupt | **GPIO38**, net "QMI_INT2". [DOCS-T] calls it INT1 in one table and INT2 in another; the schematic net name is QMI_INT2. | [SCH-T2], [SCH-N2], [SCH-T1]; [DOCS-T] |
| RTC | PCF85063ATL (32.768 kHz crystal), I2C address **0x51**, with a rechargeable RTC battery header (SH1.0 per Spotpear and retail pages) | [DOCS-T]; part number in schematics |
| RTC_INT | **V1 (old): GPIO41. V2 / V2.1 (new): GPIO39.** | [WIKI-N], [WIKI-T]; [SCH-T1] "RTC_INT GPIO41"; [SCH-T2] and [SCH-N2] "RTC_INT GPIO39"; [DOCS-T] GPIO39 |
| ESP-IDF BSP note | `BSP_CAPS_IMU 0` (the BSP does not expose the IMU) | [BSP-H] |

### 3.5 Buttons, power latch, battery, buzzer: revision-dependent

| Signal | V1 / "old" | V2 (non-touch) and V2.1 (touch), "new" | Source |
|---|---|---|---|
| **SYS_EN** (power-hold output; drive HIGH to keep battery power on, LOW to cut it) | **GPIO35** | **GPIO41** | [WIKI-N], [WIKI-T]; [SCH-T1] "SYS_EN GPIO35"; [SCH-T2], [SCH-N2] "SYS_EN GPIO41"; [EX09] `outputPin = 35` / `41`, `digitalWrite(outputPin, HIGH)` in setup; [SP] "define GPIO35 to continuously output a high level" / low to "disconnect the battery power supply" |
| **SYS_OUT** (PWR key sense input, **active LOW**) | **GPIO36** | **GPIO40** | Same sources; [EX09] `inputPin = 36` / `40`, `if (buttonState == LOW)`; [DOCS-T] "SYS_OUT (PWR/Key2 input) 40" |
| **Buzzer** ("Buzz" net, passive buzzer, `tone()` at 2000 Hz in the demo) | **GPIO33** | **GPIO42** | [WIKI-*]; [SCH-T1] "Buzz GPIO33"; [SCH-T2], [SCH-N2] "Buzz GPIO42"; [EX09] `beePin = 33` / `42` |
| RTC_INT | GPIO41 | GPIO39 | see 3.4 |
| BOOT button (Key1) | **GPIO0**, pulled high, low when pressed | same | [DOCS-T] |
| RST button (Key3) | CHIP_PU (not a GPIO) | same | [DOCS-T]; schematics show "CHIP_PU" |
| PWR button (Key2) | Not wired to a GPIO directly. It feeds the AO3401-based power-switch circuit and is sensed through SYS_OUT. Supports single, double and long press in software. | same | [WIKI-*], [DOCS-T]; schematics (Key2, AO3401) |
| **Battery ADC** | **GPIO1** ("BAT_ADC"). Divider R1 = 200 kΩ (top), R2 = 100 kΩ (bottom), so **VBAT = VADC x 3**. Demo math: `voltage = adc * (3.3 / 4095.0); actual = voltage * ((R1 + R2) / R2)`. | same in both | [EX07] `const int voltageDividerPin = 1;`, `R1 = 200000.0`, `R2 = 100000.0`; [DOCS-T] "VBAT = VADC x 3"; schematics "BAT_ADC GPIO1", 200K/100K |

Identifying the revision: [WIKI-N] says to look for a **"V2QC"** label on the new version. [FAQ-T] says "if the board has the model printed on it, it is the new version; otherwise it is the old version." Waveshare's Arduino example [EX09] defaults to the **old** pins (`#define USE_NEW_PIN_CONFIG 0`) and says to switch to 1 "if the key fails".

### 3.6 Expansion header (from [DOCS-T])

5V, 3V3, GND, GPIO10 (SCL), GPIO11 (SDA), GPIO43 (TX), GPIO44 (RX), GPIO2, GPIO3, GPIO17, GPIO18.

## 4. Is the AliExpress listing this board?

**Cannot be verified.** The listing page could not be retrieved (JS-rendered, with a login and cookie redirect loop), and the item ID is not indexed by the search engine. The listing's known features (ESP32-S3 at 240 MHz, 1.69" LCD, Wi-Fi + BT, touch and non-touch variants) are consistent with the Waveshare / Spotpear ESP32-S3-(Touch-)LCD-1.69, which is the only board family found with that feature set. The match is circumstantial, not proven.

Ways to confirm on the physical board or listing photos:
- Silkscreen showing "ESP32-S3-LCD-1.69" or "ESP32-S3-Touch-LCD-1.69", the Waveshare logo, and a "V2QC" mark (new revision).
- A W25Q128 flash chip, ETA6098 charger, QMI8658 and PCF85063 near the board edge, and an MX1.25 battery connector.
- An I2C scan on GPIO11/GPIO10 should find 0x6B (IMU) and 0x51 (RTC), plus 0x15 on the touch variant. This check is non-destructive.
- An ESP-IDF boot log or `esptool flash_id` should report 16 MB flash, and PSRAM init should report 8 MB octal.

## 5. Remaining unknowns and caveats

1. **Hardware revision of the purchased unit** (V1 with GPIO35/36/33/41 vs V2/V2.1 with GPIO41/40/42/39) is not known. Suggested firmware approach: detect at runtime, or make it a build option.
2. **Inference, not verified here:** on ESP32-S3R8 parts the in-package octal PSRAM uses GPIO35-37. That would conflict with the V1 assignment of SYS_EN/SYS_OUT to GPIO35/36 and may be why V2 moved them. This comes from general ESP32-S3 knowledge; it was not checked against an Espressif document in this session.
3. **Touch controller exact part** (CST816T vs CST816D vs CST816S) is inconsistent in Waveshare's documentation. All share I2C address 0x15 and a compatible register set; the shipped code uses CST816x/CST816S drivers.
4. **IMU INT pin naming** (INT1 vs INT2 on GPIO38): the schematic net is QMI_INT2; [DOCS-T] contradicts itself.
5. **"Buzzer enable pin"**: [FAQ-T] says to ensure the "buzzer enable pin is pulled low" to avoid heating. No separate enable pin was found; the buzzer appears to be driven directly by "Buzz" (GPIO33 or GPIO42 through a transistor). Keep the buzzer GPIO LOW when idle.
6. **Stale defines in vendor code:** [PINCFG] contains `#define XPOWERS_CHIP_AXP2101`, but no AXP2101 appears in any schematic (the charger is ETA6098), so it is likely a copy-paste leftover. The Waveshare Arduino page mentions a commented-out `LCD_EN` on GPIO38 in example 10, which conflicts with GPIO38 being the IMU interrupt. Neither should be trusted.
7. **Not found:** whether the ADC reference (3.3 V full-scale in the demo) is calibrated; the exact battery capacity shipped; the RTC backup battery type; the non-touch board's ESP-IDF BSP (only the touch BSP was found); a repo for the non-touch board (`github.com/waveshareteam/ESP32-S3-LCD-1.69` returned 404).
8. **Non-touch V1 schematic** (https://files.waveshare.com/wiki/ESP32-S3-LCD-1.69/ESP32-S3-LCD-1.69(2).pdf) was not text-extracted. Its old-revision pins come from [WIKI-N]'s old/new table and [SP] (GPIO35/36/33).
9. Schematic text was extracted with `pdftotext -layout` from Altium PDFs. Net-to-GPIO pairs were read from the schematics' label tables (for example "SYS_EN GPIO41"). They were cross-checked against vendor code wherever code exists.

## 6. Quick pin map (Waveshare ESP32-S3-(Touch-)LCD-1.69)

```
LCD (ST7789V2, SPI, 240x280, offset x=0 y=20, invert on, RGB565)
  DC=4  CS=5  SCK=6  MOSI=7  RST=8  BL=15 (PWM, active high)
I2C (shared)  SDA=11  SCL=10
  CST816T touch 0x15 (touch variant)  RST=13  INT=14
  QMI8658C IMU  0x6B  INT(QMI_INT2)=38
  PCF85063ATL RTC 0x51  INT: V1=41 / V2=39
Power latch SYS_EN (out, HIGH=stay on):  V1=35 / V2=41
PWR key sense SYS_OUT (in, LOW=pressed):  V1=36 / V2=40
Buzzer:                                   V1=33 / V2=42
BOOT=0   RST=CHIP_PU   BAT_ADC=1 (x3 divider, 200k/100k)
USB native D-=19 D+=20   UART0 TX=43 RX=44
Flash 16MB (W25Q128JVSIQ)   PSRAM 8MB octal (ESP32-S3R8)
```
