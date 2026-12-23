#include "news.h"

#include <algorithm>
#include <cstdint>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace swbfo::launcher {

namespace {

std::string lower_ascii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') {
            c = char(c - 'A' + 'a');
        }
    }
    return s;
}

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
    } else if (cp < 0x110000) {
        out += char(0xF0 | (cp >> 18));
        out += char(0x80 | ((cp >> 12) & 0x3F));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    }
}

// `name` is what's between '&' and ';'. False when it isn't one we know.
bool decode_entity(const std::string& name, std::string& out) {
    if (name.size() > 1 && name[0] == '#') {
        uint32_t cp = 0;
        const bool hex = name[1] == 'x' || name[1] == 'X';
        const size_t from = hex ? 2 : 1;
        if (from >= name.size() || name.size() - from > 7) {
            return false;
        }
        for (size_t i = from; i < name.size(); ++i) {
            const char c = name[i];
            int d = -1;
            if (c >= '0' && c <= '9') d = c - '0';
            else if (hex && c >= 'a' && c <= 'f') d = c - 'a' + 10;
            else if (hex && c >= 'A' && c <= 'F') d = c - 'A' + 10;
            if (d < 0) {
                return false;
            }
            cp = cp * (hex ? 16 : 10) + uint32_t(d);
        }
        if (cp == 0 || cp >= 0x110000) {
            return false;
        }
        append_utf8(out, cp == 0xA0 ? ' ' : cp);
        return true;
    }
    static const std::pair<const char*, uint32_t> named[] = {
        {"amp", '&'},       {"lt", '<'},         {"gt", '>'},         {"quot", '"'},       {"apos", '\''},
        {"nbsp", ' '},      {"hellip", 0x2026},  {"mdash", 0x2014},   {"ndash", 0x2013},   {"rsquo", 0x2019},
        {"lsquo", 0x2018},  {"ldquo", 0x201C},   {"rdquo", 0x201D},   {"times", 0xD7},     {"deg", 0xB0},
        {"rarr", 0x2192},   {"larr", 0x2190},    {"middot", 0xB7},    {"bull", 0x2022},    {"minus", 0x2212},
        {"plusmn", 0xB1},   {"copy", 0xA9},      {"eacute", 0xE9},
    };
    for (const auto& [n, cp] : named) {
        if (name == n) {
            append_utf8(out, cp);
            return true;
        }
    }
    return false;
}

// Collects runs for the block being built, collapsing whitespace across runs.
struct Builder {
    std::string site;
    std::vector<NewsBlock> blocks;
    NewsBlock current;
    bool open = false;
    int strong = 0;
    std::string href;
    bool space_pending = false;

    void start(NewsBlock::Kind kind) {
        finish();
        current = NewsBlock{};
        current.kind = kind;
        open = true;
    }
    void finish() {
        if (open) {
            if (!current.runs.empty()) {
                blocks.push_back(std::move(current));
            }
            current = NewsBlock{};
            open = false;
        }
        space_pending = false;
    }
    void line_break() { space_pending = open && !current.runs.empty(); }
    // Decoded text (entities already resolved).
    void text(const std::string& t) {
        for (const char c : t) {
            if (c == ' ' || c == '\n' || c == '\r' || c == '\t') {
                space_pending = open && !current.runs.empty();
                continue;
            }
            if (!open) {
                start(NewsBlock::paragraph);
            }
            // A space between runs ends the earlier one, so a link's underline starts at its text.
            if (space_pending) {
                current.runs.back().text += ' ';
                space_pending = false;
            }
            const bool is_strong = strong > 0;
            if (current.runs.empty() || current.runs.back().strong != is_strong || current.runs.back().href != href) {
                current.runs.push_back(NewsRun{{}, is_strong, href});
            }
            current.runs.back().text += c;
        }
    }
    std::string absolute(const std::string& link) const {
        if (link.rfind("http://", 0) == 0 || link.rfind("https://", 0) == 0) {
            return link;
        }
        if (!link.empty() && link[0] == '/' && (link.size() < 2 || link[1] != '/')) {
            return site + link;
        }
        return {};  // relative, mailto:, javascript: and the like: plain text
    }
};

// The value of attribute `name` in a tag's text (after the tag name).
std::string attribute(const std::string& tag, const std::string& name) {
    const std::string low = lower_ascii(tag);
    size_t at = 0;
    while ((at = low.find(name, at)) != std::string::npos) {
        const bool word_start = at == 0 || low[at - 1] == ' ' || low[at - 1] == '\t' || low[at - 1] == '\n';
        size_t i = at + name.size();
        while (i < low.size() && low[i] == ' ') ++i;
        if (!word_start || i >= low.size() || low[i] != '=') {
            at += name.size();
            continue;
        }
        ++i;
        while (i < low.size() && low[i] == ' ') ++i;
        if (i >= tag.size()) {
            return {};
        }
        const char quote = tag[i];
        if (quote == '"' || quote == '\'') {
            const size_t end = tag.find(quote, i + 1);
            return end == std::string::npos ? std::string{} : tag.substr(i + 1, end - i - 1);
        }
        size_t end = i;
        while (end < tag.size() && tag[end] != ' ' && tag[end] != '>') ++end;
        return tag.substr(i, end - i);
    }
    return {};
}

} // namespace

std::vector<NewsBlock> html_blocks(const std::string& html, const std::string& site) {
    Builder b;
    b.site = site;
    std::string pending;  // text since the last tag, entities decoded
    size_t i = 0;
    const auto flush = [&] {
        b.text(pending);
        pending.clear();
    };
    while (i < html.size()) {
        const char c = html[i];
        if (c == '&') {
            const size_t semi = html.find(';', i + 1);
            if (semi != std::string::npos && semi - i <= 10 && decode_entity(html.substr(i + 1, semi - i - 1), pending)) {
                i = semi + 1;
                continue;
            }
            pending += c;
            ++i;
            continue;
        }
        if (c != '<') {
            pending += c;
            ++i;
            continue;
        }
        if (html.compare(i, 4, "<!--") == 0) {
            const size_t close = html.find("-->", i + 4);
            i = close == std::string::npos ? html.size() : close + 3;
            continue;
        }
        const size_t end = html.find('>', i + 1);
        if (end == std::string::npos) {
            pending += html.substr(i);
            break;
        }
        flush();
        const std::string inside = html.substr(i + 1, end - i - 1);
        i = end + 1;
        const bool closing = !inside.empty() && inside[0] == '/';
        size_t name_end = closing ? 1 : 0;
        while (name_end < inside.size() && inside[name_end] != ' ' && inside[name_end] != '/' &&
               inside[name_end] != '\t' && inside[name_end] != '\n') {
            ++name_end;
        }
        const std::string name = lower_ascii(inside.substr(closing ? 1 : 0, name_end - (closing ? 1 : 0)));
        const bool is_heading = name.size() == 2 && name[0] == 'h' && name[1] >= '1' && name[1] <= '6';
        if (name == "p" || name == "li" || is_heading) {
            if (closing) {
                b.finish();
            } else {
                b.start(name == "li" ? NewsBlock::item : is_heading ? NewsBlock::heading : NewsBlock::paragraph);
            }
        } else if (name == "ul" || name == "ol" || name == "div" || name == "blockquote" || name == "table" ||
                   name == "tr") {
            b.finish();
        } else if (name == "br") {
            b.line_break();
        } else if (name == "strong" || name == "b" || name == "code") {
            b.strong = std::max(0, b.strong + (closing ? -1 : 1));
        } else if (name == "a") {
            b.href = closing ? std::string{} : b.absolute(attribute(inside.substr(name_end), "href"));
        } else if (name == "script" || name == "style") {
            if (!closing) {
                const size_t close = lower_ascii(html).find("</" + name, i);
                i = close == std::string::npos ? html.size() : close;
            }
        }
    }
    flush();
    b.finish();
    return std::move(b.blocks);
}

std::string news_anchor(const std::string& date, const std::string& title, const std::string& version) {
    if (!version.empty()) {
        return "v" + version;
    }
    std::string out = date + "-";
    bool dash = true;
    for (const char ch : lower_ascii(title)) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) {
            out += ch;
            dash = false;
        } else if (!dash) {
            out += '-';
            dash = true;
        }
    }
    while (!out.empty() && out.back() == '-') {
        out.pop_back();
    }
    return out;
}

std::string news_date_text(const std::string& date) {
    static const char* months[] = {"January", "February", "March",     "April",   "May",      "June",
                                   "July",    "August",   "September", "October", "November", "December"};
    if (date.size() != 10 || date[4] != '-' || date[7] != '-') {
        return date;
    }
    for (const size_t i : {0, 1, 2, 3, 5, 6, 8, 9}) {
        if (date[i] < '0' || date[i] > '9') {
            return date;
        }
    }
    const int month = (date[5] - '0') * 10 + (date[6] - '0');
    const int day = (date[8] - '0') * 10 + (date[9] - '0');
    if (month < 1 || month > 12 || day < 1 || day > 31) {
        return date;
    }
    return std::to_string(day) + " " + months[month - 1] + " " + date.substr(0, 4);
}

std::vector<NewsPost> parse_news(const std::string& json_text, const std::string& site) {
    const nlohmann::json j = nlohmann::json::parse(json_text, nullptr, false);
    if (!j.is_array()) {
        throw std::runtime_error("news.json is not a list");
    }
    const auto str = [](const nlohmann::json& o, const char* key) {
        const auto it = o.find(key);
        return it != o.end() && it->is_string() ? it->get<std::string>() : std::string{};
    };
    std::vector<NewsPost> posts;
    for (const auto& p : j) {
        if (!p.is_object()) {
            continue;
        }
        NewsPost post;
        post.date = str(p, "date");
        post.title = str(p, "title");
        if (post.date.empty() || post.title.empty()) {
            continue;
        }
        post.tag = str(p, "tag") == "patch" ? "patch" : "news";
        post.version = str(p, "version");
        post.url = site + "/news.html#" + news_anchor(post.date, post.title, post.version);
        post.blocks = html_blocks(str(p, "body_html"), site);
        posts.push_back(std::move(post));
    }
    // Newest first, as the site sorts; same-day posts keep news.json's order.
    std::stable_sort(posts.begin(), posts.end(), [](const NewsPost& a, const NewsPost& b) { return a.date > b.date; });
    return posts;
}

} // namespace swbfo::launcher
