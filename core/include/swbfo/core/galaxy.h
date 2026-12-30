#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "swbfo/core/hub.h"
#include "swbfo/core/server.h"

namespace swbfo::core {

class CharacterStore;

// A planet (Stage 13): its terrain bake and its hub file (a city and its
// other towns, each the hub's).
struct PlanetConfig {
    std::string name;             // "Tatooine", as characters' locations name it
    std::filesystem::path bake;   // the terrain bake's prefix (imported_assets/terrain/naboo)
    std::filesystem::path hub;    // its hub file (game/hubs/theed.ini)
    int band_low = 1, band_high = 100;  // MissionBand: its missions' levels (docs/XP_BALANCE.md 4.4)
    std::string stem() const { return bake.filename().string(); }  // "naboo": what clients load
};

// An instance (docs/DUNGEONS.md, E1): a group's own copy of a place, on a
// server of its own while they're in it, as a battle is. A quest step with
// its Instance sends a player in, and their group with them: those by them
// are asked along.
struct InstanceConfig {
    std::string id;               // what quest steps' Instance names: "corvette_rebel"
    std::string name;             // where its players are: "Corellian Corvette"
    std::filesystem::path bake;   // its world's terrain bake (a void: imported_assets/terrain/dungeon1)
    std::filesystem::path hub;    // its hub file (Instance = yes): its people, foes, panels
    double minutes = 60;          // then everyone's sent out
    int max_players = 8;
    // Where its players come in (game space, y the floor's height); unset:
    // its hub's Spawn, on the ground there.
    std::optional<Vec3> arrival;
    // Where they go out to (and are saved at while in): a planet and a point
    // on it (game space; y below -1e8: the ground there).
    std::string exit_planet;
    Vec3 exit{0, -1e9, 0};
    std::string stem() const { return bake.filename().string(); }  // what clients load
};

struct GalaxyConfig {
    std::vector<PlanetConfig> planets;  // the first is the home planet
    std::vector<InstanceConfig> instances;
    // Starship fares between planets, by their names (lowercase), both ways
    // (Galaxies' datatables/travel/travel.iff). A pair with none has no route.
    std::map<std::pair<std::string, std::string>, int64_t> fares;
    int64_t fare(const std::string& from, const std::string& to) const;  // 0: no route
    const PlanetConfig* find(const std::string& name) const;              // by name, ignoring case
    const InstanceConfig* instance(const std::string& id) const;          // by id, ignoring case
};

// Reads game/hubs/galaxy.ini: [planet] Name, Bake (relative to the file), Hub
// (likewise), the home planet first; [fare] From, To, Credits; [instance]
// Id, Name, Bake, Hub, Minutes (60), MaxPlayers (8), Arrival = x z height and
// Exit = <planet> x z (Galaxies coordinates). Throws std::runtime_error if it
// can't be read, names no planet, or an instance's exit isn't on one.
GalaxyConfig load_galaxy(const std::filesystem::path& path);
// Every planet's towns and every instance's (load_hub_town_areas: as their
// servers' set_towns has them) by its bake's stem (PlanetConfig::stem: what
// net::Transfer::planet names), for a client (ClientConfig::town_areas).
// Throws std::runtime_error if a file can't be read.
std::map<std::string, std::vector<GroundCircle>> load_galaxy_town_areas(const std::filesystem::path& path);

// The planets other than the home one, each on a world server of its own
// with its hub, in this process (as a hub's battles are), and the starports
// between them all. A starport sells passage to the other planets'
// starports ("travel_offworld" services: Detail "<planet>|<fare>"); the
// galaxy has the destination expect the player there and transfers them
// (net::Transfer::planet). A character saved on another planet who joins one
// is sent on to theirs.
//
// Instances are started as players go in (GameServer::on_enter_instance),
// one a trip: the player and those of their group by them who say yes
// (trip offers, GroupSync::trip), up to its MaxPlayers. Its time running
// out sends them all to its exit; so does its exit panel, one at a time.
// Empty, it's closed.
class Galaxy {
public:
    // `home`: the process's own server (on `home_port`), the first planet's,
    // whose hub has already given it its services. `base`: the settings each
    // other planet's server starts from (catalog, loadout, professions...).
    // Throws std::runtime_error if a planet's world or hub can't be loaded.
    Galaxy(GameServer& home, uint16_t home_port, GalaxyConfig config, const ServerConfig& base, CharacterStore* store,
           HubNetwork& network, std::function<void(const std::string&)> log = {});
    ~Galaxy();
    Galaxy(const Galaxy&) = delete;
    Galaxy& operator=(const Galaxy&) = delete;

    // Runs the other planets (their servers, then their hubs). The home
    // planet's server and hub are its owner's to run.
    void update(double now);

    size_t planet_count() const { return planets_.size(); }
    // A planet's server and port, by name (ignoring case); null/0 if none.
    GameServer* server(const std::string& planet) const;
    uint16_t port(const std::string& planet) const;
    const Hub* hub(const std::string& planet) const;

    // Instances running, and the first of `id`'s server (null if none).
    size_t instance_count() const { return instances_.size(); }
    // Every running instance's server (for the public status).
    std::vector<const GameServer*> instance_servers() const {
        std::vector<const GameServer*> out;
        for (const auto& instance : instances_) {
            if (instance && instance->server) out.push_back(instance->server.get());
        }
        return out;
    }
    GameServer* instance_server(const std::string& id) const;
    // Who holds each planet (docs/PLANET_CONTROL.md), in galaxy.ini's
    // order: every planet's server's planet_hold. Each server (planets' and
    // instances') reads it through its galaxy_control.
    std::vector<PlanetHold> control() const;
    // Seconds each instance gives its players to say yes to a trip, and how
    // far from the one going they may be to be asked.
    static constexpr double trip_offer_seconds = 60;
    static constexpr double trip_offer_reach = 30;
    // How long an empty instance stays open (players on their way in).
    static constexpr double empty_close_seconds = 30;

private:
    struct Planet {
        PlanetConfig config;
        std::shared_ptr<const World> world;
        std::unique_ptr<net::Link> link;
        std::unique_ptr<GameServer> owned;
        std::unique_ptr<Hub> hub;
        GameServer* server = nullptr;  // owned, or the home one
        uint16_t port = 0;
    };
    struct Instance {
        const InstanceConfig* config = nullptr;
        uint32_t trip = 0;  // its id in trip offers
        std::shared_ptr<const World> world;
        std::unique_ptr<net::Link> link;
        std::unique_ptr<GameServer> server;
        std::unique_ptr<Hub> hub;
        uint16_t port = 0;
        Vec3 arrival;
        std::set<std::string> boarded;  // who's been sent in
        double started = -1, ends = 0, occupied = 0;
        double notice = 0;  // seconds left at the next "time left" notice (0: no more)
        bool over = false;  // time's up: everyone's sent out
    };
    Planet* find(const std::string& name) const;
    bool enter(GameServer& from, uint32_t entity, const std::string& id);
    Instance* start(const InstanceConfig& config);
    bool board(Instance& instance, GameServer& from, uint32_t entity);
    void leave(Instance& instance, uint32_t entity);
    void answer_trip(GameServer& from, uint32_t entity, uint32_t trip, bool accepted);
    void update_instance(Instance& instance, double now);
    void travel(Planet& from, uint32_t entity, const std::string& destination);
    // A rescue beacon's trip (admin report 275): from a planet's server or an
    // instance's to `starport` on `planet`; false if there's no such place.
    bool beacon_travel(GameServer& from, uint32_t entity, const std::string& planet, const std::string& starport);
    bool redirect(Planet& from, uint32_t entity, const std::string& location);
    void say(const std::string& text) const;

    GalaxyConfig config_;
    std::vector<std::unique_ptr<Planet>> planets_;  // the home one first
    std::function<void(const std::string&)> log_;
    // What instances start from: the base settings, the store, the network,
    // and their worlds (each loaded once, kept).
    ServerConfig base_;
    CharacterStore* store_ = nullptr;
    HubNetwork& network_;
    std::map<std::string, std::shared_ptr<const World>> instance_worlds_;
    std::vector<std::unique_ptr<Instance>> instances_;
    uint32_t next_trip_ = 1;
};

} // namespace swbfo::core
