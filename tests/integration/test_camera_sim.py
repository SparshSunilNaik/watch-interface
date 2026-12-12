"""Camera simulator: payload construction, retry semantics, and the rule that
the camera never decides on its own (it only reacts to the watch's answer).
Uses an in-memory httpx transport standing in for the watch."""
from __future__ import annotations

import json
import random

import httpx
import pytest
from fastapi.testclient import TestClient

from elma_camera_sim.client import WatchClient
from elma_camera_sim.console import Console, create_app
from elma_camera_sim.scenarios import SCENARIOS, Apple, Camera, ScenarioResult


class FakeWatch:
    """Answers like the watch would, with a scripted verdict."""

    def __init__(self, verdict: str = "PICK", fail_first: int = 0):
        self.verdict = verdict
        self.fail_first = fail_first
        self.requests: list[tuple[str, str, dict]] = []

    def __call__(self, request: httpx.Request) -> httpx.Response:
        if self.fail_first > 0:
            self.fail_first -= 1
            raise httpx.ConnectError("simulated drop", request=request)
        body = json.loads(request.content) if request.content else {}
        self.requests.append((request.method, request.url.path, body))
        path = request.url.path
        if path == "/api/v1/camera/detections":
            return httpx.Response(200, json={"decision_id": f"dec-{len(self.requests)}", "decision": self.verdict,
                                             "reason_code": "X", "apple_id": body["apple_id"],
                                             "detection_event_id": body["event_id"]})
        if path == "/api/v1/camera/harvest-events":
            return httpx.Response(201, json={"status": "recorded", "counted": True,
                                             "policy_deviation": self.verdict == "SKIP"})
        if path == "/api/v1/camera/heartbeat":
            return httpx.Response(200, json={"status": "ok"})
        if path == "/health":
            return httpx.Response(200, json={"status": "ok", "uptime_ms": 1})
        return httpx.Response(200, json={"totals": {"today": 0}})


def client_with(fake: FakeWatch, **kw) -> WatchClient:
    c = WatchClient("http://watch.invalid", camera_id="cam-1", token="t", **kw)
    c._http = httpx.Client(base_url="http://watch.invalid", transport=httpx.MockTransport(fake),
                           headers={"Authorization": "Bearer t"})
    return c


def test_attributes_omit_unknown_values():
    assert Apple("a", None, 0.9, None, "Gala").attributes() == {"detection_confidence": 0.9, "variety": "Gala"}


def test_payloads_follow_the_contract():
    c = client_with(FakeWatch())
    d = c.detection_payload("apple-1", {"ripeness_score": 0.9})
    assert d["schema_version"] == "1.0" and d["observed_at"].endswith("Z")
    assert set(d) == {"schema_version", "event_id", "camera_id", "apple_id", "observed_at", "attributes"}
    p = c.confirmation_payload("apple-1", "dec-1")
    assert p["event_type"] == "apple.picked" and 0 <= p["confirmation_confidence"] <= 1
    assert d["event_id"] != p["event_id"]


def test_event_ids_unique_and_run_scoped():
    a, b = client_with(FakeWatch()), client_with(FakeWatch())
    ids = {a.new_event_id() for _ in range(100)}
    assert len(ids) == 100
    assert all(a.run_id in i for i in ids)
    assert len(a.run_id) == 6 and b.run_id  # per-process component


def test_retry_resends_identical_payload():
    fake = FakeWatch(fail_first=1)
    c = client_with(fake, retries=2)
    payload = c.confirmation_payload("apple-1", "dec-1")
    ex = c.confirm(payload)
    assert ex.status == 201
    assert fake.requests[-1][2] == payload  # same event id => idempotent on the watch


def test_transport_failure_reported_after_retries():
    fake = FakeWatch(fail_first=10)
    ex = client_with(fake, retries=1).health()
    assert ex.status is None and "ConnectError" in ex.error


@pytest.mark.parametrize("verdict", ["PICK", "SKIP"])
def test_camera_acts_on_watch_verdict_only(verdict):
    fake = FakeWatch(verdict)
    cam = Camera(client_with(fake), speed=0)
    res = ScenarioResult("t", 0)
    # follow_prob=1, deviation_prob=0: the farmer always does what the WATCH says.
    for _ in range(5):
        cam.harvest(Apple(cam.next_apple_id(), 0.99, 0.99, False), res, random.Random(1), follow_prob=1.0,
                    deviation_prob=0.0, pick_delay=(0, 0))
    picks = [r for r in fake.requests if r[1] == "/api/v1/camera/harvest-events"]
    assert len(picks) == (5 if verdict == "PICK" else 0)
    assert res.decisions[verdict] == 5


def test_pick_after_skip_is_reported_with_watch_decision_id():
    fake = FakeWatch("SKIP")
    cam = Camera(client_with(fake), speed=0)
    res = ScenarioResult("t", 0)
    cam.harvest(Apple(cam.next_apple_id(), 0.5, 0.99, False), res, random.Random(1), deviation_prob=1.0,
                pick_delay=(0, 0))
    method, path, body = fake.requests[-1]
    assert path == "/api/v1/camera/harvest-events" and body["decision_id"].startswith("dec-")
    assert res.deviations == 1


def test_scenario_catalogue_covers_required_cases():
    required = {"normal", "rapid", "duplicate-detections", "duplicate-confirmations", "delayed", "out-of-order",
                "invalid", "camera-disconnect", "hub-outage", "watch-restart", "recovery"}
    assert required <= set(SCENARIOS)


def test_seeded_apples_are_reproducible():
    cam1, cam2 = Camera(client_with(FakeWatch()), speed=0), Camera(client_with(FakeWatch()), speed=0)
    a = [cam1.random_apple(random.Random(9)).attributes() for _ in range(1)]
    b = [cam2.random_apple(random.Random(9)).attributes() for _ in range(1)]
    assert a == b


@pytest.fixture()
def console():
    fake = FakeWatch()
    con = Console("http://watch.invalid", None, "cam-1", None, heartbeat_s=60)
    con.client._http = httpx.Client(base_url="http://watch.invalid", transport=httpx.MockTransport(fake))
    con.camera.client = con.client
    return con, fake


def test_console_manual_flow(console):
    con, fake = console
    with TestClient(create_app(con)) as http:
        assert http.get("/").status_code == 200
        names = [s["name"] for s in http.get("/api/scenarios").json()["scenarios"]]
        assert "demo" in names
        r = http.post("/api/manual/observe", json={"ripeness_score": 0.9, "detection_confidence": 0.95,
                                                   "damage_detected": False}).json()
        assert r["decision"]["decision"] == "PICK"
        p = http.post("/api/manual/pick", json={"apple_id": r["apple_id"], "decision_id": r["decision"]["decision_id"]})
        assert p.json()["status"] == 201
        resend = http.post("/api/manual/pick", json={"apple_id": "x", "resend_last": True})
        assert resend.status_code == 200
        sent = [b for (_, path, b) in fake.requests if path == "/api/v1/camera/harvest-events"]
        assert sent[0] == sent[1]
        events = http.get("/api/events").json()["events"]
        assert any(e.get("kind") == "detection" for e in events)


def test_console_rejects_unknown_fields_and_scenarios(console):
    con, _ = console
    with TestClient(create_app(con)) as http:
        assert http.post("/api/manual/observe", json={"bogus": 1}).status_code == 422
        assert http.post("/api/scenario", json={"name": "nope"}).status_code == 404
