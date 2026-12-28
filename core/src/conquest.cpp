#include "swbfo/core/conquest.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <sstream>
#include <stdexcept>

#include "swbfo/core/ini.h"
#include "swbfo/core/melee_combo.h"
#include "swbfo/core/ships.h"

namespace swbfo::core {

namespace {

bool iequals(std::string_view a, std::string_view b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                      [](char x, char y) { return std::tolower(uint8_t(x)) == std::tolower(uint8_t(y)); });
}

// Source-world "x z" (Galaxies or Battlefront: game x per source x is
// `sx`, Battlefield::source_x) to game space.
Vec3 source_point(const std::string& text, double sx, const std::string& what) {
    std::istringstream fields(text);
    double x = 0, z = 0;
    if (!(fields >> x >> z)) {
        throw std::runtime_error(what + ": expected \"x z\", got \"" + text + "\"");
    }
    return {sx * x, 0, z};
}

// A rotation's rows (source world) in game space: conjugated by the mirror,
// where there is one.
std::array<double, 9> source_basis(const std::array<double, 9>& m, double sx) {
    const double sign[3] = {sx, 1, 1};
    std::array<double, 9> out{};
    for (size_t row = 0; row < 3; ++row) {
        for (size_t column = 0; column < 3; ++column) {
            out[row * 3 + column] = sign[row] * sign[column] * m[row * 3 + column];
        }
    }
    return out;
}

// A source-world forward (x z) as a game yaw (0 faces -z).
double source_yaw(double fx, double fz, double sx) {
    return std::atan2(-sx * fx, -fz);
}

// Bounds = min_x min_z max_x max_z, in source-world coordinates.
void read_bounds(Battlefield& field, const std::string& text, const std::string& where) {
    std::istringstream fields(text);
    double x0 = 0, z0 = 0, x1 = 0, z1 = 0;
    if (!(fields >> x0 >> z0 >> x1 >> z1) || x0 >= x1 || z0 >= z1) {
        throw std::runtime_error(where + ": Bounds is \"min_x min_z max_x max_z\"");
    }
    field.min_x = std::min(field.source_x * x0, field.source_x * x1);  // (mirrored, x runs the other way)
    field.max_x = std::max(field.source_x * x0, field.source_x * x1);
    field.min_z = z0;
    field.max_z = z1;
}

// Barrier = x1 z1 x2 z2 x3 z3 x4 z4: a quadrilateral's corners in order, in
// source-world coordinates.
void read_barriers(Battlefield& field, const Ini::Section& section, const std::string& where) {
    for (const auto& [key, value] : section.values) {
        if (!iequals(key, "Barrier")) {
            continue;
        }
        std::istringstream fields(value);
        Barrier barrier;
        for (Vec3& corner : barrier.corners) {
            double x = 0, z = 0;
            if (!(fields >> x >> z)) {
                throw std::runtime_error(where + ": Barrier is \"x1 z1 x2 z2 x3 z3 x4 z4\", got \"" + value + "\"");
            }
            corner = {field.source_x * x, 0, z};
        }
        field.barriers.push_back(barrier);
    }
}

// The [post] sections of a battlefield or map file. Owner is a team's name,
// or its number (1: the first [team]).
void read_posts(Battlefield& field, const Ini& ini, const std::string& where) {
    for (const Ini::Section& s : ini.sections()) {
        if (s.name != "post") {
            continue;
        }
        CommandPost post;
        post.name = s.get("Name").value_or("Post " + std::to_string(field.posts.size() + 1));
        post.position = source_point(s.get("Position").value_or(""), field.source_x, where + ": post " + post.name);
        post.radius = s.number("Radius", post.radius);
        post.neutralize_time = std::max(0.1, s.number("NeutralizeTime", post.neutralize_time));
        post.capture_time = std::max(0.1, s.number("CaptureTime", post.capture_time));
        post.spawn_radius = s.number("SpawnRadius", post.spawn_radius);
        post.capturable = s.number("Capturable", 1) != 0;
        if (const auto altitude = s.get("Altitude")) {
            std::istringstream fields(*altitude);
            if (!(fields >> post.low >> post.high) || post.low > post.high) {
                throw std::runtime_error(where + ": post " + post.name + ": Altitude is \"low high\"");
            }
            post.position.y = (post.low + post.high) / 2;
        }
        if (const auto owner = s.get("Owner"); owner && !owner->empty()) {
            for (size_t t = 0; t < field.teams.size(); ++t) {
                if (iequals(*owner, field.teams[t].name) || *owner == std::to_string(t + 1)) {
                    post.owner = int(t);
                }
            }
            if (post.owner < 0) {
                throw std::runtime_error(where + ": post " + post.name + " has unknown Owner " + *owner);
            }
        }
        if (const auto console = s.get("Console")) {
            post.console = source_point(*console, field.source_x, where + ": post " + post.name + " Console");
            std::istringstream fields(*console);
            double x = 0, z = 0, y = 0;
            if (!(fields >> x >> z >> y)) {
                throw std::runtime_error(where + ": post " + post.name + ": Console is \"x z y\"");
            }
            post.console->y = y;
        }
        size_t heights = 0;
        for (const auto& [key, value] : s.values) {
            if (iequals(key, "SpawnPoint")) {
                Vec3 point = source_point(value, field.source_x, where + ": post " + post.name + " SpawnPoint");
                std::istringstream fields(value);
                double x = 0, z = 0, y = 0;
                if (fields >> x >> z >> y) {
                    point.y = y;
                    ++heights;
                }
                post.spawn_points.push_back(point);
            }
        }
        post.spawn_heights = heights > 0 && heights == post.spawn_points.size();
        for (const auto& [key, value] : s.values) {
            if (iequals(key, "AllySpawnPoint")) {
                Vec3 point = source_point(value, field.source_x, where + ": post " + post.name + " AllySpawnPoint");
                std::istringstream fields(value);
                double x = 0, z = 0, y = 0;
                if (!(fields >> x >> z >> y)) {
                    throw std::runtime_error(where + ": post " + post.name + ": AllySpawnPoint is \"x z y\"");
                }
                point.y = y;
                post.ally_spawn_points.push_back(point);
            }
        }
        field.posts.push_back(post);
    }
}

// Boundary = x1 z1 x2 z2 ...: a polygon, in source-world coordinates.
// Powerup = x y z radius delay health ammo: a health or ammo droid.
// DeathRegion = shape x y z sx sy sz m00 m01 ... m22: in source-world
// coordinates, its rotation's rows. DamageRegion = rate shape x y z ...: the
// same, hurting `rate` health a second.
void read_regions(Battlefield& field, const Ini::Section& section, const std::string& where) {
    for (const auto& [key, value] : section.values) {
        if (iequals(key, "Boundary")) {
            std::istringstream fields(value);
            std::vector<Vec3> polygon;
            double x = 0, z = 0;
            while (fields >> x >> z) {
                polygon.push_back({field.source_x * x, 0, z});
            }
            if (polygon.size() < 3) {
                throw std::runtime_error(where + ": Boundary is \"x1 z1 x2 z2 x3 z3 ...\", got \"" + value + "\"");
            }
            field.boundaries.push_back(std::move(polygon));
        } else if (iequals(key, "Powerup")) {
            std::istringstream fields(value);
            PowerupStation station;
            if (!(fields >> station.position.x >> station.position.y >> station.position.z >> station.radius >>
                  station.delay >> station.health >> station.ammo) ||
                station.radius <= 0 || station.delay <= 0 || station.health < 0 || station.ammo < 0) {
                throw std::runtime_error(where + ": Powerup is \"x y z radius delay health ammo [max_health]\", got \"" +
                                         value + "\"");
            }
            if (double max_hp = 0; fields >> max_hp) {
                if (max_hp <= 0) {
                    throw std::runtime_error(where + ": Powerup max_health must be > 0");
                }
                station.max_health = max_hp;
            }
            station.position.x *= field.source_x;
            field.powerups.push_back(station);
        } else if (iequals(key, "Destructible")) {
            std::istringstream fields(value);
            Destructible d;
            if (!(fields >> d.max_health >> d.center.x >> d.center.y >> d.center.z >> d.half_size.x >>
                  d.half_size.y >> d.half_size.z >> d.explosion_damage >> d.explosion_inner >> d.explosion_outer >>
                  d.regen) ||
                d.max_health <= 0 || d.regen < 0) {
                throw std::runtime_error(where + ": Destructible is \"health x y z hx hy hz damage inner outer regen "
                                         "name\", got \"" + value + "\"");
            }
            std::getline(fields >> std::ws, d.name);
            d.center.x *= field.source_x;
            field.destructibles.push_back(d);
        } else if (iequals(key, "Door")) {
            std::istringstream fields(value);
            Door door;
            door.box.shape = DeathRegion::Shape::box;
            std::array<double, 9> m{};
            bool ok = bool(fields >> door.trigger.x >> door.trigger.y >> door.trigger.z >> door.radius >>
                           door.open_time >> door.box.center.x >> door.box.center.y >> door.box.center.z >>
                           door.box.size.x >> door.box.size.y >> door.box.size.z);
            for (double& entry : m) {
                ok = ok && bool(fields >> entry);
            }
            if (!ok || door.radius <= 0 || door.open_time <= 0) {
                throw std::runtime_error(where + ": Door is \"x y z radius open_time\" and a box, \"x y z sx sy sz\" "
                                         "and 9 rotation numbers, got \"" + value + "\"");
            }
            door.trigger.x *= field.source_x;
            door.box.center.x *= field.source_x;
            door.box.basis = source_basis(m, field.source_x);
            field.doors.push_back(door);
        } else if (iequals(key, "DeathRegion") || iequals(key, "DamageRegion") || iequals(key, "LandingRegion")) {
            std::istringstream fields(value);
            const bool damage = iequals(key, "DamageRegion");
            const bool landing = iequals(key, "LandingRegion");
            double rate = 0;
            std::string shape;
            DeathRegion region;
            std::array<double, 9> m{};
            bool ok = (!damage || (fields >> rate && rate > 0)) &&
                      bool(fields >> shape >> region.center.x >> region.center.y >> region.center.z >> region.size.x >>
                           region.size.y >> region.size.z);
            for (double& entry : m) {
                ok = ok && bool(fields >> entry);
            }
            if (iequals(shape, "sphere")) {
                region.shape = DeathRegion::Shape::sphere;
            } else if (iequals(shape, "cylinder")) {
                region.shape = DeathRegion::Shape::cylinder;
            } else if (!iequals(shape, "box")) {
                ok = false;
            }
            if (!ok) {
                throw std::runtime_error(where + ": " + key + " is " + (damage ? "\"rate " : "\"") +
                                         "box|sphere|cylinder x y z sx sy sz\" and 9 rotation numbers, got \"" + value +
                                         "\"");
            }
            // Mirrored like every source point (Galaxies': x negated), the
            // rotation conjugated by the mirror.
            region.center.x *= field.source_x;
            region.basis = source_basis(m, field.source_x);
            // A damage region's, then: `vehicles <n>`, what a vehicle in it
            // loses a second (without it: its rate, as map files had it
            // before they said).
            double vehicle_rate = rate;
            for (std::string word; damage && fields >> word;) {
                ok = ok && iequals(word, "vehicles") && bool(fields >> vehicle_rate) && vehicle_rate >= 0;
            }
            // Then: `standing <n>` (or a bare n), `timed <first> <on> <off>`, `characters`.
            for (std::string word; !damage && !landing && fields >> word;) {
                if (iequals(word, "timed")) {
                    ok = ok && bool(fields >> region.first >> region.on >> region.off) && region.on > 0 &&
                         region.off >= 0;
                } else if (iequals(word, "standing")) {
                    ok = ok && bool(fields >> region.while_standing);
                } else if (iequals(word, "characters")) {
                    region.characters_only = true;
                } else {
                    std::istringstream(word) >> region.while_standing;
                }
            }
            if (!ok) {
                throw std::runtime_error(where + ": " + key + " has a bad vehicles, standing or timed part: \"" +
                                         value + "\"");
            }
            if (damage) {
                field.damage_regions.push_back({region, rate, vehicle_rate});
            } else if (landing) {
                field.landing_regions.push_back(region);
            } else {
                field.death_regions.push_back(region);
            }
        }
    }
}

// Inside a polygon (x, z), by the even-odd rule.
bool inside_polygon(const std::vector<Vec3>& polygon, Vec3 point) {
    bool inside = false;
    for (size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const Vec3 a = polygon[i], b = polygon[j];
        if ((a.z > point.z) != (b.z > point.z) && point.x < (b.x - a.x) * (point.z - a.z) / (b.z - a.z) + a.x) {
            inside = !inside;
        }
    }
    return inside;
}

} // namespace

bool DeathRegion::contains(Vec3 point) const {
    // Into the region's own axes: the basis's columns.
    const Vec3 d = point - center;
    const double x = basis[0] * d.x + basis[3] * d.y + basis[6] * d.z;
    const double y = basis[1] * d.x + basis[4] * d.y + basis[7] * d.z;
    const double z = basis[2] * d.x + basis[5] * d.y + basis[8] * d.z;
    switch (shape) {
    case Shape::sphere:
        return x * x + y * y + z * z <= size.x * size.x;
    case Shape::cylinder:
        return x * x + z * z <= size.x * size.x && std::abs(y) <= size.y;
    case Shape::box:
        break;
    }
    return std::abs(x) <= size.x && std::abs(y) <= size.y && std::abs(z) <= size.z;
}

bool DeathRegion::touches(Vec3 feet, double radius, double height) const {
    // Its feet, middle and head, each widened by the body's radius across.
    for (const double up : {0.0, height * 0.5, height}) {
        const Vec3 d = feet + Vec3{0, up, 0} - center;
        const double x = basis[0] * d.x + basis[3] * d.y + basis[6] * d.z;
        const double y = basis[1] * d.x + basis[4] * d.y + basis[7] * d.z;
        const double z = basis[2] * d.x + basis[5] * d.y + basis[8] * d.z;
        bool in = false;
        switch (shape) {
        case Shape::sphere:
            in = std::sqrt(x * x + y * y + z * z) <= size.x + radius;
            break;
        case Shape::cylinder: {
            const double ax = std::abs(size.x) + radius, az = std::abs(size.z) + radius;
            in = (x * x) / (ax * ax) + (z * z) / (az * az) <= 1 && std::abs(y) <= size.y;
            break;
        }
        case Shape::box:
            in = std::abs(x) <= size.x + radius && std::abs(y) <= size.y && std::abs(z) <= size.z + radius;
            break;
        }
        if (in) return true;
    }
    return false;
}

Vec3 Destructible::nearest(Vec3 point) const {
    return {std::clamp(point.x, center.x - half_size.x, center.x + half_size.x),
            std::clamp(point.y, center.y - half_size.y, center.y + half_size.y),
            std::clamp(point.z, center.z - half_size.z, center.z + half_size.z)};
}

bool Door::triggered_by(Vec3 feet) const {
    // From the nearest point of the soldier's body (feet to head): triggers
    // are mostly on the floor, some a storey up, some only 1 m across.
    constexpr double body = 1.8;
    const Vec3 nearest{feet.x, std::clamp(trigger.y, feet.y, feet.y + body), feet.z};
    return (nearest - trigger).length() <= radius;
}

std::optional<double> Door::hit(Vec3 a, Vec3 b) const {
    // Into the box's axes (the basis's columns), then through its slabs.
    const auto local = [&](Vec3 p) {
        const Vec3 d = p - box.center;
        const auto& m = box.basis;
        return std::array<double, 3>{m[0] * d.x + m[3] * d.y + m[6] * d.z, m[1] * d.x + m[4] * d.y + m[7] * d.z,
                                     m[2] * d.x + m[5] * d.y + m[8] * d.z};
    };
    const auto from = local(a), to = local(b);
    const double half[3] = {box.size.x, box.size.y, box.size.z};
    double enter = 0, leave = 1;
    for (size_t i = 0; i < 3; ++i) {
        const double d = to[i] - from[i];
        if (std::abs(d) < 1e-12) {
            if (std::abs(from[i]) > half[i]) {
                return std::nullopt;
            }
            continue;
        }
        double t0 = (-half[i] - from[i]) / d, t1 = (half[i] - from[i]) / d;
        if (t0 > t1) {
            std::swap(t0, t1);
        }
        enter = std::max(enter, t0);
        leave = std::min(leave, t1);
        if (enter > leave) {
            return std::nullopt;
        }
    }
    return enter;
}

const Team& Battlefield::team(int index) const {
    if (index == natives_team && natives) {
        return natives->team;
    }
    return teams[size_t(std::clamp(index, 0, 1))];
}

bool Battlefield::allied(int a, int b) const {
    if (a < 0 || b < 0) {
        return false;
    }
    if (a == b) {
        return true;
    }
    if (!natives || (a != natives_team && b != natives_team)) {
        return false;
    }
    const int side = a == natives_team ? b : a;
    return std::find(natives->friends.begin(), natives->friends.end(), side) != natives->friends.end();
}

bool DeathRegion::on_at(double clock) const {
    if (on <= 0) {
        return true;
    }
    return clock >= first && std::fmod(clock - first, on + off) < on;
}

bool CommandPost::contains(Vec3 point) const {
    // Feet a little out of the region's height still count.
    constexpr double slack = 0.5;
    const double dx = point.x - position.x, dz = point.z - position.z;
    return dx * dx + dz * dz <= radius * radius && point.y >= low - slack && point.y <= high + slack;
}

bool Barrier::contains(Vec3 point) const {
    // Inside a convex polygon: on the same side of every edge.
    int sides = 0;
    for (size_t i = 0; i < corners.size(); ++i) {
        const Vec3 a = corners[i], b = corners[(i + 1) % corners.size()];
        const double cross = (b.x - a.x) * (point.z - a.z) - (b.z - a.z) * (point.x - a.x);
        sides |= cross > 0 ? 1 : cross < 0 ? 2 : 0;
    }
    return sides != 3;
}

bool Battlefield::contains(Vec3 point) const {
    if (std::any_of(capital_ships.begin(), capital_ships.end(), [&](const CapitalShip& s) { return s.contains(point); })) {
        return true;  // aboard (Orbital Assault): its hangar is out past the ground's boundary
    }
    if (point.x < min_x || point.x > max_x || point.z < min_z || point.z > max_z) {
        return false;
    }
    return boundaries.empty() || std::any_of(boundaries.begin(), boundaries.end(),
                                             [&](const std::vector<Vec3>& polygon) { return inside_polygon(polygon, point); });
}

bool Battlefield::aboard(Vec3 point) const {
    return is_space() ||
           std::any_of(capital_ships.begin(), capital_ships.end(), [&](const CapitalShip& s) { return s.contains(point); });
}

bool Battlefield::contains_flying(Vec3 point) const {
    if (fly_bounds) {
        const auto& b = *fly_bounds;
        if (point.x >= b[0] && point.z >= b[1] && point.x <= b[2] && point.z <= b[3]) return true;
    }
    return contains(point);
}

// The ship's move (CapitalShip): a game yaw turns -z toward its heading
// (-sin, -cos), so x' = cos x + sin z, z' = -sin x + cos z.
Vec3 CapitalShip::place(Vec3 p) const {
    const double c = std::cos(yaw), s = std::sin(yaw);
    const Vec3 d = p - anchor;
    return at + Vec3{c * d.x + s * d.z, d.y, -s * d.x + c * d.z};
}

bool CapitalShip::contains(Vec3 point) const {
    // Back into the space map (the inverse turn), and into its box.
    const double c = std::cos(yaw), s = std::sin(yaw);
    const Vec3 d = point - at;
    const Vec3 p = anchor + Vec3{c * d.x - s * d.z, d.y, s * d.x + c * d.z};
    return p.x >= box_min.x && p.x <= box_max.x && p.y >= box_min.y && p.y <= box_max.y && p.z >= box_min.z &&
           p.z <= box_max.z;
}

bool Battlefield::in_landing_region(Vec3 point) const {
    return std::any_of(landing_regions.begin(), landing_regions.end(),
                       [&](const DeathRegion& r) { return r.contains(point); });
}

bool Battlefield::deadly(Vec3 feet, bool is_character) const {
    // The middle of the body: a soldier falling into a shallow region dies
    // as it lands.
    const Vec3 body = feet + Vec3{0, 0.9, 0};
    return std::any_of(death_regions.begin(), death_regions.end(), [&](const DeathRegion& region) {
        return (!region.characters_only || is_character) && (region.contains(feet) || region.contains(body));
    });
}

double Battlefield::damage_rate(Vec3 feet) const {
    const Vec3 body = feet + Vec3{0, 0.9, 0};
    double rate = 0;
    for (const DamageRegion& region : damage_regions) {
        if (region.where.contains(feet) || region.where.contains(body)) {
            rate += region.rate;
        }
    }
    return rate;
}

double Battlefield::vehicle_damage_rate(Vec3 at) const {
    double rate = 0;
    for (const DamageRegion& region : damage_regions) {
        if (region.vehicle_rate > 0 && region.where.contains(at)) {
            rate += region.vehicle_rate;
        }
    }
    return rate;
}

bool PowerupStation::reaches(Vec3 feet) const {
    const double dx = feet.x - position.x, dz = feet.z - position.z;
    return dx * dx + dz * dz <= radius * radius && std::abs(feet.y - position.y) <= 2.0;
}

const PickupDef& pickup_def(PickupKind kind) {
    // From Battlefront II's ingame.lvl (com_inf_default and powerupitem classes).
    static constexpr std::array<PickupDef, pickup_kind_count> defs{{
        {PickupKind::health_small, "com_item_powerup_health25", "item_powerup_health25", 0.15, 100, 0, 0, 30},
        {PickupKind::health_large, "com_item_powerup_health100", "item_powerup_health100", 0.08, 200, 0, 0, 30},
        {PickupKind::ammo, "com_item_powerup_ammo", "item_powerup_ammo", 0.25, 0, 1, 0, 30},
        {PickupKind::dual, "com_item_powerup_dual", "com_item_powerup_dual", 0.08, 200, 2, 0, 30},
        {PickupKind::energy, "com_item_powerup_energy", "item_powerup_energy", 0.10, 0, 0, 150, 30},
    }};
    const size_t index = size_t(kind);
    return defs[index < defs.size() ? index : 0];
}

std::optional<PickupKind> roll_pickup(double roll) {
    if (roll < 0) {
        return std::nullopt;
    }
    double sum = 0;
    for (size_t i = 0; i < pickup_kind_count; ++i) {
        const PickupDef& def = pickup_def(PickupKind(i));
        sum += def.probability;
        if (roll < sum) {
            return def.kind;
        }
    }
    return std::nullopt;
}

Vec3 Battlefield::center() const {
    return {(min_x + max_x) / 2, 0, (min_z + max_z) / 2};
}

// A team's Battlefront side from its name, for the vehicles its posts give it.
std::string side_for(const std::string& name) {
    std::string lower;
    for (const char c : name) lower += char(std::tolower(uint8_t(c)));
    if (lower.find("rebel") != std::string::npos || lower.find("alliance") != std::string::npos) return "all";
    if (lower.find("empire") != std::string::npos || lower.find("imperial") != std::string::npos) return "imp";
    if (lower.find("republic") != std::string::npos || lower.find("clone") != std::string::npos) return "rep";
    if (lower.find("separatist") != std::string::npos || lower.find("cis") != std::string::npos) return "cis";
    return lower.substr(0, 3);
}

// A battlefield's VehicleSwap line: a map spawn's `side` `name` also
// spawns `to_side`'s `to_name`, in the same role (atk or def). For an era
// Battlefront never fought on a map: hoth_cw.ini gives the Separatists
// spider walkers where Hoth's map spawns the Empire's AT-ATs.
struct VehicleSwap {
    std::string side, name, to_side, to_name;
};

// VehicleSwap = <side> <class> <new side> <new class>, each line of the
// [battlefield] section.
std::vector<VehicleSwap> read_vehicle_swaps(const Ini::Section& main, const std::string& where) {
    std::vector<VehicleSwap> swaps;
    for (const auto& [key, value] : main.values) {
        if (!iequals(key, "VehicleSwap")) continue;
        VehicleSwap swap;
        if (!(std::istringstream(value) >> swap.side >> swap.name >> swap.to_side >> swap.to_name)) {
            throw std::runtime_error(where + ": VehicleSwap is \"<side> <class> <new side> <new class>\", got \"" +
                                     value + "\"");
        }
        swaps.push_back(std::move(swap));
    }
    return swaps;
}

// A map file's vehicle spawns ([vehicle_spawn]: Position x z y, Forward x
// z, Post, SpawnTime, ExpireTimeField, Class = <side> <atk|def> <class>),
// their classes read from `vehicles` (<class>/<class>.ini, as bf2tool
// export-vehicle writes them). Team `attacker` attacks (Battlefront's ATT:
// on Endor the Rebellion, on Yavin the Empire), the other defends. A spawn
// whose classes aren't exported is left out. `swaps` add the battlefield's
// VehicleSwap classes beside the map's own.
void read_vehicle_spawns(Battlefield& field, const Ini& ini, const std::filesystem::path& vehicles,
                         const std::string& where, size_t attacker = 0, bool turrets = true,
                         const std::vector<VehicleSwap>& swaps = {}) {
    for (const Ini::Section& s : ini.sections()) {
        if (s.name != "vehicle_spawn") {
            continue;
        }
        VehicleSpawn spawn;
        spawn.name = s.get("Name").value_or("vehicle spawn");
        std::istringstream at(s.get("Position").value_or(""));
        double x = 0, z = 0, y = 0;
        if (!(at >> x >> z)) {
            throw std::runtime_error(where + ": a [vehicle_spawn] needs Position = x z [y]");
        }
        at >> y;
        spawn.position = {field.source_x * x, y, z};
        std::istringstream forward(s.get("Forward").value_or("0 1"));
        double fx = 0, fz = 1;
        forward >> fx >> fz;
        // Its +z, as a game yaw (0 faces -z).
        spawn.yaw = source_yaw(fx, fz, field.source_x);
        if (const auto post = s.get("Post")) {
            for (size_t i = 0; i < field.posts.size(); ++i) {
                if (iequals(field.posts[i].name, *post)) spawn.post = int(i);
            }
        }
        spawn.respawn_time = s.number("SpawnTime", spawn.respawn_time);
        spawn.expire_time = s.number("ExpireTimeField", spawn.expire_time);
        struct SpawnClass {
            std::string side, role, name;
        };
        std::vector<SpawnClass> classes;
        for (const auto& [key, value] : s.values) {
            if (!iequals(key, "Class")) continue;
            std::istringstream fields(value);
            SpawnClass c;
            if (!(fields >> c.side >> c.role >> c.name)) continue;
            for (const VehicleSwap& swap : swaps) {
                if (iequals(swap.side, c.side) && iequals(swap.name, c.name)) {
                    classes.push_back({swap.to_side, c.role, swap.to_name});
                }
            }
            classes.push_back(std::move(c));
        }
        for (const SpawnClass& c : classes) {
            const std::string& side = c.side;
            const std::string& role = c.role;
            const std::string& name = c.name;
            for (size_t t = 0; t < field.teams.size(); ++t) {
                if (!iequals(field.teams[t].side, side) || !iequals(role, t == attacker ? "atk" : "def")) continue;
                auto it = std::find_if(field.vehicles.begin(), field.vehicles.end(),
                                       [&](const VehicleClass& v) { return iequals(v.name, name); });
                if (it == field.vehicles.end()) {
                    const std::filesystem::path file = vehicles / name / (name + ".ini");
                    if (!std::filesystem::exists(file)) continue;
                    field.vehicles.push_back(load_vehicle_class(file));
                    it = field.vehicles.end() - 1;
                }
                spawn.vehicle[t] = int(it - field.vehicles.begin());
            }
        }
        if (spawn.vehicle[0] >= 0 || spawn.vehicle[1] >= 0) {
            field.vehicle_spawns.push_back(std::move(spawn));
        }
    }
    // Turrets ([turret]: Class, Position, Forward): for whoever mans them,
    // back a while after they're destroyed (ASSUMPTION: 30 s).
    for (const Ini::Section& s : ini.sections()) {
        if (!turrets || s.name != "turret") continue;
        const std::string name = s.get("Class").value_or("");
        auto it = std::find_if(field.vehicles.begin(), field.vehicles.end(),
                               [&](const VehicleClass& v) { return iequals(v.name, name); });
        if (it == field.vehicles.end()) {
            const std::filesystem::path file = vehicles / name / (name + ".ini");
            if (name.empty() || !std::filesystem::exists(file)) continue;
            field.vehicles.push_back(load_vehicle_class(file));
            it = field.vehicles.end() - 1;
        }
        VehicleSpawn spawn;
        spawn.name = s.get("Name").value_or("turret");
        std::istringstream at(s.get("Position").value_or(""));
        double x = 0, z = 0, y = 0;
        if (!(at >> x >> z)) {
            throw std::runtime_error(where + ": a [turret] needs Position = x z [y]");
        }
        at >> y;
        spawn.position = {field.source_x * x, y, z};
        std::istringstream forward(s.get("Forward").value_or("0 1"));
        double fx = 0, fz = 1;
        forward >> fx >> fz;
        spawn.yaw = source_yaw(fx, fz, field.source_x);
        spawn.post = -1;
        spawn.respawn_time = 30;
        spawn.expire_time = 1e9;  // it doesn't wander off
        const int cls = int(it - field.vehicles.begin());
        spawn.vehicle = {cls, cls};
        field.vehicle_spawns.push_back(std::move(spawn));
    }
}

std::string_view game_mode_id(GameMode mode) {
    switch (mode) {
    case GameMode::conquest: return "conquest";
    case GameMode::space_assault: return "assault";
    case GameMode::ctf: return "ctf";
    case GameMode::one_flag: return "1flag";
    case GameMode::deathmatch: return "deathmatch";
    case GameMode::orbital_assault: return "orbital";
    }
    return "conquest";
}

std::string_view game_mode_name(GameMode mode) {
    switch (mode) {
    case GameMode::conquest: return "Conquest";
    case GameMode::space_assault: return "Space Assault";
    case GameMode::ctf: return "Capture the Flag";
    case GameMode::one_flag: return "1-Flag CTF";
    case GameMode::deathmatch: return "Deathmatch";
    case GameMode::orbital_assault: return "Orbital Assault";
    }
    return "Conquest";
}

std::optional<GameMode> parse_game_mode(std::string_view id) {
    for (size_t i = 0; i < game_mode_count; ++i) {
        if (known_game_mode(uint8_t(i)) && iequals(id, game_mode_id(GameMode(i)))) {
            return GameMode(i);
        }
    }
    if (iequals(id, "con") || iequals(id, "cp")) return GameMode::conquest;
    if (iequals(id, "ass") || iequals(id, "space_assault")) return GameMode::space_assault;
    if (iequals(id, "one_flag") || iequals(id, "1ctf")) return GameMode::one_flag;
    if (iequals(id, "hunt")) return GameMode::deathmatch;  // its old name (Battlefront's): older telemetry
    return std::nullopt;
}

GameMode queue_mode(GameMode mode) {
    return mode == GameMode::one_flag ? GameMode::ctf : mode;
}

std::string battlefield_id(const std::string& file, GameMode mode) {
    if (mode == GameMode::conquest || mode == GameMode::space_assault) {
        return file;
    }
    return file + "@" + std::string(game_mode_id(mode));
}

Battlefield load_battlefield_id(const std::filesystem::path& dir, const std::string& id) {
    const size_t at = id.find('@');
    const std::string file = id.substr(0, at);
    if (file.empty() || file.find_first_of("/\\.:") != std::string::npos) {
        throw std::runtime_error("not a battlefield id: " + id);
    }
    GameMode mode = GameMode::conquest;
    if (at != std::string::npos) {
        const auto parsed = parse_game_mode(id.substr(at + 1));
        if (!parsed) {
            throw std::runtime_error("battlefield id " + id + ": no such game mode");
        }
        mode = *parsed;
    }
    return load_battlefield(dir / (file + ".ini"), mode);
}

Battlefield load_battlefield(const std::filesystem::path& path) {
    return load_battlefield(path, GameMode::conquest);
}

namespace {

// A flag mode's flags: `Flag = <owner 0|1|2> x y z` (Battlefront
// coordinates; 0 neutral) and `FlagCapture = <team 1|2> <shape> x y z sx sy
// sz` and 9 rotation numbers.
void read_flags(Battlefield& field, const Ini::Section& section, const std::string& where) {
    for (const auto& [key, value] : section.values) {
        if (iequals(key, "Flag")) {
            std::istringstream fields(value);
            int owner = 0;
            Flag flag;
            if (!(fields >> owner >> flag.home.x >> flag.home.y >> flag.home.z) || owner < 0 || owner > 2) {
                throw std::runtime_error(where + ": Flag is \"<owner 0|1|2> x y z\", got \"" + value + "\"");
            }
            flag.owner = owner - 1;
            flag.home.x *= field.source_x;
            field.flags.push_back(flag);
        } else if (iequals(key, "FlagCapture")) {
            std::istringstream fields(value);
            int team = 0;
            std::string rest;
            if (!(fields >> team) || team < 1 || team > 2) {
                throw std::runtime_error(where + ": FlagCapture is \"<team 1|2> <region>\", got \"" + value + "\"");
            }
            std::getline(fields >> std::ws, rest);
            // The region, read as a death region's.
            Ini::Section one;
            one.values.emplace_back("DeathRegion", rest);
            Battlefield scratch;
            scratch.source_x = field.source_x;
            read_regions(scratch, one, where);
            field.flag_captures.push_back({team - 1, scratch.death_regions.at(0)});
        }
    }
}

// A region's row-major basis turned by a ship's yaw (CapitalShip::place's turn, R * B).
std::array<double, 9> turned_basis(const std::array<double, 9>& b, double yaw) {
    const double c = std::cos(yaw), s = std::sin(yaw);
    std::array<double, 9> out{};
    for (int col = 0; col < 3; ++col) {
        const double x = b[size_t(col)], y = b[size_t(3 + col)], z = b[size_t(6 + col)];
        out[size_t(col)] = c * x + s * z;
        out[size_t(3 + col)] = y;
        out[size_t(6 + col)] = -s * x + c * z;
    }
    return out;
}

DeathRegion moved_region(DeathRegion r, const CapitalShip& ship) {
    r.center = ship.place(r.center);
    r.basis = turned_basis(r.basis, ship.yaw);
    return r;
}

// Side `s`'s capital ship in a space battlefield, where it is (its hangar
// post `hangar`): its box is its hull pieces' (Battlefront's 999999
// destructibles), its systems' and its hangar's, and its anchor and place
// its hangar's landing region's middle.
CapitalShip ship_in_place(const Battlefield& src, int s, int hangar, const std::string& from, const std::string& where) {
    const auto side_of = [&](Vec3 p) {
        int best = -1;
        double best_d = 1e300;
        for (const CommandPost& post : src.posts) {
            const double d = (post.position - p).dot(post.position - p);
            if ((post.owner == 0 || post.owner == 1) && d < best_d) {
                best_d = d;
                best = post.owner;
            }
        }
        return best;
    };
    std::vector<bool> frigate(src.destructibles.size(), false);
    for (const SpaceSystem& sys : src.space_systems) {
        if (sys.kind == "frigates" && sys.destructible >= 0) frigate[size_t(sys.destructible)] = true;
    }
    Vec3 lo{1e18, 1e18, 1e18}, hi{-1e18, -1e18, -1e18};
    const auto grow = [&](Vec3 c, Vec3 h) {
        lo = {std::min(lo.x, c.x - h.x), std::min(lo.y, c.y - h.y), std::min(lo.z, c.z - h.z)};
        hi = {std::max(hi.x, c.x + h.x), std::max(hi.y, c.y + h.y), std::max(hi.z, c.z + h.z)};
    };
    for (size_t i = 0; i < src.destructibles.size(); ++i) {
        const Destructible& d = src.destructibles[i];
        if (d.invulnerable() && !frigate[i] && side_of(d.center) == s) grow(d.center, d.half_size);
    }
    for (const SpaceSystem& sys : src.space_systems) {
        if (sys.owner_team == s && sys.kind != "frigates" && sys.destructible >= 0 &&
            size_t(sys.destructible) < src.destructibles.size()) {
            grow(src.destructibles[size_t(sys.destructible)].center, src.destructibles[size_t(sys.destructible)].half_size);
        }
    }
    const DeathRegion* bay = nullptr;
    for (const DeathRegion& r : src.landing_regions) {
        const Vec3 h = src.posts[size_t(hangar)].position;
        if (bay == nullptr || std::hypot(r.center.x - h.x, r.center.z - h.z) <
                                  std::hypot(bay->center.x - h.x, bay->center.z - h.z)) {
            bay = &r;
        }
    }
    if (bay != nullptr) {
        const double reach = std::max({bay->size.x, bay->size.y, bay->size.z});
        grow(bay->center, {reach, reach, reach});
    }
    if (lo.x > hi.x) {
        throw std::runtime_error(where + ": CapitalShip: " + from + "'s " + src.teams[size_t(s)].name +
                                 " ship has no hull pieces");
    }
    constexpr double margin = 15;  // m round it: its antennas, turrets and doors on its edges
    CapitalShip ship;
    ship.team = s;
    ship.source = src.terrain;
    ship.box_min = lo - Vec3{margin, margin, margin};
    ship.box_max = hi + Vec3{margin, margin, margin};
    ship.anchor = bay != nullptr ? bay->center : src.posts[size_t(hangar)].position;
    ship.at = ship.anchor;
    return ship;
}

// One side's capital ship out of a space battlefield, moved into `field`
// (docs/ORBITAL_ASSAULT.md, Part 2): its box is its hull pieces' (Battlefront's
// 999999 destructibles), its systems' and its hangar's; everything of the
// space map inside it comes along (destructibles renumbered after the
// field's, systems and their links, the hangar post, loaners and turrets,
// turret chairs, doors, droids, the landing region, the collision), its
// frigates and the other side's ship don't. The space battlefield's side is
// the one of the same name as `team`'s, else of the same Battlefront side.
void lift_ship(Battlefield& field, int team, const Battlefield& src, const std::string& from, Vec3 at, double yaw,
               MapCollision& collision, const MapCollision* src_collision, const std::string& where) {
    if (!src.is_space()) {
        throw std::runtime_error(where + ": CapitalShip: " + from + " isn't a space battlefield");
    }
    int s = -1;
    for (int i = 0; i < 2 && s < 0; ++i) {
        if (iequals(src.teams[size_t(i)].name, field.teams[size_t(team)].name)) s = i;
    }
    for (int i = 0; i < 2 && s < 0; ++i) {
        if (iequals(src.teams[size_t(i)].side, field.teams[size_t(team)].side)) s = i;
    }
    if (s < 0) {
        throw std::runtime_error(where + ": CapitalShip: " + from + " has no " + field.teams[size_t(team)].name + " ship");
    }
    int hangar = -1;
    for (size_t i = 0; i < src.posts.size() && hangar < 0; ++i) {
        if (src.posts[i].owner == s) hangar = int(i);
    }
    if (hangar < 0) {
        throw std::runtime_error(where + ": CapitalShip: " + from + " gives the " + src.teams[size_t(s)].name +
                                 " no hangar");
    }
    CapitalShip ship = ship_in_place(src, s, hangar, from, where);
    ship.team = team;
    ship.at = at;
    ship.yaw = yaw;
    const auto aboard = [&](Vec3 p) {
        return p.x >= ship.box_min.x && p.x <= ship.box_max.x && p.y >= ship.box_min.y && p.y <= ship.box_max.y &&
               p.z >= ship.box_min.z && p.z <= ship.box_max.z;
    };
    std::vector<bool> frigate(src.destructibles.size(), false);
    for (const SpaceSystem& sys : src.space_systems) {
        if (sys.kind == "frigates" && sys.destructible >= 0) frigate[size_t(sys.destructible)] = true;
    }
    const auto side = [&](int t) { return t == s ? team : t == 1 - s ? 1 - team : t; };
    const double rise = ship.place(ship.anchor).y - ship.anchor.y;

    // Destructibles, renumbered after the field's own.
    std::vector<int> renumber(src.destructibles.size(), -1);
    const double ac = std::abs(std::cos(yaw)), as = std::abs(std::sin(yaw));
    for (size_t i = 0; i < src.destructibles.size(); ++i) {
        if (frigate[i] || !aboard(src.destructibles[i].center)) continue;
        Destructible d = src.destructibles[i];
        d.center = ship.place(d.center);
        d.half_size = {ac * d.half_size.x + as * d.half_size.z, d.half_size.y, as * d.half_size.x + ac * d.half_size.z};
        for (int& a : d.attackers) a = side(a);
        renumber[i] = int(field.destructibles.size());
        field.destructibles.push_back(std::move(d));
    }
    if (field.destructibles.size() > World::max_destructibles) {
        throw std::runtime_error(where + ": CapitalShip: more than " + std::to_string(World::max_destructibles) +
                                 " destructibles with " + from + "'s ship");
    }
    const auto moved = [&](int i) { return i >= 0 && size_t(i) < renumber.size() ? renumber[size_t(i)] : -1; };
    for (const SpaceSystem& sys : src.space_systems) {
        if (sys.owner_team != s || sys.kind == "frigates" || moved(sys.destructible) < 0) continue;
        SpaceSystem n = sys;
        n.destructible = moved(sys.destructible);
        n.owner_team = team;
        field.space_systems.push_back(std::move(n));
    }
    for (const ShieldLink& link : src.shield_links) {
        if (moved(link.controller) < 0) continue;
        ShieldLink n = link;
        n.controller = moved(link.controller);
        n.targets.clear();
        for (const int t : link.targets) {
            if (moved(t) >= 0) n.targets.push_back(moved(t));
        }
        if (!n.targets.empty()) field.shield_links.push_back(std::move(n));
    }
    for (const DestroyLink& link : src.destroy_links) {
        if (moved(link.source) < 0) continue;
        DestroyLink n{moved(link.source), {}};
        for (const int t : link.targets) {
            if (moved(t) >= 0) n.targets.push_back(moved(t));
        }
        if (!n.targets.empty()) field.destroy_links.push_back(std::move(n));
    }
    for (const TurretMainframe& m : src.turret_mainframes) {
        if (moved(m.destructible) >= 0) field.turret_mainframes.push_back({moved(m.destructible), m.turrets});
    }
    for (const TurretMainframe& m : src.destroy_turrets) {
        if (moved(m.destructible) >= 0) field.destroy_turrets.push_back({moved(m.destructible), m.turrets});
    }

    // The hangar: a post aboard, its side's for good (until the ship is lost).
    CommandPost post = src.posts[size_t(hangar)];
    post.position = ship.place(post.position);
    for (Vec3& p : post.spawn_points) p = ship.place(p);
    for (Vec3& p : post.ally_spawn_points) p = ship.place(p);
    if (post.console) post.console = ship.place(*post.console);
    if (post.low > -1e8) post.low += rise;
    if (post.high < 1e8) post.high += rise;
    post.owner = team;
    post.capturable = false;
    post.aboard = true;
    const int hangar_post = int(field.posts.size());
    field.posts.push_back(std::move(post));

    for (const DeathRegion& r : src.landing_regions) {
        if (aboard(r.center)) field.landing_regions.push_back(moved_region(r, ship));
    }
    ship.doors.assign(src.doors.size(), -1);
    for (size_t i = 0; i < src.doors.size(); ++i) {
        const Door& door = src.doors[i];
        if (!aboard(door.trigger)) continue;
        ship.doors[i] = int(field.doors.size());
        Door n = door;
        n.trigger = ship.place(door.trigger);
        n.box = moved_region(door.box, ship);
        field.doors.push_back(std::move(n));
    }
    for (const PowerupStation& droid : src.powerups) {
        if (!aboard(droid.position)) continue;
        PowerupStation n = droid;
        n.position = ship.place(droid.position);
        field.powerups.push_back(std::move(n));
    }
    // Vehicle classes, each once (by name): the spawns' and every flyer's
    // (pilots summon their own ships of any side's, docs/SHIPS.md).
    std::vector<int> classes(src.vehicles.size(), -1);
    const auto class_of = [&](int c) -> int {
        if (c < 0 || size_t(c) >= src.vehicles.size()) return -1;
        if (classes[size_t(c)] < 0) {
            const auto it = std::find_if(field.vehicles.begin(), field.vehicles.end(), [&](const VehicleClass& v) {
                return iequals(v.name, src.vehicles[size_t(c)].name);
            });
            if (it != field.vehicles.end()) {
                classes[size_t(c)] = int(it - field.vehicles.begin());
            } else {
                classes[size_t(c)] = int(field.vehicles.size());
                field.vehicles.push_back(src.vehicles[size_t(c)]);
            }
        }
        return classes[size_t(c)];
    };
    for (const VehicleSpawn& spawn : src.vehicle_spawns) {
        if (!aboard(spawn.position) || (spawn.post >= 0 && spawn.post != hangar)) continue;
        VehicleSpawn n = spawn;
        n.position = ship.place(spawn.position);
        n.yaw = ship.turn(spawn.yaw);
        n.post = spawn.post >= 0 ? hangar_post : -1;
        n.vehicle[size_t(team)] = class_of(spawn.vehicle[size_t(s)]);
        n.vehicle[size_t(1 - team)] = class_of(spawn.vehicle[size_t(1 - s)]);
        n.turret_team = spawn.turret_team < 0 ? -1 : side(spawn.turret_team);
        field.vehicle_spawns.push_back(std::move(n));
    }
    for (size_t c = 0; c < src.vehicles.size(); ++c) {
        if (src.vehicles[c].kind == VehicleKind::flyer) class_of(int(c));
    }
    for (const TurretChair& chair : src.turret_chairs) {
        if (!aboard(chair.position)) continue;
        TurretChair n = chair;
        n.position = ship.place(chair.position);
        n.yaw = ship.turn(chair.yaw);
        n.team = side(chair.team);
        field.turret_chairs.push_back(std::move(n));
    }
    // Its collision: the space map's triangles in the box, a destructible's
    // part renumbered (another's, a frigate's, left behind).
    std::optional<MapCollision> loaded;
    if (src_collision == nullptr) {
        if (const std::filesystem::path file = map_collision_path(src.terrain);
            !src.terrain.empty() && std::filesystem::exists(file)) {
            loaded = load_map_collision(file);
            src_collision = &*loaded;
        }
    }
    if (src_collision != nullptr) {
        for (MapCollision::Triangle t : src_collision->triangles) {
            if (!aboard((t.a + t.b + t.c) * (1.0 / 3.0))) continue;
            if (t.part != 0) {
                const int magnitude = std::abs(int(t.part));
                const int base = magnitude % moved_part;
                if (base != 0) {
                    const int n = moved(base - 1);
                    if (n < 0) continue;
                    const int renumbered = n + 1 + (magnitude >= moved_part ? moved_part : 0);
                    t.part = int16_t(t.part > 0 ? renumbered : -renumbered);
                }
            }
            t.a = ship.place(t.a);
            t.b = ship.place(t.b);
            t.c = ship.place(t.c);
            collision.triangles.push_back(t);
        }
    }
    ship.destructibles = std::move(renumber);
    field.capital_ships.push_back(std::move(ship));
}

void lift_capital_ship(Battlefield& field, int team, const std::filesystem::path& space_file, Vec3 at, double yaw,
                       MapCollision& collision, const std::string& where) {
    lift_ship(field, team, load_battlefield(space_file), space_file.filename().string(), at, yaw, collision, nullptr,
              where);
}

// Orbital Assault's lines (docs/ORBITAL_ASSAULT.md): CapitalShip = <team 1|2>
// <space battlefield file> x y z yaw (where its hangar's middle goes, in the
// battlefield's coordinates, and its turn in degrees); Pad = x z yaw
// large|small; FlyBounds = x0 z0 x1 z1; SystemTickets (what a ship's scored
// systems cost together, split by Battlefront's points) and ShipLossTickets.
void read_orbital(Battlefield& field, const Ini::Section& main, const std::filesystem::path& path,
                  const std::string& where) {
    constexpr double degrees = 3.14159265358979323846 / 180.0;
    auto collision = std::make_shared<MapCollision>();
    for (const auto& [key, value] : main.values) {
        if (iequals(key, "CapitalShip")) {
            std::istringstream fields(value);
            int team = 0;
            std::string file;
            double x = 0, y = 0, z = 0, yaw = 0;
            if (!(fields >> team >> file >> x >> y >> z >> yaw) || team < 1 || team > 2) {
                throw std::runtime_error(where + ": CapitalShip is \"<team 1|2> <space battlefield> x y z yaw\", got \"" +
                                         value + "\"");
            }
            if (std::any_of(field.capital_ships.begin(), field.capital_ships.end(),
                            [&](const CapitalShip& s) { return s.team == team - 1; })) {
                throw std::runtime_error(where + ": a second CapitalShip for team " + std::to_string(team));
            }
            lift_capital_ship(field, team - 1, path.parent_path() / file, {field.source_x * x, y, z}, yaw * degrees,
                              *collision, where);
        } else if (iequals(key, "Pad")) {
            std::istringstream fields(value);
            double x = 0, z = 0, yaw = 0;
            std::string size;
            if (!(fields >> x >> z >> yaw >> size) || !(iequals(size, "large") || iequals(size, "small"))) {
                throw std::runtime_error(where + ": Pad is \"x z yaw large|small\", got \"" + value + "\"");
            }
            GroundPad pad;
            pad.position = {field.source_x * x, 0, z};
            pad.yaw = yaw * degrees;
            pad.large = iequals(size, "large");
            double best = 1e300;
            for (size_t i = 0; i < field.posts.size(); ++i) {
                const CommandPost& post = field.posts[i];
                const double d = std::hypot(post.position.x - pad.position.x, post.position.z - pad.position.z);
                if (!post.aboard && d < best) {
                    best = d;
                    pad.post = int(i);
                }
            }
            field.ground_pads.push_back(pad);
        } else if (iequals(key, "FlyBounds")) {
            std::istringstream fields(value);
            double x0 = 0, z0 = 0, x1 = 0, z1 = 0;
            if (!(fields >> x0 >> z0 >> x1 >> z1) || x0 == x1 || z0 == z1) {
                throw std::runtime_error(where + ": FlyBounds is \"x0 z0 x1 z1\", got \"" + value + "\"");
            }
            x0 *= field.source_x;
            x1 *= field.source_x;
            field.fly_bounds = std::array<double, 4>{std::min(x0, x1), std::min(z0, z1), std::max(x0, x1),
                                                     std::max(z0, z1)};
        }
    }
    if (field.capital_ships.size() != 2) {
        throw std::runtime_error(where + ": Orbital Assault needs a CapitalShip for each team");
    }
    field.fleet_collision = std::move(collision);
    // The flight ceiling: 150 m over the higher ship's top.
    double top = -1e18;
    for (const CapitalShip& ship : field.capital_ships) top = std::max(top, ship.at.y + ship.box_max.y - ship.anchor.y);
    field.max_fly_y = top + 150.0;
    // What each ship's systems cost: SystemTickets shared by Battlefront's points.
    const double system_tickets = std::max(0.0, main.number("SystemTickets", orbital_system_tickets));
    field.ship_loss_tickets = std::max(0.0, main.number("ShipLossTickets", orbital_ship_loss_tickets));
    for (int team = 0; team < 2; ++team) {
        double points = 0;
        for (const SpaceSystem& sys : field.space_systems) {
            if (sys.owner_team == team && sys.points > 0) points += sys.points;
        }
        for (SpaceSystem& sys : field.space_systems) {
            if (sys.owner_team == team && sys.points > 0 && points > 0) sys.tickets = system_tickets * sys.points / points;
        }
    }
}

} // namespace

void lift_capital_ship(Battlefield& field, int team, const Battlefield& space, const std::string& from, Vec3 at,
                       double yaw, MapCollision& collision, const MapCollision* space_collision) {
    lift_ship(field, team, space, from, at, yaw, collision, space_collision, from);
}

// A number a battlefield file may set per mode: `<key>.<mode id>` (Count.ctf)
// for that mode, else `<key>` for all of them.
static double mode_number(const Ini::Section& section, std::string_view key, GameMode mode, double fallback) {
    const std::string keyed = std::string(key) + "." + std::string(game_mode_id(mode));
    return section.number(section.get(keyed) ? std::string_view(keyed) : key, fallback);
}

Battlefield load_battlefield(const std::filesystem::path& path, GameMode mode) {
    ensure_melee_combos(path.parent_path() / ".." / "imported_assets" / "combos");  // game/battlefields/<file>
    const Ini ini = Ini::load(path);
    const std::string where = path.string();
    Battlefield field;
    const Ini::Section* main = ini.section("battlefield");
    if (main == nullptr) {
        throw std::runtime_error(where + ": no [battlefield] section");
    }
    field.name = main->get("Name").value_or(path.stem().string());
    // A battlefield on a Battlefront map is in Battlefront's coordinates
    // (its map files', and its own: Minimap, Bounds), the game's as they
    // stand; one on Galaxies' terrain in Galaxies', mirrored.
    field.source_x = main->get("Map") ? 1 : -1;
    // Its other modes: Mode = <id> <map file>.
    std::optional<std::filesystem::path> mode_map;
    for (const auto& [key, value] : main->values) {
        if (!iequals(key, "Mode")) {
            continue;
        }
        std::istringstream fields(value);
        std::string id, file;
        fields >> id >> file;
        const auto parsed = parse_game_mode(id);
        // Orbital Assault is fought over the map's own (conquest) posts: no
        // layer of its own, its capital ships (CapitalShip lines) on top.
        if (parsed == GameMode::orbital_assault && file.empty()) {
            field.modes.push_back(*parsed);
            continue;
        }
        if (!parsed || file.empty() || *parsed == GameMode::conquest || *parsed == GameMode::space_assault ||
            *parsed == GameMode::orbital_assault) {
            throw std::runtime_error(where + ": Mode is \"ctf|1flag|deathmatch <map file>\" or \"orbital\", got \"" + value +
                                     "\"");
        }
        field.modes.push_back(*parsed);
        if (*parsed == mode) {
            mode_map = path.parent_path() / file;
        }
    }
    field.capture_limit = std::max(1, int(main->number("CaptureLimit", field.capture_limit)));
    field.kill_limit = std::max(1, int(main->number("KillLimit", field.kill_limit)));
    const bool orbital = mode == GameMode::orbital_assault;
    if (orbital && std::find(field.modes.begin(), field.modes.end(), mode) == field.modes.end()) {
        throw std::runtime_error(where + ": " + field.name + " has no " + std::string(game_mode_name(mode)));
    }
    if (mode != GameMode::conquest && mode != GameMode::space_assault && !orbital && !mode_map) {
        throw std::runtime_error(where + ": " + field.name + " has no " + std::string(game_mode_name(mode)));
    }
    if (const auto bounds = main->get("Bounds")) {
        read_bounds(field, *bounds, where);
    }
    // (Tickets.orbital for Orbital Assault's, by default its 500, not Conquest's.)
    field.tickets = orbital ? main->number("Tickets.orbital", orbital_tickets) : main->number("Tickets", field.tickets);
    field.warmup = main->number("Warmup", field.warmup);
    field.results = main->number("Results", field.results);
    field.victory_time = main->number("VictoryTime", field.victory_time);
    field.bleed = main->number("Bleed", field.bleed);
    field.out_of_bounds_time = main->number("OutOfBoundsTime", field.out_of_bounds_time);
    field.min_players = size_t(std::max(1.0, main->number("MinPlayers", double(field.min_players))));
    if (const auto minimap = main->get("Minimap")) {
        std::istringstream fields(*minimap);
        double x0 = 0, z0 = 0, x1 = 0, z1 = 0;
        if (!(fields >> x0 >> z0 >> x1 >> z1) || x0 == x1 || z0 == z1) {
            throw std::runtime_error(where + ": Minimap is \"left_x top_z right_x bottom_z\"");
        }
        field.minimap = {field.source_x * x0, z0, field.source_x * x1, z1};
    }

    size_t team_count = 0;
    for (const Ini::Section& s : ini.sections()) {
        if (s.name == "team") {
            if (team_count == field.teams.size()) {
                throw std::runtime_error(where + ": more than two teams");
            }
            Team& team = field.teams[team_count++];
            team.name = s.get("Name").value_or("Team " + std::to_string(team_count));
            team.side = s.get("Side").value_or(side_for(team.name));
            for (const auto& [key, value] : s.values) {
                if (iequals(key, "Loadout")) {
                    team.loadouts.push_back(load_loadout(path.parent_path() / value));
                }
            }
            if (team.loadouts.empty()) {
                throw std::runtime_error(where + ": team " + team.name + " has no Loadout");
            }
        }
    }
    if (team_count != field.teams.size()) {
        throw std::runtime_error(where + ": needs two [team] sections");
    }
    if (const Ini::Section* s = ini.section("natives")) {
        Natives natives;
        natives.team.name = s->get("Name").value_or("Natives");
        natives.look = s->get("Look").value_or("");
        // How many, in this mode: Battlefront's scripts set each mode's
        // locals up (or leave them out) on their own.
        natives.count = int(mode_number(*s, "Count", mode, 0));
        if (const auto friends = s->get("Friends")) {
            std::istringstream fields(*friends);
            for (int number = 0; fields >> number;) {
                if (number < 1 || number > 2) {
                    throw std::runtime_error(where + ": natives' Friends are team numbers, 1 or 2");
                }
                natives.friends.push_back(number - 1);
            }
        }
        natives.ticket_cost = std::max(0.0, s->number("TicketCost", 0));
        for (const auto& [key, value] : s->values) {
            if (iequals(key, "Loadout")) {
                natives.team.loadouts.push_back(load_loadout(path.parent_path() / value));
            }
        }
        if (natives.count < 0 || natives.team.loadouts.empty()) {
            throw std::runtime_error(where + ": [natives] needs a Count and a Loadout");
        }
        if (natives.count > 0) {
            field.natives = std::move(natives);
        }
    }
    // Another era's vehicles where the map spawns this one's (VehicleSwap).
    const std::vector<VehicleSwap> swaps = read_vehicle_swaps(*main, where);
    // A Battlefront map's posts, bounds and terrain, then any of our own.
    if (const auto map = main->get("Map")) {
        const std::filesystem::path map_path = path.parent_path() / *map;
        if (!std::filesystem::exists(map_path)) {
            throw std::runtime_error(where + ": map file " + map_path.string() +
                                     " is missing (export it with bf2tool export-map)");
        }
        const Ini map_ini = Ini::load(map_path);
        if (const Ini::Section* about = map_ini.section("map")) {
            if (const auto bounds = about->get("Bounds"); bounds && !main->get("Bounds")) {
                read_bounds(field, *bounds, map_path.string());
            }
            if (const auto fly_h = about->get("FlyHeight")) {
                double lo = 0, hi = 0;
                if (std::istringstream(*fly_h) >> lo >> hi && lo < hi) {
                    field.min_fly_y = lo;
                    field.max_fly_y = hi;
                }
            }
            if (const auto limit = about->get("ScoreLimit")) {
                field.score_limit = std::max(0, std::atoi(limit->c_str()));
            }
            if (const auto terrain = about->get("Terrain")) {
                field.terrain = map_path.parent_path() / *terrain;
            }
            read_barriers(field, *about, map_path.string());
            read_regions(field, *about, map_path.string());
        }
        for (const Ini::Section& section : map_ini.sections()) {
            if (!iequals(section.name, "turret_chair")) {
                continue;
            }
            TurretChair chair;
            chair.name = section.get("Name").value_or("Turret Chair");
            double cx = 0, cz = 0, cy = 0;
            if (const auto pos = section.get("Position"); !pos || !(std::istringstream(*pos) >> cx >> cz >> cy)) {
                continue;
            }
            chair.position = {field.source_x * cx, cy, cz};
            if (const auto fwd = section.get("Forward")) {
                double fx = 0, fz = 1;
                if (std::istringstream(*fwd) >> fx >> fz && (fx != 0 || fz != 0)) {
                    chair.yaw = source_yaw(fx, fz, field.source_x);
                }
            }
            if (const auto t = section.get("Team")) {
                const int team_num = std::atoi(t->c_str());
                if (team_num == 1 || team_num == 2) {
                    chair.team = team_num - 1;
                }
            }
            field.turret_chairs.push_back(std::move(chair));
        }
        read_posts(field, map_ini, map_path.string());
        // Its vehicles, where bf2tool export-vehicle wrote them (Vehicles =
        // a directory, relative to this file).
        // Attacker = the team Battlefront's mission has attack (default the first).
        if (const auto vehicles = main->get("Vehicles")) {
            size_t attacker = 0;
            if (const auto name = main->get("Attacker")) {
                const auto it = std::find_if(field.teams.begin(), field.teams.end(),
                                             [&](const Team& team) { return iequals(team.name, *name); });
                if (it == field.teams.end()) {
                    throw std::runtime_error(where + ": Attacker names no team: " + *name);
                }
                attacker = size_t(it - field.teams.begin());
            }
            read_vehicle_spawns(field, map_ini, path.parent_path() / *vehicles, map_path.string(), attacker, true,
                                swaps);
        }
        // Another mode's layer: its posts, vehicle spawns and flags in
        // place of conquest's (turrets and the rest stay the map's).
        if (mode_map) {
            if (!std::filesystem::exists(*mode_map)) {
                throw std::runtime_error(where + ": map file " + mode_map->string() +
                                         " is missing (export it with bf2tool export-map --mode " +
                                         std::string(game_mode_id(mode)) + ")");
            }
            const Ini mode_ini = Ini::load(*mode_map);
            field.posts.clear();
            std::erase_if(field.vehicle_spawns, [](const VehicleSpawn& spawn) { return spawn.post >= 0; });
            read_posts(field, mode_ini, mode_map->string());
            if (const auto vehicles = main->get("Vehicles")) {
                size_t attacker = 0;
                if (const auto name = main->get("Attacker")) {
                    for (size_t t = 0; t < field.teams.size(); ++t) {
                        if (iequals(field.teams[t].name, *name)) attacker = t;
                    }
                }
                read_vehicle_spawns(field, mode_ini, path.parent_path() / *vehicles, mode_map->string(), attacker,
                                    false, swaps);
            }
            if (const Ini::Section* about = mode_ini.section("map")) {
                read_flags(field, *about, mode_map->string());
            }
        }
    } else if (mode_map) {
        throw std::runtime_error(where + ": a Mode needs the battlefield's Map");
    }
    read_posts(field, ini, where);
    // Vehicle spawns of the battlefield's own, beside its map's
    // ([vehicle_spawn] as in a map file, read from its Vehicles): what
    // Battlefront's mission never spawned there (Geonosis' gunships and
    // starfighters). The map's own layer only: another mode's posts differ.
    if (const auto vehicles = main->get("Vehicles"); vehicles && !mode_map) {
        size_t attacker = 0;
        if (const auto name = main->get("Attacker")) {
            for (size_t t = 0; t < field.teams.size(); ++t) {
                if (iequals(field.teams[t].name, *name)) attacker = t;
            }
        }
        read_vehicle_spawns(field, ini, path.parent_path() / *vehicles, where, attacker, false, swaps);
    }
    // What players see the posts called: PostName = x z <name>, by where a
    // post stands (Battlefront's ids repeat within a mode, and mean other
    // posts in another mode). Lines for another mode's posts match none.
    for (const auto& [key, value] : main->values) {
        if (!iequals(key, "PostName")) {
            continue;
        }
        std::istringstream fields(value);
        double x = 0, z = 0;
        std::string label;
        if (!(fields >> x >> z) || !std::getline(fields >> std::ws, label) || label.empty()) {
            throw std::runtime_error(where + ": PostName is \"x z <name>\", got \"" + value + "\"");
        }
        for (CommandPost& post : field.posts) {
            if (std::hypot(post.position.x - field.source_x * x, post.position.z - z) < 1.0) {
                post.label = label;
            }
        }
    }
    read_barriers(field, *main, where);
    read_regions(field, *main, where);
    if (const auto fly_h = main->get("FlyHeight")) {
        double lo = 0, hi = 0;
        if (std::istringstream(*fly_h) >> lo >> hi && lo < hi) {
            field.min_fly_y = lo;
            field.max_fly_y = hi;
        }
    }
    if (const auto limit = main->get("ScoreLimit")) {
        field.score_limit = std::max(0, std::atoi(limit->c_str()));
    }
    const auto find_destructible = [&](const std::string& name) -> int {
        for (size_t i = 0; i < field.destructibles.size(); ++i) {
            if (iequals(field.destructibles[i].name, name)) {
                return int(i);
            }
        }
        return -1;
    };
    struct Pool {
        std::string controller;
        double max_shield, add_shield;
    };
    std::vector<Pool> pools;  // ShieldPool lines, for the ShieldLinks once all are read
    const auto read_space_links = [&](const Ini::Section* sec) {
        if (sec == nullptr) return;
        for (const auto& [key, value] : sec->values) {
            if (iequals(key, "ShieldLink") || iequals(key, "DestroyLink")) {
                std::istringstream ss(value);
                std::string head, item;
                if (!(ss >> head)) continue;
                const int src = find_destructible(head);
                if (src < 0) continue;
                std::vector<int> targets;
                size_t listed = 0;
                while (ss >> item) {
                    ++listed;
                    if (const int idx = find_destructible(item); idx >= 0) {
                        targets.push_back(idx);
                    }
                }
                if (targets.empty()) continue;
                if (iequals(key, "ShieldLink")) {
                    ShieldLink link{src, std::move(targets)};
                    link.objects = listed;
                    field.shield_links.push_back(std::move(link));
                } else {
                    field.destroy_links.push_back({src, std::move(targets)});
                }
            } else if (iequals(key, "TurretMainframe") || iequals(key, "DestroyTurrets")) {
                std::istringstream ss(value);
                std::string head, item;
                if (!(ss >> head)) continue;
                const int src = find_destructible(head);
                if (src < 0) continue;
                TurretMainframe entry{src, {}};
                while (ss >> item) {
                    entry.turrets.push_back(item);
                }
                if (entry.turrets.empty()) continue;
                if (iequals(key, "TurretMainframe")) {
                    field.turret_mainframes.push_back(std::move(entry));
                } else {
                    field.destroy_turrets.push_back(std::move(entry));
                }
            } else if (iequals(key, "ShieldPool")) {
                // A map script's own LinkedShields maxShield and addShield.
                std::istringstream ss(value);
                std::string head;
                double max_shield = 0, add_shield = 0;
                if (!(ss >> head >> max_shield >> add_shield) || max_shield <= 0 || add_shield < 0) {
                    throw std::runtime_error(where + ": ShieldPool is \"<controller> <max> <add>\", got \"" + value +
                                             "\"");
                }
                pools.push_back({head, max_shield, add_shield});
            } else if (iequals(key, "SpaceSystem")) {
                std::istringstream ss(value);
                std::string name, kind;
                int team_num = 0;
                double pts = 0;
                if (!(ss >> name >> team_num >> kind >> pts) || team_num < 1 || team_num > 2) continue;
                std::string label;
                std::getline(ss >> std::ws, label);
                const int idx = find_destructible(name);
                if (idx >= 0) {
                    field.space_systems.push_back({idx, team_num - 1, kind, pts, label.empty() ? name : label});
                }
            }
        }
    };
    if (const auto map = main->get("Map")) {
        const Ini map_ini = Ini::load(path.parent_path() / *map);
        read_space_links(map_ini.section("map"));
    }
    read_space_links(main);
    // SystemPoints = <n>: each scored system and frigate worth n in place of
    // Battlefront's 18, a ship's engines sharing theirs as they share the 18.
    if (const auto each = main->get("SystemPoints")) {
        const double scale = std::max(0.0, std::atof(each->c_str())) / battlefront_system_points;
        for (SpaceSystem& sys : field.space_systems) {
            sys.points *= scale;
        }
    }
    for (const Pool& pool : pools) {
        const int controller = find_destructible(pool.controller);
        for (ShieldLink& link : field.shield_links) {
            if (controller >= 0 && link.controller == controller) {
                link.max_shield = pool.max_shield;
                link.add_shield = pool.add_shield;
            }
        }
    }
    // Associate turret Teams if not resolved yet (`[turret]` Team = 1|2 in map_ini):
    if (const auto map = main->get("Map")) {
        const Ini map_ini = Ini::load(path.parent_path() / *map);
        std::map<std::string, int> turret_teams;
        for (const Ini::Section& section : map_ini.sections()) {
            if (iequals(section.name, "turret")) {
                if (const auto t = section.get("Team")) {
                    const int team_num = std::atoi(t->c_str());
                    if (team_num == 1 || team_num == 2) {
                        std::string nm = section.get("Name").value_or("");
                        for (char& c : nm) c = char(std::tolower(static_cast<unsigned char>(c)));
                        turret_teams[nm] = team_num - 1;
                    }
                }
            }
        }
        for (VehicleSpawn& vs : field.vehicle_spawns) {
            std::string nm = vs.name;
            for (char& c : nm) c = char(std::tolower(static_cast<unsigned char>(c)));
            if (const auto it = turret_teams.find(nm); it != turret_teams.end()) {
                vs.turret_team = it->second;
            }
        }
    }
    if (field.is_space()) {
        const auto nearest_team = [&](Vec3 p) {
            int best_team = -1;
            double best_d2 = 1e30;
            for (const CommandPost& cp : field.posts) {
                if (cp.owner == 0 || cp.owner == 1) {
                    const Vec3 diff = cp.position - p;
                    const double d2 = diff.dot(diff);
                    if (d2 < best_d2) {
                        best_d2 = d2;
                        best_team = cp.owner;
                    }
                }
            }
            return best_team;
        };
        for (TurretChair& chair : field.turret_chairs) {
            if (chair.team < 0) chair.team = nearest_team(chair.position);
        }
        for (VehicleSpawn& vs : field.vehicle_spawns) {
            if (vs.post < 0 && vs.turret_team < 0 && vs.vehicle[0] >= 0 &&
                size_t(vs.vehicle[0]) < field.vehicles.size() &&
                field.vehicles[size_t(vs.vehicle[0])].kind == VehicleKind::turret) {
                vs.turret_team = nearest_team(vs.position);
            }
        }
        // Let bots on foot target interior critical systems (shield gen,
        // engine console, life support console, turret mainframe: the
        // consoles' kinds end in _int; they stand outside the hangars, and
        // were missed).
        for (const SpaceSystem& sys : field.space_systems) {
            if (sys.destructible >= 0 && size_t(sys.destructible) < field.destructibles.size() &&
                (sys.owner_team == 0 || sys.owner_team == 1) &&
                (sys.kind == "shieldgen" || sys.kind == "autodefense" || sys.kind.ends_with("_int") ||
                 field.in_landing_region(field.destructibles[size_t(sys.destructible)].center))) {
                auto& atk = field.destructibles[size_t(sys.destructible)].attackers;
                if (std::find(atk.begin(), atk.end(), 1 - sys.owner_team) == atk.end()) {
                    atk.push_back(1 - sys.owner_team);
                }
            }
        }
    }
    // The bounds shrink to the boundaries'.
    if (!field.boundaries.empty()) {
        double x0 = 1e18, z0 = 1e18, x1 = -1e18, z1 = -1e18;
        for (const auto& polygon : field.boundaries) {
            for (const Vec3& p : polygon) {
                x0 = std::min(x0, p.x);
                z0 = std::min(z0, p.z);
                x1 = std::max(x1, p.x);
                z1 = std::max(z1, p.z);
            }
        }
        field.min_x = std::max(field.min_x, x0);
        field.min_z = std::max(field.min_z, z0);
        field.max_x = std::min(field.max_x, x1);
        field.max_z = std::min(field.max_z, z1);
    }
    if (field.posts.empty()) {
        throw std::runtime_error(where + ": no [post] sections");
    }
    for (size_t t = 0; t < field.teams.size(); ++t) {
        if (std::none_of(field.posts.begin(), field.posts.end(), [&](const CommandPost& p) { return p.owner == int(t); })) {
            throw std::runtime_error(where + ": team " + field.teams[t].name + " starts with no post to spawn at");
        }
    }
    // Objectives: what a team wants destroyed, by name.
    for (const auto& [key, value] : main->values) {
        if (!iequals(key, "Objective")) {
            continue;
        }
        std::istringstream fields(value);
        std::string name;
        int team = 0;
        if (!(fields >> name >> team) || team < 1 || team > 2) {
            throw std::runtime_error(where + ": Objective is \"<destructible's name> <team number>\", got \"" + value +
                                     "\"");
        }
        const auto it = std::find_if(field.destructibles.begin(), field.destructibles.end(),
                                     [&](const Destructible& d) { return iequals(d.name, name); });
        if (it == field.destructibles.end()) {
            throw std::runtime_error(where + ": Objective " + name + ": no such destructible");
        }
        it->attackers.push_back(team - 1);
    }
    // Posts a share of a team's bots guard. A line naming a post this mode
    // doesn't have (another mode's posts) is for that mode.
    for (const auto& [key, value] : main->values) {
        if (!iequals(key, "Defend")) {
            continue;
        }
        std::istringstream fields(value);
        Battlefield::DefendGoal goal;
        std::string name;
        if (!(fields >> goal.team >> goal.share) || goal.team < 1 || goal.team > 2 || goal.share <= 0 ||
            goal.share > 1 || !std::getline(fields >> std::ws, name) || name.empty()) {
            throw std::runtime_error(where + ": Defend is \"<team number> <share, 0 to 1> <post>\", got \"" + value +
                                     "\"");
        }
        goal.team -= 1;
        for (size_t i = 0; i < field.posts.size(); ++i) {
            if (iequals(field.posts[i].label, name) || iequals(field.posts[i].name, name)) {
                goal.post = int(i);
            }
        }
        if (goal.post >= 0) {
            field.defend.push_back(goal);
        }
    }
    // The mode it's set up for. A space battlefield's own is Space Assault.
    if (field.is_space()) {
        // Every starfighter a chassis is built on (game/items/ships.ini),
        // whichever side's it is: pilots fly their own ships for whichever
        // side they fight on (docs/SHIPS.md), so a space battle knows them
        // all, after the map's own classes (whose indices stay as they are).
        static constexpr std::array<std::string_view, 16> chassis_classes{
            "all_fly_xwing_sc",       "all_fly_awing",           "all_fly_ywing_sc",
            "all_fly_gunship_sc",     "imp_fly_tiefighter_sc",   "imp_fly_tieinterceptor",
            "imp_fly_tiebomber_sc",   "imp_fly_trooptrans",      "rep_fly_arc170fighter_sc",
            "rep_fly_anakinstarfighter_sc", "rep_fly_vwing",     "rep_fly_gunship_sc",
            "cis_fly_droidfighter_sc", "cis_fly_tridroidfighter", "cis_fly_greviousfighter",
            "cis_fly_droidgunship"};
        if (const auto vehicles = main->get("Vehicles")) {
            for (const std::string_view name : chassis_classes) {
                if (std::any_of(field.vehicles.begin(), field.vehicles.end(),
                                [&](const VehicleClass& v) { return iequals(v.name, name); })) {
                    continue;
                }
                const std::string stem(name);
                const std::filesystem::path file = path.parent_path() / *vehicles / stem / (stem + ".ini");
                if (std::filesystem::exists(file)) field.vehicles.push_back(load_vehicle_class(file));
            }
            // And Galaxies' starships (docs/SHIPS.md Part 7), after them.
            for (VehicleClass& c : load_galaxies_ships(galaxies_ships_dir(path.parent_path() / *vehicles))) {
                field.vehicles.push_back(std::move(c));
            }
        }
        field.modes.front() = GameMode::space_assault;
        if (mode == GameMode::conquest) {
            mode = GameMode::space_assault;
        }
    } else if (mode == GameMode::space_assault) {
        throw std::runtime_error(where + ": " + field.name + " isn't a space battlefield");
    }
    field.mode = mode;
    if (mode == GameMode::ctf) {
        const bool both = std::any_of(field.flags.begin(), field.flags.end(), [](const Flag& f) { return f.owner == 0; }) &&
                          std::any_of(field.flags.begin(), field.flags.end(), [](const Flag& f) { return f.owner == 1; });
        if (!both || field.flag_captures.empty()) {
            throw std::runtime_error(where + ": Capture the Flag needs a flag per side and capture regions");
        }
    } else if (mode == GameMode::one_flag) {
        if (field.flags.size() != 1 || field.flags[0].owner >= 0 || field.flag_captures.size() < 2) {
            throw std::runtime_error(where + ": 1-Flag CTF needs one neutral flag and a capture region per side");
        }
        // Battlefront scores the flag at the other side's base (its
        // TeamNFlagCapture region stands there); ours brings it home, as
        // two-flag CTF does: each side scores in the region at its own base.
        for (FlagCapture& capture : field.flag_captures) {
            capture.team = 1 - capture.team;
        }
    } else {
        field.flags.clear();
        field.flag_captures.clear();
    }
    // Soldiers per team, as the mode's mission script sets them up (its
    // SetupTeams units, or a SetUnitCount after them): TeamSize, or
    // TeamSize.<mode id> for one mode. None: the hub's.
    if (const double size = mode_number(*main, "TeamSize", mode, 0); size > 0) {
        field.team_size = std::clamp(int(size), 1, 32);
    }
    if (mode == GameMode::ctf || mode == GameMode::one_flag || mode == GameMode::deathmatch) {
        field.time_limit = std::max(0.0, main->number("TimeLimit", 1200));
    }
    if (mode != GameMode::conquest && mode != GameMode::space_assault && !orbital) {
        // Spawn points only: Battlefront's flag and Deathmatch (Hunt) layers' posts
        // can't be taken.
        for (CommandPost& post : field.posts) {
            post.capturable = false;
        }
    }
    if (orbital) {
        read_orbital(field, *main, path, where);
    }
    if (mode == GameMode::space_assault) {
        for (int s = 0; s < 2; ++s) {
            for (size_t i = 0; i < field.posts.size(); ++i) {
                if (field.posts[i].owner != s) continue;
                try {
                    field.space_ships.push_back(ship_in_place(field, s, int(i), field.name, where));
                } catch (const std::runtime_error&) {
                    // (No hull pieces: its bots don't board it, nothing worse.)
                }
                break;
            }
        }
    }
    if (field.posts.empty() && mode != GameMode::conquest) {
        throw std::runtime_error(where + ": " + field.name + "'s " + std::string(game_mode_name(mode)) +
                                 " has no command posts to spawn at");
    }
    return field;
}

Conquest::Conquest(const Battlefield& battlefield, bool repeat) : battlefield_(battlefield), repeat_(repeat) {
    reset();
    state_.doors.assign(battlefield_.doors.size(), 0.0f);
    state_.time_left = battlefield_.warmup;
}

void Conquest::reset() {
    ship_lost_ = {};
    state_.mode = battlefield_.mode;
    state_.tickets = {battlefield_.tickets, battlefield_.tickets};
    state_.scores = {0, 0};
    const int limit = battlefield_.mode == GameMode::ctf || battlefield_.mode == GameMode::one_flag
                          ? battlefield_.capture_limit
                      : battlefield_.mode == GameMode::deathmatch ? battlefield_.kill_limit
                                                            : battlefield_.score_limit;
    state_.score_limit = uint16_t(std::clamp(limit, 0, 65535));
    state_.flags.clear();
    for (const Flag& flag : battlefield_.flags) {
        state_.flags.push_back({flag.home});
    }
    state_.dominant = -1;
    state_.victory_left = 0;
    state_.winner = -1;
    state_.posts.clear();
    for (const CommandPost& post : battlefield_.posts) {
        PostState s;
        s.owner = s.holder = int8_t(post.owner);
        s.charge = post.owner >= 0 ? 1.0f : 0.0f;
        state_.posts.push_back(s);
    }
    state_.powerup_health.clear();
    state_.powerup_health.reserve(battlefield_.powerups.size());
    for (const PowerupStation& station : battlefield_.powerups) {
        state_.powerup_health.push_back(float(station.max_health));
    }
    state_.destructibles.clear();
    for (const Destructible& d : battlefield_.destructibles) {
        state_.destructibles.push_back(float(d.max_health));
    }
    state_.shields.clear();
    for (const ShieldLink& link : battlefield_.shield_links) {
        state_.shields.push_back(link.max_shield);
    }
}

bool Conquest::can_spawn(int team, size_t post) const {
    if (team == natives_team) {
        // At a friend's post's ally spawn points; on a map with none, at a
        // neutral post.
        if (state_.phase == Phase::ended || !battlefield_.natives || post >= state_.posts.size()) {
            return false;
        }
        const bool any_ally_points = std::any_of(battlefield_.posts.begin(), battlefield_.posts.end(),
                                                 [](const CommandPost& p) { return !p.ally_spawn_points.empty(); });
        const int owner = state_.posts[post].owner;
        if (!any_ally_points) {
            return owner < 0 && !battlefield_.posts[post].aboard;
        }
        return !battlefield_.posts[post].ally_spawn_points.empty() && owner >= 0 &&
               battlefield_.allied(natives_team, owner);
    }
    return state_.phase != Phase::ended && team >= 0 && team < 2 && post < state_.posts.size() &&
           state_.posts[post].owner == team && (state_.phase != Phase::live || state_.tickets[size_t(team)] > 0);
}

std::optional<double> Conquest::reinforcements(int team) const {
    // As killed() spends them: not in Space Assault, deathmatch or the flag modes.
    if (state_.phase != Phase::live || team < 0 || team >= 2 || battlefield_.score_limit > 0 ||
        battlefield_.mode == GameMode::deathmatch || battlefield_.mode == GameMode::ctf ||
        battlefield_.mode == GameMode::one_flag) {
        return std::nullopt;
    }
    return state_.tickets[size_t(team)];
}

bool Conquest::powerup_alive(size_t index) const {
    return index < state_.powerup_health.size() && state_.powerup_health[index] > 0.0f;
}

bool Conquest::repair_destructible(size_t index, int team, double amount) {
    if (index >= battlefield_.destructibles.size() || index >= state_.destructibles.size()) {
        return false;
    }
    const Destructible& d = battlefield_.destructibles[index];
    const float top = float(d.max_health);
    float& health = state_.destructibles[index];
    if (d.invulnerable() || health >= top ||
        std::find(d.attackers.begin(), d.attackers.end(), team) != d.attackers.end()) {
        return false;
    }
    if (amount <= 0) {
        return true;
    }
    if (health > 0.0f) {
        health = std::min(top, health + float(amount));
    } else {
        // Destroyed: rebuilt from minus its full health (as one that mends
        // grows back), standing again, whole, at 0.
        if (health == 0.0f) {
            health = -top;
        }
        health = std::min(0.0f, health + float(amount));
        if (health >= 0.0f) {
            health = top;
        }
    }
    return true;
}

bool Conquest::damage_powerup(size_t index, double amount) {
    if (index >= state_.powerup_health.size() || amount <= 0 || state_.powerup_health[index] <= 0.0f) {
        return false;
    }
    state_.powerup_health[index] = float(std::max(0.0, double(state_.powerup_health[index]) - amount));
    return state_.powerup_health[index] <= 0.0f;
}

bool Conquest::repair_powerup(size_t index, double amount) {
    if (index >= state_.powerup_health.size() || index >= battlefield_.powerups.size()) {
        return false;
    }
    const double top = battlefield_.powerups[index].max_health;
    float& health = state_.powerup_health[index];
    if (double(health) >= top) {
        return false;
    }
    health = float(std::min(top, double(health) + std::max(0.0, amount)));
    return true;
}

namespace destructibles {

bool alive(std::span<const float> health, size_t index) { return index < health.size() && health[index] > 0.0f; }

bool shielded(const Battlefield& field, std::span<const float> health, std::span<const double> shields,
              size_t index) {
    for (size_t i = 0; i < field.shield_links.size() && i < shields.size(); ++i) {
        const ShieldLink& link = field.shield_links[i];
        if (link.controller >= 0 && alive(health, size_t(link.controller)) && shields[i] > 0 &&
            std::find(link.targets.begin(), link.targets.end(), int(index)) != link.targets.end()) {
            return true;
        }
    }
    return false;
}

ShieldHit hit_shield(const Battlefield& field, std::span<const float> health, std::span<double> shields,
                     size_t index, double amount) {
    for (size_t i = 0; i < field.shield_links.size() && i < shields.size(); ++i) {
        const ShieldLink& link = field.shield_links[i];
        if (link.controller < 0 || !alive(health, size_t(link.controller)) || shields[i] <= 0 ||
            std::find(link.targets.begin(), link.targets.end(), int(index)) == link.targets.end()) {
            continue;
        }
        double& pool = shields[i];
        const double taken = std::min(pool, std::max(0.0, amount));
        pool -= taken;
        ShieldHit out{amount - taken, -1};
        if (pool <= 0) {
            pool = 0;
            out.broken = link.controller;
        }
        return out;
    }
    return {amount, -1};
}

bool damage(const Battlefield& field, std::span<float> health, std::span<const double> shields, size_t index,
            double amount) {
    if (!alive(health, index) || amount <= 0 || index >= field.destructibles.size() ||
        shielded(field, health, shields, index) || field.destructibles[index].invulnerable()) {
        return false;
    }
    health[index] = float(std::max(0.0, double(health[index]) - amount));
    if (health[index] <= 0.0f && field.destructibles[index].regen > 0) {
        health[index] = -float(field.destructibles[index].max_health);  // grows back from here
    }
    return health[index] <= 0.0f;
}

void mend(const Battlefield& field, std::span<float> health, std::span<double> shields, double dt) {
    for (size_t i = 0; i < field.destructibles.size() && i < health.size(); ++i) {
        const Destructible& d = field.destructibles[i];
        float& h = health[i];
        if (d.regen <= 0 || h >= float(d.max_health)) {
            continue;
        }
        if (h <= 0.0f) {
            // Destroyed: growing back; whole, it stands again.
            h = std::min(0.0f, h + float(d.regen * dt));
            if (h >= 0.0f) {
                h = float(d.max_health);
            }
        } else {
            h = std::min(float(d.max_health), h + float(d.regen * dt));
        }
    }
    // Shields grow back while their controller stands (each target its
    // share, a hit on one setting them all to it: the pool, its share); down
    // with it.
    for (size_t i = 0; i < field.shield_links.size() && i < shields.size(); ++i) {
        const ShieldLink& link = field.shield_links[i];
        if (link.controller < 0 || !alive(health, size_t(link.controller))) {
            shields[i] = 0;
        } else if (shields[i] > 0) {
            const size_t among = link.objects > 0 ? link.objects : link.targets.size();
            const double share = link.add_shield / double(std::max<size_t>(1, among));
            shields[i] = std::min(link.max_shield, shields[i] + share * dt);
        }
    }
}

bool turret_disabled(const Battlefield& field, std::span<const float> health, std::string_view turret_name) {
    const auto matches = [&](const std::vector<TurretMainframe>& list) {
        for (const TurretMainframe& link : list) {
            if (link.destructible < 0 || alive(health, size_t(link.destructible))) {
                continue;
            }
            for (const std::string& t : link.turrets) {
                if (iequals(t, turret_name)) {
                    return true;
                }
            }
        }
        return false;
    };
    return matches(field.turret_mainframes) || matches(field.destroy_turrets);
}

}  // namespace destructibles

bool Conquest::destructible_alive(size_t index) const { return destructibles::alive(state_.destructibles, index); }

bool Conquest::destructible_shielded(size_t index) const {
    return destructibles::shielded(battlefield_, state_.destructibles, state_.shields, index);
}

Conquest::ShieldHit Conquest::hit_shield(size_t index, double amount) {
    return destructibles::hit_shield(battlefield_, state_.destructibles, state_.shields, index, amount);
}

bool Conquest::damage_destructible(size_t index, double amount) {
    return destructibles::damage(battlefield_, state_.destructibles, state_.shields, index, amount);
}

int Conquest::system_destroyed(size_t index) {
    if (battlefield_.mode != GameMode::orbital_assault || state_.phase != Phase::live) {
        return -1;
    }
    int lost = -1;
    for (const SpaceSystem& sys : battlefield_.space_systems) {
        if (sys.destructible != int(index) || sys.owner_team < 0 || sys.owner_team > 1 || sys.tickets <= 0) continue;
        const size_t team = size_t(sys.owner_team);
        state_.tickets[team] = std::max(0.0, state_.tickets[team] - sys.tickets);
        if (ship_lost_[team]) continue;
        // Its last scored system: the ship is lost.
        const bool any_left = std::any_of(battlefield_.space_systems.begin(), battlefield_.space_systems.end(),
                                          [&](const SpaceSystem& other) {
                                              return other.owner_team == sys.owner_team && other.tickets > 0 &&
                                                     other.destructible >= 0 &&
                                                     destructible_alive(size_t(other.destructible));
                                          });
        if (any_left) continue;
        ship_lost_[team] = true;
        state_.tickets[team] = std::max(0.0, state_.tickets[team] - battlefield_.ship_loss_tickets);
        for (size_t i = 0; i < battlefield_.posts.size(); ++i) {
            if (battlefield_.posts[i].aboard && battlefield_.posts[i].owner == sys.owner_team) {
                state_.posts[i].owner = state_.posts[i].holder = -1;
                state_.posts[i].charge = 0;
            }
        }
        lost = sys.owner_team;
    }
    return lost;
}

bool Conquest::turret_disabled(std::string_view turret_name) const {
    return destructibles::turret_disabled(battlefield_, state_.destructibles, turret_name);
}

bool Conquest::deadly(Vec3 feet, bool is_character) const {
    const Vec3 body = feet + Vec3{0, 0.9, 0};
    return std::any_of(battlefield_.death_regions.begin(), battlefield_.death_regions.end(), [&](const DeathRegion& r) {
        return (!r.characters_only || is_character) &&
               (r.while_standing < 0 || destructible_alive(size_t(r.while_standing))) && r.on_at(clock_) &&
               (r.contains(feet) || r.contains(body));
    });
}

bool Conquest::door_shut(size_t index) const {
    return index < state_.doors.size() && state_.doors[index] < 0.5f;
}

std::optional<double> Conquest::door_hit(Vec3 a, Vec3 b) const {
    std::optional<double> nearest;
    for (size_t i = 0; i < battlefield_.doors.size(); ++i) {
        if (door_shut(i)) {
            if (const auto t = battlefield_.doors[i].hit(a, b); t && (!nearest || *t < *nearest)) {
                nearest = t;
            }
        }
    }
    return nearest;
}

void Conquest::mend(double dt) { destructibles::mend(battlefield_, state_.destructibles, state_.shields, dt); }

void Conquest::move_doors(double dt, std::span<const Unit> units) {
    for (size_t i = 0; i < battlefield_.doors.size() && i < state_.doors.size(); ++i) {
        const Door& door = battlefield_.doors[i];
        const bool open = std::any_of(units.begin(), units.end(),
                                      [&](const Unit& unit) { return door.triggered_by(unit.position); });
        const double step = dt / door.open_time;
        state_.doors[i] = float(std::clamp(state_.doors[i] + (open ? step : -step), 0.0, 1.0));
    }
}

void Conquest::killed(int team, bool is_flyer) {
    if (state_.phase != Phase::live || team < 0) {
        return;
    }
    if (team >= 2) {
        // A native: its friends' reinforcements, if its battlefield says (TicketCost).
        if (team == natives_team && battlefield_.natives && battlefield_.natives->ticket_cost > 0 &&
            battlefield_.score_limit <= 0 && battlefield_.mode == GameMode::conquest) {
            for (const int ally : battlefield_.natives->friends) {
                double& tickets = state_.tickets[size_t(ally)];
                tickets = std::max(0.0, tickets - battlefield_.natives->ticket_cost);
            }
        }
        return;
    }
    if (battlefield_.score_limit > 0) {
        add_score(1 - team, is_flyer ? 2.0 : 1.0);
    } else if (battlefield_.mode == GameMode::deathmatch) {
        double& score = state_.scores[size_t(1 - team)];
        score = std::min(double(battlefield_.kill_limit), score + 1);
    } else if (battlefield_.mode == GameMode::ctf || battlefield_.mode == GameMode::one_flag) {
        // Reinforcements are unlimited: only captures count.
    } else {
        state_.tickets[size_t(team)] = std::max(0.0, state_.tickets[size_t(team)] - 1);
    }
}

void Conquest::add_score(int team, double points) {
    if (state_.phase != Phase::live || battlefield_.score_limit <= 0 || team < 0 || team >= 2 || points <= 0) {
        return;
    }
    state_.scores[size_t(team)] = std::min(double(battlefield_.score_limit), state_.scores[size_t(team)] + points);
}

std::vector<MatchEvent> Conquest::step(double dt, std::span<const Unit> units, size_t players) {
    std::vector<MatchEvent> events;
    clock_ += dt;
    state_.clock = clock_;
    move_doors(dt, units);
    mend(dt);
    switch (state_.phase) {
    case Phase::warmup:
        if (players < battlefield_.min_players) {
            state_.time_left = battlefield_.warmup;  // waiting for players
            break;
        }
        state_.time_left -= dt;
        if (state_.time_left <= 0) {
            reset();
            state_.phase = Phase::live;
            state_.time_left = battlefield_.time_limit;
            events.push_back({MatchEvent::went_live});
        }
        break;
    case Phase::live: {
        capture(dt, units, events);
        if (battlefield_.mode == GameMode::ctf || battlefield_.mode == GameMode::one_flag ||
            battlefield_.mode == GameMode::deathmatch) {
            if (battlefield_.mode != GameMode::deathmatch) {
                move_flags(dt, units, events);
            }
            const double limit = state_.score_limit;
            if (state_.scores[0] >= limit || state_.scores[1] >= limit) {
                finish(state_.scores[0] >= limit ? 0 : 1, events);
                break;
            }
            if (battlefield_.time_limit > 0) {
                state_.time_left -= dt;
                if (state_.time_left <= 0) {
                    state_.time_left = 0;
                    const int winner = state_.scores[0] > state_.scores[1]   ? 0
                                       : state_.scores[1] > state_.scores[0] ? 1
                                                                             : -1;
                    finish(winner, events);
                }
            }
            break;
        }
        if (battlefield_.score_limit > 0) {
            if (state_.scores[0] >= battlefield_.score_limit || state_.scores[1] >= battlefield_.score_limit) {
                const int winner = state_.scores[0] >= battlefield_.score_limit ? 0 : 1;
                finish(winner, events);
            }
            break;
        }
        // (Orbital Assault's hangars aboard the capital ships count for neither.)
        std::array<int, 2> held{};
        int total = 0;
        for (size_t i = 0; i < state_.posts.size(); ++i) {
            if (battlefield_.posts[i].aboard) continue;
            ++total;
            if (state_.posts[i].owner >= 0) {
                ++held[size_t(state_.posts[i].owner)];
            }
        }
        // The team holding more posts bleeds the other's reinforcements.
        // (Ours: Battlefront's bleed comes from per-map scripts.)
        const int lead = held[0] - held[1];
        if (lead != 0) {
            double& tickets = state_.tickets[lead > 0 ? 1 : 0];
            tickets = std::max(0.0, tickets - battlefield_.bleed * std::abs(lead) * dt);
        }
        if (state_.tickets[0] <= 0 || state_.tickets[1] <= 0) {
            const int winner = state_.tickets[0] > 0 ? 0 : state_.tickets[1] > 0 ? 1 : -1;
            finish(winner, events);
            break;
        }
        // Holding every post starts the countdown to victory.
        const int dominant = held[0] == total ? 0 : held[1] == total ? 1 : -1;
        if (dominant != state_.dominant) {
            state_.dominant = int8_t(dominant);
            state_.victory_left = battlefield_.victory_time;
        }
        if (dominant >= 0) {
            state_.victory_left -= dt;
            if (state_.victory_left <= 0) {
                finish(dominant, events);
            }
        }
        break;
    }
    case Phase::ended:
        state_.time_left = std::max(0.0, state_.time_left - dt);
        if (state_.time_left <= 0 && repeat_) {
            reset();
            state_.phase = Phase::warmup;
            state_.time_left = battlefield_.warmup;
            events.push_back({MatchEvent::restarted});
        }
        break;
    }
    return events;
}

void Conquest::finish(int winner, std::vector<MatchEvent>& events) {
    state_.phase = Phase::ended;
    state_.winner = int8_t(winner);
    state_.dominant = -1;
    state_.victory_left = 0;
    state_.time_left = battlefield_.results;
    events.push_back({MatchEvent::ended, winner});
}

void Conquest::move_flags(double dt, std::span<const Unit> units, std::vector<MatchEvent>& events) {
    const auto send_home = [&](size_t i) {
        state_.flags[i] = {battlefield_.flags[i].home};
    };
    const auto carrying = [&](uint32_t id) {
        return std::any_of(state_.flags.begin(), state_.flags.end(), [&](const FlagState& f) { return f.carrier == id; });
    };
    for (size_t i = 0; i < state_.flags.size() && i < battlefield_.flags.size(); ++i) {
        const Flag& def = battlefield_.flags[i];
        FlagState& flag = state_.flags[i];
        if (flag.carrier != 0) {
            const auto it = std::find_if(units.begin(), units.end(), [&](const Unit& u) { return u.id == flag.carrier; });
            if (it == units.end() || !it->on_foot) {
                // Its carrier fell (or climbed into a vehicle): it lies there.
                const int team = it != units.end() ? it->team : -1;
                flag.carrier = 0;
                flag.dropped_for = 0;
                events.push_back({MatchEvent::flag_dropped, team, int(i)});
                continue;
            }
            flag.position = it->position;
            for (const FlagCapture& capture : battlefield_.flag_captures) {
                if (capture.team == it->team &&
                    capture.where.touches(it->position, flag_carrier_radius, flag_carrier_height)) {
                    state_.scores[size_t(it->team)] += 1;
                    events.push_back({MatchEvent::flag_captured, it->team, int(i), it->id});
                    send_home(i);
                    break;
                }
            }
            continue;
        }
        if (!flag.home) {
            flag.dropped_for += float(dt);
            if (flag.dropped_for >= flag_return_time) {
                send_home(i);
                events.push_back({MatchEvent::flag_returned, def.owner, int(i)});
                continue;
            }
        }
        for (const Unit& unit : units) {
            if (unit.id == 0 || !unit.on_foot || unit.team < 0 || unit.team > 1) {
                continue;
            }
            const double dx = unit.position.x - flag.position.x, dz = unit.position.z - flag.position.z;
            if (dx * dx + dz * dz > flag_pickup_radius * flag_pickup_radius ||
                std::abs(unit.position.y - flag.position.y) > 2.5) {
                continue;
            }
            if (unit.team == def.owner) {
                // Its own side touches it where it lies: it goes home.
                if (!flag.home) {
                    send_home(i);
                    events.push_back({MatchEvent::flag_returned, unit.team, int(i), unit.id});
                    break;
                }
                continue;
            }
            if (carrying(unit.id)) {
                continue;
            }
            flag.carrier = unit.id;
            flag.home = false;
            flag.dropped_for = 0;
            flag.position = unit.position;
            events.push_back({MatchEvent::flag_taken, unit.team, int(i), unit.id});
            break;
        }
    }
}

void Conquest::capture(double dt, std::span<const Unit> units, std::vector<MatchEvent>& events) {
    for (size_t i = 0; i < state_.posts.size(); ++i) {
        const CommandPost& def = battlefield_.posts[i];
        PostState& post = state_.posts[i];
        std::array<int, 2> present{};
        for (const Unit& unit : units) {
            // Only soldiers on foot count (bug report 195): anyone in a vehicle,
            // in any seat, neither takes a post nor holds it nor contests it,
            // as in Battlefront II.
            if (unit.on_foot && unit.team >= 0 && unit.team < 2 && def.contains(unit.position)) {
                ++present[size_t(unit.team)];
            }
        }
        post.contested = present[0] > 0 && present[1] > 0;
        if (!def.capturable || post.contested || (present[0] == 0 && present[1] == 0)) {
            continue;  // a post nobody is in keeps its charge
        }
        const int team = present[0] > 0 ? 0 : 1;
        const double soldiers = std::min(present[size_t(team)], max_capturing_soldiers);
        if (post.owner == team) {
            post.charge = float(std::min(1.0, post.charge + soldiers * dt / def.neutralize_time));  // repairing
        } else if (post.owner >= 0) {
            post.charge = float(post.charge - soldiers * dt / def.neutralize_time);
            if (post.charge <= 0) {
                post.owner = post.holder = -1;
                post.charge = 0;
                events.push_back({MatchEvent::neutralized, team, int(i)});
            }
        } else if (post.holder >= 0 && post.holder != team) {
            post.charge = float(post.charge - soldiers * dt / def.capture_time);  // undoing the other team's capture
            if (post.charge <= 0) {
                post.holder = -1;
                post.charge = 0;
            }
        } else {
            post.holder = int8_t(team);
            post.charge = float(post.charge + soldiers * dt / def.capture_time);
            if (post.charge >= 1) {
                post.owner = int8_t(team);
                post.charge = 1;
                events.push_back({MatchEvent::captured, team, int(i)});
            }
        }
    }
}



std::shared_ptr<const World> load_battle_world(const Battlefield& field) {
    if (field.terrain.empty()) return nullptr;
    return load_world(field.terrain, field.fleet_collision.get());
}

} // namespace swbfo::core
