// Desktop (Windows) implementations of the HAL interfaces.
#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <thread>

#include "hal/hal.h"
#include "protocol/api_router.h"
#include "storage/stdio_fs.h"

namespace elma::desktop {

class DesktopClock final : public hal::Clock {
 public:
  DesktopClock() : start_(std::chrono::steady_clock::now()) {}
  int64_t now_utc_ms() const override;
  uint64_t monotonic_ms() const override;
  bool wall_time_valid() const override { return true; }

 private:
  std::chrono::steady_clock::time_point start_;
};

class DesktopFileSystem final : public StdioFileSystem {
 public:
  explicit DesktopFileSystem(const std::string& root);
  size_t free_bytes() override;
  // Test hook: pretend the disk is nearly full.
  void set_free_bytes_override(size_t v) { free_override_ = v; }

 protected:
  bool sync_file(std::FILE* f) override;
  bool replace_file(const std::string& from, const std::string& to) override;

 private:
  size_t free_override_ = 0;
};

// Simulated battery: values are ALWAYS flagged simulated=true so the UI labels them.
class SimulatedBattery final : public hal::Battery {
 public:
  SimulatedBattery(bool enabled, int start_percent) : enabled_(enabled), start_(start_percent) {}
  hal::BatteryReading read() override;

 private:
  bool enabled_;
  int start_;
  std::chrono::steady_clock::time_point t0_ = std::chrono::steady_clock::now();
};

class StaticIdentity final : public hal::DeviceIdentity {
 public:
  StaticIdentity(std::string id, std::string model, std::string fw)
      : id_(std::move(id)), model_(std::move(model)), fw_(std::move(fw)) {}
  std::string device_id() const override { return id_; }
  std::string hardware_model() const override { return model_; }
  std::string firmware_version() const override { return fw_; }

 private:
  std::string id_, model_, fw_;
};

class HttplibClient final : public hal::HttpClient {
 public:
  hal::HttpClientResult post_json(const std::string& url, const std::string& body,
                                  const std::vector<hal::HttpHeader>& headers, int timeout_ms,
                                  size_t max_response_bytes) override;
};

// Extra routes that only exist on the simulator (screenshots, virtual buttons).
struct DebugRoute {
  std::string method;
  std::string path;
  std::function<HttpResponse(const HttpRequest&)> handler;
};

class HttplibServer {
 public:
  HttplibServer(ApiRouter& router, size_t max_body);
  ~HttplibServer();
  void add_debug_route(DebugRoute r);
  // Binds and starts serving on a background thread. Returns false if the
  // address/port cannot be bound.
  bool start(const std::string& host, int port);
  void stop();

 private:
  bool bind_and_listen(const std::string& host, int port);
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

bool ensure_directory(const std::string& path);

}  // namespace elma::desktop
