"""Pydantic models for the watch -> control-center contract (schema 1.x).

Validation is strict (unknown top-level fields are rejected, types are not
coerced) so integration bugs surface immediately. See docs/PROTOCOL.md.
"""
from __future__ import annotations

import re
from datetime import datetime
from typing import Literal, Optional

from pydantic import BaseModel, ConfigDict, Field, field_validator

ID_PATTERN = r"^[A-Za-z0-9._:-]{1,64}$"
_DAY = re.compile(r"^\d{4}-\d{2}-\d{2}$")


class Strict(BaseModel):
    model_config = ConfigDict(extra="forbid", strict=True)


def _schema_ok(v: str) -> str:
    if not v.startswith("1.") or len(v) > 8:
        raise ValueError("unsupported schema_version; expected 1.x")
    return v


def _timestamp(v: str) -> str:
    try:
        datetime.fromisoformat(v.replace("Z", "+00:00").replace("z", "+00:00"))
    except ValueError as exc:  # pragma: no cover - message passthrough
        raise ValueError("must be an RFC 3339 timestamp") from exc
    if not (v.endswith("Z") or v.endswith("z") or re.search(r"[+-]\d{2}:\d{2}$", v)):
        raise ValueError("timestamp must include a timezone")
    return v


class Attributes(BaseModel):
    # Attributes are forward compatible: unknown keys are kept, known keys typed.
    model_config = ConfigDict(extra="allow", strict=True)
    ripeness_score: Optional[float] = Field(default=None, ge=0, le=1)
    detection_confidence: Optional[float] = Field(default=None, ge=0, le=1)
    damage_detected: Optional[bool] = None
    variety: Optional[str] = Field(default=None, max_length=32)


class HarvestRecord(Strict):
    record_id: str = Field(pattern=ID_PATTERN)
    harvest_event_id: str = Field(pattern=ID_PATTERN)
    camera_id: str = Field(pattern=ID_PATTERN)
    apple_id: str = Field(pattern=ID_PATTERN)
    decision_id: Optional[str] = Field(default=None, pattern=ID_PATTERN)
    decision: Literal["PICK", "SKIP", "UNKNOWN"]
    decision_reason_code: Optional[str] = Field(default=None, max_length=64)
    policy_deviation: bool
    policy_version: str = Field(max_length=32)
    occurred_at: str
    received_at: str
    watch_clock_valid: bool
    confirmation_confidence: float = Field(ge=0, le=1)
    session_id: str = Field(max_length=64)
    reporting_day: str
    attributes: Attributes = Field(default_factory=Attributes)

    _ts1 = field_validator("occurred_at", "received_at")(staticmethod(_timestamp))

    @field_validator("reporting_day")
    @staticmethod
    def _day(v: str) -> str:
        if not _DAY.match(v):
            raise ValueError("reporting_day must be YYYY-MM-DD")
        return v


class BatchEnvelope(BaseModel):
    """Envelope is validated strictly; records are validated one by one so a
    single bad record is rejected without blocking the rest of the batch."""

    model_config = ConfigDict(extra="forbid", strict=True)
    schema_version: str
    batch_id: str = Field(pattern=ID_PATTERN)
    device_id: str = Field(pattern=ID_PATTERN)
    sent_at: str
    record_count: int = Field(ge=0, le=500)
    records: list[dict] = Field(max_length=500)

    _sv = field_validator("schema_version")(staticmethod(_schema_ok))
    _ts = field_validator("sent_at")(staticmethod(_timestamp))


class HeartbeatCamera(BaseModel):
    model_config = ConfigDict(extra="allow")
    status: Literal["connected", "disconnected", "never_seen"]
    camera_id: Optional[str] = None
    last_seen_at: Optional[str] = None


class DeviceHeartbeat(BaseModel):
    # Heartbeats are informational; extra fields are tolerated for forward compatibility.
    model_config = ConfigDict(extra="allow")
    schema_version: str
    device_id: str = Field(pattern=ID_PATTERN)
    sent_at: str
    hardware_model: Optional[str] = None
    firmware_version: Optional[str] = None
    camera: HeartbeatCamera
    sync: dict = Field(default_factory=dict)
    totals: dict = Field(default_factory=dict)
    session: dict = Field(default_factory=dict)
    battery: dict = Field(default_factory=dict)
    current_decision: Optional[dict] = None

    _sv = field_validator("schema_version")(staticmethod(_schema_ok))
