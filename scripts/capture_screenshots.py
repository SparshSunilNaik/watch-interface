"""Captures handover screenshots from a RUNNING demo (scripts/start-demo.ps1).

Drives the real processes over HTTP (camera API with the demo token, the
simulator's loopback debug endpoints, the control-center outage switch and the
camera console) and stores watch screenshots plus browser screenshots of the
dashboard and camera console in docs/screenshots/live/.

    .venv\\Scripts\\python scripts\\capture_screenshots.py
"""
from __future__ import annotations

import os
import sys
import time
from pathlib import Path

import httpx

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "docs" / "screenshots" / "live"
WATCH = "http://127.0.0.1:8711"
HUB = "http://127.0.0.1:8710"
CONSOLE = "http://127.0.0.1:8712"


def tokens() -> dict:
    env = {}
    for line in (ROOT / ".demo" / "secrets.env").read_text().splitlines():
        if "=" in line:
            k, v = line.split("=", 1)
            env[k.strip()] = v.strip()
    return env


def wait(pred, timeout=20.0, what="condition"):
    end = time.time() + timeout
    while time.time() < end:
        try:
            if pred():
                return
        except httpx.HTTPError:
            pass
        time.sleep(0.2)
    raise TimeoutError(what)


def main() -> int:
    sys.path.insert(0, str(ROOT / "simulator" / "camera"))
    from elma_camera_sim.client import WatchClient

    OUT.mkdir(parents=True, exist_ok=True)
    tok = tokens()
    cam = WatchClient(WATCH, camera_id="camera-001", token=tok["ELMA_CAMERA_TOKEN"])
    http = httpx.Client(timeout=5)

    def state():
        return http.get(f"{WATCH}/api/v1/watch/state", headers={"Authorization": f"Bearer {tok['ELMA_CAMERA_TOKEN']}"}).json()

    def shot(name: str):
        for kind, path in (("framed", "/debug/screenshot-framed.png"), ("native", "/debug/screenshot.png")):
            (OUT / f"{name}-{kind}.png").write_bytes(http.get(WATCH + path).content)
        print("saved", name, "->", state()["display"]["screen"])

    def button(b="primary", press="short"):
        http.post(f"{WATCH}/debug/button", json={"button": b, "press": press})
        time.sleep(0.6)

    print("waiting for the camera console to be idle ...")
    wait(lambda: http.get(f"{CONSOLE}/api/status").json()["mode"] == "idle", 180, "console idle")
    wait(lambda: state()["display"]["screen"] == "READY", 30, "READY")
    shot("01-ready")

    run = format(int(time.time()) % 100000, "05d")
    attrs_ok = {"ripeness_score": 0.94, "detection_confidence": 0.97, "damage_detected": False, "variety": "Gala"}
    d = cam.detect(cam.detection_payload(f"apple-{run}-a", attrs_ok)).response
    wait(lambda: state()["display"]["screen"] == "PICK", 5, "PICK")
    time.sleep(0.5)
    shot("02-pick")
    cam.confirm(cam.confirmation_payload(f"apple-{run}-a", d["decision_id"]))
    wait(lambda: state()["display"]["screen"] == "PICK_CONFIRMED", 5, "confirmed")
    time.sleep(0.4)
    shot("03-pick-confirmed")

    cam.detect(cam.detection_payload(f"apple-{run}-b", {**attrs_ok, "ripeness_score": 0.55}))
    wait(lambda: state()["display"]["screen"] == "SKIP", 5, "SKIP")
    time.sleep(0.5)
    shot("04-skip")

    # Control center outage while the camera stays connected.
    http.post(f"{HUB}/admin/outage", json={"enabled": True})
    try:
        d = cam.detect(cam.detection_payload(f"apple-{run}-c", attrs_ok)).response
        cam.confirm(cam.confirmation_payload(f"apple-{run}-c", d["decision_id"]))
        wait(lambda: state()["control_center"]["status"] == "offline", 20, "hub offline")
        wait(lambda: state()["display"]["screen"] == "READY", 15, "READY during outage")
        time.sleep(0.5)
        shot("05-hub-offline-camera-connected")
    finally:
        http.post(f"{HUB}/admin/outage", json={"enabled": False})
    wait(lambda: state()["sync"]["pending"] == 0, 60, "queue drained")

    # Camera link lost.
    http.post(f"{CONSOLE}/api/heartbeats", json={"enabled": False})
    try:
        wait(lambda: state()["display"]["screen"] == "CAMERA_DISCONNECTED", 15, "camera lost")
        time.sleep(0.5)
        shot("06-camera-disconnected")
    finally:
        http.post(f"{CONSOLE}/api/heartbeats", json={"enabled": True})
    wait(lambda: state()["display"]["screen"] == "READY", 15, "READY again")

    button()  # Home -> Summary
    shot("07-session-summary")
    button()  # Summary -> Info
    shot("08-device-info")
    button("secondary")  # back home
    shot("09-home-after-navigation")

    # Browser views of the dashboard and the camera console.
    os.environ.setdefault("PLAYWRIGHT_BROWSERS_PATH", str(ROOT / ".tools" / "ms-playwright"))
    from playwright.sync_api import sync_playwright

    with sync_playwright() as p:
        b = p.chromium.launch()
        page = b.new_page(viewport={"width": 1440, "height": 1000})
        page.goto(HUB + "/")
        page.wait_for_selector(".device", timeout=15000)
        time.sleep(2)
        page.screenshot(path=str(OUT / "10-dashboard.png"), full_page=True)
        page.goto(CONSOLE + "/")
        time.sleep(3)
        page.screenshot(path=str(OUT / "11-camera-console.png"), full_page=True)
        b.close()
    print("browser screenshots saved")
    cam.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
