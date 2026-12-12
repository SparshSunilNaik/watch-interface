// Elma harvesting watch — hardware/platform abstraction interfaces.
//
// Everything in shared/ depends only on these interfaces (plus LVGL and
// ArduinoJson). Desktop adapters live in simulator/watch/src, ESP32 adapters in
// firmware/src. No interface here may assume a particular OS.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace elma::hal {

// ------------------------------------------------------------------ Clock
class Clock {
 public:
  virtual ~Clock() = default;
  // Wall-clock UTC time in milliseconds since the Unix epoch.
  virtual int64_t now_utc_ms() const = 0;
  // Monotonic milliseconds since boot; never jumps when wall time is set.
  virtual uint64_t monotonic_ms() const = 0;
  // True once wall time is trustworthy (NTP/RTC). Desktop: always true.
  virtual bool wall_time_valid() const = 0;
};

// ------------------------------------------------------------------ Battery
struct BatteryReading {
  bool available = false;  // false => UI must not show a value
  bool simulated = false;  // true => UI must label the value as simulated
  int percent = 0;         // 0..100, valid only if available
  bool charging = false;
};

class Battery {
 public:
  virtual ~Battery() = default;
  virtual BatteryReading read() = 0;
};

// ------------------------------------------------------------------ Identity
class DeviceIdentity {
 public:
  virtual ~DeviceIdentity() = default;
  virtual std::string device_id() const = 0;        // stable, unique per watch
  virtual std::string hardware_model() const = 0;   // e.g. "desktop-simulator"
  virtual std::string firmware_version() const = 0;
};

// ------------------------------------------------------------------ HTTP client
struct HttpHeader {
  std::string name;
  std::string value;
};

struct HttpClientResult {
  bool transport_ok = false;  // false => no HTTP response (timeout, refused, DNS...)
  int status = 0;
  std::string body;
  std::string error;  // transport error description when !transport_ok
};

// Blocking client. Called ONLY from the sync worker thread/task, never from
// the UI thread. Implementations must honour timeout_ms and cap the response
// body size at max_response_bytes.
class HttpClient {
 public:
  virtual ~HttpClient() = default;
  virtual HttpClientResult post_json(const std::string& url, const std::string& body,
                                     const std::vector<HttpHeader>& headers, int timeout_ms,
                                     size_t max_response_bytes) = 0;
};

// ------------------------------------------------------------------ File system
// A tiny file API sufficient for the record log. Paths are relative to the
// implementation's root (desktop data directory, or the LittleFS mount point).
class FileSystem {
 public:
  virtual ~FileSystem() = default;
  virtual bool exists(const std::string& path) = 0;
  // Reads a whole file. Returns false if missing/unreadable or larger than max_bytes.
  virtual bool read_all(const std::string& path, std::string& out, size_t max_bytes) = 0;
  // Appends data and flushes it to stable storage before returning true.
  virtual bool append_durable(const std::string& path, const std::string& data) = 0;
  // Replaces a file atomically (write temp, flush, rename over the target).
  virtual bool write_atomic(const std::string& path, const std::string& data) = 0;
  // Appends without forcing data to stable storage (bulk rewrites only;
  // finish with append_durable(path, "") to flush).
  virtual bool append_fast(const std::string& path, const std::string& data) = 0;
  // Atomically replaces `to` with `from`.
  virtual bool replace(const std::string& from, const std::string& to) = 0;
  virtual bool remove(const std::string& path) = 0;
  // Size in bytes, or -1 if the file does not exist.
  virtual long file_size(const std::string& path) = 0;
  // Reads `len` bytes starting at `offset`.
  virtual bool read_range(const std::string& path, long offset, size_t len, std::string& out) = 0;
  // Streams a text file line by line (without the trailing newline). The
  // callback receives the byte offset of the line. Lines longer than
  // max_line are reported with truncated=true so callers can treat them as
  // corrupt. Returns false if the file cannot be opened.
  using LineFn = bool (*)(void* ctx, long offset, const std::string& line, bool truncated);
  virtual bool for_each_line(const std::string& path, size_t max_line, LineFn fn, void* ctx) = 0;
  // Bytes still available for application data; SIZE_MAX if unknown.
  virtual size_t free_bytes() = 0;
};

// ------------------------------------------------------------------ Input
enum class Button : uint8_t { Primary, Secondary };
enum class Press : uint8_t { Short, Long };

struct ButtonEvent {
  Button button;
  Press press;
};

}  // namespace elma::hal
