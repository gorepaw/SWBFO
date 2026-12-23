// The balance simulator's open world (docs/XP_BALANCE.md, Part 9 step 10):
// how fast a soldier of each weapon archetype kills the planets' creatures
// and outlaws at each level, and what each kill costs them in damage taken.
// The time model assumes kills per hour are the same for every archetype;
// this measures it.
//
//   swbfo_balance hunt --out <file> [--spawns hubs/naboo_spawns.ini]... [--catalog items/swg_catalog.ini]
//                 [--bf2-items imported_assets/items] [--levels 10,30,50,70,90] [--archetypes <id>,...]
//                 [--foes creature,bandit] [--minutes <n>] [--pack <n>] [--gap <s>] [--threads <n>]
//                 [--seed <n>] [--label <text>] [--companions none,tactical,<id>,...]
//   swbfo_balance hunt-report <file> [--run <id>]...
//
// Run from the game folder. Each hunt is one bot, on flat open ground, on a
// server of its own over in-memory links, on a simulated clock. It's a stock
// roster soldier (the first of those wearing the most) holding only the
// archetype's weapon (the roster's most-used of it, else the catalog's first;
// a sidearm in the primary's place), its gear at the level's Mk (level / 10)
// and its weapon and armor professions at the level. Foes come at it as a quest's ambush does (15 to 22 m off, already
// after it), --pack at a time (default 1), the planets' kinds (every
// hubs/*_spawns.ini, or --spawns') of the hunt's sort within 3 levels of it
// (else the nearest level), bosses left out, one kind after another. When a
// pack is down, the next comes --gap seconds later (default 10: finding the
// next one); a pack still standing after 90 s, or when the bot falls, is
// taken away and counted unfinished. --minutes of play each (default 30).
//
// What's kept (hunt_results, in a database of its own, never the game
// server's): the kills, the seconds spent fighting (a pack's coming to its
// last fall), the health and shield lost (each drop, regeneration not
// netted), the bot's deaths, and the kills' experience as the open world
// pays it (WorldPopulation::xp_for).
//
// The bot fights as Battlefront II's bots do, which flatters some weapons and
// not others: a flamer doesn't close in to its reach, a launcher runs out of
// rockets (it gets more only when it falls), and nothing heals between packs
// but the gap. Read the figures for each archetype against its own kind
// rather than as players' rates.
//
// `hunt-report` prints, for each sort of foe, kills per fighting hour (and
// against the level's mean), damage taken a kill, deaths an hour and the
// kills' experience an hour (the gaps counted), by archetype and level.
//
// --companions (docs/COMPANIONS.md, Phase 6): each hunt again with a
// companion out, for each kind named ("none": without one, "tactical":
// every kind that may go into a battle, "all"). It's fielded from the
// loadout's Companion Slot as a battle's are (balance_companions.h: Mk =
// level / 10, Standard, an even spread of companion perks), with the
// bot's Creature Handler or Droid Operations at the level, so the combat
// level bonus is its handler's; a kind the level can't field yet is left
// out. Kept with the hunt: the kills that were its own, its falls, the
// seconds it was out, and the damage it and its owner dealt (the owner's
// is kept without one too): the companion's is meant to be 20 to 30% of
// what its owner deals without one (docs/COMPANIONS.md, 5).

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <format>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <sqlite3.h>

#include "swbfo/core/bot.h"
#include "swbfo/core/bot_roster.h"
#include "swbfo/core/build_info.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/server.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/wildlife.h"
#include "swbfo/core/world.h"

#include "balance_companions.h"

namespace core = swbfo::core;

namespace {

// A pack still standing after this long is taken away (it's lost the bot, or
// can't reach it).
constexpr double pack_most_seconds = 90;
// Foes within this many levels of a hunt's are its kinds.
constexpr int foe_level_reach = 3;

std::vector<std::string> split_list(const std::string& text) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t comma = text.find(',', start);
        const std::string part = text.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
        if (!part.empty()) out.push_back(part);
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return out;
}

int hunt_usage() {
    std::cerr << "usage: swbfo_balance hunt --out <file> [--spawns hubs/naboo_spawns.ini]... [--catalog items/swg_catalog.ini]\n"
                 "                     [--bf2-items imported_assets/items] [--levels 10,30,50,70,90] [--archetypes <id>,...]\n"
                 "                     [--foes creature,bandit] [--minutes <n>] [--pack <n>] [--gap <s>] [--threads <n>]\n"
                 "                     [--seed <n>] [--label <text>] [--companions none,tactical,<id>,...]\n"
                 "       swbfo_balance hunt-report <file> [--run <id>]...\n";
    return 2;
}

// --- Its database ----------------------------------------------------------

class HuntDb {
public:
    explicit HuntDb(const std::string& path) {
        if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) {
            const std::string why = db_ ? sqlite3_errmsg(db_) : "out of memory";
            sqlite3_close(db_);
            throw std::runtime_error(std::format("can't open {}: {}", path, why));
        }
        sqlite3_busy_timeout(db_, 5000);
        // Never the game server's database (as the battles' runs).
        bool server_db = false;
        sqlite3_stmt* st = prepare("SELECT name FROM sqlite_master WHERE type = 'table' AND name IN "
                                   "('match_telemetry', 'characters', 'loadouts', 'items')");
        server_db = sqlite3_step(st) == SQLITE_ROW;
        sqlite3_finalize(st);
        if (server_db) {
            sqlite3_close(db_);
            throw std::runtime_error(
                std::format("{} is a game server's database: balance data goes in a file of its own", path));
        }
        exec("PRAGMA journal_mode = WAL");
        exec("PRAGMA foreign_keys = ON");
        exec("CREATE TABLE IF NOT EXISTS hunt_runs ("
             " id INTEGER PRIMARY KEY, started_at INTEGER NOT NULL, version TEXT NOT NULL, label TEXT NOT NULL,"
             " seed INTEGER NOT NULL, settings TEXT NOT NULL)");
        exec("CREATE TABLE IF NOT EXISTS hunt_results ("
             " run_id INTEGER NOT NULL REFERENCES hunt_runs(id) ON DELETE CASCADE,"
             " archetype TEXT NOT NULL, weapon TEXT NOT NULL, level INTEGER NOT NULL, foes TEXT NOT NULL,"
             " foe_kinds TEXT NOT NULL, foe_levels TEXT NOT NULL, sim_seconds REAL NOT NULL, fight_seconds REAL NOT NULL,"
             " packs INTEGER NOT NULL, unfinished INTEGER NOT NULL, kills INTEGER NOT NULL,"
             " deaths INTEGER NOT NULL, health_lost REAL NOT NULL, shield_lost REAL NOT NULL,"
             " kill_xp INTEGER NOT NULL, error TEXT NOT NULL)");
        exec("CREATE INDEX IF NOT EXISTS hunt_results_run ON hunt_results(run_id)");
        // A companion out (--companions), in files made before it.
        add_column("hunt_results", "companion", "TEXT NOT NULL DEFAULT ''");
        add_column("hunt_results", "companion_kills", "INTEGER NOT NULL DEFAULT 0");
        add_column("hunt_results", "companion_deaths", "INTEGER NOT NULL DEFAULT 0");
        add_column("hunt_results", "companion_seconds", "REAL NOT NULL DEFAULT 0");
        add_column("hunt_results", "owner_damage", "REAL NOT NULL DEFAULT 0");
        add_column("hunt_results", "companion_damage", "REAL NOT NULL DEFAULT 0");
    }
    void add_column(const std::string& table, const std::string& column, const std::string& type) {
        sqlite3_stmt* st = prepare(std::format("PRAGMA table_info({})", table).c_str());
        bool has = false;
        while (sqlite3_step(st) == SQLITE_ROW) {
            const auto* name = reinterpret_cast<const char*>(sqlite3_column_text(st, 1));
            has = has || (name != nullptr && column == name);
        }
        sqlite3_finalize(st);
        if (!has) exec(std::format("ALTER TABLE {} ADD COLUMN {} {}", table, column, type).c_str());
    }
    ~HuntDb() { sqlite3_close(db_); }
    HuntDb(const HuntDb&) = delete;
    HuntDb& operator=(const HuntDb&) = delete;

    void exec(const char* sql) {
        char* error = nullptr;
        if (sqlite3_exec(db_, sql, nullptr, nullptr, &error) != SQLITE_OK) {
            const std::string why = error ? error : "?";
            sqlite3_free(error);
            throw std::runtime_error(std::format("sqlite: {}: {}", why, sql));
        }
    }
    sqlite3_stmt* prepare(const char* sql) {
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) != SQLITE_OK) {
            throw std::runtime_error(std::format("sqlite: {}: {}", sqlite3_errmsg(db_), sql));
        }
        return st;
    }
    int64_t last_id() const { return sqlite3_last_insert_rowid(db_); }

private:
    sqlite3* db_ = nullptr;
};

struct Statement {
    sqlite3_stmt* st;
    ~Statement() { sqlite3_finalize(st); }
};

void bind_value(sqlite3_stmt* st, int i, const std::string& v) { sqlite3_bind_text(st, i, v.c_str(), int(v.size()), SQLITE_TRANSIENT); }
void bind_value(sqlite3_stmt* st, int i, int64_t v) { sqlite3_bind_int64(st, i, v); }
void bind_value(sqlite3_stmt* st, int i, double v) { sqlite3_bind_double(st, i, v); }
std::string text_at(sqlite3_stmt* st, int i) {
    const auto* t = reinterpret_cast<const char*>(sqlite3_column_text(st, i));
    return t ? std::string(t) : std::string();
}

// --- A hunt ------------------------------------------------------------------

struct Hunt {
    std::string archetype;  // its id (weapon_archetype_info)
    std::string weapon;     // the item it holds
    int level = 1;
    std::string foes;       // creature | bandit
    std::vector<std::string> kinds;  // the foes' type ids
    std::string foe_levels;          // theirs, "7-13"
    uint64_t seed = 0;
    std::string companion;           // the kind it fields (--companions; "": none)
};

struct HuntResult {
    double sim_seconds = 0, fight_seconds = 0, health_lost = 0, shield_lost = 0;
    int64_t packs = 0, unfinished = 0, kills = 0, deaths = 0, kill_xp = 0;
    // Its companion's: the kills (of `kills`) that were its own, its falls,
    // and the seconds it was out.
    int64_t companion_kills = 0, companion_deaths = 0;
    double companion_seconds = 0;
    double owner_damage = 0, companion_damage = 0;  // dealt to NPCs (a companion's: its own)
    std::string error;
};

struct HuntShared {
    const core::ItemCatalog* catalog = nullptr;
    const core::ProfessionBook* professions = nullptr;
    const core::SpecialistBook* specialists = nullptr;
    const core::WorldSpawns* spawns = nullptr;  // every kind any hunt fights
    core::BotProfileEntry soldier;              // the base kit: its armor and shield
    double seconds = 30 * 60;
    int pack = 1;
    double gap = 10;
};

HuntResult play_hunt(const HuntShared& shared, const Hunt& hunt) {
    HuntResult out;
    try {
        constexpr int cells = 401;
        constexpr double spacing = 2.0;
        const core::Heightfield ground{cells, spacing, -400, -400, std::vector<float>(size_t(cells) * cells, 0.0f)};
        const core::World world{ground};
        std::mt19937_64 random(hunt.seed);

        // Its kit: the soldier's armor and shield, this weapon alone, at the level's Mk.
        core::BotProfileEntry entry = shared.soldier;
        entry.name = "Hunter";
        entry.mark = core::clamp_mark(hunt.level / 10);
        entry.every_match = false;
        entry.plans.resize(1);
        entry.plans[0].weight = core::default_loadout_weight;
        // (A sidearm's built in its own slot, then moved to the primary's: a
        // bot fires its primary, and keeps a sidearm for when that's dry.)
        const core::ItemDef* held = shared.catalog->find(hunt.weapon);
        const bool sidearm = held != nullptr && held->slot == "sidearm";
        entry.plans[0].weapons = {core::BotItem{sidearm ? std::string() : hunt.weapon},
                                  core::BotItem{sidearm ? hunt.weapon : std::string()}, core::BotItem{}};
        core::BotLoadouts kit = core::build_bot_loadouts(entry, shared.catalog);
        if (kit.loadouts.empty()) throw std::runtime_error("no loadout");
        auto& weapons = kit.loadouts[0].weapons;
        if (sidearm) {
            std::swap(weapons[core::primary_slot], weapons[core::sidearm_slot]);
            auto& plain = kit.loadouts[0].plain_weapons;
            std::swap(plain[core::primary_slot], plain[core::sidearm_slot]);
        }
        if (!weapons[core::primary_slot]) throw std::runtime_error("the bot can't hold " + hunt.weapon);
        // Its weapon and armor professions at the level.
        core::PlayerProgress progress;
        if (shared.professions != nullptr) {
            for (const std::string& id : core::routed_professions(*shared.professions, kit.loadouts[0])) {
                progress.professions.push_back({.id = id, .xp = shared.professions->xp_for_level(hunt.level)});
            }
        }
        // Its companion (--companions): in the loadout's Companion Slot, as a
        // battle's is, its handling profession at the level.
        const core::CompanionTemplate* pet = nullptr;
        if (!hunt.companion.empty()) {
            pet = shared.specialists != nullptr ? shared.specialists->companion(hunt.companion) : nullptr;
            if (pet == nullptr || shared.professions == nullptr) throw std::runtime_error("no companion " + hunt.companion);
            kit.loadouts[0].companion = core::format_companion(swbfo::balance::sim_companion(*pet, hunt.level / 10));
            progress.professions.push_back(swbfo::balance::sim_handler(*shared.professions, *pet, hunt.level));
        }

        core::net::LoopbackHub network;
        core::net::LoopbackLink server_link(network, core::net::Endpoint{1, 1});
        const uint64_t ticket = random() | 1;
        core::ServerConfig config;
        config.catalog = shared.catalog;
        config.professions = shared.professions;
        config.specialists = shared.specialists;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        config.client_timeout = 15;
        core::GameServer server(server_link, world, config);
        server.bot_ticket = ticket;
        server.bot_seats = std::make_shared<core::BotSeats>();
        uint32_t bot = 0;
        server.admit = [&](const std::string&, uint64_t t, int) -> std::optional<core::GameServer::Admission> {
            if (t != ticket) return std::nullopt;
            return core::GameServer::Admission{};
        };
        server.on_join = [&](uint32_t entity, const std::string&) {
            bot = entity;
            server.set_player_profile(entity, {entry.species, entry.gender, entry.appearance});
            server.set_player_loadouts(entity, kit.loadouts, kit.worn);
            server.set_player_progress(entity, progress);
        };
        core::WorldPopulation population(server, world, nullptr, *shared.spawns, shared.catalog, {});
        server.npc_kill_xp = [&](uint32_t npc) { return population.xp_for(npc); };

        std::vector<uint32_t> pack;
        server.on_npc_killed = [&](uint32_t npc, uint32_t killer) {
            if (std::find(pack.begin(), pack.end(), npc) == pack.end()) return;
            if (killer == bot && bot != 0) {
                ++out.kills;
                out.kill_xp += population.xp_for(npc);
                if (server.companion_striking()) ++out.companion_kills;
            }
        };
        server.on_npc_damaged = [&](uint32_t, uint32_t attacker, double amount, bool companion) {
            if (attacker != bot || bot == 0) return;
            (companion ? out.companion_damage : out.owner_damage) += amount;
        };
        uint32_t pet_entity = 0;  // its companion's NPC, while it's out
        const auto pack_killed = server.on_npc_killed;
        server.on_npc_killed = [&, pack_killed](uint32_t npc, uint32_t killer) {
            if (npc == pet_entity && pet_entity != 0) {
                ++out.companion_deaths;
                pet_entity = 0;
            }
            pack_killed(npc, killer);
        };

        core::ClientConfig base;
        base.server = core::net::Endpoint{1, 1};
        base.ticket = ticket;
        base.loadout = kit.loadouts[0];
        core::ClientConfig me = base;
        me.name = entry.name;
        const std::vector<core::ClientConfig> configs{me};
        uint16_t next_port = 100;
        core::BotPlayers bots(
            configs, world, base,
            [&] { return std::make_unique<core::net::LoopbackLink>(network, core::net::Endpoint{2, next_port++}); },
            core::BotSkill::preset("hard"));
        bots.set_simulated_clock(true);
        bots.set_seats(server.bot_seats);

        constexpr double step = 1.0 / 120;
        double now = 0, pack_started = 0, next_pack = 5;  // (a few seconds to join and spawn)
        double last_tick = 0, next_summon = 0;
        bool fighting = false, was_alive = false;
        float health = 0, shield = 0;
        size_t next_kind = size_t(random() % std::max<size_t>(1, hunt.kinds.size()));
        uint32_t steered = 0;
        std::vector<uint32_t> spawned;  // the pack as it came (its dead too)
        const auto end_pack = [&](bool finished) {
            out.fight_seconds += now - pack_started;
            if (!finished) ++out.unfinished;
            population.retire_mark(spawned);  // (its bodies too: a hunt makes hundreds)
            spawned.clear();
            pack.clear();
            fighting = false;
            next_pack = now + shared.gap;
        };
        while (now < shared.seconds) {
            server.update(now);
            if (server.tick() != steered) {
                steered = server.tick();
                population.update(now);
                const std::optional<core::net::EntityState> self = bot != 0 ? server.describe(bot) : std::nullopt;
                const bool alive = self && self->life == core::Life::alive;
                // What it lost since the last tick, and its falls.
                if (self && alive && was_alive) {
                    out.health_lost += std::max(0.0f, health - self->health);
                    out.shield_lost += std::max(0.0f, shield - self->shield);
                } else if (self && !alive && was_alive) {
                    out.health_lost += std::max(0.0f, health);
                    ++out.deaths;
                    if (fighting) end_pack(false);
                }
                if (self) {
                    health = self->health;
                    shield = self->shield;
                }
                was_alive = alive;
                // Its companion: out (and for how long), else asked for again
                // (it waits out its recovery after a fall).
                if (pet != nullptr) {
                    const std::optional<core::ActiveCompanion> out_now = bot != 0 ? server.companion_of(bot) : std::nullopt;
                    pet_entity = out_now ? out_now->entity : 0;
                    if (out_now) out.companion_seconds += now - last_tick;
                    if (!out_now && alive && now >= next_summon) {
                        core::net::SpecialistRequest q;
                        q.action = core::net::SpecialistRequest::companion_summon;
                        bots.client_at(0).specialist_request(q);
                        next_summon = now + 3;
                    }
                }
                last_tick = now;
                // The pack: down (the fighting ends where its last fell), or given up on.
                if (fighting) {
                    std::erase_if(pack, [&](uint32_t e) {
                        const auto info = server.npc_info(e);
                        return !info || info->life != core::Life::alive;
                    });
                    if (pack.empty()) {
                        end_pack(true);
                    } else if (now - pack_started > pack_most_seconds) {
                        end_pack(false);
                    }
                }
                if (!fighting && alive && now >= next_pack && !hunt.kinds.empty()) {
                    const std::string& kind = hunt.kinds[next_kind++ % hunt.kinds.size()];
                    pack = population.spawn_ambush(kind, shared.pack, self->state.position, bot);
                    if (!pack.empty()) {
                        spawned = pack;
                        fighting = true;
                        pack_started = now;
                        ++out.packs;
                    }
                }
            }
            bots.update(now);
            now += step;
        }
        if (fighting) end_pack(false);
        bots.disconnect();
        out.sim_seconds = now;
    } catch (const std::exception& error) {
        out.error = error.what();
    }
    return out;
}

// The roster's most-held item of each archetype (its plans' primaries and
// sidearms), else the catalog's first weapon of it by id.
std::map<std::string, std::string> archetype_weapons(const core::ItemCatalog& catalog,
                                                     const std::vector<core::BotProfileEntry>& roster) {
    std::map<std::string, std::map<std::string, int>> held;
    for (const core::BotProfileEntry& bot : roster) {
        for (const core::BotLoadoutPlan& plan : bot.plans) {
            for (size_t slot = 0; slot < 2; ++slot) {
                const core::ItemDef* def = plan.weapons[slot].id.empty() ? nullptr : catalog.find(plan.weapons[slot].id);
                if (def == nullptr || def->kind != core::ItemKind::weapon) continue;
                ++held[core::weapon_archetype_info(def->archetype).id][def->id];
            }
        }
    }
    std::map<std::string, std::string> out;
    for (const auto& [archetype, items] : held) {
        out[archetype] = std::max_element(items.begin(), items.end(), [](const auto& a, const auto& b) {
                             return a.second < b.second || (a.second == b.second && a.first > b.first);
                         })->first;
    }
    std::vector<const core::ItemDef*> weapons;
    for (const core::ItemDef& def : catalog.all()) {
        if (def.kind == core::ItemKind::weapon) weapons.push_back(&def);
    }
    std::sort(weapons.begin(), weapons.end(), [](const core::ItemDef* a, const core::ItemDef* b) { return a->id < b->id; });
    for (const core::ItemDef* def : weapons) out.try_emplace(core::weapon_archetype_info(def->archetype).id, def->id);
    return out;
}

// The kinds a hunt at `level` fights: `foes`' (creature, bandit) within
// foe_level_reach of it, else those nearest it; bosses left out.
struct FoeKinds {
    std::vector<std::string> ids;
    std::string levels;  // "7-13"
};
FoeKinds foe_kinds(const core::WorldSpawns& spawns, const std::string& foes, int level) {
    std::vector<std::pair<int, std::string>> all;
    if (foes == "creature") {
        for (const core::CreatureArchetype& c : spawns.creatures) {
            if (!c.boss) all.push_back({c.level, c.id});
        }
    } else {
        for (const core::BanditArchetype& b : spawns.bandits) {
            if (!b.boss) all.push_back({b.level, b.id});
        }
    }
    FoeKinds out;
    int nearest = std::numeric_limits<int>::max(), low = 100, high = 0;
    for (const auto& [l, id] : all) nearest = std::min(nearest, std::abs(l - level));
    const int reach = std::max(foe_level_reach, nearest);
    for (const auto& [l, id] : all) {
        if (std::abs(l - level) > reach) continue;
        out.ids.push_back(id);
        low = std::min(low, l);
        high = std::max(high, l);
    }
    if (!out.ids.empty()) out.levels = low == high ? std::to_string(low) : std::format("{}-{}", low, high);
    return out;
}

}  // namespace

int hunt_command(int argc, char** argv) {
    std::string out_path, catalog_path = "items/swg_catalog.ini", bf2_items = "imported_assets/items", label;
    std::vector<std::string> spawn_files, archetypes, companions{"none"};
    std::vector<int> levels{10, 30, 50, 70, 90};
    std::vector<std::string> foes{"creature", "bandit"};
    double minutes = 30, gap = 10;
    int pack = 1, threads = std::max(1, int(std::thread::hardware_concurrency()) / 2);
    uint64_t seed = uint64_t(std::time(nullptr));
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        const bool has = i + 1 < argc;
        if (arg == "--out" && has) out_path = argv[++i];
        else if (arg == "--spawns" && has) spawn_files.push_back(argv[++i]);
        else if (arg == "--catalog" && has) catalog_path = argv[++i];
        else if (arg == "--bf2-items" && has) bf2_items = argv[++i];
        else if (arg == "--label" && has) label = argv[++i];
        else if (arg == "--archetypes" && has) archetypes = split_list(argv[++i]);
        else if (arg == "--foes" && has) foes = split_list(argv[++i]);
        else if (arg == "--companions" && has) companions = split_list(argv[++i]);
        else if (arg == "--minutes" && has) minutes = std::atof(argv[++i]);
        else if (arg == "--gap" && has) gap = std::atof(argv[++i]);
        else if (arg == "--pack" && has) pack = std::atoi(argv[++i]);
        else if (arg == "--threads" && has) threads = std::atoi(argv[++i]);
        else if (arg == "--seed" && has) seed = std::strtoull(argv[++i], nullptr, 10);
        else if (arg == "--levels" && has) {
            levels.clear();
            for (const std::string& l : split_list(argv[++i])) levels.push_back(std::atoi(l.c_str()));
        } else {
            return hunt_usage();
        }
    }
    const bool foes_ok = !foes.empty() && std::all_of(foes.begin(), foes.end(), [](const std::string& f) {
        return f == "creature" || f == "bandit";
    });
    const bool levels_ok = !levels.empty() && std::all_of(levels.begin(), levels.end(), [](int l) { return l >= 1 && l <= 100; });
    if (out_path.empty() || !foes_ok || !levels_ok || minutes <= 0 || gap < 0 || pack < 1 || pack > 8 || threads < 1) {
        return hunt_usage();
    }
    try {
        HuntDb db(out_path);
        core::ItemCatalog catalog;
        catalog.load(catalog_path, bf2_items);
        core::ProfessionBook professions;
        core::SpecialistBook specialists;
        HuntShared shared;
        shared.catalog = &catalog;
        if (std::filesystem::exists("professions/professions.ini")) {
            professions.load("professions/professions.ini");
            shared.professions = &professions;
            if (std::filesystem::exists("professions/specialists.ini")) {
                specialists.load("professions/specialists.ini");
                shared.specialists = &specialists;
            }
        } else {
            std::cout << "no professions/professions.ini here (run from the game folder): no levels\n";
        }
        shared.seconds = minutes * 60;
        shared.pack = pack;
        shared.gap = gap;

        // Every planet's kinds, the first of each id kept.
        if (spawn_files.empty()) {
            for (const auto& file : std::filesystem::directory_iterator("hubs")) {
                const std::string name = file.path().filename().string();
                if (name.ends_with("_spawns.ini")) spawn_files.push_back(file.path().string());
            }
            std::sort(spawn_files.begin(), spawn_files.end());
        }
        core::WorldSpawns spawns;
        std::set<std::string> ids;
        for (const std::string& file : spawn_files) {
            const core::WorldSpawns one = core::load_world_spawns(file);
            for (const core::CreatureArchetype& c : one.creatures) {
                if (ids.insert(c.id).second) spawns.creatures.push_back(c);
            }
            for (const core::BanditArchetype& b : one.bandits) {
                if (ids.insert(b.id).second) spawns.bandits.push_back(b);
            }
        }
        shared.spawns = &spawns;
        std::cout << std::format("{} creature and {} outlaw kinds from {} spawn file(s)\n", spawns.creatures.size(),
                                 spawns.bandits.size(), spawn_files.size());

        // The base kit: the roster's soldier wearing the most (the first of them).
        const std::vector<core::BotProfileEntry> roster = core::build_stock_bot_roster();
        const auto worn = [](const core::BotProfileEntry& b) {
            return b.plans.empty() ? -1
                                   : int(std::count_if(b.plans[0].armor.begin(), b.plans[0].armor.end(),
                                                       [](const core::BotItem& i) { return !i.id.empty(); }));
        };
        const auto kitted = std::max_element(roster.begin(), roster.end(), [&](const auto& a, const auto& b) {
            return worn(a) < worn(b);
        });
        if (kitted == roster.end() || worn(*kitted) < 0) throw std::runtime_error("no roster soldier has a loadout");
        shared.soldier = *kitted;
        const std::map<std::string, std::string> weapons = archetype_weapons(catalog, roster);
        if (archetypes.empty()) {
            // A soldier's weapons: not a tactical, a medpack or a jump pack.
            for (const std::string a : {"rifle_auto", "carbine_burst", "sniper", "scatter", "pistol", "scatter_pistol",
                                        "beam", "heavy_launcher", "beam_cannon", "flamer", "melee", "melee_2h",
                                        "lightsaber"}) {
                if (weapons.contains(a)) archetypes.push_back(a);
            }
        }

        std::vector<Hunt> hunts;
        std::mt19937_64 seeds(seed);
        for (const std::string& f : foes) {
            for (const int level : levels) {
                const FoeKinds kinds = foe_kinds(spawns, f, level);
                for (const std::string& a : archetypes) {
                    const auto w = weapons.find(a);
                    if (w == weapons.end()) {
                        std::cerr << "no weapon of archetype " << a << "\n";
                        return hunt_usage();
                    }
                    const uint64_t s = seeds();  // (the same for each companion: the same foes)
                    for (const std::string& c : companions) {
                        if (c == "none") {
                            hunts.push_back({a, w->second, level, f, kinds.ids, kinds.levels, s, ""});
                            continue;
                        }
                        const auto kinds_of = swbfo::balance::sim_companion_kinds(specialists, {c});
                        if (kinds_of.empty()) {
                            std::cerr << "no companion kind " << c << "\n";
                            return hunt_usage();
                        }
                        for (const core::CompanionTemplate* t : kinds_of) {
                            if (t->level > level) continue;  // (not fielded at this level yet)
                            hunts.push_back({a, w->second, level, f, kinds.ids, kinds.levels, s, t->id});
                        }
                    }
                }
            }
        }
        std::string settings = std::format("soldier={} minutes={} pack={} gap={} levels=", shared.soldier.name, minutes,
                                           pack, gap);
        for (size_t i = 0; i < levels.size(); ++i) settings += (i ? "," : "") + std::to_string(levels[i]);
        settings += " companions=";
        for (size_t i = 0; i < companions.size(); ++i) settings += (i ? "," : "") + companions[i];
        {
            Statement st{db.prepare("INSERT INTO hunt_runs (started_at, version, label, seed, settings) VALUES (?, ?, ?, ?, ?)")};
            bind_value(st.st, 1, int64_t(std::time(nullptr)));
            bind_value(st.st, 2, std::string(core::version()));
            bind_value(st.st, 3, label);
            bind_value(st.st, 4, int64_t(seed));
            bind_value(st.st, 5, settings);
            if (sqlite3_step(st.st) != SQLITE_DONE) throw std::runtime_error("can't record the run");
        }
        const int64_t run_id = db.last_id();
        std::cout << std::format("run {}: {} hunt(s) of {} min, {} thread(s); the soldier {}\n", run_id, hunts.size(),
                                 minutes, threads, shared.soldier.name);

        std::atomic<size_t> next = 0;
        std::mutex lock;
        size_t done = 0;
        const auto wall_start = std::chrono::steady_clock::now();
        const auto work = [&] {
            for (size_t i = next++; i < hunts.size(); i = next++) {
                const Hunt& h = hunts[i];
                const HuntResult r = play_hunt(shared, h);
                std::lock_guard guard(lock);
                std::string kinds;
                for (const std::string& k : h.kinds) kinds += (kinds.empty() ? "" : ",") + k;
                Statement st{db.prepare(
                    "INSERT INTO hunt_results (run_id, archetype, weapon, level, foes, foe_kinds, foe_levels,"
                    " sim_seconds, fight_seconds, packs, unfinished, kills, deaths, health_lost, shield_lost, kill_xp,"
                    " error, companion, companion_kills, companion_deaths, companion_seconds, owner_damage,"
                    " companion_damage) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)")};
                bind_value(st.st, 1, run_id);
                bind_value(st.st, 2, h.archetype);
                bind_value(st.st, 3, h.weapon);
                bind_value(st.st, 4, int64_t(h.level));
                bind_value(st.st, 5, h.foes);
                bind_value(st.st, 6, kinds);
                bind_value(st.st, 7, h.foe_levels);
                bind_value(st.st, 8, r.sim_seconds);
                bind_value(st.st, 9, r.fight_seconds);
                bind_value(st.st, 10, r.packs);
                bind_value(st.st, 11, r.unfinished);
                bind_value(st.st, 12, r.kills);
                bind_value(st.st, 13, r.deaths);
                bind_value(st.st, 14, r.health_lost);
                bind_value(st.st, 15, r.shield_lost);
                bind_value(st.st, 16, r.kill_xp);
                bind_value(st.st, 17, r.error);
                bind_value(st.st, 18, h.companion);
                bind_value(st.st, 19, r.companion_kills);
                bind_value(st.st, 20, r.companion_deaths);
                bind_value(st.st, 21, r.companion_seconds);
                bind_value(st.st, 22, r.owner_damage);
                bind_value(st.st, 23, r.companion_damage);
                if (sqlite3_step(st.st) != SQLITE_DONE) std::cerr << "can't record a hunt\n";
                ++done;
                const double hours = r.fight_seconds / 3600;
                const std::string pet = h.companion.empty() ? std::string()
                                        : std::format(" +{} ({} its own, {} falls, out {:.0f}%, its damage {:.0f}% of its owner's)",
                                                      h.companion, r.companion_kills, r.companion_deaths,
                                                      r.sim_seconds > 0 ? 100 * r.companion_seconds / r.sim_seconds : 0.0,
                                                      r.owner_damage > 0 ? 100 * r.companion_damage / r.owner_damage : 0.0);
                std::cout << std::format("[{}/{}] {} {}{} L{} vs {}s L{}: {} kills, {:.0f}/fighting h, {:.0f} damage a kill, "
                                         "{} deaths, {} unfinished{}\n",
                                         done, hunts.size(), h.archetype, h.weapon, pet, h.level, h.foes, h.foe_levels, r.kills,
                                         hours > 0 ? double(r.kills) / hours : 0.0,
                                         r.kills > 0 ? (r.health_lost + r.shield_lost) / double(r.kills) : 0.0,
                                         r.deaths, r.unfinished, r.error.empty() ? "" : " ERROR " + r.error);
            }
        };
        std::vector<std::thread> pool;
        for (int t = 0; t < threads; ++t) pool.emplace_back(work);
        for (std::thread& t : pool) t.join();
        std::cout << std::format("done in {:.0f} s\n",
                                 std::chrono::duration<double>(std::chrono::steady_clock::now() - wall_start).count());
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
    return 0;
}

int hunt_report_command(int argc, char** argv) {
    if (argc < 3) return hunt_usage();
    const std::string path = argv[2];
    std::vector<int64_t> runs;
    for (int i = 3; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--run" && i + 1 < argc) runs.push_back(std::atoll(argv[++i]));
        else return hunt_usage();
    }
    try {
        HuntDb db(path);
        struct Sum {
            double fight = 0, sim = 0, lost = 0;
            int64_t kills = 0, deaths = 0, xp = 0, unfinished = 0, packs = 0;
            int64_t pet_kills = 0, pet_deaths = 0;
            double pet_seconds = 0, owner_damage = 0, pet_damage = 0;
            std::string weapon, foe_levels;
        };
        // foes -> level -> archetype
        std::map<std::string, std::map<int, std::map<std::string, Sum>>> sums;
        int errors = 0;
        Statement st{db.prepare("SELECT run_id, archetype, weapon, level, foes, sim_seconds, fight_seconds, packs,"
                                " unfinished, kills, deaths, health_lost + shield_lost, kill_xp, error, foe_levels,"
                                " companion, companion_kills, companion_deaths, companion_seconds, owner_damage,"
                                " companion_damage FROM hunt_results")};
        while (sqlite3_step(st.st) == SQLITE_ROW) {
            const int64_t run = sqlite3_column_int64(st.st, 0);
            if (!runs.empty() && std::find(runs.begin(), runs.end(), run) == runs.end()) continue;
            if (!text_at(st.st, 13).empty()) {
                ++errors;
                continue;
            }
            const std::string pet = text_at(st.st, 15);
            Sum& s = sums[text_at(st.st, 4)][sqlite3_column_int(st.st, 3)][text_at(st.st, 1) + (pet.empty() ? "" : "+" + pet)];
            s.pet_kills += sqlite3_column_int64(st.st, 16);
            s.pet_deaths += sqlite3_column_int64(st.st, 17);
            s.pet_seconds += sqlite3_column_double(st.st, 18);
            s.owner_damage += sqlite3_column_double(st.st, 19);
            s.pet_damage += sqlite3_column_double(st.st, 20);
            s.weapon = text_at(st.st, 2);
            s.foe_levels = text_at(st.st, 14);
            s.sim += sqlite3_column_double(st.st, 5);
            s.fight += sqlite3_column_double(st.st, 6);
            s.packs += sqlite3_column_int64(st.st, 7);
            s.unfinished += sqlite3_column_int64(st.st, 8);
            s.kills += sqlite3_column_int64(st.st, 9);
            s.deaths += sqlite3_column_int64(st.st, 10);
            s.lost += sqlite3_column_double(st.st, 11);
            s.xp += sqlite3_column_int64(st.st, 12);
        }
        if (errors > 0) std::cout << errors << " hunt(s) with errors left out\n";
        for (const auto& [foes, by_level] : sums) {
            std::cout << std::format("\n=== against {}s: kills per fighting hour (x the level's mean) | damage taken a kill "
                                     "| deaths an hour | kill experience an hour (with the gaps) | unfinished packs"
                                     " | a companion's: its share of the kills, its falls an hour out, its damage a"
                                     " fighting second as a share of the same archetype's alone (the owner's with it)\n",
                                     foes);
            for (const auto& [level, by_arch] : by_level) {
                double mean = 0;
                int n = 0;
                const std::string foe_levels = by_arch.empty() ? "" : by_arch.begin()->second.foe_levels;
                for (const auto& [a, s] : by_arch) {
                    if (s.fight > 0) {
                        mean += double(s.kills) / (s.fight / 3600);
                        ++n;
                    }
                }
                mean = n > 0 ? mean / n : 0;
                std::cout << std::format("-- level {}, against level {} (mean {:.0f} kills/h)\n", level, foe_levels, mean);
                for (const auto& [a, s] : by_arch) {
                    // The same archetype alone: its damage a fighting second.
                    const std::string base = a.substr(0, a.find('+'));
                    const auto alone = by_arch.find(base);
                    const double alone_dps = alone != by_arch.end() && alone->second.fight > 0
                                                 ? alone->second.owner_damage / alone->second.fight : 0.0;
                    const double rate = s.fight > 0 ? double(s.kills) / (s.fight / 3600) : 0;
                    const double hours = s.sim / 3600;
                    const std::string pet = s.pet_seconds <= 0 ? std::string()
                                            : std::format(" | {:>3.0f}% | {:>5.2f} | {:>3.0f}% ({:.0f}%)",
                                                          s.kills > 0 ? 100.0 * double(s.pet_kills) / double(s.kills) : 0.0,
                                                          double(s.pet_deaths) / (s.pet_seconds / 3600),
                                                          alone_dps > 0 && s.fight > 0 ? 100 * s.pet_damage / s.fight / alone_dps : 0.0,
                                                          alone_dps > 0 && s.fight > 0 ? 100 * s.owner_damage / s.fight / alone_dps : 0.0);
                    std::cout << std::format("  {:<36} {:<28} {:>6.0f}/h (x{:.2f}) | {:>7.1f} | {:>5.2f} | {:>8.0f} | {}/{}{}\n",
                                             a, s.weapon, rate, mean > 0 ? rate / mean : 0.0,
                                             s.kills > 0 ? s.lost / double(s.kills) : 0.0,
                                             hours > 0 ? double(s.deaths) / hours : 0.0,
                                             hours > 0 ? double(s.xp) / hours : 0.0, s.unfinished, s.packs, pet);
                }
            }
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
    return 0;
}
