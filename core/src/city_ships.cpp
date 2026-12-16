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

// The point of triangle abc nearest p (Ericson, Real-Time Collision Detection 5.1.5).
Vec3 nearest_on_triangle(Vec3 p, Vec3 a, Vec3 b, Vec3 c) {
    const Vec3 ab = b - a, ac = c - a, ap = p - a;
    const double d1 = ab.dot(ap), d2 = ac.dot(ap);
    if (d1 <= 0 && d2 <= 0) return a;
    const Vec3 bp = p - b;
    const double d3 = ab.dot(bp), d4 = ac.dot(bp);
    if (d3 >= 0 && d4 <= d3) return b;
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return a + ab * (d1 / (d1 - d3));
    const Vec3 cp = p - c;
    const double d5 = ab.dot(cp), d6 = ac.dot(cp);
    if (d6 >= 0 && d5 <= d6) return c;
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return a + ac * (d2 / (d2 - d6));
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    const double denom = 1 / (va + vb + vc);
    return a + ab * (vb * denom) + ac * (vc * denom);
}

// How far `p` is from the nearest of `triangles`.
double distance_to(Vec3 p, std::span<const MapCollision::Triangle> triangles) {
    double best = 1e300;
    for (const MapCollision::Triangle& t : triangles) best = std::min(best, (nearest_on_triangle(p, t.a, t.b, t.c) - p).length());
    return best;
}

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

CityShip lift_city_ship(const Battlefield& space, const CityShipPlacement& at, size_t first) {
    if (at.side < 0 || at.side >= city_battle_sides) throw std::runtime_error("city ship: no side");
    const std::shared_ptr<Source> source = source_of(space);
    Battlefield field = stand_in(at.side);
    MapCollision collision;
    lift_capital_ship(field, 0, space, std::string(city_ship_battlefield(at.side)), at.at, double(at.yaw), collision,
                      &source->collision);
    if (first + field.destructibles.size() > World::max_destructibles) {
        throw std::runtime_error(std::format("city ship: more than {} parts", World::max_destructibles));
    }
    // Its parts, and everything that names them, numbered from `first`.
    const int shift = int(first);
    const auto moved = [&](int i) { return i >= 0 ? i + shift : i; };
    CityShip out;
    out.side = at.side;
    out.placement = at;
    out.ship = field.capital_ships.at(0);
    for (int& i : out.ship.destructibles) i = moved(i);
    out.hangar = field.posts.at(0);
    out.landing = field.landing_regions;
    out.first = first;
    out.parts = std::move(field.destructibles);
    for (Destructible& d : out.parts) d.attackers.clear();  // (a two-sided battle's teams)
    for (SpaceSystem sys : field.space_systems) {
        sys.destructible = moved(sys.destructible);
        sys.owner_team = at.side;
        sys.tickets = 0;  // (CityFleet's)
        out.systems.push_back(std::move(sys));
    }
    for (ShieldLink link : field.shield_links) {
        link.controller = moved(link.controller);
        for (int& t : link.targets) t = moved(t);
        out.shields.push_back(std::move(link));
    }
    for (DestroyLink link : field.destroy_links) {
        link.source = moved(link.source);
        for (int& t : link.targets) t = moved(t);
        out.destroy_links.push_back(std::move(link));
    }
    for (TurretMainframe m : field.turret_mainframes) {
        m.destructible = moved(m.destructible);
        out.turret_mainframes.push_back(std::move(m));
    }
    for (TurretMainframe m : field.destroy_turrets) {
        m.destructible = moved(m.destructible);
        out.destroy_turrets.push_back(std::move(m));
    }
    for (const VehicleSpawn& spawn : field.vehicle_spawns) {
        // (Its side's class: the stand-in's team 0. The hangar's flyers are
        // its pads' business.)
        const int c = spawn.vehicle[0] >= 0 ? spawn.vehicle[0] : spawn.vehicle[1];
        if (spawn.post >= 0 || c < 0 || size_t(c) >= field.vehicles.size()) continue;
        if (field.vehicles[size_t(c)].kind != VehicleKind::turret) continue;
        out.turrets.push_back({spawn.name, field.vehicles[size_t(c)].name, spawn.position, spawn.yaw});
    }
    out.collision.reserve(collision.triangles.size());
    for (MapCollision::Triangle t : collision.triangles) {
        if (t.part != 0) {
            // (A part's n + 1 while it stands, -(n + 1) its wreck's, and
            // moved_part on top for what destroying it moves.)
            const int magnitude = std::abs(int(t.part));
            const int base = magnitude % moved_part;
            const int renumbered = (base != 0 ? base + shift : 0) + (magnitude >= moved_part ? moved_part : 0);
            t.part = int16_t(t.part > 0 ? renumbered : -renumbered);
        }
        out.collision.push_back(t);
    }
    // Its guns on its hull only (bug report 36): a box takes in what's near
    // the ship on its map too, the Star Destroyer's a frigate's three guns,
    // 170 m off its hull, left floating.
    std::erase_if(out.turrets, [&](const CityTurret& t) { return distance_to(t.position, out.collision) > city_turret_on_hull; });
    const int team = space_team(space, at.side);
    for (const ShipPad& pad : source->plan.pads) {
        if (pad.team != team || pad.post >= 0) continue;
        if (!out.ship.contains(out.ship.place(pad.position))) continue;  // (the other side's hangar)
        ShipPad placed = pad;
        placed.position = out.ship.place(pad.position);
        placed.yaw = out.ship.turn(pad.yaw);
        placed.team = at.side;
        out.pads.push_back(placed);
    }
    return out;
}

std::vector<CityShipPlacement> plan_city_ships(const World& world, Vec3 center, double area_radius,
                                               const std::array<Vec3, city_battle_sides>& staging,
                                               const CityShipSpace& space) {
    const Heightfield& terrain = world.terrain();
    const auto on_terrain = [&](P2 p) {
        const Vec3 v{p.x, 0, p.z};
        const Vec3 c = terrain.clamp(v);
        return std::abs(c.x - v.x) < 1e-6 && std::abs(c.z - v.z) < 1e-6;
    };
    // A ring (bug report 33: one by one, each as near as it fit, at its own
    // height, they looked haphazard): each ship a quarter turn from the
    // next, from the first side's staging direction, each the nearest
    // quarter to its own side's; its hangar facing the town.
    struct Ship {
        int side;
        const CapitalShip* g;
        double dx, dz;
        float yaw;
        P2 at{};
        Rect rect{};
        bool room = false;
    };
    std::vector<Ship> ships;
    double first = 0;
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
        double angle = std::atan2(dz, dx);
        if (ships.empty()) {
            first = angle;
        } else {
            const double quarter = std::numbers::pi / 2;
            angle = first + std::round((angle - first) / quarter) * quarter;
        }
        dx = std::cos(angle);
        dz = std::sin(angle);
        ships.push_back({side, g, dx, dz, float(std::atan2(vz, vx) - angle)});
    }
    // Every hull's near edge the same way from the middle: the least that
    // keeps each city_ship_clear clear of the area and of the others. A
    // ship off the terrain's edge there has no room (further out, no better).
    const P2 middle{center.x, center.z};
    for (double edge = area_radius + city_ship_clear; edge < area_radius + 6000; edge += 25) {
        bool clear = true;
        for (size_t i = 0; i < ships.size() && clear; ++i) {
            Ship& ship = ships[i];
            ship.room = false;
            for (double r = 0; r < edge + 6000; r += 2) {
                const P2 at{center.x + ship.dx * r, center.z + ship.dz * r};
                const Rect rect = footprint(*ship.g, at, double(ship.yaw));
                if (point_rect(middle, rect) < edge) continue;  // (still over the area, or short of the edge: on)
                ship.at = at;
                ship.rect = rect;
                ship.room = std::all_of(rect.begin(), rect.end(), on_terrain);
                break;
            }
            if (!ship.room) continue;
            for (size_t j = 0; j < i; ++j) {
                if (ships[j].room && rect_rect(ship.rect, ships[j].rect) < city_ship_clear) clear = false;
            }
        }
        if (clear) break;
    }
    // One keel for them all: city_ship_keel over the town's middle, and
    // city_ship_ground_clear over the highest ground under any of them.
    double keel = terrain.height_at(center.x, center.z) + city_ship_keel;
    for (const Ship& ship : ships) {
        if (!ship.room) continue;
        const Rect& rect = ship.rect;
        for (int i = 0; i <= 8; ++i) {
            for (int j = 0; j <= 8; ++j) {
                const double u = i / 8.0, w = j / 8.0;
                const double x = (1 - w) * ((1 - u) * rect[0].x + u * rect[1].x) + w * ((1 - u) * rect[3].x + u * rect[2].x);
                const double z = (1 - w) * ((1 - u) * rect[0].z + u * rect[1].z) + w * ((1 - u) * rect[3].z + u * rect[2].z);
                keel = std::max(keel, terrain.height_at(x, z) + city_ship_ground_clear);
            }
        }
    }
    std::vector<CityShipPlacement> out;
    for (const Ship& ship : ships) {
        if (!ship.room) continue;
        CityShipPlacement p;
        p.side = int8_t(ship.side);
        p.at = {ship.at.x, keel - ship.g->box_min.y + ship.g->anchor.y, ship.at.z};
        p.yaw = ship.yaw;
        out.push_back(p);
    }
    return out;
}

std::vector<CityShip> lift_city_ships(std::span<const CityShipPlacement> ships, const CityShipSpace& space,
                                      std::string* error) {
    std::vector<CityShip> out;
    size_t first = 0;
    for (const CityShipPlacement& at : ships) {
        const Battlefield* field = space ? space(at.side) : nullptr;
        if (field == nullptr) {
            if (error != nullptr) *error = std::format("no {} for side {}", city_ship_battlefield(at.side), int(at.side));
            continue;
        }
        try {
            out.push_back(lift_city_ship(*field, at, first));
            first += out.back().parts.size();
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

CityFleet::CityFleet(std::span<const CityShip> ships, double tickets) {
    field_.name = "city ships";
    for (const CityShip& ship : ships) {
        if (field_.destructibles.size() < ship.first + ship.parts.size()) {
            field_.destructibles.resize(ship.first + ship.parts.size());
            sides_.resize(ship.first + ship.parts.size(), -1);
        }
        std::copy(ship.parts.begin(), ship.parts.end(), field_.destructibles.begin() + std::ptrdiff_t(ship.first));
        std::fill_n(sides_.begin() + std::ptrdiff_t(ship.first), ship.parts.size(), int8_t(ship.side));
        field_.space_systems.insert(field_.space_systems.end(), ship.systems.begin(), ship.systems.end());
        field_.shield_links.insert(field_.shield_links.end(), ship.shields.begin(), ship.shields.end());
        field_.destroy_links.insert(field_.destroy_links.end(), ship.destroy_links.begin(), ship.destroy_links.end());
        field_.turret_mainframes.insert(field_.turret_mainframes.end(), ship.turret_mainframes.begin(),
                                        ship.turret_mainframes.end());
        field_.destroy_turrets.insert(field_.destroy_turrets.end(), ship.destroy_turrets.begin(),
                                      ship.destroy_turrets.end());
        // Where it hangs, its team its side, and its hangar's landing regions
        // (bot boarders: whose ship a point is aboard, and where they land).
        CapitalShip placed = ship.ship;
        placed.team = ship.side;
        field_.capital_ships.push_back(std::move(placed));
        field_.landing_regions.insert(field_.landing_regions.end(), ship.landing.begin(), ship.landing.end());
    }
    // What each side's systems cost: city_system_share of its tickets, by Battlefront's points.
    for (int side = 0; side < city_battle_sides; ++side) {
        double points = 0;
        for (const SpaceSystem& sys : field_.space_systems) {
            if (sys.owner_team == side && sys.points > 0) points += sys.points;
        }
        for (SpaceSystem& sys : field_.space_systems) {
            if (sys.owner_team == side && sys.points > 0 && points > 0) {
                sys.tickets = city_system_share * tickets * sys.points / points;
            }
        }
    }
    ship_loss_tickets_ = city_ship_loss_share * tickets;
    health_.reserve(field_.destructibles.size());
    for (const Destructible& d : field_.destructibles) health_.push_back(float(d.max_health));
    for (const ShieldLink& link : field_.shield_links) shields_.push_back(link.max_shield);
}

std::optional<CityFleet::Loss> CityFleet::destroyed(size_t index) {
    std::optional<Loss> out;
    for (const SpaceSystem& sys : field_.space_systems) {
        if (sys.destructible != int(index) || sys.owner_team < 0 || sys.tickets <= 0) continue;
        if (!out) out = Loss{sys.owner_team};
        out->tickets += sys.tickets;
    }
    if (out && lost(out->side)) {
        out->ship = true;
        out->tickets += ship_loss_tickets_;
    }
    return out;
}

bool CityFleet::lost(int side) const {
    bool any = false;
    for (const SpaceSystem& sys : field_.space_systems) {
        if (sys.owner_team != side || sys.tickets <= 0 || sys.destructible < 0) continue;
        if (alive(size_t(sys.destructible))) return false;
        any = true;
    }
    return any;
}

void CityFleet::wire(std::vector<uint8_t>& health, std::vector<uint8_t>& shields) const {
    const auto share = [](double left, double full) {
        if (left <= 0 || full <= 0) return uint8_t(0);
        return uint8_t(std::clamp(std::ceil(left / full * 255.0), 1.0, 255.0));
    };
    health.resize(health_.size());
    for (size_t i = 0; i < health_.size(); ++i) health[i] = share(health_[i], field_.destructibles[i].max_health);
    shields.resize(shields_.size());
    for (size_t i = 0; i < shields_.size(); ++i) shields[i] = share(shields_[i], field_.shield_links[i].max_shield);
}

bool CityFleet::set_wire(std::span<const uint8_t> health, std::span<const uint8_t> shields) {
    if (health.size() != health_.size() || shields.size() != shields_.size()) return false;
    bool changed = false;
    for (size_t i = 0; i < health.size(); ++i) {
        const float h = float(health[i] / 255.0 * field_.destructibles[i].max_health);
        changed = changed || (h > 0) != (health_[i] > 0);
        health_[i] = h;
    }
    for (size_t i = 0; i < shields.size(); ++i) shields_[i] = shields[i] / 255.0 * field_.shield_links[i].max_shield;
    return changed;
}

std::optional<size_t> city_hangar_of(std::span<const CityShip> ships, const CityFleet* fleet, int side) {
    if (fleet != nullptr && fleet->lost(side)) return std::nullopt;
    return city_ship_of(ships, side);
}

}  // namespace swbfo::core
