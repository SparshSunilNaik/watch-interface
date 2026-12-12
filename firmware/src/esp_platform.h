// ESP32 implementations of the shared HAL interfaces (shared/hal/hal.h).
#pragma once

#include <string>

#include "hal/hal.h"
#include "storage/stdio_fs.h"

namespace elma::esp {

// Wall clock from SNTP (system time); monotonic clock from esp_timer.
class EspClock : public hal::Clock {
 public:
  int64_t now_utc_ms() const override;
  uint64_t monotonic_ms() const override;
  // Valid once SNTP has set the time (anything before 2025 is "not set").
  bool wall_time_valid() const override;
  static void start_sntp(const char* server);
};

class EspIdentity : public hal::DeviceIdentity {
 public:
  explicit EspIdentity(const char* configured_id);
  std::string device_id() const override { return id_; }
  std::string hardware_model() const override;
  std::string firmware_version() const override { return ELMA_FIRMWARE_VERSION; }

 private:
  std::string id_;
};

// LittleFS mounted through the ESP-IDF VFS at /littlefs: plain stdio works.
class LittleFsStorage : public StdioFileSystem {
 public:
  LittleFsStorage() : StdioFileSystem("/littlefs/elma") {}
  // Mounts the "spiffs"-labelled partition (formats it only if it has never
  // been formatted) and creates the data directory.
  bool mount(std::string& error);
  size_t free_bytes() override;

 protected:
  bool sync_file(std::FILE* f) override;
  bool replace_file(const std::string& from, const std::string& to) override;
};

// Blocking HTTP client on esp_http_client (sync task only).
class EspHttpClient : public hal::HttpClient {
 public:
  hal::HttpClientResult post_json(const std::string& url, const std::string& body,
                                  const std::vector<hal::HttpHeader>& headers, int timeout_ms,
                                  size_t max_response_bytes) override;
};

// Battery gauge. Returns available=false unless ELMA_BATTERY_ADC=1, because
// the ADC conversion has not been validated against real hardware and the
// UI must never show an invented value.
class EspBattery : public hal::Battery {
 public:
  hal::BatteryReading read() override;
};

}  // namespace elma::esp
