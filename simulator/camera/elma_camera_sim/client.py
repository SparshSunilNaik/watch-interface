"""HTTP client for the watch's camera-facing API."""
from __future__ import annotations

import itertools
import time
from dataclasses import dataclass, field
from datetime import datetime, timedelta, timezone
from typing import Any, Callable, Optional

import httpx

SCHEMA_VERSION = "1.0"


def iso(dt: Optional[datetime] = None, offset_ms: int = 0) -> str:
    dt = (dt or datetime.now(timezone.utc)) + timedelta(milliseconds=offset_ms)
    return dt.isoformat(timespec="milliseconds").replace("+00:00", "Z")


@dataclass
class Exchange:
    """One HTTP request/response, as shown in the console log."""

    kind: str
    method: str
    path: str
    request: Any
    status: Optional[int]
    response: Any
    ms: float
    error: Optional[str] = None
    note: str = ""
    at: str = field(default_factory=iso)


class WatchClient:
    def __init__(self, base_url: str, camera_id: str = "camera-001", token: Optional[str] = None,
                 timeout_s: float = 2.0, on_exchange: Optional[Callable[[Exchange], None]] = None,
                 retries: int = 2):
        self.base_url = base_url.rstrip("/")
        self.camera_id = camera_id
        headers = {"Content-Type": "application/json"}
        if token:
            headers["Authorization"] = f"Bearer {token}"
        self._http = httpx.Client(base_url=self.base_url, headers=headers, timeout=timeout_s)
        self._seq = itertools.count(1)
        self._run = format(int(time.time() * 1000) % 0xFFFFFF, "06x")
        self.on_exchange = on_exchange
        self.retries = retries

    def close(self) -> None:
        self._http.close()

    @property
    def run_id(self) -> str:
        """Per-process id: keeps apple/event ids unique across runs (the watch persists them)."""
        return self._run

    def new_event_id(self, prefix: str = "evt") -> str:
        return f"{prefix}-{self.camera_id}-{self._run}-{next(self._seq):05d}"

    # ------------------------------------------------------------ transport
    def _send(self, kind: str, method: str, path: str, body: Any = None, raw: Optional[str] = None,
              note: str = "") -> Exchange:
        """Sends one request. Transport failures are retried with the SAME
        payload (event ids make retries idempotent on the watch)."""
        attempt = 0
        while True:
            t0 = time.perf_counter()
            try:
                if raw is not None:
                    r = self._http.request(method, path, content=raw.encode())
                elif body is None:
                    r = self._http.request(method, path)
                else:
                    r = self._http.request(method, path, json=body)
                try:
                    payload = r.json()
                except ValueError:
                    payload = r.text
                ex = Exchange(kind, method, path, raw if raw is not None else body, r.status_code, payload,
                              (time.perf_counter() - t0) * 1000, note=note)
                break
            except httpx.HTTPError as exc:
                ex = Exchange(kind, method, path, raw if raw is not None else body, None, None,
                              (time.perf_counter() - t0) * 1000, error=f"{type(exc).__name__}: {exc}", note=note)
                attempt += 1
                if attempt > self.retries:
                    break
                time.sleep(0.2 * attempt)
        if self.on_exchange:
            self.on_exchange(ex)
        return ex

    # ------------------------------------------------------------ API
    def health(self) -> Exchange:
        return self._send("health", "GET", "/health")

    def heartbeat(self, tracking_apple_id: Optional[str] = None) -> Exchange:
        body = {"schema_version": SCHEMA_VERSION, "camera_id": self.camera_id, "sent_at": iso(),
                "status": "tracking" if tracking_apple_id else "idle"}
        if tracking_apple_id:
            body["tracking_apple_id"] = tracking_apple_id
        return self._send("heartbeat", "POST", "/api/v1/camera/heartbeat", body)

    def detection_payload(self, apple_id: str, attributes: dict, event_id: Optional[str] = None,
                          observed_offset_ms: int = 0) -> dict:
        return {"schema_version": SCHEMA_VERSION, "event_id": event_id or self.new_event_id("det"),
                "camera_id": self.camera_id, "apple_id": apple_id, "observed_at": iso(offset_ms=observed_offset_ms),
                "attributes": attributes}

    def detect(self, payload: dict, note: str = "") -> Exchange:
        return self._send("detection", "POST", "/api/v1/camera/detections", payload, note=note)

    def confirmation_payload(self, apple_id: str, decision_id: Optional[str], confidence: float = 0.97,
                             event_id: Optional[str] = None) -> dict:
        return {"schema_version": SCHEMA_VERSION, "event_id": event_id or self.new_event_id("pick"),
                "camera_id": self.camera_id, "apple_id": apple_id, "decision_id": decision_id,
                "event_type": "apple.picked", "occurred_at": iso(), "confirmation_confidence": confidence}

    def confirm(self, payload: dict, note: str = "") -> Exchange:
        return self._send("harvest", "POST", "/api/v1/camera/harvest-events", payload, note=note)

    def decision(self, decision_id: str) -> Exchange:
        return self._send("decision", "GET", f"/api/v1/camera/decisions/{decision_id}")

    def summary(self) -> Exchange:
        return self._send("summary", "GET", "/api/v1/harvest/summary")

    def state(self) -> Exchange:
        return self._send("state", "GET", "/api/v1/watch/state")

    def raw(self, kind: str, path: str, raw: str, note: str = "") -> Exchange:
        return self._send(kind, "POST", path, raw=raw, note=note)

    def post(self, kind: str, path: str, body: Any, note: str = "") -> Exchange:
        return self._send(kind, "POST", path, body, note=note)
