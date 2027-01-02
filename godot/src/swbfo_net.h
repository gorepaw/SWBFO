#pragma once

#include <atomic>
#include <chrono>
#include <limits>
#include <memory>
#include <mutex>
#include <thread>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>
#include <string>

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include "swbfo/core/bot.h"
#include "swbfo/core/client.h"
#include "swbfo/core/conquest.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/galaxy.h"
#include "swbfo/core/hub.h"
#include "swbfo/core/items.h"
#include "swbfo/core/nav.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/udp.h"
#include "swbfo/core/server.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/world.h"

namespace swbfo::godot_bindings {

// A game client (core::GameClient) over UDP. Call update() every frame.
// Positions are in game space (Godot's axes). It follows the server's
// transfers (from a hub to a battle and back): each one starts over with new
// entity ids, and get_generation() counts them.
class SwbfoClient : public godot::RefCounted {
    GDCLASS(SwbfoClient, godot::RefCounted)

public:
    // Simulated network trouble on this client's traffic, for testing
    // prediction. Call before start().
    void set_simulated_network(double latency_ms, double jitter_ms, double loss);
    // Places a building's floors and walls (an OS path to a .collision file
    // from swgtool export-building), at a Galaxies position and yaw in
    // degrees. Must match the server's buildings. Call before start().
    godot::Error add_building(const godot::String& collision_path, const godot::Vector3& position, double yaw_degrees);
    // The loadout outside a match (an OS path to a loadout file; see
    // game/loadouts/). Must match the server's. Call before start().
    godot::Error set_loadout(const godot::String& path);
    // A battlefield file (an OS path; see game/battlefields/), for a server
    // running a match on it. Must match the server's. Call before start().
    godot::Error set_battlefield(const godot::String& path);
    // Where battlefield files are (an OS path), for battles a hub sends us to:
    // <dir>/<name>.ini. Call before start().
    void set_battlefield_dir(const godot::String& path);
    // A join token from the accounts API, for a server started with --auth
    // (docs/BACKEND.md). Call before start().
    void set_join_token(const godot::String& token);
    // The character's look, for a server that hasn't seen it yet (net::Hello).
    void set_character_look(const godot::String& species, const godot::String& gender,
                            const godot::String& appearance);
    // Whether a character the server hasn't seen is made as a Game Master
    // (docs/GM.md; the server honors it for an admin account only).
    void set_game_master(bool gm);
    void set_fresh_character(bool fresh);
    // Lets a bot (core::Bot) drive the character instead of set_input.
    void set_bot(bool enabled);
    // `server` is "a.b.c.d:port". `bake_prefix` is an OS path to the terrain
    // bake the server uses (swgtool bake-terrain).
    godot::Error start(const godot::String& server, const godot::String& bake_prefix, const godot::String& name);
    // {forward, right, yaw, pitch, sprint, jump, fire, reload, secondary, weapon};
    // missing keys are 0/false. `secondary` throws a grenade.
    void set_input(const godot::Dictionary& controls);
    void update();
    void leave();

    godot::String get_status() const;
    bool is_spawned() const;
    int64_t get_entity_id() const;
    // The saved character's persistent id (0 if the server doesn't save).
    int64_t get_character_id() const;
    // Why the server refused the connection (status "refused").
    godot::String get_refusal() const;
    // Own character as drawn: {position, velocity, yaw, grounded, energy,
    // sprinting, weapon, rounds, reserve (-1: unlimited), heat, overheated,
    // reloading, grenades, health, alive,
    // life ("waiting", "alive" or "dead"), team (-1 outside a match),
    // loadout (index into the team's loadouts), kills, deaths, captures}.
    godot::Dictionary get_presented() const;
    // get_presented, get_player_status, get_field and get_match built once
    // a step (admin report 258: asked for dozens of times a frame) and
    // handed out read-only till the next; off, each call builds its own.
    void set_getter_cache(bool on);
    // Other characters: [{id, position, velocity, yaw, ..., health, alive, life, team, ...}].
    // Each one's entry is read-only, and the same Dictionary as last time
    // while nothing about them changed (admin report 258: a town's hundreds
    // built anew every frame, most of them standing still); off, every call
    // builds every entry anew.
    godot::Array get_remotes() const;
    void set_remote_cache(bool on);
    // get_bolts, take_impacts and take_explosions look each shot's owner up
    // in one copy of the remotes a call (admin report 258: a city battle's
    // every bolt, hit and blast copied every remote); off, one a shot.
    void set_shot_owners(bool on);
    // Projectiles in flight: others' bolts, and everyone's missiles and grenades:
    // [{owner, weapon, kind ("bolt", "missile" or "grenade"), position, velocity,
    // color, length, width}] (the looks come from the firing character's weapon).
    // Own bolts come from take_shots.
    godot::Array get_bolts() const;
    // Own bolts since the last call, to draw at once:
    // [{origin, directions (one per pellet), weapon, color, length, width}].
    // (Own missiles and grenades are drawn from get_bolts.)
    godot::Array take_shots();
    // Events since the last call: [{kind, attacker, victim, damage}]. Kinds
    // "hit" and "kill" are between entities (attacker 0: the world);
    // "captured" and "neutralized" have the team as attacker and the command
    // post as victim.
    godot::Array take_events();
    // Explosions since the last call: [{position, normal, radius, owner, effect,
    // light_color, light_radius}].
    godot::Array take_explosions();
    // The own loadout's triggered perks (docs/PERKS.md): {id, name, trigger,
    // where ("stance", "simulation", "server"), active, time, cooldown}.
    godot::Array get_perks() const;
    // Bolt impacts since the last call (for sparks and scorch marks):
    // [{position, normal, hit_character, effect, color}].
    godot::Array take_impacts();
    // The server's chat: lines arrived since the last call ({id, from, text,
    // kind, entity}; kind core::ChatKind's name: "global" (from "" is the
    // system's), "say", "yell", "emote", "whisper_in", "whisper_out",
    // "notice"; entity: who said it aloud, else 0), and typing one
    // (`target`: the entity aimed at, 0 none).
    godot::Array take_chat();
    void send_chat(const godot::String& text, int64_t target = 0);
    // A space battle's targeting: "next" (Lock Target tapped), "clear" (held),
    // or "lock" `vehicle` (Auto Target: the ship just hit).
    void send_target_request(const godot::String& action, int64_t vehicle = 0);
    // The Aim Assist option (space battles' starfighter lasers).
    void set_aim_assist(bool on);
    // A bug report (the pause menu's): false when not connected.
    bool send_bug_report(const godot::String& text, const godot::String& context,
                         const godot::PackedByteArray& shot = godot::PackedByteArray());
    // F11: a screenshot for the website (a WebP; an admin's only): false when
    // not connected, or too big. Its upload: get_bug_shot_upload.
    bool send_site_shot(const godot::PackedByteArray& shot, const godot::String& context);
    // A report on another player (the pause menu's Report Player; `reason` a
    // net::ReportReason's number): false when not connected.
    bool send_player_report(const godot::String& target, int64_t reason, const godot::String& text);
    godot::Dictionary get_bug_shot_upload() const;
    // Dropped health, ammo, dual and energy canisters on the ground:
    // [{id, kind, model, position, time_left}].
    godot::Array get_pickups() const;
    // The current loadout's secondary (a throwable): {name}, or empty.
    godot::Dictionary get_secondary() const;
    // The current loadout's held weapons, by slot (primary, sidearm; {} for an
    // empty slot): [{name, rounds_per_clip, heat_per_shot,
    // bolt_speed, bolt_life, bolt_color, bolt_length, bolt_width}].
    godot::Array get_weapons() const;
    double get_max_health() const;
    double get_max_shield() const;
    // The battlefield: {name, min_x, min_z, max_x, max_z (game space),
    // boundaries: [PackedVector2Array of (x, z)], teams:
    // [{name, loadouts: [{name, max_health, weapons: [names], secondary}]}], posts: [{name,
    // position, radius, capturable}]}; empty outside a match.
    godot::Dictionary get_battlefield() const;
    // Whether teams a and b don't fight: the same team, or a battlefield's
    // natives (team 2) and a side they're friends with.
    bool is_allied(int a, int b) const;
    // The match: {phase ("warmup", "live" or "ended"), time_left, tickets: [a, b],
    // dominant, victory_left, winner, posts: [{owner, holder, charge, contested}]};
    // empty outside a match.
    godot::Dictionary get_match() const;
    godot::Dictionary get_city_battle() const;  // docs/CITY_BATTLES.md
    // A city battle's ships' doors (bug report 96), moved `delta` seconds for
    // `people` (where each one we see stands) as the server moves them
    // (core::move_city_doors): how open each is, 0..1, by the battle's door
    // numbers (its ships' "doors" map them), for Bf2Map.animate_doors. Empty
    // with no ships.
    godot::PackedFloat32Array move_city_doors(double delta, const godot::PackedVector3Array& people);
    godot::Dictionary get_next_city_battle() const;  // bug report 24
    // Asks to spawn with one of our team's loadouts at a command post (indexes into
    // get_battlefield()), until the character spawns.
    void request_spawn(int64_t loadout, int64_t post);
    // How many times the server has sent us to another server.
    int64_t get_generation() const;
    // Why the last transfer couldn't be followed (e.g. a missing battlefield).
    godot::String get_session_error() const;
    // A hub's war terminals: [{name, position, radius}]; empty elsewhere.
    godot::Array get_recruiters() const;
    // The two sides a hub's battles are between.
    godot::PackedStringArray get_factions() const;
    // How the server's people look: Galaxies object templates; a remote's
    // look (1 and up) indexes these from 1.
    godot::PackedStringArray get_looks() const;
    // Queue for a battle on a side (0..3) at a war terminal; -1 leaves the queue.
    // Stage 11: `mode` is a game mode id ("conquest", "ctf", "1flag",
    // "deathmatch"), "assault" (a space battle) or "any".
    void queue(int64_t team, const godot::String& mode = "conquest", const godot::String& battlefield = "");
    godot::Array get_battle_choices() const;
    // The game modes: [{id, name}].
    godot::Array get_game_modes() const;
    // {queue ("none" or "queued"), team, in_queue, starts_in, battlefield,
    // notice_id, notice, credits, faction_points, experience, active_loadout,
    // switching_loadout, switch_progress, inventory_rev}.
    godot::Dictionary get_player_status() const;
    // Quartermasters in the hub: [{name, faction, position, radius}].
    godot::Array get_quartermasters() const;
    // Open-world vendors in the hub: [{name, kind, position, radius}].
    godot::Array get_vendors() const;
    // Shooting-range targets in the hub: [{id, name, position, health, max_health, alive}].
    godot::Array get_targets() const;
    // A match's vehicles: [{id, vehicle (its class: an index into the
    // battlefield's "vehicles"), position, velocity, yaw, pitch, health,
    // max_health, driver (entity; 0 empty), team, alive}].
    godot::Array get_vehicles() const;
    // Nearby lootable corpses: [{entity_id, name, position, items: [{slot, def_id, grade, mark}]}].
    godot::Array get_corpses() const;
    // Authoritative inventory, reputation & loadouts synced from the server.
    godot::Array get_inventory() const;
    godot::Dictionary get_reputation() const;
    godot::Array get_character_loadouts() const;
    godot::Array get_custom_loadouts() const;
    void save_loadout(int64_t slot_index, const godot::Dictionary& loadout);
    void copy_loadout(int64_t from_slot, int64_t to_slot);  // bug report 187
    // Ships (docs/SHIPS.md): the ship loadouts ([{slot_index, name,
    // chassis_id, part_ids: {slot: item id}}]); save one (in a hub); summon
    // ship loadout `slot` onto the pad we stand on (a space battle's).
    godot::Array get_ship_loadouts() const;
    void save_ship_loadout(const godot::Dictionary& loadout);
    void summon_ship(int64_t slot);
    // A space battle's summon pads ([{position, yaw, half_width,
    // half_length, team}]; [] elsewhere), and the one we stand on (an index
    // into them, -1: none).
    godot::Array get_hangar_pads();
    godot::Dictionary get_ship_classes() const;
    godot::Dictionary get_ship_class_looks() const;
    int64_t get_pad_here();
    void switch_loadout(int64_t slot_index);
    void buy_item(const godot::String& def_id, bool use_faction_points = true);
    void destroy_item(int64_t item_id);
    void take_loot(int64_t corpse_entity, int64_t slot = -1);
    void sell_item(int64_t item_id);
    void sell_all_junk();
    void use_item(int64_t item_id);
    // Quests. The hub's quest people: [{entity, name, position, giver}];
    // its mission terminals: [{index, name, position, radius}]; the journal:
    // {revision, active: [quest], completed: [title], offers: [quest],
    // offer_source, offer_serial}, a quest being {id, title, giver, summary,
    // steps: [text], step, count, needed, waypoint (or absent), credits,
    // experience, faction_points, items: [def id], mission, objects: [{index,
    // name, look, position, has_height, reach}] (a use step's not used yet),
    // choices: [def id] (reward items to choose one of), choosing (waits on it),
    // can_skip (its step is a battle that may be skipped), skip_to (what
    // skipping takes instead: a quest's title; empty: the step passes)}.
    godot::Array get_quest_npcs() const;
    godot::Array get_mission_terminals() const;
    // docs/DUNGEONS.md, E4: the planet's gate panels, as quest objects are
    // ([{quest_id ("gate:<index>"), index (0), name, look, position, has_height,
    // reach, shut}]): used with use_quest_object(quest_id, 0).
    godot::Array get_gate_panels() const;
    godot::Dictionary get_quests() const;
    // Our experience in each profession we have any in: [{id, xp}].
    godot::Array get_professions() const;
    // Our character's career (the Quest Log's Statistics): {"stats": {key:
    // count} (awards.h Career's keys), "medals": [{id, name, award, how,
    // need, weapon, times, level, next}] in Battlefront II's order (next: the
    // times the next level takes; 0 at Legendary)}.
    godot::Dictionary get_career() const;
    // Player structures (docs/HOUSING.md): their types (game/structures/
    // structures.ini and its export directory, OS paths), to put those the
    // server sends into the world; call before start().
    godot::Error set_structures(const godot::String& structures_ini, const godot::String& export_dir);
    // The structures standing, as the server sent them: [{id, type, position,
    // yaw, clear_radius}] (yaw in radians, about +Y; clear_radius: the trees
    // and rocks gone around it), and a number that changes when they do.
    // H2 adds type_name, owner, name (its sign's), state ("building",
    // "standing", "condemned"), ready_in (seconds left building), condition
    // (percent), locked (its doors shut to us) and doors ([Vector3]: each
    // doorway's middle at its sill, where its terminal answers).
    godot::Array get_structures() const;
    // H8g: the planet's cities for the map: [{name, position, radius, rank
    // (0 a settlement), registered, settlement}].
    godot::Array get_cities() const;
    // H11: the villagers standing in their houses: [{structure, name,
    // position, yaw, faction, species, gender, appearance, worn}], their
    // bodies from the roster built into the game, what they wear the server's.
    godot::Array get_villagers() const;
    int64_t get_structure_revision() const;
    // A structure type: {id, name, kind, lots, build_seconds, exported,
    // min_x, min_z, max_x, max_z, top} (its ground in its own space, facing
    // +Z); {} if unknown.
    godot::Dictionary get_structure_type(const godot::String& type_id) const;
    // A deed used (docs/HOUSING.md): put up its structure at `at`, turned
    // `quarter` quarter turns, or (check_only) ask whether it could stand
    // there. Returns the request's serial; take_place_reply gives the
    // newest one's answer once: {serial, ok, placed, reason, and blocker
    // (Vector3) and blocker_radius when the server says where what's in the
    // way is}, or {}.
    int64_t place_structure(int64_t item_id, const godot::Vector3& at, int64_t quarter, bool check_only);
    godot::Dictionary take_place_reply();
    // Any placement (docs/HOUSING.md, Placement overhaul): {item_id (a
    // deed), move (a structure's id), type and owner (a Game Master's
    // build), at, yaw (radians: a Game Master's kept, anyone else's to the
    // nearest quarter turn), check_only}. Returns its serial, as place_structure.
    int64_t request_placement(const godot::Dictionary& request);
    // The placement editor (docs/HUB_EDITOR.md): {action: "list" or
    // "move", kind, index, at (Vector3), yaw}. Returns its serial (0: not
    // connected); take_hub_edit_reply gives the newest one's answer once:
    // {serial, ok, message, entries: [{kind (its section's name: "npc",
    // "vendor"...), kind_id, index, name, position, yaw, has_yaw, file,
    // line}], nearest first}, or {}.
    int64_t request_hub_edit(const godot::Dictionary& request);
    godot::Dictionary take_hub_edit_reply();
    // Every structure type, as get_structure_type gives each.
    godot::Array get_structure_types() const;
    // A structure's terminal (net::StructureRequest): `action` 0 info, 1
    // mine (every planet's), 2 rename (`text`), 3 public, 4 private, 5/6
    // entry add/remove, 7/8 ban add/remove, 9/10 admin add/remove (`text` a
    // player), 11 transfer (`text`), 12 residence, 13 pay (`amount`), 14
    // redeed. take_structure_reply gives the newest answer once: {serial,
    // ok, message, lots_used, lots, structures: [{id, type, type_name,
    // kind, building, lots, name, owner, planet, position, state,
    // condition, is_public, residence, can_manage, is_owner, pool,
    // maintenance, repair, admins, entry, bans}]}, or {}.
    // H11: `note` is a Senate appeal's argument.
    bool structure_request(int64_t structure, int64_t action, const godot::String& text = {}, int64_t amount = 0,
                           const godot::String& note = {});
    godot::Dictionary take_structure_reply();
    // Decor (docs/HOUSING.md, Part 2): the pieces placed in structures near
    // us, [{structure, position, yaw (the structure's), pieces: [{id,
    // def_id, grade, name (its own, else ""), cell, local (its own space),
    // position (game space), yaw, pitch, roll}]}]; a piece turns by
    // Basis.from_euler(Vector3(pitch, yaw, roll)) (YXZ) in its structure's
    // space. And a number that changes when any does.
    godot::Array get_decor() const;
    int64_t get_decor_revision() const;
    // Resources (docs/HOUSING.md, Part 3): this planet's now (as the server
    // said), every one we've been told of (the vault's names and stats), a
    // count that goes up as either changes, and the Multi-Scanner's scan
    // over the planet's (store.scan_terrain's dictionary).
    godot::Array get_planet_resources() const;
    godot::Array get_known_resources() const;
    int64_t get_resources_version() const;
    // `resource_id`: the one pinned (generators' too, to find their spots);
    // empty: the best of the kind that's extracted by hand.
    godot::Dictionary scan_terrain(const godot::String& category, double x, double z, double radius,
                                   int64_t grid_n, const godot::String& resource_id = {}) const;
    // Where no resources can be extracted for buildings near (within
    // extract_structure_clearance, as the server judges it): for each of
    // n x n points, `step` apart from (min_x, min_z), row by row, 1 if so.
    godot::PackedByteArray no_extract_grid(double min_x, double min_z, double step, int64_t n) const;
    // A game-space point in a structure: {local (its own space), cell (its
    // room's; -1 outside them), floor (the floor's height under it in its
    // own space, if cell isn't -1)}; {} if there's no such structure.
    godot::Dictionary decor_point(int64_t structure, const godot::Vector3& at) const;
    // Decorating (net::DecorEdit: `action` 0 place an inventory item, 1
    // move a piece, 2 pick it up; `local` its own space). Returns the
    // serial; take_decor_reply gives the newest answer once: {serial, ok,
    // piece, message}, or {}.
    int64_t decor_edit(int64_t structure, int64_t action, int64_t id, const godot::Vector3& local, double yaw,
                       double pitch, double roll);
    godot::Dictionary take_decor_reply();
    // A storage container (net::ContainerRequest: `action` 0 open, 1 put an
    // inventory item in, 2 take a stored one out). Returns the serial;
    // take_container_sync gives the newest answer once: {serial, structure,
    // piece, ok, message, capacity, items: [{id, def_id, grade, mark,
    // quantity, custom_name}]}, or {}.
    int64_t container_request(int64_t structure, int64_t piece, int64_t action, int64_t item);
    godot::Dictionary take_container_sync();
    // A vendor (net::VendorRequest, H9: `action` 0 open, 1 stock an
    // inventory `item` at `amount` credits, 2 take a stocked `item` back,
    // 3 buy a stocked `item`, 4 pay `amount` into its pool, 5 name it
    // `text`). Returns the serial; take_vendor_sync gives the newest answer
    // once: {serial, structure, piece, ok, message, name, owner, mine,
    // selling, sales_tax, pool, upkeep, capacity, stock: [{id, def_id,
    // grade, mark, quantity, custom_name, color_json, price}]}, or {}.
    // (`tier`, H12: a city quartermaster's standing asked, a RepTier; 0 none.)
    int64_t vendor_request(int64_t structure, int64_t piece, int64_t action, int64_t item, int64_t amount,
                           const godot::String& text, int64_t tier = 0);
    godot::Dictionary take_vendor_sync();
    // A City Quest Terminal (net::CityQuestRequest, H12): `request` {structure,
    // piece, action (0 open, 1 post, 2 withdraw, 3 accept, 4 hand in), quest,
    // and to post: title, text, steps [{kind, target, label, count, where
    // (Vector3, if marked), radius}], credits, times, tier, items [inventory
    // ids]}. Returns the serial; take_city_quest_sync gives the newest answer
    // once: {serial, structure, piece, ok, message, city, standing, citizen,
    // mine_posted, mine_limit, city_posted, city_limit, xp_left, quests: [{id,
    // title, text, author, credits, items [{id, def_id, grade, mark, quantity,
    // custom_name}], times, open, tier, expires, mine, taken, done, steps
    // [{kind, target, label, count, where?, radius}]}], creatures [{id, name,
    // level}], villagers [{name, where}]}, or {}.
    int64_t city_quest_request(const godot::Dictionary& request);
    godot::Dictionary take_city_quest_sync();
    // Their flattened ground, for SwbfoTerrain.set_patches: [{x, z, yaw,
    // min_x, min_z, max_x, max_z, feather, feather_kind, height}].
    godot::Array get_terrain_patches() const;
    // Outside a match: the world's vehicle classes (game/vehicles/, an OS
    // path), as the server has them; call before start().
    godot::Error set_world_vehicles(const godot::String& dir);
    // Every planet's towns, from the galaxy file (game/hubs/galaxy.ini, an
    // OS path) and its hub files, as the servers have them; and a hosted
    // server's own hub file (optional: its planet's, ours at start), where
    // that isn't the galaxy's. Vehicles aren't solid to us on foot in a town
    // (core::vehicles_block_at); call before start().
    godot::Error set_town_areas(const godot::String& galaxy, const godot::String& hub);
    // The vehicle classes in play (the battlefield's in a match, else the
    // world's), as get_battlefield()["vehicles"] gives them.
    godot::Array get_vehicle_classes() const;
    // Their labels, by class (get_vehicle_classes' "label"s without the
    // rest: the reticle names a world vehicle by it each frame, admin report
    // 258, and every class's every field was built for it).
    godot::PackedStringArray get_vehicle_labels() const;
    godot::Array get_workbenches() const;
    godot::Dictionary get_bank() const;
    void service(int64_t action, const godot::String& id, int64_t amount, int64_t item_id);
    // The Lugjack (core/include/swbfo/core/slots.h): the last spin the server
    // rolled {serial, reels: [symbol x3], bet, payout}, and the machine's
    // rules {bets, weights, interval, rtp, pays: [{name, multiplier, shows}]}.
    godot::Dictionary get_slot_spin() const;
    godot::Dictionary get_slot_machine() const;
    // The Jubilee Wheel (core/include/swbfo/core/roulette.h): the last spin
    // {serial, pocket, spot, stake, payout}, and the wheel's rules {stakes,
    // wheel: [pockets clockwise from 0], blue: [bool x37], interval,
    // pays: {spot: credits back for a stake of 10, on a win and on the zero}}.
    godot::Dictionary get_roulette_spin() const;
    // The rescue beacon (admin report 275): {planet, starport} it takes you
    // to, and "here", the starport you stand in ("" none: Bind Here greyed out).
    godot::Dictionary get_beacon() const;
    godot::Dictionary get_roulette_wheel() const;
    // Sabacc (core/include/swbfo/core/sabacc.h, SabaccSync): the table you
    // sit at, your side deck, who's waiting there, and your match: {table,
    // deck, seekers: [{entity, name, stake}] (others), seeking, note, game, house, practice,
    // stake, opponent, you, turn, phase, set_number, sets_to_win, set_end,
    // set_winner, winner, played, boards: [[card], [card]], totals, standing,
    // tiebreaker, sets, hand: [card], their_hand, turn_left, payout, stakes};
    // a card is {type, kind, value, counted, from_hand, grade, label, choices}.
    godot::Dictionary get_sabacc() const;
    // The arcade cabinets (core/arcade.h, ArcadeSync): {revision, game, seed,
    // cabinet, over, score, here_place, galaxy_place, here, here_scores:
    // [[name, score]], galaxy_scores, best, note, cost}; and the steps of
    // your play `game` (SwbfoBrickbreaker.step's), in turn, for the server.
    godot::Dictionary get_arcade() const;
    void arcade_steps(int64_t game, const godot::PackedInt32Array& steps);
    // Groups (core/include/swbfo/core/groups.h, GroupSync): {leader ("" in
    // none), members: [{name, where, entity, leader}], invite_from, rolls:
    // [{id, def_id, grade, mark, seconds_left (counting down), choice
    // ("" yet, "need", "greed", "pass"), from}], trip_from, trip (a trip
    // offered: who's going where, docs/DUNGEONS.md E1; "" none)}. Answering
    // an invite (accept) or a trip, leaving, and rolling on a piece of loot
    // ("need", "greed", "pass").
    godot::Dictionary get_group() const;
    // Friends and ignores (docs/SOCIAL.md, SocialSync): {friends: [{name,
    // where ("" offline), online, mutual (they have you too), shown (on
    // your map), position (Vector3, y 0; shown only)}], ignores: [name]}.
    // Changed with the chat's /friend, /unfriend, /ignore, /unignore.
    godot::Dictionary get_social() const;
    void group_answer(bool accept);
    void trip_answer(bool accept);
    void group_leave();
    void loot_roll(int64_t roll_id, const godot::String& choice);
    // Stage 12: the specialist and companion professions. `action` is a
    // net::SpecialistRequest::Action; see core/include/swbfo/core/net/protocol.h.
    void specialist(int64_t action, const godot::String& id, int64_t target, const godot::Vector3& position,
                    int64_t amount, int64_t item_id, const godot::String& text);
    godot::Dictionary get_specialist() const;
    godot::Dictionary get_field() const;
    // The abilities, companions, droid modules and slices (specialists.ini), for screens.
    godot::Dictionary get_specialist_book(const godot::String& path);
    // The vault's revision (0 until the server has sent it).
    int64_t get_materials_revision() const;
    godot::Array get_materials() const;
    godot::PackedStringArray get_blueprints() const;  // `Blueprint = yes` schematics learned
    godot::Array get_presets() const;
    void gather_extract(const godot::String& category_name, const godot::String& resource_id = {});
    void harvest_corpse(int64_t corpse_entity);
    void salvage_item(int64_t item_id);
    void salvage_junk(const godot::PackedInt64Array& item_ids);  // the Salvage tab's "Salvage All Junk"
    void craft_item(const godot::String& schematic_id, const godot::PackedStringArray& resource_ids,
                    const godot::PackedInt64Array& enhancement_ids, int64_t exp_quality_pct, int64_t batch_count,
                    int64_t mark = -1);
    void dye_item(int64_t item_id, const godot::String& dye);
    void fit_augment(int64_t item_id, int64_t augment_id, int64_t socket);  // (docs/AUGMENTS.md)
    void save_recipe_preset(const godot::String& name, const godot::String& schematic_id,
                            const godot::PackedStringArray& resource_ids,
                            const godot::PackedStringArray& enhancement_defs, int64_t exp_quality_pct,
                            int64_t mark = -1);  // (`mark`: its Mk, -1 for the highest)
    void delete_recipe_preset(const godot::String& name);
    void talk_to(int64_t npc_entity);
    void use_quest_object(const godot::String& quest_id, int64_t index);
    void apply_quest_item(const godot::String& quest_id, int64_t entity);
    void choose_reward(const godot::String& quest_id, int64_t index);
    void skip_quest_step(const godot::String& quest_id);
    void report_screen_opened(const godot::String& screen);
    // The comm messages heard since the last call: [{quest_id, from, text}].
    godot::Array take_comms();
    void use_mission_terminal(int64_t index);
    void use_city_mission_terminal(int64_t structure, int64_t piece);
    void accept_quest(const godot::String& id);
    void abandon_quest(const godot::String& id);
    // The terrain bake (prefix) of the world the client is in now: a
    // battle's own (its battlefield's map), or the one start() was given.
    godot::String get_bake() const;
    // {ticks, snapshots, corrections, max_correction, rtt_ms}
    godot::Dictionary get_stats() const;
    // The ground at (x, z) under height `below` (by default, the highest).
    double get_ground_height(double x, double z, double below) const;
    double get_swim_floor(double x, double z, double y = std::numeric_limits<double>::infinity()) const;
    // The lowest a camera may be at (x, z) under `below`: the ground there or the
    // water's surface over it (World::view_floor_at).
    double get_view_floor(double x, double z, double below) const;
    // Where along from..to (0..1) the segment first hits the world (terrain,
    // buildings, a map's props), as a shot would; -1 if nothing.
    double raycast(const godot::Vector3& from, const godot::Vector3& to) const;
    // Where a quest object at `at` stands (core::quest_object_floor: on the
    // floor at or below its height, else the ground there, whoever looks);
    // y NaN if there's no world yet.
    godot::Vector3 quest_object_floor(const godot::Vector3& at, bool has_height) const;
    // Where one on its floor is drawn and its rotation.y, [Vector3, float]
    // (core::quest_object_against_wall: its back to a wall as wide as it).
    godot::Array quest_object_against_wall(const godot::Vector3& floor_at) const;
    // The same: {"t": 0..1, "part": the destructible it struck (a capital
    // ship's system, its hull's section, a barricade), -1 for none}; empty
    // if nothing (admin report 356: whether the reticle's ray meets a part's
    // own shape, not only its box).
    godot::Dictionary raycast_part(const godot::Vector3& from, const godot::Vector3& to) const;
    // The lift feet at `feet` stand in: {"up": bool, "down": bool, "floors": n}
    // (whether it goes a floor up or down from here); empty if none.
    godot::Dictionary lift_at(const godot::Vector3& feet) const;
    // Whether a point is on the battlefield (its bounds and boundaries);
    // true outside a match.
    bool in_battlefield(const godot::Vector3& point) const;

protected:
    static void _bind_methods();

private:
    double now() const;
    core::GameClient* client() const { return session_ ? &session_->client() : nullptr; }
    // The world the client is in now (see get_bake()).
    const core::World* world() const { return session_ ? &session_->world() : world_.get(); }
    const std::optional<core::Battlefield>& battlefield() const;
    const core::Loadout& loadout() const;
    // An entity's loadout, by team and loadout index.
    const core::Loadout& loadout_of(int team, int loadout) const;
    // What an entity fires with now: its vehicle's guns while it drives,
    // else its loadout's. remotes: client()->remotes() if already made (a
    // getter's, made once for all its bolts); null makes them anew.
    const core::Loadout& weapons_of(uint32_t entity,
                                    const std::vector<core::GameClient::Remote>* remotes = nullptr) const;
    // The remotes for a getter's weapons_of calls: made at most once a call
    // (set_shot_owners; off, null: each weapons_of call makes them anew).
    const std::vector<core::GameClient::Remote>* owners_once(
        std::optional<std::vector<core::GameClient::Remote>>& made) const;
    bool shot_owners_once_ = true;

    std::chrono::steady_clock::time_point start_time_ = std::chrono::steady_clock::now();
    core::net::ImpairedLink::Settings impairment_;
    // get_specialist_book's last book: the datapad's companions' fielded stats
    // (companion_stats, docs/COMPANIONS.md).
    std::shared_ptr<const core::SpecialistBook> companion_book_;
    std::vector<float> city_doors_;  // move_city_doors'
    // get_vendors', get_quest_npcs' and get_mission_terminals' lists as last
    // built (bug report 99: a town's hundreds, built anew every frame), kept
    // while the client and its places_version (and what else they read) are
    // the same; each call gets its own copy of the list.
    struct PlacesList {
        const void* client = nullptr;
        uint64_t version = ~uint64_t(0);
        bool flag = false;
        godot::Array list;
    };
    mutable PlacesList vendors_list_, quest_npcs_list_, terminals_list_;
    // The own-state getters' answers this step (set_getter_cache).
    struct OwnCache {
        uint64_t step = ~uint64_t(0);
        const void* session = nullptr;
        godot::Dictionary value;
    };
    mutable OwnCache presented_cache_, status_cache_, field_cache_, match_cache_;
    // get_remotes' entries as last built, by entity (set_remote_cache): kept
    // while the remote's state and spectating are the same, for the same
    // session, generation and loadouts (remotes_epoch_).
    struct RemoteEntry {
        core::net::EntityState state;
        bool ghost = false;
        uint64_t pass = 0;
        godot::Dictionary value;
    };
    mutable std::unordered_map<uint32_t, RemoteEntry> remote_cache_;
    mutable const void* remote_cache_session_ = nullptr;
    mutable int remote_cache_generation_ = -1;
    mutable uint64_t remote_cache_epoch_ = ~uint64_t(0);
    mutable uint64_t remote_cache_pass_ = 0;
    // get_quests' answer as last built, and what it was built from.
    mutable std::optional<core::net::QuestSync> quests_kept_;
    mutable godot::Dictionary quests_value_;
    // How each bolt in flight looks, by its id (get_bolts).
    struct BoltLook {
        const core::WeaponDef* weapon = nullptr;
        uint64_t pass = 0;
        godot::Dictionary value;
    };
    mutable std::unordered_map<uint32_t, BoltLook> bolt_looks_;
    mutable uint64_t bolt_pass_ = 0;
    uint64_t remotes_epoch_ = 0;  // what an entry's weapon fields read changed: set_loadout(), set_battlefield()
    bool remote_cache_on_ = true;
    godot::Dictionary build_remote(const core::GameClient::Remote& remote, bool ghost) const;
    uint64_t step_ = 0;  // what they say may have changed since: update(), set_input(), set_loadout()...
    bool getter_cache_ = true;
    godot::Dictionary from_cache(OwnCache& cache, godot::Dictionary (SwbfoClient::*build)() const) const;
    godot::Dictionary build_presented() const;
    godot::Dictionary build_player_status() const;
    godot::Dictionary build_field() const;
    godot::Dictionary build_match() const;
    core::Heightfield ground_;
    std::vector<std::pair<core::BuildingCollision, core::Placement>> buildings_;
    core::Loadout loadout_;
    std::optional<core::Battlefield> battlefield_;
    std::vector<core::VehicleClass> world_vehicles_;
    std::shared_ptr<const std::map<std::string, std::vector<core::GroundCircle>>> town_areas_;  // set_town_areas
    std::string battlefield_dir_;
    std::string join_token_;
    std::string species_, gender_, appearance_;
    bool gm_ = false;  // a new character made as a Game Master (net::Hello::gm)
    bool fresh_ = false;  // just made in the creator (net::Hello::fresh)
    std::unique_ptr<core::Bot> bot_;
    int bot_generation_ = 0;
    std::shared_ptr<const core::NavGrid> navigation_;  // the bot's, for the current battlefield
    std::shared_ptr<const core::StructureBook> structures_;
    std::string bake_;
    std::unique_ptr<core::World> world_;  // the hub's (or the only server's)
    std::unique_ptr<core::net::UdpLink> udp_;
    std::unique_ptr<core::net::ImpairedLink> impaired_;
    std::unique_ptr<core::ClientSession> session_;
};

// A game server (core::GameServer) over UDP, hosted inside Godot. The
// standalone swbfo_server runs the same server without Godot.
class SwbfoServer : public godot::RefCounted {
    GDCLASS(SwbfoServer, godot::RefCounted)

public:
    ~SwbfoServer() override;

    // Saves characters in this SQLite file (an OS path). Call before start().
    void set_database(const godot::String& path);
    // As SwbfoClient.add_building. Call before start().
    godot::Error add_building(const godot::String& collision_path, const godot::Vector3& position, double yaw_degrees);
    // As SwbfoClient.set_loadout. Call before start().
    godot::Error set_loadout(const godot::String& path);
    // Runs a conquest match on this battlefield (as SwbfoClient.set_battlefield).
    // Call before start().
    godot::Error set_battlefield(const godot::String& path);
    // Adds bots, connected like players, when the server starts (locked to Hard difficulty).
    void set_bots(int64_t count);
    // Makes the server a hub (a hub file, an OS path; see game/hubs/): its
    // war terminals queue players for battles it launches. Call before start().
    godot::Error set_hub(const godot::String& path);
    // Stage 13: hosts every planet a galaxy file names (an OS path; see
    // game/hubs/galaxy.ini), each a hub on its own world server, with
    // starships between them. The first is this server's (set_hub's hub and
    // start()'s bake should be its). Call before start().
    godot::Error set_galaxy(const godot::String& path);
    // Loads the item catalog for hub inventory, quartermasters, and loadouts.
    godot::Error set_catalog(const godot::String& catalog_ini, const godot::String& bf2_items_dir);
    // Loads the profession roster (game/professions/professions.ini): players
    // earn experience and what they've learned from trainers applies.
    godot::Error set_professions(const godot::String& path);
    // The world's vehicle classes (game/vehicles/), for a server without a
    // battlefield: players call them from their items.
    godot::Error set_world_vehicles(const godot::String& dir);
    godot::Error set_crafting(const godot::String& resources_path, const godot::String& schematics_path);
    // `spawn` is where new characters start, in Galaxies coordinates (x, z).
    godot::Error start(int64_t port, const godot::String& bake_prefix, const godot::Vector2& spawn);
    void update();
    // After start(): runs update() on a thread of its own from now on, so the
    // world servers keep their 30 Hz whatever the game's frame rate (update()
    // then does nothing). stop() ends it.
    void run_in_background();
    // Saves every connected character and shuts the server down.
    void stop();
    int64_t get_client_count() const;
    int64_t get_port() const;
    // Whether its first update since start() is done: on that pass a hub
    // puts its people up and populates its world, a galaxy every planet's
    // (a minute or so for all 11), and nobody's Hello is answered till it's
    // over. A hosted session's client waits for it (game_session.gd) rather
    // than timing out unanswered. Lock-free: it doesn't wait on that pass.
    bool is_ready() const;

protected:
    static void _bind_methods();

private:
    void update_now();

    std::chrono::steady_clock::time_point start_time_ = std::chrono::steady_clock::now();
    std::thread worker_;                 // run_in_background()'s
    std::atomic<bool> running_{false};
    std::atomic<bool> ready_{false};     // is_ready()'s: its first update since start() done
    mutable std::mutex mutex_;           // the servers, between the worker and the game's calls
    std::string database_;
    core::Heightfield ground_;
    std::vector<std::pair<core::BuildingCollision, core::Placement>> buildings_;
    core::Loadout loadout_;
    std::optional<core::Battlefield> battlefield_;
    int bot_count_ = 0;
    core::BotSkill bot_skill_;
    std::unique_ptr<core::World> world_;
    std::unique_ptr<core::SqliteCharacterStore> store_;
    std::unique_ptr<core::net::UdpLink> udp_;
    std::unique_ptr<core::GameServer> server_;
    std::unique_ptr<core::BotPlayers> bots_;
    std::optional<core::HubConfig> hub_config_;
    core::ItemCatalog catalog_;
    bool has_catalog_ = false;
    core::ProfessionBook professions_;
    bool has_professions_ = false;
    core::SpecialistBook specialists_;  // Stage 12: specialists.ini, next to professions.ini
    bool has_specialists_ = false;
    std::vector<core::VehicleClass> world_vehicles_;
    core::CraftingBook crafting_;
    bool has_crafting_ = false;
    core::UdpHubNetwork hub_network_;
    std::unique_ptr<core::Hub> hub_;
    std::optional<core::GalaxyConfig> galaxy_config_;  // Stage 13
    std::unique_ptr<core::Galaxy> galaxy_;
};

} // namespace swbfo::godot_bindings
