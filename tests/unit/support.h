// Shared fakes for the C++ unit tests.
#pragma once

#include <atomic>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>

#include "core/time_util.h"
#include "core/watch_core.h"
#include "platform/desktop_platform.h"

namespace elma::test {

class FakeClock : public hal::Clock {
 public:
  int64_t wall = 0;
  uint64_t mono = 10000;
  bool valid = true;
  FakeClock() { parse_rfc3339_ms("2026-12-12T09:00:00Z", wall); }
  int64_t now_utc_ms() const override { return wall; }
  uint64_t monotonic_ms() const override { return mono; }
  bool wall_time_valid() const override { return valid; }
  void advance(int64_t ms) {
    wall += ms;
    mono += static_cast<uint64_t>(ms);
  }
  std::string iso(int64_t offset_ms = 0) const { return format_rfc3339_ms(wall + offset_ms); }
};

class FakeBattery : public hal::Battery {
 public:
  hal::BatteryReading r{true, true, 87, false};
  hal::BatteryReading read() override { return r; }
};

// Scripted HTTP client: queue responses; records requests.
class FakeHttp : public hal::HttpClient {
 public:
  struct Req {
    std::string url, body;
    std::vector<hal::HttpHeader> headers;
  };
  std::deque<hal::HttpClientResult> responses;
  std::vector<Req> requests;
  // If set, called to build a response from the request (after the queue is empty).
  std::function<hal::HttpClientResult(const Req&)> responder;
  hal::HttpClientResult post_json(const std::string& url, const std::string& body,
                                  const std::vector<hal::HttpHeader>& headers, int, size_t) override {
    requests.push_back({url, body, headers});
    if (!responses.empty()) {
      auto r = responses.front();
      responses.pop_front();
      return r;
    }
    if (responder) return responder(requests.back());
    hal::HttpClientResult r;
    r.error = "no response scripted";
    return r;
  }
};

inline std::string temp_dir(const std::string& name) {
  auto p = std::filesystem::temp_directory_path() / ("elma-test-" + name + "-" + std::to_string(std::rand()));
  std::filesystem::remove_all(p);
  std::filesystem::create_directories(p);
  return p.string();
}

// A complete watch core wired to fakes, re-creatable on the same data dir to
// simulate restarts.
struct Rig {
  std::string dir;
  FakeClock clock;
  FakeBattery battery;
  desktop::StaticIdentity identity{"watch-test", "unit-test", "0.0.0"};
  std::unique_ptr<desktop::DesktopFileSystem> fs;
  std::unique_ptr<WatchCore> core;
  WatchConfig cfg;

  explicit Rig(const std::string& name, WatchConfig c = WatchConfig()) : dir(temp_dir(name)), cfg(c) {
    if (cfg.hub_base_url.empty()) cfg.hub_base_url = "http://hub.test";
    boot();
  }
  void boot() {
    core.reset();
    fs.reset(new desktop::DesktopFileSystem(dir));
    core.reset(new WatchCore(cfg, clock, *fs, identity, battery,
                             std::unique_ptr<DecisionPolicy>(new DemoThresholdPolicy(cfg.policy))));
    core->start();
  }
  Detection detection(const std::string& event_id, const std::string& apple, double ripe = 0.94, double conf = 0.97,
                      bool damaged = false) {
    Detection d;
    d.event_id = event_id;
    d.camera_id = "camera-001";
    d.apple_id = apple;
    d.observed_at = clock.iso();
    d.observed_at_ms = clock.wall;
    d.attributes.ripeness_score.set(ripe);
    d.attributes.detection_confidence.set(conf);
    d.attributes.damage_detected.set(damaged);
    return d;
  }
  HarvestEvent picked(const std::string& event_id, const std::string& apple, const std::string& decision_id,
                      double conf = 0.98) {
    HarvestEvent e;
    e.event_id = event_id;
    e.camera_id = "camera-001";
    e.apple_id = apple;
    e.decision_id = decision_id;
    e.event_type = "apple.picked";
    e.occurred_at = clock.iso();
    e.occurred_at_ms = clock.wall;
    e.confirmation_confidence = conf;
    return e;
  }
};

}  // namespace elma::test
