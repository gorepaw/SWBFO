// Player structures (docs/HOUSING.md): the structure types and their
// export's ground, quarter turns, flattened terrain patches, a placed
// structure's collision in a World, and an admin placing one through a
// server, its player's client given the same.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "swbfo/core/auth.h"
#include "swbfo/core/client.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/ini.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/server.h"
#include "swbfo/core/ships.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/structures.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using swbfo::test::near;

namespace {

Heightfield flat(double height = 0) {
    // 129 samples 2 m apart: game x from 0 to -256 (columns run along -x), z 0 to 256.
    return Heightfield(129, 2, 0, 0, std::vector<float>(129 * 129, float(height)));
}

// Rising along z, 0.1 m a meter.
Heightfield sloped() {
    std::vector<float> heights(129 * 129);
    for (int row = 0; row < 129; ++row) {
        for (int column = 0; column < 129; ++column) heights[size_t(row) * 129 + size_t(column)] = float(row * 0.2);
    }
    return Heightfield(129, 2, 0, 0, std::move(heights));
}

// A wall 6 m wide, 4 m high, 3 m in front of its origin; ground 8 x 8.
StructureType hut_type() {
    StructureType hut;
    hut.id = "hut";
    hut.name = "Hut";
    hut.template_name = "t.iff";
    hut.exported = true;
    hut.min_x = -4, hut.max_x = 4, hut.min_z = -4, hut.max_z = 4;
    hut.clear_radius = 10;
    hut.collision.triangles.push_back({{-3, 0, 3}, {3, 0, 3}, {-3, 4, 3}});
    hut.collision.triangles.push_back({{3, 0, 3}, {3, 4, 3}, {-3, 4, 3}});
    return hut;
}

void test_parse() {
    StructureBook book;
    book.parse(Ini::parse("[structure]\nId = house_small\nName = Small House\nKind = house\n"
                          "Template = object/building/player/shared_player_house_generic_small_style_01.iff\n"
                          "Lots = 2\nMaintenance = 12\nDecorLimit = 150\nBuildSeconds = 45\n"
                          "[structure]\nId = harvester_ore\nKind = harvester\nTemplate = t.iff\n"
                          "Category = mineral\nRate = 8\nHopper = 300\nPower = 2\n"),
               "test");
    CHECK(book.types().size() == 2);
    const StructureType* house = book.find("house_small");
    CHECK(house != nullptr && house->name == "Small House" && house->kind == StructureKind::house);
    CHECK(house->lots == 2 && near(house->maintenance, 12) && house->decor_limit == 150 &&
          near(house->build_seconds, 45) && house->style == "generic" && !house->exported);
    const StructureType* ore = book.find("harvester_ore");
    CHECK(ore != nullptr && ore->name == "harvester_ore" && is_installation(ore->kind) && !is_installation(house->kind));
    CHECK(ore->category == "mineral" && near(ore->rate, 8) && near(ore->hopper, 300) && near(ore->power, 2));
    CHECK(book.index_of("harvester_ore") == 1 && book.index_of("nope") == -1 && book.find("nope") == nullptr);
    for (int k = 0; k <= int(StructureKind::civic); ++k) {
        CHECK(structure_kind_from_name(structure_kind_name(StructureKind(k))) == StructureKind(k));
    }
    // Bad files.
    const auto throws = [](const char* text) {
        StructureBook b;
        try {
            b.parse(Ini::parse(text), "bad");
        } catch (const std::runtime_error&) {
            return true;
        }
        return false;
    };
    CHECK(throws("[structure]\nId = a\n"));
    CHECK(throws("[structure]\nId = a\nTemplate = t\nKind = castle\n"));
    CHECK(throws("[structure]\nId = a\nTemplate = t\n[structure]\nId = a\nTemplate = t\n"));
    // A Battlefront II model in place of a Galaxies template (a command post,
    // docs/CITY_BATTLES.md Part 7): its ground given, exported as it is.
    StructureBook posts;
    posts.parse(Ini::parse("[structure]\nId = post\nKind = civic\nModel = com_bldg_controlzone\n"
                           "Bounds = -1.5 -1.5 1.5 1.5\nTop = 0.6\nClearFloraRadius = 2\nFunction = command_post\n"),
                "test");
    const StructureType& post = posts.types()[0];
    CHECK(post.model == "com_bldg_controlzone" && post.template_name.empty() && post.exported);
    CHECK(near(post.min_x, -1.5) && near(post.max_z, 1.5) && near(post.top, 0.6) && near(post.clear_radius, 2));
    CHECK(throws("[structure]\nId = a\nModel = m\n"));  // (no Bounds)
    // Ground alone (a player city's landing pad): neither, its Bounds given;
    // a summon pad, its box its ground, a ship's nose to its -Z.
    StructureBook pads;
    pads.parse(Ini::parse("[structure]\nId = pad\nKind = civic\nBounds = -10 -12 10 12\nTop = 0.2\n"
                          "ClearFloraRadius = 14\nFunction = landing_pad\n"),
               "test");
    const StructureType& pad_type = pads.types()[0];
    CHECK(pad_type.model.empty() && pad_type.template_name.empty() && pad_type.exported && is_landing_pad(pad_type));
    CHECK(!is_landing_pad(post));
    const ShipPad pad = structure_pad(pad_type, {100, 5, 50}, std::numbers::pi / 2);
    CHECK(near(pad.position.x, 100) && near(pad.position.y, 5) && near(pad.position.z, 50));
    CHECK(near(pad.half_width, 10) && near(pad.half_length, 12) && near(pad.yaw, std::numbers::pi / 2));
    CHECK(pad.team == -1 && pad.post == -1);
    CHECK(throws("[structure]\nId = a\nKind = civic\n"));  // (nothing at all)
}

void test_export() {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "swbfo_structures_test";
    std::filesystem::create_directories(dir);
    {
        std::ofstream out(dir / "house.structure.ini");
        out << "[structure]\nId = house\nBuilding = yes\nClearFloraRadius = 0\n"
               "Bounds = -6 -5 6 7\nTop = 9\n"
               "[footprint]\nPivot = 1 1\nCell = 8 8\nRow = .H.\nRow = HFH\nRow = .H.\n"
               "[flatten]\nRectangle = -14 -10 14 10\nFeather = 1\nAmount = 0.5\n";
    }
    MapCollision wall;
    wall.triangles.push_back({{-2, 0, 3}, {2, 0, 3}, {0, 4, 3}});
    save_map_collision(wall, map_collision_path(dir / "house"));
    StructureBook book;
    book.parse(Ini::parse("[structure]\nId = house\nTemplate = t.iff\n[structure]\nId = tent\nTemplate = u.iff\n"),
               "test");
    StructureType house = book.types()[0];
    CHECK(book.load_export(house, dir));
    // Footprint: three cells across the middle row (x -12..12), one above
    // and below (z -12..12); the bounds and the flatten rectangle widen it.
    CHECK(house.exported && house.building && near(house.top, 9));
    CHECK(near(house.min_x, -14) && near(house.max_x, 14) && near(house.min_z, -12) && near(house.max_z, 12));
    // Feather: half the rectangle's short side, times its amount (clamped to 2..12).
    CHECK(near(house.feather, 5) && house.feather_kind == 1);
    // No clear radius given: the box's corner, and 2 m.
    CHECK(near(house.clear_radius, std::hypot(14.0, 12.0) + 2));
    CHECK(house.collision.triangles.size() == 1);
    StructureType tent = book.types()[1];
    CHECK(!book.load_export(tent, dir) && !tent.exported);
    std::filesystem::remove_all(dir);
}

void test_turns() {
    CHECK(near(structure_yaw(0), 0) && near(structure_yaw(1), std::numbers::pi / 2) && near(structure_yaw(-1), structure_yaw(3)));
    CHECK(structure_quarter(0.1) == 0 && structure_quarter(std::numbers::pi) == 2 && structure_quarter(-std::numbers::pi / 2) == 3);
    StructureType t;
    t.min_x = -4, t.max_x = 4, t.min_z = -2, t.max_z = 10;
    const StructureBox box = structure_box(t, {{100, 0, 50}, 0});
    CHECK(near(box.min_x, 96) && near(box.max_x, 104) && near(box.min_z, 48) && near(box.max_z, 60));
    // A quarter turn swaps its sides (Placement's turn: x' = x + s z, z' = z - s x).
    const StructureBox turned = structure_box(t, {{100, 0, 50}, structure_yaw(1)});
    CHECK(near(turned.max_x - turned.min_x, 12) && near(turned.max_z - turned.min_z, 8));
    CHECK(near(turned.min_x, 98) && near(turned.max_x, 110) && near(turned.min_z, 46) && near(turned.max_z, 54));
    CHECK(box.overlaps(turned) && !box.overlaps({200, 0, 210, 10}) && box.overlaps({104.5, 50, 110, 52}, 1));
}

void test_patches() {
    const Heightfield terrain = flat(0);
    TerrainPatch p;
    p.x = -100, p.z = 100, p.min_x = -10, p.max_x = 10, p.min_z = -6, p.max_z = 6, p.feather = 8, p.height = 5;
    const Heightfield::Area area = terrain.set_patches({p});
    CHECK(!area.empty && area.min_x <= -116 && area.max_x >= -84 && area.min_z <= 88 && area.max_z >= 112);
    CHECK(near(terrain.height_at(-100, 100), 5, 1e-4) && near(terrain.height_at(-110, 106), 5, 1e-4));
    // Halfway through the feather, eased in and out: half the height.
    CHECK(near(terrain.height_at(-114, 100), 2.5, 1e-3));
    CHECK(near(terrain.height_at(-120, 100), 0, 1e-6) && near(terrain.height_at(-100, 116), 0, 1e-6));
    CHECK(terrain.patches().size() == 1 && near(terrain.baked_height(50, 50), 0));
    // Replaced: the bake again, wherever the old one was.
    const Heightfield::Area cleared = terrain.set_patches({});
    CHECK(!cleared.empty && near(terrain.height_at(-100, 100), 0, 1e-6) && terrain.patches().empty());
    CHECK(terrain.set_patches({}).empty);
    // Turned a quarter: its long side runs along z.
    p.yaw = structure_yaw(1);
    terrain.set_patches({p});
    CHECK(near(terrain.height_at(-100, 109), 5, 1e-4) && terrain.height_at(-109, 100) < 4.9);
    terrain.set_patches({});
    CHECK(near(terrain_patch_amount(p, -1), 1) && near(terrain_patch_amount(p, 9), 0));
}

void test_world() {
    const StructureType hut = hut_type();
    const Heightfield ground = flat(1);
    const World world(ground);
    const Vec3 at{-100, 2, 100};
    CHECK(!world.raycast({-100, 3, 110}, {-100, 3, 90}).has_value() && !world.near_structure(at, 1));
    const StructureCollision c = structure_collision(hut, {at, 0}, 7);
    CHECK(c.id == 7 && c.triangles.size() == 2 && near(c.triangles[0].a.x, -103) && near(c.triangles[0].a.z, 103));
    CHECK(near(c.clear_x, -100) && near(c.clear_radius, 10) && near(c.min_x, -104) && near(c.max_z, 104));
    StructureBook placed_book;
    placed_book.add(hut);
    const Heightfield::Area area = apply_structures(world, placed_book, {{7, 0, {at, 0}}});
    CHECK(!area.empty && world.structure_count() == 1);
    // The ground's flattened to the placement's height, and the wall's there.
    CHECK(near(world.terrain().height_at(-100, 100), 2, 1e-4));
    const auto hit = world.raycast({-100, 3, 110}, {-100, 3, 90});
    CHECK(hit.has_value() && near(*hit, 7.0 / 20.0, 1e-3));
    CHECK(world.near_structure({-100, 2, 105}, 2) && !world.near_structure({-100, 2, 120}, 2));
    // Taken away.
    apply_structures(world, placed_book, {});
    CHECK(world.structure_count() == 0 && !world.raycast({-100, 3, 110}, {-100, 3, 90}).has_value());
    CHECK(near(world.terrain().height_at(-100, 100), 1, 1e-6));
}

// An admin's /place through a server: the server's world has it, and so,
// from StructureSync, has its player's client, each world its own.
void test_through_a_server() {
    const Heightfield server_ground = sloped(), client_ground = sloped();
    const World server_world(server_ground), client_world(client_ground);
    auto book = std::make_shared<StructureBook>();
    book->add(hut_type());
    net::LoopbackHub hub;
    net::LoopbackLink server_link(hub, {1, 1});
    net::LoopbackLink a_link(hub, {2, 1});
    ServerConfig config;
    config.structures = book;
    GameServer server(server_link, server_world, config);
    GameClient a(a_link, client_world, ClientConfig{.server = {1, 1}, .name = "Ahsoka", .structures = book});
    std::vector<ChatLine> seen;
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            a.update(now);
            server.update(now);
            for (ChatLine& l : a.take_chat()) seen.push_back(std::move(l));
        }
    };
    const auto told = [&](const std::string& start) {
        return std::any_of(seen.begin(), seen.end(),
                           [&](const ChatLine& l) { return l.kind == ChatKind::notice && l.text.starts_with(start); });
    };
    run(1.0);
    CHECK(a.status() == GameClient::Status::connected);
    // Facing -Z (yaw 0) at (-100, 100): it goes 7 m ahead, its +Z side toward her.
    MoveState state = *server.state_of(a.entity_id());
    state.position = {-100, server_ground.height_at(-100, 100), 100};
    state.velocity = {};
    state.yaw = 0;
    server.set_state(a.entity_id(), state);
    run(0.2);
    a.send_chat("/place castle");
    run(0.5);
    CHECK(told("No structure type starts with \"castle\"") && server.structures().empty());
    a.send_chat("/place hut");
    run(1.0);
    CHECK(told("Hut placed") && server.structures().size() == 1);
    if (server.structures().size() != 1) return;
    const Placement placed = server.structures()[0].placement;
    CHECK(near(placed.position.x, -100, 1e-4) && near(placed.position.z, 93, 1e-4) && near(placed.yaw, 0));
    CHECK(near(placed.position.y, 9.3, 1e-4));
    CHECK(server.take_structure_changes().has_value() && !server.take_structure_changes().has_value());
    // The client's: the same structure, walls and ground.
    CHECK(a.structures().structures.size() == 1 && client_world.structure_count() == 1);
    CHECK(a.take_structure_changes().has_value());
    for (const double z : {90.0, 93.0, 96.0}) {
        CHECK(near(client_ground.height_at(-100, z), placed.position.y, 1e-4));
        CHECK(near(client_ground.height_at(-100, z), server_ground.height_at(-100, z), 1e-6));
    }
    const auto hit = client_world.raycast({-100, placed.position.y + 2.5, 110}, {-100, placed.position.y + 2.5, 80});
    CHECK(hit.has_value() && near(100 + 10 - *hit * 30, 96, 0.05));
    // Too close for another.
    a.send_chat("/place hut");
    run(1.0);
    CHECK(told("Can't place Hut: too close") && server.structures().size() == 1);
    // Taken away: gone from both.
    a.send_chat("/unplace");
    run(1.0);
    CHECK(told("Hut taken away") && server.structures().empty() && client_world.structure_count() == 0);
    CHECK(near(client_ground.height_at(-100, 93), 9.3, 1e-4));
}

void test_wire() {
    net::StructureSync sync;
    sync.revision = 9;
    net::StructureEntry a{.id = 3, .type = "hut", .position = {-1.5, 2, 3.25}, .yaw = 0.7f, .owner = "Padme",
                          .name = "Lake Retreat", .state = 0, .ready_in = 41, .condition = 87, .locked = true};
    net::StructureEntry b = a;
    b.id = 4, b.type = "tent", b.name = std::string(40, 'x'), b.locked = false;
    net::StructureEntry c = a;
    c.id = 5, c.owner = "", c.name = "";
    sync.structures = {a, b, c};
    const auto back = std::get<net::StructureSync>(net::decode(net::encode(sync)));
    b.name.resize(net::max_structure_name);  // a sign's most
    CHECK(back.revision == 9 && back.structures.size() == 3);
    CHECK(back.structures[0] == a && back.structures[1] == b && back.structures[2] == c);
    const net::StructurePlaceRequest request{77, {-10.5, 0, 20.25}, 3.25f, true, 12};
    CHECK(std::get<net::StructurePlaceRequest>(net::decode(net::encode(request))) == request);
    const net::StructurePlaceRequest move{0, {-10.5, 0, 20.25}, 0.5f, false, 13, 99, "hut", "Padme"};
    CHECK(std::get<net::StructurePlaceRequest>(net::decode(net::encode(move))) == move);
    const net::StructurePlaceReply reply{12, false, false, "too close to Anchorhead"};
    CHECK(std::get<net::StructurePlaceReply>(net::decode(net::encode(reply))) == reply);
    const net::StructurePlaceReply marked{12, false, false, "too close to Anchorhead", true, {-75, 3, 5350}, 580};
    CHECK(std::get<net::StructurePlaceReply>(net::decode(net::encode(marked))) == marked);
    const net::StructureRequest manage{5, net::StructureRequest::pay, "Bail", 1234567890123};
    CHECK(std::get<net::StructureRequest>(net::decode(net::encode(manage))) == manage);
    net::StructureReply answer;
    answer.serial = 40, answer.ok = true, answer.message = "1000 credits paid in.", answer.lots_used = 7;
    net::StructureDetail d;
    d.id = 5, d.type = "house_generic_small_1", d.name = "Lake Retreat", d.owner = "Padme", d.planet = "naboo";
    d.position = {-10.5, 2, 30.25}, d.state = 2, d.condition = 41, d.residence = true, d.is_owner = true;
    d.can_manage = true, d.pool = 1500.5f, d.maintenance = 22.5f, d.repair = 991, d.can_move = true, d.gm = true;
    d.admins = {"Bail"}, d.entry = {"Sabe", "Dorme"}, d.bans = {"Jango"};
    answer.structures = {d, net::StructureDetail{}};
    CHECK(std::get<net::StructureReply>(net::decode(net::encode(answer))) == answer);
}

void test_rules() {
    const Heightfield ground = flat(5);
    const World world(ground);
    StructureBook book;
    book.add(hut_type());
    const StructureType& hut = book.types()[0];
    const auto at = [](double x, double z, int quarter = 0) { return Placement{{x, 5, z}, structure_yaw(quarter)}; };
    std::vector<PlacedStructure> placed;
    CHECK(check_placement(book, hut, at(-128, 128), world, placed, {}).empty());
    // The edge (50 m kept): x runs 0 to -256, z 0 to 256.
    CHECK(check_placement(book, hut, at(-30, 128), world, placed, {}) == "too near the edge of the world");
    CHECK(check_placement(book, hut, at(-128, 240), world, placed, {}) == "too near the edge of the world");
    // A town's keepout, by the nearest point of its ground.
    const std::vector<PlacementKeepout> town{{"Anchorhead", {-128, 0, 60}, 60}};
    CHECK(check_placement(book, hut, at(-128, 123), world, placed, town) == "too close to Anchorhead");
    CHECK(check_placement(book, hut, at(-128, 125), world, placed, town).empty());
    // Another structure: 8 m between their ground.
    PlacedStructure other;
    other.id = 7, other.type = 0, other.placement = at(-128, 128), other.name = "Ahsoka's Hut";
    placed.push_back(other);
    CHECK(check_placement(book, hut, at(-128, 143), world, placed, {}) == "too close to Ahsoka's Hut");
    CHECK(check_placement(book, hut, at(-128, 145), world, placed, {}).empty());
    // Caps: a full square, a full planet.
    PlacementRules rules;
    rules.per_cell = 1;
    CHECK(check_placement(book, hut, at(-128, 160), world, placed, {}, rules) == "this area holds no more structures");
    rules = {}, rules.per_planet = 1;
    CHECK(check_placement(book, hut, at(-128, 160), world, placed, {}, rules) == "this planet holds no more structures");
    // Steep ground: 0.5 m a meter across 8 m is 4 m, past the 3 the ground flattens.
    std::vector<float> steep(129 * 129);
    for (int row = 0; row < 129; ++row) {
        for (int column = 0; column < 129; ++column) steep[size_t(row) * 129 + size_t(column)] = float(row * 1.0);
    }
    const Heightfield hill(129, 2, 0, 0, std::move(steep));
    const World hill_world(hill);
    CHECK(check_placement(book, hut, at(-128, 128), hill_world, {}, {}).starts_with("too steep ("));
    // Water standing over the ground.
    Heightfield wet = flat(5);
    WaterTable lake;
    lake.height = 6;
    lake.outline = {{-140, 100}, {-120, 100}, {-120, 140}, {-140, 140}};
    lake.min_x = -140, lake.max_x = -120, lake.min_z = 100, lake.max_z = 140;
    wet.set_water({lake});
    const World wet_world(wet);
    CHECK(check_placement(book, hut, at(-128, 128), wet_world, {}, {}) == "water");
    // Lots: a character's own, civic ones taking none.
    StructureType hall = hut_type();
    hall.id = "hall", hall.kind = StructureKind::civic, hall.lots = 5;
    book.add(hall);
    StructureType big = hut_type();
    big.id = "big", big.lots = 5;
    book.add(big);
    std::vector<PlacedStructure> mine(3);
    mine[0].type = 0, mine[0].owner = 4;  // 1 lot
    mine[1].type = 1, mine[1].owner = 4;  // civic
    mine[2].type = 2, mine[2].owner = 4;  // 5 lots
    PlacedStructure theirs;
    theirs.type = 2, theirs.owner = 9;
    mine.push_back(theirs);
    CHECK(lots_used(book, mine, 4) == 6 && lots_used(book, mine, 9) == 5 && lots_used(book, mine, 0) == 0);
}

// Upkeep: maintenance drawn from the pool, then condition, condemned at 0,
// repaired by paying in.
void test_upkeep() {
    StructureType t = hut_type();
    t.maintenance = 20;
    CHECK(near(structure_maintenance(t, 0), 23) && near(structure_maintenance(t, 1), 20));
    CHECK(near(structure_maintenance(t, 2), 18) && near(structure_maintenance(t, 3), 15));
    PlacedStructure s;
    s.owner = 1, s.pool = 100;
    constexpr double rate = 10;
    // Nobody's, or still building: nothing drawn.
    PlacedStructure nobody = s;
    nobody.owner = 0;
    CHECK(!accrue_upkeep(nobody, rate, 3600 * 5) && near(nobody.pool, 100));
    PlacedStructure site = s;
    site.state = StructureState::building;
    CHECK(!accrue_upkeep(site, rate, 3600 * 5) && near(site.pool, 100));
    // 5 hours from the pool, then 5 more of which half go unpaid.
    CHECK(accrue_upkeep(s, rate, 3600 * 5) && near(s.pool, 50) && near(s.condition, 1));
    CHECK(accrue_upkeep(s, rate, 3600 * 15) && near(s.pool, 0) && near(s.condition, 1 - 0.05 * 5 / 24, 1e-9));
    CHECK(s.state == StructureState::standing && !accrue_upkeep(s, rate, 3600 * 15));
    // 30 days unpaid: condemned (20 days take it to 0).
    const int64_t later = 3600 * 15 + 30 * 86400;
    CHECK(accrue_upkeep(s, rate, later) && s.condition == 0 && s.state == StructureState::condemned);
    CHECK(s.condemned_at == later);
    // Its repairs: a week's maintenance from 0. Part paid, still condemned.
    CHECK(near(repair_cost(rate, 0), 1680) && near(repair_cost(rate, 0.5), 840) && near(repair_cost(rate, 1), 0));
    CHECK(near(pay_upkeep(s, rate, 1000), 1000) && s.state == StructureState::condemned);
    CHECK(near(s.condition, 1000.0 / 1680, 1e-9) && near(s.pool, 0));
    // The rest: whole and standing, the change in its pool.
    CHECK(near(pay_upkeep(s, rate, 1000), 680, 1e-6) && s.state == StructureState::standing && s.condition == 1);
    CHECK(s.condemned_at == 0 && near(s.pool, 320, 1e-6));
    CHECK(near(pay_upkeep(s, rate, 2e7), 0) && near(s.pool, max_structure_pool));
}

// A structure's doorways: shut to a mover it's locked to, coming in; open
// to everyone else, and to anyone walking out.
void test_doors() {
    StructureType t;
    t.id = "booth", t.name = "Booth", t.exported = true, t.building = true;
    t.min_x = -4, t.max_x = 4, t.min_z = -4, t.max_z = 4;
    t.doors.push_back({{-1, 0, 4}, {1, 0, 4}, {1, 3, 4}, {-1, 3, 4}});
    StructureBook book;
    book.add(t);
    const Heightfield ground = flat(0);
    const World world(ground);
    const Vec3 at{-100, 0, 100};
    const StructureCollision c = structure_collision(t, {at, 0}, 11);
    CHECK(c.doors.size() == 2 && c.triangles.empty());
    apply_structures(world, book, {{11, 0, {at, 0}}});
    const uint64_t locked[] = {11};
    const uint64_t other[] = {12};
    // Walks 4 m straight at the doorway (z 104) from 2 m out, or from 2 m in.
    const auto walk = [&](double from_z, double to_z, std::span<const uint64_t> locks) {
        Vec3 p{-100, 0, from_z};
        const int steps = 40;
        for (int i = 0; i < steps; ++i) {
            const Vec3 before = p;
            p.z += (to_z - from_z) / steps;
            Vec3 velocity{0, 0, (to_z - from_z) / 4};
            p = world.resolve_walls(before, p, 0.5, 1.8, 0.4, velocity, blocks_characters, locks);
        }
        return p.z;
    };
    CHECK(walk(106, 102, {}) < 102.1);           // nobody's locked out
    CHECK(walk(106, 102, other) < 102.1);        // another's lock
    const double stopped = walk(106, 102, locked);
    CHECK(stopped > 104.4 && stopped < 104.6);   // held at the doorway, its radius out
    CHECK(walk(102, 106, locked) > 105.9);       // inside: out it goes
    // Elsewhere along its front, no doorway: nothing to stop it (no walls here).
    Vec3 p{-97, 0, 106};
    Vec3 velocity{};
    p = world.resolve_walls({-97, 0, 106}, {-97, 0, 103}, 0.5, 1.8, 0.4, velocity, blocks_characters, locked);
    CHECK(near(p.z, 103));
}

// A house's terminal through a server: looked at, its lists, its sign,
// paid into, drawn from, condemned and repaired, a home, given away and
// back, redeeded; and an owner's house packed up after 90 days away, its
// pool waiting for them at their next login.
void test_terminal() {
    if (!std::filesystem::exists("game/items/swg_catalog.ini")) return;
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini");
    StructureType house = hut_type();
    house.id = "house_generic_small_1";
    house.name = "Small House";
    house.building = true;
    house.lots = 2;
    house.build_seconds = 10;
    house.maintenance = 10;
    auto book = std::make_shared<StructureBook>();
    book->add(house);
    const Heightfield server_ground = flat(5), a_ground = flat(5), b_ground = flat(5);
    const World server_world(server_ground), a_world(a_ground), b_world(b_ground);
    MemoryCharacterStore store;
    int64_t clock = 1'000'000;
    net::LoopbackHub hub;
    net::LoopbackLink server_link(hub, {1, 1});
    net::LoopbackLink a_link(hub, {2, 1});
    net::LoopbackLink b_link(hub, {3, 1});
    ServerConfig config;
    config.catalog = &catalog;
    config.planet = "Tatooine";
    config.spawn = {-128, 5, 100};
    GameServer server(server_link, server_world, config, &store);
    server.set_unix_clock([&] { return clock; });
    server.set_structure_book(book);
    auto a = std::make_unique<GameClient>(a_link, a_world,
                                          ClientConfig{.server = {1, 1}, .name = "Padme", .structures = book});
    GameClient b(b_link, b_world, ClientConfig{.server = {1, 1}, .name = "Bail", .structures = book});
    std::vector<ChatLine> seen;
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            if (a) a->update(now);
            b.update(now);
            server.update(now);
            if (a) {
                for (ChatLine& l : a->take_chat()) seen.push_back(std::move(l));
            }
        }
    };
    const auto told = [&](const std::string& part) {
        return std::any_of(seen.begin(), seen.end(),
                           [&](const ChatLine& l) { return l.text.find(part) != std::string::npos; });
    };
    using A = net::StructureRequest;
    const auto ask = [&](GameClient& who, uint64_t id, uint8_t action, const std::string& text = {},
                         int64_t amount = 0) {
        (void)who.take_structure_reply();
        CHECK(who.structure_request(id, action, text, amount));
        std::optional<net::StructureReply> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = who.take_structure_reply();
        }
        CHECK(reply.has_value());
        return reply.value_or(net::StructureReply{});
    };
    const auto put_up = [&](Vec3 where) -> uint64_t {
        a->send_chat("/deed house_generic_small_1");
        run(1.0);
        uint64_t deed = 0;
        for (const ItemInstance& i : a->items()) {
            if (i.def_id == "deed_house_generic_small_1") deed = i.id;
        }
        a->place_structure(deed, where, 0, false);
        run(1.0);
        clock += 11;
        run(1.5);
        for (const PlacedStructure& s : server.structures()) {
            if (near(s.placement.position.x, where.x, 1e-3) && near(s.placement.position.z, where.z, 1e-3)) {
                return s.id;
            }
        }
        return 0;
    };
    const auto b_sees_locked = [&] {
        run(0.5);
        return !b.structures().structures.empty() && b.structures().structures[0].locked;
    };
    const auto padme_credits = [&] { return store.find_by_name("Padme").value_or(CharacterRecord{}).credits; };
    run(1.0);
    CHECK(a->status() == GameClient::Status::connected && b.status() == GameClient::Status::connected);
    const uint64_t id = put_up({-128, 0, 130});
    CHECK(id != 0 && server.structures().size() == 1);
    if (id == 0) return;
    CHECK(server.structures()[0].state == StructureState::standing &&
          server.structures()[0].accrued_at == server.structures()[0].ready_at);
    // Looked at: hers, 10 an hour, nothing in its pool.
    net::StructureReply r = ask(*a, id, A::info);
    CHECK(r.ok && r.lots_used == 2 && r.structures.size() == 1);
    if (r.structures.size() != 1) return;
    CHECK(r.structures[0].is_owner && r.structures[0].can_manage && r.structures[0].owner == "Padme");
    CHECK(near(r.structures[0].maintenance, 10, 1e-4) && r.structures[0].pool == 0 && r.structures[0].condition == 100);
    CHECK(r.structures[0].planet == "Tatooine" && r.structures[0].type == "house_generic_small_1");
    // Bail: locked out, and may change nothing.
    CHECK(b_sees_locked());
    r = ask(b, id, A::info);
    CHECK(r.ok && !r.structures[0].can_manage && r.structures[0].entry.empty());
    r = ask(b, id, A::entry_add, "Bail");
    CHECK(!r.ok && r.message == "Only its owner and admins may change who comes in.");
    // Let in by name; nobody else's name is taken.
    r = ask(*a, id, A::entry_add, "Nobody");
    CHECK(!r.ok && r.message == "Nobody is called \"Nobody\".");
    r = ask(*a, id, A::entry_add, " Bail ");
    CHECK(r.ok && r.structures[0].entry == std::vector<std::string>{"Bail"});
    CHECK(!b_sees_locked());
    // Banned: a ban beats the Entry list.
    CHECK(ask(*a, id, A::ban_add, "Bail").ok && b_sees_locked());
    CHECK(ask(*a, id, A::ban_remove, "Bail").ok && !b_sees_locked());
    CHECK(ask(*a, id, A::entry_remove, "Bail").ok && b_sees_locked());
    // Public: everyone not banned.
    CHECK(ask(*a, id, A::set_public).ok && !b_sees_locked());
    CHECK(ask(*a, id, A::set_private).ok && b_sees_locked());
    // An admin may manage it, but not choose admins.
    CHECK(ask(*a, id, A::admin_add, "Bail").ok && !b_sees_locked());
    r = ask(b, id, A::admin_add, "Padme");
    CHECK(!r.ok && r.message == "Only its owner chooses its admins.");
    CHECK(ask(b, id, A::rename, "Lake Retreat").ok);
    run(0.5);
    CHECK(b.structures().structures[0].name == "Lake Retreat" && a->structures().structures[0].name == "Lake Retreat");
    CHECK(!ask(*a, id, A::rename, std::string(30, 'x')).ok);
    CHECK(ask(*a, id, A::admin_remove, "Bail").ok && b_sees_locked());
    // Paid into: 1000 of her 5000.
    server.award_credits(a->entity_id(), 5000);
    const int64_t start = padme_credits();  // (a new character's 500 too)
    r = ask(*a, id, A::pay, {}, 1000);
    CHECK(r.ok && near(r.structures[0].pool, 1000, 0.01) && padme_credits() == start - 1000);
    CHECK(!ask(*a, id, A::pay, {}, 0).ok);
    // 10 hours on: 100 drawn.
    clock += 10 * 3600;
    run(1.5);
    CHECK(near(server.structures()[0].pool, 900, 0.01) && server.structures()[0].condition > 0.9999);
    // 25 days on: dry after 90 hours, then condemned 20 days later; locked
    // even to her, its owner.
    clock += 25 * 86400;
    run(1.5);
    CHECK(server.structures()[0].state == StructureState::condemned && server.structures()[0].condition == 0);
    run(0.5);
    CHECK(a->structures().structures[0].locked && a->structures().structures[0].condition == 0);
    r = ask(*a, id, A::redeed);
    CHECK(!r.ok && r.message == "It's condemned: pay its repairs first.");
    r = ask(*a, id, A::info);
    CHECK(r.structures[0].repair == 1680);
    // Repaired: unlocked, the change in its pool.
    r = ask(*a, id, A::pay, {}, 2000);
    CHECK(r.ok && server.structures()[0].state == StructureState::standing && near(server.structures()[0].pool, 320, 1e-6));
    CHECK(r.message.find("unlocked again") != std::string::npos && padme_credits() == start - 3000);
    run(0.5);
    CHECK(!a->structures().structures[0].locked);
    // Her home; once a day.
    CHECK(ask(*a, id, A::residence).ok && store.get_extra(a->character_id(), "residence") == std::to_string(id));
    CHECK(ask(*a, id, A::info).structures[0].residence);
    CHECK(!ask(*a, id, A::residence).ok);
    // Given to Bail (his home no longer hers), and back.
    CHECK(!ask(b, id, A::transfer, "Bail").ok);
    r = ask(*a, id, A::transfer, "Bail");
    CHECK(r.ok && server.structures()[0].owner == b.character_id() && server.structures()[0].owner_name == "Bail");
    CHECK(store.get_extra(a->character_id(), "residence").empty() && !b_sees_locked());
    CHECK(ask(b, id, A::transfer, "Padme").ok && server.structures()[0].owner_name == "Padme");
    // Everything she owns.
    r = ask(*a, 0, A::mine);
    CHECK(r.ok && r.structures.size() == 1 && r.structures[0].id == id && r.structures[0].name == "Lake Retreat");
    // Redeeded: the deed back, its pool's 320 in her credits.
    r = ask(*a, id, A::redeed);
    CHECK(r.ok && server.structures().empty() && padme_credits() == start - 3000 + 320);
    run(0.5);
    CHECK(std::any_of(a->items().begin(), a->items().end(),
                      [](const ItemInstance& i) { return i.def_id == "deed_house_generic_small_1"; }));
    CHECK(a->structures().structures.empty());
    // 90 days away: packed up, its pool's rest kept for her login.
    const uint64_t second = put_up({-128, 0, 130});
    CHECK(second != 0);
    server.award_credits(a->entity_id(), 30000);
    CHECK(ask(*a, second, A::pay, {}, 30000).ok);
    const uint64_t padme = a->character_id();
    a->disconnect();
    run(0.5);
    a.reset();
    clock += 91 * 86400;
    run(1.5);
    CHECK(server.structures().empty());
    const int64_t owed = std::atoll(store.get_extra(padme, "structure_refund").c_str());
    CHECK(owed >= 30000 - 91 * 24 * 10 - 1 && owed <= 30000 - 91 * 24 * 10);  // (less a second's unpaid before she paid)
    const int64_t before = padme_credits();
    seen.clear();
    a = std::make_unique<GameClient>(a_link, a_world,
                                     ClientConfig{.server = {1, 1}, .name = "Padme", .structures = book});
    run(1.5);
    CHECK(a->status() == GameClient::Status::connected && padme_credits() == before + owed);
    CHECK(store.get_extra(padme, "structure_refund").empty() && told("maintenance pools"));
}

// A player's deed: checked, placed, built, saved, brought back by a new
// server on the same store, and packed up with the deed back.
void test_deeds() {
    if (!std::filesystem::exists("game/items/swg_catalog.ini")) return;
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini");
    const ItemDef* deed_def = catalog.find("deed_house_generic_small_1");
    CHECK(deed_def != nullptr && deed_def->kind == ItemKind::deed && deed_def->deed == "house_generic_small_1");
    if (deed_def == nullptr) return;
    // The real one's id, a hut's ground: 2 lots, built in 45 s.
    StructureType house = hut_type();
    house.id = "house_generic_small_1";
    house.name = "Small House";
    house.lots = 2;
    house.build_seconds = 45;
    auto book = std::make_shared<StructureBook>();
    book->add(house);
    const Heightfield server_ground = flat(5), client_ground = flat(5);
    const World server_world(server_ground), client_world(client_ground);
    MemoryCharacterStore store;
    int64_t clock = 1'000'000;
    net::LoopbackHub hub;
    net::LoopbackLink server_link(hub, {1, 1});
    net::LoopbackLink a_link(hub, {2, 1});
    ServerConfig config;
    config.catalog = &catalog;
    config.planet = "Tatooine";
    config.spawn = {-128, 5, 100};
    auto server = std::make_unique<GameServer>(server_link, server_world, config, &store);
    server->set_unix_clock([&] { return clock; });
    server->set_structure_book(book);
    server->set_towns({{"anchorhead", "Anchorhead", {-128, 0, -260}, 20}});  // kept clear to z 60
    GameClient a(a_link, client_world, ClientConfig{.server = {1, 1}, .name = "Padme", .structures = book});
    std::vector<ChatLine> seen;
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            a.update(now);
            server->update(now);
            for (ChatLine& l : a.take_chat()) seen.push_back(std::move(l));
        }
    };
    const auto deed_id = [&]() -> uint64_t {
        for (const ItemInstance& i : a.items()) {
            if (i.def_id == "deed_house_generic_small_1") return i.id;
        }
        return 0;
    };
    const auto ask = [&](uint64_t item, Vec3 at, bool check_only) {
        const uint16_t serial = a.place_structure(item, at, 0, check_only);
        std::optional<net::StructurePlaceReply> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = a.take_place_reply();
        }
        CHECK(reply && reply->serial == serial);
        return reply.value_or(net::StructurePlaceReply{});
    };
    run(1.0);
    CHECK(a.status() == GameClient::Status::connected);
    // No accounts: everyone's an admin, who may hand out deeds.
    a.send_chat("/deed house_generic_small_1");
    run(1.0);
    const uint64_t deed = deed_id();
    CHECK(deed != 0);
    // Too far from her, too close to Anchorhead, then fine; asking spends nothing.
    CHECK(ask(deed, {-128, 0, 200}, true).reason == "too far from you");
    CHECK(ask(deed, {-128, 0, 62}, true).reason == "too close to Anchorhead");
    const net::StructurePlaceReply check = ask(deed, {-128, 0, 130}, true);
    CHECK(check.ok && !check.placed && check.reason.empty() && server->structures().empty() && deed_id() == deed);
    // Placed: the deed spent, a construction site hers, saved.
    const net::StructurePlaceReply placed = ask(deed, {-128, 0, 130}, false);
    CHECK(placed.ok && placed.placed);
    run(0.5);
    CHECK(server->structures().size() == 1 && deed_id() == 0);
    if (server->structures().size() != 1) return;
    const PlacedStructure s = server->structures()[0];
    CHECK(s.owner == a.character_id() && s.owner_name == "Padme" && s.state == StructureState::building);
    CHECK(s.deed == "deed_house_generic_small_1" && s.ready_at == clock + 45);
    CHECK(store.structures()->list_owned(a.character_id()).size() == 1);
    CHECK(a.structures().structures.size() == 1 && a.structures().structures[0].owner == "Padme" &&
          a.structures().structures[0].state == uint8_t(StructureState::building) &&
          a.structures().structures[0].ready_in == 45 && !a.structures().structures[0].locked);
    CHECK(client_world.structure_count() == 1);
    // Built 45 s on.
    clock += 46;
    run(1.5);
    CHECK(server->structures()[0].state == StructureState::standing);
    CHECK(a.structures().structures[0].state == uint8_t(StructureState::standing));
    CHECK(store.structures()->list_structures("Tatooine")[0].placed.state == StructureState::standing);
    // Her lots: 2 of 10 used; four more houses fit, a fifth doesn't.
    for (int i = 0; i < 5; ++i) a.send_chat("/deed house_generic_small_1");
    run(1.0);
    for (int i = 0; i < 5; ++i) {
        constexpr double xs[] = {-108, -88, -148, -168, -128};
        const net::StructurePlaceReply r = ask(deed_id(), {xs[i], 0, i == 4 ? 150.0 : 130.0}, false);
        if (i < 4) {
            if (!r.placed) std::printf("house %d: %s\n", i, r.reason.c_str());
            CHECK(r.placed);
        } else {
            CHECK(!r.ok && r.reason == "it takes 2 lots; you have 0 of 10 left");
        }
        run(0.3);
    }
    CHECK(server->structures().size() == 5);
    // A new server on the same store: they're back where they stood.
    a.disconnect();
    run(0.5);
    server.reset();
    net::LoopbackLink server_link2(hub, {1, 2});
    GameServer again(server_link2, server_world, config, &store);
    again.set_structure_book(book);
    CHECK(again.structures().size() == 5);
    if (again.structures().empty()) return;
    CHECK(again.structures()[0].owner_name == "Padme" && again.structures()[0].state == StructureState::standing);
    CHECK(near(again.structures()[0].placement.position.z, 130, 1e-4));
    // Taken away by an admin: packed up, the deed back in her inventory.
    const size_t before = store.list_items(s.owner).size();
    CHECK(again.remove_structure(again.structures()[0].id));
    CHECK(again.structures().size() == 4 && store.structures()->list_owned(s.owner).size() == 4);
    const auto items = store.list_items(s.owner);
    CHECK(items.size() == before + 1 && items.back().def_id == "deed_house_generic_small_1");
}

// docs/HOUSING.md, Placement overhaul: what's in the way is said and
// marked, the whole of a structure's ground is kept off the world's
// buildings, a structure being moved keeps clear of everything but itself,
// and a Game Master's rules are looser.
void test_overhaul_rules() {
    const Heightfield ground = flat(5);
    World world(ground);
    // A wall 4 m tall, 3 m off where a hut's middle goes, under its ground.
    MapCollision walls;
    walls.triangles.push_back({{-131, 5, 131}, {-129, 5, 131}, {-131, 9, 131}});
    world.add_map_collision(walls);
    StructureBook book;
    book.add(hut_type());
    const StructureType& hut = book.types()[0];
    const auto at = [](double x, double z, double yaw = 0) { return Placement{{x, 5, z}, yaw}; };
    CHECK(!world.near_structure({-128, 5, 128}, 2.0));  // (what was checked: its middle alone)
    const PlacementProblem wall = placement_problem(book, hut, at(-128, 128), world, {}, {});
    CHECK(wall.why == "there's a building there" && wall.at && near(wall.at->x, -130) && near(wall.at->z, 131));
    PlacementRules middle_only;
    middle_only.whole_footprint = false;  // (a town structure's spot, as before)
    CHECK(!placement_problem(book, hut, at(-128, 128), world, {}, {}, middle_only));
    // A metre kept from it: its ground to z 130.5 is too near, to 129.5 isn't.
    CHECK(placement_problem(book, hut, at(-128, 126.5), world, {}, {}).why == "there's a building there");
    CHECK(!placement_problem(book, hut, at(-128, 125.5), world, {}, {}));
    // A keepout: its middle and reach, for the ghost's ring.
    const std::vector<PlacementKeepout> town{{"Anchorhead", {-128, 0, 60}, 60}};
    const PlacementProblem near_town = placement_problem(book, hut, at(-128, 123), world, {}, town);
    CHECK(near_town.why == "too close to Anchorhead" && near_town.at && near(near_town.at->z, 60) &&
          near(near_town.radius, 60));
    // Steep: by how much, marked where it's farthest from the placement's height.
    std::vector<float> steep(129 * 129);
    for (int row = 0; row < 129; ++row) {
        for (int column = 0; column < 129; ++column) steep[size_t(row) * 129 + size_t(column)] = float(row * 1.0);
    }
    const Heightfield hill(129, 2, 0, 0, std::move(steep));
    const World hill_world(hill);
    const Placement on_hill{{-128, hill.height_at(-128, 124), 124}, 0};
    const PlacementProblem slope = placement_problem(book, hut, on_hill, hill_world, {}, {});
    CHECK(slope.why == "too steep (its ground varies 4.0 m; 3 m is the most)" && slope.at && near(slope.at->z, 128));
    // A Game Master's: up to 12 m flattened.
    CHECK(!placement_problem(book, hut, on_hill, hill_world, {}, {}, builder_rules));
    // Another structure: 8 m kept (a Game Master's, 1 m), and nothing from the one being moved.
    PlacedStructure self;
    self.id = 9, self.type = 0, self.placement = at(-128, 100);
    const std::vector<PlacedStructure> placed{self};
    const PlacementProblem other = placement_problem(book, hut, at(-128, 110), world, placed, {});
    CHECK(other.why == "too close to Hut" && other.at && near(other.at->z, 100));
    CHECK(!placement_problem(book, hut, at(-128, 110), world, placed, {}, builder_rules));
    CHECK(!placement_problem(book, hut, at(-128, 104), world, placed, {}, {}, 9));
    // At any angle: its box takes in its turned corners.
    const StructureBox turned = structure_box(hut, at(-128, 100, std::numbers::pi / 4));
    CHECK(near(turned.max_x - turned.min_x, 8 * std::sqrt(2.0), 1e-9) && near(turned.max_z - turned.min_z, 8 * std::sqrt(2.0), 1e-9));
}

// A structure's yaw saved: a quarter turn as it always was, any other as
// microradians (docs/HOUSING.md, Placement overhaul).
void test_saved_yaw() {
    const std::filesystem::path db = std::filesystem::temp_directory_path() / "swbfo_structures_yaw_test.db";
    std::filesystem::remove(db);
    {
        SqliteCharacterStore sqlite(db);
        StructureStore& store = *sqlite.structures();
        PlacedStructure a;
        a.placement = {{-10, 2, 30}, double(float(structure_yaw(1)))};
        PlacedStructure b = a;
        b.placement.yaw = double(0.7f);
        const uint64_t ida = store.create_structure({"naboo", "hut", a}).placed.id;
        uint64_t idb = store.create_structure({"naboo", "hut", b}).placed.id;
        for (const StructureRecord& r : store.list_structures("naboo")) {
            if (r.placed.id == ida) CHECK(near(r.placed.placement.yaw, structure_yaw(1), 1e-9));
            if (r.placed.id == idb) CHECK(near(r.placed.placement.yaw, 0.7, 1e-6));
        }
        // Moved round to -0.5 (kept in [0, 2 pi)).
        b.id = idb;
        b.placement.yaw = -0.5;
        store.save_structure({"naboo", "hut", b});
        for (const StructureRecord& r : store.list_structures("naboo")) {
            if (r.placed.id == idb) CHECK(near(r.placed.placement.yaw, 2 * std::numbers::pi - 0.5, 1e-6));
        }
    }
    std::filesystem::remove(db);
}

// A Game Master (no accounts: everyone's an admin) builds without a deed, at
// any angle, for the world or for a player; moves anyone's; packs one up.
void test_game_master_building() {
    const Heightfield server_ground = flat(5), client_ground = flat(5);
    const World server_world(server_ground), client_world(client_ground);
    auto book = std::make_shared<StructureBook>();
    book->add(hut_type());
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    net::LoopbackLink server_link(hub, {1, 1});
    net::LoopbackLink mod_link(hub, {2, 1});
    net::LoopbackLink padme_link(hub, {3, 1});
    ServerConfig config;
    config.planet = "Naboo";
    config.spawn = {-128, 5, 100};
    GameServer server(server_link, server_world, config, &store);
    server.set_structure_book(book);
    ClientConfig mod_config{.server = {1, 1}, .name = "Mod", .structures = book};
    mod_config.gm = true;  // (a Game Master character: made as one)
    GameClient mod(mod_link, client_world, mod_config);
    GameClient padme(padme_link, client_world, ClientConfig{.server = {1, 1}, .name = "Padme", .structures = book});
    std::vector<std::string> padme_saw;  // her notices
    uint16_t padme_notice = 0;
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            mod.update(now);
            padme.update(now);
            server.update(now);
            if (padme.player_status().notice_id != padme_notice) {
                padme_notice = padme.player_status().notice_id;
                padme_saw.push_back(padme.player_status().notice);
            }
        }
    };
    const auto ask = [&](net::StructurePlaceRequest request) {
        const uint16_t serial = mod.send_placement(std::move(request));
        std::optional<net::StructurePlaceReply> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = mod.take_place_reply();
        }
        CHECK(reply && reply->serial == serial);
        return reply.value_or(net::StructurePlaceReply{});
    };
    const auto build = [&](Vec3 at, float yaw, std::string owner, bool check_only) {
        net::StructurePlaceRequest r;
        r.type = "hut", r.owner = std::move(owner), r.position = at, r.yaw = yaw, r.check_only = check_only;
        return ask(std::move(r));
    };
    run(1.0);
    CHECK(mod.status() == GameClient::Status::connected && padme.status() == GameClient::Status::connected);
    CHECK(mod.player_status().gm && !padme.player_status().gm);
    for (GameClient* c : {&mod, &padme}) {
        MoveState state = *server.state_of(c->entity_id());
        state.position = {c == &mod ? -128.0 : -60.0, 5, 100};
        state.velocity = {};
        server.set_state(c->entity_id(), state);
    }
    run(0.2);
    // Not on someone else (on himself, yes: he walks out), nor for nobody.
    CHECK(build({-60, 0, 101}, 0, "", true).reason == "someone is standing there");
    CHECK(build({-128, 0, 101}, 0, "", true).ok);
    CHECK(build({-128, 0, 130}, 0, "Nobody", true).reason == "nobody is called \"Nobody\"");
    // The world's, at 0.7 radians, standing at once, open.
    const net::StructurePlaceReply built = build({-128, 0, 130}, 0.7f, "", false);
    CHECK(built.ok && built.placed);
    run(0.5);
    CHECK(server.structures().size() == 1);
    if (server.structures().size() != 1) return;
    const PlacedStructure world_hut = server.structures()[0];
    CHECK(world_hut.owner == 0 && world_hut.state == StructureState::standing && world_hut.is_public);
    CHECK(world_hut.placement.yaw == double(0.7f));
    CHECK(mod.structures().structures.size() == 1 && mod.structures().structures[0].yaw == 0.7f);
    // Padme's, a metre and a half from it (a player's must keep 8).
    const net::StructurePlaceReply given = build({-128, 0, 143}, 0, "Padme", false);
    CHECK(given.placed);
    run(0.5);
    CHECK(server.structures().size() == 2);
    if (server.structures().size() != 2) return;
    const PlacedStructure hers = server.structures()[1];
    CHECK(hers.owner == padme.character_id() && hers.owner_name == "Padme" && hers.state == StructureState::standing);
    CHECK(std::any_of(padme_saw.begin(), padme_saw.end(),
                      [](const std::string& l) { return l.find("A Game Master built you a Hut") != std::string::npos; }));
    // Moved: hers, turned, farther off; the move refused onto the world's.
    net::StructurePlaceRequest move;
    move.move = hers.id, move.position = {-128, 0, 134}, move.yaw = 1.2f;
    const net::StructurePlaceReply onto = ask(move);
    CHECK(!onto.ok && onto.reason == "too close to Hut" && onto.has_blocker);
    move.position = {-160, 0, 160};
    move.check_only = false;
    CHECK(ask(move).placed);
    run(0.5);
    const PlacedStructure* moved = nullptr;
    for (const PlacedStructure& s : server.structures()) {
        if (s.id == hers.id) moved = &s;
    }
    CHECK(moved != nullptr && near(moved->placement.position.x, -160) && moved->placement.yaw == double(1.2f));
    CHECK(std::any_of(padme_saw.begin(), padme_saw.end(),
                      [](const std::string& l) { return l.find("A Game Master moved your Hut") != std::string::npos; }));
    CHECK(store.structures()->list_owned(padme.character_id()).size() == 1);
    // A Game Master at its terminal: may move and manage it; packs up the world's.
    mod.structure_request(world_hut.id, net::StructureRequest::info);
    std::optional<net::StructureReply> info;
    for (int i = 0; i < 60 && !info; ++i) {
        run(1.0 / 30.0);
        info = mod.take_structure_reply();
    }
    CHECK(info && info->ok && !info->structures.empty() && info->structures[0].gm && info->structures[0].can_move &&
          info->structures[0].can_manage);
    mod.structure_request(world_hut.id, net::StructureRequest::gm_pack_up);
    std::optional<net::StructureReply> packed;
    for (int i = 0; i < 60 && !packed; ++i) {
        run(1.0 / 30.0);
        packed = mod.take_structure_reply();
    }
    CHECK(packed && packed->ok && server.structures().size() == 1 && server.structures()[0].id == hers.id);
}

// A player (no admin: a server with accounts, played on its own machine)
// moves their own house, finished, by quarter turns; nothing else of theirs,
// nobody else's, and builds nothing without a deed.
void test_moving_a_house() {
    if (!std::filesystem::exists("game/items/swg_catalog.ini")) return;
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini");
    StructureType house = hut_type();
    house.id = "house_generic_small_1";
    house.name = "Small House";
    house.lots = 2;
    house.build_seconds = 45;
    auto book = std::make_shared<StructureBook>();
    book->add(house);
    const Heightfield server_ground = flat(5), client_ground = flat(5);
    const World server_world(server_ground), client_world(client_ground);
    MemoryCharacterStore store;
    int64_t clock = 1'000'000;
    net::LoopbackHub hub;
    net::LoopbackLink server_link(hub, {1, 1});
    net::LoopbackLink a_link(hub, {0x7F000001, 9});  // (this machine's: no token needed, and no admin)
    ServerConfig config;
    config.catalog = &catalog;
    config.planet = "Tatooine";
    config.spawn = {-128, 5, 100};
    config.auth_key = parse_public_key("618bebf2c0c5228bb0935329b71e6c75591e15a8c2e1c10cfd3c9604784966a2");
    config.server_id = "galaxy-1";
    GameServer server(server_link, server_world, config, &store);
    server.set_unix_clock([&] { return clock; });
    server.set_structure_book(book);
    GameClient a(a_link, client_world, ClientConfig{.server = {1, 1}, .name = "Padme", .structures = book});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            a.update(now);
            server.update(now);
        }
    };
    const auto ask = [&](net::StructurePlaceRequest request) {
        const uint16_t serial = a.send_placement(std::move(request));
        std::optional<net::StructurePlaceReply> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = a.take_place_reply();
        }
        CHECK(reply && reply->serial == serial);
        return reply.value_or(net::StructurePlaceReply{});
    };
    run(1.0);
    CHECK(a.status() == GameClient::Status::connected && !a.player_status().admin);
    // No deed, no building.
    net::StructurePlaceRequest build;
    build.type = "house_generic_small_1", build.position = {-128, 0, 130};
    CHECK(ask(build).reason == "only a Game Master builds without a deed");
    // Her house, from a deed.
    ItemInstance deed;
    deed.owner_id = a.character_id();
    deed.def_id = "deed_house_generic_small_1";
    store.grant_item(deed);
    a.disconnect();
    run(0.5);
    net::LoopbackLink b_link(hub, {0x7F000001, 10});
    GameClient b(b_link, client_world, ClientConfig{.server = {1, 1}, .name = "Padme", .structures = book});
    const auto run_b = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            b.update(now);
            server.update(now);
        }
    };
    const auto ask_b = [&](net::StructurePlaceRequest request) {
        const uint16_t serial = b.send_placement(std::move(request));
        std::optional<net::StructurePlaceReply> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run_b(1.0 / 30.0);
            reply = b.take_place_reply();
        }
        CHECK(reply && reply->serial == serial);
        return reply.value_or(net::StructurePlaceReply{});
    };
    run_b(1.0);
    uint64_t deed_id = 0;
    for (const ItemInstance& i : b.items()) {
        if (i.def_id == "deed_house_generic_small_1") deed_id = i.id;
    }
    CHECK(deed_id != 0);
    net::StructurePlaceRequest place;
    place.item_id = deed_id, place.position = {-128, 0, 130}, place.yaw = 0.3f, place.check_only = false;
    CHECK(ask_b(place).placed);
    run_b(0.5);
    CHECK(server.structures().size() == 1);
    if (server.structures().size() != 1) return;
    const uint64_t id = server.structures()[0].id;
    CHECK(server.structures()[0].placement.yaw == 0);  // (0.3 rad: the nearest quarter turn)
    // Not while it goes up; then by quarter turns.
    net::StructurePlaceRequest move;
    move.move = id, move.position = {-150, 0, 160}, move.yaw = 1.2f, move.check_only = false;
    CHECK(ask_b(move).reason == "not until it's finished");
    clock += 46;
    run_b(1.5);
    CHECK(server.structures()[0].state == StructureState::standing);
    // Standing in it, she can't move it; outside, she can.
    MoveState state = *server.state_of(b.entity_id());
    state.position = {-128, 5, 130};
    state.velocity = {};
    server.set_state(b.entity_id(), state);
    run_b(0.2);
    CHECK(ask_b(move).reason == "someone is inside it");
    state.position = {-128, 5, 110};
    server.set_state(b.entity_id(), state);
    run_b(0.2);
    CHECK(ask_b(move).placed);
    run_b(0.5);
    CHECK(server.structures()[0].id == id && near(server.structures()[0].placement.position.x, -150) &&
          server.structures()[0].placement.yaw == double(float(std::numbers::pi / 2)));
    CHECK(near(store.structures()->list_owned(b.character_id())[0].placed.placement.position.z, 160, 1e-4));
    // Somebody else's (an admin's, nobody's): not hers to move.
    const uint64_t theirs = server.place_structure(0, {-200, 0, 110}, 0);
    CHECK(theirs != 0);
    move.move = theirs, move.position = {-170, 0, 95};
    CHECK(ask_b(move).reason == "it isn't yours");
    // Her terminal: hers to move, not as a Game Master.
    b.structure_request(id, net::StructureRequest::info);
    std::optional<net::StructureReply> info;
    for (int i = 0; i < 60 && !info; ++i) {
        run_b(1.0 / 30.0);
        info = b.take_structure_reply();
    }
    CHECK(info && !info->structures.empty() && info->structures[0].can_move && !info->structures[0].gm);
    b.structure_request(theirs, net::StructureRequest::gm_pack_up);
    std::optional<net::StructureReply> refused;
    for (int i = 0; i < 60 && !refused; ++i) {
        run_b(1.0 / 30.0);
        refused = b.take_structure_reply();
    }
    CHECK(refused && !refused->ok && server.structures().size() == 2);
}

void test_real_data() {
    // The real structures and their export, when they've been exported
    // (tools/assets/rebuild_imported_assets.py; tests run from the repo root).
    const std::filesystem::path ini = "game/structures/structures.ini";
    const std::filesystem::path exported = "game/imported_assets/structures";
    if (!std::filesystem::exists(ini)) return;
    StructureBook book;
    book.load(ini, std::filesystem::exists(exported) ? exported : std::filesystem::path());
    CHECK(book.types().size() >= 100);
    // Every structure a character places has its deed (tools/assets/make_deeds.py).
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini");
    for (const StructureType& t : book.types()) {
        const ItemDef* deed = catalog.find("deed_" + t.id);
        // (Civic types too: city halls from H8a, the rest from H8b, each doing a job.)
        if (t.kind == StructureKind::civic) {
            CHECK(t.function == "city_hall" || t.function == "garden" || t.function == "theater" ||
                  t.function == "command_post" || t.function == "landing_pad" || t.function == "city_ship" ||
                  !civic_service(t.function).kind.empty());
        }
        if (deed == nullptr || deed->deed != t.id) std::printf("no deed: %s\n", t.id.c_str());
        CHECK(deed != nullptr && deed->kind == ItemKind::deed && deed->deed == t.id);
    }
    // A city's landing pad holds every ship a starport's large pad does
    // (starport_pad_size: Battlefront's, pad_margin round the largest).
    if (const StructureType* landing = book.find("civic_landing_pad"); landing != nullptr) {
        CHECK(is_landing_pad(*landing) && landing->model.empty() && landing->template_name.empty());
        const std::vector<VehicleClass> ships = load_world_ships("game/imported_assets/vehicles");
        if (!ships.empty()) {
            double hw = 0, hl = 0;
            starport_pad_size(ships, true, hw, hl);
            const ShipPad pad = structure_pad(*landing, {}, 0);
            std::printf("large starport pad %.2f x %.2f; civic_landing_pad %.2f x %.2f\n", 2 * hw, 2 * hl,
                        2 * pad.half_width, 2 * pad.half_length);
            CHECK(pad.half_width >= hw - 1e-6 && pad.half_length >= hl - 1e-6);
            CHECK(pad.half_width <= hw + 1.0 && pad.half_length <= hl + 1.0);  // (and no bigger than it needs)
        }
    } else {
        CHECK(!"civic_landing_pad is listed");
    }
    if (!std::filesystem::exists(exported)) return;
    for (const StructureType& t : book.types()) {
        if (!t.exported) std::printf("not exported: %s\n", t.id.c_str());
        // (A city ship's in the air: no trees cleared under it.)
        CHECK(t.exported && t.max_x > t.min_x && t.max_z > t.min_z && (t.clear_radius > 0 || t.hover > 0));
        CHECK(!t.collision.triangles.empty() || t.kind == StructureKind::civic);
    }
    // City ships (docs/CITY_BATTLES.md Part 8): the six, each with its
    // rooms, floating, with a spot aboard on one of its floors; the
    // corvette whole (its Layout), its decks joined by lifts.
    struct Ship {
        const char* id;
        int politician, rooms, lifts;
    };
    for (const Ship& want : {Ship{"civic_city_ship_yt1300", 70, 7, 0}, Ship{"civic_city_ship_ykl37r", 70, 10, 0},
                             Ship{"civic_city_ship_decimator", 70, 4, 0}, Ship{"civic_city_ship_yacht", 80, 11, 1},
                             Ship{"civic_city_ship_y8", 90, 14, 1}, Ship{"civic_city_ship_corvette", 100, 75, 4}}) {
        const StructureType* t = book.find(want.id);
        CHECK(t != nullptr);
        if (t == nullptr) continue;
        const std::optional<Vec3> aboard = city_ship_board_spot(*t);
        std::printf("%s: %zu rooms, %zu lifts, bottom %.1f top %.1f, floats %.1f m\n", t->id.c_str(), t->rooms.size(),
                    t->lifts.size(), t->bottom, t->top, float_height(*t));
        CHECK(t->kind == StructureKind::civic && t->function == "city_ship" && t->politician_level == want.politician);
        CHECK(t->building && int(t->rooms.size()) == want.rooms && int(t->lifts.size()) >= want.lifts);
        CHECK(t->hover == 40 && t->bottom < 0 && float_height(*t) == t->hover - t->bottom);
        // (Its Bottom, what's drawn, under all its collision.)
        double low = 1e300;
        for (const MapCollision::Triangle& tri : t->collision.triangles) low = std::min({low, tri.a.y, tri.b.y, tri.c.y});
        CHECK(t->bottom_given && t->bottom <= low);
        CHECK(aboard.has_value() && aboard->y > t->bottom && aboard->y < t->top);
        CHECK(t->clear_radius == 0);
        // Floated: its lowest point Hover over the ground at its origin.
        const Placement up = floated(*t, {{100, 7, 200}, 0});
        CHECK(std::abs(up.position.y + t->bottom - 47) < 1e-3);
    }
}

} // namespace

int main() {
    test_parse();
    test_export();
    test_turns();
    test_patches();
    test_world();
    test_through_a_server();
    test_wire();
    test_rules();
    test_deeds();
    test_upkeep();
    test_doors();
    test_terminal();
    test_overhaul_rules();
    test_saved_yaw();
    test_game_master_building();
    test_moving_a_house();
    test_real_data();
    return swbfo::test::finish("structures_test");
}
