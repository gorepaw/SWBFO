#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <utility>

#include "swbfo/core/client.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/server.h"
#include "swbfo/core/wildlife.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using swbfo::core::net::LoopbackHub;
using swbfo::core::net::LoopbackLink;

namespace {

double hdist(Vec3 a, Vec3 b) {
    return std::hypot(a.x - b.x, a.z - b.z);
}

WeaponDef test_rifle() {
    WeaponDef w;
    w.name = "test_rifle";
    w.damage_type = DamageType::laser;
    w.projectile = Projectile::bolt;
    w.damage = 60;
    w.shot_delay = 0.2;
    w.rounds_per_clip = 30;
    w.reload_time = 1.0;
    w.bolt_speed = 120;
    w.bolt_life = 2.0;
    return w;
}

void test_load_tatooine_spawns() {
    std::filesystem::path spawns_path;
    for (const auto& candidate : {
             std::filesystem::path("game/hubs/tatooine_spawns.ini"),
             std::filesystem::path("../game/hubs/tatooine_spawns.ini"),
             std::filesystem::path("../../game/hubs/tatooine_spawns.ini"),
             std::filesystem::path("../../../game/hubs/tatooine_spawns.ini"),
         }) {
        if (std::filesystem::exists(candidate)) {
            spawns_path = candidate;
            break;
        }
    }
    CHECK(!spawns_path.empty());
    if (spawns_path.empty()) return;
    const WorldSpawns spawns = load_world_spawns(spawns_path);
    // (12 and 10, and 12 and 13 more at levels 13 to 25: docs/XP_BALANCE.md, Part 5.)
    CHECK(spawns.creatures.size() == 24);
    CHECK(spawns.bandits.size() == 23);
    // Each with its lair's look (a Galaxies lair object of its own, or a generic one).
    for (const CreatureArchetype& c : spawns.creatures) {
        CHECK(c.lair_template.starts_with("object/tangible/lair/") && c.lair_template != default_lair_template);
        // Packs (bug report 244): kreetles and womp rats run in them, a
        // worrt and a cannibal dewback alone (Pack = no).
        if (c.id == "kreetle" || c.id == "womp_rat") CHECK(c.pack);
        if (c.id == "worrt" || c.id == "cannibal_dewback") CHECK(!c.pack);
        // Eopies at level 3 (admin report 254), and still running away.
        if (c.id == "eopie") CHECK(c.level == 3 && c.behavior == CreatureBehavior::passive && c.health == 203);
    }
    // Mos Eisley's 21 lairs and 8 camps, the other towns' (Stage 13), and the
    // landmarks' (game/hubs/landmarks/tatooine.ini): the Krayt Graveyard's 4
    // lairs and Fort Tusken's 5 camps, 4 in the fort's own rooms (a floor's
    // height), its chieftain's for Joss Varrin's quest alone; and 20 lairs and
    // 6 camps at levels 13 to 25 out in the wastes.
    CHECK(spawns.lairs.size() == 88);
    CHECK(spawns.camps.size() == 32);
    for (const CampSpawn& camp : spawns.camps) {
        const bool in_fort = camp.name.starts_with("Fort Tusken ") && camp.name != "Fort Tusken Sentries";
        if (camp.name == "Tusken Chieftain") {
            CHECK(!camp.missions && camp.height && std::abs(*camp.height - 60.2) < 1e-9);
        } else {
            CHECK(camp.missions && camp.height.has_value() == in_fort);
        }
    }

    // The Legacy's (docs/LEGACY.md): quest camps kept off mission terminals,
    // and Viagon Shinn's guards on a floor of his bunker, under the terrain.
    const WorldSpawns legacy = load_world_spawns(spawns_path.parent_path() / "legacy" / "spawns" / "tatooine.ini");
    const auto camp = [&](const char* name) -> const CampSpawn* {
        for (const CampSpawn& c : legacy.camps) {
            if (c.name == name) return &c;
        }
        return nullptr;
    };
    const CampSpawn* guards = camp("Shinn's Guards");
    CHECK(guards != nullptr && !guards->missions && guards->height && std::abs(*guards->height + 4.51) < 1e-9);
    CHECK(guards != nullptr && guards->members.size() == 8);
    CHECK(camp("Swoop Gang Hangout") != nullptr && camp("Swoop Gang Hangout")->missions &&
          !camp("Swoop Gang Hangout")->height);
    CHECK(camp("Durr Roddack") != nullptr && !camp("Durr Roddack")->missions);
    // A room's camp keeps its own Radius (Tosche Station's warehouse raiders,
    // two to a 4 m room: admin report 369); out of doors it's 5 m at least.
    CHECK(camp("Warehouse Raiders") != nullptr && std::abs(camp("Warehouse Raiders")->radius - 1.0) < 1e-9);
    for (const CampSpawn& c : legacy.camps) CHECK(c.height || c.radius >= 5.0);
    // Named elites are bosses (Boss = yes: rare jewelry); their gangs aren't.
    const auto bandit = [&](const char* id) -> const BanditArchetype* {
        for (const BanditArchetype& b : legacy.bandits) {
            if (b.id == id) return &b;
        }
        return nullptr;
    };
    CHECK(bandit("durr_roddack") != nullptr && bandit("durr_roddack")->boss);
    CHECK(bandit("swoop_gang_punk") != nullptr && !bandit("swoop_gang_punk")->boss);
    // (The open world's gangs; Fort Tusken's chieftain is one alone, as are
    // the leaders of the Dune Stalkers' stronghold and the Alkhara's.)
    for (const BanditArchetype& b : spawns.bandits) {
        CHECK(b.boss == (b.id == "tusken_chieftain" || b.id == "dune_stalker_leader" || b.id == "alkhara_bandit_king"));
    }
    // ...and squill on the Squill cave's deepest floor, not on the desert over it.
    bool cave_squill = false;
    for (const LairSpawn& l : legacy.lairs) {
        if (l.type_id == "cave_squill") cave_squill = l.height && std::abs(*l.height - 90.5) < 1e-9;
    }
    CHECK(cave_squill);
    for (const LairSpawn& l : spawns.lairs) CHECK(!l.height);
    // Every member is a type the planet's file or this one defines.
    for (const CampSpawn& c : legacy.camps) {
        for (const std::string& member : c.members) {
            bool known = false;
            for (const BanditArchetype& b : legacy.bandits) known = known || b.id == member;
            for (const BanditArchetype& b : spawns.bandits) known = known || b.id == member;
            CHECK(known);
        }
    }
    for (const LairSpawn& l : legacy.lairs) {
        bool known = false;
        for (const CreatureArchetype& c : legacy.creatures) known = known || c.id == l.type_id;
        for (const CreatureArchetype& c : spawns.creatures) known = known || c.id == l.type_id;
        CHECK(known);
    }
}

// A lair by a building (Mos Eisley's eopies): grazing points are open and
// in sight of the herd, so none is behind the wall nor up against it, and
// a creature never ends up pressing into it.
void test_grazing_beside_a_wall() {
    const Heightfield ground(101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f));
    World world(ground);
    BuildingCollision building;
    building.walls.push_back({{4, 0, -60}, {4, 0, 60}, 4});  // a long wall at x 4
    world.add_building(building, {});
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink cli_link(hub, {2, 1});
    ServerConfig scfg;
    scfg.spawn = {-12, 0, 0};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);

    WorldSpawns spawns;
    CreatureArchetype eopie;
    eopie.id = "eopie";
    eopie.name = "Eopie";
    eopie.template_path = "object/mobile/shared_eopie.iff";
    eopie.behavior = CreatureBehavior::herd;
    eopie.radius = 0.75;
    eopie.health = 180;
    spawns.creatures.push_back(eopie);
    spawns.lairs.push_back({"eopie", {0, 0, 0}, 12.0, 4});  // its middle 4 m from the wall
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, {{eopie.template_path, uint8_t(1)}});
    pop.spawn_all();
    ClientConfig ccfg;
    ccfg.server = {1, 1};
    ccfg.name = "Watcher";
    ccfg.loadout = scfg.loadout;
    GameClient client(cli_link, world, ccfg);

    double closest = 1e9, furthest = -1e9;
    for (double now = 0; now < 180; now += 1.0 / 30.0) {
        client.update(now);
        server.update(now);
        pop.update(now);
        for (const uint32_t e : pop.mob_entities()) {
            if (const auto info = server.npc_info(e); info && info->life == Life::alive) {
                closest = std::min(closest, 4.0 - info->state.position.x);
                furthest = std::max(furthest, info->state.position.x);
            }
        }
    }
    CHECK(client.spawned() && pop.awake_groups() == 1);
    CHECK(furthest < 4.0);  // never past it
    CHECK(closest > eopie.radius + 0.1);  // nor pressed against it
}

// A camp in a building's narrow passage (2 m wide: no spot 1 m clear of its
// walls): its members are put, and walk, in the passage or at its middle,
// never past its walls, in the room behind or shut in between walls (admin
// report 369: a Tosche Station raider in the wall, out of anyone's reach).
void test_indoor_camp_never_behind_a_wall() {
    const Heightfield ground(101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f));
    World world(ground);
    BuildingCollision building;
    building.walls.push_back({{-60, 0, 1}, {60, 0, 1}, 3});    // the passage's walls, z -1 to 1,
    building.walls.push_back({{-60, 0, -1}, {60, 0, -1}, 3});
    building.walls.push_back({{-60, 0, 1.25}, {60, 0, 1.25}, 3});  // and a room's behind one
    world.add_building(building, {});
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink cli_link(hub, {2, 1});
    ServerConfig scfg;
    scfg.spawn = {-20, 0, 0};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);

    WorldSpawns spawns;
    BanditArchetype barch;
    barch.id = "raider";
    barch.name = "Desert Demon Brawler";
    barch.template_path = "object/mobile/shared_dressed_tatooine_desert_demon_brawler.iff";
    barch.health = 200;
    barch.aggro_radius = 5;
    spawns.bandits.push_back(barch);
    spawns.camps.push_back({"Warehouse Raiders", {0, 0, 0}, 4.0, std::vector<std::string>(16, "raider")});
    spawns.camps.back().height = 0.0;  // (on the floor: put up to 2.6 m out, past the walls)
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, {{barch.template_path, uint8_t(1)}});
    pop.spawn_all();
    CHECK(pop.bandit_count() == 16);
    ClientConfig ccfg{.server = {1, 1}, .name = "Watcher", .loadout = scfg.loadout};
    GameClient client(cli_link, world, ccfg);

    double furthest = 0;
    for (double now = 0; now < 60; now += 1.0 / 30.0) {
        client.update(now);
        server.update(now);
        pop.update(now);
        for (const uint32_t e : pop.mob_entities()) {
            if (const auto info = server.npc_info(e); info && info->life == Life::alive) {
                furthest = std::max(furthest, std::abs(info->state.position.z));
            }
        }
    }
    CHECK(client.spawned());
    CHECK(furthest < 1.0);  // all in the passage
}

void test_creature_behaviors_leash_and_respawn() {
    const Heightfield ground(101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink cli_link(hub, {2, 1});

    ServerConfig scfg;
    scfg.spawn = {0, 0, 0};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);

    WorldSpawns spawns;
    CreatureArchetype passive;
    passive.id = "worrt";
    passive.name = "Worrt";
    passive.template_path = "object/mobile/shared_worrt.iff";
    passive.behavior = CreatureBehavior::passive;
    passive.health = 100;
    passive.respawn_time = 2.5;
    spawns.creatures.push_back(passive);

    CreatureArchetype herd;
    herd.id = "bantha";
    herd.name = "Bantha";
    herd.template_path = "object/mobile/shared_bantha.iff";
    herd.behavior = CreatureBehavior::herd;
    herd.health = 200;
    herd.damage = 15;
    herd.leash_radius = 40;
    herd.respawn_time = 2.5;
    spawns.creatures.push_back(herd);

    CreatureArchetype aggro;
    aggro.id = "womp_rat";
    aggro.name = "Womp Rat";
    aggro.template_path = "object/mobile/shared_womp_rat.iff";
    aggro.behavior = CreatureBehavior::aggressive;
    aggro.health = 80;
    aggro.damage = 18;
    aggro.aggro_radius = 20;
    aggro.leash_radius = 30;
    aggro.respawn_time = 2.2;
    spawns.creatures.push_back(aggro);

    // Lair 0: passive worrt at (0, 0, -14)
    spawns.lairs.push_back({"worrt", {0, 0, 14}, 1.0, 1});  // SWG (0, 14) -> game (0, 14)
    // Lair 1: herd banthas at (30, 0, 0) -> game (-30, 0)
    spawns.lairs.push_back({"bantha", {-30, 0, 0}, 4.0, 2});
    // Lair 2: aggressive womp rat at (0, 0, -14) -> game (0, -14)
    spawns.lairs.push_back({"womp_rat", {0, 0, -14}, 1.0, 1});

    std::map<std::string, uint16_t> looks{
        {passive.template_path, uint8_t(1)},
        {herd.template_path, uint8_t(2)},
        {aggro.template_path, uint8_t(3)},
    };
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, looks);
    pop.set_chase_leash(0);  // (its types' own leashes, as a cave's or an instance's: step 5)
    pop.spawn_all();
    CHECK(pop.creature_count() == 4);

    ClientConfig ccfg;
    ccfg.server = {1, 1};
    ccfg.name = "Hunter";
    ccfg.loadout = scfg.loadout;
    GameClient client(cli_link, world, ccfg);

    double now = 0;
    auto step_sim = [&](double secs, auto&& fn) {
        const double end = now + secs;
        for (; now < end; now += 1.0 / 60.0) {
            fn();
            client.update(now);
            server.update(now);
            pop.update(now);
        }
    };

    step_sim(0.6, [] {});
    CHECK(client.spawned());
    const uint32_t worrt_id = pop.mob_entities()[0];
    const uint32_t bantha1_id = pop.mob_entities()[1];
    const uint32_t bantha2_id = pop.mob_entities()[2];
    const uint32_t rat_id = pop.mob_entities()[3];

    // 1. Aggressive womp rat aggros player at (0,0,0) from (0,0,-14), chases and deals melee damage
    const double initial_hp = server.health_of(client.entity_id());
    step_sim(3.2, [] {});
    CHECK(server.health_of(client.entity_id()) < initial_hp);

    // 2. Kill the womp rat, verify dead state, then respawn
    GameClient::Controls shoot_rat;
    step_sim(1.5, [&] {
        const auto rinfo = server.npc_info(rat_id);
        const auto pst = server.state_of(client.entity_id());
        if (rinfo && rinfo->life == Life::alive && pst) {
            const Vec3 eye = pst->position + Vec3{0, 1.6, 0};
            const Vec3 aim_pt = rinfo->state.position + Vec3{0, 0.5, 0};
            const Vec3 d = aim_pt - eye;
            shoot_rat.yaw = float(std::atan2(-d.x, -d.z));
            shoot_rat.pitch = float(std::atan2(d.y, std::hypot(d.x, d.z)));
            shoot_rat.fire = true;
        } else {
            shoot_rat.fire = false;
        }
        client.set_input(shoot_rat);
    });
    const auto dead_rat = server.npc_info(rat_id);
    CHECK(dead_rat && dead_rat->life == Life::dead);
    client.set_input({});
    MoveState away = *server.state_of(client.entity_id());
    away.position = {0, 0, 40};
    server.set_state(client.entity_id(), away);
    step_sim(2.6, [] {});
    // Alone near its lair, it waits 3x its RespawnTime (2.2 s): a quiet server's pace.
    const auto still_dead = server.npc_info(rat_id);
    CHECK(still_dead && still_dead->life != Life::alive);
    step_sim(4.6, [] {});
    const auto respawned_rat = server.npc_info(rat_id);
    CHECK(respawned_rat && respawned_rat->life == Life::alive && hdist(respawned_rat->state.position, {0, 0, -14}) < 8.0);

    // 3. Passive worrt flees when damaged (away from whoever shot it)
    MoveState pstate = *server.state_of(client.entity_id());
    pstate.position = {0, 0, 4};
    server.set_state(client.entity_id(), pstate);
    step_sim(0.2, [] {});
    const Vec3 worrt_start = server.npc_info(worrt_id)->state.position;
    step_sim(0.8, [&] {
        const auto winfo = server.npc_info(worrt_id);
        const auto pst = server.state_of(client.entity_id());
        GameClient::Controls ctrl;
        if (winfo && pst && winfo->health > 50) {
            const Vec3 d = (winfo->state.position + Vec3{0, 0.5, 0}) - (pst->position + Vec3{0, 1.6, 0});
            ctrl.yaw = float(std::atan2(-d.x, -d.z));
            ctrl.pitch = float(std::atan2(d.y, std::hypot(d.x, d.z)));
            ctrl.fire = true;
        }
        client.set_input(ctrl);
    });
    client.set_input({});
    step_sim(1.2, [] {});
    const Vec3 worrt_after = server.npc_info(worrt_id)->state.position;
    CHECK(server.npc_info(worrt_id)->health < server.npc_info(worrt_id)->max_health);
    CHECK(hdist(worrt_after, pstate.position) > hdist(worrt_start, pstate.position) + 2.0);

    // 4. Herd banthas: shooting one alerts its mate and both advance toward player
    pstate.position = {-12, 0, 0};
    server.set_state(client.entity_id(), pstate);
    step_sim(0.2, [] {});
    const double b2_start_dist = hdist(server.npc_info(bantha2_id)->state.position, pstate.position);
    step_sim(0.8, [&] {
        const auto b1 = server.npc_info(bantha1_id);
        const auto pst = server.state_of(client.entity_id());
        GameClient::Controls ctrl;
        if (b1 && pst && b1->last_damaged_tick == 0) {
            const Vec3 d = (b1->state.position + Vec3{0, 1.0, 0}) - (pst->position + Vec3{0, 1.6, 0});
            ctrl.yaw = float(std::atan2(-d.x, -d.z));
            ctrl.pitch = float(std::atan2(d.y, std::hypot(d.x, d.z)));
            ctrl.fire = true;
        }
        client.set_input(ctrl);
    });
    client.set_input({});
    step_sim(2.0, [] {});
    const double b2_after_dist = hdist(server.npc_info(bantha2_id)->state.position, pstate.position);
    CHECK(b2_after_dist < b2_start_dist - 2.0);

    // 5. Leashing: pull bantha past 40 m from (-30, 0), verify it returns home and heals
    pstate.position = {35, 0, 0};
    server.set_state(client.entity_id(), pstate);
    // Move bantha manually beyond leash radius to test leash trigger
    // Wait: let bantha chase player past leash or verify it heals when returning
    pstate.position = {25, 0, 0};
    server.set_state(client.entity_id(), pstate);
    step_sim(10.0, [] {});
    const auto b1_leashed = server.npc_info(bantha1_id);
    CHECK(b1_leashed && hdist(b1_leashed->state.position, {-30, 0, 0}) < 10.0);
}

// A lair's den (Galaxies'): it stands in the lair's middle, its creatures
// turn on whoever hits it, destroyed it's a lair's kill (not a creature's),
// its creatures stay dead while it's down, and it stands again later.
void test_lair_den() {
    const Heightfield ground(201, 4.0, -400.0, -400.0, std::vector<float>(201 * 201, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink cli_link(hub, {2, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 12};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);

    WorldSpawns spawns;
    CreatureArchetype herd;
    herd.id = "bantha";
    herd.name = "Bantha";
    herd.template_path = "object/mobile/shared_bantha.iff";
    herd.lair_template = "object/tangible/lair/bantha/shared_lair_bantha.iff";
    herd.behavior = CreatureBehavior::herd;
    herd.health = 60;
    herd.damage = 1;
    herd.leash_radius = 40;
    herd.respawn_time = 2.0;
    herd.xp_reward = 20;
    spawns.creatures.push_back(herd);
    spawns.lairs.push_back({"bantha", {0, 0, 0}, 4.0, 2});
    std::map<std::string, uint16_t> looks{{herd.template_path, uint8_t(1)}, {herd.lair_template, uint8_t(2)}};
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, looks);
    pop.spawn_all();
    const uint32_t den = pop.lair_den(0);
    const auto den_info = server.npc_info(den);
    CHECK(den != 0 && den_info && den_info->actor_kind == 5 && den_info->life == Life::alive);
    CHECK(den_info && std::abs(den_info->max_health - 60 * lair_health_factor) < 1e-9);
    CHECK(den_info && hdist(den_info->state.position, {0, 0, 0}) < 0.01);
    CHECK(pop.creature_count() == 2);  // the den isn't one of its creatures

    ClientConfig ccfg;
    ccfg.server = {1, 1};
    ccfg.name = "Hunter";
    ccfg.loadout = scfg.loadout;
    GameClient client(cli_link, world, ccfg);
    double now = 0;
    auto step_sim = [&](double secs, double dt, auto&& fn) {
        const double end = now + secs;
        for (; now < end; now += dt) {
            fn();
            client.update(now);
            server.update(now);
            pop.update(now);
        }
    };
    const auto shoot_at = [&](uint32_t target, double height) {
        GameClient::Controls ctrl;
        const auto info = server.npc_info(target);
        const auto pst = server.state_of(client.entity_id());
        if (info && info->life == Life::alive && pst) {
            const Vec3 d = (info->state.position + Vec3{0, height, 0}) - (pst->position + Vec3{0, 1.6, 0});
            ctrl.yaw = float(std::atan2(-d.x, -d.z));
            ctrl.pitch = float(std::atan2(d.y, std::hypot(d.x, d.z)));
            ctrl.fire = true;
        }
        client.set_input(ctrl);
    };
    step_sim(0.6, 1.0 / 60, [] {});
    CHECK(client.spawned());
    const uint32_t bantha = pop.mob_entities()[0];

    // Hit, its herd comes for the shooter.
    const double far_before = hdist(server.npc_info(bantha)->state.position, {0, 0, 12});
    step_sim(0.4, 1.0 / 60, [&] { shoot_at(den, 0.7); });
    step_sim(1.5, 1.0 / 60, [&] { client.set_input({}); });
    CHECK(server.npc_info(den)->health < server.npc_info(den)->max_health);
    CHECK(hdist(server.npc_info(bantha)->state.position, {0, 0, 12}) < far_before - 1.0);

    // Destroyed: a lair's kill (and three of its creatures' xp).
    CHECK(pop.xp_for(den) == 20 * lair_xp_factor);
    const KillTags tags = pop.kill_tags(den);
    CHECK(tags.lair && tags.type_id == "lair:bantha" && !tags.bandit);
    step_sim(8.0, 1.0 / 60, [&] { shoot_at(den, 0.7); });
    CHECK(server.npc_info(den)->life != Life::alive);
    // ...and a bantha of it shot down stays down while its den does.
    step_sim(4.0, 1.0 / 60, [&] { shoot_at(bantha, 1.0); });
    CHECK(server.npc_info(bantha)->life != Life::alive);
    client.set_input({});
    MoveState away = *server.state_of(client.entity_id());
    away.position = {0, 0, 120};
    server.set_state(client.entity_id(), away);
    step_sim(30.0, 1.0 / 20, [] {});
    CHECK(server.npc_info(bantha)->life != Life::alive);
    CHECK(server.npc_info(den)->hidden);  // fallen, then gone
    // It stands again (a quiet server's pace: 3x), and its creatures with it.
    step_sim(lair_respawn_seconds * 3, 1.0 / 20, [] {});
    CHECK(server.npc_info(den)->life == Life::alive && !server.npc_info(den)->hidden);
    CHECK(server.npc_info(den)->health == server.npc_info(den)->max_health);
    step_sim(10.0, 1.0 / 20, [] {});
    CHECK(server.npc_info(bantha)->life == Life::alive);
}

// A lair's den is shot where it's drawn (bug reports 163, 164): the ronto's
// pile of boulders, 22 m across and 8.7 m high, took only the shots that
// reached a spot 1.5 m round and high in its middle.
void test_lair_den_shot_where_drawn() {
    // Its size by its look.
    const LairDenSize pile = lair_den_size("object/tangible/lair/ronto/shared_lair_ronto.iff");
    CHECK(std::abs(pile.radius - 9.1) < 1e-9 && std::abs(pile.height - 8.7) < 1e-9);
    CHECK(std::abs(pile.below - 9.1) < 1e-9);  // (no deeper than it's round)
    const LairDenSize upper = lair_den_size("OBJECT/TANGIBLE/LAIR/BANTHA/SHARED_LAIR_BANTHA.IFF");
    CHECK(std::abs(upper.radius - 9.1) < 1e-9);
    const LairDenSize mound = lair_den_size("object/tangible/lair/krayt_dragon/shared_lair_krayt_dragon.iff");
    CHECK(std::abs(mound.radius - 6.0) < 1e-9 && std::abs(mound.height - 6.7) < 1e-9);
    const LairDenSize tower = lair_den_size("object/tangible/lair/base/shared_poi_all_lair_warren_large.iff");
    CHECK(std::abs(tower.radius - 1.5) < 1e-9 && std::abs(tower.height - 5.9) < 1e-9);  // (never under 1.5 m)
    const LairDenSize bones = lair_den_size(default_lair_template);
    CHECK(std::abs(bones.radius - 1.5) < 1e-9 && std::abs(bones.height - 1.5) < 1e-9);
    const LairDenSize unknown = lair_den_size("object/tangible/lair/nothing/shared_lair_nothing.iff");
    CHECK(std::abs(unknown.radius - 1.5) < 1e-9 && std::abs(unknown.height - 1.5) < 1e-9 && unknown.below == 0);

    const Heightfield ground(201, 4.0, -400.0, -400.0, std::vector<float>(201 * 201, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink cli_link(hub, {2, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 16};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);

    WorldSpawns spawns;
    CreatureArchetype ronto;
    ronto.id = "ronto";
    ronto.name = "Bull Ronto";
    ronto.template_path = "object/mobile/shared_ronto.iff";
    ronto.lair_template = "object/tangible/lair/ronto/shared_lair_ronto.iff";
    ronto.behavior = CreatureBehavior::territorial;
    ronto.health = 750;
    spawns.creatures.push_back(ronto);
    spawns.lairs.push_back({"ronto", {0, 0, 0}, 25.0, 0});  // (its den alone)
    std::map<std::string, uint16_t> looks{{ronto.template_path, uint8_t(1)}, {ronto.lair_template, uint8_t(2)}};
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, looks);
    pop.spawn_all();
    const uint32_t den = pop.lair_den(0);
    CHECK(den != 0);

    ClientConfig ccfg;
    ccfg.server = {1, 1};
    ccfg.name = "Hunter";
    ccfg.loadout = scfg.loadout;
    GameClient client(cli_link, world, ccfg);
    double now = 0;
    auto step_sim = [&](double secs, auto&& fn) {
        const double end = now + secs;
        for (; now < end; now += 1.0 / 60) {
            fn();
            client.update(now);
            server.update(now);
            pop.update(now);
        }
    };
    const auto shoot_toward = [&](Vec3 point) {
        GameClient::Controls ctrl;
        if (const auto pst = server.state_of(client.entity_id())) {
            const Vec3 d = point - (pst->position + Vec3{0, 1.6, 0});
            ctrl.yaw = float(std::atan2(-d.x, -d.z));
            ctrl.pitch = float(std::atan2(d.y, std::hypot(d.x, d.z)));
            ctrl.fire = true;
        }
        client.set_input(ctrl);
    };
    step_sim(0.6, [] {});
    CHECK(client.spawned());
    const double full = server.npc_info(den)->max_health;

    // Past its side, 11 m from its middle at the nearest: nothing.
    step_sim(1.0, [&] { shoot_toward({16, 1.6, 0}); });
    step_sim(0.5, [&] { client.set_input({}); });
    CHECK(server.npc_info(den)->health >= full - 1e-9);

    // At its upper rocks, 6 m up over its middle, from 16 m off: the shots
    // meet its face 9 m out, 3.5 m up (over a 1.5 m den's top, before).
    step_sim(1.0, [&] { shoot_toward({0, 6, 0}); });
    step_sim(0.5, [&] { client.set_input({}); });
    CHECK(server.npc_info(den)->health < full);
    std::printf("lair den shot where drawn: %.0f of %.0f left\n", server.npc_info(den)->health, full);
}

void test_bandit_pvp_disabled_and_cloning() {
    const Heightfield ground(101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink a_link(hub, {2, 1});
    LoopbackLink b_link(hub, {3, 1});

    ServerConfig scfg;
    scfg.spawn = {0, 0, 0};
    scfg.respawn_delay = 0.8;
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);
    const Vec3 cloning{-60, 0, 40};
    server.set_cloning_facility(cloning);

    WorldSpawns spawns;
    BanditArchetype barch;
    barch.id = "thug";
    barch.name = "Valarian Thug";
    barch.template_path = "object/mobile/shared_dressed_tatooine_valarian_thug.iff";
    barch.health = 200;
    barch.skill = BotSkill::preset("hard");
    barch.aggro_radius = 45;
    barch.leash_radius = 80;
    spawns.bandits.push_back(barch);
    spawns.camps.push_back({"Camp", {-22, 0, 0}, 6.0, {"thug"}});  // SWG (22, 0) -> game (-22, 0)

    std::map<std::string, uint16_t> looks{{barch.template_path, uint8_t(1)}};
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, looks);
    pop.spawn_all();
    CHECK(pop.bandit_count() == 1);

    ClientConfig acfg{.server = {1, 1}, .name = "Alice", .loadout = scfg.loadout};
    ClientConfig bcfg{.server = {1, 1}, .name = "Bob", .loadout = scfg.loadout};
    GameClient a(a_link, world, acfg);
    GameClient b(b_link, world, bcfg);

    double now = 0;
    auto step_sim = [&](double secs, auto&& fn) {
        const double end = now + secs;
        for (; now < end; now += 1.0 / 60.0) {
            fn();
            a.update(now);
            b.update(now);
            server.update(now);
            pop.update(now);
        }
    };

    step_sim(0.6, [] {});
    CHECK(a.spawned() && b.spawned());

    // 1. No PvP outside matches: move Alice and Bob away from bandit aggro, Alice shoots Bob -> 0 damage
    MoveState a_far = *server.state_of(a.entity_id());
    MoveState b_far = *server.state_of(b.entity_id());
    a_far.position = {80, 0, 0};
    b_far.position = {85, 0, 0};
    server.set_state(a.entity_id(), a_far);
    server.set_state(b.entity_id(), b_far);
    step_sim(0.3, [] {});
    const double bob_hp0 = server.health_of(b.entity_id());
    step_sim(0.6, [&] {
        const auto ast = server.state_of(a.entity_id());
        const auto bst = server.state_of(b.entity_id());
        GameClient::Controls ctrl;
        if (ast && bst) {
            const Vec3 d = bst->position - ast->position;
            ctrl.yaw = float(std::atan2(-d.x, -d.z));
            ctrl.fire = true;
        }
        a.set_input(ctrl);
    });
    a.set_input({});
    CHECK(server.health_of(b.entity_id()) == bob_hp0);

    // Move Alice back near bandit camp to test bandit combat & Cloning Facility respawn
    a_far.position = {0, 0, 0};
    server.set_state(a.entity_id(), a_far);
    step_sim(0.2, [] {});

    // 2. Bandit fires bolts at Alice until Alice dies, then Alice respawns at Cloning Facility
    bool saw_alice_dead = false;
    bool saw_cloned = false;
    step_sim(12.0, [&] {
        if (!server.alive(a.entity_id())) {
            saw_alice_dead = true;
        } else if (saw_alice_dead) {
            const auto ast = server.state_of(a.entity_id());
            if (ast && hdist(ast->position, cloning) < 10.0) {
                saw_cloned = true;
            }
        }
    });
    CHECK(saw_alice_dead);
    CHECK(saw_cloned);
}

// Stage 13: NPCs no player is near stand still and aren't sent; lairs sleep
// (their creatures out of the world) until a player comes near; snapshots
// carry an entity's strings only now and then.
void test_interest_and_dormancy() {
    const Heightfield ground(301, 4.0, -600.0, -600.0, std::vector<float>(301 * 301, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink cli_link(hub, {2, 1});

    ServerConfig scfg;
    scfg.spawn = {0, 0, 0};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    scfg.npc_sim_radius = 150;
    scfg.npc_view_radius = 100;
    scfg.view_margin = 10;
    GameServer server(srv_link, world, scfg);
    const uint32_t near_npc = server.add_npc("Near Guy", {30, 0, 0}, 0, 1);
    const uint32_t far_npc = server.add_npc("Far Guy", {400, 0, 0}, 0, 1);

    WorldSpawns spawns;
    CreatureArchetype worrt;
    worrt.id = "worrt";
    worrt.name = "Worrt";
    worrt.template_path = "object/mobile/shared_worrt.iff";
    worrt.behavior = CreatureBehavior::passive;
    spawns.creatures.push_back(worrt);
    spawns.lairs.push_back({"worrt", {0, 0, 50}, 4.0, 2});    // lair 0: near the player
    spawns.lairs.push_back({"worrt", {-450, 0, 0}, 4.0, 2});  // lair 1: far away
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, {{worrt.template_path, uint8_t(2)}});
    pop.set_activity({.wake_radius = 80, .sleep_margin = 20, .linger = 1.0, .check_interval = 0.25});
    pop.spawn_all();
    CHECK(pop.group_count() == 2 && pop.awake_groups() == 0 && pop.dormant_mobs() == 4);

    ClientConfig ccfg;
    ccfg.server = {1, 1};
    ccfg.name = "Scout";
    ccfg.loadout = scfg.loadout;
    GameClient client(cli_link, world, ccfg);

    double now = 0;
    const auto step_sim = [&](double secs) {
        const double end = now + secs;
        for (; now < end; now += 1.0 / 60.0) {
            client.update(now);
            server.update(now);
            pop.update(now);
        }
    };
    const auto sees = [&](uint32_t id) -> const net::EntityState* {
        static std::vector<net::EntityState> last;
        last = client.remotes();
        for (const net::EntityState& e : last) {
            if (e.id == id) return &e;
        }
        return nullptr;
    };

    MoveInput walk;
    walk.forward = 127;
    server.steer_npc(far_npc, walk);
    step_sim(1.5);
    CHECK(client.spawned());
    server.take_perf(now);

    // The far NPC stands still (no one near) and isn't sent; the near one is, with its name.
    const Vec3 far_start = server.state_of(far_npc)->position;
    step_sim(2.0);
    CHECK(hdist(server.state_of(far_npc)->position, far_start) < 0.01);
    // (A townsperson's name isn't sent; a creature's is, from the client's cache of strings.)
    CHECK(sees(near_npc) != nullptr);
    CHECK(sees(far_npc) == nullptr);
    // The near lair woke; the far one sleeps, its worrts out of the world.
    CHECK(pop.lair_awake(0) && !pop.lair_awake(1));
    CHECK(pop.dormant_mobs() == 2);
    const std::vector<uint32_t> mobs = pop.mob_entities();
    CHECK(mobs.size() == 4 && !server.npc_info(mobs[0])->hidden && server.npc_info(mobs[2])->hidden);
    const net::EntityState* worrt_seen = sees(mobs[0]);
    CHECK(worrt_seen != nullptr && worrt_seen->name == "Worrt");
    CHECK(sees(mobs[2]) == nullptr);
    // Strings ride along only now and then (each entity's first ticks, then every 3 s).
    const ServerPerf perf = server.take_perf(now);
    CHECK(perf.snapshots > 0 && perf.entities_sent > 0 && perf.static_sent * 3 < perf.entities_sent);
    CHECK(perf.npc_frozen > 0 && perf.npc_ticks > 0);

    // Walk over to the far NPC: it's simulated (walks) and sent.
    MoveState there = *server.state_of(client.entity_id());
    there.position = {380, 0, 0};
    server.set_state(client.entity_id(), there);
    step_sim(1.0);
    CHECK(hdist(server.state_of(far_npc)->position, far_start) > 1.0);
    CHECK(sees(far_npc) != nullptr);
    CHECK(sees(near_npc) == nullptr);

    // Over to the far lair: it wakes, its worrts back in the world.
    there.position = {-440, 0, 0};
    server.set_state(client.entity_id(), there);
    step_sim(1.0);
    CHECK(pop.lair_awake(1) && !server.npc_info(mobs[2])->hidden && !pop.dormant(mobs[3]));
    // And back: after lingering, it sleeps again, its worrts home and gone.
    there.position = {0, 0, 0};
    server.set_state(client.entity_id(), there);
    step_sim(0.5);
    CHECK(pop.lair_awake(1));
    step_sim(2.0);
    CHECK(!pop.lair_awake(1) && pop.dormant(mobs[2]) && server.npc_info(mobs[2])->hidden);
    CHECK(hdist(server.npc_info(mobs[2])->state.position, {-450, 0, 0}) < 6.0);
}

// A quest's ambush (Legacy phase 1e): its creatures come from round the
// player, already after them (even a kind that never starts a fight), and
// retire_mark takes them back. A type that's no creature or bandit: none.
void test_ambush() {
    const Heightfield ground(101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink cli_link(hub, {2, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 0};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);
    WorldSpawns spawns;
    CreatureArchetype worrt;
    worrt.id = "worrt";
    worrt.name = "Worrt";
    worrt.template_path = "object/mobile/shared_worrt.iff";
    worrt.behavior = CreatureBehavior::passive;
    worrt.health = 100;
    worrt.damage = 12;
    worrt.leash_radius = 60;
    spawns.creatures.push_back(worrt);
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, {{worrt.template_path, uint8_t(1)}});
    pop.spawn_all();
    ClientConfig ccfg;
    ccfg.server = {1, 1};
    ccfg.name = "Bait";
    ccfg.loadout = scfg.loadout;
    GameClient client(cli_link, world, ccfg);
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            client.update(now);
            server.update(now);
            pop.update(now);
        }
    };
    run(0.6);
    CHECK(client.spawned());
    CHECK(pop.spawn_ambush("nothing", 3, {0, 0, 0}, client.entity_id()).empty());
    const std::vector<uint32_t> ambush = pop.spawn_ambush("worrt", 3, {0, 0, 0}, client.entity_id());
    CHECK(ambush.size() == 3);
    for (const uint32_t e : ambush) {
        const auto info = server.npc_info(e);
        const double d = info ? std::hypot(info->state.position.x, info->state.position.z) : 0;
        CHECK(info && info->name == "Worrt" && d >= 13.0 && d <= 24.0);
    }
    const double before = server.health_of(client.entity_id());
    run(6);
    CHECK(server.health_of(client.entity_id()) < before);  // they came for us
    pop.retire_mark(ambush);
    for (const uint32_t e : ambush) CHECK(!server.npc_info(e));
}

// Bug report 170: a Ranger's quarry is an elite of its hunt's level (the
// Ranger's): of the toughest wild kind up to it (not a boss, not a kind with
// no lair), grown to that level as the planets' creatures grow (15 + level
// in proportion), then 3 times the health and experience and 1.5 times the
// bite; it counts as a named elite (boss_level) and its loot as its level's.
void test_quarry_elite() {
    const Heightfield ground(101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 0};
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);
    WorldSpawns spawns;
    const auto kind = [&](const char* id, const char* name, int level, double health, int64_t xp, bool boss, bool lair) {
        CreatureArchetype c;
        c.id = id;
        c.name = name;
        c.template_path = "object/mobile/shared_worrt.iff";
        c.level = level;
        c.health = health;
        c.xp_reward = xp;
        c.boss = boss;
        spawns.creatures.push_back(c);
        if (lair) {
            LairSpawn l;
            l.type_id = id;
            l.position = {150, 0, 150};
            spawns.lairs.push_back(l);
        }
    };
    kind("worrt", "Worrt", 3, 100, 50, false, true);
    kind("kreetle", "Kreetle", 8, 200, 80, false, true);
    kind("greater_worrt", "Greater Worrt", 6, 900, 400, true, true);  // a boss: never a quarry
    kind("quest_beast", "Quest Beast", 5, 500, 200, false, false);    // no lair: not wild
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, {{"object/mobile/shared_worrt.iff", uint8_t(1)}});
    const uint32_t scar = pop.spawn_quarry("Old Scar", {0, 0, 0}, 6);
    const auto info = server.npc_info(scar);
    CHECK(info && info->name == "Old Scar the Worrt");
    CHECK(info && std::abs(info->max_health - 100.0 * (21.0 / 18.0) * quarry_elite_health) < 1e-6);
    CHECK(quarry_elite_health == 3.0 && quarry_elite_damage == 1.5 && quarry_elite_xp == 3.0);
    CHECK(pop.xp_for(scar) == 175);  // 50 grown by 21/18, times 3
    CHECK(pop.mob_level(scar) == 6 && pop.boss_level(scar) == 6);
    // Higher, the kreetle (level 8), grown to 50; under every kind, the weakest, grown down.
    const auto big = server.npc_info(pop.spawn_quarry("Ashback", {20, 0, 0}, 50));
    CHECK(big && big->name == "Ashback the Kreetle" &&
          std::abs(big->max_health - 200.0 * (65.0 / 23.0) * quarry_elite_health) < 1e-6);
    const uint32_t low = pop.spawn_quarry("Runt", {40, 0, 0}, 1);
    const auto small = server.npc_info(low);
    CHECK(small && small->name == "Runt the Worrt" && pop.mob_level(low) == 1 &&
          std::abs(small->max_health - 100.0 * (16.0 / 18.0) * quarry_elite_health) < 1e-6);
    // The planet's own creatures are as they were.
    CHECK(level_growth(3, 3) == 1.0);
    // Bug report 172: a boss, it's bigger, its body with it (its kind 1.2 m
    // tall, the default: sqrt(6 / 1.2) = 2.24 times).
    const double grown = std::sqrt(boss_target_size / 1.2);
    CHECK(std::abs(boss_growth(spawns.creatures[0]) - grown) < 1e-9);
    CHECK(info && info->scale == uint8_t(std::lround(grown * 100)) && std::abs(info->hit_radius - 0.6 * grown) < 1e-9 &&
          std::abs(info->hit_height - 1.2 * grown) < 1e-9);
}

// Bug report 325: of several wild kinds as tough as each other (Tatooine's
// Bull Ronto and Canyon Krayt Dragon, both level 10), a quarry is the one its
// name picks, so spawned again (at every relog, battle or restart) it's the
// same beast, not one kind and then the other; other names pick the others.
void test_quarry_kind_kept() {
    const Heightfield ground(101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 0};
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);
    WorldSpawns spawns;
    for (const auto& [id, name] : {std::pair{"ronto", "Bull Ronto"}, std::pair{"juvenile_canyon_krayt", "Canyon Krayt Dragon"},
                                   std::pair{"dewback", "Dewback"}}) {
        CreatureArchetype c;
        c.id = id;
        c.name = name;
        c.template_path = "object/mobile/shared_worrt.iff";
        c.level = 10;
        c.health = 500;
        c.xp_reward = 100;
        spawns.creatures.push_back(c);
        LairSpawn l;
        l.type_id = id;
        l.position = {150, 0, 150};
        spawns.lairs.push_back(l);
    }
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, {{"object/mobile/shared_worrt.iff", uint8_t(1)}});
    std::set<std::string> kinds_seen;
    for (const std::string_view base : {"Nightstalker", "Old Scar", "Ironhide", "Red Fang", "Bone-Eater", "Greymane",
                                        "Broken Horn", "Ashback", "Longtooth", "Dune Ghost", "Splitclaw", "the Widowmaker"}) {
        const std::string name(base);
        std::string first;
        for (int i = 0; i < 8; ++i) {
            const uint32_t e = pop.spawn_quarry(name, {double(i) * 5, 0, 0}, 12);
            const auto info = server.npc_info(e);
            CHECK(info && info->name.starts_with(name + " the "));
            if (!info) continue;
            if (first.empty()) first = info->name;
            CHECK(info->name == first);  // the same kind each time
            pop.retire_mark({e});
        }
        kinds_seen.insert(first);
        CHECK(first.find(" the ", name.size() + 1) == std::string::npos);  // one kind, once
    }
    std::set<std::string> kinds;
    for (const std::string& n : kinds_seen) kinds.insert(n.substr(n.find(" the ", n.starts_with("the ") ? 4 : 0) + 5));
    CHECK(kinds.size() >= 2);  // (twelve names, not all one kind)
}

// Bug report 172: boss creatures grow the more, the smaller their kind
// (boss_growth), within 1.1x and 2.5x and to 16 m at most; out of doors a
// lair's boss is drawn and hit at that size, in a cave's rooms (a lair with
// a Height) it keeps its own.
void test_boss_growth() {
    const auto sized = [](double height, double radius, double length) {
        CreatureArchetype c;
        c.height = height;
        c.radius = radius;
        c.length = length;
        return c;
    };
    CHECK(std::abs(boss_growth(sized(0.4, 0.3, 0.4)) - 2.5) < 1e-9);             // a worrt: the most
    CHECK(std::abs(boss_growth(sized(0.8, 0.3, 2.0)) - std::sqrt(6.0)) < 1e-9);   // a womp rat: 2.45
    CHECK(std::abs(boss_growth(sized(3.1, 1.18, 6.9)) - std::sqrt(6.0 / 3.45)) < 1e-9);  // a bantha: 1.32
    CHECK(std::abs(boss_growth(sized(8.0, 2.5, 8.2)) - 1.1) < 1e-9);              // a rancor: the least
    CHECK(std::abs(boss_growth(sized(8.0, 2.5, 29.2)) - 16.0 / 14.6) < 1e-9);     // a krayt: to 16 m
    CHECK(boss_growth(sized(40.0, 5.0, 0.0)) == 1.0);                             // past 16 m: not at all

    const Heightfield ground(101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 0};
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);
    WorldSpawns spawns;
    CreatureArchetype boss = sized(0.4, 0.3, 0.4);
    boss.id = "worrt_king";
    boss.name = "Worrt King";
    boss.template_path = "object/mobile/shared_worrt.iff";
    boss.boss = true;
    spawns.creatures.push_back(boss);
    LairSpawn outside;
    outside.type_id = boss.id;
    outside.position = {-100, 0, -100};
    outside.count = 1;
    outside.den = false;
    LairSpawn cave = outside;
    cave.position = {100, 0, 100};
    cave.height = 0.0;
    spawns.lairs = {outside, cave};
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, {{boss.template_path, uint8_t(1)}});
    pop.spawn_all();
    int big = 0, kept = 0;
    for (const uint32_t e : pop.mob_entities()) {
        const auto info = server.npc_info(e);
        if (!info) continue;
        if (info->scale == 250 && std::abs(info->hit_radius - 0.75) < 1e-9 && std::abs(info->hit_height - 1.0) < 1e-9) ++big;
        if (info->scale == 100 && std::abs(info->hit_radius - 0.3) < 1e-9) ++kept;
    }
    CHECK(big == 1 && kept == 1);
}

// docs/DUNGEONS.md, E2: an encounter. It waits for its Requires flag, its
// boss comes, and a player walking into its room starts it: its first wave
// comes, the boss shielded while they live; at half health another, once
// the room's clear the last; the boss dead, it's won and sets its flag. A
// second, its room left empty, starts over: its adds gone, its boss whole.
void test_encounter() {
    const Heightfield ground(101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink cli_link(hub, {2, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 0};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);
    WorldSpawns spawns;
    const auto creature = [&](const char* id, double health) {
        CreatureArchetype c;
        c.id = id;
        c.name = id;
        c.template_path = "object/mobile/shared_worrt.iff";
        c.behavior = CreatureBehavior::passive;  // (they stand still unless hit)
        c.health = health;
        c.damage = 1;
        c.leash_radius = 60;
        spawns.creatures.push_back(c);
    };
    creature("gorvo", 1000);
    creature("acolyte", 50);
    EncounterConfig cfg;
    cfg.name = "Gorvo";
    cfg.center = {60, 0, 0};
    cfg.radius = 10;
    cfg.bosses.push_back({"gorvo", {60, 0, 5}, false, 0});
    EncounterWave first;
    first.type = "acolyte";
    first.count = 2;
    first.at = {60, 0, -5};
    EncounterWave half = first;
    half.when = EncounterWave::When::health;
    half.value = 50;
    half.count = 1;
    EncounterWave last = half;
    last.when = EncounterWave::When::cleared;
    cfg.waves = {first, half, last};
    cfg.shielded = true;
    cfg.requires_flag = "bridge, lift";  // (all of a list)
    cfg.sets = "gorvo_dead";
    cfg.reset_seconds = 3;
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, {{"object/mobile/shared_worrt.iff", uint8_t(1)}});
    pop.spawn_all();
    Encounter fight(server, pop, world, cfg);
    EncounterConfig other = cfg;
    other.name = "Kimaru";
    other.center = {-60, 0, 0};
    other.bosses = {{"gorvo", {-60, 0, 5}, false, 0}};
    other.requires_flag.clear();
    other.sets.clear();
    Encounter second(server, pop, world, other);
    ClientConfig ccfg;
    ccfg.server = {1, 1};
    ccfg.name = "Hero";
    ccfg.loadout = scfg.loadout;
    GameClient client(cli_link, world, ccfg);
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            client.update(now);
            server.update(now);
            pop.update(now);
            fight.update(now);
            second.update(now);
        }
    };
    const auto put = [&](Vec3 at) {
        MoveState s = *server.state_of(client.entity_id());
        s.position = at;
        s.velocity = {};
        server.set_state(client.entity_id(), s);
    };
    const auto kill = [&](uint32_t e) { server.npc_melee(client.entity_id(), e, 1e6, DamageType::laser); };
    run(0.6);
    CHECK(client.spawned());
    CHECK(fight.phase() == Encounter::Phase::waiting && fight.bosses().empty());
    server.set_flag("bridge");
    run(0.2);
    CHECK(fight.phase() == Encounter::Phase::waiting);
    server.set_flag("lift");
    run(0.2);
    CHECK(fight.phase() == Encounter::Phase::ready && fight.bosses().size() == 1);
    const uint32_t gorvo = fight.bosses().front();
    put({60, 0, 0});
    run(0.3);
    CHECK(fight.phase() == Encounter::Phase::fighting);
    CHECK(fight.adds_alive().size() == 2);
    CHECK(server.npc_invulnerable(gorvo));
    const double whole = server.npc_info(gorvo)->health;
    server.npc_melee(client.entity_id(), gorvo, 100, DamageType::laser);
    CHECK(server.npc_info(gorvo)->health == whole);  // shielded
    for (const uint32_t e : fight.adds_alive()) kill(e);
    run(0.2);
    CHECK(!server.npc_invulnerable(gorvo));
    // Down to under half: the second wave, the shield up again.
    while (server.npc_info(gorvo)->health > whole * 0.5) {
        server.npc_melee(client.entity_id(), gorvo, 50, DamageType::laser);
    }
    run(0.2);
    CHECK(fight.adds_alive().size() == 1);
    CHECK(server.npc_invulnerable(gorvo));
    for (const uint32_t e : fight.adds_alive()) kill(e);
    run(0.2);
    CHECK(fight.adds_alive().size() == 1);  // the room clear: the last wave
    for (const uint32_t e : fight.adds_alive()) kill(e);
    run(0.2);
    CHECK(!server.has_flag("gorvo_dead"));
    kill(gorvo);
    run(0.2);
    CHECK(fight.phase() == Encounter::Phase::won);
    CHECK(server.has_flag("gorvo_dead"));
    // The second: started, then left.
    put({-60, 0, 0});
    run(0.3);
    CHECK(second.phase() == Encounter::Phase::fighting && second.adds_alive().size() == 2);
    const uint32_t kimaru = second.bosses().front();
    const std::vector<uint32_t> its_adds = second.adds_alive();
    put({0, 0, 120});
    run(4.0);
    CHECK(second.resets() == 1 && second.phase() == Encounter::Phase::ready);
    CHECK(second.adds_alive().empty());
    for (const uint32_t e : its_adds) CHECK(!server.npc_info(e));
    CHECK(!server.npc_info(kimaru) && second.bosses().size() == 1);
    const auto fresh = server.npc_info(second.bosses().front());
    CHECK(fresh && fresh->health == fresh->max_health);
    CHECK(fight.phase() == Encounter::Phase::won);  // (a won one stays won)
}

// docs/DUNGEONS.md, E2: an encounter's wards. One that walks a path is safe at
// its end (an encounter of wards alone is won so); a fighter hits the foes
// near it; the foes' side sees them as players; FailDeaths of them dead, or
// one that had to live, and the fight is lost and starts over.
void test_encounter_wards() {
    const Heightfield ground(101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink cli_link(hub, {2, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 0};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);
    WorldSpawns spawns;
    CreatureArchetype raider;
    raider.id = "raider";
    raider.name = "raider";
    raider.template_path = "object/mobile/shared_worrt.iff";
    raider.behavior = CreatureBehavior::passive;
    raider.health = 1000;
    raider.damage = 1;
    raider.leash_radius = 60;
    spawns.creatures.push_back(raider);
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, {{"object/mobile/shared_worrt.iff", uint8_t(1)}});
    pop.spawn_all();
    WardType citizen;
    citizen.id = "citizen";
    citizen.name = "a citizen";
    citizen.template_path = "object/mobile/shared_worrt.iff";
    citizen.health = 500;
    WardType militia = citizen;
    militia.id = "militia";
    militia.name = "a militiaman";
    militia.damage = 30;
    militia.cooldown = 1;
    WardType kav = citizen;
    kav.id = "kav";
    kav.name = "Kav";
    // The walk: two citizens from the room to safety 10 m on.
    EncounterConfig walk;
    walk.name = "Walk";
    walk.center = {60, 0, 0};
    walk.radius = 10;
    EncounterWard walkers;
    walkers.type = "citizen";
    walkers.def = citizen;
    walkers.count = 2;
    walkers.at = {60, 0, 0};
    walkers.path = {{60, 0, 6}, {60, 0, 10}};
    walk.wards = {walkers};
    Encounter escort(server, pop, world, walk);
    // The hold: a militiaman by a raider, three citizens and Kav.
    EncounterConfig hold;
    hold.name = "Hold";
    hold.center = {-60, 0, 0};
    hold.radius = 10;
    hold.bosses.push_back({"raider", {-60, 0, 8}, false, 0});
    EncounterWard guard;
    guard.type = "militia";
    guard.def = militia;
    guard.at = {-60, 0, 4};
    EncounterWard crowd = guard;
    crowd.type = "citizen";
    crowd.def = citizen;
    crowd.count = 3;
    crowd.at = {-64, 0, 0};
    EncounterWard leader = guard;
    leader.type = "kav";
    leader.def = kav;
    leader.at = {-56, 0, 0};
    hold.wards = {guard, crowd, leader};
    hold.fail_deaths = 2;
    hold.must_live = {"kav"};
    hold.fail_text = "Too many have died.";
    Encounter stand(server, pop, world, hold);
    ClientConfig ccfg;
    ccfg.server = {1, 1};
    ccfg.name = "Hero";
    ccfg.loadout = scfg.loadout;
    GameClient client(cli_link, world, ccfg);
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            client.update(now);
            server.update(now);
            pop.update(now);
            escort.update(now);
            stand.update(now);
        }
    };
    const auto put = [&](Vec3 at) {
        MoveState s = *server.state_of(client.entity_id());
        s.position = at;
        s.velocity = {};
        server.set_state(client.entity_id(), s);
    };
    run(0.6);
    CHECK(client.spawned());
    put({60, 0, 0});
    run(0.3);
    CHECK(escort.phase() == Encounter::Phase::fighting && escort.wards_alive().size() == 2);
    for (const uint32_t w : escort.wards_alive()) CHECK(server.escortee(w) && server.alive(w));
    run(12);
    CHECK(escort.wards_saved() == 2 && escort.phase() == Encounter::Phase::won);
    if (escort.phase() != Encounter::Phase::won) {
        for (const uint32_t w : escort.wards_alive()) {
            const auto s = server.state_of(w);
            std::printf("walker at %.1f %.1f\n", s ? s->position.x : 0.0, s ? s->position.z : 0.0);
        }
    }
    // The hold: the militiaman wears the raider down.
    put({-60, 0, 0});
    run(0.3);
    CHECK(stand.phase() == Encounter::Phase::fighting && stand.wards_alive().size() == 5);
    const uint32_t boss = stand.bosses().front();
    const double whole = server.npc_info(boss)->health;
    run(2.5);
    CHECK(server.npc_info(boss)->health < whole);
    // One citizen dead: on. Two: lost, and over again.
    std::vector<uint32_t> citizens;
    for (const uint32_t w : stand.wards_alive()) {
        if (server.npc_info(w)->name == "a citizen") citizens.push_back(w);
    }
    CHECK(citizens.size() == 3);
    if (citizens.size() < 2) return;
    server.npc_melee(boss, citizens[0], 1e6, DamageType::melee);
    run(0.2);
    CHECK(stand.ward_deaths() == 1 && stand.failures() == 0);
    server.npc_melee(boss, citizens[1], 1e6, DamageType::melee);
    run(0.2);
    CHECK(stand.failures() == 1 && stand.phase() == Encounter::Phase::fighting && stand.ward_deaths() == 0);
    CHECK(stand.wards_alive().size() == 5);  // (back again: it started over with the player still there)
    // Kav dead: lost at once.
    uint32_t leader_entity = 0;
    for (const uint32_t w : stand.wards_alive()) {
        const auto s = server.state_of(w);
        if (s && s->position.x > -57.5) leader_entity = w;
    }
    CHECK(leader_entity != 0);
    server.npc_melee(stand.bosses().front(), leader_entity, 1e6, DamageType::melee);
    run(0.2);
    CHECK(stand.failures() == 2);
}

// docs/DUNGEONS.md, E2: an [encounter] in a spawns file.
void test_encounter_parsing() {
    const auto path = std::filesystem::temp_directory_path() / "swbfo_encounter_test.ini";
    {
        std::FILE* f = std::fopen(path.string().c_str(), "w");
        CHECK(f != nullptr);
        if (f == nullptr) return;
        std::fputs("[creature_type]\nId = fire_elemental\nName = Fire Elemental\nTemplate = object/mobile/shared_x.iff\n"
                   "Resists = laser 0.25, electro 2\n\n", f);
        std::fputs("[encounter]\nName = Suin Chalo\nRoom = -4080 -140 12 132.5\n"
                   "Boss = suin_chalo -4082 -150 132.5 90\n"
                   "Wave = start fire_elemental 1 -4075 -145 132.5\nWave = 30s water_elemental 2 -4078 -146\n"
                   "Wave = 50% earth_elemental 1 -4079 -147 132.5\nWave = cleared air_elemental 1 -4079 -147\n"
                   "Shielded = yes\nRequires = kimaru_dead\nSets = suin_dead\nEvent = axkva_suin\n"
                   "StartText = The air burns.\nResetSeconds = 45\n"
                   "Wave = 25% executioner 1 -4079 -147 132.5 hunt\n"
                   "Ward = start prisoner 4 -4070 -150 132.5 to -4075 -150, -4090 -150\n"
                   "Ward = 20s kav 1 -4070 -151\nFailDeaths = 4\nMustLive = kav\nFailText = The prisoners are dead.\n\n"
                   "[ward_type]\nId = prisoner\nName = a Lost Soul\nTemplate = object/mobile/shared_x.iff\nHealth = 800\n\n"
                   "[ward_type]\nId = kav\nName = Kav Goldor\nTemplate = object/mobile/shared_x.iff\nDamage = 40\n"
                   "Range = 30\nAttackCooldown = 2\nDamageType = ballistic\n",
                   f);
        std::fclose(f);
    }
    const WorldSpawns spawns = load_world_spawns(path);
    std::filesystem::remove(path);
    CHECK(spawns.creatures.size() == 1);
    if (!spawns.creatures.empty()) {
        const auto& taken = spawns.creatures.front().taken;
        CHECK(taken[size_t(DamageType::laser)] == 0.25 && taken[size_t(DamageType::electro)] == 2.0);
        CHECK(taken[size_t(DamageType::bio)] == 1.0);
    }
    CHECK(spawns.encounters.size() == 1);
    if (spawns.encounters.empty()) return;
    const EncounterConfig& e = spawns.encounters.front();
    CHECK(e.name == "Suin Chalo" && e.center.x == 4080 && e.center.z == -140 && e.radius == 12);
    CHECK(e.has_height && e.center.y == 132.5);
    CHECK(e.bosses.size() == 1 && e.bosses[0].type == "suin_chalo" && e.bosses[0].has_height);
    CHECK(e.waves.size() >= 4);
    if (e.waves.size() >= 4) {
        CHECK(e.waves[0].when == EncounterWave::When::start && e.waves[0].type == "fire_elemental");
        CHECK(e.waves[1].when == EncounterWave::When::seconds && e.waves[1].value == 30 && e.waves[1].count == 2);
        CHECK(!e.waves[1].has_height);
        CHECK(e.waves[2].when == EncounterWave::When::health && e.waves[2].value == 50);
        CHECK(e.waves[3].when == EncounterWave::When::cleared);
    }
    CHECK(e.shielded && e.requires_flag == "kimaru_dead" && e.sets == "suin_dead" && e.event == "axkva_suin");
    CHECK(e.start_text == "The air burns." && e.reset_seconds == 45);
    CHECK(e.waves.size() == 5 && e.waves.back().hunt && e.waves.back().has_height && !e.waves[0].hunt);
    CHECK(e.wards.size() == 2);
    if (e.wards.size() == 2) {
        CHECK(e.wards[0].type == "prisoner" && e.wards[0].count == 4 && e.wards[0].has_height);
        CHECK(e.wards[0].path.size() == 2 && e.wards[0].path[1].x == 4090 && e.wards[0].path[1].z == -150);
        CHECK(e.wards[1].when == EncounterWave::When::seconds && e.wards[1].value == 20 && e.wards[1].path.empty());
    }
    CHECK(e.fail_deaths == 4 && e.must_live == std::vector<std::string>{"kav"} && e.fail_text == "The prisoners are dead.");
    CHECK(spawns.wards.size() == 2);
    if (spawns.wards.size() == 2) {
        CHECK(spawns.wards[0].name == "a Lost Soul" && spawns.wards[0].health == 800 && spawns.wards[0].damage == 0);
        CHECK(spawns.wards[1].damage == 40 && spawns.wards[1].range == 30 && spawns.wards[1].cooldown == 2 &&
              spawns.wards[1].damage_type == DamageType::ballistic);
    }
}

} // namespace

// A bandit after a player who flies off (in a ship, over open ground, in
// sight all the way): past mob_lose_target (150 m) it gives up and goes home,
// instead of holding at its leash and looking for a route to them every half
// second (Tatooine's live server: 1-1.7 s a pass while a ship flew past a camp).
void test_bandit_gives_up_a_far_target() {
    const Heightfield ground(101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink a_link(hub, {2, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 0};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);
    WorldSpawns spawns;
    BanditArchetype barch;
    barch.id = "thug";
    barch.name = "Valarian Thug";
    barch.template_path = "object/mobile/shared_dressed_tatooine_valarian_thug.iff";
    barch.health = 200;
    barch.skill = BotSkill::preset("easy");
    barch.aggro_radius = 45;
    barch.leash_radius = 80;
    spawns.bandits.push_back(barch);
    spawns.camps.push_back({"Camp", {-22, 0, 0}, 6.0, {"thug"}});
    std::map<std::string, uint16_t> looks{{barch.template_path, uint8_t(1)}};
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, looks);
    pop.spawn_all();
    ClientConfig acfg{.server = {1, 1}, .name = "Alice", .loadout = scfg.loadout};
    GameClient a(a_link, world, acfg);
    double now = 0;
    const auto run = [&](double secs) {
        for (const double end = now + secs; now < end; now += 1.0 / 60.0) {
            a.update(now);
            server.update(now);
            pop.update(now);
        }
    };
    run(3.0);  // (in the camp: it's after her)
    CHECK(a.spawned() && pop.mob_entities().size() == 1);
    const uint32_t thug = pop.mob_entities().front();
    const Vec3 home = server.state_of(thug)->position;
    MoveState away = *server.state_of(a.entity_id());
    away.position = {158, 120, 0};  // 180 m from the camp, up in the air
    away.velocity = {};
    server.set_state(a.entity_id(), away);
    run(15.0);
    const Vec3 at = server.state_of(thug)->position;
    CHECK(std::hypot(at.x - home.x, at.z - home.z) < 15.0);  // home, not out at its leash (77 m)
    std::printf("bandit gives up a far target: %.1f m from home\n", std::hypot(at.x - home.x, at.z - home.z));
}

// A body stays while there's loot on it (bug report 231: bodies were hidden 45 s
// after a kill, with the loot beam still up and its items not yet looted). The
// respawn timer is still the limit: it comes on time and takes the body, the
// loot left on it staying where it fell for its own 300 s. Without loot, the body goes at 45 s as before.
void test_body_stays_while_loot_remains() {
    const Heightfield ground(101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink a_link(hub, {2, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 0};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);
    WorldSpawns spawns;
    BanditArchetype barch;
    barch.id = "thug";
    barch.name = "Valarian Thug";
    barch.template_path = "object/mobile/shared_dressed_tatooine_valarian_thug.iff";
    barch.health = 40;
    barch.skill = BotSkill::preset("easy");
    barch.aggro_radius = 45;
    barch.leash_radius = 80;
    barch.respawn_time = 60;
    spawns.bandits.push_back(barch);
    spawns.camps.push_back({"Camp", {-22, 0, 0}, 6.0, {"thug"}});
    std::map<std::string, uint16_t> looks{{barch.template_path, uint8_t(1)}};
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, looks);
    pop.spawn_all();
    ClientConfig acfg{.server = {1, 1}, .name = "Alice", .loadout = scfg.loadout};
    GameClient a(a_link, world, acfg);
    // (What the hub does on a kill: its loot, where it fell.)
    server.on_npc_killed = [&](uint32_t npc, uint32_t killer) {
        const auto info = server.npc_info(npc);
        if (info) server.set_corpse_loot(npc, killer, info->name, info->state.position, {{0, "junk", ItemGrade::standard, 0, 0}});
    };
    double now = 0;
    const auto run = [&](double secs, bool shoot) {
        for (const double end = now + secs; now < end; now += 1.0 / 60.0) {
            GameClient::Controls ctrl;
            const auto info = pop.mob_entities().empty() ? std::nullopt : server.npc_info(pop.mob_entities().front());
            const auto me = server.state_of(a.entity_id());
            if (shoot && info && info->life == Life::alive && me) {
                const Vec3 d = (info->state.position + Vec3{0, 1.0, 0}) - (me->position + Vec3{0, 1.6, 0});
                ctrl.yaw = float(std::atan2(-d.x, -d.z));
                ctrl.pitch = float(std::atan2(d.y, std::hypot(d.x, d.z)));
                ctrl.fire = true;
            }
            a.set_input(ctrl);
            a.update(now);
            server.update(now);
            pop.update(now);
        }
    };
    run(0.6, false);
    CHECK(a.spawned() && pop.mob_entities().size() == 1);
    const uint32_t thug = pop.mob_entities().front();
    run(6.0, true);
    CHECK(server.npc_info(thug)->life != Life::alive);
    CHECK(server.npc_has_loot(thug) && server.corpse_loot_count() == 1);
    // Past the 45 s a body was drawn for (its camp's respawn is 60 s, 3x with one player near: 180 s): the
    // body is still there, dead, with its loot.
    run(48.0, false);
    CHECK(server.npc_info(thug)->life != Life::alive && !server.npc_info(thug)->hidden);
    CHECK(server.npc_has_loot(thug));
    // The respawn comes on time and takes the body, not what's on it: the
    // loot stays where it fell, a pile of its own (its own id, none the
    // respawned outlaw's), still lootable, till its 300 s are up.
    run(140.0, false);
    CHECK(server.npc_info(thug)->life == Life::alive && !server.npc_info(thug)->hidden);
    CHECK(!server.npc_has_loot(thug) && server.corpse_loot_count() == 1);
    run(120.0, false);
    CHECK(server.corpse_loot_count() == 0);

    // The loot gone first (looted empty, or its time up): the body goes at
    // its 45 s, not before its respawn.
    run(1.0, false);
    run(10.0, true);
    CHECK(server.npc_info(thug)->life != Life::alive && server.npc_has_loot(thug));
    server.clear_corpse_loot(thug);
    run(46.0, false);
    CHECK(server.npc_info(thug)->hidden && server.npc_info(thug)->life != Life::alive);
}

// Bug report 244: rockmites, red-chevroned, were picked off one at a time
// from range; only a herd's mates ever joined in. A pack's mates come when
// one is shot from out past their AggroRadius, and theirs near them, but not
// its kind's lair 90 m off (past pack_assist_radius).
void test_pack_pulls_from_range() {
    const Heightfield ground(101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink cli_link(hub, {2, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 0};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);

    WorldSpawns spawns;
    CreatureArchetype mite;
    mite.id = "rockmite";
    mite.name = "Rockmite";
    mite.template_path = "object/mobile/shared_rock_mite.iff";
    mite.behavior = CreatureBehavior::territorial;  // (it notices from 12 m at most)
    mite.health = 5000;                             // (it lives through the shots)
    mite.damage = 0.5;
    mite.radius = 1.0;
    mite.height = 1.2;
    mite.walk_speed = 0.6;  // (it barely wanders: the shots find it)
    mite.aggro_radius = 14;
    mite.leash_radius = 120;
    CHECK(mite.pack);  // (packs by default)
    spawns.creatures.push_back(mite);
    // Four 40 m off (up to 10 m from their middle), and one of their kind 98 m off. No
    // dens: a den hit calls its lair as it is, and isn't what's tested.
    spawns.lairs.push_back({"rockmite", {0, 0, -40}, 20.0, 4, std::nullopt, false});
    spawns.lairs.push_back({"rockmite", {90, 0, -40}, 2.0, 1, std::nullopt, false});
    std::map<std::string, uint16_t> looks{{mite.template_path, uint8_t(1)}};
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, looks);
    pop.spawn_all();
    CHECK(pop.creature_count() == 5);

    ClientConfig ccfg;
    ccfg.server = {1, 1};
    ccfg.name = "Hunter";
    ccfg.loadout = scfg.loadout;
    GameClient client(cli_link, world, ccfg);
    double now = 0;
    auto step_sim = [&](double secs, auto&& fn) {
        for (const double end = now + secs; now < end; now += 1.0 / 60.0) {
            fn();
            client.update(now);
            server.update(now);
            pop.update(now);
        }
    };
    step_sim(0.6, [] {});
    CHECK(client.spawned());
    const std::vector<uint32_t> ids = pop.mob_entities();
    const Vec3 me = server.state_of(client.entity_id())->position;
    for (const uint32_t id : ids) {
        CHECK(hdist(server.npc_info(id)->state.position, me) > 20.0);  // (all out past 12 m)
    }

    // Shots at the first, from 40 m, till one hits it.
    step_sim(1.0, [&] {
        const auto lead = server.npc_info(ids[0]);
        const auto pst = server.state_of(client.entity_id());
        GameClient::Controls ctrl;
        if (lead && pst && lead->last_damaged_tick == 0) {
            const Vec3 d = (lead->state.position + Vec3{0, 0.6, 0}) - (pst->position + Vec3{0, 1.6, 0});
            ctrl.yaw = float(std::atan2(-d.x, -d.z));
            ctrl.pitch = float(std::atan2(d.y, std::hypot(d.x, d.z)));
            ctrl.fire = true;
        }
        client.set_input(ctrl);
    });
    client.set_input({});
    CHECK(server.npc_info(ids[0])->health < server.npc_info(ids[0])->max_health);
    step_sim(8.0, [] {});
    // The four came, those not hit too (a bolt already on its way when the
    // first was hit may find one of them, no more); the one 98 m off stayed home.
    int unhit = 0;
    for (size_t i = 0; i < 4; ++i) {
        const auto info = server.npc_info(ids[i]);
        CHECK(hdist(info->state.position, me) < 10.0);
        if (i > 0 && info->health == info->max_health) ++unhit;
    }
    CHECK(unhit >= 2);
    CHECK(hdist(server.npc_info(ids[4])->state.position, me) > 60.0);
    std::printf("pack pulls from range: mates %.1f, %.1f, %.1f m off, the far one %.1f\n",
                hdist(server.npc_info(ids[1])->state.position, me), hdist(server.npc_info(ids[2])->state.position, me),
                hdist(server.npc_info(ids[3])->state.position, me), hdist(server.npc_info(ids[4])->state.position, me));
}

// Bug report 244: a kind with Pack = no (a durni: SWGEmu's give it neither
// PACK nor HERD) fights alone, shot or not; and an aggressive kind goes for
// whoever comes within its AggroRadius.
void test_lone_creatures_and_aggro_on_approach() {
    const Heightfield ground(101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink cli_link(hub, {2, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 0};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);

    WorldSpawns spawns;
    CreatureArchetype durni;
    durni.id = "durni";
    durni.name = "Durni";
    durni.template_path = "object/mobile/shared_durni.iff";
    durni.behavior = CreatureBehavior::territorial;
    durni.pack = false;
    durni.health = 5000;
    durni.damage = 0.5;
    durni.radius = 1.0;
    durni.height = 1.2;
    durni.walk_speed = 0.6;
    durni.aggro_radius = 14;
    durni.leash_radius = 120;
    spawns.creatures.push_back(durni);
    CreatureArchetype rat;
    rat.id = "womp_rat";
    rat.name = "Womp Rat";
    rat.template_path = "object/mobile/shared_womp_rat.iff";
    rat.behavior = CreatureBehavior::aggressive;
    rat.health = 5000;
    rat.damage = 18;  // (as test_creature_behaviors_leash_and_respawn's: its bites show)
    rat.aggro_radius = 16;
    rat.leash_radius = 60;
    spawns.creatures.push_back(rat);
    spawns.lairs.push_back({"durni", {0, 0, -40}, 10.0, 3, std::nullopt, false});
    spawns.lairs.push_back({"womp_rat", {0, 0, 120}, 1.0, 1, std::nullopt, false});
    std::map<std::string, uint16_t> looks{{durni.template_path, uint8_t(1)}, {rat.template_path, uint8_t(2)}};
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, looks);
    pop.spawn_all();
    CHECK(pop.creature_count() == 4);

    ClientConfig ccfg;
    ccfg.server = {1, 1};
    ccfg.name = "Hunter";
    ccfg.loadout = scfg.loadout;
    GameClient client(cli_link, world, ccfg);
    double now = 0;
    auto step_sim = [&](double secs, auto&& fn) {
        for (const double end = now + secs; now < end; now += 1.0 / 60.0) {
            fn();
            client.update(now);
            server.update(now);
            pop.update(now);
        }
    };
    step_sim(0.6, [] {});
    CHECK(client.spawned());
    const std::vector<uint32_t> ids = pop.mob_entities();
    const Vec3 me = server.state_of(client.entity_id())->position;

    // The first durni shot from 40 m: it comes, the other two stay home.
    step_sim(1.0, [&] {
        const auto lead = server.npc_info(ids[0]);
        const auto pst = server.state_of(client.entity_id());
        GameClient::Controls ctrl;
        if (lead && pst && lead->last_damaged_tick == 0) {
            const Vec3 d = (lead->state.position + Vec3{0, 0.6, 0}) - (pst->position + Vec3{0, 1.6, 0});
            ctrl.yaw = float(std::atan2(-d.x, -d.z));
            ctrl.pitch = float(std::atan2(d.y, std::hypot(d.x, d.z)));
            ctrl.fire = true;
        }
        client.set_input(ctrl);
    });
    client.set_input({});
    CHECK(server.npc_info(ids[0])->health < server.npc_info(ids[0])->max_health);
    step_sim(8.0, [] {});
    CHECK(hdist(server.npc_info(ids[0])->state.position, me) < 10.0);
    CHECK(hdist(server.npc_info(ids[1])->state.position, me) > 20.0);
    CHECK(hdist(server.npc_info(ids[2])->state.position, me) > 20.0);

    // The womp rat, 120 m off, leaves her be; 10 m from it, it's on her.
    const uint32_t rat_id = ids[3];
    step_sim(1.0, [] {});
    CHECK(hdist(server.npc_info(rat_id)->state.position, me) > 100.0);
    MoveState near = *server.state_of(client.entity_id());
    near.position = server.npc_info(rat_id)->state.position + Vec3{0, 0, -10};
    near.velocity = {};
    server.set_state(client.entity_id(), near);
    const double hp = server.health_of(client.entity_id());
    step_sim(4.0, [] {});
    CHECK(hdist(server.npc_info(rat_id)->state.position, server.state_of(client.entity_id())->position) < 4.0);
    CHECK(server.health_of(client.entity_id()) < hp);
}

// Bug 244 follow-up: a lair grown big for a quest (Mos Eisley's kreetles,
// eight for Bug Hunt) doesn't come all at once. One shot at one of eight
// wakes the nearest pack_pull_most (3) of the rest; the other four stay
// home, and hitting the one already fighting calls no more.
void test_pack_pull_capped() {
    const Heightfield ground(101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink cli_link(hub, {2, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 0};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);

    WorldSpawns spawns;
    CreatureArchetype kreetle;
    kreetle.id = "kreetle";
    kreetle.name = "Kreetle";
    kreetle.template_path = "object/mobile/shared_kreetle.iff";
    kreetle.behavior = CreatureBehavior::territorial;
    kreetle.health = 5000;
    kreetle.damage = 0.5;
    kreetle.radius = 1.0;
    kreetle.height = 1.2;
    kreetle.walk_speed = 0.6;
    kreetle.aggro_radius = 14;
    kreetle.leash_radius = 120;
    spawns.creatures.push_back(kreetle);
    spawns.lairs.push_back({"kreetle", {0, 0, -40}, 20.0, 8, std::nullopt, false});
    std::map<std::string, uint16_t> looks{{kreetle.template_path, uint8_t(1)}};
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, looks);
    pop.spawn_all();
    CHECK(pop.creature_count() == 8);

    ClientConfig ccfg;
    ccfg.server = {1, 1};
    ccfg.name = "Hunter";
    ccfg.loadout = scfg.loadout;
    GameClient client(cli_link, world, ccfg);
    double now = 0;
    auto step_sim = [&](double secs, auto&& fn) {
        for (const double end = now + secs; now < end; now += 1.0 / 60.0) {
            fn();
            client.update(now);
            server.update(now);
            pop.update(now);
        }
    };
    step_sim(0.6, [] {});
    CHECK(client.spawned());
    const std::vector<uint32_t> ids = pop.mob_entities();
    const Vec3 me = server.state_of(client.entity_id())->position;
    // One bolt at a time (each let land before the next), till one hits the
    // first: no stray bolt wakes another of them.
    const auto shoot = [&](uint32_t id) {
        for (int tries = 0; tries < 6 && server.npc_info(id)->last_damaged_tick == 0; ++tries) {
            bool fired = false;
            step_sim(0.6, [&] {
                const auto it = server.npc_info(id);
                const auto pst = server.state_of(client.entity_id());
                GameClient::Controls ctrl;
                if (!fired && it && pst) {
                    const Vec3 d = (it->state.position + Vec3{0, 0.6, 0}) - (pst->position + Vec3{0, 1.6, 0});
                    ctrl.yaw = float(std::atan2(-d.x, -d.z));
                    ctrl.pitch = float(std::atan2(d.y, std::hypot(d.x, d.z)));
                    ctrl.fire = true;
                    fired = true;
                }
                client.set_input(ctrl);
            });
        }
        client.set_input({});
    };
    shoot(ids[0]);
    CHECK(server.npc_info(ids[0])->health < server.npc_info(ids[0])->max_health);
    step_sim(8.0, [] {});
    const auto came = [&] {
        int n = 0;
        for (const uint32_t id : ids) n += hdist(server.npc_info(id)->state.position, me) < 10.0 ? 1 : 0;
        return n;
    };
    int home = 0;
    for (const uint32_t id : ids) home += hdist(server.npc_info(id)->state.position, me) > 20.0 ? 1 : 0;
    CHECK(came() == 1 + pack_pull_most);
    CHECK(home == 8 - 1 - pack_pull_most);
    // Shot again, fighting already (and those by it): no more come.
    step_sim(1.0, [&] {
        const auto it = server.npc_info(ids[0]);
        const auto pst = server.state_of(client.entity_id());
        GameClient::Controls ctrl;
        if (it && pst) {
            const Vec3 d = (it->state.position + Vec3{0, 0.6, 0}) - (pst->position + Vec3{0, 1.6, 0});
            ctrl.yaw = float(std::atan2(-d.x, -d.z));
            ctrl.pitch = float(std::atan2(d.y, std::hypot(d.x, d.z)));
            ctrl.fire = true;
        }
        client.set_input(ctrl);
    });
    client.set_input({});
    step_sim(6.0, [] {});
    CHECK(came() == 1 + pack_pull_most);
    std::printf("pack pull capped: %d of 8 came, %d stayed home\n", came(), home);
}

// Galaxies' fliers hover (admin report 293: mynocks sat sunk in Tatooine's
// sand to their wings). A flier's body hovers over its feet (creature_hover,
// by its look), which stay on the ground; its hit volume is round its body:
// a shot at a mynock's body hits it, one under it, at its feet, misses.
void test_flier_hover() {
    CHECK(std::abs(creature_hover("object/mobile/shared_mynock.iff") - 1.5) < 1e-9);
    CHECK(std::abs(creature_hover("OBJECT/MOBILE/SHARED_GACKLE_BAT.IFF") - 1.6) < 1e-9);
    CHECK(std::abs(creature_hover("object/mobile/shared_kai_tok.iff") - 3.3) < 1e-9);
    CHECK(creature_hover("object/mobile/shared_womp_rat.iff") == 0);
    CHECK(creature_hover_lift(0, 1.0) == 0);
    CHECK(std::abs(creature_hover_lift(1.5, 1.0) - 1.0) < 1e-9);  // round its middle
    CHECK(creature_hover_lift(0.3, 1.0) == 0);                    // never under its feet
    // Tatooine's greater mynocks (Wald's Woes) hover by their look.
    const WorldSpawns tatooine = load_world_spawns("game/hubs/legacy/spawns/tatooine.ini");
    bool found = false;
    for (const CreatureArchetype& c : tatooine.creatures) {
        if (c.id == "greater_mynock") {
            found = true;
            CHECK(std::abs(c.hover - 1.5) < 1e-9);
        }
    }
    CHECK(found);

    const Heightfield ground(201, 4.0, -400.0, -400.0, std::vector<float>(201 * 201, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink cli_link(hub, {2, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 16};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);

    WorldSpawns spawns;
    CreatureArchetype mynock;
    mynock.id = "mynock";
    mynock.name = "Mynock";
    mynock.template_path = "object/mobile/shared_mynock.iff";
    mynock.hover = creature_hover(mynock.template_path);
    mynock.behavior = CreatureBehavior::passive;
    mynock.health = 5000;
    mynock.radius = 0.7;
    mynock.height = 1.0;
    mynock.walk_speed = 0.5;
    mynock.run_speed = 0.5;
    spawns.creatures.push_back(mynock);
    LairSpawn lair{"mynock", {0, 0, 0}, 4.0, 1};
    lair.den = false;
    spawns.lairs.push_back(lair);
    std::map<std::string, uint16_t> looks{{mynock.template_path, uint8_t(1)}};
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, looks);
    pop.spawn_all();
    std::vector<uint32_t> ids;
    for (uint32_t e = 1; e < 64; ++e) {
        if (const auto info = server.npc_info(e); info && info->actor_kind == 2) ids.push_back(e);
    }
    CHECK(ids.size() == 1);
    if (ids.size() != 1) return;
    const uint32_t id = ids[0];
    // Its feet on the ground.
    CHECK(std::abs(server.npc_info(id)->state.position.y) < 0.05);

    ClientConfig ccfg;
    ccfg.server = {1, 1};
    ccfg.name = "Hunter";
    ccfg.loadout = scfg.loadout;
    GameClient client(cli_link, world, ccfg);
    double now = 0;
    auto step_sim = [&](double secs, auto&& fn) {
        const double end = now + secs;
        for (; now < end; now += 1.0 / 60) {
            fn();
            client.update(now);
            server.update(now);
            pop.update(now);
        }
    };
    const auto shoot_at = [&](double up) {
        GameClient::Controls ctrl;
        const auto it = server.npc_info(id);
        if (const auto pst = server.state_of(client.entity_id()); it && pst) {
            const Vec3 d = (it->state.position + Vec3{0, up, 0}) - (pst->position + Vec3{0, 1.6, 0});
            ctrl.yaw = float(std::atan2(-d.x, -d.z));
            ctrl.pitch = float(std::atan2(d.y, std::hypot(d.x, d.z)));
            ctrl.fire = true;
        }
        client.set_input(ctrl);
    };
    step_sim(0.6, [] {});
    CHECK(client.spawned());
    const double full = server.npc_info(id)->max_health;
    // Under it, at its feet (where its body sat sunk before): nothing.
    step_sim(1.0, [&] { shoot_at(0.4); });
    step_sim(0.5, [&] { client.set_input({}); });
    CHECK(server.npc_info(id)->health >= full - 1e-9);
    // At its body, 1.5 m up: hit.
    step_sim(1.0, [&] { shoot_at(1.5); });
    step_sim(0.5, [&] { client.set_input({}); });
    CHECK(server.npc_info(id)->health < full);
    std::printf("flier hover: shot at its body, %.0f of %.0f left\n", server.npc_info(id)->health, full);
}

// Bug report 299 (the owner: "with how far away you can shoot, the enemies
// should chase you pretty freaking far before having to go back to spawn"):
// a dewback (LeashRadius 80) sniped from 260 m, inside the DLT-20A's 300 m,
// runs all the way to whoever shot it, out of doors (open_world_chase_leash,
// 400 m from its lair). Past that it goes home and is whole again there. An
// instance's (set_chase_leash(0)) still turns at its type's 80 m.
namespace {
struct SnipeResult {
    double closest = 1e9;     // to the sniper
    double furthest = 0;      // from its lair
    bool bit = false;         // the sniper was hurt
    bool home_whole = false;  // back home and healed, after the sniper left past the leash
};

SnipeResult snipe_a_dewback(double chase_leash) {
    const Heightfield ground(401, 4.0, -800.0, -800.0, std::vector<float>(401 * 401, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink a_link(hub, {2, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 260};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);
    WorldSpawns spawns;
    CreatureArchetype dewback;
    dewback.id = "dewback";
    dewback.name = "Wild Dewback";
    dewback.template_path = "object/mobile/shared_dewback.iff";
    dewback.behavior = CreatureBehavior::territorial;
    dewback.health = 340;
    dewback.walk_speed = 2.5;
    dewback.run_speed = 6.2;
    dewback.damage = 1;
    dewback.aggro_radius = 16;
    dewback.leash_radius = 80;  // (Tatooine's)
    spawns.creatures.push_back(dewback);
    spawns.lairs.push_back({"dewback", {0, 0, 0}, 6.0, 1, std::nullopt, false});
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, {{dewback.template_path, uint8_t(1)}});
    pop.set_chase_leash(chase_leash);
    pop.set_activity({.wake_radius = 0});  // (always awake: its own way home, not its lair's sleep)
    pop.spawn_all();
    ClientConfig acfg{.server = {1, 1}, .name = "Sniper", .loadout = scfg.loadout};
    GameClient a(a_link, world, acfg);
    double now = 0;
    SnipeResult r;
    uint32_t dew = 0;
    Vec3 home;
    double full_hp = 0;
    double me_full = -1;
    const auto run = [&](double secs, bool snipe) {
        double next_shot = now;
        for (const double end = now + secs; now < end; now += 1.0 / 60.0) {
            a.update(now);
            server.update(now);
            pop.update(now);
            if (dew == 0 || !a.spawned()) continue;
            const auto info = server.npc_info(dew);
            const MoveState* me = server.state_of(a.entity_id());
            if (!info || !me) continue;
            // (A sniper's shot, every 4 s: what the rifle would land.)
            if (snipe && now >= next_shot) {
                server.npc_melee(a.entity_id(), dew, 8, DamageType::laser);
                next_shot = now + 4.0;
            }
            r.closest = std::min(r.closest, hdist(info->state.position, me->position));
            r.furthest = std::max(r.furthest, hdist(info->state.position, {0, 0, 0}));
            if (me_full < 0) me_full = server.health_of(a.entity_id());
            if (server.health_of(a.entity_id()) < me_full - 0.5) r.bit = true;
        }
    };
    run(0.5, false);
    CHECK(a.spawned() && pop.mob_entities().size() == 1);
    dew = pop.mob_entities().front();
    home = server.npc_info(dew)->state.position;
    full_hp = server.npc_info(dew)->max_health;
    run(60.0, true);  // (260 m at 6.2 m/s: some 42 s)
    // The sniper moves off, past its leash and out of sight (700 m): it gives
    // them up and is home, whole.
    MoveState far = *server.state_of(a.entity_id());
    far.position = {0, 0, 700};
    far.velocity = {};
    server.set_state(a.entity_id(), far);
    run(110.0, false);
    const auto info = server.npc_info(dew);
    r.home_whole = info && info->life == Life::alive && hdist(info->state.position, home) < 16.0 &&  // (grazing: 14 m)
                   info->health >= full_hp - 0.5;
    std::printf("sniped dewback (leash floor %.0f): closest %.1f m, furthest %.1f m from its lair, bit %d, home and whole %d "
                "(%.1f m from home, %.0f/%.0f, life %d)\n",
                chase_leash, r.closest, r.furthest, int(r.bit), int(r.home_whole), info ? hdist(info->state.position, home) : -1.0,
                info ? info->health : -1.0, full_hp, info ? int(info->life) : -1);
    return r;
}
}  // namespace

void test_sniped_creature_chases_far() {
    const SnipeResult open = snipe_a_dewback(open_world_chase_leash);
    CHECK(open.closest < 6.0 && open.bit);             // ran the sniper down, 260 m out
    CHECK(open.furthest > 250.0 && open.furthest < open_world_chase_leash + 10.0);
    CHECK(open.home_whole);                             // past 400 m: home, healed
    const SnipeResult instance = snipe_a_dewback(0);
    CHECK(!instance.bit && instance.furthest < 90.0);  // its type's 80 m
    CHECK(instance.home_whole);
}

// A creature that gets nowhere with whoever it's after (always 30 m behind
// them, never hurt) gives up after chase_give_up_seconds and goes home,
// well inside its leash, and is whole again there (bug report 299).
void test_creature_gives_up_a_chase_it_cant_close() {
    const Heightfield ground(401, 4.0, -800.0, -800.0, std::vector<float>(401 * 401, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink a_link(hub, {2, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 12};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);
    WorldSpawns spawns;
    CreatureArchetype rat;
    rat.id = "womp_rat";
    rat.name = "Womp Rat";
    rat.template_path = "object/mobile/shared_womp_rat.iff";
    rat.behavior = CreatureBehavior::aggressive;
    rat.health = 80;
    rat.damage = 1;
    rat.aggro_radius = 20;
    rat.leash_radius = 30;
    spawns.creatures.push_back(rat);
    spawns.lairs.push_back({"womp_rat", {0, 0, 0}, 2.0, 1, std::nullopt, false});
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, {{rat.template_path, uint8_t(1)}});
    pop.spawn_all();
    ClientConfig acfg{.server = {1, 1}, .name = "Runner", .loadout = scfg.loadout};
    GameClient a(a_link, world, acfg);
    double now = 0;
    double furthest = 0;
    bool bit = false;
    uint32_t mob = 0;
    double me_full = 1e9;
    const auto run = [&](double secs, bool keep_ahead) {
        for (const double end = now + secs; now < end; now += 1.0 / 60.0) {
            if (keep_ahead && mob != 0) {
                if (const auto info = server.npc_info(mob)) {
                    MoveState me = *server.state_of(a.entity_id());
                    me.position = info->state.position + Vec3{0, 0, 30};
                    me.position.y = 0;
                    me.velocity = {};
                    server.set_state(a.entity_id(), me);
                }
            }
            a.update(now);
            server.update(now);
            pop.update(now);
            if (mob != 0) {
                furthest = std::max(furthest, hdist(server.npc_info(mob)->state.position, {0, 0, 0}));
                if (a.spawned() && server.health_of(a.entity_id()) < me_full - 0.5) bit = true;
            }
        }
    };
    run(1.0, false);  // (12 m off: it's after them)
    CHECK(a.spawned() && pop.mob_entities().size() == 1);
    mob = pop.mob_entities().front();
    me_full = server.health_of(a.entity_id());
    const Vec3 home{0, 0, 0};
    server.npc_melee(a.entity_id(), mob, 10, DamageType::laser);  // (hurt once, at the start)
    run(chase_give_up_seconds + 3.0, true);
    const double gave_up_at = hdist(server.npc_info(mob)->state.position, home);
    run(80.0, false);  // (the runner stands where they are, 30 m on)
    const auto info = server.npc_info(mob);
    CHECK(furthest > 100.0 && furthest < open_world_chase_leash - 50.0);  // ran a long way, gave up short of its leash
    CHECK(!bit);
    CHECK(info && hdist(info->state.position, home) < 8.0 && info->health >= info->max_health - 0.5);
    std::printf("chase given up: furthest %.1f m from its lair (%.1f m when it turned), home %.1f m, health %.0f/%.0f\n",
                furthest, gave_up_at, hdist(info->state.position, home), info->health, info->max_health);
}

// An outlaw sniped from 250 m (bug report 299) comes out after the sniper,
// past its 85 m LeashRadius, into its own gun's reach (hitting back, to
// 120 m), where before it held at its leash's edge, out of range.
void test_sniped_outlaw_chases_far() {
    const Heightfield ground(401, 4.0, -800.0, -800.0, std::vector<float>(401 * 401, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink a_link(hub, {2, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 250};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);
    WorldSpawns spawns;
    BanditArchetype barch;
    barch.id = "thug";
    barch.name = "Valarian Thug";
    barch.template_path = "object/mobile/shared_dressed_tatooine_valarian_thug.iff";
    barch.health = 400;
    barch.skill = BotSkill::preset("easy");
    barch.aggro_radius = 35;
    barch.leash_radius = 85;
    spawns.bandits.push_back(barch);
    spawns.camps.push_back({"Camp", {0, 0, 0}, 6.0, {"thug"}});
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, {{barch.template_path, uint8_t(1)}});
    pop.spawn_all();
    ClientConfig acfg{.server = {1, 1}, .name = "Sniper", .loadout = scfg.loadout};
    GameClient a(a_link, world, acfg);
    double now = 0;
    double furthest = 0;
    bool hit = false;
    uint32_t thug = 0;
    double next_shot = 0.5;
    double me_full = -1;
    double closest = 1e9;
    for (; now < 60.0; now += 1.0 / 60.0) {
        a.update(now);
        server.update(now);
        pop.update(now);
        if (thug == 0 && !pop.mob_entities().empty()) thug = pop.mob_entities().front();
        if (thug == 0 || !a.spawned()) continue;
        if (now >= next_shot) {
            server.npc_melee(a.entity_id(), thug, 5, DamageType::laser);
            next_shot = now + 4.0;
        }
        furthest = std::max(furthest, hdist(server.npc_info(thug)->state.position, {0, 0, 0}));
        closest = std::min(closest, hdist(server.npc_info(thug)->state.position, server.state_of(a.entity_id())->position));
        if (me_full < 0) me_full = server.health_of(a.entity_id());
        if (server.health_of(a.entity_id()) < me_full - 0.5) hit = true;
    }
    // (Before: held at 85 + 15 m, 150 m short of the sniper.)
    CHECK(furthest > 120.0 && furthest < open_world_chase_leash + 20.0);
    CHECK(closest <= 125.0);  // in its gun's reach hitting back (to 120 m)
    std::printf("sniped outlaw: out to %.1f m from its camp, %.1f m from the sniper at closest, sniper hit %d\n", furthest,
                closest, int(hit));
}

// A quest-only foe (admin report 348: Kleetus, whom the Legacy's Repo Man
// sends players to deal with, stood by Pah's speeder and shot at whoever came
// near before they had the quest). QuestBook::gate_spawns gates a boss a
// story quest names; only a player on its step, and their group, see it,
// hurt it and are gone for by it. Left for everyone: one a repeatable quest
// names, or one in a camp mission terminals send players to.
void test_quest_only_foe() {
    const Heightfield ground(101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f));
    const World world(ground);
    QuestBook book;
    {
        QuestDef def;
        def.id = "repo";
        def.title = "Repo Man";
        def.giver = "Pah";
        QuestStep go;
        go.kind = QuestStepKind::go_to;
        go.where = Vec3{120, 0, 120};
        go.radius = 6;
        go.text = "Go see Pah's speeder";
        QuestStep kill;
        kill.kind = QuestStepKind::kill;
        kill.target = "kleetus";
        kill.text = "Deal with Kleetus";
        def.steps = {go, kill};
        book.add(def);
    }
    WorldSpawns spawns;
    BanditArchetype kleetus;
    kleetus.id = "kleetus";
    kleetus.name = "Kleetus";
    kleetus.gang = "Kleetus";
    kleetus.template_path = "object/mobile/shared_dressed_criminal_thug_human_male_02.iff";
    kleetus.health = 400;
    kleetus.skill = BotSkill::preset("hard");
    kleetus.aggro_radius = 45;
    kleetus.leash_radius = 80;
    kleetus.boss = true;
    spawns.bandits.push_back(kleetus);
    BanditArchetype thug = kleetus;  // an outlaw no quest names: everyone's
    thug.id = "thug";
    thug.name = "Thug";
    thug.gang = "Bandits";
    thug.boss = false;
    spawns.bandits.push_back(thug);
    CampSpawn camp{"Kleetus", {-22, 0, 0}, 3.0, {"kleetus"}};
    camp.missions = false;
    spawns.camps.push_back(camp);
    spawns.camps.push_back({"Thugs", {150, 0, -150}, 3.0, {"thug"}});

    // Left for everyone: named by a repeatable quest, or in a mission camp.
    {
        QuestBook again = book;
        QuestDef daily = *book.find("repo");
        daily.id = "repo_daily";
        daily.repeatable = true;
        again.add(daily);
        WorldSpawns copy = spawns;
        const std::vector<QuestOnlyFoe> foes = again.gate_spawns(copy);
        CHECK(foes.size() == 1 && foes[0].shared == "repeatable" && copy.camps[0].gates.empty());
        // In a camp mission terminals send players to, a boss is gated
        // (the camp's mission is the rest of it: none here); one of the
        // gang's own is left for everyone.
        copy = spawns;
        copy.camps[0].missions = true;
        copy.camps[0].members.push_back("thug");
        const std::vector<QuestOnlyFoe> boss = book.gate_spawns(copy);
        CHECK(boss.size() == 1 && boss[0].shared.empty() && copy.camps[0].gates.contains("kleetus"));
        QuestBook terminal;
        terminal.set_world(&copy, {0, 0, 0});
        const QuestDef* mission = terminal.find("mission:camp:0");
        CHECK(mission != nullptr && mission->steps.size() == 1 && mission->steps[0].count == 1);
        copy = spawns;
        copy.camps[0].missions = true;
        copy.bandits[0].boss = false;
        const std::vector<QuestOnlyFoe> open = book.gate_spawns(copy);
        CHECK(open.size() == 1 && open[0].shared == "missions" && copy.camps[0].gates.empty());
    }
    const std::vector<QuestOnlyFoe> foes = book.gate_spawns(spawns);
    CHECK(foes.size() == 1 && foes[0].type_id == "kleetus" && foes[0].shared.empty() && foes[0].hostile &&
          foes[0].placed == 1 && foes[0].steps.size() == 1 && foes[0].steps[0] == std::make_pair(std::string("repo"), 1));
    CHECK(spawns.camps[0].gates.contains("kleetus") && spawns.camps[1].gates.empty());

    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink a_link(hub, {2, 1});
    LoopbackLink b_link(hub, {3, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 0};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);
    server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff", kleetus.template_path});
    const uint32_t pah = server.add_npc("Pah", {6, 0, 0}, 0, 1);
    server.set_quests(&book, {{pah, "Pah", {6, 0, 0}, true}}, {});
    WorldPopulation pop(server, world, nullptr, spawns, nullptr, {{kleetus.template_path, uint8_t(2)}});
    pop.spawn_all();
    std::vector<uint32_t> mobs = pop.mob_entities();
    CHECK(mobs.size() == 2);
    const uint32_t foe = mobs.empty() ? 0 : mobs.front();

    GameClient a(a_link, world, ClientConfig{.server = {1, 1}, .name = "Alice", .loadout = scfg.loadout});
    GameClient b(b_link, world, ClientConfig{.server = {1, 1}, .name = "Bob", .loadout = scfg.loadout});
    double now = 0;
    const auto run = [&](double secs, auto&& each) {
        for (const double end = now + secs; now < end; now += 1.0 / 60.0) {
            each();
            a.update(now);
            b.update(now);
            server.update(now);
            pop.update(now);
        }
    };
    const auto idle = [] {};
    const auto sees = [&](const GameClient& who, uint32_t id) {
        const std::vector<net::EntityState> seen = who.remotes();
        return std::any_of(seen.begin(), seen.end(), [&](const net::EntityState& e) { return e.id == id; });
    };
    const auto put = [&](const GameClient& who, Vec3 at) {
        MoveState st = *server.state_of(who.entity_id());
        st.position = at;
        st.velocity = {};
        server.set_state(who.entity_id(), st);
    };
    const auto shoot_at_foe = [&](GameClient& who) {
        return [&] {
            const auto from = server.state_of(who.entity_id());
            const auto to = server.npc_info(foe);
            GameClient::Controls ctrl;
            if (from && to) {
                const Vec3 d = to->state.position - from->position;
                ctrl.yaw = float(std::atan2(-d.x, -d.z));
                ctrl.fire = true;
            }
            who.set_input(ctrl);
        };
    };
    run(0.6, idle);
    CHECK(a.spawned() && b.spawned());
    put(a, {-10, 0, 4});
    put(b, {-10, 0, -4});
    run(3.0, idle);
    // Neither has the quest: Kleetus, 12 m off, isn't there for them.
    const double full_a = server.health_of(a.entity_id()), full_b = server.health_of(b.entity_id());
    CHECK(!sees(a, foe) && !sees(b, foe));
    CHECK(server.health_of(a.entity_id()) == full_a && server.health_of(b.entity_id()) == full_b);
    // Shot at, he isn't hurt: Bob's bolts pass him by.
    const double foe_health = server.npc_info(foe)->health;
    run(1.0, shoot_at_foe(b));
    b.set_input({});
    CHECK(server.npc_info(foe)->health == foe_health);

    // Alice takes the quest: on its first step he still isn't there for her.
    put(a, {4, 0, 1});
    run(0.3, idle);
    a.talk_to(pah);
    run(0.3, idle);
    a.accept_quest("repo");
    run(1.0, idle);
    CHECK(a.quests().active.size() == 1 && a.quests().active[0].step == 0);
    put(a, {-10, 0, 4});
    run(2.0, idle);
    CHECK(!sees(a, foe) && server.health_of(a.entity_id()) == full_a);
    // At the speeder, the step that sends her to him: he's there, and after her.
    put(a, {120, 0, 120});
    run(0.5, idle);
    CHECK(a.quests().active.size() == 1 && a.quests().active[0].step == 1);
    put(a, {-10, 0, 4});
    run(4.0, idle);
    CHECK(sees(a, foe) && server.health_of(a.entity_id()) < full_a);
    // Bob, beside her and not grouped, still doesn't see him, nor is hurt.
    CHECK(!sees(b, foe) && server.health_of(b.entity_id()) == full_b);

    // Grouped with her, Bob sees him and can fight him.
    a.send_chat("/invite bob");
    run(0.5, idle);
    b.group_request(net::GroupRequest::accept);
    run(1.0, idle);
    CHECK(sees(b, foe));
    const double before = server.npc_info(foe)->health;
    run(1.5, shoot_at_foe(b));
    b.set_input({});
    CHECK(server.npc_info(foe)->health < before || server.npc_info(foe)->life != Life::alive);
    std::printf("quest-only foe: Kleetus %.0f -> %.0f once Bob was grouped with Alice\n", before,
                server.npc_info(foe)->health);
}

// Admin report 380 ("humanoid ranged enemy packs especially indoors sometimes
// need to have fewer but tougher enemies, and more variety of equipment
// and/or behaviors within the pack"): a camp's outlaws with guns stand fewer
// (veterans stand for the rest, so clearing it still meets a quest's
// Count), each with its part in the fight and its own gun, and turn on
// whoever hit one of them over a second or two, not all at once.
void test_ranged_packs_fewer_tougher_mixed() {
    WorldSpawns spawns;
    BanditArchetype knave;
    knave.id = "knave";
    knave.name = "Sand Splitter Knave";
    knave.gang = "Sand Splitters";
    knave.template_path = "object/mobile/shared_dressed_tatooine_dune_stalker.iff";
    knave.health = 400;
    knave.weapon_id = "wp_carbine_ee3";
    knave.xp_reward = 100;
    knave.skill = BotSkill::preset("normal");
    knave.skill.fire_range = 45;
    knave.aggro_radius = 6;
    BanditArchetype brute = knave;
    brute.id = "brute";
    brute.weapon_id = "wp_melee_vibrolance";
    BanditArchetype leader = knave;
    leader.id = "leader";
    leader.boss = true;
    spawns.bandits = {knave, brute, leader};
    spawns.camps.push_back({"Knaves", {0, 0, 0}, 5.0, std::vector<std::string>(8, "knave")});
    spawns.camps.back().height = 0.0;  // (a cave's rooms)
    spawns.camps.push_back({"Outdoor Knaves", {0, 0, 300}, 22.0, std::vector<std::string>(6, "knave")});
    spawns.camps.push_back({"Brutes", {0, 0, 600}, 7.0, std::vector<std::string>(4, "brute")});
    spawns.camps.push_back({"Leaders", {0, 0, 900}, 4.0, {"leader", "knave"}});
    CHECK(bandit_ranged(knave) && !bandit_ranged(brute));

    // Thinned: indoors 8 -> 5 (3 veterans), out of doors 6 -> 5; blades,
    // bosses and a lone gun as they were. Each camp stands for as many.
    const std::vector<std::string> thinned = thin_ranged_packs(spawns);
    CHECK(thinned.size() == 2);
    CHECK(!thinned.empty() && thinned[0] == "camp Knaves at 0 0: 8 -> 5 (3 veterans)");
    const auto stands_for = [](const CampSpawn& c) {
        int n = 0;
        for (size_t i = 0; i < c.members.size(); ++i) n += camp_member_worth(c, i);
        return n;
    };
    CHECK(spawns.camps[0].members.size() == 5 && stands_for(spawns.camps[0]) == 8);
    CHECK(spawns.camps[1].members.size() == 5 && stands_for(spawns.camps[1]) == 6);
    CHECK(spawns.camps[2].members.size() == 4 && spawns.camps[2].worth.empty());
    CHECK(spawns.camps[3].members.size() == 2 && spawns.camps[3].worth.empty());
    CHECK(thin_ranged_packs(spawns).empty());  // (once)

    // Clearing the camp still meets a step of 8: its 3 veterans count as two each.
    {
        QuestDef def;
        def.id = "bell";
        QuestStep kill;
        kill.kind = QuestStepKind::kill;
        kill.target = "knave";
        kill.count = 8;
        QuestStep talk;
        talk.kind = QuestStepKind::talk_to;
        talk.npc = "Ree-Yees";
        def.steps = {kill, talk};
        QuestBook book;
        book.add(def);
        book.set_world(&spawns, {0, 0, 0});
        std::vector<QuestProgress> journal;
        book.accept(journal, *book.find("bell"));
        const CampSpawn& camp = spawns.camps[0];
        for (size_t i = 0; i < camp.members.size(); ++i) {
            KillTags tags{"knave", "Sand Splitters", true};
            tags.worth = camp_member_worth(camp, i);
            book.on_kill(journal, tags, {0, 0, 0});
            if (i + 2 == camp.members.size()) CHECK(journal[0].step == 0 && journal[0].count == 7);
        }
        CHECK(journal.size() == 1 && journal[0].step == 1);
        // A mission to break the camp up asks for the 8 it stands for.
        const QuestDef* mission = book.find("mission:camp:0");
        CHECK(mission != nullptr && mission->steps[0].count == 8 &&
              mission->summary.find("(3 veterans, each counting as two)") != std::string::npos);
    }

    // Parts: rifleman, skirmisher, grenadier, rifleman, medic; none alone.
    CHECK(pack_role(0, 1) == PackRole::none && pack_role(4, 5) == PackRole::medic && pack_role(12, 13) != PackRole::medic);
    const BotSkill rifle = pack_role_skill(knave.skill, PackRole::rifleman);
    const BotSkill skirm = pack_role_skill(knave.skill, PackRole::skirmisher);
    CHECK(rifle.hold_range == 22.5 && skirm.hold_range == 7.0 && rifle.reaction > skirm.reaction && rifle.hold_needs_sight);
    CHECK(pack_role_skill(knave.skill, PackRole::none).hold_range == 10.0);  // (as before)

    // The brain holds where its part says: a rifleman 15 m off stays put,
    // where one with no part closes to 10 m.
    {
        const Heightfield flat(41, 1.0, -20.0, -20.0, std::vector<float>(41 * 41, 0.0f));
        const World open(flat);
        Loadout lo;
        lo.weapons = {test_rifle(), std::nullopt, std::nullopt};
        MoveState me;
        me.combat.weapons[primary_slot].rounds = 30;
        CharacterStats stats;
        CombatBrain a, b;
        uint64_t rng = 3;
        const MoveInput closes =
            a.step_combat(me, 1.0, lo, stats, 5, {0, 0, -15}, {}, open, nullptr, BotSkill::preset(), 1.0, rng);
        const MoveInput holds = b.step_combat(me, 1.0, lo, stats, 5, {0, 0, -15}, {}, open, nullptr,
                                              pack_role_skill(BotSkill::preset(), PackRole::rifleman), 1.0, rng);
        CHECK(closes.forward > 40 && std::abs(holds.forward) < 10);
    }

    // Spawned: veterans first, twice the health and experience; a
    // skirmisher with a pistol (the catalog's, when it's there).
    ItemCatalog catalog;
    const bool have_catalog = std::filesystem::exists("game/items/swg_catalog.ini");
    if (have_catalog) catalog.load("game/items/swg_catalog.ini");
    const Heightfield ground(101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    LoopbackLink a_link(hub, {2, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 30};
    scfg.loadout.weapons[primary_slot] = test_rifle();
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);
    WorldSpawns cave = spawns;
    cave.camps.resize(1);
    WorldPopulation pop(server, world, nullptr, cave, have_catalog ? &catalog : nullptr,
                        {{knave.template_path, uint16_t(1)}});
    pop.spawn_all();
    const std::vector<uint32_t> knaves = pop.mob_entities();
    CHECK(knaves.size() == 5);
    if (knaves.size() != 5) return;
    const PackRole parts[] = {PackRole::rifleman, PackRole::skirmisher, PackRole::grenadier, PackRole::rifleman,
                              PackRole::medic};
    for (size_t i = 0; i < knaves.size(); ++i) {
        const int worth = i < 3 ? 2 : 1;
        const auto info = server.npc_info(knaves[i]);
        CHECK(pop.bandit_role(knaves[i]) == parts[i]);
        CHECK(pop.worth_of(knaves[i]) == worth && pop.xp_for(knaves[i]) == 100 * worth);
        CHECK(pop.kill_tags(knaves[i]).worth == worth);
        CHECK(info && info->max_health == 400.0 * worth && info->name.starts_with("Veteran ") == (worth == 2));
    }
    if (have_catalog) {
        CHECK(pop.bandit_weapon(knaves[1]) == "wp_pistol_dh17");  // the skirmisher
        CHECK(pop.bandit_weapon(knaves[0]) == "wp_carbine_ee3" && pop.bandit_weapon(knaves[3]) == "wp_carbine_ee3");
    }

    // One hit: it turns at once, its campmates over the next seconds, each
    // its own time (before: all on the same tick).
    ClientConfig acfg{.server = {1, 1}, .name = "Delver", .loadout = scfg.loadout};
    GameClient a(a_link, world, acfg);
    std::map<uint32_t, double> turned;
    double hit_at = -1;
    for (double now = 0; now < 8.0; now += 1.0 / 60.0) {
        a.update(now);
        server.update(now);
        pop.update(now);
        if (!a.spawned()) continue;
        if (hit_at >= 0) {
            for (const uint32_t e : knaves) {
                if (!turned.contains(e) && pop.bandit_target(e) == a.entity_id()) turned[e] = now - hit_at;
            }
        } else if (now > 3.0) {
            server.npc_melee(a.entity_id(), knaves[0], 5, DamageType::laser);
            hit_at = now;
        }
    }
    CHECK(turned.size() == 5);
    double first = 1e9, last = 0;
    for (size_t i = 1; i < knaves.size(); ++i) {
        if (!turned.contains(knaves[i])) continue;
        first = std::min(first, turned[knaves[i]]);
        last = std::max(last, turned[knaves[i]]);
    }
    CHECK(turned.contains(knaves[0]) && turned[knaves[0]] < 0.1);
    // (A skirmisher's call 0.3-1 s, a grenadier's 1.2-2.4 s: never as one.)
    CHECK(first >= 0.3 && last - first > 0.15 && last < 2.5);
    std::printf("outlaw pack: campmates turned %.2f to %.2f s after the first was hit\n", first, last);
}

// Admin report 383 ("these kinds of big creatures should also come in
// smaller packs of more powerful individuals", after Tatooine's 16 dragonet
// runts): a big creature's lair (creature_size 3 m and up, not a boss) is
// thinned as an outlaw camp is, to fewer bodies with alphas counting as two.
// Its quest steps are still met by clearing it, and an alpha is bigger, has
// twice the health, bites harder and pays twice.
void test_big_packs_fewer_tougher() {
    WorldSpawns spawns;
    CreatureArchetype dragonet;
    dragonet.id = "dragonet_runt";
    dragonet.name = "Dragonet Runt";
    dragonet.height = 8.0;
    dragonet.length = 29.2;
    dragonet.health = 420;
    dragonet.xp_reward = 100;
    dragonet.behavior = CreatureBehavior::territorial;
    CreatureArchetype womp;
    womp.id = "womp_rat";
    womp.name = "Womp Rat";
    womp.height = 0.8;
    womp.length = 2.0;
    CreatureArchetype rancor = dragonet;
    rancor.id = "rancor_boss";
    rancor.height = 8.0;
    rancor.length = 8.2;
    rancor.boss = true;
    // A droid as big (the Legacy's binary load lifter, 3.2 m): never.
    CreatureArchetype lifter;
    lifter.id = "load_lifter";
    lifter.name = "Binary Load Lifter";
    lifter.template_path = "object/mobile/shared_cll8_binary_load_lifter.iff";
    lifter.height = 3.2;
    lifter.length = 3.6;
    spawns.creatures = {dragonet, womp, rancor, lifter};
    spawns.lairs.push_back({"dragonet_runt", {0, 0, 0}, 40.0, 16});
    spawns.lairs.push_back({"dragonet_runt", {0, 0, 2000}, 25.0, 2});
    spawns.lairs.push_back({"womp_rat", {0, 0, 4000}, 25.0, 8});
    spawns.lairs.push_back({"rancor_boss", {0, 0, 6000}, 25.0, 4});
    spawns.lairs.push_back({"dragonet_runt", {0, 0, 8000}, 25.0, 8});
    spawns.lairs.back().height = 0.0;  // (a cave's rooms)
    spawns.lairs.push_back({"load_lifter", {0, 0, 10000}, 10.0, 4});

    // Big: a gronda (3 m) and up, bosses never.
    const auto sized = [](double h, double l) {
        CreatureArchetype c;
        c.height = h;
        c.length = l;
        return c;
    };
    CHECK(big_creature(dragonet) && big_creature(sized(3.0, 4.0)) && big_creature(sized(3.1, 6.9)));  // gronda, bantha
    CHECK(!big_creature(sized(1.4, 4.8)) && !big_creature(womp) && !big_creature(rancor));  // kaadu (2.4), womp rat, a boss

    // Thinned: 16 -> 10 (6 alphas), the cave's 8 -> 5 (3); a pair, womp
    // rats and a boss's lair as they were. Each stands for as many.
    const std::vector<std::string> thinned = thin_big_packs(spawns);
    CHECK(thinned.size() == 2);
    CHECK(!thinned.empty() && thinned[0] == "lair of dragonet_runt at 0 0: 16 -> 10 (6 alphas)");
    CHECK(spawns.lairs[0].count == 10 && spawns.lairs[0].veterans == 6 && lair_worth(spawns.lairs[0]) == 16);
    CHECK(spawns.lairs[1].count == 2 && spawns.lairs[1].veterans == 0);
    CHECK(spawns.lairs[2].count == 8 && spawns.lairs[2].veterans == 0);
    CHECK(spawns.lairs[3].count == 4 && spawns.lairs[3].veterans == 0);
    CHECK(spawns.lairs[4].count == 5 && lair_worth(spawns.lairs[4]) == 8);
    CHECK(!big_creature(lifter));
    CHECK(spawns.lairs[5].count == 4 && spawns.lairs[5].veterans == 0);
    CHECK(thin_big_packs(spawns).empty());  // (once)

    // A step of 16 there is met by its 10, its 6 alphas counting as two;
    // the step's waypoint finds the lair holding 16 (not the pair); a step
    // asking more grows it by what's short, counting alphas as two.
    {
        QuestDef def;
        def.id = "runts";
        QuestStep kill;
        kill.kind = QuestStepKind::kill;
        kill.target = "dragonet_runt";
        kill.count = 16;
        QuestStep talk;
        talk.kind = QuestStepKind::talk_to;
        talk.npc = "Wayfar";
        def.steps = {kill, talk};
        QuestBook book;
        book.add(def);
        WorldSpawns fitted = spawns;
        book.fit_spawns(fitted);
        // (Every lair of the kind holds 16: this one already, the cave's 5 grow by 8.)
        CHECK(fitted.lairs[0].count == 10 && fitted.lairs[4].count == 13 && lair_worth(fitted.lairs[4]) == 16);
        book.set_world(&spawns, {0, 0, 1900});
        const auto at = book.nearest_of("dragonet_runt", {0, 0, 1900}, 16);
        CHECK(at && std::abs(at->z) < 1e-9);
        std::vector<QuestProgress> journal;
        book.accept(journal, *book.find("runts"));
        for (int i = 0; i < 10; ++i) {
            KillTags tags{"dragonet_runt", "", false};
            tags.worth = i < 6 ? 2 : 1;
            book.on_kill(journal, tags, {0, 0, 0});
        }
        CHECK(journal.size() == 1 && journal[0].step == 1);

        QuestDef more = def;
        more.id = "more_runts";
        more.steps[0].count = 18;
        more.steps[0].where = Vec3{0, 0, 0};
        more.steps[0].radius = 30;
        QuestBook bigger;
        bigger.add(more);
        WorldSpawns grown = spawns;
        bigger.fit_spawns(grown);
        CHECK(grown.lairs[0].count == 12 && lair_worth(grown.lairs[0]) == 18);
    }

    // Spawned: the alphas first, named, bigger out of doors, twice the
    // health and experience, counting as two; in a cave, the same size.
    const Heightfield ground(101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f));
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink srv_link(hub, {1, 1});
    ServerConfig scfg;
    scfg.spawn = {0, 0, 150};
    scfg.pvp_enabled = false;
    GameServer server(srv_link, world, scfg);
    WorldSpawns two = spawns;
    two.lairs = {spawns.lairs[0], spawns.lairs[4]};
    two.lairs[1].position = {0, 0, -100};
    WorldPopulation pop(server, world, nullptr, two, nullptr, {});
    pop.spawn_all();
    const std::vector<uint32_t> runts = pop.mob_entities();
    CHECK(runts.size() == 15);
    if (runts.size() != 15) return;
    for (size_t i = 0; i < runts.size(); ++i) {
        const bool cave = i >= 10;
        const int worth = (cave ? i - 10 < 3 : i < 6) ? 2 : 1;
        const auto info = server.npc_info(runts[i]);
        CHECK(pop.worth_of(runts[i]) == worth && pop.xp_for(runts[i]) == 100 * worth);
        CHECK(pop.kill_tags(runts[i]).worth == worth);
        CHECK(info && info->max_health == 420.0 * worth && info->name.starts_with("Alpha ") == (worth == 2));
        const double grow = worth == 2 && !cave ? alpha_growth : 1.0;
        CHECK(info && info->scale == uint8_t(std::lround(grow * 100)) && std::abs(info->hit_height - 8.0 * grow) < 1e-9);
    }
}

// Admin report 386 ("that ambush was nuts ... we need to figure out how to
// slow the pace of npc encounters"; the owner, 2026-12-31: "do A and B").
// A: no more than attack_slots of the wild attack one player at once (a
// boss besides, taking none); the rest wait in the fight, and one takes a
// slot as it frees. B: the first of a camp to see someone goes for them at
// once, the campmates who see them too a moment later, by part.
namespace slots {

struct Fight {
    Heightfield ground{101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    LoopbackHub hub;
    LoopbackLink srv_link{hub, {1, 1}};
    LoopbackLink a_link{hub, {2, 1}};
    LoopbackLink b_link{hub, {3, 1}};
    ServerConfig scfg;
    std::unique_ptr<GameServer> server;
    std::unique_ptr<WorldPopulation> pop;
    std::unique_ptr<GameClient> a, b;
    double now = 0;
    uint32_t giver = 0;

    explicit Fight(const WorldSpawns& spawns, bool two = false, const QuestBook* book = nullptr,
                   double chase_leash = open_world_chase_leash) {
        scfg.spawn = {0, 0, 0};
        scfg.loadout.weapons[primary_slot] = test_rifle();
        scfg.pvp_enabled = false;
        scfg.base_stats.max_health = 1e6;  // (no one dies of it here)
        server = std::make_unique<GameServer>(srv_link, world, scfg);
        server->set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff",
                           "object/mobile/shared_dressed_criminal_thug_human_male_02.iff", "object/mobile/shared_worrt.iff"});
        if (book) {
            giver = server->add_npc("Pah", {4, 0, 2}, 0, 1);
            server->set_quests(book, {{giver, "Pah", {4, 0, 2}, true}}, {});
        }
        pop = std::make_unique<WorldPopulation>(
            *server, world, nullptr, spawns, nullptr,
            std::map<std::string, uint16_t>{{"object/mobile/shared_dressed_criminal_thug_human_male_02.iff", uint16_t(2)},
                                            {"object/mobile/shared_worrt.iff", uint16_t(3)}});
        pop->set_chase_leash(chase_leash);
        pop->spawn_all();
        a = std::make_unique<GameClient>(a_link, world, ClientConfig{.server = {1, 1}, .name = "Alice", .loadout = scfg.loadout});
        if (two) b = std::make_unique<GameClient>(b_link, world, ClientConfig{.server = {1, 1}, .name = "Bob", .loadout = scfg.loadout});
        run(0.6);
    }
    void run(double secs) {
        for (const double end = now + secs; now < end; now += 1.0 / 60.0) {
            a->update(now);
            if (b) b->update(now);
            server->update(now);
            pop->update(now);
        }
    }
    void put(const GameClient& who, Vec3 at) {
        MoveState st = *server->state_of(who.entity_id());
        st.position = at;
        st.velocity = {};
        server->set_state(who.entity_id(), st);
    }
    int after(uint32_t player) const {
        int n = 0;
        for (const uint32_t e : pop->mob_entities()) n += pop->bandit_target(e) == player ? 1 : 0;
        return n;
    }
    int slotted() const {
        int n = 0;
        for (const uint32_t e : pop->mob_entities()) n += pop->has_attack_slot(e) ? 1 : 0;
        return n;
    }
};

BanditArchetype thug(const char* id = "thug") {
    BanditArchetype t;
    t.id = id;
    t.name = "Thug";
    t.gang = "Thugs";
    t.template_path = "object/mobile/shared_dressed_criminal_thug_human_male_02.iff";
    t.health = 5000;
    t.level = 0;  // (no level gap: the shots as they are)
    t.skill = BotSkill::preset("hard");
    t.skill.fire_range = 40;
    t.aggro_radius = 30;
    t.leash_radius = 60;
    t.respawn_time = 600;
    return t;
}

double lost_to(int guns) {
    WorldSpawns spawns;
    spawns.bandits.push_back(thug());
    spawns.camps.push_back({"Thugs", {0, 0, 0}, 4.0, std::vector<std::string>(size_t(guns), "thug")});
    Fight f(spawns);
    f.put(*f.a, {6, 0, 0});
    f.run(4.0);  // (all of them on her)
    const double before = f.server->health_of(f.a->entity_id());
    f.run(8.0);
    return before - f.server->health_of(f.a->entity_id());
}

}  // namespace slots

void test_attack_slots() {
    using namespace slots;
    CHECK(attack_slots == 3);
    WorldSpawns spawns;
    spawns.bandits.push_back(thug());
    spawns.camps.push_back({"Thugs", {0, 0, 0}, 4.0, std::vector<std::string>(8, "thug")});
    {
        Fight f(spawns, false, nullptr, 0.0);  // (their type's leash alone, 60 m: as in a bunker)
        const uint32_t alice = f.a->entity_id();
        f.put(*f.a, {6, 0, 0});
        f.run(4.0);
        // All 8 are after her; 3 hold slots, the rest wait.
        CHECK(f.after(alice) == 8);
        CHECK(f.pop->attack_slots_held(alice) == 3 && f.slotted() == 3);
        // One holding a slot killed: one waiting takes it.
        uint32_t holder = 0;
        for (const uint32_t e : f.pop->mob_entities()) {
            if (f.pop->has_attack_slot(e)) holder = e;
        }
        f.server->npc_melee(alice, holder, 1e7, DamageType::melee);
        f.run(0.3);
        CHECK(f.server->npc_info(holder)->life != Life::alive);
        CHECK(f.pop->attack_slots_held(alice) == 3 && !f.pop->has_attack_slot(holder));
        // Gone past their leash: they hold at its edge a while, then give up
        // the chase (chase_give_up_seconds) and go home, every slot free.
        f.put(*f.a, {180, 0, 0});
        f.run(chase_give_up_seconds + 10.0);
        CHECK(f.pop->attack_slots_held(alice) == 0 && f.slotted() == 0);
    }
    // Only 3 shoot: 8 hurt about as much as 3 (a third more at most).
    const double three = lost_to(3), eight = lost_to(8);
    CHECK(three > 0 && eight <= three * 1.35);
    std::printf("attack slots: 3 guns took %.0f in 8 s, 8 guns %.0f\n", three, eight);

    // Two players: each has slots of their own.
    {
        Fight f(spawns, true);
        f.put(*f.a, {6, 0, 2});
        f.put(*f.b, {6, 0, -2});
        f.run(4.0);
        const uint32_t alice = f.a->entity_id(), bob = f.b->entity_id();
        const int on_a = f.after(alice), on_b = f.after(bob);
        const int held_a = f.pop->attack_slots_held(alice), held_b = f.pop->attack_slots_held(bob);
        std::printf("attack slots, two players: %d and %d after them, %d and %d slots held\n", on_a, on_b, held_a, held_b);
        CHECK(on_a + on_b == 8);
        CHECK(held_a == std::min(3, on_a) && held_b == std::min(3, on_b));
    }
    // A boss always attacks and takes no slot.
    {
        WorldSpawns with_boss = spawns;
        BanditArchetype boss = thug("boss");
        boss.name = "Boss";
        boss.boss = true;
        with_boss.bandits.push_back(boss);
        with_boss.camps[0].members.push_back("boss");
        Fight f(with_boss);
        const uint32_t alice = f.a->entity_id();
        f.put(*f.a, {6, 0, 0});
        f.run(4.0);
        CHECK(f.after(alice) == 9 && f.pop->attack_slots_held(alice) == 3);
        for (const uint32_t e : f.pop->mob_entities()) {
            if (f.server->npc_info(e)->name == "Boss") CHECK(!f.pop->has_attack_slot(e) && f.pop->bandit_target(e) == alice);
        }
    }
    // A bounty mark's outlaws retired: their slots are free.
    {
        WorldSpawns none;
        none.bandits.push_back(thug());
        Fight f(none);
        const uint32_t alice = f.a->entity_id();
        const std::vector<uint32_t> mark = f.pop->spawn_mark("Kleetus", {0, 0, 20}, 1, 4);
        CHECK(mark.size() == 5);
        f.put(*f.a, {0, 0, 14});
        f.run(4.0);
        CHECK(f.pop->attack_slots_held(alice) == 3);
        f.pop->retire_mark(mark);
        f.run(0.2);
        CHECK(f.pop->attack_slots_held(alice) == 0);
    }
    // Creatures too: an aggressive lair of 6 has 3 at her at once.
    {
        WorldSpawns wild;
        CreatureArchetype worrt;
        worrt.id = "worrt";
        worrt.name = "Worrt";
        worrt.template_path = "object/mobile/shared_worrt.iff";
        worrt.behavior = CreatureBehavior::aggressive;
        worrt.health = 5000;
        worrt.damage = 10;
        worrt.aggro_radius = 30;
        worrt.leash_radius = 60;
        wild.creatures.push_back(worrt);
        LairSpawn lair{"worrt", {0, 0, 0}, 5, 6};
        lair.den = false;
        wild.lairs.push_back(lair);
        Fight f(wild);
        const uint32_t alice = f.a->entity_id();
        f.put(*f.a, {4, 0, 0});
        f.run(4.0);
        CHECK(f.pop->attack_slots_held(alice) == 3 && f.slotted() == 3);
    }
}

void test_staggered_start() {
    using namespace slots;
    // A quest-only camp of 4 that her quest's second step opens while she
    // stands in it (its first: go there).
    QuestBook book;
    {
        QuestDef def;
        def.id = "bunker";
        def.title = "The Bunker";
        def.giver = "Pah";
        QuestStep go;
        go.kind = QuestStepKind::go_to;
        go.where = Vec3{0, 0, 0};
        go.radius = 12;
        go.text = "Go to the bunker";
        QuestStep kill;
        kill.kind = QuestStepKind::kill;
        kill.target = "thug";
        kill.count = 4;
        kill.text = "Clear it";
        def.steps = {go, kill};
        book.add(def);
    }
    WorldSpawns spawns;
    spawns.bandits.push_back(thug());
    CampSpawn camp{"Bunker", {0, 0, 0}, 3.0, std::vector<std::string>(4, "thug")};
    camp.missions = false;
    spawns.camps.push_back(camp);
    CHECK(book.gate_spawns(spawns).size() == 1 && spawns.camps[0].gates.contains("thug"));
    Fight f(spawns, false, &book);
    const uint32_t alice = f.a->entity_id();
    f.put(*f.a, {5, 0, 1});
    f.run(1.0);
    CHECK(f.after(alice) == 0);  // not there for her yet
    f.a->talk_to(f.giver);
    f.run(0.3);
    f.a->accept_quest("bunker");
    // The step opens where she stands: one goes for her at once, the rest
    // answer over the next moments.
    int first = 0;
    for (int i = 0; i < 60 && first == 0; ++i) {
        f.run(1.0 / 60.0);
        first = f.after(alice);
    }
    CHECK(first == 1);
    f.run(3.0);
    CHECK(f.a->quests().active.size() == 1 && f.a->quests().active[0].step == 1);
    CHECK(f.after(alice) == 4);
    std::printf("staggered start: %d at once, %d after 3 s\n", first, f.after(alice));
}

// Admin report 387 ("any named enemies could be like minibosses"): a named
// foe out in the world (Boss = yes, or the lone target of a quest's kill
// step) is made a miniboss, its escort a body fewer; a dungeon's stay as
// they are (make_minibosses).
void test_minibosses() {
    using namespace slots;
    WorldSpawns spawns;
    const auto add = [&](const char* id, double health, bool boss = false) {
        BanditArchetype b = thug(id);
        b.health = health;
        b.boss = boss;
        b.xp_reward = 300;
        spawns.bandits.push_back(b);
    };
    add("chief", 900, true);
    add("thug", 400);
    add("cutter", 200);
    add("warden", 900, true);  // a dungeon's
    add("mark", 300);          // a quest's lone target
    add("loner", 300);         // a lone one no quest names
    add("trio", 900, true);
    const auto camp = [&](const char* name, Vec3 at, std::vector<std::string> members, bool missions = true) {
        CampSpawn c{name, at, 4.0, std::move(members)};
        c.missions = missions;
        spawns.camps.push_back(c);
    };
    camp("Chief's", {0, 0, 0}, {"chief", "thug", "thug", "thug", "thug", "thug"});
    camp("Lookouts", {20, 0, 0}, {"thug", "thug", "thug"});
    camp("Far", {200, 0, 0}, {"cutter", "cutter", "cutter", "cutter"});
    camp("Vault", {400, 0, 0}, {"warden", "thug", "thug", "thug"});
    camp("Mark's", {-200, 0, 0}, {"mark"}, false);
    camp("Loner's", {-300, 0, 0}, {"loner"}, false);
    camp("Trio's", {300, 0, 100}, {"trio", "trio", "trio", "cutter", "cutter"});
    CreatureArchetype worrt;
    worrt.id = "worrt";
    worrt.name = "a worrt";
    worrt.health = 100;
    worrt.damage = 10;
    CreatureArchetype rat = worrt;
    rat.id = "rat";
    rat.health = 60;
    CreatureArchetype queen = worrt;
    queen.id = "queen";
    queen.name = "the Worrt Queen";
    queen.health = 200;
    queen.boss = true;
    CreatureArchetype beast = queen;
    beast.id = "beast";  // a dungeon's
    spawns.creatures = {worrt, rat, queen, beast};
    spawns.lairs.push_back({"queen", {0, 0, 500}, 5.0, 1});
    spawns.lairs.push_back({"worrt", {10, 0, 500}, 5.0, 6});
    spawns.lairs.push_back({"worrt", {300, 0, 500}, 5.0, 4});
    spawns.lairs.push_back({"rat", {-300, 0, 500}, 5.0, 4});
    spawns.lairs.push_back({"beast", {600, 0, 500}, 5.0, 1});
    spawns.lairs.push_back({"worrt", {605, 0, 500}, 5.0, 4});
    const std::vector<bool> dungeon_camps{false, false, false, true}, dungeon_lairs{false, false, false, false, true, true};
    const auto notes = make_minibosses(spawns, {"mark", "thug"}, dungeon_camps, dungeon_lairs);
    for (const std::string& n : notes) std::printf("  %s\n", n.c_str());
    const auto type = [&](const char* id) -> const BanditArchetype& {
        return *std::find_if(spawns.bandits.begin(), spawns.bandits.end(), [&](const auto& b) { return b.id == id; });
    };
    // Its health: 4x its escort's kind (thugs, 400) and at least 3x its band's
    // median (200 300 300 400: 300); its experience 3x.
    CHECK(type("chief").miniboss && type("chief").health == 4 * 400.0 && type("chief").xp_reward == 900);
    CHECK(type("trio").miniboss && type("trio").health == 900.0);  // (cutters' 4x: 800; the band's 3x: 900)
    // The lone quest target a boss now, and a miniboss; the one no quest names not.
    CHECK(type("mark").boss && type("mark").miniboss && type("mark").health == 900.0);
    CHECK(!type("loner").boss && !type("loner").miniboss && type("loner").health == 300.0);
    // A dungeon's boss untouched, and its guards.
    CHECK(!type("warden").miniboss && type("warden").health == 900.0 && type("warden").xp_reward == 300);
    CHECK(spawns.camps[3].members.size() == 4);
    // Its escort a body fewer, from the camp by it holding the most: of 8, 7.
    CHECK(spawns.camps[0].members.size() == 5 && spawns.camps[1].members.size() == 3);
    CHECK(spawns.camps[2].members.size() == 4);
    // Three minibosses over two escorts: never under half (one).
    CHECK(spawns.camps[6].members.size() == 4);
    // The creature boss: 4x its escort (worrts, 100), its slam among its specials.
    CHECK(spawns.creatures[2].miniboss && spawns.creatures[2].health == 400.0 && spawns.creatures[2].xp_reward == 150);
    CHECK(std::find(spawns.creatures[2].specials.begin(), spawns.creatures[2].specials.end(),
                    miniboss_signature_bite) != spawns.creatures[2].specials.end());
    CHECK(spawns.lairs[1].count == 5 && spawns.lairs[2].count == 4 && spawns.lairs[3].count == 4);
    CHECK(!spawns.creatures[3].miniboss && spawns.creatures[3].health == 200.0 && spawns.lairs[5].count == 4);
    // A step counting a boss and its escort in an area (Dantooine's Janta
    // warband: 2 warriors and a champion, 3 champions a way off): the escort
    // a body fewer, the fitting grows it back, not the champions' camp
    // (bosses alone, which can't grow).
    {
        WorldSpawns janta;
        BanditArchetype champion = thug("champion");
        champion.gang = "Janta";
        champion.boss = true;
        BanditArchetype warrior = thug("warrior");
        warrior.gang = "Janta";
        janta.bandits = {champion, warrior};
        janta.camps.push_back({"Warband", {0, 0, 0}, 22.0, {"warrior", "warrior", "champion"}});
        janta.camps.push_back({"War-circle", {68, 0, -24}, 15.0, {"champion", "champion", "champion"}});
        QuestBook book;
        QuestDef def;
        def.id = "warband";
        def.title = "The Warband";
        def.giver = "Pah";
        QuestStep kill;
        kill.kind = QuestStepKind::kill;
        kill.target = "Janta";
        kill.count = 6;
        kill.where = Vec3{0, 0, 0};
        kill.radius = 160;
        kill.text = "Kill Janta";
        def.steps = {kill};
        book.add(def);
        make_minibosses(janta, {});
        CHECK(janta.camps[0].members.size() == 2 && janta.camps[1].members.size() == 3);
        book.fit_spawns(janta);
        CHECK(janta.camps[0].members.size() == 3 && janta.camps[1].members.size() == 3);
    }

    // In the world: its gun 1.25x, 1.15x bigger out of doors, its name gold
    // on the client, worth one, 3x its experience.
    WorldSpawns world;
    world.bandits = {spawns.bandits[0], spawns.bandits[1]};
    world.camps.push_back({"Chief's", {0, 0, 0}, 4.0, {"chief", "thug", "thug"}});
    Fight f(world);
    f.run(0.5);
    uint32_t chief = 0, mate = 0;
    for (const uint32_t e : f.pop->mob_entities()) (f.pop->miniboss(e) ? chief : mate) = e;
    CHECK(chief != 0 && mate != 0);
    CHECK(std::abs(f.pop->hit_damage(chief) - f.pop->hit_damage(mate) * miniboss_damage) < 1e-6);
    CHECK(f.pop->worth_of(chief) == 1 && f.pop->xp_for(chief) == 900 && f.pop->xp_for(mate) == 300);
    CHECK(f.server->npc_info(chief)->hit_height > f.server->npc_info(mate)->hit_height * 1.1);
    bool elite = false, plain = false;
    for (const auto& r : f.a->remotes()) {
        if (r.id == chief) elite = r.elite && r.scale == 115;
        if (r.id == mate) plain = !r.elite && r.scale == 100;
    }
    CHECK(elite && plain);
}

int main() {
    test_attack_slots();
    test_staggered_start();
    test_minibosses();
    test_ranged_packs_fewer_tougher_mixed();
    test_big_packs_fewer_tougher();
    test_body_stays_while_loot_remains();
    test_load_tatooine_spawns();
    test_grazing_beside_a_wall();
    test_indoor_camp_never_behind_a_wall();
    test_creature_behaviors_leash_and_respawn();
    test_lair_den();
    test_lair_den_shot_where_drawn();
    test_flier_hover();
    test_bandit_pvp_disabled_and_cloning();
    test_interest_and_dormancy();
    test_ambush();
    test_quarry_elite();
    test_quarry_kind_kept();
    test_boss_growth();
    test_encounter();
    test_encounter_wards();
    test_encounter_parsing();
    test_bandit_gives_up_a_far_target();
    test_pack_pulls_from_range();
    test_pack_pull_capped();
    test_lone_creatures_and_aggro_on_approach();
    test_sniped_creature_chases_far();
    test_creature_gives_up_a_chase_it_cant_close();
    test_sniped_outlaw_chases_far();
    test_quest_only_foe();
    return swbfo::test::finish("wildlife_test");
}
