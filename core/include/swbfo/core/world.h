#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

#include "swbfo/core/flora.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/vec3.h"

namespace swbfo::core {

// A building's walkable surfaces, in building space (game axes), as written
// by `swgtool export-building` (<name>.collision). Floors are Galaxies floor
// triangles; walls rise from the floors' uncrossable boundary edges, the
// same ones Galaxies stops characters at.
struct BuildingCollision {
    struct Floor {
        Vec3 a, b, c;
        int cell = 0;
    };
    struct Wall {
        Vec3 a, b;           // along the floor edge
        double height = 3;   // rises this far above the edge
    };
    std::vector<Floor> floors;
    std::vector<Wall> walls;
};

void save_building_collision(const BuildingCollision& collision, const std::filesystem::path& path);
// Throws std::runtime_error on a missing or malformed file.
BuildingCollision load_building_collision(const std::filesystem::path& path);

// What a map triangle stops (bits). Vehicles are their own (Battlefront's
// VehicleCollision and 'v' flags): a capital ship's hangar shield stops
// soldiers but lets starfighters through.
enum Blocks : uint8_t { blocks_characters = 1, blocks_shots = 2, blocks_vehicles = 4 };

// The collision of a map's props, in game space: triangles, each stopping
// characters, shots and/or vehicles (files before version 3 have no vehicle
// bit: there, vehicles meet what characters do). bf2tool export-map writes it next to the
// terrain bake (map_collision_path).
// A triangle may belong to a destructible object (Battlefield::destructibles):
// `part` n > 0 while destructible n - 1 stands, -n once it's destroyed (its
// wreck's), 0 always. Plus moved_part: something that destroying it moves
// (Kashyyyk's gate, its panel's doing), there or not as its own part would
// be but not the destructible itself to shots.
inline constexpr int16_t moved_part = 16384;
struct MapCollision {
    struct Triangle {
        Vec3 a, b, c;
        uint8_t blocks = blocks_characters | blocks_shots | blocks_vehicles;
        int16_t part = 0;
    };
    std::vector<Triangle> triangles;
};

void save_map_collision(const MapCollision& collision, const std::filesystem::path& path);
// Throws std::runtime_error on a missing or malformed file.
MapCollision load_map_collision(const std::filesystem::path& path);
// Where a terrain bake's map collision is: <bake prefix>.collision.
std::filesystem::path map_collision_path(const std::filesystem::path& bake);

// A lift: a building's elevator cell, where one floor stands over another.
// Its footprint (game space, axis-aligned) and the floors it stops at,
// lowest first. A player standing in it rides to the next floor up or down
// (ServiceRequest::lift); `swgtool export-city` writes a bake's lifts next
// to it (lifts_path).
struct Lift {
    double min_x = 0, min_z = 0, max_x = 0, max_z = 0;
    std::vector<double> levels;

    friend bool operator==(const Lift&, const Lift&) = default;
};

void save_lifts(const std::vector<Lift>& lifts, const std::filesystem::path& path);
// Throws std::runtime_error on a missing or malformed file.
std::vector<Lift> load_lifts(const std::filesystem::path& path);
// Where a terrain bake's lifts are: <bake prefix>.lifts.
std::filesystem::path lifts_path(const std::filesystem::path& bake);

// Where a building stands: game-space position, and yaw in radians about +Y
// (Godot's rotation.y).
struct Placement {
    Vec3 position;
    double yaw = 0;
};

// A placement from Galaxies coordinates and yaw in degrees, as the world
// snapshot lists buildings (`swgtool snapshot`).
Placement placement_from_galaxies(double x, double y, double z, double yaw_degrees);
// A point in a placed thing's space, into game space.
Vec3 place_point(const Placement& placement, Vec3 v);

// A placed player structure's collision (docs/HOUSING.md), in game space:
// its triangles (as a map's props': floors, walls, solids); the box it
// stands in (its footprint and its collision's bounds), which near_structure
// counts; and the circle round it where trees and rocks are gone.
struct StructureCollision {
    uint64_t id = 0;
    std::vector<MapCollision::Triangle> triangles;
    // Its doorways (H2: docs/HOUSING.md, Locked doors), facing out: walls
    // only to those it's locked to (resolve_walls' `locked`), and only from
    // outside, so anyone inside walks out.
    std::vector<MapCollision::Triangle> doors;
    double min_x = 0, min_z = 0, max_x = 0, max_z = 0;
    double clear_x = 0, clear_z = 0, clear_radius = 0;
    // Its lifts (a city ship's decks), game space: lift_at finds them as
    // the world's own.
    std::vector<Lift> lifts;
};

// A gate's doorway (docs/DUNGEONS.md, E4) as a structure's: the upright
// rectangle from the sill's ends `from`..`to` up `height`, two triangles
// facing `outside`, met only from that side.
StructureCollision gate_doorway(Vec3 from, Vec3 to, double height, Vec3 outside, uint64_t id);
// A gate's id among structures' (the doorways' owner in World::set_gates and
// a client's locked list): high, so no placed structure's comes near.
inline constexpr uint64_t gate_id_base = 0x4741544500000000ull;  // "GATE"
inline uint64_t gate_id(size_t index) { return gate_id_base + index; }

// Everything characters collide with: the terrain, placed buildings and a
// map's props.
// The server and every client build the same World, so movement predicts
// exactly.
class World {
public:
    explicit World(const Heightfield& terrain) : terrain_(terrain) {}

    void add_building(const BuildingCollision& collision, const Placement& placement);

    // A map's props, their triangles facing outward. Gentle triangles (up to
    // 55 degrees) facing up that stop characters are ground they can stand
    // on; facing down, undersides, which characters pass; steeper ones push
    // them out, like walls (except one a character is already deep inside,
    // which it can walk out of). Shots stop at triangles that stop shots.
    void add_map_collision(const MapCollision& collision);
    // Adds the map collision next to a terrain bake, if there is one, its
    // lifts, and its trees and rocks (set_flora, from <bake>.trees); returns
    // the collision's triangle count (0 if none). Throws on a malformed file.
    size_t add_map_collision_of(const std::filesystem::path& bake);

    // Galaxies' trees and rocks (FloraTrunks): each an upright cylinder from
    // the ground (its trunk) that stops characters, vehicles and shots, and
    // that bots and creatures find their way round (overlaps_walls,
    // walk_blocked).
    void set_flora(std::shared_ptr<const FloraTrunks> flora);
    const FloraTrunks* flora() const { return flora_.get(); }

    void add_lift(const Lift& lift) { lifts_.push_back(lift); }
    const std::vector<Lift>& lifts() const { return lifts_; }
    // The lift a character with feet at `feet` stands in, if any: inside its
    // footprint, between a metre under its lowest floor and 2 m over its top.
    const Lift* lift_at(Vec3 feet) const;
    // Where a lift takes feet at `y` (at the floor nearest them) one floor
    // up (direction > 0) or down: that floor's height, if there is one.
    static std::optional<double> lift_stop(const Lift& lift, double y, int direction);

    struct Ground {
        double height = 0;
        Vec3 normal{0, 1, 0};   // a building's floor's: straight up
        bool on_floor = false;  // a building floor rather than terrain
        bool water = false;     // swimming: deep water's (see swim_floor_at)
    };
    // How far under the water's surface a swimmer's feet hang (its head and
    // shoulders out), and so how deep water is before it's swum rather
    // than waded.
    static constexpr double swim_depth = 1.3;
    // Where a swimmer's feet are at (x, z), if the water there is deeper
    // than swim_depth: its surface less swim_depth. Characters keep to it as
    // to ground (ground_at), so nobody walks the bed of a lake. With `y`,
    // none for feet there deep under the bed (more than under_bed): a cave
    // or bunker beneath a lake (Lok's pirate hideout, under Sulfur Lake) is
    // walked, not swum, and its floors aren't hidden by the water's.
    static constexpr double under_bed = 2;
    std::optional<double> swim_floor_at(double x, double z,
                                        double y = std::numeric_limits<double>::infinity()) const;
    // The lowest a viewpoint (a camera) may be at (x, z) from `below` down:
    // the highest surface under `below` (as ground_at, the terrain if
    // nothing), or the water's surface over it, deep or shallow. The water is
    // drawn from above only, so a camera under its surface sees none: it
    // sat a swimmer's swim_depth over the swim floor, under the surface, and
    // swimmers were seen lying on a dry lake bed. Not in a cave deep under the
    // bed (as swim_floor_at), nor where the terrain's cut away.
    double view_floor_at(double x, double z, double below) const;
    // The surface a character with feet at `y` stands on at (x, z): the
    // highest floor or terrain at most `step_up` above its feet, or the
    // swim floor of deep water over the terrain (which holds up anyone under
    // it: they float up). The terrain doesn't count where it's cut away. If nothing is that low: the terrain
    // if it's a little above the feet (which then pushes it up, as on a
    // hillside), else (deep under it, or through a hole) a height of -1e9:
    // falling.
    // A lid in the terrain (TerrainHoles::lid_cell) is the terrain there
    // with `lids_hold` (a body whose last ground was the terrain, or anyone
    // asking without a body's past: a route's, a spot's); without, it isn't
    // there, nor pushes anyone under it up onto it (a body off a cave's
    // floor: MoveState::on_floor).
    Ground ground_at(double x, double z, double y, double step_up, bool lids_hold = true) const;
    // What a body stands on there: the ground under its middle, or, over a
    // seam narrower than a body (one in Mygeeto's floor, under a spawn
    // point), the floor on both sides of it, `seam` off either way. Past a
    // ledge's edge, with floor on one side only, the ground under its middle.
    Ground support_at(double x, double z, double y, double step_up, double seam = 0.25,
                      bool lids_hold = true) const;
    // The terrain at (x, z), if a move there from `from` (feet on or over the
    // terrain) meets a rise of it higher than `reach`, which ground_at doesn't
    // find: a fast mover (a mount over a crest, a fall onto a hillside) would
    // end its step under the ground and fall through it (bug report 30). Not
    // where the terrain is cut away, nor at a lid without `lids_hold`.
    std::optional<Ground> terrain_rise(Vec3 from, double x, double z, double reach, bool lids_hold = true) const;
    // ground_at's height with nothing under a point at all: falling.
    static constexpr double void_height = -1e9;
    // Whether `ground` (ground_at's or support_at's at x, z) is the void
    // under the terrain: nothing beneath, and the terrain over it not cut
    // away, or taken away by a building's hole (a room's, reaching past its
    // floor: bug report 175, a rocket jump in a sunken room could carry a
    // body over its walls, out past its floor's edge deep under the street,
    // to fall for good). Nobody legitimately goes there (out of a building's
    // hole sideways, under the ground, they'd fall for good), so movers meet
    // the earth there as a wall. A Battlefront cut with nothing under it is
    // a way off its map, as Battlefront II had it, and stays open.
    bool under_ground(double x, double z, const Ground& ground) const;
    // Whether feet at `feet` have fallen out of the world: more than
    // `depth` under the terrain there with nothing at all beneath them
    // (ground_at's void: no terrain, floor or water to land on), so nothing
    // will ever catch them. Never so for a drop, however long, onto
    // anything: a fall from a cliff is over the terrain, and one down a
    // shaft into a cave or a cellar has its floor below. Nor down a
    // Battlefront terrain cut (a way off its map, as Battlefront II had it).
    static constexpr double fallen_depth = 10;
    bool fallen_out(Vec3 feet, double depth = fallen_depth) const;

    // Pushes a character's body (an upright cylinder of `radius` and
    // `height`, feet at position.y) out of the walls it overlaps after moving
    // from `from`, and removes the velocity going into them, so it slides.
    // Only x and z change. `blocks`: the map triangles that count
    // (blocks_vehicles for a vehicle's hull).
    // `locked`: the player structures whose doorways are shut to this body.
    Vec3 resolve_walls(Vec3 from, Vec3 position, double radius, double height, double step_up, Vec3& velocity,
                       uint8_t blocks = blocks_characters, std::span<const uint64_t> locked = {}) const;
    // Whether any wall overlaps a body standing at `feet` (including props it
    // would be inside of, which resolve_walls lets it walk out of).
    bool overlaps_walls(Vec3 feet, double radius, double height, double step_up) const;

    // Where along the segment a..b (0..1) it first hits the terrain, a
    // building floor, or a wall, if it does. For shots (or, with
    // blocks_vehicles, a flyer's path).
    struct RayHit {
        double t = 0;
        Vec3 normal{0, 1, 0};  // unit, facing the incoming ray
        int destructible = -1;  // the standing destructible it hit (index), or -1
    };
    std::optional<RayHit> raycast_hit(Vec3 a, Vec3 b, uint8_t blocks = blocks_shots) const;
    // The same against a city battle's ships only (set_battle_collision):
    // a flyer's path over a planet, which the floors and walls it moves
    // among don't stop from above or below (bug report 95).
    std::optional<RayHit> battle_hit(Vec3 a, Vec3 b, uint8_t blocks = blocks_vehicles) const;
    std::optional<double> raycast(Vec3 a, Vec3 b) const;
    // Whether something stops a character going straight from a to b: the
    // terrain, a building, or a map triangle that stops characters, met
    // from the front (one it's behind, inside a prop, it walks out of).
    bool walk_blocked(Vec3 a, Vec3 b) const;
    // Whether a map floor (a gentle triangle facing up that stops
    // characters) is over (x, z) at a height in (low, high].
    bool floor_between(double x, double z, double low, double high) const;
    // Whether `point` is shut inside a map model: looking up and level all
    // around (within `reach`), the first triangle stopping characters is
    // met from behind every way. Models are skins, solid only from outside;
    // the ground inside one (Yavin's minitemple, a stepped pyramid) is no
    // place to stand.
    bool inside_solid(Vec3 point, double reach) const;
    // True if `point` lies within `radius` (XZ) of any placed building or city structure solid.
    bool near_structure(Vec3 point, double radius) const;
    // near_structure over a grid at once: for each of n x n points, `step`
    // apart from (min_x, min_z), row by row (z, then x), 1 if it's within
    // `radius` of a structure. What's there is gathered once for the lot
    // (the Multi-Scanner's grid asks of 289 points a few times a second).
    std::vector<uint8_t> near_structure_grid(double min_x, double min_z, double step, int n, double radius) const;
    // The middle (x z, y the ground's) of a world building or city structure
    // solid whose bounds come within `margin` of a box (XZ), or nothing:
    // near_structure over a whole footprint, not its middle. The player
    // structure layer isn't looked at (placement keeps its own gap to those).
    std::optional<Vec3> building_in(double min_x, double max_x, double min_z, double max_z, double margin) const;
    // The highest point of the world's own buildings, map props, trees and
    // rocks whose bounds reach into the XZ box (-inf with none): a
    // triangle's top if any of its bounds is in it, so at least as high as
    // anything there. Not player structures nor a city battle's ships.
    double static_top(double min_x, double max_x, double min_z, double max_z) const;

    // Destructible `index` destroyed (its triangles gone, its wreck's
    // there) or standing (as at first). The server sets this from its match
    // and each client from the server's snapshots, so both see the same
    // world. It's state on a const World, deliberately: everyone sharing a
    // world (a battle's server and its bots) shares the battle.
    void set_destroyed(size_t index, bool destroyed) const;

    // Player structures standing (StructureCollision): replaced whole, as
    // they're placed and taken away. Every query sees them as it sees a map's
    // props (ground_at, resolve_walls, raycasts, walk_blocked, ...), trees and
    // rocks in their clear circles are gone, and near_structure counts their
    // boxes. State on a const World, as set_destroyed is: the server and each
    // client set the same. Readers on other threads see the old set or the new
    // one, never half of either (the old is kept a few seconds after).
    void set_structures(std::vector<StructureCollision> structures) const;
    size_t structure_count() const;
    // A dungeon's gates (docs/DUNGEONS.md, E4: the Death Watch Bunker's
    // section doors): doorways shut to whoever's `locked` (resolve_walls)
    // holds their id, as a locked structure's are, and only from their
    // outside, so anyone past one walks back out. Set whole (a planet's
    // [gate]s, when the server starts or a client joins); as set_structures,
    // state on a const World that readers see whole.
    void set_gates(std::vector<StructureCollision> gates) const;
    // A city battle's capital ships (docs/CITY_BATTLES.md, Part 6): map
    // triangles in game space, solid as a map's props are while the battle
    // runs; set whole (empty: none), as set_structures, state on a const
    // World that readers see whole (the old set kept a few seconds after).
    void set_battle_collision(const std::vector<MapCollision::Triangle>& triangles) const;
    size_t battle_collision_count() const;
    bool destroyed(size_t index) const {
        return index < destroyed_.size() && destroyed_[index].load(std::memory_order_relaxed);
    }
    static constexpr size_t max_destructibles = 256;  // a battlefield's (Space Assault's have about 50)

    Vec3 clamp(Vec3 position) const { return terrain_.clamp(position); }
    // The highest point of any building or map triangle (-inf with none).
    double top() const;
    const Heightfield& terrain() const { return terrain_; }

    World(const World&) = delete;
    World& operator=(const World&) = delete;
    ~World();

private:
    struct StructureLayer;  // world.cpp
    std::vector<Lift> lifts_;
    std::optional<RayHit> cast(Vec3 a, Vec3 b, uint8_t blocks, bool front_only) const;
    struct Floor {
        Vec3 a, b, c;
        double min_x, max_x, min_z, max_z;
    };
    struct Wall {
        Vec3 a, b;
        double bottom, top;
    };
    struct Building {
        std::vector<Floor> floors;
        std::vector<Wall> walls;
        double min_x, max_x, min_z, max_z;  // of everything, for skipping far buildings
    };

    // A map triangle, with what it's for and its bounds.
    struct Solid {
        Vec3 a, b, c;
        Vec3 normal;  // unit
        double min_x, max_x, min_y, max_y, min_z, max_z;
        uint8_t blocks;
        bool floor;    // facing up, gentle enough to stand on
        bool ceiling;  // facing down as gently: an underside, neither ground nor wall
        int16_t part = 0;  // as MapCollision::Triangle's
    };
    // Whether a solid is there now (its destructible's state).
    bool present(const Solid& s) const {
        const int part = s.part > 0 ? s.part % moved_part : -(-s.part % moved_part);
        return part == 0 || (part > 0 ? !destroyed(size_t(part - 1)) : destroyed(size_t(-part - 1)));
    }
    // resolve_walls; with let_out false, props the body started inside push too.
    Vec3 push_out(Vec3 from, Vec3 position, double radius, double height, double step_up, Vec3& velocity,
                  bool let_out, uint8_t blocks = blocks_characters, std::span<const uint64_t> locked = {}) const;

    // A tree's or rock's trunk: where it stands (game x, z), how thick, and
    // how high from the ground (top_over; ground() is the terrain there).
    struct Trunk {
        double x, z, radius, top_over;
    };
    // Calls visit(trunk) for those whose circle overlaps the XZ box.
    template <class Visit>
    void for_trunks(double min_x, double max_x, double min_z, double max_z, Visit&& visit) const;
    // A trunk's foot (a little under the terrain there) and top.
    std::pair<double, double> trunk_span(const Trunk& t) const {
        const double ground = terrain_.height_at(t.x, t.z);
        return {ground - 0.5, ground + t.top_over};
    }

    // Whether a map solid counts as a structure for near_structure: tall, or
    // a floor raised off the terrain, and stopping characters.
    bool structure_solid(const Solid& s) const;

    // Calls visit(solid) for the solids in grid cells overlapping the XZ box
    // (a solid in several cells comes up once per cell).
    template <class Visit>
    void for_solids(double min_x, double max_x, double min_z, double max_z, Visit&& visit) const;
    // ...in the cells the segment a..b passes through.
    template <class Visit>
    void for_solids_along(Vec3 a, Vec3 b, Visit&& visit) const;

    const Heightfield& terrain_;
    std::shared_ptr<const FloraTrunks> flora_;
    double flora_widest_ = 0;  // the widest trunk's radius, scaled (m): how far past a cell to look
    // The structures standing (set_structures): read through the pointer;
    // owned, with the sets replaced lately (kept a while for readers still in
    // them), under the mutex.
    mutable std::atomic<const StructureLayer*> structures_{nullptr};
    mutable std::mutex structures_mutex_;
    mutable std::shared_ptr<const StructureLayer> structures_owned_;
    mutable std::vector<std::pair<double, std::shared_ptr<const StructureLayer>>> structures_retired_;
    // The gates (set_gates): a layer of doorways only, read through the
    // pointer; every set ever made is kept (a few per session, small).
    mutable std::atomic<const StructureLayer*> gates_{nullptr};
    mutable std::vector<std::shared_ptr<const StructureLayer>> gates_kept_;
    // A city battle's ships (set_battle_collision): solids only, read through
    // the pointer; kept as the structures' are.
    mutable std::atomic<const StructureLayer*> battle_{nullptr};
    mutable std::shared_ptr<const StructureLayer> battle_owned_;
    mutable std::vector<std::pair<double, std::shared_ptr<const StructureLayer>>> battle_retired_;
    // A map triangle as a solid; false if it's degenerate or stops nothing.
    static bool make_solid(const MapCollision::Triangle& t, Solid& out);
    std::vector<Building> buildings_;
    std::vector<Solid> solids_;
    // Per destructible: set by the battle's server, read by its bots on
    // their own thread (Hub), so atomic.
    mutable std::array<std::atomic<uint8_t>, max_destructibles> destroyed_{};
    double top_ = -std::numeric_limits<double>::infinity();
    static constexpr double grid_cell_ = 4;  // meters
    double grid_x0_ = 0, grid_z0_ = 0;
    int grid_w_ = 0, grid_h_ = 0;
    // Solid indices per cell, rows along +Z, packed (Stage 13: a planet's
    // towns are kilometers apart, so most cells are empty; a vector each
    // cost 24 bytes a cell): cell c's are grid_items_[grid_start_[c] ..
    // grid_start_[c + 1]).
    std::vector<uint32_t> grid_start_;
    std::vector<uint32_t> grid_items_;
    std::span<const uint32_t> grid_cell(int gx, int gz) const {
        const size_t c = size_t(gz) * size_t(grid_w_) + size_t(gx);
        return {grid_items_.data() + grid_start_[c], grid_items_.data() + grid_start_[c + 1]};
    }
};

// A world on a bake (swgtool bake-terrain, or bf2tool export-map) with the
// map collision next to it, owning its terrain. Throws std::runtime_error if
// the bake can't be read. `extra`: more map collision to add (a battlefield's
// capital ships, Orbital Assault's: load_battle_world).
std::shared_ptr<const World> load_world(const std::filesystem::path& bake, const MapCollision* extra = nullptr);

} // namespace swbfo::core
