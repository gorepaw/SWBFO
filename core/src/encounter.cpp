#include "swbfo/core/encounter.h"

#include <algorithm>
#include <cmath>

#include "swbfo/core/server.h"
#include "swbfo/core/wildlife.h"
#include "swbfo/core/world.h"

namespace swbfo::core {

Encounter::Encounter(GameServer& server, WorldPopulation& population, const World& world, EncounterConfig config)
    : server_(server), population_(population), world_(world), config_(std::move(config)) {
    wave_done_.assign(config_.waves.size(), false);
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
    for (const uint32_t e :
         population_.spawn_ambush(wave.type, wave.count, on_floor(wave.at, wave.has_height), target, true)) {
        adds_.push_back(e);
        add_wave_.push_back(index);
    }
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
    bosses_.clear();
    adds_.clear();
    add_wave_.clear();
    wave_done_.assign(config_.waves.size(), false);
    empty_since_ = -1;
    ++resets_;
    spawn_bosses();
    phase_ = Phase::ready;
}

void Encounter::update(double now) {
    if (phase_ == Phase::won) return;
    if (phase_ == Phase::waiting) {
        if (!config_.requires_flag.empty() && !server_.has_flag(config_.requires_flag)) return;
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
    for (size_t i = 0; i < config_.waves.size() && !here.empty(); ++i) {
        if (wave_done_[i]) continue;
        const EncounterWave& wave = config_.waves[i];
        bool due = false;
        switch (wave.when) {
        case EncounterWave::When::start: due = true; break;
        case EncounterWave::When::seconds: due = now - started_ >= wave.value; break;
        case EncounterWave::When::health: due = !bosses_.empty() && lowest * 100.0 <= wave.value; break;
        case EncounterWave::When::cleared: {
            // Every add of the waves before it come and dead.
            due = true;
            for (size_t j = 0; j < i && due; ++j) {
                if (!wave_done_[j]) due = false;
            }
            for (size_t k = 0; k < adds_.size() && due; ++k) {
                if (add_wave_[k] < i && alive(adds_[k])) due = false;
            }
            break;
        }
        }
        if (due) spawn_wave(i, here.front());
    }
    const bool adds_up = !adds_alive().empty();
    if (config_.shielded) {
        for (const uint32_t e : bosses_) server_.set_npc_invulnerable(e, adds_up);
    }
    // Won: its bosses dead (with none, its waves all come and dead).
    bool won = !any_boss;
    if (bosses_.empty()) {
        won = !adds_up && std::all_of(wave_done_.begin(), wave_done_.end(), [](bool d) { return d; });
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
    if (!config_.sets.empty()) server_.set_flag(config_.sets);
    if (!config_.event.empty()) server_.raise_quest_event(config_.event, here);
    tell(config_.win_text);
}

} // namespace swbfo::core
