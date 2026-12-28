// Protocol encoding, and a server with two predicting clients over a
// simulated lossy, laggy network.

#include <chrono>
#include <cstdio>
#include <format>
#include <cmath>
#include <numbers>
#include <optional>
#include <thread>

#include "swbfo/core/client.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/bytes.h"
#include "swbfo/core/net/pack.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/net/udp.h"
#include "swbfo/core/server.h"
#include "test.h"

using namespace swbfo::core;
using namespace swbfo::core::net;
using swbfo::test::near;

namespace {

void test_protocol() {
    Snapshot snapshot;
    snapshot.server_tick = 1234;
    snapshot.last_input = 99;
    snapshot.entities.push_back({7, {{1.5, -2.25, 3e6}, {4, 0, -5}, 0.75f, false}});
    snapshot.entities.back().species = uint8_t(Species::wookiee);
    snapshot.entities.back().gender = 1;
    snapshot.entities.back().name = "Chewtest";
    snapshot.entities.back().appearance = std::string(320, 'a');
    snapshot.entities.back().combo = "imp_hero_darthvader";
    snapshot.entities.back().saber = "darkred";
    snapshot.entities.back().state.force = 62.5;  // a Force user's pool (docs/JEDI.md, J4)
    // A bolt a lightsaber sent back (still drawn as its shooter's), and the event saying so.
    snapshot.bolts.push_back({41, 7, 1, Projectile::bolt, {1, 2, 3}, {0, 0, -80}, true});
    snapshot.bolts.back().muzzle = 45;  // its gun's fire point (bug report 265), beside `deflected`
    snapshot.events.push_back({CombatEvent::deflected, 7, 9, 0});
    // A Battlefront II melee combo in flight: its state, clock, held buttons and a buffered press.
    snapshot.entities.back().state.combat.combo = 2;
    snapshot.entities.back().state.combat.combo_time = 0.25f;
    snapshot.entities.back().state.combat.combo_held = 0x1;
    snapshot.entities.back().state.combat.combo_buffered = 0x4;
    snapshot.entities.back().state.combat.combo_pressed[2] = 0.125f;
    // A vehicle's weapon not in hand, with its own refire left.
    snapshot.entities.back().state.combat.weapons[1].cooldown = 1.25f;
    // Its shots counted (which fire point the next leaves), beside its flags.
    snapshot.entities.back().state.combat.weapons[1].shots = 59;
    snapshot.entities.back().state.combat.weapons[1].overheated = true;
    // An ammo saving's credit toward the next free charge (its own state, in full).
    snapshot.entities.back().state.combat.ammo_credit = 700;
    snapshot.entities.push_back({8, {}});
    snapshot.entities.back().full_state = false;
    snapshot.entities.back().state.combat.combo = 1;
    snapshot.entities.back().state.combat.combo_time = 0.5f;
    snapshot.impacts.push_back({7, 0, {10, 2, -5}, {0, 0, 1}, false});
    snapshot.pickups.push_back({42, PickupKind::dual, {-12.5, 3.0, 8.25}, 24.5f});
    MatchState match;
    match.phase = Phase::live;
    match.tickets = {120, 115};
    match.posts.push_back({0, 0, 1.0f, false});
    match.powerup_health = {600.0f, 180.0f, 0.0f};
    snapshot.match = match;
    const Message decoded = decode(encode(snapshot));
    const auto* s = std::get_if<Snapshot>(&decoded);
    CHECK(s != nullptr && s->server_tick == 1234 && s->last_input == 99 && s->entities.size() == 2);
    CHECK(s != nullptr && s->entities[0].id == 7 && s->entities[0].state == snapshot.entities[0].state);
    CHECK(s != nullptr && s->entities[0].species == uint8_t(Species::wookiee) && s->entities[0].gender == 1 &&
          s->entities[0].name == "Chewtest" && s->entities[0].appearance.size() == 320 &&
          s->entities[0].combo == "imp_hero_darthvader" && s->entities[0].saber == "darkred");
    CHECK(s != nullptr && s->entities[1].state.combat.combo == 1 && s->entities[1].state.combat.combo_time == 0.5f);
    CHECK(s != nullptr && s->impacts.size() == 1 && s->impacts[0] == snapshot.impacts[0]);
    CHECK(s != nullptr && s->bolts.size() == 1 && s->bolts[0].deflected && s->bolts[0].owner == 7 &&
          s->bolts[0].velocity.z == -80);
    CHECK(s != nullptr && s->bolts.size() == 1 && s->bolts[0].muzzle == 45);
    CHECK(s != nullptr && s->entities[0].state.combat.weapons[1].shots == 59 &&
          s->entities[0].state.combat.weapons[1].overheated);
    CHECK(s != nullptr && !s->events.empty() && s->events.back().kind == CombatEvent::deflected &&
          s->events.back().victim == 9);
    CHECK(s != nullptr && s->pickups.size() == 1 && s->pickups[0] == snapshot.pickups[0]);
    CHECK(s != nullptr && s->match && s->match->powerup_health == match.powerup_health);

    InputBatch batch;
    for (uint32_t i = 1; i <= 20; ++i) {
        batch.inputs.push_back({i, int8_t(i), -5, 0.5f, MoveInput::jump});
    }
    const Message inputs = decode(encode(batch));
    const auto* b = std::get_if<InputBatch>(&inputs);
    // Only the newest max_batched_inputs travel.
    CHECK(b != nullptr && b->inputs.size() == max_batched_inputs && b->inputs.front().sequence == 5 &&
          b->inputs.back() == batch.inputs.back());

    const Message hello = decode(encode(Hello{"trooper"}));
    CHECK(std::get_if<Hello>(&hello) != nullptr && std::get<Hello>(hello).name == "trooper");
    const Message welcome = decode(encode(Welcome{3, 30, 77, 0, {}, {"Rebellion", "Empire", "Republic", "Separatists"}, {},
                                                  {{"Imperial Quartermaster", "empire", {1, 2, 3}, 4.0}}}));
    CHECK(std::get<Welcome>(welcome).entity_id == 3 && std::get<Welcome>(welcome).server_tick == 77 &&
          std::get<Welcome>(welcome).factions.size() == 4 &&
          std::get<Welcome>(welcome).quartermasters.size() == 1);
    CHECK(std::holds_alternative<Goodbye>(decode(encode(Goodbye{}))));

    // Stage 4 messages round-trip
    const Message qreq = decode(encode(QueueRequest{1}));
    CHECK(std::get<QueueRequest>(qreq).team == 1 && std::get<QueueRequest>(qreq).battlefield.empty());
    // An admin's pick of battlefield, and the hub's list an admin picks from.
    const Message pick = decode(encode(QueueRequest{2, 0, "kashyyyk_cw"}));
    CHECK(std::get<QueueRequest>(pick).battlefield == "kashyyyk_cw");
    Welcome admin_welcome;
    admin_welcome.battles = {{"kashyyyk_cw", "Kashyyyk", 1, false, {0, 2, 3, 4}}, {"space_yavin", "Yavin", 0, true, {1}}};
    const Message admin_back = decode(encode(admin_welcome));
    CHECK(std::get<Welcome>(admin_back).battles == admin_welcome.battles);

    InventorySync isync;
    isync.revision = 4;
    isync.items.push_back({10, 1, "wp_rifle_e11", ItemGrade::exceptional, "", "{}", 1});
    isync.reputation["rebellion"] = 3500;
    isync.reputation["empire"] = -1750;
    CharacterLoadout cl;
    cl.slot_index = 1;
    cl.name = "Heavy";
    cl.primary_id = 10;
    cl.gear_ids["deflector_shield"] = 11;
    cl.appearance_ids["leggings"] = 12;
    cl.appearance_hidden = {"helmet", "leggings"};  // hidden override slots (bug report 318, protocol 165)
    isync.loadouts.push_back(cl);
    Loadout rl;
    rl.name = "Heavy";
    rl.gear.push_back({"psg_mark1", "deflector_shield", {{Stat::mitigation_laser, 0.08, 1.0}}});
    rl.gear.push_back({"perks", "", {{Stat::run_speed, 0.0, 1.0 / 3.0}}});
    WeaponDef rifle;
    rifle.name = "E-11";
    rifle.shot_delay = 0.1 * 0.93;  // not a float: the client predicts with exactly the server's values
    rifle.spread_recover_rate = 7.0 / 3.0;
    rifle.heat_per_shot = 0.07 * 1.15;
    rifle.modifiers = {{Stat::sprint_factor, 0.0, 0.85 * 1.1}};
    rifle.salvo_count = 3;  // Battlefront II's: bursts, charging, cones, gadgets
    rifle.salvo_delay = 0.1;
    rifle.max_pressed_time = 1.25;
    rifle.cone_length = 25;
    rifle.max_targets = 3;
    rifle.ai_people = false;  // Battlefront's AITargetPerson, for bots
    rifle.combo = "all_hero_luke_jedi";
    rifle.saber_color = "violet";
    rl.weapons[0] = rifle;
    rl.weapons[secondary_slot] = gadget_weapon("drone");
    rl.unified_standard_ammo = 1234;  // its pools (bug report 189, protocol 145)
    rl.unified_heavy_ammo = -1;
    isync.resolved_loadouts.push_back(rl);
    // The gambling games' last spins and lifetime records (bug report 196, protocol 146).
    isync.slot_spin = {7, {6, 6, 5}, 25, 250, 312, 4250, 3380};
    isync.roulette_spin = {3, 17, "n17", 10, 360, 41, 900, 720};
    // The rescue beacon's starport, and the one they stand in (admin report 275, protocol 160).
    isync.beacon_planet = "Naboo";
    isync.beacon_starport = "Theed Spaceport";
    isync.beacon_here = "Keren Starport";
    const Message decoded_sync = decode(encode(isync));
    const auto* ds = std::get_if<InventorySync>(&decoded_sync);
    CHECK(ds != nullptr && ds->revision == 4 && ds->items.size() == 1 && ds->items[0] == isync.items[0] &&
          ds->loadouts.size() == 1 && ds->loadouts[0] == cl &&
          ds->resolved_loadouts.size() == 1 && ds->resolved_loadouts[0].name == "Heavy");
    CHECK(ds != nullptr && ds->loadouts.size() == 1 &&
          ds->loadouts[0].appearance_hidden == (std::set<std::string>{"helmet", "leggings"}));
    CHECK(ds != nullptr && ds->slot_spin == isync.slot_spin && ds->roulette_spin == isync.roulette_spin);
    CHECK(ds != nullptr && ds->beacon_planet == "Naboo" && ds->beacon_starport == "Theed Spaceport" &&
          ds->beacon_here == "Keren Starport");
    if (ds != nullptr && ds->resolved_loadouts.size() == 1) {
        const Loadout& got = ds->resolved_loadouts[0];
        CHECK(got.unified_standard_ammo == 1234 && got.unified_heavy_ammo == -1);
        CHECK(got.gear.size() == 2 && got.gear[0].modifiers[0].add == 0.08 &&
              got.gear[1].modifiers[0].multiply == 1.0 / 3.0);
        CHECK(got.weapons[0].has_value() && got.weapons[0]->shot_delay == rifle.shot_delay &&
              got.weapons[0]->spread_recover_rate == rifle.spread_recover_rate &&
              got.weapons[0]->heat_per_shot == rifle.heat_per_shot &&
              got.weapons[0]->modifiers.size() == 1 && got.weapons[0]->modifiers[0].multiply == 0.85 * 1.1);
        CHECK(got.weapons[0]->salvo_count == 3 && got.weapons[0]->salvo_delay == 0.1 &&
              got.weapons[0]->max_pressed_time == 1.25 && got.weapons[0]->cone_length == 25 &&
              got.weapons[0]->max_targets == 3 && !got.weapons[0]->ai_people &&
              got.weapons[0]->combo == "all_hero_luke_jedi" && got.weapons[0]->saber_color == "violet");
        const auto& drone = got.weapons[secondary_slot];
        CHECK(drone.has_value() && drone->drone && drone->trigger_single && drone->deploy_health == 100 &&
              drone->projectile == Projectile::grenade);
    }

    CHECK(std::get<InventoryAck>(decode(encode(InventoryAck{4}))).revision == 4);
    CHECK(std::get<SwitchLoadoutRequest>(decode(encode(SwitchLoadoutRequest{2}))).slot == 2);
    CHECK(std::get<ShopBuyRequest>(decode(encode(ShopBuyRequest{"wp_rifle_t21", true}))).def_id == "wp_rifle_t21");
    CHECK(std::get<DestroyItemRequest>(decode(encode(DestroyItemRequest{99}))).item_id == 99);
    const auto ltr = std::get<LootTakeRequest>(decode(encode(LootTakeRequest{42, 1})));
    CHECK(ltr.corpse_entity == 42 && ltr.slot == 1);
    const auto vsr = std::get<VendorSellRequest>(decode(encode(VendorSellRequest{0, true})));
    CHECK(vsr.item_id == 0 && vsr.sell_all_junk);
    CHECK(std::get<UseItemRequest>(decode(encode(UseItemRequest{77}))).item_id == 77);
    const Message slr = decode(encode(SaveLoadoutRequest{cl}));
    CHECK(std::get<SaveLoadoutRequest>(slr).loadout == cl);

    Welcome w2;
    w2.entity_id = 1;
    w2.vendors.push_back({"Junk Dealer", "junk_dealer", {10, 0, 20}, 4});
    const auto dw2 = std::get<Welcome>(decode(encode(w2)));
    CHECK(dw2.vendors == w2.vendors);

    // Past 255 looks (a planet's own, then every companion's): the table and
    // an entity's look both carry them.
    Welcome w3;
    for (int i = 0; i < 400; ++i) w3.looks.push_back(std::format("object/mobile/shared_look_{}.iff", i));
    const auto dw3 = std::get<Welcome>(decode(encode(w3)));
    CHECK(dw3.looks == w3.looks);
    Snapshot ls;
    for (const uint16_t look : {uint16_t(0), uint16_t(254), uint16_t(255), uint16_t(400)}) {
        EntityState e;
        e.id = 100 + look;
        e.look = look;
        e.pose = 1;
        ls.entities.push_back(e);
    }
    const auto dls = std::get<Snapshot>(decode(encode(ls)));
    CHECK(dls.entities.size() == 4);
    for (size_t i = 0; i < dls.entities.size() && i < ls.entities.size(); ++i) {
        CHECK(dls.entities[i].look == ls.entities[i].look && dls.entities[i].pose == 1);
    }

    Snapshot cs;
    cs.server_tick = 5;
    cs.corpses.push_back({12, "Lesser Womp Rat", {1, 0, 2}, {{0, "junk_womp_rat_hide"}, {1, "wp_rifle_e11", ItemGrade::fine, 3}}});
    const auto dcs = std::get<Snapshot>(decode(encode(cs)));
    CHECK(dcs.corpses == cs.corpses);

    // Malformed packets are rejected.
    const auto expect_error = [](std::vector<uint8_t> packet) {
        try {
            decode(packet);
            return false;
        } catch (const PacketError&) {
            return true;
        }
    };
    std::vector<uint8_t> packet = encode(snapshot);
    const std::vector<uint8_t> truncated(packet.begin(), packet.end() - 1);
    CHECK(expect_error(truncated));
    packet.push_back(0);
    CHECK(expect_error(packet));  // trailing bytes
    packet = encode(Goodbye{});
    packet[2] = uint8_t(protocol_version + 1);
    CHECK(expect_error(packet));  // another version
    const std::vector<uint8_t> garbage{1, 2, 3};
    CHECK(expect_error(garbage));

    CHECK(parse_endpoint("127.0.0.1:7777") == (Endpoint{0x7F000001, 7777}));
    CHECK(parse_endpoint("localhost:80") == (Endpoint{0x7F000001, 80}));
    CHECK(!parse_endpoint("127.0.0:7777") && !parse_endpoint("1.2.3.4") && !parse_endpoint("1.2.3.4:0") &&
          !parse_endpoint("1.2.3.400:5") && !parse_endpoint("1.2.3.4:5x"));
    CHECK((Endpoint{0x7F000001, 7777}.to_string() == "127.0.0.1:7777"));
}

Heightfield rolling_ground() {
    std::vector<float> heights;
    for (int row = 0; row < 201; ++row) {
        for (int column = 0; column < 201; ++column) {
            heights.push_back(float(4 * std::sin(column * 0.07) + 3 * std::cos(row * 0.05)));
        }
    }
    return Heightfield(201, 1.0, -100, -100, std::move(heights));  // game x and z: -100..100
}

double horizontal_distance(Vec3 a, Vec3 b) {
    return std::hypot(a.x - b.x, a.z - b.z);
}

// A server and two clients on one in-memory network. Client A has 50 ms of
// latency each way plus jitter and 5% loss; client B 80 ms and 10% loss.
struct Session {
    double now = 0;
    Heightfield ground = rolling_ground();
    World world{ground};
    LoopbackHub hub;
    Endpoint server_at{1, 1}, a_at{2, 1}, b_at{3, 1};
    LoopbackLink server_link{hub, server_at};
    LoopbackLink a_raw{hub, a_at};
    LoopbackLink b_raw{hub, b_at};
    ImpairedLink a_link{a_raw, {.latency = 0.05, .jitter = 0.01, .loss = 0.05, .seed = 11}, [this] { return now; }};
    ImpairedLink b_link{b_raw, {.latency = 0.08, .jitter = 0.0, .loss = 0.10, .seed = 22}, [this] { return now; }};
    GameServer server{server_link, world, ServerConfig{}};
    GameClient a{a_link, world, ClientConfig{.server = server_at, .name = "a"}};
    GameClient b{b_link, world, ClientConfig{.server = server_at, .name = "b"}};

    // Advances everyone in 120 Hz frames.
    template <typename Steer>
    void run(double seconds, Steer steer) {
        for (const double end = now + seconds; now < end; now += 1.0 / 120) {
            steer();
            server.update(now);
            a.update(now);
            b.update(now);
        }
    }
};

std::optional<GameClient::Remote> find_remote(const std::vector<GameClient::Remote>& remotes, uint32_t id) {
    for (const auto& remote : remotes) {
        if (remote.id == id) {
            return remote;
        }
    }
    return std::nullopt;
}

void test_session() {
    Session s;
    s.run(1.0, [] {});
    CHECK(s.a.status() == GameClient::Status::connected && s.b.status() == GameClient::Status::connected);
    CHECK(s.a.spawned() && s.b.spawned() && s.server.client_count() == 2);
    CHECK(s.a.entity_id() != s.b.entity_id());

    // A runs a wide circle, sprinting and jumping now and then. B chases what
    // it sees of A.
    double worst_view_error = 0;
    int frame = 0;
    s.run(8.0, [&] {
        ++frame;
        s.a.set_input({.forward = 1, .right = 0.3, .yaw = s.now * 0.6, .sprint = frame % 400 < 200,
                       .jump = frame % 150 == 0});
        if (const auto seen = find_remote(s.b.remotes(), s.a.entity_id())) {
            const Vec3 to = seen->state.position - s.b.predicted().position;
            s.b.set_input({.forward = 1, .yaw = std::atan2(-to.x, -to.z)});
            // B sees A in the past: about the interpolation delay plus
            // latency behind, at up to sprint speed.
            const MoveState* truth = s.server.state_of(s.a.entity_id());
            worst_view_error = std::max(worst_view_error, horizontal_distance(seen->state.position, truth->position));
        }
    });
    CHECK(s.a.stats().ticks > 230 && s.b.stats().ticks > 230);
    // Prediction is exact: the server ran the same inputs through the same code.
    CHECK(s.a.stats().corrections == 0 && s.b.stats().corrections == 0);
    CHECK(worst_view_error > 0.1 && worst_view_error < 4.0);
    // Round trips: twice the one-way latency, plus up to a tick of server queuing.
    CHECK(s.a.stats().rtt > 0.09 && s.a.stats().rtt < 0.2);
    CHECK(s.b.stats().rtt > 0.15 && s.b.stats().rtt < 0.26);

    // Everyone stops; once things settle, all views agree exactly.
    s.run(1.5, [&] {
        s.a.set_input({});
        s.b.set_input({});
    });
    const MoveState* a_server = s.server.state_of(s.a.entity_id());
    const MoveState* b_server = s.server.state_of(s.b.entity_id());
    CHECK(a_server && b_server && s.a.predicted().position == a_server->position);
    CHECK(s.b.predicted().position == b_server->position);
    const auto a_seen_by_b = find_remote(s.b.remotes(), s.a.entity_id());
    const auto b_seen_by_a = find_remote(s.a.remotes(), s.b.entity_id());
    // (Others' positions come as floats: within a millimeter even at a planet's edge.)
    CHECK(a_seen_by_b && near(horizontal_distance(a_seen_by_b->state.position, a_server->position), 0, 1e-3));
    CHECK(b_seen_by_a && near(horizontal_distance(b_seen_by_a->state.position, b_server->position), 0, 1e-3));
    CHECK(a_seen_by_b->max_health > 0 && a_seen_by_b->actor_kind == 0);
    // B went after A, which circled at up to sprint speed.
    CHECK(horizontal_distance(b_server->position, {3, 0, 0}) > 5);
    CHECK(horizontal_distance(a_server->position, b_server->position) < 30);

    // The server moves A (a teleport): A's client is corrected and follows.
    MoveState teleported = *a_server;
    teleported.position = {50, s.ground.height_at(50, 50), 50};
    s.server.set_state(s.a.entity_id(), teleported);
    s.run(0.5, [] {});
    CHECK(s.a.stats().corrections >= 1 && s.a.stats().max_correction > 10);
    CHECK(s.a.predicted().position == teleported.position);
    // The visible jump is eased in, not instant...
    CHECK(horizontal_distance(s.a.presented().position, teleported.position) > 0.01);
    s.run(1.0, [] {});
    // ...and fades out.
    CHECK(horizontal_distance(s.a.presented().position, teleported.position) < 0.01);

    // B leaves cleanly: the server drops it at once and A stops seeing it.
    s.b.disconnect();
    s.run(0.5, [] {});
    CHECK(s.server.client_count() == 1 && !find_remote(s.a.remotes(), s.b.entity_id()));

    // A goes silent: the server times it out.
    for (const double end = s.now + 6; s.now < end; s.now += 1.0 / 120) {
        s.server.update(s.now);
    }
    CHECK(s.server.client_count() == 0);
    // The server goes silent: A gets the last delayed snapshots, then times
    // out (ClientConfig::timeout, 15 s).
    for (const double end = s.now + 16; s.now < end; s.now += 1.0 / 120) {
        s.a.update(s.now);
    }
    CHECK(s.a.status() == GameClient::Status::timed_out);
}

void test_lost_welcome() {
    // Every packet to the client is lost at first, so its Hellos repeat. The
    // server answers each with a Welcome and spawns the player only once.
    double now = 0;
    std::vector<float> flat(4, 0.0f);
    const Heightfield ground(2, 10.0, 0, 0, flat);
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink server_link(hub, {1, 1});
    LoopbackLink client_link(hub, {2, 1});
    GameServer server(server_link, world, ServerConfig{});
    GameClient client(client_link, world, ClientConfig{.server = {1, 1}});
    for (; now < 1; now += 0.01) {
        client.update(now);
        server.update(now);
        while (hub.take({2, 1})) {
        }
    }
    CHECK(client.status() == GameClient::Status::connecting && server.client_count() == 1);
    for (; now < 1.5; now += 0.01) {
        client.update(now);
        server.update(now);
    }
    CHECK(client.status() == GameClient::Status::connected && client.spawned() && server.client_count() == 1);
}

// Bug report 332 (the owner, 2026-12-28: "got kicked back to main menu at
// the end of city battle"): the live server's loop held up 8.6 s in one
// pass. A server not updated a while wasn't listening then: back, it
// doesn't drop its clients for that time, even those whose packets of it
// never came (lost: here, the client held up with it). And a client
// listening all through a server held up 8.6 s doesn't give up on it
// (ClientConfig::timeout, 15 s; 5 until then).
void test_held_up_server() {
    double now = 0;
    std::vector<float> flat(4, 0.0f);
    const Heightfield ground(2, 10.0, 0, 0, flat);
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink server_link(hub, {1, 1});
    LoopbackLink client_link(hub, {2, 1});
    GameServer server(server_link, world, ServerConfig{});
    GameClient client(client_link, world, ClientConfig{.server = {1, 1}});
    for (; now < 1; now += 0.01) {
        client.update(now);
        server.update(now);
    }
    CHECK(client.status() == GameClient::Status::connected && server.client_count() == 1);
    // Both held up 8.6 s (one process), the server back first: still there.
    now += 8.6;
    server.update(now);
    CHECK(server.client_count() == 1);
    for (const double end = now + 1; now < end; now += 0.01) {
        client.update(now);
        server.update(now);
    }
    CHECK(client.status() == GameClient::Status::connected && server.client_count() == 1);
    // The server alone held up 8.6 s, the client listening on: it waits, and
    // the server, back, hears it (what it sent meanwhile waiting for it).
    const double stalled = now;
    for (; now < stalled + 8.6; now += 0.01) {
        client.update(now);
    }
    CHECK(client.status() == GameClient::Status::connected);
    for (const double end = now + 1; now < end; now += 0.01) {
        server.update(now);
        client.update(now);
    }
    CHECK(client.status() == GameClient::Status::connected && server.client_count() == 1);
    // A client gone is still dropped, client_timeout s of listening on.
    for (const double end = now + 4.5; now < end; now += 0.01) {
        server.update(now);
    }
    CHECK(server.client_count() == 1);
    for (const double end = now + 1; now < end; now += 0.01) {
        server.update(now);
    }
    CHECK(server.client_count() == 0);
}

void test_held_up_client() {
    // A client not updated a while (its thread held up: a world loading)
    // doesn't count that time as the server's silence. stage13_planets_test
    // gave up as it arrived: its thread held up 5.5 s while the server stood
    // in one pass for 7.8 s, so nothing had come when it was back, and it
    // timed out at once.
    double now = 0;
    std::vector<float> flat(4, 0.0f);
    const Heightfield ground(2, 10.0, 0, 0, flat);
    const World world(ground);
    LoopbackHub hub;
    LoopbackLink server_link(hub, {1, 1});
    LoopbackLink client_link(hub, {2, 1});
    GameServer server(server_link, world, ServerConfig{});
    GameClient client(client_link, world, ClientConfig{.server = {1, 1}});
    for (; now < 1; now += 0.01) {
        client.update(now);
        server.update(now);
    }
    CHECK(client.status() == GameClient::Status::connected && client.spawned());
    // Held up 5.5 s, the server standing still 7 s from the same moment: back,
    // it listens on (1.5 s of silence counted, and 0.5 of the gap) and hears
    // the server once it's going again.
    const double stalled = now;
    now += 5.5;
    for (; now < stalled + 7; now += 0.01) {
        client.update(now);
        CHECK(client.status() == GameClient::Status::connected);
    }
    for (; now < stalled + 8; now += 0.01) {
        client.update(now);
        server.update(now);
    }
    CHECK(client.status() == GameClient::Status::connected && server.client_count() == 1);
    // A server gone while the client was held up still times out, after
    // ClientConfig::timeout s of listening once it's back.
    now += 40;
    const double back = now;
    for (; now < back + 14; now += 0.01) {
        client.update(now);
    }
    CHECK(client.status() == GameClient::Status::connected);
    for (; now < back + 15; now += 0.01) {
        client.update(now);
    }
    CHECK(client.status() == GameClient::Status::timed_out);
}

void test_bot_inputs() {
    // A hub's bot, sending its inputs by hand: each server update below is
    // one tick of its.
    std::vector<float> flat(4, 0.0f);
    const Heightfield ground(2, 1000.0, -500, -500, flat);
    const World world(ground);
    LoopbackHub hub;
    const Endpoint server_at{0x7F000001, 1};
    const Endpoint bot_at{0x7F000001, 2};
    LoopbackLink server_link(hub, server_at);
    LoopbackLink bot_link(hub, bot_at);
    GameServer server(server_link, world, ServerConfig{});
    server.bot_ticket = 7;
    const double dt = 1 / ServerConfig{}.tick_rate;
    double now = 0;
    bot_link.send(server_at, encode(Hello{.name = "bot", .ticket = 7}));
    server.update(now);
    CHECK(server.entities().size() == 1);
    const uint32_t bot = server.entities().front();
    uint32_t sequence = 0;
    const auto send = [&](int forward, uint8_t buttons, int count = 1) {
        InputBatch batch;
        for (int i = 0; i < count; ++i) {
            batch.inputs.push_back({.sequence = ++sequence, .forward = int8_t(forward), .buttons = buttons});
        }
        bot_link.send(server_at, encode(batch));
    };
    const auto tick = [&](int ticks = 1) {
        now += ticks * dt;
        server.update(now + 1e-6);
    };
    tick();

    // A crouch held across a tick its input came late for: the server moved
    // it on without it, and once its input came it was still the one press
    // (it stays down; let go there, the late one pressed again and stood it up).
    send(0, MoveInput::crouch);
    tick();
    CHECK(server.state_of(bot)->crouched);
    tick();  // nothing from it
    send(0, MoveInput::crouch);
    tick();
    CHECK(server.state_of(bot)->crouched);
    send(0, 0);
    tick();
    send(0, MoveInput::crouch);  // and a new press stands it up
    tick();
    CHECK(!server.state_of(bot)->crouched);
    send(0, 0, 2);  // the tick owed, paid: the late one of these dropped
    tick();

    // Walking (up to speed): then this server stalls a fifth of a second (its
    // loop busy) while the bot goes on sending, and catches up. One input a
    // tick: as far as six ticks walk, not three to a tick at first and then on
    // again.
    for (int i = 0; i < 60; ++i) {
        send(127, 0);
        tick();
    }
    const Vec3 before_stall = server.state_of(bot)->position;
    send(127, 0);
    tick();
    const double step = horizontal_distance(server.state_of(bot)->position, before_stall);
    CHECK(step > 0.05);
    const Vec3 stalled = server.state_of(bot)->position;
    send(127, 0, 6);
    tick(6);
    CHECK(near(horizontal_distance(server.state_of(bot)->position, stalled), 6 * step, 0.01));

    // The bots' thread busy two seconds (their first routes, at a battle's
    // start), not a word from it: for a second it's moved on as it was
    // going, then it stands.
    send(127, 0);
    tick();
    Vec3 from = server.state_of(bot)->position;
    for (int i = 0; i < 25; ++i) {
        tick();
    }
    CHECK(near(horizontal_distance(server.state_of(bot)->position, from), 25 * step, 0.01));
    for (int i = 0; i < 35; ++i) {
        tick();
    }
    from = server.state_of(bot)->position;
    tick();
    CHECK(horizontal_distance(server.state_of(bot)->position, from) < 0.001);
    // Its inputs again, and up to speed; then their thread busy a tenth of a
    // second more (a route), its late inputs coming all at once after: it
    // walks on through that, every tick. (Each silent tick was once a tick
    // owed back; its client skips the ticks of a stall as long as the first
    // and never pays, and with that much owed a bot was left out of the
    // ticks it had no input for: hung where it was, at a run, then on. All
    // a battle long, for each of them.)
    for (int i = 0; i < 30; ++i) {
        send(127, 0);
        tick();
    }
    for (int i = 0; i < 8; ++i) {
        from = server.state_of(bot)->position;
        if (i == 3 || i == 7) {
            send(127, 0, 4);  // the three it missed, and this tick's
        }
        tick();
        CHECK(near(horizontal_distance(server.state_of(bot)->position, from), step, 0.01));
    }
}

void test_species_persistence_and_replication() {
    std::vector<float> flat(4, 0.0f);
    const Heightfield ground(2, 10.0, 0, 0, flat);
    const World world(ground);
    MemoryCharacterStore store;
    const CharacterRecord created = store.create_character(
        {0, "Chewtest", {1, 0, 2}, 0.5, "wookiee", "female", "Mos Eisley", R"({"height":0.9,"colors":{"index_color_1":3}})"});

    LoopbackHub hub;
    LoopbackLink server_link(hub, {1, 1});
    LoopbackLink a_link(hub, {2, 1});
    LoopbackLink b_link(hub, {3, 1});
    GameServer server(server_link, world, ServerConfig{}, &store);
    GameClient a(a_link, world, ClientConfig{.server = {1, 1}, .name = "Chewtest"});
    GameClient b(b_link, world, ClientConfig{.server = {1, 1}, .name = "Observer"});

    double now = 0;
    for (; now < 0.6; now += 1.0 / 60) {
        a.update(now);
        b.update(now);
        server.update(now);
    }
    CHECK(a.spawned() && b.spawned());
    CHECK(a.self().species == uint8_t(Species::wookiee) && a.self().gender == 1);
    CHECK(a.character_stats().max_health > 100.0);
    const auto a_seen = find_remote(b.remotes(), a.entity_id());
    CHECK(a_seen && a_seen->species == uint8_t(Species::wookiee) && a_seen->gender == 1 &&
          a_seen->name == "Chewtest" && a_seen->appearance == created.appearance);

    server.save_all();
    const auto saved = store.find_by_name("Chewtest");
    CHECK(saved && saved->species == "wookiee" && saved->gender == "female" &&
          saved->appearance == created.appearance);
}

// Polls a link for up to a second (UDP on localhost is quick, not instant).
std::optional<swbfo::core::net::Datagram> receive_within(swbfo::core::net::UdpLink& link) {
    for (int i = 0; i < 200; ++i) {
        if (auto d = link.receive()) {
            return d;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return std::nullopt;
}

// The UDP link's frames: messages over one frame go in parts and come back
// whole; a server socket challenges senders without their cookie.
void test_udp_frames() {
    using swbfo::core::net::Endpoint;
    using swbfo::core::net::UdpLink;

    // SipHash-2-4's published test vector: key 00..0f, message 00..0e.
    std::array<uint8_t, 16> key{};
    std::vector<uint8_t> message(15);
    for (size_t i = 0; i < 16; ++i) key[i] = uint8_t(i);
    for (size_t i = 0; i < 15; ++i) message[i] = uint8_t(i);
    CHECK(swbfo::core::net::siphash24(key, message) == 0xa129ca6149be45e5ULL);

    {
        UdpLink server;
        UdpLink client;
        const Endpoint to{0x7F000001, server.port()};
        std::vector<uint8_t> big(40000);
        for (size_t i = 0; i < big.size(); ++i) big[i] = uint8_t(i * 31 + 7);
        client.send(to, big);
        client.send(to, std::vector<uint8_t>{1, 2, 3});
        const auto first = receive_within(server);
        const auto second = receive_within(server);
        CHECK(first && second);
        // Order between a split message and a small one isn't promised; find each.
        const bool big_first = first && first->data.size() == big.size();
        const auto& got_big = big_first ? first : second;
        const auto& got_small = big_first ? second : first;
        CHECK(got_big && got_big->data == big);
        CHECK(got_small && got_small->data == (std::vector<uint8_t>{1, 2, 3}));
        CHECK(client.stats().messages_split == 1);
        CHECK(client.stats().frames_sent == 1 + (big.size() + UdpLink::max_payload - 1) / UdpLink::max_payload);
    }
    {
        UdpLink server(0, true);
        UdpLink client;
        const Endpoint to{0x7F000001, server.port()};
        client.send(to, std::vector<uint8_t>{9});
        CHECK(!receive_within(server));  // no cookie yet: challenged, not delivered
        CHECK(server.stats().challenges_sent == 1);
        CHECK(!receive_within(client));  // the challenge: kept, not delivered
        client.send(to, std::vector<uint8_t>{10});
        const auto accepted = receive_within(server);
        CHECK(accepted && accepted->data == std::vector<uint8_t>{10});
        CHECK(server.stats().challenges_sent == 1);
        // Another socket (another address) doesn't have that cookie.
        UdpLink other;
        other.send(to, std::vector<uint8_t>{11});
        CHECK(!receive_within(server));
        CHECK(server.stats().challenges_sent == 2);
        // Replies to a verified client need no cookie of their own.
        server.send(accepted->from, std::vector<uint8_t>{12});
        const auto reply = receive_within(client);
        CHECK(reply && reply->data == std::vector<uint8_t>{12});
    }
}

// Packed snapshots: deflated against an older one, a snapshot where little
// moved is a fraction of its size, and comes back exactly; against the wrong
// baseline it's refused, never misread.
void test_packed_snapshots() {
    using namespace swbfo::core::net;
    Snapshot older;
    older.server_tick = 100;
    for (uint32_t id = 1; id <= 80; ++id) {
        EntityState e;
        e.id = id;
        e.name = "Citizen " + std::to_string(id);
        e.state.position = {double(id) * 3.0, 5.0, -double(id) * 2.0};
        e.health = 100;
        e.full_state = id == 1;  // as the server sends it: the receiver's own in full, the rest as drawn
        older.entities.push_back(e);
    }
    Snapshot newer = older;
    newer.server_tick = 101;
    for (size_t i = 0; i < 10; ++i) {  // ten of them walked a little
        newer.entities[i].state.position.x += 0.05;
    }
    const auto base = encode(Message{older});
    const auto next = encode(Message{newer});
    const auto packed = deflate_with(next, base);
    const auto alone = deflate_with(next, {});
    CHECK(inflate_with(packed, base) == next);
    CHECK(inflate_with(alone, {}) == next);
    std::printf("packed snapshot: %zu B encoded, %zu alone, %zu against its baseline\n", next.size(), alone.size(),
                packed.size());
    CHECK(packed.size() * 2 < alone.size());   // the baseline halves even this very regular one
    CHECK(packed.size() * 10 < next.size());
    bool refused = false;
    try {
        const auto wrong = inflate_with(packed, {});
        refused = wrong != next;  // a mismatched dictionary can't silently give the same bytes
    } catch (const PacketError&) {
        refused = true;
    }
    CHECK(refused);
    // The message itself survives the protocol.
    const auto wire = encode(Message{PackedSnapshot{101, 100, packed}});
    const auto decoded = decode(wire);
    const auto* p = std::get_if<PackedSnapshot>(&decoded);
    CHECK(p && p->tick == 101 && p->baseline == 100 && p->data == packed);
}

} // namespace

int main() {
    test_udp_frames();
    test_packed_snapshots();
    test_protocol();
    test_session();
    test_lost_welcome();
    test_held_up_client();
    test_held_up_server();
    test_bot_inputs();
    test_species_persistence_and_replication();
    return swbfo::test::finish("net_test");
}
