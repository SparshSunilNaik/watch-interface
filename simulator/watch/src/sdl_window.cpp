#include "sdl_window.h"

#include <SDL.h>
#include <SDL_syswm.h>

#ifdef _WIN32
#include <windows.h>
#endif

namespace elma::desktop {

SdlWindow::~SdlWindow() {
  if (tex_) SDL_DestroyTexture(tex_);
  if (ren_) SDL_DestroyRenderer(ren_);
  if (win_) SDL_DestroyWindow(win_);
  SDL_Quit();
}

bool SdlWindow::open(const std::string& title, std::string& error) {
  SDL_SetMainReady();
  SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
    error = SDL_GetError();
    return false;
  }
  win_ = SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, p_.width(), p_.height(),
                          SDL_WINDOW_SHOWN | SDL_WINDOW_ALLOW_HIGHDPI);
  if (!win_) {
    error = SDL_GetError();
    return false;
  }
#ifdef _WIN32
  // When a launcher starts us with a hidden console (STARTUPINFO SW_HIDE),
  // Windows applies that show state to the first ShowWindow call - which
  // would hide this window. The second call is honoured, so show it again.
  SDL_SysWMinfo wm;
  SDL_VERSION(&wm.version);
  if (SDL_GetWindowWMInfo(win_, &wm) && wm.subsystem == SDL_SYSWM_WINDOWS) {
    ShowWindow(wm.info.win.window, SW_SHOWNORMAL);
    SetForegroundWindow(wm.info.win.window);
  }
#endif
  ren_ = SDL_CreateRenderer(win_, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
  if (!ren_) ren_ = SDL_CreateRenderer(win_, -1, SDL_RENDERER_SOFTWARE);
  if (!ren_) {
    error = SDL_GetError();
    return false;
  }
  SDL_RenderSetLogicalSize(ren_, p_.width(), p_.height());
  tex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, p_.width(), p_.height());
  if (!tex_) {
    error = SDL_GetError();
    return false;
  }
  return true;
}

void SdlWindow::poll(InputState& in) {
  in.screenshot = false;
  SDL_Event e;
  while (SDL_PollEvent(&e)) {
    switch (e.type) {
      case SDL_QUIT: in.quit = true; break;
      case SDL_KEYDOWN:
      case SDL_KEYUP: {
        bool down = e.type == SDL_KEYDOWN;
        switch (e.key.keysym.sym) {
          case SDLK_SPACE:
          case SDLK_RETURN:
          case SDLK_KP_ENTER:
          case SDLK_RIGHT: key_primary_ = down; break;
          case SDLK_ESCAPE:
          case SDLK_BACKSPACE:
          case SDLK_LEFT: key_secondary_ = down; break;
          case SDLK_F12:
            if (down && !e.key.repeat) in.screenshot = true;
            break;
          default: break;
        }
        break;
      }
      case SDL_MOUSEBUTTONDOWN:
      case SDL_MOUSEBUTTONUP: {
        if (e.button.button != SDL_BUTTON_LEFT) break;
        bool down = e.type == SDL_MOUSEBUTTONDOWN;
        mx_ = e.button.x;
        my_ = e.button.y;
        if (down) {
          if (p_.hit_primary(mx_, my_))
            mouse_primary_ = true;
          else if (p_.hit_secondary(mx_, my_))
            mouse_secondary_ = true;
          else
            mouse_touch_ = true;
        } else {
          mouse_primary_ = mouse_secondary_ = mouse_touch_ = false;
        }
        break;
      }
      case SDL_MOUSEMOTION:
        mx_ = e.motion.x;
        my_ = e.motion.y;
        break;
      default: break;
    }
  }
  in.primary = key_primary_ || mouse_primary_;
  in.secondary = key_secondary_ || mouse_secondary_;
  int nx = (mx_ - p_.screen_x()) / p_.scale, ny = (my_ - p_.screen_y()) / p_.scale;
  bool on_screen = nx >= 0 && nx < FrameBuffer::kW && ny >= 0 && ny < FrameBuffer::kH;
  in.touch_down = mouse_touch_ && on_screen;
  if (on_screen) {
    in.touch_x = nx;
    in.touch_y = ny;
  }
}

void SdlWindow::present(const std::vector<uint32_t>& argb) {
  SDL_UpdateTexture(tex_, nullptr, argb.data(), p_.width() * 4);
  SDL_RenderClear(ren_);
  SDL_RenderCopy(ren_, tex_, nullptr, nullptr);
  SDL_RenderPresent(ren_);
}

}  // namespace elma::desktop
