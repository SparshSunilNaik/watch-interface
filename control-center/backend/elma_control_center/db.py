"""SQLite persistence of the mock control center (its own database; it never
reads the watch's storage)."""
from __future__ import annotations

import json
import sqlite3
import threading
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Iterable

SCHEMA = """
PRAGMA journal_mode=WAL;
CREATE TABLE IF NOT EXISTS devices (
  device_id TEXT PRIMARY KEY,
  first_seen_at TEXT NOT NULL,
  last_heartbeat_at TEXT,
  last_batch_at TEXT,
  last_client_ip TEXT,
  heartbeat_json TEXT
);
CREATE TABLE IF NOT EXISTS harvest_records (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  device_id TEXT NOT NULL,
  record_id TEXT NOT NULL,
  harvest_event_id TEXT NOT NULL,
  camera_id TEXT NOT NULL,
  apple_id TEXT NOT NULL,
  decision_id TEXT,
  decision TEXT NOT NULL,
  decision_reason_code TEXT,
  policy_deviation INTEGER NOT NULL,
  policy_version TEXT NOT NULL,
  occurred_at TEXT NOT NULL,
  watch_received_at TEXT NOT NULL,
  ingested_at TEXT NOT NULL,
  watch_clock_valid INTEGER NOT NULL,
  confirmation_confidence REAL NOT NULL,
  session_id TEXT NOT NULL,
  reporting_day TEXT NOT NULL,
  attributes_json TEXT NOT NULL,
  batch_id TEXT NOT NULL,
  UNIQUE (device_id, record_id),
  UNIQUE (device_id, harvest_event_id)
);
CREATE INDEX IF NOT EXISTS idx_records_day ON harvest_records (reporting_day);
CREATE TABLE IF NOT EXISTS batches (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  batch_id TEXT NOT NULL,
  device_id TEXT NOT NULL,
  received_at TEXT NOT NULL,
  record_count INTEGER NOT NULL,
  accepted INTEGER NOT NULL,
  duplicates INTEGER NOT NULL,
  rejected INTEGER NOT NULL,
  client_ip TEXT
);
CREATE TABLE IF NOT EXISTS request_log (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  at TEXT NOT NULL,
  method TEXT NOT NULL,
  path TEXT NOT NULL,
  status INTEGER NOT NULL,
  device_id TEXT,
  client_ip TEXT,
  duration_ms REAL,
  summary TEXT
);
"""


def utcnow() -> str:
    return datetime.now(timezone.utc).isoformat(timespec="milliseconds").replace("+00:00", "Z")


class Database:
    def __init__(self, path: Path):
        self.path = path
        path.parent.mkdir(parents=True, exist_ok=True)
        self._conn = sqlite3.connect(str(path), check_same_thread=False, isolation_level=None)
        self._conn.row_factory = sqlite3.Row
        self._lock = threading.Lock()
        with self._lock:
            self._conn.executescript(SCHEMA)

    def close(self) -> None:
        with self._lock:
            self._conn.close()

    # ------------------------------------------------------------ ingestion
    def ingest_batch(self, device_id: str, batch_id: str, records: list[dict], rejected: list[dict],
                     client_ip: str) -> dict:
        """Inserts valid records idempotently. Returns accepted/duplicate ids."""
        accepted: list[str] = []
        duplicates: list[str] = []
        now = utcnow()
        with self._lock:
            cur = self._conn.cursor()
            cur.execute("BEGIN IMMEDIATE")
            try:
                for r in records:
                    existing = cur.execute(
                        "SELECT 1 FROM harvest_records WHERE device_id=? AND (record_id=? OR harvest_event_id=?)",
                        (device_id, r["record_id"], r["harvest_event_id"]),
                    ).fetchone()
                    if existing:
                        duplicates.append(r["record_id"])
                        continue
                    cur.execute(
                        """INSERT INTO harvest_records (device_id, record_id, harvest_event_id, camera_id, apple_id,
                           decision_id, decision, decision_reason_code, policy_deviation, policy_version, occurred_at,
                           watch_received_at, ingested_at, watch_clock_valid, confirmation_confidence, session_id,
                           reporting_day, attributes_json, batch_id)
                           VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)""",
                        (device_id, r["record_id"], r["harvest_event_id"], r["camera_id"], r["apple_id"],
                         r.get("decision_id"), r["decision"], r.get("decision_reason_code"),
                         int(r["policy_deviation"]), r["policy_version"], r["occurred_at"], r["received_at"], now,
                         int(r["watch_clock_valid"]), r["confirmation_confidence"], r["session_id"],
                         r["reporting_day"], json.dumps(r.get("attributes") or {}), batch_id),
                    )
                    accepted.append(r["record_id"])
                cur.execute(
                    """INSERT INTO batches (batch_id, device_id, received_at, record_count, accepted, duplicates,
                       rejected, client_ip) VALUES (?,?,?,?,?,?,?,?)""",
                    (batch_id, device_id, now, len(records) + len(rejected), len(accepted), len(duplicates),
                     len(rejected), client_ip),
                )
                self._touch_device(cur, device_id, client_ip, batch_at=now)
                cur.execute("COMMIT")
            except Exception:
                cur.execute("ROLLBACK")
                raise
        return {"accepted": accepted, "duplicates": duplicates}

    def _touch_device(self, cur: sqlite3.Cursor, device_id: str, client_ip: str, *, batch_at: str | None = None,
                      heartbeat: dict | None = None) -> None:
        now = utcnow()
        cur.execute("INSERT OR IGNORE INTO devices (device_id, first_seen_at) VALUES (?, ?)", (device_id, now))
        if batch_at:
            cur.execute("UPDATE devices SET last_batch_at=?, last_client_ip=? WHERE device_id=?",
                        (batch_at, client_ip, device_id))
        if heartbeat is not None:
            cur.execute(
                "UPDATE devices SET last_heartbeat_at=?, heartbeat_json=?, last_client_ip=? WHERE device_id=?",
                (now, json.dumps(heartbeat), client_ip, device_id),
            )

    def record_heartbeat(self, device_id: str, payload: dict, client_ip: str) -> None:
        with self._lock:
            cur = self._conn.cursor()
            self._touch_device(cur, device_id, client_ip, heartbeat=payload)

    def log_request(self, method: str, path: str, status: int, device_id: str | None, client_ip: str,
                    duration_ms: float, summary: str) -> None:
        with self._lock:
            self._conn.execute(
                "INSERT INTO request_log (at, method, path, status, device_id, client_ip, duration_ms, summary)"
                " VALUES (?,?,?,?,?,?,?,?)",
                (utcnow(), method, path, status, device_id, client_ip, round(duration_ms, 1), summary),
            )
            # Keep the log bounded.
            self._conn.execute("DELETE FROM request_log WHERE id <= (SELECT MAX(id) FROM request_log) - 2000")

    # ------------------------------------------------------------ queries
    def _rows(self, sql: str, args: Iterable[Any] = ()) -> list[dict]:
        with self._lock:
            return [dict(r) for r in self._conn.execute(sql, tuple(args)).fetchall()]

    def events(self, limit: int, device_id: str | None, after_id: int | None) -> list[dict]:
        sql = "SELECT * FROM harvest_records WHERE 1=1"
        args: list[Any] = []
        if device_id:
            sql += " AND device_id=?"
            args.append(device_id)
        if after_id is not None:
            sql += " AND id>?"
            args.append(after_id)
        sql += " ORDER BY id DESC LIMIT ?"
        args.append(limit)
        rows = self._rows(sql, args)
        for r in rows:
            r["attributes"] = json.loads(r.pop("attributes_json") or "{}")
            r["policy_deviation"] = bool(r["policy_deviation"])
            r["watch_clock_valid"] = bool(r["watch_clock_valid"])
        return rows

    def devices(self) -> list[dict]:
        rows = self._rows("SELECT * FROM devices ORDER BY device_id")
        for r in rows:
            r["heartbeat"] = json.loads(r.pop("heartbeat_json") or "null")
            counts = self._rows(
                "SELECT COUNT(*) AS n, SUM(policy_deviation) AS dev FROM harvest_records WHERE device_id=?",
                (r["device_id"],))[0]
            r["records_received"] = counts["n"] or 0
            r["policy_deviations"] = counts["dev"] or 0
        return rows

    def summary(self, today: str) -> dict:
        tot = self._rows("SELECT COUNT(*) AS n, SUM(policy_deviation) AS dev FROM harvest_records")[0]
        day = self._rows(
            "SELECT COUNT(*) AS n, SUM(policy_deviation) AS dev FROM harvest_records WHERE reporting_day=?",
            (today,))[0]
        by_decision = {r["decision"]: r["n"] for r in self._rows(
            "SELECT decision, COUNT(*) AS n FROM harvest_records GROUP BY decision")}
        sessions = self._rows(
            "SELECT device_id, session_id, COUNT(*) AS picked, SUM(policy_deviation) AS deviations,"
            " MIN(occurred_at) AS first_pick_at, MAX(occurred_at) AS last_pick_at"
            " FROM harvest_records GROUP BY device_id, session_id ORDER BY last_pick_at DESC LIMIT 20")
        by_device = self._rows(
            "SELECT device_id, COUNT(*) AS total, SUM(CASE WHEN reporting_day=? THEN 1 ELSE 0 END) AS today"
            " FROM harvest_records GROUP BY device_id", (today,))
        batches = self._rows("SELECT COUNT(*) AS n, SUM(duplicates) AS dup, SUM(rejected) AS rej FROM batches")[0]
        return {
            "total_confirmed": tot["n"] or 0,
            "total_policy_deviations": tot["dev"] or 0,
            "today": {"reporting_day": today, "confirmed": day["n"] or 0, "policy_deviations": day["dev"] or 0},
            "by_decision": by_decision,
            "by_device": by_device,
            "sessions": sessions,
            "batches": {"received": batches["n"] or 0, "duplicate_records": batches["dup"] or 0,
                        "rejected_records": batches["rej"] or 0},
        }

    def requests(self, limit: int, after_id: int | None) -> list[dict]:
        if after_id is not None:
            return self._rows("SELECT * FROM request_log WHERE id>? ORDER BY id DESC LIMIT ?", (after_id, limit))
        return self._rows("SELECT * FROM request_log ORDER BY id DESC LIMIT ?", (limit,))
