// Triggered trainer perks on the server (docs/PERKS.md, Triggers). The
// shared simulation (combat.cpp) runs the stances and what it sees itself (a
// roll begun, an overheat); here are the events only the server knows: hits
// and kills, a Deflector Shield broken, low health, a while unhurt, a killing
// blow, a hit of some type. They start a perk's timer in the character's
// state (sent back to its client like the rest of it) or act at once. And
// some of the perks' own mechanics: staggers and knockback (less what the
// target resists), the shoulder charge, how far outlaws notice you from.
#include <algorithm>
#include <cmath>
#include <format>

#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

// How long a held condition (low health, unhurt) keeps its perk going after
// it last held: it's renewed every tick while it does.
constexpr float held_for = 0.25f;

// A weapon perk is for its weapons; an armor perk (no slots) for any.
bool for_slot(const TriggeredPerk& p, int slot) {
    return slot >= 0 && slot < weapon_slots && (p.slots == 0 || (p.slots & (1u << slot)) != 0);
}

// Hits this close together are one burst's (the elite rifles' three, 0.08 s
// apart; Han's two, 0.1): under any burst gun's wait for its next.
constexpr double burst_window = 0.3;

bool has_opening(const Loadout& lo) {
    return std::any_of(lo.triggered.begin(), lo.triggered.end(),
                       [](const TriggeredPerk& p) { return p.trigger == PerkTrigger::opening; });
}

double multiply_of(std::span<const StatModifier> mods, Stat stat) {
    double m = 1;
    for (const StatModifier& mod : mods) {
        if (mod.stat == stat) m *= mod.multiply;
    }
    return m;
}

} // namespace

double GameServer::perk_clock() const {
    return double(tick_) / config_.tick_rate;
}

bool GameServer::in_combat(const Client& client) const {
    const double now = perk_clock();
    return now - client.last_hurt_at < out_of_combat_delay || now - client.perks.last_hit < out_of_combat_delay;
}

CharacterStats GameServer::active_stats(const Client& client) const {
    const Loadout& lo = loadout_of(client);
    CharacterStats stats = perk_stats(client.stats, lo, client.state);
    for (size_t i = 0; i < lo.triggered.size(); ++i) {
        const TriggeredPerk& p = lo.triggered[i];
        if (p.resist > 0 && perk_active(lo, client.state, i)) {  // Adaptive Plating: the type that struck
            double& r = stats.mitigation_by_type[size_t(client.perks.resist_type)];
            r = std::min(max_mitigation, r + p.resist);
        }
    }
    return stats;
}

void GameServer::perk_act(Client& client, const TriggeredPerk& p, int slot) {
    MoveState& state = client.state;
    const Loadout& lo = loadout_of(client);
    const int weapon = slot >= 0 && slot < weapon_slots ? slot : int(state.combat.weapon);
    if (p.stamina > 0) {
        state.energy = std::min(active_stats(client).move.max_energy, state.energy + p.stamina);
    }
    if (p.shield > 0 && client.stats.shield_capacity > 0) {
        client.shield = std::min(client.stats.shield_capacity, client.shield + p.shield * client.stats.shield_capacity);
    }
    if (p.cool > 0) {
        // Heat off (Rhythm's 0.03 a hit, Deadeye's all of it); an overheated
        // gun still fires again only once it's at its threshold. (Bug report
        // 213: any heat off ended the lockout, so a rifle with Rhythm whose
        // bolts kept landing never stopped.)
        WeaponState& w = state.combat.weapons[size_t(weapon)];
        w.heat = float(std::max(0.0, w.heat - p.cool));
        const WeaponDef* def = weapon_in_slot(lo, weapon);
        if (w.overheated && w.heat <= (def != nullptr ? def->heat_threshold : 0.0)) w.overheated = false;
        // On a gun with a clip, all its heat is a full clip; less, a shot's
        // rounds put back in from what's carried.
        if (def != nullptr && def->rounds_per_clip > 0) {
            if (p.cool >= 1) {
                reload_now(state, lo, weapon);
            } else {
                load_rounds(state, lo, weapon, std::max(1, def->shots_per_salvo));
            }
        }
    }
    if (p.reload) {
        reload_now(state, lo, weapon);
    }
    if (p.fuel > 0) {  // its jetpack's tank: the tactical's heat, spent (step_jetpack)
        const WeaponDef* jet = weapon_in_slot(lo, secondary_slot);
        if (jet != nullptr && jet->projectile == Projectile::jet) {
            WeaponState& tank = state.combat.weapons[size_t(secondary_slot)];
            tank.heat = float(std::max(0.0, tank.heat - p.fuel));
            tank.overheated = 1.0 - tank.heat < jet->jet_fuel_min;
        }
    }
    if (!p.ally.empty()) {  // its user, and its side near it (out of a match: its user's group)
        const auto group = !conquest_ && groups_ ? groups_->group_of(client.name) : std::nullopt;
        const auto grouped = [&](const std::string& name) {
            return group && std::find(group->members.begin(), group->members.end(), name) != group->members.end();
        };
        for (Client& ally : clients_) {
            if (ally.life != Life::alive || ally.spectating) continue;
            if (&ally != &client) {
                if ((ally.state.position - state.position).length() > p.ally_radius) continue;
                if (conquest_ ? !allied(ally.team, client.team) : !grouped(ally.name)) continue;
            }
            TimedEffect e;
            e.id = "perk:" + p.id;
            e.name = p.name;
            e.source = client.entity;
            e.remaining = e.duration = p.ally_duration;
            e.modifiers = p.ally;
            give_effect(ally, std::move(e));
        }
    }
    if (p.recharge) {
        client.shield_recharge_timer = 0;
    }
    if (p.cloak > 0) {
        TimedEffect e;
        e.id = "perk:" + p.id;
        e.name = "Cloaked";
        e.source = client.entity;
        e.remaining = e.duration = p.cloak;
        e.flags = effect_flag::cloaked;
        give_effect(client, std::move(e));
    }
}

double GameServer::perk_shot_damage(const Client* shooter, int slot, const WeaponDef& weapon, double base, bool headshot,
                                    double target_share, bool behind, bool crit) {
    const double roll = random_unit();
    const double flank = behind ? weapon.flank_multiplier : 1.0;  // Flanker
    if (crit) {  // a riposte
        return hit_damage(weapon, base, headshot, 1.0) * weapon.crit_multiplier * flank;
    }
    if (shooter != nullptr && shooter->state.vehicle < 0) {
        for (const TriggeredPerk& p : loadout_of(*shooter).triggered) {
            // Execution: a hit on the badly hurt is a critical hit.
            if (p.trigger == PerkTrigger::target_low_health && p.crit && for_slot(p, slot) && target_share < p.below) {
                return hit_damage(weapon, base, headshot, 1.0) * weapon.crit_multiplier * flank;
            }
        }
    }
    return hit_damage(weapon, base, headshot, roll) * flank;
}

bool GameServer::take_draw(Client& shooter, int slot) {
    if (!shooter.perks.drawn || shooter.state.vehicle >= 0) return false;
    shooter.perks.drawn = false;
    const Loadout& lo = loadout_of(shooter);
    for (size_t i = 0; i < lo.triggered.size(); ++i) {
        const TriggeredPerk& p = lo.triggered[i];
        if (p.trigger != PerkTrigger::draw || !p.crit || !for_slot(p, slot)) continue;
        if (!start_perk(lo, shooter.state, i)) continue;  // (cooling down)
        perk_fired(shooter, i);
        return true;
    }
    return false;
}

double GameServer::opening_factor(Client* shooter, int slot, uint32_t target) {
    if (shooter == nullptr || shooter->life != Life::alive || shooter->state.vehicle >= 0) return 1;
    const Loadout& lo = loadout_of(*shooter);
    for (size_t i = 0; i < lo.triggered.size(); ++i) {
        const TriggeredPerk& p = lo.triggered[i];
        if (p.trigger != PerkTrigger::opening || !for_slot(p, slot)) continue;
        const double now = perk_clock();
        PerkState::Opening& o = shooter->perks.openings[target];
        if (now - o.hurt < p.after) return 1;  // (they've hurt it: they shot first)
        const bool opens = now - o.last >= p.after;
        if (opens) {
            o.first = now;
            perk_fired(*shooter, i);
        }
        return opens || now - o.first <= burst_window ? p.damage : 1.0;  // (all of its burst)
    }
    return 1;
}

void GameServer::perk_vehicle_hit(uint32_t shooter, int slot, const Vehicle& vehicle) {
    Client* by = find(shooter);
    Client* driver = vehicle.driver != 0 ? find(vehicle.driver) : nullptr;
    if (by == nullptr || driver == nullptr || by->life != Life::alive || by->state.vehicle >= 0 || by == driver ||
        by->spectating || vehicle.dead_for >= 0) {
        return;
    }
    if (allied(by->team, driver->team) && !config_.friendly_fire) return;
    if (!conquest_ && !config_.pvp_enabled && !pvp_allowed(shooter, driver->entity)) return;
    // (Ground vehicles alone: a flyer slowed in the air falls out of the fight.)
    const auto classes = vehicle_classes();
    if (size_t(vehicle.cls) >= classes.size() || classes[size_t(vehicle.cls)].kind == VehicleKind::flyer) return;
    const Loadout& lo = loadout_of(*by);
    for (size_t i = 0; i < lo.triggered.size(); ++i) {
        const TriggeredPerk& p = lo.triggered[i];
        if (p.trigger != PerkTrigger::vehicle_hit || !for_slot(p, slot) || p.target.empty()) continue;
        if (!start_perk(lo, by->state, i)) continue;
        perk_fired(*by, i);
        TimedEffect e;
        e.id = "perk:" + p.id;
        e.name = p.name;
        e.source = shooter;
        e.remaining = e.duration = p.target_duration;
        e.modifiers = p.target;
        e.flags = effect_flag::debuff;
        give_effect(*driver, std::move(e));
    }
}

void GameServer::perk_hit(Client& shooter, int slot, const PerkTarget& target) {
    if (shooter.life != Life::alive || shooter.state.vehicle >= 0 || target.entity == shooter.entity) return;
    const Loadout& lo = loadout_of(shooter);
    const double now = perk_clock();
    PerkState& mine = shooter.perks;
    const bool same_target = target.entity == mine.last_target;
    mine.streak = same_target && now - mine.last_hit <= burst_window ? mine.streak + 1 : 1;
    for (size_t i = 0; i < lo.triggered.size(); ++i) {
        const TriggeredPerk& p = lo.triggered[i];
        if (p.trigger != PerkTrigger::hit || !for_slot(p, slot)) continue;
        if (p.within > 0 && target.distance > p.within) continue;
        if (p.aimed && !target.aimed) continue;  // Spotter: from a shot aimed down the sights
        if (p.headshot && !target.headshot) continue;         // Rallying Shot
        if (p.hits > 0 && mine.streak % p.hits != 0) continue;  // Focused Burst: its whole burst landed
        // Chain: only a hit on the same target soon after the last (Rhythm).
        if (p.chain > 0 && !(same_target && now - mine.last_hit <= p.chain)) continue;
        if (p.chance < 1 && random_unit() >= p.chance) continue;  // Stun Rounds
        if (!start_perk(lo, shooter.state, i)) continue;
        perk_fired(shooter, i);
        perk_act(shooter, p, slot);
        if (p.mark > 0 && !target.killed) {  // Spotter: marked for the shooter's side
            mark_entity(target.entity, conquest_ ? shooter.team : -1, shooter.entity, p.mark, net::FieldMark::marked);
        }
        if (!p.target.empty() && !target.killed) {
            if (target.client != nullptr) {
                TimedEffect e;
                e.id = "perk:" + p.id;
                e.name = "Suppressed";
                e.source = shooter.entity;
                e.remaining = e.duration = p.target_duration;
                e.modifiers = p.target;
                e.flags = effect_flag::debuff;
                give_effect(*target.client, std::move(e));
            } else if (target.npc != nullptr && target.npc->life == Life::alive) {
                const double speed = multiply_of(p.target, Stat::run_speed) * multiply_of(p.target, Stat::sprint_factor);
                if (speed < 1) {
                    npc_base_speed_.try_emplace(target.npc->entity, target.npc->walk_speed, target.npc->run_speed);
                    const std::string id = "perk:" + p.id;
                    bool refreshed = false;
                    for (NpcEffect& e : npc_effects_) {
                        if (e.entity == target.npc->entity && e.id == id) {
                            e.remaining = std::max(e.remaining, p.target_duration);
                            refreshed = true;
                        }
                    }
                    if (!refreshed) {
                        npc_effects_.push_back({target.npc->entity, id, p.target_duration, speed, 0, DamageType::bio,
                                                shooter.entity, false});
                    }
                }
            }
        }
    }
    mine.last_target = target.entity;
    mine.last_hit = now;
    if (has_opening(lo)) mine.openings[target.entity].last = now;
    if (target.killed) perk_kill(shooter, slot, target.headshot);
}

void GameServer::perk_fired(const Client& client, size_t index) {
    events_.push_back({net::CombatEvent::perk, client.entity, uint32_t(index), 0});
}

void GameServer::perk_kill(Client& killer, int slot, bool headshot) {
    const Loadout& lo = loadout_of(killer);
    const double now = perk_clock();
    for (size_t i = 0; i < lo.triggered.size(); ++i) {
        const TriggeredPerk& p = lo.triggered[i];
        const bool fits = p.trigger == PerkTrigger::kill || (p.trigger == PerkTrigger::headshot_kill && headshot);
        if (!fits || !for_slot(p, slot)) continue;
        // Chain: only a kill soon after the last (Chain Breach).
        if (p.chain > 0 && now - killer.perks.last_kill > p.chain) continue;
        if (start_perk(lo, killer.state, i)) {
            perk_fired(killer, i);
            perk_act(killer, p, slot);
        }
    }
    killer.perks.last_kill = now;
}

double GameServer::perk_incoming(Client& victim, double amount, DamageType type, uint32_t attacker) {
    const Loadout& lo = loadout_of(victim);
    if (lo.triggered.empty()) return amount;
    // Taken less while active (Evasion, Ablative, Second Chance); a one-hit
    // perk is spent by it.
    for (size_t i = 0; i < lo.triggered.size(); ++i) {
        const TriggeredPerk& p = lo.triggered[i];
        if (p.damage_taken != 1 && perk_active(lo, victim.state, i)) {
            amount *= p.damage_taken;
            if (p.one_hit) victim.state.perk_time[i] = 0;
        }
    }
    // A hit: unhurt no longer; a hit of a type (Adaptive Plating).
    victim.perks.last_hurt = perk_clock();
    if (attacker != 0 && has_opening(lo)) victim.perks.openings[attacker].hurt = perk_clock();
    for (size_t i = 0; i < lo.triggered.size(); ++i) {
        const TriggeredPerk& p = lo.triggered[i];
        if (p.trigger == PerkTrigger::unhit) {
            victim.state.perk_time[i] = 0;
        } else if (p.trigger == PerkTrigger::hit_by && start_perk(lo, victim.state, i)) {
            perk_fired(victim, i);
            victim.perks.resist_type = type;
            perk_act(victim, p, -1);
        }
    }
    return amount;
}

void GameServer::perk_shield_broken(Client& victim) {
    const Loadout& lo = loadout_of(victim);
    for (size_t i = 0; i < lo.triggered.size(); ++i) {
        const TriggeredPerk& p = lo.triggered[i];
        if (p.trigger == PerkTrigger::shield_broken && start_perk(lo, victim.state, i)) {
            perk_fired(victim, i);
            perk_act(victim, p, -1);
        }
    }
}

bool GameServer::perk_lethal(Client& victim) {
    const Loadout& lo = loadout_of(victim);
    for (size_t i = 0; i < lo.triggered.size(); ++i) {
        const TriggeredPerk& p = lo.triggered[i];
        if (p.trigger != PerkTrigger::lethal || (p.once_per_life && victim.perks.second_chance_used)) continue;
        if (!start_perk(lo, victim.state, i)) continue;
        victim.perks.second_chance_used = victim.perks.second_chance_used || p.once_per_life;
        victim.health = 1;
        perk_fired(victim, i);
        perk_act(victim, p, -1);
        return true;
    }
    return false;
}

void GameServer::update_perks(Client& client) {
    if (client.life != Life::alive) return;
    const Loadout& lo = loadout_of(client);
    if (lo.triggered.empty()) return;
    const double now = perk_clock();
    // The weapon in hand changed: drawn, for its first shot. (The one it
    // spawns with isn't.)
    if (const int held = client.state.vehicle < 0 ? int(client.state.combat.weapon) : client.perks.held;
        held != client.perks.held) {
        client.perks.drawn = client.perks.held >= 0;
        client.perks.held = held;
    }
    // Everyone it hasn't fought in a while forgotten.
    if (client.perks.openings.size() > 64) {
        std::erase_if(client.perks.openings, [&](const auto& o) {
            return now - std::max(o.second.last, o.second.hurt) > 60;
        });
    }
    const double share = client.stats.max_health > 0 ? client.health / client.stats.max_health : 1;
    for (size_t i = 0; i < lo.triggered.size(); ++i) {
        const TriggeredPerk& p = lo.triggered[i];
        // Held conditions: renewed while they hold (Last Stand, Untouchable).
        const bool holds = (p.trigger == PerkTrigger::low_health && share < p.below) ||
                           (p.trigger == PerkTrigger::unhit && now - client.perks.last_hurt >= p.after);
        if (holds) client.state.perk_time[i] = std::max(client.state.perk_time[i], held_for);
    }
}

void GameServer::perk_life_ended(Client& client) {
    client.perks.second_chance_used = false;
    client.perks.last_hurt = perk_clock();
    client.perks.last_target = 0;
    client.perks.riposte_until = -1e9;
    client.perks.combo_count = 0;
    client.perks.held = -1;
    client.perks.drawn = false;
    client.perks.streak = 0;
    client.perks.openings.clear();
}

void GameServer::stagger(Client& client, double seconds) {
    const double kept = seconds * (1.0 - std::clamp(client.stats.stagger_resist, 0.0, 1.0));
    if (kept > 0) client.state.stagger = std::max(client.state.stagger, float(kept));
}

void GameServer::knock_back(Client& client, Vec3 from, double speed) {
    const double resist = loadout_of(client).triggered.empty() ? client.stats.explosion_push_resist
                                                               : active_stats(client).explosion_push_resist;
    speed *= 1.0 - std::clamp(resist, 0.0, max_mitigation);
    if (speed <= 0) return;
    Vec3 away{client.state.position.x - from.x, 0, client.state.position.z - from.z};
    const double length = std::hypot(away.x, away.z);
    away = length > 1e-4 ? away * (1 / length) : Vec3{0, 0, 1};
    away.y = 0.35;  // and off its feet
    client.state.velocity += away * speed;
    client.state.grounded = false;
}

void GameServer::update_charge(Client& client) {
    // Shoulder Charge: sprinting into an enemy (within a body's length ahead)
    // staggers them, and shoves them a little; then it rests a while.
    constexpr double reach = 1.4, rest = 4.0, shove = 4.0;
    if (client.life != Life::alive || client.stats.charge <= 0 || !client.state.sprinting ||
        client.state.vehicle >= 0 || perk_clock() < client.perks.charge_ready) {
        return;
    }
    const Vec3 at = client.state.position;
    const Vec3 fwd{-std::sin(double(client.state.yaw)), 0, -std::cos(double(client.state.yaw))};
    const auto ahead = [&](Vec3 other, double radius) {
        const Vec3 d{other.x - at.x, 0, other.z - at.z};
        const double horiz = std::hypot(d.x, d.z);
        return std::abs(other.y - at.y) < 1.5 && horiz <= reach + radius && horiz > 1e-4 &&
               (d.x * fwd.x + d.z * fwd.z) / horiz >= 0.6;
    };
    const bool pvp_blocked = !conquest_ && !config_.pvp_enabled;
    for (Client& target : clients_) {
        if (target.entity == client.entity || target.life != Life::alive || target.state.vehicle >= 0 ||
            (allied(client.team, target.team) && !config_.friendly_fire) ||
            (pvp_blocked && !pvp_allowed(client.entity, target.entity)) ||
            !ahead(target.state.position, target.body.radius)) {
            continue;
        }
        stagger(target, client.stats.charge);
        knock_back(target, at, shove);
        client.perks.charge_ready = perk_clock() + rest;
        return;
    }
    for (Npc& npc : npcs_) {
        if (npc.hidden || npc.actor_kind < 2 || npc.life != Life::alive || !ahead(npc.state.position, npc.hit_radius) ||
            (npc.gate && !gate_open(npc.gate.get(), client.entity))) {  // (not theirs: admin report 348)
            continue;
        }
        npc.state.stagger = std::max(npc.state.stagger, float(client.stats.charge));
        npc.last_attacker = client.entity;
        client.perks.charge_ready = perk_clock() + rest;
        return;
    }
}

double GameServer::notice_of(uint32_t entity) const {
    const Client* client = find(entity);
    return client != nullptr ? std::max(0.0, client->stats.notice) : 1.0;
}

double GameServer::notice_reach_of(uint32_t entity) const {
    // Heads Down (docs/TAILORING.md): while extracting, harvesting or salvaging.
    const Client* client = find(entity);
    if (client == nullptr || !wears_garb(*client, "heads_down")) return 1e9;
    const bool channelling = client->extract_started >= 0.0 || salvage_channel(client->spec.channel);
    return channelling ? heads_down_notice : 1e9;
}

int GameServer::beast_friend_level_of(uint32_t entity) const {
    // Beast Friend (docs/TAILORING.md): their highest profession level, at most 90.
    const Client* client = find(entity);
    if (client == nullptr || config_.professions == nullptr || !wears_garb(*client, "beast_friend")) return 0;
    int level = 1;
    for (const ProfessionProgress& p : client->professions) {
        level = std::max(level, config_.professions->level_for(p.xp));
    }
    return std::min(level, beast_friend_level_cap);
}

} // namespace swbfo::core
