#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "swbfo/core/bot.h"
#include "swbfo/core/bot_roster.h"
#include "swbfo/core/crafting.h"
#include "swbfo/core/loot.h"
#include "swbfo/core/nav.h"
#include "swbfo/core/conquest.h"
#include "swbfo/core/city_ships.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/server.h"
#include "swbfo/core/telemetry.h"
#include "swbfo/core/wildlife.h"

namespace swbfo::core {

class World;

// A battlefield a hub's battles can be fought on.
struct HubBattlefield {
    std::string id;                  // its battle id (battlefield_id): clients load the same file, in the same mode
    Battlefield field;               // set up for its own mode (conquest or space assault); a battle's for its mode
    std::array<int, 2> teams{0, 1};  // the battlefield's team indices matching `sides`
    std::array<int, 2> sides{0, 1};  // indices into HubConfig::sides for this battlefield's two sides
    std::filesystem::path path;      // its file, for loading it in its other modes (Stage 11)
};

// A hub person's pose (net::EntityState::pose) lying dead (Pose = dead: a
// quest's body, Galaxies' npc_death_pose_1). Past a creature's attack and
// special poses (2, 4 to 6) and a surrendered NPC's (3).
inline constexpr uint8_t hub_pose_dead = 7;

// One of a hub's people (an [npc]): standing, sitting or lying dead
// somewhere, or walking a route back and forth.
struct HubPerson {
    std::string name;
    int look = 0;              // index into HubConfig::looks
    Vec3 position;             // game space
    double yaw = 0;            // game yaw (Godot's rotation.y: 0 faces -Z)
    uint8_t pose = 0;          // 0 standing, 1 sitting, hub_pose_dead lying dead
    std::vector<Vec3> route;   // if walking: the points walked to in turn, game space
    double radius = 0;         // its body's, meters (a creature's); 0 for a person's
};

// A hub's crowd (its [crowd]): people who wander its streets, walking from
// one place to another in an area and lingering there.
struct HubCrowd {
    int count = 0;
    std::vector<int> looks;  // indices into HubConfig::looks, taken in turn
    Vec3 center;             // game space
    double radius = 0;       // meters
};

struct HubRangeTarget {
    std::string name = "Target";
    Vec3 position;
    Vec3 patrol_end;
    double speed = 0;
    double health = 400;
    double mitigation = 0;
    double respawn = 2.5;
};

// One of a planet's towns (Stage 13). The hub file is its first (Name,
// Spawn, CloningFacility in [hub]); each `Town = <file>` names another, whose
// [town] section gives its Name, Center x z, Radius in meters and
// CloningFacility x z (repeatable), and whose other sections (people, crowd,
// terminals, services) are the hub's like the hub file's own.
struct HubTown {
    std::string id;             // its file's stem ("anchorhead"): its reputation's (town_reputation_key)
    std::string name;
    Vec3 center;                // game space
    double radius = 400;        // meters
    std::vector<Vec3> cloning;  // its cloning facilities, game space
    // Its city battle's posts, if its file places them (BattlePost = x z
    // <name>, Galaxies x z; docs/CITY_BATTLES.md): else plan_city_posts'.
    std::vector<CommandPost> battle_posts;
    // Its staging points, if its file places them (BattleStaging = x z, at
    // least one a side): else plan_city_posts' (docs/CITY_BATTLES.md).
    std::vector<Vec3> battle_staging;
    // Its starport's landing pads, if its file places them (LandingPad = x z
    // yaw large|small, Galaxies x z and yaw; docs/CITY_BATTLES.md, Part 3):
    // a starport within its radius gets these instead of plan_starport_pads'.
    struct LandingPad {
        Vec3 position;     // game space; its height, the ground's there
        double yaw = 0;    // game space: the way a ship on it faces
        bool large = false;
    };
    std::vector<LandingPad> landing_pads;
    // Its shuttleport, for a town without a travel terminal (every town
    // holds city battles, so each is on the shuttle network:
    // docs/CITY_BATTLES.md): Shuttleport = x z [quarter turns] places it
    // (Galaxies x z), else Hub::town_structure_spot finds open ground nearest
    // its center; ShuttleportType = a structure (default by the planet:
    // town_shuttleport_type).
    struct Shuttleport {
        Vec3 position;  // game space
        int quarter = 0;
    };
    std::optional<Shuttleport> shuttleport;
    std::string shuttleport_type;
};
// The civic shuttleport a town of `planet` (a terrain bake's name) gets:
// Tatooine's look on Tatooine, Lok and Dathomir; Naboo's on Naboo, Rori,
// Endor and Yavin 4; Corellia's elsewhere.
std::string town_shuttleport_type(const std::string& planet);

struct HubConfig {
    std::string name = "Hub";
    std::vector<HubTown> towns;  // the hub's own town first
    std::vector<MapZone> zones;  // T9: [zone]s (the Quarantine Zone)
    std::vector<MapGate> gates;  // docs/DUNGEONS.md: [gate]s (the Death Watch Bunker's doors)
    // City battles (docs/CITY_BATTLES.md): one starts in a town at random
    // every this many seconds of the wall clock (CityBattleInterval; 1800:
    // at :00 and :30), on a planet with players and none going. 0: none.
    double city_battle_interval = 0;
    // Seconds from a city battle's announcement to its going live
    // (CityBattleSetup::warning; a test's shorter).
    double city_battle_warning = 60;
    // An instance's hub (Instance = yes, docs/DUNGEONS.md, E1: the Corvette's
    // ship): no war terminal needed.
    bool instance = false;
    // Its planet's terrain bake's name (e.g. "naboo"): players coming back
    // from a battle are sent to this planet's world (Stage 13). Empty: the home one.
    std::string planet;
    // SpaceStanding = <group> <win> <loss>: standing each space battle fought
    // to its end from here earns (Tatooine's: Jabba's, the Legacy's pilot
    // route to Tracking the Head). Empty group: none.
    std::string space_standing_group;
    int64_t space_standing_win = 0, space_standing_loss = 0;
    std::optional<Vec3> spawn;
    std::optional<Vec3> cloning_facility;
    std::vector<net::Recruiter> recruiters;
    std::vector<net::Quartermaster> quartermasters;
    std::vector<net::Vendor> vendors;
    std::vector<HubRangeTarget> range_targets;
    // The sides players queue for (2 factions, or 4 covering both GCW and Clone Wars).
    std::vector<std::string> sides;
    std::vector<HubBattlefield> battlefields;  // each battle is on one, at random
    int team_size = 8;           // soldiers per team; bots fill the places players don't (a battlefield's TeamSize: theirs)
    BotSkill bot_skill;          // theirs (the players' difficulty setting, when they host)
    double queue_time = 10;      // seconds from the first player queueing to the battle starting
    double return_delay = 5;     // seconds after a battle's results before it closes
    double carry_wait = 20;      // seconds its players wait for the next battle before going back
    // Its people: how they look (Galaxies object templates), the set pieces
    // and the crowd.
    std::vector<std::string> looks;
    std::vector<HubPerson> people;
    HubCrowd crowd;                // the first [crowd]
    std::vector<HubCrowd> crowds;  // every [crowd] (a town's each), the first included
    std::optional<WorldSpawns> spawns;
    // What fitting them to the hub's own (untagged) quests grew
    // (QuestBook::fit_spawns: "camp <name> at x z: 3 -> 5"), for swbfo_hub_audit.
    std::vector<std::string> spawns_grown;
    // What make_minibosses made of its named foes and their escorts (admin
    // report 387: "<name> (<id>): a miniboss, health 900 -> 1600"), for swbfo_hub_audit.
    std::vector<std::string> minibosses;
    LootTableSet loot_tables;
    // Its quests (Quests = a file of them) and mission terminals
    // ([mission_terminal]: Name, Position x z, Radius).
    QuestBook quests;
    std::vector<net::MissionTerminal> mission_terminals;
    CraftingBook crafting;
    std::vector<net::Workbench> workbenches;
    // Galaxies' emotes (Socials = the export's file; by default
    // ../imported_assets/chat/socials.tsv from the hub file): the server's.
    std::shared_ptr<const Socials> socials;
    // Player structures' types (Structures = game/structures/structures.ini,
    // StructureExport = its export; by default ../structures/structures.ini
    // and ../imported_assets/structures from the hub file): none if the file
    // isn't there.
    std::shared_ptr<const StructureBook> structures;
    // Player cities' rules (Cities = game/structures/cities.ini; by default
    // ../structures/cities.ini from the hub file): CityRules' defaults if
    // there's no file.
    std::shared_ptr<const CityRules> cities;
    // Where each of its placed things is written (docs/HUB_EDITOR.md): its
    // people, vendors and services, mission terminals, workbenches,
    // quartermasters and recruiters (the hub file's or a Town file's), its
    // lairs and camps (a Spawns file's), by kind and index.
    std::vector<HubSource> sources;
};

// Reads a hub file (see game/hubs/): its war terminals (Galaxies x z), the
// sides, the battlefield files it launches battles on (Battlefield =,
// repeated), relative to it, and its people ([npc]: Template, Position x z,
// Yaw in Galaxies degrees, Pose stand or sit, Route "x z; x z; ...", Radius
// in meters (a creature's body: its template's collisionRadius); [crowd]:
// Count, Template repeated, Area x z radius). Throws std::runtime_error if it, or a
// battlefield, can't be read, or a battlefield has no team for a side.
HubConfig load_hub(const std::filesystem::path& path);
// A hub file's towns as load_hub has them (HubTown's center and radius:
// GameServer::TownArea), and nothing else of it: for a client, which loads no
// hub, to know where vehicles aren't solid (vehicles_block_at). Throws
// std::runtime_error if it can't be read.
std::vector<GroundCircle> load_hub_town_areas(const std::filesystem::path& path);

// Which of a battlefield's teams is each side (by name, ignoring case).
// Throws std::runtime_error if one isn't there.
std::array<int, 2> teams_for_sides(const Battlefield& field, const std::array<std::string, 2>& sides);

// One of a battle's stock bots, drafted from the roster.
struct DraftedBot {
    ClientConfig config;                     // `base`, named and on its team
    const BotProfileEntry* entry = nullptr;  // null: its side has no roster (a plain "Bot n")
    PlayerProfile profile;                   // its species and look (with an entry)
    BotLoadouts loadouts;                    // built from its plans (with an entry)
};

// The stock bots that fill a battle's `count` empty places, as a hub drafts
// them (the balance simulator too, so its battles have the same bots): each
// to the side with fewer (`assigned`: soldiers there already), from its
// side's roster at random, one by one (draft_order), skipping names taken (players
// there, or bots drafted before), its loadouts built with `catalog`.
std::vector<DraftedBot> draft_battle_bots(const std::vector<BotProfileEntry>& roster, const Battlefield& field,
                                          int count, std::array<int, 2> assigned, const ClientConfig& base,
                                          const ItemCatalog* catalog, std::mt19937_64& random,
                                          const std::function<bool(const std::string&)>& name_taken);

// A battle's rewards as they're earned (bug report 76): what a player has
// been paid so far, and what's due since. The kills' and captures' share
// (compute_left_battle_reward) and the experience their actions earned go as
// they come; the outcome's share at the end. Paid in parts, it sums to what
// one payment at the end would have been.
struct BattlePaid {
    uint16_t kills = 0, captures = 0, vehicle_kills = 0;
    std::map<std::string, int64_t> profession_xp;  // the match's earned (PlayerResult's), paid for
    BattleReward total;                            // given so far (Inspirations in)
    int64_t profession_total = 0;                  // what reached their professions
    bool ended = false;                            // the outcome's share paid (once)
};
struct BattlePay {
    BattleReward reward;                     // units (the reward's, Inspirations in), FP, credits
    std::map<std::string, int64_t> earned;   // profession XP: their actions' in the match
    double routed_units = 0;                 // the reward's experience in u, for their loadout's professions
    // At the end, for one who took part: units toward their loadout's
    // companion's Mk (docs/COMPANIONS.md: 1 a minute alive, at most 20).
    uint64_t companion = 0;
    double companion_units = 0;
    bool empty() const {
        return reward.xp <= 0 && reward.faction_points <= 0 && reward.credits <= 0 && earned.empty() &&
               routed_units <= 0;
    }
};
// What `player`'s figures earn since `paid`, which is moved on to them (and its
// totals by the pay's reward). `outcome`: at the battle's end, whether they
// won and whether it was a draw, for its share too.
BattlePay battle_pay_due(const PlayerResult& player, BattlePaid& paid, std::optional<std::pair<bool, bool>> outcome);

// Where a town's walker couldn't get on (bug report 151: a Twi'lek in
// Anchorhead climbing at a step her route said she could take, again and
// again, each new goal's route leading back over it). Kept so its next
// routes go some other way, with how many times in a row it got nowhere:
// at give_up_after it gives up, standing a while (and put somewhere new
// once no one's near) rather than trying the same way for ever.
struct WalkerBlocks {
    static constexpr size_t kept = 4;        // spots remembered, the newest
    static constexpr double ahead = 1.0;     // m on from where it stuck, the way it was going
    static constexpr double reach = 0.7;     // m: a route passing nearer a spot goes the same way
    static constexpr int give_up_after = 3;  // times in a row
    std::vector<Vec3> spots;                 // oldest first
    int in_a_row = 0;

    // It stood at `at` getting no nearer `toward`: the spot just past it is
    // remembered (the oldest forgotten past `kept`). Whether it gives up now.
    bool stuck(Vec3 at, Vec3 toward);
    // Every route it could take from where it is goes past a spot: as
    // getting nowhere again. Whether it gives up now.
    bool boxed_in() { return ++in_a_row >= give_up_after; }
    // It got where it was going: it's not stuck (the spots are kept).
    void got_there() { in_a_row = 0; }
    bool gave_up() const { return in_a_row >= give_up_after; }
    // Whether walking `path`'s corners in turn from `from` keeps more than
    // `reach` (across the ground) from every spot.
    bool avoids(Vec3 from, const std::vector<Vec3>& path) const;
};

// How a hub opens sockets for the battle servers it launches and their
// bots: UDP on this machine, or in-memory links in tests.
class HubNetwork {
public:
    virtual ~HubNetwork() = default;
    // A server socket on a free port; sets `port`.
    virtual std::unique_ptr<net::Link> open_server(uint16_t& port) = 0;
    virtual std::unique_ptr<net::Link> open_client() = 0;
    // How a client on this machine reaches a local port.
    virtual net::Endpoint local(uint16_t port) const = 0;
    // Whether its links stand alone (each its own socket), so they can be
    // used from another thread: a battle's bots then think on their own,
    // not in the loop every planet's ticks share.
    virtual bool independent_links() const { return false; }
};

class UdpHubNetwork : public HubNetwork {
public:
    // Servers (planets, battles) on any port the system gives.
    UdpHubNetwork() = default;
    // Servers on the first free port of [first, last], so a firewall can open
    // exactly that range (swbfo_server --ports). Throws std::runtime_error when
    // every port in it is taken.
    UdpHubNetwork(uint16_t first, uint16_t last) : first_(first), last_(last) {}
    std::unique_ptr<net::Link> open_server(uint16_t& port) override;
    std::unique_ptr<net::Link> open_client() override;
    net::Endpoint local(uint16_t port) const override;
    bool independent_links() const override { return true; }

private:
    uint16_t first_ = 0;
    uint16_t last_ = 0;
};

// A hub: an open-world server (Mos Eisley) whose war terminals queue players
// for battles. When the first player queues, the hub picks the next battle's
// battlefield (at random, not the last one again) and loads its world in the
// background. Once that player has waited `queue_time` and the world is
// loaded, it launches a battle server (a single-match GameServer, in this
// process for now) with bots filling the teams, and transfers the queued
// players to it with tickets; later players join it while it's on. When the
// match's results have shown, everyone is transferred back and greeted with
// how it went.
class Hub {
public:
    // `server` is the hub's own game server and `port` where clients reach
    // it. Both must outlive the hub.
    Hub(GameServer& server, uint16_t port, const World& world, HubConfig config, HubNetwork& network);
    ~Hub();
    Hub(const Hub&) = delete;
    Hub& operator=(const Hub&) = delete;

    // Runs the queue and the battles, and walks the hub's people. Call after
    // server.update(now).
    void update(double now);
    // Its people (made on the first update).
    size_t people_count() const { return walkers_.size() + standing_; }
    size_t battle_count() const { return battles_.size(); }
    // For the public status (server/public_status.h): the servers of its
    // battles running now, and how many players wait in its queues.
    std::vector<const GameServer*> battle_servers() const {
        std::vector<const GameServer*> out;
        for (const auto& battle : battles_) {
            if (battle && battle->server) out.push_back(battle->server.get());
        }
        return out;
    }
    size_t queued_count() const {
        size_t count = 0;
        for (const auto& [key, queued] : queues_) count += queued.size();
        return count;
    }
    // Whether a next battle is still being set up in the background (its
    // world and its bots' ways, Next::Loaded). A test on a clock of its own
    // waits for it, so how long that takes doesn't move its battles.
    bool loading() const;
    // Its wildlife and bandits (null: none, or not yet made).
    const WorldPopulation* population() const { return population_.get(); }
    // Its boss fights (docs/DUNGEONS.md, E2: its spawns' [encounter]s), made with its population.
    const std::vector<std::unique_ptr<Encounter>>& encounters() const { return encounters_; }
    // The bots' skill in battles from now on, and in those being fought.
    void set_bot_skill(BotSkill skill);
    // The last battle's result, if one has ended.
    const std::optional<MatchResult>& last_result() const { return last_result_; }
    // The last battles' telemetry, oldest first (also recorded in the
    // server's store, if it has one).
    const std::vector<MatchTelemetry>& telemetry() const { return telemetry_; }
    // The city battle's ground being worked out ahead of its bots, from its
    // warning on (null: no battle).
    const NavWarmup* city_warmup() const { return city_run_ ? city_run_->warmup.get() : nullptr; }
    // A city battle's bots let go and still being taken down, apart from
    // its loop (let_city_bots_go).
    size_t city_bots_leaving() const { return city_bots_ending_.size(); }

    std::function<void(const std::string&)> log;
    // Loads the world a battle on a battlefield is fought in, on another
    // thread; null for the hub's own. By default: the battlefield's terrain
    // bake and the map collision next to it (load_world), or the hub's own
    // world when it names none.
    std::function<std::shared_ptr<const World>(const Battlefield&)> load_battle_world;

private:
    struct Queued {
        uint32_t entity = 0;
        std::string name;
        int team = 0;
        double since = 0;
        std::string pick;  // an admin's pick of battlefield (its id): no other battle of the queue takes them
        GameServer::Credentials credentials;  // as the hub's server checked them: their tickets carry it
    };
    // A player's ticket into a battle: who it admits, on which team, and who
    // they are (their account and an admin's rights, as the hub checked them).
    // It admits once: after they've left, or the battle has ended, it lets
    // nobody back in (a client keeping it can't fight there as one character
    // while their account plays another in the world). Kept, used, for what
    // the battle's end and their leaving need to know of them.
    struct Ticket {
        std::string name;
        int team = 0;
        GameServer::Credentials credentials;
        bool used = false;
    };
    // A queue (Stage 11): the two sides it's between (an era: Galactic
    // Civil War or Clone Wars), ground or space battles, and the game mode
    // wanted (net::QueueRequest::any_mode: any the battlefield offers).
    struct QueueKey {
        std::pair<int, int> sides{0, 1};
        bool space = false;
        uint8_t mode = 0;
        auto operator<=>(const QueueKey&) const = default;
    };
    struct Battle {
        std::shared_ptr<const World> world;  // null: the hub's; outlives the server and bots below
        HubBattlefield field;
        int id = 0;
        uint16_t port = 0;
        std::unique_ptr<net::Link> link;
        std::unique_ptr<GameServer> server;
        std::unique_ptr<BotPlayers> bots;
        std::map<uint64_t, Ticket> tickets;
        std::map<std::string, PlayerProfile> profiles;            // player name -> species & appearance
        std::map<std::string, std::vector<Loadout>> player_loadouts;
        std::map<std::string, std::vector<std::string>> player_worn;
        std::map<std::string, std::vector<ShipSpec>> player_ships;  // docs/SHIPS.md
        // Bug report 76: what its players' characters have as they come (shown
        // in it from the start), and what they've been paid (the hub's thread's).
        std::map<std::string, PlayerProgress> progress;
        std::map<std::string, BattlePaid> paid;
        uint64_t bot_ticket = 0;
        std::array<int, 2> soldiers{};  // sent or admitted per team
        std::array<int, 2> players{};   // players (not bots) sent per team
        int team_size = 8;              // the hub's, or the battlefield's (TeamSize)
        QueueKey key;                   // the queue it was launched for: later players of it join
        double started = 0;             // when it was launched (telemetry)
        double over_since = -1;
        double last_player = 0;  // when a player was last connected
        // Its players at the end, on to the next battle of its queue (chosen
        // and loading from its results on): `entity` is theirs in this battle.
        bool next_asked = false;
        std::vector<Queued> carry;
        // What its passes cost, for a line in the log every 10 s.
        double server_seconds = 0;
        double worst_pass = 0;
        int passes = 0;
        uint32_t perf_tick = 0;
        double perf_since = 0;
        // The bots on a thread of their own (HubNetwork::independent_links):
        // their routes take up to seconds to work out, which in the hub's
        // loop held up every planet's ticks (players pulled back).
        std::thread bots_thread;
        std::atomic<bool> bots_stop{false};
        std::mutex bots_mutex;  // `bots` and bots_error, between that thread and the hub's
        std::string bots_error;
        void stop_bots() {
            bots_stop = true;
            if (bots_thread.joinable()) {
                bots_thread.join();
            }
        }
        // Its server on a thread of its own too (independent links): in the
        // hub's loop, every planet's slow pass (a town streaming in, another
        // battle's start) stopped its ticks, and its own ticks (a full
        // battle's, milliseconds each) held the planets up. `server_mutex`
        // is held by whoever uses `server`, or what its callbacks read here
        // (tickets, profiles, the loadouts, soldiers): that thread for a
        // pass, the hub's as it looks in. What a callback has for the hub
        // itself (a reward, a line for the log) waits in `later` for the
        // hub's thread.
        bool apart = false;
        std::thread server_thread;
        std::atomic<bool> server_stop{false};
        mutable std::recursive_mutex server_mutex;
        std::vector<std::function<void()>> later;
        std::string server_error;
        bool failed = false;   // its server stopped (server_error): closed
        double looked_at = 0;  // when the hub's loop last looked in
        void stop_server() {
            server_stop = true;
            if (server_thread.joinable()) {
                server_thread.join();
            }
        }
        ~Battle() {
            stop_bots();
            stop_server();
        }
    };
    // The next battle's battlefield, and its world loading.
    struct Next {
        size_t battlefield = 0;  // index into config_.battlefields
        HubBattlefield chosen;   // it, named for the queue's mode (`loaded` sets it up)
        // Set up for the mode, and its world: in the background (seconds).
        struct Loaded {
            Battlefield field;
            std::shared_ptr<const World> world;
            BotNavigation navigation;  // its bots' ways (prepare_bot_navigation), not on the hub's loop
        };
        std::shared_future<Loaded> loaded;
    };

    void queue(uint32_t entity, int team, uint8_t mode, uint8_t terminal, const std::string& battlefield = {});
    // Someone who walks: the crowd wandering, or a set piece's route.
    struct Walker {
        uint32_t entity = 0;
        std::vector<Vec3> route;      // a set piece's points; empty for the crowd
        size_t crowd = 0;             // which crowd it wanders with (HubConfig::crowds)
        size_t route_index = 0;
        std::vector<Vec3> path;       // corners to the current goal
        size_t next = 0;
        double pause_until = 0;
        Vec3 checked;                 // where it was when progress was last checked
        double checked_at = 0;
        size_t checked_next = 0;      // the corner it was making for then
        WalkerBlocks blocks;          // where it couldn't get on
    };
    void add_people();
    void walk_people();
    // The placement editor (docs/HUB_EDITOR.md, core/src/hub_editor.cpp):
    // a HubEditRequest answered (its server checked who may), and the
    // placed things near a point (nearest first).
    net::HubEditReply edit_places(const GameServer::HubEditCaller& caller, const net::HubEditRequest& request);
    std::vector<net::HubEditEntry> places_near(Vec3 at) const;
    std::filesystem::path edit_root_;  // the checkout the hub files are in (empty: no editing)
    std::optional<Vec3> wander_point(size_t crowd);
    std::optional<Vec3> ground_point(size_t crowd);
    static bool offers(const HubBattlefield& bf, const QueueKey& key);
    void record_telemetry(const Battle& battle, const MatchResult& result);
    void choose_next(const QueueKey& key);
    bool next_ready(const QueueKey& key);
    void start_battle(const QueueKey& key);
    // `from`: a battle that's over, its player going on to the next.
    void send(Battle& battle, const Queued& player, Battle* from = nullptr);
    void carry_on(double now);
    bool awaited(const QueueKey& key) const;  // a battle's players are waiting for its next
    bool has_room(const Battle& battle, int side) const;
    bool players_connected(const Battle& battle) const;
    std::pair<int, int> queue_pair_for_side(int side) const;
    void say(const std::string& text) const;

    GameServer& server_;
    uint16_t port_;
    const World& world_;
    HubConfig config_;
    HubNetwork& network_;
    std::map<QueueKey, std::vector<Queued>> queues_;
    std::vector<std::unique_ptr<Battle>> battles_;
    std::map<QueueKey, Next> next_;  // after config_: its loading refers to a battlefield there
    // Loadings no queue waits for any more, kept until they finish: the last
    // copy of a std::async future waits for it when it goes.
    std::vector<std::shared_future<Next::Loaded>> abandoned_;
    std::string last_battlefield_;
    // Admins' picks of where a queue's next battle is fought: battlefield
    // id, and the admin's entity (their leaving the queue drops it).
    std::map<QueueKey, std::pair<std::string, uint32_t>> picks_;
    std::map<std::string, std::weak_ptr<const World>> worlds_;  // world_key -> loaded world
    // A battle's world in worlds_: its battlefield file's id, and "@orbital"
    // for Orbital Assault's (its capital ships' collision on top).
    static std::string world_key(const std::string& file_id, GameMode mode) {
        return mode == GameMode::orbital_assault ? file_id + "@orbital" : file_id;
    }
    std::unique_ptr<NavGrid> streets_;  // where the hub's people walk
    // Each crowd's somewhere on its ground that wander_point searches toward.
    std::vector<std::optional<Vec3>> crowd_streets_;
    std::unique_ptr<WorldPopulation> population_;
    std::vector<std::unique_ptr<Encounter>> encounters_;
    std::vector<Walker> walkers_;
    size_t walker_turn_ = 0;  // the walker walk_people starts with: the first left wanting a route
    size_t standing_ = 0;
    // City battles (docs/CITY_BATTLES.md): every person the hub put out (set
    // pieces and crowd), the battle going on (its town, and the people it
    // hid), the schedule's last slot (wall clock / interval; -1: not yet
    // looked) and the last battle's town.
    std::vector<uint32_t> people_entities_;
    // A city battle's bots (C4): eight a side from the roster, playing only
    // while players are near (on a thread of their own where links stand
    // alone, as a battle's do). Stopped, they leave the server.
    struct CityBots {
        std::unique_ptr<BotPlayers> players;
        std::mutex mutex;
        std::atomic<bool> stop{false};
        std::thread thread;
        std::string error;  // why its thread stopped, if it failed
        ~CityBots();
    };
    struct CityRun {
        size_t town = 0;
        std::set<uint32_t> hidden;
        double looked = -1e9;
        std::shared_ptr<NavGrid> ground;  // its area's (posts reached)
        std::unique_ptr<CityBots> bots;
        double players_near_at = -1e9;  // now_ a player was last near it
        // Its bots' ground worked out ahead, from its warning on (on threads
        // of its own; their grids share it, bots started again too), and
        // whether that's been told to the log.
        std::unique_ptr<NavWarmup> warmup;
        bool warmup_told = false;
        // A player city's battle (docs/CITY_BATTLES.md Part 7): its id and
        // name (0: a town's, `town`).
        uint64_t city = 0;
        std::string city_name;
    };
    // The bots' looks and loadouts, given each as it joins (server_.on_join).
    std::map<std::string, std::pair<PlayerProfile, BotLoadouts>> city_bot_profiles_;
    std::optional<CityRun> city_run_;
    // Warmups of battles over before they were done (NavWarmup::stop), let
    // go once they are: waiting would hold up the hub's loop for a route.
    std::vector<std::unique_ptr<NavWarmup>> city_warmups_ending_;
    // Bots let go (let_city_bots_go), taken down on threads of their own:
    // forgotten once they're done (any still going waited for as the hub goes).
    std::vector<std::future<void>> city_bots_ending_;
    // The next one's posts being worked out on a thread of their own (its
    // town, its area's grid, the plan, and what calls it off).
    struct CityPlanning {
        size_t town = 0;
        std::shared_ptr<NavGrid> ground;
        std::shared_ptr<std::atomic<bool>> cancel;
        std::future<CityBattlePlan> plan;
        CityPlanning() = default;
        CityPlanning(const CityPlanning&) = delete;
        CityPlanning& operator=(const CityPlanning&) = delete;
        ~CityPlanning();
    };
    std::optional<CityPlanning> city_planning_;
    size_t last_city_town_ = SIZE_MAX;
    int64_t city_slot_ = -1;
    // The next slot's town (bug report 24), picked as the last slot passes
    // and shown on the map; SIZE_MAX: none yet.
    size_t next_city_town_ = SIZE_MAX;
    void plan_next_city_battle();
    void update_city_battle();
    // Sets one up in the town named (its name or id, any case; empty: at
    // random), starting once its posts are worked out; what happened, for an admin.
    std::string start_city_battle(const std::string& town);
    void begin_city_battle();
    // Player city battles (docs/CITY_BATTLES.md Part 7), every
    // CityBattleInterval seconds half way between the towns' (:15 and :45):
    // the slot, and the city last fought for.
    int64_t player_city_slot_ = -1;
    uint64_t last_player_city_ = 0;
    // The next slot's city, picked ahead for the map (0: none can be fought
    // for), and when that was last looked at again (a city gaining its
    // first post, or losing it, between slots).
    uint64_t next_player_city_ = 0;
    double player_city_looked_ = -1e9;
    void plan_next_player_city_battle();
    // The map's next battle: the town's at the next :00/:30 or the player
    // city's at the next :15/:45, whichever comes first.
    void tell_next_city_battle();
    // Starts one now for the player city named (any case, or the start of
    // its name; empty: at random among those with command posts and a rival
    // faction city of another side on the planet, not the last one again);
    // what happened, for an admin.
    std::string start_player_city_battle(const std::string& city);
    void hide_city_people();
    void restore_city_people();
    void update_city_bots();
    void start_city_bots();
    // Its bots go: why, for the log.
    void stop_city_bots(std::string_view why);
    // Taking bots down (their thread, their route planner's threads, which
    // finish the route each is working out first, their grids and clients)
    // took 8.3 s at the end of a battle on the live server (bug report 332),
    // every planet's ticks held up: on a thread of their own, when theirs
    // stand alone; else (links in the hub's loop: tests) here.
    void let_city_bots_go(std::unique_ptr<CityBots> bots);
    bool people_added_ = false;
    uint32_t steered_tick_ = UINT32_MAX;  // the server tick people were last steered on
    std::map<std::string, std::string> notices_;  // player -> how their battle went, for when they're back
    // Player -> the battles they fought to the end while away (space, won),
    // for their quests when they're back.
    std::map<std::string, std::vector<std::pair<bool, bool>>> quest_battles_;
    std::optional<MatchResult> last_result_;
    std::vector<MatchTelemetry> telemetry_;  // the last battles' (Stage 11), oldest first
    std::vector<BotProfileEntry> bot_roster_;
    std::mt19937_64 random_{std::random_device{}()};
    uint64_t loot_rng_ = 0x4C4F4F5448554231ull;
    int next_battle_ = 1;
    double now_ = 0;
};

} // namespace swbfo::core
