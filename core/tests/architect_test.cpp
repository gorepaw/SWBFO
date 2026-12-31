// The Architect (docs/HOUSING.md, Part 5; H6): the maker's marks a deed
// carries into its structure (Efficient Design's upkeep, Deep Bore's
// extraction, Master Planner's decor), a private station's grade bonus,
// the marks in the store (memory and SQLite), and a session: an Architect
// with the reworked perks makes a harvester's and a house's deeds at a
// station (graded, marked, no blueprint no Tatooine house), puts the
// harvester up (its marks and maintenance), redeeds it (the marks back on
// the deed); Production Line never doubles a deed; an artisan terminal's
// orders for a deed ask for one.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/crafting.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/server.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/structures.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using swbfo::test::near;

namespace {

const QuestBook no_quests;

StructureType harvester_type() {
    StructureType t;
    t.id = "harvester_mineral_personal";
    t.name = "Personal Mineral Mining Installation";
    t.kind = StructureKind::harvester;
    t.template_name = "t.iff";
    t.exported = true;
    t.min_x = -4, t.max_x = 4, t.min_z = -4, t.max_z = 4;
    t.maintenance = 4;
    t.build_seconds = 10;
    t.category = "mineral";
    t.rate = 8;
    t.hopper = 300;
    t.power = 2;
    return t;
}

StructureType house_type() {
    StructureType t = harvester_type();
    t.id = "house_generic_small_1";
    t.name = "Small House";
    t.kind = StructureKind::house;
    t.maintenance = 12;
    t.category.clear();
    t.rate = t.hopper = t.power = 0;
    t.decor_limit = 100;
    return t;
}

void test_marks() {
    const StructureType h = harvester_type(), house = house_type();
    PlacedStructure s;
    s.grade = int(ItemGrade::standard);
    CHECK(structure_mark(s, "upkeep") == 1.0 && near(structure_maintenance(h, s), 4, 1e-12));
    s.marks = "{\"maker\":\"Kira\",\"upkeep\":\"0.85\",\"extraction\":\"1.15\"}";
    CHECK(near(structure_mark(s, "upkeep"), efficient_design_upkeep, 1e-12));
    CHECK(near(structure_maintenance(h, s), 4 * 0.85, 1e-12));
    CHECK(near(installation_rate(h, s), 8 * 1.15, 1e-12));
    s.grade = int(ItemGrade::exceptional);  // (and its grade's, both)
    CHECK(near(structure_maintenance(h, s), 4 * 0.75 * 0.85, 1e-12));
    CHECK(near(installation_rate(h, s), 8 * 1.3 * 1.15, 1e-12));
    CHECK(near(hopper_capacity(h, s.grade), 300 * 1.3, 1e-9));  // (Deep Bore: not the hopper)
    s.marks = "{\"decor\":\"1.5\"}";
    s.grade = int(ItemGrade::standard);
    CHECK(decor_limit(house, s) == 150 && decor_limit(house, s.grade) == 100);
    s.grade = int(ItemGrade::fine);
    CHECK(decor_limit(house, s) == 165);
    // Nonsense is no mark at all.
    s.marks = "{\"upkeep\":\"-3\",\"decor\":\"lots\"}";
    CHECK(structure_mark(s, "upkeep") == 1.0 && structure_mark(s, "decor") == 1.0);
    // A station's grade.
    CHECK(near(station_grade_bonus(int(ItemGrade::flawed)), -0.05, 1e-12) && station_grade_bonus(1) == 0.0);
    CHECK(near(station_grade_bonus(int(ItemGrade::fine)), 0.05, 1e-12));
    CHECK(near(station_grade_bonus(int(ItemGrade::exceptional)), 0.1, 1e-12));
    CHECK(near(station_grade_bonus(int(ItemGrade::legendary)), 0.1, 1e-12));
    // What takes a grade: deeds and decor; a terminal has none.
    ItemDef deed;
    deed.kind = ItemKind::deed;
    ItemDef chest;
    chest.kind = ItemKind::decor;
    chest.decor_container = 50;
    ItemDef station = chest;
    station.decor_container = 0;
    station.decor_station = "structure";
    ItemDef chair = station;
    chair.decor_station.clear();
    CHECK(item_takes_grade(deed) && item_takes_grade(chest) && item_takes_grade(station) && item_takes_grade(chair));
    CHECK(crafted_grade_only(deed) && crafted_grade_only(chest) && crafted_grade_only(chair));
    ItemDef terminal = chair;
    terminal.decor_terminal = "vendor";
    CHECK(!item_takes_grade(terminal) && !item_takes_quality(terminal));
    // Quality (docs/HOUSING.md): furniture with no job, a band of 25 a grade.
    CHECK(item_takes_quality(chair) && !item_takes_quality(chest) && !item_takes_quality(station) && !item_takes_quality(deed));
    CHECK(decor_quality(ItemGrade::flawed, 0, 0) == 1 && decor_quality(ItemGrade::flawed, 1, 1) == 25);
    CHECK(decor_quality(ItemGrade::standard, 0, 0) == 26 && decor_quality(ItemGrade::standard, 1, 1) == 50);
    CHECK(decor_quality(ItemGrade::fine, 0, 0) == 51 && decor_quality(ItemGrade::fine, 1, 1) == 75);
    CHECK(decor_quality(ItemGrade::exceptional, 0, 0) == 76 && decor_quality(ItemGrade::exceptional, 1, 1) == 100);
    CHECK(decor_quality(ItemGrade::legendary, 0, 0) == 100);
    // Materials count for more than luck.
    CHECK(decor_quality(ItemGrade::fine, 1, 0) > decor_quality(ItemGrade::fine, 0, 1));
    // An owned one's: what it was made with, inside its grade's band; else the middle.
    CHECK(item_quality(chair, ItemGrade::fine, "{\"quality\":\"70\"}") == 70);
    CHECK(item_quality(chair, ItemGrade::fine, "{\"quality\":\"400\"}") == 75);
    CHECK(item_quality(chair, ItemGrade::standard, "{}") == 38 && item_quality(chair, ItemGrade::standard, "") == 38);
    CHECK(item_quality(chest, ItemGrade::fine, "{\"quality\":\"70\"}") == 0);
    QualityScore score;
    CHECK(score.average_tenths() == 0);
    for (const int q : {38, 70, 0, 76}) score.add(q);
    CHECK(score.total == 184 && score.pieces == 3 && score.average_tenths() == 613);
}

void check_store(StructureStore& store) {
    PlacedStructure s;
    s.owner = 1;
    s.owner_name = "Kira";
    s.marks = "{\"maker\":\"Kira\",\"upkeep\":\"0.85\"}";
    const StructureRecord made = store.create_structure({"Naboo", "house_generic_small_1", s});
    std::vector<StructureRecord> back = store.list_structures("Naboo");
    CHECK(back.size() == 1 && back[0].placed.marks == s.marks);
    StructureRecord r = made;
    r.placed.marks.clear();
    store.save_structure(r);
    back = store.list_structures("Naboo");
    CHECK(back.size() == 1 && back[0].placed.marks.empty());
    r.placed.marks = "{\"decor\":\"1.5\"}";
    store.save_structure(r);
    CHECK(store.list_structures("Naboo")[0].placed.marks == r.placed.marks);
    CHECK(store.remove_structure(made.placed.id) && store.list_structures("Naboo").empty());
}

void test_store() {
    MemoryCharacterStore memory;
    check_store(*memory.structures());
    const std::filesystem::path db = std::filesystem::temp_directory_path() / "swbfo_architect_test.db";
    std::filesystem::remove(db);
    {
        SqliteCharacterStore sqlite(db);
        check_store(*sqlite.structures());
    }
    std::filesystem::remove(db);
}

void test_session() {
    if (!std::filesystem::exists("game/items/swg_catalog.ini") || !std::filesystem::exists("game/crafting/schematics.ini")) {
        return;
    }
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini");
    ProfessionBook professions;
    professions.load("game/professions/professions.ini");
    SpecialistBook specialists;
    specialists.load("game/professions/specialists.ini");
    CraftingBook crafting;
    crafting.load_resources("game/crafting/resources.ini");
    crafting.load_schematics("game/crafting/schematics.ini");
    auto book = std::make_shared<StructureBook>();
    book->add(harvester_type());
    book->add(house_type());
    const Heightfield ground(129, 2, 0, 0, std::vector<float>(129 * 129, 5.0f));
    const Heightfield c_ground(129, 2, 0, 0, std::vector<float>(129 * 129, 5.0f));
    const World world(ground), c_world(c_ground);
    MemoryCharacterStore store;
    const CharacterRecord kira = store.create("Kira", {-128, 5, 100}, 0);
    store.save_professions(kira.id, std::vector<ProfessionProgress>{{"architect", professions.xp_for_level(85), 0}});
    // Efficient Design (25 A), Deep Bore (45 A), Master Planner (85 B).
    store.set_extra(kira.id, "perks:architect",
                    "arch_structural_experimentation,arch_wide_perimeter,arch_long_encampment,"
                    "arch_focused_experimentation,arch_fortified_camp");
    const CharacterRecord pell = store.create("Pell", {-128, 5, 100}, 0);
    store.save_professions(pell.id, std::vector<ProfessionProgress>{{"architect", professions.xp_for_level(50), 0}});
    // Production Line (45 B).
    store.set_extra(pell.id, "perks:architect", "arch_thrifty_builder,arch_contract_builder,arch_production_line");
    std::vector<MaterialStack> stocked;
    for (const ResourceDef& r : crafting.resources()) stocked.push_back({r.id, 100000});
    for (const ResourceDef& r : crafting.materials()) stocked.push_back({r.id, 100000});  // (creature classes, component batches)
    store.save_materials(kira.id, stocked);
    store.save_materials(pell.id, stocked);
    int64_t clock = 1796169600;
    net::LoopbackHub hub;
    net::LoopbackLink s_link(hub, {1, 1}), c_link(hub, {2, 1}), p_link(hub, {3, 1});
    ServerConfig config;
    config.catalog = &catalog;
    config.crafting = &crafting;
    config.professions = &professions;
    config.specialists = &specialists;
    config.spawn = {-128, 5, 100};
    config.planet = "Tatooine";
    config.pvp_enabled = false;
    GameServer server(s_link, world, config, &store);
    server.set_unix_clock([&] { return clock; });
    server.set_crafting(&crafting, {{"Crafting Station", {-128, 5, 100}, 6.0, "general"}});
    server.set_structure_book(book);
    server.set_quests(&no_quests, {}, {{"Artisan Terminal", {-126, 5, 100}, 3, "artisan"}});
    GameClient client(c_link, c_world, ClientConfig{.server = {1, 1}, .name = "Kira", .structures = book});
    GameClient pell_client(p_link, c_world, ClientConfig{.server = {1, 1}, .name = "Pell", .structures = book});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            client.update(now);
            pell_client.update(now);
            server.update(now);
        }
    };
    run(2.0);
    CHECK(client.status() == GameClient::Status::connected && pell_client.status() == GameClient::Status::connected);
    const auto craft = [&](GameClient& who, const std::string& id, int batch) {
        const SchematicDef* sch = crafting.find_schematic(id);
        CHECK(sch != nullptr && sch->profession == "architect");
        if (sch == nullptr) return;
        who.craft_item(id, crafting.auto_fill(*sch, stocked, AutoFillMode::best_stat), {}, 0, batch);
        run(0.5);
    };
    const auto of = [](const GameClient& who, const std::string& def_id) {
        std::vector<ItemInstance> out;
        for (const ItemInstance& i : who.items()) {
            if (i.def_id == def_id) out.push_back(i);
        }
        return out;
    };

    // Deeds: the maker and their perks on them, graded.
    craft(client, "sch_deed_harvester_mineral_personal", 1);
    craft(client, "sch_deed_house_generic_small_1", 1);
    craft(client, "sch_deed_house_tatooine_medium_1", 1);  // (a blueprint she hasn't learned)
    const std::vector<ItemInstance> harvesters = of(client, "deed_harvester_mineral_personal");
    const std::vector<ItemInstance> houses = of(client, "deed_house_generic_small_1");
    CHECK(harvesters.size() == 1 && houses.size() == 1 && of(client, "deed_house_tatooine_medium_1").empty());
    if (harvesters.empty() || houses.empty()) return;
    const ItemInstance& deed = harvesters[0];
    CHECK(item_json_field(deed.color_json, "maker") == "Kira");
    CHECK(near(std::stod(item_json_field(deed.color_json, "upkeep")), efficient_design_upkeep, 1e-9));
    CHECK(near(std::stod(item_json_field(deed.color_json, "extraction")), deep_bore_extraction, 1e-9));
    CHECK(item_json_field(deed.color_json, "decor").empty());  // (a harvester holds none)
    CHECK(near(std::stod(item_json_field(houses[0].color_json, "decor")), master_planner_decor, 1e-9));
    CHECK(item_json_field(houses[0].color_json, "extraction").empty());

    // Put up: the structure carries them; redeeded, the deed does again.
    client.place_structure(deed.id, {-128, 0, 150}, 0, false);  // (clear of the terminal's 30 m)
    run(1.0);
    const PlacedStructure* placed = nullptr;
    for (const PlacedStructure& s : server.structures()) {
        if (s.owner == kira.id) placed = &s;
    }
    CHECK(placed != nullptr);
    if (placed == nullptr) return;
    CHECK(placed->marks == deed.color_json && placed->grade == int(deed.grade));
    CHECK(near(structure_maintenance(harvester_type(), *placed),
               structure_maintenance(harvester_type(), placed->grade) * efficient_design_upkeep, 1e-9));
    const uint64_t id = placed->id;
    clock += 11;
    run(1.5);
    (void)client.take_structure_reply();
    CHECK(client.structure_request(id, net::StructureRequest::redeed, {}, 0));
    run(1.0);
    const std::vector<ItemInstance> back = of(client, "deed_harvester_mineral_personal");
    CHECK(back.size() == 1 && !back.empty() && back[0].color_json == deed.color_json && back[0].grade == deed.grade);

    // Production Line: never a second deed (but furniture, sometimes).
    craft(pell_client, "sch_deed_harvester_mineral_personal", 10);
    CHECK(of(pell_client, "deed_harvester_mineral_personal").size() == 10);
    CHECK(item_json_field(of(pell_client, "deed_harvester_mineral_personal")[0].color_json, "upkeep").empty());

    // An artisan terminal's orders: a deed's for one.
    bool deed_order = false;
    for (int i = 0; i < 40 && !deed_order; ++i) {
        client.use_mission_terminal(0);
        run(0.3);
        for (const Job& j : server.job_offers_of(client.entity_id())) {
            const ItemDef* def = catalog.find(j.item);
            if (def == nullptr || def->kind != ItemKind::deed) continue;
            CHECK(j.profession == "architect" && j.needed == 1);
            deed_order = deed_order || j.kind == JobKind::craft_order;
        }
    }
    CHECK(deed_order);
}

} // namespace

int main() {
    test_marks();
    test_store();
    test_session();
    return swbfo::test::finish("architect_test");
}
