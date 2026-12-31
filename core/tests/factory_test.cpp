// Factories (docs/HOUSING.md, Part 4; H7): a run's maths (crafts an hour by
// grade and Master Planner, materials out of the input hopper, the grade
// rolled the same every time it's worked out, waiting for materials, a full
// output hopper or maintenance, stopping when its count is done), its text
// for a store, the store (memory and SQLite), the wire, and a session: a
// Weaponsmith puts up a weapon factory from its deed, loads a Recipe Preset
// (a food one refused; Pell may not), fills and starts it, and four hours by
// the clock later collects its pistols at an artisan terminal (graded, at
// her top mark), Pell from its Hopper list; redeeding waits for its output
// and input; a preset's Mk and modules (taken from her inventory, one set a
// craft, back when it's unloaded); an Architect's Master Planner marks a
// factory's deed. Presets keep their Mk (memory, SQLite, the wire).
#include <algorithm>
#include <cmath>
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

StructureType factory_type() {
    StructureType t;
    t.id = "factory_weapon";
    t.name = "Weapon Factory";
    t.kind = StructureKind::factory;
    t.template_name = "t.iff";
    t.exported = true;
    t.min_x = -4, t.max_x = 4, t.min_z = -4, t.max_z = 4;
    t.maintenance = 10;
    t.build_seconds = 10;
    t.hopper = 50;
    t.station = "weapon";
    return t;
}

FactoryRun pistol_run(int count) {
    FactoryRun r;
    r.preset = "Pistols";
    r.schematic = "sch_pistol";
    r.item = "pistol";
    r.mark = 3;
    r.count = count;
    r.graded = true;
    r.odds = {0.25, 0.5, 0.2, 0.05};
    r.materials = {{"ore", 4}, {"gas", 2}};
    r.json = "{}";
    r.json_top = "{\"signature\":\"1.2\"}";
    return r;
}

PlacedStructure loaded(int count, int crafts_of_materials) {
    PlacedStructure s;
    s.id = 7;
    s.owner = 1;
    s.grade = int(ItemGrade::standard);
    s.pool = 1e6;
    s.factory = pistol_run(count);
    hopper_add(s.installation, "ore", 4.0 * crafts_of_materials);
    hopper_add(s.installation, "gas", 2.0 * crafts_of_materials);
    s.installation.running = true;
    return s;
}

void test_maths() {
    const StructureType t = factory_type();
    const int64_t hour = 3600, t0 = 1796169600;
    PlacedStructure s = loaded(10, 5);
    CHECK(near(factory_rate(t, s), 6, 1e-12) && factory_capacity(t, s.grade) == 50);
    s.grade = int(ItemGrade::exceptional);
    CHECK(near(factory_rate(t, s), 6 * 1.3, 1e-12) && factory_capacity(t, s.grade) == 65);
    s.marks = "{\"maker\":\"Kira\",\"factory\":\"1.25\"}";
    CHECK(near(factory_rate(t, s), 6 * 1.3 * master_planner_factory, 1e-12));
    s = loaded(10, 5);
    CHECK(factory_supplied_crafts(s) == 5 && factory_status(s, t, 10).empty());

    // Half an hour: 3 crafts, their materials gone.
    s.installation.harvested_at = t0;
    s.accrued_at = t0;
    run_factory(s, t, 10, t0 + hour / 2);
    CHECK(s.factory.made == 3 && factory_output_count(s) == 3 && factory_supplied_crafts(s) == 2);
    CHECK(near(hopper_amount(s.installation, "ore"), 8, 1e-9) && near(hopper_amount(s.installation, "gas"), 4, 1e-9));
    // Two hours on: out of materials at 5, a craft's time banked, no more.
    run_factory(s, t, 10, t0 + 2 * hour + hour / 2);
    CHECK(s.factory.made == 5 && factory_status(s, t, 10) == "Out of materials" && s.installation.running);
    CHECK(installation_warning(t, s, nullptr, t0) == "is waiting for materials for its run.");
    CHECK(s.factory.progress <= 1.0 + 1e-9);
    // Filled again: one at once, then on.
    hopper_add(s.installation, "ore", 400);
    hopper_add(s.installation, "gas", 200);
    run_factory(s, t, 10, t0 + 2 * hour + hour / 2);
    CHECK(s.factory.made == 6);
    run_factory(s, t, 10, t0 + 4 * hour);
    CHECK(s.factory.made == 10 && !s.installation.running && factory_status(s, t, 10) == "Run done");
    // Warned of at its owner's login while its goods wait (none: nothing to say).
    CHECK(installation_warning(t, s, nullptr, t0) ==
          std::format("has finished its run: {} waiting in its output hopper.", factory_output_count(s)));
    int sum = 0;
    for (const FactoryOutput& o : s.output) {
        sum += o.count;
        CHECK(o.item == "pistol" && o.mark == 3 && o.quantity == 1);
        CHECK((o.grade >= int(ItemGrade::exceptional)) == (o.json == pistol_run(1).json_top));
    }
    CHECK(sum == 10 && factory_output_count(s) == 10);

    // The same rolls however it's worked out: an hour at once, or a minute at a time.
    PlacedStructure a = loaded(30, 30), b = loaded(30, 30);
    a.installation.harvested_at = b.installation.harvested_at = t0;
    a.accrued_at = b.accrued_at = t0;
    run_factory(a, t, 10, t0 + 5 * hour);
    for (int64_t m = 60; m <= 5 * hour; m += 60) run_factory(b, t, 10, t0 + m);
    CHECK(a.factory.made == 30 && b.factory.made == 30 && a.output == b.output);

    // Decor's quality: each craft's own, in its grade's band.
    PlacedStructure chairs = loaded(30, 30);
    chairs.factory.quality = 0.8;
    chairs.installation.harvested_at = chairs.accrued_at = t0;
    run_factory(chairs, t, 10, t0 + 5 * hour);
    CHECK(chairs.factory.made == 30 && factory_output_count(chairs) == 30 && chairs.output.size() > 4);
    for (const FactoryOutput& o : chairs.output) {
        const int q = std::atoi(item_json_field(o.json, "quality").c_str());
        CHECK(q >= decor_quality(ItemGrade(o.grade), 0.8, 0) && q <= decor_quality(ItemGrade(o.grade), 0.8, 1));
    }

    // Its grades go by its odds.
    int by_grade[5] = {};
    for (int i = 0; i < 4000; ++i) {
        CraftPreview p;
        p.odds = pistol_run(1).odds;
        ++by_grade[int(CraftingBook::roll_craft_grade(p, factory_roll(99, i, 1)))];
    }
    CHECK(by_grade[0] > 850 && by_grade[0] < 1150 && by_grade[1] > 1800 && by_grade[1] < 2200);
    CHECK(by_grade[3] > 120 && by_grade[3] < 290);

    // Its output hopper full: it waits.
    PlacedStructure full = loaded(100, 100);
    full.installation.harvested_at = full.accrued_at = t0;
    run_factory(full, t, 10, t0 + 20 * hour);
    CHECK(full.factory.made == 50 && factory_status(full, t, 10) == "Output hopper full");
    CHECK(installation_warning(t, full, nullptr, t0) == "has stopped: its output hopper is full.");
    full.output.clear();
    run_factory(full, t, 10, t0 + 20 * hour);
    CHECK(full.factory.made == 51);  // (the banked craft)

    // Its maintenance runs out: it stops with it (2 hours paid for at 10 an hour).
    PlacedStructure poor = loaded(100, 100);
    poor.pool = 20;
    poor.installation.harvested_at = poor.accrued_at = t0;
    run_factory(poor, t, 10, t0 + 5 * hour);
    CHECK(poor.factory.made == 12);
    // Stopped: nothing more, and building: nothing.
    PlacedStructure stopped = loaded(10, 10);
    stopped.installation.running = false;
    stopped.installation.harvested_at = t0;
    run_factory(stopped, t, 10, t0 + hour);
    CHECK(stopped.factory.made == 0 && factory_status(stopped, t, 10) == "Stopped");
    CHECK(installation_warning(t, stopped, nullptr, t0).empty());  // (stopped by hand)
    PlacedStructure empty;
    CHECK(factory_status(empty, t, 10) == "Nothing loaded");

    // Modules: one set a craft from what it holds; out of them, it waits.
    PlacedStructure modded = loaded(10, 10);
    modded.factory.modules = {"mod_a", "mod_a", "mod_b"};
    modded.factory.module_stock = {{"mod_a", 1, 0, 1, "{}", 3}, {"mod_a", 2, 0, 1, "{}", 2}, {"mod_b", 1, 0, 1, "{}", 4}};
    CHECK(factory_supplied_crafts(modded) == 2 && factory_module_count(modded.factory, "mod_a") == 5);
    modded.installation.harvested_at = modded.accrued_at = t0;
    run_factory(modded, t, 10, t0 + hour);
    CHECK(modded.factory.made == 2 && factory_status(modded, t, 10) == "Out of modules");
    CHECK(installation_warning(t, modded, nullptr, t0) == "is waiting for modules for its run.");
    CHECK(factory_module_count(modded.factory, "mod_a") == 1 && factory_module_count(modded.factory, "mod_b") == 2);

    // A perk's extra: twice its copies, sometimes.
    PlacedStructure extra = loaded(200, 200);
    extra.factory.extra = 0.25;
    extra.factory.copies = 2;
    extra.installation.harvested_at = extra.accrued_at = t0;
    run_factory(extra, factory_type(), 10, t0 + 4 * hour);  // (24 crafts: 48 to 96 items; 50 fit)
    CHECK(extra.factory.made >= 13 && factory_output_count(extra) > 2 * extra.factory.made - 1 &&
          factory_output_count(extra) <= 50);
}

void test_text() {
    FactoryRun r = pistol_run(12);
    r.made = 4;
    r.progress = 0.375;
    r.extra = 0.25;
    r.copies = 2;
    r.quantity = 50;
    CHECK(parse_factory_run(factory_run_text(r)) == r);
    r.quality = 0.625;
    CHECK(parse_factory_run(factory_run_text(r)) == r);
    CHECK(factory_run_text(FactoryRun{}).empty() && parse_factory_run("") == FactoryRun{});
    r.modules = {"mod_a", "mod_a", "mod_b"};
    r.module_stock = {{"mod_a", 2, 0, 1, "{\"x\":\"1\"}", 3}, {"mod_b", 1, 0, 1, "{}", 1}};
    CHECK(parse_factory_run(factory_run_text(r)) == r);
    r.preset = "Tab\there";
    CHECK(parse_factory_run(factory_run_text(r)).preset == "Tab here");
    const std::vector<FactoryOutput> out = {{"pistol", 3, 2, 1, "{\"mods\":\"a,b\"}", 4}, {"ammo", 1, 0, 50, "{}", 2}};
    CHECK(parse_factory_output(factory_output_text(out)) == out);
    CHECK(parse_factory_output("junk\nmore\tjunk\n").empty());
}

void check_store(StructureStore& store) {
    PlacedStructure s = loaded(10, 3);
    s.id = 0;
    s.output = {{"pistol", 2, 3, 1, "{}", 5}};
    const StructureRecord made = store.create_structure({"Naboo", "factory_weapon", s});
    std::vector<StructureRecord> back = store.list_structures("Naboo");
    CHECK(back.size() == 1 && back[0].placed.factory == s.factory && back[0].placed.output == s.output);
    CHECK(back.size() == 1 && back[0].placed.installation.hopper == s.installation.hopper);
    StructureRecord r = made;
    r.placed.factory = {};
    r.placed.output.clear();
    store.save_structure(r);
    back = store.list_structures("Naboo");
    CHECK(back.size() == 1 && back[0].placed.factory.schematic.empty() && back[0].placed.output.empty());
    CHECK(store.remove_structure(made.placed.id) && store.list_structures("Naboo").empty());
}

void check_presets(CharacterStore& store) {
    const CharacterRecord who = store.create("Smith", {0, 0, 0}, 0);
    RecipePreset p{"Mk III pistols", "sch_pistol", {"ore", "gas"}, {"mod_a"}, 40, 3};
    store.save_preset(who.id, p);
    RecipePreset top{"Best", "sch_pistol", {"ore"}, {}, 0};
    store.save_preset(who.id, top);
    const std::vector<RecipePreset> back = store.list_presets(who.id);
    CHECK(back.size() == 2 && back[0] == p && back[1].mark == preset_top_mark);
}

void test_store() {
    MemoryCharacterStore memory;
    check_store(*memory.structures());
    check_presets(memory);
    const std::filesystem::path db = std::filesystem::temp_directory_path() / "swbfo_factory_test.db";
    std::filesystem::remove(db);
    {
        SqliteCharacterStore sqlite(db);
        check_store(*sqlite.structures());
        check_presets(sqlite);
    }
    {
        SqliteCharacterStore again(db);  // (its Mk column there already)
        const auto smith = again.find_by_name("Smith");
        CHECK(smith && again.list_presets(smith->id).size() == 2 && again.list_presets(smith->id)[0].mark == 3);
    }
    std::filesystem::remove(db);
}

void test_wire() {
    net::StructureReply m;
    m.serial = 3;
    m.ok = true;
    net::StructureDetail d;
    d.id = 9;
    d.type = "factory_weapon";
    d.status = "Out of materials";
    d.rate = 6;
    d.factory_preset = "Pistols";
    d.factory_schematic = "sch_pistol";
    d.factory_item = "pistol";
    d.factory_mark = 4;
    d.factory_count = 300;
    d.factory_made = 12;
    d.factory_supplied = 7;
    d.factory_progress = 0.5f;
    d.factory_odds = {0.1f, 0.5f, 0.3f, 0.1f};
    d.factory_materials = {{"ore", 4}, {"gas", 2}};
    d.factory_modules = {{"mod_a", 2, 7}, {"mod_b", 1, 3}};
    d.output = {{"pistol", 3, 4, 1, 2}, {"ammo", 1, 0, 50, 6}};
    d.output_capacity = 65;
    d.hopper = {{"ore", 16}};
    m.structures.push_back(d);
    CHECK(std::get<net::StructureReply>(net::decode(net::encode(m))) == m);
    const net::StructureRequest q{9, net::StructureRequest::factory_load, "Pistols", 20};
    CHECK(std::get<net::StructureRequest>(net::decode(net::encode(q))) == q);
    net::CraftingSync sync;
    sync.presets = {{"Mk III", "sch_pistol", {"ore"}, {"mod_a"}, 20, 3}, {"Top", "sch_pistol", {}, {}, 0}};
    CHECK(std::get<net::CraftingSync>(net::decode(net::encode(sync))).presets == sync.presets);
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
    book->add(factory_type());
    // A Weaponsmith's pistol any of them makes, and a Chef's dish.
    const SchematicDef* pistol = nullptr;
    const SchematicDef* dish = nullptr;
    for (const SchematicDef& s : crafting.schematics()) {
        const ItemDef* out = catalog.find(s.output_item);
        if (out == nullptr || s.blueprint || s.required_level > 10) continue;
        if (pistol == nullptr && s.profession == "weaponsmith" && s.group == "Pistols" && item_takes_marks(*out)) pistol = &s;
        if (dish == nullptr && s.profession == "chef") dish = &s;
    }
    CHECK(pistol != nullptr && dish != nullptr);
    if (pistol == nullptr || dish == nullptr) return;
    const Heightfield ground(129, 2, 0, 0, std::vector<float>(129 * 129, 5.0f));
    const Heightfield c_ground(129, 2, 0, 0, std::vector<float>(129 * 129, 5.0f));
    const World world(ground), c_world(c_ground);
    MemoryCharacterStore store;
    const CharacterRecord wex = store.create("Wex", {-128, 5, 100}, 0);
    store.save_professions(wex.id, std::vector<ProfessionProgress>{{"weaponsmith", professions.xp_for_level(50), 0},
                                                                   {"chef", professions.xp_for_level(10), 0}});
    // (Their licences: a level-1 perk each.)
    store.set_extra(wex.id, "perks:weaponsmith", "wsmith_thrifty_gunsmith");
    store.set_extra(wex.id, "perks:chef", "chef_fine_cooking");
    store.update_economy(wex.id, 100000, 0, 0, 0);
    const CharacterRecord pell = store.create("Pell", {-128, 5, 100}, 0);
    std::vector<MaterialStack> stocked;
    for (const ResourceDef& r : crafting.resources()) stocked.push_back({r.id, 100000});
    for (const ResourceDef& r : crafting.materials()) stocked.push_back({r.id, 100000});  // (creature classes, component batches)
    store.save_materials(wex.id, stocked);
    const ItemInstance deed = store.grant_item({0, wex.id, "deed_factory_weapon"});
    // A weapon augment, three of them: a pistol has sockets now, no module
    // slots (docs/AUGMENTS.md), so a preset's augment stays with her.
    const ItemDef* pistol_def = catalog.find(pistol->output_item);
    const ItemDef* module = nullptr;
    for (const ItemDef& def : catalog.all()) {
        if (module == nullptr && pistol_def != nullptr && def.kind == ItemKind::enhancement && !def.module_for.empty() &&
            module_fits(def, *pistol_def)) {
            module = &def;
        }
    }
    CHECK(module != nullptr && pistol->enhancement_slots == 0 && pistol->sockets);
    if (module == nullptr) return;
    for (int i = 0; i < 3; ++i) store.grant_item({0, wex.id, module->id});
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
    GameClient client(c_link, c_world, ClientConfig{.server = {1, 1}, .name = "Wex", .structures = book});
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
    const auto ask = [&](GameClient& who, uint8_t action, const std::string& text = {}, int64_t amount = 0,
                         uint64_t id = 0) {
        (void)who.take_structure_reply();
        who.structure_request(id, action, text, amount);
        run(0.5);
        return who.take_structure_reply();
    };

    client.place_structure(deed.id, {-128, 0, 150}, 0, false);  // (clear of the terminal's 30 m)
    run(1.0);
    const PlacedStructure* placed = nullptr;
    for (const PlacedStructure& s : server.structures()) {
        if (s.owner == wex.id) placed = &s;
    }
    CHECK(placed != nullptr);
    if (placed == nullptr) return;
    const uint64_t id = placed->id;
    clock += 11;
    run(1.5);
    using A = net::StructureRequest;
    std::optional<net::StructureReply> reply = ask(client, A::pay, {}, 1000, id);
    CHECK(reply && reply->ok);
    client.save_recipe_preset("Pistols", pistol->id, crafting.auto_fill(*pistol, stocked, AutoFillMode::best_stat), {}, 40);
    client.save_recipe_preset("Stew", dish->id, crafting.auto_fill(*dish, stocked, AutoFillMode::best_stat), {}, 0);
    client.save_recipe_preset("Modded", pistol->id, crafting.auto_fill(*pistol, stocked, AutoFillMode::best_stat),
                              {module->id}, 0, 3);
    run(0.5);

    // Nothing loaded: nothing to start; a Chef's dish isn't a weapon factory's; Pell can't load it.
    reply = ask(client, A::start, {}, 0, id);
    CHECK(reply && !reply->ok && reply->message.find("Load") != std::string::npos);
    reply = ask(client, A::factory_load, "Stew", 5, id);
    CHECK(reply && !reply->ok && reply->message.find("Food") != std::string::npos);
    reply = ask(pell_client, A::factory_load, "Pistols", 5, id);
    CHECK(reply && !reply->ok);

    // Loaded for 20: materials from her vault, at her top mark (Mk V at 50).
    const int64_t before = material_amount(*server.materials_of(client.entity_id()),
                                           crafting.auto_fill(*pistol, stocked, AutoFillMode::best_stat)[0]);
    reply = ask(client, A::factory_load, "Pistols", 20, id);
    CHECK(reply && reply->ok);
    if (!reply || reply->structures.empty()) return;
    const net::StructureDetail& d = reply->structures[0];
    CHECK(d.factory_preset == "Pistols" && d.factory_item == pistol->output_item && d.factory_count == 20);
    CHECK(d.factory_mark == 5 && d.factory_supplied == 20 && d.status == "Stopped" && near(d.rate, 6, 1e-6));
    CHECK(d.factory_odds[0] + d.factory_odds[1] + d.factory_odds[2] + d.factory_odds[3] > 0.99);
    const int64_t after = material_amount(*server.materials_of(client.entity_id()),
                                          crafting.auto_fill(*pistol, stocked, AutoFillMode::best_stat)[0]);
    CHECK(before - after >= 20 && !d.factory_materials.empty() && !d.hopper.empty());

    // Started: four hours by the clock, 20 made (24 crafts' time) and done.
    reply = ask(client, A::start, {}, 0, id);
    CHECK(reply && reply->ok);
    clock += 3600;
    reply = ask(client, A::info, {}, 0, id);
    CHECK(reply && !reply->structures.empty() && reply->structures[0].factory_made == 6);
    clock += 3 * 3600;
    reply = ask(client, A::info, {}, 0, id);
    CHECK(reply && !reply->structures.empty() && reply->structures[0].factory_made == 20 &&
          reply->structures[0].status == "Run done" && !reply->structures[0].running);
    int in_output = 0;
    if (reply && !reply->structures.empty()) {
        for (const auto& o : reply->structures[0].output) in_output += o.count;
    }
    CHECK(in_output == 20);

    // Redeeding waits for its output.
    reply = ask(client, A::redeed, {}, 0, id);
    CHECK(reply && !reply->ok && reply->message.find("output") != std::string::npos);

    // Pell from its Hopper list collects some (at the artisan terminal); Wex the rest.
    reply = ask(client, A::hopper_add, "Pell", 0, id);
    CHECK(reply && reply->ok);
    const size_t pell_before = pell_client.items().size();
    std::string first;
    if (reply && !reply->structures.empty() && !reply->structures[0].output.empty()) first = reply->structures[0].output[0].item;
    reply = ask(pell_client, A::collect, first, 0, id);
    CHECK(reply && reply->ok);
    run(1.0);
    CHECK(pell_client.items().size() > pell_before);
    // (Collecting an item takes all of it, every grade: nothing left for Wex.)
    reply = ask(client, A::collect, {}, 0, id);
    CHECK(reply && !reply->ok && reply->message.find("empty") != std::string::npos);
    int made_pistols = 0;
    int graded[5] = {};
    int socketed = 0;
    for (const GameClient* who : {&client, &pell_client}) {
        for (const ItemInstance& i : who->items()) {
            if (i.def_id != pistol->output_item) continue;
            ++made_pistols;
            ++graded[std::clamp(int(i.grade), 0, 4)];
            CHECK(i.mark == 5 && item_modules(i).empty() && item_sockets(i) <= max_sockets);
            socketed += item_sockets(i) > 0 ? 1 : 0;
            CHECK(item_json_field(i.color_json, "crafter") == std::to_string(wex.id));
        }
    }
    CHECK(made_pistols == 20);
    CHECK(graded[1] > 0 && graded[4] == 0);  // (rolled; never Legendary)
    // Sockets rolled as a hand craft's, at the preset's 40% focus (a third
    // or so with any): some, not all.
    CHECK(socketed > 0 && socketed < 20);
    reply = ask(client, A::collect, {}, 0, id);
    CHECK(reply && !reply->ok);

    // Unloaded (nothing left, its input spent), and redeeded.
    reply = ask(client, A::factory_unload, {}, 0, id);
    CHECK(reply && reply->ok);
    reply = ask(client, A::redeed, {}, 0, id);
    CHECK(reply && reply->ok);
    bool back = false;
    for (const ItemInstance& i : client.items()) back = back || i.def_id == "deed_factory_weapon";
    CHECK(back);

    // Loaded, then packed up by an admin with output in it: its items go to her.
    const ItemInstance* again = nullptr;
    for (const ItemInstance& i : client.items()) {
        if (i.def_id == "deed_factory_weapon") again = &i;
    }
    if (again == nullptr) return;
    client.place_structure(again->id, {-128, 0, 150}, 0, false);
    run(1.0);
    uint64_t id2 = 0;
    for (const PlacedStructure& s : server.structures()) {
        if (s.owner == wex.id) id2 = s.id;
    }
    CHECK(id2 != 0);
    clock += 11;
    run(1.5);
    CHECK(ask(client, A::pay, {}, 1000, id2)->ok);
    const auto modules_held = [&] {
        int n = 0;
        for (const ItemInstance& i : client.items()) n += i.def_id == module->id ? 1 : 0;
        return n;
    };
    // A preset's Mk: Mk III. Its augment isn't taken (a pistol has no module
    // slots: an augment goes in a socket by hand); all five supplied.
    reply = ask(client, A::factory_load, "Modded", 5, id2);
    CHECK(reply && reply->ok && !reply->structures.empty());
    if (!reply || reply->structures.empty()) return;
    const net::StructureDetail& m = reply->structures[0];
    CHECK(m.factory_mark == 3 && m.factory_supplied == 5 && m.factory_modules.empty());
    run(0.5);
    CHECK(modules_held() == 3);
    reply = ask(client, A::factory_unload, {}, 0, id2);
    CHECK(reply && reply->ok);
    run(0.5);
    CHECK(modules_held() == 3);
    // Two made: Mk III, no augment in them; her three still with her.
    CHECK(ask(client, A::factory_load, "Modded", 2, id2)->ok);
    CHECK(ask(client, A::start, {}, 0, id2)->ok);
    clock += 3600;
    reply = ask(client, A::info, {}, 0, id2);
    CHECK(reply && !reply->structures.empty() && reply->structures[0].factory_made == 2);
    CHECK(ask(client, A::collect, {}, 0, id2)->ok);
    run(1.0);
    int modded = 0;
    for (const ItemInstance& i : client.items()) {
        if (i.def_id == pistol->output_item && i.mark == 3) {
            ++modded;
            CHECK(item_modules(i).empty());
        }
    }
    CHECK(modded == 2 && modules_held() == 3);
    CHECK(ask(client, A::factory_load, "Pistols", 3, id2)->ok);
    CHECK(ask(client, A::start, {}, 0, id2)->ok);
    clock += 3600;
    const size_t held = client.items().size();
    CHECK(server.remove_structure(id2));
    run(1.0);
    CHECK(client.items().size() >= held + 3);  // (3 pistols and the deed)
}

// An Architect's Master Planner marks a factory's deed (and Production Line never doubles it).
void test_architect() {
    if (!std::filesystem::exists("game/items/swg_catalog.ini")) return;
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini");
    CraftingBook crafting;
    crafting.load_resources("game/crafting/resources.ini");
    crafting.load_schematics("game/crafting/schematics.ini");
    for (const char* id : {"weapon", "clothing", "food", "structure"}) {
        const SchematicDef* sch = crafting.find_schematic(std::string("sch_deed_factory_") + id);
        CHECK(sch != nullptr && sch->profession == "architect" && sch->blueprint && sch->required_level == 45);
    }
}

} // namespace

int main() {
    test_maths();
    test_text();
    test_store();
    test_wire();
    test_session();
    test_architect();
    return swbfo::test::finish("factory_test");
}
