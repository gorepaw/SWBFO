// A starfighter's targeting, as Battlefront II's space battles': its pilot
// locks an enemy ship as its target (the Lock Target key, or Auto Target on
// the first one hit), kept within TargetLockMaxDistanceLose; and its
// missiles lock on the ship held within LockOnAngle of its aim and
// LockOnRange for LockTime, lost past LockOffAngle, and home only when
// locked. Wherever it flies, a space battle or a planet's skies (a ground
// battle's, a city battle's): the owner, 2026-12-29, "give starfighters the
// same assist wherever, but make sure that assist doesnt apply to anything
// on the ground, otherwise everyone on the ground will get shredded". So
// only an enemy craft in the air is ever locked or assisted onto
// (airborne_craft): never a soldier, creature, ground vehicle, walker,
// turret or a landed ship. Soldiers' and ground vehicles' launchers keep
// their instant lock (missile_lock).
// Anyone in a vehicle a missile homes on, a ground battle's too, is told how
// far off it is (incoming_missile: Battlefront's "Incoming Missile!").

#include <algorithm>
#include <cmath>
#include <numbers>

#include "swbfo/core/aim_assist.h"
#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

constexpr double degrees = std::numbers::pi / 180.0;

// Where a lock aims at on a vehicle (missile_lock's and steer_missile's).
Vec3 lock_point(const MoveState& state) { return state.position + Vec3{0, 1.0, 0}; }

// The angle between `direction` (unit) and `to`, degrees.
double angle_to(Vec3 direction, Vec3 to) {
    const double length = to.length();
    if (length < 1e-6) return 0;
    return std::acos(std::clamp(direction.dot(to) * (1.0 / length), -1.0, 1.0)) / degrees;
}

// ASSUMPTION: a tap of Lock Target takes the enemy ship nearest the aim
// within this many degrees of it (Battlefront: "when your fighter is pointed
// at it"); the next tap the one after it, by angle.
constexpr double lock_key_cone = 30;
// Every Battlefront starfighter weapon's TargetLockMaxDistance and
// ...Lose (the V-wing's 2500, 3500): for a ship exported before they were.
constexpr double default_target_lock = 20000;
constexpr double default_target_lose = 25000;

} // namespace

const VehicleClass* GameServer::piloted_starfighter(const Client& client) const {
    if (client.life != Life::alive) return nullptr;
    const auto classes = vehicle_classes();
    if (client.state.vehicle < 0 || size_t(client.state.vehicle) >= classes.size() || client.state.seat != 0) {
        return nullptr;
    }
    const VehicleClass& cls = classes[size_t(client.state.vehicle)];
    return cls.kind == VehicleKind::flyer ? &cls : nullptr;
}

bool GameServer::targetable(const Client& client, const Vehicle& v) const {
    // A craft in the air (never anything on the ground), alive, not ours.
    if (v.dead_for >= 0 || v.driver == client.entity) return false;
    const auto classes = vehicle_classes();
    if (v.cls < 0 || size_t(v.cls) >= classes.size() || !airborne_craft(classes[size_t(v.cls)], v.state.grounded)) {
        return false;
    }
    // A battle's: an enemy's, held by a side (as missile_lock: never an
    // empty ship no side holds).
    if (conquest_) return !allied(client.team, v.team) && !(v.team < 0 && v.driver == 0);
    // The open world's (a city battle's): flown by someone its pilot may
    // fight (flagged for another side, a bounty), as its shots would hurt it
    // (damage_vehicle).
    if (v.driver == 0) return false;
    return config_.pvp_enabled || pvp_allowed(client.entity, v.driver);
}

void GameServer::clear_targeting(Client& client) {
    client.target = 0;
    client.missile_target = 0;
    client.missile_slot = -1;
    client.missile_lock = 0;
}

void GameServer::handle_target_request(Client& client, const net::TargetRequest& request) {
    const VehicleClass* ship = piloted_starfighter(client);
    if (ship == nullptr) return;
    if (request.action == net::TargetRequest::clear) {
        client.target = 0;
        return;
    }
    double reach = 0;
    for (int slot = 0; slot < hand_slots; ++slot) {
        if (const WeaponDef* w = weapon_in_slot(ship->loadout, slot)) reach = std::max(reach, w->target_lock_distance);
    }
    if (reach <= 0) reach = default_target_lock;
    const Vec3 at = client.state.position;
    if (request.action == net::TargetRequest::lock) {
        // Auto Target: the ship just hit, when none is locked.
        if (client.target != 0) return;
        for (const Vehicle& v : vehicles_) {
            if (v.id == request.vehicle && targetable(client, v) && (v.state.position - at).length() <= reach) {
                client.target = v.id;
            }
        }
        return;
    }
    // A tap: those ahead within the cone, nearest the aim first; the one
    // after the locked one (the first again after the last).
    const Vec3 aim = client.target_aim;
    std::vector<std::pair<double, uint32_t>> ahead;
    for (const Vehicle& v : vehicles_) {
        if (!targetable(client, v)) continue;
        const Vec3 to = lock_point(v.state) - at;
        if (to.length() > reach) continue;
        if (const double angle = angle_to(aim, to); angle <= lock_key_cone) ahead.emplace_back(angle, v.id);
    }
    if (ahead.empty()) return;  // (Battlefront: "No possible target.")
    std::sort(ahead.begin(), ahead.end());
    size_t next = 0;
    for (size_t i = 0; i < ahead.size(); ++i) {
        if (ahead[i].second == client.target) next = (i + 1) % ahead.size();
    }
    client.target = ahead[next].second;
}

void GameServer::update_targeting(Client& client, const MoveInput& input, double dt) {
    const VehicleClass* ship = piloted_starfighter(client);
    if (ship == nullptr) {
        clear_targeting(client);
        return;
    }
    const Vec3 at = client.state.position;
    // Where its guns aim (a tap of Lock Target looks there too).
    const auto [yaw, pitch] = vehicle_aim(client.state, input, *ship);
    client.target_aim = aim_direction(yaw, pitch);
    const auto find_vehicle = [&](uint32_t id) -> const Vehicle* {
        for (const Vehicle& v : vehicles_) {
            if (v.id == id) return &v;
        }
        return nullptr;
    };

    // The locked target: kept to its weapons' TargetLockMaxDistanceLose.
    if (client.target != 0) {
        double lose = 0;
        for (int slot = 0; slot < hand_slots; ++slot) {
            if (const WeaponDef* w = weapon_in_slot(ship->loadout, slot)) lose = std::max(lose, w->target_lock_lose);
        }
        if (lose <= 0) lose = default_target_lose;
        const Vehicle* v = find_vehicle(client.target);
        if (v == nullptr || !targetable(client, *v) || (v->state.position - at).length() > lose) {
            client.target = 0;
        }
    }

    // Its missiles' lock: the first of its weapons that locks so.
    int slot = -1;
    const WeaponDef* missile = nullptr;
    for (int s = 0; s < hand_slots && missile == nullptr; ++s) {
        const WeaponDef* w = weapon_in_slot(ship->loadout, s);
        if (w != nullptr && locks_over_time(*w)) {
            slot = s;
            missile = w;
        }
    }
    if (missile == nullptr) {
        client.missile_target = 0;
        client.missile_slot = -1;
        client.missile_lock = 0;
        return;
    }
    if (slot != client.missile_slot) {
        client.missile_target = 0;
        client.missile_lock = 0;
    }
    client.missile_slot = slot;
    const Vec3 aim = client.target_aim;
    const Vec3 muzzle = vehicle_muzzle(client.state, *ship);
    // Within `cone` degrees of its aim and LockOnRange, in sight.
    const auto holds = [&](const Vehicle& v, double cone) {
        if (!targetable(client, v)) return false;
        const Vec3 to = lock_point(v.state) - muzzle;
        return to.length() <= missile->lock_on_range && angle_to(aim, to) <= cone &&
               !shot_hit(muzzle, lock_point(v.state));
    };
    if (client.missile_target != 0) {
        const Vehicle* v = find_vehicle(client.missile_target);
        if (v == nullptr || !holds(*v, missile->lock_off_angle)) {
            client.missile_target = 0;
            client.missile_lock = 0;
        }
    }
    if (client.missile_target == 0) {
        // The locked target, if it's in the cone; else the ship nearest the aim.
        // ASSUMPTION: Battlefront's tutorial locks the target first ("Tap
        // {btnmisc} to lock onto an enemy fighter ... wait until the small
        // circle turns red"); its PC players' launchers lock what's under the
        // reticle without it. Both do here.
        double best = missile->lock_on_angle;
        for (const Vehicle& v : vehicles_) {
            if (!holds(v, missile->lock_on_angle)) continue;
            const double angle = angle_to(aim, lock_point(v.state) - muzzle);
            if (v.id == client.target) {
                client.missile_target = v.id;
                break;
            }
            if (angle <= best) {
                best = angle;
                client.missile_target = v.id;
            }
        }
        client.missile_lock = 0;
    }
    if (client.missile_target != 0) {
        client.missile_lock =
            missile->lock_time > 0 ? std::min(1.0, client.missile_lock + dt / missile->lock_time) : 1.0;
    }
}

void GameServer::assist_shot(const Client& shooter, const Shot& shot, const WeaponDef& weapon, double view_tick,
                             std::vector<Vec3>& directions) const {
    if (shot.assist == 0 || directions.empty() || weapon.projectile != Projectile::bolt || weapon.auto_aim_size <= 0 ||
        weapon.bolt_speed <= 0 || piloted_starfighter(shooter) == nullptr) {
        return;
    }
    const auto classes = vehicle_classes();
    for (const Vehicle& v : vehicles_) {
        if (v.id != shot.assist) continue;
        if (!targetable(shooter, v) || v.cls < 0 || size_t(v.cls) >= classes.size()) return;
        const VehicleClass& cls = classes[size_t(v.cls)];
        const Vec3 middle = vehicle_middle(cls);
        // Held where the shooter saw it (others are drawn in the past), with
        // some slack; else not bent.
        const double rewind =
            std::clamp(double(tick_ + 1) - view_tick, 0.0, config_.max_rewind * config_.tick_rate);
        const Client* driver = v.driver != 0 ? find(v.driver) : nullptr;
        const Vec3 seen = driver != nullptr ? pose_at(v.history, driver->state, double(tick_ + 1) - rewind).position
                                            : v.state.position;
        const AssistTarget as_seen{v.id, seen + middle, v.state.velocity, vehicle_radius(cls)};
        const Vec3 aim = directions.front() * (1.0 / std::max(1e-9, directions.front().length()));
        if (!assist_holds(shot.origin, aim, as_seen, weapon.auto_aim_size, weapon.bolt_speed,
                          weapon.bolt_speed * weapon.bolt_life, assist_server_slack)) {
            return;
        }
        // Sent where it meets the ship as the shooter sees it (bolts hit
        // ships rewound as players are: bug report 19).
        if (const auto way = lead_direction(shot.origin, seen + middle, v.state.velocity, weapon.bolt_speed,
                                            weapon.bolt_gravity * shooter.stats.move.gravity)) {
            for (Vec3& d : directions) d = *way;
        }
        return;
    }
}

double GameServer::incoming_missile(const Client& client) const {
    // Whoever is in a vehicle (any seat; a ground battle's too, as
    // Battlefront's): the nearest missile homing on it (only an enemy's
    // homes: a space battle's locked one, a ground launcher's rocket).
    if (client.life != Life::alive || client.state.vehicle < 0) return -1;
    const Vehicle* ship = nullptr;
    for (const Vehicle& v : vehicles_) {
        if (v.dead_for < 0 && (v.driver == client.entity ||
                               std::find(v.gunners.begin(), v.gunners.end(), client.entity) != v.gunners.end())) {
            ship = &v;
            break;
        }
    }
    if (ship == nullptr) return -1;
    double nearest = -1;
    for (const Bolt& bolt : bolts_) {
        if (bolt.homing != ship->id || bolt.def.projectile != Projectile::missile) continue;
        const double d = (bolt.position - ship->state.position).length();
        if (nearest < 0 || d < nearest) nearest = d;
    }
    return nearest;
}

bool GameServer::locks_over_time(const WeaponDef& weapon) const {
    // A missile that locks over time (exported with its LockOnAngle).
    return weapon.projectile == Projectile::missile && weapon.lock_on_range > 0 && !weapon.guided &&
           weapon.lock_on_angle > 0;
}

} // namespace swbfo::core
