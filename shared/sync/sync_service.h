// Control-center synchronisation worker.
//
// The platform owns the thread/task and calls step() in a loop, sleeping for
// the returned number of milliseconds. step() performs at most one blocking
// HTTP exchange and never touches the UI.
#pragma once

#include <cstdint>
#include <string>

#include "core/watch_core.h"
#include "hal/hal.h"

namespace elma {

class SyncService {
 public:
  SyncService(WatchCore& core, hal::HttpClient& http, hal::Clock& clock);
  uint32_t step();

  // Exposed for tests.
  uint32_t current_backoff_ms() const { return backoff_ms_; }
  static std::string heartbeat_body(const Snapshot& s);

 private:
  enum class Outcome { Ok, Offline, Auth, Protocol };
  Outcome send_heartbeat(const Snapshot& s);
  Outcome send_batch(size_t& sent);
  void on_failure(Outcome o, const std::string& error, uint64_t now);
  void on_success(uint64_t now);
  uint32_t jitter(uint32_t ms);
  std::vector<hal::HttpHeader> headers() const;

  WatchCore& core_;
  hal::HttpClient& http_;
  hal::Clock& clock_;
  uint64_t next_heartbeat_ = 0;
  uint64_t next_batch_ = 0;
  uint32_t backoff_ms_ = 0;
  uint32_t rng_;
};

}  // namespace elma
