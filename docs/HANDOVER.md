# Handover

For: Luc, Elma Labs. Purpose: get you from a fresh clone to a running demo,
a green test suite and a plan for the first hardware session.

## 1. What you are receiving

| Part | State |
|---|---|
| Shared watch application (`shared/`, C++17 + LVGL 9.4) | implemented, unit tested |
| Windows watch simulator (`simulator/watch/`) | implemented, runs the shared code unchanged, tested end to end |
| ESP32-S3 firmware (`firmware/`) | implemented against vendor documentation; **compiles and links for all 3 board variants** ([PROGRESS.md](PROGRESS.md#m6--esp32-firmware)); **never run on hardware** |
| Camera simulator (`simulator/camera/`, Python) | implemented, tested |
| Mock control center + dashboard (`control-center/`) | implemented, tested (reference receiver, not production) |
| Contracts (`contracts/`) | JSON Schema 2020-12 + examples, conformance tested against the live processes |
| Documentation (`docs/`) | this set |

## 2. Fresh clone to running demo (about 10 minutes plus downloads)

Prerequisites on the PC: Windows 10/11, PowerShell 5.1+, Python 3.11 (`py`
launcher), Node.js ≥ 20.19, Git. Nothing else is installed system-wide.

```powershell
powershell -ExecutionPolicy Bypass -File scripts\bootstrap.ps1 -WithBrowserTests
powershell -ExecutionPolicy Bypass -File scripts\start-demo.ps1 -Fresh -Scenario demo
```

Then follow the walkthrough in [DEMO.md](DEMO.md#4-a-five-minute-walkthrough).
Stop with `scripts\stop-demo.ps1`.

## 3. Tests

```powershell
powershell -ExecutionPolicy Bypass -File scripts\test-all.ps1
```

Runs the C++ unit tests, builds the dashboard, then the Python integration,
end-to-end (real processes) and browser tests. Details and the latest counts
in [TESTING.md](TESTING.md).

## 4. Where to change things

| You want to … | Change |
|---|---|
| use a real decision model or different thresholds | implement `elma::DecisionPolicy` (`shared/policy/policy.h`) or change `PolicyConfig`; bump `policy_version` |
| change texts/colours/layout on the watch | `shared/ui/view_model.cpp` (texts, pure functions), `shared/ui/theme.h`, `shared/ui/watch_ui.cpp` |
| change timing (decision lifetime, camera timeout, batch size) | `shared/core/config.h` (`WatchConfig`) |
| add a field to a message | `shared/protocol/codec.cpp` (watch), `control-center/backend/elma_control_center/models.py`, `contracts/` (regenerate examples, keep `1.x` compatible, see [PROTOCOL.md](PROTOCOL.md#2-versioning)) |
| support another board | `firmware/include/board_config.h`, `firmware/src/*` (see [PORTING.md](PORTING.md#porting-to-a-different-board)) |
| connect a real camera | map its events onto `POST /api/v1/camera/detections` and `/harvest-events` ([API.md](API.md)) |
| connect a real control center | implement the server side of [API.md §2](API.md#2-control-center-api-watch--control-center); the mock is the reference |

## 5. First hardware session (checklist)

1. Identify board and revision; pick the PlatformIO environment.
2. Build and flash without Wi-Fi; check display, buttons, storage
   (PORTING steps 1–8).
3. Add Wi-Fi, run the camera simulator against the watch, then the control
   center in `-Lan` mode (steps 9–11).
4. Record findings (offsets, colours, button behaviour, power latch) in
   `docs/HARDWARE.md`, moving items from "documented" to "measured".

## 6. Decisions taken without input (please review)

1. **A pick after SKIP is counted** (with `policy_deviation: true`), because
   the apple *was* harvested; the deviation is reported separately.
2. **Unknown decision → `UNKNOWN`, still counted.** A real pick should not be
   lost because a decision expired or the watch restarted.
3. **Confirmation confidence < 0.5 → not counted** (threshold in
   `WatchConfig`).
4. **Reporting day = watch receipt date + fixed UTC offset**, default UTC.
5. **Sessions auto-start** on the first counted pick; they never auto-end.
6. **One apple id counts at most once, forever** (per watch ledger window,
   which keeps all unsynchronised and the last ≥ 200 synchronised records).
7. **Control-center outage is a footer warning, not a full screen**, because
   harvesting continues normally.
8. **Battery is not displayed on the firmware** until the ADC is calibrated.

## 7. Repository and publishing

All work is committed on the local `main` branch with conventional commit
messages. **Nothing has been pushed**: the configured remote
(`origin` → `github.com/SparshSunilNaik/watch-interface`) is public, and
publishing Elma Labs work there needs explicit confirmation. Before pushing:

1. Decide on repository visibility (private recommended) — the owner changes
   it on GitHub; no script does.
2. `git status` must be clean; check that no `secrets.h`, `.demo/` or `.tools/`
   content is tracked: `git ls-files | Select-String "secrets|\.demo|\.tools"`
   should only list `firmware/include/secrets.example.h`.
3. `git push -u origin main`.

Large or generated content is not committed: toolchains (`.tools/`), Python
venv, `node_modules`, build directories, demo databases and logs.

## 8. Open questions for Elma Labs

1. Which camera/vision system, and how does it reach the watch (same Wi-Fi,
   direct link, BLE)? This drives the transport and the security design.
2. What identifies a worker/team/row in reports, if anything? (Deliberately
   not invented.)
3. Local reporting time zone and daylight-saving handling.
4. Real decision criteria (ripeness/colour/size per variety) to replace the
   demo policy.
5. Target control-center platform and authentication model.
6. Battery runtime target for a shift; acceptable to keep Wi-Fi always on?
