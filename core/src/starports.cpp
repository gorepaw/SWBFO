#include "swbfo/core/starports.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <format>
#include <fstream>
#include <limits>
#include <map>
#include <optional>

#include "swbfo/core/net/protocol.h"
#include "swbfo/core/world.h"

namespace swbfo::core {

namespace {

// A snapshot line's string field ("key": "value"), or empty.
std::string field_text(const std::string& line, const char* key) {
    const std::string tag = std::format("\"{}\": \"", key);
    const size_t at = line.find(tag);
    if (at == std::string::npos) return {};
    const size_t from = at + tag.size();
    const size_t to = line.find('"', from);
    return to == std::string::npos ? std::string() : line.substr(from, to - from);
}

// A snapshot line's number list ("key": [a, b, ...]): `count` numbers, or nothing.
template <size_t N>
std::optional<std::array<double, N>> field_numbers(const std::string& line, const char* key) {
    const std::string tag = std::format("\"{}\": [", key);
    const size_t at = line.find(tag);
    if (at == std::string::npos) return std::nullopt;
    std::array<double, N> out{};
    const char* p = line.c_str() + at + tag.size();
    for (size_t i = 0; i < N; ++i) {
        while (*p == ' ' || *p == ',') ++p;
        char* end = nullptr;
        out[i] = std::strtod(p, &end);
        if (end == p) return std::nullopt;
        p = end;
    }
    return out;
}

// A starport building's floors' bounds, in its own space.
struct FloorBounds {
    double min_x, max_x, min_y, max_y, min_z, max_z;
};

std::optional<FloorBounds> floor_bounds(const BuildingCollision& collision) {
    if (collision.floors.empty()) return std::nullopt;
    constexpr double inf = std::numeric_limits<double>::infinity();
    FloorBounds b{inf, -inf, inf, -inf, inf, -inf};
    for (const BuildingCollision::Floor& f : collision.floors) {
        for (const Vec3& v : {f.a, f.b, f.c}) {
            b.min_x = std::min(b.min_x, v.x);
            b.max_x = std::max(b.max_x, v.x);
            b.min_y = std::min(b.min_y, v.y);
            b.max_y = std::max(b.max_y, v.y);
            b.min_z = std::min(b.min_z, v.z);
            b.max_z = std::max(b.max_z, v.z);
        }
    }
    return b;
}

// Room under a starport's floors and over them that still counts as in it.
constexpr double below_floors = 6;
constexpr double above_floors = 20;
// How far round its footprint a terminal may stand and still be its.
constexpr double terminal_margin = 2;

} // namespace

bool StarportArea::contains(Vec3 p, double margin) const {
    if (p.y < min_y || p.y > max_y) return false;
    const double dx = p.x - center.x;
    const double dz = p.z - center.z;
    const double lx = dx * axis_x.x + dz * axis_x.z;
    const double lz = dx * axis_z.x + dz * axis_z.z;
    return lx >= min_x - margin && lx <= max_x + margin && lz >= min_z - margin && lz <= max_z + margin;
}

bool starport_template(const std::string& template_name) {
    return template_name.find("starport") != std::string::npos || template_name.find("hangar") != std::string::npos;
}

std::vector<StarportArea> load_starport_areas(const std::filesystem::path& bake, const std::vector<net::Vendor>& vendors,
                                              const std::function<void(const std::string&)>& log) {
    const auto say = [&](const std::string& text) {
        if (log) log(text);
    };
    // Each starport's terminals (one name, one starport).
    std::vector<std::pair<std::string, std::vector<Vec3>>> ports;
    for (const net::Vendor& v : vendors) {
        if (v.kind != "starport") continue;
        auto found = std::find_if(ports.begin(), ports.end(), [&](const auto& p) { return p.first == v.name; });
        if (found == ports.end()) found = ports.insert(ports.end(), {v.name, {}});
        found->second.push_back(v.position);
    }
    if (ports.empty()) return {};
    const std::filesystem::path snapshot = bake.string() + ".objects.json";
    std::ifstream in(snapshot);
    if (!in) {
        say(std::format("no {}: no starport has a Bind Here spot", snapshot.filename().string()));
        return {};
    }
    // The snapshot's starport buildings (an object a line, as export-city writes it).
    std::vector<StarportArea> buildings;
    std::map<std::string, std::optional<FloorBounds>> models;  // each model's collision read once
    for (std::string line; std::getline(in, line);) {
        if (line.find("\"building\": true") == std::string::npos) continue;
        if (!starport_template(field_text(line, "template"))) continue;
        const std::string model = field_text(line, "model");
        const auto position = field_numbers<3>(line, "position");
        const auto basis = field_numbers<9>(line, "basis");
        if (model.empty() || !position || !basis) continue;
        auto cached = models.find(model);
        if (cached == models.end()) {
            std::filesystem::path collision = bake.parent_path() / model;
            collision.replace_extension(".collision");
            std::optional<FloorBounds> bounds;
            try {
                bounds = floor_bounds(load_building_collision(collision));
            } catch (const std::exception& error) {
                say(std::format("starport {}: {}", model, error.what()));
            }
            cached = models.emplace(model, bounds).first;
        }
        if (!cached->second) continue;
        const FloorBounds& b = *cached->second;
        const auto& m = *basis;  // row-major: game = basis * local
        StarportArea area;
        area.center = {(*position)[0], (*position)[1], (*position)[2]};
        const auto level = [](double x, double z) {
            const double len = std::hypot(x, z);
            return len > 1e-9 ? Vec3{x / len, 0, z / len} : Vec3{1, 0, 0};
        };
        area.axis_x = level(m[0], m[6]);
        area.axis_z = level(m[2], m[8]);
        area.min_x = b.min_x;
        area.max_x = b.max_x;
        area.min_z = b.min_z;
        area.max_z = b.max_z;
        area.min_y = area.center.y + b.min_y - below_floors;
        area.max_y = area.center.y + b.max_y + above_floors;
        buildings.push_back(std::move(area));
    }
    // Each starport's: the building most of its terminals stand in.
    std::vector<StarportArea> out;
    for (const auto& [name, terminals] : ports) {
        const StarportArea* best = nullptr;
        size_t best_count = 0;
        for (const StarportArea& building : buildings) {
            size_t count = 0;
            for (const Vec3& t : terminals) {
                Vec3 level = t;
                level.y = building.min_y + below_floors;  // (a terminal's own height isn't always its floor's)
                if (building.contains(level, terminal_margin)) ++count;
            }
            if (count > best_count) {
                best = &building;
                best_count = count;
            }
        }
        if (best == nullptr) {
            say(std::format("{}: no starport building round its terminals, so no Bind Here there", name));
            continue;
        }
        StarportArea area = *best;
        area.name = name;
        out.push_back(std::move(area));
    }
    return out;
}

const StarportArea* starport_area_at(const std::vector<StarportArea>& areas, Vec3 p) {
    for (const StarportArea& area : areas) {
        if (area.contains(p)) return &area;
    }
    return nullptr;
}

BeaconBind decode_beacon_bind(const std::string& text) {
    const size_t tab = text.find('\t');
    if (tab == std::string::npos || tab == 0 || tab + 1 >= text.size()) return {};
    return {text.substr(0, tab), text.substr(tab + 1)};
}

std::string encode_beacon_bind(const BeaconBind& bind) { return bind.planet + "\t" + bind.starport; }

} // namespace swbfo::core
