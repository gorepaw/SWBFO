#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/ini.h"
#include "swbfo/core/items.h"
#include "swbfo/core/loadout.h"
#include "swbfo/core/npc_special.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/vec3.h"

namespace swbfo::core {

// Stage 12 (docs/ROADMAP.md, docs/PROFESSIONS.md): Waves 7B and 7C. What the
// specialist and companion professions do, as data (game/professions/
// specialists.ini) and as the rules the server plays them by:
//
//   - abilities: a profession's active kit, taught by its perks
//     (healing darts, bolas, cloaks, spawn beacons, performances...);
//   - timed effects: buffs and debuffs on characters (and the gear they make);
//   - companions: creatures hatched from Bio-Engineered eggs and assembled
//     droids (no taming since admin request 241, 2026-12-23), kept in a
//     character's datapad, one fielded at a time, some rideable as mounts;
//   - jobs: bounty marks, contraband runs, hunts, gigs, orders and faction
//     missions from profession terminals, as quests;
//   - the bazaar: player listings, fees and price history (Merchant);
//   - slicing: permanent sidegrades on weapons and armor (Smuggler).

// ---------------------------------------------------------------------------
// Abilities

// What using an ability does.
enum class AbilityEffect : uint8_t {
    buff,          // timed modifiers on its targets (self, or allies in `radius`)
    heal,          // `amount` health to one target
    heal_area,     // `amount` health to allies within `radius` of where it lands
    damage_area,   // `amount` damage of `damage_type` to enemies within `radius`
    hazard,        // a cloud: `amount` damage a second within `radius` for `duration`
    cleanse,       // ends a target's debuffs
    revive,        // brings a dead ally back
    cloak,         // hidden from enemies for `duration`, broken by firing
    mark,          // an enemy shown to the user's side for `duration`
    snare,         // slows an enemy (its modifiers) for `duration`
    jump,          // a jump pack: up and forward by `amount` m/s
    deploy,        // places a Deployable (`deploy`) where it lands
    strike,        // a call-in: `amount` damage within `radius` after `delay`
    supply,        // a call-in: health and ammo canisters where it lands
    vehicle_repair,  // `amount` (a share) of the user's vehicle's health back
    vehicle_guard,   // the user's vehicle takes less damage for `duration`
    companion_repair,     // `amount` (a share) of the fielded companion's health back
    companion_overcharge, // the fielded companion hits harder for `duration`
    perform,       // starts or stops a performance (Entertainer)
    track,         // marks creatures within `radius` (Ranger)
    seeker,        // reveals the user's bounty marks (Bounty Hunter)
    hvt,           // marks the enemy side's best soldier (Bounty Hunter)
    sample_dna,    // a creature, living or dead: a DNA sample (Bio-Engineer)
    blind,         // enemies within `radius` blinded for `duration`: players see white, no HUD; AIs can't see (Smuggler)
    vehicle_boost,   // the user's modifiers while driving, for `duration` (a Pilot's Afterburner)
    vehicle_flare,   // explosives do nothing to the user's vehicle for `duration` (a Pilot's Flares)
    companion_self_destruct,  // the user's droids explode: `amount` within `radius` (Droid Operations)
    // The Force's (docs/JEDI.md, J5): enemies in the cone aimed (`range`,
    // `arc`, the `targets` nearest) take `amount` and are knocked down for
    // `stagger` s: thrown away at `knockback` m/s (a push), or brought to
    // the user's feet (a pull).
    force_push,
    force_pull,
    // Held (Hold): Choke lifts the enemy in its cone off the ground and
    // hurts them, `amount` a second; Lightning strikes every enemy in its
    // cone, `amount` a second up close to `amount_far` at its end.
    choke,
    lightning,
    // Saber Throw: the lightsaber in hand flies toward the crosshair at
    // `speed` out to `range` (or a wall), then back to the user's hand in
    // `return_time`; everyone in its path within `radius` takes `amount`,
    // once a throw. Its user has no saber till it's caught.
    saber_throw,
};

// Who an ability is aimed at.
enum class AbilityTarget : uint8_t { self, ally, enemy, ground, creature };

// Something an ability leaves standing in the world.
enum class DeployKind : uint8_t {
    none,
    heal_aura,     // heals allies within its radius (bacta dispenser)
    buff_aura,     // keeps its ability's buff on allies within its radius (holo-emitter)
    sensor,        // marks enemies within its radius (motion sensor, recon probe)
    trap,          // snares and hurts the first enemy to come within its radius
    spawn_beacon,  // in a match: the user's side can spawn at it
    camp,          // heals, and makes loadout switches quick, within its radius (an Architect's field camp)
    rest,          // heals within its radius (an Architect's rest spot)
    barricade,     // your side within its radius takes less damage (an Architect's field barricade)
};

struct AbilityDef {
    std::string id;
    std::string name;
    std::string description;
    std::string profession;  // whose kit it is
    int level = 1;           // the profession level it needs (its perk's tier)
    AbilityEffect effect = AbilityEffect::buff;
    AbilityTarget target = AbilityTarget::self;
    DeployKind deploy = DeployKind::none;
    double cooldown = 10;  // seconds
    double range = 0;      // m the target may be from the user (0: touch, 3 m)
    double radius = 0;     // m
    double duration = 0;   // seconds
    double amount = 0;
    double delay = 0;      // seconds (a strike's)
    double channel = 0;    // seconds the user must stand still (sampling)
    // A Channel's name on its progress bar ("Scouting"; empty: its Name).
    // An ability with a Channel that isn't aimed at a creature (Track, a
    // Seeker Probe) is a task done standing still: the channel first, held
    // still as a harvest is, and its effect when the bar fills (admin
    // request 259).
    std::string channel_name;
    DamageType damage_type = DamageType::explosive;
    std::vector<StatModifier> modifiers;  // a buff's or a snare's
    bool match_only = false;
    bool world_only = false;
    int64_t xp = 40;  // its profession's experience each time it does something
    bool flair = false;  // a buff that's only for show (clients draw a holo-aura)
    bool unmark = false; // a buff that also clears the marks on its user (Smuggler's Getaway)
    // The Force's (docs/JEDI.md, J5): what it takes from the user's Force
    // pool (Force: refused without it), and a held power's a second while
    // held (ForceRate, with Hold: it lasts while its key is down).
    double force = 0;
    double force_rate = 0;
    bool hold = false;
    double amount_far = 0;  // (AmountFar: Lightning's at its cone's end; 0: `amount`)
    // A cone's (Arc, degrees across, out to `range`), and the most it
    // touches (Targets, nearest first; 0: any number).
    double arc = 0;
    int targets = 0;
    // Whom it touches thrown (Knockback, m/s) and knocked down (Stagger, s).
    double knockback = 0;
    double stagger = 0;
    // A thrown saber's (Speed, m/s; ReturnTime, s).
    double speed = 0;
    double return_time = 0;
};

// The ability catalog and companion templates (specialists.ini).
struct CompanionTemplate;
struct DroidModule;
struct SliceDef;

// A Tailor's Doctor's and Force garb (docs/TAILORING.md): what an ability
// heals or deals, times its user's (a Doctor's heals: heal_given; a Force
// power's Heal, Choke and Lightning: force_power; anything else 1), and its
// cooldown (ability_cooldown, and a Doctor's doctor_cooldown).
double ability_potency(const AbilityDef& a, const CharacterStats& stats);
double ability_cooldown_for(const AbilityDef& a, const CharacterStats& stats);

enum class CompanionKind : uint8_t { creature, droid };
enum class CompanionRole : uint8_t { combat, recon, support };

std::optional<AbilityEffect> ability_effect_from_name(std::string_view name);
std::string_view ability_effect_name(AbilityEffect effect);
std::optional<AbilityTarget> ability_target_from_name(std::string_view name);
std::string_view ability_target_name(AbilityTarget target);
std::optional<DeployKind> deploy_kind_from_name(std::string_view name);
std::string_view deploy_kind_name(DeployKind kind);
std::string_view companion_kind_name(CompanionKind kind);
std::string_view companion_role_name(CompanionRole role);

// A creature that can be hatched, or a droid chassis that can be
// assembled (its schematic's, `Droid = <id>`): what it is when fielded,
// before its traits and modules.
struct CompanionTemplate {
    std::string id;
    std::string name;
    CompanionKind kind = CompanionKind::creature;
    CompanionRole role = CompanionRole::combat;
    std::string look;  // a Galaxies object template, as wildlife and hubs name them
    int tier = 1;
    int level = 1;      // the Creature Handler / Droid Operations level to field it
    int build_level = 1;  // a droid: the Droid Engineer level to assemble it
    double health = 200;
    double damage = 15;  // a hit's
    DamageType damage_type = DamageType::melee;
    double attack_range = 2.5;
    double attack_cooldown = 1.5;
    double speed = 6;  // m/s, running
    double radius = 0.5;
    double height = 1.0;
    double mitigation = 0;
    bool mountable = false;
    std::string mount_item;  // the item (ItemKind::vehicle) it becomes as a mount

    // Humanoid-sized or smaller: it may go into a match (docs/PROFESSIONS.md).
    bool tactical() const { return height <= 2.0 && radius <= 0.9; }
};

// A droid's primary function (docs/COMPANIONS.md, 4): its one fixed bay,
// chosen at assembly, what it is. It's crafted as the catalog item of its id
// (ModuleFor = droid, schematics.ini's sch_<id>). (Core and utility modules
// became companion augments.)
struct DroidModule {
    std::string id;
    std::string name;
    std::string description;
    std::string bay = "primary";  // (always, since docs/COMPANIONS.md, 4)
    int level = 25;            // the Droid Engineer level to fit it
    double health = 1;         // multiplies the chassis'
    double damage = 1;
    double speed = 1;
    double mitigation = 0;     // added
    std::optional<DamageType> damage_type;   // a primary function's own (stun/EMP: electro)
    std::optional<CompanionRole> role;       // e.g. a bacta sprayer makes it a support droid
};

// A companion augment (docs/COMPANIONS.md, 4): fitted into a creature's or
// droid's socket from the datapad, a sidegrade. It's the catalog item of its
// id (ModuleFor = companion), crafted at a workbench.
struct CompanionAugment {
    std::string id;
    std::string name;
    std::string description;
    CompanionKind fits = CompanionKind::creature;
    std::string profession;  // who crafts it
    int level = 1;           // at what level
    // Multipliers: health, a hit's damage, attacks as often, speed, healing;
    // the extra ion damage a droid takes.
    double health = 1, damage = 1, rate = 1, speed = 1, healing = 1, ion_taken = 1;
    double mitigation = 0;  // added (0.06: 6 points)
    double mend = 0;        // its health's share a second, 5 s clear of a fight
    double spot = 0;        // spots enemies within so many metres
    std::optional<DamageType> damage_type;
    double worth = 0;  // its utility's worth in the sidegrade budget (companion_augment_score)
};

// A companion perk's behavior (docs/COMPANIONS.md, 3): the companion uses it
// itself (no button); each can be switched off in the datapad.
enum class CompanionBehavior : uint8_t {
    none,
    signature,     // its wild kind's specials (a creature), its primary function's burst (a droid)
    taunt,         // NPCs hitting its owner turn on it
    sniff,         // cloaked enemies near it show to its owner
    pounce,        // an opening leap and stagger on a new target
    bodyguard,     // takes a share of what's meant for its owner
    fetch,         // brings in its owner's own loot
    flank,         // circles to its target's side or back, hitting harder there
    intercept,     // charges whoever hits its owner
    hunters_mark,  // its target takes more from its owner
    rend,          // its hits bleed
    rally,         // its owner takes less near it
    distract,      // whoever it hits deals its owner less
    bloodlust,     // attacks faster after a kill
    evasion,       // may step out of a special's tell
    throat,        // hits harder on the nearly dead
    last_stand,    // once a fielding, half damage when low
    second_wind,   // once a fielding, heals its owner when low
};
std::optional<CompanionBehavior> companion_behavior_from_name(std::string_view name);
std::string_view companion_behavior_name(CompanionBehavior behavior);
constexpr uint32_t companion_behavior_bit(CompanionBehavior behavior) {
    return behavior == CompanionBehavior::none ? 0u : 1u << (int(behavior) - 1);
}

// A companion perk (docs/COMPANIONS.md, 3): one of three at each Mk from I
// to X, the companion knowing one. Stats multiply (mitigation, reach and
// notice add); a support companion reads damage and attack rate as healing.
struct CompanionPerk {
    std::string id;
    std::string name;
    std::string description;
    std::string support;  // what a support companion reads it as (empty: the same)
    int mark = 1;         // 1..10
    int column = 0;       // 0 A (Assault), 1 B (Guardian), 2 C (Cunning)
    double health = 1, damage = 1, rate = 1, speed = 1;
    double mitigation = 0;
    double reach = 0;   // m more on recon and support reach
    double notice = 0;  // m further it picks up enemies
    double sprint = 1;  // its sprint's energy drain times this
    CompanionBehavior behavior = CompanionBehavior::none;
};

// A creature's Signature (docs/COMPANIONS.md, 3): its wild kind's specials
// and spit, as the hubs' spawn entries give that look.
struct CompanionSignature {
    std::vector<SpecialUse> uses;
    std::optional<size_t> spit;  // into the NPC specials' spits
};

// A permanent sidegrade a Smuggler slices into a weapon or a piece of armor:
// something better, something worse.
struct SliceDef {
    std::string id;
    std::string name;
    std::string description;
    std::string applies = "weapon";  // weapon or armor
    int level = 1;                   // the Smuggler level
    // A weapon's (ItemDef's) multipliers: damage, rate, heat, spread, range, reload.
    double damage = 1, rate = 1, heat = 1, spread = 1, range = 1, reload = 1;
    std::vector<StatModifier> modifiers;  // armor's
};

// An Inspiration on an Entertainer's menu (docs/PROFESSIONS.md): the long
// buff an audience builds by watching. `kind` is combat (small stats, perk
// sized) or progression (xp_gain, faction_gain); `level` is the performer's
// Entertainer level it needs; `modifiers` are at full strength.
struct InspirationDef {
    std::string id;
    std::string name;
    std::string description;
    std::string kind = "combat";
    int level = 1;
    std::vector<StatModifier> modifiers;
};

class SpecialistBook {
public:
    // Throws std::runtime_error if the file can't be read or makes no sense.
    void load(const std::filesystem::path& path);
    void parse(const Ini& ini, const std::string& where);

    const std::vector<AbilityDef>& abilities() const { return abilities_; }
    const std::vector<CompanionTemplate>& companions() const { return companions_; }
    const std::vector<DroidModule>& modules() const { return modules_; }
    const std::vector<CompanionAugment>& augments() const { return augments_; }
    const std::vector<SliceDef>& slices() const { return slices_; }
    const std::vector<InspirationDef>& inspirations() const { return inspirations_; }
    const std::vector<CompanionPerk>& companion_perks() const { return perks_; }
    // At Mk `mark` (1..10), column `column` (0..2).
    const CompanionPerk* companion_perk(int mark, int column) const;
    // The hubs' NPC specials (game/hubs/npc_specials.ini) and what each
    // creature look's Signature is (its spawn entries' Specials and Spit):
    // load reads them from the hubs folder beside the professions one.
    void load_signatures(const std::filesystem::path& hubs);
    const NpcSpecialBook& npc_specials() const { return npc_specials_; }
    const CompanionSignature* signature(std::string_view look) const;
    const AbilityDef* ability(std::string_view id) const;
    const CompanionTemplate* companion(std::string_view id) const;
    // The creature companion a wild creature (by its look) becomes.
    const CompanionTemplate* companion_for_look(std::string_view look) const;
    const DroidModule* module(std::string_view id) const;
    const CompanionAugment* augment(std::string_view id) const;
    const SliceDef* slice(std::string_view id) const;
    const InspirationDef* inspiration(std::string_view id) const;

private:
    std::vector<AbilityDef> abilities_;
    std::vector<CompanionTemplate> companions_;
    std::vector<DroidModule> modules_;
    std::vector<CompanionAugment> augments_;
    std::vector<SliceDef> slices_;
    std::vector<InspirationDef> inspirations_;
    std::vector<CompanionPerk> perks_;
    NpcSpecialBook npc_specials_;
    std::vector<std::pair<std::string, CompanionSignature>> signatures_;  // by look
};

// A profession's level, and the highest perk tier known (1: licensed; 0: not).
struct ProfessionStanding {
    int level = 0;
    int trained = 0;
};
ProfessionStanding profession_standing(const ProfessionBook& professions, std::span<const ProfessionProgress> progress,
                                       std::string_view id);

// The abilities a character brings to every loadout: those its known perks
// teach. `in_match` leaves out
// world-only abilities, else match-only ones.
std::vector<std::string> unlocked_abilities(const SpecialistBook& book, const ProfessionBook& professions,
                                            std::span<const ProfessionProgress> progress, bool in_match);

// ---------------------------------------------------------------------------
// Timed effects

namespace effect_flag {
inline constexpr uint16_t debuff = 1 << 0;        // cleansed by a cleanse
inline constexpr uint16_t cloaked = 1 << 1;       // hidden from enemies
// (1 << 2 was `tranquilized`, a creature easier to tame: gone with taming.)
inline constexpr uint16_t inspired = 1 << 3;      // an entertainer's audience
inline constexpr uint16_t vehicle_guard = 1 << 4; // the vehicle driven takes less damage
inline constexpr uint16_t overcharged = 1 << 5;   // a companion's hits are stronger
inline constexpr uint16_t marked = 1 << 6;        // shown to the other side
inline constexpr uint16_t holo_flair = 1 << 7;    // a holographic aura, for show
inline constexpr uint16_t blinded = 1 << 8;       // a flashbang's: the screen white, no HUD; a bot can't see
inline constexpr uint16_t vehicle_flare = 1 << 9; // explosives do nothing to the vehicle driven
// Shown on the HUD only: what it says is done elsewhere (a camp's heal,
// given by the camp itself), so its heal_per_second isn't given again.
inline constexpr uint16_t shown_only = 1 << 10;
}  // namespace effect_flag

// A buff or debuff on a character. The same id refreshes rather than stacks.
struct TimedEffect {
    std::string id;
    std::string name;
    uint32_t source = 0;  // the entity that put it there
    double remaining = 0;  // seconds
    double duration = 0;
    std::vector<StatModifier> modifiers;
    double heal_per_second = 0;
    double damage_per_second = 0;
    DamageType damage_type = DamageType::bio;
    uint16_t flags = 0;
    // A boss's burn that spreads (docs/DUNGEONS.md, E3: Green Fire): to
    // players this near who haven't it, about once a second (the server's).
    double spread = 0;
    // The tactical weapon's archetype that left it, so what its harm kills is
    // that weapon's profession's (the server's; "": none).
    std::string credit_archetype;
    // The ability's profession that left it, likewise.
    std::string credit_profession{};

    friend bool operator==(const TimedEffect&, const TimedEffect&) = default;
};

// A meal eaten (items.h is_meal): its "Well Fed" effect, one meal's at a
// time. Its time: BuffMinutes x its grade's (food_grade_duration) x a Slow
// Simmer cook's ("simmer" json field); an Exceptional one by a Signature Dish
// cook ("signature") its modifiers that much stronger.
inline constexpr std::string_view meal_effect_id = "meal";
TimedEffect meal_effect(const ItemDef& def, const ItemInstance& inst);

// Adds an effect, or refreshes the one with its id (the longer time left,
// the new modifiers). Returns whether its modifiers are new (stats change).
bool add_effect(std::vector<TimedEffect>& effects, TimedEffect effect);
// Counts time down; drops those run out. Returns whether any with modifiers ended.
bool tick_effects(std::vector<TimedEffect>& effects, double dt);
// Ends those with any of `flags`; returns whether any had modifiers.
bool remove_effects(std::vector<TimedEffect>& effects, uint16_t flags);
bool has_effect_flag(std::span<const TimedEffect> effects, uint16_t flag);
// The effects' modifiers as one more piece of gear (slot "effects"), if any.
std::optional<Gear> effects_gear(std::span<const TimedEffect> effects);

// ---------------------------------------------------------------------------
// Companions

// A companion's lean (docs/COMPANIONS.md, 2): a sidegrade it's born with.
enum class CompanionLean : uint8_t { balanced, sturdy, fierce, swift };
inline constexpr int companion_lean_count = 4;
std::string_view companion_lean_name(CompanionLean lean);  // "Balanced" ...
struct CompanionLeanMults {
    double health = 1, damage = 1, speed = 1;
};
CompanionLeanMults companion_lean_mults(CompanionLean lean);

// A companion's Mk (docs/COMPANIONS.md, 1): 0 to X, earned by fighting with
// it out; each one scales it by mark_scale and opens a companion perk choice.
inline constexpr int companion_max_mark = 10;
// The companion perk picks: one of three (1, 2, 3; 0: none) at Mk I to X.
inline constexpr int companion_perk_tiers = 10;
// Companion augment sockets, as gear's (docs/AUGMENTS.md): at most 3.
inline constexpr int companion_max_sockets = 3;
// A datapad holds at most this many companions (docs/COMPANIONS.md, 7).
inline constexpr size_t max_companions = 20;

// One of a character's companions, as their datapad keeps it.
struct CompanionRecord {
    uint64_t id = 0;
    std::string template_id;
    std::string name;
    std::string origin = "tamed";  // hatched, assembled or familiar ("tamed": saved before taming went)
    // Baked-in bonuses (multipliers, 1: none): a spliced egg's (Hybrid
    // Vigor's, splicing's), and what a companion saved before grades had over
    // its quality's (docs/COMPANIONS.md, 10).
    double health = 1, damage = 1, speed = 1;
    uint16_t colors = 0;           // a seed clients vary its look's colors by (0: its own)
    std::vector<std::string> modules;  // a droid's
    bool mount = false;                // trained as a mount (its mount item granted)
    bool tactical = false;             // a Bio-Engineer's Tactical Strain: bred small, tactical-sized
    bool extra_bay = false;            // a Droid Engineer's Extra Bay: one more module bay
    bool hardened = false;             // a Droid Engineer's Hardened Circuits: half the extra ion damage
    // docs/COMPANIONS.md:
    int mark = 0;           // Mk 0..10; -1: saved before Mks (the server sets it from its owner's level)
    double mark_xp = 0;     // kill units toward the next Mk
    ItemGrade grade = ItemGrade::standard;
    CompanionLean lean = CompanionLean::balanced;
    int sockets = 0;                    // 0..3
    std::vector<std::string> augments;  // fitted, in socket order ("": empty)
    std::array<uint8_t, companion_perk_tiers> perks{};  // per Mk I..X: 0 none, 1..3 the pick
    uint16_t behaviors_off = 0;         // companion perk behaviors switched off (a bit per Mk tier)

    friend bool operator==(const CompanionRecord&, const CompanionRecord&) = default;
};

// A companion saved before grades: its grade from its quality (under 0.4
// Flawed, under 0.7 Standard, under 0.9 Fine, else Exceptional).
ItemGrade companion_grade_from_quality(double quality);
// The Mk a companion saved before Mks takes: its owner's handling profession
// level (Creature Handler, Droid Operations) / 10, rounded down.
int companion_mark_for_level(int handling_level);
// The handling profession level a Mk needs (10 per Mk, as gear's mark_level).
int companion_mark_level(int mark);
// Augments fitted (not empty sockets).
int companion_filled_sockets(const CompanionRecord& record);

// Earning Mks (docs/COMPANIONS.md, 1), in kill units: a kill of an enemy at
// its owner's combat level or above is 1.
// What Mk N to N + 1 takes: 30 x (N + 1); 0 at Mk X.
int companion_mark_cost(int mark);
inline constexpr double companion_boss_units = 3;           // a boss (Boss = yes) out in the world
inline constexpr double companion_dungeon_boss_units = 25;  // a dungeon's boss
inline constexpr double companion_battle_units_max = 20;    // a queued battle: 1 a minute, at most this
// A kill's units: `weight` (1, or a boss's) by the level-gap rule against its
// owner's combat level (docs/XP_BALANCE.md, 4.2): in full down to 5 levels
// below, 10% less a level past that, never under 10%; the owner's level
// counted at most 90.
double companion_kill_units(int owner_level, int enemy_level, double weight = 1);
// Adds progress toward its next Mk, and the Mks it reaches. A companion can't
// be trained beyond its owner: nothing goes toward a Mk whose level
// (companion_mark_level) `handling_level` hasn't reached, and what's left on
// reaching the owner's last Mk is dropped. Returns the Mks gained.
int add_companion_progress(CompanionRecord& record, double units, int handling_level);

// What a companion fights with, fielded: its template, Mk, grade, lean,
// sockets and modules.
struct CompanionStats {
    double max_health = 200;
    double damage = 15;
    DamageType damage_type = DamageType::melee;
    double attack_range = 2.5;
    double attack_cooldown = 1.5;
    double speed = 6;
    double mitigation = 0;
    CompanionRole role = CompanionRole::combat;
    // docs/COMPANIONS.md, 4: a support companion's heal a pulse; how far it
    // spots enemies (0: it doesn't; a recon one 25 m); its mend a second (a
    // share of its health, clear of a fight); the extra ion damage it takes,
    // times this.
    double healing = 25;
    double spot = 0;
    double mend = 0;
    double ion_taken = 1;
    // docs/COMPANIONS.md, 3: its companion perks' reach (m more on recon and
    // support reach), notice (m further it picks up enemies), sprint drain,
    // and behaviors (companion_behavior_bit; those switched off left out).
    double reach = 0;
    double notice = 0;
    double sprint_drain = 1;
    uint32_t behaviors = 0;
    bool has(CompanionBehavior b) const { return (behaviors & companion_behavior_bit(b)) != 0; }
};
CompanionStats companion_stats(const SpecialistBook& book, const CompanionTemplate& tpl, const CompanionRecord& record);

// Companion perks (docs/COMPANIONS.md, 3). Why `record` can't take pick
// `choice` (1..3; 0: none) at Mk `mark` (1..10): only from Mks it has
// reached (empty: it can). Changing a pick is free.
std::string companion_perk_pick_problem(const CompanionRecord& record, int mark, int choice);
// The behavior its pick at Mk `mark` gives (none: no pick, or a stat perk).
CompanionBehavior companion_pick_behavior(const SpecialistBook& book, const CompanionRecord& record, int mark);

// Whether a droid's modules fit its chassis and the engineer's level: at
// most one, a primary function, known. Returns why not (empty: they fit).
std::string check_droid_modules(const SpecialistBook& book, const CompanionTemplate& chassis,
                                std::span<const std::string> modules, int engineer_level);

// Companion augments (docs/COMPANIONS.md, 4).
// Why `augment` can't go into socket `socket` (0..) of `record`, a `tpl`
// (empty: it can). Fitting over a filled socket destroys what's there.
std::string companion_augment_fit_problem(const CompanionAugment& augment, const CompanionTemplate& tpl,
                                          const CompanionRecord& record, int socket);
// Fits it (companion_augment_fit_problem first), returning the id of the
// augment it destroyed ("": the socket was empty).
std::string fit_companion_augment(CompanionRecord& record, std::string_view augment_id, int socket);
// Its sidegrade score: ln health + ln (damage x rate x healing) + 0.5 x ln
// speed + ln (1 / (1 - mitigation)) + its utility's worth. Every augment
// is within companion_augment_budget of 0 (specialist_test).
double companion_augment_score(const CompanionAugment& augment);
inline constexpr double companion_augment_budget = 0.06;

// The species budget (docs/COMPANIONS.md, 5): a companion's kind is a
// sidegrade at its Mk, as a weapon's is. A template's score, at Mk 0,
// Standard, Balanced, with no augments or perks: effective health (health /
// (1 - mitigation)) x damage a second (damage / attack cooldown); a support
// droid's, its effective health alone (its healing is every medic's). Each
// kind keeps its own ratio of the two, its speed, reach and size. Sized
// on its owner's damage (the owner, 2026-12-23): an at-level companion
// deals 20 to 30% of what its owner deals (companion_owner_damage below).
// Measured with swbfo_balance hunt (a soldier's damage a fighting second
// at each level, against a companion's while it fights, the combat level
// bonus on both): its health as first set (12,500 here), its damage twice
// that: 22 to 30% from level 10 to 80, 18% at 90 and 15% at 100, where
// weapons' profession perks add to the owner's. Every template is
// within companion_budget_slack of its budget, and every droid primary
// function's health x damage within it of 1 (specialist_test).
inline constexpr double companion_combat_budget = 25000;
inline constexpr double companion_recon_share = 0.5;     // spotting for its side carries the rest
inline constexpr double companion_support_health = 506;  // a combat companion's of median shape, at the budget
inline constexpr double companion_big_bonus = 1.1;       // not tactical-sized: open world only, a bigger target
inline constexpr double companion_budget_slack = 0.03;   // specialists.ini's rounding
// The owner's own damage while a companion is out (docs/COMPANIONS.md, 5):
// what an at-level companion adds (20 to 30% of its owner's damage) costs
// this much of theirs, so a player who wants single enemies down fastest
// fights without one. (The owner's, 2026-12-23.)
inline constexpr double companion_owner_damage = 0.9;
double companion_template_score(const CompanionTemplate& tpl);
double companion_template_budget(const CompanionTemplate& tpl);
// A droid saved before augments: its core and utility modules (Armor
// Plating, Servo Motors, Scanner / Jammer, Reinforced Chassis) move into
// filled sockets, at most 3 (parse_companion does it).
void migrate_droid_modules(CompanionRecord& record);

// Where a companion's grade and sockets come from (docs/COMPANIONS.md, 2 and
// 4), rolled when it's engineered or assembled. (An assembled droid's
// are gear's: CraftingBook::preview_craft, its focus and perks.)
// Grade odds: Flawed, Standard, Fine, Exceptional, summing to 1.
using CompanionGradeOdds = std::array<double, 4>;
// An egg's sample quality s: the first sample's, or 0.6 / 0.4 of two.
struct DnaSample;
double egg_sample_quality(const DnaSample& a, const DnaSample* b);
// An egg's grade odds: Exceptional first, (0.4% + 1.2% x s) x sqrt(m), m =
// 1 + 9 x s², times `exceptional_mult` (Master Geneticist's 2); Flawed,
// Standard and Fine sharing the rest on gear's bell, centered at 0.3 + 1.5 x
// s + 0.3 x (Bio-Engineer level / 100), at most gear_center_cap.
CompanionGradeOdds egg_grade_odds(double sample_quality, int bio_level, double exceptional_mult = 1);
// An egg's sockets: gear's socket_odds with the same m.
std::array<double, 4> egg_socket_odds(double sample_quality);
// A grade for a 0..1 roll (the best on the lowest rolls).
ItemGrade roll_companion_grade(const CompanionGradeOdds& odds, double unit_roll);
// A lean for a 0..1 roll, each a quarter.
CompanionLean roll_companion_lean(double unit_roll);
// A spliced egg's lean, toward the second creature: Sturdy if it's tougher
// than the first, else Fierce if it hits harder, else Swift if it's faster;
// none of those, rolled.
CompanionLean spliced_lean(const CompanionTemplate& first, const CompanionTemplate& second, double unit_roll);
// A companion's rolls at birth: grade, sockets and lean (0..1 each).
struct CompanionRolls {
    double grade = 0.5, sockets = 0.999, lean = 0;
};
// ", 2 sockets", ", 1 socket" or "" (none), for notices.
std::string companion_sockets_note(int sockets);

// A DNA sample a Bio-Engineer took from a creature.
struct DnaSample {
    uint64_t id = 0;
    std::string template_id;
    double quality = 0.5;  // 0..1

    friend bool operator==(const DnaSample&, const DnaSample&) = default;
};
// A sample's quality: luck in a band that rises with the engineer's level.
double dna_quality(int bio_level, double luck);

// What an engineered egg hatches into: the first sample's creature, its grade
// and sockets rolled from its samples' quality and the engineer's level
// (egg_grade_odds, egg_socket_odds), its lean rolled (a spliced egg's the
// server sets: spliced_lean), a second of another creature bringing its
// toughness.
// (A Bio-Engineer's perks: `exceptional_mult` on its Exceptional odds, Master
// Geneticist; `hybrid_bonus` more health and damage when spliced, Hybrid Vigor.)
CompanionRecord engineer_egg(const DnaSample& a, const DnaSample* b, int bio_level, uint16_t colors,
                             const CompanionRolls& rolls = {}, double exceptional_mult = 1.0,
                             double hybrid_bonus = 0.0);

// Records on a line each, as datapads, eggs and droid items keep them.
std::string format_companion(const CompanionRecord& record);
std::optional<CompanionRecord> parse_companion(std::string_view line);
std::string format_samples(std::span<const DnaSample> samples);
std::vector<DnaSample> parse_samples(std::string_view text);

// Companions as items (docs/COMPANIONS.md, 7). A Creature Carrier holds a
// creature packed from a datapad (hatched, or a familiar), its whole record
// (Mk and progress, grade, lean, sockets, augments, perk picks, switches,
// name) in its color_json's "companion", as an egg or a droid item holds
// one; packing uses an Empty Creature Carrier (gear vendors sell it), and
// unpacking uses the carrier up. A droid packs back into its droid item.
// "packed" = "1" marks a record that has been in a datapad: unpacking it
// pays no experience and adds no Breeder bonus (no pack-and-unpack loop).
inline constexpr std::string_view creature_carrier_item = "creature_carrier";
inline constexpr std::string_view empty_creature_carrier_item = "creature_carrier_empty";
inline constexpr std::string_view creature_egg_item = "bio_creature_egg";
inline constexpr std::string_view companion_droid_item = "companion_droid";
// A dungeon boss's familiar (an item whose def names a Companion): Mk 0 at
// its def's Grade (Legendary or Exceptional), its sockets by grade (empty),
// its lean rolled when it's unpacked (Balanced until then), its name its
// kind's. Legendary companions scale as Legendary gear does (grade_stat_mult).
int familiar_sockets(ItemGrade grade);  // Legendary 3, Exceptional 2, else 1
CompanionRecord familiar_companion(const ItemDef& def, double lean_roll = 0);
// The companion an item holds: an egg's, a droid's or a Creature Carrier's
// (its color_json's "companion"), or a familiar's; none for anything else.
std::optional<CompanionRecord> carried_companion(const ItemDef& def, const ItemInstance& inst);
// Whether an item is one a datapad takes in (egg, droid, carrier, familiar).
bool is_companion_item(const ItemDef& def);

// The companion a fielded one is: a character's own, with the commands it's given.
enum class CompanionMode : uint8_t { follow, attack, guard };

// In a match: SpawnRequest::post for a squad spawn beacon.
inline constexpr uint8_t beacon_spawn_post = 255;

// One active companion's per-player cooldown after it's destroyed (seconds).
inline constexpr double companion_death_cooldown = 60;
inline constexpr double companion_match_death_cooldown = 30;
// Fielded companions this far from their owner are recalled to them (m).
inline constexpr double companion_leash = 60;
// Creature Handler perks in place of taming's (admin request 241, pending the
// owner's OK): Imprinting's Mk experience, Hardy Stock's damage taken, and
// Beast Master's chances, hatching, of a grade more and of a socket more.
inline constexpr double imprinting_mk_mult = 1.5;
inline constexpr double hardy_stock_taken = 0.9;
inline constexpr double beast_master_grade_chance = 0.25;
inline constexpr double beast_master_socket_chance = 0.2;

// ---------------------------------------------------------------------------
// Terminal jobs (mission terminals: bounty, scout, entertainer, artisan,
// and the war's sides': imperial, rebel, republic, separatist): missions made for the one who asked, taken into their
// quest journal like a general terminal's (QuestBook::missions) and counted
// with them. The server keeps each one's state here and plays its rules;
// `quest` is how the offer, the quest log and the tracker show it.

enum class JobKind : uint8_t {
    npc_mark,    // kill a named outlaw (Bounty Hunter)
    pvp_mark,    // defeat a player who opted in to being hunted (Bounty Hunter)
    contraband,  // carry a package to a drop point in time (Smuggler)
    track,       // find a creature and get close (Ranger)
    gig,         // perform at a venue for a while (Entertainer)
    craft_order, // bring crafted items back to the terminal (a crafting profession: Doctor so far)
    survey,      // extract a resource kind (`item`) at `needed` concentration or richer, `radius` m or more from the terminal
    // A faction terminal's (`item`: its kind, "imperial", "rebel", "republic" or "separatist", whose it is):
    faction_destroy,   // a squad of the other side's troopers at the waypoint, every one down
    faction_recon,     // hold the waypoint (within `radius`) for `needed` seconds
    faction_dispatch,  // carry orders to the same side's terminal in another town
    harvest,     // harvest `needed` units of a resource (`item`) from here on, and bring them to the terminal (Foraging)
    salvage_site, // a wreck at the waypoint, its guards down, salvaged there (Salvaging)
    supply_run,  // carry `needed` of a crafted item (`item`) to another town's terminal on the planet (the crafters)
};

struct Job {
    uint64_t id = 0;
    JobKind kind = JobKind::npc_mark;
    // As a quest: its title ("Crafting Order: Muscle Shirt"), summary, steps
    // (what each asks, where, how many), credits and experience.
    QuestDef quest;
    std::string target_name;    // the mark's, the creature's, the venue's
    uint32_t target_entity = 0; // an NPC or a player (0: a place)
    Vec3 waypoint;              // where (a mark's last known position, the drop point)
    double radius = 10;         // a place's: how near counts
    int step = 0;               // its quest step (a wreck's guards, then its salvage; a harvest, then its hand-in)
    double progress = 0;        // seconds performed or held, items held, units harvested, a survey's best
    double needed = 0;          // ... and needed (a survey's: the concentration)
    std::string profession;     // whose experience it pays (empty: a faction's orders, the loadout's)
    std::string item;           // a crafting order's item (its id), a survey's resource kind, a harvest's
                                // resource; a faction job's side
    std::string town;           // the town whose terminal offered it: its reputation's
    // A mark's, a wreck's or a squad's: its tier and how many guards it has,
    // for when it's spawned on accepting.
    int tier = 0;
    int guards = 0;
    int listeners = 0;      // a gig's: the most listeners building Inspiration at once (its pay)
    bool ambushed = false;  // a contraband run's: its ambush has sprung
    // A crafting order's: what counts, at least this Mk and grade (an
    // ItemGrade); its title says so.
    int min_mark = 0;
    int min_grade = 0;
    // The planet whose terminal offered it (normalize_planet; empty: a
    // server on none). Its places are that planet's: elsewhere (another
    // planet, an instance) it waits, shown but not played.
    std::string planet;
    // Of a squad's or a wreck's guards: how many were already down when it
    // was restored (bug report 199), so only the rest are spawned again and
    // its count carries on.
    int fallen_before = 0;
    // A crafting order's or supply run's, while it's being made: the crafting
    // station its waypoint was last sent for (the nearest that makes it; -1
    // none yet), so the log's sent again when another is nearer. Not saved.
    int station = -1;
};
// Jobs saved with their character (bug report 199: they were kept only in
// memory, and lost when the player left for a battle, relogged, or the
// server restarted), in the character extra `job_extra`. Line by line, a
// key, a tab and its value (escaped); "job" starts one, "s" one of its quest
// steps. Not saved: its id, its quest id and its target's entity, which the
// server gives anew when it restores them. One that doesn't read is left out.
inline constexpr std::string_view job_extra = "jobs";
std::string format_jobs(std::span<const Job> jobs);
std::vector<Job> parse_jobs(std::string_view text);
// A job's quest id ("mission:job:7": a mission, so the journal counts it
// toward max_active_missions), and the job a quest id names (0: none).
std::string job_quest_id(uint64_t id);
uint64_t job_of_quest(std::string_view quest_id);

// A mark's or a run's pay for its tier and how far it is (a crafting
// order's: each item's, its tier its schematic's level / 25 + 1).
// The crafting professions artisan terminals take orders and supply runs
// for (every one, one day).
inline constexpr std::array<std::string_view, 6> artisan_order_professions{"doctor", "weaponsmith", "armorsmith",
                                                                           "tailor", "chef", "architect"};
// An Architect's structure kit used (items.h is_structure_kit): its kind, and
// its reach, time, heal and cover from its catalog entry, times its grade's
// (heal and time: food_grade_duration). (The old Wide Perimeter, Long
// Encampment and Fortified Camp perks are its catalog numbers since H6: a
// field camp's cover is a barricade's, fortified_camp_cover.)
inline constexpr double fortified_camp_cover = 0.15;
// The effect a barricade (or Fortified camp) keeps on your side within it,
// refreshed while there.
inline constexpr std::string_view structure_cover_effect = "structure_cover";
// A supply run's destination is this far at least (another town's terminal).
inline constexpr double supply_run_distance = 300;
// How far from its terminal a survey mission's extraction must be.
inline constexpr double survey_mission_distance = 300;
// Faction missions: the other terminal a dispatch goes to is this far at
// least; standing with the side, this much a tier.
inline constexpr double faction_dispatch_distance = 300;
// A faction mission terminal ([mission_terminal] Type): each of the war's four
// sides has its own (admin request 267: the Republic's and the Separatists'
// beside the Empire's and the Rebellion's), with the same missions and pay,
// and what they call things.
struct FactionTerminalSide {
    std::string_view kind;       // its Type, and a faction job's `item` ("imperial")
    std::string_view side;       // the standing it pays (normalize_faction's: "empire")
    std::string_view name;       // "Empire": "the Empire won't deal with you", "standing with the Empire"
    std::string_view adjective;  // "Imperial": its orders' titles ("Imperial Orders: Recon"), the standing they pay
    std::string_view enemy;      // the kind of the side it fights ("rebel"): a destroy mission's squad's (faction_troops.ini)
    std::string_view target;     // that squad, as its mission says it ("a Rebel cell")
    std::string_view destroy;    // its title's ("Destroy a Rebel Cell")
    std::string_view trooper;    // that squad's men's name where the hub has no troopers of theirs (a test's server)
};
inline constexpr std::array<FactionTerminalSide, 4> faction_terminal_sides{{
    {"imperial", "empire", "Empire", "Imperial", "rebel", "a Rebel cell", "Destroy a Rebel Cell", "Rebel Trooper"},
    {"rebel", "rebellion", "Rebellion", "Rebel", "imperial", "an Imperial patrol", "Destroy an Imperial Patrol",
     "Stormtrooper"},
    {"republic", "republic", "Republic", "Republic", "separatist", "a Separatist droid squad", "Destroy a Droid Squad",
     "Battle Droid"},
    {"separatist", "separatists", "Separatists", "Separatist", "republic", "a Republic clone squad",
     "Destroy a Clone Squad", "Clone Trooper"},
}};
// A terminal kind's (or a faction job's `item`'s) side; nullptr if it isn't a faction terminal's.
const FactionTerminalSide* faction_terminal_side(std::string_view kind);
// (A profession terminal's offers stay the same for a while for whoever
// asks: ServerConfig::job_offer_window.)
// No stacking the same work (4.4): one dispatch or supply run to a terminal,
// one recon of a site; within this, the same place.
inline constexpr double job_same_place = 10;  // m
inline constexpr int64_t faction_mission_points = 40;
// A Forager's Big Game: a body this tough (its health) gives twice as much.
inline constexpr double big_game_health = 1000;
// A wreck mission's salvaging: this long standing at it (a Wreck Diver's half),
// within this of the waypoint. Clients draw the first of these looks their
// planet's export has.
inline constexpr double wreck_salvage_time = 10;
inline constexpr double wreck_reach = 6;
inline constexpr std::string_view wreck_channel = "salvage_site";
// A body's remains taken where it fell: a droid's salvaged (Salvaging), a
// creature's harvested (Foraging), the one channel for both (bug report
// 157): this long, its channel's id the action's (net::FieldAction), so it's
// shown the while.
inline constexpr double corpse_channel_time = 4;
inline constexpr std::string_view droid_channel = "salvage_body";
inline constexpr std::string_view creature_channel = "harvest_body";
inline bool corpse_channel(std::string_view channel) { return channel == droid_channel || channel == creature_channel; }
// Salvaging and harvesting out in the world (a wreck, a droid's or a
// creature's remains; nodes, if they come, go here too): a progress bar, and
// held still the while, no moving, firing or using (held_still) until it's
// done or the Cancel Action key.
inline bool salvage_channel(std::string_view channel) { return channel == wreck_channel || corpse_channel(channel); }
// Every channel holds its user still the same way (admin request 259): an
// ability's (Track, a Seeker Probe, Sample DNA) as a salvage's. Moved off
// it all the same (a blow, a vehicle), it's broken off.
inline bool held_channel(std::string_view channel) { return !channel.empty(); }
// Whether an NPC drawn by this look (a Galaxies template path, or a
// Battlefront override) is a droid or a machine: its remains are
// Salvaging's. A humanoid's aren't anyone's (its gear is its salvage, once
// looted), a creature's are Foraging's.
bool mechanical_look(std::string_view look);
// The wreck, as its quest step's object: the first of these looks the
// planet's city export has (no one wreck stands on every planet), else a marker.
inline constexpr std::string_view wreck_looks =
    "object/static/structure/general/shared_lucky_despot_debris_sm_engine.iff;"
    "object/static/structure/general/shared_debris_deathstar_large_tube.iff;"
    "object/static/structure/tatooine/shared_debris_tatt_crate_metal_1.iff";
int64_t job_reward(JobKind kind, int tier, double distance);

// A bounty a player put up on an opted-in player (docs/PROFESSIONS.md,
// Bounty Hunter): held until a hunter collects it (on top of the base pay),
// or given back when it expires or its mark opts out. Saved with the world.
struct PostedBounty {
    uint64_t poster = 0;      // the poster's character
    std::string poster_name;
    std::string target;       // the mark's character name
    int64_t amount = 0;       // credits
    int64_t expires = 0;      // unix seconds

    friend bool operator==(const PostedBounty&, const PostedBounty&) = default;
};
inline constexpr int64_t pvp_bounty_base = 1000;  // what a player mark pays before what's posted
// A player mark pays its hunter the base and the full experience once a day
// for the same mark, and only once the mark has been open to hunters a while
// (ServerConfig::bounty_opt_in_seconds); otherwise only what players posted,
// and the experience's floor (docs/XP_BALANCE.md, Bounty Hunter: two friends
// could cycle opting in and killing).
inline constexpr int64_t pvp_mark_repeat = 86'400;  // s
// A made-up outlaw's name for a bounty mark, from two rolls in [0, 1).
std::string bounty_mark_name(double first_roll, double last_roll);
// A Ranger's quarry's name ("Old Scar"), from a roll in [0, 1); the creature's kind follows it.
std::string quarry_name(double roll);
// A quarry's bare name from its spawned one ("Nightstalker the Bull Ronto" ->
// "Nightstalker"), also from one grown by respawns ("Nightstalker the Bull
// Ronto the Canyon Krayt Dragon ...", bug report 325); a bare one as it is.
std::string quarry_base_name(std::string_view titled);
inline constexpr int64_t min_posted_bounty = 500;
std::string format_posted_bounties(std::span<const PostedBounty> bounties);
std::vector<PostedBounty> parse_posted_bounties(std::string_view text);

// ---------------------------------------------------------------------------
// The bazaar (Merchant)

struct BazaarListing {
    uint64_t id = 0;
    uint64_t seller = 0;        // the character
    std::string seller_name;
    std::string shop;           // the seller's shop name (a Merchant's)
    ItemInstance item;
    int64_t price = 0;
    int64_t listed_at = 0;      // seconds since the epoch
    // A vendor's stock (docs/HOUSING.md, Part 7, H9), found by the bazaar's
    // search but bought at the vendor: the vendor piece, where it is ("Lyra's
    // Vendor, Dune Sea Haven, Tatooine") and its place in the world (for a
    // waypoint: on another planet, other_planet). `id` is the stocked item's.
    // Never saved with the bazaar's own listings.
    uint64_t vendor = 0;
    std::string place;
    Vec3 position;
    bool other_planet = false;

    friend bool operator==(const BazaarListing&, const BazaarListing&) = default;
};

struct BazaarSale {
    std::string def_id;
    int64_t price = 0;
    int64_t at = 0;
};

// Listings a character may have up at once, by Merchant level (shop slots).
int bazaar_listing_limit(int merchant_level);
// The market's cut of a sale, by the seller's Merchant level.
double bazaar_fee_rate(int merchant_level);
// With a Merchant's perks: `cut` off the rate (Trader), and halved (Tycoon).
int64_t bazaar_fee(int64_t price, int merchant_level, double cut = 0.0, bool halved = false);
inline constexpr int64_t bazaar_max_price = 100'000'000;
inline constexpr size_t bazaar_history = 500;  // sales remembered for price trends
inline constexpr int64_t bazaar_listing_days = 14;

// Merchant experience from sales to other players (the bazaar and player
// vendors; docs/XP_BALANCE.md, Merchant), so two friends can't trade a fortune
// back and forth into a Merchant:
// - the price counts up to trade_value_cap x the item's reference value (its
//   catalog price, else 3 x what a vendor pays for it, else trade_value_floor;
//   x its Mk and grade, x its quantity);
// - the same buyer and seller pay for trade_pair_daily sales a day, and a sale
//   of something the buyer itself sold in the last day pays the 10% floor.
inline constexpr int64_t trade_value_cap = 2;
inline constexpr int64_t trade_value_floor = 100;  // credits, an item with no catalog value
inline constexpr int trade_pair_daily = 5;
inline constexpr int64_t trade_day = 86'400;  // s
inline int64_t trade_reference_value(const ItemDef& def, ItemGrade grade, int mark) {
    const int64_t base = def.cost_credits > 0 ? def.cost_credits
                         : def.sell_value > 0 ? 3 * def.sell_value
                                              : trade_value_floor;
    const std::optional<ItemGrade> g = shown_grade(def, grade);
    return std::max<int64_t>(1, std::llround(double(base) * mark_scale(mark) * (g ? grade_stat_mult(*g) : 1.0)));
}
// The price a sale's experience counts.
inline int64_t trade_counted_price(const ItemDef& def, const ItemInstance& item, int64_t price) {
    const int64_t cap = trade_value_cap * trade_reference_value(def, item.grade, item.mark) * std::max(1, item.quantity);
    return std::clamp<int64_t>(price, 0, cap);
}
struct TradeLedger {
    struct Sale {
        uint64_t seller = 0, buyer = 0;
        std::string def_id;
        int64_t at = 0;  // seconds since the epoch
    };
    std::vector<Sale> sales;  // the last day's
    // Records a sale; whether it pays in full (else the 10% floor).
    bool record(uint64_t seller, uint64_t buyer, const std::string& def_id, int64_t now) {
        std::erase_if(sales, [&](const Sale& s) { return now - s.at >= trade_day; });
        int pair = 0;
        bool bought_back = false;
        for (const Sale& s : sales) {
            if (s.seller == seller && s.buyer == buyer) ++pair;
            if (s.seller == buyer && s.def_id == def_id) bought_back = true;
        }
        sales.push_back({seller, buyer, def_id, now});
        return pair < trade_pair_daily && !bought_back;
    }
};

struct PriceStats {
    int count = 0;
    int64_t low = 0, high = 0, average = 0, last = 0;
};
PriceStats price_stats(std::span<const BazaarSale> sales, std::string_view def_id);

std::string format_listings(std::span<const BazaarListing> listings);
std::vector<BazaarListing> parse_listings(std::string_view text);
std::string format_sales(std::span<const BazaarSale> sales);
std::vector<BazaarSale> parse_sales(std::string_view text);

// The bazaar's general store: every basic item (catalog [basic]) with a
// price, always listed and never sold out, sold by "Galactic Supply" at its
// CostCredits. Not saved; their ids start at general_store_listing_base.
// Players listing below that price sell first.
inline constexpr uint64_t general_store_listing_base = uint64_t(1) << 62;
inline constexpr std::string_view general_store_seller = "Galactic Supply";
inline constexpr std::string_view general_store_shop = "General Store";
std::vector<BazaarListing> general_store_listings(const ItemCatalog& catalog);

// A listing an admin's character put up as the general store (docs/GM.md):
// shown as Galactic Supply's, but saved, its sale paid to that character in
// full (no fee, no Merchant experience) and never expiring. (A player named
// "Galactic Supply" lists with no shop, or their own shop sign's.)
inline bool posted_as_store(const BazaarListing& l) {
    return l.seller != 0 && l.seller_name == general_store_seller && l.shop == general_store_shop;
}

// Whether a listing matches a search: words in its item's name or id (any case).
bool listing_matches(const BazaarListing& listing, std::string_view item_name, std::string_view query);

// ---------------------------------------------------------------------------
// Slicing (Smuggler)

// The slice an item carries (its color_json's "slice"), if any.
std::string item_slice(const ItemInstance& item);
// How strong an item's slice is (1: as written; a Master Slicer's 1.5).
double item_slice_power(const ItemInstance& item);
// The item with a slice set (replacing any other).
void set_item_slice(ItemInstance& item, std::string_view slice_id, double power = 1.0);
// A slice made `power` times as strong, its upsides and downsides alike.
SliceDef scaled_slice(const SliceDef& slice, double power);
// A sliced weapon or armor piece's changes, applied to what it resolves to.
void apply_slice(WeaponDef& weapon, const SliceDef& slice);
void apply_slice(Gear& gear, const SliceDef& slice);

// ---------------------------------------------------------------------------
// Entertainer

// Inspiration: one long buff, built by watching a performance (every pulse
// in the audience adds `inspiration_per_second` of it per second watched,
// more with a band of performers within `band_radius`), up to a cap (a
// Virtuoso's longer). Its modifiers' strength is its performer's (0.6 at
// level 1, full at 100). Kept with the character, it counts down only while
// they play: into matches with the loadout, where a death doesn't end it; in
// the open world, a death does.
inline constexpr double performance_radius = 14;
// How long an action that's over at once (an ability used, an item crafted)
// shows to those near (net::FieldAction), s, and how near they must be, m.
inline constexpr double action_show_seconds = 2.0;
inline constexpr double action_view_radius = 120.0;
inline constexpr double band_radius = 10;
inline constexpr double performance_pulse = 5;          // seconds between pulses
inline constexpr double inspiration_per_second = 12;    // 5 minutes watched: an hour
inline constexpr double inspiration_cap = 3600;
inline constexpr double virtuoso_inspiration_cap = 5400;

struct Inspiration {
    std::string id;        // an InspirationDef's ("" none)
    double remaining = 0;  // seconds of play left
    double strength = 1;   // the share of its full modifiers, by its performer's level

    friend bool operator==(const Inspiration&, const Inspiration&) = default;
};
double inspiration_strength(int entertainer_level);
// A performer's tips each pulse, an audience or not (so performing pays
// while there are few players): 1 credit, 2 from level 50, 3 at 100, and
// 1 more for each of up to 8 watching.
int64_t performance_tips(int entertainer_level, int audience);
// A performance's experience each pulse (docs/XP_BALANCE.md, Entertainer):
// this for performing, this for each minute of Inspiration it added to
// listeners still building theirs, and this for each bandmate while one is.
// Until 2026-12-22 a pulse paid by its audience, whole or not, tapering over
// two hours unless Perform was pressed again.
inline constexpr double performance_base_xp = 8;
inline constexpr double performance_minute_xp = 24;
inline constexpr double performance_band_xp = 4;
// A gig (docs/XP_BALANCE.md, Entertainer): three minutes performing by its
// venue, an audience or not, paid gig_xp x (1 + gig_listener_share a listener
// building Inspiration, the most at once, at most gig_most_x); played to
// nobody, gig_xp x gig_alone_share. (Until 2026-12-28 it counted only while
// 2 or more listeners built theirs, which a player alone in a town never
// had: bug report 329.)
inline constexpr int64_t gig_xp = 2400;
inline constexpr double gig_alone_share = 0.25;
// What a gig's summary says of its audience, after "Perform by <venue> for
// three minutes. ".
inline constexpr std::string_view gig_audience_text =
    "Listeners still building their Inspiration pay more; played to nobody, it pays a quarter.";
inline constexpr double gig_listener_share = 0.25;
inline constexpr double gig_most_x = 3;
inline constexpr double performance_taper = 3600;  // s: an empty room's tips, after Perform's pressed
// Its buff for this many seconds watched, from a band of `band_size`
// (a Band Leader's band counts double), a flourish doubling it.
double inspiration_gain(double seconds, int band_size, bool band_leader, bool flourish);
// "id remaining strength" (empty: none), as saved and carried into matches.
std::string format_inspiration(const Inspiration& insp);
std::optional<Inspiration> parse_inspiration(std::string_view text);
// The effect it shows as: id "inspiration", flag inspired, its modifiers at its strength.
TimedEffect inspiration_effect(const InspirationDef& def, const Inspiration& insp);


// ---------------------------------------------------------------------------
// Fielded things the server keeps (server_specialists.cpp)

struct Deployable {
    uint32_t id = 0;
    DeployKind kind = DeployKind::none;
    std::string ability;  // what placed it
    uint32_t owner = 0;
    int team = -1;
    Vec3 position;
    double radius = 5;
    double remaining = 30;
    double amount = 0;   // a heal aura's health a second; a trap's damage
    double cover = 0;    // a barricade's (and a Fortified camp's): the share of damage taken off within its radius
    double pulse = 0;    // seconds to its next pulse
    bool spent = false;  // a trap that's sprung
    // What it's paid its owner for (docs/XP_BALANCE.md 4.5): a sensor's
    // enemies found; a heal aura's experience owed, paid when whole.
    std::vector<uint32_t> found;
    double owed = 0;
};
// An Architect's structure kit used: what it places (fortified_camp_cover above).
Deployable structure_of(const ItemDef& def, const ItemInstance& inst);
// A rest spot's or field camp's reach, on whoever's in it (admin requests
// 247 and 248: its heal was there from the first moment, but nothing said
// so): an effect for the HUD's strip, its name ("Rest Spot", "Field Camp"),
// the camp's time left and its heal a second, shown_only (the camp heals).
// The server keeps it on while they're in its reach and takes it off as they
// leave; the strongest camp's, where two reach.
inline constexpr std::string_view structure_rest_effect = "structure_rest";
TimedEffect structure_rest_status(const Deployable& d);

struct Hazard {
    uint32_t id = 0;
    uint32_t owner = 0;
    int team = -1;
    Vec3 position;
    double radius = 5;
    double remaining = 8;
    double damage_per_second = 10;
    DamageType damage_type = DamageType::bio;
    std::string kind = "bio";  // what clients draw: bio, smoke
    std::string profession{};  // the ability's that made it: its kills are that one's
};

struct PendingStrike {
    uint32_t owner = 0;
    int team = -1;
    Vec3 position;
    double radius = 6;
    double damage = 300;
    DamageType damage_type = DamageType::explosive;
    double remaining = 3;
    std::string ability;  // what called it (paid for its hits: 4.5)
};

struct ActiveCompanion {
    uint32_t entity = 0;  // its NPC
    uint32_t owner = 0;   // the owner's entity
    uint64_t record = 0;  // its datapad id
    std::string template_id;
    std::string name;
    CompanionStats stats;
    CompanionMode mode = CompanionMode::follow;
    uint32_t target = 0;
    Vec3 guard_at;
    double next_attack = 0;  // seconds
    double pulse = 0;        // a support droid's next heal, a recon droid's next scan
    double overcharge = 0;   // seconds left
    double overcharge_factor = 1;
    double recall_cooldown = 0;  // seconds until a leash teleport may happen again
    bool hardened = false;       // its record's Hardened Circuits
    // Whom it fights unbidden (server ticks of when): whom its owner last
    // hurt, and the last enemy to hurt its owner or it (kept while that one
    // keeps at it, so two attackers don't pull it back and forth).
    uint32_t focus = 0;
    uint32_t focus_tick = 0;
    uint32_t threat = 0;
    uint32_t threat_tick = 0;
    double rethink = 0;  // seconds until it looks over whom to fight again
    // Its way there over the ground (GameServer::companion_navigation's
    // corners), worked out anew when where it's going moves on, it gets old
    // or it stops getting anywhere.
    std::vector<Vec3> route;
    size_t corner = 0;
    Vec3 route_goal;
    double route_age = 0;  // seconds
    Vec3 progress_at;      // where it was when it last got anywhere
    double stuck = 0;      // seconds trying to move without getting anywhere
    // docs/COMPANIONS.md, 3: its companion perks' behaviors (seconds, as
    // the rest).
    std::string primary;          // a droid's primary function (its module's id)
    double signature_ready = 0;   // until it may use its Signature again
    int signature_pending = -3;   // winding up: its Signature's use, -1 its spit, -2 a lunge (-3: none)
    double signature_at = 0;      // until it lands
    std::vector<double> special_ready;  // each of its Signature's specials' own cooldown
    int burst_left = 0;           // a droid's burst: shots left, and until the next
    double burst_next = 0;
    double taunt_ready = 0;
    uint32_t pounced = 0;         // the target it last opened on (Pounce)
    double opening_stagger = 0;   // its next hit on its target staggers this long (Pounce, Intercept)
    double opening_mult = 1;      // ...and hits this much harder (a droid's opening shot)
    double intercept_ready = 0;
    double fetch_ready = 0;
    double bloodlust = 0;         // left (attacks or heals faster)
    double last_stand = 0;        // left (half damage)
    bool last_stand_used = false;
    bool second_wind_used = false;
    double evade = 0;             // stepping out of a special's tell (Evasion)
    double flank_time = 0;        // circling its target so far (Flank: 2 s at most a target)
    struct Hitter {
        uint32_t entity = 0;
        uint32_t tick = 0;
    };
    std::vector<Hitter> hitters;  // who's lately hit its owner (Taunt, Intercept)
    std::vector<std::pair<uint32_t, double>> distracted;  // whom it hit, and left (Distract)
    std::vector<std::pair<uint32_t, double>> healed;      // a support's patients, and since healed
};

// A character's Stage 12 state on the server: its kit's cooldowns, the
// effects on it, its datapad and samples.
// A slice another player asked of a Smuggler (docs/PROFESSIONS.md): their
// item, the slice, and the fee they'll pay on it being done.
struct SliceJob {
    uint64_t id = 0;
    uint32_t owner = 0;        // the asker's entity
    std::string owner_name;
    uint64_t item_id = 0;
    std::string item_name;
    std::string slice;
    int64_t fee = 0;
    double expires = 0;        // server seconds (sent: seconds left)

    friend bool operator==(const SliceJob&, const SliceJob&) = default;
};
inline constexpr int64_t slice_job_fee = 500;     // what the asker pays the Smuggler
inline constexpr double slice_job_seconds = 120;  // how long an ask stands

struct SpecialistState {
    std::vector<std::string> abilities;      // the active loadout's (unlocked_abilities)
    std::map<std::string, double> cooldowns; // ability id -> seconds left
    std::vector<TimedEffect> effects;
    std::vector<CompanionRecord> companions;
    uint64_t next_companion_id = 1;
    uint64_t next_sample_id = 1;
    std::vector<DnaSample> samples;
    // The creatures sampled (each spawn of one: entity and its spawn count), so a
    // creature gives one sample (docs/XP_BALANCE.md). This session's, the last
    // sampled_kept of them.
    std::vector<uint64_t> sampled;
    static constexpr size_t sampled_kept = 2048;
    static uint64_t sample_key(uint32_t entity, uint8_t spawn_count) { return (uint64_t(entity) << 8) | spawn_count; }
    bool has_sampled(uint32_t entity, uint8_t spawn_count) const {
        return std::find(sampled.begin(), sampled.end(), sample_key(entity, spawn_count)) != sampled.end();
    }
    void mark_sampled(uint32_t entity, uint8_t spawn_count) {
        if (sampled.size() >= sampled_kept) sampled.erase(sampled.begin());
        sampled.push_back(sample_key(entity, spawn_count));
    }
    uint64_t active_companion = 0;   // the fielded one's record (0: none)
    uint32_t companion_entity = 0;
    uint64_t second_companion = 0;   // a second fielded at once (a Creature Handler's The Pack; 0: none)
    uint32_t second_entity = 0;
    double companion_cooldown = 0;   // seconds until another can be fielded
    bool performing = false;
    double perform_pulse = 0;
    double perform_elapsed = 0;   // s since Perform was last pressed (an empty room's tips)
    double perform_xp_carry = 0;  // a pulse's fraction of experience, toward the next whole point
    // What they perform (/startdance, /startmusic: core/performance.h); this
    // session's, the defaults until chosen.
    std::string dance_choice;
    std::string song_choice;
    // Inspiration (docs/PROFESSIONS.md): what's built, what the character
    // chose to build from a performer's menu, what was last saved, and (a
    // match) whether the loadout's has been taken up.
    Inspiration inspiration;
    std::string inspiration_choice;
    mutable std::string saved_inspiration;
    bool inspiration_carried = false;
    bool second_wind_used = false;  // this life (a Squad Leader's Second Wind)
    bool lucky_used = false;        // this life (a Smuggler's Lucky)
    double ride_time = 0;           // s into this riding window (ride_xp: Pilot experience by net travel)
    Vec3 ride_from;                 // ...and where the window began
    std::vector<SliceJob> slice_jobs;  // a Smuggler's: slices others asked of them
    bool bounty_flag = false;  // opted in to being hunted
    // A channel under way (sampling): its ability, target, time left, where it began.
    std::string channel;
    uint32_t channel_target = 0;
    double channel_remaining = 0;
    Vec3 channel_from;
    // A held Force power under way (docs/JEDI.md, J5b: Choke, Lightning):
    // its ability, whom (Choke's), how long it's been held, when it next
    // strikes, and whether it's touched anyone.
    std::string held;
    uint32_t held_target = 0;
    double held_time = 0;
    double held_pulse = 0;
    bool held_touched = false;
    // A thrown saber in flight (J5c): the bolt that draws it (0: in hand),
    // its ability, its way out, how long it still flies out (then back,
    // `thrown_back` s left to reach the hand), and whom it's hit.
    uint32_t thrown_bolt = 0;
    std::string thrown;
    Vec3 thrown_dir;
    double thrown_out = 0;
    double thrown_back = -1;  // (< 0: still flying out)
    std::vector<uint32_t> thrown_hit;
    std::vector<BazaarListing> bazaar_view;  // the last browse
    std::string bazaar_query;
    std::vector<std::pair<std::string, PriceStats>> bazaar_prices;
    uint32_t revision = 1;
    uint32_t acked = 0;
    uint32_t sync_tick = 0;
    mutable bool dirty = false;  // the datapad, samples or flags changed since saved
    bool loaded = false;
};

}  // namespace swbfo::core
