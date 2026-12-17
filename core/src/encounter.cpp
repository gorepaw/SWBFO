#include "swbfo/core/encounter.h"

#include <algorithm>
#include <cmath>

#include "swbfo/core/nav.h"
#include "swbfo/core/server.h"
#include "swbfo/core/wildlife.h"
#include "swbfo/core/world.h"

namespace swbfo::core {

namespace {
// A walking ward has reached a point of its path this near it.
constexpr double ward_point_reach = 1.2;
// ... and a corner of its way there this near it.
constexpr double ward_corner_reach = 0.6;
// A walker that moved less than this in the while between looks is stuck.
constexpr double ward_stuck_move = 0.5;
constexpr double ward_stuck_look = 2.0;  // s
// Surfaces one of its routes looks at, at most (it needn't get there).
constexpr size_t ward_route_most = 20000;
}

Encounter::Encounter(GameServer& server, WorldPopulation& population, const World& world, EncounterConfig config)
    : server_(server), population_(population), world_(world), config_(std::move(config)) {
    wave_done_.assign(config_.waves.size(), false);
    ward_done_.assign(config_.wards.size(), false);
}

bool Encounter::in_room(Vec3 p, double extra) const {
    if (std::hypot(p.x - config_.center.x, p.z - config_.center.z) > config_.radius + extra) return false;
    return !config_.has_height || std::abs(p.y - config_.center.y) <= encounter_room_height + (extra > 0 ? 2.0 : 0.0);
}

std::vector<uint32_t> Encounter::players_in_room(double extra) const {
    std::vector<uint32_t> out;
    for (const uint32_t e : server_.players()) {
        const MoveState* s = server_.state_of(e);
        if (s && server_.alive(e) && in_room(s->position, extra)) out.push_back(e);
    }
    return out;
}

// A spot without a height stands on the ground there (spawn_ambush takes a
// spot well under the terrain for a room underground).
Vec3 Encounter::on_floor(Vec3 at, bool has_height) const {
    if (!has_height) at.y = world_.terrain().height_at(at.x, at.z);
    return at;
}

bool Encounter::alive(uint32_t entity) const {
    const auto info = server_.npc_info(entity);
    return info && info->life == Life::alive;
}

void Encounter::spawn_bosses() {
    bosses_.clear();
    for (const EncounterBoss& boss : config_.bosses) {
        const std::vector<uint32_t> made =
            population_.spawn_ambush(boss.type, 1, on_floor(boss.at, boss.has_height), 0, true);
        for (const uint32_t e : made) {
            if (const MoveState* s = server_.state_of(e)) {
                MoveState facing = *s;
                facing.yaw = float(boss.yaw);
                server_.set_state(e, facing);
            }
            bosses_.push_back(e);
        }
    }
}

void Encounter::spawn_wave(size_t index, uint32_t target) {
    wave_done_[index] = true;
    const EncounterWave& wave = config_.waves[index];
    if (wave.hunt) {
        // After the newest ward still standing (a player if none is).
        for (auto it = wards_.rbegin(); it != wards_.rend(); ++it) {
            if (!it->over && alive(it->entity)) {
                target = it->entity;
                break;
            }
        }
    }
    for (const uint32_t e :
         population_.spawn_ambush(wave.type, wave.count, on_floor(wave.at, wave.has_height), target, true)) {
        adds_.push_back(e);
        add_wave_.push_back(index);
    }
}

void Encounter::spawn_ward(size_t index) {
    ward_done_[index] = true;
    const EncounterWard& w = config_.wards[index];
    for (int i = 0; i < w.count; ++i) {
        // A few abreast, a row behind another.
        Vec3 at = w.at + Vec3{double(i % 3 - 1) * 1.2, 0, double(i / 3) * 1.2};
        at.y = w.has_height ? w.at.y + 0.3 : world_.terrain().height_at(at.x, at.z) + 2;  // (on what stands there)
        double yaw = 0;
        if (!w.path.empty()) yaw = std::atan2(-(w.path.front().x - at.x), -(w.path.front().z - at.z));
        GameServer::NpcCombatSpec spec;
        spec.actor_kind = 4;  // a friend's (as an escort's person or a companion is)
        spec.max_health = w.def.health;
        spec.walk_speed = 2.2;
        spec.run_speed = 5.0;
        // What it holds (Vader his lightsaber): drawn in its hand; its blows
        // are still the ward's own (Damage, AttackCooldown).
        if (const auto held = w.def.weapon.empty() ? std::nullopt : population_.catalog_weapon(w.def.weapon)) {
            spec.loadout.weapons[primary_slot] = *held;
            spec.weapon_model = held->model;
            spec.anim_set = held->anim_set;
        }
        const uint32_t e = server_.add_combat_npc(w.def.name, at, yaw, w.def.look, spec, 0);
        if (e == 0) continue;
        server_.set_npc_ward(e, true);
        wards_.push_back({e, index});
    }
}

void Encounter::clear_wards() {
    for (const WardRun& run : wards_) {
        server_.set_npc_ward(run.entity, false);
        server_.remove_npc(run.entity);
    }
    wards_.clear();
}

std::vector<uint32_t> Encounter::wards_alive() const {
    std::vector<uint32_t> out;
    for (const WardRun& run : wards_) {
        if (!run.over && alive(run.entity)) out.push_back(run.entity);
    }
    return out;
}

bool Encounter::update_wards(double now) {
    bool lost = false;
    const std::vector<uint32_t> foes = wards_.empty() ? std::vector<uint32_t>{} : population_.mob_entities();
    for (WardRun& run : wards_) {
        if (run.over) continue;
        const EncounterWard& w = config_.wards[run.line];
        const auto info = server_.npc_info(run.entity);
        if (!info || info->life != Life::alive) {
            run.over = true;
            ++ward_deaths_;
            if (std::find(config_.must_live.begin(), config_.must_live.end(), w.type) != config_.must_live.end()) {
                lost = true;
            }
            continue;
        }
        const Vec3 me = info->state.position;
        MoveInput input;
        input.yaw = info->state.yaw;
        // A fighter: at the nearest foe it can see within its range, if any.
        if (w.def.damage > 0) {
            uint32_t best = 0;
            double best_d = w.def.range;
            Vec3 best_at;
            for (const uint32_t f : foes) {
                const auto fi = server_.npc_info(f);
                if (!fi || fi->life != Life::alive || fi->hidden) continue;
                const double d = (fi->state.position - me).length();
                if (d >= best_d) continue;
                if (world_.raycast(me + Vec3{0, 1.6, 0}, fi->state.position + Vec3{0, 1.2, 0})) continue;
                best = f;
                best_d = d;
                best_at = fi->state.position;
            }
            if (best != 0) {
                input.yaw = float(std::atan2(-(best_at.x - me.x), -(best_at.z - me.z)));
                if (now >= run.next_blow) {
                    server_.npc_melee(run.entity, best, w.def.damage, w.def.damage_type);
                    run.next_blow = now + w.def.cooldown;
                }
                server_.steer_npc(run.entity, input);
                continue;
            }
        }
        // A walker: on to its next point, safe at the last, round what
        // stands in the way (the hub's grid, if it has one).
        if (run.next < w.path.size()) {
            const NavGrid* nav = population_.nav();
            bool stuck = false;
            if (now >= run.look_at) {
                stuck = run.look_at > 0 && std::hypot(me.x - run.was.x, me.z - run.was.z) < ward_stuck_move;
                run.was = me;
                run.look_at = now + ward_stuck_look;
            }
            // At its point, or stuck at the end of its way there (as near
            // it as there's a way to): on to the next.
            const Vec3 p = w.path[run.next];
            const bool as_near =
                stuck && run.routed == run.next && !run.route.empty() && run.corner >= run.route.size();
            if (std::hypot(p.x - me.x, p.z - me.z) <= ward_point_reach || as_near) {
                ++run.next;
                if (run.next >= w.path.size()) {
                    run.over = true;
                    ++wards_saved_;
                    server_.set_npc_ward(run.entity, false);
                    server_.remove_npc(run.entity);
                    continue;
                }
            }
            const Vec3 q = w.path[run.next];
            if (nav && (run.routed != run.next || stuck)) {
                run.route = nav->find_path(me, q, ward_route_most);
                run.corner = 0;
                run.routed = run.next;
            }
            Vec3 aim = q;
            while (run.corner < run.route.size()) {
                const Vec3 c = run.route[run.corner];
                if (std::hypot(c.x - me.x, c.z - me.z) > ward_corner_reach) {
                    aim = c;
                    break;
                }
                ++run.corner;
            }
            input.yaw = float(std::atan2(-(aim.x - me.x), -(aim.z - me.z)));
            input.forward = 127;
        }
        server_.steer_npc(run.entity, input);
    }
    if (config_.fail_deaths > 0 && ward_deaths_ >= config_.fail_deaths) lost = true;
    return !lost;
}

std::vector<uint32_t> Encounter::adds_alive() const {
    std::vector<uint32_t> out;
    for (const uint32_t e : adds_) {
        if (alive(e)) out.push_back(e);
    }
    return out;
}

void Encounter::tell(const std::string& text) const {
    if (text.empty()) return;
    for (const uint32_t e : players_in_room(encounter_reset_margin)) server_.notify(e, text);
}

void Encounter::reset() {
    std::vector<uint32_t> all = bosses_;
    all.insert(all.end(), adds_.begin(), adds_.end());
    population_.retire_mark(all);
    clear_wards();
    bosses_.clear();
    adds_.clear();
    add_wave_.clear();
    wave_done_.assign(config_.waves.size(), false);
    ward_done_.assign(config_.wards.size(), false);
    ward_deaths_ = 0;
    wards_saved_ = 0;
    empty_since_ = -1;
    ++resets_;
    spawn_bosses();
    phase_ = Phase::ready;
}

// Whether a wave or a ward line is due: at the start; `value` seconds in; a
// boss down to `value` percent; or (cleared) every add of the waves before
// `before` come and dead.
bool Encounter::due(EncounterWave::When when, double value, size_t before, double now, double lowest) const {
    switch (when) {
    case EncounterWave::When::start: return true;
    case EncounterWave::When::seconds: return now - started_ >= value;
    case EncounterWave::When::health: return !bosses_.empty() && lowest * 100.0 <= value;
    case EncounterWave::When::cleared:
        for (size_t j = 0; j < before && j < wave_done_.size(); ++j) {
            if (!wave_done_[j]) return false;
        }
        for (size_t k = 0; k < adds_.size(); ++k) {
            if (add_wave_[k] < before && alive(adds_[k])) return false;
        }
        return true;
    }
    return false;
}

void Encounter::update(double now) {
    if (phase_ == Phase::won) return;
    if (phase_ == Phase::waiting) {
        // (Requires: every one of its flags, a comma list: Echo Base's hangar
        // after the command center and its three supply crates.)
        for (size_t at = 0; at < config_.requires_flag.size();) {
            size_t end = config_.requires_flag.find(',', at);
            if (end == std::string::npos) end = config_.requires_flag.size();
            std::string_view flag = std::string_view(config_.requires_flag).substr(at, end - at);
            while (!flag.empty() && (flag.front() == ' ' || flag.front() == '\t')) flag.remove_prefix(1);
            while (!flag.empty() && (flag.back() == ' ' || flag.back() == '\t')) flag.remove_suffix(1);
            if (!flag.empty() && !server_.has_flag(flag)) return;
            at = end + 1;
        }
        spawn_bosses();
        phase_ = Phase::ready;
    }
    if (phase_ == Phase::ready) {
        const std::vector<uint32_t> here = players_in_room(0);
        if (here.empty()) return;
        phase_ = Phase::fighting;
        started_ = now;
        empty_since_ = -1;
        tell(config_.start_text);
        for (size_t i = 0; i < config_.wards.size(); ++i) {
            if (config_.wards[i].when == EncounterWave::When::start) spawn_ward(i);
        }
        for (size_t i = 0; i < config_.waves.size(); ++i) {
            if (config_.waves[i].when == EncounterWave::When::start) spawn_wave(i, here.front());
        }
    }
    // Fighting. (Its win counts with nobody left in the room too: a boss
    // dead of a wound after a wipe, or killed from outside it, stays dead.)
    const std::vector<uint32_t> here = players_in_room(encounter_reset_margin);
    // The bosses' lowest share of their health, of those still up.
    double lowest = 1.0;
    bool any_boss = false;
    for (const uint32_t e : bosses_) {
        const auto info = server_.npc_info(e);
        if (!info || info->life != Life::alive) continue;
        any_boss = true;
        if (info->max_health > 0) lowest = std::min(lowest, info->health / info->max_health);
    }
    for (size_t i = 0; i < config_.wards.size() && !here.empty(); ++i) {
        if (!ward_done_[i] && due(config_.wards[i].when, config_.wards[i].value, config_.waves.size(), now, lowest)) {
            spawn_ward(i);
        }
    }
    for (size_t i = 0; i < config_.waves.size() && !here.empty(); ++i) {
        if (!wave_done_[i] && due(config_.waves[i].when, config_.waves[i].value, i, now, lowest)) {
            spawn_wave(i, here.front());
        }
    }
    // Its wards: too many dead (or one that had to live), and it's lost.
    if (!update_wards(now)) {
        ++failures_;
        tell(config_.fail_text.empty() ? std::string("The fight is lost.") : config_.fail_text);
        reset();
        return;
    }
    const bool adds_up = !adds_alive().empty();
    if (config_.shielded) {
        for (const uint32_t e : bosses_) server_.set_npc_invulnerable(e, adds_up);
    }
    // Won: its bosses dead (with none, its waves all come and dead), and no
    // ward still walking (one of wards alone: every ward line come, too).
    bool won = !any_boss;
    if (bosses_.empty()) {
        won = !adds_up && std::all_of(wave_done_.begin(), wave_done_.end(), [](bool d) { return d; });
    }
    if (won) {
        won = std::none_of(wards_.begin(), wards_.end(), [&](const WardRun& run) {
            return !run.over && !config_.wards[run.line].path.empty();
        });
        if (config_.bosses.empty() && config_.waves.empty()) {
            won = won && std::all_of(ward_done_.begin(), ward_done_.end(), [](bool d) { return d; });
        }
    }
    if (!won) {
        // With no living player in it (or near) for ResetSeconds: over again.
        if (here.empty()) {
            if (empty_since_ < 0) empty_since_ = now;
            if (now - empty_since_ >= config_.reset_seconds) reset();
        } else {
            empty_since_ = -1;
        }
        return;
    }
    phase_ = Phase::won;
    clear_wards();
    if (!config_.sets.empty()) server_.set_flag(config_.sets);
    if (!config_.event.empty()) server_.raise_quest_event(config_.event, here);
    tell(config_.win_text);
}

} // namespace swbfo::core
