// Character stores (in memory and SQLite), and characters keeping their place
// across a server restart.

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <numbers>
#include <stdexcept>

#include <sqlite3.h>

#include "swbfo/core/client.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/server.h"
#include "swbfo/core/ships.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using swbfo::test::near;

namespace {

// A database file in the temp folder, deleted before and after.
struct TempDatabase {
    std::filesystem::path path = std::filesystem::temp_directory_path() / "swbfo_persistence_test.sqlite";
    TempDatabase() { remove(); }
    ~TempDatabase() { remove(); }
    void remove() const {
        for (const char* suffix : {"", "-wal", "-shm"}) {
            std::filesystem::remove(path.string() + suffix);
        }
    }
};

template <typename F>
bool throws(F f) {
    try {
        f();
        return false;
    } catch (const std::runtime_error&) {
        return true;
    }
}

// The CharacterStore contract, for any implementation.
void test_store(CharacterStore& store) {
    const Vec3 far_away{-3500.123456789012, 5.25, -4800.987654321098};  // doubles survive exactly
    const CharacterRecord a = store.create("alpha", far_away, 1.5f);
    const CharacterRecord b = store.create("beta", {}, 0);
    CHECK(a.id != 0 && b.id > a.id);
    CHECK(store.find(a.id) == a && store.find_by_name("beta") == b);
    CHECK(!store.find(b.id + 100) && !store.find_by_name("gamma"));
    CHECK(throws([&] { store.create("alpha", {}, 0); }));  // names are unique

    CharacterRecord moved = a;
    moved.position = {1, 2, 3};
    moved.yaw = -2.25f;
    store.save(std::span(&moved, 1));
    CHECK(store.find(a.id) == moved);

    // Rich character fields, list_all, and remove.
    CharacterRecord wookiee;
    wookiee.name = "chewie";
    wookiee.position = {10, 0, -20};
    wookiee.yaw = 0.75f;
    wookiee.species = "wookiee";
    wookiee.gender = "male";
    wookiee.location = "Mos Eisley";
    wookiee.appearance = R"({"height":0.9,"hair":-1})";
    const CharacterRecord created_wke = store.create_character(wookiee);
    CHECK(created_wke.id > b.id);
    CHECK(store.find(created_wke.id) == created_wke);
    const auto all = store.list_all();
    CHECK(all.size() == 3);

    // Items, loadouts, and economy.
    const ItemInstance i1 = store.grant_item({0, created_wke.id, "wp_rifle_e11", ItemGrade::fine, "", "{}"});
    const ItemInstance i2 = store.grant_item({0, created_wke.id, "psg_mark1", ItemGrade::standard, "", "{}"});
    CHECK(i1.id != 0 && i2.id > i1.id);
    CHECK(store.list_items(created_wke.id).size() == 2);
    CHECK(store.list_items(created_wke.id)[0].grade == ItemGrade::fine);  // its grade is kept
    // An item's Mk tier is kept.
    const ItemInstance mk7 = store.grant_item({0, created_wke.id, "wp_pistol_dl44", ItemGrade::standard, "", "{}", 1, 7});
    CHECK(mk7.mark == 7);
    const auto with_mk = store.list_items(created_wke.id);
    CHECK(with_mk.size() == 3 && with_mk[2].mark == 7 && with_mk[0].mark == 0);
    CHECK(store.remove_item(mk7.id));

    CharacterLoadout lo;
    lo.slot_index = 0;
    lo.name = "Heavy";
    lo.primary_id = i1.id;
    lo.gear_ids["deflector_shield"] = i2.id;
    lo.appearance_ids["chest"] = 99;
    lo.appearance_hidden = {"helmet", "full_body"};  // its hidden override slots are kept (bug report 318)
    store.save_loadout(created_wke.id, lo);
    const auto loadouts = store.list_loadouts(created_wke.id);
    CHECK(loadouts.size() == 1 && loadouts[0] == lo);
    CHECK(loadouts[0].appearance_hidden == (std::set<std::string>{"full_body", "helmet"}));
    lo.appearance_hidden.clear();  // ...and none, when shown again
    store.save_loadout(created_wke.id, lo);
    CHECK(store.list_loadouts(created_wke.id).at(0).appearance_hidden.empty());

    store.update_economy(created_wke.id, 1500, 320, 450, 1);
    const auto updated_wke = store.find(created_wke.id);
    CHECK(updated_wke && updated_wke->credits == 1500 && updated_wke->faction_points == 320 &&
          updated_wke->experience == 450 && updated_wke->active_loadout == 1);

    CHECK(store.update_item_quantity(i1.id, 450));
    const auto items_after_qty = store.list_items(created_wke.id);
    CHECK(!items_after_qty.empty() && items_after_qty[0].quantity == 450);

    std::map<std::string, int64_t> rep{{"rebellion", 3500}, {"empire", -1750}, {"republic", 0}, {"separatists", 0}};
    store.save_reputation(created_wke.id, rep);
    CHECK(store.list_reputation(created_wke.id) == rep);

    CHECK(store.remove_item(i2.id));
    CHECK(store.list_items(created_wke.id).size() == 1);

    CHECK(store.remove(created_wke.id));
    CHECK(!store.remove(created_wke.id));
    CHECK(!store.find(created_wke.id));
    CHECK(store.list_items(created_wke.id).empty());
    CHECK(store.list_loadouts(created_wke.id).empty());

    // The experience ledger (docs/XP_BALANCE.md, Part 9 step 9): a row adds to
    // what's kept for the same character, hour, profession and source.
    {
        const XpLedgerEntry rows[] = {{42, 500001, "carbines", "kill", 120}, {42, 500000, "medic", "ability", 30},
                                      {43, 500000, "carbines", "kill", 5}};
        store.add_xp_ledger(rows);
        const XpLedgerEntry more[] = {{42, 500001, "carbines", "kill", 80}};
        store.add_xp_ledger(more);
        const std::vector<XpLedgerEntry> mine = store.list_xp_ledger(42);
        const XpLedgerEntry medic{42, 500000, "medic", "ability", 30}, kills{42, 500001, "carbines", "kill", 200};
        CHECK(mine.size() == 2 && mine[0] == medic && mine[1] == kills);
        CHECK(store.list_xp_ledger(43).size() == 1 && store.list_xp_ledger(44).empty());
    }

    // A batch with an unknown character saves nothing.
    CharacterRecord ghost = b;
    ghost.id = b.id + 100;
    CharacterRecord b_moved = b;
    b_moved.position = {9, 9, 9};
    const CharacterRecord batch[] = {b_moved, ghost};
    CHECK(throws([&] { store.save(batch); }));
    CHECK(store.find(b.id) == b);
}

void test_sqlite_file() {
    TempDatabase database;
    PersistentId first = 0;
    {
        SqliteCharacterStore store(database.path);
        test_store(store);
        first = store.find_by_name("alpha")->id;
    }
    // Reopened: everything is still there, and new ids keep counting up.
    {
        SqliteCharacterStore store(database.path);
        const auto alpha = store.find_by_name("alpha");
        CHECK(alpha && alpha->id == first && alpha->position == (Vec3{1, 2, 3}) && alpha->yaw == -2.25f);
        CHECK(store.create("gamma", {}, 0).id > store.find_by_name("beta")->id);
    }
    // A database from a newer build is refused rather than misread.
    {
        sqlite3* db = nullptr;
        sqlite3_open(database.path.string().c_str(), &db);
        sqlite3_exec(db, "PRAGMA user_version = 99", nullptr, nullptr, nullptr);
        sqlite3_close(db);
        CHECK(throws([&] { SqliteCharacterStore store(database.path); }));
    }
    // A database from before hidden override slots (bug report 318): its
    // loadouts table has no appearance_hidden column; opened, it gets one,
    // and every loadout saved before hides nothing.
    {
        TempDatabase old_db;
        PersistentId owner = 0;
        {
            SqliteCharacterStore fresh(old_db.path);
            owner = fresh.create("unhidden", {}, 0).id;
            CharacterLoadout old;
            old.name = "Before";
            old.appearance_ids = {{"helmet", 7}};
            fresh.save_loadout(owner, old);
        }
        sqlite3* db = nullptr;
        CHECK(sqlite3_open(old_db.path.string().c_str(), &db) == SQLITE_OK);
        CHECK(sqlite3_exec(db, "ALTER TABLE loadouts DROP COLUMN appearance_hidden", nullptr, nullptr, nullptr) ==
              SQLITE_OK);
        sqlite3_close(db);

        SqliteCharacterStore reopened(old_db.path);
        auto los = reopened.list_loadouts(owner);
        CHECK(los.size() == 1 && los[0].name == "Before" && los[0].appearance_ids.at("helmet") == 7 &&
              los[0].appearance_hidden.empty());
        los[0].appearance_hidden.insert("helmet");  // and it saves them from then on
        reopened.save_loadout(owner, los[0]);
        CHECK(reopened.list_loadouts(owner).at(0).appearance_hidden == (std::set<std::string>{"helmet"}));
    }
    // A v8 database's cosmetic-only items become the equipment they showed,
    // and its cosmetic override's slots the worn slots (docs/ARMOR.md).
    {
        TempDatabase v8;
        PersistentId owner = 0;
        {
            SqliteCharacterStore fresh(v8.path);
            owner = fresh.create("dresser", {}, 0).id;
            const auto suit = fresh.grant_item({0, owner, "cosmetic_rep_clone_p1", ItemGrade::standard, "", "{}"});
            const auto legs = fresh.grant_item({0, owner, "cosmetic_imp_stormtrooper_pants", ItemGrade::standard, "", "{}"});
            const auto boots = fresh.grant_item({0, owner, "cloth_boots_leather", ItemGrade::standard, "", "{}"});
            CharacterLoadout old;
            old.appearance_ids = {{"full_body", suit.id}, {"pants", legs.id}, {"boots_cosmetic", boots.id}};
            fresh.save_loadout(owner, old);
        }
        sqlite3* db = nullptr;
        CHECK(sqlite3_open(v8.path.string().c_str(), &db) == SQLITE_OK);
        sqlite3_exec(db, "PRAGMA user_version = 8", nullptr, nullptr, nullptr);
        sqlite3_close(db);

        SqliteCharacterStore migrated(v8.path);
        std::vector<std::string> defs;
        for (const ItemInstance& item : migrated.list_items(owner)) defs.push_back(item.def_id);
        CHECK((defs == std::vector<std::string>{"suit_rep_clone_p1", "armor_stormtrooper_leggings", "cloth_boots_leather"}));
        const auto los = migrated.list_loadouts(owner);
        CHECK(los.size() == 1 && los[0].appearance_ids.size() == 3 && los[0].appearance_ids.contains("full_body") &&
              los[0].appearance_ids.contains("leggings") && los[0].appearance_ids.contains("boots"));
    }
    // A v9 database's item qualities become the grades nearest their stats.
    {
        TempDatabase v9;
        PersistentId owner = 0;
        {
            SqliteCharacterStore fresh(v9.path);
            owner = fresh.create("crafter", {}, 0).id;
            for (const char* def : {"wp_rifle_e11", "wp_pistol_dl44", "psg_mark1"}) {
                fresh.grant_item({0, owner, def, ItemGrade::standard, "", "{}"});
            }
        }
        sqlite3* db = nullptr;
        CHECK(sqlite3_open(v9.path.string().c_str(), &db) == SQLITE_OK);
        CHECK(sqlite3_exec(db,
                           "ALTER TABLE items DROP COLUMN grade;"
                           "UPDATE items SET quality = 0.1 WHERE def_id = 'wp_rifle_e11';"
                           "UPDATE items SET quality = 0.9 WHERE def_id = 'wp_pistol_dl44';"
                           "UPDATE items SET quality = 0.6 WHERE def_id = 'psg_mark1';"
                           "PRAGMA user_version = 9;",
                           nullptr, nullptr, nullptr) == SQLITE_OK);
        sqlite3_close(db);

        SqliteCharacterStore migrated(v9.path);
        const auto items = migrated.list_items(owner);
        CHECK(items.size() == 3 && items[0].grade == ItemGrade::flawed && items[1].grade == ItemGrade::fine &&
              items[2].grade == ItemGrade::standard);
    }
    // A v10 database's profession experience is 8x for the 8x curve, then
    // mapped level for level to the 2026-12 curve (schema 12): the same levels.
    // (500 x 8 is Carbines 5 and a sixteenth: 2,480 + 56 on the new; 7 x 8 is
    // 7% of level 1's 516: 36.)
    {
        TempDatabase v10;
        PersistentId owner = 0;
        {
            SqliteCharacterStore fresh(v10.path);
            owner = fresh.create("veteran", {}, 0).id;
            fresh.save_professions(owner, std::vector<ProfessionProgress>{{"carbines", 500}, {"unarmored", 7}});
        }
        sqlite3* db = nullptr;
        CHECK(sqlite3_open(v10.path.string().c_str(), &db) == SQLITE_OK);
        sqlite3_exec(db, "PRAGMA user_version = 10", nullptr, nullptr, nullptr);
        sqlite3_close(db);
        SqliteCharacterStore migrated(v10.path);
        const auto progress = migrated.list_professions(owner);
        CHECK(progress.size() == 2 && profession_xp(progress, "carbines") == 2536 &&
              profession_xp(progress, "unarmored") == 36);
        SqliteCharacterStore again(v10.path);  // once only
        CHECK(profession_xp(again.list_professions(owner), "carbines") == 2536);
    }
    // A v11 database's: mapped only (past 100, by the totals' ratio).
    {
        TempDatabase v11;
        PersistentId owner = 0;
        {
            SqliteCharacterStore fresh(v11.path);
            owner = fresh.create("elder", {}, 0).id;
            fresh.save_professions(owner, std::vector<ProfessionProgress>{{"carbines", 4000}, {"rifles", 661320}});
        }
        sqlite3* db = nullptr;
        CHECK(sqlite3_open(v11.path.string().c_str(), &db) == SQLITE_OK);
        sqlite3_exec(db, "PRAGMA user_version = 11", nullptr, nullptr, nullptr);
        sqlite3_close(db);
        SqliteCharacterStore migrated(v11.path);
        const auto progress = migrated.list_professions(owner);
        CHECK(profession_xp(progress, "carbines") == 2536 && profession_xp(progress, "rifles") == 13140597);
    }
    // A v1 database migrates cleanly to v2, preserving existing characters.
    {
        TempDatabase v1;
        sqlite3* db = nullptr;
        CHECK(sqlite3_open(v1.path.string().c_str(), &db) == SQLITE_OK);
        CHECK(sqlite3_exec(db,
                           "CREATE TABLE characters ("
                           " id INTEGER PRIMARY KEY AUTOINCREMENT,"
                           " name TEXT NOT NULL UNIQUE,"
                           " x REAL NOT NULL, y REAL NOT NULL, z REAL NOT NULL,"
                           " yaw REAL NOT NULL) STRICT;"
                           "INSERT INTO characters (name, x, y, z, yaw) VALUES ('legacy', 1.5, 2.0, -3.5, 0.5);"
                           "PRAGMA user_version = 1;",
                           nullptr, nullptr, nullptr) == SQLITE_OK);
        sqlite3_close(db);

        SqliteCharacterStore migrated(v1.path);
        const auto legacy = migrated.find_by_name("legacy");
        CHECK(legacy && legacy->species == "human" && legacy->gender == "male" && legacy->location == "Mos Eisley");
    }
    // A v2 database migrates cleanly to v3, adding economy columns and item/loadout tables.
    {
        TempDatabase v2;
        sqlite3* db = nullptr;
        CHECK(sqlite3_open(v2.path.string().c_str(), &db) == SQLITE_OK);
        CHECK(sqlite3_exec(db,
                           "CREATE TABLE characters ("
                           " id INTEGER PRIMARY KEY AUTOINCREMENT,"
                           " name TEXT NOT NULL UNIQUE,"
                           " x REAL NOT NULL, y REAL NOT NULL, z REAL NOT NULL,"
                           " yaw REAL NOT NULL,"
                           " species TEXT NOT NULL DEFAULT 'human',"
                           " gender TEXT NOT NULL DEFAULT 'male',"
                           " location TEXT NOT NULL DEFAULT 'Mos Eisley',"
                           " appearance TEXT NOT NULL DEFAULT '{}') STRICT;"
                           "INSERT INTO characters (name, x, y, z, yaw, species) VALUES ('v2char', 0, 0, 0, 0, 'wookiee');"
                           "PRAGMA user_version = 2;",
                           nullptr, nullptr, nullptr) == SQLITE_OK);
        sqlite3_close(db);

        SqliteCharacterStore migrated(v2.path);
        const auto ch = migrated.find_by_name("v2char");
        CHECK(ch && ch->species == "wookiee" && ch->credits == 0 && ch->faction_points == 0);
        const auto granted = migrated.grant_item({0, ch->id, "psg_mark1", ItemGrade::standard, "", "{}", 1, 3});
        CHECK(granted.id > 0 && migrated.list_items(ch->id).size() == 1);
        CHECK(migrated.list_items(ch->id)[0].mark == 3);
    }
}

std::vector<float> flat_heights() {
    return std::vector<float>(101 * 101, 2.0f);  // game x and z: -50..50
}

// One server "process" lifetime: its own store connection, link and server.
struct ServerProcess {
    std::unique_ptr<SqliteCharacterStore> store;
    std::unique_ptr<net::LoopbackLink> link;
    std::unique_ptr<GameServer> server;

    ServerProcess(const std::filesystem::path& db, net::LoopbackHub& hub, const World& world) {
        store = std::make_unique<SqliteCharacterStore>(db);
        link = std::make_unique<net::LoopbackLink>(hub, net::Endpoint{1, 1});
        ServerConfig config;
        config.save_interval = 1;
        server = std::make_unique<GameServer>(*link, world, config, store.get());
    }
};

// Runs a client named `name` for `seconds`, running forward (yaw 0, toward -Z).
struct Player {
    net::LoopbackLink link;
    GameClient client;
    Player(net::LoopbackHub& hub, uint16_t port, const World& world, const std::string& name)
        : link(hub, {2, port}), client(link, world, ClientConfig{.server = {1, 1}, .name = name}) {}
    Player(net::LoopbackHub& hub, uint16_t port, const World& world, ClientConfig config)
        : link(hub, {2, port}), client(link, world, std::move(config)) {}
};

void run(double& now, double seconds, GameServer& server, std::initializer_list<Player*> players, bool forward) {
    for (const double end = now + seconds; now < end; now += 1.0 / 60) {
        for (Player* player : players) {
            player->client.set_input({.forward = forward ? 1.0 : 0.0});
            player->client.update(now);
        }
        server.update(now);
    }
}

void test_restart() {
    TempDatabase database;
    const Heightfield ground(101, 1.0, -50, -50, flat_heights());
    // A low platform (0.3 m up a step) from z = -10 to -30, open toward the
    // spawn: running forward ends up standing on it.
    BuildingCollision platform;
    platform.floors.push_back({{-5, 2.3, -10}, {5, 2.3, -10}, {5, 2.3, -30}});
    platform.floors.push_back({{-5, 2.3, -10}, {5, 2.3, -30}, {-5, 2.3, -30}});
    World world(ground);
    world.add_building(platform, {});
    net::LoopbackHub hub;
    double now = 0;

    // First run: a new character runs 2 s toward -Z and leaves.
    PersistentId id = 0;
    Vec3 left_at;
    {
        ServerProcess process(database.path, hub, world);
        Player trooper(hub, 1, world, "trooper");
        run(now, 0.5, *process.server, {&trooper}, false);
        CHECK(trooper.client.spawned() && trooper.client.character_id() != 0);
        id = trooper.client.character_id();
        const Vec3 spawn = trooper.client.predicted().position;
        run(now, 3.0, *process.server, {&trooper}, true);
        run(now, 0.5, *process.server, {&trooper}, false);
        left_at = trooper.client.predicted().position;
        CHECK(spawn.z - left_at.z > 12 && near(left_at.y, 2.3, 1e-5));  // up on the platform

        // The same name can't join twice.
        Player impostor(hub, 9, world, "trooper");
        run(now, 0.5, *process.server, {&trooper, &impostor}, false);
        CHECK(impostor.client.status() == GameClient::Status::refused && !impostor.client.refusal().empty());

        trooper.client.disconnect();
        run(now, 0.2, *process.server, {}, false);
        CHECK(process.server->client_count() == 0);
    }

    // Restart: the character comes back where it left, on the platform, with
    // the same id.
    {
        ServerProcess process(database.path, hub, world);
        Player trooper(hub, 2, world, "trooper");
        Player rookie(hub, 3, world, "rookie");
        run(now, 0.5, *process.server, {&trooper, &rookie}, false);
        CHECK(trooper.client.spawned() && trooper.client.character_id() == id);
        CHECK(trooper.client.predicted().position == left_at);
        CHECK(rookie.client.character_id() != 0 && rookie.client.character_id() != id);

        // Then the server dies without saving at shutdown: the periodic save
        // (every second here) has kept the character's place.
        run(now, 1.0, *process.server, {&trooper, &rookie}, true);
        run(now, 1.2, *process.server, {&trooper, &rookie}, false);
        left_at = trooper.client.predicted().position;
    }
    {
        SqliteCharacterStore store(database.path);
        const auto saved = store.find(id);
        CHECK(saved && near(saved->position.z, left_at.z) && near(saved->position.x, left_at.x));
    }
}

// A character a server creates takes the look the player brought (protocol
// 68); one it already has keeps its own; one it made before it took looks
// (appearance "{}") takes the player's.
void test_brought_look() {
    TempDatabase database;
    const Heightfield ground(101, 1.0, -50, -50, flat_heights());
    const World world(ground);
    net::LoopbackHub hub;
    double now = 0;
    PersistentId old_id = 0;
    {
        SqliteCharacterStore store(database.path);
        old_id = store.create("old", {}, 0).id;  // as servers made them: human, "{}"
    }
    const auto look = [](const std::string& name, const std::string& species, const std::string& appearance) {
        ClientConfig config{.server = {1, 1}, .name = name};
        config.species = species;
        config.gender = "female";
        config.appearance = appearance;
        return config;
    };
    const auto species_of = [](const Player& p) { return Species(p.client.self().species); };
    PersistentId wook_id = 0;
    {
        ServerProcess process(database.path, hub, world);
        Player wook(hub, 1, world, look("wook", "wookiee", R"({"height":0.8})"));
        Player odd(hub, 2, world, look("odd", "dragon", R"({"height":0.8})"));
        Player old(hub, 3, world, look("old", "trandoshan", R"({"height":0.2})"));
        run(now, 0.5, *process.server, {&wook, &odd, &old}, false);
        CHECK(wook.client.spawned() && species_of(wook) == Species::wookiee);
        CHECK(wook.client.self().appearance == R"({"height":0.8})");
        CHECK(odd.client.spawned() && species_of(odd) == Species::human);  // no such species: the defaults
        CHECK(old.client.character_id() == old_id && species_of(old) == Species::trandoshan);
        wook_id = wook.client.character_id();
        {
            // Created with it: in the store before anything saves.
            SqliteCharacterStore store(database.path);
            const auto saved = store.find(wook_id);
            CHECK(saved && saved->species == "wookiee" && saved->gender == "female" &&
                  saved->appearance == R"({"height":0.8})");
        }
        for (Player* p : {&wook, &odd, &old}) {
            p->client.disconnect();
        }
        run(now, 0.2, *process.server, {}, false);
    }
    {
        // Back with another look in hand: the characters keep theirs.
        ServerProcess process(database.path, hub, world);
        Player wook(hub, 4, world, look("wook", "human", "{}"));
        Player old(hub, 5, world, look("old", "human", R"({"height":0.5})"));
        run(now, 0.5, *process.server, {&wook, &old}, false);
        CHECK(wook.client.character_id() == wook_id && species_of(wook) == Species::wookiee);
        CHECK(old.client.character_id() == old_id && species_of(old) == Species::trandoshan);
        CHECK(old.client.self().appearance == R"({"height":0.2})");
    }
}

// The creator's starting gear rides in the appearance it sends
// ("starter": items.h take_starter_choice): a character the server makes
// keeps it apart (the starter_kit extra, which ensure_starter_kit grants
// from) and saves the look alone. A character made on this join takes the
// NewCharacter = yes quests (Getting Started's and the Legacy's leads, both
// in the journal); one coming back doesn't.
void test_starting_gear() {
    TempDatabase database;
    const Heightfield ground(101, 1.0, -50, -50, flat_heights());
    const World world(ground);
    net::LoopbackHub hub;
    double now = 0;
    QuestBook book;
    for (const char* id : {"lead_one", "lead_two"}) {
        QuestDef lead;
        lead.id = id;
        lead.title = id;
        lead.start = true;
        lead.line = std::string(id) == "lead_one" ? "starter" : "legacy";
        QuestStep talk;
        talk.kind = QuestStepKind::talk_to;
        talk.npc = "Nobody Here";
        talk.text = "Talk to nobody";
        lead.steps.push_back(talk);
        book.add(lead);
    }
    QuestDef other;
    other.id = "not_a_lead";
    other.title = "Not a lead";
    other.giver = "Nobody Here";
    QuestStep talk;
    talk.kind = QuestStepKind::talk_to;
    talk.npc = "Nobody Here";
    other.steps.push_back(talk);
    book.add(other);
    ClientConfig config{.server = {1, 1}, .name = "kitted"};
    config.species = "human";
    config.gender = "male";
    config.appearance = R"({"height":0.6,"starter":"launcher,heavy,vibroblade"})";
    PersistentId id = 0;
    const auto journal = [&](PersistentId who) {
        SqliteCharacterStore store(database.path);
        std::set<std::string> ids;
        for (const QuestProgress& p : store.list_quests(who)) ids.insert(p.id);
        return ids;
    };
    {
        ServerProcess process(database.path, hub, world);
        process.server->set_quests(&book, {}, {});
        Player player(hub, 1, world, config);
        run(now, 0.5, *process.server, {&player}, false);
        CHECK(player.client.spawned());
        id = player.client.character_id();
        CHECK(player.client.self().appearance == R"({"height":0.6})");
        player.client.disconnect();
        run(now, 0.2, *process.server, {}, false);
    }
    {
        SqliteCharacterStore store(database.path);
        const auto saved = store.find(id);
        CHECK(saved && saved->appearance == R"({"height":0.6})");
        CHECK(store.get_extra(id, starter_kit_key) == "launcher,heavy,vibroblade");
    }
    CHECK(journal(id) == (std::set<std::string>{"lead_one", "lead_two"}));
    {
        // Back, the leads done with (dropped): not given again.
        {
            SqliteCharacterStore store(database.path);
            store.save_quests(id, {});
        }
        ServerProcess process(database.path, hub, world);
        process.server->set_quests(&book, {}, {});
        Player player(hub, 2, world, config);
        run(now, 0.5, *process.server, {&player}, false);
        CHECK(player.client.character_id() == id);
        player.client.disconnect();
        run(now, 0.2, *process.server, {}, false);
    }
    CHECK(journal(id).empty());
}

// Saved items of retired ids (items.h RetiredItem; the owner, 2026-12-29,
// report 349: a "bp armor chitin" left over from a removed blueprint showed
// as a weapon he couldn't get rid of). A replaced one keeps its row, grade,
// Mk and loadout slot under its new id; a refunded one is taken out of the
// inventory, the bank, every loadout and ship loadout, and its price (times
// its stack) given back, told once in chat; a house's and the Bazaar's go
// back to their owner and are refunded at their next login. An id that's
// neither in the catalog nor retired is kept, and can be destroyed.
void test_retired_items() {
    TempDatabase database;
    const std::filesystem::path ini = std::filesystem::temp_directory_path() / "swbfo_retired_items_test.ini";
    {
        std::ofstream out(ini);
        out << "[item]\nId = wp_new_rifle\nName = New Rifle\nKind = weapon\nArchetype = rifle_auto\n\n"
               "[item]\nId = rescue_beacon\nName = Rescue Beacon\nKind = supply\nNoDestroy = yes\n\n"
               "[retired]\nId = wp_old_rifle\nName = Old Rifle\nReplacedBy = wp_new_rifle\n\n"
               "[retired]\nId = bp_old_set\nName = Blueprint: Old Set\nReason = Old Set is a basic set now\n"
               "RefundCredits = 8000\n\n"
               "[retired]\nId = old_token\nName = Old Token\nRefundFactionPoints = 5\n";
    }
    ItemCatalog catalog;
    catalog.load(ini);
    CHECK(catalog.find("bp_old_set") == nullptr && catalog.retired("bp_old_set") != nullptr);
    CHECK(catalog.retired("wp_new_rifle") == nullptr && catalog.retired("zz_gone") == nullptr);
    CHECK(catalog.retired("wp_old_rifle") && catalog.retired("wp_old_rifle")->replaced_by == "wp_new_rifle");
    // Bad entries fail the load: replaced and refunded at once, a replacement
    // the catalog lacks, no Id.
    for (const char* bad : {"[retired]\nId = a\nReplacedBy = wp_new_rifle\nRefundCredits = 5\n",
                            "[retired]\nId = a\nReplacedBy = zz_nothing\n", "[retired]\nName = a\n"}) {
        const std::filesystem::path worse = std::filesystem::temp_directory_path() / "swbfo_retired_bad.ini";
        {
            std::ofstream out(worse);
            out << "[item]\nId = wp_new_rifle\nKind = weapon\nArchetype = rifle_auto\n\n" << bad;
        }
        ItemCatalog broken;
        CHECK(throws([&] { broken.load(worse); }));
        std::filesystem::remove(worse);
    }

    // The bank's list on its own: the rifle renamed, the blueprints out, counted.
    {
        RetiredMigration m;
        std::vector<ItemInstance> bank{{1, 9, "wp_old_rifle"}, {2, 9, "bp_old_set"}, {3, 9, "zz_gone"},
                                       {4, 9, "wp_new_rifle"}};
        CHECK(migrate_retired_list(bank, catalog, m));
        CHECK(bank.size() == 3 && bank[0].def_id == "wp_new_rifle" && bank[1].def_id == "zz_gone");
        CHECK(m.credits() == 8000 && m.faction_points() == 0 && m.retired.size() == 2);
        CHECK(m.unknown == std::vector<std::string>{"zz_gone"});
        std::vector<ItemInstance> clean{{4, 9, "wp_new_rifle"}};
        RetiredMigration none;
        CHECK(!migrate_retired_list(clean, catalog, none) && none.retired.empty());
    }

    const Heightfield ground(101, 1.0, -50, -50, flat_heights());
    const World world(ground);
    net::LoopbackHub hub;
    double now = 0;
    PersistentId who = 0;
    uint64_t rifle = 0, blueprint = 0, tokens = 0, gone = 0, house = 0;
    {
        SqliteCharacterStore store(database.path);
        who = store.create("Holder", {0, 2, 0}, 0).id;
        store.update_economy(who, 100, 1, 0, 0);
        rifle = store.grant_item({0, who, "wp_old_rifle", ItemGrade::fine, "Old Faithful", "{}", 1, 3}).id;
        blueprint = store.grant_item({0, who, "bp_old_set"}).id;
        tokens = store.grant_item({0, who, "old_token", ItemGrade::standard, "", "{}", 3}).id;
        gone = store.grant_item({0, who, "zz_gone"}).id;
        CharacterLoadout lo;
        lo.slot_index = 0;
        lo.primary_id = rifle;
        lo.secondary_id = blueprint;
        lo.gear_ids["chest"] = blueprint;
        lo.appearance_ids["chest"] = blueprint;
        store.save_loadout(who, lo);
        ShipLoadout ship;
        ship.chassis_id = tokens;
        ship.part_ids["engine"] = tokens;
        store.set_extra(who, "ship_loadouts", encode_ship_loadouts(std::span(&ship, 1)));
        // The bank's: a blueprint, and a rifle to rename.
        store.set_extra(who, "bank_items", "1\tbp_old_set\t1\t\t{}\t0\n2\twp_old_rifle\t1\t\t{}\t0\n");
        // A house with one of each (the blueprint in a chest), and the Bazaar.
        StructureRecord record;
        record.planet = "Naboo";
        record.type = "house";
        record.placed.owner = who;
        house = store.structures()->create_structure(record).placed.id;
        StructureItem placed;
        placed.structure = house;
        placed.item.def_id = "wp_old_rifle";
        placed = store.structures()->add_structure_item(placed);
        StructureItem kept;
        kept.structure = house;
        kept.container = placed.id;
        kept.item.def_id = "bp_old_set";
        store.structures()->add_structure_item(kept);
        BazaarListing a, b;
        a.id = 1, a.seller = who, a.seller_name = "Holder", a.item = {0, who, "bp_old_set"}, a.price = 5;
        b.id = 2, b.seller = who, b.seller_name = "Holder", b.item = {0, who, "wp_old_rifle"}, b.price = 7;
        a.listed_at = b.listed_at = 4'000'000'000;  // (not expired)
        const std::vector<BazaarListing> listings{a, b};
        store.set_extra(0, "bazaar_listings", format_listings(listings));
    }
    StructureType house_type;
    house_type.id = "house";
    house_type.name = "House";
    house_type.template_name = "t.iff";
    auto book = std::make_shared<StructureBook>();
    book->add(house_type);
    const auto server_config = [&] {
        ServerConfig config;
        config.catalog = &catalog;
        config.planet = "Naboo";
        config.save_interval = 1;
        return config;
    };
    const auto notices = [](GameClient& client) {
        int n = 0;
        for (const ChatLine& line : client.take_chat()) {
            if (line.kind == ChatKind::notice && line.text.find("is no longer in the game") != std::string::npos) ++n;
        }
        return n;
    };
    {
        SqliteCharacterStore store(database.path);
        net::LoopbackLink link(hub, {1, 1});
        GameServer server(link, world, server_config(), &store);
        server.set_structure_book(book);
        // The house's: the rifle renamed where it stands, the blueprint back
        // in its owner's pack (refunded when they come in); the Bazaar's too.
        const std::vector<StructureItem> in_house = server.structure_items(house);
        CHECK(in_house.size() == 1 && in_house[0].item.def_id == "wp_new_rifle");
        const std::vector<BazaarListing> listed = server.bazaar_listings();
        CHECK(listed.size() == 1 && listed[0].item.def_id == "wp_new_rifle" && listed[0].price == 7);
        const std::vector<ItemInstance> before = store.list_items(who);
        CHECK(std::count_if(before.begin(), before.end(),
                            [](const ItemInstance& i) { return i.def_id == "bp_old_set"; }) == 3);

        Player player(hub, 1, world, "Holder");
        run(now, 0.5, server, {&player}, false);
        CHECK(player.client.spawned() && player.client.character_id() == who);
        const auto held = [&](uint64_t id) -> const ItemInstance* {
            for (const ItemInstance& i : player.client.items()) {
                if (i.id == id) return &i;
            }
            return nullptr;
        };
        // Replaced in place: same row, grade, Mk and name; still its primary.
        const ItemInstance* r = held(rifle);
        CHECK(r && r->def_id == "wp_new_rifle" && r->grade == ItemGrade::fine && r->mark == 3 &&
              r->custom_name == "Old Faithful");
        // Refunded: four blueprints (pack, bank, house, Bazaar) x 8,000, and
        // the three tokens' 5 FP each.
        CHECK(!held(blueprint) && !held(tokens));
        CHECK(std::none_of(player.client.items().begin(), player.client.items().end(), [](const ItemInstance& i) {
            return i.def_id == "bp_old_set" || i.def_id == "old_token" || i.def_id == "wp_old_rifle";
        }));
        CHECK(player.client.player_status().credits == 100 + 4 * 8000);
        CHECK(player.client.player_status().faction_points == 1 + 15);
        // Told once in chat, a line for each retired id.
        run(now, 0.3, server, {&player}, false);
        CHECK(notices(player.client) == 3);
        // Loadouts: the rifle kept, every slot that held a refunded item empty.
        const std::vector<CharacterLoadout> los = store.list_loadouts(who);
        const auto lo0 = std::find_if(los.begin(), los.end(), [](const CharacterLoadout& l) { return l.slot_index == 0; });
        CHECK(lo0 != los.end() && lo0->primary_id == rifle && lo0->secondary_id == 0 && lo0->gear_ids.empty() &&
              lo0->appearance_ids.empty());
        const std::vector<ShipLoadout> ships = decode_ship_loadouts(store.get_extra(who, "ship_loadouts"));
        CHECK(ships.size() == 1 && ships[0].chassis_id == 0 && ships[0].part_ids.empty());
        CHECK(store.get_extra(who, "bank_items").find("bp_old_set") == std::string::npos &&
              store.get_extra(who, "bank_items").find("wp_new_rifle") != std::string::npos);
        // The unknown one: kept, and destroyed on request.
        CHECK(held(gone) && held(gone)->def_id == "zz_gone");
        player.client.destroy_item(gone);
        run(now, 0.3, server, {&player}, false);
        CHECK(!held(gone));
        const std::vector<ItemInstance> stored = store.list_items(who);
        CHECK(std::none_of(stored.begin(), stored.end(), [&](const ItemInstance& i) { return i.id == gone; }));
        player.client.disconnect();
        run(now, 0.3, server, {}, false);
    }
    {
        // Back again: nothing more given, nothing said.
        SqliteCharacterStore store(database.path);
        net::LoopbackLink link(hub, {1, 1});
        GameServer server(link, world, server_config(), &store);
        server.set_structure_book(book);
        Player player(hub, 2, world, "Holder");
        run(now, 0.8, server, {&player}, false);
        CHECK(player.client.character_id() == who);
        CHECK(player.client.player_status().credits == 100 + 4 * 8000);
        CHECK(notices(player.client) == 0);
        player.client.disconnect();
        run(now, 0.2, server, {}, false);
    }
    std::filesystem::remove(ini);
}

} // namespace

int main() {
    MemoryCharacterStore memory;
    test_store(memory);
    test_sqlite_file();
    test_restart();
    test_brought_look();
    test_starting_gear();
    test_retired_items();
    return swbfo::test::finish("persistence_test");
}
