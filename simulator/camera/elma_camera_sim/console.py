"""Browser operator console for the camera simulator (default http://127.0.0.1:8712).

The console drives a :class:`Camera` in one of three modes:

* idle      - only heartbeats are sent;
* auto      - continuous seeded random harvesting;
* scenario  - one named scenario from :data:`SCENARIOS`;

and offers manual controls (observe one apple with chosen attributes, confirm
a pick, toggle camera heartbeats, toggle the control-center outage switch,
restart the watch simulator). Every HTTP exchange with the watch is shown in
the live log. Decisions always come from the watch.
"""
from __future__ import annotations

import itertools
import threading
from contextlib import asynccontextmanager
from collections import deque
from dataclasses import asdict
from pathlib import Path
from typing import Any, Optional

import httpx
from fastapi import FastAPI, HTTPException
from fastapi.responses import FileResponse, JSONResponse
from pydantic import BaseModel, ConfigDict, Field

from .client import Exchange, WatchClient, iso
from .scenarios import SCENARIOS, Apple, Camera, ScenarioResult, Stopped, run_auto, run_scenario

STATIC = Path(__file__).parent / "static"


class Strict(BaseModel):
    model_config = ConfigDict(extra="forbid")


class ScenarioRequest(Strict):
    name: str
    seed: int = Field(42, ge=0, le=2**31 - 1)


class AutoRequest(Strict):
    seed: int = Field(7, ge=0, le=2**31 - 1)


class ObserveRequest(Strict):
    ripeness_score: Optional[float] = None
    detection_confidence: Optional[float] = None
    damage_detected: Optional[bool] = None
    variety: str = Field("unknown", max_length=32)
    apple_id: Optional[str] = Field(None, max_length=64)


class PickRequest(Strict):
    apple_id: str = Field(..., max_length=64)
    decision_id: Optional[str] = Field(None, max_length=64)
    confirmation_confidence: float = Field(0.97, ge=0, le=1)
    resend_last: bool = False


class Toggle(Strict):
    enabled: bool


class Console:
    def __init__(self, watch_url: str, hub_url: Optional[str], camera_id: str, token: Optional[str],
                 heartbeat_s: float = 1.0):
        self.lock = threading.Lock()
        self.events: deque = deque(maxlen=400)
        self._ids = itertools.count(1)
        self.client = WatchClient(watch_url, camera_id=camera_id, token=token, on_exchange=self._on_exchange,
                                  retries=1)
        self.camera = Camera(self.client, hub_admin_url=hub_url, heartbeat_s=heartbeat_s, log=self._log)
        self.hub_url = hub_url
        self.mode = "idle"
        self.mode_detail = ""
        self.worker: Optional[threading.Thread] = None
        self.last_result: Optional[ScenarioResult] = None
        self.last_pick_payload: Optional[dict] = None
        self.last_decision: Optional[dict] = None
        self.last_heartbeat: Optional[str] = None

    # ------------------------------------------------------------ log
    def _push(self, item: dict) -> None:
        with self.lock:
            item["id"] = next(self._ids)
            self.events.append(item)

    def _on_exchange(self, ex: Exchange) -> None:
        if ex.kind in ("heartbeat", "health", "state", "summary") and ex.status == 200:
            # Routine polling is summarised in the status panel, not the log.
            if ex.kind == "heartbeat":
                self.last_heartbeat = ex.at
            return
        d = asdict(ex)
        d["type"] = "exchange"
        self._push(d)

    def _log(self, msg: str) -> None:
        self._push({"type": "log", "at": iso(), "message": msg})

    # ------------------------------------------------------------ modes
    def busy(self) -> bool:
        return self.worker is not None and self.worker.is_alive()

    def _run(self, mode: str, detail: str, fn) -> None:
        if self.busy():
            raise HTTPException(409, f"Camera is busy ({self.mode}: {self.mode_detail}); stop it first")
        self.mode, self.mode_detail = mode, detail

        def target():
            try:
                self.last_result = fn()
            except Exception as exc:  # keep the console alive and visible
                self._log(f"error: {type(exc).__name__}: {exc}")
            finally:
                self.mode, self.mode_detail = "idle", ""

        self.worker = threading.Thread(target=target, name=f"camera-{mode}", daemon=True)
        self.worker.start()

    def start_scenario(self, name: str, seed: int) -> None:
        if name not in SCENARIOS:
            raise HTTPException(404, f"Unknown scenario '{name}'")
        self._run("scenario", name, lambda: run_scenario(self.camera, name, seed))

    def start_auto(self, seed: int) -> None:
        self._run("auto", f"seed {seed}", lambda: run_auto(self.camera, seed))

    def stop(self) -> None:
        self.camera.stop_event.set()
        if self.worker:
            self.worker.join(timeout=15)

    # ------------------------------------------------------------ manual
    def observe(self, req: ObserveRequest) -> dict:
        if self.busy():
            raise HTTPException(409, "Stop the running mode before using manual controls")
        apple = Apple(req.apple_id or self.camera.next_apple_id(), req.ripeness_score, req.detection_confidence,
                      req.damage_detected, req.variety)
        res = ScenarioResult("manual", 0)
        self.camera.stop_event.clear()
        try:
            d = self.camera.observe(apple, res, note="manual observation", track_s=0.3)
        except Stopped:
            d = None
        self.last_decision = d
        return {"apple_id": apple.apple_id, "decision": d, "errors": res.errors}

    def pick(self, req: PickRequest) -> dict:
        if self.busy():
            raise HTTPException(409, "Stop the running mode before using manual controls")
        if req.resend_last:
            if not self.last_pick_payload:
                raise HTTPException(409, "No pick confirmation has been sent yet")
            ex = self.client.confirm(self.last_pick_payload, "manual: identical confirmation re-sent")
        else:
            payload = self.client.confirmation_payload(req.apple_id, req.decision_id, req.confirmation_confidence)
            self.last_pick_payload = payload
            ex = self.client.confirm(payload, "manual pick confirmation")
        return {"status": ex.status, "response": ex.response, "error": ex.error}

    def hub_outage(self, enabled: bool) -> bool:
        return self.camera.set_hub_outage(enabled)

    def hub_outage_state(self) -> Optional[bool]:
        if not self.hub_url:
            return None
        try:
            r = httpx.get(f"{self.hub_url.rstrip('/')}/admin/outage", timeout=1.0)
            return bool(r.json().get("enabled")) if r.status_code == 200 else None
        except (httpx.HTTPError, ValueError):
            return None

    # ------------------------------------------------------------ status
    def status(self) -> dict:
        h = self.client.health()
        s = self.client.state() if h.status == 200 else None
        state = s.response if s is not None and isinstance(s.response, dict) else None
        return {
            "watch_url": self.client.base_url,
            "hub_url": self.hub_url,
            "camera_id": self.client.camera_id,
            "watch_reachable": h.status == 200,
            "watch_health": h.response if h.status == 200 else None,
            "watch_error": h.error or (None if h.status == 200 else f"HTTP {h.status}"),
            "watch_state": state,
            "mode": self.mode,
            "mode_detail": self.mode_detail,
            "heartbeats_enabled": self.camera.heartbeats_enabled.is_set(),
            "last_heartbeat": self.last_heartbeat,
            "hub_outage": self.hub_outage_state(),
            "last_result": self.last_result.as_dict() if self.last_result else None,
            "last_decision": self.last_decision,
        }


def create_app(console: Console) -> FastAPI:
    @asynccontextmanager
    async def lifespan(_app: FastAPI):
        console.camera.start_heartbeats()
        console._log(f"camera {console.client.camera_id} console ready; watch at {console.client.base_url}")
        yield
        console.camera.shutdown()

    app = FastAPI(title="Elma camera simulator console", version="1.0.0", docs_url="/api/docs", redoc_url=None,
                  lifespan=lifespan)

    @app.get("/")
    def index():
        return FileResponse(STATIC / "index.html", headers={"Cache-Control": "no-store"})

    @app.get("/api/status")
    def status():
        return console.status()

    @app.get("/api/events")
    def events(after: int = 0, limit: int = 200):
        with console.lock:
            items = [e for e in console.events if e["id"] > after]
        return {"events": items[-max(1, min(limit, 400)):]}

    @app.get("/api/scenarios")
    def scenarios():
        return {"scenarios": [{"name": k, "description": v[1]} for k, v in SCENARIOS.items()]}

    @app.post("/api/scenario")
    def scenario(req: ScenarioRequest):
        console.start_scenario(req.name, req.seed)
        return {"started": req.name, "seed": req.seed}

    @app.post("/api/auto")
    def auto(req: AutoRequest):
        console.start_auto(req.seed)
        return {"started": "auto", "seed": req.seed}

    @app.post("/api/stop")
    def stop():
        console.stop()
        return {"stopped": True}

    @app.post("/api/manual/observe")
    def observe(req: ObserveRequest):
        return console.observe(req)

    @app.post("/api/manual/pick")
    def pick(req: PickRequest):
        return console.pick(req)

    @app.post("/api/heartbeats")
    def heartbeats(req: Toggle):
        (console.camera.heartbeats_enabled.set if req.enabled else console.camera.heartbeats_enabled.clear)()
        console._log(f"camera heartbeats {'resumed' if req.enabled else 'stopped (simulated disconnect)'}")
        return {"enabled": req.enabled}

    @app.post("/api/hub-outage")
    def hub_outage(req: Toggle):
        if not console.hub_outage(req.enabled):
            raise HTTPException(502, "Control center admin API not reachable")
        return {"enabled": req.enabled}

    @app.post("/api/watch-restart")
    def watch_restart():
        if console.busy():
            raise HTTPException(409, "Stop the running mode first")
        ok = console.camera.restart_watch()
        return JSONResponse({"restarted": ok}, status_code=200 if ok else 504)

    return app
