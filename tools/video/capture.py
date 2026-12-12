"""Record real footage of the running Elma demo for the product video.

Drives the live demo through the camera simulator's console API (the same
buttons an operator would press) and, in parallel, records:
  * the watch simulator's actual LVGL frames (GET /debug/screenshot.png, 240x280)
  * the watch's own state report (display/totals/sync) for annotations
  * full-page screenshots of the control-center dashboard and camera console
Every item carries a timestamp relative to the start, plus a marks file that
records each scripted action and the real response it produced. Nothing here
synthesises results: the video is cut from these recordings.

Usage: python capture.py <repo_dir> <out_dir>
(normally: python tools/video/capture.py . tools/video/.work/capture)
"""
from __future__ import annotations

import json
import os
import re
import sys
import threading
import time
from pathlib import Path

import httpx
from playwright.sync_api import sync_playwright

REPO = Path(sys.argv[1])
OUT = Path(sys.argv[2])
WATCH = "http://127.0.0.1:8711"
CC = "http://127.0.0.1:8710"
CAM = "http://127.0.0.1:8712"

T0 = time.monotonic()
stop = threading.Event()
marks: list[dict] = []


def now() -> float:
    return round(time.monotonic() - T0, 3)


def mark(name: str, **data) -> None:
    marks.append({"t": now(), "name": name, **data})
    print(f"{now():7.2f}  {name}", flush=True)


def camera_token() -> str:
    text = (REPO / ".demo" / "secrets.env").read_text(encoding="utf-8")
    return re.search(r"^ELMA_CAMERA_TOKEN=(.+)$", text, re.M).group(1).strip()


def watch_recorder() -> None:
    """Real LVGL frames from the simulator plus its state report."""
    frames = OUT / "watch"
    frames.mkdir(parents=True, exist_ok=True)
    index, states = [], []
    headers = {"Authorization": f"Bearer {camera_token()}"}
    last_state = 0.0
    with httpx.Client(timeout=2) as c:
        n = 0
        while not stop.is_set():
            t = now()
            r = c.get(f"{WATCH}/debug/screenshot.png")
            if r.status_code == 200:
                name = f"{n:05d}.png"
                (frames / name).write_bytes(r.content)
                index.append({"t": t, "file": name})
                n += 1
            if t - last_state > 0.25:
                s = c.get(f"{WATCH}/api/v1/watch/state", headers=headers).json()
                states.append({"t": t, "display": s["display"], "totals": s["totals"], "sync": s["sync"],
                               "control_center": s["control_center"]["status"], "camera": s["camera"]["status"]})
                last_state = t
            time.sleep(0.02)
    (OUT / "watch.json").write_text(json.dumps(index), encoding="utf-8")
    (OUT / "watch_states.json").write_text(json.dumps(states, indent=1), encoding="utf-8")


# Regions of interest, recorded per screenshot (CSS pixels, document coordinates)
# so that the video can crop panels exactly even when the layout grows.
SELECTORS = {
    "dashboard": {"header": "header.top", "kpis": "section.kpis", "device": "article.device",
                  "events": "section:has([data-testid=events-table])",
                  "requests": "section:has([data-testid=request-log])", "banner": ".banner"},
    "console": {"header": "header", "watch": "section:has(#screen)", "log": "section:has(#log)"},
}
RECTS_JS = """(sel) => { const out = {}; for (const [k, q] of Object.entries(sel)) {
  const el = document.querySelector(q); if (!el) continue; const r = el.getBoundingClientRect();
  out[k] = [r.left + scrollX, r.top + scrollY, r.width, r.height]; } return out; }"""


def browser_recorder() -> None:
    """Full-page screenshots of the dashboard and the camera console."""
    pages_dir = {k: OUT / k for k in ("dashboard", "console")}
    for d in pages_dir.values():
        d.mkdir(parents=True, exist_ok=True)
    index = {"dashboard": [], "console": []}
    with sync_playwright() as p:
        exe = os.environ.get("ELMA_VIDEO_CHROME")  # optional: a specific Chromium build
        browser = p.chromium.launch(executable_path=exe or None)
        ctx = browser.new_context(viewport={"width": 1440, "height": 900}, device_scale_factor=1.5,
                                  color_scheme="dark")
        pages = {"dashboard": ctx.new_page(), "console": ctx.new_page()}
        pages["dashboard"].goto(CC + "/")
        pages["console"].goto(CAM + "/")
        time.sleep(2)
        n = 0
        while not stop.is_set():
            for key, page in pages.items():
                t = now()
                name = f"{n:05d}.png"
                page.screenshot(path=str(pages_dir[key] / name), full_page=True)
                rects = page.evaluate(RECTS_JS, SELECTORS[key])
                index[key].append({"t": t, "file": name, "rects": rects})
            n += 1
        browser.close()
    (OUT / "browser.json").write_text(json.dumps(index), encoding="utf-8")


def post(c: httpx.Client, path: str, body: dict) -> dict:
    r = c.post(CAM + path, json=body)
    r.raise_for_status()
    return r.json()


def observe(c, name, ripeness, confidence, damage, variety):
    res = post(c, "/api/manual/observe", {"ripeness_score": ripeness, "detection_confidence": confidence,
                                          "damage_detected": damage, "variety": variety})
    mark(name, apple_id=res["apple_id"], decision=res["decision"],
         request={"ripeness_score": ripeness, "detection_confidence": confidence,
                  "damage_detected": damage, "variety": variety})
    return res


def confirm(c, name, obs):
    res = post(c, "/api/manual/pick", {"apple_id": obs["apple_id"], "decision_id": obs["decision"]["decision_id"]})
    mark(name, apple_id=obs["apple_id"], status=res["status"], response=res["response"])
    return res


def direct() -> None:
    with httpx.Client(timeout=10) as c:
        mark("start")
        time.sleep(6)
        # A: a ripe apple -> PICK, count does NOT change until the camera confirms the pick
        a = observe(c, "observe_pick_1", 0.94, 0.97, False, "Gala")
        time.sleep(6)
        confirm(c, "confirm_1", a)
        time.sleep(5)
        # B: unripe apple -> SKIP
        observe(c, "observe_skip_1", 0.52, 0.95, False, "Fuji")
        time.sleep(6)
        # C: another confirmed pick
        b = observe(c, "observe_pick_2", 0.91, 0.98, False, "Honeycrisp")
        time.sleep(3)
        confirm(c, "confirm_2", b)
        time.sleep(6)
        # D: genuine control-center outage (mock returns 503); harvesting continues
        post(c, "/api/hub-outage", {"enabled": True})
        mark("outage_on")
        time.sleep(7)
        for i, (r, conf, dmg, var) in enumerate([(0.95, 0.97, False, "Gala"), (0.93, 0.96, True, "Fuji"),
                                                 (0.92, 0.97, False, "Gala"), (0.96, 0.98, False, "Honeycrisp")]):
            o = observe(c, f"outage_observe_{i}", r, conf, dmg, var)
            time.sleep(2.5)
            if o["decision"]["decision"] == "PICK":
                confirm(c, f"outage_confirm_{i}", o)
            time.sleep(3)
        time.sleep(4)
        post(c, "/api/hub-outage", {"enabled": False})
        mark("outage_off")
        # Wait for the watch's own retry (exponential backoff, up to 30 s) to drain the queue.
        deadline = time.monotonic() + 60
        while time.monotonic() < deadline:
            st = c.get(CAM + "/api/status").json().get("watch_state") or {}
            if st.get("sync", {}).get("pending") == 0 and st.get("control_center", {}).get("status") == "connected":
                break
            time.sleep(0.25)
        mark("synced")
        time.sleep(9)
        mark("end")
        time.sleep(3)


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    threads = [threading.Thread(target=watch_recorder), threading.Thread(target=browser_recorder)]
    for th in threads:
        th.start()
    time.sleep(5)
    try:
        direct()
    finally:
        stop.set()
        for th in threads:
            th.join()
        (OUT / "marks.json").write_text(json.dumps(marks, indent=1), encoding="utf-8")


if __name__ == "__main__":
    main()
