// FileSystem implementation on top of C stdio. Used by both the desktop
// simulator (regular directory) and the ESP32 firmware (LittleFS mounted
// through the ESP-IDF VFS, which exposes the same stdio API).
#pragma once

#include <cstdio>
#include <string>

#include "hal/hal.h"

namespace elma {

class StdioFileSystem : public hal::FileSystem {
 public:
  explicit StdioFileSystem(std::string root) : root_(std::move(root)) {}

  bool exists(const std::string& path) override;
  bool read_all(const std::string& path, std::string& out, size_t max_bytes) override;
  bool append_durable(const std::string& path, const std::string& data) override;
  bool write_atomic(const std::string& path, const std::string& data) override;
  bool append_fast(const std::string& path, const std::string& data) override;
  bool replace(const std::string& from, const std::string& to) override { return replace_file(full(from), full(to)); }
  bool remove(const std::string& path) override;
  long file_size(const std::string& path) override;
  bool read_range(const std::string& path, long offset, size_t len, std::string& out) override;
  bool for_each_line(const std::string& path, size_t max_line, LineFn fn, void* ctx) override;
  size_t free_bytes() override = 0;

  const std::string& root() const { return root_; }

 protected:
  std::string full(const std::string& path) const { return root_ + "/" + path; }
  // Flush OS buffers of an open file to stable storage.
  virtual bool sync_file(std::FILE* f) = 0;
  // Atomically replace `to` with `from`.
  virtual bool replace_file(const std::string& from, const std::string& to) = 0;

 private:
  std::string root_;
};

}  // namespace elma
