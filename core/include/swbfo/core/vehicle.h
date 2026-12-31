#pragma once

#include <array>
#include <filesystem>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "swbfo/core/loadout.h"
#include "swbfo/core/movement.h"
#include "swbfo/core/vec3.h"

namespace swbfo::core {

// m a flyer may climb over the ground in the open world (docs/CITY_BATTLES.md,
// Part 3: proposal).
inline constexpr double open_world_flight_ceiling = 1500;
// m/s a flyer stopped dead (into the ground or a wall) must have been going
// to be hurt: a tenth of its health for each 10 m/s over it (ASSUMPTION),
// so from 110 m/s a crash is its end (server_vehicles.cpp).
inline constexpr double flyer_crash_speed = 10;

struct Battlefield;
class World;

// How a vehicle moves: hovering over the ground (speeder bikes, hover
// tanks) or walking on it (AT-STs).
// A turret stays where it stands and turns to its gunner's look; a flyer
// (the snowspeeder) takes off and flies where its pilot looks.
enum class VehicleKind : uint8_t { hover, walker, turret, flyer };

// A Battlefront vehicle (written by `bf2tool export-vehicle` from its class):
// its handling, body, health and the pilot's weapons.
// A gunner's seat (a later FlyerSection or WalkerSection: the hover tank's
// TURRET1): where its guns fire from and how far they turn from the
// vehicle's heading, as the pilot's do, and its guns.
struct VehicleSeat {
    std::string name;
    Vec3 eye{0, 1, 0};
    double yaw_min = -std::numbers::pi, yaw_max = std::numbers::pi;
    double pitch_min = -0.5, pitch_max = 0.5;
    Loadout loadout;
    // Where its guns' shots leave the model, by weapon slot (as the pilot's
    // VehicleClass::fire_points).
    std::array<std::vector<std::string>, hand_slots> fire_points;
    // Its turret on the model (lowercase node names; "" none): the node that
    // turns with the gunner's aim, and the one that tilts with it.
    std::string turret_node, pitch_node;
    // A tow cable (Stage 11; TowCable = <lock range m> <lock time s>, the
    // snowspeeder's rear gun, Battlefront's towcableweapon): its shot
    // harpoons an enemy AT-AT within the lock range, and the pilot wraps
    // its legs by circling it (see tow_wraps_to_trip). 0: an ordinary seat.
    double tow_lock_range = 0, tow_lock_time = 0;
};

// The tow cable (Stage 11, as Battlefront I's Hoth played it; ASSUMPTION:
// Battlefront II's files keep the weapon, not the rule): full turns a
// snowspeeder must circle a harpooned AT-AT to trip it, the longest the
// cable reaches before it snaps (m), and how long a cable holds at most (s).
inline constexpr double tow_wraps_to_trip = 3.0;
inline constexpr double tow_max_length = 110.0;
inline constexpr double tow_max_time = 40.0;
// Whether a vehicle class is one a tow cable can trip (Battlefront's AT-AT).
bool towable(const struct VehicleClass& vehicle);

struct VehicleClass {
    std::string name;   // its Battlefront class, e.g. "imp_hover_speederbike"
    std::string label;  // e.g. "Speederbike"
    std::filesystem::path model;  // its glTF, next to its file
    VehicleKind kind = VehicleKind::hover;
    double max_health = 1000;
    // Hover: speeds (ForwardSpeed, ReverseSpeed, StrafeSpeed; BoostSpeed
    // while boosting, which drains energy: EnergyBoostDrain a second,
    // EnergyAutoRestore back), how fast it gets there (Acceleration,
    // BoostAcceleration), slows with nothing pressed (Deceleration) and
    // stops sliding sideways (Traction), all m/s and m/s^2. Walkers:
    // MaxSpeed forward, MaxStrafeSpeed back and sideways.
    double forward_speed = 20;
    double reverse_speed = 6;
    double strafe_speed = 3;
    double boost_speed = 0;
    double acceleration = 20;
    double boost_acceleration = 0;
    double deceleration = 20;
    double traction = 20;
    double energy_restore = 15;
    double energy_boost_drain = 20;
    // Radians a second it turns toward where its pilot looks (TurnRate;
    // a walker's MaxTurnSpeed). ASSUMPTION: TurnRate is radians a second.
    double turn_rate = 1.5;
    double altitude = 1;  // SetAltitude: how high a hover vehicle rides over the ground, m
    double gravity_scale = 1;  // GravityScale: how fast it falls off a ledge
    // FollowGround: drawn pitched and rolled with the ground under it, as
    // Galaxies' speeders ride (the client's look only: its box, guns and
    // handling stay level, as the server has them).
    bool follow_ground = false;
    // Its body (the box round its collision, its model's space: +z
    // forward), for walls and hits.
    Vec3 bounds_min{-0.6, 0, -1.2};
    Vec3 bounds_max{0.6, 1.4, 1.2};
    // A flyer landed, as it's drawn then (LandedBounds; none: its Bounds):
    // its landed pose's box, where that isn't its flying one (admin report
    // 375: the droid starfighter stands on its folded wings, its body 5 m up;
    // a Galaxies B-wing's wing lies flat, shut). Its hits, the reach to get
    // in, where its pilot gets out, its landing points and its landed height
    // (box(landed)).
    Vec3 landed_min{-0.6, 0, -1.2};
    Vec3 landed_max{0.6, 1.4, 1.2};
    bool has_landed_box = false;
    // Its box: landed (a flyer on the ground) or as it flies, drives or stands.
    std::pair<Vec3, Vec3> box(bool landed) const {
        return landed && has_landed_box ? std::pair{landed_min, landed_max} : std::pair{bounds_min, bounds_max};
    }
    // A flyer landed, solid to players on foot (LandedSolid, a line each: lo
    // x y z, hi x y z, its model's space; none: its landed box whole): boxes
    // round what's drawn of its landed pose low enough to walk into, column
    // by column (landed_solids_of), so a body walks under a belly standing
    // high on legs (the droid starfighter's, 5 m up on its folded wings) and
    // is stopped by the legs (the owner, 2026-12-30: "yes, landed ships
    // should block players").
    std::vector<std::pair<Vec3, Vec3>> landed_solids;
    // A ground vehicle (hover, walker, turret), solid to players on foot
    // outside towns (Solid, a line each, as LandedSolid; none: a turret isn't, the others
    // are their Bounds whole): boxes round what's drawn of it, as
    // landed_solids_of makes them, so a body walks under an AT-AT's belly
    // and is stopped by its legs; a walker's round where its legs go in any
    // step of its clips (bf2tool export-vehicle 16), not one pose (the owner,
    // 2026-12-30: "lets handle speedersm tanks walkers bots and creatures
    // then").
    std::vector<std::pair<Vec3, Vec3>> solids;
    double step_up = 0.6;  // m: the highest ledge it goes up (StepUp; else from its altitude or height)
    // m: the step its body has against walls (resolve_walls): its altitude's
    // step, whatever StepUp says. A wall stops a body only between its feet
    // and its height less its step, so a StepUp near its height (the swoop's
    // 1.3 m on its 1.1 m hull) let it through every wall (bug report 83).
    // Negative: its step_up (walls_step()).
    double wall_step = -1;
    double walls_step() const { return wall_step >= 0 ? wall_step : step_up; }
    // Where its guns fire from (EyePointOffset over its middle) and how far
    // they turn from straight ahead (YawLimits, PitchLimits: degrees as the
    // file has them, radians here; a turret hung from a ceiling's pitch
    // limits run the other way in its file, and are turned round to these,
    // up positive: bug report 223).
    Vec3 eye{0, 1, 0};
    double yaw_min = -0.26, yaw_max = 0.26;
    double pitch_min = -0.1, pitch_max = 0.1;
    // The third-person camera: TrackCenter, the point it looks over, behind
    // and above (its model's space).
    Vec3 track_center{0, 2.5, -6};
    Vec3 track_offset;  // TrackOffset: the chase camera further back (z) from TrackCenter
    // The pilot's weapons, as a loadout's primary and sidearm.
    Loadout loadout;
    // Where each of the pilot's guns' shots leave the model, by weapon slot
    // (bug report 265: a [weapon]'s FirePoints, bf2tool's from Battlefront
    // II's aimers and barrels): lowercase hardpoint names, a shot from the
    // next in turn (Shot::muzzle). Only drawn: the server fires from the
    // eye, and the client draws the bolt from there onto its path. Empty:
    // the client looks for the model's hp_fire points itself.
    std::array<std::vector<std::string>, hand_slots> fire_points;
    // Gunners' seats ([seat]s, their [weapon]s marked Seat = 1, 2, ...).
    std::vector<VehicleSeat> seats;
    // Destroyed: its explosion (whoever's near takes it), and its look.
    double explosion_damage = 0, explosion_inner = 0, explosion_outer = 0;
    std::string explosion_effect;
    // Its end as it's drawn (the client's; bf2tool export-vehicle): the
    // sound it dies with (DeathSound; else ExplosionSound, its explosion's),
    // where its explosion goes off (ExplosionOffset, its model's space; none:
    // its middle), a walker's last explosion as its fall (death01) ends
    // (FinalExplosion*: where, in its model's space as it lies), the wreck
    // left standing (DestroyedModel: a turret's), and the chunks it flies
    // apart into ([chunk]s). A Galaxies vehicle plays a client effect instead
    // (SwgExplosion), and badly hurt another now and then (SwgDamageEffect).
    std::string death_sound, explosion_sound;
    std::optional<Vec3> explosion_offset;
    // How its explosion shakes the view of whoever's near (ExplosionShake:
    // Battlefront's Shake, ShakeLength in s, ShakeRadius in m; none: 0).
    double explosion_shake = 0, explosion_shake_length = 0, explosion_shake_radius = 0;
    std::string final_explosion_effect, final_explosion_sound;
    Vec3 final_explosion_offset;
    std::filesystem::path destroyed_model;  // empty: none
    struct Chunk {
        std::filesystem::path model;  // in its model's space, where it sits on the vehicle
        double speed = 5;             // m/s (ChunkSpeed; ASSUMPTION when none: 5)
        double up_factor = 1;         // how much of its throw is upward (ChunkUpFactor; ASSUMPTION when none: 1)
        Vec3 omega;                   // spin, radians a second about its x, y, z (ChunkOmega)
        std::string trail;            // smoke as it flies
        std::string terrain_effect;   // the burst as it lands
        std::string smoke;            // smoke where it lies, from smoke_at (its own space)
        Vec3 smoke_at;
        // Its explosion's own debris ([debris]: Battlefront's shared
        // com_mediumchunk1, thrown from its middle), not a piece of it.
        bool debris = false;
    };
    std::vector<Chunk> chunks;
    std::string swg_explosion, swg_damage_effect;
    std::string engine_sound;
    double stride_speed = 0;  // a walker's steps' own pace (m/s), to play them at its speed
    // Where a rider on an open vehicle (a speeder bike) is put, in its
    // model's space (RiderSeat): with a rider pose, its origin (Battlefront's
    // PilotPosition hardpoint; the pose lifts them to the seat); crouched,
    // their feet (ASSUMPTION for a class that names neither).
    Vec3 rider_seat{0, -0.5, -0.25};
    // A flyer: its speeds in the air (MinSpeed .. MaxSpeed, BoostSpeed on
    // energy), how fast it pitches (PitchRate, radians a second), and its
    // takeoff and landing: off the ground to TakeoffHeight in TakeoffTime,
    // down to LandedHeight from below LandingSpeed.
    double min_speed = 15, max_speed = 55;
    double pitch_rate = 1.2;
    double takeoff_height = 2.5, takeoff_time = 1, landed_height = 0.5, landing_speed = 5;
    std::string map_texture, health_texture;
    // How it looks hurt and moving: each damage effect while its health is
    // between start and stop percent, at `at` (its model's space; [damage]s),
    // and a hover vehicle's wake (WakeEffect).
    struct DamageEffect {
        std::string effect;
        double start = 100, stop = 0;
        Vec3 at;
    };
    std::vector<DamageEffect> damage_effects;
    // Its wheels and treads ([wheel]s; drawing only): Battlefront II scrolls
    // the texture of what a model node draws, its coordinates moving each
    // second by veloc_to_u/v times the vehicle's speed ahead (m/s, negative
    // backing up) plus omega_to_u/v times its turn (radians a second,
    // positive to the left). The client scrolls the node's own mesh, else the
    // surfaces with one of `materials` (the snail tank's treads are in its
    // skinned body). An export from before them has none.
    struct Wheel {
        std::string node;
        std::vector<std::string> materials;
        double veloc_to_u = 0, veloc_to_v = 0, omega_to_u = 0, omega_to_v = 0;
    };
    std::vector<Wheel> wheels;
    // Visual effects & transport properties
    std::string wake_effect;
    std::string contrail_effect;
    // A starfighter's engines' glow (Battlefront's ThrustEffect, one per
    // engine): the effect, where (its model's space), and how big from its
    // least speed to boosting.
    struct Thrust {
        std::string effect;
        Vec3 at;
        double min_scale = 1, max_scale = 1;
    };
    std::vector<Thrust> thrusts;
    // Its contrails (Battlefront's ContrailEffect, thin and thick ones at
    // each wingtip): the effect, where (its model's space), the least speed
    // it shows from (of its boosted speed) and how big from there to
    // boosting.
    struct Contrail {
        std::string effect;
        Vec3 at;
        double min_speed = 0, min_scale = 1, max_scale = 1;
    };
    std::vector<Contrail> contrails;
    // Its boost sounds (Battlefront's BoostSound, a starfighter's engine
    // shifting): each plays as its speed (of its boosted speed) passes `at`,
    // going up (`up`) or down: the highest going up as it boosts.
    struct BoostSound {
        std::string sound;
        double at = 0;
        bool up = true;
    };
    std::vector<BoostSound> boost_sounds;
    bool is_transport = false;
    std::vector<Vec3> spawn_points;  // local offsets in game space (commandflyer mobile spawns)
    // A walker's footfalls: the sound and the effect as each foot lands.
    std::string step_sound, stomp_effect;
    // How its rider sits on an open vehicle: a soldier clip held at its first
    // frame ("" crouched).
    std::string rider_pose;
    // Its rider sits in the open, to be shot off it (ExposedRider = yes/no;
    // by default: a turret's gunner, and the rider of a hover vehicle or
    // walker small enough not to close round them: a bike, a STAP, a
    // tauntaun, a dewback, a landspeeder; never a flyer's pilot or a tank's).
    bool exposed_rider = false;
    // A ship's shield (docs/SHIPS.md: a Shipwright's Shield part; derived
    // classes only, Battlefront's have none): it takes damage before the
    // hull, and grows back `shield_recharge` a second once the ship has gone
    // `shield_delay` s unhurt.
    double max_shield = 0, shield_recharge = 0, shield_delay = 4;

    double radius() const;  // for walls: half its width
    double height() const { return bounds_max.y; }
};

// Reads a vehicle file. Throws std::runtime_error if it can't be read.
// Every class file (*.ini) in `dir`, by file name (the world's vehicles:
// game/vehicles/). Server and clients load the same, so indices agree.
std::vector<VehicleClass> load_vehicle_classes(const std::filesystem::path& dir);
VehicleClass load_vehicle_class(const std::filesystem::path& path);

// One tick of a vehicle under its pilot's input: it turns toward the
// input's yaw, speeds along its heading, hovers over the ground or walks on
// it. Its state's yaw is its heading; pitch is the input's. Like
// simulate_move, deterministic. `speed` scales its speeds and `boost_drain`
// the energy its boost burns (its driver's vehicle_speed, vehicle_boost_drain).
void simulate_vehicle(MoveState& state, const MoveInput& input, const World& world, const VehicleClass& vehicle,
                      double dt, const Battlefield* field = nullptr, double speed = 1.0, double boost_drain = 1.0);
// One tick of a flyer no one pilots, in the air over a planet: a flyer
// never slows under its MinSpeed, so left to simulate_vehicle it flew on
// (a ship got out of in the open world cruised off). It slows, falls
// (gravity, at most empty_flyer_fall m/s), comes down the last
// empty_flyer_settle m at its landing speed and settles, landed.
inline constexpr double empty_flyer_fall = 30.0;
inline constexpr double empty_flyer_settle = 15.0;
void settle_empty_flyer(MoveState& state, const World& world, const VehicleClass& vehicle, double dt);

// A flyer landed over a planet lies with the ground under it (bug report
// 323: a Z-95 sat level on a dune, its downhill side in the air and its
// uphill wing in the sand), its yaw its own: pitched and banked to the
// ground under its landing points (landed_contacts: its box's nose, tail,
// left and right at its lowest point, and its middle), at most
// max_landed_tilt from level, and set down so none of them is under the
// ground (on ground steeper than that, its lowest on the highest). Over
// the terrain, the terrain's heights there (ground rising or falling away
// more steeply than 40 degrees from under it is a wall or a drop, not
// ground to lie on: by a mesa's face it sits as it always did); on a floor
// (a pad's, a deck's, a building's) or water, level, unless that floor
// slopes. Out in space,
// always level. simulate_flyer brings a landed flyer to it at
// landed_tilt_rate, comes down to it as it lands and levels from it as it
// takes off; set_landed puts one there at once (a ship summoned or given at
// a spawn).
inline constexpr double max_landed_tilt = 25 * std::numbers::pi / 180;
inline constexpr double landed_tilt_rate = 1.2;  // radians a second
struct LandedRest {
    double y = 0;               // its origin's height
    double pitch = 0, roll = 0; // nose up; banked, positive its left side up (as MoveState::roll)
};
LandedRest landed_rest(const World& world, const VehicleClass& vehicle, Vec3 position, double yaw);
// Its height lying at `pitch` and `roll` there: none of its landing points
// under the ground.
double landed_rest_y(const World& world, const VehicleClass& vehicle, Vec3 position, double yaw, double pitch,
                     double roll);
std::array<Vec3, 5> landed_contacts(const VehicleClass& vehicle);
// A flyer just set down with its origin at its landed height over the
// floor under it (position.y = floor + landed_height), as a spawn or a
// summon puts one: lying at rest there at once. Other kinds: unchanged.
void set_landed(MoveState& state, const World& world, const VehicleClass& vehicle);

// Where its guns aim for an input: the input's yaw and pitch, within their
// limits round its heading.
std::pair<double, double> vehicle_aim(const MoveState& state, const MoveInput& input, const VehicleClass& vehicle);
// Where its guns fire from, in the world.
Vec3 vehicle_muzzle(const MoveState& state, const VehicleClass& vehicle);
// An automated turret's scatter (a capital ship's or a hangar's unmanned
// gun, server_vehicles.cpp): the most its shot goes off its aim, in yaw and in
// pitch each, radians, at a mark `distance` m off with a reach of
// `max_range`: a few degrees, 60% of it up close.
double auto_turret_spread(double distance, double max_range);
// A gunner's: `state` is the gunner's (riding: the vehicle's place and
// heading), `seat` 1 for the first gunner's seat. Out of range: the pilot's.
const VehicleSeat* vehicle_seat(const VehicleClass& vehicle, int seat);
std::pair<double, double> seat_aim(const MoveState& state, const MoveInput& input, const VehicleSeat& seat);
Vec3 seat_muzzle(const MoveState& state, const VehicleSeat& seat);
// A point in the vehicle's model space (+z forward), in the world, for a
// vehicle at `position` facing `yaw`.
Vec3 vehicle_to_world(Vec3 position, double yaw, Vec3 local);
// The same for a vehicle tilted as a flyer's drawn: nose up `pitch`,
// banked `roll` (Godot's YXZ order, as the client turns its model).
Vec3 vehicle_to_world(Vec3 position, double yaw, double pitch, double roll, Vec3 local);
// Where along the segment a..b (0..1) it first enters the vehicle's box,
// if it does (the box tilted as a flyer's is drawn: nose up `pitch`, banked
// `roll`; a flyer on the ground, `landed`, its landed box: VehicleClass::box).
std::optional<double> segment_hits_vehicle(Vec3 a, Vec3 b, Vec3 position, double yaw, const VehicleClass& vehicle,
                                           double pitch = 0, double roll = 0, bool landed = false);
// How far a point is from the vehicle's box (0 inside), tilted by `pitch`
// and `roll` as segment_hits_vehicle's (a flyer landed on a slope), landed
// as its.
double distance_to_vehicle(Vec3 point, Vec3 position, double yaw, const VehicleClass& vehicle, double pitch = 0,
                           double roll = 0, bool landed = false);
// Whether a vehicle in `state` takes its landed box: a flyer on the ground.
bool landed_box(const VehicleClass& vehicle, const MoveState& state);
// Whether a point is inside the vehicle's box (on its faces counts as out),
// tilted and landed as segment_hits_vehicle's.
bool inside_vehicle(Vec3 point, Vec3 position, double yaw, const VehicleClass& vehicle, double pitch = 0,
                    double roll = 0, bool landed = false);
// Whether a vehicle lets a bolt of `shooter`'s through (follow-up to admin
// report 388): its own, never stopped by it (driving it, at one of its
// `gunners`' seats, or its `owner`, who called it), nor by one someone of
// their group drives or called (`group`: the entities of the shooter's
// group, them among them or not). Server and client alike.
bool vehicle_lets_bolt_by(uint32_t shooter, uint32_t driver, uint32_t owner, std::span<const uint32_t> gunners,
                          std::span<const uint32_t> group = {});

// A landed flyer (VehicleClass::landed_solids) at `position` turned `yaw`,
// as MoveBlockers for a player on foot at `body_at` (none if it's no flyer, or
// its solids are all more than `margin` from them): each of its solids, else
// its landed box. Not turned by its pitch or roll on a slope (its solids
// stand upright). The server (GameServer::vehicle_blockers) and the client
// (GameClient's prediction) both call it on the same ships: grounded and not
// destroyed (add_vehicle_blockers).
inline constexpr double landed_blocker_margin = 3;  // m: past a body's reach in a tick
void add_landed_blockers(const VehicleClass& vehicle, Vec3 position, double yaw, Vec3 body_at,
                         std::vector<MoveBlocker>& out, double margin = landed_blocker_margin);
// A landed flyer's solids (LandedSolid) from the triangles drawn of its
// landed pose (model space; the exporters', bf2tool export-vehicle and
// swgtool export-ships): the columns of a grid over them, each from the
// lowest to the highest point drawn in it, those that reach from under 3 m
// over its lowest point to over 0.3 m above it (lower: stepped over;
// higher: walked under), joined into boxes of columns starting at about the
// same height (under 1.5 m, a wall to anyone on the ground, all one; over,
// 0.75 m bands). The finest grid (0.5 m) that gives `most` boxes or fewer,
// up to 2 m (a Battlefront starfighter's are 10 to 25 boxes at 0.5 m, the
// LAAT's 51; Galaxies' YT-1300 81 at 1 m).
std::vector<std::pair<Vec3, Vec3>> landed_solids_of(std::span<const std::array<Vec3, 3>> triangles,
                                                    size_t most = 96);
// Any vehicle (at `position` turned `yaw`, going at `velocity`) solid to a
// player on foot at `body_at`, as MoveBlockers tagged with its speed
// (MoveBlocker::vx, vz): a flyer only grounded (add_landed_blockers); a
// hover vehicle, walker or turret always, its Solid boxes (else a hover
// vehicle's or walker's Bounds whole; a turret's none). None more than
// `margin` off. The server (GameServer::vehicle_blockers) and the client
// (GameClient's prediction) call it on the same vehicles, alive, for a
// player where vehicles_block_at says they're solid (the owner, 2026-12-30:
// "lets handle speedersm tanks walkers bots and creatures then"). Who rides
// one is never on foot, so never stopped by it.
void add_vehicle_blockers(const VehicleClass& vehicle, Vec3 position, double yaw, Vec3 velocity, bool grounded,
                          Vec3 body_at, std::vector<MoveBlocker>& out, double margin = landed_blocker_margin);

// A circle on the ground (game space, its y unused): a town's limits, a
// player city's, a city battle's area.
struct GroundCircle {
    Vec3 center;
    double radius = 0;
    bool contains(Vec3 p) const {
        const double dx = p.x - center.x, dz = p.z - center.z;
        return dx * dx + dz * dz <= radius * radius;
    }
};
// Whether vehicles are solid to a player on foot at `at` (their blockers,
// and the shove of one on the move): outside towns only (the owner,
// 2026-12-30: "maybe we disable speeder/ship collision for other players in
// cities so no blocking"). Not inside any of `towns` (a planet's towns, as
// its hub files give them, and its players' cities), unless `battle` (a
// city battle's area while it's on, not ended) takes it in: a battlefield.
// The open world beyond them, queued matches (no towns) and city battles,
// always. The server (GameServer::vehicles_block) and the client
// (GameClient's prediction) ask it with the same circles. Bots, NPCs,
// creatures and companions walk through vehicles anywhere ("we cant do full
// bot collision it will go pporly i think").
bool vehicles_block_at(Vec3 at, std::span<const GroundCircle> towns, const GroundCircle* battle = nullptr);

// Where a rider getting out of a vehicle (at `state`: its place and heading)
// stands, feet: beside it on its left, else its right, behind it or ahead of
// it, the first a body of `body`'s size can walk straight out to and stand
// in, on ground about as high as what the vehicle's on (at most
// exit_climb up, exit_drop down); with none of them, where the vehicle is,
// on that ground. Never on something over that level: a roof's eaves over
// the street beside a speeder were in reach, so a rider getting off it by
// Mos Eisley's starport was put on its roof (bug report 215). Over nothing
// at all (in space), beside it, as it always was. A flyer landed tilted on
// a slope: about as high as the slope it lies on is there.
inline constexpr double exit_climb = 1.0;
inline constexpr double exit_drop = 2.0;
Vec3 vehicle_exit(const World& world, const MoveState& state, const VehicleClass& vehicle, const MoveParams& body);

} // namespace swbfo::core
