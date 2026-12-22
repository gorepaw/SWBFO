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
// (lifted to the origin: its box and anchor) and the side its hangar opens on.
struct Source {
    MapCollision collision;
    HangarPlan plan;
    std::map<int, CapitalShip> geometry;  // by side
    std::map<int, Vec3> mouth;            // by side: city_ship_mouth's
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

// Where a ray from `o` along `d` meets triangle abc, as a share of d
// (Moller-Trumbore), or -1.
double ray_triangle(Vec3 o, Vec3 d, Vec3 a, Vec3 b, Vec3 c) {
    const Vec3 e1 = b - a, e2 = c - a;
    const Vec3 p{d.y * e2.z - d.z * e2.y, d.z * e2.x - d.x * e2.z, d.x * e2.y - d.y * e2.x};
    const double det = e1.dot(p);
    if (std::abs(det) < 1e-12) return -1;
    const double inv = 1 / det;
    const Vec3 s = o - a;
    const double u = s.dot(p) * inv;
    if (u < 0 || u > 1) return -1;
    const Vec3 q{s.y * e1.z - s.z * e1.y, s.z * e1.x - s.x * e1.z, s.x * e1.y - s.y * e1.x};
    const double v = d.dot(q) * inv;
    if (v < 0 || u + v > 1) return -1;
    const double t = e2.dot(q) * inv;
    return t > 0 ? t : -1;
}

// The side of a ship's hull its hangar opens on, flat, in its space map (bug
// report 79: its hangar is to face the town square on, and which side of
// the hull that is is the model's, not its nose's). Rays from the hangar's
// middle (the anchor: its landing region's, which reaches out past the
// mouth) every degree round, at heights over and under it, out to the
// hull's box: those that leave the box without meeting the ship go out
// through a mouth. Of the runs of such bearings, the one the hangar's pads
// face (the way its ships launch: the Providence's hangar is open on both
// sides), else the widest; its middle, turned to the nearest side of the
// box (each ship lies square in its space map). `lifted`: its collision,
// lifted to the origin unturned (the anchor at the origin); `facing`: its
// pads' facings added up (zero: none).
std::optional<Vec3> hangar_side(const CapitalShip& g, const MapCollision& lifted, Vec3 facing) {
    const Vec3 lo = g.box_min - g.anchor, hi = g.box_max - g.anchor;
    constexpr std::array<double, 5> heights{-10, -5, 0, 5, 10};
    std::vector<const MapCollision::Triangle*> band;
    for (const MapCollision::Triangle& t : lifted.triangles) {
        if ((t.blocks & blocks_vehicles) == 0) continue;
        const double y0 = std::min({t.a.y, t.b.y, t.c.y}), y1 = std::max({t.a.y, t.b.y, t.c.y});
        if (y1 >= heights.front() && y0 <= heights.back()) band.push_back(&t);
    }
    constexpr int bearings = 360;
    const auto bearing = [](double i) {
        const double a = i * 2 * std::numbers::pi / bearings;
        return Vec3{std::cos(a), 0, std::sin(a)};
    };
    std::array<bool, bearings> open{};
    for (int i = 0; i < bearings; ++i) {
        const Vec3 d = bearing(i);
        // To the box's edge.
        double reach = 1e300;
        if (d.x > 1e-9) reach = std::min(reach, hi.x / d.x);
        if (d.x < -1e-9) reach = std::min(reach, lo.x / d.x);
        if (d.z > 1e-9) reach = std::min(reach, hi.z / d.z);
        if (d.z < -1e-9) reach = std::min(reach, lo.z / d.z);
        for (const double h : heights) {
            const Vec3 o{0, h, 0};
            const bool met = std::any_of(band.begin(), band.end(), [&](const MapCollision::Triangle* t) {
                const double hit = ray_triangle(o, d, t->a, t->b, t->c);
                return hit > 0 && hit < reach;
            });
            if (!met) {
                open[size_t(i)] = true;
                break;
            }
        }
    }
    // The runs of open bearings, round the circle: the pads' way, else the widest.
    const double pads = std::hypot(facing.x, facing.z);
    std::optional<Vec3> best;
    double best_score = -1e300;
    for (int start = 0; start < bearings; ++start) {
        if (!open[size_t(start)] || open[size_t((start + bearings - 1) % bearings)]) continue;
        int length = 0;
        while (length < bearings && open[size_t((start + length) % bearings)]) ++length;
        const Vec3 middle = bearing(start + (length - 1) * 0.5);
        const double score = pads > 1e-9 ? (middle.x * facing.x + middle.z * facing.z) / pads : double(length);
        if (score > best_score + 1e-9) best_score = score, best = middle;
    }
    if (!best) return std::nullopt;  // (shut all round, or open all round: no mouth)
    // The nearest side of the box.
    if (std::abs(best->x) >= std::abs(best->z)) return Vec3{best->x > 0 ? 1.0 : -1.0, 0, 0};
    return Vec3{0, 0, best->z > 0 ? 1.0 : -1.0};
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
    const CapitalShip& g = field.capital_ships.at(0);
    // Its hangar's pads (in the space map, as lift_city_ship takes them): the way they face.
    Vec3 facing;
    const int team = space_team(space, side);
    for (const ShipPad& pad : source->plan.pads) {
        if (pad.team != team || pad.post >= 0) continue;
        const Vec3 p = pad.position;
        if (p.x < g.box_min.x || p.x > g.box_max.x || p.y < g.box_min.y || p.y > g.box_max.y || p.z < g.box_min.z ||
            p.z > g.box_max.z) {
            continue;
        }
        facing += Vec3{-std::sin(pad.yaw), 0, -std::cos(pad.yaw)};
    }
    const std::optional<Vec3> mouth = hangar_side(g, scratch, facing);
    std::lock_guard lock(sources_mutex);
    if (mouth) source->mouth.emplace(side, *mouth);
    return source->geometry.emplace(side, g).first->second;
}

}  // namespace

std::optional<Vec3> city_ship_mouth(const Battlefield& space, int side) {
    const std::shared_ptr<Source> source = source_of(space);
    try {
        geometry_of(space, side);
    } catch (const std::exception&) {
        return std::nullopt;
    }
    std::lock_guard lock(sources_mutex);
    if (auto it = source->mouth.find(side); it != source->mouth.end()) return it->second;
    return std::nullopt;
}

Vec3 city_hangar_out(const CapitalShip& ship, Vec3 center) {
    // Into the space map (CapitalShip::contains' turn), to the nearest of its axes, and back.
    const double c = std::cos(ship.yaw), s = std::sin(ship.yaw);
    const double dx = center.x - ship.at.x, dz = center.z - ship.at.z;
    double lx = c * dx - s * dz, lz = s * dx + c * dz;
    if (std::abs(lx) >= std::abs(lz)) {
        lx = lx >= 0 ? 1 : -1, lz = 0;
    } else {
        lz = lz >= 0 ? 1 : -1, lx = 0;
    }
    return {c * lx + s * lz, 0, -s * lx + c * lz};
}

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
    out.powerups = field.powerups;  // (placed with it by lift_capital_ship)
    out.doors = std::move(field.doors);  // (bug report 96: placed with it too)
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
    // Its hangar's loaners (bug report 208): the plan's kept flyer spawns of
    // its team aboard it, where the plan stands them (drawn in, in a tight
    // hangar), moved with it.
    for (size_t i = 0; team >= 0 && i < space.vehicle_spawns.size() && i < source->plan.keep.size() &&
                       i < source->plan.position.size();
         ++i) {
        const VehicleSpawn& spawn = space.vehicle_spawns[i];
        if (!source->plan.keep[i] || spawn.post < 0 || spawn.turret_team >= 0) continue;
        const int c = spawn.vehicle[size_t(team)];
        if (c < 0 || size_t(c) >= space.vehicles.size() || spawn.vehicle[size_t(1 - team)] >= 0) continue;
        if (space.vehicles[size_t(c)].kind != VehicleKind::flyer) continue;
        Vec3 at_spot = out.ship.place(source->plan.position[i]);
        if (!out.ship.contains(at_spot + Vec3{0, 1, 0})) continue;  // (the other side's hangar)
        // On the deck: Battlefront stands some a little over it (the
        // Acclamator's 1.3 m), and the server sets each on what's under it.
        double deck = 1e300;
        const Vec3 from = at_spot + Vec3{0, 2, 0}, down{0, -6, 0};
        for (const MapCollision::Triangle& t : out.collision) {
            if (t.part < 0 || (t.blocks & blocks_characters) == 0) continue;  // (a wreck's: not there yet)
            if (const double hit = ray_triangle(from, down, t.a, t.b, t.c); hit > 0 && hit <= 1) deck = std::min(deck, hit);
        }
        if (deck <= 1) at_spot.y = from.y + down.y * deck;
        CityVehicleSpawn loaner;
        loaner.position = at_spot;
        loaner.yaw = out.ship.turn(spawn.yaw);
        loaner.hangar = at.side;
        loaner.cls = space.vehicles[size_t(c)].name;
        loaner.respawn = spawn.respawn_time;
        out.loaners.push_back(std::move(loaner));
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
    // A square round the town (bug report 79, the user's: the ring of bug
    // report 33 left each pointing its own way, hangars askew): one ship on
    // each of its four sides, its hull's middle on the side's middle, turned
    // so its hangar's side of the hull (city_ship_mouth) faces the town
    // square on, so the hull lies along the side.
    struct Ship {
        int side;
        const CapitalShip* g;
        double mouth;    // the bearing its hangar opens on, in its space map
        double staged;   // its side's staging point's bearing from the middle
        int face = 0;    // the square's side it's on (0-3, a quarter turn each)
        float yaw = 0;
        P2 at{};
        Rect rect{};
        bool room = false;
    };
    std::vector<Ship> ships;
    for (int side = 0; side < city_battle_sides; ++side) {
        const Battlefield* field = space ? space(side) : nullptr;
        if (field == nullptr) continue;
        const CapitalShip* g = nullptr;
        try {
            g = &geometry_of(*field, side);
        } catch (const std::exception&) {
            continue;
        }
        // (No way out found: the hull's middle beyond its hangar, as the ring had it.)
        const Vec3 mid = (g->box_min + g->box_max) * 0.5;
        const std::optional<Vec3> m = city_ship_mouth(*field, side);
        const double mouth = m ? std::atan2(m->z, m->x) : std::atan2(g->anchor.z - mid.z, g->anchor.x - mid.x);
        double dx = staging[size_t(side)].x - center.x, dz = staging[size_t(side)].z - center.z;
        if (std::hypot(dx, dz) < 1) {
            dx = std::cos(side * std::numbers::pi / 2);
            dz = std::sin(side * std::numbers::pi / 2);
        }
        ships.push_back({side, g, mouth, std::atan2(dz, dx)});
    }
    if (ships.empty()) return {};
    // The square's turn: the staging points' bearings' four-fold mean. It's
    // the same whichever side has which point (turn_city_staging hands them
    // round between battles): the square stays, the sides go round it.
    const double quarter = std::numbers::pi / 2;
    double sx = 0, sz = 0;
    for (const Ship& ship : ships) sx += std::cos(4 * ship.staged), sz += std::sin(4 * ship.staged);
    const double base = std::hypot(sx, sz) > 1e-9 ? std::atan2(sz, sx) / 4 : 0.0;
    // The square's size for ships on `faces` (ship i on side faces[i]): its
    // sides' distance from the middle, the least (25 m at a time) that keeps
    // every hull city_ship_clear clear of the area and of the others. A ship
    // off the terrain's edge there has no room (further out, no better).
    // Whether every ship has room.
    const P2 middle{center.x, center.z};
    const auto lay_out = [&](const std::array<int, city_battle_sides>& faces) {
        for (size_t i = 0; i < ships.size(); ++i) {
            Ship& ship = ships[i];
            ship.face = faces[i];
            // Turned so its mouth faces the middle: a bearing in the space map
            // turned by `yaw` is `bearing - yaw` here (CapitalShip::place).
            const double inward = base + ship.face * quarter + std::numbers::pi;
            ship.yaw = float(std::remainder(ship.mouth - inward, 2 * std::numbers::pi));
        }
        for (double d = area_radius + city_ship_clear; d < area_radius + 6000; d += 25) {
            bool clear = true;
            for (size_t i = 0; i < ships.size(); ++i) {
                Ship& ship = ships[i];
                const CapitalShip& g = *ship.g;
                // Its hull's middle on the side's middle: its anchor (what `at` places) from there.
                const double a = base + ship.face * quarter;
                const double c = std::cos(double(ship.yaw)), s = std::sin(double(ship.yaw));
                const double mx = (g.box_min.x + g.box_max.x) * 0.5 - g.anchor.x;
                const double mz = (g.box_min.z + g.box_max.z) * 0.5 - g.anchor.z;
                ship.at = {center.x + std::cos(a) * d - (c * mx + s * mz), center.z + std::sin(a) * d - (-s * mx + c * mz)};
                ship.rect = footprint(g, ship.at, double(ship.yaw));
                ship.room = std::all_of(ship.rect.begin(), ship.rect.end(), on_terrain);
                if (!ship.room) continue;
                if (point_rect(middle, ship.rect) < area_radius + city_ship_clear) clear = false;
                for (size_t j = 0; j < i; ++j) {
                    if (ships[j].room && rect_rect(ship.rect, ships[j].rect) < city_ship_clear) clear = false;
                }
            }
            if (clear) break;
        }
        return std::all_of(ships.begin(), ships.end(), [](const Ship& ship) { return ship.room; });
    };
    // Each ship on a side of its own, all as near their staging points'
    // bearings as can be (the least of their turns off them squared, added
    // up; the first such), unless that leaves one off the terrain's edge
    // (Vreni Island, by Corellia's): then the nearest way that fits them all.
    struct Way {
        std::array<int, city_battle_sides> faces;
        double cost;
    };
    std::vector<Way> ways;
    std::array<int, city_battle_sides> faces{0, 1, 2, 3};
    do {
        double cost = 0;
        for (size_t i = 0; i < ships.size(); ++i) {
            const double off = std::remainder(base + faces[i] * quarter - ships[i].staged, 2 * std::numbers::pi);
            cost += off * off;
        }
        ways.push_back({faces, cost});
    } while (std::next_permutation(faces.begin(), faces.end()));
    std::stable_sort(ways.begin(), ways.end(), [](const Way& a, const Way& b) { return a.cost < b.cost - 1e-9; });
    const auto fits = std::find_if(ways.begin(), ways.end(), [&](const Way& way) { return lay_out(way.faces); });
    if (fits == ways.end()) lay_out(ways.front().faces);  // (none fits them all: the nearest, a ship short)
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
        // And city_ship_structure_clear over the town's buildings, props and
        // trees under it or within city_ship_structure_reach of its outline:
        // the ground alone let Tyrena's towers stand through a Venator's
        // hull. Its outline grown, in pieces of about 25 m (each piece's flat
        // box, turned with the hull, a little wider than the piece).
        const P2 o = rect[0];
        const P2 du{rect[1].x - o.x, rect[1].z - o.z}, dw{rect[3].x - o.x, rect[3].z - o.z};
        const double lu = std::hypot(du.x, du.z), lw = std::hypot(dw.x, dw.z);
        if (lu < 1e-9 || lw < 1e-9) continue;
        const P2 eu{du.x / lu, du.z / lu}, ew{dw.x / lw, dw.z / lw};
        const double r = city_ship_structure_reach;
        const int nu = std::max(1, int(std::ceil((lu + 2 * r) / 25))), nw = std::max(1, int(std::ceil((lw + 2 * r) / 25)));
        double top = -1e300;
        for (int i = 0; i < nu; ++i) {
            for (int j = 0; j < nw; ++j) {
                const double u0 = -r + (lu + 2 * r) * i / nu, u1 = -r + (lu + 2 * r) * (i + 1) / nu;
                const double w0 = -r + (lw + 2 * r) * j / nw, w1 = -r + (lw + 2 * r) * (j + 1) / nw;
                double x0 = 1e300, x1 = -1e300, z0 = 1e300, z1 = -1e300;
                for (const double u : {u0, u1}) {
                    for (const double w : {w0, w1}) {
                        const double x = o.x + eu.x * u + ew.x * w, z = o.z + eu.z * u + ew.z * w;
                        x0 = std::min(x0, x), x1 = std::max(x1, x), z0 = std::min(z0, z), z1 = std::max(z1, z);
                    }
                }
                top = std::max(top, world.static_top(x0, x1, z0, z1));
            }
        }
        keel = std::max(keel, top + city_ship_structure_clear);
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
    size_t first = 0, doors = 0;
    for (const CityShipPlacement& at : ships) {
        const Battlefield* field = space ? space(at.side) : nullptr;
        if (field == nullptr) {
            if (error != nullptr) *error = std::format("no {} for side {}", city_ship_battlefield(at.side), int(at.side));
            continue;
        }
        try {
            out.push_back(lift_city_ship(*field, at, first));
            first += out.back().parts.size();
            // Its doors after the ships' before (bug report 96).
            CityShip& lifted = out.back();
            lifted.first_door = doors;
            for (int& i : lifted.ship.doors) i = i >= 0 ? i + int(doors) : i;
            doors += lifted.doors.size();
        } catch (const std::exception& e) {
            if (error != nullptr) *error = e.what();
        }
    }
    return out;
}

std::vector<MapCollision::Triangle> city_ships_collision(std::span<const CityShip> ships) {
    std::vector<MapCollision::Triangle> out;
    size_t n = 0;
    for (const CityShip& s : ships) n += s.gone ? 0 : s.collision.size();
    out.reserve(n);
    for (const CityShip& s : ships) {
        if (!s.gone) out.insert(out.end(), s.collision.begin(), s.collision.end());
    }
    return out;
}

void move_city_doors(std::span<const CityShip> ships, std::vector<float>& open, double dt,
                     std::span<const Vec3> people) {
    size_t n = 0;
    for (const CityShip& s : ships) n = std::max(n, s.first_door + s.doors.size());
    open.resize(n, 0.0f);
    for (const CityShip& s : ships) {
        for (size_t i = 0; i < s.doors.size(); ++i) {
            const Door& door = s.doors[i];
            const bool near = !s.gone && std::any_of(people.begin(), people.end(),
                                                     [&](Vec3 feet) { return door.triggered_by(feet); });
            const double step = dt / std::max(door.open_time, 1e-3);
            float& amount = open[s.first_door + i];
            amount = float(std::clamp(double(amount) + (near ? step : -step), 0.0, 1.0));
        }
    }
}

std::optional<double> city_door_hit(std::span<const CityShip> ships, std::span<const float> open, Vec3 a, Vec3 b) {
    std::optional<double> nearest;
    for (const CityShip& s : ships) {
        if (s.gone) continue;
        for (size_t i = 0; i < s.doors.size(); ++i) {
            const size_t k = s.first_door + i;
            if (k < open.size() && open[k] >= 0.5f) continue;  // (open: as a match's, Conquest::door_shut)
            if (const auto t = s.doors[i].hit(a, b); t && (!nearest || *t < *nearest)) nearest = t;
        }
    }
    return nearest;
}

bool city_ship_sunk(const CityBattleState& state, int side) {
    return state.phase != CityPhase::forming && side >= 0 && side < city_battle_sides && state.tickets[size_t(side)] <= 0;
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

void CityFleet::sink(int side) {
    for (size_t i = 0; i < health_.size(); ++i) {
        if (side_of(i) == side) health_[i] = 0;
    }
    for (size_t i = 0; i < shields_.size() && i < field_.shield_links.size(); ++i) {
        const int c = field_.shield_links[i].controller;
        if (c >= 0 && side_of(size_t(c)) == side) shields_[i] = 0;
    }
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
