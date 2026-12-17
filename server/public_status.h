// What the website's galaxy page shows live (docs/BACKEND.md, Public galaxy data): who is
// online, where and on which side, written as a JSON file the VPS's export reads.
// Players only: no bots, no Game Masters, no names, no positions.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/persistence.h"
#include "swbfo/core/pvp.h"

namespace swbfo::core {
class GameServer;
class Galaxy;
class Hub;
}  // namespace swbfo::core

namespace swbfo::pub {

// Which side a character stands with, as a faction key ("rebellion", "empire", "republic",
// "separatists") or "none": the side they're flagged for (a pending unflag or a battle's flag
// brought up to `now`), else the faction they have the most standing with if it's above zero.
// There are no classes or fixed factions: this is how the game sees whose side someone is on.
std::string allegiance_of(core::PvpFlag flag, const std::map<std::string, int64_t>& reputation, int64_t now);
// The same for a saved character (its extras and reputation).
std::string allegiance_of(core::CharacterStore& store, core::PersistentId character, int64_t now);

inline constexpr std::string_view none_faction = "none";
// "rebellion", "empire", "republic", "separatists", "none": the order everything lists them in.
const std::vector<std::string>& faction_keys();

struct PublicStatus {
    int64_t time = 0;     // unix seconds
    int protocol = 0;
    std::string version;
    double uptime = 0;    // seconds
    int players = 0;      // distinct people online, on any planet, battle or instance
    struct Planet {
        std::string name;
        int players = 0;
    };
    std::vector<Planet> planets;
    std::map<std::string, int> factions;  // by faction_keys()
    int battles = 0, battle_players = 0, queued = 0;
    int instances = 0, instance_players = 0;
};

// Where players are: each planet's server (the home one first) with its hub, if any, and the
// galaxy that owns the others' battles and instances (null: none).
struct StatusPlanet {
    std::string name;
    const core::GameServer* server = nullptr;
    const core::Hub* hub = nullptr;
};
struct StatusSources {
    std::vector<StatusPlanet> planets;
    const core::Galaxy* galaxy = nullptr;
    core::CharacterStore* store = nullptr;  // for their sides and Game Masters; null: all "none"
};

PublicStatus collect_status(const StatusSources& sources, int64_t now, double uptime);
std::string status_json(const PublicStatus& status);

// Writes `text` to `path` through a temporary file beside it and a rename, so a reader never
// sees half of it. Returns false (and leaves the old file) on failure.
bool write_file_atomic(const std::filesystem::path& path, const std::string& text);

// A JSON string literal ("..." with escapes) of UTF-8 text.
std::string json_string(std::string_view text);

}  // namespace swbfo::pub
