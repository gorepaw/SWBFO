// Professions on the server (docs/PROFESSIONS.md, docs/PERKS.md): experience
// from what players do, levels, and the perks they've learned.
#include <algorithm>
#include <format>

#include "swbfo/core/server.h"

namespace swbfo::core {

const std::vector<ProfessionProgress>* GameServer::professions_of(uint32_t entity) const {
    const Client* client = find(entity);
    return client ? &client->professions : nullptr;
}

std::string GameServer::held_profession(const Client& client) const {
    if (config_.professions == nullptr || client.state.vehicle >= 0) {
        return {};
    }
    const WeaponDef* w = weapon_in_slot(loadout_of(client), client.state.combat.weapon);
    const ProfessionDef* def = w ? config_.professions->for_archetype(w->archetype) : nullptr;
    return def && def->available ? def->id : std::string();
}

bool GameServer::profession_open(const Client& client, const std::string& id) const {
    return profession_open(client.quests, id);
}

bool GameServer::profession_open(std::span<const QuestProgress> quests, const std::string& id) const {
    const ProfessionDef* def = config_.professions != nullptr ? config_.professions->find(id) : nullptr;
    if (def == nullptr || def->unlock.empty()) return true;
    return std::any_of(quests.begin(), quests.end(),
                       [&](const QuestProgress& q) { return q.done && q.id == def->unlock; });
}

std::optional<int64_t> GameServer::profession_xp_due(std::span<const ProfessionProgress> professions,
                                                     std::span<const QuestProgress> quests, const std::string& id,
                                                     int64_t xp, double gain) const {
    const ProfessionBook* book = config_.professions;
    const ProfessionDef* def = book ? book->find(id) : nullptr;
    if (def == nullptr || !def->available || xp <= 0) {
        return std::nullopt;
    }
    // The Studious Inspiration's gain, and the profession's own xp perks.
    const double perks = std::max(0.0, perk_bonus(*book, professions, id, "xp"));
    xp = int64_t(std::llround(double(xp) * std::max(0.0, gain) * (1.0 + perks)));
    if (!licensed(*book, professions, id)) {
        return std::nullopt;  // only a licence holder levels it (docs/PERKS.md)
    }
    if (!profession_open(quests, id)) {
        return std::nullopt;  // not open to them yet (the Force: docs/JEDI.md, J4)
    }
    return xp;
}

std::string GameServer::level_up_line(const ProfessionDef& def, int before, int after) {
    std::string text = std::format("{} reached level {}", def.name, after);
    for (const int level : def.perk_tiers()) {
        if (def.chooses() && level > before && level <= after) {
            text += std::format(": a trainer can teach you a level-{} perk", level);
        }
    }
    return text;
}

bool GameServer::tactical_archetype(std::string_view archetype) {
    const std::optional<WeaponArchetype> a = weapon_archetype_from_name(archetype);
    return a == WeaponArchetype::grenade || a == WeaponArchetype::placed || a == WeaponArchetype::utility ||
           a == WeaponArchetype::gadget;
}

std::string GameServer::credit_profession(const Client& client) const {
    const auto items = [&]() -> std::string {  // the item's that did it (credit_)
        if (config_.professions == nullptr || credit_.owner != client.entity || credit_.archetype.empty()) return {};
        const ProfessionDef* def = config_.professions->for_archetype(credit_.archetype);
        return def != nullptr && def->available ? def->id : std::string();
    };
    // An ability's is its own profession's (docs/XP_BALANCE.md 4.5), though
    // it lands after its user boards a vehicle.
    if (config_.professions != nullptr && credit_.owner == client.entity && !credit_.profession.empty()) {
        const ProfessionDef* def = config_.professions->find(credit_.profession);
        if (def != nullptr && def->available) return def->id;
    }
    // A tactical set down or thrown before boarding is still its own.
    if (credit_.tactical) {
        if (std::string id = items(); !id.empty()) return id;
    }
    // From a vehicle (a starfighter's guns, a speeder's, a gunner's seat):
    // Pilot's, not the ground loadout's, nor its own missile's archetype.
    if (config_.professions != nullptr && client.state.vehicle >= 0) {
        const ProfessionDef* pilot = config_.professions->find("pilot");
        return pilot != nullptr && pilot->available ? pilot->id : std::string();
    }
    if (std::string id = items(); !id.empty()) return id;
    return held_profession(client);
}

int64_t GameServer::earn_profession_xp(Client& client, const std::string& id, int64_t xp, bool battle,
                                       int content_level) {
    const ProfessionBook* book = config_.professions;
    const ProfessionDef* def = book ? book->find(id) : nullptr;
    if (def == nullptr || !def->available || xp <= 0) {
        return 0;
    }
    // Content far below the profession pays less, never under the floor (4.2).
    if (!battle && content_level > 0) {
        xp = level_gap_xp(xp, book->level_for(profession_xp(client.professions, id)), content_level);
    }
    // A Studious Inspiration. A battle's had its Studious in the match (the
    // hub's routed share, at the reward): not twice.
    const double gain = battle ? 1.0 : std::max(0.0, client.stats.xp_gain);
    if (store_ == nullptr || client.character == 0) {
        // A match: the hub saves it with the battle's rewards, its perks and
        // gates there (profession_xp_due, as here: bug report 76).
        xp = int64_t(std::llround(double(xp) * gain));
        client.battle_profession_xp[id] += xp;
        return 0;
    }
    const std::optional<int64_t> due = profession_xp_due(client.professions, client.quests, id, xp, gain);
    if (!due) {
        return 0;
    }
    xp = *due;
    ledger_xp(client.character, id, xp);
    quest_event(client, "xp", id);  // (Getting Started: "earn Pistols experience")
    const int before = book->level_for(profession_xp(client.professions, id));
    const int after = book->level_for(add_profession_xp(client.professions, id, xp));
    ++client.profession_rev;
    client.professions_dirty = true;
    if (after == before) {
        return xp;
    }
    notify(client.entity, level_up_line(*def, before, after));
    save_professions(client);
    offer_called_quests(client);  // (any two at 100: the Force calls)
    if (!conquest_) resume_hand_offs(client);  // (a Legacy quest held back for combat level)
    return xp;
}

int64_t GameServer::route_xp(Client& client, int64_t xp, bool battle, int content_level) {
    if (config_.professions == nullptr || xp <= 0) {
        return 0;
    }
    const std::vector<std::string> ids = routed_professions(*config_.professions, loadout_of(client));
    if (ids.empty()) {
        return 0;
    }
    const int64_t share = std::max<int64_t>(1, xp / int64_t(ids.size()));
    int64_t got = 0;
    for (const std::string& id : ids) {
        got += earn_profession_xp(client, id, share, battle, content_level);
        if (!battle) companion_share_xp(client, id, share, content_level);  // (a battle's reward: its companions aren't out here)
    }
    return got;
}

void GameServer::companion_share_xp(Client& client, const std::string& profession, int64_t xp, int content_level) {
    const ProfessionDef* def = config_.professions != nullptr ? config_.professions->find(profession) : nullptr;
    // 60% of a weapon's (docs/XP_BALANCE.md, Creature Handler: on the steep
    // curve about 3 levels behind at 100; half until 2026-12-22).
    const int64_t share = xp * 3 / 5;
    if (def == nullptr || def->category != ProfessionCategory::weapon || share <= 0) return;
    // Each kind out once (The Pack's two creatures earn it once; a droid
    // beside a creature, each its own).
    bool creature = false, droid = false;
    for (const ActiveCompanion& c : companions_) {
        if (c.owner != client.entity) continue;
        (c.template_id.starts_with("droid_") ? droid : creature) = true;
    }
    if (creature) earn_profession_xp(client, "creature_handler", share, false, content_level);
    if (droid) earn_profession_xp(client, "droid_operations", share, false, content_level);
}

int GameServer::combat_level_of(const Client& client) const {
    return config_.professions != nullptr ? combat_level(*config_.professions, loadout_of(client), client.professions) : 1;
}

int GameServer::fight_level(uint32_t entity) const {
    if (entity == 0) return 0;
    if (const Client* c = find(entity)) return combat_level_of(*c);
    for (const ActiveCompanion& c : companions_) {
        if (c.entity != entity) continue;
        // Its owner's handling level (docs/OPEN_WORLD_SCALING.md: the owner,
        // 2026-12-23), what its Mk is held to; 1 if unlicensed.
        const Client* owner = find(c.owner);
        return owner != nullptr ? std::max(1, handling_level(*owner, c.template_id)) : 0;
    }
    const Npc* npc = find_npc(entity);
    return npc != nullptr ? npc->level : 0;
}

bool GameServer::levelled_npc(uint32_t entity) const {
    if (entity == 0 || find(entity) != nullptr) return false;
    for (const ActiveCompanion& c : companions_) {
        if (c.entity == entity) return false;
    }
    const Npc* npc = find_npc(entity);
    return npc != nullptr && npc->level > 0;
}

double GameServer::level_factor(uint32_t attacker, uint32_t victim) const {
    if (conquest_ || attacker == 0 || attacker == victim) return 1.0;
    const int a = fight_level(attacker);
    const int v = a > 0 ? fight_level(victim) : 0;
    if (a <= 0 || v <= 0) return 1.0;
    double factor = level_damage_factor(a, v);
    // The combat level against NPCs (combat_level_bonus): a player's or
    // companion's side only, never NPC on NPC.
    const bool from_npc = levelled_npc(attacker), to_npc = levelled_npc(victim);
    if (to_npc && !from_npc) factor *= combat_level_bonus(a);
    if (from_npc && !to_npc) factor /= combat_level_bonus(v);
    return factor;
}

double GameServer::npc_gun_growth(const Npc& shooter) const {
    if (conquest_ || shooter.level <= world_growth_reference || !levelled_npc(shooter.entity)) return 1.0;
    return world_growth(shooter.level);
}

void GameServer::set_npc_level(uint32_t entity, int level) {
    if (Npc* npc = find_npc(entity)) npc->level = std::max(0, level);
}

void GameServer::save_professions(Client& client) {
    if (store_ == nullptr || client.character == 0 || !client.professions_dirty) {
        return;
    }
    try {
        store_->save_professions(client.character, client.professions);
        client.professions_dirty = false;
    } catch (const std::exception& error) {
        say(std::format("profession save error for {}: {}", client.name, error.what()));
    }
}

void GameServer::send_profession_sync(Client& client) {
    net::ProfessionSync sync;
    sync.revision = client.profession_rev;
    sync.professions = client.professions;
    link_.send(client.endpoint, net::encode(sync));
    client.profession_sync_tick = tick_;
}

int64_t GameServer::award_profession_xp(const std::string& name, const std::map<std::string, int64_t>& earned,
                                        int64_t routed, bool battle, std::vector<std::string>* level_ups,
                                        const std::vector<std::string>* routed_to, double routed_units) {
    const ProfessionBook* book = config_.professions;
    if (book == nullptr || store_ == nullptr || (earned.empty() && routed <= 0 && routed_units <= 0)) {
        return 0;
    }
    const XpSource xp_from(*this, battle ? "battle" : xp_source_);
    // A share of `routed_units` for profession `id`, at its level in `progress`.
    const auto unit_share = [&](std::span<const ProfessionProgress> progress, const std::string& id, size_t ways) {
        const int level = book->level_for(profession_xp(progress, id));
        return int64_t(std::llround(routed_units / double(std::max<size_t>(1, ways)) * double(level_unit_xp(level))));
    };
    int64_t got = 0;
    for (Client& client : clients_) {
        if (client.name == name && client.character != 0) {
            for (const auto& [id, xp] : earned) {
                got += earn_profession_xp(client, id, xp, battle);
            }
            if (routed_to != nullptr) {
                if (routed > 0 && !routed_to->empty()) {
                    const int64_t share = std::max<int64_t>(1, routed / int64_t(routed_to->size()));  // (as route_xp's)
                    for (const std::string& id : *routed_to) got += earn_profession_xp(client, id, share, battle);
                }
            } else {
                got += route_xp(client, routed, battle);
            }
            if (routed_units > 0 && config_.professions != nullptr) {
                const std::vector<std::string> ids =
                    routed_to != nullptr ? *routed_to : routed_professions(*config_.professions, loadout_of(client));
                const std::vector<ProfessionProgress> levels = client.professions;  // (before any of it)
                for (const std::string& id : ids) {
                    got += earn_profession_xp(client, id, unit_share(levels, id, ids.size()), battle);
                }
            }
            save_professions(client);
            return got;
        }
    }
    // Not here (on a battle's server): saved, as it would be here (their
    // perks, the licence and Unlock gates: profession_xp_due), and
    // shown by the battle (bug report 76). A battle's gain is 1 here too; a
    // Studious Inspiration is only known while they're on. Their perks are
    // their extras' (stored_professions): without them no licensed
    // profession (a Doctor's, a Squad Leader's) earned anything in a queued
    // battle (bug report 192).
    try {
        const auto saved = store_->find_by_name(name);
        if (!saved) {
            return 0;
        }
        std::vector<ProfessionProgress> progress = stored_professions(saved->id);
        const std::vector<QuestProgress> quests = store_->list_quests(saved->id);
        const auto earn = [&](const std::string& id, int64_t xp) {
            const std::optional<int64_t> due = profession_xp_due(progress, quests, id, xp, 1.0);
            if (!due) return;
            const int before = book->level_for(profession_xp(progress, id));
            const int after = book->level_for(add_profession_xp(progress, id, *due));
            got += *due;
            ledger_xp(saved->id, id, *due);
            if (after != before && level_ups != nullptr) level_ups->push_back(level_up_line(*book->find(id), before, after));
        };
        for (const auto& [id, xp] : earned) {
            earn(id, xp);
        }
        const auto route = [&](const std::vector<std::string>& ids) {
            if (ids.empty()) return;
            const int64_t share = std::max<int64_t>(1, routed / int64_t(ids.size()));  // (as route_xp's)
            for (const std::string& id : ids) earn(id, share);
        };
        if (routed > 0 && routed_to != nullptr) {
            route(*routed_to);
        } else if (routed > 0 && config_.catalog != nullptr) {
            const std::vector<CharacterLoadout> loadouts = store_->list_loadouts(saved->id);
            const auto active = std::find_if(loadouts.begin(), loadouts.end(), [&](const CharacterLoadout& cl) {
                return cl.slot_index == saved->active_loadout;
            });
            if (active != loadouts.end()) {
                const Species species = species_from_name(saved->species).value_or(Species::human);
                const Loadout lo = config_.catalog->build_loadout(*active, store_->list_items(saved->id), species);
                route(routed_professions(*book, lo));
            }
        }
        store_->save_professions(saved->id, progress);
    } catch (const std::exception& error) {
        say(std::format("profession save error for {}: {}", name, error.what()));
        return 0;
    }
    return got;
}

void GameServer::ledger_xp(PersistentId character, const std::string& profession, int64_t xp) {
    if (character == 0 || xp <= 0) return;
    xp_ledger_[{character, unix_now() / 3600, profession, xp_source_}] += xp;
}

void GameServer::flush_xp_ledger() {
    if (store_ == nullptr || xp_ledger_.empty()) return;
    std::vector<XpLedgerEntry> rows;
    rows.reserve(xp_ledger_.size());
    for (const auto& [key, xp] : xp_ledger_) {
        const auto& [character, hour, profession, source] = key;
        rows.push_back({character, hour, profession, source, xp});
    }
    xp_ledger_.clear();  // (not kept on a failure: it's a measure, not anyone's experience)
    try {
        store_->add_xp_ledger(rows);
    } catch (const std::exception& error) {
        say(std::format("experience ledger error, {} row(s) not kept: {}", rows.size(), error.what()));
    }
}

bool GameServer::wears_garb(const Client& client, std::string_view garb) const {
    const std::vector<std::string>& worn = loadout_of(client).garb;
    return std::find(worn.begin(), worn.end(), garb) != worn.end();
}

void GameServer::apply_professions(const Client& client, const CharacterLoadout& cl, Loadout& loadout) const {
    if (config_.professions != nullptr) {
        apply_profession_perks(loadout, *config_.professions, client.professions);
    }
    // The Force pool (docs/JEDI.md, J4), once the Force is open to them;
    // until then Force garb's stats do nothing (docs/TAILORING.md).
    if (config_.professions != nullptr && config_.professions->find("force") != nullptr &&
        profession_open(client, "force")) {
        loadout.gear.push_back(
            Gear{"force", "force", {{Stat::max_force, force_pool_size}, {Stat::force_regen, force_pool_regen}}});
    } else {
        std::erase_if(loadout.gear, [](const Gear& g) { return g.name.starts_with(force_garb_gear); });
    }
    // Stage 12: its abilities, specialist levels, Companion Slot and slices.
    fill_specialist_loadout(client, cl, loadout);
}

} // namespace swbfo::core
