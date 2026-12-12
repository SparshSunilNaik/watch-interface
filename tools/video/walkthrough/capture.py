"""Record the software walkthrough: the real system, start to finish.

Drives a running demo (start-demo.ps1 -Fresh -NoBrowser) through the camera
simulator's own console API and records, in parallel and with timestamps:

  * watch/      the watch's actual LVGL frames (GET /debug/screenshot.png)
  * window/     the native simulator window itself, title bar included
                (Win32 PrintWindow, so other windows on screen never appear)
  * dashboard/  console/   full-page screenshots of both web UIs
  * probes.json the control center's /health as seen from outside
  * exchanges.json  every HTTP exchange the camera simulator logged
  * marks.json  every scripted action and the real response it produced

Part 4 stops the control-center *process* (not a flag) and starts it again
with the same database. Part 5 resends an identical harvest event, then
force-terminates the watch process (taskkill /F, no graceful shutdown) and
relaunches it with its original command line to show the stored counts.

Usage: python tools/video/walkthrough/capture.py <repo_dir> <out_dir>
"""
from __future__ import annotations

import ctypes
import ctypes.wintypes as W
import json
import os
import re
import subprocess
import sys
import threading
import time
from pathlib import Path

import httpx
from PIL import Image
from playwright.sync_api import sync_playwright

REPO = Path(sys.argv[1]).resolve()
OUT = Path(sys.argv[2]).resolve()
WATCH, CC, CAM = "http://127.0.0.1:8711", "http://127.0.0.1:8710", "http://127.0.0.1:8712"

T0 = time.monotonic()
stop = threading.Event()
marks: list[dict] = []
cc_proc: subprocess.Popen | None = None


def now() -> float:
    return round(time.monotonic() - T0, 3)


def mark(name: str, **data) -> None:
    marks.append({"t": now(), "name": name, **data})
    print(f"{now():7.2f}  {name}", flush=True)


def secret(key: str) -> str:
    text = (REPO / ".demo" / "secrets.env").read_text(encoding="utf-8")
    return re.search(rf"^{key}=(.+)$", text, re.M).group(1).strip()


# ---------------------------------------------------------------- recorders
def watch_recorder() -> None:
    frames = OUT / "watch"
    frames.mkdir(parents=True, exist_ok=True)
    index, states = [], []
    headers = {"Authorization": f"Bearer {secret('ELMA_CAMERA_TOKEN')}"}
    last_state, n = 0.0, 0
    with httpx.Client(timeout=1.5) as c:
        while not stop.is_set():
            t = now()
            try:
                r = c.get(f"{WATCH}/debug/screenshot.png")
                if r.status_code == 200:
                    name = f"{n:05d}.png"
                    (frames / name).write_bytes(r.content)
                    index.append({"t": t, "file": name})
                    n += 1
                if t - last_state > 0.25:
                    s = c.get(f"{WATCH}/api/v1/watch/state", headers=headers).json()
                    states.append({"t": t, "up": True, "display": s["display"], "totals": s["totals"],
                                   "sync": s["sync"], "control_center": s["control_center"]["status"],
                                   "camera": s["camera"]["status"]})
                    last_state = t
            except (httpx.HTTPError, ValueError, KeyError):
                if t - last_state > 0.25:
                    states.append({"t": t, "up": False})
                    last_state = t
                time.sleep(0.1)
            time.sleep(0.02)
    (OUT / "watch.json").write_text(json.dumps(index), encoding="utf-8")
    (OUT / "watch_states.json").write_text(json.dumps(states, indent=1), encoding="utf-8")


u32, g32 = ctypes.windll.user32, ctypes.windll.gdi32
u32.SetProcessDPIAware()


class BIH(ctypes.Structure):
    _fields_ = [("biSize", W.DWORD), ("biWidth", W.LONG), ("biHeight", W.LONG), ("biPlanes", W.WORD),
                ("biBitCount", W.WORD), ("biCompression", W.DWORD), ("biSizeImage", W.DWORD),
                ("biXPelsPerMeter", W.LONG), ("biYPelsPerMeter", W.LONG), ("biClrUsed", W.DWORD),
                ("biClrImportant", W.DWORD)]


def find_window() -> int | None:
    found: list[int] = []

    @ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def cb(h, _):
        n = u32.GetWindowTextLengthW(h)
        if n and u32.IsWindowVisible(h):
            b = ctypes.create_unicode_buffer(n + 1)
            u32.GetWindowTextW(h, b, n + 1)
            if b.value.startswith("Elma Watch Simulator"):
                found.append(h)
        return True

    u32.EnumWindows(cb, 0)
    return found[0] if found else None


def grab_window(h: int) -> Image.Image | None:
    r = W.RECT()
    if not u32.GetWindowRect(h, ctypes.byref(r)):
        return None
    w, ht = r.right - r.left, r.bottom - r.top
    if w <= 0 or ht <= 0:
        return None
    hdc = u32.GetWindowDC(h)
    mdc = g32.CreateCompatibleDC(hdc)
    bmp = g32.CreateCompatibleBitmap(hdc, w, ht)
    g32.SelectObject(mdc, bmp)
    ok = u32.PrintWindow(h, mdc, 2)  # PW_RENDERFULLCONTENT: the window's own pixels only
    bi = BIH(biSize=ctypes.sizeof(BIH), biWidth=w, biHeight=-ht, biPlanes=1, biBitCount=32)
    buf = ctypes.create_string_buffer(w * ht * 4)
    g32.GetDIBits(mdc, bmp, 0, ht, buf, ctypes.byref(bi), 0)
    g32.DeleteObject(bmp)
    g32.DeleteDC(mdc)
    u32.ReleaseDC(h, hdc)
    if not ok:
        return None
    return Image.frombuffer("RGBA", (w, ht), buf, "raw", "BGRA", 0, 1).convert("RGB")


def window_recorder() -> None:
    d = OUT / "window"
    d.mkdir(parents=True, exist_ok=True)
    index, n = [], 0
    while not stop.is_set():
        t = now()
        h = find_window()
        img = grab_window(h) if h else None
        if img is not None:
            name = f"{n:05d}.png"
            img.save(d / name)
            index.append({"t": t, "file": name, "size": img.size})
            n += 1
        else:
            index.append({"t": t, "file": None})
        time.sleep(0.12)
    (OUT / "window.json").write_text(json.dumps(index), encoding="utf-8")


SELECTORS = {
    "dashboard": {"header": "header.top", "kpis": "section.kpis", "device": "article.device",
                  "events": "section:has([data-testid=events-table])", "banner": ".banner",
                  "requests": "section:has([data-testid=request-log])", "status": "[data-testid=server-status]"},
    "console": {"header": "header", "watch": "section:has(#screen)", "log": "section:has(#log)"},
}
RECTS_JS = """(sel) => { const out = {}; for (const [k, q] of Object.entries(sel)) {
  const el = document.querySelector(q); if (!el) continue; const r = el.getBoundingClientRect();
  out[k] = [r.left + scrollX, r.top + scrollY, r.width, r.height]; } return out; }"""


def browser_recorder() -> None:
    dirs = {k: OUT / k for k in ("dashboard", "console")}
    for d in dirs.values():
        d.mkdir(parents=True, exist_ok=True)
    index = {"dashboard": [], "console": []}
    with sync_playwright() as p:
        browser = p.chromium.launch(executable_path=os.environ.get("ELMA_VIDEO_CHROME") or None)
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
                try:
                    page.screenshot(path=str(dirs[key] / name), full_page=True)
                    rects = page.evaluate(RECTS_JS, SELECTORS[key])
                    index[key].append({"t": t, "file": name, "rects": rects})
                except Exception as exc:  # page busy while its server is down
                    index[key].append({"t": t, "file": None, "error": str(exc)[:120]})
            n += 1
        browser.close()
    (OUT / "browser.json").write_text(json.dumps(index), encoding="utf-8")


def probe_recorder() -> None:
    out = []
    with httpx.Client(timeout=1.0) as c:
        while not stop.is_set():
            t = now()
            try:
                r = c.get(CC + "/health", timeout=3.0)
                out.append({"t": t, "status": r.status_code})
            except httpx.ConnectError:
                out.append({"t": t, "status": None, "error": "connection refused"})
            except httpx.HTTPError as exc:
                out.append({"t": t, "status": None, "error": type(exc).__name__})
            time.sleep(0.5)
    (OUT / "probes.json").write_text(json.dumps(out), encoding="utf-8")


# ---------------------------------------------------------------- director
def post(c: httpx.Client, path: str, body: dict) -> dict:
    r = c.post(CAM + path, json=body)
    r.raise_for_status()
    return r.json()


def observe(c, name, ripeness, confidence, damage, variety):
    req = {"ripeness_score": ripeness, "detection_confidence": confidence, "damage_detected": damage,
           "variety": variety}
    res = post(c, "/api/manual/observe", req)
    mark(name, apple_id=res["apple_id"], decision=res["decision"], request=req)
    return res


def confirm(c, name, obs=None, resend=False):
    body = {"apple_id": obs["apple_id"], "decision_id": obs["decision"]["decision_id"], "resend_last": resend}
    res = post(c, "/api/manual/pick", body)
    mark(name, apple_id=obs["apple_id"], status=res["status"], response=res["response"])
    return res


def listener_pid(port: int) -> int | None:
    out = subprocess.run(["powershell", "-NoProfile", "-Command",
                          f"(Get-NetTCPConnection -State Listen -LocalPort {port} -ErrorAction SilentlyContinue"
                          " | Select-Object -First 1).OwningProcess"], capture_output=True, text=True).stdout.strip()
    return int(out) if out.isdigit() else None


def processes() -> list[dict]:
    rows = []
    for name, port in (("Watch simulator (C++ / LVGL)", 8711), ("Camera simulator (Python)", 8712),
                       ("Mock control center (FastAPI)", 8710)):
        pid = listener_pid(port)
        exe = subprocess.run(["powershell", "-NoProfile", "-Command", f"(Get-Process -Id {pid}).ProcessName"],
                             capture_output=True, text=True).stdout.strip() if pid else None
        rows.append({"name": name, "port": port, "pid": pid, "process": exe})
    return rows


def stop_control_center() -> int | None:
    pid = listener_pid(8710)
    if pid:
        subprocess.run(["taskkill", "/PID", str(pid), "/F"], capture_output=True)
    return pid


def start_control_center() -> int:
    global cc_proc
    env = dict(os.environ, ELMA_HUB_TOKEN=secret("ELMA_HUB_TOKEN"))
    py = REPO / ".venv" / "Scripts" / "python.exe"
    log = open(REPO / ".demo" / "logs" / "control-center.restart.log", "ab")
    cc_proc = subprocess.Popen([str(py), "-m", "elma_control_center", "--host", "127.0.0.1", "--port", "8710",
                                "--db", str(REPO / ".demo" / "control-center.db")], cwd=REPO, env=env,
                               stdout=log, stderr=subprocess.STDOUT,
                               creationflags=subprocess.CREATE_NO_WINDOW)
    return cc_proc.pid


def kill_watch() -> tuple[int | None, str | None]:
    pid = listener_pid(8711)
    if not pid:
        return None, None
    cmd = subprocess.run(["powershell", "-NoProfile", "-Command",
                          f"(Get-CimInstance Win32_Process -Filter 'ProcessId={pid}').CommandLine"],
                         capture_output=True, text=True).stdout.strip()
    subprocess.run(["taskkill", "/PID", str(pid), "/F"], capture_output=True)
    return pid, cmd


def start_watch(cmdline: str) -> int:
    env = dict(os.environ, ELMA_HUB_TOKEN=secret("ELMA_HUB_TOKEN"), ELMA_CAMERA_TOKEN=secret("ELMA_CAMERA_TOKEN"))
    log = open(REPO / ".demo" / "logs" / "watch.restart.log", "ab")
    proc = subprocess.Popen(cmdline, cwd=REPO, env=env, stdout=log, stderr=subprocess.STDOUT)
    return proc.pid


def watch_state(c: httpx.Client) -> dict:
    return c.get(CAM + "/api/status").json().get("watch_state") or {}


def direct() -> None:
    with httpx.Client(timeout=30) as c:
        mark("start", processes=processes())
        time.sleep(9)

        # Part 1 - live camera observations -> decisions from the watch
        mark("part1")
        a = observe(c, "p1_pick", 0.94, 0.97, False, "Gala")
        time.sleep(5)
        observe(c, "p1_skip_unripe", 0.52, 0.95, False, "Fuji")
        time.sleep(5)
        observe(c, "p1_skip_damaged", 0.93, 0.96, True, "Honeycrisp")
        time.sleep(5)

        # Part 2 - neither a detection nor a PICK counts; a confirmation does
        mark("part2", totals=watch_state(c).get("totals"))
        b = observe(c, "p2_pick", 0.95, 0.98, False, "Gala")
        time.sleep(5)
        mark("p2_before_confirm", totals=watch_state(c).get("totals"))
        confirm(c, "p2_confirm", b)
        time.sleep(4)
        d = observe(c, "p2_pick_b", 0.91, 0.97, False, "Honeycrisp")
        time.sleep(2.5)
        confirm(c, "p2_confirm_b", d)
        time.sleep(4)

        # Part 3 - control center receives the records (sync every 1.5 s)
        mark("part3")
        time.sleep(9)

        # Part 4 - stop the control-center process, keep harvesting, restart it
        mark("part4")
        pid = stop_control_center()
        mark("cc_stopped", pid=pid)
        time.sleep(5)
        for i, (r, conf, dmg, var) in enumerate([(0.96, 0.98, False, "Gala"), (0.90, 0.70, False, "Fuji"),
                                                 (0.92, 0.97, False, "Honeycrisp"), (0.95, 0.96, False, "Gala")]):
            o = observe(c, f"p4_observe_{i}", r, conf, dmg, var)
            time.sleep(2.5)
            if o["decision"]["decision"] == "PICK":
                confirm(c, f"p4_confirm_{i}", o)
                last = o
            time.sleep(2.5)
        mark("p4_queue", sync=watch_state(c).get("sync"), totals=watch_state(c).get("totals"))
        time.sleep(3)
        new_pid = start_control_center()
        mark("cc_started", pid=new_pid)
        deadline = time.monotonic() + 60
        while time.monotonic() < deadline:
            st = watch_state(c)
            if st.get("sync", {}).get("pending") == 0 and st.get("control_center", {}).get("status") == "connected":
                break
            time.sleep(0.25)
        mark("synced", sync=watch_state(c).get("sync"), totals=watch_state(c).get("totals"))
        time.sleep(8)

        # Part 5 - idempotency (identical event resent) and persistence (process restart)
        mark("part5", totals=watch_state(c).get("totals"))
        time.sleep(2)
        confirm(c, "p5_resend", last, resend=True)
        time.sleep(6)
        mark("p5_before_kill", totals=watch_state(c).get("totals"))
        pid, cmdline = kill_watch()
        mark("p5_killed", pid=pid)
        time.sleep(4)
        new_pid = start_watch(cmdline)
        mark("p5_relaunched", pid=new_pid)
        deadline = time.monotonic() + 30
        while time.monotonic() < deadline and not watch_state(c).get("totals"):
            time.sleep(0.25)
        mark("p5_back", totals=watch_state(c).get("totals"), sync=watch_state(c).get("sync"))
        time.sleep(8)
        mark("end", processes=processes())
        time.sleep(2)
        ex = c.get(CAM + "/api/events", params={"limit": 400}).json()["events"]
        (OUT / "exchanges.json").write_text(json.dumps(ex, indent=1), encoding="utf-8")


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    threads = [threading.Thread(target=f) for f in (watch_recorder, window_recorder, browser_recorder, probe_recorder)]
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
        if cc_proc is not None:
            print("control center restarted by this script: pid", cc_proc.pid)


if __name__ == "__main__":
    main()
