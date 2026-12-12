// Software framebuffer for the 240x280 LVGL display, bezel compositor and PNG
// export. Used by the windowed simulator, the headless mode and the UI tests.
#pragma once

#include <lvgl.h>

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace elma::desktop {

class FrameBuffer {
 public:
  static constexpr int kW = 240;
  static constexpr int kH = 280;

  FrameBuffer() : pixels_(kW * kH, 0) {}
  // Creates the LVGL display that renders into this buffer.
  lv_display_t* create_display();
  // Copy of the current frame (RGB565), safe from any thread.
  std::vector<uint16_t> copy() const;
  uint32_t version() const;

 private:
  static void flush_cb(lv_display_t* disp, const lv_area_t* area, uint8_t* px);
  mutable std::mutex mu_;
  std::vector<uint16_t> pixels_;
  uint32_t version_ = 0;
  std::vector<uint8_t> draw_buf_;
};

// Presentation: the watch case around the screen, `scale` x native size.
struct Presentation {
  Presentation() = default;
  Presentation(const Presentation& o) : scale(o.scale), corner_radius(o.corner_radius) {}
  Presentation& operator=(const Presentation& o) {
    scale = o.scale;
    corner_radius = o.corner_radius;
    return *this;
  }
  int scale = 2;
  int corner_radius = 24;  // display corner radius in native px (ASSUMPTION, configurable)
  int width() const;
  int height() const;
  int screen_x() const;
  int screen_y() const;
  // Hit areas of the two side buttons (window coordinates).
  bool hit_primary(int x, int y) const;
  bool hit_secondary(int x, int y) const;
  // Composes the case + scaled screen into ARGB8888 pixels (width()*height()).
  void compose(const std::vector<uint16_t>& fb, bool primary_down, bool secondary_down,
               std::vector<uint32_t>& out) const;

 private:
  void build_layer(bool primary_down, bool secondary_down, std::vector<uint32_t>& out) const;
  // Static case artwork per button state + screen corner coverage mask.
  mutable std::mutex cache_mu_;
  mutable std::vector<uint32_t> layers_[4];
  mutable std::vector<float> screen_alpha_;
  mutable int cached_scale_ = 0, cached_radius_ = -1;
};

bool write_png_rgb565(const std::string& path, const std::vector<uint16_t>& fb, int w, int h);
bool write_png_argb(const std::string& path, const std::vector<uint32_t>& px, int w, int h);
std::string encode_png_rgb565(const std::vector<uint16_t>& fb, int w, int h);
std::string encode_png_argb(const std::vector<uint32_t>& px, int w, int h);

}  // namespace elma::desktop
