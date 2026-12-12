#include "platform/framebuffer.h"

#include <algorithm>
#include <cmath>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO_PRAGMA
#include <stb_image_write.h>

namespace elma::desktop {

// ------------------------------------------------------------------ LVGL display
lv_display_t* FrameBuffer::create_display() {
  lv_display_t* d = lv_display_create(kW, kH);
  lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
  const uint32_t lines = 56;
  draw_buf_.assign(kW * lines * 2, 0);
  lv_display_set_buffers(d, draw_buf_.data(), nullptr, static_cast<uint32_t>(draw_buf_.size()),
                         LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_user_data(d, this);
  lv_display_set_flush_cb(d, flush_cb);
  return d;
}

void FrameBuffer::flush_cb(lv_display_t* disp, const lv_area_t* area, uint8_t* px) {
  auto* self = static_cast<FrameBuffer*>(lv_display_get_user_data(disp));
  const uint16_t* src = reinterpret_cast<const uint16_t*>(px);
  int w = area->x2 - area->x1 + 1;
  {
    std::lock_guard<std::mutex> l(self->mu_);
    for (int y = area->y1; y <= area->y2; ++y) {
      if (y < 0 || y >= kH) continue;
      for (int x = area->x1; x <= area->x2; ++x)
        if (x >= 0 && x < kW) self->pixels_[y * kW + x] = src[(y - area->y1) * w + (x - area->x1)];
    }
    ++self->version_;
  }
  lv_display_flush_ready(disp);
}

std::vector<uint16_t> FrameBuffer::copy() const {
  std::lock_guard<std::mutex> l(mu_);
  return pixels_;
}

uint32_t FrameBuffer::version() const {
  std::lock_guard<std::mutex> l(mu_);
  return version_;
}

// ------------------------------------------------------------------ helpers
static inline void rgb565_to_rgb(uint16_t c, uint8_t& r, uint8_t& g, uint8_t& b) {
  r = static_cast<uint8_t>(((c >> 11) & 0x1F) * 255 / 31);
  g = static_cast<uint8_t>(((c >> 5) & 0x3F) * 255 / 63);
  b = static_cast<uint8_t>((c & 0x1F) * 255 / 31);
}

static inline uint32_t argb(uint8_t r, uint8_t g, uint8_t b) {
  return 0xFF000000u | (uint32_t(r) << 16) | (uint32_t(g) << 8) | b;
}

static inline uint32_t blend(uint32_t dst, uint32_t src, float a) {
  if (a <= 0) return dst;
  if (a >= 1) return src;
  auto ch = [&](int sh) {
    float d = (dst >> sh) & 0xFF, s = (src >> sh) & 0xFF;
    return static_cast<uint32_t>(d + (s - d) * a + 0.5f) << sh;
  };
  return 0xFF000000u | ch(16) | ch(8) | ch(0);
}

// Signed distance from (px,py) to a rounded rectangle (negative inside).
static float rr_dist(float px, float py, float x, float y, float w, float h, float r) {
  float cx = x + w / 2, cy = y + h / 2;
  float qx = std::fabs(px - cx) - (w / 2 - r);
  float qy = std::fabs(py - cy) - (h / 2 - r);
  float ox = std::max(qx, 0.f), oy = std::max(qy, 0.f);
  return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.f) - r;
}

// ------------------------------------------------------------------ presentation
// Layout in native units (multiplied by scale):
//   case margin 22 around the 240x280 screen, strap stubs 26 above/below,
//   side buttons on the right edge.
static constexpr int kMargin = 22;
static constexpr int kStrap = 26;
static constexpr int kSide = 10;

int Presentation::width() const { return (240 + 2 * kMargin + 2 * kSide) * scale; }
int Presentation::height() const { return (280 + 2 * kMargin + 2 * kStrap) * scale; }
int Presentation::screen_x() const { return (kSide + kMargin) * scale; }
int Presentation::screen_y() const { return (kStrap + kMargin) * scale; }

static void button_rect(const Presentation& p, bool primary, int& x, int& y, int& w, int& h) {
  int s = p.scale;
  x = (kSide + 240 + 2 * kMargin) * s - 2 * s;
  w = (kSide + 2) * s;
  h = 44 * s;
  y = p.screen_y() + (primary ? 56 : 160) * s;
}

bool Presentation::hit_primary(int x, int y) const {
  int bx, by, bw, bh;
  button_rect(*this, true, bx, by, bw, bh);
  return x >= bx - 6 && x < bx + bw + 6 && y >= by && y < by + bh;
}

bool Presentation::hit_secondary(int x, int y) const {
  int bx, by, bw, bh;
  button_rect(*this, false, bx, by, bw, bh);
  return x >= bx - 6 && x < bx + bw + 6 && y >= by && y < by + bh;
}

void Presentation::build_layer(bool pdown, bool sdown, std::vector<uint32_t>& out) const {
  const int W = width(), H = height(), s = scale;
  out.assign(static_cast<size_t>(W) * H, argb(0x1E, 0x22, 0x21));
  const float caseX = kSide * s, caseY = kStrap * s;
  const float caseW = (240 + 2 * kMargin) * s, caseH = (280 + 2 * kMargin) * s;
  const float caseR = 58.f * s;
  const float strapX = caseX + 52 * s, strapW = caseW - 104 * s;
  const int sx = screen_x(), sy = screen_y();
  const float scrR = static_cast<float>(corner_radius * s);
  int b1x, b1y, b1w, b1h, b2x, b2y, b2w, b2h;
  button_rect(*this, true, b1x, b1y, b1w, b1h);
  button_rect(*this, false, b2x, b2y, b2w, b2h);

  for (int y = 0; y < H; ++y) {
    for (int x = 0; x < W; ++x) {
      uint32_t& px = out[static_cast<size_t>(y) * W + x];
      float fx = x + 0.5f, fy = y + 0.5f;
      // Background: soft vertical gradient.
      uint8_t bgv = static_cast<uint8_t>(0x26 - (y * 10) / H);
      px = argb(bgv, bgv + 3, bgv + 2);
      // Strap stubs.
      float ds = rr_dist(fx, fy, strapX, -40.f * s, strapW, H + 80.f * s, 14.f * s);
      if (ds < 0.5f) {
        uint32_t strap = argb(0x15, 0x18, 0x17);
        if (static_cast<int>(fx - strapX) % (14 * s) < s) strap = argb(0x1C, 0x20, 0x1F);
        px = blend(px, strap, std::min(1.f, 0.5f - ds));
      }
      // Side buttons.
      for (int b = 0; b < 2; ++b) {
        int bx = b ? b2x : b1x, by = b ? b2y : b1y, bw = b ? b2w : b1w, bh = b ? b2h : b1h;
        bool down = b ? sdown : pdown;
        float db = rr_dist(fx, fy, static_cast<float>(bx - (down ? 3 * s : 0)), static_cast<float>(by),
                           static_cast<float>(bw), static_cast<float>(bh), 4.f * s);
        if (db < 0.5f) px = blend(px, down ? argb(0x3E, 0xE0, 0x7A) : argb(0x4A, 0x52, 0x4F), std::min(1.f, 0.5f - db));
      }
      // Case body with an edge highlight.
      float dc = rr_dist(fx, fy, caseX, caseY, caseW, caseH, caseR);
      if (dc < 0.5f) {
        float edge = std::min(1.f, -dc / (6.f * s));
        uint8_t v = static_cast<uint8_t>(0x3A - edge * 0x16);
        px = blend(px, argb(v, v + 2, v + 1), std::min(1.f, 0.5f - dc));
      }
      // Glass / bezel.
      float dg = rr_dist(fx, fy, sx - 9.f * s, sy - 9.f * s, 258.f * s, 298.f * s, scrR + 9.f * s);
      if (dg < 0.5f) px = blend(px, argb(0x03, 0x04, 0x04), std::min(1.f, 0.5f - dg));
    }
  }
}

void Presentation::compose(const std::vector<uint16_t>& fb, bool pdown, bool sdown, std::vector<uint32_t>& out) const {
  const int W = width(), s = scale, sx = screen_x(), sy = screen_y();
  {
    std::lock_guard<std::mutex> l(cache_mu_);
    if (cached_scale_ != scale || cached_radius_ != corner_radius) {
      for (auto& v : layers_) v.clear();
      screen_alpha_.assign(static_cast<size_t>(240 * s) * (280 * s), 0.f);
      const float scrR = static_cast<float>(corner_radius * s);
      for (int y = 0; y < 280 * s; ++y)
        for (int x = 0; x < 240 * s; ++x) {
          float dd = rr_dist(x + 0.5f, y + 0.5f, 0.f, 0.f, 240.f * s, 280.f * s, scrR);
          screen_alpha_[static_cast<size_t>(y) * (240 * s) + x] = std::min(1.f, std::max(0.f, 0.5f - dd));
        }
      cached_scale_ = scale;
      cached_radius_ = corner_radius;
    }
    std::vector<uint32_t>& layer = layers_[(pdown ? 1 : 0) | (sdown ? 2 : 0)];
    if (layer.empty()) build_layer(pdown, sdown, layer);
    out = layer;
  }
  for (int y = 0; y < 280 * s; ++y) {
    const uint16_t* row = &fb[static_cast<size_t>(y / s) * 240];
    uint32_t* dst = &out[static_cast<size_t>(sy + y) * W + sx];
    const float* alpha = &screen_alpha_[static_cast<size_t>(y) * (240 * s)];
    for (int x = 0; x < 240 * s; ++x) {
      float a = alpha[x];
      if (a <= 0.f) continue;
      uint8_t r, g, b;
      rgb565_to_rgb(row[x / s], r, g, b);
      dst[x] = blend(dst[x], argb(r, g, b), a);
    }
  }
}

// ------------------------------------------------------------------ PNG
static std::vector<uint8_t> to_rgb(const std::vector<uint16_t>& fb) {
  std::vector<uint8_t> rgb(fb.size() * 3);
  for (size_t i = 0; i < fb.size(); ++i) rgb565_to_rgb(fb[i], rgb[i * 3], rgb[i * 3 + 1], rgb[i * 3 + 2]);
  return rgb;
}

bool write_png_rgb565(const std::string& path, const std::vector<uint16_t>& fb, int w, int h) {
  std::vector<uint8_t> rgb = to_rgb(fb);
  return stbi_write_png(path.c_str(), w, h, 3, rgb.data(), w * 3) != 0;
}

bool write_png_argb(const std::string& path, const std::vector<uint32_t>& px, int w, int h) {
  std::vector<uint8_t> rgb(px.size() * 3);
  for (size_t i = 0; i < px.size(); ++i) {
    rgb[i * 3] = (px[i] >> 16) & 0xFF;
    rgb[i * 3 + 1] = (px[i] >> 8) & 0xFF;
    rgb[i * 3 + 2] = px[i] & 0xFF;
  }
  return stbi_write_png(path.c_str(), w, h, 3, rgb.data(), w * 3) != 0;
}

std::string encode_png_argb(const std::vector<uint32_t>& px, int w, int h) {
  std::vector<uint8_t> rgb(px.size() * 3);
  for (size_t i = 0; i < px.size(); ++i) {
    rgb[i * 3] = (px[i] >> 16) & 0xFF;
    rgb[i * 3 + 1] = (px[i] >> 8) & 0xFF;
    rgb[i * 3 + 2] = px[i] & 0xFF;
  }
  std::string out;
  stbi_write_png_to_func([](void* ctx, void* data, int size) { static_cast<std::string*>(ctx)->append(static_cast<char*>(data), size); },
                         &out, w, h, 3, rgb.data(), w * 3);
  return out;
}

std::string encode_png_rgb565(const std::vector<uint16_t>& fb, int w, int h) {
  std::vector<uint8_t> rgb = to_rgb(fb);
  std::string out;
  stbi_write_png_to_func([](void* ctx, void* data, int size) { static_cast<std::string*>(ctx)->append(static_cast<char*>(data), size); },
                         &out, w, h, 3, rgb.data(), w * 3);
  return out;
}

}  // namespace elma::desktop
