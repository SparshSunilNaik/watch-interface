// UI tests: render every application state at native resolution with the real
// LVGL UI and check text fit, overlap, required content and navigation.
#include <doctest.h>
#include <lvgl.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <vector>

#include "platform/framebuffer.h"
#include "support.h"
#include "ui/watch_ui.h"

using namespace elma;
using namespace elma::test;

namespace {

uint32_t g_tick = 0;
uint32_t tick_cb() { return g_tick; }

desktop::FrameBuffer& framebuffer() {
  static desktop::FrameBuffer fb;
  return fb;
}

void lvgl_once() {
  static bool done = false;
  if (done) return;
  lv_init();
  lv_tick_set_cb(tick_cb);
  framebuffer().create_display();
  done = true;
}

struct Issue {
  std::string what;
};

bool visible(lv_obj_t* o) {
  for (lv_obj_t* p = o; p; p = lv_obj_get_parent(p))
    if (lv_obj_has_flag(p, LV_OBJ_FLAG_HIDDEN)) return false;
  return true;
}

bool inside(const lv_area_t& a, const lv_area_t& b) {
  return a.x1 >= b.x1 && a.y1 >= b.y1 && a.x2 <= b.x2 && a.y2 <= b.y2;
}

bool overlap(const lv_area_t& a, const lv_area_t& b) {
  return a.x1 <= b.x2 && b.x1 <= a.x2 && a.y1 <= b.y2 && b.y1 <= a.y2;
}

// Walks every visible label and verifies the text is fully shown: no
// truncation (dots), no clipping by the parent or the screen.
void check_labels(lv_obj_t* obj, std::vector<std::string>& issues) {
  uint32_t n = lv_obj_get_child_count(obj);
  for (uint32_t i = 0; i < n; ++i) {
    lv_obj_t* c = lv_obj_get_child(obj, static_cast<int32_t>(i));
    if (!visible(c)) continue;
    if (lv_obj_check_type(c, &lv_label_class)) {
      const char* txt = lv_label_get_text(c);
      if (txt && *txt) {
        lv_area_t a;
        lv_obj_get_coords(c, &a);
        lv_area_t screen = {0, 0, 239, 279};
        lv_area_t parent;
        lv_obj_get_coords(lv_obj_get_parent(c), &parent);
        const lv_font_t* font = lv_obj_get_style_text_font(c, LV_PART_MAIN);
        int32_t letter = lv_obj_get_style_text_letter_space(c, LV_PART_MAIN);
        int32_t line = lv_obj_get_style_text_line_space(c, LV_PART_MAIN);
        lv_point_t need;
        int32_t w = lv_obj_get_content_width(c);
        bool wrap = lv_label_get_long_mode(c) == LV_LABEL_LONG_MODE_WRAP;
        lv_text_get_size(&need, txt, font, letter, line, wrap ? w : LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        std::string t = txt;
        if (!wrap && need.x > w + 1) issues.push_back("text truncated: '" + t + "'");
        if (need.y > lv_obj_get_content_height(c) + 1) issues.push_back("text taller than label: '" + t + "'");
        if (!inside(a, screen)) issues.push_back("label off screen: '" + t + "'");
        if (!inside(a, parent)) issues.push_back("label clipped by parent: '" + t + "'");
      }
    }
    check_labels(c, issues);
  }
}

struct UiRig {
  Rig rig;
  ui::UiStatusBoard board;
  std::unique_ptr<ui::WatchUi> ui;
  explicit UiRig(const std::string& name, WatchConfig cfg = WatchConfig(), bool boot = true) : rig(name, cfg) {
    lvgl_once();
    lv_obj_clean(lv_screen_active());
    lv_obj_clean(lv_layer_top());
    ui.reset(new ui::WatchUi(*rig.core, "127.0.0.1:8711", &board));
    ui->create();
    if (boot) {
      ui->finish_boot();
      step(1500);
    }
  }
  void camera_alive() { rig.core->on_camera_heartbeat("camera-001", false, ""); }
  void press(hal::Press p = hal::Press::Short, hal::Button b = hal::Button::Primary) {
    ui->on_button({b, p});
    step(50);
  }
  void step(uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 50) {
      g_tick += 50;
      rig.clock.advance(50);
      ui->update();
      lv_timer_handler();
    }
    ui->update();
    lv_refr_now(nullptr);
  }
  std::vector<std::string> layout_issues() {
    std::vector<std::string> issues;
    check_labels(lv_screen_active(), issues);
    if (ui->page() == ui::Page::Home) {
      lv_obj_t* blocks[] = {ui->status_bar(), ui->panel(), ui->counts(), ui->footer()};
      const char* names[] = {"status", "panel", "counts", "footer"};
      for (int i = 0; i < 4; ++i)
        for (int j = i + 1; j < 4; ++j) {
          lv_area_t a, b;
          lv_obj_get_coords(blocks[i], &a);
          lv_obj_get_coords(blocks[j], &b);
          if (overlap(a, b)) issues.push_back(std::string("overlap: ") + names[i] + " / " + names[j]);
        }
    }
    return issues;
  }
  void shot(const std::string& name) {
    const char* dir = std::getenv("ELMA_UI_SCREENSHOT_DIR");
    if (!dir) return;
    std::filesystem::create_directories(dir);
    auto px = framebuffer().copy();
    desktop::write_png_rgb565(std::string(dir) + "/" + name + "-native.png", px, 240, 280);
    desktop::Presentation p;
    std::vector<uint32_t> framed;
    p.compose(px, false, false, framed);
    desktop::write_png_argb(std::string(dir) + "/" + name + "-framed.png", framed, p.width(), p.height());
  }
  void expect_clean(const std::string& state) {
    auto issues = layout_issues();
    for (auto& i : issues) MESSAGE(state << ": " << i);
    CHECK_MESSAGE(issues.empty(), state);
    shot(state);
  }
};

}  // namespace

TEST_CASE("ui: status bar shows camera, hub and battery indicators with text") {
  UiRig u("ui-status");
  u.rig.core->on_camera_heartbeat("camera-001", false, "");
  u.rig.core->set_hub_status(HubLink::Connected, "", 0);
  u.step(100);
  auto st = u.ui->home_model();
  CHECK(st.camera.tone == ui::Tone::Good);
  CHECK(st.hub.tone == ui::Tone::Good);
  CHECK(st.battery_text == "SIM 87%");
  // The indicator labels must be visible and on screen.
  std::vector<std::string> issues;
  check_labels(u.ui->status_bar(), issues);
  for (auto& i : issues) MESSAGE(i);
  CHECK(issues.empty());
  u.shot("debug-status");
  lv_obj_t* right = lv_obj_get_child(u.ui->status_bar(), 1);
  REQUIRE(right != nullptr);
  CHECK(lv_obj_get_child_count(right) == 2);
  for (uint32_t i = 0; i < 2; ++i) {
    lv_obj_t* l = lv_obj_get_child(right, static_cast<int32_t>(i));
    lv_area_t a;
    lv_obj_get_coords(l, &a);
    MESSAGE("indicator " << i << " '" << std::string(lv_label_get_text(l)) << "' x=" << a.x1 << ".." << a.x2 << " y=" << a.y1);
    CHECK(a.x1 >= 0);
    CHECK(a.x2 < 240);
    CHECK(lv_area_get_width(&a) > 10);
  }
}

TEST_CASE("ui: every application state renders without clipping or overlap") {
  WatchConfig cfg;
  UiRig u("ui-states", cfg, false);
  // 1. Booting
  u.step(100);
  CHECK(u.ui->screen() == ui::Screen::Boot);
  u.expect_clean("01-booting");
  u.ui->finish_boot();
  u.step(1500);

  // 2. Waiting for camera (never seen)
  CHECK(u.ui->screen() == ui::Screen::WaitingForCamera);
  u.expect_clean("02-waiting-for-camera");

  // 3. Ready
  u.rig.core->set_hub_status(HubLink::Connected, "", 0);
  u.camera_alive();
  u.step(100);
  CHECK(u.ui->screen() == ui::Screen::Ready);
  CHECK(u.ui->home_model().footer_text == "Hub OK \xC2\xB7 all synced");
  u.expect_clean("03-ready");

  // 4. Evaluating (camera tracking an apple)
  u.rig.core->on_camera_heartbeat("camera-001", true, "apple-0001");
  u.step(100);
  CHECK(u.ui->screen() == ui::Screen::Evaluating);
  u.expect_clean("04-evaluating");

  // 5. PICK
  auto pick = u.rig.core->on_detection(u.rig.detection("evt-1", "apple-0001"));
  u.step(300);
  CHECK(u.ui->screen() == ui::Screen::Pick);
  CHECK(u.ui->home_model().title == "PICK");
  CHECK(u.ui->home_model().detail == "Ripe and clean");
  CHECK(u.ui->home_model().today == "0");  // a PICK decision does not count
  u.expect_clean("05-pick");

  // 6. Pick confirmed
  u.rig.core->on_harvest(u.rig.picked("evt-2", "apple-0001", pick.decision.decision_id));
  u.step(200);
  CHECK(u.ui->screen() == ui::Screen::Confirmed);
  CHECK(u.ui->home_model().today == "1");
  CHECK(u.ui->home_model().session == "1");
  u.expect_clean("06-pick-confirmed");

  // 7. SKIP (damaged apple)
  u.camera_alive();
  u.rig.core->on_detection(u.rig.detection("evt-3", "apple-0002", 0.95, 0.97, true));
  u.step(300);
  CHECK(u.ui->screen() == ui::Screen::Skip);
  CHECK(u.ui->home_model().detail == "Damaged apple");
  u.expect_clean("07-skip");

  // 8. Hub offline while the camera keeps working: decision stays, compact warning.
  u.rig.core->set_hub_status(HubLink::Offline, "unreachable", 4000);
  u.rig.core->on_detection(u.rig.detection("evt-4", "apple-0003"));
  u.step(200);
  CHECK(u.ui->screen() == ui::Screen::Pick);
  CHECK(u.ui->home_model().footer_tone == ui::Tone::Warn);
  CHECK(u.ui->home_model().footer_text.find("Hub offline") == 0);
  u.expect_clean("08-hub-offline-camera-ok");

  // 9. Sync in progress
  u.rig.core->set_hub_status(HubLink::Connected, "", 0);
  SyncBatch b;
  REQUIRE(u.rig.core->sync_take_batch(20, b));
  u.step(100);
  CHECK(u.ui->home_model().footer_text.find("Hub syncing") == 0);
  u.expect_clean("09-syncing");
  u.rig.core->sync_failed();

  // 10. Stale decision removed after its TTL
  u.camera_alive();
  u.rig.core->on_detection(u.rig.detection("evt-5", "apple-0004"));
  u.step(200);
  REQUIRE(u.ui->screen() == ui::Screen::Pick);
  for (int i = 0; i < 12; ++i) {  // keep camera alive while the decision ages
    u.camera_alive();
    u.step(1000);
  }
  CHECK(u.ui->screen() == ui::Screen::Ready);
  CHECK(u.ui->home_model().detail == "Decision expired. Look at next apple");
  u.expect_clean("10-decision-expired");

  // 11. Camera disconnected: actionable decision removed
  u.rig.core->on_detection(u.rig.detection("evt-6", "apple-0005"));
  u.step(200);
  REQUIRE(u.ui->screen() == ui::Screen::Pick);
  u.step(6000);
  CHECK(u.ui->screen() == ui::Screen::CameraLost);
  CHECK(u.ui->home_model().camera.tone == ui::Tone::Warn);
  u.expect_clean("11-camera-disconnected");

  // 12. Session summary and device info pages (button navigation)
  u.press();
  CHECK(u.ui->page() == ui::Page::Summary);
  u.expect_clean("12-session-summary");
  u.press();
  CHECK(u.ui->page() == ui::Page::Info);
  u.expect_clean("13-device-info");
  u.press();
  CHECK(u.ui->page() == ui::Page::Home);
}

TEST_CASE("ui: storage fault and storage full are full-screen faults") {
  {
    UiRig u("ui-full", [] {
      WatchConfig c;
      c.max_records = 2;
      return c;
    }());
    u.camera_alive();
    for (int i = 0; i < 3; ++i) {
      auto d = u.rig.core->on_detection(u.rig.detection("e" + std::to_string(i), "a" + std::to_string(i)));
      u.rig.core->on_harvest(u.rig.picked("h" + std::to_string(i), "a" + std::to_string(i), d.decision.decision_id));
    }
    u.step(3000);
    CHECK(u.ui->screen() == ui::Screen::Fault);
    CHECK(u.ui->home_model().title == "STORAGE FULL");
    u.expect_clean("14-storage-full");
  }
  {
    // Corrupt state file => ledger refuses to start => fault screen.
    std::string dir = temp_dir("ui-fault");
    {
      std::FILE* f = std::fopen((dir + "/state.json").c_str(), "wb");
      std::fputs("{corrupt", f);
      std::fclose(f);
    }
    UiRig u("ui-fault-unused");
    u.rig.dir = dir;
    u.rig.boot();
    lv_obj_clean(lv_screen_active());
    lv_obj_clean(lv_layer_top());
    u.ui.reset(new ui::WatchUi(*u.rig.core, "127.0.0.1:8711", &u.board));
    u.ui->create();
    u.ui->finish_boot();
    u.step(1500);
    CHECK(u.ui->screen() == ui::Screen::Fault);
    CHECK(u.ui->home_model().title == "STORAGE FAULT");
    u.expect_clean("15-storage-fault");
  }
}

TEST_CASE("ui: new decision returns to home page; idle pages time out") {
  UiRig u("ui-nav");
  u.camera_alive();
  u.press();
  REQUIRE(u.ui->page() == ui::Page::Summary);
  u.rig.core->on_detection(u.rig.detection("evt-n1", "apple-n1"));
  u.step(100);
  CHECK(u.ui->page() == ui::Page::Home);
  CHECK(u.ui->screen() == ui::Screen::Pick);
  u.press();
  u.press();
  REQUIRE(u.ui->page() == ui::Page::Info);
  u.press(hal::Press::Short, hal::Button::Secondary);
  CHECK(u.ui->page() == ui::Page::Home);
  u.press();
  for (int i = 0; i < 22; ++i) {
    u.camera_alive();
    u.step(1000);
  }
  CHECK(u.ui->page() == ui::Page::Home);
}

TEST_CASE("ui: two long presses on the summary page end and start sessions") {
  UiRig u("ui-session");
  u.camera_alive();
  auto d = u.rig.core->on_detection(u.rig.detection("e1", "a1"));
  u.rig.core->on_harvest(u.rig.picked("h1", "a1", d.decision.decision_id));
  u.step(3000);
  REQUIRE(u.rig.core->snapshot().session.active);
  u.press();
  u.press(hal::Press::Long);
  CHECK(u.rig.core->snapshot().session.active);  // first long press only arms
  u.expect_clean("16-session-end-confirm");
  u.press(hal::Press::Long);
  CHECK_FALSE(u.rig.core->snapshot().session.active);
  CHECK(u.rig.core->snapshot().counts.session == 1);  // summary keeps last session total
  u.step(100);
  u.expect_clean("17-session-ended");
  u.press(hal::Press::Long);
  u.step(6000);  // confirmation window expires
  u.press(hal::Press::Long);
  CHECK_FALSE(u.rig.core->snapshot().session.active);
  u.press(hal::Press::Long);
  CHECK(u.rig.core->snapshot().session.active);
}

TEST_CASE("ui: large counts and long identifiers still fit") {
  UiRig u("ui-long");
  u.camera_alive();
  Detection d = u.rig.detection("evt-long", "apple-orchard-block-17-row-204-tree-0042");
  auto o = u.rig.core->on_detection(d);
  u.step(200);
  u.expect_clean("18-long-apple-id");
  for (int i = 0; i < 1234; ++i) {
    std::string a = "x" + std::to_string(i);
    u.rig.core->on_harvest(u.rig.picked("hx" + std::to_string(i), a, ""));
  }
  u.step(3000);
  CHECK(u.ui->home_model().today == "1234");
  u.expect_clean("19-four-digit-count");
  // Worst-case footers with a four-digit queue.
  u.rig.core->set_hub_status(HubLink::Offline, "x", 1000);
  u.step(100);
  u.expect_clean("20-footer-offline-1234");
  u.rig.core->set_hub_status(HubLink::AuthError, "x", 1000);
  u.step(100);
  CHECK(u.ui->home_model().footer_tone == ui::Tone::Bad);
  u.expect_clean("21-footer-auth-1234");
  SyncBatch b;
  u.rig.core->set_hub_status(HubLink::Connected, "", 0);
  REQUIRE(u.rig.core->sync_take_batch(5, b));
  u.step(100);
  u.expect_clean("22-footer-syncing-1234");
  u.rig.core->sync_failed();
  (void)o;
}

TEST_CASE("ui: display info published for the state API") {
  UiRig u("ui-board");
  u.camera_alive();
  u.rig.core->on_detection(u.rig.detection("evt-b", "apple-b", 0.5));
  u.step(100);
  ui::DisplayInfo di = u.board.read();
  CHECK(di.screen == "SKIP");
  CHECK(di.detail == "Not ripe yet");
  CHECK(di.page == "home");
}
