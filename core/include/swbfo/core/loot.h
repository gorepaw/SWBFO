#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/items.h"

namespace swbfo::core {

struct LootEntry {
    std::string item_id;
    double weight = 1.0;
};

struct LootTable {
    std::string id;
    int64_t credits_min = 0;
    int64_t credits_max = 0;
    int junk_rolls_min = 1;
    int junk_rolls_max = 1;
    std::vector<LootEntry> junk_pool;
    double gear_chance = 0.0;
    // Its gear's grade odds (GearGrades): Flawed, Standard, Fine, Exceptional
    // weights. Legendary never drops from a table.
    std::array<double, 4> gear_grade_weights{30, 50, 17, 3};
    int gear_mark_min = 0;  // its gear's Mk tiers (items.h), rolled evenly between
    int gear_mark_max = 0;
    std::vector<LootEntry> gear_pool;
};

struct RolledLootItem {
    std::string def_id;
    ItemGrade grade = ItemGrade::standard;
    int mark = 0;
};

struct RolledLoot {
    int64_t credits = 0;
    std::vector<RolledLootItem> items;
};

// Sabacc cards from the open world (docs/SABACC.md): a humanoid foe's (an
// outlaw's or trooper's, not a creature's) kill may drop a card's finer
// copy (sabacc_finishes: Silvered, Gilded, Prismatic), more often and finer
// the higher its level. ASSUMPTIONs, to tune in play: 2% a kill at level 1
// to 8% at sabacc_drop_top_level; Gilded 10% of them at level 1 to about
// 40% at the top, Prismatic none below level 20 to about 27% at the top,
// the rest Silvered. Which card: any, the dearer ones (the gold cards)
// rarer, by 1 / sqrt(its CostCredits).
inline constexpr int sabacc_drop_top_level = 100;
double sabacc_drop_chance(int level);
// The odds of each finish (sabacc_finishes' order) for a foe of `level`, summing to 1.
std::array<double, 3> sabacc_drop_finish_odds(int level);
// A kill's card, if one drops: one roll for the chance, then two for the
// finish and the card. Nothing for level 0 (not a humanoid foe).
std::optional<RolledLootItem> roll_sabacc_drop(const ItemCatalog& catalog, int level, uint64_t& rng_state);

// Instruments from the open world (docs/PROFESSIONS.md, Instruments): every
// instrument but the tutorial's Slitherhorn drops only from humanoid foes,
// as the finer Sabacc cards do. ASSUMPTIONs, to tune in play: 0.4% a kill
// at level 1 to 1.5% at sabacc_drop_top_level. Which: one whose DropLevel
// the foe has reached, the dearer (its SellValue) rarer, by 1 / its value.
double instrument_drop_chance(int level);
std::optional<RolledLootItem> roll_instrument_drop(const ItemCatalog& catalog, int level, uint64_t& rng_state);

// Jewelry from bosses (docs/ARMOR.md, Jewelry): a named elite or lair boss
// (Boss = yes on its type, WorldPopulation::boss_level) may carry a piece of
// game/items/jewelry_drops.ini's. ASSUMPTIONs, to tune in play: 5% a kill at
// level 1 to 12% at sabacc_drop_top_level. Which: one whose DropLevel the
// boss has reached (quest jewelry has none, so never drops), the higher
// tiers likelier, by DropLevel squared. Nothing for level 0 (not a boss).
double jewelry_drop_chance(int level);
std::optional<RolledLootItem> roll_jewelry_drop(const ItemCatalog& catalog, int level, uint64_t& rng_state);

class LootTableSet {
public:
    void load(const std::filesystem::path& ini_path);
    const LootTable* find(std::string_view id) const;
    size_t size() const { return tables_.size(); }

    RolledLoot roll(std::string_view table_id, uint64_t& rng_state) const;

private:
    std::vector<LootTable> tables_;
    std::map<std::string, size_t, std::less<>> index_;
};

} // namespace swbfo::core
