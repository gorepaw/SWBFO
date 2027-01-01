#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include "swbfo/core/arcade.h"
#include "swbfo/core/chat.h"
#include "swbfo/core/city_battle.h"
#include "swbfo/core/conquest.h"
#include "swbfo/core/crafting.h"
#include "swbfo/core/groups.h"
#include "swbfo/core/movement.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/species.h"
#include "swbfo/core/specialist.h"

namespace swbfo::core::net {

// Every packet starts with a magic number, the protocol version and a message
// type. Peers drop packets with another version. Bump it on any wire change.
inline constexpr uint16_t protocol_magic = 0x4D53;  // "SM"
inline constexpr uint16_t protocol_version = 174;
// BoltState/Impact::weapon: a placed trap's shot, from that weapon slot
// (drawn from the trap, not its owner's gun). From spit_weapon_base
// (npc_special.h) up to the explosion sentinels, a creature's spit instead.
inline constexpr uint8_t trap_shot_flag = 0x40;
// Welcome::looks' most (EntityState::look is 16 bits; 0 is a player).
inline constexpr size_t max_looks = 1024;
inline constexpr uint8_t droid_explosion_weapon = 0xFF;  // Explosion::weapon sentinel for destroyed health/ammo droids
// ...for a destroyed object (Battlefield::destructibles); clients draw it
// from the object's own explosion as they see it go.
inline constexpr uint8_t object_explosion_weapon = 0xFE;
// ...for a destroyed vehicle (clients draw its class's explosion).
inline constexpr uint8_t vehicle_explosion_weapon = 0xFD;

// Client -> server, repeated until a Welcome or Refused arrives. The name
// picks the saved character (there are no accounts yet). A match server
// launched by a hub only admits players with the ticket the hub gave them.
struct Hello {
    std::string name;
    uint64_t ticket = 0;
    int8_t team = -1;  // the team asked for: -1 any; 2 the battlefield's natives (bots)
    // A join token from the accounts API (auth.h), for a server that wants
    // one (--auth); empty otherwise.
    std::string join_token;
    // The character's look as the player made it (species and gender ids,
    // the creator's appearance JSON): a server that has never seen the
    // character creates it so. Empty: the server's defaults.
    std::string species;
    std::string gender;
    std::string appearance;
    // Made as a Game Master (docs/GM.md): honored only when the server
    // creates the character, and only for an admin account's.
    bool gm = false;
    // Just made in the creator (sent on the first join only): a character
    // of this account's saved under the name is one the player deleted on
    // their machine, so the server removes it and starts the new one fresh.
    bool fresh = false;
};

// A hub's war terminal: standing within `radius` of it, a player can queue
// for a battle.
struct Recruiter {
    // Which battles it queues for: Battlefront's ground battles, its space
    // battles, or both. Every hub's War Terminal does both (2026-12-12: the
    // Ground Battle and Space Terminals were merged); ground and space are
    // left for test hubs.
    enum Kind : uint8_t { ground = 0, space = 1, both = 2 };
    std::string name;
    Vec3 position;  // game space
    double radius = 4;
    Kind kind = ground;

    // Whether queueing at a terminal of `kind` for `mode` (a core::GameMode,
    // or QueueRequest::any_mode) is for a space battle: a War Terminal's are
    // for Space Assault.
    static bool queues_space(uint8_t kind, uint8_t mode) {
        return kind == space || (kind == both && mode == uint8_t(GameMode::space_assault));
    }

    friend bool operator==(const Recruiter&, const Recruiter&) = default;
};

// A hub's faction quartermaster: standing within `radius` of it, a player can
// browse and buy standard-issue gear for faction points or credits. A city
// quartermaster (`town` set) sells its town's blueprints for credits, each at
// a standing with the town (docs/CRAFTING.md).
struct Quartermaster {
    std::string name;
    std::string faction;  // "empire", "rebellion", or "neutral"
    Vec3 position;        // game space
    double radius = 4;
    std::string town;       // a city quartermaster's town id ("anchorhead"); empty: a faction's
    std::string town_name;  // ... and its name ("Anchorhead")

    friend bool operator==(const Quartermaster&, const Quartermaster&) = default;
};

// A hub's open-world vendor or service point. Shops: "junk_dealer", "gear_vendor",
// "garage" (vehicles). Services: "trainer" (`detail`: the professions it
// trains), "bank", "clinic" and "cloning".
struct Vendor {
    std::string name;
    std::string kind;
    Vec3 position;     // game space
    double radius = 4;
    std::string detail;

    friend bool operator==(const Vendor&, const Vendor&) = default;
};

// One of a hub's people who gives quests or takes part in them (someone
// to talk to or deliver to): the player talks to them with the interact key.
struct QuestNpc {
    uint32_t entity = 0;
    std::string name;
    Vec3 position;       // game space, where they stand
    bool giver = false;  // offers quests (clients mark them)

    friend bool operator==(const QuestNpc&, const QuestNpc&) = default;
};

// A hub's mission terminal: standing within `radius`, a player can browse
// its generated missions.
struct MissionTerminal {
    std::string name;
    Vec3 position;                 // game space
    double radius = 3;
    std::string kind = "general";  // "general", "artisan", "bounty", "entertainer", "scout", "imperial", "rebel",
                                   // "republic", "separatist"

    friend bool operator==(const MissionTerminal&, const MissionTerminal&) = default;
};

struct Workbench {
    std::string name;
    Vec3 position;                 // game space
    double radius = 4;
    std::string kind = "general";  // "general", "weapon", "clothing", "food", "structure"

    friend bool operator==(const Workbench&, const Workbench&) = default;
};

// One of a quest step's objects to use (a terminal, a datapad, a crate):
// the player uses it with the interact key, in reach of it.
struct QuestObject {
    uint8_t index = 0;   // which of the step's objects (QuestRequest::target)
    std::string name;    // "Data Terminal"
    std::string look;    // a Galaxies object template; empty: a marker
    Vec3 position;       // game space
    bool has_height = false;  // false: y is unknown, it stands on the floor there
    float reach = 3;

    friend bool operator==(const QuestObject&, const QuestObject&) = default;
};

// A comm message (a quest step's Comm): who calls, and what they say.
struct QuestComm {
    uint32_t id = 0;  // counts up per connection: clients show each once
    std::string quest_id;
    std::string from;
    std::string text;

    friend bool operator==(const QuestComm&, const QuestComm&) = default;
};

// A quest as the quest log, the tracker and an offer show it.
struct QuestInfo {
    std::string id;
    std::string title;
    std::string giver;
    std::string summary;
    std::vector<std::string> steps;  // an offer's every step; an active quest's up to its current one
    uint8_t step = 0;                // the current step (active)
    uint16_t count = 0, needed = 0;  // the current step's progress
    bool has_waypoint = false;
    Vec3 waypoint;                   // game space: where the current step is
    int64_t credits = 0, experience = 0, faction_points = 0;
    std::vector<std::string> items;  // reward item def ids
    bool mission = false;
    uint8_t level = 1;               // the combat level it suits
    std::string step_npc;            // the current step's person (talk_to, deliver)
    std::vector<std::string> targets;  // the current step's kill (or drop) targets, by the names they go by
    float area_radius = 0;           // > 0: they count only this near `waypoint`
    std::vector<QuestObject> objects;  // the current step's objects not used yet (a use step's)
    std::vector<std::string> choices;  // reward items to choose one of (def ids)
    bool choosing = false;             // active: its steps are done, it waits on that choice
    bool can_skip = false;             // active: the current step is a battle the player may skip
    std::string skip_to;               // ... skipping it takes this quest instead (its title); empty: it passes
    // Against the clock: the seconds left when this was sent (0: no clock
    // running), and the time the step allows (0: none).
    float time_left = 0, time_limit = 0;
    // A race: its checkpoints still to pass, the next first (`waypoint`),
    // each `area_radius` across.
    std::vector<Vec3> course;
    // An apply step: the item's name, used on `step_npc` or on `targets`.
    std::string apply_item;
    // A bounty terminal's player mark: whose head it is (anyone at the
    // terminal may put credits on it: SpecialistRequest post_bounty).
    std::string bounty_target;
    // The questline it's part of (QuestDef::line): "legacy", "starter" or "".
    std::string line;
    // Its reward's standing, ranks and blessing, as said ("+1000 Jabba the
    // Hutt standing", "Rank: Sergeant (Royal Security Forces)").
    std::vector<std::string> standing;

    friend bool operator==(const QuestInfo&, const QuestInfo&) = default;
};

struct LootItemEntry {
    uint8_t slot = 0;
    std::string def_id;
    ItemGrade grade = ItemGrade::standard;
    uint8_t mark = 0;
    uint8_t sockets = 0;  // augment sockets (docs/AUGMENTS.md), 0..max_sockets

    friend bool operator==(const LootItemEntry&, const LootItemEntry&) = default;
};

// What a body leaves besides its loot: a creature's hide, meat or bone
// (Foraging's), a droid's alloy and circuits (Salvaging's), each a channel, or
// nothing (a humanoid's: its gear, looted and broken down, is its salvage).
enum class Remains : uint8_t { none = 0, organic = 1, salvage = 2 };

struct CorpseLootState {
    uint32_t entity_id = 0;
    std::string name;
    Vec3 position;
    std::vector<LootItemEntry> items;
    Remains remains = Remains::none;

    friend bool operator==(const CorpseLootState&, const CorpseLootState&) = default;
};

// A shooting-range target in a hub.
struct TargetState {
    uint32_t id = 0;
    std::string name;
    Vec3 position;
    float health = 0;
    float max_health = 400;
    bool alive = true;

    friend bool operator==(const TargetState&, const TargetState&) = default;
};

// One of a hub's battlefields, as its war terminals offer it to an admin
// picking where the next battle is fought (Welcome::battles).
struct BattleChoice {
    std::string id;     // its file's name without .ini (HubBattlefield::id)
    std::string name;   // what players see it called
    uint8_t sides = 0;  // the era: 0 the hub's first two sides (Galactic Civil War), 1 the next two
    bool space = false;
    std::vector<uint8_t> modes;  // core::GameMode ids it's fought in (a space battle: its one)

    friend bool operator==(const BattleChoice&, const BattleChoice&) = default;
};

// Server -> client: the handshake answer.
struct Welcome {
    uint32_t entity_id = 0;  // the client's own character
    double tick_rate = 30;   // simulation ticks per second
    uint32_t server_tick = 0;
    PersistentId character_id = 0;  // the saved character; 0 if the server doesn't save
    // A hub's war terminals, and the sides its battles are fought between.
    std::vector<Recruiter> recruiters;
    std::vector<std::string> factions;
    // How its people look (a Galaxies object template each): an entity's
    // look is an index into these, plus one. At most max_looks (a planet's
    // own, then every companion's).
    std::vector<std::string> looks;
    std::vector<Quartermaster> quartermasters;
    std::vector<Vendor> vendors;
    std::vector<QuestNpc> quest_npcs;
    std::vector<MissionTerminal> mission_terminals;
    std::vector<Workbench> workbenches;
    // A hub's battlefields, sent to an admin's client only: its war
    // terminals let an admin pick where the next battle is fought.
    std::vector<BattleChoice> battles;
    // The starports' landing pads (docs/CITY_BATTLES.md, Part 3): ships are
    // summoned on them in the open world. At most max_world_pads.
    struct Pad {
        Vec3 position;  // its middle, on the ground
        float yaw = 0;  // the way a ship on it faces
        float half_width = 0, half_length = 0;
        friend bool operator==(const Pad&, const Pad&) = default;
    };
    std::vector<Pad> pads;
};
inline constexpr size_t max_world_pads = 255;

// Client -> hub, repeated until the hub's PlayerStatus shows it: queue for a
// battle on a side (0..3), near a war terminal; -1 leaves the queue.
struct QueueRequest {
    int8_t team = -1;
    // Stage 11: the game mode wanted (core::GameMode; Space Assault queues
    // for a space battle, and a test hub's space-only terminal's battles are
    // Space Assault whatever this says), or any_mode.
    static constexpr uint8_t any_mode = 0xFF;
    uint8_t mode = 0;
    // An admin's pick of where the next battle is fought (a BattleChoice
    // id); empty: wherever the hub chooses. Anyone else's is ignored.
    std::string battlefield;
};

// Server -> client, repeated until the client leaves: go to another server
// (a hub sends players to a match, a match sends them back).
struct Transfer {
    uint32_t address = 0;  // IPv4; 0: the same address as this server
    uint16_t port = 0;
    uint64_t ticket = 0;      // to show the next server
    std::string battlefield;  // the match's battlefield (a file name without .ini); empty for a hub
    // A hub on another planet (Stage 13): its terrain bake's name (e.g.
    // "naboo", next to the client's own), whose world the client loads;
    // empty: the session's home planet.
    std::string planet;

    friend bool operator==(const Transfer&, const Transfer&) = default;
};

// What a server tells one client about itself (in every snapshot).
struct PlayerStatus {
    enum Queue : uint8_t { none, queued };
    Queue queue = none;
    int8_t team = -1;          // queued for
    uint16_t in_queue = 0;     // players queued for the next battle
    float starts_in = 0;       // seconds until it starts
    std::string battlefield;   // where it's fought (its name)
    uint16_t notice_id = 0;    // changes with each new notice
    std::string notice;        // e.g. how the last battle went
    int64_t credits = 0;
    int64_t faction_points = 0;
    int64_t experience = 0;
    uint8_t active_loadout = 0;
    int8_t switching_loadout = -1;
    float switch_progress = 0.0f;
    uint8_t combat_level = 1;        // the average of the levels of the carried weapon's and the worn armor's professions
    float extract_progress = -1.0f;  // an extraction under way: how far along it is (0..1); else -1
    // The ground the last extraction worked out (server_crafting.cpp): where
    // it finished (x, z) and how far from there the next must be (m), for
    // flora and for the rest; 0: none yet. The Multi-Scanner's grid shades by it.
    float extract_site_x = 0.0f;
    float extract_site_z = 0.0f;
    float extract_spacing = 0.0f;
    float forage_spacing = 0.0f;
    uint32_t inventory_rev = 0;
    // The open world: whole seconds until the tactical slot's next charge
    // comes back (one each tactical_recharge_seconds), 0 when it's full or
    // has none. (Whole seconds: the status changes once a second; the
    // client counts down between.)
    uint8_t tactical_next = 0;
    // A space battle (server_targeting.cpp): the vehicle it has locked as its
    // target (0: none), and the one its ship's missiles are locking on (0:
    // none) and how far along that lock is (0..1; 1 locked: they home).
    uint32_t target = 0;
    uint32_t missile_target = 0;
    float missile_lock = 0;
    // Any vehicle's (a ground battle's too): how far off the nearest enemy
    // missile homing on the one it's in is (m; -1: none): Battlefront's
    // "Incoming Missile!".
    float incoming_missile = -1;
    // Its account's privileges (docs/GM.md): an admin's characters post and
    // buy as the Bazaar's general store, without a listing limit; a Game
    // Master character also can't die and buys from NPC vendors for nothing.
    bool admin = false;
    bool gm = false;
    // PvP (docs/CITY_BATTLES.md): the side they're flagged for (-1: none;
    // pvp.h's sides) and how (PvpFlagKind), whole seconds until a pending
    // unflag (or change of sides) takes effect and a battle's flag ends (0:
    // none), and in a city battle's area unflagged, seconds left to pick a
    // side (< 0: not asked).
    int8_t pvp_side = -1;
    uint8_t pvp_kind = 0;
    uint16_t unflag_in = 0;
    uint16_t battle_flag_in = 0;
    float pick_in = -1;
    // A fighter in a live city battle (bug report 209: GameServer::
    // city_spawn_screen): their loadout changes only on the spawn screen
    // when they respawn, as in a queued battle; the open world's switch is
    // refused (sent with admin and gm, in one byte).
    bool city_fighter = false;

    friend bool operator==(const PlayerStatus&, const PlayerStatus&) = default;
};

// Server -> client: the handshake failed.
struct Refused {
    std::string reason;
};

// Client -> server: the newest inputs, oldest first. Each packet repeats the
// inputs the server hasn't acknowledged yet, so a lost packet costs nothing.
struct InputBatch {
    std::vector<MoveInput> inputs;
    // The newest snapshot (server tick) the client holds: the baseline the
    // server packs the next snapshots against (PackedSnapshot); 0: none.
    uint32_t snapshot_ack = 0;
};

// Client -> server, repeated while waiting to spawn: the loadout and command
// post wanted (indexes into the battlefield's team loadouts and posts).
struct SpawnRequest {
    uint8_t loadout = 0;
    uint8_t post = 0;
};

struct EntityState {
    uint32_t id = 0;
    MoveState state;
    float health = 0;
    float max_health = 0;
    float shield = 0;
    float max_shield = 0;
    Life life = Life::alive;
    uint8_t spawn_count = 0;  // changes on every respawn: clients jump there instead of easing
    int8_t team = -1;         // -1: no teams (outside a match)
    uint8_t loadout = 0;      // index into the team's loadouts
    uint16_t kills = 0;
    uint16_t deaths = 0;
    uint16_t captures = 0;    // command posts taken or neutralized while in them
    uint16_t look = 0;        // 0: a player; else the server's looks[look - 1] (a hub's people)
    uint8_t pose = 0;         // 0: on their feet; 1: sitting; 2: attacking; 3: gave up (down, kneeling)
    uint8_t actor_kind = 0;   // 0: player/match bot; 1: hub citizen; 2: wild creature; 3: bandit;
                              // 4: companion; 5: a creature lair's den (still, destructible)
    bool passive = false;     // a creature that leaves you be unless you hit it
    bool quiet = false;       // its shots don't show it on enemies' radar (a perk's: Low Profile)
    bool bot = false;         // a hub's bot (actor_kind 0), not a player: bots look like players now
    bool gm = false;          // a Game Master character (docs/GM.md): marked over its head
    int8_t pvp_side = -1;     // outside a match: the PvP side it's flagged for (pvp.h), its hologram's; -1 none
    bool elite = false;       // a miniboss (make_minibosses, admin report 387): its name in gold
    uint16_t colors = 0;      // a look's colors: 0 its own; else a seed the client varies them by
    uint8_t scale = 100;      // percent of its look's size it's drawn at (a Tactical Strain companion: smaller)
    uint8_t species = 0;      // index into core::all_species() (0 = human .. 9 = ithorian)
    uint8_t gender = 0;       // 0 = male, 1 = female
    uint8_t level = 0;        // an open-world creature's or bandit's combat level, shown by its name; 0: none
    std::string name;         // player name (empty for NPCs)
    std::string appearance;   // player customization JSON (empty for NPCs/bots)
    std::string weapon_model; // active weapon glTF (empty: use team loadout)
    std::string anim_set;     // active weapon anim set (empty: use team loadout)
    std::string combo;        // its melee weapon's Battlefront II combo (WeaponDef::combo; empty: the team loadout's)
    std::string saber;        // its lightsaber's blade color (WeaponDef::saber_color; empty: none, or the team loadout's)
    std::string worn;         // comma-separated worn armor/clothing glTFs
    // The strings above rarely change, so a snapshot carries them only when a
    // client may not have them yet (has_static); otherwise just their key,
    // and the client fills them in from what it was sent before (Stage 13).
    uint32_t static_key = 0;  // static_key(*this); 0: not computed
    bool has_static = true;
    // Its whole state (a client's own, which it predicts and reconciles), or
    // only what's drawn (everyone else's: where it is and how it moves, in
    // floats, its held weapon and whether it's reloading; Stage 13).
    bool full_state = true;

    bool alive() const { return life == Life::alive; }
    friend bool operator==(const EntityState&, const EntityState&) = default;
};

// A hash of an entity's rarely changing strings (name, appearance, weapon
// model, anim set, worn), never 0.
uint32_t static_key(const EntityState& entity);

// A projectile in flight: a blaster bolt, a missile or a grenade.
struct BoltState {
    uint32_t id = 0;
    uint32_t owner = 0;  // entity that fired it
    uint8_t weapon = 0;  // the owner's weapon slot, for drawing it
    Projectile kind = Projectile::bolt;
    Vec3 position;
    Vec3 velocity;
    // Sent back by a lightsaber (docs/JEDI.md J3c): owner and weapon still
    // draw it as its shooter's, though it now harms for its deflector.
    bool deflected = false;
    // Which of its vehicle gun's fire points it's drawn leaving (bug report
    // 265: Shot::muzzle, under muzzle_cycle; on the wire beside `deflected`).
    uint8_t muzzle = 0;
};

// An explosion this tick, for drawing.
struct Explosion {
    uint32_t owner = 0;
    uint8_t weapon = 0;
    Vec3 position;
    Vec3 normal{0, 1, 0};  // surface normal, for orienting decals and bursts
    float radius = 0;      // the outer damage radius
    // On a vehicle it struck (admin report 357): that vehicle's id, and where
    // on it, from its middle as the shot was judged to hit it (its origin
    // then, in world axes), so it's drawn on the vehicle as each sees it,
    // not where it was a moment ago (a starfighter's 20 m or more behind).
    uint32_t vehicle = 0;
    Vec3 offset;
};

// A projectile impact this tick (sparks and scorch marks), for drawing.
struct Impact {
    uint32_t owner = 0;
    uint8_t weapon = 0;
    Vec3 position;
    Vec3 normal{0, 1, 0};
    bool hit_character = false;
    // On a vehicle (admin report 357): as Explosion's, and whether its ship's
    // shield took it (drawn as Battlefront's ImpactEffectShield).
    uint32_t vehicle = 0;
    Vec3 offset;
    bool shield = false;

    friend bool operator==(const Impact&, const Impact&) = default;
};

// Something that happened this tick. Hits and kills are between entities
// (attacker 0: the world, e.g. out of bounds); for captured and neutralized,
// `attacker` is the team and `victim` the command post.
struct CombatEvent {
    // Flag events (Stage 11): attacker = the soldier (0: none), victim = the
    // flag's index, damage = the soldier's team.
    // shielded: a shot a capital ship's shield took (victim = the system it
    // covers, a destructible's index; damage = what it would have done).
    enum Kind : uint8_t {
        hit = 1, kill = 2, captured = 3, neutralized = 4,
        flag_taken = 5, flag_dropped = 6, flag_returned = 7, flag_captured = 8,
        shielded = 9,
        // A triggered perk the server fired (docs/PERKS.md): attacker = its
        // character, victim = its index in the loadout's triggered perks.
        perk = 10,
        // A lightsaber sent a bolt back (docs/JEDI.md J3c): attacker = who
        // deflected it, victim = its shooter (whom it goes back at).
        deflected = 11,
        // A Force power (docs/JEDI.md, J5): attacker = its user, victim =
        // whom it touched (0: the power itself, as it's used), damage =
        // which (ForcePower).
        force = 12,
    };
    Kind kind = hit;
    uint32_t attacker = 0;
    uint32_t victim = 0;
    float damage = 0;

    friend bool operator==(const CombatEvent&, const CombatEvent&) = default;
};

// The Force's powers, as CombatEvent::force names them (its damage).
enum class ForcePower : uint8_t { push = 0, pull = 1, choke = 2, lightning = 3, saber_throw = 4, heal = 5 };

// A dropped health, ammo, dual or energy canister lying on the ground.
struct PickupState {
    uint32_t id = 0;
    PickupKind kind = PickupKind::health_small;
    Vec3 position;
    float time_left = 0;  // seconds until it disappears

    friend bool operator==(const PickupState&, const PickupState&) = default;
};

// A vehicle in a match: where it is, its health, who drives it. A driven
// one moves with its driver (whose state says it drives: MoveState::vehicle).
// A destroyed one is listed (not alive) for a moment, for drawing its end.
struct VehicleState {
    uint32_t id = 0;
    uint8_t vehicle = 0;  // its class: an index into the battlefield's vehicles
    Vec3 position;
    Vec3 velocity;
    float yaw = 0;
    float pitch = 0;
    float bank = 0;       // flyer visual roll/bank angle (radians)
    float health = 0;
    float max_health = 0;
    uint32_t driver = 0;  // entity; 0: empty
    int8_t team = -1;     // whose it is: its driver's, else the side it spawned for
    bool alive = true;
    uint8_t flags = 0;    // bit 0: landed/grounded; bit 1: active mobile spawn
    std::vector<uint32_t> gunners;  // per gunner's seat: who sits there (0: no one)
    uint32_t owner = 0;             // whose it is (only they ride it): in the world, or a ship summoned in a match
    uint32_t towing = 0;            // Stage 11: the walker its tow cable holds (0: none)
    float tow_wraps = 0;            // ...and how many times round its legs so far
    float shield = 0;               // a ship's shield (docs/SHIPS.md), and its most
    float max_shield = 0;

    static constexpr uint8_t flag_grounded = 1 << 0;
    static constexpr uint8_t flag_mobile_spawn = 1 << 1;

    friend bool operator==(const VehicleState&, const VehicleState&) = default;
};

// Stage 12 (specialist.h): what specialists have put in the field, as one
// client sees it (in every snapshot).
struct FieldMark {
    enum Kind : uint8_t { marked = 0, tracked = 1, bounty = 2 };
    uint32_t entity = 0;
    float remaining = 0;
    uint8_t kind = marked;

    friend bool operator==(const FieldMark&, const FieldMark&) = default;
};

struct FieldDeployable {
    uint32_t id = 0;
    uint8_t kind = 0;  // DeployKind
    uint32_t owner = 0;
    bool friendly = false;  // the viewer's side's
    Vec3 position;
    float radius = 0;
    float remaining = 0;

    friend bool operator==(const FieldDeployable&, const FieldDeployable&) = default;
};

struct FieldHazard {
    uint32_t id = 0;
    std::string kind;  // bio, smoke, strike (a call-in about to land)
    Vec3 position;
    float radius = 0;
    float remaining = 0;

    friend bool operator==(const FieldHazard&, const FieldHazard&) = default;
};

// A performer: how they perform (their level-1 Entertainer perk's: dance
// or music, each drawn with Galaxies' own loop), how far their audience is
// reached (drawn round them for everyone), a Musician's instrument (its
// item id: its model and clip, from the catalog), and what they chose to
// perform (core/performance.h): a Dancer's dance, a Musician's song.
struct FieldPerformer {
    enum Style : uint8_t { dance = 0, music = 1 };
    uint32_t entity = 0;
    uint8_t style = dance;
    float radius = 0;
    std::string instrument;
    std::string choice;

    friend bool operator==(const FieldPerformer&, const FieldPerformer&) = default;
};

// What a character near the viewer is doing or just did, for everyone to
// see: an ability used (its id), or gathering's and crafting's (survey_<kind>,
// forage, harvest_body, salvage_body, salvage, salvage_wreck, craft, dye). Clients
// play its Galaxies animation and effect (game/professions/action_looks.ini).
struct FieldAction {
    uint32_t entity = 0;
    std::string action;
    uint32_t target = 0;   // whom or what it's aimed at (0: none)
    Vec3 position;         // where it's aimed (else where its user stood)
    uint8_t serial = 0;    // counts its user's actions: a new one plays again
    bool ongoing = false;  // under way (a channel, surveying): played until it stops

    friend bool operator==(const FieldAction&, const FieldAction&) = default;
};

struct FieldState {
    std::vector<FieldMark> marks;
    std::vector<uint32_t> cloaked;     // the viewer's side's cloaked (drawn faint); enemies' aren't sent at all
    std::vector<FieldPerformer> performers;
    std::vector<std::pair<uint32_t, uint32_t>> companions;  // companion entity, owner entity
    // Those whose owner may fight the viewer (an enemy team's, a bounty hunt's
    // hunter or mark): their chevrons red, not an ally's green.
    std::vector<uint32_t> hostile_companions;
    std::vector<FieldDeployable> deployables;
    std::vector<FieldHazard> hazards;
    // entity, what's worth drawing on it: 1 holo flair, 2 inspired, then a
    // state's look (npc_special.h state_look: stunned, poisoned...).
    std::vector<std::pair<uint32_t, uint16_t>> flair;
    std::vector<FieldAction> actions;
    // A city battle's spectators (bug report 56), the viewer too: drawn as
    // ghosts, their shots faint and quiet. Everyone's sent them (a fighter,
    // who doesn't see them, still sees their shots).
    std::vector<uint32_t> spectators;
    // The creatures and outlaws near the viewer that their quests' steps want
    // (killed, a drop taken, an item used on them), by the very test that
    // counts them (GameServer::quest_prey_near): their objective chevrons. A
    // look-alike of another kind with the same name isn't (admin report 370).
    std::vector<uint32_t> quest_prey;

    friend bool operator==(const FieldState&, const FieldState&) = default;
};

// Server -> client, every tick: the world as the server sees it.
struct Snapshot {
    uint32_t server_tick = 0;
    uint32_t last_input = 0;  // newest input of this client's that the server has simulated
    std::vector<EntityState> entities;
    std::vector<BoltState> bolts;
    // This tick's events. A lost snapshot loses them; the health in later
    // snapshots stays right.
    std::vector<CombatEvent> events;
    std::vector<Explosion> explosions;  // this tick's
    std::vector<Impact> impacts;        // this tick's bolt hits on surfaces and bodies
    std::vector<PickupState> pickups;   // dropped canisters on the ground
    std::vector<TargetState> targets;   // shooting-range targets in a hub
    std::vector<VehicleState> vehicles; // in a match
    std::vector<CorpseLootState> corpses;  // nearby lootable dead creatures/bandits
    std::optional<MatchState> match;  // in a conquest match
    std::optional<CityBattleState> city_battle;  // the open world's, on this planet (docs/CITY_BATTLES.md)
    PlayerStatus you;                 // differs per client
    FieldState field;                 // Stage 12: marks, cloaks, deployables... as this client sees them
    // A match's ships' derived classes (docs/SHIPS.md, Derived classes),
    // all of them, when `ship_classes_sent`: sent for a second after one
    // changes and every 2 s, so a lost snapshot only delays them.
    struct ShipClass {
        uint8_t index = 0;  // in the battle's vehicle classes
        uint8_t base = 0;   // the chassis's class it's derived from
        std::array<uint16_t, 16> mods{};  // pack_ship_mods (ship_mods_packed)
        friend bool operator==(const ShipClass&, const ShipClass&) = default;
    };
    bool ship_classes_sent = false;
    std::vector<ShipClass> ship_classes;
    // The open world's next city battle (bug report 24), when
    // `next_city_sent`: for a second after it changes and every 5 s.
    bool next_city_sent = false;
    NextCityBattle next_city;
    // The city battle's capital ships' parts (C9, CityFleet::wire): each
    // part's health and each shield's pool, as shares of their full (0:
    // destroyed or empty). `city_fleet_sent`: for a second after one
    // changes and every 5 s, while the battle has ships.
    bool city_fleet_sent = false;
    std::vector<uint8_t> city_fleet_health, city_fleet_shields;
};

// Either direction: leaving.
struct Goodbye {};

// A Lugjack spin's outcome (slots.h), as the server rolled it: what the
// player's last spin (ServiceRequest::slot_spin) came up and paid.
struct SlotSpin {
    uint32_t serial = 0;                // counts the character's spins this visit; 0: none yet
    std::array<uint8_t, 3> reels{};     // SlotSymbol on the payline, left to right
    int64_t bet = 0;
    int64_t payout = 0;                 // credits returned (0: lost)
    // The character's record at the Lugjacks, every visit (bug report 196;
    // the "slots_lifetime" extra): pulls, credits bet, credits paid back.
    // Sent from joining, before any pull this visit.
    int64_t lifetime_pulls = 0;
    int64_t lifetime_staked = 0;
    int64_t lifetime_paid = 0;

    friend bool operator==(const SlotSpin&, const SlotSpin&) = default;
};

// A Jubilee Wheel spin's outcome (roulette.h), as the server rolled it:
// where the ball fell on the player's last spin (ServiceRequest::roulette_spin).
struct RouletteSpin {
    uint32_t serial = 0;     // counts the character's spins this visit; 0: none yet
    uint8_t pocket = 0;      // the number the ball fell on (0 .. 36)
    std::string spot;        // what was backed (roulette.h)
    int64_t stake = 0;
    int64_t payout = 0;      // credits returned (0: lost)
    // The character's record at the wheels, every visit (the
    // "roulette_lifetime" extra): spins, credits staked, credits paid back.
    int64_t lifetime_spins = 0;
    int64_t lifetime_staked = 0;
    int64_t lifetime_paid = 0;

    friend bool operator==(const RouletteSpin&, const RouletteSpin&) = default;
};

// Server -> client: authoritative inventory, saved loadouts, resolved combat loadouts, and faction standing.
struct InventorySync {
    uint32_t revision = 0;
    std::vector<ItemInstance> items;
    std::vector<CharacterLoadout> loadouts;
    std::vector<Loadout> resolved_loadouts;
    int64_t bank_credits = 0;
    std::vector<ItemInstance> bank_items;  // the bank's: their ids are its own
    std::map<std::string, int64_t> reputation;
    SlotSpin slot_spin;  // the last Lugjack spin
    RouletteSpin roulette_spin;  // the last Jubilee Wheel spin
    std::vector<ShipLoadout> ship_loadouts;  // docs/SHIPS.md
    // The rescue beacon (admin report 275): the starport it takes them to
    // (its planet, its name: Mos Eisley's until they bind it elsewhere), and
    // the starport they stand in now ("" none), where Bind Here works.
    std::string beacon_planet;
    std::string beacon_starport;
    std::string beacon_here;

    friend bool operator==(const InventorySync&, const InventorySync&) = default;
};

// Client -> server: use a service point (a trainer, the bank, a clinic, a
// cloning terminal) you stand at.
struct ServiceRequest {
    enum Action : uint8_t {
        // 0 was training a milestone (they're perks now).
        bank_deposit_credits = 1,  // `amount`
        bank_withdraw_credits = 2,
        bank_deposit_item = 3,     // `item_id`: yours
        bank_withdraw_item = 4,    // `item_id`: the bank's
        heal = 5,
        bind = 6,
        travel = 7,                // `id`: the travel point (a "travel" service's name) to fly to (Stage 13)
        learn_perk = 8,            // `id`: the perk (docs/PERKS.md)
        forget = 9,                // `id`: a perk
        leave_match = 10,          // in a match a hub sent you to: back to that hub now (the pause menu's)
        lift = 11,                 // ride the lift you stand in a floor up (`amount` > 0) or down (World::lift_at)
        slot_spin = 12,            // spin the Lugjack you stand at, betting `amount` (slots.h); InventorySync::slot_spin
        roulette_spin = 13,        // spin the Jubilee Wheel you stand at: `amount` on the spot `id` (roulette.h); InventorySync::roulette_spin
        // Sabacc at the table you stand at (sabacc.h, server_sabacc.cpp; SabaccSync):
        sabacc_open = 14,          // sit down: the table's state comes in SabaccSync
        sabacc_deck = 15,          // `id`: your side deck, its cards' item def ids, comma-separated (10)
        sabacc_house = 16,         // play the house for `amount` (sabacc_stakes; 0: a practice hand)
        sabacc_seek = 17,          // wait for a player, for `amount`
        sabacc_join = 18,          // play the player waiting at your table, entity `item_id`
        sabacc_cancel = 19,        // stop waiting
        sabacc_play = 20,          // play your hand's card `amount`, as `item_id` (its choice: sabacc_card_choices)
        sabacc_end_turn = 21,
        sabacc_stand = 22,
        sabacc_forfeit = 23,
        sabacc_leave = 24,         // get up (a match under way is forfeited)
        // Ships (docs/SHIPS.md):
        save_ship_loadout = 25,    // `id`: one ship loadout, as encode_ship_loadouts writes a line
        summon_ship = 26,          // in a space battle, on a pad: ship loadout `amount` (0..4)
        // `amount` Faction Points (a multiple of fp_donation_step) to the war faction's
        // or city's quartermaster you stand at, for as much standing with it.
        donate_faction_points = 27,
        // PvP (docs/CITY_BATTLES.md): flag for the faction of the faction
        // quartermaster you stand at; unflag there (in pvp_unflag_seconds);
        // in a city battle's area, fight for side `amount` (0..3).
        pvp_flag = 28,
        pvp_unflag = 29,
        battle_side = 30,
        // Copy saved loadout `item_id`'s every slot into loadout `amount`
        // (both 0..4), which keeps its name (bug report 187).
        copy_loadout = 31,
        // Bind the rescue beacon to the starport you stand in (admin report
        // 275; StarportArea): it takes you there instead of Mos Eisley's.
        beacon_bind = 32,
        // The arcade cabinets (arcade.h, server_arcade.cpp), at one: its high
        // scores (answered with an ArcadeSync), and a play paid for, `amount`
        // the last ArcadeSync's `game`. (Sent until a game with another
        // number comes: the same one again starts and costs nothing.)
        arcade_open = 33,
        arcade_play = 34,
    };
    uint8_t action = 0;
    std::string id;
    int64_t amount = 0;
    uint64_t item_id = 0;
};
// ServiceRequest::donate_faction_points: given in hundreds, 100 FP for 100 standing.
inline constexpr int64_t fp_donation_step = 100;

// Client -> server: acknowledges receipt of InventorySync `revision`.
struct InventoryAck {
    uint32_t revision = 0;
};

// Client -> server: save one of the character's 3 loadouts.
struct SaveLoadoutRequest {
    CharacterLoadout loadout;
};

// Client -> server: begin channeling a switch to saved loadout `slot` (0..2).
struct SwitchLoadoutRequest {
    uint8_t slot = 0;
};

// Client -> server: purchase an item from a nearby quartermaster.
struct ShopBuyRequest {
    std::string def_id;
    bool use_faction_points = true;
};

// Client -> server: destroy an owned item instance.
struct DestroyItemRequest {
    uint64_t item_id = 0;
};

// Client -> server: take one slot (or all when slot < 0) from a nearby corpse.
struct LootTakeRequest {
    uint32_t corpse_entity = 0;
    int8_t slot = -1;
};

// Client -> server: sell an owned item or all junk at a nearby vendor.
struct VendorSellRequest {
    uint64_t item_id = 0;
    bool sell_all_junk = false;
};

// Client -> server: consume an owned supply item.
struct UseItemRequest {
    uint64_t item_id = 0;
};

// A collection (docs/THEMEPARKS.md, T6), for the journal's Collections
// tab: as a quest (`giver`: its category; `steps`: its slots; `standing`:
// its reward's lines), each slot's progress, whether it's open to the
// player (its requirements met: its slots are under way) and done, and the
// badge it earns.
struct CollectionInfo {
    QuestInfo quest;
    std::vector<uint16_t> counts, needs;  // each slot's, as `quest.steps`
    bool open = false, done = false;
    std::string badge;

    friend bool operator==(const CollectionInfo&, const CollectionInfo&) = default;
};

// Server -> client, repeated until acknowledged: the quest journal, and
// what the giver or terminal the player last talked to offers.
struct QuestSync {
    uint32_t revision = 0;
    std::vector<QuestInfo> active;
    std::vector<std::string> completed;  // titles, oldest first
    std::vector<std::string> completed_lines;  // each one's questline (QuestInfo::line), as `completed`
    std::vector<QuestInfo> offers;
    std::string offer_source;   // who offers them: a person's name, or a terminal's
    uint16_t offer_serial = 0;  // changes each time the player talks to a giver or uses a terminal
    std::string offer_note;     // offering nothing: why (QuestBook::why_none)
    std::vector<std::string> ready_givers;  // the quest givers with something for this player now
    std::vector<std::string> waiting_givers;  // those with work that isn't open to them yet (or is under way)
    // The questline of each one's work (QuestInfo::line), as `ready_givers`
    // and `waiting_givers`: their marker takes its color.
    std::vector<std::string> ready_lines, waiting_lines;
    // Those of `waiting_givers` whose work is open to the player but all too
    // easy for them (quest_trivial_gap): their marker's grey, outlined.
    std::vector<std::string> easy_givers;
    std::vector<QuestComm> comms;  // the latest few comm messages, oldest first
    // Collections, and their slots on a use step here (whose objects stand
    // in the world for the player, as an active quest's), and the badges
    // earned (quests' and collections' Badge), oldest first.
    std::vector<CollectionInfo> collections;
    std::vector<QuestInfo> collection_objects;
    std::vector<std::string> badges;

    friend bool operator==(const QuestSync&, const QuestSync&) = default;
};

// Client -> server: acknowledges QuestSync `revision`.
struct QuestAck {
    uint32_t revision = 0;
};

// Client -> server: talk to a quest NPC (by entity), use a mission
// terminal (by index), accept or abandon a quest (by id), or use one of a
// quest's objects (QuestObject::index of quest `quest_id`), choose a
// quest's reward (QuestInfo::choices index), skip a quest's battle step, or
// use a quest's item on someone (an apply step: `target` is their entity),
// or say a screen was opened (`quest_id`: which, as "map": open steps).
struct QuestRequest {
    enum Action : uint8_t {
        talk = 0, terminal = 1, accept = 2, abandon = 3, use = 4, choose = 5, skip = 6, apply = 7, open = 8
    };
    Action action = talk;
    uint32_t target = 0;
    std::string quest_id;
    // A terminal action at a player city's mission terminal (decor,
    // docs/HOUSING.md, Civic structures): target this, quest_id
    // "<structure id> <piece id>".
    static constexpr uint32_t city_terminal = 0xFFFFFFFFu;
};

// Server -> client, repeated until acknowledged: the character's experience
// in each profession it has any in (levels follow from the roster's curve).
struct ProfessionSync {
    uint32_t revision = 0;
    std::vector<ProfessionProgress> professions;

    friend bool operator==(const ProfessionSync&, const ProfessionSync&) = default;
};

// Client -> server: acknowledges ProfessionSync `revision`.
struct ProfessionAck {
    uint32_t revision = 0;
};

// Server -> client, repeated until acknowledged: Material Vault & Recipe Presets.
struct CraftingSync {
    uint32_t revision = 0;
    std::vector<MaterialStack> materials;
    std::vector<RecipePreset> presets;
    // Blueprints learned (docs/CRAFTING.md): the ids of the `Blueprint = yes`
    // schematics this character may make.
    std::vector<std::string> blueprints;

    friend bool operator==(const CraftingSync&, const CraftingSync&) = default;
};

struct CraftingAck {
    uint32_t revision = 0;
};

// Client -> server: active field extraction, corpse harvest/salvage, or item salvage.
// salvage_junk (the Salvage tab's "Salvage All Junk", admin request 269):
// `item_ids` each salvaged as salvage_item would, if it's junk (salvage_junk)
// and not equipped or wanted by a quest; one summary back.
struct GatherRequest {
    enum Action : uint8_t { extract_terrain = 0, harvest_corpse = 1, salvage_item = 2, salvage_junk = 3 };
    Action action = extract_terrain;
    uint8_t category = 0;
    uint64_t target_id = 0;
    // extract_terrain: the resource pinned on the Multi-Scanner (its id), to
    // take that one at its concentration here; empty: the best of the kind here.
    std::string resource_id;
    std::vector<uint64_t> item_ids;  // salvage_junk's, at most max_salvage_batch
};
inline constexpr size_t max_salvage_batch = 500;

// Client -> server: craft item(s), manage recipe presets, or dye.
struct CraftRequest {
    // (3 was a workbench's work order: they're the artisan terminals' orders now.)
    // fit_augment (docs/AUGMENTS.md): `item_id` the gear, `enhancement_item_ids`
    // its one augment, `batch_count` the socket (0..2); anywhere, no station.
    enum Action : uint8_t { craft = 0, save_preset = 1, delete_preset = 2, dye = 4, fit_augment = 5 };
    Action action = craft;
    std::string schematic_id;
    std::vector<std::string> resource_ids;
    std::vector<uint64_t> enhancement_item_ids;
    std::vector<std::string> enhancement_defs;
    uint8_t exp_quality_pct = 50;
    uint8_t batch_count = 1;
    std::string preset_name;
    // A craft's mark (docs/CRAFTING.md, Mk tiers): top_mark for the highest
    // its crafter may make.
    static constexpr uint8_t top_mark = 255;
    uint8_t mark = top_mark;
    // dye: an owned piece and its colors ("index_color_1=5&index_color_2=12";
    // "" takes the dye out).
    uint64_t item_id = 0;
    std::string dye_values;
};

// Stage 12 (specialist.h): Client -> server, what a player does with their
// specialist and companion professions.
struct SpecialistRequest {
    enum Action : uint8_t {
        use_ability = 0,        // `id`: the ability; `target`: an entity; `position`: where it's aimed
        companion_summon = 1,   // `amount`: a datapad id (0: the active loadout's Companion Slot)
        companion_dismiss = 2,
        companion_command = 3,  // `amount`: CompanionMode; `target`: whom to attack; `position`: where to guard
        companion_rename = 4,   // `amount`: a datapad id; `text`: its name
        companion_release = 5,  // `amount`: a datapad id
        companion_mount = 6,    // `amount`: a datapad id: trained as a mount, its mount item granted
        engineer_egg = 7,       // `amount`: a DNA sample's id; `item_id`: a second's (0: none)
        hatch_egg = 8,          // `item_id`: an egg, a droid, a Creature Carrier or a familiar: into the datapad (docs/COMPANIONS.md, 7)
        grow_tissue = 9,        // `amount`: a DNA sample's id; `id`: "tissue" or "additive"
        assemble_droid = 10,    // (retired: a droid is its schematic's craft, CraftRequest)
        register_droid = 11,    // `item_id`: a droid: into the datapad
        // 12 to 14 were contracts: a profession terminal's jobs are quests now
        // (QuestRequest terminal, accept, abandon).
        bazaar_browse = 15,     // `text`: what to search for
        bazaar_list = 16,       // `item_id`, `amount`: its price
        bazaar_buy = 17,        // `amount`: a listing's id
        bazaar_cancel = 18,     // `amount`: a listing's id (yours)
        // 19 and 20 were Image Designer's design offer and answer.
        slice_item = 21,        // `item_id`; `id`: the slice
        // 22 was Image Designer's dye.
        bounty_flag = 23,       // `amount`: 1 opts in to being hunted by other players, 0 out
        // 24 was a faction quartermaster's supply contract.
        set_companion_slot = 25,  // `amount`: a datapad id (0: none) for the active loadout
        cancel_action = 26,       // stops a channel under way (sampling) or a performance
        choose_inspiration = 27,  // `id`: the Inspiration to build in a performer's audience ("": theirs)
        post_bounty = 28,         // `id`: an opted-in player's name; `amount`: credits put up (at a bounty terminal)
        slice_request = 29,       // `item_id`: yours; `id`: the slice; `text`: the Smuggler (near) to ask
        slice_answer = 30,        // `amount`: a slice job's id; `target`: 1 do it, 0 decline (the Smuggler's)
        refit_droid = 31,         // `item_id`: a droid you carry; `text`: its modules now (a Droid Engineer's Refit: new ones are droid module items carried, pulled ones come back)
        // 32 was a wreck's salvage: the wreck is its quest step's object now (QuestRequest use).
        discard_sample = 33,      // `amount`: a DNA sample's id: destroyed (samples aren't items, so this is the only way out of the case)
        fit_companion_augment = 34,  // `amount`: a datapad id; `item_id`: a companion augment carried; `target`: the socket (0..2) (docs/COMPANIONS.md, 4)
        pick_companion_perk = 35,    // `amount`: a datapad id; `target`: Mk (1..10) x 4 + the pick (1..3; 0: none) (docs/COMPANIONS.md, 3)
        switch_companion_behavior = 36,  // `amount`: a datapad id; `target`: Mk (1..10); `id`: "on" or "off" (its pick's behavior)
        pack_companion = 37,  // `amount`: a datapad id: a creature into a Creature Carrier (an Empty one used), a droid into its droid item (docs/COMPANIONS.md, 7)
    };
    uint8_t action = 0;
    std::string id;
    uint32_t target = 0;
    Vec3 position;
    int64_t amount = 0;
    uint64_t item_id = 0;
    std::string text;
};

struct AbilityStatus {
    std::string id;
    float cooldown = 0;  // seconds left

    friend bool operator==(const AbilityStatus&, const AbilityStatus&) = default;
};

struct EffectStatus {
    std::string id;
    std::string name;
    float remaining = 0;
    float duration = 0;
    uint16_t flags = 0;  // effect_flag
    // What it does (bug report 127: the HUD shows it): its stat changes, and
    // any heal or damage a second (of damage_type, a DamageType).
    std::vector<StatModifier> modifiers;
    float heal_per_second = 0;
    float damage_per_second = 0;
    uint8_t damage_type = 0;

    friend bool operator==(const EffectStatus&, const EffectStatus&) = default;
};

// Who holds a planet (docs/PLANET_CONTROL.md; bug report 127): its
// holder's side (pvp.h; -1: no one) and the buff its holder's players get.
struct PlanetControlStatus {
    std::string planet;
    int8_t side = -1;
    std::string buff;    // its name
    std::string detail;  // what it does

    friend bool operator==(const PlanetControlStatus&, const PlanetControlStatus&) = default;
};

// Server -> client, repeated until acknowledged: a character's kit, effects,
// datapad, the bazaar page it last browsed and any design offered.
struct SpecialistSync {
    uint32_t revision = 0;
    std::vector<AbilityStatus> abilities;  // the active loadout's, here (match or world)
    std::vector<EffectStatus> effects;
    std::vector<CompanionRecord> companions;
    uint64_t active_companion = 0;
    uint32_t companion_entity = 0;
    uint64_t second_companion = 0;  // a Creature Handler's The Pack: a second at once
    uint32_t second_entity = 0;
    float companion_cooldown = 0;
    uint8_t companion_mode = 0;
    uint64_t companion_slot = 0;  // the active loadout's Companion Slot
    std::vector<DnaSample> samples;
    std::vector<BazaarListing> bazaar;     // the last browse
    std::vector<BazaarListing> my_listings;
    std::vector<std::pair<std::string, PriceStats>> prices;  // Market Analytics: by item def
    bool performing = false;
    bool bounty_flag = false;
    std::string inspiration_choice;  // what it builds in an audience (empty: the performer's)
    std::string channel;            // an ability being channeled (empty: none)
    float channel_remaining = 0;
    std::vector<SliceJob> slice_jobs;  // a Smuggler's: asks from others (expires: seconds left)
    std::vector<PlanetControlStatus> planet_control;  // every planet's holder (none in a match)

    friend bool operator==(const SpecialistSync&, const SpecialistSync&) = default;
};

struct SpecialistAck {
    uint32_t revision = 0;
};

// A card on a Sabacc board or in a hand (sabacc.h).
struct SabaccCardState {
    uint8_t type = 0;      // SabaccCardType
    int8_t value = 0;      // the card's own (table 1-12, side 1-7)
    int8_t counted = 0;    // what it counts for on a board (signed)
    bool from_hand = false;
    // Its item's grade (0 Flawed ... 3 Exceptional: plain, silver, gold,
    // rainbow). Sent in from_hand's byte (bit 0, the grade above it), so
    // a client that doesn't know it still reads from_hand.
    uint8_t grade = 0;
    // The emblems on its item (their item ids, up to 3; docs/SABACC.md,
    // Emblems): shown on the card, and stamped as it's played.
    std::vector<std::string> emblems;

    friend bool operator==(const SabaccCardState&, const SabaccCardState&) = default;
};

// A player waiting at a Sabacc table for someone to play.
struct SabaccSeeker {
    uint32_t entity = 0;
    std::string name;
    int64_t stake = 0;

    friend bool operator==(const SabaccSeeker&, const SabaccSeeker&) = default;
};

// Server -> client, repeated until acknowledged: the Sabacc table you sit at,
// your side deck, and your match if one is under way (server_sabacc.cpp).
struct SabaccSync {
    uint32_t revision = 0;
    std::string table;                  // the table's name (empty: not at one)
    std::vector<std::string> deck;      // your side deck: card ids, or "#<item id>" for a card with emblem slots
    std::vector<SabaccSeeker> seekers;  // the others waiting at this table
    int64_t seeking = 0;                // the stake you wait for a player at (0: you don't)
    std::string note;                   // what the table last told you
    uint32_t game = 0;                  // your match (0: none)
    bool house = false;                 // against the house
    bool practice = false;              // a practice hand: nothing staked
    int64_t stake = 0;
    std::string opponent;
    uint8_t you = 0;                    // your seat (0 or 1)
    uint8_t turn = 0;
    uint8_t phase = 0;                  // SabaccPhase
    uint8_t set_number = 0;
    uint8_t sets_to_win = 0;
    uint8_t set_end = 0;                // SabaccSetEnd
    int8_t set_winner = -1;
    int8_t winner = -1;                 // the match's, once over (-1: drawn)
    bool played = false;                // a hand card played this turn
    std::array<std::vector<SabaccCardState>, 2> boards;
    std::array<bool, 2> standing{};
    std::array<bool, 2> tiebreaker{};
    std::array<uint8_t, 2> sets{};
    std::vector<SabaccCardState> hand;  // yours
    uint8_t their_hand = 0;             // how many they hold
    float turn_left = 0;                // seconds left on a timed turn (0: untimed)
    int64_t payout = 0;                 // credits you got, once over
    uint8_t next_draw = 0;              // the table's next card, for a Card Sharp against the house (0: not shown)

    friend bool operator==(const SabaccSync&, const SabaccSync&) = default;
};

struct SabaccAck {
    uint32_t revision = 0;
};

// The arcade cabinets (arcade.h). Server -> client: the game you paid for,
// and the high scores of the cabinet you stand at (`here`; empty: none) and
// of every one. Sent until acked.
struct ArcadeSync {
    struct Line {
        std::string name;
        int64_t score = 0;
        friend bool operator==(const Line&, const Line&) = default;
    };
    uint32_t revision = 0;
    uint32_t game = 0;  // your play's number, one up each time (0: none yet)
    uint64_t seed = 0;
    std::string cabinet;  // where it was paid for, as `here`
    bool over = false;
    int64_t score = 0;    // over: what it came to
    uint8_t here_place = 0, galaxy_place = 0;  // over: the places it took (1: first, 0: none)
    std::string here;
    std::vector<Line> here_scores, galaxy_scores;  // best first, arcade_board_size of each
    int64_t best = 0;  // your own, at any cabinet
    std::string note;  // why a play didn't start
};

struct ArcadeAck {
    uint32_t revision = 0;
};

// Client -> server: what you did in your game's steps from `first` on
// (arcade_step), sent again until an ArcadeProgress says they're played.
struct ArcadeInput {
    uint32_t game = 0;
    uint32_t first = 0;
    std::vector<uint16_t> steps;  // at most max_arcade_input
};
inline constexpr size_t max_arcade_input = 400;

// Server -> client: how far the server has played your game.
struct ArcadeProgress {
    uint32_t game = 0;
    uint32_t steps = 0;
    int64_t score = 0;
    bool over = false;
};

// Server -> client: a Snapshot as the server sends it (docs/BACKEND.md). The
// snapshot is encoded as usual, then deflated (net/pack.h) with the encoded
// snapshot of tick `baseline` as the preset dictionary: one the client said it
// holds (InputBatch::snapshot_ack), or 0 for none. Unchanged state costs a few
// bytes instead of its full size.
// Client -> server: a line typed into the chat (ChatChannel): plain text for
// everyone, or a command (parse_chat_command: /say, /yell, /whisper, an
// emote...). `target`: the entity the player aims at (0: none), whom an
// emote typed without a name is done to.
struct ChatSend {
    std::string text;
    uint32_t target = 0;
};

// Server -> client: the chat's lines after the last the client acknowledged
// (ChatAck), sent again until it does.
struct ChatSync {
    std::vector<ChatLine> lines;
};

// Client -> server: the chat's lines up to `id` arrived.
struct ChatAck {
    uint32_t id = 0;
};

// Client -> server: a bug report from the pause menu: what the player wrote,
// and what the client says about itself (build, map, graphics). Each at most
// 2048 bytes. The server answers with a notice (sent, or why not).
struct BugReportSend {
    std::string text;
    std::string context;
    // A screenshot to follow (bug report 40): its size in bytes and a token
    // the client picked, which its BugShotParts carry; 0, 0: none.
    uint32_t shot_token = 0;
    uint32_t shot_size = 0;
};

// Client -> server: a piece of a bug report's screenshot (a JPEG), from
// `offset`, sent once the server has acknowledged what came before it.
struct BugShotPart {
    uint32_t token = 0;
    uint32_t offset = 0;
    std::vector<uint8_t> data;  // at most max_blob bytes

    friend bool operator==(const BugShotPart&, const BugShotPart&) = default;
};

// Server -> client: how much of a screenshot it has (`received` bytes), and
// whether it's kept (`done`) or refused (too big, too late, no room left).
struct BugShotAck {
    uint32_t token = 0;
    uint32_t received = 0;
    bool done = false;
    bool refused = false;

    friend bool operator==(const BugShotAck&, const BugShotAck&) = default;
};

// Client -> server: a screenshot for the website (F11; admins only) to follow
// in BugShotParts carrying `token` (BugShotAck answers, as for a bug
// report's): its size in bytes, and what the client says about where it was
// taken (at most 2048 bytes). A WebP of at most max_site_shot bytes.
struct SiteShotSend {
    uint32_t token = 0;
    uint32_t size = 0;
    std::string context;

    friend bool operator==(const SiteShotSend&, const SiteShotSend&) = default;
};

// Why a player is reported (the pause menu's Report Player): the rules the
// game's players agree to. The server keeps the reason's name
// (report_reason_name), so a stored report reads without this list.
enum class ReportReason : uint8_t {
    harassment,      // harassment or hate speech
    offensive_name,  // an offensive character name
    cheating,        // cheating or exploits
    bots,            // bots or multiboxing
    scamming,        // scamming
    other,
};
inline constexpr size_t report_reason_count = 6;
const char* report_reason_name(uint8_t reason);  // "Other" for one past the list

// Most characters of a report's details (the menu stops typing there; the
// server cuts what it's sent to it).
inline constexpr size_t max_report_chars = 1000;

// Client -> server: a report on another player, from the pause menu: their
// character's name, why, and what the reporter wrote (at most
// max_report_chars; at most 2048 bytes on the wire). The server answers with a
// notice (sent, or why not) and keeps it with the target's last chat lines.
struct PlayerReportSend {
    std::string target;
    uint8_t reason = uint8_t(ReportReason::other);
    std::string text;

    friend bool operator==(const PlayerReportSend&, const PlayerReportSend&) = default;
};

// Server -> client, repeated until acknowledged: the character's career
// (awards.h Career: battles, kills, medals...), for the Quest Log's
// Statistics tab. Sent by a server that keeps characters (the hub's).
struct CareerSync {
    uint32_t revision = 0;
    std::map<std::string, int64_t> career;

    friend bool operator==(const CareerSync&, const CareerSync&) = default;
};

// Client -> server: acknowledges CareerSync `revision`.
struct CareerAck {
    uint32_t revision = 0;
};

// Server -> client, repeated until acknowledged: every player structure
// standing on the planet (docs/HOUSING.md), whole, as they're placed and
// taken away. The client puts their collision and flattened ground into its
// world as the server has (structures.h apply_structures). Positions are
// floats on the wire, and the server keeps them as floats, so both have the
// same.
struct StructureEntry {
    uint64_t id = 0;
    std::string type;  // StructureType::id
    Vec3 position;
    // Which way it faces, radians (game yaw; the server keeps it as this
    // float): a player's are quarter turns (structure_yaw), a Game Master's
    // any (docs/HOUSING.md, Placement overhaul).
    float yaw = 0;
    // H2: whose, its sign, where it is in its life, and its doors for the
    // player this goes to.
    std::string owner;  // the owner's name ("" for an admin's)
    std::string name;   // its sign's ("" for its type's name)
    uint8_t state = 1;  // StructureState
    uint16_t ready_in = 0;  // building: seconds until it stands
    uint8_t condition = 100;  // percent
    bool locked = false;  // its doors are shut to this player (docs/HOUSING.md, Locked doors)
    // H3: goes up (wrapping) as its decor changes: ask again (DecorRequest)
    // when it isn't what our DecorSync said.
    uint16_t decor_rev = 0;

    friend bool operator==(const StructureEntry&, const StructureEntry&) = default;
};
// H8g: a city as the planetary map shows it: its name, its hall (the
// middle of its limits), the limits' radius, its rank (0 founding) and
// whether it's registered (named on the map, its civic buildings marked).
// H11: a settlement (rank 0 too, standing; its middle the house it was
// declared at).
struct CityMark {
    std::string name;
    Vec3 center;
    float radius = 0;
    uint8_t rank = 0;
    bool registered = false;
    bool settlement = false;
    friend bool operator==(const CityMark&, const CityMark&) = default;
};

// docs/HOUSING.md, H11: a villager standing in the house they live in (a
// roster bot by name: the client draws their body from the roster built
// into it, as their side's battles do), where they stand, which way they
// face, and what they wear (their first loadout's worn models, as an
// entity's: the client has no catalog to make them from).
struct VillagerEntry {
    uint64_t structure = 0;
    std::string name;
    Vec3 position;
    float yaw = 0;
    std::string worn;
    friend bool operator==(const VillagerEntry&, const VillagerEntry&) = default;
};

// docs/DUNGEONS.md, E4: a dungeon's gate as a client needs it: its doorway
// (game space: the sill's ends, its height, a point on the side it stops),
// its panel (y NaN: on the floor) and whether it's shut to this player.
struct GateInfo {
    std::string name;
    Vec3 from, to;
    float height = 3.5f;
    Vec3 outside;
    bool has_panel = false;
    Vec3 panel;
    std::string panel_look;
    bool shut = true;
    bool keypad = false;  // its panel asks for a number (MapGate::code; protocol 125)

    friend bool operator==(const GateInfo&, const GateInfo&) = default;
};

struct StructureSync {
    uint32_t revision = 0;
    std::vector<StructureEntry> structures;  // at most max_structures_synced
    // H8b: the service points of cities' civic buildings (a bank, a cloning
    // facility, a shuttleport...), used as a town's are (Welcome::vendors):
    // those whose city supports them, standing. At most max_city_services.
    std::vector<Vendor> services;
    // H8g: the planet's cities (at most max_city_marks).
    std::vector<CityMark> cities;
    // docs/DUNGEONS.md, E4: the planet's gates, in its [gate] order (a gate's
    // index, its id's offset from gate_id_base), at most max_gates_synced.
    std::vector<GateInfo> gates;
    // H11: the planet's villagers (at most max_villagers_synced).
    std::vector<VillagerEntry> villagers;

    friend bool operator==(const StructureSync&, const StructureSync&) = default;
};
// One message's most (about 70 KB at worst: every owner different, every
// sign named in full). A planet holds no more (PlacementRules::per_planet)
// until structures are sent by range.
inline constexpr size_t max_structures_synced = 1000;
inline constexpr size_t max_city_services = 255;
inline constexpr size_t max_city_marks = 64;
inline constexpr size_t max_gates_synced = 64;
inline constexpr size_t max_villagers_synced = 255;
inline constexpr size_t max_structure_name = 24;  // a sign's most characters

// Client -> server: acknowledges StructureSync `revision`.
struct StructureAck {
    uint32_t revision = 0;
};

// Client -> server: put up the structure an owned deed names at `position`,
// facing `yaw`; or, with check_only, only ask whether it could stand there
// (a placement ghost's green or red). Answered with StructurePlaceReply, the
// same serial. docs/HOUSING.md, Placement overhaul: with `move`, a placed
// structure moved there instead (its owner's, or anyone's for a Game
// Master); with `type` and no deed, a Game Master builds one (`owner`: a
// player it's given to; empty: the world's). Only a Game Master's yaw is
// kept as sent; anyone else's goes to the nearest quarter turn.
struct StructurePlaceRequest {
    uint64_t item_id = 0;
    Vec3 position;
    float yaw = 0;
    bool check_only = false;
    uint16_t serial = 0;
    uint64_t move = 0;
    std::string type;
    std::string owner;

    friend bool operator==(const StructurePlaceRequest&, const StructurePlaceRequest&) = default;
};

// Client -> server: a structure's terminal (docs/HOUSING.md, Ownership): a
// look at it, or something done to it, by its owner or an admin. `text`: a
// name (a sign's, or a player's); `amount`: credits. Answered with
// StructureReply.
struct StructureRequest {
    enum Action : uint8_t {
        info = 0,          // `structure`'s detail
        mine = 1,          // every structure we own, every planet's
        rename = 2,        // `text`: its sign ("" for its type's name)
        set_public = 3,
        set_private = 4,
        entry_add = 5,     // `text`: a player
        entry_remove = 6,
        ban_add = 7,
        ban_remove = 8,
        admin_add = 9,     // the owner only
        admin_remove = 10,
        transfer = 11,     // the owner only: `text` a player with the lots for it
        residence = 12,    // the owner only: declared their home (once a day)
        pay = 13,          // `amount` credits into its maintenance pool (repairs first)
        redeed = 14,       // the owner only: back to its deed, the pool refunded
        // H5, installations (docs/HOUSING.md, Part 4):
        collect = 15,        // its hopper's `text` resource ("": all), `amount` units (0: all) into our
                             // Material Vault: at a Harvester Network terminal, or by it
        deposit_power = 16,  // `amount` units of our vault's `text` energy into a harvester's power
        retarget = 17,       // owner and admins: harvest the `text` spawn (one of its choices)
        start = 18,          // owner and admins
        stop = 19,
        hopper_add = 20,     // owner and admins: `text` may collect from it
        hopper_remove = 21,
        // H7, factories (docs/HOUSING.md, Part 4). Collect takes its output
        // hopper's items (`text`: an item id, "" all) into our inventory.
        factory_load = 22,    // the owner: their Recipe Preset `text`, `amount` crafts; its materials from their vault
        factory_fill = 23,    // owner and admins: materials for the rest of its run from our vault
        factory_unload = 24,  // the owner: its run cleared, its input hopper back into their vault
        // H8, cities (docs/HOUSING.md, Part 6).
        city_rename = 25,     // its city's mayor, at its city hall: `text` the city's new name
        // H8c, at a city hall:
        city_deposit = 26,    // anyone: `amount` credits into its city's treasury
        city_tax = 27,        // its mayor: tax `text` ("income", "property", "sales", "travel") set to `amount`
        city_register = 28,   // its mayor: registered (`amount` 1) or not (0)
        // H8d, at a city hall:
        city_stand = 29,          // a citizen with the Politician licence: stand for mayor (`amount` 1) or not (0)
        city_vote = 30,           // a citizen: vote for `text` (the mayor or a candidate)
        city_militia_add = 31,    // its mayor: `text` (a citizen) joins its militia
        city_militia_remove = 32, // its mayor: `text` leaves it
        city_ban_add = 33,        // its mayor or militia: `text` (no citizen) banned from its services
        city_ban_remove = 34,     // its mayor or militia: `text` no longer
        // H8e, at a city hall:
        city_zoning = 35,         // its mayor: zoned (`amount` 1) or not (0)
        city_permit_add = 36,     // its mayor or militia: `text` may put up structures within its limits
        city_permit_remove = 37,  // its mayor or militia: `text` no longer
        // H8f, at a city hall:
        city_specialize = 38,     // its mayor: specialization `text` (an id; "" none)
        // H9, its Vendor list (owner and admins): `text` may put a vendor in it.
        vendor_add = 39,
        vendor_remove = 40,
        // docs/HOUSING.md, Placement overhaul: a Game Master packs it up
        // (its deed, decor and storage back to its owner; a world one's gone).
        gm_pack_up = 41,
        // docs/HOUSING.md, H11 (villager settlements):
        settlement_declare = 42,  // a Politician, at a house of theirs: a settlement here, its villagers `text`'s faction
        villager_house = 43,      // its owner, the mayor where it stands: given up to a villager of the city's faction
        senate_appeal = 44,       // its owner: evict its villager? `text` the reason, `note` the argument
        appeal_pay = 45,          // its owner: pay the Senate's ruling (`amount` its credits) and evict them
        // docs/HOUSING.md, H12, at a city hall: its mayor sets a perk (`text`
        // "sales", "travel" or "build") to a standing (`amount` a RepTier,
        // Friendly 3 to Exalted 6; 0 none).
        city_perk = 46,
        // docs/CITY_BATTLES.md Part 8, a city ship: from under it, aboard
        // (`amount` 1); from where you came aboard, down under it (0).
        // Anyone not banned from its city.
        city_ship_board = 47,
    };
    uint64_t structure = 0;
    uint8_t action = info;
    std::string text;
    int64_t amount = 0;
    std::string note;  // H11: a Senate appeal's argument (at most 2,000 bytes)

    friend bool operator==(const StructureRequest&, const StructureRequest&) = default;
};

// A structure as its terminal shows it.
struct StructureDetail {
    uint64_t id = 0;
    std::string type;    // StructureType::id
    std::string name;    // its sign's ("" for its type's)
    std::string owner;
    std::string planet;
    Vec3 position;
    uint8_t state = 1;   // StructureState
    uint8_t condition = 100;  // percent
    bool is_public = false;
    bool residence = false;   // its owner's declared home
    bool can_manage = false;  // the asker is its owner or an admin
    bool is_owner = false;
    bool can_collect = false; // H5: the asker may collect its hopper (owner, admin or its Hopper list)
    // docs/HOUSING.md, Placement overhaul: the asker may move it (its owner,
    // a house standing; or a Game Master), and manages it as a Game Master.
    bool can_move = false;
    bool gm = false;
    float pool = 0;           // credits in its maintenance pool
    float maintenance = 0;    // credits an hour
    int32_t repair = 0;       // credits to make it whole (condition 100%)
    std::vector<std::string> admins, entry, bans;
    // H5: an installation's (StructureReply::resources has the spawns named).
    std::string resource;      // the spawn it harvests ("": none chosen)
    std::string status;        // why it isn't working ("": it is; installation_status)
    bool running = false;
    float concentration = 0;   // its spawn's at its spot (0..1)
    float rate = 0;            // units (a generator's power) an hour, at full power
    float power = 0;           // a harvester's own deposited power
    float power_draw = 0;      // a harvester's power an hour
    float powered = 1;         // the share of it it had (0..1)
    float hopper_capacity = 0;
    int32_t spawn_ends_in = -1;  // seconds (-1: no end)
    struct Hopper {
        std::string resource;
        float amount = 0;
        friend bool operator==(const Hopper&, const Hopper&) = default;
    };
    std::vector<Hopper> hopper;      // at most max_hopper_entries
    std::vector<std::string> hoppers;  // its Hopper list (managers only)
    std::vector<std::string> vendors;  // H9: its Vendor list (managers only)
    // Its owner's grid on its planet, an hour: what their generators make
    // and what their harvesters draw from it.
    float grid_supply = 0, grid_demand = 0;
    // `info` only: the spawns it could harvest where it stands, with their
    // concentration there (in StructureReply::resources too).
    std::vector<std::string> choices;
    std::vector<float> choice_concentration;
    // H7: a factory's (`rate` is its crafts an hour, `hopper` its input
    // hopper, `status` and `running` as an installation's).
    std::string factory_preset;     // its run's preset ("": nothing loaded)
    std::string factory_schematic;  // a SchematicDef id
    std::string factory_item;       // what it makes: an ItemDef id
    uint8_t factory_mark = 0;
    uint16_t factory_count = 0;     // crafts asked for
    uint16_t factory_made = 0;
    uint16_t factory_supplied = 0;  // crafts its input hopper holds the materials for
    float factory_progress = 0;     // the next craft's part done (0..1)
    // Its grade odds: Flawed, Standard, Fine, Exceptional (all 0: ungraded).
    std::array<float, 4> factory_odds{};
    std::vector<Hopper> factory_materials;  // what a craft takes
    struct Module {
        std::string item;       // an ItemDef id
        uint8_t per_craft = 1;  // a craft takes so many
        uint16_t held = 0;      // it holds so many
        friend bool operator==(const Module&, const Module&) = default;
    };
    std::vector<Module> factory_modules;    // at most max_factory_modules
    struct Output {
        std::string item;
        uint8_t grade = 1;
        uint8_t mark = 0;
        uint16_t quantity = 1;  // each one's stack
        uint16_t count = 0;
        friend bool operator==(const Output&, const Output&) = default;
    };
    std::vector<Output> output;     // its output hopper (collectors only), at most max_factory_outputs
    uint16_t output_capacity = 0;
    // H8: the city it stands in ("": none), and a city hall's city.
    std::string city;
    // H8b, a civic building's: what it does for its city, or why it doesn't.
    std::string civic_note;
    // H11: its villager ("" none) and their faction; whether the asker may
    // declare a settlement here or give it to a villager; its owner's appeal
    // to the Senate (what's become of it, "" none), the credits its ruling
    // asks (-1 none to pay; 0 none), and seconds before their account may
    // appeal again (0: now).
    std::string villager;
    std::string villager_faction;
    bool may_settle = false;
    bool may_house_villager = false;
    std::string appeal;
    int64_t appeal_cost = -1;
    uint32_t appeal_wait = 0;
    struct CityHall {
        uint64_t id = 0;
        std::string name;
        std::string mayor;
        bool is_mayor = false;     // the asker
        uint8_t rank = 0;          // 0: founding (its first citizens not yet come)
        std::string rank_name;
        uint16_t citizens = 0;
        uint16_t next_citizens = 0;  // the next rank's (or the first's, founding; 0 at the top)
        float radius = 0;            // its limits, meters
        uint32_t deadline_in = 0;    // founding: seconds left to gain its first citizens
        uint32_t update_in = 0;      // seconds to its next rank update
        std::vector<std::string> citizen_names;  // at most max_city_citizen_names
        // H8b: its civic buildings (but the hall), and why the city no longer
        // supports one ("" if it does): packed up in warning_in seconds.
        struct Civic {
            std::string name;
            std::string problem;
            friend bool operator==(const Civic&, const Civic&) = default;
        };
        std::vector<Civic> civic;  // at most max_city_civic
        uint32_t warning_in = 0;
        // H8c: its treasury, taxes and registration; and what its
        // maintenance (its own and its civic buildings') costs a week.
        int64_t treasury = 0;
        uint16_t income_tax = 0;   // credits a week from each citizen
        uint8_t property_tax = 0;  // percent
        uint8_t sales_tax = 0;     // percent
        uint16_t travel_fee = 0;   // credits
        bool registered = false;
        int64_t weekly_upkeep = 0;
        // H8d: its election (the mayor first, then each candidate in the
        // order they stood, and their votes so far), seconds to its count;
        // the asker's place in it; its militia and those it bans.
        struct Candidate {
            std::string name;
            uint16_t votes = 0;
            friend bool operator==(const Candidate&, const Candidate&) = default;
        };
        std::vector<Candidate> ballot;  // at most max_city_candidates
        uint32_t term_in = 0;
        std::string my_vote;      // "" none
        bool is_citizen = false;  // the asker's: a citizen (votes)
        bool standing = false;    // stands for mayor
        bool may_stand = false;   // could (a citizen with the licence, mayor of no other city)
        bool is_militia = false;  // in its militia (bans)
        std::vector<std::string> militia;  // at most max_city_people
        std::vector<std::string> bans;     // at most max_city_people
        // H8e: whether it's zoned, its permit list, and whether the asker
        // may put up structures within its limits.
        bool zoned = false;
        bool may_build = false;
        std::vector<std::string> permits;  // at most max_city_people
        // H8f: its specialization ("" none: an id), seconds before its mayor
        // may choose again, the rank one is taken at, and what there is
        // (whether its mayor knows the perk for each).
        struct Specialization {
            std::string id;
            std::string name;
            std::string effect;
            int64_t upkeep = 0;
            bool known = false;
            friend bool operator==(const Specialization&, const Specialization&) = default;
        };
        std::string specialization;
        uint32_t specialize_in = 0;
        uint8_t specialization_rank = 0;
        std::vector<Specialization> specializations;  // at most max_city_specializations
        // After H9: its ledger, for its mayor and militia (empty for anyone
        // else): the newest last, at most max_city_ledger_lines; amounts in
        // whole credits (in above 0, out below).
        struct LedgerLine {
            uint16_t days_ago = 0;
            std::string kind;
            std::string who;
            int64_t amount = 0;
            friend bool operator==(const LedgerLine&, const LedgerLine&) = default;
        };
        std::vector<LedgerLine> ledger;
        // H11: a settlement (rank 0, its "hall" the house it was declared
        // at), its faction, and its villagers' names (at most
        // max_city_citizen_names), who count toward its rank.
        bool settlement = false;
        std::string faction;
        std::vector<std::string> villagers;
        // H12: its mayor's perks (a RepTier each, 0 none: City::perk_sales
        // and the rest) and the asker's standing with the city (a RepTier).
        uint8_t perk_sales = 0;
        uint8_t perk_travel = 0;
        uint8_t perk_build = 0;
        uint8_t my_standing = 2;
        friend bool operator==(const CityHall&, const CityHall&) = default;
    };
    bool is_city_hall = false;
    CityHall city_hall;

    friend bool operator==(const StructureDetail&, const StructureDetail&) = default;
};
inline constexpr size_t max_hopper_entries = 32;
inline constexpr size_t max_structure_choices = 16;  // (a planet keeps 12 minerals: docs/MATERIALS.md)
inline constexpr size_t max_factory_outputs = 16;
inline constexpr size_t max_factory_modules = 4;
inline constexpr size_t max_city_citizen_names = 100;
inline constexpr size_t max_city_civic = 64;
inline constexpr size_t max_city_candidates = 32;
inline constexpr size_t max_city_people = 64;
inline constexpr size_t max_city_specializations = 16;
inline constexpr size_t max_city_ledger_lines = 60;

// Server -> client: a StructureRequest's answer: what was done (or why not),
// and the structures it's about (one, or all ours for `mine`).
struct StructureReply {
    uint32_t serial = 0;  // goes up with each reply
    bool ok = false;
    std::string message;
    uint8_t lots_used = 0;
    std::vector<StructureDetail> structures;  // at most max_structure_details
    // H5: the asker stands at a Harvester Network terminal (collects reach
    // every planet's); and the resources the details name (hoppers,
    // spawns, choices), at most max_resource_active.
    bool at_network = false;
    std::vector<ResourceDef> resources;

    friend bool operator==(const StructureReply&, const StructureReply&) = default;
};
inline constexpr size_t max_structure_details = 32;
inline constexpr size_t max_structure_list = 50;  // names on one of its lists

// Server -> client: a StructurePlaceRequest's answer: ok, or why not ("too
// close to Anchorhead"); placed when it went up.
struct StructurePlaceReply {
    uint16_t serial = 0;
    bool ok = false;
    bool placed = false;
    std::string reason;
    // Where what's in the way is, for the ghost to mark (has_blocker), and
    // how far round it the rule keeps (0: just there): PlacementProblem's.
    bool has_blocker = false;
    Vec3 blocker;
    float blocker_radius = 0;

    friend bool operator==(const StructurePlaceReply&, const StructurePlaceReply&) = default;
};

// Client -> server: a structure's decor, please (answered with DecorSync).
struct DecorRequest {
    uint64_t structure = 0;

    friend bool operator==(const DecorRequest&, const DecorRequest&) = default;
};

// A piece of decor placed in a structure (docs/HOUSING.md, Part 2).
struct DecorPiece {
    uint64_t id = 0;
    std::string def_id;  // ItemDef id
    uint8_t grade = 1;   // ItemGrade
    std::string name;    // its own name ("" for its item's)
    uint8_t cell = 0;    // its room's cell
    Vec3 position;       // the structure's own space
    float yaw = 0, pitch = 0, roll = 0;  // radians
    uint8_t quality = 0;  // 1..100 (item_quality); 0: it has none

    friend bool operator==(const DecorPiece&, const DecorPiece&) = default;
};

// Server -> client: a DecorRequest's answer: every piece placed in a
// structure, and the decor_rev that's as of.
struct DecorSync {
    uint64_t structure = 0;
    uint16_t rev = 0;
    std::vector<DecorPiece> pieces;  // at most max_decor_synced
    // Its Quality Score (structures.h, QualityScore), over every piece.
    uint32_t quality_total = 0;
    uint16_t quality_pieces = 0;

    friend bool operator==(const DecorSync&, const DecorSync&) = default;
};
inline constexpr size_t max_decor_synced = 600;  // past any structure's decor limit (about 30 KB at worst)

// Client -> server: decorating (an admin of the structure, inside it): an
// inventory item placed (`id` the item's), a placed piece moved or picked
// back up (`id` the piece's). Position and turns are in the structure's own
// space. Answered with DecorReply, the same serial (sent again for a
// repeated serial).
struct DecorEdit {
    enum Action : uint8_t { place = 0, move = 1, pickup = 2 };
    uint16_t serial = 0;
    uint64_t structure = 0;
    uint8_t action = place;
    uint64_t id = 0;
    Vec3 position;
    float yaw = 0, pitch = 0, roll = 0;

    friend bool operator==(const DecorEdit&, const DecorEdit&) = default;
};
struct DecorReply {
    uint16_t serial = 0;
    bool ok = false;
    uint64_t piece = 0;  // the piece placed or moved
    std::string message;

    friend bool operator==(const DecorReply&, const DecorReply&) = default;
};

// Client -> server: a storage container placed in a structure: a look in
// it, an inventory item put in (`item` the item's), or one taken out
// (`item` the stored one's). Answered with ContainerSync, the same serial.
struct ContainerRequest {
    enum Action : uint8_t { open = 0, put = 1, take = 2 };
    uint16_t serial = 0;
    uint64_t structure = 0;
    uint64_t piece = 0;
    uint8_t action = open;
    uint64_t item = 0;

    friend bool operator==(const ContainerRequest&, const ContainerRequest&) = default;
};
struct ContainerSync {
    uint16_t serial = 0;
    uint64_t structure = 0;
    uint64_t piece = 0;
    bool ok = false;
    std::string message;
    uint16_t capacity = 0;
    std::vector<ItemInstance> items;  // what's in it: their ids are the stored items'

    friend bool operator==(const ContainerSync&, const ContainerSync&) = default;
};
inline constexpr size_t max_container_items = 500;  // ItemDef::decor_container's most

// Client -> server: a Merchant's vendor placed in a structure (docs/HOUSING.md,
// Part 7, H9). Anyone: a look at its stock (open), or a stocked item bought
// (`item` the stock's id, at its price and the city's sales tax there). Its
// owner: an inventory item stocked (`item`, `amount` its price), a stocked
// one taken back (`item`), credits paid into its maintenance pool
// (`amount`), or a name for it (`text`, "" its own). Answered with
// VendorSync, the same serial.
struct VendorRequest {
    // After H9: look, `text` another vendor item's id (a Terminal = vendor
    // decor item), its look; stock_factory, what its owner's factories have
    // made (`item` one factory's id, 0 all of theirs), each at `amount`.
    // H12, a city quartermaster (a vendor its city's mayor owns, in the
    // city): stock's `tier` is the standing with the city its buyer needs (a
    // RepTier, Friendly 3 to Exalted 6; 0 none); set_tier changes a stocked
    // `item`'s to `tier`.
    enum Action : uint8_t {
        open = 0, stock = 1, unstock = 2, buy = 3, pay = 4, rename = 5, look = 6, stock_factory = 7, set_tier = 8
    };
    uint16_t serial = 0;
    uint64_t structure = 0;
    uint64_t piece = 0;
    uint8_t action = open;
    uint64_t item = 0;
    int64_t amount = 0;
    std::string text;
    uint8_t tier = 0;

    friend bool operator==(const VendorRequest&, const VendorRequest&) = default;
};
struct VendorSync {
    uint16_t serial = 0;
    uint64_t structure = 0;
    uint64_t piece = 0;
    bool ok = false;
    std::string message;
    std::string name;        // "Lyra's Vendor", or the name its owner gave it
    std::string owner;
    bool mine = false;       // the asker owns it
    bool selling = false;    // its pool isn't empty
    uint8_t sales_tax = 0;   // percent: the city's it stands in
    int32_t pool = 0;        // credits (its owner's view; 0 for others)
    float upkeep = 0;        // credits an hour
    uint16_t capacity = 0;
    std::string look;        // its item's id (after H9: its owner chooses among the vendor items)
    // H12: a city quartermaster (its owner the mayor of the city it stands
    // in), that city's name and the asker's standing with it (a RepTier).
    bool quartermaster = false;
    std::string city;
    uint8_t my_standing = 2;
    struct Stock {
        ItemInstance item;   // its id the stock's
        int64_t price = 0;
        uint8_t tier = 0;    // H12: the standing it asks (a quartermaster's; 0 none)
        friend bool operator==(const Stock&, const Stock&) = default;
    };
    std::vector<Stock> stock;

    friend bool operator==(const VendorSync&, const VendorSync&) = default;
};
inline constexpr size_t max_vendor_stock = 100;

// Client -> server: a City Quest Terminal in a player city (docs/HOUSING.md,
// H12). Anyone: its city's quests (open), one taken (accept, `quest`), or a
// bring step's items handed in (hand_in: every city quest of this city that
// waits on them). A citizen: a quest written (post: its title, text, steps,
// reward each time, times, the standing it asks for, and inventory items
// escrowed, one to each completion) or one of theirs taken down (withdraw:
// what's left comes back). Answered with CityQuestSync, the same serial.
struct CityQuestStepWire {
    uint8_t kind = 0;    // a CityQuestStepKind
    std::string target;  // an item's id, a creature type's, a villager's name
    std::string label;   // its name (the server's, in a sync)
    uint16_t count = 1;
    bool has_where = false;
    Vec3 where;          // game space
    float radius = 0;

    friend bool operator==(const CityQuestStepWire&, const CityQuestStepWire&) = default;
};
struct CityQuestRequest {
    enum Action : uint8_t { open = 0, post = 1, withdraw = 2, accept = 3, hand_in = 4 };
    uint16_t serial = 0;
    uint64_t structure = 0;
    uint64_t piece = 0;
    uint8_t action = open;
    uint64_t quest = 0;
    std::string title;
    std::string text;
    std::vector<CityQuestStepWire> steps;
    int64_t credits = 0;
    uint8_t times = 1;
    uint8_t tier = 2;             // a RepTier (2: Neutral)
    std::vector<uint64_t> items;  // inventory items' ids

    friend bool operator==(const CityQuestRequest&, const CityQuestRequest&) = default;
};
struct CityQuestSync {
    uint16_t serial = 0;
    uint64_t structure = 0;
    uint64_t piece = 0;
    bool ok = false;
    std::string message;
    std::string city;           // its name
    int32_t standing = 0;       // the asker's with it
    bool citizen = false;       // the asker may write its quests
    uint8_t mine_posted = 0;    // the asker's quests up (in all cities), and the most
    uint8_t mine_limit = 0;
    uint8_t city_posted = 0;    // this city's quests up, and the most its rank allows
    uint8_t city_limit = 0;
    uint8_t xp_left = 0;        // city quests that still pay experience today
    struct Entry {
        uint64_t id = 0;
        std::string title;
        std::string text;
        std::string author;
        int64_t credits = 0;
        std::vector<ItemInstance> items;  // still escrowed, the next first
        uint8_t times = 0;    // completions left
        uint8_t open = 0;     // of those, not held by someone taking it
        uint8_t tier = 2;     // the standing it asks for
        int64_t expires = 0;  // unix seconds
        bool mine = false;    // the asker wrote it
        bool taken = false;   // the asker has it
        bool done = false;    // the asker has done it (once each)
        std::vector<CityQuestStepWire> steps;
        friend bool operator==(const Entry&, const Entry&) = default;
    };
    std::vector<Entry> quests;
    // For writing one (citizens only): the planet's creature types and the
    // city's villagers.
    struct Choice {
        std::string id;
        std::string name;
        uint16_t level = 0;
        Vec3 where;
        friend bool operator==(const Choice&, const Choice&) = default;
    };
    std::vector<Choice> creatures;
    std::vector<Choice> villagers;

    friend bool operator==(const CityQuestSync&, const CityQuestSync&) = default;
};
inline constexpr size_t max_city_quest_list = 200;
inline constexpr size_t max_city_quest_choices = 400;

// Resources (docs/HOUSING.md, Part 3, H4). Client -> server every 10 s, and
// sooner while its vault or presets name resources it hasn't been told of:
// the planet's spawns when `active_rev` isn't the server's, and the named
// resources (static ones, or any planet's spawns, ended ones too).
struct ResourceRequest {
    uint32_t active_rev = 0;
    std::vector<std::string> ids;

    friend bool operator==(const ResourceRequest&, const ResourceRequest&) = default;
};
inline constexpr size_t max_resource_ids = 32;
// Server -> client. `active`: the resources extracted on this planet now (its
// spawns; a server without spawns, its static ones), when has_active.
// `infos`: those of the asked ids it knows.
struct ResourceReply {
    uint32_t active_rev = 0;
    bool has_active = false;
    std::vector<ResourceDef> active;
    std::vector<ResourceDef> infos;

    friend bool operator==(const ResourceReply&, const ResourceReply&) = default;
};
inline constexpr size_t max_resource_active = 64;
inline constexpr size_t max_resource_peaks = 8;

struct PackedSnapshot {
    uint32_t tick = 0;      // the packed snapshot's server tick
    uint32_t baseline = 0;  // the dictionary's server tick; 0: none
    std::vector<uint8_t> data;
};

// Client -> server, in a space battle: Battlefront's Lock Target key, a tap
// (`next`: the enemy ship nearest the aim, or the one after the locked one)
// or held (`clear`), and its Auto Target option (`lock`: the enemy ship just
// hit, `vehicle`, when none is locked).
struct TargetRequest {
    enum Action : uint8_t { next = 0, clear = 1, lock = 2 };
    Action action = next;
    uint32_t vehicle = 0;

    friend bool operator==(const TargetRequest&, const TargetRequest&) = default;
};

// Server -> client, repeated until a GroupAck with its revision: your group
// (groups.h), an invite waiting for you, and the loot rolls you're in.
struct GroupMember {
    std::string name;
    std::string where;    // a planet's name, a battle's; "" offline
    uint32_t entity = 0;  // on your server, else 0

    friend bool operator==(const GroupMember&, const GroupMember&) = default;
};
struct LootRollState {
    uint32_t id = 0;
    LootItemEntry item;  // (its slot unused)
    float seconds_left = 0;  // as sent
    uint8_t choice = 0;      // GroupRequest::Choice yours: 0 none yet
    std::string from;        // the corpse's name

    friend bool operator==(const LootRollState&, const LootRollState&) = default;
};
inline constexpr size_t max_group_rolls = 32;
struct GroupSync {
    uint32_t revision = 0;
    std::string leader;               // "" in no group
    std::vector<GroupMember> members;
    std::string invite_from;          // who asks you to join them ("" none)
    std::vector<LootRollState> rolls;
    // A trip offered (docs/DUNGEONS.md, E1): who's going (trip_from) and
    // where (an instance's name, "Corellian Corvette"); "" none. Answered
    // with GroupRequest::trip_accept or trip_decline.
    std::string trip_from;
    std::string trip;

    friend bool operator==(const GroupSync&, const GroupSync&) = default;
};
struct GroupAck {
    uint32_t revision = 0;
};

// Client -> server: answer an invite, leave your group, roll on loot, or
// answer a trip offer.
struct GroupRequest {
    enum Action : uint8_t { accept = 0, decline = 1, leave = 2, roll = 3, trip_accept = 4, trip_decline = 5 };
    enum Choice : uint8_t { none = 0, need = 1, greed = 2, pass = 3 };
    Action action = accept;
    uint32_t roll_id = 0;  // a roll's (LootRollState::id)
    Choice choice = none;

    friend bool operator==(const GroupRequest&, const GroupRequest&) = default;
};

// Server -> client, repeated until a SocialAck with its revision: your
// friends and the players you ignore (docs/SOCIAL.md), in the order added.
// A friend is "shown" (on your map, at x z) only while you're both on this
// server's open world, each of you has the other as a friend, they're not
// cloaked, and you two couldn't fight each other just then (PvP).
struct FriendState {
    std::string name;
    std::string where;    // a planet's name, a battle's; "" offline
    bool mutual = false;  // they have you as a friend too
    bool shown = false;   // where they are is below (to the metre)
    float x = 0, z = 0;   // game space

    friend bool operator==(const FriendState&, const FriendState&) = default;
};
struct SocialSync {
    uint32_t revision = 0;
    std::vector<FriendState> friends;  // at most friends_max
    std::vector<std::string> ignores;  // at most ignores_max

    friend bool operator==(const SocialSync&, const SocialSync&) = default;
};
struct SocialAck {
    uint32_t revision = 0;
};

// Client -> server: the placement editor (docs/HUB_EDITOR.md), an admin's on
// a local server whose hub files are a checkout's: the hub's placed things
// near them (list), or one moved (move: the `index`th of `kind`'s, a
// HubPlaceKind, to `position`, game space, y what the crosshair hit, facing
// `yaw` if it has one). Answered with HubEditReply.
struct HubEditRequest {
    enum Action : uint8_t { list = 0, move = 1 };
    uint16_t serial = 0;
    uint8_t action = list;
    uint8_t kind = 0;
    uint32_t index = 0;
    Vec3 position;
    float yaw = 0;

    friend bool operator==(const HubEditRequest&, const HubEditRequest&) = default;
};
// One placed thing: where it is now, and where it's written (its file,
// the hubs folder's, and its header's line).
struct HubEditEntry {
    uint8_t kind = 0;
    uint32_t index = 0;
    std::string name;
    Vec3 position;
    float yaw = 0;
    bool has_yaw = false;
    std::string file;
    uint32_t line = 0;

    friend bool operator==(const HubEditEntry&, const HubEditEntry&) = default;
};
inline constexpr size_t max_hub_edit_entries = 128;
// Server -> client: a HubEditRequest's answer: ok or why not, what was done
// ("Banker moved: mos_eisley.ini line 212"), and the placed things near
// (nearest first).
struct HubEditReply {
    uint16_t serial = 0;
    bool ok = false;
    std::string message;
    std::vector<HubEditEntry> entries;

    friend bool operator==(const HubEditReply&, const HubEditReply&) = default;
};
// Server -> every client: one of the hub's lists' places moved by the editor
// (a vendor's or service's, a mission terminal's, a workbench's, a
// quartermaster's, a recruiter's: its index in the Welcome's list; a
// person: its entity, a quest person's place too).
struct HubPlaceMoved {
    uint8_t kind = 0;
    uint32_t index = 0;
    uint32_t entity = 0;
    Vec3 position;

    friend bool operator==(const HubPlaceMoved&, const HubPlaceMoved&) = default;
};

using Message = std::variant<Hello, Welcome, Refused, InputBatch, Snapshot, Goodbye, SpawnRequest, QueueRequest,
                             Transfer, InventorySync, InventoryAck, SaveLoadoutRequest, SwitchLoadoutRequest,
                             ShopBuyRequest, DestroyItemRequest, LootTakeRequest, VendorSellRequest, UseItemRequest,
                             QuestSync, QuestAck, QuestRequest, ProfessionSync, ProfessionAck, CraftingSync,
                             CraftingAck, GatherRequest, CraftRequest, ServiceRequest, SpecialistRequest,
                             SpecialistSync, SpecialistAck, PackedSnapshot, ChatSend, ChatSync, ChatAck, SabaccSync,
                             SabaccAck, BugReportSend, CareerSync, CareerAck,
                             StructureSync, StructureAck, StructurePlaceRequest, StructurePlaceReply,
                             StructureRequest, StructureReply, DecorRequest, DecorSync, DecorEdit, DecorReply,
                             ContainerRequest, ContainerSync, ResourceRequest, ResourceReply, TargetRequest,
                             VendorRequest, VendorSync, GroupSync, GroupAck, GroupRequest, BugShotPart,
                             BugShotAck, PlayerReportSend, SiteShotSend, SocialSync, SocialAck,
                             HubEditRequest, HubEditReply, HubPlaceMoved, CityQuestRequest, CityQuestSync,
                             ArcadeSync, ArcadeAck, ArcadeInput, ArcadeProgress>;

std::vector<uint8_t> encode(const Message& message);
// Throws PacketError on malformed packets or another protocol version.
Message decode(std::span<const uint8_t> packet);

// Most inputs one InputBatch carries.
inline constexpr size_t max_batched_inputs = 16;

} // namespace swbfo::core::net
