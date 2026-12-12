#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace elma {

uint32_t crc32(const void* data, size_t len);

// Identifiers exchanged on the wire: 1..64 chars of [A-Za-z0-9._:-].
bool is_valid_identifier(const std::string& s);

// Short human-friendly suffix of an identifier for on-watch display.
std::string short_id(const std::string& s, size_t max_chars);

}  // namespace elma
