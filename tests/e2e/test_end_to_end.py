"""End-to-end: real watch simulator process + real mock control center process
+ camera simulator library, talking HTTP over loopback. Nothing is mocked.

The individual steps are kept in one test so the state carried between them
(counts, queue, restarts) is explicit and the order is guaranteed.
"""
from __future__ import annotations

import random
import time

import httpx
import pytest

from elma_camera_sim.client import WatchClient, iso
from elma_camera_sim.scenarios import Apple, Camera, ScenarioResult, run_scenario

from .stack import CAMERA_TOKEN, WATCH_EXE, Stack, wait_until

pytestmark = pytest.mark.skipif(not WATCH_EXE.exists(), reason="watch simulator not built (scripts/build-sim.ps1)")


@pytest.fixture()
def stack(tmp_path):
    s = Stack(tmp_path, camera_timeout_ms=1500).start()
    yield s
    s.stop()


def make_camera(stack: Stack, log: list) -> Camera:
    client = WatchClient(stack.watch_url, camera_id="camera-e2e", token=CAMERA_TOKEN, timeout_s=3.0)
    cam = Camera(client, hub_admin_url=stack.cc_url, heartbeat_s=0.4, speed=0.15, log=log.append)
    cam.start_heartbeats()
    return cam


def display(stack: Stack) -> dict:
    return stack.watch_state()["display"]


def test_full_system(stack: Stack):
    log: list[str] = []
    cam = make_camera(stack, log)
    expected_unique = 0
    try:
        # -- 0. auth is enforced on the camera API --------------------------------------------------
        r = httpx.post(f"{stack.watch_url}/api/v1/camera/detections", json={}, timeout=3)
        assert r.status_code == 401 and r.json()["error"]["code"] == "UNAUTHORIZED"

        wait_until(lambda: stack.watch_state()["camera"]["status"] == "connected", 10, what="camera connected")
        wait_until(lambda: display(stack)["screen"] == "READY", 10, what="READY screen")

        # -- 1. synchronous decision is shown on the watch UI ---------------------------------------
        res = ScenarioResult("manual", 0)
        ripe = Apple(cam.next_apple_id(), 0.95, 0.97, False, "Gala")
        d = cam.observe(ripe, res, track_s=0)
        assert d["decision"] == "PICK" and d["reason_code"] == "DEMO_POLICY_PASSED"
        assert d["decision_id"] and d["detection_event_id"] and d["policy_version"] == "demo-1.0"
        wait_until(lambda: display(stack)["screen"] == "PICK", 5, what="PICK on screen")
        # decision retrieval by id
        got = cam.client.decision(d["decision_id"])
        assert got.status == 200 and got.response["apple_id"] == ripe.apple_id

        ex = cam.report_pick(ripe.apple_id, d["decision_id"], res)
        assert ex.status == 201 and ex.response["counted"] is True
        expected_unique += 1
        wait_until(lambda: display(stack)["screen"] == "PICK_CONFIRMED", 5, what="confirmation on screen")
        # a pick confirmation clears the decision; the UI returns to READY afterwards
        wait_until(lambda: display(stack)["screen"] == "READY", 8, what="back to READY")

        unripe = Apple(cam.next_apple_id(), 0.40, 0.97, False, "Fuji")
        d2 = cam.observe(unripe, res, track_s=0)
        assert d2["decision"] == "SKIP" and d2["reason_code"] == "BELOW_RIPENESS_THRESHOLD"
        wait_until(lambda: display(stack)["screen"] == "SKIP", 5, what="SKIP on screen")
        assert stack.watch_summary()["totals"]["today"] == 1  # a SKIP decision is not a harvest

        # -- 2. the deterministic demo scenario through the real network ----------------------------
        demo = run_scenario(cam, "demo", seed=42)
        assert demo.errors == []
        assert demo.decisions == {"PICK": 4, "SKIP": 3}
        assert (demo.counted, demo.duplicates, demo.deviations, demo.approved_not_picked) == (4, 1, 1, 1)
        expected_unique += demo.counted

        # -- 3. duplicates, repeat observations, out-of-order and invalid input ---------------------
        for name in ("duplicate-confirmations", "duplicate-detections", "out-of-order", "invalid"):
            r2 = run_scenario(cam, name, seed=1)
            assert r2.errors == [], (name, r2.errors)
            expected_unique += r2.counted
            if name == "duplicate-confirmations":
                assert (r2.counted, r2.duplicates) == (1, 3)
            if name == "invalid":
                assert r2.rejected_requests == 5 and r2.counted == 0
            if name == "out-of-order":
                assert "late older observation -> SUPERSEDED_OBSERVATION" in r2.notes
                assert "detection after pick -> ALREADY_HARVESTED" in r2.notes

        totals = stack.watch_summary()["totals"]
        assert totals["today"] == expected_unique
        assert totals["today_policy_deviations"] == 1
        st = stack.wait_synced()
        assert st["control_center"]["status"] == "connected"
        assert stack.cc_summary()["total_confirmed"] == expected_unique

        # -- 4. control center goes away (process killed): harvesting continues ---------------------
        stack.cc.kill()
        rng = random.Random(5)
        offline_picks = 0
        for _ in range(3):
            a = Apple(cam.next_apple_id(), 0.9 + rng.random() * 0.05, 0.97, False, "Gala")
            dd = cam.observe(a, res, track_s=0)
            assert dd["decision"] == "PICK"
            e = cam.report_pick(a.apple_id, dd["decision_id"], res)
            assert e.status == 201
            offline_picks += 1
        expected_unique += offline_picks
        st = wait_until(lambda: (s := stack.watch_state())["control_center"]["status"] == "offline" and s, 15,
                        what="watch to notice the control center is offline")
        assert st["sync"]["pending"] == offline_picks
        assert st["totals"]["today"] == expected_unique
        footer = display(stack)["footer"]
        assert "offline" in footer and f"{offline_picks} queued" in footer
        assert display(stack)["screen"] != "FAULT"  # hub outage is a compact warning, not a full screen

        # -- 5. control center returns (same database): queue drains, counts agree ------------------
        stack.start_cc()
        stack.wait_synced(timeout=45)  # backoff may be up to ~30 s
        assert stack.cc_summary()["total_confirmed"] == expected_unique

        # -- 6. watch crashes (hard kill) and restarts: totals and idempotency survive --------------
        before = stack.watch_summary()
        session_before = stack.watch_state()["session"]["session_id"]
        replay_payload = e.request  # last confirmation the camera sent
        stack.watch.kill()
        stack.start_watch()
        after = stack.watch_summary()
        assert after["totals"] == before["totals"]
        assert stack.watch_state()["session"]["session_id"] == session_before
        again = cam.client.confirm(replay_payload, "replay after watch restart")
        assert again.status == 200 and again.response["status"] == "duplicate"
        seen = cam.client.detect(cam.client.detection_payload(replay_payload["apple_id"],
                                                              {"ripeness_score": 0.95, "detection_confidence": 0.97,
                                                               "damage_detected": False}))
        assert seen.response["decision"] == "SKIP" and seen.response["reason_code"] == "ALREADY_HARVESTED"

        # -- 7. camera disconnect is detected and shown --------------------------------------------
        wait_until(lambda: stack.watch_state()["camera"]["status"] == "connected", 10, what="camera reconnect")
        cam.heartbeats_enabled.clear()
        wait_until(lambda: stack.watch_state()["camera"]["status"] == "disconnected", 10, what="camera lost")
        wait_until(lambda: display(stack)["screen"] == "CAMERA_DISCONNECTED", 5, what="camera lost screen")
        cam.heartbeats_enabled.set()
        wait_until(lambda: display(stack)["screen"] in ("READY", "PICK", "SKIP"), 10, what="camera recovered")

        # -- 8. final reconciliation: watch == control center == expected ---------------------------
        st = stack.wait_synced()
        cc = stack.cc_summary()
        assert st["totals"]["lifetime"] == expected_unique
        assert cc["total_confirmed"] == expected_unique
        assert cc["today"]["policy_deviations"] == 1
        events = stack.cc_events()
        assert len(events) == expected_unique
        assert len({e["record_id"] for e in events}) == expected_unique
        assert len({e["harvest_event_id"] for e in events}) == expected_unique
        assert len({e["apple_id"] for e in events}) == expected_unique
        assert all(e["occurred_at"].endswith("Z") and e["ingested_at"].endswith("Z") for e in events)
        assert cc["batches"]["rejected_records"] == 0
    finally:
        cam.shutdown()
        cam.client.close()


def test_storage_full_refuses_new_records(tmp_path):
    """A tiny record capacity with no control center: the watch refuses (507)
    rather than silently dropping or overwriting unsynced records."""
    s = Stack(tmp_path)
    try:
        # control center intentionally not started: nothing can be acknowledged
        s.watch = None
        args_port = s.watch_port
        from .stack import Proc  # local import keeps the fixture-less test readable
        s.watch = Proc("watch", [str(WATCH_EXE), "--headless", "--port", str(args_port), "--hub-url", s.cc_url,
                                 "--data-dir", str(tmp_path / "watch"), "--max-records", "3",
                                 "--device-id", "watch-full"], tmp_path / "watch.log", s.env).start()
        wait_until(lambda: s.watch_http.get("/health").status_code == 200, 30, what="watch health")
        client = WatchClient(s.watch_url, camera_id="camera-e2e", token=CAMERA_TOKEN)
        statuses = []
        for i in range(4):
            apple = f"apple-full-{i}"
            d = client.detect(client.detection_payload(apple, {"ripeness_score": 0.95, "detection_confidence": 0.97,
                                                                "damage_detected": False}))
            statuses.append(client.confirm(client.confirmation_payload(apple, d.response["decision_id"])).status)
        assert statuses == [201, 201, 201, 507]
        st = s.watch_state()
        assert st["storage"]["full"] is True and st["totals"]["today"] == 3
        client.close()
    finally:
        s.stop()


def test_clock_and_timestamps(stack: Stack):
    """Stored records keep the camera's source time and the watch receipt time."""
    client = WatchClient(stack.watch_url, camera_id="camera-e2e", token=CAMERA_TOKEN)
    d = client.detect(client.detection_payload("apple-ts", {"ripeness_score": 0.95, "detection_confidence": 0.97,
                                                            "damage_detected": False}))
    payload = client.confirmation_payload("apple-ts", d.response["decision_id"])
    payload["occurred_at"] = iso(offset_ms=-1500)
    client.confirm(payload)
    stack.wait_synced()
    ev = stack.cc_events()[0]
    assert ev["occurred_at"] == payload["occurred_at"]
    assert ev["watch_received_at"] > ev["occurred_at"]
    assert ev["reporting_day"] == payload["occurred_at"][:10]
    client.close()
    time.sleep(0.1)
