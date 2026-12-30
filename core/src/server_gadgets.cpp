// Battlefront II's weapons beyond bolts, rockets and grenades: cones
// (flamethrowers, the incinerator, the arc caster), homing and guided
// missiles, and the tactical gadgets (detpacks, recon droids, the fusion
// cutter, the stealth field). docs/WEAPONS.md, Battlefront II's weapons.

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>

#include "swbfo/core/aim_assist.h"
#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

constexpr double degrees = std::numbers::pi / 180.0;

Vec3 normalized(Vec3 v) {
    const double length = v.length();
    return length > 1e-9 ? v * (1.0 / length) : Vec3{0, 0, -1};
}

// Where a soldier's looking: the first thing along their aim within `reach` m
// (from their own body's eyes, where their shots leave from).
Vec3 aim_point(const World& world, const MoveState& state, double reach, const BodySize& body) {
    const Vec3 eye = state.position + Vec3{0, eye_height_of(state, body), 0};
    const Vec3 end = eye + aim_direction(state.yaw, state.pitch) * reach;
    if (const auto hit = world.raycast_hit(eye, end)) {
        return eye + (end - eye) * hit->t;
    }
    return end;
}

// Whether a blow going `way` takes a target facing `yaw` from behind (as server.cpp's).
bool from_behind(Vec3 way, float yaw) {
    const double length = std::hypot(way.x, way.z);
    if (length < 1e-6) return false;
    const double facing = (way.x * -std::sin(double(yaw)) + way.z * -std::cos(double(yaw))) / length;
    return facing > 0.5;
}

// The stealth field's effect, by its id (an ability's cloak is another).
constexpr const char* stealth_effect_id = "stealth_field";

} // namespace

void GameServer::fire_cone(Client& shooter, const Shot& shot, const WeaponDef& weapon, double rewind) {
    if (conquest_ && conquest_->state().phase == Phase::ended) {
        return;
    }
    const Vec3 aim = shot.directions.empty() ? aim_direction(shooter.state.yaw, shooter.state.pitch) : shot.directions[0];
    const double reach = weapon.cone_length;
    // ASSUMPTION: ConeAngle is the cone's whole width (the incinerator's 45
    // degrees: 22.5 either side of the aim).
    const double cos_half = std::cos(std::clamp(weapon.cone_angle, 1.0, 180.0) * 0.5 * degrees);
    const double amount = weapon.cone_max_damage > weapon.damage
                              ? weapon.damage + (weapon.cone_max_damage - weapon.damage) * shot.charge
                              : weapon.damage;
    const bool pvp_blocked = !conquest_ && !config_.pvp_enabled && shooter.team != hostile_npc_team;
    // In the cone, near enough and in sight: how far.
    const auto in_cone = [&](Vec3 center, double radius) -> std::optional<double> {
        const Vec3 d = center - shot.origin;
        const double dist = d.length();
        if (dist > reach + radius) return std::nullopt;
        if (dist > radius && d.dot(aim) / dist < cos_half) return std::nullopt;
        if (shot_hit(shot.origin, center)) return std::nullopt;
        return dist;
    };
    struct Hit {
        double dist = 0;
        Client* client = nullptr;
        Npc* npc = nullptr;
        RangeTarget* target = nullptr;
        Vehicle* vehicle = nullptr;
        Vec3 at;
    };
    std::vector<Hit> hits;
    for (Client& target : clients_) {
        const bool teammate = allied(shooter.team, target.team) && !config_.friendly_fire;
        if (target.entity == shooter.entity || target.life != Life::alive || teammate || shielded_by_vehicle(target) ||
            (pvp_blocked && !pvp_allowed(shooter.entity, target.entity))) {
            continue;
        }
        // (Its own body's chest and girth: body.h.)
        const BodySize body = target.body.posed(target.state);
        const Vec3 chest = body_at(target, double(tick_) - rewind) + Vec3{0, body.at(1.1), 0};
        if (const auto dist = in_cone(chest, body.radius)) {
            hits.push_back({*dist, &target, nullptr, nullptr, nullptr, chest});
        }
    }
    if (shooter.team != hostile_npc_team) {
        for (Npc& npc : npcs_) {
            if (npc.hidden || npc.actor_kind < 2 || npc.life != Life::alive) continue;
            if (npc.gate && !gate_open(npc.gate.get(), shooter.entity)) continue;  // (not theirs: admin report 348)
            const Vec3 chest = npc.state.position + Vec3{0, npc.hit_lift + npc.hit_height * 0.5, 0};
            if (const auto dist = in_cone(chest, npc.hit_radius)) hits.push_back({*dist, nullptr, &npc, nullptr, nullptr, chest});
        }
    }
    for (RangeTarget& target : targets_) {
        if (!target.alive) continue;
        const Vec3 chest = target.position + Vec3{0, 1.0, 0};
        if (const auto dist = in_cone(chest, hit_radius)) hits.push_back({*dist, nullptr, nullptr, &target, nullptr, chest});
    }
    for (Vehicle& v : vehicles_) {
        if (v.dead_for >= 0 || (allied(shooter.team, v.team) && !config_.friendly_fire)) continue;
        const Vec3 middle = v.state.position + Vec3{0, 1.0, 0};
        if (const auto dist = in_cone(middle, 2.0)) hits.push_back({*dist, nullptr, nullptr, nullptr, &v, middle});
    }
    if (shooter.spectating) hits.clear();  // a city battle's spectator's: its streaks only, faint (bug report 56)
    std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.dist < b.dist; });
    if (weapon.max_targets > 0 && hits.size() > size_t(weapon.max_targets)) {
        hits.resize(size_t(weapon.max_targets));
    }
    std::vector<Blast> blasts;
    for (const Hit& hit : hits) {
        if (hit.client != nullptr) {
            Client& target = *hit.client;
            const double share = target.stats.max_health > 0 ? target.health / target.stats.max_health : 1;
            damage(target,
                   perk_shot_damage(&shooter, shot.weapon, weapon, amount, false, share,
                                    from_behind(target.state.position - shooter.state.position, target.state.yaw)),
                   weapon.damage_type, shooter.entity, weapon.shield_disrupt, weapon.shield_factor,
                   weapon.armor_factor);
            give_hit_effect(weapon, shooter.entity, target);
            perk_hit(shooter, shot.weapon, {target.entity, &target, nullptr, hit.dist, false, target.life != Life::alive});
        } else if (hit.npc != nullptr) {
            Npc& npc = *hit.npc;
            const double share = npc.max_health > 0 ? npc.health / npc.max_health : 1;
            damage_npc(npc, perk_shot_damage(&shooter, shot.weapon, weapon, amount, false, share), weapon.damage_type,
                       shooter.entity);
            give_hit_effect(weapon, shooter.entity, npc);
            perk_hit(shooter, shot.weapon, {npc.entity, nullptr, &npc, hit.dist, false, npc.life != Life::alive});
        } else if (hit.target != nullptr) {
            damage_target(*hit.target, amount, weapon.damage_type, shooter.entity);
        } else if (hit.vehicle != nullptr) {
            damage_vehicle(*hit.vehicle, amount * weapon.vehicle_factor, shooter.entity, blasts);
        }
        impacts_.push_back({shooter.entity, uint8_t(shot.weapon), hit.at, normalized(shot.origin - hit.at), true});
    }
    for (size_t i = 0; i < blasts.size(); ++i) {
        const Blast blast = blasts[i];
        explode(blast, blasts);
    }
    // What everyone sees (and hears): a few harmless streaks through the
    // cone, its flame or its arc, the length of it.
    for (const Vec3& direction : cone_streaks(aim, weapon)) {
        Bolt bolt;
        bolt.id = next_bolt_++;
        bolt.owner = shooter.entity;
        bolt.team = shooter.team;
        bolt.weapon = uint8_t(shot.weapon);
        bolt.position = shot.origin;
        bolt.def = weapon;
        bolt.def.projectile = Projectile::bolt;
        bolt.velocity = direction * (std::max(1.0, reach) / cone_streak_life);
        bolt.life = cone_streak_life;
        bolt.visual = true;
        bolts_.push_back(bolt);
    }
}

bool GameServer::may_repair(const Client& shooter, const Vehicle& v) const {
    if (conquest_) return allied(shooter.team, v.team);
    // The open world (bug report 210: no one has a side here, so asking
    // allied() mended nothing, a player's own parked ship included).
    if (v.owner != 0 && v.owner == shooter.entity) return true;
    if (v.team >= 0) return shooter.battle_side >= 0 && shooter.battle_side == v.team;  // a city battle's
    const uint32_t rider = v.driver != 0 ? v.driver : v.owner;
    return rider != 0 && find(rider) != nullptr && !pvp_allowed(shooter.entity, rider);
}

bool GameServer::set_vehicle_health(uint32_t id, double health) {
    const auto classes = vehicle_classes();
    for (Vehicle& v : vehicles_) {
        if (v.id != id || v.dead_for >= 0 || size_t(v.cls) >= classes.size()) continue;
        v.health = std::clamp(health, 0.0, classes[size_t(v.cls)].max_health);
        return true;
    }
    return false;
}

double GameServer::fire_repair(Client& shooter, const Shot& shot, const WeaponDef& weapon) {
    // ASSUMPTION: what it mends must be within its reach and roughly ahead
    // (60 degrees either side), the nearest first: an allied vehicle or
    // turret, a health or ammo droid (rebuilt if destroyed), what the
    // battlefield lets be destroyed (rebuilt too: a console, a barricade;
    // not by a side that wants it down), a droid companion, or one's own
    // side's placed gadget.
    const Vec3 aim = shot.directions.empty() ? aim_direction(shooter.state.yaw, shooter.state.pitch) : shot.directions[0];
    const double reach = std::max(1.0, weapon.cone_length);
    const double amount = std::max(0.0, weapon.heal);
    const auto ahead = [&](Vec3 at, double radius) -> std::optional<double> {
        const Vec3 d = at - shot.origin;
        const double dist = d.length();
        if (dist > reach + radius) return std::nullopt;
        if (dist > radius && d.dot(aim) / dist < 0.5) return std::nullopt;
        return dist;
    };
    double best = 1e9;
    std::function<double()> mend;  // what it mends, returning the share of a use's mending that went in
    const auto classes = vehicle_classes();
    // A ship's derived class (docs/SHIPS.md) mends as much more a use as its
    // parts give it more health, so it's whole in its chassis's own time
    // (bug report 210: an Armor part's hull made a ship slower to mend).
    const size_t own = (config_.battlefield ? config_.battlefield->vehicles : config_.world_vehicles).size();
    const auto stock_health = [&](size_t cls) {
        if (cls >= own && cls - own < derived_.size()) {
            const int base = derived_[cls - own].first;
            if (base >= 0 && size_t(base) < classes.size()) return classes[size_t(base)].max_health;
        }
        return classes[cls].max_health;
    };
    for (Vehicle& v : vehicles_) {
        if (v.dead_for >= 0 || size_t(v.cls) >= classes.size() || !may_repair(shooter, v)) continue;
        const VehicleClass& cls = classes[size_t(v.cls)];
        const double top = cls.max_health;
        if (v.health >= top) continue;
        // Aimed at anywhere on its body within reach (a ship's wider than
        // the old 2.5 m about its middle), else near its middle.
        std::optional<double> d;
        if (const auto t = segment_hits_vehicle(shot.origin, shot.origin + aim * reach, v.state.position, v.state.yaw, cls,
                                                v.state.pitch, v.state.roll, landed_box(cls, v.state))) {
            d = *t * reach;
        } else {
            d = ahead(v.state.position + Vec3{0, 1.0, 0}, 2.5);
        }
        if (d && *d < best) {
            best = *d;
            const double stock = stock_health(size_t(v.cls));
            const double use = amount * (stock > 0 && top > stock ? top / stock : 1.0);
            mend = [&v, top, use] {
                const double was = v.health;
                v.health = std::min(top, v.health + use);
                return use > 0 ? (v.health - was) / use : 0.0;
            };
        }
    }
    if (conquest_) {
        const auto& stations = conquest_->battlefield().powerups;
        for (size_t i = 0; i < stations.size(); ++i) {
            if (const auto d = ahead(stations[i].position + Vec3{0, 0.8, 0}, PowerupStation::hit_radius); d && *d < best) {
                if (conquest_->repair_powerup(i, 0)) {  // (only one that's damaged)
                    best = *d;
                    mend = [this, i, amount] { return conquest_->repair_powerup(i, amount) ? 1.0 : 0.0; };
                }
            }
        }
        const auto& objects = conquest_->battlefield().destructibles;
        for (size_t i = 0; i < objects.size(); ++i) {
            if (!conquest_->repair_destructible(i, shooter.team, 0)) continue;
            if (const auto d = ahead(objects[i].nearest(shot.origin), 0.5); d && *d < best) {
                best = *d;
                const int team = shooter.team;
                mend = [this, i, team, amount] { return conquest_->repair_destructible(i, team, amount) ? 1.0 : 0.0; };
            }
        }
    }
    for (const ActiveCompanion& c : companions_) {
        Npc* npc = find_npc(c.entity);
        if (npc == nullptr || npc->life != Life::alive || npc->health >= npc->max_health) continue;
        const Client* owner = find(c.owner);
        if (owner == nullptr || !c.template_id.starts_with("droid_")) continue;
        // (In the open world: one's own droid, or one whose owner they couldn't fight.)
        const bool friendly = conquest_ ? allied(shooter.team, owner->team)
                                        : owner->entity == shooter.entity || !pvp_allowed(shooter.entity, owner->entity);
        if (!friendly) continue;
        if (const auto d = ahead(npc->state.position + Vec3{0, 0.8, 0}, npc->hit_radius); d && *d < best) {
            best = *d;
            mend = [npc, amount] {
                const double was = npc->health;
                npc->health = std::min(npc->max_health, npc->health + amount);
                return amount > 0 ? (npc->health - was) / amount : 0.0;
            };
        }
    }
    for (Bolt& mine : mines_) {
        const double top = mine.def.deploy_health > 0 ? mine.def.deploy_health : mine_health;
        const bool friendly = conquest_ ? allied(shooter.team, mine.team) : mine.owner == shooter.entity;
        if (!friendly || mine.health >= top) continue;
        if (const auto d = ahead(mine.position, 0.5); d && *d < best) {
            best = *d;
            mend = [&mine, top, amount] {
                const double was = mine.health;
                mine.health = std::min(top, mine.health + amount);
                return amount > 0 ? (mine.health - was) / amount : 0.0;
            };
        }
    }
    if (!mend) return 0;
    const double mended = std::clamp(mend(), 0.0, 1.0);
    impacts_.push_back({shooter.entity, uint8_t(shot.weapon), shot.origin + aim * std::min(best, reach), Vec3{0, 1, 0}, false});
    return mended;
}

void GameServer::release_gadget(Client& shooter, int slot, const WeaponDef& weapon) {
    if (!weapon.remote_detonate && !weapon.drone) {
        return;  // (a stealth field: sync_gadgets takes it off)
    }
    const bool harmless = conquest_ && conquest_->state().phase == Phase::ended;
    std::vector<Blast> blasts;
    const auto mine_of = [&](const Bolt& bolt) {
        return bolt.owner == shooter.entity && bolt.weapon == slot && (bolt.def.remote_detonate || bolt.def.drone);
    };
    for (std::vector<Bolt>* list : {&bolts_, &mines_}) {
        std::erase_if(*list, [&](const Bolt& bolt) {
            if (!mine_of(bolt) || bolt.visual) return false;
            blasts.push_back({bolt, bolt.position, {0, 1, 0}, false});
            return true;
        });
    }
    if (harmless) {
        return;
    }
    for (size_t i = 0; i < blasts.size(); ++i) {
        const Blast blast = blasts[i];
        explode(blast, blasts);
    }
}

void GameServer::sync_gadgets(Client& client) {
    const bool on_foot = client.state.vehicle < 0;
    const WeaponDef* gadget = on_foot ? weapon_in_slot(loadout_of(client), secondary_slot) : nullptr;
    WeaponState& state = client.state.combat.weapons[secondary_slot];
    // A detpack set off some other way, a droid brought down: nothing's out.
    if (gadget != nullptr && state.out && (gadget->remote_detonate || gadget->drone)) {
        bool any = false;
        for (const std::vector<Bolt>* list : {&bolts_, &mines_}) {
            for (const Bolt& bolt : *list) {
                any = any || (bolt.owner == client.entity && bolt.weapon == secondary_slot && !bolt.visual &&
                              (bolt.def.remote_detonate || bolt.def.drone));
            }
        }
        if (!any) state.out = false;
    }
    const bool cloaked = gadget != nullptr && gadget->projectile == Projectile::cloak && state.out &&
                         client.life == Life::alive;
    const auto it = std::find_if(client.spec.effects.begin(), client.spec.effects.end(),
                                 [](const TimedEffect& e) { return e.id == stealth_effect_id; });
    const bool shown = it != client.spec.effects.end();
    if (cloaked && !shown) {
        TimedEffect e;
        e.id = stealth_effect_id;
        e.name = "Stealth Field";
        e.source = client.entity;
        e.remaining = e.duration = 3600;  // (as long as it's on)
        e.flags = effect_flag::cloaked;
        give_effect(client, std::move(e));
        std::erase_if(marks_, [&](const Mark& m) { return m.entity == client.entity; });
    } else if (!cloaked && shown) {
        client.spec.effects.erase(it);
        ++client.spec.revision;
        client.spec.sync_tick = 0;
    }
    // A stealth field near enemies (docs/XP_BALANCE.md 4.5): 1 u once in
    // use_repeat_seconds while one's within 30 m, at its level.
    if (cloaked && config_.professions != nullptr) {
        if (const ProfessionDef* p = config_.professions->for_archetype(gadget->archetype)) {
            const uint32_t e = enemy_within(client, client.state.position, 30.0);
            if (e != 0 && fresh_use(client, "stealth_field", 0)) pay_use(client, p->id, 1.0, use_level(e));
        }
    }
}

uint32_t GameServer::missile_lock(const Client& shooter, Vec3 origin, Vec3 direction, double range,
                                  bool airborne_only) const {
    // ASSUMPTION: Battlefront locks on over LockTime while the crosshair is
    // on a vehicle; ours locks at once on the enemy vehicle nearest the aim
    // within 5 degrees of it (the crosshair on it), in sight. (It was 12:
    // a rocket aimed at a soldier swung off to a vehicle beside them.)
    // Never a called speeder or mount in the open world (anyone's, the
    // shooter's own parked beside them included: "no team" isn't an enemy),
    // nor an empty vehicle no side holds.
    const double cos_cone = std::cos(5 * degrees);
    uint32_t best = 0;
    double best_cos = cos_cone;
    const auto classes = vehicle_classes();
    for (const Vehicle& v : vehicles_) {
        if (v.dead_for >= 0 || allied(shooter.team, v.team)) continue;
        if (airborne_only && (v.cls < 0 || size_t(v.cls) >= classes.size() ||
                              !airborne_craft(classes[size_t(v.cls)], v.state.grounded))) {
            continue;
        }
        if (v.owner != 0 || (v.team < 0 && v.driver == 0)) continue;
        const Vec3 d = v.state.position + Vec3{0, 1.0, 0} - origin;
        const double dist = d.length();
        if (dist < 1e-3 || dist > range) continue;
        const double c = d.dot(direction) / dist;
        if (c > best_cos && !shot_hit(origin, v.state.position + Vec3{0, 1.0, 0})) {
            best_cos = c;
            best = v.id;
        }
    }
    return best;
}

void GameServer::steer_missile(Bolt& bolt, double dt) const {
    const WeaponDef& def = bolt.def;
    if (def.turn_rate <= 0) return;
    std::optional<Vec3> target;
    if (def.guided) {
        // Remote rockets: wherever their firer's looking.
        const Client* owner = find(bolt.owner);
        if (owner != nullptr && owner->life == Life::alive && owner->state.vehicle < 0) {
            target = aim_point(world_, owner->state, 400, owner->body);
        }
    } else if (bolt.homing != 0) {
        for (const Vehicle& v : vehicles_) {
            if (v.id == bolt.homing && v.dead_for < 0) target = v.state.position + Vec3{0, 1.0, 0};
        }
    }
    if (!target) return;
    const double speed = bolt.velocity.length();
    if (speed < 1e-6) return;
    const Vec3 dir = bolt.velocity * (1.0 / speed);
    const Vec3 want = normalized(*target - bolt.position);
    const double c = std::clamp(dir.dot(want), -1.0, 1.0);
    const double angle = std::acos(c);
    const double turn = def.turn_rate * dt;
    Vec3 next = want;
    if (angle > turn) {
        // Turned `turn` of the way, in the plane of the two.
        const Vec3 across = normalized(want - dir * c);
        next = dir * std::cos(turn) + across * std::sin(turn);
    }
    bolt.velocity = next * speed;
}

void GameServer::advance_drone(Bolt& drone, double dt) {
    // A recon droid: it hovers `hover` m up, flying toward where its user
    // looks (as far as 40 m off) at Battlefront's droid's pace, and stops
    // short of walls. Without its user it's done.
    constexpr double hover = 2.0;
    constexpr double speed = 6.0;  // ASSUMPTION: the droid's ForwardSpeed 3.5 is its own driver's; ours follows the aim
    const Client* owner = find(drone.owner);
    if (owner == nullptr || owner->life != Life::alive) {
        drone.life = 0;
        return;
    }
    Vec3 goal = aim_point(world_, owner->state, 40, owner->body);
    Vec3 step = goal - drone.position;
    step.y = 0;
    const double far = step.length();
    Vec3 next = drone.position;
    if (far > 1.0) {
        next = drone.position + step * (std::min(far - 1.0, speed * dt) / far);
    }
    next.y = world_.support_at(next.x, next.z, next.y + 1.0, hover + 1.0).height + hover;
    if (shot_hit(drone.position, next)) {
        next = drone.position;
    }
    drone.velocity = (next - drone.position) * (1.0 / dt);
    drone.position = next;
}

} // namespace swbfo::core
