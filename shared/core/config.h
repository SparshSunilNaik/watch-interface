// Runtime configuration of the watch application. Defaults are demonstration
// values; every field can be overridden by the platform (CLI flags on desktop,
// board/secrets configuration on ESP32).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "policy/policy.h"

namespace elma {

struct WatchConfig {
  // ---- camera link
  uint32_t camera_timeout_ms = 5000;        // no camera traffic for this long => disconnected
  uint32_t decision_ttl_ms = 10000;         // actionable decision is hidden after this long
  uint32_t confirmed_display_ms = 2500;     // "+1 PICKED" banner duration
  uint32_t evaluating_timeout_ms = 3000;    // "tracking" hint from heartbeat expires
  int64_t max_observation_age_ms = 15000;   // older observations => SKIP (stale)
  int64_t max_future_skew_ms = 5000;        // tolerated camera clock lead
  double min_confirmation_confidence = 0.5; // lower => harvest event not counted

  // ---- control center
  std::string hub_base_url;   // e.g. http://127.0.0.1:8710 ; empty => sync disabled
  std::string hub_token;      // bearer token for the control center (never committed)
  uint32_t hub_timeout_ms = 3000;
  uint32_t sync_interval_ms = 1500;
  uint32_t heartbeat_interval_ms = 5000;
  uint32_t backoff_min_ms = 1000;
  uint32_t backoff_max_ms = 30000;
  size_t sync_batch_size = 20;
  size_t max_response_bytes = 4096;

  // ---- watch API
  std::string camera_token;   // optional bearer token required from cameras/clients
  size_t max_request_bytes = 4096;

  // ---- storage / reporting
  size_t max_records = 2000;          // hard cap on retained harvest records
  size_t compact_after_acks = 200;    // compaction trigger
  size_t retain_acked_records = 200;  // acknowledged records kept for duplicate detection
                                      // (capped at max_records / 2)
  int32_t reporting_utc_offset_min = 0;  // reporting day = UTC date + offset

  PolicyConfig policy;
};

}  // namespace elma
