// The bot roster, for the Roster Editor (tools/roster): checks a roster file
// and prints the bots it makes, through the game's own code
// (core/bot_roster.h), so what the editor shows is what a battle drafts.
//
//   swbfo_roster check <roster.ini> [--game <dir>] [--catalog items/swg_catalog.ini]
//                      [--bf2-items imported_assets/items]
//   swbfo_roster dump <roster.ini> [same] [--out <file>] [--plans]
//
// `check` prints what's wrong, a line each, and exits 1 if anything is.
// `dump` writes JSON: {"problems": [...], "worn": {bot name: [each loadout's
// worn models]}, "appearance": {bot name: its body's JSON}, "kit_worn":
// {faction: {named loadout: its worn models, on a human man}}, "items": {suits,
// weapons, shields, wearables}, "marks": [{mark, name, level}], "species":
// [...], "grades": [...]}; with --plans, "plans": {bot name: [each loadout
// as built, its named loadout's gear in: {name, weight, weapons: [[id,
// grade] x3], shield: [id, grade], armor: {slot: [id, grade]}, suit, looks:
// {slot: id}}]}; a file it can't read gives {"error": "..."} and exit 1.
// "-" reads the roster built into this program. Paths are relative to the
// game folder (default: the current directory).
//
//   swbfo_roster check-game <game dir>
//
// reads every data file as the server does (the galaxy, each planet's and
// instance's hub with its towns, quests and spawns, the item catalog, the
// roster, professions, specialists, crafting, vehicles, battlefields) and
// prints what can't be read, a line each; exit 1 if anything can't. The Data
// Pond (tools/pond) and the Roster Editor run it on a copy of game/ with their
// drafts in before they commit.
#include "swbfo/core/bot_roster.h"
#include "swbfo/core/conquest.h"
#include "swbfo/core/crafting.h"
#include "swbfo/core/galaxy.h"
#include "swbfo/core/hub.h"
#include "swbfo/core/items.h"
#include "swbfo/core/loadout.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/ships.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/vehicle.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>

namespace {

namespace core = swbfo::core;
using nlohmann::json;

int usage() {
    std::cerr << "usage: swbfo_roster check|dump <roster.ini | -> [--game <dir>] [--catalog items/swg_catalog.ini]\n"
                 "                    [--bf2-items imported_assets/items] [--out <file>] [--plans]\n"
                 "       swbfo_roster check-game <game dir>\n";
    return 2;
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("can't read " + path.string());
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// check-game: each of the game's data files read as the server reads them,
// from the game folder (its loaders' paths are relative to it, as the
// server's are when it runs there). A line for each that can't be.
int check_game(const std::filesystem::path& game) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::current_path(game, ec);
    if (ec) {
        std::cout << "can't open the game folder " << game.string() << ": " << ec.message() << "\n";
        return 1;
    }
    int bad = 0;
    const auto attempt = [&](const std::string& what, const auto& load) {
        try {
            load();
        } catch (const std::exception& e) {
            std::cout << what << ": " << e.what() << "\n";
            ++bad;
        }
    };
    core::ItemCatalog catalog;
    bool have_catalog = false;
    attempt("items/swg_catalog.ini", [&] {
        catalog.load("items/swg_catalog.ini", "imported_assets/items");
        have_catalog = true;
    });
    attempt("items/bot_roster.ini", [&] {
        const core::RosterDef def = core::parse_bot_roster(read_file("items/bot_roster.ini"), "items/bot_roster.ini");
        for (const std::string& p : core::check_bot_roster(def, have_catalog ? &catalog : nullptr)) {
            std::cout << "items/bot_roster.ini: " << p << "\n";
            ++bad;
        }
    });
    std::optional<core::GalaxyConfig> galaxy;
    attempt("hubs/galaxy.ini", [&] { galaxy = core::load_galaxy("hubs/galaxy.ini"); });
    if (galaxy) {
        for (const core::PlanetConfig& planet : galaxy->planets) {
            attempt(planet.name + " (" + planet.hub.lexically_normal().generic_string() + ")",
                    [&] { (void)core::load_hub(planet.hub); });
        }
        for (const core::InstanceConfig& instance : galaxy->instances) {
            attempt(instance.name + " (" + instance.hub.lexically_normal().generic_string() + ")",
                    [&] { (void)core::load_hub(instance.hub); });
        }
    }
    attempt("professions/professions.ini", [&] {
        core::ProfessionBook professions;
        professions.load("professions/professions.ini");
    });
    attempt("professions/specialists.ini", [&] {
        core::SpecialistBook specialists;
        specialists.load("professions/specialists.ini");
    });
    attempt("crafting/resources.ini", [&] {
        core::CraftingBook crafting;
        crafting.load_resources("crafting/resources.ini");
        crafting.load_schematics("crafting/schematics.ini");
    });
    attempt("vehicles/", [&] {
        (void)core::load_vehicle_classes("vehicles");
        (void)core::load_world_ships(core::world_ships_dir("vehicles"));
        (void)core::load_world_ground_vehicles(core::world_ships_dir("vehicles"));
        (void)core::load_world_turrets(core::world_ships_dir("vehicles"));
    });
    if (fs::is_directory("battlefields")) {
        std::vector<fs::path> fields;
        for (const auto& entry : fs::directory_iterator("battlefields")) {
            if (entry.path().extension() == ".ini") fields.push_back(entry.path());
        }
        std::sort(fields.begin(), fields.end());
        for (const fs::path& field : fields) {
            attempt(field.generic_string(), [&] { (void)core::load_battlefield(field); });
        }
    }
    return bad ? 1 : 0;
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

// A loadout as built (dump --plans): what the Roster Editor's tests hold
// its own reading of the file to.
json plan_json(const core::BotLoadoutPlan& p) {
    const auto item = [](const core::BotItem& it) {
        return json::array({it.id, std::string(core::item_grade_name(it.grade))});
    };
    json weapons = json::array();
    for (const core::BotItem& w : p.weapons) weapons.push_back(item(w));
    json armor = json::object(), looks = json::object();
    for (size_t i = 0; i < core::worn_slots.size(); ++i) {
        const std::string slot(core::worn_slots[i]);
        if (!p.armor[i].id.empty()) armor[slot] = item(p.armor[i]);
        if (!p.looks[i].empty()) looks[slot] = p.looks[i];
    }
    return {{"name", p.name}, {"weight", p.weight}, {"weapons", weapons}, {"shield", item(p.shield)},
            {"armor", armor}, {"suit", p.suit}, {"looks", looks}};
}

json items_json(const core::ItemCatalog& catalog) {
    json suits = json::object(), weapons = json::object(), shields = json::object(), wearables = json::object();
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
                              : def.archetype == core::WeaponArchetype::utility ? "utility"
                              : def.archetype == core::WeaponArchetype::gadget  ? "gadget"
                                                                                : "gun"},
                // What a bot uses in its secondary slot (the roster's check says the same).
                {"bot_secondary", def.slot == "secondary" && core::bot_uses_secondary(def)},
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
        default:
            break;
        }
        // What can be worn (armor for its worth, or shown as a look).
        if (core::is_worn_slot(def.slot)) {
            const bool gear = core::item_fits_slot(def, def.slot, false);
            const bool look = core::item_fits_slot(def, def.slot, true) && !def.model_path.empty();
            if (gear || look) {
                json species = json::array();
                for (const core::Species sp : def.species) species.push_back(core::species_def(sp).id);
                wearables[def.id] = {{"name", def.display_name}, {"faction", def.faction},
                                     {"kind", core::item_kind_name(def.kind)}, {"slot", def.slot},
                                     {"gear", gear}, {"look", look}, {"species", species}};
            }
        }
    }
    return {{"suits", suits}, {"weapons", weapons}, {"shields", shields}, {"wearables", wearables}};
}

} // namespace

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    if (argc < 3) return usage();
    const std::string command = argv[1], roster_path = argv[2];
    if (command == "check-game") return argc == 3 ? check_game(roster_path) : usage();
    if (command != "check" && command != "dump") return usage();
    std::string game = ".", catalog_path = "items/swg_catalog.ini", bf2_items = "imported_assets/items", out_path;
    bool with_plans = false;
    for (int i = 3; i < argc; ++i) {
        const std::string arg = argv[i];
        const bool has = i + 1 < argc;
        if (arg == "--plans") with_plans = true;
        else if (arg == "--game" && has) game = argv[++i];
        else if (arg == "--catalog" && has) catalog_path = argv[++i];
        else if (arg == "--bf2-items" && has) bf2_items = argv[++i];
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

    // Each bot's worn models, loadout by loadout: what a battle shows it in;
    // and its body as the client reads it (for the editor's pictures).
    json worn = json::object();
    json appearance = json::object();
    json plans = json::object();
    for (const core::BotProfileEntry& b : core::build_bot_roster(def)) {
        worn[b.name] = core::build_bot_loadouts(b, &catalog).worn;
        appearance[b.name] = b.appearance;
        if (with_plans) {
            json row = json::array();
            for (const core::BotLoadoutPlan& p : b.plans) row.push_back(plan_json(p));
            plans[b.name] = row;
        }
    }
    json species = json::array();
    for (const core::SpeciesDef& sp : core::all_species()) {
        species.push_back({{"id", sp.id}, {"name", sp.display_name}});
    }
    json grades = json::array();
    for (int g = 0; g < core::item_grade_count; ++g) grades.push_back(core::item_grade_name(core::ItemGrade(g)));
    json marks = json::array();
    for (int m = 0; m <= core::max_mark; ++m) {
        marks.push_back({{"mark", m}, {"name", m == 0 ? std::string("Mk 0") : core::mark_name(m)},
                         {"level", core::mark_level(m)}});
    }
    // Each named loadout's worn models, on a human man (its picture).
    json kit_worn = json::object();
    for (const core::RosterSide& s : def.sides) {
        json row = json::object();
        for (const core::BotLoadoutPlan& k : s.kits) {
            core::BotProfileEntry e;
            e.name = k.name;
            e.faction = s.faction;
            e.plans = {k};
            e.fallback = "override:" + s.fallback;
            row[k.name] = core::build_bot_loadouts(e, &catalog).worn.at(0);
        }
        kit_worn[s.faction] = row;
    }
    json out = {{"problems", problems}, {"worn", worn}, {"appearance", appearance}, {"kit_worn", kit_worn},
                {"items", items_json(catalog)}, {"species", species}, {"grades", grades}, {"marks", marks}};
    if (with_plans) out["plans"] = plans;
    if (!emit(out.dump() + "\n")) {
        std::cerr << "couldn't write " << out_path << "\n";
        return 1;
    }
    return 0;
}
