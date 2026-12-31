// Every weapon's stats as the game works them out (ItemCatalog::resolve_weapon:
// the Battlefront II or archetype base, then the item's multipliers), and each
// armor piece's (resolve_gear's modifiers worn alone), as JSON, for the
// website's wiki (tools/wiki/build_wiki.py --stats) and the Data Pond; and how
// experience works (xp_help.h: the rules as /help xp says them, the level
// curve, u and the level gap), for the wiki's page on it; and how companions
// progress (specialist.h: each template's stats by Mk, the Mk curve, grades, leans, sockets, the
// odds of grade and sockets by source, the companion perks and augments), for the wiki's
// Companions page and the Data Pond; and its placed foes as the game stands them up (load_hub, then the
// hub's own gating, fitting and thinning: minibosses' health and experience, camps' veterans, lairs' alphas).
//
//   swbfo_wiki_export [--game <game dir>] [--catalog items/swg_catalog.ini]
//                     [--bf2-items imported_assets/items]
//                     [--professions professions/professions.ini]
//                     [--specialists professions/specialists.ini] [--galaxy hubs/galaxy.ini] [--out <file>]
//
// Paths are relative to the game folder (default: the current directory).
// A Standard-grade, Mk 0 weapon each: grades move damage by -8% to +16% and
// marks scale it up to x2 at Mk X (see grade_stat_mult, mark_scale).
#include "swbfo/core/galaxy.h"
#include "swbfo/core/hub.h"
#include "swbfo/core/items.h"
#include "swbfo/core/loadout.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/wildlife.h"
#include "swbfo/core/xp_help.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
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

using swbfo::core::CompanionGradeOdds;

std::string odds_array(const std::array<double, 4>& odds) {
    std::string out = "[";
    for (size_t i = 0; i < odds.size(); ++i) out += (i ? "," : "") + num(odds[i]);
    return out + "]";
}

// The "companions" block: the Mk curve, grades, leans, sockets, where grade and sockets come from, each
// template's stats at Mk 0, V and X (Standard grade, Balanced, no augments or perks, a droid with no primary
// function), the companion perks and the augments.
void write_companions(std::ostringstream& o, const swbfo::core::SpecialistBook& book) {
    using namespace swbfo::core;
    o << ",\"companions\":{\"max_mark\":" << companion_max_mark << ",\"max_sockets\":" << companion_max_sockets
      << ",\"socket_bonus\":" << num(augment_socket_bonus) << ",\"boss_units\":" << num(companion_boss_units)
      << ",\"dungeon_boss_units\":" << num(companion_dungeon_boss_units)
      << ",\"battle_units_max\":" << num(companion_battle_units_max) << ",\"marks\":[";
    int total = 0;
    for (int m = 0; m <= companion_max_mark; ++m) {
        o << (m ? "," : "") << "{\"mark\":" << m << ",\"name\":" << json_string(m == 0 ? "Mk 0" : mark_name(m))
          << ",\"level\":" << companion_mark_level(m) << ",\"to_next\":" << companion_mark_cost(m)
          << ",\"total\":" << total << ",\"scale\":" << num(mark_scale(m)) << "}";
        total += companion_mark_cost(m);
    }
    o << "],\"grades\":[";
    for (int g = int(ItemGrade::flawed); g <= int(ItemGrade::exceptional); ++g) {
        const auto grade = ItemGrade(g);
        o << (g ? "," : "") << "{\"name\":" << json_string(item_grade_name(grade))
          << ",\"mult\":" << num(grade_stat_mult(grade)) << "}";
    }
    o << "],\"leans\":[";
    for (int l = 0; l < companion_lean_count; ++l) {
        const CompanionLeanMults m = companion_lean_mults(CompanionLean(l));
        o << (l ? "," : "") << "{\"name\":" << json_string(companion_lean_name(CompanionLean(l)))
          << ",\"health\":" << num(m.health) << ",\"damage\":" << num(m.damage) << ",\"speed\":" << num(m.speed)
          << "}";
    }
    // What a kill pays toward a Mk by the gap between its owner's level and the foe's.
    o << "],\"kill_gap\":[";
    for (int below = 0; below <= 14; ++below) {
        o << (below ? "," : "") << "[" << below << "," << num(companion_kill_units(50, 50 - below)) << "]";
    }
    // Hatched: by the samples' quality (a new engineer's usual, a middling one's, a master's best).
    o << "],\"eggs\":[";
    const struct {
        double quality;
        int bio;
        double exceptional;
        const char* label;
    } eggs[] = {{0.3, 10, 1, "Samples of quality 0.3, Bio-Engineer 10"},
                {0.6, 50, 1, "Samples of quality 0.6, Bio-Engineer 50"},
                {0.95, 100, 1, "Samples of quality 0.95, Bio-Engineer 100"},
                {0.95, 100, 2, "Samples of quality 0.95, Bio-Engineer 100, Master Geneticist"}};
    for (size_t i = 0; i < std::size(eggs); ++i) {
        o << (i ? "," : "") << "{\"label\":" << json_string(eggs[i].label) << ",\"quality\":" << num(eggs[i].quality)
          << ",\"bio\":" << eggs[i].bio
          << ",\"grade\":" << odds_array(egg_grade_odds(eggs[i].quality, eggs[i].bio, eggs[i].exceptional))
          << ",\"sockets\":" << odds_array(egg_socket_odds(eggs[i].quality)) << "}";
    }
    // Templates at Mk 0, V and X.
    o << "],\"templates\":{";
    bool first = true;
    for (const CompanionTemplate& tpl : book.companions()) {
        o << (first ? "" : ",") << json_string(tpl.id) << ":{\"kind\":" << json_string(companion_kind_name(tpl.kind))
          << ",\"role\":" << json_string(companion_role_name(tpl.role)) << ",\"tactical\":" << (tpl.tactical() ? "true" : "false")
          << ",\"at\":{";
        first = false;
        bool first_mark = true;
        for (int mark : {0, 5, companion_max_mark}) {
            CompanionRecord rec;
            rec.template_id = tpl.id;
            rec.mark = mark;
            const CompanionStats st = companion_stats(book, tpl, rec);
            o << (first_mark ? "" : ",") << "\"" << mark << "\":{\"health\":" << num(st.max_health)
              << ",\"damage\":" << num(st.damage) << ",\"healing\":" << num(st.healing)
              << ",\"rate\":" << num(1.0 / std::max(0.01, st.attack_cooldown)) << ",\"speed\":" << num(st.speed)
              << ",\"mitigation\":" << num(st.mitigation) << "}";
            first_mark = false;
        }
        o << "}}";
    }
    // The thirty companion perks: by Mk and column, with what each does itself (its behavior).
    o << "},\"perks\":[";
    first = true;
    for (const CompanionPerk& p : book.companion_perks()) {
        o << (first ? "" : ",") << "{\"id\":" << json_string(p.id) << ",\"mark\":" << p.mark
          << ",\"column\":" << p.column << ",\"behavior\":" << json_string(companion_behavior_name(p.behavior)) << "}";
        first = false;
    }
    // The augments, each as a sidegrade: its score is near zero by the budget specialist_test holds them to.
    o << "],\"augments\":[";
    first = true;
    for (const CompanionAugment& a : book.augments()) {
        o << (first ? "" : ",") << "{\"id\":" << json_string(a.id) << ",\"fits\":"
          << json_string(companion_kind_name(a.fits)) << ",\"score\":" << num(companion_augment_score(a)) << "}";
        first = false;
    }
    o << "]}";
}

// The "combat" block: how combat level works (xp_help.h's combat_level_help, as /help combat says it), the
// bonus against NPCs by level (combat_level_bonus: damage dealt x it, damage taken / it; world_growth: NPCs'
// guns) and the level gap's factor (level_damage_factor) by levels above (+) or below (-) the victim.
void write_combat(std::ostringstream& o) {
    using namespace swbfo::core;
    o << ",\"combat\":{\"rules\":[";
    bool first = true;
    for (const XpHelpLine& line : combat_level_help()) {
        o << (first ? "" : ",") << "{\"topic\":" << json_string(line.topic) << ",\"text\":" << json_string(line.text)
          << "}";
        first = false;
    }
    o << "],\"levels\":[";
    first = true;
    std::vector<int> levels{1};
    for (const int l : combat_level_help_levels) levels.push_back(l);
    for (const int l : levels) {
        const double bonus = combat_level_bonus(l);
        o << (first ? "" : ",") << "{\"level\":" << l << ",\"dealt\":" << num(bonus) << ",\"taken\":"
          << num(1.0 / bonus) << ",\"guns\":" << num(l > world_growth_reference ? world_growth(l) : 1.0) << "}";
        first = false;
    }
    o << "],\"gap\":[";
    for (int d = -18; d <= 10; ++d) {
        o << (d == -18 ? "" : ",") << "[" << d << "," << num(level_damage_factor(50 + d, 50)) << "]";
    }
    o << "],\"reference\":" << world_growth_reference << ",\"step\":" << num(level_damage_step)
      << ",\"floor\":" << num(level_damage_floor) << "}";
}

// One planet's or instance's foes as they stand in the game: the types placed in its camps and lairs
// (health, experience, a miniboss's damage and signature), and each camp's and lair's size with its
// veterans or alphas. The numbers are all core's: load_hub (make_minibosses) and then what Hub does to the
// spawns before it populates them (gate_spawns, fit_spawns, thin_ranged_packs, thin_big_packs; hub.cpp).
void write_place(std::ostringstream& o, const std::string& name, bool instance, swbfo::core::HubConfig hub) {
    using namespace swbfo::core;
    o << "{\"place\":" << json_string(name) << ",\"instance\":" << (instance ? "true" : "false");
    WorldSpawns spawns = hub.spawns ? *hub.spawns : WorldSpawns{};
    hub.quests.set_planet(hub.planet);
    if (!hub.planet.empty()) {
        if (!hub.instance) hub.quests.gate_spawns(spawns, &hub.sources);
        hub.quests.fit_spawns(spawns);
    }
    thin_ranged_packs(spawns);
    thin_big_packs(spawns);

    std::set<std::string> placed;
    o << ",\"camps\":[";
    bool first = true;
    for (const CampSpawn& camp : spawns.camps) {
        std::map<std::string, std::pair<int, int>> members;  // id -> {bodies, veterans among them}
        for (size_t i = 0; i < camp.members.size(); ++i) {
            auto& [bodies, veterans] = members[camp.members[i]];
            ++bodies;
            if (camp_member_worth(camp, i) > 1) ++veterans;
            placed.insert(camp.members[i]);
        }
        o << (first ? "" : ",") << "{\"name\":" << json_string(camp.name) << ",\"members\":{";
        first = false;
        bool first_member = true;
        for (const auto& [id, n] : members) {
            o << (first_member ? "" : ",") << json_string(id) << ":[" << n.first << "," << n.second << "]";
            first_member = false;
        }
        o << "}}";
    }
    o << "],\"lairs\":[";
    first = true;
    for (const LairSpawn& lair : spawns.lairs) {
        if (lair.count <= 0) continue;
        placed.insert(lair.type_id);
        o << (first ? "" : ",") << "{\"type\":" << json_string(lair.type_id) << ",\"count\":" << lair.count
          << ",\"alphas\":" << lair.veterans << "}";
        first = false;
    }
    o << "],\"types\":{";
    first = true;
    const auto type = [&](const std::string& id, double health, int64_t xp, bool miniboss, std::string_view signature) {
        o << (first ? "" : ",") << json_string(id) << ":{\"health\":" << std::llround(health) << ",\"xp\":" << xp
          << ",\"miniboss\":" << (miniboss ? "true" : "false");
        if (miniboss) o << ",\"damage\":" << num(miniboss_damage) << ",\"signature\":" << json_string(signature);
        o << "}";
        first = false;
    };
    for (const BanditArchetype& b : spawns.bandits) {
        if (placed.contains(b.id)) type(b.id, b.health, b.xp_reward, b.miniboss, miniboss_signature_gun);
    }
    for (const CreatureArchetype& c : spawns.creatures) {
        if (placed.contains(c.id)) type(c.id, c.health, c.xp_reward, c.miniboss, miniboss_signature_bite);
    }
    o << "}}";
}

// The "spawns" block: every planet of the galaxy file and every instance, loaded as galaxy.cpp loads them.
void write_spawns(std::ostringstream& o, const std::filesystem::path& galaxy_file) {
    using namespace swbfo::core;
    const GalaxyConfig galaxy = load_galaxy(galaxy_file.string());
    o << ",\"spawns\":[";
    bool first = true;
    for (const PlanetConfig& planet : galaxy.planets) {
        HubConfig hub = load_hub(planet.hub);
        hub.planet = planet.stem();
        o << (first ? "" : ",");
        first = false;
        write_place(o, planet.name, false, std::move(hub));
    }
    for (const InstanceConfig& instance : galaxy.instances) {
        HubConfig hub = load_hub(instance.hub);
        hub.planet = instance.stem();
        hub.quests.set_instance(instance.id);
        o << (first ? "" : ",");
        first = false;
        write_place(o, instance.name, true, std::move(hub));
    }
    o << "]";
}

}  // namespace

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    std::string game = ".", catalog_path = "items/swg_catalog.ini", bf2_items = "imported_assets/items", out_path;
    std::string professions_path = "professions/professions.ini", specialists_path = "professions/specialists.ini";
    std::string galaxy_path = "hubs/galaxy.ini";
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const bool has = i + 1 < argc;
        if (arg == "--game" && has) game = argv[++i];
        else if (arg == "--catalog" && has) catalog_path = argv[++i];
        else if (arg == "--bf2-items" && has) bf2_items = argv[++i];
        else if (arg == "--professions" && has) professions_path = argv[++i];
        else if (arg == "--specialists" && has) specialists_path = argv[++i];
        else if (arg == "--galaxy" && has) galaxy_path = argv[++i];
        else if (arg == "--out" && has) out_path = argv[++i];
        else {
            std::cerr << "usage: swbfo_wiki_export [--game <dir>] [--catalog items/swg_catalog.ini]\n"
                         "                         [--bf2-items imported_assets/items]\n"
                         "                         [--professions professions/professions.ini]\n"
                         "                         [--specialists professions/specialists.ini]\n"
                         "                         [--galaxy hubs/galaxy.ini|none] [--out <file>]\n";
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
        // (A burst gun's shots come its SalvoDelay apart, then its ShotDelay.)
        const double delay = std::max(0.01, swbfo::core::full_rate_shot_time(w));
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
      << "}";
    // How companions progress (docs/COMPANIONS.md): every figure from specialist.h's own functions.
    swbfo::core::SpecialistBook specialists;
    if (fs::exists(root / specialists_path)) {
        specialists.load(root / specialists_path);
        write_companions(o, specialists);
    }
    write_combat(o);
    try {
        if (galaxy_path != "none" && fs::exists(root / galaxy_path)) write_spawns(o, root / galaxy_path);
    } catch (const std::exception& e) {
        std::cerr << "swbfo_wiki_export: " << e.what() << "\n";
        return 1;
    }
    o << "}\n";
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
