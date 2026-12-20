#include "swbfo/core/planet_control.h"

#include <array>
#include <charconv>
#include <format>

#include "swbfo/core/items.h"
#include "swbfo/core/pvp.h"

namespace swbfo::core {

namespace {

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    }
    return out;
}

// ASSUMPTION (docs/PLANET_CONTROL.md: proposals, to tune in play): one
// stat each, each about as much as a single trainer perk tier, so holding
// several planets adds up to something felt without any one deciding fights.
const std::vector<PlanetBuff>& table() {
    static const std::vector<PlanetBuff> buffs{
        {"Tatooine", "Dune Racers", "+5% vehicle speed", {{Stat::vehicle_speed, 0, 1.05}}},
        {"Naboo", "Gungan Shield Lore", "+5% shield capacity", {{Stat::shield_capacity, 0, 1.05}}},
        {"Corellia", "Corellian Munitions", "+10% ammunition carried", {{Stat::ammo_capacity, 0, 1.10}}},
        {"Talus", "Kahmurra Biogenetics", "+5% healing received", {{Stat::healing_received, 0, 1.05}}},
        {"Rori", "Swamp Remedies", "Debuffs on you 5% shorter", {{Stat::effect_resistance, 0.05, 1}}},
        {"Dantooine", "Plains Runners", "+5% stamina recovery", {{Stat::energy_restore, 0, 1.05}}},
        {"Lok", "Nym's Blast Plating", "3% less explosive damage", {{Stat::mitigation_explosive, 0.03, 1}}},
        {"Yavin 4", "Jungle Scouts", "Creatures and outlaws notice you 10% nearer", {{Stat::notice, 0, 0.90}}},
        {"Endor", "Shield Generator Crews", "Shields recharge 5% faster", {{Stat::shield_recharge, 0, 1.05}}},
        {"Dathomir", "Nightsister Wards", "3% less electric damage", {{Stat::mitigation_electro, 0.03, 1}}},
    };
    return buffs;
}

} // namespace

std::span<const PlanetBuff> planet_buffs() { return table(); }

const PlanetBuff* planet_buff(std::string_view planet) {
    const std::string want = lower(planet);
    for (const PlanetBuff& b : table()) {
        if (lower(b.planet) == want) return &b;
    }
    return nullptr;
}

std::string planet_control_key(std::string_view planet) { return "planet_control:" + lower(planet); }

std::string encode_planet_hold(const PlanetHold& hold) {
    if (hold.side < 0 || hold.side >= pvp_side_count) return {};
    return std::format("{} {}", hold.side, hold.since);
}

PlanetHold decode_planet_hold(std::string_view planet, std::string_view text) {
    PlanetHold hold;
    hold.planet = std::string(planet);
    std::array<int64_t, 2> v{};
    size_t at = 0;
    for (int64_t& value : v) {
        while (at < text.size() && text[at] == ' ') ++at;
        const auto [end, ec] = std::from_chars(text.data() + at, text.data() + text.size(), value);
        if (ec != std::errc()) return hold;
        at = size_t(end - text.data());
    }
    if (v[0] < 0 || v[0] >= pvp_side_count) return hold;
    hold.side = int(v[0]);
    hold.since = std::max<int64_t>(0, v[1]);
    return hold;
}

int planet_buff_side(int flagged_side, const std::map<std::string, int64_t>& reputation) {
    if (flagged_side >= 0 && flagged_side < pvp_side_count) return flagged_side;
    int best = -1;
    int64_t most = 0;
    for (int side = 0; side < pvp_side_count; ++side) {
        const auto it = reputation.find(std::string(playable_factions[size_t(side)]));
        const int64_t rep = it != reputation.end() ? it->second : 0;
        if (reputation_tier(rep) < RepTier::friendly) continue;
        if (best < 0 || rep > most) {
            best = side;
            most = rep;
        }
    }
    return best;
}

std::string planet_effect_id(std::string_view planet) { return "planet:" + lower(planet); }

bool is_planet_effect(std::string_view id) { return id.starts_with("planet:"); }

} // namespace swbfo::core
