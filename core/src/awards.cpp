#include "swbfo/core/awards.h"

#include <algorithm>
#include <charconv>

namespace swbfo::core {

namespace {

// Battlefront II's career screen's order and thresholds (ifs_careerstats:
// game.awards.medalinfo.<id>, and its {normal, ...} table's first column).
constexpr std::array<MedalDef, medal_count> medals{{
    {Medal::gunslinger, "gunslinger", "Gunslinger", "Precision Pistol", AwardCount::pistol_kills, 6, true,
     "6 kills with a pistol in one life"},
    {Medal::demolition, "demolition", "Demolition", "Remote Rockets", AwardCount::launcher_vehicle_hits, 4, true,
     "4 launcher hits on enemy vehicles in one life"},
    {Medal::regulator, "regulator", "Regulator", "Flechette Shotgun", AwardCount::shotgun_kills, 8, true,
     "8 kills with a shotgun in one life"},
    {Medal::guardian, "guardian", "Guardian", "Damage Reduction", AwardCount::points, 24, false,
     "24 points in one life: you take less damage until you die"},
    {Medal::frenzy, "frenzy", "Frenzy", "Elite Rifle", AwardCount::rifle_kills, 12, true,
     "12 kills with a blaster rifle in one life"},
    {Medal::technician, "technician", "Technician", "Vehicle Regen", AwardCount::enemy_vehicles_taken, 1, false,
     "Take an enemy vehicle: what you drive repairs itself until you die"},
    {Medal::marksman, "marksman", "Marksman", "Beam Rifle", AwardCount::sniper_headshots, 6, true,
     "6 headshots with a sniper rifle in one life"},
    {Medal::endurance, "endurance", "Endurance", "Energy Regen", AwardCount::points, 12, false,
     "12 points in one life: your energy comes back faster until you die"},
    {Medal::war_hero, "war_hero", "War Hero", "Damage Increase", AwardCount::points, 36, false,
     "36 points in one life: you deal more damage until you die"},
}};

}  // namespace

std::span<const MedalDef> medal_defs() { return medals; }

const MedalDef& medal_def(Medal medal) {
    for (const MedalDef& def : medals) {
        if (def.medal == medal) return def;
    }
    return medals[0];
}

const MedalDef* find_medal(std::string_view id) {
    for (const MedalDef& def : medals) {
        if (def.id == id) return &def;
    }
    return nullptr;
}

std::string award_effect_id(Medal medal) { return "award:" + std::string(medal_def(medal).id); }

std::vector<Medal> add_award_progress(AwardLife& life, AwardCount what, int amount) {
    std::vector<Medal> earned;
    if (amount <= 0) return earned;
    int& count = life.counts[size_t(what)];
    count += amount;
    for (size_t i = 0; i < medals.size(); ++i) {
        const MedalDef& def = medals[i];
        if (def.counts == what && !life.earned[i] && count >= def.need) {
            life.earned[i] = true;
            earned.push_back(def.medal);
        }
    }
    return earned;
}

std::optional<AwardCount> kill_award_for(std::string_view archetype) {
    if (archetype == "pistol" || archetype == "scatter_pistol") return AwardCount::pistol_kills;
    if (archetype == "rifle_auto" || archetype == "carbine_burst") return AwardCount::rifle_kills;
    if (archetype == "scatter") return AwardCount::shotgun_kills;
    return std::nullopt;
}

bool is_sniper_archetype(std::string_view archetype) { return archetype == "sniper"; }
bool is_launcher_archetype(std::string_view archetype) { return archetype == "heavy_launcher"; }

MedalLevel medal_level(int64_t times) {
    if (times >= medal_level_needs[2]) return MedalLevel::legendary;
    if (times >= medal_level_needs[1]) return MedalLevel::elite;
    if (times >= medal_level_needs[0]) return MedalLevel::veteran;
    return MedalLevel::green;
}

std::string_view medal_level_name(MedalLevel level) {
    switch (level) {
    case MedalLevel::green: return "Green";
    case MedalLevel::veteran: return "Veteran";
    case MedalLevel::elite: return "Elite";
    case MedalLevel::legendary: return "Legendary";
    }
    return "Green";
}

Career decode_career(std::string_view text) {
    Career out;
    while (!text.empty()) {
        const size_t comma = text.find(',');
        const std::string_view entry = text.substr(0, comma);
        text = comma == std::string_view::npos ? std::string_view() : text.substr(comma + 1);
        const size_t eq = entry.find('=');
        if (eq == std::string_view::npos || eq == 0) continue;
        int64_t value = 0;
        const std::string_view number = entry.substr(eq + 1);
        const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), value);
        if (error != std::errc() || end != number.data() + number.size()) continue;
        out[std::string(entry.substr(0, eq))] = value;
    }
    return out;
}

std::string encode_career(const Career& career) {
    std::string out;
    for (const auto& [key, value] : career) {
        // (Keys are ours or item ids: never a comma or an equals sign, but
        // a malformed one is dropped rather than corrupting the rest.)
        if (value == 0 || key.empty() || key.find_first_of(",=") != std::string::npos) continue;
        if (!out.empty()) out += ',';
        out += key;
        out += '=';
        out += std::to_string(value);
    }
    return out;
}

void add_to_career(Career& career, const CareerMatch& match) {
    ++career["matches"];
    switch (match.outcome) {
    case CareerMatch::victory: ++career["wins"]; break;
    case CareerMatch::defeat: ++career["losses"]; break;
    case CareerMatch::draw: ++career["draws"]; break;
    case CareerMatch::left: ++career["left"]; break;
    }
    career["kills"] += match.kills;
    career["deaths"] += match.deaths;
    career["captures"] += match.captures;
    career["headshots"] += match.headshots;
    career["vehicles"] += match.vehicles;
    career["points"] += match.points;
    career["best_points"] = std::max<int64_t>(career["best_points"], match.best_points);
    career["best_streak"] = std::max<int64_t>(career["best_streak"], match.best_streak);
    for (const auto& [id, times] : match.medals) {
        if (find_medal(id) == nullptr || times == 0) continue;
        career["medal." + id] += times;
        career["medals"] += times;
    }
    for (const auto& [weapon, kills] : match.weapon_kills) {
        if (kills == 0 || weapon.empty() || weapon.starts_with("vehicle")) continue;
        career["weapon." + weapon] += kills;
    }
    std::erase_if(career, [](const auto& entry) { return entry.second == 0; });
}

}  // namespace swbfo::core
