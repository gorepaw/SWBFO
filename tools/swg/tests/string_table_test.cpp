#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

#include "swg/string_table.h"

using namespace swbfo::swg;

namespace {

int failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                \
        }                                                              \
    } while (0)

void put32(std::vector<uint8_t>& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(uint8_t(v >> (8 * i)));
}

// A table as the game writes one: strings (id, checksum, UTF-16 units),
// then names (id, ASCII), in any order.
std::vector<uint8_t> table(const std::vector<std::pair<std::string, std::u16string>>& entries) {
    std::vector<uint8_t> out;
    put32(out, 0xABCD);
    out.push_back(1);
    put32(out, uint32_t(entries.size() + 1));
    put32(out, uint32_t(entries.size()));
    for (size_t i = 0; i < entries.size(); ++i) {
        put32(out, uint32_t(i + 1));
        put32(out, 0xFFFFFFFF);
        put32(out, uint32_t(entries[i].second.size()));
        for (const char16_t c : entries[i].second) {
            out.push_back(uint8_t(c & 0xFF));
            out.push_back(uint8_t(c >> 8));
        }
    }
    for (size_t i = entries.size(); i-- > 0;) {
        put32(out, uint32_t(i + 1));
        put32(out, uint32_t(entries[i].first.size()));
        out.insert(out.end(), entries[i].first.begin(), entries[i].first.end());
    }
    return out;
}

} // namespace

int main() {
    const auto bytes = table({{"bow", u"bow\nYou bow."}, {"cafe", u"café \U0001F600"}, {"empty", u""}});
    const StringTable t = parse_string_table(bytes);
    CHECK(t.size() == 3);
    CHECK(t.at("bow") == "bow\nYou bow.");
    CHECK(t.at("cafe") == "caf\xC3\xA9 \xF0\x9F\x98\x80");
    CHECK(t.at("empty").empty());
    bool threw = false;
    try {
        parse_string_table(std::vector<uint8_t>(bytes.begin(), bytes.begin() + 30));
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
    threw = false;
    try {
        parse_string_table(std::vector<uint8_t>{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13});
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
    if (failures == 0) std::printf("string_table_test: all passed\n");
    return failures == 0 ? 0 : 1;
}
