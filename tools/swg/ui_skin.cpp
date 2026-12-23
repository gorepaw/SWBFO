#include "swg/ui_skin.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <map>
#include <ostream>
#include <stdexcept>

#include "swg/image.h"

namespace swbfo::swg {

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return out;
}

std::string_view trim(std::string_view s) {
    const size_t start = s.find_first_not_of(" \t\r\n");
    if (start == std::string_view::npos) {
        return {};
    }
    return s.substr(start, s.find_last_not_of(" \t\r\n") - start + 1);
}

bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool is_name_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == ':' || c == '.';
}

std::string json_string(std::string_view s) {
    std::string out = "\"";
    for (const char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                out += std::format("\\u{:04x}", int(c));
            } else {
                out += c;
            }
        }
    }
    return out + "\"";
}

std::string read_text(TreLibrary& library, const std::string& path) {
    const std::vector<uint8_t> bytes = library.read(path);
    return std::string(bytes.begin(), bytes.end());
}

std::vector<UiElement> load_markup(TreLibrary& library, const std::string& path, std::ostream& log, int depth = 0);

// `elements` with each <include> (at any depth) replaced by the elements of
// the file it names (ui/<text>), as Galaxies' loader does.
void expand_includes(TreLibrary& library, std::vector<UiElement>& elements, std::ostream& log, int depth) {
    for (size_t i = 0; i < elements.size(); ++i) {
        if (elements[i].tag != "include") {
            expand_includes(library, elements[i].children, log, depth);
            continue;
        }
        const std::string included = "ui/" + lower(trim(elements[i].text));
        std::vector<UiElement> inner;
        if (depth < 8) {
            try {
                inner = load_markup(library, included, log, depth + 1);
            } catch (const std::exception& e) {
                log << "skipped include " << included << ": " << e.what() << "\n";
            }
        }
        elements.erase(elements.begin() + std::ptrdiff_t(i));
        elements.insert(elements.begin() + std::ptrdiff_t(i), std::make_move_iterator(inner.begin()),
                        std::make_move_iterator(inner.end()));
        i += inner.size();
        --i;
    }
}

std::vector<UiElement> load_markup(TreLibrary& library, const std::string& path, std::ostream& log, int depth) {
    std::vector<UiElement> elements = parse_ui_markup(read_text(library, path));
    expand_includes(library, elements, log, depth);
    return elements;
}

struct Entry {
    const UiElement* element = nullptr;
    std::string path;
    std::string scope;  // the namespace it sits in
};

void collect(const UiElement& element, const std::string& parent, std::vector<Entry>& entries,
             std::set<std::string>& known) {
    std::string path = parent;
    if (const std::string* name = element.attribute("name")) {
        path = parent.empty() ? lower(*name) : parent + "." + lower(*name);
        if (known.insert(path).second) {
            entries.push_back({&element, path, parent});
        }
    }
    for (const UiElement& child : element.children) {
        collect(child, path, entries, known);
    }
}

// Whether an attribute's value may name another object (not a colour, a
// number, a sound, a palette entry or a font).
bool may_reference(const std::string& key, const std::string& value) {
    if (value.empty() || value[0] == '#' || key.starts_with("pal") || key.ends_with("sound") ||
        key.find("textstyle") != std::string::npos || key == "source" || key == "sourcefile") {
        return false;
    }
    return std::any_of(value.begin(), value.end(), [](unsigned char c) { return std::isalpha(c); }) &&
           value.find(',') == std::string::npos;
}

struct Texture {
    uint32_t width = 0;
    uint32_t height = 0;
};

// Decodes texture/<name>.dds into out_dir/textures/<as>.png. False (logged)
// if it can't.
bool export_texture(TreLibrary& library, const std::string& source, const std::string& as,
                    const std::filesystem::path& out_dir, std::map<std::string, Texture>& textures, std::ostream& log) {
    static std::set<std::string> failed;  // logged once each
    if (textures.contains(as)) {
        return true;
    }
    if (failed.contains(as)) {
        return false;
    }
    const std::string path = "texture/" + source + ".dds";
    try {
        const ImageRgba image = decode_dds(library.read(path));
        const std::filesystem::path png = out_dir / "textures" / (as + ".png");
        std::filesystem::create_directories(png.parent_path());
        write_png(png, image);
        textures[as] = {image.width, image.height};
        return true;
    } catch (const std::exception& e) {
        // (A later patch empties a file to delete it: "not a DDS file".)
        log << "skipped " << path << ": " << e.what() << "\n";
        failed.insert(as);
        return false;
    }
}

int to_int(const std::string* value, int fallback = 0) {
    if (value == nullptr) {
        return fallback;
    }
    try {
        return std::stoi(*value);
    } catch (const std::exception&) {
        return fallback;
    }
}

std::vector<int> to_ints(const std::string& value) {
    std::vector<int> out;
    size_t start = 0;
    while (start <= value.size()) {
        const size_t comma = value.find(',', start);
        const std::string part(trim(std::string_view(value).substr(start, comma == std::string::npos ? std::string::npos
                                                                                                    : comma - start)));
        try {
            out.push_back(std::stoi(part));
        } catch (const std::exception&) {
            out.push_back(0);
        }
        if (comma == std::string::npos) {
            break;
        }
        start = comma + 1;
    }
    return out;
}

const UiElement* find_tag(const std::vector<UiElement>& elements, std::string_view tag) {
    for (const UiElement& element : elements) {
        if (element.tag == tag) {
            return &element;
        }
        if (const UiElement* found = find_tag(element.children, tag)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

const std::string* UiElement::attribute(std::string_view key) const {
    for (const auto& [k, v] : attributes) {
        if (k == key) {
            return &v;
        }
    }
    return nullptr;
}

std::vector<UiElement> parse_ui_markup(std::string_view s) {
    std::vector<UiElement> roots;
    std::vector<UiElement> open;
    size_t i = 0;
    const auto add_text = [&](std::string_view text) {
        if (!open.empty()) {
            open.back().text += text;
        }
    };
    const auto finish = [&](UiElement&& element) {
        (open.empty() ? roots : open.back().children).push_back(std::move(element));
    };
    while (i < s.size()) {
        const size_t lt = s.find('<', i);
        if (lt == std::string_view::npos) {
            add_text(s.substr(i));
            break;
        }
        add_text(s.substr(i, lt - i));
        if (lt + 1 >= s.size()) {
            break;
        }
        if (s[lt + 1] == '!' || s[lt + 1] == '?') {
            const size_t gt = s.find('>', lt);
            i = gt == std::string_view::npos ? s.size() : gt + 1;
            continue;
        }
        if (s[lt + 1] == '/') {
            const size_t gt = s.find('>', lt);
            if (gt == std::string_view::npos) {
                throw std::runtime_error("unterminated closing tag");
            }
            const std::string name = lower(trim(s.substr(lt + 2, gt - lt - 2)));
            if (open.empty() || open.back().tag != name) {
                throw std::runtime_error(std::format("</{}> closes <{}>", name, open.empty() ? "" : open.back().tag));
            }
            UiElement done = std::move(open.back());
            open.pop_back();
            finish(std::move(done));
            i = gt + 1;
            continue;
        }
        size_t p = lt + 1;
        while (p < s.size() && is_name_char(s[p])) {
            ++p;
        }
        UiElement element;
        element.tag = lower(s.substr(lt + 1, p - lt - 1));
        bool closed = false;
        while (true) {
            while (p < s.size() && is_space(s[p])) {
                ++p;
            }
            if (p >= s.size()) {
                throw std::runtime_error("unterminated <" + element.tag + ">");
            }
            if (s[p] == '/' && p + 1 < s.size() && s[p + 1] == '>') {
                p += 2;
                closed = true;
                break;
            }
            if (s[p] == '>') {
                ++p;
                break;
            }
            const size_t key_start = p;
            while (p < s.size() && !is_space(s[p]) && s[p] != '=' && s[p] != '>' && s[p] != '/') {
                ++p;
            }
            std::string key = lower(s.substr(key_start, p - key_start));
            while (p < s.size() && is_space(s[p])) {
                ++p;
            }
            std::string value;
            if (p < s.size() && s[p] == '=') {
                ++p;
                while (p < s.size() && is_space(s[p])) {
                    ++p;
                }
                if (p < s.size() && (s[p] == '\'' || s[p] == '"')) {
                    const char quote = s[p++];
                    while (p < s.size() && s[p] != quote) {
                        if (s[p] == '\\' && p + 1 < s.size()) {
                            value += s[p++];
                        }
                        value += s[p++];
                    }
                    ++p;
                } else {
                    while (p < s.size() && !is_space(s[p]) && s[p] != '>') {
                        value += s[p++];
                    }
                }
            }
            if (key.empty()) {
                ++p;  // a stray character: step past it
                continue;
            }
            element.attributes.emplace_back(std::move(key), std::move(value));
        }
        if (closed) {
            finish(std::move(element));
        } else {
            open.push_back(std::move(element));
        }
        i = p;
    }
    if (!open.empty()) {
        throw std::runtime_error("<" + open.back().tag + "> never closes");
    }
    return roots;
}

std::string resolve_ui_reference(std::string_view ref, std::string_view scope, const std::set<std::string>& known) {
    std::string r = lower(trim(ref));
    if (r.empty()) {
        return {};
    }
    if (r[0] == '/') {
        r.erase(0, 1);
        return known.contains(r) ? r : std::string();
    }
    std::string ns = lower(scope);
    while (true) {
        const std::string candidate = ns.empty() ? r : ns + "." + r;
        if (known.contains(candidate)) {
            return candidate;
        }
        if (ns.empty()) {
            return {};
        }
        const size_t dot = ns.rfind('.');
        ns = dot == std::string::npos ? std::string() : ns.substr(0, dot);
    }
}

size_t export_ui_skin(TreLibrary& library, const std::filesystem::path& out_dir, std::ostream& log) {
    std::filesystem::create_directories(out_dir / "textures");
    const std::vector<UiElement> styles_file = load_markup(library, "ui/ui_styles.inc", log);
    std::vector<Entry> entries;
    std::set<std::string> known;
    for (const UiElement& element : styles_file) {
        collect(element, "", entries, known);
    }

    std::map<std::string, Texture> textures;
    // tag -> path -> JSON object text
    std::map<std::string, std::map<std::string, std::string>> styles;
    std::map<std::string, std::string> palettes;
    size_t count = 0;
    for (const Entry& entry : entries) {
        const UiElement& element = *entry.element;
        if (element.tag == "namespace") {
            continue;
        }
        if (element.tag == "palette") {
            const std::string name = entry.path.substr(entry.path.rfind('.') + 1);
            if (palettes.contains(name)) {
                continue;
            }
            std::string json = "{";
            for (const auto& [key, value] : element.attributes) {
                if (key != "name") {
                    json += std::format("{}{}: {}", json.size() > 1 ? ", " : "", json_string(key), json_string(value));
                }
            }
            palettes[name] = json + "}";
            continue;
        }
        std::vector<std::pair<std::string, std::string>> attributes = element.attributes;
        // An animated image: its first frame.
        if (element.tag == "imagestyle" && element.attribute("source") == nullptr) {
            for (const UiElement& child : element.children) {
                if (child.tag == "imageframe" && child.attribute("source") != nullptr) {
                    attributes.emplace_back("source", *child.attribute("source"));
                    if (const std::string* rect = child.attribute("sourcerect")) {
                        attributes.emplace_back("sourcerect", *rect);
                    }
                    break;
                }
            }
        }
        std::string json = "{";
        const auto add = [&](const std::string& key, const std::string& value_json) {
            json += std::format("{}{}: {}", json.size() > 1 ? ", " : "", json_string(key), value_json);
        };
        for (const auto& [key, raw] : attributes) {
            if (key == "name") {
                continue;
            }
            if (key == "source") {
                std::string texture = lower(trim(raw));
                const size_t colon = texture.find(':');
                if (colon != std::string::npos) {
                    std::string blend = texture.substr(0, colon);
                    if (blend.starts_with("ui_shader_")) {
                        blend.erase(0, 10);
                    }
                    add("blend", json_string(blend));
                    texture.erase(0, colon + 1);
                }
                add("source", json_string(texture));
                export_texture(library, texture, texture, out_dir, textures, log);
                continue;
            }
            if (key == "sourcerect" || key == "size" || key == "hotspot" || key == "margin") {
                std::string list = "[";
                for (const int v : to_ints(raw)) {
                    list += std::format("{}{}", list.size() > 1 ? ", " : "", v);
                }
                add(key, list + "]");
                continue;
            }
            std::string value = raw;
            if (may_reference(key, raw)) {
                const std::string resolved = resolve_ui_reference(raw, entry.scope, known);
                if (!resolved.empty()) {
                    value = resolved;
                }
            }
            add(key, json_string(value));
        }
        styles[element.tag][entry.path] = json + "}";
        ++count;
    }

    // Fonts: every ui/font/<name>.inc (the Japanese ones are in a folder).
    std::map<std::string, std::string> fonts;
    for (const std::string& path : library.paths()) {
        if (!path.starts_with("ui/font/") || !path.ends_with(".inc") || path.find('/', 8) != std::string::npos) {
            continue;
        }
        std::vector<UiElement> parsed;
        try {
            parsed = parse_ui_markup(read_text(library, path));
        } catch (const std::exception& e) {
            log << "skipped " << path << ": " << e.what() << "\n";
            continue;
        }
        const UiElement* style = find_tag(parsed, "textstyle");
        if (style == nullptr || style->attribute("name") == nullptr) {
            log << "skipped " << path << ": no TextStyle (a patch emptied it)\n";
            continue;
        }
        const int line = to_int(style->attribute("leading"), 12);
        std::vector<std::string> pages;
        std::string glyphs;
        for (const UiElement& glyph : style->children) {
            const std::string* file = glyph.attribute("sourcefile");
            const std::string* rect_text = glyph.attribute("sourcerect");
            if (glyph.tag != "fontcharacter" || file == nullptr || rect_text == nullptr) {
                continue;
            }
            int code = to_int(glyph.attribute("code"), -1);
            if (code < 0) {
                const std::string* name = glyph.attribute("name");
                try {
                    code = name != nullptr ? std::stoi(*name, nullptr, 16) : -1;
                } catch (const std::exception&) {
                    code = -1;
                }
            }
            if (code <= 0) {
                continue;  // the missing-character box
            }
            const std::string source = lower(trim(*file));
            const std::string page_name = "font_" + source.substr(source.rfind('/') + 1);
            auto found = std::find(pages.begin(), pages.end(), page_name);
            if (found == pages.end()) {
                if (!export_texture(library, source, page_name, out_dir, textures, log)) {
                    continue;
                }
                pages.push_back(page_name);
                found = pages.end() - 1;
            }
            const Texture& page = textures[page_name];
            const std::vector<int> r = to_ints(*rect_text);
            if (r.size() < 4 || page.width == 0 || page.height == 0) {
                continue;
            }
            const int pre = to_int(glyph.attribute("advancepre"));
            const int advance = to_int(glyph.attribute("advance"));
            const double w = double(page.width), h = double(page.height);
            glyphs += std::format("{}[{}, {}, {}, {}, {}, 0, {}, {:.6f}, {:.6f}, {:.6f}, {:.6f}]",
                                  glyphs.empty() ? "" : ", ", code, found - pages.begin(), advance, pre,
                                  pre + r[2] - r[0], r[3] - r[1], r[0] / w, r[2] / w, r[1] / h, r[3] / h);
        }
        if (glyphs.empty()) {
            log << "skipped " << path << ": no glyphs\n";
            continue;
        }
        std::string page_list;
        for (const std::string& page : pages) {
            page_list += (page_list.empty() ? "" : ", ") + json_string(page);
        }
        fonts[lower(*style->attribute("name"))] =
            std::format("{{\"line_height\": {}, \"pages\": [{}], \"glyphs\": [{}]}}", line, page_list, glyphs);
    }

    // Textures only Galaxies' HUD layouts and screens use (not a style):
    // the skin draws them (game/ui/swg_skin.gd): the radar's ring, and the
    // planetary map's pictures of the ground planets (the world map zoomed
    // out).
    for (const char* hud : {"ui_radar_2", "ui_map_corellia", "ui_map_dantooine", "ui_map_dathomir", "ui_map_endor",
                            "ui_map_lok", "ui_map_naboo", "ui_map_rori", "ui_map_talus", "ui_map_tatooine",
                            "ui_map_yavin4"}) {
        export_texture(library, hud, hud, out_dir, textures, log);
    }

    std::ofstream out(out_dir / "skin.json", std::ios::binary);
    out << "{\n\"source\": \"Galaxies ui/ui_styles.inc and ui/font (swgtool export-ui-skin)\",\n\"styles\": {";
    bool first_tag = true;
    for (const auto& [tag, by_path] : styles) {
        out << (first_tag ? "\n" : ",\n") << json_string(tag) << ": {";
        first_tag = false;
        bool first = true;
        for (const auto& [path, json] : by_path) {
            out << (first ? "\n" : ",\n") << json_string(path) << ": " << json;
            first = false;
        }
        out << "\n}";
    }
    out << "},\n\"palettes\": {";
    bool first = true;
    for (const auto& [name, json] : palettes) {
        out << (first ? "\n" : ",\n") << json_string(name) << ": " << json;
        first = false;
    }
    out << "},\n\"textures\": {";
    first = true;
    for (const auto& [name, texture] : textures) {
        out << (first ? "\n" : ",\n") << json_string(name) << ": [" << texture.width << ", " << texture.height << "]";
        first = false;
    }
    out << "},\n\"fonts\": {";
    first = true;
    for (const auto& [name, json] : fonts) {
        out << (first ? "\n" : ",\n") << json_string(name) << ": " << json;
        first = false;
    }
    out << "}\n}\n";
    if (!out) {
        throw std::runtime_error("cannot write " + (out_dir / "skin.json").string());
    }
    log << std::format("{} styles, {} palettes, {} fonts, {} textures\n", count, palettes.size(), fonts.size(),
                       textures.size());
    return count;
}

} // namespace swbfo::swg
