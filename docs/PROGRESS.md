# Progress log (milestones M0–M10)

Legend: **implemented** = code exists · **tested** = covered by automated
tests that were executed · **simulated** = runs against simulated peers or a
simulated device · **compiled** = built for the ESP32-S3 target ·
**hardware-validated** = run on the physical watch (nothing is).

Latest full test run: see [TESTING.md](TESTING.md#latest-results).

## M0 — Environment, hardware research, architecture, repository

* Windows 11, project-local toolchains (`scripts/bootstrap.ps1`, SHA-256
  verified): WinLibs GCC 16.2.0, CMake/Ninja (pip), SDL2 2.32.10, Python 3.11
  venv, Node.js packages, PlatformIO 6.2 in `.tools/pio-venv`.
* Hardware research: [research/hardware-research-2026-12-12.md](research/hardware-research-2026-12-12.md),
  summarised in [HARDWARE.md](HARDWARE.md) (documented vs assumed).
* Architecture: [ARCHITECTURE.md](ARCHITECTURE.md).
* Evidence: commit `93d4ca4` (scaffold + bootstrap).

## M1 — Shared core, state machine, decision policy

* `shared/core` (WatchCore, display state machine), `shared/policy`
  (`DecisionPolicy`, `DemoThresholdPolicy`).
* Status: implemented, **tested** (C++ unit tests `test_policy.cpp`,
  `test_harvest.cpp`, `test_time_util.cpp`).
* Evidence: commit `f225681`.

## M2 — LVGL watch interface and Windows simulator

* `shared/ui` (LVGL 9.4, 240×280), `simulator/watch` (SDL2 window with
  bezel and side buttons, keyboard/mouse input, F12 screenshots, debug API).
* Status: implemented, **tested** (`test_ui.cpp` renders every state
  headless, checks layout bounds/clipping and writes
  `docs/screenshots/ui/`), runs on Windows.
* Evidence: commits `437016e`, `618df61`, `81859b1`, `0268e98`.

## M3 — Camera-facing network API and camera simulator

* Watch API (`shared/protocol`, cpp-httplib / esp_http_server adapters);
  Python camera simulator with 12 seeded scenarios, auto/manual modes, CLI
  and browser console (`simulator/camera`).
* Status: implemented, **tested** (`test_protocol.cpp`, `test_network.cpp`
  over real loopback sockets, `tests/integration/test_camera_sim.py`, E2E).
* Evidence: commits `f225681`, `c78dd69`.

## M4 — Persistence, sessions, synchronisation

* `HarvestLedger` (CRC-framed append-only logs, fsync, torn-write repair,
  compaction), sessions, `SyncService` (batches, acks, backoff, heartbeats).
* Status: implemented, **tested** (unit tests incl. torn final line repair,
  capacity, compaction, restart, concurrency; E2E hard-kill of the watch process followed by
  idempotent replay; storage-full 507 test).
* Evidence: commits `f225681`, `a0e76f7`, `f569977`.

## M5 — Mock control center and dashboard

* FastAPI + SQLite backend (idempotent ingestion, per-record validation,
  outage switch); React + TypeScript dashboard (KPIs, devices with
  "counts match" parity, sessions, events with deviation badges, request log).
* Status: implemented, **tested** (`tests/integration/test_control_center.py`,
  Playwright browser test, E2E).
* Evidence: commits `c3a6da8`, `659eee9`, `7559423`.

## M6 — ESP32 firmware

* `firmware/`: PlatformIO project (3 environments: V2 non-touch default, V1
  non-touch, V2 touch), board configuration layer
  (`include/board_config.h`), adapters for display (esp_lcd ST7789), buttons,
  CST816T touch, LittleFS, SNTP clock, Wi-Fi, esp_http_server,
  esp_http_client; the shared code is consumed as a PlatformIO library
  (`shared/library.json`).
* Status: implemented; compile result below; **not hardware-validated**.
* Compile result (2026-12-12, clean build, `scripts\build-firmware.ps1 -All`,
  PlatformIO 6.2.0, espressif32 9.0.0, Arduino-ESP32 4.x / ESP-IDF 6.1,
  xtensa-esp-elf GCC 15.2.0): **all three environments compile and link.**

  | Environment | RAM (static) | Flash (app partition 4 MB) | firmware.bin |
  |---|---|---|---|
  | `waveshare_s3_lcd169_v2` | 98,416 B (30.0 %) | 1,579,202 B (37.7 %) | 1,597,856 B |
  | `waveshare_s3_lcd169_v1` | 98,416 B (30.0 %) | 1,579,202 B (37.7 %) | 1,597,856 B |
  | `waveshare_s3_touch_lcd169_v2` | 99,824 B (30.5 %) | 1,611,782 B (38.4 %) | 1,630,992 B |

  Warnings: only the intentional `#warning` that `secrets.h` is absent (one
  per environment). Built without `secrets.h`, i.e. with empty Wi-Fi and
  control-center settings. Not flashed, not run.
* Fixes needed to get there: PlatformIO package directory moved to a short
  path (Windows 260-character limit, see PORTING step 2); absolute include
  paths for `shared/` and `lv_conf.h`; explicit framework library
  dependencies (`FS`, `Networking`); LVGL's ARM-only assembly skipped; two
  `printf` format fixes (`uint32_t` is `unsigned long` on Xtensa).
* Evidence: commit `6227ae2` and later firmware commits.

## M7 — Launchers, automated tests, network integration validation

* `start-demo.ps1` / `stop-demo.ps1` (port checks without killing foreign
  processes, generated tokens, pid + start-time tracking, LAN mode);
  `scripts/test-all.ps1`.
* E2E tests start the real watch executable and the real control center as
  separate processes on free ports and drive them over HTTP: PICK/SKIP UI
  states, duplicates, out-of-order, invalid input, control-center kill and
  restart (offline queue + drain), watch hard-kill and restart (persistence),
  camera disconnect, final watch ↔ control-center reconciliation.
* Status: implemented, **tested** — results in [TESTING.md](TESTING.md).
* Evidence: commits `a1c3a9b`, `f569977`, `0fe32ee`, `532de00`.

## M8 — UI quality review

* Screenshots of every state reviewed at native 240×280 and at 2× framed
  presentation; issues fixed during development (footer chip instead of
  full-screen hub warning, stale decision removal, text fitting checks in
  `test_ui.cpp`, window visibility when launched hidden).
* Artefacts: `docs/screenshots/ui/` (22 states from the UI tests),
  `docs/screenshots/live/` (running demo: ready, PICK, confirmed, SKIP, hub
  offline with camera connected, camera disconnected, session summary,
  device info, dashboard, camera console).
* Status: done (simulated display; colours on the real panel unverified).
* Evidence: commit `5cf36c8`.

## M9 — Documentation and handover

* README, ARCHITECTURE, API, PROTOCOL, HARDWARE, PORTING, DEMO, TESTING,
  SECURITY, HANDOVER, KNOWN_LIMITATIONS, this log; JSON schemas and examples
  (`contracts/`, conformance-tested against live processes); curl and
  PowerShell examples (executed against a running demo).
* Evidence: commits `1a56d47`, `f4b020b` and the final docs commit.

## M10 — Optional demonstration video

**Produced** after the developer approved it: a 110-second, 1920×1080 H.264
product walkthrough, delivered outside the repository (videos are never
committed). Method: the upstream Brag project (github.com/latent-spaces/brag,
MIT) was reviewed and its instruction-only `brag-slim` skill used. The full
Brag pipeline needs extra rendering tooling, so the equivalent local workflow
in [tools/video](../tools/video/README.md) was used:

* scripted, deterministic recording of the running demo (Playwright and HTTP);
* an HTML composition rendered frame by frame;
* FFmpeg encoding;
* a score synthesised with NumPy.

Every UI frame comes from the running software:

* the watch simulator's actual LVGL frames;
* the simulated camera's console;
* the mock control center's dashboard;
* a genuine outage and resynchronisation.

The video labels each component as a simulator or mock. It states that
physical hardware validation is pending and shows no hardware footage.
