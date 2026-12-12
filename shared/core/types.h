// Domain types shared by every layer of the watch application.
#pragma once

#include <cstdint>
#include <string>

namespace elma {

constexpr const char* kSchemaVersion = "1.0";

enum class Verdict : uint8_t { Pick, Skip, Unknown };

inline const char* verdict_name(Verdict v) {
  switch (v) {
    case Verdict::Pick: return "PICK";
    case Verdict::Skip: return "SKIP";
    default: return "UNKNOWN";
  }
}

// Optional value without pulling in <optional> semantics on old toolchains.
template <typename T>
struct Opt {
  bool has = false;
  T value{};
  void set(T v) { has = true; value = v; }
};

// Attributes reported by the camera's vision model. All optional: the policy
// decides what is required.
struct AppleAttributes {
  Opt<double> ripeness_score;
  Opt<double> detection_confidence;
  Opt<bool> damage_detected;
  std::string variety;  // empty if not supplied
};

struct Detection {
  std::string event_id;
  std::string camera_id;
  std::string apple_id;
  std::string observed_at;  // as received (RFC 3339)
  int64_t observed_at_ms = 0;
  AppleAttributes attributes;
};

struct Decision {
  std::string decision_id;
  std::string detection_event_id;
  std::string apple_id;
  std::string camera_id;
  Verdict verdict = Verdict::Skip;
  std::string reason_code;
  std::string reason;        // human readable, full sentence
  std::string short_reason;  // <= ~24 chars, for the watch face
  std::string policy_version;
  int64_t decided_at_ms = 0;
  int64_t observed_at_ms = 0;
  uint64_t decided_mono_ms = 0;  // monotonic time, for display TTL
  bool repeat_observation = false;
  AppleAttributes attributes;  // retained so harvest records can carry them
};

struct HarvestEvent {
  std::string event_id;
  std::string camera_id;
  std::string apple_id;
  std::string decision_id;  // may be empty if the camera never got a decision
  std::string event_type;
  std::string occurred_at;
  int64_t occurred_at_ms = 0;
  double confirmation_confidence = 0;
};

// A confirmed, persisted harvesting record (one physical apple picked).
struct HarvestRecord {
  std::string record_id;
  std::string harvest_event_id;
  std::string camera_id;
  std::string apple_id;
  std::string decision_id;
  Verdict decision = Verdict::Unknown;  // decision in force when picked
  std::string decision_reason_code;
  bool policy_deviation = false;  // picked although the watch said SKIP
  std::string occurred_at;        // camera (source) timestamp, as received
  int64_t occurred_at_ms = 0;
  int64_t received_at_ms = 0;     // watch clock
  bool watch_clock_valid = true;
  double confirmation_confidence = 0;
  std::string session_id;
  std::string reporting_day;      // YYYY-MM-DD in the configured reporting timezone
  AppleAttributes attributes;     // copied from the detection when known
  std::string policy_version;
};

enum class CameraLink : uint8_t { NeverSeen, Connected, Lost };
enum class HubLink : uint8_t { NotConfigured, Unknown, Connected, Offline, AuthError };

inline const char* camera_link_name(CameraLink c) {
  switch (c) {
    case CameraLink::Connected: return "connected";
    case CameraLink::Lost: return "disconnected";
    default: return "never_seen";
  }
}

inline const char* hub_link_name(HubLink h) {
  switch (h) {
    case HubLink::NotConfigured: return "not_configured";
    case HubLink::Connected: return "connected";
    case HubLink::Offline: return "offline";
    case HubLink::AuthError: return "auth_error";
    default: return "unknown";
  }
}

}  // namespace elma
