# Testing

## Run everything

```powershell
powershell -ExecutionPolicy Bypass -File scripts\test-all.ps1            # all suites
powershell -ExecutionPolicy Bypass -File scripts\test-all.ps1 -SkipE2E   # no process-level tests
powershell -ExecutionPolicy Bypass -File scripts\test-all.ps1 -UiScreenshots  # also refresh docs/screenshots/ui
```

Prerequisite: `scripts\bootstrap.ps1 -WithBrowserTests` (once).

## Suites

| Suite | Where | What it proves | Runner |
|---|---|---|---|
| C++ unit | `tests/unit/*.cpp` (doctest) | business rules (counting, duplicates, deviations, out-of-order, stale decisions, sessions, day rollover), ledger durability (restart, torn line repair, capacity, compaction, concurrency), policy, strict JSON codec, sync (acks, partial/malformed acks, backoff, auth errors, heartbeats), UI (every state renders headless without clipping/overlap, navigation, long values fit), networking over real loopback sockets | `scripts\build-sim.ps1 -Test` (CTest) |
| Control center | `tests/integration/test_control_center.py` | auth, validation (422 per field), idempotent ingestion, partial batch rejection, heartbeats, summaries, outage switch, loopback-only admin | pytest + FastAPI TestClient |
| Camera simulator | `tests/integration/test_camera_sim.py` | the simulator never decides by itself, retries reuse identical payloads, every scenario's expectations, console API | pytest + fake watch (httpx MockTransport) |
| Contracts | `tests/integration/test_contracts.py` | every example validates against its JSON schema; unknown fields rejected; time zone required; control-center models accept the examples | pytest + jsonschema |
| End to end | `tests/e2e/test_end_to_end.py` | real watch executable + real control-center process over HTTP on free ports (see below) | pytest |
| Live contracts | `tests/e2e/test_contracts_live.py` | messages produced by the running processes conform to the schemas | pytest |
| Browser | `tests/e2e/test_dashboard_browser.py` | dashboard renders live data from a real stack, outage toggle works; saves `.demo/test-artifacts/dashboard.png` | pytest + Playwright (Chromium) |

### End-to-end scenario (`test_full_system`)

1. Starts `elma_watch_sim.exe --headless` and `python -m elma_control_center`
   with test tokens on free loopback ports; separate data directories.
2. Camera request without the token → 401 `UNAUTHORIZED`.
3. PICK and SKIP decisions over HTTP; the watch's reported `display`
   matches (screen PICK / SKIP, titles).
4. Runs the camera simulator's `demo` scenario and the edge scenarios
   (duplicate detections, duplicate confirmations, out-of-order, invalid
   input). Hub authentication failures are covered by the control-center
   integration tests and the sync unit tests.
5. **Kills the control-center process**: the watch keeps counting, reports
   `offline` and a growing queue; restarts it: the queue drains and totals
   match.
6. **Hard-kills the watch process** (no shutdown), restarts it on the same data
   directory: totals unchanged, replaying the same events gives `duplicate`,
   a new detection for a harvested apple gives `ALREADY_HARVESTED`.
7. Camera heartbeats stop → `CAMERA_DISCONNECTED`, decision removed.
8. Final reconciliation: watch lifetime count = control-center total =
   number of unique confirmed apples; deviations equal.

Other E2E tests: storage full (`--max-records 3`) answers 507 without losing
records; clock/timestamp handling (UTC, receipt vs source time).

## Latest results

Executed on 2026-12-12 with `scripts\test-all.ps1` on Windows 11
(GCC 16.2.0, Python 3.11, Node 26):

| Suite | Result |
|---|---|
| C++ unit (doctest) | **51 / 51 test cases passed, 964 / 964 assertions** |
| Dashboard type-check + production build | passed |
| Python integration (control center, camera simulator, contracts) | **62 passed, 0 failed** |
| End-to-end + live contracts + browser | **5 passed, 0 failed** (≈ 39 s) |
| Firmware build (3 PlatformIO environments, clean) | **3 / 3 succeeded** |

The E2E and browser suite was additionally run three times in a row
without failure during development.

## Manual checks performed

* Demo launcher: `start-demo.ps1 -Fresh -Scenario demo`, port-conflict
  refusal (foreign process left running), `stop-demo.ps1` frees all ports,
  including after the simulator restarted itself; launcher output can be
  piped without hanging.
* `docs/examples/powershell-examples.ps1` and the curl examples executed
  against a running demo.
* LAN mode: debug endpoints answer 403 from the LAN address, `/health` 200.
* Screenshots of all states reviewed (`docs/screenshots/`).

## Not covered by automated tests

* Firmware: compiled and linked for all three environments
  (see [PROGRESS.md](PROGRESS.md#m6--esp32-firmware)); no on-target tests, no
  hardware.
* The SDL window itself (the UI is tested through the same LVGL code
  rendered headless).
* Long-duration soak and power-loss tests on real flash.
