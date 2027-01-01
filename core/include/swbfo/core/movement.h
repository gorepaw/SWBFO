#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

#include "swbfo/core/vec3.h"

namespace swbfo::core {

class World;

// The resource scanner's modes (the multi-scanner's: mineral, chemical, gas,
// flora, water, energy). MoveInput::scanner and MoveState::scanner are 0 with it
// away, else 1 + its mode.
inline constexpr uint8_t scanner_modes = 6;

// One fixed tick of player input, exactly as sent over the network. The
// client predicts with these same quantized values, so the server's result
// for an input matches the client's bit for bit.
struct MoveInput {
    enum Button : uint8_t {
        sprint = 1 << 0,
        jump = 1 << 1,
        fire = 1 << 2,
        reload = 1 << 3,
        secondary = 1 << 4,  // the secondary weapon: grenades
        // Pressed standing still: crouch or stand up. Pressed while moving:
        // roll that way (Battlefront's dive roll).
        crouch = 1 << 5,
        // Get into the vehicle at hand, or out of the one driven (a press).
        use = 1 << 6,
        // Melee block / timed parry.
        block = 1 << 7,
    };

    uint32_t sequence = 0;  // increases by one per tick
    int8_t forward = 0;     // -127..127, scaled to -1..1
    int8_t right = 0;
    float yaw = 0;          // radians; 0 faces -Z, positive turns left (Godot's rotation.y)
    float pitch = 0;        // radians; aim up is positive
    uint8_t buttons = 0;
    uint8_t weapon = 0;     // the weapon slot wanted
    bool aiming = false;    // aimed down its sights (zoomed: a perk's condition, Spotter)
    // Its weapon put away (the player's toggle, sent every tick as it
    // stands): it can't fire, throw, reload or block until drawn again.
    bool stowed = false;
    // The resource scanner out (0: away; else 1 + its mode, scanner_modes):
    // in the hand instead of the weapon, which can't fire, throw, reload or
    // block meanwhile, as stowed.
    uint8_t scanner = 0;
    // The server tick the client was showing other characters at when it
    // made this input (they're drawn in the past). The server rewinds them to
    // it to judge this input's shots: what the shooter saw is what it hits.
    double view_tick = 0;
    // A space battle's starfighter pilot: the enemy ship its guns hold for
    // the aim assist (aim_assist.h; 0: none), as the client drew it. The
    // server checks it before bending a shot onto it.
    uint32_t assist = 0;

    bool held(Button button) const { return (buttons & button) != 0; }
    friend bool operator==(const MoveInput&, const MoveInput&) = default;
};

// Quantizes stick axes (-1..1) for MoveInput.
int8_t quantize_axis(double value);

// `input` while changing loadouts: it may look around, but not move, jump,
// fire, throw, reload, block or get into a vehicle. The client sends it so
// and the server enforces it, so the two predict alike.
MoveInput held_still(MoveInput input);

struct WeaponState {
    // Left in the clip. Under 0: a clip of backup power, that many left (a
    // standard gun with no rounds left at all: combat.cpp, refill).
    int16_t rounds = 0;
    int16_t reserve = -1;  // rounds carried beyond the clip; -1: unlimited
    float heat = 0;        // 0..1
    bool overheated = false;
    // Holstered: seconds left of a reload it was put away in, waiting to be
    // drawn again (or going on there, a perk's: WeaponDef::holster_reload).
    float reload = 0;
    // A vehicle's weapon not in hand: seconds till it can fire again. Each
    // of a vehicle's weapons keeps its own refire timer, as Battlefront II's
    // do (the one in hand runs in CombatState::cooldown), so firing one
    // never holds the other back. A soldier's swapped weapons share one.
    float cooldown = 0;
    // A tactical gadget that's out until the next press: a detpack waiting
    // to be set off, a recon droid flying, a stealth field on.
    bool out = false;
    // Shots it's fired, round muzzle_cycle (bug report 265): which of a
    // vehicle gun's fire points the next leaves (Shot::muzzle). In the
    // state, so the client's prediction counts as the server does.
    uint8_t shots = 0;

    friend bool operator==(const WeaponState&, const WeaponState&) = default;
};
// WeaponState::shots go round this: whole turns of a gun's fire points up to
// 6, and of 10, 12, 15, 20 and 30 (Battlefront II's guns have 1 to 6, the
// troop transport's torpedoes 20; the Hailfire's 32 rockets skip a few each
// time round). It fits six bits on the wire.
inline constexpr int muzzle_cycle = 60;

struct CombatState {
    uint8_t weapon = 0;   // held slot: primary or sidearm
    double cooldown = 0;  // seconds until the held weapon can fire (a vehicle's others: WeaponState::cooldown)
    double reload = 0;    // seconds of reloading left
    double spread = 0;    // degrees of bloom from recent shots
    float idle = 0;       // seconds since it last fired (a "paused" perk's trigger)
    uint8_t burst = 0;    // shots of the held weapon's salvo still to come (WeaponDef::salvo_count)
    float charge = 0;     // seconds the held weapon's been charging (WeaponDef::max_pressed_time)
    bool tactical_held = false;  // the tactical button was down last tick (a press uses a TriggerSingle gadget)
    std::array<WeaponState, 3> weapons{};  // primary, sidearm, secondary
    // The held melee weapon's combo (WeaponDef::combo, melee_combo.h): the
    // state it's in (-1: none), how long it's been in it, presses held over
    // (bits by ComboButton, with when: s into the state), and the combo's
    // buttons down last tick (a press is one down now and not then).
    int8_t combo = -1;
    float combo_time = 0;
    uint8_t combo_buffered = 0;
    uint8_t combo_held = 0;
    std::array<float, 8> combo_pressed{};
    // Thousandths of an ammo charge saved toward the next free one, 0..999
    // (loadout.h, ammo_saving_permille): each charge a shot or throw spends
    // from a counted pool adds the loadout's saving, and a whole 1000 pays
    // for one. A character's own, for every weapon; kept over a respawn
    // (reset_loadout), so a pouch of four grenades gets its free fifth in
    // time.
    uint16_t ammo_credit = 0;

    friend bool operator==(const CombatState&, const CombatState&) = default;
};

// The most triggered perks a loadout carries (docs/PERKS.md: a character
// knows ten at most, and its weapons' signatures, one each), each with a
// timer in the character's state.
inline constexpr int max_perk_timers = 13;

// Everything about a character that its own inputs decide, so the client
// can predict all of it.
struct MoveState {
    Vec3 position;
    Vec3 velocity;
    float yaw = 0;
    float pitch = 0;      // the input's aim, for drawing (where the gun points)
    bool grounded = true;
    // What it last stood on was a floor (a building's, a map's, a landed
    // ship's), not the terrain: a lid in the terrain (TerrainHoles::lid_cell)
    // doesn't hold it, as from under the hillside, in a cave, it's open.
    // Kept while airborne: off the terrain (a jump on the hillside), a lid
    // still holds it where it lands; off a cave's floor or ledge, it doesn't.
    bool on_floor = false;
    double energy = 100;  // spent by sprinting
    double force = 0;     // the Force pool (docs/JEDI.md, J4): powers spend it; MoveParams::max_force
    bool sprinting = false;
    bool crouched = false;
    bool crouch_held = false;  // the crouch button was down last tick (a press starts a crouch or roll)
    float roll = 0;            // seconds of rolling left
    float roll_yaw = 0;        // the way it rolls (as yaw); riding, where it aims its guns (their yaw)
    float slide = 0;           // seconds of sliding left (a perk's: MoveParams::slide_time)
    uint8_t rolls = 0;         // rolls in a row so far (a perk lets one follow another: roll_chain)
    bool blocking = false;
    bool stowed = false;       // its weapon put away (MoveInput::stowed); never in a vehicle
    uint8_t scanner = 0;       // the resource scanner in hand (MoveInput::scanner); never in a vehicle
    float parry_window = 0;    // seconds of timed parry left
    float stagger = 0;         // seconds of melee stagger left
    // Its jetpack burning (step_jetpack): a hover pack held up, a jump pack
    // mid-leap. Others see its flame.
    bool jetting = false;
    // The vehicle it drives (an index into the battlefield's vehicle
    // classes), -1 on foot. Driving, the state is the vehicle's: its yaw is
    // its heading, its weapons and energy (boost) the vehicle's.
    int8_t vehicle = -1;
    // Riding in `vehicle` as its gunner: 1 for its first gunner's seat; 0
    // driving (or on foot). A gunner doesn't move itself: the server keeps
    // its place and yaw the vehicle's; its look turns the seat's guns.
    int8_t seat = 0;
    CombatState combat;
    // Triggered perks (docs/PERKS.md, Triggers): each of its loadout's
    // triggered perks' seconds left, active or cooling down (by its index
    // in Loadout::triggered); and how long it's been crouched without moving.
    std::array<float, max_perk_timers> perk_time{};
    float still = 0;
    float planted = 0;  // how long it's stood still, crouched or not (a signature's)

    // A dodge roll under way: on foot only. Riding, `roll` is the vehicle's
    // bank (a flyer leans into its turns, positive turning right): read as a
    // roll, it held a starfighter's lasers and torpedoes whenever it leaned
    // right (Eyvarr Kresh, 2026-12-27).
    bool rolling() const { return roll > 0 && vehicle < 0; }

    friend bool operator==(const MoveState&, const MoveState&) = default;
};

// A solid that isn't the world's, set for one tick (MoveParams::blockers): a
// landed ship's piece (vehicle.h, add_landed_blockers). An upright box round
// (x, z), half_x by half_z across along its own axes (turned: a world offset
// d is d.x * cos_yaw - d.z * sin_yaw along its x, d.x * sin_yaw + d.z *
// cos_yaw along its z), from `bottom` up to `top` (world heights). A body
// meets it as a wall where it's more than a step over its feet and lower
// than its head, and stands on its top as on a floor where that's a step or
// less over them; a body whose middle is inside one (a ship landed on it, or
// summoned onto it) meets none until it's walked out, never shut in.
// Ground vehicles too (add_vehicle_blockers: speeders, tanks, walkers,
// turrets, mounts). Players' alone, outside towns (vehicles_block_at): bots,
// NPCs and creatures walk through them.
struct MoveBlocker {
    double x = 0, z = 0;
    double cos_yaw = 1, sin_yaw = 0;
    double half_x = 0, half_z = 0;
    double bottom = 0, top = 0;
    // How fast its vehicle goes (m/s, world): shove_out_of_blockers puts a
    // body aside of it.
    double vx = 0, vz = 0;
};

// Movement tuning. Defaults are Battlefront II's com_inf_default soldier;
// gear changes them (see CharacterStats).
struct MoveParams {
    double run_speed = 7.0;         // MaxSpeed, m/s forward
    double strafe_speed = 5.25;     // MaxStrafeSpeed, m/s sideways and back
    double sprint_factor = 1.5;     // ControlSpeed sprint: forward speed times this
    double sprint_strafe = 0.5;     // ...and sideways speed times this
    double ground_accel = 70.0;     // Acceleration, m/s^2 toward the wished velocity
    double air_accel = 4.0;
    double gravity = 9.8;
    double jump_speed = 5.9;        // m/s upward: sqrt(2 g JumpHeight) for JumpHeight 1.78
    double max_energy = 100;
    double energy_restore = 10;     // EnergyRestore, per second while moving
    double energy_restore_idle = 15; // EnergyRestoreIdle, per second standing still
    double energy_drain_sprint = 20; // EnergyDrainSprint, per second
    double energy_min_sprint = 20;  // EnergyMinSprint: needed to start sprinting
    // The Force pool (docs/JEDI.md, J4), refilling all the time (0: none,
    // the Force not open to the character).
    double max_force = 0;
    double force_regen = 0;  // a second
    // Crouched, speeds times these (ControlSpeed crouch: forward, sideways).
    double crouch_factor = 0.70;
    double crouch_strafe = 0.60;
    // Swimming (deep water: World::swim_floor_at), speeds times this, and no
    // sprinting, rolling, crouching or jumping. ASSUMPTION: about Galaxies'
    // swimming pace against its run.
    double swim_factor = 0.5;
    // A roll: it starts at run speed times RollSpeedFactor and slows to a
    // third of that over `roll_time`, the way it was going; steering is all
    // but gone (ControlSpeed roll 0.02), and it costs EnergyCostRoll.
    // ASSUMPTION: the roll's time and slowing (Battlefront's dive roll clip
    // is 35 frames).
    double roll_speed_factor = 1.5;
    double roll_time = 0.75;        // s
    double energy_cost_roll = 25;
    // Trainer perks' (docs/PERKS.md): crouching out of a sprint slides this
    // long instead of rolling (0: it rolls), keeping its speed, crouched, and
    // able to shoot; and this many rolls can follow a roll at once (in its
    // second half).
    double slide_time = 0;
    double roll_chain = 0;
    // A melee block: stamina a second held, times this; the timed parry
    // window, s (its held weapon's: WeaponDef::block_cost, parry_window).
    double block_cost = 1;
    double parry_window = 0.25;
    double max_slope_degrees = 55;  // steeper ground can't be walked up
    double snap_down = 0.6;         // m: grounded characters follow ground this far down per tick
    double step_up = 0.5;           // m: highest ledge walked up without jumping
    double radius = 0.3;            // m: body, for walls
    double height = 1.8;            // m
    // m: it walks under what's at least this high over its feet (a canopy
    // at head height); a floor lower than that and too high to step onto
    // (the top of a root lying on the ground) stops it, like a wall.
    double headroom = 1.5;
    // Player structures whose doorways are shut to this character (docs/
    // HOUSING.md, Locked doors): set by the server and the client just for
    // the tick they simulate (it points into their own list).
    std::span<const uint64_t> locked_structures;
    // Landed ships near a player on foot (MoveBlocker; the owner,
    // 2026-12-30): set by the server and the client just for the tick they
    // simulate, from the same ships, as locked_structures.
    // (And ground vehicles; outside towns only: vehicles_block_at.)
    std::span<const MoveBlocker> blockers;
};

// Whether a blocker is a wall to a body with feet at `feet`: more than a step
// over them (lower, it's stepped onto) and lower than its head.
bool blocker_walls(const MoveBlocker& b, double feet, const MoveParams& params);

// A player on foot standing at `at` (feet), its middle in a blocker or nearer
// one than its radius (a vehicle driven into it), put out of them (the owner,
// 2026-12-30: "lets handle speedersm tanks walkers bots and creatures
// then"). Out aside of the way a moving one goes, on the side of it the body
// is on, else out behind it, else its far side; never ahead of it (it would
// meet it again next tick, shoved along in front of it). Standing still, out
// its nearest side. Each way tried through the world's walls (resolve_walls,
// as a step of the body's own), kept only if it gets all the way out and
// over ground: never into a wall or under the terrain. None does: where it
// is (a body inside one walks out: simulate_move). No damage: Battlefront's
// vehicles don't hurt the soldiers they run into here (none was ever read).
Vec3 shove_out_of_blockers(const World& world, Vec3 at, std::span<const MoveBlocker> blockers,
                           const MoveParams& body, std::span<const uint64_t> locked = {});

// Advances a character by one tick of `dt` seconds through the world
// (terrain, building floors and walls). Pure and deterministic: the server
// and every client run this same function.
MoveState simulate_move(const MoveState& state, const MoveInput& input, const World& world, const MoveParams& params,
                        double dt);

// How far a body standing as `state` gets on foot in `seconds` (horizontally),
// the best of `ways` headings, each run straight at full speed. A way that
// drops it more than 3 m doesn't count (off a ledge, out of the world). A
// body wedged where every move is refused gets nowhere (admin report 282: in
// the Darklighter cave, 0.47 m in any of 8 ways).
double walk_reach(const World& world, const MoveParams& params, const MoveState& state, double seconds, int ways = 16);

// For one wedged in the world's collision (/unstuck): the nearest spot within
// `most` meters of `from` that a body stands on and walks on from (walk_reach
// at least `free` m in 1.5 s), not inside anything. Spots at its own height
// come first (a cave's tunnels lie over one another): each meter up or down
// counts as two along. None if there's none.
std::optional<Vec3> unstuck_spot(const World& world, const MoveParams& params, Vec3 from, double most = 20,
                                 double free = 4);

// Where someone set down at `stop` stands: a shuttle's arrival at its
// terminal, a clone at its cloning facility. On the floor there (a floor over
// the terrain when `stop` stands over it, else the ground), spread out a
// little by `slot` so those arriving together don't stand in one another,
// but only on the stop's floor and in its room: a spot behind a wall from the
// stop, in one, or on another floor is passed over (a player's report, 2026-12-29,
// report 354: a clone set down 1.5 m from the middle of Talus's Imperial
// Outpost's cloning facility stood inside the wall between two of its rooms).
// None clear: the stop itself. And should a body at the stop itself be in a
// wall (a facility placed in one), the nearest spot within 8 m it stands on
// and walks on from (unstuck_spot) stands for it.
Vec3 set_down_spot(const World& world, const MoveParams& params, Vec3 stop, uint32_t slot);

} // namespace swbfo::core
