// The bot roster, for the Roster Editor (tools/roster): checks a roster file
// and prints the bots it makes, through the game's own code
// (core/bot_roster.h), so what the editor shows is what a battle drafts.
//
//   swbfo_roster check <roster.ini> [--game <dir>] [--catalog items/swg_catalog.ini]
//                      [--bf2-items imported_assets/items]
//   swbfo_roster dump <roster.ini> [same] [--seed 1] [--out <file>]
//
// `check` prints what's wrong, a line each, and exits 1 if anything is.
// `dump` writes JSON: {"problems": [...], "sides": [{faction, bots, hand,
// looks: [{suit, count}], pool: [bot...]}], "items": {suits, weapons,
// shields, armor}}; a file it can't read gives {"error": "..."} and exit 1.
// "-" reads the roster built into this program. Paths are relative to the
// game folder (default: the current directory).
#include "swbfo/core/bot_roster.h"
#include "swbfo/core/items.h"
#include "swbfo/core/loadout.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>

namespace {

namespace core = swbfo::core;
using nlohmann::json;

int usage() {
    std::cerr << "usage: swbfo_roster check|dump <roster.ini | -> [--game <dir>] [--catalog items/swg_catalog.ini]\n"
                 "                    [--bf2-items imported_assets/items] [--seed 1] [--out <file>]\n";
    return 2;
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("can't read " + path.string());
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

double finite(double v) {
    return std::isfinite(v) ? v : 0.0;
}

// A weapon's damage a second while the trigger's held (its clip or heat
// allowing), Standard grade: the wiki's sustained figure, more or less.
double sustained_dps(const core::WeaponDef& w) {
    const int pellets = std::max(1, w.shots_per_salvo);
    const double hit = w.damage * pellets + w.explosion_damage;
    const double delay = std::max(0.01, w.shot_delay);
    if (w.rounds_per_clip > 0) {
        const double shots = std::max(1.0, double(w.rounds_per_clip) / pellets);
        return hit * shots / (shots * delay + w.reload_time);
    }
    if (w.heat_per_shot > 0 && w.heat_recover_rate > 0) {
        const double net = w.heat_per_shot - w.heat_recover_rate * delay;
        if (net > 0) {
            const double shots = std::ceil(1.0 / net);
            return hit * shots / (shots * delay + (1.0 - w.heat_threshold) / w.heat_recover_rate);
        }
    }
    return hit / delay;
}

json items_json(const core::ItemCatalog& catalog) {
    json suits = json::object(), weapons = json::object(), shields = json::object(), armor = json::object();
    for (const core::ItemDef& def : catalog.all()) {
        switch (def.kind) {
        case core::ItemKind::bodysuit:
            if (def.slot == core::full_body_slot) {
                suits[def.id] = {{"name", def.display_name}, {"faction", def.faction}, {"model", def.model_path}};
            }
            break;
        case core::ItemKind::weapon: {
            if (def.slot != "primary" && def.slot != "sidearm" && def.slot != "secondary") break;
            const core::WeaponDef w = catalog.resolve_weapon(def);
            const bool thrown = w.projectile == core::Projectile::grenade;
            weapons[def.id] = {
                {"name", def.display_name},
                {"faction", def.faction},
                {"slot", def.slot},
                {"archetype", def.archetype == core::WeaponArchetype::melee_2h ? "melee_2h"
                              : core::is_melee_archetype(def.archetype)        ? "melee"
                              : def.archetype == core::WeaponArchetype::grenade ? "grenade"
                              : def.archetype == core::WeaponArchetype::placed  ? "placed"
                              : def.archetype == core::WeaponArchetype::gadget  ? "gadget"
                                                                                : "gun"},
                {"projectile", core::projectile_name(w.projectile)},
                {"damage_type", core::damage_type_name(w.damage_type)},
                {"dps", thrown ? 0.0 : finite(sustained_dps(w))},
                {"blast", finite(w.explosion_damage)},
                {"charged", w.max_pressed_time > 0},
                {"battlefront", !def.bf2_base.empty() || def.battlefront},
            };
            break;
        }
        case core::ItemKind::deflector_shield:
            shields[def.id] = {{"name", def.display_name}, {"faction", def.faction}};
            break;
        case core::ItemKind::armor:
            armor[def.id] = {{"name", def.display_name}, {"slot", def.slot}};
            break;
        default:
            break;
        }
    }
    return {{"suits", suits}, {"weapons", weapons}, {"shields", shields}, {"armor", armor}};
}

json bot_json(const core::BotProfileEntry& b) {
    json loadouts = json::array();
    for (const core::BotLoadoutPlan& p : b.plans) {
        loadouts.push_back({{"name", p.name}, {"weapons", p.weapons}, {"shield", p.shield}, {"armor", p.armor}});
    }
    double height = 0.5, muscle = 0.5;
    try {
        const json a = json::parse(b.appearance);
        height = a.value("height", 0.5);
        muscle = a.value("muscle", 0.5);
    } catch (const json::exception&) {
    }
    return {{"name", b.name},
            {"look", b.look},
            {"species", core::species_def(b.species).id},
            {"gender", b.gender == core::Gender::female ? "female" : "male"},
            {"height", height},
            {"muscle", muscle},
            {"gear_tier", b.gear_tier},
            {"hand_made", b.hand_made},
            {"every_match", b.every_match},
            {"loadouts", loadouts}};
}

} // namespace

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    if (argc < 3) return usage();
    const std::string command = argv[1], roster_path = argv[2];
    if (command != "check" && command != "dump") return usage();
    std::string game = ".", catalog_path = "items/swg_catalog.ini", bf2_items = "imported_assets/items", out_path;
    uint32_t seed = 1;
    for (int i = 3; i < argc; ++i) {
        const std::string arg = argv[i];
        const bool has = i + 1 < argc;
        if (arg == "--game" && has) game = argv[++i];
        else if (arg == "--catalog" && has) catalog_path = argv[++i];
        else if (arg == "--bf2-items" && has) bf2_items = argv[++i];
        else if (arg == "--seed" && has) seed = uint32_t(std::stoul(argv[++i]));
        else if (arg == "--out" && has) out_path = argv[++i];
        else return usage();
    }
    const auto emit = [&](const std::string& text) {
        if (out_path.empty()) {
            std::cout << text;
            return true;
        }
        std::ofstream f(out_path, std::ios::binary);
        f << text;
        return bool(f);
    };

    const fs::path root(game);
    core::ItemCatalog catalog;
    core::RosterDef def;
    try {
        catalog.load(root / catalog_path, root / bf2_items);
        def = roster_path == "-" ? core::stock_roster_def() : core::parse_bot_roster(read_file(roster_path), roster_path);
    } catch (const std::exception& e) {
        if (command == "check") {
            std::cout << e.what() << "\n";
        } else {
            emit(json{{"error", e.what()}}.dump() + "\n");
        }
        return 1;
    }
    const std::vector<std::string> problems = core::check_bot_roster(def, &catalog);
    if (command == "check") {
        for (const std::string& p : problems) std::cout << p << "\n";
        return problems.empty() ? 0 : 1;
    }

    const std::vector<core::BotProfileEntry> roster = core::build_bot_roster(def, seed);
    json sides = json::array();
    for (const core::RosterSide& side : def.sides) {
        json pool = json::array();
        std::map<std::string, int> counts;
        for (const core::BotProfileEntry* b : core::roster_for_faction(roster, side.faction)) {
            pool.push_back(bot_json(*b));
            if (!b->hand_made) ++counts[b->look];
        }
        json looks = json::array();
        for (const core::RosterLook& look : side.looks) looks.push_back({{"suit", look.suit}, {"count", counts[look.suit]}});
        sides.push_back({{"faction", side.faction},
                         {"bots", side.bots},
                         {"hand", side.hand.size()},
                         {"looks", looks},
                         {"pool", pool}});
    }
    const json out = {{"problems", problems}, {"sides", sides}, {"items", items_json(catalog)}};
    if (!emit(out.dump() + "\n")) {
        std::cerr << "couldn't write " << out_path << "\n";
        return 1;
    }
    return 0;
}
