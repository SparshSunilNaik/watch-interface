// JSON encoding/decoding of every message the watch sends or receives.
// See docs/PROTOCOL.md and contracts/schemas/*.json for the contracts.
#pragma once

#include <string>
#include <vector>

#include "core/types.h"

namespace elma::codec {

struct ParseError {
  int http_status = 400;
  std::string code;     // machine readable, e.g. VALIDATION_FAILED
  std::string message;  // human readable
  std::string field;    // JSON path of the offending field, if any
};

struct CameraHeartbeat {
  std::string camera_id;
  std::string sent_at;
  std::string status;  // "idle" | "tracking"
  std::string tracking_apple_id;
};

struct SessionStartRequest {
  std::string label;  // optional free text, <= 48 chars
};

// ---- inbound (camera / clients -> watch)
bool parse_detection(const std::string& body, Detection& out, ParseError& err);
bool parse_harvest_event(const std::string& body, HarvestEvent& out, ParseError& err);
bool parse_camera_heartbeat(const std::string& body, CameraHeartbeat& out, ParseError& err);
bool parse_session_start(const std::string& body, SessionStartRequest& out, ParseError& err);

// ---- outbound (watch -> camera / clients)
std::string error_body(const std::string& code, const std::string& message, const std::string& field = "");
std::string decision_body(const Decision& d, const std::string& device_id, bool replayed);

// ---- harvest records: storage lines and control-center payloads share one JSON shape
std::string record_json(const HarvestRecord& r, uint32_t seq /* 0 = omit */);
bool parse_record_json(const std::string& text, HarvestRecord& r, uint32_t& seq);

struct BatchAck {
  std::string batch_id;
  std::vector<std::string> accepted;
  std::vector<std::string> duplicates;
  struct Rejection {
    std::string record_id;
    std::string code;
  };
  std::vector<Rejection> rejected;
};

std::string batch_body(const std::string& device_id, const std::string& batch_id, const std::string& sent_at,
                       const std::vector<HarvestRecord>& records);
bool parse_batch_ack(const std::string& body, BatchAck& out, std::string& err);

// Attributes helper used by several encoders.
bool attributes_empty(const AppleAttributes& a);

}  // namespace elma::codec
