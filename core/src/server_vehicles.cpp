// GameServer's vehicles in a match: given at their spawns to whoever holds
// each spawn's post, got into and out of with the use button, driven by
// their drivers' inputs (simulate_character), damaged and destroyed.
#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

#include "swbfo/core/server.h"

namespace swbfo::core {
namespace {

constexpr double enter_reach = 2.5;   // m from a vehicle's body to get in
constexpr double home_reach = 15;     // m from its spawn: still at home (never expires there)
constexpr double wreck_time = 3;      // s a destroyed vehicle stays listed, for drawing its end
constexpr double eject_speed = 3;     // m/s: getting out of a vehicle going faster throws you clear
constexpr double eject_hop = 4;       // m/s up, thrown clear (ASSUMPTION)
// A capital ship's automated guns (unmanned turrets in space; playnotes
// 2026-11-26: too strong to get near). ASSUMPTION: tuned by feel.
constexpr double auto_turret_range = 380;        // m they engage at, at most
constexpr double auto_turret_scatter = 0.06;     // radians off aim (some 3.5 degrees), up close 60% of it
constexpr double auto_turret_damage = 0.45;      // of the gun's own damage
constexpr double auto_turret_delay_factor = 2.5; // its refire delay, times the gun's
constexpr double auto_turret_min_delay = 0.6;    // s between shots, at least
constexpr double auto_turret_arc_slack = 0.05;   // radians past its pitch limits a mark still counts as in its arc
constexpr double auto_turret_on_aim = 0.18;      // radians off its mark, in yaw and in pitch, it fires within

} // namespace

double auto_turret_spread(double distance, double max_range) {
    const double out = max_range > 0 ? std::clamp(distance / max_range, 0.0, 1.0) : 1.0;  // of its reach
    return auto_turret_scatter * (0.6 + 0.4 * out);
}

std::span<const VehicleClass> GameServer::vehicle_classes() const {
    // Its own and its ships' derived classes (docs/SHIPS.md; the open
    // world's with ships, docs/CITY_BATTLES.md, Part 3).
    if (!match_classes_.empty()) return match_classes_;
    if (!config_.battlefield) {
        return config_.world_vehicles;
    }
    return config_.battlefield->vehicles;
}

std::vector<net::VehicleState> GameServer::vehicles() const {
    std::vector<net::VehicleState> out;
    for (const Vehicle& v : vehicles_) {
        out.push_back(describe(v));
    }
    return out;
}

net::VehicleState GameServer::describe(const Vehicle& v) const {
    const auto classes = vehicle_classes();
    net::VehicleState s;
    s.id = v.id;
    s.vehicle = uint8_t(v.cls);
    s.position = v.state.position;
    s.velocity = v.state.velocity;
    s.yaw = v.state.yaw;
    s.pitch = v.state.pitch;
    s.bank = v.state.roll;
    s.health = float(v.health);
    s.max_health = float(classes[size_t(v.cls)].max_health);
    s.driver = v.driver;
    s.team = int8_t(v.team);
    s.alive = v.dead_for < 0;
    s.flags = (v.state.grounded ? net::VehicleState::flag_grounded : 0) |
              (conquest_ && is_mobile_spawn(v, v.team, conquest_->battlefield(), classes)
                   ? net::VehicleState::flag_mobile_spawn
                   : 0);
    s.gunners = v.gunners;
    s.owner = v.owner;
    s.towing = v.towing;
    s.tow_wraps = float(std::abs(v.tow_wound) / (2 * std::numbers::pi));
    s.shield = float(v.shield);
    s.max_shield = float(classes[size_t(v.cls)].max_shield);
    return s;
}

void GameServer::vehicle_blockers(Vec3 at, std::vector<MoveBlocker>& out, double margin) const {
    out.clear();
    if (vehicles_.empty() || !vehicles_block(at)) return;
    const auto classes = vehicle_classes();
    for (const Vehicle& v : vehicles_) {
        // (As the client has them: VehicleState's alive, flag_grounded, and
        // a driven one's place as update_vehicles last took it from its
        // driver, a tick behind them, as a snapshot has it.)
        if (v.dead_for >= 0 || v.cls < 0 || size_t(v.cls) >= classes.size()) continue;
        add_vehicle_blockers(classes[size_t(v.cls)], v.state.position, v.state.yaw, v.state.velocity, v.state.grounded,
                             at, out, margin);
    }
}

bool GameServer::vehicles_block(Vec3 at) const {
    // (The circles as the client has them: the towns from the same hub
    // files, the cities as sent, the battle's area as its snapshot's.)
    std::optional<GroundCircle> battle;
    if (city_battle_ && city_battle_->state().phase != CityPhase::ended) {
        battle = GroundCircle{city_battle_->state().center, double(city_battle_->state().area_radius)};
    }
    std::vector<GroundCircle> towns;
    towns.reserve(towns_.size() + city_marks_.size());
    for (const TownArea& town : towns_) towns.push_back({town.center, town.radius});
    for (const net::CityMark& city : city_marks_) towns.push_back({city.center, double(city.radius)});
    return vehicles_block_at(at, towns, battle ? &*battle : nullptr);
}

void GameServer::shove_from_vehicles() {
    // Those on the move (driven, or coasting): a still one is met by those
    // walking into it (simulate_move), and one that came down on a body
    // lets it walk out.
    const auto classes = vehicle_classes();
    std::vector<const Vehicle*> moving;
    for (const Vehicle& v : vehicles_) {
        if (v.dead_for >= 0 || v.cls < 0 || size_t(v.cls) >= classes.size()) continue;
        if (std::hypot(v.state.velocity.x, v.state.velocity.z) > 0.3) moving.push_back(&v);
    }
    if (moving.empty()) return;
    std::vector<MoveBlocker> near;
    for (Client& client : clients_) {
        // (Players alone, as vehicle_blockers: bots walk through them.)
        if (client.bot || client.bot_ticketed || client.life != Life::alive || client.state.vehicle >= 0) continue;
        MoveState& s = client.state;
        if (!vehicles_block(s.position)) continue;
        const MoveParams& body = client.stats.move;
        near.clear();
        for (const Vehicle* v : moving) {
            add_vehicle_blockers(classes[size_t(v->cls)], v->state.position, v->state.yaw, v->state.velocity,
                                 v->state.grounded, s.position, near, body.radius + 1.0);
        }
        if (near.empty()) continue;
        const Vec3 to = shove_out_of_blockers(world_, s.position, near, body, client.locked_structures);
        s.position.x = to.x;
        s.position.z = to.z;
    }
}

GameServer::Vehicle* GameServer::vehicle_of(uint32_t driver) {
    for (Vehicle& v : vehicles_) {
        if (v.driver == driver && v.dead_for < 0) return &v;
    }
    return nullptr;
}

GameServer::Vehicle* GameServer::vehicle_gunned_by(uint32_t gunner) {
    for (Vehicle& v : vehicles_) {
        if (v.dead_for < 0 && std::find(v.gunners.begin(), v.gunners.end(), gunner) != v.gunners.end()) return &v;
    }
    return nullptr;
}

void GameServer::update_vehicles(double dt) {
    const auto classes = vehicle_classes();
    if (classes.empty()) {
        return;
    }
    if (conquest_) {
        const Battlefield& field = conquest_->battlefield();
        const MatchState& match = conquest_->state();
        // A new match, or the warmup over (everyone's sent back to spawn
        // then, and so is every vehicle: a full hangar, not the ships the
        // warmup flew off in): none left over, each spawn's anew at once.
        if ((vehicles_phase_ == Phase::ended && match.phase == Phase::warmup) ||
            (vehicles_phase_ == Phase::warmup && match.phase == Phase::live)) {
            for (Client& client : clients_) {
                if (client.state.vehicle >= 0) leave_vehicle(client);
            }
            vehicles_.clear();
            spawned_.clear();
            spawn_wait_.assign(field.vehicle_spawns.size(), 0);
            for (Client& client : clients_) {
                client.summoned_ship = 0;
                client.summon_ready_at = 0;
            }
        }
        vehicles_phase_ = match.phase;
        spawn_wait_.resize(field.vehicle_spawns.size(), 0);
        spawned_.resize(field.vehicle_spawns.size(), 0);
    }

    for (Vehicle& v : vehicles_) {
        if (v.dead_for >= 0) {
            v.dead_for += dt;
            continue;
        }
        // In the world, one whose owner has gone goes too.
        if (v.owner != 0 && find(v.owner) == nullptr) {
            v.dead_for = wreck_time;
            continue;
        }
        const VehicleClass& cls = classes[size_t(v.cls)];
        v.gunners.resize(cls.seats.size(), 0);
        v.gunner_combat.resize(cls.seats.size());
        // A ship's shield grows back once it's gone unhurt a while.
        if (cls.max_shield > 0) {
            v.shield_wait = std::max(0.0, v.shield_wait - dt);
            if (v.shield_wait <= 0) v.shield = std::min(cls.max_shield, v.shield + cls.shield_recharge * dt);
        }
        // Monitoring (docs/SHIPS.md): a summoned ship flown off its pad, and
        // how long it sat there.
        if (v.summoned_at >= 0 && hangar_ && v.pad >= 0 && size_t(v.pad) < hangar_->pads.size() &&
            (v.team == 0 || v.team == 1)) {
            const Vec3 d = v.state.position - hangar_->pads[size_t(v.pad)].position;
            if (std::hypot(d.x, d.z) > home_reach) {
                SpaceSideTelemetry& side = space_tally_[size_t(v.team)].out;
                side.pad_seconds += std::max(0.0, perk_clock() - v.summoned_at);
                ++side.pad_launches;
                v.summoned_at = -1;
            }
        }
        bool driven = false;
        // Driven: where its driver is. A driver who's gone or out leaves it empty.
        if (v.driver != 0) {
            const Client* driver = find(v.driver);
            if (driver == nullptr || driver->state.vehicle != v.cls || driver->state.seat != 0 ||
                driver->life != Life::alive) {
                v.driver = 0;
                if (driver != nullptr) v.state = driver->state;
                v.state.vehicle = int8_t(v.cls);
                v.state.seat = 0;
            } else {
                const CombatState combat = v.state.combat;
                const double was = v.state.velocity.length();
                v.state = driver->state;
                v.state.combat = combat;  // the driver's state has them while driving
                v.away = 0;
                driven = true;
                // A flyer stopped dead (into the ground or a wall): hurt by
                // how fast it hit (flyer_crash_speed). At speed it's its end
                // and its crew's deaths, as any vehicle destroyed: its
                // explosion, and their deaths as anyone's (bug report 280).
                if (cls.kind == VehicleKind::flyer && !v.state.grounded && was > flyer_crash_speed &&
                    v.state.velocity.length() < was * 0.3) {
                    std::vector<Blast> blasts;
                    damage_vehicle(v, cls.max_health * 0.1 * (was - flyer_crash_speed) / 10, 0, blasts);
                    for (size_t b = 0; b < blasts.size(); ++b) {
                        const Blast blast = blasts[b];  // explode() may add more
                        explode(blast, blasts);
                    }
                    if (v.dead_for >= 0) continue;
                }
                // In a damage region (Mustafar's lava): the vehicle burns,
                // not its crew.
                if (const double rate = conquest_ ? conquest_->battlefield().vehicle_damage_rate(v.state.position) : 0;
                    rate > 0) {
                    std::vector<Blast> blasts;
                    damage_vehicle(v, rate * dt, 0, blasts);
                    for (size_t b = 0; b < blasts.size(); ++b) {
                        const Blast blast = blasts[b];  // explode() may add more
                        explode(blast, blasts);
                    }
                    if (v.dead_for >= 0) continue;
                }
                award_vehicle_regen(v, dt);  // a Technician's (Battlefront's Vehicle Regen)
            }
        }
        if (!driven) {
            // Empty: it coasts to a stop and settles.
            MoveInput idle;
            idle.yaw = v.state.yaw;
            idle.pitch = v.state.pitch;
            const Battlefield* field_ptr = conquest_ ? &conquest_->battlefield() : nullptr;
            if (cls.kind == VehicleKind::flyer && !v.state.grounded && (field_ptr == nullptr || !field_ptr->is_space())) {
                settle_empty_flyer(v.state, world_, cls, dt);  // (over a planet: down, not on at MinSpeed)
            } else {
                simulate_vehicle(v.state, idle, world_, cls, dt, field_ptr);
            }
            // Automated ship / hangar turrets engage enemy flyers and boarders
            // when unmanned and not disabled by mainframe or frigate destruction.
            // A city battle's capital ships' too (C9), at the other sides'.
            const bool ship_gun = field_ptr != nullptr && field_ptr->aboard(v.state.position) &&
                                  conquest_->state().phase == Phase::live;
            const bool city_gun = !conquest_ && v.city_gun >= 0 && size_t(v.city_gun) < city_guns_.size() &&
                                  city_fleet_ && city_battle_ && city_battle_->state().phase == CityPhase::live;
            if (v.dead_for < 0 && cls.kind == VehicleKind::turret && v.team >= 0 && (ship_gun || city_gun)) {
                const bool disabled =
                    city_gun ? city_fleet_->turret_disabled(city_guns_[size_t(v.city_gun)].name)
                             : v.spawn >= 0 && size_t(v.spawn) < field_ptr->vehicle_spawns.size() &&
                                   conquest_->turret_disabled(field_ptr->vehicle_spawns[size_t(v.spawn)].name);
                v.auto_cooldown = std::max(0.0, v.auto_cooldown - dt);
                if (!disabled && cls.loadout.weapons[0]) {
                    const WeaponDef& w = *cls.loadout.weapons[0];
                    const Vec3 eye = vehicle_to_world(v.state.position, v.state.yaw, cls.eye);
                    const double w_range = w.ai_range > 0 ? w.ai_range : w.bolt_speed * w.bolt_life;
                    // Automated guns are a hazard, not a wall (playnotes: no
                    // getting close to a capital ship): a shorter reach than
                    // a manned gun's, a scatter, a slower rate and lighter bolts.
                    const double max_range = std::min(w_range > 0 ? w_range : 500.0, auto_turret_range);
                    // Only a mark it can turn its barrel to (bug report 223):
                    // one past its pitch limits (under a ceiling gun, over a
                    // hull gun) it can't hit, and held on it, it fired past it
                    // and let others be.
                    const auto in_arc = [&](Vec3 d) {
                        const double pitch = std::atan2(d.y, std::hypot(d.x, d.z));
                        return pitch >= cls.pitch_min - auto_turret_arc_slack &&
                               pitch <= cls.pitch_max + auto_turret_arc_slack;
                    };
                    double best_d2 = max_range * max_range;
                    double target_d2 = best_d2;  // its mark's distance, squared
                    std::optional<Vec3> target_pos;
                    for (const Vehicle& other : vehicles_) {
                        if (other.dead_for >= 0 || other.team < 0 || allied(v.team, other.team) ||
                            other.driver == 0) {
                            continue;
                        }
                        const Vec3 delta = other.state.position - eye;
                        const double d2 = delta.dot(delta);
                        if (d2 >= best_d2) continue;
                        const Vec3 aim_pt = other.state.position + Vec3{0, 0.5, 0};
                        if (in_arc(aim_pt - eye) && !world_.raycast_hit(eye, aim_pt)) {
                            best_d2 = target_d2 = d2;
                            target_pos = aim_pt;
                        }
                    }
                    if (!target_pos) {
                        const double inf_range = std::min(max_range, 90.0);
                        double inf_d2 = std::min(best_d2, inf_range * inf_range);
                        for (const Client& c : clients_) {
                            const bool friend_of = city_gun ? c.battle_side < 0 || c.battle_side == v.team : allied(v.team, c.team);
                            if (c.life != Life::alive || friend_of || c.state.vehicle >= 0) continue;
                            const Vec3 delta = c.state.position - eye;
                            const double d2 = delta.dot(delta);
                            if (d2 >= inf_d2) continue;
                            const Vec3 aim_pt = c.state.position + Vec3{0, c.body.at(1.1), 0};  // (its body's chest)
                            if (in_arc(aim_pt - eye) && !world_.raycast_hit(eye, aim_pt)) {
                                inf_d2 = target_d2 = d2;
                                target_pos = aim_pt;
                            }
                        }
                    }
                    if (target_pos) {
                        const Vec3 d = *target_pos - eye;
                        const double wanted_yaw = std::atan2(-d.x, -d.z);
                        const double wanted_pitch =
                            std::clamp(std::atan2(d.y, std::hypot(d.x, d.z)), cls.pitch_min, cls.pitch_max);
                        double dy = wanted_yaw - double(v.state.yaw);
                        while (dy > std::numbers::pi) dy -= 2 * std::numbers::pi;
                        while (dy < -std::numbers::pi) dy += 2 * std::numbers::pi;
                        const double dp = wanted_pitch - double(v.state.pitch);
                        const double step = cls.turn_rate * dt;
                        v.state.yaw = float(double(v.state.yaw) + std::clamp(dy, -step, step));
                        v.state.pitch = float(double(v.state.pitch) + std::clamp(dp, -step, step));
                        v.state.roll_yaw = v.state.yaw;
                        // On its mark in pitch as in yaw: it fired while still
                        // turning its barrel down to it.
                        if (std::abs(dy) < auto_turret_on_aim && std::abs(dp) < auto_turret_on_aim &&
                            v.auto_cooldown <= 0) {
                            const Vec3 muzzle = vehicle_muzzle(v.state, cls);
                            // Its scatter: a few degrees off, more the farther its
                            // mark. Its mark's distance: a soldier's (whose search
                            // left best_d2 at the full reach) always had the most.
                            const double scatter = auto_turret_spread(std::sqrt(target_d2), max_range);
                            const Vec3 dir = aim_direction(float(double(v.state.yaw) + (random_unit() * 2 - 1) * scatter),
                                                           float(double(v.state.pitch) + (random_unit() * 2 - 1) * scatter));
                            Bolt bolt;
                            bolt.id = next_bolt_++;
                            bolt.owner = city_gun ? city_gun_owner + uint32_t(v.team) : 0;
                            bolt.team = v.team;
                            bolt.weapon = 0;
                            bolt.position = muzzle;
                            bolt.def = w;
                            bolt.def.damage *= auto_turret_damage;
                            bolt.velocity = dir * w.bolt_speed;
                            bolt.life = w.bolt_life;
                            bolt.gravity = 0;
                            bolt.fresh = w.beam_time > 0;
                            bolt.muzzle = v.auto_shots;  // (its barrels by turns: bug report 265)
                            v.auto_shots = uint8_t((v.auto_shots + 1) % muzzle_cycle);
                            bolts_.push_back(bolt);
                            v.auto_cooldown = std::max(auto_turret_min_delay, w.shot_delay * auto_turret_delay_factor);
                        }
                    }
                }
            }
        }
        // Its gunners ride where it is, facing its way (their look turns the guns).
        bool manned = driven;
        for (size_t k = 0; k < v.gunners.size(); ++k) {
            Client* gunner = v.gunners[k] != 0 ? find(v.gunners[k]) : nullptr;
            if (gunner == nullptr || gunner->state.vehicle != v.cls || gunner->state.seat != int8_t(k + 1) ||
                gunner->life != Life::alive) {
                v.gunners[k] = 0;
                continue;
            }
            gunner->state.position = v.state.position;
            gunner->state.velocity = v.state.velocity;
            gunner->state.yaw = v.state.yaw;
            gunner->state.grounded = true;
            manned = true;
        }
        if (driven) {
            continue;
        }
        if (manned) {
            v.away = 0;
        }
        // A summoned ship left empty away from its pad goes after a while
        // (docs/SHIPS.md); on it, it waits for its owner.
        if (v.owner != 0 && conquest_ && hangar_ && v.pad >= 0 && size_t(v.pad) < hangar_->pads.size()) {
            const Vec3 d = v.state.position - hangar_->pads[size_t(v.pad)].position;
            v.away = std::hypot(d.x, d.z) > home_reach ? v.away + dt : 0;
            if (v.away > summoned_expire) v.dead_for = wreck_time;  // gone, not blown up
        }
        // A ship summoned in the open world (docs/CITY_BATTLES.md, Part 3):
        // left empty on one of a starport's pads, it's put away (another is
        // summoned right there). Anywhere else a player's waits where they
        // left it (world_ship_parked_expire, bug report 178), but one half
        // over a pad, keeping others off it, and a city battle bot's go
        // after summoned_expire.
        if (v.owner != 0 && !conquest_ && v.pad >= 0 && !manned) {
            if (std::any_of(world_hangar_.pads.begin(), world_hangar_.pads.end(),
                            [&](const ShipPad& pad) { return ship_on_pad(pad, cls, v.state.position); })) {
                v.dead_for = wreck_time;  // put away, not blown up
                continue;
            }
            const bool blocking = std::any_of(world_hangar_.pads.begin(), world_hangar_.pads.end(),
                                              [&](const ShipPad& pad) { return pad_blocked(pad, cls, v.state.position); });
            v.away += dt;
            if (v.away > (v.city_ship || blocking ? summoned_expire : world_ship_parked_expire)) v.dead_for = wreck_time;
        }
        // Left away from home, it expires.
        if (v.spawn >= 0 && conquest_) {
            const VehicleSpawn& spawn = conquest_->battlefield().vehicle_spawns[size_t(v.spawn)];
            const Vec3 home = hangar_ ? hangar_->position[size_t(v.spawn)] : spawn.position;
            const Vec3 d = v.state.position - home;
            v.away = std::hypot(d.x, d.z) > home_reach ? v.away + dt : 0;
            if (v.away > spawn.expire_time) {
                v.dead_for = wreck_time;  // gone, not blown up
                spawn_wait_[size_t(v.spawn)] = spawn.respawn_time;
            }
        }
    }
    // Anyone still aboard one going (a disabled turret's gunner, a ship whose
    // owner left): out first, with their own weapons.
    for (Client& client : clients_) {
        if (client.state.vehicle < 0) continue;
        const bool going = std::any_of(vehicles_.begin(), vehicles_.end(), [&](const Vehicle& v) {
            return v.dead_for >= wreck_time && (v.driver == client.entity ||
                                                std::find(v.gunners.begin(), v.gunners.end(), client.entity) != v.gunners.end());
        });
        if (going) leave_vehicle(client);
    }
    std::erase_if(vehicles_, [&](const Vehicle& v) {
        const bool gone = v.dead_for >= wreck_time;
        if (gone && v.spawn >= 0 && size_t(v.spawn) < spawned_.size() && spawned_[size_t(v.spawn)] == v.id) {
            spawned_[size_t(v.spawn)] = 0;
        }
        return gone;
    });
    release_ship_classes();  // the derived classes of ships now gone
    if (!conquest_) {
        update_city_vehicles(dt);  // a city battle's at its posts; the rest are called by their owners
        return;
    }
    const Battlefield& field = conquest_->battlefield();
    const MatchState& match = conquest_->state();

    // Spawns: a vehicle for whoever holds the post, once the wait is over;
    // an unused one at home goes over to a new holder.
    for (size_t i = 0; i < field.vehicle_spawns.size(); ++i) {
        const VehicleSpawn& spawn = field.vehicle_spawns[i];
        // A space hangar's: only its loaners give ships, where the plan puts
        // them; the rest are summon pads (docs/SHIPS.md, Part 4).
        if (hangar_ && i < hangar_->keep.size() && !hangar_->keep[i]) continue;
        const Vec3 home = hangar_ && i < hangar_->position.size() ? hangar_->position[i] : spawn.position;
        spawn_wait_[i] = std::max(0.0, spawn_wait_[i] - dt);
        const int holder = spawn.post < 0 ? (spawn.turret_team >= 0 ? spawn.turret_team : 0)
                           : size_t(spawn.post) < match.posts.size() ? int(match.posts[size_t(spawn.post)].owner)
                                                                     : -1;
        const int wanted = holder >= 0 && holder < 2 ? spawn.vehicle[size_t(holder)] : -1;
        auto current = std::find_if(vehicles_.begin(), vehicles_.end(),
                                    [&](const Vehicle& v) { return spawned_[i] != 0 && v.id == spawned_[i]; });
        if (current != vehicles_.end() && field.aboard(spawn.position) && current->dead_for < 0 && current->driver != 0) {
            // A space battle's hangar fills again behind a ship that's flown
            // out: its spawn has the next one after its SpawnTime, as
            // Battlefront's do (its scripts make room for dozens of flyers
            // with 4 spawns a side; ExpireTimeField sees to the ones left
            // empty out there). Held to one a spawn, 4 of a side's 26 pilots
            // could fly at once.
            const Vec3 d = current->state.position - home;
            if (std::hypot(d.x, d.z) > home_reach) {
                spawned_[i] = 0;
                spawn_wait_[i] = spawn.respawn_time;
                if (current->team == 0 || current->team == 1) {
                    ++space_tally_[size_t(current->team)].out.loaner_launches;  // monitoring (docs/SHIPS.md)
                }
                continue;
            }
        }
        if (current != vehicles_.end()) {
            const bool idle_at_home = current->dead_for < 0 && current->driver == 0 &&
                                      std::all_of(current->gunners.begin(), current->gunners.end(),
                                                  [](uint32_t g) { return g == 0; }) &&
                                      current->away == 0 &&
                                      current->health >= classes[size_t(current->cls)].max_health;
            if (!(idle_at_home && holder >= 0 && holder != current->team)) {
                continue;
            }
            vehicles_.erase(current);  // taken over: the new holder's comes at once
            spawned_[i] = 0;
        }
        if (wanted < 0 || spawn_wait_[i] > 0 || match.phase == Phase::ended) {
            continue;
        }
        const VehicleClass& cls = classes[size_t(wanted)];
        Vehicle v;
        v.id = next_entity_++;
        v.cls = wanted;
        v.spawn = int(i);
        v.team = holder;
        v.health = cls.max_health;
        v.state.position = home;
        // On the floor under it (a hover vehicle at its altitude, a flyer on
        // its lowest point); a turret just where the map has it: a hangar's
        // hang from its ceiling, and dropped to the floor they hung in the air.
        if (cls.kind != VehicleKind::turret) {
            v.state.position.y = world_.ground_at(home.x, home.z, home.y + 2, 3).height +
                                 (cls.kind == VehicleKind::hover   ? cls.altitude
                                  : cls.kind == VehicleKind::flyer ? cls.landed_height
                                                                   : 0);
        }
        v.state.yaw = float(spawn.yaw);
        v.state.vehicle = int8_t(wanted);
        v.state.grounded = true;
        if (!field.is_space()) set_landed(v.state, world_, cls);  // (lying as the ground does: bug report 323)
        reset_loadout(v.state, cls.loadout, CharacterStats{});
        v.gunners.assign(cls.seats.size(), 0);
        v.gunner_combat.assign(cls.seats.size(), CombatState{});
        spawned_[i] = v.id;
        vehicles_.push_back(v);
    }
}

void GameServer::update_city_vehicles(double dt) {
    if (!city_battle_) {
        if (!city_spawned_.empty() || !city_guns_.empty()) clear_city_vehicles();
        return;
    }
    update_city_guns(dt);
    const CityBattleSetup& setup = city_battle_->setup();
    const CityBattleState& state = city_battle_->state();
    const auto classes = vehicle_classes();
    city_spawn_wait_.resize(setup.vehicle_spawns.size(), 0);
    city_spawned_.resize(setup.vehicle_spawns.size(), 0);
    for (Vehicle& v : vehicles_) {
        if (v.city_spawn < 0 || size_t(v.city_spawn) >= setup.vehicle_spawns.size() || v.dead_for >= 0) continue;
        // Left empty away from its spawn, it goes (Battlefront's ExpireTimeField).
        const CityVehicleSpawn& spawn = setup.vehicle_spawns[size_t(v.city_spawn)];
        const bool manned = v.driver != 0 || std::any_of(v.gunners.begin(), v.gunners.end(), [](uint32_t g) { return g != 0; });
        const Vec3 d = v.state.position - spawn.position;
        v.away = !manned && std::hypot(d.x, d.z) > 10 ? v.away + dt : 0;
        if (v.away > city_vehicle_expire) {
            v.dead_for = wreck_time;  // gone, not blown up
            // (A hangar's flown out was let go: its spawn has had its next.)
            if (city_spawned_[size_t(v.city_spawn)] == v.id) city_spawn_wait_[size_t(v.city_spawn)] = city_vehicle_wait(spawn);
        }
    }
    for (size_t i = 0; i < setup.vehicle_spawns.size(); ++i) {
        const CityVehicleSpawn& spawn = setup.vehicle_spawns[i];
        city_spawn_wait_[i] = std::max(0.0, city_spawn_wait_[i] - dt);
        // A post's: its holder's. A capital ship's hangar's (Part 6, bug
        // report 208): its side's while the hangar is (no ship lost or gone).
        int holder = spawn.post >= 0 && size_t(spawn.post) < state.posts.size() ? state.posts[size_t(spawn.post)].owner : -1;
        if (spawn.hangar >= 0) {
            const auto ship = city_hangar_of(city_ships_, city_fleet_ ? &*city_fleet_ : nullptr, spawn.hangar);
            holder = ship && !city_ships_[*ship].gone ? spawn.hangar : -1;
        }
        auto current = std::find_if(vehicles_.begin(), vehicles_.end(),
                                    [&](const Vehicle& v) { return city_spawned_[i] != 0 && v.id == city_spawned_[i]; });
        if (current != vehicles_.end() && current->dead_for >= 0) {
            // Destroyed: the next after SpawnTime.
            city_spawned_[i] = 0;
            city_spawn_wait_[i] = std::max(city_spawn_wait_[i], city_vehicle_wait(spawn));
            continue;
        }
        if (current != vehicles_.end() && spawn.hangar >= 0 && current->driver != 0) {
            // A hangar fills again behind a ship flown out, as a space
            // battle's does (its spawn's next after its SpawnTime); the one
            // flown out stays a city battle's, going when left empty away.
            const Vec3 d = current->state.position - spawn.position;
            if (std::hypot(d.x, d.z) > home_reach) {
                city_spawned_[i] = 0;
                city_spawn_wait_[i] = city_vehicle_wait(spawn);
                continue;
            }
        }
        if (current != vehicles_.end()) {
            // An idle one at its spawn goes over to the post's new holder at once.
            const bool empty = current->driver == 0 &&
                               std::all_of(current->gunners.begin(), current->gunners.end(), [](uint32_t g) { return g == 0; });
            const bool idle_at_home =
                empty && current->away == 0 && current->health >= classes[size_t(current->cls)].max_health;
            // (A lost ship's hangar's, hurt or not, goes with its hangar.)
            const bool hangar_lost = spawn.hangar >= 0 && holder < 0 && empty;
            if (!(hangar_lost || (idle_at_home && holder != current->team))) continue;
            current->dead_for = wreck_time;
            city_spawned_[i] = 0;
        } else {
            city_spawned_[i] = 0;
        }
        if (holder < 0 || state.phase != CityPhase::live || city_spawn_wait_[i] > 0) continue;
        // A hangar's own class; a post's, one of its side's at random.
        std::string_view name = spawn.cls;
        if (name.empty()) {
            const std::span<const std::string_view> names = city_vehicle_classes(holder, spawn.medium);
            if (names.empty()) continue;
            name = names[std::min(names.size() - 1, size_t(random_unit() * double(names.size())))];
        }
        int wanted = -1;
        for (size_t k = 0; k < classes.size() && wanted < 0; ++k) {
            if (classes[k].name == name) wanted = int(k);
        }
        if (wanted < 0) continue;  // (not exported here)
        const VehicleClass& cls = classes[size_t(wanted)];
        Vehicle v;
        v.id = next_entity_++;
        v.cls = wanted;
        v.city_spawn = int(i);
        v.team = holder;
        v.health = cls.max_health;
        v.state.position = spawn.position;
        // (A hangar's flyer on its lowest point, on the deck.)
        v.state.position.y = world_.ground_at(spawn.position.x, spawn.position.z, spawn.position.y + 2, 3).height +
                             (cls.kind == VehicleKind::hover   ? cls.altitude
                              : cls.kind == VehicleKind::flyer ? cls.landed_height
                                                               : 0);
        v.state.yaw = float(spawn.yaw);
        v.state.vehicle = int8_t(wanted);
        v.state.grounded = true;
        set_landed(v.state, world_, cls);  // (on a deck: level; bug report 323)
        reset_loadout(v.state, cls.loadout, CharacterStats{});
        v.gunners.assign(cls.seats.size(), 0);
        v.gunner_combat.assign(cls.seats.size(), CombatState{});
        city_spawned_[i] = v.id;
        vehicles_.push_back(v);
    }
}

void GameServer::clear_city_vehicles() {
    // Their riders set down beside them, then the vehicles gone.
    for (Client& client : clients_) {
        if (client.state.vehicle < 0) continue;
        const bool in_city = std::any_of(vehicles_.begin(), vehicles_.end(), [&](const Vehicle& v) {
            return (v.city_spawn >= 0 || v.city_ship) && (v.driver == client.entity ||
                                         std::find(v.gunners.begin(), v.gunners.end(), client.entity) != v.gunners.end());
        });
        if (in_city) leave_vehicle(client);
    }
    std::erase_if(vehicles_, [](const Vehicle& v) { return v.city_spawn >= 0 || v.city_ship || v.city_gun >= 0; });
    city_spawned_.clear();
    city_spawn_wait_.clear();
    city_guns_.clear();
}

void GameServer::update_city_guns(double) {
    const auto classes = vehicle_classes();
    for (size_t i = 0; i < city_guns_.size(); ++i) {
        CityGun& gun = city_guns_[i];
        const bool lost = !city_fleet_ || city_fleet_->lost(gun.side);
        if (gun.vehicle != 0) {
            const auto current = std::find_if(vehicles_.begin(), vehicles_.end(), [&](const Vehicle& v) { return v.id == gun.vehicle; });
            if (current != vehicles_.end() && current->dead_for < 0) {
                if (!lost) continue;
                current->dead_for = wreck_time;  // gone with its ship
            }
            // Destroyed (or gone): not back this battle (bug report 31: its
            // map's SpawnTime brought it back; the player disliked that).
            gun.vehicle = 0;
            gun.down = true;
        }
        if (lost || gun.down || gun.cls < 0 || size_t(gun.cls) >= classes.size()) continue;
        const VehicleClass& cls = classes[size_t(gun.cls)];
        Vehicle v;
        v.id = next_entity_++;
        v.cls = gun.cls;
        v.city_gun = int(i);
        v.team = gun.side;
        v.health = cls.max_health;
        v.state.position = gun.position;  // just where the map has it
        v.state.yaw = float(gun.yaw);
        v.state.vehicle = int8_t(gun.cls);
        v.state.grounded = true;
        reset_loadout(v.state, cls.loadout, CharacterStats{});
        v.gunners.assign(cls.seats.size(), 0);
        v.gunner_combat.assign(cls.seats.size(), CombatState{});
        gun.vehicle = v.id;
        vehicles_.push_back(v);
    }
}

// The use button: out of the vehicle ridden in, or into the nearest one
// within reach with a free seat: its driver's if free, else its first free
// gunner's (only beside one's own side). In a battle a player takes a seat
// from a bot of their side the same way, and the bot gets out; never from a
// player. A city battle's fighter too, from a bot of their side (bug report
// 141: only a queued battle's could).
void GameServer::use_vehicle(Client& client) {
    const auto classes = vehicle_classes();
    if (client.state.vehicle >= 0) {
        // (Aboard a capital ship: anywhere in space, and round one in
        // Orbital Assault, where out of a flyer elsewhere set one down on
        // its hull.)
        if (conquest_ && conquest_->battlefield().aboard(client.state.position) &&
            size_t(client.state.vehicle) < classes.size() &&
            classes[size_t(client.state.vehicle)].kind == VehicleKind::flyer && client.state.seat == 0 &&
            !client.state.grounded) {
            const Battlefield& field = conquest_->battlefield();
            const VehicleClass& cls = classes[size_t(client.state.vehicle)];
            const double floor = world_.ground_at(client.state.position.x, client.state.position.z,
                                                client.state.position.y + 2.0, 1.5).height;
            if (!field.in_landing_region(client.state.position) ||
                client.state.position.y - floor > cls.takeoff_height + 15.0) {
                notify(client.entity, "Fly into a hangar to land and exit");
                return;
            }
            client.state.position.y = floor + cls.landed_height;
            client.state.velocity = {};
            client.state.grounded = true;
            client.state.pitch = 0;
            client.state.roll = 0;
        }
        // A pilot gets out of a flyer landed, or just off the ground, never
        // up in the air (bug report 30: out high up, they fell, and the
        // ship hung there). A space battle keeps its own rule above; a
        // gunner may still jump.
        if (size_t(client.state.vehicle) < classes.size() &&
            classes[size_t(client.state.vehicle)].kind == VehicleKind::flyer && client.state.seat == 0 &&
            !client.state.grounded && !(conquest_ && conquest_->battlefield().is_space())) {
            const VehicleClass& cls = classes[size_t(client.state.vehicle)];
            const double floor = world_.ground_at(client.state.position.x, client.state.position.z,
                                                client.state.position.y + 2.0, 1.5).height;
            if (client.state.position.y - floor > cls.takeoff_height + 2.0) {
                notify(client.entity, "Land to get out");
                return;
            }
        }
        leave_vehicle(client);
        return;
    }
    if (const MapZone* zone = zone_at(client.state.position); zone != nullptr && zone->no_vehicles) {
        notify(client.entity, std::format("Vehicles and mounts can't go into {}", zone->name));  // T9
        return;
    }
    if (client.spectating) {
        notify(client.entity, "Spectators can't ride or fly in the battle");  // bug report 43
        return;
    }
    // In a battle a player (never a bot) may put a bot of their side out of
    // its seat: the bot sitting there, if one is. In a city battle, a bot
    // fighting for the player's side (bug report 141).
    const bool player = !client.bot && !client.bot_ticketed;
    const bool city_fighter = !conquest_ && city_battle_ && client.battle_side >= 0;
    auto bot_in = [&](uint32_t entity) -> Client* {
        if ((!conquest_ && !city_fighter) || !player || entity == 0) return nullptr;
        Client* c = find(entity);
        if (c == nullptr || !(c->bot || c->bot_ticketed)) return nullptr;
        return !city_fighter || c->battle_side == client.battle_side ? c : nullptr;
    };
    Vehicle* best = nullptr;
    int best_seat = -1;
    double best_distance = 1e9;
    const Vec3 chest = client.state.position + Vec3{0, 1.0, 0};
    for (Vehicle& v : vehicles_) {
        // Someone else's: in the world, theirs alone; in a battle (a summoned
        // ship), theirs to fly, its gunner seats their side's (a bot's ship
        // is a player's of its side to fly too).
        const bool others = v.owner != 0 && v.owner != client.entity && bot_in(v.owner) == nullptr;
        if (v.dead_for >= 0 || (others && (!conquest_ || !allied(v.team, client.team)))) continue;
        // A city battle's (Part 4): its fighters' alone. Empty, any side's,
        // as in Battlefront (bug report 47: it was its side's alone, though
        // the client offered it); aboard, its seats are its side's.
        const bool city = v.city_spawn >= 0;
        if (city && client.battle_side < 0) continue;
        const VehicleClass& cls = classes[size_t(v.cls)];
        if (cls.kind == VehicleKind::turret && conquest_ && conquest_->battlefield().aboard(v.state.position)) {
            continue;  // a capital ship's defense turrets are automated or manned via turret chairs
        }
        if (v.city_gun >= 0) continue;  // (a city battle's ships' are automated)
        int seat = -1;
        const bool aboard = v.driver != 0 || std::any_of(v.gunners.begin(), v.gunners.end(),
                                                         [](uint32_t g) { return g != 0; });
        const bool ours = city || city_fighter ? client.battle_side == v.team : allied(v.team, client.team);
        // The driver's seat, free or a bot's; else a free gunner's; else a
        // bot's gunner seat.
        if (!others && (v.driver == 0 || (ours && bot_in(v.driver) != nullptr))) {
            seat = 0;
        } else if (!aboard || ours) {
            for (size_t k = 0; k < v.gunners.size(); ++k) {
                if (v.gunners[k] == 0) {
                    seat = int(k + 1);
                    break;
                }
            }
            for (size_t k = 0; seat < 0 && ours && k < v.gunners.size(); ++k) {
                if (bot_in(v.gunners[k]) != nullptr) seat = int(k + 1);
            }
        }
        if (seat < 0 || (aboard && !ours)) continue;
        const double reach = cls.kind == VehicleKind::flyer ? enter_reach + 1.5 : enter_reach;
        // (A flyer landed on a slope: its box tilted as it lies.)
        // (And as it stands then: the droid starfighter on its folded wings, admin report 375.)
        const bool lying = landed_box(cls, v.state);
        const double d = distance_to_vehicle(chest, v.state.position, v.state.yaw, cls, lying ? v.state.pitch : 0.0,
                                             lying ? v.state.roll : 0.0, lying);
        if (d <= reach && d < best_distance) {
            best_distance = d;
            best = &v;
            best_seat = seat;
        }
    }
    int chosen_chair = -1;
    if (best == nullptr && conquest_ && !conquest_->battlefield().turret_chairs.empty()) {
        const Battlefield& field = conquest_->battlefield();
        double best_chair_d2 = 3.5 * 3.5;
        for (size_t i = 0; i < field.turret_chairs.size(); ++i) {
            const TurretChair& chair = field.turret_chairs[i];
            if (chair.team >= 0 && !allied(chair.team, client.team)) continue;
            const Vec3 delta = chair.position - client.state.position;
            const double d2 = delta.dot(delta);
            if (d2 <= best_chair_d2) {
                best_chair_d2 = d2;
                chosen_chair = int(i);
            }
        }
        if (chosen_chair >= 0) {
            const Vec3 chair_pos = field.turret_chairs[size_t(chosen_chair)].position;
            double best_tur_d2 = 1e30;
            for (Vehicle& v : vehicles_) {
                if (v.dead_for >= 0 || v.driver != 0 || classes[size_t(v.cls)].kind != VehicleKind::turret) continue;
                if (v.team >= 0 && !allied(v.team, client.team)) continue;
                if (v.spawn >= 0 && size_t(v.spawn) < field.vehicle_spawns.size() &&
                    conquest_->turret_disabled(field.vehicle_spawns[size_t(v.spawn)].name)) {
                    continue;
                }
                const Vec3 delta = v.state.position - chair_pos;
                const double d2 = delta.dot(delta);
                if (d2 < best_tur_d2) {
                    best_tur_d2 = d2;
                    best = &v;
                    best_seat = 0;
                }
            }
        }
    }
    if (best == nullptr) {
        return;
    }
    // In this one only: no other vehicle may still count this player aboard
    // (two of a class, one driven by someone it thinks is still in it, put
    // the view on one and the controls on the other).
    for (Vehicle& other : vehicles_) {
        if (&other == best) continue;
        if (other.driver == client.entity) other.driver = 0;
        for (uint32_t& g : other.gunners) {
            if (g == client.entity) g = 0;
        }
    }
    // A bot in the seat gets out for them.
    std::string bumped;
    if (Client* bot = bot_in(best_seat > 0 ? best->gunners[size_t(best_seat - 1)] : best->driver)) {
        leave_vehicle(*bot);
        bumped = std::format(" ({} got out)", bot->name);
    }
    client.remote_chair = chosen_chair;
    if (best_seat > 0) {
        const VehicleSeat& seat = classes[size_t(best->cls)].seats[size_t(best_seat - 1)];
        best->gunners[size_t(best_seat - 1)] = client.entity;
        best->gunner_combat[size_t(best_seat - 1)] = client.state.combat;
        client.state.vehicle = int8_t(best->cls);
        client.state.seat = int8_t(best_seat);
        client.state.position = best->state.position;
        client.state.velocity = best->state.velocity;
        client.state.yaw = best->state.yaw;
        client.state.crouched = false;
        reset_loadout(client.state, seat.loadout, client.stats);
        client.switching_to = -1;
        say(std::format("{} took the {}'s {}{}", client.name, classes[size_t(best->cls)].label, seat.name, bumped));
        return;
    }
    award_vehicle_taken(client, *best);  // (before it's theirs)
    best->driver = client.entity;
    best->driver_combat = client.state.combat;
    // Its driver's side's now (a city battle's: their PvP side, bug report
    // 47), till another takes it: bots, guns and markers go by it.
    best->team = best->city_spawn >= 0 ? client.battle_side : client.team;
    best->away = 0;
    MoveState state = best->state;
    state.vehicle = int8_t(best->cls);
    state.seat = 0;
    client.state = state;
    client.switching_to = -1;
    say(std::format("{} got into a {}{}", client.name, classes[size_t(best->cls)].label, bumped));
}

void GameServer::call_vehicle(Client& client, const ItemDef& def, const ItemInstance& item) {
    const auto classes = vehicle_classes();
    if (conquest_) {
        return;
    }
    if (client.spectating) {
        notify(client.entity, "Spectators can't ride or fly in the battle");  // bug report 43
        return;
    }
    // Called already: put away (got out of first, if riding it). A mount or
    // speeder goes before a summoned ship (one with a pad): the client asks
    // before its ship goes, as calling that again needs a landing pad (bug
    // report 178), and with a mount out too this puts the mount away.
    auto called = std::find_if(vehicles_.begin(), vehicles_.end(),
                               [&](const Vehicle& v) { return v.owner == client.entity && v.pad < 0; });
    if (called == vehicles_.end()) {
        called = std::find_if(vehicles_.begin(), vehicles_.end(),
                              [&](const Vehicle& v) { return v.owner == client.entity; });
    }
    if (called != vehicles_.end()) {
        const bool riding = called->driver == client.entity ||
                            std::find(called->gunners.begin(), called->gunners.end(), client.entity) != called->gunners.end();
        if (riding && client.state.vehicle >= 0) leave_vehicle(client);
        const std::string label = size_t(called->cls) < classes.size() ? classes[size_t(called->cls)].label : "vehicle";
        vehicles_.erase(called);
        notify(client.entity, std::format("{} put away", label));
        return;
    }
    const auto cls = std::find_if(classes.begin(), classes.end(),
                                  [&](const VehicleClass& c) { return c.name == def.vehicle; });
    if (cls == classes.end()) {
        notify(client.entity, std::format("{} can't be called here", def.display_name));
        return;
    }
    if (const MapZone* zone = zone_at(client.state.position); zone != nullptr && zone->no_vehicles) {
        notify(client.entity, std::format("Vehicles and mounts can't be called in {}", zone->name));  // T9
        return;
    }
    if (client.state.vehicle >= 0) {
        return;
    }
    // Beside its owner, on their right, facing their way.
    const VehicleClass& vehicle = *cls;
    Vehicle v;
    v.id = next_entity_++;
    v.cls = int(cls - classes.begin());
    v.owner = client.entity;
    v.team = client.team;
    v.health = vehicle.max_health;
    // Its hull: its grade's (a Shipwright's craft), and Reinforced Hulls'.
    v.hull = vehicle_hull_factor(item.grade);
    if (const std::string hull = item_json_field(item.color_json, "hull"); !hull.empty()) {
        try {
            v.hull *= std::clamp(std::stod(hull), 0.5, 1.0);
        } catch (const std::exception&) {
        }
    }
    Vec3 at = vehicle_to_world(client.state.position, client.state.yaw, {-(vehicle.bounds_max.x + 1.2), 0, 0});
    if (world_.raycast(client.state.position + Vec3{0, 1, 0}, at + Vec3{0, 1, 0})) {
        at = vehicle_to_world(client.state.position, client.state.yaw, {-vehicle.bounds_min.x + 1.2, 0, 0});
    }
    at = world_.clamp(at);
    // On the ground there at about its owner's level, never on what's over
    // it (an awning: as bug report 215's roof over a rider getting off).
    at.y = world_.ground_at(at.x, at.z, client.state.position.y, exit_climb).height +
           (vehicle.kind == VehicleKind::hover ? vehicle.altitude : 0);
    v.state.position = at;
    v.state.yaw = client.state.yaw;
    v.state.vehicle = int8_t(v.cls);
    v.state.grounded = true;
    reset_loadout(v.state, vehicle.loadout, CharacterStats{});
    vehicles_.push_back(v);
    notify(client.entity, std::format("{} called", vehicle.label));
    quest_event(client, "mount", def.id);
}

// Out of the vehicle it rides in: beside it, on the ground, with its own
// weapons again; going fast, thrown clear with its speed (ejecting). The
// vehicle goes on without it (a driver's coasts to a stop).
void GameServer::leave_vehicle(Client& client) {
    const auto classes = vehicle_classes();
    const int cls = client.state.vehicle;
    const int seat = client.state.seat;
    CombatState* stash = stashed_combat(client);  // (their own weapons, set by)
    client.state.vehicle = -1;
    client.state.seat = 0;
    Vehicle* v = seat > 0 ? vehicle_gunned_by(client.entity) : vehicle_of(client.entity);
    if (v == nullptr || cls < 0 || size_t(cls) >= classes.size()) {
        client.state.roll = 0;
        // Blown up or gone under them: their own weapons back all the same.
        // Left with the vehicle's guns', they read as no rounds at all, and
        // the player's ammo stack was deleted (request 341).
        if (stash != nullptr) {
            client.state.combat = *stash;
            client.remote_chair = -1;
        } else {
            reset_loadout(client.state, loadout_of(client), client.stats);
        }
        return;
    }
    CombatState own;
    if (seat > 0) {
        own = v->gunner_combat[size_t(seat - 1)];
        v->gunners[size_t(seat - 1)] = 0;
    } else {
        v->state = client.state;
        v->state.vehicle = int8_t(v->cls);
        v->state.seat = 0;
        v->driver = 0;
        own = v->driver_combat;
    }
    const Vec3 carried = v->state.velocity;
    // (Riding, `roll` was the vehicle's bank, which stays with it: on foot,
    // left over, it was a dodge roll of that many seconds.)
    client.state.roll = 0;
    const VehicleClass& vehicle = classes[size_t(cls)];
    if (client.remote_chair >= 0 && conquest_ &&
        size_t(client.remote_chair) < conquest_->battlefield().turret_chairs.size()) {
        const TurretChair& chair = conquest_->battlefield().turret_chairs[size_t(client.remote_chair)];
        client.state.position = chair.position;
        client.state.yaw = float(chair.yaw);
        client.state.velocity = {};
        client.state.combat = own;
        client.state.grounded = true;
        client.state.sprinting = false;
        client.state.energy = client.stats.move.max_energy;
        client.remote_chair = -1;
        return;
    }
    client.remote_chair = -1;
    // Out on its left, clear of its body, else another side clear, at the
    // level of the ground it's on (bug report 215: not on a roof over it).
    client.state.position = vehicle_exit(world_, v->state, vehicle, client.stats.move);
    client.state.velocity = {};
    client.state.combat = own;
    client.state.grounded = true;
    if (std::hypot(carried.x, carried.z) > eject_speed) {
        client.state.velocity = {carried.x, eject_hop, carried.z};
        client.state.grounded = false;
    }
    client.state.sprinting = false;
    client.state.energy = client.stats.move.max_energy;
}

// Damage to a vehicle; at none left it blows up, taking its driver with it.
void GameServer::damage_vehicle(Vehicle& v, double amount, uint32_t attacker, std::vector<Blast>& blasts,
                                bool explosive) {
    if (v.dead_for >= 0 || amount <= 0) {
        return;
    }
    // A Game Master's (docs/GM.md): what it drives isn't hurt either.
    if (const Client* driver = v.driver != 0 ? find(v.driver) : nullptr; driver != nullptr && driver->gm) {
        return;
    }
    // A city battle's spectator hurts nothing (bug report 43).
    if (const Client* by = attacker != 0 ? find(attacker) : nullptr; by != nullptr && by->spectating) {
        return;
    }
    // In the open world, a player's vehicle is hurt by another player only
    // where they may hurt its rider (or, empty, its owner): a bounty, or
    // flagged for different sides (docs/CITY_BATTLES.md). One who's gone
    // (their auto-turret or mine left behind) may hurt no one's: anyone but
    // an NPC is asked (pvp_allowed), a capital ship's guns too.
    if (!conquest_ && !config_.pvp_enabled && attacker != 0 && find_npc(attacker) == nullptr) {
        const uint32_t rider = v.driver != 0 ? v.driver : v.owner;
        if (rider != 0 && rider != attacker && find(rider) != nullptr && !pvp_allowed(attacker, rider)) return;
    }
    // A city battle's (Part 4): empty, hurt only by another side's fighters.
    // A capital ship's guns (C9) likewise, and not by another ship's guns.
    if (!conquest_ && (v.city_spawn >= 0 || v.city_gun >= 0) && v.driver == 0 && attacker != 0) {
        if (const Client* a = find(attacker); a != nullptr && (a->battle_side < 0 || a->battle_side == v.team)) return;
        if (v.city_gun >= 0 && city_gun_side(attacker) >= 0) return;
    }
    // A Pilot's Flares: explosives do nothing for a moment.
    if (const Client* driver = explosive && v.driver != 0 ? find(v.driver) : nullptr) {
        for (const TimedEffect& e : driver->spec.effects) {
            if (e.flags & effect_flag::vehicle_flare) return;
        }
    }
    amount *= gunnery(attacker);
    amount *= vehicle_damage_factor(v.driver);  // A Pilot's Evasive Maneuvers, Reactor Tuning, Armored Hull
    amount *= v.hull;                           // a speeder's grade and Reinforced Hulls
    amount = shield_vehicle(v, amount);         // a ship's shield first (docs/SHIPS.md)
    const double hull_before = v.health;
    v.health = std::max(0.0, v.health - amount);
    events_.push_back({net::CombatEvent::hit, attacker, v.id, float(amount)});
    // Hurting a vehicle hurts its crew toward an assist (assists.h, bug
    // report 165): the share of its hull it took, of their health. A city
    // battle's too (bug report 326: tally_assist, city_battle_foes).
    if ((conquest_ || city_battle_) && amount > 0) {
        const auto hulls = vehicle_classes();
        const double most = size_t(v.cls) < hulls.size() ? hulls[size_t(v.cls)].max_health : 0.0;
        if (most > 0) {
            const auto crew_hurt = [&](uint32_t entity) {
                if (Client* crew = entity != 0 ? find(entity) : nullptr) {
                    tally_assist(*crew, attacker, amount / most * crew->stats.max_health);
                }
            };
            crew_hurt(v.driver);
            for (const uint32_t g : v.gunners) crew_hurt(g);
            // Heavy Weapons: 6 u for a vehicle's worth of hull dealt to the
            // other side (docs/XP_BALANCE.md, Part 8: its chances are fewer).
            // In a city battle, a player's (not a bot's) on another side's
            // vehicle: its driver's side, else the battle's own vehicle's.
            const Client* rider = v.driver != 0 ? find(v.driver) : nullptr;
            const bool city_own = v.city_spawn >= 0 || v.city_gun >= 0;
            const int side = conquest_ ? (rider != nullptr ? rider->team : v.team)
                             : rider != nullptr ? rider->battle_side
                             : city_own         ? v.team
                                                : -1;
            const auto foe = [&](const Client& by) {
                return conquest_ ? !allied(by.team, side) : !by.bot && by.battle_side >= 0 && by.battle_side != side;
            };
            if (Client* by = attacker != 0 ? find(attacker) : nullptr; by != nullptr && side >= 0 && foe(*by)) {
                if (const std::string held = credit_profession(*by); held == "heavy_weapons") {
                    const double dealt = std::min(amount, hull_before) / most;
                    const XpSource xp_from(*this, "vehicle");
                    earn_profession_xp(*by, held, battle_units_xp(*by, held, battle_vehicle_damage_units * dealt));
                }
            }
        }
    }
    if (v.health > 0) {
        return;
    }
    const auto classes = vehicle_classes();
    const VehicleClass& cls = classes[size_t(v.cls)];
    say(std::format("a {} was destroyed", cls.label));
    events_.push_back({net::CombatEvent::kill, attacker, v.id, 0});
    award_vehicle_destroyed(attacker, v);
    v.dead_for = 0;
    if (Client* owner = v.owner != 0 && (conquest_ || v.pad >= 0) ? find(v.owner) : nullptr) {
        owner->summon_ready_at = perk_clock() + summon_cooldown;  // its next ship's wait
    }
    if (v.spawn >= 0 && size_t(v.spawn) < spawn_wait_.size()) {
        spawn_wait_[size_t(v.spawn)] = conquest_->battlefield().vehicle_spawns[size_t(v.spawn)].respawn_time;
    }
    if (v.driver != 0) {
        if (Client* driver = find(v.driver)) {
            v.state = driver->state;
            // A Pilot's Ejection Seat: thrown clear alive (not into space), the blast mostly kept off.
            const bool eject = driver->life == Life::alive && granted(*driver, "pilot", "ejection_seat") &&
                               !(conquest_ && conquest_->battlefield().is_space());
            leave_vehicle(*driver);
            if (eject) {
                driver->state.velocity.y = std::max(driver->state.velocity.y, 9.0);
                driver->state.grounded = false;
                give_effect(*driver, {"pl_ejected", "Ejected", driver->entity, 2, 2,
                                      {{Stat::mitigation_explosive, 1.0, 1.0}}});
                notify(driver->entity, "Ejected!");
            } else {
                kill(*driver, attacker, cls.kind == VehicleKind::flyer);
            }
        }
        v.driver = 0;
    }
    for (uint32_t& g : v.gunners) {
        if (Client* gunner = g != 0 ? find(g) : nullptr) {
            leave_vehicle(*gunner);
            kill(*gunner, attacker, cls.kind == VehicleKind::flyer);
        }
        g = 0;
    }
    Blast blast;
    blast.bolt.owner = attacker;
    blast.bolt.team = -1;
    blast.bolt.weapon = net::vehicle_explosion_weapon;
    blast.at = v.state.position + Vec3{0, cls.height() * 0.5, 0};
    blast.normal = {0, 1, 0};
    blast.vehicle = v.cls;
    blast.credit = credit_;
    blasts.push_back(blast);
}

} // namespace swbfo::core
