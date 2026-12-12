#include "protocol/api_router.h"

#include <ArduinoJson.h>

#include <cstring>

#include "core/time_util.h"
#include "core/util.h"
#include "protocol/codec.h"

namespace elma {
namespace {

bool starts_with(const std::string& s, const char* p) { return s.compare(0, std::strlen(p), p) == 0; }

bool ends_with(const std::string& s, const char* p) {
  size_t n = std::strlen(p);
  return s.size() >= n && s.compare(s.size() - n, n, p) == 0;
}

bool const_time_equal(const std::string& a, const std::string& b) {
  if (a.size() != b.size()) return false;
  unsigned char diff = 0;
  for (size_t i = 0; i < a.size(); ++i) diff |= static_cast<unsigned char>(a[i] ^ b[i]);
  return diff == 0;
}

std::string iso_or_null(int64_t ms) { return ms ? format_rfc3339_ms(ms) : std::string(); }

void put_time(JsonObject o, const char* key, int64_t ms) {
  if (ms)
    o[key] = format_rfc3339_ms(ms);
  else
    o[key] = nullptr;
}

void put_totals(JsonObject t, const HarvestLedger::Counts& c, const std::string& day) {
  t["reporting_day"] = day;
  t["today"] = c.day;
  t["today_policy_deviations"] = c.day_deviations;
  t["session"] = c.session;
  t["session_policy_deviations"] = c.session_deviations;
  t["lifetime"] = c.lifetime;
}

std::string dump(const JsonDocument& d) {
  std::string s;
  serializeJson(d, s);
  return s;
}

}  // namespace

HttpResponse ApiRouter::error(int status, const char* code, const std::string& message, const std::string& field) {
  HttpResponse r;
  r.status = status;
  r.body = codec::error_body(code, message, field);
  return r;
}

bool ApiRouter::authorized(const HttpRequest& req) const {
  const std::string& token = core_.config().camera_token;
  if (token.empty()) return true;
  if (!starts_with(req.authorization, "Bearer ")) return false;
  return const_time_equal(req.authorization.substr(7), token);
}

HttpResponse ApiRouter::handle(const HttpRequest& req) {
  const std::string& p = req.path;
  const bool get = req.method == "GET";
  const bool post = req.method == "POST";

  if (p == "/health") return get ? health() : error(405, "METHOD_NOT_ALLOWED", "Use GET");
  if (!starts_with(p, "/api/v1/")) return error(404, "NOT_FOUND", "Unknown endpoint " + p);
  if (!authorized(req)) return error(401, "UNAUTHORIZED", "Missing or invalid bearer token");
  if (req.body.size() > core_.config().max_request_bytes)
    return error(413, "PAYLOAD_TOO_LARGE", "Request body exceeds the configured limit");
  if (post && !req.body.empty() && !starts_with(req.content_type, "application/json"))
    return error(415, "UNSUPPORTED_MEDIA_TYPE", "Content-Type must be application/json");

  if (p == "/api/v1/watch/state") {
    if (!get) return error(405, "METHOD_NOT_ALLOWED", "Use GET");
    if (board_) {
      ui::DisplayInfo di = board_->read();
      return {200, state_json(core_.snapshot(), &di)};
    }
    return {200, state_json(core_.snapshot())};
  }
  if (p == "/api/v1/harvest/summary") {
    if (!get) return error(405, "METHOD_NOT_ALLOWED", "Use GET");
    return {200, summary_json(core_.snapshot())};
  }
  if (p == "/api/v1/camera/heartbeat") return post ? heartbeat(req) : error(405, "METHOD_NOT_ALLOWED", "Use POST");
  if (p == "/api/v1/camera/detections") return post ? detection(req) : error(405, "METHOD_NOT_ALLOWED", "Use POST");
  if (p == "/api/v1/camera/harvest-events") return post ? harvest(req) : error(405, "METHOD_NOT_ALLOWED", "Use POST");
  if (starts_with(p, "/api/v1/camera/decisions/")) {
    if (!get) return error(405, "METHOD_NOT_ALLOWED", "Use GET");
    return decision(p.substr(std::strlen("/api/v1/camera/decisions/")));
  }
  if (p == "/api/v1/sessions") return post ? session_start(req) : error(405, "METHOD_NOT_ALLOWED", "Use POST");
  if (p == "/api/v1/sessions/current") return get ? session_current() : error(405, "METHOD_NOT_ALLOWED", "Use GET");
  if (starts_with(p, "/api/v1/sessions/") && ends_with(p, "/end")) {
    if (!post) return error(405, "METHOD_NOT_ALLOWED", "Use POST");
    size_t start = std::strlen("/api/v1/sessions/");
    return session_end(p.substr(start, p.size() - start - 4));
  }
  return error(404, "NOT_FOUND", "Unknown endpoint " + p);
}

HttpResponse ApiRouter::health() {
  Snapshot s = core_.snapshot();
  JsonDocument d;
  d["schema_version"] = kSchemaVersion;
  d["status"] = s.storage_ok ? (s.storage_full ? "degraded" : "ok") : "fault";
  d["service"] = "elma-watch";
  d["device_id"] = s.device_id;
  d["hardware_model"] = s.hardware_model;
  d["firmware_version"] = s.firmware_version;
  d["time"] = format_rfc3339_ms(s.now_ms);
  d["uptime_ms"] = s.mono_ms;
  d["storage_ok"] = s.storage_ok;
  return {200, dump(d)};
}

HttpResponse ApiRouter::heartbeat(const HttpRequest& req) {
  codec::CameraHeartbeat hb;
  codec::ParseError err;
  if (!codec::parse_camera_heartbeat(req.body, hb, err)) {
    core_.note_invalid_request();
    return error(err.http_status, err.code.c_str(), err.message, err.field);
  }
  core_.on_camera_heartbeat(hb.camera_id, hb.status == "tracking", hb.tracking_apple_id);
  Snapshot s = core_.snapshot();
  JsonDocument d;
  d["schema_version"] = kSchemaVersion;
  d["status"] = "ok";
  d["device_id"] = s.device_id;
  d["watch_time"] = format_rfc3339_ms(s.now_ms);
  d["camera_timeout_ms"] = core_.config().camera_timeout_ms;
  d["storage_ok"] = s.storage_ok && !s.storage_full;
  return {200, dump(d)};
}

HttpResponse ApiRouter::detection(const HttpRequest& req) {
  Detection det;
  codec::ParseError err;
  if (!codec::parse_detection(req.body, det, err)) {
    core_.note_invalid_request();
    return error(err.http_status, err.code.c_str(), err.message, err.field);
  }
  DetectionOutcome o = core_.on_detection(det);
  return {200, codec::decision_body(o.decision, core_.device_id(), o.replayed)};
}

HttpResponse ApiRouter::harvest(const HttpRequest& req) {
  HarvestEvent ev;
  codec::ParseError err;
  if (!codec::parse_harvest_event(req.body, ev, err)) {
    core_.note_invalid_request();
    return error(err.http_status, err.code.c_str(), err.message, err.field);
  }
  HarvestOutcome o = core_.on_harvest(ev);
  using S = HarvestOutcome::Status;
  switch (o.status) {
    case S::Inconsistent: return error(409, "INCONSISTENT_EVENT", o.message, "decision_id");
    case S::StorageFull: return error(507, "STORAGE_FULL", o.message);
    case S::StorageError: return error(503, "STORAGE_FAULT", o.message);
    default: break;
  }
  Snapshot s = core_.snapshot();
  JsonDocument d;
  d["schema_version"] = kSchemaVersion;
  d["harvest_event_id"] = ev.event_id;
  d["apple_id"] = ev.apple_id;
  if (o.status == S::Recorded) {
    d["status"] = "recorded";
    d["counted"] = true;
    d["record_id"] = o.record_id;
    d["decision"] = verdict_name(o.decision);
    d["decision_known"] = o.decision_known;
    d["policy_deviation"] = o.policy_deviation;
    d["session_id"] = o.session_id;
  } else if (o.status == S::Duplicate) {
    d["status"] = "duplicate";
    d["counted"] = false;
    d["duplicate_of"] = o.record_id;
    d["reason_code"] = o.duplicate_reason;
  } else {
    d["status"] = "not_counted";
    d["counted"] = false;
    d["reason_code"] = "LOW_CONFIRMATION_CONFIDENCE";
  }
  d["message"] = o.message.empty() ? "Harvest recorded" : o.message;
  put_totals(d["totals"].to<JsonObject>(), s.counts, s.reporting_day);
  d["sync_pending"] = s.pending;
  return {o.status == S::Recorded ? 201 : 200, dump(d)};
}

HttpResponse ApiRouter::decision(const std::string& id) {
  if (!is_valid_identifier(id)) return error(400, "VALIDATION_FAILED", "Invalid decision id", "decision_id");
  Decision dec;
  if (!core_.find_decision(id, dec))
    return error(404, "DECISION_NOT_FOUND", "Decision not found (the watch keeps the 64 most recent decisions)");
  return {200, codec::decision_body(dec, core_.device_id(), true)};
}

std::string ApiRouter::session_json(const SessionOutcome& o, int32_t) {
  JsonDocument d;
  d["schema_version"] = kSchemaVersion;
  JsonObject s = d["session"].to<JsonObject>();
  s["session_id"] = o.session.id;
  s["active"] = o.session.active;
  s["origin"] = o.session.origin;
  s["label"] = o.session.label;
  put_time(s, "started_at", o.session.started_ms);
  put_time(s, "ended_at", o.session.ended_ms);
  s["confirmed_picks"] = o.counts.session;
  s["policy_deviations"] = o.counts.session_deviations;
  s["pick_decisions_since_boot"] = o.pick_decisions;
  s["skip_decisions_since_boot"] = o.skip_decisions;
  return dump(d);
}

HttpResponse ApiRouter::session_start(const HttpRequest& req) {
  codec::SessionStartRequest r;
  codec::ParseError err;
  if (!codec::parse_session_start(req.body, r, err)) return error(err.http_status, err.code.c_str(), err.message, err.field);
  SessionOutcome o = core_.start_session(r.label, "api");
  using S = SessionOutcome::Status;
  if (o.status == S::Conflict)
    return error(409, "SESSION_ACTIVE", "A session is already active: " + o.session.id + " (end it first)");
  if (o.status != S::Ok) return error(503, "STORAGE_FAULT", "Cannot persist session");
  return {201, session_json(o, 0)};
}

HttpResponse ApiRouter::session_end(const std::string& id) {
  if (!is_valid_identifier(id)) return error(400, "VALIDATION_FAILED", "Invalid session id", "session_id");
  SessionOutcome o = core_.end_session(id);
  using S = SessionOutcome::Status;
  if (o.status == S::NotFound) return error(404, "SESSION_NOT_FOUND", "Unknown session " + id);
  if (o.status == S::NotActive) return error(409, "SESSION_NOT_ACTIVE", "Session " + id + " has already ended");
  if (o.status != S::Ok) return error(503, "STORAGE_FAULT", "Cannot persist session end");
  return {200, session_json(o, 0)};
}

HttpResponse ApiRouter::session_current() {
  SessionOutcome o = core_.current_session();
  if (o.status != SessionOutcome::Status::Ok) return error(404, "SESSION_NOT_FOUND", "No session recorded yet");
  return {200, session_json(o, 0)};
}

std::string ApiRouter::summary_json(const Snapshot& s) {
  JsonDocument d;
  d["schema_version"] = kSchemaVersion;
  d["device_id"] = s.device_id;
  d["generated_at"] = format_rfc3339_ms(s.now_ms);
  put_totals(d["totals"].to<JsonObject>(), s.counts, s.reporting_day);
  d["reporting_utc_offset_minutes"] = s.tz_offset_min;
  JsonObject ses = d["session"].to<JsonObject>();
  ses["session_id"] = s.session.valid ? s.session.id : "";
  ses["active"] = s.session.active;
  JsonObject sync = d["sync"].to<JsonObject>();
  sync["pending"] = s.pending;
  sync["rejected"] = s.rejected;
  put_time(sync, "last_success_at", s.last_sync_ok_ms);
  JsonObject st = d["since_boot"].to<JsonObject>();
  st["detections"] = s.detections;
  st["pick_decisions"] = s.decisions_pick;
  st["skip_decisions"] = s.decisions_skip;
  st["harvest_events"] = s.harvest_events;
  st["duplicates"] = s.duplicates;
  st["invalid_requests"] = s.invalid_requests;
  return dump(d);
}

std::string ApiRouter::state_json(const Snapshot& s, const ui::DisplayInfo* di) {
  JsonDocument d;
  d["schema_version"] = kSchemaVersion;
  d["device_id"] = s.device_id;
  d["hardware_model"] = s.hardware_model;
  d["firmware_version"] = s.firmware_version;
  d["time"] = format_rfc3339_ms(s.now_ms);
  d["watch_clock_valid"] = s.clock_valid;
  d["uptime_ms"] = s.mono_ms;
  d["revision"] = s.revision;

  JsonObject cam = d["camera"].to<JsonObject>();
  cam["status"] = camera_link_name(s.camera);
  cam["camera_id"] = s.camera_id;
  put_time(cam, "last_seen_at", s.camera_last_seen_ms);
  cam["tracking"] = s.tracking;
  if (s.tracking) cam["tracking_apple_id"] = s.tracking_apple_id;

  if (s.decision_active) {
    JsonObject dec = d["current_decision"].to<JsonObject>();
    dec["decision_id"] = s.decision.decision_id;
    dec["detection_event_id"] = s.decision.detection_event_id;
    dec["apple_id"] = s.decision.apple_id;
    dec["decision"] = verdict_name(s.decision.verdict);
    dec["reason_code"] = s.decision.reason_code;
    dec["reason"] = s.decision.reason;
    dec["decided_at"] = format_rfc3339_ms(s.decision.decided_at_ms);
    dec["age_ms"] = s.decision_age_ms;
  } else {
    d["current_decision"] = nullptr;
  }
  static const char* kClear[] = {"none", "expired", "camera_lost", "picked", "superseded"};
  d["last_decision_cleared"] = kClear[static_cast<int>(s.last_clear)];

  put_totals(d["totals"].to<JsonObject>(), s.counts, s.reporting_day);
  JsonObject ses = d["session"].to<JsonObject>();
  if (s.session.valid) {
    ses["session_id"] = s.session.id;
    ses["active"] = s.session.active;
    put_time(ses, "started_at", s.session.started_ms);
    put_time(ses, "ended_at", s.session.ended_ms);
  } else {
    ses["active"] = false;
  }

  JsonObject hub = d["control_center"].to<JsonObject>();
  hub["status"] = hub_link_name(s.hub);
  hub["url"] = s.hub_url;
  hub["error"] = s.hub_error;
  hub["retry_in_ms"] = s.retry_in_ms;
  JsonObject sync = d["sync"].to<JsonObject>();
  sync["pending"] = s.pending;
  sync["rejected"] = s.rejected;
  sync["in_progress"] = s.sync_in_progress;
  put_time(sync, "last_success_at", s.last_sync_ok_ms);
  sync["synced_since_boot"] = s.synced_since_boot;

  JsonObject st = d["storage"].to<JsonObject>();
  st["ok"] = s.storage_ok;
  st["full"] = s.storage_full;
  st["fault"] = s.storage_fault;
  st["records_retained"] = s.records_retained;
  st["records_capacity"] = s.records_capacity;
  st["boot_diagnostics"] = s.boot_diagnostics;

  JsonObject bat = d["battery"].to<JsonObject>();
  bat["available"] = s.battery.available;
  if (s.battery.available) {
    bat["percent"] = s.battery.percent;
    bat["simulated"] = s.battery.simulated;
    bat["charging"] = s.battery.charging;
  }
  JsonObject pol = d["policy"].to<JsonObject>();
  pol["version"] = s.policy_version;
  pol["summary"] = s.policy_summary;
  if (di) {
    JsonObject disp = d["display"].to<JsonObject>();
    disp["page"] = di->page;
    disp["screen"] = di->screen;
    disp["title"] = di->title;
    disp["detail"] = di->detail;
    disp["footer"] = di->footer;
    disp["today"] = di->today;
    disp["session"] = di->session;
  }
  (void)iso_or_null;
  return dump(d);
}

}  // namespace elma
