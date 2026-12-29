#include "swbfo/core/terminal_services.h"

#include <cctype>
#include <cmath>
#include <fstream>
#include <iterator>

#include "swbfo/core/hub.h"
#include "swbfo/core/json.h"

namespace swbfo::core {

namespace {

std::string read_text(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// A template's file name, lower case, without "shared_" and ".iff".
std::string template_stem(std::string_view name) {
    std::string out(name.substr(name.rfind('/') == std::string_view::npos ? 0 : name.rfind('/') + 1));
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (out.starts_with("shared_")) out.erase(0, 7);
    if (out.ends_with(".iff")) out.resize(out.size() - 4);
    return out;
}

// A hub's terminal entries: its [service]s of a terminal's kind and its [mission_terminal]s.
struct Entry {
    std::string name, section, kind;
    Vec3 position;
    double radius = 3;
};

bool terminal_kind(std::string_view kind) {
    return kind == "bank" || kind == "bazaar" || kind == "newsnet" || kind == "starport" || kind == "travel";
}

std::vector<Entry> entries_of(const HubConfig& hub) {
    std::vector<Entry> out;
    for (const net::Vendor& v : hub.vendors) out.push_back({v.name, "service", v.kind, v.position, v.radius});
    for (const net::MissionTerminal& m : hub.mission_terminals) {
        out.push_back({m.name, "mission_terminal", m.kind, m.position, m.radius});
    }
    return out;
}

// Whether a hub entry stands on what's at `at` (game space).
bool stands_on(const Entry& e, const Vec3& at, double on) {
    if (std::hypot(e.position.x - at.x, e.position.z - at.z) > on) return false;
    return e.position.y == 0 || std::abs(e.position.y - at.y) <= 2.5;  // (no Height: on the ground there)
}

bool serves(const Entry& e, const TerminalService& s) {
    if (e.section != s.section) return false;
    if (e.kind == s.kind) return true;
    for (const std::string& k : s.also) {
        if (e.kind == k) return true;
    }
    return false;
}

struct Terminal {
    std::string template_name;
    Vec3 position;
    bool from_hub = false;
};

std::vector<Terminal> terminals_in(const std::filesystem::path& bake) {
    std::vector<Terminal> out;
    std::filesystem::path file = bake;
    file += ".objects.json";
    const std::string text = read_text(file);
    if (text.empty()) return out;
    Json doc;
    try {
        doc = JsonReader(text).read();
    } catch (const std::exception&) {
        return out;
    }
    const Json* objects = doc.get("objects");
    for (const Json& o : objects != nullptr ? objects->items : std::vector<Json>{}) {
        const Json* tpl = o.get("template");
        const Json* pos = o.get("position");
        if (tpl == nullptr || pos == nullptr || pos->items.size() != 3) continue;
        if (tpl->text.find("tangible/terminal/") == std::string::npos) continue;
        const Json* hub = o.get("hub");
        out.push_back({tpl->text, {pos->items[0].number, pos->items[1].number, pos->items[2].number},
                       hub != nullptr && hub->number != 0});
    }
    return out;
}

} // namespace

std::optional<TerminalService> galaxies_terminal_service(std::string_view template_name) {
    const std::string stem = template_stem(template_name);
    if (stem == "terminal_bank") return TerminalService{"service", "bank", {}, false};
    if (stem == "terminal_bazaar") return TerminalService{"service", "bazaar", {}, false};
    if (stem == "terminal_newsnet") return TerminalService{"service", "newsnet", {}, false};
    if (stem == "terminal_travel") return TerminalService{"service", "travel", {"starport"}, false};
    // A starport's space terminals (Jump to Lightspeed's, for launching a
    // ship): one each stands for its starport's travel point.
    if (stem == "terminal_space") return TerminalService{"service", "starport", {"travel"}, true};
    // (Galaxies had no Clone Wars sides: the Republic's and Separatists'
    // terminals stand on generic ones, a pair a town, beside the rest:
    // admin request 267.)
    if (stem == "terminal_mission") return TerminalService{"mission_terminal", "general", {"republic", "separatist"}, false};
    for (const char* kind : {"artisan", "scout", "entertainer", "bounty", "imperial", "rebel"}) {
        if (stem == std::string("terminal_mission_") + kind) return TerminalService{"mission_terminal", kind, {}, false};
    }
    return std::nullopt;
}

std::vector<TerminalCheck> check_terminal_services(const HubConfig& hub, const std::filesystem::path& bake, double on) {
    std::vector<TerminalCheck> out;
    const std::vector<Entry> entries = entries_of(hub);
    for (const Terminal& t : terminals_in(bake)) {
        const std::optional<TerminalService> service = galaxies_terminal_service(t.template_name);
        if (!service) continue;
        TerminalCheck check;
        check.template_name = t.template_name;
        check.position = t.position;
        check.from_hub = t.from_hub;
        check.service = *service;
        const Entry* other = nullptr;
        for (const Entry& e : entries) {
            if (!stands_on(e, t.position, on)) continue;
            if (serves(e, *service)) {
                check.verdict = TerminalCheck::Verdict::ok;
                check.placed_name = e.name;
                check.placed_kind = e.kind;
                break;
            }
            if (e.section == "mission_terminal" || terminal_kind(e.kind)) other = &e;
        }
        if (check.verdict != TerminalCheck::Verdict::ok) {
            if (other != nullptr) {
                check.verdict = TerminalCheck::Verdict::wrong;
                check.placed_name = other->name;
                check.placed_kind = other->kind;
            } else {
                for (const Entry& e : entries) {
                    if (serves(e, *service) &&
                        std::hypot(e.position.x - t.position.x, e.position.z - t.position.z) <= terminal_moved_reach) {
                        check.verdict = TerminalCheck::Verdict::covered;
                        check.placed_name = e.name;
                        check.placed_kind = e.kind;
                        break;
                    }
                }
            }
        }
        for (const HubTown& town : hub.towns) {
            if (std::hypot(town.center.x - t.position.x, town.center.z - t.position.z) <= town.radius) {
                check.town = town.name;
                break;
            }
        }
        out.push_back(std::move(check));
    }
    return out;
}

std::vector<PlacedTerminal> terminals_on_nothing(const HubConfig& hub, const std::filesystem::path& bake, double on) {
    std::vector<PlacedTerminal> out;
    const std::vector<Terminal> terminals = terminals_in(bake);
    if (terminals.empty()) return out;
    for (const Entry& e : entries_of(hub)) {
        if (e.section != "mission_terminal" && !(terminal_kind(e.kind) && e.kind != "starport" && e.kind != "travel")) continue;
        bool on_one = false;
        for (const Terminal& t : terminals) {
            const std::optional<TerminalService> service = galaxies_terminal_service(t.template_name);
            if (!service) continue;
            if (stands_on(e, t.position, on) ||
                (serves(e, *service) && std::hypot(e.position.x - t.position.x, e.position.z - t.position.z) <= terminal_moved_reach)) {
                on_one = true;
            }
        }
        if (!on_one) out.push_back({e.name, e.section, e.kind, e.position});
    }
    return out;
}

const char* verdict_name(TerminalCheck::Verdict verdict) {
    switch (verdict) {
    case TerminalCheck::Verdict::ok: return "ok";
    case TerminalCheck::Verdict::wrong: return "WRONG";
    case TerminalCheck::Verdict::covered: return "covered";
    case TerminalCheck::Verdict::unserved: return "UNSERVED";
    }
    return "?";
}

} // namespace swbfo::core
