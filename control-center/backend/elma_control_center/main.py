"""Command line entry point: `elma-control-center` / `python -m elma_control_center`."""
from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path

import uvicorn

from .app import create_app

ROOT = Path(__file__).resolve().parents[3]


def main(argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description="Mock Elma control center (reference receiver; not production)")
    p.add_argument("--host", default="127.0.0.1", help="bind address (default loopback; 0.0.0.0 = LAN mode)")
    p.add_argument("--port", type=int, default=8710)
    p.add_argument("--db", default=str(ROOT / ".demo" / "control-center.db"), help="SQLite database path")
    p.add_argument("--frontend", default=str(ROOT / "control-center" / "frontend" / "dist"))
    p.add_argument("--allow-no-auth", action="store_true",
                   help="accept watch requests without a bearer token (local experiments only)")
    args = p.parse_args(argv)

    token = os.environ.get("ELMA_HUB_TOKEN") or None
    if token is None and not args.allow_no_auth:
        print("ERROR: set ELMA_HUB_TOKEN (bearer token expected from watches) or pass --allow-no-auth",
              file=sys.stderr)
        return 2
    if token is None:
        print("WARNING: authentication disabled (--allow-no-auth)", file=sys.stderr)
    app = create_app(Path(args.db), token, Path(args.frontend))
    print(f"[control-center] http://{args.host}:{args.port}  db={args.db}  auth={'bearer' if token else 'OFF'}",
          flush=True)
    uvicorn.run(app, host=args.host, port=args.port, log_level="warning", access_log=False)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
