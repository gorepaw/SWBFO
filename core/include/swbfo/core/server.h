#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "swbfo/core/arcade.h"
#include "swbfo/core/assists.h"
#include "swbfo/core/auth.h"
#include "swbfo/core/awards.h"
#include "swbfo/core/bot_seat.h"
#include "swbfo/core/chat.h"
#include "swbfo/core/city_battle.h"
#include "swbfo/core/city_quests.h"
#include "swbfo/core/city_ships.h"
#include "swbfo/core/socials.h"
#include "swbfo/core/combat.h"
#include "swbfo/core/conquest.h"
#include "swbfo/core/crafting.h"
#include "swbfo/core/gamble_record.h"
#include "swbfo/core/groups.h"
#include "swbfo/core/items.h"
#include "swbfo/core/loot.h"
#include "swbfo/core/movement.h"
#include "swbfo/core/npc_special.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/planet_control.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/pvp.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/sabacc.h"
#include "swbfo/core/ships.h"
#include "swbfo/core/species.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/spatial.h"
#include "swbfo/core/starports.h"
#include "swbfo/core/cities.h"
#include "swbfo/core/structures.h"
#include "swbfo/core/hub_edit.h"
#include "swbfo/core/world.h"

namespace swbfo::core {

struct BotProfileEntry;  // bot_roster.h

struct PlayerProfile {
    Species species = Species::human;
    Gender gender = Gender::male;
    std::string appearance;
};

// A player's chat: at most chat_burst lines at once, one more each
// chat_refill seconds.
inline constexpr double chat_burst = 4;
inline constexpr double chat_refill = 1.5;

// No extracting resources within this many meters of a structure (a town's
// buildings, a player's): World::near_structure. The Multi-Scanner's grid
// shades the same ground.
inline constexpr double extract_structure_clearance = 40.0;

struct ServerConfig {
    double tick_rate = 30;
    Vec3 spawn;                  // game space; y comes from the ground
    double spawn_spacing = 3;    // meters between players' spawn points, along x (8 points)
    double client_timeout = 5;   // seconds of silence before a client is dropped (of updates: see GameServer::update)
    size_t max_inputs_per_tick = 3;   // lets a client catch up after jitter, but not speed up for long
    size_t max_queued_inputs = 30;
    double save_interval = 10;   // seconds between saves of every connected character
    // How long a player-posted bounty stands (docs/PROFESSIONS.md, Bounty
    // Hunter), and the clock it's timed by (unix seconds; unset: the system's).
    int64_t bounty_post_seconds = 24 * 3600;
    std::function<int64_t()> wall_clock;
    // How long a player must have been open to bounty hunters (by wall_clock)
    // before collecting on them pays in full (pvp_mark_repeat).
    int64_t bounty_opt_in_seconds = 1800;
    // A profession terminal's offers stay the same this long for whoever asks
    // (docs/XP_BALANCE.md, 4.4: re-opening re-rolled them, which found the
    // shortest jobs), as a general terminal's missions already did. 0: drawn
    // afresh each time (tests that look through many).
    double job_offer_window = 600;  // s
    double respawn_delay = 5;    // seconds dead before respawning (in a match: before choosing a spawn)
    double max_rewind = 0.5;     // seconds: the most the server rewinds targets for a shooter
    Loadout loadout;             // everyone's outside a match; must match the clients'
    CharacterStats base_stats;   // before gear; must match the clients'
    // With a battlefield the server runs a conquest match on it: players
    // join a team, choose a class and a command post to spawn at, and the
    // match's rules decide who wins. Clients must load the same battlefield.
    // Characters aren't saved in a match.
    std::optional<Battlefield> battlefield;
    const ItemCatalog* catalog = nullptr;
    // The profession roster (outliving the server): experience is earned and
    // loadouts' Active Specialization Slots apply with one.
    const ProfessionBook* professions = nullptr;
    // Stage 12: the specialist and companion professions' abilities,
    // companions, droid modules and slices (outliving the server).
    const SpecialistBook* specialists = nullptr;
    // Outside a match: the world's vehicle classes (game/vehicles/), called
    // by their owners from items (ItemKind::vehicle).
    std::vector<VehicleClass> world_vehicles;
    const CraftingBook* crafting = nullptr;
    bool friendly_fire = false;  // in a match
    bool single_match = false;   // one match, no next one (a hub's match: see match_over())
    bool pvp_enabled = true;     // false in open-world hubs (no player-vs-player harm outside matches)
    // Extracting resources from the ground: it takes this many seconds, standing
    // still, and the next must be this many meters from where the last was.
    double extract_time = 6.0;
    double extract_spacing = 25.0;
    // Stage 13: interest management outside a match (a match sends everything).
    // NPCs farther than npc_sim_radius from every player in the world stand
    // still, unsimulated (0: always simulate). A client is sent NPCs within
    // npc_view_radius, other players within player_view_radius, and bolts,
    // explosions and impacts within effect_view_radius (0: all); once sent,
    // an entity is kept until it's view_margin farther, so it doesn't blink
    // at the edge.
    double npc_sim_radius = 350;
    double npc_view_radius = 240;
    double player_view_radius = 1200;
    double effect_view_radius = 450;
    double view_margin = 30;
    // Stage 13: the planet this server's world is (e.g. "Tatooine"), kept as
    // each character's location; empty: no planets (a match, a test).
    std::string planet;
    // An instance's server (docs/DUNGEONS.md, E1; the Galaxy's): its id (what
    // quest steps' Instance names) and its exit (planet, game space; y below
    // -1e8: the ground there). Its players are saved at the exit, and their
    // quests as if they'd left (QuestBook::rewind_instances).
    struct Instance {
        std::string id;
        std::string exit_planet;
        Vec3 exit{0, -1e9, 0};
    };
    std::optional<Instance> instance;
    // Accounts (docs/BACKEND.md): with a key, players must join with a join
    // token the accounts API signed for `server_id` (auth.h), and their
    // characters belong to their account. Matches a hub launched (admit) take
    // the hub's tickets instead (which carry the account the hub checked),
    // and 127.0.0.1 (the server's own machine: the
    // deploy probe, in-process bots) needs none.
    std::optional<PublicKey> auth_key;
    std::string server_id;
    // Where bug reports' screenshots are kept (bug report 40): a folder
    // beside the store, each `<reported_at>-<reporter>.jpg`; none: refused.
    std::string bug_shot_dir;
    // Where screenshots for the website are kept (F11, admins only): a folder
    // beside the store, each `<taken>-<name>.webp` with a `.txt` note of
    // where it was taken; none: refused.
    std::string site_shot_dir;
    // The chat every server in the process shares (its planets', their
    // battles'); none: the server has its own.
    std::shared_ptr<ChatChannel> chat;
    // Players' groups, shared the same way (groups.h); none: its own.
    std::shared_ptr<GroupRoster> groups;
    // Galaxies' emotes its players may do (/bow, /wave...); none: no emotes.
    std::shared_ptr<const Socials> socials;
    // Player structures' types (game/structures/; docs/HOUSING.md); none: no structures.
    std::shared_ptr<const StructureBook> structures;
};

inline constexpr int hostile_npc_team = 100;

// Bug report 206: the open world's NPCs shoot too hard. Every ranged attack
// they make (a bandit's, a quest mob's or ambush's, a mission target's gun, a
// creature's spit) does this share of its damage: the weapon's (and its
// explosion's), an armed special's and a spit's alike. Melee is whole, and so
// are queued and city battles' bots (clients, never NPC shooters) and
// dungeon and heroic instances (docs/DUNGEONS.md), which keep their own
// tuning. GameServer::npc_ranged_scale.
inline constexpr double open_world_npc_ranged_damage_scale = 0.5;

// Stage 13: what a server's ticks cost, over a window (GameServer::take_perf).
struct ServerPerf {
    uint64_t ticks = 0;
    double tick_seconds = 0;      // total time spent in ticks
    double worst_tick = 0;        // seconds, the slowest tick
    uint64_t npc_ticks = 0;       // NPCs simulated, summed over ticks
    uint64_t npc_frozen = 0;      // NPCs left standing (no player near), summed over ticks
    uint64_t snapshots = 0;
    uint64_t snapshot_bytes = 0;           // as sent (packed)
    uint64_t snapshot_unpacked_bytes = 0;  // as encoded, before packing
    size_t largest_snapshot = 0;  // bytes
    uint64_t entities_sent = 0;   // entities in snapshots, summed
    uint64_t static_sent = 0;     // of which with their strings
    // The hub's bots (bot_ticket), summed over them and ticks: moved on
    // without an input of their own, stood still (silent too long), and
    // inputs of theirs dropped.
    uint64_t bot_carried = 0, bot_stood = 0, bot_dropped = 0;
    double window = 0;           // seconds the window covers (set by take_perf)
};

// A zone (docs/THEMEPARKS.md, T9): a box of the open world with its own rules,
// from a hub file's [zone]. The Quarantine Zone refuses vehicles and mounts, and
// the Blackwing virus weakens anyone in it without the inoculation.
struct MapZone {
    std::string name;
    double min_x = 0, min_z = 0, max_x = 0, max_z = 0;  // game space
    bool no_vehicles = false;
    // A debuff kept on whoever is in it (HazardName, its modifiers, HazardMinutes
    // long once they leave), unless they have an effect named `immune`.
    std::vector<StatModifier> hazard;
    std::string hazard_name;
    double hazard_minutes = 5;
    std::string immune;
    std::string immune_hint;  // told when the hazard takes hold
    // docs/DUNGEONS.md, D1 (the Death Watch mine's alum gas): more boxes
    // (Area repeated: a dungeon's rooms), and a band of heights (game y:
    // MinHeight, MaxHeight) it's only in between, so a room over or under
    // the zone's isn't in it.
    struct Box {
        double min_x = 0, min_z = 0, max_x = 0, max_z = 0;
    };
    std::vector<Box> more;
    double min_y = -std::numeric_limits<double>::infinity();
    double max_y = std::numeric_limits<double>::infinity();
    // Damage = <fraction of max health> <seconds> [bio|electro|...]: hurt every
    // so often, saying `damage_text`, while not immune (bio unless named; from
    // nobody).
    double damage = 0;
    double damage_every = 10;
    DamageType damage_type = DamageType::bio;
    std::string damage_text;
    // Worn items (ImmuneWorn = item id globs, in the loadout in use) that keep
    // its hazard and damage off: an Augmented Rebreather, a Mandalorian helmet.
    std::vector<std::string> immune_worn;

    bool contains(Vec3 p) const {
        if (p.y < min_y || p.y > max_y) return false;
        if (p.x >= min_x && p.x <= max_x && p.z >= min_z && p.z <= max_z) return true;
        for (const Box& b : more) {
            if (p.x >= b.min_x && p.x <= b.max_x && p.z >= b.min_z && p.z <= b.max_z) return true;
        }
        return false;
    }
};

// A dungeon's gate (docs/DUNGEONS.md, E4): a doorway shut to whoever it
// isn't open to, crossed freely from its inside, opened at its panel.
// [gate]: Name; From = x z and To = x z (the doorway's sides, Galaxies);
// Floor (its sill's height) and Height; Outside = x z (a point on the side
// it stops); Panel = x z [y] and PanelLook (the security terminal beside
// it); Quest (whoever's done it opens it, for their group); Key (an item
// whose holder opens it, given up unless KeepKey = yes); Guard = <type>
// [count], repeated (what the panel's alarm brings when nobody may open it, the first
// carrying the Key, unless a KeyHolder = <type> comes with them, carrying
// it: Galaxies' Death Watch lieutenants); Reset (seconds it stays open; 600) and Reach (how near
// the panel a group member must be to go through: 30 m).
struct MapGate {
    std::string name;
    Vec3 from, to;  // game space, the sill's ends
    double height = 3.5;
    Vec3 outside;   // game space
    bool has_panel = false;
    Vec3 panel;     // game space; y NaN: on the floor there
    std::string panel_look = "object/static/structure/general/shared_data_terminal_wall_s1.iff";
    std::string quest;  // a comma list: whoever's done any of them
    std::string key;
    bool keep_key = false;
    std::vector<std::pair<std::string, int>> guards;  // Guard = repeats
    std::string key_holder;
    double reset = 600;
    double reach = 30;
    // A forge room's door (E7): its user must have Trade (a profession, at
    // trade_level) and hold every Needs item (kept); Key may name several,
    // any one of them (a comma list: the Bounty Hunter pieces). Without them
    // it says so: no alarm.
    std::string trade;
    int trade_level = 0;
    std::vector<std::string> needs;
    // A forge ([forge], E7): no doorway, only its panel (the Mandalorian
    // Engineering Unit). Its user, a crafter of its Trade, gives up one of
    // each Inputs item and a Recipe's first item, held, for its second, made
    // at Exceptional and the crafter's top Mk; ejects_after seconds later the
    // user and their group by it are sent out (Exit, game space): Galaxies'
    // forges threw the group out of the bunker.
    struct Forge {
        std::vector<std::string> inputs;
        // Recipe = <item> <made> [: <need>, <a>/<b>, ...]: the item held for
        // what's made, with the Inputs, or with its own needs where it names
        // them (the jetpack's parts), each need one item or a choice of them.
        struct Recipe {
            std::string from, made;
            std::optional<std::vector<std::vector<std::string>>> needs;
        };
        std::vector<Recipe> recipes;
        Vec3 exit;
        double eject_after = 10;
    };
    std::optional<Forge> forge;
    // A keypad (docs/DUNGEONS.md, D2: the Bio-Lab's doors): Code = <number>.
    // Its panel asks for the number (clients show a keypad); the right one
    // opens it, as a Quest or Key would. A Key there is a keycard, tried
    // when the keypad's Keycard button sends no number.
    int code = 0;
    // Code = random: a number of five figures picked as its hub starts (an
    // instance's: each run its own), told by a console's Tells (D3).
    bool code_random = false;
    // A door or panel disabled until a console Sets this flag (Requires, D3:
    // the Corvette's elevator and meeting room keypads), saying LockedText.
    std::string needs_flag;
    std::string locked_text;
    // A switch ([switch], D2: a gas leak's or a power line's): a panel alone
    // whose use turns a [zone] off (clears_zone, for clears_minutes; the
    // hazard comes back after), giving up a Needs item if it names one (the
    // poison stabilizer).
    std::string clears_zone;
    double clears_minutes = 0;
    std::string clears_text;
    // A container ([container], D2: the lab's tech armoires): a panel alone
    // that gives what's in it (a roll of loot_table, by on_roll_loot, or
    // the item `gives`) to each player once every `refill` seconds.
    std::string loot_table;
    std::string gives;
    int loot_level = 0;
    double refill = 600;
    // A console ([console], D3: the Corvette's computers and settings): a
    // panel alone that says its text, then: tells a door's code (Tells: the
    // door's name), sets a flag (Sets: a door's Requires), gives an item once
    // a player (Item), takes its Needs (said MissingText without them), and
    // raises a quest event (Event; its detail the instance's id, else "") for
    // everyone aboard an instance (elsewhere its user's group by it). Its
    // Guards come at its first use (the computers' crew). Choice = lowest or
    // highest: three settings to pick from (values, its keypad; the hub picks
    // them), only the right one doing the rest (the Corvette's fuel,
    // hyperdrive and engines).
    struct Console {
        std::string text;
        std::string tells;
        std::string sets;
        std::string gives;
        std::string event;
        std::string missing_text;
        std::string choice;
        std::array<int, 3> values{};
    };
    std::optional<Console> console;
    // An exit ([exit], E1: the Corvette's escape pods): a panel alone that
    // takes its user out of the instance (GameServer::on_leave_instance),
    // the quest event "escape" (detail: the instance's id) raised first.
    bool exit = false;
    bool panel_alone() const {
        return forge || exit || console || !clears_zone.empty() || !loot_table.empty() || !gives.empty();
    }
};

struct PlayerResult {
    std::string name;
    int team = -1;
    uint16_t kills = 0, deaths = 0, captures = 0;
    std::map<std::string, int64_t> profession_xp;  // earned in the match, by profession
    int remaining_std_ammo = -1;
    int remaining_hvy_ammo = -1;
    // Its Inspiration left (format_inspiration), and what its progression
    // Inspirations multiply the battle's rewards by.
    std::string inspiration;
    double xp_gain = 1, faction_gain = 1;
    // Each counted ammo stack's rounds left (stack_ammo_left): what the hub
    // saves back to each, the stack fought with, whichever loadout is active
    // (Eyvarr Kresh, 2026-12-27). remaining_*_ammo above are the loadout in
    // hand's alone (the results line).
    std::vector<StackAmmoLeft> ammo_left;
    // Stage 11 telemetry: the loadout's primary weapon, and kills by weapon.
    std::string primary_weapon;
    std::map<std::string, uint16_t> weapon_kills;
    // Battlefront II's awards (server_awards.cpp): headshots on enemy
    // soldiers, enemy vehicles destroyed, points, the most points and kills
    // in one life, and the medals earned (by medal id).
    uint16_t headshots = 0, vehicles_destroyed = 0;
    int points = 0, best_life_points = 0, best_streak = 0;
    std::map<std::string, uint16_t> medals;
    // The professions the loadout they're fighting with routes the battle's
    // reward experience to (routed_professions: its weapon's and its armor's),
    // not the character's active loadout's back at the hub (bug report 85).
    std::vector<std::string> routed;
    // Taking part (took_part): seconds alive in the match, assists, and the
    // health (shields too) taken off the other side's soldiers.
    double seconds_alive = 0;
    uint16_t assists = 0;
    double damage = 0;  // (and health healed on their own side, docs/XP_BALANCE.md 4.5)
    // The datapad id of the companion its loadout took in (0: none), whose Mk
    // the battle counts toward (docs/COMPANIONS.md, 1).
    uint64_t companion = 0;
};
// Whether a player took part in a battle, for its outcome's share
// (docs/XP_BALANCE.md, Weapons: the outcome paid even those who stood idle):
// battle_part_seconds alive in it, and a kill, capture, assist or enemy
// vehicle destroyed, or battle_part_damage dealt to the other side.
inline constexpr double battle_part_seconds = 180;
inline constexpr double battle_part_damage = 300;
inline bool took_part(const PlayerResult& p) {
    return p.seconds_alive >= battle_part_seconds &&
           (p.kills > 0 || p.captures > 0 || p.assists > 0 || p.vehicles_destroyed > 0 || p.damage >= battle_part_damage);
}

// A player's credits, Faction Points, experience and professions as their
// character has them: what a hub hands its battle with them, and again as the
// battle's rewards are saved (bug report 76), so the battle shows what they
// earn as they earn it.
struct PlayerProgress {
    int64_t credits = 0;
    int64_t faction_points = 0;
    int64_t experience = 0;
    std::vector<ProfessionProgress> professions;
};
// A battle's part in a player's career (awards.h).
CareerMatch career_match(const PlayerResult& player, CareerMatch::Outcome outcome);

struct MatchResult {
    std::string battlefield;  // its name
    int winner = -1;          // -1: a draw
    std::vector<PlayerResult> players;
    // Stage 11 telemetry: how it was fought and how it ended.
    GameMode mode = GameMode::conquest;
    std::array<std::string, 2> teams;  // the two sides' names
    std::array<double, 2> tickets{};   // reinforcements left
    std::array<double, 2> scores{};    // points (space assault), captures (flags) or kills (deathmatch)
    double duration = 0;               // seconds live
    uint16_t captures = 0;             // command posts taken or neutralized, and flags captured
    // A space battle's sides, watched (docs/SHIPS.md; GameServer::space_telemetry).
    bool space_monitored = false;
    std::array<SpaceSideTelemetry, 2> space{};
};

// Whether a character's loadouts hold an item (carried, worn or shown):
// what's in use can't be sold, delivered or used up.
bool item_equipped_in_loadouts(const std::vector<CharacterLoadout>& loadouts, uint64_t item_id);
// Seconds after being hurt or landing a hit that a character is still in a
// fight: food (a supply that heals) waits for them to pass; a medpack doesn't.
inline constexpr double out_of_combat_delay = 10.0;
// /unstuck and the automatic push-out (GameServer::update_unstuck): the
// seconds to stand still after asking, how far (m) one who can walk in 2.5 s
// isn't stuck; the seconds of trying to move without getting anywhere (0.3 m)
// before the server looks, and how far one must fail to get in 1.5 s.
inline constexpr double unstuck_delay = 5.0;
inline constexpr double unstuck_reach = 6.0;
inline constexpr double auto_unstuck_time = 4.0;
inline constexpr double auto_unstuck_reach = 1.5;
// Effective use (docs/XP_BALANCE.md 4.5): a given ability pays for a given
// target once in this long; at most this many enemies, or allies, a use.
inline constexpr double use_repeat_seconds = 30.0;
inline constexpr int use_most_enemies = 4;
inline constexpr int use_most_allies = 6;
// ...in u at the level of whoever it reached: a heal for each full health bar
// given back, whatever took it (this share of it on yourself; a revive a
// full bar's), an order or buff for each ally in a fight, an attack, slow or debuff for each enemy in a
// fight, a scan for each enemy the last one didn't find, an escape or defence
// when needed with an enemy near; the Force's share (but its heals in full).
inline constexpr double use_heal_bar_units = 4.0;
// ...a Doctor's heals (its Healing Dart and Field Dressing, and a
// Defibrillator's revive) twice that, and its Bio Cleanse and Purge this for
// each one freed of something (this share of it on yourself): the owner,
// 2026-12-28, request 335, "double doctoring exp from active abilities" (4
// and 1 u until then). heal_bar_units picks a profession's.
inline constexpr double use_doctor_heal_bar_units = 8.0;
inline constexpr double use_cleanse_units = 2.0;
inline constexpr double use_self_cleanse_share = 0.25;
inline constexpr double use_self_heal_share = 0.5;  // (a quarter until bug report 245, 2026-12-23)
inline constexpr double use_ally_units = 0.5;
// ...an order or buff that reaches you pays this share of an ally's (bug report
// 249: a solo Squad Leader earned nothing); so does picking up your own supply
// drop or dispenser's pickup (this share of its 0.75 u).
inline constexpr double use_self_buff_share = 0.5;
inline constexpr double use_enemy_units = 1.0;
inline constexpr double use_found_units = 0.25;
inline constexpr double use_escape_units = 1.0;
inline constexpr double use_force_share = 0.5;
constexpr double heal_bar_units(std::string_view profession) {
    return profession == "doctor" ? use_doctor_heal_bar_units : use_heal_bar_units;
}
// Seconds someone stays fallen out of the world (World::fallen_out: deep
// under the terrain with nothing below) before they're brought back
// (GameServer::rescue_fallen), unhurt: that's no fall (fall_damage.h's are
// landings).
inline constexpr double fall_rescue_time = 0.5;

// A quest step that wants Faction Points spent at a war faction's
// quartermaster (Target = buy, Detail = faction_quartermaster: Getting
// Started's Choosing Sides, bug report 261); a city's quartermaster sells for
// credits and city standing, a token vendor for tokens.
inline constexpr std::string_view faction_quartermaster_tag = "faction_quartermaster";
// The war's sides, as normalize_faction names them.
inline constexpr std::array<std::string_view, 4> war_factions = {"empire", "rebellion", "republic", "separatists"};
// Which sides a player stands best with (bit i: war_factions[i]): one, or
// every one tied for best (all four for someone with no standing yet).
uint8_t best_war_sides(const std::map<std::string, int64_t>& reputation);
// The war faction quartermaster such a step sends them to (an index into
// `quartermasters`): the nearest of their best side's (of the tied sides' on
// a tie), else, none of those here, the nearest of any side's; -1 if there's
// none. A city's, a token vendor's and a neutral one never are.
int faction_quartermaster_for(const std::vector<net::Quartermaster>& quartermasters,
                              const std::map<std::string, int64_t>& reputation, Vec3 from);
// What a quartermaster's sale tells the quests (QuestBook::on_event's detail):
// "quartermaster", the war faction or town key it sold for, and the item; a
// war faction's sale (for Faction Points) carries faction_quartermaster_tag too.
std::string quartermaster_buy_detail(std::string_view faction_or_town, std::string_view item);
// The faction mission terminal a "take a faction job" step (Target = mission,
// Detail = faction: Choosing Sides) sends them to (an index into
// `terminals`): the nearest of their best side's (of the tied sides' on a
// tie), else, none of those here, the nearest faction terminal's; -1 if
// there's none (admin request 267).
int faction_terminal_for(const std::vector<net::MissionTerminal>& terminals,
                         const std::map<std::string, int64_t>& reputation, Vec3 from);

// Authoritative game server. Clients send inputs; the server simulates every
// character from those inputs alone and sends each client a snapshot of the
// world every tick. A character only moves when its inputs arrive, so the
// server's result for an input is exactly what the client predicted.
//
// Combat: shots become bolts that fly through the world. Bolts are tested
// against other characters where the shooter saw them: each input says which
// server tick its client was showing others at, and the server rewinds them
// that far (up to `max_rewind`).
//
// Outside a match everyone is hostile and respawns where they first spawned.
// In a match (ServerConfig::battlefield) players are put on the smaller team
// and wait until their client asks to spawn at a command post their team
// holds; see Conquest for the rules.
//
// With a CharacterStore (and no match), a player's name picks their saved
// character: it spawns where it was last saved. Characters are saved when
// they leave or time out, every `save_interval`, and on save_all() (call it
// at shutdown).
//
// Hubs and the matches they launch (see Hub) use the hooks below: war
// terminals and queue requests, admission by ticket, transfers to another
// server, and the match's result.
class NavGrid;

class GameServer {
public:
    GameServer(net::Link& link, const World& world, ServerConfig config, CharacterStore* store = nullptr);

    // Receives packets and runs any ticks that are due. `now` is in seconds,
    // from any steady clock.
    void update(double now);

    uint32_t tick() const { return tick_; }
    size_t client_count() const { return clients_.size(); }
    std::vector<uint32_t> entities() const;
    // A player's or an NPC's.
    const MoveState* state_of(uint32_t entity) const;
    // A player's or a bot's body (body.h: its eyes and the cylinder hits
    // take, by its bodysuit or species and height); null for anyone else.
    const BodySize* body_of(uint32_t entity) const;
    // How high a point `human_y` up a human's body is on `entity`'s: a
    // player's or a bot's by its body (BodySize::at), an NPC's a human's.
    double height_on(uint32_t entity, double human_y) const;
    // Moves a character (a player's, or an NPC's), e.g. a teleport. A
    // player's client gets corrected.
    void set_state(uint32_t entity, const MoveState& state);
    double health_of(uint32_t entity) const;
    double shield_of(uint32_t entity) const;
    // Times how far creatures and outlaws notice a player from (a perk's: Quiet Step); 1 otherwise.
    double notice_of(uint32_t entity) const;
    // Trade garb's in the wild (docs/TAILORING.md): the farthest a player
    // is noticed from right now (Heads Down while channelling: m; else no
    // limit), and the highest creature level that won't attack them first
    // (Beast Friend: their highest profession level, at most 90; 0: any).
    double notice_reach_of(uint32_t entity) const;
    int beast_friend_level_of(uint32_t entity) const;
    // A player in the game, or a quest escort's person, still standing (what
    // the wild may go for: escort_targets).
    bool alive(uint32_t entity) const;
    // Quest escorts' people out in the world: the wild sees them as it sees
    // players (an ambush goes for them too), and hostile shots hit them.
    std::vector<uint32_t> escort_targets() const;
    bool escortee(uint32_t entity) const;
    // The entity as snapshots describe it, if it's connected.
    std::optional<net::EntityState> describe(uint32_t entity) const;
    std::optional<PlayerProfile> profile_of(uint32_t entity) const;
    void set_player_profile(uint32_t entity, const PlayerProfile& profile);
    // A connected player's progress (nullopt: no such player).
    std::optional<PlayerProgress> progress_of(uint32_t entity) const;
    // A character's, as saved: a connected player's own, else the store's
    // (nullopt: neither).
    std::optional<PlayerProgress> saved_progress(const std::string& name) const;
    // Shows a player what their character has now (a battle's player, the
    // hub's saved rewards): their status and professions. False: not here.
    bool set_player_progress(uint32_t entity, const PlayerProgress& progress);
    bool set_player_progress(const std::string& name, const PlayerProgress& progress);
    size_t bolt_count() const { return bolts_.size(); }
    size_t mine_count() const { return mines_.size(); }
    size_t pickup_count() const { return pickups_.size(); }
    // Drops a health, ammo, dual or energy canister on the ground at `position`.
    // (`owner`, `profession`: whose it is, a Supply Drop's or a dispenser's,
    // paid when an ally takes it: docs/XP_BALANCE.md 4.5.)
    void spawn_pickup(PickupKind kind, Vec3 position, uint32_t owner = 0, const std::string& profession = {});
    // The match, if there is one.
    const Conquest* match() const { return conquest_ ? &*conquest_ : nullptr; }
    // Its vehicles as snapshots describe them (server_vehicles.cpp).
    std::vector<net::VehicleState> vehicles() const;
    // Sets vehicle `id`'s health (clamped to its class's most); false if
    // there's no such vehicle alive. (Tests, as set_state is.)
    bool set_vehicle_health(uint32_t id, double health);
    // A single match is over once its results have shown.
    bool match_over() const;
    // Saves every connected character now. Storage errors are logged.
    void save_all();

    // The war terminals players can queue at and the sides they queue for,
    // told to clients as they join.
    void set_recruiters(std::vector<net::Recruiter> recruiters, std::vector<std::string> factions);
    // A hub's battlefields, for its admins' terminals (Welcome::battles).
    void set_battle_choices(std::vector<net::BattleChoice> battles) { battle_choices_ = std::move(battles); }
    // Faction quartermasters in a hub, told to clients as they join.
    void set_quartermasters(std::vector<net::Quartermaster> quartermasters);
    // Open-world vendors (junk dealers, gear/supplies vendors) in a hub.
    void set_vendors(std::vector<net::Vendor> vendors);
    // All the places that do an event step with no Position or Npc, in a
    // fixed order (an EachPlace step's mask indexes them: bug report 239),
    // and the one a player at `at` is at (-1: none).
    std::vector<Vec3> event_places(const QuestStep& step) const;
    int event_place_at(const QuestStep& step, Vec3 at) const;
    // The placement editor (docs/HUB_EDITOR.md): the hub's answer to a
    // HubEditRequest (none set: editing is off here). Only an admin on a
    // server without accounts, joined from this machine, reaches it.
    struct HubEditCaller {
        std::string name;
        Vec3 position;
    };
    using HubEditor = std::function<net::HubEditReply(const HubEditCaller&, const net::HubEditRequest&)>;
    void set_hub_editor(HubEditor editor) { hub_editor_ = std::move(editor); }
    // One of the town lists' places moved by the editor (a vendor's or
    // service's, a mission terminal's, a workbench's, a quartermaster's or
    // a recruiter's: its index in that list): kept, and every client told
    // (HubPlaceMoved). False for no such place.
    bool move_town_place(HubPlaceKind kind, uint32_t index, Vec3 position);
    // A hub person moved by the editor: standing at `position` (on what's
    // under it there), facing `yaw`, its pose kept; a quest person's place
    // with it, and every client told. False for no such person.
    bool place_npc(uint32_t entity, Vec3 position, double yaw);
    // A hub's quests: its quest book (outliving the server), the people who
    // give quests or take part in them, and its mission terminals, told to
    // clients as they join. Characters' journals are saved with them.
    // Player-made city quests (docs/HOUSING.md, H12): the creature types a
    // kill step may name here (the hub's: those with lairs on the planet).
    void set_city_quest_creatures(std::vector<net::CityQuestSync::Choice> creatures) {
        city_quest_creatures_ = std::move(creatures);
    }
    void set_quests(const QuestBook* book, std::vector<net::QuestNpc> npcs,
                    std::vector<net::MissionTerminal> terminals);
    // Standing with a guild faction each space battle fought from here earns
    // (HubConfig::space_standing_group; empty: none).
    void set_space_standing(std::string group, int64_t win, int64_t loss) {
        space_standing_group_ = std::move(group);
        space_standing_win_ = win;
        space_standing_loss_ = loss;
    }
    // A player killed a creature or bandit at `at`: advances their quests.
    void quest_kill(uint32_t killer, const KillTags& tags, Vec3 at);
    // A connected player's quest journal; nullptr if not connected.
    const std::vector<QuestProgress>* quests_of(uint32_t entity) const;
    // A connected player's profession terminal jobs (server_specialists.cpp):
    // those taken (in their journal), and what the last terminal offered.
    const std::vector<Job>& jobs_of(uint32_t entity) const;
    const std::vector<Job>& job_offers_of(uint32_t entity) const;
    // A player (by name) fought a battle to its end: advances their battle
    // steps. False if they aren't here (the hub tells them when they're back).
    bool quest_battle(const std::string& name, bool space, bool won);
    // Adds a shooting-range target in a hub (stationary if speed <= 0).
    uint32_t add_range_target(std::string name, Vec3 home, Vec3 patrol_end, double speed, double max_health = 400,
                              double mitigation = 0, double respawn_time = 2.5);
    // Custom loadouts for a player (in a hub, or handed from a hub to a match).
    void set_player_loadouts(uint32_t entity, std::vector<Loadout> loadouts,
                             std::vector<std::string> worn_per_loadout = {});
    // Resolves a connected hub player's saved loadouts.
    std::vector<Loadout> build_player_loadouts(uint32_t entity, std::vector<std::string>* out_worn = nullptr) const;
    // Ships (docs/SHIPS.md, server_ships.cpp): a hub player's ship loadouts
    // resolved, and a match player's handed to it.
    std::vector<ShipSpec> build_player_ships(uint32_t entity) const;
    void set_player_ships(uint32_t entity, std::vector<ShipSpec> ships);
    // A space battle's hangars (loaners and pads); null elsewhere.
    const HangarPlan* hangar_plan() const { return hangar_ ? &*hangar_ : nullptr; }
    // The open world's landing pads, by its starports (docs/CITY_BATTLES.md,
    // Part 3): a player summons their ships on them (at most
    // net::max_world_pads; a pad's team -1, anyone's).
    void set_world_pads(std::vector<ShipPad> pads);
    std::span<const ShipPad> world_pads() const { return world_hangar_.pads; }
    std::span<const VehicleClass> world_vehicle_classes() const { return config_.world_vehicles; }
    // A space battle's sides as watched so far this match (docs/SHIPS.md,
    // Monitoring the bottleneck; the match result has them at its end).
    std::array<SpaceSideTelemetry, 2> space_telemetry() const;
    // Persists battle rewards & faction reputation for a player by name and updates live balance if connected.
    void award_battle_rewards(const std::string& name, const std::string& faction, const BattleReward& reward);
    // A battle's ammo spent, saved back: each stack (by its item id) to what
    // it has left (none: gone, and out of every loadout), the stacks the
    // player fought with whichever loadout is active now. Stacks they no
    // longer have are skipped.
    void apply_match_ammo_consumption(const std::string& name, const std::vector<StackAmmoLeft>& stacks);
    // A match's Inspiration left, kept with the character (empty: none left).
    void apply_match_inspiration(const std::string& name, const std::string& inspiration);
    // Professions: experience a player earned in a match (by profession), and
    // `routed` more for the professions their active loadout routes it to
    // (routed_professions); saved, and shown if they're here. `battle`: a
    // battle's (no Studious here: it was in the match's). Returns what went to
    // the professions in all (perks applied, licensed only).
    // Away (in a battle), their level-ups' lines go to `level_ups` if given,
    // for the server they're on to show. `routed_to`, if given: the
    // professions `routed` goes to (a battle's loadout's, PlayerResult::routed),
    // not their active loadout's.
    // `routed_units`: experience in u (level_unit_xp) for the routed
    // professions, each at its own level (a battle's reward, docs/XP_BALANCE.md).
    int64_t award_profession_xp(const std::string& name, const std::map<std::string, int64_t>& earned, int64_t routed,
                             bool battle = false, std::vector<std::string>* level_ups = nullptr,
                             const std::vector<std::string>* routed_to = nullptr, double routed_units = 0);
    // A battle's part in a player's career (their Statistics), saved, and
    // shown if they're here.
    void record_career(const std::string& name, const CareerMatch& match);
    const ProfessionBook* profession_book() const { return config_.professions; }
    // Its store, if it saves (Stage 11: hubs record match telemetry there).
    CharacterStore* store() const { return store_; }
    // The account a character joined here with (connected, or lately: off in
    // a battle the hub sent them to); 0 if none. What a battle's report
    // falls back on, for a character it doesn't know the account of.
    uint64_t account_of(const std::string& name) const;
    // A connected player's experience in each profession; nullptr if not connected.
    const std::vector<ProfessionProgress>* professions_of(uint32_t entity) const;
    // Crafting & Material Vault (server_crafting.cpp).
    void set_crafting(const CraftingBook* book, std::vector<net::Workbench> workbenches);
    const std::vector<MaterialStack>* materials_of(uint32_t entity) const;
    const std::vector<RecipePreset>* presets_of(uint32_t entity) const;
    // What this client's snapshots say about it; nullptr if not connected.
    net::PlayerStatus* status(uint32_t entity);
    // Shows a client a message.
    void notify(uint32_t entity, const std::string& text);
    // Shows the player by that name a message, if they're here (whether they were).
    bool notify_player(const std::string& name, const std::string& text);
    // Sends a client (or everyone) to another server. It's dropped, and
    // saved, when it says goodbye or after a few seconds.
    void transfer(uint32_t entity, const net::Transfer& transfer);
    void transfer_all(const net::Transfer& transfer);
    std::string name_of(uint32_t entity) const;

    // People the server runs itself (a hub's: its crowd and the people
    // standing or sitting about), drawn by `looks` (told to clients as
    // they join; an NPC's look is an index into them). They walk as players
    // do, by the input they're steered with, and take no harm.
    void set_looks(std::vector<std::string> looks) {
        looks_ = std::move(looks);
        add_companion_looks();  // Stage 12: after the hub's own, so theirs keep their indices
    }
    // Where companions find their way (a hub's streets, read on the thread
    // that ticks this server; nullptr: none). Without one, a match works its
    // own out over its battlefield; elsewhere they head straight on.
    void set_companion_navigation(const NavGrid* grid) { companion_nav_ = grid; }
    // Adds one standing on the ground under `position` (from a meter
    // over it), facing `yaw`; returns its entity. `colors`: 0 for its look's
    // own colors, else a seed clients vary them by (net::EntityState).
    // `radius`: its body's, against walls (a creature's), 0 for a person's
    // (the loadout's).
    uint32_t add_npc(const std::string& name, Vec3 position, double yaw, uint16_t look, uint8_t pose = 0,
                     uint16_t colors = 0, double radius = 0);
    struct NpcCombatSpec {
        uint8_t actor_kind = 1;  // 1=citizen, 2=wild creature, 3=bandit
        bool passive = false;    // a creature that leaves you be unless you hit it
        int level = 0;           // its combat level (level_damage_factor); 0: none, no level difference
        bool elite = false;      // a miniboss (make_minibosses): its name drawn in gold (EntityState::elite)
        double max_health = 100;
        double hit_radius = 0.45;
        double hit_height = 1.8;
        double hit_length = 0;  // nose to tail along its facing (a creature's), 0: round
        // How far its hit volume reaches under its feet (a lair's den, its
        // rocks sunk into a slope: bug reports 163, 164); 0: from its feet.
        double hit_below = 0;
        // How far over its feet its hit volume starts: a flier's, its body
        // hovering (creature_hover_lift, admin report 293); 0: at its feet.
        // Its feet stay on the ground (where it walks, and a blade reaches).
        double hit_lift = 0;
        // Its body's radius against walls and the ground; 0: hit_radius.
        double move_radius = 0;
        double mitigation = 0.0;
        double walk_speed = 4.0;
        double run_speed = 6.5;
        Loadout loadout;
        std::string weapon_model;
        std::string anim_set;
        // Beaten, it gives up instead of dying (the Legacy's Balfur Jhcor,
        // Ponda Baba): down as the dead are, but kneeling (surrendered_pose),
        // with nothing to loot.
        bool surrenders = false;
        // What it takes of each damage type (docs/DUNGEONS.md, E3: a type's
        // Resists; Suin Chalo's elementals each weak to one), by DamageType.
        std::array<double, damage_type_count> taken{1, 1, 1, 1, 1, 1};
    };
    // A combat NPC's pose once it has given up (NpcCombatSpec::surrenders).
    static constexpr uint8_t surrendered_pose = 3;
    struct NpcInfo {
        uint32_t entity = 0;
        std::string name;
        MoveState state;
        double health = 0;
        double max_health = 0;
        Life life = Life::alive;
        uint8_t actor_kind = 1;
        uint32_t last_attacker = 0;
        uint32_t last_damaged_tick = 0;
        bool hidden = false;
        double hit_radius = 0;   // its hit volume (a boss creature's grown: bug report 172)
        double hit_height = 0;
        uint8_t scale = 100;     // EntityState::scale
    };
    uint32_t add_combat_npc(const std::string& name, Vec3 position, double yaw, uint16_t look,
                            const NpcCombatSpec& spec, uint16_t colors = 0);
    std::optional<NpcInfo> npc_info(uint32_t entity) const;
    // A combat NPC's assists (assists.h, bug report 165): who but `killer`
    // hurt it enough, lately enough, with what; for its kill's experience.
    std::vector<KillAssist> npc_assists(uint32_t entity, uint32_t killer) const;
    void set_npc_pose(uint32_t entity, uint8_t pose);
    // How big a combat NPC is drawn, times its look's size (EntityState::scale's
    // percent, 0.1 to 2.55): a boss creature's (boss_growth, bug report 172).
    void set_npc_scale(uint32_t entity, double scale);
    void heal_npc(uint32_t entity, double amount);
    // docs/DUNGEONS.md, E2 (encounters, the hub's): a boss shielded takes no
    // harm (its adds alive); the players there are (not bots), alive or not;
    // the flags consoles set (MapGate::Console::sets; a gate's Requires);
    // and an encounter's quest event, raised for everyone aboard an instance,
    // elsewhere for the players in `players`.
    void set_npc_invulnerable(uint32_t entity, bool on);
    bool npc_invulnerable(uint32_t entity) const;
    std::vector<uint32_t> players() const;
    // An encounter's ward (E2): a friend the wild goes for as for a player or
    // an escort's person (escort_targets), whom hostile shots hit.
    void set_npc_ward(uint32_t entity, bool on);
    bool has_flag(std::string_view flag) const { return flags_.contains(flag); }
    void set_flag(const std::string& flag) { flags_.insert(flag); }
    void raise_quest_event(const std::string& name, const std::vector<uint32_t>& players);
    void respawn_npc(uint32_t entity, Vec3 position, double yaw);
    void set_npc_hidden(uint32_t entity, bool hidden);
    // A quest-only foe (QuestGate, QuestBook::gate_spawns; admin report 348):
    // only players on one of its steps, and their group here, see it, hurt it
    // and are hurt by it; to everyone else it isn't there. Its body, once
    // it's down, is everyone's to see. Null: everyone's.
    void set_npc_gate(uint32_t entity, std::shared_ptr<const QuestGate> gate);
    // Whether `entity` may meet a foe behind `gate` (null: anyone): a player
    // on one of its steps, or grouped with one here; a companion as its
    // owner; anyone else (an escort's person, another NPC) always.
    bool gate_open(const QuestGate* gate, uint32_t entity) const;
    void npc_melee(uint32_t attacker_entity, uint32_t victim_entity, double raw_damage, DamageType type);
    // NPC special attacks (npc_special.h; server_npc_specials.cpp). `raw`:
    // the attacker's plain hit, before the special's factor (its rank's).
    // Its tell, for `seconds`: what clients see it wind up (a field action
    // "npc:<id>" aimed at `target`, played with action_looks.ini's look).
    void npc_special_tell(uint32_t npc_entity, const NpcSpecial& special, uint32_t target, double seconds);
    // A melee special landing on `victim`: its damage, then its states.
    void npc_special_hit(uint32_t attacker, uint32_t victim, const NpcSpecial& special, int rank, double raw);
    // An area special: on everyone it's hostile to within its radius (plus
    // `body`, the attacker's own) of the attacker. How many it hit.
    int npc_special_area(uint32_t attacker, const NpcSpecial& special, int rank, double raw, double body);
    // A spit (CreatureSpit `spit`, an index into its book's): a bolt from
    // `from` at `at`, hurting and leaving its states on what it meets.
    void npc_special_spit(uint32_t attacker, Vec3 from, Vec3 at, const NpcSpecial& special, int rank, double raw,
                          size_t spit);
    // docs/DUNGEONS.md, E3, a boss's: a marker's circle at `at`, bursting after
    // `delay` on all in its radius; a field's, burning from `delay` on for its
    // Duration, a pulse a second; a heal of the most hurt of its side in its
    // radius (whom, 0: none).
    void npc_special_marker(uint32_t attacker, const NpcSpecial& special, int rank, double raw, Vec3 at, double delay);
    void npc_special_field(uint32_t attacker, const NpcSpecial& special, int rank, double raw, Vec3 at, double delay);
    uint32_t npc_special_heal(uint32_t healer, const NpcSpecial& special, int rank);
    // A trap's crystal at `victim` (its entity; 0: none), who's held till it
    // breaks or its time's up (then its damage); a buff on the NPC itself.
    uint32_t npc_special_trap(uint32_t attacker, const NpcSpecial& special, int rank, double raw, uint32_t victim);
    void npc_special_buff(uint32_t npc_entity, const NpcSpecial& special);
    size_t boss_trap_count() const { return boss_traps_.size(); }
    size_t boss_hazard_count() const { return boss_hazards_.size(); }
    // Players (and their companions) within `radius` of `at` an NPC's special may hit.
    std::vector<uint32_t> special_victims(uint32_t attacker, Vec3 at, double radius) const;
    // A humanoid's: its next shot within the special's Windup carries it
    // (each pellet, or its blow): harder, and its states where it lands.
    void arm_npc_special(uint32_t npc_entity, const NpcSpecial& special, int rank);
    // Whether a character or NPC has a special's state on it now (an
    // effect id: "npc:dizzy"); for tests and the population's choices.
    bool has_special_state(uint32_t entity, std::string_view effect_id) const;
    // Crowd control as an AI reads it (bug report 260): what keeps a bot,
    // an NPC, a companion or a creature from fighting now. `blind`: seconds
    // left of a blinding (a flashbang's, an NPC's Blind; `blind_for` its
    // whole length): it can't see to pick anyone out or aim. `stunned`:
    // seconds left staggered (a stun, a knockdown, a choke, a combo's third
    // hit): it can't attack. The population's creatures and outlaws and the
    // server's companions ask here; a bot reads its own blinding off its
    // effects (SpecialistSync), its stagger the server already holds it to.
    struct Impairment {
        double blind = 0;
        double blind_for = 0;
        double stunned = 0;
    };
    Impairment impairment(uint32_t entity) const;
    // Blinds a character or an NPC for `seconds` (a flashbang's, by
    // `source`): a player sees white and no HUD; a bot or an NPC can't see
    // (impairment). A character's effect is `id` and `name` (its
    // effect_resistance shortens it); an NPC's is npc:blind, refreshed and
    // never stacked. False if there's no one alive there to blind.
    bool blind(uint32_t entity, double seconds, uint32_t source, const std::string& id = "npc:blind",
               const std::string& name = "Blinded");
    // The fielded companion whose Taunt an NPC is under (docs/COMPANIONS.md,
    // 3): it turns on that companion while it lasts (0: none). The
    // population's creatures and outlaws ask.
    uint32_t taunted_by(uint32_t npc_entity) const;
    // `profession`: the one it's for (an assist's, KillAssist::profession);
    // empty, the weapon held now (credit_profession). `content_level`: the
    // foe's (the level-gap rule, level_gap_xp; 0 none). Returns what the kill's
    // profession was actually paid (the level gap, perks and Studious in;
    // the weapon's, or a routed kill's total; 0 if none): the number a kill
    // notice quotes (bug report 226), the one the floating text shows.
    int64_t award_xp(uint32_t entity, int64_t xp, const std::string& profession = {}, int content_level = 0);
    // docs/COMPANIONS.md, 1: a kill toward the Mks of the companions `entity`
    // has out (an enemy of `enemy_level`; `weight` 1, or a boss's units).
    void award_companion_kill(uint32_t entity, int enemy_level, double weight = 1);
    // A queued battle's units toward the Mk of the companion (datapad id)
    // a player's loadout took into it: theirs at once if they're here, else
    // their saved datapad.
    void award_companion_battle(const std::string& name, uint64_t record, double units);
    void award_credits(uint32_t entity, int64_t credits);
    void set_corpse_loot(uint32_t npc_entity, uint32_t owner_entity, const std::string& name, Vec3 position,
                         std::vector<net::LootItemEntry> items);
    void clear_corpse_loot(uint32_t npc_entity);
    // A corpse's loot outlasts its body: when the body goes (hidden, or the
    // creature back alive: a respawn on time takes the body, not what's on
    // it), what's left stays where it fell, under an id of its own (a group's
    // open roll on it goes with that id, never to the entity's next corpse),
    // until corpse_loot_seconds after the kill.
    void detach_corpse_loot(uint32_t npc_entity);
    static constexpr double corpse_loot_seconds = 300.0;
    size_t corpse_loot_count() const { return corpse_loots_.size(); }
    // Whether a body still has loot on it (bug report 231): its body stays
    // drawn while it does, the loot's lifetime (corpse_loot_seconds) the one
    // clock for both.
    bool npc_has_loot(uint32_t npc_entity) const;
    // Groups (groups.h; server_groups.cpp). Who shares a kill: its killer
    // and their group's members on this server within group_share_range of
    // it (the killer first), by entity; the killer alone if ungrouped.
    std::vector<uint32_t> kill_party(uint32_t killer, Vec3 at) const;
    // A kill's loot, `party` (kill_party's) sharing it: alone, the
    // killer's corpse; grouped, the corpse goes to whose turn it is
    // (GroupRoster::next_looter) and each piece of gear of a grade Standard
    // or better (shown_grade) goes to a Need/Greed/Pass roll among them,
    // loot_roll_seconds long, its winner given it wherever they are.
    void drop_loot(uint32_t npc_entity, const std::vector<uint32_t>& party, const std::string& name, Vec3 position,
                   std::vector<net::LootItemEntry> items);
    static constexpr double group_share_range = 100.0;
    static constexpr double loot_roll_seconds = 60.0;
    size_t loot_roll_count() const { return loot_rolls_.size(); }
    const std::shared_ptr<GroupRoster>& group_roster() const { return groups_; }
    void set_pvp_enabled(bool enabled) { config_.pvp_enabled = enabled; }
    // The planet's mission band (galaxy.ini MissionBand, docs/XP_BALANCE.md
    // 4.4): a mission here is set at the paying profession's level clamped into it.
    void set_mission_band(int low, int high) { mission_band_ = {std::max(1, low), std::max(low, high)}; }
    int mission_level(int level) const { return std::clamp(level, mission_band_.first, mission_band_.second); }
    void set_cloning_facility(Vec3 position) { cloning_facility_ = position; }
    // Stage 13: every town's cloning facilities (name, position); the dead
    // are cloned at the nearest to where they fell (unless bound elsewhere).
    void set_cloning_facilities(std::vector<std::pair<std::string, Vec3>> facilities) {
        cloning_facilities_ = std::move(facilities);
    }
    // T9: the hub's zones (MapZone), and the one a point is in (nullptr: none).
    void set_zones(std::vector<MapZone> zones) { zones_ = std::move(zones); }
    // docs/DUNGEONS.md, E4: the planet's [gate]s, into the world's collision too.
    void set_gates(std::vector<MapGate> gates);
    const MapZone* zone_at(Vec3 p) const;
    // A planet's towns, for city reputation: a quest earns its giver's
    // nearest town's, a mission its target's (a profession terminal's job: its terminal's)
    // (docs/CRAFTING.md, City quartermasters).
    struct TownArea {
        std::string id;    // its file's stem (town_reputation_key)
        std::string name;
        Vec3 center;
        double radius = 400;
    };
    void set_towns(std::vector<TownArea> towns) { towns_ = std::move(towns); }
    // The town nearest a point (by its edge); nullptr if there are none.
    const TownArea* town_at(Vec3 at) const;
    // Stage 13: more service points (another planet's starports, as
    // "travel_offworld": Detail "<planet>|<fare>"), for clients joining after.
    // (Before cities' civic services: those come and go, and go to clients
    // with the structures, not in Welcome.)
    void add_vendors(std::vector<net::Vendor> vendors) {
        vendors_.insert(vendors_.begin() + std::ptrdiff_t(town_vendors_), vendors.begin(), vendors.end());
        town_vendors_ += vendors.size();
    }
    // Every service point: the towns', then cities' civic buildings' (H8b).
    const std::vector<net::Vendor>& vendors() const { return vendors_; }
    const std::vector<net::Vendor>& civic_services() const { return civic_services_; }
    // Stage 13: the next time `name` joins, they're put there (off a
    // starship from another planet) instead of where they were saved. A
    // height below -1e8: on the ground there.
    void expect_arrival(const std::string& name, Vec3 position) { arrivals_[name] = position; }
    // A player paid for a ticket to another planet's starport (a
    // "travel_offworld" service by that name): the galaxy sends them there.
    std::function<void(uint32_t entity, const std::string& destination)> on_offworld_travel;
    // A rescue beacon used, bound to a starport on another planet (admin
    // report 275): the galaxy sends them to `starport` on `planet`; false if
    // it can't (no such planet or starport), and they stay.
    std::function<bool(uint32_t entity, const std::string& planet, const std::string& starport)> on_beacon_travel;
    // The starports' ground (StarportArea: load_starport_areas, from the
    // galaxy), where the rescue beacon's Bind Here works.
    void set_starports(std::vector<StarportArea> areas) { starports_ = std::move(areas); }
    const std::vector<StarportArea>& starports() const { return starports_; }
    // Where someone arriving at starport `name` (a "starport" service's) is
    // set down (travel_set_down at its first terminal); nullopt: no such starport here.
    std::optional<Vec3> starport_arrival(const std::string& name, uint32_t slot) const;
    // A character saved on another planet (its location) joined: true if
    // the galaxy is sending them there (they keep that location meanwhile).
    std::function<bool(uint32_t entity, const std::string& location)> on_wrong_planet;
    const ItemCatalog* catalog() const { return config_.catalog; }
    void steer_npc(uint32_t entity, const MoveInput& input);
    std::vector<uint32_t> npcs() const;
    // Stage 12 (server_specialists.cpp): the specialist roster, a player's
    // kit and datapad, their fielded companion, and what's in the field.
    const SpecialistBook* specialist_book() const { return config_.specialists; }
    // The chat this server's players say things on (shared, or its own).
    const std::shared_ptr<ChatChannel>& chat_channel() const { return chat_; }
    // Its emotes (a hub's, given once its file's read).
    const std::shared_ptr<const Socials>& socials() const { return config_.socials; }
    void set_socials(std::shared_ptr<const Socials> socials) { config_.socials = std::move(socials); }

    // Player structures (docs/HOUSING.md; server_structures.cpp). Standing
    // ones are in the world (apply_structures) and sent to every player
    // (StructureSync).
    // Setting the book also brings back the planet's saved structures (its
    // store's StructureStore, config planet).
    void set_structure_book(std::shared_ptr<const StructureBook> book);
    const std::shared_ptr<const StructureBook>& structure_book() const { return config_.structures; }
    // Player cities (docs/HOUSING.md, Part 6; server_cities.cpp): this
    // planet's, brought back with its structures (set_structure_book), under
    // game/structures/cities.ini's rules (its defaults until they're set).
    void set_city_rules(std::shared_ptr<const CityRules> rules);
    const CityRules& city_rules() const { return *city_rules_; }
    const std::vector<City>& cities() const { return cities_; }
    // The city whose limits hold a point (the nearest hall's, if two
    // meet), or nullptr.
    const City* city_at(Vec3 at) const;
    // A player city's War Terminals (docs/HOUSING.md, Civic structures):
    // each decor War Terminal (Terminal = war) in a building of a city that's
    // a Township or more, as a town's War Terminal (every queue, ground and
    // space), named for its city.
    std::vector<net::Recruiter> city_war_terminals() const;
    // A player city's mission terminal (decor whose Terminal is mission or
    // mission_<kind>, its city a Village or more): where it stands, and the
    // index in mission_terminals_ of the nearest town's terminal of its kind,
    // whose work it offers (docs/HOUSING.md, Civic structures). Or why not.
    struct CityMissionTerminal {
        Vec3 position;
        std::string name;   // its item's ("Mission Terminal")
        std::string kind;   // general, artisan, ...
        size_t mirror = 0;  // the town's, in mission_terminals_
        std::string why;    // "": usable
    };
    CityMissionTerminal city_mission_terminal(uint64_t structure, uint64_t piece) const;
    // H8f: the specialization `id` where it works at `at` (the city there
    // has it, at its specialization rank); null where it doesn't.
    const CitySpecialization* specialization_at(Vec3 at, std::string_view id) const;
    // Its citizens: the owners of houses and guild halls standing within
    // its limits who declared one their residence (names, sorted).
    std::vector<std::string> city_citizens(const City& city) const;
    // H8b: the city a civic building (not a hall) belongs to: the one whose
    // hall is nearest, within the largest limits (cities' never meet); and
    // why its city doesn't support it now ("" if it does: its own mayor's,
    // within the limits, the rank it needs, not over the limit).
    const City* civic_city(const PlacedStructure& s) const;
    std::string civic_problem(const PlacedStructure& s) const;
    const std::vector<PlacedStructure>& structures() const { return structures_; }
    // Where players may not put a structure near, besides the towns
    // (set_towns) and travel points (set_vendors): lairs, camps (the hub's).
    void set_placement_keepouts(std::vector<PlacementKeepout> keepouts) { keepouts_ = std::move(keepouts); }
    // Where hostile NPCs live (every lair's and camp's spot and reach: the
    // hub's), so a profession terminal's jobs can keep players' audiences,
    // and the like, clear of them (an Entertainer's gig: bug report 182).
    void set_hostile_groups(std::vector<PlacementKeepout> groups) { hostile_groups_ = std::move(groups); }
    // Every keepout placement checks: those, the towns', the travel points',
    // and the wilds' people, terminals, services, workbenches, gates, zones and
    // quest goals (site_keepouts).
    std::vector<PlacementKeepout> placement_keepouts() const;
    // An admin's: places a structure of a type (its StructureBook index) at
    // `at`, turned `quarter` quarter turns, on the ground there, which it
    // flattens; nobody's, and no rules but room. Returns its id, or 0 and
    // why not in `refusal`.
    uint64_t place_structure(int type, Vec3 at, int quarter, std::string* refusal = nullptr);
    // A town's own structure (a battle town's shuttleport, docs/CITY_BATTLES.md):
    // a structure of type `type_id` standing at `placement`, public, nobody's,
    // never saved or packed up (the hub puts it up at each start), and its
    // service (a shuttleport's travel terminal, named "<town> Shuttleport",
    // its Detail the town) among the towns' own. Returns its id, or 0 and why
    // not in `refusal`.
    uint64_t add_town_structure(const std::string& type_id, const Placement& placement, const std::string& town,
                                std::string* refusal = nullptr);
    // Where a town structure of `type_id` may stand, nearest `wanted` (game
    // space) and within `reach` m of it: on rings 6 m apart, each of its four
    // quarter turns, the first spot whose ground is dry and even (as a
    // player's structure's), clear of other structures, the town's own
    // buildings and walls (sampled over its ground every 3 m), the world's
    // landing pads, and `clear_of` (centres and radii). Where no ground in
    // reach is that even, the evenest that's otherwise open, up to
    // town_structure_max_rise (meters), at the height halfway up it.
    static constexpr double town_structure_max_rise = 10;
    std::optional<Placement> town_structure_spot(const std::string& type_id, Vec3 wanted, double reach,
                                                 const std::vector<std::pair<Vec3, double>>& clear_of = {}) const;
    // Where a shuttle to a travel point sets a traveller down: beside its stop
    // (a shuttleport structure's Arrival, off its walled pad), on the same
    // floor, spread out a little by `slot` (0..11) where there's room.
    Vec3 travel_set_down(const net::Vendor& to, const MoveParams& move, uint32_t slot) const;
    // Takes a structure away. An owned one is packed up: its deed goes back
    // to its owner (docs/HOUSING.md, Maintenance: nothing is destroyed).
    bool remove_structure(uint64_t id);
    // The time structures keep (unix seconds; the system clock unless set):
    // tests move it on to finish a construction site or run upkeep.
    void set_unix_clock(std::function<int64_t()> clock) { unix_clock_ = std::move(clock); }
    // The area whose ground or walls structures changed since the last call,
    // if any: what routes over it worked out (a hub's NavGrid) are stale.
    std::optional<Heightfield::Area> take_structure_changes();
    // Decor (docs/HOUSING.md, Part 2; server_decor.cpp): a structure's placed
    // pieces and the items kept in its containers, and its decor's revision.
    std::vector<StructureItem> structure_items(uint64_t structure) const;
    uint16_t decor_rev(uint64_t structure) const;
    // Installations (docs/HOUSING.md, Part 4; server_installations.cpp):
    // every harvester and generator here worked out to now (each owner's
    // grid: run_installations), a structure standing here, and the planet's
    // name.
    void run_installations_now();
    PlacedStructure* find_structure(uint64_t id);
    const std::string& planet_name() const { return config_.planet; }
    // Every planet's server in this process (the galaxy's, this one
    // included): structure terminals reach structures on all of them.
    // Unset: only this one.
    std::function<std::vector<GameServer*>()> galaxy_servers;
    // The galaxy's instances' servers (docs/DUNGEONS.md), for the
    // one-character rule (playing_on_account). Unset: none.
    std::function<std::vector<GameServer*>()> galaxy_instances;
    // Planet control (docs/PLANET_CONTROL.md; server_planet_control.cpp):
    // who holds this planet (the last side to win a city battle here; kept
    // in the store as world state), handing it to `side` (saved, announced),
    // and every planet's holder, the galaxy's (each planet's server's
    // planet_hold). Unset: this planet's alone. Its holders' players get the
    // planets' buffs in the open world and instances, never in a match.
    PlanetHold planet_hold();
    void hold_planet(int side);
    // An admin's /citybattle hold <side> (1-4, a name, or none), for trying it.
    std::string hold_planet_command(const std::string& wanted);
    std::function<std::vector<PlanetHold>()> galaxy_control;
    // Vendors (docs/HOUSING.md, Part 7, H9; server_vendors.cpp): the stock of
    // this planet's selling vendors whose name, seller or vendor's name
    // matches `query` (listing_matches), as bazaar listings with their
    // vendor's place; and the vendors a character has out here.
    std::vector<BazaarListing> vendor_listings(std::string_view query) const;
    int vendors_owned(uint64_t character) const;
    // Puts resources into a character's Material Vault if they're on this
    // planet (true), as anything else that fills it does.
    bool give_materials_here(uint64_t character, const std::vector<MaterialStack>& materials);

    // Resources (docs/HOUSING.md, Part 3; server_resources.cpp): what's
    // extracted on this planet now: its spawns (with resource classes and a
    // planet), else the static ground ones; and the galaxy's spawn seed (the
    // store's extra "resource_seed", made at the first start).
    std::vector<const ResourceDef*> planet_resources() const;
    uint64_t resource_seed();
    // The planet's spawns again, by the clock (each update does it when one ends).
    void refresh_resource_spawns();
    const SpecialistState* specialist_state(uint32_t entity) const;
    std::optional<ActiveCompanion> companion_of(uint32_t owner) const;
    // Whether the hit being dealt now is a fielded companion's own (its
    // owner is credited with it): for on_npc_killed and on_match_kill to
    // tell its kills from its owner's (the balance simulator's).
    bool companion_striking() const { return companion_striking_; }
    size_t deployable_count() const { return deployables_.size(); }
    size_t hazard_count() const { return hazards_.size(); }
    // A bazaar terminal's listings, everyone's (they're saved with the world).
    // The galaxy's bazaar (kept by its first planet's server: bazaar_home).
    const std::vector<BazaarListing>& bazaar_listings();
    // Bounty marks (docs/PROFESSIONS.md, Bounty Hunter): the hub's population
    // spawns a job's outlaw and guards (their entities, the leader
    // first) and takes them away. Unset: lone outlaws without a gang's wits.
    std::function<std::vector<uint32_t>(const std::string& name, Vec3 at, int tier, int guards)> on_spawn_mark;
    // A faction terminal's destroy mission (docs/PROFESSIONS.md): a squad of
    // `faction`'s troopers ("imperial", "rebel", "republic", "separatist"), its leader first, retired
    // as marks are. Unset: plain troopers without a camp's wits.
    std::function<std::vector<uint32_t>(const std::string& faction, Vec3 at, int tier, int count)> on_spawn_squad;
    std::function<void(const std::vector<uint32_t>& entities)> on_retire_mark;
    // A Ranger's quarry (its entity; 0: none to make): the population's, as
    // marks are, and retired the same way; an elite of `level`, the hunt's
    // (the Ranger's level: bug report 170).
    std::function<uint32_t(const std::string& name, Vec3 at, int level)> on_spawn_quarry;
    // Bounties players have put up, outstanding (saved with the world).
    const std::vector<PostedBounty>& posted_bounties() const { return posted_; }
    // The field as a player sees it (what their snapshots carry).
    net::FieldState field_state_for(uint32_t entity) const;
    // Whether `entity` is hidden from `viewer` (cloaked, or in smoke, and an enemy).
    bool hidden_from(uint32_t viewer, uint32_t entity) const;
    // Whether a player is cloaked (creatures and outlaws don't pick them as targets).
    bool cloaked(uint32_t entity) const;
    // Stage 13: takes an NPC out of the world for good (a companion dismissed).
    void remove_npc(uint32_t entity);
    // Where the players in the world are (alive or dead, not waiting to spawn).
    std::vector<Vec3> player_positions() const;

    // City battles (docs/CITY_BATTLES.md, server_city_battle.cpp): one in
    // the open world at a time, which its hub starts and takes down. While
    // it's on, everyone in its area fights on a side (pvp.h) and its
    // services are closed; its result goes to on_city_battle_event.
    // `ships`: a big town's capital ships (Part 6), lifted from its
    // setup's placements: solid in the world while it's on, each a hangar
    // its side spawns in (city_hangar_spawn) with summon pads.
    void start_city_battle(CityBattleSetup setup, std::vector<CityShip> ships = {});
    // A player faction city as its battles see it (docs/CITY_BATTLES.md
    // Part 7): its id, name, side (pvp.h), hall's position, limits (m) and
    // its standing command posts (within its rank's limit), each a position
    // and yaw. A sanctuary, a city with no side or one not yet standing is
    // none.
    struct PlayerCityBattleSite {
        uint64_t city = 0;
        std::string name;
        int side = -1;
        Vec3 center;
        double radius = 0;
        std::vector<std::pair<Vec3, double>> posts;
        double stronghold = 0;  // a Stronghold's reinforcements more (0.5: half again; 0: none)
    };
    std::vector<PlayerCityBattleSite> player_city_battle_sites() const;
    const CityBattle* city_battle() const { return city_battle_ ? &*city_battle_ : nullptr; }
    // A player's character's captures in the city battle on now (0: none, or
    // no battle): posts taken or neutralized in it (admin requests 381 and 382).
    uint16_t city_captures(uint64_t character) const {
        const auto it = city_captures_.find(character);
        return it == city_captures_.end() ? uint16_t(0) : it->second;
    }
    std::span<const CityShip> city_ships() const { return city_ships_; }
    std::span<const float> city_doors() const { return city_doors_; }  // bug report 96: how open, 0..1
    // Their parts as the battle has them (C9: systems, shields), or null.
    const CityFleet* city_fleet() const { return city_fleet_ ? &*city_fleet_ : nullptr; }
    // A hit of `amount` from `attacker` on part `index` of them, as a shot's
    // (a script's, a test's): the same rules, and what it sets off.
    void city_part_hit(size_t index, double amount, uint32_t attacker);
    // An admin's `/citybattle sink <side>` (a side's number, 1-4, or the
    // start of its name): its ship's shields and systems destroyed, as
    // though shot down. Says what it did.
    std::string sink_city_ship(const std::string& side, uint32_t admin);
    // An admin's `/citybattle out <side>` (bug report 88, for trying it):
    // the side's reinforcements gone, so it's knocked out (and its ship
    // with it). Says what it did.
    std::string knock_out_city_side(const std::string& side);
    // An admin's `/citybattle cancel` (the End key, with a confirmation):
    // the battle called off, ended with no winner as an abandoned one is
    // (its results shown, then the hub takes it down; the next in the next
    // half hour's slot). Everyone on the planet is told. Says what it did.
    std::string cancel_city_battle();
    // Over and its result shown (CityBattle::finished): the hub takes it down.
    void end_city_battle();
    // The next one (bug report 24), as the hub has picked it: its town
    // (empty: none), area and wall time (unix seconds), sent to everyone.
    void set_next_city_battle(const std::string& town, Vec3 center, double area_radius, int64_t starts_at);
    // Whether services at `at` are closed (inside a city battle's area, from
    // its announcement to its end).
    bool war_zone(Vec3 at) const { return city_battle_ && city_battle_->setup().in_area(at); }
    // Players on this server (not bots; in the world).
    size_t player_count() const;
    // A city battle's bots (docs/CITY_BATTLES.md, C4): the hub's, joining
    // with bot_ticket under these names. Each comes with no character (none
    // saved), flagged for its side's battle, at its side's respawn point,
    // and is never put on another side. Cleared when their battle's over.
    // `home` (a player city's villager, docs/CITY_BATTLES.md Part 7): where
    // it first comes in, outside its house; its figure standing in the
    // house is hidden from then until the bots are cleared.
    void add_city_bot(const std::string& name, int side, std::optional<Vec3> home = std::nullopt);
    void clear_city_bots();
    // A player city's villagers as its battle's defenders (Part 7, P3):
    // each one's name, roster bot (null if the stock roster has none by
    // that name) and the spot outside its house, toward the city's middle,
    // it comes in at.
    struct CityDefender {
        std::string name;
        const BotProfileEntry* bot = nullptr;
        Vec3 home;
    };
    std::vector<CityDefender> city_defenders(uint64_t city) const;
    // Seconds a client has fought alive in this city battle (its rewards
    // take 120); 0 for none such.
    double city_fought_seconds(uint32_t entity) const;
    // Players (not bots) within `margin` m of a city battle's area, or
    // within its reach (city_battle_reach): its bots play only while there
    // are some.
    size_t players_near_city_battle(double margin) const;
    // How far from a city battle's middle, on the ground, a fighter stays in
    // it at any height (city_reach_past_ships); 0 with none.
    double city_battle_reach() const;
    // A connected character's PvP flag (pvp.h); null if not connected.
    const PvpFlag* pvp_flag_of(uint32_t entity) const;
    // The wall clock (unix seconds; ServerConfig::wall_clock if set): city battles' schedule.
    int64_t wall_time() const { return wall_now(); }
    // Whether `a` may hurt player `b` outside a match (pvp_allowed), for tests and tools.
    bool may_hurt(uint32_t a, uint32_t b) const { return pvp_allowed(a, b); }
    // Whether a player watches a city battle as a spectator (bug report 43).
    bool spectating(uint32_t entity) const {
        const Client* c = find(entity);
        return c != nullptr && c->spectating;
    }
    std::function<void(const CityBattleEvent&)> on_city_battle_event;
    // An admin's /citybattle [town]: the hub starts one now; what to tell them.
    std::function<std::string(const std::string& town)> on_city_battle_request;
    // Whether an NPC there is simulated (a player is within npc_sim_radius,
    // as of the last tick; always in a match). Steering one that isn't is wasted.
    bool npc_awake_at(Vec3 position) const;
    // Whether a player in the world is within `radius` of there, as of the last tick.
    bool player_near(Vec3 position, double radius) const { return player_grid_.any_near(position, radius); }
    // What ticks have cost since the last call, and starts a new window.
    ServerPerf take_perf(double now);
    const ServerConfig& config() const { return config_; }

    std::function<void(const std::string&)> log;
    std::function<void(uint32_t npc_entity, uint32_t killer_entity)> on_npc_killed;
    // Each hit on an NPC, as it lands (after its mitigation): by whom (a
    // companion's is its owner's, `companion` set). The balance simulator's.
    std::function<void(uint32_t npc_entity, uint32_t attacker, double amount, bool companion)> on_npc_damaged;
    // What a creature or bandit counts as for quests (the hub's population
    // knows): for using a quest's item on one. Empty type: not one.
    std::function<KillTags(uint32_t npc_entity)> kill_tags_of;
    // An NPC's kill experience (the hub's population), the most its hits can
    // teach a player's armor in a life (docs/XP_BALANCE.md 4.3). Unset or 0:
    // a level-appropriate kill's (level_unit_xp of its level).
    std::function<int64_t(uint32_t npc_entity)> npc_kill_xp;
    // What a creature's body gives when harvested (the hub's population:
    // its type's Meat, Hide, Bone; docs/MATERIALS.md). Unset or empty: wild
    // meat, leathery hide and animal bones.
    std::function<std::vector<BodyResource>(uint32_t npc_entity)> npc_body;
    // Springs a quest's ambush (the hub's population: WorldPopulation::
    // spawn_ambush): `count` of creature or bandit type `type` round `at`
    // (`on_spot`: at it, a person turning on the player), after player
    // `target`. Their entities. on_retire_mark takes them back.
    std::function<std::vector<uint32_t>(const std::string& type, int count, Vec3 at, uint32_t target, bool on_spot)>
        on_spawn_ambush;
    // Rolls a loot table (the hub's, LootTableSet::roll and settle_loot) for
    // a container (MapGate::loot_table), as a foe of `level` would drop it.
    std::function<RolledLoot(const std::string& table, int level)> on_roll_loot;
    // Instances (docs/DUNGEONS.md, E1; the Galaxy's). A quest step with an
    // Instance was done: send the player there (false: it can't; the step's
    // to be done again). An instance's exit was used: take them out. A trip
    // offer (offer_trip) was answered.
    std::function<bool(uint32_t entity, const std::string& instance)> on_enter_instance;
    std::function<void(uint32_t entity)> on_leave_instance;
    std::function<void(uint32_t entity, uint32_t trip, bool accepted)> on_trip_answer;
    // Asks a player to come along on trip `trip` (an id of the caller's)
    // with `from`, to `where`, for `seconds` (their group window's prompt).
    void offer_trip(uint32_t entity, uint32_t trip, const std::string& from, const std::string& where,
                    double seconds);
    // A player's entity, by name; nullopt if they're not here.
    std::optional<uint32_t> entity_named(const std::string& name) const;
    // Who a player is, as the server checked when they joined: their account
    // (0: none) and whether it's an admin's. Their join token's, or the
    // ticket's their hub gave them for a battle.
    struct Credentials {
        uint64_t account = 0;
        bool admin = false;
    };
    // A connected player's (nullopt: no such player). A hub puts them on the
    // ticket it sends them to a battle with.
    std::optional<Credentials> credentials_of(uint32_t entity) const;
    // Let in by `admit`: their team (-1: the smaller one), and who they are
    // (the hub's ticket's, never what the client says).
    struct Admission {
        int team = -1;
        Credentials credentials;
    };
    // Decides who may join, given the team they ask for (-1: any;
    // natives_team: a native, a bot), or nullopt to refuse. Its servers take
    // no join token: who a player is comes from here. Unset: anyone, on the
    // smaller team (natives on theirs, while there's room).
    std::function<std::optional<Admission>(const std::string& name, uint64_t ticket, int team)> admit;
    // One character at a time per account (no multiboxing): the name of a
    // player of `account` other than `name` on this server or in its hub's
    // battles (playing_in_battles); "" if none, or for account 0.
    std::string playing_on_account(uint64_t account, const std::string& name) const;
    // Set by a hub: the same, in its battles.
    std::function<std::string(uint64_t account, const std::string& name)> playing_in_battles;
    // The ticket the hub's in-process bots join with (0: none). Their inputs
    // come in bursts when their thread is slow (one long route holds up all
    // of them): a bot's are played one a tick (a player's catch up), every
    // tick it's alive. With none waiting it moves on its last one (for a
    // second at most, then stands); a few may wait, so one is at hand when
    // the next comes a little late, and the oldest of more than that are
    // dropped (ServerPerf counts these).
    uint64_t bot_ticket = 0;
    // Seats for those bots (BotSeat; none: they play over their links
    // alone, as above). One that sat down is sent no snapshots: each tick's
    // is put in its seat as built, and each tick it's moved with the
    // controls it holds there then (or on as it was going, while it hasn't
    // thought since the tick before: counted as carried, and stood). None
    // of its inputs waits, comes late or is dropped.
    std::shared_ptr<BotSeats> bot_seats;
    // Whether a player who joined is one of the chat's (online on it, saying
    // things): unset, everyone who joined with an account (or anyone, with
    // no accounts: a solo game, a test); a battle's, its ticketed players
    // (not its bots).
    std::function<bool(const std::string& name)> chat_member;
    std::function<void(uint32_t entity, const std::string& name)> on_join;
    // A player standing at a war terminal asked to queue for a side (-1: leave).
    // Stage 11: `mode` is the core::GameMode asked for (or
    // net::QueueRequest::any_mode), `terminal` the net::Recruiter::Kind of
    // the terminal it stands at (ground, space or both).
    // `battlefield`: an admin's pick of where the next battle is fought
    // (net::QueueRequest::battlefield; anyone else's arrives empty).
    std::function<void(uint32_t entity, int team, uint8_t mode, uint8_t terminal, const std::string& battlefield)>
        on_queue;
    // A match just ended.
    std::function<void(const MatchResult&)> on_match_ended;
    // A soldier died in this match (the balance simulator's --detail: where
    // battles are lost, and to what). `attacker` 0: no one (a fall, the
    // sea, out of bounds); the victim itself: its own blast.
    struct MatchKill {
        uint32_t victim = 0, attacker = 0;
        int victim_team = -1, attacker_team = -1;
        Vec3 victim_at{}, attacker_at{};  // game space
        std::string weapon;               // the attacker's weapon's name, "vehicle:<class>" from one, or empty
        std::string victim_vehicle;       // the class it died in (a seat of), or empty
    };
    std::function<void(const MatchKill&)> on_match_kill;
    // A player in this match asked to go back to the hub that sent them (the
    // pause menu's Leave Match). Unset: a match no hub runs; nothing happens.
    std::function<void(uint32_t entity)> on_leave_match;
    // A player leaving a match before it ends (Leave Match, quitting, timing
    // out), with how they did so far (kills, captures, profession xp earned)
    // and the ammo they had left (-1: none of that class): what the hub keeps
    // of it, as it does for those there at the end (MatchResult).
    std::function<void(const PlayerResult& player)> on_left_match;
    // Each second of a live match, every player's figures so far (as
    // on_left_match has them): a hub pays what they've earned since as they
    // go (bug report 76). Unset: only at the end.
    std::function<void(const PlayerResult& player)> on_match_progress;
    // A player's bug report, stamped with who and where: kept, returning its
    // id (0: refused; -1: nowhere to keep it, only logged). Unset: the store keeps it (none: only logged). A hub
    // sets it on its battles, which have no store, to keep them in its own.
    std::function<int64_t(const BugReport& report)> on_bug_report;
    // A player's report on another player, stamped and with the evidence: as
    // on_bug_report (0: refused, -1: kept later or only logged).
    std::function<int64_t(const PlayerReport& report)> on_player_report;

private:
    // What a character's triggered perks remember (server_perks.cpp).
    struct PerkState {
        double last_kill = -1e9;   // perk_clock() of its last kill (Chain Breach)
        double last_hit = -1e9;    // ...and of its last hit (Rhythm)
        double last_hurt = 0;      // ...and when it was last hurt (Untouchable)
        uint32_t last_target = 0;  // what it last hit
        bool second_chance_used = false;  // this life
        DamageType resist_type = DamageType::laser;  // Adaptive Plating's
        double riposte_until = -1e9;  // after a parry (Riposte), its next hit before this crits
        uint32_t combo_target = 0;    // melee hits in a row on one target (Teras Kasi Master)
        int combo_count = 0;
        double combo_time = -1e9;
        double charge_ready = 0;      // a shoulder charge can stagger again from this time
        double tool_xp_at = -1e9;     // a Tactician's gadget last earned for its use (tactician_use_every)
        double repair_xp_owed = 0;    // a fusion cutter's experience mended and not yet paid (whole points go)
        // Weapon signatures' (docs/WEAPONS.md, Signatures).
        int held = -1;          // the slot it had in hand last tick (-1: just spawned)
        bool drawn = false;     // it drew that since, and hasn't fired it yet (Quick Draw)
        int streak = 0;         // hits in a row on `last_target` within a burst (Focused Burst)
        struct Opening {
            double first = -1e9;  // when it opened on this target...
            double last = -1e9;   // ...last hit it...
            double hurt = -1e9;   // ...and was last hurt by it
        };
        std::map<uint32_t, Opening> openings;  // kept only with an opening perk (Shoots First)
    };

    // A quest's ambush under way (QuestEffects::ambushes): its waves to
    // come, those spawned, and when the last fell (its dead lie a while,
    // to be looted, before they're taken away).
    struct AmbushRun {
        std::string quest_id;
        QuestAmbush ambush;
        int waves_left = 0;
        Vec3 at;
        double started = 0;
        double cleared_at = -1;
        std::vector<uint32_t> entities;
        // A quest person who turned into this (QuestStep::turns): hidden
        // from the player while it lasts.
        uint32_t hidden_npc = 0;
    };
    // A quest escort's person (QuestStepKind::escort), out in the world for
    // the player whose step it is (docs/THEMEPARKS.md, T1): waiting at the
    // step's start, then following them.
    struct EscortRun {
        std::string quest_id;
        int step = -1;
        uint32_t entity = 0;     // their NPC (0: not out: killed or left, back soon)
        double left_since = -1;  // since when the player's been out of reach (escort_leash)
        double respawn_at = 0;   // when they stand at the start again
    };

    struct Client {
        net::Endpoint endpoint;
        std::string name;
        uint32_t entity = 0;
        PersistentId character = 0;  // 0 without a store
        uint64_t account = 0;        // with --auth: the account it joined as (in a battle: its hub's ticket's)
        Species species = Species::human;
        Gender gender = Gender::male;
        std::string location = "Mos Eisley";
        std::string appearance = "{}";
        MoveState state;
        // Its body (body.h): where its shots leave from and what hits it, by
        // the bodysuit it wears or its species and height. Set each tick
        // (GameServer::body_of) from its appearance and its loadout's worn models.
        BodySize body;
        double health = 0;
        Life life = Life::alive;
        uint32_t respawn_tick = 0;
        // Where it died: where it comes back from (its body may be thrown
        // on from there by the blast that killed it: bug report 80), and when.
        Vec3 died_at;
        uint32_t died_tick = 0;
        bool held_for_reinforcements = false;  // told their side's reinforcements are all in the field
        uint8_t spawn_count = 0;
        int team = -1;
        size_t loadout = 0;          // index into the team's loadouts (in a match)
        CharacterStats stats;        // with the loadout's gear
        std::optional<net::SpawnRequest> wants_spawn;
        double outside = 0;  // seconds out of bounds
        double fallen = 0;   // seconds fallen out of the world (World::fallen_out): rescued at fall_rescue_time
        // Wedged in the world (admin report 282; GameServer::update_unstuck):
        // whether its last input asked to move, the seconds it has asked
        // without getting anywhere from `stuck_at`, and an /unstuck's seconds
        // left (-1: none asked) from where it was asked.
        bool pushing = false;
        double pushing_still = 0;
        Vec3 stuck_at;
        double unstuck_wait = -1;
        Vec3 unstuck_from;
        // Falls (fall_damage.h; GameServer::fall_watch, land): the spawn it
        // was last seen in (another since: moved, so the fall it's in isn't
        // its own), where it last stood, and whether its landing is spared
        // (a jump pack's hop, a move, a vehicle left).
        uint8_t fall_spawn = 0;
        Vec3 fall_from;
        bool fall_safe = false;
        int remote_chair = -1;
        uint16_t kills = 0, deaths = 0, captures = 0;
        // In a match, toward taking part (took_part): seconds alive, assists,
        // and health taken off the other side.
        double match_alive_seconds = 0;
        uint16_t match_assists = 0;
        double match_damage = 0;
        std::map<std::string, uint16_t> weapon_kills;  // in a match: kills by weapon name (telemetry)
        std::deque<std::pair<uint32_t, Vec3>> history;  // recent positions, for rewinding
        uint32_t last_input = 0;  // newest simulated input
        std::deque<MoveInput> queue;
        // Packed snapshots: the newest snapshot the client says it holds, and
        // the encoded snapshots recently sent it (the baselines to pack against).
        uint32_t snapshot_ack = 0;
        std::deque<std::pair<uint32_t, std::vector<uint8_t>>> sent_snapshots;
        double last_heard = 0;
        // The chat: its lines up to chat_acked arrived, chat_sent the newest
        // sent at chat_sync_tick (sent again until acknowledged); when it last
        // said something, and how many lines it may say at once (refilling).
        uint32_t chat_acked = 0;
        uint32_t chat_sent = 0;
        uint32_t chat_sync_tick = 0;
        double chat_allowance = chat_burst;
        double chat_said_at = 0;
        bool chat_present = false;  // counted on the channel (arrive()d)
        double bug_reported_at = -1e9;  // its last bug report (one a minute)
        double player_reported_at = -1e9;  // its last report on a player (one a minute)
        // Its bug report's screenshot coming in (bug report 40): the token
        // its parts carry, its size, the file it's kept as, what's come so
        // far and since when; and the last one kept (its final part again,
        // its acknowledgement lost: acknowledged again).
        uint32_t shot_token = 0;
        uint32_t shot_size = 0;
        std::string shot_name;
        std::vector<uint8_t> shot;
        double shot_started = 0;
        uint32_t shot_kept_token = 0;
        // Or a screenshot for the website (F11): its note (where it was
        // taken), written beside it once it's kept; and the last one's time.
        bool shot_site = false;
        std::string shot_note;
        double site_shot_at = -1e9;
        net::PlayerStatus status;
        std::optional<net::Transfer> transfer;  // sent every tick until it leaves
        uint32_t transfer_tick = 0;            // dropped then if it hasn't left
        int64_t credits = 0;
        int64_t faction_points = 0;
        int64_t experience = 0;
        std::map<std::string, int64_t> reputation;
        std::vector<ItemInstance> items;
        std::vector<CharacterLoadout> char_loadouts;
        // Ships (docs/SHIPS.md): the saved ship loadouts (a hub's), the
        // resolved ones (a match's, from its hub), the ship last summoned
        // (0: none) and when the next may be.
        std::vector<ShipLoadout> ship_loadouts;
        std::vector<ShipSpec> ships;
        uint32_t summoned_ship = 0;
        double summon_ready_at = 0;
        double last_hurt_at = -1e9;  // perk_clock() of the last damage taken (in_combat)
        // Health enemies took (not their own hurt, an ally's or a fall's) that
        // no heal has given back yet: what a revive teaches from. (A heal
        // teaches for whatever it restores since bug report 246, 2026-12-23;
        // docs/XP_BALANCE.md, Doctor.)
        double enemy_hurt = 0;
        std::vector<Loadout> custom_loadouts;
        std::vector<std::string> worn_per_loadout;
        uint32_t inventory_rev = 0;
        uint32_t acked_inventory_rev = 0;
        uint32_t last_sync_tick = 0;
        int switching_to = -1;
        double switch_remaining = 0.0;
        uint32_t switch_from_input = 0;  // the first input held still for it (MoveInput::sequence)
        std::vector<QuestProgress> quests;
        uint32_t quest_rev = 0;
        uint32_t acked_quest_rev = 0;
        uint32_t quest_sync_tick = 0;
        uint32_t quest_inventory_rev = 0;  // the inventory revision quests last looked at
        uint8_t quest_war_sides = 0;  // best_war_sides when the quest log last heard (a faction quartermaster step's waypoint)
        uint32_t settled_quest_rev = 0;    // the journal revision collections last settled (QuestBook::settle)
        std::optional<Vec3> quest_from;    // where quests last looked for the player (race checkpoints)
        // Where the player was when each running quest clock started, by
        // quest id: its TimeoutAmbush springs only if they're still near it
        // (not on someone who died and respawned in town). Not saved: after
        // a relog the timeout has no ambush.
        std::map<std::string, Vec3> quest_clock_at;
        // Creatures and bandits a quest's item was used on, by quest id and
        // step ("id#step"): each counts once.
        std::map<std::string, std::set<uint32_t>> quest_applied;
        std::vector<AmbushRun> ambushes;  // quest ambushes sprung on this player
        std::vector<EscortRun> escorts;   // quest escorts' people out for this player
        std::vector<uint32_t> hidden_npcs;  // quest people who turned on this player (AmbushRun::hidden_npc)
        // The quest steps they and their group here are on (gate_open's), as of a tick.
        mutable std::vector<std::pair<std::string, int>> gate_steps;
        mutable uint32_t gate_steps_tick = UINT32_MAX;
        std::vector<std::string> offers;   // quest ids the last giver or terminal offered
        std::string offer_source;
        std::string offer_note;  // the last giver offered nothing: why
        uint16_t offer_serial = 0;
        // The last terminal's offers pay this much more, taken (a player
        // city's mission terminal, its city an Improved Job Market: 0.15).
        double offer_bonus = 0;
        // A profession terminal's jobs: those taken (each in `quests`, as
        // job_quest_id), and the last terminal's offered (in `offers`).
        std::vector<Job> jobs;
        std::vector<Job> job_offers;
        // Each profession terminal's offers in this job_offer_window: which
        // terminal, the window, the jobs not taken and its note.
        struct JobWindow {
            size_t terminal = 0;
            uint64_t window = 0;
            std::vector<Job> jobs;
            std::string note;
        };
        std::vector<JobWindow> job_windows;
        int64_t bounty_flag_since = 0;  // when they last opened to bounty hunters (wall_now; saved)
        // The taken ones are saved with the character (job_extra, bug report
        // 199) once they've been restored on joining (never before: an empty
        // list mustn't overwrite them); what was saved last.
        bool jobs_loaded = false;
        mutable std::string saved_jobs;
        std::vector<net::QuestComm> comms;  // the latest few comm messages (QuestSync::comms)
        uint32_t comm_serial = 0;
        uint32_t notice_tick = UINT32_MAX;  // when the notice was last set
        bool use_held = false;              // the use button, last input
        // Effective use (docs/XP_BALANCE.md 4.5): when each ability last paid
        // for each target (perk_clock(): fresh_use), and what each detection
        // found last (pay_found).
        std::map<std::pair<std::string, uint32_t>, double> use_paid;
        std::map<std::string, std::vector<uint32_t>> found_last;
        // A space battle's targeting (server_targeting.cpp): the ship it has
        // locked as its target (0: none); the one its missiles (slot
        // `missile_slot`) are locking on and how far along (0..1: 1 locked);
        // where its guns aimed last.
        uint32_t target = 0;
        uint32_t missile_target = 0;
        int missile_slot = -1;
        double missile_lock = 0;
        Vec3 target_aim{0, 0, -1};
        bool bot = false;                   // the hub's in-process bot (bot_ticket)
        bool bot_ticketed = false;          // joined with bot_ticket (from anywhere): may take a seat
        // An admin: their join token says so (in a battle: their hub's
        // ticket), or (no accounts: a server on someone's own machine) anyone
        // but bots.
        bool admin = false;
        // A Game Master character (docs/GM.md): an admin's, made as one
        // (extra "gm"). It can't die, buys from NPC vendors for nothing, and
        // is marked over its head. Out in the world only (not in matches).
        bool gm = false;
        uint32_t acked_structures_rev = 0;  // StructureSync's
        uint32_t structures_sync_tick = 0;
        // The structures whose doors are shut to them (locked_to), as of
        // structures_rev_ locks_rev: walls only they meet (MoveParams).
        std::vector<uint64_t> locked_structures;
        uint32_t locks_rev = 0;
        // The last DecorReply and ContainerSync, sent again for a repeated serial.
        std::optional<net::DecorReply> decor_reply;
        std::optional<net::ContainerSync> container_reply;
        std::optional<net::VendorSync> vendor_reply;  // (H9) likewise
        std::optional<net::CityQuestSync> city_quest_reply;  // (H12) likewise
        double resources_asked = -1.0;  // its last ResourceRequest answered (server time)
        std::shared_ptr<BotSeat> seat;      // its seat, once it sat down (bot_seats)
        uint32_t seat_serial = 0;           // the seat's input_serial as of the last tick
        uint32_t bot_silent = 0;            // ticks in a row it was moved on without an input of its own
        MoveInput bot_last;                 // its last input
        std::vector<ProfessionProgress> professions;
        uint32_t profession_rev = 0;
        uint32_t acked_profession_rev = 0;
        uint32_t profession_sync_tick = 0;
        mutable bool professions_dirty = false;  // not saved since it last changed
        std::map<std::string, int64_t> battle_profession_xp;  // in a match: for the hub to save
        std::map<std::string, double> armor_xp;  // toward each armor profession's next point, from hits taken
        // A battle's armor experience this life, held until it hits an enemy
        // (docs/XP_BALANCE.md 4.3: feeding deaths teaches nothing).
        std::map<std::string, double> armor_pending;
        bool life_hit_enemy = false;
        // What each enemy has taught this life's armor out in the world, and
        // the life of that enemy's spawn: at most its kill experience (4.3).
        struct ArmorLesson {
            uint8_t life = 0;
            double taught = 0;
        };
        std::map<uint32_t, ArmorLesson> armor_lessons;
        AssistTally assists;  // in a match: who has hurt it this life (assists.h, bug report 165)
        double shield = 0;
        double shield_recharge_timer = 0;
        double shield_disrupt_timer = 0;
        double secondary_recharge_timer = 0;  // toward the next tactical charge (tactical_recharge_seconds)
        double ammo_sync_timer = 0;
        int synced_std_ammo = -1;
        int synced_hvy_ammo = -1;
        // In a match: given free standard rounds (top_up_battle_ammo), so
        // their own stack is spent (player_result reports none left).
        bool free_std_ammo = false;
        std::vector<MaterialStack> materials;
        std::vector<RecipePreset> presets;
        std::vector<std::string> blueprints;  // `Blueprint = yes` schematics learned (CraftingSync)
        // When each item last taught dyeing (perk_clock seconds): once an hour
        // each (dye_xp_every), and only when its colors change (docs/XP_BALANCE.md).
        std::unordered_map<uint64_t, double> dye_xp_at;
        uint32_t crafting_rev = 0;
        uint32_t acked_crafting_rev = 0;
        uint32_t crafting_sync_tick = 0;
        double extract_started = -1.0;  // when the extraction under way began; < 0: none
        Vec3 extract_from;              // where it began (you must stay there)
        ResourceCategory extract_category = ResourceCategory::mineral;
        std::string extract_resource;   // the one pinned on their scanner; empty: the best here
        bool has_extracted = false;
        Vec3 last_extract_site;         // where the last one finished
        // The last hour's hand extractions (perk_clock), where and what kind,
        // for the ground tiring (extract_site_factor).
        struct Extraction {
            Vec3 at;
            ResourceCategory category = ResourceCategory::mineral;
            double when = 0;
        };
        std::vector<Extraction> extractions;
        // What they did last that the characters near them see
        // (net::FieldAction): its id, what or where at, until when it shows
        // (one under way shows while it lasts), and a count of them.
        std::string action;
        uint32_t action_target = 0;
        Vec3 action_at;
        double action_until = -1;
        uint8_t action_serial = 0;
        int64_t bank_credits = 0;
        std::vector<ItemInstance> bank_items;  // ids are the bank's own
        uint64_t next_bank_id = 1;
        std::optional<Vec3> bound;      // where their clone is kept (cloning terminals), else the hub's facility
        // H8g: the city they're within (0 none) and its name, told when it
        // changes ("Entering ...", "Leaving ..."); not until first looked.
        uint64_t city_here = 0;
        std::string city_here_name;
        bool city_looked = false;
        std::string zone_here;  // T9: the MapZone they're in ("" none), told when it changes
        // The rescue beacon's starport (the "beacon_starport" extra), and the
        // starport they stand in ("" none), sent in InventorySync (admin report 275).
        BeaconBind beacon;
        std::string beacon_here;
        double zone_damage_clock = 0;  // seconds in a zone's Damage since its last hurt
        // PvP (docs/CITY_BATTLES.md, Part 1): their flag (the "pvp_flag"
        // extra), loaded as they join the world. In a city battle: the side
        // they fight on (-1: not a fighter), when they must have picked one
        // by (server time; < 0: not asked), and since when they've fought.
        PvpFlag pvp;
        int battle_side = -1;
        double pick_deadline = -1;
        double fought_since = -1;
        double fought_seconds = 0;
        // Knocked out of the city battle (bug report 43): the side they were
        // out with (-1: not), and whether they're in its area as a spectator
        // (seen by no fighter, hurting and hurt by nothing). Each tick's.
        int city_out = -1;
        bool spectating = false;
        net::SlotSpin slot_spin;        // their last Lugjack spin (InventorySync)
        double next_slot_spin = 0;      // when they may spin again (slot_spin_interval)
        net::RouletteSpin roulette_spin;  // their last Jubilee Wheel spin (InventorySync)
        double next_roulette_spin = 0;    // when they may spin again (roulette_spin_interval)
        // Their lifetime records at the Lugjacks and the wheels (bug reports
        // 196 and 236), the "slots_lifetime" and "roulette_lifetime" extras:
        // the spins' lifetime fields show their plays, staked and paid.
        GambleRecord slots_record, roulette_record;
        // Sabacc (server_sabacc.cpp): the table they sit at, their side deck
        // (item def ids, kept as the "sabacc_deck" extra), the stake they wait
        // for a player at, their match, what the table last told them, and
        // the SabaccSync of it all.
        std::string sabacc_table;
        std::vector<std::string> sabacc_deck;
        bool sabacc_deck_loaded = false;
        int64_t sabacc_seek = 0;
        uint32_t sabacc_game = 0;
        std::string sabacc_note;
        uint32_t sabacc_rev = 0;
        uint32_t acked_sabacc_rev = 0;
        uint32_t sabacc_sync_tick = 0;
        // The arcade cabinets (server_arcade.cpp): their last play's number
        // and seed, the cabinet it was paid for at, the game itself (none
        // once it's over), when it began, and the ArcadeSync of it all.
        uint32_t arcade_game = 0;
        uint64_t arcade_seed = 0;
        std::string arcade_cabinet;
        std::optional<Brickbreaker> arcade_play;
        double arcade_since = 0;
        net::ArcadeSync arcade;
        uint32_t acked_arcade_rev = 0;
        uint32_t arcade_sync_tick = 0;
        // Their group, invite and loot rolls (server_groups.cpp): the
        // GroupSync last built for them, when, and its revision.
        net::GroupSync group;
        uint32_t group_built_tick = 0;
        uint64_t group_seen_rev = 0;  // the roster's and rolls' revisions it was built at
        uint32_t group_rev = 0;
        uint32_t acked_group_rev = 0;
        uint32_t group_sync_tick = 0;
        bool group_present = false;  // told the roster they're here
        // Their friends and ignores (server_social.cpp, docs/SOCIAL.md): the
        // SocialSync last built for them, when, and its revision.
        net::SocialSync social;
        uint32_t social_built_tick = 0;
        uint64_t social_seen_rev = 0;  // the roster's social revision it was built at
        uint32_t social_rev = 0;
        uint32_t acked_social_rev = 0;
        uint32_t social_sync_tick = 0;
        // A trip they're asked on (offer_trip): its id, who's going, where, until when.
        struct TripOffer {
            uint32_t id = 0;
            std::string from, where;
            double until = 0;
        };
        std::optional<TripOffer> trip;
        // Stage 13: what its last snapshot had (interest management), and
        // which entities' strings it has been sent (net::EntityState::has_static).
        std::set<uint32_t> seen_entities;
        struct SentStatic {
            uint32_t key = 0;
            uint32_t since = 0;      // tick the key was first sent
            uint32_t last_full = 0;  // tick the strings were last sent
        };
        std::map<uint32_t, SentStatic> sent_static;
        SpecialistState spec;  // Stage 12: kit, effects, datapad (server_specialists.cpp)
        PerkState perks;       // triggered perks' memory (server_perks.cpp)
        // Battlefront II's awards (server_awards.cpp): this life's medal
        // progress; in a match, its headshots, vehicles destroyed, points,
        // bests in one life and medals (PlayerResult's); and the character's
        // career (the "career" extra, CareerSync).
        AwardLife award_life;
        uint16_t headshots = 0, vehicles_destroyed = 0;
        int points = 0, best_life_points = 0, best_streak = 0;
        std::map<std::string, uint16_t> medals;
        Career career;
        uint32_t career_rev = 0;
        uint32_t acked_career_rev = 0;
        uint32_t career_sync_tick = 0;
    };

    void report_left_match(const Client& client);
    // Quest ambushes (server_quests.cpp): sprung, their waves sent on, and
    // taken back (cleared, expired, the player gone).
    void spring_ambush(Client& client, const std::string& quest_id, const QuestAmbush& ambush);
    void update_ambushes(Client& client);
    // A quest person turns on the player (QuestStep::turns): hidden from
    // them, and one of `type` where they stood.
    void turn_on(Client& client, const std::string& quest_id, const net::QuestNpc& npc, const std::string& type);
    void retire_ambushes(const Client& client);
    // Quest escorts (server_quests.cpp): their people put out at the step's
    // start, following the player once reached, and what befalls them.
    void update_escorts(Client& client);
    void spawn_escortee(EscortRun& run, const QuestStep& step);
    // How a player in this match has done so far, for the hub (MatchResult).
    PlayerResult player_result(const Client& client);
    // A soldier's own weapons' state: aboard a vehicle, what's stashed with
    // it (their state there is the vehicle's guns').
    CombatState soldier_combat(const Client& client);
    // That stash, to change: null on foot (their state's own is theirs then).
    CombatState* stashed_combat(const Client& client);
    // reset_loadout for a player's own weapons, wherever they are: aboard,
    // the stash, never the vehicle's guns.
    void reset_soldier_weapons(Client& client);
    // Where a vehicle or an NPC was at a tick, kept a second (`history`), so
    // a bolt is tested against it where its shooter saw it, as a player's is
    // (rewinding: bug report 19).
    struct PoseSample {
        uint32_t tick = 0;
        Vec3 position;
        float yaw = 0, pitch = 0, roll = 0;
    };
    // A vehicle in a match. Empty, it keeps its own state; driven, its
    // driver's state is its state (MoveState::vehicle), and the driver's
    // own weapons wait here.
    struct Vehicle {
        uint32_t id = 0;
        int cls = 0;     // an index into the battlefield's vehicles
        int spawn = -1;  // an index into its vehicle spawns
        int city_spawn = -1;  // a city battle's: an index into its vehicle spawns (docs/CITY_BATTLES.md, Part 4)
        bool city_ship = false;  // ...or a bot pilot's stock ship (Part 5): gone with the battle too
        int city_gun = -1;       // ...or a capital ship's gun (C9): an index into city_guns_
        int team = -1;
        MoveState state;
        double health = 0;
        uint32_t driver = 0;
        CombatState driver_combat;
        std::vector<uint32_t> gunners;            // per seat: who sits there (0: no one)
        std::vector<CombatState> gunner_combat;   // per seat: its gunner's own weapons, waiting
        uint32_t owner = 0;                       // in the world: who called it (only they ride it)
        double hull = 1;                          // ...its item's: damage it takes is times this (vehicle_hull_factor)
        double away = 0;        // seconds empty away from its spawn
        double fallen = 0;      // seconds fallen out of the world, empty (World::fallen_out)
        // A ship's shield (docs/SHIPS.md) and the seconds until it grows
        // back; a summoned ship's pad (an index into the hangar plan's).
        double shield = 0, shield_wait = 0;
        int pad = -1;
        double summoned_at = -1;  // when it was summoned, until it's flown off its pad (monitoring)
        double dead_for = -1;   // seconds since destroyed; -1 alive
        double auto_cooldown = 0;  // seconds until automated ship turret fires next
        uint8_t auto_shots = 0;    // its shots, round muzzle_cycle: the fire point each is drawn leaving
        // Stage 11: its tow cable on a walker (0: none), who fired it, the
        // bearing from the walker it was last at, how far round it's wound
        // (radians, signed) and for how long.
        uint32_t towing = 0;
        uint32_t tow_gunner = 0;
        double tow_bearing = 0, tow_wound = 0, tow_time = 0;
        std::deque<PoseSample> history;  // the last second's poses, for rewinding
    };
    struct RangeTarget {
        uint32_t entity = 0;
        std::string name;
        Vec3 home;
        Vec3 patrol_end;
        Vec3 position;
        double speed = 0;
        double phase = 0;
        double health = 400;
        double max_health = 400;
        double mitigation = 0;
        double respawn_time = 2.5;
        double respawn_timer = 0;
        bool alive = true;
    };
    // What a bolt carrying an NPC special leaves where it hits.
    struct BoltSpecial {
        NpcSpecial special;
        int rank = 1;
        double base = 0;  // the plain hit its damage over time is a share of
    };
    struct Npc {
        uint32_t entity = 0;
        std::string name;
        MoveState state;
        std::deque<PoseSample> history;  // the last second's poses, for rewinding
        MoveInput input;
        uint16_t look = 0;
        uint8_t pose = 0;
        uint8_t actor_kind = 1;
        bool passive = false;
        uint16_t colors = 0;
        uint8_t scale = 100;  // percent of its look's size (EntityState::scale)
        int level = 0;        // NpcCombatSpec::level (a companion's: its owner's, fight_level)
        bool elite = false;   // NpcCombatSpec::elite
        double radius = 0;  // 0: a person's
        double health = 100;
        double max_health = 100;
        double hit_radius = 0.45;
        double hit_height = 1.8;
        double hit_length = 0;  // nose to tail along its facing (a creature's), 0: round
        double hit_below = 0;   // NpcCombatSpec::hit_below
        double hit_lift = 0;    // NpcCombatSpec::hit_lift (a flier's)
        double mitigation = 0.0;
        double walk_speed = 4.0;
        double run_speed = 6.5;
        Life life = Life::alive;
        uint8_t spawn_count = 0;
        // Where it was put (added or respawned), on the ground there: where
        // it's brought back to if it falls out of the world (rescue_fallen).
        Vec3 home;
        double fallen = 0;  // seconds fallen out of the world (World::fallen_out)
        Vec3 died_at;       // where it died (its body thrown on from there: bug report 80)
        uint32_t died_tick = 0;
        Loadout loadout;
        std::string weapon_model;
        std::string anim_set;
        uint32_t last_attacker = 0;
        uint32_t last_damaged_tick = 0;
        AssistTally assists;  // the players who've hurt it this life (assists.h, bug report 165)
        bool hidden = false;
        bool surrenders = false;  // NpcCombatSpec::surrenders
        bool invulnerable = false;  // an encounter's shielded boss (set_npc_invulnerable)
        std::shared_ptr<const QuestGate> gate;  // a quest-only foe's (set_npc_gate)
        std::array<double, damage_type_count> taken{1, 1, 1, 1, 1, 1};  // NpcCombatSpec::taken
        double reflect = 0, reflect_until = 0;  // E3's buff: a share of harm sent back, till (perk_clock)
        double unhide_at = 0;                   // E3's cloak: seen again then (perk_clock; 0: not cloaked)
        // A humanoid's special riding on its next shot, until then
        // (arm_npc_special).
        std::shared_ptr<const BoltSpecial> armed;
        double armed_until = 0;
        double sprint_drain = 1;  // its sprint's energy drain times this (a companion's Fleet)
    };
    struct Bolt {
        uint32_t id = 0;
        uint32_t owner = 0;
        int team = -1;
        uint8_t weapon = 0;
        uint8_t muzzle = 0;  // which of its vehicle gun's fire points it's drawn leaving (Shot::muzzle)
        WeaponDef def;  // snapshot of the weapon's projectile and explosion
        Vec3 position;
        Vec3 velocity;
        double life = 0;     // seconds left (a grenade's fuse)
        double gravity = 0;  // m/s^2
        double rewind = 0;   // ticks: targets are tested this far in the past
        bool resting = false;  // a grenade that stopped bouncing
        bool touched = false;  // a grenade that's hit something (its timer may start then)
        // A beam (WeaponDef::beam_time) fired this tick: sent where it
        // leaves its gun in this tick's snapshot, so others draw it from
        // there; it moves from the next.
        bool fresh = false;
        // A placed mine or trap at rest: seconds until it's armed (or a
        // trap's next shot), and the shots its trap has left.
        double wait = 0;
        int shots_left = 0;
        double health = 0;  // a mine at rest: shot or blasted to nothing, it's destroyed (harmlessly)
        // Trainer perks': walls it can still bounce off and bodies it can
        // still go through (Ricochet, Piercing Round), what it last went
        // through, and whether it was fired aimed down the sights.
        int ricochets = 0;
        int pierces = 0;
        uint32_t passed = 0;
        bool aimed = false;
        bool crit = false;  // a sure critical hit (Quick Draw)
        uint32_t homing = 0;  // a missile's locked-on vehicle (its id; 0: none)
        bool visual = false;  // drawn only: a cone's streak, harming nothing
        bool from_vehicle = false;  // fired by a vehicle's gun
        // A city battle's spectator's (bug report 56): it flies, lands and
        // goes off as drawn (faint, for everyone), but hits nobody and
        // nothing, homes on nothing and lies down as no mine.
        bool ghost = false;
        // An NPC special it carries (a spit's, an armed shot's): its states
        // and splash where it hits (server_npc_specials.cpp).
        std::shared_ptr<const BoltSpecial> special;
        // Sent back by a lightsaber (docs/JEDI.md J3c): its owner and team
        // are the deflector's now, but it's still drawn as its shooter's.
        bool deflected = false;
        uint32_t look_owner = 0;
        uint8_t look_weapon = 0;
        uint32_t drawn_owner() const { return deflected ? look_owner : owner; }
        uint8_t drawn_weapon() const { return deflected ? look_weapon : weapon; }
    };

    struct Pickup {
        uint32_t id = 0;
        PickupKind kind = PickupKind::health_small;
        Vec3 position;
        double life = 0;  // seconds left
        uint32_t owner = 0;      // who put it down (a Supply Drop, a dispenser: 0, none)
        std::string profession;  // ...and the profession its taking pays
    };
    // What a kill is credited to (credit_).
    struct KillCredit {
        uint32_t owner = 0;
        std::string archetype;  // its weapon's ("": the one in hand)
        // A tactical's (grenade, mine, gadget): its profession's even while
        // its owner drives, where anything else is Pilot's.
        bool tactical = false;
        std::string profession;  // an ability's own, whatever's in hand ("": none)
    };
    struct Blast {
        Bolt bolt;
        Vec3 at;
        Vec3 normal{0, 1, 0};
        bool droid = false;
        int destructible = -1;  // a destroyed object's own explosion (its index)
        int vehicle = -1;       // a destroyed vehicle's (its class)
        // A wreck's, a destroyed object's or a droid's: whatever destroyed it.
        KillCredit credit{};
        // A shot's on a vehicle it struck (net::Explosion's): its id, and
        // where on it from its origin as it was judged hit (admin report 357).
        uint32_t on_vehicle = 0;
        Vec3 offset;
    };
    struct CorpseLoot {
        uint32_t npc_entity = 0;
        uint32_t owner_entity = 0;
        std::string name;
        Vec3 position;
        std::vector<net::LootItemEntry> items;
        bool harvested = false;
        double expires = 0;  // the clock (now_) it goes at
        net::Remains remains = net::Remains::none;  // (remains_of, as it fell)
    };

    void receive(double now);
    void handle(const net::Endpoint& from, const net::Datagram& datagram, double now);
    Client* join(const net::Endpoint& from, const net::Hello& hello);
    // Whether teams a and b don't fight (Battlefield::allied; without a
    // battlefield, the same team).
    bool allied(int a, int b) const;
    void save(std::span<const Client> clients);
    void step();
    void run_match();
    void fire(Client& shooter, const Shot& shot, double view_tick);
    // Battlefront II's weapons beyond bolts (server_gadgets.cpp).
    void fire_cone(Client& shooter, const Shot& shot, const WeaponDef& weapon, double rewind);
    // A fusion cutter's use: what it mends and how much. Returns the share
    // of a use's mending that went in (0: nothing to mend; a part of one
    // topping something off), its experience's measure (bug report 210).
    double fire_repair(Client& shooter, const Shot& shot, const WeaponDef& weapon);
    // Whether `shooter`'s fusion cutter may mend vehicle `v`: in a match,
    // one of its side's (or an ally's); in the open world, where no one has
    // a side (Client::team is -1), their own, a city battle's of their
    // battle side, or one whose rider (empty, owner) they couldn't fight.
    bool may_repair(const Client& shooter, const Vehicle& v) const;
    void release_gadget(Client& shooter, int slot, const WeaponDef& weapon);
    void sync_gadgets(Client& client);
    // `airborne_only`: fired from a flyer, only a craft in the air (airborne_craft).
    uint32_t missile_lock(const Client& shooter, Vec3 origin, Vec3 direction, double range,
                          bool airborne_only = false) const;
    // A starfighter's targeting (server_targeting.cpp), wherever it flies:
    // the starfighter a client pilots (else null), whether it may lock (and
    // its guns' assist hold) a vehicle (an enemy craft in the air only), and
    // its target and missile lock, kept each input.
    const VehicleClass* piloted_starfighter(const Client& client) const;
    bool targetable(const Client& client, const Vehicle& v) const;
    bool locks_over_time(const WeaponDef& weapon) const;
    void clear_targeting(Client& client);
    void handle_target_request(Client& client, const net::TargetRequest& request);
    void update_targeting(Client& client, const MoveInput& input, double dt);
    void assist_shot(const Client& shooter, const Shot& shot, const WeaponDef& weapon, double view_tick,
                     std::vector<Vec3>& directions) const;
    double incoming_missile(const Client& client) const;
    void steer_missile(Bolt& bolt, double dt) const;
    void advance_drone(Bolt& drone, double dt);
    void fire_npc(Npc& shooter, const Shot& shot);
    void advance_bolts();
    void advance_pickups();
    void drop_pickup(Vec3 at);
    double random_unit();
    // (`shield_factor`, `armor_factor`: the weapon's, against a Deflector
    // Shield and against armor, WeaponDef.)
    void damage(Client& victim, double raw, DamageType type, uint32_t attacker, double shield_disrupt = 0.0,
                double shield_factor = 1.0, double armor_factor = 1.0);
    void damage_npc(Npc& npc, double raw, DamageType type, uint32_t attacker);
    Npc* find_npc(uint32_t entity);
    const Npc* find_npc(uint32_t entity) const;
    void damage_powerup(size_t index, double amount, uint32_t attacker, std::vector<Blast>& blasts);
    void explode(const Blast& blast, std::vector<Blast>& blasts);
    void kill(Client& victim, uint32_t attacker, bool is_flyer = false);
    // A match's hurt toward an assist (assists.h, bug report 165): `amount`
    // of `victim`'s health (its shield's too) from `attacker`, a player or
    // bot of another side, with the profession it's hurting it with.
    void tally_assist(Client& victim, uint32_t attacker, double amount);
    // `by`, a city battle's player, fighting `victim`, another side's fighter:
    // its kills and assists teach as a match's (bug report 326).
    bool city_battle_foes(const Client& by, const Client& victim) const;
    uint32_t assist_window_ticks() const;
    void respawn(Client& client);
    // Where a character's clone is kept: their cloning terminal's, else the
    // nearest town's facility to `near` (its name in `facility`); nullopt
    // with neither.
    std::optional<Vec3> clone_bay(const Client& client, Vec3 near, std::string& facility) const;
    // A rescue beacon used: off to its bound starport (Mos Eisley's unless
    // bound elsewhere: admin report 275), on this planet or another, once
    // every rescue_beacon_cooldown (it isn't used up).
    void use_rescue_beacon(Client& client);
    // Bind Here: the rescue beacon bound to the starport they stand in.
    void bind_rescue_beacon(Client& client);
    // Where the clone bay (clone_bay) puts `client`: their slot beside it,
    // on the floor or ground there; nullopt with none (its name in `facility`).
    std::optional<Vec3> clone_bay_spot(const Client& client, Vec3 near, std::string& facility) const;
    // Fallen out of the world (World::fallen_out) for fall_rescue_time:
    // players and bots are brought back as from a death but with nothing a
    // death costs, counts or sets off (rescue_fallen), empty vehicles go,
    // not blown up, their spawns' next after the usual wait, and the
    // server's people and creatures are put back where they were put (Npc::
    // home), unhurt: no kill, no loot, nothing their spawner hears of.
    void rescue_fallen(double dt);
    void rescue_fallen(Client& client);
    // One wedged in the world's collision (admin report 282): /unstuck
    // (unstuck_command) moves them, after unstuck_delay s still and out of a
    // fight, to the nearest spot they walk on from (unstuck_spot), if they
    // can't walk unstuck_reach m; and anyone who keeps trying to move for
    // auto_unstuck_time s and gets nowhere (walk_reach under auto_unstuck_reach
    // m) is moved so at once. update_unstuck runs both every tick.
    void unstuck_command(Client& client);
    void update_unstuck(double dt);
    bool unstick(Client& client, double reach, double seconds);  // (walk_reach under `reach` m in `seconds`)
    // Falls (fall_damage.h), around each step of a client's simulation:
    // fall_watch before it, its speed going down if it's in the air on foot
    // (none on the ground, riding, or dead); land after it, with that, for a
    // step that landed: the fall's damage, if any, straight to health past
    // shields and armor, a kill by nobody (a match's assists still count)
    // if it was the last of it.
    std::optional<double> fall_watch(Client& client);
    void land(Client& client, double sinking, double dt);
    bool is_mobile_spawn(const Vehicle& vehicle, int team, const Battlefield& field,
                         std::span<const VehicleClass> classes) const;
    bool can_spawn_at(int team, size_t post) const;
    // Whether `client`'s side (a match's team, a city battle's side) already
    // has as many soldiers alive as reinforcements left: no one else may
    // spawn for it until one falls.
    bool reinforcements_fielded(const Client& client) const;
    // Holds `client` back for that (told once). Returns whether it did.
    bool hold_for_reinforcements(Client& client);
    void spawn_at_post(Client& client, size_t loadout, size_t post);
    void return_to_waiting(Client& client);
    void rebuild_client_loadouts(Client& client);
    // A saved loadout from the client (SaveLoadoutRequest), checked (owned,
    // usable, each item where it fits) and kept; the loadout in hand takes
    // it at once.
    void save_character_loadout(Client& client, CharacterLoadout clean);
    // ServiceRequest::copy_loadout: loadout `from`'s every slot (gear,
    // cosmetic override, Companion Slot) into loadout `to`, keeping `to`'s
    // name. Items are shared between loadouts, so the copy refers to the
    // same items; a loadout is never copied onto itself.
    void copy_character_loadout(Client& client, int64_t from, int64_t to);
    void scrub_item_from_loadouts(Client& client, uint64_t item_id);
    ItemInstance grant_stacked_item(Client& client, const ItemDef& def, int delta_qty,
                                    ItemGrade grade = ItemGrade::standard);
    // Bug report 189: a standard ammo stack (`item_id`, owned) into every
    // loadout whose Std Ammo slot is empty (or holds one no longer owned),
    // saved; whether any was.
    bool equip_standard_ammo(Client& client, uint64_t item_id);
    // The biggest plain standard stack carried, the same way (special cells
    // run dry); whether any slot took it.
    bool equip_plain_standard_ammo(Client& client);
    // Bug report 189: spawning into a queued or city battle with no standard
    // rounds left in the loadout in hand (and a gun that fires them):
    // free_battle_standard_ammo of them. A match's are its alone; a city
    // battle's are real, the plain stack's.
    void top_up_battle_ammo(Client& client);
    // BF2 ammo droid resupply (queued battles, city battles, capital ships):
    // recharges tacticals and grants +50 Standard Tibanna Cells per recharge
    // up to 200 Standard Tibanna Cells held.
    void resupply_at_droid(Client& client, double fraction);
    void sync_client_ammo(Client& client, bool flush_now);
    void send_inventory_sync(Client& client);
    // Vehicles (server_vehicles.cpp).
    std::span<const VehicleClass> vehicle_classes() const;
    void update_vehicles(double dt);
    // A city battle's vehicles (docs/CITY_BATTLES.md, Part 4): each post's
    // spawn gives its holder one; all of them gone with the battle.
    void update_city_vehicles(double dt);
    void clear_city_vehicles();
    // Its capital ships' guns (C9, step 2): each turret aboard stands while
    // its ship does, back its SpawnTime after it's destroyed.
    void update_city_guns(double dt);
    // Their bolts' owner: no one's, their side's (city_gun_owner + the side),
    // so pvp_allowed can tell whom they may hurt; -1 for any other.
    static constexpr uint32_t city_gun_owner = 0xEFFFFF00u;
    static int city_gun_side(uint32_t entity) {
        return entity >= city_gun_owner && entity < city_gun_owner + uint32_t(city_battle_sides) ? int(entity - city_gun_owner)
                                                                                                 : -1;
    }
    void use_vehicle(Client& client);
    void leave_vehicle(Client& client);
    Vehicle* vehicle_of(uint32_t driver);
    Vehicle* vehicle_gunned_by(uint32_t gunner);  // the one it sits in as a gunner
    // Stage 11: a tow-cable seat's shot: harpoons the nearest enemy AT-AT in
    // reach, if the snowspeeder flies.
    void fire_tow_cable(Client& gunner, const VehicleSeat& seat);
    // Winds each cable as its snowspeeder circles; trips the walker, or snaps.
    void update_tow_cables(double dt);
    // In the world: an owned vehicle item used: its vehicle called beside
    // its owner, or (called already) put away.
    void call_vehicle(Client& client, const ItemDef& def, const ItemInstance& item);
    // Ships (server_ships.cpp): a ship loadout saved (a hub's), a ship
    // summoned onto the pad its owner stands on (a space battle's: ship
    // loadout `which`, or a bot's flat ship, summon_stock_base + role), the
    // derived classes kept up and sent, a ship's shield taking a hit.
    void save_ship_loadout(Client& client, std::string_view encoded);
    // An item gone (sold, deleted, listed, traded): out of the ship loadouts too.
    void scrub_item_from_ship_loadouts(Client& client, uint64_t item_id);
    // In a ground or ship loadout (salvage, enhancements and orders leave it be).
    static bool item_in_any_loadout(const Client& client, uint64_t item_id);
    void summon_ship(Client& client, int64_t which);
    void summon_world_ship(Client& client, int64_t which);
    int derive_class(int base, const ShipMods& mods);
    void release_ship_classes();
    void put_ship_classes(net::Snapshot& snapshot);
    void put_next_city_battle(net::Snapshot& snapshot);
    void put_city_fleet(net::Snapshot& snapshot);
    double shield_vehicle(Vehicle& vehicle, double amount);
    // Monitoring (docs/SHIPS.md): each side's pilots once a second, and an
    // enemy ship system destroyed by `attacker` (its side's, by how).
    void sample_space(double dt);
    void count_space_system(int side, uint32_t attacker);
    // (`explosive`: a rocket's, a missile's or a blast's, which a Pilot's Flares stop.)
    void damage_vehicle(Vehicle& vehicle, double amount, uint32_t attacker, std::vector<Blast>& blasts,
                        bool explosive = false);
    net::VehicleState describe(const Vehicle& vehicle) const;
    // The vehicles near a player on foot at `at`, solid to them
    // (add_vehicle_blockers: landed ships and ground vehicles, not
    // destroyed), into `out`; none where vehicles_block says they aren't
    // (the owner, 2026-12-30: "lets handle speedersm tanks walkers bots and
    // creatures then", then "Outside towns only").
    void vehicle_blockers(Vec3 at, std::vector<MoveBlocker>& out, double margin = landed_blocker_margin) const;
    // Whether vehicles are solid to a player on foot at `at`
    // (vehicles_block_at): not in a town (towns_) or a player city
    // (city_marks_, as clients have them), unless the city battle on (not
    // ended) takes it in. Its client asks the same of the same circles.
    bool vehicles_block(Vec3 at) const;
    // Players on foot a vehicle on the move has come into, where vehicles
    // are solid to them, put aside of it (shove_out_of_blockers), never into
    // a wall; after update_vehicles. Not bots, NPCs or creatures (they walk
    // through vehicles).
    void shove_from_vehicles();
    // Professions (server_professions.cpp).
    std::string held_profession(const Client& client) const;   // the weapon in hand's
    // Whether a profession is open to the character: its Unlock quest done
    // (the Force's, docs/JEDI.md J4), or it has none.
    bool profession_open(const Client& client, const std::string& id) const;
    bool profession_open(std::span<const QuestProgress> quests, const std::string& id) const;
    // Quests that come over the comm by themselves once the character's
    // professions reach their levels (QuestDef::calls: the Force's call):
    // taken for them, once each (server_quests.cpp).
    void offer_called_quests(Client& client);
    // The Legacy's hand-offs a character missed (QuestBook::missed_hand_offs:
    // a Next added after they finished the quest before it, one held back for
    // combat level, a full journal): taken for them now, on joining and on
    // going up a level (admin report 296: no gaps).
    void resume_hand_offs(Client& client);
    // A character made on this join takes every NewCharacter = yes quest
    // (QuestDef::start: Getting Started's and the Legacy's first leads).
    void offer_starting_quests(Client& client);
    // A kill's (and its experience's): the weapon that dealt it, though
    // another's in hand by then (credit_: a Tactician's grenade or mine
    // going off, an auto-turret's shot, a burn one of them left, an ability's
    // strike, trap, cloud or power, the wreck any of them made), else the
    // weapon in hand's.
    std::string credit_profession(const Client& client) const;
    static bool tactical_archetype(std::string_view archetype);
    KillCredit credit_;
    // credit_ for as long as this lives, then what it was.
    struct CreditScope {
        KillCredit& now;
        KillCredit was;
        CreditScope(KillCredit& credit, KillCredit next) : now(credit), was(credit) { now = std::move(next); }
        ~CreditScope() { now = std::move(was); }
        CreditScope(const CreditScope&) = delete;
        CreditScope& operator=(const CreditScope&) = delete;
    };

    // `xp` as granted (docs/XP_BALANCE.md 4.1), before perks. `battle`: a
    // battle's reward, paid at the hub (its Studious was in the match's).
    // Returns what the profession got (0: none, or a match's, kept for the hub).
    // `content_level`: what it was for's level (a foe's, a quest's...), for the
    // level-gap rule (level_gap_xp, docs/XP_BALANCE.md 4.2); 0: none.
    int64_t earn_profession_xp(Client& client, const std::string& id, int64_t xp, bool battle = false,
                               int content_level = 0);
    // The experience ledger (docs/XP_BALANCE.md, Part 9 step 9): what's
    // paying now (XpLedgerEntry::source), set for a scope where experience
    // comes from (the innermost wins); "other" where none is.
    const char* xp_source_ = "other";
    struct XpSource {
        GameServer& server;
        const char* was;
        XpSource(GameServer& s, const char* source) : server(s), was(s.xp_source_) { s.xp_source_ = source; }
        ~XpSource() { server.xp_source_ = was; }
        XpSource(const XpSource&) = delete;
        XpSource& operator=(const XpSource&) = delete;
    };
    // Experience a character's professions got (perks in), by unix hour,
    // profession and the source now: kept till the next save writes it.
    std::map<std::tuple<PersistentId, int64_t, std::string, std::string>, int64_t> xp_ledger_;
    void ledger_xp(PersistentId character, const std::string& profession, int64_t xp);
    void flush_xp_ledger();
    // What `xp` for profession `id` comes to for a character with these
    // professions and quests, as earn_profession_xp gives it: its perks, the
    // `gain` (a Studious Inspiration's) and its gates (the licence, an Unlock
    // quest). Nullopt: it can't earn it. Both a player here and one away in a
    // battle (award_profession_xp: bug report 76) go by it.
    std::optional<int64_t> profession_xp_due(std::span<const ProfessionProgress> professions,
                                             std::span<const QuestProgress> quests, const std::string& id,
                                             int64_t xp, double gain) const;
    // A profession's level-up line (and the perks a trainer can teach now).
    static std::string level_up_line(const ProfessionDef& def, int before, int after);
    // Experience for what isn't one profession's: to the active loadout's routed professions.
    int64_t route_xp(Client& client, int64_t xp, bool battle = false, int content_level = 0);  // (what they got)
    // Bug report 129: `xp` just given to `profession`, a weapon's (a kill's,
    // a quest's or a mission's), with a companion out: half of it to the
    // companion's profession too (Creature Handler, Droid Operations).
    void companion_share_xp(Client& client, const std::string& profession, int64_t xp, int content_level = 0);
    void save_professions(Client& client);
    void send_profession_sync(Client& client);
    void apply_professions(const Client& client, const CharacterLoadout& cl, Loadout& loadout) const;
    // Crafting & gathering (server_crafting.cpp).
    void handle_gather_request(Client& client, const net::GatherRequest& request, double now);
    // What a body gives its harvester (a creature's to Foraging, a bandit's
    // to Salvaging), and the harvest missions it counts toward.
    void harvest_remains(Client& client, uint32_t npc_entity, const std::string& name, bool salvage);
    // A harvest mission's: what the vault holds of a type (docs/MATERIALS.md;
    // an old mission's resource id stands for its type), and taking that
    // many, the lowest quality first.
    int64_t held_of_type(const Client& client, const std::string& type) const;
    void take_of_type(Client& client, const std::string& type, int64_t amount);
    void update_extractions(double now);
    // An event for the client's quests (QuestBook::on_event): `detail` says
    // what it was about (a profession's id, an item's kind), for steps with a Detail.
    void quest_event(Client& client, const std::string& name, const std::string& detail = {});
    // A loadout saved: "equip" with what it holds (each weapon's and armor
    // piece's profession, "weapon", "armor", "shield"; "unarmored" without
    // armor), and "override" if it sets a look over its gear.
    void loadout_quest_events(Client& client, const CharacterLoadout& saved);
    std::string loadout_tags(const Client& client, const CharacterLoadout& saved) const;
    // Steps already done by what the character is: a learn step's perk known,
    // an equip step's gear worn. Run after the journal changes.
    void settle_quest_steps(Client& client);
    int settle_depth_ = 0;
    // A mission terminal's kind (general, artisan, scout, ...) by its name.
    std::string terminal_kind_of(const std::string& name) const;
    // Where an event step with no Position or Npc is done: the nearest place
    // that does it (a junk dealer for "sell", a trainer of its profession for
    // "learn", a bank for "bank", ...); none for one done anywhere ("equip").
    // Not one of the places in `done` (an EachPlace step's mask: bug report 239).
    std::optional<Vec3> event_place(const QuestStep& step, Vec3 from, int done = 0) const;
    // Service points (server_services.cpp): trainers, the bank, clinics and cloning terminals.
    void handle_service_request(Client& client, const net::ServiceRequest& request);
    // Sabacc at the casinos' tables (server_sabacc.cpp): a player's moves
    // (ServiceRequest::sabacc_*), the matches' clocks and the house's play
    // (each tick), and a player's SabaccSync.
    void handle_sabacc_request(Client& client, const net::ServiceRequest& request);
    void update_sabacc();
    void send_sabacc_sync(Client& client);
    // The arcade cabinets (server_arcade.cpp): their high scores and a play
    // paid for (ServiceRequest::arcade_*), a game's steps played over as
    // they come, its score put on the boards, and a player's ArcadeSync.
    void handle_arcade_request(Client& client, const net::ServiceRequest& request);
    void handle_arcade_input(Client& client, const net::ArcadeInput& input);
    void record_arcade_score(const Client& client);
    void finish_arcade_play(Client& client);
    void fill_arcade_boards(Client& client, const std::string& here);
    void send_arcade_sync(Client& client);
    // The cabinet in reach, the nearest; null if none. And its name in the
    // store and to the client: its planet and where it stands.
    const net::Vendor* arcade_near(const Client& client) const;
    std::string arcade_key(const net::Vendor& cabinet) const;
    // A city battle announced (docs/CITY_BATTLES.md, The area): whoever
    // stands at one of the town's terminals or people in its area is told
    // it's closed, and call_off_war_zone_sabacc.
    void close_town_services();
    // Every Sabacc match a player in a city battle's area sits in is called
    // off, its stakes handed back, and they're stood up from the table
    // (anyone waiting there too).
    void call_off_war_zone_sabacc();
    // A card played from the hand in a staked match: each of its emblems
    // pays FP and standing (sabacc_emblem_payout, tapering after the day's
    // first sabacc_emblem_full_day), said in one line, and its flourishes
    // show at the table (docs/SABACC.md, Emblems).
    void pay_sabacc_emblems(Client& client, const std::vector<std::string>& emblems);
    // ServiceRequest::lift: the lift the player stands in takes them a floor
    // up (direction > 0) or down.
    void handle_lift(Client& client, int64_t direction);
    void load_services_data(Client& client);
    // A saved character's professions with the perks they've learned (kept
    // in its extras, "perks:<id>"; the store's professions have only their
    // experience), for one not on here: their licences and xp perks count
    // (bug report 192). Empty without a store.
    std::vector<ProfessionProgress> stored_professions(uint64_t character) const;
    // What a character has learned of a profession, into its extras
    // (trained:, paid:, perks:, paid_perks:).
    void save_training(Client& client, const std::string& profession);
    // After learning or giving up: perks and abilities rebuilt.
    void training_changed(Client& client);
    // Whether a character holds a profession's licence (docs/PERKS.md); tells
    // them to see a trainer when not.
    bool require_licence(Client& client, const std::string& profession);
    // Gathering and crafting perks (docs/PERKS.md): a haul's size, an order's pay.
    int64_t gathered_amount(Client& client, const std::string& profession, int64_t base);
    int64_t order_pay(const Client& client, const std::string& profession, int64_t base) const;
    void save_bank(Client& client);
    const net::Vendor* service_near(const Client& client, const std::string& kind, const std::string& detail = "") const;
    int combat_level_of(const Client& client) const;
    // Who fights at what combat level in the open world: a player's, a
    // companion's owner's, an NPC's own; 0: none (no level difference).
    int fight_level(uint32_t entity) const;
    // Times the damage `attacker` deals `victim`: level_damage_factor of
    // their combat levels outside matches, and the combat level against NPCs
    // (combat_level_bonus: times the player's or companion's when it hits an
    // NPC, divided by it when an NPC hits it); 1 in a match, from nobody, to
    // oneself, or for anyone without a level.
    double level_factor(uint32_t attacker, uint32_t victim) const;
    // A levelled NPC: not a player, not a companion, with a level (wildlife,
    // outlaws, troops, mission foes; not a city battle's bots).
    bool levelled_npc(uint32_t entity) const;
    // What a levelled NPC's guns are times outside matches: world_growth of
    // its level past 10 (docs/OPEN_WORLD_SCALING.md: outlaws' guns grow as
    // creatures' bites do), so a high-level outlaw still hurts.
    double npc_gun_growth(const Npc& shooter) const;
    // What an NPC's ranged shot's damage is times here: the open world's
    // open_world_npc_ranged_damage_scale; 1 in a match and in an instance.
    double npc_ranged_scale() const { return conquest_ || config_.instance ? 1.0 : open_world_npc_ranged_damage_scale; }
    void set_npc_level(uint32_t entity, int level);
    void finish_extraction(Client& client, ResourceCategory category);
    // How long an extraction takes this character (a Surveyor's Quick Extraction: 4 s).
    double extract_time_for(const Client& client) const;
    // How far from the last extraction the next must be (a Surveyor's Close
    // Spacing, a Forager's Quick Hands for flora: 10 m).
    double extract_spacing_for(const Client& client, ResourceCategory category) const;
    void handle_craft_request(Client& client, const net::CraftRequest& request);
    // A craft worked out (docs/CRAFTING.md): what one craft of a schematic
    // makes from its materials at a mark and focus, with its crafter's level
    // and crafting perks now. A hand craft's, and a factory's at loading
    // (docs/HOUSING.md, H7). Its modules and station's grade come in
    // craft_odds, its json's last fields in craft_json.
    struct CraftPlan {
        const ItemDef* out_def = nullptr;
        std::string output_id;
        int level = 1;  // its crafter's, in its profession
        int mark = 0;
        bool graded = false;
        int focus = 0;
        std::map<std::string, int64_t> materials;  // one craft's
        double grade_bonus = 0;       // its perks' Experimentation (and a Vehicle Mechanic's)
        double exceptional_mult = 1;  // Masterwork
        double focus_scale = 1;       // Focused Experimentation
        int raise = 0;                // grades better (Shield Specialist, Test Pilot)
        bool pharmacologist = false;  // a module more
        double extra_chance = 0;      // one more of the same grade
        int unit_count = 1;           // each item's stack, when stacked
        bool stacked = false;         // ammunition, granted as a stack (grant_stacked_item)
        int copies = 1;               // items a craft makes (grenades pressed, portions, linings, a schematic's several)
        bool deed = false;
        std::string json = "{}";      // a deed's maker's marks
        bool couture = false;
        double simmer = 0, signature = 0;
        bool platter = false;         // a Banquet apron's meal (docs/TAILORING.md)
        bool reinforced = false;
        // Augment sockets (docs/AUGMENTS.md): whether it rolls them, and a
        // Socket Craft perk's chance of one more.
        bool sockets = false;
        double socket_extra = 0;
        // Its experience x this: the materials it takes over the same craft
        // at no focus, after rounding and Focused Experimentation's discount
        // (craft_xp_material_mult), so experience per material is the same at
        // any focus (docs/AUGMENTS.md, docs/XP_BALANCE.md's crafting rules).
        double focus_xp_mult = 1;
        // Who made it: every item it makes carries "crafter" (the character
        // id) for docs/XP_BALANCE.md's own-crafts rules.
        uint64_t crafter = 0;
    };
    // nullopt and why not: a level too low, a blueprint not learned, a mark
    // too high, a material that doesn't fit a slot. (`mark`:
    // net::CraftRequest::top_mark for the highest.)
    // (`at`: where it's crafted, for a city's specialization, H8f; the
    // crafter's own spot by default.)
    std::optional<CraftPlan> plan_craft(const Client& client, const SchematicDef& schematic,
                                        std::span<const std::string> resources, int mark, int focus,
                                        std::string& why, std::optional<Vec3> at = std::nullopt) const;
    CraftPreview craft_odds(const SchematicDef& schematic, const CraftPlan& plan,
                            std::span<const std::string> resources, int modules, double station_bonus) const;
    // (`sockets`: the augment sockets it rolled, docs/AUGMENTS.md.)
    std::string craft_json(const CraftPlan& plan, const std::string& mods, ItemGrade grade, int sockets = 0) const;
    // Fits an augment (a module item carried) into a carried item's socket
    // (docs/AUGMENTS.md): anywhere out of a fight, by anyone; one already in
    // that socket is destroyed.
    void fit_augment(Client& client, uint64_t item_id, uint64_t augment_id, int socket);
    // A droid's schematic crafted (docs/CRAFTING.md, Droids): its plan's
    // materials, and the droid module items in its bays (check_droid_modules),
    // assembled into one droid item carrying its record. One at a time.
    void craft_droid(Client& client, const SchematicDef& schematic, const CraftPlan& plan,
                     const net::CraftRequest& req);
    // A component's schematic crafted (docs/MATERIALS.md, Components): its
    // plan's materials, batch times, into OutputCount of the component a
    // craft, in the vault as a batch of its materials' quality.
    void craft_component(Client& client, const SchematicDef& schematic, const CraftPlan& plan,
                         const net::CraftRequest& req);
    void send_crafting_sync(Client& client);
    // Uses a blueprint (an item that `Teaches`): learns its schematics, keeps
    // them (character_extras "blueprints") and spends the item. False if it
    // isn't one.
    bool learn_blueprint(Client& client, const ItemDef& def, uint64_t item_id);
    // City reputation (docs/CRAFTING.md): `amount` more with a town, saved and
    // told to the player (`quiet`: told only if it changes their tier).
    void earn_town_reputation(Client& client, const TownArea& town, int64_t amount, bool quiet = false);
    // Any reputation (a town's, a guild faction's: `key`, called `name`):
    // `amount` more, saved and told (`quiet`: told only if it changes their tier).
    void earn_reputation(Client& client, const std::string& key, const std::string& name, int64_t amount,
                         bool quiet = false);
    // A quest's guild faction rewards (QuestReward::reputation, ranks).
    void grant_group_rewards(Client& client, const QuestReward& reward);
    // A quest reward's standing, ranks and blessing as the offer says them.
    std::vector<std::string> reward_standing_lines(const QuestReward& reward) const;
    // A token quartermaster's ware (docs/DUNGEONS.md, E5): its CostTokens
    // taken from the buyer's inventory, and its CostCredits.
    void buy_token_ware(Client& client, const net::Quartermaster& qm, const ItemDef& def);
    // A city quartermaster's sale: one of its town's blueprints, for credits
    // at the standing it needs.
    void buy_city_blueprint(Client& client, const net::Quartermaster& qm, const ItemDef& def);
    // Any quartermaster's finished gear (docs/CRAFTING.md, Finished gear): a
    // piece its blueprint `bp` teaches, Standard, at the buyer's Mk, for the
    // blueprint's currency at its standing.
    void buy_quartermaster_gear(Client& client, const net::Quartermaster& qm, const ItemDef& def, const ItemDef& bp);
    void save_materials(Client& client);
    // Quests (server_quests.cpp).
    void handle_quest_request(Client& client, const net::QuestRequest& request);
    // An apply step: the quest's item used on `target` (a quest person, a creature or a bandit).
    void handle_quest_apply(Client& client, const std::string& quest_id, uint32_t target);
    void apply_quests(Client& client, QuestEffects effects);
    void check_quest_positions();
    void send_quest_sync(Client& client);
    net::QuestInfo describe_quest(const Client& client, const QuestDef& def, const QuestProgress* progress) const;
    // The creatures and outlaws sent to a player, near them, that a step of
    // their quests wants, by its kind (FieldState::quest_prey; admin report 370).
    std::vector<uint32_t> quest_prey_near(const Client& client) const;
    std::string step_text(const QuestStep& step) const;
    std::string item_name(const std::string& def_id) const;
    int held_count(const Client& client, const std::string& def_id) const;
    void give_item(Client& client, const std::string& def_id, ItemGrade grade = ItemGrade::standard, int mark = 0);
    bool completed_quest(const Client& client, const std::string& quest_id) const;
    std::string quest_title(const std::string& quest_id) const;
    // (What it took, as they were: a city quest's go to its author.)
    std::vector<ItemInstance> take_items(Client& client, const std::string& def_id, int count);
    void save_economy(Client& client);
    // A faction mission's standing: faction points, `points` with the side
    // and half that off its enemy's (as a battle's rewards are), saved.
    // `reputation` at 0 or more: that much with the side instead (a city
    // battle's set amount, bug report 127).
    void earn_faction_standing(Client& client, const std::string& faction, int64_t points, int64_t reputation = -1);
    const Loadout& loadout_of(const Client& client) const;
    // Its body as it is now (Client::body is this, set each tick).
    BodySize body_of(const Client& client) const;
    net::EntityState describe(const Client& client) const;
    Vec3 spawn_point(uint32_t index) const;
    Vec3 position_at(const Client& client, double tick) const;
    // A vehicle's or an NPC's pose at `tick`, from its `history` (`now` when
    // the tick is the latest; bug report 19).
    static PoseSample pose_at(const std::deque<PoseSample>& history, const MoveState& now, double tick);
    // A rider in the open (VehicleClass::exposed_rider, its pilot's seat):
    // where their feet are, so shots and blasts find them; nullopt for anyone
    // else in a vehicle (it takes their hits) and anyone on foot.
    std::optional<Vec3> exposed_rider_feet(const Client& client) const;
    // Whether a blaster bolt hitting this character goes back at its
    // shooter: a lightsaber held in its combo's deflect stance, the bolt
    // coming within the stance's arc of ahead, energy left for it (docs/JEDI.md J3c).
    // The energy it costs if so.
    std::optional<double> saber_deflects(const Client& client, const Bolt& bolt) const;
    // A body in a vehicle shots can't reach (inside it, or not its pilot).
    bool shielded_by_vehicle(const Client& client) const {
        return client.state.vehicle >= 0 && !exposed_rider_feet(client);
    }
    // Where to aim at a character: an exposed rider's seat, else its feet
    // (as they stood at `tick`).
    Vec3 body_at(const Client& client, double tick) const {
        if (client.state.vehicle >= 0) {
            if (const auto feet = exposed_rider_feet(client)) return *feet;
        }
        return position_at(client, tick);
    }
    // (`shield_factor`: the weapon's ShieldScale, on what a capital ship's
    // shield takes of it: a fighter's lasers' 0.1 barely scratch one.)
    void damage_destructible(size_t index, double amount, uint32_t attacker, std::vector<Blast>& blasts,
                             double shield_factor = 1.0);
    // A city battle's ship's part (C9), as damage_destructible: only a
    // fighter of another side harms it, while the battle's live.
    void damage_city_part(size_t index, double amount, uint32_t attacker, std::vector<Blast>& blasts,
                          double shield_factor = 1.0);
    // What can be destroyed here: the match's battlefield's, or a city
    // battle's ships' (null: nothing); and whether part `index` stands.
    const Battlefield* destructible_field() const;
    bool destructible_standing(size_t index) const;
    void damage_target(RangeTarget& target, double raw, DamageType type, uint32_t attacker);
    // What a shot from a to b first meets: the world, or a shut door.
    std::optional<World::RayHit> shot_hit(Vec3 a, Vec3 b) const;
    void drop_silent(double now);
    void send(const net::Endpoint& to, const auto& message);
    Client* find(const net::Endpoint& endpoint);
    Client* find(uint32_t entity);
    const Client* find(uint32_t entity) const;
    void say(const std::string& text) const;
    // Stage 12 (server_specialists.cpp).
    void add_companion_looks();
    void handle_specialist_request(Client& client, const net::SpecialistRequest& request);
    void update_specialists(double dt);
    void send_specialist_sync(Client& client);
    void load_specialist_data(Client& client);
    void save_specialist_data(const Client& client) const;
    bool use_specialist_item(Client& client, const ItemDef& def, uint64_t item_id);
    bool spawn_at_beacon(Client& client, size_t loadout);
    void refresh_abilities(Client& client);
    void refresh_effect_gear(Client& client);
    bool use_ability(Client& client, const AbilityDef& ability, uint32_t target, Vec3 at);
    // Shows `client` doing `action` (net::FieldAction) to those near them.
    void show_action(Client& client, std::string action, uint32_t target, Vec3 at);
    // What `client` is seen doing now, if anything.
    std::optional<net::FieldAction> field_action(const Client& client) const;
    void finish_channel(Client& client);
    // A channel stopped short (the Cancel Action key, knocked away, death):
    // the remains it was salvaging or harvesting left to take again.
    void drop_channel(Client& client);
    // A wreck mission's salvaging done: its haul, and the mission complete.
    void finish_wreck(Client& client, uint64_t job);
    // A body's remains taken (a corpse_channel done): a droid's salvaged
    // (droid_channel) or a creature's harvested (creature_channel), its haul.
    void finish_corpse_harvest(Client& client, uint32_t corpse, bool salvage);
    // What an NPC's body leaves besides its loot (net::Remains): a droid's
    // (mechanical_look) Salvaging's, a creature's Foraging's, a humanoid's none.
    net::Remains remains_of(uint32_t npc_entity) const;
    // Whether an item counts toward a crafting order or supply run (its Mk and grade).
    bool order_counts(const Client& client, const Job& job, const ItemInstance& inst) const;
    // A Salvager's Treasure in the Trash: one salvage in 10 turns up a module.
    void salvage_treasure(Client& client);
    // An item carried broken down (net::GatherRequest::salvage_item), the
    // station and licence checked first. `haul` null: one item, told as it
    // goes. Else one of a "Salvage All Junk" (admin request 269): only junk
    // (salvage_junk) a quest doesn't want, refused quietly, its materials and
    // modules added to `haul` for one summary. Experience and everything
    // else as one at a time. Whether it was salvaged.
    struct SalvageHaul {
        std::vector<MaterialStack> materials;
        std::vector<std::string> modules;  // display names (a Tinkerer's)
        int salvaged = 0;
        bool floored = false;  // any at the floor (your own craft, or bought)
    };
    bool salvage_owned_item(Client& client, uint64_t item_id, SalvageHaul* haul);
    // Whether an unfinished quest still wants this item (a collect or deliver
    // step at or after the one it's on): "Salvage All Junk" leaves it.
    bool quest_wants_item(const Client& client, std::string_view def_id) const;
    void give_effect(Client& client, TimedEffect effect);
    // Inspiration (docs/PROFESSIONS.md): `gain` seconds of it from a
    // performer of this standing, built toward the listener's choice;
    // whether any was. Its effect kept in step with what's built.
    // (`added`: the seconds of Inspiration it gave them, 0 for a listener
    // whose is full: docs/XP_BALANCE.md, Entertainer.)
    bool inspire(Client& listener, const Client& performer, double gain, double* added = nullptr);
    // A Musician's instrument (docs/PROFESSIONS.md, Instruments): the one in
    // the active loadout's Instrument slot, else the first one carried;
    // nullptr if they have none (or aren't a Musician).
    const ItemDef* played_instrument(const Client& client) const;
    // How far a performer's audience is reached: a Musician's 20 m and their
    // instrument's AudienceRadius; a Dancer's performance_radius.
    double performer_radius(const Client& client) const;
    // Whether a perk the character knows in a profession Grants a flag.
    bool granted(const Client& client, std::string_view profession, std::string_view grant) const;
    // Whether the client's loadout wears a piece of trade garb with this
    // effect in its gear (Loadout::garb, docs/TAILORING.md).
    bool wears_garb(const Client& client, std::string_view garb) const;
    // Bounty Hunter (server_specialists.cpp): an ability's charges (Twin
    // Charges: 2 for the profession's level-25 button), marks spawned for
    // jobs and retired after, posted bounties, Bloodhound.
    int ability_charges(const Client& client, const AbilityDef& a) const;
    void update_bounties(double dt);
    // A hit's marks (Bloodhound, Spotter): from damage() and damage_npc().
    void specialist_hit(uint32_t attacker, uint32_t victim);
    void update_spawn_points();
    void post_bounty(Client& client, const std::string& target, int64_t amount);
    // Smuggler (server_specialists.cpp): a slice asked of a Smuggler, and their answer.
    void request_slice(Client& owner, uint64_t item_id, const std::string& slice, const std::string& smuggler);
    void answer_slice(Client& smuggler, uint64_t job, bool accept);
    // What a vendor pays: a quarter more to a Smuggler's Black Market (85),
    // 15% more to a Merchant's Appraiser (45).
    int64_t black_market(const Client& client, int64_t value) const;
    // What a vendor or quartermaster charges: 10% less to a Merchant's Haggler (25).
    int64_t haggled(const Client& client, int64_t price) const;
    // A vendor's trade (buying or selling `value`): Merchant experience.
    void vendor_trade_xp(Client& client, int64_t value);
    void load_posted_bounties();
    void save_posted_bounties();
    void refund_bounty(const PostedBounty& bounty, std::string_view why);
    int64_t posted_on(std::string_view target);
    int64_t wall_now() const;
    std::optional<Vec3> bounty_spot(Vec3 from);
    void sync_inspiration(Client& client);
    ProfessionStanding entertainer_standing(const Client& client) const;

    // Triggered perks (server_perks.cpp, docs/PERKS.md).
    double perk_clock() const;
    // In a fight: hurt, or landed a hit, in the last out_of_combat_delay s.
    bool in_combat(const Client& client) const;
    // A character's statistics with its active perks' on top (and Adaptive
    // Plating's resistance), for what the server works out: damage, knockback.
    CharacterStats active_stats(const Client& client) const;
    // A perk's at-once part: stamina, shield, heat, a reload, a recharge, a cloak.
    void perk_act(Client& client, const TriggeredPerk& perk, int slot);
    // A shot's damage before mitigation, as hit_damage, but a critical hit
    // where the shooter's perks make it one (Execution, or `crit`: a
    // riposte), and more from behind with a weapon that flanks (Flanker).
    double perk_shot_damage(const Client* shooter, int slot, const WeaponDef& weapon, double base, bool headshot,
                            double target_share, bool behind = false, bool crit = false);
    // What was hit, after its damage.
    struct PerkTarget {
        uint32_t entity = 0;
        Client* client = nullptr;
        Npc* npc = nullptr;
        double distance = 0;
        bool headshot = false;
        bool killed = false;
        bool aimed = false;  // by a shot fired aimed down the sights
    };
    // A character staggered for `seconds`, less its stagger_resist.
    void stagger(Client& client, double seconds);
    // A character thrown away from `from` at `speed` m/s, less its knockback resistance.
    void knock_back(Client& client, Vec3 from, double speed);
    // The Force (docs/JEDI.md, J5): which power an ability is (for its
    // events), if it's one; the enemies in a power's cone from `user`
    // toward `aim` (out to `range`, `arc` degrees across, in sight), nearest
    // first, at most `most` (0: all); and one thrown, away from the user or
    // (a pull) to their feet, and knocked down for `down` s.
    static std::optional<net::ForcePower> force_power_of(const AbilityDef& a);
    std::vector<uint32_t> force_cone(const Client& user, Vec3 aim, double range, double arc, int most) const;
    void force_shove(const Client& user, uint32_t victim, double speed, double down, bool pull);
    // A held power (Choke, Lightning: J5b) each tick, while its key's down
    // and the Force lasts; and its end (`why` told the user, if any).
    void update_held_power(Client& client, double dt);
    void end_held_power(Client& client, std::string_view why);
    // A thrown saber (J5c) each tick: out, back, hitting whom it passes; and
    // caught (or dropped with its user), back in hand.
    void update_saber_throw(Client& client, double dt);
    void end_saber_throw(Client& client);
    // A sprinting character's shoulder charge (a perk's: Shoulder Charge), each tick.
    void update_charge(Client& client);
    void perk_hit(Client& shooter, int slot, const PerkTarget& target);
    // What an opening shot (a signature's: Shoots First) does times its damage
    // to `target`: 1 for anyone who's hurt the shooter or it's hit lately.
    double opening_factor(Client* shooter, int slot, uint32_t target);
    // Whether this shot is the first since its weapon was drawn, and crits for
    // it (a signature's: Quick Draw). Spends the draw.
    bool take_draw(Client& shooter, int slot);
    // A direct hit on a vehicle, by its firer's weapon in `slot` (a signature's:
    // Bowl Over).
    void perk_vehicle_hit(uint32_t shooter, int slot, const Vehicle& vehicle);
    // Tells its client (and the HUD) a perk the server fired: CombatEvent::perk.
    void perk_fired(const Client& client, size_t index);
    void perk_kill(Client& killer, int slot, bool headshot);
    // Damage a character takes after mitigation, as its perks leave it; and
    // the hit's other triggers (hit_by, unhit).
    double perk_incoming(Client& victim, double amount, DamageType type, uint32_t attacker = 0);
    void perk_shield_broken(Client& victim);
    // A killing blow: true if a perk saved them (Second Chance).
    bool perk_lethal(Client& victim);
    // Held conditions, each tick: low health, a while unhurt.
    void update_perks(Client& client);
    void perk_life_ended(Client& client);
    // A hit's effect (the weapon's, its ammo's), if it lands: a debuff on a
    // character, a snare and damage over time on an NPC.
    void give_hit_effect(const WeaponDef& weapon, uint32_t attacker, Client& victim);
    void give_hit_effect(const WeaponDef& weapon, uint32_t attacker, Npc& victim);
    void update_effects(Client& client, double dt);
    void update_npc_effects(double dt);
    // Planet control (server_planet_control.cpp): about once a second, the
    // galaxy's holders (galaxy_holds_; a change told to everyone here and
    // re-sent with SpecialistSync), and each player's planet buffs matched
    // to them (planet_buff_side).
    void update_planet_control();
    void match_planet_buffs(Client& client);
    std::optional<PlanetHold> planet_hold_;  // loaded from the store at first use
    std::vector<PlanetHold> galaxy_holds_;
    bool galaxy_holds_known_ = false;
    // NPC specials (server_npc_specials.cpp): their states on a character
    // or an NPC hit from `from` (`base`: the plain hit a dot is a share of),
    // a bolt's carried one where it lands, whom an attacker's area takes in,
    // what intimidation leaves of an attacker's damage, a dizzy character's
    // stumbles, tells running out, and the state looks of `entity`
    // (net::FieldState::flair's bits).
    void special_states(Client& victim, const NpcSpecial& s, double base, uint32_t attacker, Vec3 from);
    void special_states(Npc& victim, const NpcSpecial& s, double base, uint32_t attacker, Vec3 from);
    void bolt_special_hit(const Bolt& bolt, uint32_t victim, Vec3 at);
    double intimidated_factor(uint32_t attacker) const;
    void update_dizzy(Client& client);
    void update_npc_actions(double dt);
    uint16_t state_looks(uint32_t entity) const;
    // Heals by `amount` times the character's healing_received, up to full; returns how much.
    // `given`, if given, gets all of what it gave back, whatever took the health
    // (what a heal teaches for since bug report 246, 2026-12-23). Client::enemy_hurt
    // still follows what enemies took, which a revive teaches from.
    double heal(Client& client, double amount, double* given = nullptr);
    // Armor's lessons (docs/XP_BALANCE.md 4.3): `xp` from a hit by `attacker`,
    // cut to what that enemy has left to teach `victim` this life (its kill
    // experience), and recorded; then the whole points owed, paid.
    double take_armor_lesson(Client& victim, uint32_t attacker, double xp);
    // `units` level-appropriate kills (u) at `profession`'s level for `client`
    // (a battle's kill, assist or hull dealt: docs/XP_BALANCE.md, Part 8).
    int64_t battle_units_xp(const Client& client, const std::string& profession, double units) const;
    static constexpr double battle_kill_units = 3;            // a battle's kill
    static constexpr double battle_melee_kill_units = 4;      // Melee's, for closing the distance
    static constexpr double battle_vehicle_damage_units = 6;  // Heavy Weapons: a vehicle's worth of hull dealt
    void pay_armor_xp(Client& client, int content_level);
    int specialist_level(const Client& client, const std::string& profession) const;
    // A companion's handling profession level (Creature Handler, Droid Operations), from what's learned.
    int handling_level(const Client& client, std::string_view template_id) const;
    // Adds Mk progress to one of a client's companions (add_companion_progress),
    // telling them of a Mk reached.
    void companion_progress(Client& client, CompanionRecord& record, double units);
    // (`content_level`: what it was for's, the level gap's: docs/XP_BALANCE.md 4.2.)
    // (Returns what it was paid, after the gap and perks; 0 if none.)
    int64_t earn_specialist_xp(Client& client, const std::string& profession, int64_t xp, int content_level = 0);
    // Effective use (docs/XP_BALANCE.md 4.5, server_specialists.cpp): `units`
    // u at `level` (the Force's half); healing's units; whether an ability may
    // pay for a target again; an enemy in a fight; the nearest enemy; and the
    // ways a use pays (detection, an escape, enemies reached, allies reached).
    int64_t pay_use(Client& client, const std::string& profession, double units, int level);
    // An enemy's level (4.2's content level) for pay_use: a support use (a heal,
    // revive, cleanse, order, buff, aura or supply on an ally or yourself, a
    // companion's repair) always pays own_use_level instead, whoever it reached
    // (the owner, 2026-12-25, after admin report 288: "i never intended combat
    // level differential to effect healing exp"). use_level is
    // `entity`'s fight level, or own_use_level where it has none, in a queued
    // battle (4.2) and for a bot (no professions, so its combat level is 1
    // whatever it fights like: admin report 285). own_use_level pays u at
    // the user's own level in the profession, ungapped, as a battle's kill.
    static constexpr int own_use_level = -1;
    int use_level(uint32_t entity) const;
    // ...as {the level whose u it pays, the level gap's content level (0: none)}.
    std::pair<int, int> use_pay_level(const Client& user, const std::string& profession, int level) const;
    double heal_units(const Client& healer, const std::string& profession, const Client& healed, double counted) const;
    void pay_heal(Client& healer, const std::string& profession, const Client& healed, double counted);
    bool fresh_use(Client& client, const std::string& ability, uint32_t whom);
    bool in_fight(const Client& client, uint32_t enemy) const;
    uint32_t enemy_within(const Client& client, Vec3 at, double radius) const;
    void pay_found(Client& client, const AbilityDef& a, const std::vector<uint32_t>& found);
    void pay_escape(Client& client, const AbilityDef& a, double radius, bool needed);
    void pay_enemies(Client& client, const AbilityDef& a, const std::vector<uint32_t>& enemies, bool hurts = false);
    void pay_allies(Client& client, const AbilityDef& a, const std::vector<Client*>& allies);
    // A DNA sample's Bio-Engineer experience: 75% of the creature's kill
    // experience, the level gap at its level (docs/XP_BALANCE.md, Bio-Engineer).
    void pay_sample(Client& client, const Npc& creature, const CompanionTemplate& tpl);
    bool is_enemy(const Client& a, uint32_t entity) const;
    void summon_companion(Client& client, uint64_t record_id);
    // What a companion fights with, fielded by `client`: companion_stats and
    // their handling perks (Pack Leader, Fierce Bond, Reinforced Frame ...).
    CompanionStats fielded_companion_stats(const Client& client, const CompanionTemplate& tpl,
                                           const CompanionRecord& record) const;
    // docs/COMPANIONS.md, 4: an augment item into one of a datapad
    // companion's sockets (SpecialistRequest::fit_companion_augment).
    void fit_companion_augment_request(Client& client, uint64_t record_id, uint64_t item_id, int socket);
    // A fielded companion's stats again from its record (a Mk reached, an
    // augment fitted), its health kept in proportion.
    void refresh_fielded_companion(const Client& client, const CompanionRecord& record);
    // docs/COMPANIONS.md, 3: a companion perk picked or switched in the
    // datapad (SpecialistRequest::pick_companion_perk, switch_companion_behavior).
    void pick_companion_perk_request(Client& client, uint64_t record_id, int mark, int choice);
    void switch_companion_behavior_request(Client& client, uint64_t record_id, int mark, bool on);
    // Companion perks' behaviors, in update_companions: its Signature (true
    // while it winds one up or bursts, standing), a support's heal pulse,
    // its hit on its target (Flank, Rend, Distract, Go for the Throat,
    // Bloodlust, an opening's stagger) and the rest each tick.
    bool companion_signature(ActiveCompanion& c, Client& owner, Npc& npc, double dt);
    void companion_support_pulse(ActiveCompanion& c, Client& owner, const Npc& npc);
    void companion_strike(ActiveCompanion& c, Client& owner, const Npc& npc, uint32_t victim, double amount,
                          DamageType type, const NpcSpecial* special = nullptr, int rank = 1);
    void companion_behaviors(ActiveCompanion& c, Client& owner, Npc& npc, double dt);
    // What its companions do to a hit on their owner, before it lands
    // (Rally, Distract, Bodyguard's share), and after (Second Wind).
    double companion_guard_owner(Client& victim, double raw, DamageType type, uint32_t attacker);
    void companion_owner_hurt(Client& victim);
    // Hunter's Mark: a hit by `attacker` on its companions' target, times this.
    double hunters_mark_factor(uint32_t attacker, uint32_t victim) const;
    // companion_owner_damage on a hit by a player with a companion out
    // (not the companion's own), else 1.
    double companion_out_factor(uint32_t attacker) const;
    // A fielded companion hurt (Last Stand at 20%).
    void companion_hurt(Npc& npc);
    // Sniff: `target` (hidden) is within reach of a sniffing companion of
    // `viewer`'s (their side's, in a match).
    bool sniffed(const Client& viewer, const Client& target) const;
    // Evasion: whether a fielded companion is stepping out of a tell now.
    bool companion_evading(uint32_t entity) const;
    void dismiss_companion(Client& client, bool destroyed);
    // Just the one fielded from `record` (a second stays out).
    void dismiss_one(Client& client, uint64_t record);
    // The wait after a companion falls (a Creature Handler's Quick Recovery halves it).
    // The wait after a companion falls: a Creature Handler's Quick Recovery
    // halves a creature's, a Droid Operator's Quick Reboot a droid's.
    double companion_death_wait(const Client& client, bool droid) const;
    void update_companions(double dt);
    void companion_died(uint32_t npc_entity);
    // A hit on an NPC, if it's a companion: nothing from its owner's side, more from electro on a droid.
    double companion_hit(uint32_t npc_entity, uint32_t attacker, double raw, DamageType type) const;
    // The damage an NPC takes times this, from what's on it (Marked for Death); 1: as dealt.
    double npc_damage_taken(uint32_t npc_entity) const;
    void mark_entity(uint32_t entity, int team, uint32_t owner, double seconds, uint8_t kind);
    void specialist_kill(uint32_t victim, uint32_t killer, bool npc);
    bool bounty_pvp_allowed(uint32_t shooter, uint32_t victim) const;
    // Whether `shooter` may hurt player `victim` outside a match: a bounty
    // hunter and their mark, or players flagged for different sides
    // (server_city_battle.cpp). Every weapon, blast, gadget and companion asks.
    bool pvp_allowed(uint32_t shooter, uint32_t victim) const;
    // Whether a placed gadget (an auto-turret, a recon droid, a mine) or its
    // shot, `bolt`, may harm what's player `player`'s: them, their companion,
    // what they ride or left parked. As its owner may (the player bug report
    // of 2026-12-28: a Separatist Auto-Turret shot at everyone's ships,
    // speeders and companions): in a match not its own side's, in the open
    // world only where pvp_allowed lets its owner, never its owner's own, and
    // with its owner gone, no one's. 0: nobody's. An outlaw's: anyone's.
    bool gadget_may_harm(const Bolt& bolt, uint32_t player) const;
    // The player whose fielded companion NPC `npc_entity` is; 0: no one's.
    uint32_t companion_owner_of(uint32_t npc_entity) const;
    bool faction_pvp_allowed(const Client& a, const Client& b) const;
    // PvP flags and city battles (server_city_battle.cpp).
    void load_pvp_flag(Client& client);
    void save_pvp_flag(const Client& client);
    void tell_pvp_change(const Client& client, PvpChange change);
    void pvp_service(Client& client, const net::ServiceRequest& req);
    void update_pvp(double dt);
    void update_city_battle(double dt);
    void city_battle_events(const std::vector<CityBattleEvent>& events);
    void join_city_battle(Client& client, int side);
    void leave_city_battle(Client& client);
    // A fighter (or one under a battle's flag) left the server mid-battle:
    // their battle flag runs out pvp_battle_flag_seconds from now, saved.
    void city_battle_departed(const Client& client);
    // A fighter died in the battle: a reinforcement spent. Whether it was.
    bool city_battle_death(Client& victim);
    // Bug report 43: the side `client` was knocked out of the live battle
    // with (theirs out of reinforcements; -1: none), a spectator's coming
    // and going, and whether two are kept apart (a spectator, or one knocked
    // out and a fighter: neither may hurt the other).
    int city_out_side(const Client& client) const;
    void set_city_spectating(Client& client, bool on);
    bool city_kept_apart(const Client& a, const Client& b) const;
    // Bug report 48: a city battle's bot whose side is out, off the field
    // while the battle runs (dead, unseen, never back: no reinforcements).
    bool city_benched(const Client& client) const;
    // Bug report 48: whether a city battle's player goes to the spawn screen
    // (a fighter of a side still in it, the battle live), and their spawn
    // from it once they've picked (false: not yet: no pick, or a post lost).
    bool city_spawn_screen(const Client& client) const;
    bool spawn_city_fighter(Client& client);
    // Bug report 94: a player on the spawn screen whose side has every
    // reinforcement it has left already in the field sits the rest of the
    // battle out, told so, as a spectator (city_sat_out_), not left waiting.
    void sit_out_city_battle(Client& client);
    // A fighter's spawn takes the loadout its request names (the spawn
    // screen's pick, a bot's), its stats with it; anyone else, nothing.
    void take_spawn_loadout(Client& client);
    // Where a fighter of the battle respawns (nullopt: not a fighter).
    std::optional<Vec3> city_battle_respawn(Client& client, Vec3 fell_at);
    double vehicle_damage_factor(uint32_t driver) const;
    // A Bio-Engineer's new sample's quality (Master Geneticist's better, a Field Harvester's lower).
    double sample_quality(Client& client, bool harvested);
    // Times the damage `attacker` deals: a Pilot's Gunnery from a vehicle.
    double gunnery(uint32_t attacker) const;
    // Battlefront II's awards (server_awards.cpp). In a match: progress
    // toward a medal (alive only), and the medals it earns given (their
    // bonuses for the rest of the life); a kill, a hit on a soldier or a
    // vehicle, a vehicle destroyed, taken from the enemy; a life over; a
    // match begun. The bonuses: times the damage `attacker` deals to
    // `victim` (War Hero's, Guardian's), and a vehicle's regeneration.
    void award_progress(Client& client, AwardCount what, int amount = 1);
    void grant_medal(Client& client, Medal medal);
    void award_kill(Client& killer, const Client& victim);
    void award_hit(Client& shooter, const Client& victim, const WeaponDef& weapon, bool headshot);
    void award_vehicle_hit(uint32_t shooter, const Vehicle& vehicle, const WeaponDef& weapon);
    void award_vehicle_destroyed(uint32_t attacker, const Vehicle& vehicle);
    void award_vehicle_taken(Client& driver, const Vehicle& vehicle);
    void end_award_life(Client& client);
    void reset_match_awards(Client& client);
    double award_damage_factor(uint32_t attacker, const Client* victim) const;
    void award_vehicle_regen(Vehicle& vehicle, double dt);
    static bool has_award(const Client& client, Medal medal);
    void send_career_sync(Client& client);
    void send_structure_sync(Client& client);
    void structure_command(Client& client, const ChatCommand& command);
    void structures_changed();
    // The player cities' landing pads standing (docs/CITY_BATTLES.md Part 7)
    // into world_hangar_ anew, after the towns' starports'.
    void refresh_structure_pads();
    // Placement mode's StructurePlaceRequest (docs/HOUSING.md, Placement
    // overhaul): a deed placed, a structure moved, or a Game Master's built;
    // unless check_only, done if it may be.
    net::StructurePlaceReply place_request(Client& client, const net::StructurePlaceRequest& request);
    // A deed used: why it can't go up there, or nothing (and, unless
    // check_only, up it goes).
    PlacementProblem place_from_deed(Client& client, uint64_t item_id, const Placement& placement, bool check_only);
    // A placed structure moved, decor and all (its own space's): by its owner
    // (a house, guild hall or merchant tent standing), or by a Game Master.
    PlacementProblem move_structure(Client& client, uint64_t id, const Placement& placement, bool check_only);
    // A Game Master's structure, no deed: standing at once, the world's
    // (`owner` empty: open, no upkeep, never packed up) or a player's.
    PlacementProblem build_structure(Client& client, const std::string& type_id, const std::string& owner,
                                     const Placement& placement, bool check_only);
    // The rules' answer for a structure of `t` at `placement` (`ignore`: one
    // being moved), as a player's (keepouts, PlacementRules) or a Game
    // Master's (builder_rules, none), and nobody but `placer` (an entity)
    // standing on its ground.
    PlacementProblem placement_problem_for(const StructureType& t, const Placement& placement, uint64_t ignore,
                                           bool builder, uint32_t placer) const;
    // Someone (a player, alive) standing within `margin` of a box, but `except`.
    std::optional<Vec3> someone_on(const StructureBox& box, double margin, uint32_t except) const;
    // What placement keeps clear of out in the wilds (made again only when
    // the lists it's made of change): each person,
    // terminal, service, workbench and gate past every town's keepout by
    // point_keepout, each zone whole, each quest goal on this planet by its
    // radius and point_keepout.
    const std::vector<PlacementKeepout>& site_keepouts() const;
    // Whether a client builds as a Game Master (docs/HOUSING.md, Placement
    // overhaul): a Game Master character (docs/GM.md: an admin's, made as one).
    static bool builds_freely(const Client& client) { return client.gm; }
    // Once a second: construction sites done.
    void update_structures();
    int64_t unix_now() const;
    StructureStore* structure_store() const { return store_ ? store_->structures() : nullptr; }
    void save_structure(const PlacedStructure& structure);
    // A placement on the ground at `at`, as floats (as every client has it).
    Placement ground_placement(Vec3 at, int quarter) const;
    // The same facing `yaw` (radians, kept as a float).
    Placement ground_placement_yaw(Vec3 at, double yaw) const;
    // The lots a character's structures take, every planet's.
    int lots_of(uint64_t owner) const;
    // Whether a structure's doors are shut to someone (docs/HOUSING.md, Ownership).
    bool locked_to(const PlacedStructure& structure, const std::string& name) const;
    // Brings a client's locked_structures up to date.
    void refresh_locks(Client& client) const;
    // docs/DUNGEONS.md, E4 (server_gates.cpp): whether gate `index` is shut
    // to a player; its panel used; its key carrier killed; open times run
    // out (each second); and everyone told of a change.
    bool gate_shut_to(size_t index, const std::string& name) const;
    // `code`: the number a keypad's user entered (0: none, its Keycard button).
    void use_gate_panel(Client& client, size_t index, int code = 0);
    void use_switch(Client& client, size_t index);
    void use_container(Client& client, size_t index);
    void use_exit(Client& client);
    void use_console(Client& client, size_t index, int code, const std::vector<Client*>& party);
    void gate_guard_killed(uint32_t npc_entity, uint32_t killer_entity);
    void tick_gates();
    void gates_changed();
    // A structure's terminal (StructureRequest), answered with StructureReply.
    void handle_structure_request(Client& client, const net::StructureRequest& request);
    net::StructureDetail structure_detail(const PlacedStructure& structure, const std::string& planet,
                                          const Client& client) const;
    // Credits an hour it draws: its type's at its grade and marks; in a city
    // (H8c), a home's with the city's property tax on top, a civic one's less
    // its mayor's Civic Planner, and a city hall's with its city's own upkeep.
    double maintenance_rate(const PlacedStructure& structure) const;
    // Its upkeep drawn to `now` (accrue_upkeep): a civic building's pool
    // topped up from its city's treasury first, and repaired from it after;
    // a home's property tax into its city's treasury.
    bool accrue(PlacedStructure& structure, int64_t now);
    // Hourly: maintenance drawn, condition lost, the condemned and the
    // inactive's structures packed up.
    void sweep_structures(int64_t now);
    // A structure leaves the world: its deed back to its owner, its pool to
    // their credits (now if they're here, else at their next login). False
    // if the deed couldn't be given back (it's left standing).
    bool pack_up(uint64_t id, const std::string& why);
    // A character joining: credits owed from structures packed up while
    // they were away, their last login kept, and warnings about theirs.
    void structure_login(Client& client);
    // Installations (server_installations.cpp).
    std::vector<GameServer*> all_servers();
    const ResourceDef* installation_spawn(const PlacedStructure& structure) const;
    // Whether a client stands at a Harvester Network terminal: a town's
    // artisan terminal, or one placed in a structure they may enter.
    bool at_network(const Client& client) const;
    // A detail's installation part (structure_detail calls it), and the
    // spawns it could harvest where it stands (best first).
    void installation_detail(net::StructureDetail& detail, const PlacedStructure& structure,
                             const Client& client) const;
    void installation_choices(net::StructureDetail& detail, const PlacedStructure& structure) const;
    // Its owner's grid on this planet, an hour: generators' power made and
    // harvesters' drawn.
    std::pair<double, double> grid_of(uint64_t owner) const;
    // An installation's actions (StructureRequest collect ... hopper_remove)
    // on `s`, standing on `home`'s planet: "" and `done` with a message, or why not.
    std::string installation_action(Client& client, GameServer& home, PlacedStructure& s,
                                    const net::StructureRequest& request, std::string& message);
    // Its hopper into its owner's vault, wherever they are (a pack-up).
    bool empty_hopper_to_owner(PlacedStructure& structure);
    // Factories (H7, server_factories.cpp): a detail's factory part, a
    // factory's actions (StructureRequest collect, start, stop and
    // factory_load ... factory_unload; as installation_action), and its
    // output hopper into its owner's inventory, wherever they are (a pack-up).
    void factory_detail(net::StructureDetail& detail, const PlacedStructure& structure, const Client& client) const;
    std::string factory_action(Client& client, GameServer& home, PlacedStructure& s,
                               const net::StructureRequest& request, std::string& message);
    bool empty_output_to_owner(PlacedStructure& structure);
    // Whether a client stands by a structure (its ground, within `reach`), on this planet.
    bool near_structure(const Client& client, const PlacedStructure& s, double reach) const;
    // Cities (H8a, server_cities.cpp): brought back from the store; the one
    // a city hall founded; why a client can't found one where they would put
    // its hall ("" if they can); founding one with a hall just placed;
    // deadlines and weekly ranks (each sweep, and when someone moves home);
    // a city's end with its hall (pack_up); a detail's city part; the
    // mayor's rename; experience for a character wherever they are (saved
    // to the store if they're offline).
    void load_cities();
    City* city_of_hall(uint64_t hall);
    const City* city_of_hall(uint64_t hall) const;
    std::string city_founding_problem(const Client& client, const Placement& placement);
    void found_city(Client& client, const PlacedStructure& hall);
    // (`pack`: a missed deadline packs its hall up; not mid-request.)
    void update_cities(int64_t now, bool pack = true);
    void save_city(const City& city);
    void dissolve_city(uint64_t hall, const std::string& why);
    void city_detail(net::StructureDetail& detail, const PlacedStructure& structure, const Client& client) const;
    // H8b: why a mayor can't put up a civic building there ("" if they can);
    // its city's civic buildings (but the hall); the service points they
    // give (rebuilt each second, sent with the structures when they
    // change); a mayor warned of the buildings their city no longer
    // supports, and those packed up when the warning's time is past.
    std::string civic_placement_problem(const Client& client, const StructureType& type, const Placement& placement);
    std::vector<const PlacedStructure*> civic_buildings(const City& city) const;
    void refresh_city_services();
    // H8c: a city by id; its mayor's Civic Planner (civic_upkeep); its
    // citizens' ids and names; a week's income tax from each; what its
    // maintenance costs a week; a treasury action at its hall (deposit, a
    // tax, registration: why not, or ""); the mayor's experience for the
    // treasury spent on upkeep (each sweep).
    City* city_by_id(uint64_t id);
    double civic_upkeep_bonus(const City& city) const;
    std::vector<std::pair<uint64_t, std::string>> city_citizen_list(const City& city) const;
    void collect_income_tax(City& city);
    int64_t city_weekly_upkeep(const City& city) const;
    std::string city_treasury_request(Client& client, const PlacedStructure& hall, const net::StructureRequest& request,
                                      std::string& message);
    // A mayor's week in office (docs/XP_BALANCE.md, Politician): city_weekly_xp
    // by its rank and its citizens seen in the week.
    void pay_civic_week(const City& city, int64_t now);
    // A city's sales tax on a price paid at a vendor where `at` stands (0
    // outside cities, and for a buyer whose standing with the city meets its
    // mayor's sales perk, H12), and credits into the treasury of the city at `at`.
    int64_t sales_tax_on(Vec3 at, int64_t price, const Client* buyer = nullptr) const;
    // H12: whether a character's standing with a city meets one of its
    // mayor's perks (a RepTier; 0, no perk, never).
    bool city_perk_met(const Client& client, const City& city, uint8_t perk) const;
    // A city's income at `at` (its ledger's kind, and whose).
    void city_income(Vec3 at, int64_t credits, std::string_view kind, std::string_view who);
    // After H9: a line for a character's next login (the newest
    // max_city_notices kept); a city's news to each citizen, now or then.
    static constexpr size_t max_city_notices = 8;
    void add_city_notice(uint64_t character, const std::string& text);
    void tell_citizens(const City& city, const std::string& text);
    bool online_anywhere(uint64_t character);
    // H8d: a city's politics at its hall (standing for mayor, voting, its
    // militia, its bans; H8e its zoning and permits): why not, or "". Its term's end: the votes counted,
    // the winner its mayor (its hall and civic buildings theirs). The city
    // `character` is mayor of but `except` ("" none). Whether a city bans a
    // client from one of its service points (a city's, not a town's).
    std::string city_politics_request(Client& client, const PlacedStructure& hall, const net::StructureRequest& request,
                                      std::string& message);
    void hold_city_election(City& city, int64_t now);
    void change_mayor(City& city, uint64_t character, const std::string& name);
    std::string mayor_elsewhere(uint64_t character, uint64_t except) const;
    bool barred_from(const Client& client, const net::Vendor& vendor) const;
    // The city at `at` if it bans a character (by id; by name when 0), else
    // none: barred from its service points, its players' vendors and its
    // houses (but their own, and those that list them), and from building.
    const City* city_banning(Vec3 at, uint64_t character, std::string_view name = {}) const;
    // H8e: whether `character` may put up structures within a city's limits
    // (it isn't zoned, or they're its mayor, a citizen or on its permit
    // list), and why a client may not put one up at `at` ("" they may).
    bool may_build_in(const City& city, uint64_t character) const;
    std::string zoning_problem(const Client& client, Vec3 at) const;
    // H8f: the Politician perks a city's mayor knows (online, else as
    // saved); and an hour's check that a city's specialization still holds
    // (its rank, its mayor's perk).
    std::vector<std::string> mayor_perks(const City& city) const;
    void check_city_specialization(City& city);
    // Its mayor's experience for one just put up (the first of its kind in
    // their city, or garden beyond those it had: not for putting one up again).
    void civic_placed(Client& client, const PlacedStructure& building);
    // (`before`: those it didn't support before this update's rank.)
    void check_city_warnings(City& city, int64_t now, bool pack, const std::vector<uint64_t>& before,
                             std::vector<std::pair<uint64_t, std::string>>& pack_list);
    std::string city_rename(const Client& client, const PlacedStructure& hall, const std::string& text,
                            std::string& message);
    void tell_character(uint64_t character, const std::string& text);
    void earn_xp_anywhere(uint64_t character, const std::string& profession, int64_t xp);
    // docs/HOUSING.md, H11 (server_settlements.cpp): villager settlements.
    // Why a client can't declare a settlement at a house, or give a house to
    // a villager ("" they can); a terminal's settlement action (declare,
    // house a villager, a Senate appeal, paying its ruling: why not, or "");
    // a city's villagers (their houses and names, within its limits); a
    // detail's villager and appeal parts; the planet's villagers as clients
    // draw them; a villager evicted (their house its owner's again).
    std::string settlement_problem(const Client& client, const PlacedStructure& house) const;
    std::string villager_house_problem(const Client& client, const PlacedStructure& house) const;
    std::string settlement_request(Client& client, PlacedStructure& house, const net::StructureRequest& request,
                                   std::string& message);
    std::vector<std::pair<uint64_t, std::string>> city_villagers(const City& city) const;
    void settlement_detail(net::StructureDetail& detail, const PlacedStructure& structure, const Client& client) const;
    std::vector<net::VillagerEntry> villager_entries() const;
    // Each villager's worn models, by name (built once: a bot's loadouts are some 10 KB).
    mutable std::unordered_map<std::string, std::string> villager_worn_;
    void evict_villager(PlacedStructure& house, const std::string& why);
    // The Galactic Senate's appeals (the store's extra 0 "senate_appeals":
    // one list for the galaxy), saved as they change; a Game Master's
    // /appeals, /appeal <id> and /judge <id> just|<credits>; seconds before
    // a client's account may appeal again (0: now).
    std::vector<SenateAppeal> senate_appeals() const;
    void save_senate_appeals(const std::vector<SenateAppeal>& appeals);
    void senate_command(Client& client, const ChatCommand& command);
    int64_t appeal_wait(const Client& client, const std::vector<SenateAppeal>& appeals) const;
    // H12 (server_city_quests.cpp): player-made city quests. The galaxy's
    // board is bazaar_home's (the store's extra 0 "city_quests"), loaded on
    // first use; each quest's journal quest (city_quest_lookup, what the quest
    // book's find gives for "mission:city:<n>"). A City Quest Terminal's
    // request; a city quest done (from apply_quests: its escrow, standing
    // with the city, capped experience, its author told); one dropped from a
    // journal (its slot free again); the minute's sweep (quests past their
    // days or whose city is gone taken down, what's left back to their
    // authors); credits and items to a character wherever they are (offline:
    // at their next login); journals rid of quests no longer up.
    void handle_city_quest_request(Client& client, const net::CityQuestRequest& request);
    std::vector<CityQuest>& city_quest_board();
    void save_city_quest_board();
    const QuestDef* city_quest_lookup(std::string_view id);
    void finish_city_quest(Client& client, const QuestDef& def, std::vector<std::string>& notes);
    void release_city_quest(uint64_t character, std::string_view quest_id);
    void sweep_city_quests(int64_t now);
    void close_city_quest(uint64_t number, const std::string& why);
    void pay_anywhere(uint64_t character, int64_t credits, std::vector<ItemInstance> items, const std::string& why);
    void tidy_city_quests(Client& client);
    int city_quests_xp_paid_today(uint64_t character) const;
    std::vector<CityQuest> city_quests_;
    std::map<uint64_t, QuestDef> city_quest_defs_;
    std::map<uint64_t, QuestDef> retired_city_quest_defs_;  // (kept to the next sweep: pointers to them may be held)
    bool city_quests_loaded_ = false;
    uint64_t next_city_quest_ = 1;
    int64_t city_quests_swept_ = 0;
    std::vector<net::CityQuestSync::Choice> city_quest_creatures_;
    // (The quest book's look-up holds this weakly: a server gone, it answers nothing.)
    std::shared_ptr<GameServer*> self_token_ = std::make_shared<GameServer*>(this);
    std::shared_ptr<const CityRules> city_rules_ = std::make_shared<CityRules>();
    std::vector<City> cities_;
    uint64_t next_city_id_ = 1;  // with no store
    int64_t structures_swept_at_ = 0;  // unix seconds (0: at the first update)
    uint32_t structure_reply_serial_ = 0;
    std::vector<PlacedStructure> structures_;
    std::vector<PlacementKeepout> keepouts_;
    mutable std::optional<std::vector<PlacementKeepout>> site_keepouts_;  // site_keepouts', made once
    mutable size_t site_keepouts_made_of_ = 0;  // ... of lists this long (made again when they change)
    std::vector<PlacementKeepout> hostile_groups_;  // set_hostile_groups
    std::pair<int, int> mission_band_{1, 100};       // set_mission_band
    std::function<int64_t()> unix_clock_;
    uint32_t structures_rev_ = 1;  // from 1: each player's told, even of none
    uint64_t next_structure_id_ = 1;  // with no store
    // A town's own structures' ids (add_town_structure): past any store's.
    static constexpr uint64_t town_structure_ids = uint64_t(1) << 48;
    uint64_t next_town_structure_ = 0;
    uint32_t structures_tick_ = 0;    // update_structures' last tick
    std::optional<Heightfield::Area> structure_changes_;
    // Decor (server_decor.cpp): each structure's pieces and stored items,
    // and a revision that goes up as they change.
    struct StructureDecor {
        uint16_t rev = 1;
        std::vector<StructureItem> items;
    };
    std::map<uint64_t, StructureDecor> decor_;
    bool decor_dirty_ = false;  // a rev went up: everyone's StructureSync at the next update
    uint64_t next_structure_item_ = 1;  // with no store
    int64_t vendors_accrued_at_ = 0;    // H9: vendors' maintenance drawn up to then (0: from the first pass)
    void load_decor();
    // Saved items of retired ids (items.h RetiredItem, report 349): a
    // structure's (in load_decor) replaced in place, or a refunded one given
    // back to its owner's inventory, refunded at their next login; the
    // joining player's own and their bank's (join_retired_items). An id in
    // no catalog and not retired is kept, and warned of once (warn_unknown_items).
    void migrate_structure_retired(uint64_t structure_owner, std::vector<StructureItem>& items);
    void join_retired_items(Client& joined, RetiredMigration& migration);
    void warn_unknown_items(const RetiredMigration& migration, std::string_view where);
    std::set<std::string, std::less<>> warned_item_ids_;
    // Resource spawns (server_resources.cpp): this planet's now (the
    // registry's), when the soonest ends, and a revision for clients.
    std::vector<const ResourceDef*> spawns_;
    int64_t spawns_next_ = 0;
    uint32_t spawns_rev_ = 0;
    bool spawns_ready_ = false;
    std::optional<uint64_t> resource_seed_;
    bool spawning() const;
    void update_resource_spawns();
    void handle_resource_request(Client& client, const net::ResourceRequest& request);
    // The richest of the planet's resources of `category` at `at` that's
    // extracted by hand (not a generator's), and its concentration.
    std::pair<const ResourceDef*, double> resource_here(ResourceCategory category, Vec3 at) const;
    // What an extraction takes: the planet's resource `pinned` (of
    // `category`, a generator's too: the caller refuses those) at its
    // concentration at `at`, else (empty) resource_here's. Null: no such
    // resource on the planet now (its spawn ended).
    std::pair<const ResourceDef*, double> resource_to_extract(ResourceCategory category, const std::string& pinned,
                                                              Vec3 at) const;
    // A structure's decor changed: its rev up, and sent to those near.
    void decor_changed(const PlacedStructure& structure);
    void send_decor_sync(Client& client, uint64_t structure);
    void handle_decor_request(Client& client, const net::DecorRequest& request);
    void handle_decor_edit(Client& client, const net::DecorEdit& edit);
    void handle_container_request(Client& client, const net::ContainerRequest& request);
    // H9 (server_vendors.cpp): a vendor's stock, bought, stocked, its pool
    // paid; whether a piece is a vendor; its name ("Lyra's Vendor", or its
    // own); its hourly maintenance from its pool (the structures' hourly pass).
    void handle_vendor_request(Client& client, const net::VendorRequest& request);
    bool is_vendor(const StructureItem& piece) const;
    std::string vendor_name(const StructureItem& vendor) const;
    std::string character_name(uint64_t character) const;
    void accrue_vendors(int64_t now);
    // A vendor and its stock back to the vendor's owner (wherever they are),
    // its pool with them; false if they couldn't be (left where they were).
    bool return_vendor(StructureDecor& decor, uint64_t vendor);
    // Whether a client may decorate a structure (an admin of it, standing or
    // not condemned); why not through `why`.
    bool may_decorate(const Client& client, const PlacedStructure& structure, std::string* why) const;
    // Every piece and stored item back to the owner's inventory (packing
    // up). False if one couldn't be (the rest are left in the structure).
    bool return_decor(const PlacedStructure& structure);
    size_t placed_decor(uint64_t structure) const;
    // The private crafting stations placed in structures near a client
    // that aren't locked to them, as workbenches (game space); and each
    // one's grade (ItemGrade) through `grades` (H6: station_grade_bonus).
    std::vector<net::Workbench> placed_stations(const Client& client, std::vector<int>* grades = nullptr) const;
    // Whether a client stands at a crafting station that does a profession's
    // work (station_makes; always, where the world has no stations). If not,
    // tells them where `what` is done. `bonus` takes the best fitting
    // station's grade bonus (station_grade_bonus). Crafting and dyeing go by
    // it, and so do a Bio-Engineer's eggs and a Droid Engineer's droids.
    // (`quiet`: says nothing if not: a Field Workshop's crafter is asked first.)
    bool at_crafting_station(const Client& client, std::string_view profession, std::string_view what,
                             std::optional<double>* bonus = nullptr, bool quiet = false);
    // /decor <item>: an admin given a decor item (its id, or the start of one only it has).
    void decor_command(Client& client, const std::string& text);
    // Pilot experience for time riding on the move (vehicles, speeders, mounts).
    void ride_xp(Client& client, double dt);
    void break_cloak(Client& client);
    // A profession terminal's jobs (server_specialists.cpp): offered (with
    // the quest offers, `client.offers`), taken into the journal, played by
    // their kind's rules every few ticks, paid, failed or abandoned.
    void offer_jobs(Client& client, const net::MissionTerminal& terminal);
    // A general mission taken where offer_bonus was more (a city's Improved
    // Job Market): kept with the character (city_mission_extra) until it's
    // paid, when its credits are that much more (city_mission_credits).
    void note_city_mission(Client& client, const std::string& quest_id);
    int64_t city_mission_credits(Client& client, const QuestDef& def);
    Job* find_job(Client& client, std::string_view quest_id);
    void accept_job(Client& client, const std::string& quest_id);
    void use_job_object(Client& client, Job& job, int index);
    void update_jobs(Client& client);
    void pay_job(Client& client, Job& job);
    void end_job(Client& client, uint64_t id);
    void fail_job(Client& client, uint64_t id, std::string_view why);
    void abandon_job(Client& client, uint64_t id);
    net::QuestInfo describe_job(const Client& client, const Job& job, bool taken) const;
    // Jobs kept with their character (bug report 199): restored on joining
    // (what each put in the world spawned again; one that can't go on is
    // failed, saying why), saved with the rest (save_specialist_data).
    void restore_jobs(Client& client);
    void save_jobs(const Client& client) const;
    // What a taken or restored job puts in the world: a mark and their gang,
    // a quarry, a squad, a wreck's guards (those not down yet).
    void spawn_job_targets(Client& client, Job& job);
    // This server's planet as a job keeps it, and whether a job is played
    // here (its planet's server, not an instance).
    std::string job_planet() const;
    bool job_here(const Job& job) const;
    // The journal saved: its jobs left out (saved apart, save_jobs).
    void save_journal(Client& client);
    void bazaar_action(Client& client, const net::SpecialistRequest& request);
    // The seller's Merchant experience for a sale to another player (the
    // bazaar or a vendor), recorded in the galaxy's TradeLedger (on bazaar_home).
    int64_t player_sale_xp(uint64_t seller, uint64_t buyer, const ItemInstance& item, int64_t price);
    // Whether a character does something for the first time, for the
    // experience that pays in full only then (docs/XP_BALANCE.md, Part 6): a
    // creature kind trained to ride ("mount:<kind>"),
    // a module in a droid ("refit:<droid item>:<module>"). Saved as the
    // character's "xp_firsts" extra; `mark` false only asks. No store: always.
    bool first_time(uint64_t character, const std::string& key, bool mark = true);
    GameServer& bazaar_home();
    void load_bazaar();
    void save_bazaar();
    void datapad_action(Client& client, const net::SpecialistRequest& request);
    void apply_slices(const Client& client, const CharacterLoadout& cl, Loadout& loadout) const;
    void fill_specialist_loadout(const Client& client, const CharacterLoadout& cl, Loadout& loadout) const;
    int field_team(const Client& client) const;

    net::Link& link_;
    const World& world_;
    ServerConfig config_;
    std::shared_ptr<ChatChannel> chat_;
    // Groups (server_groups.cpp).
    std::shared_ptr<GroupRoster> groups_;
    struct LootRoll {
        uint32_t id = 0;
        net::LootItemEntry item;
        uint32_t corpse = 0;     // the corpse it came off (its loot id)
        std::string corpse_name;
        Vec3 position;
        std::string looter;      // whose turn the corpse was: an all-pass goes back to them
        std::vector<std::pair<std::string, uint8_t>> choices;  // each in it, by name: GroupRequest::Choice
        double ends = 0;         // the clock (now_) it's settled at, if not before
    };
    std::vector<LootRoll> loot_rolls_;
    uint32_t next_roll_id_ = 1;
    uint64_t rolls_rev_ = 0;  // counts changes to loot_rolls_
    std::mt19937 roll_rng_{std::random_device{}()};
    // Where this server is, as the roster tells it (its planet, its battle).
    std::string group_where() const;
    Client* find_named(const std::string& name);
    void group_arrive(Client& client);
    void group_depart(Client& client);
    void group_command(Client& client, const ChatCommand& command, uint32_t target);
    void handle_group_request(Client& client, const net::GroupRequest& request);
    void update_loot_rolls();
    void settle_roll(LootRoll& roll);
    void refresh_group_sync(Client& client);
    void send_group_sync(Client& client);
    // Friends and ignores (server_social.cpp, docs/SOCIAL.md): a player's
    // lists given to the roster as they come (from the store, unless it has
    // them), the chat's /friend and /ignore commands, and their SocialSync.
    void social_arrive(Client& client);
    void social_command(Client& client, const ChatCommand& command);
    // The character called `typed` (any case): online, else saved; "" none.
    std::string character_named(const std::string& typed) const;
    // Whether `viewer` sees their friend `other` (on this server) on the map.
    bool friend_shown(const Client& viewer, const Client& other) const;
    void refresh_social_sync(Client& client);
    void send_social_sync(Client& client);
    // An item into a player's inventory (saved, if they're saved).
    void give_loot_item(Client& client, const net::LootItemEntry& entry);
    void handle_chat(Client& client, const std::string& text, uint32_t target, double now);
    // The chat's players on this server within `range` of `client` (them too), by name.
    std::vector<std::string> chat_near(const Client& client, double range) const;
    void do_social(Client& client, const Social& social, const std::string& named, uint32_t target);
    void handle_bug_report(Client& client, const net::BugReportSend& report, double now);
    // Report Player: stamped and kept (handle_player_report, server_services.cpp). The reports
    // each account (else name) has made on this server in the last day, for the daily cap.
    void handle_player_report(Client& client, const net::PlayerReportSend& report, double now);
    std::map<std::string, std::vector<int64_t>> player_report_log_;
    void handle_bug_shot(Client& client, const net::BugShotPart& part, double now);
    // F11: a screenshot for the website to follow (an admin's only).
    void handle_site_shot(Client& client, const net::SiteShotSend& shot, double now);
    void send_chat_sync(Client& client);
    void chat_depart(Client& client, double now);
    CharacterStore* store_;
    std::optional<Conquest> conquest_;
    std::optional<CityBattle> city_battle_;  // docs/CITY_BATTLES.md
    std::vector<CityShip> city_ships_;       // its capital ships (Part 6; their collision in the world)
    std::vector<float> city_doors_;          // how open their doors are, 0..1 (move_city_doors: bug report 96)
    std::optional<CityFleet> city_fleet_;    // their parts (C9), while they're in the world
    std::vector<uint8_t> city_fleet_health_, city_fleet_shields_;  // as last sent (CityFleet::wire)
    double city_fleet_changed_at_ = -1e9;    // perk_clock() they last changed
    // world_hangar_'s first, the starports' and the player cities' landing
    // pads; then a city battle's ships' hangars'. The towns' starports' are
    // the first town_pads_ (the Welcome's: a city's come from its structures).
    size_t starport_pads_ = 0;
    size_t town_pads_ = 0;
    NextCityBattle next_city_;               // bug report 24 (its starts_in set as it's sent)
    int64_t next_city_at_ = 0;               // its wall time
    double next_city_changed_at_ = -1e9;     // perk_clock(); never set: not sent
    // Anyone aboard a city ship as it goes, set down on the ground under it.
    void land_city_ship_riders();
    // The city ships' health and ammo droids (bug report 87): a match's
    // rules (Conquest's PowerupStation), each tick.
    void resupply_at_city_droids(double dt);
    // A side knocked out (bug report 88): its capital ship blows up and
    // goes, and everyone of another side aboard dies with it.
    void sink_out_city_ship(int side);
    // Whether `p` is aboard one of the battle's capital ships still there.
    bool aboard_city_ship(Vec3 p) const;
    std::map<std::string, int> city_bots_;   // a city battle's bots' names -> sides (C4)
    std::map<std::string, Vec3> city_bot_homes_;  // villagers among them -> where they come in (Part 7)
    std::map<uint64_t, int> city_sides_;     // its players' characters -> the side each fought for (no rejoining)
    std::map<uint64_t, int> city_sat_out_;   // bug report 94: players' characters with no reinforcement left -> their side
    // Its players' characters -> the posts each took or neutralized standing
    // in them, on foot (a match's captures), for battle_capture_points at the
    // end (admin requests 381 and 382).
    std::map<uint64_t, uint16_t> city_captures_;
    void city_bot_joined(Client& joined, Vec3& spawn);
    double pvp_tick_wait_ = 0;
    double match_live_time_ = 0;    // Stage 11: seconds the current match has been live
    double progress_wait_ = 0;      // till players' figures go to on_match_progress again
    uint16_t match_captures_ = 0;   // Stage 11: posts taken/neutralized and flags captured this match
    std::vector<Client> clients_;
    std::vector<Npc> npcs_;
    std::unordered_map<uint32_t, size_t> npc_index_;  // Stage 13: entity -> index into npcs_
    PointGrid player_grid_{64};  // Stage 13: players in the world, this tick
    PointGrid npc_grid_{64};     // Stage 13: visible NPCs, this tick (indices into npcs_)
    ServerPerf perf_;
    double perf_since_ = -1;
    std::vector<std::string> looks_;
    std::vector<Bolt> bolts_;
    // Placed mines and traps at rest (bolts that settled): Battlefront's
    // landmine has 200 health, as ours do; an enemy can disarm one with the
    // use button, standing within 3 m (outside its trigger).
    std::vector<Bolt> mines_;
    static constexpr double mine_health = 200;
    static constexpr double disarm_reach = 3.0;  // m: just outside a mine's trigger, if you spot it
    bool disarm_mine(const Client& client);
    std::vector<Pickup> pickups_;
    std::vector<net::CombatEvent> events_;  // this tick's
    std::vector<net::Explosion> explosions_;  // this tick's
    std::vector<net::Impact> impacts_;        // this tick's
    std::vector<net::Recruiter> recruiters_;
    std::vector<net::BattleChoice> battle_choices_;
    std::vector<net::Quartermaster> quartermasters_;
    std::vector<net::Vendor> vendors_;
    size_t town_vendors_ = 0;  // vendors_' first: the towns' (Welcome's); then civic_services_
    std::vector<net::Vendor> civic_services_;
    std::vector<net::CityMark> city_marks_;  // H8g: the planet's cities, for the map (sent with the structures)
    // H8g: each second, tells a player crossing a city's limits.
    void update_city_crossings();
    void update_zones(double dt);  // T9: each second, a zone's rules for who's in it
    // Each second, the starport each player stands in (Bind Here), synced when it changes.
    void update_starport_presence();
    std::vector<std::pair<std::string, Vec3>> civic_venues_;  // cities' cantinas and theaters (gigs)
    const QuestBook* quest_book_ = nullptr;
    std::string space_standing_group_;
    int64_t space_standing_win_ = 0, space_standing_loss_ = 0;
    std::vector<net::QuestNpc> quest_npcs_;
    std::vector<net::MissionTerminal> mission_terminals_;
    std::vector<net::Workbench> workbenches_;
    HubEditor hub_editor_;  // set_hub_editor's (docs/HUB_EDITOR.md)
    // A HubEditRequest answered: refused unless it may edit (hub_editor_).
    net::HubEditReply hub_edit(Client& client, const net::HubEditRequest& request);
    std::vector<CorpseLoot> corpse_loots_;
    std::vector<uint32_t> dressed_corpses_;  // harvested where they fell (a Forager's Field Dresser): none left on the body
    uint32_t next_loot_id_ = 0xF0000000u;  // detached loot's ids, clear of entities'
    std::vector<Vehicle> vehicles_;
    std::vector<double> spawn_wait_;    // per vehicle spawn: seconds until it gives another
    std::vector<uint32_t> spawned_;     // per vehicle spawn: its vehicle (0: none)
    std::vector<double> city_spawn_wait_;  // ...a city battle's (Part 4)
    std::vector<uint32_t> city_spawned_;
    // A city battle's capital ships' guns (C9): each turret aboard, its class
    // among the world's, its vehicle (0: none yet) and whether it's been
    // destroyed: down for the rest of the battle (bug report 31).
    struct CityGun {
        int side = -1;
        std::string name;
        int cls = -1;
        Vec3 position;
        double yaw = 0;
        uint32_t vehicle = 0;
        bool down = false;
    };
    std::vector<CityGun> city_guns_;
    // Ships (docs/SHIPS.md): the battle's vehicle classes, its own then the
    // ships' derived ones (vehicle_classes(); reserved so they never move),
    // each derived one's base and modifiers (base -1: a free index), when
    // the list last changed, and the hangars' plan.
    std::vector<VehicleClass> match_classes_;
    std::vector<std::pair<int, ShipMods>> derived_;  // per index past the battlefield's own
    double ship_classes_changed_at_ = -1e9;
    std::optional<HangarPlan> hangar_;
    HangarPlan world_hangar_;  // the open world's landing pads (set_world_pads)
    // A space battle's sides as watched this match (from when it goes live):
    // what space_telemetry reports, with the sums its averages come from.
    struct SpaceTally {
        SpaceSideTelemetry out;
        double aloft = 0, bots_aloft = 0, share = 0;  // summed over the samples
        int samples = 0, share_samples = 0;
    };
    std::array<SpaceTally, 2> space_tally_{};
    double space_sample_wait_ = 0;
    Phase vehicles_phase_ = Phase::warmup;
    std::vector<RangeTarget> targets_;
    std::vector<std::string> factions_;
    uint32_t tick_ = 0;
    uint32_t next_entity_ = 1;
    uint32_t next_bolt_ = 1;
    uint32_t next_pickup_ = 1;
    uint64_t rng_ = 0x574D5049434B5550ull;
    // The Lugjacks' and Jubilee Wheels' own (server_services.cpp): seeded afresh each run, so no
    // one can learn where a fixed sequence stands.
    std::mt19937_64 slot_rng_{std::random_device{}()};
    // Sabacc matches under way (server_sabacc.cpp): two seats, a player's
    // entity in each or 0 for the house.
    struct SabaccGame {
        uint32_t id = 0;
        std::string table;
        std::array<uint32_t, 2> seats{};
        std::array<std::string, 2> names;
        std::optional<SabaccMatch> match;
        int64_t stake = 0;
        bool practice = false;
        double turn_since = 0;   // when the turn under way began
        double act_at = 0;       // when the house (or the house for a slow player) moves next
        double next_set_at = -1;
        double over_at = -1;     // when the match ended (shown a while, then gone)
        std::array<int64_t, 2> paid{};
    };
    std::vector<SabaccGame> sabacc_games_;
    uint32_t next_sabacc_game_ = 1;
    uint32_t next_spawn_slot_ = 0;  // spreads spawns around a post
    double next_tick_time_ = 0;
    double now_ = 0;  // the clock as of the last update()
    // A longer gap than this between updates: the server wasn't listening
    // (its loop held up), so the rest isn't its clients' silence (update).
    static constexpr double unheard_gap = 0.5;
    double next_save_time_ = 0;
    bool started_ = false;
    std::optional<Vec3> cloning_facility_;
    std::vector<std::pair<std::string, Vec3>> cloning_facilities_;
    std::vector<MapZone> zones_;  // T9
    std::vector<StarportArea> starports_;  // admin report 275
    // docs/DUNGEONS.md, E4: the [gate]s, and each one's state: who it's open
    // to until when, its alarm's guards and the one carrying its key.
    std::vector<MapGate> gates_;
    struct GateState {
        std::map<std::string, double> open_until;  // player name -> now_ it shuts on them
        std::vector<uint32_t> guards;
        uint32_t key_carrier = 0;
        double eject_at = 0;              // a forge's: when its users are sent out (now_; 0: none)
        std::vector<std::string> eject;   // ...who
        bool used = false;                // a console's: its guards came
        bool satisfied = false;           // ...its Needs given once (a computer rebooted with its disk)
        std::set<std::string> given;      // ...who it gave its Item
    };
    // Flags consoles set (MapGate::Console::sets; a gate's Requires).
    std::set<std::string, std::less<>> flags_;
    void use_forge(Client& client, size_t index, const std::vector<Client*>& party);
    std::vector<GateState> gate_states_;
    double zone_clock_ = 0;
    // Zones a quest cleared (QuestReward::clears_zone), by name: until when
    // (now_) their hazard and damage are off.
    std::map<std::string, double, std::less<>> zone_clear_until_;
    bool zone_cleared(const MapZone& zone) const;
    std::vector<TownArea> towns_;
    std::map<std::string, Vec3> arrivals_;  // Stage 13: players expected from another planet
    std::optional<JoinTokenCheck> token_check_;  // with config_.auth_key
    // Characters that joined here with an account lately: back from a battle
    // (or reconnecting), their token's expiry and nonce aren't judged again,
    // but it must still be signed for the same account.
    struct KnownAccount {
        uint64_t account = 0;
        uint64_t until = 0;  // unix seconds
    };
    std::map<std::string, KnownAccount> known_accounts_;
    std::vector<uint32_t> wards_;           // E2: encounters' wards (set_npc_ward)
    // Stage 12: what specialists have put in the field, the companions
    // fielded, marks shown to a side, and the bazaar.
    struct Mark {
        uint32_t entity = 0;
        int team = -1;        // the side that sees it (-1: every player, outside a match; -2: only its owner)
        uint32_t owner = 0;
        double remaining = 0;
        uint8_t kind = 0;     // net::FieldMark::Kind
    };
    // A snare, toxin, tranquilizer or Marked for Death on an NPC (a creature or an outlaw).
    struct NpcEffect {
        uint32_t entity = 0;
        std::string id;
        double remaining = 0;
        double speed = 1;       // its walk and run speeds times this
        double dps = 0;         // damage a second
        DamageType type = DamageType::bio;
        uint32_t source = 0;
        bool tranquilized = false;
        double taken = 1;       // the damage it takes times this (the most of any, not stacked)
        double duration = 0;    // its whole length (a blinding's: impairment), 0: not kept
        std::string credit_archetype;  // a tactical's that left it (KillCredit), "": none
        std::string credit_profession{};  // the ability's that left it, "": none
    };
    std::vector<Deployable> deployables_;
    std::vector<Hazard> hazards_;
    std::vector<PendingStrike> strikes_;
    std::vector<ActiveCompanion> companions_;
    // Taunts (docs/COMPANIONS.md, 3): an NPC, the companion it's turned on, seconds left.
    struct Taunt {
        uint32_t npc = 0;
        uint32_t companion = 0;
        double remaining = 0;
    };
    std::vector<Taunt> taunts_;
    bool companion_striking_ = false;  // a companion's own hit (no Hunter's Mark on it)
    const NavGrid* companion_nav_ = nullptr;     // set_companion_navigation's
    std::shared_ptr<NavGrid> match_nav_;         // a match's own, worked out where companions go
    uint64_t match_nav_destroyed_ = 0;           // (what of the battlefield stood when it last looked: a hash)
    const NavGrid* companion_navigation();
    std::vector<Mark> marks_;
    std::vector<NpcEffect> npc_effects_;
    // NPC specials' tells (npc_special_tell): NPCs' field actions, each
    // until it runs out, and the serial each NPC's last went out with.
    struct NpcAction {
        net::FieldAction action;
        double remaining = 0;
    };
    std::vector<NpcAction> npc_actions_;
    // E3: bosses' circles on the ground (npc_special_marker, _field).
    struct BossHazard {
        uint32_t id = 0;
        uint32_t owner = 0;  // the NPC's
        std::shared_ptr<const NpcSpecial> special;
        int rank = 1;
        double raw = 0;
        Vec3 position;
        double delay = 0;      // s until it bursts (a marker) or starts burning (a field)
        double remaining = 0;  // a field's burning left
        double next_pulse = 0;
        bool field = false;
    };
    std::vector<BossHazard> boss_hazards_;
    struct BossTrap {
        uint32_t crystal = 0, victim = 0, owner = 0;
        std::shared_ptr<const NpcSpecial> special;
        int rank = 1;
        double raw = 0;
        double remaining = 0;
    };
    std::vector<BossTrap> boss_traps_;
    uint32_t next_boss_hazard_ = 1;
    void update_boss_hazards(double dt);
    std::map<uint32_t, uint8_t> npc_action_serials_;
    // Until when (perk_clock) an entity is spared another knockdown
    // (rest_knockdown), another special's stagger (rest_stagger), or
    // another dizzy stumble (rest_stumble).
    enum SpecialRest : int { rest_knockdown = 0, rest_stagger = 1, rest_stumble = 2 };
    std::map<std::pair<uint32_t, int>, double> special_rest_;
    std::map<uint32_t, std::pair<double, double>> npc_base_speed_;  // walk, run before effects
    std::vector<BazaarListing> bazaar_;
    std::vector<BazaarSale> bazaar_sales_;
    bool bazaar_loaded_ = false;
    TradeLedger trade_ledger_;  // sales between players, the last day's (player_sale_xp)
    // Player marks collected (pvp_mark_repeat), the galaxy's (on
    // bazaar_home): hunter's and mark's characters, and when (wall_now).
    std::map<std::pair<uint64_t, uint64_t>, int64_t> pvp_collected_;
    struct BountyMark {
        uint32_t hunter = 0;
        uint64_t job = 0;
        std::vector<uint32_t> entities;  // the outlaw first
        double retire_in = -1;           // once its job is over: seconds left (its body lies a while)
    };
    std::vector<BountyMark> bounty_marks_;
    std::vector<PostedBounty> posted_;
    bool posted_loaded_ = false;
    double bounty_tick_ = 0;
    uint64_t next_slice_job_ = 1;
    uint64_t next_listing_ = 1;
    uint64_t next_job_ = 1;
    uint32_t next_field_id_ = 1;
    double specialist_clock_ = 0;  // seconds of ticks (slice asks expire by it)
    double cohesion_pulse_ = 0;
};

} // namespace swbfo::core
