// Stage 7 gathering, Material Vault, SQLite v6, and Unified Workbench crafting tests.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/crafting.h"
#include "swbfo/core/loot.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/server.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;

namespace {

std::filesystem::path repo_root() {
    auto p = std::filesystem::current_path();
    while (!p.empty() && !std::filesystem::exists(p / "game" / "crafting" / "resources.ini")) {
        auto parent = p.parent_path();
        if (parent == p) break;
        p = parent;
    }
    return p;
}

void test_crafting_book() {
    const auto root = repo_root();
    CraftingBook book;
    book.load_resources(root / "game" / "crafting" / "resources.ini");
    book.load_schematics(root / "game" / "crafting" / "schematics.ini");
    CHECK(book.resources().size() == 16);
    CHECK(book.schematics().size() > 300);  // the hand-written ones, and the families' (test_families)
    // Standard rounds are needed again (bug report 189): any licensed
    // Weaponsmith makes 200 from 2 reactive gas and 1 metal, no blueprint.
    const SchematicDef* std_ammo_sch = book.find_schematic("sch_ammo_tibanna_standard");
    CHECK(std_ammo_sch != nullptr && std_ammo_sch->output_count == 200 && std_ammo_sch->output_item == "ammo_tibanna_standard" &&
          std_ammo_sch->profession == "weaponsmith" && std_ammo_sch->required_level == 1 && !std_ammo_sch->blueprint &&
          std_ammo_sch->slots.size() == 2);
    const SchematicDef* burn_ammo_sch = book.find_schematic("sch_ammo_tibanna_burning");
    CHECK(burn_ammo_sch != nullptr && burn_ammo_sch->output_count == 100);

    CHECK(resource_category_label(ResourceCategory::mineral) == "Mineral");
    CHECK(resource_stat_label(ResourceStat::conductivity) == "Conductivity");

    const ScanResult scan = book.scan_terrain(ResourceCategory::mineral, -3520.0, -4790.0, 60.0, 17);
    CHECK(!scan.best_resource_id.empty());
    CHECK(!scan.best_resource_name.empty());
    CHECK(scan.concentration > 0.0 && scan.concentration <= 1.0);
    CHECK(scan.grid.size() == 17 * 17);

    const SchematicDef* pistol = book.find_schematic("sch_wp_pistol_d18");
    CHECK(pistol != nullptr);
    // (Its slots by type, docs/MATERIALS.md: metal, reactive gas, a power
    // handler and a barrel. The old Recharged Power Cell fills the handler's.)
    CHECK(pistol != nullptr && pistol->slots.size() == 4 && pistol->slots[0].type == "metal" &&
          pistol->slots[1].type == "gas_reactive" && pistol->slots[2].type == "blaster_power_handler" &&
          pistol->slots[3].type == "blaster_barrel" && pistol->slots[3].category == ResourceCategory::component);
    std::vector<MaterialStack> vault;
    for (const ResourceDef& r : book.resources()) {
        add_material(vault, r.id, 50);
    }
    add_material(vault, "cmp_blaster_barrel_q500", 50);
    const auto best_q = book.auto_fill(*pistol, vault, AutoFillMode::best_quality);
    const auto best_s = book.auto_fill(*pistol, vault, AutoFillMode::best_stat);
    const auto cheap = book.auto_fill(*pistol, vault, AutoFillMode::cheapest);
    for (const auto* got : {&best_q, &best_s, &cheap}) {
        CHECK(got->size() == 4 && std::none_of(got->begin(), got->end(), [](const std::string& s) { return s.empty(); }));
        CHECK(got->size() == 4 && (*got)[1] == "gas_tibanna_pocket" && (*got)[2] == "salv_power_cell" &&
              (*got)[3] == "cmp_blaster_barrel_q500");
    }
    {
        // What extraction gives is a class's material (gas_reactive_eleton,
        // not resources.ini's): auto-fill takes it, here into a sniper rifle's
        // reactive gas slot, where a static one too little for it is passed
        // over, and an inert gas never fits.
        const SchematicDef* sniper = book.find_schematic("sch_wp_rifle_dlt20a");
        CHECK(sniper != nullptr && sniper->slots.size() == 6);
        CHECK(sniper->slots[2].type == "gas_reactive" && sniper->slots[2].category == ResourceCategory::gas);
        std::vector<MaterialStack> mine;
        add_material(mine, "min_tatooine_durasteel", 21);
        add_material(mine, "crystalline_byrothsis", 9);
        add_material(mine, "gas_tibanna_pocket", 1);
        add_material(mine, "gas_inert_culsion", 90);
        add_material(mine, "gas_reactive_eleton", 31);
        add_material(mine, "cmp_blaster_power_handler_q650", 5);
        add_material(mine, "cmp_blaster_barrel_q500", 5);
        add_material(mine, "cmp_weapon_stock_q300", 5);
        for (const AutoFillMode m : {AutoFillMode::best_quality, AutoFillMode::best_stat, AutoFillMode::cheapest}) {
            const auto got = book.auto_fill(*sniper, mine, m);
            CHECK(got.size() == 6 && got[0] == "min_tatooine_durasteel" && got[1] == "crystalline_byrothsis" &&
                  got[2] == "gas_reactive_eleton" && got[3] == "cmp_blaster_power_handler_q650" &&
                  got[4] == "cmp_blaster_barrel_q500" && got[5] == "cmp_weapon_stock_q300");
        }
        const ResourceDef* eleton = book.find_resource("gas_reactive_eleton");
        CHECK(eleton != nullptr && eleton->category == ResourceCategory::gas);
    }

    const CraftPreview preview = book.preview_craft(*pistol, best_s, 1, 25, 65);
    CHECK(preview.material_score > 0.0 && preview.material_score <= 1.0);
    CHECK(std::abs(preview.material_mult - 6.85) < 1e-9);  // 1 + 9 x 65%
    {
        const ExperimentOdds& o = preview.odds;
        CHECK(std::abs(o.flawed + o.standard + o.fine + o.exceptional - 1.0) < 1e-9);
    }
    CHECK(CraftingBook::roll_craft_grade(preview, 0.0) == ItemGrade::exceptional);
    CHECK(CraftingBook::roll_craft_grade(preview, 0.999999) == ItemGrade::flawed);

    // Grade odds: a fresh crafter on average materials makes mostly Standard;
    // better materials, level, modules and focus each move them up; a master
    // with everything makes mostly Exceptional.
    {
        const ExperimentOdds fresh = CraftingBook::grade_odds(0.5, 1, 0, 0);
        CHECK(fresh.standard > fresh.flawed && fresh.standard > fresh.fine && fresh.exceptional < 0.05);
        const auto better = [&](const ExperimentOdds& o) { return o.exceptional > fresh.exceptional && o.flawed < fresh.flawed; };
        CHECK(better(CraftingBook::grade_odds(0.9, 1, 0, 0)));
        CHECK(better(CraftingBook::grade_odds(0.5, 60, 0, 0)));
        CHECK(better(CraftingBook::grade_odds(0.5, 1, 2, 0)));
        CHECK(better(CraftingBook::grade_odds(0.5, 1, 0, 100)));
        // A crafting perk's Experimentation moves them up; Masterwork doubles Exceptional.
        CHECK(better(CraftingBook::grade_odds(0.5, 1, 0, 0, 0.15)));
        const ExperimentOdds plain = CraftingBook::grade_odds(0.7, 50, 1, 50);
        const ExperimentOdds masterwork = CraftingBook::grade_odds(0.7, 50, 1, 50, 0.0, 2.0);
        CHECK(std::abs(masterwork.exceptional - 2.0 * plain.exceptional) < 1e-9);
        CHECK(std::abs(masterwork.flawed + masterwork.standard + masterwork.fine + masterwork.exceptional - 1.0) < 1e-9);
        const ExperimentOdds master = CraftingBook::grade_odds(0.9, 100, 2, 100);
        CHECK(master.exceptional > 0.6 && master.flawed < 0.01);
    }
    // Gear's grades (docs/AUGMENTS.md): Exceptional its own small roll, 0.8%
    // for a new crafter on average materials to 3.5% for a master on the best
    // with Masterwork, x sqrt(10) at full focus; modules count for nothing; Fine
    // tops out under 60%; plain crafts give more purples per material than focus.
    {
        const auto gear = [](double score, int level, int mods, int focus, double bonus = 0.0, double mw = 1.0) {
            return CraftingBook::grade_odds(score, level, mods, focus, bonus, mw, true);
        };
        const auto sum = [](const ExperimentOdds& o) { return o.flawed + o.standard + o.fine + o.exceptional; };
        const ExperimentOdds fresh = gear(0.5, 1, 0, 0);
        CHECK(std::abs(fresh.exceptional - 0.0082) < 1e-9 && std::abs(sum(fresh) - 1.0) < 1e-9);
        CHECK(fresh.standard > fresh.flawed && fresh.standard > fresh.fine);
        const ExperimentOdds best = gear(0.95, 100, 0, 0, 0.15, 2.0);
        CHECK(std::abs(best.exceptional - 2.0 * (0.004 + 0.012 * (0.7 * 0.95 + 0.3 + 0.15))) < 1e-9);
        CHECK(best.exceptional > 0.034 && best.exceptional < 0.035 && best.fine < 0.6);
        const ExperimentOdds focused = gear(0.95, 100, 0, 100, 0.15, 2.0);
        CHECK(std::abs(focused.exceptional - best.exceptional * std::sqrt(10.0)) < 1e-9 && focused.fine < 0.6);
        CHECK(best.exceptional / 1.0 > focused.exceptional / 10.0);  // (per material)
        CHECK(gear(0.5, 50, 2, 0) == gear(0.5, 50, 0, 0));
        CHECK(std::abs(sum(focused) - 1.0) < 1e-9);
        // Shield Specialist lifts Flawed to Standard and Standard to Fine, never into Exceptional.
        const ExperimentOdds raised = raise_grade_odds(best, 1, true);
        CHECK(raised.flawed == 0.0 && raised.exceptional == best.exceptional &&
              std::abs(raised.fine - (best.standard + best.fine)) < 1e-12);
    }
    // Augment sockets (docs/AUGMENTS.md): 84 / 10 / 5 / 1% at no focus, 3 at
    // full 20% (twice as many per material); 2 or more fewer per material with
    // focus; dropped gear half the no-focus odds.
    {
        const auto near = [](const std::array<double, 4>& a, std::array<double, 4> b, double eps = 1e-9) {
            for (size_t i = 0; i < 4; ++i) {
                if (std::abs(a[i] - b[i]) > eps) return false;
            }
            return true;
        };
        CHECK(near(socket_odds(0), {0.84, 0.10, 0.05, 0.01}));
        const std::array<double, 4> full = socket_odds(100);
        CHECK(near(full, {0.494, 0.081, 0.225, 0.200}, 0.002));
        CHECK(std::abs(full[0] + full[1] + full[2] + full[3] - 1.0) < 1e-9);
        CHECK(full[3] / 10.0 > 1.9 * socket_odds(0)[3] && (full[2] + full[3]) / 10.0 < 0.06);
        for (int f = 10; f <= 100; f += 10) {  // (3 sockets ever cheaper per material)
            CHECK(socket_odds(f)[3] / focus_material_mult(f) > socket_odds(f - 10)[3] / focus_material_mult(f - 10));
        }
        CHECK(near(socket_odds(0, 0.0, loot_socket_share), {0.92, 0.05, 0.025, 0.005}));
        CHECK(roll_sockets(socket_odds(0), 0.0) == 3 && roll_sockets(socket_odds(0), 0.0101) == 2 &&
              roll_sockets(socket_odds(0), 0.061) == 1 && roll_sockets(socket_odds(0), 0.161) == 0);
        // An item's sockets: its "sockets", and at least the modules crafted into it before.
        ItemInstance inst;
        inst.color_json = R"({"mods":"mod_precision_barrel,mod_heat_sink"})";
        CHECK(item_sockets(inst) == 2);
        inst.color_json = R"({"sockets":"3","mods":"mod_heat_sink"})";
        CHECK(item_sockets(inst) == 3 && item_sockets(ItemInstance{}) == 0);
        CHECK(sockets_json(2) == R"({"sockets":"2"})" && sockets_json(0) == "{}");
    }
    // Focus costs materials: up to 10x, on top of the mark's.
    CHECK(craft_material_amount(4, 0, 0) == 4 && craft_material_amount(4, 0, 100) == 40);
    CHECK(craft_material_amount(4, 2, 50) == 33);  // 6 at Mk II, x5.5
    CHECK(std::abs(focus_material_mult(150) - 10.0) < 1e-9);
    // ...and its experience grows with the materials it takes, after rounding
    // (the owner, 2027-01-01: "you shouldnt get less exp for using your mats
    // on experimentation instead of spamming"): 3 at Mk II is 5 plain, 28 at
    // 50% (27.5 rounded up), so 5.6x a plain craft's, not the 5.5 it was.
    CHECK(craft_material_amount(3, 2, 0) == 5 && craft_material_amount(3, 2, 50) == 28);
    CHECK(std::abs(craft_xp_material_mult(28, 5) - 5.6) < 1e-9);
    CHECK(craft_xp_material_mult(5, 5) == 1.0 && craft_xp_material_mult(4, 0) == 1.0);
    // Experience per material, at every focus, Mk and slot size, is a plain
    // craft's: N times the materials is N times the experience.
    for (int amount = 1; amount <= 12; ++amount) {
        for (int mark = 0; mark <= max_mark; ++mark) {
            const int plain = craft_material_amount(amount, mark, 0);
            const double per_plain = double(mark_craft_xp(264, mark)) / double(plain);
            for (int focus = 10; focus <= 100; focus += 10) {
                const int used = craft_material_amount(amount, mark, focus);
                const double xp = double(mark_craft_xp(264, mark)) * craft_xp_material_mult(used, plain);
                CHECK(std::abs(xp / double(used) - per_plain) < 1e-9);
            }
        }
    }

    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    const ItemDef* d18 = catalog.find("wp_pistol_d18");
    CHECK(d18 != nullptr);
    const auto salvage = book.salvage_yield(*d18, 10);
    CHECK(!salvage.materials.empty());
    CHECK(salvage.xp > 0);
}

void test_sqlite_v6_materials_and_presets() {
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_crafting_v6_test.sqlite";
    std::filesystem::remove(db_path);
    {
        SqliteCharacterStore store(db_path);
        const auto ch = store.create("Crafter", {0, 0, 0}, 0.0f);
        std::vector<MaterialStack> mats{{"res_durasteel", 42}, {"res_tibanna_gas", 15}, {"res_empty", 0}};
        store.save_materials(ch.id, mats);
        const auto loaded_mats = store.list_materials(ch.id);
        CHECK(loaded_mats.size() == 2);
        CHECK(material_amount(loaded_mats, "res_durasteel") == 42);
        CHECK(material_amount(loaded_mats, "res_tibanna_gas") == 15);

        RecipePreset preset;
        preset.name = "Militia D-18";
        preset.schematic_id = "sch_wp_pistol_d18";
        preset.resource_ids = {"res_durasteel", "res_tibanna_gas"};
        preset.enhancement_defs = {"mod_precision_barrel"};
        preset.exp_quality_pct = 75;
        store.save_preset(ch.id, preset);

        const auto presets = store.list_presets(ch.id);
        CHECK(presets.size() == 1);
        CHECK(presets[0] == preset);

        CHECK(store.delete_preset(ch.id, "Militia D-18"));
        CHECK(store.list_presets(ch.id).empty());
    }
    std::filesystem::remove(db_path);
}

void test_server_client_crafting_loopback() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_crafting_srv_test.sqlite";
    std::filesystem::remove(db_path);

    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook professions;
    professions.load(root / "game" / "professions" / "professions.ini");
    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");

    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    {
        SqliteCharacterStore store(db_path);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};

        ServerConfig config;
        config.catalog = &catalog;
        config.professions = &professions;
        config.crafting = &crafting;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        config.extract_time = 0.1;  // (the rules of extraction have their own test)
        config.extract_spacing = 0;

        GameServer server(srv_link, world, config, &store);
        server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff"});
        // At first only an Armor & Clothing station in reach (a weapon one far off).
        server.set_crafting(&crafting, {{"Armor & Clothing Crafting Station", {3, 0, 3}, 4.0, "clothing"},
                                        {"Weapon & Droid Crafting Station", {80, 0, 80}, 4.0, "weapon"}});

        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Artisan"});
        double now = 0.0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        CHECK(client.workbenches().size() == 2);
        CHECK(client.workbenches()[0].name == "Armor & Clothing Crafting Station");
        CHECK(client.workbenches()[0].kind == "clothing");
        // The stations' professions.
        CHECK(station_makes("weapon", "weaponsmith") && station_makes("weapon", "droid_engineer"));
        CHECK(!station_makes("weapon", "tailor") && !station_makes("clothing", "weaponsmith"));
        CHECK(station_makes("clothing", "armorsmith") && station_makes("food", "doctor"));
        CHECK(station_makes("structure", "architect") && station_makes("general", "chef"));
        CHECK(station_name(station_for("chef")) == "Food & Chemical Crafting Station");

        // Nothing is free (docs/PERKS.md): without Surveying learned, no extracting.
        client.gather_extract(ResourceCategory::mineral);
        run(0.5);
        CHECK(client.crafting().materials.empty());
        CHECK(client.player_status().notice.find("Learn Surveying") != std::string::npos);
        // The licences, from trainers: a level-1 perk each, free.
        server.set_vendors({{"Survey Trainer", "trainer", {0, 0, 0}, 4, "surveying,salvaging"},
                            {"Weaponsmith Trainer", "trainer", {0, 0, 0}, 4, "weaponsmith"}});
        for (const char* id : {"survey_quick_extraction", "salvage_tinkerer", "wsmith_weapon_experimentation"}) {
            client.service(net::ServiceRequest::learn_perk, id, 0, 0);
            run(0.3);
        }

        // Extract mineral + gas twice so we have plenty for a batch of 2 + 1 spare D-18 pistols.
        for (int i = 0; i < 3; ++i) {
            run(1.6);
            client.gather_extract(ResourceCategory::mineral);
            run(1.6);
            client.gather_extract(ResourceCategory::gas);
        }
        run(0.3);

        const auto& mats = client.crafting().materials;
        CHECK(!mats.empty());
        CHECK(profession_xp(client.professions().professions, "surveying") > 0);

        // Find extracted mineral & gas IDs in vault.
        std::string min_id, gas_id;
        for (const MaterialStack& st : mats) {
            const ResourceDef* r = crafting.find_resource(st.resource_id);
            if (r && r->category == ResourceCategory::mineral && st.amount >= 12) min_id = r->id;
            if (r && r->category == ResourceCategory::gas && st.amount >= 6) gas_id = r->id;
        }
        CHECK(!min_id.empty() && !gas_id.empty());
        // A D-18 takes metal, reactive gas and two components (docs/MATERIALS.md),
        // which a spawn may not be: the vault's given them.
        CHECK(server.give_materials_here(client.character_id(),
                                         {{"min_tatooine_durasteel", 30}, {"gas_tibanna_pocket", 10},
                                          {component_batch_id("blaster_power_handler", 500), 10},
                                          {component_batch_id("blaster_barrel", 500), 10}}));
        run(0.3);
        const std::vector<std::string> d18_fill{"min_tatooine_durasteel", "gas_tibanna_pocket",
                                                component_batch_id("blaster_power_handler", 500),
                                                component_batch_id("blaster_barrel", 500)};

        // Save and verify a RecipePreset.
        client.save_recipe_preset("CDEF Batch", "sch_wp_pistol_cdef", d18_fill, {}, 70);
        run(0.3);
        CHECK(client.crafting().presets.size() == 1);
        CHECK(client.crafting().presets[0].name == "CDEF Batch");

        // A pistol isn't made at an Armor & Clothing station...
        const size_t inv_before = client.items().size();
        client.craft_item("sch_wp_pistol_cdef", d18_fill, {}, 0, 3);
        run(0.4);
        CHECK(client.items().size() == inv_before);
        // ...but at a Weapon & Droid one: 3x CDEF Pistols (one to salvage).
        // Full focus would take 10x the materials, more than the vault holds.
        server.set_crafting(&crafting, {{"Weapon & Droid Crafting Station", {3, 0, 3}, 4.0, "weapon"}});
        client.craft_item("sch_wp_pistol_cdef", d18_fill, {}, 100, 3);
        run(0.4);
        CHECK(client.items().size() == inv_before);
        client.craft_item("sch_wp_pistol_cdef", d18_fill, {}, 0, 3);
        run(0.4);
        CHECK(client.items().size() == inv_before + 3);
        CHECK(profession_xp(client.professions().professions, "weaponsmith") >= 225);  // 3 x BaseXP 75, at least

        // Salvage the remaining crafted CDEF pistol.
        uint64_t spare_id = 0;
        for (const ItemInstance& inst : client.items()) {
            if (inst.def_id == "wp_pistol_cdef") {
                spare_id = inst.id;
                break;
            }
        }
        CHECK(spare_id != 0);
        client.salvage_item(spare_id);
        run(0.4);
        CHECK(client.items().size() == inv_before + 2);
        CHECK(profession_xp(client.professions().professions, "salvaging") > 0);

        // Salvaging is done at a station (bug report 191: the inventory's button
        // asks the same request): out of reach of every one, refused and told.
        server.set_crafting(&crafting, {{"Weapon & Droid Crafting Station", {80, 0, 80}, 4.0, "weapon"}});
        uint64_t far_id = 0;
        for (const ItemInstance& inst : client.items()) {
            if (inst.def_id == "wp_pistol_cdef") far_id = inst.id;
        }
        CHECK(far_id != 0);
        const size_t items_far = client.items().size();
        client.salvage_item(far_id);
        run(0.4);
        CHECK(client.items().size() == items_far);
        CHECK(client.player_status().notice.find("crafting station") != std::string::npos);
        // Back within reach of one (of any kind): it goes.
        server.set_crafting(&crafting, {{"Armor & Clothing Crafting Station", {3, 0, 3}, 4.0, "clothing"}});
        client.salvage_item(far_id);
        run(0.4);
        CHECK(client.items().size() == items_far - 1);

        // Delete the preset.
        client.delete_recipe_preset("CDEF Batch");
        run(0.3);
        CHECK(client.crafting().presets.empty());
    }
    std::filesystem::remove(db_path);
}

// docs/CRAFTING.md, Schematics: the families make everything a crafter makes,
// and nothing a quartermaster keeps.
void test_families() {
    const auto root = repo_root();
    CraftingBook book;
    book.load_resources(root / "game" / "crafting" / "resources.ini");
    book.load_schematics(root / "game" / "crafting" / "schematics.ini");
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    const auto made = [&](std::string_view item) {
        return std::any_of(book.schematics().begin(), book.schematics().end(),
                           [&](const SchematicDef& s) { return s.output_item == item; });
    };
    // Every neutral weapon but the trap (the scout's, later), the Zicx bug
    // bomb (Goru Rainstealer's quest's alone), the Mandalorian jetpack (the
    // Death Watch Bunker's forge's alone, docs/DUNGEONS.md E7) and the
    // vendors' and loot's medpacks ("supply_", a Doctor makes their own) and
    // lightsabers (the Force profession builds those, docs/JEDI.md J3d);
    // every Tailor's piece; every vehicle and Deflector Shield.
    for (const ItemDef& def : catalog.all()) {
        if (def.kind == ItemKind::weapon && def.faction == "neutral" && def.id != "wp_trap_laser" &&
            def.id != "wp_grenade_zicx" && def.id != "wp_dwb_mandalorian_jetpack" && !def.id.starts_with("supply_") &&
            def.archetype != WeaponArchetype::lightsaber) {
            CHECK(made(def.id));
        }
        if (def.kind == ItemKind::clothing && def.faction == "neutral" && def.id != "cloth_backpack_lok_revenant" &&
            def.id != "dwb_augmented_rebreather" && !def.id.starts_with("q_")) {
            CHECK(made(def.id));  // (but a collection's reward, and quests' own: Rebreather, Legacy)
        }
        if (def.kind == ItemKind::vehicle || (def.kind == ItemKind::deflector_shield && def.faction == "neutral")) {
            CHECK(made(def.id));
        }
        if (def.kind == ItemKind::bodysuit) CHECK(!made(def.id));  // (the quartermasters')
    }
    CHECK(!made("wp_trap_laser"));
    // Every armor set is crafted from its blueprint (the basics from level 1,
    // Empire's three and Rebellion's three from their faction quartermasters,
    // Katarn from Dearic, R.I.S. from Dantooine, Bounty Hunter from Jabba's).
    CHECK(made("armor_padded_gloves") && made("armor_ubese_helmet") && made("armor_mandalorian_boots"));
    CHECK(made("armor_stormtrooper_chest") && made("armor_scout_trooper_belt") && made("armor_shocktrooper_helmet"));
    CHECK(made("armor_marine_chest") && made("armor_marine_chest_rebel") && made("armor_rebel_battle_chest") &&
          made("armor_rebel_assault_boots"));
    CHECK(made("armor_katarn_chest") && made("armor_bounty_hunter_chest") && made("armor_composite_chest"));

    // A family's schematic: its group, level and recipe; a piece costs its
    // slot's share of a chest's.
    const SchematicDef* chest = book.find_schematic("sch_armor_bone_chest");
    const SchematicDef* gloves = book.find_schematic("sch_armor_bone_gloves");
    CHECK(chest && gloves && chest->group == "Medium Armor" && chest->profession == "armorsmith");
    // (Gear rolls augment sockets and takes no modules: docs/AUGMENTS.md.)
    CHECK(chest->required_level == 1 && chest->enhancement_slots == 0 && chest->sockets && chest->marks);
    // (Bone's own recipe, docs/MATERIALS.md: bone, hide, metal, polymer, bone segments, a panel, a kinetic layer.)
    CHECK(chest->slots.size() == 7 && chest->slots[0].type == "bone" && chest->slots[0].amount == 6);
    CHECK(chest->slots[4].type == "bone_segment" && gloves->slots[0].amount >= 1 && gloves->slots[0].amount < 6);
    const SchematicDef* shirt = book.find_schematic("sch_cloth_shirt_s04");
    CHECK(shirt && shirt->group == "Shirts" && shirt->profession == "tailor" && !shirt->marks && !shirt->sockets);
    CHECK(book.find_schematic("sch_cloth_shirt_tunic")->enhancement_slots == 1);  // (a Stim Additive's, for its grade)
    const SchematicDef* speeder = book.find_schematic("sch_vehicle_speeder_bike");
    CHECK(speeder && speeder->profession == "shipwright" && !speeder->marks && speeder->required_level == 1);
    CHECK(book.find_schematic("sch_vehicle_landspeeder_x34")->required_level == 25);
    CHECK(book.find_schematic("sch_vehicle_barc_speeder")->required_level == 50);
    CHECK(station_for("shipwright") == "structure" && !station_makes("weapon", "shipwright"));
    // A speeder's grade is its hull's; bought or dropped, it's Standard.
    CHECK(item_takes_grade(*catalog.find("vehicle_speeder_bike")) && crafted_grade_only(*catalog.find("vehicle_speeder_bike")));
    CHECK(vehicle_hull_factor(ItemGrade::standard) == 1.0 && vehicle_hull_factor(ItemGrade::exceptional) < 0.87 &&
          vehicle_hull_factor(ItemGrade::flawed) > 1.08);
    CHECK(book.find_schematic("sch_mount_bantha")->profession == "bio_engineer");
    // A hand-written one keeps its own id and recipe, with a group.
    const SchematicDef* d18 = book.find_schematic("sch_wp_pistol_d18");
    CHECK(d18 && d18->group == "Pistols" && d18->marks && book.find_schematic("sch_wp_pistol_d18") == d18);

    // Mk tiers: up to the crafter's level's, more materials the higher.
    CHECK(craft_max_mark(1) == 0 && craft_max_mark(19) == 1 && craft_max_mark(100) == max_mark);
    CHECK(mark_material_amount(4, 0) == 4 && mark_material_amount(4, 2) == 6 && mark_material_amount(5, 10) == 18);
    CHECK(mark_craft_xp(100, 10) == 350 && mark_craft_xp(100, 1) == 125);  // (0.25 a Mk since 2026-12-22)
    std::vector<MaterialStack> some;
    for (const ResourceDef& r : book.resources()) add_material(some, r.id, 5);
    CHECK(!book.auto_fill(*d18, some, AutoFillMode::best_stat, 0)[0].empty());
    CHECK(book.auto_fill(*d18, some, AutoFillMode::best_stat, max_mark)[0].empty());  // 3 metal a pistol, x3.6 at Mk X

    // Dyes: a model's customization values.
    CHECK(dye_values_ok("") && dye_values_ok("index_color_1=12") && dye_values_ok("index_color_1=0&/shared_owner/x=255"));
    CHECK(!dye_values_ok("index_color_1") && !dye_values_ok("a=256") && !dye_values_ok("A=1") && !dye_values_ok("a=1&"));
    CHECK(!dye_values_ok("a=1&b=1&c=1&d=1&e=1&f=1&g=1") && !dye_values_ok("a=\"1"));
}

// docs/CRAFTING.md, Levels and Blueprints: weapons and armor aren't gated by
// level (medicine is, medpacks too); a schematic or some of a family can wait
// behind a blueprint.
void test_blueprints() {
    const auto root = repo_root();
    CraftingBook real;
    real.load_resources(root / "game" / "crafting" / "resources.ini");
    real.load_schematics(root / "game" / "crafting" / "schematics.ini");
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    // Every weaponsmith's and armorsmith's weapon, armor and shield is a
    // blueprint but the basics: one in each crafting group, the same that
    // gear vendors sell. Each blueprint is taught by exactly one city's (or
    // guild's, or faction's) quartermaster's blueprint item (docs/CRAFTING.md).
    std::map<std::string, int> taught_by;
    std::map<std::string, std::string> taught_town;  // (the last blueprint's)
    for (const ItemDef& def : catalog.all()) {
        // (Dye Formulas teach colors, and some only drop: test_dyes in loot_test.)
        if (def.teaches.empty() || def.teaches.starts_with(dye_learned_prefix)) continue;
        CHECK(def.kind == ItemKind::supply && !gear_vendor_sells(def));
        // (A quest's blueprint, quest_*, is granted, never sold: THEMEPARKS.md T8b;
        // nor is Force garb's, which only drops: docs/TAILORING.md; nor one that
        // only drops: docs/BLUEPRINT_SOURCES.md.)
        CHECK(def.id.starts_with("quest_") || is_force_garb_blueprint(def) || def.drop_only ||
              (def.town.empty() ? def.cost_faction_points > 0 : def.cost_credits > 0));
        for (const std::string& id : blueprint_teaches(def)) {
            ++taught_by[id];
            taught_town[id] = def.town;
        }
    }
    std::map<std::string, int> basics_in;  // crafting group -> its basics (an armor set's pieces count once)
    int architect_made = 0;
    int species_clothing = 0;
    std::set<std::string> basic_sets;
    for (const SchematicDef& s : real.schematics()) {
        const ItemDef* out = catalog.find(s.output_item);
        const bool medicine = out != nullptr && out->archetype == WeaponArchetype::medpack;
        if (out != nullptr && !medicine && (out->kind == ItemKind::weapon || out->kind == ItemKind::armor ||
                                            out->kind == ItemKind::deflector_shield)) {
            CHECK(s.required_level == 1);
        }
        const bool smith = s.profession == "weaponsmith" || s.profession == "armorsmith";
        // A Wookiee's or an Ithorian's own clothing is a Tailor's blueprint,
        // but for their starter clothes, which any Tailor makes (and gear
        // vendors sell).
        if (out != nullptr && out->kind == ItemKind::clothing && !out->species.empty()) {
            const std::vector<std::string_view> kit = starter_clothes(out->species.front());
            const bool starter = std::find(kit.begin(), kit.end(), out->id) != kit.end();
            CHECK(s.profession == "tailor" && s.blueprint == !starter && out->blueprint_taught == !starter);
            CHECK(gear_vendor_sells(*out) == starter);
            if (s.blueprint && taught_by[s.id] != 1) {
                std::printf("%s is taught by %d blueprints\n", s.id.c_str(), taught_by[s.id]);
            }
            CHECK(!s.blueprint || taught_by[s.id] == 1);
            ++species_clothing;
            continue;
        }
        // Force garb (docs/TAILORING.md): a Tailor's blueprint, each taught by
        // one blueprint that only drops.
        if (out != nullptr && out->garb_line == "force") {
            CHECK(s.profession == "tailor" && s.blueprint && taught_by[s.id] == 1 && out->blueprint_taught);
            continue;
        }
        // A quest's part (the Witches' altar parts, docs/THEMEPARKS.md T8b): a
        // blueprint, taught only by the item the quest grants, never sold.
        if (out != nullptr && out->kind == ItemKind::quest) {
            CHECK(s.blueprint);
            continue;
        }
        // An Architect's deeds and furniture (docs/HOUSING.md, Part 5): what's
        // generic is learned by level (the generic houses, furniture with no
        // place in its name or theme of its own, and the core industry, late);
        // the rest are blueprints, each taught at one place. No quartermaster
        // sells a finished deed or piece of furniture. Graded only where it
        // has a job.
        if (s.profession == "architect" && out != nullptr &&
            (out->kind == ItemKind::deed || out->kind == ItemKind::decor)) {
            if (s.blueprint != (taught_by[s.id] == 1)) {
                std::printf("%s: blueprint %d, taught by %d\n", s.id.c_str(), int(s.blueprint), taught_by[s.id]);
            }
            CHECK(s.blueprint == (taught_by[s.id] == 1));
            CHECK(out->blueprint_taught == s.blueprint);
            if (!out->offers.empty()) std::printf("%s is sold finished\n", out->id.c_str());
            CHECK(out->offers.empty());
            const bool industry = id_glob_match("deed_harvester_*", out->id) ||
                                  id_glob_match("deed_generator_*", out->id) ||
                                  out->id == "decor_network_terminal" || out->id == "decor_vendor_terminal";
            if (industry) CHECK(!s.blueprint && s.required_level >= 30);
            const bool generic = id_glob_match("deed_house_generic_*", out->id) ||
                                 id_glob_match("deed_guildhall_generic_*", out->id) ||
                                 id_glob_match("deed_merchant_tent_*", out->id) ||
                                 id_glob_match("decor_all_bed_*_s1", out->id) ||
                                 id_glob_match("decor_all_chair_*_s1", out->id) || id_glob_match("decor_plain_*", out->id);
            if (generic && s.blueprint) std::printf("%s is generic, and a blueprint\n", s.id.c_str());
            if (generic) CHECK(!s.blueprint);
            // Another look at the same furniture (docs/BLUEPRINT_SOURCES.md):
            // a style set's blueprint, Theed's Elegant or the Rustic that drops.
            const bool style = id_glob_match("decor_cheap_*", out->id) || id_glob_match("decor_elegant_*", out->id) ||
                               id_glob_match("decor_all_bed_*_s2", out->id) ||
                               id_glob_match("decor_all_chair_*_s2", out->id);
            if (style) CHECK(s.blueprint);
            // A place in a piece's name: that place's quartermaster's (a planet's
            // at its capital-ish town).
            for (const auto& [place, town] : {std::pair{"'Theed'", "theed"}, {"'Bestine'", "bestine"},
                                              {"'Dearic'", "dearic"}, {"'Restuss'", "restuss"},
                                              {"'Coronet'", "coronet"}, {"'Tatooine'", "mos_eisley"},
                                              {"'Naboo'", "theed"}, {"'Corellia'", "coronet"}}) {
                if (s.name.find(place) == std::string::npos) continue;
                if (taught_town[s.id] != town) {
                    std::printf("%s (%s) is taught at %s\n", s.id.c_str(), s.name.c_str(), taught_town[s.id].c_str());
                }
                CHECK(s.blueprint && taught_town[s.id] == town);
            }
            CHECK(item_takes_grade(*out) == (out->kind == ItemKind::deed || is_graded_decor(*out) || item_takes_quality(*out)));
            ++architect_made;
            continue;
        }
        if (out == nullptr || !smith || !is_smith_gear(*out)) {
            // (A Tailor's style sets, docs/BLUEPRINT_SOURCES.md, and a Shipwright's
            // heavy Galaxies chassis, docs/SHIPS.md Part 7: one blueprint each.)
            const bool may_be_blueprint =
                s.profession == "tailor" ||
                (s.profession == "shipwright" && out != nullptr &&
                 (out->kind == ItemKind::ship_chassis || out->kind == ItemKind::ship_part ||
                  out->kind == ItemKind::vehicle)) ||
                (out != nullptr && (out->kind == ItemKind::enhancement || out->kind == ItemKind::ammo));
            if (s.blueprint && (!may_be_blueprint || taught_by[s.id] != 1)) {
                std::printf("%s (%s) is a blueprint, taught by %d\n", s.id.c_str(), s.profession.c_str(), taught_by[s.id]);
            }
            CHECK(!s.blueprint || (may_be_blueprint && taught_by[s.id] == 1));
            continue;
        }
        CHECK(s.blueprint == !out->basic);
        CHECK(gear_vendor_sells(*out) == (out->basic && out->cost_credits > 0));
        if (s.blueprint) {
            if (taught_by[s.id] != 1) std::printf("%s is taught by %d blueprints\n", s.id.c_str(), taught_by[s.id]);
            CHECK(taught_by[s.id] == 1);
        } else if (out->kind == ItemKind::armor) {
            const std::string set = out->id.substr(0, out->id.rfind('_'));
            if (basic_sets.insert(set).second) ++basics_in[s.group];
        } else {
            ++basics_in[s.group];
        }
    }
    for (const char* group : {"Pistols", "Carbines", "Rifles", "Scatterguns", "Sniper Rifles", "Melee Weapons",
                              "Two-Handed Melee", "Beams & Flamers", "Heavy Weapons", "Grenades & Mines", "Light Armor",
                              "Medium Armor", "Heavy Armor", "Deflector Shields"}) {
        if (basics_in[group] != 1) std::printf("%s has %d basics\n", group, basics_in[group]);
        CHECK(basics_in[group] == 1);
    }
    CHECK(species_clothing == 120);  // (4 starter pieces and 116 from blueprints)
    // Every deed (the factories' since H7) and every piece of furniture but
    // Kashyyyk's rewards, the Legacy eggs, the themeparks' rewards (Hero of
    // Tatooine's Marks) and a vendor's other looks (an owner's choice at the
    // vendor, after H9) is an Architect's.
    int deeds_and_decor = 0;
    for (const ItemDef& def : catalog.all()) {
        if (def.kind != ItemKind::deed && def.kind != ItemKind::decor) continue;
        const bool none = def.id.starts_with("decor_ep3_") || def.id.starts_with("decor_legacy_") || def.id.starts_with("decor_themepark_") ||
                          def.id.starts_with("decor_vendor_terminal_");
        const SchematicDef* sch = real.find_schematic("sch_" + def.id);
        if ((sch != nullptr) == none) std::printf("%s: schematic %d\n", def.id.c_str(), int(sch != nullptr));
        CHECK((sch != nullptr) != none);
        if (sch != nullptr) CHECK(sch->profession == "architect");
        deeds_and_decor += none ? 0 : 1;
    }
    CHECK(architect_made == deeds_and_decor && architect_made > 300);
    if (const ItemDef* robe = catalog.find("bp_wookiee_life_day_robe")) {
        CHECK(robe->town == "dathomir_trade_outpost" && blueprint_teaches(*robe).size() == 1);
    } else {
        CHECK(false);
    }
    // Finished gear (docs/CRAFTING.md, Finished gear): every weapon, armor
    // piece and Deflector Shield a quartermaster's blueprint teaches is sold
    // by that quartermaster too; clothing and decor aren't, nor what a
    // blueprint that only drops teaches (docs/BLUEPRINT_SOURCES.md: one source).
    {
        std::map<std::string, const ItemDef*> teacher;
        for (const ItemDef& def : catalog.all()) {
            for (const std::string& sid : blueprint_teaches(def)) teacher[sid] = &def;
        }
        int sold_finished = 0, drop_only = 0;
        for (const ItemDef& def : catalog.all()) {
            const bool combat = def.kind == ItemKind::weapon || def.kind == ItemKind::armor ||
                                def.kind == ItemKind::deflector_shield;
            const auto by = teacher.find("sch_" + def.id);
            if (def.blueprint_taught && combat && by != teacher.end() && by->second->drop_only) {
                CHECK(def.sold_with_blueprint.empty());
                ++drop_only;
                continue;
            }
            if (!def.blueprint_taught || !combat) {
                CHECK(def.sold_with_blueprint.empty());
                continue;
            }
            const ItemDef* bp = catalog.find(def.sold_with_blueprint);
            const std::vector<std::string> taught = bp ? blueprint_teaches(*bp) : std::vector<std::string>{};
            CHECK(bp != nullptr && std::find(taught.begin(), taught.end(), "sch_" + def.id) != taught.end());
            if (bp != nullptr) {
                // Dearer at a higher Mk, never free.
                CHECK(quartermaster_gear_cost(*bp, 0) >= 10 &&
                      quartermaster_gear_cost(*bp, max_mark) > quartermaster_gear_cost(*bp, 0));
            }
            ++sold_finished;
        }
        std::printf("finished gear: %d sold, %d only from drop-only blueprints\n", sold_finished, drop_only);
        CHECK(sold_finished > 300 && drop_only > 20);
        // The Mk goes by the buyer's level in the item's profession (Mk V at 50-59).
        ProfessionBook professions;
        professions.load(root / "game" / "professions" / "professions.ini");
        const ItemDef& dh17 = *catalog.find("wp_pistol_dh17");
        const std::vector<ProfessionProgress> pistoleer{{"pistols", professions.xp_for_level(57)}};
        CHECK(quartermaster_gear_mark(professions, dh17, pistoleer) == 5);
        CHECK(quartermaster_gear_mark(professions, dh17, {}) == 0);
        // Mk X: twice Mk 0's (each rounded to 10).
        const ItemDef& corsec = *catalog.find("bp_wp_pistol_scout_corsec");
        CHECK(std::abs(quartermaster_gear_cost(corsec, max_mark) - 2 * quartermaster_gear_cost(corsec, 0)) <= 10);
    }
    // Katarn is Dearic's (Talus) blueprint, no longer sold on generic gear vendors.
    const ItemDef* katarn = catalog.find("armor_katarn_chest");
    const ItemDef* katarn_bp = catalog.find("bp_armor_katarn");
    CHECK(katarn != nullptr && katarn->blueprint_taught && !gear_vendor_sells(*katarn));
    CHECK(katarn_bp != nullptr && katarn_bp->town == "dearic" && blueprint_teaches(*katarn_bp).size() == 8);
    // A whole set from one blueprint.
    const ItemDef* ubese = catalog.find("bp_armor_ubese");
    CHECK(ubese != nullptr && ubese->town == "coronet" && blueprint_teaches(*ubese).size() >= 6 &&
          ubese->cost_credits == city_blueprint_cost(ubese->required_rank, true));
    // The Imperial quartermaster's: the trooper sets' blueprints, whole, for
    // Faction Points; their pieces aren't sold.
    for (const std::string set : {"stormtrooper", "scout_trooper", "shocktrooper"}) {
        const ItemDef* bp = catalog.find("bp_armor_" + set);
        CHECK(bp != nullptr && bp->faction == "empire" && bp->town.empty() && bp->cost_faction_points > 0 &&
              bp->cost_credits == 0 && blueprint_teaches(*bp).size() == 8);
        for (const char* slot : {"helmet", "chest", "boots"}) {
            const ItemDef* piece = catalog.find("armor_" + set + "_" + slot);
            CHECK(piece != nullptr && piece->cost_faction_points == 0 && piece->blueprint_taught);
        }
    }
    // The Rebel quartermaster's: Marine (light, 8 pieces incl. Rebel chest),
    // Battle (medium, 7) and Assault (heavy, 7).
    for (const auto& [set, pieces] : std::vector<std::pair<std::string, size_t>>{
             {"marine", 8}, {"rebel_battle", 7}, {"rebel_assault", 7}}) {
        const ItemDef* bp = catalog.find("bp_armor_" + set);
        CHECK(bp != nullptr && bp->faction == "rebellion" && bp->town.empty() && bp->cost_faction_points > 0 &&
              bp->cost_credits == 0 && blueprint_teaches(*bp).size() == pieces);
        for (const char* slot : {"helmet", "chest", "boots"}) {
            const ItemDef* piece = catalog.find("armor_" + set + "_" + slot);
            CHECK(piece != nullptr && piece->cost_faction_points == 0 && piece->blueprint_taught);
        }
    }
    // A blueprint's name says it is one.
    CHECK(catalog.find("bp_armor_scout_trooper")->display_name == "Blueprint: Scout Trooper Armor");
    for (const ItemDef& d : catalog.all()) {
        // (A Dye Formula teaches a dye color, not a schematic: it is named for that.)
        if (!d.teaches.empty() && !d.teaches.starts_with(dye_learned_prefix) &&
            !d.display_name.starts_with("Blueprint: ")) {
            std::printf("%s is named %s\n", d.id.c_str(), d.display_name.c_str());
            CHECK(false);
        }
    }

    CraftingBook book;
    book.load_resources(root / "game" / "crafting" / "resources.ini");
    book.parse_schematics(Ini::parse("[schematic]\nId = sch_secret\nName = Secret\nOutput = wp_pistol_dh17\n"
                                     "Blueprint = yes\nSlot = mineral 2\n"
                                     "[schematic]\nId = sch_open\nName = Open\nOutput = wp_pistol_d18\nSlot = mineral 2\n"
                                     "[family]\nGroup = Carbines\nKind = weapon\nArchetype = carbine_burst\n"
                                     "BlueprintMatch = wp_rifle_e11*\nSlot = mineral 4\n"),
                          "test", &catalog);
    CHECK(book.find_schematic("sch_secret") && book.find_schematic("sch_secret")->blueprint);
    CHECK(book.find_schematic("sch_open") && !book.find_schematic("sch_open")->blueprint);
    size_t hidden = 0, open = 0;
    for (const SchematicDef& s : book.schematics()) {
        if (s.group != "Carbines") continue;  // (the E-11 is a carbine)
        // (A carbine a catalog blueprint teaches is hidden too, BlueprintMatch or not.)
        if (s.output_item.starts_with("wp_rifle_e11")) CHECK(s.blueprint);
        (s.blueprint ? hidden : open) += 1;
    }
    CHECK(hidden >= 1 && open >= 1);

    // A blueprint item: a supply that Teaches.
    std::filesystem::path cat_file = std::filesystem::temp_directory_path() / "swbfo_blueprint_catalog.ini";
    {
        std::FILE* f = std::fopen(cat_file.string().c_str(), "wb");
        std::fputs("[item]\nId = bp_secret\nName = Blueprint: Secret\nKind = supply\nTeaches = sch_secret\n", f);
        std::fclose(f);
    }
    ItemCatalog small;
    small.load(cat_file);
    CHECK(small.find("bp_secret") && small.find("bp_secret")->teaches == "sch_secret");
    std::filesystem::remove(cat_file);

    // docs/BLUEPRINT_SOURCES.md: the style sets everyone knew until
    // 2026-12-21 are blueprints now (Theed's Elegant furniture), hidden
    // until learned; a crafter with levels in the profession keeps those
    // up to their level, once, and someone with none gets none.
    const ItemDef* elegant = catalog.find("bp_decor_elegant");
    CHECK(elegant != nullptr && elegant->grandfather && elegant->town == "theed");
    if (elegant != nullptr) {
        const std::vector<std::string> taught = blueprint_teaches(*elegant);
        CHECK(taught.size() >= 5);
        for (const std::string& id : taught) {
            const SchematicDef* s = real.find_schematic(id);
            CHECK(s != nullptr && s->blueprint && s->profession == "architect");
        }
        const auto architect_at = [](int level) {
            return [level](std::string_view prof) { return prof == "architect" ? level : 0; };
        };
        const std::vector<std::string> none;
        const std::vector<std::string> kept = grandfathered_schematics(catalog, real, none, architect_at(100));
        for (const std::string& id : taught) CHECK(std::find(kept.begin(), kept.end(), id) != kept.end());
        CHECK(grandfathered_schematics(catalog, real, none, architect_at(0)).empty());
        // (Nothing twice: what they know already isn't given again.)
        const std::vector<std::string> again = grandfathered_schematics(catalog, real, kept, architect_at(100));
        CHECK(again.empty());
        // A tailor's sets aren't an architect's.
        const ItemDef* formal = catalog.find("bp_cloth_formal");
        CHECK(formal != nullptr && formal->grandfather);
        if (formal != nullptr) {
            for (const std::string& id : blueprint_teaches(*formal)) {
                CHECK(std::find(kept.begin(), kept.end(), id) == kept.end());
            }
        }
    }
    // A blueprint that only drops is no quartermaster's, and sells no finished gear.
    const ItemDef* mandalorian = catalog.find("bp_armor_mandalorian");
    CHECK(mandalorian != nullptr && mandalorian->drop_only && mandalorian->town.empty());
    const ItemDef* mando_chest = catalog.find("armor_mandalorian_chest");
    CHECK(mando_chest != nullptr && mando_chest->blueprint_taught && mando_chest->sold_with_blueprint.empty());
}

// docs/BLUEPRINT_SOURCES.md: at a character's first login since the style
// sets went behind blueprints, a crafter keeps the ones they could make
// (their profession's level), once; learned blueprints stay as they are.
void test_grandfathered_login() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook professions;
    professions.load(root / "game" / "professions" / "professions.ini");
    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");
    const ItemDef* formal = catalog.find("bp_cloth_formal");
    const ItemDef* elegant = catalog.find("bp_decor_elegant");
    CHECK(formal != nullptr && elegant != nullptr);
    if (formal == nullptr || elegant == nullptr) return;

    Heightfield ground{65, 2.0, -64, -64, std::vector<float>(65 * 65, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord seam = store.create("Seam", {0, 0, 0}, 0);
    store.save_professions(seam.id, std::vector<ProfessionProgress>{{"tailor", professions.xp_for_level(12), 0}});
    store.set_extra(seam.id, "blueprints", "sch_wp_pistol_dh17");
    store.create("Novice", {0, 0, 0}, 0);
    net::LoopbackHub links;
    net::LoopbackLink srv_link{links, {1, 1}}, seam_link{links, {2, 1}}, novice_link{links, {3, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.crafting = &crafting;
    config.pvp_enabled = false;
    GameServer server(srv_link, world, config, &store);
    server.set_crafting(&crafting, {{"Crafting Station", {3, 0, 3}, 4.0, "general"}});
    GameClient seam_client(seam_link, world, ClientConfig{.server = {1, 1}, .name = "Seam"});
    GameClient novice_client(novice_link, world, ClientConfig{.server = {1, 1}, .name = "Novice"});
    double now = 0.0;
    for (; now < 1.0; now += 1.0 / 60.0) {
        server.update(now);
        seam_client.update(now);
        novice_client.update(now);
    }
    CHECK(seam_client.status() == GameClient::Status::connected && novice_client.status() == GameClient::Status::connected);
    const std::vector<std::string>& known = seam_client.crafting().blueprints;
    const auto has = [&](const std::string& id) { return std::find(known.begin(), known.end(), id) != known.end(); };
    CHECK(has("sch_wp_pistol_dh17"));  // (kept as it was)
    int kept = 0, waiting = 0;
    for (const std::string& id : blueprint_teaches(*formal)) {
        const SchematicDef* s = crafting.find_schematic(id);
        CHECK(s != nullptr);
        if (s == nullptr) continue;
        // Up to their level 12: the shirts and trousers (1), shoes and hats (5) and jackets (10), not the robes (30).
        CHECK(has(id) == (s->required_level <= 12));
        (has(id) ? kept : waiting) += 1;
    }
    CHECK(kept >= 1);
    for (const std::string& id : blueprint_teaches(*elegant)) CHECK(!has(id));  // (no Architect experience)
    const std::string saved = store.get_extra(seam.id, "blueprints");
    CHECK(saved.starts_with("sch_wp_pistol_dh17,") && store.get_extra(seam.id, std::string(grandfather_extra)) == "1");
    // Someone with no crafting experience gets none of them, and is marked done too.
    const std::vector<std::string>& none = novice_client.crafting().blueprints;
    CHECK(std::none_of(none.begin(), none.end(), [&](const std::string& id) {
        const SchematicDef* s = crafting.find_schematic(id);
        return s != nullptr && (s->profession == "tailor" || s->profession == "architect");
    }));
    std::printf("grandfathered: %d of Formal Wear kept at Tailor 12, %d waiting\n", kept, waiting);
}

// docs/CRAFTING.md, Modules: each tunes what it's crafted into within its
// budget, something better for something worse.
void test_modules() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    const ItemDef& dh17 = *catalog.find("wp_pistol_dh17");
    const ItemDef& barrel = *catalog.find("mod_precision_barrel");
    const ItemDef& plating = *catalog.find("mod_armor_plating");
    CHECK(module_fits(barrel, dh17) && !module_fits(plating, dh17));
    CHECK(!module_fits(*catalog.find("mod_weighted_blade"), dh17));
    CHECK(module_fits(*catalog.find("mod_weighted_blade"), *catalog.find("wp_melee_vibroblade")));
    CHECK(module_fits(plating, *catalog.find("armor_padded_chest")));
    CHECK(module_fits(*catalog.find("mod_capacitor_bank"), *catalog.find("psg_mark1")));

    // An owned copy's fields: kept apart, a Smuggler's slice among them.
    std::string json = with_item_json_field("{\"slice\":\"overcharge\"}", "mods", "mod_precision_barrel");
    json = with_item_json_field(json, "dye", "index_color_1=3");
    CHECK(item_json_field(json, "slice") == "overcharge" && item_json_field(json, "dye") == "index_color_1=3");
    CHECK(with_item_json_field(json, "dye", "") == R"({"slice":"overcharge","mods":"mod_precision_barrel"})");
    CHECK(with_item_json_field("{}", "mods", "") == "{}");

    // A weapon takes its modules' multipliers; one that doesn't fit does nothing.
    ItemInstance inst{1, 1, "wp_pistol_dh17"};
    inst.color_json = with_item_json_field("{}", "mods", "mod_precision_barrel,mod_armor_plating");
    CHECK(item_modules(inst).size() == 2);
    const ItemDef tuned = catalog.tuned(dh17, inst);
    CHECK(std::abs(tuned.spread_mult - dh17.spread_mult * 0.85) < 1e-9);
    CHECK(std::abs(tuned.rate_mult - dh17.rate_mult * 0.94) < 1e-9 && tuned.damage_mult == dh17.damage_mult);

    // Within the sidegrade budget: no augment, pair or three (a weapon's
    // sockets, docs/AUGMENTS.md; the same one again too) scores a weapon higher.
    // (A filled socket's augment_socket_bonus is on top, as a grade's is.)
    std::vector<std::string> weapon_mods;
    for (const ItemDef& d : catalog.all()) {
        if (d.kind == ItemKind::enhancement && (d.module_for == "ranged" || d.module_for == "melee")) {
            weapon_mods.push_back(d.id);
        }
    }
    CHECK(weapon_mods.size() >= 6);
    for (const ItemDef& w : catalog.all()) {
        if (w.kind != ItemKind::weapon) continue;
        const double base = sidegrade_score(w);
        for (size_t i = 0; i < weapon_mods.size(); ++i) {
            for (size_t j = i; j < weapon_mods.size(); ++j) {
                for (size_t k = j; k < weapon_mods.size(); ++k) {
                    ItemInstance three{1, 1, w.id};
                    three.color_json =
                        with_item_json_field("{}", "mods", weapon_mods[i] + "," + weapon_mods[j] + "," + weapon_mods[k]);
                    const ItemDef t = catalog.tuned(w, three);
                    if (sidegrade_score(t) > base * (1 + 1e-9)) {
                        std::fprintf(stderr, "%s with %s, %s, %s: %.4f over %.4f\n", w.id.c_str(), weapon_mods[i].c_str(),
                                     weapon_mods[j].c_str(), weapon_mods[k].c_str(), sidegrade_score(t), base);
                    }
                    CHECK(sidegrade_score(t) <= base * (1 + 1e-9));
                }
            }
        }
    }
    // A fourth past three sockets does nothing.
    {
        ItemInstance four{1, 1, "wp_pistol_dh17"};
        four.color_json = with_item_json_field("{}", "mods", "mod_heat_sink,mod_heat_sink,mod_heat_sink,mod_heat_sink");
        CHECK(std::abs(catalog.tuned(dh17, four).socket_bonus - 3 * augment_socket_bonus) < 1e-12);
    }

    // Armor: a quarter of the piece's typed resistance moves to the module's
    // spread; the class budget stays whole.
    const ItemDef& padded = *catalog.find("armor_katarn_chest");  // laser and explosive, half each
    const auto typed = [](const ItemDef& d, Stat stat) {
        double sum = 0;
        for (const StatModifier& m : d.modifiers) {
            if (m.stat == stat) sum += m.add;
        }
        return sum;
    };
    const auto typed_total = [&](const ItemDef& d) {
        double sum = 0;
        for (size_t t = size_t(Stat::mitigation_ballistic); t <= size_t(Stat::mitigation_melee); ++t) sum += typed(d, Stat(t));
        return sum;
    };
    ItemInstance plated{2, 1, "armor_katarn_chest"};
    plated.color_json = with_item_json_field("{}", "mods", "mod_armor_plating");
    const ItemDef padded_plated = catalog.tuned(padded, plated);
    CHECK(std::abs(typed_total(padded_plated) - typed_total(padded)) < 1e-9);
    CHECK(typed(padded_plated, Stat::mitigation_melee) > 0 && typed(padded, Stat::mitigation_melee) == 0);
    CHECK(std::abs(typed(padded_plated, Stat::mitigation_explosive) - typed(padded, Stat::mitigation_explosive) * 0.75) < 1e-9);
    CHECK(std::abs(typed(padded_plated, Stat::mitigation) - typed(padded, Stat::mitigation)) < 1e-9);
    CHECK(std::abs(typed(padded_plated, Stat::max_health) - typed(padded, Stat::max_health)) < 1e-9);

    // A shield: its module's Modifier lines.
    ItemInstance banked{3, 1, "psg_mark1"};
    banked.color_json = with_item_json_field("{}", "mods", "mod_capacitor_bank");
    const ItemDef& psg = *catalog.find("psg_mark1");
    CHECK(catalog.tuned(psg, banked).modifiers.size() == psg.modifiers.size() + 2);

    // The loadout carries it: the tuned pistol fires tighter.
    CharacterLoadout lo;
    lo.sidearm_id = 1;
    ItemInstance plain{1, 1, "wp_pistol_dh17"};
    const Loadout before = catalog.build_loadout(lo, std::vector<ItemInstance>{plain}, Species::human);
    const Loadout after = catalog.build_loadout(lo, std::vector<ItemInstance>{inst}, Species::human);
    CHECK(after.weapons[sidearm_slot] && before.weapons[sidearm_slot]);
    CHECK(after.weapons[sidearm_slot]->yaw_spread < before.weapons[sidearm_slot]->yaw_spread);

    // A dress (a Galaxies robe in the dress slots) covers the legs: what's worn there isn't drawn.
    CharacterLoadout dressed;
    dressed.gear_ids = {{"chest", 10}, {"leggings", 11}};
    const std::vector<ItemInstance> wardrobe{{10, 1, "cloth_dress_s11"}, {11, 1, "cloth_pants_s04"}};
    const std::string drawn = resolve_worn_models(catalog, dressed, wardrobe, Species::human, Gender::male);
    CHECK(drawn.find("dress_s11_m") != std::string::npos && drawn.find("pants_s04") == std::string::npos);
    // A dyed piece carries its dye after its paint.
    std::vector<ItemInstance> dyed{{10, 1, "cloth_shirt_s04"}};
    dyed[0].color_json = R"({"dye":"index_color_1=7"})";
    CharacterLoadout shirt;
    shirt.gear_ids = {{"chest", 10}};
    CHECK(resolve_worn_models(catalog, shirt, dyed, Species::human, Gender::female) ==
          "clothing/shirt_s04_f.gltf?index_color_1=7");
}

// At the workbench: a mark up to the crafter's level's, modules crafted in,
// and a dye.
void test_marks_modules_and_dyes() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_crafting_marks_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook professions;
    professions.load(root / "game" / "professions" / "professions.ini");
    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    {
        SqliteCharacterStore store(db_path);
        // A level-20 weaponsmith (licensed: Thrifty Gunsmith, a level-1 perk,
        // 20% fewer materials), with plenty in the vault, a module, the wrong
        // module and a shirt.
        const CharacterRecord smith = store.create("Smith", {0, 0, 0}, 0.0f);
        const std::vector<ProfessionProgress> progress{{"weaponsmith", professions.xp_for_level(20)}};
        store.save_professions(smith.id, progress);
        store.set_extra(smith.id, "perks:weaponsmith", "wsmith_thrifty_gunsmith");
        store.set_extra(smith.id, "perks:tailor", "tailor_fine_stitching");
        std::vector<MaterialStack> vault;
        for (const ResourceDef& r : crafting.resources()) vault.push_back({r.id, 200});
        vault.push_back({"gas_inert_culsion", 31});  // (a class's material: what extraction gives)
        // (And each component's batch at quality 500: a pistol takes a barrel.)
        for (const ComponentDef& c : crafting.components()) vault.push_back({component_batch_id(c.id, 500), 200});
        store.save_materials(smith.id, vault);
        const ItemInstance barrel = store.grant_item({0, smith.id, "mod_precision_barrel"});
        const ItemInstance plating = store.grant_item({0, smith.id, "mod_armor_plating"});
        // A pistol with two augment sockets, and two more augments for it (docs/AUGMENTS.md).
        const ItemInstance socketed =
            store.grant_item({0, smith.id, "wp_pistol_d18", ItemGrade::standard, "", sockets_json(2)});
        const ItemInstance heat_sink = store.grant_item({0, smith.id, "mod_heat_sink"});
        const ItemInstance power_cell = store.grant_item({0, smith.id, "mod_power_cell"});
        const ItemInstance shirt = store.grant_item({0, smith.id, "cloth_shirt_s04"});
        // Its palette's entry 12 is Crimson: a color dyed with once its formula's learned.
        const ItemInstance crimson = store.grant_item({0, smith.id, "dye_crimson"});
        // The DH-17 is a blueprint (Coronet's quartermaster sells it).
        const ItemInstance dh17_blueprint = store.grant_item({0, smith.id, "bp_wp_pistol_dh17"});
        store.save_reputation(smith.id, {{town_reputation_key("coronet"), 3000},     // Friendly with Coronet
                                         {town_reputation_key("mos_taike"), 42000}}); // Exalted with Mos Taike

        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.professions = &professions;
        config.crafting = &crafting;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff"});
        server.set_crafting(&crafting, {{"Crafting Station", {0, 0, 0}, 6.0, "general"}});
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Smith"});
        double now = 0.0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        const auto owned = [&](std::string_view def_id) {
            std::vector<ItemInstance> out;
            for (const ItemInstance& inst : client.items()) {
                if (inst.def_id == def_id) out.push_back(inst);
            }
            return out;
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        // (And the rescue beacon everyone's given on joining, and the 2,000
        // standard rounds given once, bug report 189.)
        CHECK(client.items().size() == 10);
        CHECK(owned("ammo_tibanna_standard").size() == 1 &&
              owned("ammo_tibanna_standard")[0].quantity == starting_standard_ammo);
        // The client asks what its vault's materials are: a class's too, so the
        // workbench lists it for a gas slot.
        run(2.0);
        {
            const auto it = client.known_resources().find("gas_inert_culsion");
            CHECK(it != client.known_resources().end() && it->second.category == ResourceCategory::gas);
        }

        const SchematicDef* sch = crafting.find_schematic("sch_wp_pistol_dh17");
        CHECK(sch != nullptr && sch->marks && sch->blueprint);
        const std::vector<std::string> rids = crafting.auto_fill(*sch, vault, AutoFillMode::best_stat, 2);
        // Refused until its blueprint is learned; using the blueprint teaches
        // it and spends it.
        client.craft_item(sch->id, rids, {}, 0, 1, 2);
        run(0.4);
        CHECK(owned("wp_pistol_dh17").empty());
        client.use_item(dh17_blueprint.id);
        run(0.4);
        CHECK(owned("bp_wp_pistol_dh17").empty());
        CHECK(std::find(client.crafting().blueprints.begin(), client.crafting().blueprints.end(),
                        "sch_wp_pistol_dh17") != client.crafting().blueprints.end());

        // Coronet's quartermaster sells Coronet's blueprints for credits, each
        // at its standing; nobody else's.
        server.set_quartermasters({{"Coronet Quartermaster", "neutral", {0, 0, 0}, 6, "coronet", "Coronet"}});
        server.award_credits(client.entity_id(), 10000);
        run(0.3);
        const int64_t cr = client.player_status().credits;
        const ItemDef& corsec = *catalog.find("bp_wp_pistol_scout_corsec");  // Friendly
        const ItemDef& ubese = *catalog.find("bp_armor_ubese");              // Revered
        CHECK(corsec.town == "coronet" && corsec.required_rank == RepTier::friendly);
        CHECK(ubese.town == "coronet" && ubese.required_rank == RepTier::revered);
        client.buy_item(ubese.id, false);
        client.buy_item("bp_wp_pistol_dl44_metal", false);  // Mos Eisley's
        run(0.4);
        CHECK(owned(ubese.id).empty() && owned("bp_wp_pistol_dl44_metal").empty());
        CHECK(client.player_status().credits == cr);
        client.buy_item(corsec.id, false);
        run(0.4);
        CHECK(owned(corsec.id).size() == 1 && client.player_status().credits == cr - corsec.cost_credits);
        // And the finished pistol it teaches, Standard, at the Mk the buyer can
        // use (no Pistols levels: Mk 0), at the blueprint's standing; not the
        // Ubese pieces (Revered).
        {
            const ItemDef& pistol = *catalog.find("wp_pistol_scout_corsec");
            CHECK(pistol.sold_with_blueprint == corsec.id);
            const int mark = quartermaster_gear_mark(professions, pistol, client.professions().professions);
            CHECK(mark == 0);
            const int64_t price = quartermaster_gear_cost(corsec, mark);
            CHECK(price == (corsec.cost_credits / 4 + 5) / 10 * 10);
            // (A Friendly city blueprint, 7,500 Cr since 2026-12-28; its pistol 1,880.)
            CHECK(corsec.cost_credits == 7500 && price == 1880);
            const int64_t cr3 = client.player_status().credits;
            client.buy_item("armor_ubese_shirt", false);
            run(0.4);
            CHECK(owned(pistol.id).empty() && owned("armor_ubese_shirt").empty());
            client.buy_item(pistol.id, false);
            run(0.4);
            const auto bought = owned(pistol.id);
            CHECK(bought.size() == 1 && bought[0].grade == ItemGrade::standard && bought[0].mark == mark);
            // (Marked bought: salvaged at the floor, docs/XP_BALANCE.md.)
            CHECK(bought.size() == 1 && item_json_field(bought[0].color_json, "bought") == "1");
            CHECK(client.player_status().credits == cr3 - price);
        }
        // A native's bodysuit is its town's quartermaster's ([offer]): the
        // Jawa at Mos Taike's, for credits; not Coronet's.
        const ItemDef& jawa = *catalog.find("suit_nat_jawa");
        const int64_t jawa_cost = find_offer(jawa, "mos_taike")->cost;
        client.buy_item(jawa.id, false);
        run(0.4);
        CHECK(owned(jawa.id).empty());
        server.set_quartermasters({{"Mos Taike Quartermaster", "neutral", {0, 0, 0}, 6, "mos_taike", "Mos Taike"}});
        server.award_credits(client.entity_id(), jawa_cost);
        run(0.3);
        const int64_t cr2 = client.player_status().credits;
        client.buy_item(jawa.id, false);
        run(0.4);
        CHECK(owned(jawa.id).size() == 1 && client.player_status().credits == cr2 - jawa_cost);
        // The Imperial quartermaster sells the trooper sets' blueprints for
        // Faction Points, at Honored with the Empire; not their pieces.
        server.set_quartermasters({{"Imperial Quartermaster", "empire", {0, 0, 0}, 6}});
        const ItemDef& trooper = *catalog.find("bp_armor_stormtrooper");
        CHECK(trooper.required_rank == RepTier::honored);
        client.buy_item(trooper.id, true);
        run(0.4);
        CHECK(owned(trooper.id).empty());  // (no standing yet)
        server.award_battle_rewards("Smith", "empire", {.faction_points = 9000});
        run(0.3);
        const int64_t fp = client.player_status().faction_points;
        CHECK(fp >= 9000);
        client.buy_item(trooper.id, true);
        run(0.4);
        CHECK(owned(trooper.id).size() == 1);
        CHECK(client.player_status().faction_points == fp - trooper.cost_faction_points);
        // Its pieces finished, Standard, at the set's standing, for credits
        // (the owner, 2026-12-28: what you own and use costs credits): a
        // quarter of half the set's blueprint's points each, at Mk 0, x50.
        {
            const ItemDef& chest = *catalog.find("armor_stormtrooper_chest");
            CHECK(chest.sold_with_blueprint == trooper.id);
            const int mark = quartermaster_gear_mark(professions, chest, client.professions().professions);
            const int64_t price = quartermaster_gear_cost(trooper, mark);
            CHECK(quartermaster_gear_cost(trooper, 0) ==
                  (trooper.cost_faction_points / 2 / 4 + 5) / 10 * 10 * credits_per_faction_point);
            CHECK(quartermaster_gear_cost(trooper, 0) == 9500);  // (1,500 FP's set: 190 x 50)
            const int64_t fp1 = client.player_status().faction_points;
            const int64_t cr1 = client.player_status().credits;
            CHECK(cr1 < price);
            client.buy_item(chest.id, true);  // (short of credits: no sale, no points taken)
            run(0.4);
            CHECK(owned(chest.id).empty() && client.player_status().faction_points == fp1);
            server.award_credits(client.entity_id(), price);
            run(0.3);
            client.buy_item(chest.id, true);  // (asked in points: for credits all the same)
            run(0.4);
            const auto bought = owned(chest.id);
            CHECK(bought.size() == 1 && bought[0].grade == ItemGrade::standard && bought[0].mark == mark);
            CHECK(client.player_status().faction_points == fp1 && client.player_status().credits == cr1);
        }
        // Its own wares (Quartermaster = yes) for credits alone: the Empire's
        // Sabacc emblem, 20,000 Cr (400 FP until 2026-12-28); no gear vendor
        // sells it.
        {
            const ItemDef& emblem = *catalog.find("emblem_empire");
            CHECK(emblem.quartermaster_ware && emblem.cost_credits == 20000 && emblem.cost_faction_points == 0);
            CHECK(!gear_vendor_sells(emblem));
            const int64_t fp1 = client.player_status().faction_points;
            server.award_credits(client.entity_id(), 20000);
            run(0.3);
            const int64_t cr1 = client.player_status().credits;
            client.buy_item(emblem.id, false);
            run(0.4);
            CHECK(owned(emblem.id).size() == 1);
            CHECK(client.player_status().credits == cr1 - 20000 && client.player_status().faction_points == fp1);
        }
        // Any war faction's or city's quartermaster takes Faction Points in
        // hundreds, for as much standing (a side's: half that off its enemy's).
        {
            const auto rep = [&](const std::string& key) {
                const auto it = client.reputation().find(key);
                return it == client.reputation().end() ? int64_t(0) : it->second;
            };
            const auto donate = [&](int64_t amount) {
                client.service(net::ServiceRequest::donate_faction_points, {}, amount, 0);
                run(0.4);
            };
            const int64_t fp0 = client.player_status().faction_points;
            const int64_t empire0 = rep("empire"), rebels0 = rep("rebellion");
            donate(150);  // (not in hundreds)
            CHECK(client.player_status().faction_points == fp0 && rep("empire") == empire0);
            donate(300);
            CHECK(client.player_status().faction_points == fp0 - 300);
            CHECK(rep("empire") == empire0 + 300 && rep("rebellion") == rebels0 - 150);
            server.set_quartermasters({{"Coronet Quartermaster", "neutral", {0, 0, 0}, 6, "coronet", "Coronet"}});
            const int64_t coronet0 = rep("town:coronet");
            donate(200);
            CHECK(client.player_status().faction_points == fp0 - 500 && rep("town:coronet") == coronet0 + 200);
            server.set_quartermasters({{"Quartermaster", "neutral", {0, 0, 0}, 6}});  // (no side, no town)
            donate(100);
            CHECK(client.player_status().faction_points == fp0 - 500);
        }
        server.set_quartermasters({});
        const int64_t mineral_before = material_amount(client.crafting().materials, rids[0]);

        // Mk III takes level 30.
        client.craft_item(sch->id, rids, {}, 0, 1, 3);
        run(0.4);
        CHECK(owned("wp_pistol_dh17").empty());
        CHECK(client.player_status().notice.find("level 30") != std::string::npos);
        // Mk II: half again the materials (less Thrifty's 20%). Gear takes no
        // modules at the workbench (docs/AUGMENTS.md): the barrel and plating
        // offered stay in the inventory, and nothing is crafted in. It
        // carries its crafter (docs/XP_BALANCE.md).
        // (Everything in the vault, for what a craft spends.)
        const auto vault_total = [&]() {
            int64_t total = 0;
            for (const MaterialStack& st : client.crafting().materials) total += st.amount;
            return total;
        };
        const int64_t xp0 = profession_xp(client.professions().professions, "weaponsmith");
        const int64_t vault0 = vault_total();
        client.craft_item(sch->id, rids, {plating.id, barrel.id}, 0, 1, 2);
        run(0.4);
        const int64_t plain_used = vault0 - vault_total();
        const auto pistols = owned("wp_pistol_dh17");
        CHECK(pistols.size() == 1 && pistols[0].mark == 2);
        CHECK(item_modules(pistols[0]).empty() && item_json_field(pistols[0].color_json, "crafter") == std::to_string(smith.id));
        CHECK(owned("mod_precision_barrel").size() == 1 && owned("mod_armor_plating").size() == 1);
        const int64_t thrifty = std::max<int64_t>(
            1, int64_t(std::ceil(double(mark_material_amount(sch->slots[0].amount, 2)) * 0.8 - 1e-6)));
        CHECK(thrifty < mark_material_amount(sch->slots[0].amount, 2));
        CHECK(material_amount(client.crafting().materials, rids[0]) == mineral_before - thrifty);
        const int64_t plain_xp = profession_xp(client.professions().professions, "weaponsmith") - xp0;
        CHECK(plain_xp > 0);

        // Augments go in afterwards, anywhere (docs/AUGMENTS.md): only what fits,
        // only into a socket it has; one over a filled socket destroys that one.
        // Each filled socket adds augment_socket_bonus to what its grade scales.
        const auto socketed_now = [&]() { return owned("wp_pistol_d18")[0]; };
        client.fit_augment(socketed.id, plating.id, 0);
        run(0.4);
        CHECK(item_modules(socketed_now()).empty() && owned("mod_armor_plating").size() == 1);
        CHECK(client.player_status().notice.find("doesn't fit") != std::string::npos);
        client.fit_augment(shirt.id, barrel.id, 0);  // (clothing has none)
        run(0.4);
        CHECK(owned("mod_precision_barrel").size() == 1 && client.player_status().notice.find("no augment sockets") != std::string::npos);
        client.fit_augment(socketed.id, barrel.id, 0);
        run(0.4);
        CHECK(item_modules(socketed_now()) == std::vector<std::string>{"mod_precision_barrel"});
        CHECK(owned("mod_precision_barrel").empty() && item_sockets(socketed_now()) == 2);
        client.fit_augment(socketed.id, heat_sink.id, 1);
        run(0.4);
        CHECK((item_modules(socketed_now()) == std::vector<std::string>{"mod_precision_barrel", "mod_heat_sink"}));
        CHECK(std::abs(catalog.tuned(*catalog.find("wp_pistol_d18"), socketed_now()).socket_bonus -
                       2 * augment_socket_bonus) < 1e-12);
        client.fit_augment(socketed.id, power_cell.id, 0);
        run(0.4);
        CHECK((item_modules(socketed_now()) == std::vector<std::string>{"mod_power_cell", "mod_heat_sink"}));
        CHECK(owned("mod_power_cell").empty() && owned("mod_precision_barrel").empty());
        CHECK(client.player_status().notice.find("destroyed") != std::string::npos);
        // Focus's experience: times what it took in materials (5x here at
        // 50%: Thrifty's rounding up makes plain ones dearer, and the 5.5x it
        // paid before out-earned them), so one focused craft of N times
        // the materials pays N times a plain craft's experience (the owner,
        // 2027-01-01: "you shouldnt get less exp for using your mats on
        // experimentation instead of spamming").
        const int64_t xp1 = profession_xp(client.professions().professions, "weaponsmith");
        const int64_t vault1 = vault_total();
        client.craft_item(sch->id, rids, {}, 50, 1, 2);
        run(0.4);
        const int64_t focus_used = vault1 - vault_total();
        const int64_t focus_xp = profession_xp(client.professions().professions, "weaponsmith") - xp1;
        const double n = double(focus_used) / double(plain_used);
        std::printf("craft xp: %lld plain (%lld materials), %lld at 50%% focus (%lld materials, x%.3f)\n",
                    (long long)plain_xp, (long long)plain_used, (long long)focus_xp, (long long)focus_used, n);
        CHECK(plain_used > 0 && n >= 4.5 && n <= 6.5);
        CHECK(std::abs(double(focus_xp) - n * double(plain_xp)) <= 1.0);
        // By default, the highest it may make: Mk II at level 20.
        client.craft_item(sch->id, rids, {}, 0, 1);
        run(0.4);
        CHECK(owned("wp_pistol_dh17").size() == 3 && owned("wp_pistol_dh17").back().mark == 2);

        // The Tailor dyes the shirt (a chemical's two units); a bad dye is refused.
        int64_t chemical = 0;
        for (const MaterialStack& st : client.crafting().materials) {
            if (crafting.find_resource(st.resource_id)->category == ResourceCategory::chemical) chemical += st.amount;
        }
        // Not Crimson before its Dye Formula's learned (docs/CRAFTING.md, Dyes)...
        client.dye_item(shirt.id, "index_color_1=12&index_color_2=3");
        run(0.4);
        CHECK(item_json_field(owned("cloth_shirt_s04")[0].color_json, "dye").empty());
        CHECK(client.player_status().notice.find("Crimson") != std::string::npos);
        // ...using it teaches it and spends it; a second copy isn't spent.
        client.use_item(crimson.id);
        run(0.4);
        CHECK(owned("dye_crimson").empty());
        CHECK(std::find(client.crafting().blueprints.begin(), client.crafting().blueprints.end(), "dye:crimson") !=
              client.crafting().blueprints.end());
        const int64_t tailor_xp = profession_xp(client.professions().professions, "tailor");
        client.dye_item(shirt.id, "index_color_1=12&index_color_2=3");
        run(0.4);
        CHECK(item_json_field(owned("cloth_shirt_s04")[0].color_json, "dye") == "index_color_1=12&index_color_2=3");
        // A dye's experience: dye_xp (160: 20 at the Pace, x8, written in on
        // 2026-12-22; halved from 40 on 2026-12-21).
        const int64_t dyed_xp = profession_xp(client.professions().professions, "tailor") - tailor_xp;
        std::printf("dye: +%lld Tailor XP\n", (long long)dyed_xp);
        // (A Master Dyer's free dye half: docs/XP_BALANCE.md.)
        CHECK(dye_xp == 160 && dye_master_xp == 80);
        CHECK(dyed_xp == dye_xp);
        int64_t chemical_after = 0;
        for (const MaterialStack& st : client.crafting().materials) {
            if (crafting.find_resource(st.resource_id)->category == ResourceCategory::chemical) chemical_after += st.amount;
        }
        CHECK(chemical_after == chemical - dye_cost);
        // The same colors again teach nothing, and new ones on the same piece
        // nothing within the hour (dye_xp_every): dyeing over and over was a loop.
        const int64_t after_first = profession_xp(client.professions().professions, "tailor");
        client.dye_item(shirt.id, "index_color_1=12&index_color_2=3");
        run(0.4);
        CHECK(profession_xp(client.professions().professions, "tailor") == after_first);
        client.dye_item(shirt.id, "index_color_1=3&index_color_2=12");
        run(0.4);
        CHECK(item_json_field(owned("cloth_shirt_s04")[0].color_json, "dye") == "index_color_1=3&index_color_2=12");
        CHECK(profession_xp(client.professions().professions, "tailor") == after_first);
        CHECK(dye_xp_every == 3600);
        client.dye_item(shirt.id, "index_color_1=12&index_color_2=3");
        run(0.4);
        client.dye_item(shirt.id, "index_color_1=999");
        run(0.4);
        CHECK(item_json_field(owned("cloth_shirt_s04")[0].color_json, "dye") == "index_color_1=12&index_color_2=3");
        client.dye_item(shirt.id, "");
        run(0.4);
        CHECK(owned("cloth_shirt_s04")[0].color_json == "{}");
        // Not a weapon.
        client.dye_item(pistols[0].id, "index_color_1=1");
        run(0.4);
        CHECK(item_json_field(owned("wp_pistol_dh17")[0].color_json, "dye").empty());
    }
    std::filesystem::remove(db_path);
}

} // namespace

// Extracting takes a few seconds standing still, and the next one wants new ground.
void test_extraction_rules() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook professions;
    professions.load(root / "game" / "professions" / "professions.ini");
    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, client_ep{2, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, client_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.crafting = &crafting;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config);
    server.set_crafting(&crafting, {});
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Digger"});
    double now = 0.0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            server.update(now);
            client.update(now);
        }
    };
    const auto total = [&] {
        int64_t sum = 0;
        for (const MaterialStack& st : client.crafting().materials) sum += st.amount;
        return sum;
    };
    run(0.5);
    CHECK(client.status() == GameClient::Status::connected);
    CHECK(client.player_status().extract_progress < 0);
    CHECK(client.player_status().extract_spacing == 0.0f);  // no ground worked out yet

    // Under way, it takes its time; then it pays.
    client.gather_extract(ResourceCategory::mineral);
    run(2.0);
    CHECK(total() == 0);
    CHECK(client.player_status().extract_progress > 0.1f && client.player_status().extract_progress < 0.9f);
    run(5.0);
    CHECK(total() > 0);
    CHECK(client.player_status().extract_progress < 0);
    // The ground it worked out, for the scanner's grid: here, 25 m around (flora too).
    CHECK(std::abs(client.player_status().extract_site_x - float(client.predicted().position.x)) < 0.5f);
    CHECK(std::abs(client.player_status().extract_site_z - float(client.predicted().position.z)) < 0.5f);
    CHECK(client.player_status().extract_spacing == 25.0f);
    CHECK(client.player_status().forage_spacing == 25.0f);

    // The same ground gives no more.
    const int64_t first = total();
    client.gather_extract(ResourceCategory::mineral);
    run(8.0);
    CHECK(total() == first);

    // Moving breaks one off.
    client.set_input({.forward = 1.0});
    run(7.0);
    client.set_input({});
    run(0.5);
    client.gather_extract(ResourceCategory::mineral);
    run(1.0);
    CHECK(client.player_status().extract_progress > 0.0f);
    client.set_input({.forward = 1.0});
    run(1.0);
    client.set_input({});
    run(8.0);
    CHECK(total() == first);

    // Ground tires (docs/XP_BALANCE.md, Surveying): two spots 30 m apart
    // taken in turns each pay in full 5 times an hour, then 75%, 50%, 25%.
    CHECK(extract_site_factor(0) == 1.0 && extract_site_factor(4) == 1.0 && extract_site_factor(5) == 0.75 &&
          extract_site_factor(6) == 0.5 && extract_site_factor(7) == 0.25 && extract_site_factor(20) == 0.25);
    {
        const auto dig = [&](Vec3 p) {
            MoveState s = *server.state_of(client.entity_id());
            s.position = p;
            server.set_state(client.entity_id(), s);
            run(0.3);
            const int64_t before = total();
            client.gather_extract(ResourceCategory::mineral);
            run(7.0);
            return total() - before;
        };
        const Vec3 a{-60, 0, -60}, b{-90, 0, -60};
        std::vector<int64_t> at_a;
        for (int i = 0; i < 8; ++i) {
            at_a.push_back(dig(a));
            dig(b);
        }
        CHECK(at_a[0] > 0);
        for (int i = 1; i < 5; ++i) CHECK(at_a[size_t(i)] == at_a[0]);
        CHECK(at_a[5] == std::max<int64_t>(1, std::llround(double(at_a[0]) * 0.75)));
        CHECK(at_a[6] == std::max<int64_t>(1, std::llround(double(at_a[0]) * 0.5)));
        CHECK(at_a[7] == std::max<int64_t>(1, std::llround(double(at_a[0]) * 0.25)));
    }

    BuildingCollision pad;
    pad.floors.push_back({{-2, 0, -2}, {2, 0, -2}, {2, 0, 2}});
    world.add_building(pad, {.position = {0, 0, 0}});
    CHECK(world.near_structure({10, 0, 10}, 40.0));
    CHECK(!world.near_structure({100, 0, 100}, 40.0));
    // The scanner's grid asks the same of many points at once, and hears the same.
    {
        constexpr int n = 17;
        const double step = 6.0, min_x = -48.0, min_z = -30.0;
        const std::vector<uint8_t> grid = world.near_structure_grid(min_x, min_z, step, n, extract_structure_clearance);
        CHECK(grid.size() == size_t(n * n));
        int differ = 0, near = 0;
        for (int gz = 0; gz < n; ++gz) {
            for (int gx = 0; gx < n; ++gx) {
                const bool one = world.near_structure({min_x + gx * step, 0, min_z + gz * step}, extract_structure_clearance);
                differ += one != (grid[size_t(gz * n + gx)] != 0);
                near += one;
            }
        }
        CHECK(differ == 0);
        CHECK(near > 0 && near < n * n);
    }
}

// Salvaging gives back what an item's made of, about half its crafting cost:
// a creature part 1 hide, bone or meat; food 1-2 meat; nothing from what has
// nothing in it (paper, medicine, blueprints, the rescue beacon).
void test_salvage_yields() {
    const auto root = repo_root();
    CraftingBook book;
    book.load_resources(root / "game" / "crafting" / "resources.ini");
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    const auto yield = [&](std::string_view id, int level = 1) {
        const ItemDef* d = catalog.find(id);
        CHECK(d != nullptr);
        return d != nullptr ? book.salvage_yield(*d, level) : CraftingBook::SalvageResult{};
    };
    // One stack, of that type (a creature resource class or a component batch).
    const auto just = [&](std::string_view id, std::string_view type, int64_t amount, int level = 1) {
        const auto y = yield(id, level);
        CHECK(y.materials.size() == 1);
        if (y.materials.size() != 1) return;
        const ResourceDef* r = book.find_resource(y.materials[0].resource_id);
        const bool ok = r != nullptr && book.resource_has_type(*r, type) && y.materials[0].amount == amount;
        if (!ok) {
            std::printf("  %s -> %lldx %s (expected %lldx %s)\n", std::string(id).c_str(),
                        static_cast<long long>(y.materials[0].amount), y.materials[0].resource_id.c_str(),
                        static_cast<long long>(amount), std::string(type).c_str());
        }
        CHECK(ok);
    };
    // Creature parts: 1 of a creature resource, of what they are, whatever the id says.
    just("junk_bantha_fur", "hide_wooly", 1);
    just("junk_eopie_meat", "hide_leathery", 1);  // "Tough Eopie Hide"
    just("junk_ronto_bone", "bone_mammal", 1);
    just("junk_krayt_scale", "hide_scaley", 1);
    just("junk_thune_haunch", "meat_wild", 1);
    just("junk_womp_rat_hide", "hide_leathery", 1, 50);
    just("junk_womp_rat_hide", "hide_leathery", 2, 100);  // a master's x1.75
    // Scrap: fasteners and electronics modules (docs/MATERIALS.md); paper, nothing.
    just("junk_broken_blaster", "metal_fasteners", 2);
    just("junk_corsec_insignia", "metal_fasteners", 1);
    just("junk_damaged_datapad", "electronics_module", 1);
    just("junk_meatlump_scrap", "metal_fasteners", 1);
    CHECK(yield("junk_dissident_leaflet").materials.empty());
    // Junk comes back at quality 300; graded gear at its grade's.
    CHECK(yield("junk_broken_blaster").materials[0].resource_id == component_batch_id("metal_fasteners", 300));
    // Food: a little meat, never durasteel.
    just("supply_field_rations", "meat_wild", 1);
    just("supply_bantha_steak", "meat_wild", 2);
    CHECK(yield("supply_spiced_tea").materials.empty());
    CHECK(yield("doc_antidote").materials.empty());
    // Medpack tacticals are gear, carried like grenades: fasteners.
    for (const char* id : {"wp_medpack_stim", "wp_medpack_infusion", "wp_medpack_trauma", "supply_bacta_stim", "supply_medpac_adv"}) {
        just(id, "metal_fasteners", 1);
    }
    CHECK(yield("rescue_beacon").materials.empty() && yield("rescue_beacon").xp == 0);
    CHECK(!salvageable(*catalog.find("rescue_beacon")));
    // Gear: the components it's built from (component recovery), at its grade.
    {
        const ItemDef* d18 = catalog.find("wp_pistol_d18");
        const auto y = book.salvage_yield(*d18, 1, 0.0, ItemGrade::fine);
        CHECK(y.materials.size() == 2);
        CHECK(y.materials.size() == 2 && y.materials[0].resource_id == component_batch_id("blaster_power_handler", 650) &&
              y.materials[1].resource_id == component_batch_id("metal_fasteners", 650));
        const auto rifle = yield("wp_rifle_e11");
        CHECK(rifle.materials.size() == 2 && rifle.materials[0].resource_id == component_batch_id("blaster_barrel", 500));  // (a carbine)
        // Armor gives back its set's material: chitin shell segments, bone segments.
        const auto chitin = yield("armor_chitin_chest");
        CHECK(!chitin.materials.empty() && chitin.materials[0].resource_id == component_batch_id("shell_segment", 500));
        const auto bone = yield("armor_bone_chest");
        CHECK(!bone.materials.empty() && bone.materials[0].resource_id == component_batch_id("bone_segment", 500));
        // A creature part comes from the planet it's salvaged on, when that planet has one.
        const auto here = book.salvage_yield(*catalog.find("junk_womp_rat_hide"), 1, 0.0, std::nullopt, "tatooine");
        const ResourceDef* hide = here.materials.empty() ? nullptr : book.find_resource(here.materials[0].resource_id);
        CHECK(hide != nullptr && hide->id.ends_with("_tatooine"));
    }
    // Every junk item: at most 2 of one thing at level 1, an organic one for
    // a creature's part; no blueprint has anything in it.
    for (const ItemDef& d : catalog.all()) {
        if (d.kind == ItemKind::supply && !d.teaches.empty()) CHECK(!salvageable(d));
        if (d.kind != ItemKind::junk) continue;
        const auto y = book.salvage_yield(d, 1);
        CHECK(y.materials.size() <= 1);
        for (const MaterialStack& m : y.materials) CHECK(m.amount >= 1 && m.amount <= 2);
    }
}

// Materials (docs/MATERIALS.md): recipe slots name Galaxies resource-tree
// types; every type a recipe names can be had (a spawned type every planet
// keeps, a creature's meat, hide or bone, or a crafted component); each armor
// set has its own recipe; components are made at a workbench in batches whose
// quality is their materials'.
void test_materials() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    CraftingBook book;
    book.load_resources(root / "game" / "crafting" / "resources.ini");
    book.load_schematics(root / "game" / "crafting" / "schematics.ini");

    // Types and their categories: radioactive is energy, not mineral; a
    // category's name is a type too; hide is organic.
    CHECK(book.type_category("radioactive") == ResourceCategory::energy);
    CHECK(book.type_category("steel") == ResourceCategory::mineral);
    CHECK(book.type_category("mineral") == ResourceCategory::mineral);
    CHECK(book.type_category("hide") == ResourceCategory::organic);
    CHECK(book.type_category("metal_fasteners") == ResourceCategory::component);
    CHECK(!book.type_category("no_such_type").has_value() && !book.known_type("no_such_type"));
    CHECK(!book.type_label("gas_reactive").empty() && book.type_label("metal_fasteners") == "Metal Fasteners");
    // Batches: quality in steps of 50, read back from the id.
    CHECK(component_batch_id("metal_fasteners", 512) == "cmp_metal_fasteners_q500");
    CHECK(component_batch_id("metal_fasteners", 530) == "cmp_metal_fasteners_q550");
    CHECK(component_of_batch("cmp_metal_fasteners_q550") == "metal_fasteners" &&
          component_batch_quality("cmp_metal_fasteners_q550") == 550);
    // A component's quality: its materials, up to 100 by its crafter, 50 of luck.
    CHECK(component_quality(0.5, 1, 0, 0.5) == 500 && component_quality(0.5, 100, 0, 0.5) == 570);
    CHECK(component_quality(0.5, 100, 0.3, 0.5) == 600 && component_quality(0.5, 100, 2.0, 0.5) == 600);
    CHECK(component_quality(0.5, 1, 0, 0) == 450 && component_quality(0.5, 1, 0, 1) == 550);
    CHECK(component_quality(1, 100, 0.3, 1) == 1000 && component_quality(0, 1, 0, 0) == 0);
    // Rounds by materials.
    CHECK(ammo_yield(200, 0.5) == 200 && ammo_yield(200, 0) == 160 && ammo_yield(200, 1) == 240 && ammo_yield(1, 0) == 1);
    // A component slot counts twice its amount: one of 1 at 1000 against 2 of a
    // resource at 0 is half the score, not a third.
    {
        SchematicDef s;
        s.slots = {{"metal_fasteners", ResourceCategory::component, 1}, {"no_such", ResourceCategory::mineral, 2}};
        const std::vector<std::string> best{component_batch_id("metal_fasteners", 1000), ""};
        const std::vector<std::string> worst{component_batch_id("metal_fasteners", 0), ""};
        CHECK(std::abs(book.preview_craft(s, best, 0, 1, 0).material_score -
                       book.preview_craft(s, worst, 0, 1, 0).material_score - 0.5) < 1e-9);
        // Decor: Exceptional as rare as gear's, with no sockets.
        s.quality = true;
        const CraftPreview p = book.preview_craft(s, best, 0, 100, 0);
        CHECK(p.odds.exceptional < 0.02 && p.sockets[0] == 1.0);
    }
    const SchematicDef* bed = book.find_schematic("sch_decor_all_bed_lg_s1");
    CHECK(bed != nullptr && bed->quality && !bed->sockets);
    const ResourceDef* batch = book.find_resource("cmp_blaster_barrel_q650");
    CHECK(batch != nullptr && batch->category == ResourceCategory::component && book.resource_has_type(*batch, "blaster_barrel"));
    CHECK(batch != nullptr && !book.resource_has_type(*batch, "metal_fasteners"));
    CHECK(book.components().size() == 18);
    // What the scanner, vault and picker say a resource is: the types recipes
    // name, most specific first (the user, 2026-12-25: "some recipes require
    // copper or aluminum ... i cant tell which").
    {
        const ResourceDef* copper = book.find_resource("copper_desh");
        CHECK(copper != nullptr && book.recipe_type_line(*copper) == "Copper / Non-Ferrous Metal / Metal");
        const ResourceDef* steel = book.find_resource("steel_rhodium");
        CHECK(steel != nullptr && book.recipe_type_line(*steel).starts_with("Steel / Ferrous Metal / Metal"));
        ResourceDef spawn;  // (a spawn of a class: by its class)
        spawn.id = "res_0123456789ab";
        spawn.class_id = "aluminum_titanium";
        spawn.category = ResourceCategory::mineral;
        CHECK(book.recipe_type_line(spawn) == "Aluminum / Non-Ferrous Metal / Metal");
        const ResourceDef* wool = book.find_resource("hide_wooly_tatooine");
        CHECK(wool != nullptr && book.recipe_type_line(*wool).starts_with("Wooly Hide / Hide"));
        const ResourceDef* barrel = book.find_resource(component_batch_id("blaster_barrel", 500));
        CHECK(barrel != nullptr && book.recipe_type_line(*barrel) == "Blaster Barrel");
        if (copper) std::printf("  copper: %s\n", book.recipe_type_line(*copper).c_str());
        if (wool) std::printf("  wooly hide: %s\n", book.recipe_type_line(*wool).c_str());
    }
    // A slot of an unknown type is refused at load.
    bool threw = false;
    try {
        CraftingBook bad;
        bad.load_resources(root / "game" / "crafting" / "resources.ini");
        bad.parse_schematics(Ini::parse("[schematic]\nId = sch_bad\nName = Bad\nOutput = wp_pistol_d18\nSlot = unobtainium 2\n"),
                             "test", &catalog);
    } catch (const std::exception&) {
        threw = true;
    }
    CHECK(threw);

    // Every slot's type can be had. Creatures' kinds from the spawn files.
    std::set<std::string> creature;
    for (const auto& e : std::filesystem::recursive_directory_iterator(root / "game" / "hubs")) {
        if (!e.is_regular_file() || e.path().extension() != ".ini") continue;
        std::ifstream in(e.path());
        std::string line;
        while (std::getline(in, line)) {
            for (const char* key : {"Meat = ", "Hide = ", "Bone = "}) {
                if (line.starts_with(key)) creature.insert(line.substr(std::string_view(key).size()));
            }
        }
    }
    CHECK(creature.count("hide_wooly") && creature.count("meat_carnivore") && creature.count("bone_avian"));
    const SpawnRules& rules = book.spawn_rules();
    const auto obtainable = [&](const std::string& type) {
        const auto cat = book.type_category(type);
        if (!cat) return false;
        if (*cat == ResourceCategory::component) return book.find_component(type) != nullptr;
        if (*cat == ResourceCategory::organic) {
            for (const std::string& kind : creature) {
                const ResourceDef* r = book.creature_resource(kind, "");
                if (r != nullptr && book.resource_has_type(*r, type)) return true;
            }
            return false;
        }
        if (type == resource_category_name(*cat)) return rules.counts[size_t(*cat)] > 0;
        // A type every planet keeps: an ensured type, or one under which an
        // ensured type's every class falls.
        for (const std::string& e : rules.ensure) {
            bool all = false, any = false;
            for (const ResourceClass& k : book.resource_classes()) {
                if (k.id != e && std::find(k.types.begin(), k.types.end(), e) == k.types.end()) continue;
                any = true;
                all = k.id == type || std::find(k.types.begin(), k.types.end(), type) != k.types.end();
                if (!all) break;
            }
            if (any && all) return true;
        }
        return false;
    };
    std::set<std::string> checked;
    for (const SchematicDef& s : book.schematics()) {
        for (const SchematicSlot& sl : s.slots) {
            if (!checked.insert(sl.type).second) continue;
            const bool ok = obtainable(sl.type);
            if (!ok) std::printf("  slot type %s (in %s) can't be had\n", sl.type.c_str(), s.id.c_str());
            CHECK(ok);
        }
    }
    CHECK(checked.count("metal") && checked.count("electronics_module"));

    // Armor: each set its own recipe, of its material.
    const auto slot_types = [&](std::string_view output) {
        std::set<std::string> out;
        for (const SchematicDef& s : book.schematics()) {
            if (s.output_item != output) continue;
            for (const SchematicSlot& sl : s.slots) out.insert(sl.type);
        }
        return out;
    };
    const auto chitin = slot_types("armor_chitin_chest");
    const auto bone = slot_types("armor_bone_chest");
    const auto padded = slot_types("armor_padded_chest");
    CHECK(chitin.count("hide_scaley") && chitin.count("shell_segment"));
    CHECK(bone.count("bone") && bone.count("bone_segment"));
    CHECK(padded.count("hide_padding"));
    CHECK(chitin != bone && bone != padded);

    // Components: made by hand, a batch at a time, no enhancement slots.
    int made = 0;
    for (const SchematicDef& s : book.schematics()) {
        if (s.component.empty()) continue;
        ++made;
        CHECK(book.find_component(s.component) != nullptr && s.output_item.empty() && s.enhancement_slots == 0);
        CHECK(s.group == "Components");
    }
    CHECK(made >= 18);
}

// The Salvage tab's "Salvage All Junk" (admin request 269): one request
// salvages only white junk with something in it; gear (green or not), an
// equipped item, junk in any loadout, quest items, junk a quest still wants,
// paper, someone else's id and a second copy of an id are refused even when
// sent, and counted; the materials and experience equal salvaging the same
// junk one at a time; an empty list does nothing.
void test_salvage_all_junk() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook professions;
    professions.load(root / "game" / "professions" / "professions.ini");
    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");

    // Which junk it takes (core salvage_junk): white junk with something in it.
    {
        const ItemDef* hide = catalog.find("junk_womp_rat_hide");
        const ItemDef* leaflet = catalog.find("junk_dissident_leaflet");
        const ItemDef* rifle = catalog.find("wp_rifle_e11");
        CHECK(hide != nullptr && leaflet != nullptr && rifle != nullptr);
        if (hide == nullptr || leaflet == nullptr || rifle == nullptr) return;
        CHECK(salvage_junk(*hide, ItemGrade::standard));  // (junk takes no grade of its own)
        CHECK(!salvage_junk(*leaflet, ItemGrade::flawed));
        CHECK(!salvage_junk(*rifle, ItemGrade::flawed));
        ItemDef fine_junk = *hide;
        fine_junk.grade = ItemGrade::fine;
        CHECK(!salvage_junk(fine_junk, ItemGrade::flawed));
        fine_junk.grade = ItemGrade::flawed;
        CHECK(salvage_junk(fine_junk, ItemGrade::flawed));
    }

    const auto dir = std::filesystem::temp_directory_path() / "swbfo_salvage_junk";
    std::filesystem::create_directories(dir);
    {
        std::ofstream(dir / "q.ini") << "[quest]\nId = hides\nTitle = Hides\n"
                                        "[step]\nKind = collect\nItem = junk_worrt_hide\nCount = 10\nText = Collect hides\n"
                                        "[step]\nKind = deliver\nItem = junk_worrt_hide\nCount = 10\nNpc = Bolo Dreel\n"
                                        "Text = Bring them\n";
    }
    QuestBook quests;
    quests.load(dir / "q.ini");

    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    // The same junk for both: one salvages it all at once, one one at a time.
    const char* junk[] = {"junk_womp_rat_hide", "junk_kreetle_shell", "junk_broken_blaster",
                          "junk_bantha_fur",    "junk_ronto_bone",    "junk_womp_rat_hide"};
    const auto make = [&](const char* name, std::vector<uint64_t>& ids) {
        const CharacterRecord rec = store.create(name, {0, 0, 0}, 0);
        store.set_extra(rec.id, "perks:salvaging", "salvage_scrapper");
        for (const char* id : junk) ids.push_back(store.grant_item({0, rec.id, id}).id);
        return rec;
    };
    std::vector<uint64_t> batch_junk, single_junk;
    const CharacterRecord junker = make("Junker", batch_junk);
    const CharacterRecord single = make("Single", single_junk);
    // The junker's others, every one refused.
    const uint64_t rifle = store.grant_item({0, junker.id, "wp_rifle_e11"}).id;           // green gear
    const uint64_t worn = store.grant_item({0, junker.id, "wp_pistol_dh17"}).id;          // equipped
    const uint64_t kept = store.grant_item({0, junker.id, "junk_squill_skull"}).id;       // junk in a loadout
    const uint64_t ledger = store.grant_item({0, junker.id, "quest_valarian_ledger"}).id; // a quest item
    const uint64_t wanted = store.grant_item({0, junker.id, "junk_worrt_hide"}).id;       // a quest wants it
    const uint64_t paper = store.grant_item({0, junker.id, "junk_dissident_leaflet"}).id; // nothing in it
    const uint64_t theirs = store.grant_item({0, single.id, "junk_mott_hide"}).id;        // not the junker's
    CharacterLoadout lo0;
    lo0.slot_index = 0;
    lo0.sidearm_id = worn;
    store.save_loadout(junker.id, lo0);
    CharacterLoadout lo1;
    lo1.slot_index = 1;
    lo1.name = "Loadout 2";
    lo1.appearance_ids["back"] = kept;
    store.save_loadout(junker.id, lo1);
    store.save_quests(junker.id, std::vector<QuestProgress>{{"hides", 0}});

    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink junker_link{links, {2, 1}};
    net::LoopbackLink single_link{links, {3, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.crafting = &crafting;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_crafting(&crafting, {{"Structure & Machinery Crafting Station", {2, 0, 2}, 4.0, "structure"}});
    server.set_quests(&quests, {}, {});
    GameClient a(junker_link, world, ClientConfig{.server = server_ep, .name = "Junker"});
    GameClient b(single_link, world, ClientConfig{.server = server_ep, .name = "Single"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            a.update(now);
            b.update(now);
        }
    };
    const auto holds = [](const GameClient& c, uint64_t id) {
        return std::any_of(c.items().begin(), c.items().end(), [&](const ItemInstance& i) { return i.id == id; });
    };
    const auto xp = [&](const GameClient& c) {
        const auto* p = server.professions_of(c.entity_id());
        return p ? profession_xp(*p, "salvaging") : int64_t(-1);
    };
    const auto vault = [&](const GameClient& c) {
        std::map<std::string, int64_t> out;
        if (const auto* m = server.materials_of(c.entity_id())) {
            for (const MaterialStack& st : *m) out[st.resource_id] += st.amount;
        }
        return out;
    };
    run(1.0);
    CHECK(a.status() == GameClient::Status::connected && b.status() == GameClient::Status::connected);
    CHECK(holds(a, kept) && holds(a, worn) && holds(a, wanted));
    const size_t a_items = a.items().size();

    // An empty list: nothing (sent raw, as the client never sends one).
    const std::string notice_before = a.player_status().notice;
    junker_link.send(server_ep, net::encode(net::GatherRequest{net::GatherRequest::salvage_junk}));
    run(0.5);
    CHECK(a.items().size() == a_items && xp(a) == 0 && vault(a).empty());
    CHECK(a.player_status().notice == notice_before);

    // One request: the six junk, and every refused one sent too.
    std::vector<uint64_t> sent = batch_junk;
    for (const uint64_t id : {rifle, worn, kept, ledger, wanted, paper, theirs, batch_junk[0]}) sent.push_back(id);
    a.salvage_junk(sent);
    // One at a time, the same six.
    for (const uint64_t id : single_junk) {
        b.salvage_item(id);
        run(0.3);
    }
    run(0.5);
    for (const uint64_t id : batch_junk) CHECK(!holds(a, id));
    for (const uint64_t id : {rifle, worn, kept, ledger, wanted, paper}) CHECK(holds(a, id));
    CHECK(holds(b, theirs));
    CHECK(a.items().size() == a_items - batch_junk.size());
    for (const uint64_t id : single_junk) CHECK(!holds(b, id));
    CHECK(xp(a) > 0 && xp(a) == xp(b));
    CHECK(!vault(a).empty() && vault(a) == vault(b));
    const std::string& told = a.player_status().notice;
    if (!told.starts_with("Salvaged 6 items -> ") || told.find("(8 skipped") == std::string::npos) {
        std::printf("  Salvage All Junk said: %s\n", told.c_str());
    }
    CHECK(told.starts_with("Salvaged 6 items -> ") && told.find("Hide") != std::string::npos);  // (a creature class: "Tatooinian Leathery Hide")
    CHECK(told.find("(8 skipped") != std::string::npos);

    // Nothing left that's junk: refused, said so, nothing gone.
    a.salvage_junk({rifle, wanted});
    run(0.5);
    CHECK(holds(a, rifle) && holds(a, wanted) && a.items().size() == a_items - batch_junk.size());
    CHECK(a.player_status().notice.starts_with("Nothing salvaged (2 skipped"));
    std::filesystem::remove_all(dir);
}

// Sabacc emblems, ship chassis and bodysuits are never sold, salvaged or
// traded (the owner, 2026-12-28): no sell value, nothing in them, No Trade,
// and the server refuses a client that asks anyway; the item stays.
void test_unsellable() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook professions;
    professions.load(root / "game" / "professions" / "professions.ini");
    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");

    SpecialistBook specialists;
    specialists.load(root / "game" / "professions" / "specialists.ini");

    int kinds = 0;
    for (const ItemDef& d : catalog.all()) {
        if (!item_unsellable(d)) continue;
        ++kinds;
        // (A Shipwright's neutral chassis trades; a faction quartermaster's doesn't.)
        const bool crafted_chassis = d.kind == ItemKind::ship_chassis && d.faction == "neutral";
        CHECK(d.sell_value == 0 && item_sell_value(d, ItemGrade::fine, 5) == 0 && !salvageable(d) &&
              item_no_trade(d) != crafted_chassis);
    }
    CHECK(kinds > 100);
    for (const char* id : {"chassis_neutral_z95", "chassis_neutral_yt1300", "chassis_neutral_hutt_heavy"}) {
        const ItemDef* d = catalog.find(id);
        CHECK(d != nullptr && item_unsellable(*d) && !item_no_trade(*d));
    }
    const char* ids[] = {"emblem_anchorhead", "chassis_rebellion_xwing", "suit_imp_stormtrooper"};
    for (const char* id : ids) {
        const ItemDef* d = catalog.find(id);
        CHECK(d != nullptr && item_unsellable(*d));
    }

    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Hoarder", {0, 0, 0}, 0);
    store.set_extra(rec.id, "perks:salvaging", "salvage_scrapper");  // (salvaging learnt)
    std::vector<uint64_t> owned;
    for (const char* id : ids) owned.push_back(store.grant_item({0, rec.id, id}).id);

    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.crafting = &crafting;
    config.specialists = &specialists;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_crafting(&crafting, {{"Structure & Machinery Crafting Station", {2, 0, 2}, 4.0, "structure"}});
    server.set_vendors({{"Junk Dealer", "junk_dealer", {0, 0, 0}, 6.0, ""}, {"Bazaar Terminal", "bazaar", {0, 0, 0}, 6.0, ""}});
    GameClient a(cli_link, world, ClientConfig{.server = server_ep, .name = "Hoarder"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            a.update(now);
        }
    };
    const auto holds = [&](uint64_t id) {
        return std::any_of(a.items().begin(), a.items().end(), [&](const ItemInstance& i) { return i.id == id; });
    };
    const auto told = [&](const char* words) { return a.player_status().notice.find(words) != std::string::npos; };
    run(1.0);
    CHECK(a.status() == GameClient::Status::connected);
    const int64_t credits = a.player_status().credits;
    for (const uint64_t id : owned) {
        a.sell_item(id);
        run(0.3);
        CHECK(holds(id) && told("can't be sold or salvaged"));
        a.salvage_item(id);
        run(0.3);
        CHECK(holds(id) && told("can't be sold or salvaged"));
        net::SpecialistRequest list{net::SpecialistRequest::bazaar_list};
        list.item_id = id;
        list.amount = 100;
        a.specialist_request(list);
        run(0.3);
        CHECK(holds(id) && told("is No Trade"));
    }
    CHECK(server.bazaar_listings().empty());
    a.sell_all_junk();
    a.salvage_junk(owned);
    run(0.5);
    for (const uint64_t id : owned) CHECK(holds(id));
    CHECK(a.player_status().credits == credits);
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // (a crash keeps what's printed)
    test_extraction_rules();
    test_crafting_book();
    test_salvage_yields();
    test_materials();
    test_sqlite_v6_materials_and_presets();
    test_server_client_crafting_loopback();
    test_families();
    test_blueprints();
    test_grandfathered_login();
    test_modules();
    test_marks_modules_and_dyes();
    test_salvage_all_junk();
    test_unsellable();
    return swbfo::test::finish("crafting_test");
}
