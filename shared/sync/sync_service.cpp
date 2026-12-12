#include "sync/sync_service.h"

#include <ArduinoJson.h>

#include <algorithm>

#include "core/time_util.h"
#include "protocol/codec.h"
#include "storage/ledger.h"

namespace elma {

SyncService::SyncService(WatchCore& core, hal::HttpClient& http, hal::Clock& clock)
    : core_(core), http_(http), clock_(clock) {
  rng_ = static_cast<uint32_t>(fnv1a64(core.device_id())) | 1u;
}

uint32_t SyncService::jitter(uint32_t ms) {
  // +/-20 % deterministic jitter (xorshift) so a fleet does not retry in lock-step.
  rng_ ^= rng_ << 13;
  rng_ ^= rng_ >> 17;
  rng_ ^= rng_ << 5;
  int32_t span = static_cast<int32_t>(ms / 5);
  if (span <= 0) return ms;
  int32_t delta = static_cast<int32_t>(rng_ % static_cast<uint32_t>(2 * span + 1)) - span;
  return static_cast<uint32_t>(static_cast<int32_t>(ms) + delta);
}

std::vector<hal::HttpHeader> SyncService::headers() const {
  std::vector<hal::HttpHeader> h;
  h.push_back({"Content-Type", "application/json"});
  h.push_back({"X-Elma-Device-Id", core_.device_id()});
  h.push_back({"X-Elma-Schema-Version", kSchemaVersion});
  if (!core_.config().hub_token.empty()) h.push_back({"Authorization", "Bearer " + core_.config().hub_token});
  return h;
}

std::string SyncService::heartbeat_body(const Snapshot& s) {
  JsonDocument doc;
  doc["schema_version"] = kSchemaVersion;
  doc["device_id"] = s.device_id;
  doc["sent_at"] = format_rfc3339_ms(s.now_ms);
  doc["hardware_model"] = s.hardware_model;
  doc["firmware_version"] = s.firmware_version;
  doc["watch_clock_valid"] = s.clock_valid;
  doc["policy_version"] = s.policy_version;
  doc["storage_ok"] = s.storage_ok && !s.storage_full;
  JsonObject cam = doc["camera"].to<JsonObject>();
  cam["status"] = camera_link_name(s.camera);
  if (!s.camera_id.empty()) cam["camera_id"] = s.camera_id;
  if (s.camera_last_seen_ms) cam["last_seen_at"] = format_rfc3339_ms(s.camera_last_seen_ms);
  JsonObject sync = doc["sync"].to<JsonObject>();
  sync["pending"] = s.pending;
  sync["rejected"] = s.rejected;
  if (s.last_sync_ok_ms) sync["last_success_at"] = format_rfc3339_ms(s.last_sync_ok_ms);
  JsonObject t = doc["totals"].to<JsonObject>();
  t["reporting_day"] = s.reporting_day;
  t["today"] = s.counts.day;
  t["session"] = s.counts.session;
  t["lifetime"] = s.counts.lifetime;
  t["today_policy_deviations"] = s.counts.day_deviations;
  JsonObject ses = doc["session"].to<JsonObject>();
  if (s.session.valid) {
    ses["session_id"] = s.session.id;
    ses["active"] = s.session.active;
    ses["started_at"] = format_rfc3339_ms(s.session.started_ms);
    ses["pick_decisions"] = s.session_pick_decisions;
    ses["skip_decisions"] = s.session_skip_decisions;
  } else {
    ses["active"] = false;
  }
  JsonObject bat = doc["battery"].to<JsonObject>();
  bat["available"] = s.battery.available;
  if (s.battery.available) {
    bat["percent"] = s.battery.percent;
    bat["simulated"] = s.battery.simulated;
  }
  if (s.decision_active) {
    JsonObject d = doc["current_decision"].to<JsonObject>();
    d["decision_id"] = s.decision.decision_id;
    d["apple_id"] = s.decision.apple_id;
    d["decision"] = verdict_name(s.decision.verdict);
    d["reason_code"] = s.decision.reason_code;
  } else {
    doc["current_decision"] = nullptr;
  }
  std::string out;
  serializeJson(doc, out);
  return out;
}

SyncService::Outcome SyncService::send_heartbeat(const Snapshot& s) {
  const WatchConfig& c = core_.config();
  hal::HttpClientResult r = http_.post_json(c.hub_base_url + "/api/v1/devices/heartbeat", heartbeat_body(s), headers(),
                                            static_cast<int>(c.hub_timeout_ms), c.max_response_bytes);
  if (!r.transport_ok) return Outcome::Offline;
  if (r.status == 401 || r.status == 403) return Outcome::Auth;
  if (r.status >= 500) return Outcome::Offline;
  if (r.status < 200 || r.status >= 300) return Outcome::Protocol;
  return Outcome::Ok;
}

SyncService::Outcome SyncService::send_batch(size_t& sent) {
  const WatchConfig& c = core_.config();
  SyncBatch batch;
  sent = 0;
  if (!core_.sync_take_batch(c.sync_batch_size, batch)) return Outcome::Ok;
  std::string body = codec::batch_body(core_.device_id(), batch.batch_id, format_rfc3339_ms(clock_.now_utc_ms()),
                                       batch.records);
  hal::HttpClientResult r = http_.post_json(c.hub_base_url + "/api/v1/harvest/batches", body, headers(),
                                            static_cast<int>(c.hub_timeout_ms), c.max_response_bytes);
  if (!r.transport_ok || r.status >= 500) {
    core_.sync_failed();
    return Outcome::Offline;
  }
  if (r.status == 401 || r.status == 403) {
    core_.sync_failed();
    return Outcome::Auth;
  }
  codec::BatchAck ack;
  std::string err;
  if (r.status < 200 || r.status >= 300 || !codec::parse_batch_ack(r.body, ack, err) || ack.batch_id != batch.batch_id) {
    // Malformed or mismatching acknowledgement: nothing is marked as synced.
    core_.sync_failed();
    return Outcome::Protocol;
  }
  // Only ids that were actually part of this batch are honoured.
  auto in_batch = [&](const std::string& id) {
    return std::any_of(batch.records.begin(), batch.records.end(),
                       [&](const HarvestRecord& rec) { return rec.record_id == id; });
  };
  std::vector<std::string> acked, rejected;
  for (auto& id : ack.accepted)
    if (in_batch(id)) acked.push_back(id);
  for (auto& id : ack.duplicates)
    if (in_batch(id)) acked.push_back(id);
  for (auto& rej : ack.rejected)
    if (in_batch(rej.record_id)) rejected.push_back(rej.record_id);
  core_.sync_complete(acked, rejected);
  sent = batch.records.size();
  return Outcome::Ok;
}

void SyncService::on_success(uint64_t) { backoff_ms_ = 0; }

void SyncService::on_failure(Outcome o, const std::string& error, uint64_t now) {
  const WatchConfig& c = core_.config();
  backoff_ms_ = backoff_ms_ == 0 ? c.backoff_min_ms : std::min<uint32_t>(c.backoff_max_ms, backoff_ms_ * 2);
  uint32_t wait = jitter(backoff_ms_);
  next_batch_ = now + wait;
  next_heartbeat_ = now + wait;
  core_.set_hub_status(o == Outcome::Auth ? HubLink::AuthError : HubLink::Offline, error, wait);
}

uint32_t SyncService::step() {
  const WatchConfig& c = core_.config();
  if (c.hub_base_url.empty()) {
    core_.set_hub_status(HubLink::NotConfigured, "", 0);
    return 1000;
  }
  uint64_t now = clock_.monotonic_ms();

  if (now >= next_heartbeat_) {
    Snapshot s = core_.snapshot();
    Outcome o = send_heartbeat(s);
    now = clock_.monotonic_ms();
    if (o != Outcome::Ok) {
      on_failure(o, o == Outcome::Auth ? "control center rejected credentials"
                                       : (o == Outcome::Protocol ? "unexpected heartbeat response" : "unreachable"),
                 now);
      return 100;
    }
    on_success(now);
    core_.set_hub_status(HubLink::Connected, "", 0);
    next_heartbeat_ = now + c.heartbeat_interval_ms;
  }

  if (now >= next_batch_) {
    size_t sent = 0;
    Outcome o = send_batch(sent);
    now = clock_.monotonic_ms();
    if (o != Outcome::Ok) {
      on_failure(o, o == Outcome::Auth ? "control center rejected credentials"
                                       : (o == Outcome::Protocol ? "malformed acknowledgement" : "unreachable"),
                 now);
      return 100;
    }
    on_success(now);
    if (sent > 0) {
      core_.set_hub_status(HubLink::Connected, "", 0);
      next_batch_ = now;  // drain the queue promptly
      // Report the new queue state right away once everything is uploaded,
      // so the control center does not show a stale "queued" count.
      if (core_.snapshot().pending == 0) next_heartbeat_ = now;
    } else {
      next_batch_ = now + c.sync_interval_ms;
    }
  }
  return 100;
}

}  // namespace elma
