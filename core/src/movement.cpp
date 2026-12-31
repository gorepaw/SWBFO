#include "swbfo/core/movement.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <utility>
#include <vector>

#include "swbfo/core/world.h"

namespace swbfo::core {

int8_t quantize_axis(double value) {
    return int8_t(std::lround(std::clamp(value, -1.0, 1.0) * 127));
}

MoveInput held_still(MoveInput input) {
    input.forward = 0;
    input.right = 0;
    input.buttons = 0;
    input.aiming = false;
    return input;
}

bool blocker_walls(const MoveBlocker& b, double feet, const MoveParams& params) {
    return b.top > feet + params.step_up && b.bottom < feet + params.height;
}

namespace {

// Moves horizontal velocity toward a target by at most `step`.
Vec3 approach(Vec3 velocity, Vec3 target, double step) {
    const Vec3 delta{target.x - velocity.x, 0, target.z - velocity.z};
    const double distance = delta.length();
    if (distance <= step || distance == 0) {
        return {target.x, velocity.y, target.z};
    }
    return {velocity.x + delta.x * (step / distance), velocity.y, velocity.z + delta.z * (step / distance)};
}

// A point in a blocker's own space (along its x, along its z, from its middle).
std::pair<double, double> blocker_local(const MoveBlocker& b, double x, double z) {
    const double dx = x - b.x, dz = z - b.z;
    return {dx * b.cos_yaw - dz * b.sin_yaw, dx * b.sin_yaw + dz * b.cos_yaw};
}

// MoveParams::blockers (landed ships): the body, moved from `from` to
// `position`, out of those it walks into, sliding along them (the velocity
// into one taken away), as resolve_walls does with walls. Out the side it
// came in by; already against one, its nearest side. Its middle inside one at
// `from` (a ship came down on it, or was summoned onto it): none stop it
// till it's out (never shut in).
Vec3 push_out_of_blockers(Vec3 from, Vec3 position, Vec3& velocity, const MoveParams& params) {
    for (const MoveBlocker& b : params.blockers) {
        if (!blocker_walls(b, from.y, params)) continue;
        const auto [fx, fz] = blocker_local(b, from.x, from.z);
        if (std::abs(fx) < b.half_x && std::abs(fz) < b.half_z) return position;
    }
    for (int pass = 0; pass < 2; ++pass) {
        for (const MoveBlocker& b : params.blockers) {
            if (!blocker_walls(b, from.y, params)) continue;
            const double hx = b.half_x + params.radius, hz = b.half_z + params.radius;
            auto [px, pz] = blocker_local(b, position.x, position.z);
            if (std::abs(px) >= hx || std::abs(pz) >= hz) continue;
            const auto [fx, fz] = blocker_local(b, from.x, from.z);
            const double over_x = std::abs(fx) - hx, over_z = std::abs(fz) - hz;  // >= 0: it was outside that way
            bool along_x;  // out along its x (else its z)
            if (over_x >= 0 || over_z >= 0) {
                // The side it crossed last.
                const double mx = std::abs(px - fx), mz = std::abs(pz - fz);
                const double tx = over_x >= 0 ? (mx > 0 ? over_x / mx : 0.0) : -1.0;
                const double tz = over_z >= 0 ? (mz > 0 ? over_z / mz : 0.0) : -1.0;
                along_x = tx >= tz;
            } else {
                along_x = hx - std::abs(px) <= hz - std::abs(pz);
            }
            // Its local velocity, the part into the box taken away.
            double vx = velocity.x * b.cos_yaw - velocity.z * b.sin_yaw;
            double vz = velocity.x * b.sin_yaw + velocity.z * b.cos_yaw;
            if (along_x) {
                const double side = (over_x >= 0 ? fx : px) < 0 ? -1.0 : 1.0;
                px = side * hx;
                if (vx * side < 0) vx = 0;
            } else {
                const double side = (over_z >= 0 ? fz : pz) < 0 ? -1.0 : 1.0;
                pz = side * hz;
                if (vz * side < 0) vz = 0;
            }
            position.x = b.x + px * b.cos_yaw + pz * b.sin_yaw;
            position.z = b.z - px * b.sin_yaw + pz * b.cos_yaw;
            velocity.x = vx * b.cos_yaw + vz * b.sin_yaw;
            velocity.z = -vx * b.sin_yaw + vz * b.cos_yaw;
        }
    }
    return position;
}

} // namespace

Vec3 shove_out_of_blockers(const World& world, Vec3 at, std::span<const MoveBlocker> blockers,
                           const MoveParams& body, std::span<const uint64_t> locked) {
    constexpr double clear = 0.05;  // m past a blocker's edge (and a body's radius off it)
    for (int pass = 0; pass < 2; ++pass) {
        bool moved = false;
        for (const MoveBlocker& b : blockers) {
            if (!blocker_walls(b, at.y, body)) continue;
            const double hx = b.half_x + body.radius, hz = b.half_z + body.radius;
            const auto [px, pz] = blocker_local(b, at.x, at.z);
            if (std::abs(px) >= hx || std::abs(pz) >= hz) continue;
            // Its four ways out (local: along x or z, to the + or - side),
            // and how far each is.
            struct Way {
                double lx, lz, far;
            };
            Way ways[4] = {{hx + clear, pz, hx - px}, {-hx - clear, pz, hx + px},
                           {px, hz + clear, hz - pz}, {px, -hz - clear, hz + pz}};
            // The way it goes (local): aside of it (the side the body's on)
            // first, then behind it, then its far side; never ahead.
            const double vx = b.vx * b.cos_yaw - b.vz * b.sin_yaw, vz = b.vx * b.sin_yaw + b.vz * b.cos_yaw;
            int order[4] = {0, 1, 2, 3};
            int count = 4;
            if (std::hypot(vx, vz) > 0.3) {
                const bool along_z = std::abs(vz) >= std::abs(vx);  // (moving along its z: aside is along its x)
                const int side_plus = along_z ? 0 : 2, side_minus = along_z ? 1 : 3;
                const int ahead = along_z ? (vz > 0 ? 2 : 3) : (vx > 0 ? 0 : 1);
                const int behind = ahead ^ 1;
                const bool plus_side = along_z ? px >= 0 : pz >= 0;
                order[0] = plus_side ? side_plus : side_minus;
                order[1] = behind;
                order[2] = plus_side ? side_minus : side_plus;
                count = 3;
            } else {
                std::sort(order, order + 4, [&](int a, int c) { return ways[a].far < ways[c].far; });
            }
            for (int k = 0; k < count; ++k) {
                const Way& w = ways[order[k]];
                Vec3 to{b.x + w.lx * b.cos_yaw + w.lz * b.sin_yaw, at.y, b.z - w.lx * b.sin_yaw + w.lz * b.cos_yaw};
                to = world.clamp(to);
                Vec3 velocity{};
                const Vec3 got = world.resolve_walls(at, to, body.radius, body.height, body.step_up, velocity,
                                                     blocks_characters, locked);
                if (std::hypot(got.x - to.x, got.z - to.z) > 0.01) continue;  // (a wall in the way)
                const World::Ground ground = world.support_at(to.x, to.z, at.y, body.step_up);
                if (world.under_ground(to.x, to.z, ground)) continue;
                at.x = to.x;
                at.z = to.z;
                moved = true;
                break;
            }
        }
        if (!moved) break;
    }
    return at;
}

MoveState simulate_move(const MoveState& state, const MoveInput& input, const World& world, const MoveParams& params,
                        double dt) {
    MoveState next = state;
    next.yaw = input.yaw;
    next.pitch = input.pitch;

    // Wished direction in the input's frame: forward is -Z rotated by yaw.
    const double s = std::sin(double(input.yaw));
    const double c = std::cos(double(input.yaw));
    const Vec3 forward{-s, 0, -c};
    const Vec3 right{c, 0, -s};
    double f = input.forward / 127.0;
    double r = input.right / 127.0;
    if (const double stick = std::hypot(f, r); stick > 1) {
        f /= stick;
        r /= stick;
    }

    // Swimming: feet at deep water's swim floor.
    const std::optional<double> swim_floor =
        world.swim_floor_at(state.position.x, state.position.z, state.position.y);
    const bool swimming = swim_floor && state.position.y <= *swim_floor + 0.05;

    // Stagger and melee block/parry timers.
    next.stagger = float(std::max(0.0, double(state.stagger) - dt));
    next.parry_window = float(std::max(0.0, double(state.parry_window) - dt));

    const bool wants_block = input.held(MoveInput::block) && !state.rolling() && next.stagger <= 0;
    const bool can_block = wants_block && (state.blocking ? state.energy > 0 : state.energy >= 8.0);

    // Sprinting (forward only) drains energy; blocking drains energy; otherwise
    // energy comes back, faster at rest.
    const bool wants_sprint = input.held(MoveInput::sprint) && f > 0 && next.stagger <= 0 && !can_block && !swimming;
    next.sprinting = wants_sprint && state.energy > 0 &&
                     (state.sprinting || state.energy >= params.energy_min_sprint);
    if (can_block) {
        next.blocking = true;
        if (!state.blocking) {
            next.parry_window = float(params.parry_window);
        }
        next.energy = std::max(0.0, state.energy - 8.0 * params.block_cost * dt);
    } else {
        next.blocking = false;
        next.parry_window = 0;
        if (next.sprinting) {
            next.energy = std::max(0.0, state.energy - params.energy_drain_sprint * dt);
        } else {
            const double restore = (f == 0 && r == 0) ? params.energy_restore_idle : params.energy_restore;
            next.energy = std::min(params.max_energy, state.energy + restore * dt);
        }
    }
    next.force = std::clamp(state.force + params.force_regen * dt, 0.0, params.max_force);
    // Crouch: a press standing still crouches or stands up; a press on the
    // move rolls that way, if there's the energy. Sprinting or jumping
    // stands up (a jump from a crouch only stands).
    const bool pressed = input.held(MoveInput::crouch) && !state.crouch_held;
    next.crouch_held = input.held(MoveInput::crouch);
    next.roll = float(std::max(0.0, double(state.roll) - dt));
    next.slide = float(std::max(0.0, double(state.slide) - dt));
    bool jump = input.held(MoveInput::jump) && !state.rolling() && next.stagger <= 0 && !swimming;
    // A perk lets a roll follow a roll at once, in its second half (roll_chain).
    const bool chained = state.rolling() && state.roll <= params.roll_time * 0.5 &&
                         double(state.rolls) < 1 + params.roll_chain;
    if (swimming) {
        next.crouched = false;
        next.slide = 0;
    } else if (pressed && state.grounded && (!state.rolling() || chained) && state.slide <= 0 && next.stagger <= 0) {
        if (params.slide_time > 0 && state.sprinting && f > 0 && state.energy >= params.energy_cost_roll * 0.5) {
            // A slide (a perk's) instead of a roll: on at sprinting speed,
            // crouched, the way it was going, and able to shoot.
            next.slide = float(params.slide_time);
            next.roll_yaw = float(std::atan2(-(forward * f + right * r).x, -(forward * f + right * r).z));
            next.energy = std::max(0.0, next.energy - params.energy_cost_roll * 0.5);
            next.crouched = true;
        } else if (f * f + r * r > 0.09 && state.energy >= params.energy_cost_roll) {
            const Vec3 way = forward * f + right * r;
            next.roll = float(params.roll_time);
            next.roll_yaw = float(std::atan2(-way.x, -way.z));
            next.rolls = uint8_t(state.rolling() ? state.rolls + 1 : 1);
            next.energy = std::max(0.0, next.energy - params.energy_cost_roll);
            next.crouched = false;
            next.blocking = false;
            next.parry_window = 0;
        } else if (!state.rolling()) {
            next.crouched = !state.crouched;
        }
    }
    if (!next.rolling()) {
        next.rolls = 0;
    }
    if (next.slide > 0 && (jump || next.stagger > 0 || !next.grounded)) {
        next.slide = 0;  // a jump (or a stagger, or a drop) ends a slide
    }
    if (next.slide > 0) {
        next.crouched = true;
        next.sprinting = false;
        next.blocking = false;
        next.parry_window = 0;
    } else if (next.crouched && (jump || next.sprinting)) {
        next.crouched = false;
        jump = false;
    }
    if (next.rolling()) {
        next.sprinting = false;
        next.blocking = false;
        next.parry_window = 0;
        jump = false;
    }

    double forward_speed = f > 0 ? params.run_speed : params.strafe_speed;
    double side_speed = params.strafe_speed;
    if (next.stagger > 0) {
        forward_speed *= 0.45;
        side_speed *= 0.45;
    } else if (next.blocking) {
        forward_speed *= 0.60;
        side_speed *= 0.60;
    } else if (next.sprinting) {
        forward_speed *= params.sprint_factor;
        side_speed *= params.sprint_strafe;
    } else if (next.crouched) {
        forward_speed *= f > 0 ? params.crouch_factor : params.crouch_strafe;
        side_speed *= params.crouch_strafe;
    }
    if (swimming) {
        forward_speed *= params.swim_factor;
        side_speed *= params.swim_factor;
    }
    Vec3 target = forward * (f * forward_speed) + right * (r * side_speed);
    if (next.slide > 0 && params.slide_time > 0) {
        // Sliding: from sprinting speed to a crouch's, the way it started.
        const double left = next.slide / params.slide_time;
        const double from = params.run_speed * params.sprint_factor, to = params.run_speed * params.crouch_factor;
        target = Vec3{-std::sin(double(next.roll_yaw)), 0, -std::cos(double(next.roll_yaw))} * (to + (from - to) * left);
    }
    if (next.rolling()) {
        // Rolling: the way it started, slowing; no steering.
        const double left = next.roll / params.roll_time;
        const double speed = params.run_speed * params.roll_speed_factor * (1.0 / 3 + 2.0 / 3 * left);
        target = Vec3{-std::sin(double(next.roll_yaw)), 0, -std::cos(double(next.roll_yaw))} * speed;
    }

    if (state.grounded) {
        // A roll starts at full speed at once.
        const bool began = (next.rolling() && (!state.rolling() || next.rolls != state.rolls)) ||
                           (next.slide > 0 && state.slide <= 0);
        next.velocity = began ? target : approach(state.velocity, target, params.ground_accel * dt);
        next.velocity.y = 0;
        if (jump) {
            next.velocity.y = params.jump_speed;
            next.grounded = false;
        }
    } else {
        next.velocity = approach(state.velocity, target, params.air_accel * dt);
        next.velocity.y -= params.gravity * dt;
    }

    Vec3 position = world.clamp(state.position + next.velocity * dt);
    // Landed ships (MoveParams::blockers) first: the walls after, so it's
    // never pushed through one.
    if (!params.blockers.empty()) position = push_out_of_blockers(state.position, position, next.velocity, params);
    position = world.resolve_walls(state.position, position, params.radius, params.height, params.step_up,
                                   next.velocity, blocks_characters, params.locked_structures);
    // Under a floor too high to step onto and too low to duck under: not
    // into it (unless already under something about head height, inside a
    // root, say: then out).
    const double low = state.position.y + params.step_up, high = state.position.y + params.headroom;
    if ((position.x != state.position.x || position.z != state.position.z) &&
        world.floor_between(position.x, position.z, low, high) &&
        !world.floor_between(state.position.x, state.position.z, low,
                             state.position.y + params.height + params.step_up)) {
        position.x = state.position.x;
        position.z = state.position.z;
        next.velocity.x = next.velocity.z = 0;
    }
    // Over a seam narrower than a body (in Mygeeto's floor), on the floor
    // both sides of it. A lid in the terrain holds it only off the terrain
    // (MoveState::on_floor), never one standing under the ground (on a
    // cave's floor, put there: a spawn's state knows nothing of it).
    const bool lids_hold =
        !state.on_floor &&
        !(state.grounded && state.position.y < world.terrain().height_at(state.position.x, state.position.z) - 0.05);
    constexpr double seam = 0.25;
    World::Ground ground = world.support_at(position.x, position.z, state.position.y, params.step_up, seam, lids_hold);

    // Terrain too steep to walk up: stay put horizontally. (Building floors
    // are walkable by definition; their stairs are ramps.)
    const double min_normal_y = std::cos(params.max_slope_degrees * std::numbers::pi / 180);
    // Into a rise of the terrain more than a step over this step's start
    // (fast, or falling onto a hillside): onto it if it's walkable, else
    // stay put horizontally; never under it (bug report 30).
    if (const auto rise = world.terrain_rise(state.position, position.x, position.z,
                                             state.position.y + params.step_up, lids_hold);
        rise && rise->height > ground.height) {
        if (rise->normal.y >= min_normal_y) {
            ground = *rise;
        } else {
            position.x = state.position.x;
            position.z = state.position.z;
            next.velocity.x = next.velocity.z = 0;
            ground = world.support_at(position.x, position.z, state.position.y, params.step_up, seam, lids_hold);
        }
    }
    if (next.grounded && !ground.on_floor && ground.height > state.position.y && ground.normal.y < min_normal_y) {
        position.x = state.position.x;
        position.z = state.position.z;
        next.velocity.x = next.velocity.z = 0;
        ground = world.support_at(position.x, position.z, state.position.y, params.step_up, seam, lids_hold);
    }
    // Into the void under the terrain (out of a building's cellar sideways,
    // off a cave floor's edge): the earth stops it, as a wall would.
    if ((position.x != state.position.x || position.z != state.position.z) &&
        world.under_ground(position.x, position.z, ground)) {
        position.x = state.position.x;
        position.z = state.position.z;
        next.velocity.x = next.velocity.z = 0;
        ground = world.support_at(position.x, position.z, state.position.y, params.step_up, seam, lids_hold);
    }
    // A landed ship's top a step or less over its feet, under its middle:
    // stood on, as a floor (a wing, or a hull jumped onto).
    for (const MoveBlocker& b : params.blockers) {
        if (b.top > state.position.y + params.step_up || b.top <= ground.height) continue;
        const auto [px, pz] = blocker_local(b, position.x, position.z);
        if (std::abs(px) < b.half_x && std::abs(pz) < b.half_z) {
            ground = World::Ground{b.top, Vec3{0, 1, 0}, true, false};
        }
    }
    const double floor = ground.height;

    if (next.grounded) {
        if (position.y - floor <= params.snap_down) {
            position.y = floor;  // follow the ground down slopes
        } else {
            next.grounded = false;  // ran off a ledge
        }
    }
    if (position.y <= floor) {
        position.y = floor;
        if (next.velocity.y <= 0) {
            next.velocity.y = 0;
            next.grounded = true;
        }
    }
    if (next.grounded) next.on_floor = ground.on_floor;
    next.position = position;
    return next;
}

double walk_reach(const World& world, const MoveParams& params, const MoveState& state, double seconds, int ways) {
    constexpr double tick = 1.0 / 30;
    const int ticks = std::max(1, int(std::lround(seconds / tick)));
    double best = 0;
    for (int k = 0; k < ways; ++k) {
        MoveState s = state;
        s.velocity = {};
        MoveInput input;
        input.yaw = float(k * 2 * std::numbers::pi / ways);
        input.forward = 127;
        for (int t = 0; t < ticks; ++t) s = simulate_move(s, input, world, params, tick);
        if (s.position.y < state.position.y - 3) continue;  // (off a ledge, or out of the world)
        best = std::max(best, std::hypot(s.position.x - state.position.x, s.position.z - state.position.z));
    }
    return best;
}

std::optional<Vec3> unstuck_spot(const World& world, const MoveParams& params, Vec3 from, double most, double free) {
    // Candidates on rings half a meter apart, nearest (by that measure) first.
    struct Spot {
        double cost;
        Vec3 at;
    };
    std::vector<Spot> spots;
    for (double r = 0.5; r <= most + 1e-9; r += 0.5) {
        const int around = std::max(8, int(std::ceil(2 * std::numbers::pi * r / 0.75)));
        for (int k = 0; k < around; ++k) {
            const double a = k * 2 * std::numbers::pi / around;
            const double x = from.x + std::cos(a) * r, z = from.z + std::sin(a) * r;
            const World::Ground g = world.support_at(x, z, from.y + 3, params.step_up);
            if (g.height <= World::void_height / 2 || g.height < from.y - 6) continue;
            spots.push_back({r + 2 * std::abs(g.height - from.y), {x, g.height, z}});
        }
    }
    std::stable_sort(spots.begin(), spots.end(), [](const Spot& a, const Spot& b) { return a.cost < b.cost; });
    // Each tried as a body standing there would be (a few ticks to settle),
    // at most so many: walk_reach runs the movement 16 ways.
    constexpr size_t most_tries = 80;
    size_t tries = 0;
    for (const Spot& spot : spots) {
        if (world.overlaps_walls(spot.at, params.radius, params.height, params.step_up) ||
            world.inside_solid(spot.at + Vec3{0, 1.0, 0}, 3.0)) {
            continue;
        }
        if (++tries > most_tries) break;
        MoveState s;
        s.position = spot.at;
        s.grounded = true;
        const MoveInput still;
        for (int t = 0; t < 6; ++t) s = simulate_move(s, still, world, params, 1.0 / 30);
        if (!s.grounded || std::abs(s.position.y - spot.at.y) > 0.6) continue;
        if (walk_reach(world, params, s, 1.5) >= free) return s.position;
    }
    return std::nullopt;
}

Vec3 set_down_spot(const World& world, const MoveParams& params, Vec3 stop, uint32_t slot) {
    const auto stand_at = [&](Vec3 at) {
        at = world.clamp(at);
        const double ground = world.terrain().height_at(at.x, at.z);
        const double reach = stop.y > ground + 0.5 ? stop.y + 1.0 : ground + 1.0;
        at.y = world.support_at(at.x, at.z, reach, params.step_up).height;
        return at;
    };
    Vec3 pos = stand_at(stop);
    if (pos.y < -1e8) pos.y = world.terrain().height_at(pos.x, pos.z);
    if (world.overlaps_walls(pos, params.radius, params.height, params.step_up)) {
        const std::optional<Vec3> free = unstuck_spot(world, params, pos, 8.0);
        if (!free) return pos;
        pos = *free;
        stop = pos;  // (its floor the one to stay on)
    }
    const Vec3 up{0, 1.0, 0};
    for (uint32_t k = 0; k < 12; ++k) {
        const uint32_t s = (slot + k) % 12;
        const Vec3 spot = stand_at(stop + Vec3{1.5 * double(s % 4) - 2.25, 0, 1.5 * double(s / 4)});
        if (spot.y > -1e8 && std::abs(spot.y - pos.y) < 0.6 && !world.walk_blocked(pos + up, spot + up) &&
            !world.overlaps_walls(spot, params.radius, params.height, params.step_up)) {
            return spot;
        }
    }
    return pos;
}

} // namespace swbfo::core
