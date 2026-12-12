#include "core/time_util.h"

#include <cstdio>

namespace elma {

int64_t days_from_civil(int64_t y, unsigned m, unsigned d) {
  // Howard Hinnant's algorithm.
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

static void civil_from_days(int64_t z, int64_t& y, unsigned& m, unsigned& d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  y = static_cast<int64_t>(yoe) + era * 400;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1;
  m = mp < 10 ? mp + 3 : mp - 9;
  y += m <= 2;
}

static bool read_digits(const std::string& s, size_t& pos, int count, int& out) {
  if (pos + count > s.size()) return false;
  int v = 0;
  for (int i = 0; i < count; ++i) {
    char c = s[pos + i];
    if (c < '0' || c > '9') return false;
    v = v * 10 + (c - '0');
  }
  pos += count;
  out = v;
  return true;
}

static bool expect(const std::string& s, size_t& pos, char c) {
  if (pos >= s.size() || (s[pos] != c && !(c == 'T' && (s[pos] == 't' || s[pos] == ' ')))) return false;
  ++pos;
  return true;
}

static bool is_leap(int64_t y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

bool parse_rfc3339_ms(const std::string& s, int64_t& out_ms) {
  if (s.size() < 20 || s.size() > 40) return false;
  size_t p = 0;
  int Y, M, D, h, mi, sec;
  if (!read_digits(s, p, 4, Y) || !expect(s, p, '-') || !read_digits(s, p, 2, M) || !expect(s, p, '-') ||
      !read_digits(s, p, 2, D) || !expect(s, p, 'T') || !read_digits(s, p, 2, h) || !expect(s, p, ':') ||
      !read_digits(s, p, 2, mi) || !expect(s, p, ':') || !read_digits(s, p, 2, sec))
    return false;
  static const int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (Y < 1970 || M < 1 || M > 12 || D < 1 || h > 23 || mi > 59 || sec > 60) return false;
  int dim = kDays[M - 1] + ((M == 2 && is_leap(Y)) ? 1 : 0);
  if (D > dim) return false;
  if (sec == 60) sec = 59;  // leap second: clamp
  int ms = 0;
  if (p < s.size() && s[p] == '.') {
    ++p;
    int digits = 0;
    while (p < s.size() && s[p] >= '0' && s[p] <= '9') {
      if (digits < 3) ms = ms * 10 + (s[p] - '0');
      ++digits;
      ++p;
    }
    if (digits == 0 || digits > 9) return false;
    for (int i = digits; i < 3; ++i) ms *= 10;
  }
  int64_t offset_min = 0;
  if (p >= s.size()) return false;
  if (s[p] == 'Z' || s[p] == 'z') {
    ++p;
  } else if (s[p] == '+' || s[p] == '-') {
    int sign = s[p] == '-' ? -1 : 1;
    ++p;
    int oh, om;
    if (!read_digits(s, p, 2, oh) || !expect(s, p, ':') || !read_digits(s, p, 2, om)) return false;
    if (oh > 23 || om > 59) return false;
    offset_min = sign * (oh * 60 + om);
  } else {
    return false;
  }
  if (p != s.size()) return false;
  int64_t days = days_from_civil(Y, static_cast<unsigned>(M), static_cast<unsigned>(D));
  int64_t secs = days * 86400 + h * 3600 + mi * 60 + sec - offset_min * 60;
  out_ms = secs * 1000 + ms;
  return true;
}

static int64_t floor_div(int64_t a, int64_t b) {
  int64_t q = a / b;
  if ((a % b != 0) && ((a < 0) != (b < 0))) --q;
  return q;
}

std::string format_rfc3339_ms(int64_t epoch_ms) {
  int64_t days = floor_div(epoch_ms, 86400000);
  int64_t rem = epoch_ms - days * 86400000;
  int64_t y;
  unsigned m, d;
  civil_from_days(days, y, m, d);
  int h = static_cast<int>(rem / 3600000);
  int mi = static_cast<int>((rem / 60000) % 60);
  int s = static_cast<int>((rem / 1000) % 60);
  int ms = static_cast<int>(rem % 1000);
  char buf[32];
  std::snprintf(buf, sizeof buf, "%04lld-%02u-%02uT%02d:%02d:%02d.%03dZ", static_cast<long long>(y), m, d, h, mi, s,
                ms);
  return buf;
}

std::string reporting_day(int64_t epoch_ms, int32_t utc_offset_minutes) {
  int64_t local = epoch_ms + static_cast<int64_t>(utc_offset_minutes) * 60000;
  int64_t days = floor_div(local, 86400000);
  int64_t y;
  unsigned m, d;
  civil_from_days(days, y, m, d);
  char buf[16];
  std::snprintf(buf, sizeof buf, "%04lld-%02u-%02u", static_cast<long long>(y), m, d);
  return buf;
}

std::string format_local_hhmm(int64_t epoch_ms, int32_t utc_offset_minutes) {
  int64_t local = epoch_ms + static_cast<int64_t>(utc_offset_minutes) * 60000;
  int64_t rem = local - floor_div(local, 86400000) * 86400000;
  char buf[8];
  std::snprintf(buf, sizeof buf, "%02d:%02d", static_cast<int>(rem / 3600000), static_cast<int>((rem / 60000) % 60));
  return buf;
}

}  // namespace elma
