#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/items.h"
#include "swbfo/core/species.h"

namespace swbfo::core {

// One of a stock bot's loadouts, as item ids (built when a battle takes it:
// a built Loadout is some 10 KB, and a roster is a thousand bots).
struct BotLoadoutPlan {
    std::string name;                    // its kit's
    std::array<std::string, 3> weapons;  // primary, sidearm, secondary
    std::string shield;
    std::vector<std::string> armor;      // worn under its look: what it's worth, not how it looks
};

struct BotProfileEntry {
    std::string name;
    std::string faction;  // normalized: rebellion | empire | republic | separatists
    Species species = Species::human;
    Gender gender = Gender::male;
    std::string appearance;
    // Its look: one Battlefront II bodysuit (an item id), the cosmetic
    // override of every one of its loadouts, so it looks the same whichever
    // it spawns with.
    std::string look;
    std::vector<BotLoadoutPlan> plans;  // max_character_loadouts (5)
    // Its gear's quality: the grade its items center on (0..1), and the seed
    // that puts each a little either side.
    double gear_tier = 0.5;
    uint64_t gear_seed = 0;
};

// A stock bot's loadouts, built: what a battle server gives it.
struct BotLoadouts {
    std::vector<Loadout> loadouts;
    std::vector<std::string> worn;  // per loadout: "override:<its bodysuit's gltf>"
};

// The stock bots a side has.
inline constexpr size_t stock_bots_per_faction = 250;

// Generates a deterministic stock roster (stock_bots_per_faction unique
// characters per playable faction): each one in a Battlefront II bodysuit of
// its side (no heroes), its five loadouts that side's Battlefront II weapons
// as its kits have them, its gear at a quality tier of its own.
std::vector<BotProfileEntry> build_stock_bot_roster(uint32_t seed = 1);

// Its loadouts from its plans (the same every time); with no catalog,
// named and empty, in its side's soldier's look.
BotLoadouts build_bot_loadouts(const BotProfileEntry& bot, const ItemCatalog* catalog);

// Filters `roster` down to characters matching normalized `faction`.
std::vector<const BotProfileEntry*> roster_for_faction(const std::vector<BotProfileEntry>& roster,
                                                       std::string_view faction);

} // namespace swbfo::core
