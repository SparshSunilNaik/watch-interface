// Pure mapping from WatchCore state to what the watch face shows. Contains no
// LVGL code, so it is unit-tested on the desktop and reused unchanged on ESP32.
#pragma once

#include <cstdint>
#include <string>

#include "core/watch_core.h"

namespace elma::ui {

enum class Screen : uint8_t {
  Boot,
  WaitingForCamera,  // camera never seen since boot
  Ready,             // camera connected, nothing to act on
  Evaluating,        // camera tracking an apple, decision pending
  Pick,
  Skip,
  Confirmed,         // "+1" banner after a confirmed harvest
  CameraLost,
  Fault,             // storage fault or storage full
};

enum class Page : uint8_t { Home, Summary, Info };

enum class Tone : uint8_t { Neutral, Good, Bad, Warn, Muted };

struct Indicator {
  Tone tone = Tone::Muted;
  std::string glyph;  // check / cross / warning / minus, never colour alone
};

struct HomeModel {
  Screen screen = Screen::Boot;
  // status bar
  Indicator camera;
  Indicator hub;
  bool battery_visible = false;
  std::string battery_icon;
  std::string battery_text;  // "87%" or "SIM 87%"
  // decision panel
  Tone panel_tone = Tone::Neutral;
  bool panel_filled = false;  // solid colour slab for actionable PICK/SKIP
  std::string panel_icon;
  std::string title;    // "PICK", "SKIP", "READY", ...
  std::string detail;   // short reason / instruction (<= 2 lines)
  std::string caption;  // small line, e.g. apple id
  // counts
  std::string today;
  std::string session;  // "--" when no active session
  // footer
  Tone footer_tone = Tone::Neutral;
  std::string footer_icon;
  std::string footer_text;
};

struct Row {
  std::string label;
  std::string value;
};

struct ListModel {
  std::string title;
  std::string subtitle;
  Row rows[8];
  int row_count = 0;
  std::string hint;
  Tone hint_tone = Tone::Muted;
};

const char* screen_name(Screen s);
HomeModel make_home(const Snapshot& s, bool booting);
ListModel make_summary(const Snapshot& s, bool confirm_pending);
ListModel make_info(const Snapshot& s, const std::string& api_address);
std::string format_duration(int64_t ms);

}  // namespace elma::ui
