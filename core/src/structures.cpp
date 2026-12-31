#include "swbfo/core/structures.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <map>
#include <mutex>
#include <numbers>
#include <sstream>
#include <stdexcept>

#include "swbfo/core/ini.h"

namespace swbfo::core {

namespace {

constexpr std::array<std::string_view, 7> kind_names = {"house",     "guildhall", "merchant_tent", "harvester",
                                                         "generator", "factory",   "civic"};

std::vector<double> numbers(const std::string& text) {
    std::istringstream in(text);
    std::vector<double> out;
    for (double v; in >> v;) out.push_back(v);
    return out;
}

void grow(StructureType& t, double min_x, double min_z, double max_x, double max_z, bool& any) {
    if (!any) {
        t.min_x = min_x, t.min_z = min_z, t.max_x = max_x, t.max_z = max_z;
        any = true;
        return;
    }
    t.min_x = std::min(t.min_x, min_x), t.min_z = std::min(t.min_z, min_z);
    t.max_x = std::max(t.max_x, max_x), t.max_z = std::max(t.max_z, max_z);
}

} // namespace

std::optional<StructureKind> structure_kind_from_name(std::string_view name) {
    for (size_t i = 0; i < kind_names.size(); ++i) {
        if (kind_names[i] == name) return StructureKind(i);
    }
    return std::nullopt;
}

std::string_view structure_kind_name(StructureKind kind) { return kind_names[size_t(kind)]; }

bool is_installation(StructureKind kind) {
    return kind == StructureKind::harvester || kind == StructureKind::generator || kind == StructureKind::factory;
}

void StructureBook::load(const std::filesystem::path& structures_ini, const std::filesystem::path& export_dir) {
    parse(Ini::load(structures_ini), structures_ini.string());
    if (!export_dir.empty()) {
        for (StructureType& t : types_) {
            if (!t.template_name.empty()) load_export(t, export_dir);  // (a Battlefront II model's ground is its own)
        }
    }
}

void StructureBook::parse(const Ini& ini, const std::string& where) {
    for (const Ini::Section& section : ini.sections()) {
        if (section.name != "structure") continue;
        StructureType t;
        t.id = section.get("Id").value_or("");
        t.template_name = section.get("Template").value_or("");
        t.model = section.get("Model").value_or("");
        // (Neither: ground alone, as a landing pad, its Bounds given.)
        if (t.id.empty() || (t.template_name.empty() && t.model.empty() && !section.get("Bounds"))) {
            throw std::runtime_error(where + ": a [structure] needs Id and Template (or Model, or Bounds)");
        }
        if (find(t.id) != nullptr) throw std::runtime_error(where + ": structure " + t.id + " listed twice");
        t.name = section.get("Name").value_or(t.id);
        const std::string kind = section.get("Kind").value_or("house");
        const auto k = structure_kind_from_name(kind);
        if (!k) throw std::runtime_error(where + ": structure " + t.id + ": unknown Kind " + kind);
        t.kind = *k;
        t.construction = section.get("Construction").value_or("");
        t.style = section.get("Style").value_or("generic");
        t.lots = int(section.number("Lots", 1));
        t.maintenance = section.number("Maintenance", 0);
        t.decor_limit = int(section.number("DecorLimit", 0));
        t.build_seconds = section.number("BuildSeconds", 30);
        t.category = section.get("Category").value_or("");
        t.rate = section.number("Rate", 0);
        t.hopper = section.number("Hopper", 0);
        t.power = section.number("Power", 0);
        t.station = section.get("Station").value_or("");
        t.takes = section.get("Takes").value_or("");
        t.city_rank = int(section.number("CityRank", 0));
        t.function = section.get("Function").value_or("");
        t.politician_level = int(section.number("PoliticianLevel", 0));
        t.hover = section.number("Hover", 0);
        if (section.get("Bottom")) t.bottom = section.number("Bottom", 0), t.bottom_given = true;
        t.board = section.get("Board").value_or("");
        if (const auto arrival = section.get("Arrival")) {
            const auto a = numbers(*arrival);
            if (a.size() != 2) throw std::runtime_error(where + ": structure " + t.id + ": Arrival needs x z");
            t.arrival = Vec3{a[0], 0, a[1]};
        }
        if (t.template_name.empty()) {
            // A Battlefront II model, or ground alone (no export): its ground is given here.
            const auto b = numbers(section.get("Bounds").value_or(""));
            if (b.size() != 4) throw std::runtime_error(where + ": structure " + t.id + ": a Model needs Bounds = min_x min_z max_x max_z");
            t.min_x = b[0], t.min_z = b[1], t.max_x = b[2], t.max_z = b[3];
            t.top = section.number("Top", 1);
            t.clear_radius = section.number("ClearFloraRadius", 0);
            t.exported = true;
        }
        types_.push_back(std::move(t));
    }
}

bool StructureBook::load_export(StructureType& t, const std::filesystem::path& export_dir) const {
    const std::filesystem::path sidecar = export_dir / (t.id + ".structure.ini");
    if (!std::filesystem::exists(sidecar)) return false;
    const Ini ini = Ini::load(sidecar);
    bool any = false;
    double flatten_feather = -1;
    for (const Ini::Section& section : ini.sections()) {
        if (section.name == "structure") {
            t.building = section.get("Building").value_or("no") == "yes";
            t.clear_radius = section.number("ClearFloraRadius", 0);
            t.top = section.number("Top", 0);
            if (const auto b = numbers(section.get("Bounds").value_or("")); b.size() == 4) {
                grow(t, b[0], b[1], b[2], b[3], any);
            }
        } else if (section.name == "footprint") {
            // Cell (column c, row r): x from -(c - pivot + 0.5) to -(c - pivot
            // - 0.5) cell widths, z from (r - pivot - 0.5) to (r - pivot + 0.5)
            // cell heights (swgtool's structure_export.h).
            const auto pivot = numbers(section.get("Pivot").value_or(""));
            const auto size = numbers(section.get("Cell").value_or(""));
            if (pivot.size() != 2 || size.size() != 2) continue;
            int row = 0;
            for (const auto& [key, value] : section.values) {
                if (key != "Row") continue;
                for (int c = 0; c < int(value.size()); ++c) {
                    if (value[size_t(c)] == '.') continue;
                    const double x0 = -(c - pivot[0] + 0.5) * size[0], x1 = -(c - pivot[0] - 0.5) * size[0];
                    const double z0 = (row - pivot[1] - 0.5) * size[1], z1 = (row - pivot[1] + 0.5) * size[1];
                    grow(t, std::min(x0, x1), z0, std::max(x0, x1), z1, any);
                }
                ++row;
            }
        } else if (section.name == "door") {
            const auto q = numbers(section.get("Quad").value_or(""));
            if (q.size() >= 9 && q.size() % 3 == 0) {
                std::vector<Vec3> polygon;
                for (size_t i = 0; i + 2 < q.size(); i += 3) polygon.push_back({q[i], q[i + 1], q[i + 2]});
                t.doors.push_back(std::move(polygon));
            }
        } else if (section.name == "room") {
            StructureType::Room room;
            room.cell = int(section.number("Cell", 0));
            room.name = section.get("Name").value_or("");
            for (const auto& [key, value] : section.values) {
                if (key != "Triangle") continue;
                const auto v = numbers(value);
                if (v.size() != 9) continue;
                room.floor.push_back({Vec3{v[0], v[1], v[2]}, Vec3{v[3], v[4], v[5]}, Vec3{v[6], v[7], v[8]}});
            }
            if (!room.floor.empty()) t.rooms.push_back(std::move(room));
        } else if (section.name == "flatten") {
            const auto r = numbers(section.get("Rectangle").value_or(""));
            const auto c = numbers(section.get("Circle").value_or(""));
            double half = 0;
            if (r.size() == 4) {
                grow(t, r[0], r[1], r[2], r[3], any);
                half = std::min(r[2] - r[0], r[3] - r[1]) * 0.5;
            } else if (c.size() == 3) {
                grow(t, c[0] - c[2], c[1] - c[2], c[0] + c[2], c[1] + c[2], any);
                half = c[2];
            }
            t.feather_kind = int(section.number("Feather", 3));
            flatten_feather = std::max(flatten_feather, section.number("Amount", 0) * half);
        }
    }
    if (flatten_feather > 0) t.feather = std::clamp(flatten_feather, 2.0, 12.0);
    if (t.clear_radius <= 0 && any) {
        t.clear_radius = std::hypot(std::max(-t.min_x, t.max_x), std::max(-t.min_z, t.max_z)) + 2;
    }
    const std::filesystem::path collision = map_collision_path(export_dir / t.id);
    if (std::filesystem::exists(collision)) {
        t.collision = load_map_collision(collision);
        double low = 1e300;
        for (const MapCollision::Triangle& tri : t.collision.triangles) low = std::min({low, tri.a.y, tri.b.y, tri.c.y});
        if (low < 1e299 && !t.bottom_given) t.bottom = low;
    }
    if (const std::filesystem::path lifts = lifts_path(export_dir / t.id); std::filesystem::exists(lifts)) {
        t.lifts = load_lifts(lifts);
    }
    if (t.hover > 0) t.clear_radius = 0;  // (in the air: the trees under it stay)
    t.exported = any;
    return any;
}

void StructureBook::add(StructureType type) {
    if (find(type.id) != nullptr) throw std::runtime_error("structure " + type.id + " listed twice");
    types_.push_back(std::move(type));
}

const StructureType* StructureBook::find(std::string_view id) const {
    const int i = index_of(id);
    return i >= 0 ? &types_[size_t(i)] : nullptr;
}

int StructureBook::index_of(std::string_view id) const {
    for (size_t i = 0; i < types_.size(); ++i) {
        if (types_[i].id == id) return int(i);
    }
    return -1;
}

std::shared_ptr<const StructureBook> shared_structure_book(const std::filesystem::path& structures_ini,
                                                           const std::filesystem::path& export_dir) {
    static std::mutex mutex;
    static std::map<std::string, std::weak_ptr<const StructureBook>> cache;
    const std::lock_guard lock(mutex);
    std::error_code ec;
    const std::string key = std::filesystem::weakly_canonical(structures_ini, ec).string() + "|" +
                            std::filesystem::weakly_canonical(export_dir, ec).string();
    if (auto kept = cache[key].lock()) return kept;
    auto book = std::make_shared<StructureBook>();
    book->load(structures_ini, export_dir);
    cache[key] = book;
    return book;
}

double structure_yaw(int quarter) { return double(((quarter % 4) + 4) % 4) * std::numbers::pi / 2; }

int structure_quarter(double yaw) {
    const int q = int(std::lround(yaw / (std::numbers::pi / 2)));
    return ((q % 4) + 4) % 4;
}

double float_height(const StructureType& type) { return type.hover > 0 ? type.hover - type.bottom : 0; }

Placement floated(const StructureType& type, Placement ground) {
    if (type.hover > 0) ground.position.y = double(float(ground.position.y + float_height(type)));  // (as floats: as every client has it)
    return ground;
}

std::optional<Vec3> city_ship_board_spot(const StructureType& type) {
    if (type.board.empty()) return std::nullopt;
    for (const StructureType::Room& room : type.rooms) {
        if (room.name != type.board) continue;
        double best = -1;
        Vec3 spot;
        for (const auto& t : room.floor) {
            const Vec3 u = t[1] - t[0], v = t[2] - t[0];
            const double area = 0.5 * std::hypot(u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x);
            if (area > best) best = area, spot = (t[0] + t[1] + t[2]) * (1.0 / 3.0);
        }
        if (best > 0) return spot;
    }
    return std::nullopt;
}

StructureBox structure_box(const StructureType& type, const Placement& placement) {
    StructureBox box{1e300, 1e300, -1e300, -1e300};
    for (const double x : {type.min_x, type.max_x}) {
        for (const double z : {type.min_z, type.max_z}) {
            const Vec3 w = place_point(placement, {x, 0, z});
            box.min_x = std::min(box.min_x, w.x), box.max_x = std::max(box.max_x, w.x);
            box.min_z = std::min(box.min_z, w.z), box.max_z = std::max(box.max_z, w.z);
        }
    }
    return box;
}

StructureCollision structure_collision(const StructureType& type, const Placement& placement, uint64_t id) {
    StructureCollision out;
    out.id = id;
    out.triangles.reserve(type.collision.triangles.size());
    for (const MapCollision::Triangle& t : type.collision.triangles) {
        out.triangles.push_back({place_point(placement, t.a), place_point(placement, t.b), place_point(placement, t.c),
                                 t.blocks, 0});
    }
    // Its doorways, as fans facing away from its middle (its origin): walls
    // met from outside, walked out of from inside.
    for (const std::vector<Vec3>& door : type.doors) {
        Vec3 middle;
        for (const Vec3& v : door) middle = middle + v;
        middle = middle * (1.0 / double(door.size()));
        for (size_t i = 1; i + 1 < door.size(); ++i) {
            Vec3 a = door[0], b = door[i], c = door[i + 1];
            const Vec3 u = b - a, v = c - a;
            const double nx = u.y * v.z - u.z * v.y, nz = u.x * v.y - u.y * v.x;  // its normal's x and z
            if (nx * middle.x + nz * middle.z < 0) std::swap(b, c);
            out.doors.push_back({place_point(placement, a), place_point(placement, b), place_point(placement, c),
                                 blocks_characters, 0});
        }
    }
    // Its lifts: their boxes turned with it (quarter turns: still square
    // to the axes), their floors raised with it.
    for (const Lift& lift : type.lifts) {
        Lift placed{1e300, 1e300, -1e300, -1e300, {}};
        for (const double x : {lift.min_x, lift.max_x}) {
            for (const double z : {lift.min_z, lift.max_z}) {
                const Vec3 w = place_point(placement, {x, 0, z});
                placed.min_x = std::min(placed.min_x, w.x), placed.max_x = std::max(placed.max_x, w.x);
                placed.min_z = std::min(placed.min_z, w.z), placed.max_z = std::max(placed.max_z, w.z);
            }
        }
        for (const double level : lift.levels) placed.levels.push_back(level + placement.position.y);
        out.lifts.push_back(std::move(placed));
    }
    const StructureBox box = structure_box(type, placement);
    out.min_x = box.min_x, out.min_z = box.min_z, out.max_x = box.max_x, out.max_z = box.max_z;
    out.clear_x = placement.position.x;
    out.clear_z = placement.position.z;
    out.clear_radius = type.clear_radius;
    return out;
}

TerrainPatch structure_patch(const StructureType& type, const Placement& placement) {
    TerrainPatch p;
    p.x = placement.position.x;
    p.z = placement.position.z;
    p.yaw = placement.yaw;
    p.min_x = type.min_x, p.min_z = type.min_z, p.max_x = type.max_x, p.max_z = type.max_z;
    p.feather = type.feather;
    p.feather_kind = type.feather_kind;
    p.height = placement.position.y;
    return p;
}

std::string_view structure_state_name(StructureState state) {
    switch (state) {
    case StructureState::building: return "building";
    case StructureState::standing: return "standing";
    case StructureState::condemned: return "condemned";
    }
    return "standing";
}

PlacementProblem placement_problem(const StructureBook& book, const StructureType& type, const Placement& placement,
                                   const World& world, const std::vector<PlacedStructure>& placed,
                                   const std::vector<PlacementKeepout>& keepouts, const PlacementRules& rules,
                                   uint64_t ignore) {
    const auto spot = [](std::string why, std::optional<Vec3> at = {}, double radius = 0) {
        return PlacementProblem{std::move(why), at, radius};
    };
    if (!type.exported) return spot("it hasn't been exported");
    const Heightfield& terrain = world.terrain();
    const StructureBox box = structure_box(type, placement);
    // The planet's edge: its ground and a margin inside the grid.
    for (const double x : {box.min_x - rules.edge_margin, box.max_x + rules.edge_margin}) {
        for (const double z : {box.min_z - rules.edge_margin, box.max_z + rules.edge_margin}) {
            const Vec3 c = terrain.clamp({x, 0, z});
            if (std::abs(c.x - x) > 1e-6 || std::abs(c.z - z) > 1e-6) return spot("too near the edge of the world");
        }
    }
    // Its ground, sampled every 2 m or so: dry, and even enough to flatten.
    // (A city ship's floats: none of that.)
    const bool floating = type.hover > 0;
    const int nx = floating ? 0 : std::clamp(int(std::ceil((box.max_x - box.min_x) / 2)), 1, 64);
    const int nz = std::clamp(int(std::ceil((box.max_z - box.min_z) / 2)), 1, 64);
    double low = 1e300, high = -1e300;
    Vec3 low_at, high_at;
    for (int i = 0; i <= nx && !floating; ++i) {
        for (int j = 0; j <= nz; ++j) {
            const double x = box.min_x + (box.max_x - box.min_x) * i / nx;
            const double z = box.min_z + (box.max_z - box.min_z) * j / nz;
            const double h = terrain.height_at(x, z);
            if (terrain.water_at(x, z)) return spot("water", Vec3{x, h, z});
            if (terrain.cut_at(x, z)) return spot("the ground there is cut away", Vec3{x, h, z});
            if (h < low) low = h, low_at = {x, h, z};
            if (h > high) high = h, high_at = {x, h, z};
        }
    }
    if (!floating && high - low > rules.max_rise) {
        // Marked where it's highest above the placement's own ground (or lowest below it).
        const Vec3 worst = high - placement.position.y >= placement.position.y - low ? high_at : low_at;
        return spot(std::format("too steep (its ground varies {:.1f} m; {:.0f} m is the most)", high - low,
                                rules.max_rise),
                    worst);
    }
    // Towns, lairs, camps, travel points: by distance from their centre to
    // the nearest point of its ground.
    for (const PlacementKeepout& k : keepouts) {
        const double dx = std::max({box.min_x - k.center.x, 0.0, k.center.x - box.max_x});
        const double dz = std::max({box.min_z - k.center.z, 0.0, k.center.z - box.max_z});
        if (dx * dx + dz * dz < k.radius * k.radius) {
            return spot("too close to " + k.name, Vec3{k.center.x, terrain.height_at(k.center.x, k.center.z), k.center.z},
                        k.radius);
        }
    }
    // Other structures, and the planet's and this square's caps.
    const double cell = 1000;
    const auto cell_of = [&](const Vec3& p) {
        return std::pair{int64_t(std::floor(p.x / cell)), int64_t(std::floor(p.z / cell))};
    };
    const auto here = cell_of(placement.position);
    int in_cell = 0, count = 0;
    for (const PlacedStructure& other : placed) {
        if (ignore != 0 && other.id == ignore) continue;
        if (other.type < 0 || size_t(other.type) >= book.types().size()) continue;
        ++count;
        const StructureType& o = book.types()[size_t(other.type)];
        // (A city ship over a house: apart, unless one reaches the other's height.)
        const bool apart_in_height =
            (floating || o.hover > 0) &&
            (placement.position.y + type.bottom > other.placement.position.y + o.top + rules.gap ||
             other.placement.position.y + o.bottom > placement.position.y + type.top + rules.gap);
        if (!apart_in_height && box.overlaps(structure_box(o, other.placement), rules.gap)) {
            return spot("too close to " + (other.name.empty() ? o.name : other.name), other.placement.position);
        }
        if (cell_of(other.placement.position) == here) ++in_cell;
    }
    if (count >= rules.per_planet) return spot("this planet holds no more structures");
    if (in_cell >= rules.per_cell) return spot("this area holds no more structures");
    // A town's own buildings (and anything else with walls) anywhere under
    // its ground. The structure layer is in the world too, but the overlap
    // test above has already kept clear of those.
    if (floating) {
        // (Up in the air: what's under it is the overlap test's.)
    } else if (rules.whole_footprint) {
        if (const auto building = world.building_in(box.min_x, box.max_x, box.min_z, box.max_z, building_margin)) {
            return spot("there's a building there", building);
        }
    } else if (world.near_structure(placement.position, 2.0)) {
        return spot("there's a building there", placement.position);
    }
    return {};
}

std::string check_placement(const StructureBook& book, const StructureType& type, const Placement& placement,
                            const World& world, const std::vector<PlacedStructure>& placed,
                            const std::vector<PlacementKeepout>& keepouts, const PlacementRules& rules) {
    return placement_problem(book, type, placement, world, placed, keepouts, rules).why;
}

Vec3 structure_local(const Placement& placement, Vec3 w) {
    const double c = std::cos(placement.yaw), s = std::sin(placement.yaw);
    const double dx = w.x - placement.position.x, dz = w.z - placement.position.z;
    return {c * dx - s * dz, w.y - placement.position.y, s * dx + c * dz};
}

int decor_limit(const StructureType& type, int grade) {
    constexpr double by_grade[] = {0.9, 1.0, 1.1, 1.25, 1.25};
    return int(std::floor(type.decor_limit * by_grade[std::clamp(grade, 0, 4)] + 1e-9));
}

int decor_limit(const StructureType& type, const PlacedStructure& s) {
    constexpr double by_grade[] = {0.9, 1.0, 1.1, 1.25, 1.25};
    return int(std::floor(type.decor_limit * by_grade[std::clamp(s.grade, 0, 4)] * structure_mark(s, "decor") + 1e-9));
}

double structure_mark(const PlacedStructure& s, std::string_view key) {
    if (s.marks.empty()) return 1.0;
    const std::string v = item_json_field(s.marks, key);
    const double f = v.empty() ? 1.0 : std::strtod(v.c_str(), nullptr);
    return f > 0.0 && f < 10.0 ? f : 1.0;
}

double station_grade_bonus(int grade) {
    constexpr double by_grade[] = {-0.05, 0.0, 0.05, 0.1, 0.1};
    return by_grade[std::clamp(grade, 0, 4)];
}

int container_capacity(int container, int grade) {
    constexpr double by_grade[] = {0.9, 1.0, 1.1, 1.25, 1.25};
    return int(std::floor(container * by_grade[std::clamp(grade, 0, 4)] + 1e-9));
}

int vendor_count(int merchant_level) { return 1 + std::clamp(merchant_level / 25, 0, 4); }

int vendor_capacity(int grade) { return container_capacity(vendor_stock, grade); }

namespace {

// The floor under `p` in a room: its highest point at or below p.y + 0.25
// and no more than decor_floor_reach below; the room's cell through `cell`.
std::optional<double> floor_under(const StructureType& type, Vec3 p, int* cell) {
    std::optional<double> best;
    for (const StructureType::Room& room : type.rooms) {
        for (const auto& t : room.floor) {
            const Vec3 a = t[0], b = t[1], c = t[2];
            // Barycentric in XZ.
            const double d = (b.z - c.z) * (a.x - c.x) + (c.x - b.x) * (a.z - c.z);
            if (std::abs(d) < 1e-12) continue;
            const double u = ((b.z - c.z) * (p.x - c.x) + (c.x - b.x) * (p.z - c.z)) / d;
            const double v = ((c.z - a.z) * (p.x - c.x) + (a.x - c.x) * (p.z - c.z)) / d;
            const double w = 1 - u - v;
            constexpr double e = -1e-6;
            if (u < e || v < e || w < e) continue;
            const double y = u * a.y + v * b.y + w * c.y;
            if (y > p.y + 0.25 || y < p.y - decor_floor_reach) continue;
            if (!best || y > *best) {
                best = y;
                if (cell) *cell = room.cell;
            }
        }
    }
    return best;
}

} // namespace

int decor_cell(const StructureType& type, Vec3 local) {
    int cell = -1;
    return floor_under(type, local, &cell) ? cell : -1;
}

std::optional<double> decor_floor(const StructureType& type, Vec3 local) { return floor_under(type, local, nullptr); }

double installation_grade_factor(int grade) {
    constexpr double by_grade[] = {0.85, 1.0, 1.15, 1.3, 1.3};
    return by_grade[std::clamp(grade, 0, 4)];
}

double installation_rate(const StructureType& type, int grade) { return type.rate * installation_grade_factor(grade); }

double installation_rate(const StructureType& type, const PlacedStructure& s) {
    return installation_rate(type, s.grade) * structure_mark(s, "extraction");
}

double hopper_capacity(const StructureType& type, int grade) {
    return type.hopper * installation_grade_factor(grade);
}

double hopper_total(const InstallationState& state) {
    double total = 0;
    for (const HopperStack& h : state.hopper) total += h.amount;
    return total;
}

double hopper_amount(const InstallationState& state, std::string_view resource) {
    for (const HopperStack& h : state.hopper) {
        if (h.resource == resource) return h.amount;
    }
    return 0;
}

void hopper_add(InstallationState& state, std::string_view resource, double amount) {
    auto it = std::find_if(state.hopper.begin(), state.hopper.end(),
                           [&](const HopperStack& h) { return h.resource == resource; });
    if (it == state.hopper.end()) {
        if (amount <= 0) return;
        state.hopper.push_back({std::string(resource), amount});
        return;
    }
    it->amount += amount;
    if (it->amount <= 1e-9) state.hopper.erase(it);
}

bool installation_takes(const StructureType& type, const ResourceDef& spawn) {
    if (type.kind != StructureKind::harvester && type.kind != StructureKind::generator) return false;
    if (resource_category_name(spawn.category) != type.category) return false;
    if (type.kind == StructureKind::generator && !type.takes.empty()) {
        return spawn.class_id.find(type.takes) != std::string::npos;
    }
    return true;
}

namespace {

// Whether an installation works at all at `at` (ignoring maintenance,
// power and room): standing, running, with a spawn that's live then.
bool installation_live(const InstallationRun& r, int64_t at) {
    const PlacedStructure& s = *r.structure;
    if (s.state != StructureState::standing || !s.installation.running || r.spawn == nullptr) return false;
    if (r.spawn->spawned() && (at < r.spawn->starts || at >= r.spawn->ends)) return false;
    return r.type->rate > 0;
}

// The share of [from, to) its maintenance pays for (from accrued_at, at its rate).
double maintained_share(const PlacedStructure& s, double maintenance, int64_t from, int64_t to) {
    if (s.owner == 0 || maintenance <= 0) return 1;
    const double paid_until = double(s.accrued_at) + s.pool / maintenance * 3600.0;
    if (paid_until >= double(to)) return 1;
    if (paid_until <= double(from)) return 0;
    return (paid_until - double(from)) / double(to - from);
}

double maintained_share(const InstallationRun& r, int64_t from, int64_t to) {
    return maintained_share(*r.structure, r.maintenance, from, to);
}

} // namespace

void run_installations(std::vector<InstallationRun>& runs, int64_t now) {
    if (runs.empty()) return;
    for (InstallationRun& r : runs) {
        // (Never worked out: from now. Long gone: 120 days at most, past any pack-up.)
        int64_t& at = r.structure->installation.harvested_at;
        if (at <= 0 || at > now) at = now;
        at = std::max(at, now - 120 * 86400);
    }
    int64_t from = now;
    for (const InstallationRun& r : runs) from = std::min(from, r.structure->installation.harvested_at);
    std::vector<double> want(runs.size());
    while (from < now) {
        // This step: an hour at most, and none past a spawn's end.
        int64_t to = std::min(now, from + installation_step);
        for (const InstallationRun& r : runs) {
            if (r.spawn != nullptr && r.spawn->spawned() && r.spawn->ends > from && r.spawn->ends < to) to = r.spawn->ends;
        }
        const auto span_of = [&](const InstallationRun& r) -> std::pair<int64_t, double> {
            // Its own start in the step, and its working share of it.
            const int64_t start =
                std::max({from, r.structure->installation.harvested_at, r.structure->ready_at});
            if (start >= to || !installation_live(r, start)) return {start, 0.0};
            return {start, maintained_share(r, start, to)};
        };
        // Generators first: their power into their hoppers (the grid).
        double grid = 0;
        for (InstallationRun& r : runs) {
            if (r.type->kind != StructureKind::generator) continue;
            InstallationState& st = r.structure->installation;
            const auto [start, share] = span_of(r);
            if (share > 0) {
                const double hours = double(to - start) / 3600.0 * share;
                const double room = std::max(0.0, hopper_capacity(*r.type, r.structure->grade) - hopper_total(st));
                const double made = std::min(room, installation_rate(*r.type, *r.structure) * r.rate_mult *
                                                       std::clamp(r.concentration, 0.0, 1.0) * hours);
                if (made > 0) hopper_add(st, r.spawn->material(), made);
            }
            for (const HopperStack& h : st.hopper) grid += h.amount;
        }
        // The harvesters' power: their own, then their share of the grid.
        double asked = 0;
        for (size_t i = 0; i < runs.size(); ++i) {
            InstallationRun& r = runs[i];
            want[i] = 0;
            if (r.type->kind != StructureKind::harvester) continue;
            const auto [start, share] = span_of(r);
            if (share <= 0) continue;
            const double hours = double(to - start) / 3600.0 * share;
            const InstallationState& st = r.structure->installation;
            const double room = std::max(0.0, hopper_capacity(*r.type, r.structure->grade) - hopper_total(st));
            const double could = installation_rate(*r.type, *r.structure) * r.rate_mult *
                                 std::clamp(r.concentration, 0.0, 1.0) * hours;
            if (could <= 0) continue;
            const double fill = std::min(1.0, room / could);  // (no power for what can't go in)
            const double need = r.type->power * hours * fill;
            const double own = std::min(need, st.power);
            want[i] = need - own;
            asked += want[i];
        }
        const double given = asked > 0 ? std::min(1.0, grid / asked) : 1.0;
        double drawn = 0;
        for (size_t i = 0; i < runs.size(); ++i) {
            InstallationRun& r = runs[i];
            if (r.type->kind != StructureKind::harvester) continue;
            InstallationState& st = r.structure->installation;
            const auto [start, share] = span_of(r);
            if (share <= 0) continue;
            const double hours = double(to - start) / 3600.0 * share;
            const double room = std::max(0.0, hopper_capacity(*r.type, r.structure->grade) - hopper_total(st));
            const double could = installation_rate(*r.type, *r.structure) * r.rate_mult *
                                 std::clamp(r.concentration, 0.0, 1.0) * hours;
            if (could <= 0) continue;
            const double fill = std::min(1.0, room / could);
            const double need = r.type->power * hours * fill;
            const double own = std::min(need, st.power);
            const double from_grid = want[i] * given;
            st.power -= own;
            drawn += from_grid;
            const double powered = need > 0 ? (own + from_grid) / need : 1.0;
            st.powered = std::clamp(powered, 0.0, 1.0);
            const double made = could * fill * st.powered;
            if (made > 0) hopper_add(st, r.spawn->material(), made);
        }
        // What the harvesters drew, from the generators' hoppers in proportion.
        if (drawn > 0 && grid > 0) {
            const double keep = std::max(0.0, 1.0 - drawn / grid);
            for (InstallationRun& r : runs) {
                if (r.type->kind != StructureKind::generator) continue;
                InstallationState& st = r.structure->installation;
                for (HopperStack& h : st.hopper) h.amount *= keep;
                std::erase_if(st.hopper, [](const HopperStack& h) { return h.amount <= 1e-9; });
            }
        }
        for (InstallationRun& r : runs) {
            InstallationState& st = r.structure->installation;
            if (st.harvested_at < to) st.harvested_at = to;
        }
        from = to;
    }
    for (InstallationRun& r : runs) {
        InstallationState& st = r.structure->installation;
        if (st.harvested_at < now) st.harvested_at = now;
    }
}

std::string installation_status(const PlacedStructure& s, const StructureType& type, const ResourceDef* spawn,
                                double maintenance, int64_t now) {
    if (s.state == StructureState::building) return "Building";
    if (s.state == StructureState::condemned) return "Condemned";
    const InstallationState& st = s.installation;
    if (st.resource.empty()) return "No spawn chosen";
    if (spawn == nullptr || (spawn->spawned() && now >= spawn->ends)) return "Its spawn has ended";
    if (!st.running) return "Stopped";
    if (hopper_total(st) >= hopper_capacity(type, s.grade) - 1e-6) return "Hopper full";
    if (s.owner != 0 && maintenance > 0 && s.pool <= 0) return "Out of maintenance";
    if (type.kind == StructureKind::harvester && type.power > 0) {
        if (st.powered <= 1e-6 && st.power <= 0) return "No power";
        if (st.powered < 0.999) return "Low power";
    }
    return {};
}

double factory_rate(const StructureType& type, const PlacedStructure& s) {
    if (type.kind != StructureKind::factory) return 0;
    return factory_crafts_per_hour * installation_grade_factor(s.grade) * structure_mark(s, "factory");
}

int factory_capacity(const StructureType& type, int grade) {
    return int(std::lround(type.hopper * installation_grade_factor(grade)));
}

int factory_output_count(const PlacedStructure& s) {
    int n = 0;
    for (const FactoryOutput& o : s.output) n += o.count;
    return n;
}

int factory_module_count(const FactoryRun& run, std::string_view item) {
    int n = 0;
    for (const FactoryOutput& m : run.module_stock) {
        if (m.item == item) n += m.count;
    }
    return n;
}

int factory_supplied_crafts(const PlacedStructure& s) {
    const FactoryRun& run = s.factory;
    if (run.schematic.empty()) return 0;
    int crafts = max_factory_count;
    for (const MaterialStack& m : run.materials) {
        if (m.amount <= 0) continue;
        crafts = std::min(crafts, int(std::floor(hopper_amount(s.installation, m.resource_id) / double(m.amount) + 1e-9)));
    }
    for (const std::string& def : run.modules) {
        const int each = int(std::count(run.modules.begin(), run.modules.end(), def));
        crafts = std::min(crafts, factory_module_count(run, def) / each);
    }
    return std::max(0, crafts);
}

bool factory_supplied(const PlacedStructure& s) { return factory_supplied_crafts(s) > 0; }

double factory_roll(uint64_t structure, int made, int salt) {
    // splitmix64 of the three.
    uint64_t z = structure * 0x9E3779B97F4A7C15ull ^ (uint64_t(uint32_t(made)) << 8) ^ uint64_t(uint32_t(salt));
    z += 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return double(z >> 11) / double(1ull << 53);
}

namespace {

// One craft, if it can be: materials out of its input hopper, items into its output.
bool factory_craft(PlacedStructure& s, const StructureType& type) {
    FactoryRun& run = s.factory;
    if (run.made >= run.count || !factory_supplied(s)) return false;
    if (factory_output_count(s) + run.copies > factory_capacity(type, s.grade)) return false;
    for (const MaterialStack& m : run.materials) hopper_add(s.installation, m.resource_id, -double(m.amount));
    for (const std::string& def : run.modules) {
        const auto it = std::find_if(run.module_stock.begin(), run.module_stock.end(),
                                     [&](const FactoryOutput& m) { return m.item == def && m.count > 0; });
        if (it != run.module_stock.end() && --it->count <= 0) run.module_stock.erase(it);
    }
    ItemGrade grade = ItemGrade::standard;
    if (run.graded) {
        CraftPreview preview;
        preview.odds = run.odds;
        grade = CraftingBook::roll_craft_grade(preview, factory_roll(s.id, run.made, 1));
    }
    // (A perk's twice as many: as many as fit.)
    const int copies = std::min(run.copies * (run.extra > 0 && factory_roll(s.id, run.made, 2) < run.extra ? 2 : 1),
                                std::max(run.copies, factory_capacity(type, s.grade) - factory_output_count(s)));
    const std::string& plain = grade >= ItemGrade::exceptional && !run.json_top.empty() ? run.json_top : run.json;
    // Its augment sockets, a roll of their own (docs/AUGMENTS.md).
    const int sockets = run.sockets[0] < 1.0 ? roll_sockets(run.sockets, factory_roll(s.id, run.made, 3)) : 0;
    std::string json = sockets > 0 ? with_item_json_field(plain, "sockets", std::to_string(sockets)) : plain;
    if (run.quality >= 0) {
        json = with_item_json_field(
            json, "quality", std::to_string(decor_quality(grade, run.quality, factory_roll(s.id, run.made, 4))));
    }
    auto it = std::find_if(s.output.begin(), s.output.end(), [&](const FactoryOutput& o) {
        return o.item == run.item && o.grade == int(grade) && o.mark == run.mark && o.quantity == run.quantity &&
               o.json == json;
    });
    if (it == s.output.end()) {
        s.output.push_back({run.item, int(grade), run.mark, run.quantity, json, 0});
        it = s.output.end() - 1;
    }
    it->count += copies;
    ++run.made;
    return true;
}

// Crafts for its progress: whole ones while it can; waiting, a whole one at most banked.
void factory_drain(PlacedStructure& s, const StructureType& type) {
    FactoryRun& run = s.factory;
    while (run.progress >= 1.0 - 1e-9) {
        if (!factory_craft(s, type)) {
            run.progress = std::min(run.progress, 1.0);
            break;
        }
        run.progress = std::max(0.0, run.progress - 1.0);
    }
    if (run.made >= run.count) {
        run.progress = 0;
        s.installation.running = false;
    }
}

} // namespace

void run_factory(PlacedStructure& s, const StructureType& type, double maintenance, int64_t now) {
    InstallationState& st = s.installation;
    int64_t& at = st.harvested_at;
    if (at <= 0 || at > now) at = now;
    at = std::max(at, now - 120 * 86400);
    FactoryRun& run = s.factory;
    const double rate = factory_rate(type, s);
    if (!run.schematic.empty() && st.running) factory_drain(s, type);
    for (int64_t from = at; from < now;) {
        const int64_t to = std::min(now, from + installation_step);
        const int64_t start = std::max(from, s.ready_at);
        if (start < to && s.state == StructureState::standing && st.running && !run.schematic.empty() && rate > 0) {
            const double share = maintained_share(s, maintenance, start, to);
            run.progress += double(to - start) / 3600.0 * share * rate;
            factory_drain(s, type);
        }
        from = to;
    }
    at = now;
}

std::string factory_status(const PlacedStructure& s, const StructureType& type, double maintenance) {
    if (s.state == StructureState::building) return "Building";
    if (s.state == StructureState::condemned) return "Condemned";
    const FactoryRun& run = s.factory;
    if (run.schematic.empty()) return "Nothing loaded";
    if (run.made >= run.count) return "Run done";
    if (!s.installation.running) return "Stopped";
    if (factory_output_count(s) + run.copies > factory_capacity(type, s.grade)) return "Output hopper full";
    if (!factory_supplied(s)) {
        for (const std::string& def : run.modules) {
            const int each = int(std::count(run.modules.begin(), run.modules.end(), def));
            if (factory_module_count(run, def) < each) return "Out of modules";
        }
        return "Out of materials";
    }
    if (s.owner != 0 && maintenance > 0 && s.pool <= 0) return "Out of maintenance";
    return {};
}

std::string installation_warning(const StructureType& t, const PlacedStructure& s, const ResourceDef* spawn,
                                 int64_t now) {
    if (s.state != StructureState::standing) return {};
    if (t.kind == StructureKind::factory) {
        const std::string status = factory_status(s, t, 0);
        const int waiting = factory_output_count(s);
        if (status == "Run done") {
            return waiting > 0 ? std::format("has finished its run: {} waiting in its output hopper.", waiting)
                               : std::string();
        }
        if (!s.installation.running) return {};
        if (status == "Output hopper full") return "has stopped: its output hopper is full.";
        if (status == "Out of materials") return "is waiting for materials for its run.";
        if (status == "Out of modules") return "is waiting for modules for its run.";
        return {};
    }
    const bool installation = t.kind == StructureKind::harvester || t.kind == StructureKind::generator;
    if (!installation || !s.installation.running) return {};
    const std::string status = installation_status(s, t, spawn, 0, now);
    if (status == "Hopper full") return "has stopped: its hopper is full.";
    if (status == "Its spawn has ended") return "has stopped: its spawn has ended. Choose another at its terminal.";
    if (status == "No power") return "has stopped: it has no power.";
    return {};
}

namespace {

// A field for a line: no tabs or line breaks.
std::string flat(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    }
    return out;
}

std::vector<std::string_view> split_tabs(std::string_view line) {
    std::vector<std::string_view> out;
    for (size_t at = 0;;) {
        const size_t tab = line.find('\t', at);
        out.push_back(line.substr(at, tab == std::string_view::npos ? std::string_view::npos : tab - at));
        if (tab == std::string_view::npos) break;
        at = tab + 1;
    }
    return out;
}

std::vector<std::string_view> split_lines(std::string_view text) {
    std::vector<std::string_view> out;
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find('\n', at);
        if (end == std::string_view::npos) end = text.size();
        if (end > at) out.push_back(text.substr(at, end - at));
        at = end + 1;
    }
    return out;
}

double number(std::string_view text) {
    try {
        return std::stod(std::string(text));
    } catch (...) {
        return 0;
    }
}

} // namespace

std::string factory_run_text(const FactoryRun& r) {
    if (r.schematic.empty()) return {};
    std::string out;
    // (Its fields made flat; a line of several, `fields`, already are.)
    const auto put = [&](std::string_view key, const std::string& value, bool fields = false) {
        out += std::string(key) + '\t' + (fields ? value : flat(value)) + '\n';
    };
    put("preset", r.preset);
    put("schematic", r.schematic);
    put("item", r.item);
    put("mark", std::to_string(r.mark));
    put("count", std::to_string(r.count));
    put("made", std::to_string(r.made));
    put("copies", std::to_string(r.copies));
    put("quantity", std::to_string(r.quantity));
    put("graded", r.graded ? "1" : "0");
    put("odds", std::format("{}\t{}\t{}\t{}", r.odds.flawed, r.odds.standard, r.odds.fine, r.odds.exceptional), true);
    if (r.sockets[0] < 1.0) {
        put("sockets", std::format("{}\t{}\t{}\t{}", r.sockets[0], r.sockets[1], r.sockets[2], r.sockets[3]), true);
    }
    put("extra", std::format("{}", r.extra));
    for (const MaterialStack& m : r.materials) {
        put("material", std::format("{}\t{}", flat(m.resource_id), m.amount), true);
    }
    for (const std::string& m : r.modules) put("module", m);
    for (const FactoryOutput& m : r.module_stock) {
        if (m.count > 0) put("stock", std::format("{}\t{}\t{}\t{}", flat(m.item), m.grade, m.count, flat(m.json)), true);
    }
    put("json", r.json);
    put("json_top", r.json_top);
    if (r.quality >= 0) put("quality", std::format("{}", r.quality));
    put("progress", std::format("{}", r.progress));
    return out;
}

FactoryRun parse_factory_run(std::string_view text) {
    FactoryRun r;
    for (std::string_view line : split_lines(text)) {
        const std::vector<std::string_view> f = split_tabs(line);
        if (f.size() < 2) continue;
        const std::string_view key = f[0];
        const std::string value(f[1]);
        if (key == "preset") r.preset = value;
        else if (key == "schematic") r.schematic = value;
        else if (key == "item") r.item = value;
        else if (key == "mark") r.mark = int(number(value));
        else if (key == "count") r.count = int(number(value));
        else if (key == "made") r.made = int(number(value));
        else if (key == "copies") r.copies = std::max(1, int(number(value)));
        else if (key == "quantity") r.quantity = std::max(1, int(number(value)));
        else if (key == "graded") r.graded = value == "1";
        else if (key == "odds" && f.size() >= 5) {
            r.odds = {number(f[1]), number(f[2]), number(f[3]), number(f[4])};
        } else if (key == "sockets" && f.size() >= 5) {
            r.sockets = {number(f[1]), number(f[2]), number(f[3]), number(f[4])};
        } else if (key == "extra") r.extra = number(value);
        else if (key == "material" && f.size() >= 3) r.materials.push_back({value, int64_t(number(f[2]))});
        else if (key == "module" && !value.empty()) r.modules.push_back(value);
        else if (key == "stock" && f.size() >= 5 && !value.empty()) {
            r.module_stock.push_back({value, int(number(f[2])), 0, 1, std::string(f[4]), int(number(f[3]))});
        }
        else if (key == "json") r.json = value;
        else if (key == "json_top") r.json_top = value;
        else if (key == "quality") r.quality = number(value);
        else if (key == "progress") r.progress = number(value);
    }
    return r;
}

std::string factory_output_text(const std::vector<FactoryOutput>& output) {
    std::string out;
    for (const FactoryOutput& o : output) {
        if (o.count <= 0) continue;
        out += std::format("{}\t{}\t{}\t{}\t{}\t{}\n", flat(o.item), o.grade, o.mark, o.quantity, o.count, flat(o.json));
    }
    return out;
}

std::vector<FactoryOutput> parse_factory_output(std::string_view text) {
    std::vector<FactoryOutput> out;
    for (std::string_view line : split_lines(text)) {
        const std::vector<std::string_view> f = split_tabs(line);
        if (f.size() < 6 || f[0].empty()) continue;
        FactoryOutput o{std::string(f[0]), int(number(f[1])), int(number(f[2])), std::max(1, int(number(f[3]))),
                        std::string(f[5]), int(number(f[4]))};
        if (o.count > 0) out.push_back(std::move(o));
    }
    return out;
}

double structure_maintenance(const StructureType& type, int grade) {
    constexpr double by_grade[] = {1.15, 1.0, 0.9, 0.75, 0.75};
    return type.maintenance * by_grade[std::clamp(grade, 0, 4)];
}

double structure_maintenance(const StructureType& type, const PlacedStructure& s) {
    return structure_maintenance(type, s.grade) * structure_mark(s, "upkeep");
}

bool accrue_upkeep(PlacedStructure& s, double rate, int64_t now) {
    if (s.owner == 0 || s.state == StructureState::building || now <= s.accrued_at) return false;
    const double hours = double(now - s.accrued_at) / 3600.0;
    s.accrued_at = now;
    if (rate <= 0 || s.state == StructureState::condemned) return true;
    const double due = rate * hours;
    if (s.pool >= due) {
        s.pool -= due;
        return true;
    }
    // The pool ran dry part way: the rest of the time, its condition falls.
    const double unpaid_hours = (due - s.pool) / rate;
    s.pool = 0;
    s.condition = std::max(0.0, s.condition - condition_loss_per_day * unpaid_hours / 24.0);
    if (s.condition <= 1e-9) {
        s.condition = 0;
        s.state = StructureState::condemned;
        s.condemned_at = now;
    }
    return true;
}

double repair_cost(double rate, double condition) {
    return rate * 24 * 7 * repair_week_share * std::clamp(1.0 - condition, 0.0, 1.0);
}

double pay_upkeep(PlacedStructure& s, double rate, double credits) {
    if (credits <= 0) return 0;
    double repairs = 0;
    if (s.condition < 1) {
        const double whole = repair_cost(rate, s.condition);
        repairs = std::min(credits, whole);
        s.condition = whole > 0 ? std::min(1.0, s.condition + (1.0 - s.condition) * repairs / whole) : 1.0;
        if (repairs >= whole) s.condition = 1;
        credits -= repairs;
    }
    if (s.state == StructureState::condemned && s.condition >= 1) {
        s.state = StructureState::standing;
        s.condemned_at = 0;
    }
    s.pool = std::min(max_structure_pool, s.pool + credits);
    return repairs;
}

int lots_used(const StructureBook& book, const std::vector<PlacedStructure>& structures, uint64_t owner) {
    int lots = 0;
    for (const PlacedStructure& s : structures) {
        if (s.owner != owner || owner == 0 || s.type < 0 || size_t(s.type) >= book.types().size()) continue;
        const StructureType& t = book.types()[size_t(s.type)];
        if (t.kind != StructureKind::civic) lots += t.lots;
    }
    return lots;
}

Heightfield::Area apply_structures(const World& world, const StructureBook& book,
                                   const std::vector<PlacedStructure>& placed) {
    std::vector<StructureCollision> collisions;
    std::vector<TerrainPatch> patches;
    collisions.reserve(placed.size());
    patches.reserve(placed.size());
    for (const PlacedStructure& s : placed) {
        if (s.type < 0 || size_t(s.type) >= book.types().size()) continue;
        const StructureType& type = book.types()[size_t(s.type)];
        collisions.push_back(structure_collision(type, s.placement, s.id));
        if (type.hover <= 0) patches.push_back(structure_patch(type, s.placement));  // (a city ship's ground stays as it is)
    }
    world.set_structures(std::move(collisions));
    return world.terrain().set_patches(std::move(patches));
}

} // namespace swbfo::core
