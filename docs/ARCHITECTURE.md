# Architecture

This document describes how the Elma harvesting watch software is put together:
the shared application, the two platform targets (Windows simulator and
ESP32-S3 firmware), and the two demonstration services (camera simulator and
mock control center).

## 1. System overview

```mermaid
flowchart LR
  subgraph Field["On the worker"]
    CAM["Head-mounted camera<br/>(simulated: simulator/camera)"]
    subgraph Watch["Watch (ESP32-S3 firmware or Windows simulator)"]
      API["Watch API<br/>HTTP :8711"]
      CORE["WatchCore<br/>decisions, counting, sessions"]
      POL["DecisionPolicy<br/>(DemoThresholdPolicy)"]
      LED["HarvestLedger<br/>append-only, CRC-checked"]
      UI["WatchUi (LVGL)<br/>240x280"]
      SYNC["SyncService<br/>batches + heartbeats"]
    end
  end
  CC["Control center<br/>(mock: control-center/backend :8710)"]
  DASH["Dashboard<br/>(control-center/frontend)"]

  CAM -- "heartbeat / detection / harvest event<br/>(JSON over HTTP, bearer token)" --> API
  API -- "decision (synchronous)" --> CAM
  API --> CORE
  CORE --> POL
  CORE --> LED
  CORE --> UI
  SYNC -- "reads queue" --> CORE
  SYNC -- "POST batches / heartbeats<br/>(bearer token)" --> CC
  CC -- "ack: accepted / duplicates / rejected" --> SYNC
  CC --> DASH
```

ASCII version (for terminals):

```
 camera ──HTTP──▶ [ watch API ]──▶ WatchCore ──▶ DecisionPolicy
   ▲                    │             │  │
   └──── decision ◀─────┘             │  └──▶ HarvestLedger (flash / disk)
                                      ▼
                               WatchUi (LVGL)      SyncService ──HTTP──▶ control center ──▶ dashboard
```

Key properties:

* **The watch decides; the camera only observes.** Every PICK/SKIP comes from
  the watch's policy, returned synchronously in the detection response. The
  camera simulator never computes a decision (enforced by tests in
  `tests/integration/test_camera_sim.py`).
* **Only confirmed pick events count.** Detections and PICK decisions never
  change a count. A confirmed `apple.picked` event is recorded once per
  harvest event id and once per apple id.
* **Offline first.** The watch keeps deciding and counting when the control
  center is unreachable. Records stay in the durable queue until the control
  center explicitly acknowledges them.
* **One code base.** `shared/` is compiled unchanged into the Windows simulator
  (CMake/MinGW) and the ESP32 firmware (PlatformIO). Platform code is limited
  to the HAL adapters.

## 2. Code layout

| Path | Contents |
|---|---|
| `shared/hal/` | Hardware abstraction interfaces (`Clock`, `FileSystem`, `HttpClient`, `Battery`, `DeviceIdentity`) and the button classifier (debounce 30 ms, long press 700 ms). |
| `shared/core/` | `WatchCore` (all business rules, thread-safe), configuration, value types, RFC 3339/time helpers, utilities. |
| `shared/policy/` | `DecisionPolicy` interface and the replaceable `DemoThresholdPolicy`. |
| `shared/storage/` | `HarvestLedger` (durable record log, sessions, counters) and `StdioFileSystem` base. |
| `shared/protocol/` | Strict JSON codec (ArduinoJson) and `ApiRouter` (transport-independent HTTP routing). |
| `shared/sync/` | `SyncService` (batch upload, acknowledgements, heartbeats, backoff). |
| `shared/ui/` | LVGL 9 UI: view model (pure functions, unit tested), widgets, theme, fonts. |
| `shared/config/lv_conf.h` | LVGL configuration shared by both targets. |
| `simulator/watch/` | Windows adapters: SDL2 window, cpp-httplib server/client, stdio file system with `_commit`, simulated battery, debug API. |
| `firmware/` | ESP32-S3 adapters: esp_lcd ST7789 display, GPIO buttons, CST816T touch, LittleFS, Wi-Fi, SNTP, esp_http_server, esp_http_client. |
| `simulator/camera/` | Python camera simulator: client, seeded scenarios, CLI, browser console. |
| `control-center/backend/` | FastAPI + SQLite mock control center (reference receiver). |
| `control-center/frontend/` | React + TypeScript dashboard (Vite). |
| `contracts/` | Versioned JSON schemas and examples. |
| `tests/` | C++ unit tests, Python integration tests, end-to-end and browser tests. |

## 3. Threads and concurrency

| Thread / task | Simulator | Firmware | Touches |
|---|---|---|---|
| UI | main thread | Arduino `loop()` task | LVGL (only this thread), `WatchCore::snapshot()`, button events |
| HTTP | cpp-httplib worker threads | `esp_http_server` task | `ApiRouter` → `WatchCore` |
| Sync | `std::thread` | FreeRTOS task `elma-sync` (10 KB stack, core 0) | `SyncService` → `WatchCore`, HTTP client |

`WatchCore` serialises all state changes with one mutex. LVGL is configured
with `LV_USE_OS LV_OS_NONE` and is only called from the UI thread; the HTTP
layer learns what the screen shows through the lock-protected
`UiStatusBoard` (reported as `display` in `GET /api/v1/watch/state`).

## 4. Detection → decision

```mermaid
sequenceDiagram
  participant C as Camera
  participant A as ApiRouter
  participant W as WatchCore
  participant P as DecisionPolicy
  participant U as WatchUi
  C->>A: POST /api/v1/camera/detections
  A->>A: strict parse (schema 1.x, types, unknown fields)
  A->>W: on_detection()
  alt same event_id seen before
    W-->>A: original decision (replayed=true)
  else apple already harvested
    W-->>A: SKIP ALREADY_HARVESTED
  else older than the apple's latest observation
    W-->>A: SKIP SUPERSEDED_OBSERVATION (not displayed)
  else observation too old / too far in the future
    W-->>A: SKIP STALE_OBSERVATION (not displayed)
  else
    W->>P: decide(attributes)
    P-->>W: PICK/SKIP + reason
  end
  A-->>C: 200 decision JSON
  U->>W: snapshot() (every UI tick)
  U->>U: show PICK (green) / SKIP (red) for up to decision_ttl_ms
```

Decisions are kept in a 64-entry ring buffer for retrieval by id
(`GET /api/v1/camera/decisions/{id}`) and to link a later pick confirmation to
the decision. Decision ids include the boot counter
(`dec-<boot>-<seq>`), so they never repeat across restarts.

The policy is isolated behind `DecisionPolicy` (`shared/policy/policy.h`).
`DemoThresholdPolicy` evaluates, in a fixed order: missing values
(`MISSING_OBSERVATION`), out-of-range/NaN values (`INVALID_OBSERVATION`),
detection confidence, damage, ripeness. Missing or invalid data never yields
PICK. Thresholds are configuration (`PolicyConfig`), and every decision carries
the `policy_version`.

## 5. Harvest confirmation → record → control center

```mermaid
sequenceDiagram
  participant C as Camera
  participant W as WatchCore
  participant L as HarvestLedger
  participant S as SyncService
  participant H as Control center
  C->>W: POST /api/v1/camera/harvest-events (apple.picked)
  W->>L: duplicate event id? duplicate apple? -> 200 duplicate (not counted)
  W->>W: decision_id belongs to another apple? -> 409
  W->>W: confirmation_confidence < 0.5? -> 200 not_counted
  W->>L: append record (fsync) + counters
  W-->>C: 201 recorded (counted, totals, policy_deviation)
  loop every 1.5 s while records are pending
    S->>L: take up to 20 unacknowledged records
    S->>H: POST /api/v1/harvest/batches
    H-->>S: ack {accepted, duplicates, rejected}
    S->>L: append ack lines for accepted + duplicates only
  end
  S->>H: POST /api/v1/devices/heartbeat (every 5 s, and when the queue drains)
```

A pick after a SKIP is recorded **and counted** with `policy_deviation=true`
(the farmer's action is a fact; the deviation is reported, not hidden). A pick
with no known decision is recorded with `decision: "UNKNOWN"`.

Failures (no connection, timeout, HTTP 5xx, malformed acknowledgement) leave
the records queued; the sync service backs off exponentially from 1 s to 30 s
with ±20 % jitter. 401/403 is reported on the watch as "Hub login failed".

## 6. Durable storage (HarvestLedger)

All files live in the data directory (simulator: `.demo/watch-data`,
firmware: `/littlefs/elma` on a dedicated ~7.9 MB LittleFS partition).

| File | Format | Purpose |
|---|---|---|
| `records.log` | one record per line: `<json>\t<crc32 hex>\n` | append-only harvest records |
| `acks.log` | `A <seq>` lines | control-center acknowledgements |
| `sessions.log` | CRC-framed JSON lines | session start/end events |
| `state.json` | written atomically (temp file + rename) | boot counter, archived counters, compaction point |

* Each append is flushed to stable storage (`_commit` on Windows, `fsync` on
  LittleFS) before the API answers `201`.
* On start-up the ledger replays the logs, verifies every CRC, truncates a torn
  last line (power loss during a write) and reports anything unusual in
  `storage.boot_diagnostics`.
* A compact RAM index (hashes and offsets, not full records) answers duplicate
  checks.
* Acknowledged records are compacted away from the front of the log; the most
  recent `min(200, max_records/2)` acknowledged records are kept so that late
  duplicates are still recognised. Unacknowledged records are never dropped:
  when `max_records` unacknowledged records exist the watch answers
  `507 STORAGE_FULL` and shows a storage warning.
* Counters (today, session, lifetime, deviations) are derived from the
  records plus archived totals, so they survive restarts and compaction.

## 7. Time

* All stored timestamps are UTC (RFC 3339, millisecond precision).
* A record keeps the camera's source time (`occurred_at`) and the watch's
  receipt time (`received_at`); the control center adds its own
  `ingested_at`.
* The reporting day is the watch's receipt date shifted by
  `reporting_utc_offset_min` (default 0 = UTC). The firmware sets the clock
  with SNTP; until then `watch_clock_valid=false` is recorded with every
  record and staleness checks are skipped.
* Timers (decision expiry, camera timeout) use the monotonic clock.

## 8. User interface

240×280, dark near-black background, green PICK, red SKIP, amber for degraded
states; every state has an icon and text (never colour alone).

```mermaid
stateDiagram-v2
  [*] --> BOOTING
  BOOTING --> WAITING_FOR_CAMERA: storage ok
  BOOTING --> FAULT: storage fault
  WAITING_FOR_CAMERA --> READY: camera heartbeat
  READY --> EVALUATING: camera tracking an apple
  READY --> PICK: decision PICK
  READY --> SKIP: decision SKIP
  EVALUATING --> PICK
  EVALUATING --> SKIP
  PICK --> PICK_CONFIRMED: pick confirmed
  SKIP --> PICK_CONFIRMED: picked anyway (deviation)
  PICK --> READY: decision expired (10 s) / superseded
  SKIP --> READY: decision expired
  PICK_CONFIRMED --> READY: after 2.5 s
  READY --> CAMERA_DISCONNECTED: no camera traffic for 5 s
  PICK --> CAMERA_DISCONNECTED: camera lost (stale decision removed)
  CAMERA_DISCONNECTED --> READY: camera back
```

Control-center connectivity, upload queue and storage warnings are a compact
footer chip ("Hub OK · all synced", "Hub offline · 3 queued", …), not a full
screen, because harvesting continues normally.

Navigation works with one button (BOOT): short press = next page
(Home → Session summary → Device info), long press twice on the session page
= start/end session; second button (PWR) = back to Home; touch taps map to the
primary button on the touch variant. A new decision always brings Home to the
front; other pages return Home after 20 s idle.

## 9. Mock control center

FastAPI + SQLite (WAL). Unique constraints on `(device_id, record_id)` and
`(device_id, harvest_event_id)` make ingestion idempotent; each record is
validated separately so one bad record does not block a batch. It also keeps
the latest heartbeat per device and a bounded request log for the dashboard,
and offers a loopback-only outage switch (`/admin/outage`) for demonstrations.
It is a reference receiver for the protocol, not a production design
(see `KNOWN_LIMITATIONS.md`).
