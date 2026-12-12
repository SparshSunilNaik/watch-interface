"""Prepare the website's images and fixtures from a real recording.

Everything comes from the software walkthrough capture
(tools/video/walkthrough/capture.py), i.e. from the running watch,
camera simulator and mock control center:

  public/images/screens/*.webp   actual LVGL frames of the watch (240x280, upscaled 3x)
  public/images/reliability/*    dashboard crops recorded during the outage test
  src/data/fixtures.json         recorded camera requests and the watch's real responses

Usage:
  python site/scripts/prepare_assets.py <capture_dir> [--posters <film_png> <walkthrough_png>]
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

from PIL import Image

SITE = Path(__file__).resolve().parents[1]
CAP = Path(sys.argv[1]).resolve()
IMG = SITE / "public" / "images"
DPR = 1.5

SHORT = {  # shared/policy/policy.cpp short reasons, as shown on the watch
    "DEMO_POLICY_PASSED": "Ripe and clean",
    "BELOW_RIPENESS_THRESHOLD": "Not ripe yet",
    "DAMAGE_DETECTED": "Damaged apple",
    "LOW_DETECTION_CONFIDENCE": "Unsure detection",
}


def frame_at(index: list[dict], t: float) -> dict:
    best = index[0]
    for f in index:
        if f.get("file") and f["t"] <= t:
            best = f
    return best


def save_webp(img: Image.Image, path: Path, quality: int = 88) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    img.save(path, "WEBP", quality=quality, method=6)
    print(f"{path.relative_to(SITE)}  {img.size[0]}x{img.size[1]}  {path.stat().st_size // 1024} KB")


def screens() -> None:
    watch = json.loads((CAP / "watch.json").read_text(encoding="utf-8"))
    states = json.loads((CAP / "watch_states.json").read_text(encoding="utf-8"))

    def when(pred, after=0.0):
        # middle of the first run of matching states that lasts at least 0.5 s
        run = None
        for s in states:
            ok = s["t"] >= after and s.get("up", True) and pred(s)
            if ok and run is None:
                run = s["t"]
            elif not ok and run is not None:
                if s["t"] - run >= 0.5:
                    return (run + s["t"]) / 2
                run = None
        if run is not None:
            return run + 0.3
        raise SystemExit("state not found")

    picks = {
        "ready": when(lambda s: s["display"]["screen"] == "READY", 5),
        "pick": when(lambda s: s["display"]["screen"] == "PICK", 18),
        "skip-unripe": when(lambda s: s["display"]["screen"] == "SKIP", 23),
        "skip-damaged": when(lambda s: s["display"]["screen"] == "SKIP", 29),
        "confirmed": when(lambda s: s["display"]["screen"] == "PICK_CONFIRMED", 40),
        "synced-2": when(lambda s: s["display"]["screen"] == "READY" and s["totals"]["today"] == 2
                         and s["control_center"] == "connected", 50),
        "offline-0": when(lambda s: s["control_center"] == "offline" and s["display"]["screen"] == "READY", 60),
        "offline-pick": when(lambda s: s["control_center"] == "offline" and s["display"]["screen"] == "PICK", 60),
        "offline-3": when(lambda s: s["control_center"] == "offline" and s["sync"]["pending"] == 3
                          and s["display"]["screen"] == "READY", 85),
        "synced-5": when(lambda s: s["control_center"] == "connected" and s["totals"]["today"] == 5
                         and s["sync"]["pending"] == 0, 100),
    }
    for name, t in picks.items():
        f = frame_at(watch, t)
        img = Image.open(CAP / "watch" / f["file"]).convert("RGB").resize((720, 840), Image.LANCZOS)
        save_webp(img, IMG / "screens" / f"{name}.webp", 90)


def reliability() -> None:
    browser = json.loads((CAP / "browser.json").read_text(encoding="utf-8"))
    marks = {m["name"]: m for m in json.loads((CAP / "marks.json").read_text(encoding="utf-8"))}
    shots = {"dash-normal": marks["part4"]["t"] - 1, "dash-down": marks["p4_queue"]["t"],
             "dash-back": marks["cc_started"]["t"] + 5,
             "dash-restored": marks["synced"]["t"] + 6}
    for name, t in shots.items():
        f = frame_at(browser["dashboard"], t)
        r = f["rects"]
        bottom = r["kpis"][1] + r["kpis"][3] + 12
        img = Image.open(CAP / "dashboard" / f["file"]).convert("RGB")
        img = img.crop((int(20 * DPR), 0, int(830 * DPR), int(bottom * DPR)))
        save_webp(img, IMG / "reliability" / f"{name}.webp", 86)


def fixtures() -> None:
    ex = json.loads((CAP / "exchanges.json").read_text(encoding="utf-8"))
    det = [e for e in ex if e.get("kind") == "detection"]
    hv = [e for e in ex if e.get("kind") == "harvest"]
    first = next(e for e in hv if e["status"] == 201)
    dup = next(e for e in hv if e["response"].get("status") == "duplicate")
    data = {
        "source": "Recorded from the running desktop software (watch simulator + camera simulator), "
                  "software walkthrough capture.",
        "observations": [{"request": e["request"], "status": e["status"], "response": e["response"],
                          "short_reason": SHORT[e["response"]["reason_code"]]} for e in det],
        "harvest": {"request": first["request"], "status": first["status"], "response": first["response"]},
        "duplicate": {"request": dup["request"], "status": dup["status"], "response": dup["response"]},
    }
    out = SITE / "src" / "data" / "fixtures.json"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(data, indent=1), encoding="utf-8")
    print(f"{out.relative_to(SITE)}  {len(det)} observations")


def posters(film_png: Path, walk_png: Path) -> None:
    film = Image.open(film_png).convert("RGB")
    save_webp(film.resize((1280, 720), Image.LANCZOS), IMG / "poster-film.webp", 84)
    save_webp(Image.open(walk_png).convert("RGB").resize((1280, 720), Image.LANCZOS), IMG / "poster-walkthrough.webp", 84)
    og = film.crop((0, 37, 1920, 1043)).resize((1200, 630), Image.LANCZOS)  # 1.905:1
    og.save(SITE / "public" / "og.png", optimize=True)
    print("public/og.png", (SITE / "public" / "og.png").stat().st_size // 1024, "KB")


if __name__ == "__main__":
    screens()
    reliability()
    fixtures()
    if "--posters" in sys.argv:
        i = sys.argv.index("--posters")
        posters(Path(sys.argv[i + 1]), Path(sys.argv[i + 2]))
