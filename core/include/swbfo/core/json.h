#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace swbfo::core {

// A tiny JSON reader, for the exporters' files: a building's sidecar (its
// cells and portals), a planet's .objects.json, a model's glTF. Numbers are
// doubles; a string's \u escapes are skipped (none in them that matters).
struct Json {
    enum class Kind { null, boolean, number, string, array, object } kind = Kind::null;
    double number = 0;
    std::string text;
    std::vector<Json> items;
    std::vector<std::pair<std::string, Json>> fields;
    const Json* get(std::string_view key) const {
        for (const auto& [k, v] : fields) {
            if (k == key) return &v;
        }
        return nullptr;
    }
};

class JsonReader {
public:
    explicit JsonReader(const std::string& text) : s_(text) {}
    Json read();  // throws std::runtime_error on bad JSON

private:
    void space();
    char peek();
    void expect(char c);
    std::string string_value();
    Json value();

    const std::string& s_;
    size_t at_ = 0;
};

} // namespace swbfo::core
