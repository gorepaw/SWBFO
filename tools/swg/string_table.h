#pragma once

#include <cstdint>
#include <map>
#include <span>
#include <string>

namespace swbfo::swg {

// A string table (string/<language>/<name>.stf): its strings by name, as
// UTF-8. The file: a magic 0xABCD, a byte, the next free id, a count; then
// each string (id, a checksum, a length in UTF-16 units, the UTF-16LE
// text); then each name (id, a length, the ASCII name).
using StringTable = std::map<std::string, std::string>;

// Throws std::runtime_error on malformed data.
StringTable parse_string_table(std::span<const uint8_t> bytes);

} // namespace swbfo::swg
