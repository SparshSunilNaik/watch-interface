"""Command line entry point: ``elma-camera`` (or ``python -m elma_camera_sim``).

Examples::

    elma-camera list
    elma-camera scenario demo --seed 42
    elma-camera auto --seed 7 --duration 60
    elma-camera observe --ripeness 0.93 --confidence 0.97 --no-damage --pick
    elma-camera console --port 8712

The bearer token for the watch is read from the ELMA_CAMERA_TOKEN environment
variable (never from a command line flag, so it does not appear in process
listings or shell history).
"""
from __future__ import annotations

import argparse
import json
import os
import sys
import threading
import time
from typing import Optional

from .client import Exchange, WatchClient
from .scenarios import SCENARIOS, Apple, Camera, ScenarioResult, Stopped, run_auto, run_scenario

DEFAULT_WATCH = "http://127.0.0.1:8711"
DEFAULT_HUB = "http://127.0.0.1:8710"


def _print_exchange(ex: Exchange) -> None:
    if ex.kind == "heartbeat" and ex.status == 200:
        return
    status = ex.status if ex.status is not None else "ERR"
    summary = ""
    r = ex.response
    if isinstance(r, dict):
        if "decision" in r and "decision_id" in r:
            summary = f"{r['decision']} {r.get('reason_code', '')} ({r.get('decision_id')})"
        elif "status" in r and "counted" in r:
            summary = f"{r['status']} counted={r['counted']} today={r.get('totals', {}).get('today')}"
        elif "error" in r and isinstance(r["error"], dict):
            summary = f"{r['error'].get('code')}: {r['error'].get('message')}"
    elif ex.error:
        summary = ex.error
    note = f"  [{ex.note}]" if ex.note else ""
    print(f"{ex.at[11:23]} {ex.method:4} {ex.path:34} {status!s:>3} {ex.ms:6.1f} ms  {summary}{note}",
          file=sys.stderr, flush=True)


def _common(p: argparse.ArgumentParser) -> None:
    p.add_argument("--watch-url", default=os.environ.get("ELMA_WATCH_URL", DEFAULT_WATCH))
    p.add_argument("--hub-url", default=os.environ.get("ELMA_HUB_URL", DEFAULT_HUB),
                   help="mock control center (used only for the simulated outage switch)")
    p.add_argument("--camera-id", default="camera-001")
    p.add_argument("--quiet", action="store_true", help="do not print every exchange")


def _make_camera(args, speed: float = 1.0) -> Camera:
    client = WatchClient(args.watch_url, camera_id=args.camera_id, token=os.environ.get("ELMA_CAMERA_TOKEN"),
                         on_exchange=None if args.quiet else _print_exchange)
    return Camera(client, hub_admin_url=args.hub_url, speed=speed, log=lambda m: print(f"  · {m}", file=sys.stderr, flush=True))


def _wait_for_watch(cam: Camera, timeout_s: float) -> bool:
    deadline = time.time() + timeout_s
    while time.time() < deadline:
        if cam.client.health().status == 200:
            return True
        time.sleep(0.5)
    return False


def cmd_list(args) -> int:
    for name, (_, desc) in SCENARIOS.items():
        print(f"{name:26} {desc}")
    return 0


def _finish(cam: Camera, res: ScenarioResult, as_json: bool) -> int:
    cam.shutdown()
    summary = cam.client.summary()
    if as_json:
        print(json.dumps({"result": res.as_dict(), "watch_summary": summary.response}, indent=2))
    else:
        print("\nResult:", json.dumps(res.as_dict(), indent=2))
        if isinstance(summary.response, dict):
            print("Watch totals:", json.dumps(summary.response.get("totals"), indent=2))
    return 1 if res.errors else 0


def cmd_scenario(args) -> int:
    if args.name not in SCENARIOS:
        print(f"unknown scenario '{args.name}'. Use 'elma-camera list'.", file=sys.stderr)
        return 2
    cam = _make_camera(args, args.speed)
    if not _wait_for_watch(cam, args.wait):
        print(f"watch not reachable at {args.watch_url}", file=sys.stderr)
        return 3
    cam.start_heartbeats()
    res = run_scenario(cam, args.name, args.seed)
    return _finish(cam, res, args.json)


def cmd_auto(args) -> int:
    cam = _make_camera(args)
    if not _wait_for_watch(cam, args.wait):
        print(f"watch not reachable at {args.watch_url}", file=sys.stderr)
        return 3
    cam.start_heartbeats()
    if args.duration:
        threading.Timer(args.duration, cam.stop_event.set).start()
    try:
        res = run_auto(cam, args.seed)
    except KeyboardInterrupt:
        cam.stop_event.set()
        res = ScenarioResult("auto", args.seed)
    return _finish(cam, res, args.json)


def cmd_observe(args) -> int:
    cam = _make_camera(args)
    res = ScenarioResult("manual", 0)
    apple = Apple(args.apple_id or cam.next_apple_id(), args.ripeness, args.confidence, args.damage,
                  args.variety)
    try:
        decision = cam.observe(apple, res, track_s=0.0)
    except Stopped:
        decision = None
    if decision is None:
        return 1
    if args.pick:
        cam.report_pick(apple.apple_id, decision["decision_id"], res, "manual pick")
    return 0


def cmd_console(args) -> int:
    import uvicorn

    from .console import Console, create_app

    if args.host not in ("127.0.0.1", "localhost", "::1") and not args.lan:
        print("Refusing to listen on a non-loopback address without --lan.", file=sys.stderr)
        return 2
    console = Console(args.watch_url, args.hub_url, args.camera_id, os.environ.get("ELMA_CAMERA_TOKEN"))
    app = create_app(console)
    if args.auto:
        console.start_auto(args.seed)
    uvicorn.run(app, host=args.host, port=args.port, log_level="warning")
    return 0


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(prog="elma-camera", description="Elma head-mounted camera simulator")
    sub = p.add_subparsers(dest="cmd", required=True)

    s = sub.add_parser("list", help="list scenarios")
    s.set_defaults(fn=cmd_list)

    s = sub.add_parser("scenario", help="run one scenario and print the result")
    s.add_argument("name")
    s.add_argument("--seed", type=int, default=42)
    s.add_argument("--speed", type=float, default=1.0, help="delay multiplier (<1 = faster)")
    s.add_argument("--wait", type=float, default=10.0, help="seconds to wait for the watch")
    s.add_argument("--json", action="store_true")
    _common(s)
    s.set_defaults(fn=cmd_scenario)

    s = sub.add_parser("auto", help="continuous automatic harvesting")
    s.add_argument("--seed", type=int, default=7)
    s.add_argument("--duration", type=float, default=0, help="seconds (0 = until Ctrl+C)")
    s.add_argument("--wait", type=float, default=10.0)
    s.add_argument("--json", action="store_true")
    _common(s)
    s.set_defaults(fn=cmd_auto)

    s = sub.add_parser("observe", help="send one detection (manual mode)")
    s.add_argument("--apple-id")
    s.add_argument("--ripeness", type=float)
    s.add_argument("--confidence", type=float)
    dmg = s.add_mutually_exclusive_group()
    dmg.add_argument("--damage", dest="damage", action="store_true", default=None)
    dmg.add_argument("--no-damage", dest="damage", action="store_false")
    s.add_argument("--variety", default="unknown")
    s.add_argument("--pick", action="store_true", help="also report the apple as picked")
    _common(s)
    s.set_defaults(fn=cmd_observe)

    s = sub.add_parser("console", help="browser operator console")
    s.add_argument("--host", default="127.0.0.1")
    s.add_argument("--port", type=int, default=8712)
    s.add_argument("--lan", action="store_true", help="allow a non-loopback --host")
    s.add_argument("--auto", action="store_true", help="start in automatic mode")
    s.add_argument("--seed", type=int, default=7)
    _common(s)
    s.set_defaults(fn=cmd_console)
    return p


def main(argv: Optional[list] = None) -> int:
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8", errors="replace")
    args = build_parser().parse_args(argv)
    return args.fn(args)


if __name__ == "__main__":
    sys.exit(main())
