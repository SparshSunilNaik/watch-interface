# HTTP API reference

Schema version **1.0** (requests may send any `1.x`). JSON schemas:
`contracts/schemas/`, examples: `contracts/examples/`, ready-to-run commands:
[`examples/curl-examples.md`](examples/curl-examples.md) and
[`examples/powershell-examples.ps1`](examples/powershell-examples.ps1).
Rules that apply to every message (identifiers, timestamps, idempotency,
errors) are in [PROTOCOL.md](PROTOCOL.md).

## 1. Watch API (camera → watch)

Base URL: `http://<watch>:8711` (simulator default `http://127.0.0.1:8711`).

Authentication: if a camera token is configured (`ELMA_CAMERA_TOKEN` for the
simulator, `ELMA_CAMERA_TOKEN` in `secrets.h` for the firmware), every
`/api/v1/...` request needs `Authorization: Bearer <token>`; `/health` is
always open. Requests with a body must use `Content-Type: application/json`.
Bodies over 4096 bytes are refused with 413.

| Method | Path | Purpose | Success |
|---|---|---|---|
| GET | `/health` | liveness, identity, uptime | 200 |
| GET | `/api/v1/watch/state` | full watch state incl. what the screen shows | 200 |
| POST | `/api/v1/camera/heartbeat` | camera keep-alive / tracking hint | 200 |
| POST | `/api/v1/camera/detections` | detection → **synchronous decision** | 200 |
| GET | `/api/v1/camera/decisions/{decision_id}` | retrieve one of the 64 most recent decisions | 200 |
| POST | `/api/v1/camera/harvest-events` | pick confirmation (the only thing that counts) | 201 / 200 |
| GET | `/api/v1/harvest/summary` | counts, session, sync status | 200 |
| POST | `/api/v1/sessions` | start a session | 201 |
| GET | `/api/v1/sessions/current` | current or most recent session | 200 |
| POST | `/api/v1/sessions/{session_id}/end` | end a session | 200 |

### GET /health
```json
{"schema_version":"1.0","status":"ok","service":"elma-watch","device_id":"watch-sim-01",
 "hardware_model":"desktop-simulator","firmware_version":"1.0.0-sim",
 "time":"2026-12-12T09:42:09.468Z","uptime_ms":4518,"storage_ok":true}
```
`status` is `ok`, `degraded` (storage full) or `fault` (storage unusable).

### POST /api/v1/camera/heartbeat
Request: `camera-heartbeat.request` (`camera_id`, `sent_at`, optional
`status` `idle|tracking`, optional `tracking_apple_id`). Response 200:
`{"status":"ok","device_id":…,"watch_time":…,"camera_timeout_ms":5000,"storage_ok":true}`.
Any camera request counts as a sign of life; after `camera_timeout_ms` without
one the watch shows "NO CAMERA" and removes the displayed decision.

### POST /api/v1/camera/detections
Request: `detection.request`. Response 200: `decision.response`.

| Situation | Result |
|---|---|
| attributes pass the policy | `PICK` / `DEMO_POLICY_PASSED` |
| ripeness / confidence below threshold, damage | `SKIP` with `BELOW_RIPENESS_THRESHOLD`, `LOW_DETECTION_CONFIDENCE`, `DAMAGE_DETECTED` |
| a required value missing / out of 0..1 / NaN | `SKIP` `MISSING_OBSERVATION` / `INVALID_OBSERVATION` |
| same `event_id` again | same decision, `replayed: true` |
| apple already harvested | `SKIP` `ALREADY_HARVESTED` (shown) |
| older `observed_at` than this apple's latest observation | `SKIP` `SUPERSEDED_OBSERVATION` (not shown) |
| `observed_at` > 15 s old or > 5 s in the future (clock valid) | `SKIP` `STALE_OBSERVATION` (not shown) |
| malformed JSON / wrong types / unknown field / schema 2.x | 400 / 422 error, nothing stored |

### GET /api/v1/camera/decisions/{decision_id}
200 `decision.response` with `replayed: true`; 404 `DECISION_NOT_FOUND` when
the id is not among the 64 most recent decisions (or the watch restarted).

### POST /api/v1/camera/harvest-events
Request: `harvest-event.request` (`event_type` must be `apple.picked`).

| Status | `status` field | Meaning |
|---|---|---|
| 201 | `recorded` | stored durably and **counted**; includes `record_id`, `decision`, `policy_deviation`, `session_id`, new `totals` |
| 200 | `duplicate` | already recorded (`reason_code` `DUPLICATE_EVENT` or `DUPLICATE_APPLE`, `duplicate_of`); not counted again |
| 200 | `not_counted` | `confirmation_confidence` < 0.5 (`LOW_CONFIRMATION_CONFIDENCE`) |
| 409 | error `INCONSISTENT_EVENT` | `decision_id` belongs to a different apple |
| 507 | error `STORAGE_FULL` | unsynchronised records fill the ledger; nothing recorded |
| 503 | error `STORAGE_FAULT` | storage unusable; nothing recorded |
| 400/422 | validation errors | nothing recorded |

If no session is active one is started automatically (origin `auto`).

### GET /api/v1/watch/state
Everything the watch knows, for operators and tests: `camera` (status,
camera id, last seen, tracking), `current_decision` (or `null` plus
`last_decision_cleared`: `expired|camera_lost|picked|superseded`), `totals`,
`session`, `control_center` (status `connected|offline|auth_error|not_configured|unknown`,
error, retry delay), `sync` (pending, rejected, in progress, last success),
`storage` (ok/full/fault, records retained/capacity, boot diagnostics),
`battery` (`available`, `percent`, `simulated`), and `display` (page, screen,
title, detail, footer as currently rendered).

### GET /api/v1/harvest/summary
`totals` (reporting day, today, session, lifetime, deviations),
`reporting_utc_offset_minutes`, `session`, `sync`, and `since_boot` counters
(detections, PICK/SKIP decisions, harvest events, duplicates, invalid
requests).

### Sessions
* `POST /api/v1/sessions` – optional body `{"schema_version":"1.0","label":"Row 12"}`
  (label ≤ 48 chars). 201 with the session; 409 `SESSION_ACTIVE` if one is
  running.
* `POST /api/v1/sessions/{id}/end` – 200; 404 `SESSION_NOT_FOUND`;
  409 `SESSION_NOT_ACTIVE`.
* `GET /api/v1/sessions/current` – 200 or 404 when no session was ever started.

Session ids look like `ses-20261212-0001-01` (date, boot counter, sequence).
Sessions can also be started/ended on the watch (long press on the session
page).

### Simulator-only debug endpoints
Available only in the Windows simulator, only from loopback clients
(403 otherwise), disabled with `--no-debug-api`:
`GET /debug/screenshot.png`, `GET /debug/screenshot-framed.png`,
`POST /debug/button` (`{"button":"primary|secondary","press":"short|long"}`),
`POST /debug/restart` (the process re-launches itself; used by the
watch-restart scenarios).

## 2. Control center API (watch → control center)

The watch implements the client side of this contract; the mock control
center (`control-center/backend`) implements the server side. Base URL:
`http://<host>:8710`. Watch-facing endpoints require
`Authorization: Bearer <ELMA_HUB_TOKEN>`.

| Method | Path | Purpose |
|---|---|---|
| GET | `/health` | liveness (`auth_required`, `outage_simulation`) |
| POST | `/api/v1/harvest/batches` | upload ≤ 20 records (server accepts ≤ 500) → acknowledgement |
| POST | `/api/v1/devices/heartbeat` | watch status every 5 s |
| GET | `/api/v1/harvest/events?limit=&device_id=&after_id=` | stored records, newest first |
| GET | `/api/v1/harvest/summary?day=YYYY-MM-DD` | totals, deviations, per device, per session, batch statistics |
| GET | `/api/v1/devices` | devices with their latest heartbeat |
| GET | `/api/v1/requests?limit=` | recent watch requests (dashboard network log) |
| GET/POST | `/admin/outage` | demo outage switch (`{"enabled":true}`), loopback only |

`POST /api/v1/harvest/batches` returns 200 with `harvest-batch-ack.response`:
`accepted` (new), `duplicates` (already stored; also safe to mark as synced)
and `rejected` (`record_id`, `code`, `message`). Envelope errors: 400
`MALFORMED_JSON`, 401 `UNAUTHORIZED`, 413 `PAYLOAD_TOO_LARGE`, 422
`VALIDATION_FAILED`, 503 `SIMULATED_OUTAGE` (outage switch on).

The query endpoints (`GET`) are unauthenticated in the mock because the
dashboard runs on the same origin; a production control center must protect
them (see [SECURITY.md](SECURITY.md)).

## 3. Camera simulator console API

`http://127.0.0.1:8712` (loopback unless `--lan`): `GET /api/status`,
`GET /api/events?after=`, `GET /api/scenarios`, `POST /api/scenario`
`{"name","seed"}`, `POST /api/auto` `{"seed"}`, `POST /api/stop`,
`POST /api/manual/observe`, `POST /api/manual/pick`, `POST /api/heartbeats`
`{"enabled"}`, `POST /api/hub-outage` `{"enabled"}`, `POST /api/watch-restart`.
OpenAPI page: `/api/docs`. This API exists for the demo operator and tests
only.
