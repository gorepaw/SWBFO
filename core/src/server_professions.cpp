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
    const ProfessionDef* def = config_.professions != nullptr ? config_.professions->find(id) : nullptr;
    if (def == nullptr || def->unlock.empty()) return true;
    return std::any_of(client.quests.begin(), client.quests.end(),
                       [&](const QuestProgress& q) { return q.done && q.id == def->unlock; });
}

std::string GameServer::credit_profession(const Client& client) const {
    // From a vehicle (a starfighter's guns, a speeder's, a gunner's seat):
    // Pilot's, not the ground loadout's, nor its own missile's archetype.
    if (config_.professions != nullptr && client.state.vehicle >= 0) {
        const ProfessionDef* pilot = config_.professions->find("pilot");
        return pilot != nullptr && pilot->available ? pilot->id : std::string();
    }
    if (config_.professions != nullptr && credit_.owner == client.entity && !credit_.archetype.empty()) {
        const ProfessionDef* def = config_.professions->for_archetype(credit_.archetype);
        if (def != nullptr && def->available) return def->id;
    }
    return held_profession(client);
}

int64_t GameServer::earn_profession_xp(Client& client, const std::string& id, int64_t xp, bool paced, bool battle) {
    const ProfessionBook* book = config_.professions;
    const ProfessionDef* def = book ? book->find(id) : nullptr;
    if (def == nullptr || !def->available || xp <= 0) {
        return 0;
    }
    // A Studious Inspiration, and the profession's own xp perks. A battle's
    // had its Studious in the match (the hub's routed share, at the reward):
    // not twice. Its perks only here: a match has its players' professions
    // only to show them (bug report 76), so it adds none.
    const bool match = store_ == nullptr || client.character == 0;
    const double gain = battle ? 1.0 : std::max(0.0, client.stats.xp_gain);
    const double perks = match ? 0.0 : std::max(0.0, perk_bonus(*book, client.professions, id, "xp"));
    xp = int64_t(std::llround(double(xp) * gain * (1.0 + perks)));
    // Pilot experience in a terminal battle: five times the open world's
    // (combat vehicles earn what mounts do otherwise, which is too slow).
    constexpr int64_t battle_pilot_factor = 5;
    if (conquest_ && id == "pilot") xp *= battle_pilot_factor;
    if (match) {
        // A match: the hub saves it with the battle's rewards.
        client.battle_profession_xp[id] += xp;
        return 0;
    }
    if (paced) {
        xp = int64_t(std::llround(double(xp) * (battle ? book->battle_pace() : book->xp_pace())));
    }
    if (!licensed(*book, client.professions, id)) {
        return 0;  // only a licence holder levels it (docs/PERKS.md)
    }
    if (!profession_open(client, id)) {
        return 0;  // not open to them yet (the Force: docs/JEDI.md, J4)
    }
    quest_event(client, "xp", id);  // (Getting Started: "earn Pistols experience")
    const int before = book->level_for(profession_xp(client.professions, id));
    const int after = book->level_for(add_profession_xp(client.professions, id, xp));
    ++client.profession_rev;
    client.professions_dirty = true;
    if (after == before) {
        return xp;
    }
    std::string text = std::format("{} reached level {}", def->name, after);
    for (const int level : def->perk_tiers()) {
        if (def->chooses() && level > before && level <= after) {
            text += std::format(": a trainer can teach you a level-{} perk", level);
        }
    }
    notify(client.entity, text);
    save_professions(client);
    offer_called_quests(client);  // (any two at 100: the Force calls)
    return xp;
}

int64_t GameServer::route_xp(Client& client, int64_t xp, bool paced, bool battle) {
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
        got += earn_profession_xp(client, id, share, paced, battle);
    }
    return got;
}

int GameServer::combat_level_of(const Client& client) const {
    return config_.professions != nullptr ? combat_level(*config_.professions, loadout_of(client), client.professions) : 1;
}

int GameServer::fight_level(uint32_t entity) const {
    if (entity == 0) return 0;
    if (const Client* c = find(entity)) return combat_level_of(*c);
    for (const ActiveCompanion& c : companions_) {
        if (c.entity != entity) continue;
        const Client* owner = find(c.owner);
        return owner != nullptr ? combat_level_of(*owner) : 0;
    }
    const Npc* npc = find_npc(entity);
    return npc != nullptr ? npc->level : 0;
}

double GameServer::level_factor(uint32_t attacker, uint32_t victim) const {
    if (conquest_ || attacker == 0 || attacker == victim) return 1.0;
    const int a = fight_level(attacker);
    const int v = a > 0 ? fight_level(victim) : 0;
    return a > 0 && v > 0 ? level_damage_factor(a, v) : 1.0;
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
                                        int64_t routed, bool battle) {
    const ProfessionBook* book = config_.professions;
    if (book == nullptr || store_ == nullptr || (earned.empty() && routed <= 0)) {
        return 0;
    }
    int64_t got = 0;
    for (Client& client : clients_) {
        if (client.name == name && client.character != 0) {
            for (const auto& [id, xp] : earned) {
                got += earn_profession_xp(client, id, xp, true, battle);
            }
            got += route_xp(client, routed, true, battle);
            save_professions(client);
            return got;
        }
    }
    // Not here (still on the battle's server): saved for when they're back.
    try {
        const auto saved = store_->find_by_name(name);
        if (!saved) {
            return 0;
        }
        std::vector<ProfessionProgress> progress = store_->list_professions(saved->id);
        const double pace = battle ? book->battle_pace() : book->xp_pace();
        const auto paced = [&](int64_t xp) { return int64_t(std::llround(double(xp) * pace)); };
        for (const auto& [id, xp] : earned) {
            if (const ProfessionDef* def = book->find(id); def && def->available && xp > 0) {
                add_profession_xp(progress, id, paced(xp));
                got += paced(xp);
            }
        }
        if (routed > 0 && config_.catalog != nullptr) {
            const std::vector<CharacterLoadout> loadouts = store_->list_loadouts(saved->id);
            const auto active = std::find_if(loadouts.begin(), loadouts.end(), [&](const CharacterLoadout& cl) {
                return cl.slot_index == saved->active_loadout;
            });
            if (active != loadouts.end()) {
                const Species species = species_from_name(saved->species).value_or(Species::human);
                const Loadout lo = config_.catalog->build_loadout(*active, store_->list_items(saved->id), species);
                const std::vector<std::string> ids = routed_professions(*book, lo);
                for (const std::string& id : ids) {
                    if (const ProfessionDef* def = book->find(id); def && def->available) {
                        const int64_t share = paced(std::max<int64_t>(1, routed / int64_t(ids.size())));
                        add_profession_xp(progress, id, share);
                        got += share;
                    }
                }
            }
        }
        store_->save_professions(saved->id, progress);
    } catch (const std::exception& error) {
        say(std::format("profession save error for {}: {}", name, error.what()));
        return 0;
    }
    return got;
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
