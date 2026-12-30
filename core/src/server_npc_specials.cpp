// NPC special attacks on the server (npc_special.h, docs/NPC_ABILITIES.md):
// their tells, how each reaches its victims (a blow, an area, a spit, an
// armed shot), and Galaxies' states as Battlefront's effects on whom they
// land: knockdown, stun and posture down as a stagger (thrown, for a
// knockdown), dizzy as stumbles when sprinting or rolling, blinded as a
// flashbang's white, intimidated as softer hits, poisons, diseases, bleeds
// and burns as damage over time. And crowd control as AIs read it
// (impairment, blind: bug report 260).
#include <algorithm>
#include <cmath>

#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

double flat_distance(Vec3 a, Vec3 b) {
    return std::hypot(a.x - b.x, a.z - b.z);
}

// What players read a dot as.
std::string dot_name(std::string_view dot) {
    if (dot == "poison") return "Poisoned";
    if (dot == "disease") return "Diseased";
    if (dot == "bleed") return "Bleeding";
    if (dot == "fire") return "On Fire";
    if (dot == "acid") return "Acid Burn";
    return std::string(dot);
}

TimedEffect debuff(std::string id, std::string name, uint32_t source, double seconds, uint16_t flags = 0) {
    TimedEffect e;
    e.id = std::move(id);
    e.name = std::move(name);
    e.source = source;
    e.remaining = seconds;
    e.duration = seconds;
    e.flags = uint16_t(effect_flag::debuff | flags);
    return e;
}

}  // namespace

void GameServer::npc_special_tell(uint32_t npc_entity, const NpcSpecial& special, uint32_t target, double seconds) {
    const Npc* npc = find_npc(npc_entity);
    if (npc == nullptr) return;
    net::FieldAction a;
    a.entity = npc_entity;
    a.action = std::string(special_effect_prefix) + special.id;
    a.target = target;
    a.position = npc->state.position;
    if (const Client* c = find(target)) {
        a.position = c->state.position;
    } else if (const Npc* n = find_npc(target)) {
        a.position = n->state.position;
    }
    a.serial = ++npc_action_serials_[npc_entity];
    a.ongoing = seconds > 0.3;
    std::erase_if(npc_actions_, [&](const NpcAction& x) { return x.action.entity == npc_entity; });
    npc_actions_.push_back({std::move(a), std::max(seconds, 0.5)});
    // A companion's Evasion (docs/COMPANIONS.md, 3): a 30% chance it steps
    // out of a tell meant for it, a hop aside, and the blow misses.
    for (ActiveCompanion& c : companions_) {
        if (c.entity != target || c.evade > 0 || !c.stats.has(CompanionBehavior::evasion)) continue;
        if (random_unit() >= 0.3) break;
        c.evade = seconds + 0.4;
        if (Npc* me = find_npc(c.entity); me != nullptr && me->state.grounded) {
            const Vec3 d{me->state.position.x - npc->state.position.x, 0, me->state.position.z - npc->state.position.z};
            const double l = std::hypot(d.x, d.z);
            const Vec3 aside = l > 1e-3 ? Vec3{-d.z / l, 0, d.x / l} : Vec3{1, 0, 0};
            me->state.velocity += aside * 6.0 + Vec3{0, 2.5, 0};
            me->state.grounded = false;
        }
        break;
    }
}

void GameServer::update_npc_actions(double dt) {
    update_boss_hazards(dt);
    for (NpcAction& a : npc_actions_) a.remaining -= dt;
    std::erase_if(npc_actions_, [&](const NpcAction& a) {
        const Npc* n = find_npc(a.action.entity);
        return a.remaining <= 0 || n == nullptr || n->life != Life::alive || n->hidden;
    });
    // (Serials of NPCs gone: a new one starts again at 1, which plays.)
    if (npc_action_serials_.size() > npcs_.size() + 64) {
        std::erase_if(npc_action_serials_, [&](const auto& kv) { return find_npc(kv.first) == nullptr; });
    }
    // Dizzy NPCs (a special on a companion or a creature) stumble at a
    // sprint, as characters do (update_dizzy); before, nothing read it on
    // one (bug report 260).
    const double now = perk_clock();
    for (const NpcEffect& e : npc_effects_) {
        if (e.id != "npc:dizzy") continue;
        Npc* n = find_npc(e.entity);
        if (n == nullptr || n->life != Life::alive || n->hidden || !n->state.grounded ||
            (n->input.buttons & MoveInput::sprint) == 0) {
            continue;
        }
        double& rest = special_rest_[{e.entity, rest_stumble}];
        if (now < rest) continue;
        n->state.stagger = std::max(n->state.stagger, float(dizzy_stumble));
        rest = now + dizzy_stumble_rest;
    }
}

void GameServer::npc_special_marker(uint32_t attacker, const NpcSpecial& s, int rank, double raw, Vec3 at,
                                    double delay) {
    BossHazard h;
    h.id = next_boss_hazard_++;
    h.owner = attacker;
    h.special = std::make_shared<const NpcSpecial>(s);
    h.rank = rank;
    h.raw = raw;
    h.position = at;
    h.delay = std::max(0.0, delay);
    boss_hazards_.push_back(std::move(h));
}

void GameServer::npc_special_field(uint32_t attacker, const NpcSpecial& s, int rank, double raw, Vec3 at,
                                   double delay) {
    npc_special_marker(attacker, s, rank, raw, at, delay);
    BossHazard& h = boss_hazards_.back();
    h.field = true;
    h.remaining = std::max(1.0, s.duration);
}

uint32_t GameServer::npc_special_heal(uint32_t healer, const NpcSpecial& s, int rank) {
    const Npc* me = find_npc(healer);
    if (me == nullptr || me->life != Life::alive) return 0;
    // Its side: NPCs that fight players (creatures, outlaws), not the players' companions.
    Npc* worst = nullptr;
    for (Npc& n : npcs_) {
        if (n.actor_kind < 2 || n.life != Life::alive || n.hidden || n.max_health <= 0) continue;
        if (std::any_of(companions_.begin(), companions_.end(), [&](const ActiveCompanion& a) { return a.entity == n.entity; })) {
            continue;
        }
        if (flat_distance(n.state.position, me->state.position) > s.radius) continue;
        if (n.health >= n.max_health) continue;
        if (worst == nullptr || n.health / n.max_health < worst->health / worst->max_health) worst = &n;
    }
    // Its tell (npc_special_tell's, aimed at whom it fights) turned to whom
    // it mends, who's seen mended (action_looks.ini: a medic's Field Aid);
    // no one hurt, nothing seen.
    const std::string told = std::string(special_effect_prefix) + s.id;
    const auto tell = std::find_if(npc_actions_.begin(), npc_actions_.end(), [&](const NpcAction& a) {
        return a.action.entity == healer && a.action.action == told;
    });
    if (worst == nullptr) {
        if (tell != npc_actions_.end()) npc_actions_.erase(tell);
        return 0;
    }
    if (tell != npc_actions_.end()) {
        tell->action.target = worst->entity;
        tell->action.position = worst->state.position;
    }
    const double share = s.heal * (1.0 + s.rank_damage * double(std::max(0, rank - 1)));
    heal_npc(worst->entity, worst->max_health * share);
    return worst->entity;
}

uint32_t GameServer::npc_special_trap(uint32_t attacker, const NpcSpecial& s, int rank, double raw, uint32_t victim) {
    Client* c = find(victim);
    if (c == nullptr || c->life != Life::alive || find_npc(attacker) == nullptr) return 0;
    if (std::any_of(boss_traps_.begin(), boss_traps_.end(), [&](const BossTrap& t) { return t.victim == victim; })) {
        return 0;  // (one at a time)
    }
    NpcCombatSpec spec;
    spec.actor_kind = 2;
    spec.passive = true;
    spec.max_health = s.trap_health;
    spec.walk_speed = 0;
    spec.run_speed = 0;
    spec.hit_radius = 0.7;
    spec.hit_height = 2.2;
    uint16_t look = 0;
    for (size_t i = 0; i < looks_.size(); ++i) {
        if (looks_[i] == s.look) look = uint16_t(i + 1);
    }
    const uint32_t crystal = add_combat_npc(s.name.empty() ? "Crystal" : s.name, c->state.position, 0, look, spec);
    // Held where they stand: hardly a step, no jump.
    TimedEffect e = debuff("npc:trapped", "Trapped", attacker, s.trap_time);
    e.modifiers.push_back({Stat::run_speed, 0, 0.02});
    e.modifiers.push_back({Stat::sprint_factor, 0, 0.1});
    e.modifiers.push_back({Stat::jump_height, 0, 0.0});
    give_effect(*c, std::move(e));
    boss_traps_.push_back({crystal, victim, attacker, std::make_shared<const NpcSpecial>(s), rank, raw, s.trap_time});
    return crystal;
}

void GameServer::npc_special_buff(uint32_t npc_entity, const NpcSpecial& s) {
    Npc* n = find_npc(npc_entity);
    if (n == nullptr || n->life != Life::alive) return;
    const double until = perk_clock() + s.duration;
    if (s.reflect > 0) {
        n->reflect = s.reflect;
        n->reflect_until = until;
    }
    if (s.cloak) {
        n->hidden = true;
        n->unhide_at = until;
    }
}

void GameServer::update_boss_hazards(double dt) {
    // Traps: the crystal broken frees its victim; its time up, the damage.
    for (BossTrap& t : boss_traps_) {
        t.remaining -= dt;
        Client* c = find(t.victim);
        const Npc* crystal = find_npc(t.crystal);
        const bool broken = crystal == nullptr || crystal->life != Life::alive;
        const auto release = [&] {
            if (c == nullptr) return;
            for (TimedEffect& e : c->spec.effects) {
                if (e.id == "npc:trapped") e.remaining = 0;
            }
        };
        if (c == nullptr || c->life != Life::alive || broken) {
            release();
            t.remaining = -1;
        } else if (t.remaining <= 0) {
            damage(*c, t.raw * special_damage(*t.special, t.rank), t.special->damage_type.value_or(DamageType::electro),
                   t.owner);
            release();
            t.remaining = -1;
        }
        if (t.remaining < 0) remove_npc(t.crystal);
    }
    std::erase_if(boss_traps_, [](const BossTrap& t) { return t.remaining < 0; });
    // Cloaks and Shared Pain wearing off.
    const double clock = perk_clock();
    for (Npc& n : npcs_) {
        if (n.unhide_at > 0 && clock >= n.unhide_at) {
            n.unhide_at = 0;
            n.hidden = false;
        }
    }
    for (BossHazard& h : boss_hazards_) {
        const NpcSpecial& s = *h.special;
        // (Its caster dead or gone: what it left still goes off.)
        const auto hit_all = [&] {
            for (const uint32_t v : special_victims(h.owner, h.position, s.radius)) {
                const double amount = h.raw * special_damage(s, h.rank);
                const DamageType type = s.damage_type.value_or(DamageType::explosive);
                if (Client* c = find(v); c != nullptr && c->life == Life::alive) {
                    if (amount > 0) damage(*c, amount, type, h.owner);
                    special_states(*c, s, h.raw, h.owner, h.position);
                } else if (Npc* n = find_npc(v); n != nullptr && n->life == Life::alive) {
                    if (amount > 0) damage_npc(*n, amount, type, h.owner);
                    special_states(*n, s, h.raw, h.owner, h.position);
                }
            }
        };
        if (h.delay > 0) {
            h.delay -= dt;
            if (h.delay > 0) continue;
            if (!h.field) {
                hit_all();
                h.remaining = -1;  // (gone)
                continue;
            }
            h.next_pulse = 0;
        }
        if (!h.field) {
            if (h.remaining >= 0) {
                hit_all();
                h.remaining = -1;
            }
            continue;
        }
        h.remaining -= dt;
        h.next_pulse -= dt;
        if (h.next_pulse <= 0 && h.remaining > 0) {
            h.next_pulse += 1.0;
            hit_all();
        }
    }
    std::erase_if(boss_hazards_, [](const BossHazard& h) { return h.remaining < 0 || (h.field && h.remaining <= 0 && h.delay <= 0); });
}

std::vector<uint32_t> GameServer::special_victims(uint32_t attacker, Vec3 at, double radius) const {
    std::vector<uint32_t> out;
    for (const Client& c : clients_) {
        if (c.entity == attacker || c.life != Life::alive || shielded_by_vehicle(c)) continue;
        if (flat_distance(c.state.position, at) <= radius && std::abs(c.state.position.y - at.y) <= radius + 2) {
            out.push_back(c.entity);
        }
    }
    // Players' companions (a creature or droid fighting for them) too.
    for (const ActiveCompanion& a : companions_) {
        const Npc* n = find_npc(a.entity);
        if (n == nullptr || n->entity == attacker || n->life != Life::alive || n->hidden) continue;
        if (flat_distance(n->state.position, at) <= radius && std::abs(n->state.position.y - at.y) <= radius + 2) {
            out.push_back(n->entity);
        }
    }
    return out;
}

void GameServer::npc_special_hit(uint32_t attacker, uint32_t victim, const NpcSpecial& s, int rank, double raw) {
    const Npc* me = find_npc(attacker);
    if (me == nullptr || companion_evading(victim)) return;  // (stepped out of its tell: Evasion)
    const Vec3 from = me->state.position;
    const DamageType type = s.damage_type.value_or(DamageType::melee);
    const double amount = raw * special_damage(s, rank);
    if (Client* c = find(victim); c != nullptr && c->life == Life::alive) {
        if (amount > 0) damage(*c, amount, type, attacker);
        special_states(*c, s, raw, attacker, from);
    } else if (Npc* n = find_npc(victim); n != nullptr && n->life == Life::alive) {
        if (amount > 0) damage_npc(*n, amount, type, attacker);
        special_states(*n, s, raw, attacker, from);
    }
}

int GameServer::npc_special_area(uint32_t attacker, const NpcSpecial& s, int rank, double raw, double body) {
    const Npc* me = find_npc(attacker);
    if (me == nullptr) return 0;
    const Vec3 from = me->state.position;
    const std::vector<uint32_t> hit = special_victims(attacker, from, s.radius + body);
    for (const uint32_t v : hit) npc_special_hit(attacker, v, s, rank, raw);
    return int(hit.size());
}

void GameServer::npc_special_spit(uint32_t attacker, Vec3 from, Vec3 at, const NpcSpecial& s, int rank, double raw,
                                  size_t spit) {
    Vec3 d = at - from;
    const double length = d.length();
    if (length < 1e-3 || spit >= max_spits) return;
    d = d * (1.0 / length);
    raw *= npc_ranged_scale();  // (a spit is a ranged attack: bug report 206)
    const double range = s.reach > 0 ? s.reach : 30.0;
    Bolt bolt;
    bolt.id = next_bolt_++;
    bolt.owner = attacker;
    bolt.team = hostile_npc_team;
    bolt.weapon = uint8_t(spit_weapon_base + spit);
    bolt.position = from;
    bolt.def.name = "creature_spit";
    bolt.def.projectile = Projectile::bolt;
    bolt.def.damage = raw * special_damage(s, rank);
    bolt.def.damage_type = s.damage_type.value_or(DamageType::bio);
    bolt.def.bolt_speed = s.speed;
    bolt.def.bolt_gravity = 0;
    bolt.def.bolt_life = range / s.speed + 0.25;
    bolt.def.explosion_damage = 0;
    bolt.velocity = d * s.speed;
    bolt.life = bolt.def.bolt_life;
    bolt.special = std::make_shared<const BoltSpecial>(BoltSpecial{s, rank, raw});
    bolts_.push_back(std::move(bolt));
}

void GameServer::arm_npc_special(uint32_t npc_entity, const NpcSpecial& s, int rank) {
    Npc* npc = find_npc(npc_entity);
    if (npc == nullptr || npc->life != Life::alive) return;
    // (Its base, the plain hit a dot is a share of: its weapon's, at its first shot.)
    npc->armed = std::make_shared<const BoltSpecial>(BoltSpecial{s, rank, 0});
    npc->armed_until = perk_clock() + std::max(0.5, s.windup);
}

void GameServer::bolt_special_hit(const Bolt& bolt, uint32_t victim, Vec3 at) {
    if (!bolt.special) return;
    const BoltSpecial& b = *bolt.special;
    const double base = b.base > 0 ? b.base : bolt.def.damage / std::max(0.05, special_damage(b.special, b.rank));
    Vec3 from = at - bolt.velocity * 0.1;
    if (const Npc* me = find_npc(bolt.owner)) from = me->state.position;
    const auto land = [&](uint32_t who) {
        if (Client* c = find(who)) {
            special_states(*c, b.special, base, bolt.owner, from);
        } else if (Npc* n = find_npc(who)) {
            special_states(*n, b.special, base, bolt.owner, from);
        }
    };
    if (victim != 0) land(victim);
    // A splash (a cone's, an area shot's): the others near where it hit,
    // hurt as its victim was.
    if (b.special.radius > 0) {
        for (const uint32_t other : special_victims(bolt.owner, at, b.special.radius)) {
            if (other == victim) continue;
            if (Client* c = find(other)) {
                damage(*c, bolt.def.damage, bolt.def.damage_type, bolt.owner);
            } else if (Npc* n = find_npc(other)) {
                damage_npc(*n, bolt.def.damage, bolt.def.damage_type, bolt.owner);
            }
            land(other);
        }
    }
}

void GameServer::special_states(Client& v, const NpcSpecial& s, double base, uint32_t attacker, Vec3 from) {
    if (v.life != Life::alive) {
        // Killed by the hit: thrown all the same, if it throws (bug report 80).
        if (v.life == Life::dead && s.knockback > 0 && (s.chance >= 1 || random_unit() < s.chance)) {
            knock_back(v, from, s.knockback);
        }
        return;
    }
    const double now = perk_clock();
    const auto rested = [&](int kind) {
        const auto it = special_rest_.find({v.entity, kind});
        return it == special_rest_.end() || now >= it->second;
    };
    if (s.chance >= 1 || random_unit() < s.chance) {
        if (s.knockback > 0) {
            // Knocked down (thrown off its feet, staggered while it gets up),
            // then spared another for a while (Galaxies' knockdownRecovery).
            if (rested(rest_knockdown)) {
                knock_back(v, from, s.knockback);
                const double down = std::max(0.6, s.stagger);
                stagger(v, down);
                special_rest_[{v.entity, rest_knockdown}] = now + knockdown_immunity;
                give_effect(v, debuff("npc:knockdown", "Knocked Down", attacker, down));
            }
        } else if (s.stagger > 0 && rested(rest_stagger)) {
            // Stunned (a long one) or put off balance (posture down: a short one).
            stagger(v, s.stagger);
            special_rest_[{v.entity, rest_stagger}] = now + stagger_immunity;
            give_effect(v, s.stagger >= 1.0 ? debuff("npc:stun", "Stunned", attacker, s.stagger)
                                            : debuff("npc:stagger", "Off Balance", attacker, s.stagger));
        }
        if (s.dizzy > 0) give_effect(v, debuff("npc:dizzy", "Dizzy", attacker, s.dizzy));
        if (s.blind > 0) give_effect(v, debuff("npc:blind", "Blinded", attacker, s.blind, effect_flag::blinded));
        if (s.intimidate > 0) give_effect(v, debuff("npc:intimidate", "Intimidated", attacker, s.intimidate));
        if (s.snare_time > 0 && s.snare < 1) {
            TimedEffect e = debuff("npc:snare", "Slowed", attacker, s.snare_time);
            e.modifiers.push_back({Stat::run_speed, 0, s.snare});
            e.modifiers.push_back({Stat::sprint_factor, 0, std::sqrt(s.snare)});
            give_effect(v, std::move(e));
        }
        if (s.energy > 0) v.state.energy = std::max(0.0, v.state.energy - s.energy);
    }
    // Its damage over time lands with the hit (a poison's potency is its
    // strength here: what effect_resistance shortens).
    if (!s.dot.empty() && s.dot_damage > 0 && s.dot_time > 0 && base > 0) {
        TimedEffect e = debuff(std::string(special_effect_prefix) + s.dot, dot_name(s.dot), attacker, s.dot_time);
        e.damage_per_second = base * s.dot_damage;
        e.damage_type = s.dot_type;
        e.spread = s.spread;
        if (s.max_health < 1) e.modifiers.push_back({Stat::max_health, 0, s.max_health});
        give_effect(v, std::move(e));
    }
}

void GameServer::special_states(Npc& v, const NpcSpecial& s, double base, uint32_t attacker, Vec3 from) {
    // Killed by the hit: thrown all the same, if it throws (bug report 80).
    const bool killed = v.life == Life::dead && v.pose != GameServer::surrendered_pose;
    if (v.life != Life::alive && !killed) return;
    const auto effect = [&](std::string id, double seconds, double speed, double dps, DamageType type) {
        if (speed < 1) npc_base_speed_.try_emplace(v.entity, v.walk_speed, v.run_speed);
        for (NpcEffect& e : npc_effects_) {
            if (e.entity == v.entity && e.id == id) {  // refreshed, never stacked
                e.remaining = std::max(e.remaining, seconds);
                e.dps = std::max(e.dps, dps);
                e.source = attacker;
                return;
            }
        }
        npc_effects_.push_back({v.entity, std::move(id), seconds, speed, dps, type, attacker, false});
    };
    if (s.chance >= 1 || random_unit() < s.chance) {
        if (s.knockback > 0) {
            Vec3 away{v.state.position.x - from.x, 0, v.state.position.z - from.z};
            const double l = std::hypot(away.x, away.z);
            away = l > 1e-4 ? away * (1 / l) : Vec3{0, 0, 1};
            away.y = 0.35;
            v.state.velocity += away * s.knockback;
            v.state.grounded = false;
        }
        if (killed) return;
        const double down = s.knockback > 0 ? std::max(0.6, s.stagger) : s.stagger;
        if (down > 0) {
            v.state.stagger = std::max(v.state.stagger, float(down));
            effect(s.knockback > 0 ? "npc:knockdown" : "npc:stun", down, 1, 0, DamageType::bio);
        }
        if (s.dizzy > 0) effect("npc:dizzy", s.dizzy, 1, 0, DamageType::bio);
        if (s.blind > 0) blind(v.entity, s.blind, attacker);  // (before, only a character's: bug report 260)
        if (s.intimidate > 0) effect("npc:intimidate", s.intimidate, 1, 0, DamageType::bio);
        if (s.snare_time > 0 && s.snare < 1) effect("npc:snare", s.snare_time, s.snare, 0, DamageType::bio);
    }
    if (!s.dot.empty() && s.dot_damage > 0 && s.dot_time > 0 && base > 0) {
        effect(std::string(special_effect_prefix) + s.dot, s.dot_time, 1, base * s.dot_damage, s.dot_type);
    }
}

bool GameServer::has_special_state(uint32_t entity, std::string_view id) const {
    if (const Client* c = find(entity)) {
        return std::any_of(c->spec.effects.begin(), c->spec.effects.end(), [&](const TimedEffect& e) { return e.id == id; });
    }
    return std::any_of(npc_effects_.begin(), npc_effects_.end(),
                       [&](const NpcEffect& e) { return e.entity == entity && e.id == id; });
}

GameServer::Impairment GameServer::impairment(uint32_t entity) const {
    Impairment out;
    if (const Client* c = find(entity)) {
        if (c->life != Life::alive) return out;
        out.stunned = std::max(0.0, double(c->state.stagger));
        for (const TimedEffect& e : c->spec.effects) {
            if ((e.flags & effect_flag::blinded) != 0 && e.remaining > out.blind) {
                out.blind = e.remaining;
                out.blind_for = std::max(e.duration, e.remaining);
            }
        }
        return out;
    }
    const Npc* n = find_npc(entity);
    if (n == nullptr || n->life != Life::alive || n->hidden) return out;
    out.stunned = std::max(0.0, double(n->state.stagger));
    for (const NpcEffect& e : npc_effects_) {
        if (e.entity == entity && e.id == "npc:blind" && e.remaining > out.blind) {
            out.blind = e.remaining;
            out.blind_for = std::max(e.duration, e.remaining);
        }
    }
    return out;
}

bool GameServer::blind(uint32_t entity, double seconds, uint32_t source, const std::string& id,
                       const std::string& name) {
    seconds = std::max(0.5, seconds);
    if (Client* c = find(entity)) {
        if (c->life != Life::alive) return false;
        give_effect(*c, debuff(id, name, source, seconds, effect_flag::blinded));
        return true;
    }
    Npc* n = find_npc(entity);
    if (n == nullptr || n->hidden || n->life != Life::alive) return false;
    for (NpcEffect& e : npc_effects_) {
        if (e.entity == entity && e.id == "npc:blind") {  // refreshed, never stacked
            e.remaining = std::max(e.remaining, seconds);
            e.duration = std::max(e.duration, seconds);
            e.source = source;
            return true;
        }
    }
    NpcEffect e;
    e.entity = entity;
    e.id = "npc:blind";
    e.remaining = e.duration = seconds;
    e.source = source;
    npc_effects_.push_back(std::move(e));
    return true;
}

double GameServer::intimidated_factor(uint32_t attacker) const {
    if (attacker == 0) return 1;
    if (const Client* c = find(attacker)) {
        for (const TimedEffect& e : c->spec.effects) {
            if (e.id == "npc:intimidate") return intimidate_damage_dealt;
        }
        return 1;
    }
    for (const NpcEffect& e : npc_effects_) {  // (an intimidated companion)
        if (e.entity == attacker && e.id == "npc:intimidate") return intimidate_damage_dealt;
    }
    return 1;
}

void GameServer::update_dizzy(Client& client) {
    if (client.life != Life::alive || (!client.state.sprinting && !client.state.rolling())) return;
    if (!has_special_state(client.entity, "npc:dizzy")) return;
    const double now = perk_clock();
    double& rest = special_rest_[{client.entity, rest_stumble}];
    if (now < rest) return;
    // Galaxies' dizzy: on the move, it falls over. Here a stumble.
    stagger(client, dizzy_stumble);
    rest = now + dizzy_stumble_rest;
}

uint16_t GameServer::state_looks(uint32_t entity) const {
    uint16_t bits = 0;
    if (const Client* c = find(entity)) {
        for (const TimedEffect& e : c->spec.effects) {
            bits |= state_look_bits(e.id);
            if ((e.flags & effect_flag::blinded) != 0) bits |= state_look::blinded;  // (a flashbang's too)
        }
        return bits;
    }
    for (const NpcEffect& e : npc_effects_) {
        if (e.entity == entity) bits |= state_look_bits(e.id);
    }
    return bits;
}

}  // namespace swbfo::core
