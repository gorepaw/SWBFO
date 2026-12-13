#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace swbfo::core {

// PvP flags (docs/CITY_BATTLES.md, Part 1). A character is flagged for one
// of the four sides, by index into playable_factions: 0 the Rebellion, 1 the
// Empire, 2 the Republic, 3 the Separatists (the hubs' Sides, in order).
// Players flagged for different sides may hurt each other anywhere in the
// open world; the four are each against the other three.
inline constexpr int pvp_side_count = 4;

// Its faction key ("rebellion", "empire", "republic", "separatists"), or ""
// for none.
std::string_view pvp_side_key(int side);
// Its name in a sentence ("the Rebellion", "the Empire", "the Republic",
// "the Separatists"), or "no side".
std::string_view pvp_side_name(int side);
// The side a faction is (any spelling normalize_faction knows), or -1.
int pvp_side_of(std::string_view faction);

// Seconds an unflag at a quartermaster takes to come into effect, and a
// battle's flag lasts once its battle is over.
inline constexpr int64_t pvp_unflag_seconds = 300;
inline constexpr int64_t pvp_battle_flag_seconds = 300;

enum class PvpFlagKind : uint8_t {
    none = 0,
    quartermaster = 1,  // taken at a faction quartermaster: stays until unflagged at one
    battle = 2,         // a city battle's pick: ends pvp_battle_flag_seconds after its battle
};

// A character's flag, kept with it (the "pvp_flag" extra). Times are wall
// clock seconds (unix), so a pending unflag runs on while they're away.
struct PvpFlag {
    int side = -1;
    PvpFlagKind kind = PvpFlagKind::none;
    // A quartermaster unflag under way: when it takes effect (0: none), and
    // the side flagged for then (another quartermaster's: changing sides), or -1.
    int64_t unflag_at = 0;
    int next_side = -1;
    // A battle's flag: when it ends (0: its battle goes on), and the flag to
    // go back to then (a quartermaster's, or none).
    int64_t battle_ends_at = 0;
    int prior_side = -1;

    bool flagged() const { return side >= 0 && side < pvp_side_count; }
    friend bool operator==(const PvpFlag&, const PvpFlag&) = default;
};

// "side kind unflag_at next_side battle_ends_at prior_side"; "" for no flag.
std::string encode_pvp_flag(const PvpFlag& flag);
// A flag as encode_pvp_flag wrote it; anything it can't read is no flag.
PvpFlag decode_pvp_flag(std::string_view text);

// What changing a flag did, for telling the player.
enum class PvpChange : uint8_t {
    nothing,         // as it was
    flagged,         // flagged now (`side`)
    unflag_started,  // an unflag (or a change of sides) under way
    unflag_stopped,  // a pending unflag called off (flagged again for the same side)
    later,           // a battle's flag holds; this takes effect when it ends
    unflagged,       // no longer flagged
    returned,        // a battle's flag ended: back to the flag before it
};

// At side `side`'s quartermaster, at `now`: flagged for it (now if
// unflagged; after the unflag if flagged for another; when a battle's flag
// ends if under one). Flagged for it already with an unflag pending: the
// unflag is called off.
PvpChange pvp_request_flag(PvpFlag& flag, int side, int64_t now);
// At a quartermaster: unflagged pvp_unflag_seconds from now (a battle's
// flag: none to go back to when it ends).
PvpChange pvp_request_unflag(PvpFlag& flag, int64_t now);
// A city battle's pick: flagged for `side` now, for as long as the battle
// lasts. The flag before it (a quartermaster's) comes back when it ends.
PvpChange pvp_battle_flag(PvpFlag& flag, int side);
// The battle a battle's flag was for is over (or the character left it on
// its own: logged out of it): it ends pvp_battle_flag_seconds from `now`.
void pvp_battle_over(PvpFlag& flag, int64_t now);
// Brings a flag up to `now`: a pending unflag that's due, a battle's flag
// that's run out. Returns what changed.
PvpChange pvp_update(PvpFlag& flag, int64_t now);

}  // namespace swbfo::core
