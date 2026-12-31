#include "swbfo/core/world.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string>
#include <unordered_map>

#include "swbfo/core/net/bytes.h"

namespace swbfo::core {

namespace {

constexpr uint32_t collision_magic = 0x4C434D53;  // "SMCL"
constexpr uint32_t collision_version = 1;
constexpr uint32_t map_collision_magic = 0x434D4D53;  // "SMMC"
constexpr uint32_t map_collision_version = 3;  // 1: without parts; 2: without blocks_vehicles
// Map triangles at most this steep (55 degrees, as MoveParams') are ground.
// (Felucia's ramp up to its cliff top has a stretch of 50.2.)
const double walkable_normal_y = std::cos(55 * std::numbers::pi / 180);
// A shot or a sight line starting under the ground is in it (a cave's room,
// a bullet that went in) if it starts this deep, or if what's this far back
// along it is under the ground too (World::cast); else it's a muzzle pushed
// a little into the slope its shooter stands against.
constexpr double buried_depth = 1.0;   // m
constexpr double buried_behind = 2.0;  // m

// Building space is small, so floats are plenty on disk. Everyone loads the
// same file, so everyone gets the same doubles.
void put_point(net::ByteWriter& out, Vec3 v) {
    out.put(float(v.x));
    out.put(float(v.y));
    out.put(float(v.z));
}

Vec3 get_point(net::ByteReader& in) {
    const float x = in.get<float>();
    const float y = in.get<float>();
    const float z = in.get<float>();
    return {x, y, z};
}

Vec3 transform(const Placement& p, Vec3 v) {
    const double c = std::cos(p.yaw);
    const double s = std::sin(p.yaw);
    return {p.position.x + c * v.x + s * v.z, p.position.y + v.y, p.position.z - s * v.x + c * v.z};
}

// 2D cross product of (b - a) and (p - a) in the XZ plane.
double cross_xz(Vec3 a, Vec3 b, Vec3 p) {
    return (b.x - a.x) * (p.z - a.z) - (b.z - a.z) * (p.x - a.x);
}

Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

double dot(Vec3 a, Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

// Where segment a..b crosses triangle (p0, p1, p2), 0..1 along it, from
// either side (Moller-Trumbore).
std::optional<double> segment_triangle(Vec3 a, Vec3 d, Vec3 p0, Vec3 p1, Vec3 p2) {
    const Vec3 e1 = p1 - p0, e2 = p2 - p0;
    const Vec3 p = cross(d, e2);
    const double det = dot(e1, p);
    if (std::abs(det) < 1e-12) {
        return std::nullopt;
    }
    const Vec3 s = a - p0;
    const double u = dot(s, p) / det;
    if (u < 0 || u > 1) {
        return std::nullopt;
    }
    const Vec3 q = cross(s, e1);
    const double v = dot(d, q) / det;
    if (v < 0 || u + v > 1) {
        return std::nullopt;
    }
    const double t = dot(e2, q) / det;
    if (t < 0 || t > 1) {
        return std::nullopt;
    }
    return t;
}

// The part of a polygon on one side of a height: keeps y >= height (above)
// or y <= height. Returns the new vertex count; `out` holds up to 8.
int clip_height(const Vec3* in, int count, double height, bool above, Vec3* out) {
    int n = 0;
    for (int i = 0; i < count; ++i) {
        const Vec3 p = in[i], q = in[(i + 1) % count];
        const bool p_in = above ? p.y >= height : p.y <= height;
        const bool q_in = above ? q.y >= height : q.y <= height;
        if (p_in) {
            out[n++] = p;
        }
        if (p_in != q_in) {
            const double t = (height - p.y) / (q.y - p.y);
            out[n++] = p + (q - p) * t;
        }
    }
    return n;
}

// Closest point to (x, z) on the segment p..q, in XZ.
Vec3 closest_on_segment_xz(Vec3 p, Vec3 q, double x, double z) {
    const double ex = q.x - p.x, ez = q.z - p.z;
    const double length2 = ex * ex + ez * ez;
    const double t = length2 < 1e-12 ? 0 : std::clamp(((x - p.x) * ex + (z - p.z) * ez) / length2, 0.0, 1.0);
    return {p.x + ex * t, 0, p.z + ez * t};
}

// Where a body's center stands against a convex polygon seen from above:
// over it, or else how far from it and its nearest point.
struct Contact {
    bool over = false;
    double distance = 0;
    Vec3 nearest;
};

Contact contact_xz(const Vec3* polygon, int n, Vec3 center) {
    // Over the polygon: every edge turns the same way around the center.
    Contact out;
    double turn = 0;
    bool over = n >= 3;
    for (int i = 0; i < n && over; ++i) {
        const double c = cross_xz(polygon[i], polygon[(i + 1) % n], center);
        if (std::abs(c) < 1e-12) {
            continue;
        }
        over = turn == 0 || (c > 0) == (turn > 0);
        turn = c;
    }
    out.over = over && turn != 0;
    if (out.over) {
        return out;
    }
    double best = std::numeric_limits<double>::infinity();
    for (int i = 0; i < n; ++i) {
        const Vec3 q = closest_on_segment_xz(polygon[i], polygon[(i + 1) % n], center.x, center.z);
        const double d2 = (q.x - center.x) * (q.x - center.x) + (q.z - center.z) * (q.z - center.z);
        if (d2 < best) {
            best = d2;
            out.nearest = q;
        }
    }
    out.distance = std::sqrt(best);
    return out;
}

// The part of a triangle between two heights (a body's knees and head).
// Returns the vertex count; `slab` holds up to 8.
int slab_of(const Vec3 (&triangle)[3], double lo, double hi, Vec3* slab) {
    Vec3 above[8];
    return clip_height(above, clip_height(triangle, 3, lo, true, above), hi, false, slab);
}

} // namespace

void save_building_collision(const BuildingCollision& collision, const std::filesystem::path& path) {
    net::ByteWriter out;
    out.put(collision_magic);
    out.put(collision_version);
    out.put(uint32_t(collision.floors.size()));
    for (const auto& floor : collision.floors) {
        put_point(out, floor.a);
        put_point(out, floor.b);
        put_point(out, floor.c);
        out.put(int32_t(floor.cell));
    }
    out.put(uint32_t(collision.walls.size()));
    for (const auto& wall : collision.walls) {
        put_point(out, wall.a);
        put_point(out, wall.b);
        out.put(float(wall.height));
    }
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(out.data().data()), std::streamsize(out.data().size()));
    if (!file) {
        throw std::runtime_error("cannot write " + path.string());
    }
}

BuildingCollision load_building_collision(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("cannot open " + path.string());
    }
    const std::vector<uint8_t> data{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    BuildingCollision collision;
    try {
        net::ByteReader in(data);
        if (in.get<uint32_t>() != collision_magic || in.get<uint32_t>() != collision_version) {
            throw std::runtime_error(path.string() + " is not a version 1 building collision file");
        }
        const uint32_t floors = in.get<uint32_t>();
        for (uint32_t i = 0; i < floors; ++i) {
            BuildingCollision::Floor floor;
            floor.a = get_point(in);
            floor.b = get_point(in);
            floor.c = get_point(in);
            floor.cell = in.get<int32_t>();
            collision.floors.push_back(floor);
        }
        const uint32_t walls = in.get<uint32_t>();
        for (uint32_t i = 0; i < walls; ++i) {
            BuildingCollision::Wall wall;
            wall.a = get_point(in);
            wall.b = get_point(in);
            wall.height = in.get<float>();
            collision.walls.push_back(wall);
        }
        if (!in.at_end()) {
            throw std::runtime_error(path.string() + " has trailing bytes");
        }
    } catch (const net::PacketError&) {
        throw std::runtime_error(path.string() + " is truncated");
    }
    return collision;
}

void save_map_collision(const MapCollision& collision, const std::filesystem::path& path) {
    net::ByteWriter out;
    out.put(map_collision_magic);
    out.put(map_collision_version);
    out.put(uint32_t(collision.triangles.size()));
    for (const auto& triangle : collision.triangles) {
        put_point(out, triangle.a);
        put_point(out, triangle.b);
        put_point(out, triangle.c);
        out.put(triangle.blocks);
        out.put(triangle.part);
    }
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(out.data().data()), std::streamsize(out.data().size()));
    if (!file) {
        throw std::runtime_error("cannot write " + path.string());
    }
}

MapCollision load_map_collision(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("cannot open " + path.string());
    }
    const std::vector<uint8_t> data{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    MapCollision collision;
    try {
        net::ByteReader in(data);
        if (in.get<uint32_t>() != map_collision_magic) {
            throw std::runtime_error(path.string() + " is not a map collision file");
        }
        const uint32_t version = in.get<uint32_t>();
        if (version < 1 || version > map_collision_version) {
            throw std::runtime_error(path.string() + " is a map collision file of an unknown version");
        }
        const uint32_t count = in.get<uint32_t>();
        collision.triangles.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            MapCollision::Triangle triangle;
            triangle.a = get_point(in);
            triangle.b = get_point(in);
            triangle.c = get_point(in);
            triangle.blocks = in.get<uint8_t>();
            if (version < 3 && (triangle.blocks & blocks_characters)) {
                triangle.blocks |= blocks_vehicles;  // vehicles met what characters did
            }
            if (version >= 2) {
                triangle.part = in.get<int16_t>();
            }
            collision.triangles.push_back(triangle);
        }
        if (!in.at_end()) {
            throw std::runtime_error(path.string() + " has trailing bytes");
        }
    } catch (const net::PacketError&) {
        throw std::runtime_error(path.string() + " is truncated");
    }
    return collision;
}

std::filesystem::path map_collision_path(const std::filesystem::path& bake) {
    return std::filesystem::path(bake.string() + ".collision");
}

// Lifts, as text: a header line, then one lift per line: its footprint
// (min x, min z, max x, max z), its floor count, and the floors.
void save_lifts(const std::vector<Lift>& lifts, const std::filesystem::path& path) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        throw std::runtime_error("can't write " + path.string());
    }
    out.precision(10);
    out << "swbfo-lifts 1\n";
    for (const Lift& lift : lifts) {
        out << lift.min_x << ' ' << lift.min_z << ' ' << lift.max_x << ' ' << lift.max_z << ' ' << lift.levels.size();
        for (const double level : lift.levels) {
            out << ' ' << level;
        }
        out << '\n';
    }
}

std::vector<Lift> load_lifts(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::string magic;
    int version = 0;
    if (!(in >> magic >> version) || magic != "swbfo-lifts" || version != 1) {
        throw std::runtime_error("not a lifts file: " + path.string());
    }
    std::vector<Lift> lifts;
    Lift lift;
    size_t count = 0;
    while (in >> lift.min_x >> lift.min_z >> lift.max_x >> lift.max_z >> count) {
        if (count < 2 || count > 64) {
            throw std::runtime_error("bad lift in " + path.string());
        }
        lift.levels.assign(count, 0);
        for (double& level : lift.levels) {
            if (!(in >> level)) {
                throw std::runtime_error("truncated lift in " + path.string());
            }
        }
        std::sort(lift.levels.begin(), lift.levels.end());
        lifts.push_back(lift);
    }
    if (!in.eof()) {
        throw std::runtime_error("malformed lifts file: " + path.string());
    }
    return lifts;
}

std::filesystem::path lifts_path(const std::filesystem::path& bake) {
    return std::filesystem::path(bake.string() + ".lifts");
}


std::optional<double> World::lift_stop(const Lift& lift, double y, int direction) {
    if (lift.levels.empty() || direction == 0) {
        return std::nullopt;
    }
    size_t at = 0;
    for (size_t i = 1; i < lift.levels.size(); ++i) {
        if (std::abs(lift.levels[i] - y) < std::abs(lift.levels[at] - y)) {
            at = i;
        }
    }
    if (direction > 0) {
        return at + 1 < lift.levels.size() ? std::optional<double>(lift.levels[at + 1]) : std::nullopt;
    }
    return at > 0 ? std::optional<double>(lift.levels[at - 1]) : std::nullopt;
}

Vec3 place_point(const Placement& placement, Vec3 v) { return transform(placement, v); }

Placement placement_from_galaxies(double x, double y, double z, double yaw_degrees) {
    // Mirroring X turns a left-handed yaw into its negative.
    return {{-x, y, z}, -yaw_degrees * std::numbers::pi / 180};
}

void World::add_building(const BuildingCollision& collision, const Placement& placement) {
    constexpr double inf = std::numeric_limits<double>::infinity();
    Building building{{}, {}, inf, -inf, inf, -inf};
    const auto grow = [&](Vec3 v) {
        building.min_x = std::min(building.min_x, v.x);
        building.max_x = std::max(building.max_x, v.x);
        building.min_z = std::min(building.min_z, v.z);
        building.max_z = std::max(building.max_z, v.z);
        top_ = std::max(top_, v.y);
    };
    for (const auto& source : collision.floors) {
        Floor floor{transform(placement, source.a), transform(placement, source.b), transform(placement, source.c),
                    0, 0, 0, 0};
        if (std::abs(cross_xz(floor.a, floor.b, floor.c)) < 1e-9) {
            continue;  // vertical or degenerate: nothing to stand on
        }
        floor.min_x = std::min({floor.a.x, floor.b.x, floor.c.x});
        floor.max_x = std::max({floor.a.x, floor.b.x, floor.c.x});
        floor.min_z = std::min({floor.a.z, floor.b.z, floor.c.z});
        floor.max_z = std::max({floor.a.z, floor.b.z, floor.c.z});
        grow(floor.a);
        grow(floor.b);
        grow(floor.c);
        building.floors.push_back(floor);
    }
    for (const auto& source : collision.walls) {
        Wall wall{transform(placement, source.a), transform(placement, source.b), 0, 0};
        wall.bottom = std::min(wall.a.y, wall.b.y);
        wall.top = std::max(wall.a.y, wall.b.y) + source.height;
        top_ = std::max(top_, wall.top);
        grow(wall.a);
        grow(wall.b);
        building.walls.push_back(wall);
    }
    buildings_.push_back(std::move(building));
}

bool World::make_solid(const MapCollision::Triangle& t, Solid& s) {
    const Vec3 n = cross(t.b - t.a, t.c - t.a);
    const double length = n.length();
    if (length < 1e-9 || t.blocks == 0) {
        return false;
    }
    s = Solid{t.a, t.b, t.c, n * (1 / length), 0, 0, 0, 0, 0, 0, t.blocks, false, false, t.part};
    s.min_x = std::min({t.a.x, t.b.x, t.c.x});
    s.max_x = std::max({t.a.x, t.b.x, t.c.x});
    s.min_y = std::min({t.a.y, t.b.y, t.c.y});
    s.max_y = std::max({t.a.y, t.b.y, t.c.y});
    s.min_z = std::min({t.a.z, t.b.z, t.c.z});
    s.max_z = std::max({t.a.z, t.b.z, t.c.z});
    // Props' triangles face outward (Battlefront's do): a gentle one
    // facing down is an underside, not ground to be lifted onto.
    s.floor = s.normal.y >= walkable_normal_y;
    s.ceiling = s.normal.y <= -walkable_normal_y;
    return true;
}

// Player structures standing: their solids filed in 16 m cells (a hash map:
// a planet holds hundreds of structures over 16 km), and which structures'
// boxes and clear circles reach each cell.
struct World::StructureLayer {
    static constexpr double cell = 16;  // meters
    std::vector<Solid> solids;
    std::vector<Lift> lifts;  // its structures' (StructureCollision::lifts)
    std::vector<StructureCollision> structures;  // boxes and clear circles (triangles dropped)
    std::unordered_map<int64_t, std::vector<uint32_t>> solid_cells, box_cells, clear_cells;
    // Doorways: solids of their own, each with its structure's id, met only
    // by a body they're locked to.
    std::vector<Solid> door_solids;
    std::vector<uint64_t> door_owner;
    std::unordered_map<int64_t, std::vector<uint32_t>> door_cells;
    template <class Visit>
    void visit_doors(double min_x, double max_x, double min_z, double max_z, std::span<const uint64_t> locked,
                     Visit&& visit) const {
        if (door_cells.empty() || locked.empty()) return;
        each_cell(min_x, max_x, min_z, max_z, [&](int64_t k) {
            if (const auto it = door_cells.find(k); it != door_cells.end()) {
                for (const uint32_t i : it->second) {
                    if (std::find(locked.begin(), locked.end(), door_owner[i]) != locked.end()) visit(door_solids[i]);
                }
            }
        });
    }
    double top = -std::numeric_limits<double>::infinity();

    static int64_t key(int x, int z) { return (int64_t(x) << 32) ^ int64_t(uint32_t(z)); }
    static int at(double v) { return int(std::floor(v / cell)); }
    template <class F>
    static void each_cell(double min_x, double max_x, double min_z, double max_z, F&& f) {
        for (int z = at(min_z); z <= at(max_z); ++z) {
            for (int x = at(min_x); x <= at(max_x); ++x) {
                f(key(x, z));
            }
        }
    }
    template <class Visit>
    void visit_box(double min_x, double max_x, double min_z, double max_z, Visit&& visit) const {
        if (solid_cells.empty()) return;
        each_cell(min_x, max_x, min_z, max_z, [&](int64_t k) {
            if (const auto it = solid_cells.find(k); it != solid_cells.end()) {
                for (const uint32_t i : it->second) visit(solids[i]);
            }
        });
    }
    // The cells the segment a..b's XZ shadow crosses.
    template <class Visit>
    void visit_along(Vec3 a, Vec3 b, Visit&& visit) const {
        if (solid_cells.empty()) return;
        const double fx = a.x / cell, fz = a.z / cell;
        const double dx = (b.x - a.x) / cell, dz = (b.z - a.z) / cell;
        int gx = int(std::floor(fx)), gz = int(std::floor(fz));
        const int end_x = int(std::floor(fx + dx)), end_z = int(std::floor(fz + dz));
        const int step_x = dx > 0 ? 1 : -1, step_z = dz > 0 ? 1 : -1;
        constexpr double never = std::numeric_limits<double>::infinity();
        const double delta_x = dx != 0 ? std::abs(1 / dx) : never, delta_z = dz != 0 ? std::abs(1 / dz) : never;
        double next_x = dx != 0 ? ((dx > 0 ? std::floor(fx) + 1 - fx : fx - std::floor(fx)) * delta_x) : never;
        double next_z = dz != 0 ? ((dz > 0 ? std::floor(fz) + 1 - fz : fz - std::floor(fz)) * delta_z) : never;
        const int steps = std::abs(end_x - gx) + std::abs(end_z - gz);
        for (int i = 0; i <= steps; ++i) {
            if (const auto it = solid_cells.find(key(gx, gz)); it != solid_cells.end()) {
                for (const uint32_t index : it->second) visit(solids[index]);
            }
            if (next_x < next_z) {
                gx += step_x;
                next_x += delta_x;
            } else {
                gz += step_z;
                next_z += delta_z;
            }
        }
    }
    bool clears(double x, double z) const {
        if (clear_cells.empty()) return false;
        const auto it = clear_cells.find(key(at(x), at(z)));
        if (it == clear_cells.end()) return false;
        for (const uint32_t i : it->second) {
            const StructureCollision& s = structures[i];
            if (std::hypot(x - s.clear_x, z - s.clear_z) <= s.clear_radius) return true;
        }
        return false;
    }
    bool near(Vec3 p, double radius) const {
        if (box_cells.empty()) return false;
        bool hit = false;
        each_cell(p.x - radius, p.x + radius, p.z - radius, p.z + radius, [&](int64_t k) {
            if (hit) return;
            const auto it = box_cells.find(k);
            if (it == box_cells.end()) return;
            for (const uint32_t i : it->second) {
                const StructureCollision& s = structures[i];
                const double dx = p.x < s.min_x ? s.min_x - p.x : (p.x > s.max_x ? p.x - s.max_x : 0.0);
                const double dz = p.z < s.min_z ? s.min_z - p.z : (p.z > s.max_z ? p.z - s.max_z : 0.0);
                if (dx * dx + dz * dz <= radius * radius) {
                    hit = true;
                    return;
                }
            }
        });
        return hit;
    }
};

const Lift* World::lift_at(Vec3 feet) const {
    const auto in = [&](const Lift& lift) {
        return !lift.levels.empty() && feet.x >= lift.min_x && feet.x <= lift.max_x && feet.z >= lift.min_z &&
               feet.z <= lift.max_z && feet.y >= lift.levels.front() - 1.0 && feet.y <= lift.levels.back() + 2.0;
    };
    for (const Lift& lift : lifts_) {
        if (in(lift)) return &lift;
    }
    // A structure's (a city ship's decks); its layer outlives a query (set_structures).
    if (const StructureLayer* layer = structures_.load(std::memory_order_acquire)) {
        for (const Lift& lift : layer->lifts) {
            if (in(lift)) return &lift;
        }
    }
    return nullptr;
}

World::~World() = default;

void World::set_structures(std::vector<StructureCollision> structures) const {
    auto layer = std::make_shared<StructureLayer>();
    for (StructureCollision& sc : structures) {
        const uint32_t index = uint32_t(layer->structures.size());
        for (const MapCollision::Triangle& t : sc.triangles) {
            Solid solid;
            if (!make_solid(t, solid)) continue;
            const uint32_t si = uint32_t(layer->solids.size());
            layer->top = std::max(layer->top, solid.max_y);
            layer->solids.push_back(solid);
            StructureLayer::each_cell(solid.min_x, solid.max_x, solid.min_z, solid.max_z,
                                      [&](int64_t k) { layer->solid_cells[k].push_back(si); });
        }
        for (const MapCollision::Triangle& t : sc.doors) {
            Solid solid;
            if (!make_solid(t, solid)) continue;
            const uint32_t di = uint32_t(layer->door_solids.size());
            layer->door_solids.push_back(solid);
            layer->door_owner.push_back(sc.id);
            StructureLayer::each_cell(solid.min_x, solid.max_x, solid.min_z, solid.max_z,
                                      [&](int64_t k) { layer->door_cells[k].push_back(di); });
        }
        sc.doors.clear();
        sc.doors.shrink_to_fit();
        layer->lifts.insert(layer->lifts.end(), sc.lifts.begin(), sc.lifts.end());
        sc.lifts.clear();
        StructureLayer::each_cell(sc.min_x, sc.max_x, sc.min_z, sc.max_z,
                                  [&](int64_t k) { layer->box_cells[k].push_back(index); });
        if (sc.clear_radius > 0) {
            StructureLayer::each_cell(sc.clear_x - sc.clear_radius, sc.clear_x + sc.clear_radius,
                                      sc.clear_z - sc.clear_radius, sc.clear_z + sc.clear_radius,
                                      [&](int64_t k) { layer->clear_cells[k].push_back(index); });
        }
        sc.triangles.clear();
        sc.triangles.shrink_to_fit();
        layer->structures.push_back(std::move(sc));
    }
    const double now =
        std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    std::lock_guard lock(structures_mutex_);
    // Sets replaced more than a few seconds ago: no query is still in them.
    std::erase_if(structures_retired_, [&](const auto& r) { return now - r.first > 5.0; });
    if (structures_owned_) structures_retired_.emplace_back(now, std::move(structures_owned_));
    structures_owned_ = layer->structures.empty() ? nullptr : std::shared_ptr<const StructureLayer>(layer);
    structures_.store(structures_owned_.get(), std::memory_order_release);
}

StructureCollision gate_doorway(Vec3 from, Vec3 to, double height, Vec3 outside, uint64_t id) {
    StructureCollision out;
    out.id = id;
    const Vec3 up{0, height, 0};
    Vec3 a = from, b = to, c = to + up, d = from + up;
    // Facing `outside`: the normal of (a, b, c) is ((b - a) x (c - a)).
    const Vec3 u = b - a, v = c - a;
    const double nx = u.y * v.z - u.z * v.y, nz = u.x * v.y - u.y * v.x;
    const Vec3 mid = (from + to) * 0.5;
    if (nx * (outside.x - mid.x) + nz * (outside.z - mid.z) < 0) {
        std::swap(a, b);
        std::swap(c, d);
    }
    out.doors.push_back({a, b, c, blocks_characters, 0});
    out.doors.push_back({a, c, d, blocks_characters, 0});
    out.min_x = std::min(from.x, to.x), out.max_x = std::max(from.x, to.x);
    out.min_z = std::min(from.z, to.z), out.max_z = std::max(from.z, to.z);
    return out;
}

void World::set_gates(std::vector<StructureCollision> gates) const {
    auto layer = std::make_shared<StructureLayer>();
    for (const StructureCollision& gate : gates) {
        for (const MapCollision::Triangle& t : gate.doors) {
            Solid solid;
            if (!make_solid(t, solid)) continue;
            const uint32_t di = uint32_t(layer->door_solids.size());
            layer->door_solids.push_back(solid);
            layer->door_owner.push_back(gate.id);
            StructureLayer::each_cell(solid.min_x, solid.max_x, solid.min_z, solid.max_z,
                                      [&](int64_t k) { layer->door_cells[k].push_back(di); });
        }
    }
    std::lock_guard lock(structures_mutex_);
    const StructureLayer* now = layer->door_solids.empty() ? nullptr : layer.get();
    if (now != nullptr) gates_kept_.push_back(std::move(layer));
    gates_.store(now, std::memory_order_release);
}

void World::set_battle_collision(const std::vector<MapCollision::Triangle>& triangles) const {
    auto layer = std::make_shared<StructureLayer>();
    for (const MapCollision::Triangle& t : triangles) {
        Solid solid;
        if (!make_solid(t, solid)) continue;
        const uint32_t si = uint32_t(layer->solids.size());
        layer->top = std::max(layer->top, solid.max_y);
        layer->solids.push_back(solid);
        StructureLayer::each_cell(solid.min_x, solid.max_x, solid.min_z, solid.max_z,
                                  [&](int64_t k) { layer->solid_cells[k].push_back(si); });
    }
    const double now =
        std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    std::lock_guard lock(structures_mutex_);
    std::erase_if(battle_retired_, [&](const auto& r) { return now - r.first > 5.0; });
    if (battle_owned_) battle_retired_.emplace_back(now, std::move(battle_owned_));
    battle_owned_ = layer->solids.empty() ? nullptr : std::shared_ptr<const StructureLayer>(layer);
    battle_.store(battle_owned_.get(), std::memory_order_release);
}

size_t World::battle_collision_count() const {
    const StructureLayer* layer = battle_.load(std::memory_order_acquire);
    return layer != nullptr ? layer->solids.size() : 0;
}

size_t World::structure_count() const {
    const StructureLayer* layer = structures_.load(std::memory_order_acquire);
    return layer != nullptr ? layer->structures.size() : 0;
}

double World::top() const {
    const StructureLayer* layer = structures_.load(std::memory_order_acquire);
    const StructureLayer* battle = battle_.load(std::memory_order_acquire);
    double top = layer != nullptr ? std::max(top_, layer->top) : top_;
    return battle != nullptr ? std::max(top, battle->top) : top;
}

void World::add_map_collision(const MapCollision& collision) {
    for (const auto& t : collision.triangles) {
        Solid s;
        if (!make_solid(t, s)) {
            continue;  // degenerate, or stops nothing
        }
        top_ = std::max(top_, s.max_y);
        solids_.push_back(s);
    }
    // Rebuild the grid over every solid.
    grid_start_.clear();
    grid_items_.clear();
    if (solids_.empty()) {
        grid_w_ = grid_h_ = 0;
        return;
    }
    double min_x = solids_[0].min_x, max_x = solids_[0].max_x;
    double min_z = solids_[0].min_z, max_z = solids_[0].max_z;
    for (const Solid& s : solids_) {
        min_x = std::min(min_x, s.min_x);
        max_x = std::max(max_x, s.max_x);
        min_z = std::min(min_z, s.min_z);
        max_z = std::max(max_z, s.max_z);
    }
    grid_x0_ = min_x;
    grid_z0_ = min_z;
    grid_w_ = int((max_x - min_x) / grid_cell_) + 1;
    grid_h_ = int((max_z - min_z) / grid_cell_) + 1;
    // Count each cell's solids, then file them (in solid order, as before).
    const size_t cells = size_t(grid_w_) * size_t(grid_h_);
    grid_start_.assign(cells + 1, 0);
    const auto each_cell = [&](const Solid& s, auto&& f) {
        const int x0 = int((s.min_x - grid_x0_) / grid_cell_), x1 = int((s.max_x - grid_x0_) / grid_cell_);
        const int z0 = int((s.min_z - grid_z0_) / grid_cell_), z1 = int((s.max_z - grid_z0_) / grid_cell_);
        for (int gz = z0; gz <= z1; ++gz) {
            for (int gx = x0; gx <= x1; ++gx) {
                f(size_t(gz) * size_t(grid_w_) + size_t(gx));
            }
        }
    };
    for (const Solid& s : solids_) {
        each_cell(s, [&](size_t c) { ++grid_start_[c + 1]; });
    }
    for (size_t c = 0; c < cells; ++c) {
        grid_start_[c + 1] += grid_start_[c];
    }
    grid_items_.resize(grid_start_[cells]);
    std::vector<uint32_t> fill(grid_start_.begin(), grid_start_.end() - 1);
    for (uint32_t i = 0; i < solids_.size(); ++i) {
        each_cell(solids_[i], [&](size_t c) { grid_items_[fill[c]++] = i; });
    }
}

void World::set_destroyed(size_t index, bool destroyed) const {
    if (index < destroyed_.size()) {
        destroyed_[index].store(destroyed ? 1 : 0, std::memory_order_relaxed);
    }
}

size_t World::add_map_collision_of(const std::filesystem::path& bake) {
    if (const std::filesystem::path lifts = lifts_path(bake); std::filesystem::exists(lifts)) {
        for (const Lift& lift : load_lifts(lifts)) {
            add_lift(lift);
        }
    }
    if (const std::filesystem::path trees = flora_trunks_path(bake); std::filesystem::exists(trees)) {
        set_flora(std::make_shared<const FloraTrunks>(load_flora_trunks(trees)));
    }
    const std::filesystem::path path = map_collision_path(bake);
    if (!std::filesystem::exists(path)) {
        return 0;
    }
    const MapCollision collision = load_map_collision(path);
    add_map_collision(collision);
    return collision.triangles.size();
}

void World::set_flora(std::shared_ptr<const FloraTrunks> flora) {
    flora_widest_ = 0;
    if (flora) {
        for (const FloraTrunks::Instance& in : flora->instances) {
            if (in.model < flora->models.size()) {
                flora_widest_ = std::max(flora_widest_, flora->models[in.model].radius * FloraTrunks::scale_of(in));
            }
        }
    }
    flora_ = std::move(flora);
}

template <class Visit>
void World::for_trunks(double min_x, double max_x, double min_z, double max_z, Visit&& visit) const {
    if (!flora_) {
        return;
    }
    const FloraTrunks& f = *flora_;
    const StructureLayer* layer = structures_.load(std::memory_order_acquire);
    // (In Galaxies x, which is the game's mirrored; as far again as the
    // widest trunk each way, for trunks standing near a cell's edge.)
    const double widest = flora_widest_;
    const int i0 = std::max(0, int(std::floor((-max_x - widest) / f.cell)) - f.cell_x0);
    const int i1 = std::min(f.cells_w - 1, int(std::floor((-min_x + widest) / f.cell)) - f.cell_x0);
    const int j0 = std::max(0, int(std::floor((min_z - widest) / f.cell)) - f.cell_z0);
    const int j1 = std::min(f.cells_h - 1, int(std::floor((max_z + widest) / f.cell)) - f.cell_z0);
    for (int j = j0; j <= j1; ++j) {
        for (int i = i0; i <= i1; ++i) {
            const size_t c = size_t(j) * size_t(f.cells_w) + size_t(i);
            for (uint32_t k = f.offsets[c]; k < f.offsets[c + 1]; ++k) {
                const FloraTrunks::Instance& in = f.instances[k];
                const FloraTrunks::Model& model = f.models[in.model];
                if (model.radius <= 0) {
                    continue;
                }
                const double scale = FloraTrunks::scale_of(in);
                const double r = model.radius * scale;
                const double x = -f.x_of(i, in), z = f.z_of(j, in);
                if (x + r < min_x || x - r > max_x || z + r < min_z || z - r > max_z) {
                    continue;
                }
                if (layer != nullptr && layer->clears(x, z)) {
                    continue;  // a player structure's ground
                }
                visit(Trunk{x, z, r, model.height * scale});
            }
        }
    }
}

template <class Visit>
void World::for_solids(double min_x, double max_x, double min_z, double max_z, Visit&& visit) const {
    if (const StructureLayer* layer = structures_.load(std::memory_order_acquire)) {
        layer->visit_box(min_x, max_x, min_z, max_z, visit);
    }
    if (const StructureLayer* battle = battle_.load(std::memory_order_acquire)) {
        // (A city battle's ships' parts: there while they stand, their wrecks after.)
        battle->visit_box(min_x, max_x, min_z, max_z, [&](const Solid& s) {
            if (present(s)) visit(s);
        });
    }
    if (grid_start_.empty()) {
        return;
    }
    const int x0 = std::max(0, int(std::floor((min_x - grid_x0_) / grid_cell_)));
    const int x1 = std::min(grid_w_ - 1, int(std::floor((max_x - grid_x0_) / grid_cell_)));
    const int z0 = std::max(0, int(std::floor((min_z - grid_z0_) / grid_cell_)));
    const int z1 = std::min(grid_h_ - 1, int(std::floor((max_z - grid_z0_) / grid_cell_)));
    for (int gz = z0; gz <= z1; ++gz) {
        for (int gx = x0; gx <= x1; ++gx) {
            for (const uint32_t i : grid_cell(gx, gz)) {
                if (present(solids_[i])) {
                    visit(solids_[i]);
                }
            }
        }
    }
}

template <class Visit>
void World::for_solids_along(Vec3 a, Vec3 b, Visit&& visit) const {
    if (const StructureLayer* layer = structures_.load(std::memory_order_acquire)) {
        layer->visit_along(a, b, visit);
    }
    if (const StructureLayer* battle = battle_.load(std::memory_order_acquire)) {
        battle->visit_along(a, b, [&](const Solid& s) {
            if (present(s)) visit(s);
        });
    }
    if (grid_start_.empty()) {
        return;
    }
    // Walk the cells the segment's XZ shadow crosses (Amanatides-Woo).
    const double fx = (a.x - grid_x0_) / grid_cell_, fz = (a.z - grid_z0_) / grid_cell_;
    const double dx = (b.x - a.x) / grid_cell_, dz = (b.z - a.z) / grid_cell_;
    int gx = int(std::floor(fx)), gz = int(std::floor(fz));
    const int end_x = int(std::floor(fx + dx)), end_z = int(std::floor(fz + dz));
    const int step_x = dx > 0 ? 1 : -1, step_z = dz > 0 ? 1 : -1;
    constexpr double never = std::numeric_limits<double>::infinity();
    const double delta_x = dx != 0 ? std::abs(1 / dx) : never, delta_z = dz != 0 ? std::abs(1 / dz) : never;
    double next_x = dx != 0 ? ((dx > 0 ? std::floor(fx) + 1 - fx : fx - std::floor(fx)) * delta_x) : never;
    double next_z = dz != 0 ? ((dz > 0 ? std::floor(fz) + 1 - fz : fz - std::floor(fz)) * delta_z) : never;
    const int steps = std::abs(end_x - gx) + std::abs(end_z - gz);
    for (int i = 0; i <= steps; ++i) {
        if (gx >= 0 && gx < grid_w_ && gz >= 0 && gz < grid_h_) {
            for (const uint32_t index : grid_cell(gx, gz)) {
                if (present(solids_[index])) {
                    visit(solids_[index]);
                }
            }
        }
        if (next_x < next_z) {
            gx += step_x;
            next_x += delta_x;
        } else {
            gz += step_z;
            next_z += delta_z;
        }
    }
}

std::optional<double> World::swim_floor_at(double x, double z, double y) const {
    if (const std::optional<double> surface = terrain_.water_at(x, z)) {
        const double floor = *surface - swim_depth;
        const double bed = terrain_.height_at(x, z);
        if (bed < floor && !terrain_.cut_at(x, z) && y >= bed - under_bed) {
            return floor;
        }
    }
    return std::nullopt;
}

double World::view_floor_at(double x, double z, double below) const {
    const double ground = ground_at(x, z, below, 0).height;
    double floor = ground > void_height / 2 ? ground : terrain_.height_at(x, z);
    if (const std::optional<double> surface = terrain_.water_at(x, z)) {
        if (!terrain_.cut_at(x, z) && below >= terrain_.height_at(x, z) - under_bed) {
            floor = std::max(floor, *surface);
        }
    }
    return floor;
}

World::Ground World::ground_at(double x, double z, double y, double step_up, bool lids_hold) const {
    const double reach = y + step_up;
    Ground best;
    bool found = false;
    const double terrain = terrain_.height_at(x, z);
    const bool cut = terrain_.cut_at(x, z);
    // A lid (TerrainHoles::lid_cell): the terrain, from above only.
    const bool lid = !cut && terrain_.lid_at(x, z);
    if (terrain <= reach && !cut && (!lid || lids_hold)) {
        best = {terrain, terrain_.normal_at(x, z), false};
        found = true;
    }
    // Deep water: its swim floor over the terrain. Under it, anyone floats
    // up to it (from the bed, or falling in from a height), but not from
    // deep under the bed (a cave beneath the lake).
    const std::optional<double> swim = swim_floor_at(x, z, reach);
    if (swim) {
        best = {*swim, {0, 1, 0}, false, true};
        found = true;
    }
    const Vec3 p{x, 0, z};
    for (const Building& building : buildings_) {
        if (x < building.min_x || x > building.max_x || z < building.min_z || z > building.max_z) {
            continue;
        }
        for (const Floor& f : building.floors) {
            if (x < f.min_x || x > f.max_x || z < f.min_z || z > f.max_z) {
                continue;
            }
            // Barycentric weights in XZ; inside when all share the triangle's sign.
            const double area = cross_xz(f.a, f.b, f.c);
            const double wa = cross_xz(f.b, f.c, p) / area;
            const double wb = cross_xz(f.c, f.a, p) / area;
            const double wc = 1 - wa - wb;
            constexpr double edge = -1e-9;  // shared edges count for both triangles
            if (wa < edge || wb < edge || wc < edge) {
                continue;
            }
            const double height = wa * f.a.y + wb * f.b.y + wc * f.c.y;
            if (height <= reach && (!found || height > best.height)) {
                best = {height, {0, 1, 0}, true};
                found = true;
            }
        }
    }
    // Gentle map triangles under the point.
    for_solids(x, x, z, z, [&](const Solid& s) {
        if (!s.floor || !(s.blocks & blocks_characters) || x < s.min_x || x > s.max_x || z < s.min_z ||
            z > s.max_z || s.min_y > reach) {
            return;
        }
        const double area = cross_xz(s.a, s.b, s.c);
        if (std::abs(area) < 1e-12) {
            return;
        }
        const double wa = cross_xz(s.b, s.c, p) / area;
        const double wb = cross_xz(s.c, s.a, p) / area;
        const double wc = 1 - wa - wb;
        constexpr double edge = -1e-9;
        if (wa < edge || wb < edge || wc < edge) {
            return;
        }
        const double height = wa * s.a.y + wb * s.b.y + wc * s.c.y;
        if (height <= reach && (!found || height > best.height)) {
            best = {height, s.normal, true};
            found = true;
        }
    });
    // A building's hole met at the terrain's own level (feet within a step
    // under it, or over it), with no floor under it but a lower level's,
    // more than `lower_level` down: the ground there holds, as if uncut. A
    // basement reaches out past the rooms over it (Tatooine's medium house:
    // its cellar, 10 m down, a meter wider than the house), and its hole
    // with it, so anyone walking, riding or falling by the house's outside
    // wall dropped through that strip into the cellar's edge and drifted on
    // out under the terrain, falling for good. Ramps and stairs down into a
    // sunken room go a little at a time, so their floor is always found
    // first; inside, a room's walls keep anyone off its drops.
    constexpr double lower_level = 2;
    if (cut && terrain <= reach && (!found || best.height < terrain - lower_level) && terrain_.hole_at(x, z)) {
        best = {terrain, terrain_.normal_at(x, z), false};
        found = true;
    }
    if (!found) {
        // A little under the terrain: back up onto it. Deep under it (in a
        // cave or a bunker, over a seam in its floor) or through a hole in
        // it with nothing below: falling.
        // A building's hole with no floor under it (beside a Naboo guild
        // hall, under its raised foyer, where the hole over its rooms is
        // wider than their floors): the ground there still holds, as if
        // uncut. A Battlefront cut (a bunker's door) has a room under it.
        // A lid is open from below to a body off a floor: it isn't pushed
        // up onto it. (Asked without a body's past, it's the ground.)
        constexpr double resurface = 2;
        const bool open_below = (cut && !terrain_.hole_at(x, z)) || (lid && !lids_hold);
        best = open_below || terrain - y > resurface ? Ground{void_height, {0, 1, 0}, false}
                                                     : Ground{terrain, terrain_.normal_at(x, z), false};
    }
    return best;
}

World::Ground World::support_at(double x, double z, double y, double step_up, double seam, bool lids_hold) const {
    const Ground middle = ground_at(x, z, y, step_up, lids_hold);
    if (middle.height >= y - step_up) {
        return middle;  // standing (or nearly): no seam to look over
    }
    // Over a hole or a drop: the floor both sides of it, across any of four
    // ways, a step or more over what's under the middle. The higher side
    // may be more than a step up (a seam where a ramp meets a walkway, on
    // Utapau, the walkway a little over the ramp's top), the lower not.
    Ground best = middle;
    for (int k = 0; k < 4; ++k) {
        const double angle = k * std::numbers::pi / 4;
        const double dx = std::cos(angle) * seam, dz = std::sin(angle) * seam;
        const Ground one = ground_at(x + dx, z + dz, y + step_up, step_up, lids_hold);
        const Ground other = ground_at(x - dx, z - dz, y + step_up, step_up, lids_hold);
        const Ground& lower = one.height < other.height ? one : other;
        if (lower.height <= y + step_up && lower.height > best.height + step_up) {
            best = lower;
        }
    }
    return best;
}

bool World::under_ground(double x, double z, const Ground& ground) const {
    // A building's hole (TerrainHoles) with nothing under it is the earth
    // too: only a Battlefront cut opens on a way down off its map.
    return ground.height <= void_height && (!terrain_.cut_at(x, z) || terrain_.hole_at(x, z));
}

bool World::fallen_out(Vec3 feet, double depth) const {
    if (feet.y > terrain_.height_at(feet.x, feet.z) - depth) return false;  // (cheap: nearly always)
    // Down a Battlefront terrain cut with nothing under it: off the map as
    // Battlefront II had it, where its death regions and depth see to them.
    if (terrain_.cut_at(feet.x, feet.z) && !terrain_.hole_at(feet.x, feet.z)) return false;
    return ground_at(feet.x, feet.z, feet.y, 0).height <= void_height;
}

std::optional<World::Ground> World::terrain_rise(Vec3 from, double x, double z, double reach, bool lids_hold) const {
    const double rise = terrain_.height_at(x, z);
    if (rise <= reach || terrain_.cut_at(x, z) || from.y < terrain_.height_at(from.x, from.z) - 0.05 ||
        (!lids_hold && terrain_.lid_at(x, z))) {
        return std::nullopt;
    }
    return Ground{rise, terrain_.normal_at(x, z), false};
}

std::optional<World::RayHit> World::raycast_hit(Vec3 a, Vec3 b, uint8_t blocks) const {
    return cast(a, b, blocks, false);
}

std::optional<World::RayHit> World::battle_hit(Vec3 a, Vec3 b, uint8_t blocks) const {
    const StructureLayer* battle = battle_.load(std::memory_order_acquire);
    if (battle == nullptr) return std::nullopt;
    std::optional<RayHit> best;
    const Vec3 d = b - a;
    battle->visit_along(a, b, [&](const Solid& s) {
        if (!(s.blocks & blocks) || !present(s)) return;
        const auto t = segment_triangle(a, d, s.a, s.b, s.c);
        if (!t || *t < 0 || *t > 1 || (best && *t >= best->t)) return;
        Vec3 normal = s.normal;
        const double len = normal.length();
        normal = len > 1e-9 ? normal * (1.0 / len) : Vec3{0, 1, 0};
        if (dot(normal, d) > 0) normal = normal * -1.0;
        best = RayHit{*t, normal, s.part > 0 && s.part < moved_part ? s.part - 1 : -1};
    });
    return best;
}

std::optional<double> World::raycast(Vec3 a, Vec3 b) const {
    if (const auto hit = cast(a, b, blocks_shots, false)) {
        return hit->t;
    }
    return std::nullopt;
}

bool World::walk_blocked(Vec3 a, Vec3 b) const { return cast(a, b, blocks_characters, true).has_value(); }

bool World::inside_solid(Vec3 point, double reach) const {
    // Up first (cheap: in the open nothing's over it), then level all around.
    for (int k = -1; k < 8; ++k) {
        const double angle = k * std::numbers::pi / 4;
        const Vec3 d = k < 0 ? Vec3{0, reach, 0} : Vec3{reach * std::cos(angle), 0, reach * std::sin(angle)};
        double nearest = 2;
        bool behind = false;
        for_solids_along(point, point + d, [&](const Solid& s) {
            if (!(s.blocks & blocks_characters)) {
                return;
            }
            if (const auto t = segment_triangle(point, d, s.a, s.b, s.c); t && *t >= 0 && *t <= 1 && *t < nearest) {
                nearest = *t;
                behind = s.normal.dot(d) > 0;
            }
        });
        if (nearest > 1 || !behind) {
            return false;
        }
    }
    return true;
}

bool World::floor_between(double x, double z, double low, double high) const {
    const Vec3 p{x, 0, z};
    bool found = false;
    for_solids(x, x, z, z, [&](const Solid& s) {
        if (found || !s.floor || !(s.blocks & blocks_characters) || x < s.min_x || x > s.max_x || z < s.min_z ||
            z > s.max_z || s.min_y > high) {
            return;
        }
        const double area = cross_xz(s.a, s.b, s.c);
        if (std::abs(area) < 1e-12) {
            return;
        }
        const double wa = cross_xz(s.b, s.c, p) / area;
        const double wb = cross_xz(s.c, s.a, p) / area;
        const double wc = 1 - wa - wb;
        if (wa < 0 || wb < 0 || wc < 0) {
            return;
        }
        const double height = wa * s.a.y + wb * s.b.y + wc * s.c.y;
        found = height > low && height <= high;
    });
    return found;
}

std::optional<World::RayHit> World::cast(Vec3 a, Vec3 b, uint8_t blocks, bool front_only) const {
    std::optional<RayHit> best;
    const Vec3 d = b - a;
    const auto consider = [&](double t, Vec3 normal, int destructible = -1) {
        if (t >= 0 && t <= 1 && (!best || t < best->t)) {
            const double len = normal.length();
            if (len > 1e-9) {
                normal = normal * (1.0 / len);
            } else {
                normal = {0, 1, 0};
            }
            if (dot(normal, d) > 0) {
                normal = normal * -1.0;
            }
            best = RayHit{t, normal, destructible};
        }
    };

    // Terrain: march in steps of at most a meter, then bisect the crossing.
    // A point is over the ground, under it, or in a cut's hollow (cut away,
    // under where the ground would be: a bunker's room). Only over to under
    // goes through the ground. Hollow to under goes sideways beneath it, as
    // from a bunker in a cut on into the tunnel past it under the hill:
    // there the building's own walls stop whoever and whatever.
    // Under a lid (TerrainHoles::lid_cell) is `lid`: the ground going down
    // into it from over it, open any other way (up out of it from a cave's
    // floor under it, sideways into it from the room round it).
    enum class Side { over, under, hollow, lid };
    const auto side = [&](double t) {
        const Vec3 p = a + d * t;
        if (p.y >= terrain_.height_at(p.x, p.z)) {
            return Side::over;
        }
        if (terrain_.cut_at(p.x, p.z)) return Side::hollow;
        return terrain_.lid_at(p.x, p.z) ? Side::lid : Side::under;
    };
    // A shot or a sight line (not a walk: front_only) also meets the ground
    // going the other way, under to over: up out of it from below, as from a
    // cave's room deep under a hillside, whose drawn rock stops nothing (a
    // player, 2026-12-28, in the sand splitters' cave: "im getting shot
    // through the walls of the cave when i cant see enemys"). Out of a room
    // by its way out, it goes through the hollow over the room's floor
    // first, and nothing stops it there. Starting only a little under the
    // ground with the open air behind it (a muzzle pushed into the slope a
    // shooter stands against), it skips the terrain as before.
    const auto under = [&](double t) { return side(t) == Side::under; };
    Side prev = side(0);
    bool buried = false;
    if (prev == Side::under && !front_only) {
        const double length = d.length();
        const Vec3 back = length > 1e-9 ? a - d * (buried_behind / length) : a;
        buried = terrain_.height_at(a.x, a.z) - a.y > buried_depth || back.y < terrain_.height_at(back.x, back.z);
    }
    if (prev != Side::under || buried) {
        const int steps = std::max(1, int(std::ceil(d.length())));
        for (int i = 1; i <= steps; ++i) {
            const double t = double(i) / steps;
            const Side now = side(t);
            const bool into_lid = now == Side::lid && prev == Side::over;
            const bool down = (now == Side::under && prev == Side::over) || into_lid;
            const bool up = !front_only && now == Side::over && prev == Side::under;
            if (down || up) {
                double lo = double(i - 1) / steps, hi = t;
                for (int k = 0; k < 12; ++k) {
                    const double mid = (lo + hi) / 2;
                    ((into_lid ? side(mid) != Side::over : down ? under(mid) : side(mid) == Side::over) ? hi : lo) = mid;
                }
                // Through a hollow between the two (a step over a cut's
                // edge): sideways in under the ground, not through it.
                if (side(lo) != Side::hollow) {
                    const Vec3 at = a + d * hi;
                    consider(hi, terrain_.normal_at(at.x, at.z));
                    break;
                }
            }
            prev = now;
        }
    }

    for_solids_along(a, b, [&](const Solid& s) {
        if ((s.blocks & blocks) && (!front_only || s.normal.dot(d) < 0)) {
            if (const auto t = segment_triangle(a, d, s.a, s.b, s.c)) {
                consider(*t, s.normal, s.part > 0 && s.part < moved_part ? s.part - 1 : -1);
            }
        }
    });

    const double min_x = std::min(a.x, b.x), max_x = std::max(a.x, b.x);
    const double min_z = std::min(a.z, b.z), max_z = std::max(a.z, b.z);
    // Trees and rocks: where it first meets a trunk's circle, at a height
    // the trunk stands to. (Not one it starts inside of: it gets out.)
    const double flat2 = d.x * d.x + d.z * d.z;
    if (flat2 > 1e-12) {
        for_trunks(min_x, max_x, min_z, max_z, [&](const Trunk& tr) {
            const double fx = a.x - tr.x, fz = a.z - tr.z;
            const double c = fx * fx + fz * fz - tr.radius * tr.radius;
            if (c <= 0) {
                return;
            }
            const double half_b = fx * d.x + fz * d.z;
            const double disc = half_b * half_b - flat2 * c;
            if (half_b >= 0 || disc < 0) {
                return;
            }
            const double t = (-half_b - std::sqrt(disc)) / flat2;
            if (t < 0 || t > 1 || (best && t >= best->t)) {
                return;
            }
            const auto [bottom, top] = trunk_span(tr);
            const double y = a.y + d.y * t;
            if (y >= bottom && y <= top) {
                consider(t, {a.x + d.x * t - tr.x, 0, a.z + d.z * t - tr.z});
            }
        });
    }
    for (const Building& building : buildings_) {
        if (max_x < building.min_x || min_x > building.max_x || max_z < building.min_z || min_z > building.max_z) {
            continue;
        }
        // Floors (Moller-Trumbore, both sides).
        for (const Floor& f : building.floors) {
            const Vec3 e1 = f.b - f.a, e2 = f.c - f.a;
            const Vec3 p{d.y * e2.z - d.z * e2.y, d.z * e2.x - d.x * e2.z, d.x * e2.y - d.y * e2.x};
            const double det = e1.x * p.x + e1.y * p.y + e1.z * p.z;
            if (std::abs(det) < 1e-12) {
                continue;
            }
            const Vec3 s = a - f.a;
            const double u = (s.x * p.x + s.y * p.y + s.z * p.z) / det;
            if (u < 0 || u > 1) {
                continue;
            }
            const Vec3 q{s.y * e1.z - s.z * e1.y, s.z * e1.x - s.x * e1.z, s.x * e1.y - s.y * e1.x};
            const double v = (d.x * q.x + d.y * q.y + d.z * q.z) / det;
            if (v < 0 || u + v > 1) {
                continue;
            }
            consider((e2.x * q.x + e2.y * q.y + e2.z * q.z) / det, cross(e1, e2));
        }
        // Walls: vertical quads above their floor edge.
        for (const Wall& w : building.walls) {
            const double ex = w.b.x - w.a.x, ez = w.b.z - w.a.z;
            const double denom = d.x * ez - d.z * ex;
            if (std::abs(denom) < 1e-12) {
                continue;
            }
            const double t = ((w.a.x - a.x) * ez - (w.a.z - a.z) * ex) / denom;
            const double u = ((w.a.x - a.x) * d.z - (w.a.z - a.z) * d.x) / denom;
            if (t < 0 || t > 1 || u < 0 || u > 1) {
                continue;
            }
            const double y = a.y + d.y * t;
            const double floor = w.a.y + (w.b.y - w.a.y) * u;
            if (y >= floor && y <= floor + (w.top - std::max(w.a.y, w.b.y))) {
                consider(t, {-ez, 0, ex});
            }
        }
    }
    return best;
}

Vec3 World::resolve_walls(Vec3 from, Vec3 position, double radius, double height, double step_up, Vec3& velocity,
                          uint8_t blocks, std::span<const uint64_t> locked) const {
    // A move longer than the body's radius could carry its middle past a
    // wall's thin face in one go, and the face then pushes it on out the far
    // side (a grenade's throw on top of a sprint went through Tantive IV's
    // hull, bug report 75). So in steps shorter than that, each pushed out
    // from where the last one settled: a body can't get past a face it was
    // settled clear of. (A soldier's run is one step, a sprint two.)
    const double dx = position.x - from.x, dz = position.z - from.z;
    const double longest = std::max(radius * 0.9, 0.05);
    const int steps = int(std::min(64.0, std::ceil(std::hypot(dx, dz) / longest)));
    if (steps <= 1) {
        return push_out(from, position, radius, height, step_up, velocity, true, blocks, locked);
    }
    Vec3 at = from;
    for (int i = 1; i <= steps; ++i) {
        const double t = double(i) / steps;
        const Vec3 next{at.x + dx / steps, from.y + (position.y - from.y) * t, at.z + dz / steps};
        at = push_out(at, next, radius, height, step_up, velocity, true, blocks, locked);
    }
    return at;
}

bool World::overlaps_walls(Vec3 feet, double radius, double height, double step_up) const {
    Vec3 velocity;
    const Vec3 pushed = push_out(feet, feet, radius, height, step_up, velocity, false);
    return std::abs(pushed.x - feet.x) + std::abs(pushed.z - feet.z) >= 1e-9;
}

Vec3 World::push_out(Vec3 from, Vec3 position, double radius, double height, double step_up, Vec3& velocity,
                     bool let_out, uint8_t blocks, std::span<const uint64_t> locked) const {
    // A few passes settle corners where two walls push at once.
    for (int pass = 0; pass < 3; ++pass) {
        bool moved = false;
        for (const Building& building : buildings_) {
            if (position.x < building.min_x - radius || position.x > building.max_x + radius ||
                position.z < building.min_z - radius || position.z > building.max_z + radius) {
                continue;
            }
            for (const Wall& wall : building.walls) {
                // Walls a character can step over, or walks under, don't block.
                if (position.y + height <= wall.bottom + step_up || position.y >= wall.top) {
                    continue;
                }
                const double ex = wall.b.x - wall.a.x;
                const double ez = wall.b.z - wall.a.z;
                const double length2 = ex * ex + ez * ez;
                if (length2 < 1e-12) {
                    continue;
                }
                const double t = ((position.x - wall.a.x) * ex + (position.z - wall.a.z) * ez) / length2;
                double nx, nz, distance;
                if (t > 0 && t < 1) {
                    // Along the wall: push out on the side the move came from,
                    // so a fast move can't tunnel through.
                    const double length = std::sqrt(length2);
                    nx = -ez / length;
                    nz = ex / length;
                    if (cross_xz(wall.a, wall.b, from) < 0) {
                        nx = -nx;
                        nz = -nz;
                    }
                    distance = (position.x - wall.a.x) * nx + (position.z - wall.a.z) * nz;
                } else {
                    // Past an end: push away from the corner point.
                    const Vec3 corner = t <= 0 ? wall.a : wall.b;
                    nx = position.x - corner.x;
                    nz = position.z - corner.z;
                    distance = std::sqrt(nx * nx + nz * nz);
                    if (distance < 1e-9) {
                        continue;
                    }
                    nx /= distance;
                    nz /= distance;
                }
                if (distance >= radius) {
                    continue;
                }
                position.x += nx * (radius - distance);
                position.z += nz * (radius - distance);
                const double into = velocity.x * nx + velocity.z * nz;
                if (into < 0) {
                    velocity.x -= nx * into;
                    velocity.z -= nz * into;
                }
                moved = true;
            }
        }
        // Steep map triangles: the part of each between the character's
        // knees (step height) and head, seen from above, pushes the body's
        // circle out: away from its nearest point, or, if the center is over
        // it, across it toward the side the move came from.
        //
        // One the body started the move inside of (its center behind the
        // whole face, which faces outward) doesn't push: a body that
        // got inside a prop walks out, rather than being pinned by faces
        // pushing opposite ways. From outside, a body is always in front of
        // the faces it touches.
        const double lo = position.y + step_up, hi = position.y + height;
        const Vec3 start{from.x, 0, from.z};
        const auto push_solid = [&](const Solid& s) {
            if (s.floor || s.ceiling || !(s.blocks & blocks) || s.max_y <= lo || s.min_y >= hi ||
                position.x + radius < s.min_x || position.x - radius > s.max_x || position.z + radius < s.min_z ||
                position.z - radius > s.max_z) {
                return;
            }
            const Vec3 triangle[3] = {s.a, s.b, s.c};
            Vec3 slab[8];
            const int n = slab_of(triangle, lo, hi, slab);
            if (n == 0) {
                return;
            }
            const Vec3 center{position.x, 0, position.z};
            const Contact contact = contact_xz(slab, n, center);
            if (!contact.over && contact.distance >= radius) {
                return;
            }
            Vec3 before[8];
            const int m = let_out ? slab_of(triangle, from.y + step_up, from.y + height, before) : 0;
            if (m > 0) {
                const double flat = std::hypot(s.normal.x, s.normal.z);
                bool behind = flat > 1e-9;
                for (int i = 0; i < m && behind; ++i) {
                    behind = ((start.x - before[i].x) * s.normal.x + (start.z - before[i].z) * s.normal.z) / flat < -1e-6;
                }
                if (behind) {
                    return;
                }
            }
            double nx = 0, nz = 0, push = 0;
            if (!contact.over && contact.distance > 1e-9) {
                nx = (center.x - contact.nearest.x) / contact.distance;
                nz = (center.z - contact.nearest.z) / contact.distance;
                push = radius - contact.distance;
            }
            if (push == 0) {
                // Over it (or on it): across, along the triangle's facing,
                // to the side the move came from: that of the part at the
                // body's height (a leaning face's corners can be well off
                // to one side of it).
                const double flat = std::hypot(s.normal.x, s.normal.z);
                if (flat < 1e-9) {
                    return;
                }
                nx = s.normal.x / flat;
                nz = s.normal.z / flat;
                double low = std::numeric_limits<double>::infinity(), high = -low;
                for (int i = 0; i < n; ++i) {
                    const double along = slab[i].x * nx + slab[i].z * nz;
                    low = std::min(low, along);
                    high = std::max(high, along);
                }
                if (from.x * nx + from.z * nz < (low + high) / 2) {
                    nx = -nx;
                    nz = -nz;
                }
                double support = 0;
                for (int i = 0; i < n; ++i) {
                    support = std::max(support, (slab[i].x - center.x) * nx + (slab[i].z - center.z) * nz);
                }
                push = support + radius;
            }
            position.x += nx * push;
            position.z += nz * push;
            const double into = velocity.x * nx + velocity.z * nz;
            if (into < 0) {
                velocity.x -= nx * into;
                velocity.z -= nz * into;
            }
            moved = true;
        };
        for_solids(position.x - radius, position.x + radius, position.z - radius, position.z + radius, push_solid);
        // Doorways locked to it (a player structure's, docs/HOUSING.md).
        if (!locked.empty()) {
            if (const StructureLayer* layer = structures_.load(std::memory_order_acquire)) {
                layer->visit_doors(position.x - radius, position.x + radius, position.z - radius,
                                   position.z + radius, locked, push_solid);
            }
            // A dungeon's gates shut to it (docs/DUNGEONS.md, E4).
            if (const StructureLayer* gates = gates_.load(std::memory_order_acquire)) {
                gates->visit_doors(position.x - radius, position.x + radius, position.z - radius,
                                   position.z + radius, locked, push_solid);
            }
        }
        // Trees and rocks: the body's circle pushed off each trunk's it
        // overlaps, unless it steps over the trunk or stands above it.
        for_trunks(position.x - radius, position.x + radius, position.z - radius, position.z + radius,
                   [&](const Trunk& tr) {
            const double reach = radius + tr.radius;
            double nx = position.x - tr.x, nz = position.z - tr.z;
            double distance = std::sqrt(nx * nx + nz * nz);
            if (distance >= reach) {
                return;
            }
            const auto [bottom, top] = trunk_span(tr);
            if (top <= position.y + step_up || bottom >= position.y + height) {
                return;
            }
            if (distance < 1e-9) {
                // Right on its middle: back the way it came.
                nx = from.x - tr.x;
                nz = from.z - tr.z;
                distance = std::sqrt(nx * nx + nz * nz);
                if (distance < 1e-9) {
                    nx = 1;
                    nz = 0;
                } else {
                    nx /= distance;
                    nz /= distance;
                }
                distance = 0;
            } else {
                nx /= distance;
                nz /= distance;
            }
            position.x += nx * (reach - distance);
            position.z += nz * (reach - distance);
            const double into = velocity.x * nx + velocity.z * nz;
            if (into < 0) {
                velocity.x -= nx * into;
                velocity.z -= nz * into;
            }
            moved = true;
        });
        if (!moved) {
            break;
        }
    }
    return position;
}

bool World::structure_solid(const Solid& s) const {
    if (!(s.blocks & blocks_characters)) {
        return false;
    }
    const double cx = (s.a.x + s.b.x + s.c.x) / 3.0;
    const double cz = (s.a.z + s.b.z + s.c.z) / 3.0;
    // 2.5 m: a single-storey building's walls, 3 m (Galaxies' pirate
    // warehouse and bunkers, their floors on the ground), counted too.
    return (s.max_y - s.min_y > 2.5) || (s.floor && s.max_y > terrain_.height_at(cx, cz) + 0.5);
}

std::vector<uint8_t> World::near_structure_grid(double min_x, double min_z, double step, int n,
                                                double radius) const {
    std::vector<uint8_t> out(size_t(std::max(0, n)) * size_t(std::max(0, n)), 0);
    if (n <= 0 || step <= 0 || radius <= 0) {
        return out;
    }
    const double max_x = min_x + step * (n - 1), max_z = min_z + step * (n - 1);
    // Every point within `radius` of the box, marked. (All marked: no more to ask.)
    const double r2 = radius * radius;
    size_t unmarked = out.size();
    const auto mark = [&](double b_min_x, double b_max_x, double b_min_z, double b_max_z) {
        if (unmarked == 0) return;
        const int x0 = std::max(0, int(std::ceil((b_min_x - radius - min_x) / step)));
        const int x1 = std::min(n - 1, int(std::floor((b_max_x + radius - min_x) / step)));
        const int z0 = std::max(0, int(std::ceil((b_min_z - radius - min_z) / step)));
        const int z1 = std::min(n - 1, int(std::floor((b_max_z + radius - min_z) / step)));
        for (int gz = z0; gz <= z1; ++gz) {
            const double pz = min_z + gz * step;
            const double dz = pz < b_min_z ? b_min_z - pz : (pz > b_max_z ? pz - b_max_z : 0.0);
            for (int gx = x0; gx <= x1; ++gx) {
                uint8_t& cell = out[size_t(gz) * size_t(n) + size_t(gx)];
                if (cell) {
                    continue;
                }
                const double px = min_x + gx * step;
                const double dx = px < b_min_x ? b_min_x - px : (px > b_max_x ? px - b_max_x : 0.0);
                if (dx * dx + dz * dz <= r2) {
                    cell = 1;
                    --unmarked;
                }
            }
        }
    };
    const double lo_x = min_x - radius, hi_x = max_x + radius, lo_z = min_z - radius, hi_z = max_z + radius;
    // The same as near_structure counts: player structures' boxes, buildings,
    // and a map's structure solids.
    if (const StructureLayer* layer = structures_.load(std::memory_order_acquire); layer && !layer->box_cells.empty()) {
        std::vector<bool> seen(layer->structures.size(), false);
        StructureLayer::each_cell(lo_x, hi_x, lo_z, hi_z, [&](int64_t k) {
            const auto it = layer->box_cells.find(k);
            if (it == layer->box_cells.end()) return;
            for (const uint32_t i : it->second) {
                if (seen[i]) continue;
                seen[i] = true;
                const StructureCollision& s = layer->structures[i];
                mark(s.min_x, s.max_x, s.min_z, s.max_z);
            }
        });
    }
    for (const Building& b : buildings_) {
        if (b.max_x >= lo_x && b.min_x <= hi_x && b.max_z >= lo_z && b.min_z <= hi_z) {
            mark(b.min_x, b.max_x, b.min_z, b.max_z);
        }
    }
    if (unmarked == 0) return out;
    for_solids(lo_x, hi_x, lo_z, hi_z, [&](const Solid& s) {
        if (unmarked != 0 && structure_solid(s)) {
            mark(s.min_x, s.max_x, s.min_z, s.max_z);
        }
    });
    return out;
}

bool World::near_structure(Vec3 point, double radius) const {
    if (radius <= 0) {
        return false;
    }
    if (const StructureLayer* layer = structures_.load(std::memory_order_acquire); layer && layer->near(point, radius)) {
        return true;
    }
    const double r2 = radius * radius;
    for (const Building& b : buildings_) {
        const double dx = point.x < b.min_x ? b.min_x - point.x : (point.x > b.max_x ? point.x - b.max_x : 0.0);
        const double dz = point.z < b.min_z ? b.min_z - point.z : (point.z > b.max_z ? point.z - b.max_z : 0.0);
        if (dx * dx + dz * dz <= r2) {
            return true;
        }
    }
    bool hit = false;
    for_solids(point.x - radius, point.x + radius, point.z - radius, point.z + radius, [&](const Solid& s) {
        if (hit || !structure_solid(s)) {
            return;
        }
        const double dx = point.x < s.min_x ? s.min_x - point.x : (point.x > s.max_x ? point.x - s.max_x : 0.0);
        const double dz = point.z < s.min_z ? s.min_z - point.z : (point.z > s.max_z ? point.z - s.max_z : 0.0);
        if (dx * dx + dz * dz <= r2) {
            hit = true;
        }
    });
    return hit;
}

std::optional<Vec3> World::building_in(double min_x, double max_x, double min_z, double max_z, double margin) const {
    min_x -= margin, max_x += margin, min_z -= margin, max_z += margin;
    const auto middle = [&](double x0, double x1, double z0, double z1) {
        const double x = (x0 + x1) / 2, z = (z0 + z1) / 2;
        return Vec3{x, terrain_.height_at(x, z), z};
    };
    for (const Building& b : buildings_) {
        if (b.min_x < max_x && b.max_x > min_x && b.min_z < max_z && b.max_z > min_z) {
            return middle(b.min_x, b.max_x, b.min_z, b.max_z);
        }
    }
    std::optional<Vec3> hit;
    for_solids(min_x, max_x, min_z, max_z, [&](const Solid& s) {
        if (hit || !structure_solid(s)) return;
        if (s.min_x < max_x && s.max_x > min_x && s.min_z < max_z && s.max_z > min_z) {
            hit = middle(s.min_x, s.max_x, s.min_z, s.max_z);
        }
    });
    return hit;
}

double World::static_top(double min_x, double max_x, double min_z, double max_z) const {
    double top = -std::numeric_limits<double>::infinity();
    const auto overlaps = [&](double x0, double x1, double z0, double z1) {
        return x1 >= min_x && x0 <= max_x && z1 >= min_z && z0 <= max_z;
    };
    for (const Building& b : buildings_) {
        if (!overlaps(b.min_x, b.max_x, b.min_z, b.max_z)) continue;
        for (const Floor& f : b.floors) {
            if (overlaps(f.min_x, f.max_x, f.min_z, f.max_z)) top = std::max({top, f.a.y, f.b.y, f.c.y});
        }
        for (const Wall& w : b.walls) {
            if (overlaps(std::min(w.a.x, w.b.x), std::max(w.a.x, w.b.x), std::min(w.a.z, w.b.z),
                         std::max(w.a.z, w.b.z))) {
                top = std::max(top, w.top);
            }
        }
    }
    if (!grid_start_.empty()) {
        const int x0 = std::max(0, int(std::floor((min_x - grid_x0_) / grid_cell_)));
        const int x1 = std::min(grid_w_ - 1, int(std::floor((max_x - grid_x0_) / grid_cell_)));
        const int z0 = std::max(0, int(std::floor((min_z - grid_z0_) / grid_cell_)));
        const int z1 = std::min(grid_h_ - 1, int(std::floor((max_z - grid_z0_) / grid_cell_)));
        for (int gz = z0; gz <= z1; ++gz) {
            for (int gx = x0; gx <= x1; ++gx) {
                for (const uint32_t i : grid_cell(gx, gz)) {
                    const Solid& s = solids_[i];
                    if (s.max_y > top && overlaps(s.min_x, s.max_x, s.min_z, s.max_z)) top = s.max_y;
                }
            }
        }
    }
    for_trunks(min_x, max_x, min_z, max_z, [&](const Trunk& t) { top = std::max(top, trunk_span(t).second); });
    return top;
}

std::shared_ptr<const World> load_world(const std::filesystem::path& bake, const MapCollision* extra) {
    struct Owned {
        Heightfield ground;
        World world;
        explicit Owned(Heightfield g) : ground(std::move(g)), world(ground) {}
    };
    auto owned = std::make_shared<Owned>(load_bake(bake));
    owned->world.add_map_collision_of(bake);
    if (extra != nullptr && !extra->triangles.empty()) owned->world.add_map_collision(*extra);
    return std::shared_ptr<const World>(owned, &owned->world);
}

} // namespace swbfo::core
