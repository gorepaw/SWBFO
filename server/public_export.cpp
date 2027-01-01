#include "public_export.h"

#include <sqlite3.h>

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

#include "public_status.h"
#include "swbfo/core/awards.h"
#include "swbfo/core/gamble_record.h"
#include "swbfo/core/items.h"
#include "swbfo/core/pvp.h"

namespace swbfo::pub {

namespace {

constexpr int64_t week_seconds = 7 * 24 * 3600;

struct Statement {
    sqlite3_stmt* s = nullptr;
    Statement(sqlite3* db, const char* sql) {
        if (sqlite3_prepare_v2(db, sql, -1, &s, nullptr) != SQLITE_OK) {
            throw std::runtime_error(std::string("sqlite: ") + sqlite3_errmsg(db) + " in: " + sql);
        }
    }
    ~Statement() { sqlite3_finalize(s); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;
    bool step() { return sqlite3_step(s) == SQLITE_ROW; }
    int64_t integer(int column) const { return sqlite3_column_int64(s, column); }
    std::string text(int column) const {
        const auto* p = reinterpret_cast<const char*>(sqlite3_column_text(s, column));
        return p ? std::string(p, size_t(sqlite3_column_bytes(s, column))) : std::string();
    }
};

struct Database {
    sqlite3* db = nullptr;
    explicit Database(const std::filesystem::path& path) {
        // Read-only, and willing to wait a moment for the server's checkpoints.
        if (sqlite3_open_v2(path.string().c_str(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
            const std::string why = db ? sqlite3_errmsg(db) : "out of memory";
            sqlite3_close(db);
            throw std::runtime_error("sqlite: cannot open " + path.string() + " read-only: " + why);
        }
        sqlite3_busy_timeout(db, 5000);
    }
    ~Database() { sqlite3_close(db); }
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;
    void exec(const char* sql) {
        char* error = nullptr;
        if (sqlite3_exec(db, sql, nullptr, nullptr, &error) != SQLITE_OK) {
            const std::string why = error ? error : "?";
            sqlite3_free(error);
            throw std::runtime_error("sqlite: " + why + " in: " + sql);
        }
    }
    bool has_table(const char* name) {
        Statement q(db, "SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = ?");
        sqlite3_bind_text(q.s, 1, name, -1, SQLITE_STATIC);
        return q.step();
    }
};

struct Person {
    int64_t id = 0;
    std::string name;
    std::string species;
    int64_t faction_points = 0;
    // Their professions' experience added up. (Not characters.experience, a
    // count from before professions that misses most of what's earned.)
    int64_t experience = 0;
    bool gm = false;
    int64_t account = 0;  // 0: none
    std::string flag;
    std::string career;
    int64_t last_login = 0;
    std::map<std::string, int64_t> reputation;
    std::map<std::string, int64_t> xp;  // by profession id
    int64_t quests = 0;
    std::string faction;
    int level = 1;
    std::string level_profession;  // display name
    core::Career stats;
    struct Level {
        std::string id, name;
        int level = 1;
        int64_t xp = 0;
    };
    std::vector<Level> levels;
    std::vector<std::pair<std::string, std::string>> mayor_of;  // city, planet
    // Their lifetime records at the slot machines and the roulette wheels.
    core::GambleRecord slots, roulette;
    int64_t brickbreaker = 0;  // their best score at the arcade cabinets (core/src/server_arcade.cpp)
    // Their best house by Quality Score's total, and by its average (tenths;
    // quality_average_pieces or more in it), and those houses' planets.
    int64_t house_total = 0, house_average = 0;
    std::string house_total_planet, house_average_planet;
};

std::string lowercase(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

int64_t stat(const core::Career& career, const char* key) {
    const auto it = career.find(key);
    return it == career.end() ? 0 : it->second;
}

struct Board {
    std::string id, title, unit;
    // value, then the person; detail is optional.
    std::vector<std::pair<int64_t, const Person*>> rows;
    std::map<const Person*, std::string> detail;
    // Lowest first, and only scores below zero (a gambling game's lowest net).
    bool lowest = false;
    // Its values are in tenths: 612 is written 61.2.
    bool tenths = false;
};

void sort_board(Board& board) {
    std::erase_if(board.rows, [&](const auto& row) { return board.lowest ? row.first >= 0 : row.first <= 0; });
    std::sort(board.rows.begin(), board.rows.end(), [&](const auto& a, const auto& b) {
        if (a.first != b.first) return board.lowest ? a.first < b.first : a.first > b.first;
        return lowercase(a.second->name) < lowercase(b.second->name);
    });
    if (board.rows.size() > leaderboard_size) board.rows.resize(leaderboard_size);
}

// The status file's text if it's a fresh JSON object, else nullopt (the server isn't running).
std::optional<std::string> fresh_status(const std::filesystem::path& path, int64_t now) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::nullopt;
    std::ostringstream text;
    text << file.rdbuf();
    std::string body = text.str();
    while (!body.empty() && std::isspace(static_cast<unsigned char>(body.back()))) body.pop_back();
    if (body.size() < 2 || body.front() != '{' || body.back() != '}' || body.size() > 64 * 1024) return std::nullopt;
    const size_t at = body.find("\"time\":");
    if (at == std::string::npos) return std::nullopt;
    const int64_t time = std::atoll(body.c_str() + at + 7);
    if (time <= 0 || now - time > status_stale_seconds) return std::nullopt;
    return body;
}

std::string faction_counts_json(const std::map<std::string, int64_t>& counts) {
    std::string out = "{";
    bool first = true;
    for (const std::string& key : faction_keys()) {
        const auto it = counts.find(key);
        out += std::format("{}{}:{}", first ? "" : ",", json_string(key), it == counts.end() ? 0 : it->second);
        first = false;
    }
    return out + "}";
}

std::string profile_json(const Person& p, bool active) {
    std::string out = std::format("{{\"name\":{},\"species\":{},\"faction\":{},\"level\":{},\"experience\":{},"
                                  "\"faction_points\":{},\"active\":{}",
                                  json_string(p.name), json_string(p.species), json_string(p.faction), p.level,
                                  p.experience, p.faction_points, active ? "true" : "false");
    out += ",\"professions\":[";
    bool first = true;
    for (const Person::Level& l : p.levels) {
        out += std::format("{}{{\"id\":{},\"name\":{},\"level\":{}}}", first ? "" : ",", json_string(l.id),
                           json_string(l.name), l.level);
        first = false;
    }
    out += "]";
    if (stat(p.stats, "matches") > 0) {
        out += std::format(",\"battles\":{{\"played\":{},\"wins\":{},\"kills\":{},\"deaths\":{},\"captures\":{},"
                           "\"medals\":{},\"best_streak\":{}}}",
                           stat(p.stats, "matches"), stat(p.stats, "wins"), stat(p.stats, "kills"),
                           stat(p.stats, "deaths"), stat(p.stats, "captures"), stat(p.stats, "medals"),
                           stat(p.stats, "best_streak"));
    }
    out += std::format(",\"quests\":{}", p.quests);
    if (!p.mayor_of.empty()) {
        out += ",\"mayor_of\":[";
        first = true;
        for (const auto& [city, planet] : p.mayor_of) {
            out += std::format("{}{{\"city\":{},\"planet\":{}}}", first ? "" : ",", json_string(city), json_string(planet));
            first = false;
        }
        out += "]";
    }
    return out + "}";
}

}  // namespace

std::string export_public(const ExportOptions& options) {
    if (options.professions == nullptr) throw std::runtime_error("export_public: no professions");
    const core::ProfessionBook& book = *options.professions;
    Database database(options.database);
    sqlite3* db = database.db;
    database.exec("PRAGMA query_only = 1");
    database.exec("BEGIN");  // one snapshot for everything below

    std::vector<Person> people;
    std::unordered_map<int64_t, size_t> by_id;
    {
        Statement q(db, "SELECT id, name, species, faction_points FROM characters ORDER BY id");
        while (q.step()) {
            Person p;
            p.id = q.integer(0);
            p.name = q.text(1);
            p.species = q.text(2);
            p.faction_points = std::max<int64_t>(0, q.integer(3));
            by_id[p.id] = people.size();
            people.push_back(std::move(p));
        }
    }
    const auto person = [&](int64_t id) -> Person* {
        const auto it = by_id.find(id);
        return it == by_id.end() ? nullptr : &people[it->second];
    };
    if (database.has_table("character_extras")) {
        Statement q(db, "SELECT owner_id, key, value FROM character_extras WHERE key IN ('gm', 'account', 'pvp_flag', 'career', "
                        "'last_login', 'slots_lifetime', 'roulette_lifetime', 'arcade_brickbreaker')");
        while (q.step()) {
            Person* p = person(q.integer(0));
            if (p == nullptr) continue;
            const std::string key = q.text(1), value = q.text(2);
            if (key == "gm") p->gm = value == "1";
            else if (key == "account") p->account = std::atoll(value.c_str());
            else if (key == "pvp_flag") p->flag = value;
            else if (key == "career") p->career = value;
            else if (key == "last_login") p->last_login = std::atoll(value.c_str());
            else if (key == "slots_lifetime") p->slots = core::parse_gamble_record(value);
            else if (key == "roulette_lifetime") p->roulette = core::parse_gamble_record(value);
            else if (key == "arcade_brickbreaker") p->brickbreaker = std::atoll(value.c_str());  // "<best> <plays>"
        }
    }
    if (database.has_table("faction_reputation")) {
        Statement q(db, "SELECT owner_id, faction_id, reputation FROM faction_reputation");
        while (q.step()) {
            Person* p = person(q.integer(0));
            if (p == nullptr) continue;
            const std::string faction = q.text(1);
            if (std::find(core::playable_factions.begin(), core::playable_factions.end(), faction) !=
                core::playable_factions.end()) {
                p->reputation[faction] = q.integer(2);
            }
        }
    }
    if (database.has_table("professions")) {
        Statement q(db, "SELECT owner_id, profession_id, xp FROM professions WHERE xp > 0");
        while (q.step()) {
            Person* p = person(q.integer(0));
            if (p != nullptr) p->xp[q.text(1)] = q.integer(2);
        }
    }
    if (database.has_table("quests")) {
        Statement q(db, "SELECT owner_id, COUNT(*) FROM quests WHERE done = 1 GROUP BY owner_id");
        while (q.step()) {
            if (Person* p = person(q.integer(0))) p->quests = q.integer(1);
        }
    }
    if (database.has_table("cities")) {
        Statement q(db, "SELECT mayor, name, planet FROM cities ORDER BY id");
        while (q.step()) {
            if (Person* p = person(q.integer(0))) p->mayor_of.emplace_back(q.text(1), q.text(2));
        }
    }
    // Houses' Quality Scores: what's placed in each standing house or guild hall.
    if (options.catalog != nullptr && options.structures != nullptr && database.has_table("structure_items") &&
        database.has_table("structures")) {
        struct House {
            int64_t owner = 0;
            std::string planet;
            core::QualityScore score;
        };
        std::map<int64_t, House> houses;
        Statement q(db, "SELECT s.id, s.owner, s.planet, s.type, i.def_id, i.grade, i.color_json FROM structure_items i "
                        "JOIN structures s ON s.id = i.structure WHERE i.container = 0 AND s.owner > 0 AND s.state = ?");
        sqlite3_bind_int(q.s, 1, int(core::StructureState::standing));
        while (q.step()) {
            const core::StructureType* type = options.structures->find(q.text(3));
            if (type == nullptr ||
                (type->kind != core::StructureKind::house && type->kind != core::StructureKind::guildhall)) {
                continue;
            }
            const core::ItemDef* def = options.catalog->find(q.text(4));
            if (def == nullptr) continue;
            House& house = houses[q.integer(0)];
            house.owner = q.integer(1);
            house.planet = q.text(2);
            house.score.add(core::item_quality(*def, core::clamp_grade(int(q.integer(5))), q.text(6)));
        }
        for (auto& [id, house] : houses) {
            Person* p = person(house.owner);
            if (p == nullptr) continue;
            if (!house.planet.empty()) house.planet[0] = char(std::toupper(static_cast<unsigned char>(house.planet[0])));
            if (house.planet == "Yavin4") house.planet = "Yavin 4";
            if (house.score.total > p->house_total) {
                p->house_total = house.score.total;
                p->house_total_planet = house.planet;
            }
            if (house.score.pieces >= core::quality_average_pieces && house.score.average_tenths() > p->house_average) {
                p->house_average = house.score.average_tenths();
                p->house_average_planet = house.planet;
            }
        }
    }
    database.exec("COMMIT");

    // Everyone's side, levels and career.
    std::vector<Person*> listed;
    std::set<std::string> taken;  // lowercase names: the first (oldest) character keeps a name
    for (Person& p : people) {
        if (p.gm || p.name.empty() || p.account <= 0 || options.hidden_accounts.contains(p.account)) continue;
        if (!taken.insert(lowercase(p.name)).second) continue;
        p.faction = allegiance_of(core::decode_pvp_flag(p.flag), p.reputation, options.now);
        p.stats = core::decode_career(p.career);
        for (const auto& [id, xp] : p.xp) {
            const core::ProfessionDef* def = book.find(id);
            if (def == nullptr || !def->available) continue;
            p.levels.push_back({id, def->name, book.level_for(xp), xp});
            p.experience += xp;
        }
        std::sort(p.levels.begin(), p.levels.end(), [](const auto& a, const auto& b) {
            if (a.level != b.level) return a.level > b.level;
            if (a.xp != b.xp) return a.xp > b.xp;
            return a.id < b.id;
        });
        if (!p.levels.empty()) {
            p.level = p.levels.front().level;
            p.level_profession = p.levels.front().name;
        }
        listed.push_back(&p);
    }

    // Faction balance.
    std::map<std::string, int64_t> everyone, recent;
    for (const std::string& key : faction_keys()) everyone[key] = recent[key] = 0;
    for (const Person* p : listed) {
        ++everyone[p->faction];
        if (p->last_login > 0 && options.now - p->last_login <= week_seconds) ++recent[p->faction];
    }

    // Leaderboards: only what the store really records.
    std::vector<Board> boards;
    const auto make = [&](const char* id, const char* title, const char* unit, auto value, bool lowest = false) {
        Board board{id, title, unit, {}, {}, lowest};
        for (const Person* p : listed) board.rows.emplace_back(value(*p), p);
        sort_board(board);
        boards.push_back(std::move(board));
    };
    make("level", "Highest profession level", "level", [](const Person& p) -> int64_t {
        // (Level 1 is where everyone starts: only someone who's trained is ranked.)
        return p.levels.empty() ? 0 : p.level;
    });
    // The level board says which profession each level is in.
    for (Person* p : listed) {
        if (!p->levels.empty()) boards.front().detail[p] = p->level_profession;
    }
    make("experience", "Experience", "experience", [](const Person& p) { return p.experience; });
    make("faction_points", "Faction Points", "points", [](const Person& p) { return p.faction_points; });
    make("kills", "Battle kills", "kills", [](const Person& p) { return stat(p.stats, "kills"); });
    make("wins", "Battles won", "wins", [](const Person& p) { return stat(p.stats, "wins"); });
    make("captures", "Posts captured", "captures", [](const Person& p) { return stat(p.stats, "captures"); });
    make("medals", "Medals earned", "medals", [](const Person& p) { return stat(p.stats, "medals"); });
    make("streak", "Best kill streak", "kills", [](const Person& p) { return stat(p.stats, "best_streak"); });
    make("quests", "Quests completed", "quests", [](const Person& p) { return p.quests; });
    // Houses' Quality Scores (docs/HOUSING.md, Quality), each person's best house.
    make("house_total", "House quality, total", "quality", [](const Person& p) { return p.house_total; });
    for (const Person* p : listed) {
        if (p->house_total > 0) boards.back().detail[p] = p->house_total_planet;
    }
    make("house_average", "House quality, average", "quality", [](const Person& p) { return p.house_average; });
    boards.back().tenths = true;
    for (const Person* p : listed) {
        if (p->house_average > 0) boards.back().detail[p] = p->house_average_planet;
    }
    // The gambling games' lifetime records (bug report 236, gamble_record.h): plays, what they
    // paid back, and the highest and lowest the running net has been (the lowest board ranks
    // the deepest first). Records from before then start their high and low at the net then.
    make("slots_pulls", "Slot machine pulls", "pulls", [](const Person& p) { return p.slots.plays; });
    make("slots_won", "Slot machine winnings", "Cr", [](const Person& p) { return p.slots.paid; });
    make("slots_net_high", "Slot machine highest net", "Cr", [](const Person& p) { return p.slots.net_high; });
    make("slots_net_low", "Slot machine lowest net", "Cr", [](const Person& p) { return p.slots.net_low; }, true);
    make("roulette_spins", "Roulette spins", "spins", [](const Person& p) { return p.roulette.plays; });
    make("roulette_won", "Roulette winnings", "Cr", [](const Person& p) { return p.roulette.paid; });
    make("roulette_net_high", "Roulette highest net", "Cr", [](const Person& p) { return p.roulette.net_high; });
    make("roulette_net_low", "Roulette lowest net", "Cr", [](const Person& p) { return p.roulette.net_low; }, true);
    make("arcade_brickbreaker", "Brickbreaker high score", "points", [](const Person& p) { return p.brickbreaker; });
    std::string boards_json = "[";
    for (size_t b = 0; b < boards.size(); ++b) {
        const Board& board = boards[b];
        boards_json += std::format("{}{{\"id\":{},\"title\":{},\"unit\":{},\"entries\":[", b ? "," : "", json_string(board.id),
                                   json_string(board.title), json_string(board.unit));
        bool first = true;
        for (const auto& [value, p] : board.rows) {
            boards_json += std::format("{}{{\"name\":{},\"faction\":{},\"value\":{}", first ? "" : ",", json_string(p->name),
                                       json_string(p->faction),
                                       board.tenths ? std::format("{}.{}", value / 10, value % 10) : std::to_string(value));
            if (const auto it = board.detail.find(p); it != board.detail.end()) {
                boards_json += std::format(",\"detail\":{}", json_string(it->second));
            }
            boards_json += "}";
            first = false;
        }
        boards_json += "]}";
    }
    boards_json += "]";

    // Profiles, best first, as many as fit in a document: everyone on a board, then those who
    // played this week, then the highest levels.
    std::set<const Person*> ranked;
    for (const Board& board : boards) {
        for (const auto& row : board.rows) ranked.insert(row.second);
    }
    std::sort(listed.begin(), listed.end(), [&](const Person* a, const Person* b) {
        const bool ra = ranked.contains(a), rb = ranked.contains(b);
        if (ra != rb) return ra;
        const bool aa = a->last_login > 0 && options.now - a->last_login <= week_seconds;
        const bool ab = b->last_login > 0 && options.now - b->last_login <= week_seconds;
        if (aa != ab) return aa;
        if (a->level != b->level) return a->level > b->level;
        return a->id < b->id;
    });
    std::string profiles = "[";
    size_t bytes = 0, kept = 0;
    for (const Person* p : listed) {
        const bool active = p->last_login > 0 && options.now - p->last_login <= week_seconds;
        const std::string profile = profile_json(*p, active);
        if (bytes + profile.size() + 1 > max_profile_bytes) break;
        profiles += (kept ? "," : "") + profile;
        bytes += profile.size() + 1;
        ++kept;
    }
    profiles += "]";

    std::string status = "{\"online\":false}";
    if (options.status_file) {
        if (const auto fresh = fresh_status(*options.status_file, options.now)) {
            status = "{\"online\":true," + fresh->substr(1);
        }
    }
    return std::format("{{\"generated\":{},\"status\":{},\"factions\":{{\"characters\":{},\"active_7d\":{}}},"
                       "\"leaderboards\":{},\"characters\":{},\"profiles_dropped\":{}}}\n",
                       options.now, status, faction_counts_json(everyone), faction_counts_json(recent), boards_json,
                       profiles, listed.size() - kept);
}

}  // namespace swbfo::pub
