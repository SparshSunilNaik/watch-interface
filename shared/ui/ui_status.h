// Thread-safe publication of what the watch face currently shows, so the HTTP
// API (/api/v1/watch/state -> "display") can report it. Written by the UI
// thread, read by HTTP handlers.
#pragma once

#include <mutex>
#include <string>

namespace elma::ui {

struct DisplayInfo {
  std::string page = "home";
  std::string screen = "BOOTING";
  std::string title;
  std::string detail;
  std::string footer;
  std::string today;
  std::string session;
};

class UiStatusBoard {
 public:
  void publish(const DisplayInfo& d) {
    std::lock_guard<std::mutex> l(mu_);
    info_ = d;
  }
  DisplayInfo read() const {
    std::lock_guard<std::mutex> l(mu_);
    return info_;
  }

 private:
  mutable std::mutex mu_;
  DisplayInfo info_;
};

}  // namespace elma::ui
