// Bots' walkable grid (NavGrid): routes around walls and barriers, on
// synthetic ground, and a soldier actually walking them.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <numbers>
#include <stdexcept>
#include <string>
#include <thread>

#include "swbfo/core/bot.h"
#include "swbfo/core/city_battle.h"
#include "swbfo/core/conquest.h"
#include "swbfo/core/galaxy.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/hub.h"
#include "swbfo/core/movement.h"
#include "swbfo/core/nav.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using swbfo::test::near;

namespace {

// Flat ground: 101 x 101 samples 1 m apart; game x runs 0..-100, z 0..100.
Heightfield flat() {
    return Heightfield(101, 1.0, 0, 0, std::vector<float>(101 * 101, 0.0f));
}

void add_box(MapCollision& collision, Vec3 low, Vec3 high) {
    const auto corner = [&](int i) {
        return Vec3{i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z};
    };
    const int faces[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
    for (const auto& f : faces) {
        collision.triangles.push_back({corner(f[0]), corner(f[2]), corner(f[1])});
        collision.triangles.push_back({corner(f[0]), corner(f[3]), corner(f[2])});
    }
}

Battlefield open_field() {
    Battlefield field;
    field.min_x = -100;
    field.max_x = 0;
    field.min_z = 0;
    field.max_z = 100;
    return field;
}

double length(const std::vector<Vec3>& path, Vec3 from) {
    double total = 0;
    for (const Vec3& p : path) {
        total += std::hypot(p.x - from.x, p.z - from.z);
        from = p;
    }
    return total;
}

// Every leg of the route is a clear line, and it ends where it should.
bool sound(const NavGrid& grid, const std::vector<Vec3>& path, Vec3 from) {
    for (size_t i = 1; i < path.size(); ++i) {
        if (!grid.clear_line(path[i - 1], path[i])) {
            std::printf("leg %zu (%.2f %.2f) -> (%.2f %.2f) isn't clear\n", i, path[i - 1].x, path[i - 1].z, path[i].x,
                        path[i].z);
            return false;
        }
    }
    return !path.empty() && (grid.walkable(from) ? grid.clear_line(from, path[0]) : true);
}

// A soldier walks the route as a bot would: toward each corner in turn,
// moving on once within 0.6 m. Returns where it ends up after `seconds`.
Vec3 walk(const World& world, const std::vector<Vec3>& path, Vec3 from, double seconds) {
    MoveState state;
    state.position = from;
    MoveInput input;
    size_t corner = 0;
    for (int tick = 0; tick < int(seconds * 30); ++tick) {
        while (corner + 1 < path.size() &&
               std::hypot(path[corner].x - state.position.x, path[corner].z - state.position.z) < 0.6) {
            ++corner;
        }
        const Vec3 d{path[corner].x - state.position.x, 0, path[corner].z - state.position.z};
        input.sequence++;
        input.yaw = float(std::atan2(-d.x, -d.z));
        input.forward = d.length() > 0.2 ? 127 : 0;
        state = simulate_move(state, input, world, MoveParams{}, 1.0 / 30);
    }
    return state.position;
}

void test_open_ground() {
    const Heightfield ground = flat();
    const World world(ground);
    const NavGrid grid(world, open_field());
    const Vec3 from{-30, 0, 50}, to{-70, 0, 50.2};
    const auto path = grid.find_path(from, to);
    // Nothing in the way: one straight leg, to the exact spot.
    CHECK(path.size() == 1 && near(path[0].x, to.x) && near(path[0].z, to.z) && near(path[0].y, 0));
    CHECK(grid.walkable(from) && grid.clear_line(from, to));
    // Ground in a height range: there between -1 and 1, not between 2 and 3.
    CHECK(grid.walkable_between(-50, 50, -1, 1) && !grid.walkable_between(-50, 50, 2, 3));
    // Outside the bounds: nowhere.
    CHECK(!grid.walkable({-50, 0, 120}) && grid.find_path({-50, 0, 120}, to).empty());
    CHECK(grid.tiles_built() > 0 && grid.tiles_built() < 64);  // only where it looked
}

void test_around_a_wall() {
    // A wall 1 m thick and 3 m tall from z = 20 to 80, between from and to.
    const Heightfield ground = flat();
    MapCollision wall;
    add_box(wall, {-50.5, 0, 20}, {-49.5, 3, 80});
    World world(ground);
    world.add_map_collision(wall);
    const NavGrid grid(world, open_field());
    const Vec3 from{-30, 0, 50}, to{-70, 0, 50};
    CHECK(!grid.walkable({-50, 0, 50}) && !grid.walkable({-49.3, 0, 50}) && grid.walkable({-48.5, 0, 50}));
    CHECK(!grid.clear_line(from, to));
    const auto path = grid.find_path(from, to);
    CHECK(sound(grid, path, from));
    CHECK(!path.empty() && near(path.back().x, to.x) && near(path.back().z, to.z));
    // Around an end of the wall: a few corners, not much over the shortest
    // way (two legs of hypot(20, 30), past the end with some clearance).
    const double shortest = 2 * std::hypot(20.0, 30.0);
    std::printf("around a wall: %zu corners, %.1f m (shortest %.1f)\n", path.size(), length(path, from), shortest);
    CHECK(path.size() >= 2 && path.size() <= 4);
    CHECK(length(path, from) > shortest && length(path, from) < shortest + 2.5);
    // A soldier walking it gets there (running straight, it would stop at the wall).
    const Vec3 end = walk(world, path, from, 20);
    CHECK(std::hypot(end.x - to.x, end.z - to.z) < 0.5);

    // A route that may look at only so much (a town's walker's, in the
    // server's loop): with enough, the same route; with too little to see
    // round the wall, as near as it found, on this side of it.
    const auto enough = grid.find_path(from, to, 100000);
    CHECK(enough.size() == path.size() && near(length(enough, from), length(path, from)));
    const auto little = grid.find_path(from, to, 300);
    CHECK(!little.empty() && sound(grid, little, from));
    CHECK(little.back().x > -49.5 && std::hypot(little.back().x - to.x, little.back().z - to.z) < 30);
}

void test_rocks_and_logs() {
    const Heightfield ground = flat();
    MapCollision props;
    add_box(props, {-55, 0, 45}, {-45, 3, 55});    // a big rock
    add_box(props, {-55, 0, 70}, {-45, 0.4, 72});  // a log low enough to step on
    add_box(props, {-20, 1.2, 20}, {-10, 1.4, 30});  // a low ledge or branch, at chest height
    World world(ground);
    world.add_map_collision(props);
    const NavGrid grid(world, open_field());
    CHECK(!grid.walkable({-55.1, 0, 50}) && !grid.walkable({-44.9, 0, 50}));
    CHECK(!grid.walkable({-15, 0, 25}) && grid.walkable({-15, 0, 31}));
    CHECK(grid.walkable({-50, 0, 71}) && grid.clear_line({-50, 0, 65}, {-50, 0, 78}));
    // A destination inside the rock: the route ends at the nearest
    // reachable place, by its side.
    const auto path = grid.find_path({-30, 0, 50}, {-50, 0, 50});
    CHECK(sound(grid, path, {-30, 0, 50}));
    // (Cells within the body's widened radius, 0.45 m, of it aren't walkable.)
    const double side = !path.empty() ? std::max(std::abs(path.back().x + 50), std::abs(path.back().z - 50)) : 0;
    CHECK(side > 5.45 && side < 6);
}

void test_barriers() {
    const Heightfield ground = flat();
    const World world(ground);
    Battlefield field = open_field();
    // A 10 m square barrier on the straight line: worth going around.
    field.barriers.push_back({{Vec3{-45, 0, 45}, Vec3{-55, 0, 45}, Vec3{-55, 0, 55}, Vec3{-45, 0, 55}}});
    CHECK(field.barriers[0].contains({-50, 0, 50}) && !field.barriers[0].contains({-50, 0, 56}));
    const NavGrid grid(world, field);
    CHECK(grid.walkable({-50, 0, 50}));  // walkable, but dear
    const Vec3 from{-30, 0, 50};
    const auto path = grid.find_path(from, {-70, 0, 50});
    CHECK(sound(grid, path, from) && path.size() >= 2);
    // (A leg may clip a corner by part of a cell.)
    const Barrier inner{{Vec3{-45.5, 0, 45.5}, Vec3{-54.5, 0, 45.5}, Vec3{-54.5, 0, 54.5}, Vec3{-45.5, 0, 54.5}}};
    Vec3 at = from;
    bool entered = false;
    for (const Vec3& corner : path) {
        for (int i = 1; i <= 100; ++i) {
            const double t = i / 100.0;
            entered |= inner.contains({at.x + (corner.x - at.x) * t, 0, at.z + (corner.z - at.z) * t});
        }
        at = corner;
    }
    CHECK(!entered && length(path, from) < 45);
    // A barrier across the whole field is crossed anyway.
    field.barriers[0] = {{Vec3{-45, 0, -1}, Vec3{-55, 0, -1}, Vec3{-55, 0, 101}, Vec3{-45, 0, 101}}};
    const NavGrid fenced(world, field);
    const auto across = fenced.find_path(from, {-70, 0, 50});
    CHECK(!across.empty() && near(across.back().x, -70) && near(across.back().z, 50));

    // A post deep inside a barrier (Hoth's CP3): the way in, and out, is
    // straight through it, not round to the side nearest the post.
    field.barriers[0] = {{Vec3{-40, 0, 30}, Vec3{-80, 0, 30}, Vec3{-80, 0, 70}, Vec3{-40, 0, 70}}};
    const NavGrid deep(world, field);
    const Vec3 post{-75, 0, 50};
    const auto in = deep.find_path(from, post);
    CHECK(!in.empty() && near(in.back().x, post.x) && near(in.back().z, post.z) && length(in, from) < 50);
    const auto out = deep.find_path(post, from);
    CHECK(!out.empty() && near(out.back().x, from.x) && near(out.back().z, from.z) && length(out, post) < 50);
}

void test_slopes() {
    // A hill: flat to x = -40 (Galaxies 40), then rising 2 m per m: too
    // steep to walk.
    std::vector<float> heights;
    for (int row = 0; row < 101; ++row) {
        for (int column = 0; column < 101; ++column) {
            heights.push_back(column < 40 ? 0.0f : column < 45 ? float(2 * (column - 40)) : 10.0f);
        }
    }
    const Heightfield hill(101, 1.0, 0, 0, std::move(heights));
    const World world(hill);
    const NavGrid grid(world, open_field());
    CHECK(!grid.walkable({-42.5, 0, 50}));
    // Flat ground at the hill's foot, but the hill within a body's reach: a
    // soldier straying there stops against it (Geonosis's hangar door).
    CHECK(grid.walkable({-39.25, 0, 50}) && !grid.walkable({-39.75, 0, 50}));
    CHECK(!grid.clear_line({-30, 0, 50}, {-60, 10, 50}));
    const auto up = grid.find_path({-30, 0, 50}, {-60, 10, 50});
    CHECK(!up.empty() && up.back().x > -41);  // gets as near as it can, at the foot
}

void test_cost() {
    // Walls across the field, open at alternate ends: the route weaves.
    const Heightfield ground = flat();
    MapCollision walls;
    for (int i = 0; i < 9; ++i) {
        const double x = -10.0 - i * 9;
        const double z0 = i % 2 ? 15 : -1, z1 = i % 2 ? 101 : 85;
        add_box(walls, {x - 0.5, 0, z0}, {x + 0.5, 3, z1});
    }
    World world(ground);
    world.add_map_collision(walls);
    const NavGrid grid(world, open_field());
    const Vec3 from{-5, 0, 50}, to{-95, 0, 50};
    const auto path = grid.find_path(from, to);
    CHECK(sound(grid, path, from) && !path.empty() && near(path.back().x, to.x) && near(path.back().z, to.z));
    std::printf("maze: %zu corners, %.0f m, %zu tiles\n", path.size(), length(path, from), grid.tiles_built());
    CHECK(length(path, from) > 9 * 60);
}

// A goal in a room whose door faces away, and a search too short to cover
// everything outside the room on the near side (Hoth's hangar, under a
// hill): back from the goal, out of the door and round, it gets there.
void test_backward() {
    const Heightfield ground = flat();
    MapCollision walls;
    add_box(walls, {-60.5, 0, 40}, {-60, 3, 60});    // facing the start
    add_box(walls, {-80, 0, 39.5}, {-60, 3, 40});    // sides
    add_box(walls, {-80, 0, 60}, {-60, 3, 60.5});
    add_box(walls, {-80.5, 0, 40}, {-80, 3, 48});    // the far wall, its door
    add_box(walls, {-80.5, 0, 52}, {-80, 3, 60});    // at z 48..52
    World world(ground);
    world.add_map_collision(walls);
    NavGrid::Settings settings;
    settings.max_expansions = 6000;
    const NavGrid grid(world, open_field(), MoveParams{}, settings);
    const Vec3 from{-10, 0, 50}, goal{-70, 0, 50};
    const auto path = grid.find_path(from, goal);
    CHECK(sound(grid, path, from) && !path.empty() && near(path.back().x, goal.x) && near(path.back().z, goal.z));
    std::printf("into the room: %zu corners, %.0f m\n", path.size(), length(path, from));
    const Vec3 reached = walk(world, path, from, 30);
    CHECK(std::hypot(reached.x - goal.x, reached.z - goal.z) < 0.6);
}

// A knee-high rail's coping (Naboo's terraces): a flat top 0.8 m up on two
// sloping undersides, narrower than a cell. Movement won't take a soldier
// under it or over it (it's no step), so routes go round its end.
void test_coping() {
    const Heightfield ground = flat();
    MapCollision rail;
    const Vec3 a0{-50.1, 0.8, 30}, a1{-49.8, 0.8, 30}, b0{-50.1, 0.8, 70}, b1{-49.8, 0.8, 70};
    const Vec3 r0{-49.95, 0.6, 30}, r1{-49.95, 0.6, 70};
    rail.triangles.push_back({a0, b1, a1});  // the top, facing up
    rail.triangles.push_back({a0, b0, b1});
    rail.triangles.push_back({a0, a1, r0});  // ends
    rail.triangles.push_back({b0, r1, b1});
    rail.triangles.push_back({a0, r0, r1});  // undersides, facing down
    rail.triangles.push_back({a0, r1, b0});
    rail.triangles.push_back({a1, r1, r0});
    rail.triangles.push_back({a1, b1, r1});
    World world(ground);
    world.add_map_collision(rail);
    CHECK(world.floor_between(-49.95, 50, 0.5, 1.5) && !world.floor_between(-49.6, 50, 0.5, 1.5));
    const NavGrid grid(world, open_field());
    CHECK(!grid.walkable({-49.75, 0, 50}) && !grid.walkable({-50.25, 0, 50}) && grid.walkable({-48.75, 0, 50}));
    const Vec3 from{-45, 0, 50}, to{-55, 0, 50};
    const auto path = grid.find_path(from, to);
    CHECK(sound(grid, path, from) && !path.empty() && near(path.back().x, to.x) && length(path, from) > 40);
    const Vec3 reached = walk(world, path, from, 20);
    CHECK(std::hypot(reached.x - to.x, reached.z - to.z) < 0.6);
}

// Surfaces stacked in a cell: a deck 3 m up, reached by a ramp, with open
// ground under it; and a cellar under the terrain, reached through a hole
// cut in it (like Endor's bunker).
void test_stacked() {
    Heightfield ground = flat();
    MapCollision props;
    add_box(props, {-60, 3, 45}, {-40, 3.3, 55});  // the deck
    // The ramp: from the ground at x -30 up to the deck's edge at x -40.
    props.triangles.push_back({{-30, 0, 45}, {-40, 3.3, 45}, {-40, 3.3, 55}});
    props.triangles.push_back({{-30, 0, 45}, {-40, 3.3, 55}, {-30, 0, 55}});
    World world(ground);
    world.add_map_collision(props);
    const NavGrid grid(world, open_field());
    // Under the deck and on it.
    CHECK(grid.walkable({-50, 0, 50}) && grid.walkable({-50, 3.3, 50}));
    // Under it is a straight line; onto it isn't.
    const Vec3 south{-50, 0, 35}, north{-50, 0, 65}, deck{-50, 3.3, 50};
    CHECK(grid.clear_line(south, north) && !grid.clear_line(south, deck));
    const auto under = grid.find_path(south, north);
    CHECK(sound(grid, under, south) && under.size() == 1 && near(length(under, south), 30));
    // Onto it: up the ramp.
    const auto up = grid.find_path(south, deck);
    CHECK(sound(grid, up, south) && !up.empty() && near(up.back().y, 3.3, 0.01) && length(up, south) > 25);
    const Vec3 end = walk(world, up, south, 15);
    CHECK(std::hypot(end.x - deck.x, end.z - deck.z) < 0.5 && near(end.y, 3.3, 0.05));
    // And off it the short way: dropping off its edge.
    const auto down = grid.find_path(deck, north);
    CHECK(sound(grid, down, deck) && length(down, deck) < 16);

    // The cellar: a floor 4 m under the terrain from x -70 to -90, its
    // ceiling 1 m under the terrain, reached by a ramp down a hole cut from
    // x -60 to -70.
    MapCollision cellar;
    add_box(cellar, {-90, -5, 10}, {-70, -4, 20});    // the floor
    add_box(cellar, {-90, -1, 10}, {-70, -0.5, 20});  // the ceiling
    cellar.triangles.push_back({{-60, 0, 10}, {-70, -4, 10}, {-70, -4, 20}});
    cellar.triangles.push_back({{-60, 0, 10}, {-70, -4, 20}, {-60, 0, 20}});
    ground.set_cuts({TerrainCut{{-65, -2, 15}, 8,
                                {{1, 0, 0, 60}, {-1, 0, 0, -70}, {0, 0, 1, -20}, {0, 0, -1, 10}, {0, 1, 0, -1},
                                 {0, -1, 0, -6}}}});
    World below(ground);
    below.add_map_collision(cellar);
    const NavGrid cellar_grid(below, open_field());
    const Vec3 outside{-50, 0, 15}, inside{-80, -4, 15};
    // Above it on the terrain, and in it.
    CHECK(cellar_grid.walkable({-80, 0, 15}) && cellar_grid.walkable(inside));
    const auto in = cellar_grid.find_path(outside, inside);
    CHECK(sound(cellar_grid, in, outside) && !in.empty() && near(in.back().y, -4, 0.01));
    const Vec3 reached = walk(below, in, outside, 12);
    CHECK(std::hypot(reached.x - inside.x, reached.z - inside.z) < 0.5 && near(reached.y, -4, 0.05));
}

void test_edges() {
    // A deck 4 m wide and 3 m up, from z 20 to 80: a route along it from one
    // end to the other, starting and ending by its east edge, keeps a body's
    // reach in from the edges on the way.
    const Heightfield ground = flat();
    MapCollision props;
    add_box(props, {-52, 2.7, 20}, {-48, 3, 80});
    World world(ground);
    world.add_map_collision(props);
    const NavGrid grid(world, open_field());
    const Vec3 start{-48.3, 3, 25}, end{-48.3, 3, 75};
    const auto along = grid.find_path(start, end);
    CHECK(sound(grid, along, start) && !along.empty() && near(along.back().y, 3, 0.01));
    Vec3 from = start, middle{};
    double longest = 0;
    for (const Vec3& p : along) {
        if (const double leg = std::hypot(p.x - from.x, p.z - from.z); leg > longest) {
            longest = leg;
            middle = (from + p) * 0.5;
        }
        from = p;
    }
    CHECK(longest > 30 && middle.x < -48.4 && middle.x > -51.6);
    const Vec3 reached = walk(world, along, start, 12);
    CHECK(std::hypot(reached.x - end.x, reached.z - end.z) < 0.6 && near(reached.y, 3, 0.05));

    // A ramp at 52 degrees, onto a ledge: soldiers walk up it (they manage
    // 55), but routes keep off it (they take 50).
    MapCollision steep;
    steep.triangles.push_back({{-70, 0, 20}, {-75, 6.4, 20}, {-75, 6.4, 30}});
    steep.triangles.push_back({{-70, 0, 20}, {-75, 6.4, 30}, {-70, 0, 30}});
    add_box(steep, {-85, 6.0, 20}, {-75, 6.4, 30});
    World ramp_world(ground);
    ramp_world.add_map_collision(steep);
    const NavGrid ramp_grid(ramp_world, open_field());
    CHECK(!ramp_grid.walkable({-72.5, 3.2, 25}) && ramp_grid.walkable({-80, 6.4, 25}));
    const Vec3 top = walk(ramp_world, {{-80, 6.4, 25}}, {-65, 0, 25}, 5);
    CHECK(std::hypot(top.x + 80, top.z - 25) < 0.6 && near(top.y, 6.4, 0.05));
}

void test_inside_a_prop() {
    // A soldier inside a hollow prop (a root lying on the ground, its faces
    // all outward): the grid sees no way out, but movement lets it walk out
    // through a face it's behind, so its route starts straight out.
    const Heightfield ground = flat();
    MapCollision props;
    add_box(props, {-54, 0, 46}, {-46, 2.5, 54});
    World world(ground);
    world.add_map_collision(props);
    const NavGrid grid(world, open_field());
    const Vec3 inside{-50, 0, 50}, away{-20, 0, 50};
    const auto out = grid.find_path(inside, away);
    CHECK(!out.empty() && std::hypot(out.back().x - away.x, out.back().z - away.z) < 0.5);
    const Vec3 reached = walk(world, out, inside, 10);
    CHECK(std::hypot(reached.x - away.x, reached.z - away.z) < 0.6);

    // The ground inside is no place to stand (Yavin's minitemple): a route
    // there ends outside it, beside it.
    CHECK(world.inside_solid({-50, 1, 50}, 40));
    CHECK(!world.inside_solid({-44, 1, 50}, 40));
    CHECK(!world.inside_solid({-50, 3, 50}, 40));  // on top
    CHECK(!grid.walkable(inside));
    const auto in = grid.find_path(away, inside);
    CHECK(!in.empty());
    if (!in.empty()) {
        const Vec3 end = in.back();
        CHECK(std::abs(end.x + 50) > 4 || std::abs(end.z - 50) > 4);
        CHECK(std::hypot(end.x + 50, end.z - 50) < 6);
    }
}

void test_high_and_deadly() {
    // A deck 100 m over the terrain (a map without terrain: the Death Star,
    // its floors far over the ground no one sees): on the grid.
    const Heightfield ground = flat();
    MapCollision high;
    add_box(high, {-60, 99.7, 40}, {-40, 100, 60});
    World high_world(ground);
    high_world.add_map_collision(high);
    const NavGrid high_grid(high_world, open_field());
    CHECK(high_grid.walkable_between(-50, 50, 99, 101) && high_grid.walkable_between(-50, 50, -1, 1));

    // A deck 10 m up with no way down but dropping off it, through a thin
    // death region all around (the Death Star's over a chasm's floor): the
    // ground beside it is safe to stand on, but no route falls to it.
    MapCollision deck;
    add_box(deck, {-60, 9.7, 40}, {-40, 10, 60});
    World world(ground);
    world.add_map_collision(deck);
    Battlefield field = open_field();
    field.death_regions.push_back({DeathRegion::Shape::box, {-50, 4.5, 50}, {20, 0.5, 20}});
    const NavGrid grid(world, field);
    CHECK(grid.walkable({-35, 0, 50}) && grid.walkable({-50, 10, 50}));
    const auto down = grid.find_path({-50, 10, 50}, {-35, 0, 50});
    CHECK(!down.empty() && down.back().y > 9);
    // Without it, off the edge.
    const NavGrid open(world, open_field());
    const auto off = open.find_path({-50, 10, 50}, {-35, 0, 50});
    CHECK(!off.empty() && near(off.back().y, 0, 0.01) && std::hypot(off.back().x + 35, off.back().z - 50) < 0.5);
    // A damage region there instead (Mustafar's lava): no way either; and
    // no standing on the ground in it.
    Battlefield hot = open_field();
    hot.damage_regions.push_back({{DeathRegion::Shape::box, {-50, 0.5, 50}, {20, 5, 20}}, 1000});
    const NavGrid hot_grid(world, hot);
    CHECK(!hot_grid.walkable({-35, 0, 50}) && hot_grid.walkable({-50, 10, 50}) && hot_grid.walkable({-25, 0, 50}));
    const auto into = hot_grid.find_path({-50, 10, 50}, {-25, 0, 50});
    CHECK(!into.empty() && into.back().y > 9);
}

// Where a route drops from a deck 5 m up to the ground under it: the x of
// the first corner on the ground.
double drop_x(const std::vector<Vec3>& path) {
    for (const Vec3& p : path) {
        if (p.y < 1) {
            return p.x;
        }
    }
    return 1e9;
}

void test_crack() {
    // A deck 5 m up, split down the middle by a slit narrower than a body
    // (a crack between Kamino's walkway and a pod's floor): no way down
    // there; off the deck's edge instead. Through a hole 2 m wide, yes.
    // (Each around a cell's middle, x -50.25: the grid sees the ground
    // there.)
    const Heightfield ground = flat();
    const auto route = [&](double gap) {
        MapCollision deck;
        add_box(deck, {-60, 4.7, 40}, {-50.25 - gap / 2, 5, 60});
        add_box(deck, {-50.25 + gap / 2, 4.7, 40}, {-40, 5, 60});
        World world(ground);
        world.add_map_collision(deck);
        const NavGrid grid(world, open_field());
        return grid.find_path({-55, 5, 50}, {-50.25, 0, 50.25});
    };
    const auto slit = route(0.3);
    const auto hole = route(2);
    std::printf("down through a slit: at x %.2f; a hole: at x %.2f\n", drop_x(slit), drop_x(hole));
    CHECK(!slit.empty() && std::abs(drop_x(slit) + 50.25) > 5);
    CHECK(!hole.empty() && std::abs(drop_x(hole) + 50.25) < 1.5);
}

void test_pit() {
    // A pen walled in 6 m high, a deck 4 m up over its east side (up a ramp
    // from the east): a soldier drops into it off the deck's edge, and can't
    // climb back out (the ring round the Death Star's reactor's column,
    // under its catwalks). A route to a spot inside it ends up on the deck,
    // as near as it gets without going in.
    const Heightfield ground = flat();
    MapCollision props;
    add_box(props, {-70.5, 0, 44.5}, {-70, 6, 55.5});   // west wall
    add_box(props, {-70, 0, 44.5}, {-50, 6, 45});       // south
    add_box(props, {-70, 0, 55}, {-50, 6, 55.5});       // north
    add_box(props, {-50.5, 0, 44.5}, {-50, 3.6, 55.5});  // east, under the deck
    add_box(props, {-58, 3.7, 45}, {-40, 4, 55});        // the deck, over the pen's east side
    props.triangles.push_back({{-30, 0, 45}, {-40, 4, 45}, {-40, 4, 55}});  // its ramp
    props.triangles.push_back({{-30, 0, 45}, {-40, 4, 55}, {-30, 0, 55}});
    World world(ground);
    world.add_map_collision(props);
    const NavGrid grid(world, open_field());
    const Vec3 from{-20, 0, 50}, inside{-65, 0, 50};
    CHECK(grid.walkable(inside) && grid.walkable_between(-45, 50, 3.5, 4.5));
    const auto path = grid.find_path(from, inside);
    CHECK(!path.empty());
    if (!path.empty()) {
        std::printf("to the pen: ends (%.2f %.2f %.2f)\n", path.back().x, path.back().y, path.back().z);
        CHECK(near(path.back().y, 4, 0.01) && path.back().x > -58.5 && std::hypot(path.back().x + 58, path.back().z - 50) < 2);
    }
    // From inside, it gets nowhere.
    const auto out = grid.find_path(inside, from);
    CHECK(out.empty() || std::hypot(out.back().x - from.x, out.back().z - from.z) > 20);
    // Off the deck into the pen: no way back (twice: the second known from
    // the first); off its north side outside the pen: back up the ramp.
    // Inside the pen already, anywhere in it.
    const Vec3 deck{-55, 4, 50};
    CHECK(!grid.leads_back(deck, {-60, 0, 50}));
    CHECK(!grid.leads_back(deck, {-66, 0, 47}));
    CHECK(grid.leads_back({-45, 4, 54.5}, {-45, 0, 57}));
    // And the ground that way back went over isn't taken for a pocket after.
    CHECK(grid.leads_back({-45, 4, 54.5}, {-42, 0, 58}));
    CHECK(grid.leads_back({-45, 4, 54.5}, {-35, 0, 57}));
    CHECK(grid.leads_back(inside, {-60, 0, 48}));
}

void test_planet_scale_open_terrain() {
    // Full 16 x 16 km planet dimensions (4097 x 4097 at 4 m spacing, origin -8192)
    // with rolling dunes, a steep canyon wall with a 12 m walkable pass, and scattered rocks.
    constexpr int samples = 4097;
    constexpr double spacing = 4.0;
    constexpr double origin = -8192.0;
    std::vector<float> heights(size_t(samples) * size_t(samples), 0.0f);

    const auto set_patch = [&](double gx0, double gx1, double gz0, double gz1, auto&& fn) {
        const int c0 = std::max(0, int(std::floor((-gx1 - origin) / spacing)));
        const int c1 = std::min(samples - 1, int(std::ceil((-gx0 - origin) / spacing)));
        const int r0 = std::max(0, int(std::floor((gz0 - origin) / spacing)));
        const int r1 = std::min(samples - 1, int(std::ceil((gz1 - origin) / spacing)));
        for (int r = r0; r <= r1; ++r) {
            const double z = origin + r * spacing;
            for (int c = c0; c <= c1; ++c) {
                const double x = -(origin + c * spacing);
                heights[size_t(r) * samples + size_t(c)] = float(fn(x, z));
            }
        }
    };

    // Region A: near Mos Eisley outskirts (-3900..-3700, -4900..-4700): dunes + canyon wall at x=-3800 with pass at z in [-4806, -4794]
    set_patch(-3950, -3650, -4950, -4650, [](double x, double z) {
        double h = 6.0 * std::sin(x * 0.025) * std::cos(z * 0.022);
        const double ridge_dx = std::abs(x + 3800.0);
        const double pass_dz = std::abs(z + 4800.0);
        if (ridge_dx < 14.0 && pass_dz > 6.0) {
            const double wall = std::max(0.0, 1.0 - ridge_dx / 14.0) * std::min(1.0, (pass_dz - 6.0) / 4.0);
            h += 35.0 * wall;
        }
        return h;
    });

    // Region B: far quadrant (5900..6100, 5900..6100) where 32-bit Node would overflow (tile_index > 2^19)
    set_patch(5900, 6100, 5900, 6100, [](double x, double z) {
        return 4.0 * std::sin(x * 0.03) + 3.0 * std::cos(z * 0.03);
    });

    Heightfield terrain(samples, spacing, origin, origin, std::move(heights));
    MapCollision rocks;
    const auto add_rock = [&](double x, double z, double half_w, double h) {
        const double y = terrain.height_at(x, z);
        add_box(rocks, {x - half_w, y - 2.0, z - half_w}, {x + half_w, y + h, z + half_w});
    };
    add_rock(-3765.0, -4800.0, 3.0, 4.0);
    add_rock(-3835.0, -4802.0, 3.0, 4.0);
    add_rock(6000.0, 6000.0, 3.5, 4.0);

    World world(terrain);
    world.add_map_collision(rocks);
    Battlefield planet;
    planet.min_x = -8192.0;
    planet.max_x = 8192.0;
    planet.min_z = -8192.0;
    planet.max_z = 8192.0;
    const NavGrid grid(world, planet);

    // 1. Navigate dunes, boulders, and through the canyon pass
    const Vec3 from{-3740.0, terrain.height_at(-3740.0, -4820.0), -4820.0};
    const Vec3 to{-3860.0, terrain.height_at(-3860.0, -4780.0), -4780.0};
    const auto path = grid.find_path(from, to);
    CHECK(sound(grid, path, from));
    CHECK(!path.empty() && std::hypot(path.back().x - to.x, path.back().z - to.z) < 1.5);
    const Vec3 arrived = walk(world, path, from, 40.0);
    CHECK(std::hypot(arrived.x - to.x, arrived.z - to.z) < 2.0);

    // 2. Navigate far quadrant (tests 64-bit Node indexing at high tile indices)
    const Vec3 far_from{5970.0, terrain.height_at(5970.0, 5970.0), 5970.0};
    const Vec3 far_to{6030.0, terrain.height_at(6030.0, 6030.0), 6030.0};
    const auto far_path = grid.find_path(far_from, far_to);
    CHECK(sound(grid, far_path, far_from));
    CHECK(!far_path.empty() && std::hypot(far_path.back().x - far_to.x, far_path.back().z - far_to.z) < 1.5);
    const Vec3 far_arrived = walk(world, far_path, far_from, 30.0);
    CHECK(std::hypot(far_arrived.x - far_to.x, far_arrived.z - far_to.z) < 2.0);
    CHECK(grid.tiles_built() < 400);
}

void test_tatooine_real_bake_if_present() {
    std::filesystem::path bake;
    for (const auto& candidate : {
             std::filesystem::path("game/imported_assets/terrain/tatooine"),
             std::filesystem::path("../game/imported_assets/terrain/tatooine"),
             std::filesystem::path("../../game/imported_assets/terrain/tatooine"),
             std::filesystem::path("../../../game/imported_assets/terrain/tatooine"),
         }) {
        if (std::filesystem::exists(candidate.string() + ".json")) {
            bake = candidate;
            break;
        }
    }
    if (bake.empty()) {
        std::printf("tatooine real bake not present, skipping\n");
        return;
    }
    const auto world = load_world(bake);
    CHECK(world->terrain().samples() == 4097);
    CHECK(world->terrain().spacing() == 4.0);
    // Cantina / city building interiors in Mos Eisley have terrain holes cut out
    const auto& holes = world->terrain().holes();
    CHECK(!holes.empty());
    bool found_hole = false;
    for (int r = 0; r < holes.height && !found_hole; ++r) {
        for (int c = 0; c < holes.width && !found_hole; ++c) {
            if (holes.cells[size_t(r) * size_t(holes.width) + size_t(c)] == 1) {
                CHECK(world->terrain().cut_at(holes.x0 + (c + 0.5) * holes.cell, holes.z0 + (r + 0.5) * holes.cell));
                found_hole = true;
            }
        }
    }
    CHECK(found_hole);

    Battlefield planet;
    planet.min_x = -8192.0;
    planet.max_x = 8192.0;
    planet.min_z = -8192.0;
    planet.max_z = 8192.0;
    const NavGrid grid(*world, planet);
    const Vec3 from{-3950.0, world->terrain().height_at(-3950.0, -4800.0), -4800.0};
    const Vec3 to{-4050.0, world->terrain().height_at(-4050.0, -4760.0), -4760.0};
    const auto path = grid.find_path(from, to);
    CHECK(sound(grid, path, from));
    CHECK(!path.empty() && std::hypot(path.back().x - to.x, path.back().z - to.z) < 2.0);
    const Vec3 arrived = walk(*world, path, from, 40.0);
    CHECK(std::hypot(arrived.x - to.x, arrived.z - to.z) < 2.5);
}

// Meters of a route swum (over deep water, at its swim floor).
double wet_length(const World& world, const std::vector<Vec3>& path, Vec3 from) {
    double wet = 0;
    Vec3 a = from;
    for (const Vec3& b : path) {
        const double run = std::hypot(b.x - a.x, b.z - a.z);
        const int steps = std::max(1, int(run / 0.5));
        for (int i = 0; i < steps; ++i) {
            const double t = (i + 0.5) / steps;
            const Vec3 p{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
            // (What a soldier there stands on, up to 3 m over the straight line
            // between corners: a bridge's deck, arched over it, isn't water.)
            if (world.ground_at(p.x, p.z, p.y + 3, 0.5).water) wet += run / steps;
        }
        a = b;
    }
    return wet;
}

// Deep water dear (a city battle's grids: Settings::water_cost): a route
// over the bridge rather than across the river, unless the bridge is a long
// way round; one from in the river out of it; and a river with no way round
// a search finds swum all the same, not stood on the bank of for good.
void test_water() {
    // A river 10 m wide where it's deep (game x -45.5 to -54.5, its bed 3 m
    // down, banks of 1 in 1), all along the field, its surface at the
    // ground's height; a bridge over it at z 30 to 34.
    std::vector<float> heights;
    for (int row = 0; row < 101; ++row) {
        for (int column = 0; column < 101; ++column) {
            const int in = std::min(column - 43, 57 - column);
            heights.push_back(float(-std::clamp(in, 0, 3)));
        }
    }
    Heightfield ground(101, 1.0, 0, 0, std::move(heights));
    WaterTable river;
    river.height = 0;
    river.outline = {{-42, -1}, {-58, -1}, {-58, 101}, {-42, 101}};
    river.min_x = -58, river.max_x = -42, river.min_z = -1, river.max_z = 101;
    ground.set_water({river});
    MapCollision bridge;
    add_box(bridge, {-60, -0.3, 30}, {-40, 0.2, 34});
    World world(ground);
    world.add_map_collision(bridge);
    CHECK(world.swim_floor_at(-50, 20).has_value() && !world.swim_floor_at(-30, 20));
    NavGrid::Settings dear;
    dear.water_cost = 4;
    const NavGrid plain(world, open_field());
    const NavGrid city(world, open_field(), MoveParams{}, dear);
    const Vec3 from{-30, 0, 20}, to{-70, 0, 20};
    const Vec3 swimming{-50, *world.swim_floor_at(-50, 20), 20};
    CHECK(city.water(swimming) && !city.water(from) && city.walkable(swimming));
    // Water as any ground: straight across it.
    const auto across = plain.find_path(from, to);
    CHECK(!across.empty() && near(across.back().x, to.x) && near(across.back().z, to.z));
    std::printf("water: as ground %.0f m, %.0f swum\n", length(across, from), wet_length(world, across, from));
    CHECK(wet_length(world, across, from) > 6 && plain.clear_line(from, to));
    // Dear: over the bridge (a longer way, none of it swum), and no straight
    // line from the bank into the river; walked, it gets there.
    const auto bridged = city.find_path(from, to);
    std::printf("water: dear %.0f m, %.0f swum\n", length(bridged, from), wet_length(world, bridged, from));
    CHECK(!bridged.empty() && near(bridged.back().x, to.x) && near(bridged.back().z, to.z));
    CHECK(wet_length(world, bridged, from) < 0.5 && length(bridged, from) > length(across, from) + 5);
    CHECK(sound(city, bridged, from) && !city.clear_line(from, to));
    const Vec3 crossed = walk(world, bridged, from, 25);
    CHECK(std::hypot(crossed.x - to.x, crossed.z - to.z) < 0.6);
    // In the river: out of it, on to where it's going (swimming there and
    // climbing the bank).
    const auto out = city.find_path(swimming, to);
    CHECK(!out.empty() && near(out.back().x, to.x) && near(out.back().z, to.z));
    const Vec3 climbed = walk(world, out, swimming, 25);
    std::printf("water: from the river, %.0f m, ended %.1f m from it\n", length(out, swimming),
                std::hypot(climbed.x - to.x, climbed.z - to.z));
    CHECK(std::hypot(climbed.x - to.x, climbed.z - to.z) < 1.0);
    // Far from the bridge, the way round to it more than a search looks at,
    // the water dearer still: found on the coarse guide and walked out
    // (before, swum: the search ran out and fell back to cheap water).
    NavGrid::Settings short_sighted = dear;
    short_sighted.water_cost = 20;
    short_sighted.max_expansions = 4000;
    const NavGrid hasty(world, open_field(), MoveParams{}, short_sighted);
    const Vec3 far_from{-30, 0, 90}, far_to{-70, 0, 90};
    const auto guided = hasty.find_path(far_from, far_to);
    std::printf("water: far from the bridge, %.0f m, %.0f swum\n", length(guided, far_from),
                wet_length(world, guided, far_from));
    CHECK(!guided.empty() && near(guided.back().x, far_to.x) && near(guided.back().z, far_to.z));
    CHECK(wet_length(world, guided, far_from) < 0.5 && sound(hasty, guided, far_from));
    const Vec3 walked = walk(world, guided, far_from, 60);
    CHECK(std::hypot(walked.x - far_to.x, walked.z - far_to.z) < 0.6);
    // Beyond even the guide's search: swum, not ended on the bank (the
    // river's nearer the goal than anything on this side).
    short_sighted.max_expansions = 300;
    const NavGrid blind(world, open_field(), MoveParams{}, short_sighted);
    const auto swum = blind.find_path(far_from, far_to);
    std::printf("water: past the guide's search too, %.0f m, %.0f swum\n", length(swum, far_from),
                wet_length(world, swum, far_from));
    CHECK(!swum.empty() && near(swum.back().x, far_to.x) && near(swum.back().z, far_to.z));
    // ... where one looking further goes round by the bridge.
    short_sighted.max_expansions = NavGrid::Settings{}.max_expansions;
    const NavGrid patient(world, open_field(), MoveParams{}, short_sighted);
    const auto round = patient.find_path(far_from, far_to);
    CHECK(!round.empty() && near(round.back().x, far_to.x) && wet_length(world, round, far_from) < 0.5);
}

// Theed's river and channels (bug reports: city battle fighters swimming
// them): with a city battle's grid, the Rebels' staging point's way to
// Theed North keeps to the streets and bridges (before, 675 m of its 795
// swum, along the river). Skipped without Naboo's terrain.
void test_theed_keeps_dry_if_present() {
    if (!std::filesystem::exists("game/hubs/galaxy.ini")) {
        std::printf("theed: no galaxy here, skipped\n");
        return;
    }
    const GalaxyConfig galaxy = load_galaxy("game/hubs/galaxy.ini");
    const PlanetConfig* naboo = galaxy.find("Naboo");
    if (naboo == nullptr || !std::filesystem::exists(naboo->bake.string() + ".r32")) {
        std::printf("theed: no Naboo terrain here, skipped\n");
        return;
    }
    const HubConfig hub = load_hub(naboo->hub);
    const auto theed = std::find_if(hub.towns.begin(), hub.towns.end(), [](const HubTown& t) { return t.name == "Theed"; });
    CHECK(theed != hub.towns.end());
    if (theed == hub.towns.end()) return;
    const auto world = load_world(naboo->bake);
    const Vec3 center{theed->center.x, world->terrain().height_at(theed->center.x, theed->center.z), theed->center.z};
    const CityPostPlan plan = plan_city_posts(*world, theed->name, center, theed->radius, 0, {}, theed->battle_posts,
                                              theed->battle_staging);
    const Battlefield ground = city_battle_ground(center, city_area_radius(theed->radius), {});
    const NavGrid grid(*world, ground, MoveParams{}, city_navigation_settings());
    // The staging point by Theed's south bank (-5194 3854), and Theed North.
    const Vec3 from = plan.staging[3];
    const auto north = std::find_if(plan.posts.begin(), plan.posts.end(), [](const CommandPost& p) {
        return std::abs(p.position.x - 5267.8) < 1 && std::abs(p.position.z - 4608.6) < 1;
    });
    CHECK(std::abs(from.x - 5194.3) < 1 && north != plan.posts.end());
    if (north == plan.posts.end()) return;
    const auto path = grid.find_path(from, north->position);
    const double swum = wet_length(*world, path, from);
    std::printf("theed: Rebel staging to Theed North, %.0f m, %.0f swum\n", length(path, from), swum);
    CHECK(!path.empty() && std::hypot(path.back().x - north->position.x, path.back().z - north->position.z) < 1);
    CHECK(swum < 30);
}

// Tyrena's river (city battle captures tyr_13 to tyr_71: fighters swimming
// it): its bridges a few hundred meters apart, the dry way from a staging
// point to a post 250 to 700 m longer than the one swum. With a city
// battle's grid each of these keeps dry (before, 25 to 61 m of each swum:
// water at 4 was cheaper than the way round, and dearer, the search ran
// out and fell back to swimming). Skipped without Corellia's terrain.
void test_tyrena_keeps_dry_if_present() {
    if (!std::filesystem::exists("game/hubs/galaxy.ini")) {
        std::printf("tyrena: no galaxy here, skipped\n");
        return;
    }
    const GalaxyConfig galaxy = load_galaxy("game/hubs/galaxy.ini");
    const PlanetConfig* corellia = galaxy.find("Corellia");
    if (corellia == nullptr || !std::filesystem::exists(corellia->bake.string() + ".r32")) {
        std::printf("tyrena: no Corellia terrain here, skipped\n");
        return;
    }
    const HubConfig hub = load_hub(corellia->hub);
    const auto tyrena = std::find_if(hub.towns.begin(), hub.towns.end(), [](const HubTown& t) { return t.name == "Tyrena"; });
    CHECK(tyrena != hub.towns.end());
    if (tyrena == hub.towns.end()) return;
    const auto world = load_world(corellia->bake);
    const Vec3 center{tyrena->center.x, world->terrain().height_at(tyrena->center.x, tyrena->center.z), tyrena->center.z};
    const CityPostPlan plan = plan_city_posts(*world, tyrena->name, center, tyrena->radius, 0, {}, tyrena->battle_posts,
                                              tyrena->battle_staging);
    const Battlefield ground = city_battle_ground(center, city_area_radius(tyrena->radius), {});
    const NavGrid grid(*world, ground, MoveParams{}, city_navigation_settings());
    // Galaxies x z: the staging point north of the river and the one east
    // of the town, to the posts across it to the west.
    const auto at = [&](const auto& list, double x, double z, auto position) {
        return std::find_if(list.begin(), list.end(), [&](const auto& p) {
            const Vec3 v = position(p);
            return std::abs(v.x + x) < 1 && std::abs(v.z - z) < 1;
        });
    };
    const auto spot = [](const Vec3& v) { return v; };
    const auto post_spot = [](const CommandPost& p) { return p.position; };
    struct Way {
        double from_x, from_z, to_x, to_z;
    };
    for (const Way way : {Way{-5269, -2153, -5671, -2127}, Way{-5269, -2153, -5629.2, -2373},
                          Way{-4921, -2523, -5671, -2127}, Way{-5645, -2511, -5281.9, -2295}}) {
        const auto from = at(plan.staging, way.from_x, way.from_z, spot);
        const auto post = at(plan.posts, way.to_x, way.to_z, post_spot);
        CHECK(from != plan.staging.end() && post != plan.posts.end());
        if (from == plan.staging.end() || post == plan.posts.end()) continue;
        const auto began = std::chrono::steady_clock::now();
        const auto path = grid.find_path(*from, post->position);
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
        const double swum = wet_length(*world, path, *from);
        std::printf("tyrena: %.0f %.0f to %s, %.0f m, %.0f swum, %.2f s\n", way.from_x, way.from_z,
                    post->shown_name().c_str(), length(path, *from), swum, took);
        CHECK(!path.empty() && std::hypot(path.back().x - post->position.x, path.back().z - post->position.z) < 1);
        CHECK(swum < 5);
    }
}

// Keren's river: its bridges far apart, the dry way from the staging
// points north and east of the town to the outskirts posts south of the
// river 600 m to 1.1 km longer than the way swum, and the guide's way round
// more than its search looked at when it looked no farther than the fine
// grid's (before, 123 to 359 m of each swum). Skipped without Naboo's
// terrain.
void test_keren_keeps_dry_if_present() {
    if (!std::filesystem::exists("game/hubs/galaxy.ini")) {
        std::printf("keren: no galaxy here, skipped\n");
        return;
    }
    const GalaxyConfig galaxy = load_galaxy("game/hubs/galaxy.ini");
    const PlanetConfig* naboo = galaxy.find("Naboo");
    if (naboo == nullptr || !std::filesystem::exists(naboo->bake.string() + ".r32")) {
        std::printf("keren: no Naboo terrain here, skipped\n");
        return;
    }
    const HubConfig hub = load_hub(naboo->hub);
    const auto keren = std::find_if(hub.towns.begin(), hub.towns.end(), [](const HubTown& t) { return t.name == "Keren"; });
    CHECK(keren != hub.towns.end());
    if (keren == hub.towns.end()) return;
    const auto world = load_world(naboo->bake);
    const Vec3 center{keren->center.x, world->terrain().height_at(keren->center.x, keren->center.z), keren->center.z};
    const CityPostPlan plan = plan_city_posts(*world, keren->name, center, keren->radius, 0, {}, keren->battle_posts,
                                              keren->battle_staging);
    const Battlefield ground = city_battle_ground(center, city_area_radius(keren->radius), {});
    const NavGrid grid(*world, ground, MoveParams{}, city_navigation_settings());
    struct Way {
        double from_x, from_z;  // Galaxies x z
        const char* post;
    };
    for (const Way way : {Way{1799, 3168, "Keren South-East Outskirts"}, Way{1799, 3168, "Keren South-West Outskirts"},
                          Way{1408.9, 2678.7, "Keren South-West Outskirts"}}) {
        const auto from = std::find_if(plan.staging.begin(), plan.staging.end(), [&](const Vec3& v) {
            return std::abs(v.x + way.from_x) < 1 && std::abs(v.z - way.from_z) < 1;
        });
        const auto post = std::find_if(plan.posts.begin(), plan.posts.end(),
                                       [&](const CommandPost& p) { return p.shown_name() == way.post; });
        CHECK(from != plan.staging.end() && post != plan.posts.end());
        if (from == plan.staging.end() || post == plan.posts.end()) continue;
        const auto path = grid.find_path(*from, post->position);
        const double swum = wet_length(*world, path, *from);
        std::printf("keren: %.0f %.0f to %s, %.0f m, %.0f swum\n", way.from_x, way.from_z, way.post,
                    length(path, *from), swum);
        CHECK(!path.empty() && std::hypot(path.back().x - post->position.x, path.back().z - post->position.z) < 1);
        CHECK(swum < 5);
    }
}

// Every town's staging points (its file's BattleStaging lines) out of deep
// water and walked in from, on each planet whose terrain is here, as
// swbfo_hub_audit --battle-posts finds them: Gondula Ewok Lakeside
// Village's west point stood out in the lake (its side came back swimming),
// and the Imperial Prison's west and south points up on the plateau round
// its sunken yard, 610 to 770 m round to a gate, where the route search the
// planner and the audit use (city_post_route_most) found no way in. Each
// fighter's spawn spot round a point (city_spawn_spot, 4 m) is out of deep
// water, and a route from the point gets within 4 m of its nearest post or
// the hub (the post the others are reached from), inside the battle's area.
// (city_battle_test's test_town_staging_clear holds the files to their 75 to
// 150 m from the nearest post, no terrain needed; this needs the terrain.)
// And every fighter's spawn spot round each post (its spawn ring) and each
// staging point is ground the battle's grid stands on, dry, and walks to
// its middle, as the audit checks them: city_spawn_spot took spots against
// walls and among props no bot's grid stands on (Coronet's South-East
// Outskirts, Central Panshee's North and East, Theed's staging 2 and seven
// more), until it asked the grid's tests (NavGrid::stands).
void test_town_staging_walked_in_if_present() {
    if (!std::filesystem::exists("game/hubs/galaxy.ini")) {
        std::printf("staging: no galaxy here, skipped\n");
        return;
    }
    const GalaxyConfig galaxy = load_galaxy("game/hubs/galaxy.ini");
    const auto began = std::chrono::steady_clock::now();
    int planets = 0, towns = 0, wet = 0, stranded = 0, unstood = 0;
    for (const PlanetConfig& planet : galaxy.planets) {
        if (!std::filesystem::exists(planet.bake.string() + ".r32")) continue;
        const HubConfig hub = load_hub(planet.hub);
        if (std::none_of(hub.towns.begin(), hub.towns.end(), [](const HubTown& t) { return !t.battle_staging.empty(); })) {
            continue;
        }
        ++planets;
        const auto world = load_world(planet.bake);
        const double step_up = MoveParams{}.step_up;
        for (const HubTown& town : hub.towns) {
            if (town.battle_staging.size() < size_t(city_battle_sides) || town.battle_posts.empty()) continue;
            ++towns;
            const Vec3 middle{town.center.x, world->terrain().height_at(town.center.x, town.center.z), town.center.z};
            const CityPostPlan plan = plan_city_posts(*world, town.name, middle, town.radius, 0, {}, town.battle_posts,
                                                      town.battle_staging);
            // The audit's grid: the area, out to the pads its pilots walk to.
            Battlefield area;
            area.name = town.name + " battle";
            const double reach_out = city_area_radius(town.radius) + city_pad_reach + 60;
            area.min_x = middle.x - reach_out, area.max_x = middle.x + reach_out;
            area.min_z = middle.z - reach_out, area.max_z = middle.z + reach_out;
            const NavGrid grid(*world, area);
            const auto walks = [&](Vec3 a, Vec3 b) {
                const std::vector<Vec3> path = grid.find_path(a, b, city_post_route_most);
                return !path.empty() && std::hypot(path.back().x - b.x, path.back().z - b.z) < 4;
            };
            // Each fighter's spot round a post or staging point.
            const auto ring_check = [&](const std::string& what, Vec3 at, double ring) {
                Vec3 mid = world->clamp(at);
                const double terrain = world->terrain().height_at(mid.x, mid.z);
                mid.y = world->support_at(mid.x, mid.z, std::max(terrain, at.y) + 1.0, step_up).height;
                if (mid.y < -1e8) mid.y = terrain;
                for (uint32_t k = 0; k < 16; ++k) {
                    const Vec3 p = city_spawn_spot(*world, at, ring, k, step_up);
                    const char* fault = world->ground_at(p.x, p.z, p.y, 0.05).water ? "in deep water"
                                        : !grid.walkable(p)                         ? "not walkable"
                                        : !walks(p, mid)                            ? "no way to its middle"
                                                                                    : nullptr;
                    if (fault == nullptr) continue;
                    ++unstood;
                    std::printf("  %s (%s): %s spawn ring, fighter %u at %.1f %.1f: %s\n", town.name.c_str(),
                                planet.name.c_str(), what.c_str(), k, -p.x, p.z, fault);
                }
            };
            for (const CommandPost& post : plan.posts) ring_check(post.shown_name(), post.position, post.spawn_radius);
            for (int s = 0; s < city_battle_sides; ++s) {
                const Vec3 st = plan.staging[size_t(s)];
                ring_check("staging " + std::to_string(s + 1), st, 4.0);
                int in_water = 0;
                for (uint32_t k = 0; k < 16; ++k) {
                    const Vec3 p = city_spawn_spot(*world, st, 4.0, k, step_up);
                    in_water += world->ground_at(p.x, p.z, p.y, 0.05).water;
                }
                const auto nearest = std::min_element(plan.posts.begin(), plan.posts.end(), [&](const auto& a, const auto& b) {
                    return std::hypot(a.position.x - st.x, a.position.z - st.z) <
                           std::hypot(b.position.x - st.x, b.position.z - st.z);
                });
                const bool inside = std::hypot(st.x - middle.x, st.z - middle.z) <= city_area_radius(town.radius);
                const bool in = inside && (walks(st, nearest->position) || walks(st, plan.hub));
                if (in_water > 0) {
                    ++wet;
                    std::printf("  %s (%s): staging %d at %.1f %.1f puts %d of 16 fighters in deep water\n",
                                town.name.c_str(), planet.name.c_str(), s + 1, -st.x, st.z, in_water);
                }
                if (!in) {
                    ++stranded;
                    std::printf("  %s (%s): staging %d at %.1f %.1f: %s\n", town.name.c_str(), planet.name.c_str(), s + 1,
                                -st.x, st.z, inside ? "no way in to its nearest post or the hub" : "past the area");
                }
            }
        }
    }
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    std::printf("staging: %d planets, %d towns, %d staging points in deep water, %d not walked in from, %d spawn spots "
                "not stood on, %.0f s\n",
                planets, towns, wet, stranded, unstood, took);
    CHECK(wet == 0);
    CHECK(stranded == 0);
    CHECK(unstood == 0);
    if (planets == int(galaxy.planets.size())) CHECK(towns >= 44);
}

// A city battle's ground worked out ahead (NavWarmup, in its minute's
// warning): a grid sharing its store plans Tyrena's far routes with
// nothing left to work out but the search, and finds the same routes as a
// grid of its own, cold. (Cold, a town's first far route took 7 to 20 s,
// two thirds of it building tiles, on the planner's one thread.) A bot
// spawning a few meters off its staging point works out next to nothing
// either. A grid of another battlefield isn't let in. Skipped without
// Corellia's terrain.
void test_warmed_routes_if_present() {
    if (!std::filesystem::exists("game/hubs/galaxy.ini")) {
        std::printf("warmed: no galaxy here, skipped\n");
        return;
    }
    const GalaxyConfig galaxy = load_galaxy("game/hubs/galaxy.ini");
    const PlanetConfig* corellia = galaxy.find("Corellia");
    if (corellia == nullptr || !std::filesystem::exists(corellia->bake.string() + ".r32")) {
        std::printf("warmed: no Corellia terrain here, skipped\n");
        return;
    }
    const HubConfig hub = load_hub(corellia->hub);
    const auto tyrena = std::find_if(hub.towns.begin(), hub.towns.end(), [](const HubTown& t) { return t.name == "Tyrena"; });
    CHECK(tyrena != hub.towns.end());
    if (tyrena == hub.towns.end()) return;
    const auto world = load_world(corellia->bake);
    const Vec3 center{tyrena->center.x, world->terrain().height_at(tyrena->center.x, tyrena->center.z), tyrena->center.z};
    const CityPostPlan plan = plan_city_posts(*world, tyrena->name, center, tyrena->radius, 0, {}, tyrena->battle_posts,
                                              tyrena->battle_staging);
    const Battlefield ground = city_battle_ground(center, city_area_radius(tyrena->radius), {});
    // The staging point north of the river to the posts across it, west
    // and north-west (Galaxies x z), each by a bridge.
    const auto staging = std::find_if(plan.staging.begin(), plan.staging.end(),
                                      [](const Vec3& v) { return std::abs(v.x - 5269) < 1 && std::abs(v.z + 2153) < 1; });
    CHECK(staging != plan.staging.end());
    if (staging == plan.staging.end()) return;
    std::vector<std::pair<Vec3, Vec3>> routes;
    for (const CommandPost& post : plan.posts) {
        if (post.shown_name() == "Tyrena West" || post.shown_name() == "Tyrena North-West Outskirts") {
            routes.push_back({*staging, post.position});
        }
    }
    CHECK(routes.size() == 2);
    const auto timed = [](const NavGrid& grid, Vec3 from, Vec3 to, double& seconds) {
        const auto began = std::chrono::steady_clock::now();
        auto path = grid.find_path(from, to);
        seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
        return path;
    };
    const auto same = [](const std::vector<Vec3>& a, const std::vector<Vec3>& b) {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](Vec3 p, Vec3 q) {
                   return p.x == q.x && p.y == q.y && p.z == q.z;
               });
    };
    NavWarmup warmup(*world, ground, city_navigation_settings(), routes, 2);
    for (int i = 0; i < 6000 && !warmup.done(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(warmup.done() && warmup.routes_done() == routes.size());
    std::printf("warmed: Tyrena's two routes worked out ahead in %.2f s\n", warmup.seconds());
    for (const auto& [from, to] : routes) {
        const NavGrid cold(*world, ground, MoveParams{}, city_navigation_settings());
        const NavGrid warm(*world, ground, MoveParams{}, city_navigation_settings());
        CHECK(warm.share(warmup.store()));
        double cold_s = 0, warm_s = 0;
        const auto cold_path = timed(cold, from, to, cold_s);
        const auto warm_path = timed(warm, from, to, warm_s);
        std::printf("warmed: %.0f m away, cold %.2f s (%zu tiles worked out), warmed %.2f s (%zu of %zu)\n",
                    std::hypot(to.x - from.x, to.z - from.z), cold_s, cold.tiles_worked_out(), warm_s,
                    warm.tiles_worked_out(), warm.tiles_built());
        CHECK(same(cold_path, warm_path));
        CHECK(cold.tiles_worked_out() > 100 && warm.tiles_worked_out() == 0);
        CHECK(warm_s < cold_s * 0.6);
        // Spawned 3 m off it: its route's tiles are all there, near enough.
        const NavGrid beside(*world, ground, MoveParams{}, city_navigation_settings());
        beside.share(warmup.store());
        const auto path = beside.find_path(from + Vec3{3, 0, 0}, to);
        CHECK(!path.empty() && std::hypot(path.back().x - to.x, path.back().z - to.z) < 1);
        CHECK(beside.tiles_worked_out() * 10 < cold.tiles_worked_out());
    }
    // Another battlefield's grid (the same ground, bigger), or other settings: not let in.
    Battlefield wider = ground;
    wider.max_x += 50;
    const NavGrid other(*world, wider, MoveParams{}, city_navigation_settings());
    CHECK(!other.share(warmup.store()));
    const NavGrid plain(*world, ground, MoveParams{}, NavGrid::Settings{.clearance = 0.3});
    CHECK(!plain.share(warmup.store()));
}

} // namespace

// A grid that builds apart (the one a battle's bots think with, on a few
// threads): it works nothing out itself; its tiles, its routes and what's
// known of a drop come from a RoutePlanner's threads.
void test_apart() {
    const Heightfield ground = flat();
    MapCollision wall;
    add_box(wall, {-50.5, 0, 20}, {-49.5, 3, 80});
    World world(ground);
    world.add_map_collision(wall);
    const Battlefield field = open_field();
    const NavGrid plain(world, field);
    const NavGrid shared(world, field);
    shared.build_apart();
    RoutePlanner planner(world, field, 2);
    const Vec3 from{-30, 0, 50}, to{-70, 0, 50}, beside{-30, 0, 62};
    const auto pause = [] { std::this_thread::sleep_for(std::chrono::milliseconds(5)); };

    // Nothing of the ground yet: nothing walkable, no line clear, no routes.
    CHECK(shared.tiles_built() == 0 && !shared.walkable(from) && !shared.clear_line(from, beside));
    bool threw = false;
    try {
        shared.find_path(from, to);
    } catch (const std::logic_error&) {
        threw = true;
    }
    CHECK(threw);
    // Asked of it, a line's tiles are wanted (all of them at once), worked
    // out by the planner and installed: then it answers as a grid of its own.
    const auto ask = [&](Vec3 a, Vec3 b) {
        bool clear = false;
        for (int i = 0; i < 1000; ++i) {
            clear = shared.clear_line(a, b);
            const std::vector<size_t> wanted = shared.take_wanted();
            planner.want_tiles(wanted);
            bool came = false;
            for (int wait = 0; wait < 400 && !wanted.empty() && !came; ++wait) {
                for (NavGrid::Built& tile : planner.take_tiles()) {
                    shared.install(std::move(tile));
                    came = true;
                }
                if (!came) pause();
            }
            if (wanted.empty()) break;
        }
        return clear;
    };
    CHECK(ask(from, beside) && plain.clear_line(from, beside));
    CHECK(!ask(from, to) && !plain.clear_line(from, to));
    CHECK(shared.tiles_built() > 0 && shared.tiles_built() < 64);
    CHECK(shared.walkable(from) && !shared.walkable({-50, 0, 50}));
    // Forgotten (something destroyed): wanted again.
    shared.forget(-1e9, 1e9, -1e9, 1e9);
    planner.forget();
    CHECK(!shared.walkable(from));
    CHECK(ask(from, beside) && shared.walkable(from));

    // A route: asked for, taken when it's worked out (once), the same as
    // the grid's own.
    const auto path = plain.find_path(from, to);
    const uint64_t ticket = planner.ask(from, to);
    std::optional<std::vector<Vec3>> planned;
    for (int i = 0; i < 2000 && !planned; ++i) {
        planned = planner.take(ticket);
        if (!planned) pause();
    }
    CHECK(planned && planned->size() == path.size() && near(length(*planned, from), length(path, from)));
    CHECK(!planner.take(ticket));
    // One no longer wanted never comes.
    const uint64_t dropped = planner.ask(to, from);
    planner.cancel(dropped);
    for (int i = 0; i < 40; ++i) pause();
    CHECK(!planner.take(dropped));
    const RoutePlanner::Perf perf = planner.take_perf();
    CHECK(perf.routes >= 1 && perf.tiles > 0);
    // A drop: yes until it's known (and on flat ground, yes then too).
    CHECK(planner.leads_back(from, beside));
    for (int i = 0; i < 40; ++i) pause();
    CHECK(planner.leads_back(from, beside) && planner.take_perf().drops == 1);
}

int main() {
    test_open_ground();
    test_apart();
    test_around_a_wall();
    test_rocks_and_logs();
    test_barriers();
    test_slopes();
    test_cost();
    test_stacked();
    test_edges();
    test_inside_a_prop();
    test_backward();
    test_coping();
    test_high_and_deadly();
    test_crack();
    test_pit();
    test_planet_scale_open_terrain();
    test_tatooine_real_bake_if_present();
    test_water();
    test_theed_keeps_dry_if_present();
    test_tyrena_keeps_dry_if_present();
    test_keren_keeps_dry_if_present();
    test_warmed_routes_if_present();
    test_town_staging_walked_in_if_present();
    return swbfo::test::finish("nav_test");
}
