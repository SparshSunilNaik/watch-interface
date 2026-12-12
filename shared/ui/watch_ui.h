// LVGL watch face. Platform code creates the lv_display (flush callback) and
// feeds button events; everything visible is built here, identically on the
// desktop simulator and the ESP32 firmware.
#pragma once

#include <lvgl.h>

#include <string>
#include <utility>

#include "core/watch_core.h"
#include "hal/hal.h"
#include "ui/ui_status.h"
#include "ui/view_model.h"

namespace elma::ui {

class WatchUi {
 public:
  WatchUi(WatchCore& core, std::string api_address, UiStatusBoard* board = nullptr);

  // Builds the widget tree on the display's active screen.
  void create();
  // Call every 30-100 ms from the UI thread. Cheap when nothing changed.
  void update();
  void on_button(hal::ButtonEvent ev);
  void finish_boot() { boot_done_ = true; }
  // The address shown on the device-info page (e.g. once DHCP assigns an IP).
  // UI thread only.
  void set_api_address(std::string a) { api_address_ = std::move(a); }

  Page page() const { return page_; }
  Screen screen() const { return home_.screen; }
  const HomeModel& home_model() const { return home_; }
  // Root objects, exposed for layout tests.
  lv_obj_t* status_bar() const { return status_; }
  lv_obj_t* panel() const { return panel_; }
  lv_obj_t* counts() const { return counts_; }
  lv_obj_t* footer() const { return footer_; }
  lv_obj_t* list_page() const { return list_; }

 private:
  void build_status();
  void build_home();
  void build_list();
  void render(const Snapshot& s);
  void render_status(const HomeModel& m);
  void render_home(const HomeModel& m, bool screen_changed);
  void render_list(const ListModel& l);
  void set_page(Page p);
  static void touch_cb(lv_event_t* e);

  WatchCore& core_;
  std::string api_address_;
  UiStatusBoard* board_;
  Page page_ = Page::Home;
  HomeModel home_;
  uint32_t last_revision_ = 0;
  uint32_t last_render_tick_ = 0;
  uint32_t page_since_ = 0;
  uint32_t confirm_until_ = 0;
  uint32_t boot_until_ = 0;
  bool boot_done_ = false;
  bool dirty_ = true;
  std::string last_decision_id_;
  std::string last_today_;

  lv_obj_t* scr_ = nullptr;
  // status bar
  lv_obj_t* status_ = nullptr;
  lv_obj_t* brand_ = nullptr;
  lv_obj_t* cam_ = nullptr;
  lv_obj_t* battery_ = nullptr;
  // home
  lv_obj_t* home_root_ = nullptr;
  lv_obj_t* panel_ = nullptr;
  lv_obj_t* panel_row_ = nullptr;
  lv_obj_t* panel_icon_ = nullptr;
  lv_obj_t* panel_title_ = nullptr;
  lv_obj_t* panel_detail_ = nullptr;
  lv_obj_t* panel_caption_ = nullptr;
  lv_obj_t* counts_ = nullptr;
  lv_obj_t* today_label_ = nullptr;
  lv_obj_t* today_value_ = nullptr;
  lv_obj_t* session_label_ = nullptr;
  lv_obj_t* session_value_ = nullptr;
  lv_obj_t* footer_ = nullptr;
  lv_obj_t* footer_label_ = nullptr;
  // summary / info
  lv_obj_t* list_ = nullptr;
  lv_obj_t* list_title_ = nullptr;
  lv_obj_t* list_subtitle_ = nullptr;
  lv_obj_t* row_label_[8] = {};
  lv_obj_t* row_value_[8] = {};
  lv_obj_t* list_hint_ = nullptr;
  lv_obj_t* page_dots_[3] = {};
};

}  // namespace elma::ui
