# Bringing the firmware up on the real watch

The firmware in `firmware/` reuses the complete shared application. What has
been done and what has not:

| Step | Status |
|---|---|
| Shared code runs in the Windows simulator, tested | done |
| ESP32 adapters written against ESP-IDF/Arduino APIs | done |
| `pio run` compile for ESP32-S3 | done: all 3 environments compile and link (`docs/PROGRESS.md`, M6) |
| Flashed and run on hardware | **not done** (no hardware available) |

Follow these steps in order; each one isolates one risk.

### 1. Identify the board
Read the PCB silkscreen: model (touch or not) and whether "V2QC" is printed
(V2) or not (V1). Pick the environment from the table in
[HARDWARE.md](HARDWARE.md#3-how-the-firmware-uses-the-hardware). Photograph
the board for the records.

### 2. Install the toolchain
```powershell
powershell -ExecutionPolicy Bypass -File scripts\bootstrap.ps1 -WithFirmware
```
This installs PlatformIO 6.2.0 into `.tools\pio-venv`. The first build
downloads about 1.5 GB (Xtensa toolchain, Arduino-ESP32 4.x framework and its
precompiled ESP-IDF libraries). The project pins
`platformio/espressif32@9.0.0`, `lvgl/lvgl@9.4.0` and
`bblanchon/ArduinoJson@7.4.3`.

**Windows path limit:** the framework's precompiled libraries contain header
files ~225 characters deep, so PlatformIO's package directory
(`PLATFORMIO_CORE_DIR`) must be at most ~30 characters long unless Windows
long paths are enabled. `scripts\build-firmware.ps1` uses
`<parent of the repository>\.pio` when the repository path is long (for this
checkout: `D:\Watch\.pio`), or whatever `-CoreDir` / `PLATFORMIO_CORE_DIR`
says, e.g. `C:\pio`.

### 3. Configure secrets
Copy `firmware/include/secrets.example.h` to `firmware/include/secrets.h`
(git-ignored) and fill in Wi-Fi, control-center URL and tokens. For the first
bring-up leave Wi-Fi empty: the watch then runs stand-alone.

### 4. Build
```powershell
powershell -ExecutionPolicy Bypass -File scripts\build-firmware.ps1 -Environment waveshare_s3_lcd169_v2
powershell -ExecutionPolicy Bypass -File scripts\build-firmware.ps1 -All
```
Expect a `#warning` if `secrets.h` is missing (by design). Build-system
details live in `firmware/scripts/shared_paths.py` (absolute include paths for
`shared/` and `lv_conf.h`, framework library include paths, and skipping
LVGL's ARM-only assembly files).

### 5. Flash and open the serial console
Connect USB-C. If the port does not appear, hold BOOT, tap RST, release BOOT
(download mode).
```powershell
powershell -ExecutionPolicy Bypass -File scripts\build-firmware.ps1 -Environment waveshare_s3_lcd169_v2 -Target upload
powershell -ExecutionPolicy Bypass -File scripts\build-firmware.ps1 -Environment waveshare_s3_lcd169_v2 -Target monitor
```
Expected log lines: `[elma] firmware 1.0.0 on waveshare-…`,
`[elma] device=elma-watch-xxxxxx storage=ok …`.

### 6. Verify the display
The boot screen should appear, then "WAITING – no camera". Check: picture
centred (offset Y = 20), colours correct (green PICK accents, not magenta →
otherwise toggle `kLcdInvertColors` or the RGB/BGR order in `display.cpp`),
no tearing. Compare with `docs/screenshots/ui/02-waiting-for-camera-native.png`.

### 7. Verify the buttons (and touch)
BOOT short press must cycle Home → Session → Device; PWR must return Home.
Long press BOOT twice on the Session page starts/ends a session. On the touch
variant, tap the screen. If PWR does nothing, the revision (step 1) is
probably wrong.

### 8. Verify storage durability
Start a session from the watch, then power-cycle (unplug USB). After reboot
the Session page must still show it; the serial log must report
`storage=ok`. Later (step 10) repeat with harvested records and compare the
counts before and after.

### 9. Join Wi-Fi and check the API
Fill `ELMA_WIFI_SSID/PASSWORD`, rebuild, flash. The Device page shows
`Watch API <ip>:8711`. From the PC on the same network:
```powershell
Invoke-RestMethod http://<watch-ip>:8711/health
```
The Device page "Clock" row must change to "UTC synced" once SNTP succeeded.

### 10. Run the camera simulator against the real watch
```powershell
$env:ELMA_CAMERA_TOKEN = "<token from secrets.h>"
.venv\Scripts\elma-camera scenario demo --watch-url http://<watch-ip>:8711
```
Check that the decisions appear on the watch within a fraction of a second
and that the totals match the scenario output (4 counted, 1 duplicate,
1 deviation for `demo`).

### 11. Connect the control center
Start the demo on the PC with `scripts\start-demo.ps1 -Lan` (Windows may ask
about network access — allow *private* networks only). Set `ELMA_HUB_URL`
to `http://<pc-ip>:8710` and `ELMA_HUB_TOKEN` to the value in
`.demo\secrets.env`, rebuild, flash. The dashboard must list the watch;
stopping the control center must show "Hub offline · N queued" on the watch,
restarting it must drain the queue.

### 12. Battery, power and soak test
Only after everything above works: measure the battery voltage with a meter,
compare with `analogReadMilliVolts(1) × 3`, then enable
`-DELMA_BATTERY_ADC=1` (and adjust the curve in `esp_platform.cpp`). Run the
`rapid` and `recovery` scenarios for at least an hour, power-cycle several
times, and confirm watch and control-center totals still agree.

## If something does not work

| Symptom | First thing to check |
|---|---|
| Black screen, serial OK | backlight GPIO15, `display.cpp` init errors in the log |
| Picture shifted by 20 rows | `kLcdOffsetY` |
| Wrong colours | `kLcdInvertColors`, `LCD_RGB_ELEMENT_ORDER_RGB/BGR`, RGB565 byte swap |
| Watch switches off when PWR released (battery) | wrong revision → SYS_EN pin |
| `STORAGE FAULT` | partition table flashed? (`pio run -t erase` then upload) |
| Camera requests time out | Wi-Fi power save, firewall on the PC, same subnet? |
| `Hub login failed` | `ELMA_HUB_TOKEN` must equal the control center's token |

## Porting to a different board

Only `firmware/include/board_config.h` and the files in `firmware/src/`
should need changes: implement the HAL interfaces of `shared/hal/hal.h`
(clock, file system, HTTP client, battery, identity), a display flush
callback for LVGL, and feed button levels into `hal::ButtonClassifier`.
Keep LVGL calls on one task. Do not change `shared/` for a board port.
