#include "swbfo/core/loot.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>
#include <stdexcept>

#include "swbfo/core/ini.h"
#include "swbfo/core/items.h"

namespace swbfo::core {
namespace {

bool same_ci(std::string_view a, std::string_view b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                      [](char x, char y) { return std::tolower(uint8_t(x)) == std::tolower(uint8_t(y)); });
}

double next_unit(uint64_t& state) {
    uint64_t z = (state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return double(z >> 11) / double(1ull << 53);
}

int64_t roll_int_range(int64_t lo, int64_t hi, uint64_t& rng) {
    if (hi <= lo) return lo;
    const double u = next_unit(rng);
    const int64_t span = hi - lo + 1;
    return std::clamp(lo + int64_t(u * double(span)), lo, hi);
}

LootEntry parse_entry(const std::string& text, const std::string& where) {
    std::istringstream in(text);
    LootEntry e;
    if (!(in >> e.item_id)) {
        throw std::runtime_error(where + ": loot entry missing item id");
    }
    if (!(in >> e.weight)) {
        e.weight = 1.0;
    }
    e.weight = std::max(0.01, e.weight);
    return e;
}

const LootEntry* pick_weighted(const std::vector<LootEntry>& pool, uint64_t& rng) {
    if (pool.empty()) return nullptr;
    double total = 0.0;
    for (const LootEntry& e : pool) total += e.weight;
    if (total <= 0.0) return &pool.front();
    double r = next_unit(rng) * total;
    for (const LootEntry& e : pool) {
        r -= e.weight;
        if (r <= 0.0) return &e;
    }
    return &pool.back();
}

} // namespace

double sabacc_drop_chance(int level) {
    if (level <= 0) return 0.0;
    const double t = std::clamp(double(level - 1) / double(sabacc_drop_top_level - 1), 0.0, 1.0);
    return 0.0015 + 0.0025 * t;
}

std::array<double, 3> sabacc_drop_finish_odds(int level, double finer) {
    const double t = std::clamp(double(std::max(level, 1) - 1) / double(sabacc_drop_top_level - 1), 0.0, 1.0);
    finer = std::clamp(finer, 0.0, 1.0);
    const double gilded = (10.0 + 35.0 * t) * finer;
    const double prismatic = 30.0 * std::max(0.0, t - 0.2) / 0.8 * finer;
    const double silvered = std::max(0.0, 100.0 - gilded - prismatic);
    const double total = silvered + gilded + prismatic;
    return {silvered / total, gilded / total, prismatic / total};
}

std::optional<RolledLootItem> roll_sabacc_drop(const ItemCatalog& catalog, int level, uint64_t& rng_state,
                                               double finer) {
    if (level <= 0 || next_unit(rng_state) >= sabacc_drop_chance(level)) return std::nullopt;
    const std::array<double, 3> odds = sabacc_drop_finish_odds(level, finer);
    double r = next_unit(rng_state);
    size_t finish = odds.size() - 1;
    for (size_t f = 0; f < odds.size(); ++f) {
        if (r < odds[f]) {
            finish = f;
            break;
        }
        r -= odds[f];
    }
    const ItemGrade grade = sabacc_finishes[finish].grade;
    std::vector<LootEntry> pool;
    for (const ItemDef& def : catalog.all()) {
        if (def.kind == ItemKind::sabacc_card && def.grade == grade && def.offers.empty()) {
            pool.push_back({def.id, 1.0 / std::sqrt(double(std::max<int64_t>(1, def.cost_credits)))});
        }
    }
    const LootEntry* e = pick_weighted(pool, rng_state);
    if (e == nullptr) return std::nullopt;
    return RolledLootItem{e->item_id, grade, 0};
}

double instrument_drop_chance(int level) {
    if (level <= 0) return 0.0;
    const double t = std::clamp(double(level - 1) / double(sabacc_drop_top_level - 1), 0.0, 1.0);
    return 0.0015 + 0.0035 * t;
}

std::optional<RolledLootItem> roll_instrument_drop(const ItemCatalog& catalog, int level, uint64_t& rng_state) {
    if (level <= 0 || next_unit(rng_state) >= instrument_drop_chance(level)) return std::nullopt;
    std::vector<LootEntry> pool;
    for (const ItemDef& def : catalog.all()) {
        if (def.kind == ItemKind::instrument && def.drop_level > 0 && level >= def.drop_level) {
            pool.push_back({def.id, 1.0 / double(std::max<int64_t>(1, def.sell_value))});
        }
    }
    const LootEntry* e = pick_weighted(pool, rng_state);
    if (e == nullptr) return std::nullopt;
    return RolledLootItem{e->item_id, ItemGrade::standard, 0};
}

double jewelry_drop_chance(int level) {
    if (level <= 0) return 0.0;
    const double t = std::clamp(double(level - 1) / double(sabacc_drop_top_level - 1), 0.0, 1.0);
    return 0.05 + 0.07 * t;
}

std::optional<RolledLootItem> roll_jewelry_drop(const ItemCatalog& catalog, int level, uint64_t& rng_state) {
    return roll_jewelry_piece(catalog, level, jewelry_drop_chance(level), rng_state);
}

std::optional<RolledLootItem> roll_jewelry_piece(const ItemCatalog& catalog, int level, double chance,
                                                 uint64_t& rng_state) {
    if (level <= 0 || chance <= 0.0 || next_unit(rng_state) >= chance) return std::nullopt;
    std::vector<LootEntry> pool;
    for (const ItemDef& def : catalog.all()) {
        if (def.kind == ItemKind::jewelry && def.drop_level > 0 && level >= def.drop_level) {
            pool.push_back({def.id, double(def.drop_level) * double(def.drop_level)});
        }
    }
    const LootEntry* e = pick_weighted(pool, rng_state);
    if (e == nullptr) return std::nullopt;
    return RolledLootItem{e->item_id, ItemGrade::standard, 0};
}

bool is_force_garb_blueprint(const ItemDef& def) {
    return def.kind == ItemKind::supply && def.teaches.starts_with("sch_garb_force_") && def.town.empty() &&
           def.cost_faction_points == 0;
}

std::optional<RolledLootItem> roll_force_garb_drop(const ItemCatalog& catalog, int level, bool boss,
                                                   uint64_t& rng_state) {
    if (level <= 0) return std::nullopt;
    std::vector<LootEntry> pool;
    double total = 0.0;
    for (const ItemDef& def : catalog.all()) {
        if (!is_force_garb_blueprint(def)) continue;
        const double weight = def.teaches == "sch_garb_force_padawan" ? 2.0 : 1.0;
        pool.push_back({def.id, weight});
        total += weight;
    }
    const double chance = force_garb_drop_chance * total * (boss ? 2.0 : 1.0);
    if (pool.empty() || next_unit(rng_state) >= chance) return std::nullopt;
    const LootEntry* e = pick_weighted(pool, rng_state);
    if (e == nullptr) return std::nullopt;
    return RolledLootItem{e->item_id, ItemGrade::standard, 0};
}

int loot_mark_for_level(int level) { return clamp_mark(std::max(0, level) / 10); }

void settle_loot(const ItemCatalog& catalog, RolledLoot& loot) {
    for (RolledLootItem& item : loot.items) {
        const ItemDef* def = catalog.find(item.def_id);
        if (def == nullptr) continue;
        if (def->kind == ItemKind::sabacc_card) {
            item.grade = def->grade.value_or(ItemGrade::standard);
            item.mark = 0;
            continue;
        }
        const bool gear = def->kind == ItemKind::weapon || def->kind == ItemKind::armor ||
                          def->kind == ItemKind::deflector_shield || def->kind == ItemKind::clothing ||
                          def->kind == ItemKind::ship_part;
        if (!gear) item.mark = 0;
        if (!item_takes_grade(*def) || crafted_grade_only(*def)) item.grade = ItemGrade::standard;
    }
}

void roll_loot_sockets(const ItemCatalog& catalog, RolledLoot& loot, uint64_t& rng_state) {
    static const std::array<double, 4> odds = socket_odds(0, 0.0, loot_socket_share);
    // (A Sabacc card's emblem slots at the full no-focus odds: docs/SABACC.md, Emblems.)
    static const std::array<double, 4> card_odds = socket_odds(0);
    for (RolledLootItem& item : loot.items) {
        const ItemDef* def = catalog.find(item.def_id);
        item.sockets = def == nullptr                ? 0
                       : item_takes_sockets(*def) ? roll_sockets(odds, next_unit(rng_state))
                       : item_takes_emblems(*def) ? roll_sockets(card_odds, next_unit(rng_state))
                                                  : 0;
    }
}

void cap_loot(RolledLoot& loot, int most) {
    if (most <= 0 || loot.items.size() <= size_t(most)) return;
    loot.items.erase(loot.items.begin(), loot.items.end() - most);
}

void LootTableSet::load(const std::filesystem::path& ini_path) {
    tables_.clear();
    index_.clear();
    const Ini ini = Ini::load(ini_path);
    const std::string where = ini_path.string();
    for (const Ini::Section& s : ini.sections()) {
        if (s.name != "loot_table") continue;
        LootTable t;
        t.id = s.get("Id").value_or("");
        if (t.id.empty()) {
            throw std::runtime_error(where + ": [loot_table] missing Id");
        }
        t.credits_min = std::max<int64_t>(0, int64_t(s.number("CreditsMin", 0)));
        t.credits_max = std::max<int64_t>(t.credits_min, int64_t(s.number("CreditsMax", double(t.credits_min))));
        t.junk_rolls_min = std::max(0, int(s.number("JunkMin", 1)));
        t.junk_rolls_max = std::max(t.junk_rolls_min, int(s.number("JunkMax", double(t.junk_rolls_min))));
        t.most_items = std::max(0, int(s.number("MostItems", 0)));
        t.dungeon = same_ci(s.get("Dungeon").value_or("no"), "yes");
        t.gear_chance = std::clamp(s.number("GearChance", 0.0), 0.0, 1.0);
        if (const auto g = s.get("GearGrades")) {
            // "GearGrades = 35 50 15 0": Flawed, Standard, Fine, Exceptional weights.
            std::istringstream weights(*g);
            double total = 0.0;
            for (double& w : t.gear_grade_weights) {
                if (!(weights >> w) || w < 0.0) {
                    throw std::runtime_error(where + " (" + t.id + "): GearGrades takes 4 weights");
                }
                total += w;
            }
            if (total <= 0.0) throw std::runtime_error(where + " (" + t.id + "): GearGrades weighs nothing");
        }
        t.mark_by_level = !s.get("GearMarkMin") && !s.get("GearMarkMax");
        t.jewelry_chance = std::clamp(s.number("JewelryChance", 0.0), 0.0, 1.0);
        t.gear_mark_min = clamp_mark(int(s.number("GearMarkMin", 0)));
        t.gear_mark_max = std::max(t.gear_mark_min, clamp_mark(int(s.number("GearMarkMax", double(t.gear_mark_min)))));
        for (const auto& [k, v] : s.values) {
            if (same_ci(k, "Junk")) {
                t.junk_pool.push_back(parse_entry(v, where + " (" + t.id + ")"));
            } else if (same_ci(k, "Gear")) {
                t.gear_pool.push_back(parse_entry(v, where + " (" + t.id + ")"));
            } else if (same_ci(k, "Rare")) {
                LootEntry e = parse_entry(v, where + " (" + t.id + ")");
                std::istringstream in(v);
                std::string id;
                double chance = 0.0;
                if (!(in >> id >> chance) || chance <= 0.0 || chance > 1.0) {
                    throw std::runtime_error(where + " (" + t.id + "): Rare takes an item id and a chance, 0 to 1");
                }
                e.weight = chance;
                t.rare_pool.push_back(std::move(e));
            }
        }
        index_[t.id] = tables_.size();
        tables_.push_back(std::move(t));
    }
}

const LootTable* LootTableSet::find(std::string_view id) const {
    const auto it = index_.find(id);
    return it == index_.end() ? nullptr : &tables_[it->second];
}

RolledLoot LootTableSet::roll(std::string_view table_id, uint64_t& rng_state, int level, bool sure_gear) const {
    RolledLoot out;
    const LootTable* t = find(table_id);
    if (!t) return out;

    out.credits = roll_int_range(t->credits_min, t->credits_max, rng_state);

    if (!t->junk_pool.empty() && t->junk_rolls_max > 0) {
        const int count = int(roll_int_range(t->junk_rolls_min, t->junk_rolls_max, rng_state));
        for (int i = 0; i < count; ++i) {
            if (const LootEntry* e = pick_weighted(t->junk_pool, rng_state)) {
                out.items.push_back({e->item_id});
            }
        }
    }

    const auto graded = [&](const std::string& id) {
        const auto& w = t->gear_grade_weights;
        double r = next_unit(rng_state) * (w[0] + w[1] + w[2] + w[3]);
        ItemGrade grade = ItemGrade::exceptional;
        for (size_t g = 0; g < w.size(); ++g) {
            if (r < w[g]) {
                grade = ItemGrade(g);
                break;
            }
            r -= w[g];
        }
        // A range of marks takes one more roll (none for a single mark).
        const int mark = t->mark_by_level ? loot_mark_for_level(level)
                         : t->gear_mark_max > t->gear_mark_min
                             ? int(roll_int_range(t->gear_mark_min, t->gear_mark_max, rng_state))
                             : t->gear_mark_min;
        return RolledLootItem{id, grade, mark};
    };
    if (!t->gear_pool.empty() && (sure_gear || (t->gear_chance > 0.0 && next_unit(rng_state) < t->gear_chance))) {
        if (const LootEntry* e = pick_weighted(t->gear_pool, rng_state)) {
            out.items.push_back(graded(e->item_id));
        }
    }
    for (const LootEntry& e : t->rare_pool) {
        if (next_unit(rng_state) < e.weight) out.items.push_back(graded(e.item_id));
    }
    return out;
}

} // namespace swbfo::core
