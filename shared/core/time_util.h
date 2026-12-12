// UTC timestamp parsing/formatting without relying on platform timegm().
#pragma once

#include <cstdint>
#include <string>

namespace elma {

// Parses RFC 3339 / ISO-8601 timestamps such as
//   2026-12-12T09:00:00Z, 2026-12-12T09:00:00.123Z, 2026-12-12T11:00:00+02:00
// into milliseconds since the Unix epoch (UTC). Returns false if malformed.
bool parse_rfc3339_ms(const std::string& text, int64_t& out_ms);

// Formats epoch milliseconds as "YYYY-MM-DDTHH:MM:SS.mmmZ".
std::string format_rfc3339_ms(int64_t epoch_ms);

// Reporting day ("YYYY-MM-DD") of an instant for a fixed UTC offset in minutes.
std::string reporting_day(int64_t epoch_ms, int32_t utc_offset_minutes);

// Local "HH:MM" for a fixed UTC offset, used for on-watch display only.
std::string format_local_hhmm(int64_t epoch_ms, int32_t utc_offset_minutes);

// Days since 1970-01-01 for a civil date (proleptic Gregorian).
int64_t days_from_civil(int64_t y, unsigned m, unsigned d);

}  // namespace elma
