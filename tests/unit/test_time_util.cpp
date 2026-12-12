#include <doctest.h>

#include "core/time_util.h"
#include "core/util.h"
#include "hal/buttons.h"

using namespace elma;

TEST_CASE("time: RFC 3339 parsing and formatting") {
  int64_t ms = 0;
  REQUIRE(parse_rfc3339_ms("2026-12-12T09:00:00Z", ms));
  CHECK(format_rfc3339_ms(ms) == "2026-12-12T09:00:00.000Z");
  REQUIRE(parse_rfc3339_ms("2026-12-12T09:00:00.1Z", ms));
  CHECK(format_rfc3339_ms(ms) == "2026-12-12T09:00:00.100Z");
  int64_t a, b;
  REQUIRE(parse_rfc3339_ms("2026-12-12T11:30:00+02:30", a));
  REQUIRE(parse_rfc3339_ms("2026-12-12T09:00:00Z", b));
  CHECK(a == b);
  REQUIRE(parse_rfc3339_ms("2024-02-29T23:59:59.999Z", ms));
  CHECK(format_rfc3339_ms(ms + 1) == "2024-03-01T00:00:00.000Z");
  for (const char* bad : {"2026-12-12", "2026-12-12T09:00:00", "2026-02-30T00:00:00Z", "2026-13-01T00:00:00Z",
                          "2025-02-29T00:00:00Z", "2026-12-12T09:00:00ZZ", "", "garbage-garbage-garbage"})
    CHECK_FALSE(parse_rfc3339_ms(bad, ms));
}

TEST_CASE("time: reporting day honours the configured offset") {
  int64_t ms;
  REQUIRE(parse_rfc3339_ms("2026-12-12T23:30:00Z", ms));
  CHECK(reporting_day(ms, 0) == "2026-12-12");
  CHECK(reporting_day(ms, 60) == "2026-12-13");
  CHECK(reporting_day(ms, -120) == "2026-12-12");
  CHECK(format_local_hhmm(ms, 60) == "00:30");
}

TEST_CASE("util: identifiers and crc") {
  CHECK(is_valid_identifier("apple-0042"));
  CHECK(is_valid_identifier("a.b_c:d-1"));
  CHECK_FALSE(is_valid_identifier(""));
  CHECK_FALSE(is_valid_identifier("has space"));
  CHECK_FALSE(is_valid_identifier(std::string(65, 'a')));
  CHECK_FALSE(is_valid_identifier("quote\""));
  CHECK(crc32("123456789", 9) == 0xCBF43926u);
  CHECK(short_id("abc", 5) == "abc");
  CHECK(short_id("apple-orchard-0042", 5) == "\xE2\x80\xA6" "0042");
}

TEST_CASE("buttons: short, long and debounce") {
  hal::ButtonClassifier b(hal::Button::Primary);
  hal::ButtonEvent ev;
  uint32_t t = 1000;
  // Bounce shorter than the debounce window is ignored.
  CHECK_FALSE(b.feed(true, t, ev));
  CHECK_FALSE(b.feed(false, t + 5, ev));
  CHECK_FALSE(b.feed(false, t + 100, ev));
  // Short press.
  t = 2000;
  bool got = false;
  for (uint32_t dt = 0; dt <= 200; dt += 10) got |= b.feed(dt < 150, t + dt, ev);
  CHECK(got);
  CHECK(ev.press == hal::Press::Short);
  // Long press fires while held and not again on release.
  t = 5000;
  int longs = 0, shorts = 0;
  for (uint32_t dt = 0; dt <= 1500; dt += 10)
    if (b.feed(dt < 1200, t + dt, ev)) (ev.press == hal::Press::Long ? longs : shorts)++;
  CHECK(longs == 1);
  CHECK(shorts == 0);
}
