"""Mock control center: contract validation, auth, idempotency and queries.

Runs the real FastAPI application in-process (Starlette TestClient) against a
temporary SQLite database.
"""
from __future__ import annotations

import copy

import pytest
from fastapi.testclient import TestClient

from elma_control_center.app import create_app

TOKEN = "test-hub-token"
AUTH = {"Authorization": f"Bearer {TOKEN}"}


def record(n: int, **over) -> dict:
    r = {
        "record_id": f"watch-a-r{n:07d}",
        "harvest_event_id": f"pick-{n}",
        "camera_id": "camera-001",
        "apple_id": f"apple-{n}",
        "decision_id": f"dec-0001-{n:06d}",
        "decision": "PICK",
        "decision_reason_code": "DEMO_POLICY_PASSED",
        "policy_deviation": False,
        "policy_version": "demo-1.0",
        "occurred_at": "2026-12-12T09:00:00.000Z",
        "received_at": "2026-12-12T09:00:00.020Z",
        "watch_clock_valid": True,
        "confirmation_confidence": 0.97,
        "session_id": "ses-20261212-0001-01",
        "reporting_day": "2026-12-12",
        "attributes": {"ripeness_score": 0.9, "detection_confidence": 0.95, "damage_detected": False},
    }
    r.update(over)
    return r


def batch(records: list[dict], batch_id: str = "batch-0001-000001", device_id: str = "watch-a") -> dict:
    return {"schema_version": "1.0", "batch_id": batch_id, "device_id": device_id,
            "sent_at": "2026-12-12T09:00:01.000Z", "record_count": len(records), "records": records}


def heartbeat(device_id: str = "watch-a", **over) -> dict:
    hb = {"schema_version": "1.0", "device_id": device_id, "sent_at": "2026-12-12T09:00:00.000Z",
          "hardware_model": "desktop-simulator", "firmware_version": "1.0.0-sim",
          "camera": {"status": "connected", "camera_id": "camera-001"},
          "sync": {"pending": 0}, "totals": {"today": 1}, "session": {"active": True},
          "battery": {"available": True, "percent": 80, "simulated": True}, "current_decision": None}
    hb.update(over)
    return hb


@pytest.fixture()
def client(tmp_path):
    app = create_app(tmp_path / "cc.db", TOKEN, None)
    with TestClient(app, client=("127.0.0.1", 50000)) as c:
        yield c


def test_health_is_open(client):
    r = client.get("/health")
    assert r.status_code == 200
    assert r.json()["auth_required"] is True


def test_batch_requires_bearer_token(client):
    r = client.post("/api/v1/harvest/batches", json=batch([record(1)]))
    assert r.status_code == 401
    assert r.json()["error"]["code"] == "UNAUTHORIZED"
    r = client.post("/api/v1/harvest/batches", json=batch([record(1)]), headers={"Authorization": "Bearer wrong"})
    assert r.status_code == 401


def test_batch_accepts_and_acknowledges(client):
    r = client.post("/api/v1/harvest/batches", json=batch([record(1), record(2)]), headers=AUTH)
    assert r.status_code == 200
    ack = r.json()
    assert ack["batch_id"] == "batch-0001-000001"
    assert ack["accepted"] == ["watch-a-r0000001", "watch-a-r0000002"]
    assert ack["duplicates"] == [] and ack["rejected"] == []
    s = client.get("/api/v1/harvest/summary", params={"day": "2026-12-12"}).json()
    assert s["total_confirmed"] == 2
    assert s["today"]["confirmed"] == 2


def test_resent_batch_is_idempotent(client):
    body = batch([record(1)])
    client.post("/api/v1/harvest/batches", json=body, headers=AUTH)
    again = client.post("/api/v1/harvest/batches", json=body, headers=AUTH).json()
    assert again["accepted"] == [] and again["duplicates"] == ["watch-a-r0000001"]
    assert client.get("/api/v1/harvest/summary").json()["total_confirmed"] == 1


def test_same_harvest_event_under_new_record_id_is_duplicate(client):
    client.post("/api/v1/harvest/batches", json=batch([record(1)]), headers=AUTH)
    dup = record(1, record_id="watch-a-r0000099")  # same harvest_event_id "pick-1"
    ack = client.post("/api/v1/harvest/batches", json=batch([dup], "batch-0001-000002"), headers=AUTH).json()
    assert ack["duplicates"] == ["watch-a-r0000099"]


def test_duplicate_inside_one_batch_counted_once(client):
    ack = client.post("/api/v1/harvest/batches", json=batch([record(1), record(1)]), headers=AUTH).json()
    assert ack["accepted"] == ["watch-a-r0000001"]
    assert ack["duplicates"] == ["watch-a-r0000001"]


def test_same_record_id_from_different_devices_is_distinct(client):
    client.post("/api/v1/harvest/batches", json=batch([record(1)]), headers=AUTH)
    ack = client.post("/api/v1/harvest/batches", json=batch([record(1)], device_id="watch-b"), headers=AUTH).json()
    assert ack["accepted"] == ["watch-a-r0000001"]
    assert client.get("/api/v1/harvest/summary").json()["total_confirmed"] == 2


@pytest.mark.parametrize("field,value", [
    ("decision", "MAYBE"),
    ("occurred_at", "yesterday"),
    ("occurred_at", "2026-12-12T09:00:00"),  # no timezone
    ("confirmation_confidence", 1.5),
    ("confirmation_confidence", "0.9"),  # no type coercion
    ("reporting_day", "12/12/2026"),
    ("apple_id", "bad id with spaces"),
    ("policy_deviation", "no"),
])
def test_invalid_record_rejected_individually(client, field, value):
    bad = record(2, **{field: value})
    ack = client.post("/api/v1/harvest/batches", json=batch([record(1), bad]), headers=AUTH).json()
    assert ack["accepted"] == ["watch-a-r0000001"]
    assert len(ack["rejected"]) == 1
    assert ack["rejected"][0]["record_id"] == "watch-a-r0000002"
    assert field in ack["rejected"][0]["message"]


def test_unknown_record_field_rejected(client):
    bad = record(1)
    bad["surprise"] = 1
    ack = client.post("/api/v1/harvest/batches", json=batch([bad]), headers=AUTH).json()
    assert ack["accepted"] == [] and len(ack["rejected"]) == 1


def test_attribute_extensions_are_kept(client):
    r = record(1)
    r["attributes"]["colour_index"] = 0.7
    client.post("/api/v1/harvest/batches", json=batch([r]), headers=AUTH)
    ev = client.get("/api/v1/harvest/events").json()["events"][0]
    assert ev["attributes"]["colour_index"] == 0.7
    assert ev["occurred_at"] == "2026-12-12T09:00:00.000Z"
    assert ev["watch_received_at"] == "2026-12-12T09:00:00.020Z"
    assert ev["ingested_at"].endswith("Z")


@pytest.mark.parametrize("mutate,code", [
    (lambda b: b.update(schema_version="2.0"), "VALIDATION_FAILED"),
    (lambda b: b.update(record_count=5), "VALIDATION_FAILED"),
    (lambda b: b.update(extra=True), "VALIDATION_FAILED"),
    (lambda b: b.pop("batch_id"), "VALIDATION_FAILED"),
])
def test_invalid_envelope(client, mutate, code):
    b = batch([record(1)])
    mutate(b)
    r = client.post("/api/v1/harvest/batches", json=b, headers=AUTH)
    assert r.status_code == 422
    assert r.json()["error"]["code"] == code
    assert client.get("/api/v1/harvest/summary").json()["total_confirmed"] == 0


def test_malformed_json(client):
    r = client.post("/api/v1/harvest/batches", content=b"{not json", headers={**AUTH, "Content-Type": "application/json"})
    assert r.status_code == 400
    assert r.json()["error"]["code"] == "MALFORMED_JSON"


def test_oversized_body_rejected(client):
    r = client.post("/api/v1/harvest/batches", content=b"x" * (600 * 1024),
                    headers={**AUTH, "Content-Type": "application/json"})
    assert r.status_code == 413


def test_policy_deviation_and_decisions_summarised(client):
    recs = [record(1), record(2, decision="SKIP", decision_reason_code="DAMAGE_DETECTED", policy_deviation=True),
            record(3, decision="UNKNOWN", decision_id=None, decision_reason_code=None)]
    client.post("/api/v1/harvest/batches", json=batch(recs), headers=AUTH)
    s = client.get("/api/v1/harvest/summary", params={"day": "2026-12-12"}).json()
    assert s["by_decision"] == {"PICK": 1, "SKIP": 1, "UNKNOWN": 1}
    assert s["today"]["policy_deviations"] == 1
    assert s["sessions"][0]["picked"] == 3


def test_heartbeat_stored_per_device(client):
    r = client.post("/api/v1/devices/heartbeat", json=heartbeat(), headers=AUTH)
    assert r.status_code == 200
    devs = client.get("/api/v1/devices").json()["devices"]
    assert devs[0]["device_id"] == "watch-a"
    assert devs[0]["heartbeat"]["battery"]["simulated"] is True


def test_heartbeat_validation(client):
    r = client.post("/api/v1/devices/heartbeat", json=heartbeat(camera={"status": "sleepy"}), headers=AUTH)
    assert r.status_code == 422
    r = client.post("/api/v1/devices/heartbeat", json=heartbeat(), headers={"Authorization": "Bearer nope"})
    assert r.status_code == 401


def test_outage_switch(client):
    assert client.post("/admin/outage", json={"enabled": True}).json()["enabled"] is True
    r = client.post("/api/v1/harvest/batches", json=batch([record(1)]), headers=AUTH)
    assert r.status_code == 503
    assert r.json()["error"]["code"] == "SIMULATED_OUTAGE"
    assert client.post("/api/v1/devices/heartbeat", json=heartbeat(), headers=AUTH).status_code == 503
    assert client.get("/health").status_code == 200  # queries keep working
    client.post("/admin/outage", json={"enabled": False})
    assert client.post("/api/v1/harvest/batches", json=batch([record(1)]), headers=AUTH).status_code == 200


def test_admin_controls_are_loopback_only(tmp_path):
    app = create_app(tmp_path / "cc.db", TOKEN, None)
    with TestClient(app, client=("192.168.1.50", 50000)) as c:
        r = c.post("/admin/outage", json={"enabled": True})
        assert r.status_code == 403


def test_request_log_records_watch_traffic(client):
    client.post("/api/v1/harvest/batches", json=batch([record(1)]), headers=AUTH)
    client.post("/api/v1/harvest/batches", json=batch([record(2)]))
    log = client.get("/api/v1/requests").json()["requests"]
    assert [e["status"] for e in log[:2]] == [401, 200]
    assert "1 new" in log[1]["summary"]


def test_data_survives_restart(tmp_path):
    db = tmp_path / "cc.db"
    with TestClient(create_app(db, TOKEN, None), client=("127.0.0.1", 1)) as c:
        c.post("/api/v1/harvest/batches", json=batch([record(1), record(2)]), headers=AUTH)
    with TestClient(create_app(db, TOKEN, None), client=("127.0.0.1", 1)) as c:
        assert c.get("/api/v1/harvest/summary").json()["total_confirmed"] == 2
        ack = c.post("/api/v1/harvest/batches", json=batch([record(2)]), headers=AUTH).json()
        assert ack["duplicates"] == ["watch-a-r0000002"]


def test_no_auth_mode(tmp_path):
    with TestClient(create_app(tmp_path / "cc.db", None, None)) as c:
        assert c.post("/api/v1/harvest/batches", json=batch([record(1)])).status_code == 200


def test_record_count_bound(client):
    recs = [copy.deepcopy(record(1)) for _ in range(501)]
    r = client.post("/api/v1/harvest/batches", json=batch(recs), headers=AUTH)
    assert r.status_code == 422
