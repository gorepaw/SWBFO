#include "swbfo/core/sqlite_store.h"

#include "swbfo/core/profession.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <unordered_map>

#include <sqlite3.h>

namespace swbfo::core {

namespace {

[[noreturn]] void fail(sqlite3* db, const std::string& what) {
    throw std::runtime_error("sqlite: " + what + ": " + (db ? sqlite3_errmsg(db) : "out of memory"));
}

sqlite3_stmt* prepare(sqlite3* db, const char* sql) {
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v3(db, sql, -1, SQLITE_PREPARE_PERSISTENT, &statement, nullptr) != SQLITE_OK) {
        fail(db, std::string("prepare ") + sql);
    }
    return statement;
}

// Resets a statement when leaving scope, so it can run again.
struct Reset {
    sqlite3_stmt* statement;
    ~Reset() {
        sqlite3_reset(statement);
        sqlite3_clear_bindings(statement);
    }
};

std::string encode_id_map(const std::map<std::string, uint64_t>& map) {
    std::string out = "{";
    bool first = true;
    for (const auto& [k, v] : map) {
        if (v == 0) continue;
        if (!first) out += ",";
        first = false;
        out += "\"" + k + "\":" + std::to_string(v);
    }
    out += "}";
    return out;
}

std::map<std::string, uint64_t> decode_id_map(const std::string& json) {
    std::map<std::string, uint64_t> out;
    size_t i = 0;
    while (i < json.size()) {
        const size_t q1 = json.find('"', i);
        if (q1 == std::string::npos) break;
        const size_t q2 = json.find('"', q1 + 1);
        if (q2 == std::string::npos) break;
        const std::string key = json.substr(q1 + 1, q2 - q1 - 1);
        const size_t colon = json.find(':', q2 + 1);
        if (colon == std::string::npos) break;
        size_t pos = colon + 1;
        while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
        uint64_t val = 0;
        while (pos < json.size() && json[pos] >= '0' && json[pos] <= '9') {
            val = val * 10 + uint64_t(json[pos] - '0');
            ++pos;
        }
        if (val > 0) {
            out[key] = val;
        }
        i = pos;
    }
    return out;
}

} // namespace

SqliteCharacterStore::SqliteCharacterStore(const std::filesystem::path& path) {
    const std::string file = path.string();
    if (sqlite3_open_v2(file.c_str(), &db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) != SQLITE_OK) {
        const std::string message = db_ ? sqlite3_errmsg(db_) : "out of memory";
        sqlite3_close(db_);
        throw std::runtime_error("sqlite: cannot open " + file + ": " + message);
    }
    try {
        sqlite3_busy_timeout(db_, 2000);
        exec("PRAGMA journal_mode = WAL");
        exec("PRAGMA synchronous = NORMAL");

        sqlite3_stmt* version_query = prepare(db_, "PRAGMA user_version");
        const int version = sqlite3_step(version_query) == SQLITE_ROW ? sqlite3_column_int(version_query, 0) : -1;
        sqlite3_finalize(version_query);
        if (version == 0) {
            // AUTOINCREMENT: ids are never reused, even after deletes.
            exec("BEGIN");
            exec("CREATE TABLE characters ("
                 " id INTEGER PRIMARY KEY AUTOINCREMENT,"
                 " name TEXT NOT NULL UNIQUE,"
                 " x REAL NOT NULL, y REAL NOT NULL, z REAL NOT NULL,"
                 " yaw REAL NOT NULL,"
                 " species TEXT NOT NULL DEFAULT 'human',"
                 " gender TEXT NOT NULL DEFAULT 'male',"
                 " location TEXT NOT NULL DEFAULT 'Mos Eisley',"
                 " appearance TEXT NOT NULL DEFAULT '{}',"
                 " credits INTEGER NOT NULL DEFAULT 0,"
                 " faction_points INTEGER NOT NULL DEFAULT 0,"
                 " experience INTEGER NOT NULL DEFAULT 0,"
                 " active_loadout INTEGER NOT NULL DEFAULT 0"
                 ") STRICT");
            exec("CREATE TABLE items ("
                 " id INTEGER PRIMARY KEY AUTOINCREMENT,"
                 " owner_id INTEGER NOT NULL,"
                 " def_id TEXT NOT NULL,"
                 " quality REAL NOT NULL DEFAULT 0.5,"  // unused since grades (schema 10)
                 " quantity INTEGER NOT NULL DEFAULT 1,"
                 " custom_name TEXT NOT NULL DEFAULT '',"
                 " color_json TEXT NOT NULL DEFAULT '{}',"
                 " mark INTEGER NOT NULL DEFAULT 0,"
                 " grade INTEGER NOT NULL DEFAULT 1"
                 ") STRICT");
            exec("CREATE TABLE loadouts ("
                 " owner_id INTEGER NOT NULL,"
                 " slot_index INTEGER NOT NULL,"
                 " name TEXT NOT NULL,"
                 " primary_id INTEGER NOT NULL DEFAULT 0,"
                 " sidearm_id INTEGER NOT NULL DEFAULT 0,"
                 " secondary_id INTEGER NOT NULL DEFAULT 0,"
                 " gear_json TEXT NOT NULL DEFAULT '{}',"
                 " appearance_json TEXT NOT NULL DEFAULT '{}',"
                 " specializations TEXT NOT NULL DEFAULT '',"  // unused since docs/PERKS.md (no slots)
                 " companion TEXT NOT NULL DEFAULT '',"
                 " PRIMARY KEY (owner_id, slot_index)"
                 ") STRICT");
            exec("CREATE TABLE IF NOT EXISTS quests ("
                 " owner_id INTEGER NOT NULL,"
                 " quest_id TEXT NOT NULL,"
                 " step INTEGER NOT NULL DEFAULT 0,"
                 " count INTEGER NOT NULL DEFAULT 0,"
                 " done INTEGER NOT NULL DEFAULT 0,"
                 " PRIMARY KEY (owner_id, quest_id)"
                 ") STRICT");
            exec("CREATE TABLE IF NOT EXISTS professions ("
                 " owner_id INTEGER NOT NULL,"
                 " profession_id TEXT NOT NULL,"
                 " xp INTEGER NOT NULL DEFAULT 0,"
                 " PRIMARY KEY (owner_id, profession_id)"
                 ") STRICT");
            exec("CREATE TABLE IF NOT EXISTS material_vault ("
                 " owner_id INTEGER NOT NULL,"
                 " resource_id TEXT NOT NULL,"
                 " amount INTEGER NOT NULL DEFAULT 0,"
                 " PRIMARY KEY (owner_id, resource_id)"
                 ") STRICT");
            exec("CREATE TABLE IF NOT EXISTS recipe_presets ("
                 " owner_id INTEGER NOT NULL,"
                 " name TEXT NOT NULL,"
                 " schematic_id TEXT NOT NULL,"
                 " resource_ids TEXT NOT NULL DEFAULT '',"
                 " enhancement_defs TEXT NOT NULL DEFAULT '',"
                 " exp_quality_pct INTEGER NOT NULL DEFAULT 50,"
                 " PRIMARY KEY (owner_id, name)"
                 ") STRICT");
            exec("CREATE TABLE IF NOT EXISTS faction_reputation ("
                 " owner_id INTEGER NOT NULL,"
                 " faction_id TEXT NOT NULL,"
                 " reputation INTEGER NOT NULL DEFAULT 0,"
                 " PRIMARY KEY (owner_id, faction_id)"
                 ") STRICT");
            exec(("PRAGMA user_version = " + std::to_string(schema_version)).c_str());
            exec("COMMIT");
        } else if (version >= 1 && version <= 11) {
            exec("BEGIN");
            if (version == 1) {
                exec("ALTER TABLE characters ADD COLUMN species TEXT NOT NULL DEFAULT 'human'");
                exec("ALTER TABLE characters ADD COLUMN gender TEXT NOT NULL DEFAULT 'male'");
                exec("ALTER TABLE characters ADD COLUMN location TEXT NOT NULL DEFAULT 'Mos Eisley'");
                exec("ALTER TABLE characters ADD COLUMN appearance TEXT NOT NULL DEFAULT '{}'");
            }
            if (version <= 2) {
                exec("ALTER TABLE characters ADD COLUMN credits INTEGER NOT NULL DEFAULT 0");
                exec("ALTER TABLE characters ADD COLUMN faction_points INTEGER NOT NULL DEFAULT 0");
                exec("ALTER TABLE characters ADD COLUMN experience INTEGER NOT NULL DEFAULT 0");
                exec("ALTER TABLE characters ADD COLUMN active_loadout INTEGER NOT NULL DEFAULT 0");
                exec("CREATE TABLE IF NOT EXISTS items ("
                     " id INTEGER PRIMARY KEY AUTOINCREMENT,"
                     " owner_id INTEGER NOT NULL,"
                     " def_id TEXT NOT NULL,"
                     " quality REAL NOT NULL DEFAULT 0.5,"
                     " quantity INTEGER NOT NULL DEFAULT 1,"
                     " custom_name TEXT NOT NULL DEFAULT '',"
                     " color_json TEXT NOT NULL DEFAULT '{}'"
                     ") STRICT");
                exec("CREATE TABLE IF NOT EXISTS loadouts ("
                     " owner_id INTEGER NOT NULL,"
                     " slot_index INTEGER NOT NULL,"
                     " name TEXT NOT NULL,"
                     " primary_id INTEGER NOT NULL DEFAULT 0,"
                     " sidearm_id INTEGER NOT NULL DEFAULT 0,"
                     " secondary_id INTEGER NOT NULL DEFAULT 0,"
                     " gear_json TEXT NOT NULL DEFAULT '{}',"
                     " appearance_json TEXT NOT NULL DEFAULT '{}',"
                     " PRIMARY KEY (owner_id, slot_index)"
                     ") STRICT");
            }
            if (version <= 3) {
                exec("CREATE TABLE IF NOT EXISTS quests ("
                     " owner_id INTEGER NOT NULL,"
                     " quest_id TEXT NOT NULL,"
                     " step INTEGER NOT NULL DEFAULT 0,"
                     " count INTEGER NOT NULL DEFAULT 0,"
                     " done INTEGER NOT NULL DEFAULT 0,"
                     " PRIMARY KEY (owner_id, quest_id)"
                     ") STRICT");
            }
            if (version <= 4) {
                exec("ALTER TABLE loadouts ADD COLUMN specializations TEXT NOT NULL DEFAULT ''");
                exec("ALTER TABLE loadouts ADD COLUMN companion TEXT NOT NULL DEFAULT ''");
                exec("CREATE TABLE IF NOT EXISTS professions ("
                     " owner_id INTEGER NOT NULL,"
                     " profession_id TEXT NOT NULL,"
                     " xp INTEGER NOT NULL DEFAULT 0,"
                     " PRIMARY KEY (owner_id, profession_id)"
                     ") STRICT");
            }
            if (version <= 5) {
                exec("CREATE TABLE IF NOT EXISTS material_vault ("
                     " owner_id INTEGER NOT NULL,"
                     " resource_id TEXT NOT NULL,"
                     " amount INTEGER NOT NULL DEFAULT 0,"
                     " PRIMARY KEY (owner_id, resource_id)"
                     ") STRICT");
                exec("CREATE TABLE IF NOT EXISTS recipe_presets ("
                     " owner_id INTEGER NOT NULL,"
                     " name TEXT NOT NULL,"
                     " schematic_id TEXT NOT NULL,"
                     " resource_ids TEXT NOT NULL DEFAULT '',"
                     " enhancement_defs TEXT NOT NULL DEFAULT '',"
                     " exp_quality_pct INTEGER NOT NULL DEFAULT 50,"
                     " PRIMARY KEY (owner_id, name)"
                     ") STRICT");
            }
            if (version >= 3 && version <= 6) {
                exec("ALTER TABLE items ADD COLUMN quantity INTEGER NOT NULL DEFAULT 1");
            }
            if (version <= 7) {
                exec("ALTER TABLE items ADD COLUMN mark INTEGER NOT NULL DEFAULT 0");
            }
            if (version <= 8) {
                // No cosmetic-only items any more (docs/ARMOR.md): a look of
                // an armor piece is that piece, a full-body look a suit, and
                // the cosmetic override's slots are the worn slots.
                static constexpr std::array<std::pair<const char*, const char*>, 18> renamed{{
                    {"cosmetic_rebel_composite_helmet", "armor_composite_helmet"},
                    {"cosmetic_rebel_composite_chest", "armor_composite_chest"},
                    {"cosmetic_rebel_composite_pants", "armor_composite_leggings"},
                    {"cosmetic_rebel_composite_boots", "armor_composite_boots"},
                    {"cosmetic_imp_stormtrooper_helmet", "armor_stormtrooper_helmet"},
                    {"cosmetic_imp_stormtrooper_chest", "armor_stormtrooper_chest"},
                    {"cosmetic_imp_stormtrooper_pants", "armor_stormtrooper_leggings"},
                    {"cosmetic_imp_stormtrooper_boots", "armor_stormtrooper_boots"},
                    {"cosmetic_imp_stormtrooper_full", "suit_imp_stormtrooper"},
                    {"cosmetic_rep_clone_p1", "suit_rep_clone_p1"},
                    {"cosmetic_rep_clone_p2", "suit_rep_clone_p2"},
                    {"cosmetic_rep_heavy_trooper", "suit_rep_heavy_trooper"},
                    {"cosmetic_rep_jet_trooper", "suit_rep_jet_trooper"},
                    {"cosmetic_rep_arc_trooper", "suit_rep_arc_trooper"},
                    {"cosmetic_rep_commander", "suit_rep_commander"},
                    {"cosmetic_cis_bdroid", "suit_cis_bdroid"},
                    {"cosmetic_cis_sbdroid", "suit_cis_sbdroid"},
                    {"cosmetic_cis_magnaguard", "suit_cis_magnaguard"},
                }};
                for (const auto& [from, to] : renamed) {
                    exec((std::string("UPDATE items SET def_id = '") + to + "' WHERE def_id = '" + from + "'").c_str());
                }
                exec("UPDATE loadouts SET appearance_json = REPLACE(REPLACE(REPLACE(REPLACE(appearance_json,"
                     " '\"jacket\":', '\"chest\":'), '\"shirt\":', '\"chest\":'), '\"pants\":', '\"leggings\":'),"
                     " '\"boots_cosmetic\":', '\"boots\":')");
            }
            if (version <= 9) {
                // Grades replace quality (items.h): the grade whose stats are
                // nearest (grade_from_quality).
                sqlite3_stmt* has_grade = prepare(db_, "SELECT 1 FROM pragma_table_info('items') WHERE name = 'grade'");
                const bool had = sqlite3_step(has_grade) == SQLITE_ROW;
                sqlite3_finalize(has_grade);
                if (!had) {
                    exec("ALTER TABLE items ADD COLUMN grade INTEGER NOT NULL DEFAULT 1");
                    exec("UPDATE items SET grade = CASE WHEN quality < 0.25 THEN 0 WHEN quality >= 0.75 THEN 2 "
                         "ELSE 1 END");
                }
            }
            exec("CREATE TABLE IF NOT EXISTS faction_reputation ("
                 " owner_id INTEGER NOT NULL,"
                 " faction_id TEXT NOT NULL,"
                 " reputation INTEGER NOT NULL DEFAULT 0,"
                 " PRIMARY KEY (owner_id, faction_id)"
                 ") STRICT");
            if (version <= 10) {
                // The curve went 8x longer (professions.ini [curve]): the
                // experience saved under the old one, times 8, is the same level.
                exec("UPDATE professions SET xp = xp * 8");
            }
            if (version <= 11) {
                // The curve went from 661,320 to 100 to 13.1 million
                // (docs/XP_BALANCE.md, Part 3): each profession's experience
                // is the same level, and the same share of it, on the new one.
                std::vector<std::tuple<sqlite3_int64, std::string, sqlite3_int64>> rows;
                sqlite3_stmt* all = prepare(db_, "SELECT owner_id, profession_id, xp FROM professions");
                while (sqlite3_step(all) == SQLITE_ROW) {
                    const unsigned char* id = sqlite3_column_text(all, 1);
                    rows.emplace_back(sqlite3_column_int64(all, 0), id ? reinterpret_cast<const char*>(id) : "",
                                      sqlite3_column_int64(all, 2));
                }
                sqlite3_finalize(all);
                sqlite3_stmt* set = prepare(db_, "UPDATE professions SET xp = ? WHERE owner_id = ? AND profession_id = ?");
                for (const auto& [owner, profession, xp] : rows) {
                    sqlite3_reset(set);
                    sqlite3_bind_int64(set, 1, map_xp_level_for_level(xp, xp_curve_2026_11, xp_curve_2026_12));
                    sqlite3_bind_int64(set, 2, owner);
                    sqlite3_bind_text(set, 3, profession.c_str(), -1, SQLITE_TRANSIENT);
                    sqlite3_step(set);
                }
                sqlite3_finalize(set);
            }
            exec(("PRAGMA user_version = " + std::to_string(schema_version)).c_str());
            exec("COMMIT");
        } else if (version != schema_version) {
            throw std::runtime_error("sqlite: " + file + " has schema version " + std::to_string(version) +
                                     ", this build reads version " + std::to_string(schema_version));
        }

        // When a quest was completed (a repeatable one's Cooldown: the
        // themeparks' dailies, docs/THEMEPARKS.md), added where it isn't yet.
        {
            sqlite3_stmt* has_finished = prepare(db_, "SELECT 1 FROM pragma_table_info('quests') WHERE name = 'finished'");
            const bool had = sqlite3_step(has_finished) == SQLITE_ROW;
            sqlite3_finalize(has_finished);
            if (!had) exec("ALTER TABLE quests ADD COLUMN finished INTEGER NOT NULL DEFAULT 0");
        }

        // A Recipe Preset's Mk (H7), added where it isn't yet: no schema
        // version for it (the highest, 255, for presets saved before).
        {
            sqlite3_stmt* has_mark =
                prepare(db_, "SELECT 1 FROM pragma_table_info('recipe_presets') WHERE name = 'mark'");
            const bool had = sqlite3_step(has_mark) == SQLITE_ROW;
            sqlite3_finalize(has_mark);
            if (!had) exec("ALTER TABLE recipe_presets ADD COLUMN mark INTEGER NOT NULL DEFAULT 255");
        }

        // A loadout's hidden Cosmetic Override slots (bug report 318), comma-
        // separated, added where it isn't yet: none, for loadouts saved before.
        {
            sqlite3_stmt* has_hidden =
                prepare(db_, "SELECT 1 FROM pragma_table_info('loadouts') WHERE name = 'appearance_hidden'");
            const bool had = sqlite3_step(has_hidden) == SQLITE_ROW;
            sqlite3_finalize(has_hidden);
            if (!had) exec("ALTER TABLE loadouts ADD COLUMN appearance_hidden TEXT NOT NULL DEFAULT ''");
        }

        // Small per-character facts (CharacterStore::get_extra); a table of their own, outside
        // the versioned ones, so it exists in a database of any version.
        exec("CREATE TABLE IF NOT EXISTS character_extras ("
             " owner_id INTEGER NOT NULL,"
             " key TEXT NOT NULL,"
             " value TEXT NOT NULL,"
             " PRIMARY KEY (owner_id, key)"
             ") STRICT");
        // A character's friends and ignored players (CharacterStore::load_social,
        // docs/SOCIAL.md), likewise outside the versioned tables: list 0 the
        // friends, 1 the ignored, each name as written, `place` its order.
        exec("CREATE TABLE IF NOT EXISTS character_social ("
             " owner_id INTEGER NOT NULL,"
             " list INTEGER NOT NULL,"
             " place INTEGER NOT NULL,"
             " name TEXT NOT NULL,"
             " PRIMARY KEY (owner_id, list, name)"
             ") STRICT");
        // Stage 11: match telemetry (CharacterStore::record_match), likewise outside the versioned tables.
        exec("CREATE TABLE IF NOT EXISTS match_telemetry ("
             " id INTEGER PRIMARY KEY,"
             " ended_at INTEGER NOT NULL,"
             " battlefield TEXT NOT NULL,"
             " map TEXT NOT NULL,"
             " mode TEXT NOT NULL,"
             " era TEXT NOT NULL,"
             " space INTEGER NOT NULL,"
             " team1 TEXT NOT NULL,"
             " team2 TEXT NOT NULL,"
             " winner INTEGER NOT NULL,"
             " tickets1 REAL NOT NULL,"
             " tickets2 REAL NOT NULL,"
             " score1 REAL NOT NULL,"
             " score2 REAL NOT NULL,"
             " duration REAL NOT NULL,"
             " captures INTEGER NOT NULL,"
             " players INTEGER NOT NULL,"
             " bots INTEGER NOT NULL"
             ") STRICT");
        exec("CREATE TABLE IF NOT EXISTS match_participants ("
             " match_id INTEGER NOT NULL REFERENCES match_telemetry(id) ON DELETE CASCADE,"
             " name TEXT NOT NULL,"
             " team INTEGER NOT NULL,"
             " bot INTEGER NOT NULL,"
             " kills INTEGER NOT NULL,"
             " deaths INTEGER NOT NULL,"
             " captures INTEGER NOT NULL,"
             " primary_weapon TEXT NOT NULL,"
             " weapon_kills TEXT NOT NULL"
             ") STRICT");
        exec("CREATE INDEX IF NOT EXISTS match_participants_match ON match_participants(match_id)");
        // A space battle's sides, watched (docs/SHIPS.md, Monitoring the bottleneck).
        exec("CREATE TABLE IF NOT EXISTS match_space ("
             " match_id INTEGER NOT NULL REFERENCES match_telemetry(id) ON DELETE CASCADE,"
             " team INTEGER NOT NULL,"
             " peak_aloft INTEGER NOT NULL,"
             " average_aloft REAL NOT NULL,"
             " average_bots_aloft REAL NOT NULL,"
             " share_aloft REAL NOT NULL,"
             " summons TEXT NOT NULL,"
             " loaner_launches INTEGER NOT NULL,"
             " pads_refused INTEGER NOT NULL,"
             " pad_launches INTEGER NOT NULL,"
             " pad_seconds REAL NOT NULL,"
             " systems_from_ships INTEGER NOT NULL,"
             " systems_on_foot INTEGER NOT NULL,"
             " systems_other INTEGER NOT NULL,"
             " first_system REAL NOT NULL,"
             " player_deaths_aloft INTEGER NOT NULL,"
             " player_seconds_aloft REAL NOT NULL"
             ") STRICT");
        exec("CREATE INDEX IF NOT EXISTS match_space_match ON match_space(match_id)");
        // The experience ledger (CharacterStore::add_xp_ledger; docs/XP_BALANCE.md,
        // Part 9 step 9), likewise outside the versioned tables.
        exec("CREATE TABLE IF NOT EXISTS xp_ledger ("
             " character_id INTEGER NOT NULL,"
             " hour INTEGER NOT NULL,"
             " profession TEXT NOT NULL,"
             " source TEXT NOT NULL,"
             " xp INTEGER NOT NULL,"
             " PRIMARY KEY (character_id, hour, profession, source)"
             ") STRICT");
        exec("CREATE INDEX IF NOT EXISTS xp_ledger_hour ON xp_ledger(hour)");
        // Players' bug reports (CharacterStore::record_bug), likewise outside the versioned tables.
        exec("CREATE TABLE IF NOT EXISTS bug_reports ("
             " id INTEGER PRIMARY KEY,"
             " reported_at INTEGER NOT NULL,"
             " reporter TEXT NOT NULL,"
             " account INTEGER NOT NULL,"
             " server TEXT NOT NULL,"
             " location TEXT NOT NULL,"
             " x REAL NOT NULL,"
             " y REAL NOT NULL,"
             " z REAL NOT NULL,"
             " text TEXT NOT NULL,"
             " context TEXT NOT NULL"
             ") STRICT");
        // Players' reports on players (CharacterStore::record_player_report), likewise.
        exec("CREATE TABLE IF NOT EXISTS player_reports ("
             " id INTEGER PRIMARY KEY,"
             " reported_at INTEGER NOT NULL,"
             " reporter TEXT NOT NULL,"
             " account INTEGER NOT NULL,"
             " target TEXT NOT NULL,"
             " target_account INTEGER NOT NULL,"
             " server TEXT NOT NULL,"
             " location TEXT NOT NULL,"
             " reason TEXT NOT NULL,"
             " text TEXT NOT NULL,"
             " evidence TEXT NOT NULL"
             ") STRICT");
        exec("CREATE INDEX IF NOT EXISTS player_reports_account ON player_reports(account, reported_at)");
        // Player structures (StructureStore; docs/HOUSING.md), likewise outside the versioned tables.
        exec("CREATE TABLE IF NOT EXISTS structures ("
             " id INTEGER PRIMARY KEY AUTOINCREMENT,"
             " planet TEXT NOT NULL,"
             " type TEXT NOT NULL,"
             " owner INTEGER NOT NULL,"
             " owner_name TEXT NOT NULL,"
             " name TEXT NOT NULL,"
             " x REAL NOT NULL,"
             " y REAL NOT NULL,"
             " z REAL NOT NULL,"
             " quarter INTEGER NOT NULL,"
             " state INTEGER NOT NULL,"
             " deed TEXT NOT NULL,"
             " grade INTEGER NOT NULL,"
             " placed_at INTEGER NOT NULL,"
             " ready_at INTEGER NOT NULL,"
             " pool REAL NOT NULL,"
             " condition REAL NOT NULL,"
             " accrued_at INTEGER NOT NULL,"
             " condemned_at INTEGER NOT NULL,"
             " public INTEGER NOT NULL"
             ") STRICT");
        exec("CREATE INDEX IF NOT EXISTS structures_planet ON structures(planet)");
        exec("CREATE INDEX IF NOT EXISTS structures_owner ON structures(owner)");
        // Its admin, entry and ban lists, by name.
        exec("CREATE TABLE IF NOT EXISTS structure_permissions ("
             " structure INTEGER NOT NULL REFERENCES structures(id) ON DELETE CASCADE,"
             " list TEXT NOT NULL,"
             " name TEXT NOT NULL,"
             " PRIMARY KEY (structure, list, name)"
             ") STRICT");
        // An installation's working state (docs/HOUSING.md, Part 4): its
        // spawn, running, a harvester's power, when it was worked out to, and
        // its hopper ("resource amount" for each, ';' between).
        exec("CREATE TABLE IF NOT EXISTS structure_installations ("
             " structure INTEGER PRIMARY KEY,"
             " resource TEXT NOT NULL,"
             " running INTEGER NOT NULL,"
             " power REAL NOT NULL,"
             " harvested_at INTEGER NOT NULL,"
             " hopper TEXT NOT NULL"
             ") STRICT");
        // Its deed's maker's marks (docs/HOUSING.md, Part 5: an Architect's
        // perks, the deed item's json), kept only when there are any.
        exec("CREATE TABLE IF NOT EXISTS structure_marks ("
             " structure INTEGER PRIMARY KEY,"
             " marks TEXT NOT NULL"
             ") STRICT");
        // A factory's run and output hopper (H7: factory_run_text,
        // factory_output_text), kept only when there's any.
        exec("CREATE TABLE IF NOT EXISTS structure_factories ("
             " structure INTEGER PRIMARY KEY,"
             " run TEXT NOT NULL,"
             " output TEXT NOT NULL"
             ") STRICT");
        // Player cities (docs/HOUSING.md, Part 6; H8).
        exec("CREATE TABLE IF NOT EXISTS cities ("
             " id INTEGER PRIMARY KEY AUTOINCREMENT,"
             " planet TEXT NOT NULL,"
             " name TEXT NOT NULL,"
             " hall INTEGER NOT NULL,"
             " x REAL NOT NULL,"
             " y REAL NOT NULL,"
             " z REAL NOT NULL,"
             " mayor INTEGER NOT NULL,"
             " mayor_name TEXT NOT NULL,"
             " rank INTEGER NOT NULL,"
             " founded_at INTEGER NOT NULL,"
             " deadline INTEGER NOT NULL,"
             " ranked_at INTEGER NOT NULL,"
             " faction TEXT NOT NULL,"
             " warned_at INTEGER NOT NULL DEFAULT 0,"
             " treasury REAL NOT NULL DEFAULT 0,"
             " income_tax INTEGER NOT NULL DEFAULT 0,"
             " property_tax INTEGER NOT NULL DEFAULT 0,"
             " sales_tax INTEGER NOT NULL DEFAULT 0,"
             " travel_fee INTEGER NOT NULL DEFAULT 0,"
             " registered INTEGER NOT NULL DEFAULT 0,"
             " term_ends INTEGER NOT NULL DEFAULT 0,"
             " zoned INTEGER NOT NULL DEFAULT 0,"
             " specialization TEXT NOT NULL DEFAULT '',"
             " specialized_at INTEGER NOT NULL DEFAULT 0,"
             " ledger TEXT NOT NULL DEFAULT '',"
             " perk_sales INTEGER NOT NULL DEFAULT 0,"
             " perk_travel INTEGER NOT NULL DEFAULT 0,"
             " perk_build INTEGER NOT NULL DEFAULT 0"
             ") STRICT");
        exec("CREATE INDEX IF NOT EXISTS cities_planet ON cities(planet)");
        // Its candidates, votes, militia and bans (H8d): role "candidate",
        // "vote" (`character` the voter, `candidate` their choice), "militia"
        // or "ban"; its permits (H8e), "permit"; in the order added.
        exec("CREATE TABLE IF NOT EXISTS city_people ("
             " id INTEGER PRIMARY KEY AUTOINCREMENT,"
             " city INTEGER NOT NULL,"
             " role TEXT NOT NULL,"
             " character INTEGER NOT NULL,"
             " name TEXT NOT NULL,"
             " candidate INTEGER NOT NULL DEFAULT 0"
             ") STRICT");
        exec("CREATE INDEX IF NOT EXISTS city_people_city ON city_people(city)");
        // Its mayor's warning (H8b), its treasury and taxes (H8c), its term (H8d), its zoning (H8e), its
        // specialization (H8f), its mayor's perks (H12): added where they aren't yet.
        for (const auto& [column, kind] : {std::pair<const char*, const char*>{"warned_at", "INTEGER"},
                                           {"treasury", "REAL"}, {"income_tax", "INTEGER"},
                                           {"property_tax", "INTEGER"}, {"sales_tax", "INTEGER"},
                                           {"travel_fee", "INTEGER"}, {"registered", "INTEGER"},
                                           {"term_ends", "INTEGER"}, {"zoned", "INTEGER"},
                                           {"specialization", "TEXT"}, {"specialized_at", "INTEGER"},
                                           {"ledger", "TEXT"}, {"perk_sales", "INTEGER"},
                                           {"perk_travel", "INTEGER"}, {"perk_build", "INTEGER"}}) {
            sqlite3_stmt* has = prepare(db_, "SELECT 1 FROM pragma_table_info('cities') WHERE name = ?");
            sqlite3_bind_text(has, 1, column, -1, SQLITE_STATIC);
            const bool had = sqlite3_step(has) == SQLITE_ROW;
            sqlite3_finalize(has);
            if (!had) {
                exec((std::string("ALTER TABLE cities ADD COLUMN ") + column + " " + kind + " NOT NULL DEFAULT " +
                      (std::string_view(kind) == "TEXT" ? "''" : "0"))
                         .c_str());
            }
        }
        // Its decor and the items kept in its containers (docs/HOUSING.md, Part 2).
        exec("CREATE TABLE IF NOT EXISTS structure_items ("
             " id INTEGER PRIMARY KEY AUTOINCREMENT,"
             " structure INTEGER NOT NULL,"
             " container INTEGER NOT NULL,"
             " def_id TEXT NOT NULL,"
             " grade INTEGER NOT NULL,"
             " custom_name TEXT NOT NULL,"
             " color_json TEXT NOT NULL,"
             " quantity INTEGER NOT NULL,"
             " mark INTEGER NOT NULL,"
             " cell INTEGER NOT NULL,"
             " x REAL NOT NULL,"
             " y REAL NOT NULL,"
             " z REAL NOT NULL,"
             " yaw REAL NOT NULL,"
             " pitch REAL NOT NULL,"
             " roll REAL NOT NULL"
             ") STRICT");
        exec("CREATE INDEX IF NOT EXISTS structure_items_structure ON structure_items(structure)");
        // A vendor's (H9): whose it is, a stocked item's price, the vendor's pool;
        // a city quartermaster's item's standing (H12).
        for (const auto& [column, kind] : {std::pair<const char*, const char*>{"owner", "INTEGER"}, {"price", "INTEGER"},
                                           {"pool", "REAL"}, {"tier", "INTEGER"}}) {
            sqlite3_stmt* has = prepare(db_, "SELECT 1 FROM pragma_table_info('structure_items') WHERE name = ?");
            sqlite3_bind_text(has, 1, column, -1, SQLITE_STATIC);
            const bool had = sqlite3_step(has) == SQLITE_ROW;
            sqlite3_finalize(has);
            if (!had) exec((std::string("ALTER TABLE structure_items ADD COLUMN ") + column + " " + kind + " NOT NULL DEFAULT 0").c_str());
        }
        // Ship parts take marks (docs/SHIPS.md, Part 2): the four tiers that
        // were items of their own (_mk1 to _mk4, made at Shipwright 1, 25, 50
        // and 75) are the one part at those levels' Mk (0, II, V, VII). No
        // schema version: nothing matches once they're moved.
        {
            static constexpr std::array<const char*, 7> parts{"ship_weapon_cannon", "ship_ordnance_launcher",
                                                              "ship_engine",        "ship_booster",
                                                              "ship_shield",        "ship_armor",
                                                              "ship_turret_guns"};
            static constexpr std::array<int, 4> tier_mark{0, 2, 5, 7};
            for (const char* table : {"items", "structure_items"}) {
                for (const char* part : parts) {
                    for (size_t t = 0; t < tier_mark.size(); ++t) {
                        exec(std::format("UPDATE {} SET def_id = '{}', mark = {} WHERE def_id = '{}_mk{}'", table, part,
                                         tier_mark[t], part, t + 1)
                                 .c_str());
                    }
                }
            }
        }
        // Every resource spawn there's been (docs/HOUSING.md, Part 3): a vault
        // stack's stats outlive its spawn. Peaks: "x z radius" for each, ';' between.
        exec("CREATE TABLE IF NOT EXISTS resource_spawns ("
             " id TEXT PRIMARY KEY,"
             " name TEXT NOT NULL,"
             " category INTEGER NOT NULL,"
             " profession TEXT NOT NULL,"
             " class_id TEXT NOT NULL,"
             " class_name TEXT NOT NULL,"
             " planet TEXT NOT NULL,"
             " quality INTEGER NOT NULL,"
             " conductivity INTEGER NOT NULL,"
             " toughness INTEGER NOT NULL,"
             " malleability INTEGER NOT NULL,"
             " purity INTEGER NOT NULL,"
             " seed INTEGER NOT NULL,"
             " starts INTEGER NOT NULL,"
             " ends INTEGER NOT NULL,"
             " generator INTEGER NOT NULL,"
             " peaks TEXT NOT NULL"
             ") STRICT");
        // A spawn goes by its class's name now (the generated ones are gone).
        exec("UPDATE resource_spawns SET name = class_name WHERE class_name != '' AND name != class_name");
        // A spawn yields its class's material now (one set of stats for the class).
        stack_materials_by_class();

        constexpr const char* cols =
            "id, name, x, y, z, yaw, species, gender, location, appearance, credits, faction_points, experience, active_loadout";
        find_ = prepare(db_, (std::string("SELECT ") + cols + " FROM characters WHERE id = ?").c_str());
        find_by_name_ = prepare(db_, (std::string("SELECT ") + cols + " FROM characters WHERE name = ?").c_str());
        list_all_ = prepare(db_, (std::string("SELECT ") + cols + " FROM characters ORDER BY id ASC").c_str());
        insert_ = prepare(db_, "INSERT INTO characters (name, x, y, z, yaw, species, gender, location, appearance, "
                               "credits, faction_points, experience, active_loadout) "
                               "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
        update_ = prepare(db_, "UPDATE characters SET x = ?, y = ?, z = ?, yaw = ?, location = ?, appearance = ?, "
                               "species = ?, gender = ? WHERE id = ?");
        delete_ = prepare(db_, "DELETE FROM characters WHERE id = ?");
        list_items_ = prepare(db_, "SELECT id, owner_id, def_id, grade, quantity, custom_name, color_json, mark FROM items WHERE owner_id = ? ORDER BY id ASC");
        grant_item_ = prepare(db_, "INSERT INTO items (owner_id, def_id, grade, quantity, custom_name, color_json, mark) VALUES (?, ?, ?, ?, ?, ?, ?)");
        remove_item_ = prepare(db_, "DELETE FROM items WHERE id = ?");
        update_item_quantity_ = prepare(db_, "UPDATE items SET quantity = ? WHERE id = ?");
        remove_items_by_owner_ = prepare(db_, "DELETE FROM items WHERE owner_id = ?");
        list_loadouts_ = prepare(db_, "SELECT slot_index, name, primary_id, sidearm_id, secondary_id, gear_json, appearance_json, "
                                      "companion, appearance_hidden FROM loadouts WHERE owner_id = ? ORDER BY slot_index ASC");
        save_loadout_ = prepare(db_, "INSERT INTO loadouts (owner_id, slot_index, name, primary_id, sidearm_id, secondary_id, gear_json, "
                                     "appearance_json, companion, appearance_hidden) "
                                     "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
                                     "ON CONFLICT(owner_id, slot_index) DO UPDATE SET "
                                     "name = excluded.name, primary_id = excluded.primary_id, sidearm_id = excluded.sidearm_id, "
                                     "secondary_id = excluded.secondary_id, gear_json = excluded.gear_json, appearance_json = excluded.appearance_json, "
                                     "companion = excluded.companion, appearance_hidden = excluded.appearance_hidden");
        remove_loadouts_by_owner_ = prepare(db_, "DELETE FROM loadouts WHERE owner_id = ?");
        update_economy_ = prepare(db_, "UPDATE characters SET credits = ?, faction_points = ?, experience = ?, active_loadout = ? WHERE id = ?");
        list_quests_ = prepare(db_, "SELECT quest_id, step, count, done, finished FROM quests WHERE owner_id = ? ORDER BY rowid ASC");
        insert_quest_ = prepare(db_, "INSERT INTO quests (owner_id, quest_id, step, count, done, finished) VALUES (?, ?, ?, ?, ?, ?)");
        remove_quests_by_owner_ = prepare(db_, "DELETE FROM quests WHERE owner_id = ?");
        list_professions_ = prepare(db_, "SELECT profession_id, xp FROM professions WHERE owner_id = ? ORDER BY rowid ASC");
        insert_profession_ = prepare(db_, "INSERT INTO professions (owner_id, profession_id, xp) VALUES (?, ?, ?)");
        remove_professions_by_owner_ = prepare(db_, "DELETE FROM professions WHERE owner_id = ?");
        list_materials_ = prepare(db_, "SELECT resource_id, amount FROM material_vault WHERE owner_id = ? ORDER BY rowid ASC");
        insert_material_ = prepare(db_, "INSERT INTO material_vault (owner_id, resource_id, amount) VALUES (?, ?, ?)");
        remove_materials_by_owner_ = prepare(db_, "DELETE FROM material_vault WHERE owner_id = ?");
        list_presets_ = prepare(db_, "SELECT name, schematic_id, resource_ids, enhancement_defs, exp_quality_pct, mark FROM recipe_presets WHERE owner_id = ? ORDER BY rowid ASC");
        save_preset_ = prepare(db_, "INSERT INTO recipe_presets (owner_id, name, schematic_id, resource_ids, enhancement_defs, exp_quality_pct, mark) "
                                    "VALUES (?, ?, ?, ?, ?, ?, ?) "
                                    "ON CONFLICT(owner_id, name) DO UPDATE SET "
                                    "schematic_id = excluded.schematic_id, resource_ids = excluded.resource_ids, "
                                    "enhancement_defs = excluded.enhancement_defs, exp_quality_pct = excluded.exp_quality_pct, "
                                    "mark = excluded.mark");
        delete_preset_ = prepare(db_, "DELETE FROM recipe_presets WHERE owner_id = ? AND name = ?");
        remove_presets_by_owner_ = prepare(db_, "DELETE FROM recipe_presets WHERE owner_id = ?");
        list_reputation_ = prepare(db_, "SELECT faction_id, reputation FROM faction_reputation WHERE owner_id = ?");
        insert_reputation_ = prepare(db_, "INSERT INTO faction_reputation (owner_id, faction_id, reputation) VALUES (?, ?, ?)");
        remove_reputation_by_owner_ = prepare(db_, "DELETE FROM faction_reputation WHERE owner_id = ?");
    } catch (...) {
        close();
        throw;
    }
}

SqliteCharacterStore::~SqliteCharacterStore() {
    close();
}

void SqliteCharacterStore::close() {
    for (sqlite3_stmt* statement :
         {find_, find_by_name_, list_all_, insert_, update_, delete_, list_items_, grant_item_, remove_item_,
          update_item_quantity_, remove_items_by_owner_, list_loadouts_, save_loadout_, remove_loadouts_by_owner_,
          update_economy_, list_quests_, insert_quest_, remove_quests_by_owner_, list_professions_, insert_profession_,
          remove_professions_by_owner_, list_materials_, insert_material_, remove_materials_by_owner_,
          list_presets_, save_preset_, delete_preset_, remove_presets_by_owner_, list_reputation_, insert_reputation_,
          remove_reputation_by_owner_}) {
        sqlite3_finalize(statement);
    }
    find_ = find_by_name_ = list_all_ = insert_ = update_ = delete_ = nullptr;
    list_items_ = grant_item_ = remove_item_ = update_item_quantity_ = remove_items_by_owner_ = nullptr;
    list_loadouts_ = save_loadout_ = remove_loadouts_by_owner_ = update_economy_ = nullptr;
    list_quests_ = insert_quest_ = remove_quests_by_owner_ = nullptr;
    list_professions_ = insert_profession_ = remove_professions_by_owner_ = nullptr;
    list_materials_ = insert_material_ = remove_materials_by_owner_ = nullptr;
    list_presets_ = save_preset_ = delete_preset_ = remove_presets_by_owner_ = nullptr;
    list_reputation_ = insert_reputation_ = remove_reputation_by_owner_ = nullptr;
    sqlite3_close(db_);
    db_ = nullptr;
}

void SqliteCharacterStore::exec(const char* sql) {
    if (sqlite3_exec(db_, sql, nullptr, nullptr, nullptr) != SQLITE_OK) {
        fail(db_, sql);
    }
}

CharacterRecord SqliteCharacterStore::read_row(sqlite3_stmt* statement) {
    auto col_str = [&](int col) {
        const auto* txt = reinterpret_cast<const char*>(sqlite3_column_text(statement, col));
        return txt ? std::string(txt) : std::string();
    };
    CharacterRecord record;
    record.id = PersistentId(sqlite3_column_int64(statement, 0));
    record.name = col_str(1);
    record.position = {sqlite3_column_double(statement, 2), sqlite3_column_double(statement, 3),
                       sqlite3_column_double(statement, 4)};
    record.yaw = float(sqlite3_column_double(statement, 5));
    record.species = col_str(6);
    record.gender = col_str(7);
    record.location = col_str(8);
    record.appearance = col_str(9);
    record.credits = sqlite3_column_int64(statement, 10);
    record.faction_points = sqlite3_column_int64(statement, 11);
    record.experience = sqlite3_column_int64(statement, 12);
    record.active_loadout = sqlite3_column_int(statement, 13);
    return record;
}

std::optional<CharacterRecord> SqliteCharacterStore::find_one(sqlite3_stmt* statement) {
    const int step = sqlite3_step(statement);
    if (step == SQLITE_DONE) {
        return std::nullopt;
    }
    if (step != SQLITE_ROW) {
        fail(db_, "query");
    }
    return read_row(statement);
}

std::optional<CharacterRecord> SqliteCharacterStore::find(PersistentId id) {
    Reset reset{find_};
    sqlite3_bind_int64(find_, 1, sqlite3_int64(id));
    return find_one(find_);
}

std::optional<CharacterRecord> SqliteCharacterStore::find_by_name(const std::string& name) {
    Reset reset{find_by_name_};
    sqlite3_bind_text(find_by_name_, 1, name.c_str(), int(name.size()), SQLITE_TRANSIENT);
    return find_one(find_by_name_);
}

std::vector<CharacterRecord> SqliteCharacterStore::list_all() {
    Reset reset{list_all_};
    std::vector<CharacterRecord> out;
    for (;;) {
        const int step = sqlite3_step(list_all_);
        if (step == SQLITE_DONE) {
            break;
        }
        if (step != SQLITE_ROW) {
            fail(db_, "list_all");
        }
        out.push_back(read_row(list_all_));
    }
    return out;
}

CharacterRecord SqliteCharacterStore::create_character(const CharacterRecord& input) {
    CharacterRecord record = input;
    if (record.species.empty()) record.species = "human";
    if (record.gender.empty()) record.gender = "male";
    if (record.location.empty()) record.location = "Mos Eisley";
    if (record.appearance.empty()) record.appearance = "{}";

    Reset reset{insert_};
    sqlite3_bind_text(insert_, 1, record.name.c_str(), int(record.name.size()), SQLITE_TRANSIENT);
    sqlite3_bind_double(insert_, 2, record.position.x);
    sqlite3_bind_double(insert_, 3, record.position.y);
    sqlite3_bind_double(insert_, 4, record.position.z);
    sqlite3_bind_double(insert_, 5, record.yaw);
    sqlite3_bind_text(insert_, 6, record.species.c_str(), int(record.species.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(insert_, 7, record.gender.c_str(), int(record.gender.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(insert_, 8, record.location.c_str(), int(record.location.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(insert_, 9, record.appearance.c_str(), int(record.appearance.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int64(insert_, 10, record.credits);
    sqlite3_bind_int64(insert_, 11, record.faction_points);
    sqlite3_bind_int64(insert_, 12, record.experience);
    sqlite3_bind_int(insert_, 13, record.active_loadout);
    if (sqlite3_step(insert_) != SQLITE_DONE) {
        fail(db_, "create character " + record.name);
    }
    record.id = PersistentId(sqlite3_last_insert_rowid(db_));
    return record;
}

void SqliteCharacterStore::save(std::span<const CharacterRecord> characters) {
    exec("BEGIN");
    try {
        for (const CharacterRecord& character : characters) {
            Reset reset{update_};
            sqlite3_bind_double(update_, 1, character.position.x);
            sqlite3_bind_double(update_, 2, character.position.y);
            sqlite3_bind_double(update_, 3, character.position.z);
            sqlite3_bind_double(update_, 4, character.yaw);
            sqlite3_bind_text(update_, 5, character.location.c_str(), int(character.location.size()), SQLITE_TRANSIENT);
            sqlite3_bind_text(update_, 6, character.appearance.c_str(), int(character.appearance.size()), SQLITE_TRANSIENT);
            // (A character the server made before it took looks takes the player's: protocol 68.)
            sqlite3_bind_text(update_, 7, character.species.c_str(), int(character.species.size()), SQLITE_TRANSIENT);
            sqlite3_bind_text(update_, 8, character.gender.c_str(), int(character.gender.size()), SQLITE_TRANSIENT);
            sqlite3_bind_int64(update_, 9, sqlite3_int64(character.id));
            if (sqlite3_step(update_) != SQLITE_DONE) {
                fail(db_, "save character");
            }
            if (sqlite3_changes(db_) != 1) {
                throw std::runtime_error("sqlite: no character " + std::to_string(character.id));
            }
        }
        exec("COMMIT");
    } catch (...) {
        sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

std::string SqliteCharacterStore::get_extra(PersistentId owner_id, const std::string& key) {
    struct Finalize {
        sqlite3_stmt* statement;
        ~Finalize() { sqlite3_finalize(statement); }
    };
    sqlite3_stmt* statement = prepare(db_, "SELECT value FROM character_extras WHERE owner_id = ? AND key = ?");
    Finalize finalize{statement};
    sqlite3_bind_int64(statement, 1, sqlite3_int64(owner_id));
    sqlite3_bind_text(statement, 2, key.c_str(), int(key.size()), SQLITE_TRANSIENT);
    std::string value;
    const int step = sqlite3_step(statement);
    if (step == SQLITE_ROW) {
        const auto* text = reinterpret_cast<const char*>(sqlite3_column_text(statement, 0));
        value = text ? text : "";
    } else if (step != SQLITE_DONE) {
        fail(db_, "get_extra");
    }
    return value;
}

void SqliteCharacterStore::set_extra(PersistentId owner_id, const std::string& key, const std::string& value) {
    sqlite3_stmt* statement = prepare(db_, "INSERT INTO character_extras (owner_id, key, value) VALUES (?, ?, ?) "
                                           "ON CONFLICT(owner_id, key) DO UPDATE SET value = excluded.value");
    sqlite3_bind_int64(statement, 1, sqlite3_int64(owner_id));
    sqlite3_bind_text(statement, 2, key.c_str(), int(key.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(statement, 3, value.c_str(), int(value.size()), SQLITE_TRANSIENT);
    const int step = sqlite3_step(statement);
    sqlite3_finalize(statement);
    if (step != SQLITE_DONE) fail(db_, "set_extra");
}

SocialLists SqliteCharacterStore::load_social(PersistentId owner_id) {
    struct Finalize {
        sqlite3_stmt* statement;
        ~Finalize() { sqlite3_finalize(statement); }
    };
    sqlite3_stmt* statement =
        prepare(db_, "SELECT list, name FROM character_social WHERE owner_id = ? ORDER BY list, place");
    Finalize finalize{statement};
    sqlite3_bind_int64(statement, 1, sqlite3_int64(owner_id));
    SocialLists lists;
    int step = SQLITE_ROW;
    while ((step = sqlite3_step(statement)) == SQLITE_ROW) {
        const auto* text = reinterpret_cast<const char*>(sqlite3_column_text(statement, 1));
        if (text == nullptr || *text == 0) continue;
        (sqlite3_column_int(statement, 0) == 0 ? lists.friends : lists.ignores).emplace_back(text);
    }
    if (step != SQLITE_DONE) fail(db_, "load_social");
    return lists;
}

void SqliteCharacterStore::save_social(PersistentId owner_id, const SocialLists& lists) {
    exec("SAVEPOINT save_social");
    try {
        exec((std::string("DELETE FROM character_social WHERE owner_id = ") + std::to_string(owner_id)).c_str());
        sqlite3_stmt* statement = prepare(db_, "INSERT OR IGNORE INTO character_social (owner_id, list, place, name) "
                                               "VALUES (?, ?, ?, ?)");
        struct Finalize {
            sqlite3_stmt* statement;
            ~Finalize() { sqlite3_finalize(statement); }
        } finalize{statement};
        for (int list = 0; list < 2; ++list) {
            const std::vector<std::string>& names = list == 0 ? lists.friends : lists.ignores;
            for (size_t i = 0; i < names.size(); ++i) {
                sqlite3_reset(statement);
                sqlite3_bind_int64(statement, 1, sqlite3_int64(owner_id));
                sqlite3_bind_int(statement, 2, list);
                sqlite3_bind_int64(statement, 3, sqlite3_int64(i));
                sqlite3_bind_text(statement, 4, names[i].c_str(), int(names[i].size()), SQLITE_TRANSIENT);
                if (sqlite3_step(statement) != SQLITE_DONE) fail(db_, "save_social");
            }
        }
        exec("RELEASE save_social");
    } catch (...) {
        sqlite3_exec(db_, "ROLLBACK TO save_social", nullptr, nullptr, nullptr);
        sqlite3_exec(db_, "RELEASE save_social", nullptr, nullptr, nullptr);
        throw;
    }
}

std::string SqliteCharacterStore::character_name(const std::string& name) {
    struct Finalize {
        sqlite3_stmt* statement;
        ~Finalize() { sqlite3_finalize(statement); }
    };
    // (An exact match first: names differing only in case, if any were saved, each find themselves.)
    sqlite3_stmt* statement = prepare(db_, "SELECT name FROM characters WHERE name = ?1 COLLATE NOCASE "
                                           "ORDER BY name = ?1 DESC, id LIMIT 1");
    Finalize finalize{statement};
    sqlite3_bind_text(statement, 1, name.c_str(), int(name.size()), SQLITE_TRANSIENT);
    std::string found;
    const int step = sqlite3_step(statement);
    if (step == SQLITE_ROW) {
        const auto* text = reinterpret_cast<const char*>(sqlite3_column_text(statement, 0));
        found = text ? text : "";
    } else if (step != SQLITE_DONE) {
        fail(db_, "character_name");
    }
    return found;
}

bool SqliteCharacterStore::update_item_colors(PersistentId item_id, const std::string& color_json) {
    sqlite3_stmt* statement = prepare(db_, "UPDATE items SET color_json = ? WHERE id = ?");
    sqlite3_bind_text(statement, 1, color_json.c_str(), int(color_json.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int64(statement, 2, sqlite3_int64(item_id));
    const int step = sqlite3_step(statement);
    sqlite3_finalize(statement);
    if (step != SQLITE_DONE) fail(db_, "update_item_colors");
    return sqlite3_changes(db_) == 1;
}

bool SqliteCharacterStore::update_item_def(PersistentId item_id, const std::string& def_id) {
    sqlite3_stmt* statement = prepare(db_, "UPDATE items SET def_id = ? WHERE id = ?");
    sqlite3_bind_text(statement, 1, def_id.c_str(), int(def_id.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int64(statement, 2, sqlite3_int64(item_id));
    const int step = sqlite3_step(statement);
    sqlite3_finalize(statement);
    if (step != SQLITE_DONE) fail(db_, "update_item_def");
    return sqlite3_changes(db_) == 1;
}

bool SqliteCharacterStore::remove(PersistentId id) {
    exec((std::string("DELETE FROM character_extras WHERE owner_id = ") + std::to_string(id)).c_str());
    exec((std::string("DELETE FROM character_social WHERE owner_id = ") + std::to_string(id)).c_str());
    {
        Reset r1{remove_items_by_owner_};
        sqlite3_bind_int64(remove_items_by_owner_, 1, sqlite3_int64(id));
        if (sqlite3_step(remove_items_by_owner_) != SQLITE_DONE) {
            fail(db_, "delete character items");
        }
    }
    {
        Reset r2{remove_loadouts_by_owner_};
        sqlite3_bind_int64(remove_loadouts_by_owner_, 1, sqlite3_int64(id));
        if (sqlite3_step(remove_loadouts_by_owner_) != SQLITE_DONE) {
            fail(db_, "delete character loadouts");
        }
    }
    {
        Reset r3{remove_quests_by_owner_};
        sqlite3_bind_int64(remove_quests_by_owner_, 1, sqlite3_int64(id));
        if (sqlite3_step(remove_quests_by_owner_) != SQLITE_DONE) {
            fail(db_, "delete character quests");
        }
    }
    {
        Reset r4{remove_professions_by_owner_};
        sqlite3_bind_int64(remove_professions_by_owner_, 1, sqlite3_int64(id));
        if (sqlite3_step(remove_professions_by_owner_) != SQLITE_DONE) {
            fail(db_, "delete character professions");
        }
    }
    {
        Reset r5{remove_materials_by_owner_};
        sqlite3_bind_int64(remove_materials_by_owner_, 1, sqlite3_int64(id));
        if (sqlite3_step(remove_materials_by_owner_) != SQLITE_DONE) {
            fail(db_, "delete character materials");
        }
    }
    {
        Reset r6{remove_presets_by_owner_};
        sqlite3_bind_int64(remove_presets_by_owner_, 1, sqlite3_int64(id));
        if (sqlite3_step(remove_presets_by_owner_) != SQLITE_DONE) {
            fail(db_, "delete character presets");
        }
    }
    {
        Reset r7{remove_reputation_by_owner_};
        sqlite3_bind_int64(remove_reputation_by_owner_, 1, sqlite3_int64(id));
        if (sqlite3_step(remove_reputation_by_owner_) != SQLITE_DONE) {
            fail(db_, "delete character reputation");
        }
    }
    Reset reset{delete_};
    sqlite3_bind_int64(delete_, 1, sqlite3_int64(id));
    if (sqlite3_step(delete_) != SQLITE_DONE) {
        fail(db_, "delete character");
    }
    return sqlite3_changes(db_) > 0;
}

std::vector<ItemInstance> SqliteCharacterStore::list_items(PersistentId owner_id) {
    Reset reset{list_items_};
    sqlite3_bind_int64(list_items_, 1, sqlite3_int64(owner_id));
    std::vector<ItemInstance> out;
    for (;;) {
        const int step = sqlite3_step(list_items_);
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(db_, "list_items");
        auto col_str = [&](int col) {
            const auto* txt = reinterpret_cast<const char*>(sqlite3_column_text(list_items_, col));
            return txt ? std::string(txt) : std::string();
        };
        ItemInstance inst;
        inst.id = PersistentId(sqlite3_column_int64(list_items_, 0));
        inst.owner_id = PersistentId(sqlite3_column_int64(list_items_, 1));
        inst.def_id = col_str(2);
        inst.grade = clamp_grade(sqlite3_column_int(list_items_, 3));
        inst.quantity = std::max(1, sqlite3_column_int(list_items_, 4));
        inst.custom_name = col_str(5);
        inst.color_json = col_str(6);
        inst.mark = clamp_mark(sqlite3_column_int(list_items_, 7));
        out.push_back(std::move(inst));
    }
    return out;
}

ItemInstance SqliteCharacterStore::grant_item(const ItemInstance& item) {
    ItemInstance copy = item;
    if (copy.color_json.empty()) copy.color_json = "{}";
    if (copy.quantity <= 0) copy.quantity = 1;
    Reset reset{grant_item_};
    sqlite3_bind_int64(grant_item_, 1, sqlite3_int64(copy.owner_id));
    sqlite3_bind_text(grant_item_, 2, copy.def_id.c_str(), int(copy.def_id.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int(grant_item_, 3, int(copy.grade));
    sqlite3_bind_int(grant_item_, 4, copy.quantity);
    sqlite3_bind_text(grant_item_, 5, copy.custom_name.c_str(), int(copy.custom_name.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(grant_item_, 6, copy.color_json.c_str(), int(copy.color_json.size()), SQLITE_TRANSIENT);
    copy.mark = clamp_mark(copy.mark);
    sqlite3_bind_int(grant_item_, 7, copy.mark);
    if (sqlite3_step(grant_item_) != SQLITE_DONE) {
        fail(db_, "grant_item " + copy.def_id);
    }
    copy.id = PersistentId(sqlite3_last_insert_rowid(db_));
    return copy;
}

bool SqliteCharacterStore::remove_item(PersistentId item_id) {
    Reset reset{remove_item_};
    sqlite3_bind_int64(remove_item_, 1, sqlite3_int64(item_id));
    if (sqlite3_step(remove_item_) != SQLITE_DONE) {
        fail(db_, "remove_item");
    }
    return sqlite3_changes(db_) > 0;
}

bool SqliteCharacterStore::update_item_quantity(PersistentId item_id, int quantity) {
    Reset reset{update_item_quantity_};
    sqlite3_bind_int(update_item_quantity_, 1, quantity);
    sqlite3_bind_int64(update_item_quantity_, 2, sqlite3_int64(item_id));
    if (sqlite3_step(update_item_quantity_) != SQLITE_DONE) {
        fail(db_, "update_item_quantity");
    }
    return sqlite3_changes(db_) > 0;
}

std::vector<CharacterLoadout> SqliteCharacterStore::list_loadouts(PersistentId owner_id) {
    Reset reset{list_loadouts_};
    sqlite3_bind_int64(list_loadouts_, 1, sqlite3_int64(owner_id));
    std::vector<CharacterLoadout> out;
    for (;;) {
        const int step = sqlite3_step(list_loadouts_);
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(db_, "list_loadouts");
        auto col_str = [&](int col) {
            const auto* txt = reinterpret_cast<const char*>(sqlite3_column_text(list_loadouts_, col));
            return txt ? std::string(txt) : std::string();
        };
        CharacterLoadout lo;
        lo.slot_index = sqlite3_column_int(list_loadouts_, 0);
        lo.name = col_str(1);
        lo.primary_id = PersistentId(sqlite3_column_int64(list_loadouts_, 2));
        lo.sidearm_id = PersistentId(sqlite3_column_int64(list_loadouts_, 3));
        lo.secondary_id = PersistentId(sqlite3_column_int64(list_loadouts_, 4));
        lo.gear_ids = decode_id_map(col_str(5));
        lo.appearance_ids = decode_id_map(col_str(6));
        lo.companion = col_str(7);
        std::stringstream hidden(col_str(8));
        for (std::string slot; std::getline(hidden, slot, ',');) {
            if (!slot.empty()) lo.appearance_hidden.insert(slot);
        }
        out.push_back(std::move(lo));
    }
    return out;
}

void SqliteCharacterStore::save_loadout(PersistentId owner_id, const CharacterLoadout& loadout) {
    const std::string gear_json = encode_id_map(loadout.gear_ids);
    const std::string app_json = encode_id_map(loadout.appearance_ids);
    std::string hidden;
    for (const std::string& slot : loadout.appearance_hidden) hidden += (hidden.empty() ? "" : ",") + slot;
    Reset reset{save_loadout_};
    sqlite3_bind_int64(save_loadout_, 1, sqlite3_int64(owner_id));
    sqlite3_bind_int(save_loadout_, 2, loadout.slot_index);
    sqlite3_bind_text(save_loadout_, 3, loadout.name.c_str(), int(loadout.name.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int64(save_loadout_, 4, sqlite3_int64(loadout.primary_id));
    sqlite3_bind_int64(save_loadout_, 5, sqlite3_int64(loadout.sidearm_id));
    sqlite3_bind_int64(save_loadout_, 6, sqlite3_int64(loadout.secondary_id));
    sqlite3_bind_text(save_loadout_, 7, gear_json.c_str(), int(gear_json.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(save_loadout_, 8, app_json.c_str(), int(app_json.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(save_loadout_, 9, loadout.companion.c_str(), int(loadout.companion.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(save_loadout_, 10, hidden.c_str(), int(hidden.size()), SQLITE_TRANSIENT);
    if (sqlite3_step(save_loadout_) != SQLITE_DONE) {
        fail(db_, "save_loadout");
    }
}

void SqliteCharacterStore::update_economy(PersistentId id, int64_t credits, int64_t faction_points, int64_t experience,
                                          int active_loadout) {
    Reset reset{update_economy_};
    sqlite3_bind_int64(update_economy_, 1, credits);
    sqlite3_bind_int64(update_economy_, 2, faction_points);
    sqlite3_bind_int64(update_economy_, 3, experience);
    sqlite3_bind_int(update_economy_, 4, active_loadout);
    sqlite3_bind_int64(update_economy_, 5, sqlite3_int64(id));
    if (sqlite3_step(update_economy_) != SQLITE_DONE) {
        fail(db_, "update_economy");
    }
    if (sqlite3_changes(db_) != 1) {
        throw std::runtime_error("sqlite: no character " + std::to_string(id));
    }
}

std::vector<QuestProgress> SqliteCharacterStore::list_quests(PersistentId owner_id) {
    Reset reset{list_quests_};
    sqlite3_bind_int64(list_quests_, 1, sqlite3_int64(owner_id));
    std::vector<QuestProgress> out;
    for (;;) {
        const int step = sqlite3_step(list_quests_);
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(db_, "list_quests");
        const auto* id = reinterpret_cast<const char*>(sqlite3_column_text(list_quests_, 0));
        QuestProgress& q = out.emplace_back();
        q.id = id ? id : "";
        q.step = sqlite3_column_int(list_quests_, 1);
        q.count = sqlite3_column_int(list_quests_, 2);
        q.done = sqlite3_column_int(list_quests_, 3) != 0;
        q.finished = sqlite3_column_int64(list_quests_, 4);
    }
    return out;
}

void SqliteCharacterStore::save_quests(PersistentId owner_id, std::span<const QuestProgress> quests) {
    exec("BEGIN");
    try {
        {
            Reset reset{remove_quests_by_owner_};
            sqlite3_bind_int64(remove_quests_by_owner_, 1, sqlite3_int64(owner_id));
            if (sqlite3_step(remove_quests_by_owner_) != SQLITE_DONE) fail(db_, "save_quests");
        }
        for (const QuestProgress& q : quests) {
            Reset reset{insert_quest_};
            sqlite3_bind_int64(insert_quest_, 1, sqlite3_int64(owner_id));
            sqlite3_bind_text(insert_quest_, 2, q.id.c_str(), int(q.id.size()), SQLITE_TRANSIENT);
            sqlite3_bind_int(insert_quest_, 3, q.step);
            sqlite3_bind_int(insert_quest_, 4, q.count);
            sqlite3_bind_int(insert_quest_, 5, q.done ? 1 : 0);
            sqlite3_bind_int64(insert_quest_, 6, sqlite3_int64(q.finished));
            if (sqlite3_step(insert_quest_) != SQLITE_DONE) fail(db_, "save_quests");
        }
        exec("COMMIT");
    } catch (...) {
        sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

std::vector<ProfessionProgress> SqliteCharacterStore::list_professions(PersistentId owner_id) {
    Reset reset{list_professions_};
    sqlite3_bind_int64(list_professions_, 1, sqlite3_int64(owner_id));
    std::vector<ProfessionProgress> out;
    for (;;) {
        const int step = sqlite3_step(list_professions_);
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(db_, "list_professions");
        const auto* id = reinterpret_cast<const char*>(sqlite3_column_text(list_professions_, 0));
        out.push_back({id ? id : "", sqlite3_column_int64(list_professions_, 1)});
    }
    return out;
}

void SqliteCharacterStore::save_professions(PersistentId owner_id, std::span<const ProfessionProgress> professions) {
    exec("BEGIN");
    try {
        {
            Reset reset{remove_professions_by_owner_};
            sqlite3_bind_int64(remove_professions_by_owner_, 1, sqlite3_int64(owner_id));
            if (sqlite3_step(remove_professions_by_owner_) != SQLITE_DONE) fail(db_, "save_professions");
        }
        for (const ProfessionProgress& p : professions) {
            Reset reset{insert_profession_};
            sqlite3_bind_int64(insert_profession_, 1, sqlite3_int64(owner_id));
            sqlite3_bind_text(insert_profession_, 2, p.id.c_str(), int(p.id.size()), SQLITE_TRANSIENT);
            sqlite3_bind_int64(insert_profession_, 3, p.xp);
            if (sqlite3_step(insert_profession_) != SQLITE_DONE) fail(db_, "save_professions");
        }
        exec("COMMIT");
    } catch (...) {
        sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

namespace {

std::string join_csv(const std::vector<std::string>& list) {
    std::string out;
    for (size_t i = 0; i < list.size(); ++i) {
        if (i > 0) out += ',';
        out += list[i];
    }
    return out;
}

std::vector<std::string> split_csv(const char* raw) {
    std::vector<std::string> out;
    if (!raw || !*raw) return out;
    std::string cur;
    for (const char* p = raw; *p; ++p) {
        if (*p == ',') {
            out.push_back(std::move(cur));
            cur.clear();
        } else {
            cur += *p;
        }
    }
    out.push_back(std::move(cur));
    return out;
}

} // namespace

std::vector<MaterialStack> SqliteCharacterStore::list_materials(PersistentId owner_id) {
    Reset reset{list_materials_};
    sqlite3_bind_int64(list_materials_, 1, sqlite3_int64(owner_id));
    std::vector<MaterialStack> out;
    for (;;) {
        const int step = sqlite3_step(list_materials_);
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(db_, "list_materials");
        const auto* id = reinterpret_cast<const char*>(sqlite3_column_text(list_materials_, 0));
        out.push_back({id ? id : "", sqlite3_column_int64(list_materials_, 1)});
    }
    return out;
}

void SqliteCharacterStore::save_materials(PersistentId owner_id, std::span<const MaterialStack> materials) {
    exec("BEGIN");
    try {
        {
            Reset reset{remove_materials_by_owner_};
            sqlite3_bind_int64(remove_materials_by_owner_, 1, sqlite3_int64(owner_id));
            if (sqlite3_step(remove_materials_by_owner_) != SQLITE_DONE) fail(db_, "save_materials");
        }
        for (const MaterialStack& m : materials) {
            if (m.amount <= 0) continue;
            Reset reset{insert_material_};
            sqlite3_bind_int64(insert_material_, 1, sqlite3_int64(owner_id));
            sqlite3_bind_text(insert_material_, 2, m.resource_id.c_str(), int(m.resource_id.size()), SQLITE_TRANSIENT);
            sqlite3_bind_int64(insert_material_, 3, m.amount);
            if (sqlite3_step(insert_material_) != SQLITE_DONE) fail(db_, "save_materials");
        }
        exec("COMMIT");
    } catch (...) {
        sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

std::vector<RecipePreset> SqliteCharacterStore::list_presets(PersistentId owner_id) {
    Reset reset{list_presets_};
    sqlite3_bind_int64(list_presets_, 1, sqlite3_int64(owner_id));
    std::vector<RecipePreset> out;
    for (;;) {
        const int step = sqlite3_step(list_presets_);
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(db_, "list_presets");
        const auto* name = reinterpret_cast<const char*>(sqlite3_column_text(list_presets_, 0));
        const auto* sch = reinterpret_cast<const char*>(sqlite3_column_text(list_presets_, 1));
        const auto* rids = reinterpret_cast<const char*>(sqlite3_column_text(list_presets_, 2));
        const auto* edefs = reinterpret_cast<const char*>(sqlite3_column_text(list_presets_, 3));
        RecipePreset p;
        p.name = name ? name : "";
        p.schematic_id = sch ? sch : "";
        p.resource_ids = split_csv(rids);
        p.enhancement_defs = split_csv(edefs);
        p.exp_quality_pct = uint8_t(std::clamp(sqlite3_column_int(list_presets_, 4), 0, 100));
        p.mark = uint8_t(std::clamp(sqlite3_column_int(list_presets_, 5), 0, 255));
        out.push_back(std::move(p));
    }
    return out;
}

void SqliteCharacterStore::save_preset(PersistentId owner_id, const RecipePreset& preset) {
    Reset reset{save_preset_};
    const std::string rids = join_csv(preset.resource_ids);
    const std::string edefs = join_csv(preset.enhancement_defs);
    sqlite3_bind_int64(save_preset_, 1, sqlite3_int64(owner_id));
    sqlite3_bind_text(save_preset_, 2, preset.name.c_str(), int(preset.name.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(save_preset_, 3, preset.schematic_id.c_str(), int(preset.schematic_id.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(save_preset_, 4, rids.c_str(), int(rids.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(save_preset_, 5, edefs.c_str(), int(edefs.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int(save_preset_, 6, int(preset.exp_quality_pct));
    sqlite3_bind_int(save_preset_, 7, int(preset.mark));
    if (sqlite3_step(save_preset_) != SQLITE_DONE) fail(db_, "save_preset");
}

bool SqliteCharacterStore::delete_preset(PersistentId owner_id, const std::string& name) {
    Reset reset{delete_preset_};
    sqlite3_bind_int64(delete_preset_, 1, sqlite3_int64(owner_id));
    sqlite3_bind_text(delete_preset_, 2, name.c_str(), int(name.size()), SQLITE_TRANSIENT);
    if (sqlite3_step(delete_preset_) != SQLITE_DONE) fail(db_, "delete_preset");
    return sqlite3_changes(db_) > 0;
}

std::map<std::string, int64_t> SqliteCharacterStore::list_reputation(PersistentId owner_id) {
    Reset reset{list_reputation_};
    sqlite3_bind_int64(list_reputation_, 1, sqlite3_int64(owner_id));
    std::map<std::string, int64_t> out;
    for (;;) {
        const int step = sqlite3_step(list_reputation_);
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(db_, "list_reputation");
        const auto* faction = reinterpret_cast<const char*>(sqlite3_column_text(list_reputation_, 0));
        if (faction && *faction) {
            out[faction] = sqlite3_column_int64(list_reputation_, 1);
        }
    }
    return out;
}

void SqliteCharacterStore::save_reputation(PersistentId owner_id, const std::map<std::string, int64_t>& reputation) {
    exec("BEGIN");
    try {
        {
            Reset reset{remove_reputation_by_owner_};
            sqlite3_bind_int64(remove_reputation_by_owner_, 1, sqlite3_int64(owner_id));
            if (sqlite3_step(remove_reputation_by_owner_) != SQLITE_DONE) fail(db_, "save_reputation");
        }
        for (const auto& [faction, rep] : reputation) {
            Reset reset{insert_reputation_};
            sqlite3_bind_int64(insert_reputation_, 1, sqlite3_int64(owner_id));
            sqlite3_bind_text(insert_reputation_, 2, faction.c_str(), int(faction.size()), SQLITE_TRANSIENT);
            sqlite3_bind_int64(insert_reputation_, 3, rep);
            if (sqlite3_step(insert_reputation_) != SQLITE_DONE) fail(db_, "save_reputation");
        }
        exec("COMMIT");
    } catch (...) {
        sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

int64_t SqliteCharacterStore::record_match(const MatchTelemetry& match) {
    struct Finalize {
        sqlite3_stmt* statement;
        ~Finalize() { sqlite3_finalize(statement); }
    };
    const auto text = [](sqlite3_stmt* st, int index, const std::string& value) {
        sqlite3_bind_text(st, index, value.c_str(), int(value.size()), SQLITE_TRANSIENT);
    };
    exec("BEGIN");
    try {
        int64_t id = 0;
        {
            sqlite3_stmt* st = prepare(
                db_, "INSERT INTO match_telemetry (ended_at, battlefield, map, mode, era, space, team1, team2, winner, "
                     "tickets1, tickets2, score1, score2, duration, captures, players, bots) "
                     "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
            Finalize finalize{st};
            const int64_t ended =
                match.ended_at != 0
                    ? match.ended_at
                    : int64_t(std::chrono::duration_cast<std::chrono::seconds>(
                                  std::chrono::system_clock::now().time_since_epoch())
                                  .count());
            sqlite3_bind_int64(st, 1, ended);
            text(st, 2, match.battlefield);
            text(st, 3, match.map);
            text(st, 4, match.mode);
            text(st, 5, match.era);
            sqlite3_bind_int(st, 6, match.space ? 1 : 0);
            text(st, 7, match.teams[0]);
            text(st, 8, match.teams[1]);
            sqlite3_bind_int(st, 9, match.winner);
            sqlite3_bind_double(st, 10, match.tickets[0]);
            sqlite3_bind_double(st, 11, match.tickets[1]);
            sqlite3_bind_double(st, 12, match.scores[0]);
            sqlite3_bind_double(st, 13, match.scores[1]);
            sqlite3_bind_double(st, 14, match.duration);
            sqlite3_bind_int(st, 15, match.captures);
            sqlite3_bind_int(st, 16, match.player_count());
            sqlite3_bind_int(st, 17, match.bot_count());
            if (sqlite3_step(st) != SQLITE_DONE) fail(db_, "record_match");
            id = sqlite3_last_insert_rowid(db_);
        }
        sqlite3_stmt* st = prepare(db_, "INSERT INTO match_participants (match_id, name, team, bot, kills, deaths, "
                                        "captures, primary_weapon, weapon_kills) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)");
        Finalize finalize{st};
        for (const MatchParticipant& p : match.participants) {
            sqlite3_reset(st);
            sqlite3_bind_int64(st, 1, id);
            text(st, 2, p.name);
            sqlite3_bind_int(st, 3, p.team);
            sqlite3_bind_int(st, 4, p.bot ? 1 : 0);
            sqlite3_bind_int(st, 5, p.kills);
            sqlite3_bind_int(st, 6, p.deaths);
            sqlite3_bind_int(st, 7, p.captures);
            text(st, 8, p.primary_weapon);
            text(st, 9, encode_weapon_kills(p.weapon_kills));
            if (sqlite3_step(st) != SQLITE_DONE) fail(db_, "record_match participant");
        }
        if (match.space_monitored) {
            sqlite3_stmt* sp = prepare(
                db_, "INSERT INTO match_space (match_id, team, peak_aloft, average_aloft, average_bots_aloft, "
                     "share_aloft, summons, loaner_launches, pads_refused, pad_launches, pad_seconds, "
                     "systems_from_ships, systems_on_foot, systems_other, first_system, player_deaths_aloft, "
                     "player_seconds_aloft) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
            Finalize finalize_space{sp};
            for (int team = 0; team < 2; ++team) {
                const SpaceSideTelemetry& t = match.space_sides[size_t(team)];
                sqlite3_reset(sp);
                sqlite3_bind_int64(sp, 1, id);
                sqlite3_bind_int(sp, 2, team);
                sqlite3_bind_int(sp, 3, t.peak_aloft);
                sqlite3_bind_double(sp, 4, t.average_aloft);
                sqlite3_bind_double(sp, 5, t.average_bots_aloft);
                sqlite3_bind_double(sp, 6, t.share_aloft);
                text(sp, 7, encode_weapon_kills(t.summons));
                sqlite3_bind_int(sp, 8, t.loaner_launches);
                sqlite3_bind_int(sp, 9, t.pads_refused);
                sqlite3_bind_int(sp, 10, t.pad_launches);
                sqlite3_bind_double(sp, 11, t.pad_seconds);
                sqlite3_bind_int(sp, 12, t.systems_from_ships);
                sqlite3_bind_int(sp, 13, t.systems_on_foot);
                sqlite3_bind_int(sp, 14, t.systems_other);
                sqlite3_bind_double(sp, 15, t.first_system);
                sqlite3_bind_int(sp, 16, t.player_deaths_aloft);
                sqlite3_bind_double(sp, 17, t.player_seconds_aloft);
                if (sqlite3_step(sp) != SQLITE_DONE) fail(db_, "record_match space");
            }
        }
        exec("COMMIT");
        return id;
    } catch (...) {
        exec("ROLLBACK");
        throw;
    }
}

std::vector<MatchTelemetry> SqliteCharacterStore::list_matches(size_t limit) {
    struct Finalize {
        sqlite3_stmt* statement;
        ~Finalize() { sqlite3_finalize(statement); }
    };
    const auto column = [](sqlite3_stmt* st, int index) {
        const auto* value = reinterpret_cast<const char*>(sqlite3_column_text(st, index));
        return std::string(value ? value : "");
    };
    std::vector<MatchTelemetry> out;
    sqlite3_stmt* st = prepare(db_, "SELECT id, ended_at, battlefield, map, mode, era, space, team1, team2, winner, "
                                    "tickets1, tickets2, score1, score2, duration, captures FROM match_telemetry "
                                    "ORDER BY id DESC LIMIT ?");
    Finalize finalize{st};
    sqlite3_bind_int64(st, 1, sqlite3_int64(std::min<size_t>(limit, size_t(1) << 30)));
    for (;;) {
        const int step = sqlite3_step(st);
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(db_, "list_matches");
        MatchTelemetry m;
        m.id = sqlite3_column_int64(st, 0);
        m.ended_at = sqlite3_column_int64(st, 1);
        m.battlefield = column(st, 2);
        m.map = column(st, 3);
        m.mode = column(st, 4);
        m.era = column(st, 5);
        m.space = sqlite3_column_int(st, 6) != 0;
        m.teams = {column(st, 7), column(st, 8)};
        m.winner = sqlite3_column_int(st, 9);
        m.tickets = {sqlite3_column_double(st, 10), sqlite3_column_double(st, 11)};
        m.scores = {sqlite3_column_double(st, 12), sqlite3_column_double(st, 13)};
        m.duration = sqlite3_column_double(st, 14);
        m.captures = uint16_t(sqlite3_column_int(st, 15));
        out.push_back(std::move(m));
    }
    sqlite3_stmt* people = prepare(db_, "SELECT name, team, bot, kills, deaths, captures, primary_weapon, "
                                        "weapon_kills FROM match_participants WHERE match_id = ?");
    Finalize finalize_people{people};
    for (MatchTelemetry& m : out) {
        sqlite3_reset(people);
        sqlite3_bind_int64(people, 1, m.id);
        for (;;) {
            const int step = sqlite3_step(people);
            if (step == SQLITE_DONE) break;
            if (step != SQLITE_ROW) fail(db_, "list_matches participants");
            MatchParticipant p;
            p.name = column(people, 0);
            p.team = sqlite3_column_int(people, 1);
            p.bot = sqlite3_column_int(people, 2) != 0;
            p.kills = uint16_t(sqlite3_column_int(people, 3));
            p.deaths = uint16_t(sqlite3_column_int(people, 4));
            p.captures = uint16_t(sqlite3_column_int(people, 5));
            p.primary_weapon = column(people, 6);
            p.weapon_kills = decode_weapon_kills(column(people, 7));
            m.participants.push_back(std::move(p));
        }
    }
    sqlite3_stmt* sp = prepare(db_, "SELECT team, peak_aloft, average_aloft, average_bots_aloft, share_aloft, summons, "
                                    "loaner_launches, pads_refused, pad_launches, pad_seconds, systems_from_ships, "
                                    "systems_on_foot, systems_other, first_system, player_deaths_aloft, "
                                    "player_seconds_aloft FROM match_space WHERE match_id = ?");
    Finalize finalize_space{sp};
    for (MatchTelemetry& m : out) {
        sqlite3_reset(sp);
        sqlite3_bind_int64(sp, 1, m.id);
        for (;;) {
            const int step = sqlite3_step(sp);
            if (step == SQLITE_DONE) break;
            if (step != SQLITE_ROW) fail(db_, "list_matches space");
            const int team = sqlite3_column_int(sp, 0);
            if (team < 0 || team > 1) continue;
            SpaceSideTelemetry& t = m.space_sides[size_t(team)];
            m.space_monitored = true;
            t.peak_aloft = uint16_t(sqlite3_column_int(sp, 1));
            t.average_aloft = sqlite3_column_double(sp, 2);
            t.average_bots_aloft = sqlite3_column_double(sp, 3);
            t.share_aloft = sqlite3_column_double(sp, 4);
            t.summons = decode_weapon_kills(column(sp, 5));
            t.loaner_launches = uint16_t(sqlite3_column_int(sp, 6));
            t.pads_refused = uint16_t(sqlite3_column_int(sp, 7));
            t.pad_launches = uint16_t(sqlite3_column_int(sp, 8));
            t.pad_seconds = sqlite3_column_double(sp, 9);
            t.systems_from_ships = uint16_t(sqlite3_column_int(sp, 10));
            t.systems_on_foot = uint16_t(sqlite3_column_int(sp, 11));
            t.systems_other = uint16_t(sqlite3_column_int(sp, 12));
            t.first_system = sqlite3_column_double(sp, 13);
            t.player_deaths_aloft = uint16_t(sqlite3_column_int(sp, 14));
            t.player_seconds_aloft = sqlite3_column_double(sp, 15);
        }
    }
    return out;
}

int64_t SqliteCharacterStore::record_bug(const BugReport& report) {
    struct Finalize {
        sqlite3_stmt* statement;
        ~Finalize() { sqlite3_finalize(statement); }
    };
    {
        sqlite3_stmt* count = prepare(db_, "SELECT COUNT(*) FROM bug_reports");
        Finalize finalize{count};
        if (sqlite3_step(count) != SQLITE_ROW) fail(db_, "record_bug count");
        if (sqlite3_column_int64(count, 0) >= max_bug_reports) return 0;
    }
    const auto text = [](sqlite3_stmt* st, int index, const std::string& value) {
        sqlite3_bind_text(st, index, value.c_str(), int(value.size()), SQLITE_TRANSIENT);
    };
    sqlite3_stmt* st = prepare(db_, "INSERT INTO bug_reports (reported_at, reporter, account, server, location, "
                                    "x, y, z, text, context) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    Finalize finalize{st};
    const int64_t at = report.reported_at != 0
                           ? report.reported_at
                           : int64_t(std::chrono::duration_cast<std::chrono::seconds>(
                                         std::chrono::system_clock::now().time_since_epoch())
                                         .count());
    sqlite3_bind_int64(st, 1, at);
    text(st, 2, report.reporter);
    sqlite3_bind_int64(st, 3, sqlite3_int64(report.account));
    text(st, 4, report.server);
    text(st, 5, report.location);
    sqlite3_bind_double(st, 6, report.position.x);
    sqlite3_bind_double(st, 7, report.position.y);
    sqlite3_bind_double(st, 8, report.position.z);
    text(st, 9, report.text);
    text(st, 10, report.context);
    if (sqlite3_step(st) != SQLITE_DONE) fail(db_, "record_bug");
    return sqlite3_last_insert_rowid(db_);
}

std::vector<BugReport> SqliteCharacterStore::list_bugs(size_t limit) {
    struct Finalize {
        sqlite3_stmt* statement;
        ~Finalize() { sqlite3_finalize(statement); }
    };
    const auto column = [](sqlite3_stmt* st, int index) {
        const auto* value = reinterpret_cast<const char*>(sqlite3_column_text(st, index));
        return std::string(value ? value : "");
    };
    std::vector<BugReport> out;
    sqlite3_stmt* st = prepare(db_, "SELECT id, reported_at, reporter, account, server, location, x, y, z, text, "
                                    "context FROM bug_reports ORDER BY id DESC LIMIT ?");
    Finalize finalize{st};
    sqlite3_bind_int64(st, 1, sqlite3_int64(std::min<size_t>(limit, size_t(1) << 30)));
    for (;;) {
        const int step = sqlite3_step(st);
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(db_, "list_bugs");
        BugReport r;
        r.id = sqlite3_column_int64(st, 0);
        r.reported_at = sqlite3_column_int64(st, 1);
        r.reporter = column(st, 2);
        r.account = uint64_t(sqlite3_column_int64(st, 3));
        r.server = column(st, 4);
        r.location = column(st, 5);
        r.position = {sqlite3_column_double(st, 6), sqlite3_column_double(st, 7), sqlite3_column_double(st, 8)};
        r.text = column(st, 9);
        r.context = column(st, 10);
        out.push_back(std::move(r));
    }
    return out;
}

int64_t SqliteCharacterStore::clear_bugs() {
    exec("DELETE FROM bug_reports");
    return sqlite3_changes64(db_);
}

int64_t SqliteCharacterStore::record_player_report(const PlayerReport& report) {
    struct Finalize {
        sqlite3_stmt* statement;
        ~Finalize() { sqlite3_finalize(statement); }
    };
    {
        sqlite3_stmt* count = prepare(db_, "SELECT COUNT(*) FROM player_reports");
        Finalize finalize{count};
        if (sqlite3_step(count) != SQLITE_ROW) fail(db_, "record_player_report count");
        if (sqlite3_column_int64(count, 0) >= max_player_reports) return 0;
    }
    const auto text = [](sqlite3_stmt* st, int index, const std::string& value) {
        sqlite3_bind_text(st, index, value.c_str(), int(value.size()), SQLITE_TRANSIENT);
    };
    sqlite3_stmt* st = prepare(db_, "INSERT INTO player_reports (reported_at, reporter, account, target, "
                                    "target_account, server, location, reason, text, evidence) "
                                    "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    Finalize finalize{st};
    const int64_t at = report.reported_at != 0
                           ? report.reported_at
                           : int64_t(std::chrono::duration_cast<std::chrono::seconds>(
                                         std::chrono::system_clock::now().time_since_epoch())
                                         .count());
    sqlite3_bind_int64(st, 1, at);
    text(st, 2, report.reporter);
    sqlite3_bind_int64(st, 3, sqlite3_int64(report.account));
    text(st, 4, report.target);
    sqlite3_bind_int64(st, 5, sqlite3_int64(report.target_account));
    text(st, 6, report.server);
    text(st, 7, report.location);
    text(st, 8, report.reason);
    text(st, 9, report.text);
    text(st, 10, report.evidence);
    if (sqlite3_step(st) != SQLITE_DONE) fail(db_, "record_player_report");
    return sqlite3_last_insert_rowid(db_);
}

std::vector<PlayerReport> SqliteCharacterStore::list_player_reports(size_t limit) {
    struct Finalize {
        sqlite3_stmt* statement;
        ~Finalize() { sqlite3_finalize(statement); }
    };
    const auto column = [](sqlite3_stmt* st, int index) {
        const auto* value = reinterpret_cast<const char*>(sqlite3_column_text(st, index));
        return std::string(value ? value : "");
    };
    std::vector<PlayerReport> out;
    sqlite3_stmt* st = prepare(db_, "SELECT id, reported_at, reporter, account, target, target_account, server, "
                                    "location, reason, text, evidence FROM player_reports "
                                    "ORDER BY id DESC LIMIT ?");
    Finalize finalize{st};
    sqlite3_bind_int64(st, 1, sqlite3_int64(std::min<size_t>(limit, size_t(1) << 30)));
    for (;;) {
        const int step = sqlite3_step(st);
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(db_, "list_player_reports");
        PlayerReport r;
        r.id = sqlite3_column_int64(st, 0);
        r.reported_at = sqlite3_column_int64(st, 1);
        r.reporter = column(st, 2);
        r.account = uint64_t(sqlite3_column_int64(st, 3));
        r.target = column(st, 4);
        r.target_account = uint64_t(sqlite3_column_int64(st, 5));
        r.server = column(st, 6);
        r.location = column(st, 7);
        r.reason = column(st, 8);
        r.text = column(st, 9);
        r.evidence = column(st, 10);
        out.push_back(std::move(r));
    }
    return out;
}

int64_t SqliteCharacterStore::clear_player_reports() {
    exec("DELETE FROM player_reports");
    return sqlite3_changes64(db_);
}

int64_t SqliteCharacterStore::count_player_reports_by(uint64_t account, int64_t since) {
    if (account == 0) return 0;
    struct Finalize {
        sqlite3_stmt* statement;
        ~Finalize() { sqlite3_finalize(statement); }
    };
    sqlite3_stmt* st = prepare(db_, "SELECT COUNT(*) FROM player_reports WHERE account = ? AND reported_at >= ?");
    Finalize finalize{st};
    sqlite3_bind_int64(st, 1, sqlite3_int64(account));
    sqlite3_bind_int64(st, 2, sqlite3_int64(since));
    if (sqlite3_step(st) != SQLITE_ROW) fail(db_, "count_player_reports_by");
    return sqlite3_column_int64(st, 0);
}

// Player structures (StructureStore). Rare (a placement, a payment, the
// hourly sweep): statements are made as they're needed.
namespace {

struct Statement {
    sqlite3_stmt* st;
    ~Statement() { sqlite3_finalize(st); }
};

void bind_text(sqlite3_stmt* st, int index, const std::string& value) {
    sqlite3_bind_text(st, index, value.c_str(), int(value.size()), SQLITE_TRANSIENT);
}

std::string text_column(sqlite3_stmt* st, int index) {
    const auto* text = reinterpret_cast<const char*>(sqlite3_column_text(st, index));
    return text ? std::string(text, size_t(sqlite3_column_bytes(st, index))) : std::string();
}

// Its yaw in the `quarter` column (docs/HOUSING.md, Placement overhaul): a
// quarter turn as 0 to 3, as it always was; any other angle (a Game
// Master's) as 4 + its microradians in [0, 2 pi).
int64_t structure_yaw_column(double yaw) {
    const double turn = 2 * std::numbers::pi;
    double y = std::fmod(yaw, turn);
    if (y < 0) y += turn;
    const int quarter = structure_quarter(y);
    if (std::abs(y - structure_yaw(quarter)) < 1e-6 || std::abs(y - turn) < 1e-6) return quarter;
    return 4 + std::llround(y * 1e6);
}
double structure_yaw_of_column(int64_t v) { return v < 4 ? structure_yaw(int(v)) : double(v - 4) * 1e-6; }

constexpr const char* structure_columns =
    "id, planet, type, owner, owner_name, name, x, y, z, quarter, state, deed, grade, placed_at, ready_at, pool, "
    "condition, accrued_at, condemned_at, public";

// The columns after id, in structure_columns' order, bound from index 1.
void bind_structure(sqlite3_stmt* st, const StructureRecord& r) {
    const PlacedStructure& s = r.placed;
    bind_text(st, 1, r.planet);
    bind_text(st, 2, r.type);
    sqlite3_bind_int64(st, 3, sqlite3_int64(s.owner));
    bind_text(st, 4, s.owner_name);
    bind_text(st, 5, s.name);
    sqlite3_bind_double(st, 6, s.placement.position.x);
    sqlite3_bind_double(st, 7, s.placement.position.y);
    sqlite3_bind_double(st, 8, s.placement.position.z);
    sqlite3_bind_int64(st, 9, structure_yaw_column(s.placement.yaw));
    sqlite3_bind_int(st, 10, int(s.state));
    bind_text(st, 11, s.deed);
    sqlite3_bind_int(st, 12, s.grade);
    sqlite3_bind_int64(st, 13, s.placed_at);
    sqlite3_bind_int64(st, 14, s.ready_at);
    sqlite3_bind_double(st, 15, s.pool);
    sqlite3_bind_double(st, 16, s.condition);
    sqlite3_bind_int64(st, 17, s.accrued_at);
    sqlite3_bind_int64(st, 18, s.condemned_at);
    sqlite3_bind_int(st, 19, s.is_public ? 1 : 0);
}

StructureRecord read_structure(sqlite3_stmt* st) {
    StructureRecord r;
    PlacedStructure& s = r.placed;
    s.id = uint64_t(sqlite3_column_int64(st, 0));
    r.planet = text_column(st, 1);
    r.type = text_column(st, 2);
    s.owner = uint64_t(sqlite3_column_int64(st, 3));
    s.owner_name = text_column(st, 4);
    s.name = text_column(st, 5);
    s.placement.position = {sqlite3_column_double(st, 6), sqlite3_column_double(st, 7), sqlite3_column_double(st, 8)};
    s.placement.yaw = structure_yaw_of_column(sqlite3_column_int64(st, 9));
    const int state = sqlite3_column_int(st, 10);
    s.state = state >= 0 && state <= int(StructureState::condemned) ? StructureState(state) : StructureState::standing;
    s.deed = text_column(st, 11);
    s.grade = sqlite3_column_int(st, 12);
    s.placed_at = sqlite3_column_int64(st, 13);
    s.ready_at = sqlite3_column_int64(st, 14);
    s.pool = sqlite3_column_double(st, 15);
    s.condition = sqlite3_column_double(st, 16);
    s.accrued_at = sqlite3_column_int64(st, 17);
    s.condemned_at = sqlite3_column_int64(st, 18);
    s.is_public = sqlite3_column_int(st, 19) != 0;
    return r;
}

} // namespace

std::vector<StructureRecord> SqliteCharacterStore::list_where(const char* where, const std::string& text,
                                                             int64_t number) {
    std::vector<StructureRecord> out;
    {
        Statement q{prepare(db_, (std::string("SELECT ") + structure_columns + " FROM structures WHERE " + where +
                                  " ORDER BY id ASC")
                                     .c_str())};
        if (!text.empty()) bind_text(q.st, 1, text);
        else sqlite3_bind_int64(q.st, 1, number);
        for (;;) {
            const int step = sqlite3_step(q.st);
            if (step == SQLITE_DONE) break;
            if (step != SQLITE_ROW) fail(db_, "list structures");
            out.push_back(read_structure(q.st));
        }
    }
    Statement lists{prepare(db_, "SELECT list, name FROM structure_permissions WHERE structure = ? ORDER BY rowid")};
    for (StructureRecord& r : out) {
        sqlite3_reset(lists.st);
        sqlite3_bind_int64(lists.st, 1, sqlite3_int64(r.placed.id));
        for (;;) {
            const int step = sqlite3_step(lists.st);
            if (step == SQLITE_DONE) break;
            if (step != SQLITE_ROW) fail(db_, "list structure permissions");
            const std::string list = text_column(lists.st, 0);
            std::string name = text_column(lists.st, 1);
            if (list == "admin") r.placed.admins.push_back(std::move(name));
            else if (list == "entry") r.placed.entry.push_back(std::move(name));
            else if (list == "ban") r.placed.bans.push_back(std::move(name));
            else if (list == "hopper") r.placed.hoppers.push_back(std::move(name));
            else if (list == "vendor") r.placed.vendors.push_back(std::move(name));
            else if (list == "villager") r.placed.villager = std::move(name);  // (H11: one, its villager)
        }
    }
    Statement inst{prepare(db_, "SELECT resource, running, power, harvested_at, hopper FROM structure_installations "
                                "WHERE structure = ?")};
    for (StructureRecord& r : out) {
        sqlite3_reset(inst.st);
        sqlite3_bind_int64(inst.st, 1, sqlite3_int64(r.placed.id));
        const int step = sqlite3_step(inst.st);
        if (step == SQLITE_DONE) continue;
        if (step != SQLITE_ROW) fail(db_, "list structure installations");
        InstallationState& st = r.placed.installation;
        st.resource = text_column(inst.st, 0);
        st.running = sqlite3_column_int(inst.st, 1) != 0;
        st.power = sqlite3_column_double(inst.st, 2);
        st.harvested_at = sqlite3_column_int64(inst.st, 3);
        std::istringstream hopper(text_column(inst.st, 4));
        std::string entry;
        while (std::getline(hopper, entry, ';')) {
            std::istringstream fields(entry);
            HopperStack h;
            if (fields >> h.resource >> h.amount && h.amount > 0) st.hopper.push_back(std::move(h));
        }
    }
    Statement marks{prepare(db_, "SELECT marks FROM structure_marks WHERE structure = ?")};
    for (StructureRecord& r : out) {
        sqlite3_reset(marks.st);
        sqlite3_bind_int64(marks.st, 1, sqlite3_int64(r.placed.id));
        const int step = sqlite3_step(marks.st);
        if (step == SQLITE_DONE) continue;
        if (step != SQLITE_ROW) fail(db_, "list structure marks");
        r.placed.marks = text_column(marks.st, 0);
    }
    Statement factories{prepare(db_, "SELECT run, output FROM structure_factories WHERE structure = ?")};
    for (StructureRecord& r : out) {
        sqlite3_reset(factories.st);
        sqlite3_bind_int64(factories.st, 1, sqlite3_int64(r.placed.id));
        const int step = sqlite3_step(factories.st);
        if (step == SQLITE_DONE) continue;
        if (step != SQLITE_ROW) fail(db_, "list structure factories");
        r.placed.factory = parse_factory_run(text_column(factories.st, 0));
        r.placed.output = parse_factory_output(text_column(factories.st, 1));
    }
    return out;
}

std::vector<StructureRecord> SqliteCharacterStore::list_structures(const std::string& planet) {
    if (planet.empty()) return list_where("planet = ''", {}, 0);
    return list_where("planet = ?", planet, 0);
}

std::vector<StructureRecord> SqliteCharacterStore::list_owned(PersistentId owner) {
    return list_where("owner = ?", {}, int64_t(owner));
}

void SqliteCharacterStore::save_permissions(const StructureRecord& record) {
    {
        Statement clear{prepare(db_, "DELETE FROM structure_permissions WHERE structure = ?")};
        sqlite3_bind_int64(clear.st, 1, sqlite3_int64(record.placed.id));
        if (sqlite3_step(clear.st) != SQLITE_DONE) fail(db_, "clear structure permissions");
    }
    Statement add{prepare(db_, "INSERT OR IGNORE INTO structure_permissions (structure, list, name) VALUES (?, ?, ?)")};
    const auto put = [&](const char* list, const std::vector<std::string>& names) {
        for (const std::string& name : names) {
            sqlite3_reset(add.st);
            sqlite3_bind_int64(add.st, 1, sqlite3_int64(record.placed.id));
            bind_text(add.st, 2, list);
            bind_text(add.st, 3, name);
            if (sqlite3_step(add.st) != SQLITE_DONE) fail(db_, "save structure permission");
        }
    };
    put("admin", record.placed.admins);
    put("entry", record.placed.entry);
    put("ban", record.placed.bans);
    put("hopper", record.placed.hoppers);
    put("vendor", record.placed.vendors);
    // H11: its villager, as a list of one (no schema change).
    if (!record.placed.villager.empty()) put("villager", {record.placed.villager});
    // Its maker's marks: kept only when there are any.
    if (record.placed.marks.empty()) {
        Statement clear{prepare(db_, "DELETE FROM structure_marks WHERE structure = ?")};
        sqlite3_bind_int64(clear.st, 1, sqlite3_int64(record.placed.id));
        if (sqlite3_step(clear.st) != SQLITE_DONE) fail(db_, "clear structure marks");
    } else {
        Statement put_marks{prepare(db_, "INSERT OR REPLACE INTO structure_marks (structure, marks) VALUES (?, ?)")};
        sqlite3_bind_int64(put_marks.st, 1, sqlite3_int64(record.placed.id));
        bind_text(put_marks.st, 2, record.placed.marks);
        if (sqlite3_step(put_marks.st) != SQLITE_DONE) fail(db_, "save structure marks");
    }
    // A factory's run and output: kept only when there are any.
    const std::string run = factory_run_text(record.placed.factory);
    const std::string output = factory_output_text(record.placed.output);
    if (run.empty() && output.empty()) {
        Statement clear{prepare(db_, "DELETE FROM structure_factories WHERE structure = ?")};
        sqlite3_bind_int64(clear.st, 1, sqlite3_int64(record.placed.id));
        if (sqlite3_step(clear.st) != SQLITE_DONE) fail(db_, "clear structure factory");
    } else {
        Statement put_factory{prepare(db_, "INSERT OR REPLACE INTO structure_factories (structure, run, output) "
                                           "VALUES (?, ?, ?)")};
        sqlite3_bind_int64(put_factory.st, 1, sqlite3_int64(record.placed.id));
        bind_text(put_factory.st, 2, run);
        bind_text(put_factory.st, 3, output);
        if (sqlite3_step(put_factory.st) != SQLITE_DONE) fail(db_, "save structure factory");
    }
    // Its installation's state: kept only when there's any.
    const InstallationState& st = record.placed.installation;
    if (st.resource.empty() && !st.running && st.power <= 0 && st.harvested_at == 0 && st.hopper.empty()) {
        Statement clear{prepare(db_, "DELETE FROM structure_installations WHERE structure = ?")};
        sqlite3_bind_int64(clear.st, 1, sqlite3_int64(record.placed.id));
        if (sqlite3_step(clear.st) != SQLITE_DONE) fail(db_, "clear structure installation");
        return;
    }
    std::string hopper;
    for (const HopperStack& h : st.hopper) {
        if (!hopper.empty()) hopper += ';';
        hopper += std::format("{} {}", h.resource, h.amount);
    }
    Statement inst{prepare(db_, "INSERT OR REPLACE INTO structure_installations (structure, resource, running, "
                                "power, harvested_at, hopper) VALUES (?, ?, ?, ?, ?, ?)")};
    sqlite3_bind_int64(inst.st, 1, sqlite3_int64(record.placed.id));
    bind_text(inst.st, 2, st.resource);
    sqlite3_bind_int(inst.st, 3, st.running ? 1 : 0);
    sqlite3_bind_double(inst.st, 4, st.power);
    sqlite3_bind_int64(inst.st, 5, st.harvested_at);
    bind_text(inst.st, 6, hopper);
    if (sqlite3_step(inst.st) != SQLITE_DONE) fail(db_, "save structure installation");
}

StructureRecord SqliteCharacterStore::create_structure(const StructureRecord& record) {
    StructureRecord saved = record;
    exec("BEGIN");
    try {
        Statement st{prepare(db_, "INSERT INTO structures (planet, type, owner, owner_name, name, x, y, z, quarter, "
                                  "state, deed, grade, placed_at, ready_at, pool, condition, accrued_at, "
                                  "condemned_at, public) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)")};
        bind_structure(st.st, record);
        if (sqlite3_step(st.st) != SQLITE_DONE) fail(db_, "create structure");
        saved.placed.id = uint64_t(sqlite3_last_insert_rowid(db_));
        save_permissions(saved);
        exec("COMMIT");
    } catch (...) {
        exec("ROLLBACK");
        throw;
    }
    return saved;
}

void SqliteCharacterStore::save_structure(const StructureRecord& record) {
    exec("BEGIN");
    try {
        Statement st{prepare(db_, "UPDATE structures SET planet = ?, type = ?, owner = ?, owner_name = ?, name = ?, "
                                  "x = ?, y = ?, z = ?, quarter = ?, state = ?, deed = ?, grade = ?, placed_at = ?, "
                                  "ready_at = ?, pool = ?, condition = ?, accrued_at = ?, condemned_at = ?, "
                                  "public = ? WHERE id = ?")};
        bind_structure(st.st, record);
        sqlite3_bind_int64(st.st, 20, sqlite3_int64(record.placed.id));
        if (sqlite3_step(st.st) != SQLITE_DONE) fail(db_, "save structure");
        save_permissions(record);
        exec("COMMIT");
    } catch (...) {
        exec("ROLLBACK");
        throw;
    }
}

namespace {

constexpr const char* city_columns =
    "id, planet, name, hall, x, y, z, mayor, mayor_name, rank, founded_at, deadline, ranked_at, faction, warned_at, "
    "treasury, income_tax, property_tax, sales_tax, travel_fee, registered, term_ends, zoned, specialization, "
    "specialized_at, ledger, perk_sales, perk_travel, perk_build";

// Binds a city's columns after its id, from `first`.
void bind_city(sqlite3_stmt* st, int first, const City& c) {
    bind_text(st, first, c.planet);
    bind_text(st, first + 1, c.name);
    sqlite3_bind_int64(st, first + 2, sqlite3_int64(c.hall));
    sqlite3_bind_double(st, first + 3, c.center.x);
    sqlite3_bind_double(st, first + 4, c.center.y);
    sqlite3_bind_double(st, first + 5, c.center.z);
    sqlite3_bind_int64(st, first + 6, sqlite3_int64(c.mayor));
    bind_text(st, first + 7, c.mayor_name);
    sqlite3_bind_int64(st, first + 8, c.rank);
    sqlite3_bind_int64(st, first + 9, c.founded_at);
    sqlite3_bind_int64(st, first + 10, c.deadline);
    sqlite3_bind_int64(st, first + 11, c.ranked_at);
    bind_text(st, first + 12, c.faction);
    sqlite3_bind_int64(st, first + 13, c.warned_at);
    sqlite3_bind_double(st, first + 14, c.treasury);
    sqlite3_bind_int64(st, first + 15, c.income_tax);
    sqlite3_bind_int64(st, first + 16, c.property_tax);
    sqlite3_bind_int64(st, first + 17, c.sales_tax);
    sqlite3_bind_int64(st, first + 18, c.travel_fee);
    sqlite3_bind_int64(st, first + 19, c.registered ? 1 : 0);
    sqlite3_bind_int64(st, first + 20, c.term_ends);
    sqlite3_bind_int64(st, first + 21, c.zoned ? 1 : 0);
    bind_text(st, first + 22, c.specialization);
    sqlite3_bind_int64(st, first + 23, c.specialized_at);
    bind_text(st, first + 24, city_ledger_text(c.ledger));
    sqlite3_bind_int64(st, first + 25, c.perk_sales);
    sqlite3_bind_int64(st, first + 26, c.perk_travel);
    sqlite3_bind_int64(st, first + 27, c.perk_build);
}

} // namespace

std::vector<City> SqliteCharacterStore::list_cities(const std::string& planet) {
    Statement q{prepare(db_, (std::string("SELECT ") + city_columns + " FROM cities WHERE planet = ? ORDER BY id").c_str())};
    bind_text(q.st, 1, planet);
    std::vector<City> out;
    int rc;
    while ((rc = sqlite3_step(q.st)) == SQLITE_ROW) {
        City c;
        c.id = PersistentId(sqlite3_column_int64(q.st, 0));
        c.planet = text_column(q.st, 1);
        c.name = text_column(q.st, 2);
        c.hall = PersistentId(sqlite3_column_int64(q.st, 3));
        c.center = {sqlite3_column_double(q.st, 4), sqlite3_column_double(q.st, 5), sqlite3_column_double(q.st, 6)};
        c.mayor = PersistentId(sqlite3_column_int64(q.st, 7));
        c.mayor_name = text_column(q.st, 8);
        c.rank = int(sqlite3_column_int64(q.st, 9));
        c.founded_at = sqlite3_column_int64(q.st, 10);
        c.deadline = sqlite3_column_int64(q.st, 11);
        c.ranked_at = sqlite3_column_int64(q.st, 12);
        c.faction = text_column(q.st, 13);
        c.warned_at = sqlite3_column_int64(q.st, 14);
        c.treasury = sqlite3_column_double(q.st, 15);
        c.income_tax = int(sqlite3_column_int64(q.st, 16));
        c.property_tax = int(sqlite3_column_int64(q.st, 17));
        c.sales_tax = int(sqlite3_column_int64(q.st, 18));
        c.travel_fee = int(sqlite3_column_int64(q.st, 19));
        c.registered = sqlite3_column_int64(q.st, 20) != 0;
        c.term_ends = sqlite3_column_int64(q.st, 21);
        c.zoned = sqlite3_column_int64(q.st, 22) != 0;
        c.specialization = text_column(q.st, 23);
        c.specialized_at = sqlite3_column_int64(q.st, 24);
        c.ledger = parse_city_ledger(text_column(q.st, 25));
        c.perk_sales = uint8_t(std::clamp<int64_t>(sqlite3_column_int64(q.st, 26), 0, 6));
        c.perk_travel = uint8_t(std::clamp<int64_t>(sqlite3_column_int64(q.st, 27), 0, 6));
        c.perk_build = uint8_t(std::clamp<int64_t>(sqlite3_column_int64(q.st, 28), 0, 6));
        out.push_back(std::move(c));
    }
    if (rc != SQLITE_DONE) fail(db_, "list cities");
    for (City& c : out) load_city_people(c);
    return out;
}

void SqliteCharacterStore::load_city_people(City& c) {
    Statement q{prepare(db_, "SELECT role, character, name, candidate FROM city_people WHERE city = ? ORDER BY id")};
    sqlite3_bind_int64(q.st, 1, sqlite3_int64(c.id));
    int rc;
    while ((rc = sqlite3_step(q.st)) == SQLITE_ROW) {
        const std::string role = text_column(q.st, 0);
        const uint64_t who = uint64_t(sqlite3_column_int64(q.st, 1));
        std::string name = text_column(q.st, 2);
        if (role == "vote") c.votes.push_back({who, uint64_t(sqlite3_column_int64(q.st, 3))});
        else if (role == "candidate") c.candidates.push_back({who, std::move(name)});
        else if (role == "militia") c.militia.push_back({who, std::move(name)});
        else if (role == "ban") c.bans.push_back({who, std::move(name)});
        else if (role == "permit") c.permits.push_back({who, std::move(name)});
    }
    if (rc != SQLITE_DONE) fail(db_, "list city people");
}

void SqliteCharacterStore::save_city_people(const City& c) {
    {
        Statement del{prepare(db_, "DELETE FROM city_people WHERE city = ?")};
        sqlite3_bind_int64(del.st, 1, sqlite3_int64(c.id));
        if (sqlite3_step(del.st) != SQLITE_DONE) fail(db_, "clear city people");
    }
    Statement add{prepare(db_, "INSERT INTO city_people (city, role, character, name, candidate) VALUES (?, ?, ?, ?, ?)")};
    const auto put = [&](const char* role, uint64_t who, const std::string& name, uint64_t candidate) {
        sqlite3_reset(add.st);
        sqlite3_bind_int64(add.st, 1, sqlite3_int64(c.id));
        sqlite3_bind_text(add.st, 2, role, -1, SQLITE_STATIC);
        sqlite3_bind_int64(add.st, 3, sqlite3_int64(who));
        bind_text(add.st, 4, name);
        sqlite3_bind_int64(add.st, 5, sqlite3_int64(candidate));
        if (sqlite3_step(add.st) != SQLITE_DONE) fail(db_, "save city people");
    };
    for (const CityPerson& p : c.candidates) put("candidate", p.id, p.name, 0);
    for (const CityVote& v : c.votes) put("vote", v.voter, "", v.candidate);
    for (const CityPerson& p : c.militia) put("militia", p.id, p.name, 0);
    for (const CityPerson& p : c.bans) put("ban", p.id, p.name, 0);
    for (const CityPerson& p : c.permits) put("permit", p.id, p.name, 0);
}

City SqliteCharacterStore::create_city(const City& city) {
    Statement st{prepare(db_, "INSERT INTO cities (planet, name, hall, x, y, z, mayor, mayor_name, rank, founded_at, "
                              "deadline, ranked_at, faction, warned_at, treasury, income_tax, property_tax, "
                              "sales_tax, travel_fee, registered, term_ends, zoned, specialization, specialized_at, "
                              "ledger, perk_sales, perk_travel, perk_build) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, "
                              "?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)")};
    bind_city(st.st, 1, city);
    if (sqlite3_step(st.st) != SQLITE_DONE) fail(db_, "create city");
    City saved = city;
    saved.id = PersistentId(sqlite3_last_insert_rowid(db_));
    save_city_people(saved);
    return saved;
}

void SqliteCharacterStore::save_city(const City& city) {
    Statement st{prepare(db_, "UPDATE cities SET planet = ?, name = ?, hall = ?, x = ?, y = ?, z = ?, mayor = ?, "
                              "mayor_name = ?, rank = ?, founded_at = ?, deadline = ?, ranked_at = ?, faction = ?, "
                              "warned_at = ?, treasury = ?, income_tax = ?, property_tax = ?, sales_tax = ?, "
                              "travel_fee = ?, registered = ?, term_ends = ?, zoned = ?, specialization = ?, "
                              "specialized_at = ?, ledger = ?, perk_sales = ?, perk_travel = ?, perk_build = ? "
                              "WHERE id = ?")};
    bind_city(st.st, 1, city);
    sqlite3_bind_int64(st.st, 29, sqlite3_int64(city.id));
    if (sqlite3_step(st.st) != SQLITE_DONE) fail(db_, "save city");
    save_city_people(city);
}

bool SqliteCharacterStore::remove_city(PersistentId id) {
    {
        Statement people{prepare(db_, "DELETE FROM city_people WHERE city = ?")};
        sqlite3_bind_int64(people.st, 1, sqlite3_int64(id));
        if (sqlite3_step(people.st) != SQLITE_DONE) fail(db_, "remove city people");
    }
    Statement st{prepare(db_, "DELETE FROM cities WHERE id = ?")};
    sqlite3_bind_int64(st.st, 1, sqlite3_int64(id));
    if (sqlite3_step(st.st) != SQLITE_DONE) fail(db_, "remove city");
    return sqlite3_changes(db_) > 0;
}

bool SqliteCharacterStore::remove_structure(PersistentId id) {
    {
        Statement lists{prepare(db_, "DELETE FROM structure_permissions WHERE structure = ?")};
        sqlite3_bind_int64(lists.st, 1, sqlite3_int64(id));
        if (sqlite3_step(lists.st) != SQLITE_DONE) fail(db_, "remove structure permissions");
    }
    {
        Statement inst{prepare(db_, "DELETE FROM structure_installations WHERE structure = ?")};
        sqlite3_bind_int64(inst.st, 1, sqlite3_int64(id));
        if (sqlite3_step(inst.st) != SQLITE_DONE) fail(db_, "remove structure installation");
    }
    {
        Statement marks{prepare(db_, "DELETE FROM structure_marks WHERE structure = ?")};
        sqlite3_bind_int64(marks.st, 1, sqlite3_int64(id));
        if (sqlite3_step(marks.st) != SQLITE_DONE) fail(db_, "remove structure marks");
    }
    {
        Statement factory{prepare(db_, "DELETE FROM structure_factories WHERE structure = ?")};
        sqlite3_bind_int64(factory.st, 1, sqlite3_int64(id));
        if (sqlite3_step(factory.st) != SQLITE_DONE) fail(db_, "remove structure factory");
    }
    {
        Statement items{prepare(db_, "DELETE FROM structure_items WHERE structure = ?")};
        sqlite3_bind_int64(items.st, 1, sqlite3_int64(id));
        if (sqlite3_step(items.st) != SQLITE_DONE) fail(db_, "remove structure items");
    }
    Statement st{prepare(db_, "DELETE FROM structures WHERE id = ?")};
    sqlite3_bind_int64(st.st, 1, sqlite3_int64(id));
    if (sqlite3_step(st.st) != SQLITE_DONE) fail(db_, "remove structure");
    return sqlite3_changes(db_) > 0;
}

namespace {

constexpr const char* structure_item_columns =
    "id, structure, container, def_id, grade, custom_name, color_json, quantity, mark, cell, x, y, z, yaw, pitch, roll, "
    "owner, price, pool, tier";

// The columns after id, in structure_item_columns' order, bound from index 1.
void bind_structure_item(sqlite3_stmt* st, const StructureItem& i) {
    sqlite3_bind_int64(st, 1, sqlite3_int64(i.structure));
    sqlite3_bind_int64(st, 2, sqlite3_int64(i.container));
    bind_text(st, 3, i.item.def_id);
    sqlite3_bind_int(st, 4, int(i.item.grade));
    bind_text(st, 5, i.item.custom_name);
    bind_text(st, 6, i.item.color_json);
    sqlite3_bind_int(st, 7, i.item.quantity);
    sqlite3_bind_int(st, 8, i.item.mark);
    sqlite3_bind_int(st, 9, i.cell);
    sqlite3_bind_double(st, 10, i.position.x);
    sqlite3_bind_double(st, 11, i.position.y);
    sqlite3_bind_double(st, 12, i.position.z);
    sqlite3_bind_double(st, 13, i.yaw);
    sqlite3_bind_double(st, 14, i.pitch);
    sqlite3_bind_double(st, 15, i.roll);
    sqlite3_bind_int64(st, 16, sqlite3_int64(i.owner));
    sqlite3_bind_int64(st, 17, sqlite3_int64(i.price));
    sqlite3_bind_double(st, 18, i.pool);
    sqlite3_bind_int(st, 19, int(i.tier));
}

} // namespace

std::vector<StructureItem> SqliteCharacterStore::list_structure_items(PersistentId structure) {
    std::vector<StructureItem> out;
    Statement q{prepare(db_, (std::string("SELECT ") + structure_item_columns +
                              " FROM structure_items WHERE structure = ? ORDER BY id ASC")
                                 .c_str())};
    sqlite3_bind_int64(q.st, 1, sqlite3_int64(structure));
    for (;;) {
        const int step = sqlite3_step(q.st);
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(db_, "list structure items");
        StructureItem i;
        i.id = uint64_t(sqlite3_column_int64(q.st, 0));
        i.structure = uint64_t(sqlite3_column_int64(q.st, 1));
        i.container = uint64_t(sqlite3_column_int64(q.st, 2));
        i.item.def_id = text_column(q.st, 3);
        i.item.grade = clamp_grade(sqlite3_column_int(q.st, 4));
        i.item.custom_name = text_column(q.st, 5);
        i.item.color_json = text_column(q.st, 6);
        i.item.quantity = sqlite3_column_int(q.st, 7);
        i.item.mark = sqlite3_column_int(q.st, 8);
        i.cell = sqlite3_column_int(q.st, 9);
        i.position = {sqlite3_column_double(q.st, 10), sqlite3_column_double(q.st, 11), sqlite3_column_double(q.st, 12)};
        i.yaw = sqlite3_column_double(q.st, 13);
        i.pitch = sqlite3_column_double(q.st, 14);
        i.roll = sqlite3_column_double(q.st, 15);
        i.owner = uint64_t(sqlite3_column_int64(q.st, 16));
        i.price = sqlite3_column_int64(q.st, 17);
        i.pool = sqlite3_column_double(q.st, 18);
        i.tier = uint8_t(std::clamp(sqlite3_column_int(q.st, 19), 0, 6));
        out.push_back(std::move(i));
    }
    return out;
}

StructureItem SqliteCharacterStore::add_structure_item(const StructureItem& item) {
    Statement st{prepare(db_, "INSERT INTO structure_items (structure, container, def_id, grade, custom_name, "
                              "color_json, quantity, mark, cell, x, y, z, yaw, pitch, roll, owner, price, pool, tier) "
                              "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)")};
    bind_structure_item(st.st, item);
    if (sqlite3_step(st.st) != SQLITE_DONE) fail(db_, "add structure item");
    StructureItem saved = item;
    saved.id = uint64_t(sqlite3_last_insert_rowid(db_));
    return saved;
}

void SqliteCharacterStore::save_structure_item(const StructureItem& item) {
    Statement st{prepare(db_, "UPDATE structure_items SET structure = ?, container = ?, def_id = ?, grade = ?, "
                              "custom_name = ?, color_json = ?, quantity = ?, mark = ?, cell = ?, x = ?, y = ?, "
                              "z = ?, yaw = ?, pitch = ?, roll = ?, owner = ?, price = ?, pool = ?, tier = ? "
                              "WHERE id = ?")};
    bind_structure_item(st.st, item);
    sqlite3_bind_int64(st.st, 20, sqlite3_int64(item.id));
    if (sqlite3_step(st.st) != SQLITE_DONE) fail(db_, "save structure item");
}

bool SqliteCharacterStore::remove_structure_item(PersistentId id) {
    Statement st{prepare(db_, "DELETE FROM structure_items WHERE id = ?")};
    sqlite3_bind_int64(st.st, 1, sqlite3_int64(id));
    if (sqlite3_step(st.st) != SQLITE_DONE) fail(db_, "remove structure item");
    return sqlite3_changes(db_) > 0;
}

std::vector<ResourceDef> SqliteCharacterStore::list_resource_spawns() {
    std::vector<ResourceDef> out;
    Statement q{prepare(db_, "SELECT id, name, category, profession, class_id, class_name, planet, quality, "
                             "conductivity, toughness, malleability, purity, seed, starts, ends, generator, peaks "
                             "FROM resource_spawns ORDER BY starts ASC, id ASC")};
    for (;;) {
        const int step = sqlite3_step(q.st);
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(db_, "list resource spawns");
        ResourceDef d;
        d.id = text_column(q.st, 0);
        d.name = text_column(q.st, 1);
        d.category = ResourceCategory(std::clamp(sqlite3_column_int(q.st, 2), 0, int(resource_category_count) - 1));
        d.profession = text_column(q.st, 3);
        d.class_id = text_column(q.st, 4);
        d.class_name = text_column(q.st, 5);
        d.planet = text_column(q.st, 6);
        for (size_t i = 0; i < resource_stat_count; ++i) d.stats[i] = sqlite3_column_int(q.st, 7 + int(i));
        d.seed = uint32_t(sqlite3_column_int64(q.st, 12));
        d.starts = sqlite3_column_int64(q.st, 13);
        d.ends = sqlite3_column_int64(q.st, 14);
        d.generator = sqlite3_column_int(q.st, 15) != 0;
        std::istringstream peaks(text_column(q.st, 16));
        for (std::string one; std::getline(peaks, one, ';');) {
            std::istringstream in(one);
            ResourcePeak p;
            if (in >> p.x >> p.z >> p.radius) d.peaks.push_back(p);
        }
        if (!d.peaks.empty()) {
            d.peak_x = d.peaks.front().x;
            d.peak_z = d.peaks.front().z;
            d.radius = d.peaks.front().radius;
        }
        out.push_back(std::move(d));
    }
    return out;
}

void SqliteCharacterStore::add_xp_ledger(std::span<const XpLedgerEntry> rows) {
    if (rows.empty()) return;
    exec("BEGIN");
    try {
        Statement st{prepare(db_, "INSERT INTO xp_ledger (character_id, hour, profession, source, xp) "
                                  "VALUES (?, ?, ?, ?, ?) ON CONFLICT(character_id, hour, profession, source) "
                                  "DO UPDATE SET xp = xp + excluded.xp")};
        for (const XpLedgerEntry& row : rows) {
            Reset reset{st.st};
            sqlite3_bind_int64(st.st, 1, sqlite3_int64(row.character));
            sqlite3_bind_int64(st.st, 2, row.hour);
            bind_text(st.st, 3, row.profession);
            bind_text(st.st, 4, row.source);
            sqlite3_bind_int64(st.st, 5, row.xp);
            if (sqlite3_step(st.st) != SQLITE_DONE) fail(db_, "add xp ledger");
        }
        exec("COMMIT");
    } catch (...) {
        sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

std::vector<XpLedgerEntry> SqliteCharacterStore::list_xp_ledger(PersistentId character) {
    std::vector<XpLedgerEntry> out;
    Statement q{prepare(db_, "SELECT hour, profession, source, xp FROM xp_ledger WHERE character_id = ? "
                             "ORDER BY hour, profession, source")};
    sqlite3_bind_int64(q.st, 1, sqlite3_int64(character));
    for (;;) {
        const int step = sqlite3_step(q.st);
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) fail(db_, "list xp ledger");
        out.push_back({character, sqlite3_column_int64(q.st, 0), text_column(q.st, 1), text_column(q.st, 2),
                       sqlite3_column_int64(q.st, 3)});
    }
    return out;
}

void SqliteCharacterStore::add_resource_spawn(const ResourceDef& d) {
    Statement st{prepare(db_, "INSERT OR IGNORE INTO resource_spawns (id, name, category, profession, class_id, "
                              "class_name, planet, quality, conductivity, toughness, malleability, purity, seed, "
                              "starts, ends, generator, peaks) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)")};
    std::string peaks;
    for (const ResourcePeak& p : d.peaks) {
        if (!peaks.empty()) peaks += ';';
        peaks += std::format("{} {} {}", p.x, p.z, p.radius);
    }
    const auto text = [&](int col, const std::string& v) {
        sqlite3_bind_text(st.st, col, v.c_str(), int(v.size()), SQLITE_TRANSIENT);
    };
    text(1, d.id);
    text(2, d.name);
    sqlite3_bind_int(st.st, 3, int(d.category));
    text(4, d.profession);
    text(5, d.class_id);
    text(6, d.class_name);
    text(7, d.planet);
    for (size_t i = 0; i < resource_stat_count; ++i) sqlite3_bind_int(st.st, 8 + int(i), d.stats[i]);
    sqlite3_bind_int64(st.st, 13, sqlite3_int64(d.seed));
    sqlite3_bind_int64(st.st, 14, sqlite3_int64(d.starts));
    sqlite3_bind_int64(st.st, 15, sqlite3_int64(d.ends));
    sqlite3_bind_int(st.st, 16, d.generator ? 1 : 0);
    text(17, peaks);
    if (sqlite3_step(st.st) != SQLITE_DONE) fail(db_, "add resource spawn");
}

void SqliteCharacterStore::stack_materials_by_class() {
    std::unordered_map<std::string, std::string> class_of;
    {
        Statement q{prepare(db_, "SELECT id, class_id FROM resource_spawns WHERE class_id != ''")};
        while (sqlite3_step(q.st) == SQLITE_ROW) class_of.emplace(text_column(q.st, 0), text_column(q.st, 1));
    }
    if (class_of.empty()) return;
    const auto material = [&](const std::string& id) {
        const auto it = class_of.find(id);
        return it == class_of.end() ? id : it->second;
    };
    exec("BEGIN");
    try {
        // Vaults: each owner's stacks of a class's spawns, summed onto the class's.
        exec("INSERT INTO material_vault (owner_id, resource_id, amount) "
             "SELECT v.owner_id, s.class_id, SUM(v.amount) FROM material_vault v "
             "JOIN resource_spawns s ON s.id = v.resource_id WHERE s.class_id != '' "
             "GROUP BY v.owner_id, s.class_id "
             "ON CONFLICT(owner_id, resource_id) DO UPDATE SET amount = amount + excluded.amount");
        exec("DELETE FROM material_vault WHERE resource_id IN (SELECT id FROM resource_spawns WHERE class_id != '')");
        // Hoppers ("resource amount" for each, ';' between): merged in their order.
        std::vector<std::pair<int64_t, std::string>> hoppers;
        {
            Statement q{prepare(db_, "SELECT structure, hopper FROM structure_installations WHERE hopper != ''")};
            while (sqlite3_step(q.st) == SQLITE_ROW) {
                const std::string was = text_column(q.st, 1);
                std::vector<HopperStack> stacks;
                std::istringstream in(was);
                for (std::string entry; std::getline(in, entry, ';');) {
                    std::istringstream fields(entry);
                    HopperStack h;
                    if (!(fields >> h.resource >> h.amount) || h.amount <= 0) continue;
                    h.resource = material(h.resource);
                    auto same = std::find_if(stacks.begin(), stacks.end(),
                                             [&](const HopperStack& k) { return k.resource == h.resource; });
                    if (same != stacks.end()) same->amount += h.amount;
                    else stacks.push_back(std::move(h));
                }
                std::string now;
                for (const HopperStack& h : stacks) {
                    if (!now.empty()) now += ';';
                    now += std::format("{} {}", h.resource, h.amount);
                }
                if (now != was) hoppers.emplace_back(sqlite3_column_int64(q.st, 0), std::move(now));
            }
        }
        for (const auto& [structure, hopper] : hoppers) {
            Statement u{prepare(db_, "UPDATE structure_installations SET hopper = ? WHERE structure = ?")};
            bind_text(u.st, 1, hopper);
            sqlite3_bind_int64(u.st, 2, sqlite3_int64(structure));
            if (sqlite3_step(u.st) != SQLITE_DONE) fail(db_, "restack a hopper");
        }
        // Recipe presets' chosen resources.
        std::vector<std::tuple<int64_t, std::string, std::string>> presets;
        {
            Statement q{prepare(db_, "SELECT owner_id, name, resource_ids FROM recipe_presets WHERE resource_ids != ''")};
            while (sqlite3_step(q.st) == SQLITE_ROW) {
                const std::string was = text_column(q.st, 2);
                std::vector<std::string> ids = split_csv(was.c_str());
                for (std::string& id : ids) id = material(id);
                std::string now = join_csv(ids);
                if (now != was) presets.emplace_back(sqlite3_column_int64(q.st, 0), text_column(q.st, 1), std::move(now));
            }
        }
        for (const auto& [owner, name, ids] : presets) {
            Statement u{prepare(db_, "UPDATE recipe_presets SET resource_ids = ? WHERE owner_id = ? AND name = ?")};
            bind_text(u.st, 1, ids);
            sqlite3_bind_int64(u.st, 2, sqlite3_int64(owner));
            bind_text(u.st, 3, name);
            if (sqlite3_step(u.st) != SQLITE_DONE) fail(db_, "restack a recipe preset");
        }
        exec("COMMIT");
    } catch (...) {
        sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

} // namespace swbfo::core
