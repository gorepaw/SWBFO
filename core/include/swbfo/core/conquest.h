#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/loadout.h"
#include "swbfo/core/vec3.h"
#include "swbfo/core/vehicle.h"
#include "swbfo/core/world.h"

namespace swbfo::core {

// A command post: a capture region that, while a team holds it, is where
// that team's soldiers can spawn.
struct CommandPost {
    std::string name;   // its map's (Battlefront's object name): what holograms and vehicle spawns go by
    std::string label;  // what players see it called (a battlefield's PostName), or empty: its name
    Vec3 position;              // game space; only x and z matter
    double radius = 10;         // m: the capture region, a circle on the ground
    int owner = -1;             // team holding it at the start, or -1: neutral
    bool capturable = true;
    double neutralize_time = 12;  // NeutralizeTime: seconds for one soldier to take it from its owner
    double capture_time = 10;     // CaptureTime: seconds for one soldier to take it once it's neutral
    double spawn_radius = 6;      // m: without spawn points, soldiers spawn on a ring this far from the post
    std::vector<Vec3> spawn_points;  // game space (x, z, and y if spawn_heights); used in turn
    // The spawn points' heights are given: soldiers spawn on the surface
    // there (a walkway, a bunker's floor), not on the terrain.
    bool spawn_heights = false;
    // How high the capture region reaches (game y): soldiers above or below
    // it (on the hill over a bunker) don't count. The position's y is its
    // middle.
    double low = -1e9, high = 1e9;
    // Where its console stands (Battlefront's post object), game space, if
    // the map says: on the floor the post is fought over. Its middle can be
    // nowhere to stand (Mustafar's CP5, out over the lava past a wall), and
    // its middle height nearer a roof no one reaches than that floor.
    std::optional<Vec3> console;
    // Where natives friendly to its owner spawn (Battlefront's AllyPath):
    // game space, heights given.
    std::vector<Vec3> ally_spawn_points;
    // Orbital Assault: its owner's hangar, aboard its capital ship (lifted
    // from a space map): it can't be taken, doesn't count for the bleed or
    // for holding every post, and goes neutral when its ship is lost.
    bool aboard = false;

    bool contains(Vec3 point) const;
    const std::string& shown_name() const { return label.empty() ? name : label; }
};

// An area bots keep out of when they can (Battlefront's AI barriers): a
// convex quadrilateral on the ground, game space (only x and z matter).
struct Barrier {
    std::array<Vec3, 4> corners;

    bool contains(Vec3 point) const;
};

// A region of space where soldiers die (Battlefront's death regions: a
// chasm, the bottom of a shaft): a box, sphere or cylinder, placed and
// turned. Game space.
struct DeathRegion {
    enum class Shape : uint8_t { box, sphere, cylinder };
    Shape shape = Shape::box;
    Vec3 center;
    // ASSUMPTION: Battlefront's region sizes are half sizes: a box's half
    // extents, a sphere's radius (x), a cylinder's radius (x) and half
    // height (y).
    Vec3 size;
    std::array<double, 9> basis{1, 0, 0, 0, 1, 0, 0, 0, 1};  // row-major; its columns are the region's axes
    // A death region there only while destructible `while_standing` stands
    // (Tantive IV's turbine, stopped while its console is destroyed); -1:
    // always.
    int while_standing = -1;
    // One a timer turns on and off (the Death Star's trash compactor,
    // deadly while its walls close): first on `first` seconds into the
    // battle, for `on` seconds, then off for `off`, and again. on 0: always.
    double first = 0, on = 0, off = 0;
    bool characters_only = false;  // optional `characters` keyword: only kills on-foot units, not flyers

    bool contains(Vec3 point) const;
    // Whether a body (an upright cylinder of `radius` and `height`, feet at
    // `feet`) reaches into it. A cylinder here is the unit one scaled on each
    // axis, as Battlefront scales its regions: an ellipse x by z across, so
    // a capture region 0.1 m one way and 3 m the other is a slab across a
    // doorway, which whoever walks through touches. (contains keeps a
    // cylinder round, radius x, for death regions.)
    bool touches(Vec3 feet, double radius, double height) const;
    // Whether it's on at `clock` seconds into the battle (its timer's doing).
    bool on_at(double clock) const;
};

// A region that hurts the soldiers in it, `rate` health a second, whatever
// their armor (Battlefront's damage regions, always on: Mustafar's lava,
// the vacuum round Polis Massa's halls, some of Felucia's plants).
struct DamageRegion {
    DeathRegion where;  // its shape and place, as a death region's
    double rate = 0;
    // What a vehicle in it loses a second (Battlefront's vehiclescale: the
    // lava's, 200 times its rate; none for Polis Massa's vacuum, which names
    // only soldiers). Its crew, inside, lose nothing to it.
    double vehicle_rate = 0;
};

// A door (Battlefront's "door" class: Polis Massa's, Tantive IV's,
// Mustafar's...). It opens while a living soldier is within `radius` of its
// trigger (the class's AnimationTrigger: a hardpoint and a radius) and
// shuts when none is, taking `open_time` (its opening clip's length) either
// way. Shut more than halfway, it stops shots and blasts across its box (the
// door model's collision, in its place). Soldiers pass it either way: it's
// open by the time one reaches it. A locked door (IsLocked) isn't one of
// these: its collision is the map's, and it stays shut.
struct Door {
    Vec3 trigger;
    double radius = 3;
    double open_time = 1;
    DeathRegion box;  // a box: center, half extents, axes

    bool triggered_by(Vec3 feet) const;
    // Where along a..b (0..1) the segment enters its box, if it does.
    std::optional<double> hit(Vec3 a, Vec3 b) const;
};

// Something that can be destroyed (Battlefront's "destructablebuilding":
// Coruscant's library stacks, Kamino's consoles, Kashyyyk's wooden
// barricades...). Its collision is the map's triangles of its part
// (MapCollision::Triangle::part), gone once it's destroyed, when its wreck's
// take their place. Shots that hit it and blasts that reach its bounds hurt
// it; at no health it's destroyed, and its own explosion goes off. It stands
// again when the next match starts.
struct Destructible {
    std::string name;
    double max_health = 100;
    Vec3 center;     // of its bounds (game space, axis-aligned)
    Vec3 half_size;  // its bounds' half extents
    // Its explosion (ExplosionName's): this much damage within `inner`,
    // falling to nothing at `outer`.
    double explosion_damage = 0, explosion_inner = 0, explosion_outer = 0;
    // Teams that want it destroyed (a battlefield's `Objective = <name>
    // <team number>`): their bots, with no one to shoot, shoot it when they
    // see it (Kashyyyk's gate panel and barricades, the Empire's).
    std::vector<int> attackers;
    // Health a second it mends (a mission script's doing: Tantive IV's
    // turbine console); destroyed, it grows back from nothing and stands
    // again once whole. 0: it stays destroyed until the next match.
    double regen = 0;

    // The nearest point of its bounds to `point`.
    Vec3 nearest(Vec3 point) const;
    // Battlefront's 999999: a capital ship's hull piece, there only for its
    // ship's shield to take what's shot at it; its own health never goes down.
    bool invulnerable() const { return max_health >= 999999; }
};

// A health or ammo droid (Battlefront's "powerupstation" class: its
// com_item_healthrecharge and com_item_weaponrecharge). Every `delay` seconds
// each living soldier within `radius` gets `health` health and `ammo` of
// each weapon's full ammunition back (a fraction: 1 fills it), as the class's
// PowerupDelay, SoldierHealth and SoldierAmmo say. ASSUMPTION: SoldierAmmo
// is that fraction (the ammo droid's is 1.0, every 2 s), and a droid whose
// class sets no Radius reaches `default_radius`.
struct PowerupStation {
    static constexpr double default_radius = 3.0;
    static constexpr double default_max_health = 600.0;
    static constexpr double hit_radius = 0.75;
    static constexpr double hit_height = 1.6;
    Vec3 position;  // game space, at its feet
    double radius = default_radius;
    double delay = 1;
    double health = 0;
    double ammo = 0;
    double max_health = default_max_health;

    // Whether a soldier standing at `feet` is in its reach (a story above or
    // below it isn't).
    bool reaches(Vec3 feet) const;
};

// Dropped pickups left by dead soldiers (Battlefront's com_inf_default drop
// table and powerupitem classes in ingame.lvl): small and large health
// canisters, ammo canisters, dual health+ammo packs, and stamina packs.
// Offense and defense buffs wait until temporary buffs exist.
enum class PickupKind : uint8_t {
    health_small = 0,  // com_item_powerup_health25:  +100 health (0.15)
    health_large = 1,  // com_item_powerup_health100: +200 health (0.08)
    ammo = 2,          // com_item_powerup_ammo:      +1 clip (0.25)
    dual = 3,          // com_item_powerup_dual:      +200 health, +2 clips (0.08)
    energy = 4,        // com_item_powerup_energy:    +150 stamina (0.10)
};
inline constexpr size_t pickup_kind_count = 5;

// How near a soldier walks to pick up a dropped canister (ASSUMPTION:
// Battlefront's powerupitem ODF sets no radius).
inline constexpr double pickup_radius = 1.2;

struct PickupDef {
    PickupKind kind = PickupKind::health_small;
    const char* name = "";   // Battlefront class name
    const char* model = "";  // GeometryName in ingame.lvl
    double probability = 0;  // DropItemProbability in com_inf_default
    double health = 0;       // SoldierHealth
    int ammo_clips = 0;      // SoldierAmmo (clips)
    double energy = 0;       // SoldierEnergy
    double lifespan = 30;    // LifeSpan, seconds
};

const PickupDef& pickup_def(PickupKind kind);
// Rolls Battlefront's com_inf_default drop table for `roll` in [0, 1).
// Returns nullopt when nothing drops (~34% of deaths).
std::optional<PickupKind> roll_pickup(double roll);

struct Team {
    std::string name;
    // Loadouts its soldiers can spawn with: a stand-in for testing until the
    // hub sends each player's own gear.
    std::vector<Loadout> loadouts;
    // Its Battlefront side ("all", "imp", "rep", "cis"), for the vehicles
    // its posts give it: a [team]'s Side, or from its name.
    std::string side;
};

// The team natives play on: the third, after a battlefield's two.
inline constexpr int natives_team = 2;

// A battlefield's natives (Battlefront's "locals": Mos Eisley's Jawas,
// Endor's Ewoks, Geonosis's Geonosians, Kashyyyk's Wookiees, Jabba's
// palace's Gamorrean guards): `count` bots on the natives' team, friends
// of the sides in `friends` (team indices: Jawas both, Gamorreans none)
// and enemies of the rest. They spawn at the ally spawn points of posts a
// friend holds; on a map with none (Jabba's palace), at neutral posts.
// They don't capture posts and cost no reinforcements.
struct Natives {
    Team team;              // their name and loadouts
    std::string look;       // their model: a character (characters/<look>), or "species:<id>"
    int count = 0;
    std::vector<int> friends;
    // Reinforcements a native's death costs each friendly side in Conquest
    // (TicketCost; 0: none, so a side's natives fight for it for free).
    double ticket_cost = 0;
};

// Where a conquest match is fought: a bounded part of a planet, two teams
// and their test loadouts, and the command posts they fight over.
// Where a vehicle comes from (Battlefront's vehicle spawn): whoever holds
// its post gets one there, of their class (none for a team without one).
// One destroyed, or abandoned away from it for `expire_time`, comes back
// after `respawn_time`.
struct VehicleSpawn {
    std::string name;
    Vec3 position;  // game space, on the ground
    double yaw = 0;
    int post = -1;  // an index into the posts; -1: always the first team's (or turret_team)
    std::array<int, 2> vehicle{-1, -1};  // per team, an index into Battlefield::vehicles
    int turret_team = -1;  // for [turret]: 0 or 1 automated defense team, -1 neutral/any
    double respawn_time = 45;  // SpawnTime
    double expire_time = 40;   // ExpireTimeField
};

struct TurretChair {
    std::string name;
    Vec3 position;
    double yaw = 0;
    int team = -1;
};

// A capital ship's shield (Battlefront's LinkedShields): a pool its targets
// share, taking what's shot at them first, growing back `add_shield` a second
// shared out among them (each grows its own share, and a hit on one sets
// them all to it); empty, its controller (the shield generator) goes with
// it. Its controller destroyed, it's down. Battlefront's class gives 200000
// and 10000; a map's script may give its own (`ShieldPool = <controller>
// <max> <add>`). The share is of every object its script lists (`objects`),
// found here or not, as Battlefront's AddShield is addShield / table.getn(objs).
struct ShieldLink {
    int controller = -1;
    std::vector<int> targets;
    double max_shield = 200000;
    double add_shield = 10000;
    size_t objects = 0;  // 0: as many as its targets
};

struct DestroyLink {
    int source = -1;
    std::vector<int> targets;
};

struct TurretMainframe {
    int destructible = -1;
    std::vector<std::string> turrets;
};

struct SpaceSystem {
    int destructible = -1;
    int owner_team = -1;
    std::string kind;
    double points = 0;  // its map's (Battlefront's), rescaled by a battlefield's SystemPoints
    std::string label;
    // Orbital Assault: the reinforcements its destruction costs its side
    // (its share of SystemTickets, by Battlefront's points). 0 elsewhere.
    double tickets = 0;
};

// Orbital Assault (docs/ORBITAL_ASSAULT.md): a side's capital ship, lifted
// out of a space battlefield (`CapitalShip = <team 1|2> <space battlefield
// file> x y z yaw`) and hung over a ground one. What came with it (its
// destructibles, systems, hangar post, loaners, turrets, landing region,
// collision) is in the Battlefield's own lists, moved into place; this is
// where it came from, for drawing its models (the space map's objects inside
// `box`, moved the same way).
struct CapitalShip {
    int team = -1;
    std::filesystem::path source;  // the space map's bake prefix (its .objects.json, .collision)
    // The ship's box in the space map (game space there, axis-aligned).
    Vec3 box_min, box_max;
    // The move: turned `yaw` (a game yaw) round `anchor` (its hangar's
    // middle in the space map), then `anchor` taken to `at`.
    Vec3 anchor, at;
    double yaw = 0;
    // What became of the space map's destructibles and doors (by their
    // index there): their index in this battlefield, or -1 (left behind).
    // The client draws the ship from the space map's objects with these.
    std::vector<int> destructibles, doors;

    // A point of the space map where it is now.
    Vec3 place(Vec3 source_point) const;
    // A game yaw in the space map, now.
    double turn(double source_yaw) const { return source_yaw + yaw; }
    // Whether `point` (game space, now) is within the ship's box, moved.
    bool contains(Vec3 point) const;
};

// A landing pad on the ground (Orbital Assault's `Pad = x z yaw
// large|small`): a pilot summons a ship there while their side holds its
// post (the nearest).
struct GroundPad {
    Vec3 position;  // game space, on the ground
    double yaw = 0;
    bool large = false;
    int post = -1;
};

// What Battlefront II's Space Assault gives a critical system or frigate (a
// ship's engines share it): a battlefield's SystemPoints rescales from it.
inline constexpr double battlefront_system_points = 18;

// Battlefront II's game modes a battle is fought in. Conquest and Space
// Assault are the battlefield's own; the others take their command posts
// (spawn points only, in the flag modes and Deathmatch) and flags from the map's
// other mode layers (`Mode = <id> <map file>` in a battlefield file).
// Hero Assault waits for heroes (Jedi / the Force are parked).
enum class GameMode : uint8_t {
    conquest = 0,       // hold posts, bleed the other side's reinforcements
    space_assault = 1,  // points for kills and ship systems (a space battlefield's)
    ctf = 2,            // two flags: carry theirs to your home region
    one_flag = 3,       // one neutral flag: carry it home to your own base
    deathmatch = 4,     // spawn-only posts, first side to the kill limit wins
    // 5 was XL (Battlefront's bigger-team deathmatch), dropped from the game:
    // never reused (old telemetry may hold it).
    // Ours (docs/ORBITAL_ASSAULT.md): Conquest on a ground battlefield with
    // each side's capital ship overhead, whose systems cost reinforcements.
    orbital_assault = 6,
};
inline constexpr size_t game_mode_count = 7;
// Whether `mode` is one of the game's (below game_mode_count, and not XL's 5).
inline constexpr bool known_game_mode(uint8_t mode) { return mode < game_mode_count && mode != 5; }
// Orbital Assault's defaults (docs/ORBITAL_ASSAULT.md, Part 5): reinforcements
// a side, what a capital ship's systems cost together, and its loss on top.
inline constexpr double orbital_tickets = 500;
inline constexpr double orbital_system_tickets = 150;
inline constexpr double orbital_ship_loss_tickets = 50;
// Its id in battlefield files and battle ids ("conquest", "assault", "ctf",
// "1flag", "deathmatch", "orbital"), and its name for people ("Capture the Flag").
std::string_view game_mode_id(GameMode mode);
std::string_view game_mode_name(GameMode mode);
std::optional<GameMode> parse_game_mode(std::string_view id);
// The queue a mode is played from: the flag modes share Capture the Flag's
// (each battlefield has Battlefront's one or the other, so a queue of its
// own would halve both), each other mode its own.
GameMode queue_mode(GameMode mode);

// A flag (Battlefront's ctf and 1flag layers' "flag" objects). In two-flag
// CTF each side has one at home; in one-flag CTF one neutral flag waits in
// the middle.
struct Flag {
    int owner = -1;  // team whose flag it is; -1: neutral (one-flag)
    Vec3 home;       // game space, where it stands (and comes back to)
};

// Where a team scores by bringing a flag (Battlefront's capture regions:
// Team1FlagCapture...): a region, as a death region's shape.
struct FlagCapture {
    int team = 0;
    DeathRegion where;
};

// How near a soldier walks to take a flag (ASSUMPTION: Battlefront's
// com_item_flag has no radius we know of; one this size feels like its).
inline constexpr double flag_pickup_radius = 1.5;
// The carrier's body, as a capture region's reached (DeathRegion::touches):
// a soldier's (MoveParams' radius; standing height).
inline constexpr double flag_carrier_radius = 0.3;
inline constexpr double flag_carrier_height = 1.8;
// Seconds a dropped flag lies before it goes home on its own (ASSUMPTION:
// Battlefront's is about this).
inline constexpr double flag_return_time = 30.0;

struct Battlefield {
    std::string name;
    // The mode this battlefield is set up for (load_battlefield's), and the
    // modes its file offers: conquest (or space assault) always, then each
    // `Mode = ` line's.
    GameMode mode = GameMode::conquest;
    std::vector<GameMode> modes{GameMode::conquest};
    std::vector<Flag> flags;
    std::vector<FlagCapture> flag_captures;
    int capture_limit = 5;     // flag modes: captures to win (Battlefront's captureLimit)
    int kill_limit = 50;       // Deathmatch: kills to win (KillLimit)
    int team_size = 0;         // > 0: soldiers per team this mode wants (TeamSize), over the hub's
    // Seconds a flag or Deathmatch battle lasts at most (TimeLimit; the higher
    // score wins then, else a draw); 0: no limit. During it MatchState's
    // time_left counts down.
    double time_limit = 0;
    std::filesystem::path terrain;  // its heightfield bake prefix, if its map names one
    // Game x per source-world x in its files: -1 Galaxies' (the game's
    // mirror image), 1 Battlefront's (the game's as they stand), as it has a
    // Map.
    double source_x = -1;
    double min_x = -1e9, min_z = -1e9, max_x = 1e9, max_z = 1e9;  // game space
    // The playable area within those (Battlefront's boundary paths): inside
    // any of these polygons (game space, x and z). None: all of the bounds.
    std::vector<std::vector<Vec3>> boundaries;
    std::vector<DeathRegion> death_regions;
    std::vector<DamageRegion> damage_regions;
    std::vector<PowerupStation> powerups;
    std::vector<Door> doors;
    std::vector<Destructible> destructibles;
    std::array<Team, 2> teams;
    std::optional<Natives> natives;
    std::vector<CommandPost> posts;
    // Posts a share of a team's bots guard (`Defend = <team number> <share>
    // <post>`, the post by the name players see or its map's): each bot
    // rolls for it each life, and while the post is lost its guards retake
    // it. Without them every bot goes for the nearest post its side doesn't
    // hold, and a post behind the fighting is left to whoever walks in
    // (Felucia's Destroyed Gunship, the Republic's: the Separatists took it
    // in every simulated battle, and with it the bleed).
    struct DefendGoal {
        int team = 0;  // index
        double share = 0;
        int post = -1;
    };
    std::vector<DefendGoal> defend;
    std::vector<Barrier> barriers;
    // Its vehicles' classes (each once), and where they spawn.
    std::vector<VehicleClass> vehicles;
    std::vector<VehicleSpawn> vehicle_spawns;
    double tickets = 250;          // reinforcements per team: each death costs one
    double warmup = 15;            // seconds of practice before the match goes live
    double results = 15;           // seconds the results show before the next match
    double victory_time = 20;      // seconds a team must hold every post to win
    double bleed = 0.1;            // tickets per second the other team loses, per post of lead
    double out_of_bounds_time = 10;  // seconds outside the bounds before dying
    size_t min_players = 1;        // the warmup waits for this many
    double min_fly_y = -1e9;       // FlyHeight bounds for space flyers
    double max_fly_y = 1e9;
    int score_limit = 0;           // > 0: Space Assault point win target (e.g. 180)
    std::vector<DeathRegion> landing_regions;
    std::vector<ShieldLink> shield_links;
    std::vector<DestroyLink> destroy_links;
    std::vector<TurretMainframe> turret_mainframes;
    std::vector<TurretMainframe> destroy_turrets;
    std::vector<SpaceSystem> space_systems;
    std::vector<TurretChair> turret_chairs;
    // Orbital Assault (docs/ORBITAL_ASSAULT.md): the capital ships overhead,
    // their collision (game space, parts renumbered to this battlefield's
    // destructibles: load_battle_world adds it), the ground's landing pads,
    // and where flyers may go (FlyBounds = min_x min_z max_x max_z, game
    // space; unset: the battlefield's bounds). Empty elsewhere.
    std::vector<CapitalShip> capital_ships;
    // A space battlefield's own two capital ships, where they are (each
    // side's box, anchored at its hangar's landing region): whose ship a
    // point is aboard, for bots boarding the enemy's. Drawn and collided
    // with as the rest of its map, not as capital_ships. Empty elsewhere.
    std::vector<CapitalShip> space_ships;
    std::shared_ptr<const MapCollision> fleet_collision;  // (shared: battlefields are copied about)
    std::vector<GroundPad> ground_pads;
    std::optional<std::array<double, 4>> fly_bounds;
    double ship_loss_tickets = 0;  // what losing a capital ship costs on top of its systems'
    // Where the HUD's minimap image lies, for drawing: the game-space x and z
    // under its left, top, right and bottom edges. Unset (all zero): the
    // client fits the image to the bounds.
    std::array<double, 4> minimap{};

    // A space battlefield: Space Assault in open space (no ground). Not an
    // Orbital Assault one, though its capital ships bring landing regions.
    bool is_space() const {
        return mode != GameMode::orbital_assault && (score_limit > 0 || !landing_regions.empty());
    }
    // Capital ships to land in, spawn aboard and fight: a space battlefield's,
    // or Orbital Assault's overhead. Hangars, summon pads and ship systems go by it.
    bool has_fleet() const { return !landing_regions.empty(); }
    // Whether `point` is aboard a capital ship: anywhere in a space
    // battlefield, inside one's box in Orbital Assault.
    bool aboard(Vec3 point) const;
    bool in_landing_region(Vec3 point) const;
    // Team `index`: one of the two sides, or the natives.
    const Team& team(int index) const;
    // Whether teams a and b don't fight: the same team, or the natives and a
    // side they're friends with. (-1, no team: allied with no one.)
    bool allied(int a, int b) const;

    // Whether a point is on the battlefield: within the bounds and a
    // boundary, or aboard a capital ship (Orbital Assault's).
    bool contains(Vec3 point) const;
    // Whether a flyer at `point` is in bounds: as contains, or within
    // fly_bounds (Orbital Assault's sky round the battlefield).
    bool contains_flying(Vec3 point) const;
    // Whether a soldier standing at `feet` is in a death region.
    bool deadly(Vec3 feet, bool is_character = true) const;
    // How much health a second a soldier standing at `feet` loses to damage
    // regions (feet or body in them, as for death regions).
    double damage_rate(Vec3 feet) const;
    // How much health a second a vehicle at `at` loses to them (their
    // vehicle_rate; its crew lose nothing).
    double vehicle_damage_rate(Vec3 at) const;
    // Somewhere not to be: deadly, or hurting. Bots keep out.
    bool harmful(Vec3 feet) const { return deadly(feet) || damage_rate(feet) > 0; }
    Vec3 center() const;
};

// Reads a battlefield file (see game/battlefields/). Its `[natives]`, if
// any: Name, Look, Count, Friends (team numbers, 1 the first [team]; none:
// enemies of all), TicketCost (what a native's death costs its friends'
// reinforcements in Conquest; 0 by default) and Loadout lines, as a [team]'s. A post's `Altitude = low
// high` bounds its capture region in height, and its spawn points may give
// their heights (`SpawnPoint = x z y`), as does its console's place
// (`Console = x z y`). Positions in it are
// source-world coordinates (x z): Galaxies', as the snapshot tools print
// them (game x = -x), or, in a battlefield with a Map, Battlefront's, as its
// map files have them (game x = x: Battlefield::source_x). Loadout files
// are relative to it. `Map = <file>` takes the bounds, terrain and command
// posts from a map file written by `bf2tool export-map` (its posts name
// their starting team by number: 1 is the first [team]), and its barriers
// (`Barrier = x1 z1 x2 z2 x3 z3 x4 z4`, corners in order); its posts' ally
// spawn points (`AllySpawnPoint = x z y`, natives'); boundaries
// (`Boundary = x1 z1 x2 z2 ...`, a polygon; the bounds shrink to fit them)
// and death regions (`DeathRegion = box|sphere|cylinder x y z sx sy sz` and
// the rotation's rows, 9 numbers, as Battlefront stores them), and damage
// regions (`DamageRegion = <health a second>` and a death region's shape,
// place and rotation, then `vehicles <health a second>`), and its health
// and ammo droids (`Powerup = x y z radius delay health ammo`, see
// PowerupStation), and its doors (`Door = x y z
// radius open_time` for the trigger, then its box as a death region's, `x y
// z sx sy sz` and 9 rotation numbers; see Door), and what can be destroyed
// (`Destructible = health x y z hx hy hz damage inner outer regen name`: its
// bounds' center and half extents, its explosion, how fast it mends, then
// its name; see Destructible). A death region may end with `standing <n>`
// (there only while destructible n stands) and `timed <first> <on> <off>`
// (see DeathRegion). `PostName = x z <name>` names the post standing at x
// z (within a meter, the map's coordinates) for players, in whichever mode
// has it; the others are ignored. `Minimap = x0 z0
// x1 z1` is where the map's minimap image lies: the coordinates under its
// left, top, right and bottom edges (north up). Throws
// std::runtime_error if it, a map or a loadout can't be read or makes no
// sense.
Battlefield load_battlefield(const std::filesystem::path& path);
// The same, set up for `mode`: one of its `Mode = <id> <map file>` lines
// (relative to it), whose map file gives the mode's command posts, vehicle
// spawns and flags (`Flag = <owner 0|1|2> x y z` and `FlagCapture = <team
// 1|2> <shape> x y z sx sy sz` and 9 rotation numbers, as bf2tool
// export-map --flag writes them); everything else is the battlefield's Map's.
// Conquest (or a space battlefield's assault) needs no such line. Throws
// std::runtime_error if the battlefield doesn't offer the mode.
Battlefield load_battlefield(const std::filesystem::path& path, GameMode mode);

// A battle's battlefield id: a battlefield file's name without .ini, and
// `@<mode>` for a mode other than its own ("kamino_cw@1flag").
std::string battlefield_id(const std::string& file, GameMode mode);
// Loads a battle's battlefield by id from the battlefield files in `dir`.
// Throws std::runtime_error for an id that isn't a plain name.
Battlefield load_battlefield_id(const std::filesystem::path& dir, const std::string& id);
// A battlefield's world: its terrain and map collision (load_world), and its
// capital ships' (Battlefield::fleet_collision). nullptr without terrain.
std::shared_ptr<const World> load_battle_world(const Battlefield& field);
// Orbital Assault's lift (a CapitalShip line's) of `team`'s capital ship out
// of `space` (a space battlefield loaded, named `from` in errors), its
// hangar's middle taken to `at` and turned `yaw`, into `field` (whose
// team's name or side picks the space map's), its triangles into
// `collision`. `space_collision`: the space map's, loaded already (else
// read from its bake). City battles' ships (docs/CITY_BATTLES.md, Part 6)
// are lifted so. Throws std::runtime_error as a CapitalShip line does.
void lift_capital_ship(Battlefield& field, int team, const Battlefield& space, const std::string& from, Vec3 at,
                       double yaw, MapCollision& collision, const MapCollision* space_collision = nullptr);

// What can be destroyed on a battlefield as a battle has it: a health per
// Battlefield::destructibles[i] (<= 0: destroyed; one that mends grows back
// from minus its full health, standing again at 0) and what's left of each
// Battlefield::shield_links[i]'s pool. Conquest's, and a city battle's
// capital ships' (docs/CITY_BATTLES.md, Part 6: city_ships.h's CityFleet).
// (A capital ship's hull, Destructible::invulnerable, only its shield takes.)
namespace destructibles {
// Whether destructible `index` stands.
bool alive(std::span<const float> health, size_t index);
// Whether it's behind a shield that's up (its controller stands and its
// pool isn't empty).
bool shielded(const Battlefield& field, std::span<const float> health, std::span<const double> shields,
              size_t index);
// A hit of `amount` on its shield: what gets through (past an emptied pool),
// and the controller of a shield it brought down (-1 if none), for the
// caller to destroy.
struct ShieldHit {
    double through = 0;
    int broken = -1;
};
ShieldHit hit_shield(const Battlefield& field, std::span<const float> health, std::span<double> shields,
                     size_t index, double amount);
// Damages it (not behind a shield, not a hull). Returns true on the hit that destroys it.
bool damage(const Battlefield& field, std::span<float> health, std::span<const double> shields, size_t index,
            double amount);
// `dt` seconds of mending (Destructible::regen) and of shields growing back
// while their controllers stand.
void mend(const Battlefield& field, std::span<float> health, std::span<double> shields, double dt);
// Whether a turret named `turret_name` has its mainframe (or what it goes
// with) destroyed.
bool turret_disabled(const Battlefield& field, std::span<const float> health, std::string_view turret_name);
}  // namespace destructibles

// Every character is waiting to spawn (choosing a loadout and a post), alive,
// or dead (down until it may spawn again).
enum class Life : uint8_t { waiting, alive, dead };

enum class Phase : uint8_t { warmup, live, ended };

struct PostState {
    int8_t owner = -1;     // team holding it, or -1: neutral
    int8_t holder = -1;    // team the charge belongs to: the owner, or whoever is capturing a neutral post
    float charge = 0;      // 0..1; an owned post is full
    bool contested = false;  // both teams are in it: nothing changes

    friend bool operator==(const PostState&, const PostState&) = default;
};

// A flag in play: at home, carried, or dropped where its carrier fell.
struct FlagState {
    Vec3 position;          // game space: its home, its carrier's, or where it lies
    uint32_t carrier = 0;   // the entity carrying it; 0: no one
    bool home = true;
    float dropped_for = 0;  // seconds it has lain dropped

    friend bool operator==(const FlagState&, const FlagState&) = default;
};

struct MatchState {
    Phase phase = Phase::warmup;
    GameMode mode = GameMode::conquest;
    std::vector<FlagState> flags;    // per Battlefield::flags (flag modes)
    double time_left = 0;            // seconds left of the warmup or the results
    std::array<double, 2> tickets{};
    std::array<double, 2> scores{};
    uint16_t score_limit = 0;        // > 0: Space Assault score mode
    int8_t dominant = -1;            // team holding every post, counting down to victory
    double victory_left = 0;
    int8_t winner = -1;              // when ended; -1: a draw
    std::vector<PostState> posts;
    std::vector<float> powerup_health;  // current health per Battlefield::powerups[i]; <= 0: destroyed
    std::vector<float> doors;           // how open each of Battlefield::doors is, 0 (shut) .. 1
    // Health per Battlefield::destructibles[i]; <= 0: destroyed (one that
    // mends grows back from minus its full health, standing again at 0).
    std::vector<float> destructibles;
    // What's left of each Battlefield::shield_links[i]'s pool (0..max_shield).
    std::vector<double> shields;
    // Seconds since the battlefield started (not since the match: through
    // warmups and results too): timed death regions and the world animations
    // that go with them keep to it.
    double clock = 0;
};

struct MatchEvent {
    enum Kind : uint8_t {
        went_live, ended, restarted, captured, neutralized,
        flag_taken, flag_dropped, flag_returned, flag_captured,  // flag modes: `post` is the flag
    };
    Kind kind = went_live;
    int team = -1;   // captured/neutralized: who took it; ended: the winner; flags: whose soldier did it
    int post = -1;
    uint32_t entity = 0;  // flag_taken/flag_captured: the carrier
};

// Battlefront conquest rules, without networking: command posts change hands
// while soldiers of one team stand in them, holding more posts bleeds the
// other team's reinforcements, and a team wins when the other runs out or
// when it holds every post for `victory_time`. A match is warmup (practice:
// deaths cost nothing and posts can't change hands), then live, then ended
// (the results), then the next warmup.
class Conquest {
public:
    // With `repeat` false there's one match: after the results it stays
    // ended (time_left 0).
    explicit Conquest(const Battlefield& battlefield, bool repeat = true);

    struct Unit {
        int team = 0;
        Vec3 position;
        uint32_t id = 0;     // its entity, for carrying flags (0: can't carry)
        // In any seat of a vehicle (a mount or speeder too) it can't take a
        // flag, and it counts for nothing at a command post: it neither
        // captures nor contests one (bug report 195).
        bool on_foot = true;
    };
    // Advances by `dt` seconds. `units` are the living soldiers; `players`
    // counts everyone in the match, for the warmup's minimum.
    std::vector<MatchEvent> step(double dt, std::span<const Unit> units, size_t players);
    // A soldier or flyer of `team` died: lost reinforcement or Space Assault points.
    void killed(int team, bool is_flyer = false);
    // Awards points in Space Assault mode (`score_limit > 0`).
    void add_score(int team, double points);
    // Whether a soldier of `team` may spawn at `post` now.
    bool can_spawn(int team, size_t post) const;
    // The reinforcements `team` has left while its deaths spend them (the
    // match live, a mode that counts them): no more of it may be alive at
    // once. None: no such cap now.
    std::optional<double> reinforcements(int team) const;
    // Whether health/ammo droid `index` is intact.
    bool powerup_alive(size_t index) const;
    // Damages health/ammo droid `index`. Returns true on the hit that destroys it.
    bool damage_powerup(size_t index, double amount);
    // Mends health/ammo droid `index` by `amount` (a fusion cutter's: a
    // destroyed one is rebuilt so). Returns whether it was short of its
    // health (with 0, only that).
    bool repair_powerup(size_t index, double amount);
    // Mends destructible `index` by `amount` for `team` (a fusion cutter's,
    // as Battlefront II's engineers rebuild a destroyed console or
    // barricade): one destroyed is rebuilt from nothing, standing again once
    // whole (what destroying it moved goes back: Mustafar's lava bridge rises).
    // Not a hull piece, and not for a team that wants it destroyed
    // (Destructible::attackers). Returns whether it could be mended (with 0,
    // only that).
    bool repair_destructible(size_t index, int team, double amount);
    // Whether destructible `index` stands.
    bool destructible_alive(size_t index) const;
    // Whether destructible `index` is behind a shield that's up (its
    // controller stands and its pool isn't empty).
    bool destructible_shielded(size_t index) const;
    // A hit of `amount` on destructible `index`'s shield (destructibles::hit_shield).
    using ShieldHit = destructibles::ShieldHit;
    ShieldHit hit_shield(size_t index, double amount);
    // What's left of a shield link's pool (0..max_shield).
    double shield_left(size_t link) const { return link < state_.shields.size() ? state_.shields[link] : 0.0; }
    // Damages destructible `index`. Returns true on the hit that destroys it.
    bool damage_destructible(size_t index, double amount);
    // Orbital Assault: destructible `index` was destroyed. Its systems cost
    // their side reinforcements (SpaceSystem::tickets); the last of a side's
    // scored systems loses its capital ship (ship_loss_tickets more, and its
    // hangar post goes neutral: no spawning or landing there). Returns the
    // side whose ship it lost, or -1. Elsewhere it does nothing.
    int system_destroyed(size_t index);
    // Whether `team`'s capital ship is lost (Orbital Assault).
    bool ship_lost(int team) const { return team >= 0 && team < 2 && ship_lost_[size_t(team)]; }
    // Whether a turret named `turret_name` has its mainframe or frigate destroyed.
    bool turret_disabled(std::string_view turret_name) const;
    // Whether a unit at `feet` is in a death region active now.
    bool deadly(Vec3 feet, bool is_character = true) const;
    // Whether door `index` is shut (more than half), stopping shots.
    bool door_shut(size_t index) const;
    // Where along a..b (0..1) the segment first meets a shut door, if it does.
    std::optional<double> door_hit(Vec3 a, Vec3 b) const;
    const MatchState& state() const { return state_; }
    const Battlefield& battlefield() const { return battlefield_; }

private:
    void reset();
    void capture(double dt, std::span<const Unit> units, std::vector<MatchEvent>& events);
    void move_flags(double dt, std::span<const Unit> units, std::vector<MatchEvent>& events);
    void move_doors(double dt, std::span<const Unit> units);
    void mend(double dt);
    void finish(int winner, std::vector<MatchEvent>& events);

    Battlefield battlefield_;
    bool repeat_ = true;
    MatchState state_;
    std::array<bool, 2> ship_lost_{};  // Orbital Assault: each side's capital ship
    double clock_ = 0;  // seconds since the battlefield started
};

// More soldiers capture faster, up to this many (ASSUMPTION: Battlefront
// speeds captures up with more soldiers; its exact rule isn't known).
inline constexpr int max_capturing_soldiers = 3;

} // namespace swbfo::core
