#include "storage/ledger.h"

#include <ArduinoJson.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/time_util.h"
#include "core/util.h"
#include "protocol/codec.h"

namespace elma {

namespace {
constexpr const char* kRecords = "records.log";
constexpr const char* kRecordsNew = "records.new";
constexpr const char* kAcks = "acks.log";
constexpr const char* kAcksNew = "acks.new";
constexpr const char* kSessions = "sessions.log";
constexpr const char* kState = "state.json";
constexpr size_t kMaxLine = 2048;
constexpr size_t kMinFreeBytes = 8192;

std::string frame_line(const std::string& json) {
  char crc[16];
  std::snprintf(crc, sizeof crc, "\t%08lx\n", static_cast<unsigned long>(crc32(json.data(), json.size())));
  return json + crc;
}

// Returns the JSON part of a framed line if its CRC matches.
bool unframe_line(const std::string& line, std::string& json) {
  size_t tab = line.rfind('\t');
  if (tab == std::string::npos || line.size() - tab != 9) return false;
  json.assign(line, 0, tab);
  unsigned long want = std::strtoul(line.c_str() + tab + 1, nullptr, 16);
  return crc32(json.data(), json.size()) == static_cast<uint32_t>(want);
}
}  // namespace

uint64_t fnv1a64(const std::string& s) {
  uint64_t h = 1469598103934665603ULL;
  for (unsigned char c : s) {
    h ^= c;
    h *= 1099511628211ULL;
  }
  return h;
}

int32_t day_number(const std::string& d) {
  if (d.size() != 10) return 0;
  int y = std::atoi(d.substr(0, 4).c_str());
  int m = std::atoi(d.substr(5, 2).c_str());
  int dd = std::atoi(d.substr(8, 2).c_str());
  if (y < 1970 || m < 1 || m > 12 || dd < 1 || dd > 31) return 0;
  return static_cast<int32_t>(days_from_civil(y, static_cast<unsigned>(m), static_cast<unsigned>(dd)));
}

HarvestLedger::HarvestLedger(hal::FileSystem& fs, size_t max_records, size_t compact_after_acks, size_t retain_acked)
    : fs_(fs), max_records_(max_records), compact_after_acks_(compact_after_acks), retain_acked_(retain_acked) {}

void HarvestLedger::set_fault(const std::string& f) {
  healthy_ = false;
  fault_ = f;
}

bool HarvestLedger::open(const std::string& device_id, std::string& diag) {
  device_id_ = device_id;
  entries_.clear();
  entries_.reserve(max_records_);
  healthy_ = true;
  fault_.clear();
  diag.clear();
  if (!load_state(diag)) return false;
  ++boot_counter_;
  bool needs_rewrite = false;
  if (!load_records(diag, needs_rewrite)) return false;
  load_acks();
  load_sessions();
  if (!save_state()) {
    set_fault("cannot write state.json");
    return false;
  }
  if (needs_rewrite && !rewrite_records(archived_.below_seq)) {
    set_fault("cannot repair records.log");
    return false;
  }
  return healthy_;
}

bool HarvestLedger::load_state(std::string& diag) {
  std::string text;
  if (!fs_.exists(kState)) return true;  // first boot
  if (!fs_.read_all(kState, text, 4096)) {
    set_fault("cannot read state.json");
    return false;
  }
  JsonDocument doc;
  if (deserializeJson(doc, text) || !doc.is<JsonObject>()) {
    // Never silently reset counters: a corrupt state file is a fault.
    set_fault("state.json is corrupt");
    return false;
  }
  boot_counter_ = doc["boot_counter"] | 0u;
  archived_.below_seq = doc["archived"]["below_seq"] | 0u;
  archived_.lifetime = doc["archived"]["lifetime"] | 0ull;
  archived_.day = doc["archived"]["day"] | "";
  archived_.day_count = doc["archived"]["day_count"] | 0u;
  archived_.day_deviations = doc["archived"]["day_deviations"] | 0u;
  archived_.session_id = doc["archived"]["session_id"] | "";
  archived_.session_count = doc["archived"]["session_count"] | 0u;
  archived_.session_deviations = doc["archived"]["session_deviations"] | 0u;
  (void)diag;
  return true;
}

bool HarvestLedger::save_state() {
  JsonDocument doc;
  doc["format"] = 1;
  doc["device_id"] = device_id_;
  doc["boot_counter"] = boot_counter_;
  JsonObject a = doc["archived"].to<JsonObject>();
  a["below_seq"] = archived_.below_seq;
  a["lifetime"] = archived_.lifetime;
  a["day"] = archived_.day;
  a["day_count"] = archived_.day_count;
  a["day_deviations"] = archived_.day_deviations;
  a["session_id"] = archived_.session_id;
  a["session_count"] = archived_.session_count;
  a["session_deviations"] = archived_.session_deviations;
  std::string out;
  serializeJson(doc, out);
  return fs_.write_atomic(kState, out);
}

bool HarvestLedger::load_records(std::string& diag, bool& needs_rewrite) {
  struct Ctx {
    HarvestLedger* self;
    uint32_t corrupt = 0;
    uint32_t max_seq = 0;
    bool overflow = false;
  } ctx{this};
  records_size_ = 0;
  if (fs_.exists(kRecords)) {
    auto fn = [](void* p, long offset, const std::string& line, bool truncated) -> bool {
      Ctx& c = *static_cast<Ctx*>(p);
      std::string json;
      HarvestRecord r;
      uint32_t seq = 0;
      if (truncated || !unframe_line(line, json) || !codec::parse_record_json(json, r, seq) || seq == 0) {
        ++c.corrupt;
        return true;
      }
      c.max_seq = std::max(c.max_seq, seq);
      if (seq < c.self->archived_.below_seq) return true;  // already archived
      if (c.self->entries_.size() >= c.self->max_records_) {
        c.overflow = true;
        return true;
      }
      Entry e{};
      e.event_hash = fnv1a64(r.harvest_event_id);
      e.apple_hash = fnv1a64(r.apple_id);
      e.session_hash = fnv1a64(r.session_id);
      e.seq = seq;
      e.offset = static_cast<uint32_t>(offset);
      e.length = static_cast<uint32_t>(line.size());
      e.day_no = day_number(r.reporting_day);
      e.flags = r.policy_deviation ? kDeviation : 0;
      c.self->entries_.push_back(e);
      return true;
    };
    if (!fs_.for_each_line(kRecords, kMaxLine, fn, &ctx)) {
      set_fault("cannot read records.log");
      return false;
    }
    long size = fs_.file_size(kRecords);
    records_size_ = size > 0 ? static_cast<uint32_t>(size) : 0;
  }
  std::sort(entries_.begin(), entries_.end(), [](const Entry& a, const Entry& b) { return a.seq < b.seq; });
  // Drop duplicate seqs (cannot normally happen; defensive against partial rewrites).
  entries_.erase(std::unique(entries_.begin(), entries_.end(), [](const Entry& a, const Entry& b) { return a.seq == b.seq; }),
                 entries_.end());
  next_seq_ = std::max(ctx.max_seq, archived_.below_seq > 0 ? archived_.below_seq - 1 : 0) + 1;
  if (ctx.corrupt) {
    char buf[96];
    std::snprintf(buf, sizeof buf, "records.log: %lu corrupt/torn line(s) skipped and file repaired; ",
                  static_cast<unsigned long>(ctx.corrupt));
    diag += buf;
    needs_rewrite = true;
  }
  if (ctx.overflow) {
    set_fault("records.log exceeds configured capacity");
    return false;
  }
  return true;
}

void HarvestLedger::load_acks() {
  if (!fs_.exists(kAcks)) return;
  auto fn = [](void* p, long, const std::string& line, bool truncated) -> bool {
    auto* self = static_cast<HarvestLedger*>(p);
    if (truncated || line.size() < 3 || line[0] != 'A' || line[1] != ' ') return true;
    uint32_t seq = static_cast<uint32_t>(std::strtoul(line.c_str() + 2, nullptr, 10));
    if (Entry* e = self->find_seq(seq)) e->flags |= kAcked;
    return true;
  };
  fs_.for_each_line(kAcks, 64, fn, this);
}

void HarvestLedger::load_sessions() {
  session_ = Session{};
  if (!fs_.exists(kSessions)) return;
  auto fn = [](void* p, long, const std::string& line, bool truncated) -> bool {
    auto* s = static_cast<Session*>(p);
    std::string json;
    if (truncated || !unframe_line(line, json)) return true;
    JsonDocument doc;
    if (deserializeJson(doc, json)) return true;
    const char* t = doc["t"] | "";
    const char* id = doc["id"] | "";
    int64_t at = 0;
    parse_rfc3339_ms(doc["at"] | "", at);
    if (std::strcmp(t, "start") == 0) {
      *s = Session{};
      s->id = id;
      s->label = doc["label"] | "";
      s->origin = doc["origin"] | "";
      s->started_ms = at;
      s->active = true;
      s->valid = true;
    } else if (std::strcmp(t, "end") == 0 && s->id == id) {
      s->ended_ms = at;
      s->active = false;
    }
    return true;
  };
  fs_.for_each_line(kSessions, 512, fn, &session_);
}

HarvestLedger::Entry* HarvestLedger::find_seq(uint32_t seq) {
  auto it = std::lower_bound(entries_.begin(), entries_.end(), seq, [](const Entry& e, uint32_t s) { return e.seq < s; });
  return (it != entries_.end() && it->seq == seq) ? &*it : nullptr;
}

std::string HarvestLedger::make_record_id(uint32_t seq) const {
  char buf[16];
  std::snprintf(buf, sizeof buf, "-r%07u", static_cast<unsigned>(seq));
  return device_id_ + buf;
}

bool HarvestLedger::parse_seq(const std::string& record_id, uint32_t& seq) const {
  if (record_id.size() <= device_id_.size() + 2 || record_id.compare(0, device_id_.size(), device_id_) != 0) return false;
  size_t p = device_id_.size();
  if (record_id[p] != '-' || record_id[p + 1] != 'r') return false;
  char* end = nullptr;
  unsigned long v = std::strtoul(record_id.c_str() + p + 2, &end, 10);
  if (!end || *end != '\0' || v == 0) return false;
  seq = static_cast<uint32_t>(v);
  return true;
}

bool HarvestLedger::find_event(const std::string& id, std::string& record_id) const {
  uint64_t h = fnv1a64(id);
  for (const Entry& e : entries_)
    if (e.event_hash == h) {
      record_id = make_record_id(e.seq);
      return true;
    }
  return false;
}

bool HarvestLedger::find_apple(const std::string& id, std::string& record_id) const {
  uint64_t h = fnv1a64(id);
  for (const Entry& e : entries_)
    if (e.apple_hash == h) {
      record_id = make_record_id(e.seq);
      return true;
    }
  return false;
}

HarvestLedger::AppendResult HarvestLedger::append(HarvestRecord& r) {
  if (!healthy_) return AppendResult::IoError;
  if (entries_.size() >= max_records_) compact();
  if (entries_.size() >= max_records_ || fs_.free_bytes() < kMinFreeBytes) return AppendResult::Full;
  uint32_t seq = next_seq_;
  r.record_id = make_record_id(seq);
  std::string line = frame_line(codec::record_json(r, seq));
  if (line.size() > kMaxLine) return AppendResult::IoError;
  if (!fs_.append_durable(kRecords, line)) {
    set_fault("write to records.log failed");
    return AppendResult::IoError;
  }
  Entry e{};
  e.event_hash = fnv1a64(r.harvest_event_id);
  e.apple_hash = fnv1a64(r.apple_id);
  e.session_hash = fnv1a64(r.session_id);
  e.seq = seq;
  e.offset = records_size_;
  e.length = static_cast<uint32_t>(line.size() - 1);
  e.day_no = day_number(r.reporting_day);
  e.flags = r.policy_deviation ? kDeviation : 0;
  entries_.push_back(e);
  records_size_ += static_cast<uint32_t>(line.size());
  ++next_seq_;
  return AppendResult::Ok;
}

HarvestLedger::Counts HarvestLedger::counts(const std::string& today) const {
  Counts c;
  int32_t day = day_number(today);
  uint64_t sh = session_.valid ? fnv1a64(session_.id) : 0;
  c.lifetime = archived_.lifetime + entries_.size();
  for (const Entry& e : entries_) {
    if (e.day_no == day) {
      ++c.day;
      if (e.flags & kDeviation) ++c.day_deviations;
    }
    if (session_.valid && e.session_hash == sh) {
      ++c.session;
      if (e.flags & kDeviation) ++c.session_deviations;
    }
  }
  if (archived_.day == today) {
    c.day += archived_.day_count;
    c.day_deviations += archived_.day_deviations;
  }
  if (session_.valid && archived_.session_id == session_.id) {
    c.session += archived_.session_count;
    c.session_deviations += archived_.session_deviations;
  }
  return c;
}

size_t HarvestLedger::pending() const {
  size_t n = 0;
  for (const Entry& e : entries_)
    if (!(e.flags & (kAcked | kRejected))) ++n;
  return n;
}

size_t HarvestLedger::rejected() const {
  size_t n = 0;
  for (const Entry& e : entries_)
    if ((e.flags & kRejected) && !(e.flags & kAcked)) ++n;
  return n;
}

bool HarvestLedger::collect_pending(size_t max, std::vector<HarvestRecord>& out) {
  out.clear();
  for (const Entry& e : entries_) {
    if (out.size() >= max) break;
    if (e.flags & (kAcked | kRejected)) continue;
    std::string line, json;
    HarvestRecord r;
    uint32_t seq = 0;
    if (!fs_.read_range(kRecords, e.offset, e.length, line) || !unframe_line(line, json) ||
        !codec::parse_record_json(json, r, seq) || seq != e.seq) {
      set_fault("records.log unreadable during sync");
      return false;
    }
    out.push_back(std::move(r));
  }
  return true;
}

size_t HarvestLedger::mark_acked(const std::vector<std::string>& ids) {
  std::string lines;
  std::vector<Entry*> newly;
  for (const std::string& id : ids) {
    uint32_t seq;
    if (!parse_seq(id, seq)) continue;
    Entry* e = find_seq(seq);
    if (!e || (e->flags & kAcked)) continue;
    if (std::find(newly.begin(), newly.end(), e) != newly.end()) continue;
    newly.push_back(e);
    char buf[24];
    std::snprintf(buf, sizeof buf, "A %u\n", static_cast<unsigned>(seq));
    lines += buf;
  }
  if (newly.empty()) return 0;
  // Persist before updating RAM: a crash here only causes a harmless re-send.
  if (!fs_.append_durable(kAcks, lines)) {
    set_fault("write to acks.log failed");
    return 0;
  }
  for (Entry* e : newly) e->flags = static_cast<uint8_t>((e->flags | kAcked) & ~kRejected);
  acks_since_compact_ += newly.size();
  if (acks_since_compact_ >= compact_after_acks_) compact();
  return newly.size();
}

void HarvestLedger::mark_rejected(const std::string& id) {
  uint32_t seq;
  if (!parse_seq(id, seq)) return;
  if (Entry* e = find_seq(seq))
    if (!(e->flags & kAcked)) e->flags |= kRejected;
}

bool HarvestLedger::compact() {
  acks_since_compact_ = 0;
  if (!healthy_ || entries_.empty()) return true;
  // Only an acknowledged PREFIX may be archived, and the newest retain_acked
  // records are kept for duplicate detection.
  size_t limit = entries_.size() > retain_acked_ ? entries_.size() - retain_acked_ : 0;
  size_t n = 0;
  while (n < limit && (entries_[n].flags & kAcked)) ++n;
  if (n == 0) return true;
  // Re-read the archived records' days/sessions to fold them into the counters.
  Archived next = archived_;
  for (size_t i = 0; i < n; ++i) {
    const Entry& e = entries_[i];
    std::string line, json;
    HarvestRecord r;
    uint32_t seq;
    if (!fs_.read_range(kRecords, e.offset, e.length, line) || !unframe_line(line, json) ||
        !codec::parse_record_json(json, r, seq))
      return false;
    ++next.lifetime;
    if (r.reporting_day > next.day) {
      next.day = r.reporting_day;
      next.day_count = 0;
      next.day_deviations = 0;
    }
    if (r.reporting_day == next.day) {
      ++next.day_count;
      if (r.policy_deviation) ++next.day_deviations;
    }
    if (r.session_id != next.session_id) {
      next.session_id = r.session_id;
      next.session_count = 0;
      next.session_deviations = 0;
    }
    ++next.session_count;
    if (r.policy_deviation) ++next.session_deviations;
  }
  next.below_seq = entries_[n - 1].seq + 1;
  // Order matters: state first (records below below_seq are then ignored on
  // replay), then the physical rewrite.
  Archived prev = archived_;
  archived_ = next;
  if (!save_state()) {
    archived_ = prev;
    set_fault("cannot write state.json");
    return false;
  }
  entries_.erase(entries_.begin(), entries_.begin() + static_cast<long>(n));
  return rewrite_records(archived_.below_seq);
}

bool HarvestLedger::rewrite_records(uint32_t below_seq) {
  fs_.remove(kRecordsNew);
  fs_.remove(kAcksNew);
  std::vector<Entry> fresh;
  fresh.reserve(entries_.size());
  uint32_t offset = 0;
  std::string acks;
  for (const Entry& e : entries_) {
    if (e.seq < below_seq) continue;
    std::string line;
    if (!fs_.read_range(kRecords, e.offset, e.length, line)) return false;
    std::string json;
    if (!unframe_line(line, json)) continue;
    line.push_back('\n');
    if (!fs_.append_fast(kRecordsNew, line)) return false;
    Entry n = e;
    n.offset = offset;
    offset += static_cast<uint32_t>(line.size());
    fresh.push_back(n);
    if (e.flags & kAcked) {
      char buf[24];
      std::snprintf(buf, sizeof buf, "A %u\n", static_cast<unsigned>(e.seq));
      acks += buf;
    }
  }
  if (!fs_.append_durable(kRecordsNew, "") || !fs_.write_atomic(kAcksNew, acks)) return false;
  if (!fs_.replace(kRecordsNew, kRecords) || !fs_.replace(kAcksNew, kAcks)) {
    set_fault("cannot replace records.log during compaction");
    return false;
  }
  entries_ = std::move(fresh);
  records_size_ = offset;
  return true;
}

bool HarvestLedger::start_session(const std::string& id, const std::string& label, const std::string& origin,
                                  int64_t now_ms) {
  JsonDocument doc;
  doc["t"] = "start";
  doc["id"] = id;
  doc["label"] = label;
  doc["origin"] = origin;
  doc["at"] = format_rfc3339_ms(now_ms);
  std::string json;
  serializeJson(doc, json);
  if (!fs_.append_durable(kSessions, frame_line(json))) {
    set_fault("write to sessions.log failed");
    return false;
  }
  session_ = Session{};
  session_.id = id;
  session_.label = label;
  session_.origin = origin;
  session_.started_ms = now_ms;
  session_.active = true;
  session_.valid = true;
  return true;
}

bool HarvestLedger::end_session(int64_t now_ms) {
  if (!session_.active) return false;
  JsonDocument doc;
  doc["t"] = "end";
  doc["id"] = session_.id;
  doc["at"] = format_rfc3339_ms(now_ms);
  std::string json;
  serializeJson(doc, json);
  if (!fs_.append_durable(kSessions, frame_line(json))) {
    set_fault("write to sessions.log failed");
    return false;
  }
  session_.active = false;
  session_.ended_ms = now_ms;
  return true;
}

}  // namespace elma
