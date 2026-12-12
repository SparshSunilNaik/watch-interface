// Durable harvest ledger: the single source of truth for confirmed picks,
// harvesting sessions and the outgoing synchronisation queue.
//
// On-flash layout (all paths relative to the FileSystem root):
//   records.log   one confirmed record per line: <json>\t<crc32-hex>\n (append-only)
//   acks.log      "A <seq>" per record acknowledged by the control center (append-only)
//   sessions.log  session start/end lines (append-only)
//   state.json    boot counter + counters of compacted (archived) records (atomic replace)
//
// RAM holds only a compact index (~48 bytes per record, no strings), so the
// same code fits the ESP32-S3. Full records are re-read from flash when a
// sync batch is built.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/types.h"
#include "hal/hal.h"

namespace elma {

class HarvestLedger {
 public:
  struct Session {
    std::string id;
    std::string label;
    std::string origin;  // "api" | "button" | "auto"
    int64_t started_ms = 0;
    int64_t ended_ms = 0;
    bool active = false;
    bool valid = false;  // false => no session ever recorded
  };
  struct Counts {
    uint64_t lifetime = 0;
    uint32_t day = 0;
    uint32_t day_deviations = 0;
    uint32_t session = 0;
    uint32_t session_deviations = 0;
  };
  enum class AppendResult { Ok, Full, IoError };

  HarvestLedger(hal::FileSystem& fs, size_t max_records, size_t compact_after_acks, size_t retain_acked = 200);

  // Replays all files. Increments and persists the boot counter.
  bool open(const std::string& device_id, std::string& diagnostics);
  bool healthy() const { return healthy_; }
  const std::string& fault() const { return fault_; }
  uint32_t boot_counter() const { return boot_counter_; }

  bool find_event(const std::string& harvest_event_id, std::string& record_id) const;
  bool find_apple(const std::string& apple_id, std::string& record_id) const;

  // Persists the record (durably) before returning Ok. Assigns record_id.
  AppendResult append(HarvestRecord& r);

  // Session counts refer to session() (the active session, or the most recent one).
  Counts counts(const std::string& today) const;

  size_t pending() const;   // not yet acknowledged and not rejected
  size_t rejected() const;  // rejected by the control center (kept, retried after restart)
  size_t retained() const { return entries_.size(); }
  size_t capacity() const { return max_records_; }
  bool collect_pending(size_t max, std::vector<HarvestRecord>& out);
  // Returns the number of records newly marked as acknowledged.
  size_t mark_acked(const std::vector<std::string>& record_ids);
  void mark_rejected(const std::string& record_id);
  bool compact();

  const Session& session() const { return session_; }  // active or most recent
  bool start_session(const std::string& id, const std::string& label, const std::string& origin, int64_t now_ms);
  bool end_session(int64_t now_ms);

 private:
  enum : uint8_t { kAcked = 1, kRejected = 2, kDeviation = 4 };
  struct Entry {
    uint64_t event_hash;
    uint64_t apple_hash;
    uint64_t session_hash;
    uint32_t seq;
    uint32_t offset;
    uint32_t length;
    int32_t day_no;
    uint8_t flags;
  };
  struct Archived {
    uint32_t below_seq = 0;  // records with seq < below_seq are archived (compacted away)
    uint64_t lifetime = 0;
    std::string day;
    uint32_t day_count = 0;
    uint32_t day_deviations = 0;
    std::string session_id;
    uint32_t session_count = 0;
    uint32_t session_deviations = 0;
  };

  bool load_state(std::string& diag);
  bool save_state();
  bool load_records(std::string& diag, bool& needs_rewrite);
  void load_acks();
  void load_sessions();
  Entry* find_seq(uint32_t seq);
  bool parse_seq(const std::string& record_id, uint32_t& seq) const;
  std::string make_record_id(uint32_t seq) const;
  bool rewrite_records(uint32_t below_seq);
  void set_fault(const std::string& f);

  hal::FileSystem& fs_;
  size_t max_records_;
  size_t compact_after_acks_;
  size_t retain_acked_;
  std::string device_id_;
  bool healthy_ = false;
  std::string fault_;
  uint32_t boot_counter_ = 0;
  uint32_t next_seq_ = 1;
  uint32_t records_size_ = 0;
  size_t acks_since_compact_ = 0;
  Archived archived_;
  std::vector<Entry> entries_;  // sorted by seq
  Session session_;
};

uint64_t fnv1a64(const std::string& s);
int32_t day_number(const std::string& yyyy_mm_dd);

}  // namespace elma
