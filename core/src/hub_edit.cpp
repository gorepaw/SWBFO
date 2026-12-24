#include "swbfo/core/hub_edit.h"

#include <cctype>
#include <cmath>
#include <format>
#include <fstream>
#include <iterator>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace swbfo::core {

namespace {

std::string_view trimmed(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

bool same_key(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
    }
    return true;
}

// A line of the text: what's on it, its ending ("\r\n", "\n" or none, the last).
struct Line {
    std::string body;
    std::string end;
};

std::vector<Line> split_lines(std::string_view text) {
    std::vector<Line> lines;
    while (!text.empty()) {
        const size_t nl = text.find('\n');
        if (nl == std::string_view::npos) {
            lines.push_back({std::string(text), ""});
            break;
        }
        std::string_view body = text.substr(0, nl);
        std::string end = "\n";
        if (!body.empty() && body.back() == '\r') {
            body.remove_suffix(1);
            end = "\r\n";
        }
        lines.push_back({std::string(body), end});
        text.remove_prefix(nl + 1);
    }
    return lines;
}

bool is_header(std::string_view line) {
    const std::string_view t = trimmed(line);
    return t.size() >= 2 && t.front() == '[' && t.back() == ']';
}

bool is_comment_or_blank(std::string_view line) {
    const std::string_view t = trimmed(line);
    return t.empty() || t.front() == ';' || t.front() == '#';
}

// A key line's key (Ini::parse's: before its '='), or nothing.
std::optional<std::string_view> key_of(std::string_view line) {
    if (is_comment_or_blank(line) || is_header(line)) return std::nullopt;
    const size_t equals = line.find('=');
    if (equals == std::string_view::npos) return std::nullopt;
    return trimmed(line.substr(0, equals));
}

// The number written plainly: two decimals, no "-0.00".
std::string fixed2(double v) {
    std::string s = std::format("{:.2f}", v);
    if (s == "-0.00") s = "0.00";
    return s;
}

} // namespace

std::string_view hub_place_kind_name(HubPlaceKind kind) {
    switch (kind) {
    case HubPlaceKind::person: return "npc";
    case HubPlaceKind::vendor: return "vendor";
    case HubPlaceKind::mission_terminal: return "mission_terminal";
    case HubPlaceKind::workbench: return "workbench";
    case HubPlaceKind::quartermaster: return "quartermaster";
    case HubPlaceKind::recruiter: return "recruiter";
    case HubPlaceKind::lair: return "lair";
    case HubPlaceKind::camp: return "camp";
    }
    return "?";
}

bool hub_place_has_yaw(HubPlaceKind kind) { return kind == HubPlaceKind::person; }

std::vector<int> ini_header_lines(std::string_view text) {
    std::vector<int> out;
    int number = 0;
    for (const Line& l : split_lines(text)) {
        ++number;
        if (is_header(l.body)) out.push_back(number);
    }
    return out;
}

std::string edit_ini_section(std::string_view text, size_t section, std::span<const IniKeyEdit> edits) {
    std::vector<Line> lines = split_lines(text);
    // The file's own line ending, for lines put in (its first line's).
    std::string ending = "\n";
    for (const Line& l : lines) {
        if (!l.end.empty()) {
            ending = l.end;
            break;
        }
    }
    // The section's lines: from its header to the next one.
    size_t begin = 0, n = 0;
    bool found = section == 0;
    for (size_t i = 0; i < lines.size() && !found; ++i) {
        if (is_header(lines[i].body) && ++n == section) {
            begin = i + 1;
            found = true;
        }
    }
    if (!found) throw std::runtime_error(std::format("no section {} in the file", section));
    size_t end = begin;
    while (end < lines.size() && !is_header(lines[end].body)) ++end;

    for (const IniKeyEdit& edit : edits) {
        // Its last line in the section (the one Ini::Section::get reads).
        std::optional<size_t> at;
        for (size_t i = begin; i < end; ++i) {
            const auto key = key_of(lines[i].body);
            if (key && same_key(*key, edit.key)) at = i;
        }
        if (!edit.value) {
            // Every line of it goes (a repeated key's too).
            for (size_t i = end; i-- > begin;) {
                const auto key = key_of(lines[i].body);
                if (key && same_key(*key, edit.key)) {
                    lines.erase(lines.begin() + std::ptrdiff_t(i));
                    --end;
                }
            }
            continue;
        }
        if (at) {
            std::string& body = lines[*at].body;
            const size_t equals = body.find('=');
            size_t value_at = equals + 1;
            while (value_at < body.size() && (body[value_at] == ' ' || body[value_at] == '\t')) ++value_at;
            // (A value written with nothing after its '=' gets the one space.)
            body = value_at == equals + 1 ? body.substr(0, equals + 1) + " " + *edit.value
                                          : body.substr(0, value_at) + *edit.value;
            continue;
        }
        // In after its Position line, or its last key line, or its header.
        size_t after = begin;  // (the line it goes in front of)
        bool placed = false;
        for (size_t i = begin; i < end; ++i) {
            const auto key = key_of(lines[i].body);
            if (key && same_key(*key, "Position")) {
                after = i + 1;
                placed = true;
            }
        }
        if (!placed) {
            for (size_t i = begin; i < end; ++i) {
                if (key_of(lines[i].body)) after = i + 1;
            }
        }
        // The line before it ends now, if it was the file's last.
        if (after > 0 && lines[after - 1].end.empty()) lines[after - 1].end = ending;
        lines.insert(lines.begin() + std::ptrdiff_t(after), Line{edit.key + " = " + *edit.value, ending});
        ++end;
    }
    std::string out;
    out.reserve(text.size() + 64);
    for (const Line& l : lines) {
        out += l.body;
        out += l.end;
    }
    return out;
}

std::string galaxies_point_text(Vec3 game) { return fixed2(-game.x) + " " + fixed2(game.z); }

std::string galaxies_yaw_text(double game_yaw) {
    // HubPerson: game yaw = pi - degrees * pi / 180.
    double degrees = (std::numbers::pi - game_yaw) * 180 / std::numbers::pi;
    degrees = std::fmod(degrees, 360.0);
    if (degrees < 0) degrees += 360;
    std::string s = std::format("{:.1f}", degrees);
    if (s == "360.0" || s == "0.0" || s == "-0.0") return "0";
    if (s.ends_with(".0")) s.resize(s.size() - 2);
    return s;
}

std::string height_text(double y) { return fixed2(y); }

std::optional<std::filesystem::path> checkout_root(const std::filesystem::path& file) {
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::weakly_canonical(file, ec);
    if (ec) dir = std::filesystem::absolute(file, ec);
    dir = dir.parent_path();
    while (!dir.empty()) {
        if (std::filesystem::exists(dir / ".git", ec)) return dir;
        const std::filesystem::path up = dir.parent_path();
        if (up == dir) break;
        dir = up;
    }
    return std::nullopt;
}

std::string read_file_text(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot open " + path.string());
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void write_file_text(const std::filesystem::path& path, std::string_view text) {
    std::filesystem::path temp = path;
    temp += ".editing";
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        if (!file) throw std::runtime_error("cannot write " + temp.string());
        file.write(text.data(), std::streamsize(text.size()));
        if (!file) throw std::runtime_error("cannot write " + temp.string());
    }
    std::error_code ec;
    std::filesystem::rename(temp, path, ec);
    if (ec) {
        std::filesystem::remove(temp, ec);
        throw std::runtime_error("cannot replace " + path.string());
    }
}

} // namespace swbfo::core
