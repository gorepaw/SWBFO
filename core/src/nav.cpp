#include "swbfo/core/nav.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <exception>
#include <limits>
#include <numbers>
#include <queue>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include "swbfo/core/world.h"

namespace swbfo::core {

// A tile's cells, rows along +Z, and their surfaces: cell i's are
// [first[i], first[i + 1]), top down. Then the search scratch space for the
// surfaces: `visit` says which search last touched one; g, parent and closed
// are only meaningful when it's the current one. And where a soldier on
// each lands stepping each of the 8 ways (land_from), as found: the
// surface's place in the cell there, -1 none, -2 not looked yet (made when
// first wanted). Shared: the ground is its store's tile (copied from it, or
// the one it took), whose landings it shares (`landings`, once looked up).
struct NavGrid::Tile {
    static constexpr int count = tile_size * tile_size;
    std::array<uint16_t, count + 1> first{};
    std::vector<float> height;
    std::vector<uint8_t> flags;
    std::vector<uint16_t> cell;  // each surface's cell (its index in the tile)
    std::vector<float> g;
    std::vector<int64_t> parent;
    std::vector<uint32_t> visit;
    std::vector<uint8_t> closed;
    std::vector<int8_t> lands;
    bool shared = false;
    std::atomic<int8_t>* landings = nullptr;
};

// Shared ground (NavGrid::share): what the grids sharing it have alike
// (empty: none has shared it yet), each tile as worked out (ground only, no
// scratch space), where each tile's surfaces land each way (Tile::lands)
// as any grid found it (read and written by several at once, without a
// lock: an answer is the same whoever finds it), the climbs found, and the
// guide's own store.
class NavGrid::Store {
public:
    std::mutex mutex;
    std::vector<double> likeness;
    std::vector<std::shared_ptr<const Tile>> tiles;
    std::unique_ptr<std::atomic<std::atomic<int8_t>*>[]> landings;
    std::unordered_map<uint64_t, bool> climbs;
    std::shared_ptr<Store> guide;

    ~Store() {
        for (size_t i = 0; landings && i < tiles.size(); ++i) {
            delete[] landings[i].load();
        }
    }
    // Tile `index`'s landings (made, none found yet, if they weren't).
    std::atomic<int8_t>* landings_of(size_t index) {
        std::atomic<int8_t>* known = landings[index].load(std::memory_order_acquire);
        if (known != nullptr) {
            return known;
        }
        const size_t count = find(index)->height.size() * 8;
        auto* made = new std::atomic<int8_t>[count];
        for (size_t i = 0; i < count; ++i) {
            made[i].store(-2, std::memory_order_relaxed);
        }
        if (landings[index].compare_exchange_strong(known, made, std::memory_order_acq_rel)) {
            return made;
        }
        delete[] made;  // (another grid's came first)
        return known;
    }

    std::shared_ptr<const Tile> find(size_t index) {
        std::lock_guard lock(mutex);
        return index < tiles.size() ? tiles[index] : nullptr;
    }
    // Whether it took it (it hadn't one).
    bool put(size_t index, const Tile& built) {
        auto ground = std::make_shared<Tile>();
        ground->first = built.first;
        ground->height = built.height;
        ground->flags = built.flags;
        ground->cell = built.cell;
        for (uint8_t& f : ground->flags) {
            f &= uint8_t(~pocket_bit);
        }
        std::lock_guard lock(mutex);
        if (index < tiles.size() && !tiles[index]) {
            tiles[index] = std::move(ground);
            return true;
        }
        return false;
    }
};

namespace {

// A tile's search scratch space, for its surfaces.
void add_scratch(std::vector<float>& g, std::vector<int64_t>& parent, std::vector<uint32_t>& visit,
                 std::vector<uint8_t>& closed, size_t nodes) {
    g.resize(nodes);
    parent.resize(nodes);
    visit.assign(nodes, 0);
    closed.resize(nodes);
}

// The part of a battlefield the grid needs: where soldiers may be.
Battlefield area_of(const Battlefield& field) {
    Battlefield area;
    area.min_x = field.min_x;
    area.min_z = field.min_z;
    area.max_x = field.max_x;
    area.max_z = field.max_z;
    area.boundaries = field.boundaries;
    area.capital_ships = field.capital_ships;  // Orbital Assault's: aboard is in bounds
    area.death_regions = field.death_regions;
    area.damage_regions = field.damage_regions;
    return area;
}

int local(int x, int z, int size_bits) {
    const int mask = (1 << size_bits) - 1;
    return ((z & mask) << size_bits) | (x & mask);
}

// How far above the terrain the grid looks for surfaces (an Ewok village's
// walkways, a bridge).
constexpr double headroom = 80;
// How far off the end's height a straight line may arrive.
constexpr double feet_slack = 0.3;
// What the grid leaves off a step: cells are coarse, so a lip it takes for
// a step might be a little higher where a soldier crosses it.
constexpr double step_margin = 0.1;

// A surface's tests (NavGrid::build's, for a cell's middle at x z; and
// NavGrid::stands'): `open` going in is what the battlefield says (in
// bounds, out of death regions). Whether it's walkable, and at an edge.
struct SurfaceLook {
    bool open = false;
    bool edge = false;
};
SurfaceLook look_at_surface(const World& world, double x, double z, const World::Ground& ground, const MoveParams& move,
                            double radius, double min_normal_y, double cell, bool look_inside, double inside_reach,
                            bool open) {
    const double steepest_y = std::cos(move.max_slope_degrees * std::numbers::pi / 180);  // movement's
    open = open && ground.normal.y >= min_normal_y;
    if (open) {
        // No wall within the (widened) body...
        open = !world.overlaps_walls({x, ground.height, z}, radius, move.height, move.step_up);
    }
    if (open) {
        // ...and nothing over it, between knees and head (inside a
        // rock or a trunk, under a low branch).
        open = !world.raycast({x, ground.height + move.headroom, z}, {x, ground.height + move.step_up, z});
    }
    // ...nor anywhere a soldier's middle passes going on to the next
    // cells: movement stops one stepping under a floor too high to
    // step onto and too low to duck under (a rail's coping along
    // Naboo's terraces, narrower than a cell).
    // (On a coarse grid, a guide's, as near as on a fine one: a cell
    // across round, the rails along Tyrena's high bridge shut it.)
    for (int k = 0; open && k < 8; ++k) {
        const double angle = k * std::numbers::pi / 4, r = std::min(cell, 0.5) * 0.6;
        open = !world.floor_between(x + r * std::cos(angle), z + r * std::sin(angle), ground.height + move.step_up,
                                    ground.height + move.headroom);
    }
    if (open && look_inside) {
        // ...and not shut inside a model (the ground under a stepped
        // pyramid): no one gets in, and a way that drops in from its
        // top lands on it instead. (Not on a guide: the slowest of
        // these to work out, and its routes are walked out on the
        // fine grid, which looks.)
        open = !world.inside_solid({x, ground.height + 1, z}, inside_reach);
    }
    // At an edge: more than a step down within the (widened) body's
    // reach, all around. And no ground there rising steeper than a
    // soldier walks up: movement stops one stepping onto it, as one
    // straying off a route at the foot of a hillside does (by
    // Geonosis's hangar door).
    bool edge = false;
    for (int k = 0; open && k < 8; ++k) {
        const double angle = k * std::numbers::pi / 4;
        const World::Ground beside =
            world.ground_at(x + radius * std::cos(angle), z + radius * std::sin(angle), ground.height, move.step_up);
        edge = edge || beside.height < ground.height - move.step_up;
        open = beside.on_floor || beside.height <= ground.height || beside.normal.y >= steepest_y;
    }
    return {open, edge};
}

} // namespace

NavGrid::NavGrid(const World& world, const Battlefield& field, const MoveParams& move)
    : NavGrid(world, field, move, Settings{}) {}

NavGrid::NavGrid(const World& world, const Battlefield& field, const MoveParams& move, const Settings& settings)
    : world_(world), move_(move), settings_(settings), barriers_(field.barriers), area_(area_of(field)) {
    max_rise_ = std::tan(slope_degrees() * std::numbers::pi / 180);
    // The battlefield's bounds, within the terrain (and within reason, for
    // a battlefield without bounds on a world without terrain).
    // (From far out, to the terrain's edges wherever it lies: a Galaxies
    // city's is thousands of meters from the origin.)
    constexpr double far = 4096, beyond = 1e9;
    Vec3 low = world.clamp({-beyond, 0, -beyond}), high = world.clamp({beyond, 0, beyond});
    if (world.terrain().empty()) {
        low = {-far, 0, -far};
        high = {far, 0, far};
    }
    double min_x = std::max(field.min_x, low.x), max_x = std::min(field.max_x, high.x);
    double min_z = std::max(field.min_z, low.z), max_z = std::min(field.max_z, high.z);
    // And Orbital Assault's capital ships, out past the ground's bounds:
    // soldiers walk from a hangar's spawns to its pads, and boarders inside.
    for (const CapitalShip& ship : field.capital_ships) {
        for (int corner = 0; corner < 8; ++corner) {
            const Vec3 p = ship.place({corner & 1 ? ship.box_max.x : ship.box_min.x, ship.box_min.y,
                                       corner & 2 ? ship.box_max.z : ship.box_min.z});
            min_x = std::min(min_x, std::max(p.x, low.x));
            max_x = std::max(max_x, std::min(p.x, high.x));
            min_z = std::min(min_z, std::max(p.z, low.z));
            max_z = std::max(max_z, std::min(p.z, high.z));
        }
    }
    x0_ = min_x;
    z0_ = min_z;
    width_ = std::max(0, int(std::ceil((max_x - min_x) / settings_.cell)));
    depth_ = std::max(0, int(std::ceil((max_z - min_z) / settings_.cell)));
    tiles_x_ = (width_ + tile_size - 1) >> tile_bits;
    tiles_z_ = (depth_ + tile_size - 1) >> tile_bits;
    tiles_.resize(size_t(tiles_x_) * size_t(tiles_z_));
}

NavGrid::~NavGrid() = default;

void NavGrid::forget(double min_x, double max_x, double min_z, double max_z) const {
    // A body's width and clearance around it change too.
    const double margin = move_.radius + settings_.clearance + settings_.cell * 2;
    const Cell low = cell_at({min_x - margin, 0, min_z - margin});
    const Cell high = cell_at({max_x + margin, 0, max_z + margin});
    for (int tz = std::max(0, low.z >> tile_bits); tz <= std::min(tiles_z_ - 1, high.z >> tile_bits); ++tz) {
        for (int tx = std::max(0, low.x >> tile_bits); tx <= std::min(tiles_x_ - 1, high.x >> tile_bits); ++tx) {
            tiles_[size_t(tz) * size_t(tiles_x_) + size_t(tx)].reset();
        }
    }
    std::erase_if(built_indices_, [&](size_t idx) { return !tiles_[idx]; });
    for (const size_t idx : built_indices_) {
        for (uint8_t& f : tiles_[idx]->flags) {
            f &= uint8_t(~pocket_bit);
        }
        tiles_[idx]->lands.clear();  // (some into tiles worked out again)
        tiles_[idx]->shared = false;
        tiles_[idx]->landings = nullptr;
    }
    climbs_.clear();
    leads_back_.clear();
    store_.reset();  // (the others' ground is the old ground)
    if (guide_) guide_->forget(min_x, max_x, min_z, max_z);
    if (apart_) {
        // Asked for again, as they're wanted.
        std::lock_guard lock(apart_mutex_);
        std::fill(asked_.begin(), asked_.end(), uint8_t(0));
        wanted_.clear();
    }
}

void NavGrid::build_apart() const {
    apart_ = true;
    store_.reset();
    asked_.assign(tiles_.size(), 0);
}

void NavGrid::want_tile(size_t index) const {
    std::lock_guard lock(apart_mutex_);
    if (!asked_[index]) {
        asked_[index] = 1;
        wanted_.push_back(index);
    }
}

std::vector<size_t> NavGrid::take_wanted() const {
    std::lock_guard lock(apart_mutex_);
    return std::exchange(wanted_, {});
}

void NavGrid::want(double min_x, double max_x, double min_z, double max_z) const {
    if (!apart_) {
        return;
    }
    const Cell low = cell_at({min_x, 0, min_z});
    const Cell high = cell_at({max_x, 0, max_z});
    for (int tz = std::max(0, low.z >> tile_bits); tz <= std::min(tiles_z_ - 1, high.z >> tile_bits); ++tz) {
        for (int tx = std::max(0, low.x >> tile_bits); tx <= std::min(tiles_x_ - 1, high.x >> tile_bits); ++tx) {
            const size_t index = size_t(tz) * size_t(tiles_x_) + size_t(tx);
            if (!tiles_[index]) {
                want_tile(index);
            }
        }
    }
}

NavGrid::Built NavGrid::built_tile(size_t index) const {
    Built built;
    built.index = index;
    if (index >= tiles_.size() || apart_) {
        return built;
    }
    const int tx = int(index % size_t(tiles_x_)), tz = int(index / size_t(tiles_x_));
    const Tile& from = tile(tx << tile_bits, tz << tile_bits);
    // The ground, without what this grid's searches left on it.
    auto copy = std::make_shared<Tile>();
    copy->first = from.first;
    copy->height = from.height;
    copy->flags = from.flags;
    copy->cell = from.cell;
    for (uint8_t& f : copy->flags) {
        f &= uint8_t(~pocket_bit);
    }
    built.tile = std::move(copy);
    return built;
}

void NavGrid::install(Built built) const {
    if (!built.tile || built.index >= tiles_.size()) {
        return;
    }
    auto& slot = tiles_[built.index];
    if (slot) {
        return;  // it has it
    }
    slot = std::make_unique<Tile>(std::move(*built.tile));
    built_indices_.push_back(built.index);
    ++built_;
}

NavGrid::Cell NavGrid::cell_at(Vec3 p) const {
    return {int(std::floor((p.x - x0_) / settings_.cell)), int(std::floor((p.z - z0_) / settings_.cell))};
}

Vec3 NavGrid::center(int x, int z) const {
    return {x0_ + (x + 0.5) * settings_.cell, 0, z0_ + (z + 0.5) * settings_.cell};
}

NavGrid::Tile& NavGrid::tile(int x, int z) const {
    const int tx = x >> tile_bits, tz = z >> tile_bits;
    const size_t idx = size_t(tz) * size_t(tiles_x_) + size_t(tx);
    auto& slot = tiles_[idx];
    if (!slot && apart_) {
        // Worked out apart: no ground here until it's handed over.
        want_tile(idx);
        static Tile none;
        return none;
    }
    if (!slot) {
        slot = std::make_unique<Tile>();
        if (const std::shared_ptr<const Tile> ground = store_ ? store_->find(idx) : nullptr) {
            slot->first = ground->first;
            slot->height = ground->height;
            slot->flags = ground->flags;
            slot->cell = ground->cell;
            slot->shared = true;
        } else {
            build(*slot, tx, tz);
            ++worked_out_;
            if (store_) {
                slot->shared = store_->put(idx, *slot);
            }
        }
        add_scratch(slot->g, slot->parent, slot->visit, slot->closed, slot->height.size());
        built_indices_.push_back(idx);
        ++built_;
    }
    return *slot;
}

std::shared_ptr<NavGrid::Store> NavGrid::make_store() { return std::make_shared<Store>(); }

std::vector<double> NavGrid::likeness() const {
    std::vector<double> out{x0_,
                            z0_,
                            double(width_),
                            double(depth_),
                            settings_.cell,
                            settings_.clearance,
                            settings_.slope_margin,
                            settings_.inside_reach,
                            move_.radius,
                            move_.height,
                            move_.step_up,
                            move_.headroom,
                            move_.max_slope_degrees,
                            move_.run_speed,
                            move_.ground_accel,
                            move_.gravity,
                            area_.min_x,
                            area_.max_x,
                            area_.min_z,
                            area_.max_z,
                            double(area_.boundaries.size()),
                            double(area_.capital_ships.size()),
                            double(area_.death_regions.size()),
                            double(area_.damage_regions.size()),
                            double(barriers_.size())};
    for (const Barrier& b : barriers_) {
        for (const Vec3& c : b.corners) {
            out.push_back(c.x);
            out.push_back(c.z);
        }
    }
    return out;
}

bool NavGrid::share(std::shared_ptr<Store> store) const {
    if (store && !apart_) {
        const std::vector<double> mine = likeness();
        std::lock_guard lock(store->mutex);
        if (store->likeness.empty()) {
            store->likeness = mine;
            store->tiles.resize(tiles_.size());
            store->landings = std::make_unique<std::atomic<std::atomic<int8_t>*>[]>(tiles_.size());
        } else if (store->likeness != mine) {
            store.reset();  // another kind of grid's
        }
    } else {
        store.reset();
    }
    if (store != store_) {
        for (const size_t idx : built_indices_) {  // (another store's ground, or none)
            tiles_[idx]->shared = false;
            tiles_[idx]->landings = nullptr;
        }
    }
    store_ = std::move(store);
    if (guide_) {
        guide_->share(guide_store());
    }
    return store_ != nullptr;
}

std::shared_ptr<NavGrid::Store> NavGrid::guide_store() const {
    if (!store_) {
        return nullptr;
    }
    std::lock_guard lock(store_->mutex);
    if (!store_->guide) {
        store_->guide = make_store();
    }
    return store_->guide;
}

NavGrid& NavGrid::guide() const {
    if (!guide_) {
        Settings coarse = settings_;
        coarse.cell = guide_cell;
        Battlefield ground = area_;
        ground.barriers = barriers_;
        guide_ = std::make_unique<NavGrid>(world_, ground, move_, coarse);
        guide_->share(guide_store());
    }
    return *guide_;
}

NavGrid::Tile& NavGrid::tile_of(Node node) const {
    return *tiles_[size_t(node >> node_bits)];  // built: its node was handed out
}

float NavGrid::height(Node node) const {
    return tile_of(node).height[size_t(node & ((1 << node_bits) - 1))];
}

uint8_t NavGrid::flags(Node node) const {
    return node < 0 ? 0 : tile_of(node).flags[size_t(node & ((1 << node_bits) - 1))];
}

NavGrid::Cell NavGrid::cell_of(Node node) const {
    const int64_t index = node >> node_bits;
    const int i = tile_of(node).cell[size_t(node & ((1 << node_bits) - 1))];
    return {int((index % tiles_x_) << tile_bits) + (i & (tile_size - 1)),
            int((index / tiles_x_) << tile_bits) + (i >> tile_bits)};
}

void NavGrid::build(Tile& tile, int tile_x, int tile_z) const {
    const double cell = settings_.cell;
    const double radius = move_.radius + settings_.clearance;
    const double min_normal_y = std::cos(slope_degrees() * std::numbers::pi / 180);
    // The barriers reaching into this tile.
    const double low_x = x0_ + tile_x * tile_size * cell, high_x = low_x + tile_size * cell;
    const double low_z = z0_ + tile_z * tile_size * cell, high_z = low_z + tile_size * cell;
    std::vector<const Barrier*> barriers;
    for (const Barrier& b : barriers_) {
        double bx0 = b.corners[0].x, bx1 = bx0, bz0 = b.corners[0].z, bz1 = bz0;
        for (const Vec3& c : b.corners) {
            bx0 = std::min(bx0, c.x);
            bx1 = std::max(bx1, c.x);
            bz0 = std::min(bz0, c.z);
            bz1 = std::max(bz1, c.z);
        }
        if (bx1 >= low_x && bx0 <= high_x && bz1 >= low_z && bz0 <= high_z) {
            barriers.push_back(&b);
        }
    }
    for (int i = 0; i < Tile::count; ++i) {
        tile.first[size_t(i)] = uint16_t(tile.height.size());
        const int x = (tile_x << tile_bits) + (i & (tile_size - 1)), z = (tile_z << tile_bits) + (i >> tile_bits);
        if (!inside(x, z)) {
            continue;
        }
        const Vec3 c = center(x, z);
        const bool on_field = area_.contains(c);
        bool in_barrier = false;
        for (const Barrier* b : barriers) {
            in_barrier = in_barrier || b->contains(c);
        }
        // The surfaces from the top down: each the highest below the last
        // with room for a body over it.
        // From well over the terrain, or over everything built (a map without
        // terrain, its ground out of sight far below: the Death Star).
        double probe = std::max(world_.terrain().height_at(c.x, c.z) + headroom, world_.top() + move_.step_up);
        for (int layer = 0; layer < max_layers; ++layer) {
            const World::Ground ground = world_.ground_at(c.x, c.z, probe, move_.step_up);
            if (ground.height > probe + move_.step_up + 1e-6 || ground.height < -1e8) {
                break;  // nothing more below (the terrain's under us, or a hole)
            }
            // (Aboard a capital ship, Orbital Assault's, at its deck's height:
            // the cell's middle at the ground is outside its box.)
            const bool here = on_field || (!area_.capital_ships.empty() &&
                                           area_.contains({c.x, ground.height + 1, c.z}));
            const SurfaceLook look =
                look_at_surface(world_, c.x, c.z, ground, move_, radius, min_normal_y, cell, cell < guide_cell,
                                settings_.inside_reach, here && !area_.harmful({c.x, ground.height, c.z}));
            const bool open = look.open, edge = look.edge;
            // A coarse grid's (a guide's, guide_cell across): deep water
            // anywhere in the cell (its corners, at this surface), not only at
            // its middle, or its route steps from rock to rock across a river
            // (Tyrena's) that a fine grid swims.
            bool wet = ground.water;
            for (int k = 0; !wet && cell >= guide_cell && k < 4; ++k) {
                const double half = cell * 0.5;
                wet = world_.ground_at(c.x + (k & 1 ? half : -half), c.z + (k & 2 ? half : -half), ground.height,
                                       move_.step_up)
                          .water;
            }
            tile.height.push_back(float(ground.height));
            tile.flags.push_back(uint8_t((open ? walkable_bit : 0) | (in_barrier ? barrier_bit : 0) |
                                         (edge ? edge_bit : 0) | (wet ? water_bit : 0)));
            tile.cell.push_back(uint16_t(i));
            probe = ground.height - move_.headroom - move_.step_up;
            if (ground.water) {
                // Under deep water: nothing until under its bed (a cave
                // beneath the lake: Lok's pirate hideout).
                probe = std::min(probe, world_.terrain().height_at(c.x, c.z) - World::under_bed -
                                            move_.step_up - 0.01);
            }
        }
    }
    tile.first[Tile::count] = uint16_t(tile.height.size());
}

NavGrid::Node NavGrid::land(int x, int z, float from, Cell source) const {
    if (!inside(x, z)) {
        return -1;
    }
    const int tx = x >> tile_bits, tz = z >> tile_bits;
    const Tile& t = tile(x, z);
    const int i = local(x, z, tile_bits);
    const double distance = settings_.cell * std::hypot(x - source.x, z - source.z);
    for (int n = t.first[size_t(i)]; n < t.first[size_t(i) + 1]; ++n) {
        const double h = double(t.height[size_t(n)]);
        const double rise = h - double(from);
        const double step = move_.step_up - step_margin;
        if (rise < -move_.step_up && distance > 0) {
            // A drop: over the edge at the height it's leaving (past no
            // railing or wall), then down.
            const Vec3 c = center(x, z);
            if (world_.overlaps_walls({c.x, double(from), c.z}, move_.radius + settings_.clearance, move_.height,
                                      move_.step_up)) {
                return -1;
            }
            // Not onto an edge: a soldier dropping carries on a little, and
            // off a ledge's lip (Utapau's walkway under a deck's slanting
            // edge, a hand's breadth wide where the route dropped).
            if (t.flags[size_t(n)] & edge_bit) {
                return -1;
            }
            // Through a gap a body falls through: on past the cell's middle,
            // and to either side, nothing to stand on at the height it
            // leaves (a crack between Kamino's walkway and a pod's floor,
            // narrower than a soldier, is no way down).
            const Vec3 s = center(source.x, source.z);
            const double run = std::hypot(c.x - s.x, c.z - s.z);
            const Vec3 on{(c.x - s.x) / run, 0, (c.z - s.z) / run};
            for (const Vec3 off : {on, Vec3{-on.z, 0, on.x}, Vec3{on.z, 0, -on.x}}) {
                const Vec3 p = c + off * move_.radius;
                if (world_.ground_at(p.x, p.z, double(from), move_.step_up).height >= double(from) - move_.step_up) {
                    return -1;
                }
            }
            // Room to land short of a deadly edge: falling, a soldier carries
            // on the way it went, the further the longer it falls (off a
            // deck's slanting edge onto Utapau's walkway, a meter short of its
            // far lip, it went over into the pit). On over a lower safe place
            // is no harm (Felucia's hillsides).
            const double room = 0.5 + 0.2 * (double(from) - h);
            for (double ahead = 0.5; ahead <= room + 1e-9; ahead += 0.5) {
                const Vec3 p = c + on * ahead;
                const World::Ground beyond = world_.ground_at(p.x, p.z, h, move_.step_up);
                if (beyond.height < h - move_.step_up &&
                    (beyond.height < -1e8 || area_.harmful({p.x, beyond.height, p.z}))) {
                    return -1;
                }
            }
            // Nor beside something to land on partway down: falling, a
            // soldier drifts onto it (off a Mos Eisley roof into the street,
            // a dome's steep flank beside it, where it stuck).
            constexpr double catch_reach = 0.6;  // m around where it lands
            for (int k = 0; k < 8; ++k) {
                const double angle = k * std::numbers::pi / 4;
                const Vec3 p = c + Vec3{std::cos(angle), 0, std::sin(angle)} * catch_reach;
                const double g = world_.ground_at(p.x, p.z, double(from) - move_.step_up, move_.step_up).height;
                if (g > h + move_.step_up && g < double(from) - move_.step_up) {
                    return -1;
                }
            }
            // Nor through a death region on the way down (the Death Star's
            // thin one over a chasm's floor, a lower floor beside it), nor a
            // damage region (Mustafar's lava): it falls through anything
            // lower too.
            for (double y = h; y < double(from); y += 0.5) {
                if (area_.harmful({c.x, y, c.z})) {
                    return -1;
                }
            }
        }
        if (rise <= step + 1e-3) {
            return make_node(tx, tz, n);  // the highest it can reach
        }
        if (rise > step + distance * max_rise_ || distance <= 0) {
            if (rise < move_.headroom) {
                return -1;  // too high to climb, too low to pass under: in the way
            }
            continue;  // overhead: it passes under this one
        }
        // More than a step: only up a slope, rising toward it (not onto
        // the side of a ramp or the lip of a ledge). Its height a little
        // back toward the source says how steeply.
        constexpr double back = 0.25;
        const Vec3 c = center(x, z), s = center(source.x, source.z);
        const double along = back / distance;
        const World::Ground behind =
            world_.ground_at(c.x + (s.x - c.x) * along, c.z + (s.z - c.z) * along, h, move_.step_up);
        const double slope = std::clamp((h - behind.height) / back, 0.0, max_rise_);
        // And a soldier really walks up it: between the cells' middles a
        // coarse mesh (a Wookiee tree's trunk) can be steeper than either.
        if (rise <= step + distance * slope + 1e-3 && walks_up(source, double(from), x, z, h)) {
            return make_node(tx, tz, n);
        }
        return -1;  // a lip too high to step onto: in the way
    }
    return -1;
}

NavGrid::Node NavGrid::land_from(Node source, Cell at, int dx, int dz) const {
    const int x = at.x + dx, z = at.z + dz;
    Tile& st = tile_of(source);
    const size_t s = size_t(source & ((1 << node_bits) - 1));
    if (apart_ || !inside(x, z)) {
        return land(x, z, st.height[s], at);  // (read from several threads: nothing written)
    }
    if (st.lands.empty()) {
        st.lands.assign(st.height.size() * 8, int8_t(-2));
    }
    const int way = (dz + 1) * 3 + (dx + 1);
    int8_t& known = st.lands[s * 8 + size_t(way > 4 ? way - 1 : way)];
    if (known == -1) {
        return -1;
    }
    const int tx = x >> tile_bits, tz = z >> tile_bits;
    const int i = local(x, z, tile_bits);
    if (known >= 0) {
        // (Its tile there: worked out when this was found, and not
        // forgotten since, or this would be too.)
        return make_node(tx, tz, tiles_[size_t(tz) * size_t(tiles_x_) + size_t(tx)]->first[size_t(i)] + known);
    }
    // Found by a grid sharing its store, from and into the same ground.
    std::atomic<int8_t>* theirs = nullptr;
    if (store_ && st.shared) {
        if (st.landings == nullptr) {
            st.landings = store_->landings_of(size_t(source >> node_bits));
        }
        const Tile& there = tile(x, z);
        if (there.shared) {
            theirs = &st.landings[s * 8 + size_t(way > 4 ? way - 1 : way)];
            const int8_t found = theirs->load(std::memory_order_relaxed);
            if (found != -2) {
                known = found;
                return found < 0 ? -1 : make_node(tx, tz, there.first[size_t(i)] + found);
            }
        }
    }
    const Node landed = land(x, z, st.height[s], at);
    known = landed < 0 ? int8_t(-1)
                       : int8_t(int(landed & ((1 << node_bits) - 1)) - int(tile_of(landed).first[size_t(i)]));
    if (theirs != nullptr) {
        theirs->store(known, std::memory_order_relaxed);
    }
    return landed;
}

bool NavGrid::walks_up(Cell source, double from, int x, int z, double to_height) const {
    // Remembered by the cells, the way and the starting height (1/16 m).
    const uint64_t key = (uint64_t(uint16_t(source.x)) << 48) | (uint64_t(uint16_t(source.z)) << 32) |
                         (uint64_t((x - source.x + 1) * 3 + (z - source.z + 1)) << 28) |
                         uint64_t(uint32_t(std::lround((from + 4096) * 16)) & 0x0fffffff);
    {
        std::unique_lock lock(apart_mutex_, std::defer_lock);
        if (apart_) {
            lock.lock();  // (read from several threads)
        }
        if (const auto known = climbs_.find(key); known != climbs_.end()) {
            return known->second;
        }
    }
    if (store_) {  // (not building apart: it left its store)
        std::lock_guard lock(store_->mutex);
        if (const auto known = store_->climbs.find(key); known != store_->climbs.end()) {
            climbs_.emplace(key, known->second);
            return known->second;
        }
    }
    Vec3 start = center(source.x, source.z), end = center(x, z);
    start.y = from;
    end.y = to_height;
    MoveState state;
    state.position = start;
    state.grounded = true;
    MoveInput input;
    input.forward = 127;
    bool made_it = false;
    for (int tick = 0; tick < 20 && !made_it; ++tick) {
        const Vec3 d{end.x - state.position.x, 0, end.z - state.position.z};
        input.sequence++;
        input.yaw = float(std::atan2(-d.x, -d.z));
        state = simulate_move(state, input, world_, move_, 1.0 / 30);
        made_it = std::hypot(end.x - state.position.x, end.z - state.position.z) < 0.25 &&
                  std::abs(state.position.y - to_height) < 0.3;
    }
    if (store_) {
        std::lock_guard lock(store_->mutex);
        store_->climbs.emplace(key, made_it);
    }
    std::unique_lock lock(apart_mutex_, std::defer_lock);
    if (apart_) {
        lock.lock();
    }
    climbs_.emplace(key, made_it);
    return made_it;
}

NavGrid::Node NavGrid::under(Vec3 p) const {
    // As World::ground_at: at most a step above the feet.
    const Cell c = cell_at(p);
    if (!inside(c.x, c.z)) {
        return -1;
    }
    const Tile& t = tile(c.x, c.z);
    const int i = local(c.x, c.z, tile_bits);
    const int64_t index = int64_t(c.z >> tile_bits) * tiles_x_ + (c.x >> tile_bits);
    for (int n = t.first[size_t(i)]; n < t.first[size_t(i) + 1]; ++n) {
        if (double(t.height[size_t(n)]) <= p.y + move_.step_up) {
            return (index << node_bits) | n;
        }
    }
    return -1;
}

bool NavGrid::walkable(Vec3 point) const {
    return (flags(under(point)) & walkable_bit) != 0;
}

bool NavGrid::water(Vec3 point) const {
    return (flags(under(point)) & water_bit) != 0;
}

bool NavGrid::walkable_between(double x, double z, double low, double high) const {
    const Node node = under({x, high, z});
    return (flags(node) & walkable_bit) != 0 && double(height(node)) >= low;
}

bool NavGrid::stands(const World& world, Vec3 point, const MoveParams& move) {
    return stands(world, point, move, Settings{});
}

bool NavGrid::stands(const World& world, Vec3 point, const MoveParams& move, const Settings& settings) {
    const World::Ground ground = world.ground_at(point.x, point.z, point.y, move.step_up);
    if (ground.height < -1e8 || ground.height > point.y + move.step_up + 1e-6) {
        return false;
    }
    const double min_normal_y = std::cos((move.max_slope_degrees - settings.slope_margin) * std::numbers::pi / 180);
    return look_at_surface(world, point.x, point.z, ground, move, move.radius + settings.clearance, min_normal_y,
                           settings.cell, settings.cell < guide_cell, settings.inside_reach, true)
        .open;
}

NavGrid::Node NavGrid::nearest_walkable(Vec3 p, double reach) const {
    if (const Node here = under(p); flags(here) & walkable_bit) {
        return here;
    }
    const Cell c = cell_at(p);
    const int r = int(std::ceil(reach / settings_.cell));
    // Horizontal distance, and height off by more than a step counting
    // double: a surface overhead or far below is a last resort.
    double best = std::numeric_limits<double>::infinity();
    Node found = -1;
    for (int z = c.z - r; z <= c.z + r; ++z) {
        for (int x = c.x - r; x <= c.x + r; ++x) {
            if (!inside(x, z)) {
                continue;
            }
            const Vec3 q = center(x, z);
            const double d2 = (q.x - p.x) * (q.x - p.x) + (q.z - p.z) * (q.z - p.z);
            if (d2 > reach * reach) {
                continue;
            }
            const Tile& t = tile(x, z);
            const int i = local(x, z, tile_bits);
            const int64_t index = int64_t(z >> tile_bits) * tiles_x_ + (x >> tile_bits);
            for (int n = t.first[size_t(i)]; n < t.first[size_t(i) + 1]; ++n) {
                if (!(t.flags[size_t(n)] & walkable_bit)) {
                    continue;
                }
                const double off = std::max(0.0, std::abs(double(t.height[size_t(n)]) - p.y) - move_.step_up);
                const double score = d2 + 4 * off * off;
                if (score < best) {
                    best = score;
                    found = (index << node_bits) | n;
                }
            }
        }
    }
    return found;
}

bool NavGrid::clear_line(Vec3 a, Vec3 b) const {
    if (apart_) {
        // Every tile along it that it hasn't, wanted at once (not the first
        // only, each time it's asked): not clear until they're here.
        const double length = std::hypot(b.x - a.x, b.z - a.z);
        const int steps = std::max(1, int(std::ceil(length / (settings_.cell * 0.5))));
        bool missing = false;
        size_t last = tiles_.size();
        for (int i = 0; i <= steps; ++i) {
            const double t = double(i) / steps;
            const Cell c = cell_at({a.x + (b.x - a.x) * t, 0, a.z + (b.z - a.z) * t});
            if (!inside(c.x, c.z)) {
                continue;
            }
            const size_t index = size_t(c.z >> tile_bits) * size_t(tiles_x_) + size_t(c.x >> tile_bits);
            if (index != last && !tiles_[index]) {
                want_tile(index);
                missing = true;
            }
            last = index;
        }
        if (missing) {
            return false;
        }
    }
    // From the surface a is on: not one far below (a stands on a ledge's
    // lip, past its cell's middle, or is in the air).
    Node previous = under(a);
    if (!(flags(previous) & walkable_bit) || a.y - double(height(previous)) > move_.step_up + feet_slack) {
        return false;
    }
    Cell at = cell_at(a);
    const double length = std::hypot(b.x - a.x, b.z - a.z);
    const int steps = std::max(1, int(std::ceil(length / (settings_.cell * 0.5))));
    for (int i = 1; i <= steps; ++i) {
        const double t = double(i) / steps;
        const Cell c = cell_at({a.x + (b.x - a.x) * t, 0, a.z + (b.z - a.z) * t});
        if (c.x == at.x && c.z == at.z) {
            continue;
        }
        const Node next = land_from(previous, at, c.x - at.x, c.z - at.z);
        const uint8_t f = flags(next);
        if (!(f & walkable_bit) || ((f & barrier_bit) && !(flags(previous) & barrier_bit))) {
            return false;
        }
        // Not along an edge (but onto one, at b).
        if ((f & edge_bit) && i < steps && !(c.x == cell_at(b).x && c.z == cell_at(b).z)) {
            return false;
        }
        // Water dear: not into it from dry ground (but at b), so a route
        // over a bridge isn't straightened across the river beside it.
        if (settings_.water_cost > 1 && (f & water_bit) && !(flags(previous) & water_bit) && i < steps &&
            !(c.x == cell_at(b).x && c.z == cell_at(b).z)) {
            return false;
        }
        const bool diagonal = c.x != at.x && c.z != at.z;
        if (diagonal && (!(flags(land_from(previous, at, c.x - at.x, 0)) & walkable_bit) ||
                         !(flags(land_from(previous, at, 0, c.z - at.z)) & walkable_bit))) {
            return false;
        }
        previous = next;
        at = c;
    }
    // On b's surface, not over or under it.
    return std::abs(double(height(previous)) - b.y) <= move_.step_up + feet_slack;
}

std::vector<NavGrid::Node> NavGrid::ways_from(Vec3 p, double reach, uint32_t except) const {
    const Cell c = cell_at(p);
    const int r = int(std::ceil(reach / settings_.cell));
    std::vector<std::pair<double, Node>> found;
    for (int z = c.z - r; z <= c.z + r; ++z) {
        for (int x = c.x - r; x <= c.x + r; ++x) {
            if (!inside(x, z)) {
                continue;
            }
            const Vec3 q = center(x, z);
            const double d2 = (q.x - p.x) * (q.x - p.x) + (q.z - p.z) * (q.z - p.z);
            if (d2 > reach * reach) {
                continue;
            }
            const Tile& t = tile(x, z);
            const int i = local(x, z, tile_bits);
            const int64_t index = int64_t(z >> tile_bits) * tiles_x_ + (x >> tile_bits);
            for (int n = t.first[size_t(i)]; n < t.first[size_t(i) + 1]; ++n) {
                const double h = double(t.height[size_t(n)]);
                // Not one overhead (the top of the root it's under).
                if ((t.flags[size_t(n)] & walkable_bit) && (except == 0 || t.visit[size_t(n)] != except) &&
                    h <= p.y + move_.step_up) {
                    found.push_back({d2 + 4 * (h - p.y) * (h - p.y), (index << node_bits) | n});
                }
            }
        }
    }
    std::sort(found.begin(), found.end());
    std::vector<Node> out;
    for (const auto& [score, node] : found) {
        const Cell nc = cell_of(node);
        Vec3 q = center(nc.x, nc.z);
        q.y = height(node);
        // Nothing in the way: a root's flank, a rock (but out through one
        // it's inside of, as movement lets it).
        const auto clear = [&](double up) { return !world_.walk_blocked(p + Vec3{0, up, 0}, q + Vec3{0, up, 0}); };
        if (clear(0.6) && clear(1.2)) {
            out.push_back(node);
        }
    }
    return out;
}

bool NavGrid::leads_back(Vec3 from, Vec3 landing, size_t most) const {
    if (apart_) {
        throw std::logic_error("NavGrid: no searches on a grid that builds apart");
    }
    const Node up = under(from), down = under(landing);
    if (up < 0 || down < 0 || (flags(up) & pocket_bit)) {
        return true;  // nothing to go by; or in a pocket already: anywhere in it
    }
    if (flags(down) & pocket_bit) {
        return false;
    }
    const Cell c = cell_of(down);
    const uint64_t key = (uint64_t(uint32_t(c.x >> 2)) << 40) | (uint64_t(uint32_t(c.z >> 2)) << 20) |
                         uint64_t(uint32_t(int(std::floor(height(down))) + 100000) & 0xfffff);
    if (leads_back_.count(key) != 0) {
        return true;
    }
    // Back to where it stands, on its own level: not the surface nearest
    // it, which at a walkway's edge can be the roof it would drop onto.
    Vec3 back = from;
    bool level = false;
    for (const Node n : ways_from(from, 1.5, 0)) {
        if (double(height(n)) >= from.y - move_.step_up) {
            const Cell b = cell_of(n);
            back = center(b.x, b.z);
            back.y = height(n);
            level = true;
            break;
        }
    }
    if (!level) {
        return true;  // nothing to go by
    }
    bool shut_in = false;
    route(landing, back, &shut_in, most > 0 ? most : settings_.drop_expansions);
    if (!shut_in && most == 0) {  // (with `most`, it may only have looked too little)
        leads_back_.emplace(key, true);
    }
    return !shut_in;
}

std::vector<Vec3> NavGrid::find_path(Vec3 from, Vec3 to, size_t most) const {
    if (settings_.water_cost <= 1 || settings_.cell >= guide_cell) {
        return route(from, to, nullptr, most);
    }
    // Water dear: the way round to a bridge can be more than a search looks
    // at (Tyrena's river, its bridges a few hundred meters apart: the dry
    // way from a staging point to a post 250 to 700 m longer than the one
    // swum). A short look first (most routes need no more); out of
    // surfaces, found on the coarse guide and walked out on this grid; else
    // the whole search here; else as water's no dearer than ground,
    // swimming the river, not standing on its bank for good.
    constexpr size_t first_look = 30000;
    const size_t limit = most > 0 ? most : settings_.max_expansions;
    bool ran_out = false;
    std::vector<Vec3> path = route(from, to, nullptr, std::min(limit, first_look), -1, &ran_out);
    if (!ran_out) return path;
    bool guide_ran_out = false;
    if (auto guided = guided_route(from, to, limit, &guide_ran_out)) return std::move(*guided);
    // (Not where the guide, looking farther, ran out too: no quicker way
    // found here, only the same search's 300,000 surfaces again.)
    if (limit > first_look && !guide_ran_out) {
        path = route(from, to, nullptr, limit, -1, &ran_out);
        if (!ran_out) return path;
    }
    bool plain_ran_out = false;
    std::vector<Vec3> plain = route(from, to, nullptr, limit, 1.0, &plain_ran_out);
    if (!plain_ran_out && !plain.empty()) return plain;
    return path;
}

std::optional<std::vector<Vec3>> NavGrid::guided_route(Vec3 from, Vec3 to, size_t most, bool* ran_out_too) const {
    guide();
    // (Its route's corners, straight lines between them clear on its cells:
    // stretches this grid walks out with little search, a long one in
    // pieces.)
    constexpr double longest = 100;     // m a stretch
    constexpr double near_enough = 4;   // m from a corner (or the goal) a stretch (or the guide) may end
    constexpr size_t leg_most = 40000;  // surfaces a stretch's search looks at
    // (Its cells four times the size, it looks farther out for the same
    // surfaces, and twice as many again: Keren's way round by a bridge runs
    // 1 to 1.4 km out of a straight line. Four times as many found no more
    // and took twice as long, 25 s for Coronet's first far post.)
    bool ran_out = false;
    const std::vector<Vec3> rough = guide_->route(from, to, nullptr, most * 2, -1, &ran_out);
    *ran_out_too = ran_out;
    if (ran_out || rough.empty() || std::hypot(rough.back().x - to.x, rough.back().z - to.z) > near_enough) {
        return std::nullopt;
    }
    // Where its stretches end: each corner (the last the goal itself), a
    // long way to one in pieces.
    std::vector<Vec3> aims;
    Vec3 previous = from;
    for (size_t i = 0; i < rough.size(); ++i) {
        const Vec3 corner = i + 1 == rough.size() ? to : rough[i];
        const int pieces = std::max(1, int(std::ceil(std::hypot(corner.x - previous.x, corner.z - previous.z) / longest)));
        for (int k = 1; k <= pieces; ++k) {
            aims.push_back(k == pieces ? corner : previous + (corner - previous) * (double(k) / pieces));
        }
        previous = corner;
    }
    const auto reaches = [&](const std::vector<Vec3>& leg, Vec3 aim) {
        return !leg.empty() && std::hypot(leg.back().x - aim.x, leg.back().z - aim.z) <= near_enough;
    };
    std::vector<Vec3> path;
    Vec3 at = from;
    for (size_t j = 0; j < aims.size();) {
        // (Near is enough: a corner of the guide's can be a little way from
        // anywhere this grid walks, by a wall. One it can't reach at all, dry
        // or swum (the guide's bigger cells saw a gap these don't), passed
        // by for the next; Coronet's posts took 15 to 40 s when that sent
        // it back to the whole search.)
        constexpr size_t skips = 2;
        std::vector<Vec3> leg;
        size_t reached = aims.size();
        for (size_t k = j; k < std::min(aims.size(), j + 1 + skips) && reached == aims.size(); ++k) {
            leg = route(at, aims[k], nullptr, std::min(most, leg_most));
            if (!reaches(leg, aims[k])) {
                // Not walked out dry (the guide swims here): that stretch
                // swum, as the guide has it.
                leg = route(at, aims[k], nullptr, std::min(most, leg_most), 1.0);
            }
            if (reaches(leg, aims[k])) reached = k;
        }
        if (reached == aims.size()) {
            return std::nullopt;
        }
        at = leg.back();
        path.insert(path.end(), leg.begin(), leg.end());
        j = reached + 1;
    }
    return path;
}

bool NavGrid::walks_to(Vec3 from, Vec3 to, size_t most) const {
    bool walks = false;
    route(from, to, nullptr, most, -1, nullptr, &walks);
    return walks;
}

std::vector<Vec3> NavGrid::route(Vec3 from, Vec3 to, bool* shut_in, size_t most, double water_cost,
                                 bool* ran_out, bool* walks) const {
    if (water_cost < 0) water_cost = settings_.water_cost;
    if (ran_out != nullptr) *ran_out = false;
    if (walks != nullptr) *walks = false;
    if (apart_) {
        throw std::logic_error("NavGrid: no searches on a grid that builds apart");
    }
    // Where it stands on the grid: the surface under it, or, off the grid
    // (pushed under a root, say), the nearest it can walk straight onto.
    Node start = under(from);
    if (!(flags(start) & walkable_bit)) {
        const std::vector<Node> ways = ways_from(from, 1.5, 0);
        start = !ways.empty() ? ways.front() : nearest_walkable(from, 1.5);
    }
    if (start < 0) {
        const std::vector<Node> ways = ways_from(from, settings_.pocket_reach, 0);
        start = !ways.empty() ? ways.front() : -1;
    }
    if (start < 0) {
        return {};
    }
    const Node goal = nearest_walkable(to, 6);
    const bool goal_walkable = goal >= 0;
    const double cell = settings_.cell;
    const Cell goal_cell = goal_walkable ? cell_of(goal) : cell_at(to);
    // Into or out of a barrier (from or to a post inside one: Hoth's CP3),
    // its cells are the way, not a way to keep off: a search costing them
    // more spreads wide first, and runs out before it gets in or out.
    const double barrier_cost =
        (flags(start) & barrier_bit) || (flags(goal) & barrier_bit) ? 1.0 : settings_.barrier_cost;
    const auto slot = [&](Node n) { return size_t(n & ((1 << node_bits) - 1)); };
    // Where a search is headed.
    struct Target {
        Node node;
        Cell cell;
        double height;
    };
    const Target to_goal{goal, goal_cell, goal_walkable ? double(height(goal)) : to.y};
    const auto estimate = [&](const Target& target, Cell c, double h) {
        // Octile distance, nudged up a hair so ties go toward the target; at
        // least the climb or drop to it (a search that can't get there ends
        // beside it, not on the hill over it).
        const double dx = std::abs(c.x - target.cell.x), dz = std::abs(c.z - target.cell.z);
        const double across = cell * (std::max(dx, dz) + (std::numbers::sqrt2 - 1) * std::min(dx, dz));
        return std::max(across, std::abs(h - target.height)) * 1.3;
    };

    // A* from `origin` to the target: it if reached, else the surface nearest
    // it. Backward, it goes against the way soldiers walk (from a surface to
    // those that step onto it), and each surface's parent is the next one on
    // toward the origin.
    struct Search {
        Node end = -1;
        bool reached = false;
        bool exhausted = false;  // it saw everything it could reach
        double left = 0;         // estimate from the end to the goal
        uint32_t stamp = 0;      // the visit stamp of what it saw
        size_t expansions = 0;   // surfaces it went on from
        Node origin = -1;
    };
    const auto search = [&](Node origin, const Target& target, bool backward, size_t limit) {
        if (++search_ == 0) {  // the stamps wrapped: forget every old search
            for (const size_t idx : built_indices_) {
                Tile* t = tiles_[idx].get();
                if (t) {
                    std::fill(t->visit.begin(), t->visit.end(), 0);
                }
            }
            search_ = 1;
        }
        const auto touch = [&](Node n) -> Tile& {
            Tile& t = tile_of(n);
            if (t.visit[slot(n)] != search_) {
                t.visit[slot(n)] = search_;
                t.g[slot(n)] = std::numeric_limits<float>::infinity();
                t.closed[slot(n)] = 0;
            }
            return t;
        };
        using Entry = std::pair<double, Node>;  // f, surface
        std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
        {
            Tile& t = touch(origin);
            t.g[slot(origin)] = 0;
            t.parent[slot(origin)] = -1;
            open.push({estimate(target, cell_of(origin), height(origin)), origin});
        }
        Search result{origin, false, false, estimate(target, cell_of(origin), height(origin)), search_};
        result.origin = origin;
        size_t& expansions = result.expansions;
        while (!open.empty()) {
            const Node current = open.top().second;
            open.pop();
            Tile& t = tile_of(current);
            if (t.closed[slot(current)]) {
                continue;
            }
            t.closed[slot(current)] = 1;
            if (current == target.node) {
                result.end = current;
                result.reached = true;
                result.left = 0;
                return result;
            }
            const Cell here = cell_of(current);
            if (const double e = estimate(target, here, t.height[slot(current)]); e < result.left) {
                result.left = e;
                result.end = current;
            }
            if (++expansions > limit) {
                return result;
            }
            const float g = t.g[slot(current)];
            const auto reach = [&](Node next, Node parent, Cell at, double step, uint8_t entered) {
                Tile& nt = touch(next);
                if (nt.closed[slot(next)]) {
                    return;
                }
                const double cost = g + step * ((entered & barrier_bit) ? barrier_cost : 1.0) *
                                            ((entered & edge_bit) ? settings_.edge_cost : 1.0) *
                                            ((entered & water_bit) ? water_cost : 1.0);
                if (cost < nt.g[slot(next)]) {
                    nt.g[slot(next)] = float(cost);
                    nt.parent[slot(next)] = parent;
                    open.push({cost + estimate(target, at, nt.height[slot(next)]), next});
                }
            };
            for (int dz = -1; dz <= 1 && backward; ++dz) {
                for (int dx = -1; dx <= 1; ++dx) {
                    // The surfaces beside it that step onto it.
                    const int px = here.x + dx, pz = here.z + dz;
                    if ((dx == 0 && dz == 0) || !inside(px, pz)) {
                        continue;
                    }
                    const bool diagonal = dx != 0 && dz != 0;
                    const double step = diagonal ? cell * std::numbers::sqrt2 : cell;
                    const Tile& pt = tile(px, pz);
                    const int i = local(px, pz, tile_bits);
                    const int64_t index = int64_t(pz >> tile_bits) * tiles_x_ + (px >> tile_bits);
                    for (int n = pt.first[size_t(i)]; n < pt.first[size_t(i) + 1]; ++n) {
                        if (!(pt.flags[size_t(n)] & walkable_bit)) {
                            continue;
                        }
                        const Node previous = (index << node_bits) | n;
                        const Cell source{px, pz};
                        if (land_from(previous, source, -dx, -dz) != current) {
                            continue;
                        }
                        if (diagonal && (!(flags(land_from(previous, source, -dx, 0)) & walkable_bit) ||
                                         !(flags(land_from(previous, source, 0, -dz)) & walkable_bit))) {
                            continue;
                        }
                        reach(previous, current, source, step, flags(current));
                    }
                }
            }
            for (int dz = -1; dz <= 1 && !backward; ++dz) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dz == 0) {
                        continue;
                    }
                    const int nx = here.x + dx, nz = here.z + dz;
                    const bool diagonal = dx != 0 && dz != 0;
                    const double step = diagonal ? cell * std::numbers::sqrt2 : cell;
                    const Node next = land_from(current, here, dx, dz);
                    const uint8_t f = flags(next);
                    if (!(f & walkable_bit)) {
                        continue;
                    }
                    // No cutting corners past a blocked cell.
                    if (diagonal && (!(flags(land_from(current, here, dx, 0)) & walkable_bit) ||
                                     !(flags(land_from(current, here, 0, dz)) & walkable_bit))) {
                        continue;
                    }
                    reach(next, current, Cell{nx, nz}, step, f);
                }
            }
        }
        result.exhausted = true;
        return result;
    };

    const size_t limit = most > 0 ? most : settings_.max_expansions;
    if (walks != nullptr) {
        if (!goal_walkable) return {};
        if (goal == start) {
            *walks = true;
            return {};
        }
        // Back from the goal to where it stands: reached, it walks there;
        // seen all that walks to the goal without it, no way in.
        const Search back = search(goal, Target{start, cell_of(start), double(height(start))}, true, limit);
        if (back.reached || back.exhausted) {
            *walks = back.reached;
            return {};
        }
        *walks = search(start, to_goal, false, limit).reached;
        return {};
    }
    Search found = search(start, to_goal, false, limit);
    if (shut_in != nullptr) {
        // All it saw, closed under walking on, without the goal: a pocket
        // (any way out of it leads into it).
        *shut_in = !found.reached && found.exhausted;
        if (*shut_in) {
            for (const size_t index : built_indices_) {
                Tile* t = tiles_[index].get();
                for (size_t n = 0; t != nullptr && n < t->visit.size(); ++n) {
                    if (t->visit[n] == found.stamp && t->closed[n]) {
                        t->flags[n] |= pocket_bit;
                    }
                }
            }
        }
        return {};
    }
    // Shut in a small pocket the grid sees no way out of, far from the goal
    // (a soldier can get where the grid says it can't: under a root it would
    // brush with its head, say): out to the nearest places nearby that
    // aren't in the pocket, the first that leads on, straight there first.
    constexpr size_t pocket_surfaces = 4000;  // 1000 m2 of half-meter cells
    if (!found.reached && found.exhausted && found.expansions < pocket_surfaces &&
        found.left > settings_.pocket_reach) {
        const std::vector<Node> outside = ways_from(from, settings_.pocket_reach, found.stamp);
        int tried = 0;
        std::vector<Cell> seen;
        for (const Node node : outside) {
            const Cell oc = cell_of(node);
            // A few, apart (not the same way out twice).
            if (std::any_of(seen.begin(), seen.end(),
                            [&](Cell s) { return std::abs(s.x - oc.x) + std::abs(s.z - oc.z) < 6; })) {
                continue;
            }
            seen.push_back(oc);
            const Search way = search(node, to_goal, false, limit);
            if (way.reached || way.left < found.left) {
                found = way;
            }
            if (found.reached || ++tried >= 4) {
                break;
            }
        }
    }
    // The surfaces back from the end (read before another search writes
    // over their parents).
    const auto chain = [&](Node end) {
        std::vector<Node> nodes;
        for (Node n = end; n >= 0; n = tile_of(n).parent[slot(n)]) {
            nodes.push_back(n);
        }
        return nodes;
    };
    std::vector<Node> back_from_end = chain(found.end);
    // Not to the bottom of a pit with no way out (the ring round the Death
    // Star's reactor's column, a drop down from its catwalks, inside CP4):
    // dropping on the way, if all a search from where it ends sees is a
    // small pocket without the way back, it ends at the surface nearest the
    // goal the first search saw outside it (their parents untouched: the
    // pocket leads nowhere else).
    bool pocketed = false;
    const bool drops = std::adjacent_find(back_from_end.begin(), back_from_end.end(), [&](Node child, Node parent) {
                           return double(height(parent)) - double(height(child)) > move_.step_up;
                       }) != back_from_end.end();
    if (drops && found.end != found.origin) {
        const Node origin = found.origin;
        const Search back =
            search(found.end, Target{origin, cell_of(origin), double(height(origin))}, false, pocket_surfaces);
        if (!back.reached && back.exhausted) {
            Node best = -1;
            double nearest = std::numeric_limits<double>::infinity();
            for (const size_t index : built_indices_) {
                const Tile* t = tiles_[index].get();
                for (size_t n = 0; t != nullptr && n < t->visit.size(); ++n) {
                    if (t->visit[n] == found.stamp && t->closed[n]) {
                        const Node node = (int64_t(index) << node_bits) | int64_t(n);
                        const double e = estimate(to_goal, cell_of(node), double(t->height[n]));
                        if (e < nearest) {
                            nearest = e;
                            best = node;
                        }
                    }
                }
            }
            if (best >= 0) {
                found.end = best;
                found.left = nearest;
                found.reached = false;
                pocketed = true;
                back_from_end = chain(best);
            }
        }
    }

    // Those surfaces, then forward from where we stand.
    const auto point = [&](Node n) {
        const Cell c = cell_of(n);
        Vec3 p = center(c.x, c.z);
        p.y = height(n);
        return p;
    };
    bool reached = found.reached;
    std::vector<Vec3> points;
    for (const Node n : back_from_end) {
        points.push_back(point(n));
    }
    points.push_back(from);
    std::reverse(points.begin(), points.end());
    // Out of time on the way (not shut in): back from the goal to where it
    // set out. Searching toward a goal under a hill (Hoth's hangar) covers
    // the hill first, all of it near the goal as the crow flies; back from
    // the goal, the search keeps to the tunnels it's in, out to the open.
    if (!found.reached && !found.exhausted && goal_walkable && !pocketed) {
        const Node origin = found.origin;
        const Target back_to{origin, cell_of(origin), double(height(origin))};
        if (search(goal, back_to, true, limit).reached) {
            reached = true;
            points.assign(1, from);
            for (Node n = origin; n >= 0; n = tile_of(n).parent[slot(n)]) {
                points.push_back(point(n));
            }
        } else if (ran_out != nullptr) {
            *ran_out = true;
        }
    }
    if (reached && goal_walkable && cell_at(to).x == goal_cell.x && cell_at(to).z == goal_cell.z) {
        points.back().x = to.x;  // the exact spot, within its cell
        points.back().z = to.z;
    }

    // Corners only: from each one, on to the farthest point in a straight
    // walkable line (always at least the next).
    std::vector<Vec3> path;
    size_t anchor = 0;
    while (anchor + 1 < points.size()) {
        size_t next = anchor + 1;
        for (size_t j = anchor + 2; j < points.size() && clear_line(points[anchor], points[j]); ++j) {
            next = j;
        }
        path.push_back(points[next]);
        anchor = next;
    }
    // Then any corner whose neighbours see each other goes.
    for (size_t i = 0; i + 1 < path.size();) {
        if (clear_line(i == 0 ? from : path[i - 1], path[i + 1])) {
            path.erase(path.begin() + std::ptrdiff_t(i));
        } else {
            ++i;
        }
    }
    return path;
}

RoutePlanner::RoutePlanner(const World& world, const Battlefield& field, int threads, const NavGrid::Settings& settings,
                           std::shared_ptr<NavGrid::Store> store)
    : world_(world), field_(field), settings_(settings), store_(std::move(store)) {
    const size_t count = size_t(std::max(1, threads));
    threads_.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        threads_.emplace_back([this, i] { work(i); });
    }
}

RoutePlanner::~RoutePlanner() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    for (std::thread& thread : threads_) {
        thread.join();
    }
}

uint64_t RoutePlanner::ask(Vec3 from, Vec3 to) {
    uint64_t ticket = 0;
    {
        std::lock_guard lock(mutex_);
        ticket = next_ticket_++;
        waiting_.push_back({ticket, from, to, std::chrono::steady_clock::now()});
    }
    wake_.notify_one();
    return ticket;
}

std::optional<std::vector<Vec3>> RoutePlanner::take(uint64_t ticket) {
    std::lock_guard lock(mutex_);
    const auto it = done_.find(ticket);
    if (it == done_.end()) {
        return std::nullopt;
    }
    std::vector<Vec3> path = std::move(it->second);
    done_.erase(it);
    return path;
}

void RoutePlanner::cancel(uint64_t ticket) {
    std::lock_guard lock(mutex_);
    std::erase_if(waiting_, [&](const Request& r) { return r.ticket == ticket; });
    done_.erase(ticket);
    if (working_.contains(ticket)) {
        cancelled_.insert(ticket);
    }
}

void RoutePlanner::forget() {
    std::lock_guard lock(mutex_);
    ++forgets_;
    tiles_wanted_.clear();
    tiles_done_.clear();
    drops_wanted_.clear();
    drops_.clear();
    pockets_.clear();
}

bool RoutePlanner::leads_back(Vec3 from, Vec3 landing) {
    const auto square = [](Vec3 p) {
        const auto part = [](double v) { return uint64_t(uint32_t(int(std::floor(v)) + (1 << 20)) & 0x1fffff); };
        return (part(p.x / 2) << 42) | (part(p.z / 2) << 21) | part(p.y);
    };
    const Drop key{square(from), square(landing)};
    bool meanwhile = true;
    {
        std::lock_guard lock(mutex_);
        if (drops_.size() > 200000) {
            drops_.clear();  // (a long battle's: asked again as they come up)
        }
        const auto [known, added] = drops_.try_emplace(key, int8_t(-1));
        if (known->second >= 0) {
            return known->second != 0;
        }
        meanwhile = !pockets_.contains(key.landing);
        if (!added) {
            return meanwhile;
        }
        drops_wanted_.push_back({key, from, landing});
    }
    wake_.notify_one();
    return meanwhile;
}

void RoutePlanner::want_tiles(std::vector<size_t> tiles) {
    if (tiles.empty()) {
        return;
    }
    {
        std::lock_guard lock(mutex_);
        tiles_wanted_.insert(tiles_wanted_.end(), tiles.begin(), tiles.end());
    }
    wake_.notify_all();
}

std::vector<NavGrid::Built> RoutePlanner::take_tiles() {
    std::lock_guard lock(mutex_);
    return std::exchange(tiles_done_, {});
}

RoutePlanner::Perf RoutePlanner::take_perf() {
    std::lock_guard lock(mutex_);
    return std::exchange(perf_, {});
}

void RoutePlanner::work(size_t) {
    // Its own grid, worked out where its searches go.
    NavGrid grid(world_, field_, MoveParams{}, settings_);
    grid.share(store_);
    uint32_t forgotten = 0;
    bool tiles_turn = true;  // tiles and routes in turn, when both wait
    for (;;) {
        Request request;
        std::vector<size_t> tiles;
        std::optional<DropAsked> drop;
        uint32_t forgets = 0;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [&] {
                return stop_ || !waiting_.empty() || !tiles_wanted_.empty() || !drops_wanted_.empty();
            });
            if (stop_) {
                return;
            }
            if (!drops_wanted_.empty()) {
                // First: a bot's at the edge.
                drop = drops_wanted_.front();
                drops_wanted_.pop_front();
            } else if (!tiles_wanted_.empty() && (tiles_turn || waiting_.empty())) {
                // A few at a time (most only copied: a search went there).
                for (int i = 0; i < 8 && !tiles_wanted_.empty(); ++i) {
                    tiles.push_back(tiles_wanted_.front());
                    tiles_wanted_.pop_front();
                }
            } else {
                request = waiting_.front();
                waiting_.pop_front();
                working_.insert(request.ticket);
            }
            if (!drop) {
                tiles_turn = tiles.empty();
            }
            forgets = forgets_;
        }
        if (forgets != forgotten) {
            forgotten = forgets;
            grid.forget(-1e9, 1e9, -1e9, 1e9);
        }
        if (drop) {
            const auto began = std::chrono::steady_clock::now();
            bool back = true;
            try {
                back = grid.leads_back(drop->from, drop->landing);
            } catch (const std::exception&) {
                // Nothing to go by: as with no grid.
            }
            const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
            std::lock_guard lock(mutex_);
            ++perf_.drops;
            perf_.drop_seconds += took;
            if (forgets_ == forgets) {
                drops_[drop->key] = back ? 1 : 0;
                if (!back) {
                    pockets_.insert(drop->key.landing);
                }
            }
            continue;
        }
        if (!tiles.empty()) {
            const auto began = std::chrono::steady_clock::now();
            std::vector<NavGrid::Built> built;
            built.reserve(tiles.size());
            for (const size_t index : tiles) {
                try {
                    built.push_back(grid.built_tile(index));
                } catch (const std::exception&) {
                    // Not this one, then: nothing walkable there for them.
                }
            }
            const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
            std::lock_guard lock(mutex_);
            perf_.tiles += built.size();
            perf_.tile_seconds += took;
            if (forgets_ == forgets) {  // (else: of the ground as it was)
                for (NavGrid::Built& tile : built) {
                    tiles_done_.push_back(std::move(tile));
                }
            }
            continue;
        }
        const auto began = std::chrono::steady_clock::now();
        std::vector<Vec3> path;
        try {
            path = grid.find_path(request.from, request.to);
        } catch (const std::exception&) {
            // No route, then: the bot goes straight (as with no grid).
        }
        const auto ended = std::chrono::steady_clock::now();
        const double took = std::chrono::duration<double>(ended - began).count();
        std::lock_guard lock(mutex_);
        working_.erase(request.ticket);
        ++perf_.routes;
        perf_.seconds += took;
        perf_.worst = std::max(perf_.worst, took);
        perf_.worst_wait =
            std::max(perf_.worst_wait, std::chrono::duration<double>(ended - request.asked).count());
        if (cancelled_.erase(request.ticket) == 0) {
            done_[request.ticket] = std::move(path);
        }
    }
}

NavWarmup::NavWarmup(const World& world, const Battlefield& field, const NavGrid::Settings& settings,
                     std::vector<std::pair<Vec3, Vec3>> routes, int threads)
    : store_(NavGrid::make_store()), routes_(std::move(routes)), began_(std::chrono::steady_clock::now()) {
    // Longest first: those likeliest to need the guide, and the slowest.
    std::stable_sort(routes_.begin(), routes_.end(), [](const auto& a, const auto& b) {
        return std::hypot(a.second.x - a.first.x, a.second.z - a.first.z) >
               std::hypot(b.second.x - b.first.x, b.second.z - b.first.z);
    });
    const int count = std::max(1, threads);
    threads_.reserve(size_t(count));
    for (int i = 0; i < count; ++i) {
        threads_.emplace_back([this, &world, field, settings] { work(world, field, settings); });
    }
}

NavWarmup::~NavWarmup() {
    stop_ = true;
    for (std::thread& thread : threads_) {
        thread.join();
    }
}

void NavWarmup::work(const World& world, const Battlefield& field, const NavGrid::Settings& settings) {
    try {
        for (size_t i = next_++; i < routes_.size() && !stop_; i = next_++) {
            // A grid for each (its tiles copied from the store, or worked
            // out into it): no more kept here than one route's.
            const NavGrid grid(world, field, MoveParams{}, settings);
            grid.share(store_);
            grid.find_path(routes_[i].first, routes_[i].second);
            ++routes_done_;
        }
    } catch (const std::exception&) {
        // Nothing more worked out ahead, then: the grids work it out as they go.
    }
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - began_).count();
    double was = seconds_.load();
    while (took > was && !seconds_.compare_exchange_weak(was, took)) {
    }
    ++finished_;
}

} // namespace swbfo::core
