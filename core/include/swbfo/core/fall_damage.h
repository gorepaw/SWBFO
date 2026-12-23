#pragma once

#include <algorithm>

namespace swbfo::core {

// Falls (bug report 216: "a little bit of fall damage ... you should still be
// fine falling from most stuff ... ignore shields"). Landing on foot from
// higher than fall_safe_height hurts, more the higher, up to fall_most_damage
// of the character's most health from fall_worst_height up. It goes straight
// to health, past shields and armor (GameServer::land), so a full-health
// character never dies of a fall: only one already under fall_most_damage
// can. Measured by how fast it was going down when it landed (the server's
// own simulation, never the client's word), as the height it would have
// fallen from rest at that speed, so a fall's start is wherever it began to
// drop: the top of a jump or a blast's throw.
//
// Not a fall in water, from a jump pack's hop, in or straight out of a
// vehicle, through the ground onto something under it, after a spawn,
// respawn or move (the rescue of someone fallen out of the world among
// them: GameServer::rescue_fallen), or for the server's people and
// creatures. Nor for a Game Master or a spectator.
//
// A character who jumps higher (the Force profession's Force Jump: 1.8
// times) falls further unhurt: both heights grow with its jump's height over
// Battlefront II's (com_inf_default's JumpHeight 1.78 m). Battlefront II's
// soldier classes carry no fall damage values of their own to follow.
inline constexpr double fall_safe_height = 10;   // m: covers rooftops into streets, rocks, ramps and ledges
inline constexpr double fall_worst_height = 35;  // m: and higher, fall_most_damage
inline constexpr double fall_most_damage = 0.30;  // of most health
inline constexpr double fall_base_jump_height = 1.78;  // m

// The height a body falling from rest under `gravity` drops to reach
// `speed` going down.
inline double fall_height(double speed, double gravity) {
    return speed > 0 && gravity > 0 ? speed * speed / (2 * gravity) : 0;
}

// The share of its most health (0..fall_most_damage) a character takes
// landing at `impact_speed` m/s going down under `gravity`, its jump
// `jump_height` m high.
inline double fall_damage_share(double impact_speed, double gravity, double jump_height = fall_base_jump_height) {
    const double drop = fall_height(impact_speed, gravity);
    const double scale = std::max(1.0, jump_height / fall_base_jump_height);
    const double safe = fall_safe_height * scale, worst = fall_worst_height * scale;
    if (drop <= safe) return 0;
    return fall_most_damage * std::min(1.0, (drop - safe) / (worst - safe));
}

}  // namespace swbfo::core
