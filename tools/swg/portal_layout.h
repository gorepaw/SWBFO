#pragma once

#include <array>
#include <cstdint>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "common/math.h"

namespace swbfo::swg {

// A portalized building (.pob, PRTO 0003/0004): cells (rooms) connected by
// portals (doorway polygons). Cell 0 is the exterior shell; the rest are
// interiors. All cells share the building's coordinate frame (SWG space).
struct PortalLayout {
    struct CellPortal {
        int32_t portal = 0;       // index into `portals`
        int32_t target_cell = 0;  // the cell on the other side
        bool passable = true;
        bool clockwise = false;   // which side of the shared polygon faces this cell
        std::string door_style;   // empty: open doorway
        bool has_door_hardpoint = false;
        Mat4 door_transform;      // where the door object sits
    };

    struct Light {
        enum class Kind { ambient = 0, parallel = 1, point = 2 };
        Kind kind = Kind::ambient;
        std::array<float, 4> diffuse{};   // a, r, g, b
        std::array<float, 4> specular{};  // a, r, g, b
        // Parallel lights shine along -Z: +Z points toward the light. Inferred
        // from the usual cell rig of two bright warm lights and one dim bluish
        // one: this way the bright ones shine down and the dim one up from the
        // floor (a bounce light). The other reading would light rooms from below.
        Mat4 transform;
        std::array<float, 3> attenuation{};  // constant, linear, quadratic
    };

    struct Cell {
        std::string name;
        bool can_see_parent = false;  // the exterior is visible from inside
        std::string appearance;       // .msh or .lod
        std::string floor;            // .flr, or empty
        std::vector<CellPortal> portals;
        std::vector<Light> lights;
    };

    std::vector<std::vector<Vec3>> portals;  // shared doorway polygons
    std::vector<Cell> cells;
};

// Throws std::runtime_error on unsupported or malformed data.
PortalLayout parse_portal_layout(std::span<const uint8_t> bytes);

// Where a door stands in a doorway (a portal polygon) that names a door style
// but has no hardpoint, as the player corvette's 116 do: as every one of the
// dungeon corvette's 116 hardpoints sits in its doorway. Under the doorway's
// middle, 0.2 m below its bottom edge (on the floor); +y up; +z across the
// doorway (its level normal, the way with +z, else -x); +x = y cross z.
Mat4 doorway_door_transform(const std::vector<Vec3>& polygon);

// A walkable floor (.flr, FLOR 0003-0006): the triangles characters stand on.
// Characters can't leave a floor across an uncrossable edge, so a floor's
// uncrossable boundary edges are its walls. Furniture and walls are cut out
// of the floor, and stairs are ramps.
struct FloorMesh {
    struct Triangle {
        std::array<uint32_t, 3> corners{};
        // Per edge k (corner k to corner k+1):
        std::array<int32_t, 3> neighbors{};  // triangle across the edge, or -1 on the boundary
        std::array<bool, 3> crossable{};     // interior edges, doorways, and exits to open ground
        std::array<int32_t, 3> portal{};     // index into the cell's portals for doorway edges, else -1
    };
    std::vector<Vec3> vertices;
    std::vector<Triangle> triangles;
    // Triangles from this index on were put in over the room's drawn floor
    // (extend_floor_over_drawn); none for a floor as Galaxies made it.
    size_t drawn_from = size_t(-1);
    // The wall pieces (wall_pieces_below's, by their middles to the
    // millimetre) that stand between such a floor and Galaxies' at its
    // height: left out, the two are walked across.
    std::set<std::array<int32_t, 3>> open_pieces;
};

FloorMesh parse_floor(std::span<const uint8_t> bytes);

// The floor's walls: boundary edges that can't be crossed, as vertex pairs.
std::vector<std::array<Vec3, 2>> floor_walls(const FloorMesh& floor);

// How high a wall along a-b (one of floor_walls') may rise: `most`, or less
// where the same floor runs over it (a ramp over a room's edge under it), to
// a little under that floor, so it doesn't stick up through it. Galaxies'
// edges bound only their own floor; a wall through the ramp above would bar
// the ramp (the Death Watch Bunker's storage room).
float wall_height_below(const FloorMesh& floor, Vec3 a, Vec3 b, float most);

// The wall along a-b (one of floor_walls') as pieces, each as high as
// wall_height_below lets its own stretch rise (pieces of the same height
// joined): where the floor runs over only part of an edge, only that part's
// wall is lowered. One piece, `most` high, where nothing runs over it.
// Admin report 372: the top edge of the stairs up to Jabba's dais runs 1.3 m
// under the ledge in front of his throne and 1.3 m along a gap in the floor
// that Galaxies walls off; lowered to 0.31 m along all of it, the wall was
// stepped over into the gap and through the throne room's floor.
struct WallPiece {
    Vec3 a, b;
    float height = 0;
};
std::vector<WallPiece> wall_pieces_below(const FloorMesh& floor, Vec3 a, Vec3 b, float most);

// A drawn triangle in SWG space and the way it faces (unit), out of the
// surface it's drawn on (into the room, for a room's).
struct DrawnFace {
    std::array<Vec3, 3> t;
    Vec3 n;
};

// Admin report 379 ("little invisible walls", caves): a cave room's floor
// (.flr) stops short of its drawn rock, and export-city stands a 3 m wall on
// every edge it can't be crossed at; fit_to_drawn puts the drawn rock in a
// wall's place only where the rock is steeper than a body stands on. Where
// the rock carries on from the floor gently and level with it (a ledge at a
// bend), the wall stood in the open, across rock that looks walkable, in
// every cave model (150-460 m2 of such rock each).
//
// This carries the floor over that rock: the drawn faces facing up no
// steeper than drawn_floor_slope, with drawn_floor_headroom clear over them
// and none of them within drawn_floor_opening_clear of a doorway (`openings`,
// the room's portals: no floor runs into the next room's or out of the
// cave), that the floor's uncrossable edges meet within drawn_floor_reach
// across and drawn_floor_level up or down, and those meeting them in turn,
// no more than drawn_floor_rise over or under where they began. They're
// added as triangles of the floor (from drawn_from on, linked where they
// share an edge), so their own edges stand walls where the rock stops:
// at its steep faces, which fit_to_drawn puts in the walls' place, or over a
// drop. The wall pieces between the floor and them, either side level and
// at least one side theirs, are left out (open_pieces). Galaxies' floor is
// unchanged, and walls lowered under a floor over them (wall_height_below)
// go by Galaxies' floor alone. Returns the area added (m2).
inline constexpr float drawn_floor_slope = 55;           // degrees: Movement's steepest walk, fit_to_drawn's wall
inline constexpr float drawn_floor_level = 0.35f;        // m: under a step up (0.5 m)
inline constexpr float drawn_floor_reach = 0.2f;         // m across an edge to the rock
inline constexpr float drawn_floor_headroom = 1.9f;      // m clear over it
inline constexpr float drawn_floor_rise = 1.5f;          // m
inline constexpr float drawn_floor_opening_clear = 0.6f; // m
double extend_floor_over_drawn(FloorMesh& floor, const std::vector<DrawnFace>& drawn,
                               const std::vector<std::vector<Vec3>>& openings);

} // namespace swbfo::swg
