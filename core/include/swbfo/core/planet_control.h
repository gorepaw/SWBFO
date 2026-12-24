#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/city_battle.h"
#include "swbfo/core/loadout.h"

namespace swbfo::core {

// Planet control (docs/PLANET_CONTROL.md; bug report 127). The side
// that wins a planet's city battle holds the planet until another side wins
// one there (an abandoned battle changes nothing). Holding a planet gives
// that side's players its buff, everywhere in the galaxy, while it holds it.

// A planet's buff: one stat, small. `planet` is its galaxy name ("Yavin 4").
struct PlanetBuff {
    std::string planet;
    std::string name;    // "Dune Racers"
    std::string detail;  // what it does, as players read it: "+5% vehicle speed"
    std::vector<StatModifier> modifiers;
};

// The ten planets' buffs, in galaxy.ini's order. A planet with none holds
// nothing worth having (none is missing today).
std::span<const PlanetBuff> planet_buffs();
const PlanetBuff* planet_buff(std::string_view planet);  // by name, ignoring case

// Who holds a planet: a side (pvp.h: 0 the Rebellion ... 3 the Separatists)
// and since when (unix seconds). -1: no one yet.
struct PlanetHold {
    std::string planet;
    int side = -1;
    int64_t since = 0;
    friend bool operator==(const PlanetHold&, const PlanetHold&) = default;
};

// Kept with the world (the store's extra of character 0), one a planet:
// "planet_control:<planet>" = "<side> <since>".
std::string planet_control_key(std::string_view planet);
std::string encode_planet_hold(const PlanetHold& hold);
// What encode_planet_hold wrote (the planet's name is the key's); anything
// it can't read is no one's.
PlanetHold decode_planet_hold(std::string_view planet, std::string_view text);

// Whose side a character's planet buffs follow: the side they're flagged
// for, else the playable faction they have the most reputation with, at
// Friendly (3000) or better. -1: none (no buffs).
int planet_buff_side(int flagged_side, const std::map<std::string, int64_t>& reputation);

// A planet buff's effect id ("planet:yavin 4", lowercase), and whether an
// effect id is one.
std::string planet_effect_id(std::string_view planet);
bool is_planet_effect(std::string_view id);

// City battles' reputation (bug reports 127, 225): with the side fought for,
// the same as its Faction Points by place: 500, 300, 200, 100 for 1st to 4th,
// and 100 with no winner. Half of it comes off the side's enemy, as all
// faction standing does.
// `placement`: CityBattle::placement (1 won ... 4; 0: no winner).
inline int64_t city_reputation_reward(int placement) { return city_placement_reward(placement); }

} // namespace swbfo::core
