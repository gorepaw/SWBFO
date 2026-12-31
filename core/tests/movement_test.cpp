// Heightfield sampling and character movement on synthetic terrain.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numbers>

#include "swbfo/core/heightfield.h"
#include "swbfo/core/json.h"
#include "swbfo/core/movement.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using swbfo::test::near;

namespace {

// 101 x 101 samples, 1 m apart, Galaxies origin (0, 0): game x runs 0..-100,
// z 0..100. Height from a function of the Galaxies position.
template <typename F>
Heightfield make_ground(F height) {
    std::vector<float> heights;
    for (int row = 0; row < 101; ++row) {
        for (int column = 0; column < 101; ++column) {
            heights.push_back(float(height(double(column), double(row))));
        }
    }
    return Heightfield(101, 1.0, 0, 0, std::move(heights));
}

constexpr double dt = 1.0 / 30;

MoveState run(MoveState state, MoveInput input, const World& world, int ticks) {
    for (int i = 0; i < ticks; ++i) {
        input.sequence++;
        state = simulate_move(state, input, world, MoveParams{}, dt);
    }
    return state;
}

MoveState run(MoveState state, MoveInput input, const Heightfield& ground, int ticks) {
    return run(state, input, World(ground), ticks);
}

void test_heightfield() {
    // A plane rising 0.5 m per Galaxies meter in x: exact on both triangles.
    const Heightfield ramp = make_ground([](double gx, double) { return gx * 0.5; });
    CHECK(near(ramp.height_at(-10, 10), 5));
    CHECK(near(ramp.height_at(-10.25, 10.75), 5.125));  // second triangle of the cell
    CHECK(near(ramp.height_at(-10.75, 10.25), 5.375));  // first triangle
    CHECK(near(ramp.height_at(50, 10), 0));             // outside: nearest edge
    const Vec3 n = ramp.normal_at(-10.5, 10.5);
    CHECK(n.y > 0 && near(n.length(), 1) && n.x > 0);  // uphill is game -x, so it leans toward +x
    // A single raised sample shows which diagonal splits the cells.
    const Heightfield bump = make_ground([](double gx, double gz) { return gx == 11 && gz == 10 ? 1.0 : 0.0; });
    // Cell (10, 10) splits along the line from (11, 10) to (10, 11): its
    // midpoint is halfway up the bump.
    CHECK(near(bump.height_at(-10.5, 10.5), 0.5));
    const Vec3 inside = bump.clamp({5, 0, 150});
    CHECK(inside.x == 0 && inside.z == 100);
    // A point that isn't one (NaN, from a bug elsewhere) reads the grid's
    // first cell, not memory far outside it.
    const double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK(std::isfinite(ramp.normal_at(nan, nan).y));
    (void)ramp.height_at(nan, 10);
    CHECK(near(ramp.height_at(-1e300, 10), ramp.height_at(-100, 10)));  // far off: the edge, as before
}

void test_running() {
    const Heightfield flat = make_ground([](double, double) { return 2.0; });
    MoveState start;
    start.position = {-50, 2, 50};
    MoveInput forward;
    forward.forward = 127;
    forward.yaw = 0;  // facing -Z
    const MoveState after = run(start, forward, flat, 60);  // 2 s
    const MoveParams params;
    // Reaches run speed within 0.14 s, so covers just under 2 s worth.
    CHECK(after.position.z < 50 - 2 * params.run_speed + 0.5 && after.position.z > 50 - 2 * params.run_speed);
    CHECK(near(after.position.x, -50) && near(after.position.y, 2) && after.grounded);

    // Facing +X (yaw -90 degrees) and sprinting.
    MoveInput sprint = forward;
    sprint.yaw = float(-std::numbers::pi / 2);
    sprint.buttons = MoveInput::sprint;
    const MoveState sprinted = run(start, sprint, flat, 30);
    CHECK(near(sprinted.velocity.x, params.run_speed * params.sprint_factor, 1e-6) && sprinted.position.x > -50 + 7);
    CHECK(sprinted.sprinting && sprinted.energy < params.max_energy);

    // Strafing right while facing -Z moves toward +X at strafe speed.
    MoveInput strafe;
    strafe.right = 127;
    const MoveState strafed = run(start, strafe, flat, 30);
    CHECK(near(strafed.velocity.x, params.strafe_speed) && near(strafed.velocity.z, 0));

    // Letting go stops quickly.
    const MoveState stopped = run(after, MoveInput{}, flat, 10);
    CHECK(near(stopped.velocity.length(), 0));
    // The Force's pool (docs/JEDI.md, J4) refills at its rate, up to its
    // size; with none (anyone else) it stays empty.
    MoveParams jedi;
    jedi.max_force = 100;
    jedi.force_regen = 5;
    MoveState drained = start;
    drained.force = 10;
    const World flat_world(flat);
    MoveState rested = drained;
    for (int i = 0; i < 60; ++i) rested = simulate_move(rested, MoveInput{}, flat_world, jedi, dt);  // 2 s
    CHECK(near(rested.force, 20, 1e-6));
    for (int i = 0; i < 900; ++i) rested = simulate_move(rested, MoveInput{}, flat_world, jedi, dt);
    CHECK(near(rested.force, 100, 1e-9));
    CHECK(run(drained, MoveInput{}, flat, 30).force == 0);
}

// Crouch: a press standing still crouches (a second stands), slower;
// sprinting or a jump stands up. A press on the move rolls that way, fast at
// first, for its energy; rolling, the stick doesn't steer.
void test_crouch_and_roll() {
    const Heightfield flat = make_ground([](double, double) { return 0.0; });
    const MoveParams params;
    MoveState start;
    start.position = {-50, 0, 50};
    MoveInput press;
    press.buttons = MoveInput::crouch;
    MoveState crouched = run(start, press, flat, 3);  // held: one press
    CHECK(crouched.crouched && crouched.crouch_held && !crouched.rolling());
    MoveInput forward;
    forward.forward = 127;
    crouched = run(crouched, forward, flat, 30);
    CHECK(crouched.crouched && near(crouched.velocity.length(), params.run_speed * params.crouch_factor, 1e-6));
    MoveState stood = run(run(crouched, MoveInput{}, flat, 1), press, flat, 1);
    CHECK(!stood.crouched);
    MoveInput sprint = forward;
    sprint.buttons = MoveInput::sprint;
    CHECK(!run(crouched, sprint, flat, 1).crouched);
    MoveInput jump;
    jump.buttons = MoveInput::jump;
    const MoveState jumped = run(crouched, jump, flat, 1);
    CHECK(!jumped.crouched && jumped.grounded);  // stands, doesn't jump

    // Strafing right, a press rolls right (+X): a third faster than running
    // at first, slowing, about 5 m; then it's over, and the energy's spent.
    MoveInput strafe;
    strafe.right = 127;
    MoveState moving = run(start, strafe, flat, 15);
    MoveInput roll = strafe;
    roll.buttons = MoveInput::crouch;
    MoveState rolled = run(moving, roll, flat, 1);
    CHECK(rolled.rolling() && !rolled.crouched &&
          near(rolled.velocity.x, params.run_speed * params.roll_speed_factor, 0.5) &&
          near(rolled.energy, moving.energy - params.energy_cost_roll, 1));
    // Steering the other way does nothing while it rolls.
    MoveInput back;
    back.right = -127;
    const double from = rolled.position.x;
    rolled = run(rolled, back, flat, int(params.roll_time / dt) - 2);
    std::printf("roll: %.2f m in %.2f s\n", rolled.position.x - from, params.roll_time);
    CHECK(rolled.rolling() && rolled.position.x - from > 4 && rolled.position.x - from < 7);
    rolled = run(rolled, back, flat, 10);
    CHECK(!rolled.rolling() && rolled.velocity.x < 0);
    // Without the energy, a press on the move crouches instead.
    moving.energy = params.energy_cost_roll - 1;
    const MoveState tired = run(moving, roll, flat, 1);
    CHECK(!tired.rolling() && tired.crouched);
}

void test_slopes_and_jumps() {
    // Gentle slope up toward game -x (0.3 m per meter): walked, staying on the ground.
    const Heightfield gentle = make_ground([](double gx, double) { return gx * 0.3; });
    MoveState start;
    start.position = {-20, gentle.height_at(-20, 50), 50};
    MoveInput uphill;
    uphill.forward = 127;
    uphill.yaw = float(std::numbers::pi / 2);  // facing -X
    const MoveState climbed = run(start, uphill, gentle, 30);
    CHECK(climbed.position.x < -24 && climbed.grounded);
    CHECK(near(climbed.position.y, gentle.height_at(climbed.position.x, climbed.position.z)));

    // Steep cliff (2 m per meter, 63 degrees): blocked going up.
    const Heightfield cliff = make_ground([](double gx, double) { return gx < 30 ? 0.0 : (gx - 30) * 2; });
    start.position = {-25, 0, 50};
    const MoveState blocked = run(start, uphill, cliff, 60);
    CHECK(blocked.position.x > -31 && blocked.position.y < 1);

    // Jump: leaves the ground, peaks near v^2 / 2g, lands again.
    const Heightfield flat = make_ground([](double, double) { return 0.0; });
    start.position = {-50, 0, 50};
    MoveInput jump;
    jump.buttons = MoveInput::jump;
    MoveState state = run(start, jump, flat, 1);
    CHECK(!state.grounded && state.position.y > 0);
    double peak = 0;
    int ticks = 1;
    while (!state.grounded && ticks < 100) {
        state = run(state, MoveInput{}, flat, 1);
        peak = std::max(peak, state.position.y);
        ++ticks;
    }
    const MoveParams params;
    CHECK(state.grounded && near(state.position.y, 0));
    // v^2 / 2g, plus the first tick's rise before gravity applies (about v dt / 2).
    CHECK(near(peak, params.jump_speed * params.jump_speed / (2 * params.gravity), 0.12));
    CHECK(ticks > 30 && ticks < 40);  // about 1.2 s in the air

    // Running off a ledge falls instead of snapping down.
    const Heightfield ledge = make_ground([](double, double gz) { return gz < 50 ? 5.0 : 0.0; });
    start.position = {-50, 5, 48};
    MoveInput off;
    off.forward = 127;
    off.yaw = float(std::numbers::pi);  // facing +Z
    state = run(start, off, ledge, 8);
    CHECK(!state.grounded && state.position.y > 0.5);
    state = run(state, off, ledge, 40);
    CHECK(state.grounded && near(state.position.y, 0));
}

// Bug report 30: fast into a rise of the terrain more than a step over
// where a tick began (a fall onto a hillside), never under it and through.
void test_fast_into_a_rise() {
    MoveParams params;
    // Walkable (48 degrees, 1.1 m a meter) from game x -30: sliding at it
    // fast (70 m/s, 2.3 m a tick: 2.6 m up, past what ground_at climbs
    // back onto), it ends on it.
    const Heightfield hill = make_ground([](double gx, double) { return gx < 30 ? 0.0 : (gx - 30) * 1.1; });
    const World hill_world(hill);
    MoveState state;
    state.position = {-25, 0.2, 50};
    state.velocity = {-70, 0, 0};
    state.grounded = false;
    bool under = false;
    for (int i = 0; i < 45; ++i) {
        state = simulate_move(state, MoveInput{}, hill_world, params, dt);
        under = under || state.position.y < hill.height_at(state.position.x, state.position.z) - 0.01;
    }
    CHECK(!under && state.grounded && state.position.x < -32);
    CHECK(near(state.position.y, hill.height_at(state.position.x, state.position.z), 0.05));
    // Too steep (63 degrees): stopped at its foot, not through it.
    const Heightfield cliff = make_ground([](double gx, double) { return gx < 30 ? 0.0 : (gx - 30) * 2; });
    const World cliff_world(cliff);
    state = MoveState{};
    state.position = {-27, 4, 50};
    state.velocity = {-40, -20, 0};
    state.grounded = false;
    under = false;
    for (int i = 0; i < 45; ++i) {
        state = simulate_move(state, MoveInput{}, cliff_world, params, dt);
        under = under || state.position.y < cliff.height_at(state.position.x, state.position.z) - 0.01;
    }
    CHECK(!under && state.grounded && state.position.x > -31.5 && state.position.y < 3);
}

// A square floor of half-size `half` centered at (cx, cz), at `height`.
void add_floor(BuildingCollision& b, double cx, double cz, double half, double height) {
    const Vec3 p0{cx - half, height, cz - half}, p1{cx + half, height, cz - half};
    const Vec3 p2{cx + half, height, cz + half}, p3{cx - half, height, cz + half};
    b.floors.push_back({p0, p1, p2, 0});
    b.floors.push_back({p0, p2, p3, 0});
}

void test_buildings() {
    const Heightfield flat = make_ground([](double, double) { return 0.0; });
    const MoveParams params;
    MoveInput east;  // facing +X
    east.forward = 127;
    east.yaw = float(-std::numbers::pi / 2);

    // A low platform is stepped onto.
    BuildingCollision low;
    add_floor(low, -40, 50, 5, 0.4);
    World low_world(flat);
    low_world.add_building(low, {});
    MoveState start;
    start.position = {-50, 0, 50};
    MoveState state = run(start, east, low_world, 30);  // ~5 m east
    CHECK(state.position.x > -46 && near(state.position.y, 0.4) && state.grounded);
    // Running off its far side drops back to the terrain.
    state = run(state, east, low_world, 60);
    CHECK(state.position.x > -34 && near(state.position.y, 0) && state.grounded);

    // A wall stops the body `radius` short of it, and running at it at an
    // angle slides along it.
    BuildingCollision walled;
    walled.walls.push_back({{-45, 0, 40}, {-45, 0, 60}, 3});
    World walled_world(flat);
    walled_world.add_building(walled, {});
    state = run(start, east, walled_world, 60);
    CHECK(near(state.position.x, -45 - params.radius, 1e-6) && near(state.position.z, 50));
    MoveInput northeast = east;
    northeast.yaw = float(-std::numbers::pi / 4);  // between +X and -Z
    state = run(start, northeast, walled_world, 60);
    CHECK(state.position.x <= -45 - params.radius + 1e-9 && state.position.z < 50 - 5);
    // Sprinting at it for a long time never tunnels through.
    MoveInput sprint = east;
    sprint.buttons = MoveInput::sprint;
    state = run(start, sprint, walled_world, 120);
    CHECK(state.position.x < -45);
    // A wall rising from a floor higher than the body can reach doesn't block.
    BuildingCollision overhead;
    overhead.walls.push_back({{-45, 1.5, 40}, {-45, 1.5, 60}, 3});
    World overhead_world(flat);
    overhead_world.add_building(overhead, {});
    CHECK(run(start, east, overhead_world, 60).position.x > -45);

    // Jumping up onto a 1 m platform.
    BuildingCollision high;
    add_floor(high, -40, 50, 6, 1.0);  // x -46..-34
    World high_world(flat);
    high_world.add_building(high, {});
    state = run(start, east, high_world, 20);  // to x ~ -45.6: under its edge, too high to step up
    CHECK(near(state.position.y, 0));
    MoveInput jump = east;
    jump.buttons = MoveInput::jump;
    state = run(state, jump, high_world, 1);
    state = run(state, east, high_world, 35);
    CHECK(state.grounded && near(state.position.y, 1.0) && state.position.x > -46);

    // Placement: Galaxies position and yaw, as in the world snapshot. A floor
    // 1 m along building +X, turned 90 degrees, lands 1 m toward game +Z.
    const Placement placed = placement_from_galaxies(10, 5, 20, 90);
    CHECK(placed.position == (Vec3{-10, 5, 20}) && near(placed.yaw, -std::numbers::pi / 2));
    BuildingCollision pad;
    add_floor(pad, 1, 0, 0.25, 0);
    const Heightfield deep = make_ground([](double, double) { return -100.0; });
    World placed_world(deep);
    placed_world.add_building(pad, placed);
    const World::Ground on = placed_world.ground_at(-10, 21, 5, 0.5);
    CHECK(on.on_floor && near(on.height, 5));
    CHECK(!placed_world.ground_at(-9, 20, 5, 0.5).on_floor);

    // The collision file round-trips.
    walled.floors = high.floors;
    const auto path = std::filesystem::temp_directory_path() / "swbfo_movement_test.collision";
    save_building_collision(walled, path);
    const BuildingCollision loaded = load_building_collision(path);
    std::filesystem::remove(path);
    CHECK(loaded.floors.size() == 2 && loaded.walls.size() == 1 && loaded.floors[1].c == walled.floors[1].c &&
          loaded.walls[0].b == walled.walls[0].b && near(loaded.walls[0].height, 3));
}

// An axis-aligned box as 12 triangles, facing outward (as props do).
void add_box(MapCollision& collision, Vec3 low, Vec3 high, uint8_t blocks = blocks_characters | blocks_shots) {
    const auto corner = [&](int i) {
        return Vec3{i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z};
    };
    const int faces[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
    for (const auto& f : faces) {
        collision.triangles.push_back({corner(f[0]), corner(f[2]), corner(f[1]), blocks});
        collision.triangles.push_back({corner(f[0]), corner(f[3]), corner(f[2]), blocks});
    }
}

void test_map_collision() {
    const Heightfield flat = make_ground([](double, double) { return 0.0; });
    const MoveParams params;
    MoveInput east;  // facing +X
    east.forward = 127;
    east.yaw = float(-std::numbers::pi / 2);
    MoveState start;
    start.position = {-50, 0, 50};

    // A crate stops the body `radius` short of it; at an angle, it slides.
    MapCollision crate;
    add_box(crate, {-46, 0, 45}, {-44, 2, 55});
    World crate_world(flat);
    crate_world.add_map_collision(crate);
    MoveState state = run(start, east, crate_world, 60);
    CHECK(near(state.position.x, -46 - params.radius, 1e-6) && near(state.position.z, 50) && near(state.position.y, 0));
    MoveInput northeast = east;
    northeast.yaw = float(-std::numbers::pi / 4);
    state = run(start, northeast, crate_world, 30);  // reaches it at z ~ 46.4, slides on
    CHECK(near(state.position.x, -46 - params.radius, 1e-6) && state.position.z < 46);
    MoveInput sprint = east;
    sprint.buttons = MoveInput::sprint;
    CHECK(run(start, sprint, crate_world, 120).position.x < -46);
    // Shots stop at its face.
    const auto hit = crate_world.raycast({-50, 1, 50}, {-40, 1, 50});
    CHECK(hit && near(*hit, 0.4));
    CHECK(!crate_world.raycast({-50, 3, 50}, {-40, 3, 50}));  // over it

    // A low box is stepped onto; its top is ground.
    MapCollision low;
    add_box(low, {-46, 0, 45}, {-40, 0.4, 55});
    World low_world(flat);
    low_world.add_map_collision(low);
    state = run(start, east, low_world, 30);
    CHECK(state.position.x > -46 && near(state.position.y, 0.4) && state.grounded);
    CHECK(low_world.ground_at(-43, 50, 0, 0.5).on_floor && !low_world.ground_at(-43, 50, -1, 0.5).on_floor);

    // A leaning face (60 degrees) blocks too, wherever it crosses the body.
    MapCollision lean;
    lean.triangles.push_back({{-45, 0, 40}, {-45, 0, 60}, {-45 + 3 / std::sqrt(3.0), 3, 50}});
    World lean_world(flat);
    lean_world.add_map_collision(lean);
    state = run(start, east, lean_world, 60);
    CHECK(state.position.x < -45 && state.position.x > -46);

    // A raised log's underside, within a step of the feet, isn't ground: it
    // doesn't lift a character into the log.
    MapCollision log;
    add_box(log, {-46, 0.3, 45}, {-40, 1.2, 55});
    World log_world(flat);
    log_world.add_map_collision(log);
    CHECK(!log_world.ground_at(-43, 50, 0, 0.5).on_floor && near(log_world.ground_at(-43, 50, 0, 0.5).height, 0));
    CHECK(near(log_world.ground_at(-43, 50, 1.2, 0.5).height, 1.2));  // its top is

    // A character that ends up inside a prop walks out whichever way it
    // likes, instead of being pinned by faces pushing opposite ways; the
    // prop still stops it from outside.
    MoveState inside;
    inside.position = {-45, 0, 50};
    CHECK(run(inside, east, crate_world, 30).position.x > -44 + params.radius);
    MoveInput west = east;
    west.yaw = float(std::numbers::pi / 2);
    CHECK(run(inside, west, crate_world, 30).position.x < -46 - params.radius);
    CHECK(near(run(start, east, crate_world, 60).position.x, -46 - params.radius, 1e-6));

    // What a triangle stops: characters only, or shots only.
    MapCollision ghost, glass;
    add_box(ghost, {-46, 0, 45}, {-44, 2, 55}, blocks_characters);
    add_box(glass, {-46, 0, 45}, {-44, 2, 55}, blocks_shots);
    World ghost_world(flat), glass_world(flat);
    ghost_world.add_map_collision(ghost);
    glass_world.add_map_collision(glass);
    CHECK(!ghost_world.raycast({-50, 1, 50}, {-40, 1, 50}));
    CHECK(run(start, east, ghost_world, 60).position.x < -46);
    CHECK(glass_world.raycast({-50, 1, 50}, {-40, 1, 50}));
    CHECK(run(start, east, glass_world, 60).position.x > -44);

    // The file round-trips; a bake without one adds nothing.
    const auto dir = std::filesystem::temp_directory_path();
    const auto path = map_collision_path(dir / "swbfo_movement_test_map");
    CHECK(path.filename() == "swbfo_movement_test_map.collision");
    save_map_collision(glass, path);
    const MapCollision loaded = load_map_collision(path);
    CHECK(loaded.triangles.size() == 12 && loaded.triangles[5].c == glass.triangles[5].c &&
          loaded.triangles[0].blocks == blocks_shots);
    World loaded_world(flat);
    CHECK(loaded_world.add_map_collision_of(dir / "swbfo_movement_test_map") == 12);
    CHECK(loaded_world.raycast({-50, 1, 50}, {-40, 1, 50}));
    std::filesystem::remove(path);
    CHECK(loaded_world.add_map_collision_of(dir / "swbfo_movement_test_map") == 0);
}

// A hole cut in the terrain (a terrain cutter): the ground there is whatever
// is below, shots pass, and the cut is read from a bake's .cuts file.
// A thin slab over the ground from x -46 to -40 (one quad facing up, no
// sides), its near edge at `near_y` and far edge at `far_y`.
MapCollision slab(double near_y, double far_y) {
    MapCollision collision;
    const Vec3 a{-46, near_y, 45}, b{-40, far_y, 45}, c{-40, far_y, 55}, d{-46, near_y, 55};
    collision.triangles.push_back({a, c, b, blocks_characters | blocks_shots});
    collision.triangles.push_back({a, d, c, blocks_characters | blocks_shots});
    return collision;
}

// Trees and rocks (FloraTrunks): a tree stops bodies and shots at its trunk,
// a rock lower than a step is walked over, a fern (no trunk) is nothing; the
// file round-trips and comes in with the bake (add_map_collision_of).
void test_flora_trunks() {
    const Heightfield flat = make_ground([](double, double) { return 0.0; });
    const MoveParams params;
    FloraTrunks trees;
    trees.cell = 96;
    trees.cells_w = trees.cells_h = 1;
    trees.models = {{"tree.glb", 0.5f, 5.0f}, {"rock.glb", 1.0f, 0.3f}, {"fern.glb", 0.0f, 1.0f}};
    const auto at = [&](double galaxies_x, double z, uint8_t model) {
        return FloraTrunks::Instance{uint16_t(std::lround(galaxies_x / trees.cell * 65535)),
                                     uint16_t(std::lround(z / trees.cell * 65535)), model, 64};
    };
    // Game x -10 (a tree), -30 (a rock), -20 (a fern), all at z 50.
    trees.instances = {at(10, 50, 0), at(30, 50, 1), at(20, 50, 2)};
    trees.offsets = {0, 3};
    const double tree_x = -trees.x_of(0, trees.instances[0]);
    const double tree_z = trees.z_of(0, trees.instances[0]);
    CHECK(near(tree_x, -10, 0.001) && near(tree_z, 50, 0.001));

    World world(flat);
    world.set_flora(std::make_shared<const FloraTrunks>(trees));
    MoveInput east;  // facing +X
    east.forward = 127;
    east.yaw = float(-std::numbers::pi / 2);
    MoveState start;
    start.position = {-35, 0, tree_z};
    // Over the rock and through the fern; then stopped by the tree, head on.
    CHECK(run(start, east, world, 30).position.x > -29);  // past the rock
    start.position = {tree_x - 4, 0, tree_z};
    // (Held into it, a body slides round a trunk soon enough: round, it
    // doesn't snag.)
    MoveState state = run(start, east, world, 30);
    CHECK(near(state.position.x, tree_x - 0.5 - params.radius, 0.01) && near(state.position.z, tree_z, 0.01));
    // At an angle, it slides round.
    MoveInput northeast = east;
    northeast.yaw = float(-std::numbers::pi / 4);
    start.position = {tree_x - 3, 0, tree_z + 2.5};
    state = run(start, northeast, world, 90);
    CHECK(state.position.x > tree_x + 1);
    CHECK(!world.overlaps_walls(state.position, params.radius, params.height, params.step_up));

    CHECK(world.overlaps_walls({tree_x + 0.6, 0, tree_z}, params.radius, params.height, params.step_up));
    CHECK(!world.overlaps_walls({tree_x + 0.9, 0, tree_z}, params.radius, params.height, params.step_up));
    CHECK(!world.overlaps_walls({-30, 0, tree_z}, params.radius, params.height, params.step_up));  // the rock
    CHECK(!world.overlaps_walls({tree_x, 5.5, tree_z}, params.radius, params.height, params.step_up));  // over it

    // Shots stop at the trunk; over it, or over the rock, they don't.
    const auto hit = world.raycast_hit({tree_x - 5, 1, tree_z}, {tree_x + 5, 1, tree_z});
    CHECK(hit && near(hit->t, 0.45, 1e-6) && near(hit->normal.x, -1, 1e-6));
    CHECK(!world.raycast({tree_x - 5, 6, tree_z}, {tree_x + 5, 6, tree_z}));
    CHECK(!world.raycast({-35, 1, tree_z}, {-25, 1, tree_z}));
    CHECK(world.raycast({-35, 0.1, tree_z}, {-25, 0.1, tree_z}));  // low, into the rock
    CHECK(!world.raycast({tree_x, 1, tree_z}, {tree_x + 5, 1, tree_z}));  // out of it
    CHECK(world.walk_blocked({tree_x - 5, 0.5, tree_z}, {tree_x + 5, 0.5, tree_z}));
    CHECK(!world.walk_blocked({tree_x - 5, 0.5, tree_z + 1}, {tree_x + 5, 0.5, tree_z + 1}));

    // Bigger trees, thicker trunks.
    FloraTrunks big = trees;
    big.instances[0].scale = 128;
    World big_world(flat);
    big_world.set_flora(std::make_shared<const FloraTrunks>(big));
    CHECK(big_world.overlaps_walls({tree_x + 1.2, 0, tree_z}, params.radius, params.height, params.step_up));

    // A rock wider than 4 m by a cell's edge still stops what's in the next
    // cell (its reach past the edge is looked for).
    FloraTrunks wide;
    wide.cell = 96;
    wide.cells_w = 2;
    wide.cells_h = 1;
    wide.models = {{"boulder.glb", 4.0f, 3.0f}};
    wide.instances = {{uint16_t(std::lround(94.0 / 96 * 65535)), uint16_t(std::lround(50.0 / 96 * 65535)), 0, 128}};
    wide.offsets = {0, 1, 1};  // in cell 0, 2 m short of cell 1; 8 m across
    World wide_world(flat);
    wide_world.set_flora(std::make_shared<const FloraTrunks>(wide));
    CHECK(wide_world.overlaps_walls({-101, 0, 50}, params.radius, params.height, params.step_up));
    CHECK(wide_world.raycast({-101, 1, 45}, {-101, 1, 55}));
    CHECK(!wide_world.overlaps_walls({-103, 0, 50}, params.radius, params.height, params.step_up));

    // The file, next to a bake.
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_flora_trunks_test";
    std::filesystem::create_directories(dir);
    const auto bake = dir / "planet";
    save_flora_trunks(flora_trunks_path(bake), trees);
    const FloraTrunks loaded = load_flora_trunks(flora_trunks_path(bake));
    CHECK(loaded.cell == trees.cell && loaded.cells_w == 1 && loaded.cells_h == 1 && loaded.offsets == trees.offsets);
    CHECK(loaded.models.size() == 3 && loaded.models[0].name == "tree.glb" && loaded.models[1].radius == 1.0f &&
          loaded.models[1].height == 0.3f);
    CHECK(loaded.instances.size() == 3 && loaded.instances[1].x == trees.instances[1].x &&
          loaded.instances[2].model == 2);
    World baked(flat);
    CHECK(baked.add_map_collision_of(bake) == 0 && baked.flora() != nullptr);
    CHECK(baked.overlaps_walls({tree_x + 0.6, 0, tree_z}, params.radius, params.height, params.step_up));
    {
        std::ofstream(flora_trunks_path(bake), std::ios::binary) << "SWTR";
    }
    bool threw = false;
    try {
        load_flora_trunks(flora_trunks_path(bake));
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
    std::filesystem::remove_all(dir);
}

void test_overhead_floors() {
    const Heightfield flat = make_ground([](double, double) { return 0.0; });
    MoveInput east;
    east.forward = 127;
    east.yaw = float(-std::numbers::pi / 2);
    MoveState start;
    start.position = {-50, 0, 50};
    // One at waist height, too high to step onto: in the way (it doesn't
    // walk under it, into a root lying on the ground).
    World waist(flat);
    waist.add_map_collision(slab(1.0, 1.0));
    const MoveState stopped = run(start, east, waist, 60);
    CHECK(stopped.position.x < -46 && stopped.position.x > -46.5 && near(stopped.position.y, 0));
    // One at head height (a canopy) is walked under.
    World canopy(flat);
    canopy.add_map_collision(slab(1.7, 1.7));
    CHECK(run(start, east, canopy, 60).position.x > -40);
    // Already under one, coming down to the waist ahead: it walks on out.
    World sloping(flat);
    sloping.add_map_collision(slab(2.0, 1.0));
    MoveState under = start;
    under.position.x = -45.5;
    CHECK(run(under, east, sloping, 60).position.x > -40);
}

void test_terrain_cuts() {
    Heightfield flat = make_ground([](double, double) { return 0.0; });
    // A box from x -46..-40, z 45..55, y -5..1: six planes facing out.
    TerrainCut box{{-43, -2, 50}, 7, {{1, 0, 0, 40}, {-1, 0, 0, -46}, {0, 0, 1, -55}, {0, 0, -1, 45},
                                      {0, 1, 0, -1}, {0, -1, 0, -5}}};
    CHECK(box.contains({-43, 0, 50}) && !box.contains({-39, 0, 50}) && !box.contains({-43, 2, 50}));
    flat.set_cuts({box});
    CHECK(flat.cut_at(-43, 50) && !flat.cut_at(-50, 50));
    // A floor under the hole, 3 m down.
    MapCollision floor;
    add_box(floor, {-46, -4, 45}, {-40, -3, 55});
    World world(flat);
    world.add_map_collision(floor);
    MoveInput east;
    east.forward = 127;
    east.yaw = float(-std::numbers::pi / 2);
    MoveState start;
    start.position = {-47, 0, 50};
    // Stepping east into it, it drops in and stands on the floor.
    MoveState state = run(run(start, east, world, 8), MoveInput{}, world, 45);
    CHECK(state.position.x > -46 && state.position.x < -40 && near(state.position.y, -3) && state.grounded);
    // Shots pass where the terrain is cut, not beside it.
    CHECK(!world.raycast({-43, 1, 50}, {-43, -1, 50}));
    CHECK(world.raycast({-50, 1, 50}, {-50, -1, 50}));
    // With nothing below, a body falls through.
    World open(flat);
    MoveState above;
    above.position = {-43, 0, 50};
    CHECK(run(above, MoveInput{}, open, 30).position.y < -3);

    // Read from the bake's .cuts file (game space).
    const auto prefix = std::filesystem::temp_directory_path() / "swbfo_movement_test_cuts";
    std::ofstream(prefix.string() + ".json") << "{\"samples\": 2, \"spacing\": 10, \"origin_x\": 0, \"origin_z\": 0}";
    const float heights[4] = {0, 0, 0, 0};
    std::ofstream(prefix.string() + ".r32", std::ios::binary).write(reinterpret_cast<const char*>(heights), sizeof heights);
    std::ofstream(prefix.string() + ".cuts") << "# cuts\n-5 0 5 3  1 0 0 3  -1 0 0 -7  0 0 1 -7  0 0 -1 3  0 1 0 -1  0 -1 0 -1\n";
    const Heightfield baked = load_bake(prefix);
    CHECK(baked.cuts().size() == 1 && baked.cut_at(-5, 5) && !baked.cut_at(-1, 1));
    for (const char* extension : {".json", ".r32", ".cuts"}) {
        std::filesystem::remove(prefix.string() + extension);
    }
}

// A bunker in a cut into a hill, its tunnel running on past the cut under
// the ground (Hoth's trench bunker into Echo Base): out of the cut into the
// tunnel is sideways under the ground, not into it, so nothing stops a body
// or a shot there. The ground over it still stops what comes down through it.
void test_tunnel_past_a_cut() {
    Heightfield hill = make_ground([](double, double) { return 5.0; });
    // The cut: x -46..-40, z 45..55, y -5..6 (the ground at 5 is in it).
    hill.set_cuts({TerrainCut{{-43, 0, 50}, 7, {{1, 0, 0, 40}, {-1, 0, 0, -46}, {0, 0, 1, -55}, {0, 0, -1, 45},
                                                 {0, 1, 0, -6}, {0, -1, 0, -5}}}});
    MapCollision floor;  // the bunker's floor and the tunnel's, on east
    add_box(floor, {-46, -1, 45}, {-25, 0, 55});
    World world(hill);
    world.add_map_collision(floor);
    MoveInput east;
    east.forward = 127;
    east.yaw = float(-std::numbers::pi / 2);
    MoveState start;
    start.position = {-43, 0, 50};
    const MoveState walked = run(start, east, world, 60);
    CHECK(walked.position.x > -36 && near(walked.position.y, 0));
    CHECK(!world.walk_blocked({-41, 1, 50}, {-38, 1, 50}));
    CHECK(!world.raycast({-43, 1, 50}, {-30, 1, 50}));
    // Back the other way it walked already (under the ground from the start).
    CHECK(!world.walk_blocked({-38, 1, 50}, {-43, 1, 50}));
    // From over the hill down into it, beside the cut: the ground.
    CHECK(world.raycast({-35, 8, 50}, {-35, 2, 50}));
}

// A cave's room deep under a hill, its mouth a hole in the terrain over its
// floor (the sand splitters' cave, a player's report 2026-12-28: "im
// getting shot through the walls of the cave when i cant see enemys"). Its
// drawn rock stops nothing, so the hill does: a shot from the room up out
// of the ground meets it, as one coming down onto the hill always did, and
// so does a sight line, either way. Out by the mouth (the hole), nothing
// stops either. A muzzle pushed a little into a ridge's crest, the open air
// behind it, still fires through as before; walking isn't changed.
void test_shots_out_of_the_ground() {
    // A hill 5 m high, a ridge 3 m higher along z 80.
    Heightfield hill = make_ground([](double, double z) { return 5 + std::max(0.0, 2 - std::abs(z - 80)) * 1.5; });
    TerrainHoles mouth;  // over the floor at x -46..-40, z 45..55
    mouth.x0 = -46;
    mouth.z0 = 45;
    mouth.cell = 0.25;
    mouth.width = 24;
    mouth.height = 40;
    mouth.cells.assign(size_t(mouth.width * mouth.height), 0);
    for (int row = 0; row < mouth.height; ++row) {
        for (int column = 0; column < mouth.width; ++column) mouth.set(column, row);
    }
    hill.set_holes(mouth);
    MapCollision floor;  // the mouth's floor and the room's, on east under the hill
    add_box(floor, {-46, -1, 45}, {-20, 0, 55});
    World world(hill);
    world.add_map_collision(floor);
    const Vec3 inside{-30, 1.5, 50};          // in the room, 3.5 m under the hill
    const Vec3 on_the_hill{-30, 6.5, 70};     // someone on the hill over it
    CHECK(world.raycast(inside, on_the_hill));
    CHECK(world.raycast(on_the_hill, inside));
    CHECK(world.raycast(inside, {-30, 9, 50}));  // straight up through the roof
    // Out by the mouth: sideways under the hill into the hole, up out of it.
    CHECK(!world.raycast(inside, {-43, 4, 50}));
    CHECK(!world.raycast(inside, {-50, 6.5, 50}));
    CHECK(!world.raycast({-50, 6.5, 50}, inside));
    // A bolt that went into the hill (half a meter under it, the hill behind
    // it) doesn't come out of it either.
    CHECK(world.raycast({-30, 4.5, 60}, {-30, 8, 66}));
    // A muzzle a quarter meter into the ridge's crest, its shooter in the
    // open south of it, fires on through it: as before.
    CHECK(!world.raycast({-30, 7, 79.5}, {-30, 7, 90}));
    // Walking from the room's floor up through the ground isn't a cast's
    // business (the ground holds a walker up or turns it away).
    CHECK(!world.walk_blocked(inside, on_the_hill));
}

// A building's room under the ground (the Mos Eisley cantina's main room,
// a meter down): the terrain's taken away over its floor (TerrainHoles), so
// a body stands on the floor, not the ground over it, and walks out up its
// steps onto the ground.
void test_terrain_holes() {
    Heightfield flat = make_ground([](double, double) { return 0.0; });
    TerrainHoles holes;
    holes.x0 = -50;
    holes.z0 = 40;
    holes.cell = 0.25;
    holes.width = 40;   // x -50..-40
    holes.height = 80;  // z 40..60
    holes.cells.assign(size_t(holes.width * holes.height), 0);
    for (int row = 0; row < holes.height; ++row) {
        for (int column = 0; column < holes.width; ++column) {
            holes.set(column, row);
        }
    }
    CHECK(holes.at(-45, 50) && !holes.at(-39.9, 50) && !holes.at(-45, 60.1));
    // Hidden (drawn away only): still there to stand on; a taken-away cell
    // stays taken away.
    TerrainHoles hidden = holes;
    hidden.cells.assign(hidden.cells.size(), 0);
    hidden.hide(0, 0);
    hidden.set(1, 0);
    hidden.hide(1, 0);
    CHECK(hidden.cells[0] == 2 && !hidden.at(-49.9, 40.1) && hidden.at(-49.6, 40.1));
    flat.set_holes(holes);
    CHECK(flat.cut_at(-45, 50) && !flat.cut_at(-35, 50));
    // The room's floor a meter down.
    MapCollision floor;
    add_box(floor, {-50, -2, 40}, {-40, -1, 60});
    World world(flat);
    world.add_map_collision(floor);
    CHECK(near(world.ground_at(-45, 50, -1, 0.5).height, -1));
    CHECK(near(world.ground_at(-35, 50, 0, 0.5).height, 0));
    MoveState start;
    start.position = {-45, 0.5, 50};
    const MoveState stood = run(start, MoveInput{}, world, 45);
    CHECK(near(stood.position.y, -1) && stood.grounded);
    // Where the hole has no floor under it (wider than the room, beside a
    // raised foyer), the ground there still holds: nobody falls into the void.
    const World bare(flat);
    CHECK(near(bare.ground_at(-45, 50, 0, 0.5).height, 0));
    CHECK(near(run(start, MoveInput{}, bare, 45).position.y, 0));

    // Saved and read back with the bake.
    const auto prefix = std::filesystem::temp_directory_path() / "swbfo_movement_test_holes";
    std::ofstream(prefix.string() + ".json") << "{\"samples\": 2, \"spacing\": 100, \"origin_x\": 0, \"origin_z\": 0}";
    const float heights[4] = {0, 0, 0, 0};
    std::ofstream(prefix.string() + ".r32", std::ios::binary).write(reinterpret_cast<const char*>(heights), sizeof heights);
    save_terrain_holes(holes, prefix.string() + ".holes");
    const Heightfield baked = load_bake(prefix);
    CHECK(baked.holes().width == 40 && baked.cut_at(-45, 50) && !baked.cut_at(-30, 50));
    for (const char* extension : {".json", ".r32", ".holes"}) {
        std::filesystem::remove(prefix.string() + extension);
    }
}

// A house's cellar 10 m down, reaching out a meter past the floor over it,
// and its hole with it (Tatooine's medium house: TK-9656 fell for good off
// a speeder by one). The strip at the terrain's level holds; ramps still go
// down into a sunken room; the cellar's edge, under solid ground, stops a
// body as a wall would; and only a body deep under the terrain with
// nothing below it has fallen out of the world (World::fallen_out).
void test_cellar_under_a_hole() {
    Heightfield flat = make_ground([](double, double) { return 0.0; });
    TerrainHoles holes;
    holes.x0 = -50;
    holes.z0 = 40;
    holes.cell = 0.25;
    holes.width = 40;   // x -50..-40
    holes.height = 80;  // z 40..60
    holes.cells.assign(size_t(holes.width * holes.height), 1);
    flat.set_holes(holes);
    MapCollision house;
    add_box(house, {-50, -1, 40}, {-41, 0, 50});      // the ground floor, a meter short of the hole's edge
    add_box(house, {-50, -11, 40}, {-40, -10, 60});   // the cellar, under the whole hole
    // A ramp down into a sunken room (z 52..58), 0 at x -41 to -4 at x -49.
    const Vec3 r0{-41, 0, 52}, r1{-49, -4, 52}, r2{-49, -4, 58}, r3{-41, 0, 58};
    house.triangles.push_back({r0, r1, r2, blocks_characters | blocks_shots});
    house.triangles.push_back({r0, r2, r3, blocks_characters | blocks_shots});
    World world(flat);
    world.add_map_collision(house);

    // The strip over the cellar alone holds at the terrain's level, and a
    // body walking along it, or falling onto it, stays there.
    CHECK(near(world.ground_at(-40.5, 45, 0, 0.5).height, 0));
    CHECK(near(world.ground_at(-40.5, 45, 5, 0.5).height, 0));
    CHECK(near(world.ground_at(-45, 45, 0, 0.5).height, 0));  // the ground floor
    MoveState start;
    start.position = {-40.5, 0, 41};
    MoveInput along;
    along.forward = 127;
    along.yaw = float(std::numbers::pi);  // facing +Z
    MoveState walked = run(start, along, world, 60);
    CHECK(walked.grounded && near(walked.position.y, 0, 0.01) && walked.position.z > 50);
    start.position = {-40.5, 6, 45};
    start.grounded = false;
    CHECK(near(run(start, MoveInput{}, world, 60).position.y, 0, 0.01));

    // Down the ramp into the sunken room, a little at a time: its floor.
    MoveState down;
    down.position = {-40.5, 0, 55};
    MoveInput west;
    west.forward = 127;
    west.yaw = float(std::numbers::pi / 2);  // facing -X
    down = run(down, west, world, 30);
    CHECK(down.grounded && down.position.x < -46 && down.position.y < -2.5 &&
          near(down.position.y, (down.position.x + 41) * 0.5, 0.05));

    // In the cellar, out toward solid ground: stopped at its edge, on its floor.
    MoveState cellar;
    cellar.position = {-44, -10, 45};
    MoveInput east;
    east.forward = 127;
    east.yaw = float(-std::numbers::pi / 2);  // facing +X
    cellar = run(cellar, east, world, 60);
    CHECK(cellar.grounded && near(cellar.position.y, -10, 0.01) && cellar.position.x < -39.5);
    CHECK(!world.fallen_out(cellar.position));

    // Fallen out of the world: deep under the terrain, nothing below.
    CHECK(world.fallen_out({-30, -15, 45}));
    CHECK(world.fallen_out({-45, -15, 45}));  // under the cellar, in its hole
    CHECK(!world.fallen_out({-30, -5, 45}));  // not yet deep enough to be sure
    CHECK(!world.fallen_out({-30, 200, 45}));  // a long drop onto the ground
    CHECK(!world.fallen_out({-45, -9, 45}));
    // Nor down a Battlefront terrain cut with nothing under it: off its map.
    Heightfield cut_ground = make_ground([](double, double) { return 0.0; });
    TerrainCut cut;
    cut.center = {-20, 0, 20};
    cut.radius = 5;
    cut.planes = {{1, 0, 0, 17}, {-1, 0, 0, -23}, {0, 0, 1, -23}, {0, 0, -1, 17}, {0, 1, 0, -1}, {0, -1, 0, -1}};
    cut_ground.set_cuts({cut});
    const World cut_world(cut_ground);
    CHECK(cut_ground.cut_at(-20, 20) && !cut_world.fallen_out({-20, -30, 20}));
    CHECK(cut_world.fallen_out({-10, -30, 20}));
}

// A lid in the terrain (TerrainHoles::lid_cell): the ground a little over a
// cave's floor carried over its drawn rock (admin report 379). It holds
// anyone who comes onto it off the terrain, walking or falling from a jump,
// and from under it, on the cave's floor, it isn't there: nobody there is
// pushed up onto it, and a body walking off a ledge in the room onto it
// falls on through to the floor. Shots go up through it, not down.
void test_terrain_lids() {
    Heightfield flat = make_ground([](double, double) { return 0.0; });
    TerrainHoles lids;
    lids.x0 = -50;
    lids.z0 = 40;
    lids.cell = 0.25;
    lids.width = 56;    // x -50..-36
    lids.height = 80;   // z 40..60
    lids.cells.assign(size_t(lids.width * lids.height), 0);
    for (int row = 0; row < lids.height; ++row) {
        for (int column = 0; column < lids.width; ++column) lids.lid(column, row);
    }
    TerrainHoles mixed = lids;  // a taken-away cell stays taken away; a hidden one becomes a lid
    mixed.cells.assign(mixed.cells.size(), 0);
    mixed.set(0, 0);
    mixed.lid(0, 0);
    mixed.hide(1, 0);
    mixed.lid(1, 0);
    CHECK(mixed.cells[0] == 1 && mixed.cells[1] == TerrainHoles::lid_cell);
    flat.set_holes(lids);
    CHECK(flat.lid_at(-45, 50) && !flat.cut_at(-45, 50) && !flat.hole_at(-45, 50) && !flat.lid_at(-30, 50));
    // The cave's floor 0.4 m under the ground (x -50..-40), and a ledge in
    // the room a meter over the ground (x -40..-36).
    MapCollision cave;
    add_box(cave, {-50, -1.4, 40}, {-40, -0.4, 60});
    add_box(cave, {-40, 0, 40}, {-36, 1, 60});
    World world(flat);
    world.add_map_collision(cave);
    CHECK(near(world.ground_at(-45, 50, 0, 0.5).height, 0));                 // from above
    CHECK(near(world.ground_at(-45, 50, -0.4, 0.5).height, 0));              // (no body's past: as the ground)
    CHECK(near(world.ground_at(-45, 50, -0.4, 0.5, false).height, -0.4));    // off the floor: not there
    CHECK(near(world.ground_at(-45, 50, 0, 0.5, false).height, -0.4));
    CHECK(!world.terrain_rise({-45, -0.4, 50}, -45.3, 50, 0.1, false));

    MoveInput west;  // facing -x
    west.forward = 127;
    west.yaw = float(std::numbers::pi / 2);
    // Walked onto from the ground beside it (z 62, no ledge there: past the
    // lids' and floors' z, onto a strip of lid alone) and across it.
    TerrainHoles strip = lids;
    strip.z0 = 60;
    strip.height = 8;
    strip.cells.assign(size_t(strip.width * strip.height), TerrainHoles::lid_cell);
    Heightfield beside = flat;
    beside.set_hole_patches({lids, strip});
    MapCollision under_strip = cave;
    add_box(under_strip, {-50, -1.4, 60}, {-36, -0.4, 62});
    World over(beside);
    over.add_map_collision(under_strip);
    MoveState walker;
    walker.position = {-30, 0, 61};
    const MoveState across = run(walker, west, over, 60);
    CHECK(across.grounded && near(across.position.y, 0, 0.01) && across.position.x < -42 && !across.on_floor);
    // A jump on it lands on it again.
    MoveInput jump;
    jump.buttons = MoveInput::jump;
    MoveState hop = simulate_move(across, jump, over, MoveParams{}, dt);
    CHECK(!hop.grounded);
    hop = run(hop, MoveInput{}, over, 60);
    CHECK(hop.grounded && near(hop.position.y, 0, 0.01));

    // From under it, on the cave's floor: stays there, pushed up by nothing,
    // walking under it too.
    MoveState inside;
    inside.position = {-45, -0.4, 50};
    inside.on_floor = true;
    const MoveState stood = run(inside, MoveInput{}, world, 45);
    CHECK(stood.grounded && near(stood.position.y, -0.4, 0.01) && stood.on_floor);
    MoveState put = inside;  // put there (a spawn): its state says nothing of what it stood on
    put.on_floor = false;
    CHECK(near(run(put, MoveInput{}, world, 45).position.y, -0.4, 0.01));
    inside.position = {-41, -0.4, 50};
    const MoveState walked = run(inside, west, world, 30);
    CHECK(walked.grounded && near(walked.position.y, -0.4, 0.01) && walked.position.x < -44);
    // Off the ledge in the room onto it: on through it to the floor.
    MoveState ledge;
    ledge.position = {-37, 1, 50};
    ledge = run(ledge, MoveInput{}, world, 5);
    CHECK(ledge.grounded && near(ledge.position.y, 1) && ledge.on_floor);
    double lowest = 1;
    for (int i = 0; i < 40; ++i) {  // (to x -46: the floor runs to -50)
        MoveInput step = west;
        step.sequence = uint32_t(i + 1);
        ledge = simulate_move(ledge, step, world, MoveParams{}, dt);
        if (ledge.position.x < -40.5) lowest = std::min(lowest, ledge.position.y);
    }
    CHECK(ledge.grounded && near(ledge.position.y, -0.4, 0.01) && lowest < -0.3);

    // Shots: down into it from over it, the ground; up out of it, nothing.
    CHECK(world.raycast({-45, 5, 50}, {-45, -0.2, 50}));
    CHECK(!world.raycast({-45, -0.2, 50}, {-45, 5, 50}));
    CHECK(!world.raycast({-41, -0.2, 50}, {-48, -0.2, 50}));  // across under it, in the room
}

// Bug report 175: a rocket jump in a sunken room could carry a body over
// its walls and on past its floor's edge, still deep under the street,
// where its building's hole reached on with nothing under it: it fell into
// the void under the terrain for good. That's the earth there, as under solid
// ground: the body stops at the floor's edge and comes down on the floor.
void test_hole_past_a_floor() {
    Heightfield flat = make_ground([](double, double) { return 0.0; });
    TerrainHoles holes;
    holes.x0 = -50;
    holes.z0 = 40;
    holes.cell = 0.25;
    holes.width = 40;   // x -50..-40
    holes.height = 80;  // z 40..60
    holes.cells.assign(size_t(holes.width * holes.height), 1);
    flat.set_holes(holes);
    MapCollision room;
    add_box(room, {-50, -5, 40}, {-45, -4, 60});  // its floor, 4 m down, under half the hole
    World world(flat);
    world.add_map_collision(room);
    const World::Ground past = world.ground_at(-42, 50, -3.5, 0.5);
    CHECK(past.height <= World::void_height && world.under_ground(-42, 50, past));
    // Thrown east, half a metre over the floor, toward its edge.
    MoveState thrown;
    thrown.position = {-46.5, -3.5, 50};
    thrown.velocity = {8, 0, 0};
    thrown.grounded = false;
    thrown = run(thrown, MoveInput{}, world, 60);
    CHECK(thrown.grounded && near(thrown.position.y, -4, 0.01));
    CHECK(thrown.position.x <= -45 + 1e-6 && thrown.position.x > -46.5);
    CHECK(!world.fallen_out(thrown.position));
    // At the street's level the hole still holds as before (the strip over a
    // cellar). (A Battlefront cut with nothing under it still opens:
    // test_cellar_under_a_hole's fallen_out checks.)
    CHECK(near(world.ground_at(-42, 50, 0, 0.5).height, 0));
    CHECK(!world.under_ground(-42, 50, world.ground_at(-42, 50, 0, 0.5)));
}

// Bug report 75: thrown by a grenade, a body goes no further through a thin
// wall than it would walking (Tantive IV's hull is a skin, one face thick).
// A throw on top of a sprint carried it further in a tick than its radius,
// its middle past the face, and the face pushed it on out the other side.
void test_thrown_into_a_thin_wall() {
    const Heightfield flat = make_ground([](double, double) { return 0.0; });
    // One face across z = 50, x -100..0, y 0..5, facing -z (toward the body).
    MapCollision skin;
    skin.triangles.push_back({{-100, 0, 50}, {0, 5, 50}, {0, 0, 50}, blocks_characters | blocks_shots});
    skin.triangles.push_back({{-100, 0, 50}, {-100, 5, 50}, {0, 5, 50}, blocks_characters | blocks_shots});
    World world(flat);
    world.add_map_collision(skin);
    CHECK(world.walk_blocked({-50, 1, 49}, {-50, 1, 51}));  // (it faces the body)
    const MoveParams params;
    for (const Vec3 throw_velocity : {Vec3{0, 3.5, 25}, Vec3{0, 3.5, 12}, Vec3{9, 3, 20}, Vec3{-4, 1, 40}}) {
        MoveState state;
        state.position = {-50, 0, 49.5};
        state.velocity = throw_velocity;
        state.grounded = false;
        double furthest = state.position.z;
        for (int i = 0; i < 45; ++i) {
            state = simulate_move(state, MoveInput{}, world, params, dt);
            furthest = std::max(furthest, state.position.z);
        }
        CHECK(furthest <= 50 - params.radius + 1e-6);
        CHECK(state.grounded && near(state.position.y, 0));
    }
    // Any long move does: 4 m in one go stops a radius short of the face,
    // and slides along it; one that stays clear goes all the way.
    Vec3 velocity{0, 0, 120};
    const Vec3 moved = world.resolve_walls({-50, 0, 49}, {-50, 0, 53}, 0.3, 1.8, 0.5, velocity);
    CHECK(near(moved.z, 49.7, 1e-6) && near(velocity.z, 0));
    velocity = {60, 0, 60};
    const Vec3 slid = world.resolve_walls({-50, 0, 49}, {-48, 0, 51}, 0.3, 1.8, 0.5, velocity);
    CHECK(near(slid.z, 49.7, 1e-6) && slid.x > -48.1 && near(velocity.z, 0) && near(velocity.x, 60));
    velocity = {0, 0, -120};
    const Vec3 away = world.resolve_walls({-50, 0, 49}, {-50, 0, 45}, 0.3, 1.8, 0.5, velocity);
    CHECK(near(away.z, 45, 1e-9));
}

// A body standing over a seam in a floor narrower than itself (one in
// Mygeeto's, under a spawn point) stands on the floor both sides of it;
// over a wider gap, or just past a ledge's edge, it falls.
void test_seams() {
    const Heightfield deep = make_ground([](double, double) { return -50.0; });
    const auto stand = [&](double gap, Vec3 at) {
        MapCollision deck;
        add_box(deck, {-60, 9.7, 40}, {-43 - gap / 2, 10, 60});
        add_box(deck, {-43 + gap / 2, 9.7, 40}, {-30, 10, 60});
        World world(deep);
        world.add_map_collision(deck);
        MoveState state;
        state.position = at;
        state.grounded = true;
        return run(state, MoveInput{}, world, 30);
    };
    const MoveState seam = stand(0.3, {-43, 10, 50});
    const MoveState gap = stand(1, {-43, 10, 50});
    const MoveState ledge = stand(0.3, {-29.9, 10, 50});
    std::printf("over a seam: y %.2f; a gap: y %.2f; past a ledge: y %.2f\n", seam.position.y, gap.position.y,
                ledge.position.y);
    CHECK(near(seam.position.y, 10, 0.01) && seam.grounded);
    CHECK(gap.position.y < 9 && ledge.position.y < 9);
    // Where the support is: under a seam's middle, the floor beside it.
    MapCollision deck;
    add_box(deck, {-60, 9.7, 40}, {-43.15, 10, 60});
    add_box(deck, {-42.85, 9.7, 40}, {-30, 10, 60});
    World world(deep);
    world.add_map_collision(deck);
    CHECK(world.ground_at(-43, 50, 10, 0.5).height < 0 && near(world.support_at(-43, 50, 10, 0.5).height, 10));
    // A seam where a ramp's foot meets a walkway more than a step over the
    // feet (Utapau's): on the lower side; but not on a side that is itself
    // more than a step up.
    MapCollision walkway;
    add_box(walkway, {-60, 9.7, 40}, {-43.15, 10, 60});
    add_box(walkway, {-42.85, 10.3, 40}, {-30, 10.6, 60});
    World step(deep);
    step.add_map_collision(walkway);
    CHECK(near(step.support_at(-43, 50, 10, 0.5).height, 10));
    CHECK(step.support_at(-43, 50, 9.4, 0.5).height < 0);
}

// Water (a planet's lakes: swgtool's <prefix>.water): a lake at 3 m over a
// bed sloping from 4 m (dry) down to -6 m. Shallow water is waded (the bed
// holds you up); deeper, you swim with your feet swim_depth under the
// surface, slower, without sprinting, jumping or crouching. A second table
// inside it, higher (a pond), wins where they overlap.
void test_water() {
    // Galaxies x 0..100 (game x 0..-100): the bed falls 0.1 m per meter.
    Heightfield lake = make_ground([](double gx, double) { return 4.0 - gx * 0.1; });
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "swbfo_movement_test.water";
    {
        std::ofstream out(path);
        out << "# test\n";
        out << "lake 3 4 0 0 -100 0 -100 100 0 100\n";
        out << "pond 5 3 -90 10 -95 10 -95 15\n";
    }
    lake.set_water(load_water_tables(path));
    std::filesystem::remove(path);
    CHECK(lake.water().size() == 2 && lake.water()[0].name == "lake" && lake.water()[1].outline.size() == 3);
    CHECK(!lake.water_at(-5, 50));                         // ground at 3.5: dry
    CHECK(lake.water_at(-20, 50) && near(*lake.water_at(-20, 50), 3));  // ground at 2: wading
    CHECK(near(*lake.water_at(-94, 11), 5));                 // in the pond too: its higher surface
    const World world(lake);
    CHECK(!world.swim_floor_at(-20, 50));                    // 1 m deep: waded
    const std::optional<double> swim = world.swim_floor_at(-60, 50);  // ground -2: 5 m deep
    CHECK(swim && near(*swim, 3 - World::swim_depth));
    const World::Ground g = world.ground_at(-60, 50, -2, 0.5);  // on the bed: floats up
    CHECK(g.water && near(g.height, 3 - World::swim_depth));
    CHECK(!world.ground_at(-20, 50, 2, 0.5).water && near(world.ground_at(-20, 50, 2, 0.5).height, 2));
    // Swimming is exactly where the water's drawn (its surface over the
    // ground, as the client draws both) at least swim_depth deep: across the
    // shore, each 0.25 m, the swimmer's feet swim_depth under that surface.
    int swum_points = 0;
    for (double x = 0; x >= -100; x -= 0.25) {
        const std::optional<double> surface = lake.water_at(x, 50);
        const std::optional<double> feet = world.swim_floor_at(x, 50);
        CHECK(feet.has_value() == (surface && *surface - lake.height_at(x, 50) > World::swim_depth));
        if (feet) {
            ++swum_points;
            CHECK(near(*surface - *feet, World::swim_depth, 1e-9));
        }
    }
    CHECK(swum_points > 100);
    // A camera keeps over the water's surface, deep or shallow, which is drawn
    // from above only: at a swimmer's chest (1.15 m over its feet, a camera's
    // height over the ground it was kept from) it was under the surface, and
    // saw swimmers lying on a dry lake bed.
    CHECK(near(world.view_floor_at(-5, 50, 10), 3.5));       // dry: the ground
    CHECK(near(world.view_floor_at(-20, 50, 10), 3));        // wading: the surface, not the bed
    CHECK(near(world.view_floor_at(-60, 50, 10), 3));        // deep: the surface, not the swim floor
    CHECK(*swim + 1.15 < world.view_floor_at(-60, 50, *swim + 1.6));
    CHECK(near(world.view_floor_at(-94, 11, 10), 5));        // the pond's higher surface
    CHECK(world.view_floor_at(-60, 50, -10) < 0);            // a cave deep under the bed: not the lake's

    // Walking in from the shore (facing game -x: yaw +90 degrees), sprinting:
    // in deep water it swims at the swim floor, at swim speed, not sprinting.
    const MoveParams params;
    MoveState start;
    start.position = {-5, lake.height_at(-5, 50), 50};
    MoveInput in;
    in.forward = 127;
    in.yaw = float(std::numbers::pi / 2);
    in.buttons = MoveInput::sprint;
    const MoveState swum = run(start, in, world, 300);  // 10 s
    CHECK(swum.position.x < -45);
    CHECK(near(swum.position.y, 3 - World::swim_depth, 1e-6) && swum.grounded && !swum.sprinting);
    CHECK(near(-swum.velocity.x, params.run_speed * params.swim_factor, 1e-6));
    // No jumping or crouching while swimming.
    MoveInput jump;
    jump.buttons = MoveInput::jump | MoveInput::crouch;
    const MoveState after = run(swum, jump, world, 5);
    CHECK(after.grounded && near(after.position.y, swum.position.y, 1e-6) && !after.crouched);
    // Back to the shore: out of the water, walking at run speed.
    MoveInput back;
    back.forward = 127;
    back.yaw = float(-std::numbers::pi / 2);
    MoveState ashore = swum;
    for (int i = 0; i < 600 && ashore.position.x < -15; ++i) {
        ashore = run(ashore, back, world, 1);
    }
    CHECK(ashore.position.x >= -15 && !world.swim_floor_at(ashore.position.x, ashore.position.z));
    CHECK(near(ashore.velocity.x, params.run_speed, 1e-6) && near(ashore.position.y, lake.height_at(ashore.position.x, 50), 1e-6));
}

void test_determinism() {
    const Heightfield hills = make_ground([](double gx, double gz) { return 3 * std::sin(gx * 0.2) * std::cos(gz * 0.15); });
    MoveState a, b;
    a.position = b.position = {-50, hills.height_at(-50, 50), 50};
    for (uint32_t i = 1; i <= 300; ++i) {
        MoveInput input;
        input.sequence = i;
        input.forward = int8_t(i * 37 % 255 - 127);
        input.right = int8_t(i * 91 % 255 - 127);
        input.yaw = float(i * 0.05);
        input.buttons = uint8_t(i % 23 == 0 ? MoveInput::jump : 0);
        a = simulate_move(a, input, World(hills), MoveParams{}, dt);
        b = simulate_move(b, input, World(hills), MoveParams{}, dt);
    }
    CHECK(a == b);
}

} // namespace

// Admin report 282, the Darklighter cave's wedge, built small: a cave's
// floor under the ground (the terrain 10 m over it), its edge's panel for
// bodies only facing out over a strip of drawn rock that rises from the
// edge at 48 degrees (walkable to World), and nothing past the rock but the
// earth. Walked up from the floor, past the panel from behind, a body stops
// on the rock, which the panel walls off from the floor: walk_reach finds it
// stuck, and unstuck_spot finds the nearest spot on the floor that walks on.
void test_wedged_and_unstuck() {
    const Heightfield over = make_ground([](double, double) { return 10.0; });
    MapCollision cave;
    add_box(cave, {-50, -1, 40}, {-40, 0, 50});  // the floor, x -50..-40, z 40..50
    const uint8_t bodies = blocks_characters | blocks_vehicles;
    const Vec3 p{-47, 0, 50}, q{-43, 0, 50}, r{-43, 3, 50}, t{-47, 3, 50};  // the panel, facing +z (out)
    cave.triangles.push_back({p, q, r, bodies});
    cave.triangles.push_back({p, r, t, bodies});
    const Vec3 a{-46, 0, 50}, b{-44, 0, 50}, c{-44, 1, 50.9}, d{-46, 1, 50.9};  // the rock, facing up and in
    cave.triangles.push_back({a, c, b});
    cave.triangles.push_back({a, d, c});
    World world(over);
    world.add_map_collision(cave);
    const MoveParams params;
    MoveState start;
    start.position = {-45, 0, 46};
    CHECK(walk_reach(world, params, start, 1.5) > 4);  // on the floor: free
    MoveInput north;  // facing +z
    north.forward = 127;
    north.yaw = float(std::numbers::pi);
    const MoveState wedged = run(start, north, world, 90);
    CHECK(wedged.position.z > 50 && wedged.grounded);  // up on the rock, past the edge
    CHECK(walk_reach(world, params, wedged, 1.5) < 1.5);  // and no way back (along the rock only)
    const std::optional<Vec3> out = unstuck_spot(world, params, wedged.position);
    CHECK(out.has_value());
    if (out) {
        CHECK(out->z < 50 && near(out->y, 0) && std::hypot(out->x - wedged.position.x, out->z - wedged.position.z) < 3);
        MoveState there;
        there.position = *out;
        CHECK(walk_reach(world, params, there, 1.5) >= 4);
    }
    // Nowhere that walks on (a 2 m ledge under the ground, the earth all
    // round it): none, rather than a spot as shut in as the last.
    MapCollision ledge;
    add_box(ledge, {-46, -1, 46}, {-44, 0, 48});
    World shut(over);
    shut.add_map_collision(ledge);
    CHECK(!unstuck_spot(shut, params, Vec3{-45, 0, 47}).has_value());
}

// A player's report, 2026-12-29, report 354: cloned 1.5 m off the middle of
// Talus's Imperial Outpost's cloning facility, a player stood inside the wall
// between two of its rooms and was stuck. Built small: a room (x -14..-8.7,
// z 45..55) whose east wall stands where the old spread (1.5 m steps east of
// the stop) put the second clone. set_down_spot sets each of twelve down in
// the stop's room, out of every wall, on its floor; one whose stop is in the
// wall itself is moved out of it.
void test_set_down_spot() {
    const Heightfield flat = make_ground([](double, double) { return 0.0; });
    MapCollision shed;
    const uint8_t all = blocks_characters | blocks_shots | blocks_vehicles;
    add_box(shed, {-14.4, 0, 44.6}, {-14.0, 3, 55.4}, all);  // west
    add_box(shed, {-8.7, 0, 44.6}, {-8.3, 3, 55.4}, all);    // east, the wall between two rooms
    add_box(shed, {-14.4, 0, 44.6}, {-8.3, 3, 45.0}, all);   // south
    add_box(shed, {-14.4, 0, 55.0}, {-8.3, 3, 55.4}, all);   // north
    World world(flat);
    world.add_map_collision(shed);
    const MoveParams params;
    const Vec3 stop{-10, 0, 50};
    CHECK(world.overlaps_walls(stop + Vec3{1.5, 0, 0}, params.radius, params.height, params.step_up));  // (the old second spot)
    for (uint32_t slot = 0; slot < 12; ++slot) {
        const Vec3 at = set_down_spot(world, params, stop, slot);
        CHECK(!world.overlaps_walls(at, params.radius, params.height, params.step_up));
        CHECK(at.x > -14.0 && at.x < -8.7 && at.z > 45.0 && at.z < 55.0);  // in its room
        CHECK(near(at.y, 0));
    }
    CHECK(set_down_spot(world, params, stop, 1).x != set_down_spot(world, params, stop, 2).x ||
          set_down_spot(world, params, stop, 1).z != set_down_spot(world, params, stop, 2).z);  // spread out
    // A stop in the wall itself: the nearest spot out of it that walks on.
    const Vec3 out = set_down_spot(world, params, Vec3{-8.5, 0, 50}, 0);
    CHECK(!world.overlaps_walls(out, params.radius, params.height, params.step_up));
    CHECK(std::hypot(out.x + 8.5, out.z - 50) < 8);
}

// A player's report, 2026-12-29, report 353: on the roof of Talus's Imperial
// Outpost's guard houses, a player jumped onto the counter under the
// lookout's window and could hardly get down: what was left of the roof
// floor's edge walls there, a strip 1.5 to 2 m over the roof, stood at his
// chest (building_patch opens those edges, swgtool export-city 25). On each
// of the six, five spots along each of the counter's three stretches: a body
// standing on the counter walks back down onto the roof (before: none of the
// 90 did), and one jumping at it from the roof lands on it. Skipped without
// Talus's exported town.
void test_guard_house_counters_if_present() {
    const std::string bake = "game/imported_assets/terrain/talus";
    if (!std::filesystem::exists(bake + ".r32") || !std::filesystem::exists(bake + ".objects.json")) {
        std::printf("guard house counters: no Talus terrain here, skipped\n");
        return;
    }
    std::ifstream file(bake + ".objects.json", std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    const Json objects = JsonReader(text).read();
    struct House {
        Vec3 at;
        double basis[9];
    };
    std::vector<House> houses;
    if (const Json* list = objects.get("objects")) {
        for (const Json& o : list->items) {
            const Json* model = o.get("model");
            const Json* position = o.get("position");
            const Json* basis = o.get("basis");
            if (model == nullptr || model->text.find("mun_all_military_base_guard_house_impl_s01") == std::string::npos ||
                o.get("building") == nullptr || position == nullptr || position->items.size() != 3 ||
                basis == nullptr || basis->items.size() != 9) {
                continue;
            }
            House h{{position->items[0].number, position->items[1].number, position->items[2].number}, {}};
            for (size_t k = 0; k < 9; ++k) h.basis[k] = basis->items[k].number;
            houses.push_back(h);
        }
    }
    CHECK(houses.size() == 6);
    const auto world = load_world(bake);
    // The roof floor's edges along the counter (Galaxies building space, y
    // 7.01) and the way out of the floor from each.
    struct Stretch {
        double ax, az, bx, bz, nx, nz;
    };
    const Stretch counter[3] = {{-5.89, -6.5, -5.89, 3.97, -1, 0},
                                {-5.89, 3.97, -3.95, 5.91, -0.7071, 0.7071},
                                {-3.95, 5.91, 6.5, 5.91, 0, 1}};
    int stuck = 0, landed = 0, spots = 0;
    for (const House& h : houses) {
        const auto game = [&](double x, double y, double z) {  // (building space mirrored into game space)
            return Vec3{h.at.x - h.basis[0] * x + h.basis[1] * y + h.basis[2] * z,
                        h.at.y - h.basis[3] * x + h.basis[4] * y + h.basis[5] * z,
                        h.at.z - h.basis[6] * x + h.basis[7] * y + h.basis[8] * z};
        };
        const double roof = h.at.y + 7.01;
        for (const Stretch& e : counter) {
            for (double t = 0.1; t < 0.95; t += 0.2) {
                ++spots;
                const double x = e.ax + (e.bx - e.ax) * t, z = e.az + (e.bz - e.az) * t;
                const Vec3 on = game(x + e.nx * 0.33, 8.3, z + e.nz * 0.33);  // the counter's middle
                const Vec3 in = game(x - e.nx * 2.0, 7.01, z - e.nz * 2.0);
                MoveState s;
                s.position = on;
                s = run(s, MoveInput{}, *world, 30);
                CHECK(s.position.y > roof + 0.7);  // standing on it
                MoveInput walk;
                walk.forward = 127;
                walk.yaw = float(std::atan2(-(in.x - on.x), -(in.z - on.z)));
                const MoveState off = run(s, walk, *world, 60);
                if (std::abs(off.position.y - roof) > 0.25 ||
                    std::hypot(off.position.x - on.x, off.position.z - on.z) < 1.0) {
                    ++stuck;
                }
                // Jumped onto from the roof 1.2 m in.
                MoveState j;
                j.position = game(x - e.nx * 1.2, 7.01, z - e.nz * 1.2);
                j = run(j, MoveInput{}, *world, 10);
                MoveInput jump;
                jump.forward = 127;
                jump.yaw = float(std::atan2(in.x - on.x, in.z - on.z));
                jump.buttons = MoveInput::jump;
                j = run(j, jump, *world, 8);
                jump.buttons = 0;
                j = run(j, jump, *world, 40);
                if (j.position.y > roof + 0.7) ++landed;
            }
        }
    }
    std::printf("guard house counters: %d of %d spots stuck on a counter, %d jumped onto\n", stuck, spots, landed);
    CHECK(stuck == 0);
    CHECK(landed == spots);
}

int main() {
    test_crouch_and_roll();
    test_heightfield();
    test_running();
    test_slopes_and_jumps();
    test_fast_into_a_rise();
    test_buildings();
    test_map_collision();
    test_flora_trunks();
    test_overhead_floors();
    test_terrain_cuts();
    test_tunnel_past_a_cut();
    test_shots_out_of_the_ground();
    test_terrain_holes();
    test_cellar_under_a_hole();
    test_terrain_lids();
    test_hole_past_a_floor();
    test_thrown_into_a_thin_wall();
    test_seams();
    test_water();
    test_determinism();
    test_wedged_and_unstuck();
    test_set_down_spot();
    test_guard_house_counters_if_present();
    return swbfo::test::finish("movement_test");
}
