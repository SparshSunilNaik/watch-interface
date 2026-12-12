#include "protocol/codec.h"

#include <ArduinoJson.h>

#include <cmath>
#include <cstring>

#include "core/time_util.h"
#include "core/util.h"

namespace elma::codec {
namespace {

bool fail(ParseError& err, int status, const char* code, const std::string& message, const std::string& field = "") {
  err.http_status = status;
  err.code = code;
  err.message = message;
  err.field = field;
  return false;
}

bool parse_object(const std::string& body, JsonDocument& doc, ParseError& err) {
  if (body.empty()) return fail(err, 400, "EMPTY_BODY", "Request body is empty");
  DeserializationError e = deserializeJson(doc, body, DeserializationOption::NestingLimit(4));
  if (e) return fail(err, 400, "MALFORMED_JSON", std::string("Body is not valid JSON: ") + e.c_str());
  if (!doc.is<JsonObject>()) return fail(err, 400, "MALFORMED_JSON", "Body must be a JSON object");
  return true;
}

// schema_version: "1.<minor>" accepted, anything else rejected.
bool check_schema(JsonObjectConst o, ParseError& err) {
  JsonVariantConst v = o["schema_version"];
  if (v.isNull()) return fail(err, 422, "VALIDATION_FAILED", "schema_version is required", "schema_version");
  if (!v.is<const char*>()) return fail(err, 422, "VALIDATION_FAILED", "schema_version must be a string", "schema_version");
  const char* s = v.as<const char*>();
  if (std::strncmp(s, "1.", 2) != 0 || std::strlen(s) < 3 || std::strlen(s) > 8)
    return fail(err, 422, "UNSUPPORTED_SCHEMA_VERSION", std::string("Unsupported schema_version '") + s + "'; expected 1.x",
                "schema_version");
  return true;
}

bool only_fields(JsonObjectConst o, const char* const* allowed, size_t n, ParseError& err, const char* prefix = "") {
  for (JsonPairConst kv : o) {
    bool ok = false;
    for (size_t i = 0; i < n; ++i)
      if (std::strcmp(kv.key().c_str(), allowed[i]) == 0) ok = true;
    if (!ok)
      return fail(err, 422, "UNKNOWN_FIELD", std::string("Unknown field '") + prefix + kv.key().c_str() + "'",
                  std::string(prefix) + kv.key().c_str());
  }
  return true;
}

bool req_id(JsonObjectConst o, const char* key, std::string& out, ParseError& err) {
  JsonVariantConst v = o[key];
  if (v.isNull()) return fail(err, 422, "VALIDATION_FAILED", std::string(key) + " is required", key);
  if (!v.is<const char*>()) return fail(err, 422, "VALIDATION_FAILED", std::string(key) + " must be a string", key);
  out = v.as<const char*>();
  if (!is_valid_identifier(out))
    return fail(err, 422, "VALIDATION_FAILED", std::string(key) + " must be 1-64 chars of [A-Za-z0-9._:-]", key);
  return true;
}

bool opt_id(JsonObjectConst o, const char* key, std::string& out, ParseError& err) {
  JsonVariantConst v = o[key];
  out.clear();
  if (v.isNull()) return true;
  return req_id(o, key, out, err);
}

bool req_time(JsonObjectConst o, const char* key, std::string& text, int64_t& ms, ParseError& err) {
  JsonVariantConst v = o[key];
  if (v.isNull()) return fail(err, 422, "VALIDATION_FAILED", std::string(key) + " is required", key);
  if (!v.is<const char*>()) return fail(err, 422, "VALIDATION_FAILED", std::string(key) + " must be a string", key);
  text = v.as<const char*>();
  if (!parse_rfc3339_ms(text, ms))
    return fail(err, 422, "VALIDATION_FAILED", std::string(key) + " must be an RFC 3339 timestamp with timezone", key);
  return true;
}

void write_attributes(JsonObject o, const AppleAttributes& a) {
  if (a.ripeness_score.has) o["ripeness_score"] = a.ripeness_score.value;
  if (a.detection_confidence.has) o["detection_confidence"] = a.detection_confidence.value;
  if (a.damage_detected.has) o["damage_detected"] = a.damage_detected.value;
  if (!a.variety.empty()) o["variety"] = a.variety;
}

void read_attributes(JsonObjectConst o, AppleAttributes& a) {
  if (o["ripeness_score"].is<double>()) a.ripeness_score.set(o["ripeness_score"].as<double>());
  if (o["detection_confidence"].is<double>()) a.detection_confidence.set(o["detection_confidence"].as<double>());
  if (o["damage_detected"].is<bool>()) a.damage_detected.set(o["damage_detected"].as<bool>());
  if (o["variety"].is<const char*>()) a.variety = o["variety"].as<const char*>();
}

Verdict verdict_from(const char* s) {
  if (!s) return Verdict::Unknown;
  if (std::strcmp(s, "PICK") == 0) return Verdict::Pick;
  if (std::strcmp(s, "SKIP") == 0) return Verdict::Skip;
  return Verdict::Unknown;
}

std::string to_string(const JsonDocument& doc) {
  std::string out;
  serializeJson(doc, out);
  return out;
}

}  // namespace

bool attributes_empty(const AppleAttributes& a) {
  return !a.ripeness_score.has && !a.detection_confidence.has && !a.damage_detected.has && a.variety.empty();
}

bool parse_detection(const std::string& body, Detection& out, ParseError& err) {
  JsonDocument doc;
  if (!parse_object(body, doc, err)) return false;
  JsonObjectConst o = doc.as<JsonObjectConst>();
  static const char* const kAllowed[] = {"schema_version", "event_id", "camera_id", "apple_id", "observed_at",
                                         "attributes"};
  if (!check_schema(o, err) || !only_fields(o, kAllowed, 6, err)) return false;
  if (!req_id(o, "event_id", out.event_id, err) || !req_id(o, "camera_id", out.camera_id, err) ||
      !req_id(o, "apple_id", out.apple_id, err) || !req_time(o, "observed_at", out.observed_at, out.observed_at_ms, err))
    return false;
  JsonVariantConst attrs = o["attributes"];
  if (attrs.isNull()) return fail(err, 422, "VALIDATION_FAILED", "attributes is required", "attributes");
  if (!attrs.is<JsonObjectConst>()) return fail(err, 422, "VALIDATION_FAILED", "attributes must be an object", "attributes");
  // Unknown attribute keys are allowed (forward compatible vision models), but
  // known keys must have the right JSON type. Out-of-range VALUES are left to
  // the policy, which answers SKIP / INVALID_OBSERVATION.
  JsonObjectConst a = attrs.as<JsonObjectConst>();
  AppleAttributes& at = out.attributes;
  at = AppleAttributes{};
  for (const char* key : {"ripeness_score", "detection_confidence"}) {
    JsonVariantConst v = a[key];
    if (v.isNull()) continue;
    if (!v.is<double>() || v.is<bool>())
      return fail(err, 422, "VALIDATION_FAILED", std::string("attributes.") + key + " must be a number",
                  std::string("attributes.") + key);
  }
  if (!a["damage_detected"].isNull() && !a["damage_detected"].is<bool>())
    return fail(err, 422, "VALIDATION_FAILED", "attributes.damage_detected must be a boolean",
                "attributes.damage_detected");
  if (!a["variety"].isNull()) {
    if (!a["variety"].is<const char*>() || std::strlen(a["variety"].as<const char*>()) > 32)
      return fail(err, 422, "VALIDATION_FAILED", "attributes.variety must be a string of at most 32 chars",
                  "attributes.variety");
  }
  read_attributes(a, at);
  return true;
}

bool parse_harvest_event(const std::string& body, HarvestEvent& out, ParseError& err) {
  JsonDocument doc;
  if (!parse_object(body, doc, err)) return false;
  JsonObjectConst o = doc.as<JsonObjectConst>();
  static const char* const kAllowed[] = {"schema_version", "event_id", "camera_id", "apple_id", "decision_id",
                                         "event_type", "occurred_at", "confirmation_confidence"};
  if (!check_schema(o, err) || !only_fields(o, kAllowed, 8, err)) return false;
  if (!req_id(o, "event_id", out.event_id, err) || !req_id(o, "camera_id", out.camera_id, err) ||
      !req_id(o, "apple_id", out.apple_id, err) || !opt_id(o, "decision_id", out.decision_id, err) ||
      !req_time(o, "occurred_at", out.occurred_at, out.occurred_at_ms, err))
    return false;
  JsonVariantConst t = o["event_type"];
  if (!t.is<const char*>()) return fail(err, 422, "VALIDATION_FAILED", "event_type is required", "event_type");
  out.event_type = t.as<const char*>();
  if (out.event_type != "apple.picked")
    return fail(err, 422, "UNSUPPORTED_EVENT_TYPE", "event_type '" + out.event_type + "' is not supported",
                "event_type");
  JsonVariantConst c = o["confirmation_confidence"];
  if (c.isNull() || !c.is<double>() || c.is<bool>())
    return fail(err, 422, "VALIDATION_FAILED", "confirmation_confidence must be a number", "confirmation_confidence");
  out.confirmation_confidence = c.as<double>();
  if (!std::isfinite(out.confirmation_confidence) || out.confirmation_confidence < 0 || out.confirmation_confidence > 1)
    return fail(err, 422, "VALIDATION_FAILED", "confirmation_confidence must be within 0..1", "confirmation_confidence");
  return true;
}

bool parse_camera_heartbeat(const std::string& body, CameraHeartbeat& out, ParseError& err) {
  JsonDocument doc;
  if (!parse_object(body, doc, err)) return false;
  JsonObjectConst o = doc.as<JsonObjectConst>();
  static const char* const kAllowed[] = {"schema_version", "camera_id", "sent_at", "status", "tracking_apple_id"};
  if (!check_schema(o, err) || !only_fields(o, kAllowed, 5, err)) return false;
  int64_t ms;
  if (!req_id(o, "camera_id", out.camera_id, err) || !req_time(o, "sent_at", out.sent_at, ms, err) ||
      !opt_id(o, "tracking_apple_id", out.tracking_apple_id, err))
    return false;
  JsonVariantConst s = o["status"];
  out.status = s.is<const char*>() ? s.as<const char*>() : "idle";
  if (out.status != "idle" && out.status != "tracking")
    return fail(err, 422, "VALIDATION_FAILED", "status must be 'idle' or 'tracking'", "status");
  return true;
}

bool parse_session_start(const std::string& body, SessionStartRequest& out, ParseError& err) {
  out.label.clear();
  if (body.empty()) return true;  // no body => defaults
  JsonDocument doc;
  if (!parse_object(body, doc, err)) return false;
  JsonObjectConst o = doc.as<JsonObjectConst>();
  static const char* const kAllowed[] = {"schema_version", "label"};
  if (!check_schema(o, err) || !only_fields(o, kAllowed, 2, err)) return false;
  JsonVariantConst l = o["label"];
  if (!l.isNull()) {
    if (!l.is<const char*>() || std::strlen(l.as<const char*>()) > 48)
      return fail(err, 422, "VALIDATION_FAILED", "label must be a string of at most 48 chars", "label");
    out.label = l.as<const char*>();
  }
  return true;
}

std::string error_body(const std::string& code, const std::string& message, const std::string& field) {
  JsonDocument doc;
  doc["schema_version"] = kSchemaVersion;
  JsonObject e = doc["error"].to<JsonObject>();
  e["code"] = code;
  e["message"] = message;
  if (!field.empty()) e["field"] = field;
  return to_string(doc);
}

std::string decision_body(const Decision& d, const std::string& device_id, bool replayed) {
  JsonDocument doc;
  doc["schema_version"] = kSchemaVersion;
  doc["decision_id"] = d.decision_id;
  doc["detection_event_id"] = d.detection_event_id;
  doc["apple_id"] = d.apple_id;
  doc["decision"] = verdict_name(d.verdict);
  doc["reason_code"] = d.reason_code;
  doc["reason"] = d.reason;
  doc["policy_version"] = d.policy_version;
  doc["decided_at"] = format_rfc3339_ms(d.decided_at_ms);
  doc["device_id"] = device_id;
  doc["repeat_observation"] = d.repeat_observation;
  doc["replayed"] = replayed;
  return to_string(doc);
}

std::string record_json(const HarvestRecord& r, uint32_t seq) {
  JsonDocument doc;
  if (seq) doc["seq"] = seq;
  doc["record_id"] = r.record_id;
  doc["harvest_event_id"] = r.harvest_event_id;
  doc["camera_id"] = r.camera_id;
  doc["apple_id"] = r.apple_id;
  if (r.decision_id.empty())
    doc["decision_id"] = nullptr;
  else
    doc["decision_id"] = r.decision_id;
  doc["decision"] = verdict_name(r.decision);
  if (r.decision_reason_code.empty())
    doc["decision_reason_code"] = nullptr;
  else
    doc["decision_reason_code"] = r.decision_reason_code;
  doc["policy_deviation"] = r.policy_deviation;
  doc["policy_version"] = r.policy_version;
  doc["occurred_at"] = r.occurred_at;
  doc["received_at"] = format_rfc3339_ms(r.received_at_ms);
  doc["watch_clock_valid"] = r.watch_clock_valid;
  doc["confirmation_confidence"] = r.confirmation_confidence;
  doc["session_id"] = r.session_id;
  doc["reporting_day"] = r.reporting_day;
  JsonObject a = doc["attributes"].to<JsonObject>();
  write_attributes(a, r.attributes);
  return to_string(doc);
}

bool parse_record_json(const std::string& text, HarvestRecord& r, uint32_t& seq) {
  JsonDocument doc;
  if (deserializeJson(doc, text)) return false;
  JsonObjectConst o = doc.as<JsonObjectConst>();
  if (o.isNull() || !o["record_id"].is<const char*>() || !o["apple_id"].is<const char*>()) return false;
  seq = o["seq"] | 0u;
  r = HarvestRecord{};
  r.record_id = o["record_id"].as<const char*>();
  r.harvest_event_id = o["harvest_event_id"] | "";
  r.camera_id = o["camera_id"] | "";
  r.apple_id = o["apple_id"].as<const char*>();
  r.decision_id = o["decision_id"] | "";
  r.decision = verdict_from(o["decision"] | "UNKNOWN");
  r.decision_reason_code = o["decision_reason_code"] | "";
  r.policy_deviation = o["policy_deviation"] | false;
  r.policy_version = o["policy_version"] | "";
  r.occurred_at = o["occurred_at"] | "";
  parse_rfc3339_ms(r.occurred_at, r.occurred_at_ms);
  int64_t ms = 0;
  if (parse_rfc3339_ms(o["received_at"] | "", ms)) r.received_at_ms = ms;
  r.watch_clock_valid = o["watch_clock_valid"] | true;
  r.confirmation_confidence = o["confirmation_confidence"] | 0.0;
  r.session_id = o["session_id"] | "";
  r.reporting_day = o["reporting_day"] | "";
  if (o["attributes"].is<JsonObjectConst>()) read_attributes(o["attributes"].as<JsonObjectConst>(), r.attributes);
  return true;
}

std::string batch_body(const std::string& device_id, const std::string& batch_id, const std::string& sent_at,
                       const std::vector<HarvestRecord>& records) {
  // Records are serialised one by one and spliced in, so that the encoder and
  // the storage format can never drift apart.
  std::string out;
  out.reserve(200 + records.size() * 480);
  JsonDocument head;
  head["schema_version"] = kSchemaVersion;
  head["batch_id"] = batch_id;
  head["device_id"] = device_id;
  head["sent_at"] = sent_at;
  head["record_count"] = records.size();
  std::string h = to_string(head);
  h.pop_back();  // drop closing brace
  out += h;
  out += ",\"records\":[";
  for (size_t i = 0; i < records.size(); ++i) {
    if (i) out += ',';
    out += record_json(records[i], 0);
  }
  out += "]}";
  return out;
}

bool parse_batch_ack(const std::string& body, BatchAck& out, std::string& err) {
  JsonDocument doc;
  if (deserializeJson(doc, body, DeserializationOption::NestingLimit(4))) {
    err = "acknowledgement is not valid JSON";
    return false;
  }
  JsonObjectConst o = doc.as<JsonObjectConst>();
  if (o.isNull() || !o["batch_id"].is<const char*>() || !o["accepted"].is<JsonArrayConst>()) {
    err = "acknowledgement missing batch_id/accepted";
    return false;
  }
  out = BatchAck{};
  out.batch_id = o["batch_id"].as<const char*>();
  for (JsonVariantConst v : o["accepted"].as<JsonArrayConst>()) {
    if (!v.is<const char*>()) {
      err = "accepted[] must contain strings";
      return false;
    }
    out.accepted.push_back(v.as<const char*>());
  }
  if (o["duplicates"].is<JsonArrayConst>())
    for (JsonVariantConst v : o["duplicates"].as<JsonArrayConst>())
      if (v.is<const char*>()) out.duplicates.push_back(v.as<const char*>());
  if (o["rejected"].is<JsonArrayConst>())
    for (JsonVariantConst v : o["rejected"].as<JsonArrayConst>()) {
      if (!v["record_id"].is<const char*>()) continue;
      out.rejected.push_back({v["record_id"].as<const char*>(), v["code"] | "REJECTED"});
    }
  return true;
}

}  // namespace elma::codec
