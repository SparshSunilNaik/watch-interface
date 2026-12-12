"""Starts the real watch simulator and mock control center as separate OS
processes on free loopback ports, for end-to-end and browser tests."""
from __future__ import annotations

import os
import socket
import subprocess
import sys
import time
from pathlib import Path
from typing import Optional

import httpx

ROOT = Path(__file__).resolve().parents[2]
WATCH_EXE = ROOT / "build" / "sim" / ("elma_watch_sim.exe" if os.name == "nt" else "elma_watch_sim")
FRONTEND_DIST = ROOT / "control-center" / "frontend" / "dist"

HUB_TOKEN = "e2e-hub-token-not-secret"
CAMERA_TOKEN = "e2e-camera-token-not-secret"


def free_port() -> int:
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def wait_until(predicate, timeout: float, interval: float = 0.2, what: str = "condition"):
    deadline = time.time() + timeout
    last = None
    while time.time() < deadline:
        try:
            last = predicate()
            if last:
                return last
        except Exception as exc:  # noqa: BLE001 - keep polling
            last = exc
        time.sleep(interval)
    raise TimeoutError(f"timed out after {timeout}s waiting for {what} (last: {last!r})")


class Proc:
    def __init__(self, name: str, args: list[str], log: Path, env: Optional[dict] = None):
        self.name, self.args, self.log_path, self.env = name, args, log, env
        self.p: Optional[subprocess.Popen] = None

    def start(self) -> "Proc":
        self.log_path.parent.mkdir(parents=True, exist_ok=True)
        log = open(self.log_path, "ab")
        flags = subprocess.CREATE_NEW_PROCESS_GROUP if os.name == "nt" else 0
        self.p = subprocess.Popen(self.args, stdout=log, stderr=subprocess.STDOUT, env=self.env, cwd=ROOT,
                                  creationflags=flags)
        log.close()
        return self

    def kill(self) -> None:
        """Hard kill (no graceful shutdown): models power loss / crash."""
        if self.p and self.p.poll() is None:
            self.p.kill()
            self.p.wait(timeout=10)

    @property
    def alive(self) -> bool:
        return self.p is not None and self.p.poll() is None


class Stack:
    def __init__(self, workdir: Path, camera_timeout_ms: int = 5000, frontend: bool = False):
        self.dir = workdir
        self.cc_port = free_port()
        self.watch_port = free_port()
        self.cc_url = f"http://127.0.0.1:{self.cc_port}"
        self.watch_url = f"http://127.0.0.1:{self.watch_port}"
        env = dict(os.environ)
        env["ELMA_HUB_TOKEN"] = HUB_TOKEN
        env["ELMA_CAMERA_TOKEN"] = CAMERA_TOKEN
        self.env = env
        self.camera_timeout_ms = camera_timeout_ms
        self.frontend = frontend
        self.cc: Optional[Proc] = None
        self.watch: Optional[Proc] = None
        self.watch_http = httpx.Client(base_url=self.watch_url, timeout=3,
                                       headers={"Authorization": f"Bearer {CAMERA_TOKEN}"})
        self.cc_http = httpx.Client(base_url=self.cc_url, timeout=3)

    # ------------------------------------------------------------ processes
    def start_cc(self) -> None:
        args = [sys.executable, "-m", "elma_control_center", "--port", str(self.cc_port), "--db",
                str(self.dir / "cc.db"), "--frontend", str(FRONTEND_DIST if self.frontend else self.dir / "none")]
        self.cc = Proc("control-center", args, self.dir / "cc.log", self.env).start()
        wait_until(lambda: self.cc_http.get("/health").status_code == 200, 30, what="control center health")

    def start_watch(self) -> None:
        args = [str(WATCH_EXE), "--headless", "--port", str(self.watch_port), "--hub-url", self.cc_url,
                "--data-dir", str(self.dir / "watch"), "--camera-timeout-ms", str(self.camera_timeout_ms),
                "--device-id", "watch-e2e-01"]
        self.watch = Proc("watch", args, self.dir / "watch.log", self.env).start()
        wait_until(lambda: self.watch_http.get("/health").status_code == 200, 30, what="watch health")

    def start(self) -> "Stack":
        self.start_cc()
        self.start_watch()
        return self

    def stop(self) -> None:
        for p in (self.watch, self.cc):
            if p:
                p.kill()
        self.watch_http.close()
        self.cc_http.close()

    # ------------------------------------------------------------ queries
    def watch_state(self) -> dict:
        return self.watch_http.get("/api/v1/watch/state").json()

    def watch_summary(self) -> dict:
        return self.watch_http.get("/api/v1/harvest/summary").json()

    def cc_summary(self) -> dict:
        return self.cc_http.get("/api/v1/harvest/summary").json()

    def cc_events(self) -> list[dict]:
        return self.cc_http.get("/api/v1/harvest/events", params={"limit": 1000}).json()["events"]

    def wait_synced(self, timeout: float = 30) -> dict:
        def synced():
            st = self.watch_state()
            if st["sync"]["pending"] == 0 and self.cc_summary()["total_confirmed"] == st["totals"]["lifetime"]:
                return st
            return None

        return wait_until(synced, timeout, 0.3, "watch queue to drain into the control center")
