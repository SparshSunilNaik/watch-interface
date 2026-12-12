# Elma harvesting watch

Software for a wrist-worn harvesting assistant. A head-mounted camera
observes apples; the **watch decides PICK or SKIP**, shows it to the worker,
counts only **confirmed, unique picks**, stores them durably and synchronises
them to a control center (with offline queueing).

![Watch PICK screen](docs/screenshots/live/02-pick-framed.png)

> **Scope of this repository.** An independent software demonstration and
> integration package prepared by Sparsh Naik for evaluation by Elma Labs. It is
> not an official Elma Labs product or release and implies no endorsement. It
> is **not production-ready**: the camera and control center are simulated or
> mock components, the decision policy is placeholder demonstration logic, and
> the ESP32-S3 firmware **compiles but has not been flashed or tested on the
> physical watch** (see [Known limitations](docs/KNOWN_LIMITATIONS.md)).

## Status

| Component | Implemented | Tested | Runs where | Hardware validated |
|---|---|---|---|---|
| Shared watch application (C++17, LVGL 9.4) | yes | unit + E2E | simulator | **no** |
| Windows watch simulator (SDL2) | yes | E2E, screenshots | Windows | n/a |
| ESP32-S3 firmware (PlatformIO, Arduino-ESP32 4.x) | yes | **compiles** for all 3 board variants — see [PROGRESS](docs/PROGRESS.md#m6--esp32-firmware) | not run | **no** |
| Camera simulator (Python) | yes | integration + E2E | Windows | n/a (simulated camera) |
| Mock control center (FastAPI + SQLite) | yes | integration + E2E | Windows | n/a |
| Dashboard (React + TypeScript) | yes | browser test | browser | n/a |
| JSON contracts | yes | schema + live conformance | — | — |

Battery level in the simulator is **simulated** and labelled "SIM".

## Quick start (Windows)

```powershell
powershell -ExecutionPolicy Bypass -File scripts\bootstrap.ps1 -WithBrowserTests
powershell -ExecutionPolicy Bypass -File scripts\start-demo.ps1 -Fresh -Scenario demo
```

* Watch simulator window — Space/Enter = button A, Esc = button B
* Dashboard — http://127.0.0.1:8710/
* Camera console — http://127.0.0.1:8712/

Stop: `powershell -ExecutionPolicy Bypass -File scripts\stop-demo.ps1`.
Tests: `powershell -ExecutionPolicy Bypass -File scripts\test-all.ps1`.
Firmware: `powershell -ExecutionPolicy Bypass -File scripts\build-firmware.ps1 -All` (after `bootstrap.ps1 -WithFirmware`).

## Website and videos

**Showcase site:** <https://sparshsunilnaik.github.io/watch-interface/> — the
workflow, the product film, a browser-only simulation of the watch's counting
rules, the recorded software walkthrough, the architecture and test results.
Source in [`site/`](site/README.md) (React + TypeScript + Vite), deployed by
`.github/workflows/deploy-pages.yml`.

```powershell
cd site
npm ci
npm run dev       # http://127.0.0.1:5174/watch-interface/
npm run build     # production build in site/dist
npm run preview   # http://127.0.0.1:4173/watch-interface/
```

The two videos (product film, 1:50; software walkthrough, 2:32) are recordings
of the desktop simulation and are served from `site/public/videos/`. How they
were made: [tools/video](tools/video/README.md).

## Layout

```
shared/          watch application shared by simulator and firmware
  core/ policy/ storage/ protocol/ sync/ ui/ hal/ config/
simulator/watch/ Windows simulator (CMake, SDL2, cpp-httplib)
simulator/camera/ camera simulator (Python: CLI + browser console)
firmware/        ESP32-S3 PlatformIO project
control-center/  mock control center (backend/) and dashboard (frontend/)
contracts/       JSON schemas and examples (protocol 1.0)
tests/           unit/ (C++), integration/, e2e/ (Python)
scripts/         bootstrap, build, test, demo start/stop
docs/            documentation (below)
site/            GitHub Pages showcase website (static)
tools/video/     tooling that recorded and rendered the two videos
```

## Documentation

| Document | Contents |
|---|---|
| [ARCHITECTURE](docs/ARCHITECTURE.md) | components, data flow, threads, storage, UI states |
| [API](docs/API.md) | watch, control-center and camera-console endpoints |
| [PROTOCOL](docs/PROTOCOL.md) | counting rules, reason/error codes, idempotency, sync |
| [HARDWARE](docs/HARDWARE.md) | target board, documented vs assumed facts |
| [PORTING](docs/PORTING.md) | 12-step bring-up on the real watch |
| [DEMO](docs/DEMO.md) | running and presenting the demo |
| [TESTING](docs/TESTING.md) | test suites, how to run them, latest results |
| [SECURITY](docs/SECURITY.md) | what is protected and what is not |
| [KNOWN_LIMITATIONS](docs/KNOWN_LIMITATIONS.md) | honest list of gaps |
| [HANDOVER](docs/HANDOVER.md) | for the receiving engineer: where to start, open questions |
| [PROGRESS](docs/PROGRESS.md) | milestones M0–M10 with evidence |
| [examples](docs/examples/) | curl and PowerShell API examples |

## Pinned toolchain

C++: WinLibs GCC 16.2.0, CMake 3.31, Ninja, SDL2 2.32.10, LVGL 9.4.0,
ArduinoJson 7.4.3, cpp-httplib 0.70.0, doctest 2.5.3.
Python 3.11: FastAPI, uvicorn, pydantic 2, httpx, pytest, Playwright
(`requirements-dev.txt`). Dashboard: React 19, Vite 8, TypeScript 5.9.
Firmware: PlatformIO `espressif32@9.0.0`.
All toolchains are installed project-locally under `.tools/` by
`scripts/bootstrap.ps1` (SHA-256 verified downloads).
