"""Responses and messages produced by the REAL processes conform to the
published JSON schemas (contracts/schemas)."""
from __future__ import annotations

import json
from pathlib import Path

import pytest
from jsonschema import Draft202012Validator, FormatChecker

from elma_camera_sim.client import WatchClient

from .stack import CAMERA_TOKEN, HUB_TOKEN, WATCH_EXE, Stack

pytestmark = pytest.mark.skipif(not WATCH_EXE.exists(), reason="watch simulator not built")
SCHEMAS = Path(__file__).resolve().parents[2] / "contracts" / "schemas"


def check(name: str, data) -> None:
    schema = json.loads((SCHEMAS / f"{name}.schema.json").read_text(encoding="utf-8"))
    errors = list(Draft202012Validator(schema, format_checker=FormatChecker()).iter_errors(data))
    assert not errors, (name, [f"{list(e.path)}: {e.message}" for e in errors], data)


def test_live_messages_match_schemas(tmp_path):
    stack = Stack(tmp_path).start()
    c = WatchClient(stack.watch_url, camera_id="camera-contract", token=CAMERA_TOKEN)
    try:
        hb = c.heartbeat("apple-c-1")
        assert hb.status == 200
        check("camera-heartbeat.request", hb.request)

        det = c.detection_payload("apple-c-1", {"ripeness_score": 0.95, "detection_confidence": 0.97,
                                                "damage_detected": False, "variety": "Gala"})
        check("detection.request", det)
        d = c.detect(det)
        check("decision.response", d.response)
        check("decision.response", c.decision(d.response["decision_id"]).response)

        ev = c.confirmation_payload("apple-c-1", d.response["decision_id"])
        check("harvest-event.request", ev)
        r = c.confirm(ev)
        assert r.status == 201
        check("harvest-event.response", r.response)
        dup = c.confirm(ev)
        check("harvest-event.response", dup.response)

        bad = c.raw("invalid", "/api/v1/camera/detections", '{"schema_version":"1.0"}')
        assert bad.status == 422
        check("error.response", bad.response)

        # What the watch actually sent to the control center.
        stack.wait_synced()
        devices = stack.cc_http.get("/api/v1/devices").json()["devices"]
        check("device-heartbeat.request", devices[0]["heartbeat"])
        ev_row = stack.cc_events()[0]
        record = {k: ev_row[k] for k in ("record_id", "harvest_event_id", "camera_id", "apple_id", "decision_id",
                                         "decision", "decision_reason_code", "policy_deviation", "policy_version",
                                         "occurred_at", "watch_clock_valid", "confirmation_confidence",
                                         "session_id", "reporting_day", "attributes")}
        record["received_at"] = ev_row["watch_received_at"]
        check("harvest-batch.request", {"schema_version": "1.0", "batch_id": ev_row["batch_id"],
                                        "device_id": ev_row["device_id"], "sent_at": record["received_at"],
                                        "record_count": 1, "records": [record]})

        # Control-center acknowledgement for a re-sent batch.
        body = {"schema_version": "1.0", "batch_id": "batch-contract-1", "device_id": ev_row["device_id"],
                "sent_at": record["received_at"], "record_count": 1, "records": [record]}
        ack = stack.cc_http.post("/api/v1/harvest/batches", json=body,
                                 headers={"Authorization": f"Bearer {HUB_TOKEN}"}).json()
        check("harvest-batch-ack.response", ack)
        assert ack["duplicates"] == [record["record_id"]]
    finally:
        c.close()
        stack.stop()
