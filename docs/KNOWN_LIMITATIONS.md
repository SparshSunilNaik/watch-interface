# Known limitations

Honest list of what this version does not do or has not proven. Items are
grouped by how much they matter for a pilot.

## A. Not validated

1. **No physical hardware testing.** The firmware has never run on the watch.
   Display init, offsets, colours, buttons, the power latch, touch, LittleFS
   durability under power loss, Wi-Fi behaviour and timing are unverified on
   the device (see [PORTING.md](PORTING.md)).
2. **Board identity and revision** of the AliExpress unit are inferred from
   documentation (Waveshare ESP32-S3-LCD-1.69, V1 or V2 unknown).
3. **Battery** reading is disabled on the firmware (uncalibrated divider and
   no fuel gauge); the simulator shows a fixed value clearly labelled "SIM".
4. **Real camera integration**: only the simulated camera exists. Event ids,
   apple tracking ids and attribute semantics of a real vision system may
   differ and must be mapped to this protocol.
5. **Field conditions**: latency over a real Wi-Fi network, sunlight
   readability of the display, glove-friendly buttons and battery runtime are
   unknown.

## B. Design limitations

1. **Plain HTTP, static bearer tokens, compile-time Wi-Fi credentials** — see
   [SECURITY.md](SECURITY.md).
2. **Network topology is assumed**: camera, watch and control center reach
   each other over IP (same Wi-Fi). A head-mounted camera talking directly to
   the watch (SoftAP, BLE, ESP-NOW) is not implemented.
3. **Clock**: the firmware relies on SNTP. The on-board PCF85063 RTC is not
   used, so after a power loss without network the clock is invalid until
   SNTP succeeds; records then carry `watch_clock_valid: false` and their
   reporting day is unreliable, and staleness checks are skipped.
4. **Reporting day** is based on the watch's receipt time with a fixed UTC
   offset (no daylight-saving rules). The mock control center's "today" uses
   the UTC date.
5. **Decision lookup** keeps the 64 most recent decisions in RAM. After a
   restart, earlier decision ids are unknown (a late confirmation is recorded
   with decision `UNKNOWN`). The decision *attributes* are stored with each
   harvest record.
6. **One camera per watch** is assumed for the UI (the last camera seen is
   shown); the API accepts any camera id.
7. **Storage capacity**: when `max_records` unsynchronised records exist
   (2000 simulator / 4000 firmware) the watch refuses new confirmations with
   507 rather than overwrite data. With the control center reachable this
   never happens in practice.
8. **No OTA update, no remote configuration** of thresholds; policy changes
   require a new build (thresholds are in `PolicyConfig`).
9. **Session model** is minimal: start/end, optional label, auto-start on the
   first pick; no worker or row/block metadata (deliberately — none was
   provided and none was invented).
10. **The demo policy is not agronomic advice**: thresholds (ripeness 0.80,
    confidence 0.85, reject damaged) are placeholders for demonstration.

## C. Mock control center

It is a reference receiver for the protocol and a demo dashboard, not a
product: single SQLite file, no user accounts, unauthenticated query
endpoints, no retention policy, no multi-tenant separation, no high
availability, request log trimmed to 2000 rows.

## D. Tooling

1. The Windows tooling assumes PowerShell 5.1+, Python 3.11 (`py` launcher)
   and Node.js ≥ 20.19 for the dashboard.
2. PlatformIO's first install downloads ~1.5 GB; on a slow connection this
   takes hours. On Windows its package directory must be a short path
   (see [PORTING.md](PORTING.md#2-install-the-toolchain)).
3. The firmware build uses the Arduino-ESP32 framework (4.x) on top of
   ESP-IDF; a pure ESP-IDF build is possible (the adapters use IDF APIs) but
   not set up.
