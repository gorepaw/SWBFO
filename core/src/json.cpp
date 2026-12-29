#include "swbfo/core/json.h"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <format>
#include <stdexcept>

namespace swbfo::core {

Json JsonReader::read() {
    Json out = value();
    space();
    if (at_ != s_.size()) throw std::runtime_error("trailing text in JSON");
    return out;
}

void JsonReader::space() {
    while (at_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[at_]))) ++at_;
}

char JsonReader::peek() {
    space();
    if (at_ >= s_.size()) throw std::runtime_error("JSON ends early");
    return s_[at_];
}

void JsonReader::expect(char c) {
    if (peek() != c) throw std::runtime_error(std::format("JSON: expected '{}' at {}", c, at_));
    ++at_;
}

std::string JsonReader::string_value() {
    expect('"');
    std::string out;
    while (at_ < s_.size() && s_[at_] != '"') {
        if (s_[at_] == '\\' && at_ + 1 < s_.size()) {
            ++at_;
            const char e = s_[at_];
            out += e == 'n' ? '\n' : e == 't' ? '\t' : e;
            if (e == 'u') at_ += 4;  // (none in a sidecar that matters)
        } else {
            out += s_[at_];
        }
        ++at_;
    }
    expect('"');
    return out;
}

Json JsonReader::value() {
    Json v;
    const char c = peek();
    if (c == '{') {
        v.kind = Json::Kind::object;
        ++at_;
        if (peek() == '}') return ++at_, v;
        for (;;) {
            std::string key = string_value();
            expect(':');
            v.fields.emplace_back(std::move(key), value());
            if (peek() == ',') {
                ++at_;
                continue;
            }
            expect('}');
            return v;
        }
    }
    if (c == '[') {
        v.kind = Json::Kind::array;
        ++at_;
        if (peek() == ']') return ++at_, v;
        for (;;) {
            v.items.push_back(value());
            if (peek() == ',') {
                ++at_;
                continue;
            }
            expect(']');
            return v;
        }
    }
    if (c == '"') {
        v.kind = Json::Kind::string;
        v.text = string_value();
        return v;
    }
    for (const char* word : {"true", "false", "null"}) {
        if (s_.compare(at_, std::strlen(word), word) == 0) {
            at_ += std::strlen(word);
            v.kind = word[0] == 'n' ? Json::Kind::null : Json::Kind::boolean;
            v.number = word[0] == 't';
            return v;
        }
    }
    char* end = nullptr;
    v.kind = Json::Kind::number;
    v.number = std::strtod(s_.c_str() + at_, &end);
    if (end == s_.c_str() + at_) throw std::runtime_error(std::format("JSON: bad value at {}", at_));
    at_ = size_t(end - s_.c_str());
    return v;
}

} // namespace swbfo::core
