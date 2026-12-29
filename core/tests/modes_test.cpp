// Stage 11: Battlefront II's other game modes (Capture the Flag, 1-Flag CTF,
// Deathmatch) on a battlefield's mode layers, battle ids, the wire format of
// flags and queue modes, and match telemetry with its stores.

#include <cstdlib>
#include <filesystem>
#include <chrono>
#include <functional>
#include <thread>
#include <fstream>
#include <set>
#include <variant>

#include "swbfo/core/conquest.h"
#include "swbfo/core/hub.h"
#include "swbfo/core/ships.h"
#include "swbfo/core/bot.h"
#include "swbfo/core/nav.h"
#include "swbfo/core/vehicle.h"
#include "swbfo/core/world.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/telemetry.h"
#include "swbfo/core/client.h"
#include "swbfo/core/world.h"
#include "test.h"

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
#undef near
#undef far
#endif

using namespace swbfo::core;
using swbfo::test::near;

namespace {

constexpr double dt = 1.0 / 30;

// A battlefield with a conquest map and ctf, 1flag and deathmatch layers, its team
// size and natives set per mode.
std::filesystem::path write_field() {
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_modes_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "items");
    std::filesystem::create_directories(dir / "loadouts");
    std::filesystem::create_directories(dir / "maps");
    std::ofstream(dir / "items" / "rifle.ini") << "[weapon]\nName = rifle\n";
    std::ofstream(dir / "loadouts" / "trooper.ini") << "[loadout]\nName = trooper\nPrimary = rifle\n";
    const char* region = "box 0 0 0 4 4 4 1 0 0 0 1 0 0 0 1";
    std::ofstream(dir / "maps" / "m_conquest.ini")
        << "[map]\nName = m\nBounds = -512 -512 512 512\n\n"
        << "[post]\nName = CP1\nPosition = 100 0\nOwner = 1\n\n"
        << "[post]\nName = CP2\nPosition = 0 0\n\n"
        << "[post]\nName = CP3\nPosition = -100 0\nOwner = 2\n";
    // Two-flag CTF (Battlefront's x is the game's): team 1's flag at x 100,
    // team 2's at x -100;
    // each scores at its own home (Battlefront's TeamNFlagCapture).
    std::ofstream(dir / "maps" / "m_ctf.ini")
        << "[map]\nName = m\n"
        << "Flag = 1 100 0 0\nFlag = 2 -100 0 0\n"
        << "FlagCapture = 1 " << "box 100 0 0 4 4 4 1 0 0 0 1 0 0 0 1\n"
        << "FlagCapture = 2 " << "box -100 0 0 4 4 4 1 0 0 0 1 0 0 0 1\n\n"
        << "[post]\nName = Base1\nPosition = 110 0\nOwner = 1\nCapturable = 0\n\n"
        << "[post]\nName = Base2\nPosition = -110 0\nOwner = 2\n";
    std::ofstream(dir / "maps" / "m_1flag.ini")
        << "[map]\nName = m\nFlag = 0 0 0 0\n"
        << "FlagCapture = 1 box -100 0 0 4 4 4 1 0 0 0 1 0 0 0 1\n"
        << "FlagCapture = 2 box 100 0 0 4 4 4 1 0 0 0 1 0 0 0 1\n\n"
        << "[post]\nName = A\nPosition = 110 0\nOwner = 1\n\n"
        << "[post]\nName = B\nPosition = -110 0\nOwner = 2\n";
    std::ofstream(dir / "maps" / "m_deathmatch.ini")
        << "[map]\nName = m\n\n[post]\nName = H1\nPosition = 50 0\nOwner = 1\n\n[post]\nName = H2\nPosition = -50 0\nOwner = 2\n";
    std::ofstream(dir / "field_cw.ini")
        << "[battlefield]\nName = Plains\nMap = maps/m_conquest.ini\nWarmup = 1\nCaptureLimit = 2\nKillLimit = 3\n"
        << "TimeLimit = 60\nTeamSize = 28\nTeamSize.deathmatch = 32\n"
        << "Mode = ctf maps/m_ctf.ini\nMode = 1flag maps/m_1flag.ini\nMode = deathmatch maps/m_deathmatch.ini\n"
        // Names by where posts stand: CP2's and ctf's Base1 here, deathmatch's none.
        << "PostName = 0 0 Old Well\nPostName = 110.3 0 Ridge Camp\n"
        // Guards: by the name players see, or the map's.
        << "Defend = 2 0.25 old well\nDefend = 1 0.5 CP3\n\n"
        << "[team]\nName = Separatists\nLoadout = loadouts/trooper.ini\n\n"
        << "[team]\nName = Republic\nLoadout = loadouts/trooper.ini\n\n"
        << "[natives]\nName = Locals\nCount = 7\nCount.1flag = 3\nCount.deathmatch = 0\nLoadout = loadouts/trooper.ini\n";
    (void)region;
    return dir;
}

void test_loading_modes(const std::filesystem::path& dir) {
    const Battlefield conquest = load_battlefield(dir / "field_cw.ini");
    CHECK(conquest.mode == GameMode::conquest && conquest.posts.size() == 3 && conquest.flags.empty());
    CHECK(conquest.modes.size() == 4 && conquest.modes[0] == GameMode::conquest && conquest.modes[1] == GameMode::ctf);
    CHECK(conquest.teams[0].side == "cis" && conquest.teams[1].side == "rep");
    // A PostName labels the post at its place; the id stays (holograms and
    // vehicle spawns go by it), and an unnamed post shows its id.
    CHECK(conquest.posts[1].name == "CP2" && conquest.posts[1].label == "Old Well");
    CHECK(conquest.posts[1].shown_name() == "Old Well" && conquest.posts[0].shown_name() == "CP1");
    // Defend lines: team numbers from 1, posts by label or name; another
    // mode's posts have neither (ctf's below).
    CHECK(conquest.defend.size() == 2 && conquest.defend[0].team == 1 && conquest.defend[0].share == 0.25 &&
          conquest.defend[0].post == 1 && conquest.defend[1].team == 0 && conquest.defend[1].post == 2);

    const Battlefield ctf = load_battlefield(dir / "field_cw.ini", GameMode::ctf);
    CHECK(ctf.mode == GameMode::ctf && ctf.posts.size() == 2 && ctf.flags.size() == 2 && ctf.flag_captures.size() == 2);
    CHECK(ctf.flags[0].owner == 0 && ctf.flags[0].home == Vec3(100, 0, 0) && ctf.flags[1].owner == 1);
    CHECK(!ctf.posts[0].capturable && !ctf.posts[1].capturable);  // spawn points only
    CHECK(ctf.posts[0].shown_name() == "Ridge Camp" && ctf.posts[1].label.empty());
    CHECK(ctf.defend.empty());
    CHECK(ctf.capture_limit == 2 && ctf.time_limit == 60);

    // Team size and natives, per mode as the mission scripts have them.
    CHECK(conquest.team_size == 28 && ctf.team_size == 28);
    CHECK(conquest.natives && conquest.natives->count == 7 && ctf.natives && ctf.natives->count == 7);
    const Battlefield deathmatch = load_battlefield(dir / "field_cw.ini", GameMode::deathmatch);
    CHECK(deathmatch.team_size == 32 && !deathmatch.natives);
    const Battlefield flag1 = load_battlefield(dir / "field_cw.ini", GameMode::one_flag);
    CHECK(flag1.team_size == 28 && flag1.natives && flag1.natives->count == 3);

    // Ids: the file, and @mode for another mode's.
    CHECK(battlefield_id("field_cw", GameMode::conquest) == "field_cw");
    CHECK(battlefield_id("field_cw", GameMode::one_flag) == "field_cw@1flag");
    // Both flag modes are played from Capture the Flag's queue.
    CHECK(queue_mode(GameMode::one_flag) == GameMode::ctf && queue_mode(GameMode::ctf) == GameMode::ctf);
    CHECK(queue_mode(GameMode::conquest) == GameMode::conquest && queue_mode(GameMode::deathmatch) == GameMode::deathmatch);
    const Battlefield one = load_battlefield_id(dir, "field_cw@1flag");
    CHECK(one.mode == GameMode::one_flag && one.flags.size() == 1 && one.flags[0].owner == -1);
    bool threw = false;
    try {
        load_battlefield_id(dir, "../field_cw");
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
    threw = false;
    try {
        load_battlefield(dir / "field_cw.ini", GameMode::space_assault);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
    for (size_t i = 0; i < game_mode_count; ++i) {
        if (known_game_mode(uint8_t(i))) CHECK(parse_game_mode(game_mode_id(GameMode(i))) == GameMode(i));
    }
    CHECK(!known_game_mode(5) && known_game_mode(uint8_t(GameMode::orbital_assault)));  // XL retired
    CHECK(parse_game_mode("orbital") == GameMode::orbital_assault);
    CHECK(parse_game_mode("hunt") == GameMode::deathmatch);  // its old name
    // A battlefield offers Orbital Assault only with its ships.
    threw = false;
    try {
        load_battlefield(dir / "field_cw.ini", GameMode::orbital_assault);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
}

// Runs warmup out: the match goes live.
void go_live(Conquest& match) {
    for (int i = 0; i < 60 && match.state().phase != Phase::live; ++i) {
        match.step(dt, {}, 1);
    }
}

void test_ctf_rules(const std::filesystem::path& dir) {
    Conquest match(load_battlefield(dir / "field_cw.ini", GameMode::ctf));
    go_live(match);
    CHECK(match.state().phase == Phase::live && match.state().mode == GameMode::ctf);
    CHECK(match.state().flags.size() == 2 && match.state().flags[0].home);
    CHECK(match.state().score_limit == 2 && near(match.state().time_left, 60, 0.1));

    // A soldier of team 1 (index 1) walks onto team 0's flag at game x 100: takes it.
    std::vector<Conquest::Unit> units{{1, {100, 0, 0}, 7}};
    auto events = match.step(dt, units, 1);
    CHECK(match.state().flags[0].carrier == 7 && !match.state().flags[0].home);
    CHECK(!events.empty() && events[0].kind == MatchEvent::flag_taken && events[0].entity == 7);
    // Its own side can't take its flag; it's carried along.
    units = {{1, {50, 0, 0}, 7}, {0, {100, 0, 0}, 3}};
    match.step(dt, units, 2);
    CHECK(match.state().flags[0].position == Vec3(50, 0, 0) && match.state().flags[1].carrier == 0);
    // The carrier dies (not among the living): the flag lies where it fell.
    events = match.step(dt, std::vector<Conquest::Unit>{}, 2);
    CHECK(match.state().flags[0].carrier == 0 && !match.state().flags[0].home);
    CHECK(events.size() == 1 && events[0].kind == MatchEvent::flag_dropped);
    // Its owner touches it: it goes home.
    units = {{0, {50, 0, 0}, 3}};
    events = match.step(dt, units, 2);
    CHECK(match.state().flags[0].home && match.state().flags[0].position == Vec3(100, 0, 0));
    CHECK(events.size() == 1 && events[0].kind == MatchEvent::flag_returned);

    // Taken again and carried home (team 1's capture region at game x -100): a capture.
    match.step(dt, std::vector<Conquest::Unit>{{1, {100, 0, 0}, 7}}, 1);
    events = match.step(dt, std::vector<Conquest::Unit>{{1, {-100, 0, 0}, 7}}, 1);
    CHECK(match.state().scores[1] == 1 && match.state().flags[0].home);
    CHECK(events.size() == 1 && events[0].kind == MatchEvent::flag_captured && events[0].team == 1);
    // Kills cost nothing in CTF.
    match.killed(0);
    CHECK(match.state().tickets[0] == match.battlefield().tickets);
    // A second capture wins (the capture limit is 2).
    match.step(dt, std::vector<Conquest::Unit>{{1, {100, 0, 0}, 7}}, 1);
    events = match.step(dt, std::vector<Conquest::Unit>{{1, {-100, 0, 0}, 7}}, 1);
    match.step(dt, {}, 1);
    CHECK(match.state().phase == Phase::ended && match.state().winner == 1);

    // A soldier in a vehicle can't take a flag.
    Conquest riding(load_battlefield(dir / "field_cw.ini", GameMode::ctf));
    go_live(riding);
    Conquest::Unit driver{1, {100, 0, 0}, 9};
    driver.on_foot = false;
    riding.step(dt, std::vector<Conquest::Unit>{driver}, 1);
    CHECK(riding.state().flags[0].home && riding.state().flags[0].carrier == 0);
}

void test_one_flag_and_return(const std::filesystem::path& dir) {
    Conquest match(load_battlefield(dir / "field_cw.ini", GameMode::one_flag));
    go_live(match);
    match.step(dt, std::vector<Conquest::Unit>{{0, {0, 0, 0}, 4}}, 1);
    CHECK(match.state().flags[0].carrier == 4);
    match.step(dt, std::vector<Conquest::Unit>{}, 1);  // dropped
    // Lying long enough, it goes home on its own.
    for (int i = 0; i < int(flag_return_time / dt) + 2; ++i) {
        match.step(dt, std::vector<Conquest::Unit>{}, 1);
    }
    CHECK(match.state().flags[0].home);
    // Team 0 brings it home: the file's team 1 region (game x -100) stands at
    // the other side's base, as Battlefront's does, so it doesn't score there
    // but at its own (x 100, by its post A).
    match.step(dt, std::vector<Conquest::Unit>{{0, {0, 0, 0}, 4}}, 1);
    match.step(dt, std::vector<Conquest::Unit>{{0, {-100, 0, 0}, 4}}, 1);
    CHECK(match.state().scores[0] == 0);
    match.step(dt, std::vector<Conquest::Unit>{{0, {100, 0, 0}, 4}}, 1);
    CHECK(match.state().scores[0] == 1);
}

// A capture region a body reaches into: a cylinder scaled on each axis (an
// ellipse across), widened by the body's radius; feet, middle or head in it.
void test_capture_region_reach() {
    DeathRegion slab;  // Polis Massa's: 0.1 m one way, 3 the other
    slab.shape = DeathRegion::Shape::cylinder;
    slab.size = {0.1, 3, 3};
    CHECK(slab.touches({0.3, 0, 0}, 0.3, 1.8) && !slab.contains({0.3, 0, 0}));
    CHECK(!slab.touches({0.5, 0, 0}, 0.3, 1.8));
    CHECK(slab.touches({0, 0, 3.2}, 0.3, 1.8) && !slab.touches({0, 0, 3.4}, 0.3, 1.8));
    CHECK(slab.touches({0, -4, 0}, 0.3, 1.8));   // its head in it
    CHECK(!slab.touches({0, 3.5, 0}, 0.3, 1.8)); // over it
    DeathRegion box;
    box.size = {1, 1, 1};
    CHECK(box.touches({1.2, 0, 0}, 0.3, 1.8) && !box.touches({1.4, 0, 0}, 0.3, 1.8));
}

void test_deathmatch_and_time_limit(const std::filesystem::path& dir) {
    Conquest match(load_battlefield(dir / "field_cw.ini", GameMode::deathmatch));
    go_live(match);
    match.killed(1);
    match.killed(1);
    CHECK(match.state().scores[0] == 2 && match.state().tickets[1] == match.battlefield().tickets);
    match.killed(1);
    match.step(dt, {}, 1);
    CHECK(match.state().phase == Phase::ended && match.state().winner == 0);

    // Time runs out: the higher score wins.
    Conquest timed(load_battlefield(dir / "field_cw.ini", GameMode::deathmatch));
    go_live(timed);
    timed.killed(0);
    for (int i = 0; i < int(61 / dt) && timed.state().phase == Phase::live; ++i) {
        timed.step(dt, {}, 1);
    }
    CHECK(timed.state().phase == Phase::ended && timed.state().winner == 1);
}

void test_wire() {
    MatchState state;
    state.mode = GameMode::ctf;
    state.flags = {{{1, 2, 3}, 42, false, 4.5f}, {{-1, 0, 2}, 0, true, 0}};
    net::Snapshot snapshot;
    snapshot.match = state;
    const auto decoded = std::get<net::Snapshot>(net::decode(net::encode(snapshot)));
    CHECK(decoded.match && decoded.match->mode == GameMode::ctf && decoded.match->flags == state.flags);
    // Queued for the Separatists (a hub's fourth side): the status still reads.
    net::Snapshot queued;
    queued.you.queue = net::PlayerStatus::queued;
    queued.you.team = 3;
    const auto back_queued = std::get<net::Snapshot>(net::decode(net::encode(queued)));
    CHECK(back_queued.you.queue == net::PlayerStatus::queued && back_queued.you.team == 3);

    const auto queue = std::get<net::QueueRequest>(net::decode(net::encode(net::QueueRequest{2, uint8_t(GameMode::deathmatch)})));
    CHECK(queue.team == 2 && queue.mode == uint8_t(GameMode::deathmatch));
    const auto any = std::get<net::QueueRequest>(net::decode(net::encode(net::QueueRequest{0, net::QueueRequest::any_mode})));
    CHECK(any.mode == net::QueueRequest::any_mode);

    net::Welcome welcome;
    welcome.recruiters = {{"Space Terminal", {1, 2, 3}, 4.5, net::Recruiter::space}};
    const auto back = std::get<net::Welcome>(net::decode(net::encode(welcome)));
    CHECK(back.recruiters.size() == 1 && back.recruiters[0].kind == net::Recruiter::space);
}

MatchTelemetry sample(int winner, const std::string& map, const std::string& mode) {
    MatchTelemetry t;
    t.battlefield = "kamino_cw";
    t.map = map;
    t.mode = mode;
    t.teams = {"Separatists", "Republic"};
    t.era = era_of(t.teams);
    t.winner = winner;
    t.tickets = {12, 0};
    t.duration = 300;
    t.captures = 4;
    t.participants = {{"Ann", 0, false, 5, 2, 1, "rifle", {{"rifle", uint16_t(5)}}},
                      {"CT-1234", 1, true, 3, 5, 0, "dc15", {{"dc15", uint16_t(2)}, {"vehicle", uint16_t(1)}}}};
    return t;
}

void test_telemetry() {
    CHECK(era_of({"Rebellion", "Empire"}) == "gcw" && era_of({"Republic", "Separatists"}) == "cw");
    const std::map<std::string, uint16_t> kills{{"rifle", 3}, {"vehicle", 1}};
    CHECK(decode_weapon_kills(encode_weapon_kills(kills)) == kills);

    const std::vector<MatchTelemetry> matches{sample(0, "Kamino", "conquest"), sample(0, "Kamino", "conquest"),
                                              sample(1, "Kamino", "ctf"), sample(-1, "Geonosis", "conquest")};
    const TelemetryReport report = summarize_telemetry(matches);
    CHECK(report.matches == 4 && report.player_slots == 4 && report.bot_slots == 4);
    const auto separatists = std::find_if(report.factions.begin(), report.factions.end(),
                                          [](const WinStats& w) { return w.key == "Separatists"; });
    CHECK(separatists != report.factions.end() && separatists->wins == 2 && separatists->losses == 1 &&
          separatists->draws == 1 && near(separatists->win_rate(), 0.5));
    CHECK(report.maps.size() == 3);  // Kamino conquest, Kamino ctf, Geonosis conquest
    CHECK(!report.weapons.empty() && report.weapons[0].weapon == "rifle" && report.weapons[0].kills == 20);
    CHECK(near(report.player_kd, 2.5) && near(report.bot_kd, 0.6));
    CHECK(format_telemetry_report(report).find("Separatists") != std::string::npos);

    // Stores: memory, and SQLite (and back after reopening).
    MemoryCharacterStore memory;
    memory.record_match(matches[0]);
    memory.record_match(matches[2]);
    const auto listed = memory.list_matches(10);
    CHECK(listed.size() == 2 && listed[0].mode == "ctf" && listed[1].id == 1);

    const auto db = std::filesystem::temp_directory_path() / "swbfo_modes_test.sqlite";
    std::filesystem::remove(db);
    {
        SqliteCharacterStore store(db);
        for (const MatchTelemetry& m : matches) {
            CHECK(store.record_match(m) > 0);
        }
    }
    {
        SqliteCharacterStore store(db);
        const auto back = store.list_matches(3);
        CHECK(back.size() == 3 && back[0].map == "Geonosis" && back[0].winner == -1);
        CHECK(back[1].mode == "ctf" && back[1].era == "cw" && back[1].teams[1] == "Republic");
        CHECK(back[2].participants.size() == 2 && back[2].participants[1].bot &&
              back[2].participants[1].weapon_kills.at("vehicle") == 1 && back[2].ended_at > 0);
        CHECK(near(back[2].tickets[0], 12) && back[2].captures == 4 && near(back[2].duration, 300));
    }
    std::filesystem::remove(db);
}

// The game's own roster (with your exported Battlefront II assets): every
// battlefield the Mos Eisley hub launches loads in every mode it offers,
// and both eras have ground and space battles.
void test_orbital_assault(const std::filesystem::path& game);
void test_space_ships(const std::filesystem::path& game);

void test_real_roster() {
    std::filesystem::path game;
    for (auto dir = std::filesystem::path(__FILE__).parent_path(); !dir.empty() && dir != dir.parent_path();
         dir = dir.parent_path()) {
        if (std::filesystem::exists(dir / "game" / "hubs" / "mos_eisley.ini")) {
            game = dir / "game";
            break;
        }
    }
    if (game.empty() || !std::filesystem::exists(game / "imported_assets" / "maps" / "kam1" / "kam1_1flag.ini")) {
        std::printf("modes_test: no exported Battlefront II modes; skipping the real roster\n");
        return;
    }
    if (std::filesystem::exists(game / "imported_assets" / "maps" / "spa1" / "spa1_assault.ini") &&
        std::filesystem::exists(game / "imported_assets" / "maps" / "spa3" / "spa3_assault.ini") &&
        std::filesystem::exists(game / "imported_assets" / "maps" / "spa8" / "spa8_assault.ini")) {
        test_orbital_assault(game);
        test_space_ships(game);
    } else {
        std::printf("modes_test: no exported space maps; skipping Orbital Assault\n");
    }
    const HubConfig hub = load_hub(game / "hubs" / "mos_eisley.ini");
    // [era][space]: battlefields; and the modes offered per era.
    std::array<std::array<int, 2>, 2> counts{};
    std::array<std::set<GameMode>, 2> modes;
    std::array<int, 2> flag_fields{};  // ground battlefields in the Capture the Flag queue, per era
    for (const HubBattlefield& bf : hub.battlefields) {
        const int era = era_of({bf.field.teams[0].name, bf.field.teams[1].name}) == "cw" ? 1 : 0;
        ++counts[size_t(era)][bf.field.is_space() ? 1 : 0];
        if (std::any_of(bf.field.modes.begin(), bf.field.modes.end(),
                        [](GameMode m) { return queue_mode(m) == GameMode::ctf; })) {
            ++flag_fields[size_t(era)];
        }
        for (const GameMode mode : bf.field.modes) {
            modes[size_t(era)].insert(mode);
            try {
                const Battlefield field = load_battlefield(bf.path, mode);
                CHECK(field.mode == mode && !field.posts.empty());
                if (mode == GameMode::ctf || mode == GameMode::one_flag || mode == GameMode::deathmatch) {
                    // Each side has somewhere to spawn.
                    for (int team = 0; team < 2; ++team) {
                        const bool has = std::any_of(field.posts.begin(), field.posts.end(),
                                                     [&](const CommandPost& p) { return p.owner == team; });
                        if (!has) {
                            std::printf("FAIL %s %s: team %d has no post\n", bf.id.c_str(),
                                        std::string(game_mode_id(mode)).c_str(), team + 1);
                        }
                        CHECK(has);
                    }
                }
            } catch (const std::exception& error) {
                std::printf("FAIL %s %s: %s\n", bf.id.c_str(), std::string(game_mode_id(mode)).c_str(), error.what());
                CHECK(false);
            }
        }
    }
    std::printf("roster: GCW %d ground + %d space, CW %d ground + %d space\n", counts[0][0], counts[0][1],
                counts[1][0], counts[1][1]);
    CHECK(counts[0][0] >= 17 && counts[1][0] >= 16 && counts[0][1] >= 3 && counts[1][1] >= 3);
    for (const GameMode mode : {GameMode::conquest, GameMode::ctf, GameMode::one_flag, GameMode::deathmatch}) {
        CHECK(modes[0].contains(mode) && modes[1].contains(mode));
    }
    // Two-flag and one-flag battlefields alike: Battlefront gave each map one.
    std::printf("roster: Capture the Flag queue: GCW %d, CW %d battlefields\n", flag_fields[0], flag_fields[1]);
    CHECK(flag_fields[0] >= 16 && flag_fields[1] >= 16);
    // Orbital Assault on its four maps for both side pairs, the queue's
    // way (Hub::offers: the battlefield's two sides, and the mode among its
    // modes); hoth_cw, endor_cw and geonosis_gcw are the eras Battlefront
    // never fought there. Their other modes are offered alongside.
    const auto side = [&](const char* name) {
        const auto it = std::find(hub.sides.begin(), hub.sides.end(), name);
        return it == hub.sides.end() ? -1 : int(it - hub.sides.begin());
    };
    for (const char* map : {"Yavin 4", "Hoth", "Endor", "Geonosis"}) {
        for (const auto& [a, b] : {std::pair{"Empire", "Rebellion"}, std::pair{"Republic", "Separatists"}}) {
            const std::pair<int, int> pair{std::min(side(a), side(b)), std::max(side(a), side(b))};
            int orbital = 0, conquest = 0, others = 0;
            for (const HubBattlefield& bf : hub.battlefields) {
                if (bf.field.name != map || bf.field.is_space() ||
                    std::pair{std::min(bf.sides[0], bf.sides[1]), std::max(bf.sides[0], bf.sides[1])} != pair) {
                    continue;
                }
                const auto& m = bf.field.modes;
                orbital += std::find(m.begin(), m.end(), GameMode::orbital_assault) != m.end() ? 1 : 0;
                conquest += std::find(m.begin(), m.end(), GameMode::conquest) != m.end() ? 1 : 0;
                others += int(m.size()) - 2;
            }
            if (orbital != 1 || conquest != 1 || others < 1) {
                std::printf("FAIL %s, %s vs %s: %d Orbital Assault, %d Conquest, %d other modes\n", map, a, b, orbital,
                            conquest, others);
            }
            CHECK(orbital == 1 && conquest == 1 && others >= 1);
        }
    }
}

// Opt-in (SWBFO_STAGE11_E2E=1, with your exported Battlefront II assets): the
// real Mos Eisley hub config (its terminals moved onto a flat test plaza).
// A player queues at the Ground Battle Terminal for the Clone Wars and
// Capture the Flag, follows the hub's transfer to a real Clone Wars map in
// that mode, waits there while the hub's bots fight it out, comes back, and
// the battle's telemetry is in the store; then at the Space Terminal, a GCW
// space battle launches. Slow: it plays whole matches.
void test_live_hub_e2e() {
    const char* wanted = std::getenv("SWBFO_STAGE11_E2E");
    if (wanted == nullptr || std::string(wanted) != "1") {
        return;
    }
    std::filesystem::path game;
    for (auto dir = std::filesystem::path(__FILE__).parent_path(); !dir.empty() && dir != dir.parent_path();
         dir = dir.parent_path()) {
        if (std::filesystem::exists(dir / "game" / "hubs" / "mos_eisley.ini")) {
            game = dir / "game";
            break;
        }
    }
    if (game.empty()) {
        return;
    }
    HubConfig config = load_hub(game / "hubs" / "mos_eisley.ini");
    config.spawns.reset();  // no wildlife on the test plaza
    config.people.clear();
    config.crowd = {};
    config.recruiters = {{"Ground Battle Terminal", {0, 0, 0}, 8, net::Recruiter::ground},
                         {"Space Terminal", {60, 0, 0}, 8, net::Recruiter::space}};
    config.team_size = 4;
    config.queue_time = 1;
    config.return_delay = 1;
    for (HubBattlefield& bf : config.battlefields) {
        bf.field.warmup = 3;
        bf.field.results = 2;
        bf.field.tickets = 25;  // shorter matches
        bf.field.capture_limit = 2;
    }

    struct LoopNet : HubNetwork {
        net::LoopbackHub hub;
        uint16_t next_port = 100;
        std::unique_ptr<net::Link> open_server(uint16_t& port) override {
            port = next_port++;
            return std::make_unique<net::LoopbackLink>(hub, net::Endpoint{1, port});
        }
        std::unique_ptr<net::Link> open_client() override {
            return std::make_unique<net::LoopbackLink>(hub, net::Endpoint{2, next_port++});
        }
        net::Endpoint local(uint16_t port) const override { return {1, port}; }
    } network;
    Heightfield flat{401, 1.0, -200, -200, std::vector<float>(401 * 401, 0.0f)};
    World world{flat};
    MemoryCharacterStore store;
    uint16_t hub_port = 0;
    auto hub_link = network.open_server(hub_port);
    ServerConfig server_config;
    server_config.spawn = Vec3{0, 0, 0};
    GameServer hub_server(*hub_link, world, server_config, &store);
    Hub hub(hub_server, hub_port, world, config, network);
    std::vector<std::string> log;
    hub.log = [&](const std::string& line) {
        log.push_back(line);
        if (line.find("spawned") == std::string::npos && line.find("got into") == std::string::npos &&
            line.find(" killed ") == std::string::npos) {
            std::fprintf(stderr, "  hub: %s\n", line.c_str());
            std::fflush(stderr);
        }
    };
    const auto dir = game / "battlefields";
    auto client_link = network.open_client();
    std::string battle_id;
    ClientSession session(
        *client_link, world, ClientConfig{.server = {1, hub_port}, .name = "Tester"},
        [&](const std::string& id) -> std::optional<Battlefield> {
            battle_id = id;
            try {
                return load_battlefield_id(dir, id);
            } catch (const std::exception& error) {
                std::printf("FAIL loading %s: %s\n", id.c_str(), error.what());
                return std::nullopt;
            }
        },
        [](const Battlefield& field) -> std::shared_ptr<const World> {
            return field.terrain.empty() ? nullptr : load_world(field.terrain);
        });
    double now = 0;
    const auto step = [&](double seconds, const std::function<bool()>& done) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30) {
            session.update(now);
            hub_server.update(now);
            hub.update(now);
            if (done()) return true;
        }
        return false;
    };
    step(1, [] { return false; });
    CHECK(session.client().spawned());

    // At the Ground Battle Terminal (the hub file spawns players in Mos Eisley).
    config.spawn.reset();
    MoveState at_ground = *hub_server.state_of(session.client().entity_id());
    at_ground.position = {0, 0, 1};
    hub_server.set_state(session.client().entity_id(), at_ground);
    step(1, [] { return false; });
    // Clone Wars Capture the Flag, for the Republic.
    session.client().queue(2, uint8_t(GameMode::ctf));
    // Battle worlds load on another thread, in real time: wait in real time.
    const auto wait_real = [&](const std::function<bool()>& done) {
        for (int i = 0; i < 600; ++i) {
            if (step(0.2, done)) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        return false;
    };
    const bool went = wait_real([&] { return session.generation() == 1 && session.client().match().has_value(); });
    CHECK(went);
    std::printf("  e2e: transferred to %s\n", battle_id.c_str());
    // (Either flag mode: they share the queue.)
    CHECK(battle_id.find("@ctf") != std::string::npos || battle_id.find("@1flag") != std::string::npos);
    const bool back = step(2400, [&] { return session.generation() >= 2 && !session.client().match(); });
    CHECK(back);
    std::printf("  e2e: back after %.0f s; notice: %s\n", now, session.client().player_status().notice.c_str());
    const auto recorded = store.list_matches(10);
    CHECK(recorded.size() == 1);
    if (!recorded.empty()) {
        const MatchTelemetry& t = recorded.front();
        std::printf("  e2e telemetry: %s %s %s, %s %g - %g %s, winner %d, %.0f s, %d players, %d bots\n",
                    t.map.c_str(), t.era.c_str(), t.mode.c_str(), t.teams[0].c_str(), t.scores[0], t.scores[1],
                    t.teams[1].c_str(), t.winner, t.duration, t.player_count(), t.bot_count());
        CHECK((t.mode == "ctf" || t.mode == "1flag") && t.era == "cw" && !t.space && t.player_count() == 1 && t.bot_count() >= 6);
    }

    if (!back) {
        std::printf("  e2e: not back: generation %d, status %d, error \"%s\"\n", session.generation(),
                    int(session.client().status()), session.error().c_str());
        return;
    }
    // The Space Terminal: a Galactic Civil War space battle, for the Rebellion.
    step(10, [&] { return session.client().spawned() && hub_server.state_of(session.client().entity_id()); });
    const auto state = hub_server.state_of(session.client().entity_id());
    CHECK(state != nullptr);
    if (!state) {
        return;
    }
    MoveState at_space = *state;
    at_space.position = {60, 0, 0};
    hub_server.set_state(session.client().entity_id(), at_space);
    step(1, [] { return false; });
    session.client().queue(0, uint8_t(GameMode::ctf));  // a space terminal makes it space assault
    const int before = session.generation();
    const bool flew = wait_real([&] { return session.generation() > before && session.client().match().has_value(); });
    CHECK(flew);
    std::printf("  e2e: transferred to %s\n", battle_id.c_str());
    CHECK(session.client().config().battlefield && session.client().config().battlefield->is_space());
}

// Space Assault's two capital ships, where they are (Battlefield::space_ships,
// for its bots boarding the enemy's): each holds its own hangar and systems
// and not the other's hangar, and a boarder's straight run in at its hangar's
// mouth (hangar_launch from its bay, the way a pilot leaves it) meets nothing.
void test_space_ships(const std::filesystem::path& game) {
    for (const char* file : {"space_felucia.ini", "space_hoth.ini", "space_kashyyyk.ini", "space_mygeeto.ini",
                             "space_tatooine.ini", "space_yavin.ini"}) {
        const Battlefield field = load_battlefield(game / "battlefields" / file, GameMode::space_assault);
        std::printf("space ships: %s\n", file);
        CHECK(field.is_space() && field.capital_ships.empty() && field.space_ships.size() == 2);
        if (field.space_ships.size() != 2) continue;
        const auto world = load_battle_world(field);
        const VehicleClass* fighter = nullptr;
        for (const VehicleClass& cls : field.vehicles) {
            if (cls.kind == VehicleKind::flyer && fighter == nullptr) fighter = &cls;
        }
        CHECK(fighter != nullptr);
        for (const CapitalShip& ship : field.space_ships) {
            const CapitalShip& other = field.space_ships[ship.team == field.space_ships[0].team ? 1 : 0];
            CHECK(ship.team != other.team);
            for (const CommandPost& post : field.posts) {
                if (post.owner == ship.team) CHECK(ship.contains(post.position + Vec3{0, 3, 0}));
                if (post.owner == other.team) CHECK(!ship.contains(post.position + Vec3{0, 3, 0}));
            }
            CHECK(field.in_landing_region(ship.at) && ship.contains(ship.at));
            for (const SpaceSystem& sys : field.space_systems) {
                if (sys.owner_team == ship.team && sys.kind != "frigates" && sys.destructible >= 0) {
                    CHECK(ship.contains(field.destructibles[size_t(sys.destructible)].center));
                }
            }
            if (fighter == nullptr) continue;
            Vec3 toward = other.at - ship.at;
            toward.y = 0;
            toward = toward * (1.0 / std::sqrt(toward.dot(toward)));
            const Vec3 feet = ship.at - Vec3{0, std::max(1.0, fighter->height()) * 0.5 + 0.5, 0};
            const Vec3 mouth = hangar_launch(*world, ship, feet, toward, *fighter);
            const Vec3 outside = ship.at + mouth * 350.0;
            const auto hit = world->raycast_hit(outside, ship.at, blocks_vehicles);
            std::printf("  team %d: mouth %.2f %.2f %.2f%s\n", ship.team, mouth.x, mouth.y, mouth.z,
                        hit ? " (blocked)" : "");
            CHECK(!hit);
        }
    }
}

// Orbital Assault on Yavin 4, Hoth, Endor and Geonosis, each in both eras
// (with your exported Battlefront II maps; the owner, 2026-12-28: "add
// geonosis and make all four work for both sets of factions"): the capital
// ships cut from their space maps, high over the terrain, their hangars
// open toward the battle, their systems' tickets, the ground pads level,
// clear and their posts', and a ship's loss.
void test_orbital_assault(const std::filesystem::path& game) {
    struct Map {
        const char* file;
        Vec3 middle;  // the battle's middle
    };
    for (const Map& m : {Map{"yavin.ini", {110, 0, -200}},  // the ruins
                         Map{"yavin_cw.ini", {110, 0, -200}},
                         Map{"hoth.ini", {-290, 0, 40}},     // between Echo Base and the Forward Camp
                         Map{"hoth_cw.ini", {-290, 0, 40}},
                         Map{"endor.ini", {-10, 0, 120}},    // the Camp and the East Trail
                         Map{"endor_cw.ini", {-10, 0, 120}},
                         Map{"geonosis.ini", {20, 0, 100}},  // the Techno Union ship and the CIS Bunker
                         Map{"geonosis_gcw.ini", {20, 0, 100}}}) {
        const char* file = m.file;
        const Battlefield field = load_battlefield(game / "battlefields" / file, GameMode::orbital_assault);
        std::printf("orbital: %s\n", file);
        CHECK(field.mode == GameMode::orbital_assault && !field.is_space() && field.has_fleet());
        CHECK(field.tickets == orbital_tickets);
        CHECK(field.capital_ships.size() == 2 && field.fleet_collision && !field.fleet_collision->triangles.empty());
        CHECK(field.max_fly_y > 800 && field.max_fly_y < 1200);
        const auto world = load_battle_world(field);
        const Vec3 middle = m.middle;
        std::array<int, 2> hangars{};
        for (const CapitalShip& ship : field.capital_ships) {
            // Its hangar: a spawn post of its side, aboard, not on the ground's boundary.
            int hangar = -1;
            for (size_t i = 0; i < field.posts.size(); ++i) {
                if (field.posts[i].aboard && field.posts[i].owner == ship.team) hangar = int(i);
            }
            CHECK(hangar >= 0);
            if (hangar < 0) continue;
            ++hangars[size_t(ship.team)];
            const Vec3 at = ship.at + Vec3{0, 3, 0};
            CHECK(ship.contains(at) && field.aboard(at) && field.contains(at) && !field.posts[size_t(hangar)].capturable);
            // Flown out of toward the battle: nothing a ship hits.
            Vec3 out = middle - at;
            out.y = 0;
            out = out * (1.0 / std::sqrt(out.dot(out)));
            CHECK(!world->raycast_hit(at, at + out * 400.0, blocks_vehicles));
            // Its keel 350-450 m over the ground.
            const double keel = ship.place(ship.box_min).y + 15.0;
            const double ground = world->terrain().height_at(ship.at.x, ship.at.z);
            CHECK(keel - ground > 350 && keel - ground < 450);
            // And its whole box well clear of the terrain under it (a ship's
            // ends reach out over Hoth's and Geonosis' hills).
            double clearance = 1e9;
            for (double u = 0; u <= 1.0001; u += 0.05) {
                for (double v = 0; v <= 1.0001; v += 0.05) {
                    const Vec3 w = ship.place({ship.box_min.x + u * (ship.box_max.x - ship.box_min.x), ship.box_min.y,
                                               ship.box_min.z + v * (ship.box_max.z - ship.box_min.z)});
                    clearance = std::min(clearance, w.y - world->terrain().height_at(w.x, w.z));
                }
            }
            if (clearance <= 200) std::printf("FAIL %s: team %d's ship %.0f m over the terrain\n", file, ship.team, clearance);
            CHECK(clearance > 200);
            // In bounds for a pilot all the way from the hangar to the middle,
            // though not for a soldier between the ship and the boundary.
            bool flown = true, gap = false;
            for (Vec3 p = at; (p - at).dot(p - at) < (middle - at).dot(middle - at); p = p + out * 5.0) {
                const Vec3 low{p.x, std::max(p.y, world->terrain().height_at(p.x, p.z) + 20.0), p.z};
                flown = flown && field.contains_flying(low);
                gap = gap || !field.contains(low);
            }
            CHECK(flown && gap);
            // Its systems: SystemTickets shared, the shield and autodefense none.
            double total = 0;
            int scored = 0;
            for (const SpaceSystem& sys : field.space_systems) {
                if (sys.owner_team == ship.team && sys.destructible >= 0) {
                    total += sys.tickets;
                    scored += sys.tickets > 0 ? 1 : 0;
                    CHECK(ship.contains(field.destructibles[size_t(sys.destructible)].center));
                }
            }
            CHECK(std::abs(total - orbital_system_tickets) < 1e-6 && scored >= 7);
        }
        CHECK(hangars[0] == 1 && hangars[1] == 1);
        // Every ship that starts in a hangar faces out of it, toward the
        // battle: flown straight ahead, nothing a ship hits until it's past
        // its capital ship's box, and the battle ahead of it, not behind or
        // off to its side (a player's report approved by the owner,
        // 2026-12-29, report 364: "providence is backwards on geonosis
        // orbital assault, the default ship spawns facing away from the
        // battle field"; the Providence's hangar is open at both ends).
        // Its loaners' spawns and its summon pads alike (a pad deep in a
        // belly hangar launches down and out, hangar_launch, so only a
        // loaner's way ahead is flown here).
        const auto faces_out = [&](const char* what, Vec3 from, double yaw, int team, bool flown_out) {
            const CapitalShip& ship =
                field.capital_ships[0].team == team ? field.capital_ships[0] : field.capital_ships[1];
            const Vec3 fwd{-std::sin(yaw), 0, -std::cos(yaw)};  // a game yaw of 0 faces -z
            Vec3 toward = middle - ship.at;
            toward.y = 0;
            toward = toward * (1.0 / std::sqrt(toward.dot(toward)));
            const Vec3 start = from + Vec3{0, 2.0, 0};
            Vec3 end = start;
            while (ship.contains(end) && (end - start).length() < 600) end = end + fwd * 10.0;
            const bool clear =
                !flown_out || (!ship.contains(end) && !world->raycast_hit(start, end + fwd * 20.0, blocks_vehicles));
            const double ahead = fwd.dot(toward);
            if (!clear || ahead < 0.5) {
                std::printf("FAIL %s: team %d's %s at %.1f %.1f %.1f faces %.0f deg off the battle%s\n", file, team, what,
                            from.x, from.y, from.z, std::acos(std::clamp(ahead, -1.0, 1.0)) * 180.0 / 3.14159265358979,
                            clear ? "" : ", into its hangar's walls");
            }
            CHECK(clear && ahead >= 0.5);
        };
        int hangar_ships = 0;
        for (const VehicleSpawn& spawn : field.vehicle_spawns) {
            if (spawn.post < 0 || size_t(spawn.post) >= field.posts.size() || !field.posts[size_t(spawn.post)].aboard) {
                continue;
            }
            const int team = field.posts[size_t(spawn.post)].owner;
            const int v = spawn.vehicle[size_t(team)];
            if (v < 0 || field.vehicles[size_t(v)].kind != VehicleKind::flyer) continue;
            ++hangar_ships;
            faces_out(field.vehicles[size_t(v)].name.c_str(), spawn.position, spawn.yaw, team, true);
        }
        CHECK(hangar_ships >= 4);
        {
            const HangarPlan pads = plan_hangars(field, *world);
            int hangar_pads = 0;
            for (const ShipPad& pad : pads.pads) {
                if (pad.post >= 0) continue;
                ++hangar_pads;
                faces_out("summon pad", pad.position, pad.yaw, pad.team, false);
            }
            CHECK(hangar_pads >= 2);
        }
        // The pilots' box inside the terrain, by 10 m and more: at its edge a
        // flyer is stopped dead (World::clamp), and the stop hurts it.
        CHECK(field.fly_bounds.has_value());
        if (field.fly_bounds) {
            const auto& b = *field.fly_bounds;
            for (const Vec3 corner : {Vec3{b[0] - 10, 0, b[1] - 10}, Vec3{b[2] + 10, 0, b[3] + 10}}) {
                const Vec3 kept = world->clamp(corner);
                CHECK(std::abs(kept.x - corner.x) < 1e-6 && std::abs(kept.z - corner.z) < 1e-6);
            }
        }
        // The ground pads: each level and clear, and its post's holder's.
        const HangarPlan plan = plan_hangars(field, *world);
        int ground_pads = 0;
        for (const ShipPad& pad : plan.pads) {
            if (pad.post < 0) continue;
            ++ground_pads;
            double lo = 1e9, hi = -1e9;
            bool clear = true;
            for (int k = 0; k < 24; ++k) {
                for (const double r : {0.0, pad.radius * 0.5, pad.radius}) {
                    const double x = pad.position.x + r * std::cos(k * 0.2618), z = pad.position.z + r * std::sin(k * 0.2618);
                    const double h = world->terrain().height_at(x, z);
                    lo = std::min(lo, h);
                    hi = std::max(hi, h);
                    const auto above = world->raycast_hit({x, h + 40, z}, {x, h - 1, z}, blocks_vehicles);
                    const bool here = !(above && above->t < 39.0 / 41.0) && !field.harmful({x, h + 0.5, z});
                    if (!here) std::printf("  pad %.0f %.0f: blocked at %.1f %.1f (%s)\n", pad.position.x, pad.position.z, x, z, above ? "something over it" : "harmful");
                    clear = clear && here;
                }
            }
            // Trees and rocks too (trunks: what a ray straight down never meets).
            const double h0 = world->terrain().height_at(pad.position.x, pad.position.z);
            if (world->overlaps_walls({pad.position.x, h0, pad.position.z}, pad.radius, 6.0, 1.5)) {
                std::printf("  pad %.0f %.0f: a tree, rock or wall on it\n", pad.position.x, pad.position.z);
                clear = false;
            }
            // And off the map's vehicle spawns (a speeder parked on it).
            for (const VehicleSpawn& spawn : field.vehicle_spawns) {
                if (std::hypot(spawn.position.x - pad.position.x, spawn.position.z - pad.position.z) < pad.radius + 4.0 &&
                    std::abs(spawn.position.y - pad.position.y) < 10.0) {
                    std::printf("  pad %.0f %.0f: a vehicle spawn at %.0f %.0f\n", pad.position.x, pad.position.z,
                                spawn.position.x, spawn.position.z);
                    clear = false;
                }
            }
            if (hi - lo > 1.5 || !clear) {
                std::printf("FAIL %s: the pad at %.0f %.0f: %.2f m from level, %s\n", file, pad.position.x,
                            pad.position.z, hi - lo, clear ? "clear" : "not clear");
            }
            CHECK(hi - lo <= 1.5 && clear);
            std::vector<PostState> posts(field.posts.size());
            const Vec3 feet = pad.position + Vec3{0, 0.1, 0};
            CHECK(!pad_at(plan, feet, 0, posts));  // neutral: no one's
            posts[size_t(pad.post)].owner = 1;
            const auto mine = pad_at(plan, feet, 1, posts);
            CHECK(mine && plan.pads[*mine].post == pad.post && !pad_at(plan, feet, 0, posts));
        }
        CHECK(ground_pads == 4);
        // The bots' ways (O4). From each hangar's spawn points, walked to a
        // summon pad of its side (on the hangar's own deck: the nav grid
        // reaches up into the ships' boxes).
        const NavGrid nav(*world, field);
        for (const CommandPost& post : field.posts) {
            if (!post.aboard) continue;
            for (const Vec3& from : post.spawn_points) {
                const Vec3 feet{from.x, world->support_at(from.x, from.z, from.y + 1, 0.5).height, from.z};
                double nearest = 1e9;
                for (const ShipPad& pad : plan.pads) {
                    if (pad.post >= 0 || pad.team != post.owner) continue;
                    const auto path = nav.find_path(feet, pad.position);
                    nearest = std::min(nearest, ((path.empty() ? feet : path.back()) - pad.position).length());
                }
                if (nearest >= 2.0) {
                    std::printf("FAIL %s: hangar spawn %.1f %.1f %.1f: no route to a pad (%.1f m short)\n", file, from.x,
                                from.y, from.z, nearest);
                }
                CHECK(nav.walkable(feet) && nearest < 2.0);
            }
        }
        // From each hangar pad, a way out its hull clears (an X-wing's 12 m
        // wingspan; a Mon Calamari cruiser's mouth is narrower than its bay).
        VehicleClass fighter;
        fighter.bounds_min = {-6, 0, -6};
        fighter.bounds_max = {6, 3, 6};
        for (const ShipPad& pad : plan.pads) {
            if (pad.post >= 0) continue;
            const CapitalShip& ship = field.capital_ships[0].team == pad.team ? field.capital_ships[0] : field.capital_ships[1];
            Vec3 out = middle - ship.at;
            out.y = 0;
            out = out * (1.0 / std::sqrt(out.dot(out)));
            const Vec3 d = hangar_launch(*world, ship, pad.position, out, fighter);
            const Vec3 from = pad.position + Vec3{0, 2.0, 0};
            Vec3 end = from;
            while (ship.contains(end) && (end - from).length() < 600) end = end + d * 10.0;
            const bool clear = !ship.contains(end) && !world->raycast_hit(from, end + d * 20.0, blocks_vehicles);
            if (!clear) std::printf("FAIL %s: no way out of the hangar from the pad at %.1f %.1f %.1f\n", file, pad.position.x, pad.position.y, pad.position.z);
            CHECK(clear);
        }
        // Each system inside a ship (no shield covers it): somewhere beside it
        // to fire on it from, walked to from its hangar's deck, and where the
        // walk ends it's in sight (a shield generator's nearest spot can be
        // down in its pit, a floor below the walkway round it, with no way
        // down: not that one).
        const std::vector<std::optional<Vec3>> spots = boarding_spots(*world, nav, field);
        for (const SpaceSystem& sys : field.space_systems) {
            if (sys.destructible < 0) continue;
            const bool inside = std::none_of(field.shield_links.begin(), field.shield_links.end(), [&](const ShieldLink& l) {
                return std::find(l.targets.begin(), l.targets.end(), sys.destructible) != l.targets.end();
            });
            if (!inside) continue;
            const CapitalShip& ship = field.capital_ships[0].team == sys.owner_team ? field.capital_ships[0] : field.capital_ships[1];
            const Vec3 deck{ship.at.x, world->support_at(ship.at.x, ship.at.z, ship.at.y, 0.5).height, ship.at.z};
            const Vec3 c = field.destructibles[size_t(sys.destructible)].center;
            const std::optional<Vec3> spot = spots[size_t(sys.destructible)];
            const auto path = spot ? nav.find_path(deck, *spot) : std::vector<Vec3>{};
            const Vec3 end = path.empty() ? deck : path.back();
            const auto sight = world->raycast_hit(end + Vec3{0, 1.6, 0}, c);
            const bool reached = spot && !path.empty() && (end - *spot).length() < 1.5 && sight &&
                                 sight->destructible == sys.destructible;
            if (!reached) {
                std::printf("FAIL %s: team %d's %s: %s (spot %.1f %.1f %.1f, the walk ends %.1f %.1f %.1f)\n", file,
                            sys.owner_team, sys.kind.c_str(), spot ? "not fired on" : "nowhere to fire from",
                            spot ? spot->x : 0.0, spot ? spot->y : 0.0, spot ? spot->z : 0.0, end.x, end.y, end.z);
            }
            CHECK(reached);
        }
        // Losing a ship: each scored system its share, then 50 more, and
        // its hangar neutral; the battle goes on.
        Conquest match(field);
        for (int i = 0; i < 2000 && match.state().phase != Phase::live; ++i) match.step(0.05, {}, 1);
        CHECK(match.state().phase == Phase::live);
        int hangar = -1;
        for (size_t i = 0; i < field.posts.size(); ++i) {
            if (field.posts[i].aboard && field.posts[i].owner == 0) hangar = int(i);
        }
        std::vector<int> scored;
        for (const SpaceSystem& sys : field.space_systems) {
            if (sys.owner_team == 0 && sys.tickets > 0) scored.push_back(sys.destructible);
        }
        for (size_t k = 0; k < scored.size(); ++k) {
            // Its shield down first: the pool's generator destroyed (it costs nothing).
            for (const ShieldLink& link : field.shield_links) {
                if (link.controller >= 0 && std::find(link.targets.begin(), link.targets.end(), scored[k]) != link.targets.end() &&
                    match.damage_destructible(size_t(link.controller), 1e12)) {
                    const double before = match.state().tickets[0];
                    CHECK(match.system_destroyed(size_t(link.controller)) == -1 && match.state().tickets[0] == before);
                }
            }
            const double before = match.state().tickets[0];
            CHECK(match.damage_destructible(size_t(scored[k]), 1e12));
            const int lost = match.system_destroyed(size_t(scored[k]));
            const bool last = k + 1 == scored.size();
            CHECK(lost == (last ? 0 : -1) && match.ship_lost(0) == last);
            const double cost = before - match.state().tickets[0];
            CHECK(cost > 3 && cost < (last ? 80 : 25));
        }
        CHECK(std::abs(match.state().tickets[0] - (orbital_tickets - orbital_system_tickets - orbital_ship_loss_tickets)) < 1e-6);
        CHECK(match.state().tickets[1] == orbital_tickets && !match.ship_lost(1));
        CHECK(hangar >= 0 && match.state().posts[size_t(hangar)].owner == -1);
        CHECK(match.state().phase == Phase::live);
    }
}

} // namespace

#ifdef _WIN32
// For the opt-in live run: a crash prints where (with debug info).
LONG WINAPI print_crash(EXCEPTION_POINTERS* info) {
    std::fprintf(stderr, "CRASH: exception 0x%08lx at %p\n", info->ExceptionRecord->ExceptionCode,
                 info->ExceptionRecord->ExceptionAddress);
    HANDLE process = GetCurrentProcess();
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
    SymInitialize(process, nullptr, TRUE);
    void* frames[48];
    const USHORT count = CaptureStackBackTrace(0, 48, frames, nullptr);
    alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 256];
    for (USHORT i = 0; i < count; ++i) {
        auto* symbol = reinterpret_cast<SYMBOL_INFO*>(buffer);
        symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        symbol->MaxNameLen = 255;
        DWORD64 displacement = 0;
        IMAGEHLP_LINE64 line{};
        line.SizeOfStruct = sizeof(line);
        DWORD line_displacement = 0;
        const DWORD64 address = DWORD64(frames[i]);
        const bool named = SymFromAddr(process, address, &displacement, symbol);
        const bool lined = SymGetLineFromAddr64(process, address, &line_displacement, &line);
        std::fprintf(stderr, "  #%u %s  %s:%lu\n", i, named ? symbol->Name : "?", lined ? line.FileName : "?",
                     lined ? line.LineNumber : 0);
    }
    std::fflush(stderr);
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

int main() {
#ifdef _WIN32
    if (std::getenv("SWBFO_STAGE11_E2E") != nullptr) {
        AddVectoredExceptionHandler(1, [](EXCEPTION_POINTERS* info) -> LONG {
            if (info->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
                print_crash(info);
            }
            return EXCEPTION_CONTINUE_SEARCH;
        });
    }
#endif
    const auto dir = write_field();
    test_loading_modes(dir);
    test_ctf_rules(dir);
    test_one_flag_and_return(dir);
    test_capture_region_reach();
    test_deathmatch_and_time_limit(dir);
    test_wire();
    test_telemetry();
    test_real_roster();
    test_live_hub_e2e();
    return swbfo::test::finish("modes_test");
}
