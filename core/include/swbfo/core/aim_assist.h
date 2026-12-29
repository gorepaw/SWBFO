#pragma once

// A starfighter's aim assist for its guns (docs/WEAPONS.md, Space
// targeting), wherever it flies: a space battle, a ground battle's or a city
// battle's skies (the owner, 2026-12-29: "give starfighters the same assist
// wherever, but make sure that assist doesnt apply to anything on the
// ground"). Only at a craft in the air (airborne_craft): never anyone or
// anything on the ground. Battlefront II's lasers auto-aim: a weapon's AutoAimSize
// scales how far off a target its shot may be aimed and still be sent at
// it. Ours sends it where the target will be when the bolt gets there (the
// user's choice, 2026-12-07: Battlefront's own lead is unknown). The client
// picks the ship its guns hold (MoveInput::assist), so its own shots are
// drawn bent; the server checks the pick against where the shooter saw the
// ship and bends the real shot.

#include <cstdint>
#include <optional>
#include <span>

#include "swbfo/core/vec3.h"

namespace swbfo::core {

struct VehicleClass;

// ASSUMPTIONS: a weapon without AutoAimSize has 1 (most of Battlefront's
// that set it do; its chainguns 0.1); a ship is held while the guns' aim
// passes within `radius x AutoAimSize` of its middle, or of where a bolt
// would meet it, plus the reticle's own size (`assist_reticle_degrees`
// times AutoAimSize: Battlefront's reticle turns red with any of it over
// the ship).
inline constexpr double default_auto_aim_size = 1.0;
inline constexpr double assist_reticle_degrees = 1.0;
// The server's allowance over the client's pick: what it rewinds to isn't
// quite what was drawn.
inline constexpr double assist_server_slack = 1.5;

// A ship that may be assisted onto: its id, its middle, its velocity and
// the radius round its middle (vehicle_radius).
struct AssistTarget {
    uint32_t id = 0;
    Vec3 at;
    Vec3 velocity;
    double radius = 1;
};

// What a starfighter's aim assist, target lock and missile lock may pick: a
// flyer in the air. Not a landed or parked one, and nothing else: no ground
// vehicle, walker, turret, soldier, creature or building (the owner,
// 2026-12-29: "otherwise everyone on the ground will get shredded").
bool airborne_craft(const VehicleClass& vehicle, bool grounded);

// A vehicle class's middle (above its origin) and its radius round it: half
// its bounds' diagonal.
Vec3 vehicle_middle(const VehicleClass& vehicle);
double vehicle_radius(const VehicleClass& vehicle);

// The way to fire a bolt at `speed` m/s from `muzzle` to meet a target now
// at `at` moving at `velocity`, falling `gravity` m/s/s (raised by what it
// falls by then); nullopt if it can't catch it.
std::optional<Vec3> lead_direction(Vec3 muzzle, Vec3 at, Vec3 velocity, double speed, double gravity = 0);

// Whether guns at `muzzle` aimed `aim` (unit) hold `target` for a weapon of
// `auto_aim_size` firing bolts at `speed`, out to `reach` m: their aim
// passes near enough its middle, or where a bolt would meet it. `slack`
// widens it (the server's).
bool assist_holds(Vec3 muzzle, Vec3 aim, const AssistTarget& target, double auto_aim_size, double speed,
                  double reach, double slack = 1.0);

// Of `targets`, the one the guns hold, nearest their aim; `prefer` (the
// locked target) first if they hold it. 0: none.
uint32_t pick_assist(Vec3 muzzle, Vec3 aim, std::span<const AssistTarget> targets, double auto_aim_size,
                     double speed, double reach, uint32_t prefer = 0);

} // namespace swbfo::core
