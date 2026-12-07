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
#include "swbfo/core/net/link.h"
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

void test_real_data() {
    // The real structures and their export, when they've been exported
    // (tools/assets/rebuild_imported_assets.py; tests run from the repo root).
    const std::filesystem::path ini = "game/structures/structures.ini";
    const std::filesystem::path exported = "game/imported_assets/structures";
    if (!std::filesystem::exists(ini)) return;
    StructureBook book;
    book.load(ini, std::filesystem::exists(exported) ? exported : std::filesystem::path());
    CHECK(book.types().size() >= 100);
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
    test_real_data();
    return swbfo::test::finish("structures_test");
}
