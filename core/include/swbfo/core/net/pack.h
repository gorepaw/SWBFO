#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace swbfo::core::net {

// Packed snapshots (docs/BACKEND.md): a snapshot is encoded as usual, then
// deflated with zlib using an older encoded snapshot the client holds as the
// preset dictionary. Whatever hasn't changed since (people standing about,
// names, gear, most of the player's own status) becomes short back-references,
// so it costs a few bytes instead of its full size every tick.

// Deflates `bytes`, with `dictionary` (empty: none) as the preset dictionary.
std::vector<uint8_t> deflate_with(std::span<const uint8_t> bytes, std::span<const uint8_t> dictionary);

// Inflates what deflate_with made with the same dictionary. Throws PacketError
// if it's corrupt, needs another dictionary, or would exceed max_unpacked.
inline constexpr size_t max_unpacked = 1 << 20;
std::vector<uint8_t> inflate_with(std::span<const uint8_t> packed, std::span<const uint8_t> dictionary);

} // namespace swbfo::core::net
