// docs/BLUEPRINT_SOURCES.md: where every blueprint and every item that isn't
// simply crafted comes from, and the one-source rule (2026-12-21, the
// owner's call): each comes from exactly one place.
//
//   sources_test                 checks the rules (run from the repo root)
//   sources_test --report        also prints the audit (markdown) to stdout
//
// A source is a channel: crafting from a schematic every crafter knows
// ("default"), one quartermaster (a town's, a guild's, a war faction's, a
// token vendor's), the open world's foes ("world drop": any number of loot
// tables, and the hub's own rolls for Sabacc cards, instruments, jewelry and
// Force garb blueprints), the dungeons' foes ("dungeon drop"), quests
// (rewards, choices and grants), or gear vendors and the bazaar's General
// Store ("vendor", one channel: the store lists the vendors' basics).
// Crafting an item from its blueprint is no source of its own, and gear a
// crafter makes (weapons, armor, shields, clothing) dropping as loot is that
// crafter's goods, not a second source (only its blueprint counts).

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/crafting.h"
#include "swbfo/core/items.h"
#include "swbfo/core/loot.h"
#include "swbfo/core/quest.h"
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

struct Sources {
    // channel -> the details seen (tables, quests, towns)
    std::map<std::string, std::set<std::string>> channels;
    void add(const std::string& channel, const std::string& detail) { channels[channel].insert(detail); }
};

struct Audit {
    ItemCatalog catalog;
    CraftingBook book;
    std::map<std::string, Sources> items;  // item id -> its sources
    std::map<std::string, std::vector<std::string>> taught_by;  // schematic id -> blueprint items
    // Every loot table's rare lines, for the odds: (file, table) -> lines.
    struct TableRef {
        std::string file;
        bool dungeon = false;
        const LootTable* table = nullptr;
    };
    std::vector<LootTableSet> table_sets;
    std::vector<TableRef> tables;
};

bool is_dungeon_file(const std::filesystem::path& p) {
    const std::string s = p.generic_string();
    return s.find("/dungeons/") != std::string::npos || s.find("/instances/") != std::string::npos;
}

void load(Audit& a) {
    const auto root = repo_root();
    a.catalog.load(root / "game" / "items" / "swg_catalog.ini");
    a.book.load_resources(root / "game" / "crafting" / "resources.ini");
    a.book.load_schematics(root / "game" / "crafting" / "schematics.ini");

    // Quartermasters, vendors, blueprints' own sellers.
    for (const ItemDef& def : a.catalog.all()) {
        if (!def.teaches.empty()) {
            for (const std::string& s : blueprint_teaches(def)) a.taught_by[s].push_back(def.id);
        }
        if (def.kind == ItemKind::junk || def.kind == ItemKind::quest) continue;
        if (!def.town.empty()) {
            a.items[def.id].add((def.town.starts_with("tokens:") ? "token:" : "qm:") + def.town, "sells");
        } else if (def.cost_faction_points > 0) {
            a.items[def.id].add("qm:faction:" + def.faction, "Faction Points");
        }
        for (const ItemDef::Offer& o : def.offers) a.items[def.id].add("qm:" + o.town, "offer");
        if (gear_vendor_sells(def)) a.items[def.id].add("vendor", def.basic ? "basic" : "gear vendor");
        if (def.kind == ItemKind::ship_chassis && def.cost_credits > 0) a.items[def.id].add("vendor", "flight instructor");
        // The hub's own rolls.
        if (def.kind == ItemKind::sabacc_card && def.grade && *def.grade != ItemGrade::flawed && def.offers.empty()) {
            a.items[def.id].add("drop:world", "any humanoid (Sabacc roll)");
        }
        if (def.kind == ItemKind::instrument && def.drop_level > 0) {
            a.items[def.id].add("drop:world", "any humanoid (instrument roll)");
        }
        if (def.kind == ItemKind::jewelry && def.drop_level > 0) {
            a.items[def.id].add("drop:world", "bosses and tables' JewelryChance");
        }
        if (is_force_garb_blueprint(def)) a.items[def.id].add("drop:world", "Force users");
    }
    // Schematics everyone knows (by level): their outputs' "default" source.
    for (const SchematicDef& s : a.book.schematics()) {
        if (!s.blueprint) a.items[s.output_item].add("default", s.profession);
    }
    // Loot tables, every planet's and dungeon's.
    std::vector<std::filesystem::path> loot_files;
    for (const auto& e : std::filesystem::recursive_directory_iterator(root / "game" / "hubs")) {
        if (e.is_regular_file() && e.path().filename().string().ends_with("_loot.ini")) loot_files.push_back(e.path());
    }
    std::sort(loot_files.begin(), loot_files.end());
    a.table_sets.resize(loot_files.size());
    for (size_t i = 0; i < loot_files.size(); ++i) {
        a.table_sets[i].load(loot_files[i]);
        const bool dungeon_file = is_dungeon_file(loot_files[i]);
        for (const LootTable& t : a.table_sets[i].all()) {
            const bool dungeon = dungeon_file || t.dungeon;
            a.tables.push_back({loot_files[i].filename().string(), dungeon, &t});
            const std::string ch = dungeon ? "drop:dungeon" : "drop:world";
            for (const LootEntry& r : t.rare_pool) a.items[r.item_id].add(ch, t.id);
            for (const LootEntry& r : t.gear_pool) a.items[r.item_id].add(ch + ":gear", t.id);
        }
    }
    // Quests: rewards, choices, grants.
    std::vector<std::filesystem::path> quest_files;
    for (const auto& e : std::filesystem::recursive_directory_iterator(root / "game" / "hubs")) {
        if (!e.is_regular_file() || e.path().extension() != ".ini") continue;
        const std::string g = e.path().generic_string();
        const std::string f = e.path().filename().string();
        if (f.ends_with("_quests.ini") || g.find("/quests/") != std::string::npos || g.find("/starter/") != std::string::npos) {
            quest_files.push_back(e.path());
        }
    }
    for (const auto& f : quest_files) {
        QuestBook book;
        book.load(f);
        for (const QuestDef& q : book.quests()) {
            // The Getting Started line's gifts (a fighter frame, the starter
            // side deck, the Slitherhorn) are a new character's starter kit,
            // as the E-11 they start with is: not a source of their own.
            const bool starter = q.line == "starter";
            const auto give = [&](const std::string& id, const char* how) {
                const ItemDef* def = a.catalog.find(id);
                if (def == nullptr || def->kind == ItemKind::quest || def->kind == ItemKind::junk) return;
                a.items[id].add(starter ? "starter kit" : "quest", q.id + std::string(how));
            };
            for (const std::string& id : q.reward.items) give(id, "");
            for (const std::string& id : q.reward.choices) give(id, " (choice)");
            for (const std::string& id : q.grants) give(id, " (grant)");
        }
    }
}

// The channels that count for the one-source rule: a crafter's gear in a loot
// table's gear pool is their goods (":gear"), not a source, nor is the
// starter kit; the open world's foes and the dungeons' are one source, drops.
std::vector<std::string> counted(const Sources& s) {
    std::vector<std::string> out;
    for (const auto& [ch, _] : s.channels) {
        if (ch.ends_with(":gear") || ch == "starter kit") continue;
        const std::string c = ch.starts_with("drop:") ? "drop" : ch;
        if (std::find(out.begin(), out.end(), c) == out.end()) out.push_back(c);
    }
    return out;
}

// What the rule covers: blueprints and Dye Formulas (anything that Teaches),
// and what no one crafts: Sabacc cards, instruments, jewelry, bodysuits,
// ship chassis, decor and deeds without a schematic.
bool covered(const Audit& a, const ItemDef& def) {
    if (!def.teaches.empty()) return true;
    switch (def.kind) {
    case ItemKind::sabacc_card:
    case ItemKind::instrument:
    case ItemKind::jewelry:
    case ItemKind::bodysuit:
    case ItemKind::ship_chassis:
        return true;
    case ItemKind::decor:
    case ItemKind::deed:
        return a.book.find_schematic("sch_" + def.id) == nullptr;
    default:
        return false;
    }
}

std::string join(const std::vector<std::string>& v, const char* sep = ", ") {
    std::string out;
    for (const std::string& s : v) out += (out.empty() ? "" : sep) + s;
    return out;
}

void check_one_source(const Audit& a, bool report) {
    int covered_n = 0, conflicts = 0;
    for (const ItemDef& def : a.catalog.all()) {
        if (!covered(a, def)) continue;
        ++covered_n;
        // The owner's own exception (2026-12-23, docs/SHIPS.md Part 7): the
        // Z-95 and TIE/In frames are a flight instructor's for Credits and a
        // Shipwright's to craft.
        if (def.id == "chassis_neutral_z95" || def.id == "chassis_neutral_tie_in") continue;
        const auto it = a.items.find(def.id);
        const std::vector<std::string> ch = it == a.items.end() ? std::vector<std::string>{} : counted(it->second);
        if (ch.size() > 1) {
            ++conflicts;
            std::printf("%s has %zu sources: %s\n", def.id.c_str(), ch.size(), join(ch).c_str());
        }
    }
    if (report) std::printf("\none-source: %d items covered, %d with more than one source\n", covered_n, conflicts);
    CHECK(conflicts == 0);

    // Every blueprint schematic is taught by exactly one blueprint item, and
    // none that everyone knows is taught by one.
    int bad = 0;
    for (const SchematicDef& s : a.book.schematics()) {
        const auto it = a.taught_by.find(s.id);
        const size_t n = it == a.taught_by.end() ? 0 : it->second.size();
        if (s.blueprint ? n != 1 : n != 0) {
            ++bad;
            std::printf("%s: blueprint %d, taught by %zu\n", s.id.c_str(), int(s.blueprint), n);
        }
    }
    CHECK(bad == 0);

    // Finished gear (docs/CRAFTING.md, Finished gear): a quartermaster sells
    // it only beside its blueprint, so never one that only drops.
    for (const ItemDef& def : a.catalog.all()) {
        if (def.sold_with_blueprint.empty()) continue;
        const ItemDef* bp = a.catalog.find(def.sold_with_blueprint);
        const bool sold = bp != nullptr && (!bp->town.empty() || bp->cost_faction_points > 0);
        if (!sold) std::printf("%s is sold finished beside %s, which no quartermaster sells\n", def.id.c_str(),
                               def.sold_with_blueprint.c_str());
        CHECK(sold);
    }
}

// The owner's rarity (2026-12-21): out in the open world a blueprint (a
// weapon's, armor's, decor's, clothing's) and a finer Sabacc card are
// extremely rare, and blues and purples far rarer than they were. The
// dungeons' own rewards are as they were.
void check_rarity(const Audit& a) {
    double blue = 0, purple = 0;
    int n = 0;
    for (const Audit::TableRef& t : a.tables) {
        if (t.dungeon) continue;
        const LootTable& tb = *t.table;
        for (const LootEntry& r : tb.rare_pool) {
            const ItemDef* d = a.catalog.find(r.item_id);
            if (d == nullptr) continue;
            const bool blueprint = !d->teaches.empty() && !d->teaches.starts_with(dye_learned_prefix);
            const bool card = d->kind == ItemKind::sabacc_card && d->grade && *d->grade != ItemGrade::flawed;
            // (A boss's table has twice a foe's: 0.02% a kill an Honored blueprint's, 0.04% a boss's.)
            const double most = blueprint ? 0.0004 : card ? 0.001 : 1.0;
            if (r.weight > most + 1e-12) {
                std::printf("%s: %s drops %.4f%% a kill, over %.4f%%\n", tb.id.c_str(), r.item_id.c_str(),
                            100 * r.weight, 100 * most);
                CHECK(false);
            }
            if (blueprint) CHECK(d->drop_only || is_force_garb_blueprint(*d));
        }
        const auto& w = tb.gear_grade_weights;
        const double total = w[0] + w[1] + w[2] + w[3];
        blue += (tb.gear_pool.empty() ? 0 : tb.gear_chance) * w[2] / total;
        purple += (tb.gear_pool.empty() ? 0 : tb.gear_chance) * w[3] / total;
        ++n;
    }
    // (2.8% and 0.28% a kill before 2026-12-21.)
    CHECK(n > 200 && blue / n < 0.015 && purple / n < 0.001);
    // The hub's own roll for a humanoid's finer card: under half a percent.
    CHECK(sabacc_drop_chance(100) <= 0.005 && sabacc_drop_chance(1) <= 0.002);
    CHECK(instrument_drop_chance(100) <= 0.005);
}

// --report: the audit's tables.
void print_report(const Audit& a) {
    // Per profession: schematics everyone knows, by level band, and blueprints.
    struct Count {
        int default_at_1 = 0, default_by_level = 0, blueprint = 0;
        std::map<std::string, int> groups_default;
    };
    std::map<std::string, Count> prof;
    for (const SchematicDef& s : a.book.schematics()) {
        Count& c = prof[s.profession];
        if (s.blueprint) {
            ++c.blueprint;
        } else {
            (s.required_level <= 1 ? c.default_at_1 : c.default_by_level) += 1;
            ++c.groups_default[s.group];
        }
    }
    std::printf("## Schematics by profession\n\n| Profession | Known at level 1 | Learned by level | Blueprints |\n|---|---|---|---|\n");
    for (const auto& [p, c] : prof) {
        std::printf("| %s | %d | %d | %d |\n", p.c_str(), c.default_at_1, c.default_by_level, c.blueprint);
    }
    std::printf("\n### Known without a blueprint, by group\n\n");
    for (const auto& [p, c] : prof) {
        std::printf("- %s:", p.c_str());
        for (const auto& [g, n] : c.groups_default) std::printf(" %s %d;", g.c_str(), n);
        std::printf("\n");
    }
    // Blueprints by source.
    std::map<std::string, int> by_channel;
    std::map<std::string, int> qm_count;  // town key -> wares (blueprints + offers + finished gear)
    for (const ItemDef& def : a.catalog.all()) {
        if (!def.town.empty()) ++qm_count[def.town];
        for (const ItemDef::Offer& o : def.offers) ++qm_count[o.town];
        if (!def.sold_with_blueprint.empty()) {
            const ItemDef* bp = a.catalog.find(def.sold_with_blueprint);
            if (bp && !bp->town.empty()) ++qm_count[bp->town];
            else if (bp && bp->cost_faction_points > 0) ++qm_count["faction:" + bp->faction];
        }
        if (def.town.empty() && def.cost_faction_points > 0) ++qm_count["faction:" + def.faction];
        if (def.teaches.empty()) continue;
        const auto it = a.items.find(def.id);
        const std::vector<std::string> ch = it == a.items.end() ? std::vector<std::string>{} : counted(it->second);
        std::string key = ch.empty() ? "none" : ch.size() > 1 ? "several" : ch[0];
        if (key.starts_with("qm:faction:")) key = "faction quartermaster";
        else if (key.starts_with("qm:group:")) key = "guild quartermaster";
        else if (key.starts_with("qm:")) key = "city quartermaster";
        ++by_channel[(def.teaches.starts_with(dye_learned_prefix) ? "dye formula: " : "blueprint: ") + key];
    }
    std::printf("\n## Blueprints and Dye Formulas by source\n\n| What | Source | Count |\n|---|---|---|\n");
    for (const auto& [k, n] : by_channel) {
        const size_t colon = k.find(':');
        std::printf("| %s | %s | %d |\n", k.substr(0, colon).c_str(), k.substr(colon + 2).c_str(), n);
    }
    std::printf("\n## Quartermaster wares (blueprints, offers, finished gear)\n\n| Quartermaster | Wares |\n|---|---|\n");
    for (const auto& [t, wares] : qm_count) std::printf("| %s | %d |\n", t.c_str(), wares);

    // Odds: rare lines by class, open world.
    struct Odds {
        int lines = 0;
        double sum = 0, lo = 1, hi = 0;
    };
    std::map<std::string, Odds> odds;
    const auto klass = [&](const std::string& id) -> std::string {
        const ItemDef* d = a.catalog.find(id);
        if (d == nullptr) return "unknown";
        if (!d->teaches.empty()) {
            if (d->teaches.starts_with(dye_learned_prefix)) return "dye formula";
            const std::string first = blueprint_teaches(*d).empty() ? "" : blueprint_teaches(*d)[0];
            const ItemDef* out = a.catalog.find(first.substr(4));
            if (out == nullptr) return "blueprint (other)";
            if (out->kind == ItemKind::weapon) return "weapon blueprint";
            if (out->kind == ItemKind::armor || out->kind == ItemKind::deflector_shield) return "armor blueprint";
            if (out->kind == ItemKind::decor) return "decor blueprint";
            if (out->kind == ItemKind::deed) return "deed blueprint";
            return "blueprint (other)";
        }
        if (d->kind == ItemKind::sabacc_card) return "Sabacc card " + std::string(item_grade_name(d->grade.value_or(ItemGrade::flawed)));
        if (d->kind == ItemKind::decor) return "decor";
        return std::string("other");
    };
    for (const Audit::TableRef& t : a.tables) {
        if (t.dungeon) continue;
        for (const LootEntry& r : t.table->rare_pool) {
            Odds& o = odds[klass(r.item_id)];
            ++o.lines;
            o.sum += r.weight;
            o.lo = std::min(o.lo, r.weight);
            o.hi = std::max(o.hi, r.weight);
        }
    }
    std::printf("\n## Open-world rare lines\n\n| Class | Lines | Each, from | to | mean |\n|---|---|---|---|---|\n");
    for (const auto& [k, o] : odds) {
        std::printf("| %s | %d | %.4f%% | %.4f%% | %.4f%% |\n", k.c_str(), o.lines, 100 * o.lo, 100 * o.hi,
                    100 * o.sum / o.lines);
    }
    // A kill's chance of a blue (Fine) or purple (Exceptional) item from the
    // tables' own rolls (gear pool and graded rares), averaged over the open
    // world's tables, and the chance of each class per kill.
    double blue = 0, purple = 0;
    int n = 0;
    std::map<std::string, double> per_kill;
    for (const Audit::TableRef& t : a.tables) {
        if (t.dungeon) continue;
        const LootTable& tb = *t.table;
        const auto& w = tb.gear_grade_weights;
        const double total = w[0] + w[1] + w[2] + w[3];
        double graded = tb.gear_pool.empty() ? 0 : tb.gear_chance;
        std::map<std::string, double> miss;
        for (const LootEntry& r : tb.rare_pool) {
            const ItemDef* d = a.catalog.find(r.item_id);
            if (d && item_takes_grade(*d) && !crafted_grade_only(*d) && d->kind != ItemKind::sabacc_card) graded += r.weight;
            if (d && d->kind == ItemKind::sabacc_card && d->grade == ItemGrade::fine) blue += r.weight;
            if (d && d->kind == ItemKind::sabacc_card && d->grade == ItemGrade::exceptional) purple += r.weight;
            const std::string k = klass(r.item_id);
            miss[k] = (miss.contains(k) ? miss[k] : 1.0) * (1 - r.weight);
        }
        for (const auto& [k, m] : miss) per_kill[k] += 1 - m;
        blue += graded * w[2] / total;
        purple += graded * w[3] / total;
        ++n;
    }
    std::printf("\nOver %d open-world tables, from the tables' own rolls: a kill's chance of a blue item %.3f%%, a purple %.3f%%\n",
                n, 100 * blue / n, 100 * purple / n);
    std::printf("\n| Class | A kill's chance of any, mean over tables |\n|---|---|\n");
    for (const auto& [k, s] : per_kill) std::printf("| %s | %.4f%% |\n", k.c_str(), 100 * s / n);
    // The hub's own rolls.
    std::printf("\nHub rolls (a humanoid's kill): Sabacc card %.3f%% at level 10, %.3f%% at 50, %.3f%% at 90; "
                "open world Gilded share %.1f%%/%.1f%%/%.1f%%, Prismatic %.1f%%/%.1f%%/%.1f%%; instrument %.3f%%/%.3f%%/%.3f%%\n",
                100 * sabacc_drop_chance(10), 100 * sabacc_drop_chance(50), 100 * sabacc_drop_chance(90),
                100 * sabacc_drop_finish_odds(10, open_world_card_finer)[1], 100 * sabacc_drop_finish_odds(50, open_world_card_finer)[1],
                100 * sabacc_drop_finish_odds(90, open_world_card_finer)[1], 100 * sabacc_drop_finish_odds(10, open_world_card_finer)[2],
                100 * sabacc_drop_finish_odds(50, open_world_card_finer)[2], 100 * sabacc_drop_finish_odds(90, open_world_card_finer)[2],
                100 * instrument_drop_chance(10), 100 * instrument_drop_chance(50), 100 * instrument_drop_chance(90));

    // Every schematic known without a blueprint.
    std::printf("\n## Known without a blueprint\n\n| Profession | Level | Group | Schematic | Name |\n|---|---|---|---|---|\n");
    for (const SchematicDef& s : a.book.schematics()) {
        if (s.blueprint) continue;
        std::printf("| %s | %d | %s | %s | %s |\n", s.profession.c_str(), s.required_level, s.group.c_str(),
                    s.id.c_str(), s.name.c_str());
    }

    // Gear vendors' stock, by kind.
    std::map<std::string, int> vendor_kinds;
    std::map<std::string, std::string> vendor_examples;
    for (const ItemDef& def : a.catalog.all()) {
        if (!gear_vendor_sells(def)) continue;
        const std::string k = std::string(item_kind_name(def.kind));
        ++vendor_kinds[k];
        if (vendor_examples[k].size() < 120) vendor_examples[k] += def.id + " ";
    }
    std::printf("\n## Gear vendor stock\n\n| Kind | Items | e.g. |\n|---|---|---|\n");
    for (const auto& [k, count] : vendor_kinds) std::printf("| %s | %d | %s |\n", k.c_str(), count, vendor_examples[k].c_str());

    // Every blueprint: who sells it, at what standing, what it teaches.
    std::printf("\n## Blueprints\n\n| Blueprint | Seller | Standing | Drops from | Teaches | Group |\n|---|---|---|---|---|---|\n");
    for (const ItemDef& def : a.catalog.all()) {
        if (def.teaches.empty() || def.teaches.starts_with(dye_learned_prefix)) continue;
        const std::vector<std::string> taught = blueprint_teaches(def);
        const SchematicDef* s = taught.empty() ? nullptr : a.book.find_schematic(taught[0]);
        const auto it = a.items.find(def.id);
        size_t drops = 0;
        if (it != a.items.end()) {
            for (const auto& [ch, d] : it->second.channels) {
                if (ch.starts_with("drop:") && !ch.ends_with(":gear")) drops += d.size();
            }
        }
        const std::string seller = !def.town.empty() ? def.town : def.cost_faction_points > 0 ? "faction:" + def.faction : "-";
        std::printf("| %s | %s | %s | %zu | %zu | %s |\n", def.id.c_str(), seller.c_str(),
                    std::string(reputation_tier_name(def.required_rank)).c_str(), drops, taught.size(),
                    s ? (s->profession + "/" + s->group).c_str() : "?");
    }

    // Every covered item and its sources.
    std::printf("\n## Every covered item's sources\n\n| Item | Sources |\n|---|---|\n");
    for (const ItemDef& def : a.catalog.all()) {
        if (!covered(a, def)) continue;
        const auto it = a.items.find(def.id);
        std::vector<std::string> parts;
        if (it != a.items.end()) {
            for (const auto& [ch, details] : it->second.channels) {
                if (ch.ends_with(":gear")) continue;
                parts.push_back(ch + (ch.starts_with("drop:") ? " (" + std::to_string(details.size()) + ")" : ""));
            }
        }
        std::printf("| %s | %s |\n", def.id.c_str(), parts.empty() ? "none" : join(parts).c_str());
    }
}

} // namespace

int main(int argc, char** argv) {
    const bool report = argc > 1 && std::string_view(argv[1]) == "--report";
    Audit a;
    load(a);
    if (report) print_report(a);
    check_one_source(a, report);
    check_rarity(a);
    return swbfo::test::finish("sources_test");
}
