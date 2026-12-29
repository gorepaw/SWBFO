#include "swbfo/core/persistence.h"

#include "swbfo/core/ships.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <utility>

namespace swbfo::core {

std::optional<CharacterRecord> MemoryCharacterStore::find(PersistentId id) {
    auto it = characters_.find(id);
    return it == characters_.end() ? std::nullopt : std::optional(it->second);
}

std::optional<CharacterRecord> MemoryCharacterStore::find_by_name(const std::string& name) {
    for (const auto& [id, character] : characters_) {
        if (character.name == name) {
            return character;
        }
    }
    return std::nullopt;
}

std::vector<CharacterRecord> MemoryCharacterStore::list_all() {
    std::vector<CharacterRecord> out;
    out.reserve(characters_.size());
    for (const auto& [id, character] : characters_) {
        out.push_back(character);
    }
    return out;
}

CharacterRecord MemoryCharacterStore::create_character(const CharacterRecord& input) {
    if (find_by_name(input.name)) {
        throw std::runtime_error("character name taken: " + input.name);
    }
    CharacterRecord record = input;
    record.id = next_id_++;
    if (record.species.empty()) record.species = "human";
    if (record.gender.empty()) record.gender = "male";
    if (record.location.empty()) record.location = "Mos Eisley";
    if (record.appearance.empty()) record.appearance = "{}";
    characters_[record.id] = record;
    return record;
}

void MemoryCharacterStore::save(std::span<const CharacterRecord> characters) {
    for (const CharacterRecord& character : characters) {
        if (!characters_.contains(character.id)) {
            throw std::runtime_error("no character " + std::to_string(character.id));
        }
    }
    for (const CharacterRecord& character : characters) {
        characters_[character.id] = character;
    }
}

bool MemoryCharacterStore::remove(PersistentId id) {
    loadouts_.erase(id);
    quests_.erase(id);
    professions_.erase(id);
    materials_.erase(id);
    presets_.erase(id);
    reputation_.erase(id);
    social_.erase(id);
    std::erase_if(items_, [id](const auto& kv) { return kv.second.owner_id == id; });
    return characters_.erase(id) > 0;
}

std::vector<ItemInstance> MemoryCharacterStore::list_items(PersistentId owner_id) {
    std::vector<ItemInstance> out;
    for (const auto& [id, inst] : items_) {
        if (inst.owner_id == owner_id) {
            out.push_back(inst);
        }
    }
    return out;
}

ItemInstance MemoryCharacterStore::grant_item(const ItemInstance& item) {
    ItemInstance copy = item;
    copy.id = next_item_id_++;
    if (copy.color_json.empty()) copy.color_json = "{}";
    items_[copy.id] = copy;
    return copy;
}

bool MemoryCharacterStore::remove_item(PersistentId item_id) {
    return items_.erase(item_id) > 0;
}

bool MemoryCharacterStore::update_item_colors(PersistentId item_id, const std::string& color_json) {
    auto it = items_.find(item_id);
    if (it == items_.end()) return false;
    it->second.color_json = color_json;
    return true;
}

bool MemoryCharacterStore::update_item_def(PersistentId item_id, const std::string& def_id) {
    auto it = items_.find(item_id);
    if (it == items_.end()) return false;
    it->second.def_id = def_id;
    return true;
}

bool MemoryCharacterStore::update_item_quantity(PersistentId item_id, int quantity) {
    auto it = items_.find(item_id);
    if (it == items_.end()) return false;
    it->second.quantity = quantity;
    return true;
}

std::vector<CharacterLoadout> MemoryCharacterStore::list_loadouts(PersistentId owner_id) {
    std::vector<CharacterLoadout> out;
    if (const auto it = loadouts_.find(owner_id); it != loadouts_.end()) {
        for (const auto& [slot, lo] : it->second) {
            out.push_back(lo);
        }
    }
    return out;
}

void MemoryCharacterStore::save_loadout(PersistentId owner_id, const CharacterLoadout& loadout) {
    loadouts_[owner_id][loadout.slot_index] = loadout;
}

void MemoryCharacterStore::update_economy(PersistentId id, int64_t credits, int64_t faction_points, int64_t experience,
                                          int active_loadout) {
    auto it = characters_.find(id);
    if (it == characters_.end()) {
        throw std::runtime_error("no character " + std::to_string(id));
    }
    it->second.credits = credits;
    it->second.faction_points = faction_points;
    it->second.experience = experience;
    it->second.active_loadout = active_loadout;
}

std::vector<QuestProgress> MemoryCharacterStore::list_quests(PersistentId owner_id) {
    const auto it = quests_.find(owner_id);
    return it == quests_.end() ? std::vector<QuestProgress>{} : it->second;
}

void MemoryCharacterStore::save_quests(PersistentId owner_id, std::span<const QuestProgress> quests) {
    quests_[owner_id].assign(quests.begin(), quests.end());
}

std::vector<ProfessionProgress> MemoryCharacterStore::list_professions(PersistentId owner_id) {
    const auto it = professions_.find(owner_id);
    return it == professions_.end() ? std::vector<ProfessionProgress>{} : it->second;
}

void MemoryCharacterStore::save_professions(PersistentId owner_id, std::span<const ProfessionProgress> professions) {
    professions_[owner_id].assign(professions.begin(), professions.end());
}

std::vector<MaterialStack> MemoryCharacterStore::list_materials(PersistentId owner_id) {
    const auto it = materials_.find(owner_id);
    return it == materials_.end() ? std::vector<MaterialStack>{} : it->second;
}

void MemoryCharacterStore::save_materials(PersistentId owner_id, std::span<const MaterialStack> materials) {
    materials_[owner_id].assign(materials.begin(), materials.end());
}

std::vector<RecipePreset> MemoryCharacterStore::list_presets(PersistentId owner_id) {
    const auto it = presets_.find(owner_id);
    return it == presets_.end() ? std::vector<RecipePreset>{} : it->second;
}

void MemoryCharacterStore::save_preset(PersistentId owner_id, const RecipePreset& preset) {
    auto& list = presets_[owner_id];
    for (RecipePreset& p : list) {
        if (p.name == preset.name) {
            p = preset;
            return;
        }
    }
    list.push_back(preset);
}

bool MemoryCharacterStore::delete_preset(PersistentId owner_id, const std::string& name) {
    auto it = presets_.find(owner_id);
    if (it == presets_.end()) return false;
    return std::erase_if(it->second, [&](const RecipePreset& p) { return p.name == name; }) > 0;
}

std::map<std::string, int64_t> MemoryCharacterStore::list_reputation(PersistentId owner_id) {
    const auto it = reputation_.find(owner_id);
    return it == reputation_.end() ? std::map<std::string, int64_t>{} : it->second;
}

void MemoryCharacterStore::save_reputation(PersistentId owner_id, const std::map<std::string, int64_t>& reputation) {
    reputation_[owner_id] = reputation;
}

std::string MemoryCharacterStore::get_extra(PersistentId owner_id, const std::string& key) {
    const auto owner = extras_.find(owner_id);
    if (owner == extras_.end()) return {};
    const auto it = owner->second.find(key);
    return it == owner->second.end() ? std::string() : it->second;
}

void MemoryCharacterStore::set_extra(PersistentId owner_id, const std::string& key, const std::string& value) {
    extras_[owner_id][key] = value;
}

SocialLists MemoryCharacterStore::load_social(PersistentId owner_id) {
    const auto it = social_.find(owner_id);
    return it == social_.end() ? SocialLists{} : it->second;
}

void MemoryCharacterStore::save_social(PersistentId owner_id, const SocialLists& lists) {
    social_[owner_id] = lists;
}

std::string MemoryCharacterStore::character_name(const std::string& name) {
    if (const auto exact = find_by_name(name)) return exact->name;
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; };
    for (const auto& [id, character] : characters_) {
        if (character.name.size() == name.size() &&
            std::equal(name.begin(), name.end(), character.name.begin(),
                       [&](char a, char b) { return lower(a) == lower(b); })) {
            return character.name;
        }
    }
    return {};
}

void MemoryCharacterStore::add_resource_spawn(const ResourceDef& def) {
    if (std::none_of(resource_spawns_.begin(), resource_spawns_.end(),
                     [&](const ResourceDef& r) { return r.id == def.id; })) {
        resource_spawns_.push_back(def);
    }
}

void ensure_starter_kit(CharacterStore& store, PersistentId char_id) {
    if (!store.list_items(char_id).empty()) {
        return;
    }
    const auto ch = store.find(char_id);
    if (!ch) {
        return;
    }
    const auto grant = [&](std::string_view def_id) {
        return store.grant_item({0, char_id, std::string(def_id), ItemGrade::standard, "", "{}"});
    };
    // What the player picked in the creator (starter_kit_key; none: the
    // carbine, the pistol and plain clothes, as before there was a choice).
    const StarterChoice choice = parse_starter_choice(store.get_extra(char_id, starter_kit_key));
    const auto option = [](const std::vector<StarterOption>& options, std::string_view id) -> const StarterOption& {
        for (const StarterOption& o : options) {
            if (o.id == id) return o;
        }
        return options.front();
    };
    const auto primary = grant(option(starter_primaries(), choice.primary).pieces.front().item);
    const auto sidearm = grant(option(starter_sidearms(), choice.sidearm).pieces.front().item);
    const auto grenade = grant("wp_grenade_c22");
    const auto psg = grant("psg_mark1");
    // Standard rounds for the E-11 and the DH-17 (bug report 189), in the
    // Std Ammo slot; and so never the one-time grant on top.
    const auto ammo = store.grant_item({0, char_id, std::string(standard_ammo_item), ItemGrade::standard, "", "{}",
                                        starting_standard_ammo});
    store.set_extra(char_id, standard_ammo_grant_key, "1");
    const Species species = species_from_name(ch->species).value_or(Species::human);
    if (species != Species::wookiee && species != Species::ithorian) {
        grant("cloth_jacket_rebel");  // (a spare: their bodies don't show it)
    }

    CharacterLoadout lo;
    lo.slot_index = 0;
    lo.name = "Standard Issue";
    lo.primary_id = primary.id;
    lo.sidearm_id = sidearm.id;
    lo.secondary_id = grenade.id;
    lo.gear_ids["deflector_shield"] = psg.id;
    lo.gear_ids["ammo_standard"] = ammo.id;
    // Clothes are worn like armor: unarmored. Their species' own, if any.
    // Starting armored, they're carried (to wear unarmored, or as a look)
    // and the armor's worn: a Wookiee or Ithorian shows their species' set
    // of its weight (resolve_worn_models).
    static constexpr const char* clothes_slots[] = {"chest", "leggings", "boots"};
    const std::vector<std::string_view> clothes = starter_clothes(species);
    for (size_t i = 0; i < clothes.size() && i < std::size(clothes_slots); ++i) {
        lo.gear_ids[clothes_slots[i]] = grant(clothes[i]).id;
    }
    const StarterOption& armor = option(starter_armors(), choice.armor);
    for (const StarterPiece& piece : armor.pieces) {
        lo.gear_ids[std::string(piece.slot)] = grant(piece.item).id;
    }
    store.save_loadout(char_id, lo);
    if (ch->credits == 0 && ch->faction_points == 0 && ch->experience == 0) {
        const bool unarmored = choice.chosen && armor.pieces.empty();
        store.update_economy(char_id, starter_credits + (unarmored ? starter_unarmored_credits : 0),
                             starter_faction_points, 0, 0);
    }
}

std::vector<CharacterLoadout> loadout_slots(CharacterStore& store, PersistentId char_id) {
    std::vector<CharacterLoadout> out(static_cast<size_t>(max_character_loadouts));
    for (int i = 0; i < max_character_loadouts; ++i) {
        out[size_t(i)].slot_index = i;
        out[size_t(i)].name = "Loadout " + std::to_string(i + 1);
    }
    for (CharacterLoadout& saved : store.list_loadouts(char_id)) {
        if (saved.slot_index >= 0 && saved.slot_index < max_character_loadouts) {
            out[size_t(saved.slot_index)] = std::move(saved);
        }
    }
    return out;
}

void ensure_rescue_beacon(CharacterStore& store, PersistentId char_id) {
    const std::vector<ItemInstance> items = store.list_items(char_id);
    if (std::none_of(items.begin(), items.end(), [](const ItemInstance& i) { return i.def_id == rescue_beacon_item; })) {
        store.grant_item({0, char_id, rescue_beacon_item, ItemGrade::standard, "", "{}"});
    }
}

bool ensure_standard_ammo_grant(CharacterStore& store, PersistentId char_id) {
    if (char_id == 0 || store.get_extra(char_id, standard_ammo_grant_key) == "1" || !store.find(char_id)) {
        return false;
    }
    // Onto a plain stack they have, as far as it holds; the rest a new stack.
    const std::vector<ItemInstance> items = store.list_items(char_id);
    uint64_t stack = 0;
    int left = starting_standard_ammo;
    for (const ItemInstance& i : items) {
        if (i.def_id != standard_ammo_item || i.quantity >= max_standard_ammo) continue;
        const int added = std::min(left, max_standard_ammo - i.quantity);
        store.update_item_quantity(i.id, i.quantity + added);
        left -= added;
        stack = i.id;
        break;
    }
    if (left > 0) {
        const ItemInstance made =
            store.grant_item({0, char_id, std::string(standard_ammo_item), ItemGrade::standard, "", "{}", left});
        if (stack == 0) stack = made.id;
    }
    // Into every loadout (every slot, saved or not) with nothing in its Std
    // Ammo slot, or a stack no longer held.
    const auto owned = [&](uint64_t id) {
        return id != 0 && std::any_of(items.begin(), items.end(), [&](const ItemInstance& i) { return i.id == id; });
    };
    for (CharacterLoadout& lo : loadout_slots(store, char_id)) {
        const auto git = lo.gear_ids.find("ammo_standard");
        if (git != lo.gear_ids.end() && owned(git->second)) continue;
        lo.gear_ids["ammo_standard"] = stack;
        store.save_loadout(char_id, lo);
    }
    store.set_extra(char_id, standard_ammo_grant_key, "1");
    return true;
}

int split_oversized_ammo_stacks(CharacterStore& store, PersistentId char_id, const ItemCatalog& catalog) {
    if (char_id == 0) return 0;
    int split = 0;
    for (const ItemInstance& i : store.list_items(char_id)) {
        const ItemDef* def = catalog.find(i.def_id);
        if (def == nullptr || def->kind != ItemKind::ammo) continue;
        const int cap = max_ammo_for(def->ammo_class);
        if (cap <= 0 || i.quantity <= cap) continue;
        int left = i.quantity - cap;
        store.update_item_quantity(i.id, cap);
        while (left > 0) {
            const int qty = std::min(left, cap);
            store.grant_item({0, char_id, i.def_id, i.grade, i.custom_name, i.color_json, qty, i.mark});
            left -= qty;
        }
        ++split;
    }
    return split;
}

int64_t RetiredMigration::credits() const {
    int64_t sum = 0;
    for (const auto& [id, t] : retired) sum += t.credits;
    return sum;
}

int64_t RetiredMigration::faction_points() const {
    int64_t sum = 0;
    for (const auto& [id, t] : retired) sum += t.faction_points;
    return sum;
}

void RetiredMigration::count_unknown(const std::string& def_id) {
    if (std::find(unknown.begin(), unknown.end(), def_id) == unknown.end()) unknown.push_back(def_id);
}

std::string retired_replacement(const ItemCatalog& catalog, const std::string& def_id, int quantity,
                                RetiredMigration& out, bool* refund) {
    if (refund != nullptr) *refund = false;
    if (catalog.find(def_id) != nullptr) return {};
    const RetiredItem* r = catalog.retired(def_id);
    if (r == nullptr) {
        out.count_unknown(def_id);
        return {};
    }
    const int n = std::max(1, quantity);
    RetiredTally& t = out.retired[r->id];
    t.count += n;
    if (!r->replaced_by.empty()) return r->replaced_by;
    t.credits += r->refund_credits * n;
    t.faction_points += r->refund_faction_points * n;
    if (refund != nullptr) *refund = true;
    return {};
}

void migrate_retired_items(CharacterStore& store, PersistentId char_id, const ItemCatalog& catalog,
                           RetiredMigration& out) {
    if (char_id == 0) return;
    std::vector<uint64_t> gone;
    int64_t credits = 0, points = 0;
    for (const ItemInstance& i : store.list_items(char_id)) {
        bool refund = false;
        const int64_t c0 = out.credits(), p0 = out.faction_points();
        const std::string to = retired_replacement(catalog, i.def_id, i.quantity, out, &refund);
        if (!to.empty()) {
            store.update_item_def(i.id, to);
        } else if (refund && store.remove_item(i.id)) {
            gone.push_back(i.id);
            credits += out.credits() - c0;
            points += out.faction_points() - p0;
        }
    }
    if (gone.empty()) return;
    const auto was = [&](uint64_t id) { return id != 0 && std::find(gone.begin(), gone.end(), id) != gone.end(); };
    // Out of every loadout that held one (the slot left empty).
    for (CharacterLoadout lo : store.list_loadouts(char_id)) {
        bool changed = false;
        for (uint64_t* id : {&lo.primary_id, &lo.sidearm_id, &lo.secondary_id}) {
            if (was(*id)) {
                *id = 0;
                changed = true;
            }
        }
        for (auto* slots : {&lo.gear_ids, &lo.appearance_ids}) {
            changed |= std::erase_if(*slots, [&](const auto& kv) { return was(kv.second); }) > 0;
        }
        if (changed) store.save_loadout(char_id, lo);
    }
    if (const std::string text = store.get_extra(char_id, "ship_loadouts"); !text.empty()) {
        std::vector<ShipLoadout> ships = decode_ship_loadouts(text);
        bool changed = false;
        for (ShipLoadout& lo : ships) {
            if (was(lo.chassis_id)) {
                lo.chassis_id = 0;
                changed = true;
            }
            changed |= std::erase_if(lo.part_ids, [&](const auto& kv) { return was(kv.second); }) > 0;
        }
        if (changed) store.set_extra(char_id, "ship_loadouts", encode_ship_loadouts(ships));
    }
    if (credits > 0 || points > 0) {
        if (const auto rec = store.find(char_id)) {
            store.update_economy(char_id, rec->credits + credits, rec->faction_points + points, rec->experience,
                                 rec->active_loadout);
        }
    }
}

bool migrate_retired_list(std::vector<ItemInstance>& items, const ItemCatalog& catalog, RetiredMigration& out) {
    bool changed = false;
    std::vector<ItemInstance> kept;
    kept.reserve(items.size());
    for (ItemInstance& i : items) {
        bool refund = false;
        const std::string to = retired_replacement(catalog, i.def_id, i.quantity, out, &refund);
        if (!to.empty()) {
            i.def_id = to;
            changed = true;
        }
        if (refund) {
            changed = true;
        } else {
            kept.push_back(std::move(i));
        }
    }
    items = std::move(kept);
    return changed;
}

namespace {
std::string with_commas(int64_t n) {
    std::string digits = std::to_string(n < 0 ? -n : n);
    for (int i = int(digits.size()) - 3; i > 0; i -= 3) digits.insert(size_t(i), ",");
    return (n < 0 ? "-" : "") + digits;
}
} // namespace

std::vector<std::string> retired_notices(const RetiredMigration& migration, const ItemCatalog& catalog) {
    std::vector<std::string> out;
    for (const auto& [id, t] : migration.retired) {
        const RetiredItem* r = nullptr;
        for (const RetiredItem& e : catalog.retired_items()) {
            if (e.id == id) r = &e;
        }
        if (r == nullptr) continue;
        std::string line = (t.count > 1 ? std::format("{} x{}", r->name, t.count) : r->name) + " is no longer in the game";
        if (!r->reason.empty()) line += " (" + r->reason + ")";
        if (!r->replaced_by.empty()) {
            const ItemDef* to = catalog.find(r->replaced_by);
            line += ": it is now " + (to ? to->display_name : r->replaced_by) + ".";
        } else if (t.credits > 0 || t.faction_points > 0) {
            line += ": refunded ";
            if (t.credits > 0) line += with_commas(t.credits) + " credits";
            if (t.credits > 0 && t.faction_points > 0) line += " and ";
            if (t.faction_points > 0) line += with_commas(t.faction_points) + " Faction Points";
            line += ".";
        } else {
            line += ": it was taken away.";
        }
        out.push_back(std::move(line));
    }
    return out;
}

std::string standard_ammo_grant_notice() {
    std::string rounds = std::to_string(starting_standard_ammo);
    for (int i = int(rounds.size()) - 3; i > 0; i -= 3) rounds.insert(size_t(i), ",");
    return "You've been issued " + rounds +
           " Standard Tibanna Cells: standard guns need them now (Std Ammo slot, U to swap)";
}

void MemoryCharacterStore::add_xp_ledger(std::span<const XpLedgerEntry> rows) {
    for (const XpLedgerEntry& row : rows) {
        const auto same = std::find_if(xp_ledger_.begin(), xp_ledger_.end(), [&](const XpLedgerEntry& e) {
            return e.character == row.character && e.hour == row.hour && e.profession == row.profession &&
                   e.source == row.source;
        });
        if (same != xp_ledger_.end()) {
            same->xp += row.xp;
        } else {
            xp_ledger_.push_back(row);
        }
    }
}

std::vector<XpLedgerEntry> MemoryCharacterStore::list_xp_ledger(PersistentId character) {
    std::vector<XpLedgerEntry> out;
    for (const XpLedgerEntry& e : xp_ledger_) {
        if (e.character == character) out.push_back(e);
    }
    std::stable_sort(out.begin(), out.end(), [](const XpLedgerEntry& a, const XpLedgerEntry& b) {
        return std::tie(a.hour, a.profession, a.source) < std::tie(b.hour, b.profession, b.source);
    });
    return out;
}

int64_t MemoryCharacterStore::record_match(const MatchTelemetry& match) {
    MatchTelemetry stored = match;
    stored.id = int64_t(matches_.size()) + 1;
    matches_.push_back(std::move(stored));
    return matches_.back().id;
}

std::vector<MatchTelemetry> MemoryCharacterStore::list_matches(size_t limit) {
    std::vector<MatchTelemetry> out;
    for (auto it = matches_.rbegin(); it != matches_.rend() && out.size() < limit; ++it) {
        out.push_back(*it);
    }
    return out;
}

int64_t MemoryCharacterStore::record_bug(const BugReport& report) {
    if (int64_t(bugs_.size()) >= max_bug_reports) return 0;
    BugReport stored = report;
    stored.id = next_bug_++;
    bugs_.push_back(std::move(stored));
    return bugs_.back().id;
}

std::vector<BugReport> MemoryCharacterStore::list_bugs(size_t limit) {
    std::vector<BugReport> out;
    for (auto it = bugs_.rbegin(); it != bugs_.rend() && out.size() < limit; ++it) {
        out.push_back(*it);
    }
    return out;
}

int64_t MemoryCharacterStore::clear_bugs() {
    return int64_t(std::exchange(bugs_, {}).size());
}

int64_t MemoryCharacterStore::record_player_report(const PlayerReport& report) {
    if (int64_t(player_reports_.size()) >= max_player_reports) return 0;
    PlayerReport stored = report;
    stored.id = next_player_report_++;
    if (stored.reported_at == 0) {
        stored.reported_at = int64_t(std::chrono::duration_cast<std::chrono::seconds>(
                                         std::chrono::system_clock::now().time_since_epoch())
                                         .count());
    }
    player_reports_.push_back(std::move(stored));
    return player_reports_.back().id;
}

std::vector<PlayerReport> MemoryCharacterStore::list_player_reports(size_t limit) {
    std::vector<PlayerReport> out;
    for (auto it = player_reports_.rbegin(); it != player_reports_.rend() && out.size() < limit; ++it) {
        out.push_back(*it);
    }
    return out;
}

int64_t MemoryCharacterStore::clear_player_reports() {
    return int64_t(std::exchange(player_reports_, {}).size());
}

int64_t MemoryCharacterStore::count_player_reports_by(uint64_t account, int64_t since) {
    if (account == 0) return 0;
    return int64_t(std::count_if(player_reports_.begin(), player_reports_.end(), [&](const PlayerReport& r) {
        return r.account == account && r.reported_at >= since;
    }));
}

std::vector<StructureRecord> MemoryStructureStore::list_structures(const std::string& planet) {
    std::vector<StructureRecord> out;
    for (const auto& [id, r] : structures_) {
        if (r.planet == planet) out.push_back(r);
    }
    return out;
}

std::vector<StructureRecord> MemoryStructureStore::list_owned(PersistentId owner) {
    std::vector<StructureRecord> out;
    for (const auto& [id, r] : structures_) {
        if (r.placed.owner == owner) out.push_back(r);
    }
    return out;
}

StructureRecord MemoryStructureStore::create_structure(const StructureRecord& record) {
    StructureRecord saved = record;
    saved.placed.id = next_id_++;
    structures_[saved.placed.id] = saved;
    return saved;
}

void MemoryStructureStore::save_structure(const StructureRecord& record) {
    if (structures_.contains(record.placed.id)) structures_[record.placed.id] = record;
}

bool MemoryStructureStore::remove_structure(PersistentId id) {
    std::erase_if(items_, [&](const auto& entry) { return entry.second.structure == id; });
    return structures_.erase(id) > 0;
}

std::vector<StructureItem> MemoryStructureStore::list_structure_items(PersistentId structure) {
    std::vector<StructureItem> out;
    for (const auto& [id, item] : items_) {
        if (item.structure == structure) out.push_back(item);
    }
    return out;
}

StructureItem MemoryStructureStore::add_structure_item(const StructureItem& item) {
    StructureItem saved = item;
    saved.id = next_item_++;
    items_[saved.id] = saved;
    return saved;
}

void MemoryStructureStore::save_structure_item(const StructureItem& item) {
    if (items_.contains(item.id)) items_[item.id] = item;
}

bool MemoryStructureStore::remove_structure_item(PersistentId id) { return items_.erase(id) > 0; }

std::vector<City> MemoryStructureStore::list_cities(const std::string& planet) {
    std::vector<City> out;
    for (const auto& [id, city] : cities_) {
        if (city.planet == planet) out.push_back(city);
    }
    return out;
}

City MemoryStructureStore::create_city(const City& city) {
    City saved = city;
    saved.id = next_city_++;
    cities_[saved.id] = saved;
    return saved;
}

void MemoryStructureStore::save_city(const City& city) {
    if (cities_.contains(city.id)) cities_[city.id] = city;
}

bool MemoryStructureStore::remove_city(PersistentId id) { return cities_.erase(id) > 0; }

std::string clean_report_text(const std::string& text, size_t max_chars, bool keep_newlines) {
    std::string out;
    size_t chars = 0;
    for (size_t i = 0; i < text.size() && chars < max_chars;) {
        const uint8_t c = uint8_t(text[i]);
        size_t length = 1;
        if (c >= 0xF0) length = 4;
        else if (c >= 0xE0) length = 3;
        else if (c >= 0xC0) length = 2;
        if (c >= 0x80 && c < 0xC0) {  // a stray continuation byte
            ++i;
            continue;
        }
        if (i + length > text.size()) break;  // cut off inside a character
        if (length == 1) {
            if (c == '\n' && keep_newlines) {
                while (!out.empty() && out.back() == ' ') out.pop_back();
                if (!out.empty() && out.back() != '\n') out += '\n';  // (no runs of blank lines)
            } else if (c < 0x20 || c == 0x7F) {
                if (!out.empty() && out.back() != ' ' && out.back() != '\n') out += ' ';
            } else {
                out += char(c);
            }
            ++chars;
            ++i;
            continue;
        }
        const std::string_view piece(text.data() + i, length);
        // C1 controls (U+0080..U+009F) and the bidirectional overrides (U+202A..U+202E, U+2066..U+2069).
        const bool c1 = c == 0xC2 && uint8_t(piece[1]) >= 0x80 && uint8_t(piece[1]) <= 0x9F;
        const bool bidi = c == 0xE2 && ((uint8_t(piece[1]) == 0x80 && uint8_t(piece[2]) >= 0xAA && uint8_t(piece[2]) <= 0xAE) ||
                                        (uint8_t(piece[1]) == 0x81 && uint8_t(piece[2]) >= 0xA6 && uint8_t(piece[2]) <= 0xA9));
        if (!c1 && !bidi) {
            out += piece;
            ++chars;
        }
        i += length;
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '\n')) out.pop_back();
    size_t start = 0;
    while (start < out.size() && (out[start] == ' ' || out[start] == '\n')) ++start;
    return out.substr(start);
}

} // namespace swbfo::core
