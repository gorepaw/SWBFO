#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "swbfo/core/heightfield.h"

namespace swbfo::swg {

// SWG procedural terrain (.trn, PTAT 0014): a tree of layers. Each layer has
// boundaries (where it applies, with feathered edges), filters (conditions on
// height, slope, a fractal, aspect, or the ground texture so far), and
// affectors (what it does), applied in file order together with nested
// sub-layers.
//
// Implemented: heights, ground textures (shader families), roads, and flora
// (which family grows where, and how thickly). Color, environment, and river
// affectors are parsed but ignored.

// How a boundary's or filter's edge eases from 0 to 1 (t its linear
// progress): linear t, ease in t^2, square root sqrt(t), and smoothstep
// t^2 (3 - 2t). Any other value in a file gives 0.
enum class Feather { linear = 0, ease_in = 1, square_root = 2, ease_in_out = 3, none = 4 };

// A fractal family (MFRC 0001): Galaxies' own multi-octave noise, the same
// values its client computes. Each family seeds its own random sequence (a
// Park-Miller minimal standard generator, read through a 322-entry shuffle
// table), which fills a classic 2D gradient-noise lattice: 256 gradient
// directions, each from two draws in [-1, 1) normalized, and a permutation
// shuffled with further draws. Octaves are summed at `octave_frequency`
// times the previous frequency and `octave_amplitude` times its weight,
// then scaled by the sum of the weights; the combination rule decides what
// each octave contributes. The result is not clamped (a plain sum maps
// [-1, 1] to [0, 1] but strays slightly outside it); bias and gain then
// reshape it, as the file asks.
struct Fractal {
    int32_t seed = 0;
    bool use_bias = false;
    float bias = 0.5f;
    bool use_gain = false;
    float gain = 0.7f;
    int32_t octaves = 2;
    float octave_frequency = 0;     // frequency multiplier per octave
    float octave_amplitude = 0.5f;  // amplitude multiplier per octave
    float frequency_x = 0.01f, frequency_z = 0.01f;
    float offset_x = 0, offset_z = 0;
    // What an octave adds (n its noise, about [-0.7, 0.7]): 0 and 1 n (the
    // sum mapped from [-1, 1] to [0, 1]), 2 1 - |n|, 3 |n|, 4 1 - n clamped
    // to [0, 1] first, 5 n clamped to [0, 1].
    int32_t combination = 0;

    void initialize();  // builds the noise lattice from the seed
    double sample(double x, double z) const;

    // The lattice: Galaxies' random sequence for `seed`, drawn as its client
    // draws it. Public for tests.
    struct Random {
        explicit Random(int32_t seed);
        int32_t next();

    private:
        int32_t state_ = 0, last_ = 0;
        std::array<int32_t, 322> shuffle_{};
    };
    double noise(double x, double z) const;  // one octave, about [-0.7, 0.7]

private:
    std::array<int32_t, 514> permutation_{};
    std::array<std::array<float, 2>, 514> gradients_{};
};

// A ground texture family (SFAM in the shader group): interchangeable
// shaders (variants of one surface) with selection weights.
struct ShaderFamily {
    struct Child {
        std::string shader;  // name under shader/, without extension
        float weight = 1;
    };
    int32_t id = 0;
    std::string name;
    std::string surface_properties;  // .iff describing the surface (sound, effects)
    std::array<uint8_t, 3> color{};  // the editor's map color
    float shader_size = 2;           // ASSUMPTION: meters per texture repeat
    float feather_clamp = 1;         // see TerrainAffector::feather_clamp
    std::vector<Child> children;
};

struct TerrainBoundary {
    enum class Kind { circle, rectangle, polygon, polyline } kind = Kind::circle;
    std::vector<std::array<double, 2>> points;  // polygon/polyline (x, z)
    double center_x = 0, center_z = 0, radius = 0;
    double min_x = 0, min_z = 0, max_x = 0, max_z = 0;
    double width = 0;  // polyline
    Feather feather = Feather::linear;
    double feather_amount = 0;  // circle/rectangle/polyline: fraction of size; polygon: meters
    // A local water table (polygon and rectangle boundaries): water stands at
    // `water_height` inside the boundary wherever the ground is lower.
    // Naboo's lakes, rivers and ocean are these.
    bool water = false;
    double water_height = 0;
    double water_shader_size = 2;  // meters per repeat (ASSUMPTION)
    std::string water_shader;      // shader/<name>.sht

    double amount(double x, double z) const;  // 0 outside, 1 inside, feathered between
};

struct TerrainFilter {
    enum class Kind { height, slope, fractal, direction, shader, ignored } kind = Kind::ignored;
    double min = 0, max = 0;  // height (m), slope or direction (degrees), or fractal value
    Feather feather = Feather::linear;
    double feather_amount = 0;  // fraction of the [min, max] range
    int32_t fractal_id = 0;
    double fractal_scale = 1;
    int32_t shader_family = 0;  // shader: passes where this family is the ground texture so far
};

// A road (AROA 0005): a polyline with fixed heights along it. Terrain within
// the road's width is set to the road's height and given its ground texture.
struct TerrainRoad {
    std::vector<std::vector<std::array<double, 3>>> segments;  // (x, height, z) polylines
    double width = 0;           // ASSUMPTION: full width (half on each side of the line)
    int32_t shader_family = 0;
    Feather height_feather = Feather::linear;
    double height_feather_amount = 0;  // fraction of the half width blended at the edges
    Feather shader_feather = Feather::linear;
    double shader_feather_amount = 0;
};

// A flora family (FFAM in the flora group): models placed on the ground,
// each chosen by weight. Byte layout read from the files: id, name, map
// color (3 bytes), density, floats (on water: Naboo's lily pads), then the
// children.
struct FloraFamily {
    struct Child {
        std::string appearance;  // under appearance/ (an .apt)
        float weight = 1;
        bool sway = false;
        float displacement = 0;  // how far it sways
        float period = 0;        // and how fast (seconds a sway)
        bool align_to_terrain = false;
        bool scale = false;
        float min_scale = 1, max_scale = 1;
    };
    int32_t id = 0;
    std::string name;
    std::array<uint8_t, 3> color{};
    float density = 1;
    bool floats = false;
    std::vector<Child> children;
};

// A radial family (RFAM in the radial group): flat sprites (grass, far tree
// cards), each child a shader. ASSUMPTION: a child's two sizes are its
// width's range, its height kept to its texture's shape.
struct RadialFamily {
    struct Child {
        std::string shader;  // under shader/, without extension
        float weight = 1;
        float distance = 0;
        float min_size = 1, max_size = 1;
        bool sway = false;
        float displacement = 0, period = 0;
        bool align_to_terrain = false;
        bool plus_shape = false;  // crossed cards rather than one
    };
    int32_t id = 0;
    std::string name;
    std::array<uint8_t, 3> color{};
    float density = 1;
    std::vector<Child> children;
};

// Flora's four kinds, as the terrain file's header places them: static
// collidable (trees, rocks), static non-collidable (bushes, ferns), radial
// (grass, near), far radial (distant cards).
enum class FloraKind : uint8_t { collidable = 0, non_collidable = 1, radial = 2, far_radial = 3 };
inline constexpr size_t flora_kinds = 4;

// Where a kind is placed (the header's): a grid of tiles `tile_size` meters
// across, drawn from `min_distance` to `max_distance` from the viewer.
struct FloraPlacement {
    float min_distance = 0, max_distance = 0;
    float tile_size = 0, tile_border = 0;
    int32_t seed = 0;
};

struct TerrainAffector {
    enum class Kind {
        height_constant,
        height_fractal,
        height_terrace,
        shader_constant,
        shader_replace,
        road,
        flora,
    } kind = Kind::height_constant;
    // 0 replace, 1 add, 2 subtract, 3 multiply, as Galaxies' own terrain
    // code has them (Tatooine's layer names agree: "START-flat" replaces,
    // "Xelric Raise" adds, "Ebe_subtract" cuts).
    int32_t operation = 0;
    double value = 0;       // constant height, fractal scale, or terrace step
    int32_t fractal_id = 0;
    double terrace_fraction = 0;

    // Ground textures. ASSUMPTION: a family is applied where the layer's
    // amount is above 0 and at least the feather clamp (the family's unless
    // overridden): the clamp cuts off the feathered edge. A clamp of 1 then
    // means "only where fully inside", and 0 "the whole feathered area".
    // Evidence: Tatooine's "Flat_Mos_texture" layer paints Mos Eisley's flat
    // area with a clamp override of 0, so 0 must mean visible, not "weight 0".
    int32_t shader_family = 0;     // the family to apply
    int32_t replaced_family = -1;  // shader_replace: only where this family is set
    bool use_feather_clamp = false;
    double feather_clamp = 1;

    TerrainRoad road;

    // Flora (AFSC, AFSN, AFDN, AFDF): a kind's family, or none (remove_all),
    // at its family's density unless overridden. ASSUMPTION: the latest wins
    // where the layer's amount is at least half (its feathered edge's middle;
    // the operation, 0 or 1 in the files, is ignored).
    // `flora_entry` indexes ProceduralTerrain::flora_entries (-1: remove).
    FloraKind flora_kind = FloraKind::collidable;
    int32_t flora_entry = -1;
};

// A kind's family at a density: what a flora affector sets.
struct FloraEntry {
    FloraKind kind = FloraKind::collidable;
    int32_t family = 0;
    float density = 1;
};

struct TerrainLayer {
    std::string name;
    bool enabled = true;
    bool invert_boundaries = false;
    bool invert_filters = false;
    std::vector<TerrainBoundary> boundaries;
    std::vector<TerrainFilter> filters;
    // File order: an affector, or (affector empty) the next child layer.
    struct Step {
        bool is_layer = false;
        TerrainAffector affector;
        size_t layer = 0;  // index into children
    };
    std::vector<Step> steps;
    std::vector<TerrainLayer> children;
    std::vector<std::string> water_names;  // the water boundaries' names, in order
};

// Where water stands: a surface height over an area (x, z outline).
struct WaterTable {
    std::string name;  // the boundary's (or its layer's) name
    double height = 0;
    std::vector<std::array<double, 2>> outline;
    std::string shader;  // its look: shader/<shader>.sht
    double shader_size = 2;
};

struct ProceduralTerrain {
    double map_size = 16384;
    // The header's global water table: water at this height everywhere the
    // ground is lower (unused on Naboo, whose water is all local tables).
    bool global_water = false;
    double global_water_height = 0;
    double global_water_shader_size = 2;
    std::string global_water_shader;
    std::map<int32_t, Fractal> fractals;
    std::vector<ShaderFamily> shader_families;
    std::vector<FloraFamily> flora_families;
    std::vector<RadialFamily> radial_families;
    std::array<FloraPlacement, flora_kinds> flora_placement{};
    std::vector<FloraEntry> flora_entries;  // every distinct one the affectors set
    std::vector<TerrainLayer> layers;

    const ShaderFamily* family(int32_t id) const;
    const FloraFamily* flora_family(int32_t id) const;
    const RadialFamily* radial_family(int32_t id) const;
    // Every water table: the global one (as the whole map) and each enabled
    // boundary's in enabled layers, in file order. Where tables overlap,
    // the water is at the highest (Theed's river at 3 m lies inside Naboo's
    // ocean rectangle at -210 m; Keren's ponds inside its plains' table).
    std::vector<WaterTable> water_tables() const;
};

ProceduralTerrain parse_procedural_terrain(std::span<const uint8_t> bytes);
// A standalone terrain layer file (terrain/*.lay: a structure's terrain
// modification, its template's terrainModificationFileName): its top-level
// layers (LAYR), in structure space. Throws on malformed data.
std::vector<TerrainLayer> parse_terrain_layer_file(std::span<const uint8_t> bytes);

// A baked square region centered at (center_x, center_z), `samples` per
// side, `spacing` meters apart. Row-major, rows along +Z.
struct TerrainGrid {
    double origin_x = 0, origin_z = 0;  // world position of sample (0, 0)
    double spacing = 1;
    int samples = 0;
    std::vector<float> heights;
    std::vector<int32_t> shaders;  // ground texture family id per sample, -1 for none
    // Per kind, per sample: an index into the terrain's flora_entries, -1 for none.
    std::array<std::vector<int16_t>, flora_kinds> flora;

    size_t index(int column, int row) const { return size_t(row) * size_t(samples) + size_t(column); }
    float at(int column, int row) const { return heights[index(column, row)]; }
    float sample_world(double x, double z) const;  // bilinear height; clamps to the grid
};

// Ramps up to building pads. A pad is a layer under 400 m across that
// flattens (a height constant, op 0). Galaxies' pads meet its ground about
// level, and with its own noise ours do too; this was for the stand-in
// noise used before, which could leave a pad's feathered edge a cliff
// (Bestine's military outpost on a 52-64 degree climb to its gate). Kept
// for a pad that needs it; no planet's bake uses it now. With `degrees`
// above 0, ground within `reach` m of a pad's flat top is brought to within
// that slope of the pad's height; another pad's flat top and a road's bed keep
// their heights. Only land near the pad's height is ramped: in full within
// `full` m of it, less and less beyond, not at all from `none` m, so the
// plateaus, mesas and valleys beside a pad stay as they are. Where the
// ground already meets the pad, nothing changes.
struct PadRamps {
    double degrees = 0;  // 0: none
    double reach = 60;   // m
    double full = 12;    // m
    double none = 24;    // m
    // What the bake did: pads found, samples moved, and samples moved only
    // part of the way (land more than `full` m off a pad's height).
    size_t pads = 0, samples = 0, left = 0;
};

TerrainGrid bake_terrain(const ProceduralTerrain& terrain, double center_x, double center_z, int samples,
                         double spacing, PadRamps* ramps = nullptr);

// Where Galaxies' placed objects (its world snapshot) say its ground was:
// an object standing on it (its origin at its foot), or a span over it (a
// bridge, a walkway) with the triangles of its walked deck, SWG space.
struct GroundMark {
    double x = 0, z = 0, y = 0;
    std::vector<std::array<std::array<double, 3>, 3>> deck;  // a span's; empty for an object on the ground
};

// Brings the bake to Galaxies' ground where its objects say it lies
// elsewhere. Made for the stand-in noise used before (Kor Vella's mesa holed
// down to 5 m under its buildings, Nym's Stronghold's walls buried in a
// hill); with Galaxies' own noise the bake already meets its objects, and
// the fit would fill the gorges its bridges cross, so no planet's bake uses
// it now. An object counts only
// among others (`least` within `cluster` m, itself included) and only if
// within `agree` m of their median height: a flagpole on a tower, plates on
// a table or a pier sunk in a canyon tells nothing of the ground. Where
// objects count, the ground's height is a plane through them (weighted
// within `kernel` m); ground within `keep` m of it stays as baked, ground
// `full` m or more off it is brought to it, and between, part of the way,
// as is ground the objects only reach weakly (at the edge of a town) - and
// only as far as the objects round it stand off the bake themselves, so
// ground they already stand on stays however the plane runs (a terraced
// town's plaza over the street beside it: Doaba Guerfel's fountain). Land
// beside what moved is ramped no steeper than `degrees`, out to `reach` m.
// Under a span's deck the ground is cut to `clearance` m beneath it, its
// banks no steeper than `bank_degrees`, if another span (a walkway's next
// piece) lies within `chain` m and 4 m of its height: walkways and bridges
// come in chains, and a piece on its own (a pier fallen into a canyon) is
// left out. Ahead of a chain's free end (no other deck within 3 m of it)
// the ground is cut to rise from its deck no steeper than `degrees`, as wide
// as the deck, `end_reach` m out, so the way off it climbs to the ground
// beyond: Deeja Peak's walkway ends 20 m under its plaza's corner. And it
// is raised to the deck, level for `land` m (or as far as the ground ahead,
// within `end_reach`, comes back up to it) and then falling away no steeper
// than `degrees` (beside it too), so the deck lands on ground: the same
// walkway's other end stopped 30 m short of its shuttleport's pad, over a
// dip the stand-in noise sank 10 m.
struct ObjectFit {
    double cluster = 16, agree = 3;
    size_t least = 3;
    double kernel = 24;
    double keep = 1, full = 3;
    double degrees = 35, reach = 80;
    double clearance = 0.3, bank_degrees = 70, chain = 40, end_reach = 40, land = 8;
    // What it did: ground objects given and counted, spans given and
    // used, chains' free ends, samples raised and lowered to the objects,
    // raised to free ends, cut under and ahead of spans, and moved by the
    // ramps beside them.
    size_t marks = 0, used = 0, spans = 0, spans_used = 0, ends = 0;
    size_t raised = 0, lowered = 0, landed = 0, cut = 0, ramped = 0;
};

void fit_to_objects(TerrainGrid& grid, const std::vector<GroundMark>& marks, ObjectFit& fit);

// A trail laid where the bake leaves a place no one can walk to (made for
// the stand-in noise used before, which put the Droid Factory's bunker on a
// knoll ringed by 55-70 degree slopes): a polyline (x, z, and
// a height, NaN for the ground's there) `width` m wide, level across, its
// height along it the ground's but rising and falling no steeper than
// `degrees`, pinned at the points given a height (and between two such
// points a straight run from one to the other: a causeway, as from a
// pier over water to its shore); the land beside it banked no steeper
// than `bank_degrees`, out to
// `reach` m. Last, after the fit. A trail can bank more steeply or less far
// than TrailLay's (its own `bank_degrees` and `reach`, NaN: the lay's): a
// raised rim that closes a gap round a model and has to stop short of the
// ground in front of it (the Darklighter cave's back, Tatooine: its rock
// stood 7 to 9 m over the ground behind it, open to the outside).
struct TerrainTrail {
    std::vector<std::array<double, 3>> points;
    double width = 6;
    double bank_degrees = std::numeric_limits<double>::quiet_NaN();
    double reach = std::numeric_limits<double>::quiet_NaN();
    // False (Flora = no): nothing grows on its bed, no ground cover and no
    // tree or rock (swgtool export-flora --trails): a pad levelled for a
    // ship in a wood (Dathomir's Trade Outpost).
    bool flora = true;
    // False (Cut = no): it only raises the ground, its bed and its banks,
    // never lowers it: a hill laid over a cave's tunnel where the tunnel
    // runs out of the ground beside higher ground (Talus's Selonian Den
    // under its ridge: banked both ways, it cut the ridge 59 m down;
    // admin reports 376, 377).
    bool cut = true;
};
// How far (x, z) is from a trail's line, and the half width of its bed (as
// lay_trails lays it on samples `spacing` apart: half its width and a
// sample's diagonal).
double trail_distance(const TerrainTrail& trail, double x, double z);
double trail_bed_half(const TerrainTrail& trail, double spacing);
struct TrailLay {
    double degrees = 30, bank_degrees = 35, reach = 60;
    size_t laid = 0, banked = 0;  // samples set to a trail's bed, and moved by its banks
};
void lay_trails(TerrainGrid& grid, const std::vector<TerrainTrail>& trails, TrailLay& lay);

// Where Galaxies levels the ground under a placed object: its template's
// terrain layer (terrainModificationFileName, a terrain/*.lay), which its
// client lays round the object as it stands. Each height constant in the
// layer that replaces (operation 0) sets the ground, within that layer's
// boundaries and feathered out as they are, to the object's height plus the
// constant (0 in every one seen). Galaxies' snapshot objects stand on ground
// its terrain file already levels; the buildings its servers spawned out in
// the country (the Legacy's warehouses and bunkers: our hub [place]s) had
// only this, and without it one on a slope stood half buried, its downhill
// side in the air (Janus's warehouse south of Anchorhead, 4.8 m under the
// hillside on one side and 7.9 m over it on the other: player report,
// 2026-12-27).
struct GroundPad {
    std::string name;     // what it is, for logs
    double x = 0, z = 0;  // where it stands (Galaxies space)
    double height = 0;    // its origin's height
    // Its own +x and +z in the world (Galaxies x z), as it's turned.
    double x_axis_x = 1, x_axis_z = 0, z_axis_x = 0, z_axis_z = 1;
    struct Area {
        TerrainBoundary boundary;  // its own space (Galaxies')
        double height = 0;         // meters over its origin
    };
    std::vector<Area> areas;

    // A world position (Galaxies x z) in its own space.
    std::array<double, 2> local(double wx, double wz) const;
    // How far from its origin any area reaches.
    double reach() const;
};
// A terrain layer file's levelling areas (GroundPad::Area): every enabled
// layer's boundaries (circles and rectangles) under each of its replacing
// height constants.
std::vector<GroundPad::Area> pad_areas(const std::vector<TerrainLayer>& layers);
struct PadFlatten {
    size_t pads = 0, samples = 0;  // pads laid, samples they moved
};
// Levels the grid under each pad in turn. After the trails: a pad's level
// ground is what its object stands on.
void flatten_pads(TerrainGrid& grid, const std::vector<GroundPad>& pads, PadFlatten& out);
// How far the ground, `ground(x, z)` (Galaxies space), strays from a pad's
// height where the pad levels it fully (amount 1), looked at every `step` m:
// its highest rise over the pad (a building buried) and deepest drop under
// it (a building in the air), and where.
struct PadMisfit {
    double rise = 0, drop = 0;
    std::array<double, 2> rise_at{}, drop_at{};
    size_t samples = 0;
};
template <class Ground>
PadMisfit pad_misfit(const GroundPad& pad, Ground&& ground, double step = 2) {
    PadMisfit out;
    const double r = pad.reach();
    for (double dz = -r; dz <= r; dz += step) {
        for (double dx = -r; dx <= r; dx += step) {
            const double wx = pad.x + dx, wz = pad.z + dz;
            const auto [lx, lz] = pad.local(wx, wz);
            for (const GroundPad::Area& a : pad.areas) {
                if (a.boundary.amount(lx, lz) < 0.999) continue;
                const double off = double(ground(wx, wz)) - (pad.height + a.height);
                ++out.samples;
                if (off > out.rise) out.rise = off, out.rise_at = {wx, wz};
                if (-off > out.drop) out.drop = -off, out.drop_at = {wx, wz};
            }
        }
    }
    return out;
}

// For debugging: every layer and affector that touches the point (x, z), in
// order, with the layer's amount there and the resulting height and texture.
std::vector<std::string> trace_terrain(const ProceduralTerrain& terrain, double x, double z);

// A bake's samples (`samples` a side, `spacing` m apart, sample (0, 0) at
// Galaxies origin_x, origin_z; columns along Galaxies x, rows along z) within
// `reach` m of the middle of a cell of export-city's terrain holes that isn't
// plain terrain (taken away, hidden or a lid: core::TerrainHoles, in game
// space, x = -Galaxies x): 1 there, by sample, row by row. export-flora grows
// nothing there: the ground there is in a room, not out in the open.
std::vector<uint8_t> samples_near_holes(const std::vector<swbfo::core::TerrainHoles>& patches, int samples,
                                        double spacing, double origin_x, double origin_z, double reach);

} // namespace swbfo::swg
