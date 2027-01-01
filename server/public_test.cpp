// The public galaxy data: sides, the status file, and the read-only export (docs/BACKEND.md).
// Run from the repo root (it reads game/professions/professions.ini).

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include <sqlite3.h>

#include "public_export.h"
#include "public_status.h"
#include "swbfo/core/awards.h"
#include "swbfo/core/client.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/pvp.h"
#include "swbfo/core/server.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using namespace swbfo::pub;

namespace {

struct TempFiles {
    std::filesystem::path db = std::filesystem::temp_directory_path() / "swbfo_public_test.sqlite";
    std::filesystem::path status = std::filesystem::temp_directory_path() / "swbfo_public_test_status.json";
    TempFiles() { remove(); }
    ~TempFiles() { remove(); }
    void remove() const {
        for (const char* suffix : {"", "-wal", "-shm"}) std::filesystem::remove(db.string() + suffix);
        std::filesystem::remove(status);
        std::filesystem::remove(status.string() + ".tmp");
    }
};

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

void test_allegiance() {
    PvpFlag none;
    CHECK(allegiance_of(none, {}, 1000) == "none");
    CHECK(allegiance_of(none, {{"empire", 0}, {"rebellion", 0}}, 1000) == "none");
    CHECK(allegiance_of(none, {{"empire", 500}, {"rebellion", 2500}, {"republic", -9000}}, 1000) == "rebellion");
    CHECK(allegiance_of(none, {{"empire", -500}}, 1000) == "none");
    CHECK(allegiance_of(none, {{"town:theed", 9000}}, 1000) == "none");  // towns and guilds aren't sides
    // A flag wins over standing.
    PvpFlag flag;
    flag.side = 1;  // the Empire
    flag.kind = PvpFlagKind::quartermaster;
    CHECK(allegiance_of(flag, {{"rebellion", 9000}}, 1000) == "empire");
    // A battle's flag that has run out goes back to what it was.
    PvpFlag battle;
    battle.side = 3;
    battle.kind = PvpFlagKind::battle;
    battle.battle_ends_at = 500;
    battle.prior_side = -1;
    CHECK(allegiance_of(battle, {{"republic", 100}}, 1000) == "republic");
    CHECK(allegiance_of(battle, {{"republic", 100}}, 400) == "separatists");
}

void test_status_json_and_file() {
    PublicStatus status;
    status.time = 1700000000;
    status.protocol = 7;
    status.version = "0.1\"x";
    status.uptime = 3600.9;
    status.players = 3;
    status.planets = {{"Tatooine", 2}, {"Naboo", 1}};
    for (const std::string& key : faction_keys()) status.factions[key] = 0;
    status.factions["empire"] = 2;
    status.factions["none"] = 1;
    status.battles = 1;
    status.battle_players = 4;
    status.queued = 2;
    const std::string json = status_json(status);
    CHECK(has(json, "\"time\":1700000000") && has(json, "\"version\":\"0.1\\\"x\"") && has(json, "\"uptime\":3600"));
    CHECK(has(json, "\"planets\":[{\"name\":\"Tatooine\",\"players\":2},{\"name\":\"Naboo\",\"players\":1}]"));
    CHECK(has(json, "\"factions\":{\"rebellion\":0,\"empire\":2,\"republic\":0,\"separatists\":0,\"none\":1}"));
    CHECK(has(json, "\"battles\":{\"running\":1,\"players\":4,\"queued\":2}"));

    // Written through a temporary file and a rename: the file is whole and no temp is left behind.
    TempFiles files;
    CHECK(write_file_atomic(files.status, json));
    CHECK(read_file(files.status) == json);
    CHECK(write_file_atomic(files.status, "{\"time\":1}"));
    CHECK(read_file(files.status) == "{\"time\":1}");
    CHECK(!std::filesystem::exists(files.status.string() + ".tmp"));
    CHECK(!write_file_atomic(files.status.parent_path() / "no_such_dir" / "x.json", "{}"));
}

// A real server with a player online and a Game Master, and what the status says about them.
void test_collect_status() {
    TempFiles files;
    SqliteCharacterStore store(files.db);
    const Heightfield ground(101, 1.0, -50, -50, std::vector<float>(101 * 101, 2.0f));
    World world(ground);
    net::LoopbackHub hub;
    net::LoopbackLink link(hub, {1, 1});
    ServerConfig config;
    GameServer server(link, world, config, &store);

    net::LoopbackLink p1_link(hub, {2, 2}), p2_link(hub, {2, 3});
    GameClient trooper(p1_link, world, ClientConfig{.server = {1, 1}, .name = "Trooper"});
    GameClient master(p2_link, world, ClientConfig{.server = {1, 1}, .name = "Quartermaster"});
    for (double now = 0; now < 1.0; now += 1.0 / 60) {
        trooper.update(now);
        master.update(now);
        server.update(now);
    }
    CHECK(trooper.spawned() && master.spawned());
    // The trooper stands with the Empire; the other is a Game Master.
    const auto t = store.find_by_name("Trooper");
    const auto m = store.find_by_name("Quartermaster");
    CHECK(t && m);
    store.save_reputation(t->id, {{"empire", 4000}});
    store.set_extra(m->id, "gm", "1");

    StatusSources sources;
    sources.store = &store;
    sources.planets.push_back({"Tatooine", &server, nullptr});
    const PublicStatus status = collect_status(sources, 1700000000, 12.5);
    CHECK(status.players == 1 && status.planets.size() == 1 && status.planets[0].players == 1);
    CHECK(status.factions.at("empire") == 1 && status.factions.at("none") == 0 && status.factions.at("rebellion") == 0);
    const std::string json = status_json(status);
    CHECK(!has(json, "Trooper") && !has(json, "Quartermaster"));  // no names in the status
}

// Everything a character is, written the way the server writes it.
void fill_database(SqliteCharacterStore& store, int64_t now) {
    const auto make = [&](const char* name, int64_t faction_points, int64_t experience) {
        CharacterRecord record = store.create(name, {123.5, 4, -987.25}, 1);
        record.species = "wookiee";
        store.save(std::span(&record, 1));
        store.update_economy(record.id, 777777, faction_points, experience, 0);
        store.set_extra(record.id, "account", "4242");
        store.set_extra(record.id, "last_login", std::to_string(now - 3600));
        return record.id;
    };
    const PersistentId han = make("Han_Solo", 1200, 50000);
    store.save_professions(han, std::vector<ProfessionProgress>{{"carbines", 200000}, {"unarmored", 900}});
    store.save_reputation(han, {{"rebellion", 6000}});
    Career career;
    career["matches"] = 10;
    career["wins"] = 6;
    career["kills"] = 120;
    career["deaths"] = 40;
    career["captures"] = 9;
    career["medals"] = 3;
    career["best_streak"] = 11;
    store.set_extra(han, "career", encode_career(career));
    store.save_quests(han, std::vector<QuestProgress>{{"quest_a", 3, 0, true}, {"quest_b", 1, 0, false}});
    // A slot machine record with its net's peak and trough (bug report 236): net -810.
    store.set_extra(han, "slots_lifetime", "382 25780 24970 1500 -2000");

    const PersistentId rex = make("rex", 0, 100);
    store.save_professions(rex, std::vector<ProfessionProgress>{{"carbines", 50}});
    PvpFlag flag;
    flag.side = 2;
    flag.kind = PvpFlagKind::quartermaster;
    store.set_extra(rex, "pvp_flag", encode_pvp_flag(flag));
    store.set_extra(rex, "last_login", std::to_string(now - 20 * 24 * 3600));  // away for weeks
    // Records from before the peak and trough were kept: they start from the net (and 0).
    store.set_extra(rex, "slots_lifetime", "10 100 160");    // net +60
    store.set_extra(rex, "roulette_lifetime", "4 40 0");     // net -40
    store.set_extra(rex, "arcade_brickbreaker", "4210 3");   // (the best of 3 plays)

    const PersistentId gm = make("Admin_Person", 99999, 999999);  // a Game Master: left out
    store.set_extra(gm, "gm", "1");
    store.save_professions(gm, std::vector<ProfessionProgress>{{"carbines", 999999}});
    make("nobody", 0, 0);  // no side, no profession, nothing to rank

    const PersistentId owner = make("Owner_Person", 88888, 888888);  // on a staff account: left out
    store.set_extra(owner, "account", "7");
    store.save_professions(owner, std::vector<ProfessionProgress>{{"carbines", 888888}});
    const CharacterRecord probe = store.create("Probe_Person", {}, 1);  // no account: left out
    store.update_economy(probe.id, 0, 66666, 0, 0);
}

// The houses' Quality Score boards: each person's best house, decor only.
void test_houses() {
    TempFiles files;
    const int64_t now = 1700000000;
    ProfessionBook book;
    book.load("game/professions/professions.ini");
    ItemCatalog catalog;
    catalog.load("game/items/swg_catalog.ini");
    StructureBook types;
    for (const auto& [id, kind] : {std::pair{"home", StructureKind::house}, {"factory", StructureKind::factory}}) {
        StructureType t;
        t.id = id;
        t.name = id;
        t.kind = kind;
        types.add(t);
    }
    {
        SqliteCharacterStore store(files.db);
        fill_database(store, now);
        const auto put_up = [&](const char* who, int type, StructureState state, int pieces, int quality, ItemGrade grade) {
            StructureRecord s;
            s.planet = std::string(who) == "rex" ? "yavin4" : "Naboo";
            s.type = types.types()[size_t(type)].id;
            s.placed.owner = store.find_by_name(who)->id;
            s.placed.owner_name = who;
            s.placed.state = state;
            s.placed.placed_at = now;
            const uint64_t id = store.create_structure(s).placed.id;
            for (int i = 0; i < pieces; ++i) {
                StructureItem piece;
                piece.structure = id;
                piece.item.def_id = "decor_all_bed_lg_s1";
                piece.item.grade = grade;
                piece.item.color_json = "{\"quality\":\"" + std::to_string(quality) + "\"}";
                store.add_structure_item(piece);
                piece.container = 1;  // (kept in storage: not counted)
                store.add_structure_item(piece);
            }
            StructureItem chest;  // (storage has no quality)
            chest.structure = id;
            chest.item.def_id = "decor_all_toolchest_med_s01";
            chest.item.grade = ItemGrade::exceptional;
            store.add_structure_item(chest);
        };
        // Han: one of 25 at 60, one of 2 at 100. rex: 24 at 70, too few for an average.
        put_up("Han_Solo", 0, StructureState::standing, 25, 60, ItemGrade::fine);
        put_up("Han_Solo", 0, StructureState::standing, 2, 100, ItemGrade::exceptional);
        put_up("rex", 0, StructureState::standing, 24, 70, ItemGrade::fine);
        // Not counted: a factory, a condemned house, a Game Master's.
        put_up("rex", 1, StructureState::standing, 60, 75, ItemGrade::fine);
        put_up("rex", 0, StructureState::condemned, 60, 75, ItemGrade::fine);
        put_up("Admin_Person", 0, StructureState::standing, 60, 75, ItemGrade::fine);
    }
    ExportOptions options;
    options.database = files.db;
    options.professions = &book;
    options.catalog = &catalog;
    options.structures = &types;
    options.now = now;
    const std::string json = export_public(options);
    CHECK(has(json, "\"id\":\"house_total\",\"title\":\"House quality, total\",\"unit\":\"quality\",\"entries\":"
                    "[{\"name\":\"rex\",\"faction\":\"republic\",\"value\":1680,\"detail\":\"Yavin 4\"},"
                    "{\"name\":\"Han_Solo\",\"faction\":\"rebellion\",\"value\":1500,\"detail\":\"Naboo\"}]"));
    CHECK(has(json, "\"id\":\"house_average\",\"title\":\"House quality, average\",\"unit\":\"quality\",\"entries\":"
                    "[{\"name\":\"Han_Solo\",\"faction\":\"rebellion\",\"value\":60.0,\"detail\":\"Naboo\"}]"));
}

void test_export() {
    TempFiles files;
    const int64_t now = 1700000000;
    ProfessionBook book;
    book.load("game/professions/professions.ini");
    {
        SqliteCharacterStore store(files.db);
        fill_database(store, now);
        // The live server is still writing: a second, read-only connection reads a consistent state.
        ExportOptions options;
        options.database = files.db;
        options.professions = &book;
        options.now = now;
        options.hidden_accounts = {7};
        const std::string json = export_public(options);

        // Privacy: nothing the public mustn't see.
        for (const char* secret : {"4242", "777777", "credits", "123.5", "987.25", "account", "email", "Admin_Person",
                                   "Owner_Person", "Probe_Person", "88888", "66666",
                                   "last_login", "position", "x\":"}) {
            CHECK(!has(json, secret));
        }
        CHECK(has(json, "\"status\":{\"online\":false}"));  // no status file given
        CHECK(has(json, "\"generated\":1700000000"));

        // Faction balance: Han stands with the Rebellion, rex is flagged for the Republic, "nobody" is neutral.
        CHECK(has(json, "\"factions\":{\"characters\":{\"rebellion\":1,\"empire\":0,\"republic\":1,\"separatists\":0,\"none\":1},"
                        "\"active_7d\":{\"rebellion\":1,\"empire\":0,\"republic\":0,\"separatists\":0,\"none\":1}}"));
        // (nobody's last_login is today's, rex's weeks ago: only those who logged in within 7 days count.)

        // Leaderboards: only real data, no Game Masters, no zeros.
        CHECK(has(json, "\"id\":\"level\"") && has(json, "\"id\":\"kills\",\"title\":\"Battle kills\",\"unit\":\"kills\",\"entries\":"
                                                          "[{\"name\":\"Han_Solo\",\"faction\":\"rebellion\",\"value\":120}]"));
        CHECK(has(json, "\"id\":\"faction_points\",\"title\":\"Faction Points\",\"unit\":\"points\",\"entries\":"
                        "[{\"name\":\"Han_Solo\",\"faction\":\"rebellion\",\"value\":1200}]"));
        CHECK(has(json, "\"id\":\"experience\",\"title\":\"Experience\",\"unit\":\"experience\",\"entries\":"
                        "[{\"name\":\"Han_Solo\",\"faction\":\"rebellion\",\"value\":200900},"
                        "{\"name\":\"rex\",\"faction\":\"republic\",\"value\":50}]"));  // (their professions', added up)
        CHECK(has(json, "\"id\":\"quests\"") && has(json, "\"value\":1}"));
        CHECK(has(json, "\"detail\":\"Carbines\"") || has(json, "\"detail\":\"Carbine"));

        // The gambling boards (bug report 236): plays, winnings, highest net, and lowest net
        // (the deepest first, only those below zero).
        CHECK(has(json, "\"id\":\"slots_pulls\",\"title\":\"Slot machine pulls\",\"unit\":\"pulls\",\"entries\":"
                        "[{\"name\":\"Han_Solo\",\"faction\":\"rebellion\",\"value\":382},"
                        "{\"name\":\"rex\",\"faction\":\"republic\",\"value\":10}]"));
        CHECK(has(json, "\"id\":\"slots_won\",\"title\":\"Slot machine winnings\",\"unit\":\"Cr\",\"entries\":"
                        "[{\"name\":\"Han_Solo\",\"faction\":\"rebellion\",\"value\":24970},"
                        "{\"name\":\"rex\",\"faction\":\"republic\",\"value\":160}]"));
        CHECK(has(json, "\"id\":\"slots_net_high\",\"title\":\"Slot machine highest net\",\"unit\":\"Cr\",\"entries\":"
                        "[{\"name\":\"Han_Solo\",\"faction\":\"rebellion\",\"value\":1500},"
                        "{\"name\":\"rex\",\"faction\":\"republic\",\"value\":60}]"));
        CHECK(has(json, "\"id\":\"slots_net_low\",\"title\":\"Slot machine lowest net\",\"unit\":\"Cr\",\"entries\":"
                        "[{\"name\":\"Han_Solo\",\"faction\":\"rebellion\",\"value\":-2000}]"));
        CHECK(has(json, "\"id\":\"arcade_brickbreaker\",\"title\":\"Brickbreaker high score\",\"unit\":\"points\",\"entries\":"
                        "[{\"name\":\"rex\",\"faction\":\"republic\",\"value\":4210}]"));
        CHECK(has(json, "\"id\":\"roulette_spins\",\"title\":\"Roulette spins\",\"unit\":\"spins\",\"entries\":"
                        "[{\"name\":\"rex\",\"faction\":\"republic\",\"value\":4}]"));
        CHECK(has(json, "\"id\":\"roulette_won\",\"title\":\"Roulette winnings\",\"unit\":\"Cr\",\"entries\":[]"));
        CHECK(has(json, "\"id\":\"roulette_net_high\",\"title\":\"Roulette highest net\",\"unit\":\"Cr\",\"entries\":[]"));
        CHECK(has(json, "\"id\":\"roulette_net_low\",\"title\":\"Roulette lowest net\",\"unit\":\"Cr\",\"entries\":"
                        "[{\"name\":\"rex\",\"faction\":\"republic\",\"value\":-40}]"));

        // Profiles: one per listed character; not the Game Master.
        CHECK(has(json, "\"characters\":[{\"name\":\"Han_Solo\",\"species\":\"wookiee\",\"faction\":\"rebellion\""));
        CHECK(has(json, "\"battles\":{\"played\":10,\"wins\":6,\"kills\":120,\"deaths\":40,\"captures\":9,\"medals\":3,"
                        "\"best_streak\":11}"));
        CHECK(has(json, "\"name\":\"rex\"") && has(json, "\"name\":\"nobody\"") && has(json, "\"profiles_dropped\":0"));
        CHECK(has(json, "\"active\":true") && has(json, "\"active\":false"));

        // The store is writable meanwhile (WAL: the reader never blocks the server).
        const CharacterRecord late = store.create("late_joiner", {}, 0);
        store.set_extra(late.id, "account", "4343");
        CHECK(has(export_public(options), "late_joiner"));
    }

    // A fresh status file is carried; a stale one means the server isn't running.
    {
        ExportOptions options;
        options.database = files.db;
        options.professions = &book;
        options.now = now;
        options.status_file = files.status;
        CHECK(write_file_atomic(files.status, "{\"time\":" + std::to_string(now - 30) + ",\"players\":5}\n"));
        CHECK(has(export_public(options), "\"status\":{\"online\":true,\"time\":1699999970,\"players\":5}"));
        CHECK(write_file_atomic(files.status, "{\"time\":" + std::to_string(now - 600) + ",\"players\":5}\n"));
        CHECK(has(export_public(options), "\"status\":{\"online\":false}"));
        CHECK(write_file_atomic(files.status, "not json"));
        CHECK(has(export_public(options), "\"status\":{\"online\":false}"));
        options.status_file = files.status.parent_path() / "missing_status.json";
        CHECK(has(export_public(options), "\"status\":{\"online\":false}"));
    }

    // A database that isn't there is an error, never a new empty one.
    {
        ExportOptions options;
        options.database = files.db.parent_path() / "no_such_database.sqlite";
        options.professions = &book;
        options.now = now;
        bool threw = false;
        try {
            export_public(options);
        } catch (const std::exception&) {
            threw = true;
        }
        CHECK(threw && !std::filesystem::exists(options.database));
    }
}

// Boards hold at most leaderboard_size, and profiles stop at the document's size.
void test_limits() {
    TempFiles files;
    const int64_t now = 1700000000;
    ProfessionBook book;
    book.load("game/professions/professions.ini");
    {
        SqliteCharacterStore store(files.db);
        for (int i = 0; i < 130; ++i) {
            const CharacterRecord record = store.create("player_" + std::to_string(i), {}, 0);
            store.update_economy(record.id, 0, 1000 + i, 0, 0);
            store.set_extra(record.id, "account", std::to_string(100 + i));
        }
    }
    ExportOptions options;
    options.database = files.db;
    options.professions = &book;
    options.now = now;
    const std::string json = export_public(options);
    // 100 entries on the Faction Points board, the richest first.
    const size_t board = json.find("\"id\":\"faction_points\"");
    const size_t end = json.find("]}", board);
    CHECK(board != std::string::npos && end != std::string::npos);
    size_t entries = 0;
    for (size_t at = board; (at = json.find("\"faction\":", at)) != std::string::npos && at < end; ++at) ++entries;
    CHECK(entries == leaderboard_size);
    CHECK(has(json.substr(board, 200), "\"name\":\"player_129\",\"faction\":\"none\",\"value\":1129"));
    // Everyone has a profile (130 of them, well under the size limit).
    CHECK(has(json, "\"profiles_dropped\":0") && has(json, "\"name\":\"player_0\""));
}

}  // namespace

int main() {
    test_allegiance();
    test_status_json_and_file();
    test_collect_status();
    test_export();
    test_houses();
    test_limits();
    return swbfo::test::finish("public_test");
}
