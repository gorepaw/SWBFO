// Stage 5 Milestone 3: Loot tables, corpse looting, junk dealer selling, gear
// vendor buying, supply usage, and SQLite credit/item persistence.

#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/ini.h"
#include "swbfo/core/items.h"
#include "swbfo/core/loot.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/server.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/wildlife.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;

namespace {

std::filesystem::path repo_root() {
    auto p = std::filesystem::current_path();
    while (!p.empty() && !std::filesystem::exists(p / "game" / "items" / "swg_catalog.ini")) {
        auto parent = p.parent_path();
        if (parent == p) break;
        p = parent;
    }
    return p;
}

void test_catalog_junk_and_supplies() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");

    const ItemDef* hide = catalog.find("junk_womp_rat_hide");
    CHECK(hide != nullptr);
    CHECK(hide->kind == ItemKind::junk);
    CHECK(hide->sell_value == 22);

    // The vendors' Bacta Stimpack is tactical gear, like a Doctor's medpack.
    const ItemDef* stim = catalog.find("supply_bacta_stim");
    CHECK(stim != nullptr);
    CHECK(stim->kind == ItemKind::weapon);
    CHECK(stim->slot == "secondary");
    CHECK(stim->cost_credits == 45);
    CHECK(stim->sell_value == 15);
    CHECK(stim->heal_amount == 100.0);
    CHECK(stim->carried == 2);

    const ItemDef* rations = catalog.find("supply_field_rations");
    CHECK(rations != nullptr && rations->kind == ItemKind::supply && rations->cost_credits == 25);

    const ItemDef* rifle = catalog.find("wp_carbine_ee3");
    CHECK(rifle != nullptr && rifle->cost_credits == 400 && rifle->sell_value == 100);
}

void test_tatooine_loot_tables() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");

    LootTableSet tables;
    tables.load(root / "game" / "hubs" / "tatooine_loot.ini");
    CHECK(tables.size() >= 19);

    const WorldSpawns spawns = load_world_spawns(root / "game" / "hubs" / "tatooine_spawns.ini");
    for (const CreatureArchetype& c : spawns.creatures) {
        CHECK(!c.loot_table.empty());
        const LootTable* lt = tables.find(c.loot_table);
        CHECK(lt != nullptr);
        for (const LootEntry& e : lt->junk_pool) CHECK(catalog.find(e.item_id) != nullptr);
        for (const LootEntry& e : lt->gear_pool) CHECK(catalog.find(e.item_id) != nullptr);
    }
    for (const BanditArchetype& b : spawns.bandits) {
        CHECK(!b.loot_table.empty());
        const LootTable* lt = tables.find(b.loot_table);
        CHECK(lt != nullptr);
        for (const LootEntry& e : lt->junk_pool) CHECK(catalog.find(e.item_id) != nullptr);
        for (const LootEntry& e : lt->gear_pool) CHECK(catalog.find(e.item_id) != nullptr);
    }

    // Roll 50 times on a bandit table and verify bounds, and grades it gives weight.
    uint64_t rng = 0x123456789ABCDEF0ull;
    const LootTable* tusken = tables.find("loot_tusken_raider");
    CHECK(tusken != nullptr);
    int gear_drops = 0;
    for (int i = 0; i < 50; ++i) {
        const RolledLoot r = tables.roll("loot_tusken_raider", rng);
        CHECK(r.credits >= tusken->credits_min && r.credits <= tusken->credits_max);
        CHECK(int(r.items.size()) >= tusken->junk_rolls_min);
        for (const RolledLootItem& it : r.items) {
            const ItemDef* def = catalog.find(it.def_id);
            CHECK(def != nullptr);
            if (def->kind != ItemKind::junk) {
                ++gear_drops;
                CHECK(it.grade != ItemGrade::legendary && tusken->gear_grade_weights[size_t(it.grade)] > 0);
            } else {
                CHECK(it.grade == ItemGrade::standard);
            }
        }
    }
    CHECK(gear_drops > 0);
}

// A miniboss (make_minibosses, admin report 387) rolls its table's gear for
// sure: a table that drops gear one time in ten (or never) drops it every time.
void test_sure_gear_roll() {
    const std::filesystem::path ini = std::filesystem::temp_directory_path() / "swbfo_loot_sure_test.ini";
    {
        std::ofstream out(ini);
        out << "[loot_table]\nId = seldom\nJunkMin = 0\nGearChance = 0.1\nGear = wp_rifle_e11\n"
            << "[loot_table]\nId = never\nJunkMin = 0\nGearChance = 0\nGear = wp_rifle_e11\n";
    }
    LootTableSet tables;
    tables.load(ini);
    std::filesystem::remove(ini);
    uint64_t rng = 7;
    int plain = 0;
    for (int i = 0; i < 100; ++i) {
        plain += int(tables.roll("seldom", rng, 20).items.size());
        CHECK(tables.roll("seldom", rng, 20, true).items.size() == 1);
        CHECK(tables.roll("never", rng, 20).items.empty());
        CHECK(tables.roll("never", rng, 20, true).items.size() == 1);
    }
    CHECK(plain > 0 && plain < 30);
}

// A table's gear drops at Mk tiers between GearMarkMin and GearMarkMax.
void test_loot_marks() {
    const std::filesystem::path ini = std::filesystem::temp_directory_path() / "swbfo_loot_marks_test.ini";
    {
        std::ofstream out(ini);
        out << "[loot_table]\nId = marked\nJunkMin = 0\nGearChance = 1\nGearMarkMin = 3\nGearMarkMax = 5\n"
            << "Gear = wp_rifle_e11\n"
            << "[loot_table]\nId = mk7\nJunkMin = 0\nGearChance = 1\nGearMarkMin = 7\nGearMarkMax = 7\n"
            << "Gear = wp_rifle_e11\n"
            << "[loot_table]\nId = plain\nJunkMin = 0\nGearChance = 1\nGearMarkMax = 14\nGear = wp_rifle_e11\n"
            << "[loot_table]\nId = fine\nJunkMin = 0\nGearChance = 1\nGearGrades = 0 0 1 0\nGear = wp_rifle_e11\n"
            << "[loot_table]\nId = split\nJunkMin = 0\nGearChance = 1\nGearGrades = 1 0 0 1\nGear = wp_rifle_e11\n";
    }
    LootTableSet tables;
    tables.load(ini);
    std::filesystem::remove(ini);
    CHECK(tables.find("plain")->gear_mark_max == max_mark && !tables.find("plain")->mark_by_level);
    CHECK(tables.find("fine")->mark_by_level && !tables.find("marked")->mark_by_level);
    uint64_t rng = 99;
    std::array<int, max_mark + 1> seen{};
    for (int i = 0; i < 200; ++i) {
        const RolledLoot r = tables.roll("marked", rng);
        CHECK(r.items.size() == 1 && r.items[0].mark >= 3 && r.items[0].mark <= 5);
        ++seen[size_t(r.items[0].mark)];
        CHECK(tables.roll("mk7", rng).items[0].mark == 7);
    }
    CHECK(seen[3] > 0 && seen[4] > 0 && seen[5] > 0);
    // A table naming no marks drops its foe's level's (Mk V from 50 to 59);
    // one that names them ignores the level.
    CHECK(loot_mark_for_level(0) == 0 && loot_mark_for_level(9) == 0 && loot_mark_for_level(10) == 1);
    CHECK(loot_mark_for_level(55) == 5 && loot_mark_for_level(59) == 5 && loot_mark_for_level(100) == max_mark);
    for (const auto& [level, mark] : std::array<std::pair<int, int>, 5>{{{0, 0}, {1, 0}, {50, 5}, {59, 5}, {90, 9}}}) {
        CHECK(tables.roll("fine", rng, level).items[0].mark == mark);
        CHECK(tables.roll("mk7", rng, level).items[0].mark == 7);
    }

    // GearGrades weighs Flawed, Standard, Fine, Exceptional.
    std::array<int, item_grade_count> grades{};
    for (int i = 0; i < 200; ++i) {
        CHECK(tables.roll("fine", rng).items[0].grade == ItemGrade::fine);
        ++grades[size_t(tables.roll("split", rng).items[0].grade)];
    }
    CHECK(grades[0] > 50 && grades[3] > 50 && grades[0] + grades[3] == 200);
    const auto throws = [&](const std::string& text) {
        {
            std::ofstream out(ini);
            out << text;
        }
        bool threw = false;
        try {
            LootTableSet bad;
            bad.load(ini);
        } catch (const std::exception&) {
            threw = true;
        }
        std::filesystem::remove(ini);
        return threw;
    };
    CHECK(throws("[loot_table]\nId = bad\nGearGrades = 1 2\n"));
    // Rare takes an item and a chance above 0, up to 1.
    CHECK(throws("[loot_table]\nId = bad\nRare = bp_wp_rifle_e11\n"));
    CHECK(throws("[loot_table]\nId = bad\nRare = bp_wp_rifle_e11 0\n"));
    CHECK(throws("[loot_table]\nId = bad\nRare = bp_wp_rifle_e11 1.5\n"));
}

// Rare finds are each their own roll; gear among them is graded and marked as
// the gear pool's; settle_loot puts each item in order by what it is.
void test_loot_rares() {
    const std::filesystem::path ini = std::filesystem::temp_directory_path() / "swbfo_loot_rares_test.ini";
    {
        std::ofstream out(ini);
        out << "[loot_table]\nId = rares\nJunkMin = 0\nGearGrades = 0 0 1 0\nJewelryChance = 0.25\n"
            << "Rare = bp_wp_rifle_e11 1\nRare = wp_rifle_e11 1\nRare = sabacc_double_gilded 1\n"
            << "Rare = supply_field_rations 1\nRare = junk_krayt_pearl 0.1\n";
    }
    LootTableSet tables;
    tables.load(ini);
    std::filesystem::remove(ini);
    const LootTable* t = tables.find("rares");
    CHECK(t != nullptr && t->rare_pool.size() == 5 && std::abs(t->jewelry_chance - 0.25) < 1e-9);
    CHECK(std::abs(t->rare_pool[4].weight - 0.1) < 1e-9);

    ItemCatalog catalog;
    catalog.load(repo_root() / "game" / "items" / "swg_catalog.ini");
    uint64_t rng = 31337;
    int pearls = 0;
    for (int i = 0; i < 2000; ++i) {
        RolledLoot r = tables.roll("rares", rng, 64);
        settle_loot(catalog, r);
        CHECK(r.items.size() >= 4);
        std::map<std::string, RolledLootItem> got;
        for (const RolledLootItem& it : r.items) got[it.def_id] = it;
        CHECK(got.contains("bp_wp_rifle_e11") && got.at("bp_wp_rifle_e11").mark == 0 &&
              got.at("bp_wp_rifle_e11").grade == ItemGrade::standard);
        CHECK(got.contains("wp_rifle_e11") && got.at("wp_rifle_e11").mark == 6 &&
              got.at("wp_rifle_e11").grade == ItemGrade::fine);
        CHECK(got.contains("sabacc_double_gilded") && got.at("sabacc_double_gilded").grade == ItemGrade::fine &&
              got.at("sabacc_double_gilded").mark == 0);
        CHECK(got.contains("supply_field_rations") && got.at("supply_field_rations").mark == 0);
        pearls += got.contains("junk_krayt_pearl");
    }
    CHECK(pearls > 140 && pearls < 270);  // ~10%

    // A table's jewelry: its chance, the piece for the level's tiers.
    int jewels = 0;
    for (int i = 0; i < 4000; ++i) {
        CHECK(!roll_jewelry_piece(catalog, 30, 0.0, rng) && !roll_jewelry_piece(catalog, 0, 1.0, rng));
        if (const auto j = roll_jewelry_piece(catalog, 30, 0.25, rng)) {
            const ItemDef* def = catalog.find(j->def_id);
            CHECK(def && def->kind == ItemKind::jewelry && def->drop_level > 0 && def->drop_level <= 30);
            ++jewels;
        }
    }
    CHECK(jewels > 850 && jewels < 1150);
}

// MostItems (bug report 150): the most items a kill drops, the last rolled
// kept (rares before gear, gear before junk); none said, no limit. The open
// world's tables say 2 and one junk roll, and take half the credits they did;
// the instances' and the open-world dungeons' say nothing.
void test_loot_most_items() {
    const std::filesystem::path ini = std::filesystem::temp_directory_path() / "swbfo_loot_most_test.ini";
    {
        std::ofstream out(ini);
        out << "[loot_table]\nId = capped\nJunkMin = 3\nMostItems = 2\nJunk = junk_worrt_hide 1\n"
            << "GearChance = 1\nGear = wp_rifle_e11\nRare = bp_wp_rifle_e11 1\n"
            << "[loot_table]\nId = open\nJunkMin = 3\nJunk = junk_worrt_hide 1\nGearChance = 1\nGear = wp_rifle_e11\n";
    }
    LootTableSet tables;
    tables.load(ini);
    std::filesystem::remove(ini);
    CHECK(tables.find("capped") && tables.find("capped")->most_items == 2);
    CHECK(tables.find("open") && tables.find("open")->most_items == 0);
    uint64_t rng = 99;
    RolledLoot r = tables.roll("capped", rng);
    CHECK(r.items.size() == 5);  // (the table's roll isn't capped: the hub's kill is, with its own finds)
    r.items.push_back({"sabacc_double_gilded"});
    cap_loot(r, tables.find("capped")->most_items);
    CHECK(r.items.size() == 2 && r.items[0].def_id == "bp_wp_rifle_e11" && r.items[1].def_id == "sabacc_double_gilded");
    RolledLoot open = tables.roll("open", rng);
    cap_loot(open, tables.find("open")->most_items);
    CHECK(open.items.size() == 4);
    RolledLoot one{0, {{"junk_worrt_hide"}}};
    cap_loot(one, 2);
    CHECK(one.items.size() == 1);

    // The data: every open-world table but the dungeons' drops one junk roll
    // and at most 2 items; the instances' are as they were.
    const auto root = repo_root();
    for (const char* planet : {"corellia", "dantooine", "dathomir", "endor", "lok", "naboo", "rori", "talus",
                               "tatooine", "yavin4"}) {
        LootTableSet planet_tables;
        planet_tables.load(root / "game" / "hubs" / (std::string(planet) + "_loot.ini"));
        for (const LootTable& t : planet_tables.all()) {
            const bool dungeon = t.id.starts_with("loot_dwb_") || t.id.starts_with("loot_geo_");
            // (Bug report 162: Dungeon = yes on the dungeons' tables only.)
            if (dungeon ? t.most_items != 0 : (t.most_items != 2 || t.junk_rolls_max > 1)) {
                std::fprintf(stderr, "%s: %s MostItems %d, JunkMax %d\n", planet, t.id.c_str(), t.most_items,
                             t.junk_rolls_max);
                CHECK(false);
            }
            if (t.dungeon != dungeon) {
                std::fprintf(stderr, "%s: %s Dungeon %s\n", planet, t.id.c_str(), t.dungeon ? "yes" : "no");
                CHECK(false);
            }
        }
    }
    LootTableSet corvette;
    corvette.load(root / "game" / "hubs" / "dungeons" / "corvette_loot.ini");
    for (const LootTable& t : corvette.all()) CHECK(t.most_items == 0 && !t.dungeon);

    // Bug report 162: the open world's Fine and Exceptional weights are half
    // what they were, given to Standard (the Desert Demons' 10 40 40 10); on
    // 2026-12-21 (docs/BLUEPRINT_SOURCES.md) Fine's 0.4 of that and
    // Exceptional's a quarter, the rest Standard again (10 65 20 5 before).
    LootTableSet tatooine;
    tatooine.load(root / "game" / "hubs" / "tatooine_loot.ini");
    const LootTable* demons = tatooine.find("loot_desert_demon");
    CHECK(demons && (demons->gear_grade_weights == std::array<double, 4>{10, 80.75, 8, 1.25}));
}

// Every item a hub's data names is in the catalog: an unknown id drops loot with
// no definition, and arms a bandit with the fallback blaster instead.
void test_hub_data_names_known_items() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");

    const auto known = [&](const std::string& id, const std::string& file) {
        const bool found = catalog.find(id) != nullptr;
        if (!found) std::fprintf(stderr, "%s names an unknown item: %s\n", file.c_str(), id.c_str());
        return found;
    };
    int files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(root / "game" / "hubs")) {
        const std::string name = entry.path().filename().string();
        if (name.ends_with("_loot.ini")) {
            LootTableSet tables;
            tables.load(entry.path());
            const Ini ini = Ini::load(entry.path());
            for (const Ini::Section& s : ini.sections()) {
                const LootTable* t = tables.find(s.get("Id").value_or(""));
                if (t == nullptr) continue;
                for (const LootEntry& e : t->junk_pool) CHECK(known(e.item_id, name));
                for (const LootEntry& e : t->gear_pool) CHECK(known(e.item_id, name));
                for (const LootEntry& e : t->rare_pool) CHECK(known(e.item_id, name));
            }
        } else if (name.ends_with("_spawns.ini")) {
            for (const BanditArchetype& b : load_world_spawns(entry.path()).bandits) CHECK(known(b.weapon_id, name));
        } else if (name.ends_with("_quests.ini")) {
            QuestBook quests;
            quests.load(entry.path());
            for (const QuestDef& q : quests.quests()) {
                for (const std::string& id : q.reward.items) CHECK(known(id, name));
                for (const QuestStep& step : q.steps) {
                    if (step.kind == QuestStepKind::collect || step.kind == QuestStepKind::deliver) {
                        CHECK(known(step.target, name));
                    }
                }
            }
        } else {
            continue;
        }
        ++files;
    }
    CHECK(files >= 30);

    // Every creature and outlaw a planet's hub spawns (its Spawns, and the
    // faction terminals' troopers) names a table in the hub's own LootTables
    // (a hub loads only its planet's), and every table has something to
    // grind for: gear (its Mk the foe's level's), a rare find and jewelry.
    int hubs = 0;
    struct CreatureJunk {
        std::string hub, id, name, template_path, junk_id, junk_name;
    };
    std::vector<CreatureJunk> creature_junk;  // every junk item every spawned creature can drop
    for (const auto& entry : std::filesystem::directory_iterator(root / "game" / "hubs")) {
        if (entry.path().extension() != ".ini") continue;
        const Ini ini = Ini::load(entry.path());
        const Ini::Section* hub = ini.section("hub");
        const auto loot_file = hub ? hub->get("LootTables") : std::nullopt;
        if (!loot_file) continue;
        ++hubs;
        const std::string name = entry.path().filename().string();
        LootTableSet tables;
        tables.load(entry.path().parent_path() / *loot_file);
        WorldSpawns spawns;
        for (const auto& [k, v] : hub->values) {
            if (k != "Spawns") continue;
            WorldSpawns more = load_world_spawns(entry.path().parent_path() / v);
            spawns.creatures.insert(spawns.creatures.end(), more.creatures.begin(), more.creatures.end());
            spawns.bandits.insert(spawns.bandits.end(), more.bandits.begin(), more.bandits.end());
        }
        // The faction troopers, brought up to the planet as the hub does: none
        // below its lowest outlaw.
        {
            int floor = 0;
            for (const BanditArchetype& b : spawns.bandits) {
                if (!b.boss) floor = floor == 0 ? b.level : std::min(floor, b.level);
            }
            std::vector<BanditArchetype> troops = load_world_spawns(root / "game" / "hubs" / "faction_troops.ini").bandits;
            scale_troops_to_planet(troops, spawns.bandits);
            for (const BanditArchetype& t : troops) {
                if (t.level < floor) std::fprintf(stderr, "%s: %s fights at %d, under %d\n", name.c_str(), t.id.c_str(), t.level, floor);
                CHECK(t.level >= floor);
            }
            spawns.bandits.insert(spawns.bandits.end(), troops.begin(), troops.end());
        }
        const auto has_table = [&](const std::string& type, const std::string& table) {
            const bool found = tables.find(table) != nullptr;
            if (!found) std::fprintf(stderr, "%s: %s's loot table '%s' isn't in %s\n", name.c_str(), type.c_str(),
                                     table.c_str(), loot_file->c_str());
            return found;
        };
        for (const CreatureArchetype& c : spawns.creatures) {
            CHECK(has_table(c.id, c.loot_table));
            // Only humanoids carry credits: a creature's (or a droid's) table has none.
            const LootTable* t = tables.find(c.loot_table);
            if (t && t->credits_max > 0) {
                std::fprintf(stderr, "%s: %s drops credits (%s)\n", name.c_str(), c.id.c_str(), t->id.c_str());
                CHECK(false);
            }
            if (t) {
                for (const LootEntry& e : t->junk_pool) {
                    if (const ItemDef* d = catalog.find(e.item_id)) {
                        creature_junk.push_back({name, c.id, c.name, c.template_path, e.item_id, d->display_name});
                    }
                }
            }
        }
        for (const BanditArchetype& b : spawns.bandits) CHECK(has_table(b.id, b.loot_table));
        for (const LootTable& t : tables.all()) {
            const bool grind = !t.gear_pool.empty() && t.gear_chance > 0 && t.mark_by_level && !t.rare_pool.empty() &&
                               t.jewelry_chance > 0;
            if (!grind) std::fprintf(stderr, "%s: %s has nothing to grind for\n", loot_file->c_str(), t.id.c_str());
            CHECK(grind);
        }
    }
    CHECK(hubs == 10);

    // Admin report 366 (2026-12-29: "why get torn womp rat hide from lizard?"):
    // a creature's junk is named after its own kind or after none. A kind is a
    // word of some spawned creature's Galaxies template (shared_womp_rat.iff:
    // womp, rat), less body parts and words that name no kind; every kind a
    // junk item's name holds must be in the dropping creature's id, name or
    // template. A tempest rill (shared_rill.iff) dropped Torn Womp Rat Hide,
    // a squill a womp rat's hide beside its skull, the Legacy's narglatches
    // and Borvo's rancor Veermok Fangs, Talus's arachnes Decay Mite Shells.
    {
        const auto words = [](std::string_view text) {
            std::vector<std::string> out;
            std::string w;
            for (const char ch : text) {
                if (std::isalnum(static_cast<unsigned char>(ch))) {
                    w += char(std::tolower(static_cast<unsigned char>(ch)));
                } else if (!w.empty()) {
                    out.push_back(std::move(w));
                    w.clear();
                }
            }
            if (!w.empty()) out.push_back(std::move(w));
            return out;
        };
        const auto stem = [](const std::string& path) { return std::filesystem::path(path).stem().string(); };
        // Body parts (shared_tusk_cat.iff isn't every tusk's kind) and words
        // that name no kind (an eg6_power_droid's "power" isn't a Geonosian
        // Power Cube's).
        const std::set<std::string> not_kinds = {
            "shared", "hue", "male", "female", "giant", "greater", "lesser", "minor", "young", "mountain", "desert",
            "swamp", "cave", "queen", "alpha", "power", "droid", "hide", "pelt", "fur", "wool", "scale", "scales",
            "shell", "carapace", "chitin", "pincer", "stinger", "membrane", "wing", "feather", "feathers", "plume",
            "silk", "skin", "bone", "tusk", "horn", "claw", "fang", "tooth", "talon", "skull", "spine", "quill",
            "pearl", "plate", "meat", "haunch"};
        std::set<std::string> kinds;
        for (const CreatureJunk& j : creature_junk) {
            for (const std::string& w : words(stem(j.template_path))) {
                if (!not_kinds.contains(w) && !std::isdigit(static_cast<unsigned char>(w[0]))) kinds.insert(w);
            }
        }
        CHECK(kinds.contains("womp") && kinds.contains("rill") && kinds.contains("veermok"));
        int wrong = 0;
        for (const CreatureJunk& j : creature_junk) {
            std::set<std::string> own;
            for (const std::string& text : {j.id, j.name, stem(j.template_path)}) {
                for (std::string& w : words(text)) own.insert(std::move(w));
            }
            for (const std::string& w : words(j.junk_name)) {
                if (kinds.contains(w) && !own.contains(w)) {
                    std::fprintf(stderr, "%s: %s (%s, %s) drops %s (%s), named after another kind ('%s')\n",
                                 j.hub.c_str(), j.id.c_str(), j.name.c_str(), stem(j.template_path).c_str(),
                                 j.junk_name.c_str(), j.junk_id.c_str(), w.c_str());
                    ++wrong;
                    break;
                }
            }
        }
        CHECK(wrong == 0);
        CHECK(creature_junk.size() > 200);
    }
    CHECK(BanditArchetype{}.weapon_id == "wp_rifle_e11" && catalog.find(BanditArchetype{}.weapon_id) != nullptr);

    // Troopers on a level-79 planet: the stormtrooper (tier 1, level 1, 240
    // health, 60 XP) fights at 79, health and XP times 94 / 19; the squad
    // leader (tier 4) at 82. On a planet whose outlaws start at 3, nothing
    // grows, though the stormtrooper fights at 3. A boss or another trooper
    // doesn't set the floor.
    {
        BanditArchetype trooper;
        trooper.faction = "imperial";
        trooper.level = 1;
        trooper.health = 240;
        trooper.xp_reward = 60;
        BanditArchetype leader = trooper;
        leader.tier = 4;
        leader.level = 10;
        leader.health = 450;
        BanditArchetype outlaw, boss;
        outlaw.level = 79;
        boss.level = 40;
        boss.boss = true;
        std::vector<BanditArchetype> troops{trooper, leader};
        scale_troops_to_planet(troops, {outlaw, boss, trooper});
        CHECK(troops[0].level == 79 && troops[0].health == 1190 && troops[0].xp_reward == 295);
        CHECK(troops[1].level == 82 && troops[1].health > 1700 && troops[1].health < 1800);
        outlaw.level = 3;
        troops = {trooper, leader};
        scale_troops_to_planet(troops, {outlaw});
        CHECK(troops[0].level == 3 && troops[0].health == 240 && troops[0].xp_reward == 60);
        CHECK(troops[1].level == 10 && troops[1].health == 450);
        troops = {trooper};
        scale_troops_to_planet(troops, {});
        CHECK(troops[0].level == 1);
    }
}

void test_corpse_loot_vendor_and_credit_persistence() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_loot_test.sqlite";
    std::filesystem::remove(db_path);

    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");

    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};

    {
        SqliteCharacterStore store(db_path);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};

        ServerConfig scfg;
        scfg.catalog = &catalog;
        scfg.pvp_enabled = false;
        scfg.spawn = {0, 0, 0};

        GameServer server(srv_link, world, scfg, &store);
        server.set_vendors({
            {"Mos Eisley Junk Dealer", "junk_dealer", {12, 0, 0}, 4.0},
            {"Mos Eisley Gear & Supplies", "gear_vendor", {20, 0, 0}, 4.0},
        });

        GameServer::NpcCombatSpec mob_spec;
        mob_spec.actor_kind = 2;
        mob_spec.max_health = 50;
        const uint32_t mob_id = server.add_combat_npc("Lesser Womp Rat", {4, 0, 0}, 0.0, 1, mob_spec);

        server.on_npc_killed = [&](uint32_t npc_entity, uint32_t killer_entity) {
            if (npc_entity == mob_id && killer_entity != 0) {
                server.award_credits(killer_entity, 35);
                server.set_corpse_loot(npc_entity, killer_entity, "Lesser Womp Rat", {4, 0, 0}, {
                    {0, "junk_womp_rat_hide"},
                    {1, "junk_broken_blaster"},
                });
            }
        };

        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "LootHunter"});

        double now = 0.0;
        const auto step_both = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };

        step_both(0.5);
        CHECK(client.status() == GameClient::Status::connected && client.spawned());
        const int64_t start_credits = client.player_status().credits;
        const size_t start_items = client.items().size();
        CHECK(client.vendors().size() == 2);

        // Shoot & kill the womp rat standing at (4, 0, 0)
        const Vec3 pos = client.predicted().position;
        const float aim_yaw = float(std::atan2(-(4.0 - pos.x), -(0.0 - pos.z)));
        client.set_input({.yaw = aim_yaw, .pitch = 0.0, .fire = true});
        step_both(0.6);
        client.set_input({.yaw = aim_yaw});
        step_both(0.2);

        // Credits were auto-looted and corpse loot is replicated
        CHECK(client.player_status().credits == start_credits + 35);
        CHECK(client.corpses().size() == 1);
        CHECK(client.corpses()[0].items.size() == 2);

        // Walk near corpse (4, 0, 0) and loot slot 0, then loot all
        client.set_input({.forward = 1.0, .yaw = aim_yaw});
        step_both(0.8);
        client.set_input({});
        client.take_loot(mob_id, 0);
        step_both(0.25);
        CHECK(client.items().size() == start_items + 1);
        CHECK(client.corpses().size() == 1 && client.corpses()[0].items.size() == 1);

        client.take_loot(mob_id, -1);
        step_both(0.25);
        CHECK(client.items().size() == start_items + 2);
        CHECK(client.corpses().empty());
        CHECK(server.corpse_loot_count() == 0);

        // Walk to Junk Dealer at (12, 0, 0) and sell all junk (+22 +32 = +54 Cr)
        const float east_yaw = float(std::atan2(-1.0, 0.0));
        client.set_input({.forward = 1.0, .yaw = east_yaw});
        for (int i = 0; i < 180 && client.predicted().position.x < 11.0; ++i) {
            step_both(1.0 / 60.0);
        }
        client.set_input({});
        step_both(0.1);
        client.sell_all_junk();
        step_both(0.25);
        CHECK(client.player_status().credits == start_credits + 35 + 22 + 32);
        CHECK(client.items().size() == start_items);

        // Walk to Gear & Supplies Vendor at (20, 0, 0) and buy Field Rations (25 Cr)
        client.set_input({.forward = 1.0, .yaw = east_yaw});
        for (int i = 0; i < 180 && client.predicted().position.x < 19.0; ++i) {
            step_both(1.0 / 60.0);
        }
        client.set_input({});
        step_both(0.1);
        client.buy_item("supply_field_rations", false);
        step_both(0.25);
        CHECK(client.player_status().credits == start_credits + 35 + 54 - 25);
        CHECK(client.items().size() == start_items + 1);

        // Damage player via NPC melee, then eat the rations
        server.npc_melee(mob_id, client.entity_id(), 100.0, DamageType::melee);
        step_both(0.15);
        const double hurt_hp = client.health();
        CHECK(hurt_hp < client.character_stats().max_health);

        uint64_t stim_id = 0;
        for (const ItemInstance& inst : client.items()) {
            if (inst.def_id == "supply_field_rations") {
                stim_id = inst.id;
                break;
            }
        }
        CHECK(stim_id != 0);
        // Just hit: it waits for the fight to be over (food heals out of combat).
        client.use_item(stim_id);
        step_both(0.25);
        CHECK(client.items().size() == start_items + 1);
        step_both(out_of_combat_delay + 0.5);
        const double rested_hp = client.health();
        client.use_item(stim_id);
        step_both(0.25);
        CHECK(client.health() > rested_hp || client.health() >= client.character_stats().max_health);
        CHECK(rested_hp >= hurt_hp);
        CHECK(client.items().size() == start_items);

        client.disconnect();
        step_both(0.1);
    }

    // Reopen SQLite store and verify credits persisted
    {
        SqliteCharacterStore store2(db_path);
        const auto saved = store2.find_by_name("LootHunter");
        CHECK(saved.has_value());
        CHECK(saved->credits == 500 + 35 + 54 - 25);
    }
    std::filesystem::remove(db_path);
}

// Outlaws and troopers drop the Sabacc cards' finer copies: more often and
// finer the higher they are; creatures (level 0) never.
// A corpse's loot (and so its beam) goes only to its owner, from up to 200 m
// off; another player near it is never sent it.
void test_corpse_loot_reach_and_rights() {
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, owner_ep{2, 1}, other_ep{3, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink owner_link{links, owner_ep};
    net::LoopbackLink other_link{links, other_ep};
    ServerConfig scfg;
    scfg.pvp_enabled = false;
    scfg.spawn = {0, 0, 0};
    GameServer server(srv_link, world, scfg);
    GameClient owner(owner_link, world, ClientConfig{.server = server_ep, .name = "BeamOwner"});
    GameClient other(other_link, world, ClientConfig{.server = server_ep, .name = "BeamOther"});
    double now = 0.0;
    const auto step = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            server.update(now);
            owner.update(now);
            other.update(now);
        }
    };
    step(0.5);
    CHECK(owner.spawned() && other.spawned());
    server.set_corpse_loot(0xE0000001u, owner.entity_id(), "Far Rat", {150, 0, 0}, {{0, "junk_womp_rat_hide"}});
    server.set_corpse_loot(0xE0000002u, owner.entity_id(), "Too Far Rat", {-160, 0, -160}, {{0, "junk_womp_rat_hide"}});
    server.set_corpse_loot(0xE0000003u, owner.entity_id(), "Near Rat", {3, 0, 0}, {{0, "junk_womp_rat_hide"}});
    step(0.25);
    const auto has = [](const GameClient& c, uint32_t id) {
        for (const auto& corpse : c.corpses()) if (corpse.entity_id == id) return true;
        return false;
    };
    CHECK(has(owner, 0xE0000001u));   // 150 m off
    CHECK(has(owner, 0xE0000003u));
    CHECK(!has(owner, 0xE0000002u));  // 226 m off
    CHECK(other.corpses().empty());   // not theirs, however near
}

void test_sabacc_drops() {
    ItemCatalog catalog;
    catalog.load(repo_root() / "game" / "items" / "swg_catalog.ini");
    CHECK(sabacc_drop_chance(0) == 0.0);
    // (3% to 10% until 2026-12-21: docs/BLUEPRINT_SOURCES.md.)
    CHECK(std::abs(sabacc_drop_chance(1) - 0.0015) < 1e-9 && std::abs(sabacc_drop_chance(100) - 0.004) < 1e-9);
    const auto low = sabacc_drop_finish_odds(1), high = sabacc_drop_finish_odds(100);
    CHECK(low[2] == 0.0 && sabacc_drop_finish_odds(20)[2] == 0.0 && high[2] > 0.2);
    CHECK(high[1] > low[1] && high[0] < low[0]);
    CHECK(std::abs(high[0] + high[1] + high[2] - 1.0) < 1e-9);
    // Bug report 162: the open world's Gilded and Prismatic shares are half,
    // the rest Silvered.
    const auto open_low = sabacc_drop_finish_odds(1, open_world_card_finer);
    const auto open_high = sabacc_drop_finish_odds(100, open_world_card_finer);
    CHECK(std::abs(open_low[1] - 0.5 * low[1]) < 1e-9 && open_low[2] == 0.0);
    CHECK(std::abs(open_high[1] - 0.5 * high[1]) < 1e-9 && std::abs(open_high[2] - 0.5 * high[2]) < 1e-9);
    CHECK(std::abs(open_high[0] + open_high[1] + open_high[2] - 1.0) < 1e-9);
    const auto count = [&](int level, int kills) {
        std::array<int, 5> by_grade{};
        int doubles = 0, plus_ones = 0;
        uint64_t rng = 12345;
        for (int i = 0; i < kills; ++i) {
            const auto card = roll_sabacc_drop(catalog, level, rng);
            if (!card) continue;
            const ItemDef* def = catalog.find(card->def_id);
            CHECK(def && def->kind == ItemKind::sabacc_card && def->offers.empty() && def->grade == card->grade);
            CHECK(card->grade != ItemGrade::flawed);
            ++by_grade[size_t(card->grade)];
            doubles += card->def_id.starts_with("sabacc_double_");
            plus_ones += card->def_id.starts_with("sabacc_plus_1_");
        }
        return std::tuple{by_grade, doubles, plus_ones};
    };
    const auto [none, d0, p0] = count(0, 5000);
    CHECK(none[1] + none[2] + none[3] == 0);
    const auto [lows, d1, p1] = count(5, 1000000);
    const auto [highs, d2, p2] = count(95, 1000000);
    const int low_total = lows[1] + lows[2] + lows[3], high_total = highs[1] + highs[2] + highs[3];
    CHECK(low_total > 1450 && low_total < 1780);   // ~0.16%
    CHECK(high_total > 3750 && high_total < 4250);  // ~0.4%
    CHECK(lows[3] == 0 && highs[3] > lows[3] && highs[2] > 3 * lows[2]);
    CHECK(p2 > d2);  // the gold cards are rarer
}

// Instruments (docs/PROFESSIONS.md, Instruments): rarer than the cards, from
// humanoid foes only, never the tutorial's Slitherhorn, none above the foe's
// level (the Nalargon from 35), the dearer rarer.
void test_instrument_drops() {
    ItemCatalog catalog;
    catalog.load(repo_root() / "game" / "items" / "swg_catalog.ini");
    CHECK(instrument_drop_chance(0) == 0.0);
    // (0.4% to 1.5% until 2026-12-21.)
    CHECK(std::abs(instrument_drop_chance(1) - 0.0015) < 1e-9 && std::abs(instrument_drop_chance(100) - 0.005) < 1e-9);
    const ItemDef* horn = catalog.find("instrument_slitherhorn");
    CHECK(horn && horn->kind == ItemKind::instrument && horn->drop_level == 0 && gear_vendor_sells(*horn));
    const auto count = [&](int level, int kills) {
        std::map<std::string, int> got;
        uint64_t rng = 777;
        for (int i = 0; i < kills; ++i) {
            if (const auto drop = roll_instrument_drop(catalog, level, rng)) {
                const ItemDef* def = catalog.find(drop->def_id);
                CHECK(def && def->kind == ItemKind::instrument && def->drop_level > 0 && def->drop_level <= level);
                ++got[drop->def_id];
            }
        }
        return got;
    };
    CHECK(count(0, 5000).empty());
    int low_total = 0;
    for (const auto& [id, n] : count(5, 100000)) {
        CHECK(id == "instrument_fizz");  // (the only one dropping that low)
        low_total += n;
    }
    CHECK(low_total > 100 && low_total < 240);  // ~0.17%
    const auto high = count(90, 200000);
    CHECK(high.contains("instrument_nalargon") && !high.contains("instrument_slitherhorn"));
    CHECK(high.at("instrument_fizz") > high.at("instrument_nalargon"));
}

// Jewelry from bosses (docs/ARMOR.md, Jewelry): 5% a boss's kill at level 1
// to 12% at the top, only the tiers the boss has reached, never the quests'
// own jewelry, the higher tiers likelier.
void test_jewelry_drops() {
    ItemCatalog catalog;
    catalog.load(repo_root() / "game" / "items" / "swg_catalog.ini");
    CHECK(jewelry_drop_chance(0) == 0.0);
    CHECK(std::abs(jewelry_drop_chance(1) - 0.05) < 1e-9 && std::abs(jewelry_drop_chance(100) - 0.12) < 1e-9);
    const ItemDef* quest = catalog.find("jw_stolen_ring");
    CHECK(quest && quest->kind == ItemKind::jewelry && quest->drop_level == 0);
    int dropping = 0;
    for (const ItemDef& def : catalog.all()) {
        if (def.kind == ItemKind::jewelry && def.drop_level > 0) ++dropping;
    }
    CHECK(dropping == 150);  // five tiers, three slots, ten attributes
    const ItemDef* ring = catalog.find("jw_corusca_ring_fortitude");
    CHECK(ring && ring->slot == "ring" && ring->drop_level == 80 && ring->modifiers.size() == 2);
    // Bug report 177: no jewel is worthless. Every piece's every stat is at
    // least 1% (a share added) or 2% (a multiplier), so none reads "+0"; a
    // boss's pieces from Duralloy (DropLevel 40) up have a second stat, and
    // each suffix's first stat grows with the tier.
    for (const ItemDef& def : catalog.all()) {
        if (def.kind != ItemKind::jewelry) continue;
        CHECK(!def.modifiers.empty());
        for (const StatModifier& m : def.modifiers) {
            CHECK(std::abs(m.add) >= 0.01 - 1e-9 || std::abs(m.multiply - 1) >= 0.02 - 1e-9);
        }
        if (def.drop_level > 0) CHECK(def.modifiers.size() == (def.drop_level >= 40 ? 2u : 1u));
    }
    const ItemDef* low_str = catalog.find("jw_bronzium_bracelet_strength");
    const ItemDef* top_str = catalog.find("jw_corusca_bracelet_strength");
    CHECK(low_str && top_str && low_str->modifiers.size() == 1 &&
          low_str->modifiers[0].stat == Stat::stagger_resist && std::abs(low_str->modifiers[0].add - 0.08) < 1e-9 &&
          top_str->modifiers[0].stat == Stat::stagger_resist && std::abs(top_str->modifiers[0].add - 0.24) < 1e-9 &&
          top_str->modifiers[1].stat == Stat::explosion_push_resist);
    const ItemDef* low_agi = catalog.find("jw_bronzium_ring_agility");
    const ItemDef* top_agi = catalog.find("jw_corusca_ring_agility");
    CHECK(low_agi && top_agi && low_agi->modifiers[0].stat == Stat::roll_cost &&
          top_agi->modifiers[0].multiply < low_agi->modifiers[0].multiply);
    const auto count = [&](int level, int kills) {
        std::map<std::string, int> got;
        uint64_t rng = 4242;
        for (int i = 0; i < kills; ++i) {
            if (const auto drop = roll_jewelry_drop(catalog, level, rng)) {
                const ItemDef* def = catalog.find(drop->def_id);
                CHECK(def && def->kind == ItemKind::jewelry && def->drop_level > 0 && def->drop_level <= level);
                ++got[drop->def_id];
            }
        }
        return got;
    };
    CHECK(count(0, 5000).empty());
    int low_total = 0;
    for (const auto& [id, n] : count(10, 20000)) {
        CHECK(id.starts_with("jw_bronzium_"));  // (the only tier dropping that low)
        low_total += n;
    }
    CHECK(low_total > 950 && low_total < 1300);  // ~5.6%
    std::map<std::string, int> tier;
    for (const auto& [id, n] : count(90, 50000)) tier[id.substr(3, id.find('_', 3) - 3)] += n;
    CHECK(tier["corusca"] > tier["phrik"] && tier["phrik"] > tier["duralloy"] && tier["duralloy"] > tier["chromium"]);
}

// Dyes (docs/CRAFTING.md, Dyes): each [dye]'s formula, the palettes'
// colors, and what a dyer may use. Every color has one place to come from
// (docs/BLUEPRINT_SOURCES.md): a quartermaster sells each color's formula,
// and the plain neutral shades nobody sells drop, from many tables.
void test_dyes() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    CHECK(catalog.dyes().size() >= 20);
    int known = 0, neutral = 0;
    for (const DyeColor& d : catalog.dyes()) {
        known += d.known;
        neutral += d.neutral;
        const ItemDef* formula = catalog.find(dye_item_id(d.id));
        CHECK(formula && formula->kind == ItemKind::supply && formula->teaches == dye_learned_id(d.id));
        CHECK(formula && formula->display_name == "Dye Formula: " + d.name);
        // A faction's formula isn't a town's too, nor more than one town's.
        CHECK(formula && !(formula->cost_faction_points > 0 && !formula->offers.empty()) &&
              formula->offers.size() <= 1);
    }
    CHECK(known == 2 && neutral >= 8);
    const ItemDef* crimson = catalog.find("dye_crimson");
    CHECK(crimson && crimson->faction == "empire" && crimson->cost_faction_points > 0);
    const ItemDef* rose = catalog.find("dye_rose");
    CHECK(rose && find_offer(*rose, "theed") != nullptr && rose->cost_faction_points == 0);

    // The palettes' entries all name colors; the shirt's is Galaxies' cloth palette.
    const ItemDef* shirt = catalog.find("cloth_shirt_s04");
    CHECK(shirt && shirt->dye_variables.size() == 1);
    if (!shirt || shirt->dye_variables.empty()) return;
    const DyeVariable& var = shirt->dye_variables[0];
    CHECK(var.variable == "index_color_1" && var.palette == "palette/wr_cloth_general.pal");
    const auto* palette = catalog.dye_palette(var.palette);
    CHECK(palette && palette->size() == 96);
    CHECK(catalog.dye_at(var.palette, 12) && catalog.dye_at(var.palette, 12)->id == "crimson");
    CHECK(catalog.dye_at(var.palette, 3) && catalog.dye_at(var.palette, 3)->known);  // Slate
    CHECK(catalog.dye_at(var.palette, 999) == nullptr && catalog.dye_at("palette/none.pal", 1) == nullptr);

    // What a dyer may use: the piece's own, a known color, a learned one; a
    // variable without dye data takes anything.
    const std::vector<std::string> none, learned{"dye:crimson"};
    const DyeColor* refused = nullptr;
    CHECK(dye_allowed(catalog, *shirt, "", none));
    CHECK(dye_allowed(catalog, *shirt, std::format("index_color_1={}", var.default_index), none));
    CHECK(dye_allowed(catalog, *shirt, "index_color_1=3&index_color_9=200", none));
    CHECK(!dye_allowed(catalog, *shirt, "index_color_1=3&index_color_1=12", none, &refused));
    CHECK(refused && refused->id == "crimson");
    CHECK(dye_allowed(catalog, *shirt, "index_color_1=12", learned));
    CHECK(dye_allowed(catalog, *shirt, "index_color_1=500", none));  // (past the listed entries: no color)

    // A formula no quartermaster sells drops (a neutral, from many tables);
    // one that's sold doesn't.
    std::map<std::string, int> dropped;
    for (const auto& entry : std::filesystem::directory_iterator(root / "game" / "hubs")) {
        if (!entry.path().filename().string().ends_with("_loot.ini")) continue;
        LootTableSet tables;
        tables.load(entry.path());
        for (const LootTable& t : tables.all()) {
            for (const LootEntry& e : t.rare_pool) {
                if (e.item_id.starts_with("dye_")) ++dropped[e.item_id];
            }
        }
    }
    for (const DyeColor& d : catalog.dyes()) {
        const int n = dropped[dye_item_id(d.id)];
        const ItemDef* formula = catalog.find(dye_item_id(d.id));
        const bool sold = formula && (formula->cost_faction_points > 0 || !formula->offers.empty());
        if (d.known || sold) {
            if (n != 0) std::fprintf(stderr, "dye %s is sold or known, and drops from %d tables\n", d.id.c_str(), n);
            CHECK(n == 0);  // (nobody needs one, or a quartermaster has it)
        } else {
            if (n < 20) std::fprintf(stderr, "dye %s drops from only %d tables\n", d.id.c_str(), n);
            CHECK(d.neutral && n >= 20);
        }
    }
}

} // namespace

int main() {
    test_catalog_junk_and_supplies();
    test_tatooine_loot_tables();
    test_loot_marks();
    test_sure_gear_roll();
    test_loot_rares();
    test_loot_most_items();
    test_dyes();
    test_sabacc_drops();
    test_instrument_drops();
    test_jewelry_drops();
    test_hub_data_names_known_items();
    test_corpse_loot_vendor_and_credit_persistence();
    test_corpse_loot_reach_and_rights();
    return swbfo::test::finish("loot_test");
}
