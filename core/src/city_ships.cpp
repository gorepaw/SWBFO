#include "swbfo/core/city_ships.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <map>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>
#include <span>
#include <stdexcept>

#include "swbfo/core/world.h"

namespace swbfo::core {

namespace {

// The space map's team a side's ship is (its [team]'s Name).
constexpr std::array<std::string_view, city_battle_sides> ship_team{"Rebellion", "Empire", "Republic", "Separatists"};

bool same_name(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

// What a space map gives every ship lifted out of it, read once a process:
// its collision, its hangars' plan, and each side's ship as it stands there
// (lifted to the origin: its box and anchor).
struct Source {
    MapCollision collision;
    HangarPlan plan;
    std::map<int, CapitalShip> geometry;  // by side
};

std::mutex sources_mutex;
std::map<std::string, std::shared_ptr<Source>> sources;

std::shared_ptr<Source> source_of(const Battlefield& space) {
    const std::string key = space.name + "|" + space.terrain.generic_string();
    std::lock_guard lock(sources_mutex);
    if (auto it = sources.find(key); it != sources.end()) return it->second;
    auto source = std::make_shared<Source>();
    if (const std::filesystem::path file = map_collision_path(space.terrain);
        !space.terrain.empty() && std::filesystem::exists(file)) {
        source->collision = load_map_collision(file);
    }
    if (const std::shared_ptr<const World> world = load_battle_world(space)) {
        source->plan = plan_hangars(space, *world);
    }
    sources[key] = source;
    return source;
}

// A stand-in battlefield for lifting a side's ship: its team 0 the side.
Battlefield stand_in(int side) {
    Battlefield field;
    field.name = std::string(ship_team[size_t(side)]) + " city ship";
    field.teams[0].name = std::string(ship_team[size_t(side)]);
    return field;
}

int space_team(const Battlefield& space, int side) {
    for (int i = 0; i < 2; ++i) {
        if (same_name(space.teams[size_t(i)].name, ship_team[size_t(side)])) return i;
    }
    return -1;
}

// Flat geometry for placing (game x, z).
struct P2 {
    double x = 0, z = 0;
};
using Rect = std::array<P2, 4>;

double cross(P2 o, P2 a, P2 b) { return (a.x - o.x) * (b.z - o.z) - (a.z - o.z) * (b.x - o.x); }

bool inside(const Rect& r, P2 p) {
    bool pos = false, neg = false;
    for (size_t i = 0; i < 4; ++i) {
        const double c = cross(r[i], r[(i + 1) % 4], p);
        pos = pos || c > 0;
        neg = neg || c < 0;
    }
    return !(pos && neg);
}

double point_segment(P2 p, P2 a, P2 b) {
    const double dx = b.x - a.x, dz = b.z - a.z;
    const double len2 = dx * dx + dz * dz;
    const double t = len2 > 0 ? std::clamp(((p.x - a.x) * dx + (p.z - a.z) * dz) / len2, 0.0, 1.0) : 0.0;
    return std::hypot(p.x - (a.x + t * dx), p.z - (a.z + t * dz));
}

double point_rect(P2 p, const Rect& r) {
    if (inside(r, p)) return 0;
    double best = 1e300;
    for (size_t i = 0; i < 4; ++i) best = std::min(best, point_segment(p, r[i], r[(i + 1) % 4]));
    return best;
}

double rect_rect(const Rect& a, const Rect& b) {
    double best = 1e300;
    for (const P2& p : a) best = std::min(best, point_rect(p, b));
    for (const P2& p : b) best = std::min(best, point_rect(p, a));
    // (Two rectangles crossing with no corner inside the other: their edges
    // cross, and a corner-to-edge distance alone would miss it.)
    for (size_t i = 0; i < 4 && best > 0; ++i) {
        for (size_t j = 0; j < 4; ++j) {
            const P2 a0 = a[i], a1 = a[(i + 1) % 4], b0 = b[j], b1 = b[(j + 1) % 4];
            const double d1 = cross(a0, a1, b0), d2 = cross(a0, a1, b1);
            const double d3 = cross(b0, b1, a0), d4 = cross(b0, b1, a1);
            if (((d1 > 0) != (d2 > 0)) && ((d3 > 0) != (d4 > 0))) return 0;
        }
    }
    return best;
}

// A ship's box, flat, where it hangs: turned `yaw` round its anchor, taken to `at`.
Rect footprint(const CapitalShip& g, P2 at, double yaw) {
    const double c = std::cos(yaw), s = std::sin(yaw);
    Rect r;
    const std::array<P2, 4> corners{P2{g.box_min.x, g.box_min.z}, P2{g.box_max.x, g.box_min.z},
                                    P2{g.box_max.x, g.box_max.z}, P2{g.box_min.x, g.box_max.z}};
    for (size_t i = 0; i < 4; ++i) {
        const double dx = corners[i].x - g.anchor.x, dz = corners[i].z - g.anchor.z;
        r[i] = {at.x + c * dx + s * dz, at.z - s * dx + c * dz};
    }
    return r;
}

const CapitalShip& geometry_of(const Battlefield& space, int side) {
    const std::shared_ptr<Source> source = source_of(space);
    {
        std::lock_guard lock(sources_mutex);
        if (auto it = source->geometry.find(side); it != source->geometry.end()) return it->second;
    }
    Battlefield field = stand_in(side);
    MapCollision scratch;
    lift_capital_ship(field, 0, space, std::string(city_ship_battlefield(side)), {}, 0, scratch, &source->collision);
    std::lock_guard lock(sources_mutex);
    return source->geometry.emplace(side, field.capital_ships.at(0)).first->second;
}

}  // namespace

std::string_view city_ship_battlefield(int side) {
    switch (side) {
    case 0:
    case 1: return "space_yavin";
    case 2:
    case 3: return "space_kashyyyk";
    default: return {};
    }
}

CityShip lift_city_ship(const Battlefield& space, const CityShipPlacement& at) {
    if (at.side < 0 || at.side >= city_battle_sides) throw std::runtime_error("city ship: no side");
    const std::shared_ptr<Source> source = source_of(space);
    Battlefield field = stand_in(at.side);
    MapCollision collision;
    lift_capital_ship(field, 0, space, std::string(city_ship_battlefield(at.side)), at.at, double(at.yaw), collision,
                      &source->collision);
    CityShip out;
    out.side = at.side;
    out.placement = at;
    out.ship = field.capital_ships.at(0);
    out.hangar = field.posts.at(0);
    out.landing = field.landing_regions;
    out.collision.reserve(collision.triangles.size());
    for (MapCollision::Triangle t : collision.triangles) {
        if (t.part < 0) continue;  // a wreck's: there once its piece is destroyed
        t.part = 0;
        out.collision.push_back(t);
    }
    const int team = space_team(space, at.side);
    for (const ShipPad& pad : source->plan.pads) {
        if (pad.team != team || pad.post >= 0) continue;
        if (!out.ship.contains(out.ship.place(pad.position))) continue;  // (the other side's hangar)
        ShipPad moved = pad;
        moved.position = out.ship.place(pad.position);
        moved.yaw = out.ship.turn(pad.yaw);
        moved.team = at.side;
        out.pads.push_back(moved);
    }
    return out;
}

std::vector<CityShipPlacement> plan_city_ships(const World& world, Vec3 center, double area_radius,
                                               const std::array<Vec3, city_battle_sides>& staging,
                                               const CityShipSpace& space) {
    std::vector<CityShipPlacement> out;
    std::vector<Rect> placed;
    const Heightfield& terrain = world.terrain();
    const auto on_terrain = [&](P2 p) {
        const Vec3 v{p.x, 0, p.z};
        const Vec3 c = terrain.clamp(v);
        return std::abs(c.x - v.x) < 1e-6 && std::abs(c.z - v.z) < 1e-6;
    };
    for (int side = 0; side < city_battle_sides; ++side) {
        const Battlefield* field = space ? space(side) : nullptr;
        if (field == nullptr) continue;
        const CapitalShip* g = nullptr;
        try {
            g = &geometry_of(*field, side);
        } catch (const std::exception&) {
            continue;
        }
        // Its hull's middle beyond its hangar, seen from the town.
        const Vec3 mid = (g->box_min + g->box_max) * 0.5;
        double vx = mid.x - g->anchor.x, vz = mid.z - g->anchor.z;
        if (std::hypot(vx, vz) < 1) vx = 1, vz = 0;
        double dx = staging[size_t(side)].x - center.x, dz = staging[size_t(side)].z - center.z;
        if (std::hypot(dx, dz) < 1) {
            dx = std::cos(side * std::numbers::pi / 2);
            dz = std::sin(side * std::numbers::pi / 2);
        }
        const double len = std::hypot(dx, dz);
        dx /= len;
        dz /= len;
        const float yaw = float(std::atan2(vz, vx) - std::atan2(dz, dx));
        std::optional<P2> found;
        Rect rect{};
        for (double r = area_radius + city_ship_clear; r < area_radius + 6000; r += 20) {
            const P2 at{center.x + dx * r, center.z + dz * r};
            rect = footprint(*g, at, double(yaw));
            if (point_rect({center.x, center.z}, rect) < area_radius + city_ship_clear) continue;
            if (!std::all_of(rect.begin(), rect.end(), on_terrain)) break;  // (further out, no better)
            if (std::any_of(placed.begin(), placed.end(),
                            [&](const Rect& other) { return rect_rect(rect, other) < city_ship_clear; })) {
                continue;
            }
            found = at;
            break;
        }
        if (!found) continue;
        // Its keel: over the ground under its hangar, and clear of the highest under it.
        double highest = -1e300;
        for (int i = 0; i <= 8; ++i) {
            for (int j = 0; j <= 8; ++j) {
                const double u = i / 8.0, w = j / 8.0;
                const double x = (1 - w) * ((1 - u) * rect[0].x + u * rect[1].x) + w * ((1 - u) * rect[3].x + u * rect[2].x);
                const double z = (1 - w) * ((1 - u) * rect[0].z + u * rect[1].z) + w * ((1 - u) * rect[3].z + u * rect[2].z);
                highest = std::max(highest, terrain.height_at(x, z));
            }
        }
        const double keel = std::max(terrain.height_at(found->x, found->z) + city_ship_keel, highest + city_ship_ground_clear);
        CityShipPlacement p;
        p.side = int8_t(side);
        p.at = {found->x, keel - g->box_min.y + g->anchor.y, found->z};
        p.yaw = yaw;
        out.push_back(p);
        placed.push_back(rect);
    }
    return out;
}

std::vector<CityShip> lift_city_ships(std::span<const CityShipPlacement> ships, const CityShipSpace& space,
                                      std::string* error) {
    std::vector<CityShip> out;
    for (const CityShipPlacement& at : ships) {
        const Battlefield* field = space ? space(at.side) : nullptr;
        if (field == nullptr) {
            if (error != nullptr) *error = std::format("no {} for side {}", city_ship_battlefield(at.side), int(at.side));
            continue;
        }
        try {
            out.push_back(lift_city_ship(*field, at));
        } catch (const std::exception& e) {
            if (error != nullptr) *error = e.what();
        }
    }
    return out;
}

std::vector<MapCollision::Triangle> city_ships_collision(std::span<const CityShip> ships) {
    std::vector<MapCollision::Triangle> out;
    size_t n = 0;
    for (const CityShip& s : ships) n += s.collision.size();
    out.reserve(n);
    for (const CityShip& s : ships) out.insert(out.end(), s.collision.begin(), s.collision.end());
    return out;
}

std::optional<size_t> city_ship_of(std::span<const CityShip> ships, int side) {
    for (size_t i = 0; i < ships.size(); ++i) {
        if (ships[i].side == side) return i;
    }
    return std::nullopt;
}

}  // namespace swbfo::core
