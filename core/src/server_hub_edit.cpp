// The placement editor's server side (docs/HUB_EDITOR.md): who may edit,
// and the running hub's places moved (the files are the hub's: Hub's editor).

#include <format>

#include "swbfo/core/server.h"

namespace swbfo::core {

net::HubEditReply GameServer::hub_edit(Client& client, const net::HubEditRequest& request) {
    net::HubEditReply reply;
    reply.serial = request.serial;
    constexpr uint32_t loopback = 0x7F000001;
    // A developer's own game: no accounts (so no live server), an admin
    // (everyone, there), on this machine, and a hub whose files are a
    // checkout's (Hub sets the editor only then).
    if (config_.auth_key || !client.admin || client.endpoint.address != loopback) {
        reply.message = "The placement editor is for a local game (no accounts), from its own machine.";
        return reply;
    }
    if (!hub_editor_) {
        reply.message = "The placement editor is off here: this hub's files aren't in a git checkout.";
        return reply;
    }
    if (request.kind >= hub_place_kinds) {
        reply.message = "That isn't something the editor places.";
        return reply;
    }
    return hub_editor_(HubEditCaller{client.name, client.state.position}, request);
}

bool GameServer::move_town_place(HubPlaceKind kind, uint32_t index, Vec3 position) {
    const auto set = [&](auto& list) {
        if (index >= list.size()) return false;
        list[index].position = position;
        return true;
    };
    bool moved = false;
    switch (kind) {
    case HubPlaceKind::vendor: moved = index < town_vendors_ && set(vendors_); break;
    case HubPlaceKind::mission_terminal: moved = set(mission_terminals_); break;
    case HubPlaceKind::workbench: moved = set(workbenches_); break;
    case HubPlaceKind::quartermaster: moved = set(quartermasters_); break;
    case HubPlaceKind::recruiter: moved = set(recruiters_); break;
    default: break;
    }
    if (!moved) return false;
    const net::HubPlaceMoved told{uint8_t(kind), index, 0, position};
    for (const Client& c : clients_) {
        if (!c.bot) link_.send(c.endpoint, net::encode(net::Message{told}));
    }
    return true;
}

bool GameServer::place_npc(uint32_t entity, Vec3 position, double yaw) {
    Npc* npc = find_npc(entity);
    if (npc == nullptr) return false;
    constexpr double lift = 1.0;  // (from a meter over where it's put, as add_npc does)
    const MoveParams params;
    npc->state.position = world_.clamp(position);
    npc->state.position.y =
        world_.support_at(npc->state.position.x, npc->state.position.z, position.y + lift, params.step_up).height;
    if (npc->state.position.y < -1e8) {
        npc->state.position.y = world_.terrain().height_at(npc->state.position.x, npc->state.position.z);
    }
    npc->state.velocity = {};
    npc->state.yaw = float(yaw);
    npc->input = MoveInput{};
    npc->input.yaw = float(yaw);
    npc->home = npc->state.position;
    for (net::QuestNpc& q : quest_npcs_) {
        if (q.entity == entity) q.position = npc->state.position;
    }
    const net::HubPlaceMoved told{uint8_t(HubPlaceKind::person), 0, entity, npc->state.position};
    for (const Client& c : clients_) {
        if (!c.bot) link_.send(c.endpoint, net::encode(net::Message{told}));
    }
    return true;
}

} // namespace swbfo::core
