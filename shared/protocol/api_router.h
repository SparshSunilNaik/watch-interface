// Transport-independent HTTP API of the watch. Platform HTTP servers
// (cpp-httplib on desktop, esp_http_server on ESP32) translate their requests
// into HttpRequest and send back the HttpResponse unchanged.
#pragma once

#include <string>

#include "core/watch_core.h"
#include "ui/ui_status.h"

namespace elma {

struct HttpRequest {
  std::string method;         // "GET", "POST", ...
  std::string path;           // path only, no query string
  std::string body;
  std::string authorization;  // value of the Authorization header, if any
  std::string content_type;
};

struct HttpResponse {
  int status = 200;
  std::string body;
  const char* content_type = "application/json";
};

class ApiRouter {
 public:
  explicit ApiRouter(WatchCore& core, const ui::UiStatusBoard* board = nullptr) : core_(core), board_(board) {}
  HttpResponse handle(const HttpRequest& req);

  static std::string state_json(const Snapshot& s, const ui::DisplayInfo* display = nullptr);
  static std::string summary_json(const Snapshot& s);

 private:
  HttpResponse error(int status, const char* code, const std::string& message, const std::string& field = "");
  bool authorized(const HttpRequest& req) const;
  HttpResponse health();
  HttpResponse detection(const HttpRequest& req);
  HttpResponse harvest(const HttpRequest& req);
  HttpResponse heartbeat(const HttpRequest& req);
  HttpResponse decision(const std::string& id);
  HttpResponse session_start(const HttpRequest& req);
  HttpResponse session_end(const std::string& id);
  HttpResponse session_current();
  static std::string session_json(const SessionOutcome& o, int32_t tz);

  WatchCore& core_;
  const ui::UiStatusBoard* board_;
};

}  // namespace elma
