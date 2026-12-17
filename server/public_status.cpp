#include "public_status.h"

#include <algorithm>
#include <cstdio>
#include <format>
#include <fstream>
#include <set>

#include "swbfo/core/build_info.h"
#include "swbfo/core/galaxy.h"
#include "swbfo/core/hub.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/server.h"

namespace swbfo::pub {

const std::vector<std::string>& faction_keys() {
    static const std::vector<std::string> keys = [] {
        std::vector<std::string> out;
        for (const auto key : core::playable_factions) out.emplace_back(key);
        out.emplace_back(none_faction);
        return out;
    }();
    return keys;
}

std::string allegiance_of(core::PvpFlag flag, const std::map<std::string, int64_t>& reputation, int64_t now) {
    core::pvp_update(flag, now);
    if (flag.flagged()) return std::string(core::pvp_side_key(flag.side));
    std::string best(none_faction);
    int64_t most = 0;
    for (const auto key : core::playable_factions) {
        const auto it = reputation.find(std::string(key));
        if (it != reputation.end() && it->second > most) {
            most = it->second;
            best = std::string(key);
        }
    }
    return best;
}

std::string allegiance_of(core::CharacterStore& store, core::PersistentId character, int64_t now) {
    return allegiance_of(core::decode_pvp_flag(store.get_extra(character, "pvp_flag")), store.list_reputation(character), now);
}

std::string json_string(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            out += std::format("\\u{:04x}", unsigned(static_cast<unsigned char>(c)));
        } else {
            out += c;
        }
    }
    return out + "\"";
}

namespace {

// The people (not bots, not Game Masters) on a server.
void add_people(const core::GameServer* server, std::set<std::string>& everyone, int& count, core::CharacterStore* store) {
    if (server == nullptr) return;
    for (const uint32_t entity : server->players()) {
        const std::string name = server->name_of(entity);
        if (name.empty()) continue;
        if (store != nullptr) {
            const auto saved = store->find_by_name(name);
            if (saved && store->get_extra(saved->id, "gm") == "1") continue;
        }
        ++count;
        everyone.insert(name);
    }
}

}  // namespace

PublicStatus collect_status(const StatusSources& sources, int64_t now, double uptime) {
    PublicStatus status;
    status.time = now;
    status.protocol = core::net::protocol_version;
    status.version = std::string(core::version());
    status.uptime = uptime;
    std::set<std::string> everyone;
    const auto count_servers = [&](const std::vector<const core::GameServer*>& servers, int& people) {
        for (const core::GameServer* server : servers) add_people(server, everyone, people, sources.store);
    };
    for (const StatusPlanet& planet : sources.planets) {
        PublicStatus::Planet entry;
        entry.name = planet.name;
        add_people(planet.server, everyone, entry.players, sources.store);
        status.planets.push_back(entry);
        if (planet.hub != nullptr) {
            const auto battles = planet.hub->battle_servers();
            status.battles += int(battles.size());
            count_servers(battles, status.battle_players);
            status.queued += int(planet.hub->queued_count());
        }
    }
    if (sources.galaxy != nullptr) {
        const auto instances = sources.galaxy->instance_servers();
        status.instances = int(instances.size());
        count_servers(instances, status.instance_players);
    }
    status.players = int(everyone.size());
    for (const std::string& key : faction_keys()) status.factions[key] = 0;
    for (const std::string& name : everyone) {
        std::string side(none_faction);
        if (sources.store != nullptr) {
            if (const auto saved = sources.store->find_by_name(name)) side = allegiance_of(*sources.store, saved->id, now);
        }
        ++status.factions[side];
    }
    return status;
}

std::string status_json(const PublicStatus& s) {
    std::string out = std::format("{{\"time\":{},\"protocol\":{},\"version\":{},\"uptime\":{},\"players\":{},\"planets\":[",
                                  s.time, s.protocol, json_string(s.version), int64_t(s.uptime), s.players);
    bool first = true;
    for (const auto& planet : s.planets) {
        out += std::format("{}{{\"name\":{},\"players\":{}}}", first ? "" : ",", json_string(planet.name), planet.players);
        first = false;
    }
    out += "],\"factions\":{";
    first = true;
    for (const std::string& key : faction_keys()) {
        const auto it = s.factions.find(key);
        out += std::format("{}{}:{}", first ? "" : ",", json_string(key), it == s.factions.end() ? 0 : it->second);
        first = false;
    }
    out += std::format("}},\"battles\":{{\"running\":{},\"players\":{},\"queued\":{}}},"
                       "\"instances\":{{\"running\":{},\"players\":{}}}}}\n",
                       s.battles, s.battle_players, s.queued, s.instances, s.instance_players);
    return out;
}

bool write_file_atomic(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::path temp = path;
    temp += ".tmp";
    try {
        {
            std::ofstream file(temp, std::ios::binary | std::ios::trunc);
            file << text;
            file.flush();
            if (!file) return false;
        }
        std::filesystem::rename(temp, path);  // replaces the old file in one step
        return true;
    } catch (const std::exception&) {
        std::error_code ignore;
        std::filesystem::remove(temp, ignore);
        return false;
    }
}

}  // namespace swbfo::pub
