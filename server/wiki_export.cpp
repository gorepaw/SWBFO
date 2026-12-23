// Every weapon's stats as the game works them out (ItemCatalog::resolve_weapon:
// the Battlefront II or archetype base, then the item's multipliers), and each
// armor piece's (resolve_gear's modifiers worn alone), as JSON, for the
// website's wiki (tools/wiki/build_wiki.py --stats) and the Data Pond; and how
// experience works (xp_help.h: the rules as /help xp says them, the level
// curve, u and the level gap), for the wiki's page on it.
//
//   swbfo_wiki_export [--game <game dir>] [--catalog items/swg_catalog.ini]
//                     [--bf2-items imported_assets/items]
//                     [--professions professions/professions.ini] [--out <file>]
//
// Paths are relative to the game folder (default: the current directory).
// A Standard-grade, Mk 0 weapon each: grades move damage by -8% to +16% and
// marks scale it up to x2 at Mk X (see grade_stat_mult, mark_scale).
#include "swbfo/core/items.h"
#include "swbfo/core/loadout.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/xp_help.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {

std::string json_string(std::string_view s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            char buf[8];
            std::snprintf(buf, sizeof buf, "\\u%04x", c);
            out += buf;
        } else {
            out += c;
        }
    }
    return out + "\"";
}

std::string num(double v) {
    if (!std::isfinite(v)) return "null";
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.4g", v);
    return buf;
}

}  // namespace

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    std::string game = ".", catalog_path = "items/swg_catalog.ini", bf2_items = "imported_assets/items", out_path;
    std::string professions_path = "professions/professions.ini";
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const bool has = i + 1 < argc;
        if (arg == "--game" && has) game = argv[++i];
        else if (arg == "--catalog" && has) catalog_path = argv[++i];
        else if (arg == "--bf2-items" && has) bf2_items = argv[++i];
        else if (arg == "--professions" && has) professions_path = argv[++i];
        else if (arg == "--out" && has) out_path = argv[++i];
        else {
            std::cerr << "usage: swbfo_wiki_export [--game <dir>] [--catalog items/swg_catalog.ini]\n"
                         "                         [--bf2-items imported_assets/items]\n"
                         "                         [--professions professions/professions.ini] [--out <file>]\n";
            return 2;
        }
    }
    const fs::path root(game);
    swbfo::core::ItemCatalog catalog;
    catalog.load(root / catalog_path, root / bf2_items);

    std::ostringstream o;
    o << "{\"grade\":\"Standard\",\"mark\":0,\"weapons\":{";
    bool first = true;
    for (const swbfo::core::ItemDef& def : catalog.all()) {
        if (def.kind != swbfo::core::ItemKind::weapon) continue;
        const swbfo::core::WeaponDef w = catalog.resolve_weapon(def, swbfo::core::ItemGrade::standard, 0);
        using swbfo::core::Projectile;
        const int pellets = std::max(1, w.shots_per_salvo);
        const double crit = 1.0 + w.crit_chance * (w.crit_multiplier - 1.0);
        const double hit = w.damage * pellets + w.explosion_damage;  // a shot's damage, every pellet landing
        const double delay = std::max(0.01, w.shot_delay);
        double burst = hit * crit / delay;
        double rate = 1.0 / delay;
        // Sustained: firing until the clip runs dry (and reloading) or the gun overheats (and cools).
        double sustained = burst;
        if (w.rounds_per_clip > 0) {
            const double shots = std::max(1.0, double(w.rounds_per_clip) / pellets);
            sustained = hit * crit * shots / (shots * delay + w.reload_time);
            if (shots < 3) {  // a launcher's one or two shots: its reload sets the pace, not its shot delay
                burst = sustained;
                rate = shots / (shots * delay + w.reload_time);
            }
        } else if (w.heat_per_shot > 0) {
            const double net = w.heat_per_shot - w.heat_recover_rate * delay;
            if (net > 0 && w.heat_recover_rate > 0) {
                const double shots = std::ceil(1.0 / net);
                const double cool = (1.0 - w.heat_threshold) / w.heat_recover_rate;
                sustained = hit * crit * shots / (shots * delay + cool);
            }
        }
        double range = 0;
        if (w.projectile == Projectile::melee || w.projectile == Projectile::saber) range = w.melee_range;
        else if (w.projectile == Projectile::cone) range = w.cone_length;
        else if (w.projectile == Projectile::grenade) range = w.explosion_outer;
        else range = w.bolt_speed * w.bolt_life + 0.5 * w.bolt_acceleration * w.bolt_life * w.bolt_life;

        // Tools (medpacks, repair, dispensers, jump packs, cloaks) do no damage to rate.
        const bool harms = w.projectile == Projectile::bolt || w.projectile == Projectile::missile ||
                           w.projectile == Projectile::grenade || w.projectile == Projectile::melee ||
                           w.projectile == Projectile::saber || w.projectile == Projectile::cone;
        // Thrown and placed explosives (grenades, mines, traps) are rated by their blast, not a rate of fire.
        if (!harms || w.projectile == Projectile::grenade) burst = sustained = 0;
        o << (first ? "" : ",") << json_string(def.id) << ":{";
        first = false;
        o << "\"projectile\":" << json_string(swbfo::core::projectile_name(w.projectile))
          << ",\"damage_type\":" << json_string(swbfo::core::damage_type_name(w.damage_type))
          << ",\"damage\":" << num(w.damage) << ",\"pellets\":" << pellets
          << ",\"damage_far\":" << num(w.damage_final > 0 ? w.damage_final : w.damage)
          << ",\"blast\":" << num(w.explosion_damage) << ",\"blast_radius\":" << num(w.explosion_outer)
          << ",\"rate\":" << num(rate) << ",\"dps\":" << num(burst) << ",\"sustained_dps\":" << num(sustained)
          << ",\"clip\":" << w.rounds_per_clip << ",\"reload\":" << num(w.reload_time)
          << ",\"heat\":" << (w.rounds_per_clip == 0 && w.heat_per_shot > 0 ? "true" : "false")
          << ",\"range\":" << num(range) << ",\"bolt_speed\":" << num(w.bolt_speed)
          << ",\"spread\":" << num(w.yaw_spread) << ",\"headshot\":" << num(w.headshot_multiplier)
          << ",\"crit_chance\":" << num(w.crit_chance) << ",\"vs_vehicles\":" << num(w.vehicle_factor)
          << ",\"vs_shields\":" << num(w.shield_factor) << ",\"vs_armor\":" << num(w.armor_factor) << "}";
    }
    o << "},\"armor\":{";
    // Armor: what each piece does worn alone, through the game's own path (resolve_gear's grade-scaled
    // modifiers, stats_for to apply them, mitigated_damage for what a hit loses). A whole set adds its pieces'
    // shares first (general and typed mitigation each add, capped at max_mitigation, then combine), so
    // a set stops a little more than the pieces' figures combined one by one.
    first = true;
    const swbfo::core::CharacterStats bare;
    for (const swbfo::core::ItemDef& def : catalog.all()) {
        if (def.kind != swbfo::core::ItemKind::armor) continue;
        swbfo::core::Loadout worn;
        worn.gear.push_back(catalog.resolve_gear(def, swbfo::core::ItemGrade::standard, 0));
        const swbfo::core::CharacterStats s = swbfo::core::stats_for(worn);
        o << (first ? "" : ",") << json_string(def.id) << ":{\"stops\":" << num(s.mitigation);
        first = false;
        for (size_t t = 0; t < swbfo::core::damage_type_count; ++t) {
            const auto type = swbfo::core::DamageType(t);
            o << ",\"stops_" << swbfo::core::damage_type_name(type)
              << "\":" << num(1.0 - swbfo::core::mitigated_damage(s, 1.0, type));
        }
        o << ",\"health\":" << num(s.max_health - bare.max_health)
          << ",\"run_speed\":" << num(s.move.run_speed / bare.move.run_speed - 1.0)
          << ",\"sprint\":" << num(s.move.sprint_factor / bare.move.sprint_factor - 1.0)
          << ",\"stamina\":" << num(s.move.energy_restore / bare.move.energy_restore - 1.0) << "}";
    }
    // The knobs items tune weapons by (items.h weapon_knobs), by catalog key:
    // their names for people, and whether layers multiply them.
    o << "},\"knobs\":{";
    first = true;
    for (const swbfo::core::WeaponKnob& k : swbfo::core::weapon_knobs()) {
        o << (first ? "" : ",") << json_string(k.key) << ":{\"label\":" << json_string(k.label)
          << ",\"multiply\":" << (k.combine == swbfo::core::WeaponKnob::Combine::multiply ? "true" : "false") << "}";
        first = false;
    }
    o << "}";
    // How experience works: the rules in words (experience_help, as /help xp),
    // each level's step and total, u by level, and the level gap's share by
    // levels below (content at level 10, under content_top_level's cap).
    swbfo::core::ProfessionBook book;
    const bool have_book = fs::exists(root / professions_path);
    if (have_book) book.load(root / professions_path);
    o << ",\"experience\":{\"rules\":[";
    first = true;
    for (const swbfo::core::XpHelpLine& line : swbfo::core::experience_help(have_book ? &book : nullptr)) {
        o << (first ? "" : ",") << "{\"topic\":" << json_string(line.topic) << ",\"text\":" << json_string(line.text)
          << "}";
        first = false;
    }
    o << "],\"levels\":[";
    for (int l = 1; have_book && l <= swbfo::core::profession_max_level; ++l) {
        o << (l == 1 ? "" : ",") << "[" << l << "," << book.xp_to_next(l) << "," << book.xp_for_level(l) << "]";
    }
    o << "],\"unit\":[";
    for (int l = 1; l <= swbfo::core::profession_max_level; ++l) {
        o << (l == 1 ? "" : ",") << "[" << l << "," << swbfo::core::level_unit_xp(l) << "]";
    }
    o << "],\"gap\":[";
    const swbfo::core::LevelGapShape gap = swbfo::core::level_gap_shape();
    for (int below = 0; below <= gap.floor_from + 1; ++below) {
        o << (below == 0 ? "" : ",") << "[" << below << "," << num(swbfo::core::level_gap_share(10 + below, 10)) << "]";
    }
    o << "],\"top\":" << swbfo::core::content_top_level << ",\"repeat\":" << num(swbfo::core::repeat_share())
      << "}}\n";
    if (out_path.empty()) {
        std::cout << o.str();
    } else {
        std::ofstream f(out_path, std::ios::binary);
        f << o.str();
        if (!f) {
            std::cerr << "couldn't write " << out_path << "\n";
            return 1;
        }
    }
    return 0;
}
