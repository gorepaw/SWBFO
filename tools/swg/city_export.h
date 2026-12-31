#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <iosfwd>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "common/math.h"
#include "swg/character_export.h"
#include "swg/static_mesh.h"
#include "swg/tre_library.h"
#include "swg/world_snapshot.h"
#include "swbfo/core/heightfield.h"

namespace swbfo::swg {

// A town on a planet: the snapshot's objects within `radius` of its center.
struct CityArea {
    std::string name;
    double center_x = 0, center_z = 0;  // Galaxies x z
    double radius = 0;                  // meters
    // A site out in the country (the Legacy's caves and bunkers, docs/
    // LEGACY.md) rather than a town.
    bool site = false;
    // A site whose buildings' outside floors Galaxies' players walked down
    // through the terrain to (`--open-site`): the terrain over them is taken
    // away however deep under it they lie and however steep (up to what's
    // walked on: 55 degrees), not only where it stands just over them. The
    // Death Watch Bunker's entrance on Endor: a ramp 34 degrees steep down
    // a trench to its airlock, which lie 1 to 7 m under the hillside.
    bool open_outside = false;
};

// Meters of terrain over a room's floor that stays, in towns and sites
// alike: a room deeper under the ground keeps the terrain over it, as
// Galaxies drew it (no hole in the hillside over a cave, none in the
// street beside a house over the part of its cellar, 10 m down, that
// reaches past its outer wall); a room nearer the surface, as an entrance
// or a ground floor, is opened.
inline constexpr double site_room_depth = 6;
// Meters of terrain over a building's outside floor (room_terrain_holes'
// outside_*) that's taken away: deeper, it was meant to be buried.
inline constexpr double outside_floor_depth = 0.6;
// Degrees an outside floor may slope and still have the terrain just over it
// taken away (a step, a porch, a walkway). Steeper, it's a hillside's (a
// cave's rock skirt): a hole on a slope shows the hill's inside from below
// its upper edge (bug report 156), so the terrain stays over it.
inline constexpr double outside_floor_slope = 30;
// Degrees past which a drawn outside floor is a ramp (room_terrain_holes):
// where it runs on down under the ground beneath where the building's walked
// outside floor meets the ground, its buried foot, the terrain stays over it.
// Taken away, it was a pit in the street with the ramp's end at the bottom
// (bug report 238: the Lucky Despot's gangway in Mos Eisley).
inline constexpr double outside_ramp_slope = 5;
// Bug report 180: meters a building's outside floor may stand over the
// terrain, with nothing drawn under it, and still be stood on
// (outside_floor_grounded). Higher, it's floating in the air.
inline constexpr double outside_floor_float = 0.3;
// Bug report 175: meters over a building's floor (its origin's height) its
// outside as drawn collides from (building_shell). Under it, its outside
// floor's edge walls stop people as before (3 m high), and its doorways,
// porches and steps stay as they were.
inline constexpr double shell_least = 2.5;

// A building's room (game space, or glTF space in its model): its drawn
// mesh's triangles that aren't upright (its ceilings among them) and its
// highest point.
struct RoomShape {
    std::vector<std::array<Vec3, 3>> roof;
    double top = 1e30;
};

struct CityExport {
    std::string snapshot;             // the planet's world snapshot (.ws)
    double center_x = 0, center_z = 0;  // Galaxies x z
    double radius = 0;                // meters around the center
    // Or several towns on the same bake (a planet's), when not empty: each
    // object within any of them, and each town's rooms a terrain holes patch
    // of its own (core::save_terrain_hole_patches), as they're kilometers apart.
    std::vector<CityArea> areas;
    std::filesystem::path bake;       // the terrain bake's prefix the city stands on
    // A hub file (game/hubs/) whose war terminals ([recruiter] with a
    // Template, an object template, and Yaw in degrees) stand in the city
    // too, on the terrain, as do its [place]s (any object template the
    // snapshot lacks, a bunker or a cave for a Legacy site: Template,
    // Position = x z, Yaw, optional Height), and whose people ([npc] and [crowd] templates)
    // are exported to <bake>_city/people/ (a glTF each, named by the
    // template's file without "shared_", with clips walk, idle, sit and dead).
    // Optional.
    std::filesystem::path hub;
    std::vector<std::filesystem::path> more_hubs;  // the other towns' files, likewise
    // Instead of a snapshot's: these objects (a player structure's, standing
    // at the origin: export_structures). With them, the bake needn't exist:
    // no terrain is read and no holes are written.
    std::vector<SnapshotNode> nodes;
    bool use_nodes = false;
    // Object templates drawn with another portal layout than their own
    // (template -> .pob, both normalized): a structure's Layout. With any,
    // a door with no hardpoint stands where its doorway puts it
    // (doorway_door_transform); without, such doors are left out.
    std::map<std::string, std::string> portal_layouts;
    // Where the models go, if not <bake>_city/ (a sibling of the bake's
    // files, so model paths stay relative to the bake's directory).
    std::filesystem::path models_dir;
};

// Exports the objects a world snapshot places around a point (a city's
// buildings, walls, props and terminals), next to a terrain bake:
//
// - <bake>_city/: a glTF per model (with its textures as PNGs). Buildings
//   (a portal layout) are exported as export_building does, every cell and
//   its lights; the rest as their appearance's most detailed mesh.
// - <bake>.objects.json: where each object stands, in game space: as
//   bf2tool's map objects ({model, position, basis (row-major)}), with
//   "building": true for buildings, drawn with their cells' own lights,
//   "recruiter": true for the hub's war terminals, and for the furniture in
//   a building's cells, "inside" (the building's index in the list) and
//   "cell" (its cell there, whose lights light it). A building's doors (a
//   door style named on a doorway, from datatables/appearance/door_style)
//   are listed after it too, with "door": {slide (game space), open and
//   close (seconds), radius (meters: anyone that near opens it)}. Then
//   "looks": the models of the quest objects no town places ([{template,
//   model}]: the [step] Templates of the hub's quest files), for the client
//   to stand where a use step puts one.
// - <bake>.collision: what they stop (core::MapCollision, which the world
//   on that bake loads): each model's collision extent (its collision mesh,
//   boxes and cylinders) and its floors, with walls where floors can't be
//   left, put on what's drawn where they stand off it (fit_to_drawn: a
//   model's extent if it's drawn drawn_fit_least_size big or more, every
//   cell's floor-edge walls). A building's: its outside's extent, less what
//   stands in a room, every cell's floor, and its
//   outside as drawn from shell_least up (building_shell: its roofs and
//   upper walls), less what's buried or stands in a room (shell_wall_left,
//   outside_floor_left: an extent's faces as roofs at 45 degrees or more,
//   else as walls). Rooms' ceilings standing for rock (under the terrain,
//   under a hole in it or within 3 m of one; not a face with a room's floor
//   within 2 m under it, nor over a void) stop shots; one over the terrain
//   in a hole, near level, with nothing of its building over it, is a roof
//   in the open and stops everything. Outside floors (a building's cell 0's, a model's) are left out where
//   Galaxies wouldn't meet them inside: buried and too steep to stand on (a
//   cave's skirt under its hillside), and over a building's room lower than
//   them (outside_floor_left); a building's, also where it stands in the air
//   over the terrain with nothing drawn under it (outside_floor_grounded). A model with no collision extent stands in
//   as drawn, but for a level patch at its foot (ground).
// - <bake>.holes: where its rooms are (every cell's floor but the
//   outside's), the terrain taken away or hidden (core::TerrainHoles,
//   room_terrain_holes), as in Galaxies a room has no terrain in it.
//
// Creatures (a skeletal appearance) are exported as the hub's people are,
// into <bake>_city/people/, listed with "creature": true, and stop
// characters and shots as an upright prism: their template's collision
// radius and height, else their meshes' bounds in their bind pose.
// Particle effects are described for the client (export_particle_effect,
// into <bake>_city/particles/), listed with "particles": true; sound
// markers aren't. Throws std::runtime_error if the snapshot can't be read.
void export_city(TreLibrary& library, const CityExport& city, std::ostream& log);

// What a named theme-park person wears whose Galaxies template wears nothing
// (object/creature/npc/base/shared_base_npc_theme_park.iff's children with no
// client data file: Galaxies' server dressed them, and the template alone is
// a bare body, or one of their own such as barada.sat), as the meshes
// SWGEmu's outfit group for them names: `look` a
// mobile template ("object/mobile/shared_huff_darklighter.iff"); {} for any
// other. export_person wears them when the template's client data has none.
std::vector<std::string> named_npc_outfit(std::string_view look);

// Whether a person with this body (`appearance`, a .sat) and template gender
// (SharedObjectTemplate::gender: 1 female, -1 unset) walks with Galaxies'
// women's walk (all_b_loc_walk_female; Galaxies itself walked everyone with
// the men's but while performing: our choice, the owner's 2026-12-31). A
// species' body says its sex by a word in its file's name (hum_f.sat,
// twk_f.sat, aqualish_f_01.sat; bith_m.sat), which wins over the template:
// Galaxies' mis-tag some (its Bith men and Nikto artisan trainer tagged
// female, Mos Eisley's cantina girl and the Sayormi witch male). A body of a
// person's own (mara_jade.sat, leia.sat, mon_mothma.sat) goes by the gender.
bool walks_as_woman(std::string_view appearance, int gender);

using HubClipProvider = std::function<std::vector<AnimationClip>(const Skeleton&)>;
void export_hub_people(TreLibrary& library, const CityExport& city, std::ostream& log,
                       const HubClipProvider& bandit_clips = {});

// The terrain in rooms (their floors, game space), as Galaxies draws none
// there. Taken away where a cell's center is over a walked floor (so the
// holes stay inside the rooms, under their walls). Hidden (drawn away, still
// stood on: see TerrainHoles) where the terrain (its height at a game x z)
// stands above a floor over the cell's center (a drawn floor's: it reaches
// the walls where the walked one stops short of them) or over part of the
// cell: a room under the street, as the cantina's, showed the terrain along
// its walls' foot. Terrain under a floor stays (the floor covers it).
// `keep_deeper` (meters, 0: never): terrain standing more than that over a
// floor stays too (a site's cave: CityArea::site). `shapes` are the
// floors' rooms (`walked_room` and `drawn_room`: each triangle's index in
// it): terrain over a room's ceiling there stays, as nothing of it shows in
// the room (a house's cellar 5 m down reached out under its walls and the
// street, and its holes showed the cellar's roof there: bug report 92).
// The buildings' outsides' floors (walked, drawn: a step, a porch) too, where
// the terrain stands just over them (under outside_floor_depth) over a
// cell's center of a drawn one: taken away where it's walked on too, else
// hidden. (Walked alone, nothing: nothing drawn would cover the hole.) Not
// over a drawn ramp's buried foot, where a walked outside floor stands at the
// ground over it (outside_ramp_slope). `open_outside` (CityArea::open_outside):
// the outsides' floors however deep under the terrain and up to 55 degrees
// steep. `carried` (`carried_room`: their rooms): caves' floors carried over
// their drawn rock (extend_cave_floor): the terrain standing up to 2.5 m over
// them inside their rooms (a meter under the room's ceiling) is a lid
// (TerrainHoles::lid_cell), there from above only, never under them.
core::TerrainHoles room_terrain_holes(const std::vector<std::array<Vec3, 3>>& walked,
                                      const std::vector<std::array<Vec3, 3>>& drawn,
                                      const std::function<double(double, double)>& terrain_height,
                                      double keep_deeper = 0,
                                      const std::vector<std::array<Vec3, 3>>& outside_walked = {},
                                      const std::vector<std::array<Vec3, 3>>& outside_drawn = {},
                                      const std::vector<RoomShape>& shapes = {},
                                      const std::vector<int>& walked_room = {},
                                      const std::vector<int>& drawn_room = {},
                                      bool open_outside = false,
                                      const std::vector<std::array<Vec3, 3>>& carried = {},
                                      const std::vector<int>& carried_room = {});

// The height of a room's ceiling over a game x z: its highest roof triangle
// there more than 1 m over `floor` (not a counter's top under it), else its
// top.
double room_ceiling_at(const RoomShape& room, double x, double z, double floor);

// What stays of an outside floor's triangle (game space) over rooms' floors
// (any building's): Galaxies collides an outside floor only with characters
// outside, so close over a room's floor (0.25 to 2 m over it: the top of
// a stairwell) it would cap the room in ours. With room to walk under it,
// it stays (where a building's cells' floors stop short of a doorway it was
// what was walked on). All of it, if no room lies close under it; else what
// isn't, as pieces (their sides down to 0.5 m). `dropped`, if given, counts
// the pieces left out. `under`: how far under it (m) a room's floor lies at
// the least to count (less than 0: over it, as for a building's extent).
std::vector<std::array<Vec3, 3>> outside_floor_left(const std::array<Vec3, 3>& whole,
                                                    const std::vector<std::array<Vec3, 3>>& rooms,
                                                    size_t* dropped = nullptr, double under = 0.25);

// Bug report 180: what stays of a building's outside floor's triangle (game
// space) where it stands over the terrain (its height at a game x z) with
// nothing drawn under it. Galaxies' outside floors reach past what's drawn
// and past the ground flattened for them: Jabba's palace's is a level
// 400 x 610 m sheet at the palace's foot, and beyond the flattened ground
// round the palace the dunes fall away under it, by up to 40 m. Our
// characters step onto a floor from the terrain wherever the two meet, so
// they walked out over the dunes on air (the Desert Demons' toll camp west of
// Wayfar). Kept where it stands at most outside_floor_float over the terrain
// or under it (buried, where the terrain is what's stood on), and where one
// of `drawn` (the buildings' drawn outside floors and the models' drawn
// floors: a porch, a step, a bridge's deck) lies under it, from 1 m down to
// 0.5 m up; the rest goes, as pieces (their sides down to 1 m). All of it,
// as itself, if none goes.
// `dropped`, if given, counts the pieces left out.
std::vector<std::array<Vec3, 3>> outside_floor_grounded(const std::array<Vec3, 3>& whole,
                                                        const std::vector<std::array<Vec3, 3>>& drawn,
                                                        const std::function<double(double, double)>& terrain_height,
                                                        size_t* dropped = nullptr);

// Admin report 287: what holds up a model's outside floor (a placed model
// with no rooms: a filler building's yard, a bridge, a platform) in
// outside_floor_grounded, glTF space: its drawn triangles within 45 degrees
// of level, facing up or down (by their faces, not their vertices' smoothed
// normals: a step's edge, a deck placed upside down, still count). A model's
// floors were never grounded, only buildings' (bug report 180), so the
// 64 x 32 filler block at Wayfar's south-west edge kept its level yard
// floor out over sand 2.4 m lower, nothing drawn on it: an edge 0.95 m high
// that nobody saw and nobody could step onto ("invisible wall in front of
// me").
std::vector<std::array<Vec3, 3>> model_drawn_floors(const StaticMesh& drawn);
// Whether any of a model's drawn floors (model_drawn_floors) lies where one
// of its collision floors is, as outside_floor_grounded would hold it up
// (their boxes meet across, from 1 m under the floor to 0.5 m over it). A
// model that draws none there keeps its floors as they are: put there
// unseen on purpose (the Sarlacc pit's 933 m2 rim, whose one drawn quad lies
// 32 m under it at the pit's bottom).
bool draws_any_floor(const std::vector<std::array<Vec3, 3>>& drawn, const std::vector<std::array<Vec3, 3>>& floors);

// Bug report 175: a building's outside as drawn, glTF space, from
// shell_least over its floor up (what reaches under it cut there): `roofs`,
// its triangles facing up and gentle enough to stand on (55 degrees, as
// core::World's ground), and `walls`, the steeper ones, both facing out (by
// the drawn vertices' normals, else as Galaxies winds a drawn face).
// Undersides are left out (core::World lets characters through them), and
// so are walls' slivers under 0.01 m2. Galaxies gives most buildings'
// outsides no collision of their own (Mos Eisley's houses, cantina,
// guild halls, capitol): only their outside floor's edges stopped anyone,
// as walls 3 m high, so a rocket jump went over them, through the wall
// above and the roof, and into the building. Roofs are ground (landing on
// them from a rocket jump, a ship set down on one); walls stop people,
// vehicles and shots from outside, and let anyone inside out (core::World
// pushes a body only from in front of a face).
struct BuildingShell {
    std::vector<std::array<Vec3, 3>> roofs, walls;
};
BuildingShell building_shell(const StaticMesh& drawn);

// What stays of a building's outside wall's triangle (building_shell's
// walls, game space) against rooms' floors (any building's), as
// outside_floor_left does for floors: Galaxies' rooms needn't keep inside
// their building's outside (a cellar a meter wider than its house), and
// where one reaches past it, its outside's wall would stand in the room's
// air. A piece (split to 0.5 m across and 1 m high) with a room's floor
// under it on both sides (0.3 m off either way), less than 4 m down, goes;
// a wall with a room on one side only is that room's own outer wall, and
// stays. `dropped`, if given, counts the pieces left out.
std::vector<std::array<Vec3, 3>> shell_wall_left(const std::array<Vec3, 3>& whole,
                                                 const std::vector<std::array<Vec3, 3>>& rooms,
                                                 size_t* dropped = nullptr);

// Buildings' ways in from outside (their cell 0's passable portals, game
// space), where a building's outside's extent (Galaxies' collision box for
// its outside, which its players walked in through) is left out: the
// Rancher's house on Tatooine is two boxes, and the face of one stood 0.3 m
// out from its front door, from 0.3 m over its threshold up, so nobody got
// in. left_out_of(t) is what stays of a wall triangle: a piece (split to
// 0.5 m across and 1 m high near a way in) whose middle is within 0.6 m of a
// way in's plane, across its width (less 0.15 m at either side, its jambs)
// and from 0.3 m under its sill to 0.3 m over its top goes. `dropped`, if given, counts the pieces left out.
class DoorwayIndex {
public:
    explicit DoorwayIndex(const std::vector<std::vector<Vec3>>& ways_in);
    std::vector<std::array<Vec3, 3>> left_out_of(const std::array<Vec3, 3>& whole, size_t* dropped = nullptr) const;

private:
    struct Way {
        double px = 0, pz = 0;  // a corner
        double nx = 0, nz = 0;  // its plane's normal, across
        double u0 = 0, u1 = 0;  // its width along the plane
        double y0 = 0, y1 = 0;  // its sill and top
        double lo_x = 0, hi_x = 0, lo_z = 0, hi_z = 0;  // its box, with the reach
    };
    std::vector<Way> ways_;
    std::unordered_map<int64_t, std::vector<uint32_t>> cells_;
};

// A model's drawn surfaces as points about 0.25 m apart on a 0.5 m grid,
// glTF space: what its collision is measured against.
class DrawnPoints {
public:
    explicit DrawnPoints(const StaticMesh& drawn);
    // The highest drawn point within `near` m across of (x, z), between lo
    // and hi; lo if none.
    float top(float x, float z, float lo, float hi, float near = 0.35f) const {
        float best = lo;
        each_near(x, z, near, [&](const Vec3& d) {
            if (d.y >= lo && d.y <= hi) best = std::max(best, d.y);
        });
        return best;
    }
    // Whether anything is drawn within r m of p.
    bool near(Vec3 p, float r) const {
        bool found = false;
        each_near(p.x, p.z, r, [&](const Vec3& d) {
            if (!found && length(d - p) <= r) found = true;
        });
        return found;
    }
    // Every drawn point with x in [lo_x, hi_x] and z in [lo_z, hi_z].
    template <class F>
    void each_in(float lo_x, float hi_x, float lo_z, float hi_z, F&& visit) const {
        const int64_t x0 = int64_t(std::floor(lo_x / cell)), x1 = int64_t(std::floor(hi_x / cell));
        const int64_t z0 = int64_t(std::floor(lo_z / cell)), z1 = int64_t(std::floor(hi_z / cell));
        for (int64_t cx = x0; cx <= x1; ++cx) {
            for (int64_t cz = z0; cz <= z1; ++cz) {
                const auto found = grid_.find(cell_key(cx, cz));
                if (found == grid_.end()) continue;
                for (const Vec3& d : found->second) {
                    if (d.x >= lo_x && d.x <= hi_x && d.z >= lo_z && d.z <= hi_z) visit(d);
                }
            }
        }
    }
    // The directions its drawn triangles face, both ways (each within about
    // a degree of another left out).
    const std::vector<Vec3>& normals() const { return normals_; }
    // Whether p lies inside what's drawn: of 14 rays from it (the axes and
    // the cube's diagonals, skewed a little), at most 3 get away without
    // meeting a drawn triangle. Galaxies draws solids as shells, left open
    // where nothing shows (a wall's buried foot, its ends where the next one
    // meets it, a plinth's top under its column), so a few rays out through
    // those still count as inside.
    bool enclosed(Vec3 p) const;

private:
    static constexpr float cell = 0.5f, spacing = 0.25f;
    static int64_t cell_key(int64_t cx, int64_t cz) { return (cx << 32) ^ int64_t(uint32_t(int32_t(cz))); }
    static int64_t key(float x, float z) {
        return cell_key(int64_t(std::floor(x / cell)), int64_t(std::floor(z / cell)));
    }
    template <class F>
    void each_near(float x, float z, float r, F&& visit) const {
        const int reach = int(std::ceil(r / cell));
        for (int dx = -reach; dx <= reach; ++dx) {
            for (int dz = -reach; dz <= reach; ++dz) {
                const auto found = grid_.find(key(x + float(dx) * cell, z + float(dz) * cell));
                if (found == grid_.end()) continue;
                for (const Vec3& d : found->second) {
                    if (std::hypot(d.x - x, d.z - z) <= r) visit(d);
                }
            }
        }
    }
    std::unordered_map<int64_t, std::vector<Vec3>> grid_;
    std::vector<Vec3> normals_;
    std::vector<std::array<Vec3, 3>> triangles_;
};

// Bug reports 54 and 57: a model's collision cut to what's drawn of it, so
// no wall stands where nothing is seen. Both work in glTF space, `drawn`
// sampled from the model's drawn mesh (load_static_appearance's).
//
// clip_walls_to_drawn: its floors' edge walls (add_floor_collision's: each
// uncrossable edge 3 m high, four triangles) cut to the height the model is
// drawn along them (the middle of eight samples, within 0.35 m), and taken
// away where nothing is drawn over the floor. Galaxies' shuttleports kept
// people on their walkways with such edges: as 3 m walls they stood
// invisible over knee-high kerbs. Returns how many edges it lowered or took
// away; other triangles stay as they are.
size_t clip_walls_to_drawn(std::vector<std::array<Vec3, 3>>& walls, const DrawnPoints& drawn);

// clip_solids_to_drawn: its solid pieces (triangles joined by shared
// corners: a box, a cylinder, a hull) that stand more than 0.3 m over the
// highest point drawn over their own footprint brought down to it, and
// taken away with nothing drawn over them. One with no footprint (a lone
// upright face) stays. Then (bug report 143) each closed convex piece
// reaching more than 0.3 m past what's drawn inside it, any way (a
// cylinder round a tapering engine, which a tilted placement turns into a
// ledge in the air), is cut back to it: to the planes, through the drawn
// points inside it and the points of it inside what's drawn (enclosed: a
// box inside a pillar drawn as an open shell), facing its own faces' ways,
// its drawn triangles' and 64 more. Nothing drawn inside it, and none of it
// that's inside what's drawn, is ever cut away. Returns how many pieces it
// cut.
size_t clip_solids_to_drawn(std::vector<std::array<Vec3, 3>>& solids, const DrawnPoints& drawn);

// Bug report 214, follow-up: meters a model's collision may stand off what's
// drawn and still count as on it (fit_to_drawn leaves it as it is).
inline constexpr double drawn_fit_tolerance = 0.02;
// Meters of a solid's surface off what's drawn, either way, that fit_to_drawn
// puts on what's drawn (past it, it's not that surface's). Corellia's and the
// military's outpost walls are boxes standing up to 1.1 m off their thin
// drawn panels; a box round a mast or a frame, mostly over nothing drawn,
// stays as it is all the same.
inline constexpr double drawn_fit_solid_band = 1.2;
// Meters a floor-edge wall may stand in front of what's drawn and still be
// moved back onto it: a body's width (core's radius 0.3 m, both sides), so no
// one ever fitted in the gap between them. Higher up, once its foot has been,
// the drawn wall may lean back to drawn_fit_lean from it.
inline constexpr double drawn_fit_wall_band = 0.6;
inline constexpr double drawn_fit_lean = 1.5;
// Degrees: the gentlest drawn face a floor-edge wall's piece goes for, and is
// put in for. core::World stands a body on anything gentler (its walkable
// slope) and never stops one at it, so a piece gone for such a face left the
// edge open, and its back panel shut in whoever walked up the face behind it
// (admin report 282, the Darklighter cave's first tunnel).
inline constexpr double drawn_fit_wall_slope = 55;
// Meters the drawn faces fit_to_drawn puts in collision may stand off what's
// drawn once simplified into fewer, bigger triangles (Mos Eisley's adobe is
// drawn in hand-sized ones, and every triangle costs core::World's movement
// and shots).
inline constexpr double drawn_fit_simplify = 0.01;
// Meters a model is drawn high or across (the most of the two) under which its
// solids stay as Galaxies made them: furniture, crates, terminals, whose boxes
// are close enough, and whose drawn meshes would add more triangles than the
// rest of the town.
inline constexpr double drawn_fit_least_size = 3.0;
// Meters over a floor that fit_to_drawn keeps doorways (where no collision
// stood) clear of the drawn faces it puts in: a body's height (core::World's
// 1.8 m) and a little, so a tent's front lower than that over its door
// doesn't shut it.
inline constexpr double drawn_fit_doorway = 1.9;

// What fit_to_drawn changed.
struct DrawnFit {
    size_t solid_pieces = 0;  // pieces of its solids taken away for what's drawn there
    size_t wall_pieces = 0;   // pieces (0.5 m) of its floor-edge walls, likewise
    size_t drawn = 0;         // drawn triangles colliding in their place
    size_t doorways = 0;      // drawn triangles cut round a doorway (with `floors`)
};

// Bug report 214, follow-up: a model's collision put on what's drawn where
// the two disagree, so shots and bodies stop at the surface that's seen. glTF
// space, `drawn` the model's drawn mesh (load_static_appearance's). On Mos
// Eisley's adobe buildings the shots went 2 to 12 cm into the drawn walls
// (their own collision mesh lay inside them, not quite following the slope),
// and in front of the walls' feet their yards' floor-edge walls stood upright
// 26 to 48 cm out, so scorch marks and bodies hung in the air there.
//
// - `solids` (closed pieces facing out, or as wound), sampled every 0.5 m
//   against the drawn faces facing their way within drawn_fit_solid_band:
//   a triangle standing in front of them, more than drawn_fit_tolerance, at
//   more than a speck of its samples (2%), and with them, or open air beside
//   what's drawn, at every sample, goes whole. One over something drawn
//   deeper in at some samples (a doorway, a recess, a window, an open
//   shell's missing face) is split down to 1 m, its quarters going likewise
//   (at 1 m, those over that at no more than a quarter of their samples);
//   split into more than one piece every 2 m2 or so (a lattice), it stays
//   whole. One only on them or inside them stays, the drawn faces in front
//   of it added. A piece with nothing drawn near at half its samples or more
//   (a box round a mast or a frame) stays as it is.
// - `walls` (add_floor_collision's edge walls, four triangles each; others
//   stay as they are): a 0.5 m piece with drawn faces just behind it, facing
//   it, more than drawn_fit_tolerance off and no farther than
//   drawn_fit_wall_band (drawn_fit_lean over a piece that went at its foot),
//   goes.
// - Every drawn triangle facing a piece that went, within its reach, is
//   added to `solids` as drawn and facing out (core::World stops a body
//   only from in front of a face), but not hidden behind another drawn face
//   (a wall's face behind its trim). With `floors` (the model's, or a
//   building's, all its cells'), not in a doorway: a drawn triangle
//   reaching, drawn_fit_doorway or less over them, where no piece went and
//   no collision stood within drawn_fit_wall_band (that of `solids`,
//   `walls` and `standing`, the rest of a building's as it was: a tent's
//   front over its door, an arch over the way from one room to the next) is
//   cut in quarters down to 0.5 m, put in only where it faces one. Then in fewer, bigger triangles, within
//   drawn_fit_simplify. With `under`, only what's under that height (a
//   building's outside: building_shell collides from shell_least).
// - A wall's pieces stopped bodies both ways: with `backs`, the pieces that
//   went are added to it as they stood, facing the drawn wall put in their
//   place (one-sided, for core::blocks_characters and blocks_vehicles only:
//   what stops a body coming through the drawn wall from behind, where it
//   did); without, each drawn triangle put in their place is added turned
//   too.
DrawnFit fit_to_drawn(std::vector<std::array<Vec3, 3>>& solids, std::vector<std::array<Vec3, 3>>& walls,
                      const StaticMesh& drawn, double under = 1e30,
                      std::vector<std::array<Vec3, 3>>* backs = nullptr,
                      const std::vector<std::array<Vec3, 3>>* floors = nullptr,
                      const std::vector<std::array<Vec3, 3>>* standing = nullptr);

} // namespace swbfo::swg
