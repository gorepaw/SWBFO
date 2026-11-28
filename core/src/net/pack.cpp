#include "swbfo/core/net/pack.h"

#include <algorithm>
#include <stdexcept>

#include <zlib.h>

#include "swbfo/core/net/bytes.h"

namespace swbfo::core::net {

namespace {

// Raw deflate (no zlib header or checksum: the protocol already frames and the
// decoder checks the result), level 1: the fastest, and nearly as small on
// data that is mostly back-references.
constexpr int window_bits = -15;
constexpr int level = 1;

} // namespace

std::vector<uint8_t> deflate_with(std::span<const uint8_t> bytes, std::span<const uint8_t> dictionary) {
    z_stream z{};
    if (deflateInit2(&z, level, Z_DEFLATED, window_bits, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
        throw std::runtime_error("deflateInit2 failed");
    }
    // The window is 32 KB: only the dictionary's last 32 KB can be referred to.
    if (!dictionary.empty()) {
        const size_t keep = std::min<size_t>(dictionary.size(), 32768);
        deflateSetDictionary(&z, dictionary.data() + dictionary.size() - keep, uInt(keep));
    }
    std::vector<uint8_t> out(deflateBound(&z, uLong(bytes.size())) + 16);
    z.next_in = const_cast<Bytef*>(bytes.data());
    z.avail_in = uInt(bytes.size());
    z.next_out = out.data();
    z.avail_out = uInt(out.size());
    const int result = deflate(&z, Z_FINISH);
    out.resize(out.size() - z.avail_out);
    deflateEnd(&z);
    if (result != Z_STREAM_END) {
        throw std::runtime_error("deflate failed");
    }
    return out;
}

std::vector<uint8_t> inflate_with(std::span<const uint8_t> packed, std::span<const uint8_t> dictionary) {
    z_stream z{};
    if (inflateInit2(&z, window_bits) != Z_OK) {
        throw PacketError("inflateInit2 failed");
    }
    if (!dictionary.empty()) {
        const size_t keep = std::min<size_t>(dictionary.size(), 32768);
        // Raw inflate takes the dictionary up front (no header asks for it).
        inflateSetDictionary(&z, dictionary.data() + dictionary.size() - keep, uInt(keep));
    }
    std::vector<uint8_t> out(std::min<size_t>(max_unpacked, std::max<size_t>(4096, packed.size() * 8)));
    z.next_in = const_cast<Bytef*>(packed.data());
    z.avail_in = uInt(packed.size());
    size_t produced = 0;
    int result = Z_OK;
    for (;;) {
        z.next_out = out.data() + produced;
        z.avail_out = uInt(out.size() - produced);
        result = inflate(&z, Z_FINISH);
        produced = out.size() - z.avail_out;
        if (result == Z_STREAM_END) {
            break;
        }
        if ((result == Z_BUF_ERROR || result == Z_OK) && z.avail_out == 0 && out.size() < max_unpacked) {
            out.resize(std::min(max_unpacked, out.size() * 2));
            continue;
        }
        inflateEnd(&z);
        throw PacketError("corrupt packed snapshot");
    }
    inflateEnd(&z);
    out.resize(produced);
    return out;
}

} // namespace swbfo::core::net
