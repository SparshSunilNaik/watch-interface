#include "storage/stdio_fs.h"

namespace elma {

bool StdioFileSystem::exists(const std::string& path) {
  std::FILE* f = std::fopen(full(path).c_str(), "rb");
  if (!f) return false;
  std::fclose(f);
  return true;
}

long StdioFileSystem::file_size(const std::string& path) {
  std::FILE* f = std::fopen(full(path).c_str(), "rb");
  if (!f) return -1;
  long size = -1;
  if (std::fseek(f, 0, SEEK_END) == 0) size = std::ftell(f);
  std::fclose(f);
  return size;
}

bool StdioFileSystem::read_all(const std::string& path, std::string& out, size_t max_bytes) {
  out.clear();
  std::FILE* f = std::fopen(full(path).c_str(), "rb");
  if (!f) return false;
  char buf[512];
  bool ok = true;
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) {
    if (out.size() + n > max_bytes) {
      ok = false;
      break;
    }
    out.append(buf, n);
  }
  if (std::ferror(f)) ok = false;
  std::fclose(f);
  return ok;
}

bool StdioFileSystem::append_durable(const std::string& path, const std::string& data) {
  std::FILE* f = std::fopen(full(path).c_str(), "ab");
  if (!f) return false;
  bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
  ok = (std::fflush(f) == 0) && ok;
  ok = sync_file(f) && ok;
  ok = (std::fclose(f) == 0) && ok;
  return ok;
}

bool StdioFileSystem::append_fast(const std::string& path, const std::string& data) {
  std::FILE* f = std::fopen(full(path).c_str(), "ab");
  if (!f) return false;
  bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
  ok = (std::fclose(f) == 0) && ok;
  return ok;
}

bool StdioFileSystem::write_atomic(const std::string& path, const std::string& data) {
  const std::string target = full(path);
  const std::string tmp = target + ".tmp";
  std::FILE* f = std::fopen(tmp.c_str(), "wb");
  if (!f) return false;
  bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
  ok = (std::fflush(f) == 0) && ok;
  ok = sync_file(f) && ok;
  ok = (std::fclose(f) == 0) && ok;
  if (!ok) {
    std::remove(tmp.c_str());
    return false;
  }
  return replace_file(tmp, target);
}

bool StdioFileSystem::remove(const std::string& path) {
  return std::remove(full(path).c_str()) == 0 || !exists(path);
}

bool StdioFileSystem::read_range(const std::string& path, long offset, size_t len, std::string& out) {
  out.clear();
  std::FILE* f = std::fopen(full(path).c_str(), "rb");
  if (!f) return false;
  bool ok = std::fseek(f, offset, SEEK_SET) == 0;
  if (ok) {
    out.resize(len);
    size_t n = std::fread(&out[0], 1, len, f);
    ok = n == len;
    out.resize(n);
  }
  std::fclose(f);
  return ok;
}

bool StdioFileSystem::for_each_line(const std::string& path, size_t max_line, LineFn fn, void* ctx) {
  std::FILE* f = std::fopen(full(path).c_str(), "rb");
  if (!f) return false;
  std::string line;
  line.reserve(256);
  long offset = 0;
  long line_start = 0;
  bool truncated = false;
  char buf[256];
  size_t n;
  bool keep_going = true;
  while (keep_going && (n = std::fread(buf, 1, sizeof buf, f)) > 0) {
    for (size_t i = 0; i < n && keep_going; ++i, ++offset) {
      char c = buf[i];
      if (c == '\n') {
        keep_going = fn(ctx, line_start, line, truncated);
        line.clear();
        truncated = false;
        line_start = offset + 1;
      } else if (line.size() < max_line) {
        line.push_back(c);
      } else {
        truncated = true;
      }
    }
  }
  // A final line without '\n' is a torn write: report it as truncated.
  if (keep_going && (!line.empty() || truncated)) fn(ctx, line_start, line, true);
  std::fclose(f);
  return true;
}

}  // namespace elma
