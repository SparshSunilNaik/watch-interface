// Visual design tokens of the watch face. Sized for the provisional
// 240x280 1.69" panel; colours chosen for outdoor contrast (dark base, solid
// high-luminance slabs with dark text for actionable decisions).
#pragma once

#include <lvgl.h>

namespace elma::ui::theme {

constexpr int32_t kWidth = 240;
constexpr int32_t kHeight = 280;
// Safe-area insets: the 1.69" panel has rounded corners (radius unverified),
// so nothing important is placed in the corner regions.
constexpr int32_t kSideInset = 16;
constexpr int32_t kStatusY = 8;
constexpr int32_t kStatusH = 24;
constexpr int32_t kPanelX = 8;
constexpr int32_t kPanelY = 38;
constexpr int32_t kPanelW = 224;
constexpr int32_t kPanelH = 130;
constexpr int32_t kCountsY = 174;
constexpr int32_t kFooterY = 242;
constexpr int32_t kFooterH = 28;

inline lv_color_t bg() { return lv_color_hex(0x07090A); }
inline lv_color_t surface() { return lv_color_hex(0x121816); }
inline lv_color_t border() { return lv_color_hex(0x2C3832); }
inline lv_color_t text() { return lv_color_hex(0xF1F5F2); }
inline lv_color_t muted() { return lv_color_hex(0x97A39D); }
inline lv_color_t dim() { return lv_color_hex(0x5E6A64); }
inline lv_color_t brand() { return lv_color_hex(0x3EE07A); }
inline lv_color_t good() { return lv_color_hex(0x3EE07A); }
inline lv_color_t on_good() { return lv_color_hex(0x03140A); }
inline lv_color_t good_tint() { return lv_color_hex(0x0E2A18); }
inline lv_color_t bad() { return lv_color_hex(0xFF5A4F); }
inline lv_color_t on_bad() { return lv_color_hex(0x1A0403); }
inline lv_color_t warn() { return lv_color_hex(0xFFB020); }
inline lv_color_t on_warn() { return lv_color_hex(0x1F1400); }
inline lv_color_t warn_tint() { return lv_color_hex(0x2A1F08); }

}  // namespace elma::ui::theme
