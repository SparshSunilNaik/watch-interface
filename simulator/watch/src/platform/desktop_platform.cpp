#include "platform/desktop_platform.h"

#include <httplib.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <vector>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace elma::desktop {

// ------------------------------------------------------------------ clock
int64_t DesktopClock::now_utc_ms() const {
  using namespace std::chrono;
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

uint64_t DesktopClock::monotonic_ms() const {
  using namespace std::chrono;
  // +1 s so that "0" never means "now" for callers that use 0 as "never".
  return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now() - start_).count()) + 1000;
}

// ------------------------------------------------------------------ file system
bool ensure_directory(const std::string& path) {
  std::error_code ec;
  std::filesystem::create_directories(path, ec);
  return std::filesystem::is_directory(path, ec);
}

DesktopFileSystem::DesktopFileSystem(const std::string& root) : StdioFileSystem(root) {}

size_t DesktopFileSystem::free_bytes() {
  if (free_override_) return free_override_;
  std::error_code ec;
  auto info = std::filesystem::space(root(), ec);
  return ec ? SIZE_MAX : static_cast<size_t>(info.available);
}

bool DesktopFileSystem::sync_file(std::FILE* f) {
#ifdef _WIN32
  return _commit(_fileno(f)) == 0;
#else
  return fsync(fileno(f)) == 0;
#endif
}

bool DesktopFileSystem::replace_file(const std::string& from, const std::string& to) {
#ifdef _WIN32
  return MoveFileExA(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
  return std::rename(from.c_str(), to.c_str()) == 0;
#endif
}

// ------------------------------------------------------------------ battery
hal::BatteryReading SimulatedBattery::read() {
  hal::BatteryReading r;
  if (!enabled_) return r;
  using namespace std::chrono;
  double minutes = duration_cast<seconds>(steady_clock::now() - t0_).count() / 60.0;
  r.available = true;
  r.simulated = true;
  r.percent = std::max(5, start_ - static_cast<int>(std::floor(minutes / 6.0)));  // -1 % per 6 min
  return r;
}

// ------------------------------------------------------------------ HTTP client
hal::HttpClientResult HttplibClient::post_json(const std::string& url, const std::string& body,
                                               const std::vector<hal::HttpHeader>& headers, int timeout_ms,
                                               size_t max_response_bytes) {
  hal::HttpClientResult out;
  // Split "http://host:port/path" into base and path.
  size_t scheme = url.find("://");
  size_t path_at = scheme == std::string::npos ? std::string::npos : url.find('/', scheme + 3);
  if (scheme == std::string::npos || path_at == std::string::npos) {
    out.error = "invalid URL";
    return out;
  }
  if (url.compare(0, scheme, "http") != 0) {
    out.error = "only http:// is supported by the desktop simulator";
    return out;
  }
  httplib::Client cli(url.substr(0, path_at));
  time_t sec = timeout_ms / 1000;
  time_t usec = (timeout_ms % 1000) * 1000;
  cli.set_connection_timeout(sec, usec);
  cli.set_read_timeout(sec, usec);
  cli.set_write_timeout(sec, usec);
  cli.set_keep_alive(false);
  httplib::Headers h;
  std::string content_type = "application/json";
  for (const auto& hd : headers) {
    if (hd.name == "Content-Type")
      content_type = hd.value;
    else
      h.emplace(hd.name, hd.value);
  }
  auto res = cli.Post(url.substr(path_at), h, body, content_type);
  if (!res) {
    out.error = httplib::to_string(res.error());
    return out;
  }
  out.transport_ok = true;
  out.status = res->status;
  out.body = res->body.size() > max_response_bytes ? res->body.substr(0, max_response_bytes) : res->body;
  return out;
}

// ------------------------------------------------------------------ HTTP server
struct HttplibServer::Impl {
  ApiRouter& router;
  size_t max_body;
  httplib::Server svr;
  std::thread thread;
  std::vector<DebugRoute> debug;
  bool configured = false;
  Impl(ApiRouter& r, size_t m) : router(r), max_body(m) {}
};

HttplibServer::HttplibServer(ApiRouter& router, size_t max_body) : impl_(new Impl(router, max_body)) {}

HttplibServer::~HttplibServer() { stop(); }

void HttplibServer::add_debug_route(DebugRoute r) { impl_->debug.push_back(std::move(r)); }

static void reply(httplib::Response& res, const HttpResponse& r) {
  res.status = r.status;
  res.set_content(r.body, r.content_type);
  res.set_header("Cache-Control", "no-store");
}

bool HttplibServer::start(const std::string& host, int port) {
  Impl* im = impl_.get();
  if (im->configured) return bind_and_listen(host, port);
  im->configured = true;
  im->svr.set_payload_max_length(im->max_body);
  im->svr.set_read_timeout(5, 0);
  im->svr.set_write_timeout(5, 0);
  im->svr.set_keep_alive_max_count(100);
  auto handler = [im](const httplib::Request& req, httplib::Response& res) {
    HttpRequest r;
    r.method = req.method;
    r.path = req.path;
    r.body = req.body;
    r.authorization = req.get_header_value("Authorization");
    r.content_type = req.get_header_value("Content-Type");
    for (const auto& d : im->debug)
      if (d.method == r.method && d.path == r.path) {
        // Simulator debug controls are never exposed beyond this machine,
        // even when the API listens on the LAN.
        if (req.remote_addr != "127.0.0.1" && req.remote_addr != "::1") {
          reply(res, HttpResponse{403, "{\"schema_version\":\"1.0\",\"error\":{\"code\":\"FORBIDDEN\","
                                       "\"message\":\"Debug endpoints are only available from this computer\"}}"});
          return;
        }
        reply(res, d.handler(r));
        return;
      }
    reply(res, im->router.handle(r));
  };
  // Errors raised by the HTTP layer itself (e.g. 413) use the same JSON envelope.
  im->svr.set_error_handler([](const httplib::Request&, httplib::Response& res) {
    if (!res.body.empty()) return;
    const char* code = res.status == 413 ? "PAYLOAD_TOO_LARGE" : (res.status == 404 ? "NOT_FOUND" : "HTTP_ERROR");
    res.set_content("{\"schema_version\":\"1.0\",\"error\":{\"code\":\"" + std::string(code) +
                        "\",\"message\":\"HTTP " + std::to_string(res.status) + "\"}}",
                    "application/json");
  });
  im->svr.Get(".*", handler);
  im->svr.Post(".*", handler);
  im->svr.Put(".*", handler);
  im->svr.Delete(".*", handler);
  im->svr.Patch(".*", handler);
  return bind_and_listen(host, port);
}

bool HttplibServer::bind_and_listen(const std::string& host, int port) {
  Impl* im = impl_.get();
  if (!im->svr.bind_to_port(host, port)) return false;
  im->thread = std::thread([im] { im->svr.listen_after_bind(); });
  return true;
}

void HttplibServer::stop() {
  if (!impl_) return;
  impl_->svr.stop();
  if (impl_->thread.joinable()) impl_->thread.join();
}

}  // namespace elma::desktop
