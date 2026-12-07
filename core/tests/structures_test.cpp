// Player structures (docs/HOUSING.md): the structure types and their
// export's ground, quarter turns, flattened terrain patches, a placed
// structure's collision in a World, and an admin placing one through a
// server, its player's client given the same.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/ini.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/server.h"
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
    net::StructureEntry a{.id = 3, .type = "hut", .position = {-1.5, 2, 3.25}, .quarter = 2, .owner = "Padme",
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
    const net::StructurePlaceRequest request{77, {-10.5, 0, 20.25}, 3, true, 12};
    CHECK(std::get<net::StructurePlaceRequest>(net::decode(net::encode(request))) == request);
    const net::StructurePlaceReply reply{12, false, false, "too close to Anchorhead"};
    CHECK(std::get<net::StructurePlaceReply>(net::decode(net::encode(reply))) == reply);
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
    CHECK(check_placement(book, hut, at(-128, 128), hill_world, {}, {}) == "too steep");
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
        if (t.kind == StructureKind::civic) {
            CHECK(deed == nullptr);
            continue;
        }
        if (deed == nullptr || deed->deed != t.id) std::printf("no deed: %s\n", t.id.c_str());
        CHECK(deed != nullptr && deed->kind == ItemKind::deed && deed->deed == t.id);
    }
    if (!std::filesystem::exists(exported)) return;
    for (const StructureType& t : book.types()) {
        if (!t.exported) std::printf("not exported: %s\n", t.id.c_str());
        CHECK(t.exported && t.max_x > t.min_x && t.max_z > t.min_z && t.clear_radius > 0);
        CHECK(!t.collision.triangles.empty() || t.kind == StructureKind::civic);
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
    test_real_data();
    return swbfo::test::finish("structures_test");
}
