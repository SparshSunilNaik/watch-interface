// WatchCore: the platform-independent heart of the harvesting watch.
//
// Thread model: every public method takes an internal mutex, so the HTTP
// server (camera requests), the sync worker and the UI loop may call it from
// different threads/tasks. No method blocks on the network.
#pragma once

#include <array>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "core/config.h"
#include "core/types.h"
#include "hal/hal.h"
#include "policy/policy.h"
#include "storage/ledger.h"

namespace elma {

enum class DecisionClear : uint8_t { None, Expired, CameraLost, Picked, Superseded };

struct Snapshot {
  // identity & clock
  std::string device_id, hardware_model, firmware_version;
  int64_t now_ms = 0;
  uint64_t mono_ms = 0;
  bool clock_valid = true;
  int32_t tz_offset_min = 0;
  std::string reporting_day;
  // storage
  bool storage_ok = true;
  bool storage_full = false;
  std::string storage_fault;
  std::string boot_diagnostics;
  size_t records_retained = 0, records_capacity = 0;
  // camera
  CameraLink camera = CameraLink::NeverSeen;
  std::string camera_id;
  int64_t camera_last_seen_ms = 0;
  uint64_t camera_age_ms = 0;
  bool tracking = false;
  std::string tracking_apple_id;
  // decision currently shown to the farmer
  bool decision_active = false;
  Decision decision;
  uint64_t decision_age_ms = 0;
  DecisionClear last_clear = DecisionClear::None;
  uint64_t clear_age_ms = 0;
  // most recent confirmed pick banner
  bool confirmation_active = false;
  std::string confirmed_apple_id;
  bool confirmed_deviation = false;
  // totals
  HarvestLedger::Counts counts;
  // session
  HarvestLedger::Session session;
  uint32_t session_pick_decisions = 0, session_skip_decisions = 0;
  // control center / sync
  HubLink hub = HubLink::NotConfigured;
  std::string hub_url;
  std::string hub_error;
  size_t pending = 0;
  size_t rejected = 0;
  bool sync_in_progress = false;
  int64_t last_sync_ok_ms = 0;
  uint32_t retry_in_ms = 0;
  uint64_t synced_since_boot = 0;
  // battery
  hal::BatteryReading battery;
  // policy
  std::string policy_version, policy_summary;
  // statistics since boot
  uint32_t detections = 0, decisions_pick = 0, decisions_skip = 0, harvest_events = 0, duplicates = 0,
           invalid_requests = 0;
  uint32_t revision = 0;  // changes whenever user-visible state changes
};

struct DetectionOutcome {
  Decision decision;
  bool replayed = false;
  bool displayed = false;
};

struct HarvestOutcome {
  enum class Status { Recorded, Duplicate, NotCounted, Inconsistent, StorageFull, StorageError };
  Status status = Status::StorageError;
  std::string record_id;
  std::string duplicate_reason;  // DUPLICATE_EVENT | DUPLICATE_APPLE
  std::string message;
  bool policy_deviation = false;
  Verdict decision = Verdict::Unknown;
  bool decision_known = false;
  HarvestLedger::Counts counts;
  std::string session_id;
};

struct SessionOutcome {
  enum class Status { Ok, Conflict, NotFound, NotActive, StorageError };
  Status status = Status::StorageError;
  HarvestLedger::Session session;
  HarvestLedger::Counts counts;
  uint32_t pick_decisions = 0, skip_decisions = 0;
};

struct SyncBatch {
  std::string batch_id;
  std::vector<HarvestRecord> records;
};

class WatchCore {
 public:
  WatchCore(const WatchConfig& cfg, hal::Clock& clock, hal::FileSystem& fs, hal::DeviceIdentity& identity,
            hal::Battery& battery, std::unique_ptr<DecisionPolicy> policy);

  // Opens storage. Returns false on a storage fault (the UI then shows the fault screen).
  bool start();

  const WatchConfig& config() const { return cfg_; }
  std::string device_id() const { return device_id_; }

  // ---- camera-facing operations
  DetectionOutcome on_detection(const Detection& d);
  HarvestOutcome on_harvest(const HarvestEvent& e);
  void on_camera_heartbeat(const std::string& camera_id, bool tracking, const std::string& tracking_apple_id);
  bool find_decision(const std::string& decision_id, Decision& out);
  void note_invalid_request();

  // ---- sessions
  SessionOutcome start_session(const std::string& label, const std::string& origin);
  SessionOutcome end_session(const std::string& session_id);
  SessionOutcome current_session();
  // Button long-press: end the active session, or start a new one.
  void toggle_session_from_ui();

  // ---- sync worker interface
  bool sync_take_batch(size_t max, SyncBatch& out);
  void sync_complete(const std::vector<std::string>& acked, const std::vector<std::string>& rejected);
  void sync_failed();
  void set_hub_status(HubLink link, const std::string& error, uint32_t retry_in_ms);

  // ---- UI / API
  Snapshot snapshot();

 private:
  void update_timers_locked(uint64_t mono);
  void touch_camera_locked(const std::string& camera_id, uint64_t mono);
  Snapshot snapshot_locked();
  std::string today_locked() const;
  std::string new_decision_id_locked();
  std::string new_session_id_locked();
  bool ensure_session_locked();
  const Decision* ring_find_event(const std::string& event_id) const;
  const Decision* ring_find_id(const std::string& id) const;
  const Decision* ring_latest_for_apple(const std::string& apple_id) const;
  void ring_push(const Decision& d);
  void bump() { ++revision_; }

  WatchConfig cfg_;
  hal::Clock& clock_;
  hal::DeviceIdentity& identity_;
  hal::Battery& battery_;
  std::unique_ptr<DecisionPolicy> policy_;
  HarvestLedger ledger_;
  std::string device_id_;
  std::string boot_diag_;
  bool storage_full_ = false;

  mutable std::mutex mu_;
  uint32_t revision_ = 1;
  uint32_t decision_seq_ = 0;
  uint32_t session_seq_ = 0;
  uint32_t batch_seq_ = 0;

  static constexpr size_t kRing = 64;
  std::array<Decision, kRing> ring_{};
  size_t ring_next_ = 0, ring_count_ = 0;

  // camera
  std::string camera_id_;
  uint64_t camera_last_mono_ = 0;
  int64_t camera_last_wall_ = 0;
  bool camera_seen_ = false;
  bool camera_connected_ = false;
  bool tracking_ = false;
  std::string tracking_apple_;
  uint64_t tracking_mono_ = 0;

  // display state
  bool decision_active_ = false;
  Decision active_decision_;
  DecisionClear last_clear_ = DecisionClear::None;
  uint64_t clear_mono_ = 0;
  bool confirmation_active_ = false;
  uint64_t confirmation_mono_ = 0;
  std::string confirmed_apple_;
  bool confirmed_deviation_ = false;

  // session decision counters (RAM; reset when a session starts)
  uint32_t session_pick_decisions_ = 0, session_skip_decisions_ = 0;

  // hub / sync
  HubLink hub_ = HubLink::NotConfigured;
  std::string hub_error_;
  bool sync_in_progress_ = false;
  int64_t last_sync_ok_ms_ = 0;
  uint32_t retry_in_ms_ = 0;
  uint64_t synced_since_boot_ = 0;

  // stats
  uint32_t detections_ = 0, decisions_pick_ = 0, decisions_skip_ = 0, harvest_events_ = 0, duplicates_ = 0,
           invalid_requests_ = 0;
};

}  // namespace elma
