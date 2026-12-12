#include "esp_platform.h"

#include <Arduino.h>
#include <LittleFS.h>
#include <esp_http_client.h>
#include <esp_mac.h>
#include <esp_sntp.h>
#include <esp_timer.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <cstdio>

#include "board_config.h"

namespace elma::esp {

// ------------------------------------------------------------------ clock
int64_t EspClock::now_utc_ms() const {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  return static_cast<int64_t>(tv.tv_sec) * 1000 + tv.tv_usec / 1000;
}

uint64_t EspClock::monotonic_ms() const { return static_cast<uint64_t>(esp_timer_get_time() / 1000); }

bool EspClock::wall_time_valid() const {
  return now_utc_ms() > 1735689600000LL;  // 2025-01-01T00:00:00Z
}

void EspClock::start_sntp(const char* server) {
  // UTC only: all stored timestamps are UTC; the reporting day offset is
  // applied by the shared core, not by the C library time zone.
  setenv("TZ", "UTC0", 1);
  tzset();
  esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
  esp_sntp_setservername(0, server);
  esp_sntp_init();
}

// ------------------------------------------------------------------ identity
EspIdentity::EspIdentity(const char* configured_id) {
  if (configured_id && *configured_id) {
    id_ = configured_id;
    return;
  }
  uint8_t mac[6] = {0};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char buf[32];
  std::snprintf(buf, sizeof buf, "elma-watch-%02x%02x%02x", mac[3], mac[4], mac[5]);
  id_ = buf;
}

std::string EspIdentity::hardware_model() const { return board::model_name(); }

// ------------------------------------------------------------------ storage
bool LittleFsStorage::mount(std::string& error) {
  // formatOnFail=true only formats a partition that cannot be mounted (blank
  // or corrupt beyond LittleFS's own power-loss recovery).
  if (!LittleFS.begin(true, "/littlefs", 10, "spiffs")) {
    error = "LittleFS mount failed";
    return false;
  }
  struct stat st;
  if (stat(root().c_str(), &st) != 0 && mkdir(root().c_str(), 0775) != 0) {
    error = "cannot create " + root();
    return false;
  }
  return true;
}

size_t LittleFsStorage::free_bytes() {
  size_t total = LittleFS.totalBytes();
  size_t used = LittleFS.usedBytes();
  // Keep a reserve for LittleFS metadata/copy-on-write blocks.
  const size_t reserve = 64 * 1024;
  return total > used + reserve ? total - used - reserve : 0;
}

bool LittleFsStorage::sync_file(std::FILE* f) {
  if (std::fflush(f) != 0) return false;
  return fsync(fileno(f)) == 0;  // LittleFS commits the file's metadata here
}

bool LittleFsStorage::replace_file(const std::string& from, const std::string& to) {
  // LittleFS rename() atomically replaces an existing destination.
  return std::rename(from.c_str(), to.c_str()) == 0;
}

// ------------------------------------------------------------------ HTTP client
namespace {
struct Sink {
  std::string* out;
  size_t cap;
  bool overflow = false;
};

esp_err_t on_http_event(esp_http_client_event_t* e) {
  if (e->event_id == HTTP_EVENT_ON_DATA && e->user_data) {
    Sink* s = static_cast<Sink*>(e->user_data);
    if (s->out->size() + e->data_len > s->cap) {
      s->overflow = true;
    } else {
      s->out->append(static_cast<const char*>(e->data), e->data_len);
    }
  }
  return ESP_OK;
}
}  // namespace

hal::HttpClientResult EspHttpClient::post_json(const std::string& url, const std::string& body,
                                               const std::vector<hal::HttpHeader>& headers, int timeout_ms,
                                               size_t max_response_bytes) {
  hal::HttpClientResult r;
  Sink sink{&r.body, max_response_bytes};
  esp_http_client_config_t cfg = {};
  cfg.url = url.c_str();
  cfg.method = HTTP_METHOD_POST;
  cfg.timeout_ms = timeout_ms;
  cfg.event_handler = on_http_event;
  cfg.user_data = &sink;
  cfg.disable_auto_redirect = true;
  cfg.keep_alive_enable = false;
  esp_http_client_handle_t c = esp_http_client_init(&cfg);
  if (!c) {
    r.error = "esp_http_client_init failed";
    return r;
  }
  esp_http_client_set_header(c, "Content-Type", "application/json");
  for (const auto& h : headers) esp_http_client_set_header(c, h.name.c_str(), h.value.c_str());
  esp_http_client_set_post_field(c, body.data(), static_cast<int>(body.size()));
  esp_err_t err = esp_http_client_perform(c);
  if (err == ESP_OK) {
    r.transport_ok = !sink.overflow;
    r.status = esp_http_client_get_status_code(c);
    if (sink.overflow) r.error = "response larger than limit";
  } else {
    r.error = esp_err_to_name(err);
  }
  esp_http_client_cleanup(c);
  return r;
}

// ------------------------------------------------------------------ battery
hal::BatteryReading EspBattery::read() {
  hal::BatteryReading b;
#if defined(ELMA_BATTERY_ADC) && ELMA_BATTERY_ADC
  // UNVALIDATED: divider ratio and LiPo curve from vendor documentation.
  uint32_t mv = analogReadMilliVolts(board::kBatteryAdcPin);
  float vbat = mv * board::kBatteryDividerRatio / 1000.0f;
  float pct = (vbat - 3.30f) / (4.15f - 3.30f) * 100.0f;  // coarse linear approximation
  b.available = vbat > 2.5f;  // below that the ADC is reading USB-only power/noise
  b.percent = static_cast<int>(pct < 0 ? 0 : pct > 100 ? 100 : pct);
  b.simulated = false;
#endif
  return b;
}

}  // namespace elma::esp
