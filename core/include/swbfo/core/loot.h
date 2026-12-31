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
    // Its gear's Mk tiers (items.h): with GearMarkMin or GearMarkMax, rolled
    // evenly between them; with neither (mark_by_level), the killed foe's
    // level's (loot_mark_for_level: Mk V from level 50 to 59).
    bool mark_by_level = true;
    int gear_mark_min = 0;
    int gear_mark_max = 0;
    std::vector<LootEntry> gear_pool;
    // Rare finds (`Rare = <item id> <chance>`): each its own roll, its weight
    // the chance a kill (0.004: one kill in 250) - a town quartermaster's
    // blueprint the foe's sort would carry, a graded Sabacc card, a house
    // decoration. Gear among them is graded and marked as the gear pool's.
    std::vector<LootEntry> rare_pool;
    // JewelryChance: the chance a kill drops one of jewelry_drops.ini's
    // pieces (roll_jewelry_piece), for anyone it's on; a boss's own roll
    // (roll_jewelry_drop) is on top.
    double jewelry_chance = 0.0;
    // MostItems: the most items a kill drops in all, its junk, gear and rares
    // and what the hub rolls beside them (Sabacc cards, instruments, jewelry,
    // Force garb blueprints): cap_loot. 0: no limit. The open world's tables
    // say 2 (bug report 150); the instances' none.
    int most_items = 0;
    // Dungeon = yes: an open-world dungeon's table (the Death Watch Bunker's,
    // the Geonosian Bio-Lab's). Its humanoids' Sabacc cards keep their full
    // Gilded and Prismatic shares, as an instance's do (open_world_card_finer).
    bool dungeon = false;
};

// A dropped item's Mk for a foe of `level`: its level's tens (level 1-9 Mk 0,
// 50-59 Mk V), as high as the foe's level lets a player wear it.
int loot_mark_for_level(int level);

struct RolledLootItem {
    std::string def_id;
    ItemGrade grade = ItemGrade::standard;
    int mark = 0;
    int sockets = 0;  // augment sockets (roll_loot_sockets, docs/AUGMENTS.md)
};

struct RolledLoot {
    int64_t credits = 0;
    std::vector<RolledLootItem> items;
};

// Sabacc cards from the open world (docs/SABACC.md): a humanoid foe's (an
// outlaw's or trooper's, not a creature's) kill may drop a card's finer
// copy (sabacc_finishes: Silvered, Gilded, Prismatic), more often and finer
// the higher its level. ASSUMPTIONs, to tune in play: 0.15% a kill at level 1
// to 0.4% at sabacc_drop_top_level (3% to 10% until 2026-12-21, when the
// owner asked for extremely rare finer cards: docs/BLUEPRINT_SOURCES.md; a
// gang's own loot table may add its signature cards, Rare); Gilded 10% of them at level 1 to about
// 40% at the top, Prismatic none below level 20 to about 27% at the top,
// the rest Silvered. Which card: any, the dearer ones (the gold cards)
// rarer, by 1 / sqrt(its CostCredits).
inline constexpr int sabacc_drop_top_level = 100;
// Out in the world (not an instance, not a table marked Dungeon) the Gilded
// and Prismatic shares are this much of those above, the rest Silvered: bug
// report 162 (blues and purples too common), so half of each: Gilded 5% at
// level 1, Prismatic none below level 20. The card's chance is as above.
inline constexpr double open_world_card_finer = 0.5;
double sabacc_drop_chance(int level);
// The odds of each finish (sabacc_finishes' order) for a foe of `level`,
// summing to 1. `finer`: the Gilded and Prismatic shares' part (0..1; the
// open world's open_world_card_finer), what they lose Silvered's.
std::array<double, 3> sabacc_drop_finish_odds(int level, double finer = 1.0);
// A kill's card, if one drops: one roll for the chance, then two for the
// finish and the card. Nothing for level 0 (not a humanoid foe).
std::optional<RolledLootItem> roll_sabacc_drop(const ItemCatalog& catalog, int level, uint64_t& rng_state,
                                               double finer = 1.0);

// Instruments from the open world (docs/PROFESSIONS.md, Instruments): every
// instrument but the tutorial's Slitherhorn drops only from humanoid foes,
// as the finer Sabacc cards do. ASSUMPTIONs, to tune in play: 0.15% a kill
// at level 1 to 0.5% at sabacc_drop_top_level (0.4% to 1.5% until
// 2026-12-21: docs/BLUEPRINT_SOURCES.md). Which: one whose DropLevel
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
// Force garb's blueprints (docs/TAILORING.md): only a Force-using foe
// (WorldPopulation::force_user_level) carries one. Each Force garb blueprint
// (a drop-only blueprint teaching garb_force_*) at this chance a kill, the
// Padawan Robe's twice that: about 2% for any; twice from a boss. Nothing
// for level 0 (not a Force user). ASSUMPTIONs, to tune in play.
inline constexpr double force_garb_drop_chance = 0.0025;
bool is_force_garb_blueprint(const ItemDef& def);
std::optional<RolledLootItem> roll_force_garb_drop(const ItemCatalog& catalog, int level, bool boss,
                                                   uint64_t& rng_state);
// A loot table's jewelry (LootTable::jewelry_chance): `chance` a kill, then
// the piece as a boss's (roll_jewelry_drop's tiers for `level`).
std::optional<RolledLootItem> roll_jewelry_piece(const ItemCatalog& catalog, int level, double chance,
                                                 uint64_t& rng_state);

// Puts a roll's items in order by what they are: a graded Sabacc card takes
// its copy's grade (Silvered, Gilded, Prismatic), only gear (weapons, armor,
// Deflector Shields, clothing) keeps a Mk, and only what's graded when it
// drops (item_takes_grade, not crafted_grade_only) keeps a grade.
void settle_loot(const ItemCatalog& catalog, RolledLoot& loot);
// Dropped gear's augment sockets (docs/AUGMENTS.md): each weapon, armor piece
// or Deflector Shield that takes them rolls at loot_socket_share of a plain
// craft's odds (5 / 2.5 / 0.5% for 1 / 2 / 3); each Sabacc card, its emblem
// slots at the full odds (10 / 5 / 1%: docs/SABACC.md, Emblems).
void roll_loot_sockets(const ItemCatalog& catalog, RolledLoot& loot, uint64_t& rng_state);

// A table's MostItems (`most`; 0 or less: no limit): over it, the last rolled
// are kept. A roll goes junk, gear, rares, then the hub's own finds, so the
// rarer stay: junk goes first, then gear.
void cap_loot(RolledLoot& loot, int most);

class LootTableSet {
public:
    void load(const std::filesystem::path& ini_path);
    const LootTable* find(std::string_view id) const;
    size_t size() const { return tables_.size(); }
    const std::vector<LootTable>& all() const { return tables_; }

    // `level`: the killed foe's, which its gear's Mk follows (mark_by_level).
    // `sure_gear`: its gear pool rolled for sure, GearChance aside (a
    // miniboss's: make_minibosses, admin report 387).
    RolledLoot roll(std::string_view table_id, uint64_t& rng_state, int level = 0, bool sure_gear = false) const;

private:
    std::vector<LootTable> tables_;
    std::map<std::string, size_t, std::less<>> index_;
};

} // namespace swbfo::core
