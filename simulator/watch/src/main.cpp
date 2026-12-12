// Elma harvesting watch — Windows desktop simulator.
//
// Runs the exact shared watch application (shared/: core, policy, storage,
// sync, protocol, LVGL UI) with desktop adapters:
//   display  -> 240x280 RGB565 framebuffer shown in an SDL2 window (or headless)
//   input    -> keyboard / mouse emulating the hardware buttons (+ optional touch)
//   network  -> cpp-httplib server (watch API) and client (control center)
//   storage  -> files in --data-dir
#include <lvgl.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

#include "core/time_util.h"
#include "core/watch_core.h"
#include "hal/buttons.h"
#include "platform/desktop_platform.h"
#include "platform/framebuffer.h"
#include "protocol/api_router.h"
#include "sdl_window.h"
#include "sync/sync_service.h"
#include "ui/watch_ui.h"

using namespace elma;

namespace {

std::atomic<bool> g_quit{false};
std::atomic<bool> g_restart{false};

// Re-launches this executable with the same command line (simulator-only
// "watch restart" used by demos and tests; the new process re-reads storage).
void relaunch_self() {
#ifdef _WIN32
  STARTUPINFOW si{};
  si.cb = sizeof si;
  PROCESS_INFORMATION pi{};
  std::wstring cmd = GetCommandLineW();
  if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
  } else {
    std::fprintf(stderr, "[watch] relaunch failed (%lu)\n", GetLastError());
  }
#endif
}

struct Options {
  std::string device_id = "watch-sim-01";
  std::string data_dir = ".demo/watch-data";
  std::string host = "127.0.0.1";
  int port = 8711;
  std::string hub_url = "http://127.0.0.1:8710";
  std::string hub_token;
  std::string camera_token;
  int scale = 2;
  int corner_radius = 24;
  bool headless = false;
  bool debug_api = true;
  std::string screenshot_dir = "screenshots";
  std::string pid_file;
  bool battery = true;
  int battery_percent = 87;
  WatchConfig cfg;
};

void usage() {
  std::printf(
      "elma_watch_sim [options]\n"
      "  --device-id ID            watch identifier (default watch-sim-01)\n"
      "  --data-dir DIR            persistent storage directory (default .demo/watch-data)\n"
      "  --host ADDR               bind address of the watch API (default 127.0.0.1; 0.0.0.0 = LAN)\n"
      "  --port N                  watch API port (default 8711)\n"
      "  --hub-url URL             control-center base URL ('' disables sync; default http://127.0.0.1:8710)\n"
      "  --tz-offset MIN           reporting-day UTC offset in minutes (default 0 = UTC)\n"
      "  --decision-ttl-ms N       actionable decision lifetime (default 10000)\n"
      "  --camera-timeout-ms N     camera considered lost after N ms of silence (default 5000)\n"
      "  --max-records N           storage capacity in records (default 2000)\n"
      "  --min-ripeness F / --min-confidence F / --allow-damaged   demo policy thresholds\n"
      "  --scale N                 window scale 1..4 (default 2)\n"
      "  --corner-radius N         simulated panel corner radius in px (default 24, ASSUMPTION)\n"
      "  --no-battery | --battery-percent N   simulated battery (always labelled SIM)\n"
      "  --headless                no window (automated tests); UI still renders\n"
      "  --no-debug-api            disable simulator-only /debug/* endpoints\n"
      "  --screenshot-dir DIR      where F12 screenshots go (default screenshots)\n"
      "  --pid-file FILE           write the process id (used by stop-demo.ps1)\n"
      "Secrets are read from the environment, never from flags:\n"
      "  ELMA_HUB_TOKEN            bearer token for the control center\n"
      "  ELMA_CAMERA_TOKEN         bearer token required from cameras/clients (optional)\n");
}

bool parse(int argc, char** argv, Options& o) {
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto next = [&](std::string& v) {
      if (i + 1 >= argc) return false;
      v = argv[++i];
      return true;
    };
    std::string v;
    if (a == "--help" || a == "-h") {
      usage();
      std::exit(0);
    } else if (a == "--device-id" && next(v)) o.device_id = v;
    else if (a == "--data-dir" && next(v)) o.data_dir = v;
    else if (a == "--host" && next(v)) o.host = v;
    else if (a == "--port" && next(v)) o.port = std::atoi(v.c_str());
    else if (a == "--hub-url" && next(v)) o.hub_url = v;
    else if (a == "--tz-offset" && next(v)) o.cfg.reporting_utc_offset_min = std::atoi(v.c_str());
    else if (a == "--decision-ttl-ms" && next(v)) o.cfg.decision_ttl_ms = static_cast<uint32_t>(std::atoi(v.c_str()));
    else if (a == "--camera-timeout-ms" && next(v)) o.cfg.camera_timeout_ms = static_cast<uint32_t>(std::atoi(v.c_str()));
    else if (a == "--max-records" && next(v)) o.cfg.max_records = static_cast<size_t>(std::atoi(v.c_str()));
    else if (a == "--min-ripeness" && next(v)) o.cfg.policy.min_ripeness_score = std::atof(v.c_str());
    else if (a == "--min-confidence" && next(v)) o.cfg.policy.min_detection_confidence = std::atof(v.c_str());
    else if (a == "--allow-damaged") o.cfg.policy.reject_damaged = false;
    else if (a == "--scale" && next(v)) o.scale = std::max(1, std::min(4, std::atoi(v.c_str())));
    else if (a == "--corner-radius" && next(v)) o.corner_radius = std::max(0, std::atoi(v.c_str()));
    else if (a == "--no-battery") o.battery = false;
    else if (a == "--battery-percent" && next(v)) o.battery_percent = std::atoi(v.c_str());
    else if (a == "--headless") o.headless = true;
    else if (a == "--no-debug-api") o.debug_api = false;
    else if (a == "--screenshot-dir" && next(v)) o.screenshot_dir = v;
    else if (a == "--pid-file" && next(v)) o.pid_file = v;
    else {
      std::fprintf(stderr, "Unknown or incomplete option: %s\n", a.c_str());
      usage();
      return false;
    }
  }
  if (const char* t = std::getenv("ELMA_HUB_TOKEN")) o.hub_token = t;
  if (const char* t = std::getenv("ELMA_CAMERA_TOKEN")) o.camera_token = t;
  o.cfg.hub_base_url = o.hub_url;
  while (!o.cfg.hub_base_url.empty() && o.cfg.hub_base_url.back() == '/') o.cfg.hub_base_url.pop_back();
  o.cfg.hub_token = o.hub_token;
  o.cfg.camera_token = o.camera_token;
  return true;
}

std::string timestamp_name() {
  using namespace std::chrono;
  int64_t ms = duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
  std::string s = format_rfc3339_ms(ms);
  for (char& c : s)
    if (c == ':' || c == '.') c = '-';
  return s;
}

uint32_t tick_ms() {
  static const auto t0 = std::chrono::steady_clock::now();
  return static_cast<uint32_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
}

// Pointer device state shared between the SDL poll loop and the LVGL indev.
struct TouchState {
  bool down = false;
  int x = 0, y = 0;
} g_touch;

void touch_read(lv_indev_t*, lv_indev_data_t* data) {
  data->point.x = g_touch.x;
  data->point.y = g_touch.y;
  data->state = g_touch.down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

}  // namespace

int main(int argc, char** argv) {
  Options opt;
  if (!parse(argc, argv, opt)) return 2;
  std::signal(SIGINT, [](int) { g_quit = true; });
  std::signal(SIGTERM, [](int) { g_quit = true; });
  std::setvbuf(stdout, nullptr, _IONBF, 0);

  if (!desktop::ensure_directory(opt.data_dir)) {
    std::fprintf(stderr, "Cannot create data directory %s\n", opt.data_dir.c_str());
    return 3;
  }

  // ---- platform adapters
  desktop::DesktopClock clock;
  desktop::DesktopFileSystem fs(opt.data_dir);
  desktop::SimulatedBattery battery(opt.battery, opt.battery_percent);
  desktop::StaticIdentity identity(opt.device_id, "desktop-simulator", ELMA_FIRMWARE_VERSION);
  desktop::HttplibClient http_client;

  // ---- shared application
  WatchCore core(opt.cfg, clock, fs, identity, battery,
                 std::unique_ptr<DecisionPolicy>(new DemoThresholdPolicy(opt.cfg.policy)));
  bool storage_ok = core.start();
  Snapshot boot = core.snapshot();
  std::printf("[watch] device=%s storage=%s records=%u lifetime=%llu today=%u %s\n", opt.device_id.c_str(),
              storage_ok ? "ok" : ("FAULT: " + boot.storage_fault).c_str(), static_cast<unsigned>(boot.records_retained),
              static_cast<unsigned long long>(boot.counts.lifetime), boot.counts.day, boot.boot_diagnostics.c_str());

  // ---- LVGL + UI (UI thread = this thread)
  lv_init();
  lv_tick_set_cb(tick_ms);
  desktop::FrameBuffer fb;
  fb.create_display();
  lv_indev_t* touch = lv_indev_create();
  lv_indev_set_type(touch, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(touch, touch_read);

  ui::UiStatusBoard board;
  std::string api_addr = (opt.host == "0.0.0.0" ? std::string("LAN") : opt.host) + ":" + std::to_string(opt.port);
  ui::WatchUi ui(core, api_addr, &board);
  ui.create();

  desktop::Presentation pres;
  pres.scale = opt.scale;
  pres.corner_radius = opt.corner_radius;

  // Virtual button presses requested over the debug API (consumed on the UI thread).
  std::mutex button_mu;
  std::deque<hal::ButtonEvent> button_queue;

  // ---- watch API server
  ApiRouter router(core, &board);
  desktop::HttplibServer server(router, opt.cfg.max_request_bytes);
  if (opt.debug_api) {
    server.add_debug_route({"GET", "/debug/screenshot.png", [&](const HttpRequest&) {
                              HttpResponse r;
                              r.body = desktop::encode_png_rgb565(fb.copy(), desktop::FrameBuffer::kW,
                                                                  desktop::FrameBuffer::kH);
                              r.content_type = "image/png";
                              return r;
                            }});
    server.add_debug_route({"GET", "/debug/screenshot-framed.png", [&](const HttpRequest&) {
                              std::vector<uint32_t> px;
                              pres.compose(fb.copy(), false, false, px);
                              HttpResponse r;
                              r.body = desktop::encode_png_argb(px, pres.width(), pres.height());
                              r.content_type = "image/png";
                              return r;
                            }});
    server.add_debug_route({"POST", "/debug/restart", [&](const HttpRequest&) {
                              g_restart = true;
                              g_quit = true;
                              return HttpResponse{202, "{\"status\":\"restarting\"}"};
                            }});
    server.add_debug_route({"POST", "/debug/button", [&](const HttpRequest& req) {
                              // body: {"button":"primary"|"secondary","press":"short"|"long"}
                              hal::ButtonEvent ev{hal::Button::Primary, hal::Press::Short};
                              if (req.body.find("secondary") != std::string::npos) ev.button = hal::Button::Secondary;
                              if (req.body.find("long") != std::string::npos) ev.press = hal::Press::Long;
                              {
                                std::lock_guard<std::mutex> l(button_mu);
                                button_queue.push_back(ev);
                              }
                              return HttpResponse{202, "{\"status\":\"queued\"}"};
                            }});
  }
  // A restarted instance may briefly race the previous one for the port.
  bool bound = false;
  for (int attempt = 0; attempt < 40 && !bound; ++attempt) {
    bound = server.start(opt.host, opt.port);
    if (!bound) std::this_thread::sleep_for(std::chrono::milliseconds(250));
  }
  if (!bound) {
    std::fprintf(stderr, "[watch] ERROR: cannot bind watch API on %s:%d (port in use?)\n", opt.host.c_str(), opt.port);
    return 4;
  }
  if (!opt.pid_file.empty()) {
    if (std::FILE* f = std::fopen(opt.pid_file.c_str(), "wb")) {
#ifdef _WIN32
      std::fprintf(f, "%lu\n", GetCurrentProcessId());
#endif
      std::fclose(f);
    }
  }
  std::printf("[watch] API listening on http://%s:%d  hub=%s  camera-auth=%s\n", opt.host.c_str(), opt.port,
              opt.cfg.hub_base_url.empty() ? "(disabled)" : opt.cfg.hub_base_url.c_str(),
              opt.camera_token.empty() ? "off" : "bearer");

  // ---- control-center sync worker
  SyncService sync(core, http_client, clock);
  std::thread sync_thread([&] {
    while (!g_quit) {
      uint32_t wait = sync.step();
      for (uint32_t t = 0; t < wait && !g_quit; t += 20) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
  });

  // ---- window
  std::unique_ptr<desktop::SdlWindow> window;
  if (!opt.headless) {
    window.reset(new desktop::SdlWindow(pres));
    std::string err;
    std::string title = "Elma Watch Simulator  |  " + opt.device_id +
                        "  |  240x280 @" + std::to_string(opt.scale) +
                        "x  |  Space/Enter = button A (hold = long)  Esc = button B  F12 = screenshot";
    if (!window->open(title, err)) {
      std::fprintf(stderr, "[watch] ERROR: cannot open window: %s (use --headless)\n", err.c_str());
      g_quit = true;
    }
  }

  hal::ButtonClassifier primary(hal::Button::Primary), secondary(hal::Button::Secondary);
  desktop::InputState in;
  uint32_t presented_version = 0;
  bool primary_led = false, secondary_led = false;
  uint32_t boot_started = tick_ms();
  bool boot_finished = false;
  std::vector<uint32_t> composed;

  while (!g_quit) {
    uint32_t now = tick_ms();
    if (!boot_finished && now - boot_started > 300) {
      ui.finish_boot();
      boot_finished = true;
    }
    if (window) {
      window->poll(in);
      if (in.quit) g_quit = true;
      g_touch.down = in.touch_down;
      g_touch.x = in.touch_x;
      g_touch.y = in.touch_y;
      hal::ButtonEvent ev;
      if (primary.feed(in.primary, now, ev)) ui.on_button(ev);
      if (secondary.feed(in.secondary, now, ev)) ui.on_button(ev);
      if (in.screenshot) {
        desktop::ensure_directory(opt.screenshot_dir);
        std::string base = opt.screenshot_dir + "/watch-" + timestamp_name();
        desktop::write_png_rgb565(base + "-native.png", fb.copy(), desktop::FrameBuffer::kW, desktop::FrameBuffer::kH);
        pres.compose(fb.copy(), false, false, composed);
        desktop::write_png_argb(base + "-framed.png", composed, pres.width(), pres.height());
        std::printf("[watch] screenshot saved: %s-{native,framed}.png\n", base.c_str());
      }
    }
    {
      std::deque<hal::ButtonEvent> evs;
      {
        std::lock_guard<std::mutex> l(button_mu);
        evs.swap(button_queue);
      }
      for (auto& ev : evs) ui.on_button(ev);
    }
    ui.update();
    lv_timer_handler();
    if (window) {
      uint32_t v = fb.version();
      if (v != presented_version || in.primary != primary_led || in.secondary != secondary_led) {
        presented_version = v;
        primary_led = in.primary;
        secondary_led = in.secondary;
        pres.compose(fb.copy(), in.primary, in.secondary, composed);
        window->present(composed);
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(8));
  }

  std::printf("[watch] shutting down%s\n", g_restart ? " for restart" : "");
  server.stop();
  if (sync_thread.joinable()) sync_thread.join();
  window.reset();
  if (g_restart) relaunch_self();
  return 0;
}
