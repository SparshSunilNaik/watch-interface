#include "core/watch_core.h"

#include <algorithm>
#include <cstdio>

#include "core/time_util.h"

namespace elma {

WatchCore::WatchCore(const WatchConfig& cfg, hal::Clock& clock, hal::FileSystem& fs, hal::DeviceIdentity& identity,
                     hal::Battery& battery, std::unique_ptr<DecisionPolicy> policy)
    : cfg_(cfg),
      clock_(clock),
      identity_(identity),
      battery_(battery),
      policy_(std::move(policy)),
      ledger_(fs, cfg.max_records, cfg.compact_after_acks, std::min(cfg.retain_acked_records, cfg.max_records / 2)) {
  device_id_ = identity_.device_id();
  hub_ = cfg_.hub_base_url.empty() ? HubLink::NotConfigured : HubLink::Unknown;
}

bool WatchCore::start() {
  std::lock_guard<std::mutex> lock(mu_);
  bool ok = ledger_.open(device_id_, boot_diag_);
  bump();
  return ok;
}

// ------------------------------------------------------------------ helpers

std::string WatchCore::today_locked() const {
  return reporting_day(clock_.now_utc_ms(), cfg_.reporting_utc_offset_min);
}

std::string WatchCore::new_decision_id_locked() {
  char buf[32];
  std::snprintf(buf, sizeof buf, "dec-%04u-%06u", static_cast<unsigned>(ledger_.boot_counter() % 10000),
                static_cast<unsigned>(++decision_seq_));
  return buf;
}

std::string WatchCore::new_session_id_locked() {
  std::string day = today_locked();
  char buf[48];
  std::snprintf(buf, sizeof buf, "ses-%s%s%s-%04u-%02u", day.substr(0, 4).c_str(), day.substr(5, 2).c_str(),
                day.substr(8, 2).c_str(), static_cast<unsigned>(ledger_.boot_counter() % 10000),
                static_cast<unsigned>(++session_seq_ % 100));
  return buf;
}

const Decision* WatchCore::ring_find_event(const std::string& event_id) const {
  for (size_t i = 0; i < ring_count_; ++i)
    if (ring_[i].detection_event_id == event_id) return &ring_[i];
  return nullptr;
}

const Decision* WatchCore::ring_find_id(const std::string& id) const {
  for (size_t i = 0; i < ring_count_; ++i)
    if (ring_[i].decision_id == id) return &ring_[i];
  return nullptr;
}

const Decision* WatchCore::ring_latest_for_apple(const std::string& apple_id) const {
  const Decision* best = nullptr;
  for (size_t i = 0; i < ring_count_; ++i)
    if (ring_[i].apple_id == apple_id && (!best || ring_[i].decided_mono_ms >= best->decided_mono_ms)) best = &ring_[i];
  return best;
}

void WatchCore::ring_push(const Decision& d) {
  ring_[ring_next_] = d;
  ring_next_ = (ring_next_ + 1) % kRing;
  if (ring_count_ < kRing) ++ring_count_;
}

void WatchCore::touch_camera_locked(const std::string& camera_id, uint64_t mono) {
  if (!camera_connected_ || camera_id_ != camera_id) bump();
  camera_id_ = camera_id;
  camera_last_mono_ = mono;
  camera_last_wall_ = clock_.now_utc_ms();
  camera_seen_ = true;
  camera_connected_ = true;
}

void WatchCore::update_timers_locked(uint64_t mono) {
  if (camera_connected_ && mono - camera_last_mono_ > cfg_.camera_timeout_ms) {
    camera_connected_ = false;
    tracking_ = false;
    if (decision_active_) {
      // Never leave an actionable decision on screen without a live camera.
      decision_active_ = false;
      last_clear_ = DecisionClear::CameraLost;
      clear_mono_ = mono;
    }
    bump();
  }
  if (decision_active_ && mono - active_decision_.decided_mono_ms > cfg_.decision_ttl_ms) {
    decision_active_ = false;
    last_clear_ = DecisionClear::Expired;
    clear_mono_ = mono;
    bump();
  }
  if (tracking_ && mono - tracking_mono_ > cfg_.evaluating_timeout_ms) {
    tracking_ = false;
    bump();
  }
  if (confirmation_active_ && mono - confirmation_mono_ > cfg_.confirmed_display_ms) {
    confirmation_active_ = false;
    bump();
  }
}

bool WatchCore::ensure_session_locked() {
  if (ledger_.session().active) return true;
  if (!ledger_.start_session(new_session_id_locked(), "", "auto", clock_.now_utc_ms())) return false;
  session_pick_decisions_ = session_skip_decisions_ = 0;
  bump();
  return true;
}

void WatchCore::note_invalid_request() {
  std::lock_guard<std::mutex> lock(mu_);
  ++invalid_requests_;
}

// ------------------------------------------------------------------ camera

void WatchCore::on_camera_heartbeat(const std::string& camera_id, bool tracking, const std::string& apple) {
  std::lock_guard<std::mutex> lock(mu_);
  uint64_t mono = clock_.monotonic_ms();
  touch_camera_locked(camera_id, mono);
  if (tracking) {
    if (!tracking_ || tracking_apple_ != apple) bump();
    tracking_ = true;
    tracking_apple_ = apple;
    tracking_mono_ = mono;
  } else if (tracking_) {
    tracking_ = false;
    bump();
  }
  update_timers_locked(mono);
}

DetectionOutcome WatchCore::on_detection(const Detection& d) {
  std::lock_guard<std::mutex> lock(mu_);
  uint64_t mono = clock_.monotonic_ms();
  int64_t now = clock_.now_utc_ms();
  touch_camera_locked(d.camera_id, mono);
  update_timers_locked(mono);
  ++detections_;

  DetectionOutcome out;
  // 1. Idempotent retry of the same detection event => same decision.
  if (const Decision* prev = ring_find_event(d.event_id)) {
    out.decision = *prev;
    out.replayed = true;
    return out;
  }

  Decision dec;
  dec.decision_id = new_decision_id_locked();
  dec.detection_event_id = d.event_id;
  dec.apple_id = d.apple_id;
  dec.camera_id = d.camera_id;
  dec.policy_version = policy_->version();
  dec.decided_at_ms = now;
  dec.decided_mono_ms = mono;
  dec.observed_at_ms = d.observed_at_ms;
  dec.attributes = d.attributes;

  const Decision* latest = ring_latest_for_apple(d.apple_id);
  dec.repeat_observation = latest != nullptr;
  std::string existing_record;
  bool display = true;

  if (ledger_.find_apple(d.apple_id, existing_record)) {
    // 2. Apple already harvested: never ask to pick it again.
    dec.verdict = Verdict::Skip;
    dec.reason_code = reason::kAlreadyHarvested;
    dec.reason = "Apple already recorded as harvested (" + existing_record + ")";
    dec.short_reason = "Already picked";
  } else if (latest && d.observed_at_ms < latest->observed_at_ms) {
    // 3. Out-of-order: an older observation must not override a newer one.
    dec.verdict = Verdict::Skip;
    dec.reason_code = reason::kSuperseded;
    dec.reason = "Older than the latest observation of this apple (" + latest->decision_id + ")";
    dec.short_reason = "Superseded";
    display = false;
  } else if (clock_.wall_time_valid() && (now - d.observed_at_ms > cfg_.max_observation_age_ms ||
                                          d.observed_at_ms - now > cfg_.max_future_skew_ms)) {
    // 4. Stale (or impossible future) observation.
    dec.verdict = Verdict::Skip;
    dec.reason_code = reason::kStale;
    dec.reason = "Observation timestamp outside the accepted window";
    dec.short_reason = "Data too old";
    display = false;
  } else {
    // 5. The replaceable policy decides.
    PolicyResult r = policy_->evaluate(d.attributes);
    dec.verdict = r.verdict;
    dec.reason_code = r.reason_code;
    dec.reason = r.reason;
    dec.short_reason = r.short_reason;
  }

  if (dec.verdict == Verdict::Pick) {
    ++decisions_pick_;
    ++session_pick_decisions_;
  } else {
    ++decisions_skip_;
    ++session_skip_decisions_;
  }
  ring_push(dec);
  if (display) {
    active_decision_ = dec;
    decision_active_ = true;
    tracking_ = false;
    confirmation_active_ = false;
    last_clear_ = DecisionClear::None;
    bump();
  }
  out.decision = dec;
  out.displayed = display;
  return out;
}

HarvestOutcome WatchCore::on_harvest(const HarvestEvent& e) {
  std::lock_guard<std::mutex> lock(mu_);
  uint64_t mono = clock_.monotonic_ms();
  int64_t now = clock_.now_utc_ms();
  touch_camera_locked(e.camera_id, mono);
  update_timers_locked(mono);
  ++harvest_events_;

  HarvestOutcome out;
  out.session_id = ledger_.session().id;
  if (!ledger_.healthy()) {
    out.status = HarvestOutcome::Status::StorageError;
    out.message = "Watch storage fault: " + ledger_.fault();
    return out;
  }
  // 1. Duplicate delivery of the same confirmation.
  if (ledger_.find_event(e.event_id, out.record_id)) {
    ++duplicates_;
    out.status = HarvestOutcome::Status::Duplicate;
    out.duplicate_reason = "DUPLICATE_EVENT";
    out.message = "Harvest event already recorded";
    out.counts = ledger_.counts(today_locked());
    return out;
  }
  // 2. Same physical apple confirmed again under a different event id.
  if (ledger_.find_apple(e.apple_id, out.record_id)) {
    ++duplicates_;
    out.status = HarvestOutcome::Status::Duplicate;
    out.duplicate_reason = "DUPLICATE_APPLE";
    out.message = "Apple already recorded as harvested";
    out.counts = ledger_.counts(today_locked());
    return out;
  }
  // 3. Decision consistency.
  const Decision* dec = nullptr;
  if (!e.decision_id.empty()) {
    dec = ring_find_id(e.decision_id);
    if (dec && dec->apple_id != e.apple_id) {
      out.status = HarvestOutcome::Status::Inconsistent;
      out.message = "decision_id " + e.decision_id + " belongs to apple " + dec->apple_id + ", not " + e.apple_id;
      return out;
    }
  } else {
    dec = ring_latest_for_apple(e.apple_id);
  }
  // 4. Confirmation quality.
  if (e.confirmation_confidence < cfg_.min_confirmation_confidence) {
    out.status = HarvestOutcome::Status::NotCounted;
    out.message = "confirmation_confidence below configured minimum; not counted";
    out.counts = ledger_.counts(today_locked());
    return out;
  }
  if (!ensure_session_locked()) {
    out.status = HarvestOutcome::Status::StorageError;
    out.message = "Watch storage fault: " + ledger_.fault();
    return out;
  }

  HarvestRecord r;
  r.harvest_event_id = e.event_id;
  r.camera_id = e.camera_id;
  r.apple_id = e.apple_id;
  r.decision_id = dec ? dec->decision_id : e.decision_id;
  r.decision = dec ? dec->verdict : Verdict::Unknown;
  r.decision_reason_code = dec ? dec->reason_code : "";
  r.policy_deviation = dec && dec->verdict == Verdict::Skip;
  r.policy_version = dec ? dec->policy_version : policy_->version();
  r.occurred_at = e.occurred_at;
  r.occurred_at_ms = e.occurred_at_ms;
  r.received_at_ms = now;
  r.watch_clock_valid = clock_.wall_time_valid();
  r.confirmation_confidence = e.confirmation_confidence;
  r.session_id = ledger_.session().id;
  r.reporting_day = today_locked();
  if (dec) r.attributes = dec->attributes;

  HarvestLedger::AppendResult res = ledger_.append(r);
  if (res == HarvestLedger::AppendResult::Full) {
    storage_full_ = true;
    bump();
    out.status = HarvestOutcome::Status::StorageFull;
    out.message = "Watch storage full: unsynchronised records fill the queue; retry after sync";
    return out;
  }
  if (res != HarvestLedger::AppendResult::Ok) {
    bump();
    out.status = HarvestOutcome::Status::StorageError;
    out.message = "Watch storage fault: " + ledger_.fault();
    return out;
  }
  storage_full_ = false;
  out.status = HarvestOutcome::Status::Recorded;
  out.record_id = r.record_id;
  out.policy_deviation = r.policy_deviation;
  out.decision = r.decision;
  out.decision_known = dec != nullptr;
  out.counts = ledger_.counts(r.reporting_day);
  out.session_id = r.session_id;

  if (decision_active_ && active_decision_.apple_id == e.apple_id) {
    decision_active_ = false;
    last_clear_ = DecisionClear::Picked;
    clear_mono_ = mono;
  }
  confirmation_active_ = true;
  confirmation_mono_ = mono;
  confirmed_apple_ = e.apple_id;
  confirmed_deviation_ = r.policy_deviation;
  bump();
  return out;
}

bool WatchCore::find_decision(const std::string& id, Decision& out) {
  std::lock_guard<std::mutex> lock(mu_);
  if (const Decision* d = ring_find_id(id)) {
    out = *d;
    return true;
  }
  return false;
}

// ------------------------------------------------------------------ sessions

SessionOutcome WatchCore::current_session() {
  std::lock_guard<std::mutex> lock(mu_);
  SessionOutcome out;
  out.session = ledger_.session();
  out.status = out.session.valid ? SessionOutcome::Status::Ok : SessionOutcome::Status::NotFound;
  out.counts = ledger_.counts(today_locked());
  out.pick_decisions = session_pick_decisions_;
  out.skip_decisions = session_skip_decisions_;
  return out;
}

SessionOutcome WatchCore::start_session(const std::string& label, const std::string& origin) {
  std::lock_guard<std::mutex> lock(mu_);
  SessionOutcome out;
  if (ledger_.session().active) {
    out.status = SessionOutcome::Status::Conflict;
    out.session = ledger_.session();
    return out;
  }
  if (!ledger_.start_session(new_session_id_locked(), label, origin, clock_.now_utc_ms())) {
    out.status = SessionOutcome::Status::StorageError;
    bump();
    return out;
  }
  session_pick_decisions_ = session_skip_decisions_ = 0;
  bump();
  out.status = SessionOutcome::Status::Ok;
  out.session = ledger_.session();
  out.counts = ledger_.counts(today_locked());
  return out;
}

SessionOutcome WatchCore::end_session(const std::string& id) {
  std::lock_guard<std::mutex> lock(mu_);
  SessionOutcome out;
  const HarvestLedger::Session& s = ledger_.session();
  if (!s.valid || s.id != id) {
    out.status = SessionOutcome::Status::NotFound;
    return out;
  }
  if (!s.active) {
    out.status = SessionOutcome::Status::NotActive;
    out.session = s;
    return out;
  }
  if (!ledger_.end_session(clock_.now_utc_ms())) {
    out.status = SessionOutcome::Status::StorageError;
    bump();
    return out;
  }
  bump();
  out.status = SessionOutcome::Status::Ok;
  out.session = ledger_.session();
  out.counts = ledger_.counts(today_locked());
  out.pick_decisions = session_pick_decisions_;
  out.skip_decisions = session_skip_decisions_;
  return out;
}

void WatchCore::toggle_session_from_ui() {
  std::string active_id;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (ledger_.session().active) active_id = ledger_.session().id;
  }
  if (!active_id.empty())
    end_session(active_id);
  else
    start_session("", "button");
}

// ------------------------------------------------------------------ sync

bool WatchCore::sync_take_batch(size_t max, SyncBatch& out) {
  std::lock_guard<std::mutex> lock(mu_);
  out.records.clear();
  if (!ledger_.healthy() || !ledger_.collect_pending(max, out.records) || out.records.empty()) return false;
  char buf[40];
  std::snprintf(buf, sizeof buf, "batch-%04u-%06u", static_cast<unsigned>(ledger_.boot_counter() % 10000),
                static_cast<unsigned>(++batch_seq_));
  out.batch_id = buf;
  if (!sync_in_progress_) bump();
  sync_in_progress_ = true;
  return true;
}

void WatchCore::sync_complete(const std::vector<std::string>& acked, const std::vector<std::string>& rejected) {
  std::lock_guard<std::mutex> lock(mu_);
  synced_since_boot_ += ledger_.mark_acked(acked);
  for (const std::string& id : rejected) ledger_.mark_rejected(id);
  sync_in_progress_ = false;
  last_sync_ok_ms_ = clock_.now_utc_ms();
  if (storage_full_ && ledger_.retained() < ledger_.capacity()) storage_full_ = false;
  bump();
}

void WatchCore::sync_failed() {
  std::lock_guard<std::mutex> lock(mu_);
  if (sync_in_progress_) bump();
  sync_in_progress_ = false;
}

void WatchCore::set_hub_status(HubLink link, const std::string& error, uint32_t retry_in_ms) {
  std::lock_guard<std::mutex> lock(mu_);
  if (hub_ != link || hub_error_ != error) bump();
  hub_ = link;
  hub_error_ = error;
  retry_in_ms_ = retry_in_ms;
  if (link == HubLink::Connected && last_sync_ok_ms_ == 0) last_sync_ok_ms_ = clock_.now_utc_ms();
}

// ------------------------------------------------------------------ snapshot

Snapshot WatchCore::snapshot() {
  std::lock_guard<std::mutex> lock(mu_);
  update_timers_locked(clock_.monotonic_ms());
  return snapshot_locked();
}

Snapshot WatchCore::snapshot_locked() {
  Snapshot s;
  uint64_t mono = clock_.monotonic_ms();
  s.device_id = device_id_;
  s.hardware_model = identity_.hardware_model();
  s.firmware_version = identity_.firmware_version();
  s.now_ms = clock_.now_utc_ms();
  s.mono_ms = mono;
  s.clock_valid = clock_.wall_time_valid();
  s.tz_offset_min = cfg_.reporting_utc_offset_min;
  s.reporting_day = today_locked();

  s.storage_ok = ledger_.healthy();
  s.storage_fault = ledger_.fault();
  s.storage_full = storage_full_;
  s.boot_diagnostics = boot_diag_;
  s.records_retained = ledger_.retained();
  s.records_capacity = ledger_.capacity();

  s.camera = !camera_seen_ ? CameraLink::NeverSeen : (camera_connected_ ? CameraLink::Connected : CameraLink::Lost);
  s.camera_id = camera_id_;
  s.camera_last_seen_ms = camera_last_wall_;
  s.camera_age_ms = camera_seen_ ? mono - camera_last_mono_ : 0;
  s.tracking = tracking_;
  s.tracking_apple_id = tracking_apple_;

  s.decision_active = decision_active_;
  if (decision_active_) {
    s.decision = active_decision_;
    s.decision_age_ms = mono - active_decision_.decided_mono_ms;
  }
  s.last_clear = last_clear_;
  s.clear_age_ms = last_clear_ == DecisionClear::None ? 0 : mono - clear_mono_;

  s.confirmation_active = confirmation_active_;
  s.confirmed_apple_id = confirmed_apple_;
  s.confirmed_deviation = confirmed_deviation_;

  s.counts = ledger_.counts(s.reporting_day);
  s.session = ledger_.session();
  s.session_pick_decisions = session_pick_decisions_;
  s.session_skip_decisions = session_skip_decisions_;

  s.hub = hub_;
  s.hub_url = cfg_.hub_base_url;
  s.hub_error = hub_error_;
  s.pending = ledger_.pending();
  s.rejected = ledger_.rejected();
  s.sync_in_progress = sync_in_progress_;
  s.last_sync_ok_ms = last_sync_ok_ms_;
  s.retry_in_ms = retry_in_ms_;
  s.synced_since_boot = synced_since_boot_;

  s.battery = battery_.read();
  s.policy_version = policy_->version();
  s.policy_summary = policy_->describe();

  s.detections = detections_;
  s.decisions_pick = decisions_pick_;
  s.decisions_skip = decisions_skip_;
  s.harvest_events = harvest_events_;
  s.duplicates = duplicates_;
  s.invalid_requests = invalid_requests_;
  s.revision = revision_;
  return s;
}

}  // namespace elma
