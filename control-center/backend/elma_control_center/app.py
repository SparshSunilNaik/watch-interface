"""FastAPI application of the mock control center."""
from __future__ import annotations

import hmac
import ipaddress
import time
from contextlib import asynccontextmanager
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Optional

from fastapi import FastAPI, Request
from fastapi.exceptions import RequestValidationError
from fastapi.responses import FileResponse, HTMLResponse, JSONResponse
from fastapi.staticfiles import StaticFiles
from pydantic import ValidationError
from starlette.exceptions import HTTPException as StarletteHTTPException

from . import __version__
from .db import Database, utcnow
from .models import BatchEnvelope, DeviceHeartbeat, HarvestRecord

SCHEMA_VERSION = "1.0"
MAX_BODY_BYTES = 512 * 1024
LOGGED_PREFIXES = ("/api/v1/harvest/batches", "/api/v1/devices/heartbeat", "/admin/")


def error(status: int, code: str, message: str, field: str | None = None) -> JSONResponse:
    body: dict[str, Any] = {"schema_version": SCHEMA_VERSION, "error": {"code": code, "message": message}}
    if field:
        body["error"]["field"] = field
    return JSONResponse(status_code=status, content=body)


def _is_loopback(host: str | None) -> bool:
    try:
        return host is not None and ipaddress.ip_address(host).is_loopback
    except ValueError:
        return host == "testclient"


def create_app(db_path: Path, token: Optional[str], frontend_dist: Optional[Path] = None) -> FastAPI:
    db = Database(db_path)

    @asynccontextmanager
    async def lifespan(_app: FastAPI):
        yield
        db.close()

    app = FastAPI(title="Elma mock control center", version=__version__, lifespan=lifespan,
                  description="Reference receiver for the Elma harvesting watch. NOT the production control center.")
    app.state.db = db
    app.state.outage = {"enabled": False, "since": None}
    app.state.started_at = utcnow()

    # ------------------------------------------------------------ middleware
    @app.middleware("http")
    async def guard_and_log(request: Request, call_next):
        start = time.perf_counter()
        path = request.url.path
        client = request.client.host if request.client else "?"
        length = request.headers.get("content-length")
        if length and length.isdigit() and int(length) > MAX_BODY_BYTES:
            response = error(413, "PAYLOAD_TOO_LARGE", "Request body too large")
        elif app.state.outage["enabled"] and path.startswith(("/api/v1/harvest/batches", "/api/v1/devices/heartbeat")):
            # Demo switch: behave like an unavailable control center.
            request.state.summary = "simulated outage: request refused"
            response = error(503, "SIMULATED_OUTAGE", "Control center unavailable (demo outage switch is ON)")
        else:
            response = await call_next(request)
        if path.startswith(LOGGED_PREFIXES):
            db.log_request(request.method, path, response.status_code, getattr(request.state, "device_id", None)
                           or request.headers.get("x-elma-device-id"), client, (time.perf_counter() - start) * 1000,
                           getattr(request.state, "summary", ""))
        response.headers["Cache-Control"] = "no-store"
        return response

    @app.exception_handler(RequestValidationError)
    async def _validation(_: Request, exc: RequestValidationError):
        first = exc.errors()[0] if exc.errors() else {}
        field = ".".join(str(p) for p in first.get("loc", []) if p != "body")
        return error(422, "VALIDATION_FAILED", first.get("msg", "invalid request"), field or None)

    @app.exception_handler(StarletteHTTPException)
    async def _http(_: Request, exc: StarletteHTTPException):
        codes = {404: "NOT_FOUND", 405: "METHOD_NOT_ALLOWED"}
        return error(exc.status_code, codes.get(exc.status_code, "HTTP_ERROR"), str(exc.detail))

    def authorized(request: Request) -> bool:
        if token is None:
            return True
        header = request.headers.get("authorization", "")
        return header.startswith("Bearer ") and hmac.compare_digest(header[7:], token)

    async def json_body(request: Request) -> Any:
        raw = await request.body()
        if not raw:
            raise ValueError("empty body")
        import json

        return json.loads(raw)

    # ------------------------------------------------------------ watch-facing API
    @app.get("/health")
    def health():
        return {"schema_version": SCHEMA_VERSION, "status": "ok", "service": "elma-control-center-mock",
                "version": __version__, "time": utcnow(), "auth_required": token is not None,
                "outage_simulation": app.state.outage["enabled"]}

    @app.post("/api/v1/harvest/batches")
    async def receive_batch(request: Request):
        if not authorized(request):
            request.state.summary = "rejected: missing/invalid bearer token"
            return error(401, "UNAUTHORIZED", "Missing or invalid bearer token")
        try:
            payload = await json_body(request)
        except ValueError:
            return error(400, "MALFORMED_JSON", "Body is not valid JSON")
        try:
            env = BatchEnvelope.model_validate(payload)
        except ValidationError as exc:
            first = exc.errors()[0]
            return error(422, "VALIDATION_FAILED", first["msg"], ".".join(str(p) for p in first["loc"]))
        request.state.device_id = env.device_id
        if env.record_count != len(env.records):
            return error(422, "VALIDATION_FAILED", "record_count does not match records", "record_count")
        valid: list[dict] = []
        rejected: list[dict] = []
        for raw in env.records:
            rid = raw.get("record_id") if isinstance(raw, dict) else None
            try:
                rec = HarvestRecord.model_validate(raw)
                data = rec.model_dump()
                data["attributes"] = rec.attributes.model_dump(exclude_none=True)
                valid.append(data)
            except ValidationError as exc:
                first = exc.errors()[0]
                rejected.append({"record_id": rid if isinstance(rid, str) else None, "code": "VALIDATION_FAILED",
                                 "message": f"{'.'.join(str(p) for p in first['loc'])}: {first['msg']}"})
        client = request.client.host if request.client else "?"
        result = db.ingest_batch(env.device_id, env.batch_id, valid, rejected, client)
        request.state.summary = (f"batch {env.batch_id}: {len(env.records)} records -> {len(result['accepted'])} new, "
                                 f"{len(result['duplicates'])} duplicate, {len(rejected)} rejected")
        return {"schema_version": SCHEMA_VERSION, "batch_id": env.batch_id, "received_at": utcnow(),
                "accepted": result["accepted"], "duplicates": result["duplicates"], "rejected": rejected}

    @app.post("/api/v1/devices/heartbeat")
    async def device_heartbeat(request: Request):
        if not authorized(request):
            request.state.summary = "rejected: missing/invalid bearer token"
            return error(401, "UNAUTHORIZED", "Missing or invalid bearer token")
        try:
            payload = await json_body(request)
        except ValueError:
            return error(400, "MALFORMED_JSON", "Body is not valid JSON")
        try:
            hb = DeviceHeartbeat.model_validate(payload)
        except ValidationError as exc:  # NB: subclass of ValueError, so handled separately
            first = exc.errors()[0]
            return error(422, "VALIDATION_FAILED", first["msg"], ".".join(str(p) for p in first["loc"]))
        request.state.device_id = hb.device_id
        client = request.client.host if request.client else "?"
        db.record_heartbeat(hb.device_id, payload, client)
        request.state.summary = (f"camera {hb.camera.status}, pending {hb.sync.get('pending', '?')}, "
                                 f"today {hb.totals.get('today', '?')}")
        return {"schema_version": SCHEMA_VERSION, "status": "ok", "server_time": utcnow()}

    # ------------------------------------------------------------ dashboard / query API
    @app.get("/api/v1/harvest/events")
    def events(limit: int = 100, device_id: Optional[str] = None, after_id: Optional[int] = None):
        limit = max(1, min(limit, 1000))
        return {"schema_version": SCHEMA_VERSION, "events": db.events(limit, device_id, after_id)}

    @app.get("/api/v1/harvest/summary")
    def summary(day: Optional[str] = None):
        today = day or datetime.now(timezone.utc).strftime("%Y-%m-%d")
        return {"schema_version": SCHEMA_VERSION, "generated_at": utcnow(), **db.summary(today)}

    @app.get("/api/v1/devices")
    def devices():
        return {"schema_version": SCHEMA_VERSION, "server_time": utcnow(), "devices": db.devices()}

    @app.get("/api/v1/requests")
    def requests_log(limit: int = 50, after_id: Optional[int] = None):
        return {"schema_version": SCHEMA_VERSION, "requests": db.requests(max(1, min(limit, 500)), after_id)}

    # ------------------------------------------------------------ demo controls (loopback only)
    @app.get("/admin/outage")
    def get_outage():
        return app.state.outage

    @app.post("/admin/outage")
    async def set_outage(request: Request):
        if not _is_loopback(request.client.host if request.client else None):
            return error(403, "FORBIDDEN", "Demo controls are only available from this machine")
        try:
            body = await json_body(request)
            enabled = bool(body["enabled"])
        except (ValueError, KeyError, TypeError):
            return error(422, "VALIDATION_FAILED", "Expected {\"enabled\": true|false}", "enabled")
        app.state.outage = {"enabled": enabled, "since": utcnow() if enabled else None}
        request.state.summary = f"outage simulation {'ON' if enabled else 'OFF'}"
        return app.state.outage

    # ------------------------------------------------------------ dashboard static files
    if frontend_dist and (frontend_dist / "index.html").exists():
        app.mount("/assets", StaticFiles(directory=frontend_dist / "assets"), name="assets")

        @app.get("/", include_in_schema=False)
        def index():
            return FileResponse(frontend_dist / "index.html")
    else:
        @app.get("/", include_in_schema=False)
        def index_missing():
            return HTMLResponse("<h1>Elma mock control center</h1><p>Dashboard not built. Run "
                                "<code>npm run build</code> in control-center/frontend.</p>")

    return app
