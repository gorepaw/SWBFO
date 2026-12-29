// A starfighter struck and blown up is drawn for its pilot and for whoever
// watches (the owner, 2026-12-29, admin reports 357 and 358: "there doesnt
// seem to really be any indication when my ship takes damage at all, whether
// particle or sound effects from colliding enemy projectiles or sound and
// effects from my ship blowing up"). In a city battle (the open world) and in
// a space battle: each bolt that strikes a piloted starfighter reaches its
// pilot's client and an onlooker's as an impact on that ship (its id, and
// where on it: within its box, not where it was a moment before), on its
// shield while the shield holds; a torpedo's explosion on it likewise; and
// the ship blown up is seen to go (listed destroyed a moment) by both.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <optional>
#include <vector>

#include "swbfo/core/city_battle.h"
#include "swbfo/core/client.h"
#include "swbfo/core/conquest.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/server.h"
#include "swbfo/core/vehicle.h"
#include "swbfo/core/world.h"
#include "test.h"

namespace swbfo::core {
namespace {

WeaponDef laser() {
    WeaponDef w;
    w.name = "laser";
    w.projectile = Projectile::bolt;
    w.damage = 500;
    w.bolt_speed = 400;
    w.bolt_life = 2.0;
    w.bolt_gravity = 0;
    w.shot_delay = 0.2;
    return w;
}

WeaponDef torpedo() {
    WeaponDef w;
    w.name = "torpedo";
    w.projectile = Projectile::missile;
    w.damage = 100;
    w.explosion_damage = 50;
    w.explosion_inner = 1;
    w.explosion_outer = 4;
    w.bolt_speed = 200;
    w.bolt_gravity = 0;
    w.bolt_life = 4;
    w.shot_delay = 0.5;
    return w;
}

// Its shield (300) takes the first hit's first 300 and stays down a while.
VehicleClass fighter() {
    VehicleClass v;
    v.name = "test_fighter";
    v.label = "Starfighter";
    v.kind = VehicleKind::flyer;
    v.max_health = 1000;
    v.max_shield = 300;
    v.shield_recharge = 1000;
    v.shield_delay = 30;
    v.max_speed = 80;
    v.min_speed = 25;
    v.boost_speed = 110;
    v.turn_rate = 2.5;
    v.pitch_rate = 2.5;
    v.takeoff_time = 0.5;
    v.takeoff_height = 4;
    v.landing_speed = 12;
    v.landed_height = 0.5;
    v.bounds_min = {-2, -1, -3};
    v.bounds_max = {2, 1, 3};
    v.loadout.weapons[0] = laser();
    v.loadout.weapons[1] = torpedo();
    return v;
}

// What one client was sent of the target ship: the impacts and explosions
// on it, and whether it was seen destroyed.
struct Seen {
    std::vector<net::Impact> impacts;
    std::vector<net::Explosion> explosions;
    int other_impacts = 0;  // (on anything else, or nowhere)
    int other_explosions = 0;
    bool destroyed = false;
    bool alive_seen = false;

    void take(GameClient& c, uint32_t ship) {
        for (const net::Impact& i : c.take_impacts()) {
            if (i.vehicle == ship) {
                impacts.push_back(i);
            } else {
                ++other_impacts;
            }
        }
        for (const net::Explosion& e : c.take_explosions()) {
            if (e.vehicle == ship) {
                explosions.push_back(e);
            } else {
                ++other_explosions;
            }
        }
        for (const net::VehicleState& v : c.vehicles()) {
            if (v.id != ship) continue;
            alive_seen = alive_seen || v.alive;
            destroyed = destroyed || (alive_seen && !v.alive);
        }
    }
};

// Each impact on the ship within its box (and a little: the bolt's step),
// the first on its shield, the later ones on its hull.
void check_seen(const char* who, const Seen& s, const VehicleClass& cls) {
    const double reach = (cls.bounds_max - cls.bounds_min).length() * 0.5 + 1.0;
    int within = 0, shielded = 0;
    for (const net::Impact& i : s.impacts) {
        within += i.offset.length() <= reach ? 1 : 0;
        shielded += i.shield ? 1 : 0;
    }
    std::printf("  %s: %zu impacts on the ship (%d within its box, %d on its shield), %zu explosions on it, "
                "destroyed seen %d\n",
                who, s.impacts.size(), within, shielded, s.explosions.size(), s.destroyed);
    CHECK(s.impacts.size() >= 2);
    CHECK(within == int(s.impacts.size()));
    CHECK(!s.impacts.empty() && s.impacts.front().shield && s.impacts.front().hit_character);
    CHECK(!s.impacts.empty() && !s.impacts.back().shield);
    CHECK(s.destroyed);
}

void check_explosion(const char* who, const Seen& s, const VehicleClass& cls) {
    const double reach = (cls.bounds_max - cls.bounds_min).length() * 0.5 + 6.0;
    CHECK(!s.explosions.empty());
    for (const net::Explosion& e : s.explosions) {
        if (e.offset.length() > reach) std::printf("  %s: an explosion %.1f m from the ship\n", who, e.offset.length());
        CHECK(e.offset.length() <= reach);
    }
}

// On the wire: an impact on a vehicle keeps its id, offset and shield; one
// on nothing has none.
void test_wire() {
    net::Snapshot snap;
    net::Impact on{7, 0, {1, 2, 3}, {0, 1, 0}, true};
    on.vehicle = 42;
    on.offset = {0.5f, -1.0f, 2.0f};
    on.shield = true;
    snap.impacts = {on, net::Impact{8, 1, {4, 5, 6}, {0, 0, 1}, false}};
    net::Explosion blast{7, 1, {1, 1, 1}, {0, 1, 0}, 4.0f, 42, {1.0, 0.0, -1.0}};
    snap.explosions = {blast, net::Explosion{9, 0, {2, 2, 2}, {0, 1, 0}, 2.0f}};
    const net::Message back = net::decode(net::encode(snap));
    const net::Snapshot* got = std::get_if<net::Snapshot>(&back);
    CHECK(got != nullptr);
    if (got == nullptr) return;
    CHECK(got->impacts.size() == 2 && got->impacts[0] == snap.impacts[0] && got->impacts[1] == snap.impacts[1]);
    CHECK(got->explosions.size() == 2 && got->explosions[0].vehicle == 42 &&
          std::abs(got->explosions[0].offset.z + 1.0) < 1e-4 && got->explosions[1].vehicle == 0);
}

// A city battle: Ann (the Empire) shoots down Bob's starfighter (the
// Separatists'), hung in the sky; Cal watches from the ground under it.
void test_city_battle() {
    Heightfield ground{301, 2.0, -300, -300, std::vector<float>(301 * 301, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.spawn = {0, 0, 0};
    config.pvp_enabled = false;  // the open world
    const VehicleClass ship = fighter();
    config.world_vehicles = {ship};
    GameServer server{server_link, world, config, &store};
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> clients;
    for (const char* name : {"Ann", "Bob", "Cal"}) {
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(2 + links.size()), 1}));
        ClientConfig cc{.server = server_at, .name = name};
        cc.world_vehicles = config.world_vehicles;
        clients.push_back(std::make_unique<GameClient>(*links.back(), world, cc));
    }
    GameClient& ann = *clients[0];
    GameClient& bob = *clients[1];
    GameClient& cal = *clients[2];
    double now = 0;
    GameClient::Controls ann_controls, bob_controls;
    std::optional<MoveState> ann_pinned, bob_pinned;  // held there each tick
    uint32_t target = 0;
    Seen by_bob, by_cal;
    const auto pin = [&](GameClient& who, const MoveState& p) {
        MoveState s = *server.state_of(who.entity_id());
        if (s.vehicle < 0) return;  // (out of it: blown up)
        s.position = p.position;
        s.velocity = p.velocity;
        s.yaw = p.yaw;
        s.pitch = p.pitch;
        s.roll = 0;
        s.grounded = false;
        server.set_state(who.entity_id(), s);
    };
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            if (ann_pinned) pin(ann, *ann_pinned);
            if (bob_pinned) pin(bob, *bob_pinned);
            ann.set_input(ann_controls);
            bob.set_input(bob_controls);
            server.update(now);
            for (auto& c : clients) c->update(now);
            if (target != 0) {
                by_bob.take(bob, target);
                by_cal.take(cal, target);
            }
        }
    };
    const auto put = [&](GameClient& who, Vec3 at) {
        MoveState s = *server.state_of(who.entity_id());
        s.position = at;
        s.velocity = {};
        server.set_state(who.entity_id(), s);
    };
    const auto press_use = [&](GameClient::Controls& controls) {
        controls = GameClient::Controls{.use = true};
        run(0.15);
        controls = {};
        run(0.5);
    };
    const auto vehicle = [&](uint32_t id) {
        for (const net::VehicleState& v : server.vehicles()) {
            if (v.id == id) return v;
        }
        return net::VehicleState{};
    };
    run(1.0);
    CityBattleSetup setup;
    setup.town_name = "Testville";
    setup.center = {0, 0, 0};
    setup.area_radius = 200;
    CommandPost west{.name = "w", .label = "West", .position = {40, 0, 0}, .radius = 8};
    CommandPost east{.name = "e", .label = "East", .position = {-40, 0, 0}, .radius = 8};
    setup.posts = {west, east};
    setup.staging = {Vec3{0, 0, 90}, Vec3{90, 0, 0}, Vec3{0, 0, -90}, Vec3{-90, 0, 0}};
    setup.tickets = 150;
    setup.bleed = 0.5;
    setup.warning = 1;
    setup.results = 2;
    setup.abandon_after = 1e9;
    setup.vehicle_spawns = {CityVehicleSpawn{.position = {40, 0, 15}, .post = 0, .cls = "test_fighter"},
                            CityVehicleSpawn{.position = {-40, 0, 15}, .post = 1, .cls = "test_fighter"}};
    server.start_city_battle(setup);
    put(ann, {60, 0, 60});
    put(bob, {-60, 0, 60});
    run(1.5);
    ann.service(net::ServiceRequest::battle_side, "", 1, 0);  // the Empire
    bob.service(net::ServiceRequest::battle_side, "", 3, 0);  // the Separatists
    run(0.5);
    ann.request_spawn(0, int(setup.posts.size()));
    bob.request_spawn(0, int(setup.posts.size()));
    run(0.5);
    put(ann, {40, 0, 0});
    put(bob, {-40, 0, 0});
    run(setup.posts[0].capture_time + 2.5);
    uint32_t ann_ship = 0, bob_ship = 0;
    for (const net::VehicleState& v : server.vehicles()) {
        if (v.team == 1) ann_ship = v.id;
        if (v.team == 3) bob_ship = v.id;
    }
    CHECK(ann_ship != 0 && bob_ship != 0);
    if (ann_ship == 0 || bob_ship == 0) return;
    put(ann, vehicle(ann_ship).position + Vec3{3.5, 0, 0});
    put(bob, vehicle(bob_ship).position + Vec3{3.5, 0, 0});
    run(0.3);
    press_use(ann_controls);
    press_use(bob_controls);
    CHECK(vehicle(ann_ship).driver == ann.entity_id() && vehicle(bob_ship).driver == bob.entity_id());

    // Bob's ship 60 m up, 120 m ahead of Ann's guns; Cal under it.
    MoveState bob_pose;
    bob_pose.position = {0, 60, -20};
    bob_pinned = bob_pose;
    MoveState ann_pose;
    ann_pose.position = {0, 60 - ship.eye.y, 100};
    ann_pinned = ann_pose;
    put(cal, {10, 0, -20});
    run(1.5);  // (its shield up)
    target = bob_ship;
    const Vec3 to = bob_pose.position - (ann_pose.position + ship.eye);
    ann_controls = GameClient::Controls{.yaw = float(std::atan2(-to.x, -to.z)),
                                        .pitch = float(std::atan2(to.y, std::hypot(to.x, to.z))), .fire = true};
    run(4.0);
    ann_controls = {};
    run(1.0);
    std::printf("city battle: Bob's ship %s\n", vehicle(bob_ship).alive ? "still flying" : "blown up");
    check_seen("Bob (its pilot)", by_bob, ship);
    check_seen("Cal (under it)", by_cal, ship);
    server.end_city_battle();
}

// A space battle: the Rebel shoots down the Imperial's starfighter, a third
// pilot watching from beside it; then his torpedo strikes the watcher's.
void test_space_battle() {
    Battlefield field;
    field.name = "Ship Hits";
    field.score_limit = 180;
    field.warmup = 0;
    field.results = 5;
    field.min_players = 1;
    field.min_x = field.min_z = -1000;
    field.max_x = field.max_z = 1000;
    field.min_fly_y = -500;
    field.max_fly_y = 500;
    Loadout marine;
    marine.name = "Marine";
    marine.weapons[0] = laser();
    field.teams[0] = {"Rebellion", {marine}};
    field.teams[1] = {"Empire", {marine}};
    // (A space hangar keeps one loaner of each class a side: the watcher's is
    // a second class, the same fighter.)
    const VehicleClass ship = fighter();
    VehicleClass second = ship;
    second.name = "test_fighter_2";
    field.vehicles = {ship, second};
    DeathRegion hangar;
    hangar.shape = DeathRegion::Shape::box;
    hangar.center = {0, 0, 0};
    hangar.size = {80, 30, 80};
    field.landing_regions.push_back(hangar);
    hangar.center = {0, 0, 300};
    field.landing_regions.push_back(hangar);
    CommandPost cp0{.name = "AllHangar", .position = {0, 0, 10}, .owner = 0, .capturable = false};
    cp0.spawn_points = {{0, 0, 0}};
    cp0.spawn_heights = true;
    CommandPost cp1{.name = "ImpHangar", .position = {0, 0, 300}, .owner = 1, .capturable = false};
    cp1.spawn_points = {{0, 0, 300}, {12, 0, 300}};
    cp1.spawn_heights = true;
    field.posts = {cp0, cp1};
    for (const auto& [name, at, post] : {std::tuple{"ours", Vec3{2, 0.5, 0}, 0}, std::tuple{"theirs", Vec3{2, 0.5, 298}, 1},
                                         std::tuple{"watcher", Vec3{14, 0.5, 298}, 1}}) {
        VehicleSpawn s;
        s.name = name;
        s.position = at;
        s.post = post;
        s.vehicle = post == 0 ? std::array<int, 2>{0, -1} : std::array<int, 2>{-1, std::string(name) == "watcher" ? 1 : 0};
        field.vehicle_spawns.push_back(s);
    }
    Heightfield ground(9, 100.0, -400.0, -400.0, std::vector<float>(81, 0.0f));
    World world{ground};
    net::LoopbackHub hub;
    net::LoopbackLink server_link{hub, {1, 1}};
    ServerConfig cfg;
    cfg.battlefield = field;
    cfg.respawn_delay = 30;
    GameServer server(server_link, world, cfg);
    std::vector<std::unique_ptr<net::LoopbackLink>> links;
    std::vector<std::unique_ptr<GameClient>> clients;
    const auto join = [&](const std::string& name, int team) -> GameClient& {
        links.push_back(std::make_unique<net::LoopbackLink>(hub, net::Endpoint{uint32_t(10 + links.size()), 1}));
        ClientConfig cc{.server = {1, 1}, .name = name};
        cc.battlefield = server.match()->battlefield();
        cc.team = team;
        clients.push_back(std::make_unique<GameClient>(*links.back(), world, cc));
        return *clients.back();
    };
    // (Sides go by turns as they join: a fourth, who never spawns, puts the
    // watcher on the Imperial's.)
    GameClient& rebel = join("Rebel", 0);
    GameClient& imp = join("Imperial", 1);
    join("Rebel 2", 0);
    GameClient& watcher = join("Watcher", 1);
    double now = 0;
    uint32_t target = 0;
    Seen by_pilot, by_watcher;
    std::optional<GameClient::Controls> rebel_controls;
    std::vector<std::pair<GameClient*, MoveState>> pinned;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            for (auto& [who, p] : pinned) {
                MoveState s = *server.state_of(who->entity_id());
                if (s.vehicle < 0) continue;
                s.position = p.position;
                s.velocity = p.velocity;
                s.yaw = p.yaw;
                s.pitch = p.pitch;
                s.roll = 0;
                s.grounded = false;
                server.set_state(who->entity_id(), s);
            }
            if (rebel_controls) rebel.set_input(*rebel_controls);
            server.update(now);
            for (auto& c : clients) c->update(now);
            if (target != 0) {
                by_pilot.take(imp, target);
                by_watcher.take(watcher, target);
            }
        }
    };
    run(0.2);
    rebel.request_spawn(0, 0);
    imp.request_spawn(0, 1);
    watcher.request_spawn(0, 1);
    run(0.5);
    CHECK(rebel.spawned() && imp.spawned() && watcher.spawned());
    // Each into the ship beside it.
    const auto board = [&](GameClient& who) {
        const MoveState s = *server.state_of(who.entity_id());
        uint32_t nearest = 0;
        double best = 1e9;
        for (const net::VehicleState& v : server.vehicles()) {
            const double d = (v.position - s.position).length();
            if (v.alive && v.driver == 0 && (v.team < 0 || v.team == who.self().team) && d < best) best = d, nearest = v.id;
        }
        for (const net::VehicleState& v : server.vehicles()) {
            if (v.id == nearest) {
                MoveState by = s;
                const Vec3 beside = vehicle_to_world(v.position, v.yaw, {ship.bounds_max.x + 0.8, 0, 0});
                by.position = {beside.x, v.position.y + 0.1, beside.z};
                by.velocity = {};
                server.set_state(who.entity_id(), by);
            }
        }
        run(0.5);
        who.set_input(GameClient::Controls{.use = true});
        run(1.0 / 30.0);
        who.set_input(GameClient::Controls{});
        run(0.5);
        std::printf("  %s: team %d, ship %u, aboard %d\n", who.config().name.c_str(), int(who.self().team), nearest,
                    server.state_of(who.entity_id())->vehicle);
        return nearest;
    };
    board(rebel);
    const uint32_t imp_ship = board(imp);
    board(watcher);
    CHECK(server.state_of(rebel.entity_id())->vehicle >= 0 && server.state_of(imp.entity_id())->vehicle >= 0 &&
          server.state_of(watcher.entity_id())->vehicle >= 0);
    // The Imperial's ship 200 m ahead of the Rebel's guns, the watcher's 30 m
    // beside it.
    MoveState imp_pose, watcher_pose, rebel_pose;
    imp_pose.position = {0, 50, -100};
    watcher_pose.position = {30, 50, -100};
    rebel_pose.position = {0, 50 - ship.eye.y, 100};
    pinned = {{&imp, imp_pose}, {&watcher, watcher_pose}, {&rebel, rebel_pose}};
    run(1.0);  // (its shield up)
    target = imp_ship;
    const Vec3 to = imp_pose.position - (rebel_pose.position + ship.eye);
    rebel_controls = GameClient::Controls{.yaw = float(std::atan2(-to.x, -to.z)),
                                          .pitch = float(std::atan2(to.y, std::hypot(to.x, to.z))), .fire = true};
    run(3.0);
    rebel_controls = GameClient::Controls{};
    run(1.0);
    check_seen("the Imperial (its pilot)", by_pilot, ship);
    check_seen("the watcher (beside it)", by_watcher, ship);

    // A torpedo fired dead on at the watcher's ship: its explosion on it, as
    // its pilot sees it.
    by_pilot = {};
    by_watcher = {};
    uint32_t watcher_ship = 0;
    for (const net::VehicleState& v : server.vehicles()) {
        if (v.driver == watcher.entity_id()) watcher_ship = v.id;
    }
    CHECK(watcher_ship != 0);
    target = watcher_ship;
    const Vec3 at_watcher = watcher_pose.position - (rebel_pose.position + ship.eye);
    rebel_controls = GameClient::Controls{.yaw = float(std::atan2(-at_watcher.x, -at_watcher.z)),
                                          .pitch = float(std::atan2(at_watcher.y, std::hypot(at_watcher.x, at_watcher.z)))};
    pinned[2].second.yaw = float(rebel_controls->yaw);
    pinned[2].second.pitch = float(rebel_controls->pitch);
    run(0.3);
    rebel_controls->secondary = true;
    run(0.6);
    rebel_controls->secondary = false;
    run(4.5);
    std::printf("  torpedo: %zu explosions on the watcher's ship seen by it (%d elsewhere, %d impacts on it, %d elsewhere)\n",
                by_watcher.explosions.size(), by_watcher.other_explosions, int(by_watcher.impacts.size()),
                by_watcher.other_impacts);
    check_explosion("the watcher (its pilot)", by_watcher, ship);
}

} // namespace
} // namespace swbfo::core

int main() {
    swbfo::core::test_wire();
    swbfo::core::test_city_battle();
    swbfo::core::test_space_battle();
    return swbfo::test::finish("ship_hits_test");
}
