// Elma harvesting watch - ESP32-S3 firmware entry point.
//
// Wires the ESP32 adapters (display, inputs, LittleFS, Wi-Fi, SNTP,
// esp_http_server, esp_http_client) to the SAME shared application code the
// Windows simulator runs: WatchCore, DemoThresholdPolicy, HarvestLedger,
// ApiRouter, SyncService and the LVGL WatchUi.
//
// Task layout:
//   Arduino loop task (core 1)  - LVGL, UI, buttons        (only task touching LVGL)
//   httpd task                  - watch API -> ApiRouter -> WatchCore (mutex)
//   elma-sync task (core 0)     - SyncService -> control center
//
// Not validated on physical hardware. See docs/PORTING.md.
#include <Arduino.h>
#include <WiFi.h>
#include <lvgl.h>

#include <memory>
#include <string>

#include "api_server.h"
#include "board_config.h"
#include "core/watch_core.h"
#include "display.h"
#include "esp_platform.h"
#include "input.h"
#include "protocol/api_router.h"
#include "sync/sync_service.h"
#include "ui/watch_ui.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#warning "firmware/include/secrets.h not found - building with secrets.example.h (no Wi-Fi, no control center)"
#include "secrets.example.h"
#endif

using namespace elma;

namespace {

esp::EspClock g_clock;
esp::LittleFsStorage g_fs;
esp::EspBattery g_battery;
esp::EspHttpClient g_http;
esp::Display g_display;
esp::Inputs g_inputs;
std::unique_ptr<esp::EspIdentity> g_identity;
std::unique_ptr<WatchCore> g_core;
std::unique_ptr<ApiRouter> g_router;
std::unique_ptr<esp::ApiServer> g_server;
std::unique_ptr<SyncService> g_sync;
std::unique_ptr<ui::WatchUi> g_ui;
ui::UiStatusBoard g_board;
uint32_t g_boot_ms = 0;
bool g_boot_finished = false;
std::string g_shown_address;

uint32_t lv_tick() { return millis(); }

void sync_task(void*) {
  for (;;) {
    uint32_t wait = g_sync->step();
    vTaskDelay(pdMS_TO_TICKS(wait < 20 ? 20 : wait));
  }
}

WatchConfig make_config() {
  WatchConfig c;
  c.hub_base_url = ELMA_HUB_URL;
  while (!c.hub_base_url.empty() && c.hub_base_url.back() == '/') c.hub_base_url.pop_back();
  c.hub_token = ELMA_HUB_TOKEN;
  c.camera_token = ELMA_CAMERA_TOKEN;
  c.reporting_utc_offset_min = ELMA_TZ_OFFSET_MIN;
  // ~7.9 MB LittleFS partition; a record line is ~0.7 KB. Keep a wide margin.
  c.max_records = 4000;
  return c;
}

void start_wifi() {
  if (std::string(ELMA_WIFI_SSID).empty()) {
    Serial.println("[elma] Wi-Fi not configured (secrets.h)");
    return;
  }
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);  // lower latency for camera requests; costs battery
  WiFi.begin(ELMA_WIFI_SSID, ELMA_WIFI_PASSWORD);
  esp::EspClock::start_sntp(ELMA_NTP_SERVER);
}

}  // namespace

void setup() {
  // Keep the battery power path latched on before anything else [DOC].
  pinMode(board::kPowerHold, OUTPUT);
  digitalWrite(board::kPowerHold, HIGH);
  pinMode(board::kBuzzer, OUTPUT);
  digitalWrite(board::kBuzzer, LOW);  // passive buzzer idle low (vendor FAQ)

  Serial.begin(115200);
  Serial.printf("[elma] firmware %s on %s\n", ELMA_FIRMWARE_VERSION, board::model_name());

  WatchConfig cfg = make_config();
  g_identity.reset(new esp::EspIdentity(ELMA_DEVICE_ID));

  std::string fs_error;
  bool fs_ok = g_fs.mount(fs_error);
  if (!fs_ok) Serial.printf("[elma] STORAGE FAULT: %s\n", fs_error.c_str());

  g_core.reset(new WatchCore(cfg, g_clock, g_fs, *g_identity, g_battery,
                             std::unique_ptr<DecisionPolicy>(new DemoThresholdPolicy(cfg.policy))));
  bool storage_ok = fs_ok && g_core->start();  // the UI shows the fault screen if this fails
  Snapshot s = g_core->snapshot();
  Serial.printf("[elma] device=%s storage=%s lifetime=%llu today=%lu\n", s.device_id.c_str(),
                storage_ok ? "ok" : "FAULT", static_cast<unsigned long long>(s.counts.lifetime),
                static_cast<unsigned long>(s.counts.day));

  lv_init();
  lv_tick_set_cb(lv_tick);
  if (!g_display.begin()) Serial.println("[elma] DISPLAY INIT FAILED");
  g_inputs.begin();
  g_inputs.attach_touch();
  g_ui.reset(new ui::WatchUi(*g_core, "", &g_board));
  g_ui->create();
  lv_timer_handler();
  g_display.set_backlight(80);
  g_boot_ms = millis();

  start_wifi();
  g_router.reset(new ApiRouter(*g_core, &g_board));
  g_server.reset(new esp::ApiServer(*g_router, cfg.max_request_bytes));
  if (!g_server->start(ELMA_API_PORT)) Serial.println("[elma] API SERVER FAILED TO START");

  g_sync.reset(new SyncService(*g_core, g_http, g_clock));
  xTaskCreatePinnedToCore(sync_task, "elma-sync", 10240, nullptr, 3, nullptr, 0);
}

void loop() {
  uint32_t now = millis();
  if (!g_boot_finished && now - g_boot_ms > 300) {
    g_ui->finish_boot();
    g_boot_finished = true;
  }
  hal::ButtonEvent ev;
  while (g_inputs.poll(millis(), ev)) g_ui->on_button(ev);

  // Show the current API address on the device-info page.
  std::string addr = WiFi.status() == WL_CONNECTED
                         ? std::string(WiFi.localIP().toString().c_str()) + ":" + std::to_string(ELMA_API_PORT)
                         : std::string("no Wi-Fi");
  if (addr != g_shown_address) {
    g_shown_address = addr;
    g_ui->set_api_address(addr);
    Serial.printf("[elma] API address: %s\n", addr.c_str());
  }

  g_ui->update();
  lv_timer_handler();
  delay(5);
}
