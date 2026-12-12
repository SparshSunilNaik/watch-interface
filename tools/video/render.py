"""Render the composition frame by frame (each frame a pure function of time).

  python render.py upscale                      # watch frames 240x280 -> 960x1120 (Lanczos)
  python render.py data                         # write compose/data.js from the capture
  python render.py stills out_dir t1 t2 ...     # PNG stills for review
  python render.py video out.mp4 [fps]          # full render, H.264 (video only)
"""
from __future__ import annotations

import json
import os
import subprocess
import sys
import time
from pathlib import Path

from playwright.sync_api import sync_playwright

HERE = Path(__file__).resolve().parent
COMPOSE = HERE / "compose"
CAPTURE = HERE / ".work" / "capture"
CHROME = os.environ.get("ELMA_VIDEO_CHROME")  # optional: a specific Chromium build
DURATION = 110.0


def upscale() -> None:
    from PIL import Image
    src, dst = CAPTURE / "watch", CAPTURE / "watch4x"
    dst.mkdir(exist_ok=True)
    for f in sorted(src.glob("*.png")):
        Image.open(f).convert("RGB").resize((960, 1120), Image.LANCZOS).save(dst / f.name)
    print("upscaled", len(list(dst.glob("*.png"))), "frames")


def write_data() -> None:
    watch = json.loads((CAPTURE / "watch.json").read_text(encoding="utf-8"))
    browser = json.loads((CAPTURE / "browser.json").read_text(encoding="utf-8"))
    states = json.loads((CAPTURE / "watch_states.json").read_text(encoding="utf-8"))
    marks = json.loads((CAPTURE / "marks.json").read_text(encoding="utf-8"))
    states = [{"t": s["t"], "totals": s["totals"], "sync": {"pending": s["sync"]["pending"]}} for s in states]
    js = (f"const WATCH = {json.dumps(watch)};\nconst BROWSER = {json.dumps(browser)};\n"
          f"const STATES = {json.dumps(states)};\nconst MARKS = {json.dumps(marks)};\n")
    (COMPOSE / "data.js").write_text(js, encoding="utf-8")
    print("data.js", len(js) // 1024, "KB")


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
           "-c:v", "libx264", "-preset", "slow", "-crf", "14", "-pix_fmt", "yuv420p", "-profile:v", "high",
           "-color_primaries", "bt709", "-color_trc", "bt709", "-colorspace", "bt709", "-r", str(fps), str(out)]
    ff = subprocess.Popen(cmd, stdin=subprocess.PIPE)
    start = time.time()
    with sync_playwright() as p:
        browser, page = open_page(p)
        for i in range(frames):
            page.evaluate(f"renderAt({i / fps})")
            ff.stdin.write(page.screenshot(type="png"))
            if i % (fps * 5) == 0:
                el = time.time() - start
                print(f"frame {i}/{frames}  {el:6.1f}s  eta {el / max(i, 1) * (frames - i):6.0f}s", flush=True)
        browser.close()
    ff.stdin.close()
    if ff.wait() != 0:
        raise SystemExit("ffmpeg failed")
    print("done", out, f"{time.time() - start:.0f}s")


if __name__ == "__main__":
    mode = sys.argv[1]
    if mode == "upscale":
        upscale()
    elif mode == "data":
        write_data()
    elif mode == "stills":
        stills(Path(sys.argv[2]), [float(x) for x in sys.argv[3:]])
    elif mode == "video":
        video(Path(sys.argv[2]), int(sys.argv[3]) if len(sys.argv) > 3 else 30)
