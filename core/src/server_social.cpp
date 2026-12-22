// Friends and ignores (docs/SOCIAL.md; groups.h keeps the lists for every
// server in the process): the chat's /friend, /unfriend, /friends, /ignore,
// /unignore and /ignores, each player's lists saved with their character,
// and their SocialSync: their friends (online, where, whether they're
// friends both ways, and where on this server's map those shown are) and
// whom they ignore. What an ignored player says, whispers and emotes isn't
// sent (ChatChannel::since_for), and their whispers and group invites are
// refused (server.cpp, server_groups.cpp).
#include <algorithm>
#include <cmath>
#include <exception>
#include <format>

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

// The entry of `names` that's `typed` in any case (names.end() none).
std::vector<std::string>::iterator named(std::vector<std::string>& names, const std::string& typed) {
    return std::find_if(names.begin(), names.end(), [&](const std::string& n) { return same_name(n, typed); });
}

// A sync as compared for a change (its revision aside).
net::SocialSync compared(net::SocialSync sync) {
    sync.revision = 0;
    return sync;
}

} // namespace

void GameServer::social_arrive(Client& client) {
    if (client.bot || client.name.empty()) return;
    if (!groups_->has_social(client.name)) {
        SocialLists lists;
        if (store_ != nullptr && client.character != 0) {
            try {
                lists = store_->load_social(client.character);
            } catch (const std::exception& e) {
                say(std::format("{}'s friends and ignores weren't read: {}", client.name, e.what()));
            }
        }
        groups_->set_social(client.name, std::move(lists));
    }
    client.social_seen_rev = 0;
}

std::string GameServer::character_named(const std::string& typed) const {
    if (typed.empty()) return {};
    std::string them = chat_->online_name(typed);
    if (them.empty() && store_ != nullptr) {
        try {
            them = store_->character_name(typed);
        } catch (const std::exception&) {
            them.clear();
        }
    }
    return them;
}

void GameServer::social_command(Client& client, const ChatCommand& command) {
    using K = ChatCommand::Kind;
    if (client.bot || client.name.empty()) return;
    const auto tell = [&](const std::string& line) { chat_->notice(client.name, line); };
    // A list told in as many lines as it takes (a notice is cut at 255 bytes).
    const auto tell_list = [&](const std::string& head, const std::vector<std::string>& entries) {
        std::string line = head;
        for (size_t i = 0; i < entries.size(); ++i) {
            const std::string entry = entries[i] + (i + 1 < entries.size() ? ", " : ".");
            if (line.size() + entry.size() > 240) {
                tell(line);
                line.clear();
            }
            line += entry;
        }
        if (!line.empty()) tell(line);
    };
    SocialLists lists = groups_->social(client.name);
    const auto save = [&] {
        groups_->set_social(client.name, lists);
        if (store_ != nullptr && client.character != 0) {
            try {
                store_->save_social(client.character, lists);
            } catch (const std::exception& e) {
                say(std::format("{}'s friends and ignores weren't saved: {}", client.name, e.what()));
            }
        }
        client.social_seen_rev = 0;  // (their sync rebuilt now, not in a second)
    };
    const auto list_friends = [&] {
        if (lists.friends.empty()) {
            tell("Your friends list is empty. /friend <name> adds someone.");
            return;
        }
        // Online first, then the rest, each in the order added.
        std::vector<std::string> on, off;
        for (const std::string& name : lists.friends) {
            const std::string where = groups_->where(name);
            if (where.empty()) {
                off.push_back(name + " (offline)");
                continue;
            }
            const bool mutual = groups_->befriends(name, client.name);
            const Client* here = find_named(name);
            const bool shown = mutual && here != nullptr && friend_shown(client, *here);
            on.push_back(std::format("{} ({}{})", name, where,
                                     shown    ? ", on your map"
                                     : mutual ? ""
                                              : ", hasn't added you"));
        }
        on.insert(on.end(), off.begin(), off.end());
        tell_list(std::format("Friends ({} of {}): ", lists.friends.size(), friends_max), on);
    };
    const auto list_ignores = [&] {
        if (lists.ignores.empty()) {
            tell("You're ignoring no one. /ignore <name> hides what someone says and their invites.");
            return;
        }
        tell_list(std::format("Ignoring ({} of {}): ", lists.ignores.size(), ignores_max), lists.ignores);
    };

    switch (command.kind) {
    case K::friends:
        list_friends();
        return;
    case K::ignores:
        list_ignores();
        return;
    case K::friend_add:
    case K::ignore_add: {
        const bool adding_friend = command.kind == K::friend_add;
        if (command.name.empty()) {
            if (adding_friend) {
                list_friends();
                tell("/friend <name> adds a friend; /unfriend <name> takes one off.");
            } else {
                list_ignores();
                tell("/ignore <name> ignores someone; /unignore <name> stops.");
            }
            return;
        }
        const std::string them = character_named(command.name);
        if (them.empty()) {
            tell(std::format("No one is called \"{}\".", command.name));
            return;
        }
        if (them == client.name) {
            tell(adding_friend ? "You can't add yourself as a friend." : "You can't ignore yourself.");
            return;
        }
        std::vector<std::string>& into = adding_friend ? lists.friends : lists.ignores;
        std::vector<std::string>& other = adding_friend ? lists.ignores : lists.friends;
        if (named(into, them) != into.end()) {
            tell(adding_friend ? std::format("{} is already on your friends list.", them)
                               : std::format("You're already ignoring {}.", them));
            return;
        }
        if (into.size() >= (adding_friend ? friends_max : ignores_max)) {
            tell(adding_friend ? std::format("Your friends list is full ({}): /unfriend someone first.", friends_max)
                               : std::format("Your ignore list is full ({}): /unignore someone first.", ignores_max));
            return;
        }
        // A friend isn't ignored, and one ignored is no friend.
        const auto was = named(other, them);
        const bool moved = was != other.end();
        if (moved) other.erase(was);
        into.push_back(them);
        save();
        if (adding_friend) {
            const bool mutual = groups_->befriends(them, client.name);
            tell(std::format("{} is now on your friends list{}. {}", them, moved ? " (and no longer ignored)" : "",
                             mutual ? "You're friends both ways: you'll see each other on the map."
                                    : std::format("When {} adds you too, you'll see each other on the map.", them)));
            // Told, if they're on and not ignoring you, so they can add you back.
            if (!mutual && chat_->online(them) && !groups_->ignores(them, client.name)) {
                chat_->notice(them, std::format("{} added you as a friend. /friend {} to see each other on the map.",
                                                client.name, client.name));
            }
        } else {
            // An invite of theirs waiting for you goes too.
            if (groups_->invite_for(client.name, now_) == them) groups_->decline(client.name);
            tell(std::format("You're ignoring {} now{}: you won't see what they say, whisper or emote, or get their "
                             "invites. /unignore {} to stop.",
                             them, moved ? " (and they're off your friends list)" : "", them));
        }
        return;
    }
    case K::friend_remove:
    case K::ignore_remove: {
        const bool friend_list = command.kind == K::friend_remove;
        std::vector<std::string>& from = friend_list ? lists.friends : lists.ignores;
        if (command.name.empty()) {
            tell(friend_list ? "Unfriend whom? /unfriend <name> (/friends lists them)."
                             : "Stop ignoring whom? /unignore <name> (/ignores lists them).");
            return;
        }
        const auto it = named(from, command.name);
        if (it == from.end()) {
            tell(friend_list ? std::format("{} isn't on your friends list.", command.name)
                             : std::format("You're not ignoring {}.", command.name));
            return;
        }
        const std::string them = *it;
        from.erase(it);
        save();
        tell(friend_list ? std::format("{} is off your friends list.", them)
                         : std::format("You're no longer ignoring {}.", them));
        return;
    }
    default:
        return;
    }
}

// A friend on your map (docs/SOCIAL.md): both of you on this server, out
// of a queued battle (its sides are the server's to show), they're not
// cloaked, and neither of you could hurt the other just now (PvP-flagged
// for other sides, on other sides of a city battle, a bounty between you).
// That each of you has the other as a friend is the caller's to check.
bool GameServer::friend_shown(const Client& viewer, const Client& other) const {
    if (conquest_ || &viewer == &other || other.bot || !other.group_present) return false;
    if (cloaked(other.entity)) return false;
    if (pvp_allowed(viewer.entity, other.entity) || pvp_allowed(other.entity, viewer.entity)) return false;
    return true;
}

void GameServer::refresh_social_sync(Client& client) {
    // Rebuilt when anyone's lists or whereabouts change, and every second
    // (friends here move).
    const uint64_t seen = groups_->social_revision();
    if (seen == client.social_seen_rev && tick_ - client.social_built_tick < uint32_t(config_.tick_rate)) return;
    client.social_seen_rev = seen;
    client.social_built_tick = tick_;
    const SocialLists lists = groups_->social(client.name);
    net::SocialSync built;
    for (const std::string& name : lists.friends) {
        net::FriendState f;
        f.name = name;
        f.where = groups_->where(name);
        f.mutual = !f.where.empty() && groups_->befriends(name, client.name);
        if (f.mutual) {
            if (const Client* other = find_named(name); other != nullptr && friend_shown(client, *other)) {
                f.shown = true;
                // (To the metre: one standing about isn't sent again and again.)
                f.x = float(std::round(other->state.position.x));
                f.z = float(std::round(other->state.position.z));
            }
        }
        built.friends.push_back(std::move(f));
    }
    built.ignores = lists.ignores;
    if (compared(built) == compared(client.social)) return;
    client.social = std::move(built);
    client.social.revision = ++client.social_rev;
    client.social_sync_tick = 0;
}

void GameServer::send_social_sync(Client& client) {
    client.social_sync_tick = tick_;
    link_.send(client.endpoint, net::encode(net::Message{client.social}));
}

} // namespace swbfo::core
