// Space combat simulation: 3D flight below origin, hangar-only landing,
// Space Assault scoring, ShieldLinks, DestroyLinks, TurretMainframes, turret
// control chairs, mobile transport spawns, automated turrets, and exported
// space battlefields / Mos Eisley hub integration.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <numbers>
#include <optional>
#include <vector>

#include "swbfo/core/aim_assist.h"
#include "swbfo/core/bot.h"
#include "swbfo/core/client.h"
#include "swbfo/core/conquest.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/hub.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/bytes.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/server.h"
#include "swbfo/core/vehicle.h"
#include "swbfo/core/world.h"
#include "test.h"

namespace swbfo::core {
namespace {

Heightfield flat_ground(float y = 0.0f) {
    return Heightfield(9, 100.0, -400.0, -400.0, std::vector<float>(81, y));
}

WeaponDef test_cannon() {
    WeaponDef w;
    w.name = "laser";
    w.projectile = Projectile::bolt;
    w.damage = 500;
    w.bolt_speed = 400;
    w.bolt_life = 2.0;
    w.shot_delay = 0.2;
    return w;
}

VehicleClass space_fighter(bool transport = false) {
    VehicleClass v;
    v.name = transport ? "test_transport" : "test_fighter";
    v.label = transport ? "Transport" : "Starfighter";
    v.kind = VehicleKind::flyer;
    v.is_transport = transport;
    if (transport) {
        v.spawn_points = {{0, 0, 0}};
    }
    v.max_health = 1000;
    v.max_speed = 80;
    v.min_speed = 25;
    v.boost_speed = 110;
    v.boost_acceleration = 60;
    v.turn_rate = 2.5;
    v.pitch_rate = 2.5;
    v.takeoff_time = 0.5;
    v.takeoff_height = 4;
    v.landing_speed = 12;
    v.landed_height = 0.5;
    v.energy_restore = 10;
    v.bounds_min = {-2, -1, -3};
    v.bounds_max = {2, 1, 3};
    v.loadout.weapons[0] = test_cannon();
    return v;
}

VehicleClass space_turret() {
    VehicleClass t;
    t.name = "test_turret";
    t.label = "Defense Turret";
    t.kind = VehicleKind::turret;
    t.max_health = 2000;
    t.turn_rate = 4.0;
    t.pitch_rate = 4.0;
    t.pitch_min = -0.8;
    t.pitch_max = 0.8;
    t.eye = {0, 1.5, 0};
    t.bounds_min = {-2, 0, -2};
    t.bounds_max = {2, 2, 2};
    t.loadout.weapons[0] = test_cannon();
    return t;
}

Loadout marine_loadout() {
    Loadout lo;
    lo.name = "Marine";
    lo.weapons[0] = test_cannon();
    return lo;
}

struct SpaceRig {
    Heightfield ground = flat_ground();
    World world{ground};
    net::LoopbackHub hub;
    net::LoopbackLink server_link{hub, {1, 1}};
    std::unique_ptr<GameServer> server;
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> clients;

    explicit SpaceRig(const Battlefield& field) {
        ServerConfig cfg;
        cfg.battlefield = field;
        cfg.respawn_delay = 1;
        server = std::make_unique<GameServer>(server_link, world, cfg);
    }

    GameClient& join(const std::string& name) {
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(10 + links.size()), 1}));
        ClientConfig cc{.server = {1, 1}, .name = name};
        cc.battlefield = server->match()->battlefield();
        clients.push_back(std::make_unique<GameClient>(*links.back(), world, cc));
        return *clients.back();
    }

    void step(double seconds, double t0 = 0) {
        constexpr double dt = 1.0 / 60.0;
        const int steps = int(std::round(seconds / dt));
        for (int i = 0; i < steps; ++i) {
            const double now = t0 + i * dt;
            server->update(now);
            for (auto& c : clients) {
                c->update(now);
            }
        }
    }
};

// A ship's pilot set flying at `at` (in the air: what a starfighter's
// assist and lock may hold, the owner, 2026-12-29), heading -z at `speed`.
void fly(SpaceRig& rig, const GameClient& pilot, Vec3 at, double speed = 25) {
    MoveState s = *rig.server->state_of(pilot.entity_id());
    s.position = at;
    s.velocity = {0, 0, -speed};
    s.yaw = 0;
    s.pitch = 0;
    s.roll = 0;
    s.grounded = false;
    rig.server->set_state(pilot.entity_id(), s);
}

void test_space_flight_and_hangar_landing() {
    Battlefield field;
    field.name = "Space Flight";
    field.score_limit = 180;
    field.min_fly_y = -1800;
    field.max_fly_y = 1800;
    DeathRegion hangar;
    hangar.shape = DeathRegion::Shape::box;
    hangar.center = {0, 0, 0};
    hangar.size = {40, 20, 40};
    field.landing_regions.push_back(hangar);
    DeathRegion abyss;
    abyss.shape = DeathRegion::Shape::box;
    abyss.center = {0, -1000, 0};
    abyss.size = {2000, 50, 2000};
    abyss.characters_only = true;
    field.death_regions.push_back(abyss);

    CHECK(field.is_space());
    CHECK(field.in_landing_region({0, 5, 0}));
    CHECK(!field.in_landing_region({200, 0, 0}));
    const Conquest c(field);
    CHECK(c.deadly({200, -1000, 200}, true));
    CHECK(!c.deadly({200, -1000, 200}, false));

    const Heightfield space_floor = flat_ground(-2000.0f);
    const World space_world(space_floor);
    const VehicleClass f = space_fighter();
    MoveState state;
    state.position = {0, 0.5, 0};
    state.grounded = true;
    constexpr double dt = 1.0 / 60.0;

    // On a hangar's deck, throttle alone doesn't take off: the jump button does.
    {
        const Heightfield deck = flat_ground(0.0f);
        const World deck_world(deck);
        MoveState lift;
        lift.position = {0, f.landed_height, 0};
        lift.grounded = true;
        MoveInput throttle;
        throttle.forward = 127;
        for (int i = 0; i < 60; ++i) {
            simulate_vehicle(lift, throttle, deck_world, f, dt, &field);
        }
        CHECK(lift.grounded);
        // Taking off, it rises straight up to its takeoff height, then flies on.
        throttle.buttons = MoveInput::jump;
        simulate_vehicle(lift, throttle, deck_world, f, dt, &field);
        CHECK(!lift.grounded);
        for (int i = 0; i < int(f.takeoff_time * 60) - 5; ++i) {
            simulate_vehicle(lift, throttle, deck_world, f, dt, &field);
        }
        CHECK(std::hypot(lift.position.x, lift.position.z) < 1e-6);
        CHECK(lift.position.y > f.landed_height + 0.5);
        for (int i = 0; i < 60; ++i) {
            simulate_vehicle(lift, throttle, deck_world, f, dt, &field);
        }
        CHECK(std::hypot(lift.position.x, lift.position.z) > 5.0);
    }

    // Take off and continuously turn right while pitching sharply down past y = 0.
    MoveInput input;
    input.forward = 127;
    input.buttons = MoveInput::jump;
    input.pitch = -1.25f;
    for (int i = 0; i < 6 * 60; ++i) {
        input.yaw -= float(1.2 * dt);
        simulate_vehicle(state, input, space_world, f, dt, &field);
    }
    CHECK(!state.grounded);
    CHECK(state.position.y < -50.0);  // dives below y = 0 in open space
    CHECK(state.pitch < -1.1);        // deeper than ground-map 1.0 rad pitch cap
    CHECK(state.roll > 0.05);         // banks into continuous right turns

    // Open-space slow fly near y = 0 does NOT land outside LandingRegion.
    const Heightfield hangar_floor = flat_ground(0.0f);
    const World hangar_world(hangar_floor);
    state.position = {250, 0.5, 0};
    state.velocity = {0, 0, -5};
    state.pitch = 0;
    state.yaw = 0;
    input = MoveInput{};
    input.forward = -127;
    simulate_vehicle(state, input, hangar_world, f, dt, &field);
    CHECK(!state.grounded);

    // Slow level approach with throttle back inside hangar LandingRegion DOES land smoothly.
    state.position = {0, 2.0, 0};
    state.velocity = {0, 0, -10};
    state.pitch = 0;
    for (int i = 0; i < 120; ++i) {
        simulate_vehicle(state, input, hangar_world, f, dt, &field);
    }
    CHECK(state.grounded);
    CHECK(state.velocity.length() < 1e-6);

    // The landing button sets it down from higher and faster, in a hangar.
    state.grounded = false;
    state.position = {0, 20.0, 0};
    state.velocity = {0, 0, -40};
    input = MoveInput{};
    input.forward = 127;
    input.buttons = MoveInput::crouch;
    for (int i = 0; i < 10 * 60 && !state.grounded; ++i) {
        simulate_vehicle(state, input, hangar_world, f, dt, &field);
    }
    CHECK(state.grounded);
    CHECK(std::abs(state.position.y - f.landed_height) < 1e-6);
    // ...but not out in open space.
    state.grounded = false;
    state.position = {250, 5.0, 0};
    state.velocity = {0, 0, -40};
    for (int i = 0; i < 60; ++i) {
        simulate_vehicle(state, input, hangar_world, f, dt, &field);
    }
    CHECK(!state.grounded);
}

void test_space_systems_and_scoring() {
    Battlefield field;
    field.name = "Space Assault Rules";
    field.score_limit = 50;
    field.warmup = 0;
    field.results = 5;
    field.min_players = 1;
    field.min_x = -2000;
    field.max_x = 2000;
    field.min_z = -2000;
    field.max_z = 2000;
    field.teams[0] = {"Empire", {marine_loadout()}};
    field.teams[1] = {"Rebellion", {marine_loadout()}};
    field.vehicles = {space_fighter(), space_turret()};

    CommandPost cp0{.name = "Imp", .position = {0, 0, 20}, .owner = 0, .capturable = false};
    cp0.spawn_points = {{0, 0, 20}};
    cp0.spawn_heights = true;
    CommandPost cp1{.name = "All", .position = {0, 0, -20}, .owner = 1, .capturable = false};
    cp1.spawn_points = {{0, 0, -20}};
    cp1.spawn_heights = true;
    field.posts = {cp0, cp1};

    for (int i = 0; i < 4; ++i) {
        Destructible d;
        d.name = "sys" + std::to_string(i);
        d.center = {double(i) * 20, 0, -100};
        d.half_size = {5, 5, 5};
        d.max_health = 100;
        field.destructibles.push_back(d);
    }
    field.shield_links.push_back({0, {1}});
    field.destroy_links.push_back({2, {3}});
    field.turret_mainframes.push_back({0, {"reb_turret"}});
    field.space_systems = {
        {0, 1, "shieldgen", 20, "Shields"},
        {1, 1, "bridge", 15, "Bridge"},
        {2, 1, "engines_int", 0, "Engine Console"},
        {3, 1, "engines", 15, "Main Engine"},
    };
    VehicleSpawn ts;
    ts.name = "reb_turret";
    ts.position = {50, 0, -50};
    ts.vehicle = {1, 1};
    ts.turret_team = 1;
    field.vehicle_spawns.push_back(ts);

    Conquest c(field);
    c.step(1.0 / 30.0, {}, 2);
    CHECK(c.state().phase == Phase::live);
    CHECK(c.destructible_shielded(1));
    CHECK(!c.damage_destructible(1, 500));  // blocked while shield generator stands
    CHECK(!c.turret_disabled("reb_turret"));
    CHECK(c.damage_destructible(0, 100));   // destroy shield generator -> unshields bridge & disables mainframe
    c.add_score(0, 20);
    CHECK(!c.destructible_shielded(1));
    CHECK(c.turret_disabled("reb_turret"));

    // The shield is a pool, shot down from outside too: it takes hits,
    // grows back, and emptied, brings its generator down.
    {
        Battlefield pooled = field;
        pooled.shield_links[0].max_shield = 1000;
        pooled.shield_links[0].add_shield = 100;  // one target: 100 a second
        Conquest s(pooled);
        s.step(1.0 / 30.0, {}, 2);
        const Conquest::ShieldHit first = s.hit_shield(1, 400);
        CHECK(first.through == 0 && first.broken == -1 && std::abs(s.shield_left(0) - 600) < 1e-6);
        for (int i = 0; i < 30; ++i) s.step(1.0 / 30.0, {}, 2);
        CHECK(std::abs(s.shield_left(0) - 700) < 5);
        CHECK(s.destructible_shielded(1));
        const Conquest::ShieldHit second = s.hit_shield(1, 1000);
        CHECK(second.through > 290 && second.through < 310 && second.broken == 0);
        CHECK(!s.destructible_shielded(1));
    }
    // It grows back its share of every object its script lists, found or
    // not (Battlefront's AddShield = addShield / table.getn(objs)); the pool
    // is in the match state, for clients to show.
    {
        Battlefield pooled = field;
        pooled.shield_links[0].max_shield = 1000;
        pooled.shield_links[0].add_shield = 100;
        pooled.shield_links[0].objects = 4;  // 25 a second
        Conquest s(pooled);
        s.step(1.0 / 30.0, {}, 2);
        CHECK(s.state().shields.size() == 1 && s.state().shields[0] == 1000);
        s.hit_shield(1, 400);
        for (int i = 0; i < 30; ++i) s.step(1.0 / 30.0, {}, 2);
        CHECK(std::abs(s.shield_left(0) - 625) < 2);
        CHECK(s.state().shields[0] == s.shield_left(0));
    }
    // A hull piece (999999) shields its ship and is never hurt itself.
    {
        Battlefield hull = field;
        hull.destructibles[1].max_health = 999999;
        Conquest s(hull);
        s.step(1.0 / 30.0, {}, 2);
        CHECK(s.damage_destructible(0, 100));  // its generator down
        CHECK(!s.destructible_shielded(1));
        CHECK(!s.damage_destructible(1, 2e6) && s.destructible_alive(1));
        CHECK(s.state().destructibles[1] == 999999.0f);
    }

    c.killed(1, true);   // Rebel flyer destroyed -> +2 points for Empire
    c.killed(1, false);  // Rebel soldier killed -> +1 point for Empire
    c.step(1.0 / 30.0, {}, 2);
    CHECK(c.state().scores[0] == 23);

    c.add_score(0, 27);  // hits 50 score_limit -> Empire wins
    c.step(1.0 / 30.0, {}, 2);
    CHECK(c.state().phase == Phase::ended && c.state().winner == 0);

    // Server & client networked verification: player 0 kills player 1 on foot (+1 score).
    SpaceRig rig(field);
    auto& p0 = rig.join("ImpSoldier");
    auto& p1 = rig.join("RebTarget");
    rig.step(0.2);
    p0.request_spawn(0, 0);
    p1.request_spawn(0, 1);
    rig.step(0.5, 0.2);
    CHECK(p0.spawned() && p1.spawned());
    CHECK(p0.match() && p0.match()->score_limit == 50);

    GameClient::Controls fire;
    fire.fire = true;
    fire.yaw = 0;  // ImpSoldier at z=200 aims -Z toward RebTarget at z=-200
    p0.set_input(fire);
    rig.step(1.5, 0.7);
    CHECK(p0.match()->scores[0] >= 1);
}

void test_turret_chair_and_mobile_transport() {
    Battlefield field;
    field.name = "Transport And Chairs";
    field.score_limit = 180;
    field.warmup = 0;
    field.results = 5;
    field.min_players = 1;
    field.min_x = -1000;
    field.max_x = 1000;
    field.min_z = -1000;
    field.max_z = 1000;
    field.min_fly_y = -500;
    field.max_fly_y = 500;
    field.teams[0] = {"Rebellion", {marine_loadout()}};
    field.teams[1] = {"Empire", {marine_loadout()}};
    field.vehicles = {space_fighter(true), space_turret()};

    DeathRegion hangar;
    hangar.shape = DeathRegion::Shape::box;
    hangar.center = {0, 0, 0};
    hangar.size = {80, 30, 80};
    field.landing_regions.push_back(hangar);

    CommandPost cp0{.name = "AllHangar", .position = {0, 0, 10}, .owner = 0, .capturable = false};
    cp0.spawn_points = {{0, 0, 0}};
    cp0.spawn_heights = true;
    CommandPost cp1{.name = "ImpHangar", .position = {0, 0, -500}, .owner = 1, .capturable = false};
    cp1.spawn_points = {{0, 0, -500}};
    cp1.spawn_heights = true;
    field.posts = {cp0, cp1};

    VehicleSpawn gunship;
    gunship.name = "gunship";
    gunship.position = {20, 0.5, 0};
    gunship.post = 0;
    gunship.vehicle = {0, -1};
    field.vehicle_spawns.push_back(gunship);

    VehicleSpawn turret;
    turret.name = "all_turret";
    turret.position = {0, 10, -200};
    turret.post = 0;
    turret.vehicle = {1, -1};
    turret.turret_team = 0;
    field.vehicle_spawns.push_back(turret);

    field.turret_chairs.push_back({.name = "chair1", .position = {0, 0, 0}, .yaw = 0, .team = 0});

    SpaceRig rig(field);
    auto& p0 = rig.join("ChairUser");      // Team 0 (Rebellion)
    auto& enemy = rig.join("EnemySpot");   // Team 1 (Empire)
    auto& p1 = rig.join("MobilePassenger"); // Team 0 (Rebellion)
    rig.step(0.2);
    p0.request_spawn(0, 0);
    enemy.request_spawn(0, 1);
    rig.step(0.5, 0.2);
    CHECK(p0.spawned());

    // Board remote hull turret via turret chair, then exit back to the chair inside the ship.
    GameClient::Controls use;
    use.use = true;
    p0.set_input(use);
    rig.step(0.15, 0.7);
    CHECK(p0.predicted().vehicle == 1);  // sitting in remote turret

    p0.set_input(GameClient::Controls{});
    rig.step(0.25, 0.85);
    p0.set_input(use);
    rig.step(0.15, 1.1);
    CHECK(p0.predicted().vehicle < 0);
    CHECK((p0.predicted().position - Vec3{0, 0, 0}).length() < 3.0);

    // Move near transport, board it, fly out so mobile_spawn becomes active, and spawn p1 onto it.
    p0.set_input(GameClient::Controls{});
    rig.step(0.3, 1.25);
    GameClient::Controls right;
    right.right = 1.0;
    right.yaw = 0;
    for (int i = 0; i < 240; ++i) {
        p0.set_input(right);
        rig.step(1.0 / 60.0, 1.55 + i / 60.0);
        if ((p0.predicted().position - Vec3{20, 0, 0}).length() < 4.5) break;
    }
    p0.set_input(use);
    rig.step(0.15, 5.6);
    CHECK(p0.predicted().vehicle == 0);

    GameClient::Controls fly;
    fly.forward = 1.0;
    p0.set_input(fly);
    rig.step(2.0, 5.75);
    CHECK(!p0.vehicles().empty() && (p0.vehicles()[0].flags & net::VehicleState::flag_mobile_spawn) != 0);

    p1.request_spawn(0, int(field.posts.size()));  // mobile transport post index
    rig.step(0.3, 7.75);
    CHECK(p1.spawned() && p1.alive());
}

void test_exported_space_assets() {
    const std::filesystem::path root = std::filesystem::current_path();
    std::filesystem::path game;
    for (auto dir = root; !dir.empty(); dir = dir.parent_path()) {
        if (std::filesystem::exists(dir / "game" / "battlefields")) {
            game = dir / "game";
            break;
        }
    }
    if (game.empty() || !std::filesystem::exists(game / "imported_assets" / "maps" / "spa1" / "spa1_assault.ini")) {
        return;  // exported BF2 assets absent on CI/clean tree
    }
    const HubConfig mos_eisley = load_hub(game / "hubs" / "mos_eisley.ini");
    CHECK(mos_eisley.battlefields.size() >= 19);

    for (const char* name : {"space_yavin.ini", "space_hoth.ini", "space_tatooine.ini", "space_kashyyyk.ini",
                             "space_mygeeto.ini", "space_felucia.ini"}) {
        const Battlefield f = load_battlefield(game / "battlefields" / name);
        CHECK(f.is_space());
        CHECK(f.score_limit == 500);  // the battlefield's, over its map's 180 (docs/SHIPS.md)
        CHECK(f.posts.size() == 2);
        CHECK(!f.landing_regions.empty());
        CHECK(!f.turret_chairs.empty());
        CHECK(!f.space_systems.empty());
        CHECK(!f.vehicles.empty());
        // Bots on foot go for each ship's shield generator and turret mainframe.
        int targeted = 0;
        for (const SpaceSystem& sys : f.space_systems) {
            if (sys.kind == "shieldgen" || sys.kind == "autodefense") {
                const auto& atk = f.destructibles[size_t(sys.destructible)].attackers;
                CHECK(std::find(atk.begin(), atk.end(), 1 - sys.owner_team) != atk.end());
                ++targeted;
            }
        }
        CHECK(targeted == 4);
        // SystemPoints = 50: each scored system and frigate 50, a ship's
        // engines 50 between them; shield generators and mainframes nothing.
        std::array<double, 2> engines{};
        for (const SpaceSystem& sys : f.space_systems) {
            if (sys.kind == "engines") {
                engines[size_t(sys.owner_team)] += sys.points;
            } else if (sys.kind == "shieldgen" || sys.kind == "autodefense") {
                CHECK(sys.points == 0);
            } else {
                CHECK(std::abs(sys.points - 50) < 1e-9);
            }
        }
        CHECK(std::abs(engines[0] - 50) < 1e-9 && std::abs(engines[1] - 50) < 1e-9);

        // Every starfighter flies out of its hangar at full throttle: the
        // hangar shield (VehicleCollision CLEAR) stops soldiers, not ships.
        const auto world = load_world(f.terrain);
        for (const VehicleSpawn& s : f.vehicle_spawns) {
            for (const int index : s.vehicle) {
                if (index < 0 || f.vehicles[size_t(index)].kind != VehicleKind::flyer) {
                    continue;
                }
                MoveState state;
                state.position = s.position;
                state.yaw = float(s.yaw);
                state.grounded = true;
                MoveInput input;
                input.forward = 127;
                input.buttons = MoveInput::jump;  // take off
                input.yaw = float(s.yaw);
                for (int i = 0; i < 12 * 60; ++i) {
                    simulate_vehicle(state, input, *world, f.vehicles[size_t(index)], 1.0 / 60.0, &f);
                }
                const bool out = (state.position - s.position).length() > 300 && !f.in_landing_region(state.position);
                if (!out) {
                    std::fprintf(stderr, "%s: %s from %s stays in its hangar (at %.1f %.1f %.1f from %.1f %.1f %.1f, %s)\n",
                                 name, f.vehicles[size_t(index)].name.c_str(), s.name.c_str(), state.position.x,
                                 state.position.y, state.position.z, s.position.x, s.position.y, s.position.z,
                                 state.grounded ? "landed" : "flying");
                }
                CHECK(out);
            }
        }

        // And lands again: flying in over its spawn, 8 m up, at its least
        // speed, a press of the landing button (a frame of it) sets it down.
        for (const VehicleSpawn& s : f.vehicle_spawns) {
            for (const int index : s.vehicle) {
                if (index < 0 || f.vehicles[size_t(index)].kind != VehicleKind::flyer) {
                    continue;
                }
                const VehicleClass& cls = f.vehicles[size_t(index)];
                MoveState state;
                state.position = s.position + Vec3{0, 8, 0};
                state.yaw = float(s.yaw + 3.14159265);  // back in
                state.velocity = Vec3{std::sin(s.yaw), 0, std::cos(s.yaw)} * cls.min_speed;
                MoveInput input;
                input.buttons = MoveInput::crouch;
                input.yaw = state.yaw;
                for (int i = 0; i < 6 * 60 && !state.grounded; ++i) {
                    simulate_vehicle(state, input, *world, cls, 1.0 / 60.0, &f);
                    input.buttons = 0;
                }
                if (!state.grounded) {
                    std::fprintf(stderr, "%s: %s from %s doesn't land (at %.1f %.1f %.1f from %.1f %.1f %.1f; in a "
                                         "landing region: %d)\n",
                                 name, cls.name.c_str(), s.name.c_str(), state.position.x, state.position.y,
                                 state.position.z, s.position.x, s.position.y, s.position.z,
                                 int(f.in_landing_region(s.position + Vec3{0, 8, 0})));
                }
                CHECK(state.grounded);
            }
        }
    }
}

// A map triangle that stops characters but not vehicles (a hangar shield):
// a soldier walks into it, a starfighter flies through. A version 2 file
// (no vehicle bit) has vehicles meet what characters do.
void test_vehicle_collision_bit() {
    const Heightfield floor = flat_ground(-2000.0f);
    MapCollision collision;
    // A wall across z = -20, x -50..50, y -50..50, facing +z.
    collision.triangles.push_back({{-50, -50, -20}, {50, -50, -20}, {50, 50, -20}, blocks_characters | blocks_shots, 0});
    collision.triangles.push_back({{-50, -50, -20}, {50, 50, -20}, {-50, 50, -20}, blocks_characters | blocks_shots, 0});
    World world(floor);
    world.add_map_collision(collision);
    Vec3 velocity{0, 0, -10};
    const Vec3 walked = world.resolve_walls({0, 0, -19.0}, {0, 0, -19.8}, 0.5, 1.8, 0.3, velocity);
    CHECK(walked.z > -19.55);  // the soldier is held off it
    velocity = {0, 0, -10};
    const Vec3 flown = world.resolve_walls({0, 0, -19.0}, {0, 0, -19.8}, 0.5, 1.8, 0.3, velocity, blocks_vehicles);
    CHECK(std::abs(flown.z + 19.8) < 1e-9);  // the ship goes on
    CHECK(world.raycast_hit({0, 0, 0}, {0, 0, -40}).has_value());                    // shots stop
    CHECK(!world.raycast_hit({0, 0, 0}, {0, 0, -40}, blocks_vehicles).has_value());  // hulls don't

    // Saved and loaded (version 3), the bits stay; a version 2 file's
    // character-stopping triangles stop vehicles too.
    const auto path = std::filesystem::temp_directory_path() / "swbfo_space_test.collision";
    save_map_collision(collision, path);
    CHECK(load_map_collision(path).triangles[0].blocks == (blocks_characters | blocks_shots));
    {
        std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
        file.seekp(4);
        const uint32_t version = 2;
        file.write(reinterpret_cast<const char*>(&version), 4);
    }
    CHECK(load_map_collision(path).triangles[0].blocks == (blocks_characters | blocks_shots | blocks_vehicles));
    std::filesystem::remove(path);
}

// Battlefront's targeting in space: a starfighter's torpedoes lock on the
// ship held within LockOnAngle for LockTime and home only then; the Lock
// Target key takes the ship nearest the aim and clears it held. Only a craft
// in the air (the owner, 2026-12-29: "make sure that assist doesnt apply to
// anything on the ground"): an enemy turret right on the nose is never
// locked, the enemy fighter flying 4 degrees off it is.
void test_space_targeting() {
    Battlefield field;
    field.name = "Targeting";
    field.score_limit = 180;
    field.warmup = 0;
    field.results = 5;
    field.min_players = 1;
    field.min_x = -1000;
    field.max_x = 1000;
    field.min_z = -1000;
    field.max_z = 1000;
    field.min_fly_y = -500;
    field.max_fly_y = 500;
    field.teams[0] = {"Rebellion", {marine_loadout()}};
    field.teams[1] = {"Empire", {marine_loadout()}};
    VehicleClass fighter = space_fighter();
    WeaponDef torpedo;
    torpedo.name = "torpedo";
    torpedo.projectile = Projectile::missile;
    torpedo.damage = 300;
    torpedo.bolt_speed = 200;
    torpedo.bolt_life = 4;
    torpedo.shot_delay = 0.5;
    torpedo.lock_on_range = 550;
    torpedo.turn_rate = 3;
    torpedo.lock_on_angle = 6;
    torpedo.lock_off_angle = 10;
    torpedo.lock_time = 1.0;
    torpedo.target_lock_distance = 20000;
    torpedo.target_lock_lose = 25000;
    fighter.loadout.weapons[1] = torpedo;
    VehicleClass target = space_turret();
    target.loadout = Loadout{};  // (it doesn't shoot back)
    field.vehicles = {fighter, target};
    DeathRegion hangar;
    hangar.shape = DeathRegion::Shape::box;
    hangar.center = {0, 0, 0};
    hangar.size = {80, 30, 80};
    field.landing_regions.push_back(hangar);
    CommandPost cp0{.name = "AllHangar", .position = {0, 0, 10}, .owner = 0, .capturable = false};
    cp0.spawn_points = {{0, 0, 0}};
    cp0.spawn_heights = true;
    CommandPost cp1{.name = "ImpHangar", .position = {0, 0, 500}, .owner = 1, .capturable = false};
    cp1.spawn_points = {{0, 0, 500}};
    cp1.spawn_heights = true;
    field.posts = {cp0, cp1};
    VehicleSpawn ship;
    ship.name = "fighter";
    ship.position = {2, 0.5, 0};
    ship.post = 0;
    ship.vehicle = {0, -1};
    field.vehicle_spawns.push_back(ship);
    // An enemy turret right on its nose, 200 m off: on the reticle, but not
    // a craft in the air.
    VehicleSpawn turret;
    turret.name = "imp_turret";
    turret.position = {2, 0.5, -200};
    turret.post = 1;
    turret.vehicle = {-1, 1};
    turret.turret_team = 1;
    field.vehicle_spawns.push_back(turret);
    // The enemy's fighter, flown 300 m ahead, 4 degrees off its nose:
    // within LockOnAngle, but a torpedo flying straight passes it by.
    VehicleSpawn theirs;
    theirs.name = "theirs";
    theirs.position = {2, 0.5, 398};  // (by where its pilot spawns)
    theirs.post = 1;
    theirs.vehicle = {-1, 0};
    field.vehicle_spawns.push_back(theirs);

    SpaceRig rig(field);
    auto& pilot = rig.join("Pilot");
    auto& enemy = rig.join("Enemy");
    rig.step(0.2);
    pilot.request_spawn(0, 0);
    enemy.request_spawn(0, 1);
    rig.step(0.5, 0.2);
    CHECK(pilot.spawned() && enemy.spawned());
    GameClient::Controls use;
    use.use = true;
    pilot.set_input(use);
    enemy.set_input(use);
    rig.step(0.15, 0.7);
    CHECK(pilot.predicted().vehicle == 0 && enemy.predicted().vehicle == 0);
    enemy.set_input(GameClient::Controls{});
    fly(rig, enemy, {2 + 300 * std::tan(4 * 3.14159265 / 180), 1.5, -300});
    uint32_t turret_id = 0, enemy_id = 0;
    for (const net::VehicleState& v : pilot.vehicles()) {
        if (v.vehicle == 1) turret_id = v.id;
        if (v.vehicle == 0 && v.driver == enemy.entity_id()) enemy_id = v.id;
    }
    CHECK(turret_id != 0 && enemy_id != 0);
    const auto turret_health = [&] {
        for (const net::VehicleState& v : pilot.vehicles()) {
            if (v.id == enemy_id) return double(v.health);
        }
        return -1.0;
    };
    const double full = turret_health();

    // Held in the cone, its torpedoes lock over LockTime (on the fighter,
    // not the turret nearer its aim).
    pilot.set_input(GameClient::Controls{});
    rig.step(0.4, 0.85);
    CHECK(pilot.player_status().missile_target == enemy_id);
    CHECK(pilot.player_status().missile_lock > 0.2f && pilot.player_status().missile_lock < 0.6f);
    // Fired before it's locked, a torpedo flies straight by.
    GameClient::Controls fire;
    fire.secondary = true;
    pilot.set_input(fire);
    rig.step(1.0 / 60.0, 1.25);
    pilot.set_input(GameClient::Controls{});
    rig.step(2.5, 1.27);
    CHECK(pilot.player_status().missile_lock >= 1.0f);
    CHECK(turret_health() == full);
    // Locked, it homes.
    pilot.set_input(fire);
    rig.step(1.0 / 60.0, 3.8);
    pilot.set_input(GameClient::Controls{});
    rig.step(2.5, 3.82);
    CHECK(turret_health() < full);

    // The Lock Target key: a tap takes the ship ahead; held, it's cleared.
    CHECK(pilot.player_status().target == 0);
    pilot.send_target_request(net::TargetRequest::next);
    rig.step(0.1, 6.4);
    CHECK(pilot.player_status().target == enemy_id);
    pilot.send_target_request(net::TargetRequest::clear);
    rig.step(0.1, 6.5);
    CHECK(pilot.player_status().target == 0);
    // Auto Target: the ship hit, locked when none is (never the turret).
    pilot.send_target_request(net::TargetRequest::lock, turret_id);
    rig.step(0.1, 6.55);
    CHECK(pilot.player_status().target == 0);
    pilot.send_target_request(net::TargetRequest::lock, enemy_id);
    rig.step(0.1, 6.6);
    CHECK(pilot.player_status().target == enemy_id);
    CHECK(pilot.player_status().missile_target != turret_id);
    // Out of the ship, no targets.
    pilot.set_input(use);
    rig.step(0.15, 6.7);
    CHECK(pilot.predicted().vehicle < 0);
    CHECK(pilot.player_status().target == 0 && pilot.player_status().missile_target == 0);

    // On the wire.
    const net::TargetRequest request{net::TargetRequest::lock, 0xDEADBEEF};
    const net::Message back = net::decode(net::encode(request));
    CHECK(std::get_if<net::TargetRequest>(&back) != nullptr && *std::get_if<net::TargetRequest>(&back) == request);
    std::vector<uint8_t> bad = net::encode(request);
    bad[bad.size() - 5] = 7;  // no such action
    bool refused = false;
    try {
        net::decode(bad);
    } catch (const net::PacketError&) {
        refused = true;
    }
    CHECK(refused);
}

void test_aim_assist_math() {
    // Leading: a bolt sent the found way meets the target.
    const Vec3 muzzle{0, 0, 0};
    const Vec3 at{0, 0, -100};
    const Vec3 velocity{10, 0, 0};
    const auto way = lead_direction(muzzle, at, velocity, 100);
    CHECK(way.has_value());
    if (way) {
        const double t = 100 / std::sqrt(9900.0);
        CHECK((muzzle + *way * (100 * t) - (at + velocity * t)).length() < 1e-6);
    }
    CHECK(!lead_direction(muzzle, at, Vec3{0, 0, -200}, 100).has_value());  // faster away: never caught
    // Falling bolts are sent up by what they'll fall.
    const auto lobbed = lead_direction(muzzle, at, {}, 100, 10);
    CHECK(lobbed && std::abs(lobbed->y * 100 - 5) < 0.02);

    // Held near enough the middle (radius plus the reticle's degree),
    // never behind or past reach; or where it'll be met.
    const Vec3 ahead{0, 0, -1};
    const AssistTarget still{7, {6, 0, -300}, {}, 3};
    CHECK(assist_holds(muzzle, ahead, still, 1.0, 400, 800));
    CHECK(!assist_holds(muzzle, ahead, still, 0.1, 400, 800));  // a chaingun's 0.1
    CHECK(!assist_holds(muzzle, ahead, AssistTarget{7, {12, 0, -300}, {}, 3}, 1.0, 400, 800));
    CHECK(assist_holds(muzzle, ahead, AssistTarget{7, {12, 0, -300}, {}, 3}, 1.0, 400, 800, 1.5));  // server slack
    CHECK(!assist_holds(muzzle, ahead, AssistTarget{7, {0, 0, 300}, {}, 3}, 1.0, 400, 800));
    CHECK(!assist_holds(muzzle, ahead, AssistTarget{7, {0, 0, -900}, {}, 3}, 1.0, 400, 800));
    const AssistTarget crossing{7, {-40, 0, -300}, {50, 0, 0}, 3};  // into the aim: met 0.75 s on, at x -2.5
    CHECK(assist_holds(muzzle, ahead, crossing, 1.0, 400, 800));

    // The nearest the aim, or the locked one when it's held.
    const std::vector<AssistTarget> two{{1, {6, 0, -300}, {}, 3}, {2, {1, 0, -300}, {}, 3}};
    CHECK(pick_assist(muzzle, ahead, two, 1.0, 400, 800) == 2);
    CHECK(pick_assist(muzzle, ahead, two, 1.0, 400, 800, 1) == 1);
    CHECK(pick_assist(muzzle, ahead, two, 1.0, 400, 800, 9) == 2);
    CHECK(pick_assist(muzzle, Vec3{1, 0, 0}, two, 1.0, 400, 800) == 0);
}

// Damage a fighter's guns do, held on a target `offset` m beside their aim
// for a second, with `auto_aim_size` and the Aim Assist option `option`; and
// the ship the client's guns held. The target: an enemy's fighter flying
// away 300 m ahead (`flying`), else a turret there (never assisted onto:
// not a craft in the air, the owner, 2026-12-29).
std::pair<double, uint32_t> guns_on_target(double auto_aim_size, double offset, bool option = true,
                                           bool flying = true) {
    Battlefield field;
    field.name = "Assist";
    field.score_limit = 180;
    field.warmup = 0;
    field.results = 5;
    field.min_players = 1;
    field.min_x = -1000;
    field.max_x = 1000;
    field.min_z = -1000;
    field.max_z = 1000;
    field.min_fly_y = -500;
    field.max_fly_y = 500;
    field.teams[0] = {"Rebellion", {marine_loadout()}};
    field.teams[1] = {"Empire", {marine_loadout()}};
    VehicleClass fighter = space_fighter();
    fighter.loadout.weapons[0]->auto_aim_size = auto_aim_size;
    fighter.loadout.weapons[0]->bolt_gravity = 0;  // (as a starfighter's lasers, near enough)
    VehicleClass target = space_turret();
    target.loadout = Loadout{};
    field.vehicles = {fighter, target};
    DeathRegion hangar;
    hangar.shape = DeathRegion::Shape::box;
    hangar.center = {0, 0, 0};
    hangar.size = {80, 30, 80};
    field.landing_regions.push_back(hangar);
    CommandPost cp0{.name = "AllHangar", .position = {0, 0, 10}, .owner = 0, .capturable = false};
    cp0.spawn_points = {{0, 0, 0}};
    cp0.spawn_heights = true;
    CommandPost cp1{.name = "ImpHangar", .position = {0, 0, 500}, .owner = 1, .capturable = false};
    cp1.spawn_points = {{0, 0, 500}};
    cp1.spawn_heights = true;
    field.posts = {cp0, cp1};
    VehicleSpawn ship;
    ship.name = "fighter";
    ship.position = {2, 0.5, 0};
    ship.post = 0;
    ship.vehicle = {0, -1};
    field.vehicle_spawns.push_back(ship);
    if (flying) {
        VehicleSpawn theirs;
        theirs.name = "theirs";
        theirs.position = {2, 0.5, 398};  // (by where its pilot spawns)
        theirs.post = 1;
        theirs.vehicle = {-1, 0};
        field.vehicle_spawns.push_back(theirs);
    } else {
        VehicleSpawn turret;
        turret.name = "imp_turret";
        turret.position = {2 + offset, 0.5, -300};  // its middle level with the guns
        turret.post = 1;
        turret.vehicle = {-1, 1};
        turret.turret_team = 1;
        field.vehicle_spawns.push_back(turret);
    }

    SpaceRig rig(field);
    auto& pilot = rig.join("Pilot");
    auto& enemy = rig.join("Enemy");
    pilot.set_aim_assist(option);
    rig.step(0.2);
    pilot.request_spawn(0, 0);
    enemy.request_spawn(0, 1);
    rig.step(0.5, 0.2);
    GameClient::Controls use;
    use.use = true;
    pilot.set_input(use);
    if (flying) enemy.set_input(use);
    rig.step(0.15, 0.7);
    CHECK(pilot.predicted().vehicle == 0);
    pilot.set_input(GameClient::Controls{});
    enemy.set_input(GameClient::Controls{});
    if (flying) {
        // Its middle level with the guns (their muzzle 1 m over the ship).
        CHECK(enemy.predicted().vehicle == 0);
        fly(rig, enemy, {2 + offset, 1.5, -300});
    }
    rig.step(0.3, 0.85);
    uint32_t turret_id = 0;
    for (const net::VehicleState& v : pilot.vehicles()) {
        if (flying ? v.vehicle == 0 && v.driver == enemy.entity_id() : v.vehicle == 1) turret_id = v.id;
    }
    const auto turret_health = [&] {
        for (const net::VehicleState& v : pilot.vehicles()) {
            if (v.id == turret_id) return double(v.health);
        }
        return -1.0;
    };
    const double full = turret_health();
    const uint32_t held = pilot.assist_target();
    GameClient::Controls fire;
    fire.fire = true;
    pilot.set_input(fire);
    rig.step(1.0, 1.15);
    pilot.set_input(GameClient::Controls{});
    rig.step(1.0, 2.15);
    return {full - turret_health(), held == turret_id ? held : 0};
}

void test_incoming_missile() {
    // Two fighters, the enemy's 300 m ahead of ours, 4 degrees off its nose:
    // our locked torpedo homes on it, and its pilot is warned how far off.
    Battlefield field;
    field.name = "Incoming";
    field.score_limit = 180;
    field.warmup = 0;
    field.results = 5;
    field.min_players = 1;
    field.min_x = -1000;
    field.max_x = 1000;
    field.min_z = -1000;
    field.max_z = 1000;
    field.min_fly_y = -500;
    field.max_fly_y = 500;
    field.teams[0] = {"Rebellion", {marine_loadout()}};
    field.teams[1] = {"Empire", {marine_loadout()}};
    VehicleClass fighter = space_fighter();
    WeaponDef torpedo;
    torpedo.name = "torpedo";
    torpedo.projectile = Projectile::missile;
    torpedo.damage = 300;
    torpedo.bolt_speed = 200;
    torpedo.bolt_life = 4;
    torpedo.shot_delay = 0.5;
    torpedo.lock_on_range = 550;
    torpedo.turn_rate = 3;
    torpedo.lock_on_angle = 6;
    torpedo.lock_off_angle = 10;
    torpedo.lock_time = 1.0;
    fighter.loadout.weapons[1] = torpedo;
    field.vehicles = {fighter};
    DeathRegion hangar;
    hangar.shape = DeathRegion::Shape::box;
    hangar.center = {0, 0, 0};
    hangar.size = {80, 30, 80};
    field.landing_regions.push_back(hangar);
    const double ahead_x = 2 + 300 * std::tan(4 * 3.14159265 / 180);
    CommandPost cp0{.name = "AllHangar", .position = {0, 0, 10}, .owner = 0, .capturable = false};
    cp0.spawn_points = {{0, 0, 0}};
    cp0.spawn_heights = true;
    CommandPost cp1{.name = "ImpHangar", .position = {ahead_x, 0, -290}, .owner = 1, .capturable = false};
    cp1.spawn_points = {{ahead_x - 2, 0, -300}};
    cp1.spawn_heights = true;
    field.posts = {cp0, cp1};
    VehicleSpawn ours;
    ours.name = "ours";
    ours.position = {2, 0.5, 0};
    ours.post = 0;
    ours.vehicle = {0, -1};
    field.vehicle_spawns.push_back(ours);
    VehicleSpawn theirs;
    theirs.name = "theirs";
    theirs.position = {ahead_x, 0.5, -300};
    theirs.post = 1;
    theirs.vehicle = {-1, 0};
    field.vehicle_spawns.push_back(theirs);

    SpaceRig rig(field);
    auto& pilot = rig.join("Pilot");
    auto& enemy = rig.join("Enemy");
    rig.step(0.2);
    pilot.request_spawn(0, 0);
    enemy.request_spawn(0, 1);
    rig.step(0.5, 0.2);
    CHECK(pilot.spawned() && enemy.spawned());
    GameClient::Controls use;
    use.use = true;
    pilot.set_input(use);
    enemy.set_input(use);
    rig.step(0.15, 0.7);
    CHECK(pilot.predicted().vehicle == 0 && enemy.predicted().vehicle == 0);
    pilot.set_input(GameClient::Controls{});
    enemy.set_input(GameClient::Controls{});
    fly(rig, enemy, {ahead_x, 0.5, -300});  // (in the air: lockable)
    rig.step(1.5, 0.85);
    CHECK(pilot.player_status().missile_lock >= 1.0f);
    CHECK(enemy.player_status().incoming_missile < 0);  // none yet
    GameClient::Controls fire;
    fire.secondary = true;
    pilot.set_input(fire);
    rig.step(1.0 / 60.0, 2.35);
    pilot.set_input(GameClient::Controls{});
    rig.step(0.3, 2.37);
    const float first = enemy.player_status().incoming_missile;
    CHECK(first > 0 && first < 300);
    rig.step(0.3, 2.67);
    const float later = enemy.player_status().incoming_missile;
    CHECK(later >= 0 && later < first);
    CHECK(pilot.player_status().incoming_missile < 0);  // not on ours
    rig.step(2.0, 2.97);
    CHECK(enemy.player_status().incoming_missile < 0);  // it's struck

    // On the wire.
    net::Snapshot snapshot;
    snapshot.you.incoming_missile = 123.5f;
    const net::Message back = net::decode(net::encode(snapshot));
    const auto* got = std::get_if<net::Snapshot>(&back);
    CHECK(got != nullptr && got->you.incoming_missile == 123.5f);
}

void test_bot_torpedo_lock() {
    // A bot in a fighter, an enemy pilot's 300 m off: it holds the enemy in
    // its torpedoes' cone until they lock, then fires (only locked ones home,
    // so the enemy is warned of one coming).
    Battlefield field;
    field.name = "Bot Lock";
    field.score_limit = 180;
    field.warmup = 0;
    field.results = 5;
    field.min_players = 1;
    field.min_x = -1000;
    field.max_x = 1000;
    field.min_z = -1000;
    field.max_z = 1000;
    field.min_fly_y = -500;
    field.max_fly_y = 500;
    field.teams[0] = {"Rebellion", {marine_loadout()}};
    field.teams[1] = {"Empire", {marine_loadout()}};
    VehicleClass fighter = space_fighter();
    WeaponDef torpedo;
    torpedo.name = "torpedo";
    torpedo.projectile = Projectile::missile;
    torpedo.damage = 300;
    torpedo.bolt_speed = 200;
    torpedo.bolt_life = 4;
    torpedo.shot_delay = 0.5;
    torpedo.lock_on_range = 550;
    torpedo.turn_rate = 3;
    torpedo.lock_on_angle = 6;
    torpedo.lock_off_angle = 10;
    // (Short, as concussion missiles' 0.1 s: the target sits on this rig's
    // floor, and the bot pulls up off it a pass or so in.)
    torpedo.lock_time = 0.25;
    fighter.loadout.weapons[1] = torpedo;
    field.vehicles = {fighter};
    DeathRegion hangar;
    hangar.shape = DeathRegion::Shape::box;
    hangar.center = {0, 0, 0};
    hangar.size = {80, 30, 80};
    field.landing_regions.push_back(hangar);
    CommandPost cp0{.name = "AllHangar", .position = {0, 0, 10}, .owner = 0, .capturable = false};
    cp0.spawn_points = {{0, 0, 0}};
    cp0.spawn_heights = true;
    CommandPost cp1{.name = "ImpPost", .position = {0, 0, -290}, .owner = 1, .capturable = false};
    cp1.spawn_points = {{0, 0, -300}};
    cp1.spawn_heights = true;
    field.posts = {cp0, cp1};
    VehicleSpawn theirs;
    theirs.name = "target";
    theirs.position = {2, 0.5, 0};
    theirs.post = 0;
    theirs.vehicle = {0, -1};
    field.vehicle_spawns.push_back(theirs);
    VehicleSpawn bots;
    bots.name = "bot's";
    bots.position = {3, 0.5, -300};
    bots.post = 1;
    bots.vehicle = {-1, 0};
    field.vehicle_spawns.push_back(bots);

    SpaceRig rig(field);
    auto& target = rig.join("Target");  // (team 0: the first to join)
    auto& pilot = rig.join("Bot");      // (team 1)
    rig.step(0.2);
    target.request_spawn(0, 0);
    pilot.request_spawn(0, 1);
    rig.step(0.5, 0.2);
    // Each in its fighter (in space a bot summons its own on a pad: there are
    // none here, so it's seated as a player would be).
    GameClient::Controls use;
    use.use = true;
    target.set_input(use);
    pilot.set_input(use);
    rig.step(0.15, 0.7);
    target.set_input(GameClient::Controls{});
    pilot.set_input(GameClient::Controls{});
    CHECK(target.predicted().vehicle == 0);
    CHECK(pilot.self().team == 1);
    // In the air (a parked ship is never locked: the owner, 2026-12-29).
    fly(rig, target, {2, 20, 0});

    Bot bot(11);
    bool flew = false;
    bool warned = false;
    double now = 0.85;
    for (int i = 0; i < 60 * 20 && !warned; ++i, now += 1.0 / 60.0) {
        bot.update(pilot, rig.world, now);
        rig.step(1.0 / 60.0, now);
        flew = flew || pilot.predicted().vehicle == 0;
        warned = target.player_status().incoming_missile >= 0;
    }
    CHECK(flew);
    CHECK(warned);
}

void test_aim_assist() {
    // 6 m beside the guns' aim at 300 m: missed, unless assisted (within
    // the fighter's 3.7 m radius plus 300 tan 1 degree).
    CHECK(guns_on_target(0.0, 0).first > 0);  // (aimed at it, they hit)
    const auto [assisted, held] = guns_on_target(1.0, 6);
    CHECK(assisted > 0);
    CHECK(held != 0);
    const auto [unassisted, none] = guns_on_target(0.0, 6);
    CHECK(unassisted == 0);
    CHECK(none == 0);
    // Too far off to be held.
    const auto [wide, wide_held] = guns_on_target(1.0, 20);
    CHECK(wide == 0);
    CHECK(wide_held == 0);
    // The Aim Assist option off: none.
    const auto [off, off_held] = guns_on_target(1.0, 6, false);
    CHECK(off == 0);
    CHECK(off_held == 0);
    // A turret (not a craft in the air: the owner, 2026-12-29), never: hit
    // aimed at, missed 6 m off.
    CHECK(guns_on_target(0.0, 0, true, false).first > 0);
    const auto [turret, turret_held] = guns_on_target(1.0, 6, true, false);
    CHECK(turret == 0);
    CHECK(turret_held == 0);
}

// Bug report 223: a capital ship's ceiling gun (Battlefront II's
// tur_bldg_chaingun_roof, hung from the ceiling: its body 1.1 to 2.4 m over
// its origin) "is incompetent and unable to hit me". Its PitchLimits (-10 60)
// were read as an upright gun's, 10 down and 60 up, so it never aimed lower
// than 10 degrees and fired level over the heads of the soldiers under it.
// Hung, they run the other way: 10 up, 60 down, and it hits a soldier on the
// deck below it.
void test_ceiling_turret_hits_below() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_ceiling_turret_test";
    std::filesystem::create_directories(dir);
    const auto write_gun = [&](const std::string& name, const std::string& bounds) {
        std::ofstream(dir / (name + ".ini")) << "[vehicle]\nName = " << name
                                             << "\nKind = turret\nMaxHealth = 50.0\nMaxTurnSpeed = 5.0\n"
                                                "PitchLimits = -10 60\nYawLimits = -180 180\nBounds = "
                                             << bounds
                                             << "\n\n[weapon]\nName = test_gun\nProjectile = bolt\nShotDelay = 0.2\n"
                                                "MaxDamage = 50.0\nVelocity = 300\nGravity = 0\nLifeSpan = 2\n";
        return load_vehicle_class(dir / (name + ".ini"));
    };
    constexpr double deg = 3.14159265358979 / 180;
    const VehicleClass roof = write_gun("test_chaingun_roof", "-0.251 1.120 -0.606 0.251 2.366 1.182");
    CHECK(std::abs(roof.pitch_min + 60 * deg) < 1e-9 && std::abs(roof.pitch_max - 10 * deg) < 1e-9);
    // An upright gun's read as they were.
    const VehicleClass upright = write_gun("test_chaingun_floor", "-0.251 0.000 -0.606 0.251 2.366 1.182");
    CHECK(std::abs(upright.pitch_min + 10 * deg) < 1e-9 && std::abs(upright.pitch_max - 60 * deg) < 1e-9);

    Battlefield field;
    field.name = "Ceiling Gun";
    field.score_limit = 180;  // (a space battle: aboard everywhere, its guns automated)
    field.warmup = 0;
    field.results = 5;
    field.min_players = 1;
    field.min_x = field.min_z = -1000;
    field.max_x = field.max_z = 1000;
    field.min_fly_y = -500;
    field.max_fly_y = 500;
    field.teams[0] = {"Rebellion", {marine_loadout()}};
    field.teams[1] = {"Empire", {marine_loadout()}};
    field.vehicles = {roof};
    DeathRegion hangar;
    hangar.shape = DeathRegion::Shape::box;
    hangar.center = {0, 0, 0};
    hangar.size = {80, 30, 80};
    field.landing_regions.push_back(hangar);
    CommandPost cp0{.name = "AllHangar", .position = {5, 0, 0}, .owner = 0, .capturable = false};
    cp0.spawn_points = {{5, 0, 0}};
    cp0.spawn_heights = true;
    CommandPost cp1{.name = "ImpHangar", .position = {0, 0, -500}, .owner = 1, .capturable = false};
    cp1.spawn_points = {{0, 0, -500}};
    cp1.spawn_heights = true;
    field.posts = {cp0, cp1};
    // The Empire's gun hangs from a ceiling 5.5 m over the deck (its origin
    // 2.4 m under its mount, as the map places it); the Rebel stands 5 m off
    // its middle, some 30 degrees under its barrel.
    VehicleSpawn gun;
    gun.name = "imp_roof_gun";
    gun.position = {0, 3.2, 0};
    gun.post = 1;
    gun.vehicle = {-1, 0};
    gun.turret_team = 1;
    field.vehicle_spawns.push_back(gun);

    SpaceRig rig(field);
    auto& rebel = rig.join("Boarder");
    rig.step(0.2);
    rebel.request_spawn(0, 0);
    rig.step(0.5, 0.2);
    CHECK(rebel.spawned() && rebel.alive());
    const double full = rebel.health();
    CHECK(full > 0);
    rig.step(4.0, 0.7);
    CHECK(!rebel.alive() || rebel.health() < full);
}

// Admin report 356 (the owner, 2026-12-29: "the lasers justs seem to pass
// through they dont seem to collide"): a starfighter's lasers stop at the
// enemy capital ship, in a space battle as in a city battle
// (city_battle_test's test_city_ship_lasers). A Republic pilot over
// Kashyyyk in his hangar's fighter, held 80 m off the Separatists' ship,
// fires at its hull (his bolts strike where his guns point, none beyond),
// at each of its systems he can see (struck: its shield takes them while
// it holds) and at its turrets (they're harmed).
void test_capital_ship_lasers() {
    if (!std::filesystem::exists("game/imported_assets/maps/spa3/spa3_assault.ini")) {
        std::printf("test_capital_ship_lasers: no space maps here, skipped\n");
        return;
    }
    Battlefield field = load_battlefield("game/battlefields/space_kashyyyk.ini");
    field.warmup = 0;
    // (Its guns shoot back: his fighter outlasts them for the test.)
    for (VehicleClass& c : field.vehicles) {
        if (c.kind == VehicleKind::flyer) c.max_health = 1e9;
    }
    const std::shared_ptr<const World> world = load_battle_world(field);
    CHECK(world != nullptr);
    if (world == nullptr) return;
    net::LoopbackHub hub;
    net::LoopbackLink server_link{hub, {1, 1}};
    ServerConfig cfg;
    cfg.battlefield = field;
    cfg.respawn_delay = 1;
    GameServer server{server_link, *world, cfg};
    net::LoopbackLink link{hub, {10, 1}};
    ClientConfig cc{.server = {1, 1}, .name = "Pilot"};
    cc.battlefield = server.match()->battlefield();
    cc.team = 0;
    GameClient pilot{link, *world, cc};
    double now = 0;
    std::optional<MoveState> pinned;
    std::vector<net::Impact> impacts;
    std::vector<net::CombatEvent> events;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            if (pinned && server.state_of(pilot.entity_id())) {
                MoveState s = *server.state_of(pilot.entity_id());
                s.position = pinned->position;
                s.velocity = {};
                s.yaw = pinned->yaw;
                s.pitch = pinned->pitch;
                s.roll = 0;
                s.grounded = false;
                server.set_state(pilot.entity_id(), s);
            }
            server.update(now);
            pilot.update(now);
            for (const net::Impact& i : pilot.take_impacts()) {
                if (i.owner == pilot.entity_id()) impacts.push_back(i);
            }
            for (const net::CombatEvent& e : pilot.take_events()) {
                if (e.attacker == pilot.entity_id()) events.push_back(e);
            }
        }
    };
    run(0.5);
    const int team = pilot.self().team;
    CHECK(team == 0);
    int post = -1;
    for (size_t i = 0; i < field.posts.size(); ++i) {
        if (field.posts[i].owner == team) post = int(i);
    }
    CHECK(post >= 0);
    pilot.request_spawn(0, post);
    run(1.0);
    CHECK(pilot.alive());
    // The nearest of his side's fighters in his hangar.
    const VehicleClass* cls = nullptr;
    net::VehicleState ship{};
    double nearest = 1e300;
    const Vec3 feet = server.state_of(pilot.entity_id())->position;
    for (const net::VehicleState& v : server.vehicles()) {
        if (!v.alive || v.driver != 0 || size_t(v.vehicle) >= field.vehicles.size()) continue;
        const VehicleClass& c = field.vehicles[v.vehicle];
        if (c.kind != VehicleKind::flyer || c.is_transport || (v.team >= 0 && v.team != team)) continue;
        if (const double d = (v.position - feet).length(); d < nearest) {
            nearest = d;
            cls = &c;
            ship = v;
        }
    }
    CHECK(cls != nullptr);
    if (cls == nullptr) return;
    {
        const Vec3 beside = vehicle_to_world(ship.position, ship.yaw, {cls->bounds_max.x + 0.8, 0, 0});
        MoveState s = *server.state_of(pilot.entity_id());
        s.position = {beside.x, ship.position.y + 0.1, beside.z};
        s.velocity = {};
        server.set_state(pilot.entity_id(), s);
    }
    run(0.5);
    pilot.set_input(GameClient::Controls{.use = true});
    run(1.0 / 30.0);
    pilot.set_input({});
    run(0.5);
    const auto mine = [&]() -> std::optional<net::VehicleState> {
        for (const net::VehicleState& v : server.vehicles()) {
            if (v.alive && v.driver == pilot.entity_id()) return v;
        }
        return std::nullopt;
    };
    CHECK(mine().has_value());
    if (!mine()) return;
    std::printf("  capital ship lasers: the pilot in a %s\n", cls->name.c_str());
    // Fires for a second and a half from `muzzle` at `at`: his impacts.
    const auto fire_at = [&](Vec3 muzzle, Vec3 at) {
        const Vec3 d = (at - muzzle) * (1.0 / (at - muzzle).length());
        MoveState pose;
        pose.yaw = float(std::atan2(-d.x, -d.z));
        pose.pitch = float(std::asin(std::clamp(d.y, -1.0, 1.0)));
        pose.position = muzzle - vehicle_to_world({}, pose.yaw, cls->eye);
        pinned = pose;
        pilot.set_input(GameClient::Controls{.yaw = pose.yaw, .pitch = pose.pitch});
        run(0.4);
        impacts.clear();
        events.clear();
        pilot.set_input(GameClient::Controls{.yaw = pose.yaw, .pitch = pose.pitch, .fire = true});
        run(1.5);
        pilot.set_input(GameClient::Controls{.yaw = pose.yaw, .pitch = pose.pitch});
        run(1.0);
        return impacts;
    };
    // 26 ways round a point, 80 m out (k 13 none).
    const auto around = [](Vec3 at, int k) {
        const Vec3 dir{double(k % 3 - 1), double(k / 3 % 3 - 1), double(k / 9 - 1)};
        return at + dir * (80.0 / std::max(1e-9, dir.length()));
    };
    // The enemy ship: round its systems' middle.
    Vec3 middle;
    int counted = 0;
    for (const SpaceSystem& sys : field.space_systems) {
        if (sys.owner_team != 1 - team || sys.destructible < 0) continue;
        middle += field.destructibles[size_t(sys.destructible)].center;
        ++counted;
    }
    CHECK(counted > 0);
    middle = middle * (1.0 / std::max(1, counted));
    // Its hull: from 400 m out each way level, what's first toward its middle.
    int hull_tried = 0;
    for (int k = 0; k < 48 && hull_tried < 3; ++k) {
        const double a = k * std::numbers::pi / 8;
        const Vec3 far = middle + Vec3{std::cos(a), 0.6 * (k / 16) - 0.3, std::sin(a)} * 400.0;
        const auto first = world->raycast_hit(far, middle);
        if (!first) continue;
        const Vec3 hit = far + (middle - far) * first->t;
        const Vec3 back = (far - hit) * (1.0 / (far - hit).length());
        const Vec3 from = hit + back * 80.0;
        const auto again = world->raycast_hit(from, hit - back * 0.5);
        if (!again || std::abs(again->t * 80.5 - 80.0) > 0.5) continue;
        ++hull_tried;
        const std::vector<net::Impact> got = fire_at(from, hit);
        int on = 0, beyond = 0;
        for (const net::Impact& i : got) {
            const double along = (i.position - from).dot(back * -1.0);
            on += std::abs(along - 80.0) < 2.0;
            beyond += along > 82.0;
        }
        std::printf("  capital ship lasers: its hull: %zu impacts, %d on it, %d beyond\n", got.size(), on, beyond);
        CHECK(on > 0 && beyond == 0);
    }
    CHECK(hull_tried >= 2);
    // Its systems, each seen clear from 80 m some way.
    int systems_tried = 0;
    for (const SpaceSystem& sys : field.space_systems) {
        if (!mine()) break;
        if (sys.owner_team != 1 - team || sys.destructible < 0) continue;
        const Destructible& part = field.destructibles[size_t(sys.destructible)];
        std::optional<Vec3> seen;
        for (int k = 0; k < 27 && !seen; ++k) {
            if (k == 10 || k == 13 || k == 16) continue;  // (not straight up or down: a flyer's nose stops short)
            const Vec3 from = around(part.center, k);
            const auto first = world->raycast_hit(from, part.center);
            if (first && first->destructible == sys.destructible) seen = from;
        }
        if (!seen) continue;
        ++systems_tried;
        fire_at(*seen, part.center);
        int struck = 0;
        for (const net::CombatEvent& e : events) {
            struck += (e.kind == net::CombatEvent::shielded && e.victim == uint32_t(sys.destructible)) ||
                      e.kind == net::CombatEvent::hit;
        }
        std::printf("  capital ship lasers: its %s: %zu impacts, %d struck\n", sys.label.c_str(), impacts.size(), struck);
        CHECK(!impacts.empty() && struck > 0);
    }
    CHECK(systems_tried >= 2);
    // Its turrets.
    int turrets_tried = 0;
    for (const net::VehicleState& v : server.vehicles()) {
        if (turrets_tried >= 2 || !mine()) break;
        if (!v.alive || v.team != 1 - team || size_t(v.vehicle) >= field.vehicles.size()) continue;
        const VehicleClass& c = field.vehicles[v.vehicle];
        if (c.kind != VehicleKind::turret) continue;
        const Vec3 at = vehicle_to_world(v.position, v.yaw, (c.bounds_min + c.bounds_max) * 0.5);
        std::optional<Vec3> seen;
        for (int k = 0; k < 27 && !seen; ++k) {
            if (k == 10 || k == 13 || k == 16) continue;  // (not straight up or down: a flyer's nose stops short)
            const Vec3 from = around(at, k);
            const auto first = world->raycast_hit(from, at);
            if (!first || first->t * 80.0 > 80.0 - 2.0) seen = from;
        }
        if (!seen) continue;
        ++turrets_tried;
        const uint32_t id = v.id;
        const double health = double(v.health);
        fire_at(*seen, at);
        double after = 0;
        for (const net::VehicleState& w : server.vehicles()) {
            if (w.id == id) after = w.alive ? double(w.health) : 0;
        }
        std::printf("  capital ship lasers: its %s: %zu impacts, health %.0f -> %.0f\n", c.name.c_str(), impacts.size(),
                    health, after);
        CHECK(after < health);
    }
    CHECK(turrets_tried >= 1);
}

// An automated turret scatters less at a near mark than a far one (60% of
// its scatter up close). Bug report 223: its scatter went by the distance its
// search for flyers left behind, the full reach whenever its mark was a
// soldier, so a boarder 5 m off drew the scatter of one 380 m off.
void test_auto_turret_spread() {
    const double close = auto_turret_spread(5, 380), mid = auto_turret_spread(190, 380),
                 edge = auto_turret_spread(380, 380);
    CHECK(close > 0 && close < mid && mid < edge);
    CHECK(std::abs(close / edge - (0.6 + 0.4 * 5 / 380)) < 1e-9);
    CHECK(auto_turret_spread(0, 380) == auto_turret_spread(-1, 380));  // (none closer than nothing)
    CHECK(auto_turret_spread(1000, 380) == edge);                      // (none past its reach)
}

} // namespace
} // namespace swbfo::core

int main() {
    swbfo::core::test_space_flight_and_hangar_landing();
    swbfo::core::test_space_systems_and_scoring();
    swbfo::core::test_turret_chair_and_mobile_transport();
    swbfo::core::test_space_targeting();
    swbfo::core::test_aim_assist_math();
    swbfo::core::test_aim_assist();
    swbfo::core::test_incoming_missile();
    swbfo::core::test_bot_torpedo_lock();
    swbfo::core::test_vehicle_collision_bit();
    swbfo::core::test_ceiling_turret_hits_below();
    swbfo::core::test_auto_turret_spread();
    swbfo::core::test_exported_space_assets();
    swbfo::core::test_capital_ship_lasers();
    return swbfo::test::finish("space_test");
}
