// SDL2 window that shows the composed watch and turns keyboard/mouse input
// into button levels (+ optional touch through the LVGL pointer device).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "platform/framebuffer.h"

struct SDL_Window;
struct SDL_Renderer;
struct SDL_Texture;

namespace elma::desktop {

struct InputState {
  bool primary = false;    // Space / Enter / Right arrow / upper side button
  bool secondary = false;  // Esc / Backspace / Left arrow / lower side button
  bool touch_down = false; // left mouse button on the screen area
  int touch_x = 0, touch_y = 0;  // native display coordinates
  bool quit = false;
  bool screenshot = false;  // F12 (edge)
};

class SdlWindow {
 public:
  explicit SdlWindow(Presentation p) : p_(p) {}
  ~SdlWindow();
  bool open(const std::string& title, std::string& error);
  void poll(InputState& in);
  void present(const std::vector<uint32_t>& argb);
  const Presentation& presentation() const { return p_; }

 private:
  Presentation p_;
  SDL_Window* win_ = nullptr;
  SDL_Renderer* ren_ = nullptr;
  SDL_Texture* tex_ = nullptr;
  bool key_primary_ = false, key_secondary_ = false, mouse_primary_ = false, mouse_secondary_ = false;
  bool mouse_touch_ = false;
  int mx_ = 0, my_ = 0;
};

}  // namespace elma::desktop
