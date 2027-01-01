// Stage 6 vehicles: a hover vehicle's and a walker's handling, a vehicle
// file, and a match's vehicles: given at a spawn to its post's holder, got
// into and driven (predicted by its driver), shot until it blows up with
// its driver, and given again after its spawn time.

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <numbers>

#include "swbfo/core/bot.h"
#include "swbfo/core/city_battle.h"
#include "swbfo/core/city_ships.h"
#include "swbfo/core/client.h"
#include "swbfo/core/combat.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/items.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/server.h"
#include "swbfo/core/ships.h"
#include "swbfo/core/vehicle.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using swbfo::test::near;

void add_box(MapCollision& out, Vec3 lo, Vec3 hi);  // (below)

namespace {

constexpr double dt = 1.0 / 30;

VehicleClass bike() {
    VehicleClass v;
    v.name = "test_bike";
    v.label = "Bike";
    v.max_health = 100;
    v.forward_speed = 28;
    v.reverse_speed = 6;
    v.strafe_speed = 3;
    v.boost_speed = 40;
    v.acceleration = 30;
    v.boost_acceleration = 100;
    v.deceleration = 60;
    v.traction = 35;
    v.turn_rate = 1.4;
    v.altitude = 0.85;
    v.gravity_scale = 4;
    v.bounds_min = {-0.5, 0, -1.5};
    v.bounds_max = {0.5, 1.2, 1.5};
    WeaponDef gun;
    gun.name = "bike_gun";
    gun.rounds_per_clip = 0;
    gun.heat_per_shot = 0.1;
    gun.heat_recover_rate = 0.5;
    gun.shot_delay = 0.15;
    gun.damage = 150;
    gun.vehicle_factor = 0.1;
    v.loadout.weapons = {gun, std::nullopt, std::nullopt};
    return v;
}

void test_hover() {
    Heightfield flat{101, 1.0, -50, -50, std::vector<float>(101 * 101, 2.0f)};
    World world(flat);
    const VehicleClass v = bike();
    MoveState state;
    state.position = {0, 2.85, 0};
    state.vehicle = 0;
    MoveInput input;
    input.forward = 127;
    for (int i = 0; i < 60; ++i) {
        simulate_vehicle(state, input, world, v, dt);
    }
    // Two seconds at 30 m/s^2: at its forward speed, along -z, over the ground at its altitude.
    CHECK(near(state.velocity.length(), 28, 1e-6) && state.velocity.z < 0);
    CHECK(near(state.position.y, 2.85, 1e-9) && state.grounded);
    // Boosting: faster, draining energy.
    input.buttons = MoveInput::sprint;
    for (int i = 0; i < 15; ++i) {
        simulate_vehicle(state, input, world, v, dt);
    }
    CHECK(state.velocity.length() > 35 && state.energy < 100);
    // Turning toward the look, at its turn rate (1.4 rad/s).
    input.buttons = 0;
    input.yaw = float(std::numbers::pi / 2);
    const float before = state.yaw;
    simulate_vehicle(state, input, world, v, 0.5);
    CHECK(near(state.yaw - before, 0.7, 1e-5));
    // Nothing pressed: it slows to a stop (Deceleration 60).
    input = MoveInput{};
    input.yaw = state.yaw;
    for (int i = 0; i < 30; ++i) {
        simulate_vehicle(state, input, world, v, dt);
    }
    CHECK(state.velocity.length() < 1e-9);

    // Its guns aim within their limits round its heading.
    MoveInput aim;
    aim.yaw = state.yaw + 1.0f;
    aim.pitch = 0.5f;
    const auto [yaw, pitch] = vehicle_aim(state, aim, v);
    CHECK(near(yaw, state.yaw + v.yaw_max, 1e-6) && near(pitch, v.pitch_max, 1e-6));
    // Its box: a bolt across its middle hits; one over it doesn't.
    CHECK(segment_hits_vehicle(state.position + Vec3{-5, 0.5, 0}, state.position + Vec3{5, 0.5, 0}, state.position,
                               state.yaw, v)
              .has_value());
    CHECK(!segment_hits_vehicle(state.position + Vec3{-5, 3, 0}, state.position + Vec3{5, 3, 0}, state.position,
                                state.yaw, v)
               .has_value());
    CHECK(near(distance_to_vehicle(state.position + Vec3{0, 4.2, 0}, state.position, state.yaw, v), 3, 1e-6));

    // Driven through simulate_character: its guns fire from it.
    MoveState driven = state;
    reset_loadout(driven, v.loadout, CharacterStats{});
    MoveInput fire;
    fire.sequence = 1;
    fire.yaw = driven.yaw;
    fire.buttons = MoveInput::fire;
    const std::vector<VehicleClass> classes{v};
    const auto shot = simulate_character(driven, fire, true, world, Loadout{}, CharacterStats{}, dt, classes);
    CHECK(shot.has_value() && (shot->origin - vehicle_muzzle(driven, v)).length() < 1e-9);
}

// Bug report 30: a mount boosting (40 m/s, 1.3 m a tick) at a rise too steep
// to climb (76 degrees: its step past the foot 2.7 m up, past what ground_at
// climbs back onto) stops at its foot, never under the terrain and through it.
void test_hover_into_a_rise() {
    std::vector<float> heights;
    for (int row = 0; row < 101; ++row) {
        const double z = -50 + row;
        const double h = z > -20 ? 2.0 : 2.0 + 4 * (-20 - z);
        for (int column = 0; column < 101; ++column) heights.push_back(float(h));
    }
    const Heightfield ground{101, 1.0, -50, -50, std::move(heights)};
    World world(ground);
    const VehicleClass v = bike();
    MoveState state;
    state.position = {0, 2.85, -10};
    state.velocity = {0, 0, -40};
    state.grounded = true;
    state.vehicle = 0;
    MoveInput input;
    input.forward = 127;
    input.buttons = MoveInput::sprint;
    bool under = false;
    for (int i = 0; i < 45; ++i) {
        simulate_vehicle(state, input, world, v, dt);
        under = under || state.position.y < ground.height_at(state.position.x, state.position.z) - 0.01;
    }
    CHECK(!under && state.position.z > -21.5 && state.position.y < 6);
}

// A house's cellar 10 m down, reaching a meter past the floor over it, and
// its hole with it (Tatooine's medium house, at Mos Taike: a city battle's
// bot, TK-9656, rode a speeder bike by one and fell for good). Riding along
// the house's side, over that strip, the bike keeps to the terrain's level;
// down in the cellar, driving out under solid ground, it stops at its edge.
void test_hover_by_a_cellar() {
    Heightfield ground{101, 1.0, -50, -50, std::vector<float>(101 * 101, 0.0f)};
    TerrainHoles holes;
    holes.x0 = -10;
    holes.z0 = -10;
    holes.cell = 0.25;
    holes.width = 40;   // x -10..0
    holes.height = 80;  // z -10..10
    holes.cells.assign(size_t(holes.width * holes.height), 1);
    ground.set_holes(holes);
    MapCollision house;
    const auto slab = [&](Vec3 low, Vec3 high) {  // a box's top: a floor
        house.triangles.push_back({{low.x, high.y, low.z}, {low.x, high.y, high.z}, {high.x, high.y, high.z}});
        house.triangles.push_back({{low.x, high.y, low.z}, {high.x, high.y, high.z}, {high.x, high.y, low.z}});
    };
    slab({-10, -1, -10}, {-1, 0, 10});    // the ground floor, a meter short of the hole's edge
    slab({-10, -11, -10}, {0, -10, 10});  // the cellar
    World world(ground);
    world.add_map_collision(house);
    CHECK(world.ground_at(-5, 0, 0, 0.5).height > -0.01);  // (floors, facing up)
    const VehicleClass v = bike();
    MoveInput input;
    input.forward = 127;
    input.buttons = MoveInput::sprint;
    MoveState state;
    state.position = {-0.5, 0.85, 15};
    state.velocity = {0, 0, -40};
    state.grounded = true;
    state.vehicle = 0;
    double lowest = 1e9;
    for (int i = 0; i < 30; ++i) {
        simulate_vehicle(state, input, world, v, dt);
        lowest = std::min(lowest, state.position.y - v.altitude);
    }
    CHECK(lowest > -0.01 && state.position.z < -10);
    // In the cellar, driven out toward solid ground: stopped at its edge.
    state = MoveState{};
    state.position = {-6, -10 + 0.85, 0};
    state.yaw = float(-std::numbers::pi / 2);  // facing +X
    state.grounded = true;
    state.vehicle = 0;
    input.yaw = state.yaw;
    for (int i = 0; i < 60; ++i) simulate_vehicle(state, input, world, v, dt);
    CHECK(state.grounded && near(state.position.y, -10 + 0.85, 0.01) && state.position.x < 0.5);
    CHECK(!world.fallen_out(state.position));
}

void test_walker() {
    Heightfield flat{101, 1.0, -50, -50, std::vector<float>(101 * 101, 0.0f)};
    World world(flat);
    VehicleClass v;
    v.kind = VehicleKind::walker;
    v.forward_speed = 5;
    v.reverse_speed = v.strafe_speed = 3.5;
    v.turn_rate = 1.5;
    v.acceleration = v.deceleration = v.traction = 10;
    v.bounds_min = {-2, 0, -2};
    v.bounds_max = {2, 9, 2};
    MoveState state;
    MoveInput input;
    input.forward = 127;
    for (int i = 0; i < 60; ++i) {
        simulate_vehicle(state, input, world, v, dt);
    }
    CHECK(near(state.velocity.length(), 5, 1e-6) && near(state.position.y, 0, 1e-9) && state.grounded);
}

void test_vehicle_file() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_vehicle_test";
    std::filesystem::create_directories(dir / "test_bike");
    std::ofstream(dir / "test_bike" / "test_bike.ini") << R"([vehicle]
Name = test_bike
Kind = hover
Label = Speederbike
MaxHealth = 80.0
ForwardSpeed = 28.0
SetAltitude = .85
TurnRate = 1.4
YawLimits = -15.0 15.0
PitchLimits = -5.0 5.0
EyePointOffset = 0.0 1.0 0.0
TrackCenter = 0 2.5 -6
Model = test_bike.gltf
Bounds = -0.5 -0.2 -1.6 0.5 1.1 1.7

[weapon]
Name = test_bike_cannon
Projectile = bolt
RoundsPerClip = 0
HeatPerShot = 0.15
FirePoints = hp_fire_l1 hp_fire_r1
MaxDamage = 150
PersonScale = 1
VehicleScale = 0.1
BuildingScale = 0.5

[wheel]
Node = wheel_left
Materials = hoop_tex hoop_tex2
VelocToU = 0.4
VelocToV = 0
OmegaToU = -1.1
OmegaToV = 0

[wheel]
Node = treads
VelocToV = -0.8333333
)";
    const VehicleClass v = load_vehicle_class(dir / "test_bike" / "test_bike.ini");
    // Bug report 194: its wheels and treads, whose textures scroll as it goes
    // (drawing only); unset rates are 0, and a file without any has none.
    CHECK(v.wheels.size() == 2);
    if (v.wheels.size() == 2) {
        CHECK(v.wheels[0].node == "wheel_left" &&
              v.wheels[0].materials == (std::vector<std::string>{"hoop_tex", "hoop_tex2"}));
        CHECK(near(v.wheels[0].veloc_to_u, 0.4) && near(v.wheels[0].omega_to_u, -1.1) && v.wheels[0].veloc_to_v == 0);
        CHECK(v.wheels[1].node == "treads" && v.wheels[1].materials.empty() && near(v.wheels[1].veloc_to_v, -0.8333333) &&
              v.wheels[1].veloc_to_u == 0 && v.wheels[1].omega_to_v == 0);
    }
    CHECK(v.label == "Speederbike" && v.max_health == 80 && near(v.altitude, 0.85));
    // No StepUp: from its altitude; not drawn tilted to the ground.
    CHECK(near(v.step_up, 1.25) && !v.follow_ground);
    CHECK(near(v.yaw_max, 15 * std::numbers::pi / 180) && near(v.bounds_min.z, -1.6) && near(v.bounds_min.y, -0.2));
    CHECK(v.model == dir / "test_bike" / "test_bike.gltf");
    CHECK(v.loadout.weapons[0] && v.loadout.weapons[0]->name == "test_bike_cannon");
    // Bug report 265: where its gun's shots leave the model, by turns (drawn only).
    CHECK(v.fire_points[0] == (std::vector<std::string>{"hp_fire_l1", "hp_fire_r1"}) && v.fire_points[1].empty());
    CHECK(v.loadout.weapons[0] && near(v.loadout.weapons[0]->vehicle_factor, 0.1));
    CHECK(v.loadout.weapons[0] && near(v.loadout.weapons[0]->building_factor, 0.5) &&
          near(v.loadout.weapons[0]->explosion_building_factor, 1));  // (none named: full)

    // A walker: its pace, its run on energy (an AT-ST's BoostSpeed), its
    // steps' own pace and its camera's distance.
    std::filesystem::create_directories(dir / "test_walker");
    std::ofstream(dir / "test_walker" / "test_walker.ini") << R"([vehicle]
Name = test_walker
Kind = walker
MaxSpeed = 5.0
MaxStrafeSpeed = 3.5
BoostSpeed = 10
BoostAcceleration = 100.0
EnergyBoostDrain = 20
TrackCenter = 0.0 9.25 -3.0
TrackOffset = 0.0 0.0 13.0
StrideSpeed = 6.806
Bounds = -2.4 0 -2.5 2.4 8.5 3.6
DeathSound = imp_weap_ord_exp_lg
ExplosionOffset = 0.0 5.9058 0.1833
FinalExplosionEffect = com_sfx_explosion_lg
FinalExplosionSound = com_weap_obj_large_exp
FinalExplosionOffset = 5.5808 1.9066 -0.8685
DestroyedModel = test_walker_wreck.gltf

[chunk]
Model = test_walker_chunk1.gltf
Speed = 10.0
UpFactor = 6.00
Omega = 2.0 2.0 1.5
Trail = com_sfx_chunktrail_sm
TerrainEffect = dirtspray
Smoke = com_sfx_smokeplume
SmokeAt = 0.1 0.2 0.3

[chunk]
Model = test_walker_chunk2.gltf
)";
    const VehicleClass w = load_vehicle_class(dir / "test_walker" / "test_walker.ini");
    CHECK(w.kind == VehicleKind::walker && near(w.forward_speed, 5) && near(w.boost_speed, 10));
    // Its end, for drawing: its sound, where it blows, its last explosion as
    // its fall ends, its wreck, and its chunks (unset: thrown at 5 m/s, as
    // much up as out, not spun).
    CHECK(w.death_sound == "imp_weap_ord_exp_lg" && w.explosion_offset && near(w.explosion_offset->y, 5.9058));
    CHECK(w.final_explosion_effect == "com_sfx_explosion_lg" && w.final_explosion_sound == "com_weap_obj_large_exp");
    CHECK(near(w.final_explosion_offset.x, 5.5808) && w.destroyed_model == dir / "test_walker" / "test_walker_wreck.gltf");
    CHECK(w.chunks.size() == 2 && w.chunks[0].model == dir / "test_walker" / "test_walker_chunk1.gltf");
    CHECK(w.chunks.size() == 2 && near(w.chunks[0].speed, 10) && near(w.chunks[0].up_factor, 6) &&
          near(w.chunks[0].omega.z, 1.5) && w.chunks[0].trail == "com_sfx_chunktrail_sm" &&
          w.chunks[0].terrain_effect == "dirtspray" && w.chunks[0].smoke == "com_sfx_smokeplume" &&
          near(w.chunks[0].smoke_at.z, 0.3));
    CHECK(w.chunks.size() == 2 && near(w.chunks[1].speed, 5) && near(w.chunks[1].up_factor, 1) &&
          w.chunks[1].omega.length() == 0 && w.chunks[1].smoke.empty());
    CHECK(!v.explosion_offset && v.chunks.empty() && v.destroyed_model.empty());
    CHECK(near(w.boost_acceleration, 20) && near(w.energy_boost_drain, 20));  // no faster than twice its own
    CHECK(near(w.stride_speed, 6.806) && near(w.track_offset.z, 13));
    CHECK(w.wheels.empty());
    Heightfield flat{101, 1.0, -50, -50, std::vector<float>(101 * 101, 0.0f)};
    World world(flat);
    MoveState state;
    MoveInput run;
    run.forward = 127;
    run.buttons = MoveInput::sprint;
    for (int i = 0; i < 60; ++i) {
        simulate_vehicle(state, run, world, w, dt);
    }
    CHECK(near(Vec3{state.velocity.x, 0, state.velocity.z}.length(), 10, 1e-6) && state.energy < 100);
    std::filesystem::remove_all(dir);
}

struct Field {
    double now = 0;
    Heightfield ground{401, 1.0, -200, -200, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    net::LoopbackHub hub;
    net::LoopbackLink server_link{hub, {1, 1}};
    std::unique_ptr<GameServer> server;
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> clients;

    explicit Field(const Battlefield& battlefield) {
        start(battlefield);
    }
    Field(const Battlefield& battlefield, Heightfield terrain) : ground(std::move(terrain)) {
        start(battlefield);
    }
    Field(const Battlefield& battlefield, double max_rewind) {
        start(battlefield, max_rewind);
    }
    void start(const Battlefield& battlefield, double max_rewind = ServerConfig{}.max_rewind) {
        ServerConfig config;
        config.battlefield = battlefield;
        config.respawn_delay = 2;
        config.max_rewind = max_rewind;
        server = std::make_unique<GameServer>(server_link, world, config);
    }
    GameClient& join(const std::string& name, int team = -1, uint64_t ticket = 0) {
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(10 + links.size()), 1}));
        ClientConfig config{.server = {1, 1}, .name = name};
        config.team = team;
        config.ticket = ticket;
        config.battlefield = server->match()->battlefield();
        clients.push_back(std::make_unique<GameClient>(*links.back(), world, config));
        return *clients.back();
    }
    template <typename Steer>
    void run(double seconds, Steer steer, double step = 1.0 / 60) {
        for (const double end = now + seconds; now < end; now += step) {
            steer();
            server->update(now);
            for (auto& client : clients) client->update(now);
        }
    }
    void run(double seconds) {
        run(seconds, [] {});
    }
};

void test_match_vehicles() {
    Battlefield field;
    field.teams[0] = {"Empire", {Loadout{}}, "imp"};
    field.teams[1] = {"Rebellion", {Loadout{}}, "all"};
    field.min_x = field.min_z = -150;
    field.max_x = field.max_z = 150;
    field.posts = {{.name = "West", .position = {-60, 0, 0}, .owner = 0},
                   {.name = "East", .position = {60, 0, 0}, .owner = 1}};
    field.warmup = 100;
    field.vehicles = {bike()};
    VehicleSpawn spawn;
    spawn.name = "bikes";
    spawn.position = {-55, 0, 10};
    spawn.yaw = 0;
    spawn.post = 0;
    spawn.vehicle = {0, -1};  // the Empire's, when it holds West
    spawn.respawn_time = 3;
    field.vehicle_spawns = {spawn};
    Field f(field);
    GameClient& a = f.join("a");
    GameClient& b = f.join("b");
    f.run(0.3);
    a.request_spawn(0, 0);
    b.request_spawn(0, 1);
    f.run(0.5);
    CHECK(a.alive() && b.alive() && a.self().team == 0);
    // The Empire holds West: its bike is there, empty, hovering.
    CHECK(a.vehicles().size() == 1);
    const net::VehicleState bike_state = a.vehicles().empty() ? net::VehicleState{} : a.vehicles()[0];
    CHECK(bike_state.driver == 0 && bike_state.team == 0 && near(bike_state.position.y, 0.85, 1e-6));

    // A walks over and gets in.
    const auto walk_to = [&](GameClient& c, Vec3 to) {
        const Vec3 d = to - c.predicted().position;
        return GameClient::Controls{.forward = std::hypot(d.x, d.z) > 1.5 ? 1.0 : 0.0, .yaw = std::atan2(-d.x, -d.z)};
    };
    f.run(4, [&] { a.set_input(walk_to(a, bike_state.position)); });
    CHECK((a.predicted().position - bike_state.position).length() < 3);
    f.run(0.1, [&] { a.set_input({.use = true}); });
    f.run(0.3, [&] { a.set_input({}); });
    CHECK(a.predicted().vehicle == 0 && a.self().state.vehicle == 0);
    CHECK(!a.vehicles().empty() && a.vehicles()[0].driver == a.entity_id());
    // Driving: fast, and the prediction agrees with the server.
    const Vec3 start = a.predicted().position;
    const auto corrections = a.stats().corrections;
    f.run(2, [&] { a.set_input({.forward = 1, .yaw = 0}); });
    CHECK((a.predicted().position - start).length() > 30);
    CHECK(a.stats().corrections - corrections <= 1);

    // Out again, going fast: thrown clear (ejected), then on foot beside
    // it, holding its own gun.
    f.run(0.1, [&] { a.set_input({.use = true}); });
    f.run(0.1, [&] { a.set_input({}); });
    CHECK(a.predicted().vehicle == -1 && a.vehicles()[0].driver == 0);
    CHECK(a.predicted().position.y > 0.05 && !a.predicted().grounded);
    f.run(1.5, [&] { a.set_input({}); });
    CHECK(near(a.predicted().position.y, 0, 1e-6));
    // It coasted on a little: back to it, and in.
    f.run(3, [&] { a.set_input(walk_to(a, a.vehicles()[0].position)); });
    // Back in, and B shoots the bike: 60 a bolt times VehicleScale (1, the
    // default E-11's) against 100: two hits blow it up, killing A.
    f.run(0.1, [&] { a.set_input({.use = true}); });
    f.run(0.3, [&] { a.set_input({}); });
    CHECK(a.predicted().vehicle == 0);
    bool destroyed = false;
    f.run(6, [&] {
        GameClient::Controls controls;
        if (!b.vehicles().empty() && b.vehicles()[0].alive) {
            const Vec3 target = b.vehicles()[0].position + Vec3{0, 0.4, 0};
            const Vec3 d = target - (b.predicted().position + Vec3{0, eye_height, 0});
            controls.yaw = std::atan2(-d.x, -d.z);
            controls.pitch = std::atan2(d.y, std::hypot(d.x, d.z));
            controls.fire = true;
        }
        b.set_input(controls);
        for (const auto& v : b.vehicles()) destroyed |= !v.alive;
    });
    CHECK(destroyed);
    CHECK(!a.alive() && a.self().deaths == 1 && b.self().kills == 1);
    CHECK(a.predicted().vehicle == -1);
    // After its spawn time, another at home.
    f.run(4, [&] { b.set_input({}); });
    CHECK(a.vehicles().size() == 1 && a.vehicles()[0].alive && a.vehicles()[0].driver == 0);
}

// Bug report 19: a bike crossing B's view, B shooting where it sees it
// (its rider as drawn, led for the bolt's flight): with rewinding, as a
// soldier's are, the shots land; without, they fall behind it. Bolts
// landed on it.
int bike_hits(double max_rewind) {
    Loadout steady;  // (no spread: its misses are the aim's)
    WeaponDef rifle;
    rifle.yaw_spread = rifle.pitch_spread = rifle.spread_per_shot = 0;
    steady.weapons[0] = rifle;
    Battlefield field;
    field.teams[0] = {"Empire", {Loadout{}}, "imp"};
    field.teams[1] = {"Rebellion", {steady}, "all"};
    field.min_x = field.min_z = -150;
    field.max_x = field.max_z = 150;
    field.posts = {{.name = "West", .position = {-60, 0, 0}, .owner = 0},
                   {.name = "East", .position = {-30, 0, -45}, .owner = 1}};
    field.warmup = 100;
    VehicleClass tough = bike();
    tough.max_health = 100000;
    field.vehicles = {tough};
    VehicleSpawn spawn;
    spawn.name = "bikes";
    spawn.position = {-55, 0, 10};
    spawn.yaw = 0;
    spawn.post = 0;
    spawn.vehicle = {0, -1};
    field.vehicle_spawns = {spawn};
    Field f(field, max_rewind);
    GameClient& a = f.join("a");
    GameClient& b = f.join("b");
    f.run(0.3);
    a.request_spawn(0, 0);
    b.request_spawn(0, 1);
    f.run(0.5);
    const Vec3 at = a.vehicles().empty() ? Vec3{} : a.vehicles()[0].position;
    f.run(4, [&] {
        const Vec3 d = at - a.predicted().position;
        a.set_input({.forward = std::hypot(d.x, d.z) > 1.5 ? 1.0 : 0.0, .yaw = std::atan2(-d.x, -d.z)});
    });
    f.run(0.1, [&] { a.set_input({.use = true}); });
    f.run(0.3, [&] { a.set_input({}); });
    CHECK(a.predicted().vehicle == 0);
    const float full = a.vehicles().empty() ? 0 : a.vehicles()[0].health;
    f.run(2.5, [&] {
        a.set_input({.forward = 1, .yaw = 0});
        GameClient::Controls controls;
        for (const auto& r : b.remotes()) {
            if (r.id != a.entity_id()) continue;
            const Vec3 eye = b.predicted().position + Vec3{0, eye_height, 0};
            const Vec3 middle = r.state.position + Vec3{0, 0.6, 0};
            const Vec3 led = middle + r.state.velocity * ((middle - eye).length() / 300);
            const Vec3 d = led - eye;
            controls.yaw = std::atan2(-d.x, -d.z);
            controls.pitch = std::atan2(d.y, std::hypot(d.x, d.z));
            controls.fire = true;
        }
        b.set_input(controls);
    });
    const float left = a.vehicles().empty() ? full : a.vehicles()[0].health;
    return int(std::lround((full - left) / 60));
}

// Bug report 38: B shoots at A's chest, A sitting still on a bike. A rider
// in the open is shot off it: the bolts hurt A, not the bike, though the
// bike's box closes round them. A rider closed in: the bike takes them.
// Whether A was hurt, and whether the bike was. Bug report 102, `turret`: A
// at a minigun turret's gun (Kamino's), standing in its pit with head and
// shoulders over its walls, B shooting at A's head there.
std::pair<bool, bool> shot_at_rider(bool exposed, bool turret = false) {
    Loadout steady;
    WeaponDef rifle;
    rifle.yaw_spread = rifle.pitch_spread = rifle.spread_per_shot = 0;
    steady.weapons[0] = rifle;
    Battlefield field;
    field.teams[0] = {"Empire", {Loadout{}}, "imp"};
    field.teams[1] = {"Rebellion", {steady}, "all"};
    field.min_x = field.min_z = -150;
    field.max_x = field.max_z = 150;
    field.posts = {{.name = "West", .position = {-60, 0, 0}, .owner = 0},
                   {.name = "East", .position = {-40, 0, 10}, .owner = 1}};
    field.warmup = 100;
    VehicleClass b_bike = bike();
    b_bike.max_health = 100000;
    b_bike.bounds_max.y = 1.4;  // (its box over the rider's chest)
    if (turret) {  // tur_weap_built_gunturret's
        b_bike.kind = VehicleKind::turret;
        b_bike.bounds_min = {-1.207, 0, -1.207};
        b_bike.bounds_max = {1.207, 1.909, 1.896};
        b_bike.rider_seat = {0, 0.262, -0.152};
    }
    b_bike.exposed_rider = exposed;
    b_bike.rider_pose = !exposed ? "" : turret ? "human_minigun_9pose" : "human_barc_9pose";
    field.vehicles = {b_bike};
    VehicleSpawn spawn;
    spawn.name = "bikes";
    spawn.position = {-55, 0, 10};
    spawn.yaw = 0;
    spawn.post = 0;
    spawn.vehicle = {0, -1};
    field.vehicle_spawns = {spawn};
    Field f(field);
    GameClient& a = f.join("a");
    GameClient& b = f.join("b");
    f.run(0.3);
    a.request_spawn(0, 0);
    b.request_spawn(0, 1);
    f.run(0.5);
    const Vec3 at = a.vehicles().empty() ? Vec3{} : a.vehicles()[0].position;
    f.run(4, [&] {
        const Vec3 d = at - a.predicted().position;
        a.set_input({.forward = std::hypot(d.x, d.z) > 1.5 ? 1.0 : 0.0, .yaw = std::atan2(-d.x, -d.z)});
    });
    f.run(0.1, [&] { a.set_input({.use = true}); });
    f.run(0.3, [&] { a.set_input({}); });
    CHECK(a.predicted().vehicle == 0);
    const float full = a.vehicles().empty() ? 0 : a.vehicles()[0].health;
    const double health = a.self().health + a.self().shield;
    f.run(1.0, [&] {
        GameClient::Controls controls;
        if (!a.vehicles().empty() && a.alive()) {
            const Vec3 chest = a.vehicles()[0].position + Vec3{0, turret ? 0.262 + 1.65 : 0.9, 0};
            const Vec3 d = chest - (b.predicted().position + Vec3{0, eye_height, 0});
            controls.yaw = std::atan2(-d.x, -d.z);
            controls.pitch = std::atan2(d.y, std::hypot(d.x, d.z));
            controls.fire = true;
        }
        b.set_input(controls);
    });
    const bool rider_hurt = !a.alive() || a.self().health + a.self().shield < health;
    const bool bike_hurt = !a.vehicles().empty() && a.vehicles()[0].health < full;
    return {rider_hurt, bike_hurt};
}

// Follow-up to admin report 388: a bolt fired from under a parked landed
// ship, between its legs (inside its landed box), passes out of its box, not
// stopped at the muzzle; one from outside still hits it. And a shooter's
// own vehicles, or their group's, never stop their bolts (in the open world
// their team is -1: no side spared their own ship).
void test_bolts_from_under_a_landed_ship() {
    // The helpers, as server and client have them.
    VehicleClass ship;
    ship.name = "test_lander";
    ship.kind = VehicleKind::flyer;
    ship.max_health = 100000;
    ship.bounds_min = {-3, 3, -3}, ship.bounds_max = {3, 6, 3};
    ship.landed_min = {-3, 0, -3}, ship.landed_max = {3, 8, 3}, ship.has_landed_box = true;
    ship.landed_height = 0;
    // Its legs only, from the ground to its body, at x -3..-2.5 and 2.5..3.
    ship.landed_solids = {{{-3, 0, -1}, {-2.5, 8, 1}}, {{2.5, 0, -1}, {3, 8, 1}}};
    CHECK(inside_vehicle({0, 1.5, 0}, {0, 0, 0}, 0, ship, 0, 0, true));
    CHECK(!inside_vehicle({0, 1.5, 0}, {0, 0, 0}, 0, ship, 0, 0, false));  // (flying: its box 3-6 m up)
    CHECK(!inside_vehicle({0, 1.5, 3}, {0, 0, 0}, 0, ship, 0, 0, true));   // (on its face: out)
    CHECK(!inside_vehicle({0, 1.5, 9}, {0, 0, 0}, 0, ship, 0, 0, true));
    const uint32_t none[] = {0, 0}, seat[] = {0, 7}, group[] = {7, 8};
    CHECK(vehicle_lets_bolt_by(7, 7, 0, none));   // driving it
    CHECK(vehicle_lets_bolt_by(7, 0, 7, none));   // called it
    CHECK(vehicle_lets_bolt_by(7, 9, 0, seat));   // at one of its guns
    CHECK(!vehicle_lets_bolt_by(7, 9, 5, none));  // another's
    CHECK(!vehicle_lets_bolt_by(0, 0, 0, none));  // (no one's bolt: no one's vehicle)
    CHECK(vehicle_lets_bolt_by(7, 0, 8, none, group));   // called by someone of their group
    CHECK(vehicle_lets_bolt_by(7, 8, 5, none, group));   // driven by one
    CHECK(!vehicle_lets_bolt_by(7, 9, 5, none, group));  // neither

    // On the server: B (the Rebellion) under the Empire's parked ship,
    // between its legs, shoots A beyond it.
    Loadout steady;
    WeaponDef rifle;
    rifle.yaw_spread = rifle.pitch_spread = rifle.spread_per_shot = 0;
    steady.weapons[0] = rifle;
    Battlefield field;
    field.teams[0] = {"Empire", {Loadout{}}, "imp"};
    field.teams[1] = {"Rebellion", {steady}, "all"};
    field.min_x = field.min_z = -150;
    field.max_x = field.max_z = 150;
    field.posts = {{.name = "West", .position = {-60, 0, 0}, .owner = 0},
                   {.name = "East", .position = {-40, 0, 40}, .owner = 1}};
    field.warmup = 100;
    field.vehicles = {ship};
    VehicleSpawn spawn;
    spawn.name = "landers";
    spawn.position = {-50, 0, 20};
    spawn.yaw = 0;
    spawn.post = 0;
    spawn.vehicle = {0, -1};
    field.vehicle_spawns = {spawn};
    Field f(field);
    GameClient& a = f.join("a");
    GameClient& b = f.join("b");
    f.run(0.3);
    a.request_spawn(0, 0);
    b.request_spawn(0, 1);
    f.run(0.5);
    CHECK(a.alive() && b.alive() && b.self().team == 1);
    CHECK(b.vehicles().size() == 1 && b.vehicles()[0].driver == 0);
    const Vec3 at = b.vehicles().empty() ? Vec3{} : b.vehicles()[0].position;
    const float full = b.vehicles().empty() ? 0 : b.vehicles()[0].health;
    const auto walk_to = [&](GameClient& c, Vec3 to) {
        const Vec3 d = to - c.predicted().position;
        return GameClient::Controls{.forward = std::hypot(d.x, d.z) > 0.3 ? 1.0 : 0.0, .yaw = std::atan2(-d.x, -d.z)};
    };
    // Round to its tail, then in under it between its legs.
    f.run(5, [&] { b.set_input(walk_to(b, at + Vec3{0, 0, 10})); });
    f.run(3, [&] { b.set_input(walk_to(b, at)); });
    f.run(0.3, [&] { b.set_input({}); });
    CHECK((b.predicted().position - at).length() < 1);
    const double health = a.self().health + a.self().shield;
    const auto shoot = [&](GameClient& shooter, Vec3 target) {
        GameClient::Controls controls;
        const Vec3 d = target - (shooter.predicted().position + Vec3{0, eye_height, 0});
        controls.yaw = std::atan2(-d.x, -d.z);
        controls.pitch = std::atan2(d.y, std::hypot(d.x, d.z));
        controls.fire = true;
        return controls;
    };
    f.run(1.0, [&] { b.set_input(a.alive() ? shoot(b, a.predicted().position + Vec3{0, 1.0, 0}) : GameClient::Controls{}); });
    f.run(0.3, [&] { b.set_input({}); });
    const bool a_hurt = !a.alive() || a.self().health + a.self().shield < health;
    const float ship_health = b.vehicles().empty() ? 0 : b.vehicles()[0].health;
    std::printf("from under a landed ship: A %s, the ship %.0f of %.0f\n", a_hurt ? "hurt" : "unhurt", ship_health, full);
    CHECK(a_hurt && ship_health == full);
    // From outside, ahead of its legs, its body is still hit.
    f.run(4, [&] { b.set_input(walk_to(b, at + Vec3{0, 0, -12})); });
    f.run(1.0, [&] { b.set_input(shoot(b, at + Vec3{0, 6.5, 0})); });
    f.run(0.3, [&] { b.set_input({}); });
    CHECK(!b.vehicles().empty() && b.vehicles()[0].health < full);
}

// Bug report 65: a soldier shot down by a bike's gun knows it died to a
// vehicle (a bot's next life takes its rocket launcher more often for it).
void test_killed_from_a_vehicle() {
    Battlefield field;
    field.teams[0] = {"Empire", {Loadout{}}, "imp"};
    field.teams[1] = {"Rebellion", {Loadout{}}, "all"};
    field.min_x = field.min_z = -150;
    field.max_x = field.max_z = 150;
    field.posts = {{.name = "West", .position = {-60, 0, 0}, .owner = 0},
                   {.name = "East", .position = {-40, 0, 10}, .owner = 1}};
    field.warmup = 100;
    field.vehicles = {bike()};
    VehicleSpawn spawn;
    spawn.name = "bikes";
    spawn.position = {-55, 0, 10};
    spawn.yaw = 0;
    spawn.post = 0;
    spawn.vehicle = {0, -1};
    field.vehicle_spawns = {spawn};
    Field f(field);
    GameClient& a = f.join("a");
    GameClient& b = f.join("b");
    f.run(0.3);
    a.request_spawn(0, 0);
    b.request_spawn(0, 1);
    f.run(0.5);
    const Vec3 at = a.vehicles().empty() ? Vec3{} : a.vehicles()[0].position;
    f.run(4, [&] {
        const Vec3 d = at - a.predicted().position;
        a.set_input({.forward = std::hypot(d.x, d.z) > 1.5 ? 1.0 : 0.0, .yaw = std::atan2(-d.x, -d.z)});
    });
    f.run(0.1, [&] { a.set_input({.use = true}); });
    f.run(0.3, [&] { a.set_input({}); });
    CHECK(a.predicted().vehicle == 0);
    CHECK(b.last_death().count == 0);
    f.run(6, [&] {
        GameClient::Controls controls;
        if (b.alive()) {
            const Vec3 chest = b.predicted().position + Vec3{0, 1.0, 0};
            const Vec3 d = chest - (a.predicted().position + Vec3{0, eye_height, 0});
            controls.yaw = std::atan2(-d.x, -d.z);
            controls.pitch = std::atan2(d.y, std::hypot(d.x, d.z));
            controls.fire = true;
        }
        a.set_input(controls);
        b.set_input({});
    });
    CHECK(!b.alive() && b.self().deaths == 1);
    CHECK(b.last_death().count == 1 && b.last_death().killer == a.entity_id() && b.last_death().by_vehicle);
}

void test_shot_off_a_bike() {
    const auto [open_rider, open_bike] = shot_at_rider(true);
    CHECK(open_rider && !open_bike);
    const auto [closed_rider, closed_bike] = shot_at_rider(false);
    CHECK(!closed_rider && closed_bike);
    // Bug report 102: over the turret's walls, the gunner's head is hit (as
    // a seated rider's 1.5 m, the body ended below the walls' top).
    const auto [gunner, gun] = shot_at_rider(true, true);
    CHECK(gunner && !gun);
}

void test_vehicle_lag_compensation() {
    const int rewound = bike_hits(0.5);
    const int raw = bike_hits(0);
    std::printf("vehicle lag compensation: %d hits with rewinding, %d without\n", rewound, raw);
    CHECK(rewound >= 5 && raw <= rewound / 3);
}

// A flyer's box turns with it as it's drawn (Godot's YXZ: yaw + pi, then
// the nose up `pitch`, then banked `roll`): points inside the drawn box hit,
// points beside it don't (bug report 19).
void test_tilted_box() {
    VehicleClass v;
    v.bounds_min = {-2, 0, -3};
    v.bounds_max = {2, 1.5, 3};
    const auto drawn = [](Vec3 local, Vec3 position, double yaw, double pitch, double roll) {
        // Rz(roll), then Rx(-pitch), then Ry(yaw + pi).
        Vec3 p{local.x * std::cos(roll) - local.y * std::sin(roll), local.x * std::sin(roll) + local.y * std::cos(roll),
               local.z};
        const double x = -pitch;
        p = {p.x, p.y * std::cos(x) - p.z * std::sin(x), p.y * std::sin(x) + p.z * std::cos(x)};
        const double y = yaw + std::numbers::pi;
        p = {p.x * std::cos(y) + p.z * std::sin(y), p.y, -p.x * std::sin(y) + p.z * std::cos(y)};
        return position + p;
    };
    const Vec3 position{10, 20, -5};
    int inside = 0, outside = 0;
    for (const double yaw : {0.0, 0.7, -2.4}) {
        for (const double pitch : {0.0, 0.5, -1.1}) {
            for (const double roll : {0.0, 0.9, -1.4}) {
                for (const Vec3 corner : {Vec3{-1.9, 0.1, -2.9}, Vec3{1.9, 1.4, 2.9}, Vec3{1.9, 0.1, -2.9},
                                          Vec3{-1.9, 1.4, 2.9}}) {
                    const Vec3 w = drawn(corner, position, yaw, pitch, roll);
                    inside += segment_hits_vehicle(w - Vec3{0.01, 0, 0}, w + Vec3{0.01, 0, 0}, position, yaw, v,
                                                   pitch, roll)
                                  .has_value();
                    const Vec3 out = drawn(corner * 1.15, position, yaw, pitch, roll);
                    outside += segment_hits_vehicle(out - Vec3{0.01, 0, 0}, out + Vec3{0.01, 0, 0}, position, yaw,
                                                    v, pitch, roll)
                                   .has_value();
                }
            }
        }
    }
    CHECK(inside == 3 * 3 * 3 * 4 && outside == 0);
    // Nose straight up: a bolt across above its flat top hits it.
    const Vec3 above{10, 22.5, -4.25};
    CHECK(!segment_hits_vehicle(above + Vec3{-5, 0, 0}, above + Vec3{5, 0, 0}, position, 0, v).has_value());
    CHECK(segment_hits_vehicle(above + Vec3{-5, 0, 0}, above + Vec3{5, 0, 0}, position, 0, v, std::numbers::pi / 2)
              .has_value());
}

// A flyer landed takes its landed pose's box (LandedBounds; admin report
// 375): the droid starfighter stands on its folded wings, its body 5-8 m up,
// and its flying box lay flat on the sand between its legs, where shots at
// whoever stood there stopped on nothing and shots at its body passed
// through it. Landed: shots hit what's drawn, its landed height is its feet's,
// its pilot gets out clear of its legs, its landing points are its feet's;
// flying (or a class without one), its Bounds as before. A class built on it
// with a model of its own doesn't take its landed box; a veteran does.
std::filesystem::path repo_root();  // (below)

void test_landed_box() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_landed_box_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    // (The droid starfighter's export: Bounds its flying pose's, LandedBounds
    // its takeoff clip's first frame's.)
    std::ofstream(dir / "test_vulture.ini")
        << "[vehicle]\nName = test_vulture\nKind = flyer\nModel = base.gltf\n"
           "Bounds = -3.042 -1.056 -3.039 3.042 1.539 7.057\nLandedBounds = -4.610 -1.500 -2.290 4.070 8.420 4.040\n";
    std::ofstream(dir / "test_vulture_vet.ini") << "[vehicle]\nName = test_vulture_vet\nBase = test_vulture\n";
    std::ofstream(dir / "test_vulture_own.ini")
        << "[vehicle]\nName = test_vulture_own\nBase = test_vulture\nModel = own.gltf\nBounds = -2 -1 -3 2 1 3\n";
    const VehicleClass v = load_vehicle_class(dir / "test_vulture.ini");
    CHECK(v.has_landed_box && near(v.landed_max.y, 8.42, 1e-6) && near(v.bounds_max.y, 1.539, 1e-6));
    CHECK(near(v.landed_height, 1.5, 1e-6));  // (its feet's, not its flying belly's 1.056)
    CHECK(near(v.box(false).second.z, 7.057, 1e-6) && near(v.box(true).second.z, 4.04, 1e-6));
    MoveState state;
    state.position = {0, v.landed_height, 0};  // (yaw 0: its nose toward -z, its left toward -x)
    state.vehicle = 0;
    state.grounded = true;
    CHECK(landed_box(v, state));
    MoveState flying = state;
    flying.grounded = false;
    CHECK(!landed_box(v, flying) && !landed_box(bike(), state));
    // Across its body, 6 m up: hit landed, not flying.
    const Vec3 body{0, v.landed_height + 6, -1};
    const auto across = [&](Vec3 at, bool landed) {
        return segment_hits_vehicle(at + Vec3{-10, 0, 0}, at + Vec3{10, 0, 0}, state.position, state.yaw, v, 0, 0,
                                    landed)
            .has_value();
    };
    CHECK(across(body, true) && !across(body, false));
    // At a body's chest 6 m ahead of its middle (past its legs, inside its
    // flying box): nothing there landed.
    const Vec3 ahead{0, v.landed_height, -6};
    CHECK(!across(ahead, true) && across(ahead, false));
    CHECK(near(distance_to_vehicle(ahead, state.position, state.yaw, v, 0, 0, true), 6 - 4.04, 1e-6));
    CHECK(near(distance_to_vehicle(ahead, state.position, state.yaw, v), 0, 1e-9));
    // Its landing points: its feet's.
    const std::array<Vec3, 5> feet = landed_contacts(v);
    CHECK(near(feet[0].z, 4.04, 1e-6) && near(feet[1].z, -2.29, 1e-6) && near(feet[2].x, 4.07, 1e-6) &&
          near(feet[0].y, -1.5, 1e-6));
    // Out on its left, clear of its folded wings (4.07 m out), not among them.
    Heightfield flat{101, 1.0, -50, -50, std::vector<float>(101 * 101, 0.0f)};
    const World world(flat);
    const Vec3 out = vehicle_exit(world, state, v, MoveParams{});
    CHECK(near(out.x, -(4.07 + 0.8), 1e-3) && near(out.z, 0, 1e-3) && near(out.y, 0, 1e-3));
    // A veteran on it keeps it; a class with its own model and box doesn't.
    const VehicleClass vet = load_vehicle_class(dir / "test_vulture_vet.ini");
    CHECK(vet.has_landed_box && near(vet.landed_max.y, 8.42, 1e-6) && near(vet.landed_height, 1.5, 1e-6));
    const VehicleClass own = load_vehicle_class(dir / "test_vulture_own.ini");
    CHECK(!own.has_landed_box && near(own.landed_height, 1.0, 1e-6) && near(own.box(true).second.z, 3, 1e-6));
    std::filesystem::remove_all(dir);
    // The droid starfighter's own export (bf2tool export-vehicle 16 on): its
    // landed box stands tall, its feet under its flying belly.
    const auto exported =
        repo_root() / "game" / "imported_assets" / "vehicles" / "cis_fly_droidfighter_sc" / "cis_fly_droidfighter_sc.ini";
    if (std::filesystem::exists(exported)) {
        const VehicleClass vulture = load_vehicle_class(exported);
        if (vulture.has_landed_box) {
            CHECK(vulture.landed_max.y > 6 && vulture.landed_min.y < vulture.bounds_min.y - 0.2);
            CHECK(vulture.landed_max.z < vulture.bounds_max.z - 2);
        } else {
            std::printf("landed box: the droid starfighter's export has no LandedBounds (before export-vehicle 16)\n");
        }
    }
}

// A damage region round a bike: on foot it hurts; in the bike, the rider
// loses nothing to it. One that names no vehicle rate (Polis Massa's
// vacuum) leaves the bike be too; one that does (Mustafar's lava) burns
// the bike, and the rider dies with it.
void test_vehicle_in_damage_region() {
    for (const double vehicle_rate : {0.0, 60.0}) {
        Battlefield field;
        field.teams[0] = {"Empire", {Loadout{}}, "imp"};
        field.teams[1] = {"Rebellion", {Loadout{}}, "all"};
        field.min_x = field.min_z = -150;
        field.max_x = field.max_z = 150;
        field.posts = {{.name = "West", .position = {-60, 0, 0}, .owner = 0},
                       {.name = "East", .position = {60, 0, 0}, .owner = 1}};
        field.warmup = 100;
        field.vehicles = {bike()};
        VehicleSpawn spawn;
        spawn.name = "bikes";
        spawn.position = {-55, 0, 10};
        spawn.post = 0;
        spawn.vehicle = {0, -1};
        spawn.respawn_time = 30;
        field.vehicle_spawns = {spawn};
        field.damage_regions.push_back({{.center = {-55, 0, 10}, .size = {3, 3, 3}}, 20, vehicle_rate});
        Field f(field);
        GameClient& a = f.join("a");
        f.run(0.3);
        a.request_spawn(0, 0);
        f.run(0.5);
        CHECK(a.alive() && a.vehicles().size() == 1);
        const Vec3 at = a.vehicles().empty() ? Vec3{} : a.vehicles()[0].position;
        f.run(4, [&] {
            const Vec3 d = at - a.predicted().position;
            a.set_input({.forward = std::hypot(d.x, d.z) > 1.5 ? 1.0 : 0.0, .yaw = std::atan2(-d.x, -d.z)});
        });
        const double on_foot = a.health();
        f.run(0.1, [&] { a.set_input({.use = true}); });
        f.run(0.3, [&] { a.set_input({}); });
        CHECK(a.self().state.vehicle == 0);
        const double aboard = a.health();
        f.run(2.5, [&] { a.set_input({}); });
        std::printf("damage region (vehicles %.0f a second): %.0f health on foot by the bike, %.0f aboard, %.0f "
                    "2.5 s later; bike %s\n",
                    vehicle_rate, on_foot, aboard, a.health(),
                    !a.vehicles().empty() && a.vehicles()[0].alive ? "intact" : "destroyed");
        CHECK(on_foot < a.character_stats().max_health);  // hurt on foot
        if (vehicle_rate == 0) {
            CHECK(a.alive() && a.health() == aboard && a.vehicles()[0].alive);
        } else {
            CHECK(!a.alive() && a.self().deaths == 1);
        }
    }
}

// A bike's driver fallen out of the world with it (through the ground, deep
// under it with nothing below): back to the spawn screen, no death; the bike
// taken away, not blown up, and its spawn's next given after its wait.
void test_fallen_out_with_a_vehicle() {
    Battlefield field;
    field.teams[0] = {"Empire", {Loadout{}}, "imp"};
    field.teams[1] = {"Rebellion", {Loadout{}}, "all"};
    field.min_x = field.min_z = -150;
    field.max_x = field.max_z = 150;
    field.posts = {{.name = "West", .position = {-60, 0, 0}, .owner = 0},
                   {.name = "East", .position = {60, 0, 0}, .owner = 1}};
    field.warmup = 100;
    field.vehicles = {bike()};
    VehicleSpawn spawn;
    spawn.name = "bikes";
    spawn.position = {-55, 0, 10};
    spawn.post = 0;
    spawn.vehicle = {0, -1};
    spawn.respawn_time = 2;
    field.vehicle_spawns = {spawn};
    Field f(field);
    GameClient& a = f.join("a");
    f.run(0.3);
    a.request_spawn(0, 0);
    f.run(0.5);
    CHECK(a.alive() && a.vehicles().size() == 1);
    const Vec3 at = a.vehicles().empty() ? Vec3{} : a.vehicles()[0].position;
    const uint32_t first = a.vehicles().empty() ? 0 : a.vehicles()[0].id;
    f.run(4, [&] {
        const Vec3 d = at - a.predicted().position;
        a.set_input({.forward = std::hypot(d.x, d.z) > 1.5 ? 1.0 : 0.0, .yaw = std::atan2(-d.x, -d.z)});
    });
    f.run(0.1, [&] { a.set_input({.use = true}); });
    f.run(0.3, [&] { a.set_input({}); });
    CHECK(a.self().state.vehicle == 0);
    MoveState under = *f.server->state_of(a.entity_id());
    under.position.y -= 30;
    under.grounded = false;
    f.server->set_state(a.entity_id(), under);
    f.run(1.5, [&] { a.set_input({}); });
    CHECK(a.self().life == Life::waiting && a.self().deaths == 0 && a.self().state.vehicle < 0);
    CHECK(std::none_of(a.vehicles().begin(), a.vehicles().end(), [&](const net::VehicleState& v) { return v.id == first; }));
    a.request_spawn(0, 0);
    f.run(2.5, [&] { a.set_input({}); });
    CHECK(a.alive() && a.vehicles().size() == 1 && a.vehicles()[0].id != first && a.vehicles()[0].alive &&
          near(a.vehicles()[0].position.y, 0.85, 1e-6));
}

// A gunner's seat: a teammate gets in behind the driver, rides where the
// vehicle goes, can't be joined by the other side, gets out with its own
// gun, and dies with the vehicle.
void test_gunner_seat() {
    VehicleClass tank = bike();
    tank.label = "Tank";
    VehicleSeat turret;
    turret.name = "TURRET1";
    turret.eye = {0, 2, 0};
    turret.loadout.weapons = {WeaponDef{}, std::nullopt, std::nullopt};
    turret.loadout.weapons[0]->name = "turret_laser";
    tank.seats = {turret};
    Battlefield field;
    field.teams[0] = {"Empire", {Loadout{}}, "imp"};
    field.teams[1] = {"Rebellion", {Loadout{}}, "all"};
    field.min_x = field.min_z = -150;
    field.max_x = field.max_z = 150;
    field.posts = {{.name = "West", .position = {-60, 0, 0}, .owner = 0},
                   {.name = "East", .position = {60, 0, 0}, .owner = 1}};
    field.warmup = 100;
    field.vehicles = {tank};
    VehicleSpawn spawn;
    spawn.name = "tank";
    spawn.position = {-55, 0, 10};
    spawn.post = 0;
    spawn.vehicle = {0, -1};
    spawn.respawn_time = 30;
    field.vehicle_spawns = {spawn};
    Field f(field);
    GameClient& a = f.join("a");  // the Empire
    GameClient& b = f.join("b");  // the Rebellion
    GameClient& c = f.join("c");  // the Empire
    f.run(0.3);
    a.request_spawn(0, 0);
    b.request_spawn(0, 1);
    c.request_spawn(0, 0);
    f.run(0.5);
    CHECK(a.self().team == 0 && b.self().team == 1 && c.self().team == 0);
    const Vec3 at = a.vehicles().empty() ? Vec3{} : a.vehicles()[0].position;
    const auto walk_to = [&](GameClient& who, Vec3 to) {
        const Vec3 d = to - who.predicted().position;
        return GameClient::Controls{.forward = std::hypot(d.x, d.z) > 1.5 ? 1.0 : 0.0, .yaw = std::atan2(-d.x, -d.z)};
    };
    f.run(4, [&] {
        a.set_input(walk_to(a, at));
        c.set_input(walk_to(c, at));
    });
    // A drives; C, beside it, takes the gun.
    f.run(0.1, [&] { a.set_input({.use = true}); });
    f.run(0.2, [&] { a.set_input({}); });
    f.run(0.1, [&] { c.set_input({.use = true}); });
    f.run(0.3, [&] { c.set_input({}); });
    CHECK(a.self().state.vehicle == 0 && a.self().state.seat == 0);
    CHECK(c.self().state.vehicle == 0 && c.self().state.seat == 1);
    CHECK(!a.vehicles().empty() && a.vehicles()[0].driver == a.entity_id() &&
          a.vehicles()[0].gunners == std::vector<uint32_t>{c.entity_id()});
    // Driven off, the gunner rides along.
    f.run(1.5, [&] { a.set_input({.forward = 1, .yaw = 0}); });
    f.run(0.5, [&] { a.set_input({}); });
    const Vec3 tank_at = a.vehicles().empty() ? Vec3{} : a.vehicles()[0].position;
    CHECK((tank_at - at).length() > 10);
    CHECK((c.self().state.position - tank_at).length() < 1.5);
    // The gunner out (it's slowed: on its feet) with its own gun, and back in.
    f.run(2, [&] { a.set_input({}); });
    f.run(0.1, [&] { c.set_input({.use = true}); });
    f.run(0.3, [&] { c.set_input({}); });
    CHECK(c.self().state.vehicle == -1 && c.self().state.seat == 0);
    CHECK(!a.vehicles().empty() && a.vehicles()[0].gunners == std::vector<uint32_t>{0});
    f.run(0.1, [&] { c.set_input({.use = true}); });
    f.run(0.3, [&] { c.set_input({}); });
    CHECK(c.self().state.seat == 1);
    // Destroyed: both aboard die.
    bool destroyed = false;
    f.run(8, [&] {
        GameClient::Controls controls;
        if (!b.vehicles().empty() && b.vehicles()[0].alive) {
            const Vec3 target = b.vehicles()[0].position + Vec3{0, 0.4, 0};
            const Vec3 d = target - (b.predicted().position + Vec3{0, eye_height, 0});
            controls.yaw = std::atan2(-d.x, -d.z);
            controls.pitch = std::atan2(d.y, std::hypot(d.x, d.z));
            controls.fire = true;
            controls.forward = std::hypot(d.x, d.z) > 30 ? 1.0 : 0.0;
        }
        b.set_input(controls);
        for (const auto& v : b.vehicles()) destroyed |= !v.alive;
    });
    CHECK(destroyed);
    CHECK(!a.alive() && !c.alive() && b.self().kills == 2);
}

// In a battle a player takes a seat from a bot of their side, the bot put
// out beside it: the driver's first, then a gunner's. A bot takes none from
// a player, nor an enemy player from a bot.
void test_player_bumps_bot() {
    VehicleClass tank = bike();
    tank.label = "Tank";
    VehicleSeat turret;
    turret.name = "TURRET1";
    turret.eye = {0, 2, 0};
    turret.loadout.weapons = {WeaponDef{}, std::nullopt, std::nullopt};
    tank.seats = {turret};
    Battlefield field;
    field.teams[0] = {"Empire", {Loadout{}}, "imp"};
    field.teams[1] = {"Rebellion", {Loadout{}}, "all"};
    field.min_x = field.min_z = -150;
    field.max_x = field.max_z = 150;
    field.posts = {{.name = "West", .position = {-60, 0, 0}, .owner = 0},
                   {.name = "East", .position = {60, 0, 0}, .owner = 1}};
    field.warmup = 100;
    field.vehicles = {tank};
    VehicleSpawn spawn;
    spawn.name = "tank";
    spawn.position = {-55, 0, 10};
    spawn.post = 0;
    spawn.vehicle = {0, -1};
    spawn.respawn_time = 30;
    field.vehicle_spawns = {spawn};
    Field f(field);
    f.server->bot_ticket = 77;
    f.server->admit = [](const std::string&, uint64_t, int team) -> std::optional<GameServer::Admission> {
        return GameServer::Admission{team};
    };
    GameClient& driver_bot = f.join("driver_bot", 0, 77);
    GameClient& gunner_bot = f.join("gunner_bot", 0, 77);
    GameClient& a = f.join("a", 0);
    GameClient& c = f.join("c", 0);
    GameClient& enemy = f.join("enemy", 1);
    f.run(0.3);
    for (GameClient* who : {&driver_bot, &gunner_bot, &a, &c}) who->request_spawn(0, 0);
    enemy.request_spawn(0, 1);
    f.run(0.5);
    CHECK(a.self().team == 0 && driver_bot.self().team == 0 && enemy.self().team == 1);
    const Vec3 at = a.vehicles().empty() ? Vec3{} : a.vehicles()[0].position;
    const auto walk_to = [&](GameClient& who, Vec3 to) {
        const Vec3 d = to - who.predicted().position;
        return GameClient::Controls{.forward = std::hypot(d.x, d.z) > 1.5 ? 1.0 : 0.0, .yaw = std::atan2(-d.x, -d.z)};
    };
    const auto use = [&](GameClient& who) {
        f.run(0.1, [&] { who.set_input({.use = true}); });
        f.run(0.3, [&] { who.set_input({}); });
    };
    f.run(4, [&] {
        for (GameClient* who : {&driver_bot, &gunner_bot, &a, &c}) who->set_input(walk_to(*who, at));
    });
    // The bots in: one drives, one guns.
    use(driver_bot);
    use(gunner_bot);
    CHECK(!a.vehicles().empty() && a.vehicles()[0].driver == driver_bot.entity_id() &&
          a.vehicles()[0].gunners == std::vector<uint32_t>{gunner_bot.entity_id()});
    // A takes the driver's seat; the driving bot is out on foot.
    use(a);
    CHECK(a.self().state.vehicle == 0 && a.self().state.seat == 0);
    CHECK(driver_bot.self().state.vehicle == -1);
    CHECK(!a.vehicles().empty() && a.vehicles()[0].driver == a.entity_id() &&
          a.vehicles()[0].gunners == std::vector<uint32_t>{gunner_bot.entity_id()});
    // C, the driver's seat a player's, takes the bot's gun.
    use(c);
    CHECK(c.self().state.vehicle == 0 && c.self().state.seat == 1);
    CHECK(gunner_bot.self().state.vehicle == -1);
    CHECK(!a.vehicles().empty() && a.vehicles()[0].gunners == std::vector<uint32_t>{c.entity_id()});
    // A bot can't put a player out.
    use(driver_bot);
    CHECK(driver_bot.self().state.vehicle == -1 && a.self().state.seat == 0 && c.self().state.seat == 1);
    // C out, the bot back in on the gun; then the enemy can't put it out.
    use(c);
    use(gunner_bot);
    CHECK(!a.vehicles().empty() && a.vehicles()[0].gunners == std::vector<uint32_t>{gunner_bot.entity_id()});
    const Vec3 tank_at = a.vehicles().empty() ? Vec3{} : a.vehicles()[0].position;
    f.run(30, [&] { enemy.set_input(walk_to(enemy, tank_at)); });
    CHECK((enemy.predicted().position - tank_at).length() < 3);
    use(enemy);
    CHECK(enemy.self().state.vehicle == -1 && gunner_bot.self().state.seat == 1);
}

// Bug report 221: a capital ship's ceiling gun showed "Chaingun_roof", the raw
// tail of its class the export labels what it hasn't a name for with. A turret
// without a readable Label gets one from its class; one with a readable one
// keeps it.
void test_turret_labels() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_turret_label_test";
    const auto label_of = [&](const std::string& name, const std::string& label, const std::string& kind = "turret") {
        std::filesystem::create_directories(dir / name);
        std::ofstream(dir / name / (name + ".ini")) << "[vehicle]\nName = " << name << "\nKind = " << kind
                                                    << "\nLabel = " << label << "\nMaxHealth = 50.0\n";
        return load_vehicle_class(dir / name / (name + ".ini")).label;
    };
    CHECK(label_of("tur_bldg_chaingun_roof", "Chaingun_roof") == "Chaingun Turret");
    CHECK(label_of("tur_bldg_spa_imp_chaingun", "Spa_imp_chaingun") == "Chaingun Turret");
    CHECK(label_of("tur_bldg_spa_rep_beam", "Spa_rep_beam") == "Beam Turret");
    CHECK(label_of("tur_bldg_spa_cis_recoilless", "Spa_cis_recoilless") == "Recoilless Cannon");
    CHECK(label_of("rep_bldg_moncal_roundturret", "Moncal_roundturret") == "Mon Calamari Turret");
    CHECK(label_of("imp_bldg_boxturret", "Boxturret") == "Box Turret");
    CHECK(label_of("all_bldg_frigateturret", "Frigateturret") == "Frigate Turret");
    CHECK(label_of("spa1_prop_imp_shipturret", "Imp_shipturret") == "Ship Turret");
    CHECK(label_of("tur_bldg_beam", "Minigun Turret") == "Minigun Turret");  // (already readable: kept)
    CHECK(label_of("tur_bldg_geoturret", "Geonosian Turret") == "Geonosian Turret");
    CHECK(label_of("imp_walk_chaingun_test", "Chaingun_test", "walker") == "Chaingun_test");  // (turrets only)
    // The capital ships' own turrets, when the game's export is here: no raw name left.
    const std::filesystem::path assets = "game/imported_assets/vehicles";
    if (std::filesystem::exists(assets / "tur_bldg_chaingun_roof")) {
        for (const VehicleClass& t : load_world_turrets(assets)) {
            CHECK(t.label.find('_') == std::string::npos && t.label.find(' ') != std::string::npos);
            if (t.name == "tur_bldg_chaingun_roof") CHECK(t.label == "Chaingun Turret");
        }
    }
}

// A turret: it stays where it stands, however it's pushed, and turns to its
// gunner's look at its MaxTurnSpeed.
void test_turret() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_turret_test";
    std::filesystem::create_directories(dir / "test_turret");
    std::ofstream(dir / "test_turret" / "test_turret.ini") << R"([vehicle]
Name = test_turret
Kind = turret
Label = Minigun Turret
MaxHealth = 800.0
MaxTurnSpeed = 2.0
EyePointOffset = 0.0 1.5 1
PitchLimits = -45.0 45.0
YawLimits = -180.0 180.0
Bounds = -1.2 0 -1.2 1.2 1.9 1.9

[weapon]
Name = tur_weap_laser
Projectile = bolt
RoundsPerClip = 0
MaxDamage = 50
PersonScale = 1

[weapon]
Name = tur_weap_beam
Projectile = bolt
WeaponAmmo = 1
RoundsPerClip = 1
ReloadTime = 1.0
MaxDamage = 1000
)";
    const VehicleClass t = load_vehicle_class(dir / "test_turret" / "test_turret.ini");
    CHECK(t.kind == VehicleKind::turret && near(t.turn_rate, 2) && t.loadout.weapons[0]);
    // A turret's gun never runs dry (the beam turret's WeaponAmmo 1 left it
    // one shot): it fires, reloads its clip, and fires again.
    {
        CHECK(t.loadout.weapons[1] && t.loadout.weapons[1]->ammo == 0);
        MoveState gun;
        reset_loadout(gun, t.loadout, CharacterStats{});
        CHECK(gun.combat.weapons[1].rounds == 1 && gun.combat.weapons[1].reserve < 0);
        MoveInput pull;
        pull.weapon = 1;
        pull.buttons = MoveInput::fire;
        int shots = 0;
        for (int i = 0; i < 300; ++i) {
            if (simulate_weapons(gun, pull, t.loadout, dt)) ++shots;
        }
        CHECK(shots >= 3);
    }
    Heightfield flat{101, 1.0, -50, -50, std::vector<float>(101 * 101, 0.0f)};
    World world(flat);
    MoveState state;
    state.position = {3, 0, 4};
    MoveInput input;
    input.forward = 127;
    input.right = 127;
    input.buttons = MoveInput::sprint;
    input.yaw = 1.0f;
    simulate_vehicle(state, input, world, t, dt);
    CHECK(near(state.yaw, 2 * dt, 1e-6));  // turning at 2 rad/s
    for (int i = 0; i < 60; ++i) {
        simulate_vehicle(state, input, world, t, dt);
    }
    CHECK(near(state.yaw, 1.0, 1e-5));
    CHECK(near(state.position.x, 3) && near(state.position.z, 4) && state.velocity.length() == 0);
    std::filesystem::remove_all(dir);
}

// Bug report 168: the dwarf spider droid's beam, as export-vehicle writes it
// (Battlefront's own order: the STAP's cannon on fire, the beam on the
// secondary). The beam is a beam (BeamTime), reaches its ordnance's 500 m
// (bots shoot it at its MaxRange, 150), and the secondary fires it.
void test_beam_weapon() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_beam_test";
    std::filesystem::create_directories(dir / "test_spider");
    std::ofstream(dir / "test_spider" / "test_spider.ini") << R"([vehicle]
Name = test_spider
Kind = walker
MaxHealth = 20000.0
MaxSpeed = 3.0
EyePointOffset = 0.0 8.0 0.0
PitchLimits = -20.0 20.0
YawLimits = -90.0 90.0
Bounds = -7.8 0 -2.1 7.8 12.5 4.5

[weapon]
Name = cis_weap_hover_stap_cannon
Projectile = bolt
ShotDelay = 0.25
HeatPerShot = 0.15
HeatRecoverRate = 0.28
MaxRange = 60
MaxDamage = 250
Velocity = 300
LifeSpan = 2

[weapon]
Name = cis_weap_walk_spider_beam
Projectile = bolt
ShotDelay = 2.0
MaxRange = 150
MaxDamage = 3000
VehicleScale = 0.5
Gravity = 1.0
LifeSpan = 0.75
Velocity = 5000
Gravity = 0
LifeSpan = 0.1000
BeamTime = 0.75
)";
    const VehicleClass spider = load_vehicle_class(dir / "test_spider" / "test_spider.ini");
    std::filesystem::remove_all(dir);
    CHECK(spider.loadout.weapons[0] && spider.loadout.weapons[1]);
    const WeaponDef& cannon = *spider.loadout.weapons[0];
    const WeaponDef& beam = *spider.loadout.weapons[1];
    CHECK(cannon.name == "cis_weap_hover_stap_cannon" && cannon.beam_time == 0 && cannon.ai_range == 0);
    CHECK(beam.name == "cis_weap_walk_spider_beam" && near(beam.beam_time, 0.75) && near(beam.ai_range, 150));
    CHECK(near(beam.bolt_speed * beam.bolt_life, 500, 1e-6) && beam.bolt_gravity == 0 && near(beam.damage, 3000));

    // The secondary button fires the beam (slot 1), from the spider.
    Heightfield flat{101, 1.0, -50, -50, std::vector<float>(101 * 101, 0.0f)};
    World world(flat);
    MoveState driven;
    driven.vehicle = 0;
    reset_loadout(driven, spider.loadout, CharacterStats{});
    MoveInput press;
    press.sequence = 1;
    press.yaw = driven.yaw;
    press.buttons = MoveInput::secondary;
    const std::vector<VehicleClass> classes{spider};
    const auto shot = simulate_character(driven, press, true, world, Loadout{}, CharacterStats{}, dt, classes);
    CHECK(shot.has_value() && shot->weapon == 1 && (shot->origin - vehicle_muzzle(driven, spider)).length() < 1e-9);
}

// Each of a vehicle's weapons keeps its own refire timer, as in Battlefront
// II: the spider's beam (one shot every 2 s) doesn't hold its cannon (every
// 0.25 s) back, the cannon doesn't hold the beam back, and switching to a
// weapon doesn't skip what's left of its own wait. Held together, both
// buttons fire both: the beam whenever it's ready, the cannon in between.
void test_vehicle_weapons_own_refire() {
    VehicleClass spider;
    spider.name = "test_spider";
    spider.kind = VehicleKind::walker;
    spider.yaw_min = spider.pitch_min = -1;
    spider.yaw_max = spider.pitch_max = 1;
    WeaponDef cannon;
    cannon.name = "cannon";
    cannon.shot_delay = 0.25;
    cannon.rounds_per_clip = 0;
    cannon.ammo = 0;
    cannon.heat_per_shot = 0.15;
    cannon.heat_recover_rate = 0.28;
    cannon.heat_threshold = 0.05;
    WeaponDef beam = cannon;
    beam.name = "beam";
    beam.shot_delay = 2.0;
    beam.heat_per_shot = beam.heat_recover_rate = beam.heat_threshold = 0;
    spider.loadout.weapons = {cannon, beam, std::nullopt};
    const std::vector<VehicleClass> classes{spider};
    Heightfield flat{101, 1.0, -50, -50, std::vector<float>(101 * 101, 0.0f)};
    World world(flat);
    MoveState state;
    state.vehicle = 0;
    reset_loadout(state, spider.loadout, CharacterStats{});
    uint32_t sequence = 0;
    // One tick with these buttons: the slot fired, or -1.
    const auto tick = [&](uint8_t buttons) {
        MoveInput input;
        input.sequence = ++sequence;
        input.yaw = state.yaw;
        input.buttons = buttons;
        const auto shot = simulate_character(state, input, true, world, Loadout{}, CharacterStats{}, dt, classes);
        return shot ? shot->weapon : -1;
    };
    // The beam, then the cannon at once and every 0.25 s for the next second.
    CHECK(tick(MoveInput::secondary) == 1);
    int cannon_shots = 0;
    for (int i = 0; i < 30; ++i) cannon_shots += tick(MoveInput::fire) == 0;
    CHECK(cannon_shots == 4);
    // The beam again: not till 2 s after it last fired, though the cannon
    // has been in hand since.
    int waited = 0;
    while (tick(MoveInput::secondary) != 1 && waited < 120) ++waited;
    CHECK(waited >= 28 && waited <= 30);  // the 31st tick, 2 s (60 ticks) after the first: 1 + 30 + 29
    // The cannon at once after the beam, and the beam at once after the cannon.
    CHECK(tick(MoveInput::fire) == 0);
    for (int i = 0; i < 70; ++i) tick(0);
    CHECK(tick(MoveInput::fire) == 0);
    CHECK(tick(MoveInput::secondary) == 1);
    // Both held for 3 s (the cannon cooled first): the beam every 2 s, the
    // cannon every 0.25 s round it.
    for (int i = 0; i < 120; ++i) tick(0);
    CHECK(state.combat.weapons[0].heat == 0 && !state.combat.weapons[0].overheated);
    int beams = 0;
    cannon_shots = 0;
    for (int i = 0; i < 90; ++i) {
        const int fired = tick(MoveInput::fire | MoveInput::secondary);
        beams += fired == 1;
        cannon_shots += fired == 0;
    }
    CHECK(beams == 2);
    CHECK(cannon_shots >= 10);

    // Each at Battlefront II's rate exactly (bug report 213's follow-up),
    // the part of a tick a shot was late by carried to the next: the cannon
    // (heat off) 24 shots in 6 s, 7.5 ticks apart, and the beam held alone
    // every 60 ticks. (Rounded up to whole ticks and one more, it was 23 and
    // every 61.)
    spider.loadout.weapons[0]->heat_per_shot = 0;
    const std::vector<VehicleClass> cool{spider};
    MoveState fresh;
    fresh.vehicle = 0;
    reset_loadout(fresh, spider.loadout, CharacterStats{});
    const auto fire = [&](uint8_t buttons) {
        MoveInput input;
        input.sequence = ++sequence;
        input.yaw = fresh.yaw;
        input.buttons = buttons;
        const auto shot = simulate_character(fresh, input, true, world, Loadout{}, CharacterStats{}, dt, cool);
        return shot ? shot->weapon : -1;
    };
    cannon_shots = 0;
    for (int i = 0; i < 180; ++i) cannon_shots += fire(MoveInput::fire) == 0;
    CHECK(cannon_shots == 24);
    std::vector<int> beam_ticks;
    for (int i = 0; i < 181; ++i) {
        if (fire(MoveInput::secondary) == 1) beam_ticks.push_back(i);
    }
    CHECK(beam_ticks.size() == 4 && beam_ticks[1] - beam_ticks[0] == 60 && beam_ticks[3] - beam_ticks[2] == 60);
}

// A flyer: landed, it lifts off with the jump button (not the throttle),
// flies at its speeds where it's pointed, climbs with its nose up, stays off
// the ground, and lands low, slow and level with the throttle back, or with
// the landing (crouch) button.
void test_flyer() {
    VehicleClass v;
    v.kind = VehicleKind::flyer;
    v.min_speed = 15;
    v.max_speed = v.forward_speed = 55;
    v.acceleration = 20;
    v.turn_rate = 1;
    v.pitch_rate = 1;
    v.takeoff_height = 2.5;
    v.takeoff_time = 1;
    v.landed_height = 0.5;
    v.bounds_min = {-2, 0, -3};
    v.bounds_max = {2, 1.5, 3};
    Heightfield flat{401, 1.0, -200, -200, std::vector<float>(401 * 401, 0.0f)};
    World world(flat);
    MoveState state;
    state.grounded = true;
    MoveInput idle;
    simulate_vehicle(state, idle, world, v, dt);
    CHECK(state.grounded && near(state.position.y, 0.5) && state.velocity.length() == 0);
    // Throttle alone: it stays down. Taking off: up and away, speeding to its top.
    MoveInput throttle;
    throttle.forward = 127;
    for (int i = 0; i < 60; ++i) simulate_vehicle(state, throttle, world, v, dt);
    CHECK(state.grounded && near(state.position.y, 0.5));
    throttle.buttons = MoveInput::jump;
    for (int i = 0; i < 4 * 60; ++i) simulate_vehicle(state, throttle, world, v, dt);
    CHECK(!state.grounded && near(state.velocity.length(), 55, 1e-3) && state.position.z < -100);
    CHECK(state.position.y >= 2.5 - 1e-6);
    // Nose up: it climbs.
    MoveInput climb = throttle;
    climb.pitch = 0.5f;
    const double before = state.position.y;
    for (int i = 0; i < 2 * 60; ++i) simulate_vehicle(state, climb, world, v, dt);
    CHECK(state.position.y > before + 20 && near(state.pitch, 0.5, 1e-5));
    // Nose down, throttle back: it comes down to skim, slows, and lands.
    MoveInput down;
    down.forward = -127;
    down.pitch = -0.6f;
    for (int i = 0; i < 20 * 60 && !state.grounded; ++i) {
        if (state.position.y < 4) down.pitch = 0;
        simulate_vehicle(state, down, world, v, dt);
    }
    CHECK(state.grounded && near(state.position.y, 0.5) && state.velocity.length() == 0);
    // Up again; then the landing button, at speed a little over the ground.
    for (int i = 0; i < 3 * 60; ++i) simulate_vehicle(state, throttle, world, v, dt);
    CHECK(!state.grounded);
    MoveInput land;
    land.forward = 127;
    land.buttons = MoveInput::crouch;
    for (int i = 0; i < 10 * 60 && !state.grounded; ++i) simulate_vehicle(state, land, world, v, dt);
    CHECK(state.grounded && near(state.position.y, 0.5) && state.velocity.length() == 0);
    // Left in the air, 120 m up at 55 m/s: it doesn't fly on at MinSpeed (a
    // ship got out of on Tatooine cruised off), it slows, falls and settles
    // within a few seconds and a hundred meters or so.
    MoveState empty;
    empty.position = {0, 120, 0};
    empty.velocity = {0, 0, -55};
    empty.pitch = 0.3f;
    empty.grounded = false;
    int ticks = 0;
    double fastest_fall = 0;
    for (; ticks < 30 * 60 && !empty.grounded; ++ticks) {
        settle_empty_flyer(empty, world, v, dt);
        fastest_fall = std::max(fastest_fall, -empty.velocity.y);
    }
    CHECK(empty.grounded && near(empty.position.y, 0.5) && empty.velocity.length() == 0);
    CHECK(ticks < 15 * 60 && empty.position.z > -120 && near(empty.pitch, 0.0f));
    CHECK(fastest_fall <= empty_flyer_fall + 1e-6);
}

// Bug report 323: a flyer landed on a slope lies with it, its yaw its own:
// pitched and banked to the ground under its nose, tail and sides, none of
// them in the ground and none far over it; at most max_landed_tilt on
// ground steeper than that, its lowest point on it; level on the flat.
// It comes down onto a slope and lifts off it levelling out, never snapping
// and never into the ground, and its pilot gets out beside it on the slope.
void test_flyer_lands_on_slope() {
    VehicleClass v;
    v.kind = VehicleKind::flyer;
    v.min_speed = 15;
    v.max_speed = v.forward_speed = 55;
    v.acceleration = 20;
    v.turn_rate = 1;
    v.pitch_rate = 1;
    v.takeoff_height = 2.5;
    v.takeoff_time = 1;
    v.landed_height = 0.5;
    v.bounds_min = {-5, -0.5, -6};  // (off its middle: a longer tail)
    v.bounds_max = {5, 1.5, 4};
    const double yaw = 0.7;
    const Vec3 forward{-std::sin(yaw), 0, -std::cos(yaw)}, left{-std::cos(yaw), 0, std::sin(yaw)};
    // A plane: `along` up its nose's way, `across` up its left side's.
    auto plane = [&](double along, double across) {
        std::vector<float> heights;
        for (int row = 0; row < 201; ++row) {
            for (int column = 0; column < 201; ++column) {
                const double x = 100.0 - column, z = -100.0 + row;  // (game x runs opposite to the columns)
                heights.push_back(float(20 + along * (x * forward.x + z * forward.z) +
                                        across * (x * left.x + z * left.z)));
            }
        }
        return Heightfield{201, 1.0, -100, -100, std::move(heights)};
    };
    // How far its landing points are over the ground: the lowest and highest.
    auto gaps = [&](const Heightfield& ground, const MoveState& s) {
        std::pair<double, double> out{1e9, -1e9};
        for (const Vec3& local : landed_contacts(v)) {
            const Vec3 at = vehicle_to_world(s.position, s.yaw, s.pitch, s.roll, local);
            const double gap = at.y - ground.height_at(at.x, at.z);
            out = {std::min(out.first, gap), std::max(out.second, gap)};
        }
        return out;
    };
    auto tilt = [](const MoveState& s) {
        return std::acos(std::cos(double(s.pitch)) * std::cos(double(s.roll)));
    };
    MoveInput idle;
    idle.yaw = float(yaw);
    // Set down at its landed height over the ground under its middle (as a
    // spawn puts it), it turns to lie as the ground does within a second,
    // never into it on the way.
    struct Case {
        double along, across;
    };
    for (const Case c : {Case{0, 0}, Case{0.2, 0}, Case{0, 0.3}, Case{-0.15, 0.25}, Case{0.5, -0.5}}) {
        const Heightfield ground = plane(c.along, c.across);
        World world(ground);
        MoveState state;
        state.yaw = float(yaw);
        state.position = {12, ground.height_at(12, -7) + v.landed_height, -7};
        state.grounded = true;
        bool sank = false;
        for (int i = 0; i < 45; ++i) {
            simulate_vehicle(state, idle, world, v, dt);
            sank = sank || gaps(ground, state).first < -1e-6;
        }
        CHECK(!sank && state.grounded && state.velocity.length() == 0);
        CHECK(near(state.position.x, 12) && near(state.position.z, -7) && near(state.yaw, yaw, 1e-6));
        const auto [low, high] = gaps(ground, state);
        CHECK(low > -1e-6 && low < 1e-3);  // touching
        if (std::hypot(c.along, c.across) * 1.0 < std::tan(max_landed_tilt)) {
            // Within its tilt: lying on it, every landing point on the ground.
            CHECK(high < 0.02);
            if (c.across == 0) CHECK(near(state.pitch, std::atan(c.along), 1e-3) && near(state.roll, 0, 1e-3));
            if (c.along == 0) CHECK(near(state.roll, std::atan(c.across), 1e-3) && near(state.pitch, 0, 1e-3));
            if (c.along != 0 && c.across != 0) CHECK(state.pitch < 0 && state.roll > 0);
        } else {
            // Steeper (35 degrees, up ahead and to its right): tilted the
            // most, its lowest point on the ground, the rest over it.
            CHECK(near(tilt(state), max_landed_tilt, 2e-3) && state.pitch > 0 && state.roll < 0);
            CHECK(high > 0.3);
        }
        // set_landed puts it there at once (a summon), as landed_rest has it.
        MoveState summoned;
        summoned.yaw = float(yaw);
        summoned.position = {12, ground.height_at(12, -7) + v.landed_height, -7};
        set_landed(summoned, world, v);
        const LandedRest rest = landed_rest(world, v, summoned.position, yaw);
        CHECK(near(summoned.pitch, state.pitch, 1e-4) && near(summoned.roll, state.roll, 1e-4));
        CHECK(near(summoned.position.y, state.position.y, 1e-4) && near(rest.y, summoned.position.y, 1e-4));
        CHECK(near(rest.pitch, summoned.pitch, 1e-4) && near(rest.roll, summoned.roll, 1e-4));
    }
    {
        // On the flat it's as it always was: level at its landed height.
        const Heightfield ground = plane(0, 0);
        World world(ground);
        MoveState state;
        state.yaw = float(yaw);
        state.position = {0, 20.5, 0};
        set_landed(state, world, v);
        CHECK(near(state.position.y, 20.5) && state.pitch == 0 && state.roll == 0);
    }
    {
        // Its nose over a mesa's foot, the face 30 m up: a wall, not ground
        // to lie on. Level on the ground under its middle, as before.
        std::vector<float> heights;
        for (int row = 0; row < 201; ++row) {
            for (int column = 0; column < 201; ++column) heights.push_back(-100.0 + row <= -60 ? 30.0f : 0.0f);
        }
        const Heightfield mesa{201, 1.0, -100, -100, std::move(heights)};
        World world(mesa);
        MoveState state;
        state.position = {0, 0.5, -58};  // (its nose 4 m on, over the top)
        set_landed(state, world, v);
        CHECK(near(state.position.y, 0.5) && state.pitch == 0 && state.roll == 0);
    }
    // Landing on a slope (the landing button, a little over it at speed):
    // it turns to the ground as it comes down and touches down on it, none
    // of it ever in it.
    const Heightfield slope = plane(0.15, -0.3);
    World world(slope);
    MoveState state;
    state.yaw = float(yaw);
    state.position = {0, slope.height_at(0, 0) + 8, 0};
    state.velocity = forward * 20;
    state.grounded = false;
    MoveInput land = idle;
    land.buttons = MoveInput::crouch;
    bool sank = false;
    for (int i = 0; i < 10 * 60 && !state.grounded; ++i) {
        simulate_vehicle(state, land, world, v, dt);
        sank = sank || gaps(slope, state).first < -1e-6;
    }
    CHECK(state.grounded && !sank);
    for (int i = 0; i < 30; ++i) {
        simulate_vehicle(state, idle, world, v, dt);
        sank = sank || gaps(slope, state).first < -1e-6;
    }
    CHECK(!sank && state.pitch > 0.1 && state.roll < -0.2 && gaps(slope, state).second < 0.02);
    // Its pilot gets out on its left, the uphill side (not under it), on the
    // ground there.
    const MoveParams body;
    {
        MoveState across = state;
        across.position = {0, 0, 0};
        const Heightfield side_slope = plane(0, 0.45);  // (24 degrees: its left 5.8 m out is 2.6 m up)
        World side_world(side_slope);
        across.position.y = side_slope.height_at(0, 0) + v.landed_height;
        set_landed(across, side_world, v);
        const Vec3 out = vehicle_exit(side_world, across, v, body);
        const Vec3 off = out - across.position;
        CHECK(off.x * left.x + off.z * left.z > v.bounds_max.x && near(out.y, side_slope.height_at(out.x, out.z), 1e-6));
        // ...and gets back in from there (its box tilted as it lies).
        CHECK(distance_to_vehicle(out + Vec3{0, 1.0, 0}, across.position, across.yaw, v, across.pitch, across.roll) <
              2.0);
    }
    // Taking off from it: up and level, never a snap and never into the
    // ground, away level.
    MoveInput up = idle;
    up.buttons = MoveInput::jump;
    double fastest = 0;
    for (int i = 0; i < 2 * 60; ++i) {
        const MoveState was = state;
        simulate_vehicle(state, up, world, v, dt);
        fastest = std::max({fastest, std::abs(double(state.pitch) - was.pitch), std::abs(double(state.roll) - was.roll)});
        sank = sank || gaps(slope, state).first < -1e-6;
    }
    CHECK(!state.grounded && !sank && std::hypot(state.velocity.x, state.velocity.z) > 10);
    CHECK(fastest <= std::max(max_landed_tilt / v.takeoff_time, 2.5) * dt + 1e-6);
    CHECK(std::abs(state.pitch) < 0.01 && std::abs(state.roll) < 0.01);
}

// Stage 11: the snowspeeder's tow cable. Its rear gunner harpoons an enemy
// AT-AT in reach while it flies; the pilot circles the walker; wound round
// its legs enough times, the walker falls. Too far, the cable snaps.
void test_tow_cable() {
    VehicleClass speeder;
    speeder.name = "test_snowspeeder";
    speeder.label = "Snowspeeder";
    speeder.kind = VehicleKind::flyer;
    speeder.max_health = 1400;
    speeder.min_speed = 15;
    speeder.max_speed = speeder.forward_speed = 30;
    speeder.acceleration = 20;
    speeder.turn_rate = 1.2;
    speeder.pitch_rate = 1;
    speeder.bounds_min = {-2, 0, -3};
    speeder.bounds_max = {2, 1.5, 3};
    speeder.loadout.weapons = {std::nullopt, std::nullopt, std::nullopt};
    VehicleSeat rear;
    rear.name = "TURRET";
    rear.tow_lock_range = 70;
    rear.tow_lock_time = 0.4;
    WeaponDef harpoon;
    harpoon.name = "test_harpoon";
    harpoon.rounds_per_clip = 20;
    harpoon.shot_delay = 3;
    rear.loadout.weapons = {harpoon, std::nullopt, std::nullopt};
    speeder.seats = {rear};
    VehicleClass atat;
    atat.name = "test_walk_atat";
    atat.label = "AT-AT";
    atat.kind = VehicleKind::walker;
    atat.max_health = 9000;
    atat.forward_speed = 0;
    atat.bounds_min = {-4, 0, -9};
    atat.bounds_max = {4, 20, 9};
    CHECK(towable(atat) && !towable(speeder));

    Battlefield field;
    field.teams[0] = {"Empire", {Loadout{}}, "imp"};
    field.teams[1] = {"Rebellion", {Loadout{}}, "all"};
    field.min_x = field.min_z = -190;
    field.max_x = field.max_z = 190;
    field.posts = {{.name = "Snowfield", .position = {0, 0, -100}, .owner = 0},
                   {.name = "Echo Base", .position = {0, 0, 100}, .owner = 1}};
    field.warmup = 200;
    field.vehicles = {speeder, atat};
    VehicleSpawn speeder_spawn{.name = "speeder", .position = {0, 0, 90}, .post = 1, .vehicle = {-1, 0}};
    VehicleSpawn walker_spawn{.name = "walker", .position = {0, 0, 0}, .post = 0, .vehicle = {1, -1}};
    field.vehicle_spawns = {speeder_spawn, walker_spawn};
    Field f(field);
    // As a hub's battle admits its players: on the side they were sent for.
    f.server->admit = [](const std::string&, uint64_t, int asked) -> std::optional<GameServer::Admission> {
        return GameServer::Admission{asked >= 0 ? asked : 0};
    };
    GameClient& empire = f.join("empire", 0);  // holds the snowfield: the walker is the Empire's
    GameClient& a = f.join("pilot", 1);        // the Rebellion's pilot
    GameClient& c = f.join("gunner", 1);       // and rear gunner
    f.run(0.3);
    CHECK(empire.self().team == 0 && a.self().team == 1 && c.self().team == 1);
    a.request_spawn(0, 1);
    c.request_spawn(0, 1);
    f.run(0.5);
    const auto find_vehicle = [&](GameClient& who, uint8_t cls) -> const net::VehicleState* {
        for (const net::VehicleState& v : who.vehicles()) {
            if (v.vehicle == cls) return &v;
        }
        return nullptr;
    };
    const net::VehicleState* sv = find_vehicle(a, 0);
    CHECK(sv != nullptr && find_vehicle(a, 1) != nullptr);
    if (sv == nullptr) return;
    const Vec3 at = sv->position;
    const auto walk_to = [&](GameClient& who, Vec3 to) {
        const Vec3 d = to - who.predicted().position;
        return GameClient::Controls{.forward = std::hypot(d.x, d.z) > 1.5 ? 1.0 : 0.0, .yaw = std::atan2(-d.x, -d.z)};
    };
    f.run(4, [&] {
        a.set_input(walk_to(a, at));
        c.set_input(walk_to(c, at));
    });
    f.run(0.1, [&] { a.set_input({.use = true}); });
    f.run(0.2, [&] { a.set_input({}); });
    f.run(0.1, [&] { c.set_input({.use = true}); });
    f.run(0.3, [&] { c.set_input({}); });
    CHECK(a.self().state.seat == 0 && a.self().state.vehicle == 0 && c.self().state.seat == 1);
    // Fired on the ground: nothing.
    f.run(0.2, [&] { c.set_input({.fire = true}); });
    f.run(0.2, [&] { c.set_input({}); });
    CHECK(find_vehicle(a, 0) && find_vehicle(a, 0)->towing == 0);
    // Up and toward the walker (at the origin), then the harpoon.
    const auto fly_toward = [&](Vec3 to, double throttle) {
        const net::VehicleState* v = find_vehicle(a, 0);
        const Vec3 from = v ? v->position : Vec3{};
        const Vec3 d = to - from;
        return GameClient::Controls{.forward = throttle, .yaw = std::atan2(-d.x, -d.z), .jump = throttle > 0};
    };
    f.run(3, [&] { a.set_input(fly_toward({0, 0, 0}, 1)); });
    const net::VehicleState* flying = find_vehicle(a, 0);
    CHECK(flying && !(flying->flags & net::VehicleState::flag_grounded));
    CHECK(flying && (flying->position - Vec3{}).length() < 70);
    f.run(0.2, [&] {
        a.set_input(fly_toward({0, 0, 0}, 0));
        c.set_input({.fire = true});
    });
    f.run(0.2, [&] { c.set_input({}); });
    const net::VehicleState* walker = find_vehicle(a, 1);
    flying = find_vehicle(a, 0);
    CHECK(flying && walker && flying->towing == walker->id);
    // Circle it: steer along the tangent, held about 30 m out.
    float wraps = 0;
    bool fell = false;
    f.run(40, [&] {
        const net::VehicleState* v = find_vehicle(a, 0);
        const net::VehicleState* w = find_vehicle(a, 1);
        if (v == nullptr || w == nullptr) return;
        fell |= !w->alive;
        wraps = std::max(wraps, v->tow_wraps);
        const Vec3 r = v->position - w->position;
        const double radius = std::hypot(r.x, r.z);
        // Tangent (counterclockwise seen from above) plus a pull to 30 m.
        Vec3 tangent{-r.z, 0, r.x};
        tangent = tangent * (1.0 / std::max(1e-6, radius));
        const Vec3 inward = r * (-(radius - 30) / std::max(1e-6, radius) * 0.05);
        const Vec3 d = tangent + inward;
        a.set_input({.forward = 0, .yaw = std::atan2(-d.x, -d.z)});
    });
    CHECK(wraps >= 2.0f);
    CHECK(fell);
    flying = find_vehicle(a, 0);
    CHECK(flying && flying->towing == 0);
    CHECK(c.self().kills >= 0);
}

std::filesystem::path repo_root() {
    auto p = std::filesystem::current_path();
    while (!p.empty() && !std::filesystem::exists(p / "game" / "vehicles")) {
        const auto parent = p.parent_path();
        if (parent == p) break;
        p = parent;
    }
    return p;
}

// A battlefield's own [vehicle_spawn]s (its Vehicles file), beside its map's:
// Geonosis' gunships and starfighters, each at its side's post, its side's.
void test_battlefield_vehicle_spawns() {
    const auto root = repo_root();
    if (!std::filesystem::exists(root / "game" / "imported_assets" / "vehicles" / "rep_fly_gunship")) {
        std::printf("battlefield vehicle spawns: skipped (no exported vehicles)\n");
        return;
    }
    const Battlefield field = load_battlefield(root / "game" / "battlefields" / "geonosis.ini");
    const auto count = [&](const char* name, int team, bool own_side_only = true) {
        int n = 0;
        for (const VehicleSpawn& spawn : field.vehicle_spawns) {
            const int v = spawn.vehicle[size_t(team)];
            if (v >= 0 && field.vehicles[size_t(v)].name == name) {
                ++n;
                if (own_side_only) CHECK(spawn.post >= 0 && spawn.vehicle[size_t(1 - team)] < 0);  // its side's only
            }
        }
        return n;
    };
    size_t republic = 0;
    while (republic < field.teams.size() && field.teams[republic].name != "Republic") ++republic;
    CHECK(republic < 2);
    if (republic >= 2) return;
    const int rep = int(republic), cis = 1 - rep;
    CHECK(count("rep_fly_gunship", rep) == 2);
    CHECK(count("rep_fly_anakinstarfighter_sc", rep) == 1);
    CHECK(count("cis_fly_droidfighter_sc", cis) == 2);
    CHECK(count("cis_fly_tridroidfighter", cis) == 1);
    CHECK(count("rep_walk_atte", rep, false) >= 1);  // the map's own still there (whoever holds its post)
    std::printf("battlefield vehicle spawns: %zu spawns, %zu classes\n", field.vehicle_spawns.size(),
                field.vehicles.size());
}

// The eras Battlefront never fought on Hoth, Endor and Geonosis (the owner,
// 2026-12-28: "add geonosis and make all four work for both sets of
// factions"): each battlefield's VehicleSwap lines put that era's vehicles
// on the map's own spawns, in the same places, for the side in that part;
// nothing of the other era is left on them.
void test_vehicle_swaps() {
    const auto root = repo_root();
    if (!std::filesystem::exists(root / "game" / "imported_assets" / "vehicles" / "cis_walk_spider")) {
        std::printf("vehicle swaps: skipped (no exported vehicles)\n");
        return;
    }
    struct Want {
        const char* name;
        const char* team;
        int count;
    };
    struct Case {
        const char* file;
        std::vector<Want> wants;
        std::vector<const char*> gone;  // the other era's sides: none of their classes on a ground spawn
    };
    const std::vector<Case> cases{
        {"hoth_cw.ini",
         {{"cis_walk_spider", "Separatists", 2}, {"cis_hover_aat", "Separatists", 2}, {"rep_fly_vwing", "Republic", 4},
          {"rep_hover_barcspeeder", "Republic", 3}, {"tur_bldg_hoth_dishturret", "Republic", 1}},
         {"imp_", "all_"}},
        {"endor_cw.ini",
         {{"rep_hover_barcspeeder", "Republic", 3}, {"cis_hover_stap", "Separatists", 3}, {"cis_hover_aat", "Separatists", 3}},
         {"imp_", "all_"}},
        {"geonosis_gcw.ini",
         {{"imp_hover_fightertank", "Empire", 3}, {"imp_walk_atat", "Empire", 1}, {"imp_hover_speederbike", "Rebellion", 2},
          {"all_hover_combatspeeder", "Rebellion", 3}, {"imp_fly_tiebomber_sc", "Empire", 2}, {"all_fly_xwing_sc", "Rebellion", 2}},
         {"rep_", "cis_"}},
    };
    for (const Case& c : cases) {
        const Battlefield field = load_battlefield(root / "game" / "battlefields" / c.file);
        for (const Want& w : c.wants) {
            const int team = field.teams[0].name == w.team ? 0 : field.teams[1].name == w.team ? 1 : -1;
            CHECK(team >= 0);
            if (team < 0) continue;
            int n = 0;
            for (const VehicleSpawn& spawn : field.vehicle_spawns) {
                const int v = spawn.vehicle[size_t(team)];
                if (v >= 0 && field.vehicles[size_t(v)].name == w.name) ++n;
            }
            if (n < w.count) std::printf("FAIL %s: %d of %s's %s, wanted %d\n", c.file, n, w.team, w.name, w.count);
            CHECK(n >= w.count);
        }
        for (const VehicleSpawn& spawn : field.vehicle_spawns) {
            for (const int v : spawn.vehicle) {
                if (v < 0 || field.vehicles[size_t(v)].kind == VehicleKind::turret) continue;
                const std::string& name = field.vehicles[size_t(v)].name;
                for (const char* prefix : c.gone) {
                    if (name.rfind(prefix, 0) == 0) std::printf("FAIL %s: %s at spawn %s\n", c.file, name.c_str(), spawn.name.c_str());
                    CHECK(name.rfind(prefix, 0) != 0);
                }
            }
        }
        // Every mode's layer too (their spawns are read again).
        for (const GameMode mode : field.modes) {
            if (mode == GameMode::conquest || mode == GameMode::orbital_assault) continue;
            const Battlefield other = load_battlefield(root / "game" / "battlefields" / c.file, mode);
            for (const VehicleSpawn& spawn : other.vehicle_spawns) {
                for (const int v : spawn.vehicle) {
                    if (v < 0 || other.vehicles[size_t(v)].kind == VehicleKind::turret) continue;
                    for (const char* prefix : c.gone) CHECK(other.vehicles[size_t(v)].name.rfind(prefix, 0) != 0);
                }
            }
        }
        std::printf("vehicle swaps: %s, %zu spawns\n", c.file, field.vehicle_spawns.size());
    }
}

// Eyvarr Kresh (2026-12-27): he "cant fire lasers while turning right in his
// ship", his new Z-95. A flyer leans into its turns, its lean kept in
// MoveState::roll (positive turning right), and that read as a dodge roll,
// which holds fire: no starfighter fired while it leaned right. Every way of
// turning, either way, at the whole or a part of its turn rate, fires as
// flying straight does: the look off to a side (the mouse's; a stick's and
// the look keys' turn the look the same way), the strafe keys' lean, and
// both together. A plain flyer always; the Z-95, the TIE/In, Battlefront's
// X-wing and TIE fighter where the game's export is here.
void test_flyer_fires_turning() {
    // On foot a roll is still a roll; riding, `roll` is the vehicle's bank.
    MoveState dodging;
    dodging.roll = 0.5f;
    CHECK(dodging.rolling());
    dodging.vehicle = 0;
    CHECK(!dodging.rolling());

    VehicleClass plain;
    plain.name = "test_fighter";
    plain.kind = VehicleKind::flyer;
    plain.min_speed = 30;
    plain.max_speed = plain.forward_speed = 90;
    plain.acceleration = 30;
    plain.turn_rate = 1.5;
    plain.pitch_rate = 1.5;
    plain.yaw_min = plain.pitch_min = -0.2;
    plain.yaw_max = plain.pitch_max = 0.2;
    plain.bounds_min = {-4, -1, -4};
    plain.bounds_max = {4, 1.5, 6};
    WeaponDef laser;
    laser.name = "test_laser";
    laser.shot_delay = 0.2;
    laser.rounds_per_clip = 0;
    laser.ammo = 0;
    plain.loadout.weapons = {laser, std::nullopt, std::nullopt};
    std::vector<VehicleClass> ships{plain};
    const auto root = repo_root();
    const auto exported = root / "game" / "imported_assets" / "vehicles";
    if (std::filesystem::exists(exported / "all_fly_xwing_sc" / "all_fly_xwing_sc.ini") &&
        std::filesystem::exists(exported / "imp_fly_tiefighter_sc" / "imp_fly_tiefighter_sc.ini")) {
        for (const VehicleClass& c : load_vehicle_classes(root / "game" / "vehicles")) {
            if (c.name == "swg_ship_z95" || c.name == "swg_ship_tie_in") ships.push_back(c);
        }
        ships.push_back(load_vehicle_class(exported / "all_fly_xwing_sc" / "all_fly_xwing_sc.ini"));
        ships.push_back(load_vehicle_class(exported / "imp_fly_tiefighter_sc" / "imp_fly_tiefighter_sc.ini"));
        CHECK(ships.size() == 5);
    } else {
        std::printf("flyer fires turning: no exported ships here, the plain flyer only\n");
    }
    // How far off the nose the look is held (+ left, as yaw turns), and the strafe keys.
    struct Turn {
        const char* name;
        double look;
        int8_t right;
    };
    const Turn turns[] = {
        {"straight", 0, 0},
        {"look right", -1.5, 0},
        {"look left", 1.5, 0},
        {"look a little right", -0.12, 0},
        {"look a little left", 0.12, 0},
        {"keys right", 0, 127},
        {"keys left", 0, -127},
        {"keys a little right", 0, 40},
        {"look and keys right", -1.5, 127},
        {"look and keys left", 1.5, -127},
        {"look right, keys left", -1.5, -127},
        {"look left, keys right", 1.5, 127},
    };
    Heightfield flat{401, 4.0, -800, -800, std::vector<float>(401 * 401, 0.0f)};
    World world(flat);
    for (const VehicleClass& ship : ships) {
        CHECK(ship.loadout.weapons[0].has_value());
        const std::vector<VehicleClass> classes{ship};
        int straight = -1;
        double right_lean = 0, left_lean = 0;
        for (const Turn& turn : turns) {
            MoveState state;
            state.vehicle = 0;
            state.position = {0, 300, 0};
            state.velocity = {0, 0, -ship.min_speed};
            state.grounded = false;
            reset_loadout(state, ship.loadout, CharacterStats{});
            int shots = 0;
            for (int i = 0; i < int(4 / dt); ++i) {
                MoveInput input;
                input.sequence = uint32_t(i + 1);
                input.forward = 127;
                input.right = turn.right;
                input.yaw = float(double(state.yaw) + turn.look);
                input.buttons = MoveInput::fire;
                if (simulate_character(state, input, true, world, Loadout{}, CharacterStats{}, dt, classes)) ++shots;
                right_lean = std::max(right_lean, double(state.roll));
                left_lean = std::min(left_lean, double(state.roll));
            }
            if (straight < 0) straight = shots;
            if (shots != straight || shots == 0) {
                std::printf("flyer fires turning: %s, %s: %d shots, %d flying straight\n", ship.name.c_str(),
                            turn.name, shots, straight);
            }
            CHECK(shots > 0 && shots == straight);
        }
        CHECK(right_lean > 0.2 && left_lean < -0.2);  // (it leaned both ways)
    }
}

// Bug report 194: the exported Hailfire and snail tank carry their wheels
// (export-vehicle 11): the Hailfire's hoops scroll their own meshes' textures
// round them, against each other as it turns; the snail tank's treads scroll
// theirs along them, found by its tread texture (they're in its skinned body).
void test_exported_wheels() {
    const auto root = repo_root();
    const auto vehicles = root / "game" / "imported_assets" / "vehicles";
    if (!std::filesystem::exists(vehicles / "cis_tread_hailfire" / "cis_tread_hailfire.ini") ||
        !std::filesystem::exists(vehicles / "cis_tread_snailtank" / "cis_tread_snailtank.ini")) {
        std::printf("exported wheels: skipped (no exported vehicles)\n");
        return;
    }
    const VehicleClass hailfire = load_vehicle_class(vehicles / "cis_tread_hailfire" / "cis_tread_hailfire.ini");
    if (hailfire.wheels.empty()) {
        std::printf("exported wheels: the Hailfire was exported before export-vehicle 11; run "
                    "tools/assets/rebuild_imported_assets.py\n");
    }
    CHECK(hailfire.wheels.size() == 2);
    if (hailfire.wheels.size() == 2) {
        CHECK(hailfire.wheels[0].node == "wheel_left" && near(hailfire.wheels[0].veloc_to_u, 0.4) &&
              near(hailfire.wheels[0].omega_to_u, -1.1));
        CHECK(hailfire.wheels[1].node == "wheel_right" && near(hailfire.wheels[1].veloc_to_u, 0.4) &&
              near(hailfire.wheels[1].omega_to_u, 1.1));
        CHECK(hailfire.wheels[0].materials == std::vector<std::string>{"cis_tread_hailfire_wheel"});
    }
    const VehicleClass snail = load_vehicle_class(vehicles / "cis_tread_snailtank" / "cis_tread_snailtank.ini");
    CHECK(snail.wheels.size() == 1);
    if (snail.wheels.size() == 1) {
        CHECK(snail.wheels[0].node == "cis_tank_tread_tracks" && near(snail.wheels[0].veloc_to_v, -0.8333333, 1e-4) &&
              snail.wheels[0].veloc_to_u == 0 && snail.wheels[0].omega_to_v == 0);
        CHECK(snail.wheels[0].materials == std::vector<std::string>{"cis_tread_tank_track"});
    }
    // Every other (the AAT, the fighter tanks, the walkers): none.
    if (std::filesystem::exists(vehicles / "cis_hover_aat" / "cis_hover_aat.ini")) {
        CHECK(load_vehicle_class(vehicles / "cis_hover_aat" / "cis_hover_aat.ini").wheels.empty());
    }
}

// In the world: Galaxies' personal vehicles. Using the item calls the
// vehicle beside its owner; only they ride it; it goes as fast as its class
// says; using the item again puts it away.
void test_world_vehicles() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    const ItemDef* bike_item = catalog.find("vehicle_speeder_bike");
    CHECK(bike_item != nullptr && bike_item->kind == ItemKind::vehicle && bike_item->vehicle == "swg_speeder_bike");
    const std::vector<VehicleClass> classes = load_vehicle_classes(root / "game" / "vehicles");
    CHECK(classes.size() >= 6);
    const auto bike_class = std::find_if(classes.begin(), classes.end(),
                                         [](const VehicleClass& c) { return c.name == "swg_speeder_bike"; });
    CHECK(bike_class != classes.end() && bike_class->kind == VehicleKind::hover && bike_class->label == "Speeder Bike");
    // Destroyed, Galaxies' explosion; badly hurt, its sparks.
    CHECK(bike_class != classes.end() && bike_class->swg_explosion == "e3_explode_atst" &&
          bike_class->swg_damage_effect == "veh_thruster_damage_1");
    // Galaxies' speeders (bug report 77): their models already hover over
    // their ground point, so they ride a little over it, drawn tilted with the
    // ground, and step what they did when they rode 0.7-0.9 m up.
    for (const VehicleClass& c : classes) {
        if (c.model.generic_string().find("swg_vehicles/") == std::string::npos) continue;
        CHECK(c.follow_ground && c.altitude <= 0.25 && c.step_up >= 1.1);
    }
    // Every one of them driven at a building's wall (3 m, from the ground
    // up) stops at it. Bug report 83: the swoop's StepUp (1.3 m, over its
    // 1.1 m hull) let it through every wall.
    {
        Heightfield ground{101, 1.0, -50, -50, std::vector<float>(101 * 101, 0.0f)};
        World walled(ground);
        BuildingCollision wall;
        wall.walls.push_back({{-20, 0, -10}, {20, 0, -10}, 3});
        walled.add_building(wall, {});
        for (const VehicleClass& c : classes) {
            if (c.kind != VehicleKind::hover) continue;
            MoveState s;
            s.position = {0, c.altitude, 0};
            s.grounded = true;
            s.vehicle = 0;
            MoveInput in;
            in.forward = 127;  // (yaw 0: toward -z, the wall)
            for (int i = 0; i < 120; ++i) simulate_vehicle(s, in, walled, c, dt);
            if (s.position.z <= -10) std::printf("  %s went through the wall to z %.2f\n", c.name.c_str(), s.position.z);
            CHECK(s.position.z > -10);
        }
    }

    MemoryCharacterStore store;
    const PersistentId owner = store.create("Rider", {0, 0, 0}, 0).id;
    const ItemInstance item = store.grant_item({0, owner, "vehicle_speeder_bike", ItemGrade::standard, "", "{}"});
    Heightfield flat{401, 1.0, -200, -200, std::vector<float>(401 * 401, 0.0f)};
    World world(flat);
    // A roof 4.5 m over the street it rides off along (bug report 215).
    MapCollision roof;
    add_box(roof, {-40, 4.5, -190}, {40, 4.8, -20});
    world.add_map_collision(roof);
    net::LoopbackHub hub;
    net::LoopbackLink server_link{hub, {1, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.world_vehicles = classes;
    config.pvp_enabled = false;
    WeaponDef rifle;  // (no spread: where it's aimed)
    rifle.yaw_spread = rifle.pitch_spread = rifle.spread_per_shot = 0;
    config.loadout.weapons[primary_slot] = rifle;
    GameServer server(server_link, world, config, &store);
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> clients;
    const auto join = [&](const std::string& name) -> GameClient& {
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(10 + links.size()), 1}));
        ClientConfig cc{.server = {1, 1}, .name = name};
        cc.world_vehicles = classes;
        cc.loadout = config.loadout;
        clients.push_back(std::make_unique<GameClient>(*links.back(), world, cc));
        return *clients.back();
    };
    GameClient& rider = join("Rider");
    GameClient& other = join("Other");
    double now = 0;
    const auto run = [&](double seconds, auto steer) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60) {
            steer();
            server.update(now);
            for (auto& c : clients) c->update(now);
        }
    };
    run(0.5, [] {});
    CHECK(rider.status() == GameClient::Status::connected && rider.vehicle_classes().size() == classes.size());
    // Called: beside its owner, theirs.
    rider.use_item(item.id);
    run(0.3, [] {});
    CHECK(rider.vehicles().size() == 1 && rider.vehicles()[0].owner == rider.entity_id());
    const Vec3 at = rider.vehicles().empty() ? Vec3{} : rider.vehicles()[0].position;
    CHECK((at - rider.predicted().position).length() < 4);
    // Someone else beside it can't get in.
    const auto walk_to = [&](GameClient& c, Vec3 to) {
        const Vec3 d = to - c.predicted().position;
        return GameClient::Controls{.forward = std::hypot(d.x, d.z) > 1.2 ? 1.0 : 0.0, .yaw = std::atan2(-d.x, -d.z)};
    };
    run(3, [&] { other.set_input(walk_to(other, at)); });
    run(0.1, [&] { other.set_input({.use = true}); });
    run(0.3, [&] { other.set_input({}); });
    CHECK(other.predicted().vehicle == -1 && !rider.vehicles().empty() && rider.vehicles()[0].driver == 0);
    // Its owner shoots at it from beside it (follow-up to admin report 388):
    // their bolts pass it by (in the open world their team is -1, and no
    // side spared it), hitting the ground beyond.
    {
        const uint32_t bike_id = rider.vehicles().empty() ? 0 : rider.vehicles()[0].id;
        const float full = rider.vehicles().empty() ? 0 : rider.vehicles()[0].health;
        server.set_player_loadouts(rider.entity_id(), {config.loadout});  // (armed: their gear has no gun)
        rider.take_impacts();
        int on_bike = 0, beyond = 0, shots = 0;
        run(1.0, [&] {
            shots += int(rider.take_shots().size());
            GameClient::Controls controls;
            const Vec3 d = (at + Vec3{0, 0.5, 0}) - (rider.predicted().position + Vec3{0, eye_height, 0});
            controls.yaw = std::atan2(-d.x, -d.z);
            controls.pitch = std::atan2(d.y, std::hypot(d.x, d.z));
            controls.fire = true;
            rider.set_input(controls);
            for (const net::Impact& i : rider.take_impacts()) (i.vehicle == bike_id ? on_bike : beyond) += 1;
        });
        run(0.5, [&] {
            rider.set_input({});
            for (const net::Impact& i : rider.take_impacts()) (i.vehicle == bike_id ? on_bike : beyond) += 1;
        });
        std::printf("open world, shooting their own bike: %d shots, %d hits on it, %d beyond\n", shots, on_bike,
                    beyond);
        CHECK(shots > 0 && on_bike == 0 && beyond > 0);
        CHECK(!rider.vehicles().empty() && rider.vehicles()[0].health == full);
    }
    // Its owner gets in and rides off at its speed.
    run(0.1, [&] { rider.set_input({.use = true}); });
    run(0.3, [&] { rider.set_input({}); });
    CHECK(rider.predicted().vehicle >= 0 && rider.vehicles()[0].driver == rider.entity_id());
    const Vec3 start = rider.predicted().position;
    run(3, [&] { rider.set_input({.forward = 1, .yaw = 0}); });
    CHECK((rider.predicted().position - start).length() > 40);
    // The item again: out, and the bike put away. Under the roof: out on
    // the street, not on the roof (bug report 215).
    CHECK(rider.predicted().position.z < -25);
    rider.use_item(item.id);
    run(0.3, [&] { rider.set_input({}); });
    CHECK(rider.predicted().vehicle == -1 && rider.vehicles().empty());
    run(1.5, [&] { rider.set_input({}); });  // (thrown clear at its speed: landed)
    CHECK(rider.predicted().grounded && rider.predicted().position.y < 0.5);
}

// A bot by an empty bike gets in and drives it toward the post it wants;
// stuck against nothing, it keeps going.
void test_bot_drives() {
    Battlefield field;
    field.teams[0] = {"Empire", {Loadout{}}, "imp"};
    field.teams[1] = {"Rebellion", {Loadout{}}, "all"};
    field.min_x = field.min_z = -150;
    field.max_x = field.max_z = 150;
    field.posts = {{.name = "West", .position = {-60, 0, 0}, .owner = 0},
                   {.name = "East", .position = {60, 0, 0}, .owner = 1}};
    field.warmup = 100;
    field.vehicles = {bike()};
    VehicleSpawn spawn;
    spawn.name = "bikes";
    spawn.position = {-55, 0, 10};
    spawn.post = 0;
    spawn.vehicle = {0, -1};
    spawn.respawn_time = 30;
    field.vehicle_spawns = {spawn};
    Field f(field);
    GameClient& driver = f.join("bot");
    f.run(0.3);
    Bot bot(7);
    bool drove = false;
    double furthest_east = -1e9;
    f.run(20, [&] {
        bot.update(driver, f.world, f.now);
        if (driver.predicted().vehicle == 0) {
            drove = true;
            furthest_east = std::max(furthest_east, driver.predicted().position.x);
        }
    });
    CHECK(drove);
    CHECK(furthest_east > 20);  // well on the way to East (at x 60) from West (x -60)
}

// A bot in a tank fires its second gun, homing missiles (the secondary
// button), at a player in a vehicle, who's warned of one coming (a ground
// battle's "Incoming Missile!", as Battlefront's).
void test_bot_missiles_and_warning() {
    Battlefield field;
    field.teams[0] = {"Empire", {Loadout{}}, "imp"};
    field.teams[1] = {"Rebellion", {Loadout{}}, "all"};
    field.min_x = field.min_z = -150;
    field.max_x = field.max_z = 150;
    field.posts = {{.name = "West", .position = {-30, 0, 0}, .owner = 0},
                   {.name = "East", .position = {30, 0, 0}, .owner = 1}};
    field.warmup = 100;
    VehicleClass tank = bike();
    tank.name = "test_tank";
    tank.label = "Tank";
    tank.max_health = 5000;
    WeaponDef missiles;
    missiles.name = "tank_missiles";
    missiles.projectile = Projectile::missile;
    missiles.damage = 10;
    missiles.bolt_speed = 30;
    missiles.bolt_life = 5;
    missiles.shot_delay = 1;
    missiles.rounds_per_clip = 4;
    missiles.lock_on_range = 120;
    missiles.turn_rate = 3;
    tank.loadout.weapons[1] = missiles;
    VehicleClass target = bike();
    target.max_health = 5000;  // (it stays to be warned)
    field.vehicles = {target, tank};
    VehicleSpawn ours;
    ours.name = "bike";
    ours.position = {-26, 0, 4};
    ours.yaw = 0;
    ours.post = 0;
    ours.vehicle = {0, -1};
    VehicleSpawn theirs;
    theirs.name = "tank";
    theirs.position = {26, 0, 4};
    theirs.yaw = 0;
    theirs.post = 1;
    theirs.vehicle = {-1, 1};
    field.vehicle_spawns = {ours, theirs};
    Field f(field);
    GameClient& a = f.join("a", 0);
    GameClient& b = f.join("bot", 1);
    f.run(0.3);
    a.request_spawn(0, 0);
    b.request_spawn(0, 1);
    f.run(0.5);
    CHECK(a.alive() && b.alive() && a.self().team == 0 && b.self().team == 1);
    // Each into its vehicle (the bot seated as a player is: when a bot takes
    // one is its own business).
    const auto walk_to = [&](GameClient& c, Vec3 to) {
        const Vec3 d = to - c.predicted().position;
        return GameClient::Controls{.forward = std::hypot(d.x, d.z) > 1.5 ? 1.0 : 0.0, .yaw = std::atan2(-d.x, -d.z)};
    };
    f.run(3, [&] {
        a.set_input(walk_to(a, Vec3{-26, 0, 4}));
        b.set_input(walk_to(b, Vec3{26, 0, 4}));
    });
    f.run(0.1, [&] {
        a.set_input({.use = true});
        b.set_input({.use = true});
    });
    f.run(0.3, [&] {
        a.set_input({});
        b.set_input({});
    });
    CHECK(a.predicted().vehicle == 0 && b.predicted().vehicle == 1);

    Bot bot(5);
    bool warned = false;
    f.run(30, [&] {
        if (warned) return;
        bot.update(b, f.world, f.now);
        warned = a.player_status().incoming_missile >= 0;
    });
    CHECK(warned);
    CHECK(b.player_status().incoming_missile < 0);  // none on the bot's
}

} // namespace

// A bot by a parked flyer in a ground battle takes it up, over the ridge in
// its way (never into the ground), and strafes the enemy beyond, staying on
// the battlefield.
void test_bot_flies() {
    Battlefield field;
    field.teams[0] = {"Republic", {Loadout{}}, "rep"};
    field.teams[1] = {"Separatists", {Loadout{}}, "cis"};
    field.min_x = field.min_z = -700;
    field.max_x = field.max_z = 700;
    field.posts = {{.name = "West", .position = {-100, 0, 0}, .owner = 0},
                   {.name = "East", .position = {300, 0, 0}, .owner = 1}};
    field.warmup = 100;
    VehicleClass flyer;
    flyer.name = "test_gunship";
    flyer.label = "Gunship";
    flyer.kind = VehicleKind::flyer;
    flyer.max_health = 3000;
    flyer.min_speed = 30;
    flyer.max_speed = flyer.forward_speed = 60;
    flyer.acceleration = 20;
    flyer.turn_rate = 1;
    flyer.pitch_rate = 0.8;
    flyer.takeoff_height = 3;
    flyer.takeoff_time = 1;
    flyer.landed_height = 0.5;
    flyer.bounds_min = {-3, 0, -5};
    flyer.bounds_max = {3, 3, 5};
    WeaponDef gun;
    gun.name = "gunship_gun";
    gun.rounds_per_clip = 0;
    gun.heat_per_shot = 0.02;
    gun.heat_recover_rate = 0.5;
    gun.shot_delay = 0.2;
    gun.damage = 30;
    gun.bolt_speed = 300;
    gun.bolt_life = 2;
    flyer.loadout.weapons = {gun, std::nullopt, std::nullopt};
    field.vehicles = {flyer};
    VehicleSpawn spawn;
    spawn.name = "gunship";
    spawn.position = {-90, 0, 8};
    spawn.post = 0;
    spawn.vehicle = {0, -1};
    field.vehicle_spawns = {spawn};
    // A ridge 45 m high across the way, x 120 to 170.
    std::vector<float> heights(801 * 801, 0.0f);
    for (int row = 0; row < 801; ++row) {
        for (int col = 0; col < 801; ++col) {
            const double x = -(-800 + col * 2.0);  // (game x runs opposite to the columns)
            if (x >= 120 && x <= 170) heights[size_t(row) * 801 + size_t(col)] = 45.0f;
        }
    }
    Field f(field, Heightfield{801, 2.0, -800, -800, std::move(heights)});
    GameClient& pilot = f.join("bot", 0);
    GameClient& enemy = f.join("enemy", 1);
    f.run(0.3);
    pilot.request_spawn(0, 0);
    enemy.request_spawn(0, 1);
    f.run(0.5);
    CHECK(pilot.alive() && enemy.alive());
    Bot bot(11);
    bool flew = false, crashed = false, strayed = false, hurt = false;
    double highest = 0;
    const double full = enemy.self().health;
    f.run(60, [&] {
        bot.update(pilot, f.world, f.now);
        enemy.set_input({});
        const MoveState& me = pilot.predicted();
        if (me.vehicle == 0 && !me.grounded) {
            flew = true;
            const double over = me.position.y - f.world.ground_at(me.position.x, me.position.z, me.position.y + 100, 0).height;
            highest = std::max(highest, over);
            strayed |= !field.contains(me.position);
        }
        crashed |= flew && !pilot.alive();
        hurt |= !enemy.alive() || enemy.self().health < full;
    });
    std::printf("bot flies: highest %.0f m over the ground, hurt the enemy %d\n", highest, int(hurt));
    CHECK(flew);
    CHECK(highest > 20);
    CHECK(!crashed);
    CHECK(!strayed);
    CHECK(hurt);
}

// A box of map collision (a mesa: walls, and a flat top that's ground to
// stand on), its triangles facing out.
void add_box(MapCollision& out, Vec3 lo, Vec3 hi) {
    const Vec3 v[8] = {{lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, lo.y, hi.z}, {lo.x, lo.y, hi.z},
                       {lo.x, hi.y, lo.z}, {hi.x, hi.y, lo.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}};
    const int quads[6][4] = {{4, 7, 6, 5}, {0, 1, 2, 3}, {0, 4, 5, 1}, {2, 6, 7, 3}, {1, 5, 6, 2}, {3, 7, 4, 0}};
    for (const auto& q : quads) {
        for (const auto& tri : {std::array{q[0], q[1], q[2]}, std::array{q[0], q[2], q[3]}}) {
            MapCollision::Triangle t{v[tri[0]], v[tri[1]], v[tri[2]]};
            const Vec3 middle = (t.a + t.b + t.c) * (1.0 / 3);
            const Vec3 centre = (lo + hi) * 0.5;
            const Vec3 u = t.b - t.a, w = t.c - t.a;
            const Vec3 normal{u.y * w.z - u.z * w.y, u.z * w.x - u.x * w.z, u.x * w.y - u.y * w.x};
            if (normal.dot(middle - centre) < 0) std::swap(t.b, t.c);
            out.triangles.push_back(t);
        }
    }
}

// Bug report 215: a rider getting off a speeder in a street gets out beside
// it at the street's level, never onto what's over the street (a roof's
// eaves 4.5 m up: the exit used to take any surface up to 5 m over the
// vehicle). A wall on one side: out on the other. Walled in both sides: out
// behind it. On a raised deck by its edge: out onto the deck, not down off
// it. Boxed in: where it is. A flyer landed in a low hangar: out on the deck.
void test_vehicle_exit() {
    const VehicleClass v = bike();  // (yaw 0: facing -z, its left toward -x)
    const MoveParams body;
    Heightfield flat{101, 1.0, -50, -50, std::vector<float>(101 * 101, 0.0f)};
    MoveState state;
    state.position = {0, v.altitude, 0};
    state.vehicle = 0;
    const auto beside = [&](Vec3 out) { return std::hypot(out.x - state.position.x, out.z - state.position.z); };
    {
        // Eaves over the street, over it and both sides of it.
        MapCollision eaves;
        add_box(eaves, {-10, 4.5, -10}, {10, 4.8, 10});
        World world(flat);
        world.add_map_collision(eaves);
        CHECK(world.ground_at(-1.3, 0, v.altitude + 2.0, 3).height > 4.7);  // (the old exit's reach)
        const Vec3 out = vehicle_exit(world, state, v, body);
        CHECK(near(out.y, 0, 1e-6) && near(out.x, -1.3, 1e-6) && beside(out) < 2);
    }
    {
        // A building against its left side, its roof over the street beside it.
        MapCollision town;
        add_box(town, {-8, -1, -10}, {-1.0, 4.5, 10});
        add_box(town, {-8, 4.5, -10}, {3, 4.7, 10});
        World world(flat);
        world.add_map_collision(town);
        const Vec3 out = vehicle_exit(world, state, v, body);
        CHECK(near(out.y, 0, 1e-6) && near(out.x, 1.3, 1e-6) && near(out.z, 0, 1e-6));
    }
    {
        // An alley: walls both sides of it. Out behind it.
        MapCollision alley;
        add_box(alley, {-8, -1, -10}, {-1.0, 4.5, 10});
        add_box(alley, {1.0, -1, -10}, {8, 4.5, 10});
        World world(flat);
        world.add_map_collision(alley);
        const Vec3 out = vehicle_exit(world, state, v, body);
        CHECK(near(out.y, 0, 1e-6) && near(out.x, 0, 1e-6) && near(out.z, 0.8 - v.bounds_min.z, 1e-6));
    }
    {
        // A raised deck 3 m up, its edge just off its left side.
        MapCollision deck;
        add_box(deck, {-0.9, -1, -20}, {20, 3, 20});
        World world(flat);
        world.add_map_collision(deck);
        MoveState on = state;
        on.position.y = 3 + v.altitude;
        const Vec3 out = vehicle_exit(world, on, v, body);
        CHECK(near(out.y, 3, 1e-6) && near(out.x, 1.3, 1e-6));
    }
    {
        // Boxed in: walls close on every side. Where it is, on its ground.
        MapCollision box;
        add_box(box, {-8, -1, -10}, {-1.0, 4.5, 10});
        add_box(box, {1.0, -1, -10}, {8, 4.5, 10});
        add_box(box, {-1.0, -1, -10}, {1.0, 4.5, -2.1});
        add_box(box, {-1.0, -1, 1.6}, {1.0, 4.5, 10});
        World world(flat);
        world.add_map_collision(box);
        const Vec3 out = vehicle_exit(world, state, v, body);
        CHECK(near(out.x, 0, 1e-9) && near(out.z, 0, 1e-9) && near(out.y, 0, 1e-6));
    }
    {
        // A flyer landed on a hangar's deck (10 m up), its ceiling 4 m over it.
        VehicleClass ship;
        ship.kind = VehicleKind::flyer;
        ship.landed_height = 0.5;
        ship.bounds_min = {-3, -1, -3};
        ship.bounds_max = {3, 1.5, 7};
        MapCollision hangar;
        add_box(hangar, {-30, 9, -30}, {30, 10, 30});
        add_box(hangar, {-30, 14, -30}, {30, 14.3, 30});
        World world(flat);
        world.add_map_collision(hangar);
        MoveState landed;
        landed.position = {0, 10 + ship.landed_height, 0};
        landed.vehicle = 0;
        landed.grounded = true;
        CHECK(world.ground_at(-3.8, 0, landed.position.y + 2.0, 3).height > 14);  // (the old exit's reach)
        const Vec3 out = vehicle_exit(world, landed, ship, body);
        CHECK(near(out.y, 10, 1e-6) && near(out.x, -3.8, 1e-6));
    }
}

// Bug report 215 where it happened: Mos Eisley's starport, whose roof's
// eaves overhang the street on its west side (Galaxies 3536-3538, -4799),
// 4.5-5 m over it. Off a speeder bike anywhere along that street, facing
// any way, a rider stands at the street's level, beside the bike.
void test_vehicle_exit_mos_eisley() {
    if (!std::filesystem::exists("game/imported_assets/terrain/tatooine.r32") ||
        !std::filesystem::exists("game/vehicles/swg_speeder_bike.ini")) {
        std::printf("vehicle exit at Mos Eisley: no Tatooine terrain here, skipped\n");
        return;
    }
    const auto world = load_world("game/imported_assets/terrain/tatooine");
    const VehicleClass bike = load_vehicle_class("game/vehicles/swg_speeder_bike.ini");
    const MoveParams body;
    int spots = 0, roofed = 0, on_roof = 0, far = 0;
    for (double gx = 3532; gx <= 3539; gx += 0.5) {
        for (double gz = -4806; gz <= -4792; gz += 1) {
            const double x = -gx, z = gz;  // (game space: Galaxies x mirrored)
            const double street = world->ground_at(x, z, 5.5, 0.5).height;
            if (street > 5.7 || world->overlaps_walls({x, street, z}, bike.radius(), bike.height(), bike.walls_step())) {
                continue;  // (no place for a bike: in the building)
            }
            for (int k = 0; k < 16; ++k) {
                MoveState state;
                state.position = {x, street + bike.altitude, z};
                state.yaw = float(k * std::numbers::pi / 8);
                state.vehicle = 0;
                state.grounded = true;
                ++spots;
                // The old exit (on its left, from 5 m over the bike): on the eaves.
                const Vec3 left = vehicle_to_world(state.position, state.yaw, {bike.bounds_max.x + 0.8, 0, 0});
                roofed += world->ground_at(left.x, left.z, state.position.y + 2.0, 3).height > street + 3;
                const Vec3 out = vehicle_exit(*world, state, bike, body);
                if (out.y > street + exit_climb) {
                    if (on_roof++ < 5) {
                        std::printf("  off at Galaxies (%.1f, %.1f) facing %d/16: on something at %.2f, the street at %.2f\n", gx,
                                    gz, k, out.y, street);
                    }
                }
                far += std::hypot(out.x - x, out.z - z) > 4;
            }
        }
    }
    std::printf("vehicle exit at Mos Eisley: %d dismounts, %d the old way onto the eaves, %d now\n", spots, roofed, on_roof);
    CHECK(spots > 200 && roofed > 20);  // (the spot still is what bug report 215 met)
    CHECK(on_roof == 0 && far == 0);
}

// Bug report 95: over a planet, a city battle's capital ship (its
// collision, set_battle_collision) stops a starfighter from every side: it
// dives onto its roof, climbs into its belly and flies into its side without
// getting in through the hull; and braking (S) comes off the boost.
void test_flyer_city_hull() {
    VehicleClass v;
    v.name = "test_fighter";
    v.kind = VehicleKind::flyer;
    v.min_speed = 15;
    v.max_speed = v.forward_speed = 95;
    v.boost_speed = 150;
    v.acceleration = v.boost_acceleration = 30;
    v.turn_rate = 1;
    v.pitch_rate = 1.25;
    v.takeoff_height = 1.5;
    v.landed_height = 0.5;
    v.bounds_min = {-3, -1, -3};
    v.bounds_max = {3, 1.5, 7};
    Heightfield flat{801, 1.0, -400, -400, std::vector<float>(801 * 801, 0.0f)};
    World world(flat);
    // A hull 200 m square, 40 m deep, 600 m up (a thin roof: the triangles only).
    const Vec3 lo{-100, 600, -100}, hi{100, 640, 100};
    MapCollision hull;
    add_box(hull, lo, hi);
    world.set_battle_collision(hull.triangles);
    const auto inside = [&](Vec3 p) {
        return p.x > lo.x && p.x < hi.x && p.z > lo.z && p.z < hi.z && p.y > lo.y - 0.01 && p.y < hi.y + 0.01;
    };
    // Flying at it at full boost from (x, y, z), nose `pitch`, heading -z.
    const auto fly_at = [&](Vec3 from, float pitch, const char* what) {
        MoveState state;
        state.grounded = false;
        state.position = from;
        state.pitch = pitch;
        state.energy = 100;
        state.velocity = Vec3{0, std::sin(double(pitch)), -std::cos(double(pitch))} * 150.0;
        MoveInput in;
        in.forward = 127;
        in.pitch = pitch;
        in.buttons = MoveInput::sprint;
        bool got_in = false;
        double nearest = 1e9;
        for (int i = 0; i < 6 * 30; ++i) {
            simulate_vehicle(state, in, world, v, dt);
            got_in |= inside(state.position);
            const Vec3 p = state.position;
            const Vec3 out{std::max({lo.x - p.x, 0.0, p.x - hi.x}), std::max({lo.y - p.y, 0.0, p.y - hi.y}),
                           std::max({lo.z - p.z, 0.0, p.z - hi.z})};
            nearest = std::min(nearest, out.length());
        }
        std::printf("flyer city hull: %s: in %d, at (%.0f, %.0f, %.0f)\n", what, int(got_in), state.position.x,
                    state.position.y, state.position.z);
        CHECK(!got_in);
        CHECK(nearest < 5);  // (it did reach the hull)
    };
    fly_at({0, 700, 60}, -1.0f, "diving onto the roof");
    fly_at({0, 520, 60}, 1.0f, "climbing into the belly");
    fly_at({0, 620, 250}, 0.0f, "level into the side");
    // Boosting, then S with the boost key still held: it slows to its least.
    MoveState state;
    state.grounded = false;
    state.position = {0, 300, 0};
    state.energy = 100;
    state.velocity = {0, 0, -150};
    MoveInput brake;
    brake.forward = -127;
    brake.buttons = MoveInput::sprint;
    for (int i = 0; i < 6 * 30; ++i) simulate_vehicle(state, brake, world, v, dt);
    CHECK(near(state.velocity.length(), 15, 1e-6));
    CHECK(!state.sprinting && near(state.energy, 100));
}

// Bug report 95 on the real ships: a city battle's four capital ships over
// a plain, and a starfighter at full boost diving onto them and climbing
// into them from below at columns all over each hull: no tick's move ever
// crosses their collision.
void test_flyer_real_city_hulls() {
    if (!std::filesystem::exists("game/battlefields/space_yavin.ini") ||
        !std::filesystem::exists("game/battlefields/space_kashyyyk.ini") ||
        !std::filesystem::exists("game/imported_assets/maps/spa1/spa1.collision") ||
        !std::filesystem::exists("game/imported_assets/maps/spa3/spa3.collision")) {
        std::printf("flyer real city hulls: no space maps here, skipped\n");
        return;
    }
    const Battlefield yavin = load_battlefield("game/battlefields/space_yavin.ini");
    const Battlefield kashyyyk = load_battlefield("game/battlefields/space_kashyyyk.ini");
    const CityShipSpace space = [&](int side) -> const Battlefield* { return side < 2 ? &yavin : &kashyyyk; };
    constexpr int n = 801;
    const Heightfield ground{n, 10.0, -4000, -4000, std::vector<float>(size_t(n) * n, 0.0f)};
    const World world{ground};
    const std::array<Vec3, city_battle_sides> staging{Vec3{0, 0, -900}, Vec3{900, 0, 0}, Vec3{0, 0, 900},
                                                      Vec3{-900, 0, 0}};
    const auto ships = lift_city_ships(plan_city_ships(world, {0, 0, 0}, city_area_radius(500), staging, space), space);
    CHECK(ships.size() == 4);
    world.set_battle_collision(city_ships_collision(ships));
    VehicleClass v;
    v.name = "test_fighter";
    v.kind = VehicleKind::flyer;
    v.min_speed = 15;
    v.max_speed = v.forward_speed = 95;
    v.boost_speed = 150;
    v.acceleration = v.boost_acceleration = 30;
    v.turn_rate = 1;
    v.pitch_rate = 1.25;
    v.takeoff_height = 1.5;
    v.landed_height = 0.5;
    v.bounds_min = {-3, -1, -3};
    v.bounds_max = {3, 1.5, 7};
    int runs = 0, crossings = 0;
    for (const CityShip& ship : ships) {
        Vec3 lo{1e300, 1e300, 1e300}, hi{-1e300, -1e300, -1e300};
        for (const MapCollision::Triangle& t : ship.collision) {
            for (const Vec3& p : {t.a, t.b, t.c}) {
                lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
                hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
            }
        }
        for (int i = 1; i < 8; ++i) {
            for (int k = 1; k < 8; ++k) {
                const double x = lo.x + (hi.x - lo.x) * i / 8, z = lo.z + (hi.z - lo.z) * k / 8;
                // Only where there's hull in the column.
                if (!world.battle_hit({x, hi.y + 50, z}, {x, lo.y - 50, z})) continue;
                for (const double pitch : {-1.0, 1.0}) {
                    MoveState state;
                    state.grounded = false;
                    state.position = {x, pitch < 0 ? hi.y + 120 : lo.y - 120, z};
                    state.pitch = float(pitch);
                    state.energy = 100;
                    state.velocity = Vec3{0, std::sin(pitch), -std::cos(pitch)} * 150.0;
                    MoveInput in;
                    in.forward = 127;
                    in.pitch = float(pitch);
                    in.buttons = MoveInput::sprint;
                    ++runs;
                    for (int tick = 0; tick < 5 * 30; ++tick) {
                        const Vec3 from = state.position;
                        simulate_vehicle(state, in, world, v, dt);
                        if (const auto h = world.battle_hit(from + Vec3{0, 0.5, 0}, state.position + Vec3{0, 0.5, 0})) {
                            std::printf("  through side %d's hull, pitch %.0f, tick %d: (%.2f %.2f %.2f) to (%.2f %.2f %.2f), "
                                        "t %.3f, its normal (%.2f %.2f %.2f), velocity (%.1f %.1f %.1f)\n",
                                        ship.side, pitch, tick, from.x, from.y, from.z, state.position.x, state.position.y,
                                        state.position.z, h->t, h->normal.x, h->normal.y, h->normal.z, state.velocity.x,
                                        state.velocity.y, state.velocity.z);
                            ++crossings;
                            break;
                        }
                    }
                }
            }
        }
    }
    std::printf("flyer real city hulls: %d dives and climbs, %d through a hull\n", runs, crossings);
    CHECK(runs > 100);
    CHECK(crossings == 0);
}

// Geonosis' gunships flew into its tall rocks: a bot in one, with a mesa
// (flat-topped, far taller than it cruises) and two spires in its way to the
// enemy beyond, goes over or round them all and still strafes the enemy.
void test_bot_flies_round_rocks() {
    Battlefield field;
    field.teams[0] = {"Republic", {Loadout{}}, "rep"};
    field.teams[1] = {"Separatists", {Loadout{}}, "cis"};
    field.min_x = field.min_z = -700;
    field.max_x = field.max_z = 700;
    field.posts = {{.name = "West", .position = {-100, 0, 0}, .owner = 0},
                   {.name = "East", .position = {420, 0, 0}, .owner = 1}};
    field.warmup = 100;
    VehicleClass flyer;
    flyer.name = "test_gunship";
    flyer.label = "Gunship";
    flyer.kind = VehicleKind::flyer;
    flyer.max_health = 3000;
    flyer.min_speed = 30;
    flyer.max_speed = flyer.forward_speed = 60;
    flyer.acceleration = 20;
    flyer.turn_rate = 1;
    flyer.pitch_rate = 0.8;
    flyer.takeoff_height = 3;
    flyer.takeoff_time = 1;
    flyer.landed_height = 0.5;
    flyer.bounds_min = {-6, 0, -8};
    flyer.bounds_max = {6, 4, 8};
    WeaponDef gun;
    gun.name = "gunship_gun";
    gun.rounds_per_clip = 0;
    gun.heat_per_shot = 0.02;
    gun.heat_recover_rate = 0.5;
    gun.shot_delay = 0.2;
    gun.damage = 30;
    gun.bolt_speed = 300;
    gun.bolt_life = 2;
    flyer.loadout.weapons = {gun, std::nullopt, std::nullopt};
    field.vehicles = {flyer};
    VehicleSpawn spawn;
    spawn.name = "gunship";
    spawn.position = {-90, 0, 8};
    spawn.post = 0;
    spawn.vehicle = {0, -1};
    field.vehicle_spawns = {spawn};
    Field f(field, Heightfield{801, 2.0, -800, -800, std::vector<float>(801 * 801, 0.0f)});
    MapCollision rocks;
    add_box(rocks, {60, 0, -70}, {140, 130, 70});    // the mesa, square across the way
    add_box(rocks, {230, 0, -40}, {250, 160, -20});  // spires either side of the way on
    add_box(rocks, {230, 0, 25}, {250, 160, 45});
    f.world.add_map_collision(rocks);
    GameClient& pilot = f.join("bot", 0);
    GameClient& enemy = f.join("enemy", 1);
    f.run(0.3);
    pilot.request_spawn(0, 0);
    enemy.request_spawn(0, 1);
    f.run(0.5);
    CHECK(pilot.alive() && enemy.alive());
    Bot bot(11);
    bool flew = false, crashed = false, hurt = false;
    int knocks = 0;  // stopped dead in the air (the server hurts a flyer for it)
    double was = 0;
    const double full = enemy.self().health;
    f.run(90, [&] {
        bot.update(pilot, f.world, f.now);
        enemy.set_input({});
        const MoveState& me = pilot.predicted();
        const double speed = me.velocity.length();
        if (me.vehicle == 0 && !me.grounded) {
            flew = true;
            knocks += was > 10 && speed < was * 0.3;
        }
        was = me.vehicle == 0 && !me.grounded ? speed : 0;
        crashed |= flew && (!pilot.alive() || me.vehicle != 0);
        hurt |= !enemy.alive() || enemy.self().health < full;
    });
    std::printf("bot flies round rocks: knocks %d, crashed %d, hurt the enemy %d\n", knocks, int(crashed), int(hurt));
    CHECK(flew);
    CHECK(knocks == 0);
    CHECK(!crashed);
    CHECK(hurt);
}

// Bug report 280: flat ground with a mesa's face 30 m high at z -60, over
// one 2 m cell, and a fighter much as an X-wing (its 1.5 m skimming height).
Heightfield mesa_ground() {
    const int size = 201;
    std::vector<float> heights(size_t(size * size));
    for (int r = 0; r < size; ++r) {
        const double z = -200 + r * 2.0;
        for (int c = 0; c < size; ++c) heights[size_t(r * size + c)] = float(z <= -60 ? 30.0 : 0.0);
    }
    return Heightfield{size, 2.0, -200, -200, heights};
}

VehicleClass crash_fighter() {
    VehicleClass v;
    v.name = "test_fighter";
    v.label = "Fighter";
    v.kind = VehicleKind::flyer;
    v.max_health = 1000;
    v.min_speed = 35;
    v.max_speed = v.forward_speed = 150;
    v.acceleration = 30;
    v.turn_rate = 1;
    v.pitch_rate = 1;
    v.takeoff_height = 1.5;
    v.takeoff_time = 1;
    v.landed_height = 0.5;
    v.bounds_min = {-5, -1, -4};
    v.bounds_max = {5, 2, 8};
    return v;
}

// A flyer flown into the ground never goes in under it (bug report 280: a
// fighter flown into Mos Eisley's ground came out under the terrain, and
// its pilot was "brought to the cloning terminal", no crash, no death).
// Head on (a mesa's face, or a dive at speed, or down through a roof), it's
// stopped dead there: a crash, which the server reckons. Glancing, it skims
// along over the ground as before. A speeder bike at full boost into the
// same face doesn't go under it either.
void test_flyer_into_the_ground() {
    const Heightfield ground = mesa_ground();
    World world(ground);
    MapCollision roof;
    add_box(roof, {-40, 9.7, 60}, {40, 10, 140});  // a roof 10 m up, x -40..40, z 60..140
    world.add_map_collision(roof);
    VehicleClass v = crash_fighter();
    const auto terrain = [&](Vec3 p) { return ground.height_at(p.x, p.z); };
    struct Flight {
        bool under = false;      // ever under the ground (or the roof, over it)
        bool stopped = false;    // stopped dead from over flyer_crash_speed
        double stopped_at = 0;   // its height then
    };
    const auto fly = [&](Vec3 from, double speed, float pitch, int ticks) {
        MoveState s;
        s.position = from;
        s.velocity = Vec3{0, std::sin(double(pitch)), -std::cos(double(pitch))} * speed;
        s.pitch = pitch;
        s.grounded = false;
        s.vehicle = 0;
        MoveInput in;
        in.forward = 127;
        in.pitch = pitch;
        Flight out;
        for (int i = 0; i < ticks && !out.stopped; ++i) {
            const double was = s.velocity.length();
            simulate_vehicle(s, in, world, v, dt);
            const bool over_roof = std::abs(s.position.x) < 40 && s.position.z > 60 && s.position.z < 140;
            out.under = out.under || s.position.y < terrain(s.position) - 0.01 || (over_roof && s.position.y < 10);
            if (was > flyer_crash_speed && s.velocity.length() < was * 0.3) {
                out.stopped = true;
                out.stopped_at = s.position.y;
            }
        }
        return out;
    };
    // Level, 5 m up at 95 m/s, into the mesa's face.
    Flight f = fly({-60, 5, 0}, 95, 0, 60);
    CHECK(!f.under && f.stopped && near(f.stopped_at, 5, 0.01));
    // Diving at 150 m/s (a boost), its nose down a radian, at the open ground
    // (from heights each a little over its step, 4.2 m, apart).
    for (int k = 0; k < 8; ++k) {
        f = fly({-100, 30 + k * 0.5, 190}, 150, -1.0f, 60);
        CHECK(!f.under && f.stopped && f.stopped_at > 0.5);
    }
    // Down through the roof (32.7 m: a step from 11.7 m, over it, to 7.5 m, under it).
    f = fly({0, 32.7, 150}, 150, -1.0f, 60);
    CHECK(!f.under && f.stopped && f.stopped_at > 10);
    // Glancing: nose down a little at 95 m/s, it comes down and skims on.
    f = fly({-100, 30, 190}, 95, -0.3f, 60);  // (2 s: short of the mesa)
    CHECK(!f.under && !f.stopped);
    // A speeder bike at full boost into the mesa: never under it.
    const VehicleClass b = bike();
    MoveState s;
    s.position = {-60, 0.85, 0};
    s.velocity = {0, 0, -40};
    s.grounded = true;
    MoveInput in;
    in.forward = 127;
    in.buttons = MoveInput::sprint;
    bool under = false;
    for (int i = 0; i < 90; ++i) {
        simulate_vehicle(s, in, world, b, dt);
        under = under || s.position.y - b.altitude < terrain(s.position) - 0.01;
    }
    CHECK(!under && s.position.z > -61);
}

// A flyer crashed at speed in the open world (bug report 280): its end, as
// any vehicle destroyed (its explosion), and its pilot's death as anyone's,
// never "fell out of the world". A slower crash hurts it, and it flies on.
// And one that got in under the world at speed some other way crashes
// there too (on the ground over it), not "brought to your cloning terminal".
void test_flyer_crash_kills() {
    const Heightfield ground = mesa_ground();
    const World world(ground);
    const VehicleClass fighter = crash_fighter();
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_flyer_crash_test";
    std::filesystem::create_directories(dir);
    {
        std::ofstream f(dir / "catalog.ini");
        f << "[item]\nId = mount_fighter\nName = Fighter\nKind = vehicle\nVehicle = test_fighter\nSlot = mount\n";
    }
    ItemCatalog catalog;
    catalog.load(dir / "catalog.ini");
    MemoryCharacterStore store;
    const PersistentId owner = store.create("Pilot", {0, 0, 100}, 0).id;
    const ItemInstance item = store.grant_item({0, owner, "mount_fighter", ItemGrade::standard, "", "{}"});
    net::LoopbackHub hub;
    net::LoopbackLink server_link{hub, {1, 1}};
    net::LoopbackLink client_link{hub, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.world_vehicles = {fighter};
    config.pvp_enabled = false;
    config.spawn = {0, 0, 100};
    GameServer server(server_link, world, config, &store);
    std::vector<std::string> said;
    server.log = [&](const std::string& line) { said.push_back(line); };
    ClientConfig cc{.server = {1, 1}, .name = "Pilot"};
    cc.world_vehicles = {fighter};
    GameClient pilot(client_link, world, cc);
    double now = 0;
    const auto run = [&](double seconds, const GameClient::Controls& controls) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60) {
            pilot.set_input(controls);
            server.update(now);
            pilot.update(now);
        }
    };
    const auto said_any = [&](std::string_view what) {
        return std::any_of(said.begin(), said.end(), [&](const std::string& l) { return l.find(what) != std::string::npos; });
    };
    run(0.5, {});
    CHECK(pilot.status() == GameClient::Status::connected);
    const uint32_t me = pilot.entity_id();
    // Called, got into, and flown (5 m up, toward the mesa, -z) at `speed`.
    const auto board_and_fly = [&](double x, double y, double z, double speed) {
        pilot.use_item(item.id);
        run(0.5, {});
        run(0.1, {.use = true});
        run(0.3, {});
        const MoveState* in = server.state_of(me);
        CHECK(in != nullptr && in->vehicle == 0 && in->seat == 0);
        if (in == nullptr) return;
        MoveState s = *in;
        s.position = {x, y, z};
        s.velocity = {0, 0, -speed};
        s.yaw = 0;
        s.pitch = 0;
        s.grounded = false;
        server.set_state(me, s);
    };
    const GameClient::Controls level{.forward = 1, .yaw = 0};

    // 50 m/s into the mesa's face: hurt (40%), not destroyed; its pilot alive.
    board_and_fly(0, 5, 0, 50);
    GameClient::Controls slow = level;
    slow.forward = 0;  // (holding its speed)
    run(1.5, slow);
    CHECK(server.alive(me) && pilot.self().deaths == 0);
    CHECK(server.vehicles().size() == 1 && server.vehicles()[0].alive);
    if (!server.vehicles().empty()) {
        const double hull = server.vehicles()[0].health;
        CHECK(hull < fighter.max_health * 0.7 && hull > 0);
    }
    CHECK(!said_any("fell out of the world"));
    // Put away (Call again, riding it): out of it.
    pilot.use_item(item.id);
    run(2, {});
    CHECK(server.vehicles().empty() && server.alive(me));

    // At 150 m/s: destroyed (its explosion: the client's vehicle not alive),
    // its pilot dead (a death, as anyone's), not rescued.
    board_and_fly(0, 5, 0, 150);
    run(1.5, level);
    CHECK(said_any("a Fighter was destroyed"));
    CHECK(!server.alive(me) && pilot.self().deaths == 1);
    CHECK(!said_any("fell out of the world"));
    CHECK(std::all_of(pilot.vehicles().begin(), pilot.vehicles().end(), [](const net::VehicleState& v) { return !v.alive; }));
    // Back at the clone bay (the respawn), and the wreck gone.
    run(config.respawn_delay + 4, {});
    CHECK(server.alive(me) && server.vehicles().empty());

    // In under the ground (as by a seam simulate_flyer can't see), flying
    // level at 140 m/s: a crash on the ground over it, not a rescue.
    board_and_fly(0, 20, 150, 140);
    run(0.2, level);  // (flying: its speed is its vehicle's)
    if (const MoveState* s = server.state_of(me)) {
        MoveState under = *s;
        under.position.y = -20;
        server.set_state(me, under);
    }
    run(1.5, level);
    CHECK(said_any("crashed in under the world"));
    CHECK(said_any("a Fighter was destroyed"));
    CHECK(!server.alive(me) && pilot.self().deaths == 2);
    CHECK(!said_any("fell out of the world"));
    pilot.disconnect();
    run(0.2, {});
    std::filesystem::remove_all(dir);
}

// Eyvarr Kresh, 2026-12-27 ("happened to me on a space battle before as
// well"): a vehicle's or ship's guns fire their own loads, never the
// soldier's rounds. In a queued battle what the hub saves back to the
// inventory's stack (PlayerResult's remaining) is the soldier's pool, aboard
// and after, however much the vehicle fired (even a gun of the same class).
// The owner, 2026-12-28 (request 341, "do vehicles run down your ammo?"):
// nor does the vehicle blown up under them: it left the soldier holding the
// vehicle's guns' state, read as no rounds at all. A bike, a turret and a
// gunner's seat (its driver a second player).
enum class Ride { bike, turret, gunner };

void test_vehicle_guns_keep_the_soldiers_ammo(Ride ride) {
    Battlefield field;
    field.teams[0] = {"Empire", {Loadout{}}, "imp"};
    field.teams[1] = {"Rebellion", {Loadout{}}, "all"};
    field.min_x = field.min_z = -150;
    field.max_x = field.max_z = 150;
    field.posts = {{.name = "West", .position = {-60, 0, 0}, .owner = 0},
                   {.name = "East", .position = {60, 0, 0}, .owner = 1}};
    field.warmup = 0.2;
    VehicleClass gunned = bike();
    gunned.loadout.weapons[0]->ammo_class = AmmoClass::standard;  // (as a soldier's rifle)
    if (ride == Ride::turret) gunned.kind = VehicleKind::turret;
    if (ride == Ride::gunner) {
        VehicleSeat seat;
        seat.name = "TURRET1";
        seat.eye = {0, 2, 0};
        seat.loadout = gunned.loadout;
        gunned.seats = {seat};
    }
    field.vehicles = {gunned};
    VehicleSpawn spawn;
    spawn.name = "bikes";
    spawn.position = {-55, 0, 10};
    spawn.post = 0;
    spawn.vehicle = {0, -1};
    spawn.respawn_time = 60;
    field.vehicle_spawns = {spawn};
    // It burns once someone's at it: destroyed some seconds after.
    field.damage_regions.push_back({{.center = {-55, 0, 10}, .size = {12, 6, 12}}, 0, 6});
    Field f(field);
    GameClient& a = f.join("a");  // the Empire
    GameClient* driver = nullptr;
    if (ride == Ride::gunner) {
        f.join("b");  // the Rebellion's, so the driver is the Empire's too
        driver = &f.join("driver");
    }
    f.run(1.0);  // (past the warmup's end, which sends everyone back to spawn)
    Loadout carried;
    WeaponDef rifle;
    rifle.name = "rifle";
    rifle.ammo_class = AmmoClass::standard;
    rifle.rounds_per_clip = 0;
    rifle.heat_per_shot = 0.0;
    rifle.shot_delay = 0.2;
    carried.weapons = {rifle, std::nullopt, std::nullopt};
    carried.unified_standard_ammo = 120;  // (their stack's, as a hub hands it over)
    f.server->set_player_loadouts(a.entity_id(), {carried});
    int reported = -2;
    f.server->on_match_progress = [&](const PlayerResult& p) {
        if (p.name == "a") reported = p.remaining_std_ammo;
    };
    a.request_spawn(0, 0);
    if (driver != nullptr) driver->request_spawn(0, 0);
    f.run(1.0);
    CHECK(a.alive());
    // A second's fire on foot: some of the 120 spent.
    f.run(1.0, [&] { a.set_input({.fire = true}); });
    f.run(1.2, [&] { a.set_input({}); });
    const int on_foot = reported;
    CHECK(on_foot > 0 && on_foot < 120);
    const Vec3 at = a.vehicles().empty() ? Vec3{} : a.vehicles()[0].position;
    const auto board = [&](GameClient& c) {
        f.run(4, [&] {
            const Vec3 d = at - c.predicted().position;
            c.set_input({.forward = std::hypot(d.x, d.z) > 1.5 ? 1.0 : 0.0, .yaw = std::atan2(-d.x, -d.z)});
        });
        f.run(0.1, [&] { c.set_input({.use = true}); });
        f.run(0.3, [&] { c.set_input({}); });
        CHECK(c.predicted().vehicle == 0);
    };
    if (driver != nullptr) board(*driver);
    board(a);
    CHECK(a.predicted().seat == (ride == Ride::gunner ? 1 : 0));
    // Aboard, firing its gun a while: the soldier's rounds unchanged.
    f.run(3.0, [&] { a.set_input({.fire = true}); });
    f.run(1.2, [&] { a.set_input({}); });
    CHECK(a.predicted().vehicle == 0 && reported == on_foot);
    // Still aboard when it blows up: still theirs, dead and respawned.
    f.run(20, [&] {
        a.set_input({});
        if (driver != nullptr) driver->set_input({});
    });
    std::printf("vehicle ammo (ride %d): 120 brought, %d left on foot, %d after it blew up under them\n", int(ride),
                on_foot, reported);
    CHECK(a.self().deaths == 1 && reported == on_foot);
    a.request_spawn(0, 0);
    f.run(3.0);
    CHECK(a.alive() && reported == on_foot);
    const MoveState* s = f.server->state_of(a.entity_id());
    CHECK(s != nullptr && s->combat.weapons[primary_slot].reserve == on_foot);
}

// The same in the open world (request 341; a city battle's is): the stack in
// the inventory, through firing a ship's guns, a loadout saved aboard it, and
// its crash.
void test_world_vehicle_keeps_the_stack() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    const Heightfield ground = mesa_ground();
    const World world(ground);
    VehicleClass fighter = crash_fighter();
    fighter.name = "swg_speeder_bike";  // (what the catalog's mount item calls)
    WeaponDef gun;
    gun.name = "fighter_gun";
    gun.ammo_class = AmmoClass::standard;
    gun.rounds_per_clip = 0;
    gun.shot_delay = 0.15;
    fighter.loadout.weapons = {gun, std::nullopt, std::nullopt};
    MemoryCharacterStore store;
    const auto ch = store.create_character({0, "Vette", {0, 0, 100}, 0, "human", "male"});
    const auto rifle = store.grant_item({0, ch.id, "wp_rifle_e11", ItemGrade::standard, "", "{}"});
    const auto stack = store.grant_item({0, ch.id, std::string(standard_ammo_item), ItemGrade::standard, "", "{}", 500});
    const auto mount = store.grant_item({0, ch.id, "vehicle_speeder_bike", ItemGrade::standard, "", "{}"});
    store.set_extra(ch.id, standard_ammo_grant_key, "1");
    CharacterLoadout loadout;
    loadout.slot_index = 0;
    loadout.name = "A";
    loadout.primary_id = rifle.id;
    loadout.gear_ids["ammo_standard"] = stack.id;
    store.save_loadout(ch.id, loadout);
    net::LoopbackHub hub;
    net::LoopbackLink server_link{hub, {1, 1}};
    net::LoopbackLink client_link{hub, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.world_vehicles = {fighter};
    config.pvp_enabled = false;
    config.spawn = {0, 0, 100};
    config.respawn_delay = 0.5;
    GameServer server(server_link, world, config, &store);
    ClientConfig cc{.server = {1, 1}, .name = "Vette"};
    cc.world_vehicles = {fighter};
    GameClient pilot(client_link, world, cc);
    double now = 0;
    const auto run = [&](double seconds, const GameClient::Controls& controls) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60) {
            pilot.set_input(controls);
            server.update(now);
            pilot.update(now);
        }
    };
    const auto qty = [&] {
        for (const ItemInstance& inst : store.list_items(ch.id)) {
            if (inst.id == stack.id) return inst.quantity;
        }
        return 0;
    };
    run(0.5, {});
    CHECK(pilot.status() == GameClient::Status::connected);
    const uint32_t me = pilot.entity_id();
    run(1.0, {.fire = true});
    run(1.5, {});
    const int left = qty();
    CHECK(left > 0 && left < 500);
    pilot.use_item(mount.id);
    run(0.5, {});
    run(0.1, {.use = true});
    run(0.3, {});
    CHECK(server.state_of(me) != nullptr && server.state_of(me)->vehicle == 0);
    for (int i = 0; i < 5; ++i) {
        run(1.0, {.fire = true});
        run(0.2, {});
    }
    CHECK(qty() == left);
    if (!pilot.char_loadouts().empty()) {
        CharacterLoadout renamed = pilot.char_loadouts()[0];
        renamed.name = "Renamed";
        pilot.save_loadout(renamed);
        run(0.5, {});
    }
    CHECK(qty() == left);
    // Flown into the mesa's face at 150 m/s: destroyed, its pilot dead.
    if (const MoveState* in = server.state_of(me)) {
        MoveState s = *in;
        s.position = {0, 5, 0};
        s.velocity = {0, 0, -150};
        s.yaw = 0;
        s.pitch = 0;
        s.grounded = false;
        server.set_state(me, s);
    }
    run(1.5, {.forward = 1, .yaw = 0});
    CHECK(pilot.self().deaths == 1);
    run(5, {});
    CHECK(server.alive(me) && qty() == left);
    const MoveState* s = server.state_of(me);
    CHECK(s != nullptr && s->vehicle < 0);
    if (s != nullptr) {  // (clip and spare)
        const WeaponState& gun = s->combat.weapons[primary_slot];
        CHECK(gun.rounds + gun.reserve == left);
    }
    pilot.disconnect();
    run(0.2, {});
    CHECK(qty() == left);
}

// Landed ships are solid to players on foot (the owner, 2026-12-30: "yes,
// landed ships should block players", following admin report 375), in the
// shape that's drawn: a ship standing high on legs (the droid starfighter's
// body 5 m up on its folded wings) stops a body at its legs and lets it walk
// under its belly between them. One landed on a body, or summoned onto it,
// never shuts it in: it walks out, and is stopped coming back. Its pilot gets
// out clear of it. A low part is stepped onto and stood on.
void test_landed_solids() {
    // Its landed pose: a body 5-8 m up over 6 x 6 m on two legs (plates
    // from the ground up to it, 2 m long, at x = -2.75 and 2.75).
    std::vector<std::array<Vec3, 3>> drawn;
    const auto quad = [&](Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
        drawn.push_back({a, b, c});
        drawn.push_back({a, c, d});
    };
    quad({-3, 5, -3}, {3, 5, -3}, {3, 5, 3}, {-3, 5, 3});
    quad({-3, 8, -3}, {3, 8, -3}, {3, 8, 3}, {-3, 8, 3});
    for (const double x : {-2.75, 2.75}) quad({x, 0, -1}, {x, 0, 1}, {x, 5, 1}, {x, 5, -1});
    const auto solids = landed_solids_of(drawn);
    // Its legs only, each from the ground to its body; nothing over its middle.
    CHECK(solids.size() == 2);
    for (const auto& [lo, hi] : solids) {
        CHECK(lo.y < 0.1 && hi.y > 7.9 && lo.z <= -1 && hi.z >= 1 && hi.x - lo.x <= 0.6);
        CHECK(!(lo.x < 0 && hi.x > 0));
    }
    VehicleClass ship;
    ship.name = "test_lander";
    ship.kind = VehicleKind::flyer;
    ship.bounds_min = {-3, 3, -3}, ship.bounds_max = {3, 6, 3};
    ship.landed_min = {-3, 0, -3}, ship.landed_max = {3, 8, 3}, ship.has_landed_box = true;
    ship.landed_height = 0;
    ship.landed_solids = solids;
    Heightfield flat{101, 1.0, -50, -50, std::vector<float>(101 * 101, 0.0f)};
    const World world(flat);
    // At the origin, yaw 0 (its model turned half round: its legs at world
    // x -3..-2.5 and 2.5..3).
    std::vector<MoveBlocker> blockers;
    add_landed_blockers(ship, {0, 0, 0}, 0, {40, 0, 0}, blockers);
    CHECK(blockers.empty());  // (far off: none)
    add_landed_blockers(ship, {0, 0, 0}, 0, {-5, 0, 0}, blockers);
    CHECK(blockers.size() == 2);
    MoveParams params;
    params.blockers = blockers;
    const auto walk = [&](MoveState s, float yaw, double seconds) {
        MoveInput in;
        in.forward = 127;
        in.yaw = yaw;
        for (double t = 0; t < seconds; t += dt) s = simulate_move(s, in, world, params, dt);
        return s;
    };
    const float east = float(-std::numbers::pi / 2), west = float(std::numbers::pi / 2);
    const float south = float(std::numbers::pi);  // (toward +z)
    MoveState body;
    body.position = {-8, 0, 0};
    // Into its leg: stopped against it, a body's radius off.
    MoveState stopped = walk(body, east, 2);
    CHECK(near(stopped.position.x, -3 - params.radius, 1e-6) && near(stopped.position.z, 0, 1e-3));
    // Under its belly between its legs: through.
    body.position = {0, 0, -8};
    MoveState under = walk(body, south, 2.5);
    CHECK(under.position.z > 8 && near(under.position.x, 0, 1e-3) && near(under.position.y, 0, 1e-9));
    // As one box (no LandedSolid), its belly would have stopped it.
    VehicleClass boxed = ship;
    boxed.landed_solids.clear();
    std::vector<MoveBlocker> whole;
    add_landed_blockers(boxed, {0, 0, 0}, 0, {0, 0, -5}, whole);
    CHECK(whole.size() == 1);
    params.blockers = whole;
    CHECK(walk(body, south, 2.5).position.z < -3);
    params.blockers = blockers;
    // Landed on a body (its middle in its leg): it walks out, then is stopped coming back.
    body.position = {-2.75, 0, 0};
    MoveState out = walk(body, west, 1);
    CHECK(out.position.x < -4);
    CHECK(near(walk(out, east, 2).position.x, -3 - params.radius, 1e-6));
    // Landed right beside it (its middle out, its body in): pushed clear.
    body.position = {-3.1, 0, 0};
    CHECK(near(walk(body, east, dt / 2).position.x, -3 - params.radius, 1e-6));
    // Its pilot gets out clear of its legs (and of its whole landed box).
    MoveState parked;
    parked.position = {0, 0, 0};
    parked.vehicle = 0;
    parked.grounded = true;
    const Vec3 exit = vehicle_exit(world, parked, ship, MoveParams{});
    for (const MoveBlocker& b : blockers) {
        const double dx = exit.x - b.x, dz = exit.z - b.z;
        const double lx = dx * b.cos_yaw - dz * b.sin_yaw, lz = dx * b.sin_yaw + dz * b.cos_yaw;
        CHECK(std::abs(lx) >= b.half_x + params.radius || std::abs(lz) >= b.half_z + params.radius);
    }
    // A part a step high (a wing 0.4 m up) is stepped onto and stood on.
    MoveBlocker wing;
    wing.x = 10, wing.z = 0, wing.half_x = 1, wing.half_z = 1, wing.bottom = 0, wing.top = 0.4;
    params.blockers = std::span(&wing, 1);
    body.position = {7, 0, 0};
    MoveState on = walk(body, east, 3.0 / 7);
    CHECK(on.position.x > 9.2 && on.position.x < 10.8 && near(on.position.y, 0.4, 1e-9) && on.grounded);
    // A class file's LandedSolid lines, kept by a veteran on it and not by a
    // class with a model of its own.
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_landed_solids_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "test_lander.ini")
        << "[vehicle]\nName = test_lander\nKind = flyer\nModel = base.gltf\nBounds = -3 3 -3 3 6 3\n"
           "LandedBounds = -3 0 -3 3 8 3\nLandedSolid = -3 0 -1 -2.5 8 1.5\nLandedSolid = 2.5 0 -1 3 8 1.5\n";
    std::ofstream(dir / "test_lander_vet.ini") << "[vehicle]\nName = test_lander_vet\nBase = test_lander\n";
    std::ofstream(dir / "test_lander_own.ini")
        << "[vehicle]\nName = test_lander_own\nBase = test_lander\nModel = own.gltf\nBounds = -2 0 -3 2 2 3\n";
    const VehicleClass read = load_vehicle_class(dir / "test_lander.ini");
    CHECK(read.landed_solids.size() == 2 && near(read.landed_solids[1].first.x, 2.5, 1e-9) &&
          near(read.landed_solids[1].second.y, 8, 1e-9));
    CHECK(load_vehicle_class(dir / "test_lander_vet.ini").landed_solids.size() == 2);
    CHECK(load_vehicle_class(dir / "test_lander_own.ini").landed_solids.empty());
    std::filesystem::remove_all(dir);
    // The droid starfighter's own export (bf2tool export-vehicle 16 on): its
    // belly open to walk under, its legs solid.
    const auto exported =
        repo_root() / "game" / "imported_assets" / "vehicles" / "cis_fly_droidfighter_sc" / "cis_fly_droidfighter_sc.ini";
    if (std::filesystem::exists(exported)) {
        const VehicleClass vulture = load_vehicle_class(exported);
        if (!vulture.landed_solids.empty()) {
            const double feet = vulture.box(true).first.y;
            CHECK(std::any_of(vulture.landed_solids.begin(), vulture.landed_solids.end(),
                              [&](const auto& s) { return s.first.y < feet + 0.5; }));
            // (Under its middle: nothing lower than a head over its feet.)
            for (const auto& [lo, hi] : vulture.landed_solids) {
                if (lo.x < 0 && hi.x > 0 && lo.z < 0 && hi.z > 0) CHECK(lo.y > feet + 1.8);
            }
        } else {
            std::printf("landed solids: the droid starfighter's export has no LandedSolid (before export-vehicle 16)\n");
        }
    }
}

// Admin report 388 ("the weird barrier behavior still is there underneath
// the ship. i tried to walk straight throught the legs and it turned me"):
// the droid starfighter's own export, landed on its folded wings, its body
// 5-8 m up. A super battle droid's body (0.4 m round, 1.72 m tall: the
// widest a body moves) walks in under it from every side and straight on
// through, nose to tail and side to side, at every yaw, not turned aside;
// each of its four feet stops it. (The turning was the reticle's: its line
// stopped in the landed box we stood in, beside the eyes, and our yaw was
// aimed there; game/tests/drawn_hit_test.gd.)
void test_walk_under_droid_starfighter() {
    const auto exported =
        repo_root() / "game" / "imported_assets" / "vehicles" / "cis_fly_droidfighter_sc" / "cis_fly_droidfighter_sc.ini";
    if (!std::filesystem::exists(exported)) {
        std::printf("(the droid starfighter isn't exported here: walking under it unchecked)\n");
        return;
    }
    const VehicleClass vulture = load_vehicle_class(exported);
    if (vulture.landed_solids.empty()) {
        std::printf("(the droid starfighter's export has no LandedSolid: walking under it unchecked)\n");
        return;
    }
    const auto [box_lo, box_hi] = vulture.box(true);
    const double feet = box_lo.y;
    MoveParams params;
    params.radius = max_move_radius;
    params.height = 1.72;
    // Its ground on a 0.1 m grid round its landed box, open where the body
    // stands clear of every solid it meets as a wall (blocker_walls: from a
    // step over its feet to under its head), filled from a corner outside.
    constexpr double cell = 0.1;
    const double x0 = box_lo.x - 3, z0 = box_lo.z - 3;
    const int nx = int((box_hi.x + 3 - x0) / cell) + 1, nz = int((box_hi.z + 3 - z0) / cell) + 1;
    const auto walls = [&](const std::pair<Vec3, Vec3>& s) {
        return s.second.y > feet + params.step_up && s.first.y < feet + params.height;
    };
    const auto open = [&](int i, int k) {
        const double x = x0 + i * cell, z = z0 + k * cell;
        for (const auto& s : vulture.landed_solids) {
            if (!walls(s)) continue;
            const auto& [lo, hi] = s;
            if (x > lo.x - params.radius && x < hi.x + params.radius && z > lo.z - params.radius &&
                z < hi.z + params.radius) {
                return false;
            }
        }
        return true;
    };
    std::vector<uint8_t> reached(size_t(nx) * size_t(nz), 0);
    std::vector<std::pair<int, int>> todo{{0, 0}};
    reached[0] = 1;
    while (!todo.empty()) {
        const auto [i, k] = todo.back();
        todo.pop_back();
        for (const auto [di, dk] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
            const int a = i + di, b = k + dk;
            if (a < 0 || b < 0 || a >= nx || b >= nz || reached[size_t(b) * size_t(nx) + size_t(a)] || !open(a, b)) {
                continue;
            }
            reached[size_t(b) * size_t(nx) + size_t(a)] = 1;
            todo.push_back({a, b});
        }
    }
    // Every open place under its body (inside its feet's corners, a body's
    // width in from them) is walked to from outside: no pocket shut in.
    double lx = 1e9, hx = -1e9, lz = 1e9, hz = -1e9;
    for (const auto& s : vulture.landed_solids) {
        if (s.first.y > feet + 0.5) continue;  // (its feet: reaching the ground)
        lx = std::min(lx, s.second.x), hx = std::max(hx, s.first.x);
        lz = std::min(lz, s.second.z), hz = std::max(hz, s.first.z);
    }
    int under = 0, shut = 0;
    for (int k = 0; k < nz; ++k) {
        for (int i = 0; i < nx; ++i) {
            const double x = x0 + i * cell, z = z0 + k * cell;
            if (x < lx || x > hx || z < lz || z > hz || !open(i, k)) continue;
            ++under;
            if (!reached[size_t(k) * size_t(nx) + size_t(i)]) ++shut;
        }
    }
    std::printf("droid starfighter: %.1f m2 open under its body, %.2f m2 of it shut in\n", under * cell * cell,
                shut * cell * cell);
    CHECK(under * cell * cell > 20 && shut == 0);
    // Its four feet each reach the ground, one at each corner.
    int corners = 0;
    for (const int sx : {-1, 1}) {
        for (const int sz : {-1, 1}) {
            corners += std::any_of(vulture.landed_solids.begin(), vulture.landed_solids.end(), [&](const auto& s) {
                const double mx = (s.first.x + s.second.x) / 2, mz = (s.first.z + s.second.z) / 2;
                return s.first.y < feet + 0.5 && walls(s) && mx * sx > 2.5 && (mz - (box_lo.z + box_hi.z) / 2) * sz > 1;
            });
        }
    }
    CHECK(corners == 4);
    // Landed at the origin, at every yaw: walked straight through under it,
    // nose to tail and side to side, through its middle, the body comes out
    // the far side on its line (not turned aside), and walking into a foot
    // stops it there.
    Heightfield flat{101, 1.0, -50, -50, std::vector<float>(101 * 101, 0.0f)};
    const World world(flat);
    const Vec3 middle_local{(lx + hx) / 2, 0, (lz + hz) / 2};
    for (int deg = 0; deg < 360; deg += 30) {
        const double yaw = deg * std::numbers::pi / 180;
        MoveState ship;
        ship.position = {0, -feet, 0};
        ship.yaw = float(yaw);
        const Vec3 mid = vehicle_to_world(ship.position, yaw, middle_local);
        for (const Vec3 along : {Vec3{0, 0, 1}, Vec3{1, 0, 0}}) {
            const Vec3 way = vehicle_to_world({}, yaw, along);  // (world, flat)
            const float heading = float(std::atan2(-way.x, -way.z));
            MoveState body;
            body.position = {mid.x - way.x * 10, 0, mid.z - way.z * 10};
            body.grounded = true;
            MoveInput in;
            in.forward = 127;
            in.yaw = heading;
            for (double t = 0; t < 20.0 / params.run_speed; t += dt) {
                std::vector<MoveBlocker> blockers;
                add_landed_blockers(vulture, ship.position, yaw, body.position, blockers);
                params.blockers = blockers;
                body = simulate_move(body, in, world, params, dt);
                params.blockers = {};
            }
            const double ahead = (body.position.x - mid.x) * way.x + (body.position.z - mid.z) * way.z;
            const double aside = (body.position.x - mid.x) * way.z - (body.position.z - mid.z) * way.x;
            CHECK(ahead > 9 && std::abs(aside) < 1e-3);
            if (!(ahead > 9 && std::abs(aside) < 1e-3)) {
                std::printf("droid starfighter at yaw %d: through it %.2f m on, %.2f m aside\n", deg, ahead, aside);
            }
        }
        // Into its front left foot from outside, along its x: stopped short of it.
        for (const auto& s : vulture.landed_solids) {
            const double mx = (s.first.x + s.second.x) / 2, mz = (s.first.z + s.second.z) / 2;
            if (!(s.first.y < feet + 0.5 && walls(s) && mx < -2.5)) continue;
            const Vec3 foot = vehicle_to_world(ship.position, yaw, {mx, 0, mz});
            const Vec3 out = vehicle_to_world({}, yaw, {-1, 0, 0});  // (its left side, outward)
            MoveState body;
            body.position = {foot.x + out.x * 4, 0, foot.z + out.z * 4};
            body.grounded = true;
            MoveInput in;
            in.forward = 127;
            in.yaw = float(std::atan2(out.x, out.z));  // (toward the foot)
            for (double t = 0; t < 1.5; t += dt) {
                std::vector<MoveBlocker> blockers;
                add_landed_blockers(vulture, ship.position, yaw, body.position, blockers);
                params.blockers = blockers;
                body = simulate_move(body, in, world, params, dt);
                params.blockers = {};
            }
            const double left = (body.position.x - foot.x) * out.x + (body.position.z - foot.z) * out.z;
            CHECK(left > (s.second.x - s.first.x) / 2 + params.radius - 1e-6);
            break;
        }
    }
}

// Ground vehicles are solid to players on foot too, in the shape that's drawn
// (the owner, 2026-12-30: "lets handle speedersm tanks walkers bots and
// creatures then", following admin report 375): a tank stops a body at its
// side, a walker at its legs, and a body walks under an AT-AT's belly between
// them. A class file's Solid lines are read (a hover vehicle or walker
// without any is its Bounds whole, a turret without any isn't solid), and a
// class with a model of its own drops its base's. A vehicle's pieces carry
// its speed. Who rides one is never on foot: its driver gets out clear of it,
// and walking back to it is stopped within reach to get in. A flyer in the
// air is solid to no one. (Where: test_vehicles_outside_towns.)
void test_ground_vehicle_solids() {
    Heightfield flat{101, 1.0, -50, -50, std::vector<float>(101 * 101, 0.0f)};
    const World world(flat);
    MoveParams params;
    const auto walk = [&](MoveState s, float yaw, double seconds) {
        MoveInput in;
        in.forward = 127;
        in.yaw = yaw;
        for (double t = 0; t < seconds; t += dt) s = simulate_move(s, in, world, params, dt);
        return s;
    };
    const float east = float(-std::numbers::pi / 2), south = float(std::numbers::pi);  // (+x, +z)
    // A hover tank riding 0.5 m up, no Solid lines: its Bounds whole.
    VehicleClass tank;
    tank.name = "test_tank";
    tank.kind = VehicleKind::hover;
    tank.altitude = 0.5;
    tank.bounds_min = {-2.5, 0, -4.4};
    tank.bounds_max = {2.5, 2.4, 2.5};
    std::vector<MoveBlocker> blockers;
    add_vehicle_blockers(tank, {0, 0.5, 0}, 0, {}, true, {40, 0, 0}, blockers);
    CHECK(blockers.empty());  // (far off: none)
    add_vehicle_blockers(tank, {0, 0.5, 0}, 0, {1, 0, -2}, true, {-8, 0, 0}, blockers);
    CHECK(blockers.size() == 1 && near(blockers[0].vx, 1, 1e-9) &&
          near(blockers[0].vz, -2, 1e-9) && near(blockers[0].bottom, 0.5, 1e-9) && near(blockers[0].top, 2.9, 1e-9));
    params.blockers = blockers;
    MoveState body;
    body.position = {-8, 0, 0};
    // Into its side: stopped a body's radius off it.
    CHECK(near(walk(body, east, 2).position.x, -2.5 - params.radius, 1e-6));
    // A turret with no Solid lines isn't solid; with them, it is.
    VehicleClass gun = tank;
    gun.kind = VehicleKind::turret;
    std::vector<MoveBlocker> none;
    add_vehicle_blockers(gun, {0, 0, 0}, 0, {}, true, {-3, 0, 0}, none);
    CHECK(none.empty());
    gun.solids = {{Vec3{-1, 0, -1}, Vec3{1, 2, 1}}};
    add_vehicle_blockers(gun, {0, 0, 0}, 0, {}, true, {-3, 0, 0}, none);
    CHECK(none.size() == 1 && near(none[0].half_x, 1, 1e-9));
    // A walker: two legs (Solid lines) 12 m tall at its sides, its body over
    // them from 10 m up (no column of it starts low enough to walk into, so
    // the export writes none of it).
    VehicleClass walker;
    walker.name = "test_atat";
    walker.kind = VehicleKind::walker;
    walker.bounds_min = {-4.35, 0, -8.3};
    walker.bounds_max = {4.35, 20, 15};
    walker.solids = {{Vec3{-4, 0, -1}, Vec3{-3, 12, 1}}, {Vec3{3, 0, -1}, Vec3{4, 12, 1}}};
    std::vector<MoveBlocker> legs;
    add_vehicle_blockers(walker, {0, 0, 0}, 0, {}, true, {-10, 0, 0}, legs);
    CHECK(legs.size() == 2);
    params.blockers = legs;
    // Into a leg (yaw 0: its model turned half round, a leg at world x -4..-3).
    body.position = {-10, 0, 0};
    CHECK(near(walk(body, east, 2).position.x, -4 - params.radius, 1e-6));
    // Under its belly, between its legs: through (from outside its Bounds,
    // world z -15..8.3).
    body.position = {0, 0, -20};
    const MoveState under = walk(body, south, 5);
    CHECK(under.position.z > 10 && near(under.position.x, 0, 1e-3));
    // As one box (no Solid lines), its Bounds would have stopped it.
    VehicleClass boxed = walker;
    boxed.solids.clear();
    std::vector<MoveBlocker> whole;
    add_vehicle_blockers(boxed, {0, 0, 0}, 0, {}, true, {0, 0, -16}, whole);
    params.blockers = whole;
    CHECK(whole.size() == 1 && walk(body, south, 3.5).position.z < -15);
    // Its rider out: clear of every piece, and walking back to it stopped
    // within the bot's reach to get in (2 m from its box at the chest).
    params.blockers = blockers;
    MoveState driven;
    driven.position = {0, 0.5, 0};
    driven.vehicle = 0;
    const Vec3 out = vehicle_exit(world, driven, tank, MoveParams{});
    for (const MoveBlocker& b : blockers) {
        const double dx = out.x - b.x, dz = out.z - b.z;
        const double lx = dx * b.cos_yaw - dz * b.sin_yaw, lz = dx * b.sin_yaw + dz * b.cos_yaw;
        CHECK(std::abs(lx) >= b.half_x + params.radius || std::abs(lz) >= b.half_z + params.radius);
    }
    MoveState got_out;
    got_out.position = out;
    const float back = float(std::atan2(out.x, out.z));  // (toward the tank's middle)
    const MoveState at_it = walk(got_out, back, 2);
    CHECK(distance_to_vehicle(at_it.position + Vec3{0, 1.0, 0}, driven.position, 0, tank) < 2.0);
    // A flyer is solid only landed: in the air, none.
    VehicleClass ship;
    ship.kind = VehicleKind::flyer;
    ship.bounds_min = {-3, 0, -3};
    ship.bounds_max = {3, 2.5, 6};
    ship.landed_height = 0;
    std::vector<MoveBlocker> landed, flying;
    add_vehicle_blockers(ship, {0, 0, 0}, 0, {}, true, {0, 0, -8}, landed, 10);
    add_vehicle_blockers(ship, {0, 0, 0}, 0, {}, false, {0, 0, -8}, flying, 10);
    CHECK(landed.size() == 1 && flying.empty());
    // Class files: Solid read; kept by a class on it, dropped by one with its own model.
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_ground_solids_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "test_atat.ini")
        << "[vehicle]\nName = test_atat\nKind = walker\nModel = base.gltf\nBounds = -4.35 0 -8.3 4.35 20 15\n"
           "Solid = -4 0 -1 -3 12 1\nSolid = 3 0 -1 4 12 1\n";
    std::ofstream(dir / "test_atat_vet.ini") << "[vehicle]\nName = test_atat_vet\nBase = test_atat\n";
    std::ofstream(dir / "test_atat_own.ini")
        << "[vehicle]\nName = test_atat_own\nBase = test_atat\nModel = own.gltf\nBounds = -2 0 -3 2 2 3\n";
    const VehicleClass read = load_vehicle_class(dir / "test_atat.ini");
    CHECK(read.solids.size() == 2 && read.landed_solids.empty() && near(read.solids[1].first.x, 3, 1e-9) &&
          near(read.solids[1].second.y, 12, 1e-9));
    CHECK(load_vehicle_class(dir / "test_atat_vet.ini").solids.size() == 2);
    CHECK(load_vehicle_class(dir / "test_atat_own.ini").solids.empty());
    std::filesystem::remove_all(dir);
    // The AT-AT's own export (bf2tool export-vehicle 17 on: its legs as they
    // stand at rest): its legs reach the ground, and a body walks in from
    // outside to under the middle of its belly, between its front and rear
    // legs. Its foot pads nearly meet under its middle line, so a box there
    // is no fault; what matters is the way in. Every step of its clips swept
    // (export-vehicle 16) walled that space in: 178 places to stand under the
    // belly, none reachable.
    const auto exported = repo_root() / "game" / "imported_assets" / "vehicles" / "imp_walk_atat" / "imp_walk_atat.ini";
    if (std::filesystem::exists(exported)) {
        const VehicleClass atat = load_vehicle_class(exported);
        if (!atat.solids.empty()) {
            CHECK(std::any_of(atat.solids.begin(), atat.solids.end(), [](const auto& s) { return s.first.y < 0.5; }));
            // Its ground on a 0.1 m grid round it, a cell open where a body
            // (MoveStats' 0.3 m) stands clear of every box low enough to walk
            // into (starting under 1.8 m), filled from a corner outside it.
            constexpr double cell = 0.1, body = 0.3, walk_into = 1.8;
            const double x0 = atat.bounds_min.x - 3, z0 = atat.bounds_min.z - 3;
            const int nx = int((atat.bounds_max.x + 3 - x0) / cell) + 1;
            const int nz = int((atat.bounds_max.z + 3 - z0) / cell) + 1;
            const auto open = [&](int i, int k) {
                const double x = x0 + i * cell, z = z0 + k * cell;
                for (const auto& [lo, hi] : atat.solids) {
                    if (lo.y >= walk_into) continue;
                    const double dx = std::max({lo.x - x, 0.0, x - hi.x}), dz = std::max({lo.z - z, 0.0, z - hi.z});
                    if (dx * dx + dz * dz < body * body) return false;
                }
                return true;
            };
            std::vector<uint8_t> reached(size_t(nx) * size_t(nz), 0);
            std::vector<std::pair<int, int>> todo{{0, 0}};
            reached[0] = 1;
            while (!todo.empty()) {
                const auto [i, k] = todo.back();
                todo.pop_back();
                for (const auto [di, dk] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
                    const int a = i + di, b = k + dk;
                    if (a < 0 || b < 0 || a >= nx || b >= nz || reached[size_t(b) * size_t(nx) + size_t(a)]) continue;
                    if (!open(a, b)) continue;
                    reached[size_t(b) * size_t(nx) + size_t(a)] = 1;
                    todo.push_back({a, b});
                }
            }
            const int mi = int(std::lround(-x0 / cell)), mk = int(std::lround(-z0 / cell));
            CHECK(open(mi, mk));  // (room to stand under its middle)
            CHECK(reached[size_t(mk) * size_t(nx) + size_t(mi)]);  // (and a way in to it)
        } else {
            std::printf("ground solids: the AT-AT's export has no Solid (before export-vehicle 16)\n");
        }
    }
}

// A vehicle driven into a player on foot puts them aside of it (the owner,
// 2026-12-30; outside towns, as its blockers: test_vehicles_outside_towns):
// a speeder coming at a body standing in its way puts it out the
// side it stood on, never ahead of it, and never into a wall: with a wall on
// that side, out behind it. Standing still, a vehicle puts a body out its
// nearest side. One standing on a vehicle's top, or under a belly, isn't
// moved. Nothing hurts them.
void test_vehicle_shove() {
    Heightfield flat{101, 1.0, -50, -50, std::vector<float>(101 * 101, 0.0f)};
    const MoveParams body;
    // A speeder (yaw 0: going -z) at 25 m/s, its middle at the origin.
    const VehicleClass speeder = bike();
    std::vector<MoveBlocker> blockers;
    add_vehicle_blockers(speeder, {0, speeder.altitude, 0}, 0, {0, 0, -25}, true, {0, 0, 0}, blockers);
    CHECK(blockers.size() == 1);
    {
        const World world(flat);
        // In its way, a little to its +x: out on +x, its side, a radius clear.
        const Vec3 out = shove_out_of_blockers(world, {0.2, 0, 0}, blockers, body);
        CHECK(near(out.x, 0.5 + body.radius + 0.05, 1e-6) && near(out.z, 0, 1e-9));
        // Already clear of it: not moved.
        const Vec3 clear = shove_out_of_blockers(world, {2, 0, 0}, blockers, body);
        CHECK(near(clear.x, 2, 1e-9) && near(clear.z, 0, 1e-9));
    }
    {
        // A wall on that side, 0.6 m off its middle: never into it. Out behind
        // it (+z, the way it came from), not ahead.
        MapCollision wall;
        add_box(wall, {0.6, -1, -10}, {3, 4, 10});
        World world(flat);
        world.add_map_collision(wall);
        const Vec3 out = shove_out_of_blockers(world, {0.2, 0, 0}, blockers, body);
        CHECK(out.x < 0.6 - body.radius + 1e-6);
        CHECK(near(out.z, 1.5 + body.radius + 0.05, 1e-6) && near(out.x, 0.2, 1e-9));
        // Walled in both sides and behind (an alley's end): left where it is
        // (it walks out: simulate_move), never through a wall.
        MapCollision shut;
        add_box(shut, {0.6, -1, -10}, {3, 4, 10});
        add_box(shut, {-3, -1, -10}, {-0.6, 4, 10});
        add_box(shut, {-3, -1, 1.0}, {3, 4, 4});
        World boxed(flat);
        boxed.add_map_collision(shut);
        const Vec3 stays = shove_out_of_blockers(boxed, {0.2, 0, 0}, blockers, body);
        CHECK(near(stays.x, 0.2, 1e-9) && near(stays.z, 0, 1e-9));
    }
    const World world(flat);
    // Standing still (a tank parked on it, its middle 1 m into the tank's
    // -x side from its edge at x = -2.5): out its nearest side.
    VehicleClass tank;
    tank.kind = VehicleKind::hover;
    tank.bounds_min = {-2.5, 0, -4};
    tank.bounds_max = {2.5, 2.4, 4};
    std::vector<MoveBlocker> parked;
    add_vehicle_blockers(tank, {0, 0.5, 0}, 0, {}, true, {-1.5, 0, 0}, parked);
    const Vec3 out = shove_out_of_blockers(world, {-1.5, 0, 0}, parked, body);
    CHECK(near(out.x, -2.5 - body.radius - 0.05, 1e-6) && near(out.z, 0, 1e-9));
    // On its top (feet at 2.9 m) or under a walker's belly (from 10 m up): not moved.
    CHECK(near(shove_out_of_blockers(world, {-1.5, 2.9, 0}, parked, body).x, -1.5, 1e-9));
    MoveBlocker belly;
    belly.half_x = belly.half_z = 4, belly.bottom = 10, belly.top = 16, belly.vz = -2;
    CHECK(near(shove_out_of_blockers(world, {0, 0, 0}, std::span(&belly, 1), body).x, 0, 1e-9));
}

// Vehicles are solid to players on foot outside towns only, and to no bot
// (the owner, 2026-12-30: "maybe we disable speeder/ship collision for other
// players in cities so no blocking, and yeah we cant do full bot collision
// it will go pporly i think", then "Outside towns only" and "All walk
// through"). The rule: not in a town (or a player city), unless a city
// battle's area takes the spot in while it's on. On a server and its client
// (which knows the towns from the hub files, ClientConfig::town_areas): a
// city battle's tanks, one in Testville inside the battle's area, one past
// the area beside a town (East End, round its east side). A player walking
// into the first (in a town, in the battle) is stopped; into the second from
// the west (no town) stopped; from the east (in East End) through it. A bot
// walks through it. The client predicts each as the server has it.
void test_vehicles_outside_towns() {
    const std::vector<GroundCircle> circles{{{0, 0, 0}, 100}, {{500, 0, 0}, 50}};
    const GroundCircle area{{80, 0, 0}, 60};
    CHECK(!vehicles_block_at({10, 0, 10}, circles));           // in a town
    CHECK(!vehicles_block_at({520, 0, 0}, circles));           // in another
    CHECK(vehicles_block_at({200, 0, 0}, circles));            // between them
    CHECK(vehicles_block_at({300, 0, 0}, {}));                 // no towns (a match)
    CHECK(vehicles_block_at({50, 0, 0}, circles, &area));      // in a town and the battle's area: a battlefield
    CHECK(!vehicles_block_at({-50, 0, 0}, circles, &area));    // in the town, past the battle's area
    CHECK(vehicles_block_at({130, 0, 0}, circles, &area));     // past the town, in the battle's area

    Heightfield ground{301, 2.0, -300, -300, std::vector<float>(301 * 301, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;  // the open world
    VehicleClass tank;
    tank.name = "test_tank";
    tank.label = "Tank";
    tank.kind = VehicleKind::hover;
    tank.max_health = 3000;
    tank.altitude = 0.5;
    tank.bounds_min = {-2.5, 0, -4};
    tank.bounds_max = {2.5, 2.4, 4};
    config.world_vehicles = {tank};
    GameServer server{server_link, world, config, &store};
    server.bot_ticket = 77;
    server.set_towns({{"testville", "Testville", {0, 0, 0}, 100}, {"eastend", "East End", {145, 0, 0}, 16}});
    auto towns = std::make_shared<std::map<std::string, std::vector<GroundCircle>>>();
    (*towns)["testplanet"] = {{{0, 0, 0}, 100}, {{145, 0, 0}, 16}};  // (as load_galaxy_town_areas has them)
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> clients;
    const auto join = [&](const std::string& name, uint64_t ticket) -> GameClient& {
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(2 + links.size()), 1}));
        ClientConfig cc{.server = server_at, .name = name, .ticket = ticket};
        cc.world_vehicles = config.world_vehicles;
        cc.town_areas = towns;
        cc.planet = "testplanet";
        clients.push_back(std::make_unique<GameClient>(*links.back(), world, cc));
        return *clients.back();
    };
    GameClient& ann = join("Ann", 0);
    GameClient& bob = join("Bob", 0);
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            for (auto& c : clients) c->update(now);
        }
    };
    const auto put = [&](GameClient& who, Vec3 at) {
        MoveState s = *server.state_of(who.entity_id());
        s.position = at;
        s.velocity = {};
        server.set_state(who.entity_id(), s);
    };
    run(1.0);
    // The battle: Testville's, its area 60 m round its middle; a tank at
    // each spawn once the Empire holds the first post.
    CityBattleSetup setup;
    setup.town_name = "Testville";
    setup.town_id = "testville";
    setup.center = {0, 0, 0};
    setup.area_radius = 60;
    CommandPost post;
    post.name = "cp";
    post.label = "Post";
    post.radius = 8;
    post.position = {20, 0, 0};
    setup.posts.push_back(post);
    post.position = {-20, 0, 0};
    setup.posts.push_back(post);
    setup.staging = {Vec3{0, 0, 50}, Vec3{50, 0, 0}, Vec3{0, 0, -50}, Vec3{-50, 0, 0}};
    setup.tickets = 150;
    setup.bleed = 0.5;
    setup.warning = 1;
    setup.results = 2;
    setup.abandon_after = 1e9;
    const Vec3 in_battle{20, 0, 30}, past_it{130, 0, 0};
    setup.vehicle_spawns = {CityVehicleSpawn{.position = in_battle, .post = 0, .cls = "test_tank"},
                            CityVehicleSpawn{.position = past_it, .post = 0, .cls = "test_tank"}};
    server.start_city_battle(setup);
    server.add_city_bot("EB-1", 1);  // an Empire bot, as a hub drafts one
    GameClient& eb = join("EB-1", 77);
    put(ann, {-40, 0, 40});
    put(bob, {-40, 0, -40});
    run(1.5);
    ann.service(net::ServiceRequest::battle_side, "", 1, 0);  // the Empire
    bob.service(net::ServiceRequest::battle_side, "", 3, 0);  // the Separatists
    run(0.5);
    ann.request_spawn(0, int(setup.posts.size()));
    bob.request_spawn(0, int(setup.posts.size()));
    run(0.5);
    CHECK(server.alive(ann.entity_id()) && server.alive(bob.entity_id()) && server.alive(eb.entity_id()));
    put(eb, {20, 0, 0});
    run(setup.posts[0].capture_time + 2.5);
    CHECK(server.city_battle() && server.city_battle()->state().posts[0].owner == 1);
    int tanks = 0;
    for (const net::VehicleState& v : server.vehicles()) {
        if (std::hypot(v.position.x - in_battle.x, v.position.z - in_battle.z) < 1 ||
            std::hypot(v.position.x - past_it.x, v.position.z - past_it.z) < 1) {
            ++tanks;
        }
    }
    CHECK(tanks == 2);
    if (tanks != 2) return;
    // Walks `who` from `from` along `yaw` (east -pi/2, west pi/2) for
    // `seconds`, then stands: where the server has them. Its client
    // predicted it all as the server had it (no correction on the way).
    const auto walk = [&](GameClient& who, Vec3 from, double yaw, double seconds) {
        put(who, from);
        who.set_input(GameClient::Controls{});
        run(0.5);
        const auto corrections = who.stats().corrections;
        who.set_input(GameClient::Controls{.forward = 1, .yaw = yaw});
        run(seconds);
        who.set_input(GameClient::Controls{});
        run(0.5);
        CHECK(who.stats().corrections == corrections);
        const Vec3 at = server.state_of(who.entity_id())->position;
        CHECK(std::hypot(who.predicted().position.x - at.x, who.predicted().position.z - at.z) < 0.05);
        return at;
    };
    const double east = -std::numbers::pi / 2, west = std::numbers::pi / 2;
    const double radius = MoveParams{}.radius;
    // In Testville, in the battle's area: stopped at the tank's side (its
    // west side at x 17.5).
    const Vec3 stopped = walk(ann, {10, 0, 30}, east, 3);
    CHECK(near(stopped.x, 17.5 - radius, 0.05));
    // Past the area, west of the tank (out of East End): stopped at its
    // west side (x 127.5).
    const Vec3 outside = walk(ann, {121, 0, 0}, east, 3);
    CHECK(near(outside.x, 127.5 - radius, 0.05));
    // From the east, in East End (to x 129): through it, and on.
    const Vec3 through = walk(ann, {140, 0, 0}, west, 4);
    CHECK(through.x < 124);
    // The bot from the west, where it stopped Ann: through it.
    const Vec3 bot = walk(eb, {121, 0, 0}, east, 3.5);
    CHECK(bot.x > 134);
}

int main() {
    test_hover();
    test_hover_into_a_rise();
    test_hover_by_a_cellar();
    test_walker();
    test_vehicle_file();
    test_match_vehicles();
    test_vehicle_in_damage_region();
    test_fallen_out_with_a_vehicle();
    test_flyer_into_the_ground();
    test_flyer_crash_kills();
    test_gunner_seat();
    test_player_bumps_bot();
    test_bot_drives();
    test_bot_missiles_and_warning();
    test_bot_flies();
    test_bot_flies_round_rocks();
    test_turret_labels();
    test_turret();
    test_beam_weapon();
    test_vehicle_weapons_own_refire();
    test_flyer();
    test_flyer_lands_on_slope();
    test_flyer_fires_turning();
    test_flyer_city_hull();
    test_flyer_real_city_hulls();
    test_tilted_box();
    test_landed_box();
    test_vehicle_lag_compensation();
    test_shot_off_a_bike();
    test_bolts_from_under_a_landed_ship();
    test_killed_from_a_vehicle();
    for (const Ride ride : {Ride::bike, Ride::turret, Ride::gunner}) test_vehicle_guns_keep_the_soldiers_ammo(ride);
    test_world_vehicle_keeps_the_stack();
    test_tow_cable();
    test_world_vehicles();
    test_vehicle_exit();
    test_vehicle_exit_mos_eisley();
    test_battlefield_vehicle_spawns();
    test_vehicle_swaps();
    test_exported_wheels();
    test_landed_solids();
    test_walk_under_droid_starfighter();
    test_ground_vehicle_solids();
    test_vehicle_shove();
    test_vehicles_outside_towns();
    return swbfo::test::finish("vehicle_test");
}
