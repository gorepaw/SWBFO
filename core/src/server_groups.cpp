// Players' groups (groups.h, docs/DESIGN.md, Groups): the chat's group
// commands, a kill shared by the group's members near it, its corpses taken
// in turn, and its better gear rolled for, Need, Greed or Pass, as World of
// Warcraft's group loot does. Each player sees their group, an invite
// waiting and the rolls they're in through their GroupSync.
#include <algorithm>
#include <cmath>
#include <format>
#include <map>

#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

char lower(char c) {
    return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
}

bool same_name(std::string_view a, std::string_view b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return lower(x) == lower(y); });
}

// A member of `group` by their name typed in any case ("" none).
std::string member_named(const GroupView& group, const std::string& typed) {
    for (const std::string& m : group.members) {
        if (same_name(m, typed)) return m;
    }
    return {};
}

const char* choice_name(uint8_t choice) {
    switch (choice) {
    case net::GroupRequest::need: return "Need";
    case net::GroupRequest::greed: return "Greed";
    default: return "Pass";
    }
}

// A sync as compared for a change: the seconds left on its rolls aside
// (they count down every tick; the client counts them down itself).
net::GroupSync compared(net::GroupSync sync) {
    sync.revision = 0;
    for (net::LootRollState& r : sync.rolls) r.seconds_left = 0;
    return sync;
}

} // namespace

std::string GameServer::group_where() const {
    if (!config_.planet.empty()) return config_.planet;
    return config_.battlefield ? "a battle" : "here";
}

std::optional<uint32_t> GameServer::entity_named(const std::string& name) const {
    for (const Client& c : clients_) {
        if (c.name == name) return c.entity;
    }
    return std::nullopt;
}

void GameServer::offer_trip(uint32_t entity, uint32_t trip, const std::string& from, const std::string& where,
                            double seconds) {
    Client* client = find(entity);
    if (client == nullptr || client->bot) return;
    client->trip = Client::TripOffer{trip, from, where, now_ + seconds};
    client->group_seen_rev = ~uint64_t(0);  // rebuilt now, not in a second
    notify(entity, std::format("{} is going to the {}: come along? (the group window)", from, where));
}

GameServer::Client* GameServer::find_named(const std::string& name) {
    const auto it = std::find_if(clients_.begin(), clients_.end(), [&](const Client& c) { return c.name == name; });
    return it == clients_.end() ? nullptr : &*it;
}

void GameServer::group_arrive(Client& client) {
    if (client.bot || client.name.empty() || client.group_present) return;
    groups_->present(client.name, group_where());
    client.group_present = true;
    client.group_seen_rev = 0;
}

void GameServer::group_depart(Client& client) {
    if (!client.group_present) return;
    groups_->absent(client.name, group_where());
    client.group_present = false;
}

void GameServer::group_command(Client& client, const ChatCommand& command, uint32_t target) {
    using K = ChatCommand::Kind;
    const auto tell = [&](const std::string& line) { chat_->notice(client.name, line); };
    // Tells each of `members` but `except` a line.
    const auto tell_members = [&](const std::vector<std::string>& members, const std::string& except,
                                  const std::string& line) {
        for (const std::string& m : members) {
            if (m != except) chat_->notice(m, line);
        }
    };
    const std::optional<GroupView> before = groups_->group_of(client.name);
    switch (command.kind) {
    case K::invite: {
        std::string typed = command.name;
        if (typed.empty() && target != 0) {
            if (const Client* aimed = find(target); aimed != nullptr && !aimed->bot) typed = aimed->name;
        }
        if (typed.empty()) {
            tell("Invite whom? /invite <name>, or aim at them.");
            return;
        }
        const std::string them = chat_->online_name(typed);
        if (them.empty()) {
            tell(std::format("{} is not online.", typed));
            return;
        }
        // Ignored (docs/SOCIAL.md): no invite either way.
        if (them != client.name && groups_->ignores(them, client.name)) {
            tell(std::format("{} is ignoring you.", them));
            return;
        }
        if (them != client.name && groups_->ignores(client.name, them)) {
            tell(std::format("You're ignoring {}: /unignore {} first.", them, them));
            return;
        }
        switch (groups_->invite(client.name, them, now_)) {
        case GroupResult::ok:
            tell(std::format("You invite {} to your group.", them));
            chat_->notice(them, std::format("{} invites you to a group: /join or /decline.", client.name));
            break;
        case GroupResult::self: tell("You can't invite yourself."); break;
        case GroupResult::in_group: tell(std::format("{} is in a group already.", them)); break;
        case GroupResult::full: tell(std::format("Your group is full ({}).", group_max_members)); break;
        case GroupResult::not_leader:
            tell(std::format("Only your group's leader, {}, can invite.", before ? before->leader : std::string()));
            break;
        default: break;
        }
        return;
    }
    case K::join: {
        const std::string from = groups_->invite_for(client.name, now_);
        switch (groups_->accept(client.name, now_)) {
        case GroupResult::ok:
            if (const auto group = groups_->group_of(client.name)) {
                tell(std::format("You join {}'s group.", group->leader));
                tell_members(group->members, client.name, std::format("{} joins the group.", client.name));
            }
            break;
        case GroupResult::in_group: tell("You're in a group already: /leave it first."); break;
        case GroupResult::full: tell(std::format("{}'s group is full.", from)); break;
        default: tell("No one has invited you to a group (or the invite ran out)."); break;
        }
        return;
    }
    case K::decline: {
        const std::string from = groups_->invite_for(client.name, now_);
        if (groups_->decline(client.name) != GroupResult::ok || from.empty()) {
            tell("No invite to decline.");
            return;
        }
        tell(std::format("You decline {}'s invite.", from));
        chat_->notice(from, std::format("{} declines your invite.", client.name));
        return;
    }
    case K::leave: {
        if (!before || groups_->leave(client.name) != GroupResult::ok) {
            tell("You're not in a group.");
            return;
        }
        tell("You leave the group.");
        for (const std::string& m : before->members) {
            if (m == client.name) continue;
            const auto now_group = groups_->group_of(m);
            if (!now_group) {
                chat_->notice(m, std::format("{} leaves the group, and it breaks up.", client.name));
            } else if (now_group->leader != before->leader) {
                chat_->notice(m, std::format("{} leaves the group. {} leads it now.", client.name, now_group->leader));
            } else {
                chat_->notice(m, std::format("{} leaves the group.", client.name));
            }
        }
        return;
    }
    case K::kick:
    case K::leader: {
        const bool kick = command.kind == K::kick;
        if (!before) {
            tell("You're not in a group.");
            return;
        }
        if (command.name.empty()) {
            tell(kick ? "Remove whom? /kick <name>" : "Who's to lead? /leader <name>");
            return;
        }
        const std::string who = member_named(*before, command.name);
        if (who.empty()) {
            tell(std::format("{} isn't in your group.", command.name));
            return;
        }
        const GroupResult result = kick ? groups_->kick(client.name, who) : groups_->promote(client.name, who);
        switch (result) {
        case GroupResult::ok:
            if (kick) {
                chat_->notice(who, std::format("{} removes you from the group.", client.name));
                const auto now_group = groups_->group_of(client.name);
                if (!now_group) {
                    tell(std::format("You remove {}, and the group breaks up.", who));
                } else {
                    tell(std::format("You remove {} from the group.", who));
                    tell_members(now_group->members, client.name,
                                 std::format("{} removes {} from the group.", client.name, who));
                }
            } else {
                tell_members(before->members, "", std::format("{} leads the group now.", who));
            }
            break;
        case GroupResult::self: tell(kick ? "/leave to go yourself." : "You lead it already."); break;
        case GroupResult::not_leader:
            tell(std::format("Only the group's leader, {}, can do that.", before->leader));
            break;
        default: break;
        }
        return;
    }
    default:
        return;
    }
}

void GameServer::handle_group_request(Client& client, const net::GroupRequest& request) {
    using K = ChatCommand::Kind;
    const bool answers_trip = request.action == net::GroupRequest::trip_accept ||
                      request.action == net::GroupRequest::trip_decline;
    if (!client.group_present && !answers_trip) return;
    switch (request.action) {
    case net::GroupRequest::accept: group_command(client, {.kind = K::join}, 0); return;
    case net::GroupRequest::decline: group_command(client, {.kind = K::decline}, 0); return;
    case net::GroupRequest::leave: group_command(client, {.kind = K::leave}, 0); return;
    case net::GroupRequest::trip_accept:
    case net::GroupRequest::trip_decline: {
        // A trip offer answered (E1), while it stands.
        if (!client.trip || client.trip->until <= now_) return;
        const uint32_t trip = client.trip->id;
        client.trip.reset();
        client.group_seen_rev = ~uint64_t(0);
        if (on_trip_answer) on_trip_answer(client.entity, trip, request.action == net::GroupRequest::trip_accept);
        return;
    }
    case net::GroupRequest::roll: {
        if (request.choice == net::GroupRequest::none) return;
        for (LootRoll& roll : loot_rolls_) {
            if (roll.id != request.roll_id) continue;
            for (auto& [name, choice] : roll.choices) {
                if (name == client.name && choice == net::GroupRequest::none) {
                    choice = uint8_t(request.choice);
                    ++rolls_rev_;
                }
            }
        }
        return;
    }
    }
}

std::vector<uint32_t> GameServer::kill_party(uint32_t killer, Vec3 at) const {
    std::vector<uint32_t> party{killer};
    const Client* k = find(killer);
    if (k == nullptr || !k->group_present) return party;
    const std::optional<GroupView> group = groups_->group_of(k->name);
    if (!group) return party;
    for (const std::string& name : group->members) {
        if (name == k->name) continue;
        for (const Client& c : clients_) {
            if (c.name == name && c.group_present && (c.state.position - at).length() <= group_share_range) {
                party.push_back(c.entity);
            }
        }
    }
    return party;
}

void GameServer::drop_loot(uint32_t npc_entity, const std::vector<uint32_t>& party, const std::string& name,
                           Vec3 position, std::vector<net::LootItemEntry> items) {
    const uint32_t killer = party.empty() ? 0 : party.front();
    std::vector<std::string> names;
    for (const uint32_t e : party) {
        if (const Client* c = find(e)) names.push_back(c->name);
    }
    const std::optional<GroupView> group = names.size() > 1 ? groups_->group_of(names.front()) : std::nullopt;
    if (!group) {
        set_corpse_loot(npc_entity, killer, name, position, std::move(items));
        return;
    }
    // The corpse: whose turn it is.
    const std::string looter = groups_->next_looter(group->id, names);
    const Client* looter_client = find_named(looter);
    const uint32_t owner = looter_client ? looter_client->entity : killer;
    // Green (Standard) or better gear: rolled for.
    std::vector<net::LootItemEntry> kept;
    for (net::LootItemEntry& e : items) {
        const ItemDef* def = config_.catalog ? config_.catalog->find(e.def_id) : nullptr;
        if (def != nullptr && crafted_grade_only(*def)) e.grade = ItemGrade::standard;
        const std::optional<ItemGrade> shown = def ? shown_grade(*def, e.grade) : std::nullopt;
        if (!shown || *shown < ItemGrade::standard) {
            kept.push_back(std::move(e));
            continue;
        }
        LootRoll roll;
        roll.id = next_roll_id_++;
        roll.item = std::move(e);
        roll.corpse = npc_entity;
        roll.corpse_name = name;
        roll.position = position;
        roll.looter = looter;
        for (const std::string& n : names) roll.choices.emplace_back(n, uint8_t(net::GroupRequest::none));
        roll.ends = now_ + loot_roll_seconds;
        loot_rolls_.push_back(std::move(roll));
        ++rolls_rev_;
    }
    set_corpse_loot(npc_entity, owner, name, position, std::move(kept));
}

void GameServer::update_loot_rolls() {
    bool settled = false;
    for (LootRoll& roll : loot_rolls_) {
        const bool all = std::none_of(roll.choices.begin(), roll.choices.end(), [](const auto& c) {
            return c.second == net::GroupRequest::none;
        });
        if (all || now_ >= roll.ends) {
            settle_roll(roll);
            roll.id = 0;
            settled = true;
        }
    }
    if (settled) {
        std::erase_if(loot_rolls_, [](const LootRoll& r) { return r.id == 0; });
        ++rolls_rev_;
    }
}

void GameServer::settle_roll(LootRoll& roll) {
    const ItemDef* def = config_.catalog ? config_.catalog->find(roll.item.def_id) : nullptr;
    const std::string item = def ? item_display_name(*def, roll.item.mark) : roll.item.def_id;
    // Need beats Greed; those who didn't choose in time passed, and those
    // gone from this server can't be given it.
    std::vector<std::string> tier;
    uint8_t tier_choice = net::GroupRequest::pass;
    for (const uint8_t want : {uint8_t(net::GroupRequest::need), uint8_t(net::GroupRequest::greed)}) {
        for (const auto& [name, choice] : roll.choices) {
            if (choice == want && find_named(name) != nullptr) tier.push_back(name);
        }
        if (!tier.empty()) {
            tier_choice = want;
            break;
        }
    }
    std::map<std::string, int> rolled;
    std::string winner;
    if (!tier.empty()) {
        std::uniform_int_distribution<int> d100(1, 100);
        std::vector<std::string> left = tier;
        while (left.size() > 1) {  // (a tie rolls again among those tied)
            int best = 0;
            for (const std::string& n : left) best = std::max(best, rolled[n] = d100(roll_rng_));
            std::erase_if(left, [&](const std::string& n) { return rolled[n] != best; });
        }
        winner = left.front();
        if (!rolled.contains(winner)) rolled[winner] = d100(roll_rng_);
    }
    std::string line;
    if (!winner.empty()) {
        Client* c = find_named(winner);
        give_loot_item(*c, roll.item);
        notify(c->entity, "You won " + item);
        quest_event(*c, "loot");
        line = std::format("{}: {} wins ({} {})", item, winner, choice_name(tier_choice), rolled[winner]);
        for (const auto& [name, choice] : roll.choices) {
            if (name == winner) continue;
            const auto it = rolled.find(name);
            line += it != rolled.end() ? std::format(", {} {} {}", name, choice_name(choice), it->second)
                    : choice == net::GroupRequest::greed || choice == net::GroupRequest::need
                        ? std::format(", {} {}", name, choice_name(choice))
                        : std::format(", {} passed", name);
        }
        line += ".";
    } else {
        // All passed: back on the corpse, for whose turn it was.
        auto corpse = std::find_if(corpse_loots_.begin(), corpse_loots_.end(),
                                   [&](const CorpseLoot& c) { return c.npc_entity == roll.corpse; });
        const Client* looter = find_named(roll.looter);
        if (corpse != corpse_loots_.end()) {
            uint8_t slot = 0;
            for (const net::LootItemEntry& e : corpse->items) slot = std::max<uint8_t>(slot, uint8_t(e.slot + 1));
            roll.item.slot = slot;
            corpse->items.push_back(roll.item);
        } else if (looter != nullptr) {
            roll.item.slot = 0;
            corpse_loots_.push_back({next_loot_id_++, looter->entity, roll.corpse_name, roll.position, {roll.item}});
            corpse_loots_.back().expires = now_ + corpse_loot_seconds;
            if (next_loot_id_ == 0) next_loot_id_ = 0xF0000000u;
        }
        line = corpse != corpse_loots_.end() || looter != nullptr
                   ? std::format("Everyone passed on {}: it's left on the {} for {}.", item, roll.corpse_name,
                                 roll.looter)
                   : std::format("Everyone passed on {}.", item);
    }
    for (const auto& [name, choice] : roll.choices) chat_->notice(name, line);
}

void GameServer::give_loot_item(Client& client, const net::LootItemEntry& entry) {
    if (store_ != nullptr && client.character != 0) {
        store_->grant_item({0, client.character, entry.def_id, entry.grade, "", sockets_json(entry.sockets), 1, entry.mark});
        client.items = store_->list_items(client.character);
    } else {
        uint64_t next_id = 1;
        for (const ItemInstance& cur : client.items) next_id = std::max(next_id, cur.id + 1);
        client.items.push_back({next_id, 0, entry.def_id, entry.grade, "", sockets_json(entry.sockets), 1, entry.mark});
    }
    ++client.inventory_rev;
    client.last_sync_tick = 0;
}

void GameServer::refresh_group_sync(Client& client) {
    // Rebuilt when the roster or the rolls change, and every second (an
    // invite running out, someone arriving here).
    const uint64_t seen = (groups_->revision() << 24) ^ rolls_rev_;
    if (seen == client.group_seen_rev && tick_ - client.group_built_tick < uint32_t(config_.tick_rate)) return;
    client.group_seen_rev = seen;
    client.group_built_tick = tick_;
    net::GroupSync built;
    if (const std::optional<GroupView> group = groups_->group_of(client.name)) {
        built.leader = group->leader;
        for (const std::string& m : group->members) {
            const Client* here = find_named(m);
            built.members.push_back({m, groups_->where(m), here && here->group_present ? here->entity : 0});
        }
    }
    built.invite_from = groups_->invite_for(client.name, now_);
    if (client.trip && client.trip->until > now_) {
        built.trip_from = client.trip->from;
        built.trip = client.trip->where;
    } else {
        client.trip.reset();
    }
    for (const LootRoll& r : loot_rolls_) {
        for (const auto& [name, choice] : r.choices) {
            if (name != client.name) continue;
            built.rolls.push_back({r.id, r.item, float(std::max(0.0, r.ends - now_)), choice, r.corpse_name});
        }
        if (built.rolls.size() >= net::max_group_rolls) break;
    }
    if (compared(built) == compared(client.group)) return;
    client.group = std::move(built);
    client.group.revision = ++client.group_rev;
    client.group_sync_tick = 0;
}

void GameServer::send_group_sync(Client& client) {
    for (net::LootRollState& state : client.group.rolls) {
        for (const LootRoll& r : loot_rolls_) {
            if (r.id == state.id) state.seconds_left = float(std::max(0.0, r.ends - now_));
        }
    }
    client.group_sync_tick = tick_;
    link_.send(client.endpoint, net::encode(net::Message{client.group}));
}

} // namespace swbfo::core
