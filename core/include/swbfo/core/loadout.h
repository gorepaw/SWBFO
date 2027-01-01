#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/movement.h"

namespace swbfo::core {

// What a hit does, for mitigation: armor can resist each type differently.
enum class DamageType : uint8_t { ballistic, laser, electro, bio, explosive, melee };
inline constexpr size_t damage_type_count = 6;

// A character statistic that gear can change. Data files name them as below
// (e.g. "run_speed", "mitigation_laser").
enum class Stat : uint8_t {
    max_health,
    run_speed,
    strafe_speed,
    sprint_factor,
    sprint_strafe,
    jump_height,
    acceleration,
    max_energy,
    energy_restore,
    energy_restore_idle,
    energy_drain_sprint,
    mitigation,  // share of all damage absorbed
    mitigation_ballistic,
    mitigation_laser,
    mitigation_electro,
    mitigation_bio,
    mitigation_explosive,
    mitigation_melee,
    shield_capacity,
    shield_recharge,
    shield_delay,
    explosion_push_resist,
    healing_received,   // times every heal taken (1: as given)
    ability_cooldown,   // times every ability's cooldown (below 1: sooner)
    effect_resistance,  // share of a hostile effect's (a debuff's) time shrugged off
    roll_cost,          // the stamina a roll takes
    // Trainer perks' (docs/PERKS.md):
    ammo_saving,        // share of the ammo charges its shots and throws spend that they don't (ammo_saving_permille)
    self_blast,         // times the damage of its own blasts
    stagger_resist,     // share of a stagger (and a shoulder charge's) shrugged off; 1: immune
    slow_resist,        // share of a hostile slow shrugged off; 1: immune
    blast_shield,       // share of explosive damage taken that refills the shield
    shield_overcharge,  // a full recharge goes this share over capacity, and the extra drains away
    notice,             // times how far creatures and outlaws notice it from
    slide_time,         // s: crouching out of a sprint slides this long instead of rolling (0: rolls)
    roll_chain,         // rolls that can follow a roll at once
    charge,             // s: sprinting into an enemy staggers them this long (0: doesn't)
    radar_quiet,        // over 0: its shots don't show it on enemies' radar
    // An Entertainer's progression Inspirations' (docs/PROFESSIONS.md):
    xp_gain,            // times the profession experience earned
    faction_gain,       // times the faction points earned
    // A Pilot's (docs/PERKS.md):
    vehicle_speed,        // times the speeds of a vehicle it drives (Hotshot)
    vehicle_boost_drain,  // times the energy a vehicle's boost burns (Afterburner: 0)
    // A Bounty Hunter's Marked for Death (docs/PERKS.md):
    damage_taken,  // times all damage taken, after mitigation (1: as dealt)
    // The Force profession's pool (docs/JEDI.md, J4): its size, and what it
    // refills a second. 0 for anyone the Force isn't open to.
    max_force,
    force_regen,
    // A Tailor's Doctor's and Force garb (docs/TAILORING.md): times what the
    // Doctor's healing abilities heal, times the Doctor's abilities'
    // cooldowns, and times what Force powers deal and heal (Heal, Choke,
    // Lightning; not Push, Pull or a thrown saber).
    heal_given,
    doctor_cooldown,
    force_power,
};
inline constexpr Stat last_stat = Stat::force_power;

std::optional<Stat> stat_from_name(std::string_view name);
std::string_view stat_name(Stat stat);
std::optional<DamageType> damage_type_from_name(std::string_view name);
std::string_view damage_type_name(DamageType type);

// A change gear makes to a statistic: added, then multiplied. Written in
// data files as "Modifier = run_speed * 0.9" or "Modifier = mitigation_laser + 0.15".
struct StatModifier {
    Stat stat = Stat::max_health;
    double add = 0;
    double multiply = 1;

    friend bool operator==(const StatModifier&, const StatModifier&) = default;
};

// A character's statistics with everything carried applied. Defaults are
// Battlefront II's com_inf_default soldier, the base every character starts
// from.
struct CharacterStats {
    double max_health = 400;  // MaxHealth
    MoveParams move;
    double mitigation = 0;  // 0..max_mitigation: share of all damage absorbed
    std::array<double, damage_type_count> mitigation_by_type{};  // then this share of each type
    double shield_capacity = 0;
    double shield_recharge = 0;
    double shield_delay = 5.0;
    double explosion_push_resist = 0;
    double healing_received = 1;
    double ability_cooldown = 1;
    double effect_resistance = 0;  // 0..max_mitigation
    // Trainer perks' (Stat's comments).
    double ammo_saving = 0;  // 0..max_ammo_saving
    double self_blast = 1;
    double stagger_resist = 0;  // 0..1
    double slow_resist = 0;     // 0..1
    double blast_shield = 0;
    double shield_overcharge = 0;
    double notice = 1;
    double charge = 0;
    double radar_quiet = 0;
    double xp_gain = 1;
    double faction_gain = 1;
    double vehicle_speed = 1;
    double vehicle_boost_drain = 1;
    double damage_taken = 1;
    double heal_given = 1;
    double doctor_cooldown = 1;
    double force_power = 1;
};

// The most of any damage mitigation can absorb.
inline constexpr double max_mitigation = 0.9;
// The most of its ammo charges a character can save (ammo_saving): half,
// every other shot, so ammo still runs out. The owner, 2026-12-27: gear,
// perks and buffs that raised the ammunition carried (which nothing really
// caps) save ammo instead, "-10% ammo use" being every tenth shot free.
inline constexpr double max_ammo_saving = 0.5;
// A stack bigger than the standard (max_ammo_for) from before then, when
// they let stacks grow to twice it, is kept as it is (never cut back) but
// never grows: up to this many times the standard.
inline constexpr double max_old_ammo_stack = 2.0;

// Damage after the target's mitigation, general and by type.
double mitigated_damage(const CharacterStats& stats, double amount, DamageType type);

// A weapon: how it fires, what it fires (a Battlefront weapon class, its
// ordnance and its explosion, via `bf2tool export-loadout`), and the stats it
// changes while carried. Defaults are the Imperial E-11's. A `heal` fires
// nothing: used from the tactical slot, it heals its user (a medpack); nor
// does a `jump`: it hops its user up and forward (a jump pack). A `cone`
// hits whatever is in a cone in front of it at once (Battlefront's emitter
// ordnance: flamethrowers, the incinerator, the arc caster). The rest are
// Battlefront II's gadgets, used from the tactical slot: a `dispense` drops
// a pickup in front of its user (the powerup dispenser), a `repair` mends
// what it's aimed at near by (the fusion cutter), a `cloak` turns its user
// unseen until the next press (the stealth field). A `saber` is a thrown
// lightsaber in flight (docs/JEDI.md, J5c: the Force's Saber Throw, never a
// weapon's own): the server flies it, harming as it goes, and draws it.
enum class Projectile : uint8_t { bolt, missile, grenade, melee, heal, jump, cone, dispense, repair, cloak, saber, jet };
// Its name in data files and to scripts ("bolt", "cone", ...), and back.
const char* projectile_name(Projectile p);
std::optional<Projectile> projectile_from_name(std::string_view name);

// For a Battlefront weapon (by its class name), the Galaxies weapon of the
// same kind soldiers hold for it, game/imported_assets/-relative ("" none):
// pistols the DL-44 (the Empire's the D18), rifles a faction's carbine (the
// Empire's E-11, the Rebellion's DH-17, the Republic's EE-3, the
// Separatists' laser carbine), sniper rifles the DLT-20A, shotguns and
// blunderbusses the SG-82, launchers the T-21 (Galaxies has no launchers),
// bowcasters the bowcaster. And its animation set by its kind.
std::string default_weapon_model(std::string_view name);
std::string default_anim_set(std::string_view name, bool missile);

// What a hit leaves on its target, besides its damage: burning, chilled,
// ionized (an ammo's, mostly; game/items/swg_catalog.ini's [hit_effect]s).
// A character gets it as a debuff (a TimedEffect: the same id refreshes,
// never stacks), its time shortened by its effect_resistance; an NPC, as a
// snare (its speed: the run_speed multiplier) and damage over time.
struct HitEffect {
    std::string id;
    std::string name;
    double chance = 1;             // of each hit (each pellet)
    double duration = 0;           // seconds
    double damage_per_second = 0;
    DamageType damage_type = DamageType::laser;
    std::vector<StatModifier> modifiers;  // while it lasts
};

enum class AmmoClass : uint8_t { none, standard, heavy };
// A standard ammo stack's most rounds (bug report 189: 999 until characters
// started with 2,000 and the HUD showed infinity over 999), a heavy one's.
inline constexpr int max_standard_ammo = 9999;
inline constexpr int max_heavy_ammo = 99;

inline constexpr int max_ammo_for(AmmoClass ac) {
    switch (ac) {
    case AmmoClass::standard: return max_standard_ammo;
    case AmmoClass::heavy: return max_heavy_ammo;
    case AmmoClass::none: return 0;
    }
    return 0;
}

inline constexpr std::string_view ammo_class_name(AmmoClass ac) {
    switch (ac) {
    case AmmoClass::none: return "none";
    case AmmoClass::standard: return "standard";
    case AmmoClass::heavy: return "heavy";
    }
    return "none";
}

inline std::optional<AmmoClass> ammo_class_from_name(std::string_view name) {
    if (name == "none") return AmmoClass::none;
    if (name == "standard") return AmmoClass::standard;
    if (name == "heavy") return AmmoClass::heavy;
    return std::nullopt;
}

struct WeaponDef {
    std::string name = "imp_weap_inf_rifle";
    // What soldiers hold: its model (game/imported_assets/-relative glTF:
    // a Galaxies weapon, as an item names it; for Battlefront's weapons, one
    // of Galaxies' of the same kind, default_weapon_model), and how they
    // hold it: Battlefront's animation set ("rifle", "pistol", "bazooka").
    std::string model;
    std::string anim_set = "rifle";
    // A melee weapon's combo (core/melee_combo.h: find_melee_combo), which
    // its swings follow; empty, or not loaded: one swing a shot_delay.
    std::string combo;
    // A lightsaber's blade color (ItemDef::blade_color): a blade drawn from
    // each of its model's blade points (hp_muzzle, hp_fire1, hp_fire2).
    // Empty: no blade.
    std::string saber_color;
    // An item's weapon archetype (WeaponArchetypeInfo::id: "pistol",
    // "rifle_auto", ...), which says what profession it levels; empty for
    // Battlefront's own weapons.
    std::string archetype;
    DamageType damage_type = DamageType::laser;  // of a direct hit; explosions are explosive
    // What it fires: a bolt (blasters; bullets too), a missile (rockets:
    // accelerating), or a grenade (thrown or lobbed: bounces, and explodes on
    // impact or when its fuse runs out).
    Projectile projectile = Projectile::bolt;
    AmmoClass ammo_class = AmmoClass::none;
    int ammo = 0;                    // WeaponAmmo: clips carried, the first loaded; 0: unlimited
    double shot_delay = 0.166;       // ShotDelay, seconds between shots
    int rounds_per_clip = 50;        // RoundsPerClip; 0: no clip (heat only)
    double reload_time = 1.5;        // ReloadTime
    double heat_per_shot = 0;        // HeatPerShot; heat runs 0..1 and overheats at 1
    double heat_recover_rate = 0;    // HeatRecoverRate, per second
    double heat_threshold = 0;       // HeatThreshold: after overheating, fires again at or below this
    // The most shots it may fire from cold at full rate before it overheats,
    // however its heat is cut (heat_shots_floor; 0: no cap). resolve_weapon
    // sets it from the weapon's stock numbers (items.h, max_heat_shots_gain);
    // the server's and the store's own builds use it, so it isn't sent.
    double heat_shots_cap = 0;
    // The most shots a second it may keep up on heat, however it's cooled
    // (its HeatRecoverRate over its HeatPerShot: heat out matching heat in;
    // heat_shots_floor; 0: no cap). Set and kept as heat_shots_cap is; a
    // faster reload's faster cooling counts toward it (apply_heat_recovery).
    double heat_rate_cap = 0;
    // The most rounds its clip may grow to (scale_clip; 0: no cap), set by
    // resolve_weapon on an item's gun with a clip, and its clip before it's
    // rounded to whole shots, so small changes add up. Not sent either.
    double clip_cap = 0;
    double clip_exact = 0;
    double yaw_spread = 0.225;       // YawSpread, degrees
    double pitch_spread = 0.225;     // PitchSpread, degrees
    double spread_per_shot = 0.75;   // SpreadPerShot, degrees of bloom per shot (ASSUMPTION: added to both)
    double spread_recover_rate = 2;  // SpreadRecoverRate, degrees per second
    double spread_limit = 1.25;      // SpreadLimit, most bloom (ASSUMPTION)
    int shots_per_salvo = 1;         // ShotsPerSalvo: pellets per shot, each spread on its own and using a round
    // AITargetPerson: whether Battlefront's bots fire it at people. Its
    // rocket launchers' is 0 (they're for vehicles and buildings): a bot
    // holding one takes out its sidearm for people (Bot::update).
    bool ai_people = true;
    // Aiming down it: magnification from ZoomMin to ZoomMax (the E-11's 2.5;
    // a sniper rifle's 2 to 8, stepped), through its scope in first person
    // if ZoomFirstPerson. 1: no zoom. The client's alone (how it's drawn).
    double zoom_min = 1;
    double zoom_max = 1;
    bool zoom_first_person = false;
    double damage = 60;              // ordnance MaxDamage times PersonScale
    // Against vehicles: ordnance MaxDamage times VehicleScale, as a factor on
    // `damage` (VehicleScale / PersonScale), and the explosion's likewise.
    // ASSUMPTION: a weapon that names no VehicleScale does full damage (1).
    double vehicle_factor = 1;
    double explosion_vehicle_factor = 1;
    // Against what a map lets be destroyed (a console, a shield generator,
    // a barricade), Battlefront's BuildingScale likewise: its blasters' 0.1,
    // its rocket's 1 and that rocket's blast 0.25. 1 where none is named.
    double building_factor = 1;
    double explosion_building_factor = 1;
    double bolt_speed = 300;         // ordnance Velocity, m/s
    double bolt_gravity = 1;         // ordnance Gravity, a multiple of world gravity
    double bolt_life = 0.8;          // ordnance LifeSpan, seconds
    // A Battlefront beam (BeamTime: its ordnance's LifeSpan; the spider
    // droid's, the hover tanks' turret lasers, the beam turrets'): a bolt
    // that reaches bolt_speed * bolt_life in a moment and no further, drawn
    // from its gun to what it hit for this many seconds. 0: not a beam.
    double beam_time = 0;
    // How far bots and automated guns shoot it, where that's short of its
    // reach: a beam's MaxRange (Battlefront's AI range, 150 m for the
    // vehicles' beams, which reach 500 m). 0: as far as it reaches.
    double ai_range = 0;
    // Damage falling off with flight time: after DamageTransitionDelay
    // seconds it falls, over DamageTransitionPeriod, to DamageFinalDamage
    // (times PersonScale). The E-11's: 60 to 40 after 0.4 s (some 120 m);
    // a sniper rifle's doesn't (final < 0).
    double damage_transition_delay = 0;
    double damage_transition_period = 0;
    double damage_final = -1;
    double bolt_acceleration = 0;    // ordnance Acceleration (missiles), m/s^2 along its flight
    double rebound = 0;              // ordnance Rebound: the share of its speed into a surface a grenade bounces back with
    double friction = 0;             // ordnance Friction: how much of its speed along a surface it loses bouncing
    bool explode_on_impact = true;   // grenades: ExplosionImpact (else they explode when the fuse runs out)
    // Grenades: seconds to exploding, from the first thing they touch if
    // `timer_on_contact` (StartTimerOnContact: the thermal detonator's
    // LifeSpan, 0.6 s after it lands), else from the throw.
    double fuse = 0;
    bool timer_on_contact = false;
    // A placed mine or trap (the `placed` archetype; Battlefront's landmine):
    // once it comes to rest and `arm_time` has passed, it goes off when an
    // enemy comes within `trigger_radius` (its explosion), or, a trap with
    // `trap_shots`, fires that many bolts of `damage` at them,
    // `trap_interval` apart. `fuse` is how long it lies there; then it's
    // gone, harmlessly. 0: not placed.
    double trigger_radius = 0;
    double arm_time = 0;
    int trap_shots = 0;
    double trap_interval = 0;
    // A pull of the trigger fires `salvo_count` shots, `salvo_delay` apart
    // (SalvoCount, SalvoDelay: the award rifles' bursts of three).
    int salvo_count = 1;
    double salvo_delay = 0;
    // Charged (MaxPressedTime): held, it charges up to this many seconds,
    // and fires when let go; a full charge fires every pellet (the
    // bowcaster's spread, else one), throws a shell as far as it goes (the
    // mortar launchers) or hits a cone as hard as it can (the arc caster).
    double max_pressed_time = 0;
    // Missiles: one fired with a vehicle within `lock_on_range` m of its aim
    // homes on it, turning at most `turn_rate` radians a second; a `guided`
    // one (Battlefront's remote rockets) follows its firer's aim instead.
    double lock_on_range = 0;
    double turn_rate = 0;
    bool guided = false;
    // In a space battle (server_targeting.cpp), a starfighter's missile locks
    // as Battlefront's do: on a vehicle within `lock_on_angle` degrees of its
    // aim and `lock_on_range` m, held for `lock_time` s, lost past
    // `lock_off_angle` (LockOnAngle, LockOffAngle, LockTime). Fired unlocked,
    // it flies straight.
    double lock_time = 0;
    double lock_on_angle = 0;
    double lock_off_angle = 0;
    // A target can be locked (the Lock Target key, Auto Target) within
    // `target_lock_distance` m, and is kept to `target_lock_lose` m
    // (TargetLockMaxDistance, TargetLockMaxDistanceLose): 0 for none.
    double target_lock_distance = 0;
    double target_lock_lose = 0;
    // Space battles' aim assist (aim_assist.h, AutoAimSize): how far off a
    // ship its shots may be aimed and still be sent at it, times its size.
    double auto_aim_size = 1.0;
    // A cone (Projectile::cone): it hits up to `max_targets` within
    // `cone_length` m and `cone_angle` degrees of its aim, `damage` each
    // (`cone_max_damage` fully charged).
    double cone_length = 0;
    double cone_angle = 0;
    int max_targets = 0;
    double cone_max_damage = 0;
    // The tactical slot: a press uses it, holding doesn't use it again
    // (TriggerSingle). A `remote_detonate` explosive goes off at the next
    // press (the detpack), a `drone` is fielded until it does (the recon
    // droid: it flies where its user aims and fires at enemies near it, a
    // trap that moves), a cloak lasts until it does, draining
    // `cloak_drain` energy a second. Placed things and drones take
    // `deploy_health` damage (0: a mine's).
    bool trigger_single = false;
    bool remote_detonate = false;
    bool drone = false;
    double cloak_drain = 0;
    double deploy_health = 0;
    // A deployed thing that floats: how far its body's bottom is above where
    // it came to rest (the auto-turret, whose model hovers; 0: it lies there).
    double deploy_rise = 0;
    // A dispenser's pickup (PickupKind), dropped in front of its user.
    uint8_t dispense = 0;
    // A medpack (Projectile::heal): the health it gives its user, at once,
    // or spread over `heal_time` seconds if that's above 0. A repair's
    // (Projectile::repair) is the health it gives a use, to what it's aimed
    // at within `cone_length` m.
    double heal = 0;
    double heal_time = 0;
    // A jump pack (Projectile::jump): how fast it lifts its user, m/s up
    // (and 0.6 times that forward).
    double jump = 0;
    // A jetpack (Projectile::jet: Battlefront II's soldier classes' Jet*
    // keys, step_jetpack). A press lights it, lifting its user `jet_jump`
    // m/s (a hover pack, from the ground, a jump's on top; a jump pack
    // leaps that fast ahead and up), for `jet_fuel_initial` of a full tank,
    // with at least `jet_fuel_min` in it. A hover pack held in the air then
    // holds its user up: gravity off, rising or falling eased to a stop at
    // `jet_push` m/s^2, steered at `jet_acceleration` (half again a run's
    // speed), `jet_fuel_cost` of the tank a second. Unlit, the tank fills
    // `jet_fuel_recharge` a second. The tank is the slot's heat, spent.
    bool jet_hover = false;
    double jet_jump = 0;
    double jet_push = 0;
    double jet_acceleration = 0;
    double jet_fuel_recharge = 0;
    double jet_fuel_cost = 0;
    double jet_fuel_initial = 0;
    double jet_fuel_min = 0;
    double shot_elevate = 0;         // ShotElevate: radians a throw is aimed above the crosshair
    double explosion_damage = 0;     // explosion Damage: full within the inner radius...
    double explosion_inner = 0;      // DamageRadiusInner, m
    double explosion_outer = 0;      // DamageRadiusOuter, m: ...falling to nothing here (ASSUMPTION: linearly)
    // Explosion Push: soldiers thrown away from it at this many m/s within
    // PushRadiusInner, falling to nothing at PushRadiusOuter. ASSUMPTION:
    // Push is a speed. The thermal detonator's: 10 within 6.5 m.
    double explosion_push = 0;
    double push_inner = 0;
    double push_outer = 0;
    double melee_range = 2.6;
    double melee_arc = 70.0;
    double melee_lunge = 5.0;
    double melee_stagger = 0.35;
    double shield_disrupt = 2.5;
    // A hit in the head does this many times the damage (combat.h's
    // headshot_multiplier unless the weapon says).
    double headshot_multiplier = 2.0;
    // A hit (each pellet) is critical with this chance, doing this many times
    // the damage (after a headshot's). 0: never.
    double crit_chance = 0;
    double crit_multiplier = 1.5;
    // Damage to a Deflector Shield (PSG) times this (vehicles: vehicle_factor).
    double shield_factor = 1;
    // Damage to someone in armor times this, in full against a whole heavy
    // kit and in part against less (Loadout::armor_weight): what a weapon
    // poor against shields makes up on the heavily armored (shield_trade).
    double armor_factor = 1;
    // Seconds to bring it up from the other held weapon (combat.h's weapon_switch_time).
    double swap_time = 0.4;
    // Degrees a shot kicks the shooter's aim up (a player's camera; 0: none).
    double recoil = 0;
    // How fast it's brought up to aim down (zoomed): times the standard.
    double aim_speed = 1;
    // Trainer perks' (docs/PERKS.md). A hit anywhere but the head does
    // `body_multiplier` times the damage, and from behind its target
    // `flank_multiplier` times. Holstered, its heat drains `holster_cooling`
    // times as fast (one with a clip reloads itself, where that's over 1),
    // and with `holster_reload` its clip reloads itself (over
    // its reload time). `reload_sprinting`: a reload carries on while
    // sprinting (else it waits). `fire_rolling`: it fires (or swings) while
    // rolling. Its bolts bounce off `ricochets` walls and go through `pierces`
    // bodies; a missile bursts passing within `proximity_fuse` m of an enemy.
    double body_multiplier = 1;
    double flank_multiplier = 1;
    double holster_cooling = 1;
    bool holster_reload = false;
    bool reload_sprinting = false;
    bool fire_rolling = false;
    int ricochets = 0;
    int pierces = 0;
    double pierced_damage = 1;  // a bolt that's gone through a body does this many times its damage (the server's)
    double proximity_fuse = 0;
    // Melee: a block lets `block_leak` of a blow through and costs
    // `block_cost` times the stamina; with `deflect`, it turns aside bolts
    // from the front for that much stamina each. The parry window is
    // `parry_window` times the standard, and after a parry with `riposte` the
    // next hit crits. The third hit in a row on one target staggers
    // `combo_stagger` times as long. Hits throw their target back at
    // `knockback` m/s, and `unblockable` ones go through a block.
    double block_leak = 0.45;
    double block_cost = 1;
    double deflect = 0;
    double parry_window = 1;
    bool riposte = false;
    double combo_stagger = 1;
    double knockback = 0;
    bool unblockable = false;
    // What its hits leave on their target, if anything (its ammo's).
    std::optional<HitEffect> hit_effect;
    // Looks only (clients draw bolts, models and effects however their settings allow).
    std::array<double, 4> bolt_color{253 / 255.0, 43 / 255.0, 43 / 255.0, 100 / 255.0};  // LaserGlowColor
    double bolt_length = 1.0;        // LaserLength, m
    double bolt_width = 0.1;         // LaserWidth, m
    std::string bolt_texture = "com_sfx_laser_red";  // LaserTexture
    double glow_length = 3.0;        // GlowLength, m
    double blur_length = 5.0;        // BlurLength, m
    std::array<double, 4> light_color{253 / 255.0, 43 / 255.0, 43 / 255.0, 150 / 255.0};  // LightColor
    double light_radius = 4.0;       // LightRadius, m
    // Ordnance drawn (grenade, missile, mortar shell, placed gadget): its
    // GeometryName, or a game/imported_assets/-relative glTF (OrdnanceModel).
    std::string ordnance_model;
    std::string trail_effect;        // TrailEffect
    std::string impact_effect = "com_sfx_ord_exp";  // ImpactEffectSoft / Terrain
    // On a vehicle (bug reports 357, 358): its burst on the hull
    // (ImpactEffectRigid) and on a ship's shield (ImpactEffectShield), empty:
    // impact_effect; and the sound it strikes it with (ImpactSound,
    // Battlefront's CollisionSound), empty: none of its own.
    std::string impact_effect_rigid, impact_effect_shield, impact_sound;
    // How its explosion shakes the view of whoever's near (ExplosionShake:
    // Battlefront's Shake, ShakeLength in s, ShakeRadius in m; none: 0).
    double explosion_shake = 0, explosion_shake_length = 0, explosion_shake_radius = 0;
    std::string explosion_effect;    // explosion Effect
    std::string muzzle_flash = "small_muzzle_flash";  // MuzzleFlash
    std::array<double, 4> flash_color{1.0, 100 / 255.0, 100 / 255.0, 1.0};  // FlashColor
    double flash_length = 0.025;     // FlashLength, s
    std::array<double, 4> flash_light_color{1.0, 220 / 255.0, 220 / 255.0, 175 / 255.0};  // FlashLightColor
    double flash_light_radius = 2.0;    // FlashLightRadius, m
    double flash_light_duration = 0.25; // FlashLightDuration, s
    std::string fire_sound = "imp_weap_inf_rifle_fire";
    std::string fire_empty_sound = "com_weap_inf_ammo_empty";
    std::string reload_sound = "com_weap_inf_reload_med";
    std::string overheat_sound;
    std::string overheat_stop_sound;
    std::string weapon_change_sound = "com_weap_inf_equip_med";
    std::string ordnance_sound;
    std::string bounce_sound;
    std::string explosion_sound;
    std::vector<StatModifier> modifiers;  // while carried
};

// A piece of gear that isn't a weapon: armor, mostly. `slot` says where it's
// worn (e.g. "chest"); a loadout carries one item per slot.
struct Gear {
    std::string name;
    std::string slot;
    std::vector<StatModifier> modifiers;
};

// Weapon slots. The primary and the sidearm are held (switched between);
// the secondary (throwables and gadgets) is used with its own button.
inline constexpr int primary_slot = 0;
inline constexpr int sidearm_slot = 1;
inline constexpr int secondary_slot = 2;
inline constexpr int hand_slots = 2;
inline constexpr int weapon_slots = 3;

// A handling change to a weapon (a profession's perk's), written
// "spread * 0.97": spread (the cone and its bloom per shot), bloom (only its
// growth per shot), heat (per shot), reload (its time; on a gun on heat, how
// fast it cools: apply_heat_recovery), recovery (how fast
// bloom settles, larger is faster), range (how far bolts carry before their
// damage falls off), body (a hit not in the head), blast (an explosion's
// radii), blast_damage (its damage), effect (how long its hit effect lasts),
// carry (its movement penalties), holster_cool (heat drained holstered),
// guard (what a block lets through), block (a block's stamina), parry (the
// window), combo (the third hit's stagger), and the rest by their names. From
// ricochet on they're added, "ricochet + 1": ricochet and pierce (counts),
// proximity (m), deflect (stamina a bolt), knockback (m/s), and the rest are
// switches (+ 1): sprint_reload, roll_fire, holster_reload, riposte,
// unblockable (WeaponDef's fields of those names).
struct WeaponModifier {
    enum Field : uint8_t { spread, heat, reload, recovery, range, speed, lunge, disrupt,
                           velocity, headshot, crit, vehicle, shield, swap, recoil, aim, reach, bloom,
                           body, blast, blast_damage, effect, carry, holster_cool, flank, guard, block, parry, combo,
                           ricochet, pierce, proximity, deflect, knockback,
                           sprint_reload, roll_fire, holster_reload, riposte, unblockable };
    static constexpr Field last_field = unblockable;
    static constexpr bool additive(Field f) { return f >= ricochet; }
    Field field = spread;
    double multiply = 1;  // the multiplier, or for an additive field the amount added

    friend bool operator==(const WeaponModifier&, const WeaponModifier&) = default;
};
void apply_weapon_modifier(WeaponDef& weapon, const WeaponModifier& modifier);

// Refire (simulate_weapons, combat.cpp): a gun's refire timer counts down a
// tick at a time while it runs (count_down_refire), the gun fires once it's
// run out (refire_ready), and a shot adds its ShotDelay (SalvoDelay within
// a salvo) to what's left (add_refire). A shot that came part of a tick
// late takes that off the next, so a gun fires at exactly 1/ShotDelay on
// average, as in Battlefront II, each shot on the first tick at or after
// its time. (Clamping the timer at 0 rounded every delay up to whole ticks
// and one more: 0.2 s took 7 ticks, 4.3 shots a second for Battlefront's
// 5.) A gun ready that doesn't fire stops its timer at 0, so it banks
// nothing. One shot a tick at most (weapon_tick: ServerConfig's tick_rate,
// 30): a shot whose next is due already (a salvo's shots with no delay
// between, Battlefront's twin cannons fired at once) fires it the next tick,
// and the time it's late by is owed the same way (up to max_refire_owed).
// A vehicle's weapons not in hand count theirs down to 0.
inline constexpr double weapon_tick = 1.0 / 30;
inline constexpr double refire_epsilon = 1e-6;  // (a delay of whole ticks fires on the tick)
inline constexpr double max_refire_owed = 1.0;  // s (only delays under a tick a shot reach it)
constexpr double count_down_refire(double left, double dt) { return left > 0 ? left - dt : left; }
constexpr bool refire_ready(double left) { return left <= refire_epsilon; }
// What's left after a shot: due already, it's counted down for the coming
// tick at once (count_down_refire leaves a timer at or under 0 alone).
constexpr double add_refire(double left, double delay, double dt) {
    const double next = left + delay;
    return next > 0 ? next : (next - dt > -max_refire_owed ? next - dt : -max_refire_owed);
}

// Heat (bug report 213). Firing at full rate, a gun cools a little between
// shots (heat_carry: HeatRecoverRate x the time a shot takes, a salvo's
// shots their SalvoDelay apart), so what each shot really adds is its heat
// less that (net_heat_per_shot); at or under 0 it never overheats firing
// non-stop. Every cut to its heat (HeatMult on the item, its modules and
// ammo, its grade, a slice, a trainer perk) scales that net part, not the
// whole: cutting the whole by as little as a fifth left some guns with none
// and endless fire. heat_shots_from_cold: shots from cold at full rate
// before it overheats (0: never), counted on simulate_weapons' own ticks
// and refire timer, heat a float as there.
double full_rate_shot_time(const WeaponDef& weapon);  // its shots' average time apart, firing non-stop
double heat_carry(const WeaponDef& weapon);
double net_heat_per_shot(const WeaponDef& weapon);
double heat_shots_from_cold(const WeaponDef& weapon);
double heat_shots_exact(const WeaponDef& weapon);  // (the same)
// Seconds from a held trigger's first shot to its `shot`th (shot 1: 0) on
// simulate_weapons' refire timer, between whole shots in proportion.
double full_rate_elapsed(const WeaponDef& weapon, double shot);
// The heat a shot that has it overheat on its `shots`th from cold at full
// rate (the rest of its numbers as they are).
double heat_for_shots(const WeaponDef& weapon, double shots);
// Its heat a shot with the net part times `mult` (at least 0); `capped`:
// never so low it fires more than heat_shots_cap shots from cold (nor
// higher than it was, for a cut).
double scaled_heat_per_shot(const WeaponDef& weapon, double mult, bool capped);
// The least heat a shot may build under its heat_shots_cap and its
// heat_rate_cap (0: no cap).
double heat_shots_floor(const WeaponDef& weapon);
// Raises its heat a shot to heat_shots_floor if under it (a slower fire
// rate cools more between shots).
void enforce_heat_cap(WeaponDef& weapon);
// A reload `mult` times as long on a gun on heat (an item's ReloadMult, a
// slice's Reload, a trainer perk's reload): Battlefront II's reload for a
// gun on heat is its overheat, so it cools 1/mult as fast. It recovers from
// an overheat in mult of the time and cools more between bursts, and fires
// as many shots from cold as before. Within its heat_rate_cap: a quicker
// reload cools it only as much faster as the cap leaves room for (it never
// costs shots from cold). A gun with a clip, or without heat, is left alone.
void apply_heat_recovery(WeaponDef& weapon, double mult);
// A clip `mult` times as big (ClipMult, and on an item's gun with a clip
// HeatMult, whose 0.8 is 1/0.8 as many), in whole shots (a shotgun's 8
// pellets a shot), at least one and within its clip_cap.
void scale_clip(WeaponDef& weapon, double mult);
// Seconds from overheated to firing again (0: no heat, or it never cools).
double heat_recovery_time(const WeaponDef& weapon);

// A ShieldScale below 1, Battlefront II's on its shotguns, chaingun and
// bowcasters (0.25), was made against its droidekas' shields; against the
// Deflector Shield anyone wears it keeps two thirds of that shortfall
// (0.25: 0.5), and the weapon gets as much again against armor (0.25: x1.6 on
// a whole heavy kit). Weak on shields, not useless; strong on heavy armor.
inline constexpr double shield_shortfall_kept = 2.0 / 3.0;
inline constexpr double armor_per_shortfall = 0.8;
// Sets `weapon`'s shield_factor and armor_factor from a ShieldScale.
void shield_trade(WeaponDef& weapon, double shield_scale);

// Triggered perks (docs/PERKS.md, Triggers): a trainer perk that works only
// on something. Stances the shared simulation sees (crouched, crouched and
// still, a pause in firing, rolling) hold while they last; events (a roll
// begun, an overheat; and on the server a kill, a hit, a shield broken, low
// health, a while unhurt, a killing blow, a hit of some type) start its
// timer or do something at once.
enum class PerkTrigger : uint8_t {
    crouched, crouched_still, paused, rolling,  // stances
    roll, overheat,                             // events the simulation sees
    kill, headshot_kill, hit, target_low_health, shield_broken, unhit, low_health, lethal, hit_by,  // the server's
    // Weapon signatures' (docs/WEAPONS.md, Signatures): standing still, crouched
    // or not (a stance), the first shot after it's drawn, a hit on someone who
    // hasn't hurt you, a direct hit on an enemy vehicle.
    planted,
    draw, opening, vehicle_hit,
};
inline constexpr PerkTrigger last_perk_trigger = PerkTrigger::vehicle_hit;
std::optional<PerkTrigger> perk_trigger_from_name(std::string_view name);
std::string_view perk_trigger_name(PerkTrigger trigger);
bool is_stance(PerkTrigger trigger);

struct TriggeredPerk {
    std::string id;
    std::string name;  // as the trainer teaches it (the HUD names it when it fires)
    PerkTrigger trigger = PerkTrigger::kill;
    double after = 0;     // seconds: crouched_still, paused, unhit
    double below = 0;     // a share of health: low_health, target_low_health
    double within = 0;    // m: a hit this near (0: any)
    double chain = 0;     // s: a kill only this soon after the last
    double chance = 1;    // of each time it would trigger (Stun Rounds)
    bool aimed = false;   // a hit: only from a shot fired aimed down the sights (Spotter)
    double duration = 0;  // s its modifiers last once triggered (its timer)
    double cooldown = 0;  // s before it can trigger again (its timer, when it has no duration)
    std::vector<StatModifier> stats;      // while active
    std::vector<WeaponModifier> weapons;  // while active, on its weapons
    // The weapon slots it's for (a bit each): its handling's, and those whose
    // hits and kills trigger it. 0: an armor perk.
    uint8_t slots = 0;
    // What it does at once.
    double stamina = 0;       // given back
    double shield = 0;        // a share of the Deflector Shield's capacity restored
    double cool = 0;          // a share of full heat taken off the weapon
    bool reload = false;      // the weapon's clip refilled
    bool recharge = false;    // the shield starts recharging now
    double cloak = 0;         // s cloaked
    double mark = 0;          // s the target is marked for its side (Spotter)
    bool crit = false;        // the hit is a critical hit
    std::vector<StatModifier> target;  // a debuff on what's hit...
    double target_duration = 0;        // ...for this long
    // While active, on the server: damage taken times this; resistance to
    // the type of the hit that triggered it; ended by the next hit taken.
    double damage_taken = 1;
    double resist = 0;
    bool one_hit = false;
    bool once_per_life = false;
    // A weapon's signature (docs/WEAPONS.md, Signatures), its weapon's own and
    // not a trainer's: build_loadout adds it, apply_profession_perks keeps it.
    bool signature = false;
    // The rest are the server's alone (not sent to clients).
    bool headshot = false;    // a hit: only in the head
    int hits = 0;             // a hit: only the last of this many in one burst on one target
    double damage = 1;        // opening: the hit's damage times this
    double fuel = 0;          // a share of a jetpack's tank refilled
    double ally_radius = 0;   // m: its user and allies this near get `ally`...
    std::vector<StatModifier> ally;
    double ally_duration = 0;  // ...for this long

    // Whether its timer counts a cooldown rather than an active spell.
    bool timer_is_cooldown() const { return duration <= 0 && cooldown > 0; }
};

// What a character brings into a fight: weapons and gear. There are no
// character classes: what a character can do, and how much damage it takes,
// comes from what it carries. The default is an E-11 alone.
struct Loadout {
    std::string name = "default";
    std::array<std::optional<WeaponDef>, weapon_slots> weapons{WeaponDef{}, std::nullopt, std::nullopt};
    // A match's, with an effect ammo equipped: its guns as they'd be with
    // plain ammo (its ammo slots empty), and which ammo classes' effect
    // stacks ran dry there (by AmmoClass). Out of it, at the next respawn a
    // heavy class's guns go back to plain (fall_back_to_plain_ammo), and
    // that stack's left is 0; a standard one's get free plain rounds
    // (issue_free_standard_ammo, bug report 189). Not sent to clients.
    std::array<std::optional<WeaponDef>, weapon_slots> plain_weapons;
    std::array<bool, 3> ammo_spent{};
    std::vector<Gear> gear;
    // What its armor makes it: none, light, medium or heavy (empty: not
    // known, Battlefront's own): its combat level's armor profession.
    std::string armor_class;
    // Each worn piece's class (clothing's "none"): the armor professions'
    // shares of the experience hits earn. Not sent to clients.
    std::vector<std::string> armor_pieces;
    // The health its armor adds over a whole heavy kit's (0 unarmored, 1 in
    // full heavy armor, about 0.7 in full medium): how much of a weapon's
    // armor_factor its hits get.
    double armor_weight = 0;
    // Stage 12 (specialist.h), filled from the character's professions so a
    // match a hub hands the loadout to knows them: the abilities it brings
    // (world and match ones), the levels of its specialist and companion
    // professions, and its Companion Slot's companion (format_companion; empty: none).
    std::vector<std::string> abilities;
    std::map<std::string, int> specialist_levels;
    // The switches its perks turn on, "<profession>:<grant>" (field_commander,
    // bloodhound ...): a match has no professions to look them up in.
    std::vector<std::string> grants;
    // The trade garb worn in its gear (docs/TAILORING.md): each effect's id
    // once (items.h garb_effects), for the server to look for by name.
    std::vector<std::string> garb;
    std::string companion;
    // An Entertainer's Inspiration it carries into a match (format_inspiration;
    // empty: none). The server's alone: clients see it as an effect.
    std::string inspiration;
    // Its triggered perks (from the character's trainer perks), at most
    // max_perk_timers: each one's timer is MoveState::perk_time[its index].
    std::vector<TriggeredPerk> triggered;
    // Unified ammo inventory reserves (-1 = legacy BF2 per-weapon reserves).
    // Sent to the client with its own loadouts (protocol 145), so it predicts
    // a gun with none left refusing to fire as the server does.
    int unified_standard_ammo = -1;
    int unified_heavy_ammo = -1;
    // The inventory stack each counted pool is drawn from (by AmmoClass; 0:
    // none, or a pool not counted): which of a player's loadouts share a
    // pool, and where a battle's leftovers go back to (Eyvarr Kresh,
    // 2026-12-27: each stack its own, never another's rounds). Not sent to
    // clients.
    std::array<uint64_t, 3> ammo_stack{};
    // Its standard pool is a queued battle's free/droid-issued rounds, not its
    // stack's: none of them go back to a spent special stack.
    bool free_standard_ammo = false;
    // Whether the standard ammo pool holds plain Standard Tibanna Cells (or is
    // empty/spent) rather than a specialist effect ammo (Cryo, Ion, Thermal...):
    // ammo droids only top up plain Standard Tibanna Cells, never specialist stacks.
    bool standard_ammo_plain = true;

    int unified_ammo(AmmoClass ac) const {
        if (ac == AmmoClass::standard) return unified_standard_ammo;
        if (ac == AmmoClass::heavy) return unified_heavy_ammo;
        return -1;
    }
    void set_unified_ammo(AmmoClass ac, int amount) {
        if (ac == AmmoClass::standard) unified_standard_ammo = amount;
        else if (ac == AmmoClass::heavy) unified_heavy_ammo = amount;
    }
};

// The weapon in a slot, if the loadout has one.
const WeaponDef* weapon_in_slot(const Loadout& loadout, int slot);

// Bare fists (items.h unarmed_weapon): what an empty primary or sidearm slot
// holds. A real weapon is drawn first and routes the profession.
inline constexpr std::string_view unarmed_weapon_name = "swg_unarmed";
inline bool is_unarmed(const WeaponDef& w) { return w.name == unarmed_weapon_name; }
// The hand slot to hold: the primary, unless it's empty (or only fists) and
// the sidearm is a real weapon. What a character draws on spawning, and what
// bots hold.
int preferred_hand_slot(const Loadout& loadout);

// The base statistics with every weapon's and gear's modifiers applied:
// each statistic plus all additions, times all multipliers.
CharacterStats stats_for(const Loadout& loadout, const CharacterStats& base = {});
// Statistics with more modifiers applied on top, the same way.
CharacterStats with_modifiers(const CharacterStats& stats, std::span<const StatModifier> modifiers);
// Its ammo saving (stats_for's ammo_saving, from its weapons' and gear's
// modifiers alone: perks and effects are gear) in thousandths, 0 to
// max_ammo_saving's 500. The shared simulation's (simulate_weapons): each
// ammo charge a shot or throw spends adds this to CombatState::ammo_credit,
// and every whole 1000 of it pays for one, so 10% (100) skips exactly every
// tenth, 25% every fourth. Savings add (+0.1 and +0.25: 35%).
int ammo_saving_permille(const Loadout& loadout);

// "run_speed * 0.9", "mitigation_laser + 0.15", "max_health - 50"; throws
// std::runtime_error naming `where` if it isn't one.
StatModifier parse_stat_modifier(const std::string& text, const std::string& where);

// Data files (INI). Each throws std::runtime_error if it can't be read or
// makes no sense.
//
// A weapon: a [weapon] section (written by `bf2tool export-loadout`).
WeaponDef load_weapon(const std::filesystem::path& path);
// A weapon from a [weapon] section (an item file's, or a vehicle's: see
// load_vehicle_class); `where` names it in errors.
WeaponDef weapon_from_section(const class Ini& ini, size_t section, const std::string& where,
                              const std::string& fallback_name);
// A piece of gear: a [gear] section with Name, Slot and Modifier lines.
Gear load_gear(const std::filesystem::path& path);
// A loadout: a [loadout] section naming its items: Primary, Sidearm,
// Secondary and Gear (repeatable), each "<name>" for an item file
// "<name>.ini" found in the Items folders (default: ../items and
// ../imported_assets/items, relative to the loadout file).
Loadout load_loadout(const std::filesystem::path& path);

} // namespace swbfo::core
