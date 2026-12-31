// Decor (docs/HOUSING.md, Part 2): a building's rooms from its export, where
// decor may stand, decor limits and container capacities by grade, the
// structure items store (memory and SQLite), the wire, and decorating
// through a server: a house furnished and seen by another player, a piece
// moved and picked up, a chest holding items, a private station crafting
// for its owner and nobody locked out, and everything back in the owner's
// inventory when the house packs up.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/crafting.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/ini.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/server.h"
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

// An 8 x 8 room (cell 1) on the ground, and a loft (cell 2) 3 m up over its +x half.
std::vector<StructureType::Room> rooms() {
    StructureType::Room foyer{1, "foyer", {}};
    foyer.floor.push_back({Vec3{-4, 0, -4}, Vec3{4, 0, -4}, Vec3{4, 0, 4}});
    foyer.floor.push_back({Vec3{-4, 0, -4}, Vec3{4, 0, 4}, Vec3{-4, 0, 4}});
    StructureType::Room loft{2, "loft", {}};
    loft.floor.push_back({Vec3{0, 3, -4}, Vec3{4, 3, -4}, Vec3{4, 3, 4}});
    loft.floor.push_back({Vec3{0, 3, -4}, Vec3{4, 3, 4}, Vec3{0, 3, 4}});
    return {foyer, loft};
}

void test_rooms() {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "swbfo_decor_test";
    std::filesystem::create_directories(dir);
    {
        std::ofstream out(dir / "house.structure.ini");
        out << "[structure]\nId = house\nBuilding = yes\nBounds = -6 -6 6 6\n"
               "[room]\nCell = 1\nName = foyer\n"
               "Triangle = -4 0 -4 4 0 -4 4 0 4\nTriangle = -4 0 -4 4 0 4 -4 0 4\n"
               "[room]\nCell = 2\nName = loft\n"
               "Triangle = 0 3 -4 4 3 -4 4 3 4\nTriangle = 0 3 -4 4 3 4 0 3 4\n"
               "[room]\nCell = 3\nName = empty\n";
    }
    StructureBook book;
    book.parse(Ini::parse("[structure]\nId = house\nTemplate = t.iff\nDecorLimit = 150\n"), "test");
    StructureType house = book.types()[0];
    CHECK(book.load_export(house, dir));
    std::filesystem::remove_all(dir);
    // A room without a floor isn't kept.
    CHECK(house.rooms.size() == 2);
    if (house.rooms.size() != 2) return;
    CHECK(house.rooms[0].cell == 1 && house.rooms[0].name == "foyer" && house.rooms[0].floor.size() == 2);
    CHECK(near(house.rooms[1].floor[1][2].x, 0) && near(house.rooms[1].floor[1][2].y, 3));
    // On the floor, or a little into it; in the air up to 4 m over it.
    CHECK(decor_cell(house, {-2, 0, 0}) == 1);
    CHECK(decor_cell(house, {-2, -0.2, 0}) == 1);
    CHECK(decor_cell(house, {-2, 3.9, 0}) == 1);
    CHECK(decor_cell(house, {-2, 4.1, 0}) == -1);
    CHECK(decor_cell(house, {-2, -0.5, 0}) == -1);
    // Under the loft, the foyer; on it, the loft.
    CHECK(decor_cell(house, {2, 1, 0}) == 1);
    CHECK(decor_cell(house, {2, 3.1, 0}) == 2);
    CHECK(decor_floor(house, {2, 3.5, 0}).value_or(-1) == 3);
    CHECK(decor_floor(house, {2, 2.5, 0}).value_or(-1) == 0);
    // Outside its rooms.
    CHECK(decor_cell(house, {5, 0, 0}) == -1);
    CHECK(!decor_floor(house, {0, 0, 4.5}));
    // Its limit by grade: Flawed -10%, Fine +10%, Exceptional +25%.
    CHECK(decor_limit(house, 0) == 135 && decor_limit(house, 1) == 150 && decor_limit(house, 2) == 165);
    CHECK(decor_limit(house, 3) == 187 && decor_limit(house, 4) == 187);
    CHECK(container_capacity(50, 1) == 50 && container_capacity(50, 3) == 62 && container_capacity(50, 0) == 45);
    // Its own space and back, at each quarter turn.
    for (int q = 0; q < 4; ++q) {
        const Placement p{{-10, 5, 30}, structure_yaw(q)};
        const Vec3 local{1, 2, 3};
        const Vec3 back = structure_local(p, place_point(p, local));
        CHECK(near(back.x, 1, 1e-9) && near(back.y, 2, 1e-9) && near(back.z, 3, 1e-9));
    }
}

void check_store(StructureStore& store) {
    StructureRecord record;
    record.planet = "Naboo";
    record.type = "house";
    record.placed.owner = 7;
    const uint64_t house = store.create_structure(record).placed.id;
    StructureItem chair;
    chair.structure = house;
    chair.item.def_id = "decor_chair";
    chair.item.grade = ItemGrade::fine;
    chair.item.custom_name = "Grandmother's";
    chair.cell = 2;
    chair.position = {1.5, 0.25, -2};
    chair.yaw = 0.5, chair.pitch = 0.1, chair.roll = -0.2;
    chair = store.add_structure_item(chair);
    StructureItem kept;
    kept.structure = house;
    kept.container = chair.id;
    kept.item.def_id = "meal";
    kept.item.quantity = 4;
    kept.item.color_json = "{\"a\":1}";
    kept = store.add_structure_item(kept);
    CHECK(chair.id != 0 && kept.id != 0 && kept.id != chair.id);
    std::vector<StructureItem> items = store.list_structure_items(house);
    CHECK(items.size() == 2 && items[0] == chair && items[1] == kept);
    chair.position.x = -3;
    chair.cell = 1;
    store.save_structure_item(chair);
    items = store.list_structure_items(house);
    CHECK(items.size() == 2 && items[0] == chair);
    CHECK(store.remove_structure_item(kept.id) && !store.remove_structure_item(kept.id));
    CHECK(store.list_structure_items(house).size() == 1);
    // Another structure's are its own; a structure taken away takes its items.
    const uint64_t other = store.create_structure(record).placed.id;
    StructureItem lamp;
    lamp.structure = other;
    lamp.item.def_id = "decor_lamp";
    store.add_structure_item(lamp);
    CHECK(store.list_structure_items(other).size() == 1);
    CHECK(store.remove_structure(house));
    CHECK(store.list_structure_items(house).empty() && store.list_structure_items(other).size() == 1);
}

void test_store() {
    MemoryCharacterStore memory;
    check_store(*memory.structures());
    const std::filesystem::path db = std::filesystem::temp_directory_path() / "swbfo_decor_test.db";
    std::filesystem::remove(db);
    {
        SqliteCharacterStore sqlite(db);
        check_store(*sqlite.structures());
    }
    std::filesystem::remove(db);
}

template <class T>
void round_trip(const T& message) {
    const auto bytes = net::encode(message);
    const net::Message back = net::decode(bytes);
    const T* same = std::get_if<T>(&back);
    CHECK(same != nullptr && *same == message);
}

void test_wire() {
    round_trip(net::DecorRequest{42});
    net::DecorSync sync;
    sync.structure = 42;
    sync.rev = 65535;
    sync.pieces.push_back({1, "decor_chair", 2, "Grandmother's", 3, {1.5, 0.25, -2}, 0.5f, 0.1f, -0.2f, 70});
    sync.pieces.push_back({9, "decor_lamp", 1, "", 1, {-1, 0, 4}, 0, 0, 0});
    sync.pieces.push_back({10, "decor_chair", 1, "", 1, {0, 0, 0}, 3.0f, 0, 0});
    sync.quality_total = 70;
    sync.quality_pieces = 1;
    round_trip(sync);
    round_trip(net::DecorEdit{7, 42, net::DecorEdit::move, 9, {1, 2, 3}, 0.25f, -0.5f, 1.0f});
    round_trip(net::DecorReply{7, true, 9, "Chair placed (1 of 150)."});
    round_trip(net::ContainerRequest{3, 42, 9, net::ContainerRequest::put, 1234});
    net::ContainerSync box;
    box.serial = 3;
    box.structure = 42;
    box.piece = 9;
    box.ok = true;
    box.message = "Meal put away.";
    box.capacity = 50;
    box.items.push_back({5, 0, "meal", ItemGrade::standard, "", "{}", 4, 0});
    box.items.push_back({6, 0, "wp_pistol_d18", ItemGrade::exceptional, "Old Faithful", "{\"a\":1}", 1, 3});
    round_trip(box);
    net::StructureSync structures;
    structures.revision = 5;
    structures.structures.push_back({});
    structures.structures[0].id = 42;
    structures.structures[0].type = "house";
    structures.structures[0].decor_rev = 513;
    round_trip(structures);
}

void test_decorating() {
    const std::filesystem::path root = ".";
    if (!std::filesystem::exists(root / "game/items/swg_catalog.ini")) return;
    ItemCatalog catalog;
    catalog.load(root / "game/items/swg_catalog.ini");
    for (const char* id : {"decor_all_toolchest_med_s01", "decor_all_toolchest_lg_s01", "decor_station_weapon",
                           "decor_all_bestine_quest_statue"}) {
        CHECK(catalog.find(id) != nullptr && catalog.find(id)->kind == ItemKind::decor);
        if (catalog.find(id) == nullptr) return;
    }
    CHECK(catalog.find("decor_all_toolchest_med_s01")->decor_container == 50);
    CHECK(catalog.find("decor_station_weapon")->decor_station == "weapon");
    ProfessionBook professions;
    professions.load(root / "game/professions/professions.ini");
    CraftingBook crafting;
    crafting.load_resources(root / "game/crafting/resources.ini");
    crafting.load_schematics(root / "game/crafting/schematics.ini");
    // A small house: an 8 x 8 room with a loft, three pieces of decor.
    StructureType house;
    house.id = "house_generic_small_1";
    house.name = "Small House";
    house.template_name = "t.iff";
    house.exported = true;
    house.building = true;
    house.min_x = -5, house.max_x = 5, house.min_z = -5, house.max_z = 5;
    house.clear_radius = 8;
    house.lots = 2;
    house.build_seconds = 10;
    house.decor_limit = 3;
    house.rooms = rooms();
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
    config.professions = &professions;
    config.crafting = &crafting;
    config.planet = "Naboo";
    config.spawn = {-128, 5, 100};
    GameServer server(server_link, server_world, config, &store);
    server.set_unix_clock([&] { return clock; });
    server.set_structure_book(book);
    // The world's only station is far off.
    server.set_crafting(&crafting, {{"Weapon & Droid Crafting Station", {-20, 5, 20}, 4.0, "weapon"}});
    GameClient a(a_link, a_world, ClientConfig{.server = {1, 1}, .name = "Padme", .structures = book});
    GameClient b(b_link, b_world, ClientConfig{.server = {1, 1}, .name = "Bail", .structures = book});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            a.update(now);
            b.update(now);
            server.update(now);
        }
    };
    const auto item_of = [&](const GameClient& who, const std::string& def) -> uint64_t {
        for (const ItemInstance& i : who.items()) {
            if (i.def_id == def) return i.id;
        }
        return 0;
    };
    const auto count_of = [&](const GameClient& who, const std::string& def) {
        return std::count_if(who.items().begin(), who.items().end(),
                             [&](const ItemInstance& i) { return i.def_id == def; });
    };
    run(1.0);
    CHECK(a.status() == GameClient::Status::connected && b.status() == GameClient::Status::connected);
    // Her house, round where she stands (Bail stands there too).
    const Vec3 me = a.predicted().position;
    a.send_chat("/deed house_generic_small_1");
    run(1.0);
    // (Bail steps aside while it goes up: nobody else may stand where a
    // structure goes, docs/HOUSING.md, Placement overhaul.)
    const MoveState bail_was = *server.state_of(b.entity_id());
    {
        MoveState aside = bail_was;
        aside.position.x += 25;
        server.set_state(b.entity_id(), aside);
        run(0.5);
    }
    a.place_structure(item_of(a, "deed_house_generic_small_1"), {me.x, 0, me.z}, 0, false);
    run(1.0);
    server.set_state(b.entity_id(), bail_was);  // (and back)
    run(0.5);
    clock += 11;
    run(1.5);
    CHECK(server.structures().size() == 1);
    if (server.structures().size() != 1) return;
    const uint64_t id = server.structures()[0].id;
    CHECK(server.structures()[0].state == StructureState::standing);
    const Vec3 inside = structure_local(server.structures()[0].placement, a.predicted().position);
    CHECK(decor_cell(house, inside) == 1);
    // Nobody's decor yet: nothing asked for.
    CHECK(a.structures().structures[0].decor_rev == 0 && a.decor().empty());

    // Crafting here: no station in reach.
    a.craft_item("sch_wp_pistol_d18", {}, {}, 0, 1);
    run(0.3);
    CHECK(a.player_status().notice == "Stand at a crafting station to craft.");

    // Her decor (an admin's /decor).
    for (const char* def : {"decor_all_bestine_quest_statue", "decor_all_bestine_quest_statue",
                           "decor_all_toolchest_med_s01", "decor_all_toolchest_lg_s01", "decor_station_weapon"}) {
        a.send_chat(std::string("/decor ") + def);
    }
    a.send_chat("/decor decor_all_toolchest");
    run(1.0);
    CHECK(count_of(a, "decor_all_bestine_quest_statue") == 2 && count_of(a, "decor_station_weapon") == 1);
    const auto edit = [&](GameClient& who, uint8_t action, uint64_t what, Vec3 at, float yaw = 0) {
        (void)who.take_decor_reply();
        const uint16_t serial = who.decor_edit({0, id, action, what, at, yaw, 0, 0});
        std::optional<net::DecorReply> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = who.take_decor_reply();
        }
        CHECK(reply && reply->serial == serial);
        return reply.value_or(net::DecorReply{});
    };
    using E = net::DecorEdit;
    const uint64_t statue = item_of(a, "decor_all_bestine_quest_statue");
    // Bail isn't an admin of hers.
    net::DecorReply r = edit(b, E::place, statue, {1, 0, 1});
    CHECK(!r.ok && r.message == "Only its owner and admins decorate it.");
    // Not outside its rooms; then placed, on the floor.
    r = edit(a, E::place, statue, {6, 0, 0});
    CHECK(!r.ok && r.message == "That isn't inside a room.");
    r = edit(a, E::place, statue, {1, 0, 1}, 0.5f);
    CHECK(r.ok && r.piece != 0 && r.message.find("(1 of 3)") != std::string::npos);
    const uint64_t piece = r.piece;
    run(1.2);  // (everyone's StructureSync has its new rev within a second)
    CHECK(count_of(a, "decor_all_bestine_quest_statue") == 1);
    // Seen: by her, and by Bail (near, though it's locked to him).
    for (GameClient* who : {&a, &b}) {
        CHECK(who->decor().contains(id));
        if (!who->decor().contains(id)) return;
        const net::DecorSync& d = who->decor().at(id);
        CHECK(d.pieces.size() == 1 && d.pieces[0].id == piece && d.pieces[0].def_id == "decor_all_bestine_quest_statue");
        CHECK(near(d.pieces[0].position.x, 1) && near(d.pieces[0].position.z, 1) && near(d.pieces[0].yaw, 0.5, 1e-6));
        CHECK(d.pieces[0].cell == 1);
        // (Not a craft's: the middle of Standard.)
        CHECK(d.pieces[0].quality == 38 && d.quality_total == 38 && d.quality_pieces == 1);
        CHECK(who->structures().structures[0].decor_rev == d.rev && d.rev != 0);
    }
    // Moved up onto the loft; Bail sees it there.
    const uint32_t seen = b.decor_version();
    r = edit(a, E::move, piece, {2, 3, -1}, -1.0f);
    CHECK(r.ok && r.piece == piece);
    run(0.5);
    CHECK(b.decor_version() > seen && b.decor().at(id).pieces[0].cell == 2 && near(b.decor().at(id).pieces[0].position.y, 3));
    // A chest and a station: three, its limit.
    const uint64_t chest_item = item_of(a, "decor_all_toolchest_med_s01");
    r = edit(a, E::place, chest_item, {2, 0, -2});
    CHECK(r.ok);
    const uint64_t chest = r.piece;
    r = edit(a, E::place, item_of(a, "decor_station_weapon"), {-2, 0, 2});
    CHECK(r.ok && r.message.find("(3 of 3)") != std::string::npos);
    r = edit(a, E::place, item_of(a, "decor_all_bestine_quest_statue"), {0, 0, 1});
    CHECK(!r.ok && r.message == "It holds 3 pieces of decor, no more.");

    // The chest: hers to use, not Bail's.
    const auto use = [&](GameClient& who, uint64_t box, uint8_t action, uint64_t item) {
        (void)who.take_container_sync();
        const uint16_t serial = who.container_request(id, box, action, item);
        std::optional<net::ContainerSync> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = who.take_container_sync();
        }
        CHECK(reply && reply->serial == serial);
        return reply.value_or(net::ContainerSync{});
    };
    using C = net::ContainerRequest;
    net::ContainerSync box = use(a, chest, C::open, 0);
    CHECK(box.ok && box.capacity == 50 && box.items.empty());
    box = use(b, chest, C::open, 0);
    CHECK(!box.ok && box.message == "Only its owner and admins use its storage.");
    box = use(a, chest, C::put, item_of(a, "decor_all_bestine_quest_statue"));
    CHECK(box.ok && box.items.size() == 1 && box.items[0].def_id == "decor_all_bestine_quest_statue");
    box = use(a, chest, C::put, item_of(a, "decor_all_toolchest_lg_s01"));
    CHECK(!box.ok && box.message == "Storage doesn't go in storage." && box.items.size() == 1);
    run(0.3);
    CHECK(count_of(a, "decor_all_bestine_quest_statue") == 0);
    // Not picked up while it holds something; nor the house redeeded.
    r = edit(a, E::pickup, chest, {});
    CHECK(!r.ok && r.message == "Empty it first.");
    a.structure_request(id, net::StructureRequest::redeed);
    std::optional<net::StructureReply> redeed;
    for (int i = 0; i < 60 && !redeed; ++i) {
        run(1.0 / 30.0);
        redeed = a.take_structure_reply();
    }
    CHECK(redeed && !redeed->ok && redeed->message == "Pick up its decor and empty its storage first.");
    // Out again, and back in (kept for the pack-up below).
    const uint64_t kept = box.items[0].id;
    box = use(a, chest, C::take, kept);
    CHECK(box.ok && box.items.empty());
    run(0.3);
    CHECK(count_of(a, "decor_all_bestine_quest_statue") == 1);
    box = use(a, chest, C::put, item_of(a, "decor_all_bestine_quest_statue"));
    CHECK(box.ok && box.items.size() == 1);

    // The station: hers to craft at (her licence is what's missing now),
    // not Bail's, whom it's locked to.
    a.craft_item("sch_wp_pistol_d18", {}, {}, 0, 1);
    run(0.3);
    CHECK(a.player_status().notice.find("from a trainer first") != std::string::npos);
    b.craft_item("sch_wp_pistol_d18", {}, {}, 0, 1);
    run(0.3);
    CHECK(b.player_status().notice == "Stand at a crafting station to craft.");

    // Saved: a new server on the same store has them all.
    CHECK(store.structures()->list_structure_items(id).size() == 4);
    net::LoopbackLink server_link2(hub, {1, 2});
    {
        GameServer again(server_link2, server_world, config, &store);
        again.set_structure_book(book);
        CHECK(again.structure_items(id).size() == 4 && again.decor_rev(id) == 1);
    }

    // Picked up: the statue on the loft back in her inventory.
    r = edit(a, E::pickup, piece, {});
    CHECK(r.ok && r.piece == piece);
    run(0.5);
    CHECK(a.decor().at(id).pieces.size() == 2 && count_of(a, "decor_all_bestine_quest_statue") == 1);

    // Packed up: everything back in her inventory with its deed.
    CHECK(server.remove_structure(id));
    run(0.5);
    CHECK(server.structures().empty() && store.structures()->list_structure_items(id).empty());
    CHECK(count_of(a, "decor_all_bestine_quest_statue") == 2 && count_of(a, "decor_all_toolchest_med_s01") == 1);
    CHECK(count_of(a, "decor_station_weapon") == 1 && count_of(a, "deed_house_generic_small_1") == 1);
    CHECK(a.decor().empty());
}

} // namespace

int main() {
    test_rooms();
    test_store();
    test_wire();
    test_decorating();
    return swbfo::test::finish("decor_test");
}
