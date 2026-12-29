#include "swbfo/core/aim_assist.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "swbfo/core/vehicle.h"

namespace swbfo::core {

namespace {

// Seconds for a bolt at `speed` from `muzzle` to meet a target at `at`
// moving `velocity`: the least positive root of |d + v t| = s t.
std::optional<double> meet_time(Vec3 muzzle, Vec3 at, Vec3 velocity, double speed) {
    if (speed <= 0) return std::nullopt;
    const Vec3 d = at - muzzle;
    const double a = velocity.dot(velocity) - speed * speed;
    const double b = 2 * d.dot(velocity);
    const double c = d.dot(d);
    if (std::abs(a) < 1e-9) {
        if (std::abs(b) < 1e-12) return std::nullopt;
        const double t = -c / b;
        return t > 0 ? std::optional(t) : std::nullopt;
    }
    const double disc = b * b - 4 * a * c;
    if (disc < 0) return std::nullopt;
    const double root = std::sqrt(disc);
    const double t1 = (-b - root) / (2 * a);
    const double t2 = (-b + root) / (2 * a);
    const double t = t1 > 0 && t2 > 0 ? std::min(t1, t2) : std::max(t1, t2);
    return t > 0 ? std::optional(t) : std::nullopt;
}

// How far off the guns' aim a point is (m, square to it), and how far along
// it; nullopt behind the guns or past `reach`.
std::optional<std::pair<double, double>> off_aim(Vec3 muzzle, Vec3 aim, Vec3 point, double reach) {
    const Vec3 to = point - muzzle;
    const double along = to.dot(aim);
    if (along <= 0 || along > reach) return std::nullopt;
    return std::pair{(to - aim * along).length(), along};
}

} // namespace

bool airborne_craft(const VehicleClass& vehicle, bool grounded) {
    return vehicle.kind == VehicleKind::flyer && !grounded;
}

Vec3 vehicle_middle(const VehicleClass& vehicle) {
    return {0, (vehicle.bounds_min.y + vehicle.bounds_max.y) * 0.5, 0};
}

double vehicle_radius(const VehicleClass& vehicle) {
    return std::max(0.5, (vehicle.bounds_max - vehicle.bounds_min).length() * 0.5);
}

std::optional<Vec3> lead_direction(Vec3 muzzle, Vec3 at, Vec3 velocity, double speed, double gravity) {
    const auto t = meet_time(muzzle, at, velocity, speed);
    if (!t) return std::nullopt;
    const Vec3 way = at + velocity * *t + Vec3{0, 0.5 * gravity * *t * *t, 0} - muzzle;
    const double length = way.length();
    if (length < 1e-9) return std::nullopt;
    return way * (1.0 / length);
}

bool assist_holds(Vec3 muzzle, Vec3 aim, const AssistTarget& target, double auto_aim_size, double speed,
                  double reach, double slack) {
    if (auto_aim_size <= 0) return false;
    const double reticle = std::tan(assist_reticle_degrees * std::numbers::pi / 180.0);
    const auto near = [&](Vec3 point) {
        const auto off = off_aim(muzzle, aim, point, reach);
        return off && off->first <= (target.radius + off->second * reticle) * auto_aim_size * slack;
    };
    if (near(target.at)) return true;
    const auto t = meet_time(muzzle, target.at, target.velocity, speed);
    return t && near(target.at + target.velocity * *t);
}

uint32_t pick_assist(Vec3 muzzle, Vec3 aim, std::span<const AssistTarget> targets, double auto_aim_size,
                     double speed, double reach, uint32_t prefer) {
    uint32_t best = 0;
    double best_angle = 1e9;
    for (const AssistTarget& target : targets) {
        if (!assist_holds(muzzle, aim, target, auto_aim_size, speed, reach)) continue;
        if (target.id == prefer) return prefer;
        const Vec3 to = target.at - muzzle;
        const double length = to.length();
        const double angle = length > 1e-9 ? std::acos(std::clamp(to.dot(aim) / length, -1.0, 1.0)) : 0;
        if (angle < best_angle) {
            best_angle = angle;
            best = target.id;
        }
    }
    return best;
}

} // namespace swbfo::core
