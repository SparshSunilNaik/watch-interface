"""Render the software walkthrough (each frame a pure function of time).

  python render.py data                         # bundle the capture into compose/data.js
  python render.py stills out_dir t1 t2 ...     # PNG stills for review
  python render.py video out.mp4 [fps]          # full render, H.264 (video only)

Inputs (git-ignored): tools/video/.work/walkthrough/capture  (capture.py output,
plus github/*.png page screenshots and firmware-build.log from
scripts/build-firmware.ps1 -All).
"""
from __future__ import annotations

import json
import os
import re
import subprocess
import sys
import time
from datetime import datetime
from pathlib import Path

from playwright.sync_api import sync_playwright

HERE = Path(__file__).resolve().parent
COMPOSE = HERE / "compose"
CAPTURE = HERE.parent / ".work" / "walkthrough" / "capture"
CHROME = os.environ.get("ELMA_VIDEO_CHROME")  # optional: a specific Chromium build
DURATION = 152.0


def iso(s: str) -> float:
    return datetime.fromisoformat(s.replace("Z", "+00:00")).timestamp()


def firmware_summary() -> list[dict]:
    """Per-environment result lines, exactly as PlatformIO printed them."""
    text = (CAPTURE / "firmware-build.log").read_text(encoding="utf-8", errors="replace")
    out, ram, flash = [], None, None
    for line in text.splitlines():
        if line.startswith("RAM:"):
            ram = line.strip()
        elif line.startswith("Flash:"):
            flash = line.strip()
        m = re.match(r"^(waveshare_\S+)\s+(SUCCESS|FAILED)\s+(\S+)", line)
        if m:
            out.append({"env": m.group(1), "status": m.group(2), "duration": m.group(3), "ram": ram, "flash": flash})
    return out


def write_data() -> None:
    cap = CAPTURE
    marks = json.loads((cap / "marks.json").read_text(encoding="utf-8"))
    states = json.loads((cap / "watch_states.json").read_text(encoding="utf-8"))
    states = [{"t": s["t"], "up": s.get("up", True),
               **({"screen": s["display"]["screen"], "today": s["totals"]["today"],
                   "session": s["totals"]["session"], "lifetime": s["totals"]["lifetime"],
                   "pending": s["sync"]["pending"], "cc": s["control_center"], "camera": s["camera"]}
                  if s.get("up", True) else {})} for s in states]
    # Exchange log times are wall-clock; anchor them on the first observation mark.
    ex = json.loads((cap / "exchanges.json").read_text(encoding="utf-8"))
    ex = [e for e in ex if e.get("kind") in ("detection", "harvest")]
    first = next(m for m in marks if m["name"] == "p1_pick")
    offset = first["t"] - iso(ex[0]["at"])
    ex = [{"t": round(iso(e["at"]) + offset, 3), "kind": e["kind"], "method": e["method"], "path": e["path"],
           "status": e["status"], "note": e.get("note", ""), "request": e["request"], "response": e["response"]}
          for e in ex]
    data = {
        "WINDOW": json.loads((cap / "window.json").read_text(encoding="utf-8")),
        "BROWSER": json.loads((cap / "browser.json").read_text(encoding="utf-8")),
        "PROBES": json.loads((cap / "probes.json").read_text(encoding="utf-8")),
        "STATES": states, "MARKS": marks, "EX": ex, "FIRMWARE": firmware_summary(),
    }
    js = "".join(f"const {k} = {json.dumps(v)};\n" for k, v in data.items())
    (COMPOSE / "data.js").write_text(js, encoding="utf-8")
    print("data.js", len(js) // 1024, "KB;", len(ex), "exchanges;", len(data["FIRMWARE"]), "firmware builds")


def open_page(p):
    browser = p.chromium.launch(executable_path=CHROME or None,
                                args=["--allow-file-access-from-files", "--force-color-profile=srgb"])
    page = browser.new_page(viewport={"width": 1920, "height": 1080}, device_scale_factor=1)
    page.goto((COMPOSE / "index.html").as_uri())
    page.evaluate("setup()")
    return browser, page


def stills(out: Path, times: list[float]) -> None:
    out.mkdir(parents=True, exist_ok=True)
    with sync_playwright() as p:
        browser, page = open_page(p)
        for t in times:
            page.evaluate(f"renderAt({t})")
            page.screenshot(path=str(out / f"t{t:07.2f}.png"))
        browser.close()


def video(out: Path, fps: int) -> None:
    frames = int(round(DURATION * fps))
    cmd = ["ffmpeg", "-y", "-loglevel", "error", "-f", "image2pipe", "-framerate", str(fps), "-c:v", "png", "-i", "-",
           "-c:v", "libx264", "-preset", "slow", "-crf", "16", "-pix_fmt", "yuv420p", "-profile:v", "high",
           "-color_primaries", "bt709", "-color_trc", "bt709", "-colorspace", "bt709", "-r", str(fps), str(out)]
    ff = subprocess.Popen(cmd, stdin=subprocess.PIPE)
    start = time.time()
    with sync_playwright() as p:
        browser, page = open_page(p)
        for i in range(frames):
            page.evaluate(f"renderAt({i / fps})")
            ff.stdin.write(page.screenshot(type="png"))
            if i % (fps * 10) == 0:
                el = time.time() - start
                print(f"frame {i}/{frames}  {el:6.1f}s  eta {el / max(i, 1) * (frames - i):6.0f}s", flush=True)
        browser.close()
    ff.stdin.close()
    if ff.wait() != 0:
        raise SystemExit("ffmpeg failed")
    print("done", out, f"{time.time() - start:.0f}s")


if __name__ == "__main__":
    mode = sys.argv[1]
    if mode == "data":
        write_data()
    elif mode == "stills":
        stills(Path(sys.argv[2]), [float(x) for x in sys.argv[3:]])
    elif mode == "video":
        video(Path(sys.argv[2]), int(sys.argv[3]) if len(sys.argv) > 3 else 30)
