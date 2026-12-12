# Protocol and business rules

Version 1.0 of the camera ↔ watch ↔ control-center protocol. The schemas in
`contracts/schemas/` are normative for message shapes; this document defines
the behaviour.

## 1. Transport

* JSON over HTTP/1.1, `Content-Type: application/json`, UTF-8.
* Bearer tokens in the `Authorization` header (camera → watch optional but
  recommended; watch → control center required by the mock unless started with
  `--allow-no-auth`). Tokens are compared in constant time.
* Size limits: watch requests ≤ 4096 bytes (413), watch reads at most 4096
  bytes of a control-center response, control center requests ≤ 512 KB.
* Timeouts: watch → control center 3 s; camera simulator → watch 2 s with up
  to 2 retries of the identical payload.
* No TLS in this version (see `KNOWN_LIMITATIONS.md` / `SECURITY.md`).

## 2. Versioning

Every message carries `schema_version`. Receivers accept `1.x` and reject
other majors with `422 UNSUPPORTED_SCHEMA_VERSION`. Minor versions may only
add optional fields to *responses* and new optional keys inside
`attributes`; top-level request fields are strict (`422 UNKNOWN_FIELD`), so
a sender cannot silently rely on a field the receiver ignores. Breaking
changes require version 2 and new endpoint paths (`/api/v2/...`).

## 3. Identifiers

Identifiers (`event_id`, `camera_id`, `apple_id`, `decision_id`,
`record_id`, `batch_id`, `device_id`) are 1–64 characters of
`[A-Za-z0-9._:-]`.

| Id | Created by | Unique per | Format used here |
|---|---|---|---|
| `event_id` (detection / harvest) | camera | camera, forever | camera's choice, e.g. `det-camera-001-a34c84-00001` |
| `apple_id` | camera (tracker) | physical apple | camera's choice |
| `decision_id` | watch | watch, forever | `dec-<boot counter>-<seq>` |
| `record_id` | watch | watch, forever | `<device_id>-r<7-digit seq>` |
| `session_id` | watch | watch | `ses-<YYYYMMDD>-<boot>-<seq>` |
| `batch_id` | watch | watch | `batch-<boot>-<seq>` |
| `device_id` | provisioning | fleet | simulator: `--device-id`; firmware: `ELMA_DEVICE_ID` or `elma-watch-<MAC suffix>` |

The camera must keep event ids unique across its own restarts (the simulator
embeds a per-run component).

## 4. Timestamps

RFC 3339 with an explicit offset (`Z` or `±hh:mm`); the watch emits UTC with
milliseconds. Records keep three times: `occurred_at` (camera, source),
`received_at` (watch) and `ingested_at` (control center). The reporting day
is the watch's receipt date shifted by the configured offset (default UTC).
Records written while the watch clock was not synchronised carry
`watch_clock_valid: false`.

## 5. Counting rules (normative)

1. **Only a confirmed pick counts.** A harvest event with
   `event_type: "apple.picked"` and `confirmation_confidence ≥ 0.5` that is
   stored successfully increments *today*, *session* and *lifetime* by one.
   Detections, decisions, heartbeats and PICK decisions never change a count.
2. **At most once per harvest event id** (`DUPLICATE_EVENT`).
3. **At most once per apple id** (`DUPLICATE_APPLE`): repeated observations
   or reports of the same physical apple never create a second record.
4. **Pick after SKIP** is recorded and counted with `policy_deviation: true`
   and the SKIP's reason code; the deviation is shown on the dashboard and
   counted separately.
5. **Pick without a decision** (unknown or expired `decision_id`, or none) is
   recorded with `decision: "UNKNOWN"`; it is not a deviation.
6. **Inconsistent pick** (`decision_id` of a different apple) is refused with
   409 and not recorded.
7. **Low-confidence confirmation** (< 0.5) is answered `not_counted` and not
   stored.
8. A record is only acknowledged to the camera (`201`) after it has been
   flushed to stable storage. If it cannot be stored the camera receives
   503/507 and should retry later with the same event id.

## 6. Detection rules

1. Re-sent detection (same `event_id`): the original decision is returned
   (`replayed: true`); nothing else changes.
2. Apple already harvested: `SKIP ALREADY_HARVESTED`, displayed so the worker
   does not search for it.
3. Out-of-order observation (older `observed_at` than the newest one already
   processed for that apple): `SKIP SUPERSEDED_OBSERVATION`, not displayed,
   so a late packet cannot override a newer decision on screen.
4. Stale or future observation (> 15 s old or > 5 s ahead of the watch clock,
   only checked when the watch clock is valid): `SKIP STALE_OBSERVATION`, not
   displayed.
5. Otherwise the policy decides. A new detection of an apple that already had
   a decision sets `repeat_observation: true`.
6. A displayed decision disappears after 10 s, when the camera link is lost,
   when the apple is picked, or when a decision for another apple arrives.

## 7. Reason codes

| Code | Decision | Meaning |
|---|---|---|
| `DEMO_POLICY_PASSED` | PICK | all demo criteria met |
| `BELOW_RIPENESS_THRESHOLD` | SKIP | ripeness < 0.80 |
| `LOW_DETECTION_CONFIDENCE` | SKIP | detection confidence < 0.85 |
| `DAMAGE_DETECTED` | SKIP | `damage_detected: true` |
| `MISSING_OBSERVATION` | SKIP | ripeness, confidence or damage flag missing |
| `INVALID_OBSERVATION` | SKIP | value outside 0..1 or not finite |
| `ALREADY_HARVESTED` | SKIP | apple already recorded as picked |
| `SUPERSEDED_OBSERVATION` | SKIP | older than the latest observation |
| `STALE_OBSERVATION` | SKIP | too old / too far in the future |

Thresholds are the **demo policy** (`policy_version: demo-1.0`), configurable
in `PolicyConfig` and replaceable by another `DecisionPolicy`. They are not
agronomic recommendations.

## 8. Errors

Envelope (`error.response`):
`{"schema_version":"1.0","error":{"code":"…","message":"…","field":"…"}}`.

| HTTP | Code | When |
|---|---|---|
| 400 | `EMPTY_BODY`, `MALFORMED_JSON` | body missing / not a JSON object |
| 401 | `UNAUTHORIZED` | missing or wrong bearer token |
| 403 | `FORBIDDEN` | demo/debug control from a non-loopback client |
| 404 | `NOT_FOUND`, `DECISION_NOT_FOUND`, `SESSION_NOT_FOUND` | unknown path / id |
| 405 | `METHOD_NOT_ALLOWED` | wrong method |
| 409 | `INCONSISTENT_EVENT`, `SESSION_ACTIVE`, `SESSION_NOT_ACTIVE` | state conflict |
| 413 | `PAYLOAD_TOO_LARGE` | body over the limit |
| 415 | `UNSUPPORTED_MEDIA_TYPE` | body without `application/json` |
| 422 | `VALIDATION_FAILED`, `UNKNOWN_FIELD`, `UNSUPPORTED_SCHEMA_VERSION`, `UNSUPPORTED_EVENT_TYPE` | schema violations (`field` names the culprit) |
| 503 | `STORAGE_FAULT`, `SIMULATED_OUTAGE` | cannot store / demo outage |
| 507 | `STORAGE_FULL` | unsynchronised records fill the ledger |

A rejected request never changes state, except that the watch counts invalid
requests in `since_boot.invalid_requests`.

## 9. Synchronisation (watch → control center)

1. The watch sends batches of at most 20 unacknowledged records, oldest first,
   with a new `batch_id` per attempt and `record_count` = number of records.
2. The control center stores each valid record idempotently by
   `(device_id, record_id)` and `(device_id, harvest_event_id)` and answers
   200 with `accepted`, `duplicates` and `rejected`.
3. The watch marks a record as synchronised only if the acknowledgement's
   `batch_id` matches and the record id is listed in `accepted` or
   `duplicates`. A malformed or mismatched acknowledgement acknowledges
   nothing.
4. Rejected records stay on the watch, are counted in `sync.rejected`, shown
   on the watch footer ("Hub rejected N records") and retried after a restart;
   they are never silently discarded.
5. On transport failure, timeout or 5xx the watch retries with exponential
   backoff (1 s doubling to 30 s, ±20 % jitter); 401/403 is shown as
   "Hub login failed".
6. Heartbeats (`device-heartbeat.request`) are sent every 5 s and immediately
   after the queue drains; they are informational and never acknowledge
   records.

Because both sides are idempotent, any message may be repeated safely: a lost
acknowledgement only causes the same records to be re-sent and reported as
`duplicates`.
