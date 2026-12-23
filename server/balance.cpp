// Faction balance simulator: whole battles between stock bots, as fast as the
// machine can play them, with the results in a database of its own (never the
// game server's: its match telemetry is real battles', this is experiments').
//
//   swbfo_balance run --out <file> [--hub hubs/mos_eisley.ini] [--catalog items/swg_catalog.ini]
//                 [--bf2-items imported_assets/items] [--matches <n>] [--ground | --space]
//                 [--modes conquest,ctf,1flag,deathmatch] [--only <text>]... [--threads <n>]
//                 [--seed <n>] [--team-size <n>] [--max-minutes <n>] [--max-wall-minutes <n>]
//                 [--label <text>] [--flag-trace] [--space-trace] [--orbital-trace] [--loadout-trace]
//                 [--detail] [--battlefield <file>]... [--companions <share>] [--companion-kinds tactical,<id>,...]
//   swbfo_balance report <file> [--run <id>]... [--min <n>]
//   swbfo_balance companions-report <file> [--run <id>]...
//   swbfo_balance flags [--hub hubs/mos_eisley.ini]
//   swbfo_balance hangars [--hub hubs/mos_eisley.ini]
//   swbfo_balance hunt --out <file> ...   (the open world: balance_hunt.cpp)
//   swbfo_balance hunt-report <file> [--run <id>]...
//
// Run from the game folder, as the server is: its battles are the hub's
// (--hub: every battlefield it queues, in every mode each offers; --only keeps
// those whose battle id contains the text), the bots the hub's own stock
// roster (build_stock_bot_roster), drafted as the hub drafts them
// (draft_battle_bots) with their loadouts built from the item catalog, at
// Hard, on the battlefield's team size (else the hub's). Each battle plays on
// its own server over in-memory links, on a simulated clock (no waiting), so
// --threads battles go at once. --matches is how many of each battlefield and
// mode (default 10), taken in rounds, so a run stopped early (Ctrl+C: the
// battles under way finish first) still covers them evenly. A battle still
// going after --max-minutes of play (default 60) is recorded as timed out
// (with the score then); one that took more than --max-wall-minutes of real
// time (default 30) to play, as slow: a battle the bots struggle to think
// through, which a live hub would feel too. --flag-trace logs, under each flag
// battle, every carry: how far its carrier had to go and how near it came.
// --loadout-trace logs, under each battle and summed up at the end, the
// loadouts its bots spawned with (bug report 65): how many were a rocket
// launcher, after their first spawn, a death, and a death to a vehicle; and
// the kills made on foot, from vehicles and with launchers, and the vehicles
// each side lost.
// --detail records how each battle went (balance_detail_* tables): every
// kill (who, by what, where), posts changing hands, spawns by post, the
// tickets, posts and soldiers alive every 10 s, vehicles' and turrets' use,
// objectives falling, and each bot's points; for one battlefield studied
// closely. --battlefield fights these files instead of the hub's (variants
// of one battlefield), with the hub's roster.
// --companions (docs/COMPANIONS.md, Phase 6): that share of the ground
// battles' bots (0 to 1, drawn apart from the draft, so the same seed
// drafts the same bots) take a companion into every loadout's Companion
// Slot, a kind drawn from --companion-kinds (default "tactical": every kind
// that may go into a battle) at the bot's Mk (balance_companions.h), and
// field it whenever they're alive without it. Each such bot's participant
// row has the kind, the kills that were its own (in its owner's), its
// falls and the seconds it was out; `companions-report` sums them up by
// kind, against the soldiers' own rates in the same battles.
//
// `report` sums up the runs in a file (all of them, or --run's): each era's
// sides on the ground and in space, with a 95% interval on the win rate,
// then by mode and by map (those with at least --min battles, default 5),
// K/D by side, the bots' looks and weapons by side, and whether their gear's
// quality decided anything.
//
// `flags` checks the hub's flag maps before battles are fought on them: that
// every flag can be taken and every capture region reached, by the server's
// own rules (a flag left out of reach, or a region no one stands in, makes
// a mode of draws).

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <format>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <variant>
#include <vector>

#include <sqlite3.h>

#include "swbfo/core/bot.h"
#include "swbfo/core/combat.h"
#include "swbfo/core/bot_roster.h"
#include "swbfo/core/build_info.h"
#include "swbfo/core/conquest.h"
#include "swbfo/core/hub.h"
#include "swbfo/core/items.h"
#include "swbfo/core/nav.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/server.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/telemetry.h"
#include "swbfo/core/world.h"

#include "balance_companions.h"

namespace core = swbfo::core;

namespace {

std::atomic<bool> stop_requested = false;

int usage() {
    std::cerr << "usage: swbfo_balance run --out <file> [--hub hubs/mos_eisley.ini] [--catalog items/swg_catalog.ini]\n"
                 "                     [--bf2-items imported_assets/items] [--matches <n>] [--ground | --space]\n"
                 "                     [--modes conquest,ctf,1flag,deathmatch] [--only <text>]... [--threads <n>]\n"
                 "                     [--seed <n>] [--team-size <n>] [--max-minutes <n>] [--max-wall-minutes <n>]\n"
                 "                     [--label <text>] [--flag-trace] [--space-trace] [--orbital-trace]\n"
                 "                     [--loadout-trace] [--detail] [--battlefield <file>]...\n"
                 "                     [--companions <share>] [--companion-kinds tactical,<id>,...]\n"
                 "       swbfo_balance report <file> [--run <id>]... [--min <n>]\n"
                 "       swbfo_balance companions-report <file> [--run <id>]...\n"
                 "       swbfo_balance flags [--hub hubs/mos_eisley.ini]\n"
                 "       swbfo_balance hangars [--hub hubs/mos_eisley.ini]\n"
                 "       swbfo_balance posts [--hub hubs/mos_eisley.ini] [--only <text>]...\n"
                 "       swbfo_balance hunt --out <file> ...  (the open world: hunt alone for its options)\n"
                 "       swbfo_balance hunt-report <file> [--run <id>]...\n";
    return 2;
}

// --- The database --------------------------------------------------------

class Db {
public:
    explicit Db(const std::string& path) {
        if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) {
            const std::string why = db_ ? sqlite3_errmsg(db_) : "out of memory";
            sqlite3_close(db_);
            throw std::runtime_error(std::format("can't open {}: {}", path, why));
        }
        sqlite3_busy_timeout(db_, 5000);
        // Never the game server's database: its telemetry is real battles'.
        bool server_db = false;
        query("SELECT name FROM sqlite_master WHERE type = 'table' AND name IN "
              "('match_telemetry', 'characters', 'loadouts', 'items')",
              {}, [&](sqlite3_stmt*) { server_db = true; });
        if (server_db) {
            sqlite3_close(db_);
            throw std::runtime_error(std::format(
                "{} is a game server's database: balance data goes in a file of its own", path));
        }
        exec("PRAGMA journal_mode = WAL");
        exec("PRAGMA foreign_keys = ON");
        exec("CREATE TABLE IF NOT EXISTS balance_runs ("
             " id INTEGER PRIMARY KEY, started_at INTEGER NOT NULL, version TEXT NOT NULL, label TEXT NOT NULL,"
             " seed INTEGER NOT NULL, settings TEXT NOT NULL)");
        exec("CREATE TABLE IF NOT EXISTS balance_matches ("
             " id INTEGER PRIMARY KEY, run_id INTEGER NOT NULL REFERENCES balance_runs(id) ON DELETE CASCADE,"
             " seed INTEGER NOT NULL, ended_at INTEGER NOT NULL, battlefield TEXT NOT NULL, map TEXT NOT NULL,"
             " mode TEXT NOT NULL, era TEXT NOT NULL, space INTEGER NOT NULL, team1 TEXT NOT NULL,"
             " team2 TEXT NOT NULL, team_size INTEGER NOT NULL,"
             " outcome TEXT NOT NULL,"  // finished | timeout | slow | error
             " winner INTEGER NOT NULL, tickets1 REAL NOT NULL, tickets2 REAL NOT NULL, score1 REAL NOT NULL,"
             " score2 REAL NOT NULL, duration REAL NOT NULL, captures INTEGER NOT NULL,"
             " sim_seconds REAL NOT NULL, wall_seconds REAL NOT NULL, error TEXT NOT NULL)");
        exec("CREATE TABLE IF NOT EXISTS balance_participants ("
             " match_id INTEGER NOT NULL REFERENCES balance_matches(id) ON DELETE CASCADE,"
             " name TEXT NOT NULL, team INTEGER NOT NULL, look TEXT NOT NULL, gear_tier REAL NOT NULL,"
             " kills INTEGER NOT NULL, deaths INTEGER NOT NULL, captures INTEGER NOT NULL,"
             " primary_weapon TEXT NOT NULL, weapon_kills TEXT NOT NULL)");
        // Its seconds alive, and its companion (--companions), in files made before them.
        add_column("balance_participants", "seconds_alive", "REAL NOT NULL DEFAULT 0");
        add_column("balance_participants", "companion", "TEXT NOT NULL DEFAULT ''");
        add_column("balance_participants", "companion_kills", "INTEGER NOT NULL DEFAULT 0");
        add_column("balance_participants", "companion_deaths", "INTEGER NOT NULL DEFAULT 0");
        add_column("balance_participants", "companion_seconds", "REAL NOT NULL DEFAULT 0");
        // A space battle's sides, watched (docs/SHIPS.md, Monitoring the bottleneck).
        exec("CREATE TABLE IF NOT EXISTS balance_space ("
             " match_id INTEGER NOT NULL REFERENCES balance_matches(id) ON DELETE CASCADE, team INTEGER NOT NULL,"
             " peak_aloft INTEGER NOT NULL, average_aloft REAL NOT NULL, average_bots_aloft REAL NOT NULL,"
             " share_aloft REAL NOT NULL, summons TEXT NOT NULL, loaner_launches INTEGER NOT NULL,"
             " pads_refused INTEGER NOT NULL, pad_launches INTEGER NOT NULL, pad_seconds REAL NOT NULL,"
             " systems_from_ships INTEGER NOT NULL, systems_on_foot INTEGER NOT NULL,"
             " systems_other INTEGER NOT NULL, first_system REAL NOT NULL,"
             " player_deaths_aloft INTEGER NOT NULL, player_seconds_aloft REAL NOT NULL)");
        // --detail (one battlefield studied closely): teams are the
        // battlefield's indices (0, 1; natives 2), positions Battlefront x z y.
        exec("CREATE TABLE IF NOT EXISTS balance_detail_kills ("
             " match_id INTEGER NOT NULL REFERENCES balance_matches(id) ON DELETE CASCADE, t REAL NOT NULL,"
             " victim_team INTEGER NOT NULL, attacker_team INTEGER NOT NULL, self INTEGER NOT NULL,"
             " weapon TEXT NOT NULL, victim_vehicle TEXT NOT NULL, victim TEXT NOT NULL, attacker TEXT NOT NULL,"
             " vx REAL NOT NULL, vz REAL NOT NULL, vy REAL NOT NULL, ax REAL NOT NULL, az REAL NOT NULL,"
             " ay REAL NOT NULL)");
        exec("CREATE TABLE IF NOT EXISTS balance_detail_posts ("
             " match_id INTEGER NOT NULL REFERENCES balance_matches(id) ON DELETE CASCADE, t REAL NOT NULL,"
             " post TEXT NOT NULL, from_team INTEGER NOT NULL, to_team INTEGER NOT NULL)");
        exec("CREATE TABLE IF NOT EXISTS balance_detail_timeline ("
             " match_id INTEGER NOT NULL REFERENCES balance_matches(id) ON DELETE CASCADE, t REAL NOT NULL,"
             " tickets1 REAL NOT NULL, tickets2 REAL NOT NULL, owners TEXT NOT NULL, contested TEXT NOT NULL,"
             " alive1 INTEGER NOT NULL, alive2 INTEGER NOT NULL, alive3 INTEGER NOT NULL,"
             " driving1 INTEGER NOT NULL, driving2 INTEGER NOT NULL, driving3 INTEGER NOT NULL)");
        exec("CREATE TABLE IF NOT EXISTS balance_detail_spawns ("
             " match_id INTEGER NOT NULL REFERENCES balance_matches(id) ON DELETE CASCADE, t REAL NOT NULL,"
             " team INTEGER NOT NULL, post TEXT NOT NULL, x REAL NOT NULL, z REAL NOT NULL)");
        exec("CREATE TABLE IF NOT EXISTS balance_detail_vehicles ("
             " match_id INTEGER NOT NULL REFERENCES balance_matches(id) ON DELETE CASCADE, team INTEGER NOT NULL,"
             " class TEXT NOT NULL, seconds REAL NOT NULL, spawned INTEGER NOT NULL, destroyed INTEGER NOT NULL)");
        exec("CREATE TABLE IF NOT EXISTS balance_detail_objectives ("
             " match_id INTEGER NOT NULL REFERENCES balance_matches(id) ON DELETE CASCADE, t REAL NOT NULL,"
             " name TEXT NOT NULL, destroyed INTEGER NOT NULL)");
        exec("CREATE TABLE IF NOT EXISTS balance_detail_players ("
             " match_id INTEGER NOT NULL REFERENCES balance_matches(id) ON DELETE CASCADE, name TEXT NOT NULL,"
             " team INTEGER NOT NULL, points INTEGER NOT NULL, headshots INTEGER NOT NULL,"
             " vehicles_destroyed INTEGER NOT NULL, best_streak INTEGER NOT NULL)");
        exec("CREATE INDEX IF NOT EXISTS balance_matches_run ON balance_matches(run_id)");
        exec("CREATE INDEX IF NOT EXISTS balance_participants_match ON balance_participants(match_id)");
    }
    ~Db() { sqlite3_close(db_); }
    Db(const Db&) = delete;
    Db& operator=(const Db&) = delete;

    void exec(const char* sql) {
        char* error = nullptr;
        if (sqlite3_exec(db_, sql, nullptr, nullptr, &error) != SQLITE_OK) {
            const std::string why = error ? error : "?";
            sqlite3_free(error);
            throw std::runtime_error(std::format("sqlite: {} ({})", why, sql));
        }
    }

    void add_column(const std::string& table, const std::string& column, const std::string& type) {
        bool has = false;
        query(std::format("PRAGMA table_info({})", table).c_str(), {}, [&](sqlite3_stmt* st) {
            const auto* name = reinterpret_cast<const char*>(sqlite3_column_text(st, 1));
            has = has || (name != nullptr && column == name);
        });
        if (!has) exec(std::format("ALTER TABLE {} ADD COLUMN {} {}", table, column, type).c_str());
    }

    using Value = std::variant<int64_t, double, std::string>;
    // Runs `sql` with `values` bound in order, calling `row` for each row.
    void query(const char* sql, const std::vector<Value>& values, const std::function<void(sqlite3_stmt*)>& row) {
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            throw std::runtime_error(std::format("sqlite: {} ({})", sqlite3_errmsg(db_), sql));
        }
        for (size_t i = 0; i < values.size(); ++i) {
            const int at = int(i + 1);
            if (const auto* n = std::get_if<int64_t>(&values[i])) sqlite3_bind_int64(stmt, at, *n);
            else if (const auto* d = std::get_if<double>(&values[i])) sqlite3_bind_double(stmt, at, *d);
            else {
                const std::string& s = std::get<std::string>(values[i]);
                sqlite3_bind_text(stmt, at, s.c_str(), int(s.size()), SQLITE_TRANSIENT);
            }
        }
        int rc = SQLITE_OK;
        while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            if (row) row(stmt);
        }
        sqlite3_finalize(stmt);
        if (rc != SQLITE_DONE) {
            throw std::runtime_error(std::format("sqlite: {} ({})", sqlite3_errmsg(db_), sql));
        }
    }
    void run(const char* sql, const std::vector<Value>& values) { query(sql, values, {}); }
    int64_t last_id() const { return sqlite3_last_insert_rowid(db_); }

private:
    sqlite3* db_ = nullptr;
};

std::string text_at(sqlite3_stmt* stmt, int column) {
    const unsigned char* text = sqlite3_column_text(stmt, column);
    return text ? reinterpret_cast<const char*>(text) : "";
}

// --- One battle ----------------------------------------------------------

// A bot's gear on the 0..1 scale its grade was drawn on before bots were
// written out (Flawed under 0.4, Standard to 0.6, Fine to 0.8): the mean of
// its items' grades, each at the middle of its band.
double gear_tier_of(const core::BotProfileEntry& e) {
    double sum = 0;
    int n = 0;
    const auto add = [&](const core::BotItem& it) {
        if (it.id.empty()) return;
        constexpr double mid[] = {0.325, 0.5, 0.7, 0.875, 0.95};
        sum += mid[std::min<size_t>(size_t(it.grade), 4)];
        ++n;
    };
    for (const core::BotLoadoutPlan& p : e.plans) {
        for (const core::BotItem& w : p.weapons) add(w);
        add(p.shield);
        for (const core::BotItem& a : p.armor) add(a);
    }
    return n ? sum / n : 0.5;
}

struct Participant {
    std::string name;
    int team = -1;
    std::string look;
    double gear_tier = 0;
    int kills = 0, deaths = 0, captures = 0;
    std::string primary_weapon;
    std::map<std::string, uint16_t> weapon_kills;
    double seconds_alive = 0;
    // Its companion (--companions; "": none): the kills that were its own
    // (of `kills`), its falls, the seconds it was out.
    std::string companion;
    int companion_kills = 0, companion_deaths = 0;
    double companion_seconds = 0;
};

// A battle won on tickets (its end told by them, not a score): Conquest and
// Orbital Assault. (Orbital Assault's showed as "0 - 0", its scores.)
bool ticket_mode(bool space, const std::string& mode) { return !space && (mode == "conquest" || mode == "orbital"); }

// --loadout-trace (bug report 65): a side's spawns by how its soldier's last
// life ended (core::BotDeath: its first spawn, killed, killed by someone in a
// vehicle) and how many of them with a rocket launcher (an anti-vehicle
// loadout); the kills its soldiers made on foot, from a vehicle and with a
// launcher (soldiers killed: a vehicle destroyed isn't counted); the
// vehicles it lost.
struct LoadoutTally {
    std::array<int, 3> spawns{}, rockets{};
    int foot_kills = 0, vehicle_kills = 0, launcher_kills = 0;
    int vehicles_lost = 0;

    LoadoutTally& operator+=(const LoadoutTally& o) {
        for (size_t i = 0; i < 3; ++i) {
            spawns[i] += o.spawns[i];
            rockets[i] += o.rockets[i];
        }
        foot_kills += o.foot_kills;
        vehicle_kills += o.vehicle_kills;
        launcher_kills += o.launcher_kills;
        vehicles_lost += o.vehicles_lost;
        return *this;
    }
    std::string line() const {
        const auto share = [](int part, int whole) { return whole > 0 ? 100.0 * part / whole : 0.0; };
        const int all = spawns[0] + spawns[1] + spawns[2], all_rockets = rockets[0] + rockets[1] + rockets[2];
        return std::format(
            "spawns {}, rocket launcher {:.0f}% (first {:.0f}% of {}, after a death {:.0f}% of {}, after a death to a "
            "vehicle {:.0f}% of {}); kills on foot {}, from vehicles {}, with launchers {}; vehicles lost {}",
            all, share(all_rockets, all), share(rockets[0], spawns[0]), spawns[0], share(rockets[1], spawns[1]),
            spawns[1], share(rockets[2], spawns[2]), spawns[2], foot_kills, vehicle_kills, launcher_kills,
            vehicles_lost);
    }
};

struct Outcome {
    std::string battlefield, map, mode, era;
    bool space = false;
    std::array<std::string, 2> teams;
    int team_size = 0;
    std::string outcome = "error";
    int winner = -1;
    std::array<double, 2> tickets{}, scores{};
    double duration = 0;
    int captures = 0;
    double sim_seconds = 0, wall_seconds = 0;
    std::string error;
    uint64_t seed = 0;
    std::vector<Participant> participants;
    std::string flag_trace;  // --flag-trace's line
    std::string space_trace;  // --space-trace's line
    std::string orbital_trace;  // --orbital-trace's line
    std::string loadout_trace;  // --loadout-trace's line
    std::array<LoadoutTally, 2> loadouts{};  // ... and its sides' tallies
    // A space battle's sides, watched (docs/SHIPS.md): at its end, or when it
    // timed out.
    bool space_monitored = false;
    std::array<core::SpaceSideTelemetry, 2> space_sides{};
    // --detail: how the battle went, moment by moment. Teams are the
    // battlefield's indices (0, 1; natives 2); positions Battlefront x z y.
    bool detailed = false;
    struct Kill {
        double t = 0;
        int victim_team = -1, attacker_team = -1;  // attacker -1: no one
        bool self = false;
        std::string weapon, victim_vehicle, victim, attacker;
        core::Vec3 victim_at{}, attacker_at{};
    };
    struct PostChange {
        double t = 0;
        int post = 0, from = -1, to = -1;  // -1: neutral
    };
    struct Sample {
        double t = 0;
        std::array<double, 2> tickets{};
        std::string owners, contested;  // a character a post: 1, 2 or - (neutral); 1 contested, else 0
        std::array<int, 3> alive{}, driving{};
    };
    struct Spawn {
        double t = 0;
        int team = -1, post = -1;  // post -1: none near (a mobile spawn)
        core::Vec3 at{};
    };
    struct VehicleUse {
        double seconds = 0;  // with someone at its controls
        int spawned = 0, destroyed = 0;
    };
    struct ObjectiveChange {
        double t = 0;
        std::string name;
        bool destroyed = false;  // else: standing again
    };
    struct PlayerExtra {
        std::string name;
        int team = -1, points = 0, headshots = 0, vehicles_destroyed = 0, best_streak = 0;
    };
    std::vector<Kill> kills;
    std::vector<PostChange> post_changes;
    std::vector<Sample> samples;
    std::vector<Spawn> spawns;
    std::map<std::pair<int, std::string>, VehicleUse> vehicle_use;  // by team and class
    std::vector<ObjectiveChange> objectives;
    std::vector<PlayerExtra> extras;
    std::vector<std::string> post_names;
};

struct Job {
    const core::HubBattlefield* battlefield = nullptr;
    core::GameMode mode = core::GameMode::conquest;
    int round = 0;
    uint64_t seed = 0;
};

struct Shared {
    std::vector<core::BotProfileEntry> roster;
    const core::ItemCatalog* catalog = nullptr;
    const core::ProfessionBook* professions = nullptr;
    const core::SpecialistBook* specialists = nullptr;
    int team_size = 8;   // the hub's (or --team-size)
    bool team_size_forced = false;
    double max_seconds = 3600;
    double max_wall_seconds = 1800;
    bool flag_trace = false;  // --flag-trace: what became of each flag run, on the log
    bool space_trace = false;  // --space-trace: where a space battle's soldiers are, on the log
    bool orbital_trace = false;  // --orbital-trace: an Orbital Assault's pilots and capital ships, on the log
    bool loadout_trace = false;  // --loadout-trace: the loadouts bots spawn with, on the log
    bool detail = false;  // --detail: kills, captures, spawns, vehicles and a timeline, in balance_detail_*
    double companion_share = 0;  // --companions: the share of a ground battle's bots with one
    std::vector<const core::CompanionTemplate*> companion_kinds;  // --companion-kinds
};

// Its worlds, by bake: one per worker, since a battle's server marks what's
// destroyed in its world (and sets it all again at the start of the next).
// (Orbital Assault's has its capital ships' collision too: its own.)
// A thread's worlds, by terrain: one is the same for every battlefield on it,
// but Orbital Assault's has its battlefield's capital ships in it too, so
// that's by battlefield (as Hub::world_key). (By terrain, Yavin 4's Clone
// Wars ships stood in its Galactic Civil War battles played on a thread that
// had played a Clone Wars one, and the other way round: their hangars weren't
// where the pads were, and no one could summon a ship.)
struct WorldCache {
    std::map<std::string, std::shared_ptr<const core::World>> worlds;
    std::shared_ptr<const core::World> get(const std::string& battlefield, const core::Battlefield& field) {
        auto& world = worlds[field.fleet_collision ? battlefield + "@orbital" : field.terrain.string()];
        if (!world) world = core::load_battle_world(field);
        return world;
    }
};

Outcome play(const Job& job, const Shared& shared, WorldCache& worlds) {
    const auto wall_start = std::chrono::steady_clock::now();
    Outcome out;
    out.seed = job.seed;
    out.battlefield = core::battlefield_id(job.battlefield->id, job.mode);
    out.map = job.battlefield->field.name;
    out.mode = std::string(core::game_mode_id(job.mode));
    out.space = job.battlefield->field.is_space();
    out.teams = {job.battlefield->field.teams[0].name, job.battlefield->field.teams[1].name};
    out.era = core::era_of(out.teams);
    try {
        // As the hub sets a battle up (Hub::choose_next, start_battle).
        core::Battlefield field = job.mode != job.battlefield->field.mode
                                      ? core::load_battlefield(job.battlefield->path, job.mode)
                                      : job.battlefield->field;
        if (field.terrain.empty()) {
            throw std::runtime_error("its map names no terrain (a hub would fight it on the planet's)");
        }
        const std::shared_ptr<const core::World> world = worlds.get(job.battlefield->id, field);
        out.team_size = shared.team_size_forced ? shared.team_size
                        : field.team_size > 0   ? field.team_size
                                                : shared.team_size;
        std::mt19937_64 random(job.seed);

        core::net::LoopbackHub network;
        uint16_t next_port = 100;
        constexpr uint16_t server_port = 1;
        core::net::LoopbackLink server_link(network, core::net::Endpoint{1, server_port});
        const uint64_t bot_ticket = random() | 1;

        core::ServerConfig config;
        config.battlefield = field;
        config.single_match = true;
        config.client_timeout = 15;
        config.professions = shared.professions;
        config.specialists = shared.specialists;
        core::GameServer server(server_link, *world, config);
        // Its bots in seats at it, as a hub's battle has them (BotSeat).
        server.bot_ticket = bot_ticket;
        server.bot_seats = std::make_shared<core::BotSeats>();

        core::ClientConfig base;
        base.server = core::net::Endpoint{1, server_port};
        base.battlefield = field;
        base.ticket = bot_ticket;
        std::vector<core::DraftedBot> drafted = core::draft_battle_bots(
            shared.roster, field, 2 * out.team_size, {0, 0}, base, shared.catalog, random, {});
        // --companions: a share of the bots take one into every loadout (drawn
        // apart from the draft's random numbers: the same seed, the same bots).
        struct Pet {
            size_t bot = 0;  // in `drafted` (and the bots' clients)
            std::string kind;
            uint32_t owner = 0, entity = 0;  // as last seen
            int kills = 0, deaths = 0;
            double seconds = 0;
        };
        std::map<std::string, Pet> pets;  // by owner's name
        if (shared.companion_share > 0 && !field.is_space() && !shared.companion_kinds.empty()) {
            std::mt19937_64 pet_random(job.seed ^ 0x9e3779b97f4a7c15ull);
            for (size_t i = 0; i < drafted.size(); ++i) {
                core::DraftedBot& bot = drafted[i];
                const bool takes = std::uniform_real_distribution<double>(0, 1)(pet_random) < shared.companion_share;
                const core::CompanionTemplate* kind =
                    shared.companion_kinds[size_t(pet_random() % shared.companion_kinds.size())];
                if (!takes || bot.entry == nullptr) continue;
                const std::string record = core::format_companion(swbfo::balance::sim_companion(*kind, bot.entry->mark));
                const std::string handling = kind->kind == core::CompanionKind::droid ? "droid_operations" : "creature_handler";
                for (core::Loadout& lo : bot.loadouts.loadouts) {
                    lo.companion = record;
                    lo.specialist_levels[handling] = core::profession_max_level;
                }
                pets[bot.config.name] = Pet{.bot = i, .kind = kind->id};
            }
        }
        std::map<std::string, const core::DraftedBot*> by_name;
        for (const core::DraftedBot& bot : drafted) by_name[bot.config.name] = &bot;

        std::array<int, 2> soldiers{};
        server.admit = [&](const std::string&, uint64_t ticket,
                           int asked) -> std::optional<core::GameServer::Admission> {
            if (ticket != bot_ticket) return std::nullopt;
            if (asked == core::natives_team) return core::GameServer::Admission{core::natives_team};
            const int team = (asked == 0 || asked == 1) ? asked : (soldiers[0] <= soldiers[1] ? 0 : 1);
            ++soldiers[size_t(team)];
            return core::GameServer::Admission{team};
        };
        server.on_join = [&](uint32_t entity, const std::string& name) {
            const auto it = by_name.find(name);
            if (it == by_name.end() || it->second->entry == nullptr) return;
            server.set_player_profile(entity, it->second->profile);
            server.set_player_loadouts(entity, it->second->loadouts.loadouts, it->second->loadouts.worn);
        };
        std::optional<core::MatchResult> result;
        server.on_match_ended = [&](const core::MatchResult& r) { result = r; };

        std::vector<core::ClientConfig> configs;
        configs.reserve(drafted.size());
        for (const core::DraftedBot& bot : drafted) configs.push_back(bot.config);
        core::BotPlayers bots(
            configs, *world, base,
            [&] { return std::make_unique<core::net::LoopbackLink>(network, core::net::Endpoint{2, next_port++}); },
            core::BotSkill::preset("hard"));
        bots.set_simulated_clock(true);  // the clock waits for them: nothing to catch up on
        bots.set_seats(server.bot_seats);

        // --flag-trace: each carry, from the flag taken to its capture or
        // its carrier's fall: how far it had to go to where it scores, and
        // how near it came.
        struct Carry {
            int team = -1;
            double start = 0, closest = 1e9;
            core::Vec3 last{};  // where the flag was carried to
            double taken_at = 0, harm = 0;  // when; seconds of it in a death or damage region
            int foes_near = 0, friends_near = 0;  // enemies within 30 m, teammates within 15 m, last look
        };
        int lost_in_harm = 0, lost_foes = 0, lost_friends = 0;
        double lost_seconds = 0;
        // Where carries ended short (10 m squares: x z), and how many.
        std::map<std::pair<int, int>, int> lost_at;
        int dropped_alive = 0;  // carries that ended with the carrier still alive
        std::vector<uint32_t> carriers;
        std::vector<Carry> carries;
        std::vector<std::string> ended_carries;
        int taken = 0, captured = 0, lost = 0;
        // How near anyone came to a flag lying free: across, and up or down then.
        double nearest_free = 1e9, nearest_free_up = 0;
        std::array<double, 2> last_scores{};
        const auto to_capture = [&](int team, core::Vec3 at) {
            double best = 1e9;
            for (const core::FlagCapture& c : field.flag_captures) {
                if (c.team == team) best = std::min(best, std::hypot(at.x - c.where.center.x, at.z - c.where.center.z));
            }
            return best;
        };
        double trace_clock = 0;
        // Each living soldier: entity, feet, team.
        const auto trace_players = [&] {
            std::vector<std::tuple<uint32_t, core::Vec3, int>> out;
            for (const uint32_t id : server.entities()) {
                if (!server.alive(id)) continue;
                if (const auto who = server.describe(id)) out.push_back({id, who->state.position, who->team});
            }
            return out;
        };
        const auto trace_flags = [&] {
            const core::Conquest* match = server.match();
            if (match == nullptr) return;
            const auto& flags = match->state().flags;
            carriers.resize(flags.size());
            carries.resize(flags.size());
            const auto scores = match->state().scores;
            for (size_t i = 0; i < flags.size(); ++i) {
                const uint32_t now_carrier = flags[i].carrier;
                Carry& carry = carries[i];
                if (carriers[i] != 0 && now_carrier != carriers[i]) {
                    const bool scored = carry.team >= 0 && scores[size_t(carry.team)] > last_scores[size_t(carry.team)];
                    captured += scored;
                    lost += !scored;
                    if (!scored) {
                        lost_in_harm += carry.harm > 0;
                        lost_foes += carry.foes_near;
                        lost_friends += carry.friends_near;
                        lost_seconds += trace_clock - carry.taken_at;
                        dropped_alive += server.alive(carriers[i]);
                        ++lost_at[{int(std::lround(carry.last.x / 10)) * 10, int(std::lround(carry.last.z / 10)) * 10}];
                    }
                    ended_carries.push_back(std::format("{:.0f}>{:.0f}{}", carry.start, carry.closest, scored ? "*" : ""));
                }
                if (now_carrier != 0 && now_carrier != carriers[i]) {
                    ++taken;
                    const auto who = server.describe(now_carrier);
                    carry.team = who ? who->team : -1;
                    carry.start = carry.closest = to_capture(carry.team, flags[i].position);
                    carry.taken_at = trace_clock;
                    carry.harm = 0;
                }
                if (now_carrier != 0) {
                    carry.closest = std::min(carry.closest, to_capture(carry.team, flags[i].position));
                    carry.last = flags[i].position;
                    if (field.deadly(carry.last, true) || field.damage_rate(carry.last) > 0) carry.harm += 4.0 / 120;
                    carry.foes_near = carry.friends_near = 0;
                    for (const auto& [id, at, team] : trace_players()) {
                        const double d = std::hypot(at.x - carry.last.x, at.z - carry.last.z);
                        if (team != carry.team && d < 30) ++carry.foes_near;
                        if (team == carry.team && id != now_carrier && d < 15) ++carry.friends_near;
                    }
                }
                if (now_carrier == 0) {
                    for (const core::Vec3& at : server.player_positions()) {
                        const double d = std::hypot(at.x - flags[i].position.x, at.z - flags[i].position.z);
                        if (d < nearest_free) {
                            nearest_free = d;
                            nearest_free_up = at.y - flags[i].position.y;
                        }
                    }
                }
                carriers[i] = now_carrier;
            }
            last_scores = scores;
        };

        // --space-trace: once a second, each side's soldiers: flying, on foot
        // in a hangar, on foot anywhere else (boarding), in another seat (a
        // turret), dead; and its fighters standing empty.
        struct SpaceTally {
            double flying = 0, stuck = 0, hangar = 0, aboard = 0, seated = 0, dead = 0, idle_ships = 0;
            double in_own = 0, landed = 0, gunning = 0;  // of `stuck`: in its own hangar, on the deck, a gunner
            // Deaths in a ship, by where it was last seen: out of bounds, in
            // a death region, else (shot down, or flown into something).
            int ship_deaths = 0, ship_outside = 0, ship_region = 0, foot_deaths = 0;
            int ship_in_hangar = 0;      // ... last seen still in a hangar
            double ship_life = 0;        // seconds from boarding, summed over ship_deaths
            // Of those on foot in a hangar: how far the nearest empty fighter
            // of their side was, across and up or down (summed, over `waiting`).
            double waiting = 0, gap_across = 0, gap_up = 0;
        };
        std::array<SpaceTally, 2> space_tally{};
        int space_samples = 0;
        struct Seen {
            bool alive = false, in_ship = false;
            core::Vec3 at{};
            double boarded = 0;  // when it got into its ship
        };
        std::map<uint32_t, Seen> space_seen;  // each soldier, as last sampled
        const auto trace_space = [&] {
            const core::Conquest* match = server.match();
            if (match == nullptr || match->state().phase == core::Phase::ended) return;
            const auto& classes = field.vehicles;
            const auto is_flyer = [&](int cls) {
                return cls >= 0 && size_t(cls) < classes.size() && classes[size_t(cls)].kind == core::VehicleKind::flyer;
            };
            ++space_samples;
            std::vector<core::net::VehicleState> ships;  // empty fighters
            for (const core::net::VehicleState& v : server.vehicles()) {
                if (v.alive && v.driver == 0 && is_flyer(int(v.vehicle))) ships.push_back(v);
            }
            for (const uint32_t id : server.entities()) {
                const auto who = server.describe(id);
                if (!who || (who->team != 0 && who->team != 1)) continue;
                SpaceTally& t = space_tally[size_t(who->team)];
                Seen& seen = space_seen[id];
                if (seen.alive && !server.alive(id)) {
                    if (!seen.in_ship) {
                        ++t.foot_deaths;
                    } else {
                        ++t.ship_deaths;
                        t.ship_outside += !field.contains(seen.at);
                        t.ship_region += match->deadly(seen.at, false);
                        t.ship_in_hangar += field.in_landing_region(seen.at);
                        t.ship_life += trace_clock - seen.boarded;
                    }
                }
                const bool in_ship = server.alive(id) && is_flyer(who->state.vehicle);
                seen = {server.alive(id), in_ship, who->state.position,
                        in_ship && !seen.in_ship ? trace_clock : seen.boarded};
                if (!server.alive(id)) t.dead += 1;
                else if (is_flyer(who->state.vehicle)) {
                    t.flying += 1;
                    if (field.in_landing_region(who->state.position)) {
                        t.stuck += 1;
                        // Whose hangar: the side of the post nearest it.
                        double nearest = 1e30;
                        int owner = -1;
                        for (const core::CommandPost& post : field.posts) {
                            const double d = (post.position - who->state.position).length();
                            if (d < nearest) {
                                nearest = d;
                                owner = post.owner;
                            }
                        }
                        t.in_own += owner == who->team;
                        t.landed += who->state.grounded;
                        t.gunning += who->state.seat > 0;
                    }
                }
                else if (who->state.vehicle >= 0) t.seated += 1;
                else if (field.in_landing_region(who->state.position)) {
                    t.hangar += 1;
                    double best = 1e9, up = 0;
                    for (const core::net::VehicleState& v : ships) {
                        if (v.team != who->team) continue;
                        const double d = std::hypot(v.position.x - who->state.position.x,
                                                    v.position.z - who->state.position.z);
                        if (d < best) {
                            best = d;
                            up = v.position.y - who->state.position.y;
                        }
                    }
                    if (best < 1e9) {
                        t.waiting += 1;
                        t.gap_across += best;
                        t.gap_up += std::abs(up);
                    }
                }
                else t.aboard += 1;
            }
            for (const core::net::VehicleState& v : server.vehicles()) {
                if (v.alive && v.driver == 0 && (v.team == 0 || v.team == 1) && is_flyer(int(v.vehicle))) {
                    space_tally[size_t(v.team)].idle_ships += 1;
                }
            }
        };

        // --space-trace, 20 times a second: each fighter flown off a pad in
        // its own capital ship until it's out of the ship's box (bug reports
        // 100 and 111: bots scraped along their hangar's walls and left it at
        // a tenth of their health, or blew up): what it kept of its health,
        // how long it took, and the pads that cost the most.
        struct Launch {
            float start = 0, least = 0;
            core::Vec3 pad{};
            double at = 0;
        };
        struct LaunchTally {
            int launches = 0, cleared = 0, lost = 0, scraped = 0;  // scraped: cleared with under 90% left
            double kept = 0, least_kept = 1, seconds = 0;          // over `cleared`
            std::map<std::pair<int, int>, std::pair<int, double>> pads;  // pad x z -> launches, health lost
        };
        std::array<LaunchTally, 2> launch_tally{};
        std::map<uint32_t, Launch> launching;  // vehicle -> its launch, under way
        const auto trace_launches = [&] {
            const auto& classes = field.vehicles;
            std::set<uint32_t> seen;
            for (const core::net::VehicleState& v : server.vehicles()) {
                if ((v.team != 0 && v.team != 1) || size_t(v.vehicle) >= classes.size() ||
                    classes[v.vehicle].kind != core::VehicleKind::flyer) {
                    continue;
                }
                const auto ship = std::find_if(field.space_ships.begin(), field.space_ships.end(),
                                               [&](const core::CapitalShip& s) { return s.team == v.team; });
                if (ship == field.space_ships.end()) continue;
                LaunchTally& t = launch_tally[size_t(v.team)];
                const auto it = launching.find(v.id);
                if (it == launching.end()) {
                    if (v.alive && v.driver != 0 && (v.flags & core::net::VehicleState::flag_grounded) &&
                        ship->contains(v.position)) {
                        launching[v.id] = {v.health, v.health, v.position, trace_clock};
                        seen.insert(v.id);
                    }
                    continue;
                }
                seen.insert(v.id);
                Launch& l = it->second;
                auto& pad = t.pads[{int(std::lround(l.pad.x)), int(std::lround(l.pad.z))}];
                if (!v.alive || v.health <= 0) {
                    ++t.launches;
                    ++t.lost;
                    ++pad.first;
                    pad.second += 1;
                    launching.erase(it);
                    continue;
                }
                if (v.driver == 0) {  // (got out: not a launch)
                    launching.erase(it);
                    continue;
                }
                l.least = std::min(l.least, v.health);
                if (!ship->contains(v.position)) {
                    const double kept = l.start > 0 ? double(v.health) / l.start : 1;
                    ++t.launches;
                    ++t.cleared;
                    t.kept += kept;
                    t.least_kept = std::min(t.least_kept, kept);
                    t.seconds += trace_clock - l.at;
                    t.scraped += kept < 0.9;
                    ++pad.first;
                    pad.second += 1 - kept;
                    launching.erase(it);
                }
            }
            // A ship gone from the list mid-launch (destroyed and cleared away).
            for (auto it = launching.begin(); it != launching.end();) {
                if (seen.contains(it->first)) {
                    ++it;
                    continue;
                }
                it = launching.erase(it);
            }
        };

        // The hub's bots think 120 times a second; its server ticks at its own rate.
        constexpr double step = 1.0 / 120;
        double now = 0;
        bool slow = false;

        // --detail: everything about how it went, as it went.
        const auto bf = [&](core::Vec3 p) { return core::Vec3{p.x / field.source_x, p.y, p.z}; };
        std::map<uint32_t, std::string> names;  // entity -> name, as first seen
        const auto name_of = [&](uint32_t id) -> std::string {
            if (id == 0) return "";
            auto& n = names[id];
            if (n.empty()) n = server.name_of(id);
            return n;
        };
        std::vector<int> owners_seen;
        std::vector<bool> standing;  // per destructible, last look
        std::map<uint32_t, bool> alive_seen;
        struct SeenVehicle {
            bool alive = false;
            int team = -1;
            std::string cls;
        };
        std::map<uint32_t, SeenVehicle> vehicles_seen;
        const auto class_name = [&](int cls) {
            return cls >= 0 && size_t(cls) < field.vehicles.size() ? field.vehicles[size_t(cls)].name
                                                                   : std::string("?");
        };
        // The post whose spawn points a soldier appeared at (within 12 m), else -1.
        const auto spawn_post = [&](core::Vec3 at) {
            int best = -1;
            double nearest = 12;
            for (size_t i = 0; i < field.posts.size(); ++i) {
                const core::CommandPost& post = field.posts[i];
                for (const auto* points : {&post.spawn_points, &post.ally_spawn_points}) {
                    for (const core::Vec3& p : *points) {
                        const double d = std::hypot(p.x - at.x, p.z - at.z);
                        if (d < nearest) {
                            nearest = d;
                            best = int(i);
                        }
                    }
                }
                if (post.spawn_points.empty()) {
                    const double d = std::hypot(post.position.x - at.x, post.position.z - at.z);
                    if (d < post.spawn_radius + 4 && d < nearest) {
                        nearest = d;
                        best = int(i);
                    }
                }
            }
            return best;
        };
        if (shared.detail) {
            out.detailed = true;
            for (const core::CommandPost& post : field.posts) out.post_names.push_back(post.label.empty() ? post.name : post.label);
            server.on_match_kill = [&](const core::GameServer::MatchKill& k) {
                Outcome::Kill kill;
                kill.t = now;
                kill.victim_team = k.victim_team;
                kill.attacker_team = k.attacker == 0 ? -1 : k.attacker_team;
                kill.self = k.attacker != 0 && k.attacker == k.victim;
                kill.weapon = k.weapon;
                kill.victim_vehicle = k.victim_vehicle;
                kill.victim = name_of(k.victim);
                kill.attacker = name_of(k.attacker);
                kill.victim_at = bf(k.victim_at);
                kill.attacker_at = k.attacker != 0 ? bf(k.attacker_at) : core::Vec3{};
                out.kills.push_back(std::move(kill));
            };
        }
        const auto trace_detail = [&](int ticks) {
            const core::Conquest* match = server.match();
            if (match == nullptr) return;
            const core::MatchState& state = match->state();
            if (state.phase != core::Phase::live) return;
            // Posts changing hands (or going neutral).
            owners_seen.resize(state.posts.size(), -2);
            for (size_t i = 0; i < state.posts.size(); ++i) {
                const int owner = state.posts[i].owner;
                if (owners_seen[i] != -2 && owners_seen[i] != owner) {
                    out.post_changes.push_back({now, int(i), owners_seen[i], owner});
                }
                owners_seen[i] = owner;
            }
            // Objectives falling and standing again.
            standing.resize(state.destructibles.size(), true);
            for (size_t i = 0; i < state.destructibles.size() && i < field.destructibles.size(); ++i) {
                const bool up = state.destructibles[i] > 0;
                if (up != standing[i]) out.objectives.push_back({now, field.destructibles[i].name, !up});
                standing[i] = up;
            }
            // Spawns: a soldier alive that wasn't at the last look.
            for (const uint32_t id : server.entities()) {
                const bool alive = server.alive(id);
                bool& was = alive_seen[id];
                if (alive && !was) {
                    if (const auto who = server.describe(id)) {
                        const int post = spawn_post(who->state.position);
                        out.spawns.push_back({now, int(who->team), post, bf(who->state.position)});
                    }
                }
                was = alive;
            }
            if (ticks % 120 != 0) return;
            // Once a second: vehicles and turrets, in use and destroyed.
            for (const core::net::VehicleState& v : server.vehicles()) {
                SeenVehicle& seen = vehicles_seen[v.id];
                const std::string cls = class_name(int(v.vehicle));
                if (v.alive && !seen.alive) ++out.vehicle_use[{int(v.team), cls}].spawned;
                if (!v.alive && seen.alive) ++out.vehicle_use[{seen.team, seen.cls}].destroyed;
                if (v.alive && v.driver != 0) out.vehicle_use[{int(v.team), cls}].seconds += 1;
                seen = {v.alive, int(v.team), cls};
            }
            // Every 10 seconds: the state of the battle.
            if (ticks % 1200 != 0) return;
            Outcome::Sample s;
            s.t = now;
            s.tickets = state.tickets;
            for (const core::PostState& p : state.posts) {
                s.owners += p.owner < 0 ? '-' : char('1' + p.owner);
                s.contested += p.contested ? '1' : '0';
            }
            for (const uint32_t id : server.entities()) {
                const auto who = server.describe(id);
                if (!who || who->team < 0 || who->team > 2 || !server.alive(id)) continue;
                ++s.alive[size_t(who->team)];
                s.driving[size_t(who->team)] += who->state.vehicle >= 0;
            }
            out.samples.push_back(std::move(s));
        };

        // --orbital-trace (docs/ORBITAL_ASSAULT.md): once a second, each
        // side's soldiers: flying (and of them, aboard a capital ship's box),
        // on foot aboard its own ship, aboard the enemy's (boarders), on the
        // ground, dead; kills from flyers; deaths with no one to blame (falls,
        // out of bounds); boardings (out of a flyer into the enemy's ship);
        // ships summoned in a hangar and on a ground pad; and when each
        // side's systems and shield generator fell.
        struct OrbitalTally {
            double flying = 0, flying_aboard = 0, own_ship = 0, enemy_ship = 0, ground = 0, dead = 0;
            int flyer_kills = 0, flyer_kills_of_flyers = 0, pilot_deaths = 0, unblamed = 0, unblamed_aboard = 0;
            int boardings = 0, summoned_hangar = 0, summoned_ground = 0;
            int left_ground = 0, left_own_ship = 0;  // out of a flyer alive: on the ground, aboard its own ship
            std::string fell;  // "<system> <t>" for each of its systems destroyed
        };
        std::array<OrbitalTally, 2> orbital{};
        int orbital_samples = 0;
        struct OrbitalSeen {
            bool flying = false, enemy_ship = false;
        };
        std::map<uint32_t, OrbitalSeen> orbital_seen;
        std::set<uint32_t> orbital_vehicles;
        std::vector<bool> orbital_standing;
        const auto ship_of = [&](core::Vec3 at) {
            for (const core::CapitalShip& ship : field.capital_ships) {
                if (ship.contains(at)) return ship.team;
            }
            return -1;
        };
        const auto orbital_flyer = [&](int cls) {
            return cls >= 0 && size_t(cls) < field.vehicles.size() &&
                   field.vehicles[size_t(cls)].kind == core::VehicleKind::flyer;
        };
        if (shared.orbital_trace && field.mode == core::GameMode::orbital_assault) {
            auto earlier = server.on_match_kill;
            server.on_match_kill = [&, earlier](const core::GameServer::MatchKill& k) {
                if (earlier) earlier(k);
                if (k.victim_team >= 0 && k.victim_team < 2) {
                    OrbitalTally& v = orbital[size_t(k.victim_team)];
                    if (k.attacker == 0 || k.attacker == k.victim) {
                        ++v.unblamed;
                        v.unblamed_aboard += ship_of(k.victim_at) >= 0;
                    }
                    // (Flying at the last sample: a pilot shot down is out of
                    // the wreck before the kill, so its vehicle isn't on it.)
                    if (const auto seen = orbital_seen.find(k.victim); seen != orbital_seen.end() && seen->second.flying) {
                        ++v.pilot_deaths;
                    }
                }
                if (k.attacker != 0 && k.attacker != k.victim && k.attacker_team >= 0 && k.attacker_team < 2) {
                    if (const auto who = server.describe(k.attacker); who && orbital_flyer(who->state.vehicle)) {
                        OrbitalTally& a = orbital[size_t(k.attacker_team)];
                        ++a.flyer_kills;
                        if (const auto seen = orbital_seen.find(k.victim); seen != orbital_seen.end() && seen->second.flying) {
                            ++a.flyer_kills_of_flyers;
                        }
                    }
                }
            };
        }
        const auto trace_orbital = [&] {
            const core::Conquest* match = server.match();
            if (match == nullptr || match->state().phase != core::Phase::live) return;
            const core::MatchState& state = match->state();
            ++orbital_samples;
            orbital_standing.resize(state.destructibles.size(), true);
            for (const core::SpaceSystem& sys : field.space_systems) {
                if (sys.destructible < 0 || size_t(sys.destructible) >= state.destructibles.size() ||
                    sys.owner_team < 0 || sys.owner_team > 1) {
                    continue;
                }
                const bool up = state.destructibles[size_t(sys.destructible)] > 0;
                if (!up && orbital_standing[size_t(sys.destructible)]) {
                    std::string name = sys.label.empty() ? sys.kind : sys.label;
                    std::replace(name.begin(), name.end(), ' ', '_');
                    orbital[size_t(sys.owner_team)].fell += std::format(" {}@{:.0f}", name, now);
                }
                orbital_standing[size_t(sys.destructible)] = up;
            }
            for (const core::net::VehicleState& v : server.vehicles()) {
                if (!v.alive || v.owner == 0 || !orbital_flyer(int(v.vehicle)) || v.team > 1) continue;
                if (orbital_vehicles.insert(v.id).second) {
                    OrbitalTally& t = orbital[size_t(v.team)];
                    (ship_of(v.position) >= 0 ? t.summoned_hangar : t.summoned_ground) += 1;
                }
            }
            for (const uint32_t id : server.entities()) {
                const auto who = server.describe(id);
                if (!who || (who->team != 0 && who->team != 1)) continue;
                OrbitalTally& t = orbital[size_t(who->team)];
                OrbitalSeen& seen = orbital_seen[id];
                const bool alive = server.alive(id);
                const bool flying = alive && orbital_flyer(who->state.vehicle);
                const int ship = alive ? ship_of(who->state.position) : -1;
                const bool enemy_ship = alive && !flying && ship >= 0 && ship != who->team;
                if (!alive) t.dead += 1;
                else if (flying) {
                    t.flying += 1;
                    t.flying_aboard += ship >= 0;
                } else if (ship == who->team) t.own_ship += 1;
                else if (enemy_ship) t.enemy_ship += 1;
                else t.ground += 1;
                if (enemy_ship && seen.flying) ++t.boardings;
                if (alive && seen.flying && !flying && !enemy_ship) (ship == who->team ? t.left_own_ship : t.left_ground) += 1;
                seen = {flying, enemy_ship};
            }
        };

        // --loadout-trace: each spawn's loadout, by how the soldier's last
        // life ended (a kill from a vehicle: its weapon "vehicle:<class>").
        std::map<uint32_t, int> last_death;  // entity -> core::BotDeath, until it spawns
        std::map<uint32_t, bool> loadout_alive;
        std::map<uint32_t, bool> vehicle_alive;
        std::set<std::string> launchers;  // the anti-vehicle loadouts' primaries' names
        const auto loadout_of = [&](const core::net::EntityState& who) -> const core::Loadout* {
            if (const auto it = by_name.find(who.name); it != by_name.end() && it->second->entry != nullptr) {
                const auto& own = it->second->loadouts.loadouts;
                return who.loadout < own.size() ? &own[who.loadout] : nullptr;
            }
            const auto& team = field.team(who.team).loadouts;
            return who.loadout < team.size() ? &team[who.loadout] : nullptr;
        };
        if (shared.loadout_trace) {
            for (const core::DraftedBot& bot : drafted) {
                for (const core::Loadout& lo : bot.loadouts.loadouts) {
                    if (const core::WeaponDef* w = core::weapon_in_slot(lo, 0); w && core::anti_vehicle_loadout(lo)) {
                        launchers.insert(w->name);
                    }
                }
            }
            for (int team = 0; team < 2; ++team) {
                for (const core::Loadout& lo : field.team(team).loadouts) {
                    if (const core::WeaponDef* w = core::weapon_in_slot(lo, 0); w && core::anti_vehicle_loadout(lo)) {
                        launchers.insert(w->name);
                    }
                }
            }
            auto earlier = server.on_match_kill;
            server.on_match_kill = [&, earlier](const core::GameServer::MatchKill& k) {
                if (earlier) earlier(k);
                const bool by_vehicle = k.weapon.starts_with("vehicle");
                last_death[k.victim] = int(by_vehicle ? core::BotDeath::by_vehicle : core::BotDeath::killed);
                if (k.attacker == 0 || k.attacker == k.victim || k.attacker_team < 0 || k.attacker_team > 1) return;
                LoadoutTally& t = out.loadouts[size_t(k.attacker_team)];
                (by_vehicle ? t.vehicle_kills : t.foot_kills) += 1;
                t.launcher_kills += launchers.contains(k.weapon);
            };
        }
        const auto trace_loadouts = [&] {
            for (const uint32_t id : server.entities()) {
                const bool alive = server.alive(id);
                bool& was = loadout_alive[id];
                if (alive && !was) {
                    const auto who = server.describe(id);
                    if (who && (who->team == 0 || who->team == 1) && who->actor_kind == 0) {
                        int& cause = last_death[id];
                        const core::Loadout* lo = loadout_of(*who);
                        LoadoutTally& t = out.loadouts[size_t(who->team)];
                        ++t.spawns[size_t(cause)];
                        t.rockets[size_t(cause)] += lo != nullptr && core::anti_vehicle_loadout(*lo);
                        cause = 0;
                    }
                }
                was = alive;
            }
            for (const core::net::VehicleState& v : server.vehicles()) {
                bool& was = vehicle_alive[v.id];
                if (was && !v.alive && (v.team == 0 || v.team == 1)) ++out.loadouts[size_t(v.team)].vehicles_lost;
                was = v.alive;
            }
        };

        // Each bot's figures so far, counted here: a timed-out battle's
        // participants, when it fields companions (a run without them keeps
        // finished battles' only, as before). By entity, named once a second.
        std::map<std::string, core::PlayerResult> so_far;
        std::map<uint32_t, std::string> named;
        // Companions: their own kills (credited to their owners) and falls.
        if (!pets.empty()) {
            auto earlier_kill = server.on_match_kill;
            server.on_match_kill = [&, earlier_kill](const core::GameServer::MatchKill& k) {
                if (earlier_kill) earlier_kill(k);
                if (const auto v = named.find(k.victim); v != named.end()) ++so_far[v->second].deaths;
                if (k.attacker != 0 && k.attacker != k.victim && k.attacker_team != k.victim_team) {
                    if (const auto a = named.find(k.attacker); a != named.end()) ++so_far[a->second].kills;
                }
                if (!server.companion_striking() || k.attacker == 0) return;
                for (auto& [name, pet] : pets) {
                    if (pet.owner == k.attacker) ++pet.kills;
                }
            };
            auto earlier_npc = server.on_npc_killed;
            server.on_npc_killed = [&, earlier_npc](uint32_t npc, uint32_t killer) {
                if (earlier_npc) earlier_npc(npc, killer);
                for (auto& [name, pet] : pets) {
                    if (pet.entity != 0 && pet.entity == npc) {
                        ++pet.deaths;
                        pet.entity = 0;
                    }
                }
            };
        }
        // Once a simulated second: each companion out (and for how long), else
        // asked for by its living owner (it waits out its recovery after a fall).
        const auto tend_pets = [&] {
            for (const core::DraftedBot& bot : drafted) {
                const std::optional<uint32_t> e = server.entity_named(bot.config.name);
                if (!e) continue;
                named[*e] = bot.config.name;
                core::PlayerResult& p = so_far[bot.config.name];
                p.name = bot.config.name;
                if (const auto who = server.describe(*e)) p.team = who->team;
                if (server.alive(*e)) p.seconds_alive += 1;
            }
            for (auto& [name, pet] : pets) {
                const std::optional<uint32_t> owner = server.entity_named(name);
                pet.owner = owner.value_or(0);
                const auto out_now = owner ? server.companion_of(*owner) : std::nullopt;
                pet.entity = out_now ? out_now->entity : 0;
                if (out_now) {
                    pet.seconds += 1;
                } else if (owner && server.alive(*owner) && pet.bot < bots.size()) {
                    core::net::SpecialistRequest q;
                    q.action = core::net::SpecialistRequest::companion_summon;
                    bots.client_at(pet.bot).specialist_request(q);
                }
            }
        };
        for (int ticks = 0; !result && now < shared.max_seconds; ++ticks) {
            server.update(now);
            if (!pets.empty() && ticks % 120 == 0) tend_pets();
            if (shared.loadout_trace && ticks % 4 == 0) trace_loadouts();
            if (shared.detail && ticks % 4 == 0) trace_detail(ticks);
            if (shared.flag_trace && !field.flags.empty() && ticks % 4 == 0) {
                trace_clock = now;
                trace_flags();
            }
            if (shared.space_trace && field.is_space() && ticks % 120 == 0) {
                trace_clock = now;
                trace_space();
            }
            if (shared.space_trace && field.is_space() && ticks % 6 == 0) {
                trace_clock = now;
                trace_launches();
            }
            if (shared.orbital_trace && field.mode == core::GameMode::orbital_assault && ticks % 120 == 0) {
                trace_orbital();
            }
            bots.update(now);
            now += step;
            // Once a simulated second: past its wall-clock allowance, it's given up.
            if (ticks % 120 == 0 &&
                std::chrono::steady_clock::now() - wall_start > std::chrono::duration<double>(shared.max_wall_seconds)) {
                slow = true;
                break;
            }
        }
        bots.disconnect();
        out.sim_seconds = now;
        if (shared.flag_trace && !field.flags.empty()) {
            std::string runs;
            for (const std::string& r : ended_carries) runs += " " + r;
            std::vector<std::pair<int, std::pair<int, int>>> spots;
            for (const auto& [at, n] : lost_at) spots.push_back({n, at});
            std::sort(spots.begin(), spots.end(), std::greater<>());
            std::string where;
            for (size_t k = 0; k < spots.size() && k < 6; ++k) {
                where += std::format(" {} {}: {}", spots[k].second.first, spots[k].second.second, spots[k].first);
            }
            out.flag_trace = std::format(
                "flags taken {}, captured {}, lost {}; nearest to a free flag {:.1f} m ({:+.1f} m up); carries (m to "
                "go > nearest, * scored):{}; lost most at (x z: carries):{}; carrier alive at {} of them; in a death "
                "or damage region at {}; carried {:.1f} s on average, {:.1f} enemies within 30 m and {:.1f} "
                "teammates within 15 m at the end",
                taken, captured, lost, nearest_free, nearest_free_up, runs, where, dropped_alive, lost_in_harm,
                lost_seconds / std::max(lost, 1), double(lost_foes) / std::max(lost, 1),
                double(lost_friends) / std::max(lost, 1));
        }
        if (shared.loadout_trace) {
            for (int team = 0; team < 2; ++team) {
                out.loadout_trace += std::format("{}{}: {}", team == 0 ? "" : " | ", field.teams[size_t(team)].name,
                                                 out.loadouts[size_t(team)].line());
            }
        }
        if (shared.orbital_trace && orbital_samples > 0) {
            const double n = orbital_samples;
            const auto sides = server.space_telemetry();
            for (int team = 0; team < 2; ++team) {
                const OrbitalTally& t = orbital[size_t(team)];
                out.orbital_trace += std::format(
                    "{}{}: flying {:.1f} ({:.1f} aboard a ship's box), on foot aboard its ship {:.1f}, aboard the "
                    "enemy's {:.1f}, on the ground {:.1f}, dead {:.1f}; kills from flyers {} ({} of flyers); pilots "
                    "lost {}; unblamed deaths {} ({} aboard); boardings {}; pilots out on the ground {}, in its own "
                    "ship {}; summoned {} in its hangar, {} on the ground; gave up on a pad {}; boarders sent back {}; its systems fell:{}",
                    team == 0 ? "" : " | ", field.teams[size_t(team)].name, t.flying / n, t.flying_aboard / n,
                    t.own_ship / n, t.enemy_ship / n, t.ground / n, t.dead / n, t.flyer_kills,
                    t.flyer_kills_of_flyers, t.pilot_deaths, t.unblamed, t.unblamed_aboard, t.boardings, t.left_ground,
                    t.left_own_ship, t.summoned_hangar, t.summoned_ground, sides[size_t(team)].pilots_redeployed,
                    sides[size_t(team)].boarders_redeployed, t.fell.empty() ? std::string(" none") : t.fell);
            }
        }
        if (shared.space_trace && space_samples > 0) {
            const double n = space_samples;
            for (int team = 0; team < 2; ++team) {
                const SpaceTally& t = space_tally[size_t(team)];
                out.space_trace += std::format(
                    "{}{}: flying {:.1f} ({:.1f} of them in a hangar: {:.1f} their own, {:.1f} landed, {:.1f} gunners), on foot in a hangar {:.1f}, on foot elsewhere {:.1f}, in a turret {:.1f}, "
                    "dead {:.1f}; empty fighters {:.1f}; died {} times in a ship ({} out of bounds, {} in a death "
                    "region, {} in a hangar; {:.0f} s from boarding on average), {} on foot; the nearest empty fighter {:.0f} m across and {:.0f} m up or down "
                    "from those in a hangar",
                    team == 0 ? "" : " | ", field.teams[size_t(team)].name, t.flying / n, t.stuck / n, t.in_own / n, t.landed / n, t.gunning / n, t.hangar / n, t.aboard / n,
                    t.seated / n, t.dead / n, t.idle_ships / n, t.ship_deaths, t.ship_outside, t.ship_region,
                    t.ship_in_hangar, t.ship_life / std::max(1, t.ship_deaths), t.foot_deaths, t.gap_across / std::max(1.0, t.waiting), t.gap_up / std::max(1.0, t.waiting));
            }
        }
        if (shared.space_trace && field.is_space()) {
            for (int team = 0; team < 2; ++team) {
                const LaunchTally& t = launch_tally[size_t(team)];
                std::vector<std::pair<double, std::string>> worst;
                for (const auto& [at, n] : t.pads) {
                    worst.push_back({n.second / std::max(1, n.first),
                                     std::format("{} {} ({}x, {:.0f}%)", at.first, at.second, n.first,
                                                 100 * n.second / std::max(1, n.first))});
                }
                std::sort(worst.begin(), worst.end(), std::greater<>());
                std::string pads;
                for (size_t k = 0; k < worst.size() && k < 4; ++k) pads += " " + worst[k].second;
                out.space_trace += std::format(
                    "{}launches ({}): {}, lost {}, out of its ship {} keeping {:.0f}% of their health on average "
                    "(least {:.0f}%), {} under 90%, {:.1f} s out; worst pads (x z, health lost):{}",
                    out.space_trace.empty() ? "" : " | ", field.teams[size_t(team)].name, t.launches, t.lost,
                    t.cleared, 100 * t.kept / std::max(1, t.cleared), 100 * (t.cleared ? t.least_kept : 0.0),
                    t.scraped, t.seconds / std::max(1, t.cleared), pads.empty() ? std::string(" none") : pads);
            }
        }
        if (!result) {
            // Where it stood when time ran out: who was ahead, and by how much.
            out.outcome = slow ? "slow" : "timeout";
            if (const core::Conquest* match = server.match()) {
                out.tickets = match->state().tickets;
                out.scores = match->state().scores;
            }
            if (field.is_space()) {
                out.space_monitored = true;
                out.space_sides = server.space_telemetry();
            }
        } else {
            out.outcome = "finished";
            out.winner = result->winner;
            out.tickets = result->tickets;
            out.scores = result->scores;
            out.duration = result->duration;
            out.captures = result->captures;
            out.space_monitored = result->space_monitored;
            out.space_sides = result->space;
        }
        std::vector<core::PlayerResult> players_at_end;
        if (result) {
            players_at_end = result->players;
        } else if (!pets.empty()) {
            for (const auto& [name, p] : so_far) players_at_end.push_back(p);
        }
        {
            for (const core::PlayerResult& p : players_at_end) {
                Participant part;
                part.name = p.name;
                part.team = p.team;
                if (const auto it = by_name.find(p.name); it != by_name.end() && it->second->entry) {
                    const core::BotProfileEntry& e = *it->second->entry;
                    part.look = e.plans.empty() ? std::string() : e.plans.front().suit;
                    part.gear_tier = gear_tier_of(e);
                }
                part.kills = p.kills;
                part.deaths = p.deaths;
                part.captures = p.captures;
                part.primary_weapon = p.primary_weapon;
                part.weapon_kills = p.weapon_kills;
                part.seconds_alive = p.seconds_alive;
                if (const auto pet = pets.find(p.name); pet != pets.end()) {
                    part.companion = pet->second.kind;
                    part.companion_kills = pet->second.kills;
                    part.companion_deaths = pet->second.deaths;
                    part.companion_seconds = pet->second.seconds;
                }
                out.participants.push_back(std::move(part));
                if (out.detailed) {
                    out.extras.push_back({p.name, p.team, p.points, int(p.headshots), int(p.vehicles_destroyed),
                                          p.best_streak});
                }
            }
        }
    } catch (const std::exception& error) {
        out.outcome = "error";
        out.error = error.what();
    }
    out.wall_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - wall_start).count();
    return out;
}

void record(Db& db, int64_t run, const Outcome& o) {
    db.exec("BEGIN");
    try {
        db.run("INSERT INTO balance_matches (run_id, seed, ended_at, battlefield, map, mode, era, space, team1, team2,"
               " team_size, outcome, winner, tickets1, tickets2, score1, score2, duration, captures, sim_seconds,"
               " wall_seconds, error) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
               {run, int64_t(o.seed), int64_t(std::time(nullptr)), o.battlefield, o.map, o.mode, o.era,
                int64_t(o.space), o.teams[0], o.teams[1], int64_t(o.team_size), o.outcome, int64_t(o.winner),
                o.tickets[0], o.tickets[1], o.scores[0], o.scores[1], o.duration, int64_t(o.captures), o.sim_seconds,
                o.wall_seconds, o.error});
        const int64_t match = db.last_id();
        for (const Participant& p : o.participants) {
            db.run("INSERT INTO balance_participants (match_id, name, team, look, gear_tier, kills, deaths, captures,"
                   " primary_weapon, weapon_kills, seconds_alive, companion, companion_kills, companion_deaths,"
                   " companion_seconds) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
                   {match, p.name, int64_t(p.team), p.look, p.gear_tier, int64_t(p.kills), int64_t(p.deaths),
                    int64_t(p.captures), p.primary_weapon, core::encode_weapon_kills(p.weapon_kills), p.seconds_alive,
                    p.companion, int64_t(p.companion_kills), int64_t(p.companion_deaths), p.companion_seconds});
        }
        if (o.space_monitored) {
            for (int team = 0; team < 2; ++team) {
                const core::SpaceSideTelemetry& t = o.space_sides[size_t(team)];
                db.run("INSERT INTO balance_space (match_id, team, peak_aloft, average_aloft, average_bots_aloft,"
                       " share_aloft, summons, loaner_launches, pads_refused, pad_launches, pad_seconds,"
                       " systems_from_ships, systems_on_foot, systems_other, first_system, player_deaths_aloft,"
                       " player_seconds_aloft) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
                       {match, int64_t(team), int64_t(t.peak_aloft), t.average_aloft, t.average_bots_aloft,
                        t.share_aloft, core::encode_weapon_kills(t.summons), int64_t(t.loaner_launches),
                        int64_t(t.pads_refused), int64_t(t.pad_launches), t.pad_seconds,
                        int64_t(t.systems_from_ships), int64_t(t.systems_on_foot), int64_t(t.systems_other),
                        t.first_system, int64_t(t.player_deaths_aloft), t.player_seconds_aloft});
            }
        }
        if (o.detailed) {
            const auto post_name = [&](int i) {
                return i >= 0 && size_t(i) < o.post_names.size() ? o.post_names[size_t(i)] : std::string("-");
            };
            for (const Outcome::Kill& k : o.kills) {
                db.run("INSERT INTO balance_detail_kills (match_id, t, victim_team, attacker_team, self, weapon,"
                       " victim_vehicle, victim, attacker, vx, vz, vy, ax, az, ay)"
                       " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
                       {match, k.t, int64_t(k.victim_team), int64_t(k.attacker_team), int64_t(k.self), k.weapon,
                        k.victim_vehicle, k.victim, k.attacker, k.victim_at.x, k.victim_at.z, k.victim_at.y,
                        k.attacker_at.x, k.attacker_at.z, k.attacker_at.y});
            }
            for (const Outcome::PostChange& c : o.post_changes) {
                db.run("INSERT INTO balance_detail_posts (match_id, t, post, from_team, to_team) VALUES (?, ?, ?, ?, ?)",
                       {match, c.t, post_name(c.post), int64_t(c.from), int64_t(c.to)});
            }
            for (const Outcome::Sample& s : o.samples) {
                db.run("INSERT INTO balance_detail_timeline (match_id, t, tickets1, tickets2, owners, contested,"
                       " alive1, alive2, alive3, driving1, driving2, driving3)"
                       " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
                       {match, s.t, s.tickets[0], s.tickets[1], s.owners, s.contested, int64_t(s.alive[0]),
                        int64_t(s.alive[1]), int64_t(s.alive[2]), int64_t(s.driving[0]), int64_t(s.driving[1]),
                        int64_t(s.driving[2])});
            }
            for (const Outcome::Spawn& s : o.spawns) {
                db.run("INSERT INTO balance_detail_spawns (match_id, t, team, post, x, z) VALUES (?, ?, ?, ?, ?, ?)",
                       {match, s.t, int64_t(s.team), post_name(s.post), s.at.x, s.at.z});
            }
            for (const auto& [key, use] : o.vehicle_use) {
                db.run("INSERT INTO balance_detail_vehicles (match_id, team, class, seconds, spawned, destroyed)"
                       " VALUES (?, ?, ?, ?, ?, ?)",
                       {match, int64_t(key.first), key.second, use.seconds, int64_t(use.spawned),
                        int64_t(use.destroyed)});
            }
            for (const Outcome::ObjectiveChange& c : o.objectives) {
                db.run("INSERT INTO balance_detail_objectives (match_id, t, name, destroyed) VALUES (?, ?, ?, ?)",
                       {match, c.t, c.name, int64_t(c.destroyed)});
            }
            for (const Outcome::PlayerExtra& p : o.extras) {
                db.run("INSERT INTO balance_detail_players (match_id, name, team, points, headshots,"
                       " vehicles_destroyed, best_streak) VALUES (?, ?, ?, ?, ?, ?, ?)",
                       {match, p.name, int64_t(p.team), int64_t(p.points), int64_t(p.headshots),
                        int64_t(p.vehicles_destroyed), int64_t(p.best_streak)});
            }
        }
        db.exec("COMMIT");
    } catch (...) {
        db.exec("ROLLBACK");
        throw;
    }
}

std::vector<std::string> split(const std::string& text, char by) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t end = std::min(text.find(by, start), text.size());
        if (end > start) out.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return out;
}

int run_command(int argc, char** argv) {
    std::string out_path, hub_path = "hubs/mos_eisley.ini", catalog_path = "items/swg_catalog.ini",
                          bf2_items = "imported_assets/items", label;
    int matches = 10, threads = std::max(1, int(std::thread::hardware_concurrency()) / 2), team_size = 0;
    bool ground = true, space = true;
    std::optional<std::set<core::GameMode>> modes;
    std::vector<std::string> only;
    uint64_t seed = uint64_t(std::time(nullptr));
    double max_minutes = 60, max_wall_minutes = 30;
    bool flag_trace = false, space_trace = false, orbital_trace = false, loadout_trace = false, detail = false;
    std::vector<std::string> battlefield_files;
    double companion_share = 0;
    std::vector<std::string> companion_kinds{"tactical"};
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        const bool has = i + 1 < argc;
        if (arg == "--out" && has) out_path = argv[++i];
        else if (arg == "--hub" && has) hub_path = argv[++i];
        else if (arg == "--catalog" && has) catalog_path = argv[++i];
        else if (arg == "--bf2-items" && has) bf2_items = argv[++i];
        else if (arg == "--label" && has) label = argv[++i];
        else if (arg == "--matches" && has) matches = std::atoi(argv[++i]);
        else if (arg == "--threads" && has) threads = std::atoi(argv[++i]);
        else if (arg == "--team-size" && has) team_size = std::atoi(argv[++i]);
        else if (arg == "--seed" && has) seed = std::strtoull(argv[++i], nullptr, 10);
        else if (arg == "--max-minutes" && has) max_minutes = std::atof(argv[++i]);
        else if (arg == "--max-wall-minutes" && has) max_wall_minutes = std::atof(argv[++i]);
        else if (arg == "--flag-trace") flag_trace = true;
        else if (arg == "--space-trace") space_trace = true;
        else if (arg == "--orbital-trace") orbital_trace = true;
        else if (arg == "--loadout-trace") loadout_trace = true;
        else if (arg == "--detail") detail = true;
        else if (arg == "--companions" && has) companion_share = std::atof(argv[++i]);
        else if (arg == "--companion-kinds" && has) companion_kinds = split(argv[++i], ',');
        else if (arg == "--battlefield" && has) battlefield_files.push_back(argv[++i]);
        else if (arg == "--only" && has) only.push_back(argv[++i]);
        else if (arg == "--ground") space = false;
        else if (arg == "--space") ground = false;
        else if (arg == "--modes" && has) {
            modes.emplace();
            for (const std::string& id : split(argv[++i], ',')) {
                const auto mode = core::parse_game_mode(id);
                if (!mode) {
                    std::cerr << "unknown mode " << id << "\n";
                    return usage();
                }
                modes->insert(*mode);
            }
        } else {
            return usage();
        }
    }
    if (out_path.empty() || matches < 1 || threads < 1 || team_size < 0 || team_size > 64 || max_minutes <= 0 || max_wall_minutes <= 0 ||
        (!ground && !space)) {
        return usage();
    }
    try {
        Db db(out_path);
        core::HubConfig hub = core::load_hub(hub_path);
        core::ItemCatalog catalog;
        catalog.load(catalog_path, bf2_items);
        core::ProfessionBook professions;
        core::SpecialistBook specialists;
        Shared shared;
        shared.roster = core::build_stock_bot_roster();
        shared.catalog = &catalog;
        if (std::filesystem::exists("professions/professions.ini")) {
            professions.load("professions/professions.ini");
            shared.professions = &professions;
            if (std::filesystem::exists("professions/specialists.ini")) {
                specialists.load("professions/specialists.ini");
                shared.specialists = &specialists;
            }
        } else {
            std::cout << "no professions/professions.ini here (run from the game folder): no perks in battle\n";
        }
        shared.team_size = team_size > 0 ? team_size : hub.team_size;
        shared.team_size_forced = team_size > 0;
        shared.max_seconds = max_minutes * 60;
        shared.max_wall_seconds = max_wall_minutes * 60;
        shared.flag_trace = flag_trace;
        shared.space_trace = space_trace;
        shared.orbital_trace = orbital_trace;
        shared.loadout_trace = loadout_trace;
        shared.detail = detail;
        shared.companion_share = std::clamp(companion_share, 0.0, 1.0);
        if (shared.companion_share > 0) {
            if (shared.specialists == nullptr) throw std::runtime_error("--companions needs professions/specialists.ini");
            shared.companion_kinds = swbfo::balance::sim_companion_kinds(specialists, companion_kinds);
            std::erase_if(shared.companion_kinds, [](const core::CompanionTemplate* t) { return !t->tactical(); });
            if (shared.companion_kinds.empty()) throw std::runtime_error("no tactical companion kind in --companion-kinds");
        }
        // --battlefield: these files instead of the hub's (a variant of one
        // battlefield, say); the hub still gives the roster and team size.
        if (!battlefield_files.empty()) {
            hub.battlefields.clear();
            for (const std::string& file : battlefield_files) {
                core::HubBattlefield bf{std::filesystem::path(file).stem().string(), core::load_battlefield(file)};
                bf.path = file;
                hub.battlefields.push_back(std::move(bf));
            }
        }

        // Every battlefield and mode wanted, then that many rounds of them.
        std::vector<Job> combos;
        for (const core::HubBattlefield& bf : hub.battlefields) {
            const bool is_space = bf.field.is_space();
            if ((is_space && !space) || (!is_space && !ground)) continue;
            const std::vector<core::GameMode> offered =
                is_space ? std::vector<core::GameMode>{bf.field.mode} : bf.field.modes;
            for (const core::GameMode mode : offered) {
                if (modes && !modes->contains(mode)) continue;
                const std::string id = core::battlefield_id(bf.id, mode);
                if (!only.empty() && std::none_of(only.begin(), only.end(), [&](const std::string& text) {
                        return id.find(text) != std::string::npos;
                    })) {
                    continue;
                }
                combos.push_back(Job{&bf, mode, 0, 0});
            }
        }
        if (combos.empty()) {
            std::cerr << "no battlefield and mode of " << hub_path << " is wanted\n";
            return 1;
        }
        std::vector<Job> jobs;
        std::mt19937_64 seeds(seed);
        for (int round = 0; round < matches; ++round) {
            for (Job job : combos) {
                job.round = round;
                job.seed = seeds();
                jobs.push_back(job);
            }
        }
        const std::string settings = std::format(
            "hub={} battlefields={} matches={} threads={} team_size={} max_minutes={} max_wall_minutes={} ground={} "
            "space={} only={} modes={} detail={}",
            hub_path,
            [&] {
                std::string s;
                for (const auto& f : battlefield_files) s += (s.empty() ? "" : ",") + f;
                return s;
            }(),
            matches, threads, team_size > 0 ? std::to_string(team_size) : "hub", max_minutes,
            max_wall_minutes, ground, space,
            [&] {
                std::string s;
                for (const auto& o : only) s += (s.empty() ? "" : ",") + o;
                return s;
            }(),
            [&] {
                std::string s;
                if (modes) for (const auto m : *modes) s += (s.empty() ? "" : ",") + std::string(core::game_mode_id(m));
                return s;
            }(),
            detail);
        db.run("INSERT INTO balance_runs (started_at, version, label, seed, settings) VALUES (?, ?, ?, ?, ?)",
               {int64_t(std::time(nullptr)), std::string(core::version()), label, int64_t(seed), settings});
        const int64_t run = db.last_id();
        std::cout << std::format("run {} into {}: {} battlefield/mode pairs x {} = {} battles on {} threads, "
                                 "{} bots a side (seed {})\n",
                                 run, out_path, combos.size(), matches, jobs.size(), threads, shared.team_size, seed)
                  << std::flush;

        std::signal(SIGINT, [](int) { stop_requested = true; });
        std::atomic<size_t> next_job = 0;
        std::atomic<int> done = 0, failed = 0;
        std::mutex db_mutex;
        std::map<std::string, LoadoutTally> loadout_sums;  // --loadout-trace: by side, all battles
        const auto start = std::chrono::steady_clock::now();
        const auto worker = [&] {
            WorldCache worlds;
            for (;;) {
                if (stop_requested) return;
                const size_t index = next_job++;
                if (index >= jobs.size()) return;
                const Outcome o = play(jobs[index], shared, worlds);
                std::lock_guard lock(db_mutex);
                record(db, run, o);
                const int n = ++done;
                if (o.outcome == "error") ++failed;
                const double elapsed =
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                std::string what;
                if (o.outcome == "finished") {
                    what = std::format("{} {:.0f} - {:.0f} {}, {}", o.teams[0],
                                       ticket_mode(o.space, o.mode) ? o.tickets[0] : o.scores[0],
                                       ticket_mode(o.space, o.mode) ? o.tickets[1] : o.scores[1], o.teams[1],
                                       o.winner < 0 ? std::string("draw") : o.teams[size_t(o.winner)] + " won");
                } else {
                    what = o.outcome + (o.error.empty() ? "" : ": " + o.error);
                }
                std::cout << std::format("[{}/{}] {} ({} {}): {}; {:.0f} s played in {:.0f} s; {:.0f} min so far\n",
                                         n, jobs.size(), o.map, o.era, o.mode, what, o.sim_seconds, o.wall_seconds,
                                         elapsed / 60)
                          << (o.flag_trace.empty() ? "" : "    " + o.flag_trace + "\n")
                          << (o.space_trace.empty() ? "" : "    " + o.space_trace + "\n")
                          << (o.orbital_trace.empty() ? "" : "    " + o.orbital_trace + "\n")
                          << (o.loadout_trace.empty() ? "" : "    " + o.loadout_trace + "\n") << std::flush;
                if (loadout_trace && !o.loadout_trace.empty()) {
                    for (size_t team = 0; team < 2; ++team) loadout_sums[o.teams[team]] += o.loadouts[team];
                }
            }
        };
        std::vector<std::thread> pool;
        for (int t = 0; t < std::min<int>(threads, int(jobs.size())); ++t) pool.emplace_back(worker);
        for (auto& t : pool) t.join();
        for (const auto& [side, sum] : loadout_sums) std::cout << std::format("loadouts, {}: {}\n", side, sum.line());
        std::cout << std::format("run {}: {} battles recorded ({} errors){}; `swbfo_balance report {}` sums them up\n",
                                 run, done.load(), failed.load(), stop_requested ? ", stopped early" : "", out_path);
        return failed == done && done > 0 ? 1 : 0;
    } catch (const std::exception& error) {
        std::cerr << "swbfo_balance: " << error.what() << "\n";
        return 1;
    }
}

// --- The report ----------------------------------------------------------

struct MatchRow {
    int64_t id = 0;
    std::string battlefield, map, mode, era, outcome;
    bool space = false;
    std::array<std::string, 2> teams;
    int winner = -1;
    std::array<double, 2> tickets{}, scores{};
    double duration = 0;
    std::vector<Participant> participants;
};

// A 95% Wilson interval on a proportion.
std::pair<double, double> wilson(int wins, int n) {
    if (n <= 0) return {0, 1};
    constexpr double z = 1.959964;
    const double p = double(wins) / n;
    const double d = 1 + z * z / n;
    const double c = (p + z * z / (2.0 * n)) / d;
    const double h = z * std::sqrt(p * (1 - p) / n + z * z / (4.0 * n * n)) / d;
    return {std::max(0.0, c - h), std::min(1.0, c + h)};
}

// Sides in the order the hub lists them, so a matchup always reads the same way round.
int side_rank(const std::string& name) {
    static const std::array<const char*, 4> order{"rebellion", "empire", "republic", "separatists"};
    std::string lower;
    for (const char c : name) lower += char(std::tolower(uint8_t(c)));
    for (size_t i = 0; i < order.size(); ++i) {
        if (lower.find(order[i]) != std::string::npos) return int(i);
    }
    return 99;
}

// Wins for the matchup's first side (A) and second (B).
struct Tally {
    int a = 0, b = 0, draws = 0;
    double margin = 0;  // A's lead at the end, summed: tickets (ticket_mode) or score
    double duration = 0;
    int n() const { return a + b + draws; }
    void add(const MatchRow& m, bool flipped) {
        const int win = m.winner < 0 ? -1 : (flipped ? 1 - m.winner : m.winner);
        if (win < 0) ++draws;
        else if (win == 0) ++a;
        else ++b;
        const std::array<double, 2>& v = ticket_mode(m.space, m.mode) ? m.tickets : m.scores;
        margin += flipped ? v[1] - v[0] : v[0] - v[1];
        duration += m.duration;
    }
    std::string line() const {
        const int decisive = a + b;
        const auto [lo, hi] = wilson(a, decisive);
        const double rate = decisive > 0 ? double(a) / decisive : 0.5;
        std::string verdict = "even";
        if (decisive >= 1 && lo > 0.5) verdict = "favours A";
        else if (decisive >= 1 && hi < 0.5) verdict = "favours B";
        return std::format("{:4} battles  A {:5.1f}% [{:4.1f}-{:4.1f}]  {:3}-{:3}-{:2}  margin {:+6.1f}  {:4.0f} s  {}",
                           n(), rate * 100, lo * 100, hi * 100, a, b, draws, n() ? margin / n() : 0.0,
                           n() ? duration / n() : 0.0, verdict);
    }
};

struct SideStats {
    int bots = 0, kills = 0, deaths = 0;
    double gear = 0;
    std::map<std::string, std::array<int, 3>> looks;    // look -> fielded, kills, deaths
    std::map<std::string, std::array<int, 2>> weapons;  // weapon -> kills, carried
};

// `companions-report`: the --companions runs' companions by kind, against
// the soldiers' own rates in the same battles. A companion's kills a minute
// out and its seconds out a fall set beside a soldier's kills a minute alive
// and seconds alive a death: how fast it kills, and how fast it's killed.
// Run from the game folder, it sums the kinds by group too (creature or
// droid, its role, melee or ranged: professions/specialists.ini's).
int companions_report_command(int argc, char** argv) {
    if (argc < 3) return usage();
    const std::string path = argv[2];
    std::vector<int64_t> runs;
    for (int i = 3; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--run" && i + 1 < argc) runs.push_back(std::atoll(argv[++i]));
        else return usage();
    }
    if (!std::filesystem::exists(path)) {
        std::cerr << "swbfo_balance: no " << path << "\n";
        return 1;
    }
    try {
        Db db(path);
        std::string where = " WHERE m.space = 0";
        for (size_t i = 0; i < runs.size(); ++i) where += (i == 0 ? " AND m.run_id IN (" : ", ") + std::to_string(runs[i]);
        if (!runs.empty()) where += ")";
        struct Sum {
            int64_t n = 0, kills = 0, deaths = 0, pet_kills = 0, pet_deaths = 0;
            double alive = 0, out = 0;
        };
        Sum without, with;
        std::map<std::string, Sum> kinds;
        db.query(("SELECT p.companion, p.kills, p.deaths, p.seconds_alive, p.companion_kills, p.companion_deaths,"
                  " p.companion_seconds FROM balance_participants p JOIN balance_matches m ON m.id = p.match_id" +
                  where).c_str(),
                 {}, [&](sqlite3_stmt* st) {
                     const auto* c = reinterpret_cast<const char*>(sqlite3_column_text(st, 0));
                     const std::string kind = c != nullptr ? c : "";
                     Sum s;
                     s.n = 1;
                     s.kills = sqlite3_column_int64(st, 1);
                     s.deaths = sqlite3_column_int64(st, 2);
                     s.alive = sqlite3_column_double(st, 3);
                     s.pet_kills = sqlite3_column_int64(st, 4);
                     s.pet_deaths = sqlite3_column_int64(st, 5);
                     s.out = sqlite3_column_double(st, 6);
                     const auto add = [&](Sum& t) {
                         t.n += s.n;
                         t.kills += s.kills;
                         t.deaths += s.deaths;
                         t.alive += s.alive;
                         t.pet_kills += s.pet_kills;
                         t.pet_deaths += s.pet_deaths;
                         t.out += s.out;
                     };
                     if (kind.empty()) {
                         add(without);
                     } else {
                         add(with);
                         add(kinds[kind]);
                     }
                 });
        const auto per_min = [](double n, double seconds) { return seconds > 0 ? 60 * n / seconds : 0.0; };
        const auto per_fall = [](double seconds, int64_t falls) { return seconds / double(std::max<int64_t>(1, falls)); };
        const auto kd = [](int64_t k, int64_t d) { return double(k) / double(std::max<int64_t>(1, d)); };
        std::cout << std::format("Ground battles' soldiers: {} without a companion, {} with one\n", without.n, with.n);
        std::cout << std::format("  without: K/D {:.2f}, {:.2f} kills a minute alive, {:.0f} s alive a death\n",
                                 kd(without.kills, without.deaths), per_min(double(without.kills), without.alive),
                                 per_fall(without.alive, without.deaths));
        std::cout << std::format("  with:    K/D {:.2f} (its own {:.2f}), {:.2f} kills a minute alive (its own {:.2f}), "
                                 "{:.0f} s alive a death\n",
                                 kd(with.kills, with.deaths), kd(with.kills - with.pet_kills, with.deaths),
                                 per_min(double(with.kills), with.alive), per_min(double(with.kills - with.pet_kills), with.alive),
                                 per_fall(with.alive, with.deaths));
        std::cout << std::format("  companions: {:.2f} kills a minute out, {:.0f} s out a fall, out {:.0f}% of their "
                                 "owners' time alive\n",
                                 per_min(double(with.pet_kills), with.out), per_fall(with.out, with.pet_deaths),
                                 with.alive > 0 ? 100 * with.out / with.alive : 0.0);
        const double soldier_rate = per_min(double(without.kills), without.alive);
        const double soldier_life = per_fall(without.alive, without.deaths);
        const auto line = [&](const std::string& label, const Sum& s) {
            const double rate = per_min(double(s.pet_kills), s.out);
            const double life = per_fall(s.out, s.pet_deaths);
            std::cout << std::format("  {:<26} {:>4} | {:>5.2f} ({:.2f}) | {:>5.2f} (x{:.2f}) | {:>5.0f} (x{:.2f}) | {:>3.0f}%\n",
                                     label, s.n, kd(s.kills, s.deaths), kd(s.kills - s.pet_kills, s.deaths), rate,
                                     soldier_rate > 0 ? rate / soldier_rate : 0.0, life,
                                     soldier_life > 0 ? life / soldier_life : 0.0,
                                     s.kills > 0 ? 100.0 * double(s.pet_kills) / double(s.kills) : 0.0);
        };
        const char* columns = " owners | K/D (theirs alone) | the companion's kills a minute out (x a soldier's a"
                              " minute alive) | its seconds out a fall (x a soldier's alive a death) | its share of"
                              " its owners' kills\n";
        if (std::filesystem::exists("professions/specialists.ini")) {
            core::SpecialistBook book;
            book.load("professions/specialists.ini");
            std::map<std::string, Sum> groups;
            for (const auto& [kind, s] : kinds) {
                const core::CompanionTemplate* t = book.companion(kind);
                std::string group = "unknown";
                if (t != nullptr) {
                    group = std::format("{} {}{}", core::companion_kind_name(t->kind), core::companion_role_name(t->role),
                                        t->role != core::CompanionRole::combat ? "" : t->attack_range > 5 ? " ranged" : " melee");
                }
                Sum& g = groups[group];
                g.n += s.n;
                g.kills += s.kills;
                g.deaths += s.deaths;
                g.alive += s.alive;
                g.pet_kills += s.pet_kills;
                g.pet_deaths += s.pet_deaths;
                g.out += s.out;
            }
            std::cout << "\nBy group:" << columns;
            for (const auto& [group, s] : groups) line(group, s);
        }
        std::cout << "\nBy kind:" << columns;
        std::vector<std::pair<std::string, Sum>> sorted(kinds.begin(), kinds.end());
        std::sort(sorted.begin(), sorted.end(), [&](const auto& a, const auto& b) {
            return per_min(double(a.second.pet_kills), a.second.out) > per_min(double(b.second.pet_kills), b.second.out);
        });
        for (const auto& [kind, s] : sorted) line(kind, s);
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
    return 0;
}

int report_command(int argc, char** argv) {
    if (argc < 3) return usage();
    const std::string path = argv[2];
    std::vector<int64_t> runs;
    int min_battles = 5;
    for (int i = 3; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--run" && i + 1 < argc) runs.push_back(std::atoll(argv[++i]));
        else if (arg == "--min" && i + 1 < argc) min_battles = std::max(1, std::atoi(argv[++i]));
        else return usage();
    }
    if (!std::filesystem::exists(path)) {
        std::cerr << "swbfo_balance: no " << path << "\n";
        return 1;
    }
    try {
        Db db(path);
        std::string where;
        for (const int64_t r : runs) where += (where.empty() ? " WHERE run_id IN (" : ", ") + std::to_string(r);
        if (!where.empty()) where += ")";
        std::map<int64_t, MatchRow> matches;
        int timeouts = 0, errors = 0, slows = 0;
        std::map<std::string, int> slow_maps;
        std::map<std::string, int> error_texts;
        std::map<std::string, std::array<int, 3>> stalemates;  // map (mode) -> first side ahead, second, level
        std::map<std::string, std::array<std::string, 2>> stalemate_sides;
        double sim = 0, wall = 0;
        db.query(("SELECT id, battlefield, map, mode, era, space, team1, team2, outcome, winner, tickets1, tickets2,"
                  " score1, score2, duration, sim_seconds, wall_seconds, error FROM balance_matches" + where)
                     .c_str(),
                 {}, [&](sqlite3_stmt* s) {
                     MatchRow m;
                     m.id = sqlite3_column_int64(s, 0);
                     m.battlefield = text_at(s, 1);
                     m.map = text_at(s, 2);
                     m.mode = text_at(s, 3);
                     m.era = text_at(s, 4);
                     m.space = sqlite3_column_int(s, 5) != 0;
                     m.teams = {text_at(s, 6), text_at(s, 7)};
                     m.outcome = text_at(s, 8);
                     m.winner = sqlite3_column_int(s, 9);
                     m.tickets = {sqlite3_column_double(s, 10), sqlite3_column_double(s, 11)};
                     m.scores = {sqlite3_column_double(s, 12), sqlite3_column_double(s, 13)};
                     m.duration = sqlite3_column_double(s, 14);
                     sim += sqlite3_column_double(s, 15);
                     wall += sqlite3_column_double(s, 16);
                     if (m.outcome == "slow") {
                         ++slows;
                         ++slow_maps[std::format("{} ({})", m.map, m.mode)];
                     }
                     if (m.outcome == "timeout") {
                         ++timeouts;
                         // A stalemate, by map: how often, and who was ahead.
                         const auto& v = ticket_mode(m.space, m.mode) ? m.tickets : m.scores;
                         const std::string key = std::format("{} ({})", m.map, m.mode);
                         ++stalemates[key][v[0] > v[1] ? 0 : v[1] > v[0] ? 1 : 2];
                         stalemate_sides[key] = m.teams;
                     }
                     if (m.outcome == "error") {
                         ++errors;
                         ++error_texts[m.battlefield + ": " + text_at(s, 17)];
                     }
                     if (m.outcome == "finished") matches[m.id] = std::move(m);
                 });
        db.query("SELECT match_id, team, look, gear_tier, kills, deaths, primary_weapon, weapon_kills"
                 " FROM balance_participants",
                 {}, [&](sqlite3_stmt* s) {
                     const auto it = matches.find(sqlite3_column_int64(s, 0));
                     if (it == matches.end()) return;
                     Participant p;
                     p.team = sqlite3_column_int(s, 1);
                     p.look = text_at(s, 2);
                     p.gear_tier = sqlite3_column_double(s, 3);
                     p.kills = sqlite3_column_int(s, 4);
                     p.deaths = sqlite3_column_int(s, 5);
                     p.primary_weapon = text_at(s, 6);
                     p.weapon_kills = core::decode_weapon_kills(text_at(s, 7));
                     it->second.participants.push_back(std::move(p));
                 });

        std::cout << std::format("Balance report: {} battles finished, {} timed out, {} too slow, {} failed; {:.1f} h "
                                 "played in {:.1f} h{}\n",
                                 matches.size(), timeouts, slows, errors, sim / 3600, wall / 3600,
                                 runs.empty() ? std::string(" (every run)") : "");
        for (const auto& [text, n] : error_texts) std::cout << std::format("  failed x{}: {}\n", n, text);
        if (!slow_maps.empty()) {
            std::cout << "Too slow to play (the bots' thinking bogged down):\n";
            for (const auto& [map, n] : slow_maps) std::cout << std::format("  {:<30} {:3} times\n", map, n);
        }
        if (!stalemates.empty()) {
            std::cout << "Timed out (no winner in the time allowed), and who was ahead then:\n";
            for (const auto& [map, t] : stalemates) {
                const auto& sides = stalemate_sides[map];
                std::cout << std::format("  {:<30} {:3} times: {} ahead {}, {} ahead {}, level {}\n", map,
                                         t[0] + t[1] + t[2], sides[0], t[0], sides[1], t[1], t[2]);
            }
        }

        // Matchups: each pair of sides, ground and space apart.
        struct Matchup {
            std::string a, b;
            bool space = false;
            Tally all;
            std::map<std::string, Tally> modes;
            std::map<std::string, Tally> maps;  // "map (mode)"
            std::array<SideStats, 2> sides;
            double gear_gap_a_wins = 0, gear_gap_b_wins = 0;  // A's average gear tier minus B's, summed
        };
        std::map<std::tuple<int, int, bool>, Matchup> matchups;
        for (const auto& [id, m] : matches) {
            const bool flipped = side_rank(m.teams[0]) > side_rank(m.teams[1]);
            const std::string& a = m.teams[flipped ? 1 : 0];
            const std::string& b = m.teams[flipped ? 0 : 1];
            Matchup& mu = matchups[{side_rank(a), side_rank(b), m.space}];
            mu.a = a;
            mu.b = b;
            mu.space = m.space;
            mu.all.add(m, flipped);
            mu.modes[m.mode].add(m, flipped);
            mu.maps[std::format("{} ({})", m.map, m.mode)].add(m, flipped);
            std::array<double, 2> gear{};
            std::array<int, 2> count{};
            for (const Participant& p : m.participants) {
                if (p.team < 0 || p.team > 1) continue;
                const size_t side = size_t(flipped ? 1 - p.team : p.team);
                SideStats& s = mu.sides[side];
                ++s.bots;
                s.kills += p.kills;
                s.deaths += p.deaths;
                s.gear += p.gear_tier;
                gear[side] += p.gear_tier;
                ++count[side];
                auto& look = s.looks[p.look.empty() ? "(none)" : p.look];
                ++look[0];
                look[1] += p.kills;
                look[2] += p.deaths;
                if (!p.primary_weapon.empty()) ++s.weapons[p.primary_weapon][1];
                for (const auto& [weapon, kills] : p.weapon_kills) s.weapons[weapon][0] += kills;
            }
            if (count[0] > 0 && count[1] > 0 && m.winner >= 0) {
                const double gap = gear[0] / count[0] - gear[1] / count[1];
                const int win = flipped ? 1 - m.winner : m.winner;
                (win == 0 ? mu.gear_gap_a_wins : mu.gear_gap_b_wins) += gap;
            }
        }
        if (matchups.empty()) {
            std::cout << "\nNo finished battles yet.\n";
            return 0;
        }
        std::cout << "\nA's win rate is over decisive battles, with its 95% interval; \"even\" means the interval\n"
                     "holds 50%. Margin: A's lead at the end in tickets (Conquest, Orbital Assault) or score (other modes).\n";
        for (const auto& [key, mu] : matchups) {
            std::cout << std::format("\n=== {} (A) vs {} (B), {} ===\n", mu.a, mu.b, mu.space ? "space" : "ground");
            std::cout << "  all           " << mu.all.line() << "\n";
            for (const auto& [mode, t] : mu.modes) std::cout << std::format("  {:<13} {}\n", mode, t.line());
            std::cout << "  by map:\n";
            int hidden = 0;
            for (const auto& [map, t] : mu.maps) {
                if (t.n() < min_battles) {
                    ++hidden;
                    continue;
                }
                std::cout << std::format("    {:<30} {}\n", map, t.line());
            }
            if (hidden > 0) std::cout << std::format("    ({} more with under {} battles)\n", hidden, min_battles);
            for (size_t side = 0; side < 2; ++side) {
                const SideStats& s = mu.sides[side];
                std::cout << std::format("  {} ({}): K/D {:.2f}, {:.2f} kills a bot a battle, gear tier {:.3f}\n",
                                         side == 0 ? mu.a : mu.b, side == 0 ? "A" : "B",
                                         s.deaths ? double(s.kills) / s.deaths : double(s.kills),
                                         s.bots ? double(s.kills) / s.bots : 0.0, s.bots ? s.gear / s.bots : 0.0);
                std::vector<std::pair<std::string, std::array<int, 3>>> looks(s.looks.begin(), s.looks.end());
                std::sort(looks.begin(), looks.end(), [](const auto& x, const auto& y) { return x.second[0] > y.second[0]; });
                std::cout << "    looks (fielded, K/D):";
                for (size_t i = 0; i < looks.size(); ++i) {
                    const auto& [look, v] = looks[i];
                    std::cout << std::format("{}{} {} {:.2f}", i ? ", " : " ", look, v[0],
                                             v[2] ? double(v[1]) / v[2] : double(v[1]));
                }
                std::vector<std::pair<std::string, std::array<int, 2>>> weapons(s.weapons.begin(), s.weapons.end());
                std::sort(weapons.begin(), weapons.end(), [](const auto& x, const auto& y) { return x.second[0] > y.second[0]; });
                std::cout << "\n    weapons and vehicles (kills, kills a carrier):";
                for (size_t i = 0; i < weapons.size() && i < 20; ++i) {
                    const auto& [weapon, v] = weapons[i];
                    std::cout << std::format("{}{} {}", i ? ", " : " ", weapon, v[0]);
                    if (v[1] > 0) std::cout << std::format(" ({:.2f})", double(v[0]) / v[1]);
                }
                std::cout << "\n";
            }
            if (mu.all.a > 0 && mu.all.b > 0) {
                std::cout << std::format("  gear: A's tier minus B's averages {:+.4f} when A won, {:+.4f} when B won\n",
                                         mu.gear_gap_a_wins / mu.all.a, mu.gear_gap_b_wins / mu.all.b);
            }
        }

        // The space battles watched (docs/SHIPS.md; runs since the ships
        // overhaul): the server's own summary of them.
        std::map<int64_t, core::MatchTelemetry> watched;
        db.query("SELECT match_id, team, peak_aloft, average_aloft, average_bots_aloft, share_aloft, summons,"
                 " loaner_launches, pads_refused, pad_launches, pad_seconds, systems_from_ships, systems_on_foot,"
                 " systems_other, first_system, player_deaths_aloft, player_seconds_aloft FROM balance_space",
                 {}, [&](sqlite3_stmt* s) {
                     const int64_t id = sqlite3_column_int64(s, 0);
                     const auto it = matches.find(id);
                     const int team = sqlite3_column_int(s, 1);
                     if (it == matches.end() || team < 0 || team > 1) return;
                     core::MatchTelemetry& m = watched[id];
                     m.space = true;
                     m.space_monitored = true;
                     m.teams = it->second.teams;
                     m.winner = it->second.winner;
                     m.duration = it->second.duration;
                     core::SpaceSideTelemetry& t = m.space_sides[size_t(team)];
                     t.peak_aloft = uint16_t(sqlite3_column_int(s, 2));
                     t.average_aloft = sqlite3_column_double(s, 3);
                     t.average_bots_aloft = sqlite3_column_double(s, 4);
                     t.share_aloft = sqlite3_column_double(s, 5);
                     t.summons = core::decode_weapon_kills(text_at(s, 6));
                     t.loaner_launches = uint16_t(sqlite3_column_int(s, 7));
                     t.pads_refused = uint16_t(sqlite3_column_int(s, 8));
                     t.pad_launches = uint16_t(sqlite3_column_int(s, 9));
                     t.pad_seconds = sqlite3_column_double(s, 10);
                     t.systems_from_ships = uint16_t(sqlite3_column_int(s, 11));
                     t.systems_on_foot = uint16_t(sqlite3_column_int(s, 12));
                     t.systems_other = uint16_t(sqlite3_column_int(s, 13));
                     t.first_system = sqlite3_column_double(s, 14);
                     t.player_deaths_aloft = uint16_t(sqlite3_column_int(s, 15));
                     t.player_seconds_aloft = sqlite3_column_double(s, 16);
                 });
        if (!watched.empty()) {
            std::vector<core::MatchTelemetry> list;
            for (auto& [id, m] : watched) list.push_back(std::move(m));
            std::cout << "\n" << core::format_space_report(core::summarize_telemetry(list));
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "swbfo_balance: " << error.what() << "\n";
        return 1;
    }
}

// `flags [--hub <file>]`: every flag map the hub queues (each map file once),
// whether a soldier can do what the mode asks, by the server's rules: take
// each flag where it comes to rest (GameServer drops it onto the floor under
// it, up to 10 m; Conquest's pickup reaches 2.5 m up or down), and reach
// each capture region (DeathRegion::touches) standing on the floor under its
// middle, as far off it as a bot carrying a flag stops (0.1 m). And the
// bots' routes (NavGrid, as they find them): from each side's spawn posts
// to each flag, and from the flag to where that side scores.
int flags_command(int argc, char** argv) {
    std::string hub_path = "hubs/mos_eisley.ini";
    for (int i = 2; i < argc; ++i) {
        if (std::string(argv[i]) == "--hub" && i + 1 < argc) hub_path = argv[++i];
        else return usage();
    }
    try {
        const core::HubConfig hub = core::load_hub(hub_path);
        WorldCache worlds;
        std::set<std::string> seen;
        int bad = 0;
        for (const core::HubBattlefield& bf : hub.battlefields) {
            for (const core::GameMode mode : bf.field.modes) {
                if (mode != core::GameMode::ctf && mode != core::GameMode::one_flag) continue;
                const core::Battlefield field = core::load_battlefield(bf.path, mode);
                if (!seen.insert(field.name + "|" + std::string(core::game_mode_id(mode))).second) continue;
                const auto world = worlds.get(bf.id, field);
                std::cout << std::format("{} ({})\n", field.name, core::game_mode_id(mode));
                const core::NavGrid nav(*world, field);
                // Where a route from `from` to `to` ends up: how far short of `to`.
                const auto short_of = [&](core::Vec3 from, core::Vec3 to) {
                    const auto path = nav.find_path(from, to);
                    if (path.empty()) return 1e9;
                    return std::hypot(path.back().x - to.x, path.back().z - to.z) +
                           std::max(0.0, std::abs(path.back().y - to.y) - 2.5);
                };
                const auto floor_under = [&](core::Vec3 top) {
                    return world->ground_at(top.x, top.z, top.y, 0.0).height;
                };
                for (const core::Flag& flag : field.flags) {
                    const double ground = world->ground_at(flag.home.x, flag.home.z, flag.home.y, 0.5).height;
                    const double rests =
                        ground < flag.home.y && flag.home.y - ground <= 10 ? ground : flag.home.y;
                    const double under = floor_under(core::Vec3{flag.home.x, rests + 0.5, flag.home.z});
                    const bool ok = std::abs(under - rests) <= 2.5;
                    bad += !ok;
                    std::cout << std::format("  flag {:>2}: at {:.1f} {:.1f} {:.1f}, rests at {:.1f}{}\n", flag.owner,
                                             flag.home.x, flag.home.y, flag.home.z, rests,
                                             ok ? "" : "  <- out of reach");
                    const core::Vec3 at{flag.home.x, rests, flag.home.z};
                    // Who goes for it (both sides for the neutral one) from their spawns,
                    // and from it to where they score.
                    for (int team = 0; team < 2; ++team) {
                        if (flag.owner == team) continue;
                        double from_spawn = 1e9;
                        for (const core::CommandPost& post : field.posts) {
                            if (post.owner != team) continue;
                            core::Vec3 spawn = post.spawn_points.empty() ? post.position : post.spawn_points.front();
                            if (!post.spawn_heights || post.spawn_points.empty()) {
                                spawn.y = world->ground_at(spawn.x, spawn.z, 1e4, 0.0).height;
                            }
                            from_spawn = std::min(from_spawn, short_of(spawn, at));
                        }
                        // Home: where the route ends, standing there, reaching into
                        // the region (its middle can hang metres over the floor).
                        double home = 1e9;
                        for (const core::FlagCapture& c : field.flag_captures) {
                            if (c.team != team) continue;
                            const auto path = nav.find_path(at, c.where.center);
                            if (path.empty()) continue;
                            home = std::min(home, c.where.touches(path.back(), core::flag_carrier_radius,
                                                                  core::flag_carrier_height)
                                                      ? 0.0
                                                      : std::hypot(path.back().x - c.where.center.x,
                                                                   path.back().z - c.where.center.z));
                        }
                        const bool routes = from_spawn <= 3 && home <= 3;
                        bad += !routes;
                        std::cout << std::format("    team {}: a route from its spawns ends {:.1f} m short of it, "
                                                 "from it home {:.1f} m short{}\n",
                                                 team + 1, from_spawn, home, routes ? "" : "  <- no way");
                    }
                }
                for (const core::FlagCapture& capture : field.flag_captures) {
                    const core::DeathRegion& r = capture.where;
                    const double ground = floor_under(r.center + core::Vec3{0, std::abs(r.size.y), 0});
                    bool ok = true;  // from whichever way it comes
                    for (const auto& [dx, dz] : {std::pair{0.1, 0.0}, {-0.1, 0.0}, {0.0, 0.1}, {0.0, -0.1}}) {
                        ok = ok && r.touches(core::Vec3{r.center.x + dx, ground, r.center.z + dz},
                                             core::flag_carrier_radius, core::flag_carrier_height);
                    }
                    bad += !ok;
                    std::cout << std::format("  capture team {}: at {:.1f} {:.1f} {:.1f}, size {:.2f} {:.2f} {:.2f}, "
                                             "ground {:.1f}{}\n",
                                             capture.team + 1, r.center.x, r.center.y, r.center.z, r.size.x, r.size.y,
                                             r.size.z, ground, ok ? "" : "  <- can't stand in it");
                }
            }
        }
        std::cout << (bad == 0 ? "every flag and capture region can be reached\n"
                               : std::format("{} flags or capture regions can't be\n", bad));
        return bad == 0 ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << "swbfo_balance: " << error.what() << "\n";
        return 1;
    }
}

}  // namespace

// `hangars`: from each space battlefield's fighter spawns (5 m up: taken
// off), how far a ship flies clear each way (16 headings from the spawn's,
// at each slope), and whether it's in a landing region there: how a bot's
// ship finds its way out (Bot::ride).
int hangars_command(int argc, char** argv) {
    std::string hub_path = "hubs/mos_eisley.ini";
    for (int i = 2; i < argc; ++i) {
        if (std::string(argv[i]) == "--hub" && i + 1 < argc) hub_path = argv[++i];
        else return usage();
    }
    try {
        const core::HubConfig hub = core::load_hub(hub_path);
        WorldCache worlds;
        for (const core::HubBattlefield& bf : hub.battlefields) {
            const core::Battlefield& field = bf.field;
            if (!field.is_space()) continue;
            const auto world = worlds.get(bf.id, field);
            std::cout << field.name << "\n";
            for (const core::VehicleSpawn& spawn : field.vehicle_spawns) {
                const int cls = spawn.vehicle[0] >= 0 ? spawn.vehicle[0] : spawn.vehicle[1];
                if (cls < 0 || size_t(cls) >= field.vehicles.size() ||
                    field.vehicles[size_t(cls)].kind != core::VehicleKind::flyer) {
                    continue;
                }
                const core::Vec3 at = spawn.position + core::Vec3{0, 5, 0};
                std::cout << std::format("  {} at {:.0f} {:.0f} {:.0f}{}:", spawn.name, at.x, at.y, at.z,
                                         field.in_landing_region(at) ? " (in a hangar)" : "");
                for (const double slope : {0.5, 0.0, -0.5, -1.0, -1.4, -1.57}) {
                    double best = -1, best_turn = 0;
                    for (int k = 0; k < 16; ++k) {
                        const double turn = k * (std::numbers::pi / 8);
                        const core::Vec3 dir = core::aim_direction(spawn.yaw + turn, slope);
                        const auto hit = world->raycast_hit(at, at + dir * 300.0, core::blocks_vehicles);
                        const double clear = hit ? hit->t * 300 : 300;
                        if (clear > best) {
                            best = clear;
                            best_turn = turn;
                        }
                    }
                    std::cout << std::format(" slope {:+.1f}: {:.0f} m at {:+.0f} deg;", slope, best,
                                             best_turn * 180 / std::numbers::pi);
                }
                std::cout << "\n";
            }
            // From each side's spawn points, how near a route comes to its
            // fighters (bots walk to them): the average and the worst.
            const core::NavGrid nav(*world, field);
            for (const core::CommandPost& post : field.posts) {
                if (post.owner != 0 && post.owner != 1) continue;
                double worst = 0, sum = 0;
                int routes = 0;
                for (const core::Vec3& from : post.spawn_points) {
                    for (const core::VehicleSpawn& spawn : field.vehicle_spawns) {
                        const int cls = spawn.vehicle[size_t(post.owner)];
                        if (cls < 0 || field.vehicles[size_t(cls)].kind != core::VehicleKind::flyer) continue;
                        const auto path = nav.find_path(from, spawn.position);
                        const double short_of = path.empty() ? 1e4
                                                             : std::hypot(path.back().x - spawn.position.x,
                                                                          path.back().z - spawn.position.z);
                        worst = std::max(worst, short_of);
                        sum += short_of;
                        ++routes;
                    }
                }
                std::cout << std::format("  {} ({}): {} routes from its spawn points to its fighters end {:.0f} m "
                                         "short on average, {:.0f} m at worst (10000: none)\n",
                                         post.name, field.teams[size_t(post.owner)].name, routes,
                                         sum / std::max(1, routes), worst);
            }
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
    return 0;
}

// `posts [--hub <file>] [--only <text>]...`: on every conquest map the hub
// queues, the bots' routes (NavGrid, as they find them) from each side's
// first spawn point at each post it starts with to every post: how far
// short of it a route ends, and how many metres of it run through a death
// or damage region (Battlefield::harmful, at its feet as it walks it). A
// route that ends short leaves a bot walking straight at the post from
// there (Bot::steer), into whatever lies between.
int posts_command(int argc, char** argv) {
    std::string hub_path = "hubs/mos_eisley.ini";
    std::vector<std::string> only;
    for (int i = 2; i < argc; ++i) {
        if (std::string(argv[i]) == "--hub" && i + 1 < argc) hub_path = argv[++i];
        else if (std::string(argv[i]) == "--only" && i + 1 < argc) only.push_back(argv[++i]);
        else return usage();
    }
    try {
        const core::HubConfig hub = core::load_hub(hub_path);
        WorldCache worlds;
        int bad = 0;
        for (const core::HubBattlefield& bf : hub.battlefields) {
            if (!only.empty() && std::none_of(only.begin(), only.end(), [&](const std::string& o) {
                    return bf.id.find(o) != std::string::npos;
                })) {
                continue;
            }
            if (bf.field.is_space() ||
                std::find(bf.field.modes.begin(), bf.field.modes.end(), core::GameMode::conquest) ==
                    bf.field.modes.end()) {
                continue;
            }
            const core::Battlefield field = core::load_battlefield(bf.path, core::GameMode::conquest);
            const auto world = worlds.get(bf.id, field);
            const core::NavGrid nav(*world, field);
            std::cout << std::format("{} ({})\n", field.name, bf.id);
            const auto stand = [&](core::Vec3 at, bool heights) {
                if (!heights) at.y = world->ground_at(at.x, at.z, 1e4, 0.0).height;
                return at;
            };
            for (const core::CommandPost& from_post : field.posts) {
                if (from_post.owner != 0 && from_post.owner != 1) continue;
                const core::Vec3 from = from_post.spawn_points.empty()
                                            ? stand(from_post.position, false)
                                            : stand(from_post.spawn_points.front(), from_post.spawn_heights);
                for (const core::CommandPost& to_post : field.posts) {
                    if (&to_post == &from_post || !to_post.capturable) continue;
                    core::Vec3 to = to_post.position;
                    to.y = to_post.console ? world->ground_at(to.x, to.z, to_post.console->y + 1.0, 0.0).height
                                           : world->ground_at(to.x, to.z, 1e4, 0.0).height;
                    const auto path = nav.find_path(from, to);
                    const double short_of =
                        path.empty() ? 1e4 : std::hypot(path.back().x - to.x, path.back().z - to.z);
                    double harm = 0;
                    core::Vec3 last = from;
                    for (const core::Vec3& corner : path) {
                        const double length = std::hypot(corner.x - last.x, corner.z - last.z);
                        const int steps = std::max(1, int(length / 0.5));
                        for (int k = 1; k <= steps; ++k) {
                            const core::Vec3 p = last + (corner - last) * (double(k) / steps);
                            if (field.harmful(p)) harm += length / steps;
                        }
                        last = corner;
                    }
                    const bool ok = short_of <= 3 && harm == 0;
                    bad += !ok;
                    std::cout << std::format("  {} from {} to {}: ends {:.1f} m short, {:.1f} m in harm{}\n",
                                             field.teams[size_t(from_post.owner)].name, from_post.shown_name(),
                                             to_post.shown_name(), short_of, harm, ok ? "" : "  <-");
                }
            }
        }
        std::cout << std::format("{} routes short or through harm\n", bad);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
}

// The open world (balance_hunt.cpp).
int hunt_command(int argc, char** argv);
int hunt_report_command(int argc, char** argv);

int main(int argc, char** argv) {
    if (argc >= 2 && std::string(argv[1]) == "hunt") return hunt_command(argc, argv);
    if (argc >= 2 && std::string(argv[1]) == "hunt-report") return hunt_report_command(argc, argv);
    if (argc >= 2 && std::string(argv[1]) == "posts") return posts_command(argc, argv);
    if (argc >= 2 && std::string(argv[1]) == "hangars") return hangars_command(argc, argv);
    if (argc >= 2 && std::string(argv[1]) == "flags") return flags_command(argc, argv);
    if (argc >= 2 && std::string(argv[1]) == "run") return run_command(argc, argv);
    if (argc >= 2 && std::string(argv[1]) == "report") return report_command(argc, argv);
    if (argc >= 2 && std::string(argv[1]) == "companions-report") return companions_report_command(argc, argv);
    return usage();
}
