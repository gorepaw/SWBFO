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

#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

constexpr double panel_reach = 4.0;  // m, as far as a terminal is used from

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
}

void GameServer::use_gate_panel(Client& client, size_t index) {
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
    bool access = false;
    if (!gate.quest.empty()) {
        for (const Client* c : party) {
            access = access || std::any_of(c->quests.begin(), c->quests.end(), [&](const QuestProgress& p) {
                return p.done && p.id == gate.quest;
            });
        }
    }
    if (!access && !gate.key.empty() && held_count(client, gate.key) > 0) {
        access = true;
        if (!gate.keep_key) take_items(client, gate.key, 1);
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
    if ((gate.guards.empty() && gate.key_holder.empty()) || !on_spawn_ambush) {
        notify(client.entity, gate.key.empty() ? "Access denied" : "Access denied: it needs the " + item_name(gate.key));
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
        notify(c->entity, gate.key.empty() ? "Security alert!"
                                           : std::format("Security alert! Someone's coming with the {}", item_name(gate.key)));
    }
}

void GameServer::gate_guard_killed(uint32_t npc_entity, uint32_t killer_entity) {
    for (size_t i = 0; i < gates_.size(); ++i) {
        GateState& state = gate_states_[i];
        if (state.key_carrier == 0 || state.key_carrier != npc_entity) continue;
        state.key_carrier = 0;
        const std::string& key = gates_[i].key;
        if (key.empty()) continue;
        Client* killer = find(killer_entity);
        if (killer == nullptr || killer->bot) continue;
        give_item(*killer, key);
        notify(killer->entity, "You take the " + item_name(key));
    }
}

}  // namespace swbfo::core
