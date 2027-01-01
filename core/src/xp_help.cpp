#include "swbfo/core/xp_help.h"

#include <cmath>
#include <format>

#include "swbfo/core/crafting.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/server.h"
#include "swbfo/core/specialist.h"

namespace swbfo::core {

namespace {

// 13140597 -> "13,140,597".
std::string grouped(int64_t n) {
    const std::string digits = std::to_string(n < 0 ? -n : n);
    std::string out;
    for (size_t i = 0; i < digits.size(); ++i) {
        if (i > 0 && (digits.size() - i) % 3 == 0) out += ',';
        out += digits[i];
    }
    return n < 0 ? "-" + out : out;
}

// 0.1 -> "10%".
std::string percent(double share) { return std::format("{}%", std::lround(share * 100)); }

}  // namespace

LevelGapShape level_gap_shape() {
    // Probed from level_gap_share itself, at a content level low enough that
    // the profession's cap (content_top_level) never comes into it.
    constexpr int content = 10;
    LevelGapShape s;
    int over = 0;
    while (over < 60 && level_gap_share(content + over, content) >= 1.0) ++over;
    s.full_until = over - 1;
    s.step = 1.0 - level_gap_share(content + over, content);
    s.floor = level_gap_share(content + 60, content);
    s.floor_from = over;
    while (s.floor_from < 60 && level_gap_share(content + s.floor_from, content) > s.floor) ++s.floor_from;
    return s;
}

double repeat_share() { return double(xp_floor(1'000'000)) / 1'000'000.0; }

std::vector<XpHelpLine> experience_help(const ProfessionBook* book) {
    std::vector<XpHelpLine> out;
    if (book != nullptr) {
        const int64_t total = book->xp_for_level(profession_max_level);
        int half = 1;
        while (half < profession_max_level && book->xp_for_level(half) * 2 < total) ++half;
        out.push_back({"levels", std::format("Each profession levels from 1 to {} on its own experience: {} for level 2, "
                                             "{} in all for level {}. Level {} is halfway there.",
                                             profession_max_level, grouped(book->xp_for_level(2)), grouped(total),
                                             profession_max_level, half)});
    }
    out.push_back({"unit", std::format("Most experience is counted in u, what killing one of a planet's foes at your "
                                       "level teaches: {} at level 1, {} at 50 and {} from level {} on.",
                                       grouped(level_unit_xp(1)), grouped(level_unit_xp(50)),
                                       grouped(level_unit_xp(content_top_level)), content_top_level)});
    const LevelGapShape gap = level_gap_shape();
    out.push_back({"gap", std::format("Content below a profession's level pays less: in full up to {} levels below it, "
                                      "then {} less for each level more, never under {} ({} or more levels below). "
                                      "A profession counts as level {} at most for this. Battles, anything with no "
                                      "level and help given to allies or yourself always pay in full.",
                                      gap.full_until, percent(gap.step), percent(gap.floor), gap.floor_from,
                                      content_top_level)});
    out.push_back({"armor", std::format("Armor learns only from hits you take wearing it: {:g} experience a point of "
                                        "damage out in the world, each enemy teaching at most its kill's experience "
                                        "a life; in battles, 1 u for every {:g} damage taken in lives that hit an "
                                        "enemy. Quest, mission and battle rewards are split between your loadout's "
                                        "weapon and armor professions.",
                                        armor_xp_per_damage, battle_armor_damage_per_unit)});
    out.push_back({"use", std::format("Abilities pay only when they do something. On enemies they pay in u at the "
                                      "enemy's level (in a battle, or on a bot, at your own level in that profession); "
                                      "heals, revives, cleanses, orders, buffs and supplies pay in u at your own level in "
                                      "that profession, whoever they reach, with no level gap: a "
                                      "heal {:g} u for each full health bar it gives back ({:g} for a Doctor's), whatever "
                                      "took it ({} of that on yourself), and a revive as much as a full bar; a Doctor's "
                                      "cleanse {:g} u for each one it frees of something ({} of that on yourself); an order or "
                                      "buff {:g} u for each ally in a fight "
                                      "(up to {} a use; {} of that on yourself, in a fight too); an attack, slow or debuff {:g} u for each "
                                      "enemy in a fight it lands on (up to {}); a scan {:g} u for each enemy it finds "
                                      "that your last scan didn't; an escape or defence {:g} u when you needed it, with an "
                                      "enemy near. "
                                      "The same ability pays for the same target once in {:g} seconds. Force powers "
                                      "pay {} of this (their cooldowns are under a second); Force heals pay in full.",
                                      use_heal_bar_units, use_doctor_heal_bar_units, percent(use_self_heal_share),
                                      use_cleanse_units, percent(use_self_cleanse_share), use_ally_units,
                                      use_most_allies, percent(use_self_buff_share), use_enemy_units, use_most_enemies, use_found_units,
                                      use_escape_units, use_repeat_seconds, percent(use_force_share))});
    out.push_back({"samples", "Each creature gives one DNA sample."});
    out.push_back({"craft", std::format("Crafting teaches its schematic's experience, {} more a Mk. Experimentation "
                                        "Focus multiplies it by the materials the craft takes over a plain one (10 "
                                        "times the materials at full focus, 10 times the experience), so experience "
                                        "per material is the same at any focus.",
                                        percent(double(mark_craft_xp(100, 1) - 100) / 100.0))});
    out.push_back({"dye", std::format("Dyeing teaches only when it changes a piece's colours, each piece once in {:g} "
                                      "minutes: {} experience, or {} for a Master Dyer, whose dyes cost nothing.",
                                      dye_xp_every / 60, grouped(dye_xp), grouped(dye_master_xp))});
    out.push_back({"slice", std::format("Slicing an item teaches in full the first time; re-slicing one that's already "
                                        "sliced teaches {}.",
                                        percent(repeat_share()))});
    out.push_back({"trade", std::format("Merchant experience comes from sales to other players, on the price, counted "
                                        "up to {} times the item's value. A sale pays {} instead once the same seller and "
                                        "buyer have traded {} times that day, or when the buyer sold the same item in the "
                                        "last day.",
                                        trade_value_cap, percent(repeat_share()), trade_pair_daily)});
    out.push_back({"missions", "Mission terminals set their missions at your profession's level, kept within the "
                               "planet's mission band."});
    return out;
}

std::vector<XpHelpLine> combat_level_help() {
    std::vector<XpHelpLine> out;
    out.push_back({"level", "Your combat level is the average of the levels of your weapon's profession and your "
                            "armor's (rounded, halves up); just the armor's with no weapon. Quests, missions and "
                            "foes are levelled against it. A companion fights at its handler's level in Creature "
                            "Handler or Droid Operations, the level its Mk is held to."});
    const int floor_at = int(std::ceil((1.0 - level_damage_floor) / level_damage_step - 1e-9));
    out.push_back({"gap", std::format("Out of battles, damage goes up {} for each combat level you are above whoever "
                                      "you hit, and down {} for each level below, never under {} ({} or more levels "
                                      "below).",
                                      percent(level_damage_step), percent(level_damage_step),
                                      percent(level_damage_floor), floor_at)});
    std::string table;
    for (const int level : {30, 50, 70, 90, 100}) {
        if (!table.empty()) table += ", ";
        table += std::format("x{:.2f} and {} at {}", combat_level_bonus(level), percent(1.0 / combat_level_bonus(level)),
                             level);
    }
    out.push_back({"npc", std::format("Against NPCs your combat level counts on its own as well. NPCs grow faster than "
                                      "gear does, so from level {} on you hit them harder and they hit you softer by "
                                      "the same amount: {}. A fight against an NPC of your own level takes as long "
                                      "and costs about the same share of your health at any level.",
                                      world_growth_reference, table)});
    out.push_back({"guns", std::format("NPCs' guns grow with their level past {}, as creatures' bites do: x{:.1f} at "
                                       "level 50 and x{:.1f} at 90.",
                                       world_growth_reference, world_growth(50), world_growth(90))});
    out.push_back({"where", "None of this applies between players, in battles, or to hazards that take a share of "
                            "your health. Healing is never changed by it."});
    return out;
}

}  // namespace swbfo::core
