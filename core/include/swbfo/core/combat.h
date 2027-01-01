#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "swbfo/core/body.h"
#include "swbfo/core/loadout.h"
#include "swbfo/core/movement.h"
#include "swbfo/core/vec3.h"
#include "swbfo/core/vehicle.h"

#include <span>
#include <string>

namespace swbfo::core {

struct Battlefield;
class World;

// Where shots start: the character's eyes, above its feet. A human's; a
// player's own body has its own (body.h, BodySize: a Yoda's are 0.61 m up).
inline constexpr double eye_height = human_body.eye;
inline constexpr double crouched_eye_height = human_body.crouched_eye;  // Battlefront's crouch camera is half a meter lower
// Where shots leave from: the eyes, lower crouched (a human's, else `body`'s).
inline double eye_height_of(const MoveState& state, const BodySize& body = human_body) {
    return body.eye_at(state.crouched);
}
// The body bolts hit: an upright cylinder from the feet. A human's (a
// player's own: BodySize's radius, height and crouched_height).
inline constexpr double hit_radius = human_body.radius;
inline constexpr double hit_height = human_body.height;
inline constexpr double crouched_hit_height = human_body.crouched_height;  // ASSUMPTION: a crouched soldier's height
inline constexpr double rider_hit_height = 1.5;     // ASSUMPTION: a seated rider's, from their seat (an open vehicle's); a body's own scaled by its height (BodySize::at)
// A hit within this much of the top of a soldier is in the head, and does
// this many times the damage (a player's body's own: BodySize::head). ASSUMPTION: Battlefront's ODFs give no
// multiplier (its soldiers have a head collision box); doubled, a sniper
// rifle's 300 kills a 400-health soldier with a headshot and takes two to
// the body, as its own tip has it ("a well aimed shot from a sniper unit can
// prove to be quite deadly").
inline constexpr double head_size = 0.3;
inline constexpr double headshot_multiplier = 2.0;

// A bolt's damage after `flown` seconds in flight (its falloff, if any).
double bolt_damage(const WeaponDef& weapon, double flown);
// Crouched, a soldier's spread is divided by this (AimFactorPostureCrouch
// 140 against AimFactorPostureStand 100). ASSUMPTION: that's what the factor does.
inline constexpr double crouch_aim_factor = 1.4;
// Seconds to bring up the other held weapon.
inline constexpr double weapon_switch_time = 0.4;

// A shot leaving a weapon this tick.
struct Shot {
    Vec3 origin;
    std::vector<Vec3> directions;  // unit; one per pellet (ShotsPerSalvo)
    int weapon = 0;                // the slot
    bool aimed = false;            // fired aimed down the sights (a perk's condition)
    // How charged it was, 0..1 (WeaponDef::max_pressed_time; 0 for others).
    double charge = 0;
    // A tactical gadget's second press: set off its detpack, bring down its
    // droid, end its cloak (WeaponState::out). Nothing is fired.
    bool release = false;
    // The ship the aim assist holds (MoveInput::assist; 0: none).
    uint32_t assist = 0;
    // Which of its vehicle gun's fire points it's drawn leaving (bug report
    // 265: VehicleClass::fire_points, by turns: WeaponState::shots when it
    // fired); its pellets the ones after. The server's bolt still flies from
    // `origin`.
    uint8_t muzzle = 0;
    // A melee combo's hit (melee_combo.h): its share of the weapon's damage
    // (the attack's Damage over the combos' common 300) and its reach (m of
    // blade: the weapon's melee_range is for 1.5). 0: a plain swing.
    double melee_scale = 0;
    double melee_reach = 0;
    // True when a standard-ammo weapon fired on infinite backup power (0
    // standard rounds left): deals backup_standard_ammo_damage (80%) using the
    // weapon's plain profile (no spent special-ammo hit effects).
    bool backup_ammo = false;
};

// Damage multiplier for standard weapons firing on infinite backup power when
// out of Standard Tibanna Cells.
inline constexpr double backup_standard_ammo_damage = 0.80;

// What Battlefront II's combo attacks deal against the weapon's own damage:
// the attack's Damage over this (their swings run 200 to 400).
inline constexpr double combo_reference_damage = 300.0;

// How a cone's shot is drawn (it hits at once: server_gadgets.cpp): a few
// streaks through it, harmless, flying its length in `cone_streak_life`.
inline constexpr double cone_streak_life = 0.2;
std::vector<Vec3> cone_streaks(Vec3 aim, const WeaponDef& weapon);

// Advances a character's weapons by one tick: cooldown, reloading, heat,
// switching between the held weapons, firing, and throwing the secondary.
// Like simulate_move, deterministic: spread comes from the input's sequence
// number, so the server and the client agree.
// On foot its shots leave from `body`'s eyes (eye_height_of).
std::optional<Shot> simulate_weapons(MoveState& state, const MoveInput& input, const Loadout& loadout, double dt,
                                     const BodySize& body = human_body);

// Triggered perks (docs/PERKS.md, Triggers), the same on the server and the
// client. Whether a loadout's perk (`index`, its timer's) is active now: a
// stance while it holds, anything else while its timer runs.
bool perk_active(const Loadout& loadout, const MoveState& state, size_t index);
// Triggers a perk: starts its timer (its duration, or its cooldown). False
// if it's cooling down.
bool start_perk(const Loadout& loadout, MoveState& state, size_t index);
// Statistics with a loadout's active perks' modifiers on top.
CharacterStats perk_stats(const CharacterStats& stats, const Loadout& loadout, const MoveState& state);
// What active perks make of a weapon slot's handling (times each).
struct PerkHandling {
    double spread = 1, bloom = 1, heat = 1, reload = 1, recovery = 1, speed = 1, swap = 1;
};
PerkHandling perk_handling(const Loadout& loadout, const MoveState& state, int slot);

// A weapon's clip refilled from what's carried at once, as a reload finishing
// does (a perk's: Bombardment).
void reload_now(MoveState& state, const Loadout& loadout, int slot);
// Up to `count` rounds into a weapon's clip from what's carried, without a
// reload (Rhythm's chained hit); nothing while it reloads.
void load_rounds(MoveState& state, const Loadout& loadout, int slot, int count);

// A fresh character's weapons and energy: full clips and carried ammo, cold,
// rested, holding its primary (or its sidearm, without one).
void reset_loadout(MoveState& state, const Loadout& loadout, const CharacterStats& stats);

// Out in the world, ammo isn't managed: every gun firing standard or heavy
// rounds not drawn from an effect ammo's stack (the loadout's pool for its
// class is -1) carries unlimited spare rounds (its WeaponAmmo 0), still
// reloading clip by clip. Grenades, mines and medpacks keep their counts. A
// match's loadouts keep each gun's Battlefront load instead.
void unlimited_world_ammo(Loadout& loadout);

// In a match, an effect ammo's stack run dry (`ac`'s pool at 0): from the
// next respawn its guns fire plain ammo (the loadout's plain_weapons, with
// their own Battlefront load), and the stack counts as spent
// (remaining_unified_ammo: 0). Returns whether it changed anything. (Heavy
// only now: standard rounds run dry get issue_free_standard_ammo.)
bool fall_back_to_plain_ammo(Loadout& loadout, AmmoClass ac);

// A loadout's counted pools set to what a player has left (`rem_std`,
// `rem_hvy`: remaining_unified_ammo's; -1 leaves that pool as it is), at a
// match respawn and going straight on from one queued battle to the next
// (the hub's carry: the next battle starts from what the last one left, not
// from what they first brought; Eyvarr Kresh, 2026-12-27). An effect heavy
// ammo left at 0 falls back to plain warheads (fall_back_to_plain_ammo);
// standard rounds left at 0 stay 0, for the battle's free ones
// (issue_free_standard_ammo). Returns whether a heavy one fell back.
bool carry_ammo_left(Loadout& loadout, int rem_std, int rem_hvy);

// Whether `other` draws its `ac` pool from the same place as `from`: the
// same inventory stack (Loadout::ammo_stack), or, for standard rounds, both
// a battle's free ones. A player's loadouts on different stacks keep their
// own counts: what one spends is never taken from (or credited to) another
// stack (Eyvarr Kresh, 2026-12-27).
bool shares_ammo_pool(const Loadout& from, const Loadout& other, AmmoClass ac);

// A counted stack's rounds left in a match: the inventory item (its id) and
// how many go back to it.
struct StackAmmoLeft {
    uint64_t stack = 0;
    AmmoClass ammo_class = AmmoClass::none;
    int left = 0;
};

// Each of a player's stacks once, with what it has left: the loadout in hand
// (`current`) from its live `combat`, the others from their pools (as last
// carried at a respawn). A battle's free rounds, and an effect stack run dry,
// leave their stack none; pools not counted (no stack) aren't listed.
std::vector<StackAmmoLeft> stack_ammo_left(const std::vector<Loadout>& loadouts, size_t current,
                                           const CombatState& combat);

// carry_ammo_left by stack (the hub's carry on to the next battle): each
// pool whose stack is listed set to what that stack has left. Returns
// whether an effect heavy one fell back to plain warheads.
bool carry_stack_ammo_left(Loadout& loadout, const std::vector<StackAmmoLeft>& stacks);

// Standard ammo is counted: a player's loadout with no standard ammo in its
// Std Ammo slot (its pool -1) has a pool of 0, so standard weapons fire on
// infinite backup power (backup_standard_ammo_damage, 80%) until Standard
// Tibanna Cells are equipped or received from an ammo droid. (Bots' and NPCs'
// loadouts never come through here, and fire at full damage.)
void require_standard_ammo(Loadout& loadout);

// Back in a queued or city battle with no standard rounds left: this many,
// free (bug report 189).
inline constexpr int free_battle_standard_ammo = 99;

// A match's free rounds (free_battle_standard_ammo): the loadout's standard
// pool set to `rounds`, its standard guns firing plain rounds (its
// plain_weapons, where it has them: an effect ammo's stack is gone). Returns
// whether it changed anything (not: no standard pool).
bool issue_free_standard_ammo(Loadout& loadout, int rounds);

// The end of a queued battle's results line (the hub's "Victory at ...")
// on the standard rounds a player has left, which is what their inventory's
// stack now holds: "; 1234 standard rounds left", or none left (their stack
// spent, the battle's free ones gone with it) and where more come from; ""
// for a pool not counted (-1). (Eyvarr Kresh, 2026-12-27: ammo spent in
// battles is the inventory's, said where it shows.)
std::string battle_ammo_left_text(int remaining_std_ammo);

// A jetpack in the tactical slot (Projectile::jet; WeaponDef::jet_*), its
// step before the move: lit by a press of the tactical button (a launch, a
// jump pack's leap), a hover pack held up while the button stays down in
// the air; `params` set for the move (gravity off, steering), the state's
// velocity, jetting and tank (its tactical slot's heat, spent).
void step_jetpack(MoveState& state, const MoveInput& input, const WeaponDef& jet, MoveParams& params, double dt);

// One tick of a character: movement (with its statistics), then weapons. A
// dead character stands still with its weapons idle. Driving a vehicle (its
// state's vehicle, an index into `vehicles`), the vehicle moves and its
// guns fire instead, aimed within their limits. On foot its shots leave
// from its body's eyes (`body`: a player's own, body_size; null: a human's).
std::optional<Shot> simulate_character(MoveState& state, const MoveInput& input, bool alive, const World& world,
                                       const Loadout& loadout, const CharacterStats& stats, double dt,
                                       std::span<const VehicleClass> vehicles = {},
                                       const Battlefield* field = nullptr, const BodySize* body = nullptr);

// The unit aim direction for a yaw and pitch (radians; pitch up is positive).
Vec3 aim_direction(double yaw, double pitch);

// The lower pitch that lands a projectile (initial speed, gravity in m/s^2)
// `dx` away horizontally and `dy` higher; nullopt if it can't reach.
std::optional<double> ballistic_pitch(double speed, double gravity, double dx, double dy);

// Where along the segment a..b (0..1) it first enters an upright cylinder
// standing at `feet`, if it does.
std::optional<double> segment_hits_cylinder(Vec3 a, Vec3 b, Vec3 feet, double radius, double height);
// A long body (a creature's: `length` nose to tail along its facing, `yaw`
// as MoveState's): cylinders of `radius` in a row along it, its ends
// rounded; `length` no more than twice `radius`, one cylinder.
std::optional<double> segment_hits_body(Vec3 a, Vec3 b, Vec3 feet, double yaw, double radius, double height,
                                        double length);

// A droid's resupply: each weapon that carries limited ammo gets `fraction`
// of its full ammunition back (clip and spare clips together), up to full:
// a gun's as spare rounds, a secondary's (grenades) into its clip first.
// When `include_standard` is true and the loadout's standard pool holds plain
// Standard Tibanna Cells (or is empty), the unified standard pool also gains
// `fraction` of droid_standard_ammo_cap (50 at droid_ammo_step) up to
// droid_standard_ammo_cap (200); heavy and specialist effect rounds don't.
constexpr int droid_standard_ammo_cap = 200;
// The most of a full load an ammo droid gives a visit (its Delay apart): a
// quarter, 50 rounds of the 200-round Standard Tibanna Cell cap.
constexpr double droid_ammo_step = 0.25;
bool resupply(MoveState& state, const Loadout& loadout, double fraction, bool include_standard = true);

// A dropped ammo or dual pack's resupply: each weapon that carries limited
// ammo gets `clips` clips back (Battlefront's SoldierAmmo on a powerupitem),
// up to full. Returns whether anything changed.
bool resupply_clips(MoveState& state, const Loadout& loadout, int clips);

// Total remaining unified ammo rounds (loaded clip + shared reserve) for
// `ac`, or -1 if `loadout` does not track `ac` via unified ammo.
int remaining_unified_ammo(const CombatState& combat, const Loadout& loadout, AmmoClass ac);

// An explosion's damage to a body standing at `feet`, before mitigation: full
// within the inner radius of the body, falling linearly to nothing at the
// outer radius.
// How hard an explosion throws a soldier standing at `feet` (m/s): its Push
// within its inner push radius, falling linearly to nothing at the outer.
double explosion_push(const WeaponDef& weapon, Vec3 center, Vec3 feet);

double explosion_damage(const WeaponDef& weapon, Vec3 center, Vec3 feet);
// The same to a player's body (body_size: its radius and height; a human's
// is the one above).
double explosion_damage(const WeaponDef& weapon, Vec3 center, Vec3 feet, const BodySize& body);
// The same to a body `radius` round and `height` high (a lair's den's rocks:
// bug reports 163, 164), by the distance to its nearest point; the one above
// is a soldier's (hit_radius, hit_height).
double explosion_damage(const WeaponDef& weapon, Vec3 center, Vec3 feet, double radius, double height);

// Deflector Shield (PSG) damage resolution: absorbs mitigated damage before
// health, with electro overload (1.75x drain + 3s lockout on break) and melee
// pierce/disruption (50% bypass + recharge disruption).
struct ShieldHitResult {
    double shield_damage = 0;
    double health_damage = 0;
    double disrupt_seconds = 0;
    bool overloaded = false;
};

// `shield_factor` (the weapon's) scales what reaches the shield; what it
// doesn't stop goes to health as unscaled damage.
ShieldHitResult apply_shield_damage(double& shield, double mitigated_amount, DamageType type,
                                    double extra_shield_disrupt = 0.0, double shield_factor = 1.0);

// A hit's damage before mitigation: `base` (a bolt's after its falloff), times
// the weapon's headshot multiplier in the head, times its crit multiplier if
// `roll` (uniform in [0, 1)) falls under its crit chance.
double hit_damage(const WeaponDef& weapon, double base, bool headshot, double roll);

// Whether a hit with this weapon leaves its effect (`roll` uniform in [0, 1)).
bool hit_effect_lands(const WeaponDef& weapon, double roll);
// A bolt gone through its first body: `weapon` (its own copy) does its
// pierced_damage from here on, the same to everyone behind.
void spend_pierce(WeaponDef& weapon);

} // namespace swbfo::core
