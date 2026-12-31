// Terrain boundaries, fractals, and layer evaluation on synthetic data.

#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

#include "swg/terrain.h"

using namespace swbfo::swg;

namespace {

int failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                \
        }                                                              \
    } while (0)

bool near(double a, double b, double tolerance = 1e-6) {
    return std::fabs(a - b) < tolerance;
}

void test_circle() {
    TerrainBoundary circle;
    circle.kind = TerrainBoundary::Kind::circle;
    circle.radius = 100;
    circle.feather_amount = 0.5;  // feather over the outer 50 m
    CHECK(near(circle.amount(0, 0), 1));
    CHECK(near(circle.amount(40, 0), 1));
    // Linear in the squared distance: at 75 m, 1 - (75^2 - 50^2) / (100^2 - 50^2).
    CHECK(near(circle.amount(75, 0), 1 - (75.0 * 75 - 2500) / 7500));
    CHECK(near(circle.amount(100, 0), 0));
    CHECK(near(circle.amount(0, 150), 0));
    circle.feather = Feather::square_root;
    CHECK(near(circle.amount(75, 0), std::sqrt(1 - (75.0 * 75 - 2500) / 7500)));
}

void test_polygon() {
    TerrainBoundary square;
    square.kind = TerrainBoundary::Kind::polygon;
    square.points = {{0, 0}, {100, 0}, {100, 100}, {0, 100}};
    square.feather_amount = 10;  // meters
    CHECK(near(square.amount(50, 50), 1));
    CHECK(near(square.amount(5, 50), 0.5));
    CHECK(near(square.amount(-5, 50), 0));
}

void test_fractal() {
    // Galaxies' random sequence: the minimal standard generator (16807 x
    // mod 2^31 - 1) through its shuffle table. Seed 0 starts the generator
    // at 1; reference values worked out by hand from that definition.
    {
        Fractal::Random random(0);
        int64_t x = 1;
        std::vector<int64_t> table(322);
        for (int i = 329; i >= 0; --i) {
            x = x * 16807 % 2147483647;
            if (i < 322) table[size_t(i)] = x;
        }
        int64_t last = table[0];
        for (int k = 0; k < 1000; ++k) {
            x = x * 16807 % 2147483647;
            const size_t slot = size_t(double(last) / 6669205.0);
            last = table[slot];
            table[slot] = x;
            CHECK(random.next() == last);
        }
    }
    Fractal f;
    f.seed = 1234;
    f.octaves = 3;
    f.octave_frequency = 2;
    f.frequency_x = f.frequency_z = 0.01f;
    f.initialize();
    double lo = 1, hi = 0;
    for (int i = 0; i < 2000; ++i) {
        const double v = f.sample(i * 7.3, i * -3.1);
        lo = std::min(lo, v);
        hi = std::max(hi, v);
    }
    CHECK(lo > -0.1 && hi < 1.1 && hi - lo > 0.2);  // about [0, 1], and not constant
    CHECK(near(f.noise(7, -3), 0));  // gradient noise is 0 on its lattice
    Fractal same = f;
    same.initialize();
    CHECK(near(f.sample(123.4, 567.8), same.sample(123.4, 567.8)));  // deterministic
    // Turbulence (|n|) never falls below 0.
    f.combination = 3;
    for (int i = 0; i < 500; ++i) CHECK(f.sample(i * 11.1, i * 5.3) >= 0);
}

void test_terrace() {
    // 10 m steps, flat for the first 40% of each: 3 m stays at the foot (0),
    // 7 m is halfway up the ramp from 4 m to 10 m (5 m).
    const auto terraced = [](double h) {
        ProceduralTerrain t;
        TerrainLayer layer;
        layer.steps.push_back({.affector = {.kind = TerrainAffector::Kind::height_constant, .operation = 0, .value = h}});
        layer.steps.push_back(
            {.affector = {.kind = TerrainAffector::Kind::height_terrace, .value = 10, .terrace_fraction = 0.4}});
        t.layers = {layer};
        return bake_terrain(t, 0, 0, 3, 1.0).heights[4];
    };
    CHECK(near(terraced(3), 0, 1e-4));
    CHECK(near(terraced(7), 5, 1e-4));
    CHECK(near(terraced(14), 10, 1e-4));
}

void test_layers() {
    // Replace with 10 everywhere, then add 5 inside a circle.
    ProceduralTerrain terrain;
    TerrainLayer base;
    base.steps.push_back({.affector = {.kind = TerrainAffector::Kind::height_constant, .operation = 0, .value = 10}});
    TerrainLayer bump;
    TerrainBoundary circle;
    circle.kind = TerrainBoundary::Kind::circle;
    circle.radius = 20;
    bump.boundaries.push_back(circle);
    bump.steps.push_back({.affector = {.kind = TerrainAffector::Kind::height_constant, .operation = 1, .value = 5}});
    terrain.layers = {base, bump};

    const TerrainGrid grid = bake_terrain(terrain, 0, 0, 101, 1.0);  // -50..50 m
    CHECK(near(grid.sample_world(0, 0), 15));
    CHECK(near(grid.sample_world(40, 40), 10));

    // A disabled layer does nothing.
    terrain.layers[1].enabled = false;
    CHECK(near(bake_terrain(terrain, 0, 0, 101, 1.0).sample_world(0, 0), 10));
}

TerrainBoundary circle_at(double x, double radius, double feather) {
    TerrainBoundary circle;
    circle.kind = TerrainBoundary::Kind::circle;
    circle.center_x = x;
    circle.radius = radius;
    circle.feather_amount = feather;
    return circle;
}

void test_shaders() {
    ProceduralTerrain terrain;
    terrain.shader_families = {{.id = 1, .name = "sand"}, {.id = 2, .name = "rock"}, {.id = 3, .name = "road"}};
    // Sand everywhere.
    TerrainLayer base;
    base.steps.push_back({.affector = {.kind = TerrainAffector::Kind::shader_constant, .shader_family = 1}});
    // Rock in a circle feathered over its outer half; the default clamp (1)
    // keeps it to where the layer is fully on.
    TerrainLayer rock;
    rock.boundaries.push_back(circle_at(0, 20, 0.5));
    rock.steps.push_back({.affector = {.kind = TerrainAffector::Kind::shader_constant, .shader_family = 2}});
    // A clamp override of 0 spreads a texture over the whole feathered area.
    TerrainLayer wide;
    wide.boundaries.push_back(circle_at(40, 10, 0.5));
    wide.steps.push_back({.affector = {.kind = TerrainAffector::Kind::shader_constant,
                                       .shader_family = 2,
                                       .use_feather_clamp = true,
                                       .feather_clamp = 0}});
    // Replace rock with road, but only where rock is (shader filter + replace).
    TerrainLayer replace;
    TerrainFilter on_rock;
    on_rock.kind = TerrainFilter::Kind::shader;
    on_rock.shader_family = 2;
    replace.filters.push_back(on_rock);
    replace.boundaries.push_back(circle_at(0, 5, 0));
    replace.steps.push_back(
        {.affector = {.kind = TerrainAffector::Kind::shader_replace, .shader_family = 3, .replaced_family = 2}});
    terrain.layers = {base, rock, wide, replace};

    const TerrainGrid grid = bake_terrain(terrain, 20, 0, 121, 1.0);  // x -40..80
    const auto shader_at = [&](double x) { return grid.shaders[grid.index(int(std::lround(x - grid.origin_x)), 60)]; };
    CHECK(shader_at(-30) == 1);  // outside everything
    CHECK(shader_at(8) == 2);    // fully inside the rock circle
    CHECK(shader_at(15) == 1);   // rock's feathered edge: amount < 1
    CHECK(shader_at(48) == 2);   // the clamp-0 circle's feathered edge still counts
    CHECK(shader_at(2) == 3);    // replaced inside the small circle
}

void test_road() {
    ProceduralTerrain terrain;
    terrain.shader_families = {{.id = 7, .name = "road"}};
    TerrainLayer base;
    base.steps.push_back({.affector = {.kind = TerrainAffector::Kind::height_constant, .operation = 0, .value = 10}});
    TerrainLayer road_layer;
    TerrainAffector road{.kind = TerrainAffector::Kind::road};
    road.road.segments = {{{-50, 4, 0}, {50, 4, 0}}};  // along X at height 4
    road.road.width = 8;
    road.road.shader_family = 7;
    road.road.height_feather_amount = 0.5;  // outer half of each side blends
    road_layer.steps.push_back({.affector = road});
    terrain.layers = {base, road_layer};

    const TerrainGrid grid = bake_terrain(terrain, 0, 0, 41, 1.0);  // -20..20
    CHECK(near(grid.sample_world(0, 0), 4));     // on the road
    CHECK(near(grid.sample_world(0, 1), 4));     // inside the unfeathered core (2 m)
    CHECK(near(grid.sample_world(0, 3), 7));     // halfway through the 2 m feather: weight 0.5
    CHECK(near(grid.sample_world(0, 10), 10));   // off the road
    CHECK(grid.shaders[grid.index(20, 20)] == 7);
    CHECK(grid.shaders[grid.index(20, 30)] == -1);
}

// A pad flattened 10 m over level ground gets a ramp, not a cliff; another
// pad's flat top and a road's bed keep their heights; between two pads too
// close for the slope the ground goes halfway; and a mesa beside a pad, land
// far off its height, stays.
void test_pad_ramps() {
    ProceduralTerrain terrain;
    TerrainLayer base;
    base.steps.push_back({.affector = {.kind = TerrainAffector::Kind::height_constant, .operation = 0, .value = 0}});
    TerrainLayer high;  // flat top within 18 m of x 0 (its outer 2 m feathered)
    high.boundaries.push_back(circle_at(0, 20, 0.1));
    high.steps.push_back({.affector = {.kind = TerrainAffector::Kind::height_constant, .operation = 0, .value = 10}});
    TerrainLayer low;  // a pad at ground level, its top 8 m off the high one's (x 26..38)
    low.boundaries.push_back(circle_at(32, 6, 0));
    low.steps.push_back({.affector = {.kind = TerrainAffector::Kind::height_constant, .operation = 0, .value = 0}});
    TerrainLayer road_layer;  // 12 m off the high one's top
    TerrainAffector road{.kind = TerrainAffector::Kind::road};
    road.road.segments = {{{-80, 0, -30}, {80, 0, -30}}};
    road.road.width = 4;
    road_layer.steps.push_back({.affector = road});
    terrain.layers = {base, high, low, road_layer};

    const TerrainGrid cliff = bake_terrain(terrain, 0, 0, 161, 1.0);  // -80..80
    CHECK(near(cliff.sample_world(-22, 0), 0));

    PadRamps ramps{.degrees = 35};
    const TerrainGrid grid = bake_terrain(terrain, 0, 0, 161, 1.0, &ramps);
    const double slope = std::tan(35 * 3.14159265358979323846 / 180);
    CHECK(near(grid.sample_world(10, 0), 10));                     // the top
    CHECK(near(grid.sample_world(-24, 0), 10 - slope * 6, 0.05));  // 6 m down the ramp
    CHECK(near(grid.sample_world(-40, 0), 0));                     // past the ramp's foot (32 m)
    CHECK(near(grid.sample_world(32, 0), 0));                      // the low pad's top
    CHECK(near(grid.sample_world(0, -30), 0));                     // the road
    // 6 m from the high top, 2 m from the low (its top starts at 26: an
    // unfeathered circle's edge is inside it): halfway between the ramps.
    CHECK(near(grid.sample_world(24, 0), (10 - slope * 6 + slope * 2) / 2, 0.05));
    CHECK(ramps.pads == 2 && ramps.samples > 0 && ramps.left == 0);

    // A pad 30 m under a mesa's top: the mesa (30 m off it) isn't cut down.
    TerrainLayer mesa;
    mesa.steps.push_back({.affector = {.kind = TerrainAffector::Kind::height_constant, .operation = 0, .value = 30}});
    TerrainLayer floor;
    floor.boundaries.push_back(circle_at(0, 10, 0));
    floor.steps.push_back({.affector = {.kind = TerrainAffector::Kind::height_constant, .operation = 0, .value = 0}});
    terrain.layers = {mesa, floor};
    PadRamps none{.degrees = 35};
    const TerrainGrid cut = bake_terrain(terrain, 0, 0, 161, 1.0, &none);
    CHECK(near(cut.sample_world(12, 0), 30) && near(cut.sample_world(30, 0), 30));
    CHECK(none.pads == 1 && none.samples == 0);
}

// A level grid `samples` x `samples`, 1 m apart round (0, 0), at `height`.
TerrainGrid level_grid(int samples, float height) {
    TerrainGrid grid;
    grid.samples = samples;
    grid.spacing = 1;
    grid.origin_x = grid.origin_z = -(samples - 1) * 0.5;
    grid.heights.assign(size_t(samples) * size_t(samples), height);
    return grid;
}

// Objects standing 10 m over the bake (a mesa the noise left out) bring the
// ground up to them, ramped down no steeper than 35 degrees; a flagpole on a
// tower among them and an object on its own count for nothing.
void test_object_fit() {
    TerrainGrid grid = level_grid(201, 0);
    std::vector<GroundMark> marks;
    for (int i = -1; i <= 1; ++i) {
        for (int j = -1; j <= 1; ++j) {
            marks.push_back({i * 6.0, j * 6.0, 10, {}});
        }
    }
    marks.push_back({1, 1, 30, {}});      // on a tower
    marks.push_back({-80, -80, 50, {}});  // alone
    ObjectFit fit;
    fit_to_objects(grid, marks, fit);
    CHECK(fit.marks == 11 && fit.used == 9 && fit.raised > 0 && fit.lowered == 0);
    CHECK(near(grid.sample_world(0, 0), 10, 0.05));
    CHECK(near(grid.sample_world(6, -6), 10, 0.05));
    CHECK(near(grid.sample_world(90, 0), 0));
    CHECK(near(grid.sample_world(-80, -80), 0));
    const double slope = std::tan(35 * 3.14159265358979323846 / 180);
    bool gentle = true, down = true;
    for (int x = 0; x < 99; ++x) {
        const double a = grid.sample_world(x, 0), b = grid.sample_world(x + 1, 0);
        gentle = gentle && std::abs(b - a) <= slope + 0.01;
        down = down && b <= a + 0.01;
    }
    CHECK(gentle && down);
}

// A walkway's two pieces under a ridge 10 m over their deck: the ground under
// them is cut to just beneath it, its banks steep but not sheer; a piece on
// its own (fallen into a canyon) cuts nothing.
void test_span_cut() {
    TerrainGrid grid = level_grid(101, 20);
    const auto piece = [](double x0, double x1, double y) {
        GroundMark mark{(x0 + x1) / 2, 0, y, {}};
        mark.deck.push_back({{{x0, y, -2}, {x1, y, -2}, {x1, y, 2}}});
        mark.deck.push_back({{{x0, y, -2}, {x1, y, 2}, {x0, y, 2}}});
        return mark;
    };
    std::vector<GroundMark> marks = {piece(-20, 0, 10), piece(0, 20, 10), piece(35, 45, 5)};
    ObjectFit fit;
    fit_to_objects(grid, marks, fit);
    CHECK(fit.spans == 3 && fit.spans_used == 2 && fit.cut > 0 && fit.ends == 2);
    // Off its free ends (the pieces' meeting at x 0 isn't one), a cut rising at 35 degrees.
    const double rise = std::tan(35 * 3.14159265358979323846 / 180);
    CHECK(grid.sample_world(25, 0) <= 9.7 + rise * 5 + 0.05 && grid.sample_world(-25, 0) <= 9.7 + rise * 5 + 0.05);
    CHECK(grid.sample_world(0, 0) <= 9.71 && grid.sample_world(-15, 1.5) <= 9.71 && grid.sample_world(19, -2) <= 9.71);
    CHECK(near(grid.sample_world(0, 30), 20));
    CHECK(grid.sample_world(0, 6) < 20);
    CHECK(near(grid.sample_world(40, 0), 20));
    const double bank = std::tan(70 * 3.14159265358979323846 / 180);
    bool steady = true;
    for (int z = 0; z < 30; ++z) {
        steady = steady && grid.sample_world(0, z + 1) - grid.sample_world(0, z) <= bank + 0.01;
    }
    CHECK(steady);
}

// The same walkway 10 m over level ground: off each free end the ground comes
// up to its deck, level for 8 m and then falling away (and to the sides) no
// steeper than 35 degrees; under its middle it stays.
void test_span_landing() {
    TerrainGrid grid = level_grid(121, 0);
    const auto piece = [](double x0, double x1, double y) {
        GroundMark mark{(x0 + x1) / 2, 0, y, {}};
        mark.deck.push_back({{{x0, y, -2}, {x1, y, -2}, {x1, y, 2}}});
        mark.deck.push_back({{{x0, y, -2}, {x1, y, 2}, {x0, y, 2}}});
        return mark;
    };
    std::vector<GroundMark> marks = {piece(-20, 0, 10), piece(0, 20, 10)};
    ObjectFit fit;
    fit_to_objects(grid, marks, fit);
    CHECK(fit.ends == 2 && fit.landed > 0 && fit.ramped > 0);
    const double rise = std::tan(35 * 3.14159265358979323846 / 180);
    CHECK(near(grid.sample_world(24, 0), 9.7, 0.05) && near(grid.sample_world(-24, 0), 9.7, 0.05));
    CHECK(near(grid.sample_world(38, 0), 9.7 - rise * 10, 0.1));
    CHECK(near(grid.sample_world(0, 0), 0) && near(grid.sample_world(24, 30), 0));
    CHECK(grid.sample_world(24, 8) < 9.7 && grid.sample_world(24, 8) > 0);
    bool gentle = true;
    for (int x = 20; x < 59; ++x) {
        gentle = gentle && std::abs(grid.sample_world(x + 1, 0) - grid.sample_world(x, 0)) <= rise + 0.01;
    }
    for (int z = 0; z < 30; ++z) {
        gentle = gentle && std::abs(grid.sample_world(24, z + 1) - grid.sample_world(24, z)) <= rise + 0.01;
    }
    CHECK(gentle);

    // With a pad at the deck's height 25-40 m off one end, the dip between
    // fills level; the other end still falls away.
    TerrainGrid padded = level_grid(121, 0);
    for (int row = 0; row < 121; ++row) {
        for (int column = 0; column < 121; ++column) {
            const double x = padded.origin_x + column, z = padded.origin_z + row;
            if (x >= 45 && std::abs(z) <= 8) padded.heights[size_t(row) * 121 + size_t(column)] = 10;
        }
    }
    ObjectFit pad_fit;
    fit_to_objects(padded, marks, pad_fit);
    CHECK(near(padded.sample_world(35, 0), 9.7, 0.05) && near(padded.sample_world(44, 0), 9.7, 0.05));
    CHECK(near(padded.sample_world(-38, 0), 9.7 - rise * 10, 0.1));
}

// A trail over a 40 m wall: its bed climbs no steeper than 30 degrees and is
// level across, the wall beside it banked at 35 degrees and standing farther
// off; an end given a height is held to it.
void test_trail() {
    TerrainGrid grid = level_grid(201, 0);
    for (int row = 0; row < 201; ++row) {
        for (int column = 0; column < 201; ++column) {
            if (std::abs(grid.origin_x + column) < 10) grid.heights[size_t(row) * 201 + size_t(column)] = 40;
        }
    }
    const double nan = std::numeric_limits<double>::quiet_NaN();
    TerrainTrail trail;
    trail.points = {{-80, 0, nan}, {80, 0, nan}};
    TrailLay lay;
    lay_trails(grid, {trail}, lay);
    CHECK(lay.laid > 0 && lay.banked > 0);
    const double rise = std::tan(30 * 3.14159265358979323846 / 180), bank = std::tan(35 * 3.14159265358979323846 / 180);
    bool along = true, across = true, banks = true;
    for (int x = -80; x < 80; ++x) {
        along = along && std::abs(grid.sample_world(x + 1, 0) - grid.sample_world(x, 0)) <= rise + 0.01;
        across = across && near(grid.sample_world(x, 2), grid.sample_world(x, 0), 0.01);
    }
    for (int z = 3; z < 60; ++z) {
        banks = banks && std::abs(grid.sample_world(0, z + 1) - grid.sample_world(0, z)) <= bank + 0.01;
    }
    CHECK(along && across && banks);
    CHECK(grid.sample_world(0, 0) < 7 && near(grid.sample_world(-80, 0), 0) && near(grid.sample_world(0, 90), 40));

    TerrainGrid pinned = level_grid(201, 0);
    trail.points = {{-80, 0, nan}, {0, 0, 20}};
    TrailLay pinned_lay;
    lay_trails(pinned, {trail}, pinned_lay);
    CHECK(near(pinned.sample_world(0, 0), 20, 0.01) && near(pinned.sample_world(-80, 0), 0, 0.01));
    CHECK(near(pinned.sample_world(-10, 0), 20 - rise * 10, 0.1) && near(pinned.sample_world(-40, 0), 0, 0.01));

    // Between two heights given, a straight run over the dip between them
    // (a causeway), the ground beyond its ends its own.
    TerrainGrid causeway = level_grid(201, -10);
    trail.points = {{-40, 0, 1}, {20, 0, 4}, {60, 0, nan}};
    TrailLay causeway_lay;
    lay_trails(causeway, {trail}, causeway_lay);
    CHECK(near(causeway.sample_world(-40, 0), 1, 0.01) && near(causeway.sample_world(-10, 0), 2.5, 0.01) &&
          near(causeway.sample_world(20, 0), 4, 0.01));
    CHECK(near(causeway.sample_world(60, 0), -10, 0.01) && causeway.sample_world(30, 0) < 4 - rise * 9);

    // A trail's own Bank and Reach: a rim raised 20 m, banked at 60 degrees
    // out to 10 m, leaves the ground past that as it was, while a trail
    // beside it banks at the lay's 35 degrees out to 60 m as before (the
    // Darklighter cave's back, closed without touching the ground before
    // its mouth).
    TerrainGrid rims = level_grid(201, 0);
    TerrainTrail steep;
    steep.points = {{-80, -40, 20}, {-10, -40, 20}};
    steep.width = 2;
    steep.bank_degrees = 60;
    steep.reach = 10;
    TerrainTrail gentle;
    gentle.points = {{10, -40, 20}, {80, -40, 20}};
    gentle.width = 2;
    TrailLay rims_lay;
    lay_trails(rims, {steep, gentle}, rims_lay);
    const double steep_bank = std::tan(60 * 3.14159265358979323846 / 180);
    // (The bed reaches a sample's diagonal past half the width: rows -42 to -38.)
    CHECK(near(rims.sample_world(-40, -40), 20, 0.01) && near(rims.sample_world(40, -40), 20, 0.01) &&
          near(rims.sample_world(-40, -38), 20, 0.01));
    CHECK(near(rims.sample_world(-40, -36), 20 - steep_bank * 2, 0.01) &&
          near(rims.sample_world(-40, -30), 20 - steep_bank * 8, 0.01));
    CHECK(near(rims.sample_world(-40, -26), 0, 0.01) && near(rims.sample_world(-40, -20), 0, 0.01));
    CHECK(near(rims.sample_world(40, -20), 20 - bank * 18, 0.01));
    CHECK(rims.sample_world(40, -15) > 1);

    // How far a point is from a trail's line (a bare trail's bed, Flora =
    // no, is cleared by it in export-flora), and its bed's half width: half
    // its width and a sample's diagonal, as laid above.
    CHECK(near(trail_distance(gentle, 40, -37), 3, 1e-9) && near(trail_distance(gentle, 0, -40), 10, 1e-9) &&
          near(trail_distance(gentle, 83, -36), 5, 1e-9));
    CHECK(near(trail_bed_half(gentle, 4), 1 + 4 * std::sqrt(2.0), 1e-9));
    CHECK(gentle.flora);

    // Cut = no: a hill laid against higher ground raises the ground and no
    // more, its bed included (a cave's tunnel out of the ground beside a
    // ridge: banked both ways, the ridge was cut down to the hill).
    for (const bool cut : {true, false}) {
        TerrainGrid ridge = level_grid(201, 0);
        for (int row = 0; row < 201; ++row) {
            for (int column = 121; column < 201; ++column) ridge.heights[ridge.index(column, row)] = 40;  // x > 20
        }
        TerrainTrail hill;
        hill.points = {{-20, 0, 10}, {30, 0, 10}};
        hill.width = 4;
        hill.cut = cut;
        TrailLay hill_lay;
        lay_trails(ridge, {hill}, hill_lay);
        CHECK(near(ridge.sample_world(0, 0), 10, 0.01));                    // the bed on the low ground
        CHECK(near(ridge.sample_world(0, 6), 10 - std::tan(35 * 3.14159265358979323846 / 180) * 3, 0.01));  // banked down beside it (the bed to z 3)
        if (cut) {
            CHECK(near(ridge.sample_world(28, 0), 10, 0.01) && ridge.sample_world(40, 0) < 40);
        } else {
            CHECK(near(ridge.sample_world(28, 0), 40, 0.01) && near(ridge.sample_world(40, 0), 40, 0.01) &&
                  near(ridge.sample_world(25, 10), 40, 0.01));              // the ridge as it was
        }
    }
}

} // namespace

// terrain-trace on a terrain that grows flora: its 3 x 3 grid has flora
// arrays too (it crashed on Endor without them), and the flora step is logged.
void test_trace_flora() {
    ProceduralTerrain terrain;
    terrain.flora_entries = {{FloraKind::collidable, 7, -1.0f}};
    TerrainLayer base;
    base.steps.push_back({.affector = {.kind = TerrainAffector::Kind::height_constant, .operation = 0, .value = 4}});
    base.steps.push_back({.affector = {.kind = TerrainAffector::Kind::flora, .flora_entry = 0}});
    terrain.layers = {base};
    const std::vector<std::string> lines = trace_terrain(terrain, 10, 10);
    bool flora = false;
    for (const std::string& line : lines) {
        flora = flora || line.find("flora") != std::string::npos;
    }
    CHECK(flora);
}

// A building's pad (Galaxies' Military Storage Shed layer: a 48 m square,
// feathered over 0.426 of its half width, smoothstep) on a 20-degree
// hillside, the building turned 30 degrees: its middle is level at its
// height, the ground past the square untouched, and pad_misfit finds the
// hillside under it before and nothing after.
void test_ground_pads() {
    TerrainGrid grid = level_grid(201, 0);
    const double slope = std::tan(20 * 3.14159265358979323846 / 180);
    for (int row = 0; row < 201; ++row) {
        for (int column = 0; column < 201; ++column) {
            grid.heights[size_t(row) * 201 + size_t(column)] = float((grid.origin_z + row) * slope);
        }
    }
    GroundPad pad;
    pad.x = 10, pad.z = 5, pad.height = 5 * slope;
    const double yaw = 30 * 3.14159265358979323846 / 180;
    pad.x_axis_x = std::cos(yaw), pad.x_axis_z = -std::sin(yaw);
    pad.z_axis_x = std::sin(yaw), pad.z_axis_z = std::cos(yaw);
    GroundPad::Area area;
    area.boundary.kind = TerrainBoundary::Kind::rectangle;
    area.boundary.min_x = area.boundary.min_z = -24;
    area.boundary.max_x = area.boundary.max_z = 24;
    area.boundary.feather = Feather::ease_in_out;
    area.boundary.feather_amount = 0.426;
    pad.areas = {area};
    CHECK(near(pad.reach(), std::hypot(24.0, 24.0)));
    const auto ground = [&](double x, double z) { return grid.sample_world(x, z); };
    const PadMisfit before = pad_misfit(pad, ground);
    CHECK(before.samples > 0 && before.rise > 4 && before.drop > 4);

    PadFlatten flatten;
    flatten_pads(grid, {pad}, flatten);
    CHECK(flatten.pads == 1 && flatten.samples > 0);
    const PadMisfit after = pad_misfit(pad, ground);
    CHECK(after.samples == before.samples && after.rise < 0.01 && after.drop < 0.01);
    CHECK(near(grid.sample_world(10, 5), pad.height, 0.01));
    // 13 m out along its own +z (turned 30 degrees), still level; 40 m out, the hillside.
    CHECK(near(grid.sample_world(10 + 13 * std::sin(yaw), 5 + 13 * std::cos(yaw)), pad.height, 0.01));
    CHECK(near(grid.sample_world(10, 50), 50 * slope, 0.01));
    CHECK(near(grid.sample_world(-40, -40), -40 * slope, 0.01));

    // A layer file's levelling: a replacing height constant under a
    // rectangle; an adding one, a disabled layer's, and a flora layer's
    // boundaries give nothing.
    TerrainLayer layer;
    layer.boundaries = {area.boundary};
    TerrainLayer::Step flat;
    flat.affector.kind = TerrainAffector::Kind::height_constant;
    flat.affector.operation = 0;
    TerrainLayer::Step add = flat;
    add.affector.operation = 1;
    layer.steps = {flat, add};
    TerrainLayer off = layer;
    off.enabled = false;
    const std::vector<GroundPad::Area> areas = pad_areas({layer, off});
    CHECK(areas.size() == 1 && near(areas[0].height, 0) && near(areas[0].boundary.max_x, 24));
}

// export-flora grows nothing within reach of the terrain's holes (bug report
// 395: trees and grass in the Skaak Tipper hideout's domes on Naboo, where the
// beach ran through them under their holes). samples_near_holes marks the
// samples within reach of a hole's cell (taken away, hidden or a lid), in
// Galaxies space (a patch's x is game space: mirrored), and no others.
void test_samples_near_holes() {
    // A 10 x 10 grid of 4 m samples from Galaxies (100, 200); one patch, in
    // game space, with 1 m cells from game x -130 (Galaxies 130) to -120, z 210 to 220.
    swbfo::core::TerrainHoles patch;
    patch.x0 = -130, patch.z0 = 210, patch.cell = 1, patch.width = 10, patch.height = 10;
    patch.cells.assign(100, 0);
    patch.cells[size_t(5) * 10 + 5] = 2;  // hidden: game x -124.5, z 215.5 (Galaxies 124.5)
    const std::vector<uint8_t> marks = samples_near_holes({patch}, 10, 4, 100, 200, 3);
    CHECK(marks.size() == 100);
    const auto mark = [&](double x, double z) { return marks[size_t((z - 200) / 4) * 10 + size_t((x - 100) / 4)]; };
    CHECK(mark(124, 216) == 1);  // 0.7 m away
    CHECK(mark(124, 212) == 0);  // 3.5 m away
    CHECK(mark(128, 216) == 0);  // 3.5 m away
    CHECK(mark(120, 216) == 0);
    // Mirrored, it would be at Galaxies -124.5: off this grid, nothing marked there.
    int marked = 0;
    for (const uint8_t m : marks) marked += m;
    CHECK(marked == 1);
    // A taken-away cell and a lid count; plain terrain doesn't.
    patch.cells.assign(100, 0);
    patch.cells[0] = 1;   // game x -129.5, z 210.5 (Galaxies 129.5)
    patch.cells[9] = 3;   // game x -120.5 (Galaxies 120.5)
    const auto at = [&](const std::vector<uint8_t>& m, double x, double z) {
        return m[size_t(std::lround((z - 200) / 4)) * 10 + size_t(std::lround((x - 100) / 4))];
    };
    // (128, 212) is 2.1 m from the taken-away cell's middle, (120, 212) 1.6 m from the lid's.
    const std::vector<uint8_t> narrow = samples_near_holes({patch}, 10, 4, 100, 200, 1.0);
    CHECK(at(narrow, 128, 212) == 0);
    CHECK(at(narrow, 120, 212) == 0);
    const std::vector<uint8_t> wide = samples_near_holes({patch}, 10, 4, 100, 200, 2.2);
    CHECK(at(wide, 128, 212) == 1);
    CHECK(at(wide, 120, 212) == 1);
    CHECK(at(wide, 124, 212) == 0);
}

int main() {
    test_samples_near_holes();
    test_ground_pads();
    test_trace_flora();
    test_circle();
    test_terrace();
    test_polygon();
    test_fractal();
    test_layers();
    test_shaders();
    test_road();
    test_pad_ramps();
    test_object_fit();
    test_span_cut();
    test_span_landing();
    test_trail();

    if (failures == 0) {
        std::printf("terrain_test: all passed\n");
    }
    return failures == 0 ? 0 : 1;
}
