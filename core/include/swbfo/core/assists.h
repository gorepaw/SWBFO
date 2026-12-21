#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace swbfo::core {

// Kill assists (bug report 165; docs/PROFESSIONS.md, Experience): a kill's
// weapon experience isn't the killing blow's alone. Anyone else who hurt the
// foe, a player or a battle's bot, has an assist when it dies if they dealt
// it at least assist_min_damage of its most health in all and the last of it
// no more than assist_window_seconds before its death (an ally's hurt never
// counts). An assist earns assist_xp_share of the kill's weapon experience,
// for the profession of their last hit on it (the weapon they hit it with,
// or Pilot's from a vehicle):
// - in a queued battle, match_assist_profession_xp (server.cpp, beside the
//   kill's match_kill_profession_xp): half a kill's;
// - out in the world (and in a dungeon), half what the kill gives each of the
//   killer's party (the killer and their group near it, who split the foe's
//   Xp: kill_party). The killer's group earns its share of the kill already,
//   hurt or not, so its members get no assist on top: an assist is for those
//   outside it, and never comes to more than a party member's share.
inline constexpr double assist_xp_share = 0.5;
inline constexpr double assist_min_damage = 0.1;
inline constexpr double assist_window_seconds = 15.0;

// An assist's experience for a kill worth `kill_xp` (each, to its party).
inline int64_t assist_xp(int64_t kill_xp) {
    return kill_xp > 0 ? std::max<int64_t>(1, std::llround(double(kill_xp) * assist_xp_share)) : 0;
}

struct KillAssist {
    uint32_t entity = 0;
    std::string profession;  // their last hit's (empty: no weapon's)
};

// Who has hurt a foe, how much, when last and with what: its assists when
// it dies. Kept on the foe from its first hit to its death (or respawn); an
// attacker not heard from in assist_window_seconds is forgotten at the next
// hit, so a long life doesn't pile them up.
class AssistTally {
public:
    void hit(uint32_t attacker, double amount, uint32_t tick, std::string profession, uint32_t window_ticks) {
        if (attacker == 0 || amount <= 0) return;
        std::erase_if(hurt_, [&](const Hurt& h) { return h.attacker != attacker && stale(h, tick, window_ticks); });
        auto it = std::find_if(hurt_.begin(), hurt_.end(), [&](const Hurt& h) { return h.attacker == attacker; });
        if (it == hurt_.end()) it = hurt_.insert(hurt_.end(), Hurt{attacker, 0.0, tick, {}});
        it->amount += amount;
        it->last_tick = tick;
        it->profession = std::move(profession);
    }
    // The assists on a foe with `most_health` killed by `killer` at `tick`.
    std::vector<KillAssist> assists(uint32_t killer, uint32_t tick, uint32_t window_ticks, double most_health) const {
        std::vector<KillAssist> out;
        for (const Hurt& h : hurt_) {
            if (h.attacker == killer || stale(h, tick, window_ticks)) continue;
            if (h.amount < assist_min_damage * most_health) continue;
            out.push_back({h.attacker, h.profession});
        }
        return out;
    }
    void clear() { hurt_.clear(); }
    size_t size() const { return hurt_.size(); }

private:
    struct Hurt {
        uint32_t attacker = 0;
        double amount = 0;
        uint32_t last_tick = 0;
        std::string profession;
    };
    // Last heard from more than the window before `tick`. A hit stamped
    // later than `tick` (ticks out of order) is never stale: unsigned
    // subtraction would wrap it round to "long ago".
    static bool stale(const Hurt& h, uint32_t tick, uint32_t window_ticks) {
        return tick > h.last_tick && tick - h.last_tick > window_ticks;
    }
    std::vector<Hurt> hurt_;
};

}  // namespace swbfo::core
