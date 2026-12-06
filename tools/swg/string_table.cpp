#include "string_table.h"

#include <stdexcept>
#include <unordered_map>

namespace swbfo::swg {

namespace {

struct Reader {
    std::span<const uint8_t> bytes;
    size_t at = 0;

    void need(size_t n) const {
        if (at + n > bytes.size()) throw std::runtime_error("string table: truncated");
    }
    uint8_t u8() {
        need(1);
        return bytes[at++];
    }
    uint32_t u32() {
        need(4);
        const uint32_t v = uint32_t(bytes[at]) | uint32_t(bytes[at + 1]) << 8 | uint32_t(bytes[at + 2]) << 16 |
                           uint32_t(bytes[at + 3]) << 24;
        at += 4;
        return v;
    }
};

void append_utf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out += char(cp);
    } else if (cp < 0x800) {
        out += char(0xC0 | (cp >> 6));
        out += char(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += char(0xE0 | (cp >> 12));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    } else {
        out += char(0xF0 | (cp >> 18));
        out += char(0x80 | ((cp >> 12) & 0x3F));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    }
}

} // namespace

StringTable parse_string_table(std::span<const uint8_t> bytes) {
    Reader in{bytes};
    if (in.u32() != 0xABCD) throw std::runtime_error("string table: not an .stf");
    in.u8();   // (a flag)
    in.u32();  // the next free id
    const uint32_t count = in.u32();
    if (count > bytes.size() / 8) throw std::runtime_error("string table: bad count");
    std::unordered_map<uint32_t, std::string> texts;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t id = in.u32();
        in.u32();  // (a checksum)
        const uint32_t units = in.u32();
        in.need(size_t(units) * 2);
        std::string text;
        for (uint32_t k = 0; k < units; ++k) {
            uint32_t cp = uint32_t(in.bytes[in.at]) | uint32_t(in.bytes[in.at + 1]) << 8;
            in.at += 2;
            if (cp >= 0xD800 && cp < 0xDC00 && k + 1 < units) {
                const uint32_t low = uint32_t(in.bytes[in.at]) | uint32_t(in.bytes[in.at + 1]) << 8;
                if (low >= 0xDC00 && low < 0xE000) {
                    in.at += 2;
                    ++k;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                }
            }
            append_utf8(text, cp);
        }
        texts[id] = std::move(text);
    }
    StringTable out;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t id = in.u32();
        const uint32_t length = in.u32();
        in.need(length);
        std::string name(reinterpret_cast<const char*>(in.bytes.data() + in.at), length);
        in.at += length;
        if (const auto it = texts.find(id); it != texts.end()) out[std::move(name)] = it->second;
    }
    return out;
}

} // namespace swbfo::swg
