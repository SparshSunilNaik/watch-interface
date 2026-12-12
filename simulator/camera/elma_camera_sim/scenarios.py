"""Camera behaviour model and deterministic, seeded test/demo scenarios.

The camera only *observes* apples and *reports* picks. Whether an apple should
be picked is always taken from the watch's HTTP response; the simulated farmer
then reacts to that decision (mostly following it, sometimes not).
"""
from __future__ import annotations

import random
import threading
import time
from dataclasses import dataclass, field
from typing import Callable, Optional

import httpx

from .client import Exchange, WatchClient, iso

VARIETIES = ["Gala", "Fuji", "Honeycrisp", "Braeburn", "unknown"]


@dataclass
class Apple:
    apple_id: str
    ripeness: Optional[float]
    confidence: Optional[float]
    damaged: Optional[bool]
    variety: str = "unknown"

    def attributes(self) -> dict:
        a: dict = {}
        if self.ripeness is not None:
            a["ripeness_score"] = round(self.ripeness, 3)
        if self.confidence is not None:
            a["detection_confidence"] = round(self.confidence, 3)
        if self.damaged is not None:
            a["damage_detected"] = self.damaged
        a["variety"] = self.variety
        return a


@dataclass
class ScenarioResult:
    name: str
    seed: int
    apples_observed: int = 0
    decisions: dict = field(default_factory=lambda: {"PICK": 0, "SKIP": 0})
    confirmations_sent: int = 0
    counted: int = 0            # confirmations the watch acknowledged as counted
    duplicates: int = 0
    not_counted: int = 0
    rejected_requests: int = 0  # 4xx answers to deliberately invalid input
    approved_not_picked: int = 0
    deviations: int = 0
    errors: list = field(default_factory=list)
    notes: list = field(default_factory=list)

    def as_dict(self) -> dict:
        return self.__dict__.copy()


class Stopped(Exception):
    pass


class Camera:
    """A simulated head-mounted camera bound to one watch."""

    def __init__(self, client: WatchClient, hub_admin_url: Optional[str] = None, heartbeat_s: float = 1.0,
                 speed: float = 1.0, log: Optional[Callable[[str], None]] = None):
        self.client = client
        self.hub_admin_url = hub_admin_url.rstrip("/") if hub_admin_url else None
        self.heartbeat_s = heartbeat_s
        self.speed = speed  # < 1.0 => faster (tests)
        self.log = log or (lambda msg: None)
        self.stop_event = threading.Event()
        self.heartbeats_enabled = threading.Event()
        self.heartbeats_enabled.set()
        self.tracking: Optional[str] = None
        self._apple_seq = 0
        self._hb_thread: Optional[threading.Thread] = None
        self._alive = threading.Event()

    # ------------------------------------------------------------ lifecycle
    def start_heartbeats(self) -> None:
        if self._hb_thread and self._hb_thread.is_alive():
            return
        self._alive.set()
        self._hb_thread = threading.Thread(target=self._heartbeat_loop, name="camera-heartbeat", daemon=True)
        self._hb_thread.start()

    def shutdown(self) -> None:
        self._alive.clear()
        self.stop_event.set()

    def _heartbeat_loop(self) -> None:
        while self._alive.is_set():
            if self.heartbeats_enabled.is_set():
                self.client.heartbeat(self.tracking)
            time.sleep(self.heartbeat_s)

    def sleep(self, seconds: float) -> None:
        if self.stop_event.wait(seconds * self.speed):
            raise Stopped()

    # ------------------------------------------------------------ apples
    def next_apple_id(self) -> str:
        self._apple_seq += 1
        return f"apple-{self.client.run_id}-{self._apple_seq:04d}"

    def random_apple(self, rng: random.Random) -> Apple:
        ripe = rng.random() < 0.65
        confident = rng.random() < 0.88
        return Apple(
            self.next_apple_id(),
            ripeness=rng.uniform(0.82, 0.99) if ripe else rng.uniform(0.35, 0.79),
            confidence=rng.uniform(0.88, 0.995) if confident else rng.uniform(0.55, 0.84),
            damaged=rng.random() < 0.12,
            variety=rng.choice(VARIETIES),
        )

    def observe(self, apple: Apple, result: ScenarioResult, note: str = "", track_s: float = 0.6,
                event_id: Optional[str] = None, observed_offset_ms: int = 0) -> Optional[dict]:
        """Tracks an apple, sends the detection, returns the WATCH's decision."""
        self.tracking = apple.apple_id
        if self.heartbeats_enabled.is_set():
            self.client.heartbeat(apple.apple_id)
        self.sleep(track_s)
        ex = self.client.detect(
            self.client.detection_payload(apple.apple_id, apple.attributes(), event_id, observed_offset_ms), note)
        self.tracking = None
        result.apples_observed += 1
        if ex.status == 200 and isinstance(ex.response, dict):
            verdict = ex.response.get("decision")
            if verdict in result.decisions:
                result.decisions[verdict] += 1
            self.log(f"{apple.apple_id}: watch says {verdict} ({ex.response.get('reason_code')})")
            return ex.response
        result.errors.append(f"detection {apple.apple_id}: HTTP {ex.status} {ex.error or ''}")
        return None

    def report_pick(self, apple_id: str, decision_id: Optional[str], result: ScenarioResult, note: str = "",
                    event_id: Optional[str] = None, confidence: float = 0.97) -> Exchange:
        payload = self.client.confirmation_payload(apple_id, decision_id, confidence, event_id)
        ex = self.client.confirm(payload, note)
        self._account(ex, result)
        return ex

    def resend(self, payload: dict, result: ScenarioResult, note: str) -> Exchange:
        ex = self.client.confirm(payload, note)
        self._account(ex, result)
        return ex

    @staticmethod
    def _account(ex: Exchange, result: ScenarioResult) -> None:
        result.confirmations_sent += 1
        if isinstance(ex.response, dict):
            if ex.response.get("counted"):
                result.counted += 1
                if ex.response.get("policy_deviation"):
                    result.deviations += 1
            elif ex.response.get("status") == "duplicate":
                result.duplicates += 1
            elif ex.response.get("status") == "not_counted":
                result.not_counted += 1
        if ex.status is None or ex.status >= 500:
            result.errors.append(f"harvest event: HTTP {ex.status} {ex.error or ''}")

    def harvest(self, apple: Apple, result: ScenarioResult, rng: random.Random, follow_prob: float = 0.85,
                deviation_prob: float = 0.07, pick_delay: tuple = (1.2, 2.5)) -> None:
        """Observe -> watch decides -> simulated farmer reacts -> camera confirms."""
        decision = self.observe(apple, result)
        if not decision:
            return
        if decision["decision"] == "PICK":
            if rng.random() < follow_prob:
                self.sleep(rng.uniform(*pick_delay))
                self.report_pick(apple.apple_id, decision["decision_id"], result, "farmer picked approved apple")
            else:
                result.approved_not_picked += 1
                self.log(f"{apple.apple_id}: approved but not picked")
        elif rng.random() < deviation_prob:
            self.sleep(rng.uniform(*pick_delay))
            self.report_pick(apple.apple_id, decision["decision_id"], result, "farmer picked despite SKIP")

    # ------------------------------------------------------------ environment controls
    def set_hub_outage(self, enabled: bool) -> bool:
        if not self.hub_admin_url:
            self.log("hub admin URL not configured; cannot toggle outage")
            return False
        try:
            r = httpx.post(f"{self.hub_admin_url}/admin/outage", json={"enabled": enabled}, timeout=2.0)
            self.log(f"control-center outage simulation {'ON' if enabled else 'OFF'} (HTTP {r.status_code})")
            return r.status_code == 200
        except httpx.HTTPError as exc:
            self.log(f"cannot reach control center admin API: {exc}")
            return False

    def restart_watch(self, timeout_s: float = 20.0) -> bool:
        """Asks the simulator to restart its own process, then waits for it."""
        before = self.client.health()
        uptime_before = before.response.get("uptime_ms") if isinstance(before.response, dict) else None
        ex = self.client.post("restart", "/debug/restart", {}, note="simulator-only: restart watch process")
        if ex.status not in (200, 202):
            self.log("watch restart endpoint unavailable")
            return False
        deadline = time.time() + timeout_s
        time.sleep(1.0)
        while time.time() < deadline:
            h = self.client.health()
            if h.status == 200 and isinstance(h.response, dict):
                if uptime_before is None or h.response.get("uptime_ms", 0) < uptime_before:
                    self.log("watch is back after restart")
                    return True
            time.sleep(0.5)
        return False


# ====================================================================== scenarios

def sc_demo(cam: Camera, rng: random.Random, res: ScenarioResult) -> None:
    """Curated, fully deterministic demonstration sequence."""
    seq = [
        ("ripe Gala", Apple(cam.next_apple_id(), 0.95, 0.97, False, "Gala"), "pick"),
        ("unripe apple", Apple(cam.next_apple_id(), 0.52, 0.96, False, "Gala"), "leave"),
        ("ripe Fuji + duplicate report", Apple(cam.next_apple_id(), 0.91, 0.98, False, "Fuji"), "pick-dup"),
        ("damaged apple picked anyway", Apple(cam.next_apple_id(), 0.93, 0.97, True, "Fuji"), "pick"),
        ("ripe apple left on tree", Apple(cam.next_apple_id(), 0.90, 0.96, False, "Honeycrisp"), "leave"),
        ("blurry detection", Apple(cam.next_apple_id(), 0.94, 0.62, False, "unknown"), "leave"),
        ("ripe Honeycrisp", Apple(cam.next_apple_id(), 0.97, 0.99, False, "Honeycrisp"), "pick"),
    ]
    for label, apple, action in seq:
        cam.log(f"--- {label}")
        d = cam.observe(apple, res, note=label, track_s=1.0)
        if not d:
            continue
        cam.sleep(2.2)
        if action.startswith("pick"):
            ex = cam.report_pick(apple.apple_id, d["decision_id"], res, note=label)
            if action == "pick-dup":
                cam.sleep(0.8)
                cam.resend(ex.request, res, "camera re-sent the same pick (network retry)")
        elif d["decision"] == "PICK":
            res.approved_not_picked += 1
        cam.sleep(2.8)


def sc_normal(cam: Camera, rng: random.Random, res: ScenarioResult, apples: int = 10) -> None:
    for _ in range(apples):
        cam.harvest(cam.random_apple(rng), res, rng)
        cam.sleep(rng.uniform(1.0, 2.0))


def sc_rapid(cam: Camera, rng: random.Random, res: ScenarioResult) -> None:
    for _ in range(25):
        cam.harvest(cam.random_apple(rng), res, rng, pick_delay=(0.1, 0.25))
        cam.sleep(0.1)


def sc_duplicate_detections(cam: Camera, rng: random.Random, res: ScenarioResult) -> None:
    apple = Apple(cam.next_apple_id(), 0.93, 0.97, False, "Gala")
    payload = cam.client.detection_payload(apple.apple_id, apple.attributes())
    first = cam.client.detect(payload, "original detection")
    again = cam.client.detect(payload, "same detection event re-sent (retry)")
    res.apples_observed += 1
    if isinstance(first.response, dict) and isinstance(again.response, dict):
        same = first.response.get("decision_id") == again.response.get("decision_id")
        res.notes.append(f"retry returned the same decision: {same}")
    cam.sleep(0.4)
    d2 = cam.observe(apple, res, note="same apple observed again (new event)")
    if d2:
        res.notes.append(f"repeat observation flagged: {d2.get('repeat_observation')}")
        cam.report_pick(apple.apple_id, d2["decision_id"], res, "picked once")
        cam.sleep(0.4)
        d3 = cam.observe(apple, res, note="apple seen again after picking")
        if d3:
            res.notes.append(f"after harvest: {d3['decision']} / {d3['reason_code']}")


def sc_duplicate_confirmations(cam: Camera, rng: random.Random, res: ScenarioResult) -> None:
    apple = Apple(cam.next_apple_id(), 0.95, 0.98, False, "Fuji")
    d = cam.observe(apple, res)
    if not d:
        return
    ex = cam.report_pick(apple.apple_id, d["decision_id"], res, "pick confirmation")
    cam.resend(ex.request, res, "identical confirmation re-sent")
    cam.resend(ex.request, res, "identical confirmation re-sent again")
    cam.report_pick(apple.apple_id, d["decision_id"], res, "same apple reported with a NEW event id")


def sc_delayed(cam: Camera, rng: random.Random, res: ScenarioResult) -> None:
    apple = Apple(cam.next_apple_id(), 0.92, 0.97, False, "Gala")
    d = cam.observe(apple, res)
    if not d:
        return
    cam.log("confirmation delayed by 12 s (decision expires on the watch meanwhile)")
    cam.sleep(12)
    cam.report_pick(apple.apple_id, d["decision_id"], res, "late confirmation")


def sc_out_of_order(cam: Camera, rng: random.Random, res: ScenarioResult) -> None:
    apple = Apple(cam.next_apple_id(), 0.93, 0.97, False, "Gala")
    newer = cam.client.detection_payload(apple.apple_id, apple.attributes())
    older = cam.client.detection_payload(apple.apple_id, dict(apple.attributes(), ripeness_score=0.4),
                                         observed_offset_ms=-3000)
    cam.client.detect(newer, "newer observation arrives first")
    o = cam.client.detect(older, "older observation arrives late")
    res.apples_observed += 2
    if isinstance(o.response, dict):
        res.notes.append(f"late older observation -> {o.response.get('reason_code')}")
    early_apple = cam.next_apple_id()
    cam.report_pick(early_apple, None, res, "pick reported BEFORE any detection")
    late = cam.client.detect(cam.client.detection_payload(early_apple, apple.attributes()),
                             "detection for an already-picked apple")
    if isinstance(late.response, dict):
        res.notes.append(f"detection after pick -> {late.response.get('reason_code')}")


def sc_invalid(cam: Camera, rng: random.Random, res: ScenarioResult) -> None:
    c = cam.client
    cases = [
        ("malformed JSON", "/api/v1/camera/detections", '{"schema_version": "1.0", "event_id": '),
        ("wrong schema version", "/api/v1/camera/detections",
         '{"schema_version":"9.0","event_id":"e","camera_id":"c","apple_id":"a","observed_at":"' + iso() + '","attributes":{}}'),
        ("missing apple_id", "/api/v1/camera/detections",
         '{"schema_version":"1.0","event_id":"e1","camera_id":"c","observed_at":"' + iso() + '","attributes":{}}'),
        ("ripeness as text", "/api/v1/camera/detections",
         '{"schema_version":"1.0","event_id":"e2","camera_id":"c","apple_id":"a","observed_at":"' + iso() + '","attributes":{"ripeness_score":"very"}}'),
        ("unsupported event type", "/api/v1/camera/harvest-events",
         '{"schema_version":"1.0","event_id":"e3","camera_id":"c","apple_id":"a","event_type":"apple.dropped","occurred_at":"' + iso() + '","confirmation_confidence":0.9}'),
    ]
    for label, path, raw in cases:
        ex = c.raw("invalid", path, raw, note=label)
        if ex.status is not None and 400 <= ex.status < 500:
            res.rejected_requests += 1
    # Structurally valid but out-of-range / missing values => the watch answers SKIP.
    for label, attrs in [("confidence 1.7 (out of range)", {"ripeness_score": 0.9, "detection_confidence": 1.7,
                                                             "damage_detected": False}),
                         ("ripeness missing", {"detection_confidence": 0.95, "damage_detected": False})]:
        ex = c.detect(c.detection_payload(cam.next_apple_id(), attrs), note=label)
        res.apples_observed += 1
        if isinstance(ex.response, dict) and ex.response.get("decision") in res.decisions:
            res.decisions[ex.response["decision"]] += 1


def sc_camera_disconnect(cam: Camera, rng: random.Random, res: ScenarioResult) -> None:
    apple = Apple(cam.next_apple_id(), 0.94, 0.97, False, "Gala")
    cam.observe(apple, res, note="decision shown, then the camera link drops")
    cam.log("camera link lost: heartbeats stopped for 8 s")
    cam.heartbeats_enabled.clear()
    try:
        cam.sleep(8)
    finally:
        cam.heartbeats_enabled.set()
    cam.log("camera link restored")
    cam.client.heartbeat()
    cam.sleep(1.5)
    cam.harvest(Apple(cam.next_apple_id(), 0.95, 0.98, False, "Fuji"), res, random.Random(1), follow_prob=1.0)


def sc_hub_outage(cam: Camera, rng: random.Random, res: ScenarioResult) -> None:
    if not cam.set_hub_outage(True):
        res.errors.append("could not enable outage simulation")
        return
    try:
        cam.log("harvesting continues while the control center is unavailable")
        for _ in range(5):
            cam.harvest(cam.random_apple(rng), res, rng, follow_prob=1.0, pick_delay=(0.6, 1.0))
        cam.sleep(4)
    finally:
        cam.set_hub_outage(False)
    cam.log("control center back: the watch uploads its queue")
    cam.sleep(6)


def sc_watch_restart(cam: Camera, rng: random.Random, res: ScenarioResult) -> None:
    for _ in range(3):
        cam.harvest(cam.random_apple(rng), res, rng, follow_prob=1.0, pick_delay=(0.5, 0.9))
    before = cam.client.summary().response
    if not cam.restart_watch():
        res.errors.append("watch did not come back after restart")
        return
    after = cam.client.summary().response
    if isinstance(before, dict) and isinstance(after, dict):
        same = before["totals"]["today"] == after["totals"]["today"]
        res.notes.append(f"today's total before/after restart: {before['totals']['today']}/{after['totals']['today']}"
                         f" (preserved: {same})")


def sc_recovery(cam: Camera, rng: random.Random, res: ScenarioResult) -> None:
    """Outage + restart while records are still queued, then recovery."""
    if not cam.set_hub_outage(True):
        res.errors.append("could not enable outage simulation")
        return
    try:
        for _ in range(4):
            cam.harvest(cam.random_apple(rng), res, rng, follow_prob=1.0, pick_delay=(0.5, 0.9))
        cam.restart_watch()
        cam.sleep(2)
    finally:
        cam.set_hub_outage(False)
    cam.sleep(8)


SCENARIOS: dict[str, tuple[Callable, str]] = {
    "demo": (sc_demo, "Curated deterministic demo: PICK, SKIP, duplicate, deviation, not picked"),
    "normal": (sc_normal, "Normal harvesting of 10 random (seeded) apples"),
    "rapid": (sc_rapid, "Rapid harvesting: 25 apples with very short delays"),
    "duplicate-detections": (sc_duplicate_detections, "Detection retries and repeated observations"),
    "duplicate-confirmations": (sc_duplicate_confirmations, "The same pick reported several times"),
    "delayed": (sc_delayed, "Confirmation arrives after the decision expired"),
    "out-of-order": (sc_out_of_order, "Older observation after newer; pick before detection"),
    "invalid": (sc_invalid, "Malformed and invalid payloads"),
    "camera-disconnect": (sc_camera_disconnect, "Camera link drops for 8 s, then recovers"),
    "hub-outage": (sc_hub_outage, "Control center unavailable while harvesting continues"),
    "watch-restart": (sc_watch_restart, "Watch process restarts; totals survive"),
    "recovery": (sc_recovery, "Outage + watch restart with queued records, then sync"),
}


def run_scenario(cam: Camera, name: str, seed: int = 42) -> ScenarioResult:
    fn, _ = SCENARIOS[name]
    res = ScenarioResult(name=name, seed=seed)
    rng = random.Random(seed)
    cam.stop_event.clear()
    cam.log(f"=== scenario '{name}' (seed {seed}) started")
    try:
        fn(cam, rng, res)
    except Stopped:
        res.notes.append("stopped by operator")
    cam.log(f"=== scenario '{name}' finished: {res.counted} counted, {res.duplicates} duplicates, "
            f"{res.approved_not_picked} approved-not-picked, {res.deviations} deviations")
    return res


def run_auto(cam: Camera, seed: int) -> ScenarioResult:
    """Continuous realistic harvesting until stopped."""
    res = ScenarioResult(name="auto", seed=seed)
    rng = random.Random(seed)
    cam.stop_event.clear()
    cam.log(f"=== automatic mode started (seed {seed})")
    try:
        while True:
            cam.harvest(cam.random_apple(rng), res, rng)
            cam.sleep(rng.uniform(1.5, 3.0))
    except Stopped:
        cam.log("=== automatic mode stopped")
    return res
