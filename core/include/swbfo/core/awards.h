#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace swbfo::core {

// Battlefront II's awards (docs/AWARDS.md): medals earned in a match within
// one life, each a step toward its career level. Names, conditions and
// thresholds are Battlefront II's own (its localization and its career
// screen's table, ifs_careerstats). Its Tinker medal has no award and no
// row on that screen (cut from the game), so it isn't here.
//
// What a medal gives: the four bonus medals their bonus for the rest of
// that life, as in Battlefront II. The five weapon medals give no weapon:
// the award weapons are blueprints at the faction quartermasters, as before.

enum class Medal : uint8_t {
    gunslinger,  // pistol kills
    demolition,  // launcher hits on enemy vehicles
    regulator,   // shotgun kills
    guardian,    // points: damage reduction
    frenzy,      // blaster rifle kills
    technician,  // an enemy vehicle taken: vehicle regeneration
    marksman,    // sniper rifle headshots
    endurance,   // points: energy regeneration
    war_hero,    // points: damage increase
};
inline constexpr size_t medal_count = 9;

// What a medal counts, within one life.
enum class AwardCount : uint8_t {
    pistol_kills,
    launcher_vehicle_hits,
    shotgun_kills,
    rifle_kills,
    sniper_headshots,
    enemy_vehicles_taken,  // Battlefront's slicing: driving off the enemy's vehicle
    points,
};
inline constexpr size_t award_count_kinds = 7;

struct MedalDef {
    Medal medal;
    std::string_view id;     // "war_hero"
    std::string_view name;   // "War Hero"
    std::string_view award;  // Battlefront II's award for it: "Damage Increase", "Elite Rifle"
    AwardCount counts;
    int need = 1;            // within one life
    bool weapon = false;     // its award is a weapon (sold at the quartermasters, not given)
    std::string_view how;    // what earns it, for the player
};

// Every medal, in Battlefront II's career screen's order.
std::span<const MedalDef> medal_defs();
const MedalDef& medal_def(Medal medal);
const MedalDef* find_medal(std::string_view id);

// Points within a life (the point medals): Battlefront II's scoring isn't in
// its data, so these are ours (ASSUMPTION, docs/AWARDS.md).
inline constexpr int points_per_kill = 2;
inline constexpr int points_per_capture = 2;           // a post taken or neutralized while on it, a flag captured
inline constexpr int points_per_vehicle_destroyed = 2; // an enemy one

// The bonus medals' bonuses, for the rest of the life (ASSUMPTION: Battlefront
// II's values aren't in its data).
inline constexpr double war_hero_damage = 1.2;          // times the damage dealt
inline constexpr double guardian_damage_taken = 0.8;    // times the damage taken
inline constexpr double endurance_energy_regen = 2.0;   // times energy's regeneration
inline constexpr double technician_vehicle_regen = 0.02;  // of its vehicle's hull a second, driving
// An award effect's time: it ends with the life (effects are cleared at death).
inline constexpr double award_effect_seconds = 1e7;
// TimedEffect ids of the bonus medals' effects: "award:<medal id>".
std::string award_effect_id(Medal medal);

// One life's progress toward each medal; earned ones stay earned until it ends.
struct AwardLife {
    std::array<int, award_count_kinds> counts{};
    std::array<bool, medal_count> earned{};
    int kills = 0;  // enemies killed (the career's best streak)

    int points() const { return counts[size_t(AwardCount::points)]; }
};

// Counts `amount` more of `what`; returns the medals that earned (each once a life).
std::vector<Medal> add_award_progress(AwardLife& life, AwardCount what, int amount = 1);

// Which kill medal a weapon archetype (WeaponDef::archetype) counts toward.
std::optional<AwardCount> kill_award_for(std::string_view archetype);
// A sniper rifle's (its headshots count toward Marksman); a launcher's (its hits on vehicles toward Demolition).
bool is_sniper_archetype(std::string_view archetype);
bool is_launcher_archetype(std::string_view archetype);

// Career levels, by how many times a medal was earned: Battlefront II's
// Green, Veteran (after four, its own tip says), Elite and Legendary
// (ASSUMPTION: its Elite and Legendary counts aren't in its data).
enum class MedalLevel : uint8_t { green, veteran, elite, legendary };
inline constexpr std::array<int64_t, 3> medal_level_needs{4, 16, 64};  // veteran, elite, legendary
MedalLevel medal_level(int64_t times);
std::string_view medal_level_name(MedalLevel level);

// A character's career: counters by key, kept as the "career" extra
// ("matches=12,wins=7,medal.frenzy=2,..."). Keys:
//   matches, wins, losses, draws, left (left before the end)
//   kills, deaths, captures, headshots, vehicles, points
//   best_points (most in one life), best_streak (most kills in one life)
//   medals (all medals), medal.<id> (each), weapon.<item id> (kills with it)
using Career = std::map<std::string, int64_t>;
Career decode_career(std::string_view text);
std::string encode_career(const Career& career);

// One battle's part in a career.
struct CareerMatch {
    enum Outcome : uint8_t { victory, defeat, draw, left };
    Outcome outcome = left;
    int kills = 0, deaths = 0, captures = 0, headshots = 0, vehicles = 0, points = 0;
    int best_points = 0, best_streak = 0;
    std::map<std::string, uint16_t> medals;        // by medal id
    std::map<std::string, uint16_t> weapon_kills;  // by weapon (item id; "vehicle:..." ones are left out)
};
void add_to_career(Career& career, const CareerMatch& match);

}  // namespace swbfo::core
