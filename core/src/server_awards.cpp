// Battlefront II's awards in a match (docs/AWARDS.md): medals earned within
// one life, the bonus medals' bonuses for the rest of it, the match's own
// figures for the hub (PlayerResult), and a character's career (its
// Statistics), kept as the "career" extra and sent as CareerSync.

#include <algorithm>
#include <format>

#include "swbfo/core/server.h"

namespace swbfo::core {

CareerMatch career_match(const PlayerResult& player, CareerMatch::Outcome outcome) {
    CareerMatch m;
    m.outcome = outcome;
    m.kills = player.kills;
    m.deaths = player.deaths;
    m.captures = player.captures;
    m.headshots = player.headshots;
    m.vehicles = player.vehicles_destroyed;
    m.points = player.points;
    m.best_points = player.best_life_points;
    m.best_streak = player.best_streak;
    m.medals = player.medals;
    m.weapon_kills = player.weapon_kills;
    return m;
}

void GameServer::award_progress(Client& client, AwardCount what, int amount) {
    if (!conquest_ || client.life != Life::alive || amount <= 0) return;
    const std::vector<Medal> earned = add_award_progress(client.award_life, what, amount);
    if (what == AwardCount::points) {
        client.points += amount;
        client.best_life_points = std::max(client.best_life_points, client.award_life.points());
    }
    for (const Medal medal : earned) grant_medal(client, medal);
}

void GameServer::grant_medal(Client& client, Medal medal) {
    const MedalDef& def = medal_def(medal);
    ++client.medals[std::string(def.id)];
    say(std::format("{} earned the {} medal", client.name, def.name));
    if (def.weapon) {
        // Its weapon isn't given: a blueprint at the faction quartermasters.
        notify(client.entity, std::format("Medal: {}", def.name));
        return;
    }
    TimedEffect e;
    e.id = award_effect_id(medal);
    e.name = std::string(def.award);
    e.source = client.entity;
    e.remaining = e.duration = award_effect_seconds;  // until the life ends (effects go with it)
    if (medal == Medal::endurance) {
        e.modifiers = {{Stat::energy_restore, 0, endurance_energy_regen},
                       {Stat::energy_restore_idle, 0, endurance_energy_regen}};
    }
    give_effect(client, std::move(e));
    notify(client.entity, std::format("Medal: {} ({} until you fall)", def.name, def.award));
}

void GameServer::award_kill(Client& killer, const Client& victim) {
    if (!conquest_ || &killer == &victim || killer.life != Life::alive || allied(killer.team, victim.team)) return;
    ++killer.award_life.kills;
    killer.best_streak = std::max(killer.best_streak, killer.award_life.kills);
    award_progress(killer, AwardCount::points, points_per_kill);
    if (killer.state.vehicle >= 0) return;  // a vehicle's guns: no hand weapon's medal
    if (const WeaponDef* w = weapon_in_slot(loadout_of(killer), killer.state.combat.weapon)) {
        if (const auto what = kill_award_for(w->archetype)) award_progress(killer, *what);
    }
}

void GameServer::award_hit(Client& shooter, const Client& victim, const WeaponDef& weapon, bool headshot) {
    if (!conquest_ || !headshot || &shooter == &victim || allied(shooter.team, victim.team)) return;
    if (shooter.life == Life::alive) ++shooter.headshots;
    if (is_sniper_archetype(weapon.archetype)) award_progress(shooter, AwardCount::sniper_headshots);
}

void GameServer::award_vehicle_hit(uint32_t shooter, const Vehicle& vehicle, const WeaponDef& weapon) {
    if (!conquest_ || vehicle.dead_for >= 0 || vehicle.team < 0 || !is_launcher_archetype(weapon.archetype)) return;
    Client* client = find(shooter);
    if (client == nullptr || allied(client->team, vehicle.team)) return;
    award_progress(*client, AwardCount::launcher_vehicle_hits);
}

void GameServer::award_vehicle_destroyed(uint32_t attacker, const Vehicle& vehicle) {
    if (!conquest_ || vehicle.team < 0) return;  // (an empty one nobody held: no points)
    Client* client = find(attacker);
    if (client == nullptr || client->life != Life::alive || allied(client->team, vehicle.team)) return;
    ++client->vehicles_destroyed;
    award_progress(*client, AwardCount::points, points_per_vehicle_destroyed);
}

void GameServer::award_vehicle_taken(Client& driver, const Vehicle& vehicle) {
    // Battlefront's slicing: into the enemy's vehicle (empty, as ours must be).
    if (conquest_ && vehicle.team >= 0 && !allied(driver.team, vehicle.team)) {
        award_progress(driver, AwardCount::enemy_vehicles_taken);
    }
}

void GameServer::end_award_life(Client& client) { client.award_life = {}; }

void GameServer::reset_match_awards(Client& client) {
    client.award_life = {};
    client.headshots = client.vehicles_destroyed = 0;
    client.points = client.best_life_points = client.best_streak = 0;
    client.medals.clear();
}

bool GameServer::has_award(const Client& client, Medal medal) {
    static const std::array<std::string, medal_count> ids = [] {
        std::array<std::string, medal_count> out;
        for (const MedalDef& def : medal_defs()) out[size_t(def.medal)] = award_effect_id(def.medal);
        return out;
    }();
    const std::string& id = ids[size_t(medal)];
    return std::any_of(client.spec.effects.begin(), client.spec.effects.end(),
                       [&](const TimedEffect& e) { return e.id == id; });
}

double GameServer::award_damage_factor(uint32_t attacker, const Client* victim) const {
    if (!conquest_) return 1.0;
    double factor = 1.0;
    if (attacker != 0 && (victim == nullptr || attacker != victim->entity)) {
        if (const Client* a = find(attacker); a != nullptr && has_award(*a, Medal::war_hero)) factor *= war_hero_damage;
    }
    if (victim != nullptr && has_award(*victim, Medal::guardian)) factor *= guardian_damage_taken;
    return factor;
}

void GameServer::award_vehicle_regen(Vehicle& vehicle, double dt) {
    if (!conquest_ || vehicle.dead_for >= 0 || vehicle.driver == 0) return;
    const Client* driver = find(vehicle.driver);
    if (driver == nullptr || !has_award(*driver, Medal::technician)) return;
    const auto classes = vehicle_classes();
    if (size_t(vehicle.cls) >= classes.size()) return;
    const double most = classes[size_t(vehicle.cls)].max_health;
    vehicle.health = std::min(most, vehicle.health + most * technician_vehicle_regen * dt);
}

void GameServer::record_career(const std::string& name, const CareerMatch& match) {
    if (store_ == nullptr) return;
    try {
        const auto saved = store_->find_by_name(name);
        if (!saved) return;
        Career career = decode_career(store_->get_extra(saved->id, "career"));
        add_to_career(career, match);
        store_->set_extra(saved->id, "career", encode_career(career));
        for (Client& client : clients_) {
            if (client.character == saved->id) {
                client.career = career;
                ++client.career_rev;
                client.career_sync_tick = 0;
            }
        }
    } catch (const std::exception& error) {
        say(std::format("career save error for {}: {}", name, error.what()));
    }
}

void GameServer::send_career_sync(Client& client) {
    net::CareerSync sync;
    sync.revision = client.career_rev;
    sync.career = client.career;
    link_.send(client.endpoint, net::encode(sync));
    client.career_sync_tick = tick_;
}

}  // namespace swbfo::core
