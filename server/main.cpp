// Standalone game server: core/ only, no Godot.
//
//   swbfo_server [--bake <prefix>] [--db <file>] [--port 7777] [--spawn <swg_x> <swg_z>] [--seconds <n>]
//              [--building <file.collision> <swg_x> <swg_y> <swg_z> <yaw_degrees>]... [--loadout <file.ini>]
//              [--battlefield <file.ini>] [--bots <n>] [--hub <file.ini>]
//
// <prefix> names a terrain bake (swgtool bake-terrain, or bf2tool export-map;
// a battlefield on a Battlefront map brings its own). --db is the SQLite
// file characters are saved in (created if missing; default: none, nothing is
// saved). --spawn is where new characters start, in Galaxies coordinates as
// the snapshot tools print them (default: the bake's center). --building
// places a building's floors and walls (from swgtool export-building) where
// the world snapshot has it; clients must place the same buildings. Runs
// until Ctrl+C or for --seconds, then saves every connected character.
// --loadout is everyone's weapons and gear outside a match (a loadout file,
// see game/loadouts/; default: an E-11 alone); clients must use the same file.
//
// --battlefield runs a conquest match on a battlefield file (see
// game/battlefields/) instead: teams, their loadouts, command posts and
// reinforcements, warmup, live, results, and again. Clients must load the
// same file. Characters aren't saved in a match. --bots adds that many bots,
// connected like players (over UDP, from this process), to fill the teams.
// <file.ini>@<mode> (kashyyyk.ini@ctf, yavin.ini@orbital) sets it up for
// another of its modes.
//
// --hub makes this an open-world hub (see game/hubs/): players queue for
// battles at its war terminals, and it launches battle servers in this
// process (on free UDP ports), fills them with bots, sends the players there
// and takes them back afterwards. Use it with --db to keep characters.
//
// --galaxy <galaxy.ini> (see game/hubs/galaxy.ini) runs every planet it
// names, each a hub on a world server of its own in this process: the first
// on --port (its bake and hub are --bake and --hub's, unless given), the
// others on free ports, with starships between their starports (Stage 13).
// --ports <first>-<last> takes those free ports (other planets', battles')
// from that range, so a firewall can open exactly it; without it, any port.
// --auth <public key hex> --server-id <id> admits only players with a join
// token the accounts API signed for that server id (docs/BACKEND.md); their
// characters belong to their accounts.
// --status-file <path> (or SWBFO_STATUS_FILE) writes who is online (players only, by planet and side, battles and
// queues) as JSON every 30 s, through a temporary file and a rename: the VPS's
// swbfo-public timer reads it with swbfo_public_export for the website's galaxy page.
// Ctrl+C or SIGTERM (systemd's stop, a deploy's restart) warns everyone in
// global chat and stops --shutdown-warning seconds later (default 10; 0 stops
// at once, as does a second Ctrl+C, or no one being online).
// Run from the game folder: its professions/, crafting/ and vehicles/ load as a
// hosting client loads them (professions/specialists.ini too).
// Each finished battle's telemetry (map, mode, era, sides, winner, tickets,
// duration, players and bots, kills by weapon) is recorded in the --db file.
//
//   swbfo_server --telemetry <db file> [--last <n>]
//   swbfo_server --remove-accounts <db file> <id file>
//   swbfo_server --bugs <db file> [--last <n>] [--clear]
//   swbfo_server --player-reports <db file> [--last <n>] [--clear]
//
// --bugs prints the players' bug reports (the pause menu's Report Bug), newest
// first: who, when, which server and where they stood, what they wrote and
// what their game said about itself. --clear deletes them all afterwards (a
// store keeps at most max_bug_reports, refusing more until cleared).
//
// --player-reports prints the players' reports on players (the pause menu's
// Report Player), newest first: who reported whom (with their accounts), why,
// where, what the reporter wrote, and what the reported player had said in
// chat. It prints and nothing else: the text is untrusted, so it is shown with
// control characters out and never run or passed on. --clear deletes them all
// afterwards (at most max_player_reports are kept, refusing more until cleared).
//
// --remove-accounts removes every character belonging to the accounts listed
// (one account id per line): the accounts API's deleted accounts, fetched
// nightly by swbfo-account-cleanup (server/deploy). Removing them again is
// harmless, so the whole list is applied each time.
//
// prints what that telemetry says: win rates by faction, mode and map, K/D,
// and the deadliest weapons, over the last n battles (default: all).

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <memory>
#include <set>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <timeapi.h>
#endif

#include "swbfo/core/bot.h"
#include "swbfo/core/build_info.h"
#include "swbfo/core/client.h"
#include "swbfo/core/combat.h"
#include "swbfo/core/conquest.h"
#include "swbfo/core/crafting.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/vehicle.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/galaxy.h"
#include "swbfo/core/hub.h"
#include "swbfo/core/net/udp.h"
#include "swbfo/core/server.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/structures.h"
#include "swbfo/core/world.h"
#include "public_status.h"

namespace {

// Ctrl+C / SIGTERM received: the first warns everyone and stops shortly; a
// second stops now.
std::atomic<int> stop_signals = 0;

void on_stop_signal(int sig) {
    std::signal(sig, on_stop_signal);  // Windows resets the handler after each signal
    stop_signals.fetch_add(1);
}

int usage() {
    std::cerr << "usage: swbfo_server [--bake <prefix>] [--db <file>] [--port 7777] [--spawn <swg_x> <swg_z>] "
                 "[--seconds <n>] [--building <file.collision> <swg_x> <swg_y> <swg_z> <yaw_degrees>]... "
                 "[--loadout <file.ini>] [--battlefield <file.ini>] [--bots <n>] "
                 "[--hub <file.ini>] [--galaxy <galaxy.ini>] [--ports <first>-<last>] "
                 "[--auth <public key hex> --server-id <id>] [--shutdown-warning <seconds>] "
                 "[--status-file <path>]\n"
                 "       swbfo_server --telemetry <db file> [--last <n>]\n"
                 "       swbfo_server --remove-accounts <db file> <id file>\n"
                 "       swbfo_server --bugs <db file> [--last <n>] [--clear]\n"
                 "       swbfo_server --player-reports <db file> [--last <n>] [--clear]\n"
                 "       swbfo_server --structures <db file> [--owner <name>] [--planet <name>]\n";
    return 2;
}

// Stage 11: the battles' telemetry in a database, summed up.
int remove_accounts(const char* db, const char* id_file) {
    std::set<std::string> accounts;
    std::ifstream in(id_file);
    for (std::string line; std::getline(in, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
            line.pop_back();
        }
        if (!line.empty() && std::all_of(line.begin(), line.end(), [](char c) { return c >= '0' && c <= '9'; })) {
            accounts.insert(line);
        }
    }
    try {
        swbfo::core::SqliteCharacterStore store(db);
        size_t removed = 0;
        for (const auto& record : store.list_all()) {
            if (accounts.contains(store.get_extra(record.id, "account"))) {
                store.remove(record.id);
                ++removed;
                std::cout << std::format("removed {} (character {})\n", record.name, record.id);
            }
        }
        std::cout << std::format("{} deleted account(s), {} character(s) removed\n", accounts.size(), removed);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "swbfo_server: " << e.what() << "\n";
        return 1;
    }
}

int telemetry_report(int argc, char** argv) {
    size_t last = size_t(-1);
    if (argc == 5 && std::string(argv[3]) == "--last") {
        last = size_t(std::max(1, std::atoi(argv[4])));
    } else if (argc != 3) {
        return usage();
    }
    try {
        swbfo::core::SqliteCharacterStore store(argv[2]);
        const auto matches = store.list_matches(last);
        std::cout << swbfo::core::format_telemetry_report(swbfo::core::summarize_telemetry(matches));
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << "\n";
        return 1;
    }
}

// The players' bug reports in a database, newest first.
int bug_reports(int argc, char** argv) {
    size_t last = size_t(-1);
    bool clear = false;
    for (int i = 3; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--last" && i + 1 < argc) {
            last = size_t(std::max(1, std::atoi(argv[++i])));
        } else if (arg == "--clear") {
            clear = true;
        } else {
            return usage();
        }
    }
    try {
        swbfo::core::SqliteCharacterStore store(argv[2]);
        const auto reports = store.list_bugs(last);
        for (const auto& r : reports) {
            const auto when = std::chrono::sys_seconds(std::chrono::seconds(r.reported_at));
            std::cout << std::format("#{} {:%Y-%m-%d %H:%M} UTC  {}{}  {} / {}  at ({:.1f}, {:.1f}, {:.1f})\n", r.id,
                                     when, r.reporter, r.account != 0 ? std::format(" (account {})", r.account) : "",
                                     r.server, r.location, r.position.x, r.position.y, r.position.z);
            std::cout << "  " << r.text << "\n";
            if (!r.context.empty()) {
                std::cout << "  [" << r.context << "]\n";
            }
            std::cout << "\n";
        }
        std::cout << std::format("{} report(s)\n", reports.size());
        if (clear) {
            std::cout << std::format("cleared {}\n", store.clear_bugs());
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << "\n";
        return 1;
    }
}

// The players' reports on players in a database, newest first. Their text and
// the chat lines are a stranger's: printed with control characters out (one
// that could drive the terminal), indented, and not otherwise touched.
int player_reports(int argc, char** argv) {
    size_t last = size_t(-1);
    bool clear = false;
    for (int i = 3; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--last" && i + 1 < argc) {
            last = size_t(std::max(1, std::atoi(argv[++i])));
        } else if (arg == "--clear") {
            clear = true;
        } else {
            return usage();
        }
    }
    const auto indented = [](const std::string& text) {
        std::string out;
        size_t at = 0;
        const std::string clean = swbfo::core::clean_report_text(text, text.size(), true);
        while (at <= clean.size()) {
            const size_t end = clean.find('\n', at);
            out += "    " + clean.substr(at, end == std::string::npos ? std::string::npos : end - at) + "\n";
            if (end == std::string::npos) break;
            at = end + 1;
        }
        return out;
    };
    try {
        swbfo::core::SqliteCharacterStore store(argv[2]);
        const auto reports = store.list_player_reports(last);
        for (const auto& r : reports) {
            const auto when = std::chrono::sys_seconds(std::chrono::seconds(r.reported_at));
            const auto who = [](const std::string& name, uint64_t account) {
                return swbfo::core::clean_report_text(name, 64, false) +
                       (account != 0 ? std::format(" (account {})", account) : "");
            };
            std::cout << std::format("#{} {:%Y-%m-%d %H:%M} UTC  {}  reported  {}  [{}]  {} / {}\n", r.id, when,
                                     who(r.reporter, r.account), who(r.target, r.target_account),
                                     swbfo::core::clean_report_text(r.reason, 64, false),
                                     swbfo::core::clean_report_text(r.server, 64, false),
                                     swbfo::core::clean_report_text(r.location, 64, false));
            if (!r.text.empty()) {
                std::cout << "  said:\n" << indented(r.text);
            }
            if (r.evidence.empty()) {
                std::cout << "  (no chat from them was still kept)\n";
            } else {
                std::cout << "  their last chat:\n" << indented(r.evidence);
            }
            std::cout << "\n";
        }
        std::cout << std::format("{} report(s)\n", reports.size());
        if (clear) {
            std::cout << std::format("cleared {}\n", store.clear_player_reports());
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << "\n";
        return 1;
    }
}

// H2: the player structures in a database (read only: an admin takes one
// away in game, /unplace, since a planet's server holds its own). Every
// character's, or one owner's, or one planet's (with nobody's, an admin's).
int structure_report(int argc, char** argv) {
    std::string owner, planet;
    bool by_planet = false;
    for (int i = 3; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--owner" && i + 1 < argc) {
            owner = argv[++i];
        } else if (arg == "--planet" && i + 1 < argc) {
            planet = argv[++i];
            by_planet = true;
        } else {
            return usage();
        }
    }
    try {
        swbfo::core::SqliteCharacterStore store(argv[2]);
        std::vector<swbfo::core::StructureRecord> records;
        if (by_planet) {
            records = store.list_structures(planet);
        } else if (!owner.empty()) {
            const auto who = store.find_by_name(owner);
            if (!who) {
                std::cerr << "swbfo_server: no character called " << owner << "\n";
                return 1;
            }
            records = store.list_owned(who->id);
        } else {
            for (const auto& c : store.list_all()) {
                for (auto& r : store.list_owned(c.id)) records.push_back(std::move(r));
            }
        }
        if (by_planet && !owner.empty()) {
            std::erase_if(records, [&](const swbfo::core::StructureRecord& r) { return r.placed.owner_name != owner; });
        }
        const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                                std::chrono::system_clock::now().time_since_epoch())
                                .count();
        for (const auto& r : records) {
            const auto& s = r.placed;
            const std::string login = s.owner != 0 ? store.get_extra(s.owner, "last_login") : std::string();
            std::cout << std::format(
                "#{} {} {}{}  {}  {}  {}%  pool {:.0f}  at ({:.1f}, {:.1f}, {:.1f})  placed {} days ago{}\n", s.id,
                r.planet.empty() ? "(no planet)" : r.planet, r.type, s.name.empty() ? "" : " \"" + s.name + "\"",
                s.owner != 0 ? s.owner_name : "(nobody's)", swbfo::core::structure_state_name(s.state),
                int(std::lround(s.condition * 100)), s.pool, s.placement.position.x, s.placement.position.y,
                s.placement.position.z, (now - s.placed_at) / 86400,
                login.empty() ? "" : std::format(", owner last in {} days ago", (now - std::atoll(login.c_str())) / 86400));
        }
        std::cout << std::format("{} structure(s)\n", records.size());
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << "\n";
        return 1;
    }
}

double seconds_since(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 4 && std::string(argv[1]) == "--remove-accounts") {
        return remove_accounts(argv[2], argv[3]);
    }
    if (argc >= 3 && std::string(argv[1]) == "--telemetry") {
        return telemetry_report(argc, argv);
    }
    if (argc >= 3 && std::string(argv[1]) == "--bugs") {
        return bug_reports(argc, argv);
    }
    if (argc >= 3 && std::string(argv[1]) == "--player-reports") {
        return player_reports(argc, argv);
    }
    if (argc >= 3 && std::string(argv[1]) == "--structures") {
        return structure_report(argc, argv);
    }
    std::string bake;
    std::string db;
    std::string loadout;
    std::string catalog_path;
    std::string bf2_items_dir;
    std::string battlefield;
    std::string hub_file;
    std::string galaxy_file;
    std::optional<swbfo::core::GalaxyConfig> galaxy_config;
    int bot_count = 0;
    int port = 7777;
    int ports_first = 0, ports_last = 0;  // --ports
    std::optional<swbfo::core::PublicKey> auth_key;  // --auth
    std::string server_id;                          // --server-id
    std::string status_file;                        // --status-file
    bool has_spawn = false;
    double spawn_x = 0, spawn_z = 0, run_for = 0;
    double shutdown_warning = 10;  // --shutdown-warning
    struct BuildingArg {
        std::string path;
        double x, y, z, yaw;
    };
    std::vector<BuildingArg> buildings;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--bake" && i + 1 < argc) {
            bake = argv[++i];
        } else if (arg == "--loadout" && i + 1 < argc) {
            loadout = argv[++i];
        } else if (arg == "--catalog" && i + 1 < argc) {
            catalog_path = argv[++i];
        } else if (arg == "--bf2-items" && i + 1 < argc) {
            bf2_items_dir = argv[++i];
        } else if (arg == "--battlefield" && i + 1 < argc) {
            battlefield = argv[++i];
        } else if (arg == "--hub" && i + 1 < argc) {
            hub_file = argv[++i];
        } else if (arg == "--galaxy" && i + 1 < argc) {
            galaxy_file = argv[++i];
        } else if (arg == "--bots" && i + 1 < argc) {
            bot_count = std::atoi(argv[++i]);
        } else if (arg == "--db" && i + 1 < argc) {
            db = argv[++i];
        } else if (arg == "--port" && i + 1 < argc) {
            port = std::atoi(argv[++i]);
        } else if (arg == "--auth" && i + 1 < argc) {
            auth_key = swbfo::core::parse_public_key(argv[++i]);
            if (!auth_key) {
                std::cerr << "--auth wants the accounts API's Ed25519 public key, 64 hex digits\n";
                return usage();
            }
        } else if (arg == "--server-id" && i + 1 < argc) {
            server_id = argv[++i];
        } else if (arg == "--status-file" && i + 1 < argc) {
            status_file = argv[++i];
        } else if (arg == "--ports" && i + 1 < argc) {
            const std::string range = argv[++i];
            const size_t dash = range.find('-');
            ports_first = dash == std::string::npos ? 0 : std::atoi(range.substr(0, dash).c_str());
            ports_last = dash == std::string::npos ? 0 : std::atoi(range.substr(dash + 1).c_str());
            if (ports_first < 1 || ports_last < ports_first || ports_last > 65535) {
                std::cerr << "--ports wants <first>-<last>, e.g. 7778-7899\n";
                return usage();
            }
        } else if (arg == "--spawn" && i + 2 < argc) {
            has_spawn = true;
            spawn_x = std::atof(argv[++i]);
            spawn_z = std::atof(argv[++i]);
        } else if (arg == "--building" && i + 5 < argc) {
            BuildingArg building{argv[i + 1], std::atof(argv[i + 2]), std::atof(argv[i + 3]), std::atof(argv[i + 4]),
                                 std::atof(argv[i + 5])};
            buildings.push_back(building);
            i += 5;
        } else if (arg == "--seconds" && i + 1 < argc) {
            run_for = std::atof(argv[++i]);
        } else if (arg == "--shutdown-warning" && i + 1 < argc) {
            shutdown_warning = std::max(0.0, std::atof(argv[++i]));
        } else {
            return usage();
        }
    }
    if (!galaxy_file.empty()) {
        try {
            galaxy_config = swbfo::core::load_galaxy(galaxy_file);
        } catch (const std::exception& error) {
            std::cerr << "swbfo_server: " << error.what() << "\n";
            return 1;
        }
        if (bake.empty()) bake = galaxy_config->planets[0].bake.string();
        if (hub_file.empty()) hub_file = galaxy_config->planets[0].hub.string();
    }
    if ((bake.empty() && battlefield.empty()) || port <= 0 || port > 65535 || bot_count < 0 || bot_count > 64 ||
        (!hub_file.empty() && !battlefield.empty())) {
        return usage();
    }

    try {
        swbfo::core::ServerConfig config;
        config.auth_key = auth_key;
        config.server_id = server_id;
        // Bug reports' screenshots: beside the store (bug report 40).
        if (!db.empty()) config.bug_shot_dir = (std::filesystem::path(db).parent_path() / "bug_shots").string();
        // The website's screenshots (F11, admins'): beside it too.
        if (!db.empty()) config.site_shot_dir = (std::filesystem::path(db).parent_path() / "site_shots").string();
        if (!battlefield.empty()) {
            const size_t at = battlefield.rfind('@');
            const auto mode = at == std::string::npos ? std::nullopt
                                                      : swbfo::core::parse_game_mode(battlefield.substr(at + 1));
            if (at != std::string::npos && !mode) {
                std::cerr << "no such game mode: " << battlefield.substr(at + 1) << "\n";
                return 2;
            }
            config.battlefield = mode ? swbfo::core::load_battlefield(battlefield.substr(0, at), *mode)
                                      : swbfo::core::load_battlefield(battlefield);
        }
        if (bake.empty() && config.battlefield && !config.battlefield->terrain.empty()) {
            bake = config.battlefield->terrain.string();
        }
        if (bake.empty()) {
            return usage();
        }
        const swbfo::core::Heightfield ground = swbfo::core::load_bake(bake);
        if (!loadout.empty()) {
            config.loadout = swbfo::core::load_loadout(loadout);
            std::cout << std::format("loadout {}: {} health\n", config.loadout.name,
                                     swbfo::core::stats_for(config.loadout, config.base_stats).max_health);
        }
        if (config.battlefield) {
            const auto& field = *config.battlefield;
            std::cout << std::format("battlefield {}: {} command posts, {} ({} loadouts) vs {} ({} loadouts), {} tickets\n",
                                     field.name, field.posts.size(), field.teams[0].name, field.teams[0].loadouts.size(),
                                     field.teams[1].name, field.teams[1].loadouts.size(), field.tickets);
            if (!db.empty()) {
                std::cout << "--db is ignored in a match: characters aren't saved\n";
                db.clear();
            }
        }
        std::optional<swbfo::core::HubConfig> hub_config;
        const swbfo::core::BotSkill skill = swbfo::core::BotSkill::preset("hard");
        if (galaxy_config) {
            config.planet = galaxy_config->planets[0].name;
        }
        if (!hub_file.empty()) {
            hub_config = swbfo::core::load_hub(hub_file);
            hub_config->bot_skill = skill;
            if (galaxy_config) {
                hub_config->planet = galaxy_config->planets[0].stem();
            }
        }
        if (has_spawn) {
            config.spawn = {-spawn_x, 0, spawn_z};  // Galaxies to game coordinates
        } else if (hub_config && hub_config->spawn) {
            config.spawn = *hub_config->spawn;
        } else {
            const swbfo::core::Vec3 corner = ground.clamp({-1e9, 0, 1e9});
            const swbfo::core::Vec3 other = ground.clamp({1e9, 0, -1e9});
            config.spawn = (corner + other) * 0.5;
        }
        std::unique_ptr<swbfo::core::SqliteCharacterStore> store;
        if (!db.empty()) {
            store = std::make_unique<swbfo::core::SqliteCharacterStore>(db);
        }
        swbfo::core::ItemCatalog catalog;
        if (!catalog_path.empty()) {
            catalog.load(catalog_path, bf2_items_dir);
            config.catalog = &catalog;
        }
        // The game's own data, from the game folder it runs in, as a hosting
        // client loads it (game_session.gd): without the professions no one
        // earns profession experience or learns a perk.
        swbfo::core::ProfessionBook professions;
        swbfo::core::SpecialistBook specialists;
        swbfo::core::CraftingBook crafting;
        if (std::filesystem::exists("professions/professions.ini")) {
            professions.load("professions/professions.ini");
            config.professions = &professions;
            if (std::filesystem::exists("professions/specialists.ini")) {
                specialists.load("professions/specialists.ini");
                config.specialists = &specialists;
            }
        } else {
            std::cout << "no professions/professions.ini here: no profession experience or perks\n";
        }
        if (std::filesystem::exists("crafting/resources.ini") && std::filesystem::exists("crafting/schematics.ini")) {
            crafting.load_resources("crafting/resources.ini");
            crafting.load_schematics("crafting/schematics.ini");
            config.crafting = &crafting;
        }
        if (!config.battlefield && std::filesystem::is_directory("vehicles")) {
            config.world_vehicles = swbfo::core::load_vehicle_classes("vehicles");
            // Then the ships flown from the starports' pads (docs/CITY_BATTLES.md, Part 3).
            for (auto& ship : swbfo::core::load_world_ships(swbfo::core::world_ships_dir("vehicles"))) {
                config.world_vehicles.push_back(std::move(ship));
            }
            // And the ground vehicles a city battle's posts give (Part 4).
            for (auto& vehicle : swbfo::core::load_world_ground_vehicles(swbfo::core::world_ships_dir("vehicles"))) {
                config.world_vehicles.push_back(std::move(vehicle));
            }
            // And the guns aboard a big town's capital ships (Part 6).
            for (auto& turret : swbfo::core::load_world_turrets(swbfo::core::world_ships_dir("vehicles"))) {
                config.world_vehicles.push_back(std::move(turret));
            }
        }
        std::cout << std::format("professions: {}, specialists: {}, crafting: {}, world vehicles: {}\n",
                                 config.professions ? professions.all().size() : 0,
                                 config.specialists ? "yes" : "no", config.crafting ? "yes" : "no",
                                 config.world_vehicles.size());
        swbfo::core::net::UdpLink link{uint16_t(port), true};  // verify_peers: challenge unknown addresses
        swbfo::core::World world(ground);
        // A Battlefront map's props (bf2tool export-map), next to its bake.
        if (const size_t triangles = world.add_map_collision_of(bake); triangles > 0) {
            std::cout << std::format("map collision: {} triangles\n", triangles);
        }
        // Orbital Assault's capital ships, overhead.
        if (config.battlefield && config.battlefield->fleet_collision) {
            world.add_map_collision(*config.battlefield->fleet_collision);
            std::cout << std::format("capital ships: {} triangles\n", config.battlefield->fleet_collision->triangles.size());
        }
        for (const BuildingArg& building : buildings) {
            const auto collision = swbfo::core::load_building_collision(building.path);
            world.add_building(collision,
                               swbfo::core::placement_from_galaxies(building.x, building.y, building.z, building.yaw));
            std::cout << std::format("building {}: {} floor triangles, {} walls\n", building.path,
                                     collision.floors.size(), collision.walls.size());
        }
        swbfo::core::GameServer server(link, world, config, store.get());
        const auto start = std::chrono::steady_clock::now();
        server.log = [&](const std::string& line) {
            std::cout << std::format("[{:8.2f}] {}\n", seconds_since(start), line) << std::flush;
        };
        // Bots: clients like any other, on their own sockets.
        swbfo::core::ClientConfig bot_config;
        bot_config.server = *swbfo::core::net::parse_endpoint(std::format("127.0.0.1:{}", link.port()));
        bot_config.loadout = config.loadout;
        bot_config.base_stats = config.base_stats;
        bot_config.battlefield = config.battlefield;
        swbfo::core::BotPlayers bots(bot_count, world, bot_config, {}, skill);
        swbfo::core::UdpHubNetwork hub_network = ports_first > 0
                                                   ? swbfo::core::UdpHubNetwork(uint16_t(ports_first), uint16_t(ports_last))
                                                   : swbfo::core::UdpHubNetwork();
        std::unique_ptr<swbfo::core::Hub> hub;
        if (hub_config) {
            std::cout << std::format("hub {}: {} war terminal(s), battles on {} battlefields, {} per team\n", hub_config->name,
                                     hub_config->recruiters.size(), hub_config->battlefields.size(), hub_config->team_size);
            hub = std::make_unique<swbfo::core::Hub>(server, link.port(), world, std::move(*hub_config), hub_network);
            hub->log = server.log;
        }
        std::unique_ptr<swbfo::core::Galaxy> galaxy;
        if (galaxy_config && hub) {
            galaxy = std::make_unique<swbfo::core::Galaxy>(server, link.port(), *galaxy_config, config, store.get(),
                                                          hub_network, server.log);
        }
        std::cout << std::format("swbfo_server {}: UDP port {}, {} Hz, spawn ({:.1f}, {:.1f}) in Galaxies coordinates, {}\n",
                                 swbfo::core::version(), link.port(), config.tick_rate, -config.spawn.x, config.spawn.z,
                                 db.empty() ? std::string("not saving") : "saving to " + db)
                  << std::flush;
        std::signal(SIGINT, on_stop_signal);
        std::signal(SIGTERM, on_stop_signal);
#ifdef SIGBREAK
        std::signal(SIGBREAK, on_stop_signal);  // Ctrl+Break (Windows)
#endif
#ifdef _WIN32
        timeBeginPeriod(1);  // 1 ms sleeps instead of the default ~16 ms
#endif
        // Entities and where they are, in Galaxies coordinates.
        const auto positions = [&] {
            std::string text;
            for (const uint32_t id : server.entities()) {
                const auto* state = server.state_of(id);
                text += std::format(" | {}: ({:.2f}, {:.2f}, {:.2f})", id, -state->position.x, state->position.y,
                                    state->position.z);
            }
            return text;
        };
        double next_status = 10;
        double next_public_status = 0;  // --status-file: every 30 s
        if (status_file.empty()) {
            if (const char* env = std::getenv("SWBFO_STATUS_FILE")) status_file = env;  // (the unit's, see swbfo-galaxy.service)
        }
        const auto public_status = [&](double now) {
            swbfo::pub::StatusSources sources;
            sources.store = store.get();
            sources.planets.push_back({galaxy_config ? galaxy_config->planets[0].name : std::string("Home"), &server, hub.get()});
            if (galaxy) {
                sources.galaxy = galaxy.get();
                for (size_t i = 1; i < galaxy_config->planets.size(); ++i) {
                    const auto& planet = galaxy_config->planets[i];
                    sources.planets.push_back({planet.name, galaxy->server(planet.name), galaxy->hub(planet.name)});
                }
            }
            const int64_t unix_time = std::chrono::duration_cast<std::chrono::seconds>(
                                          std::chrono::system_clock::now().time_since_epoch())
                                          .count();
            if (!swbfo::pub::write_file_atomic(
                    status_file, swbfo::pub::status_json(swbfo::pub::collect_status(sources, unix_time, now)))) {
                server.log("cannot write the status file " + status_file);
            }
        };
        double next_slow_report = 0;
        // Stopping, warned: when, and the seconds-left marks still to announce
        // (the last, 0, says it's happening; a moment more sends that line).
        double stop_at = -1;
        std::vector<double> marks;
        swbfo::core::ChatChannel& chat = *server.chat_channel();  // every planet's and battle's
        for (;;) {
            const double now = seconds_since(start);
            const int signals = stop_signals.load();
            if (signals > 1 || (run_for > 0 && now >= run_for) || (stop_at >= 0 && now >= stop_at + 0.5)) {
                break;
            }
            if (signals == 1 && stop_at < 0) {
                if (shutdown_warning <= 0 || chat.online_count() == 0) {
                    break;
                }
                stop_at = now + shutdown_warning;
                marks = {shutdown_warning};
                for (const double mark : {30.0, 10.0, 5.0}) {
                    if (mark < shutdown_warning) marks.push_back(mark);
                }
                marks.push_back(0);
                server.log(std::format("stopping in {:.0f} s: warning {} player(s) in chat (stop again to stop now)",
                                       shutdown_warning, chat.online_count()));
            }
            while (!marks.empty() && stop_at - now <= marks.front()) {
                const double left = marks.front();
                marks.erase(marks.begin());
                chat.announce(left > 0 ? std::format("Server restarting in {:.0f} seconds. Your character will be "
                                                     "saved.",
                                                     left)
                                       : std::string("Server restarting now. Reconnect in a minute or two."));
            }
            server.update(now);
            bots.update(now);
            const double served = seconds_since(start);
            if (hub) {
                hub->update(now);  // with its battles
            }
            const double hubbed = seconds_since(start);
            if (galaxy) {
                galaxy->update(now);  // the other planets, with theirs
            }
            // Everything shares this loop: a slow pass holds up every planet's
            // ticks, which players feel as being pulled back (at most one line
            // a second, but never one of a second or more left out: bug report
            // 332's journal had a 5.6 s hold-up unsaid, a moment after a short one).
            const double pass = seconds_since(start) - now;
            if (pass > 0.1 && (now >= next_slow_report || pass >= 1)) {
                next_slow_report = now + pass + 1;
                server.log(std::format("slow pass: {:.0f} ms (this planet {:.0f}, its hub and battles {:.0f}, other "
                                       "planets {:.0f})",
                                       1000 * pass, 1000 * (served - now), 1000 * (hubbed - served),
                                       1000 * (now + pass - hubbed)));
            }
            if (!status_file.empty() && now >= next_public_status) {
                next_public_status = now + 30;
                const double began = seconds_since(start);
                try {
                    public_status(now);
                } catch (const std::exception& error) {
                    server.log(std::string("status file: ") + error.what());
                }
                // (Outside the pass timed above, but it holds up the loop as much.)
                if (const double took = seconds_since(start) - began; took > 0.1) {
                    server.log(std::format("slow status file: {:.0f} ms", 1000 * took));
                }
            }
            if (now >= next_status) {
                next_status += 10;
                server.log(std::format("tick {}, {} client(s){}", server.tick(), server.client_count(), positions()));
                // What the ticks cost (Stage 13 server audit).
                const swbfo::core::ServerPerf perf = server.take_perf(now);
                if (perf.ticks > 0) {
                    const double secs = std::max(perf.window, 1e-6);
                    std::string wildlife;
                    if (hub && hub->population()) {
                        const auto* pop = hub->population();
                        wildlife = std::format(", wildlife {}/{} groups awake, {} mob(s) asleep", pop->awake_groups(),
                                               pop->group_count(), pop->dormant_mobs());
                    }
                    server.log(std::format(
                        "perf: tick {:.2f} ms avg, {:.2f} ms worst ({:.0f}% of budget), npcs {:.0f} simulated / {:.0f} "
                        "frozen per tick, snapshots {:.1f} KB/s out ({:.1f} before packing; {} B largest), "
                        "strings in {:.0f}% of entities{}",
                        1000.0 * perf.tick_seconds / double(perf.ticks), 1000.0 * perf.worst_tick,
                        100.0 * perf.tick_seconds / secs, double(perf.npc_ticks) / double(perf.ticks),
                        double(perf.npc_frozen) / double(perf.ticks), double(perf.snapshot_bytes) / 1024.0 / secs,
                        double(perf.snapshot_unpacked_bytes) / 1024.0 / secs, perf.largest_snapshot,
                        perf.entities_sent ? 100.0 * double(perf.static_sent) / double(perf.entities_sent) : 0.0,
                        wildlife));
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
#ifdef _WIN32
        timeEndPeriod(1);
#endif
        bots.disconnect();
        if (galaxy) {
            for (const auto& planet : galaxy_config->planets) {
                if (swbfo::core::GameServer* other = galaxy->server(planet.name); other && other != &server) {
                    other->save_all();
                }
            }
        }
        galaxy.reset();
        hub.reset();
        server.save_all();
        server.log(std::format("stopped; saved {} connected character(s){}", store ? server.client_count() : 0,
                               store ? positions() : ""));
    } catch (const std::exception& error) {
        std::cerr << "swbfo_server: " << error.what() << "\n";
        return 1;
    }
    return 0;
}
