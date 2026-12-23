// A dungeon's gates (docs/DUNGEONS.md, E4): doorways shut to anyone they
// aren't open to, from a hub file's [gate]s. A gate opens at its panel for
// the user's group nearby, for a while (Reset), to whoever's done its Quest
// or holds its Key; else the panel's alarm brings its Guard, the first of
// them carrying the Key. Shut gates are walls to a player (their
// locked_structures, as a locked house's doors), crossed freely from the
// inside; each player's StructureSync says which are shut to them.

#include <algorithm>
#include <cmath>
#include <format>

#include "swbfo/core/crafting.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

constexpr double panel_reach = 4.0;  // m, as far as a terminal is used from

// A comma list's items, in order.
std::vector<std::string> comma_list(const std::string& list) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= list.size()) {
        const size_t end = std::min(list.find(',', start), list.size());
        std::string item = list.substr(start, end - start);
        std::erase_if(item, [](char c) { return c == ' ' || c == '\t'; });
        if (!item.empty()) out.push_back(std::move(item));
        start = end + 1;
    }
    return out;
}

}  // namespace

void GameServer::set_gates(std::vector<MapGate> gates) {
    gates_ = std::move(gates);
    gate_states_.assign(gates_.size(), GateState{});
    std::vector<StructureCollision> doorways;
    doorways.reserve(gates_.size());
    for (size_t i = 0; i < gates_.size(); ++i) {
        const MapGate& g = gates_[i];
        doorways.push_back(gate_doorway(g.from, g.to, g.height, g.outside, gate_id(i)));
    }
    world_.set_gates(std::move(doorways));
    ++structures_rev_;  // everyone's locks and StructureSync
}

bool GameServer::gate_shut_to(size_t index, const std::string& name) const {
    if (index >= gate_states_.size()) return false;
    const auto& open = gate_states_[index].open_until;
    const auto it = open.find(name);
    return it == open.end() || it->second <= now_;
}

void GameServer::gates_changed() {
    ++structures_rev_;
    for (Client& c : clients_) c.structures_sync_tick = 0;  // now, not at the next resend
}

void GameServer::tick_gates() {
    bool changed = false;
    for (GateState& state : gate_states_) {
        for (auto it = state.open_until.begin(); it != state.open_until.end();) {
            if (it->second <= now_) {
                it = state.open_until.erase(it);
                changed = true;
            } else {
                ++it;
            }
        }
    }
    if (changed) gates_changed();
    // A forge's users are sent out once its work is done (Galaxies threw
    // them out of the bunker): those still alive and by it.
    for (size_t i = 0; i < gate_states_.size(); ++i) {
        GateState& state = gate_states_[i];
        if (state.eject_at <= 0 || state.eject_at > now_) continue;
        state.eject_at = 0;
        const MapGate& gate = gates_[i];
        if (!gate.forge) continue;
        for (const std::string& name : state.eject) {
            Client* c = find_named(name);
            if (c == nullptr || c->life != Life::alive || c->state.vehicle >= 0) continue;
            const Vec3 d = c->state.position - gate.from;
            if (std::hypot(d.x, d.z) > gate.reach) continue;
            Vec3 at = world_.clamp(gate.forge->exit);
            if (std::isnan(at.y)) {
                const double terrain = world_.terrain().height_at(at.x, at.z);
                at.y = world_.support_at(at.x, at.z, terrain + 1.0, c->stats.move.step_up).height;
                if (at.y < -1e8) at.y = terrain;
            }
            c->state.position = at;
            c->state.velocity = {};
            c->history.clear();
            ++c->spawn_count;
            notify(c->entity, "You're escorted out of the bunker");
        }
        state.eject.clear();
    }
}

void GameServer::use_gate_panel(Client& client, size_t index, int code) {
    if (index >= gates_.size() || client.life != Life::alive) return;
    const MapGate& gate = gates_[index];
    GateState& state = gate_states_[index];
    if (!gate.has_panel) return;
    const Vec3 me = client.state.position;
    if (std::hypot(me.x - gate.panel.x, me.z - gate.panel.z) > panel_reach ||
        (!std::isnan(gate.panel.y) && std::abs(me.y - gate.panel.y) > panel_reach)) {
        notify(client.entity, "Too far from the " + gate.name + "'s panel");
        return;
    }
    const Vec3 panel_at{gate.panel.x, std::isnan(gate.panel.y) ? me.y : gate.panel.y, gate.panel.z};
    // Disabled until a console sets its flag (D3: "use the SECURITY CONSOLE").
    const std::vector<std::string> flags_needed = comma_list(gate.needs_flag);
    if (std::any_of(flags_needed.begin(), flags_needed.end(), [&](const std::string& f) { return !flags_.contains(f); })) {
        notify(client.entity, gate.locked_text.empty() ? "It's disabled" : gate.locked_text);
        return;
    }
    // A trade's door or forge: its user must be of its Trade.
    if (!gate.trade.empty()) {
        const ProfessionDef* trade = config_.professions != nullptr ? config_.professions->find(gate.trade) : nullptr;
        const int level = config_.professions != nullptr
                              ? config_.professions->level_for(profession_xp(client.professions, gate.trade))
                              : 0;
        if (level < gate.trade_level) {
            notify(client.entity, std::format("Access denied: it needs a level {} {}", gate.trade_level,
                                              trade != nullptr ? trade->name : gate.trade));
            return;
        }
    }
    // Who goes through: the user and their group's members here, alive, by
    // the panel.
    std::vector<Client*> party{&client};
    if (const std::optional<GroupView> group = groups_->group_of(client.name)) {
        for (const std::string& m : group->members) {
            if (m == client.name) continue;
            Client* other = find_named(m);
            if (other == nullptr || other->bot || other->life != Life::alive) continue;
            const Vec3 d = other->state.position - panel_at;
            if (std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z) <= gate.reach) party.push_back(other);
        }
    }
    if (gate.forge) {
        use_forge(client, index, party);
        return;
    }
    if (!gate.clears_zone.empty()) {
        use_switch(client, index);
        return;
    }
    if (!gate.loot_table.empty() || !gate.gives.empty()) {
        use_container(client, index);
        return;
    }
    if (gate.exit) {
        use_exit(client);
        return;
    }
    if (gate.console) {
        use_console(client, index, code, party);
        return;
    }
    for (const std::string& item : gate.needs) {
        if (held_count(client, item) <= 0) {
            notify(client.entity, "Access denied: it needs the " + item_name(item));
            return;
        }
    }
    const std::vector<std::string> keys = comma_list(gate.key);
    const std::string first_key = keys.empty() ? std::string() : keys.front();
    bool access = false;
    // A keypad: the right number opens it; a wrong one is only refused. No
    // number (its Keycard button) tries the rest: a quest, a keycard.
    if (!gate.needs_flag.empty() && gate.code <= 0 && gate.key.empty() && gate.quest.empty()) {
        access = true;  // (its flag was all it wanted: the elevator's override)
    }
    if (gate.code > 0 && code > 0) {
        if (code != gate.code) {
            notify(client.entity, "The number that you entered is not a valid code for this door");
            return;
        }
        access = true;
    }
    if (!access && !gate.quest.empty()) {
        for (const Client* c : party) {
            access = access || std::any_of(c->quests.begin(), c->quests.end(), [&](const QuestProgress& p) {
                return p.done && ("," + gate.quest + ",").find("," + p.id + ",") != std::string::npos;
            });
        }
    }
    for (const std::string& key : keys) {
        if (access || held_count(client, key) <= 0) continue;
        access = true;
        if (!gate.keep_key) take_items(client, key, 1);
    }
    if (access) {
        const int minutes = int(std::lround(gate.reset / 60));
        for (Client* c : party) {
            state.open_until[c->name] = now_ + gate.reset;
            notify(c->entity, std::format("The {} opens ({} min)", gate.name, minutes));
        }
        gates_changed();
        return;
    }
    if (gate.code > 0 && gate.guards.empty() && gate.key_holder.empty()) {
        notify(client.entity, keys.empty() ? "Enter the door's code" : "Enter the door's code, or use a keycard");
        return;
    }
    if ((gate.guards.empty() && gate.key_holder.empty()) || !on_spawn_ambush) {
        notify(client.entity, keys.empty()       ? "Access denied"
                              : keys.size() == 1 ? "Access denied: it needs the " + item_name(first_key)
                                                 : "Access denied: it needs one of " + std::to_string(keys.size()) + " keys");
        return;
    }
    // The alarm: once while its guards are about.
    const bool sounding = std::any_of(state.guards.begin(), state.guards.end(), [&](uint32_t e) {
        const Npc* npc = find_npc(e);
        return npc != nullptr && npc->life == Life::alive;
    });
    if (sounding) {
        notify(client.entity, "The alarm is already sounding");
        return;
    }
    state.guards.clear();
    if (!gate.key_holder.empty()) state.guards = on_spawn_ambush(gate.key_holder, 1, panel_at, client.entity, false);
    for (const auto& [type, count] : gate.guards) {
        const std::vector<uint32_t> more = on_spawn_ambush(type, count, panel_at, client.entity, false);
        state.guards.insert(state.guards.end(), more.begin(), more.end());
    }
    state.key_carrier = state.guards.empty() ? 0 : state.guards.front();
    for (Client* c : party) {
        notify(c->entity, first_key.empty() ? "Security alert!"
                                            : std::format("Security alert! Someone's coming with the {}", item_name(first_key)));
    }
}

void GameServer::gate_guard_killed(uint32_t npc_entity, uint32_t killer_entity) {
    for (size_t i = 0; i < gates_.size(); ++i) {
        GateState& state = gate_states_[i];
        if (state.key_carrier == 0 || state.key_carrier != npc_entity) continue;
        state.key_carrier = 0;
        const std::vector<std::string> keys = comma_list(gates_[i].key);
        if (keys.empty()) continue;
        const std::string& key = keys.front();
        Client* killer = find(killer_entity);
        if (killer == nullptr || killer->bot) continue;
        give_item(*killer, key);
        notify(killer->entity, "You take the " + item_name(key));
    }
}

// A switch (D2): turns its zone off for a while (the gas leak shut off, the
// power cut), taking a Needs item if it names one.
void GameServer::use_switch(Client& client, size_t index) {
    const MapGate& gate = gates_[index];
    if (zone_clear_until_.contains(gate.clears_zone) && zone_clear_until_[gate.clears_zone] > now_) {
        notify(client.entity, gate.clears_text.empty() ? "It's already off" : "It's already off: " + gate.clears_text);
        return;
    }
    for (const std::string& item : gate.needs) {
        if (held_count(client, item) <= 0) {
            notify(client.entity, "It needs the " + item_name(item));
            return;
        }
    }
    for (const std::string& item : gate.needs) take_items(client, item, 1);
    zone_clear_until_[gate.clears_zone] = now_ + gate.clears_minutes * 60;
    const std::string said =
        std::format("{} ({} min)", gate.clears_text.empty() ? "You switch it off" : gate.clears_text,
                    int(std::lround(gate.clears_minutes)));
    notify(client.entity, said);
    for (Client& c : clients_) {
        if (&c == &client || c.life != Life::alive) continue;
        const MapZone* zone = zone_at(c.state.position);
        if (zone != nullptr && zone->name == gate.clears_zone) notify(c.entity, said);
    }
}

// An exit (E1: an escape pod): out of the instance, its user alone, the
// quest event "escape" first (the Corvette's last step before going home).
void GameServer::use_exit(Client& client) {
    if (!config_.instance || !on_leave_instance) {
        notify(client.entity, "It goes nowhere from here");
        return;
    }
    quest_event(client, "escape", config_.instance->id);
    notify(client.entity, "Away you go");
    say(std::format("{} leaves the instance by its exit", client.name));
    on_leave_instance(client.entity);
}

// A console (D3): its text, the code it tells, the flag it sets, its item,
// its quest event; a choice of three settings first, if it has one.
void GameServer::use_console(Client& client, size_t index, int code, const std::vector<Client*>& party) {
    const MapGate& gate = gates_[index];
    GateState& state = gate_states_[index];
    const MapGate::Console& console = *gate.console;
    const Vec3 at{gate.panel.x, std::isnan(gate.panel.y) ? client.state.position.y : gate.panel.y, gate.panel.z};
    if (!state.used) {
        // Its crew, at its first use.
        state.used = true;
        if (on_spawn_ambush) {
            for (const auto& [type, count] : gate.guards) on_spawn_ambush(type, count, at, client.entity, false);
        }
    }
    for (const std::string& item : gate.needs) {
        if (!state.satisfied && held_count(client, item) <= 0) {
            notify(client.entity, console.missing_text.empty() ? "It needs the " + item_name(item) : console.missing_text);
            return;
        }
    }
    if (!console.choice.empty()) {
        const auto& v = console.values;
        if (code <= 0) {
            notify(client.entity, std::format("{}: {}%, {}% or {}%: key in a setting", gate.name, v[0], v[1], v[2]));
            return;
        }
        if (std::find(v.begin(), v.end(), code) == v.end()) {
            notify(client.entity, std::format("{} isn't one of its settings ({}, {} or {})", code, v[0], v[1], v[2]));
            return;
        }
        const int right = console.choice == "lowest" ? *std::min_element(v.begin(), v.end())
                                                              : *std::max_element(v.begin(), v.end());
        if (code != right) {
            notify(client.entity, std::format("You set it to {}%. It appears to be running normally", code));
            return;
        }
    }
    if (!state.satisfied && !gate.needs.empty()) {
        for (const std::string& item : gate.needs) take_items(client, item, 1);
        notify(client.entity, "You put the " + item_name(gate.needs.front()) + " in");
    }
    state.satisfied = true;
    std::string said = console.text;
    if (!console.choice.empty()) said = std::format("You set it to {}%. {}", code, said);
    if (!console.tells.empty()) {
        for (const MapGate& door : gates_) {
            if (door.name == console.tells && door.code > 0) said += (said.empty() ? "" : " ") + std::to_string(door.code);
        }
    }
    if (!console.sets.empty()) flags_.insert(console.sets);
    if (!console.gives.empty() && state.given.insert(client.name).second) {
        give_item(client, console.gives);
        said += (said.empty() ? "Received " : " (received ") + item_name(console.gives) + (said.empty() ? "" : ")");
    }
    notify(client.entity, said.empty() ? "Nothing happens" : said);
    if (!console.event.empty()) {
        // For everyone aboard an instance; elsewhere, its user's group by it.
        const std::string detail = config_.instance ? config_.instance->id : std::string();
        if (config_.instance) {
            for (Client& c : clients_) {
                if (!c.bot) quest_event(c, console.event, detail);
            }
        } else {
            for (Client* c : party) quest_event(*c, console.event, detail);
        }
    }
}

// A container (D2): what's in it, for each player once a Refill.
void GameServer::use_container(Client& client, size_t index) {
    const MapGate& gate = gates_[index];
    GateState& state = gate_states_[index];
    const auto it = state.open_until.find(client.name);
    if (it != state.open_until.end() && it->second > now_) {
        notify(client.entity, std::format("The {} is empty ({} min to refill)", gate.name,
                                          int(std::ceil((it->second - now_) / 60))));
        return;
    }
    state.open_until[client.name] = now_ + gate.refill;
    std::vector<std::pair<std::string, ItemGrade>> found;
    int64_t credits = 0;
    if (!gate.gives.empty()) {
        found.emplace_back(gate.gives, ItemGrade::standard);
    } else if (on_roll_loot) {
        const RolledLoot rolled = on_roll_loot(gate.loot_table, gate.loot_level);
        credits = rolled.credits;
        for (const RolledLootItem& item : rolled.items) {
            if (store_ != nullptr && client.character != 0) {
                store_->grant_item(
                    {0, client.character, item.def_id, item.grade, "", sockets_json(item.sockets), 1, item.mark});
            } else {
                uint64_t next_id = 1;
                for (const ItemInstance& have : client.items) next_id = std::max(next_id, have.id + 1);
                client.items.push_back({next_id, 0, item.def_id, item.grade, "", sockets_json(item.sockets), 1, item.mark});
            }
            found.emplace_back(item.def_id, item.grade);
        }
        if (store_ != nullptr && client.character != 0 && !rolled.items.empty()) {
            client.items = store_->list_items(client.character);
        }
        ++client.inventory_rev;
        client.last_sync_tick = 0;
    }
    if (!gate.gives.empty()) give_item(client, gate.gives);
    if (credits > 0) award_credits(client.entity, credits);
    if (!gate.guards.empty() && on_spawn_ambush) {
        // What was minding it (D3: a super battle droid in each Corvette crate).
        const Vec3 at{gate.panel.x, std::isnan(gate.panel.y) ? client.state.position.y : gate.panel.y, gate.panel.z};
        for (const auto& [type, count] : gate.guards) on_spawn_ambush(type, count, at, client.entity, false);
    }
    if (found.empty() && credits <= 0) {
        notify(client.entity, "You search the " + gate.name + " but find nothing of value");
        return;
    }
    std::string list;
    for (const auto& [id, grade] : found) list += (list.empty() ? "" : ", ") + item_name(id);
    if (credits > 0) list += std::format("{}{} Cr", list.empty() ? "" : ", ", credits);
    notify(client.entity, "You find " + list);
}

// A forge (E7): one of each Inputs item and a Recipe's first item, held,
// for its second, made at Exceptional and the crafter's top Mk; then the
// user and their group by it are sent out (tick_gates).
void GameServer::use_forge(Client& client, size_t index, const std::vector<Client*>& party) {
    const MapGate& gate = gates_[index];
    GateState& state = gate_states_[index];
    if (!gate.forge) return;
    if (state.eject_at > 0) {
        notify(client.entity, "The " + gate.name + " is cooling down");
        return;
    }
    // The first recipe whose item they hold (so the jetpack's base, its
    // first, means the jetpack, whatever armor's carried too).
    const auto recipe = std::find_if(gate.forge->recipes.begin(), gate.forge->recipes.end(),
                                     [&](const auto& r) { return held_count(client, r.from) > 0; });
    if (recipe == gate.forge->recipes.end()) {
        // What it takes: Bounty Hunter armor, and whatever else (a Jetpack Base).
        std::string takes = "Bounty Hunter armor";
        for (const auto& r : gate.forge->recipes) {
            const ItemDef* def = config_.catalog != nullptr ? config_.catalog->find(r.from) : nullptr;
            if (def != nullptr && def->kind == ItemKind::armor) continue;
            takes += " or the " + item_name(r.from);
        }
        notify(client.entity, "Nothing to work on: the " + gate.name + " takes " + takes);
        return;
    }
    // Its needs, each the first of its choices held.
    std::vector<std::vector<std::string>> needs;
    if (recipe->needs) {
        needs = *recipe->needs;
    } else {
        for (const std::string& item : gate.forge->inputs) needs.push_back({item});
    }
    std::vector<std::string> taken;
    for (const std::vector<std::string>& choice : needs) {
        const auto held = std::find_if(choice.begin(), choice.end(), [&](const std::string& item) {
            const int wanted = 1 + int(std::count(taken.begin(), taken.end(), item)) + (item == recipe->from ? 1 : 0);
            return held_count(client, item) >= wanted;
        });
        if (held == choice.end()) {
            std::string names;
            for (size_t i = 0; i < choice.size(); ++i) {
                names += (i == 0 ? "the " : i + 1 == choice.size() ? " or the " : ", the ") + item_name(choice[i]);
            }
            notify(client.entity, "The " + gate.name + " needs " + names);
            return;
        }
        taken.push_back(*held);
    }
    for (const std::string& item : taken) take_items(client, item, 1);
    take_items(client, recipe->from, 1);
    const int level = config_.professions != nullptr
                          ? config_.professions->level_for(profession_xp(client.professions, gate.trade))
                          : 0;
    const ItemDef* made = config_.catalog != nullptr ? config_.catalog->find(recipe->made) : nullptr;
    const int mark = made != nullptr && item_takes_marks(*made) ? craft_max_mark(level) : 0;
    ItemInstance item{0, client.character, recipe->made, ItemGrade::exceptional, "", "{}", 1, mark};
    if (store_ != nullptr && client.character != 0) {
        store_->grant_item(item);
        client.items = store_->list_items(client.character);
    } else {
        uint64_t next_id = 1;
        for (const ItemInstance& have : client.items) next_id = std::max(next_id, have.id + 1);
        item.id = next_id;
        client.items.push_back(item);
    }
    ++client.inventory_rev;
    client.last_sync_tick = 0;
    notify(client.entity, std::format("The {} makes your {} (Exceptional, Mk {})", gate.name, item_name(recipe->made),
                                      std::max(1, mark)));
    state.eject.clear();
    for (const Client* c : party) {
        state.eject.push_back(c->name);
        if (c != &client) notify(c->entity, std::format("{} has made the {}", client.name, item_name(recipe->made)));
    }
    state.eject_at = now_ + gate.forge->eject_after;
    for (const Client* c : party) {
        notify(c->entity, std::format("Security will see you out in {} s", int(std::lround(gate.forge->eject_after))));
    }
}

}  // namespace swbfo::core
